/* The member's penalty file and the locked watcher's log on disk
 * (spec/storage-encryption.md 8.7.3, 8.7.4, 8.7.6; docs/SLICE-2-PLAN.md
 * SL2-D1). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 *   watch.gzp  in the data folder: a 97-byte header (magic GZPENALT,
 *              format 2, chain, file_id, then seal(KWP, empty, ad = those
 *              57 bytes): vector E13p); then per revoked host commitment one
 *              entry (5.4's framing, kind 2, incarnation 0, sequence from 1
 *              with no gap; its payload gazpacho/channel_pfile.h's entry),
 *              each followed by a sync mark. Sealed under KWP, from KB.
 *   watch.gzl  the locked watcher's claims, the same framing under KWL
 *              (magic GZWATLOG). KWP and KWL: labels "watch penalties" and
 *              "watch log" (storage-encryption.md 4.4).
 *
 * KB and the store record (`penalty_file_id`, `penalty_count`,
 * `bundle_counter_seen`; 32 bytes, a 24-byte record of an older build reads
 * with none seen) live in the
 * key store, outside the data folder, so a copy or rollback of the folder
 * alone does not carry them back (8.7.3). This build has ONE key store: the
 * test build's stand-in folder (--test-key-store DIR: DIR/kb and
 * DIR/record). Every other build has none, so it writes no penalty file
 * and its locked status says nobody watches, reason `no_key_store`.
 *
 * Every write is appended, synced, and only then is the count raised in
 * the store record (8.7.6). A start that finds the file short (fewer
 * entries than the count, another file_id, damaged) uses what it holds and
 * says `penalty_file_short`; the unlocked start appends the journal's
 * missing entries at once. A file holding entries the journal lacks is
 * newer than the journal: it is kept (a copy as watch.gzp.newer), merged,
 * never shrunk (8.7.4 rule 4), and the locked status says
 * `bundle_kept_as_newer`. */
#ifndef GZP_PFILE_H
#define GZP_PFILE_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/channel_pfile.h"

typedef enum {
    GZP_PF_OFF = 0,          /* no key store: nothing written, nobody watches while locked */
    GZP_PF_OK,               /* the file and the store record agree */
    GZP_PF_SHORT,            /* used for what it holds; some answers may be missing (rule 7) */
    GZP_PF_KEY_UNAVAILABLE   /* a key store, but no KB in it (locked: nothing to open) */
} gzp_pf_state_t;

struct gz_sc_framekey;

typedef struct {
    gzp_pf_state_t state;
    char store_dir[4096];          /* the key store stand-in, "" none */
    char path[4096], log_path[4096];
    uint8_t chain[32];
    uint8_t *kb;                   /* 32 bytes, guarded memory, NULL none */
    uint8_t file_id[16];           /* the open file's */
    uint64_t count;                /* entries in the open file */
    uint64_t end;                  /* where the next entry goes */
    uint8_t rec_file_id[16];       /* the store record's */
    uint64_t rec_count;
    struct gz_sc_framekey *kwp, *kwl;
    uint64_t log_end, log_count;
    uint8_t log_id[16];
    int newer_kept;                /* watch.gzp.newer or watch.gzw.newer exists: a file found newer than the journal
                                    * (8.7.4 rule 4) */
    /* watch.gzw, the watch-and-exit bundle (8.7.2; SL2 design 2 W3) */
    char bundle_path[4096];
    uint8_t bundle_id[16];
    uint64_t bundle_counter;       /* the last written or read; 0 none */
    int bundle_known;              /* bundle_id holds the file's */
    uint64_t rec_bundle_seen;      /* the store record's bundle_counter_seen (8.7.4 rule 7) */
    int rec_ok;                    /* a store record was read or written */
    uint64_t bundle_refused_counter; /* the counter of a copy refused as older, 0 none */
    int bundle_set_aside;          /* a bundle that did not open was kept as watch.gzw.bad */
    int bundle_seen_failed;        /* an opened bundle's counter could not be stored */
} gzp_pfile_t;

/* Opens the key store and the penalty file. `create` (the unlocked node):
 * KB, the file and the store record are made when missing. Locked
 * (create 0): nothing is written. state says what was found. 0, or -1 on
 * an I/O error the caller must treat as a storage failure. */
int gzp_pfile_open(gzp_pfile_t *pf, const char *data_dir, const char *store_dir, const uint8_t chain[32],
                   int create);
void gzp_pfile_close(gzp_pfile_t *pf);

/* Each entry the file holds, decoded, oldest first. Stops at the first
 * entry that does not open or decode (a torn tail). Returns how many. */
uint64_t gzp_pfile_each(gzp_pfile_t *pf, void (*fn)(void *ctx, const gz_chpf_entry_t *e), void *ctx);
/* 1 when the file holds the entry for (funding outpoint, n). */
int gzp_pfile_has(gzp_pfile_t *pf, const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t n);
/* Appends one entry and its sync mark, syncs, then raises the store
 * record's count (8.7.6). 0, or -1: nothing may depend on it. */
int gzp_pfile_append(gzp_pfile_t *pf, const gz_chpf_entry_t *e);
/* storage 8.7.4 rule 4 (rev2nd203 H-1): a penalty file holding an entry
 * the journal lacks is rollback evidence. A copy is kept as
 * watch.gzp.newer (an existing copy is never replaced), and the file is
 * never shrunk or rewritten from the journal: the journal's missing
 * entries are appended to it (the union). 0, or -1 on an I/O error. */
int gzp_pfile_keep_newer(gzp_pfile_t *pf);
/* For the bundle, before a factory only the file knows loses its place in it (bunset.c): the file as it stands is kept
 * as watch.gzw.newer, or under the next free name (watch.gzw.newer.2, ...); no copy is replaced, and one with the same
 * bytes is enough. 0 when a copy holds the file, else -1 (no file, or no copy could be made). */
int gzp_bundle_keep_newer(gzp_pfile_t *pf);
/* After the unlocked start's merge: the store record names this file with
 * its count, never lower than a count it already had for the same file
 * (rule 7). The state is OK when the file holds at least that many
 * entries, SHORT otherwise. 0, or -1 on an I/O error. */
int gzp_pfile_settle(gzp_pfile_t *pf);
/* A new file (new file_id) under a temporary name, every entry `fill`
 * gives through gzp_pfile_append, renamed over watch.gzp, then the store
 * record names it (8.7.6's compaction order). */
int gzp_pfile_rewrite(gzp_pfile_t *pf, int (*fill)(void *ctx, gzp_pfile_t *pf), void *ctx);

/* The watcher's log: append a claim (locked), read every claim (unlocked),
 * and start a new log once they are taken into the journal's view. */
int gzp_pfile_log_append(gzp_pfile_t *pf, const gz_chpf_claim_t *c);
uint64_t gzp_pfile_log_each(gzp_pfile_t *pf, void (*fn)(void *ctx, const gz_chpf_claim_t *c), void *ctx);
/* A new, empty log, once every claim read is in the journal (the node
 * recorded it; rev2nd203 M-6). 0, or -1. */
int gzp_pfile_log_reset(gzp_pfile_t *pf);

/* The bundle, watch.gzw (storage-encryption.md 8.7, vector E12): written
 * whole under a temporary name, synced and renamed over, the same bundle_id
 * and the counter one higher than the last seen. Its contents are
 * gazpacho/exit_bundle.h's. 0, or -1 (nothing may depend on it). */
int gzp_bundle_write(gzp_pfile_t *pf, const uint8_t *contents, size_t len);
/* Its contents, malloc'd (the caller frees), or NULL with *why: "no_bundle"
 * (no file, or no key store), "bundle_damaged" (it does not open under
 * this KB and network) or "bundle_refused" (its counter is below the store
 * record's bundle_counter_seen: an older copy, 8.7.4 rule 7). An opened
 * bundle raises bundle_counter_seen to its counter. A write raises it too,
 * and a new bundle (none, or one that does not open, kept aside as
 * watch.gzw.bad) goes on from it. */
uint8_t *gzp_bundle_read(gzp_pfile_t *pf, size_t *len, const char **why);

const char *gzp_pfile_state_name(gzp_pf_state_t s);

#endif

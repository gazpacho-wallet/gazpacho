/* SPDX-License-Identifier: MIT */
/* The diagnostic trace (spec/diagnostics.md): the writer, the reader, the
 * entry builder the boundaries use.
 *
 * Boundaries MAKE entries: gzd_begin, one call per field in the type's
 * declared order (diag_types.c), gzd_end. That copies into a fixed-size
 * record in a bounded lock-free ring; no formatting, allocation, lock wait or
 * I/O on the caller's thread (10.1). One writer thread formats, frames, seals
 * and writes; it is the only thread touching diag/. A full ring drops the
 * record and counts it (diag.dropped). A writer failure stops tracing for the
 * run and never fails the wallet (10.2). With the mode off gzd_begin returns
 * 0 and nothing is made, buffered or written (DG-R2).
 *
 * Write-only for the wallet (DG-R1): nothing here is read by the program's
 * decisions; the reader serves only the diagnostics API. */
#ifndef GZP_DIAG_H
#define GZP_DIAG_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "diag_types.h"

#define GZD_SLOTS 64       /* 8-byte value slots per record */
#define GZD_ENTRY_MAX 4096 /* bytes per entry line, at most (8.2) */
#define GZD_FRAME_MAX 65536
#define GZD_FRAME_PAD 1024 /* frames padded to a multiple (9.5, DG-D16) */
#define GZD_HELD_MAX (4u << 20) /* entries waiting for a trusted key (9.4) */

/* A reference to an entry made: its seq and its chain's root. {0, 0}: none
 * (mode off, or a root's cause). */
typedef struct {
    uint64_t seq, corr;
} gzd_ref_t;

/* One entry, as made and as read back (the ring's record). */
typedef struct {
    uint16_t type;     /* gzd_type_t */
    uint8_t nf;        /* fields added so far */
    uint8_t ns;        /* slots used */
    uint8_t cut;       /* read back with "cut": true */
    uint8_t bad;       /* a builder misuse: the entry is dropped */
    uint64_t present;  /* bit f: field f given */
    uint64_t seq, t_ms, mono_ms, corr, cause;
    uint8_t run[16];   /* set when made and when read back */
    int64_t ids[3];    /* factory, lobby, channel; -1: null */
    uint8_t off[GZD_MAX_FIELDS]; /* slot of field f */
    uint64_t v[GZD_SLOTS];
} gzd_entry_t;

/* ---- compiled out (DG-T6a) ---------------------------------------------------
 * GZP_DIAG_OUT (CMake GZ_DIAG_COMPILED_OUT_VARIANT, the gazpacho-test-diagout
 * binary) is the reference DG-T6a compares the mode OFF against: every
 * hook's entry point returns before its first statement, gzd_begin and
 * gzd_on are the constant 0, and the B9, B11 and B16 wrappers hand the inner
 * port over as it is. The B18 tables stay as forwarders. Never a shipped
 * build: the trace cannot be turned on in it. GZD_HOOK_OUT(ret) is the first
 * statement of every hook.
 *
 * Test builds (both variants): it also opens the hook's counting scope
 * (test_work.h), DG-T6a's deterministic guard: the work the program's own
 * code counts inside a hook while the mode is off must be none. The scope is
 * the same in the compiled-out build, so the two builds' timings carry the
 * same counting cost.
 *
 * GZD_HOOK_SCOPE() is the first statement of a hook that is NOT compiled out
 * (it runs the same in both builds: a port's forwarder, the trace's clock,
 * the mode's own controls): the guard counts in it all the same. Every
 * function of the hook surface opens one or the other (DG-T6a's coverage
 * check, tests/program/diag_hooks.py, enumerates the surface from the
 * program's symbol table and the hook headers and fails on one that does
 * not). What a GZD_HOOK_SCOPE hook counts with the mode off is kept apart:
 * the compiled-out build runs it too, so the guard requires the two builds'
 * counts to be equal (a forwarder, which the compiled-out build does not
 * have, must count none). GZD_INNER(stmt) runs the port a forwarder hands a
 * call to, the port's own work not counted as the hook's. */
#ifdef GZP_TEST_BUILD
#include "test_work.h"
#define GZD_HOOK_SCOPE_(both)                                                                                  \
    __attribute__((cleanup(gzp_test_scope_exit))) gzp_test_scope_t gzd_hook_scope_ =                              \
        gzp_test_scope_enter(__func__, both)
#ifdef GZP_DIAG_OUT
#define GZD_HOOK_OUT(...) GZD_HOOK_SCOPE_(0); return __VA_ARGS__
#else
#define GZD_HOOK_OUT(...) GZD_HOOK_SCOPE_(0)
#endif
#define GZD_HOOK_SCOPE() GZD_HOOK_SCOPE_(1)
#define GZD_INNER(...)                                                \
    do {                                                              \
        gzp_test_inner_t gzd_inner_ = gzp_test_inner_begin();         \
        __VA_ARGS__;                                                  \
        gzp_test_inner_end(&gzd_hook_scope_, &gzd_inner_);            \
    } while (0)
#elif defined(GZP_DIAG_OUT)
#define GZD_HOOK_OUT(...) return __VA_ARGS__
#else
#define GZD_HOOK_OUT(...) do { } while (0)
#endif
#ifndef GZP_TEST_BUILD
#define GZD_HOOK_SCOPE() do { } while (0)
#define GZD_INNER(...) do { __VA_ARGS__; } while (0)
#endif

/* ---- the OFF path, read (DG-T6a) -------------------------------------------
 * GZP_DIAG_OFFPATH: the hook sources compiled with the mode OFF a constant
 * (gzd_on and gzd_begin 0), into objects that are never linked: what is left
 * of each hook is exactly its OFF path, which tests/program/diag_hooks.py
 * reads (no loop, no call but a hook or the wrapped port, a few instructions). */
#if defined(GZP_DIAG_OUT) || defined(GZP_DIAG_OFFPATH)
#define GZD_OFF_CONSTANT_ 1
#endif

/* ---- making entries (any thread) ----------------------------------------- */
/* 0 (and nothing to do) if the mode is off or the writer has failed. */
#if defined(GZP_DIAG_OFFPATH) && !defined(GZP_DIAG_OUT)
/* The OFF-path objects: a real OFF build calls gzd_begin (diag.c), which
 * answers 0 at its first load; the call is left visible to the check as a
 * call to this marker (never defined: the objects are never linked). */
void gzd_offpath_begin(void);
static inline int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)
{
    (void)e;
    (void)type;
    (void)cause;
    gzd_offpath_begin();
    return 0;
}
#elif defined(GZD_OFF_CONSTANT_)
static inline int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)
{
    (void)e;
    (void)type;
    (void)cause;
    return 0;
}
#else
int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause);
#endif
void gzd_ids(gzd_entry_t *e, int64_t factory, int64_t lobby, int64_t channel);
void gzd_skip(gzd_entry_t *e);                 /* an optional field left out */
void gzd_skip_n(gzd_entry_t *e, unsigned n);   /* the next n, each optional, left out */
void gzd_u64(gzd_entry_t *e, uint64_t v);      /* every unsigned number kind, enum and const_str index */
void gzd_i64(gzd_entry_t *e, int64_t v);
void gzd_bool(gzd_entry_t *e, int v);
/* txid and block hash in the core's (internal) order; written reversed, in
 * display order (4.1). */
void gzd_hash(gzd_entry_t *e, const uint8_t internal[32]);
void gzd_outpoint(gzd_entry_t *e, const uint8_t txid_internal[32], uint32_t index);
void gzd_script(gzd_entry_t *e, const uint8_t *s, size_t len); /* at most 80 bytes */
void gzd_id8(gzd_entry_t *e, const uint8_t b[8]); /* peer_id, digest8 */
void gzd_list_id8(gzd_entry_t *e, const uint8_t (*b)[8], size_t n);
void gzd_list_u32(gzd_entry_t *e, const uint32_t *v, size_t n);
/* Takes seq, the clocks and corr, and queues the record. Returns its ref,
 * also when the ring was full (the record is dropped and counted, and its
 * seq is a gap); {0,0} if the builder was misused (the entry is not made). */
gzd_ref_t gzd_end(gzd_entry_t *e);

/* ---- the run ----------------------------------------------------------------- */
typedef struct {
    const char *data_dir;  /* diag/ goes inside it */
    uint8_t chain[32];
    uint64_t cap_bytes;    /* 0: 500 MiB */
    uint32_t keep_days;    /* 0: 30 */
    uint64_t segment_max;  /* 0: 16 MiB */
    uint32_t ring;         /* records, a power of two; 0: 16384 */
    uint32_t flush_ms;     /* 0: 1000 (frames written and synced at most this often) */
} gzd_config_t;

typedef enum { GZD_OFF = 0, GZD_ON = 1 } gzd_mode_t;
typedef enum { GZD_STATE_OFF, GZD_STATE_HOLDING, GZD_STATE_WRITING, GZD_STATE_FAILED } gzd_state_t;

/* Starts the trace for this run with the mode on: diag/, the run marker,
 * run.key, the writer thread. With the mode off do not call it: nothing is
 * created (DG-T5). Returns 0, or -1 (tracing off, one log line). previous:
 * filled from an old run marker (gzd_previous_t); may be NULL. */
typedef struct {
    int found;            /* a run marker was there: the last run did not stop cleanly */
    int unlocked;         /* ... and had a trusted key */
    uint8_t run[16];
} gzd_previous_t;
int gzd_start(const gzd_config_t *cfg, gzd_previous_t *previous);
/* The run id (16 bytes), random per run; valid after gzd_start. */
const uint8_t *gzd_run_id(void);
/* The first 8 bytes of HMAC-SHA256(folder_key, absolute data folder path). */
int gzd_data_folder_id(uint8_t out[8]);
/* A trusted dpk (9.4): from an unlock in this run. Entries held in memory
 * are written with their original seq. vault_id binds the segments. Starts a
 * new segment (the previous one, if any, is closed). Never blocks. */
void gzd_set_key(const uint8_t vault_id[16], const uint8_t dpk[32]);
/* Close the open segment; the next entry starts a new one (lock, unlock). */
void gzd_new_segment(void);
/* Discard every entry held for want of a key (3.1: the unlock found off). */
void gzd_discard_held(void);
/* Ends tracing for the run (time limit, turned off): the entry that says so
 * should be made first; it is the last. Writes what is queued, closes the
 * segment, removes the run marker; the writer stops. */
void gzd_stop(void);
gzd_state_t gzd_state(void);
/* 1 while entries are made. Inline, one relaxed load of a flag on its own
 * line, so a hook's OFF path is one branch and no call (DG-T6a); gzd_begin
 * checks the ring's own flag again. */
#ifdef GZD_OFF_CONSTANT_
static inline int gzd_on(void) { return 0; }
#else
extern _Atomic int gzd_live;
static inline int gzd_on(void) { return atomic_load_explicit(&gzd_live, memory_order_relaxed); }
#endif
uint64_t gzd_dropped(void);

/* ---- the build default (3.2): GZ_DIAG_DEFAULT_ON ----------------------------
 * LAUNCH NOTE: ON during development, for every build type and network. At
 * launch it flips to OFF for mainnet release builds; gzp_diag_default_on
 * already answers 0 for mainnet whatever the option (DG-T20). */
int gzp_diag_build_default(void);           /* the option's value */
int gzp_diag_default_on(const char *network); /* 0 for mainnet and any unknown network */

/* ---- reading (unlocked; the diagnostics API only) ----------------------------- */
typedef struct {
    uint64_t segments, segments_unreadable, entries, entries_invalid, bytes;
    uint64_t oldest_t_ms;
} gzd_read_stats_t;
/* Every valid entry of every segment, oldest segment first. The callback
 * returns nonzero to stop. dsk: 32 bytes (from gz_sc_diag_keypair). */
typedef int (*gzd_entry_cb)(void *ctx, const gzd_entry_t *e);
int gzd_read(const char *data_dir, const uint8_t chain[32], const uint8_t vault_id[16], const uint8_t *dsk,
             gzd_entry_cb cb, void *ctx, gzd_read_stats_t *st);
/* Space used by diag/ segments, without reading them (locked too). */
uint64_t gzd_space_used(const char *data_dir, uint64_t *segments);
/* Deletes every segment (erase); the open one too, and starts anew. */
int gzd_erase(const char *data_dir);

/* ---- formatting and validation ---------------------------------------------- */
/* An entry as one JSON line (no newline). full: as recorded; redacted: 12.2
 * with the export's context. Returns the length, or 0 if it does not fit. */
typedef struct {
    uint8_t key[32];    /* the export key: pseudonyms */
    int have_height;
    uint64_t first_height;
    int have_time;
    uint64_t first_t_ms;
} gzd_redact_t;
size_t gzd_format(const gzd_entry_t *e, const gzd_redact_t *redact, char *out, size_t cap);
/* Parses and validates one line against the table (9.7): a known v and type,
 * exactly the declared fields in order, each value of its kind, at most
 * GZD_ENTRY_MAX bytes. 0 or -1. */
int gzd_parse(const char *line, size_t len, gzd_entry_t *e);

/* ---- tests ---------------------------------------------------------------------- */
#ifdef GZP_TEST_BUILD
/* Holds the writer thread (it takes nothing from the ring) while set. */
void gzd_test_stall(int on);
/* Makes the writer's next write fail (a full disk). */
void gzd_test_fail_writes(int on);
/* Waits until the writer has written everything queued so far and synced. */
void gzd_test_flush(void);
/* Records placed in the ring so far (DG-T6b's entries per step). */
uint64_t gzd_test_made(void);
#endif

#endif

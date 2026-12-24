/* SPDX-License-Identifier: MIT */
/* The chain sources in the running program (D-chainwire-4 to -7): what each source says now, the settings store
 * that keeps them, and a change of sources made while the program runs.
 *
 * The monitor. A thread of its own reads each source's tip on a client of its own (never the worker's or the
 * loop's), every monitor_ms: connected, its tip, how far behind the others, its last error in plain words (never a
 * secret), and for an Electrum server over TLS the key it showed. Two sources at one height with different blocks
 * are "sources disagree", as is the worker's own GZ_CHAIN_DISAGREE (pchain.c). The loop reads a snapshot.
 *
 * A change of sources (the swap rule, D-chainwire-6). New sources are saved to the settings store at once (the
 * next start uses them) and become the pending set. The old sources keep serving the node, every watch and every
 * deadline check, until EVERY new source has synced to the tip the node was last told: its tip at or above that
 * height and its block at that height the same block. Only then, and only at a turn of the loop when nothing waits
 * on the old worker (no broadcast without its final result, no held request), is the old worker stopped and a new
 * one started over the new sources, every watch the node holds set again on it with its tag. A new source that
 * cannot be reached, is on another network, or shows a key not yet confirmed holds the change back: the old
 * sources go on, and the status says why. Allowed while factories are open: no deadline is checked by nobody.
 *
 * The settings store: `chain-sources` in the data folder, written whole and synced, closed to others; it holds no
 * secret (an own node's credential is a file path). Read at start when no source is given on the command line. */
#ifndef GZP_CSRC_H
#define GZP_CSRC_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/chain_source.h"
#include "pchain.h"

enum {
    GZP_SRC_CHECKING = 0,      /* not read yet */
    GZP_SRC_OK,                /* answering, at the highest tip */
    GZP_SRC_LAGGING,           /* answering, behind the highest tip on two reads running */
    GZP_SRC_UNREACHABLE,       /* no answer */
    GZP_SRC_KEY_UNCONFIRMED,   /* an Electrum server over TLS whose key the person has not confirmed */
    GZP_SRC_KEY_CHANGED,       /* its key is not the one confirmed: refused until the person confirms the new one */
    GZP_SRC_WRONG_NETWORK,     /* its block 0 is another network's, or it is on the main network */
    GZP_SRC_REFUSED,           /* its settings were refused (the reason in `error`) */
    GZP_SRC_STATES
};
/* "checking", "ok", "lagging", "unreachable", "key_unconfirmed", "key_changed", "wrong_network", "refused". */
const char *gzp_src_state_name(int s);

typedef struct {
    gz_source_spec spec;
    int state;                 /* GZP_SRC_* */
    int have_tip;
    uint32_t tip_height;
    uint8_t tip_hash[32];
    uint32_t behind;           /* blocks behind the highest tip read */
    char error[160];           /* the last error, plain words; "" when none */
    int key_known;             /* an Electrum server over TLS: the key it showed */
    uint8_t key[32];
    uint64_t checked_ms;       /* monotonic, when last read; 0: never */
} gzp_src_status_t;

enum { GZP_PEND_NONE = 0, GZP_PEND_SYNCING, GZP_PEND_HELD, GZP_PEND_READY };

typedef struct {
    size_t n;
    gzp_src_status_t src[GZP_CHAIN_SERVERS];
    int tips_disagree;         /* two sources read at one height with different blocks, or the worker's DISAGREE */
    int worker;                /* the worker's last sources result (gz_chain_result; GZ_CHAIN_OK before any) */
    int pend;                  /* GZP_PEND_* */
    size_t n_pend;
    gzp_src_status_t pending[GZP_CHAIN_SERVERS];
    char pend_why[200];        /* why the pending set is held back */
    uint32_t version;          /* the settings' version (local-api.md 20.3 `version`) */
    int accept_one;            /* the person accepted one source and its limit */
    int from_settings;         /* the active sources came from the settings (a session), not the command line */
    uint32_t gen;              /* rises with every change the status shows */
} gzp_csrc_view_t;

/* Starts the monitor over c's sources (pchain.c, at open). 0, or -1: no monitor (the chain works without it). */
int gzp_csrc_start(gzp_chain_t *c);
/* Stops and joins it, frees a pending set's clients. */
void gzp_csrc_stop(gzp_chain_t *c);
/* The loop thread, at every turn (gzp_chain_retry): a ready swap is made when nothing waits on the old worker. */
void gzp_csrc_turn(gzp_chain_t *c);
/* 1 while a swap is ready and waits for the old worker to be idle (the loop turns again soon). */
int gzp_csrc_swap_waiting(const gzp_chain_t *c);
/* Something the status shows changed (the worker's sources state). */
void gzp_csrc_changed(gzp_chain_t *c);
/* A snapshot, for the local API (loop thread). Zeroed without a monitor. */
void gzp_csrc_view(gzp_chain_t *c, gzp_csrc_view_t *out);
/* The settings' version, whether one source was accepted (kept with the sources), and whether the active sources
 * came from the settings store (1) or the command line (0). A set swapped in from a PATCH is from the settings. */
void gzp_csrc_set_meta(gzp_chain_t *c, uint32_t version, int accept_one, int from_settings);

/* A new set of sources (the API's PATCH, already checked and saved): the pending set, replacing any pending
 * one. Sources the same as now: nothing pending. 0, or -1 (no monitor). */
int gzp_csrc_propose(gzp_chain_t *c, const gz_source_spec *src, size_t n);
/* The person confirms the key `key` for the Electrum source at `address` (gz_source_address): in the pending set,
 * or in the active set (whose copy with the new pin becomes the pending set). Writes the resulting set to
 * out[0..*n] for the store. 0; -1 no such source; -2 that source has not shown this key. */
int gzp_csrc_confirm_key(gzp_chain_t *c, const char *address, const uint8_t key[32], gz_source_spec *out, size_t *n);

/* ---- the settings store --------------------------------------------------- */

#define GZP_CSRC_FILE "chain-sources"
/* Reads <dir>/chain-sources. 0 and the sources; 1: no such file; -1 with why (damaged, another network, a source
 * that does not parse). */
int gzp_csrc_load(const char *dir, const char *network, gz_source_spec *src, size_t *n, int *accept_one,
                  uint32_t *version, char *why, size_t cap);
/* Writes it whole (a new file, synced, then renamed over the old one, the folder synced). 0 or -1. */
int gzp_csrc_save(const char *dir, const char *network, const gz_source_spec *src, size_t n, int accept_one,
                  uint32_t version);
/* The plan's limit of one source, shown wherever one source is set (docs/SLICES.md "Chain sources", each kind's
 * limits; local-api.md 11.2's one_source row). */
#define GZP_ONE_SOURCE_LIMIT "One source: it can hide a transaction from you, or delay one, and the app cannot compare"

#endif

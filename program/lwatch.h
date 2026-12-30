/* The locked watcher (spec/storage-encryption.md 8.7.1; spec/local-api.md
 * 4.7; docs/SLICE-2-PLAN.md SL2-D1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * While the wallet is locked (at the start, before the unlock, and after a
 * lock) the program cannot read the journal and holds no key that signs.
 * The locked watcher runs from the penalty file alone (pfile.h): it
 * watches each channel's output (the leaf transaction's output 0), answers
 * a revoked host commitment with every penalty the file holds for it,
 * watches that commitment's payment outputs and answers a second stage
 * with its penalty. It signs nothing, talks to no peer, and finishes no
 * exit. It keeps watching a channel whatever the date, past E too, until
 * the program unlocks (D2B-13: a revoked commitment stays valid until the
 * channel output is spent).
 *
 * What it does is written to the watcher's log as claims, marked
 * written_while_locked; the unlocked node shows each as fact only after
 * the chain check (gz_chpf_claim_fact; UX-D3).
 *
 * Design 2 (DESIGN-2-BUILD.md 4.1 piece W3): from the bundle, watch.gzw,
 * it also runs W1's payout procedure for every factory the member holds
 * payouts in (gazpacho/exit_bundle.h): one member exit engine per entry,
 * with a port that signs nothing. At the first synced tip at or above E it
 * publishes the distribution (or the payout below what the host published,
 * then the leaf transaction and the channel and spare payouts), each with
 * its anchor-only child, again at every tip until buried. Its saves go to
 * the program's log only; at unlock the node's own engine starts from the
 * journal and takes its decisions from the chain (exit.md W3). */
#ifndef GZP_LWATCH_H
#define GZP_LWATCH_H

#include <poll.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/channel_watch.h"
#include "gazpacho/ports.h"
#include "pchain.h"
#include "pfile.h"

#define GZP_LW_MAX_CH 4u   /* the composite node's channels (GZ_NODE_MAX_CHANNELS) */
#define GZP_LW_WAKE_LEAD 36u   /* local-api.md 4.10 IL-8, WAKE_LEAD (proposed) */

typedef struct {
    gzp_pfile_t *pf;
    gzp_chain_t *chain;
    int test_commands;             /* test build: chain reports from standard input */
    int running;
    const char *reason;            /* local-api.md 4.7's watching.reason, or NULL */
    uint32_t n_ch;
    uint64_t entries;
    uint32_t n_exits;              /* design-2 factories run from the bundle */
    const char *bundle_reason;     /* NULL, no_bundle, bundle_damaged, bundle_refused, bundle_missing */
    /* rev207b M-4: the bundle does not run as written (damaged, an older copy, an entry refused, or gone after
     * one was written): no factory of it pays at E. The status says nobody watches (bundle_refused, 4.7) with
     * something to take out (at_risk), though the penalties still run. */
    int bundle_bad;
    /* B10, the deadline list (local-api.md 4.10 IL-8): the design-2 unlock_by (exit.md 4.4), the earliest of its
     * deadlines, 0 when none; and the height of the last diagnostic line said for it */
    uint32_t n_deadlines;
    uint32_t n_payment_deadlines;  /* of them, released payments (kind 1): the headline payment_secret_released */
    uint32_t n_step_deadlines;     /* of them, steps that need the key (kind 2): a factory with no place in the bundle */
    uint32_t unlock_by;
    uint32_t unlock_said_at;
    int status_runs;               /* what the local API says (local-api.md 4.7): watcher_runs */
    const char *status_reason;     /* watching.reason */
    int status_take_out;           /* GZ_API_LF_SOMETHING_TO_TAKE_OUT */
    uint32_t tip;
    int no_chain;                  /* no chain port: nobody can watch (reason no_chain); a test build still
                                    * takes its injected reports, and sends nothing */
    uint32_t n_pending;            /* penalties ever made pending (M-2); the stop line counts those not yet buried */
    uint64_t rebroadcasts;
    uint32_t watch_refused;        /* watches the chain worker refused (rev207b L-2): said at the stop */
    char in[8192];
    size_t in_len;
    int in_eof;                    /* test build: standard input has ended and is not polled again */
} gzp_lwatch_t;

/* Starts watching from the penalty file, when there is one to read. Sets
 * running and reason (nobody watches: no_key_store, bundle_key_unavailable,
 * no_chain; watcher_locked: NULL, penalty_file_short or
 * bundle_kept_as_newer). 0, or -1 on a chain action that failed (the
 * watcher then reports itself off).
 *
 * exit.md 5.4 (rev2nd203 M-2): every penalty sent is kept pending and the
 * outpoint it spends is watched; at every new tip each pending penalty is
 * sent again, until the chain shows that outpoint spent by a transaction
 * buried LW_BURIAL (3, B's default) blocks deep (by the penalty: it
 * confirmed; by anything else: nothing more to send). A spend seen only in a
 * mempool, or fewer blocks deep, keeps it pending (rev2nd203 M-R2-1): a
 * mempool may drop it, a reorganisation may undo it. A chain server down at
 * the breach, or a broadcast the worker gave up on, is sent again at the
 * next block. The same breach reported again is not answered twice. */
int gzp_lwatch_start(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands);

/* A member stopped on version_mismatch (spec/journal.md 5 step 7) with no
 * penalty file to run from: no key store, which is every release build
 * today. While the journal is still open (the keys not yet dropped), the
 * executor calls gzp_lwatch_journal_begin, then gzp_lwatch_journal_record
 * on every record. Of each S3 record it reads the penalty fields (2, 8 and
 * 10, through gzp_lwatch_entry_of), never the snapshot. An S3 is refused
 * and counted missed when it carries an even field this build does not
 * know (gz_node_chan_fields_known: the record is another version's to
 * read), when its penalty fields do not read, or when any penalty fails
 * the penalty file's own checks (gz_chpf_entry_check: each penalty's bytes
 * are the transaction it names, spending the trigger); so is an entry the
 * watcher has no room for. Once the keys are dropped,
 * gzp_lwatch_start_journal runs the watcher from the entries held, exactly
 * as from a penalty file: penalties only, since with no key store there is
 * no watch bundle, so no exit and no deadline; its claims are not logged
 * (the log is sealed under KB), and the version used before watches the
 * chain itself at its next unlock. Its reason: penalty_file_short when
 * anything was missed, otherwise penalties_only (local-api.md 4.7). The
 * executor begins only for a member with no key store; with nothing begun
 * (a key store, whose penalty file the unlocked start opened or made, or a
 * host), gzp_lwatch_start_journal is gzp_lwatch_start. */
void gzp_lwatch_journal_begin(void);
void gzp_lwatch_journal_record(const gz_record_t *r);
/* 1 once begun, with the counts held. */
int gzp_lwatch_journal_held(uint32_t *channels, uint64_t *entries, uint64_t *missed);
int gzp_lwatch_start_journal(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands);
/* Its descriptors for the locked wait's poll (the chain's, and standard
 * input in a test build with test commands), and how soon to come back. */
size_t gzp_lwatch_pollfds(gzp_lwatch_t *w, struct pollfd *fds, size_t cap, int *timeout);
void gzp_lwatch_dispatch(gzp_lwatch_t *w, const struct pollfd *fds, size_t n);
void gzp_lwatch_stop(gzp_lwatch_t *w);
/* What the local API says of a watcher just started (api.h's lw_ fields): the one place they are taken from it. */
struct gzp_api;
void gzp_lwatch_to_api(const gzp_lwatch_t *w, struct gzp_api *api);

/* ---- the unlocked node's side ---- */

/* The penalty-file entry an S3 record of the channel part carries (area
 * 0x0005, the member's), into *e: 1, 0 when the record holds none, -1 when
 * it does not read, -2 when its field 11 names an automatic family other
 * than the penalties, AX-1, or the register compiled in does not admit AX-1
 * (spec/safety-rule.md 3b: never acted on; the locked watcher counts it
 * missed with reason "family"). */
int gzp_lwatch_entry_of(const gz_record_t *r, gz_chpf_entry_t *e);
/* 1 if the penalty-file key (txid, vout, n) is entry e's: the same channel OUTPUT and the same revoked number. Two
 * channels of a solo tree are two outputs of one transaction (channel.md CN-1a), each with its own commitment
 * numbers from 0, so the transaction alone does not tell them apart (the executor's merge of file and journal). */
int gzp_lwatch_entry_same(const uint8_t txid[32], uint32_t vout, uint64_t n, const gz_chpf_entry_t *e);

/* At unlock: every claim of the watcher's log is read and reported
 * "written while locked, not yet checked" (storage 8.7.4 rule 6). The
 * executor gives each to the node (gzp_lwatch_claim), which records it in
 * the journal as written_while_locked and shows it as fact only once the
 * chain shows its penalty (chanpart.c, rev2nd203 M-6); then the log starts
 * again (gzp_pfile_log_reset). Returns how many. */
uint64_t gzp_lwatch_claims_load(gzp_pfile_t *pf);
uint32_t gzp_lwatch_claims_n(void);
const gz_chpf_claim_t *gzp_lwatch_claim(uint32_t i);

#endif

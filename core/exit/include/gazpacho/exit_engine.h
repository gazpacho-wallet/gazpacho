/* The exit engine, tree half (spec/exit.md 6.8; Slice 1.5 plan item P3).
 * Journal areas 0x0007 (Exit) and 0x0008 (Watch). One instance per factory.
 *
 * MEMBER. From the held, signed tree it publishes the member's own path,
 * root kickoff to leaf transaction, one level per block (TRUC, exit.md 4.2):
 * a step is sent only once its parent is confirmed, a step already confirmed
 * (by a sibling, or before a restart) is never sent, and each step goes with
 * its keyless anchor-only child (exit.md 5.2), rebroadcast every block until
 * confirmed (5.4). U-1 and U-2 of exit.md 7.3; signet tests S2 and S3.
 *
 * HOST (INTERIM, exit.md 3.2). It publishes the root kickoff, then sweeps by
 * the host-only timeouts every untouched subtree whose timeout has passed,
 * every confirmed leaf's channel output from H_leaf and its spare liquidity
 * after its delay, never an output with an owed member below (H15). The
 * sweep itself is built and signed outside the core, through the sweep port.
 * E-5, H-2, H-3; signet tests S1 and S4.
 *
 * It watches by outpoint only, decides on the absence of a fact only on a
 * synced view (action.h, SYNCED), classifies every confirmed spend of a
 * watched output (exit.md 8: S1, S2, S3, S8, S9a, S9b) and saves before it
 * sends (runner.h).
 *
 * THE ENGINE RULE. Nothing the chain or the sweep port does is an error: an
 * error means a bug or a corrupt journal.
 *
 * Pure core: strict C11, freestanding, no allocation, no I/O, no writable
 * data of its own; the state is the caller's gz_xe_t (large: allocate it). */
#ifndef GAZPACHO_EXIT_ENGINE_H
#define GAZPACHO_EXIT_ENGINE_H

#include "gazpacho/action.h"
#include "gazpacho/event.h"
#include "gazpacho/exit_cycle.h"
#include "gazpacho/exit_solo.h"
#include "gazpacho/tree.h"

/* ---- limits ------------------------------------------------------------ */

#define GZ_XE_MAX_NODES    GZ_TREE_MAX_NODES          /* the host keeps every tree transaction */
#define GZ_XE_MAX_STEPS    (GZ_TREE_MAX_DEPTH + 2)    /* d fixed kickoffs, the leaf kickoff, the leaf */
/* A signed tree transaction: the unsigned one, the segwit marker and flag,
 * and a witness of one 64-byte item. */
#define GZ_XE_MAX_SIGNED   (GZ_TREE_MAX_TX + 2u + 1u + 1u + 64u)
#define GZ_XE_CHILD_LEN    65u                         /* the anchor-only child (exit.md 5.2) */
#define GZ_XE_MAX_SWEEP    8192u                       /* a signed sweep */
#define GZ_XE_MAX_SWEEP_IN 32u                         /* inputs of one sweep: about 6 KB signed */
#define GZ_XE_MAX_SWEEPS   16u                         /* live sweeps at once (exit.md 6.8) */
#define GZ_XE_MAX_ASKED    32u                         /* refused spends remembered (B0-10); divides 2^32 */
#define GZ_XE_STALE_TIPS   6u                          /* a mempool-only spend asked about again after */
#define GZ_XE_SWEEP_LIFE   6u                          /* tips a sweep may go unseen before it retires */
#define GZ_XE_OLD_SWEEPS   16u                         /* done sweeps still known as the host's */
#define GZ_XE_DEEP         0x40000000u                 /* confirmations of a spend deeper than the view */
#define GZ_XE_FUNDING      0xffffu                     /* parent index: the funding output */
#define GZ_XE_NODE_ENC     74u                         /* bytes of one transaction in exit_plan */
/* The most bytes one call can add to an action list (the plan record of a
 * 256-member tree, with the started record), and the most actions: a save,
 * two broadcasts per step, every watch, a notice. */
#define GZ_XE_MAX_STEP_BYTES   (160u * 1024u)
#define GZ_XE_MAX_STEP_ACTIONS (4u * GZ_XE_MAX_NODES + 4u * GZ_XE_MAX_STEPS + 16u)

/* ---- records (exit.md 6.8; journal.md 9.1) ----------------------------- */

#define GZ_XE_REC_PLAN    0x00070002u
#define GZ_XE_REC_STARTED 0x00070004u
#define GZ_XE_REC_STEP    0x00070006u
#define GZ_XE_REC_ENDED   0x0007000cu
#define GZ_XE_REC_SWEEP   0x00070010u
#define GZ_XE_REC_SWEEP_DONE 0x00070012u
#define GZ_XE_REC_RELEASE 0x00070016u          /* host: outpoints released from the fee hold (P5) */
#define GZ_XE_REC_SEEN    0x00080002u
/* Design 2 (journal.md 9.1, S4 2026-12-08; DESIGN-2-BUILD.md 4.1 piece J1). */
#define GZ_XE_REC_BUNDLE_WRITTEN 0x0007000eu   /* the bundle counter, in the batch that rewrites the bundle */
#define GZ_XE_REC_PAYOUTS_HELD   0x0007001au   /* member: the payouts of its path and its leaf transaction */
#define GZ_XE_REC_FORCE_PLAN     0x0007001cu   /* host: H6's dates per member (piece H2) */
#define GZ_XE_REC_END_LOSS       0x0007001eu   /* host: what it stands to lose at E (piece H2) */
/* exit_spend (B0-10, register rows 234 and 239): one automatic spend of the
 * engine judged by the absolute fee cap (gazpacho/feecap.h), saved in the
 * batch before its first broadcast, or instead of it when refused. Read by
 * the activity ledger, and by the engine's load: a step's is the mark that
 * this engine sent that step itself. Fields: 0
 * scope (32); 2 what (u8 GZ_XE_SPEND_*); 4 txid (32); 6 amount (u64: what it
 * pays out); 8 fee (u64, sat: the whole package's); 10 cap (u64); 12 verdict
 * (u8 GZ_FC_*); 14 at risk (u64: what refusing would leave to another
 * party; 0 none); 16 tip (u32); 18 for a fee bump, the payout it carries
 * (32). */
#define GZ_XE_REC_SPEND          0x0007002cu
#define GZ_XE_SPEND_STEP   1   /* a tree transaction with its anchor-only child */
#define GZ_XE_SPEND_PAYOUT 2   /* a design-2 payout with its anchor-only child (exit.md 6.4) */
#define GZ_XE_SPEND_BUMP   3   /* W2: a child on the member's own output of a payout */
#define GZ_XE_SPEND_SWEEP  4   /* host: a sweep of outputs past their timeouts (6.8) */
#define GZ_XE_SPEND_CHOSEN 5   /* solo tree: the child of a payout the person chose (exit.md 6.4a step 3); field 10 the
                                * confirmed amount, field 18 the payout */
#define GZ_XE_SPEND_CHILD  6   /* a step's wallet child (exit.md 5.4; B0-15): field 18 the step */
/* The node's (core/node/exitslot.c): the member's factory is Live (field 0, the scope). */
#define GZ_XS_REC_LIVE    0x00070020u

/* Step states: local-api.md 16.3's list, counted from `pending` = 1. */
#define GZ_XE_ST_PENDING   1
#define GZ_XE_ST_WAITING   2
#define GZ_XE_ST_DUE       3
#define GZ_XE_ST_SENT      4
#define GZ_XE_ST_CONFIRMED 5
#define GZ_XE_ST_BURIED    6
#define GZ_XE_ST_LAST      6   /* the highest state: a new state moves it (api_exit.h's list must grow; program/api_lobby.c asserts it, check_static.py checks it) */

/* exit_started reasons (exit.md 6.1). */
#define GZ_XE_WHY_USER         1
#define GZ_XE_WHY_DEADLINE     2
#define GZ_XE_WHY_HOST_RECOVER 3
#define GZ_XE_WHY_HOST_AUTO    4   /* the host's engine started by itself (6.8, "The automatic start") */
#define GZ_XE_WHY_PAYOUT       5   /* member, design 2: T_dl >= E (exit.md 6.1 `payout`, 6.4; piece W1) */
#define GZ_XE_WHY_GATE_FAILED  6   /* member: the factory holds a balance and failed the zero-balance gate
                                      (channel.md CN-18; safety-rule.md 12): left alone by the held path */
/* With GZ_XE_WHY_USER only, in a call of gz_xe_begin and gz_xe_may_begin, never saved: the person confirms this path now
 * (or did, below E, for another attempt's). It alone may begin near E; tests/exit/check_begin_callers.py names its users. */
#define GZ_XE_WHY_CONFIRMED 0x80u

/* ended_how. */
#define GZ_XE_END_TREE_PATH_DONE   1
#define GZ_XE_END_HOST_TIMEOUT     2
#define GZ_XE_END_UNEXPLAINED      3
#define GZ_XE_END_HOST_RECOVERED   4
#define GZ_XE_END_FUNDING_SPENT    5
/* Design 2 (exit.md 6.8's exit_ended row, S4 2026-12-08): 1 to 5 keep their
 * numbers; 6 to 14 also name what paid one output (exit_ended field 6). */
#define GZ_XE_END_ALL_SIGNED_CLOSE 6
#define GZ_XE_END_MOVED            7
#define GZ_XE_END_LEFT_ALONE       8
#define GZ_XE_END_FORCED_BY_HOST   9
#define GZ_XE_END_PAID_AT_END_DATE 10
#define GZ_XE_END_DISTRIBUTION     11
#define GZ_XE_END_HOST_AFTER_END   12
#define GZ_XE_END_PENALTY_TAKEN    13
#define GZ_XE_END_VOID_FUNDING     14
#define GZ_XE_END_MIXED            15
#define GZ_XE_END_MAX              15  /* the highest ended_how: a new one moves it (api_exit.h's list must grow; program/api_lobby.c asserts it, check_static.py checks it) */

/* Step kinds (the bundle's B4 kinds, exit_step field 10): the tree's, and
 * design 2's payout (with the shared outpoint it spends) and distribution. */
#define GZ_XE_KIND_FIXED_KICKOFF 1
#define GZ_XE_KIND_LEAF_KICKOFF  2
#define GZ_XE_KIND_LEAF          3
#define GZ_XE_KIND_PAYOUT        4
#define GZ_XE_KIND_DISTRIBUTION  5

/* exit_sweep_done. */
#define GZ_XE_SWEEP_SETTLED 1
#define GZ_XE_SWEEP_DEAD    2
#define GZ_XE_SWEEP_RETIRED 3
#define GZ_XE_SWEEP_HELD    4   /* retired after fee refusals, and an input is now held (6.8) */

/* The fee hold (exit.md 6.8, "A sweep below every server's floor"). */
#define GZ_XE_FEE_HOLD      2u  /* fee retirements that hold an outpoint */

/* The tree profile the host derives from the held tree's bytes (exit.md 6.8,
 * "The host's profile check"; safety-rule.md 12). A plan is made only for
 * an INTERIM tree; 0 is never valid in a plan. */
#define GZ_XE_PROFILE_INTERIM 1

/* spend_seen classes (exit.md 8). */
#define GZ_XE_S1   1
#define GZ_XE_S2   2
#define GZ_XE_S3   3
#define GZ_XE_S8   8
#define GZ_XE_S9A  9
#define GZ_XE_S9B  10

/* ---- the plan ----------------------------------------------------------- */

/* One tree transaction as the engine keeps it. */
typedef struct {
    uint8_t txid[32];          /* internal order */
    uint16_t parent;           /* plan index; GZ_XE_FUNDING for the root kickoff */
    uint8_t parent_vout, kind, depth, n_out;   /* kind: GZ_NODE_*; n_out with the anchor */
    uint16_t first, count;     /* members below it */
    uint32_t cltv;             /* host-only timeout on its input; 0 none */
    uint64_t in_amount;
    uint64_t chan_amount, spare_amount;        /* leaf transactions only */
    uint32_t spare_csv;
    /* Host, leaf transactions: the channel output's own host-leaf height
     * (exit.md 6.8, "The host's profile check"): the node's cltv when the
     * output's script carries the host-only leaf at that height, else 0
     * (never offered). Saved in exit_plan field 20. */
    uint32_t chan_cltv;
} gz_xe_node_t;

typedef struct {
    uint16_t node;             /* plan index */
    uint16_t len;
    uint8_t tx[GZ_XE_MAX_SIGNED];              /* signed */
    /* Derived, never saved: the anchor-only child. */
    uint8_t child[GZ_XE_CHILD_LEN];
    uint8_t child_txid[32];
} gz_xe_step_t;

typedef struct {
    int host;
    uint8_t scope[32];
    gz_outpoint_t funding;
    uint32_t end_height;       /* E */
    uint32_t member;           /* the member's position; 0 for the host */
    gz_exit_consts_t c;
    uint16_t n_nodes, n_steps;
    gz_xe_node_t node[GZ_XE_MAX_NODES];
    gz_xe_step_t step[GZ_XE_MAX_STEPS];
    uint8_t owed[GZ_TREE_MAX_MEMBERS / 8];     /* host: members owed something (H15) */
    uint8_t profile;                           /* host: GZ_XE_PROFILE_INTERIM; member 0 */
    /* Member, a solo tree (exit.md 3.1a): 1, and the channel output's index in the last path transaction (its
     * amount is that node's chan_amount). exit_plan field 22: a build without it refuses the plan. */
    uint8_t solo, chan_vout;
} gz_xe_plan_t;

/* The held, signed tree (exit.md 6.8, "The plan"). `sigs[i]` is node i's
 * final signature. `verify` is required: the program's BIP 340 check of a
 * signed one-input transaction spending (amount, script), 1 valid. */
typedef struct {
    uint8_t scope[32];
    const gz_tree_t *tree;
    const uint8_t (*sigs)[64];
    const uint8_t (*member_keys)[33];          /* tree order */
    const uint8_t *host_key;                   /* host: its factory key (33), for the profile check */
    uint32_t n_members;
    uint32_t end_height;
    gz_exit_consts_t c;
    int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount, const uint8_t script[34]);
    void *verify_ctx;
    /* The member's channel and balance in this factory: the tree half
     * refuses a member holding either (`not_tree_half`). */
    int has_channel;
    uint64_t balance_sat;
    /* Design 2 (piece W1): the tree is a design-2 tree (no timeout on any
     * node, checked here) and its payouts are held, so a member with a
     * channel or a balance is planned; its payouts go to gz_xe_set_payouts. */
    int d2;
    /* Member, with d2: the tree is a solo tree (record 54; exit.md 3.1a), its channel an output of the member's last
     * path transaction. The plan it gives is taken only by an engine with gz_xe_solo_on. */
    int solo;
} gz_xe_tree_in_t;

typedef enum {
    GZ_XE_PLAN_OK = 0,
    GZ_XE_PLAN_ARGUMENT,       /* a NULL input, or a tree over the bounds */
    GZ_XE_PLAN_NOT_OURS,       /* not the member's own key, or not its own one-member leaf */
    GZ_XE_PLAN_BAD_TREE,       /* the transactions do not chain, or are not TRUC with a P2A last */
    GZ_XE_PLAN_BAD_SIGNATURE,  /* the verifier refused a step */
    GZ_XE_PLAN_NOT_TREE_HALF,  /* the member holds a channel or a balance */
    GZ_XE_PLAN_PAYOUT_TREE     /* host: the tree's derived profile is not INTERIM (`payout_tree`) */
} gz_xe_plan_err_t;

/* The member's plan: its own path, root first. */
gz_xe_plan_err_t gz_xe_plan_member(const gz_xe_tree_in_t *in, uint32_t member, const uint8_t own_key[33],
                                   gz_xe_plan_t *out);
/* The host's plan: every tree transaction, the root kickoff its one step.
 * `owed` is the owed snapshot (gz_xe_owed_snapshot), a bitmap of members owed
 * something (member i: bit i % 8 of byte i / 8). Required: NULL is refused
 * (`GZ_XE_PLAN_ARGUMENT`), never read as "nobody owed" (fails closed, D2).
 * The profile is derived from the held tree's bytes first; anything but
 * INTERIM is refused (`GZ_XE_PLAN_PAYOUT_TREE`) and no plan is made. */
gz_xe_plan_err_t gz_xe_plan_host(const gz_xe_tree_in_t *in, const uint8_t *owed, gz_xe_plan_t *out);

/* The host-side profile check alone (exit.md 6.8; safety-rule.md 12):
 * GZ_XE_PROFILE_INTERIM when every tree input below the root carries the
 * host-only timeout leaf (cltv != 0, its Merkle root the leaf rebuilt from
 * cltv and `host_key`), the root spends with none, and every output is one
 * an INTERIM tree has (no payout); 0 otherwise, or for bad arguments. */
int gz_xe_profile_host(const gz_tree_t *t, const uint8_t host_key[33]);

/* ---- the owed snapshot (host, H15; exit.md 6.8 "The owed snapshot") ------ */

#define GZ_XE_OWED_NO      0   /* the channel side knows the member is owed nothing */
#define GZ_XE_OWED_YES     1
#define GZ_XE_OWED_UNKNOWN 2   /* any answer but NO counts as owed */

/* The composite's hook on the channel side: member i's state. */
typedef int (*gz_xe_owed_fn)(void *ctx, uint32_t member);

/* Build the snapshot for `n_members`, failing closed: a NULL hook, or any
 * answer but GZ_XE_OWED_NO, sets the member's bit. Members from n_members
 * up are left clear. */
void gz_xe_owed_snapshot(gz_xe_owed_fn fn, void *ctx, uint32_t n_members, uint8_t out[GZ_TREE_MAX_MEMBERS / 8]);

/* The hook until a channel engine exists: no channels, so nobody owed. */
int gz_xe_owed_no_channels(void *ctx, uint32_t member);

/* ---- the sweep port (host) ---------------------------------------------- */

#define GZ_XE_OUT_INPUT   1    /* a tree transaction's input: the whole subtree */
#define GZ_XE_OUT_CHANNEL 2    /* a leaf transaction's output 0 */
#define GZ_XE_OUT_SPARE   3    /* a leaf transaction's output 1 */

typedef struct {
    gz_outpoint_t outpoint;
    uint64_t amount;
    uint32_t lock;             /* the host-only timeout height; 0 none */
    uint32_t csv;              /* the relative delay, blocks (the spare); 0 none */
    uint16_t node;             /* the plan index it belongs to */
    uint8_t what;              /* GZ_XE_OUT_* */
} gz_xe_sweep_in_t;

/* Program-supplied, over the host's signer and wallet. `sweep` builds and
 * signs ONE transaction spending exactly in[0..n) in that order through
 * the host-only leaf, input i's sequence in[i].csv when it is not 0, lock
 * time `locktime`, paying the host's wallet at `rate` sat/kvB (the rate of
 * exit_started, or of the inputs' exit_release). Returns 1 and the signed
 * bytes, or 0 (an outcome: retried at the next tip).
 *
 * `fee_rate` (optional) is the wallet's on-chain fee setting in sat/kvB, read
 * at an automatic start; NULL or 0 means GZ_XE_RATE_DEFAULT. */
typedef struct {
    int (*sweep)(void *ctx, const uint8_t scope[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t locktime,
                 uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len);
    uint32_t (*fee_rate)(void *ctx);
    void *ctx;
    /* Member, design 2 (exit.md 5.3 and 6.4 step 2; piece W2), optional: a
     * child of a held payout spending the member's own output of it
     * (`txid`, `vout`, worth `amount`), signed with the member's payout key,
     * version 3, paying `fee` and the rest to the member's own script.
     * Returns 1 and the signed bytes, or 0 (locked, or no key: the engine
     * then sends nothing to replace a conflicting spend). The engine checks
     * the bytes: one input, that outpoint, one output to the payout's own
     * script worth amount - fee (B0-1 fix round 3, revkp3b L4: checked again
     * when the child is read back from the journal). */
    int (*bump)(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t amount,
                uint64_t fee, uint8_t *tx, size_t cap, size_t *tx_len);
    /* Member, optional (B0-1 fix round 4, revkp4b L4): the program's BIP 340
     * check of a signed one-input transaction spending `amount` locked by
     * `script`, as gz_xe_tree_in_t's `verify`. A child read back from the
     * journal is sent again only if it passes against the payout's own
     * output; without this port, or failing it (or not the payout's own), the
     * child and its bid are dropped, never the journal: the payout goes on
     * with its anchor-only child and bids anew. The engine checks the
     * child's witness first: one item of 64 bytes (a key-path signature,
     * SIGHASH_DEFAULT), as the node's xs_verify does (fix round 5, revkp5a
     * L4); a port must still check the signature itself, never only the
     * last 64 bytes. A port that sets `bump` sets this too: gz_xe_init
     * refuses one without it (B0-1 follow-up, revkp6b L3), as each start
     * would drop its children and set its bids back to the estimate's first. */
    int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount, const uint8_t script[34]);
    /* Optional (exit.md 5.4 as reworked, B0-15; REPLACEMENT-CYCLING.md 7.3):
     * a wallet child of the step `txid`, spending its anchor (`vout`, worth
     * `anchor`) and a confirmed coin the wallet reserved for the exit,
     * version 3, lock time `locktime`, paying `fee` and the rest back to the
     * wallet. Returns 1, the signed bytes and *coin (the coin's value), or 0
     * (no such coin, or locked): the step then goes with its anchor-only
     * child. The engine checks the bytes: version 3, that lock time, the
     * anchor among its inputs, outputs worth anchor + coin - fee, at most
     * 153 vB. With it, every step goes with a wallet child at the estimate,
     * a fresh txid every tip, never a climb (members never climb, D-cycle-3;
     * the host's climb is gazpacho/exit_hostpath.h). */
    int (*child)(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t anchor,
                 uint64_t fee, uint32_t locktime, uint8_t *tx, size_t cap, size_t *tx_len, uint64_t *coin);
    /* The fee estimate for confirmation within `blocks` (the plan's A),
     * sat/kvB, read afresh at every tip (5.4 rule 2); optional, NULL or 0:
     * none (the start rate, 0.11 sat/vB). */
    uint32_t (*estimate)(void *ctx, uint32_t blocks);
} gz_xe_port_t;

#define GZ_XE_CHILD_RING 8u    /* the wallet children remembered per step (their txids) */

/* W2: the incremental relay fee the replacement is sized for, sat/kvB: 1
 * sat/vB, Bitcoin Core 28.x and 29.0's (exit.md 5.5); and the keyed child's
 * size the first bid assumes (V_c, 111 vB, terms.md TM-3). */
#define GZ_XE_INCR_RELAY   1000u
#define GZ_XE_CHILD_VSIZE  111u
/* exit.md 5.4's fee budget on a payout's own-output child where no
 * competitor pays the member anything: a quarter of the member's amount in
 * it (the kickoff payout against a leaf transaction stuck in a mempool, KP;
 * any payout of the member's own stuck below the wallet's estimate). */
#define GZ_XE_PAY_BUDGET_DIV 4u
/* exit.md 5.4's CLIMB: the tips a payout of the member's own waits in a
 * mempool, below the wallet's estimate, before its child is replaced by one
 * on its own output, and between later raises (B0-1). */
#define GZ_XE_CLIMB        1u
/* The largest child a TRUC transaction may have (BIP 431: 1,000 vB): the
 * worst pin a host's leaf transaction can carry. The kickoff payout's bid
 * against it, once its anchor-only package is refused for its fee, pays the
 * wallet's estimate on the leaf transaction's vsize and a child this size,
 * on top of the leaf transaction's own fee: a pinned package below the
 * estimate pays less than that, so it is replaced at once (B0-1 fix rounds
 * 1 and 2, KP 4, revkp2b L1, RD2-15f (ii)). */
#define GZ_XE_PIN_VSIZE    1000u
/* The longest wait, in tips, before a payout refused for anything but its
 * fee is sent again: after 1, 2, 4, then every 8 (B0-1 fix round 2,
 * revkp2b M1, D-b012-15). Such a refusal never raises the bid. */
#define GZ_XE_RETRY_MAX    8u
#define GZ_XE_MAX_BUMP     512u   /* a signed child of one P2TR input */

#define GZ_XE_RATE_DEFAULT 100u   /* sat/kvB: 0.1 sat/vB, the wallet's Slice 1 setting (local-api.md 18) */

/* ---- the held payouts (payouts_held; see below) ---- */
#define GZ_XE_MAX_HELD     (GZ_TREE_MAX_DEPTH + 4u)   /* the distribution, a tree payout per level, the kickoff
                                                      * payout (B0-1), channel, spare */
#define GZ_XE_HELD_MAX_TX  (GZ_PAYOUT_TX_MAX + 2u + 1u + 1u + 64u)   /* a payout with its witness */

typedef struct {
    uint8_t kind;                    /* GZ_PAYOUT_DISTRIBUTION, _TREE, _CHANNEL, _SPARE */
    gz_outpoint_t spent;
    uint8_t txid[32];
    uint16_t own_index;              /* the member's output in it */
    uint64_t own_amount;
    uint16_t len;
    uint8_t tx[GZ_XE_HELD_MAX_TX];   /* fully signed */
    uint8_t child[GZ_XE_CHILD_LEN];  /* its anchor-only child */
} gz_xe_held_payout_t;

/* Large (about 200 kB): allocate it. */
typedef struct {
    uint8_t scope[32];
    gz_outpoint_t funding;
    uint32_t end_height;             /* E */
    uint32_t member;
    uint16_t n;
    gz_xe_held_payout_t p[GZ_XE_MAX_HELD];
    uint16_t leaf_len;
    uint8_t leaf[GZ_XE_MAX_SIGNED];  /* the member's leaf transaction, signed */
    uint8_t work[GZ_XE_HELD_MAX_TX]; /* scratch for the checks (not in the record) */
} gz_xe_held_t;

/* ---- the engine's state -------------------------------------------------- */

/* What the chain view has said about one watched outpoint. Memory only. */
typedef struct {
    uint8_t watched, synced;
    uint8_t known;             /* a spender was reported (txid watch: a confirmation) */
    uint8_t recorded;          /* spend_seen saved for rec_spender */
    uint8_t failed;            /* WATCH_FAILED: spent (confirmed) deeper than the view follows */
    uint8_t noted;             /* its exit_watch_failed notice given */
    uint8_t zero_known;        /* zero_tip holds */
    uint8_t left;              /* the node's own transaction, reported spending it, has left the chain and the
                                  mempools (GZ_CHAIN_OUTPOINT_UNSPENT; review rev2nd191 F1) */
    uint8_t doubt;             /* member: a replaced tip made its count impossible, and the source has not told it
                                  since: its watch is set again before anything is decided */
    uint8_t gate;              /* its answer holds decisions (every watch but an anchor's) */
    uint8_t spender[32];
    uint32_t conf, height;
    uint32_t zero_tip;         /* the tip of a 0-confirmation report */
    uint8_t rec_spender[32];
} gz_xe_fact_t;

typedef struct {
    int used;
    uint8_t txid[32];
    uint16_t len;
    uint8_t tx[GZ_XE_MAX_SWEEP];
    uint16_t n_in;
    gz_outpoint_t in[GZ_XE_MAX_SWEEP_IN];
    uint32_t last_bcast, born_tip;
    int bcast_known;
    uint32_t last_seen;        /* the last tip it was seen spending an input, in a block or a
                                  mempool; born_tip until then (review B of #104, M-1) */
    uint8_t fee_refused;       /* its last broadcast was refused with class `fee` (6.8) */
} gz_xe_sweep_t;

/* One sweepable outpoint's fee hold (6.8): its fee retirements (memory,
 * rebuilt from exit_sweep_done and exit_release) and its release rate. */
typedef struct {
    uint8_t fee_count;         /* fee retirements since its last release; held at GZ_XE_FEE_HOLD */
    uint32_t rate;             /* the rate of its latest exit_release; 0 none (the start's rate) */
} gz_xe_hold_t;

/* ---- the solo tree's end-date walk (exit.md 6.4a; solo-4 part 2a) --------- */

/* What the wallet's own fee servers say of one payout at this block: up to GZ_XSO_MAX_SERVERS entries in `srv` (the
 * same server at the same place every time), their number returned; 0 none. NULL port: none, so the payout goes with
 * its anchor-only child alone. Every server is of the wallet's own list, never one the host suggests. */
typedef struct {
    int (*observe)(void *ctx, const uint8_t scope[32], const gz_outpoint_t *spent, const uint8_t payout_txid[32],
                   uint32_t tip, gz_xso_server_t srv[GZ_XSO_MAX_SERVERS]);
    void *ctx;
} gz_xe_solo_port_t;

typedef struct { uint8_t known; uint32_t tip; uint8_t hash[32]; } gz_xe_block_t;   /* a block something was done at */

#define GZ_XE_SOLO_REC (GZ_XSO_MAX_OWN * 32u + 256u)   /* the largest payout_hold */

#define GZ_XE_SOLO_LATE_SAY 3u   /* blocks a source may be late before the log says so */

/* The walk's state, the caller's memory (about 300 kB; allocate it), beside the engine so that an engine without a
 * solo tree carries none of it. */
typedef struct {
    gz_xso_params_t params;
    gz_xso_limits_t lim;                       /* the fee help setting's limits */
    gz_xe_solo_port_t port;
    uint8_t ready;                             /* st[] initialised from the held payouts */
    uint8_t has_due;
    uint16_t due;                              /* the payout the last block's decision was about */
    gz_xe_block_t run[GZ_XE_MAX_HELD];         /* the block payout j was decided at: once a block */
    gz_xe_block_t pushed[GZ_XE_MAX_HELD];      /* and pushed at */
    gz_xe_block_t asked;                       /* the block the last watches were set at: their answers are due in it */
    uint8_t late;                              /* the watches the due payout rests on: 0 answered, 1 not, 2 not and said */
    uint32_t late_since;                       /* since which tip */
    uint8_t waits_said;                        /* exit_waits_end_date noted this incarnation */
    uint8_t told[GZ_XE_MAX_HELD];              /* unexplained_spend noted for its output this incarnation */
    gz_xe_fact_t ptx[GZ_XE_MAX_HELD];          /* payout j's own txid, watched once its output's watch failed */
    gz_xso_state_t st[GZ_XE_MAX_HELD], was;    /* was: the state before a child that could not be signed */
    gz_xso_obs_t obs;
    gz_xso_limits_t lim_now;
    gz_xso_decision_t dec;
    uint8_t rec[GZ_XE_SOLO_REC];
} gz_xe_solo_t;

typedef struct {
    uint8_t scope[32];
    gz_xe_port_t port;
    gz_xe_solo_t *solo;                        /* gz_xe_solo_on; NULL: a solo plan or record is refused */
    int have_plan, started, ended;
    uint8_t reason, ended_how;
    uint32_t started_tip;                      /* exit_started's tip; 0 before */
    uint32_t rate;                             /* host: the sweeps' rate from exit_started */
    gz_batch_id_t started_at;                  /* the batch exit_started was loaded from; 0 none */
    gz_xe_plan_t plan;
    uint32_t tip;
    int tip_known, tip_synced;
    uint8_t tip_hash[32];
    size_t n_watches, n_unsynced;
    gz_xe_fact_t in[GZ_XE_MAX_NODES];          /* node i's input */
    gz_xe_fact_t chan[GZ_XE_MAX_NODES];        /* leaf transactions: output 0 */
    gz_xe_fact_t spare[GZ_XE_MAX_NODES];       /* and output 1 */
    gz_xe_fact_t anchor[GZ_XE_MAX_STEPS];      /* step i's anchor */
    gz_xe_fact_t txw[GZ_XE_MAX_NODES];         /* node i's txid, watched once its input's watch failed */
    /* The fee hold of each sweepable outpoint: node i's input, its channel
     * output and its spare (a leaf node has three). */
    gz_xe_hold_t hold_in[GZ_XE_MAX_NODES], hold_chan[GZ_XE_MAX_NODES], hold_spare[GZ_XE_MAX_NODES];
    struct {
        uint8_t state;                         /* journaled: 0, SENT, CONFIRMED or BURIED */
        uint8_t ours;                          /* this engine sent it itself, back from its exit_spend at a start;
                                                  a reorganisation journals SENT for anybody's */
        uint8_t late;                          /* exit_step_late noted this incarnation */
        uint8_t held;                          /* exit_step_held_back noted this incarnation */
        uint8_t at_risk;                       /* unexplained_spend noted this incarnation (audit A, M1) */
        uint8_t spare_wait;                    /* exit_leaf_wait_spare noted this incarnation (rev2nd193 M3) */
        uint32_t refused;                      /* tips with a refused broadcast, this incarnation */
        uint32_t refused_tip;                  /* the tip of the last one counted */
        int refused_tip_known;
        int bcast_known;
        uint32_t last_bcast;                   /* the tip it was last broadcast at */
        uint64_t pkg_fee;                      /* the dearest package it was sent in, back from its exit_spend */
    } st[GZ_XE_MAX_STEPS];
    gz_xe_sweep_t sweep[GZ_XE_MAX_SWEEPS];     /* live sweeps */
    uint8_t old_sweep[GZ_XE_OLD_SWEEPS][32];   /* the txids of the last done sweeps (a ring) */
    size_t n_old, old_next;
    uint32_t port_tip, slot_tip;               /* the tip of the last port call; of the last no-slot notice */
    int port_tip_known, slot_tip_known;
    uint64_t dropped;                          /* counted: reports nobody needs */
    uint64_t port_refused;                     /* counted: sweeps the port failed or got wrong */
    uint8_t scratch[GZ_XE_MAX_STEP_BYTES];     /* the records of one save */
    uint8_t work[GZ_XE_MAX_SWEEP];
    /* Work space kept off the stack (the sanitizer build's isolation check). */
    uint8_t work2[GZ_XE_MAX_SWEEP];
    uint8_t rec[GZ_XE_MAX_SWEEP + 128u];
    gz_xe_sweep_in_t cand[GZ_XE_MAX_SWEEP_IN];
    /* Member, design 2 (pieces W1 and W2): the held payouts (payouts_held),
     * what the channel owes the member now, and each payout's state. */
    int have_held;
    uint64_t owed_sat;
    uint8_t owed_known;                        /* gz_xe_set_owed called since init (memory only; qr193 M1) */
    struct {
        uint8_t state;                         /* journaled: 0, SENT, CONFIRMED or BURIED */
        uint8_t held;                          /* exit_step_held_back noted this incarnation */
        uint8_t conflict_noted;                /* payout_conflict_kept noted this incarnation */
        int bcast_known;
        uint32_t last_bcast;
        uint32_t refused, refused_tip;
        int refused_tip_known;
        uint64_t bump_fee;                     /* W2: the child's fee of the last bid; 0 none */
        uint32_t bump_tip;
        uint32_t sent_tip;                     /* the tip it was first sent at this incarnation; 0 unknown */
        /* B0-1 fix rounds 1 and 2: refused by the node at again_tip for its fee, so the next bid is
         * made at once, in that tip; the last own-output child sent (resent each tip in place of the
         * anchor-only one) and whether the node refused it for its fee (the next bid climbs past it);
         * the fee cap the last bid was asked at (no new bid until the cap changes). The last child, its
         * bid and the ask are read back from the bumps' exit_spend at a start (D-b012-17); the rest is
         * memory only. Refused for any other class: other_n such refusals in a row, and the tip
         * before which the payout is not sent again (D-b012-15). */
        uint8_t again;
        uint32_t again_tip;
        uint8_t bump_refused;
        uint8_t asked;
        uint64_t asked_cap;
        uint8_t child_txid[32];
        size_t child_len;
        uint8_t child[GZ_XE_MAX_BUMP];
        uint8_t other_n;
        uint32_t retry_tip;
        /* B0-1 fix round 3 (revkp3b M2, revkp3a L1; D-b012-20): the member's own bids the node refused for
         * their fee, each bid counted once (no climb past a refused bid once A are counted), read back from
         * the bumps' exit_spend at a start (field 23); whether the last bid is counted yet. The height the
         * payout's input was last seen confirmed at: a change ends the backoff (revkp3a L2; memory only). */
        uint32_t bids_refused;
        uint8_t bid_counted;
        uint32_t in_height;
    } pst[GZ_XE_MAX_HELD];
    uint8_t bump[GZ_XE_MAX_BUMP];
    uint8_t ended_note;
    gz_xe_held_t held;
    /* B0-10 (row 239): the absolute fee cap its automatic spends are judged
     * by (gz_xe_set_fee_cap; GZ_FC_DEFAULT_SAT from gz_xe_init); the spends
     * refused, restored from their exit_spend at load, so a refusal is saved
     * once per txid (GZ_XE_MAX_ASKED kept, the oldest goes); and the last
     * refused sweep's candidates, rate and cap, not offered again as they are. */
    uint64_t fee_cap;
    uint8_t asked[GZ_XE_MAX_ASKED][32];
    uint32_t n_asked;
    uint8_t sweep_asked;
    uint64_t sweep_asked_key;
    /* B0-15 (exit.md 5.4 as reworked): each step's wallet children, their
     * txids back from their exit_spend at load. */
    struct {
        uint64_t fee;                          /* the last child's fee; 0 none sent */
        uint32_t tip;                          /* the tip it was pushed at */
        int pushed;                            /* a child was pushed (or the fallback sent) at `tip` */
        uint8_t evicted[32];                   /* the last foreign spender of the anchor pushed against */
        uint8_t ring_txid[GZ_XE_CHILD_RING][32];
        uint32_t n_ring;
        uint64_t asked_fee;                    /* the fee last refused by the cap (rev260b L2) */
        uint32_t evict_at;                     /* tip + 1 of the last eviction push (D-cyc-10); 0 none */
    } dc[GZ_XE_MAX_STEPS];
    uint8_t child_none_noted;                  /* exit_child_none given this incarnation */
    uint8_t child_buf[GZ_XE_MAX_BUMP];
} gz_xe_t;

/* GZ_ERR_ARGUMENT without x or scope, or for a port with `bump` and no `verify`. */
gz_status_t gz_xe_init(gz_xe_t *x, const uint8_t scope[32], const gz_xe_port_t *port);

/* The absolute fee cap in sat (gazpacho/feecap.h; 0: GZ_FC_DEFAULT_SAT). Each
 * automatic spend is judged before it is saved or sent: at or under the cap
 * it goes (FC-1). Over it, a tree step or a payout, whose fee was fixed at
 * signing, still goes (FC-0: refusing saves no fee); a fee bump goes while its
 * bid is below the gain (FC-2); a host sweep, whose fee is chosen now and
 * whose lost race only delays the host, is refused and asked (FC-3:
 * exit_spend with verdict GZ_FC_ASK, nothing broadcast, its inputs left free
 * for a later sweep at another rate or cap). */
void gz_xe_set_fee_cap(gz_xe_t *x, uint64_t cap);

/* Refusals of gz_xe_set_plan and gz_xe_begin (*refused). */
#define GZ_XE_REFUSED_STARTED   1   /* already started or ended (`already_exiting`) */
#define GZ_XE_REFUSED_SCOPE     2   /* the plan is for another factory */
#define GZ_XE_REFUSED_NO_TIP    3   /* no tip known yet (`chain_in_doubt`) */
#define GZ_XE_REFUSED_NO_PLAN   4   /* begin with no plan given or held */
#define GZ_XE_REFUSED_PROFILE   5   /* a host plan whose profile is not INTERIM (`payout_tree`) */
#define GZ_XE_REFUSED_NOT_HELD  6   /* release: not started, ended, or an outpoint not held */
#define GZ_XE_REFUSED_PAYOUTS   7   /* payouts: not the member plan's path, or already held; a new plan (set_plan, begin) not the held payouts' path */
#define GZ_XE_REFUSED_FAMILY    8   /* payouts: the register this build compiled does not admit AX-9, the distribution the set holds (spec/safety-rule.md 3b) */
#define GZ_XE_REFUSED_NEAR_END 10   /* begin: nobody confirms it now, and E is within the path's length: the payouts go at E */

/* Save the plan when the factory goes live, and again whenever it changes
 * before the exit starts (journal.md 9.1): appends the save of exit_plan;
 * a later plan replaces the earlier. *refused: 0 saved, or a refusal. A host
 * plan also gets the planned engine's one watch, on the funding outpoint:
 * from then on the engine starts by itself (6.8, "The automatic start"). */
gz_status_t gz_xe_set_plan(gz_xe_t *x, const gz_xe_plan_t *plan, gz_action_list_t *out, int *refused);

/* Start the exit (exit.md 6.3 steps 0 to 2, the tree half; the host's
 * recovery) with `plan`, or with the plan held when it is NULL. Appends the
 * save of exit_plan (when given) and exit_started, and the watches; the
 * plan is fixed from then on. `rate`: the host's sweep rate in sat/kvB,
 * saved in exit_started (required, not 0, for a host plan; ignored for a
 * member's). *refused: 0 started, or a refusal. An exit begun at or after E
 * whose tip is back below it may be begun again, with the plan held (NULL)
 * and any reason but GZ_XE_WHY_PAYOUT (exit.md 6.4, "A tip that goes back"):
 * the person's way out, as its exit then waits for E however far below.
 * GZ_XE_REFUSED_NEAR_END: with the payouts held, below E but within the
 * path's length of it (n x A blocks; exit.md 6.3 step 0), for EVERY reason but
 * GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED, so that no caller can forget it: a
 * root kickoff there voids the distribution for every member. A solo
 * tree's plan (part 2c): GZ_XE_REFUSED_SOLO without gz_xe_solo_on,
 * GZ_XE_REFUSED_PAYOUTS while its payouts are not held. */
gz_status_t gz_xe_begin(gz_xe_t *x, const gz_xe_plan_t *plan, uint8_t reason, uint32_t rate, gz_action_list_t *out,
                        int *refused);
/* 1 when gz_xe_begin with `reason` would not be refused for what has begun or for how near E is: never started, or
 * started at or after E with the tip below it now, and, unless the person confirms it now, at a tip farther below E than
 * the path is long, answered whole when the exit begins again (exit.md 6.3 step 0; 6.4, "A tip that goes back"); nearer,
 * the payouts at E are the way. */
int gz_xe_may_begin(const gz_xe_t *x, uint8_t reason);
/* 1 while an exit started at or after E runs: its payouts, not the path (exit.md 6.4). */
int gz_xe_at_end(const gz_xe_t *x);

/* The cooperative close buried at depth B (spec/close.md 8; journal.md
 * exit_ended): exit_ended with ended_how 6 joins the batch at `save_at` of
 * `out` (the one holding close_status 5; SIZE_MAX: a batch of its own), and
 * every watch of the engine is dropped. No exit_started is written: a close
 * is not an exit (the load rule takes ended_how 6 alone). Also after a start
 * (a member that began to leave alone and whose close won). *refused:
 * GZ_XE_REFUSED_STARTED when it has already ended, else 0. */
gz_status_t gz_xe_end_closed(gz_xe_t *x, gz_action_list_t *out, size_t save_at, int *refused);

/* The factory's funding is void (spec/exit.md C-9 step 2: a funding input spent by another transaction, buried):
 * the tree and every payout can never be used. exit_ended with ended_how 14 (void_funding) is saved, with no
 * exit_started (as the close's 6: nothing was published; the load rule takes 14 alone too), and every watch of the
 * engine is dropped. Also after a start. *refused: GZ_XE_REFUSED_STARTED when it has already ended, else 0. */
gz_status_t gz_xe_end_void(gz_xe_t *x, gz_action_list_t *out, int *refused);

/* Release held outpoints (6.8, "Release"): after a start, every one of
 * ops[0..n) held below the floor. Appends the save of exit_release (the
 * composite puts it in the batch with the spent preview id); their counts
 * reset and their sweeps are made at `rate` from the next synced tip, and
 * again after a restart. *refused: 0, or GZ_XE_REFUSED_NOT_HELD. */
gz_status_t gz_xe_release(gz_xe_t *x, const gz_outpoint_t *ops, size_t n, uint32_t rate, gz_action_list_t *out,
                          int *refused);

/* ---- the preview (host; exit.md 6.8 "The preview"; D6) ------------------- */

#define GZ_XE_PV_MAX_TX  (3u * GZ_XE_MAX_NODES + 1u)   /* every sweepable outpoint alone, and the kickoff */
#define GZ_XE_PV_MAX_IN  (3u * GZ_XE_MAX_NODES)

#define GZ_XE_PV_TREE  1   /* the root kickoff (its bytes are the plan's step 0) */
#define GZ_XE_PV_SWEEP 2

/* Why an outpoint is held (local-api.md 15.6 `held[].why`). */
#define GZ_XE_HELD_OWED        1   /* member_owed */
#define GZ_XE_HELD_WATCH       2   /* watch_failed */
#define GZ_XE_HELD_ELSEWHERE   3   /* spent_elsewhere */
#define GZ_XE_HELD_FLOOR       4   /* below_floor */
#define GZ_XE_HELD_NO_LEAF     5   /* a channel output without the host leaf: never the host's */

typedef struct {
    uint8_t kind;                  /* GZ_XE_PV_* */
    uint32_t tip;                  /* the tip it is sent at (valid_from_tip); mined from tip + 1 */
    uint32_t locktime, rate;       /* a sweep's */
    uint32_t first_in, n_in;       /* a sweep's inputs: in[first_in .. first_in + n_in) */
    uint64_t amount_in;
} gz_xe_pv_tx_t;

typedef struct {
    gz_outpoint_t outpoint;
    uint16_t node;
    uint8_t what;                  /* GZ_XE_OUT_* */
    uint8_t why;                   /* GZ_XE_HELD_* */
} gz_xe_pv_held_t;

/* Large (about 300 KB): allocate it. */
typedef struct {
    uint32_t tip;                  /* the tip it was computed at */
    uint32_t start_tip;            /* the tip the engine starts (or started) at */
    int started;                   /* the engine had started already */
    uint32_t first_valid;          /* the first tip at which a transaction is listed; 0 none */
    size_t n_tx, n_in, n_held;
    gz_xe_pv_tx_t tx[GZ_XE_PV_MAX_TX];
    gz_xe_sweep_in_t in[GZ_XE_PV_MAX_IN];
    gz_xe_pv_held_t held[GZ_XE_PV_MAX_IN];
    /* Work space of the walk (the core allocates nothing). */
    uint32_t w_height[GZ_XE_MAX_NODES];        /* the block node i's transaction is (assumed) mined in; 0 none */
    uint8_t w_state[3][GZ_XE_MAX_NODES];       /* each sweepable outpoint's state in the walk */
    uint32_t w_slot[GZ_XE_MAX_SWEEPS];         /* the tip each busy sweep slot frees at; 0 free */
} gz_xe_schedule_t;

typedef enum {
    GZ_XE_PV_OK = 0,
    GZ_XE_PV_ARGUMENT,             /* NULL, or not a host engine */
    GZ_XE_PV_NO_PLAN,              /* `no_recovery_plan` */
    GZ_XE_PV_PAYOUT,               /* `payout_tree` */
    GZ_XE_PV_IN_DOUBT,             /* `chain_in_doubt`: no synced tip, a watch not answered, or a
                                      planned engine whose funding is spent (its start or end is due) */
    GZ_XE_PV_ENDED                 /* `nothing_to_recover`: the recovery has ended */
} gz_xe_pv_err_t;

/* The schedule the engine follows from `x`'s state if nothing else happens
 * on chain: no new spends, every transaction it sends mined in the next
 * block, the program unlocked at every tip. `start_now`: for an engine not
 * started, 1 starts it at the tip (the recover call), 0 at the automatic
 * start. Shares the due test with the engine (one function). Pure: `x` is
 * not changed. `tip` must be the engine's synced tip. */
gz_xe_pv_err_t gz_xe_preview_host(const gz_xe_t *x, uint32_t tip, int start_now, gz_xe_schedule_t *out);

/* The automatic start's first rule: (the smallest cltv among the root
 * kickoff's outputs) - A; 0 when the plan has none. */
uint32_t gz_xe_auto_begin(const gz_xe_plan_t *p);

/* The composite's engine interface (core/node/engine.h): load, resume and
 * handle. Load takes the engine's own records for its scope and ignores
 * every other record. */
gz_status_t gz_xe_load(void *e, const gz_record_t *rec, gz_batch_id_t at);
gz_status_t gz_xe_resume(void *e, gz_action_list_t *out, int *more);
gz_status_t gz_xe_handle(void *e, const gz_event_t *ev, gz_action_list_t *out);

/* Read-only views. The step's local-api.md 16.3 state (GZ_XE_ST_*), 0 out
 * of range. Ended: 1 and *how, or 0. */
int gz_xe_step_state(const gz_xe_t *x, size_t i);
int gz_xe_has_ended(const gz_xe_t *x, uint8_t *how);

/* ---- payouts_held (journal.md 9.1, 0x0007001a; piece J1) ---------------------
 * Member, design 2: every payout of its payout path (exit.md 3.3) and the
 * distribution transaction, each fully signed with its txid, the outpoint it
 * spends, the member's own output (index, amount) and its anchor-only child;
 * and the member's leaf transaction, fully signed (the only spend of the leaf
 * kickoff's output into it). One per acked design-2 attempt, never replaced;
 * saved in the round-outcome batch before round_ack (piece G2). An
 * engine holds the set of its plan's attempt; an embedding that follows a lobby with several acked attempts keeps
 * each one's set, and gives the engine the one its plan needs (gz_xe_use_payouts). Fields (TLV,
 * big-endian): 0 scope (32); 2 funding outpoint (36: txid, index u32); 4 E
 * (u32); 6 member position (u32); 8 the payouts, one after another, each:
 * kind (u8, GZ_PAYOUT_*), spent outpoint (36), txid (32), own output index
 * (u16), own amount (u64), length (u16), the signed bytes, the child (65);
 * 10 the leaf transaction, signed. */
/* (the held payouts' types are above, before the engine's state) */

typedef enum {
    GZ_XE_HELD_OK = 0,
    GZ_XE_HELD_ARGUMENT,             /* NULL, or a member out of range */
    GZ_XE_HELD_PATH,                 /* not exactly the payouts of the member's path (or a buffer short) */
    GZ_XE_HELD_BAD_TX,               /* a payout's bytes are not the payout's (gz_payout_tx) */
    GZ_XE_HELD_BAD_SIGNATURE,        /* the verifier refused a payout or the leaf transaction */
    GZ_XE_HELD_FAMILY                /* spec/safety-rule.md 3b: the register this build compiled does not admit the
                                      * distribution (AX-9); nothing is made */
} gz_xe_held_err_t;

/* A solo tree has no leaf transaction (journal.md 9.4): there leaf_sig is NULL, the set holds none, and the record
 * has no field 10. gz_xe_held_decode refuses such a record; an engine with gz_xe_solo_on reads it. */
/* Build the record's contents for member `own` of the design-2 tree `t`,
 * whose payouts are `ps` (gz_tree_payouts) with the proposal's `scripts`:
 * the payouts it is among the members of (the distribution, its tree
 * payouts, its channel payout and its spare payout when there is one), in
 * ps's order, each with its final signature payout_sigs[j] (j its index in
 * ps) checked by `verify` against the output it spends; and its leaf
 * transaction with leaf_sig. Nothing else is accepted. */
/* spec/safety-rule.md 3b and 3b.1 (review b H-1): 1 when the register this build compiled admits every family a
 * held set carries: the payouts (AX-5), the distribution (AX-9) and the leaf transaction (AX-8). Each entry point
 * of a held set asks it first: gz_xe_held_make (GZ_XE_HELD_FAMILY), gz_xe_set_payouts (GZ_XE_REFUSED_FAMILY),
 * gz_xe_load of payouts_held (GZ_ERR_VERSION: another build's record, nothing of it acted on) and the locked
 * watcher's bundle, gz_xb_entry (GZ_XB_FAMILY). */
int gz_xe_held_admitted(void);

/* 0 when an exit_plan or a payouts_held is of a form this software does not know: it has an even field none of the
 * forms here has, or it is a solo tree's and the caller does not load one (`solo` 0). 1 for every other record, a
 * malformed one too: that is damage, and gz_xe_load says so. */
int gz_xe_form_known(const gz_record_t *rec, int solo);

gz_xe_held_err_t gz_xe_held_make(const uint8_t scope[32], const gz_tree_t *t, const gz_payouts_t *ps,
                                 const uint8_t (*scripts)[34], uint32_t own, const uint8_t (*payout_sigs)[64],
                                 const uint8_t leaf_sig[64],
                                 int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount,
                                               const uint8_t script[34]),
                                 void *verify_ctx, gz_xe_held_t *out);
/* The record's bytes: the length, or 0 if `cap` is short. */
size_t gz_xe_held_encode(const gz_xe_held_t *h, uint8_t *buf, size_t cap);
/* Read a record back. 1, or 0 for a corrupt record: a field missing or
 * unknown, a kind out of range, not exactly one distribution and one
 * channel payout, more than one spare, a payout whose bytes do not parse as
 * a signed version-3 one-input transaction spending its outpoint with lock
 * time E and a 240-sat P2A last, whose txid is not the one named, whose own
 * output is the anchor or holds another amount, or whose child is not the
 * anchor-only child of its anchor; a leaf transaction that is not signed. */
int gz_xe_held_decode(const uint8_t *bytes, size_t len, gz_xe_held_t *out);

/* The bundle's B4 path entry of one held payout (exit.md 6.6 and draft 2
 * 5.6): 2 index (u8), 4 kind (u8: 4 payout, 5 distribution), 6 the signed
 * bytes, 8 anchor_vout (u8), 10 anchor_child (65), and for a payout the
 * shared outpoint it spends (field 14 here; see the PR's report). A payout
 * whose lock time is not E is refused (0), at write and at read. `work`
 * (cap bytes, GZ_XE_HELD_MAX_TX is enough) is the check's scratch. */
size_t gz_xe_bundle_payout(gz_xe_held_t *h, size_t i, uint8_t *buf, size_t cap);
int gz_xe_bundle_payout_check(const uint8_t *entry, size_t len, uint32_t end_height, uint8_t *work, size_t cap);

/* journal.md 9.1: exit and design-2 records are never compacted while
 * their factory is not ended or dead. 1: this record must be kept. */
int gz_xe_keep_record(uint32_t type, int factory_ended_or_dead);

/* ---- the payout procedure (member, design 2; exit.md 6.4; pieces W1, W2) --------
 * Built on tentative owner decisions (2026-12-07). With a member plan and
 * its held payouts, the engine starts by itself at the first synced tip at
 * or above E (`exit_started` reason GZ_XE_WHY_PAYOUT; back below E it sends
 * nothing new of the tree and waits for E again), and from that tip a
 * started member engine runs 6.4 instead of its path: the distribution
 * transaction while the funding output is unspent (never the root kickoff);
 * else, down the path, the payout of the first shared output not spent by a
 * confirmed path transaction, the kickoff payout on the leaf kickoff's
 * output included (B0-1: never the leaf transaction while it is held); the
 * leaf transaction where the leaf kickoff's output has no payout held (a
 * one-member leaf only in a factory signed before B0-1); then
 * the channel and spare payouts. Each with its
 * anchor-only child, saved `exit_step` (kind 4 payout with field 12, or 5)
 * before it is sent, sent again at every tip until confirmed, `buried` at
 * B. A payout of the member's own sent and not mined, in a mempool or
 * refused by the node (a relay or mempool floor above its package; B0-1;
 * exit.md 5.3, 5.4): with the ports `bump` and `fee_rate`, once GZ_XE_CLIMB
 * tips have passed (at once on a fee refusal) and the estimate needs more than
 * the anchor-only child gives, the payout with a child on the member's own
 * output, as one package, at ceil(estimate x (vsize + 111) / 1000) less the
 * payout's fee; then every GZ_XE_CLIMB tips, while the estimate is above
 * the last child or the node refused it for its fee (until A of its bids
 * were refused for their fee), max(estimate, a quarter more, the
 * last + the incremental relay fee on 111 vB); never above a quarter of the
 * member's amount; the spare only while its own output exceeds ten times
 * the child's fee (exit.md 6.4 step 3; B0-1 fix round 4: under rule 0 it
 * would otherwise sit at 1.34 sat/vB through the host's 144-block CSV).
 * Over the fee cap the child is asked
 * once per cap (FC-3) and the payout sent on as it is; a later bid within
 * the cap is sent. Each tip the payout goes
 * again with the last child it was sent with; refused for anything but its
 * fee, after a backoff of 1, 2, 4, then GZ_XE_RETRY_MAX tips, at the same
 * bid, the backoff ended by an accepted broadcast or a new confirmation of
 * its input. The last child, its bid, the count of its refused bids and an
 * ask are read back at a start. A
 * shared output spent only in a mempool by another transaction (W2):
 * the payout and a child on the member's own output (port `bump`) as one
 * package, the child's fee climbing a quarter a tip from the first bid that
 * out-pays the competitor's known fee plus the incremental relay fee, never
 * above the GAIN: the member's amount in this payout less what the
 * competitor pays it (the next payout down for the path's own transaction,
 * the owed balance for any spend of the channel output; for any other
 * spender of a path input nothing, as it may be a close the member co-signed
 * that pays it). The kickoff payout against the leaf transaction (B0-1, KP):
 * its anchor-only package first, at once, which replaces an unbumped leaf
 * transaction (and is all a locked watcher, without the `bump` port, sends);
 * refused for its fee (a pinned leaf transaction), in the same tip a child
 * paying the leaf transaction's fee plus the estimate on its vsize and a
 * GZ_XE_PIN_VSIZE child's, plus the incremental relay fee on the package,
 * then a quarter more after each fee refusal, never above a quarter of the
 * whole payout (a ceiling, not the gain; B0-1 fix round 4 reverts round 3's
 * D-b012-21, which held it at 510); over the fee cap the bid is judged
 * against what waiting can lose, the kickoff payout less what the member
 * secures without the host once the leaf transaction confirms: b, what the
 * host's commitment pays it (gz_xe_set_owed; 0 unknown), at most the
 * channel payout, and never the spare payout (it races the host's CSV), so
 * the bid goes while it is below that and is asked once per cap otherwise.
 * With
 * no gain nothing is sent and the competitor is left to confirm. Once every
 * payout ending the walk is buried (or its output went elsewhere, B deep):
 * `exit_ended` with each payout received (field 6). */

/* Hold the member's payouts (exit.md 6.6): appends the save of
 * payouts_held. *refused: 0, GZ_XE_REFUSED_SCOPE, GZ_XE_REFUSED_STARTED (the
 * exit started or ended, as the load refuses payouts_held after
 * exit_started), or GZ_XE_REFUSED_PAYOUTS (a host plan, payouts already held,
 * or not exactly the payouts of the held member plan's path). */
gz_status_t gz_xe_set_payouts(gz_xe_t *x, const gz_xe_held_t *h, gz_action_list_t *out, int *refused);
/* The set of the attempt whose plan is held or is about to be, read back from its own payouts_held or saved with its
 * ack already: taken in place of the one held, which was another attempt's; NULL: none. Nothing is saved. 1, or 0 with
 * nothing changed: of another scope, or the exit started or ended (its own set stays). gz_xe_set_plan and gz_xe_begin
 * then judge a plan against it, as the load does. */
int gz_xe_use_payouts(gz_xe_t *x, const gz_xe_held_t *h);
/* gz_xe_held_decode as engine `x` reads its own records: a solo set too, when the walk is on (gz_xe_solo_on). */
int gz_xe_held_read(const gz_xe_t *x, const uint8_t *bytes, size_t len, gz_xe_held_t *out);
/* A member's exit as before its first plan, for another completed creation of the same lobby (docs/notes/d2-open.md 6.5,
 * EA-2): the plan, the payouts, the start and all that was sent are forgotten; the scope, the port, the fee cap, what is
 * owed and the tip stay. A solo tree's walk (gz_xe_solo_on) stays on, with nothing of its payouts; b, the other
 * creation's channel's, is to be told again. Nothing is saved: the plan taken next is. `out` NULL: at a load, with no
 * watch set. 1, or 0 with nothing changed: ended, or a host's. */
int gz_xe_set_aside(gz_xe_t *x, gz_action_list_t *out, gz_status_t *st);
/* 1 when the set is exactly the payouts of member plan `p`'s path: the same factory, funding, E, member and leaf. */
int gz_xe_payouts_fit(const gz_xe_t *x, const gz_xe_plan_t *p, const gz_xe_held_t *h);
/* What the channel owes the member now (b; memory, set by the channel side
 * at every change, and again after every start). W2's gain on the channel
 * output is measured from it; never told since gz_xe_init, the gain is 0 and
 * the channel payout is not bumped (fail closed; qr193 M1). The solo walk:
 * tell it after a start before the first tip is handed in, or the person's
 * earlier choice may go into the race again (D-solo4b-17). */
void gz_xe_set_owed(gz_xe_t *x, uint64_t owed_sat);

/* ---- the solo tree's end-date walk (member; exit.md 6.4a; solo-4 part 2a) -------
 * Built on tentative owner decisions; every number is gz_xso_params_default's [TENTATIVE, owner to confirm].
 * Between gz_xe_init and the first plan or record, the caller hands the engine the walk's memory, the parameters
 * (NULL: the defaults), the person's fee help setting (NULL: the default preset) and the servers' port (NULL: none).
 * The member's node calls it (core/node/exitslot.c) only in a build that loads a solo tree (GZ_CT_SOLO), which no
 * program is yet (tests/exit/check_solo_unreachable.py): without it a solo plan is
 * refused (GZ_XE_REFUSED_SOLO) and a saved one is another build's (GZ_ERR_VERSION). A leaf-pair plan in an engine
 * with it keeps the walk of exit.md 6.4, unchanged.
 *
 * From the first synced tip at or above E, once per block:
 *   1. one payout is due: the distribution while the funding output is unspent, else the payout of the first output
 *      down the path that no confirmed path transaction spends. Never a transaction of the path, and no payout below
 *      E, after a reorganisation too;
 *   2. gz_xso_tip decides the child; its bytes, H, its txid and its exit_spend (what 3, the person's 5) are in ONE
 *      save before its first broadcast;
 *   3. the payout is pushed, whatever was answered before: with the child the wallet holds (the same bytes), or its
 *      anchor-only one. No back-off, and no second child in a block.
 * While a watch the due payout rests on (from the funding output down to the first unspent one) is unanswered nothing
 * is decided, what was sent is pushed again, and after GZ_XE_SOLO_LATE_SAY blocks the log says so. In the race at the
 * channel output no child goes above gz_xe_solo_race_cap, one signed before the race neither: then the anchor-only
 * one, which takes nothing from the member. A confirmed spend of a path
 * output by a transaction the plan does not know is said once and never ends the walk.
 *
 * Leaving before E (exit.md 6.3; part 2c): gz_xe_begin by the person, a deadline or the failed gate sends the path's
 * tree transactions, root first, each once its parent is confirmed, again at every block. Nothing of the path goes, or
 * goes again, once the steps still missing and the commitment after them would take A blocks each to E or past it (6.3
 * step 0): the exit then waits for E, where the walk above starts at whatever output the path left unspent. With the
 * path done the engine waits too: the member's commitment is not its to send (SOLO-TREE.md D-solo4c-1). It never ends
 * below E. */
#define GZ_XE_REFUSED_SOLO 9   /* a solo plan without gz_xe_solo_on */
gz_status_t gz_xe_solo_on(gz_xe_t *x, gz_xe_solo_t *solo, const gz_xso_params_t *params, const gz_xso_setting_t *setting,
                          const gz_xe_solo_port_t *port);
/* The race after the end date, at the channel output: the most the wallet may bid against the host's commitment, the
 * channel payout's output less b, which the commitment pays the member anyway: the host's penalty and never the
 * member's own balance. It holds for a new child, one already held, and the person's choice once b is told. 0 while b
 * is not known (fails closed; the person may choose then). THE ONE PLACE this choice is made. */
uint64_t gz_xe_solo_race_cap(uint64_t own_amount, int owed_known, uint64_t owed_sat);
/* The sat limit of an automatic child under the absolute fee cap (0: none). The cap judges the whole package, the
 * payout's own fee included, so a child at a preset's limit near or above the cap would be asked about and never sent.
 * The limit is what the cap leaves beside the payout's fee, whatever the preset: that child is sent, and what a limit
 * above the cap would add is asked about once in each run. `max_sat` as it is when the cap leaves nothing. THE ONE PLACE. */
uint64_t gz_xe_solo_fit_cap(uint64_t max_sat, uint64_t payout_fee, uint64_t fee_cap);
/* The person's choice on the payout due at this block (local-api.md 16.3a): GZ_XSO_* codes, gz_xso_preview's and
 * gz_xso_confirm's, NOT_HELD when no payout was decided at this block, and NOT_POSSIBLE above the race cap. A confirm
 * that is OK saves the child, the choice and the exit_spend (what 5) in one batch, then sends. */
int gz_xe_solo_preview(const gz_xe_t *x, gz_xso_preview_t *pv);
gz_status_t gz_xe_solo_confirm(gz_xe_t *x, const gz_xso_preview_t *pv, uint64_t amount, const uint8_t request_id[16],
                               gz_action_list_t *out, int *code);
/* Where a solo plan's early exit stands, for a screen and for whoever locks the wallet: a locked one sends no step (the
 * bundle holds none), so an exit under way (`leaving`) stops until the unlock or E. 1, or 0: no solo plan, or ended. */
typedef struct {
    uint8_t steps, confirmed;                  /* the path's tree transactions, and those on chain from the root down */
    uint8_t leaving;                           /* begun, below E, and a step is due */
    uint8_t waits;                             /* begun, below E, and nothing more goes before E */
    uint32_t last_start;                       /* the last tip at which a whole path is still begun: E - (steps + 1) A - 1 */
} gz_xe_solo_leave_t;
int gz_xe_solo_leaving(const gz_xe_t *x, gz_xe_solo_leave_t *l);
/* Payout j's procedure state, or NULL. */
const gz_xso_state_t *gz_xe_solo_state(const gz_xe_t *x, size_t j);

/* Payout j's state (GZ_XE_ST_SENT, _CONFIRMED, _BURIED; 0 not sent or out of range). */
int gz_xe_payout_state(const gz_xe_t *x, size_t j);

/* Transaction helpers (exposed for the tests). The anchor-only child of
 * a parent whose anchor is (txid, vout); the transaction without its
 * witness (1, or 0 if it does not parse as one transaction). */
void gz_xe_anchor_child(const uint8_t txid[32], uint32_t vout, uint8_t out[GZ_XE_CHILD_LEN]);
int gz_xe_strip_witness(const uint8_t *tx, size_t len, uint8_t *out, size_t cap, size_t *out_len,
                        int *had_witness);

#endif

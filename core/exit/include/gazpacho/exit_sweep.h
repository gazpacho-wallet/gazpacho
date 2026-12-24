/* The member's sweeps after leaving alone on its own commitment (spec/exit.md
 * 6.3 step 7, U-1 step 4; docs/design-2026-12/UPSTREAM-COMPARE.md X-9 and
 * X-10, D-upcmp-7). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers.
 *
 * After the member's own commitment confirms, two kinds of output belong to
 * it and to nobody else while the state is unrevoked, each behind its own
 * relative delay (the commitment's W_host, BIP 68 counted from the block
 * that confirmed its parent):
 *   - its delayed to_local (the whole balance), parent: the commitment;
 *   - output 0 of each second-stage HTLC transaction of that commitment
 *     (HTLC-success of a payment it received, HTLC-timeout of one it sent),
 *     parent: that HTLC transaction.
 * This core decides, at every tip, for one channel:
 *   - WHEN: an output is due once its parent has at least B confirmations
 *     and tip + 1 >= conf + csv (the next block may hold the sweep). A sweep
 *     is never offered for broadcast earlier (gz_xsw_may_send), after a
 *     restart or a reorganisation included: a reorganised parent that
 *     confirms again restarts its delay from its new height.
 *   - WHAT: every output due at the same tip goes in one sweep (a batch:
 *     each parent is buried, so a reorganisation deep enough to undo one is
 *     beyond B), to one destination of the member's own wallet, one output.
 *   - THE FEE: from the swept value, at the wallet's estimate for 144 blocks
 *     ("confirms within a day"), clamped to [floor, ceiling]; no estimate:
 *     nothing is built (no deadline: the outputs are the member's alone).
 *     The whole fee is judged by the absolute fee cap as a spend with no
 *     deadline (gazpacho/feecap.h FC-1, FC-3): over the cap it is asked,
 *     never built.
 *   - DUST AND UNECONOMIC OUTPUTS (D-sweeps-4): an output is swept only if
 *     value >= its fee alone (a one-input sweep at the rate) + 330. Any
 *     other is listed, never dropped: state UNECONOMIC with its value and
 *     the rate, tried again at every tip, so it is swept once fees fall.
 *   - SAVE POINTS: a built sweep is saved (the member_sweep record) before
 *     its first broadcast; it is broadcast at every tip until it has B
 *     confirmations, then saved RETURNED with its height. A restart at any
 *     point resumes from the record: a sweep built and not saved is built
 *     again; a saved one is signed again (same txid: the txid does not
 *     commit to the witness) and sent once due.
 *   - RELEASE BUILDS (D-sweeps-1): with no signer purpose for sweeps
 *     (params.enabled 0) nothing is built; every due output shows
 *     NOT_ENABLED: "sweeping is not enabled in this release; your coins are
 *     waiting and safe: only your key can spend them".
 *
 * [MILESTONE-ONLY] MT-83 (proposed): this core is run by the regtest driver
 * (tests/regtest/sweep_regtest.c) and the unit tests only; the member
 * program does not yet publish its own commitment (SL2-D3a), so it has no
 * caller there, and the member_sweep record is kept by the driver in a file.
 * Real 1.0: the member program runs it from SL2-D3a's exit, the record in
 * the journal (spec/journal.md 9.1, 0x00070030), the signing through signer
 * purpose 0x0612 once the owner allows it (D-sweeps-1).
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. */
#ifndef GZ_EXIT_SWEEP_H
#define GZ_EXIT_SWEEP_H

#include <stddef.h>
#include <stdint.h>

#define GZ_XSW_MAX_ITEMS 16u     /* to_local and up to 15 second stages (a channel holds 4 + 4 payments) */
#define GZ_XSW_MAX_SWEEPS 16u
#define GZ_XSW_DUST 330u         /* P2TR dust (channel.md 4.6): no sweep output below it */
#define GZ_XSW_RATE_MAX 100000000ull   /* 100,000 sat/vB in sat/kvB: no rate above it is believed */
/* The weight of a sweep without its inputs: version, input count (< 253),
 * output count, one 34-byte output (8 + 1 + 34), locktime, all times 4,
 * plus the segwit marker and flag. */
#define GZ_XSW_BASE_WEIGHT 214u
/* spec/journal.md 9.1: the member's sweeps (proposed; MT-83: kept in a file by the driver until the journal). */
#define GZ_XSW_REC_MEMBER_SWEEP 0x00070030u

typedef enum {
    GZ_XSW_OK = 0,
    GZ_XSW_ARGUMENT,      /* NULL, a count or value out of range */
    GZ_XSW_STATE,         /* the call does not fit the state (no candidate, a sweep that is not live) */
    GZ_XSW_CORRUPT        /* a record that does not decode, or names an output this channel does not have */
} gz_xsw_err_t;

/* The kinds of output swept. */
enum { GZ_XSW_TO_LOCAL = 1, GZ_XSW_SECOND_SUCCESS = 2, GZ_XSW_SECOND_TIMEOUT = 3 };

/* One output of the member's, known from its own commitment (the wallet's
 * builder computes these; wallet/sweep gzs_items). */
typedef struct {
    uint8_t kind;          /* GZ_XSW_TO_LOCAL, ... */
    uint8_t txid[32];      /* its parent, internal byte order */
    uint32_t vout;
    uint64_t value;
    uint32_t csv;          /* its relative delay (the commitment's W_host) */
    uint32_t weight;       /* the weight its input adds to a sweep, signed form */
} gz_xsw_item_t;

/* A sweep's saved states. */
enum { GZ_XSW_S_SAVED = 1, GZ_XSW_S_RETURNED = 2, GZ_XSW_S_DEAD = 3 };

/* One sweep: saved (member_sweep) before its first broadcast. */
typedef struct {
    uint8_t txid[32];
    uint32_t mask;         /* the items it spends (bit i: item i) */
    uint64_t fee;          /* paid from the swept value */
    uint64_t amount;       /* its one output: the sum of the items less the fee */
    uint64_t rate;         /* sat/kvB it was built at */
    uint32_t built_tip;
    uint32_t dest_index;   /* the receive index of the member's own wallet it pays (D-sweeps-2) */
    uint8_t state;         /* GZ_XSW_S_* */
    uint32_t height;       /* RETURNED: the height that confirmed it */
} gz_xsw_sweep_t;

typedef struct {
    uint8_t n_items;
    gz_xsw_item_t item[GZ_XSW_MAX_ITEMS];
    uint8_t n_sweeps;
    gz_xsw_sweep_t sweep[GZ_XSW_MAX_SWEEPS];
    /* this run only, never saved */
    uint8_t cand_built;    /* a candidate built (gz_xsw_built) and not yet saved */
    gz_xsw_sweep_t cand;
    uint32_t sent_tip[GZ_XSW_MAX_SWEEPS];   /* the tip each was last offered for broadcast at, this run */
    uint8_t sent_any[GZ_XSW_MAX_SWEEPS];
} gz_xsw_t;

/* The wallet's rules. */
typedef struct {
    uint32_t B;            /* confirmations that bury a parent and a sweep (signet 3) */
    uint64_t floor_rate;   /* the relay floor, sat/kvB (test networks: 100, 0.1 sat/vB) */
    uint64_t ceiling_rate; /* the wallet's rate ceiling, sat/kvB */
    uint64_t cap;          /* the absolute fee cap in force, sat (gz_fc_cap) */
    uint8_t enabled;       /* 1: a signer that signs sweeps; 0: release builds (D-sweeps-1) */
} gz_xsw_params_t;

/* Signet's: B 3, floor 100, ceiling 50,000 sat/kvB (50 sat/vB), cap 10,000 sat, not enabled. */
void gz_xsw_params_signet(gz_xsw_params_t *p);

/* What the chain says at this tip. */
typedef struct {
    uint32_t tip;
    uint32_t conf[GZ_XSW_MAX_ITEMS];        /* each item's parent's confirmation height on the best chain; 0: none */
    uint8_t gone[GZ_XSW_MAX_ITEMS];         /* the parent can never confirm: a conflicting spend of its input buried */
    uint32_t sweep_conf[GZ_XSW_MAX_SWEEPS]; /* each saved sweep's confirmation height; 0: none */
    uint8_t sweep_conflict[GZ_XSW_MAX_SWEEPS]; /* an input of the sweep spent by another transaction, buried */
    uint64_t estimate;                      /* sat/kvB for a confirmation within 144 blocks; 0: no estimate */
} gz_xsw_view_t;

/* ---- the items ---- */

void gz_xsw_init(gz_xsw_t *s);
/* Add an output (idempotent by outpoint: the same output twice is one item).
 * GZ_XSW_ARGUMENT for a kind out of range, a value of 0 or above 21e6 BTC,
 * a csv of 0 or above 0xFFFF, a weight of 0 or above 4,000, or no room. */
gz_xsw_err_t gz_xsw_add_item(gz_xsw_t *s, const gz_xsw_item_t *it);

/* The first block that may hold a sweep of item i: conf + max(csv, B) (its
 * delay met and its parent buried at the tip before); 0 while the parent is
 * unconfirmed or gone. */
uint32_t gz_xsw_back_at(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i);

/* 1 if every input of saved sweep k may be in the next block (BIP 68: tip +
 * 1 >= conf + csv for each, its parent confirmed and not gone). The only
 * test gz_xsw_next uses before GZ_XSW_A_SEND; exported so the caller can
 * assert it again at the broadcast. */
int gz_xsw_may_send(const gz_xsw_t *s, const gz_xsw_view_t *v, uint32_t k);

/* The fee of a sweep of the items in `mask` at `rate` sat/kvB:
 * ceil(rate x vsize / 1000), vsize = ceil((GZ_XSW_BASE_WEIGHT + the items'
 * weights) / 4). 0 on a bad argument. */
uint64_t gz_xsw_fee(const gz_xsw_t *s, uint32_t mask, uint64_t rate);

/* The rate a new sweep is built at: the estimate clamped to [floor,
 * ceiling]; 0 with no estimate (nothing is built). */
uint64_t gz_xsw_rate(const gz_xsw_params_t *p, uint64_t estimate);

/* ---- the next action ---- */

typedef enum {
    GZ_XSW_A_NONE = 0,
    GZ_XSW_A_BUILD,        /* build and sign the sweep of `mask` at `rate`, `fee`, paying `amount`; then gz_xsw_built */
    GZ_XSW_A_SAVE,         /* save the record with the candidate (before any broadcast); then gz_xsw_saved */
    GZ_XSW_A_SEND,         /* broadcast saved sweep `sweep` (rebroadcast each tip until buried) */
    GZ_XSW_A_SAVE_DONE     /* save sweep `sweep` as `state` (RETURNED at `height`, or DEAD); then gz_xsw_saved */
} gz_xsw_act_t;

typedef struct {
    uint8_t kind;          /* gz_xsw_act_t */
    uint8_t sweep;
    uint32_t mask;
    uint64_t rate, fee, amount;
    uint8_t state;
    uint32_t height;
} gz_xsw_action_t;

/* The next thing to do at this tip, one at a time, in this order: save a
 * built candidate; record a sweep buried (B confirmations) or dead; send
 * each saved sweep that may be sent and was not offered at this tip; build
 * the next sweep. GZ_XSW_A_NONE when nothing is left at this tip. A SEND
 * marks the sweep offered for this tip (this run only). */
gz_xsw_err_t gz_xsw_next(gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, gz_xsw_action_t *a);

/* After GZ_XSW_A_BUILD: the built sweep's txid and destination index
 * become the candidate. GZ_XSW_STATE if `a` is not a BUILD. */
gz_xsw_err_t gz_xsw_built(gz_xsw_t *s, const gz_xsw_action_t *a, const uint8_t txid[32], uint32_t dest_index);

/* After GZ_XSW_A_SAVE or GZ_XSW_A_SAVE_DONE was written: the state moves on. */
gz_xsw_err_t gz_xsw_saved(gz_xsw_t *s, const gz_xsw_action_t *a);

/* ---- the record (member_sweep; spec/journal.md 9.1) ----
 * Version 1, then per sweep: txid, its inputs' outpoints, fee, amount, rate,
 * built tip, destination index, state and height. `with_cand` 1 writes the
 * candidate as a saved sweep too (the SAVE action's record). Decoding maps
 * each outpoint to the channel's items (added first); an unknown outpoint,
 * an output in two live sweeps, or a sum that disagrees is GZ_XSW_CORRUPT. */
#define GZ_XSW_REC_MAX (2u + (GZ_XSW_MAX_SWEEPS + 1u) * (32u + 1u + GZ_XSW_MAX_ITEMS * 36u + 33u))
gz_xsw_err_t gz_xsw_encode(const gz_xsw_t *s, int with_cand, uint8_t *out, size_t cap, size_t *len);
gz_xsw_err_t gz_xsw_decode(gz_xsw_t *s, const uint8_t *in, size_t len);

/* ---- the screen (the exit view; local-api.md 16.3, owed: MT-83) ---- */

typedef enum {
    GZ_XSW_V_WAITING = 1,  /* its parent is not confirmed */
    GZ_XSW_V_MATURING,     /* "your coins come back to your wallet at block N" (N = back_at) */
    GZ_XSW_V_DUE,          /* due now; a sweep is being built */
    GZ_XSW_V_SENT,         /* in a saved sweep, not yet buried: "returning X sat in transaction T" */
    GZ_XSW_V_RETURNED,     /* "returned: X sat in transaction T" (X the sweep's output) */
    GZ_XSW_V_UNECONOMIC,   /* "N sat: sweeping it costs more than it holds at today's rate; kept, tried again as fees fall" */
    GZ_XSW_V_ASKED,        /* the sweep's fee is over the absolute cap: the person is asked */
    GZ_XSW_V_NO_ESTIMATE,  /* due, no fee estimate: it waits (no deadline) */
    GZ_XSW_V_NOT_ENABLED,  /* release: "sweeping is not enabled in this release; your coins are waiting and safe" */
    GZ_XSW_V_LOST          /* its parent can never confirm, or another transaction spent it */
} gz_xsw_vstate_t;

typedef struct {
    uint8_t state;         /* gz_xsw_vstate_t */
    uint32_t back_at;      /* MATURING (and later): the block from which it can come back */
    uint64_t value;        /* the output's own value */
    uint64_t returned;     /* SENT, RETURNED: the sweep's output (all of its items, less its fee) */
    uint8_t txid[32];      /* SENT, RETURNED: the sweep */
    uint32_t height;       /* RETURNED: the height that confirmed it */
    uint64_t rate;         /* UNECONOMIC: the rate it was judged at */
} gz_xsw_vitem_t;

gz_xsw_err_t gz_xsw_view_item(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i,
                              gz_xsw_vitem_t *out);
/* The sentence the screen shows for a state (English; the interface
 * translates). Never NULL. */
const char *gz_xsw_vstate_text(uint8_t state);

#endif

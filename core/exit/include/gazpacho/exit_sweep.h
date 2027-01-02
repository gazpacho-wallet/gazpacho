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
 *   - WHAT: every due output not in a live sweep and not spent goes in one
 *     sweep, one output. A batch whose fee would pass the absolute fee cap
 *     is SPLIT (fix round 1, M3): the largest outputs first, each added
 *     while the sweep's fee stays within the cap (the wallet's, and never
 *     above GZ_XSW_FEE_SWEEP_MAX, the signer's own default limit); the rest go in the next
 *     sweep at the same tip. Only an output whose own one-input fee passes
 *     the cap waits (ASKED); it never holds back the others.
 *   - WHERE (fix round 1, M2; register row 89, exit.md 3.4 "One allocator"
 *     and 6.8 "The sweep destination"): ONE receive index of the member's
 *     own wallet per channel, taken lazily from the receive mark just
 *     before the first sweep is signed and saved in the record in a batch
 *     of its own (GZ_XSW_A_TAKE_DEST, GZ_XSW_A_SAVE_DEST); every sweep of
 *     the channel, a rebuilt or re-feed one included, pays it. A restore
 *     from the words finds it within the gap (the index is the mark's next
 *     and it is paid).
 *   - THE FEE: from the swept value, at the wallet's estimate for 144 blocks
 *     ("confirms within a day"), clamped to [floor, ceiling]; no estimate:
 *     nothing is built (no deadline: the outputs are the member's alone).
 *     Judged by the absolute fee cap as a spend with no deadline
 *     (gazpacho/feecap.h FC-1, FC-3).
 *   - RE-FEE (fix round 1, M4): a saved sweep still unconfirmed
 *     GZ_XSW_REFEE_GAP blocks after its current version was built is
 *     replaced by a new version of the SAME inputs and destination (the
 *     sweep spends only the member's outputs to itself: replacing it is
 *     safe; every input's nSequence is its delay, below 0xfffffffe, so it
 *     signals replaceability, BIP 125) ONLY when the estimate (clamped to
 *     [floor, ceiling]) rose past its rate by at least the incremental
 *     relay fee or a quarter of the rate, whichever is more. The clock
 *     alone never raises a fee (D-sweeps2-4: the first rule doubled the
 *     rate each day, 14 to 6,900 sat in a week at a steady estimate): a
 *     sweep has no deadline, so a version that waits at a fair rate waits.
 *     The new rate is the estimate itself, never more; its fee is at least
 *     the old fee plus the incremental relay fee on the vsize (BIP 125
 *     rules 3 and 4), at most a quarter of the swept value
 *     (GZ_XSW_REFEE_VALUE_PART: bounded by what the coin is worth), within
 *     the absolute cap and the limits compiled in (GZ_XSW_FEE_SWEEP_MAX a
 *     sweep, GZ_XSW_FEE_INPUT_MAX an output); at most GZ_XSW_MAX_VERSIONS versions. Each
 *     version is saved before its first broadcast; any of them may confirm
 *     and is recognised.
 *   - ONE CHAIN SOURCE (D-sweeps2-5; local-api.md 20.3, "no source's word
 *     is ever believed alone"): the view says whether its facts are the
 *     agreed chain's (view.agreed: two operators' sources agree, or the
 *     one the person accepted, or the own node for what it proves). On a
 *     view that is not, NOTHING IS FINAL AND NO FEE IS SPENT: no sweep is
 *     recorded returned or dead, no output is alerted or shown as lost, no
 *     lookup, no sweep is built and none is re-feed; a built candidate is
 *     still saved and every saved sweep is still sent at each tip (the
 *     fund-protecting direction), whatever that source says of it.
 *   - A SPENT INPUT (fix round 1, H; reviews of #410): the view says, per
 *     output, whether a confirmed transaction spends it and which
 *     (spent_h, spender, spender_ours: the chain source asked per
 *     outpoint; GZ_XSW_A_LOOKUP asks for it when a sweep is refused for a
 *     conflict and nothing is known). A sweep with an input spent by a
 *     transaction that is none of its own versions is DEAD once that spend
 *     is buried; ONLY the spent inputs leave the set, and the others are
 *     rebuilt into a new sweep. The spender is classified: one of this
 *     channel's own sweeps (returned), another copy of this wallet
 *     (spender_ours: every output pays this wallet's own receive chain;
 *     "already returned in transaction T"), or anyone else (a penalty: only
 *     the revocation key spends a delayed output besides the member's own:
 *     TAKEN, an ALERT naming the output and the transaction). A parent that can never confirm (gone) is alerted too.
 *     Each alert is given once, kept in the record across restarts.
 *   - NO GIVE-UP: a dead sweep frees its slot for reuse and counts only
 *     toward a backoff: after the n-th dead sweep in a row the next is built
 *     no earlier than min(2^(n-1), GZ_XSW_BACKOFF_MAX) blocks after the
 *     last death (1, 2, 4, ..., 128, then 144 for ever); a returned sweep
 *     resets n. While any output is unswept and unspent the engine goes on,
 *     after any restart (n and the last death are in the record).
 *   - DUST AND UNECONOMIC OUTPUTS (D-sweeps-4; D-sweeps3-1): an output is
 *     swept only if value >= its fee alone (a one-input sweep at the rate) +
 *     330, and that fee is at most GZ_XSW_FEE_INPUT_MAX sat and at most a
 *     quarter of the value (the limits compiled in, a first version too). Any
 *     other is listed, never dropped: state UNECONOMIC with its value and
 *     the rate, tried again at every tip, so it is swept once fees fall.
 *   - SAVE POINTS: a built sweep (or version) is saved (the member_sweep
 *     record) before its first broadcast; it is broadcast at every tip until
 *     it confirms, then saved RETURNED with its height at B confirmations.
 *     A restart at any point resumes from the record: a sweep built and not
 *     saved is built again; a saved one is signed again (same txid: the
 *     txid does not commit to the witness) and sent once due.
 *   - RETURNED IS LOOKED AT AGAIN (fix round 3; reviews of #410; D-sweeps3-3):
 *     a sweep recorded RETURNED is checked at every agreed tip until its
 *     block is GZ_XSW_DEEP (144) deep. If its current version is then not
 *     confirmed on the view (its block was reorganised away, or the report
 *     that buried it was false), it is saved as SAVED again
 *     (GZ_XSW_A_SAVE_DONE with state SAVED) and is sent again from that tip;
 *     whatever happens to it next follows the rules of a saved sweep. The
 *     caller's view must therefore keep giving sweep_conf (or the spender of
 *     its inputs) for a returned sweep until it is that deep.
 *   - A DEAD SWEEP THAT CONFIRMS AFTER ALL (fix round 3): a sweep recorded
 *     dead on a spend that was later withdrawn (or reorganised away) may
 *     still confirm. Once one of its versions is buried as the spender of
 *     its inputs, and no live sweep holds one of them, it is recorded
 *     RETURNED; the screen shows its coins as returned.
 *   - A REFUSED SIGNATURE (fix round 3; reviews of #410: rev b M4;
 *     D-sweeps3-2): the signer may refuse a BUILD or a BUMP that this core
 *     asked for honestly: today it refuses a destination index 20 or more
 *     ahead of its own receive mark (a wallet that gave out that many
 *     addresses; after a signer restart; signer/chan_sweep.c), and a
 *     restored (frozen) signer signs no sweep. The caller then calls
 *     gz_xsw_refused with the reason. Nothing is built or re-feed for
 *     GZ_XSW_REFUSED_RETRY blocks (saved sweeps are still sent, returns and
 *     deaths still recorded); every output waiting for a sweep shows
 *     REFUSED, an alert, with the reason and the block it is asked again;
 *     then the signer is asked once more. A saved sweep the signer will not
 *     sign again for a broadcast (GZ_XSW_A_SEND) is reported with the same
 *     call and shows REFUSED, with its own reason and the next block, until
 *     it is next offered, at the next tip, or until it is confirmed or an
 *     input of it is spent and it is offered no more (review rev410d, L2).
 *     That refusal is this sweep's
 *     alone (review rev410c of #410, M1): it neither starts nor moves the
 *     wait above, so the other outputs are still built and re-feed. A
 *     refused BUMP is not so: it starts the shared wait, so a re-fee refused
 *     once a day holds back the first sweep of every other output for as
 *     long as it is refused (D-fix410e-1; row 19 of what must be true before
 *     the purpose is switched on, docs/MILESTONE-TEMPORARY.md section 7). This
 *     run only: after a restart the signer is asked again at once. The
 *     coins stay the member's alone.
 *   - RELEASE BUILDS (D-sweeps-1): with no signer purpose for sweeps
 *     (params.enabled 0) nothing is built; every output not yet in a sweep
 *     shows NOT_ENABLED, before its date as well as after (no "at block N"
 *     in a build that cannot sweep): "sweeping is not enabled in this
 *     release; your coins are waiting and safe: only your key can spend
 *     them".
 *
 * [MILESTONE-ONLY] MT-84 (proposed): this core is run by the regtest driver
 * (tests/regtest/sweep_regtest.c) and the unit tests only; the member
 * program does not yet publish its own commitment (SL2-D3a), so it has no
 * caller there, and the member_sweep record is kept by the driver in a file.
 * Real 1.0: the member program runs it from SL2-D3a's exit, the record in
 * the journal (spec/journal.md 9.1, 0x00070030), the alerts as exit events
 * (local-api.md 16.3), the signing through signer purpose 0x0612 once the
 * owner allows it (D-sweeps-1).
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. */
#ifndef GZ_EXIT_SWEEP_H
#define GZ_EXIT_SWEEP_H

#include <stddef.h>
#include <stdint.h>

#define GZ_XSW_MAX_ITEMS 16u     /* to_local and up to 15 second stages (a channel holds 4 + 4 payments) */
#define GZ_XSW_MAX_SWEEPS 16u    /* slots: a dead sweep's slot is reused, so a live sweep always finds one */
#define GZ_XSW_MAX_VERSIONS 8u   /* versions of one sweep (re-fee by replacement): seven rises of the estimate */
#define GZ_XSW_DUST 330u         /* P2TR dust (channel.md 4.6): no sweep output below it */
#define GZ_XSW_RATE_MAX 100000000ull   /* 100,000 sat/vB in sat/kvB: no rate above it is believed */
#define GZ_XSW_REFEE_GAP 6u      /* blocks a version waits unconfirmed before the next may replace it */
#define GZ_XSW_REFEE_STEP_PART 4u   /* a new version only when the estimate is a quarter (or the increment) above */
#define GZ_XSW_REFEE_VALUE_PART 4u  /* a re-feed sweep's fee is at most a quarter of the value it sweeps */
#define GZ_XSW_BACKOFF_MAX 144u  /* the longest wait after dead sweeps in a row, blocks; never a stop */
#define GZ_XSW_DEEP 144u         /* a returned sweep is looked at again until its block is this deep (D-sweeps3-3) */
#define GZ_XSW_REFUSED_RETRY 144u   /* blocks before a refused signature is asked for again (D-sweeps3-2) */
/* THE FEE LIMITS COMPILED IN (fix round 3; D-sweeps3-1, [CRITICAL]). The same figures bind the engine here and
 * the signer's check (wallet/sweep gzs_check, purpose 0x0612), so neither builds what the other refuses, and
 * no setting, restart or number of requests moves them:
 *   - a sweep pays at most GZ_XSW_FEE_INPUT_MAX sat for each output it spends (7,000: a to_local swept alone,
 *     138 vB, at the 50 sat/vB ceiling pays 6,900);
 *   - and at most one part in GZ_XSW_FEE_VALUE_PART of the value it sweeps (a quarter), a first version too;
 *   - one sweep pays at most GZ_XSW_FEE_SWEEP_MAX sat (the absolute fee cap's default; the signer's default).
 * A channel has at most GZ_XSW_CHANNEL_OUTPUTS such outputs (its to_local and the second stages of 4 + 4
 * payments), and each is spent once, so ALL the sweeps of one channel together pay at most
 * GZ_XSW_FEE_CHANNEL_MAX = 63,000 sat, and never more than a quarter of what they sweep: the true worst case. */
#define GZ_XSW_FEE_INPUT_MAX 7000u
#define GZ_XSW_FEE_VALUE_PART 4u
#define GZ_XSW_FEE_SWEEP_MAX 10000u
#define GZ_XSW_CHANNEL_OUTPUTS 9u
#define GZ_XSW_FEE_CHANNEL_MAX (GZ_XSW_CHANNEL_OUTPUTS * GZ_XSW_FEE_INPUT_MAX)
/* The weight of a sweep without its inputs: version, input count (< 253),
 * output count, one 34-byte output (8 + 1 + 34), locktime, all times 4,
 * plus the segwit marker and flag. */
#define GZ_XSW_BASE_WEIGHT 214u
/* spec/journal.md 9.1: the member's sweeps (proposed; MT-84: kept in a file by the driver until the journal). */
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

/* An earlier version of a sweep (replaced by a higher fee; it may still confirm). */
typedef struct {
    uint8_t txid[32];
    uint64_t fee;
    uint64_t rate;
    uint32_t built_tip;
} gz_xsw_ver_t;

/* One sweep: saved (member_sweep) before its first broadcast. The figures
 * are those of its CURRENT version (SAVED: the newest; RETURNED: the one
 * that confirmed); `old` holds the others. */
typedef struct {
    uint8_t txid[32];
    uint32_t mask;         /* the items it spends (bit i: item i); the same for every version */
    uint64_t fee;          /* paid from the swept value */
    uint64_t amount;       /* its one output: the sum of the items less the fee */
    uint64_t rate;         /* sat/kvB it was built at */
    uint32_t built_tip;
    uint8_t state;         /* GZ_XSW_S_* */
    uint32_t height;       /* RETURNED: the height that confirmed it */
    uint8_t n_old;
    gz_xsw_ver_t old[GZ_XSW_MAX_VERSIONS - 1u];
} gz_xsw_sweep_t;

/* The destination's states (WHERE above). */
enum { GZ_XSW_DEST_NONE = 0, GZ_XSW_DEST_TAKEN = 1, GZ_XSW_DEST_SAVED = 2 };

typedef struct {
    uint8_t n_items;
    gz_xsw_item_t item[GZ_XSW_MAX_ITEMS];
    uint8_t n_sweeps;      /* slots in use, dead ones included */
    gz_xsw_sweep_t sweep[GZ_XSW_MAX_SWEEPS];
    uint8_t dest_state;    /* GZ_XSW_DEST_* */
    uint32_t dest_index;   /* the channel's one receive index (TAKEN or SAVED) */
    uint8_t strikes;       /* dead sweeps in a row since the last return (saturates at 255) */
    uint32_t strike_tip;   /* the tip the last one was found dead at */
    uint32_t alerted;      /* bit i: item i's lost-output event was given (kept across restarts) */
    /* this run only, never saved */
    uint8_t refused;       /* GZ_XSW_R_*: the signer refused the last BUILD or BUMP asked for; 0: it did not */
    uint32_t refused_tip;  /* the tip it refused at: asked again GZ_XSW_REFUSED_RETRY blocks later */
    uint32_t refused_send; /* bit k: the signer refused to sign saved sweep k again for its last broadcast */
    uint8_t refused_send_why[GZ_XSW_MAX_SWEEPS];   /* GZ_XSW_R_*: why, while bit k is set */
    uint8_t cand_built;    /* a candidate built (gz_xsw_built) and not yet saved */
    uint8_t cand_bump;     /* 1: the candidate is a new version of sweep cand_slot */
    uint8_t cand_slot;
    gz_xsw_sweep_t cand;
    uint32_t sent_tip[GZ_XSW_MAX_SWEEPS];   /* the tip each was last offered for broadcast at, this run */
    uint8_t sent_any[GZ_XSW_MAX_SWEEPS];
    uint32_t look_tip[GZ_XSW_MAX_SWEEPS];   /* the tip a lookup was last asked for each, this run */
    uint8_t look_any[GZ_XSW_MAX_SWEEPS];
} gz_xsw_t;

/* The wallet's rules. */
typedef struct {
    uint32_t B;            /* confirmations that bury a parent, a sweep and a spend (signet 3) */
    uint64_t floor_rate;   /* the relay floor, sat/kvB (test networks: 100, 0.1 sat/vB) */
    uint64_t ceiling_rate; /* the wallet's rate ceiling, sat/kvB */
    uint64_t incr_rate;    /* the incremental relay fee a replacement pays on its vsize, sat/kvB (1,000) */
    uint64_t cap;          /* the absolute fee cap in force, sat (gz_fc_cap) */
    uint8_t enabled;       /* 1: a signer that signs sweeps; 0: release builds (D-sweeps-1) */
} gz_xsw_params_t;

/* Signet's: B 3, floor 100, ceiling 50,000 sat/kvB (50 sat/vB), increment
 * 1,000, cap 10,000 sat, not enabled. */
void gz_xsw_params_signet(gz_xsw_params_t *p);

/* What the chain says at this tip. */
typedef struct {
    uint32_t tip;
    uint32_t conf[GZ_XSW_MAX_ITEMS];        /* each item's parent's confirmation height on the best chain; 0: none */
    uint8_t gone[GZ_XSW_MAX_ITEMS];         /* the parent can never confirm: a conflicting spend of its input buried */
    uint32_t sweep_conf[GZ_XSW_MAX_SWEEPS]; /* each saved sweep's CURRENT version's confirmation height; 0: none */
    uint8_t sweep_conflict[GZ_XSW_MAX_SWEEPS]; /* a broadcast of the sweep refused for a spent or conflicting input */
    /* Per output (the chain source asked per outpoint): the height of the confirmed transaction that spends
     * item i on the best chain (0: unspent, or not known), its txid, and whether every output of it pays this
     * wallet's own receive chain (another copy of this wallet: wallet/sweep gzs_pays_own). */
    uint32_t spent_h[GZ_XSW_MAX_ITEMS];
    uint8_t spender[GZ_XSW_MAX_ITEMS][32];
    uint8_t spender_ours[GZ_XSW_MAX_ITEMS];
    uint64_t estimate;                      /* sat/kvB for a confirmation within 144 blocks; 0: no estimate */
    /* 1: every fact above is the agreed chain's (local-api.md 20.3: two operators' sources agree, the one source
     * the person accepted, or the own node for inclusions). 0: one source's word; ONE CHAIN SOURCE above. */
    uint8_t agreed;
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

/* The blocks the next sweep waits after `strikes` dead sweeps in a row:
 * 0 for none, else min(2^(strikes-1), GZ_XSW_BACKOFF_MAX). */
uint32_t gz_xsw_backoff(uint8_t strikes);

/* ---- the next action ---- */

typedef enum {
    GZ_XSW_A_NONE = 0,
    GZ_XSW_A_BUILD,        /* build and sign the sweep of `mask` at `rate`, `fee`, paying `amount` to the
                            * channel's destination; then gz_xsw_built */
    GZ_XSW_A_SAVE,         /* save the record with the candidate (before any broadcast); then gz_xsw_saved */
    GZ_XSW_A_SEND,         /* broadcast saved sweep `sweep`'s current version (each tip until it confirms) */
    GZ_XSW_A_SAVE_DONE,    /* save sweep `sweep` as `state` (RETURNED at `height` by version `ver`; DEAD; or SAVED
                            * again: a returned sweep that is no longer confirmed); then gz_xsw_saved */
    GZ_XSW_A_TAKE_DEST,    /* take the channel's receive index from the wallet's receive mark (the mark raised
                            * past it and kept first); then gz_xsw_dest_taken */
    GZ_XSW_A_SAVE_DEST,    /* save the record with the destination, in a batch of its own; then gz_xsw_saved */
    GZ_XSW_A_LOOKUP,       /* sweep `sweep` was refused for a conflict and no input is known spent: ask the
                            * chain source, per input outpoint, whether a confirmed transaction spends it and
                            * which; give it in the view (spent_h, spender, spender_ours) and call again */
    GZ_XSW_A_BUMP,         /* build and sign a new version of sweep `sweep` (same inputs, same destination) at
                            * `rate`, `fee`, paying `amount`; then gz_xsw_built, and SAVE before any send */
    GZ_XSW_A_ALERT         /* item `item` is lost to this channel's sweeps: `cls` and `txid` (the spender, or
                            * zero for a gone parent) at `height`; save the record with it marked (then
                            * gz_xsw_saved), then show the exit event; `serious` 1: an alert */
} gz_xsw_act_t;

/* Why an output left the sweeps (GZ_XSW_A_ALERT, the view). */
enum {
    GZ_XSW_C_OURS_ELSEWHERE = 1,  /* spent by another copy of this wallet: "already returned in transaction T" */
    GZ_XSW_C_TAKEN = 2,           /* spent by someone else: a penalty (the revocation key) */
    GZ_XSW_C_GONE = 3             /* its parent can never confirm (its input taken by another transaction) */
};

typedef struct {
    uint8_t kind;          /* gz_xsw_act_t */
    uint8_t sweep;
    uint32_t mask;
    uint64_t rate, fee, amount;
    uint8_t state;
    uint32_t height;
    uint8_t ver;           /* SAVE_DONE RETURNED: 0 the current version, j + 1 old[j] */
    uint8_t item;          /* ALERT */
    uint8_t cls;           /* ALERT: GZ_XSW_C_* */
    uint8_t serious;       /* ALERT: 1 an alert (TAKEN, GONE), 0 information (OURS_ELSEWHERE) */
    uint8_t txid[32];      /* ALERT: the spender */
} gz_xsw_action_t;

/* The next thing to do at this tip, one at a time, in this order: save a
 * built candidate; on a view the sources do not agree on, only send each
 * saved sweep and stop (ONE CHAIN SOURCE above); else record a sweep buried (B confirmations, by any of its
 * versions) or dead; ask a lookup; give an alert; send each saved sweep that
 * may be sent and was not offered at this tip; re-fee one; take and save
 * the destination; build the next sweep. GZ_XSW_A_NONE when nothing is left
 * at this tip. A SEND or a LOOKUP marks the sweep for this tip (this run
 * only). Never GZ_XSW_STATE for want of room: a dead slot is reused. */
gz_xsw_err_t gz_xsw_next(gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, gz_xsw_action_t *a);

/* After GZ_XSW_A_BUILD or GZ_XSW_A_BUMP: the built sweep's txid becomes the
 * candidate. `dest_index` must be the channel's saved destination.
 * GZ_XSW_STATE if `a` is neither, or the index differs. */
gz_xsw_err_t gz_xsw_built(gz_xsw_t *s, const gz_xsw_action_t *a, const uint8_t txid[32], uint32_t dest_index);

/* Why the signer refused (gz_xsw_refused; the screen's reason R). */
enum {
    GZ_XSW_R_ADDRESS = 1,     /* the destination index is one the signer does not allow (ahead of its own mark) */
    GZ_XSW_R_RESTORED = 2,    /* a restored (frozen) signer: it signs no sweep (purpose 0x0617 is not built) */
    GZ_XSW_R_FEE = 3,         /* the fee is above the signer's own limit */
    GZ_XSW_R_NOT_ALLOWED = 4, /* the signer does not sign sweeps at all (the purpose is off) */
    GZ_XSW_R_OTHER = 5
};

/* After GZ_XSW_A_BUILD or GZ_XSW_A_BUMP that the signer refused to sign:
 * `why` is GZ_XSW_R_* (any other value counts as OTHER). Nothing was built;
 * A REFUSED SIGNATURE above. A later gz_xsw_built (a signature after all)
 * clears it. Also after a GZ_XSW_A_SEND whose sweep the signer would not
 * sign again (the record holds no signed bytes; after a signer restart its
 * mark is lower): the sweep stays saved and is offered at every tip, and
 * until it is next offered its outputs show REFUSED with this reason, not
 * "returning"; nothing else waits for it.
 * GZ_XSW_STATE if `a` is none of the three, a candidate waits to be saved,
 * or the SEND's sweep is not a saved one. */
gz_xsw_err_t gz_xsw_refused(gz_xsw_t *s, const gz_xsw_action_t *a, uint8_t why);
/* The sentence for a reason (English; the interface translates). Never NULL. */
const char *gz_xsw_refused_text(uint8_t why);

/* After GZ_XSW_A_TAKE_DEST: the index the receive mark gave. */
gz_xsw_err_t gz_xsw_dest_taken(gz_xsw_t *s, const gz_xsw_action_t *a, uint32_t index);

/* After GZ_XSW_A_SAVE, GZ_XSW_A_SAVE_DONE, GZ_XSW_A_SAVE_DEST or
 * GZ_XSW_A_ALERT was written: the state moves on. */
gz_xsw_err_t gz_xsw_saved(gz_xsw_t *s, const gz_xsw_action_t *a);

/* ---- the record (member_sweep; spec/journal.md 9.1) ----
 * Version 1 (fix round 1's form): the destination (u8 0 none, 1 set; u32
 * index), the dead sweeps in a row (u8) and the tip of the last (u32), the
 * alerts given (u32 mask), then per sweep: txid, its inputs' outpoints, fee,
 * amount, rate, built tip, state, height, and its earlier versions (u8 n,
 * then n x (txid, fee, rate, built tip)). `with_cand` 1 writes the
 * candidate in too (the SAVE action's record), and a TAKEN destination is
 * written as set (the SAVE_DEST action's record). Decoding maps each
 * outpoint to the channel's items (added first); an unknown outpoint, an
 * output in two live sweeps, a sweep without a destination, a version whose
 * sum disagrees, or trailing bytes is GZ_XSW_CORRUPT. */
#define GZ_XSW_SWEEP_REC_MAX (32u + 1u + GZ_XSW_MAX_ITEMS * 36u + 33u + 1u + (GZ_XSW_MAX_VERSIONS - 1u) * 52u)
#define GZ_XSW_REC_MAX (16u + GZ_XSW_MAX_SWEEPS * GZ_XSW_SWEEP_REC_MAX)
gz_xsw_err_t gz_xsw_encode(const gz_xsw_t *s, int with_cand, uint8_t *out, size_t cap, size_t *len);
gz_xsw_err_t gz_xsw_decode(gz_xsw_t *s, const uint8_t *in, size_t len);

/* ---- the screen (the exit view; local-api.md 16.3, owed: MT-84) ---- */

typedef enum {
    GZ_XSW_V_WAITING = 1,  /* its parent is not confirmed */
    GZ_XSW_V_MATURING,     /* "your coins come back to your wallet at block N" (N = back_at) */
    GZ_XSW_V_DUE,          /* due now; a sweep is being built */
    GZ_XSW_V_SENT,         /* in a saved sweep, not yet buried: "returning X sat in transaction T" */
    GZ_XSW_V_RETURNED,     /* "returned: X sat in transaction T" (X the sweep's output) */
    GZ_XSW_V_UNECONOMIC,   /* "N sat: sweeping it costs more than it holds at today's rate; kept, tried again as fees fall" */
    GZ_XSW_V_ASKED,        /* its own sweep's fee is over the absolute cap: the person is asked */
    GZ_XSW_V_NO_ESTIMATE,  /* due, no fee estimate: it waits (no deadline) */
    GZ_XSW_V_NOT_ENABLED,  /* release: "sweeping is not enabled in this release; your coins are waiting and safe" */
    GZ_XSW_V_ELSEWHERE,    /* "already returned to your wallet in transaction T" (another copy of this wallet) */
    GZ_XSW_V_TAKEN,        /* ALERT: "spent by transaction T, not by this wallet: a penalty" */
    GZ_XSW_V_GONE,         /* ALERT: its parent can never confirm */
    GZ_XSW_V_RETRY,        /* due; the last sweep died: "trying again at block N" (N = back_at) */
    GZ_XSW_V_REFUSED       /* ALERT: due; the signer refused to sign (why: GZ_XSW_R_*); asked again at block back_at */
} gz_xsw_vstate_t;

typedef struct {
    uint8_t state;         /* gz_xsw_vstate_t */
    uint8_t alert;         /* 1: TAKEN, GONE or REFUSED, shown as an alert */
    uint8_t why;           /* REFUSED: GZ_XSW_R_* (gz_xsw_refused_text) */
    uint32_t back_at;      /* MATURING (and later): the block from which it can come back; RETRY: the retry block */
    uint64_t value;        /* the output's own value */
    uint64_t returned;     /* SENT, RETURNED: the sweep's output (all of its items, less its fee) */
    uint8_t txid[32];      /* SENT, RETURNED: the sweep; ELSEWHERE, TAKEN: the spender */
    uint32_t height;       /* RETURNED: the height that confirmed it; ELSEWHERE, TAKEN: the spender's */
    uint64_t rate;         /* UNECONOMIC: the rate it was judged at */
    uint8_t one_source;    /* 1: the view is one chain source's word: nothing final is shown from it (no TAKEN,
                            * GONE or ELSEWHERE unless that loss was already alerted on an agreed view), and
                            * gz_xsw_one_source_text goes with the item */
} gz_xsw_vitem_t;

gz_xsw_err_t gz_xsw_view_item(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i,
                              gz_xsw_vitem_t *out);
/* The sentence shown with every item while vitem.one_source is 1. Never NULL. */
const char *gz_xsw_one_source_text(void);
/* The sentence the screen shows for a state (English; the interface
 * translates). Never NULL. */
const char *gz_xsw_vstate_text(uint8_t state);

#endif

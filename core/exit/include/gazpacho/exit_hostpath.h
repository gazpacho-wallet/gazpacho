/* The host's own defence against replacement cycling, on the host's coins
 * (docs/design-2026-12/REPLACEMENT-CYCLING.md 6.2 and 7.3, PR #333; spec/exit.md
 * 5.4 as reworked; balance gate items B0-14 and B0-15, and B0-16's scan of a
 * conflicting spend for the payment secret). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * After claim safety (#310), the cycling exposure that remains is the
 * host's: as a router, against a payee member colluding with a payer, and on
 * its own forced exit. A HOST PATH is a chain of pre-signed LEVELS whose
 * confirmation a date depends on:
 *
 *   router path   the host's commitment (its P2A anchor, keyless; the
 *                 member's to_remote, spendable with no CSV, CN-D4) and the
 *                 HTLC-timeout of a payment the host forwarded to the member
 *                 (keyed anchor A_h, lock time h, nSequence D under #310),
 *                 dated at the upstream expiry less the host's margin; the
 *                 stake is the upstream amount at risk
 *   forced exit   the host's tree levels (keyless anchors), dated at
 *                 host_last_safe or E - S_spare; the stake its balance and
 *                 spare (the levels are the caller's; design-2 host exit
 *                 plans are not built yet)
 *
 * Each level is pushed with a wallet child of the HOST's (the caller builds
 * and signs it), at the bid of gazpacho/exit_cycle.h under the budget the
 * host's operator sets: x2 per block lost, carried across levels, the split
 * budget, the sunk-cost room. With no climb in the budget, or once the bid
 * fails closed (the room, or tip + k past the date), the push bids the
 * estimate without a climb, as a member's does: the HTLC-timeout pays no fee
 * of its own and never confirms without a child. Every push is a fresh txid
 * (B0-15).
 *
 * EVERY push (the climb, the estimate, an eviction push, a re-push when a
 * conflict vanishes) is bounded (rev260a M1, rev260b M2; D-rework260-4): its
 * child pays at most the path's ceiling min(stake, the operator's max_sat)
 * less what the path's confirmed levels paid, and the level's own fee plus
 * the child at most the host's absolute fee cap (gazpacho/feecap.h,
 * gz_fc_cap: the operator's setting, or GZ_FC_DEFAULT_SAT). A child is a fee
 * from another coin of the host's, never out of the level's input, so over
 * the cap there is no rescue (FC-3): nothing is pushed, and `held` counts the
 * tips and reports held so (the operator's log notes the first; never an
 * alert, never a spend). gz_xh_pushed refuses a child above the bound.
 *
 * The triggers (REPLACEMENT-CYCLING.md 7.3):
 *   - an EVICTION: a spend seen in a mempool, not by one of the host's own
 *     children, of a level's keyless anchor or of its handle (the member's
 *     no-CSV to_remote takes the child slot): the level is pushed again at
 *     once, the incremental relay fee higher, never a climb; once per
 *     evicting txid and once a tip (D-cyc-10);
 *   - a CONFLICT: a spend seen in a mempool of a level's contested input
 *     (the payment output the HTLC-timeout spends) by anything but the
 *     level itself. A keyed anchor is never spent by anyone else, so the
 *     eviction trigger alone would never see the classic attack. The
 *     conflict's witness is scanned for the payment secret (a 32-byte item
 *     whose SHA-256 is the payment hash): found, the caller settles upstream
 *     at once (one source is enough: it is checked by its hash). The level
 *     is pushed again as an eviction push;
 *   - the conflict's DISAPPEARANCE (7.3: "and its later disappearance"): the
 *     spender the caller last reported is gone from the mempool, unconfirmed.
 *     The level is re-pushed at once, before the next block, a fresh txid at
 *     the last fee plus the increment, once a tip (its own latch beside the
 *     eviction push's), under the same bound (rev260b M1, rev260a L1).
 * An eviction push remembers only the last spender pushed against; with the
 * once-a-tip latch, alternating spenders still cost one increment a tip
 * (rev260a L3).
 *
 * Alerts (REPLACEMENT-CYCLING.md 4.3, host side): only on CHAIN FACTS, for
 * the operator: the path confirmed; the contested input taken by a
 * confirmed spend that is not the level (the secret with it, if it shows
 * one); the date passed with the path unconfirmed. A mempool conflict that
 * later vanishes, seen on at least two servers outside the host's operator,
 * only counts `cycling_suspected` (telemetry, never an alert).
 *
 * TAKEN and reorganisations (4.3: alerts "wait one confirmation and are
 * re-checked after a reorg"; rev260a L2, rev260b M3; D-rework260-8). The
 * caller reports a taking spend's confirmations from the HOST'S OWN NODE
 * only, never from another server. At GZ_XH_TAKEN_CONF confirmations TAKEN is
 * alerted and the pushes pause (the level cannot confirm while its input is
 * spent in the chain). If the taking spend leaves the chain (reported again
 * with 0 confirmations, or gone), UNTAKEN is alerted, the pause ends and the
 * level is re-pushed at once; if it confirms again, TAKEN again.
 *
 * Pure core: strict C11, freestanding, no allocation, no I/O, no writable
 * data of its own. NOT YET WIRED: the host's node has no on-chain channel
 * engine on main (the router path's commitment and HTLC-timeout are built by
 * tests/regtest/force_regtest only), so nothing calls this yet (owed with
 * the host's channel close engine; spec/exit.md, the change section). */
#ifndef GAZPACHO_EXIT_HOSTPATH_H
#define GAZPACHO_EXIT_HOSTPATH_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/exit_cycle.h"

#define GZ_XH_MAX_LEVELS 8u
#define GZ_XH_RING       8u          /* the children remembered per level (txid and fee) */
#define GZ_XH_NONE       0xffffffffu /* no such output */
#define GZ_XH_INCR_RELAY 1000u       /* sat/kvB: the incremental relay fee when the caller gives none */
#define GZ_XH_SERVERS    2u          /* a vanished conflict counts once seen on this many servers (4.3) */
#define GZ_XH_TAKEN_CONF 1u          /* confirmations of a taking spend for TAKEN (4.3: one, re-checked after a reorg) */

typedef struct {
    uint8_t txid[32];                /* the level's pre-signed transaction */
    uint32_t vsize;                  /* its vsize */
    uint64_t fee;                    /* its own fee, its anchor not counted */
    uint32_t anchor_vout;            /* the output the host's child spends */
    uint64_t anchor_value;
    uint8_t keyless;                 /* 1: a P2A anyone may spend (an eviction trigger) */
    uint32_t handle_vout;            /* another output spendable before it confirms (CN-D4); GZ_XH_NONE */
    uint8_t contested;               /* 1: the input below may be spent by someone else */
    uint8_t contested_txid[32];      /* the contested input: the payment output */
    uint32_t contested_vout;
    uint32_t lock;                   /* its lock time: valid only in a block above it (0: none) */
    uint32_t csv;                    /* blocks after the level before it confirms (0 or 1: none) */
} gz_xh_level_t;

typedef struct {
    uint64_t stake;                  /* what the host loses if the date is missed */
    uint32_t deadline;               /* the height by which the last level must confirm */
    uint32_t A;                      /* the allowance: late from deadline - A/2 */
    gz_xc_budget_t budget;           /* the operator's (D-rework260-2); max_sat > 0 required: the path's ceiling */
    uint64_t fee_cap;                /* the host's absolute fee cap on one push's package (the level's own fee
                                        and the child), sat; 0: GZ_FC_DEFAULT_SAT (gz_fc_cap) */
    uint32_t incr_relay;             /* sat/kvB; 0: GZ_XH_INCR_RELAY */
    uint8_t has_hash;                /* a router path: the payment hash below */
    uint8_t hash[32];
    void (*sha256)(const uint8_t *data, size_t len, uint8_t out[32]);   /* required with has_hash */
    uint32_t n_levels;               /* 1 .. GZ_XH_MAX_LEVELS */
    gz_xh_level_t level[GZ_XH_MAX_LEVELS];
} gz_xh_cfg_t;

enum {
    GZ_XH_PUSH_NONE = 0,
    GZ_XH_PUSH_CLIMB,                /* the bid of exit_cycle.h, under the operator's budget */
    GZ_XH_PUSH_PLAIN,                /* the start fee: no budget, or the bid failed closed */
    GZ_XH_PUSH_EVICT,                /* after a seen eviction or conflict: the last fee + the increment */
    GZ_XH_PUSH_GONE                  /* the conflict vanished: at once, the last fee + the increment */
};

/* What to push: level `level` with a child of the host's paying `fee`
 * (the child alone), lock time `lock`. The caller builds and signs the child
 * from its reserved coin, records it (exit_spend, what 6) and tells
 * gz_xh_pushed before it sends the package. */
typedef struct {
    uint8_t kind;                    /* GZ_XH_PUSH_*; NONE: nothing to push */
    uint32_t level;
    uint64_t fee;
    uint32_t lock;
} gz_xh_push_t;

enum {
    GZ_XH_ALERT_NONE = 0,
    GZ_XH_ALERT_DONE,                /* the last level confirmed (the host's money is back) */
    GZ_XH_ALERT_TAKEN,               /* the contested input spent, confirmed, by something else */
    GZ_XH_ALERT_PAST,                /* the tip passed the date with the path unconfirmed */
    GZ_XH_ALERT_UNTAKEN              /* the taking spend left the chain (a reorganisation): the defence resumed */
};

/* What a spend report (seen or gone) asks for. */
typedef struct {
    gz_xh_push_t push;               /* an eviction push, or NONE */
    uint8_t settle;                  /* 1: settle upstream now with `secret` (once per path) */
    uint8_t secret[32];
    uint8_t alert;                   /* GZ_XH_ALERT_*: a chain fact only */
} gz_xh_seen_t;

typedef struct {
    uint32_t height;                 /* confirmed at (0: not) */
    uint64_t fee;                    /* the last child's fee; 0: none pushed */
    uint32_t pushed_tip;             /* the tip of the last push + 1; 0: none */
    uint32_t evict_tip;              /* the tip of the last eviction push + 1; 0: none */
    uint32_t gone_tip;               /* the tip of the last re-push on a vanished conflict + 1; 0: none */
    uint8_t evicted[32];             /* the last spender pushed against */
    uint8_t ring_txid[GZ_XH_RING][32];
    uint64_t ring_fee[GZ_XH_RING];
    uint32_t n_ring;
    uint64_t max_fee, dropped_max;   /* the most any child paid; a child that left the ring */
    uint64_t paid;                   /* what its confirmed child paid (D-cyc-4) */
} gz_xh_lv_t;

typedef struct {
    gz_xh_cfg_t cfg;
    gz_xc_path_t path;
    uint32_t tip;
    uint8_t climbs;                  /* the budget lets the path climb at all */
    gz_xh_lv_t lv[GZ_XH_MAX_LEVELS];
    uint8_t conflict_on;             /* a mempool conflict on a contested input, not yet gone */
    uint8_t conflict_txid[32];
    uint32_t conflict_servers;       /* the most servers outside the host's operator that showed it */
    uint32_t conflicts;              /* telemetry: conflicts seen */
    uint32_t cycling_suspected;      /* telemetry: conflicts seen on GZ_XH_SERVERS servers that vanished */
    uint8_t settled;                 /* the secret was given once */
    uint8_t taken_on;                /* a taking spend is confirmed (GZ_XH_TAKEN_CONF): the pushes pause */
    uint8_t taken_txid[32];
    uint32_t held;                   /* telemetry: tips and reports whose push the bound held back */
    uint8_t done_alerted, past_alerted;
} gz_xh_t;

/* Start a host path that became due at `due_tip`, with the estimate then. 1,
 * or 0 (*h cleared): no levels, too many, a level without vsize, a contested
 * level with no hash or no sha256, a stake of 0, an invalid budget, or no
 * ceiling (max_sat 0). Shares of 0: no climb, the estimate under the bound. */
int gz_xh_begin(gz_xh_t *h, const gz_xh_cfg_t *cfg, uint32_t due_tip, uint32_t estimate);

/* A child from the journal (exit_spend, what 6) after a restart: level i
 * paid `fee` with `child`. */
void gz_xh_restore(gz_xh_t *h, uint32_t level, const uint8_t child[32], uint64_t fee);

/* Level i confirmed at `height` (a chain fact), its anchor spent by
 * `anchor_spender` (NULL: not known: the most any of its children paid
 * counts, D-cyc-4). height 0: a reorganisation put it back. */
void gz_xh_confirmed(gz_xh_t *h, uint32_t level, uint32_t height, const uint8_t anchor_spender[32]);

/* A tip: L kept current; the push for the first unconfirmed level that can
 * enter a mempool now (its locks: tip + 1 at or past its first valid height),
 * at most one a tip, within the bound (else nothing, `held` counted); none
 * while a taking spend is confirmed; *alert a chain fact (DONE, PAST), once
 * each. 1 when *push is to be sent. */
int gz_xh_tip(gz_xh_t *h, uint32_t tip, uint32_t estimate, gz_xh_push_t *push, uint8_t *alert);

/* A spend of (txid, vout) by `spender` with `conf` confirmations, seen on
 * `servers` servers outside the host's operator; `tx`/`len` the spender's
 * signed bytes when known (for the secret; NULL: not scanned). `conf` of a
 * spend of a contested input must come from the host's own node (TAKEN).
 * Fills *out. */
void gz_xh_spend_seen(gz_xh_t *h, const uint8_t txid[32], uint32_t vout, const uint8_t spender[32], uint32_t conf,
                      uint32_t servers, const uint8_t *tx, size_t len, uint32_t estimate, gz_xh_seen_t *out);

/* `spender` of (txid, vout) is gone: from the mempool, or (the host's own
 * node) out of the chain by a reorganisation. Only the conflict last
 * reported, or the confirmed taking spend, counts: a conflict seen on
 * GZ_XH_SERVERS servers counts cycling_suspected; a taking spend gone alerts
 * UNTAKEN. Either way the contested level is re-pushed at once (out->push,
 * GZ_XH_PUSH_GONE) when it is the current level, valid now, a child of ours
 * was out, not yet re-pushed this tip, and within the bound. Fills *out
 * (never a settle). */
void gz_xh_spend_gone(gz_xh_t *h, const uint8_t txid[32], uint32_t vout, const uint8_t spender[32], gz_xh_seen_t *out);

/* The caller built the push's child: 1 when `child` is a fresh txid for the
 * level within the bound (recorded: it may be sent), 0 when it is not (never
 * send it again: a node that holds it does not announce it; build it again
 * one sat dearer) or when `fee` is above the bound (never send it). */
int gz_xh_pushed(gz_xh_t *h, uint32_t level, const uint8_t child[32], uint64_t fee);

/* What the path's confirmed children paid. */
uint64_t gz_xh_paid(const gz_xh_t *h);

/* The secret in a signed transaction's witness: the input spending (txid,
 * vout), a 32-byte stack item whose SHA-256 is `hash`. 1 and *secret, or 0. */
int gz_xh_secret(const uint8_t *tx, size_t len, const uint8_t txid[32], uint32_t vout, const uint8_t hash[32],
                 void (*sha256)(const uint8_t *, size_t, uint8_t[32]), uint8_t secret[32]);

#endif

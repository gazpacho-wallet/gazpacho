/* Replacement cycling: a dated path's push and carried climb, on the HOST's
 * coins (spec/exit.md 5.4 as reworked by docs/design-2026-12/
 * REPLACEMENT-CYCLING.md 7.3, PR #333; balance gate items B0-14 and B0-15).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. Schedule C (owner decision C542 and the
 * coordinator's adoption of pinval round 4).
 *
 * Members never climb (REPLACEMENT-CYCLING.md 5.1, D-cycle-3): the claim
 * safety of #310 is the member's answer, and a member's wallet child bids
 * the estimate with a fresh txid every block, never more (the exit engine).
 * This schedule serves the host only, as a router and on its own forced exit
 * (gazpacho/exit_hostpath.h), under a budget the host's operator sets.
 *
 * A DATED PATH is a chain of levels whose confirmation a date depends on (the
 * host's commitment and its HTLC-timeout before the upstream expiry; the
 * host's forced exit before its last safe height). The climb, the budget
 * and the stake belong to the path, never to one level:
 *
 *   stake S      what the host loses if the date is missed (the upstream
 *                amount at risk; its balance and spare on a forced exit)
 *   plan         one block per missing level, from the tip the path became due
 *   L            the blocks lost against the plan: the running maximum of
 *                (tips since due - levels confirmed); it never goes down
 *   budget T     the operator's: early_bp of S, late_bp once late (within A/2
 *                of the date), never above max_sat (gz_xc_budget_t)
 *   share        (T - paid) / k for the next level: the most one level may
 *                spend (the split budget; never the whole of T, which a
 *                hold-and-release attacker drains)
 *   start rate   max(estimate, 0.11 sat/vB) (C542: no 1 sat/vB floor)
 *   bid          package rate max(start(estimate), r0 * 2^L), r0 the start
 *                rate when the path became due: x2 per block lost (schedule C)
 *   child fee    that rate on the level and its child, less the level's own
 *                fee, capped at the share (less the increments still possible
 *                after a seen eviction) and never below the start fee
 *
 * B0-15: every push is a FRESH TXID (the lock time moves with the tip; at the
 * same tip a seen eviction adds the incremental relay fee, or, at the share,
 * moves the lock time back one block): a node that already holds a txid never
 * announces it again, so after a cycle the miner never sees an identical
 * rebroadcast (pinval round 2, M-3).
 *
 * Pure core: strict C11, freestanding, no allocation, no I/O, no writable
 * data of its own. */
#ifndef GAZPACHO_EXIT_CYCLE_H
#define GAZPACHO_EXIT_CYCLE_H

#include <stddef.h>
#include <stdint.h>

#define GZ_XC_START_RATE   110u   /* sat/kvB: 0.11 sat/vB, the dated climb's lowest start (C542) */
#define GZ_XC_PUSH_SERVERS 3u     /* servers or peers of different operators a push reaches (4.3) */
#define GZ_XC_CHILD_VSIZE  153u   /* a wallet child: the anchor and one P2TR coin, one output (5.3, X7) */
#define GZ_XC_BP_ALL       10000u /* basis points: the whole stake */
#define GZ_XC_MAX_DOUBLE   40u    /* 2^L saturates here: far past any share */

/* The operator's budget for one host path (D-rework260-2): a share of the
 * stake in basis points before the path is late and once it is, and an
 * absolute ceiling on what the path spends in all. Shares of 0: no climb
 * (the host's pushes then bid the estimate, as a member's do); the host path
 * requires max_sat > 0 and bounds every push by it (gazpacho/exit_hostpath.h).
 * Valid when early_bp <= late_bp <= GZ_XC_BP_ALL. */
typedef struct {
    uint16_t early_bp;            /* of S before late_from */
    uint16_t late_bp;             /* of S from late_from on */
    uint64_t max_sat;             /* the most the path spends in all, whatever S */
} gz_xc_budget_t;

/* 1 when the budget is valid. */
int gz_xc_budget_valid(const gz_xc_budget_t *b);

typedef struct {
    uint64_t stake;               /* S */
    gz_xc_budget_t budget;        /* the operator's */
    uint32_t date;                /* the height by which the path must confirm (gz_xe_dated_t.deadline) */
    uint32_t late_from;           /* date - A/2: from this tip the budget is the late one */
    uint32_t due_tip;             /* the tip at which the path's first step became due */
    uint32_t n;                   /* its levels missing then (parallel claims are one level) */
    uint32_t r0;                  /* the start rate then, sat/kvB */
    uint32_t L;                   /* blocks lost against the plan: a running maximum */
    uint64_t paid;                /* what the path's confirmed steps spent */
} gz_xc_path_t;

/* max(estimate, GZ_XC_START_RATE), sat/kvB. */
uint32_t gz_xc_start_rate(uint32_t estimate);

/* Start a path: stake S > 0, the operator's valid budget, its earliest
 * date, the allowance A (late from date - A/2), the tip it became due at, its
 * n > 0 missing levels and the estimate then. 1, or 0 for bad arguments (*p
 * cleared). */
int gz_xc_begin(gz_xc_path_t *p, uint64_t stake, const gz_xc_budget_t *budget, uint32_t date, uint32_t A,
                uint32_t due_tip, uint32_t n, uint32_t estimate);

/* A tip: L becomes max(L, tip - due_tip - levels_done), never lower. */
void gz_xc_tip(gz_xc_path_t *p, uint32_t tip, uint32_t levels_done);

/* T at `tip`: early_bp of the stake, late_bp from late_from on, at most
 * max_sat. */
uint64_t gz_xc_budget(const gz_xc_path_t *p, uint32_t tip);

/* The share of the next step: (T - paid) / k, k >= 1 the levels still
 * missing; 0 once T is spent. */
uint64_t gz_xc_share(const gz_xc_path_t *p, uint32_t tip, uint32_t k);

/* ceil(rate * vsize / 1000) - parent_fee, at least 0: the child's fee for a
 * package (the step and its child, `vsize` together) at `rate` sat/kvB. */
uint64_t gz_xc_fee_at(uint64_t rate, uint32_t vsize, uint64_t parent_fee);

typedef struct {
    uint64_t rate;                /* the climb's package rate, sat/kvB (saturating) */
    uint64_t climb_fee;           /* the child's fee at that rate */
    uint64_t start_fee;           /* the child's fee at the start rate: the floor */
    uint64_t limit;               /* max(share - reserve, start_fee) */
    uint64_t fee;                 /* min(max(climb_fee, start_fee), limit): what to bid */
    uint8_t at_limit;             /* the climb reached the limit */
} gz_xc_bid_t;

/* The bid for the next step at `tip`, with k levels still missing (k >= 1),
 * the estimate now, the package's vsize (the step and its child) and the
 * step's own fee. `reserve` is kept inside the share for the increments a
 * seen eviction may still add (5.4 rule 5). 1, or 0: bad arguments; tip + k
 * past the path's date, which it can then no longer meet (D-cyc-8, the dated
 * rule stops there); or the remaining path not fitting what it may still
 * spend: k levels, each priced at the larger of this step's start fee and
 * `level_fee` (the caller's largest start fee among the remaining levels at
 * this estimate; 0: this step's), above the room. The room is the late
 * budget less paid before anything is paid, and once the path has paid or
 * for the step that completes it (k = 1) the stake less paid (D-cyc-9 as
 * amended twice: what is paid is sunk), never above the operator's max_sat
 * less paid. The fee is then never above that room: the share is inside it,
 * and the floor is checked. With no bid the caller pushes at the start fee
 * without climbing (gazpacho/exit_hostpath.h). */
int gz_xc_bid(const gz_xc_path_t *p, uint32_t tip, uint32_t k, uint32_t estimate, uint32_t vsize, uint64_t parent_fee,
              uint64_t reserve, uint64_t level_fee, gz_xc_bid_t *b);

/* The push after a seen eviction (5.4 rule 3): the same rate plus the
 * incremental relay fee on the child, `incr` sat/kvB on `child_vsize`; an
 * eviction never climbs (L is untouched) and never passes `limit`. */
uint64_t gz_xc_evict_fee(uint64_t last, uint32_t incr, uint32_t child_vsize, uint64_t limit);

/* Defended against cycling (5.4 terms): the first share T/n covers the start
 * fee of the path's cheapest step. 0: the operator's budget is too small to
 * climb at all on this path (the host's log says so). */
int gz_xc_protected(const gz_xc_path_t *p, uint64_t cheapest_start_fee);

/* B0-15: a push reaches at least GZ_XC_PUSH_SERVERS operators. `operators`
 * counts distinct operators among the servers pushed to; `host_operators` how
 * many of them came from the host (never counted, 4.6). 1 when enough. */
int gz_xc_push_enough(size_t operators, size_t host_operators);

#endif

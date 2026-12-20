/* Replacement cycling: the host's dated path, its push and carried climb
 * (core/exit/exit_cycle.c; spec/exit.md 5.4 as reworked by
 * REPLACEMENT-CYCLING.md 7.3; balance gate B0-14, B0-15). Built on tentative
 * owner decisions (2026-12-07); to be compared with the owner's final
 * answers.
 *
 * The budget is the host's operator's (D-rework260-2). OP below sets it at
 * 25% of the stake, 90% once late, no ceiling: the figures schedule C was
 * measured at (#225, pinval round 4), so every figure here is still theirs.
 *
 * Outcomes:
 *   - schedule C to the satoshi: the start at max(estimate, 0.11 sat/vB) (19
 *     sat on the 124-vB leaf kickoff, exit.md 5.4's e_floor), x2 per block
 *     lost, L a running maximum, the share (T - paid) / k, 90% once late, the
 *     increments kept inside the share, never below the start fee;
 *   - the attack (CYC-5's shape, exit.md 11.4): an attacker holds each step
 *     of a 4-step dated path for any number of blocks and releases it, and
 *     stalls the last to the date (34 blocks), every stall costing it the
 *     honest child's fee plus 29 sat (5.4, "Why this answers cycling").
 *     Searched over every hold pattern: under the split budget its cheapest
 *     theft of a 100,000-sat stake costs 156,385 sat (more than the stake),
 *     the honest side paying nothing: once the date can no longer be met
 *     the member stops (D-cyc-8 as amended); with ONE
 *     SHARED budget (a step may take all that is left: the rule switched off)
 *     the stake is stolen for 22,347 (the drain: ramp one step, release it,
 *     stall the rest), so the split is required; and with no climb at all
 *     (5.4 as first written: the estimate every block) it is stolen for
 *     1,829;
 *   - unattacked, the same path costs the honest side 123 sat at 0.15 sat/vB.
 * Its use on the host's levels (the triggers, fresh txids, paid, a restart)
 * is test_exit_hostpath; the member's push without a climb is
 * test_exit_engine's test_push_*; the real chain is
 * tests/regtest/cycle_regtest.py and hostpath_regtest.py. */
#include "../check.h"
#include "gazpacho/exit_cycle.h"
#include <string.h>

/* An operator's budget at schedule C's measured figures: 25%, 90% once late. */
static const gz_xc_budget_t OP = { 2500, 9000, UINT64_MAX };

static void test_rates(void)
{
    CHECK(gz_xc_start_rate(0) == 110);
    CHECK(gz_xc_start_rate(109) == 110);
    CHECK(gz_xc_start_rate(110) == 110);
    CHECK(gz_xc_start_rate(150) == 150);
    /* exit.md 5.4: the leaf kickoff (124 vB) and a 151-vB child at the 0.11
     * start less its own 12 sat: e_floor = 19 */
    CHECK(gz_xc_fee_at(110, 124 + 151, 12) == 19);
    CHECK(gz_xc_fee_at(110, 275, 31) == 0);          /* never negative */
    CHECK(gz_xc_fee_at(110, 275, 30) == 1);
    CHECK(gz_xc_fee_at(1000, 1, 0) == 1);            /* rounded up */
    CHECK(gz_xc_fee_at(UINT64_MAX, 1000, 0) == ((uint64_t)1 << 40));   /* saturates, no wrap */
}

static void test_path(void)
{
    gz_xc_path_t p;
    CHECK(!gz_xc_begin(&p, 0, &OP, 1000, 6, 900, 4, 0));
    CHECK(p.stake == 0);
    CHECK(!gz_xc_begin(&p, 1000, &OP, 1000, 6, 900, 0, 0));
    CHECK(!gz_xc_begin(NULL, 1000, &OP, 1000, 6, 900, 4, 0));
    CHECK(gz_xc_begin(&p, 100000, &OP, 1000, 6, 900, 4, 50));
    CHECK(p.r0 == 110 && p.late_from == 997 && p.L == 0 && p.n == 4 && p.due_tip == 900);
    /* the budget: 25%, 90% from date - A/2 */
    CHECK(gz_xc_budget(&p, 996) == 25000);
    CHECK(gz_xc_budget(&p, 997) == 90000);
    CHECK(gz_xc_budget(&p, 2000) == 90000);
    {
        gz_xc_path_t q;
        CHECK(gz_xc_begin(&q, 99, &OP, 10, 6, 1, 1, 0));
        CHECK(gz_xc_budget(&q, 0) == 24);            /* 99 x 25 / 100, rounded down */
        CHECK(gz_xc_begin(&q, UINT64_MAX, &OP, 10, 6, 1, 1, 0));
        CHECK(gz_xc_budget(&q, 0) == UINT64_MAX / 10000u * 2500u + UINT64_MAX % 10000u * 2500u / 10000u);   /* no wrap */
        CHECK(gz_xc_begin(&q, 1000, &OP, 2, 6, 0, 1, 0));
        CHECK(q.late_from == 0);                    /* a date inside A/2 of zero is late at once */
    }
    /* the rolling share */
    CHECK(gz_xc_share(&p, 950, 4) == 6250);
    p.paid = 1000;
    CHECK(gz_xc_share(&p, 950, 3) == 8000);         /* (25,000 - 1,000) / 3 */
    CHECK(gz_xc_share(&p, 950, 3) >= 25000 / 4);    /* never below T / n while each step stays in its share */
    CHECK(gz_xc_share(&p, 997, 3) == 29666);        /* late: (90,000 - 1,000) / 3 */
    CHECK(gz_xc_share(&p, 950, 0) == 0);
    p.paid = 25000;
    CHECK(gz_xc_share(&p, 950, 2) == 0);
    p.paid = 30000;
    CHECK(gz_xc_share(&p, 950, 2) == 0);
    p.paid = 0;
    /* L: the running maximum of tips since due less levels done */
    gz_xc_tip(&p, 900, 0);
    CHECK(p.L == 0);
    gz_xc_tip(&p, 905, 2);
    CHECK(p.L == 3);
    gz_xc_tip(&p, 906, 5);                          /* three confirm in one block: L never goes down */
    CHECK(p.L == 3);
    gz_xc_tip(&p, 910, 5);
    CHECK(p.L == 5);
    gz_xc_tip(&p, 899, 0);                          /* below due: nothing */
    CHECK(p.L == 5);
    gz_xc_tip(&p, 911, 20);
    CHECK(p.L == 5);
}

static void test_bid(void)
{
    gz_xc_path_t p;
    gz_xc_bid_t b;
    /* a T1 two-output kickoff, 167 vB, its own fee 17, with a 153-vB child */
    const uint32_t V = 167 + GZ_XC_CHILD_VSIZE;
    CHECK(gz_xc_begin(&p, 100000, &OP, 1034, 6, 1000, 4, 0));
    CHECK(!gz_xc_bid(&p, 1000, 0, 0, V, 17, 16, 0, &b));
    CHECK(!gz_xc_bid(&p, 1000, 4, 0, 0, 17, 16, 0, &b));
    CHECK(!gz_xc_bid(NULL, 1000, 4, 0, V, 17, 16, 0, &b));
    CHECK(gz_xc_bid(&p, 1000, 4, 0, V, 17, 16, 0, &b));
    CHECK(b.rate == 110 && b.start_fee == 19 && b.climb_fee == 19 && b.fee == 19 && !b.at_limit);
    CHECK(b.limit == 6250 - 16);
    /* x2 per block lost */
    gz_xc_tip(&p, 1003, 0);
    CHECK(p.L == 3);
    CHECK(gz_xc_bid(&p, 1003, 4, 0, V, 17, 16, 0, &b));
    CHECK(b.rate == 880 && b.climb_fee == 282 - 17 && b.fee == 265);
    /* a fresh estimate above the climb wins: max(start(estimate), r0 x 2^L) */
    CHECK(gz_xc_bid(&p, 1003, 4, 2000, V, 17, 16, 0, &b));
    CHECK(b.rate == 2000 && b.fee == 640 - 17 && b.start_fee == 623);
    /* the climb reaches the share less the reserve, and stops there */
    gz_xc_tip(&p, 1010, 0);
    CHECK(gz_xc_bid(&p, 1010, 4, 0, V, 17, 16, 0, &b));
    CHECK(b.rate == 110u << 10 && b.fee == 6234 && b.at_limit && b.limit == 6234);
    /* never below the start fee, even past the share: a small stake */
    {
        gz_xc_path_t q;
        CHECK(gz_xc_begin(&q, 10000, &OP, 1034, 6, 1000, 5, 0));
        CHECK(gz_xc_bid(&q, 1000, 5, 5000, V, 17, 16, 0, &b));      /* share 500, start 1,600 - 17 (x5 inside 9,000) */
        CHECK(b.start_fee == 1583 && b.limit == 1583 && b.fee == 1583 && b.at_limit);
        CHECK(!gz_xc_protected(&q, 1583));
        CHECK(gz_xc_protected(&q, 500));
        CHECK(!gz_xc_protected(&q, 501));
        /* D-cyc-9 as amended: a step is bid only while the whole remaining
         * path fits, k start fees inside the late budget (9,000) less paid;
         * never judged one step at a time (rev260c H1) */
        q.n = 4;
        CHECK(gz_xc_bid(&q, 1000, 4, 7000, V, 17, 16, 0, &b));      /* start 2,240 - 17; x4 = 8,892 */
        CHECK(b.start_fee == 2223 && b.fee == 2223);
        CHECK(!gz_xc_bid(&q, 1000, 4, 7100, V, 17, 16, 0, &b));     /* 2,255 x 4 = 9,020: past 9,000 */
        CHECK(!gz_xc_bid(&q, 1000, 4, 7250, V, 17, 16, 0, &b));     /* 2,303 x 4 = 9,212: inside the stake only */
        CHECK(!gz_xc_bid(&q, 1000, 4, 28000, V, 17, 16, 0, &b));    /* one step fits (8,943), the path does not */
        CHECK(!gz_xc_bid(&q, 1000, 4, 30000, V, 17, 16, 0, &b));
        /* L2 of review D: every level at the larger of this step's start
         * fee and the level fee (the largest remaining start fee) */
        CHECK(gz_xc_bid(&q, 1000, 4, 7000, V, 17, 16, 2250, &b) && b.fee == 2223);   /* 4 x 2,250 = 9,000 */
        CHECK(!gz_xc_bid(&q, 1000, 4, 7000, V, 17, 16, 2251, &b));                  /* 9,004 */
        CHECK(gz_xc_bid(&q, 1000, 4, 7000, V, 17, 16, 100, &b) && b.fee == 2223);    /* this step's is larger */
        /* the k = 2 boundary before anything is paid (review D, L1): 2 x
         * 4,783 = 9,566 passes the late budget, inside the stake: no bid */
        CHECK(!gz_xc_bid(&q, 1000, 2, 15000, V, 17, 16, 0, &b));
        CHECK(!gz_xc_bid(&q, 1000, 3, 9500, V, 17, 16, 0, &b));  /* 3 x 3,023 = 9,069 */
        /* D-cyc-9 as amended twice (review D, H1): once anything is paid it
         * is sunk, and the rest may spend up to the stake less paid */
        q.paid = 1;                                              /* room 9,999 */
        CHECK(gz_xc_bid(&q, 1000, 2, 15000, V, 17, 16, 0, &b) && b.start_fee == 4783);
        CHECK(gz_xc_bid(&q, 1000, 3, 9500, V, 17, 16, 0, &b) && b.start_fee == 3023);
        CHECK(!gz_xc_bid(&q, 1000, 2, 16000, V, 17, 16, 0, &b)); /* 2 x 5,103 = 10,206 */
        q.paid = 2223;                                           /* room 7,777: 3 x 2,223 = 6,669 fits */
        CHECK(gz_xc_bid(&q, 1000, 3, 7000, V, 17, 16, 0, &b) && b.fee == 2223);
        q.paid = 3332;                                           /* room 6,668: one short */
        CHECK(!gz_xc_bid(&q, 1000, 3, 7000, V, 17, 16, 0, &b));
        CHECK(gz_xc_bid(&q, 1000, 3, 6000, V, 17, 16, 0, &b) && b.fee == 1903);   /* a falling estimate bids again */
        /* the step that completes the path: up to the stake (10,000) less paid */
        q.paid = 0;
        CHECK(gz_xc_bid(&q, 1000, 1, 30000, V, 17, 16, 0, &b) && b.fee == 9583);  /* past 9,000, inside the stake */
        CHECK(gz_xc_bid(&q, 1000, 1, 31303, V, 17, 16, 0, &b) && b.fee == 10000); /* the whole stake: the judge asks */
        CHECK(!gz_xc_bid(&q, 1000, 1, 31306, V, 17, 16, 0, &b));   /* 10,001 */
        q.paid = 5000;                                           /* room 5,000 */
        CHECK(gz_xc_bid(&q, 1000, 1, 15000, V, 17, 16, 0, &b) && b.fee == 4783);
        CHECK(!gz_xc_bid(&q, 1000, 1, 16000, V, 17, 16, 0, &b));   /* 5,103 */
        q.paid = 9500;                                           /* past the late budget, inside the stake */
        CHECK(gz_xc_bid(&q, 1000, 1, 1600, V, 17, 16, 0, &b) && b.fee == 495);
        q.paid = 10000;
        CHECK(!gz_xc_bid(&q, 1000, 1, 0, V, 17, 16, 0, &b));       /* nothing left, not even 19 */
        CHECK(gz_xc_begin(&q, 1000, &OP, 1034, 6, 1000, 5, 0));
        CHECK(!gz_xc_bid(&q, 1000, 5, 10000, V, 17, 16, 0, &b));    /* a small stake: not even the start */
    }
    /* the rate saturates instead of wrapping at a very large L */
    p.L = 63;
    CHECK(gz_xc_bid(&p, 1010, 4, 0, V, 17, 16, 0, &b));
    CHECK(b.rate == (uint64_t)1 << 40 && b.fee == 6234);
    p.L = GZ_XC_MAX_DOUBLE - 1u;
    CHECK(gz_xc_bid(&p, 1010, 4, 0, V, 17, 16, 0, &b));
    CHECK(b.rate == (uint64_t)1 << 40);
    p.L = 20;                                       /* 110 x 2^20 is below the cap */
    CHECK(gz_xc_bid(&p, 1010, 4, 0, V, 17, 16, 0, &b));
    CHECK(b.rate == 110u << 20);
    /* late: the share grows to 90% (three levels left, so the date can still be met) */
    CHECK(gz_xc_bid(&p, 1031, 3, 0, V, 17, 16, 0, &b));
    CHECK(b.limit == 30000 - 16 && b.fee == 29984);
    /* D-cyc-8 as amended: the dated rule stops once tip + k passes the date */
    CHECK(gz_xc_bid(&p, 1030, 4, 0, V, 17, 16, 0, &b));
    CHECK(!gz_xc_bid(&p, 1031, 4, 0, V, 17, 16, 0, &b));
    CHECK(gz_xc_bid(&p, 1033, 1, 0, V, 17, 16, 0, &b));
    CHECK(!gz_xc_bid(&p, 1034, 1, 0, V, 17, 16, 0, &b));
    /* a start rate so high that r0 x 2^L passes 64 bits: saturated, not wrapped (rev260a L2) */
    {
        gz_xc_path_t q;
        CHECK(gz_xc_begin(&q, 100000, &OP, 1034, 6, 1000, 4, 0x80000000u));
        q.L = 33;
        CHECK(gz_xc_bid(&q, 1010, 4, 0, V, 17, 16, 0, &b));
        CHECK(b.rate == (uint64_t)1 << 40);
    }
}

/* The operator's budget (D-rework260-2): shares of the stake in basis
 * points, an absolute ceiling, validity, and 0 as no climb at all. */
static void test_operator_budget(void)
{
    gz_xc_path_t p;
    gz_xc_bid_t b;
    const uint32_t V = 167 + GZ_XC_CHILD_VSIZE;
    const gz_xc_budget_t inverted = { 5000, 4000, UINT64_MAX }, over = { 2500, 10001, UINT64_MAX },
                         whole = { 10000, 10000, UINT64_MAX }, capped = { 2500, 9000, 30000 },
                         ceiling = { 2500, 9000, 10000 }, none = { 0, 0, 0 };
    CHECK(gz_xc_budget_valid(&OP) && gz_xc_budget_valid(&whole) && gz_xc_budget_valid(&none));
    CHECK(!gz_xc_budget_valid(&inverted) && !gz_xc_budget_valid(&over) && !gz_xc_budget_valid(NULL));
    CHECK(!gz_xc_begin(&p, 100000, &inverted, 1000, 6, 900, 4, 0) && p.stake == 0);
    CHECK(!gz_xc_begin(&p, 100000, &over, 1000, 6, 900, 4, 0));
    CHECK(!gz_xc_begin(&p, 100000, NULL, 1000, 6, 900, 4, 0));
    /* the whole stake is the operator's to allow */
    CHECK(gz_xc_begin(&p, 100000, &whole, 1000, 6, 900, 4, 0));
    CHECK(gz_xc_budget(&p, 996) == 100000 && gz_xc_budget(&p, 997) == 100000);
    /* the ceiling binds the late budget, not the early one here */
    CHECK(gz_xc_begin(&p, 100000, &capped, 1000, 6, 900, 4, 0));
    CHECK(p.budget.max_sat == 30000);
    CHECK(gz_xc_budget(&p, 996) == 25000 && gz_xc_budget(&p, 997) == 30000);
    CHECK(gz_xc_share(&p, 997, 3) == 10000);
    /* none: no budget, no bid, not defended (the caller pushes at the estimate) */
    CHECK(gz_xc_begin(&p, 100000, &none, 1034, 6, 1000, 4, 0));
    CHECK(gz_xc_budget(&p, 1000) == 0 && gz_xc_budget(&p, 1033) == 0);
    CHECK(!gz_xc_bid(&p, 1000, 4, 0, V, 17, 16, 0, &b));
    CHECK(!gz_xc_bid(&p, 1000, 1, 0, V, 17, 16, 0, &b));
    CHECK(!gz_xc_protected(&p, 19));
    /* the sunk-cost room never passes the ceiling: min(stake, max_sat) less paid */
    CHECK(gz_xc_begin(&p, 100000, &ceiling, 1034, 6, 1000, 4, 0));
    CHECK(gz_xc_bid(&p, 1000, 1, 31303, V, 17, 16, 0, &b) && b.start_fee == 10000);   /* the whole ceiling */
    CHECK(!gz_xc_bid(&p, 1000, 1, 31306, V, 17, 16, 0, &b));                          /* 10,001 */
    /* nothing paid yet, two levels: the room is the late share, never past the ceiling */
    CHECK(!gz_xc_bid(&p, 1000, 2, 15700, V, 17, 16, 0, &b));                          /* 2 x 5,007 > 10,000 */
    CHECK(gz_xc_bid(&p, 1000, 2, 14000, V, 17, 16, 0, &b) && b.start_fee == 4463);
    p.paid = 1;
    CHECK(gz_xc_bid(&p, 1000, 1, 30000, V, 17, 16, 0, &b) && b.start_fee == 9583);
    CHECK(!gz_xc_bid(&p, 1000, 1, 31303, V, 17, 16, 0, &b));                          /* 10,000 > 9,999 */
    CHECK(!gz_xc_bid(&p, 1000, 2, 15700, V, 17, 16, 0, &b));                          /* 2 x 5,007 > 9,999 */
    CHECK(gz_xc_bid(&p, 1000, 2, 14000, V, 17, 16, 0, &b) && b.start_fee == 4463);    /* 8,926 fits */
}

static void test_evict_and_servers(void)
{
    CHECK(gz_xc_evict_fee(1000, 1000, 153, 5000) == 1153);
    CHECK(gz_xc_evict_fee(1000, 100, 153, 5000) == 1016);
    CHECK(gz_xc_evict_fee(1000, 1000, 153, 1100) == 1100);     /* never past the share */
    CHECK(gz_xc_evict_fee(1000, 1000, 153, 900) == 1000);      /* never lower than the last */
    CHECK(gz_xc_evict_fee(UINT64_MAX - 5, 1000, 153, UINT64_MAX) == UINT64_MAX);
    CHECK(gz_xc_push_enough(3, 0));
    CHECK(gz_xc_push_enough(5, 2));
    CHECK(!gz_xc_push_enough(3, 1));
    CHECK(!gz_xc_push_enough(2, 0));
    CHECK(!gz_xc_push_enough(1, 2));
    CHECK(!gz_xc_protected(NULL, 0));
}

/* ---- the attack (CYC-5's shape) -------------------------------------------- */

typedef struct { uint32_t vsize; uint64_t fee; } step_t;
/* T1-4's path at d = 1: the root kickoff, the leaf kickoff, the leaf
 * transaction, and the commitment after it (one more level), with their own
 * fees at the 0.1 sat/vB tree rate. */
static const step_t STEPS[4] = { { 167, 17 }, { 167, 17 }, { 124, 12 }, { 167, 17 } };
enum { RULE_SPLIT = 0, RULE_SHARED, RULE_NO_CLIMB };

typedef struct { uint64_t att, honest; int confirmed; } outcome_t;

/* The largest start fee at `est` among STEPS[i..n): the level fee, as the
 * engine prices every remaining level (D-cyc-9 as amended twice). */
static uint64_t level_fee(uint32_t est, uint32_t i, uint32_t n)
{
    uint64_t m = 0, f;
    for (; i < n; i++) {
        f = gz_xc_fee_at(gz_xc_start_rate(est), STEPS[i].vsize + GZ_XC_CHILD_VSIZE, STEPS[i].fee);
        if (f > m) m = f;
    }
    return m;
}

/* The attacker holds step i for hold[i] blocks then releases it; the last is
 * stalled to the date. Every stall costs it the honest bid + 29; a release
 * confirms the step at the honest bid. Market 0.15 sat/vB (the estimate). */
static outcome_t attack(uint64_t S, uint32_t window, const uint32_t *hold, int rule)
{
    const uint32_t est = 150, reserve = 16, n = 4;
    gz_xc_path_t p;
    outcome_t o = { 0, 0, 0 };
    uint32_t i = 0, held = 0, done = 0, tip = 0;
    CHECK(gz_xc_begin(&p, S, &OP, window, 6, 0, n, est));
    while (tip < window) {
        gz_xc_bid_t b;
        uint64_t f;
        int stall;
        if (i == n) { o.confirmed = 1; break; }
        /* no bid: the date can no longer be met (D-cyc-8), so the member stops and the theft is done */
        if (!gz_xc_bid(&p, tip, n - i, est, STEPS[i].vsize + GZ_XC_CHILD_VSIZE, STEPS[i].fee, reserve,
                       level_fee(est, i, n), &b))
            break;
        f = b.fee;
        if (rule == RULE_SHARED) {                  /* a step may take all that is left */
            uint64_t T = gz_xc_budget(&p, tip), left = T > p.paid ? T - p.paid : 0;
            uint64_t lim = left > reserve ? left - reserve : 0;
            if (lim < b.start_fee) lim = b.start_fee;
            f = b.climb_fee > b.start_fee ? b.climb_fee : b.start_fee;
            if (f > lim) f = lim;
        } else if (rule == RULE_NO_CLIMB) {
            f = b.start_fee;                        /* the estimate every block, no climb */
        }
        stall = i == n - 1 || held < hold[i];
        if (stall) {
            o.att += f + 29;
            held++;
        } else {
            p.paid += f;
            o.honest += f;
            i++;
            done++;
            held = 0;
        }
        tip++;
        gz_xc_tip(&p, tip, done);
    }
    if (i == n) o.confirmed = 1;
    return o;
}

/* The attacker's cheapest theft over every hold pattern of the first three
 * steps (holds within the window). */
static outcome_t cheapest(uint64_t S, uint32_t window, int rule, uint32_t best_hold[3])
{
    outcome_t best = { UINT64_MAX, 0, 0 };
    uint32_t h[4] = { 0, 0, 0, 0 };
    for (h[0] = 0; h[0] < window; h[0]++)
        for (h[1] = 0; h[0] + h[1] < window; h[1]++)
            for (h[2] = 0; h[0] + h[1] + h[2] < window; h[2]++) {
                outcome_t o = attack(S, window, h, rule);
                if (o.confirmed) continue;           /* not a theft */
                if (o.att < best.att) {
                    best = o;
                    memcpy(best_hold, h, sizeof h[0] * 3);
                }
            }
    return best;
}

static void test_attack(void)
{
    uint32_t h[3];
    outcome_t o;
    const uint32_t none[4] = { 0, 0, 0, 0 };
    /* the split budget: theft costs more than the stake */
    o = cheapest(100000, 34, RULE_SPLIT, h);
    CHECK(o.att == 156385 && o.honest == 0);
    CHECK(h[0] == 31 && h[1] == 0 && h[2] == 0);
    CHECK(o.att > 100000);
    CHECK(o.honest <= 90000);                       /* never past the late budget */
    /* one shared budget (the split switched off): the drain steals it */
    o = cheapest(100000, 34, RULE_SHARED, h);
    CHECK(o.att == 22347 && o.honest == 89984);
    CHECK(h[0] == 8 && h[1] == 0 && h[2] == 21);
    CHECK(o.att < 100000);
    /* no climb (5.4 as first written): stolen for next to nothing */
    o = cheapest(100000, 34, RULE_NO_CLIMB, h);
    CHECK(o.att == 1829 && o.honest == 62);
    /* unattacked: the path confirms, a block a step, for 123 sat */
    {
        uint32_t hold[4] = { 0, 0, 0, 0 };
        gz_xc_path_t p;
        uint64_t honest = 0;
        uint32_t tip = 0;
        CHECK(gz_xc_begin(&p, 100000, &OP, 34, 6, 0, 4, 150));
        for (uint32_t i = 0; i < 4; i++) {
            gz_xc_bid_t b;
            CHECK(gz_xc_bid(&p, tip, 4 - i, 150, STEPS[i].vsize + GZ_XC_CHILD_VSIZE, STEPS[i].fee, 16,
                            level_fee(150, i, 4), &b));
            honest += b.fee;
            p.paid += b.fee;
            tip++;
            gz_xc_tip(&p, tip, i + 1);
            CHECK(p.L == 0);
        }
        CHECK(honest == 123);
        (void)hold;
    }
    (void)none;
}

int main(void)
{
    test_rates();
    test_path();
    test_bid();
    test_operator_budget();
    test_evict_and_servers();
    test_attack();
    return check_done();
}

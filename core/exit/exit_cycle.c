/* Replacement cycling: the host's dated path, its push and carried climb
 * under the operator's budget (see gazpacho/exit_cycle.h; spec/exit.md 5.4;
 * REPLACEMENT-CYCLING.md 7.3; B0-14, B0-15). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/exit_cycle.h"

/* Package rates are capped here, sat/kvB: past every share, and rate times
 * any vsize stays inside 64 bits. */
#define RATE_CAP ((uint64_t)1 << 40)

uint32_t gz_xc_start_rate(uint32_t estimate)
{
    return estimate > GZ_XC_START_RATE ? estimate : GZ_XC_START_RATE;   /* C542 */
}

int gz_xc_budget_valid(const gz_xc_budget_t *b)
{
    return b && b->early_bp <= b->late_bp && b->late_bp <= GZ_XC_BP_ALL;
}

/* S x bp / 10,000 without overflow, at most max_sat. */
static uint64_t share_of(uint64_t S, uint32_t bp, uint64_t max_sat)
{
    uint64_t v = S / GZ_XC_BP_ALL * bp + S % GZ_XC_BP_ALL * bp / GZ_XC_BP_ALL;
    return v < max_sat ? v : max_sat;
}

int gz_xc_begin(gz_xc_path_t *p, uint64_t stake, const gz_xc_budget_t *budget, uint32_t date, uint32_t A,
                uint32_t due_tip, uint32_t n, uint32_t estimate)
{
    if (!p) return 0;
    p->stake = 0;
    p->budget.early_bp = p->budget.late_bp = 0;
    p->budget.max_sat = 0;
    p->date = p->late_from = p->due_tip = p->n = p->r0 = p->L = 0;
    p->paid = 0;
    if (stake == 0 || n == 0 || !gz_xc_budget_valid(budget)) return 0;
    p->stake = stake;
    p->budget = *budget;
    p->date = date;
    p->late_from = date > A / 2u ? date - A / 2u : 0;
    p->due_tip = due_tip;
    p->n = n;
    p->r0 = gz_xc_start_rate(estimate);
    return 1;
}

void gz_xc_tip(gz_xc_path_t *p, uint32_t tip, uint32_t levels_done)
{
    uint32_t since, lost;
    if (!p || tip <= p->due_tip) return;
    since = tip - p->due_tip;
    lost = since > levels_done ? since - levels_done : 0;
    if (lost > p->L) p->L = lost;                                  /* L never goes down (revcyca L-9) */
}

uint64_t gz_xc_budget(const gz_xc_path_t *p, uint32_t tip)
{
    if (!p) return 0;
    /* the operator's late share once late (5.4 terms), never past its ceiling */
    return share_of(p->stake, tip >= p->late_from ? p->budget.late_bp : p->budget.early_bp, p->budget.max_sat);
}

uint64_t gz_xc_share(const gz_xc_path_t *p, uint32_t tip, uint32_t k)
{
    uint64_t T;
    if (!p || k == 0) return 0;
    T = gz_xc_budget(p, tip);
    if (p->paid >= T) return 0;
    return (T - p->paid) / k;                                       /* the rolling share (D-cyclefix-12) */
}

uint64_t gz_xc_fee_at(uint64_t rate, uint32_t vsize, uint64_t parent_fee)
{
    uint64_t pkg;
    if (rate > RATE_CAP) rate = RATE_CAP;
    pkg = (rate * vsize + 999u) / 1000u;
    return pkg > parent_fee ? pkg - parent_fee : 0;
}

int gz_xc_bid(const gz_xc_path_t *p, uint32_t tip, uint32_t k, uint32_t estimate, uint32_t vsize, uint64_t parent_fee,
              uint64_t reserve, uint64_t level_fee, gz_xc_bid_t *b)
{
    uint64_t start, climb, share, late, room, unit, whole;
    if (!p || !b || k == 0 || vsize == 0 || p->stake == 0) return 0;
    /* k levels at one a block (nSequence 1): past tip + k > date the date can
     * no longer be met, and the dated rule stops (D-cyc-8 as amended) */
    if ((uint64_t)tip + k > p->date) return 0;
    start = gz_xc_start_rate(estimate);                             /* the estimate read afresh at every tip */
    climb = (uint64_t)gz_xc_start_rate(p->r0);
    if (p->L >= GZ_XC_MAX_DOUBLE || climb > (RATE_CAP >> p->L)) climb = RATE_CAP;   /* saturates, never wraps */
    else climb <<= p->L;                                            /* x2 per block lost (schedule C) */
    if (start > climb) climb = start;
    b->rate = climb;
    b->climb_fee = gz_xc_fee_at(climb, vsize, parent_fee);
    b->start_fee = gz_xc_fee_at(start, vsize, parent_fee);
    share = gz_xc_share(p, tip, k);
    b->limit = share > reserve ? share - reserve : 0;               /* increments inside the share (rule 5) */
    if (b->limit < b->start_fee) b->limit = b->start_fee;           /* never below its start fee (terms) */
    /* D-cyc-9 as amended twice: bid only while the whole remaining path
     * fits what it may still spend, k levels each at the larger of this
     * step's start fee and the caller's level fee (the largest remaining
     * start fee), judged afresh at every tip (a falling estimate bids again).
     * Before anything is paid the room is the late budget; once the path has
     * paid, what it paid is sunk, and the room for the rest, as for the step
     * that completes it (k = 1), is the stake less paid, never past the
     * operator's ceiling less paid. Otherwise no bid (the caller pushes at
     * the start fee, no climb): never part of the path paid and then
     * dropped while the rest still fits (rev260c H1, rev260d H1) */
    late = share_of(p->stake, p->budget.late_bp, p->budget.max_sat);
    whole = p->stake < p->budget.max_sat ? p->stake : p->budget.max_sat;
    if (k == 1 || p->paid) room = whole > p->paid ? whole - p->paid : 0;
    else room = late;                                               /* nothing paid yet */
    unit = level_fee > b->start_fee ? level_fee : b->start_fee;
    if (unit > room / k) return 0;
    b->fee = b->climb_fee > b->start_fee ? b->climb_fee : b->start_fee;
    b->at_limit = b->fee >= b->limit;
    if (b->fee > b->limit) b->fee = b->limit;                       /* a step spends at most its share */
    return 1;
}

uint64_t gz_xc_evict_fee(uint64_t last, uint32_t incr, uint32_t child_vsize, uint64_t limit)
{
    uint64_t add = ((uint64_t)incr * child_vsize + 999u) / 1000u, fee;
    fee = last > UINT64_MAX - add ? UINT64_MAX : last + add;        /* rule 3 */
    if (fee > limit) fee = limit > last ? limit : last;             /* never past the share; never lower */
    return fee;
}

int gz_xc_protected(const gz_xc_path_t *p, uint64_t cheapest_start_fee)
{
    if (!p || p->n == 0 || p->stake == 0) return 0;
    return gz_xc_budget(p, p->due_tip) / p->n >= cheapest_start_fee;   /* 5.4 terms */
}

int gz_xc_push_enough(size_t operators, size_t host_operators)
{
    if (host_operators > operators) return 0;
    return operators - host_operators >= GZ_XC_PUSH_SERVERS;       /* 4.3, 4.6 */
}

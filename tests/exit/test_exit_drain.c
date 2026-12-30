/* The in-host drain and the watch duty's end and return (core/exit/
 * exit_drain.c; spec/exit.md 6.1, 6.4; docs/SLICE-3-PLAN.md S3-R6, piece
 * S3-5). Built on tentative owner decisions (2026-12-07); to be compared with
 * the owner's final answers.
 *
 * Outcomes, every amount to the msat and every date to the block:
 *   - "pay out everything" leaves at most 1 msat, which gives no main output,
 *     so drained is reachable (revs3b L4), at fee 0 (signet) and at the main
 *     network's 1 sat + 1,000 ppm;
 *   - S3-T9 at the core: m1 (1,000 sat, below UNPROTECTED_MAX) pays m2 its
 *     whole balance; drained only once the payment is settled on both
 *     commitments with no update under way; then watch_by is gone, the
 *     watcher stays for the payouts at E, the payout at E (201,143; 100,000
 *     once the path is down to the leaf transaction) is shown as not owed,
 *     the penalty data is still written, and no close request is offered;
 *   - S3-T10 at the core: the last payment fails back: balance exactly as
 *     before, drained never entered while it was in flight; a drained m1
 *     receives 500: the duty and watch_by are back at the add, and the
 *     secret is not released until the watch is armed and covered;
 *   - hostile (HH-20, run alone with the argument "hostile"): a host that
 *     claims the drain settled while an update or a payment is still under
 *     way, a one-sided drain, a pay-in to a drained member while its watch is
 *     off or its tower's retention lapsed, and a restored wallet: none ends or
 *     skips the duty.
 * The regtest outcomes are tests/regtest/drain_regtest.py. */
#include "../check.h"
#include "gazpacho/exit_drain.h"
#include "gazpacho/exit_request.h"
#include <string.h>

#define BAL_MSAT 1000000ull   /* b = 1,000 sat, at UNPROTECTED_MAX until the balance gate closes (plan section 6) */
#define DIST_SAT 201143ull    /* the distribution transaction's amount for member 1 on the regtest's T1-4 tree (spare
                               * rule 0, funding 804,835: plan section 5's second table; rev399a M-2) */
#define CHAN_SAT 100000ull    /* the channel payout (the leaf transaction confirmed) */
#define TIP 5000u
#define INTERVAL 121u         /* W - B - A - M on signet: 144 - 3 - 6 - 14 (exit.md 4.3) */

static gz_xd_chan_t chan(uint64_t own, uint64_t host, uint32_t oh, uint32_t hh, int pending)
{
    gz_xd_chan_t c;
    memset(&c, 0, sizeof c);
    c.own_msat = own; c.host_msat = host; c.own_htlcs = oh; c.host_htlcs = hh; c.pending = (uint8_t)pending;
    return c;
}

#define BURY 3u               /* B on signet (exit.md 4.3) */

/* cap 0: no tower set up; else one tower that counts and acknowledged the latest blob, with retain_until cap + 144
 * (so it covers while cap is ahead of the tip). The towers live in a ring, so several inputs can be alive at once. */
static gz_xd_tower_t tower_ring[32];
static size_t tower_next;

static gz_xd_in_t input(uint32_t tip, uint32_t cap, uint64_t payout)
{
    gz_xd_in_t in;
    memset(&in, 0, sizeof in);
    in.tip = tip; in.interval = INTERVAL; in.bury = BURY; in.payout_at_e = payout;
    if (cap) {
        gz_xd_tower_t *t = &tower_ring[tower_next++ % (sizeof tower_ring / sizeof tower_ring[0])];
        t->counts = 1; t->blobs = 1; t->acked = 1; t->retain_until = cap + GZ_XD_TOWER_MARGIN;
        in.towers = t; in.n_towers = 1;
    }
    return in;
}

/* the cap the towers give (watchtower.md 2.5: every counting tower that still holds a blob), 0 when none */
static uint32_t cap_of(const gz_xd_in_t *in)
{
    uint32_t cap = 0;
    for (size_t i = 0; i < in->n_towers; i++) {
        const gz_xd_tower_t *t = &in->towers[i];
        if (!t->counts || !t->acked || t->retain_until < in->tip) continue;
        uint32_t c = t->retain_until > GZ_XD_TOWER_MARGIN ? t->retain_until - GZ_XD_TOWER_MARGIN : 1;
        if (!cap || c < cap) cap = c;
    }
    return cap;
}

static gz_xd_duty_t duty(gz_xd_chan_t c, gz_xd_in_t in)
{
    gz_xd_duty_t d;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_OK);
    return d;
}

/* the duty is on: watch_by min(tip + interval, cap). Kills s3d-duty-always-ends. */
static void duty_on(gz_xd_chan_t c, gz_xd_in_t in)
{
    gz_xd_duty_t d = duty(c, in);
    uint32_t want = in.tip + INTERVAL, cap = cap_of(&in);
    if (cap && cap < want) want = cap;
    CHECK(!d.drained && d.penalty_duty && d.watch_by == want && d.payout_watch && d.keep_copies && !d.not_owed);
}

/* ---- pay out everything ---- */

static void drain_amount(void)
{
    uint64_t a, f, r;
    /* signet: fee 0 (S2-D7): everything goes, nothing left. Kills s3d-drain-not-largest. */
    CHECK(gz_xd_drain_amount(BAL_MSAT, 0, 0, &a, &f, &r) == GZ_XD_OK && a == BAL_MSAT && f == 0 && r == 0);
    /* the main network's 1 sat + 1,000 ppm (01 6.1) on 60,000 sat: amt + fee + residue = B, residue <= 1 msat,
     * and one msat more is too much */
    CHECK(gz_xd_drain_amount(60000000ull, 1000, 1000, &a, &f, &r) == GZ_XD_OK);
    CHECK(a + f + r == 60000000ull && r <= 1 && f == 1000 + a / 1000);
    CHECK(a + 1 + 1000 + (a + 1) / 1000 > 60000000ull);
    printf("drain: 60,000 sat at 1 sat + 1,000 ppm: amt_out %llu msat, fee %llu msat, residue %llu msat\n",
           (unsigned long long)a, (unsigned long long)f, (unsigned long long)r);
    CHECK(r / 1000 == 0);                                              /* no main output on either commitment */
    /* exhaustive over small balances and several rates: the largest amount, residue at most 1 msat */
    static const uint32_t ppm[] = {0, 1, 999, 1000, 2500, 500000, 999999, 1000000};
    static const uint64_t base[] = {0, 1, 1000};
    int worst = 0, all_max = 1;
    for (size_t i = 0; i < sizeof ppm / sizeof ppm[0]; i++)
        for (size_t j = 0; j < sizeof base / sizeof base[0]; j++)
            for (uint64_t b = base[j] + 1; b < base[j] + 3000; b++) {
                gz_xd_err_t e = gz_xd_drain_amount(b, base[j], ppm[i], &a, &f, &r);
                uint64_t pf = (a * ppm[i]) / 1000000u, pf1 = ((a + 1) * ppm[i]) / 1000000u;
                if (e != GZ_XD_OK || a + f + r != b || f != base[j] + pf || a + 1 + base[j] + pf1 <= b) all_max = 0;
                if ((int)r > worst) worst = (int)r;
            }
    CHECK(all_max);
    CHECK(worst == 1);                                                 /* at 10^6 ppm the residue is 1 msat at most */
    /* nothing to pay out: the base fee is not covered. Kills s3d-drain-base-equal. */
    CHECK(gz_xd_drain_amount(1000, 1000, 0, &a, &f, &r) == GZ_XD_NOTHING && a == 0 && f == 0 && r == 0);
    CHECK(gz_xd_drain_amount(999, 1000, 0, &a, &f, &r) == GZ_XD_NOTHING);
    CHECK(gz_xd_drain_amount(1001, 1000, 0, &a, &f, &r) == GZ_XD_OK && a == 1 && f == 1000 && r == 0);
    CHECK(gz_xd_drain_amount(BAL_MSAT, 0, GZ_XD_MAX_PPM + 1, &a, &f, &r) == GZ_XD_ARGUMENT);
    CHECK(gz_xd_drain_amount(BAL_MSAT, 0, 0, NULL, &f, &r) == GZ_XD_ARGUMENT);
}

/* ---- drained ---- */

static void drained_state(void)
{
    gz_xd_chan_t c = chan(0, 0, 0, 0, 0);
    CHECK(gz_xd_drained(&c));
    c = chan(999, 999, 0, 0, 0);                    /* the residue: below 1 sat on both. Kills s3d-both-msat. */
    CHECK(gz_xd_drained(&c));
    c = chan(1000, 0, 0, 0, 0); CHECK(!gz_xd_drained(&c));           /* Kills s3d-both-own-only. */
    c = chan(0, 1000, 0, 0, 0); CHECK(!gz_xd_drained(&c));           /* Kills s3d-both-host-only. */
    c = chan(0, 0, 1, 0, 0); CHECK(!gz_xd_drained(&c));              /* Kills s3d-in-flight-host-only. */
    c = chan(0, 0, 0, 1, 0); CHECK(!gz_xd_drained(&c));              /* Kills s3d-in-flight-own-only. */
    c = chan(0, 0, 0, 0, 1); CHECK(!gz_xd_drained(&c));              /* Kills s3d-update-ignored. */
    c = chan(0, 0, 0, 0, 0); c.restored = 1; CHECK(!gz_xd_drained(&c)); /* Kills s3d-restored-drained. */
    CHECK(!gz_xd_drained(NULL));
}

/* ---- the duty ---- */

static void duty_rules(void)
{
    /* with a balance: the duty, watch_by tip + interval, or the tower's cap when earlier. Kills s3d-cap-ignored,
     * s3d-cap-always. */
    duty_on(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(TIP, 0, DIST_SAT));
    duty_on(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(TIP, TIP + 50, DIST_SAT));
    duty_on(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(TIP, TIP + 500, DIST_SAT));
    gz_xd_duty_t d = duty(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(TIP, TIP + 50, DIST_SAT));
    CHECK(d.watch_by == TIP + 50);
    d = duty(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(TIP, TIP + 500, DIST_SAT));
    CHECK(d.watch_by == TIP + INTERVAL);
    /* drained: no penalty duty, no watch_by; the payout watch and the copies stay; not owed, with the amount that
     * applies. Kills s3d-duty-never-ends, s3d-payout-watch-dropped, s3d-copies-dropped, s3d-not-owed-never. */
    d = duty(chan(0, 0, 0, 0, 0), input(TIP, TIP + 50, DIST_SAT));
    CHECK(d.drained && !d.penalty_duty && d.watch_by == 0 && d.payout_watch && d.keep_copies && d.not_owed);
    CHECK(d.payout_at_e == DIST_SAT);
    /* a breach found while drained: the duty stays until the penalty is resolved (fix round 1, below). Kills
     * s3d-breach-ignored. */
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_REVOKED;
    d = duty(chan(0, 0, 0, 0, 0), in);
    CHECK(d.breach && d.penalty_duty && d.watch_by == TIP + INTERVAL && d.keep_copies && d.closed);
    /* the channel output spent by a payout or a current commitment, buried: no duty at all. Kills
     * s3d-spent-ignored. */
    in = input(TIP, 0, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_PAYOUT; in.spend.depth = BURY;
    d = duty(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), in);
    CHECK(!d.drained && !d.penalty_duty && d.watch_by == 0 && !d.payout_watch && !d.keep_copies && !d.not_owed);
    CHECK(d.closed && !d.breach && !d.escalate);
    /* refusals */
    in = input(TIP, 0, DIST_SAT);
    in.interval = 0;
    gz_xd_chan_t c = chan(0, 0, 0, 0, 0);
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT && !d.drained && !d.not_owed);
    CHECK(gz_xd_duty(NULL, &in, &d) == GZ_XD_ARGUMENT && gz_xd_duty(&c, &in, NULL) == GZ_XD_ARGUMENT);
    /* a date that would wrap is held at the top */
    d = duty(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(UINT32_MAX - 10, 0, DIST_SAT));
    CHECK(d.penalty_duty && d.watch_by == UINT32_MAX);
}

/* ---- S3-T9: m1 pays m2 its whole balance ---- */

static void t9_drain(void)
{
    uint64_t a, f, r, m2 = 0;
    CHECK(gz_xd_drain_amount(BAL_MSAT, 0, 0, &a, &f, &r) == GZ_XD_OK && a == BAL_MSAT && r == 0);
    /* before: the duty */
    duty_on(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), input(TIP, 0, DIST_SAT));
    /* the payment offered: on the host's commitment first, then on both, then removed on one side (fulfilled), its
     * revocation outstanding: never drained */
    duty_on(chan(BAL_MSAT, BAL_MSAT - a, 0, 1, 1), input(TIP, 0, DIST_SAT));
    duty_on(chan(BAL_MSAT - a, BAL_MSAT - a, 1, 1, 0), input(TIP, 0, DIST_SAT));
    duty_on(chan(BAL_MSAT - a, BAL_MSAT - a, 1, 0, 1), input(TIP, 0, DIST_SAT));
    /* settled on both commitments, nothing under way: drained */
    m2 += a;
    gz_xd_chan_t done = chan(BAL_MSAT - a - f, BAL_MSAT - a - f, 0, 0, 0);
    gz_xd_duty_t d = duty(done, input(TIP + 1, 0, DIST_SAT));
    CHECK(m2 == BAL_MSAT && done.own_msat == 0 && done.host_msat == 0);
    CHECK(d.drained && !d.penalty_duty && d.watch_by == 0 && d.not_owed && d.payout_at_e == DIST_SAT && d.payout_watch);
    CHECK(d.keep_copies);
    /* the path published down to the leaf transaction: the amount shown follows the payout that applies */
    d = duty(done, input(TIP + 40, 0, CHAN_SAT));
    CHECK(d.drained && d.not_owed && d.payout_at_e == CHAN_SAT);
    /* a drained member is not offered a close request (S3-R3; D-s3spec-12) */
    gz_xq_consts_t K;
    gz_xq_t q;
    gz_xq_ask_in_t ask;
    gz_xq_consts_signet(&K);
    memset(&q, 0, sizeof q);
    memset(&ask, 0, sizeof ask);
    ask.tip = TIP; ask.ask_by = TIP + 100; ask.origin = GZ_XQ_PERSON; ask.stake = (uint8_t)!gz_xd_drained(&done);
    CHECK(gz_xq_ask(&q, &K, &ask) == GZ_XQ_ASK_NO_STAKE && !q.saved);
    printf("S3-T9: m1 paid m2 %llu msat (fee %llu); drained: watch_by none, the payout at E %llu shown not owed "
           "(%llu once the leaf transaction is on chain), no close request offered\n",
           (unsigned long long)a, (unsigned long long)f, DIST_SAT, CHAN_SAT);
}

/* ---- S3-T10: a payment fails back; a drained member is paid again ---- */

static void t10_failback(void)
{
    uint64_t before = BAL_MSAT, pay = BAL_MSAT;
    gz_xd_chan_t c = chan(before, before - pay, 0, 1, 1);
    duty_on(c, input(TIP, 0, DIST_SAT));
    c = chan(before - pay, before - pay, 1, 1, 0);                    /* in flight on both: the main output is gone */
    duty_on(c, input(TIP, 0, DIST_SAT));
    c = chan(before - pay, before, 1, 0, 1);                          /* failing back */
    duty_on(c, input(TIP, 0, DIST_SAT));
    c = chan(before, before, 0, 0, 0);                                /* failed back: exactly as before */
    CHECK(c.own_msat == BAL_MSAT && c.host_msat == BAL_MSAT);
    duty_on(c, input(TIP, 0, DIST_SAT));
}

static void t10_return(void)
{
    const uint64_t in_msat = 500000ull;                               /* 500 sat */
    gz_xd_in_t in = input(TIP, TIP + 60, DIST_SAT);
    /* drained: no duty, but the copies are still written (so a revoked drained-period state has its blobs) */
    gz_xd_duty_t d = duty(chan(0, 0, 0, 0, 0), in);
    CHECK(d.drained && !d.penalty_duty && d.keep_copies);
    /* the host offers 500: on its commitment, then on both: the duty and watch_by are back at the add */
    gz_xd_chan_t c = chan(0, 0, 0, 1, 1);
    duty_on(c, in);
    c = chan(0, 0, 1, 1, 0);
    duty_on(c, in);
    /* the batch that releases the secret: not before the watch is armed (Kills s3d-return-unarmed). */
    CHECK(!gz_xd_may_credit(&c, &in, 0));
    CHECK(gz_xd_may_credit(&c, &in, 1));
    /* the tower's retention lapsed while drained (its cap at or below the tip): it does not cover, and the return
     * waits until it is extended. Kills s3d-tower-lapsed-at-tip, s3d-return-no-tower. */
    gz_xd_in_t lapsed = input(TIP, TIP, DIST_SAT);
    CHECK(gz_xd_credit(&c, &lapsed, 1) == GZ_XD_CREDIT_NO_TOWER);
    lapsed = input(TIP, TIP - 30, DIST_SAT);
    CHECK(gz_xd_credit(&c, &lapsed, 1) == GZ_XD_CREDIT_NO_TOWER);
    lapsed = input(TIP, TIP + 1, DIST_SAT);
    CHECK(gz_xd_credit(&c, &lapsed, 1) == GZ_XD_CREDIT_YES && gz_xd_may_credit(&c, &lapsed, 1));
    /* watch_by not ahead of the tip (the date held at the top at the last tip, no tower): refused. Kills
     * s3d-return-uncovered, s3d-return-at-tip. */
    gz_xd_in_t top = input(UINT32_MAX, 0, DIST_SAT);
    CHECK(gz_xd_credit(&c, &top, 1) == GZ_XD_CREDIT_UNCOVERED);
    /* credited: 500 sat on both, the duty stays */
    c = chan(in_msat, in_msat, 0, 0, 0);
    duty_on(c, in);
    printf("S3-T10: a failed-back payment leaves the balance exactly %llu msat, never drained in flight; a drained "
           "m1 offered %llu msat has the duty back at the add, the secret held until the watch is armed and "
           "covered\n", (unsigned long long)BAL_MSAT, (unsigned long long)in_msat);
}

/* ---- fix round 1 (reviews a and b of #399) ---- */

static gz_xd_out_t out(uint8_t role, uint8_t by, uint32_t depth, uint32_t pay_index)
{
    gz_xd_out_t o;
    memset(&o, 0, sizeof o);
    o.role = role; o.by = by; o.depth = depth; o.pay_index = pay_index;
    return o;
}

/* rev399a M-1, the brief's (2): every way each watched output of a revoked host commitment can be spent (channel.md
 * 4.2, 4.3, 5.1, 10.3) and what it does to the duty, against a table written here, not derived from the core.
 * Kills s3d-fate-anchor, s3d-fate-ours, s3d-fate-second-stage, s3d-fate-claim-unburied, s3d-fate-lost,
 * s3d-fate-unspent, s3d-fate-penalty-unburied, s3d-fate-buried-at-one, s3d-fate-ours-any, s3d-fate-unknown-done
 * (CHECK(all) below). */
static void spends_table(void)
{
    enum { W = GZ_XD_FATE_WATCH, C = GZ_XD_FATE_CHILD, D = GZ_XD_FATE_DONE, L = GZ_XD_FATE_LOST,
           U = GZ_XD_FATE_UNKNOWN, G = GZ_XD_FATE_LOSING };
    static const char *roles[] = {"to_local", "to_remote", "payment", "second_stage", "anchor"};
    static const char *bys[] = {"unspent", "our_penalty", "our_claim", "host_htlc", "host_delay", "unknown"};
    static const char *fates[] = {"WATCH", "CHILD", "DONE", "LOST", "UNKNOWN", "LOSING"};
    /* [role][by]: before burial (in the mempool, confirmed once, depth BURY - 1), then buried (depth BURY). Fix round 2
     * (rev399c 1 = rev399d 1): the host's delay leaf is LOSING (G) until buried: still owed, the copies kept. */
    static const uint8_t before[5][6] = {
        /* to_local     */ {W, W, U, U, G, U},
        /* to_remote    */ {D, U, D, U, U, U},
        /* payment      */ {W, W, W, C, U, U},
        /* second_stage */ {W, W, U, U, G, U},
        /* anchor       */ {D, D, D, D, D, D}};
    static const uint8_t buried[5][6] = {
        /* to_local     */ {W, D, U, U, L, U},
        /* to_remote    */ {D, U, D, U, U, U},
        /* payment      */ {W, D, D, C, U, U},
        /* second_stage */ {W, D, U, U, L, U},
        /* anchor       */ {D, D, D, D, D, D}};
    /* every row along one history: the mempool, confirmed once, BURY - 1, BURY, deep, then a reorg below B (BURY -
     * 1), and a reorg back to the mempool: the fate follows the depth each time (nothing is kept between calls) */
    static const uint32_t hist[] = {0, 1, BURY - 1, BURY, BURY + 100, BURY - 1, 0};
    static const int deep[] = {0, 0, 0, 1, 1, 0, 0};
    int all = 1;
    for (uint8_t r = 0; r < 5; r++)
        for (uint8_t b = 0; b < 6; b++)
            for (size_t h = 0; h < sizeof hist / sizeof hist[0]; h++) {
                gz_xd_out_t o = out(r, b, hist[h], 0);
                gz_xd_fate_t f = gz_xd_fate(&o, BURY), want = deep[h] ? buried[r][b] : before[r][b];
                if (f != want) {
                    printf("spends: %s spent by %s at depth %u (step %zu): %s, want %s\n", roles[r], bys[b], hist[h],
                           h, fates[f], fates[want]);
                    all = 0;
                }
            }
    CHECK(all);   /* fix round 2: also kills s3d-fate-lost-unburied, s3d-fate-lost-never */
    gz_xd_out_t o = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    CHECK(gz_xd_fate(NULL, BURY) == GZ_XD_FATE_UNKNOWN && gz_xd_fate(&o, 0) == GZ_XD_FATE_UNKNOWN);
    o.role = 9;
    CHECK(gz_xd_fate(&o, BURY) == GZ_XD_FATE_UNKNOWN);
    /* the channel output itself: each spend kind along a history (the mempool, confirmed once, BURY - 1, BURY, deep,
     * then a reorg below B and one back to the mempool), on a channel with a balance. watch_by: tip + interval, and on
     * a breach or an unexplained spend at most tip - depth + 1 + interval (fix round 2, rev399d 2). */
    struct { uint8_t kind; uint32_t depth; uint8_t duty, closed, breach, esc, payout_watch, keep; uint32_t by; } k[] = {
        {GZ_XD_SPEND_NONE, 0, 1, 0, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_PAYOUT, 0, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},             /* may be undone: still watched */
        {GZ_XD_SPEND_PAYOUT, 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_PAYOUT, BURY - 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_PAYOUT, BURY, 0, 1, 0, 0, 0, 0, 0},
        {GZ_XD_SPEND_PAYOUT, BURY + 100, 0, 1, 0, 0, 0, 0, 0},
        {GZ_XD_SPEND_PAYOUT, BURY - 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},      /* reorg below B: back */
        {GZ_XD_SPEND_PAYOUT, 0, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CURRENT, 0, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CURRENT, 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CURRENT, BURY - 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CURRENT, BURY, 0, 1, 0, 0, 0, 0, 0},
        {GZ_XD_SPEND_CURRENT, BURY + 100, 0, 1, 0, 0, 0, 0, 0},
        {GZ_XD_SPEND_CURRENT, BURY - 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CURRENT, 0, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        /* a breach: the payouts at E stay watched until the revoked commitment is buried (it can still leave the
         * chain: audit fab-s3, #399 L2; the column was 0 at every depth before) */
        {GZ_XD_SPEND_REVOKED, 0, 1, 1, 1, 0, 1, 1, TIP + INTERVAL},            /* no outputs listed: to_local owed */
        {GZ_XD_SPEND_REVOKED, 1, 1, 1, 1, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_REVOKED, BURY - 1, 1, 1, 1, 0, 1, 1, TIP + INTERVAL - (BURY - 2)},
        {GZ_XD_SPEND_REVOKED, BURY, 1, 1, 1, 0, 0, 1, TIP + INTERVAL - (BURY - 1)},
        {GZ_XD_SPEND_REVOKED, BURY + 10, 1, 1, 1, 0, 0, 1, TIP + INTERVAL - (BURY + 9)}, /* buried: no end */
        {GZ_XD_SPEND_REVOKED, BURY - 1, 1, 1, 1, 0, 1, 1, TIP + INTERVAL - (BURY - 2)},
        {GZ_XD_SPEND_REVOKED, 0, 1, 1, 1, 0, 1, 1, TIP + INTERVAL},
        /* a close or a move of the factory (or a payout above the channel output): as a payout (#399 L1) */
        {GZ_XD_SPEND_CLOSED, 0, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CLOSED, 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CLOSED, BURY - 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_CLOSED, BURY, 0, 1, 0, 0, 0, 0, 0},
        {GZ_XD_SPEND_CLOSED, BURY + 100, 0, 1, 0, 0, 0, 0, 0},
        {GZ_XD_SPEND_CLOSED, BURY - 1, 1, 1, 0, 0, 1, 1, TIP + INTERVAL},      /* reorg below B: back */
        {GZ_XD_SPEND_UNEXPLAINED, 0, 1, 1, 0, 1, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_UNEXPLAINED, 1, 1, 1, 0, 1, 1, 1, TIP + INTERVAL},
        {GZ_XD_SPEND_UNEXPLAINED, BURY - 1, 1, 1, 0, 1, 1, 1, TIP + INTERVAL - (BURY - 2)},
        {GZ_XD_SPEND_UNEXPLAINED, BURY, 1, 1, 0, 1, 1, 1, TIP + INTERVAL - (BURY - 1)},
        {GZ_XD_SPEND_UNEXPLAINED, BURY + 10, 1, 1, 0, 1, 1, 1, TIP + INTERVAL - (BURY + 9)},
        {GZ_XD_SPEND_UNEXPLAINED, BURY - 1, 1, 1, 0, 1, 1, 1, TIP + INTERVAL - (BURY - 2)},
        {GZ_XD_SPEND_UNEXPLAINED, 0, 1, 1, 0, 1, 1, 1, TIP + INTERVAL}};
    int ok = 1;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        gz_xd_in_t in = input(TIP, 0, DIST_SAT);
        in.spend.kind = k[i].kind; in.spend.depth = k[i].depth;
        gz_xd_duty_t d = duty(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), in);
        if (d.penalty_duty != k[i].duty || d.closed != k[i].closed || d.breach != k[i].breach ||
            d.escalate != k[i].esc || d.payout_watch != k[i].payout_watch || d.keep_copies != k[i].keep ||
            d.watch_by != k[i].by) {
            printf("spends: the channel output, kind %u depth %u: duty %u closed %u breach %u escalate %u by %u\n",
                   k[i].kind, k[i].depth, d.penalty_duty, d.closed, d.breach, d.escalate, d.watch_by);
            ok = 0;
        }
    }
    CHECK(ok);   /* Kills s3d-closed-never, s3d-spent-unburied, s3d-spent-payout-only, s3d-unexplained-quiet,
                  * s3d-unexplained-unwatched, s3d-breach-date-ignored, s3d-closed-kind-unburied,
                  * s3d-closed-kind-never, s3d-breach-payout-watch-off, s3d-breach-payout-watch-edge,
                  * s3d-breach-payout-watch-on. */
    /* refusals of the input */
    gz_xd_chan_t c = chan(BAL_MSAT, BAL_MSAT, 0, 0, 0);
    gz_xd_duty_t d;
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.bury = 0;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_ARGUMENT); /* s3d-input-bury */
    in = input(TIP, 0, DIST_SAT); in.n_towers = 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    in = input(TIP, 0, DIST_SAT); in.n_outs = 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    gz_xd_tower_t many[GZ_XD_MAX_TOWERS + 1];
    memset(many, 0, sizeof many);
    in = input(TIP, 0, DIST_SAT); in.towers = many; in.n_towers = GZ_XD_MAX_TOWERS + 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);                 /* Kills s3d-input-tower-bound. */
    in.n_towers = GZ_XD_MAX_TOWERS;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_OK);
    in = input(TIP, 0, DIST_SAT); in.spend.kind = GZ_XD_SPEND_CLOSED + 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    gz_xd_out_t bad[2] = {out(GZ_XD_ROLE_ANCHOR + 1, 0, 0, 0), out(0, GZ_XD_BY_UNKNOWN + 1, 0, 0)};
    in = input(TIP, 0, DIST_SAT); in.spend.kind = GZ_XD_SPEND_REVOKED; in.outs = &bad[0]; in.n_outs = 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    in.outs = &bad[1];
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    printf("spends: 5 roles x 6 spenders and 5 kinds of spend of the channel output, each along the mempool, "
           "confirmed, BURY - 1, BURY, deep and two reorgs, as the table in exit_drain.h\n");
}

/* HH-20e (rev399b M1): the channel output spent by a revoked host commitment, then a payment offered on the dead
 * channel: never credited, and the reason says breach, also once the penalty path has resolved. Spent by a payout or
 * a current commitment, buried or not: never credited (closed). Kills s3d-return-breach, s3d-return-closed,
 * s3d-return-unexplained. */
static void hostile_breach_credit(void)
{
    gz_xd_chan_t c = chan(0, 0, 1, 1, 0);                             /* 500 sat offered to the drained member */
    gz_xd_in_t in = input(TIP, TIP + 60, DIST_SAT);
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);              /* the open channel, armed and covered */
    in.spend.kind = GZ_XD_SPEND_REVOKED;
    for (uint32_t depth = 0; depth < BURY + 5; depth++) {
        in.spend.depth = depth;
        CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_BREACH && !gz_xd_may_credit(&c, &in, 1));
    }
    /* the revoked drained-period state: its to_local swept by the host after W (the penalty missed), or taken by the
     * member's penalty and buried: resolved, the duty ends, and still no credit */
    gz_xd_out_t lost[2] = {out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_HOST_DELAY, 10, 0), out(GZ_XD_ROLE_ANCHOR, 0, 0, 0)};
    in.outs = lost; in.n_outs = 2;
    gz_xd_duty_t d = duty(c, in);
    CHECK(!d.breach && !d.penalty_duty && d.escalate && d.closed && d.owed == 0);
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_BREACH);
    gz_xd_out_t won = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    in.outs = &won; in.n_outs = 1;
    d = duty(c, in);
    CHECK(!d.breach && !d.penalty_duty && !d.escalate && !d.keep_copies && d.closed);
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_BREACH);
    /* a payout or a current commitment, not yet buried (the duty still runs) or buried: closed */
    static const uint8_t kinds[] = {GZ_XD_SPEND_PAYOUT, GZ_XD_SPEND_CURRENT, GZ_XD_SPEND_CLOSED};
    for (size_t i = 0; i < 3; i++) {
        in = input(TIP, TIP + 60, DIST_SAT);
        in.spend.kind = kinds[i]; in.spend.depth = 1;
        CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_CLOSED);
        in.spend.depth = BURY;
        CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_CLOSED);
    }
    in = input(TIP, TIP + 60, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_UNEXPLAINED;
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_UNEXPLAINED);
    d = duty(c, in);
    CHECK(d.escalate && d.penalty_duty && d.payout_watch && d.keep_copies);
    /* audit fab-s3, #399 L3: a restored channel, and one whose close request is saved, are never credited, armed
     * and covered or not: the gate itself says no, with its own reason. Kills s3d-return-restored,
     * s3d-return-closing. */
    in = input(TIP, TIP + 60, DIST_SAT);
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);
    c.restored = 1;
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_RESTORED && !gz_xd_may_credit(&c, &in, 1));
    c.restored = 0; c.closing = 1;
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_CLOSING && !gz_xd_may_credit(&c, &in, 1));
    d = duty(c, in);
    CHECK(d.penalty_duty && d.watch_by == TIP + 60);                  /* the duty itself is untouched by it */
    in.spend.kind = GZ_XD_SPEND_REVOKED;                              /* a breach is still said first */
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_BREACH);
    c.closing = 0;
    printf("HH-20e: a channel closed by a revoked host commitment is never credited (breach, at every depth, also "
           "once resolved); closed by a payout or a current commitment, buried or not: closed\n");
}

/* HH-20f (rev399a M-1, the brief's (2)): the cheater's second stage does not end the duty. Only the member's own
 * penalty buried to B, or the value swept to it, ends each output's duty. Kills s3d-child-ends, s3d-child-any-index,
 * s3d-breach-no-to-local, s3d-breach-owed-ignored, s3d-breach-escalate-quiet, s3d-breach-holds. */
static void hostile_second_stage(void)
{
    gz_xd_chan_t c = chan(BAL_MSAT, BAL_MSAT, 0, 0, 0);
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_REVOKED; in.spend.depth = BURY + 20; in.n_pay = 2;
    const uint32_t by = TIP + 1 + INTERVAL - (BURY + 20);              /* the breach's date bound (rev399d 2) */
    /* the revoked state: to_local taken by our penalty (buried), the member's to_remote, two payment outputs; the
     * host spends payment 1 with its HTLC transaction */
    gz_xd_out_t o[6];
    o[0] = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    o[1] = out(GZ_XD_ROLE_TO_REMOTE, GZ_XD_BY_NONE, 0, 0);
    o[2] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    o[3] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_HOST_HTLC, 4, 1);
    o[4] = out(GZ_XD_ROLE_ANCHOR, GZ_XD_BY_UNKNOWN, 3, 0);            /* a stranger takes the P2A: not watched */
    in.outs = o; in.n_outs = 5;
    gz_xd_duty_t d = duty(c, in);
    /* the second stage's output not yet seen: the duty holds, on the child */
    CHECK(d.breach && d.penalty_duty && d.owed == 1 && d.watch_by == by && d.keep_copies && !d.escalate);
    /* Kills s3d-child-ends, s3d-child-any-role. */
    /* the second stage's output seen, unspent; then a second stage of another payment taken: still owed */
    o[5] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_NONE, 0, 1);
    in.n_outs = 6;
    d = duty(c, in);
    CHECK(d.breach && d.penalty_duty && d.owed == 1);
    o[5] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    d = duty(c, in);
    CHECK(d.breach && d.penalty_duty && d.owed == 1);
    /* our target-2 penalty on it, not yet buried: owed; buried: resolved, every duty ends */
    o[5] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_OUR_PENALTY, BURY - 1, 1);
    d = duty(c, in);
    CHECK(d.breach && d.penalty_duty && d.owed == 1);
    o[5].depth = BURY;
    d = duty(c, in);
    CHECK(!d.breach && !d.penalty_duty && d.owed == 0 && !d.escalate && !d.keep_copies && !d.payout_watch);
    /* the host's delay leaf after W, confirmed once: still owed (our top rung may still win), escalated, the copies
     * kept (fix round 2); buried: resolved, escalated (the penalty failed) */
    o[5] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_HOST_DELAY, 1, 1);
    d = duty(c, in);
    CHECK(d.breach && d.penalty_duty && d.escalate && d.keep_copies && d.owed == 1);
    o[5].depth = BURY;
    d = duty(c, in);
    CHECK(!d.breach && !d.penalty_duty && d.escalate);
    /* the to_local's penalty not yet buried: owed */
    o[5] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_OUR_PENALTY, BURY, 1);
    o[0].depth = BURY - 1;
    d = duty(c, in);
    CHECK(d.breach && d.owed == 1);
    /* the to_local not listed (every revoked host state has one: the host's floor): owed */
    o[0] = out(GZ_XD_ROLE_ANCHOR, GZ_XD_BY_NONE, 0, 0);
    d = duty(c, in);
    CHECK(d.breach && d.owed == 1);                                   /* Kills s3d-breach-to-local. */
    /* a spend of an output nobody can explain: escalated and owed */
    o[0] = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    o[1] = out(GZ_XD_ROLE_TO_REMOTE, GZ_XD_BY_UNKNOWN, BURY, 0);
    d = duty(c, in);
    CHECK(d.breach && d.penalty_duty && d.escalate && d.owed == 1);   /* Kills s3d-breach-unknown-quiet,
                                                                       * s3d-breach-unknown-not-owed. */
    /* a drained member's breach: the duty and its date, whatever the drained state says */
    o[1] = out(GZ_XD_ROLE_TO_REMOTE, GZ_XD_BY_NONE, 0, 0);
    o[3] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_NONE, 0, 1);
    d = duty(chan(0, 0, 0, 0, 0), in);
    CHECK(d.breach && d.penalty_duty && !d.drained && !d.not_owed && d.watch_by == by);
    printf("HH-20f: the host's second stage moves the duty to its output; only the member's penalty buried to B, "
           "its own claim, or the host's win after W (escalated) ends an output's duty\n");
}

/* HH-20g (rev399b M2, the brief's (3)): a tower whose retention lapsed, that has not acknowledged the latest blob, or
 * that does not count, does not cover the channel and gives no cap; the return needs one working tower of two. Kills
 * s3d-tower-lapsed-counts, s3d-tower-unacked-counts, s3d-tower-not-counting, s3d-return-no-tower, s3d-tower-margin. */
static void hostile_lapsed_tower(void)
{
    gz_xd_chan_t c = chan(0, 0, 1, 1, 0);
    gz_xd_tower_t t[2];
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.towers = t; in.n_towers = 2;
    memset(t, 0, sizeof t);
    /* A lapsed while drained (every blob past its retain_until, 30 blocks ago: it holds none), B working (cap TIP +
     * 300) */
    t[0].counts = 1; t[0].blobs = 4; t[0].acked = 0; t[0].retain_until = 0;
    t[1].counts = 1; t[1].blobs = 4; t[1].acked = 4; t[1].retain_until = TIP + 300 + GZ_XD_TOWER_MARGIN;
    gz_xd_duty_t d = duty(c, in);
    CHECK(d.towers_covering == 1 && d.watch_by == TIP + INTERVAL);     /* A neither covers nor caps */
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);
    /* B lapses too: past its retain_until, it holds none; no credit until one is extended */
    t[1].acked = 0; t[1].retain_until = 0;
    d = duty(c, in);
    CHECK(d.towers_covering == 0 && d.watch_by == TIP + INTERVAL && d.penalty_duty);
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* B extended but its acknowledgement of a blob is not in (the latest, or an earlier one): not covering; the
     * blobs it holds still cap (2.5; HH-20i) */
    t[1].retain_until = TIP + 50 + GZ_XD_TOWER_MARGIN; t[1].acked = 3;
    CHECK(duty(c, in).towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* acknowledged but no longer counting (not live, or the host's) */
    t[1].acked = 4; t[1].counts = 0;
    CHECK(duty(c, in).towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* working again: covers, and its cap TIP + 50 sets watch_by */
    t[1].counts = 1;
    d = duty(c, in);
    CHECK(d.towers_covering == 1 && d.watch_by == TIP + 50 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);
    /* one block from lapsing (cap TIP + 1) still covers; at the tip it does not */
    t[1].retain_until = TIP + 1 + GZ_XD_TOWER_MARGIN;
    CHECK(duty(c, in).towers_covering == 1 && duty(c, in).watch_by == TIP + 1);
    /* a retention below the margin never covers (no wrap); held, it caps at a date already past, never 0 ("none") */
    t[1].retain_until = GZ_XD_TOWER_MARGIN - 44;
    CHECK(duty(c, in).towers_covering == 0);
    gz_xd_in_t low = input(10, 0, DIST_SAT);
    gz_xd_tower_t lt = {1, 1, 1, GZ_XD_TOWER_MARGIN - 44};
    low.towers = &lt; low.n_towers = 1;
    CHECK(duty(c, low).towers_covering == 0 && gz_xd_credit(&c, &low, 1) == GZ_XD_CREDIT_NO_TOWER);
    CHECK(duty(c, low).watch_by == 1 && duty(c, low).penalty_duty);   /* Kills s3d-tower-margin. */
    /* both working: both cover, the earlier cap wins */
    t[0].acked = 4; t[0].retain_until = TIP + 80 + GZ_XD_TOWER_MARGIN;
    t[1].retain_until = TIP + 70 + GZ_XD_TOWER_MARGIN;
    d = duty(c, in);
    CHECK(d.towers_covering == 2 && d.watch_by == TIP + 70);
    /* no tower ever given the blobs: the member's own armed watch (CH-20 (a)); a lapsed or non-counting tower is
     * listed, never left out (rev399c 6) */
    in.n_towers = 0; in.towers = NULL;
    CHECK(gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES && duty(c, in).towers_covering == 0);
    printf("HH-20g: a lapsed, unacknowledged or not-counting tower neither covers nor caps; the return needs one "
           "working tower of two\n");
}

/* ---- fix round 2 (reviews c and d of #399) ---- */

/* HH-20h (rev399c 1 = rev399d 1): after W the host's delay leaf sweeps the revoked state's to_local (or a
 * second-stage output) while the member's penalty was missed. In the mempool, confirmed once, or at BURY - 1 the
 * member's top rung can still replace it or win after a reorg: the duty, the copies and the date stay, escalated,
 * until the host's spend is at depth B; a reorg below B brings them back. Kills s3d-fate-lost-unburied,
 * s3d-fate-lost-never, s3d-breach-losing-quiet, s3d-breach-losing-not-owed. */
static void hostile_host_sweep_unburied(void)
{
    static const uint8_t roles[] = {GZ_XD_ROLE_TO_LOCAL, GZ_XD_ROLE_SECOND_STAGE};
    gz_xd_chan_t c = chan(BAL_MSAT, BAL_MSAT, 0, 0, 0);
    for (size_t r = 0; r < 2; r++) {
        gz_xd_in_t in = input(TIP, 0, DIST_SAT);
        in.spend.kind = GZ_XD_SPEND_REVOKED; in.spend.depth = 1; in.n_pay = 1;
        gz_xd_out_t o[5];
        o[0] = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
        o[1] = out(GZ_XD_ROLE_TO_REMOTE, GZ_XD_BY_NONE, 0, 0);
        o[2] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_HOST_HTLC, BURY, 0);
        o[3] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_OUR_PENALTY, BURY, 0);
        o[4] = out(GZ_XD_ROLE_ANCHOR, GZ_XD_BY_NONE, 0, 0);
        size_t at = roles[r] == GZ_XD_ROLE_TO_LOCAL ? 0 : 3;
        in.outs = o; in.n_outs = 5;
        static const uint32_t hist[] = {0, 1, BURY - 1, BURY, BURY + 50, BURY - 1, 0};
        static const int deep[] = {0, 0, 0, 1, 1, 0, 0};
        int ok = 1;
        for (size_t h = 0; h < sizeof hist / sizeof hist[0]; h++) {
            o[at] = out(roles[r], GZ_XD_BY_HOST_DELAY, hist[h], 0);
            gz_xd_duty_t d = duty(c, in);
            if (deep[h] ? (d.breach || d.penalty_duty || d.keep_copies || d.watch_by || !d.escalate || !d.closed)
                        : (!d.breach || !d.penalty_duty || !d.keep_copies || d.watch_by != TIP + INTERVAL ||
                           !d.escalate || d.owed != 1 || d.missing))
                ok = 0;
            if (gz_xd_credit(&c, &in, 1) != GZ_XD_CREDIT_BREACH) ok = 0;
        }
        CHECK(ok);
        /* our top rung replaces the host's sweep: owed until buried, not escalated; buried: resolved */
        o[at] = out(roles[r], GZ_XD_BY_OUR_PENALTY, 0, 0);
        gz_xd_duty_t d = duty(c, in);
        CHECK(d.breach && d.owed == 1 && !d.escalate && d.keep_copies);
        o[at].depth = BURY;
        d = duty(c, in);
        CHECK(!d.breach && !d.penalty_duty && !d.escalate);
    }
    printf("HH-20h: the host's delay-leaf sweep after W holds the duty, the copies and the date (escalated) in the "
           "mempool, confirmed once and at B - 1; only at depth B is the output lost; a reorg below B brings the "
           "duty back\n");
}

/* HH-20i (rev399c 2): the date cap follows watchtower.md 2.5 exactly: "The member's `watch_by` date (`exit.md`
 * 10.2) MUST NOT be later than the earliest `retain_until`, less 144 blocks, among the state blobs its counting
 * towers hold for a channel whose output is unspent" (and WT-T22; a blob is held "until the tip passes
 * `retain_until`", WT-T10: still returned at retain_until - 1). So a counting tower caps while it holds any blob,
 * working or not: in its last 144 blocks, or with a blob not yet acknowledged. Kills s3d-tower-cap-working-only,
 * s3d-tower-holds-past, s3d-tower-holds-at-tip, s3d-tower-not-counting, s3d-tower-lapsed-at-tip. */
static void hostile_tower_cap(void)
{
    gz_xd_chan_t c = chan(0, 0, 1, 1, 0);
    gz_xd_tower_t t[2];
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    memset(t, 0, sizeof t);
    in.towers = t; in.n_towers = 1;
    /* one tower, every blob acknowledged, retain_until TIP + 144 (in the band): caps at TIP, does not work */
    t[0].counts = 1; t[0].blobs = 3; t[0].acked = 3; t[0].retain_until = TIP + GZ_XD_TOWER_MARGIN;
    gz_xd_duty_t d = duty(c, in);
    CHECK(d.watch_by == TIP && d.towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* one counting tower, the latest blob not yet acknowledged, the others held to TIP + 200: caps at TIP + 56 */
    t[0].blobs = 4; t[0].acked = 3; t[0].retain_until = TIP + 200;
    d = duty(c, in);
    CHECK(d.watch_by == TIP + 56 && d.towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* a band tower and a working one: one works, but the date is TIP: UNCOVERED */
    in.n_towers = 2;
    t[0].blobs = 3; t[0].acked = 3; t[0].retain_until = TIP + GZ_XD_TOWER_MARGIN;
    t[1].counts = 1; t[1].blobs = 3; t[1].acked = 3; t[1].retain_until = TIP + 300 + GZ_XD_TOWER_MARGIN;
    d = duty(c, in);
    CHECK(d.watch_by == TIP && d.towers_covering == 1 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_UNCOVERED);
    /* a late-acknowledging tower and a working one: credited, with the late tower's date TIP + 56 */
    t[0].blobs = 4; t[0].acked = 3; t[0].retain_until = TIP + 200;
    d = duty(c, in);
    CHECK(d.watch_by == TIP + 56 && d.towers_covering == 1 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);
    /* the edges: retain_until TIP + 145 works, watch_by TIP + 1; at the tip still held (caps at TIP - 144); one
     * block past: holds none, no cap */
    in.n_towers = 1;
    t[0].blobs = 3; t[0].acked = 3; t[0].retain_until = TIP + GZ_XD_TOWER_MARGIN + 1;
    d = duty(c, in);
    CHECK(d.watch_by == TIP + 1 && d.towers_covering == 1 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);
    t[0].retain_until = TIP;
    d = duty(c, in);
    CHECK(d.watch_by == TIP - GZ_XD_TOWER_MARGIN && d.towers_covering == 0);
    t[0].acked = 0; t[0].retain_until = TIP - 1;
    d = duty(c, in);
    CHECK(d.watch_by == TIP + INTERVAL && d.towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    t[0].acked = 3;                                       /* the same, acknowledgements still listed: past is past */
    CHECK(duty(c, in).watch_by == TIP + INTERVAL);
    /* a tower that does not count gives no cap (2.5: its counting towers) */
    t[0].counts = 0; t[0].retain_until = TIP + 10;
    CHECK(duty(c, in).watch_by == TIP + INTERVAL);
    printf("HH-20i: watch_by is capped by every counting tower that holds a blob (retain_until - 144), in its last "
           "144 blocks or acknowledging late, as watchtower.md 2.5 says; only a working tower covers\n");
}

/* HH-20j (rev399c 3): a tower lapsed while the member was drained, then acknowledged a new latest blob (or an
 * extend of it) only: it may have dropped the drained-period blobs, so it does not work, and a second working tower
 * is still needed; it works again once every blob is re-stored and acknowledged. Kills s3d-tower-unacked-counts,
 * s3d-tower-one-short, s3d-tower-no-blob-works, s3d-input-acked-above. */
static void hostile_tower_latest_only(void)
{
    gz_xd_chan_t c = chan(0, 0, 1, 1, 0);
    gz_xd_tower_t t[2];
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    memset(t, 0, sizeof t);
    in.towers = t; in.n_towers = 1;
    t[0].counts = 1; t[0].blobs = 12; t[0].acked = 1; t[0].retain_until = TIP + 500 + GZ_XD_TOWER_MARGIN;
    gz_xd_duty_t d = duty(c, in);
    CHECK(d.towers_covering == 0 && d.watch_by == TIP + INTERVAL && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* with a second, working tower: credited, but the re-acked one is not counted */
    in.n_towers = 2;
    t[1].counts = 1; t[1].blobs = 12; t[1].acked = 12; t[1].retain_until = TIP + 400 + GZ_XD_TOWER_MARGIN;
    d = duty(c, in);
    CHECK(d.towers_covering == 1 && d.watch_by == TIP + INTERVAL && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_YES);
    /* every one of the 12 re-stored byte for byte and acknowledged: it works again */
    t[0].acked = 12;
    CHECK(duty(c, in).towers_covering == 2);
    /* one short of all: not working */
    t[0].acked = 11; t[1].acked = 11;
    CHECK(duty(c, in).towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    /* no blob built or acknowledged at all: nothing proves it works (the safe side) */
    t[0].blobs = 0; t[0].acked = 0; t[0].retain_until = 0; in.n_towers = 1;
    CHECK(duty(c, in).towers_covering == 0 && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_NO_TOWER);
    t[0].blobs = 0; t[0].acked = 0; t[0].retain_until = TIP + 500;
    CHECK(duty(c, in).towers_covering == 0 && duty(c, in).watch_by == TIP + INTERVAL);
    /* more acknowledged than built: refused */
    t[0].blobs = 2; t[0].acked = 3;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT && gz_xd_credit(&c, &in, 1) == GZ_XD_CREDIT_ARGUMENT);
    printf("HH-20j: a tower re-acknowledged on the latest blob only, after a lapse, does not work until every blob "
           "is re-stored; the return still needs one working tower of two\n");
}

/* HH-20k (rev399c 4): the revoked state's payment output is left out of the chain view (the host hopes nobody
 * looks, then takes it through its second stage and the delay leaf). Missing is not spent: the duty holds for it,
 * the outputs that are listed are not cut short, and missing says how many to find. Kills s3d-pay-missing-ignored,
 * s3d-pay-listed-any-role, s3d-child-any-index, s3d-missing-uncounted, s3d-missing-child-uncounted,
 * s3d-missing-to-local-uncounted, s3d-input-pay-index, s3d-input-pay-stage, s3d-input-pay-bound. */
static void hostile_missing_payment(void)
{
    gz_xd_chan_t c = chan(BAL_MSAT, BAL_MSAT, 0, 0, 0);
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_REVOKED; in.spend.depth = 1; in.n_pay = 2;
    gz_xd_out_t o[6];
    o[0] = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    o[1] = out(GZ_XD_ROLE_TO_REMOTE, GZ_XD_BY_NONE, 0, 0);
    o[2] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    in.outs = o; in.n_outs = 3;
    /* payment 1 not in the view: owed, missing 1, the copies kept */
    gz_xd_duty_t d = duty(c, in);
    CHECK(d.breach && d.penalty_duty && d.owed == 1 && d.missing == 1 && d.keep_copies && d.watch_by == TIP + INTERVAL);
    /* listed, unspent: owed, not missing (it is there: watched) */
    o[3] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_NONE, 0, 1);
    in.n_outs = 4;
    d = duty(c, in);
    CHECK(d.breach && d.owed == 1 && d.missing == 0);
    /* its penalty buried: resolved */
    o[3] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_OUR_PENALTY, BURY, 1);
    d = duty(c, in);
    CHECK(!d.breach && !d.penalty_duty && d.owed == 0 && d.missing == 0);
    /* listed only as a second stage (not as the payment output): still missing */
    o[3] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_OUR_PENALTY, BURY, 1);
    d = duty(c, in);
    CHECK(d.breach && d.owed == 1 && d.missing == 1);
    /* payment 0 missing instead (payment 1 listed twice): still missing */
    o[2] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_OUR_PENALTY, BURY, 1);
    o[3] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_OUR_PENALTY, BURY, 1);
    d = duty(c, in);
    CHECK(d.breach && d.owed == 1 && d.missing == 1);
    /* both missing, and the to_local too: three to find */
    in.n_outs = 2; o[0] = out(GZ_XD_ROLE_TO_REMOTE, GZ_XD_BY_NONE, 0, 0);
    d = duty(c, in);
    CHECK(d.breach && d.owed == 3 && d.missing == 3);
    /* the host's HTLC transaction spent payment 0, its output not in the view: owed and missing */
    o[0] = out(GZ_XD_ROLE_TO_LOCAL, GZ_XD_BY_OUR_PENALTY, BURY, 0);
    o[2] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_HOST_HTLC, 2, 0);
    o[3] = out(GZ_XD_ROLE_PAYMENT, GZ_XD_BY_OUR_PENALTY, BURY, 1);
    in.n_outs = 4;
    d = duty(c, in);
    CHECK(d.breach && d.owed == 1 && d.missing == 1);
    /* an output the penalty record does not know (pay_index not below n_pay), or n_pay above its bound: refused */
    in.n_pay = 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    in.n_pay = 2; o[3] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_NONE, 0, 2);
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    o[3] = out(GZ_XD_ROLE_SECOND_STAGE, GZ_XD_BY_NONE, 0, 1);
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_OK);
    in.n_pay = GZ_XD_MAX_PAY + 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_ARGUMENT);
    in.n_pay = GZ_XD_MAX_PAY;
    /* 29 payment outputs not listed, and payment 0's second stage (its HTLC transaction seen) not listed */
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_OK && d.missing == GZ_XD_MAX_PAY && d.owed == GZ_XD_MAX_PAY + 1);
    printf("HH-20k: a payment output left out of the view is missing, not spent: the breach holds for it and "
           "the listed outputs keep their own fates\n");
}

/* HH-20l (rev399d 2): a breach seen late (the revoked commitment already deep) must not show a date past the moment
 * the host's delay leaf can be spent (W after its confirmation): watch_by is at most its confirmation height plus
 * watch_interval (W - B - A - M), leaving B + A + M blocks for the penalty. Kills s3d-breach-date-ignored,
 * s3d-breach-date-off-by-one, s3d-breach-date-floor, s3d-breach-date-unexplained. */
static void hostile_late_breach(void)
{
    const uint32_t W = 144u;                              /* signet; INTERVAL = W - 3 - 6 - 14 */
    gz_xd_chan_t c = chan(BAL_MSAT, BAL_MSAT, 0, 0, 0);
    static const uint32_t depths[] = {0, 1, 2, BURY, 23, 100, 121, 122, 123, 500, TIP + 1 + INTERVAL,
                                      TIP + 2 + INTERVAL, UINT32_MAX};
    static const uint8_t kinds[] = {GZ_XD_SPEND_REVOKED, GZ_XD_SPEND_UNEXPLAINED};
    int ok = 1;
    for (size_t k = 0; k < 2; k++)
        for (size_t i = 0; i < sizeof depths / sizeof depths[0]; i++) {
            gz_xd_in_t in = input(TIP, 0, DIST_SAT);
            in.spend.kind = kinds[k]; in.spend.depth = depths[i];
            gz_xd_duty_t d = duty(c, in);
            uint64_t conf = depths[i] ? (uint64_t)TIP + 1 - depths[i] : (uint64_t)TIP + 1;  /* may be "negative" */
            uint64_t want = (uint64_t)TIP + INTERVAL;
            uint64_t end = (uint64_t)TIP + 1 + INTERVAL;
            if (depths[i] > 1) want = end > depths[i] ? end - depths[i] : 1;
            if (d.watch_by != want || !d.penalty_duty || d.watch_by == 0) ok = 0;
            /* the member runs by watch_by: B + A + M blocks are left before the host's delay leaf can be spent */
            if (depths[i] <= TIP && (uint64_t)d.watch_by + (W - INTERVAL) > conf + W) ok = 0;
        }
    CHECK(ok);
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_REVOKED; in.spend.depth = 100;
    CHECK(duty(c, in).watch_by == TIP + 22);              /* rev399d's case: was TIP + 121 */
    in.spend.depth = 122;
    CHECK(duty(c, in).watch_by == TIP);                   /* overdue: the wallet must run now */
    /* a tower's earlier cap still wins */
    in = input(TIP, TIP + 10, DIST_SAT);
    in.spend.kind = GZ_XD_SPEND_REVOKED; in.spend.depth = 100;
    CHECK(duty(c, in).watch_by == TIP + 10);
    printf("HH-20l: a breach found at depth 100 shows watch_by tip + 22, never past its confirmation plus the watch "
           "interval\n");
}

/* ---- hostile: HH-20 (docs/design-2026-12/THREAT-MODEL-2.md 5.2) ---- */

static void hostile(void)
{
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    gz_xd_duty_t d;
    /* HH-20a: the host says the drain is settled while its revocation is outstanding, or while the payment is
     * still on one commitment: never drained, the duty stays */
    duty_on(chan(0, 0, 0, 0, 1), in);
    duty_on(chan(0, 0, 1, 0, 0), in);
    duty_on(chan(0, 0, 0, 1, 0), in);
    /* HH-20b: a one-sided drain: 0 on the host's commitment, 1 sat on the member's own (or the reverse) */
    duty_on(chan(1000, 0, 0, 0, 0), in);
    duty_on(chan(0, 1000, 0, 0, 0), in);
    /* HH-20c: the host pays a drained member while its watch is off or its tower's cover lapsed, then would
     * publish a revoked drained-period state: the secret is not released until the duty is back and covered */
    gz_xd_chan_t c = chan(0, 0, 1, 1, 0);
    CHECK(!gz_xd_may_credit(&c, &in, 0) && gz_xd_credit(&c, &in, 0) == GZ_XD_CREDIT_UNARMED);
    gz_xd_in_t lapsed = input(TIP, TIP, DIST_SAT);
    CHECK(!gz_xd_may_credit(&c, &lapsed, 1));
    gz_xd_chan_t still = chan(0, 0, 0, 0, 0);                         /* asked with no payment on it: fail closed */
    CHECK(!gz_xd_may_credit(&still, &in, 1) && gz_xd_credit(&still, &in, 1) == GZ_XD_CREDIT_NO_DUTY);
    /* Kills s3d-return-no-duty (fix round 1: the reason now tells it from an uncovered date). */
    in.spend.kind = GZ_XD_SPEND_CURRENT; in.spend.depth = BURY;
    CHECK(!gz_xd_may_credit(&c, &in, 1));
    in.spend.kind = GZ_XD_SPEND_NONE; in.spend.depth = 0;
    /* and the penalty data of the drained period was kept: keep_copies stays 1 while drained */
    CHECK(gz_xd_duty(&still, &in, &d) == GZ_XD_OK && d.drained && d.keep_copies);
    /* HH-20d: a restored wallet whose stale records show 0 is never drained */
    c = chan(0, 0, 0, 0, 0);
    c.restored = 1;
    duty_on(c, in);
    printf("HH-20: settled-but-pending, in flight on one side, one-sided, an unarmed or lapsed return and a "
           "restored wallet: none ends or skips the duty\n");
    /* Fix round 1 (reviews a and b of #399): HH-20e to HH-20g */
    hostile_breach_credit();
    hostile_second_stage();
    hostile_lapsed_tower();
    /* Fix round 2 (reviews c and d of #399): HH-20h to HH-20l */
    hostile_host_sweep_unburied();
    hostile_tower_cap();
    hostile_tower_latest_only();
    hostile_missing_payment();
    hostile_late_breach();
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "hostile") == 0) {
        RUN_COUNTED(hostile);
        return check_done();
    }
    RUN_COUNTED(drain_amount);
    RUN_COUNTED(drained_state);
    RUN_COUNTED(duty_rules);
    RUN_COUNTED(t9_drain);
    RUN_COUNTED(t10_failback);
    RUN_COUNTED(t10_return);
    RUN_COUNTED(spends_table);
    RUN_COUNTED(hostile);
    return check_done();
}

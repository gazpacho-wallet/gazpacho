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
 *     watcher stays for the payouts at E, the payout at E (101,689; 100,000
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
#define DIST_SAT 101689ull    /* the distribution transaction's amount for member 1 (plan section 5) */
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

static gz_xd_in_t input(uint32_t tip, uint32_t cap, uint64_t payout)
{
    gz_xd_in_t in;
    memset(&in, 0, sizeof in);
    in.tip = tip; in.interval = INTERVAL; in.tower_cap = cap; in.payout_at_e = payout;
    return in;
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
    uint32_t want = in.tip + INTERVAL;
    if (in.tower_cap && in.tower_cap < want) want = in.tower_cap;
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
    /* a breach found while drained: the duty stays until the penalty is buried. Kills s3d-breach-ignored. */
    gz_xd_in_t in = input(TIP, 0, DIST_SAT);
    in.breach = 1;
    d = duty(chan(0, 0, 0, 0, 0), in);
    CHECK(d.drained && d.penalty_duty && d.watch_by == TIP + INTERVAL && d.not_owed);
    /* the channel output spent by a payout or a current commitment: no duty at all. Kills s3d-spent-ignored. */
    in = input(TIP, 0, DIST_SAT);
    in.output_spent = 1;
    d = duty(chan(BAL_MSAT, BAL_MSAT, 0, 0, 0), in);
    CHECK(!d.drained && !d.penalty_duty && d.watch_by == 0 && !d.payout_watch && !d.keep_copies && !d.not_owed);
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
    /* the tower's retention lapsed while drained (cap at or below the tip): not until it is extended. Kills
     * s3d-return-uncovered. */
    gz_xd_in_t lapsed = input(TIP, TIP, DIST_SAT);
    CHECK(!gz_xd_may_credit(&c, &lapsed, 1));                          /* Kills s3d-return-at-tip. */
    lapsed.tower_cap = TIP - 30;
    CHECK(!gz_xd_may_credit(&c, &lapsed, 1));
    lapsed.tower_cap = TIP + 1;
    CHECK(gz_xd_may_credit(&c, &lapsed, 1));
    /* credited: 500 sat on both, the duty stays */
    c = chan(in_msat, in_msat, 0, 0, 0);
    duty_on(c, in);
    printf("S3-T10: a failed-back payment leaves the balance exactly %llu msat, never drained in flight; a drained "
           "m1 offered %llu msat has the duty back at the add, the secret held until the watch is armed and "
           "covered\n", (unsigned long long)BAL_MSAT, (unsigned long long)in_msat);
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
    CHECK(!gz_xd_may_credit(&c, &in, 0));
    gz_xd_in_t lapsed = input(TIP, TIP, DIST_SAT);
    CHECK(!gz_xd_may_credit(&c, &lapsed, 1));
    gz_xd_chan_t still = chan(0, 0, 0, 0, 0);                         /* asked with no payment on it: fail closed */
    CHECK(!gz_xd_may_credit(&still, &in, 1));    /* s3d-return-no-duty survives as equivalent (watch_by 0) */
    in.output_spent = 1;
    CHECK(!gz_xd_may_credit(&c, &in, 1));
    in.output_spent = 0;
    /* and the penalty data of the drained period was kept: keep_copies stays 1 while drained */
    CHECK(gz_xd_duty(&still, &in, &d) == GZ_XD_OK && d.drained && d.keep_copies);
    /* HH-20d: a restored wallet whose stale records show 0 is never drained */
    c = chan(0, 0, 0, 0, 0);
    c.restored = 1;
    duty_on(c, in);
    printf("HH-20: settled-but-pending, in flight on one side, one-sided, an unarmed or lapsed return and a "
           "restored wallet: none ends or skips the duty\n");
    /* Fix round 1 (reviews a and b of #399), red at 0d197d2e:
     * rev399b M1: a channel closed by a revoked host commitment: never credit */
    in = input(TIP, TIP + 60, DIST_SAT);
    in.breach = 1;
    c = chan(0, 0, 1, 1, 0);
    CHECK(!gz_xd_may_credit(&c, &in, 1));
    /* rev399a M-1: the output spent while a breach is open (the cheater's second stage, or any spend): the duty
     * stays */
    in.output_spent = 1;
    CHECK(gz_xd_duty(&c, &in, &d) == GZ_XD_OK && d.penalty_duty && d.keep_copies);
    /* rev399b M2: the only tower lapsed: gz_twm_watch_by over no counting tower gives 0, the documented encoding;
     * the return must still be refused until the tower covers again */
    in = input(TIP, 0, DIST_SAT);
    CHECK(!gz_xd_may_credit(&c, &in, 1));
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
    RUN_COUNTED(hostile);
    return check_done();
}

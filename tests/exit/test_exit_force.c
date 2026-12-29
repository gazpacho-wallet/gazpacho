/* The host's forcing scheduler, design 2 (core/exit/exit_force.c; spec/exit.md
 * 4.4, H6, H20; DESIGN-2-BUILD.md 4.1 piece H2). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * Outcomes: the dates of exit.md 4.4's table to the block; a host that starts
 * at host_spare_by has the leaf transaction S_spare deep and its spare sweep
 * confirmed exactly by the last safe block, so the spare payout (valid from
 * E) finds the spare already the host's; a start at host_force_by (the rule
 * switched off) leaves the spare payable to the member at E; the schedule
 * gives the notice, the forcing and end_loss at exactly their blocks and
 * never for a member that moved; a member is never forced without the
 * notice saved FORCE_NOTICE_LEAD blocks before (owner row 240), unless it
 * asked to leave, never told and forced in one block, and never forced from
 * host_force_by + 1 on (at E the member's payouts are valid), however late
 * the scheduler first runs: then end_loss only; the records round-trip
 * and refuse damage.
 * Every chain outcome of the same rule is RD2-4 on regtest
 * (tests/regtest/force_regtest.py). */
#include "../check.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_force.h"
#include <stdlib.h>
#include <string.h>

static gz_xf_plan_t PLAN, BACK, KEPT;
static uint8_t BUF[GZ_TREE_MAX_MEMBERS * GZ_XF_MEMBER_LEN + 256];
static const uint8_t SCOPE[32] = {0x5c, 1, 2, 3};

/* exit.md 4.4's table: whole path missing (n_tree = d + 2), S_spare 144, signet constants. */
static void test_dates_table(void)
{
    gz_xf_consts_t k;
    const uint32_t E = 10000;
    const uint32_t spare[3] = {178, 184, 190}, force[3] = {34, 40, 46}, stop[3] = {40, 46, 52};
    gz_xf_consts_signet(&k, 144);
    CHECK(k.B == 3 && k.A == 6 && k.M_host == 8 && k.S_spare == 144 && k.pay_stop == 6 && k.notice_lead == 144);
    for (uint8_t d = 1; d <= 3; d++) {
        uint32_t na = 0, sb = 0, fb = 0, sc = 0;
        CHECK(gz_xf_dates(E, (uint8_t)(d + 2), &k, &na, &sb, &fb, &sc) == GZ_XF_OK);
        CHECK(sb == E - spare[d - 1]);
        CHECK(fb == E - force[d - 1]);
        CHECK(sc == E - stop[d - 1]);
        CHECK(na == sb - 144);
        /* placement (4.4): E - E_wd >= (B - 1) + S_spare + (D + 3)A + M_host is exactly spare_by's distance */
        CHECK(E - sb == (k.B - 1) + k.S_spare + (uint32_t)(d + 3) * k.A + k.M_host);
    }
    /* a member whose path is already published but for the leaf transaction (n_tree 1) may start later */
    uint32_t na, sb, fb, sc;
    CHECK(gz_xf_dates(E, 1, &k, &na, &sb, &fb, &sc) == GZ_XF_OK && sb == E - (2 + 144 + 2 * 6 + 8) && fb == E - (2 + 12 + 8));
    /* no date may wrap below zero */
    CHECK(gz_xf_dates(150, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_TOO_EARLY);
    CHECK(gz_xf_dates(178, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_TOO_EARLY);   /* spare_by 0, notice below it */
    CHECK(gz_xf_dates(178 + 143, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_TOO_EARLY);
    CHECK(gz_xf_dates(178 + 144, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_OK && sb == 144 && na == 0);
    k.notice_lead = 0;                                          /* a notice must come at least a block before forcing */
    CHECK(gz_xf_dates(E, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_ARGUMENT);
    k.notice_lead = 144;
    k.B = 0;
    CHECK(gz_xf_dates(E, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_ARGUMENT);
}

/* Who ends with the spare. The host's steps each confirm within A (exit.md 4.3); the leaf transaction is the
 * last tree step, its spare output's CSV leaf opens S_spare blocks after it confirms, and the sweep needs one
 * allowance more. The spare payout (lock time E) can be mined from block E + 1. Starting at spare_by the
 * sweep is confirmed by block E - (B - 1) - M_host - A... with the leaf at spare_by + n_tree*A: the host has
 * it. Starting at force_by (the rule switched off, mutant 20) the CSV leaf opens after E: the member's spare
 * payout is valid first, so the member collects the spare (100,000 sat in T1-4) at E. */
static void test_spare_goes_to_whom(void)
{
    gz_xf_consts_t k;
    const uint32_t E = 5000;
    gz_xf_consts_signet(&k, 144);
    for (uint8_t d = 1; d <= 3; d++) {
        uint8_t n = (uint8_t)(d + 2);
        uint32_t na, sb, fb, sc;
        CHECK(gz_xf_dates(E, n, &k, &na, &sb, &fb, &sc) == GZ_XF_OK);
        uint32_t leaf_by = sb + (uint32_t)n * k.A;                 /* the leaf transaction confirmed */
        uint32_t sweep_valid = leaf_by + k.S_spare;                /* the CSV leaf opens */
        uint32_t sweep_by = sweep_valid + k.A;                     /* the sweep confirmed */
        uint32_t commit_by = leaf_by + k.A;                        /* the host's commitment, after the leaf */
        CHECK(sweep_by + (k.B - 1) + k.M_host == E);               /* exactly the margin before E + 1, none to spare */
        CHECK(sweep_by < E + 1);                                   /* the host's, before the payout can be mined */
        CHECK(commit_by + (k.B - 1) <= E - (k.B - 1));             /* buried by tip E: host_last_safe */
        /* switched off: the start at force_by */
        uint32_t late_leaf = fb + (uint32_t)n * k.A;
        CHECK(late_leaf + k.S_spare > E + 1);                      /* the member's spare payout is valid first */
        CHECK(late_leaf + k.A + (k.B - 1) <= E);                   /* its balance (the commitment) still in time */
    }
}

static void plan_one(uint32_t E, uint32_t wd, uint8_t d)
{
    gz_xf_consts_t k;
    gz_xf_consts_signet(&k, 144);
    uint8_t depth[3] = {d, d, d};
    CHECK(gz_xf_plan(SCOPE, E, wd, &k, 3, depth, NULL, NULL, &PLAN) == GZ_XF_OK);
}

/* First tip, scanning up from `from`, at which member i gets act `kind`, with st and PLAN as given (nothing marked
 * done); 0 if none to `to`. */
static uint32_t first_act(const gz_xf_state_t *st, uint32_t i, uint8_t kind, uint32_t from, uint32_t to)
{
    gz_xf_act_t a[3 * 3];
    for (uint32_t tip = from; tip <= to; tip++) {
        size_t n = gz_xf_due(&PLAN, st, tip, a, 3 * PLAN.n);
        for (size_t j = 0; j < n; j++)
            if (a[j].member == i && a[j].kind == kind) return tip;
    }
    return 0;
}

/* The host, block by block from `from` to `to`, doing what is due for member i and marking it done as the node
 * would: the notice saved in the plan, forcing and end_loss in st. */
typedef struct {
    uint32_t notice, force, loss;
    int same_block, twice;
} run_t;

static run_t host_run(gz_xf_state_t *st, uint32_t i, uint32_t from, uint32_t to)
{
    run_t r;
    gz_xf_act_t a[3 * 3];
    memset(&r, 0, sizeof r);
    for (uint32_t tip = from; tip <= to; tip++) {
        size_t n = gz_xf_due(&PLAN, st, tip, a, 3 * PLAN.n);
        int told = 0;
        for (size_t j = 0; j < n; j++) {
            if (a[j].member != i) continue;
            if (a[j].kind == GZ_XF_ACT_NOTICE) {
                if (r.notice) r.twice = 1;
                r.notice = tip; told = 1;
                CHECK(gz_xf_noticed(&PLAN, i, tip) == GZ_XF_OK);
            } else if (a[j].kind == GZ_XF_ACT_FORCE) {
                if (r.force) r.twice = 1;
                if (told) r.same_block = 1;
                r.force = tip;
                st[i].forcing = 1;
            } else if (a[j].kind == GZ_XF_ACT_END_LOSS) {
                if (r.loss) r.twice = 1;
                r.loss = tip;
                st[i].loss_recorded = 1;
            }
        }
    }
    return r;
}

static void fresh(gz_xf_state_t st[3])
{
    memset(st, 0, 3 * sizeof st[0]);
    st[1].status = GZ_XF_MOVED; st[2].status = GZ_XF_CLOSED;
    st[0].capacity = 100000; st[0].balance = 30000; st[0].spare = 100000;
}

static void test_schedule(void)
{
    const uint32_t E = 3000;
    gz_xf_state_t st[3];
    run_t r;
    for (uint8_t d = 1; d <= 3; d++) {
        plan_one(E, E - 300, d);
        const gz_xf_member_t *m = &PLAN.m[0];
        const uint32_t sb = m->spare_by, fb = m->force_by;
        CHECK(sb == E - (uint32_t)(172 + 6 * d) && m->notice_at == sb - 144 && fb == sb + 144);
        /* never forced while no notice is saved, at any block */
        fresh(st);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E + 10) == 0);
        /* on time: the notice exactly at notice_at, the forcing exactly FORCE_NOTICE_LEAD later, at spare_by */
        r = host_run(st, 0, E - 400, E);
        CHECK(r.notice == sb - 144 && r.force == sb && r.force - r.notice == 144);
        CHECK(r.same_block == 0 && r.twice == 0);
        /* a member that moved or closed is never told, forced or counted */
        for (uint8_t kind = GZ_XF_ACT_NOTICE; kind <= GZ_XF_ACT_END_LOSS; kind++) {
            CHECK(first_act(st, 1, kind, E - 400, E + 10) == 0);
            CHECK(first_act(st, 2, kind, E - 400, E + 10) == 0);
        }
        /* told already: no second notice, and the first notice's height stands */
        CHECK(first_act(st, 0, GZ_XF_ACT_NOTICE, E - 400, E) == 0);
        CHECK(gz_xf_noticed(&PLAN, 0, sb) == GZ_XF_ARGUMENT && PLAN.m[0].notified_at == sb - 144);
        CHECK(gz_xf_noticed(&PLAN, 3, sb) == GZ_XF_ARGUMENT);
        /* forcing: no second start */
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E) == 0);
        /* forced out in time: no end_loss; still in at force_by: end_loss exactly at force_by */
        st[0].loss_recorded = 0; st[0].forced_out = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_END_LOSS, E - 400, E + 10) == 0);
        st[0].forced_out = 0;
        CHECK(first_act(st, 0, GZ_XF_ACT_END_LOSS, E - 400, E + 10) == fb);
        st[0].loss_recorded = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_END_LOSS, E - 400, E + 10) == 0);

        /* the notice saved late, 50 blocks before spare_by: forcing waits the full lead, past spare_by */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_noticed(&PLAN, 0, sb - 50) == GZ_XF_OK);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, sb + 93) == 0);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E) == sb + 94);

        /* the last start H6 allows: told at force_by - 144, forced at force_by itself */
        plan_one(E, E - 300, d);
        fresh(st);
        r = host_run(st, 0, sb, E + 5);                         /* first run at spare_by (the host was off) */
        CHECK(r.notice == sb && r.force == sb + 144 && r.force == fb && r.same_block == 0 && r.twice == 0);
        /* told one block too late for the full lead before force_by: never forced; end_loss at force_by */
        plan_one(E, E - 300, d);
        fresh(st);
        r = host_run(st, 0, sb + 1, E + 5);
        CHECK(r.notice == sb + 1 && r.force == 0 && r.loss == fb);
        plan_one(E, E - 300, d);
        fresh(st);
        r = host_run(st, 0, sb + 10, E + 5);
        CHECK(r.notice == sb + 10 && r.force == 0 && r.loss == fb);
        /* first run at force_by, force_by + 1, E - 1, E or E + 1: told and end_loss, never forced */
        const uint32_t first[5] = {fb, fb + 1, E - 1, E, E + 1};
        for (int f = 0; f < 5; f++) {
            plan_one(E, E - 300, d);
            fresh(st);
            r = host_run(st, 0, first[f], E + 20);
            CHECK(r.notice == first[f] && r.loss == first[f] && r.force == 0 && r.twice == 0);
        }

        /* told long ago, the lead long past, nothing started: forcing at force_by, never at force_by + 1, E - 1,
         * E or E + 1 (the commitment could no longer be buried before the member's channel payout is valid);
         * from force_by + 1 only end_loss. Likewise a member that asked to leave, or whose channel failed. */
        for (int who = 0; who < 3; who++) {
            const uint32_t probe[5] = {fb + 1, E - 1, E, E + 1, E + 100};
            gz_xf_act_t a[9];
            plan_one(E, E - 300, d);
            fresh(st);
            st[0].chan_failed = who == 2;
            if (who == 1) CHECK(gz_xf_request(&PLAN, 0, &st[0], E - 400) == GZ_XF_REQ_SAVE);
            CHECK(gz_xf_noticed(&PLAN, 0, E - 400) == GZ_XF_OK);
            size_t n = gz_xf_due(&PLAN, st, fb, a, 9);
            CHECK(n == 2 && a[0].kind == GZ_XF_ACT_FORCE && a[1].kind == GZ_XF_ACT_END_LOSS);
            for (int t = 0; t < 5; t++) {
                n = gz_xf_due(&PLAN, st, probe[t], a, 9);
                CHECK(n == 1 && a[0].kind == GZ_XF_ACT_END_LOSS && a[0].member == 0);
            }
            st[0].loss_recorded = 1;
            for (int t = 0; t < 5; t++) CHECK(gz_xf_due(&PLAN, st, probe[t], a, 9) == 0);
        }

        /* the member asked to leave (CH-21): forced at once, before E_wd and spare_by, with no notice */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], E - 400) == GZ_XF_REQ_SAVE);
        r = host_run(st, 0, E - 400, E);
        CHECK(r.force == E - 400 && r.notice == 0);
        st[0].forcing = 0;                                      /* never told, at any block, while asking to leave */
        CHECK(first_act(st, 0, GZ_XF_ACT_NOTICE, E - 400, E + 10) == 0);
        /* asking only after force_by: not saved, never forced (its own exit and payouts are open to it); the host
         * treats it as a member that never asked, as a host first running at fb + 1: the notice (a hint) and
         * end_loss there (Slice 3: a late request is not saved, D-s3build-3) */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], fb + 1) == GZ_XF_REQ_LATE && !PLAN.m[0].requested);
        r = host_run(st, 0, fb + 1, E + 5);
        CHECK(r.force == 0 && r.notice == fb + 1 && r.loss == fb + 1);
        /* told, then it asks to leave the next block: forced then */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_noticed(&PLAN, 0, E - 400) == GZ_XF_OK);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], E - 399) == GZ_XF_REQ_SAVE);
        r = host_run(st, 0, E - 399, E);
        CHECK(r.force == E - 399);
        /* a restart in the notice's own block: forcing waits a block, and the lead */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_noticed(&PLAN, 0, sb - 144) == GZ_XF_OK);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, sb - 144, sb - 1) == 0);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, sb - 144, E) == sb);
        /* a plan made in memory with a lead of 0 (gz_xf_dates and the decoder refuse it): still never told and
         * forced in one block */
        plan_one(E, E - 300, d);
        fresh(st);
        PLAN.k.notice_lead = 0;
        CHECK(gz_xf_noticed(&PLAN, 0, sb) == GZ_XF_OK);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, sb, sb) == 0);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, sb, E) == sb + 1);
        /* its channel failed: told and forced at once, in the same block, before E_wd and spare_by (the lead is
         * for end-of-life forcing only: a failed channel is enforced within H18's delta, test_htlc_failed) */
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].chan_failed = 1;
        r = host_run(st, 0, E - 400, E);
        CHECK(r.notice == E - 400 && r.force == E - 400 && r.same_block == 1 && r.force < sb);
        /* failed 100 blocks before force_by: forced then; failed at force_by: forced then; after it: never */
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].chan_failed = 1;
        r = host_run(st, 0, fb - 100, E + 5);
        CHECK(r.notice == fb - 100 && r.force == fb - 100 && r.loss == fb);
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].chan_failed = 1;
        r = host_run(st, 0, fb, E + 5);
        CHECK(r.notice == fb && r.force == fb && r.loss == fb);
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].chan_failed = 1;
        r = host_run(st, 0, fb + 1, E + 5);
        CHECK(r.notice == fb + 1 && r.force == 0 && r.loss == fb + 1);
        /* told for end of life first, then the channel fails before the lead is over: forced at the failure */
        plan_one(E, E - 300, d);
        fresh(st);
        r = host_run(st, 0, sb - 144, sb - 100);
        CHECK(r.notice == sb - 144 && r.force == 0);
        st[0].chan_failed = 1;
        r = host_run(st, 0, sb - 99, E);
        CHECK(r.force == sb - 99 && r.notice == 0);
    }
    /* H6: never before E_wd, even with the notice's lead long past, unless the member asked to leave */
    plan_one(E, E - 100, 2);                                   /* a wind-down that ends after spare_by */
    fresh(st);
    CHECK(PLAN.m[0].spare_by < E - 100);
    r = host_run(st, 0, E - 400, E);
    CHECK(r.notice == PLAN.m[0].notice_at && r.force == E - 100);
    plan_one(E, E - 100, 2);
    fresh(st);
    CHECK(gz_xf_request(&PLAN, 0, &st[0], E - 400) == GZ_XF_REQ_SAVE);
    CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E) == E - 400);
    /* or its channel failed: then before E_wd too, at once */
    plan_one(E, E - 100, 2);
    fresh(st);
    st[0].chan_failed = 1;
    r = host_run(st, 0, E - 400, E);
    CHECK(r.notice == E - 400 && r.force == E - 400 && r.force < E - 100);
    /* everyone in, nobody told, at E: a notice and end_loss each, no forcing in that block or any later one */
    plan_one(E, 0, 1);
    memset(st, 0, sizeof st);
    gz_xf_act_t a[12];
    size_t n = gz_xf_due(&PLAN, st, E, a, 12);
    CHECK(n == 6);
    for (size_t j = 0; j < n; j++) CHECK(a[j].kind != GZ_XF_ACT_FORCE);
    CHECK(a[0].kind == GZ_XF_ACT_NOTICE && a[1].kind == GZ_XF_ACT_END_LOSS && a[0].member == 0);
    CHECK(a[2].member == 1 && a[5].member == 2);
    /* a list too short for every member's three acts is refused, never cut short */
    CHECK(gz_xf_due(&PLAN, st, E, a, 8) == 0);
    CHECK(gz_xf_due(&PLAN, st, E, a, 9) == 6);
    for (uint32_t i = 0; i < 3; i++) CHECK(gz_xf_noticed(&PLAN, i, E) == GZ_XF_OK);
    for (uint32_t i = 0; i < 3; i++) st[i].loss_recorded = 1;
    CHECK(gz_xf_due(&PLAN, st, E + 1, a, 12) == 0 && gz_xf_due(&PLAN, st, E + 200, a, 12) == 0);
    CHECK(gz_xf_due(NULL, st, E, a, 12) == 0 && gz_xf_due(&PLAN, NULL, E, a, 12) == 0);
}

/* An HTLC the host offered member m (forwarded from upstream) is in flight when m's channel fails at the
 * payment's expiry X: m neither fulfilled nor failed it. The host's upstream payment expires at U = X + its
 * delta toward m, H18's (n + 1)A + (B - 1) + M_host with n = d + 3. The host must have its HTLC-timeout buried,
 * with M_host to spare, by U: its forcing starts at the failure (path n_tree = d + 2 steps, its commitment, then
 * the HTLC-timeout, each confirmed within A, and B - 1 blocks more to bury it). Rule switched off (the end-of-life
 * lead also applied to a failed channel): forcing starts 144 blocks later and the timeout misses U by 144
 * blocks: the upstream payment times out back to its sender (possibly m's accomplice) while m still holds the
 * preimage and can claim the HTLC with HTLC-success: the host pays downstream with nothing upstream.
 * RD2-4's "failed" run does it on regtest. */
static void test_htlc_failed(void)
{
    const uint32_t E = 3000, X = 1500;
    const uint32_t delta[3] = {40, 46, 52};
    gz_xf_state_t st[3];
    gz_xf_consts_t k;
    gz_xf_consts_signet(&k, 144);
    for (uint8_t d = 1; d <= 3; d++) {
        uint32_t n = (uint32_t)d + 3u;
        uint32_t h18 = (n + 1u) * k.A + (k.B - 1u) + k.M_host;
        CHECK(h18 == delta[d - 1]);
        const uint32_t U = X + h18;
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(PLAN.m[0].notice_at > U && PLAN.m[0].force_by > U);   /* mid-life: no end-of-life notice yet */
        run_t r = host_run(st, 0, X - 20, X - 1);
        CHECK(r.notice == 0 && r.force == 0);
        st[0].chan_failed = 1;                                  /* the failure, at the expiry */
        r = host_run(st, 0, X, U);
        CHECK(r.notice == X && r.force == X);
        uint32_t timeout_by = r.force + ((uint32_t)PLAN.m[0].n_tree + 2u) * k.A;   /* path, commitment, timeout */
        CHECK(PLAN.m[0].n_tree == d + 2u);
        CHECK(timeout_by + (k.B - 1u) + k.M_host <= U);          /* buried, M_host to spare, by the upstream expiry */
        CHECK(timeout_by + (k.B - 1u) + k.M_host == U);          /* H18's delta is exactly this, no more */
        /* switched off: the lead before forcing a failed channel */
        uint32_t late_by = r.notice + k.notice_lead + ((uint32_t)PLAN.m[0].n_tree + 2u) * k.A;
        CHECK(late_by + (k.B - 1u) + k.M_host == U + 144u);
        CHECK(late_by > U);                                      /* the timeout is not even mined by U */
    }
}

/* The notice's message (messages.md 15.1, force_notice, kind 257): odd, host to member, a hint. */
static void test_notice_msg(void)
{
    uint8_t b[GZ_XF_NOTICE_MSG_LEN + 16];
    uint32_t from = 0, by = 0;
    uint8_t why = 9;
    CHECK(GZ_XF_NOTICE_KIND == 257u && (GZ_XF_NOTICE_KIND & 1u) && GZ_XF_NOTICE_KIND >= 256u && GZ_XF_NOTICE_KIND <= 319u);
    size_t n = gz_xf_notice_msg_encode(2810, 2954, GZ_XF_WHY_END_OF_LIFE, b, sizeof b);
    CHECK(n == GZ_XF_NOTICE_MSG_LEN);
    CHECK(gz_xf_notice_msg_decode(b, n, &from, &by, &why) == 1 && from == 2810 && by == 2954 && why == GZ_XF_WHY_END_OF_LIFE);
    static const uint8_t want[] = {2, 4, 0, 0, 0x0a, 0xfa, 4, 4, 0, 0, 0x0b, 0x8a, 6, 1, 0};
    CHECK(n == sizeof want && memcmp(b, want, n) == 0);
    n = gz_xf_notice_msg_encode(1500, 2954, GZ_XF_WHY_CHANNEL_FAILED, b, sizeof b);
    CHECK(gz_xf_notice_msg_decode(b, n, &from, &by, &why) == 1 && from == 1500 && why == GZ_XF_WHY_CHANNEL_FAILED);
    CHECK(gz_xf_notice_msg_encode(1500, 2954, 2, b, sizeof b) == 0);          /* no such reason */
    CHECK(gz_xf_notice_msg_encode(2955, 2954, 0, b, sizeof b) == 0);          /* forcing from after force_by */
    CHECK(gz_xf_notice_msg_encode(1500, 2954, 0, b, n - 1) == 0);
    for (size_t at = 0; at < n; at++) CHECK(gz_xf_notice_msg_decode(b, at, &from, &by, &why) == 0);
    b[n - 1] = 2;                                                              /* reason 2 */
    CHECK(gz_xf_notice_msg_decode(b, n, &from, &by, &why) == 0);
    b[n - 1] = 1;
    gz_put_u32(b + 2, 2955);                                                   /* from after by */
    CHECK(gz_xf_notice_msg_decode(b, n, &from, &by, &why) == 0);
    gz_put_u32(b + 2, 1500);
    CHECK(gz_xf_notice_msg_decode(b, n, &from, &by, &why) == 1);
    size_t at = n;
    uint8_t v = 0;
    CHECK(gz_rec_put(b, sizeof b, &at, 9, &v, 1) == GZ_OK && gz_xf_notice_msg_decode(b, at, &from, &by, &why) == 1);  /* odd: ignored */
    at = n;
    CHECK(gz_rec_put(b, sizeof b, &at, 8, &v, 1) == GZ_OK && gz_xf_notice_msg_decode(b, at, &from, &by, &why) == 0);  /* even: refused */
}

static void test_credit(void)
{
    const uint32_t E = 3000;
    gz_xf_state_t st[3];
    plan_one(E, 0, 2);
    memset(st, 0, sizeof st);
    uint32_t sc = PLAN.m[0].stop_credit;
    CHECK(sc == E - 46);
    CHECK(gz_xf_may_credit(&PLAN, st, 0, sc - 1) == 1);
    CHECK(gz_xf_may_credit(&PLAN, st, 0, sc) == 0);
    st[0].forcing = 1;
    CHECK(gz_xf_may_credit(&PLAN, st, 0, sc - 100) == 0);
    st[0].forcing = 0; st[0].status = GZ_XF_MOVED;
    CHECK(gz_xf_may_credit(&PLAN, st, 0, sc - 100) == 0);
    CHECK(gz_xf_may_credit(&PLAN, st, 3, 0) == 0);
}

static void test_plan_record(void)
{
    gz_xf_consts_t k;
    gz_xf_consts_signet(&k, 144);
    uint8_t depth[16], steps[16];
    for (int i = 0; i < 16; i++) { depth[i] = (uint8_t)(1 + i % 3); steps[i] = (uint8_t)(i % (depth[i] + 3)); }
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, NULL, &PLAN) == GZ_XF_OK);
    size_t n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n > 16 * GZ_XF_MEMBER_LEN);
    memset(&BACK, 0, sizeof BACK);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1);
    CHECK(BACK.n == 16 && BACK.end_height == 4000 && BACK.wind_down == 3700 && memcmp(BACK.scope, SCOPE, 32) == 0);
    for (int i = 0; i < 16; i++) {
        CHECK(BACK.m[i].member == (uint32_t)i && BACK.m[i].depth == depth[i] && BACK.m[i].n_tree == steps[i]);
        CHECK(BACK.m[i].spare_by == PLAN.m[i].spare_by && BACK.m[i].force_by == PLAN.m[i].force_by &&
              BACK.m[i].stop_credit == PLAN.m[i].stop_credit && BACK.m[i].notice_at == PLAN.m[i].notice_at);
    }
    CHECK(memcmp(&BACK.k, &k, sizeof k) == 0);
    CHECK(gz_xf_plan_encode(&PLAN, BUF, n - 1) == 0);
    /* damage: every date one block off, in each member and field; n_tree past d + 2; order; constants */
    size_t members_at = n - 16 * GZ_XF_MEMBER_LEN;
    for (int i = 0; i < 16; i++)
        for (int f = 0; f < 4; f++) {
            uint8_t *q = BUF + members_at + (size_t)i * GZ_XF_MEMBER_LEN + 6 + 4 * (size_t)f;
            q[3] ^= 1;
            CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
            q[3] ^= 1;
        }
    BUF[members_at + 5] = (uint8_t)(depth[0] + 3);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    BUF[members_at + 5] = steps[0];
    BUF[members_at + GZ_XF_MEMBER_LEN + 3] = 0;                /* member 1 named 0: repeated */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    BUF[members_at + GZ_XF_MEMBER_LEN + 3] = 1;
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1);
    for (size_t at = 0; at < n; at++) {                        /* each field's absence or shortening is corrupt */
        CHECK(gz_xf_plan_decode(BUF, at, &BACK) == 0);
    }
    /* another S_spare in the constants: the dates no longer follow */
    PLAN.k.S_spare = 143;
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 0);
    /* more steps than the path has (n_tree = d + 3), its dates consistent with it: still corrupt */
    PLAN.k.S_spare = 144;
    PLAN.m[0].n_tree = (uint8_t)(PLAN.m[0].depth + 3);
    CHECK(gz_xf_dates(PLAN.end_height, PLAN.m[0].n_tree, &PLAN.k, &PLAN.m[0].notice_at, &PLAN.m[0].spare_by,
                      &PLAN.m[0].force_by, &PLAN.m[0].stop_credit) == GZ_XF_OK);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 0);
    PLAN.m[0].n_tree = steps[0];
    CHECK(gz_xf_dates(PLAN.end_height, PLAN.m[0].n_tree, &PLAN.k, &PLAN.m[0].notice_at, &PLAN.m[0].spare_by,
                      &PLAN.m[0].force_by, &PLAN.m[0].stop_credit) == GZ_XF_OK);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 1);
    /* the notices (field 10): saved and read back, the order and the members checked */
    CHECK(gz_xf_noticed(&PLAN, 7, 3500) == GZ_XF_OK && gz_xf_noticed(&PLAN, 3, 3600) == GZ_XF_OK);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 1);
    for (int i = 0; i < 16; i++)
        CHECK(BACK.m[i].notified == (i == 3 || i == 7) && BACK.m[i].notified_at == (i == 3 ? 3600u : i == 7 ? 3500u : 0u));
    CHECK(BUF[n - 18] == 10 && BUF[n - 17] == 16);              /* field 10, two notices */
    uint8_t *e = BUF + n - 16;                                   /* member 3, then member 7 */
    CHECK(gz_get_u32(e) == 3 && gz_get_u32(e + 4) == 3600 && gz_get_u32(e + 8) == 7 && gz_get_u32(e + 12) == 3500);
    gz_put_u32(e, 7); gz_put_u32(e + 8, 3);                      /* out of order */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e, 7);  gz_put_u32(e + 8, 7);                     /* repeated */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e, 3);  gz_put_u32(e + 8, 16);                    /* no member of the plan */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e + 8, 7);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1);
    gz_put_u32(BUF + members_at + 15 * GZ_XF_MEMBER_LEN, 20);   /* the last member named 20, still in order */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.m[15].member == 20);
    gz_put_u32(e + 8, 16);                                       /* a notice for 16, between 14 and 20: no member */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e + 8, 20);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.m[15].notified && !BACK.m[7].notified);
    gz_put_u32(e + 8, 7);
    gz_put_u32(BUF + members_at + 15 * GZ_XF_MEMBER_LEN, 15);
    BUF[n - 17] = 15;                                            /* not a whole number of notices */
    CHECK(gz_xf_plan_decode(BUF, n - 1, &BACK) == 0);
    BUF[n - 17] = 0;                                             /* present but empty */
    CHECK(gz_xf_plan_decode(BUF, n - 16, &BACK) == 0);
    PLAN.m[3].notified = PLAN.m[7].notified = 0;
    PLAN.m[3].notified_at = PLAN.m[7].notified_at = 0;
    /* an unknown field */
    PLAN.k.S_spare = 144;
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    size_t at = n;
    uint8_t v = 0;
    CHECK(gz_rec_put(BUF, sizeof BUF, &at, 14, &v, 1) == GZ_OK && gz_xf_plan_decode(BUF, at, &BACK) == 0);
    /* arguments */
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 0, depth, NULL, NULL, &PLAN) == GZ_XF_ARGUMENT);
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, GZ_TREE_MAX_MEMBERS + 1, depth, NULL, NULL, &PLAN) == GZ_XF_ARGUMENT);
    depth[0] = 0;
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 1, depth, NULL, NULL, &PLAN) == GZ_XF_ARGUMENT);
    depth[0] = 2; steps[0] = 5;
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 1, depth, steps, NULL, &PLAN) == GZ_XF_STEPS);
    steps[0] = 4;
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 1, depth, steps, NULL, &PLAN) == GZ_XF_OK);
}

static void test_end_loss_record(void)
{
    uint8_t b[GZ_XF_END_LOSS_LEN + 8], scope[32];
    uint32_t m = 0, h = 0;
    uint64_t cap = 0, bal = 0, spare = 0;
    /* RD2-4's numbers: capacity 100,000, balance 30,000: the host stands to lose 70,000 and the spare */
    size_t n = gz_xf_end_loss_encode(SCOPE, 7, 100000, 30000, 100253, 2954, b, sizeof b);
    CHECK(n == GZ_XF_END_LOSS_LEN);
    CHECK(gz_xf_end_loss_decode(b, n, scope, &m, &cap, &bal, &spare, &h) == 1);
    CHECK(memcmp(scope, SCOPE, 32) == 0 && m == 7 && cap == 100000 && bal == 30000 && spare == 100253 && h == 2954);
    CHECK(cap - bal + spare == 170253);
    CHECK(gz_xf_end_loss_decode(b, n - 1, scope, &m, &cap, &bal, &spare, &h) == 0);
    CHECK(gz_xf_end_loss_encode(SCOPE, 7, 1, 1, 1, 1, b, n - 1) == 0);
    /* a balance above the capacity cannot be: refused on both sides; the whole capacity is a balance */
    CHECK(gz_xf_end_loss_encode(SCOPE, 7, 100000, 100001, 1, 1, b, sizeof b) == 0);
    n = gz_xf_end_loss_encode(SCOPE, 7, 100000, 100000, 1, 1, b, sizeof b);
    CHECK(n == GZ_XF_END_LOSS_LEN && gz_xf_end_loss_decode(b, n, scope, &m, &cap, &bal, &spare, &h) == 1 && bal == cap);
    gz_put_u64(b + 34 + 6 + 10 + 2, 100001);                    /* field 6's value: the balance */
    CHECK(gz_xf_end_loss_decode(b, n, scope, &m, &cap, &bal, &spare, &h) == 0);
    gz_put_u64(b + 34 + 6 + 10 + 2, 30000);
    CHECK(gz_xf_end_loss_decode(b, n, scope, &m, &cap, &bal, &spare, &h) == 1 && bal == 30000);
    b[n - 6] = 9;                                              /* field 10 renamed 9: odd, unknown */
    CHECK(gz_xf_end_loss_decode(b, n, scope, &m, &cap, &bal, &spare, &h) == 0);
}

/* Slice 3, piece S3-2 (exit.md CH-21, H-4, 4.3, 4.4; docs/SLICE-3-PLAN.md S3-R1, S3-T6, S3-T8): the host's
 * answer to a close request. Outcomes, to the block: the request is saved with its T_recv and forcing starts
 * at T_recv, never before it, never before the save (a request held only in memory and lost by a restart
 * starts nothing, K-H1; a saved one resumes after a restart, K-H2); no notice; start_by and the due tip of
 * exit.md 4.4, and the whole path with the commitment, each step within A, buried M_host before the due tip;
 * a resend never moves T_recv; after host_force_by nothing is saved and nothing starts; a member already
 * being forced is unchanged; a member with nothing at stake is deferred to H6's normal forcing at spare_by. */
static void test_request(void)
{
    const uint32_t E = 3000, T = 1000;
    gz_xf_state_t st[3];
    gz_xf_act_t a[9];
    uint32_t sb_, due;
    for (uint8_t d = 1; d <= 3; d++) {
        plan_one(E, E - 300, d);
        fresh(st);
        const uint32_t fb = PLAN.m[0].force_by, sb = PLAN.m[0].spare_by, nh = (uint32_t)d + 3u;
        CHECK(PLAN.m[0].n_tree == d + 2u && PLAN.m[0].notice_at > T + 200);
        /* not asked: nothing for member 0 anywhere near T */
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, T - 10, T + 200) == 0);
        CHECK(gz_xf_answer_dates(&PLAN, 0, &sb_, &due) == GZ_XF_ARGUMENT);       /* no request saved */
        /* K-H1: the plan as saved before the request (the host stopped before its save) */
        size_t n0 = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
        CHECK(n0 && gz_xf_plan_decode(BUF, n0, &BACK) == 1 && !BACK.m[0].requested);
        /* received at T: saved, forcing exactly at T, never in an earlier block, and never a notice */
        CHECK(gz_xf_request(&PLAN, 0, &st[0], T) == GZ_XF_REQ_SAVE);
        CHECK(PLAN.m[0].requested == 1 && PLAN.m[0].requested_at == T);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, T - 10, T - 1) == 0);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, T - 10, E) == T);
        CHECK(first_act(st, 0, GZ_XF_ACT_NOTICE, T - 10, E) == 0);
        CHECK(T < sb && T < E - 300);                                           /* before spare_by and E_wd */
        /* only member 0 asked: the others are untouched */
        CHECK(first_act(st, 1, GZ_XF_ACT_FORCE, T - 10, E) == 0 && first_act(st, 2, GZ_XF_ACT_FORCE, T - 10, E) == 0);
        /* exit.md 4.4: start_by = T + 144 - 8 - (d + 3) * 6; due = T + 144 */
        CHECK(gz_xf_answer_dates(&PLAN, 0, &sb_, &due) == GZ_XF_OK);
        CHECK(due == T + 144 && sb_ == T + 144 - 8 - 6 * nh && sb_ >= T);
        /* started at T, each step within A: the commitment confirmed by T + (d + 3)A, buried (B - 1 more) with
         * M_host to spare by the due tip; started at start_by, exactly M_host to spare */
        CHECK(T + nh * 6 + 2 <= due - 8);
        CHECK(sb_ + nh * 6 + 8 == due);
        /* a resend, at any later tip: held, T_recv never moved */
        CHECK(gz_xf_request(&PLAN, 0, &st[0], T + 5) == GZ_XF_REQ_HELD && PLAN.m[0].requested_at == T);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], fb + 50) == GZ_XF_REQ_HELD && PLAN.m[0].requested_at == T);
        /* K-H2: saved, then a restart before the first broadcast: the decoded plan forces exactly at T */
        size_t n1 = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
        CHECK(n1 == n0 + 2 + GZ_XF_REQUEST_LEN);
        memset(&BACK, 0, sizeof BACK);
        CHECK(gz_xf_plan_decode(BUF, n1, &BACK) == 1 && BACK.m[0].requested && BACK.m[0].requested_at == T);
        CHECK(!BACK.m[1].requested && !BACK.m[2].requested);
        CHECK(gz_xf_due(&BACK, st, T, a, 9) == 1 && a[0].kind == GZ_XF_ACT_FORCE && a[0].member == 0);
        CHECK(gz_xf_answer_dates(&BACK, 0, &sb_, &due) == GZ_XF_OK && due == T + 144);
        /* K-H1 continued: the restarted host never saw it, so nothing starts; the member's resend at T + 7
         * is received then, and every date counts from the new T_recv */
        CHECK(gz_xf_plan_decode(BUF, n0, &BACK) == 1);
        CHECK(gz_xf_due(&BACK, st, T + 6, a, 9) == 0);
        CHECK(gz_xf_request(&BACK, 0, &st[0], T + 7) == GZ_XF_REQ_SAVE && BACK.m[0].requested_at == T + 7);
        CHECK(gz_xf_due(&BACK, st, T + 7, a, 9) == 1 && a[0].kind == GZ_XF_ACT_FORCE);
        CHECK(gz_xf_answer_dates(&BACK, 0, &sb_, &due) == GZ_XF_OK && due == T + 151);
        /* forcing marked started: no second start, ever */
        st[0].forcing = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, T, E + 5) == 0);

        /* near the end: received 3 blocks before force_by, start_by is force_by itself (the min) */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], fb - 3) == GZ_XF_REQ_SAVE);
        CHECK(gz_xf_answer_dates(&PLAN, 0, &sb_, &due) == GZ_XF_OK && sb_ == fb && due == fb - 3 + 144);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, fb - 10, E + 5) == fb - 3);
        /* received at force_by: saved, forced in that block */
        plan_one(E, E - 300, d);
        fresh(st);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], fb) == GZ_XF_REQ_SAVE);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, fb - 10, E + 5) == fb);
        /* received one block after force_by: nothing saved (the record is byte for byte the unasked one),
         * nothing starts through E + 5, only H20's end_loss */
        plan_one(E, E - 300, d);
        fresh(st);
        n0 = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
        CHECK(gz_xf_request(&PLAN, 0, &st[0], fb + 1) == GZ_XF_REQ_LATE && !PLAN.m[0].requested);
        CHECK(gz_xf_plan_encode(&PLAN, BUF, sizeof BUF) == n0);
        run_t r = host_run(st, 0, fb + 1, E + 5);
        CHECK(r.force == 0 && r.loss == fb + 1);
        /* already being forced (end of life), or forced out, or moved: nothing recorded */
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].forcing = 1;
        CHECK(gz_xf_request(&PLAN, 0, &st[0], T) == GZ_XF_REQ_NOTHING && !PLAN.m[0].requested);
        st[0].forcing = 0; st[0].forced_out = 1;
        CHECK(gz_xf_request(&PLAN, 0, &st[0], T) == GZ_XF_REQ_NOTHING && !PLAN.m[0].requested);
        CHECK(gz_xf_request(&PLAN, 1, &st[1], T) == GZ_XF_REQ_NOTHING && !PLAN.m[1].requested);
        /* nothing at stake (balance 0, nothing in flight): saved, but deferred to H6's normal forcing: the
         * notice at notice_at, forcing at spare_by, as if it had never asked */
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].balance = 0; st[0].zero_stake = 1;
        CHECK(gz_xf_request(&PLAN, 0, &st[0], T) == GZ_XF_REQ_SAVE && PLAN.m[0].requested);
        r = host_run(st, 0, T, E);
        CHECK(r.notice == sb - 144 && r.force == sb && r.same_block == 0);
        /* the same member with a stake again (a payment in flight on the host's records): at once */
        plan_one(E, E - 300, d);
        fresh(st);
        st[0].zero_stake = 1;
        CHECK(gz_xf_request(&PLAN, 0, &st[0], T) == GZ_XF_REQ_SAVE);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, T, T + 100) == 0);
        st[0].zero_stake = 0;
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, T, T + 100) == T);
    }
    /* arguments */
    plan_one(E, E - 300, 2);
    fresh(st);
    CHECK(gz_xf_request(NULL, 0, st, T) == GZ_XF_REQ_BAD && gz_xf_request(&PLAN, 0, NULL, T) == GZ_XF_REQ_BAD);
    CHECK(gz_xf_request(&PLAN, 3, st, T) == GZ_XF_REQ_BAD);
    CHECK(gz_xf_answer_dates(NULL, 0, &sb_, &due) == GZ_XF_ARGUMENT);
    CHECK(gz_xf_request(&PLAN, 0, st, T) == GZ_XF_REQ_SAVE);
    CHECK(gz_xf_answer_dates(&PLAN, 3, &sb_, &due) == GZ_XF_ARGUMENT);
    CHECK(gz_xf_answer_dates(&PLAN, 0, NULL, &due) == GZ_XF_ARGUMENT);
    /* a path that cannot fit the deadline (A = 34 at d = 2: 5 x 34 + 8 = 178 > 144): no start_by at all */
    PLAN.k.A = 34;
    CHECK(gz_xf_answer_dates(&PLAN, 0, &sb_, &due) == GZ_XF_STEPS);
    PLAN.k.A = 27;                                                              /* 5 x 27 + 8 = 143: fits, 1 to spare */
    CHECK(gz_xf_answer_dates(&PLAN, 0, &sb_, &due) == GZ_XF_OK && sb_ == T + 1);
    PLAN.k.A = 6;
}

/* exit.md 4.3: CLOSE_ANSWER_BLOCKS's floor, (D + 3)A + M_host: 32, 38, 44, 50 at D = 1 to 4 on signet */
static void test_close_answer_floor(void)
{
    gz_exit_consts_t c = gz_exit_signet();
    const uint32_t floor[4] = {32, 38, 44, 50};
    CHECK(GZ_EXIT_CLOSE_ANSWER_BLOCKS == 144u);
    for (uint32_t D = 1; D <= 4; D++) {
        CHECK(gz_exit_close_answer_ok(D, &c, floor[D - 1]) == 1);
        CHECK(gz_exit_close_answer_ok(D, &c, floor[D - 1] - 1) == 0);
        CHECK(gz_exit_close_answer_ok(D, &c, GZ_EXIT_CLOSE_ANSWER_BLOCKS) == 1);
    }
    CHECK(gz_exit_close_answer_ok(19, &c, GZ_EXIT_CLOSE_ANSWER_BLOCKS) == 1);   /* 22 x 6 + 8 = 140 */
    CHECK(gz_exit_close_answer_ok(20, &c, GZ_EXIT_CLOSE_ANSWER_BLOCKS) == 0);   /* 23 x 6 + 8 = 146 */
    c.A = 34;                                                                   /* 4 x 34 + 8 = 144 at D = 1 */
    CHECK(gz_exit_close_answer_ok(1, &c, GZ_EXIT_CLOSE_ANSWER_BLOCKS) == 1);
    CHECK(gz_exit_close_answer_ok(2, &c, GZ_EXIT_CLOSE_ANSWER_BLOCKS) == 0);
    CHECK(gz_exit_close_answer_ok(1, NULL, GZ_EXIT_CLOSE_ANSWER_BLOCKS) == 0);
}

/* force_plan's field 12: the saved requests, in member order, read back, damage refused */
static void test_request_record(void)
{
    gz_xf_consts_t k;
    gz_xf_state_t st[GZ_TREE_MAX_MEMBERS];
    uint8_t depth[16];
    gz_xf_consts_signet(&k, 144);
    memset(st, 0, sizeof st);
    for (int i = 0; i < 16; i++) depth[i] = 2;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, NULL, NULL, &PLAN) == GZ_XF_OK);
    CHECK(gz_xf_noticed(&PLAN, 5, 3500) == GZ_XF_OK);
    CHECK(gz_xf_request(&PLAN, 7, &st[7], 3400) == GZ_XF_REQ_SAVE);
    CHECK(gz_xf_request(&PLAN, 3, &st[3], 3500) == GZ_XF_REQ_SAVE);
    size_t n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 1);
    for (int i = 0; i < 16; i++) {
        CHECK(BACK.m[i].requested == (i == 3 || i == 7));
        CHECK(BACK.m[i].requested_at == (i == 3 ? 3500u : i == 7 ? 3400u : 0u));
        CHECK(BACK.m[i].notified == (i == 5));
    }
    /* the field's bytes: type 12, 16 bytes, member 3 then member 7 (member order, not arrival order) */
    CHECK(BUF[n - 18] == 12 && BUF[n - 17] == 16);
    uint8_t *e = BUF + n - 16;
    CHECK(gz_get_u32(e) == 3 && gz_get_u32(e + 4) == 3500 && gz_get_u32(e + 8) == 7 && gz_get_u32(e + 12) == 3400);
    /* the force_by of every member here: 4000 - 2 - 5 x 6 - 8 = 3960; a request saved at it reads back */
    CHECK(PLAN.m[7].force_by == 3960);
    gz_put_u32(e + 12, 3960);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.m[7].requested_at == 3960);
    gz_put_u32(e + 12, 3961);                                    /* after force_by: never saved, so corrupt */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e + 12, 3400);
    gz_put_u32(e, 7); gz_put_u32(e + 8, 3);                      /* out of order */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e, 7); gz_put_u32(e + 8, 7);                      /* repeated */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e, 3); gz_put_u32(e + 8, 16);                     /* no member of the plan */
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
    gz_put_u32(e + 8, 7);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1);
    BUF[n - 17] = 15;                                            /* not a whole number of requests */
    CHECK(gz_xf_plan_decode(BUF, n - 1, &BACK) == 0);
    BUF[n - 17] = 0;                                             /* present but empty */
    CHECK(gz_xf_plan_decode(BUF, n - 16, &BACK) == 0);
    BUF[n - 17] = 16;
    for (size_t at = n - 18; at < n; at++) CHECK(gz_xf_plan_decode(BUF, at, &BACK) == (at == n - 18));   /* cut short */
    CHECK(gz_xf_plan_encode(&PLAN, BUF, n - 1) == 0);
}

/* rev266a M-1: a rebuild (n_tree changed as the path confirms) keeps every saved close request and every notice,
 * by member, with their heights, in place or into another plan; the rebuilt record reads back with them and the
 * scheduler still forces from each T_recv. A rebuild from another factory's plan, or one that would put a saved
 * request after its member's new host_force_by, is refused (GZ_XF_CARRY). */
static void test_rebuild_carries(void)
{
    gz_xf_consts_t k;
    gz_xf_state_t st[GZ_TREE_MAX_MEMBERS];
    gz_xf_act_t a[3 * 16];
    uint8_t depth[16], steps[16], other[32];
    gz_xf_consts_signet(&k, 144);
    memset(st, 0, sizeof st);
    for (int i = 0; i < 16; i++) { depth[i] = 2; steps[i] = 4; }
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, NULL, NULL, &PLAN) == GZ_XF_OK);
    CHECK(gz_xf_noticed(&PLAN, 5, 3500) == GZ_XF_OK);
    CHECK(gz_xf_request(&PLAN, 7, &st[7], 3400) == GZ_XF_REQ_SAVE);
    CHECK(gz_xf_request(&PLAN, 3, &st[3], 3500) == GZ_XF_REQ_SAVE);
    /* member 3's path confirmed down to the leaf transaction: n_tree 1, a later force_by */
    steps[3] = 1;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &BACK) == GZ_XF_OK);
    CHECK(BACK.m[3].n_tree == 1 && BACK.m[3].force_by == 4000 - 2 - 2 * 6 - 8 && PLAN.m[3].force_by == 3960);
    for (int i = 0; i < 16; i++) {
        CHECK(BACK.m[i].requested == (i == 3 || i == 7));
        CHECK(BACK.m[i].requested_at == (i == 3 ? 3500u : i == 7 ? 3400u : 0u));
        CHECK(BACK.m[i].notified == (i == 5) && BACK.m[i].notified_at == (i == 5 ? 3500u : 0u));
    }
    /* the rebuilt plan forces both at once, and reads back with both */
    size_t n = gz_xf_due(&BACK, st, 3500, a, 3 * 16), forced = 0;
    for (size_t j = 0; j < n; j++) forced += a[j].kind == GZ_XF_ACT_FORCE && (a[j].member == 3 || a[j].member == 7);
    CHECK(forced == 2);
    n = gz_xf_plan_encode(&BACK, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &PLAN) == 1 && PLAN.m[3].requested_at == 3500 && PLAN.m[7].requested_at == 3400);
    /* in place (out == prev) */
    steps[7] = 2;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &PLAN) == GZ_XF_OK);
    CHECK(PLAN.m[7].n_tree == 2 && PLAN.m[7].requested && PLAN.m[7].requested_at == 3400 && PLAN.m[3].requested_at == 3500);
    CHECK(PLAN.m[5].notified && PLAN.m[5].notified_at == 3500 && !PLAN.m[0].requested);
    /* a first plan (no prev) carries nothing */
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, NULL, &BACK) == GZ_XF_OK && !BACK.m[3].requested);
    /* another factory's plan: scope, E, E_wd, member count */
    memcpy(other, SCOPE, 32); other[31] ^= 1;
    CHECK(gz_xf_plan(other, 4000, 3700, &k, 16, depth, steps, &PLAN, &BACK) == GZ_XF_CARRY);
    CHECK(gz_xf_plan(SCOPE, 4001, 3700, &k, 16, depth, steps, &PLAN, &BACK) == GZ_XF_CARRY);
    CHECK(gz_xf_plan(SCOPE, 4000, 3701, &k, 16, depth, steps, &PLAN, &BACK) == GZ_XF_CARRY);
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 15, depth, steps, &PLAN, &BACK) == GZ_XF_CARRY);
    CHECK(PLAN.m[3].requested_at == 3500);                      /* prev untouched */
    /* a request saved at 3970 under n_tree 1 (force_by 3978); a rebuild back to the whole path (force_by 3960)
     * would put it after force_by: refused; at 3960 it is carried */
    steps[3] = 1;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, NULL, &PLAN) == GZ_XF_OK);
    CHECK(gz_xf_request(&PLAN, 3, &st[3], 3970) == GZ_XF_REQ_SAVE);
    steps[3] = 4;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &BACK) == GZ_XF_CARRY);
    PLAN.m[3].requested_at = 3960;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &BACK) == GZ_XF_OK && BACK.m[3].requested_at == 3960);
}

/* rev266b M-1: a refused rebuild in place (out == prev) leaves the whole old plan as it was, the members after
 * the refused one included. The reviewer's case: a reorg undoes member 3's confirmed steps while it is forced. */
static void test_rebuild_refused_in_place(void)
{
    gz_xf_consts_t k;
    gz_xf_state_t st[GZ_TREE_MAX_MEMBERS];
    gz_xf_act_t a[3 * 16];
    uint8_t depth[16], steps[16];
    gz_xf_consts_signet(&k, 144);
    memset(st, 0, sizeof st);
    for (int i = 0; i < 16; i++) { depth[i] = 2; steps[i] = 4; }
    steps[3] = 1;                                               /* member 3's path confirmed to its leaf */
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, NULL, &PLAN) == GZ_XF_OK);
    CHECK(gz_xf_noticed(&PLAN, 9, 3500) == GZ_XF_OK);
    CHECK(gz_xf_request(&PLAN, 3, &st[3], 3970) == GZ_XF_REQ_SAVE && PLAN.m[3].force_by == 3978);
    st[3].forcing = 1;
    KEPT = PLAN;
    /* the reorg: member 3's steps are missing again, force_by 3960 < T_recv 3970 */
    steps[3] = 4;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &PLAN) == GZ_XF_CARRY);
    CHECK(memcmp(&PLAN, &KEPT, sizeof PLAN) == 0);
    CHECK(PLAN.m[15].force_by == 3960 && PLAN.m[4].force_by == 3960 && PLAN.m[9].notified && PLAN.m[9].notified_at == 3500);
    CHECK(PLAN.m[3].requested && PLAN.m[3].requested_at == 3970 && PLAN.m[3].force_by == 3978);
    /* the kept plan still schedules: no end_loss for anyone at 3800, member 3 still forced, and it reads back */
    size_t n = gz_xf_due(&PLAN, st, 3800, a, 3 * 16), losses = 0;
    for (size_t j = 0; j < n; j++) losses += a[j].kind == GZ_XF_ACT_END_LOSS;
    CHECK(losses == 0);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.m[3].requested_at == 3970 && BACK.m[9].notified);
    /* the other refusals raised member by member keep it whole too: a bad depth, too many steps, too early */
    steps[3] = 1;
    depth[12] = 0;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &PLAN) == GZ_XF_ARGUMENT);
    CHECK(memcmp(&PLAN, &KEPT, sizeof PLAN) == 0);
    depth[12] = 2; steps[12] = 5;
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN, &PLAN) == GZ_XF_STEPS);
    CHECK(memcmp(&PLAN, &KEPT, sizeof PLAN) == 0);
    /* E 312: n_tree 1 fits (notice_at 2), the whole path (n_tree 4) does not */
    for (int i = 0; i < 16; i++) steps[i] = 1;
    CHECK(gz_xf_plan(SCOPE, 312, 0, &k, 16, depth, steps, NULL, &PLAN) == GZ_XF_OK && PLAN.m[12].notice_at == 2);
    CHECK(gz_xf_noticed(&PLAN, 14, 5) == GZ_XF_OK);
    KEPT = PLAN;
    steps[12] = 4;
    CHECK(gz_xf_plan(SCOPE, 312, 0, &k, 16, depth, steps, &PLAN, &PLAN) == GZ_XF_TOO_EARLY);
    CHECK(memcmp(&PLAN, &KEPT, sizeof PLAN) == 0 && PLAN.m[14].notified && PLAN.m[15].force_by == KEPT.m[15].force_by);
    /* scope and constants given from the plan being rebuilt itself */
    steps[12] = 1; steps[2] = 0;
    CHECK(gz_xf_plan(PLAN.scope, 312, 0, &PLAN.k, 16, depth, steps, &PLAN, &PLAN) == GZ_XF_OK);
    CHECK(memcmp(PLAN.scope, SCOPE, 32) == 0 && PLAN.k.A == 6 && PLAN.m[2].n_tree == 0 && PLAN.m[14].notified);
}

/* rev266b L-1: a previous plan read back from a record whose member ids have a gap (the decoder takes any rising
 * ids) is not carried by position onto other members */
static void test_rebuild_member_ids(void)
{
    gz_xf_consts_t k;
    gz_xf_state_t st[3];
    uint8_t depth[3] = { 2, 2, 2 };
    gz_xf_consts_signet(&k, 144);
    memset(st, 0, sizeof st);
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 3, depth, NULL, NULL, &PLAN) == GZ_XF_OK);
    CHECK(gz_xf_request(&PLAN, 2, &st[2], 3500) == GZ_XF_REQ_SAVE);
    PLAN.m[1].member = 2; PLAN.m[2].member = 5;                 /* ids 0, 2, 5 */
    size_t n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.m[2].member == 5 && BACK.m[2].requested);
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 3, depth, NULL, &BACK, &PLAN) == GZ_XF_CARRY);
    BACK.m[1].member = 1; BACK.m[2].member = 2;                 /* the same plan numbered 0, 1, 2 is carried */
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 3, depth, NULL, &BACK, &PLAN) == GZ_XF_OK && PLAN.m[2].requested_at == 3500);
}

/* ---- a solo tree (exit.md 4.4a; SOLO-TREE.md 6, solo-4 part 2c) ---- */

static void solo_one(uint32_t E, uint32_t wd, uint8_t d, uint8_t missing)
{
    gz_xf_consts_t k;
    gz_xf_consts_signet(&k, 0);
    uint8_t depth[3] = {d, d, d}, steps[3] = {missing, missing, missing};
    CHECK(gz_xf_plan_solo(SCOPE, E, wd, &k, 3, depth, missing == d ? NULL : steps, NULL, &PLAN) == GZ_XF_OK);
    CHECK(PLAN.solo == 1 && PLAN.m[0].n_tree == missing && PLAN.m[0].spare_by == 0);   /* killed: xsf-spare-by-force */
}

/* 4.4a's table to the block, whole path missing (d tree transactions, no kickoff, no leaf transaction), and RS-4's
 * case: a sibling's exit put the whole path on chain, so only the commitment is left, host_force_by = E - 16 */
static void test_solo_dates(void)
{
    gz_xf_consts_t k;
    const uint32_t E = 10000, wd = 9000;
    const uint32_t force[4] = {22, 28, 34, 40}, stop[4] = {28, 34, 40, 46};
    uint32_t na, fb, sc;
    gz_xf_consts_signet(&k, 0);
    for (uint8_t d = 1; d <= 4; d++) {
        solo_one(E, wd, d, d);
        /* killed: xsf-pair-steps, xsf-one-step-short, xsf-last-safe, xsf-no-margin, xsf-stop-at-force */
        CHECK(PLAN.m[0].force_by == E - force[d - 1] && PLAN.m[0].stop_credit == E - stop[d - 1]);
        CHECK(PLAN.m[0].notice_at == wd - 144);                /* killed: xsf-notice-late */
        /* the placement of 4.4a puts E_wd no later than the last start */
        CHECK(E - force[d - 1] == E - ((k.B - 1) + (uint32_t)(d + 1) * k.A + k.M_host));
    }
    solo_one(E, wd, 2, 0);
    CHECK(PLAN.m[0].force_by == E - 16 && PLAN.m[0].stop_credit == E - 22);
    /* a wind-down that ends after the last start: the notice still its lead before the last start */
    CHECK(gz_xf_dates_solo(E, E - 5, 2, &k, &na, &fb, &sc) == GZ_XF_OK && fb == E - 28 && na == E - 28 - 144);   /* killed: xsf-notice-from-wd-only */
    /* no wrap: the notice at 0 is the first that fits */
    CHECK(gz_xf_dates_solo(E, 144, 2, &k, &na, &fb, &sc) == GZ_XF_OK && na == 0);
    CHECK(gz_xf_dates_solo(E, 143, 2, &k, &na, &fb, &sc) == GZ_XF_TOO_EARLY);
    CHECK(gz_xf_dates_solo(27, 20, 2, &k, &na, &fb, &sc) == GZ_XF_TOO_EARLY);
    CHECK(gz_xf_dates_solo(E, wd, 2, NULL, &na, &fb, &sc) == GZ_XF_ARGUMENT);
    k.S_spare = 1;                                             /* there is no spare to wait for; killed: xsf-spare-allowed */
    CHECK(gz_xf_dates_solo(E, wd, 2, &k, &na, &fb, &sc) == GZ_XF_ARGUMENT);
    k.S_spare = 0; k.notice_lead = 0;                          /* killed: xsf-lead-zero */
    CHECK(gz_xf_dates_solo(E, wd, 2, &k, &na, &fb, &sc) == GZ_XF_ARGUMENT);
    k.notice_lead = 144; k.B = 0;
    CHECK(gz_xf_dates_solo(E, wd, 2, &k, &na, &fb, &sc) == GZ_XF_ARGUMENT);
}

/* Who ends with what, by amounts (T1-4, m0: capacity 100,000, b 30,000). The host's steps each confirm in the last
 * block of their allowance A, its reorg margin M_host is used up whole, and the member's channel payout is valid from
 * tip E. started = 0: the host never starts. Returns what the member is paid. */
static uint32_t solo_member_gets(uint32_t E, uint32_t started, uint8_t n_tree)
{
    const uint32_t cap = 100000, b = 30000, A = 6, B = 3, M_host = 8;
    if (!started) return cap;
    uint32_t commit = started + ((uint32_t)n_tree + 1u) * A + M_host;
    return commit + (B - 1) <= E ? b : cap;                    /* buried by tip E, or the race H6 forbids */
}

static void test_solo_schedule(void)
{
    const uint32_t E = 3000;
    gz_xf_state_t st[3];
    run_t r;
    for (uint8_t d = 1; d <= 8; d++)
        for (uint8_t missing = 0; missing <= d; missing++) {
            const uint32_t fb = E - (2 + 6u * (missing + 1u) + 8), wd = fb - 60;
            solo_one(E, wd, d, missing);
            fresh(st);
            st[0].spare = 0;
            CHECK(PLAN.m[0].force_by == fb && PLAN.m[0].notice_at == wd - 144);
            /* on time: told a lead before the wind-down ends, forced in the block it ends at */
            r = host_run(st, 0, E - 700, E);
            CHECK(r.notice == wd - 144 && r.force == wd && !r.same_block && !r.twice);
            CHECK(solo_member_gets(E, r.force, missing) == 30000);
            /* off from then until any block of the window: started there, never after host_force_by */
            for (uint32_t back = wd; back <= E + 1; back++) {
                solo_one(E, wd, d, missing);
                fresh(st);
                CHECK(gz_xf_noticed(&PLAN, 0, wd - 144) == GZ_XF_OK);
                r = host_run(st, 0, back, E + 3);
                CHECK(r.force == (back <= fb ? back : 0) && r.notice == 0);
                CHECK(solo_member_gets(E, r.force, missing) == (back <= fb ? 30000u : 100000u));
                CHECK(r.loss == (back <= fb ? fb : back));
            }
            CHECK(solo_member_gets(E, fb + 1, missing) == 100000);   /* one block later is one too late */
            /* the lead is never shortened: told late, forced a whole lead later or not at all */
            solo_one(E, wd, d, missing);
            fresh(st);
            r = host_run(st, 0, fb - 144, E + 3);
            CHECK(r.notice == fb - 144 && r.force == fb);
            solo_one(E, wd, d, missing);
            fresh(st);
            r = host_run(st, 0, fb - 143, E + 3);
            CHECK(r.notice == fb - 143 && r.force == 0 && r.loss == fb);
            /* a failed channel and a saved request: at once, before the wind-down ends too, never after the last start */
            solo_one(E, wd, d, missing);
            fresh(st);
            st[0].chan_failed = 1;
            r = host_run(st, 0, wd - 200, E);
            CHECK(r.force == wd - 200 && r.notice == wd - 200);
            solo_one(E, wd, d, missing);
            fresh(st);
            CHECK(gz_xf_request(&PLAN, 0, &st[0], wd - 200) == GZ_XF_REQ_SAVE);
            r = host_run(st, 0, wd - 200, E);
            CHECK(r.force == wd - 200 && r.notice == 0);
            uint32_t by, due;
            CHECK(gz_xf_answer_dates(&PLAN, 0, &by, &due) == GZ_XF_OK && due - by == 6u * (missing + 1u) + 8);
            solo_one(E, wd, d, missing);
            fresh(st);
            st[0].chan_failed = 1;
            r = host_run(st, 0, fb + 1, E);
            CHECK(r.force == 0);
            /* nothing at stake: its request waits for the normal forcing, from the wind-down's end */
            solo_one(E, wd, d, missing);
            fresh(st);
            st[0].zero_stake = 1;
            CHECK(gz_xf_request(&PLAN, 0, &st[0], wd - 200) == GZ_XF_REQ_SAVE);
            r = host_run(st, 0, wd - 200, E);
            CHECK(r.notice == wd - 144 && r.force == wd);
            CHECK(gz_xf_may_credit(&PLAN, st, 0, fb - 7) == 0);   /* forcing */
            st[0].forcing = 0;
            CHECK(gz_xf_may_credit(&PLAN, st, 0, fb - 7) == 1 && gz_xf_may_credit(&PLAN, st, 0, fb - 6) == 0);
        }
}

/* the record: field 14 only for a solo tree, every date read back against the solo formulas, and neither form taken
 * for the other; a leaf pair's record is what it was */
static void test_solo_record(void)
{
    gz_xf_consts_t k, kp;
    uint8_t depth[5] = {1, 2, 3, 4, 8}, steps[5] = {0, 2, 1, 4, 8}, v;
    gz_xf_state_t st[5];
    memset(st, 0, sizeof st);
    gz_xf_consts_signet(&k, 0);
    gz_xf_consts_signet(&kp, 144);
    CHECK(gz_xf_plan_solo(SCOPE, 4000, 3700, &k, 5, depth, steps, NULL, &PLAN) == GZ_XF_OK);
    size_t n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && BUF[n - 3] == 14 && BUF[n - 2] == 1 && BUF[n - 1] == 1);
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.solo == 1 && memcmp(&BACK, &PLAN, sizeof PLAN) == 0);   /* killed: xsf-mark-unread */
    CHECK(gz_xf_plan_encode(&PLAN, BUF, n - 1) == 0);
    CHECK(gz_xf_plan_decode(BUF, n - 3, &BACK) == 0);           /* the mark lost: the dates are no pair's; killed: xsf-mark-lost */
    for (v = 0; v < 4; v++) {                                   /* killed: xsf-mark-any */
        BUF[n - 1] = v;
        CHECK(gz_xf_plan_decode(BUF, n, &BACK) == (v == 1));
    }
    BUF[n - 1] = 1;
    v = 0;
    size_t at = n;                                              /* an unknown field after it; killed: h2-decode-field-16 */
    CHECK(gz_rec_put(BUF, sizeof BUF, &at, 16, &v, 1) == GZ_OK && gz_xf_plan_decode(BUF, at, &BACK) == 0);
    for (size_t i = 0; i < 5; i++)                              /* any date one block off; killed: xsf-decode-pair-dates */
        for (size_t f = 0; f < 4; f++) {
            uint8_t *q = BUF + n - 3 - (5 - i) * GZ_XF_MEMBER_LEN + 6 + 4 * f;
            q[3] ^= 1;
            CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 0);
            q[3] ^= 1;
        }
    CHECK(gz_xf_plan_decode(BUF, n, &BACK) == 1);
    /* with a notice and a request saved, the mark comes last */
    CHECK(gz_xf_noticed(&PLAN, 1, 3500) == GZ_XF_OK && gz_xf_request(&PLAN, 2, &st[2], 3600) == GZ_XF_REQ_SAVE);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && BUF[n - 3] == 14 && gz_xf_plan_decode(BUF, n, &BACK) == 1 && memcmp(&BACK, &PLAN, sizeof PLAN) == 0);
    for (size_t cut = 0; cut < n; cut++) CHECK(gz_xf_plan_decode(BUF, cut, &BACK) == 0);
    /* a rebuild as the path confirms: the notice and the request stay, the last start moves one A per step */
    steps[1] = 1;
    CHECK(gz_xf_plan_solo(SCOPE, 4000, 3700, &k, 5, depth, steps, &PLAN, &BACK) == GZ_XF_OK);
    CHECK(BACK.m[1].notified_at == 3500 && BACK.m[2].requested_at == 3600 && BACK.m[1].force_by == PLAN.m[1].force_by + 6);
    /* never carried into the other form; killed: xsf-carry-form */
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 5, depth, steps, &PLAN, &BACK) == GZ_XF_CARRY);
    /* more steps than a solo path has, in a call and in a record with dates that follow; killed: xsf-pair-steps */
    steps[0] = 2;
    CHECK(gz_xf_plan_solo(SCOPE, 4000, 3700, &k, 5, depth, steps, NULL, &BACK) == GZ_XF_STEPS);
    PLAN.m[0].n_tree = 2;
    CHECK(gz_xf_dates_solo(4000, 3700, 2, &k, &PLAN.m[0].notice_at, &PLAN.m[0].force_by, &PLAN.m[0].stop_credit) == GZ_XF_OK);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 0);
    /* S_spare set: no solo plan, in a call or in a record */
    CHECK(gz_xf_plan_solo(SCOPE, 4000, 3700, &kp, 5, depth, NULL, NULL, &BACK) == GZ_XF_ARGUMENT);
    CHECK(gz_xf_plan_solo(SCOPE, 4000, 3700, &k, 5, depth, NULL, NULL, &PLAN) == GZ_XF_OK);
    PLAN.k.S_spare = 144;
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n && gz_xf_plan_decode(BUF, n, &BACK) == 0);
    /* a leaf pair's plan has no field 14 */
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &kp, 5, depth, NULL, NULL, &PLAN) == GZ_XF_OK && PLAN.solo == 0);
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    CHECK(n == 34 + 6 + 6 + 26 + 2 + 5 * GZ_XF_MEMBER_LEN && gz_xf_plan_decode(BUF, n, &BACK) == 1 && BACK.solo == 0);   /* killed: xsf-mark-always */
}

int main(void)
{
    test_dates_table();
    test_spare_goes_to_whom();
    test_schedule();
    test_htlc_failed();
    test_notice_msg();
    test_credit();
    test_plan_record();
    test_end_loss_record();
    test_request();
    test_close_answer_floor();
    test_request_record();
    test_rebuild_carries();
    test_rebuild_refused_in_place();
    test_rebuild_member_ids();
    test_solo_dates();
    test_solo_schedule();
    test_solo_record();
    return check_done();
}

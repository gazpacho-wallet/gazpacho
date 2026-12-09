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
 * never for a member that moved; the records round-trip and refuse damage.
 * Every chain outcome of the same rule is RD2-4 on regtest
 * (tests/regtest/force_regtest.py). */
#include "../check.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_force.h"
#include <stdlib.h>
#include <string.h>

static gz_xf_plan_t PLAN, BACK;
static uint8_t BUF[GZ_TREE_MAX_MEMBERS * GZ_XF_MEMBER_LEN + 256];
static const uint8_t SCOPE[32] = {0x5c, 1, 2, 3};

/* exit.md 4.4's table: whole path missing (n_tree = d + 2), S_spare 144, signet constants. */
static void test_dates_table(void)
{
    gz_xf_consts_t k;
    const uint32_t E = 10000;
    const uint32_t spare[3] = {178, 184, 190}, force[3] = {34, 40, 46}, stop[3] = {40, 46, 52};
    gz_xf_consts_signet(&k, 144);
    CHECK(k.B == 3 && k.A == 6 && k.M_host == 8 && k.S_spare == 144 && k.pay_stop == 6 && k.notice_lead == 36);
    for (uint8_t d = 1; d <= 3; d++) {
        uint32_t na = 0, sb = 0, fb = 0, sc = 0;
        CHECK(gz_xf_dates(E, (uint8_t)(d + 2), &k, &na, &sb, &fb, &sc) == GZ_XF_OK);
        CHECK(sb == E - spare[d - 1]);
        CHECK(fb == E - force[d - 1]);
        CHECK(sc == E - stop[d - 1]);
        CHECK(na == sb - 36);
        /* placement (4.4): E - E_wd >= (B - 1) + S_spare + (D + 3)A + M_host is exactly spare_by's distance */
        CHECK(E - sb == (k.B - 1) + k.S_spare + (uint32_t)(d + 3) * k.A + k.M_host);
    }
    /* a member whose path is already published but for the leaf transaction (n_tree 1) may start later */
    uint32_t na, sb, fb, sc;
    CHECK(gz_xf_dates(E, 1, &k, &na, &sb, &fb, &sc) == GZ_XF_OK && sb == E - (2 + 144 + 2 * 6 + 8) && fb == E - (2 + 12 + 8));
    /* no date may wrap below zero */
    CHECK(gz_xf_dates(150, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_TOO_EARLY);
    CHECK(gz_xf_dates(178, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_TOO_EARLY);   /* spare_by 0, notice below it */
    CHECK(gz_xf_dates(178 + 36, 3, &k, &na, &sb, &fb, &sc) == GZ_XF_OK && sb == 36 && na == 0);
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
    CHECK(gz_xf_plan(SCOPE, E, wd, &k, 3, depth, NULL, &PLAN) == GZ_XF_OK);
}

/* First tip, scanning up from `from`, at which member i gets act `kind`, with st as given; 0 if none to E. */
static uint32_t first_act(const gz_xf_state_t *st, uint32_t i, uint8_t kind, uint32_t from, uint32_t to, int *late)
{
    gz_xf_act_t a[8];
    for (uint32_t tip = from; tip <= to; tip++) {
        size_t n = gz_xf_due(&PLAN, st, tip, a, 8);
        for (size_t j = 0; j < n; j++)
            if (a[j].member == i && a[j].kind == kind) { if (late) *late = a[j].late; return tip; }
    }
    return 0;
}

static void test_schedule(void)
{
    const uint32_t E = 3000;
    gz_xf_state_t st[3];
    int late = -1;
    for (uint8_t d = 1; d <= 3; d++) {
        plan_one(E, E - 300, d);
        const gz_xf_member_t *m = &PLAN.m[0];
        memset(st, 0, sizeof st);
        st[1].status = GZ_XF_MOVED; st[2].status = GZ_XF_CLOSED;
        st[0].capacity = 100000; st[0].spare = 100000;
        /* the notice exactly at notice_at, the forcing exactly at spare_by, not a block before */
        CHECK(first_act(st, 0, GZ_XF_ACT_NOTICE, E - 400, E, NULL) == m->notice_at);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E, &late) == m->spare_by && late == 0);
        CHECK(m->spare_by == E - (uint32_t)(172 + 6 * d) && m->notice_at == m->spare_by - 36);
        /* a member that moved or closed is never told, forced or counted */
        for (uint8_t kind = GZ_XF_ACT_NOTICE; kind <= GZ_XF_ACT_END_LOSS; kind++) {
            CHECK(first_act(st, 1, kind, E - 400, E + 10, NULL) == 0);
            CHECK(first_act(st, 2, kind, E - 400, E + 10, NULL) == 0);
        }
        /* told already: no second notice; forcing: no second start */
        st[0].notified = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_NOTICE, E - 400, E, NULL) == 0);
        st[0].forcing = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E, NULL) == 0);
        /* forced out in time: no end_loss; still in at force_by: end_loss exactly at force_by */
        st[0].forced_out = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_END_LOSS, E - 400, E + 10, NULL) == 0);
        st[0].forced_out = 0;
        CHECK(first_act(st, 0, GZ_XF_ACT_END_LOSS, E - 400, E + 10, NULL) == m->force_by);
        st[0].loss_recorded = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_END_LOSS, E - 400, E + 10, NULL) == 0);
        /* never started by force_by: the start still comes, marked late, after end_loss's block */
        memset(&st[0], 0, sizeof st[0]);
        st[0].notified = 1;
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, m->force_by + 1, E, &late) == m->force_by + 1 && late == 1);
        CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, m->force_by, E, &late) == m->force_by && late == 0);
    }
    /* H6: never before E_wd, unless the member asked to leave or its channel failed */
    plan_one(E, E - 100, 2);                                   /* a wind-down that ends after spare_by */
    memset(st, 0, sizeof st);
    st[0].notified = 1;
    CHECK(PLAN.m[0].spare_by < E - 100);
    CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E, NULL) == E - 100);
    st[0].asked_leave = 1;
    CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E, NULL) == E - 400);
    st[0].asked_leave = 0; st[0].chan_failed = 1;
    CHECK(first_act(st, 0, GZ_XF_ACT_FORCE, E - 400, E, NULL) == E - 400);
    /* the order within one member and one tip, and a short list */
    plan_one(E, 0, 1);
    memset(st, 0, sizeof st);
    gz_xf_act_t a[12];
    size_t n = gz_xf_due(&PLAN, st, E, a, 12);
    CHECK(n == 9);
    CHECK(a[0].kind == GZ_XF_ACT_NOTICE && a[1].kind == GZ_XF_ACT_FORCE && a[1].late == 1 && a[2].kind == GZ_XF_ACT_END_LOSS);
    CHECK(a[0].member == 0 && a[3].member == 1 && a[8].member == 2);
    CHECK(gz_xf_due(&PLAN, st, E, a, 2) == 2);
    CHECK(gz_xf_due(NULL, st, E, a, 12) == 0 && gz_xf_due(&PLAN, NULL, E, a, 12) == 0);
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
    CHECK(gz_xf_plan(SCOPE, 4000, 3700, &k, 16, depth, steps, &PLAN) == GZ_XF_OK);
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
    /* an unknown field */
    PLAN.k.S_spare = 144;
    n = gz_xf_plan_encode(&PLAN, BUF, sizeof BUF);
    size_t at = n;
    uint8_t v = 0;
    CHECK(gz_rec_put(BUF, sizeof BUF, &at, 10, &v, 1) == GZ_OK && gz_xf_plan_decode(BUF, at, &BACK) == 0);
    /* arguments */
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 0, depth, NULL, &PLAN) == GZ_XF_ARGUMENT);
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, GZ_TREE_MAX_MEMBERS + 1, depth, NULL, &PLAN) == GZ_XF_ARGUMENT);
    depth[0] = 0;
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 1, depth, NULL, &PLAN) == GZ_XF_ARGUMENT);
    depth[0] = 2; steps[0] = 5;
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 1, depth, steps, &PLAN) == GZ_XF_STEPS);
    steps[0] = 4;
    CHECK(gz_xf_plan(SCOPE, 4000, 0, &k, 1, depth, steps, &PLAN) == GZ_XF_OK);
}

static void test_end_loss_record(void)
{
    uint8_t b[GZ_XF_END_LOSS_LEN + 8], scope[32];
    uint32_t m = 0, h = 0;
    uint64_t cap = 0, spare = 0;
    size_t n = gz_xf_end_loss_encode(SCOPE, 7, 100000, 100253, 2954, b, sizeof b);
    CHECK(n == GZ_XF_END_LOSS_LEN);
    CHECK(gz_xf_end_loss_decode(b, n, scope, &m, &cap, &spare, &h) == 1);
    CHECK(memcmp(scope, SCOPE, 32) == 0 && m == 7 && cap == 100000 && spare == 100253 && h == 2954);
    CHECK(gz_xf_end_loss_decode(b, n - 1, scope, &m, &cap, &spare, &h) == 0);
    CHECK(gz_xf_end_loss_encode(SCOPE, 7, 1, 1, 1, b, n - 1) == 0);
    b[n - 6] = 7;                                              /* field 8 renamed 7: out of order, unknown */
    CHECK(gz_xf_end_loss_decode(b, n, scope, &m, &cap, &spare, &h) == 0);
}

int main(void)
{
    test_dates_table();
    test_spare_goes_to_whom();
    test_schedule();
    test_credit();
    test_plan_record();
    test_end_loss_record();
    return check_done();
}

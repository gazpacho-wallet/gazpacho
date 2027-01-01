/* Leaving a solo tree's factory before its end date (solo-4 part 2c; spec/exit.md 6.3, 6.4a; SOLO-TREE.md 6 and
 * D-solo4c-1 to 13). Included by test_exit_solo_walk.c, whose world this uses with SPLIT: every member of one factory runs
 * its own wallet on one chain. hh_leave is the hostile suite's HH-39 (THREAT-MODEL-2.md 5.2), judged for the one who
 * leaves and for every sibling by the amount on chain; leave_model the random trees. */
#ifndef SOLO_LEAVE_H
#define SOLO_LEAVE_H

#include "gazpacho/exit_hostrec.h"

#define L_A 6u                                          /* gz_exit_signet's A, B */
#define L_B 3u

static int NM_ON;                                       /* the wallets in this world */
static uint8_t COMMIT[NCX][32];                         /* the commitment on member k's channel output, and what it pays it */
static uint64_t COMMIT_B[NCX];

/* The last tip a whole path of `d` tree transactions is begun at: d steps and the commitment, A blocks each, end below E. */
static uint32_t last_start(uint32_t d) { return E0 - (d + 1u) * L_A - 1u; }

static void add_wallet(uint32_t m)
{
    int ref = 0;
    CI = (int)m;
    memcpy(SCOPE, CX[0].scope, 32);
    CHECK(engine_on(1) == GZ_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &HELD, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    CI = 0;
}

/* T1-4 with all four wallets: members 0 and 1 under node 1, 2 and 3 under the other. */
static void members(uint32_t tip)
{
    world(0, tip);
    SPLIT = 1;
    NM_ON = NM;
    memset(COMMIT, 0, sizeof COMMIT);
    memset(COMMIT_B, 0, sizeof COMMIT_B);
    for (uint32_t m = 1; m < NM; m++) {
        CX[m].tree = CX[0].tree; CX[m].ps = CX[0].ps;
        CI = (int)m;
        memcpy(SCOPE, CX[0].scope, 32);
        make_member(m);
        add_wallet(m);
    }
}

static void hear_m(void)
{
    for (CI = 0; CI < NM_ON; CI++) step();
    CI = 0;
}

static void nx(void) { mine(); hear_m(); }

static void nxs(int n) { while (n-- > 0) nx(); }

static int leave_as(int m, uint8_t why)
{
    int ref = 0;
    CI = m;
    LEAVERS |= 1u << m;
    gz_action_list_reset(&L);
    if (why == GZ_XE_WHY_USER) why |= GZ_XE_WHY_CONFIRMED;   /* the person, now */
    CHECK(gz_xe_begin(&X, NULL, why, 0, &L, &ref) == GZ_OK);
    run_list(); answer(); results();
    while (DEAD) { restart(); hear(); }
    CI = 0;
    return ref;
}

static gz_xe_solo_leave_t standing(int m)
{
    gz_xe_solo_leave_t l;
    CHECK_EQ(gz_xe_solo_leaving(&CX[m].x, &l), CX[m].x.ended ? 0 : 1);
    return l;
}

/* What member m has on chain: its payout less its own child, or its commitment's balance. */
static uint64_t has(int m)
{
    uint64_t v;
    const tx_t *c = COMMIT_B[m] ? tx_by(COMMIT[m]) : NULL;
    CI = m;
    v = got();
    CI = 0;
    if (c && c->height) { CHECK_EQ(v, 0); return COMMIT_B[m]; }
    return v;
}

/* The fee member m's own child took from the payout that confirmed. */
static uint64_t child_paid(int m)
{
    uint64_t f = 0;
    CI = m;
    for (size_t j = 0; j < HELD.n; j++) {
        tx_t *t = tx_by(HELD.p[j].txid), *c;
        uint8_t op[36];
        if (!t || !t->height) continue;
        op36(t->txid, HELD.p[j].own_index, op);
        if ((c = spender(op)) != NULL) f = c->fee;
    }
    CI = 0;
    return f;
}

static uint8_t how_ended(int m) { uint8_t h = 0; return gz_xe_has_ended(&CX[m].x, &h) ? h : 0; }

/* The commitment of member m's channel, whoever's it is: b to the member. */
static tx_t *commit(int m, uint64_t b, uint64_t fee)
{
    const gz_xe_plan_t *p = &CX[m].plan;
    uint8_t op[36];
    tx_t *t;
    op36(p->node[p->n_nodes - 1].txid, p->chan_vout, op);
    t = other_tx(op, b, fee, 200);
    t->seq = 1;
    memcpy(COMMIT[m], t->txid, 32);
    COMMIT_B[m] = b;
    return t;
}

/* The times wallet m sent path transaction `node` at this block. */
static size_t sent_now(int m, size_t node)
{
    size_t n = 0;
    for (size_t i = 0; i < NPU; i++)
        n += PU[i].who == m && PU[i].fork == FORK && memcmp(PU[i].par, CX[m].plan.node[node].txid, 32) == 0;
    return n;
}

/* The times wallet m sent a tree transaction, all of them or at this block. */
static size_t steps_sent(int m, int now)
{
    size_t n = 0;
    for (size_t i = 0; i < NPU; i++) n += PU[i].tree && PU[i].who == m && (!now || PU[i].fork == FORK);
    return n;
}

static int on_chain(const uint8_t txid[32]) { const tx_t *t = tx_by(txid); return t && t->height; }

static void to_the_end(void)
{
    RATE = MARKET = 300;
    for (int k = 0; k < 40; k++) nx();
    sound();
}

/* ---- the plain cases ------------------------------------------------------------- */

static void test_leave_begin(void)
{
    static gz_xe_solo_t s2;
    gz_xe_solo_leave_t l;
    int ref = 0;
    size_t nj;
    /* the engine without the walk's memory, and one whose payouts are not held: refused, nothing saved */
    world(0, E0 - 100);
    CHECK_EQ(gz_xe_solo_leaving(&X, NULL), 0);
    engine_on(0); hear();
    gz_action_list_reset(&L);
    /* mutant xsl-begin-off */
    CHECK(gz_xe_begin(&X, &PLAN, GZ_XE_WHY_USER, 0, &L, &ref) == GZ_OK); CHECK_EQ(ref, GZ_XE_REFUSED_SOLO); CHECK_EQ(L.count, 0);
    CHECK_EQ(gz_xe_solo_leaving(&X, &l), 0);
    engine_on(0); CHECK(gz_xe_solo_on(&X, &s2, NULL, NULL, NULL) == GZ_OK);
    CHECK_EQ(gz_xe_solo_leaving(&X, &l), 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK && ref == 0);
    hear();
    gz_action_list_reset(&L);
    /* mutant xsl-begin-unheld */
    /* mutant xsl-begin-refused */
    CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_USER, 0, &L, &ref) == GZ_OK); CHECK_EQ(ref, GZ_XE_REFUSED_PAYOUTS);
    CHECK_EQ(L.count, 0); CHECK(!X.started);
    /* begun: one save before each send, one level a block, and once it is begun no second time */
    members(E0 - 100);
    hear_m();
    l = standing(0);
    /* mutant xsl-leaving-last */
    CHECK_EQ(l.steps, 2); CHECK_EQ(l.confirmed, 0); CHECK(!l.leaving && !l.waits); CHECK_EQ(l.last_start, E0 - 19);
    nj = NJ;
    CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), 0);
    /* mutant xsl-pays-below-e */
    CHECK_EQ(NPU, 1); CHECK_EQ(steps_sent(0, 1), 1);
    CHECK_EQ(NJ - nj, 3); CHECK(J[nj].batch != J[nj + 1].batch); CHECK_EQ(J[nj + 1].batch, J[nj + 2].batch);
    CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), GZ_XE_REFUSED_STARTED);
    CHECK(standing(0).leaving);
    nx();
    /* mutant xsl-steps-unrecorded */
    CHECK_EQ(standing(0).confirmed, 1); CHECK_EQ(steps_sent(0, 1), 1); CHECK_EQ(CX[0].x.st[0].state, GZ_XE_ST_CONFIRMED);
    nx();
    l = standing(0);
    /* mutant xsl-leaving-done */
    CHECK_EQ(l.confirmed, 2); CHECK(!l.leaving && l.waits); CHECK_EQ(steps_sent(0, 1), 0);
    nx(); nx();
    CHECK_EQ(CX[0].x.st[0].state, GZ_XE_ST_BURIED); CHECK_EQ(CX[0].x.st[1].state, GZ_XE_ST_BURIED);
    CHECK_EQ(NPU, 2); CHECK(!CX[0].x.ended); CHECK_EQ(logs("unexplained"), 0);
    sound();
}

/* Alone and early, in a calm market: the leaver's channel output on chain and paid in full at E, its node sibling too,
 * the others by the tree payout above them. Nobody but the leaver sent anything before E. */
static void test_leave_quiet(uint32_t tip, uint8_t why)
{
    members(tip);
    RATE = 100;                                         /* what the prepaid fee and the anchor carry */
    hear_m();
    CHECK_EQ(leave_as(0, why), 0);
    while (TIP < E0 - 1) nx();
    CHECK(on_chain(PLAN.node[0].txid)); CHECK(on_chain(PLAN.node[1].txid)); CHECK_EQ(NPU, 2);
    nx();
    /* mutant xsl-leaving-from-e: from E on nothing waits for it */
    CHECK(!CX[0].x.ended && !standing(0).waits && !standing(0).leaving);
    nxs(5);
    /* mutant xsl-leaving-ended */
    CHECK(CX[0].x.ended); (void)standing(0);
    CHECK_EQ(has(0), CHAN_OWN); CHECK_EQ(has(1), CHAN_OWN);
    CHECK_EQ(has(2), TREE_OWN); CHECK_EQ(has(3), TREE_OWN);
    for (int m = 0; m < 4; m++) CHECK_EQ(how_ended(m), GZ_XE_END_PAID_AT_END_DATE);
    CHECK_EQ(steps_sent(0, 0), 2); CHECK_EQ(steps_sent(1, 0) + steps_sent(2, 0) + steps_sent(3, 0), 0);
    /* mutant xsl-steps-from-e */
    CHECK_EQ(logs("exit_waits_end_date"), 0);
    sound();
}

/* One block after the last start: nothing goes, it is said once, and everybody has the distribution. */
static void test_leave_too_late(void)
{
    for (uint32_t t = last_start(2) + 1; t < E0; t += 4) {
        members(t);
        RATE = 100;
        hear_m();
        /* mutant xsl-last-start-off, xsl-last-start-late */
        /* mutant xsl-commitment-uncounted */
        CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), 0); CHECK_EQ(NPU, 0);
        /* mutant xsl-leaving-late */
        CHECK(standing(0).waits && !standing(0).leaving);
        while (TIP < E0 - 1) { nx(); CHECK_EQ(NPU, 0); }
        /* mutant xsl-waits-repeats */
        /* mutant xsl-waits-silent */
        CHECK_EQ(logs("exit_waits_end_date"), 1);
        nxs(5);
        for (int m = 0; m < 4; m++) { CHECK(has(m) >= DIST_OWN - 1 && has(m) <= DIST_OWN); CHECK_EQ(how_ended(m), GZ_XE_END_DISTRIBUTION); }
        sound();
    }
}

/* ---- HH-39 --------------------------------------------------------------------------- */

/* HH-39a: fees rise above what a step carries, from its k-th step on. The path stops where it is; the last level still
 * goes at its own last start, and never one block later; from E the payouts bid, against the member's own step too. */
static void hh_leave_fees(int done, uint32_t rate, int again)
{
    members(last_start(2) - 4);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nxs(done);
    MARKET = rate; RATE = rate;
    while (TIP < E0 - 1) {
        size_t left = 2u - (size_t)done;
        nx();
        /* mutant xsl-last-start-early, xsl-left-ignored */
        CHECK_EQ(steps_sent(0, 1), TIP + (left + 1u) * L_A < E0 ? 1 : 0);
    }
    CHECK(standing(0).waits); CHECK_EQ(standing(0).confirmed, (unsigned)done);
    if (again) { CI = 0; restart(); }                   /* a start just before E knows the bare step it sent for its own */
    /* mutant xsl-step-late-silent: once for each step still missing within M of its last block */
    CHECK_EQ(logs("exit_step_late"), (unsigned)done + 1u);
    nxs(6);
    for (int m = 0; m < 4; m++) {
        uint64_t whole = done == 0 ? DIST_OWN : TREE_OWN;
        /* mutant xsl-own-fee-step-load */
        CHECK(has(m) + child_paid(m) + 1u >= whole && has(m) + child_paid(m) <= whole);
        CHECK(has(m) >= CHAN_OWN - CHAN_OWN / 10u);
        CHECK_EQ(how_ended(m), done == 0 ? GZ_XE_END_DISTRIBUTION : GZ_XE_END_PAID_AT_END_DATE);
    }
    /* mutant xsl-own-step-hold: its own step is nobody's pin */
    CHECK_EQ(logs("exit_payout_held "), 0);             /* and outbid before the others look, it is nobody's hold */
    sound();
}

/* A step no block takes is said to be late once, at the first block past its share: M before the last safe confirmation of
 * the steps from it on and the commitment. */
static void test_step_late(void)
{
    uint32_t due = E0 - (L_B - 1u) - 3u * L_A - 14u;
    members(E0 - 60);
    RATE = 100; MARKET = 60000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    /* mutant xsl-step-late-date, xsl-step-late-depth */
    while (TIP < E0 - 1) { nx(); CHECK_EQ(logs("exit_step_late"), TIP > due); }
}

/* HH-39b: the host pins the leaver's own step, the very same transaction in a dearer package: that is a competitor. */
static void hh_leave_pinned(void)
{
    tx_t *r;
    members(last_start(2) - 1);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    MARKET = 60000; RATE = 10000;
    r = tx_by(PLAN.node[0].txid);
    CHECK(r && child_of(r));
    if (r && child_of(r)) { child_of(r)->fee = 9000; child_of(r)->vs = 1000; }
    while (TIP < E0 - 1) nx();
    nx();
    CI = 0; CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->live, 1); CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->n_own, 0);
    to_the_end();
    for (int m = 0; m < 4; m++) CHECK(has(m) >= CHAN_OWN);
    /* dearer by one satoshi than the wallet ever sent it, and one the payout's own child could replace: a stranger's all the
     * same, held and never bid against by itself */
    members(last_start(2) - 1);
    RATE = 100; MARKET = 60000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    while (TIP < E0 - 1) nx();
    r = tx_by(PLAN.node[0].txid);
    CHECK(r && child_of(r));
    if (r && child_of(r)) { child_of(r)->fee += 1; child_of(r)->vs = 1000; }
    RATE = 12000;
    mine(); CI = 0; step();
    /* mutant xsl-own-step-any */
    CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->live, 1); CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->n_own, 0);
}

/* HH-39b2 (review A of #448, M1): the wallet sent its root at 30 sat/vB. `pin`: when fees have fallen to 12 the host puts a
 * child of 1,000 vB in place of the wallet's, a satoshi cheaper in all and at 8 sat/vB, so nobody mines it. Else nobody
 * attacks, and the market has only risen to 40. Either way the payout's own child cannot replace the step: every wallet
 * sees the hold and says it, the person has an amount to pay, also after a start, and paid it brings the distribution. */
static void hh_leave_low_pin(int pin, int again)
{
    uint8_t op[36];
    gz_xso_preview_t pv;
    tx_t *r, *c;
    int code = -1;
    members(last_start(2) - 1);
    COINS = 1;
    for (CI = 0; CI < 4; CI++) restart();
    RATE = 30000; MARKET = 60000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    r = tx_by(PLAN.node[0].txid);
    c = r ? child_of(r) : NULL;
    CHECK(c != NULL);
    if (!c) return;
    CHECK_EQ(pkg_fee(r), 9600);
    RATE = pin ? 12000 : 40000;
    if (pin) {
        uint64_t whole = pkg_fee(r);
        memcpy(op, c->in, 36);
        while (TIP < E0 - 1) mine();                    /* the leaver's phone is off: its own push would outbid the pin */
        evict(c);
        other_tx(op, 0, whole - 1u - r->fee, 1000);
        CHECK_EQ(pkg_fee(r), 9599);
        nx();
    } else
        while (TIP < E0) nx();
    if (again) { CI = 0; restart(); hear_m(); }
    /* mutant xsl-own-step-hidden: seen, held and said */
    for (int m = 0; m < 4; m++) CHECK_EQ(gz_xe_solo_state(&CX[m].x, pay_on(0))->live, 1);
    CI = 0;
    CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->n_own, 0);
    nxs(2);
    CI = 0;
    CHECK(logs("exit_payout_held ") >= 4); CHECK_EQ(has(0), 0);
    CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK);
    CHECK(pv.has_y && pv.possible); CHECK_EQ(pv.y, pin ? 9937 : 14534);
    CHECK_EQ(pv.over_cap, !pin);                        /* the person's own cap of 10,000 stands until they raise it */
    if (!pin) { gz_xe_set_fee_cap(&X, 20000); nx(); CI = 0; CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK); CHECK(!pv.over_cap); }
    gz_action_list_reset(&L);
    CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, SCOPE, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_OK);
    run_list(); answer(); results();
    MARKET = pin ? 12000 : 39000;
    nxs(5);
    CHECK_EQ(child_paid(0), pv.y);
    for (int m = 0; m < 4; m++) { CHECK(has(m) + child_paid(m) + 1u >= DIST_OWN); CHECK_EQ(how_ended(m), GZ_XE_END_DISTRIBUTION); }
    sound();
}

/* The step outbid by the figures while nothing the wallet sends arrives: no hold for two blocks, then one. */
static void hh_leave_unheard(void)
{
    members(last_start(2) - 1);
    RATE = 100; MARKET = 60000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    while (TIP < E0 - 1) nx();
    RATE = 12000; DROP = 1;
    for (int k = 0; k < 4; k++) { nx(); CHECK_EQ(gz_xe_solo_state(&CX[0].x, pay_on(0))->live, k >= 2); }
    DROP = 0;
    nx();                                               /* heard again: the held child takes the step's place */
    to_the_end();
    for (int m = 0; m < 4; m++) CHECK(has(m) + child_paid(m) + 1u >= DIST_OWN);
}

/* HH-39c: two members leave at the same time by paths that share the root (0 and 1: every step; 0 and 2: the root), the
 * wallets with coins or without, and each program stopped after its k-th save. */
static uint64_t run_two(int a, int b, int coins, int cut_a, int cut_b, uint64_t *saves_a, uint64_t *saves_b)
{
    uint64_t s0;
    members(last_start(2) - 3);
    COINS = coins;
    RATE = 5000;
    for (CI = 0; CI < 4; CI++) restart();
    hear_m();
    s0 = BATCH;
    CUT = cut_a;
    leave_as(a, GZ_XE_WHY_USER);
    *saves_a = BATCH - s0;
    CUT = 0;
    s0 = BATCH;
    CUT = cut_b;
    leave_as(b, GZ_XE_WHY_USER);
    /* the last program to be stopped is stopped somewhere on the way */
    nxs(4);
    CUT = 0;
    *saves_b = BATCH - s0;
    CHECK(on_chain(CX[a].plan.node[0].txid)); CHECK(on_chain(CX[a].plan.node[1].txid)); CHECK(on_chain(CX[b].plan.node[1].txid));
    while (TIP < E0 - 1) nx();
    MARKET = RATE = 300;
    nxs(7);
    sound();
    return has(0) + has(1) + has(2) + has(3);
}

static void hh_leave_two(void)
{
    for (int coins = 0; coins < 2; coins++)
        for (int b = 1; b < 3; b++) {
            uint64_t sa, sb, x, y, all;
            all = run_two(0, b, coins, 0, 0, &sa, &sb);
            CHECK_EQ(all, b == 1 ? 2 * CHAN_OWN + 2 * TREE_OWN : 4 * CHAN_OWN);
            CHECK(sa >= 1 && sb >= 4);
            for (int k = 1; k <= (int)sa; k++) CHECK_EQ(run_two(0, b, coins, k, 0, &x, &y), all);
            for (int k = 1; k <= (int)sb; k++) CHECK_EQ(run_two(0, b, coins, 0, k, &x, &y), all);
        }
}

/* HH-39d: the wallet is locked after the k-th step confirmed: its watcher has the plan and the payouts and nothing else.
 * No step goes, though time is left; at E the bare payout due pays in full. Unlocked in time, the path goes on. */
static void hh_leave_locked(int done, int back)
{
    size_t keep, n;
    members(last_start(2) - 8);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nxs(done);
    CHECK_EQ(standing(0).confirmed, (unsigned)done);
    n = steps_sent(0, 0);
    /* the locked start: the first two records of this wallet, no key */
    keep = 0;
    while (keep < NJ && J[keep].type != GZ_XE_REC_STARTED) keep++;
    {
        size_t all = NJ;
        CI = 0; LOCKED = 1; AWAY = 1;
        NJ = keep; restart(); NJ = all;
        CHECK(!X.started);
    }
    if (back) {
        for (int k = 0; k < 3; k++) { mine(); hear_m(); CHECK_EQ(steps_sent(0, 0), n); }
        LOCKED = 0; AWAY = 0; restart();
        while (TIP < E0 - 1) nx();
        CHECK_EQ(standing(0).confirmed, 2);
        nxs(6);
        CHECK_EQ(has(0), CHAN_OWN);
    } else {
        while (TIP < E0 - 1) {
            mine();
            step();                                     /* the watcher; the others with their own journals */
            AWAY = 0; LOCKED = 0;
            for (CI = 1; CI < 4; CI++) step();
            CI = 0; AWAY = 1; LOCKED = 1;
            CHECK_EQ(steps_sent(0, 0), n);
        }
        for (int k = 0; k < 6; k++) nx();
        CHECK_EQ(has(0), done == 0 ? TREE_OWN : done == 1 ? CHAN_OWN : CHAN_OWN);
    }
    for (int m = 1; m < 4; m++) CHECK(has(m) >= CHAN_OWN);
    AWAY = LOCKED = 0;
    sound();
}

/* HH-39e: the chain goes back 1 to 4 blocks after each step and across E, the step kept in the mempools or lost, with a
 * restart there or none: the same steps go again below E, none at or above it, and everybody is paid. */
static void hh_leave_reorg(uint32_t at, uint32_t back, int keep, int again)
{
    members(last_start(2) - 1);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    while (TIP < at) nx();
    reorg_to(TIP - back, keep);
    if (again) { CI = 0; restart(); }
    hear_m();
    if (!on_chain(PLAN.node[0].txid) && TIP + 3u * L_A < E0) CHECK_EQ(sent_now(0, 0), 1);
    while (TIP < E0 - 1) nx();
    nxs(8);
    for (int m = 0; m < 4; m++) CHECK(has(m) >= CHAN_OWN && has(m) <= DIST_OWN);
    CHECK(has(0) >= CHAN_OWN);
    sound();
}

/* HH-39f: sources. Late from the k-th block on: the step under way again at every block, nothing new. One that makes a
 * spend of the funding up, or of the channel output before E, B deep: said, never an end. One a year ahead and back. */
static void hh_leave_sources(void)
{
    size_t n;
    uint8_t op[36];
    members(last_start(2) - 8);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    MARKET = 50000;
    LATE = 1;
    for (int k = 0; k < 4; k++) { nx(); CHECK(steps_sent(0, 1) == 1); }
    /* a start into the silence: the step it sent goes again, never the next one, though the chain has moved */
    MARKET = 0; mine();
    CHECK(on_chain(PLAN.node[0].txid));
    CI = 0; restart(); hear_m();
    CHECK(tx_by(PLAN.node[1].txid) == NULL);
    LATE = 0; CI = 0; answer(); results();
    CHECK(tx_by(PLAN.node[1].txid) != NULL);
    nx(); CHECK_EQ(standing(0).confirmed, 2);
    /* silent from the very start on: the block the exit began in is not a late one; said once, at the fourth after it */
    members(last_start(2) - 8);
    RATE = 100; MARKET = 50000;
    hear_m();
    LATE = 1;
    leave_as(0, GZ_XE_WHY_USER);
    for (unsigned k = 1; k <= 6; k++) {
        nx();
        /* mutant xsl-start-unmarked */
        CHECK_EQ(logs("exit_payout_source_late"), k > GZ_XE_SOLO_LATE_SAY ? 1 : 0);
        /* mutant xsl-late-next: never told whether the funding is spent, so nothing is sent */
        CHECK_EQ(NPU, 0);
    }
    /* the step sent and not confirmed, the source silent to the end, heard before it fell silent or (a start into the
     * silence) never: the step goes again at every block up to the last one it and the commitment after it still end
     * below E from, and at none after that one */
    for (int again = 0; again < 2; again++) {
        members(last_start(2) - 3);
        RATE = 100;
        hear_m();
        leave_as(0, GZ_XE_WHY_USER);
        CHECK_EQ(sent_now(0, 0), 1);
        MARKET = 50000;
        LATE = 1;
        if (again) { CI = 0; restart(); hear_m(); }
        while (TIP < last_start(2)) { nx(); CHECK_EQ(sent_now(0, 0), 1); CHECK_EQ(steps_sent(0, 1), 1); }
        CHECK_EQ(TIP + 3u * L_A, E0 - 1u);
        while (TIP < E0 - 1) {
            nx();
            /* mutant xsl-late-too-late (again: no watch answered, so only what this wallet sent is known) */
            CHECK_EQ(steps_sent(0, 1), 0);
        }
        CHECK(!on_chain(PLAN.node[0].txid)); CHECK_EQ(how_ended(0), 0);
        LATE = 0;
    }
    /* the journal says the first step confirmed and the source is silent after a start: the second goes, not the first */
    members(last_start(2) - 8);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nx(); MARKET = 50000; nx();
    LATE = 1; CI = 0; restart(); n = NPU; hear_m();
    /* mutant xsl-late-pays, xsl-late-silent, xsl-ours-not-read */
    CHECK_EQ(NPU, n + 1); CHECK(memcmp(PU[NPU - 1].par, PLAN.node[1].txid, 32) == 0);
    LATE = 0;
    /* the output below the first step is never answered for: that step confirmed is not sent again, nor the next begun */
    members(last_start(2) - 8);
    RATE = 100;
    memcpy(MUM_OP.txid, PLAN.node[0].txid, 32); MUM_OP.vout = PLAN.node[1].parent_vout; MUM_ON = 1;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    CHECK_EQ(steps_sent(0, 1), 1);
    /* mutant xsl-late-confirmed */
    for (int k = 0; k < 4; k++) { nx(); CHECK(on_chain(PLAN.node[0].txid)); CHECK_EQ(steps_sent(0, 1), 0); }
    MUM_ON = 0;
    /* a made-up spend of the funding output */
    members(last_start(2) - 8);
    RATE = 100;
    FAKE_OP = PLAN.funding; FAKE_ON = 1;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nx(); nx();
    /* mutant xsl-stranger-pays */
    CHECK(on_chain(PLAN.node[0].txid)); CHECK_EQ(logs("unexplained_spend"), 1);
    FAKE_ON = 0; nx(); nx(); CHECK_EQ(standing(0).confirmed, 2);
    /* of the channel output, below E and gone again before it: a walk that ended there would leave the payout to nobody */
    memcpy(FAKE_OP.txid, PLAN.node[1].txid, 32); FAKE_OP.vout = PLAN.chan_vout; FAKE_ON = 1;
    nxs(4);
    /* mutant xsl-ends-below-e */
    CHECK_EQ(how_ended(0), 0);
    FAKE_ON = 0;
    while (TIP < E0 - 1) nx();
    nxs(6);
    CHECK_EQ(has(0), CHAN_OWN);
    /* the payout itself said to be mined below E: no end either */
    members(last_start(2) - 8);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nxs(3);
    op36(PLAN.node[1].txid, PLAN.chan_vout, op);
    {
        tx_t p;
        CI = 0;
        CHECK(parse(HELD.p[pay_on(2)].tx, HELD.p[pay_on(2)].len, NULL, &p));
        add_tx(&p)->height = TIP;
        nxs(4); CHECK_EQ(how_ended(0), 0);
        evict(tx_by(p.txid));
    }
    while (TIP < E0 - 1) nx();
    nxs(6);
    CHECK_EQ(has(0), CHAN_OWN);
    sound();
    /* a tip far past E, once: the payouts start, no chain takes them; back at the truth the exit still asked for goes on */
    members(last_start(2) - 8);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nx();
    {
        gz_chain_event_t c;
        uint32_t t = TIP;
        memset(&c, 0, sizeof c);
        c.kind = GZ_CHAIN_NEW_TIP; c.height = E0 + 400; c.block_hash[31] = 7;
        CI = 0;
        TIP = E0 + 400;
        feed(&c); c.kind = GZ_CHAIN_TIP_SYNCED; feed(&c);
        TIP = t;
        NRES = 0;
    }
    nx(); nx();
    CHECK_EQ(standing(0).confirmed, 2); CHECK_EQ(has(0), 0);
    while (TIP < E0 - 1) nx();
    nxs(6);
    CHECK_EQ(has(0), CHAN_OWN);
    sound();
}

/* HH-39g: the host's commitment, or the member's own, on the channel output before E, unconfirmed or mined, at the leaver
 * or at its sibling under the same node: b to that member, whole channels to the rest, and no end below E. */
static void hh_leave_commit(int who, uint64_t b, int mined, int gone)
{
    tx_t *c;
    members(last_start(2) - 6);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nxs(2);
    CI = who; gz_xe_set_owed(&X, b); CI = 0;
    c = commit(who, b, mined ? 500 : 0);
    if (!mined) MARKET = 1;                             /* it pays nothing, so nobody mines it */
    nxs(4);
    CHECK_EQ(c->height != 0, mined);
    CHECK_EQ(how_ended(who), 0);
    if (gone) { evict(c); COMMIT_B[who] = 0; }
    while (TIP < E0 - 1) nx();
    nxs(7);
    for (int m = 0; m < 4; m++) {
        uint64_t want = m >= 2 ? TREE_OWN : m == who && mined && !gone ? b : CHAN_OWN;
        CHECK_EQ(has(m), want);
        CHECK_EQ(how_ended(m), m == who && mined && !gone ? GZ_XE_END_FORCED_BY_HOST : GZ_XE_END_PAID_AT_END_DATE);
    }
    sound();
}

/* HH-39h: begun on a tip that was never true, by the person, the gate or a deadline: at the true height the person's exit
 * waits for E or is asked for again; the gate's and the deadline's go by the path when it is far from E. */
static void hh_leave_false_tip(uint8_t why, uint32_t truth)
{
    int path = truth + 3u * L_A < E0;
    members(E0 + 5);
    RATE = 100;
    LEAVERS = 1;
    DROP = 1;
    hear_m();
    CI = 0; CHECK(X.started);
    DROP = 0;
    TIP = truth; FORK++;
    hear_m(); nxs(2);
    CHECK(standing(0).waits && !standing(0).leaving);   /* mutant xsl-leaving-waits-end */
    /* mutant xsl-waits-end-off */
    CHECK_EQ(NPU ? steps_sent(0, 0) : 0, 0);            /* it began by itself at E: it waits */
    /* within its path's length of E, two steps, the gate's and a deadline's are refused: the exit begun at E waits for it */
    CHECK_EQ(leave_as(0, why), TIP + 2u * L_A >= E0 && why != GZ_XE_WHY_USER ? GZ_XE_REFUSED_NEAR_END : 0);
    CHECK_EQ(steps_sent(0, 1), TIP + 3u * L_A < E0 ? 1 : 0);
    while (TIP < E0 - 1) nx();
    nxs(7);
    CHECK_EQ(has(0), path ? CHAN_OWN : DIST_OWN);
    for (int m = 1; m < 4; m++) CHECK(has(m) >= CHAN_OWN);
    sound();
}

/* HH-39i: with coins: each step at the estimate, never above the cap; the fee is another coin's, never a sibling's. A
 * step of its own still unmined at E is outbid by the payout as the wallet's own, also after a start. */
static void hh_leave_coins(int again)
{
    size_t k;
    uint64_t most = 0;
    members(last_start(2) - 2);
    COINS = 1;
    for (CI = 0; CI < 4; CI++) restart();
    RATE = 8000; MARKET = 9000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    for (k = 0; k < NPU; k++) CHECK(!PU[k].tree || PU[k].child_fee >= 8u * 300u);
    /* started again and again in one block (or back at one height by reorganisations): each start sends the step, with a
     * child it never sent before (the model found the fourth one silent) */
    for (int again2 = 0; again2 < 24; again2++) {
        size_t n = NPU;
        CI = 0; restart(); hear();
        /* mutant xsl-fresh-three, xsl-resume-sends */
        CHECK(NPU == n + 1 || (again2 >= 7 && NPU == n + 2));     /* past the 8 it remembers, its own oldest looks foreign */
        if (NPU > n) CHECK_EQ(PU[NPU - 1].own, 1);
        /* mutant xsl-fresh-eight: with all 8 remembered the ninth is new too */
        for (size_t q = 0; again2 < 8 && NPU > n && q < n; q++) CHECK(memcmp(PU[q].child, PU[n].child, 32) != 0);
        for (size_t q = n; q < NPU; q++) if (PU[q].child_fee - PU[0].child_fee > most) most = PU[q].child_fee - PU[0].child_fee;
    }
    /* what it can cost (D-solo4c-13): 8 sat, and once a block the relay increment on the child's 153 vB, when its own oldest
     * child is taken for a stranger's; however often it is started */
    CHECK_EQ(most, 8 + 153);
    RATE = 9000; nx();                                  /* one block behind the market */
    CHECK_EQ(standing(0).confirmed, 0);
    RATE = 9500; nx(); CHECK_EQ(standing(0).confirmed, 1);
    MARKET = 40000;
    while (TIP < E0 - 1) nx();
    if (again) { CI = 0; restart(); }
    RATE = 45000;
    nx();
    /* mutant xsl-own-fee-child, xsl-own-fee-load */
    CI = 0; CHECK_EQ(gz_xe_solo_state(&X, pay_on(1))->live, 0); CHECK_EQ(gz_xe_solo_state(&X, pay_on(1))->n_own, 1);
    to_the_end();
    for (int m = 0; m < 4; m++) CHECK(has(m) + child_paid(m) + 1u >= CHAN_OWN);
}

/* The report of every watch of member 0 at the block it already knows, and what it does. */
static void look_again(void)
{
    CI = 0;
    for (size_t i = 0; i < NW; i++) if (W[i].used && !W[i].fresh) report(&W[i]);
    results();
}

/* HH-39j: what is and is not the wallet's own at E and before it. An attacker evicts the step's child: the wallet sees
 * it on the anchor and answers in the same block, above it. The market falls and rises again: the dear package it sent
 * first is still its own at E. A stranger's package cheaper than its own step is a stranger's all the same. */
static void hh_leave_own(void)
{
    uint8_t op[36];
    uint64_t was;
    size_t n;
    tx_t *r, *c;
    members(last_start(2) - 2);
    COINS = 1;
    for (CI = 0; CI < 4; CI++) restart();
    RATE = 8000; MARKET = 20000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    r = tx_by(PLAN.node[0].txid);
    CHECK(r && (c = child_of(r)) != NULL);
    if (!r || (c = child_of(r)) == NULL) return;
    was = c->fee; n = NPU;
    memcpy(op, c->in, 36);
    evict(c);
    other_tx(op, 0, was + 200, 153);
    look_again();
    /* mutant xsl-watch-no-anchor */
    CHECK_EQ(NPU, n + 1); CHECK(PU[NPU - 1].child_fee >= was + 153);
    evict(child_of(r));                                 /* and takes its own child back (replacement cycling) */
    nx();
    RATE = 3000; nxs(2);
    r = tx_by(PLAN.node[0].txid); CHECK(r && !r->height && r->fee + 3u * 300u < pkg_fee(r));
    while (TIP < E0 - 1) nx();
    RATE = 45000;
    nx();
    /* mutant xsl-own-fee-lower */
    CI = 0; CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->live, 0); CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->n_own, 1);
    to_the_end();
    for (int m = 0; m < 4; m++) CHECK(has(m) + child_paid(m) + 1u >= DIST_OWN);

    members(last_start(2) - 1);
    RATE = 100; MARKET = 60000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    while (TIP < E0 - 1) nx();
    memcpy(op, tx_by(PLAN.node[0].txid)->in, 36);
    n = tx_by(PLAN.node[0].txid)->fee + 240u;
    other_tx(op, 1000, n - 1u, 1000);
    RATE = 12000;                                       /* where the payout's own child would replace it */
    mine(); CI = 0; step();
    /* mutant xsl-own-step-other: a contest the person is told of, not a step of its own */
    CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->live, 1); CHECK(logs("exit_payout_held ") >= 1);
}

/* ---- HH-39k: the host's recovery (exit_hostrec.h) and a member that leaves, on the one chain ------------------- */

static size_t m_tx(const uint8_t in[36], uint32_t seq, uint32_t lock, const uint64_t *v, const uint8_t (*sc)[34], size_t n,
                   uint8_t *tx, uint8_t txid[32]);

static gz_xhr_plan_t HPLAN;
static struct {
    gz_xhr_t x;
    uint8_t rec[GZ_XHR_RECORD_MAX];                     /* the host's disk: the record, and each channel's stop */
    size_t rec_len;
    uint8_t stopped[NM];
    uint8_t tx[NM][320], txid[NM][32];                  /* its latest commitment of each channel: b to the member */
    size_t len[NM];
    uint64_t b[NM], local[NM];
    gz_xhr_spend_t in[GZ_TREE_MAX_NODES], out[NM];
    gz_xhr_chan_t ch[NM];
    gz_xhr_view_t view;
    uint32_t started[NM], told[NM], lost[NM], sends[NM], steps;   /* what came out; lost: a loss on record, not withdrawn */
    int again;                                          /* every round from the disk alone */
} HO;

static void host_chan_op(uint32_t m, uint8_t op[36])
{
    op36(TREE.node[TREE.leaf_state[m]].txid, TREE.chan_vout[m], op);
}

/* The host with its plan of the same tree and a commitment of every channel that pays the member b; told long ago. */
static void host_on(uint32_t wind_down, const uint64_t b[NM])
{
    static uint8_t buf[GZ_PAYOUT_TX_MAX];
    static const uint8_t host_scr[34] = { 0x51, 0x20, 0x48, 0x4f };
    gz_xf_consts_t k;
    memset(&HO, 0, sizeof HO);
    gz_xf_consts_signet(&k, 0);
    CHECK_EQ(gz_xhr_plan(SCOPE, &TREE, (const uint8_t(*)[64])SIGS, &PS, (const uint8_t(*)[34])SCR, buf, sizeof buf, wind_down, &k,
                         verify_any, NULL, &HPLAN), GZ_XHR_OK);
    CHECK_EQ(gz_xhr_init(&HO.x, &HPLAN), GZ_XHR_OK);
    for (uint32_t m = 0; m < NM; m++) {
        uint64_t v[2];
        uint8_t sc[2][34], op[36];
        HO.b[m] = b[m];
        HO.local[m] = HPLAN.seat[m].capacity - b[m] - GZ_TREE_ANCHOR_SAT - 13u;
        v[0] = HO.local[m]; v[1] = b[m];
        memcpy(sc[0], host_scr, 34); memcpy(sc[1], SCR[m], 34);
        host_chan_op(m, op);
        HO.len[m] = m_tx(op, 1, 0, v, (const uint8_t(*)[34])sc, 2, HO.tx[m], HO.txid[m]);
        memcpy(COMMIT[m], HO.txid[m], 32);
        COMMIT_B[m] = b[m];
        CI = (int)m; gz_xe_set_owed(&X, b[m]); CI = 0;
    }
}

/* The source's own count of a spend buried at `height`, cut where the host's watch ends (exit_hostrec.h,
 * gz_xhr_spend_t.conf): the engine judges depth by it, never by the tip less a height. */
static uint32_t host_conf(uint32_t height)
{
    uint32_t n = TIP >= height ? TIP - height + 1u : 0u;
    return n > GZ_XHR_FINAL_DEPTH ? GZ_XHR_FINAL_DEPTH : n;
}

static void host_view(void)
{
    uint8_t op[36];
    const tx_t *s;
    memset(&HO.view, 0, sizeof HO.view);
    memset(HO.in, 0, sizeof HO.in);
    memset(HO.out, 0, sizeof HO.out);
    memset(HO.ch, 0, sizeof HO.ch);
    HO.view.synced = 1;
    HO.view.tip = HO.view.t_dl = TIP;
    HO.view.funding_height = E0 - 5000u;
    HO.view.estimate = RATE;
    for (uint32_t i = 0; i < TREE.n_nodes; i++) {
        op36(TREE.node[i].spent_txid, TREE.node[i].spent_vout, op);
        if ((s = spender(op)) != NULL && s->height) {
            HO.in[i].height = s->height; HO.in[i].conf = host_conf(s->height); memcpy(HO.in[i].txid, s->txid, 32);
        }
    }
    for (uint32_t m = 0; m < NM; m++) {
        gz_xhr_chan_t *c = &HO.ch[m];
        host_chan_op(m, op);
        if ((s = spender(op)) != NULL && s->height) {
            HO.out[m].height = s->height; HO.out[m].conf = host_conf(s->height); memcpy(HO.out[m].txid, s->txid, 32);
        }
        c->present = c->may_publish = 1;
        c->stopped = HO.stopped[m];
        memcpy(c->own_txid, HO.txid[m], 32);
        c->tx = HO.tx[m]; c->len = HO.len[m];
        c->local_delay = 144; c->local_value = HO.local[m];
        c->balance = HO.b[m];
    }
    HO.view.in = HO.in; HO.view.out = HO.out; HO.view.chan = HO.ch;
}

/* A transaction of the host's into the mempool, with the keyless child or alone: 1 it is there. */
static int host_offer(const gz_xhr_act_t *a)
{
    tx_t t, *old;
    uint64_t v;
    uint8_t cls;
    if (a->child_len) return offer(a->tx, a->len, a->child, a->child_len, &cls);
    if (!parse(a->tx, a->len, NULL, &t)) abort();
    if (tx_by(t.txid)) return 1;
    if (out_at(t.in, &v) <= 0 || !final_at(&t, TIP + 1)) return 0;
    if ((old = spender(t.in)) != NULL) {
        if (old->height || t.fee < pkg_fee(old) + t.vs || t.fee * pkg_vs(old) <= pkg_fee(old) * t.vs) return 0;
        evict(old);
    }
    add_tx(&t);
    return 1;
}

/* One round of the host at this tip: everything it asks for is done, the record saved before anything is sent. */
static void host_round(void)
{
    gz_xhr_act_t a;
    static gz_xhr_t disk;
    if (HO.again) CHECK_EQ(HO.rec_len ? gz_xhr_restore(&HO.x, &HPLAN, HO.rec, HO.rec_len) : gz_xhr_init(&HO.x, &HPLAN), GZ_XHR_OK);
    host_view();
    gz_xhr_round(&HO.x);
    for (int n = 0; gz_xhr_next(&HO.x, &HO.view, &a) != GZ_XHR_NONE; n++) {
        if (n > 200) abort();
        switch (a.kind) {
        case GZ_XHR_SAVE:
            HO.rec_len = gz_xhr_encode(&HO.x, HO.rec, sizeof HO.rec);
            CHECK(HO.rec_len != 0);
            gz_xhr_saved(&HO.x);
            break;
        case GZ_XHR_NOTICE: HO.told[a.member] = TIP; break;
        case GZ_XHR_STOP: HO.stopped[a.member] = HO.ch[a.member].stopped = 1; break;
        case GZ_XHR_SEND:
            CHECK_EQ(gz_xhr_restore(&disk, &HPLAN, HO.rec, HO.rec_len), GZ_XHR_OK);
            if (a.node < 0) {
                CHECK(disk.m[a.member].chosen && HO.stopped[a.member] && memcmp(a.txid, HO.txid[a.member], 32) == 0);
                HO.sends[a.member]++;
            } else {
                CHECK(disk.m[a.member].started_at != 0);
                HO.steps++;
            }
            (void)host_offer(&a);
            break;
        case GZ_XHR_LOSS: HO.lost[a.member] = 1; break;
        case GZ_XHR_LOSS_VOID: HO.lost[a.member] = 0; break;
        default: break;
        }
    }
    for (uint32_t m = 0; m < NM; m++)
        if (HO.x.m[m].started_at && !HO.started[m]) HO.started[m] = TIP;
}

static gz_xhr_where_t host_where(uint32_t m)
{
    gz_xhr_where_t w;
    host_view();
    CHECK(gz_xhr_where(&HO.x, &HO.view, m, &w));
    return w;
}

/* A block; the wallets hear of it, then the host, or the host first. `again`: the leaver's program starts from its
 * journal at every block as well. */
static void nxh(int host_first, int again)
{
    mine();
    if (host_first) host_round();
    if (again) { CI = 0; restart(); }
    hear_m();
    if (!host_first) host_round();
}

/* What the two leave at E and after: who was forced has its balance from the host's commitment, which is buried, and the
 * host's part of that channel is in the output only the host can spend; nobody else is touched. */
static void forced_end(unsigned forced, const uint64_t b[NM], uint64_t rest01, uint64_t rest23)
{
    while (TIP < E0 + 7) { mine(); hear_m(); host_round(); }
    for (uint32_t m = 0; m < NM; m++) {
        gz_xhr_where_t w = host_where(m);
        const tx_t *c = tx_by(HO.txid[m]);
        if (forced >> m & 1) {
            CHECK(c && c->height && c->height < E0); CHECK_EQ(c ? c->outv[1] : 0u, b[m]);
            CHECK_EQ(has((int)m), b[m]); CHECK_EQ(how_ended((int)m), GZ_XE_END_FORCED_BY_HOST);
            CHECK_EQ(w.place, GZ_XHR_AT_LOCAL); CHECK_EQ(w.value, HPLAN.seat[m].capacity - b[m] - 253u);
            CHECK_EQ(HO.lost[m], 0);
            /* by the source's own count, as the engine reads depth: buried, and not yet settled (144 deep) */
            CHECK(c && HO.out[m].conf == TIP - c->height + 1u && HO.out[m].conf < GZ_XHR_FINAL_DEPTH); CHECK_EQ(w.final, 0);
        } else {
            CHECK(!c || !c->height); CHECK_EQ(HO.sends[m], 0);
            uint64_t rest = m < 2 ? rest01 : rest23, h = has((int)m);
            CHECK(h == rest || (rest == DIST_OWN && h + 1u == rest));   /* the distribution's odd satoshi */
            CHECK(how_ended((int)m) != GZ_XE_END_FORCED_BY_HOST);
            CHECK_EQ(w.place, GZ_XHR_AT_PAYOUT); CHECK_EQ(HO.lost[m], 1);
        }
    }
    CHECK_EQ(logs("unexplained"), 0);
    sound();
}

static const uint64_t FORCE_B[NM] = { 40000, 90000, 330, 15000 };

/* The leaver first. The host is told in time and then off until `wake`, past its last start for a path that is all
 * missing (E - 28 at depth 2). The leaver's own steps are on chain by then and count as done: the last start for the
 * leaver and the member beside it is E - 16, with the root alone E - 22. Without the leaver the same host starts nothing. */
static void hh_leave_forced_late(uint32_t wake, int leaver, int host_first, int again)
{
    unsigned want = wake <= (leaver ? E0 - 22 : E0 - 28) ? 15u : leaver && wake <= E0 - 16 ? 3u : 0u;
    uint32_t keep;
    members(E0 - 34);
    RATE = 100;
    hear_m();
    host_on(E0 - 28, FORCE_B);
    HO.again = again;
    keep = TIP; TIP = E0 - 400; host_round(); TIP = keep;      /* the notice, with its lead, long before */
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(HO.told[m], E0 - 400);
    if (leaver) CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), 0);
    while (TIP < wake) { mine(); if (again) { CI = 0; restart(); } hear_m(); }
    CHECK_EQ(on_chain(PLAN.node[1].txid), leaver); CHECK_EQ(HO.steps, 0);
    if (leaver) CHECK(standing(0).waits && !standing(0).leaving);
    host_view();
    /* the leaver's steps move the host's last start: both of its own path, and the root of the others' */
    CHECK_EQ(gz_xhr_force_by(&HO.x, &HO.view, 0), leaver ? E0 - 16 : E0 - 28);
    CHECK_EQ(gz_xhr_force_by(&HO.x, &HO.view, 1), leaver ? E0 - 16 : E0 - 28);
    CHECK_EQ(gz_xhr_force_by(&HO.x, &HO.view, 2), leaver ? E0 - 22 : E0 - 28);
    host_round();
    for (uint32_t m = 0; m < NM; m++) {
        CHECK_EQ(HO.started[m], want >> m & 1 ? wake : 0u); CHECK_EQ(HO.lost[m], !(want >> m & 1)); CHECK_EQ(HO.stopped[m], want >> m & 1);
    }
    while (TIP < E0 - 1) {
        nxh(host_first, again);
        /* forced or not, the leaver's exit does not end below E, and it sends no step again */
        CHECK_EQ(how_ended(0), 0); CHECK_EQ(steps_sent(0, 1), 0);
    }
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(HO.started[m], want >> m & 1 ? wake : 0u);
    /* a wallet that starts again sends the step under way once more before it hears of its block */
    CHECK_EQ(steps_sent(0, 0), leaver ? again ? 4 : 2 : 0); CHECK_EQ(steps_sent(1, 0) + steps_sent(2, 0) + steps_sent(3, 0), 0);
    forced_end(want, FORCE_B, leaver ? CHAN_OWN : DIST_OWN, !leaver ? DIST_OWN : TREE_OWN);
}

/* The host first: its window opens at E_wd = E - 40 and it starts for everybody. The member leaves `after` blocks into it,
 * by the person, a failed gate or a deadline: the steps on chain are the host's and its own, the same bytes, and when the
 * host's commitment is buried its exit ends as forced by the host, with exactly b. `cut`: its program dies after that save
 * of the exit and starts from the journal. */
static void hh_leave_forced_first(uint32_t after, uint8_t why, int host_first, int again, int cut)
{
    members(E0 - 42);
    RATE = 100;
    hear_m();
    host_on(E0 - 40, FORCE_B);
    HO.again = again;
    TIP = E0 - 400; host_round(); TIP = E0 - 42;
    nxh(host_first, again);
    CHECK_EQ(HO.started[0], 0);                         /* a block before the wind-down ends: nothing */
    for (uint32_t k = 0; k <= after; k++) nxh(host_first, again);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(HO.started[m], E0 - 40);
    CUT = cut;
    CHECK_EQ(leave_as(0, why), 0);
    while (TIP < E0 - 30) nxh(host_first, again);
    CHECK_EQ(CUT, 0);                                   /* it did die there */
    /* every commitment is in the block after its node, and the leaver's wallet sent the steps that were still missing
     * when it began, and no other (each once more if it starts again at every block) */
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(on_chain(HO.txid[m]) ? tx_by(HO.txid[m])->height : 0u, E0 - 37);
    if (!cut) CHECK_EQ(steps_sent(0, 0), (again ? 2u : 1u) * (after == 0 ? 2u : after == 1 ? 1u : 0u));
    CHECK_EQ(steps_sent(1, 0) + steps_sent(2, 0) + steps_sent(3, 0), 0);
    CHECK_EQ(how_ended(0), 0);
    forced_end(15u, FORCE_B, 0, 0);
}

static void hh_leave_forced(void)
{
    for (int k = 0; k < 4; k++) {
        hh_leave_forced_late(E0 - 28, 0, k & 1, k >> 1);          /* in time without anybody's help */
        for (uint32_t wake = E0 - 27; wake <= E0 - 15; wake++) {
            hh_leave_forced_late(wake, 1, k & 1, k >> 1);
            hh_leave_forced_late(wake, 0, k & 1, k >> 1);
        }
        for (uint32_t after = 0; after < 4; after++) {
            hh_leave_forced_first(after, GZ_XE_WHY_USER, k & 1, k >> 1, 0);
            hh_leave_forced_first(after, GZ_XE_WHY_GATE_FAILED, k & 1, k >> 1, 0);
            hh_leave_forced_first(after, GZ_XE_WHY_DEADLINE, k & 1, k >> 1, 0);
        }
        for (int cut = 1; cut <= 4; cut++) hh_leave_forced_first((uint32_t)k >> 1, GZ_XE_WHY_USER, k & 1, 0, cut);
    }
}

static void hh_leave(void)
{
    hh_leave_own();
    test_step_late();
    test_leave_quiet(last_start(2), GZ_XE_WHY_USER);
    test_leave_too_late();
    for (int done = 0; done < 2; done++) 
        for (int again = 0; again < 2; again++) { hh_leave_fees(done, 3000, again); hh_leave_fees(done, 20000, again); }
    hh_leave_pinned();
    for (int k = 0; k < 4; k++) hh_leave_low_pin(k & 1, k >> 1);
    hh_leave_unheard();
    hh_leave_two();
    for (int done = 0; done < 3; done++) { hh_leave_locked(done, 0); hh_leave_locked(done, 1); }
    for (uint32_t at = last_start(2); at <= last_start(2) + 4; at++)
        for (uint32_t back = 1; back <= 4 && back < at - (last_start(2) - 1) + 2u; back++)
            for (int k = 0; k < 4; k++) hh_leave_reorg(at, back, k & 1, k >> 1);
    for (uint32_t at = E0; at <= E0 + 2; at++)
        for (uint32_t back = 1; back <= 4; back++)
            for (int k = 0; k < 4; k++) hh_leave_reorg(at, back, k & 1, k >> 1);
    hh_leave_sources();
    for (int who = 0; who < 2; who++)
        for (int k = 0; k < 4; k++) hh_leave_commit(who, 40000 + 50000u * (unsigned)who, k & 1, k >> 1);
    for (uint32_t t = 0; t < 4; t++) {
        static const uint32_t truth[4] = { E0 - 60, E0 - 25, E0 - 15, E0 - 3 };
        hh_leave_false_tip(GZ_XE_WHY_USER, truth[t]);
        hh_leave_false_tip(GZ_XE_WHY_GATE_FAILED, truth[t]);
        hh_leave_false_tip(GZ_XE_WHY_DEADLINE, truth[t]);
    }
    hh_leave_coins(0);
    hh_leave_coins(1);
    hh_leave_forced();
}

/* ---- the model: random trees of depth 1 to 8, built here and not by the product's builder --------------------- */

/* What the model knows of the tree by itself: each member's way down, and what it is owed at each level. */
typedef struct { uint8_t tx[GZ_XE_MAX_SIGNED]; size_t len; uint8_t txid[32]; int parent; uint32_t vout, n_out; uint64_t in; } mnode_t;
static mnode_t MN[4 * 9];
static int N_MN;
static struct { int depth, node[9]; uint32_t vout; uint64_t owed[10]; } MM[NCX];

static uint8_t M_TAG;
static unsigned N_HELD;                                 /* the holds of that kind the worlds met */

/* A signed transaction spending `in`: the outputs' values and scripts, then the anchor. */
static size_t m_tx(const uint8_t in[36], uint32_t seq, uint32_t lock, const uint64_t *v, const uint8_t (*sc)[34], size_t n,
                   uint8_t *tx, uint8_t txid[32])
{
    static uint8_t bare[8192];
    size_t k = 0, bl;
    int wit;
    tx[k++] = 3; memset(tx + k, 0, 3); k += 3;
    tx[k++] = 0; tx[k++] = 1; tx[k++] = 1;
    memcpy(tx + k, in, 36); k += 36;
    tx[k++] = 0;
    for (int i = 0; i < 4; i++) tx[k++] = (uint8_t)(seq >> (8 * i));
    tx[k++] = (uint8_t)(n + 1);
    for (size_t o = 0; o < n; o++) {
        for (int i = 0; i < 8; i++) tx[k++] = (uint8_t)(v[o] >> (8 * i));
        tx[k++] = 34; memcpy(tx + k, sc[o], 34); k += 34;
    }
    tx[k++] = 240; memset(tx + k, 0, 7); k += 7;
    tx[k++] = 4; tx[k++] = 0x51; tx[k++] = 2; tx[k++] = 0x4e; tx[k++] = 0x73;
    tx[k++] = 1; tx[k++] = 64; memset(tx + k, 7, 64); k += 64;
    for (int i = 0; i < 4; i++) tx[k++] = (uint8_t)(lock >> (8 * i));
    if (!gz_xe_strip_witness(tx, k, bare, sizeof bare, &bl, &wit)) abort();
    gz_tx_txid(bare, bl, txid);
    return k;
}

/* The held payout of member m on output `op` worth `in`, shared by the group `g`. */
static void m_payout(int m, uint8_t kind, const uint8_t txid[32], uint32_t vout, uint64_t in, const int *g, int ng)
{
    gz_xe_held_payout_t *h = &CX[m].held.p[CX[m].held.n++];
    uint8_t op[36], sc[NCX][34];
    uint64_t v[NCX], fee = kind == GZ_PAYOUT_CHANNEL ? 13 : 26, each = (in - 240 - fee) / (unsigned)ng;
    memset(h, 0, sizeof *h);
    for (int i = 0; i < ng; i++) {
        v[i] = each + (i == 0 ? (in - 240 - fee) % (unsigned)ng : 0);
        memcpy(sc[i], SCR[g[i]], 34);
        if (g[i] == m) { h->own_index = (uint16_t)i; h->own_amount = v[i]; }
    }
    h->kind = kind;
    memcpy(h->spent.txid, txid, 32); h->spent.vout = vout;
    op36(txid, vout, op);
    h->len = (uint16_t)m_tx(op, kind == GZ_PAYOUT_DISTRIBUTION ? GZ_PAYOUT_DIST_NSEQUENCE : 1, E0, v, (const uint8_t(*)[34])sc,
                            (size_t)ng, h->tx, h->txid);
    gz_xe_anchor_child(h->txid, (uint32_t)ng, h->child);
}

typedef struct { int g[NCX], ng, kid[NCX], n_kid, first[NCX]; uint64_t in; } mshape_t;
static mshape_t MS[4 * 9];
static int N_MS;

/* The shape, from the bottom up: a node over the group, its value what its outputs, its fee and its anchor need. */
static int m_shape(const int *g, int ng, int level, int depth)
{
    int me = N_MS++, at = 0;
    mshape_t *s = &MS[me];
    memset(s, 0, sizeof *s);
    memcpy(s->g, g, (size_t)ng * sizeof *g);
    s->ng = ng;
    s->in = 240 + 17;
    if (level == depth || rnd(9) == 0) {                /* the last on these paths: a channel for each */
        s->in += 100253u * (unsigned)ng;
        return me;
    }
    while (at < ng) {
        int n = 1 + (int)rnd((uint32_t)(ng - at));
        s->first[s->n_kid] = at;
        s->kid[s->n_kid] = m_shape(g + at, n, level + 1, depth);
        s->in += MS[s->kid[s->n_kid]].in;
        s->n_kid++;
        at += n;
    }
    return me;
}

static void m_node(int shape, int parent, uint32_t vout, const uint8_t op_txid[32], int level)
{
    const mshape_t *s = &MS[shape];
    mnode_t *n = &MN[N_MN];
    int me = N_MN++, outs = s->n_kid ? s->n_kid : s->ng;
    uint8_t op[36], sc[NCX][34];
    uint64_t v[NCX];
    n->parent = parent; n->vout = vout; n->in = s->in; n->n_out = (uint32_t)outs + 1u;
    for (int i = 0; i < outs; i++) {
        v[i] = s->n_kid ? MS[s->kid[i]].in : 100253u;
        sc[i][0] = 0x51; sc[i][1] = 0x20;
        memset(sc[i] + 2, 0x60 + i, 32); sc[i][5] = (uint8_t)me; sc[i][6] = M_TAG;
    }
    op36(op_txid, vout, op);
    n->len = m_tx(op, 1, 0, v, (const uint8_t(*)[34])sc, (size_t)outs, n->tx, n->txid);
    for (int i = 0; i < s->ng; i++) {
        int m = s->g[i];
        MM[m].node[level] = me;
        m_payout(m, level == 0 ? GZ_PAYOUT_DISTRIBUTION : GZ_PAYOUT_TREE, op_txid, vout, s->in, s->g, s->ng);
        MM[m].owed[level] = CX[m].held.p[CX[m].held.n - 1].own_amount;
        if (s->n_kid) continue;
        MM[m].depth = level + 1;
        MM[m].vout = (uint32_t)i;
        m_payout(m, GZ_PAYOUT_CHANNEL, n->txid, (uint32_t)i, 100253u, &m, 1);
        MM[m].owed[level + 1] = CX[m].held.p[CX[m].held.n - 1].own_amount;
    }
    for (int i = 0; i < s->n_kid; i++) m_node(s->kid[i], me, (uint32_t)i, n->txid, level + 1);
}

/* A random tree of `depth` levels at most, four members in it, each with its wallet. */
static void m_world(uint32_t tip, int depth)
{
    static const int all[NCX] = { 0, 1, 2, 3 };
    static gz_xe_plan_t base;
    world(0, tip);
    base = PLAN;
    NJ = JU = 0; BATCH = 0;
    SPLIT = 1; NM_ON = NCX; N_MN = N_MS = 0;
    memset(COMMIT_B, 0, sizeof COMMIT_B);
    memset(MM, 0, sizeof MM);
    M_TAG++;
    base.funding.txid[9] ^= M_TAG;
    for (int m = 0; m < NCX; m++) { memset(&CX[m].held, 0, sizeof CX[m].held); CX[m].me = (uint32_t)m; }
    m_node(m_shape(all, NCX, 0, depth - 1), -1, base.funding.vout, base.funding.txid, 0);
    for (int m = 0; m < NCX; m++) {
        gz_xe_plan_t *p = &CX[m].plan;
        *p = base;
        p->member = (uint32_t)m;
        p->n_nodes = p->n_steps = (uint16_t)MM[m].depth;
        p->chan_vout = (uint8_t)MM[m].vout;
        for (int k = 0; k < MM[m].depth; k++) {
            const mnode_t *n = &MN[MM[m].node[k]];
            p->node[k] = base.node[0];
            memcpy(p->node[k].txid, n->txid, 32);
            p->node[k].parent = k ? (uint16_t)(k - 1) : base.node[0].parent;
            p->node[k].parent_vout = (uint8_t)n->vout;
            p->node[k].depth = (uint8_t)k;
            p->node[k].n_out = (uint8_t)n->n_out;
            p->node[k].in_amount = n->in;
            p->node[k].chan_amount = k == MM[m].depth - 1 ? 100253u : 0;
            p->step[k].node = (uint16_t)k;
            p->step[k].len = (uint16_t)n->len;
            memcpy(p->step[k].tx, n->tx, n->len);
        }
        memcpy(CX[m].held.scope, CX[0].scope, 32);
        CX[m].held.funding = base.funding;
        CX[m].held.end_height = E0;
        CX[m].held.member = (uint32_t)m;
        CX[m].tree.n_nodes = (uint32_t)N_MN;
        for (int k = 0; k < N_MN; k++) memcpy(CX[m].tree.node[k].txid, MN[k].txid, 32);
        add_wallet((uint32_t)m);
    }
}

/* The model's own reading of the chain for member m: the first output on its way down that no tree transaction has taken
 * in a block. */
static int m_level(int m)
{
    int k = 0;
    while (k < MM[m].depth && on_chain(MN[MM[m].node[k]].txid)) k++;
    return k;
}

/* `high`: the highest tip so far. The chain never goes back over a payout B deep: an end is final there (D-solo4b-23). */
static void m_trouble(uint32_t high)
{
    int m = (int)rnd(NCX), k = m_level(m);
    uint8_t op[36];
    RATE = rnd(5) ? 200 + rnd(rnd(3) ? 4000 : 40000) : 0;
    MARKET = rnd(3) ? rnd(rnd(3) ? 1200 : 40000) : 0;
    LOCKED = rnd(6) == 0; DROP = rnd(7) == 0; MUTE = rnd(6) == 0 ? (int)rnd(3) : 0; LIAR = rnd(8) == 0 ? 1 : 0;
    LATE = rnd(8) == 0; FAKE_ON = rnd(12) == 0; FAKE_OP = PLAN.funding;
    if (rnd(6) == 0) CUT = 1 + (int)rnd(4);
    CI = m;
    if (rnd(12) == 0 && k < MM[m].depth) host_node((size_t)k, 200 + rnd(20000));        /* the host, or any sibling */
    if (rnd(10) == 0 && k == MM[m].depth) {
        op36(PLAN.node[k - 1].txid, PLAN.chan_vout, op);
        if (!spender(op) || !spender(op)->height) commit(m, 1000 + rnd(99000), rnd(6000));
    }
    if (rnd(9) == 0) restart();
    CI = 0;
    if (rnd(8) == 0 && k < MM[m].depth) {               /* a pin: another child on the step under way, dearer or not */
        tx_t *r = tx_by(MN[MM[m].node[k]].txid), *c = r && !r->height ? child_of(r) : NULL;
        uint8_t anchor[36];
        if (r) op36(r->txid, r->n_out - 1, anchor);
        if (c && memcmp(c->in, anchor, 36) == 0) {      /* the anchor alone is anybody's to spend */
            uint64_t was = c->fee;
            memcpy(op, c->in, 36);
            evict(c);
            other_tx(op, 0, was ? was - 1u + rnd(3) * 1000u : 0, 65 + rnd(936));
        }
    }
    if (rnd(5) == 0) {
        uint32_t to = TIP - 1 - rnd(L_B - 1);
        if (to + L_B - 1 >= high) reorg_to(to, (int)rnd(2));
    }
}

/* In every world, for whoever leaves and whoever stays: sound(); a step goes only while the model's own count of blocks
 * says it can end before E, and then at every block; no wallet ends below E; at the end each member has exactly what the
 * model says the first untaken output on its way owes it, less its own child alone, or its commitment's balance. */
static void leave_model(uint64_t seed)
{
    int begun[NCX] = { 0 }, depth;
    uint32_t high = 0;
    RS = seed * 0x9e3779b97f4a7c15ull + 7;
    depth = 1 + (int)rnd(8);
    m_world(E0 - 1 - rnd(12u * (unsigned)depth + 24u), depth);
    COINS = (int)rnd(2);
    RATE = 1000;
    for (int m = 0; m < NCX; m++) if (rnd(2)) { CI = m; gz_xe_set_owed(&X, rnd(100001)); }
    for (CI = 0; CI < NCX; CI++) restart();
    hear_m();
    for (int quiet = 0; quiet < 45;) {
        int calm = TIP > E0 + 6;
        uint32_t t0;
        if (calm) { LATE = DROP = FAKE_ON = LOCKED = LIAR = MUTE = 0; RATE = MARKET = 250; quiet++; }
        else m_trouble(high);
        nx();
        if (TIP > high) high = TIP;
        t0 = TIP;
        for (int m = 0; m < NCX && t0 < E0 && !calm; m++)
            if (!begun[m] && rnd(12) == 0 && !CX[m].x.ended) {
                static const uint8_t why[3] = { GZ_XE_WHY_USER, GZ_XE_WHY_GATE_FAILED, GZ_XE_WHY_DEADLINE };
                const uint8_t y = why[rnd(3)];
                const gz_xe_t *x = &CX[m].x;
                /* nobody confirms a deadline's or the gate's: refused near E, and after a start at E until a tip is whole */
                const int no = y != GZ_XE_WHY_USER && ((x->started && !x->tip_synced) || x->tip + MM[m].depth * L_A >= E0);
                CHECK_EQ(leave_as(m, y), no ? GZ_XE_REFUSED_NEAR_END : 0);
                begun[m] = !no;
            }
        CUT = 0;
        for (size_t i = NPU; i-- > 0 && PU[i].fork == FORK;) {
            int k = 0, m = PU[i].who;
            if (!PU[i].tree) continue;
            while (memcmp(MN[MM[m].node[k]].txid, PU[i].par, 32) != 0) k++;
            CHECK(begun[m]);
            /* mutant xsl-late-too-late */
            CHECK(TIP + (uint32_t)(MM[m].depth - k + 1) * L_A < E0);
        }
        for (int m = 0; m < NCX; m++) {
            int k = m_level(m);
            if (high < E0) CHECK(!CX[m].x.ended);
            if (begun[m] && !LATE && !FAKE_ON && k < MM[m].depth && TIP + (uint32_t)(MM[m].depth - k + 1) * L_A < E0)
                CHECK(sent_now(m, (size_t)k) >= 1);
            /* from E a tree transaction left on the output whose payout is due is a hold the person is told of: whoever
             * sent it, and whatever child it carries; mutant xsl-own-step-hidden */
            if (TIP >= E0 && k < MM[m].depth && RATE && !(LATE || DROP || FAKE_ON || LOCKED || LIAR || MUTE) && !CX[m].x.ended) {
                const tx_t *s = tx_by(MN[MM[m].node[k]].txid);
                if (s && s->live && !s->height) { CHECK_EQ(gz_xe_solo_state(&CX[m].x, k)->live, 1); N_HELD++; }
            }
        }
    }
    sound();
    for (int m = 0; m < NCX; m++) {
        int k = m_level(m);
        uint64_t v = has(m), c = child_paid(m);
        const tx_t *h = COMMIT_B[m] ? tx_by(COMMIT[m]) : NULL;
        CHECK(CX[m].x.ended);
        if (h && h->height) { CHECK_EQ(k, MM[m].depth); CHECK_EQ(v, COMMIT_B[m]); continue; }
        CHECK_EQ(v + c, MM[m].owed[k]);
        CHECK(v + c >= CHAN_OWN); CHECK(c <= GZ_FC_DEFAULT_SAT);
        CHECK_EQ(how_ended(m), k == 0 ? GZ_XE_END_DISTRIBUTION : GZ_XE_END_PAID_AT_END_DATE);
    }
    CX[0].built = 0;                                    /* the next world builds T1-4 again */
}
#endif

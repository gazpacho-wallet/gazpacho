/* The solo tree's end-date walk in the exit engine (solo-4 part 2a; spec/exit.md 6.4a; SOLO-TREE.md 6, its pull
 * request). `hostile` runs the suite's HH-34 alone (docs/design-2026-12/THREAT-MODEL-2.md 5.2), `model` the random
 * worlds alone, no argument everything. What is asserted in every world (sound): no transaction of the path is ever
 * sent, nothing goes below E, and no child before the save that holds its exit_spend and its txid in payout_hold. */
#include "solo_walk_world.h"

#define DIST_OWN 100380u
#define TREE_OWN 100253u
#define CHAN_OWN 100000u
#define O_DIST_10 3614u                                 /* o(10 sat/vB) on the distribution: 10 x (253 + 111) - 26 */

static int ended(uint8_t how)
{
    uint8_t h = 0;
    return gz_xe_has_ended(&X, &h) && h == how;
}

/* ---- the plan, the held set and the switch --------------------------------------- */

static void test_switch(void)
{
    static gz_xe_plan_t p2;
    static gz_xe_held_t h2;
    static uint8_t buf[60000];
    static gz_xe_solo_t other;
    gz_xe_tree_in_t in;
    int ref = 0;
    size_t n;
    world(0, E0 - 10);
    CHECK_EQ(PLAN.n_nodes, 2); CHECK_EQ(HELD.n, 3); CHECK_EQ(HELD.leaf_len, 0);
    CHECK_EQ(HELD.p[pay_on(0)].own_amount, DIST_OWN);
    CHECK_EQ(HELD.p[pay_on(1)].own_amount, TREE_OWN);
    CHECK_EQ(HELD.p[pay_on(2)].own_amount, CHAN_OWN);
    /* the switch: once, and before a plan */
    CHECK(gz_xe_solo_on(&X, &other, NULL, NULL, NULL) == GZ_ERR_ARGUMENT);
    /* without it: the plan refused, the saved one another build's, and nothing of it held */
    engine_on(0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK);
    /* mutant xsw-on */
    CHECK_EQ(ref, GZ_XE_REFUSED_SOLO); CHECK_EQ(L.count, 0);
    /* mutant xsw-held-strict */
    CHECK(gz_xe_set_payouts(&X, &HELD, &L, &ref) == GZ_ERR_ARGUMENT);
    /* mutant xsw-load-off, xsw-field-lost */
    CHECK(load_all() == GZ_ERR_VERSION); CHECK(!X.have_plan);
    CHECK((n = gz_xe_held_encode(&HELD, buf, sizeof buf)) > 0);
    CHECK(!gz_xe_held_decode(buf, n, &h2));             /* a set with no leaf transaction: only the switched engine reads it */
    /* it starts by itself at E, and not before */
    restart(); hear(); next();
    /* mutant xsw-below-e */
    CHECK(!X.started); CHECK_EQ(NPU, 0);
    /* the plan function: only for a caller that says solo, with d2, and its own member */
    in = tree_in(); in.solo = 0;
    CHECK(gz_xe_plan_member(&in, 0, MEM[0], &p2) == GZ_XE_PLAN_NOT_OURS);
    in = tree_in(); in.d2 = 0; in.has_channel = 0;
    CHECK(gz_xe_plan_member(&in, 0, MEM[0], &p2) == GZ_XE_PLAN_ARGUMENT);
    in = tree_in();
    CHECK(gz_xe_plan_member(&in, 0, MEM[1], &p2) == GZ_XE_PLAN_NOT_OURS);
    /* a tree of another form, one whose recorded slot is no channel, and one whose last node does not hold the member */
    {
        static gz_tree_t bent;
        for (int k = 0; k < 4; k++) {
            uint16_t at = TREE.leaf_state[0];
            bent = TREE;
            if (k == 1) bent.leaf_form = 0;
            if (k == 2) bent.chan_vout[0] = bent.node[at].n_out - 1u;
            if (k == 3) bent.node[at].first = 1;
            in = tree_in(); in.tree = &bent;
            /* mutant xsw-make-form, xsw-make-kind, xsw-make-range */
            CHECK_EQ(gz_xe_plan_member(&in, 0, MEM[0], &p2), k == 0 ? GZ_XE_PLAN_OK : GZ_XE_PLAN_NOT_OURS);
        }
    }
    /* a leaf signature for a tree that has no leaf transaction */
    /* mutant xsw-make-leaf-sig */
    CHECK(gz_xe_held_make(SCOPE, &TREE, &PS, (const uint8_t(*)[34])SCR, 0, (const uint8_t(*)[64])PSIGS, PSIGS[0], verify_any,
                          NULL, &h2) == GZ_XE_HELD_ARGUMENT);
    /* a set with a spare payout and no leaf transaction */
    h2 = HELD;
    h2.p[pay_on(1)].kind = GZ_PAYOUT_SPARE;
    CHECK((n = gz_xe_held_encode(&h2, buf, sizeof buf)) > 0);
    {
        gz_record_t r;
        gz_batch_id_t at;
        memset(&at, 0, sizeof at); at.incarnation = 1; at.sequence = 1;
        r.type = GZ_XE_REC_PAYOUTS_HELD; r.bytes.data = buf; r.bytes.len = n;
        /* mutant xsw-held-spare */
        CHECK(engine_on(1) == GZ_OK); CHECK(gz_xe_load(&X, &r, at) == GZ_ERR_CORRUPT);
    }
    /* a plan naming another output, another amount, or the anchor as the channel; a node of another kind, or with a lock */
    for (int k = 0; k < 6; k++) {
        CHECK(engine_on(1) == GZ_OK);
        p2 = PLAN;
        if (k == 0) p2.chan_vout ^= 1u;
        if (k == 1) p2.node[1].chan_amount++;
        if (k == 3) p2.node[0].kind = GZ_NODE_LEAF_KICKOFF;
        if (k == 4) p2.node[1].kind = GZ_NODE_LEAF_STATE;
        if (k == 5) p2.node[1].cltv = E0;
        if (k == 2) p2.chan_vout = (uint8_t)(p2.node[1].n_out - 1u);
        gz_action_list_reset(&L);
        if (k == 0) {                                   /* its sibling's channel: a plan, but not these payouts' */
            CHECK(gz_xe_set_plan(&X, &p2, &L, &ref) == GZ_OK && ref == 0);
            /* mutant xsw-place-vout */
            CHECK(gz_xe_set_payouts(&X, &HELD, &L, &ref) == GZ_OK); CHECK_EQ(ref, GZ_XE_REFUSED_PAYOUTS);
        } else {
            /* mutant xsw-plan-kind, xsw-plan-amount */
            CHECK(gz_xe_set_plan(&X, &p2, &L, &ref) == GZ_ERR_ARGUMENT);
        }
    }
    /* the payouts of an attempt handed in beside the plan (gz_xe_use_payouts, d2-open.md 6.4): its sibling's under the
     * same transaction, then the same under the member's own number. Neither is this path's, so no plan is taken with
     * them and no exit starts: the sibling's output is never this member's to pay out */
    CHECK(gz_xe_held_make(SCOPE, &TREE, &PS, (const uint8_t(*)[34])SCR, 1, (const uint8_t(*)[64])PSIGS, NULL, verify_any,
                          NULL, &h2) == GZ_XE_HELD_OK);
    CHECK(TREE.leaf_state[0] == TREE.leaf_state[1] && TREE.chan_vout[0] != TREE.chan_vout[1]);
    CHECK(gz_xe_payouts_fit(&X, &PLAN, &HELD));
    for (int k = 0; k < 2; k++) {
        if (k) h2.member = 0;
        CHECK(engine_on(1) == GZ_OK);
        gz_action_list_reset(&L);
        CHECK(!gz_xe_payouts_fit(&X, &PLAN, &h2));
        CHECK(gz_xe_use_payouts(&X, &h2) == 1);
        CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK);
        /* mutant xsw-place-vout */
        CHECK_EQ(ref, GZ_XE_REFUSED_PAYOUTS); CHECK(!X.have_plan && !X.started); CHECK_EQ(L.count, 0);
    }
}

/* ---- the quiet end date ------------------------------------------------------------ */

static void test_quiet_at_e(uint32_t rate, uint64_t fee)
{
    size_t d, nj;
    gz_bytes_t s;
    world(0, E0 - 1);
    d = pay_on(0);
    RATE = rate;
    step();
    CHECK_EQ(NPU, 0); CHECK(!X.started);
    nj = NJ;
    next();
    /* mutant xsw-e-plus-1, xsw-twice-a-block */
    CHECK_EQ(TIP, E0); CHECK_EQ(NPU, 1); CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[0].child_fee, fee);
    CHECK(X.started && X.reason == GZ_XE_WHY_PAYOUT);
    if (fee) {
        /* started; then ONE save: the step, the payout's spend, the child's, payout_hold */
        /* mutant xsw-no-hold-save */
        CHECK_EQ(NJ - nj, 5); CHECK_EQ(J[NJ - 1].type, GZ_XSO_REC_HOLD);
        /* mutant xsw-hold-own-save, xsw-child-own-save */
        for (size_t k = nj + 1; k < NJ; k++) CHECK_EQ(J[k].batch, J[NJ - 1].batch);
        CHECK(J[nj].batch != J[NJ - 1].batch);
        CHECK(jlast(GZ_XE_REC_SPEND, 2, GZ_XE_SPEND_BUMP, &s) != 0);
        CHECK_EQ(ju64(s, 6), DIST_OWN - fee); CHECK_EQ(ju64(s, 10), GZ_FC_DEFAULT_SAT);
        /* mutant xsw-fee-not-whole */
        CHECK_EQ(ju64(s, 8), HELD.n ? gz_xe_solo_state(&X, d)->po.fee + fee : 0);
        CHECK_EQ(gz_xe_solo_state(&X, d)->h, fee);
    } else {
        CHECK_EQ(jcount(GZ_XSO_REC_HOLD), 0);           /* no child, no contest: no record */
    }
    CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_SENT);
    next(); CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_CONFIRMED);
    next(); next();
    /* mutant xsw-end-shallow-paid */
    CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_BURIED);
    /* mutant xsw-end-how-dist */
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(got(), DIST_OWN - fee); CHECK_EQ(NPU, 1);
    CHECK_EQ(logs("exit_payout_held"), 0);
    sound();
}

/* ---- HH-34: the dangers, one by one --------------------------------------- */

/* HH-34a: every push lost, or refused, for 20 blocks: one push a block, the same bytes, and the wait before a raise. */
static void hh_dropped(void)
{
    size_t d;
    world(0, E0);
    d = pay_on(0);
    DROP = 1;
    step();
    for (int k = 0; k < 20; k++) {
        next();
        synced_again();
        CHECK_EQ(pushes_now(d), 1);
        CHECK(memcmp(PU[NPU - 1].child, PU[0].child, 32) == 0);
    }
    CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 1);
    DROP = 0;
    RATE = 20000;                                       /* the market moves: one raise, not before 3 blocks */
    next();
    CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 2); CHECK(PU[NPU - 1].child_fee > O_DIST_10); CHECK_EQ(pushes_now(d), 1);
    RATE = 40000;
    MARKET = 100000;                                    /* and nothing is mined: refused or pending, still once a block */
    next(); CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 2);
    next(); CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 2);
    next(); CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 3); CHECK_EQ(pushes_now(d), 1);
    MARKET = 0;
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(got(), DIST_OWN - PU[NPU - 1].child_fee);
    CHECK_EQ(logs("exit_payout_held"), 0);              /* its own children are no conflict */
    /* refused at every block: pushed at every block, so nothing says it is held back */
    world(0, E0);
    MARKET = 400000;
    {
        uint8_t op[36];
        op36(PLAN.funding.txid, PLAN.funding.vout, op);
        other_tx(op, 1000, 900000, 200);
    }
    step();
    /* mutant xsw-stranger-ends */
    for (int k = 0; k < 20; k++) { next(); CHECK_EQ(pushes_now(d), 1); }
    /* mutant xsw-backoff */
    CHECK_EQ(logs("exit_step_held_back"), 0);
    sound();
}

/* HH-34b: the chain goes back below E, with the payout pending and with it confirmed. */
static void hh_reorg(int confirmed)
{
    size_t d, n, h;
    world(0, E0);
    d = pay_on(0);
    step();
    if (confirmed) { next(); CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_CONFIRMED); }
    h = gz_xe_solo_state(&X, d)->n_own;
    reorg_to(E0 - 3, 0);
    n = NPU;
    step(); next(); next();
    CHECK_EQ(TIP, E0 - 1); CHECK_EQ(NPU, n);            /* nothing below E, of any kind */
    /* mutant xsw-resume-steps */
    restart(); hear(); CHECK_EQ(NPU, n);                /* nor from a start there */
    next();
    CHECK_EQ(NPU, n + 1); CHECK_EQ(pushes_now(d), 1);   /* and at E again, the same child */
    CHECK_EQ(PU[NPU - 1].child_fee, O_DIST_10); CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, h);
    /* mutant xsw-state-kept */
    CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_SENT);
    next();
    reorg_to(TIP - 1, 0); mine(); step();               /* another block at the same height, without it */
    CHECK_EQ(pushes_now(d), 1);
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(got(), DIST_OWN - O_DIST_10);
    sound();
}

/* Another block at the height of the last one, the payout in neither and still waiting: it is a new block, so the
 * payout's turn comes again in it, as in any block. One block only by its height would be the same block twice. */
static void hh_same_height(int keep)
{
    size_t d;
    world(0, E0);
    d = pay_on(0);
    MARKET = 60000;                                     /* no block takes the payout as it is */
    step();
    CHECK_EQ(pushes_now(d), 1); CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_SENT);
    reorg_to(TIP - 1, keep); mine(); step();
    CHECK_EQ(TIP, E0); CHECK(!X.ended);
    /* mutant xsw-block-by-height */
    CHECK_EQ(pushes_now(d), 1);
    MARKET = 0;
    next(); next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION));
    sound();
}

/* HH-34c: the program dies right after its k-th save, for every k, in a run with a raise, a hold and a level down.
 * The journal then says what a run without a stop says: the same children, H, one alert. */
static uint64_t run_c(int cut, int always, uint32_t *n_own, size_t *held, size_t *resolved, uint64_t *saves)
{
    size_t d, c;
    world(0, E0);
    d = pay_on(0);
    c = pay_on(1);
    CUT = cut;
    MARKET = 60000;
    step();
#define STEP_C() do { if (always && CUT == 0) CUT = 1; next(); } while (0)
    STEP_C(); RATE = 20000; STEP_C(); STEP_C(); STEP_C();
    host_node(0, 12000);                                /* below the market: a competitor for three blocks */
    STEP_C(); STEP_C(); STEP_C();
    MARKET = 0;
    for (int k = 0; k < 6; k++) STEP_C();
    *n_own = gz_xe_solo_state(&X, c)->n_own * 100 + gz_xe_solo_state(&X, d)->n_own;
    *held = logs("exit_payout_held");
    *resolved = logs("exit_payout_hold_resolved");
    *saves = BATCH;
    CHECK(ended(GZ_XE_END_PAID_AT_END_DATE));
    sound();
    return got();
}

static void hh_restart(void)
{
    uint32_t own0, own;
    size_t h0, r0, h, r;
    uint64_t s0, s, g0 = run_c(0, 0, &own0, &h0, &r0, &s0);
    CHECK_EQ(own0, 102);                                /* two children of the distribution, one of the tree payout */
    /* mutant xsw-passed-open */
    CHECK_EQ(h0, 1); CHECK_EQ(r0, 1); CHECK(s0 > 8);
    for (int k = 1; k <= (int)s0; k++) {
        uint64_t g = run_c(k, 0, &own, &h, &r, &s);
        CHECK_EQ(g, g0); CHECK_EQ(own, own0);
        /* mutant xsw-load-hold-live */
        CHECK(h <= 1); CHECK(r <= 1);                   /* never alerted twice (the line itself can die with the program) */
    }
    CHECK_EQ(run_c(1, 1, &own, &h, &r, &s), g0);        /* and stopped after the first save of every block */
    CHECK_EQ(own, own0); CHECK(h <= 1);
}

/* HH-34d: a source that is late, one that lies about a path output, and one that forgot an old spend. */
static void hh_source(void)
{
    size_t d, t, c;
    world(0, E0);
    d = pay_on(0); t = pay_on(1); c = pay_on(2);
    step();
    CHECK_EQ(NPU, 1);
    /* late: a mempool spend is asked about again after 6 blocks, and no answer comes */
    MARKET = 90000;
    for (int k = 0; k < 5; k++) next();
    LATE = 1;
    /* mutant xsw-late-silent, xsw-late-twice */
    for (int k = 0; k < 6; k++) { next(); synced_again(); CHECK(pushes_now(d) <= 1); if (k > 1) CHECK_EQ(pushes_now(d), 1); }
    CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 1);        /* nothing decided meanwhile */
    /* mutant xsw-race-every-payout */
    restart(); hear(); CHECK_EQ(PU[NPU - 1].child_fee, O_DIST_10);                  /* no race above the channel */
    LATE = 0; MARKET = 0;
    answer();
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION));
    sound();
    /* a lie: the funding output spent by a transaction nobody knows, six deep: said once, pushed on, paid */
    world(0, E0);
    FAKE_OP = PLAN.funding; FAKE_ON = 1;
    for (int k = 0; k < 8; k++) { if (k) next(); else step(); CHECK_EQ(pushes_now(d), 1); CHECK(!X.ended); }
    /* mutant xsw-stranger-repeats */
    CHECK_EQ(logs("unexplained_spend"), 1);
    FAKE_ON = 0;
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION));
    sound();
    /* a stranger's transaction really in the chain: said once, when it is B deep and not before */
    world(0, E0);
    {
        uint8_t op[36];
        op36(PLAN.funding.txid, PLAN.funding.vout, op);
        other_tx(op, 1000, 90000, 200);
    }
    /* mutant xsw-stranger-shallow */
    next(); CHECK_EQ(logs("unexplained_spend"), 0);
    next(); CHECK_EQ(logs("unexplained_spend"), 0);
    next(); CHECK_EQ(logs("unexplained_spend"), 1);
    next(); CHECK_EQ(logs("unexplained_spend"), 1); CHECK(!X.ended); CHECK_EQ(pushes_now(d), 1);
    /* late at the very start: the first answer, whenever it comes, starts it */
    world(0, E0);
    LATE = 1;
    step(); next(); next(); CHECK_EQ(NPU, 0);
    CHECK_EQ(logs("exit_payout_source_late"), 0);
    for (int k = 0; k < 9; k++) next();
    /* mutant xsw-late-unsaid, xsw-late-repeats */
    CHECK_EQ(NPU, 0); CHECK_EQ(logs("exit_payout_source_late"), 1);                 /* not in silence, and said once */
    LATE = 0; answer(); CHECK_EQ(pushes_now(d), 1);
    /* late since a height far above the chain's, which the source said and took back: said by the chain's own blocks */
    world(0, E0 + 600);
    LATE = 1;
    step(); next();
    CHECK(X.started && NPU == 0);
    TIP = E0; FORK++;
    step(); next(); next(); CHECK_EQ(logs("exit_payout_source_late"), 0);
    /* mutant xsw-late-false-tip */
    next(); CHECK_EQ(logs("exit_payout_source_late"), 1);
    LATE = 0; answer(); CHECK_EQ(pushes_now(d), 1);
    sound();
    /* one watch lower on the path unanswered: the distribution needs the funding output's alone */
    world(0, E0);
    MUM_ON = 1; memcpy(MUM_OP.txid, PLAN.node[0].txid, 32); MUM_OP.vout = PLAN.node[1].parent_vout;
    MARKET = 90000;
    /* mutant xsw-late-lower */
    step(); CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[NPU - 1].child_fee, O_DIST_10);
    next(); CHECK_EQ(pushes_now(d), 1);
    host_node(0, 900000); next(); next();               /* the root confirms: now that watch decides, and nothing goes */
    CHECK_EQ(pushes_now(t), 0); CHECK_EQ(pushes_now(c), 0);
    MUM_ON = 0; answer(); results(); CHECK_EQ(pushes_now(t), 1);
    sound();
    /* the host published the path long ago: its spends are deeper than the view follows */
    for (int who = 0; who < 3; who++) {
        world(0, E0 - 2000);
        host_node(0, 5000); mine();
        host_node(1, 5000); mine();
        TIP = E0 - 1;
        N_DEEP = 2;
        DEEP_OP[0] = PLAN.funding;
        memcpy(DEEP_OP[1].txid, PLAN.node[0].txid, 32); DEEP_OP[1].vout = PLAN.node[1].parent_vout;
        if (who == 1) N_DEEP = 1;                       /* only the first */
        if (who == 2) {                                 /* the lower one was in fact taken by the tree payout, by a sibling */
            tx_t *n1 = tx_by(PLAN.node[1].txid), x;
            evict(n1);
            CHECK(parse(HELD.p[t].tx, HELD.p[t].len, NULL, &x));
            add_tx(&x)->height = E0 - 100;
        }
        step(); next();
        if (who == 2) {
            CHECK_EQ(NPU, 0); CHECK(ended(GZ_XE_END_PAID_AT_END_DATE)); CHECK_EQ(got(), TREE_OWN);
            continue;
        }
        CHECK_EQ(NPU, 1); CHECK_EQ(pushes_now(c), 1);
        next(); next(); next();
        CHECK(ended(GZ_XE_END_PAID_AT_END_DATE)); CHECK_EQ(got(), CHAN_OWN - PU[0].child_fee);
        sound();
    }
}

/* The payout's block is gone and the source says "synced" without telling so: the depth is the one it told, never one
 * counted from its tip over the old height. The walk goes on, and pays when the source tells the truth again. */
static void hh_stale_depth(void)
{
    size_t d;
    world(0, E0);
    d = pay_on(0);
    MARKET = 300; RATE = 300;
    step(); next();
    CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_CONFIRMED);
    reorg_to(TIP - 1, 0);
    LATE = 1;
    /* mutant xsw-depth-counted */
    for (int i = 0; i < 6; i++) { next(); CHECK(!X.ended); }
    CHECK_EQ(got(), 0);                                 /* the chain does not have it */
    LATE = 0;
    for (int i = 0; i < 6 && !X.ended; i++) next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION));
    CHECK(got() > 0);
    sound();
}

/* The same where the output's watch failed and the payout's own txid answers; and an ended walk watches nothing. */
static void hh_stale_txid(void)
{
    world(0, E0);
    step(); next();
    N_DEEP = 1; DEEP_OP[0] = PLAN.funding;
    restart(); hear();
    CHECK_EQ(gz_xe_payout_state(&X, pay_on(0)), GZ_XE_ST_CONFIRMED); CHECK(!X.ended);
    reorg_to(TIP - 1, 0);
    LATE = 1;
    /* mutant xsw-depth-counted-deep */
    for (int i = 0; i < 6; i++) { next(); CHECK(!X.ended); }
    LATE = 0;
    world(0, E0);
    step(); next();
    N_DEEP = 1; DEEP_OP[0] = PLAN.funding;
    restart(); hear(); next(); CHECK(!X.ended); CHECK(watches() > 0);
    next();
    /* mutant xsw-unwatch */
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(watches(), 0);
    sound();
}

/* HH-34e: servers that lie: one alone changes nothing; two that make up a host commitment never keep the payout back. */
static void hh_servers(void)
{
    size_t d;
    world(0, E0);
    d = pay_on(0);
    LIAR = 1;
    step();
    CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[0].child_fee, O_DIST_10);               /* the second highest estimate */
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(logs("exit_payout_held "), 0);
    CHECK_EQ(logs("exit_payout_hold_unconfirmed"), 1);
    /* at the channel: servers 1 and 2 name a commitment that pays b nearly everything */
    world(0, E0 - 2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    gz_xe_set_owed(&X, 99000);
    LIAR = 2; MARKET = 90000;
    step();
    /* mutant xsw-asked-unmarked, xsw-late-same-block */
    for (int k = 0; k < 9; k++) { next(); CHECK_EQ(pushes_now(pay_on(2)), 1); CHECK_EQ(PU[NPU - 1].own, 0); }
    MARKET = 0;
    next(); next(); next();
    CHECK(ended(GZ_XE_END_PAID_AT_END_DATE)); CHECK_EQ(got(), CHAN_OWN);
    CHECK_EQ(logs("exit_payout_yield"), 1);
    /* the same with a child of the member's already out: from then on the anchor's */
    world(0, E0 - 2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    gz_xe_set_owed(&X, 99000);
    MARKET = 90000;
    step(); CHECK_EQ(PU[NPU - 1].own, 1);
    LIAR = 2;
    /* mutant xsw-plain-ignored */
    next(); CHECK_EQ(pushes_now(pay_on(2)), 1); CHECK_EQ(PU[NPU - 1].own, 0);
    /* fewer than two answers: the anchor alone */
    world(0, E0);
    MUTE = 2;
    step(); CHECK_EQ(NPU, 1); CHECK_EQ(PU[0].own, 0); CHECK_EQ(N_BUMP, 0);
    sound();
}

/* HH-34f: fees far above the plan: never above the limit, the payout pushed on, paid when they fall. */
static void hh_fees(void)
{
    size_t d;
    uint64_t l;
    world(0, E0);
    d = pay_on(0);
    RATE = 200000; MARKET = 200000;
    step();
    l = PU[0].child_fee;
    CHECK_EQ(l, GZ_FC_DEFAULT_SAT - 26u);               /* Normal's limit, the payout's own fee within the cap too */
    for (int k = 0; k < 30; k++) { next(); CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[NPU - 1].child_fee, l); }
    RATE = MARKET = 5000;                               /* below what it holds: pushed again as it is, never cheaper */
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(got(), DIST_OWN - l);
    sound();
    /* the absolute cap: over it no child at all, asked once for that fee, and the payout goes with its anchor */
    world(0, E0);
    gz_xe_set_fee_cap(&X, 500);
    step(); next();
    /* mutant xsw-rest-silent */
    CHECK_EQ(PU[0].child_fee, 474); CHECK_EQ(logs("exit_payout_ask"), 1);          /* what the cap leaves, and one ask */
    /* no room under it at all: the anchor's child */
    world(0, E0);
    gz_xe_set_fee_cap(&X, 26);
    /* mutant xsw-rest-again */
    step(); CHECK_EQ(PU[0].own, 0); CHECK_EQ(N_BUMP, 0); CHECK_EQ(logs("exit_payout_ask"), 1);
    /* every preset sends a child at 40 sat/vB; the person is asked once for what the cap keeps back */
    for (uint8_t p = 0; p < 4; p++) {
        static const uint64_t fee[4] = { 9974, 5000, 9974, 9974 };
        world(0, E0 - 1);
        SETTING.preset = p;
        restart();
        RATE = 40000; MARKET = 400000;
        next(); CHECK_EQ(PU[NPU - 1].child_fee, fee[p]); CHECK_EQ(pushes_now(d), 1);
        /* mutant xsw-rest-normal */
        CHECK_EQ(logs("exit_payout_ask"), p == GZ_XSO_OFF || p == GZ_XSO_HIGH ? 1 : 0);
        for (int k = 0; k < 10; k++) { RATE += 700; next(); CHECK_EQ(PU[NPU - 1].child_fee, fee[p]); }
        /* mutant xsw-rest-twice */
        CHECK_EQ(logs("exit_payout_ask"), p == GZ_XSO_OFF || p == GZ_XSO_HIGH ? 1 : 0);   /* once, whatever the estimate does */
    }
    SETTING.preset = GZ_XSO_NORMAL;
    /* locked: the anchor alone, H never raised by a child that was not signed; unlocked, a child after the wait */
    world(0, E0);
    LOCKED = 1; MARKET = 8000;
    /* mutant xsw-unsigned-h */
    step(); CHECK_EQ(PU[0].own, 0); CHECK_EQ(gz_xe_solo_state(&X, d)->h, 0); CHECK_EQ(jcount(GZ_XSO_REC_HOLD), 0);
    next(); LOCKED = 0;
    next(); CHECK_EQ(PU[NPU - 1].own, 0);
    /* mutant xsw-anchor-occupant */
    next(); CHECK_EQ(PU[NPU - 1].child_fee, O_DIST_10);
    sound();
}

/* HH-34g: the host brings an old kickoff at the end date. */
static void hh_kickoff(void)
{
    size_t d, t, c;
    world(0, E0);
    d = pay_on(0); t = pay_on(1); c = pay_on(2);
    host_node(0, 90000);                                /* pinned high in every mempool before the member's push */
    MARKET = 60000;
    step();
    CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[0].own, 0); /* a hold: no automatic bid against it */
    CHECK_EQ(logs("exit_payout_held "), 1);
    /* mutant xsw-decided-hold-unsaved */
    restart(); hear(); CHECK_EQ(logs("exit_payout_held "), 1);                      /* saved: not said again by a start */
    next();                                             /* it confirms: one level down, in that very block */
    CHECK_EQ(pushes_now(t), 1); CHECK_EQ(pushes_now(d), 0);
    CHECK_EQ(logs("exit_payout_hold_resolved"), 1);
    host_node(1, 90000);
    next();
    CHECK_EQ(pushes_now(c), 1);
    /* the first kickoff leaves the chain again: the distribution is due once more, its own child too */
    reorg_to(E0, 0);
    MARKET = 90000;
    next();
    CHECK_EQ(pushes_now(d), 1);
    for (int k = 0; k < 4; k++) next();
    /* mutant xsw-done-kept */
    CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[NPU - 1].own, 1);
    MARKET = 0;
    next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK(got() >= DIST_OWN - DIST_OWN / 10);
    sound();
}

/* HH-34h: one tree payout, two members: the sibling's child sits on it. */
static void hh_shared(uint64_t sib_fee, int expect_hold)
{
    size_t t;
    uint32_t sib = 1;
    uint8_t raw[256], cls;
    size_t n;
    tx_t *p;
    world(0, E0 - 1);
    t = pay_on(1);
    host_node(0, 5000); mine();
    CHECK(HELD.p[t].own_index == 0);
    n = make_child(sib, HELD.p[t].txid, 1, TREE_OWN, sib_fee, raw);
    CHECK(offer(HELD.p[t].tx, HELD.p[t].len, raw, n, &cls));
    MARKET = 9000;
    step(); next();
    CHECK_EQ(logs("exit_payout_held "), (size_t)expect_hold);
    CHECK_EQ(pushes_now(t) + (X.pst[t].state >= GZ_XE_ST_CONFIRMED), 1);
    CHECK_EQ(gz_xe_solo_state(&X, t)->h, 0);            /* never an automatic child against it */
    if (expect_hold) {
        gz_xso_preview_t pv;
        int code;
        CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK); CHECK(pv.possible);
        gz_action_list_reset(&L);
        CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, SCOPE, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_OK);
        run_list(); results();
        next();
        CHECK_EQ(got(), TREE_OWN - pv.y);
    } else {
        CHECK_EQ(got(), TREE_OWN);                      /* the sibling paid: the member's whole output */
    }
    p = tx_by(HELD.p[t].txid);
    CHECK(p && p->height && p->outv[1] == TREE_OWN);    /* and the sibling's is whole in it either way */
    next(); next(); next();
    CHECK(ended(GZ_XE_END_PAID_AT_END_DATE));
    sound();
}

/* HH-34i: the race at the channel output: the balance is b in both outcomes, and the bid is for the penalty only. */
static void hh_race(uint64_t b, int told, uint64_t most)
{
    size_t c;
    uint8_t op[36];
    tx_t *hc;
    world(0, E0 - 2);
    c = pay_on(2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    if (told) gz_xe_set_owed(&X, b);
    op36(PLAN.node[1].txid, PLAN.chan_vout, op);
    hc = other_tx(op, b, 30000, 200);
    MARKET = 400000;
    step();
    CHECK_EQ(pushes_now(c), 1);
    CHECK(PU[NPU - 1].child_fee <= most);
    for (int k = 0; k < 6; k++) { next(); CHECK_EQ(pushes_now(c), 1); CHECK(PU[NPU - 1].child_fee <= most); }
    hc->height = ++TIP; FORK++;
    /* mutant xsw-end-shallow-host */
    step(); CHECK(!X.ended); next(); CHECK(!X.ended); next();
    CHECK(ended(GZ_XE_END_HOST_AFTER_END));             /* it won: the member has b by the commitment */
    sound();
    /* the same in the block of the end date itself: the host forced the channel out */
    world(0, E0 - 2);
    host_node(0, 5000); mine(); host_node(1, 5000); TIP++; FORK++;
    tx_by(PLAN.node[1].txid)->height = E0 - 1;
    TIP = E0;
    other_tx(op, b, 30000, 200)->height = E0;
    step(); next(); next();
    /* mutant xsw-end-how-host */
    CHECK(ended(GZ_XE_END_FORCED_BY_HOST)); CHECK_EQ(NPU, 0);
}

/* HH-34j: a child signed and held before the race began. It is not pushed into the race above the cap: the member would
 * end with less than the commitment pays. The first push is lost (or reached other mempools), then the commitment comes. */
static void dear_world(uint32_t rate, uint64_t b)
{
    world(0, E0 - 2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    if (b) gz_xe_set_owed(&X, b);
    RATE = rate; MARKET = 400000; DROP = 1;
    step(); CHECK_EQ(pushes_now(pay_on(2)), 1); CHECK_EQ(PU[NPU - 1].own, 1);
    DROP = 0; RATE = 3000;
}

/* A commitment deeper than the view follows: no height is known, and it is not said to be from before E. */
static void hh_unknown_height(void)
{
    uint8_t op[36];
    world(0, E0 - 2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    op36(PLAN.node[1].txid, PLAN.chan_vout, op);
    TIP++;
    other_tx(op, 50000, 500, 200)->height = E0 + 1;
    TIP = E0 + 500; FORK++;
    N_DEEP = 1; memcpy(DEEP_OP[0].txid, PLAN.node[1].txid, 32); DEEP_OP[0].vout = PLAN.chan_vout;
    step();
    /* mutant xsw-end-how-unknown */
    CHECK(ended(GZ_XE_END_HOST_AFTER_END)); CHECK_EQ(NPU, 0);
}

static void hh_dear(uint32_t rate, uint64_t held, uint64_t b, int mute)
{
    size_t c;
    uint8_t op[36];
    tx_t *hc;
    dear_world(rate, b);
    c = pay_on(2);
    CHECK_EQ(PU[NPU - 1].child_fee, held);
    op36(PLAN.node[1].txid, PLAN.chan_vout, op);
    hc = other_tx(op, b, 1500, 200);
    MUTE = mute;
    /* mutant xsw-race-held */
    for (int k = 0; k < 5; k++) { next(); CHECK(pushes_now(c) >= 1); CHECK_EQ(chan_most(), 0); }
    /* mutant xsw-race-held-late */
    restart(); hear(); CHECK_EQ(chan_most(), 0);        /* before the watches answer, and after */
    next(); LATE = 1; restart(); hear(); next(); CHECK_EQ(chan_most(), 0); CHECK(pushes_now(c) >= 1);
    LATE = 0; answer(); results(); next(); CHECK_EQ(chan_most(), 0);
    CHECK(tx_by(hc->txid) == hc);                       /* the commitment was never replaced */
    /* it confirms, leaves the chain into the mempools again: still not */
    hc->height = ++TIP; FORK++;
    step(); reorg_to(TIP - 1, 1); step(); CHECK_EQ(chan_most(), 0);
    next(); CHECK_EQ(chan_most(), 0);
    /* and gone altogether: no race, and the child it holds goes again, the same bytes */
    evict(hc);
    for (int k = 0; k < 3; k++) next();
    /* mutant xsw-race-held-always */
    CHECK_EQ(chan_most(), held); CHECK_EQ(pushes_now(c), 1);
    sound();
}

static void hh_dear_more(void)
{
    static const uint8_t rid[16] = { 7 };
    gz_xso_preview_t pv;
    gz_outpoint_t o;
    uint8_t op[36];
    int code;
    /* no race: pushed again after every start and with a late source, the channel's own watch answered */
    dear_world(60000, 99000);
    next(); CHECK_EQ(chan_most(), 9987);
    restart(); hear(); CHECK_EQ(PU[NPU - 1].child_fee, 9987);
    /* a watch above it late, its own answered and clear: the held child still goes */
    MUM_ON = 1; MUM_OP = PLAN.funding;
    restart(); hear();
    /* mutant xsw-race-late-always */
    for (int k = 0; k < 3; k++) { next(); CHECK_EQ(chan_most(), 9987); CHECK_EQ(pushes_now(pay_on(2)), 1); }
    /* the balance told changes: within the penalty the held child goes into the race, above it never */
    dear_world(60000, 90000);
    op36(PLAN.node[1].txid, PLAN.chan_vout, op);
    MUTE = 2;
    other_tx(op, 90000, 50000, 200);
    next(); CHECK_EQ(chan_most(), 9987);
    gz_xe_set_owed(&X, 90014);
    next(); CHECK_EQ(chan_most(), 0);
    gz_xe_set_owed(&X, 90013);
    /* mutant xsw-race-equal-held */
    next(); CHECK_EQ(chan_most(), 9987);
    /* two servers see the commitment, the chain view does not yet */
    dear_world(60000, 99000);
    LIAR = 2;
    /* mutant xsw-race-servers */
    next(); CHECK_EQ(chan_most(), 0); CHECK(!race_seen());
    /* b not told: nothing automatic goes into the race; the person's own choice does, until b says it is too much */
    world(0, E0 - 2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    other_tx(op, 97000, 4000, 200);
    RATE = 5000; MARKET = 400000;
    step(); CHECK_EQ(chan_most(), 0);
    CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_OK);
    DROP = 1; run_list(); results(); DROP = 0;
    /* mutant xsw-race-choice-shut */
    next(); CHECK_EQ(chan_most(), pv.y);
    gz_xe_set_owed(&X, 97000);
    other_tx(op, 97000, 9000, 200);
    /* mutant xsw-race-choice-always */
    next(); CHECK_EQ(chan_most(), 0);
    /* the view alone sees the commitment and the servers an occupant: a choice above the penalty is refused too */
    world(0, E0 - 3);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    gz_xe_set_owed(&X, 99900);
    RATE = 0; MARKET = 400000;
    next(); next();                                     /* pushed with its anchor's child, whose place a stranger's takes */
    {
        const tx_t *p = tx_by(HELD.p[pay_on(2)].txid);
        CHECK(p && child_of(p));
        if (p && child_of(p)) {
            tx_t k = *child_of(p);
            evict(child_of(p));
            k.txid[5] ^= 0x77; k.fee = 500; k.vs = 300;
            add_tx(&k);
        }
    }
    RATE = 9000; DROP = 1;
    memcpy(o.txid, PLAN.node[1].txid, 32); o.vout = PLAN.chan_vout;
    named_only(o); next();
    CHECK(race_seen()); CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK);
    /* mutant xsw-confirm-view */
    CHECK_EQ(pv.contest, GZ_XSO_CONTEST_OCCUPANT); CHECK(pv.y > 100); CHECK(!pv.possible);
    gz_action_list_reset(&L);
    CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_NOT_POSSIBLE);
}

static void test_race_cap(void)
{
    CHECK_EQ(gz_xe_solo_race_cap(100000, 1, 0), 100000);
    /* mutant xsw-race-cap */
    CHECK_EQ(gz_xe_solo_race_cap(100000, 1, 99000), 1000);
    CHECK_EQ(gz_xe_solo_race_cap(100000, 1, 100000), 0);
    /* mutant xsw-race-equal */
    CHECK_EQ(gz_xe_solo_race_cap(100000, 1, 100001), 0);
    /* mutant xsw-race-unknown */
    CHECK_EQ(gz_xe_solo_race_cap(100000, 0, 0), 0);     /* b not known: no bid in the race */
    CHECK_EQ(gz_xe_solo_fit_cap(10000, 26, 10000), 9974);
    CHECK_EQ(gz_xe_solo_fit_cap(9974, 26, 10000), 9974);
    CHECK_EQ(gz_xe_solo_fit_cap(9975, 26, 10000), 9974);
    CHECK_EQ(gz_xe_solo_fit_cap(5000, 26, 10000), 5000);
    /* mutant xsw-fit-above */
    CHECK_EQ(gz_xe_solo_fit_cap(50000, 26, 10000), 9974);    /* above the cap, and none: what the cap leaves (the rest asked) */
    /* mutant xsw-fit-none */
    CHECK_EQ(gz_xe_solo_fit_cap(0, 26, 10000), 9974);
    CHECK_EQ(gz_xe_solo_fit_cap(20, 26, 26), 20);
}

/* The chain view sees the commitment and the servers do not (yet): the automatic child keeps to the race cap. */
static void test_race_view(void)
{
    for (int k = 0; k < 4; k++) {
        static const uint64_t bs[4] = { 99900, 99000, 0, 100000 };
        size_t c;
        gz_outpoint_t o;
        world(0, E0 - 2);
        c = pay_on(2);
        host_node(0, 5000); mine(); host_node(1, 5000); mine();
        if (k != 2) gz_xe_set_owed(&X, bs[k]);
        memcpy(o.txid, PLAN.node[1].txid, 32); o.vout = PLAN.chan_vout;
        LATE = 1; step();                               /* the watches set, the answers held */
        CHECK_EQ(NPU, 0);
        named_only(o);
        LATE = 0; answer(); results();
        /* mutant xsw-mempool-paid, xsw-path-ignored */
        CHECK_EQ(pushes_now(c), 1);
        /* mutant xsw-race-zero-bids, xsw-watch-anchors, xsw-race-off, xsw-race-view */
        CHECK_EQ(PU[NPU - 1].child_fee, k == 0 ? 100 : k == 1 ? 1000 : 0);
        /* mutant xsw-answered-path */
        CHECK_EQ(N_BUMP, k < 2 ? 1 : 0);
        sound();
    }
}

/* The cap is for the race alone: not for the payout above the channel, nor once the wallet's own payout is the one there. */
static void test_race_only(void)
{
    gz_outpoint_t o;
    size_t c;
    world(0, E0 - 1);
    memcpy(o.txid, PLAN.node[1].txid, 32); o.vout = PLAN.chan_vout;
    LATE = 1; step(); next(); named_only(o);
    LATE = 0; answer(); results();
    CHECK_EQ(pushes_now(pay_on(0)), 1); CHECK_EQ(PU[NPU - 1].child_fee, O_DIST_10);
    world(0, E0 - 2);
    c = pay_on(2);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    gz_xe_set_owed(&X, 99900);                          /* a penalty of 100 */
    MARKET = 90000;
    step(); CHECK_EQ(PU[NPU - 1].child_fee, 2337);
    RATE = 20000;
    next(); next(); next();
    /* mutant xsw-race-own */
    CHECK_EQ(gz_xe_solo_state(&X, c)->n_own, 2); CHECK(PU[NPU - 1].child_fee > 2337);
    sound();
}

/* ---- the person's choice (exit_spend what 5) ---------------------------------------------- */

static void test_choice(void)
{
    static const uint8_t rid[16] = { 9, 9, 1 };
    gz_xso_preview_t pv, bad;
    gz_bytes_t s;
    size_t d, nj, np;
    int code;
    world(0, E0);
    d = pay_on(0);
    CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_NOT_HELD);
    host_node(0, 3000);
    MARKET = 50000;
    step();
    CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK); CHECK(pv.has_y && pv.possible);
    np = NPU; nj = NJ;
    gz_action_list_reset(&L);
    CHECK(gz_xe_solo_confirm(&X, &pv, pv.y + 1, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_MISMATCH);
    bad = pv; bad.tip--;
    CHECK(gz_xe_solo_confirm(&X, &bad, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_EXPIRED);
    LOCKED = 1;
    CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_NO_SIGN);
    /* mutant xsw-confirm-kept */
    CHECK_EQ(gz_xe_solo_state(&X, d)->chosen, 0); CHECK_EQ(L.count, 0);     /* nothing changed */
    LOCKED = 0;
    CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_OK);
    run_list(); results();
    CHECK_EQ(NPU, np + 1); CHECK_EQ(NJ, nj + 2); CHECK_EQ(J[nj].batch, J[nj + 1].batch);
    CHECK(jlast(GZ_XE_REC_SPEND, 2, GZ_XE_SPEND_CHOSEN, &s) != 0);
    CHECK_EQ(ju64(s, 10), pv.y); CHECK_EQ(ju64(s, 6), DIST_OWN - pv.y);
    restart(); hear();
    /* mutant xsw-load-hold-ignored */
    CHECK_EQ(PU[NPU - 1].child_fee, pv.y); CHECK_EQ(gz_xe_solo_state(&X, d)->chosen, pv.y);   /* kept over a start */
    next();
    CHECK_EQ(gz_xe_payout_state(&X, d), GZ_XE_ST_SENT);
    MARKET = 0; next(); next(); next();
    CHECK(ended(GZ_XE_END_DISTRIBUTION)); CHECK_EQ(got(), DIST_OWN - pv.y);
    sound();
    /* at the channel, above the host's penalty: not possible, whatever the 25% says */
    world(0, E0 - 2);
    {
        uint8_t op[36];
        host_node(0, 5000); mine(); host_node(1, 5000); mine();
        gz_xe_set_owed(&X, 97000);                      /* the penalty 3,000; the commitment asks more than that */
        op36(PLAN.node[1].txid, PLAN.chan_vout, op);
        other_tx(op, 97000, 4000, 200);
        RATE = 5000;
        MARKET = 90000;
        step();
        /* mutant xsw-preview-race */
        CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK); CHECK(pv.y > 3000 && pv.y <= pv.limit); CHECK(!pv.possible);
        gz_action_list_reset(&L);
        /* mutant xsw-confirm-race */
        CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_NOT_POSSIBLE);
        CHECK_EQ(gz_xe_solo_state(&X, pay_on(2))->chosen, 0); CHECK_EQ(L.count, 0);
        /* b not told: no automatic bid in the race, and the person may still choose */
        world(0, E0 - 2);
        host_node(0, 5000); mine(); host_node(1, 5000); mine();
        other_tx(op, 97000, 4000, 200);
        RATE = 5000;
        MARKET = 90000;
        step(); CHECK_EQ(PU[NPU - 1].own, 0);
        CHECK_EQ(gz_xe_solo_preview(&X, &pv), GZ_XSO_OK); CHECK(pv.possible);
        gz_action_list_reset(&L);
        /* mutant xsw-confirm-shut */
        CHECK(gz_xe_solo_confirm(&X, &pv, pv.y, rid, &L, &code) == GZ_OK); CHECK_EQ(code, GZ_XSO_OK);
        run_list(); results();
        CHECK_EQ(PU[NPU - 1].child_fee, pv.y);
        sound();
    }
}

/* ---- what a start reads back ---------------------------------------------------------------- */

static void test_load(void)
{
    size_t d, k;
    gz_bytes_t s, v;
    world(0, E0);
    d = pay_on(0);
    MARKET = 50000;
    step();
    CHECK((k = (size_t)jlast(GZ_XE_REC_SPEND, 2, GZ_XE_SPEND_BUMP, &s)) != 0 && gz_rec_find(s, 21, &v) == 1);
    /* the child's signature damaged: signed again, the very same transaction */
    JB[(size_t)(v.data - JB) + v.len - 10] ^= 1;
    N_BUMP = 0;
    restart(); hear();
    /* mutant xsw-no-resign, xsw-load-unsigned */
    CHECK_EQ(N_BUMP, 1); CHECK(memcmp(PU[NPU - 1].child, PU[0].child, 32) == 0); CHECK_EQ(PU[NPU - 1].child_fee, O_DIST_10);
    LOCKED = 1;                                         /* and locked: the anchor alone, never another child */
    restart(); hear();
    CHECK_EQ(PU[NPU - 1].own, 0);
    LOCKED = 0;
    JB[(size_t)(v.data - JB) + v.len - 10] ^= 1;
    /* the wallet would now make another child at that fee: never sent, the anchor's goes */
    JB[(size_t)(v.data - JB) + v.len - 10] ^= 1;
    CHILD_SEQ = 0xfc;
    restart(); hear();
    /* mutant xsw-other-child */
    CHECK_EQ(PU[NPU - 1].own, 0); CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 1);
    CHILD_SEQ = 0xfd;
    JB[(size_t)(v.data - JB) + v.len - 10] ^= 1;
    /* the record names another txid than its child's: that child is not taken from it */
    CHECK(gz_rec_find(s, 4, &v) == 1);
    JB[(size_t)(v.data - JB)] ^= 1;
    N_BUMP = 0;
    restart(); hear();
    /* mutant xsw-load-other-child */
    CHECK_EQ(N_BUMP, 1); CHECK(memcmp(PU[NPU - 1].child, PU[0].child, 32) == 0);
    JB[(size_t)(v.data - JB)] ^= 1;
    /* a payout_hold with an H above 25%: refused as corrupt */
    CHECK((k = (size_t)jlast(GZ_XSO_REC_HOLD, 0, 0, &s)) != 0 && gz_rec_find(s, 10, &v) == 1);
    JB[(size_t)(v.data - JB) + 5] = 0xff;
    /* mutant xsw-load-hold-corrupt */
    CHECK(engine_on(1) == GZ_OK); CHECK(load_all() == GZ_ERR_CORRUPT);
    /* a full list of own children: each record carries the whole list, and the newest child is known after a start */
    {
        static gz_xso_state_t full;
        static uint8_t rec[9000];
        uint8_t id[32];
        size_t n;
        world(0, E0);
        MARKET = 100000;
        step();
        full = *gz_xe_solo_state(&X, d);
        memset(id, 0x33, 32);
        for (int k = 0; k < 258; k++) {
            id[0] = (uint8_t)k; id[1] = (uint8_t)(k >> 8);
            CHECK(gz_xso_child_signed(&SOLO.params, &full, id, full.child_fee + 1000));
            CHECK((n = gz_xso_hold_encode(SCOPE, &full, rec, sizeof rec)) > 0);
            journal_add(GZ_XSO_REC_HOLD, rec, n);
        }
        restart();
        CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, GZ_XSO_MAX_OWN);
        /* mutant xsw-load-own-merged */
        CHECK(memcmp(gz_xe_solo_state(&X, d)->own, full.own, sizeof full.own) == 0);
    }
    /* an exit_spend with an unknown even field: refused, an odd one passed over */
    world(0, E0);
    step();
    CHECK(jlast(GZ_XE_REC_SPEND, 2, GZ_XE_SPEND_BUMP, &s) != 0);
    for (uint8_t f = 40; f < 42; f++) {
        static uint8_t rec[2000];
        size_t n = s.len, nj = NJ;
        gz_record_t r;
        gz_batch_id_t at;
        memcpy(rec, s.data, n);
        rec[n++] = f; rec[n++] = 1; rec[n++] = 0;
        CHECK(engine_on(1) == GZ_OK); CHECK(load_all() == GZ_OK); CHECK_EQ(NJ, nj);
        memset(&at, 0, sizeof at); at.incarnation = 1; at.sequence = 9999;
        r.type = GZ_XE_REC_SPEND; r.bytes.data = rec; r.bytes.len = n;
        /* mutant xsw-load-even */
        CHECK(gz_xe_load(&X, &r, at) == (f == 40 ? GZ_ERR_CORRUPT : GZ_OK));
    }
    /* the person's own limits with two tries: a start in every block counts them on */
    world(0, E0 - 1);
    SETTING.preset = GZ_XSO_ADVANCED;
    SETTING.advanced = (gz_xso_limits_t){ 2500, 0, 0, 1, 2 };
    restart();
    MARKET = 400000;
    for (int k = 0; k < 8; k++) { RATE = 4000 + 3000 * (uint32_t)k; next(); restart(); hear(); }
    /* mutant xsw-load-tries */
    CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 2);
    SETTING.preset = GZ_XSO_NORMAL;
    /* the wait before a raise is counted from the last child, over a start too */
    world(0, E0);
    MARKET = 100000;
    step(); RATE = 20000; next(); next(); next();
    CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 2);
    RATE = 40000;
    restart(); hear(); next(); next();
    /* mutant xsw-load-sign-tip */
    CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 2);
    /* mutant xsw-fit-off */
    next(); CHECK_EQ(gz_xe_solo_state(&X, d)->n_own, 3);
}

/* ---- the model: random blocks, reorganisations, restarts, lies ------------------------------------ */

static uint64_t RS;
static uint32_t rnd(uint32_t n)
{
    RS ^= RS << 13; RS ^= RS >> 7; RS ^= RS << 17;
    return (uint32_t)((RS >> 11) % n);
}

/* In every world: sound(); one push of one payout in every block the wallet hears of at or above E with its watches
 * answered, until the member is paid or the channel output went to the host; H within the preset; H and the own
 * children never fewer than before; and after the trouble ends, the member paid at least the least output less the
 * preset's share, or the host's commitment confirmed. */
static void model(uint64_t seed)
{
    uint64_t hmax[8] = { 0 };
    int commit = 0, quiet;
    RS = seed * 0x9e3779b97f4a7c15ull + 1;
    world(rnd(NM), E0 - 1 - rnd(4));
    SETTING.preset = (uint8_t)rnd(4);
    if (rnd(2)) gz_xe_set_owed(&X, rnd(100001));
    for (int b = 0; b < 60 && !X.ended; b++) {
        quiet = b >= 36;                                /* then the trouble ends and fees are low */
        if (quiet) { LATE = DROP = FAKE_ON = LOCKED = LIAR = MUTE = 0; RATE = MARKET = 300; }
        else {
            RATE = rnd(5) ? 300 + rnd(60000) : 0;
            MARKET = rnd(3) ? 300 + rnd(60000) : 0;
            LOCKED = rnd(5) == 0; DROP = rnd(5) == 0; LIAR = rnd(6) == 0 ? 1 : 0; MUTE = rnd(6) == 0 ? (int)rnd(3) : 0;
            FAKE_ON = rnd(8) == 0; FAKE_OP = PLAN.funding;
            LATE = rnd(6) == 0;
            if (rnd(7) == 0) CUT = 1 + (int)rnd(3);
            if (rnd(9) == 0) host_node(0, 200 + rnd(40000));
            if (rnd(9) == 0 && tx_by(PLAN.node[0].txid) && tx_by(PLAN.node[0].txid)->height) host_node(1, 200 + rnd(40000));
            if (rnd(9) == 0 && tx_by(PLAN.node[1].txid) && tx_by(PLAN.node[1].txid)->height) {
                uint8_t op[36];
                op36(PLAN.node[1].txid, PLAN.chan_vout, op);
                if (!spender(op) || !spender(op)->height) { other_tx(op, 50000, 500 + rnd(9000), 200); commit = 1; }
            }
        }
        if (rnd(10) == 0 && !quiet) reorg_to(TIP - rnd(4), (int)rnd(2));
        if (rnd(12) == 0 && !quiet) { restart(); }
        next();
        if (!LATE && TIP >= E0 && !X.ended) {
            size_t n = 0, paid = 0;
            for (size_t j = 0; j < HELD.n; j++) { n += pushes_now(j); paid |= X.pst[j].state == GZ_XE_ST_CONFIRMED; }
            /* mutant xsw-block-by-height */
            if (X.n_unsynced == 0 && !paid && !X.chan[PLAN.n_nodes - 1].conf) CHECK(n >= 1);
        }
        if (race_seen()) CHECK(chan_most() <= gz_xe_solo_race_cap(CHAN_OWN, X.owed_known, X.owed_sat));
        for (size_t j = 0; j < HELD.n; j++) {
            const gz_xso_state_t *s = gz_xe_solo_state(&X, j);
            CHECK(s->h >= hmax[j]);
            hmax[j] = s->h;
            CHECK(s->h <= gz_xso_person_limit(&SOLO.params, &s->po));
            if (SETTING.preset != GZ_XSO_OFF && SETTING.preset != GZ_XSO_HIGH) CHECK(s->h <= s->po.own_amount / 10);
        }
    }
    sound();
    /* mutant xsw-chan-vout-0 */
    CHECK(X.ended);
    if (ended(GZ_XE_END_HOST_AFTER_END) || ended(GZ_XE_END_FORCED_BY_HOST)) CHECK(commit);   /* the commitment: b */
    else CHECK(got() >= CHAN_OWN - CHAN_OWN / 4);
    for (size_t j = 0; j < HELD.n; j++) CHECK(X.pst[j].state != GZ_XE_ST_CONFIRMED);
}

#include "solo_leave.h"

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0, only = argc > 1 && strcmp(argv[1], "model") == 0;
    unsigned worlds = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 400;
    if (argc > 1 && strcmp(argv[1], "leave") == 0) {
        hh_leave();
        return check_done();
    }
    if (argc > 1 && strcmp(argv[1], "leavemodel") == 0) {
        unsigned first = argc > 3 ? (unsigned)strtoul(argv[3], NULL, 10) : 1;     /* one world again: leavemodel 1 SEED */
        for (unsigned k = 0; k < worlds; k++) leave_model(first + k);
        CHECK(worlds < 1000 || N_HELD > 0);
        return check_done();
    }
    if (!hostile && !only) {
        test_leave_begin();
        test_leave_quiet(E0 - 300, GZ_XE_WHY_GATE_FAILED);
        test_leave_quiet(E0 - 40, GZ_XE_WHY_DEADLINE);
        hh_leave();
        test_switch();
        test_quiet_at_e(10000, O_DIST_10);
        test_quiet_at_e(100, 0);
        test_race_cap();
        test_race_view();
        test_race_only();
        test_choice();
        test_load();
    }
    if (!only) {
        hh_dropped();
        hh_reorg(0);
        hh_reorg(1);
        hh_same_height(1);
        hh_same_height(0);
        hh_restart();
        hh_source();
        hh_stale_depth();
        hh_stale_txid();
        hh_servers();
        hh_fees();
        hh_kickoff();
        hh_shared(5000, 0);
        hh_shared(400, 1);
        hh_race(99000, 1, 0);
        hh_race(50000, 1, 0);
        hh_race(50000, 0, 0);
        hh_unknown_height();
        hh_dear(10000, 2337, 99000, 0);
        hh_dear(60000, 9987, 99000, 0);
        hh_dear(60000, 9987, 99000, 2);
        hh_dear(60000, 9987, 100000, 2);
        hh_dear_more();
    }
    if (!hostile)
        for (unsigned k = 0; k < worlds; k++) { model(k + 1); if (!only && k < 60) leave_model(k + 1); }   /* the rest: `leavemodel` */
    return check_done();
}

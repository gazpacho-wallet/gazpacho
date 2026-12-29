/* Leaving a solo tree's factory before its end date (solo-4 part 2c; spec/exit.md 6.3, 6.4a; SOLO-TREE.md 6 and
 * D-solo4c-1 to 12). Included by test_exit_solo_walk.c, whose world this uses with SPLIT: every member of one factory runs
 * its own wallet on one chain. hh_leave is the hostile suite's HH-39 (THREAT-MODEL-2.md 5.2), judged for the one who
 * leaves and for every sibling by the amount on chain; leave_model the random trees. */
#ifndef SOLO_LEAVE_H
#define SOLO_LEAVE_H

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
    CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_USER, 0, &L, &ref) == GZ_OK); CHECK_EQ(ref, GZ_XE_REFUSED_PAYOUTS);
    CHECK_EQ(L.count, 0); CHECK(!X.started);
    /* begun: one save before each send, one level a block, and once it is begun no second time */
    members(E0 - 100);
    hear_m();
    l = standing(0);
    CHECK_EQ(l.steps, 2); CHECK_EQ(l.confirmed, 0); CHECK(!l.leaving && !l.waits); CHECK_EQ(l.last_start, E0 - 19);
    nj = NJ;
    CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), 0);
    CHECK_EQ(NPU, 1); CHECK_EQ(steps_sent(0, 1), 1);
    CHECK_EQ(NJ - nj, 3); CHECK(J[nj].batch != J[nj + 1].batch); CHECK_EQ(J[nj + 1].batch, J[nj + 2].batch);
    CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), GZ_XE_REFUSED_STARTED);
    CHECK(standing(0).leaving);
    nx();
    CHECK_EQ(standing(0).confirmed, 1); CHECK_EQ(steps_sent(0, 1), 1); CHECK_EQ(CX[0].x.st[0].state, GZ_XE_ST_CONFIRMED);
    nx();
    l = standing(0);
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
    nxs(6);
    CHECK_EQ(has(0), CHAN_OWN); CHECK_EQ(has(1), CHAN_OWN);
    CHECK_EQ(has(2), TREE_OWN); CHECK_EQ(has(3), TREE_OWN);
    for (int m = 0; m < 4; m++) CHECK_EQ(how_ended(m), GZ_XE_END_PAID_AT_END_DATE);
    CHECK_EQ(steps_sent(0, 0), 2); CHECK_EQ(steps_sent(1, 0) + steps_sent(2, 0) + steps_sent(3, 0), 0);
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
        CHECK_EQ(leave_as(0, GZ_XE_WHY_USER), 0); CHECK_EQ(NPU, 0);
        CHECK(standing(0).waits && !standing(0).leaving);
        while (TIP < E0 - 1) { nx(); CHECK_EQ(NPU, 0); }
        /* mutant xsl-waits-repeats */
        CHECK_EQ(logs("exit_waits_end_date"), 1);
        nxs(5);
        for (int m = 0; m < 4; m++) { CHECK(has(m) >= DIST_OWN - 1 && has(m) <= DIST_OWN); CHECK_EQ(how_ended(m), GZ_XE_END_DISTRIBUTION); }
        sound();
    }
}

/* ---- HH-39 --------------------------------------------------------------------------- */

/* HH-39a: fees rise above what a step carries, from its k-th step on. The path stops where it is; the last level still
 * goes at its own last start, and never one block later; from E the payouts bid, against the member's own step too. */
static void hh_leave_fees(int done, uint32_t rate)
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
    nxs(6);
    for (int m = 0; m < 4; m++) {
        uint64_t whole = done == 0 ? DIST_OWN : TREE_OWN;
        CHECK(has(m) + child_paid(m) + 1u >= whole && has(m) + child_paid(m) <= whole);
        CHECK(has(m) >= CHAN_OWN - CHAN_OWN / 10u);
        CHECK_EQ(how_ended(m), done == 0 ? GZ_XE_END_DISTRIBUTION : GZ_XE_END_PAID_AT_END_DATE);
    }
    /* mutant xsl-own-step-hold: its own step is nobody's pin */
    CHECK_EQ(logs("exit_payout_held "), 0);             /* and outbid before the others look, it is nobody's hold */
    sound();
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
    /* mutant xsl-own-step-any */
    CI = 0; CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->live, 1); CHECK_EQ(gz_xe_solo_state(&X, pay_on(0))->n_own, 0);
    to_the_end();
    for (int m = 0; m < 4; m++) CHECK(has(m) >= CHAN_OWN);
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
    /* mutant xsl-resume-sends, xsl-ours-not-read */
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
    /* mutant xsl-late-silent */
    for (int k = 0; k < 4; k++) { nx(); CHECK(steps_sent(0, 1) == 1); }
    /* a start into the silence: the step it sent goes again, never the next one, though the chain has moved */
    MARKET = 0; mine();
    CHECK(on_chain(PLAN.node[0].txid));
    CI = 0; restart(); hear_m();
    /* mutant xsl-late-next */
    CHECK(tx_by(PLAN.node[1].txid) == NULL);
    LATE = 0; CI = 0; answer(); results();
    CHECK(tx_by(PLAN.node[1].txid) != NULL);
    nx(); CHECK_EQ(standing(0).confirmed, 2);
    /* the journal says the first step confirmed and the source is silent after a start: the second goes, not the first */
    members(last_start(2) - 8);
    RATE = 100;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nx(); MARKET = 50000; nx();
    LATE = 1; CI = 0; restart(); n = NPU; hear_m();
    CHECK_EQ(NPU, n + 1); CHECK(memcmp(PU[NPU - 1].par, PLAN.node[1].txid, 32) == 0);
    LATE = 0;
    /* a made-up spend of the funding output */
    members(last_start(2) - 8);
    RATE = 100;
    FAKE_OP = PLAN.funding; FAKE_ON = 1;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    nx(); nx();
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
    /* mutant xsl-waits-end-off */
    CHECK_EQ(NPU ? steps_sent(0, 0) : 0, 0);            /* it began by itself at E: it waits */
    CHECK_EQ(leave_as(0, why), 0);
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
    members(last_start(2) - 2);
    COINS = 1;
    for (CI = 0; CI < 4; CI++) restart();
    RATE = 8000; MARKET = 9000;
    hear_m();
    leave_as(0, GZ_XE_WHY_USER);
    for (k = 0; k < NPU; k++) CHECK(!PU[k].tree || PU[k].child_fee >= 8u * 300u);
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

static void hh_leave(void)
{
    test_leave_quiet(last_start(2), GZ_XE_WHY_USER);
    test_leave_too_late();
    for (int done = 0; done < 2; done++) { hh_leave_fees(done, 3000); hh_leave_fees(done, 20000); }
    hh_leave_pinned();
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
}
#endif

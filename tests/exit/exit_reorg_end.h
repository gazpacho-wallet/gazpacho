/* HH-36 (THREAT-MODEL-2 5): a tip that goes back below E, or was never true (exit.md 6.4, "A tip that goes
 * back"). Included by test_exit_engine.c, over its pretend chain. Every case asserts who is paid what, and which
 * transactions were sent. */

/* The last n blocks go away: what they held returns to the mempool, or leaves it when it is not final or has no
 * input there; with `lost` nothing they held is in any mempool. */
static void rg_back(uint32_t n, int lost)
{
    TIP -= n;
    HASHSEQ++;
    for (size_t i = 0; i < NT; i++)
        if (T[i].live && T[i].height > TIP) {
            T[i].height = 0;
            if (lost) evict((int)i);
        }
    for (int again = 1; again;) {
        again = 0;
        for (size_t i = 0; i < NT; i++)
            if (T[i].live && T[i].height == 0 && !locks_met(&T[i], TIP + 1)) { evict((int)i); again = 1; }
    }
}

/* A source that says the tip is `h`, and that it has told everything. */
static void rg_lie(uint32_t h)
{
    HASHSEQ++;
    chain_ev(GZ_CHAIN_NEW_TIP, h, NULL, NULL, 0);
    settle();
    chain_ev(GZ_CHAIN_TIP_SYNCED, h, NULL, NULL, 0);
    settle();
}

/* The tip told, every report of a spend kept back: a source late with a reorganisation. */
static void rg_quiet_block(void)
{
    chain_mine();
    chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
    chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
}

static void rg_restart(void)
{
    gz_action_kind_t first[2];
    restart(first);
}

static int rg_mined(const uint8_t txid[32])
{
    int i = tx_find(txid);
    return i >= 0 && T[i].height > 0;
}

static uint32_t rg_depth(const uint8_t txid[32])
{
    int i = tx_find(txid);
    return i >= 0 && T[i].height ? TIP - T[i].height + 1u : 0;
}

/* What the member has on chain, and the tree's transactions there. */
static uint64_t rg_paid(void)
{
    uint64_t sum = 0;
    for (size_t j = 0; j < J1H.n; j++)
        if (rg_mined(J1H.p[j].txid)) sum += T[tx_find(J1H.p[j].txid)].outv[J1H.p[j].own_index];
    return sum;
}

static size_t rg_tree_sent(size_t from)
{
    size_t n = 0;
    for (size_t i = 0; i < PLAN.n_steps; i++) n += count_bcast_after(step_txid(i), from);
    return n;
}

static int rg_begin(uint8_t why)
{
    int refused = -1;
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, NULL, why, 0, &L, &refused) == GZ_OK);
    submit();
    deliver_results();
    settle();
    return refused;
}

/* To the end, each case's program stopped at every save too when STOPS: nothing of an action list after that
 * save is done, and the program starts again from the journal. */
static int RG_STOPS;
static void rg_step(void)
{
    if (RG_STOPS) STOP_AT = NJ + 1u;
    tip_events();
    while (STOPPED) {
        STOPPED = 0;
        STOP_AT = NJ + 1u;
        rg_restart();
    }
    STOP_AT = 0;
}
static void rg_block(void) { chain_mine(); rg_step(); }
static void rg_run(unsigned limit) { for (unsigned i = 0; i < limit && !ended(NULL); i++) rg_block(); }

/* 1 to 6 blocks back from 0 to 3 blocks after E, the payout in a mempool or lost, with a stop at every save: the
 * distribution in full, for every member, and no transaction of the tree ever. */
static void rg_around_end(void)
{
    for (uint32_t own = 0; own < 4; own++)
        for (uint32_t past = 0; past < 4; past++)
            for (uint32_t n = 1; n <= 6; n++)
                for (int v = 0; v < 4; v++) {
                    uint8_t how = 0;
                    size_t mark;
                    if (own != 1 && v != 3) continue;
                    d2_member(own, 1, 1);
                    RG_STOPS = v & 1;
                    while (TIP < END + past && !ended(NULL)) rg_block();
                    if (ended(NULL)) { RG_STOPS = 0; continue; }          /* buried already */
                    CHECK(first_bcast(J1H.p[0].txid) >= 0);
                    CHECK(rg_mined(J1H.p[0].txid) == (past > 0));
                    rg_back(n, v >> 1);
                    mark = NBC;
                    rg_step();
                    while (TIP < END - 1) rg_block();
                    CHECK(rg_tree_sent(0) == 0);                         /* xr-no-wait: the root kickoff below E */
                    if (n > past) CHECK(count_bcast_after(J1H.p[0].txid, mark) == (size_t)0 || RG_STOPS);
                    rg_run(60);
                    RG_STOPS = 0;
                    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION);
                    CHECK(rg_paid() == J1H.p[0].own_amount && rg_mined(J1H.p[0].txid));
                    CHECK(rg_depth(J1H.p[0].txid) >= PLAN.c.B);
                    CHECK(rg_tree_sent(0) == 0 && tx_find(step_txid(0)) < 0);
                }
}

/* The person's exit from before E: its kickoff goes, again below E too, whatever the tip did. */
static void rg_person_before(void)
{
    for (uint32_t before = 1; before <= 6; before++)
        for (uint32_t n = 1; n <= 6; n++)
            for (int st = 0; st < 2; st++) {
                uint8_t how = 0;
                size_t mark;
                d2_member(1, 1, 1);
                while (TIP < END - before) block();
                memcpy(HOLD, step_txid(0), 32);
                HOLD_ON = 1;
                RG_STOPS = st;
                CHECK(rg_begin(GZ_XE_WHY_USER) == 0);
                CHECK(count_bcast_after(step_txid(0), 0) == 1);
                while (TIP < END) rg_block();
                chain_vanish(step_txid(0));                              /* and lost from every mempool */
                rg_back(n, 1);
                mark = NBC;
                rg_step();
                CHECK(count_bcast_after(step_txid(0), mark) >= 1);       /* xr-wait-person, xr-step-same-height */
                CHECK(tx_find(step_txid(0)) >= 0);
                HOLD_ON = 0;
                rg_run(80);
                RG_STOPS = 0;
                CHECK(ended(&how));
                CHECK(rg_mined(step_txid(0)) && !rg_mined(J1H.p[0].txid));
                CHECK(rg_paid() >= 200000u);                             /* a payout below the kickoff */
            }
}

/* An exit the person began at or after E is the distribution: a few blocks back it waits, as does the engine's own.
 * Farther back than the path's length the tip had been wrong: the kickoff asked for goes. */
static void rg_person_after(void)
{
    uint32_t reach;
    uint8_t how = 0;
    for (uint32_t n = 1; n <= 6; n++) {
        d2_member(1, 1, 0);
        while (TIP < END) block();
        {   /* the payouts held at E by a program that comes back late: the person asks before the engine decides */
            int refused = -1;
            HASHSEQ++;
            chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
            gz_action_list_reset(&L);
            CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == 0);
            submit();
        }
        CHECK(rg_begin(GZ_XE_WHY_USER) == 0);
        tip_events();
        CHECK(first_bcast(J1H.p[0].txid) >= 0 && rg_tree_sent(0) == 0);
        rg_back(n, 1);
        tip_events();
        rg_restart();
        CHECK(rg_tree_sent(0) == 0);                                     /* xr-wait-payout-only */
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount);
    }
    for (int far = 0; far < 2; far++) {
        d2_member(1, 1, 0);
        reach = PLAN.n_steps * PLAN.c.A;
        CHECK(END - TIP0 > reach + 1u);
        while (TIP < END - reach - (uint32_t)far) block();
        {
            int refused = -1;
            gz_action_list_reset(&L);
            CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == 0);
            submit();
            HASHSEQ++;
            chain_ev(GZ_CHAIN_NEW_TIP, END + 5, NULL, NULL, 0);          /* a tip that is not true */
        }
        CHECK(rg_begin(GZ_XE_WHY_USER) == 0);
        tip_events();
        CHECK((rg_tree_sent(0) > 0) == far);                             /* xr-wait-person-far, xr-reach-short */
    }
}

/* The host's kickoff, and more of the path, on chain before E; then 1 to 6 blocks back below E: nothing new of the
 * tree is sent, and the member ends with exactly what it gets with no reorganisation. */
static void rg_host_kickoff(void)
{
    size_t depth;
    d2_member(1, 1, 1);
    depth = PLAN.n_steps;
    for (size_t k = 1; k <= depth; k++) {
        uint64_t plain;
        d2_member(1, 1, 1);
        confirm_prefix(k);
        run_until_end(400);
        CHECK(ended(NULL));
        plain = rg_paid();
        CHECK(plain >= 200000u);
        for (uint32_t past = 0; past < 3; past++)
            for (uint32_t n = past + 1u; n <= 6; n++)
                for (int st = 0; st < 2; st++) {
                    d2_member(1, 1, 1);
                    confirm_prefix(k);
                    RG_STOPS = st;
                    while (TIP < END + past) rg_block();
                    rg_back(n, 1);
                    rg_step();
                    CHECK(rg_tree_sent(0) == 0);                         /* xr-wait-kickoff-only */
                    rg_run(80);
                    RG_STOPS = 0;
                    CHECK(ended(NULL) && rg_paid() == plain && rg_tree_sent(0) == 0);
                }
    }
}

/* The host's kickoff confirmed after E and reorganised out, journaled `sent`: a start never sends it. The
 * distribution pays. */
static void rg_kickoff_out(void)
{
    uint8_t how = 0;
    uint64_t fee, vs;
    d2_member(1, 1, 1);
    while (TIP < END - 1) block();
    CHECK(chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1);
    block();
    block();
    CHECK(journal_step(0) >= GZ_XE_ST_CONFIRMED);
    rg_back(2, 1);
    tip_events();
    CHECK(journal_step(0) == GZ_XE_ST_SENT);
    rg_restart();
    CHECK(rg_tree_sent(0) == 0);                                         /* xr-resume-root */
    run_until_end(60);
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount && rg_tree_sent(0) == 0);
}

/* A leaf transaction already sent at E (no kickoff payout held) is a dispute open: it is sent again below E. */
static void rg_leaf_goes_on(void)
{
    for (uint32_t n = 1; n <= 6; n++) {
        size_t mark, leaf;
        D2_NO_KP = 1;
        d2_member(2, 1, 1);
        D2_NO_KP = 0;
        leaf = (size_t)PLAN.n_steps - 1u;
        confirm_prefix(leaf);
        while (TIP < END) block();
        CHECK(count_bcast_after(step_txid(leaf), 0) == 1);
        rg_back(n, 0);
        chain_vanish(step_txid(leaf));
        mark = NBC;
        tip_events();
        CHECK(count_bcast_after(step_txid(leaf), mark) == 1);            /* xr-wait-all-steps */
        run_until_end(80);
        CHECK(ended(NULL) && rg_paid() == J1H.p[w_pay(GZ_PAYOUT_CHANNEL, 0)].own_amount
              + J1H.p[w_pay(GZ_PAYOUT_SPARE, 0)].own_amount);
    }
}

/* The source keeps quiet about a reorganisation: the walk never ends with the payout off the chain. */
static void rg_quiet(void)
{
    uint8_t how = 0;
    for (uint32_t told = 1; told < 3; told++) {                          /* the distribution told `told` deep */
        d2_member(1, 1, 1);
        CHECK(PLAN.c.B == 3);
        while (TIP < END + told) block();
        CHECK(rg_depth(J1H.p[0].txid) == told && !ended(NULL));
        rg_back(told, 1);
        for (int i = 0; i < 12; i++) rg_quiet_block();
        CHECK(!rg_mined(J1H.p[0].txid) && !ended(NULL));                 /* xr-depth-tip */
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount);
        CHECK(rg_depth(J1H.p[0].txid) >= PLAN.c.B && rg_tree_sent(0) == 0);
    }
    {   /* the member's own path, no payouts held: the leaf transaction */
        int m;
        size_t leaf;
        fresh_member(4, 2, &m);
        leaf = (size_t)PLAN.n_steps - 1u;
        begin(GZ_XE_WHY_USER);
        while (rg_depth(step_txid(leaf)) != 1) block();
        rg_back(1, 1);
        for (int i = 0; i < 12; i++) rg_quiet_block();
        CHECK(!rg_mined(step_txid(leaf)) && !ended(NULL));
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE && rg_depth(step_txid(leaf)) >= PLAN.c.B);
    }
}

/* Buried by the journal, off the chain by now: the record alone never ends the walk. */
static void rg_buried_record(void)
{
    uint8_t how = 0;
    int jc, js;
    /* a stop between the save of `buried` and the save of the end, and the payout gone meanwhile */
    d2_member(1, 1, 1);
    while (TIP < END + 3) {
        chain_mine();
        if (TIP == END + 3) STOP_AT = NJ + 1u;
        tip_events();
    }
    CHECK(STOPPED && journal_pay(0, GZ_XE_ST_BURIED, NULL) == 1 && rec_at(GZ_XE_REC_ENDED, 0) < 0);
    STOP_AT = 0;
    STOPPED = 0;
    rg_back(3, 1);
    rg_restart();
    CHECK(!ended(NULL) && rg_tree_sent(0) == 0);                         /* xr-buried-record */
    run_until_end(60);
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount);
    /* the channel payout buried and gone again while the spare's is awaited */
    for (int turn = 0; turn < 2; turn++) {
        int first, last;
        d2_member(1, 1, 1);
        confirm_prefix(PLAN.n_steps);
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        js = w_pay(GZ_PAYOUT_SPARE, 0);
        first = turn ? js : jc;
        last = turn ? jc : js;
        memcpy(HOLD, J1H.p[last].txid, 32);
        HOLD_ON = 1;
        while (TIP < END + 5) block();
        CHECK(gz_xe_payout_state(&X, (size_t)first) == GZ_XE_ST_BURIED && !ended(NULL));
        rg_back(5, 1);
        {   /* another member's program has the awaited one mined; every server refuses this wallet's */
            uint64_t fee, vs;
            CHECK(chain_try(J1H.p[last].tx, J1H.p[last].len, 1, &fee, &vs) == 1);
            REFUSE_PKG_UNTIL = END + 20;
            HOLD_ON = 0;
        }
        tip_events();
        while (rg_depth(J1H.p[last].txid) < PLAN.c.B + 2u) block();
        CHECK(!rg_mined(J1H.p[first].txid));
        CHECK(!ended(NULL));                                             /* xr-buried-chan, xr-buried-spare */
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
        CHECK(rg_paid() == J1H.p[jc].own_amount + J1H.p[js].own_amount);
    }
    {   /* the path's leaf transaction, with no payouts: buried by the journal, one deep again after the stop */
        int m;
        size_t leaf;
        fresh_member(4, 2, &m);
        leaf = (size_t)PLAN.n_steps - 1u;
        begin(GZ_XE_WHY_USER);
        while (rg_depth(step_txid(leaf)) != 2) block();
        chain_mine();
        STOP_AT = NJ + 1u;
        tip_events();
        CHECK(STOPPED && journal_step(leaf) == GZ_XE_ST_BURIED && rec_at(GZ_XE_REC_ENDED, 0) < 0);
        STOP_AT = 0;
        STOPPED = 0;
        rg_back(3, 0);
        chain_mine();
        CHECK(rg_depth(step_txid(leaf)) == 1);
        rg_restart();
        CHECK(!ended(NULL));                                             /* xr-buried-leaf */
        run_until_end(20);
        CHECK(ended(&how) && how == GZ_XE_END_TREE_PATH_DONE && rg_depth(step_txid(leaf)) >= PLAN.c.B);
    }
}

/* A source that says a tip far above, once or back and forth: nothing below E, and at the true E the distribution at
 * once, not at the height the lie had named. */
static void rg_lies(void)
{
    for (int st = 0; st < 2; st++) {
        uint8_t how = 0;
        size_t mark;
        d2_member(1, 1, 1);
        while (TIP < END - 20) block();
        for (uint32_t k = 0; k < 8; k++) { rg_lie(END + 1000u + k); if (k & 1) tip_events(); }
        CHECK(first_bcast(J1H.p[0].txid) >= 0 && tx_find(J1H.p[0].txid) < 0);    /* not final: refused */
        tip_events();
        if (st) rg_restart();
        CHECK(rg_tree_sent(0) == 0);
        while (TIP < END - 1) block();
        CHECK(rg_tree_sent(0) == 0);
        mark = NBC;
        block();
        CHECK(count_bcast_after(J1H.p[0].txid, mark) == 1);              /* xr-retry-kept */
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount);
        CHECK(rg_mined(J1H.p[0].txid) && T[tx_find(J1H.p[0].txid)].height == END + 1);
    }
    {   /* the climb of a payout too cheap for the market starts from the true tip */
        size_t n;
        d2_member(1, 1, 1);
        while (TIP < END - 1) block();
        rg_lie(END + 1000u);                                             /* first sent on the lie */
        MARKET = 1000000u;                                               /* no block takes it as it is */
        NMKT = 1;
        memcpy(MKT[0], J1H.p[0].txid, 32);
        WALLET_RATE = 3000;
        for (int i = 0; i < 3; i++) block();
        CHECK(NBUMP >= 1);                                               /* xr-sent-kept */
        WALLET_RATE = 6000;
        rg_lie(END + 1000u);                                             /* and a bid on the lie */
        n = NBUMP;
        WALLET_RATE = 12000;
        for (int i = 0; i < 3; i++) block();
        CHECK(NBUMP > n);                                                /* xr-bump-kept */
    }
    {   /* a rival in a mempool, first told on the lie, that vanished with no word: asked about again in time */
        gz_outpoint_t o = PLAN.funding;
        d2_member(1, 0, 1);
        o = PLAN.funding;
        while (TIP < END) block();
        chain_vanish(J1H.p[0].txid);
        chain_force(&o);
        HOLD_ON = 1;
        memcpy(HOLD, T[NT - 1].txid, 32);
        HASHSEQ++;
        chain_ev(GZ_CHAIN_NEW_TIP, END + 1000u, NULL, NULL, 0);
        for (size_t i = 0; i < NW; i++)
            if (W[i].used && !W[i].fresh) report(&W[i], 0);
        chain_ev(GZ_CHAIN_TIP_SYNCED, END + 1000u, NULL, NULL, 0);
        settle();
        SILENT_VANISH = 1;
        chain_vanish(HOLD);
        for (unsigned i = 0; i < GZ_XE_STALE_TIPS + 6u; i++) block();
        CHECK(ended(NULL) && rg_paid() == J1H.p[0].own_amount);          /* xr-stale-kept */
    }
}

/* The engine started on a lie: the person may still leave alone, or the gate make it, before the true E. */
static void rg_begin_again(void)
{
    static const uint8_t why[] = { GZ_XE_WHY_USER, GZ_XE_WHY_DEADLINE, GZ_XE_WHY_GATE_FAILED };
    for (size_t w = 0; w < 3; w++) {
        lrec_t r[8];
        size_t nr = 0;
        d2_member(1, 1, 1);
        while (TIP < END - 60) block();
        rg_lie(END);
        CHECK(X.started && X.reason == GZ_XE_WHY_PAYOUT);
        CHECK(rg_begin(why[w]) == GZ_XE_REFUSED_STARTED);                /* xr-again-at-end: at E the payout runs */
        tip_events();
        CHECK(rg_begin(GZ_XE_WHY_PAYOUT) == GZ_XE_REFUSED_STARTED);      /* xr-again-payout */
        {
            int refused = -1;
            gz_action_list_reset(&L);
            CHECK(gz_xe_begin(&X, &PLAN, why[w], 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED
                  && L.count == 0);                                      /* xr-again-plan: the plan is fixed */
        }
        CHECK(rg_tree_sent(0) == 0 && journal_count(GZ_XE_REC_STARTED) == 1);
        CHECK(rg_begin(why[w]) == 0);                                    /* xr-again-never */
        CHECK(count_bcast_after(step_txid(0), 0) == 1 && journal_count(GZ_XE_REC_STARTED) == 2);
        CHECK(rg_begin(why[w]) == GZ_XE_REFUSED_STARTED);                /* once */
        for (size_t i = 0; i < NJ && nr < 6; i++)
            if (J[i].type == GZ_XE_REC_PLAN || J[i].type == GZ_XE_REC_PAYOUTS_HELD || J[i].type == GZ_XE_REC_STARTED)
                r[nr++] = jrec(i);
        CHECK(nr == 4 && load_recs(r, nr) == GZ_OK);
        r[4] = r[3];
        CHECK(load_recs(r, 5) == GZ_ERR_CORRUPT);                        /* xr-load-any: a third */
        r[3] = r[2];
        CHECK(load_recs(r, 4) == GZ_ERR_CORRUPT);                        /* the engine's own, twice */
        rg_restart();
        CHECK(X.reason == why[w] && X.started_tip == END - 60);
        run_until_end(400);
        CHECK(ended(NULL) && rg_mined(step_txid(0)) && !rg_mined(J1H.p[0].txid) && rg_paid() >= 200000u);
    }
}

/* The last block replaced by another at its height, and what was sent at it lost: sent again at once (5.4). And an
 * exit that has ended is never begun again. */
static void rg_same_height(void)
{
    size_t mark;
    int m;
    d2_member(1, 1, 1);
    while (TIP < END) block();
    chain_vanish(J1H.p[0].txid);
    HASHSEQ++;
    mark = NBC;
    tip_events();
    CHECK(count_bcast_after(J1H.p[0].txid, mark) == 1);                  /* xr-pay-same-height */
    run_until_end(60);
    CHECK(ended(NULL) && rg_paid() == J1H.p[0].own_amount);
    rg_lie(END - 1u);
    CHECK(rg_begin(GZ_XE_WHY_USER) == GZ_XE_REFUSED_STARTED);            /* xr-again-ended */
    CHECK(journal_count(GZ_XE_REC_STARTED) == 1 && rg_tree_sent(0) == 0);
    fresh_member(4, 2, &m);
    child_port();
    EST = 0; CHILD_MODE = 0; NCC = 0;
    add_coin(1000000);
    begin(GZ_XE_WHY_USER);
    CHECK(NCC == 1);
    chain_vanish(step_txid(0));
    HASHSEQ++;
    tip_events();
    CHECK(count_bcast_after(step_txid(0), 0) == 2 && NCC >= 2);          /* xr-child-same-height */
}

/* Random histories: blocks, reorganisations, lost transactions, stops at a save, quiet blocks, lying tips, the host's
 * kickoff, the person's ask. The rules, of the chain's truth and not of the engine's state: no transaction of the
 * tree from an engine nobody asked; the end only with what it names buried; a person's ask below E always gives
 * the kickoff; and an honest end pays the distribution in full, or a payout below a kickoff on chain. */
static size_t RG_KIND[4];
static void rg_random(uint32_t seed)
{
    int asked = 0, host = 0;
    uint8_t how = 0;
    uint64_t fee, vs;
    RNG = 0x9e3779b97f4a7c15ull ^ ((uint64_t)seed * 0x100000001b3ull);
    d2_member(rnd(4), (int)rnd(2), 1);
    while (TIP < END - 8) block();
    for (unsigned i = 0; i < 40 && !ended(NULL); i++) {
        uint32_t op = rnd(20);
        RG_STOPS = rnd(4) == 0;
        if (op < 9) rg_block();
        else if (op < 13) { rg_back(1u + rnd(6), (int)rnd(2)); rg_step(); }
        else if (op == 13) rg_restart();
        else if (op == 14) rg_lie(END + rnd(200));
        else if (op == 15) { rg_lie(END - 1u - rnd(100)); }
        else if (op == 16) { rg_quiet_block(); }
        else if (op == 17 && !host && rnd(4) == 0) host = chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1;
        else if (op == 18 && !asked && rnd(4) == 0) {
            tip_events();
            if (!ended(NULL) && TIP < END) {
                size_t mark = NBC;
                CHECK(rg_begin(GZ_XE_WHY_USER) == 0);
                CHECK(count_bcast_after(step_txid(0), mark) >= 1 || rg_mined(step_txid(0)));
                asked = 1;
            }
        }
        if (!asked) CHECK(rg_tree_sent(0) == 0);
    }
    RG_STOPS = 0;
    if (!ended(NULL)) tip_events();
    run_until_end(300);
    CHECK(ended(&how));
    if (!asked && !host) CHECK(how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount && rg_tree_sent(0) == 0);
    if (how == GZ_XE_END_DISTRIBUTION) CHECK(rg_depth(J1H.p[0].txid) >= PLAN.c.B && rg_paid() == J1H.p[0].own_amount);
    else CHECK(how == GZ_XE_END_PAID_AT_END_DATE && rg_mined(step_txid(0)) && rg_paid() >= 200000u);
    RG_KIND[(asked ? 2 : 0) + (host ? 1 : 0)]++;
}

static void test_reorg_end(void)
{
    rg_around_end();
    rg_person_before();
    rg_person_after();
    rg_host_kickoff();
    rg_kickoff_out();
    rg_leaf_goes_on();
    rg_quiet();
    rg_buried_record();
    rg_lies();
    rg_begin_again();
    rg_same_height();
    for (uint32_t s = 0; s < 400; s++) rg_random(s);
    CHECK(RG_KIND[0] > 50 && RG_KIND[1] > 10 && RG_KIND[2] > 10 && RG_KIND[3] > 0);
}

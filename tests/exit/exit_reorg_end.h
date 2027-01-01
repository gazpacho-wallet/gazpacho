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

/* A begin as a caller asks for it that nobody has just confirmed anything to. */
static int rg_begin_by(uint8_t why)
{
    int refused = -1;
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, NULL, why, 0, &L, &refused) == GZ_OK);
    submit();
    deliver_results();
    settle();
    return refused;
}

/* The person confirms it now; a deadline or the gate is nobody's confirm. */
static uint8_t rg_as(uint8_t why) { return why == GZ_XE_WHY_USER ? (uint8_t)(why | GZ_XE_WHY_CONFIRMED) : why; }
static int rg_begin(uint8_t why) { return rg_begin_by(rg_as(why)); }

/* To the end, each case's program stopped at every save too when STOPS: nothing of an action list after that
 * save is done, and the program starts again from the journal. */
static int RG_STOPS;
static void rg_step(void)
{
    unsigned n = 0;
    if (RG_STOPS) STOP_AT = NJ + 1u;
    tip_events();
    while (STOPPED) {
        CHECK(n < 100);                     /* xr-mark-not-read: else each start saves the same mark again, for ever */
        if (n++ >= 100) { STOPPED = 0; break; }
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

/* The payouts held at a tip at or above E by a program that comes back late, told tip `h`: whoever asks now asks
 * before the engine decides. */
static void rg_payouts_late(uint32_t h)
{
    int refused = -1;
    HASHSEQ++;
    chain_ev(GZ_CHAIN_NEW_TIP, h, NULL, NULL, 0);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &J1H, &L, &refused) == GZ_OK && refused == 0);
    submit();
}

/* A start on a source `n` blocks behind the truth: what the blocks it lacks hold it sees in a mempool only. */
static void rg_restart_behind(uint32_t n)
{
    static uint32_t height[sizeof T / sizeof T[0]];
    uint32_t real = TIP;
    size_t nt = NT;
    TIP -= n;
    for (size_t i = 0; i < nt; i++) {
        height[i] = T[i].height;
        if (T[i].height > TIP) T[i].height = 0;
    }
    rg_restart();
    for (size_t i = 0; i < nt; i++) if (T[i].live) T[i].height = height[i];
    TIP = real;
    HASHSEQ++;
}

/* An exit the person began at or after E is the distribution: back below E it waits, however far, as does the
 * engine's own. Nobody asks again for one a deadline or the gate began: it waits only within the path's length of
 * E; farther back the kickoff goes, and while it is in a mempool or on chain the path goes on. */
static void rg_person_after(void)
{
    uint32_t reach;
    uint8_t how = 0;
    for (uint32_t n = 1; n <= 6; n++) {
        d2_member(1, 1, 0);
        while (TIP < END) block();
        rg_payouts_late(TIP);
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
    for (size_t w = 0; w < 3; w++)
        for (int far = 0; far < 2; far++) {
            static const uint8_t why[] = { GZ_XE_WHY_USER, GZ_XE_WHY_DEADLINE, GZ_XE_WHY_GATE_FAILED };
            d2_member(1, 1, 0);
            reach = PLAN.n_steps * PLAN.c.A;
            CHECK(END - TIP0 > reach + 1u);
            while (TIP < END - reach - (uint32_t)far) block();
            rg_payouts_late(END + 5);                                    /* a tip that is not true */
            CHECK(rg_begin(why[w]) == 0);
            memcpy(HOLD, step_txid(0), 32);
            HOLD_ON = 1;
            tip_events();
            if (w == 0) CHECK(rg_tree_sent(0) == 0);                     /* xr-wait-person-near */
            else CHECK((rg_tree_sent(0) > 0) == far);                    /* xr-wait-auto-far, xr-wait-gate-far, xr-reach-short */
            if (w == 0 || !far) continue;
            for (int i = 0; i < 6; i++) {                                /* and on, once within the path's length */
                size_t mark = NBC;
                CHECK(tx_find(step_txid(0)) >= 0);
                if (i == 3) rg_restart();
                else block();
                CHECK(count_bcast_after(step_txid(0), mark) >= 1);       /* xr-wait-after-kickoff, xr-wait-kickoff-mined,
                                                                          * xr-mark-not-read */
            }
            HOLD_ON = 0;
            while (TIP < END) block();
            CHECK(rg_mined(step_txid(1)) && rg_mined(step_txid(PLAN.n_steps - 2u)));    /* xr-wait-after-kickoff */
            run_until_end(80);
            CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE && rg_paid() >= 200000u);
        }
    /* begun by the gate at the true E, then told a tip far behind: the kickoff goes and is refused, the distribution
     * being in the mempool. Then truly one block back below E: that kickoff is nowhere, so the distribution is waited
     * for and pays in full. The same when a kickoff that was taken is lost. */
    for (int taken = 0; taken < 2; taken++) {
        size_t mark;
        d2_member(1, 1, 0);
        while (TIP < END) block();
        rg_payouts_late(TIP);
        CHECK(rg_begin(GZ_XE_WHY_GATE_FAILED) == 0);                     /* xr-near-at-e */
        tip_events();
        if (taken) chain_vanish(J1H.p[0].txid);
        rg_lie(END - 60);
        CHECK(count_bcast_after(step_txid(0), 0) >= 1 && (tx_find(step_txid(0)) >= 0) == taken);
        if (taken) chain_vanish(step_txid(0));
        rg_back(1, 1);
        mark = NBC;
        tip_events();
        rg_restart();
        CHECK(rg_tree_sent(mark) == 0);                                  /* xr-wait-kickoff-nowhere, xr-wait-root-ours */
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount);
    }
    /* asked at the true E, then a start on a source far behind, the distribution in no mempool: never a kickoff */
    for (uint32_t behind = 1; behind <= 60; behind += behind < 26 ? 1 : 17) {
        d2_member(1, 1, 0);
        while (TIP < END) block();
        rg_payouts_late(TIP);
        CHECK(rg_begin(GZ_XE_WHY_USER) == 0);
        tip_events();
        chain_vanish(J1H.p[0].txid);
        rg_restart_behind(behind);
        CHECK(rg_tree_sent(0) == 0);                                     /* xr-wait-person-near */
        run_until_end(60);
        CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount && rg_tree_sent(0) == 0);
    }
    /* begun past E with no payouts held, the host's kickoff on chain, then reorganised out: there is nothing to wait
     * for, so the kickoff goes below E */
    for (uint32_t n = 3; n <= 6; n++) {
        uint64_t fee, vs;
        d2_member(1, 1, 0);
        while (TIP < END - 1) block();
        CHECK(chain_try(PLAN.step[0].tx, PLAN.step[0].len, 1, &fee, &vs) == 1);
        block();
        block();
        CHECK(rg_begin(GZ_XE_WHY_USER) == 0);
        CHECK(count_bcast_after(step_txid(0), 0) == 0 && count_bcast_after(step_txid(1), 0) == 1);
        rg_back(n, 1);
        tip_events();
        CHECK(TIP < END && count_bcast_after(step_txid(0), 0) == 1);     /* xr-end-unheld */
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
                    CHECK(rg_tree_sent(0) == 0);                         /* xr-wait-kickoff-only, xr-wait-kickoff-theirs */
                    rg_run(80);
                    RG_STOPS = 0;
                    CHECK(ended(NULL) && rg_paid() == plain && rg_tree_sent(0) == 0);
                }
    }
}

/* A journal from before exit_spend was the mark of a step this engine sent itself: its records taken out. */
static void rg_forget_marks(void)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t b = { JPOOL + J[k].off, J[k].len }, v;
        if (J[k].type == GZ_XE_REC_SPEND && gz_rec_find(b, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_SPEND_STEP)
            continue;
        J[n++] = J[k];
    }
    NJ = n;
}

/* exit_spend records of step i: this engine's own first send. */
static size_t rg_marks(size_t i)
{
    size_t n = 0;
    for (size_t k = 0; k < NJ; k++) {
        gz_bytes_t b = { JPOOL + J[k].off, J[k].len }, v, id;
        n += J[k].type == GZ_XE_REC_SPEND && gz_rec_find(b, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_SPEND_STEP
             && gz_rec_find(b, 4, &id) == 1 && id.len == 32 && memcmp(id.data, step_txid(i), 32) == 0;
    }
    return n;
}

/* A step below the kickoff that the HOST published, mined at E-1 to E+2 and then reorganised out and lost: journaled
 * `sent`, but never by this engine, so never sent below E, by a start neither; the member is paid as if the step had
 * never been on chain. */
static void rg_host_step_out(void)
{
    size_t depth;
    d2_member(1, 1, 1);
    depth = PLAN.n_steps;
    for (size_t k = 1; k < depth; k++) {
        uint64_t plain;
        int pj;
        d2_member(1, 1, 1);
        confirm_prefix(k);
        run_until_end(400);
        CHECK(ended(NULL));
        plain = rg_paid();
        pj = w_pay(GZ_PAYOUT_TREE, (uint16_t)k);
        CHECK(pj >= 0);
        for (uint32_t at = END - 1; at <= END + 2; at++)
            for (uint32_t back = 1; back <= 6; back++)
                for (int st = 0; st < 3; st++) {
                    uint64_t fee, vs;
                    uint32_t top = at < END ? END : at;
                    if (top - back >= at || top - back >= END) continue;
                    d2_member(1, 1, 1);
                    confirm_prefix(k);
                    RG_STOPS = st == 1;
                    while (TIP < at - 1) rg_block();
                    chain_vanish(J1H.p[pj].txid);
                    CHECK(chain_try(PLAN.step[k].tx, PLAN.step[k].len, 1, &fee, &vs) == 1);
                    rg_block();
                    CHECK(rg_mined(step_txid(k)) && T[tx_find(step_txid(k))].height == at);
                    while (TIP < top) rg_block();
                    CHECK(journal_step(k) >= GZ_XE_ST_CONFIRMED);
                    rg_back(back, 1);
                    chain_vanish(step_txid(k));
                    rg_step();
                    CHECK(journal_step(k) == GZ_XE_ST_SENT);
                    if (st == 2) rg_restart();
                    CHECK(rg_tree_sent(0) == 0);                         /* xr-wait-by-state, xr-resume-by-state */
                    while (TIP < END - 1) rg_block();
                    CHECK(rg_tree_sent(0) == 0);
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
        CHECK(count_bcast_after(step_txid(leaf), mark) == 1);            /* xr-wait-all-steps, xr-mark-not-set */
        CHECK(rg_marks(leaf) == 1);
        chain_vanish(step_txid(leaf));
        mark = NBC;
        rg_restart();                                                    /* the start sends it, and its first tip */
        CHECK(count_bcast_after(step_txid(leaf), mark) == 2);            /* xr-resume-none, xr-mark-not-read */
        run_until_end(80);
        CHECK(ended(NULL) && rg_paid() == J1H.p[w_pay(GZ_PAYOUT_CHANNEL, 0)].own_amount
              + J1H.p[w_pay(GZ_PAYOUT_SPARE, 0)].own_amount);
    }
}

/* The same leaf transaction with an old journal, which does not say who sent it: loaded, read as not sent by this
 * engine, so silent below E and sent at E; the member is paid the same. And the host's own, out of the chain and sent
 * by this engine at E for the first time: marked then, so sent on below E after another reorganisation. */
static void rg_leaf_mark(void)
{
    for (int theirs = 0; theirs < 2; theirs++)
        for (uint32_t n = 1; n <= 6; n++) {
            size_t mark, leaf;
            uint64_t fee, vs;
            D2_NO_KP = 1;
            d2_member(2, 1, 1);
            D2_NO_KP = 0;
            leaf = (size_t)PLAN.n_steps - 1u;
            confirm_prefix(leaf);
            if (theirs) {
                while (TIP < END - 1) block();
                CHECK(chain_try(PLAN.step[leaf].tx, PLAN.step[leaf].len, 1, &fee, &vs) == 1);
                block();
                CHECK(rg_mined(step_txid(leaf)) && count_bcast_after(step_txid(leaf), 0) == 0 && rg_marks(leaf) == 0);
                rg_back(1, 1);
                chain_vanish(step_txid(leaf));
                tip_events();
                CHECK(count_bcast_after(step_txid(leaf), 0) == 0);
                block();
                CHECK(TIP == END && count_bcast_after(step_txid(leaf), 0) == 1);
                CHECK(rg_marks(leaf) == 1);                              /* xr-mark-first-state */
            } else {
                while (TIP < END) block();
                CHECK(count_bcast_after(step_txid(leaf), 0) == 1 && rg_marks(leaf) == 1);
                rg_forget_marks();
                CHECK(rg_marks(leaf) == 0);
            }
            rg_back(n, 0);
            chain_vanish(step_txid(leaf));
            mark = NBC;
            rg_restart();
            CHECK(count_bcast_after(step_txid(leaf), mark) == (theirs ? 2u : 0u));    /* xr-mark-by-state */
            while (TIP < END - 1) block();
            if (!theirs) CHECK(rg_tree_sent(mark) == 0);
            run_until_end(80);
            CHECK(ended(NULL) && rg_marks(leaf) == 1);
            CHECK(rg_paid() == J1H.p[w_pay(GZ_PAYOUT_CHANNEL, 0)].own_amount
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

/* The channel (or the spare) payout told B deep, then 5 blocks back and the source silent about that one output: a
 * count the new tip makes impossible is asked about again, so the exit does not end naming a payout off the chain. */
static void rg_quiet_output(void)
{
    for (int turn = 0; turn < 2; turn++) {
        uint8_t how = 0;
        int jc, js, first, last;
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
        QUIET_OP = J1H.p[first].spent;
        QUIET_ON = 1;
        HOLD_ON = 0;
        {   /* the first one's package refused for a while, so that the other is buried before it is back */
            uint64_t fee, vs;
            CHECK(chain_try(J1H.p[last].tx, J1H.p[last].len, 1, &fee, &vs) == 1);
            REFUSE_PKG_UNTIL = END + 12;
        }
        tip_events();
        while (rg_depth(J1H.p[last].txid) < PLAN.c.B + 2u) block();
        CHECK(!rg_mined(J1H.p[first].txid) && !ended(NULL));             /* xr-count-believed */
        QUIET_ON = 0;
        run_until_end(80);
        CHECK(ended(&how) && how == GZ_XE_END_PAID_AT_END_DATE);
        CHECK(rg_paid() == J1H.p[jc].own_amount + J1H.p[js].own_amount);
        CHECK(rg_depth(J1H.p[first].txid) >= PLAN.c.B);
    }
    {   /* one block deep, that block gone, the source silent: sent again at that tip, not once the source tells */
        size_t mark;
        d2_member(1, 1, 1);
        memcpy(HOLD, J1H.p[0].txid, 32);
        HOLD_ON = 1;
        while (TIP < END + 1) block();
        HOLD_ON = 0;
        block();
        CHECK(rg_depth(J1H.p[0].txid) == 1);
        rg_back(1, 1);
        QUIET_OP = J1H.p[0].spent;
        QUIET_ON = 1;
        mark = NBC;
        tip_events();
        CHECK(count_bcast_after(J1H.p[0].txid, mark) == 1);              /* xr-doubt-late */
        QUIET_ON = 0;
        run_until_end(20);
        CHECK(ended(NULL) && rg_paid() == J1H.p[0].own_amount);
    }
    {   /* the same of a step known by its txid's watch alone (its input's watch failed) */
        int m;
        size_t leaf, mark;
        fresh_member(4, 2, &m);
        leaf = (size_t)PLAN.n_steps - 1u;
        input_op(&PLAN, PLAN.step[leaf].node, &FAIL_OP[0]);
        N_FAIL_OP = 1;
        begin(GZ_XE_WHY_USER);
        while (rg_depth(step_txid(leaf)) != 1) block();
        rg_back(1, 1);
        memset(&QUIET_OP, 0, sizeof QUIET_OP);
        memcpy(QUIET_OP.txid, step_txid(leaf), 32);
        QUIET_ON = 1;
        mark = NBC;
        tip_events();
        CHECK(count_bcast_after(step_txid(leaf), mark) == 1);            /* xr-doubt-tx */
        QUIET_ON = 0;
        N_FAIL_OP = 0;
    }
    for (uint32_t back = 1; back <= 3; back++)
        for (uint32_t deep = 0; deep < 2; deep++) {
            /* a count still possible is not asked about: an honest reorganisation sets no watch again, though the
             * path's counts, first told far past B, go down; nor for the leaf transaction B deep after it */
            size_t i, n = 0, leaf;
            uint64_t fee, vs;
            d2_member(1, 1, 1);
            leaf = (size_t)PLAN.n_steps - 1u;
            confirm_prefix(leaf + deep);
            if (!deep) {
                while (TIP < END + 1 - PLAN.c.B - back) block();
                CHECK(chain_try(PLAN.step[leaf].tx, PLAN.step[leaf].len, 1, &fee, &vs) == 1);
            }
            while (TIP < END + 1) block();
            CHECK(X.in[0].conf > PLAN.c.B + 3u);
            rg_back(back, 0);
            if (!deep) CHECK(rg_depth(step_txid(leaf)) == PLAN.c.B);
            HASHSEQ++;
            chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
            for (i = 0; i < NW; i++) if (W[i].used && !W[i].fresh) report(&W[i], 0);
            chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
            for (i = 0; i < NW; i++) n += W[i].used && W[i].fresh;
            CHECK(n == 0);                                               /* xr-doubt-kept, xr-doubt-real-count, xr-doubt-early */
        }
    {   /* the host's recovery counts from the tip and asks nothing again here (row D-exitreorg-4) */
        size_t n = 0;
        host_plan(4, NULL);
        begin(GZ_XE_WHY_HOST_RECOVER);
        block();
        CHECK(rg_depth(step_txid(0)) == 1);
        rg_back(1, 1);
        HASHSEQ++;
        chain_ev(GZ_CHAIN_NEW_TIP, TIP, NULL, NULL, 0);
        chain_ev(GZ_CHAIN_TIP_SYNCED, TIP, NULL, NULL, 0);
        for (size_t k = 0; k < NW; k++) n += W[k].used && W[k].fresh;
        CHECK(n == 0);                                                   /* xr-doubt-host */
    }
}

/* Several blocks told by one tip: the count passes B at once and is told all the same (action.h). */
static void rg_jump(void)
{
    for (uint32_t told = 0; told < 3; told++)
        for (uint32_t jump = 1; jump <= 6; jump++) {
            uint8_t how = 0;
            d2_member(1, 1, 1);
            while (TIP < END + told) block();
            CHECK(rg_depth(J1H.p[0].txid) == told && !ended(NULL));
            for (uint32_t i = 0; i < jump; i++) chain_mine();
            tip_events();
            CHECK(ended(&how) == (told + jump >= PLAN.c.B));
            run_until_end(10);
            CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount);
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
    /* the same stop, the payout mined again and 2 of 3 deep: not the end yet */
    d2_member(1, 1, 1);
    while (TIP < END + 3) {
        chain_mine();
        if (TIP == END + 3) STOP_AT = NJ + 1u;
        tip_events();
    }
    CHECK(STOPPED && journal_pay(0, GZ_XE_ST_BURIED, NULL) == 1);
    STOP_AT = 0;
    STOPPED = 0;
    rg_back(3, 0);
    while (rg_depth(J1H.p[0].txid) < PLAN.c.B - 1u) chain_mine();
    rg_restart();
    CHECK(!ended(NULL));                                                 /* xr-buried-early */
    run_until_end(20);
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_depth(J1H.p[0].txid) >= PLAN.c.B);
    /* the same stop, and after the start the view only says that the watch failed: spent deeper than it follows */
    d2_member(1, 1, 1);
    while (TIP < END + 3) {
        chain_mine();
        if (TIP == END + 3) STOP_AT = NJ + 1u;
        tip_events();
    }
    CHECK(STOPPED && journal_pay(0, GZ_XE_ST_BURIED, NULL) == 1);
    STOP_AT = 0;
    STOPPED = 0;
    FAIL_OP[0] = PLAN.funding;
    N_FAIL_OP = 1;
    rg_restart();
    for (int i = 0; i < 5; i++) block();
    CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION);                 /* xr-buried-failed */
    N_FAIL_OP = 0;
    {   /* the channel payout buried by the journal, then its output taken by another transaction: not in the end's list */
        size_t one;
        uint32_t h = 0;
        gz_outpoint_t o;
        d2_member(1, 1, 1);
        confirm_prefix(PLAN.n_steps);
        jc = w_pay(GZ_PAYOUT_CHANNEL, 0);
        js = w_pay(GZ_PAYOUT_SPARE, 0);
        memcpy(HOLD, J1H.p[js].txid, 32);
        HOLD_ON = 1;
        while (TIP < END + 5) block();
        CHECK(gz_xe_payout_state(&X, (size_t)jc) == GZ_XE_ST_BURIED && !ended(NULL));
        rg_back(5, 1);
        o = J1H.p[jc].spent;
        chain_force(&o);
        chain_mine();
        tip_events();                                                    /* the other spender told at once */
        CHECK(gz_xe_payout_state(&X, (size_t)jc) == GZ_XE_ST_BURIED);
        HOLD_ON = 0;
        run_until_end(60);
        CHECK(ended(&how) && !rg_mined(J1H.p[jc].txid));
        one = (size_t)js;
        CHECK(ended_outputs(&one, 1, GZ_XE_END_PAID_AT_END_DATE, &h));   /* xr-paid-by-record, xr-buried-txid */
    }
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
    {   /* the refusals heard on the lie do not lengthen the first wait at the true E */
        size_t mark;
        d2_member(1, 1, 1);
        while (TIP < END - 20) block();
        for (uint32_t k = 0; k < 8; k++) rg_lie(END + 1000u + 10u * k);
        CHECK(X.pst[0].other_n >= 4);
        tip_events();
        while (TIP < END - 1) block();
        REFUSE_AT_BASE = END;
        REFUSE_AT_P[0] = GZ_REFUSAL_OTHER;
        block();
        mark = NBC;
        block();
        CHECK(count_bcast_after(J1H.p[0].txid, mark) == 1);              /* xr-refusals-kept */
        memset(REFUSE_AT_P, 0, sizeof REFUSE_AT_P);
    }
    {   /* a refusal's backoff holds over a block replaced at its height */
        size_t mark;
        d2_member(1, 1, 1);
        REFUSE_AT_BASE = END;
        for (int k = 0; k < 20; k++) REFUSE_AT_P[k] = GZ_REFUSAL_OTHER;
        while (TIP < END + 3) block();
        for (int i = 0; i < 6 && X.pst[0].retry_tip <= X.tip; i++) block();
        CHECK(X.pst[0].retry_tip > X.tip);
        HASHSEQ++;
        mark = NBC;
        tip_events();
        CHECK(count_bcast_after(J1H.p[0].txid, mark) == 0);              /* xr-backoff-any-block */
        memset(REFUSE_AT_P, 0, sizeof REFUSE_AT_P);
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
    for (int out = 0; out < 3; out++) {
        /* a rival in a mempool, first told on the lie, that vanished with no word: asked about again in time; on the
         * funding output, the channel output and the spare */
        gz_outpoint_t o;
        size_t j;
        d2_member(1, 0, 1);
        if (out) confirm_prefix(PLAN.n_steps);
        j = out ? (size_t)w_pay(out == 1 ? GZ_PAYOUT_CHANNEL : GZ_PAYOUT_SPARE, 0) : 0;
        o = J1H.p[j].spent;
        while (TIP < END) block();
        chain_vanish(J1H.p[j].txid);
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
        CHECK(ended(NULL) && rg_mined(J1H.p[j].txid));                   /* xr-stale-kept, xr-stale-chan, xr-stale-spare */
    }
}

/* The engine started on a lie: the person may still leave alone, or the gate make it, before the true E. */
static void rg_begin_again(void)
{
    static const uint8_t why[] = { GZ_XE_WHY_USER, GZ_XE_WHY_DEADLINE, GZ_XE_WHY_GATE_FAILED };
    for (size_t w = 0; w < 3; w++) {
        lrec_t r[8], asked;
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
            CHECK(gz_xe_begin(&X, &PLAN, rg_as(why[w]), 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_STARTED    /* xr-again-plan */
                  && L.count == 0);                                      /* the plan is fixed */
        }
        CHECK(rg_tree_sent(0) == 0 && journal_count(GZ_XE_REC_STARTED) == 1);
        CHECK(rg_begin(why[w]) == 0);                                    /* xr-again-never */
        CHECK(count_bcast_after(step_txid(0), 0) == 1 && journal_count(GZ_XE_REC_STARTED) == 2);
        CHECK(rg_begin(why[w]) == GZ_XE_REFUSED_STARTED);                /* once */
        for (size_t i = 0; i < NJ && nr < 6; i++)
            if (J[i].type == GZ_XE_REC_PLAN || J[i].type == GZ_XE_REC_PAYOUTS_HELD || J[i].type == GZ_XE_REC_STARTED)
                r[nr++] = jrec(i);
        CHECK(nr == 4 && load_recs(r, nr) == GZ_OK);
        if (nr != 4) continue;
        asked = r[3];
        r[4] = r[3];
        CHECK(load_recs(r, 5) == GZ_ERR_CORRUPT);                        /* xr-load-any: a third */
        r[3] = r[2];
        CHECK(load_recs(r, 4) == GZ_ERR_CORRUPT);                        /* the engine's own, twice */
        {   /* the person's, with a tip at E: corrupt too */
            uint8_t own[256];
            gz_bytes_t b = { own, 0 }, v;
            r[3] = asked;
            CHECK(asked.len <= sizeof own);
            memcpy(own, asked.data, asked.len);
            b.len = asked.len;
            r[3].data = own;
            CHECK(load_recs(r, 4) == GZ_OK);
            CHECK(gz_rec_find(b, 4, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == END - 60);
            gz_put_u32(own + (v.data - own), END);
            CHECK(load_recs(r, 4) == GZ_ERR_CORRUPT);                    /* xr-load-tip */
        }
        rg_restart();
        CHECK(X.reason == why[w] && X.started_tip == END - 60);
        run_until_end(400);
        CHECK(ended(NULL) && rg_mined(step_txid(0)) && !rg_mined(J1H.p[0].txid) && rg_paid() >= 200000u);
    }
}

/* Whoever begins an exit within the path's length of E, any reason and any future one, is refused there, and the
 * distribution pays: only the person's own confirm begins it (6.3 step 0; rev460a L-2, L-3). One block farther the due
 * ones begin. */
static void rg_near_end(void)
{
    uint32_t reach;
    uint8_t how = 0;
    int refused;
    d2_member(1, 1, 1);
    reach = PLAN.n_steps * PLAN.c.A;
    CHECK(reach > 2 && END - TIP0 > reach + 1u);
    for (int at = 0; at < 3; at++)
        for (unsigned why = 1; why < 0x80u; why++) {
            const uint32_t before = at == 0 ? 1u : at == 1 ? reach : reach + 1u;
            const int due = why == GZ_XE_WHY_USER || why == GZ_XE_WHY_DEADLINE || why == GZ_XE_WHY_GATE_FAILED;
            if (at == 2 && !due) continue;
            if (why > 8 && why != 0x7fu) continue;
            d2_member(1, 1, 1);
            while (TIP < END - before) block();
            if (at == 2) {
                CHECK(gz_xe_may_begin(&X, (uint8_t)why) == 1 && rg_begin_by((uint8_t)why) == 0);   /* xr-near-far */
                CHECK(count_bcast_after(step_txid(0), 0) == 1 && X.reason == why);
                continue;
            }
            CHECK(gz_xe_may_begin(&X, (uint8_t)why) == 0);               /* xr-near-may, xr-reach-short, xr-near-one-block */
            CHECK(rg_begin_by((uint8_t)why) == GZ_XE_REFUSED_NEAR_END && L.count == 0);   /* xr-near-off */
            refused = 0;
            CHECK(gz_xe_begin(&X, &PLAN, (uint8_t)why, 0, &L, &refused) == GZ_OK && refused == GZ_XE_REFUSED_NEAR_END && L.count == 0);
            CHECK(!X.started && journal_count(GZ_XE_REC_STARTED) == 0);
            run_until_end(80);
            CHECK(ended(&how) && how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount && rg_tree_sent(0) == 0);
        }
    /* the person's confirm, one block below E: saved as the person's reason, and the path goes */
    d2_member(1, 1, 1);
    while (TIP < END - 1u) block();
    CHECK(gz_xe_may_begin(&X, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED) == 1);
    CHECK(rg_begin(GZ_XE_WHY_USER) == 0 && X.reason == GZ_XE_WHY_USER);  /* xr-near-person, xr-near-confirm-saved */
    CHECK(count_bcast_after(step_txid(0), 0) == 1);
    rg_restart();
    CHECK(X.started && X.reason == GZ_XE_WHY_USER);
    /* nobody else can say so */
    for (unsigned why = 0; why < 0x80u; why++) {
        if (why == GZ_XE_WHY_USER) continue;
        d2_member(1, 1, 1);
        gz_action_list_reset(&L);
        refused = 0;
        CHECK(gz_xe_begin(&X, NULL, (uint8_t)(why | GZ_XE_WHY_CONFIRMED), 0, &L, &refused) == GZ_ERR_ARGUMENT && L.count == 0 && !X.started);   /* xr-near-confirm-any */
        if (why > 8) why += 30;
    }
    /* with no payouts held there is nothing to void and nothing to wait for */
    d2_member(1, 1, 0);
    while (TIP < END - 1u) block();
    CHECK(rg_begin_by(GZ_XE_WHY_GATE_FAILED) == 0 && count_bcast_after(step_txid(0), 0) == 1);   /* xr-near-unheld */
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

/* Random histories: blocks, reorganisations, lost transactions, stops at a save, starts on a source far behind, quiet
 * blocks, lying tips, the host's path step by step, asks by the person, a deadline and the gate at any tip, B of 3 and
 * 6. The rules, of the chain's truth and not of the engine's state: no transaction of the tree from an engine nobody
 * asked, or that the person asked at or after E; the end only with what it names buried; an ask below E always gives
 * the kickoff, but a deadline's or the gate's within the path's length of E, which is refused; and an honest end pays the distribution in full, or a payout below a kickoff on chain. */
static size_t RG_KIND[4];
static void rg_random(uint32_t seed)
{
    static const uint8_t why[] = { GZ_XE_WHY_USER, GZ_XE_WHY_DEADLINE, GZ_XE_WHY_GATE_FAILED };
    int low = 0, far = 0, late;               /* asked below E; asked at or after E by a deadline or the gate */
    size_t host = 0;
    uint8_t how = 0;
    uint64_t fee, vs;
    RNG = 0x9e3779b97f4a7c15ull ^ ((uint64_t)seed * 0x100000001b3ull);
    D2_B = rnd(3) == 0 ? 6 : 0;
    late = rnd(4) == 0;
    d2_member(rnd(4), (int)rnd(2), !late);
    D2_B = 0;
    while (TIP < END - 8) block();
    if (late) {
        uint32_t w = rnd(3), told = END + rnd(40);
        for (uint32_t k = rnd(10); k > 0; k--) block();
        if (rnd(3) == 0) told = TIP;
        rg_payouts_late(told);
        {
            const int near = w != 0 && told < END && told + PLAN.n_steps * PLAN.c.A >= END;
            CHECK(rg_begin(why[w]) == (near ? GZ_XE_REFUSED_NEAR_END : 0));
            low = told < END && !near;
        }
        far = told >= END && w != 0;
        tip_events();
        if (low && TIP < END) CHECK(count_bcast_after(step_txid(0), 0) >= 1);
    }
    for (unsigned i = 0; i < 40 && !ended(NULL); i++) {
        uint32_t op = rnd(22);
        RG_STOPS = rnd(4) == 0;
        if (op < 9) rg_block();
        else if (op < 13) { rg_back(1u + rnd(6), (int)rnd(2)); rg_step(); }
        else if (op == 13) rg_restart();
        else if (op == 14) rg_lie(END + rnd(200));
        else if (op == 15) rg_lie(END - 1u - rnd(100));
        else if (op == 16) rg_quiet_block();
        else if (op == 17) rg_restart_behind(1u + rnd(60));
        else if (op < 20 && host < PLAN.n_steps && (host || rnd(4) == 0)) {
            if (chain_try(PLAN.step[host].tx, PLAN.step[host].len, 1, &fee, &vs) == 1) host++;
        } else if (op == 20 && !low && rnd(4) == 0) {
            tip_events();
            if (!ended(NULL) && TIP < END) {
                size_t mark = NBC;
                uint32_t w = rnd(3);
                if (w != 0 && TIP + PLAN.n_steps * PLAN.c.A >= END) {
                    CHECK(rg_begin(why[w]) == GZ_XE_REFUSED_NEAR_END && count_bcast_after(step_txid(0), mark) == 0);
                } else {
                    CHECK(rg_begin(why[w]) == 0);
                    CHECK(count_bcast_after(step_txid(0), mark) >= 1 || tx_find(step_txid(0)) >= 0);
                    low = 1;
                }
            }
        }
        if (!low && !far) CHECK(rg_tree_sent(0) == 0);
    }
    RG_STOPS = 0;
    if (!ended(NULL)) tip_events();
    run_until_end(300);
    CHECK(ended(&how));
    if (!low && !far && !host)
        CHECK(how == GZ_XE_END_DISTRIBUTION && rg_paid() == J1H.p[0].own_amount && rg_tree_sent(0) == 0);
    if (how == GZ_XE_END_DISTRIBUTION) CHECK(rg_depth(J1H.p[0].txid) >= PLAN.c.B && rg_paid() == J1H.p[0].own_amount);
    else CHECK(how == GZ_XE_END_PAID_AT_END_DATE && rg_mined(step_txid(0)) && rg_paid() >= 200000u);
    RG_KIND[(low || far ? 2 : 0) + (host ? 1 : 0)]++;
}

/* `seeds` random histories: all in the case's own test, few where every mutant of the engine runs them. */
static void test_reorg_end(uint32_t seeds)
{
    rg_around_end();
    rg_person_before();
    rg_person_after();
    rg_host_kickoff();
    rg_host_step_out();
    rg_kickoff_out();
    rg_leaf_goes_on();
    rg_leaf_mark();
    rg_quiet();
    rg_quiet_output();
    rg_jump();
    rg_buried_record();
    rg_lies();
    rg_begin_again();
    rg_near_end();
    rg_same_height();
    for (uint32_t s = 0; s < seeds; s++) rg_random(s);
    if (seeds >= 400) CHECK(RG_KIND[0] > 50 && RG_KIND[1] > 10 && RG_KIND[2] > 10 && RG_KIND[3] > 5);
}

/* Whose exit starts at the end date, for a member with several completed attempts of one lobby (docs/notes/d2-open.md
 * 6.5; HH-33j): the rule's table, line by line, each started again from the journal; then a model, random runs of the
 * same node over a chain, a chain view and a funding engine that are late, silent, wrong for a time or in another order.
 * Whatever they do: the exit of the attempt that was funded starts in the end, with its own plan and payouts, and no
 * other's does but on a false word, which is not final. Part of chan_opening.h. */

static const uint8_t EA_TAG[5] = {0x3d, 0x71, 0x72, 0x73, 0x74};   /* attempts 0 to 3 by their funding (0x3d: the world's own) */
static size_t EA_UPTO[5];              /* the member's journal once it has completed that many */
static uint32_t EA_E, EA_B;
/* The ctest node_exit_choice (`test_node_lobby exit-choice`) has every line of the table and 400 runs of the model, or
 * as many as its second argument says (the valgrind job's, tools/ci-valgrind.py), or GZ_EA_RUNS of the environment. Beside the other opening tests, which every node mutant runs: the single lines, the
 * table for up to three attempts, each line told one way, and 12 runs. */
static int EA_RUNS, EA_ALL, EA_ARG_RUNS;

static gz_xe_t *ea_x(const ct_world_t *w)
{
    return gz_xs_find(N[SCRATCH].n, w->scope);
}

static void ea_event(gz_chain_event_t *c)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = *c;
    CHECK(w_event(SCRATCH, &ev) == GZ_OK);
}

static void ea_tip(uint32_t height) { w_tip(SCRATCH, height); }
static void ea_answered(uint32_t height)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_TIP_SYNCED;
    c.height = height;
    ea_event(&c);
}

/* The chain view's word on attempt a's funding: its confirmations, 0 not in the chain, UINT32_MAX deeper than followed. */
static void ea_word(int a, uint32_t conf)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = conf == UINT32_MAX ? GZ_CHAIN_WATCH_FAILED : conf ? GZ_CHAIN_TX_CONFIRMED : GZ_CHAIN_TX_UNCONFIRMED;
    c.is_tx = 1;
    memset(c.txid, EA_TAG[a], 32);
    c.confirmations = conf == UINT32_MAX ? 0 : conf;
    c.height = 900;
    ea_event(&c);
}

/* The first answer of attempt a's watch since it was set, or set again: what it found was told just before. */
static void ea_synced(int a)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_WATCH_SYNCED;
    c.is_tx = 1;
    memset(c.txid, EA_TAG[a], 32);
    c.height = 900;
    ea_event(&c);
}

/* The funding engine's word: `kind` Dead or not live, or Live, which keeps its record and the plan. */
static void ea_report(const ct_world_t *w, uint8_t kind, int a)
{
    gz_fund_report_t rep;
    gz_action_list_t al;
    size_t mark = h_mark(&N[SCRATCH]);
    gz_node_t *c = N[SCRATCH].n;
    memset(&rep, 0, sizeof rep);
    rep.kind = kind;
    memcpy(rep.scope, w->scope, 32);
    memset(rep.funding.txid, EA_TAG[a], 32);
    gz_action_list_init(&al, N[SCRATCH].slots, GZ_NODE_LIST_ACTIONS, N[SCRATCH].bytes, GZ_NODE_LIST_BYTES);
    if (kind == GZ_FUND_R_LIVE) CHECK(gz_c_exit_live_scope(c, w->scope, &rep.funding, &al) == GZ_OK);
    else CHECK(c->fund->cfg.hooks.report(c, &rep, &al) == GZ_OK);
    h_execute(&N[SCRATCH], &al);
    post(SCRATCH, mark);
    confirm(SCRATCH);
}

/* The member's node started again from all it has saved itself. The rounds are the test's own, so its journal cannot
 * know the ones it says are resolved: those records are left out. */
static void ea_restart(void)
{
    h_t *h = &N[SCRATCH];
    for (size_t b = 0; b < h->n_batches; b++) {
        size_t to = 0;
        for (size_t i = 0; i < h->batches[b].n; i++) {
            if (h->batches[b].recs[i].type == GZ_SIGN_REC_ROUND_ENDED) {
                free((void *)(uintptr_t)h->batches[b].recs[i].bytes.data);
                continue;
            }
            h->batches[b].recs[to++] = h->batches[b].recs[i];
        }
        h->batches[b].n = to;
    }
    CT_NOW[1] = 0;
    memset(CT_HELD[1], 0, 32);
    LG_AT[SCRATCH] = 0;
    memset(CT_XMEM, 0, gz_node_exit_size());
    h_new_node(h);
    h->n->cfg.tree_crypto = N[1].n->cfg.tree_crypto;
    h->n->xs_att_cap = GZ_NODE_MAX_CHANNELS;
    memset(VW[SCRATCH], 0, sizeof VW[SCRATCH]);
    h->n->api.have_cond = 1;
    h->n->api.cond.max_channel_feerate = 5000;
    CHECK(w_start(SCRATCH) == GZ_OK);
}

static void ea_begin(int n)
{
    chp_chan_t *k;
    CHECK(op_replay(1, EA_UPTO[n], &k) == GZ_OK);
}

/* The attempt whose exit has started, or -1; its plan and payouts are its own, of the same funding. */
static int ea_started(const ct_world_t *w)
{
    const gz_xe_t *x = ea_x(w);
    if (!x || !x->started) return -1;
    CHECK(x->have_plan && x->have_held && gz_xe_payouts_fit(x, &x->plan, &x->held));
    CHECK(memcmp(x->plan.funding.txid, x->held.funding.txid, 32) == 0);
    for (int a = 0; a < 4; a++)
        if (x->plan.funding.txid[0] == EA_TAG[a]) return a;
    return -2;
}

/* ---- the table ---------------------------------------------------------------------------------------------------- */

/* EA_BURIED: a burial the chain view proved. EA_DEEP: a failed watch, "deeper than I follow", which nothing proved. */
enum { EA_OPEN = 0, EA_DEAD, EA_BURIED, EA_DEEP };

/* The table of 6.5, written again: the attempt, or -1 none. */
static int ea_table(int n, const int *st, int live)
{
    int alive = 0, buried = 0, deep = 0, last = -1, b = -1, d = -1;
    if (live >= 0) return live;
    for (int a = 0; a < n; a++) {
        if (st[a] == EA_DEAD) continue;
        alive++;
        last = a;
        if (st[a] == EA_BURIED) buried++, b = a;
        if (st[a] == EA_DEEP) deep++, d = a;
    }
    return alive == 1 ? last : buried == 1 ? b : !buried && deep == 1 ? d : -1;
}

/* Every combination for n attempts. `late`: Dead and Live are told only at E, between a tip and its answers. Up to
 * three attempts each is also told "too deep" (EA_DEEP); with four, each burial is a proved one. */
static void ea_table_run(const ct_world_t *w, int n, int late)
{
    int combos = 1, base = n < 4 ? 4 : 3;
    for (int a = 0; a < n; a++) combos *= base;
    for (int live = -1; live < n; live++)
        for (int m = 0; m < combos; m++) {
            int st[4], v = m, want, got, alive;
            uint32_t h = EA_E;
            for (int a = 0; a < n; a++) st[a] = v % base, v /= base;
            if (n > 2 && !EA_ALL && (m + live + 1) % 2 != late) continue;
            if (live >= 0 && st[live] != EA_OPEN) continue;            /* Live is one of its own */
            if (n == 1 && late && (live >= 0 || st[0] == EA_DEAD)) continue;   /* its exit has started by then, rightly */
            want = ea_table(n, st, live);
            ea_begin(n);
            ea_tip(h - 1);
            ea_answered(h - 1);
            CHECK(ea_started(w) == -1 && gz_xs_attempt_watches(N[SCRATCH].n) == 0);
            for (int step = 0; step < 2; step++) {
                if (step == late) {
                    if (late) ea_tip(++h);
                    for (int a = 0; a < n; a++) if (st[a] == EA_DEAD) ea_report(w, GZ_FUND_R_DEAD, a);
                    if (live >= 0) ea_report(w, GZ_FUND_R_LIVE, live);
                }
                if (step == 0) {
                    ea_tip(h);
                    ea_answered(h);
                    /* only with something to tell apart; kills ea-no-watch */
                    if (late && n > 1) CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == (size_t)n && ea_started(w) == -1);
                }
            }
            for (int a = 0; a < n; a++) if (st[a] >= EA_BURIED) ea_word(a, st[a] == EA_DEEP ? UINT32_MAX : EA_B);
            if (late) ea_answered(h);
            ea_tip(++h);
            ea_answered(h);
            got = ea_started(w);
            /* kills ea-dead-plan, ea-one-left, ea-all-dead, ea-newest, ea-conflict, ea-live-late, ea-no-deeper; and a
             * proved burial beside unproved ones is certain, an unproved one only alone: kills ea-proved-first,
             * ea-deep-as-proved, ea-deep-beside-proved, ea-deep-conflict */
            CHECK(got == want);
            if (got != want) printf("    n %d live %d states %d%d%d%d late %d: %d, not %d\n", n, live, st[0], n > 1 ? st[1] : 9,
                                    n > 2 ? st[2] : 9, n > 3 ? st[3] : 9, late, got, want);
            alive = 0;
            for (int a = 0; a < n; a++) alive += st[a] != EA_DEAD;
            /* EA-3: none once Live is known (rev439h L-1), with a single attempt, or with none left that could be
             * funded; else each held, the Dead too; kills ea-live-watched, ea-watch-always, ea-dead-window,
             * ea-dead-unwatched */
            CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == (live >= 0 || n < 2 || !alive ? 0u : (size_t)n));
            if (n > 1 && !EA_ALL && m % 5) { op_replay_end(); continue; }
            ea_restart();                                              /* and once more, from what it saved */
            for (int i = 0; i < 2; i++) {
                ea_tip(++h);
                ea_answered(h);
                for (int a = 0; a < n; a++) if (st[a] >= EA_BURIED && want != a) ea_word(a, st[a] == EA_DEEP ? UINT32_MAX : EA_B);
                if (want >= 0 && st[want] >= EA_BURIED) ea_word(want, st[want] == EA_DEEP ? UINT32_MAX : EA_B);
            }
            CHECK(ea_started(w) == want);                              /* kills ea-dead-plan */
            CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
            op_replay_end();
        }
}

/* The watches the exit slot holds in the node's registry. */
static size_t ea_exit_watches(void)
{
    size_t n = 0;
    for (int i = 0; i < MAX_WATCHES; i++)
        n += N[SCRATCH].n->watches[i].used && (N[SCRATCH].n->watches[i].mask & (1u << ENG_EXIT));
    return n;
}

/* The watches of attempt a's funding the node set since `from`. */
static size_t ea_watch_set(size_t from, int a)
{
    size_t n = 0;
    for (size_t i = from; i < N[SCRATCH].n_log; i++)
        n += N[SCRATCH].log[i].a.kind == GZ_ACTION_WATCH_TX && N[SCRATCH].log[i].a.u.watch_tx.txid[0] == EA_TAG[a];
    return n;
}

/* The attention items exit_not_started the member's view holds now. */
static int ea_items(void)
{
    int n = 0;
    for (int k = 0; k < NV; k++) {
        const wview_t *v = &VW[SCRATCH][k];
        if (!v->used || v->stale || v->gone || v->kind != GZ_VIEW_ATTENTION || strncmp(v->id, "att_xn_", 7) != 0) continue;
        CHECK(vf8(v, GZ_VAT_CODE) == GZ_ATT_EXIT_NOT_STARTED);
        n++;
    }
    return n;
}

/* The exit begun by hand, for a reason of its own (the person's leave, a gate failure). */
static void ea_leave(const ct_world_t *w, uint8_t why)
{
    gz_action_list_t al;
    size_t mark = h_mark(&N[SCRATCH]);
    int refused = 1;
    gz_action_list_init(&al, N[SCRATCH].slots, GZ_NODE_LIST_ACTIONS, N[SCRATCH].bytes, GZ_NODE_LIST_BYTES);
    if (why == GZ_XE_WHY_USER) why |= GZ_XE_WHY_CONFIRMED;
    CHECK(gz_xe_begin(ea_x(w), NULL, why, 0, &al, &refused) == GZ_OK && !refused);
    h_execute(&N[SCRATCH], &al);
    post(SCRATCH, mark);
    confirm(SCRATCH);
}

/* The leave as it runs on for a funding of the tag `tag` whose payouts are not held: begun at `t`, for the reason `why`. */
static int ea_runs_unheld(const ct_world_t *w, uint8_t tag, uint8_t why, uint32_t t)
{
    const gz_xe_t *x = ea_x(w);
    return x && x->have_plan && !x->have_held && x->plan.funding.txid[0] == tag && x->started && !x->ended && x->reason == why &&
           x->started_tip == t;
}

/* ---- single lines of it --------------------------------------------------------------------------------------------- */

static void ea_cases(const ct_world_t *w)
{
    gz_xe_t *x;
    size_t mark;
    uint32_t far;
    /* below B, B, and gone again before the next tip: it is what holds now that counts */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_word(0, EA_B - 1);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == -1);                                        /* kills ea-not-buried */
    ea_tip(EA_E + 2);
    ea_word(0, EA_B);
    ea_word(0, 0);
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == -1);                                        /* kills ea-latched */
    /* two of them buried: said, none starts; one withdrawn: the other's */
    ea_tip(EA_E + 3);
    ea_word(1, EA_B);
    mark = h_mark(&N[SCRATCH]);
    ea_word(2, EA_B);
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempts-conflict"));
    ea_answered(EA_E + 3);
    CHECK(ea_started(w) == -1);
    ea_tip(EA_E + 4);
    ea_word(2, 0);
    ea_answered(EA_E + 4);
    CHECK(ea_started(w) == 1);
    CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == 3);                   /* EA-3: a mistake would still be seen */
    /* the view was wrong: the right one's, also after a start (EA-2), and it stays */
    ea_tip(EA_E + 5);
    ea_word(1, 0);
    ea_answered(EA_E + 5);
    CHECK(ea_started(w) == 1);                                         /* nothing certain: it goes on */
    ea_tip(EA_E + 6);
    ea_word(0, EA_B);
    ea_answered(EA_E + 6);
    CHECK(ea_started(w) == 0);                                         /* kills ea-started-stays, ea-aside-no-tip */
    x = ea_x(w);
    CHECK(x && ea_exit_watches() == x->n_watches + 3);                 /* the first one's dropped; kills ea-aside-watches */
    ea_restart();
    CHECK(ea_started(w) == 0);                                         /* kills ea-load-changed */
    CHECK((x = ea_x(w)) != NULL && !x->ended);
    op_replay_end();
    /* a failed watch ("too deep", rev451a M-1) is a word nothing proved: it counts alone, gives way to a proved burial,
     * and is asked again, so that a later word replaces it */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    mark = h_mark(&N[SCRATCH]);
    ea_word(1, UINT32_MAX);
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-funded"));
    ea_tip(EA_E + 1);
    mark = h_mark(&N[SCRATCH]);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 1);                                         /* alone: its exit, as the table says */
    CHECK(ea_watch_set(mark, 1) == 1 && ea_watch_set(mark, 0) == 0);   /* asked again, it alone; kills ea-deep-not-asked */
    ea_tip(EA_E + 2);
    mark = h_mark(&N[SCRATCH]);
    ea_answered(EA_E + 2);
    CHECK(ea_watch_set(mark, 1) == 0);                                 /* once a failure; kills ea-deep-asked-always */
    mark = h_mark(&N[SCRATCH]);
    ea_word(0, EA_B);                                                  /* the funded one, proved, while the false word stands */
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-funded") && !h_said(&N[SCRATCH], mark, "exit-attempts-conflict"));
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == 0);                                         /* kills ea-deep-as-proved, ea-proved-first */
    ea_word(0, 0);                                                     /* reorganised out */
    ea_tip(EA_E + 3);
    ea_answered(EA_E + 3);
    CHECK(ea_started(w) == 1);                                         /* the unproved word alone again: its exit */
    mark = h_mark(&N[SCRATCH]);
    ea_word(2, UINT32_MAX);
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempts-conflict") && h_said(&N[SCRATCH], mark, " buried=2"));   /* two unproved: neither is certain */
    ea_synced(1);                                                      /* its watch, set again, found nothing: withdrawn */
    ea_tip(EA_E + 4);
    ea_answered(EA_E + 4);
    CHECK(ea_started(w) == 2);                                         /* kills ea-deep-latched */
    ea_word(2, EA_B);                                                  /* a proved word replaces the failed one */
    ea_synced(2);
    mark = h_mark(&N[SCRATCH]);
    ea_word(0, UINT32_MAX);
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-unproved"));         /* and is the certain one beside an unproved */
    ea_tip(EA_E + 5);
    ea_answered(EA_E + 5);
    CHECK(ea_started(w) == 2);
    CHECK(ea_watch_set(mark, 0) == 1 && ea_watch_set(mark, 2) == 0);   /* only the failed one; kills ea-deep-kept-asking */
    ea_restart();
    CHECK(ea_started(w) == 2);
    op_replay_end();
    /* rev451a L-1: the wait is said, a line when it begins and the item exit_not_started while it lasts */
    ea_begin(3);
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E - 1);
    ea_answered(EA_E - 1);
    CHECK(!h_said(&N[SCRATCH], mark, "exit-waits-attempt") && ea_items() == 0);   /* not before E */
    ea_tip(EA_E);
    ea_answered(EA_E);
    CHECK(h_said(&N[SCRATCH], mark, "exit-waits-attempt"));            /* kills ea-wait-no-line */
    CHECK(ea_items() == 1);                                            /* kills ea-wait-silent */
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(!h_said(&N[SCRATCH], mark, "exit-waits-attempt") && ea_items() == 1);   /* once */
    ea_leave(w, GZ_XE_WHY_USER);                                       /* the person leaves meanwhile */
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 2 && ea_items() == 0);                      /* an exit runs: withdrawn; kills ea-wait-kept */
    op_replay_end();
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    CHECK(ea_items() == 1);
    ea_word(0, EA_B);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 0 && ea_items() == 0);                      /* and when the funded one's starts */
    op_replay_end();
    /* rev451a L-2: Live for a funding whose payouts are not held here, an exit already begun on another attempt: set
     * aside, none starts (the table's first line) */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_word(1, EA_B);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 1);
    op_att(SCRATCH, EA_TAG[0])->used = 0;
    ea_report(w, GZ_FUND_R_LIVE, 0);
    ea_tip(EA_E + 2);
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == -1);                                        /* kills ea-live-unheld */
    CHECK((x = ea_x(w)) == NULL || !x->have_plan);
    ea_tip(EA_E + 3);
    ea_answered(EA_E + 3);
    CHECK(ea_started(w) == -1 && ea_items() == 1);                     /* and the person is told */
    op_replay_end();
    /* rev460e L-1: the same, and a plan can be made, since the round of that funding is held (the last one of the world,
     * whose payouts this journal has not): nothing starts by itself at E without payouts held, so the leave the person
     * gave at E goes on for the funding that is Live, wherever the tip is. So does one given below E (3), and the failed
     * gate's (4). And what was saved is read back at every start (rev460f M-1), also once that funding's payouts are
     * offered: they come after their exit's start, where no journal may have them, so they are not taken (no ack). */
    for (int k = 0; k < 5; k++) {
        const uint32_t t = k == 0 ? EA_E + 2 : k == 1 ? EA_E - 1 : EA_E - 60, from = k < 3 ? EA_E : EA_E - 100;
        const uint8_t why = k == 4 ? GZ_XE_WHY_GATE_FAILED : GZ_XE_WHY_USER;
        const uint8_t tag = op_round(1)->def.funding_txid[0];
        int live = -1;
        for (int i = 0; i < 4; i++) if (EA_TAG[i] == tag) live = i;
        CHECK(live >= 2);
        ea_begin(2);
        *op_round(SCRATCH) = *op_round(1);
        op_round(SCRATCH)->state = GZ_SIGN_ROUND_COMPLETE;            /* the world gave it up after its ack */
        ea_tip(from);
        ea_answered(from);
        ea_leave(w, why);
        CHECK((x = ea_x(w)) != NULL && x->reason == why && x->have_held && x->plan.funding.txid[0] == EA_TAG[1]);
        ea_report(w, GZ_FUND_R_LIVE, live);
        mark = h_mark(&N[SCRATCH]);
        op_own_key(w, SCRATCH);
        ea_tip(t);
        ea_answered(t);
        op_own_key(w, SCRATCH);
        CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-changed") && !h_said(&N[SCRATCH], mark, "exit-attempt-waits-end-date"));
        CHECK(ea_runs_unheld(w, tag, why, t));                         /* kills node-aside-unheld-lost */
        ea_restart();
        CHECK(ea_runs_unheld(w, tag, why, t));                         /* kills node-load-live-refused */
        ea_tip(t + 1);
        ea_answered(t + 1);
        CHECK(ea_runs_unheld(w, tag, why, t));
        {
            gz_xe_held_t *h = malloc(sizeof *h);
            CHECK(h != NULL && op_att(1, tag) != NULL && op_att(SCRATCH, tag) == NULL);
            if (h && op_att(1, tag)) {
                *h = op_att(1, tag)->held;
                CHECK(gz_xs_hold_attempt(N[SCRATCH].n, h) == 0 && op_att(SCRATCH, tag) == NULL);   /* kills node-hold-after-start */
            }
            free(h);
        }
        ea_restart();
        CHECK(ea_runs_unheld(w, tag, why, t));
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
    }
    /* rev451a L-3: the certain attempt has no plan and none can be made: said once, and the exit begun stays */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_word(1, EA_B);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 1);
    op_att(SCRATCH, EA_TAG[0])->have_plan = 0;
    ea_word(1, 0);
    ea_word(0, EA_B);
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E + 2);
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == 1 && h_said(&N[SCRATCH], mark, "exit-attempt-no-plan"));   /* kills ea-no-plan-silent */
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E + 3);
    ea_answered(EA_E + 3);
    CHECK(ea_started(w) == 1 && !h_said(&N[SCRATCH], mark, "exit-attempt-no-plan"));  /* kills ea-no-plan-repeated */
    op_replay_end();
    /* rev451a L-4: an exit begun before E for a reason of its own and changed to another attempt begins again at
     * once, with that reason; the gate's farther from E than the path is long (ea_near_end has the rest) */
    ea_begin(3);
    CHECK((x = ea_x(w)) != NULL);
    far = EA_E - 2u - (uint32_t)(x ? x->plan.n_steps * x->plan.c.A : 0);
    ea_tip(far);
    ea_answered(far);
    ea_leave(w, GZ_XE_WHY_GATE_FAILED);
    CHECK(ea_started(w) == 2);
    ea_answered(far);
    CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == 3);                   /* an exit runs: watched, also before E */
    ea_word(0, EA_B);
    ea_tip(far + 1);
    ea_answered(far + 1);
    CHECK(ea_started(w) == 0);                                         /* kills ea-reason-lost */
    CHECK((x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_GATE_FAILED);
    ea_restart();
    CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_GATE_FAILED);
    op_replay_end();
    /* rev451a L-5: the exit's place given back before the tip that would have dropped its attempts' watches */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == 3 && ea_items() == 1);
    {
        gz_node_t *c = N[SCRATCH].n;
        size_t i = (size_t)((const uint8_t *)ea_x(w) - (const uint8_t *)c->xs_mem) / c->xs_stride;
        memcpy(c->xs_ended[c->xs_ended_next++ % GZ_NODE_EXIT_PLANS], w->scope, 32);   /* as xs_retire_ended does */
        c->xs_used[i] = 0;
        ea_tip(EA_E + 1);
        ea_answered(EA_E + 1);
        CHECK(gz_xs_attempt_watches(c) == 0 && ea_exit_watches() == 0);   /* kills ea-orphan-watch */
        CHECK(ea_items() == 0);
        CHECK(gz_node_error_status(c) == GZ_OK);
    }
    op_replay_end();
    /* a Dead attempt whose funding the view says is buried: Dead is final, but it stays watched and is said, once */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_word(0, EA_B);
    ea_report(w, GZ_FUND_R_DEAD, 0);                                   /* buried, then (falsely) Dead */
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == 3);                   /* kills ea-dead-unwatched */
    CHECK(h_said(&N[SCRATCH], mark, "exit-dead-attempt-buried"));      /* kills ea-dead-buried-silent */
    CHECK(ea_started(w) == -1);                                        /* two left, neither buried */
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E + 2);
    ea_answered(EA_E + 2);
    CHECK(!h_said(&N[SCRATCH], mark, "exit-dead-attempt-buried"));     /* kills ea-dead-buried-repeated */
    ea_report(w, GZ_FUND_R_DEAD, 1);                                   /* Dead, then said buried */
    mark = h_mark(&N[SCRATCH]);
    ea_word(1, EA_B);
    CHECK(!h_said(&N[SCRATCH], mark, "exit-attempt-funded") && !h_said(&N[SCRATCH], mark, "exit-attempts-conflict"));   /* kills ea-dead-counted */
    ea_tip(EA_E + 3);
    ea_answered(EA_E + 3);
    CHECK(ea_started(w) == 2);                                         /* the only one left */
    CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == 3 && h_said(&N[SCRATCH], mark, "exit-dead-attempt-buried"));
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    op_replay_end();
    /* two attempts both said buried (D-b9b3-19, option (c)): the one whose burial is proved starts, and gives way under
     * EA-2; two proved start none */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_word(2, UINT32_MAX);
    mark = h_mark(&N[SCRATCH]);
    ea_word(1, EA_B);
    CHECK(!h_said(&N[SCRATCH], mark, "exit-attempts-conflict"));
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 1);                                         /* kills ea-proved-first, ea-deep-as-proved */
    mark = h_mark(&N[SCRATCH]);
    ea_word(0, EA_B);
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempts-conflict"));        /* two proved: nothing to choose by */
    ea_tip(EA_E + 2);
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == 1);                                         /* it goes on; kills ea-conflict */
    ea_word(1, 0);                                                     /* the first was the false one */
    ea_tip(EA_E + 3);
    ea_answered(EA_E + 3);
    CHECK(ea_started(w) == 0);                                         /* EA-2; kills ea-started-stays */
    ea_restart();
    CHECK(ea_started(w) == 0);
    op_replay_end();
    /* rev451b L-4: Live for a funding whose attempt is not held here, the engine with another attempt's plan: none
     * starts, whatever is said buried */
    ea_begin(3);
    op_att(SCRATCH, EA_TAG[0])->used = 0;
    ea_report(w, GZ_FUND_R_LIVE, 0);
    ea_tip(EA_E);
    ea_answered(EA_E);
    CHECK(ea_started(w) == -1 && gz_xs_attempt_watches(N[SCRATCH].n) == 0);
    ea_word(1, EA_B);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == -1);                                        /* kills ea-live-late, ea-other-plan */
    ea_restart();                                                      /* the journal has its payouts: held again */
    ea_tip(EA_E + 2);
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == 0);
    op_replay_end();
    /* the same, the engine with the plan of that funding: its exit, and no other's */
    ea_begin(3);
    ea_report(w, GZ_FUND_R_LIVE, 0);
    CHECK((x = ea_x(w)) != NULL && x->have_plan && x->plan.funding.txid[0] == EA_TAG[0]);
    op_att(SCRATCH, EA_TAG[0])->used = 0;
    ea_tip(EA_E);
    ea_answered(EA_E);
    CHECK(ea_started(w) == 0);
    op_replay_end();
    /* rev451b L-3: a second word of the same burial says nothing again */
    ea_begin(3);
    ea_tip(EA_E);
    ea_answered(EA_E);
    mark = h_mark(&N[SCRATCH]);
    ea_word(0, EA_B);
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-funded"));
    mark = h_mark(&N[SCRATCH]);
    ea_word(0, EA_B + 1);
    CHECK(!h_said(&N[SCRATCH], mark, "exit-attempt-funded"));          /* kills ea-said-again */
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 0);
    /* an exit that has ended and a host's are never set aside */
    {
        gz_status_t st = GZ_OK;
        x = ea_x(w);
        x->ended = 1;
        CHECK(gz_xe_set_aside(x, NULL, &st) == 0 && x->started && x->have_plan);   /* kills ea-aside-ended */
        x->ended = 0;
        x->plan.host = 1;
        CHECK(gz_xe_set_aside(x, NULL, &st) == 0 && x->started && x->have_plan);   /* kills ea-aside-host */
        x->plan.host = 0;
        /* a solo tree's walk goes with the exit it was of: the engine keeps it switched on, as new, and what that
         * channel owed is not the next one's */
        {
            gz_xe_solo_t *s = calloc(1, sizeof *s);
            if (!s) abort();
            s->params.stuck_conflict_blocks = 77;
            s->lim.stuck_blocks = 78;
            s->ready = s->late = 1;
            s->st[0].h = 9000;
            x->solo = s;
            gz_xe_set_owed(x, 41000);
            CHECK(gz_xe_set_aside(x, NULL, &st) == 1 && !x->started && !x->have_plan);
            CHECK(x->solo == s);                                       /* kills ea-aside-solo-off */
            CHECK(s->ready == 0 && s->late == 0 && s->st[0].h == 0 && !x->owed_known && x->owed_sat == 0);   /* kills ea-aside-solo, node-solo-state-kept, node-solo-owed-kept */
            CHECK(s->params.stuck_conflict_blocks == 77 && s->lim.stuck_blocks == 78);
            x->solo = NULL;
            free(s);
        }
    }
    op_replay_end();
    /* rev451b L-3: a Dead attempt's place is not used again while it is watched; a place taken has no watch */
    ea_begin(4);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_report(w, GZ_FUND_R_DEAD, 0);
    {
        gz_node_t *c = N[SCRATCH].n;
        gz_xe_held_t h = op_att(SCRATCH, EA_TAG[1])->held;
        memset(h.funding.txid, 0x5e, 32);
        CHECK(gz_xs_attempt_watches(c) == 4);
        CHECK(gz_xs_hold_attempt(c, &h) == 0);                         /* kills ea-place-watched */
        ea_report(w, GZ_FUND_R_LIVE, 1);
        ea_tip(EA_E + 1);
        ea_answered(EA_E + 1);
        CHECK(gz_xs_attempt_watches(c) == 0);
        op_att(SCRATCH, EA_TAG[0])->watched = 1;                       /* as a place's memory may be before its first use */
        op_att(SCRATCH, EA_TAG[0])->used = 0;
        CHECK(gz_xs_hold_attempt(c, &h) == 1);
        CHECK(gz_xs_attempt_watches(c) == 0);                          /* kills ea-place-fresh */
    }
    op_replay_end();
    /* the one funded has no plan of its own: none starts, and never another's */
    ea_begin(3);
    op_att(SCRATCH, EA_TAG[0])->have_plan = 0;
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_word(0, EA_B);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == -1);                                        /* kills ea-other-plan */
    op_replay_end();
    /* each attempt has its own E: from the first one on */
    ea_begin(3);
    x = ea_x(w);
    for (int a = 1; a < 3; a++) op_att(SCRATCH, EA_TAG[a])->plan.end_height += 50;
    x->plan.end_height += 50;
    ea_tip(EA_E);
    ea_answered(EA_E);
    CHECK(gz_xs_attempt_watches(N[SCRATCH].n) == 3);                   /* kills ea-own-date */
    ea_word(0, EA_B);
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 0);
    op_replay_end();
    /* the attempts' watches beside a full budget of the exits' own (rev439h L-1) */
    ea_begin(3);
    {
        gz_node_t *c = N[SCRATCH].n;
        gz_action_t a;
        for (uint32_t i = 0; i < GZ_NODE_EXIT_WATCHES; i++) {
            memset(&a, 0, sizeof a);
            a.kind = GZ_ACTION_WATCH_TX;
            memset(a.u.watch_tx.txid, 0xe1, 32);
            gz_put_u32(a.u.watch_tx.txid, i);
            a.u.watch_tx.depth = 1;
            if (gz_watch_note(c, &a, ENG_EXIT) != 1) break;
        }
        gz_put_u32(a.u.watch_tx.txid, 0xffffffffu);
        CHECK(gz_watch_note(c, &a, ENG_EXIT) < 0);
        ea_tip(EA_E);
        ea_answered(EA_E);
        CHECK(gz_node_error_status(c) == GZ_OK && gz_xs_attempt_watches(c) == 3);   /* kills ea-budget */
    }
    op_replay_end();
    /* a journal where a plan after the start names an attempt with no payouts on record is damage, as is the same plan */
    ea_begin(2);
    {
        gz_record_t p = *op_rec(GZ_XE_REC_PLAN, EA_TAG[0]);
        gz_batch_id_t at = {1, 999};
        x = ea_x(w);
        x->started = 1;
        CHECK(x->plan.funding.txid[0] == EA_TAG[1]);
        op_att(SCRATCH, EA_TAG[0])->used = 0;
        CHECK(gz_xs_load(N[SCRATCH].n, &p, at) == GZ_ERR_CORRUPT);     /* kills ea-load-unheld */
        p = *op_rec(GZ_XE_REC_PLAN, EA_TAG[1]);
        CHECK(gz_xs_load(N[SCRATCH].n, &p, at) == GZ_ERR_CORRUPT);     /* kills ea-load-same */
    }
    op_replay_end();
    /* and it stays damage beside a Live funding: that one's plan is taken, no other's without payouts, nor its own twice */
    ea_begin(3);
    {
        gz_node_t *c = N[SCRATCH].n;
        gz_record_t p = *op_rec(GZ_XE_REC_PLAN, EA_TAG[0]);
        gz_batch_id_t at = {1, 999};
        x = ea_x(w);
        x->started = 1;
        CHECK(x->plan.funding.txid[0] == EA_TAG[2]);
        for (int a = 0; a < 2; a++) op_att(SCRATCH, EA_TAG[a])->used = 0;
        c->xs_live[0].used = c->xs_live[0].has_funding = 1;
        memcpy(c->xs_live[0].scope, w->scope, 32);
        memset(c->xs_live[0].funding.txid, EA_TAG[1], 32);
        c->xs_live[0].funding.vout = x->plan.funding.vout;
        CHECK(gz_xs_load(c, &p, at) == GZ_ERR_CORRUPT);                /* kills node-load-live-any */
        CHECK(x->started && x->plan.funding.txid[0] == EA_TAG[2]);
        c->xs_live[0].has_funding = 0;                                 /* Live, its funding not on record: no word of whose */
        p = *op_rec(GZ_XE_REC_PLAN, EA_TAG[1]);
        CHECK(gz_xs_load(c, &p, at) == GZ_ERR_CORRUPT);                /* kills node-load-live-unsaid */
        c->xs_live[0].has_funding = 1;
        CHECK(gz_xs_load(c, &p, at) == GZ_OK);
        CHECK(!x->started && !x->have_held && x->plan.funding.txid[0] == EA_TAG[1]);
        x->started = 1;
        CHECK(gz_xs_load(c, &p, at) == GZ_ERR_CORRUPT);                /* its own, after its start */
    }
    op_replay_end();
}

/* ---- a member with a funded and a Dead attempt leaves before E ------------------------------------------------------ */

/* The person's leave as the program sends it (local-api.md 16.3): the preview, then the confirm that echoes its id.
 * The status the confirm was answered with. */
static int ea_leave_cmd(const ct_world_t *w)
{
    static const uint8_t zero[8];
    uint8_t id[16] = {0};
    h_arg_t a[3] = {{12, w->scope, 32}, {14, id, 16}, {16, zero, 8}};
    const h_t *h = &N[SCRATCH];
    size_t mark = h_mark(h);
    int got = 0;
    if (w_cmd(SCRATCH, GZ_CMD_LEAVE_ALONE_PREVIEW, a, 1) != 200) return -1;
    for (size_t i = mark; i < h->n_log && !got; i++) {
        const char *p = h->log[i].a.kind == GZ_ACTION_NOTIFY ? strstr(h->log[i].text, "\"preview_id\":\"") : NULL;
        unsigned v;
        if (!p) continue;
        for (got = 1, p += 14; got && got <= 16; got++) {
            if (sscanf(p + 2 * (got - 1), "%2x", &v) != 1) got = -1;
            else id[got - 1] = (uint8_t)v;
        }
    }
    return got == 17 ? w_cmd(SCRATCH, GZ_CMD_LEAVE_ALONE, a, 3) : -2;
}

/* The early leave (exit.md 6.3), the tip that goes back below E (6.4) and the choice of the attempt (d2-open.md 6.5)
 * in one member: it completed two attempts of its lobby, the host funded the older one, and the newer, whose plan the
 * engine took last, is Dead. Whichever comes first, the Dead or the person's leave, the exit that runs is the funded
 * attempt's, begun for the person's reason: over a restart, when the tip reaches E, and when it goes back below E.
 * A few blocks before E the host's own recovery may be under way; the member's node knows nothing of it, and the two
 * engines on one chain are HH-39k's. */
static void ea_leaves_early(const ct_world_t *w)
{
    gz_xe_t *x;
    uint32_t far;
    size_t mark;
    /* the Dead first, with the factory Live: the node's own command starts the funded attempt's exit */
    ea_begin(2);
    ea_report(w, GZ_FUND_R_LIVE, 0);
    ea_report(w, GZ_FUND_R_DEAD, 1);
    ea_tip(EA_E - 6);
    ea_answered(EA_E - 6);
    CHECK(ea_started(w) == -1);                                        /* nothing by itself below E */
    CHECK((x = ea_x(w)) != NULL && x->have_plan && x->plan.funding.txid[0] == EA_TAG[0]);   /* never the Dead one's plan */
    mark = h_mark(&N[SCRATCH]);
    CHECK(ea_leave_cmd(w) == 202);
    CHECK(ea_started(w) == 0);                                         /* the funded attempt's, by the node's own command; kills node-leave-unconfirmed */
    CHECK((x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER && x->started_tip == EA_E - 6);
    ea_answered(EA_E - 6);
    CHECK(gz_xe_step_state(x, 0) >= GZ_XE_ST_DUE);                     /* the path is begun, below E */
    CHECK(ea_leave_cmd(w) == -1);                                      /* once: a second preview is refused */
    ea_restart();
    CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_tip(EA_E - 3);                                                  /* and back below E */
    ea_answered(EA_E - 3);
    CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER);
    ea_restart();
    ea_tip(EA_E + 1);
    ea_answered(EA_E + 1);
    CHECK(ea_started(w) == 0 && ea_items() == 0);
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    op_replay_end();
    /* D-exitreorg-6: a source said a height past E, so the exit began by itself for its payouts; the chain is really
     * below E. The person may still leave, and the failed gate's own leave is still due: neither waits for E */
    for (int gate = 0; gate < 3; gate++) {                             /* 2: the gate, after the person's leave at the false tip */
        ea_begin(2);
        ea_report(w, GZ_FUND_R_LIVE, 0);
        ea_report(w, GZ_FUND_R_DEAD, 1);
        ea_tip(EA_E - 60);
        ea_answered(EA_E - 60);
        ea_tip(EA_E + 500);
        if (gate == 2) CHECK(ea_leave_cmd(w) == 202);                  /* before that tip's answers are in */
        ea_answered(EA_E + 500);
        CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == (gate == 2 ? GZ_XE_WHY_USER : GZ_XE_WHY_PAYOUT));
        if (gate) {
            CHECK(gz_xs_gate_failed(N[SCRATCH].n, w->scope) == 1);
            ea_tip(EA_E + 501);                                        /* still false: not now, and not forgotten */
            ea_answered(EA_E + 501);
            /* one block below E, then as near as the path is long: the payouts wait for E and no kickoff voids them */
            CHECK((x = ea_x(w)) != NULL && x->plan.n_steps * x->plan.c.A > 0);
            for (int near_e = 0; near_e < 2 && x; near_e++) {
                uint32_t t = EA_E - (near_e ? (uint32_t)(x->plan.n_steps * x->plan.c.A) : 1u);
                ea_tip(t);
                ea_answered(t);
                CHECK((x = ea_x(w)) != NULL && x->reason == (gate == 2 ? GZ_XE_WHY_USER : GZ_XE_WHY_PAYOUT) && x->started_tip == EA_E + 500);   /* kills node-gate-near-end */
                CHECK(x && x->st[0].state == 0 && gz_xe_step_state(x, 0) < GZ_XE_ST_SENT);   /* no kickoff sent */
            }
        } else {
            CHECK(ea_leave_cmd(w) == -1);                              /* the exit runs, as far as this node knows */
        }
        far = EA_E - 1u - (uint32_t)(x ? x->plan.n_steps * x->plan.c.A : 0);
        ea_tip(far);
        if (gate) CHECK((x = ea_x(w)) != NULL && x->started_tip == EA_E + 500);   /* its answers first; kills node-gate-unsynced */
        ea_answered(far);
        if (!gate) CHECK(ea_leave_cmd(w) == 202);                      /* kills node-leave-after-false-tip */
        CHECK((x = ea_x(w)) != NULL && x->started && x->reason == (gate ? GZ_XE_WHY_GATE_FAILED : GZ_XE_WHY_USER));   /* kills node-gate-after-false-tip, node-gate-lost, node-gate-lost-person */
        CHECK(x && x->started_tip == far);
        ea_restart();
        CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == (gate ? GZ_XE_WHY_GATE_FAILED : GZ_XE_WHY_USER));
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
    }
    /* the leave first, on the newest attempt, with no Live on record (an exit begun for a reason of its own, as the
     * failed gate's): that attempt is then Dead, and the exit is the funded one's from the next answered tip, still
     * below E and still the person's */
    ea_begin(2);
    ea_tip(EA_E - 6);
    ea_answered(EA_E - 6);
    ea_leave(w, GZ_XE_WHY_USER);
    CHECK(ea_started(w) == 1);
    ea_report(w, GZ_FUND_R_DEAD, 1);
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E - 5);
    ea_answered(EA_E - 5);
    CHECK(ea_started(w) == 0);                                         /* the only one left: no question whose */
    CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-changed"));
    CHECK((x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER && x->started_tip == EA_E - 5);
    ea_restart();
    CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER);
    ea_tip(EA_E);
    ea_answered(EA_E);
    ea_tip(EA_E - 2);                                                  /* back below E: nothing changes hands */
    ea_answered(EA_E - 2);
    ea_restart();
    CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER);
    mark = h_mark(&N[SCRATCH]);
    ea_tip(EA_E + 1);
    ea_word(1, EA_B);                                                  /* the Dead one said buried: said, and no more */
    ea_answered(EA_E + 1);
    ea_tip(EA_E + 2);
    ea_answered(EA_E + 2);
    CHECK(ea_started(w) == 0 && ea_items() == 0);
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    op_replay_end();
}

/* What the member's node has published of attempt a's tree so far. */
static size_t ea_kickoffs(size_t from)
{
    size_t n = 0;
    for (size_t i = from; i < N[SCRATCH].n_log; i++)
        n += N[SCRATCH].log[i].a.kind == GZ_ACTION_BROADCAST_PACKAGE || N[SCRATCH].log[i].a.kind == GZ_ACTION_BROADCAST;
    return n;
}

static int ea_gate_done(const ct_world_t *w)
{
    for (int k = 0; k < GZ_NODE_EXIT_PLANS; k++)
        if (N[SCRATCH].n->xs_gf[k].used && !memcmp(N[SCRATCH].n->xs_gf[k].scope, w->scope, 32)) return N[SCRATCH].n->xs_gf[k].done;
    return -1;
}

/* Three more exits of this node under way, as far as its budget counts (n), or gone again. */
static void ea_others(int n)
{
    gz_node_t *c = N[SCRATCH].n;
    for (size_t k = 0, had = 0; k < c->xs_cap; k++) {
        gz_xe_t *x = (gz_xe_t *)(void *)((uint8_t *)c->xs_mem + k * c->xs_stride);
        uint8_t scope[32];
        if (c->xs_used[k] && !(x->scope[0] == 0xd7 && x->scope[1] == 0xd8)) continue;
        c->xs_used[k] = 0;
        if (had++ >= (size_t)n) continue;
        memset(scope, 0xd7, sizeof scope);
        scope[1] = 0xd8;
        scope[2] = (uint8_t)k;
        CHECK(gz_xe_init(x, scope, NULL) == GZ_OK);
        x->started = 1;
        c->xs_used[k] = 1;
    }
}

/* An exit nobody confirms now begins near E in no way (spec/exit.md 6.3 step 0; rev460a L-2, L-3): a root kickoff there
 * voids the distribution, the one transaction that pays every member. Near: from the path's length, n x A blocks, below
 * E up to one below it. Each caller of the node: the failed gate's first leave, and the exit begun again after another
 * attempt's was set aside. It then waits for E, where the payouts go; and it is not forgotten, should the tip have lied. */
static void ea_near_end(const ct_world_t *w)
{
    gz_xe_t *x;
    size_t mark;
    uint32_t reach;
    ea_begin(2);
    CHECK((x = ea_x(w)) != NULL);
    reach = x ? (uint32_t)(x->plan.n_steps * x->plan.c.A) : 0;
    CHECK(reach > 1);
    op_replay_end();
    for (int k = 0; k < 3; k++) {                                      /* the gate's first: E - 1, E - n A, and one more */
        const uint32_t t = EA_E - (k == 0 ? 1u : reach + (k == 2));
        ea_begin(2);
        ea_report(w, GZ_FUND_R_LIVE, 0);
        ea_report(w, GZ_FUND_R_DEAD, 1);
        ea_tip(t - 1);
        ea_answered(t - 1);
        CHECK(gz_xs_gate_failed(N[SCRATCH].n, w->scope) == 1);
        mark = h_mark(&N[SCRATCH]);
        ea_tip(t);
        ea_answered(t);
        if (k == 2) {
            CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_GATE_FAILED);   /* one farther: at once; kills node-near-end-far */
            CHECK(ea_gate_done(w) == 1);
            op_replay_end();
            continue;
        }
        CHECK(ea_started(w) == -1);                                    /* kills node-gate-near-end */
        CHECK(ea_kickoffs(mark) == 0 && ea_gate_done(w) == 0);         /* kills node-gate-near-forgotten */
        CHECK(h_said(&N[SCRATCH], mark, "gate-failed-near-end-date"));
        mark = h_mark(&N[SCRATCH]);
        if (k == 1) {                                                  /* the tip had lied: due at once, from the true one */
            ea_tip(EA_E - reach - 20);
            ea_answered(EA_E - reach - 20);
            CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_GATE_FAILED && ea_gate_done(w) == 1);
        } else {
            ea_tip(EA_E);
            CHECK(!h_said(&N[SCRATCH], mark, "gate-failed-near-end-date"));   /* once */
            ea_answered(EA_E);
            CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->started_tip == EA_E);
            ea_tip(EA_E - 1);                                          /* a reorganisation of one block across E */
            ea_answered(EA_E - 1);
            CHECK((x = ea_x(w)) != NULL && gz_xe_step_state(x, 0) < GZ_XE_ST_SENT && x->st[0].state == 0);
        }
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
    }
    /* another attempt's exit set aside: begun at a tip at or above E, by the person (0) or the gate (1), or below it by
     * the gate (2) or the person (3). Only the last was confirmed below E, and goes on as the person said. The first
     * chose the payouts: however far below E the tip then is, no path begins for it unasked (spec/exit.md 6.4; rev460c
     * L-1), and the person may ask again. */
    for (int who = 0; who < 4; who++)
        for (int far = 0; far < 2; far++) {
            const int gate = who == 1 || who == 2, below = who >= 2;
            const uint32_t t = EA_E - (far ? reach + 1u : 1u);
            const uint8_t why = gate ? GZ_XE_WHY_GATE_FAILED : GZ_XE_WHY_USER;
            ea_begin(2);
            ea_tip(EA_E - reach - 30);
            ea_answered(EA_E - reach - 30);
            if (!below) ea_tip(EA_E + 40);
            if (gate) {
                CHECK(gz_xs_gate_failed(N[SCRATCH].n, w->scope) == 1);
                ea_tip(below ? EA_E - reach - 29 : EA_E + 41);
            } else {
                ea_leave(w, GZ_XE_WHY_USER);
            }
            CHECK(ea_started(w) == 1 && (x = ea_x(w)) != NULL && x->reason == why);
            ea_report(w, GZ_FUND_R_DEAD, 1);
            mark = h_mark(&N[SCRATCH]);
            ea_tip(t);
            CHECK(ea_started(w) == 1);
            ea_answered(t);
            CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-changed"));
            if (far && who == 0) {
                CHECK(ea_started(w) == -1 && ea_kickoffs(mark) == 0);  /* kills node-aside-end-begins */
                CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-waits-end-date") && (x = ea_x(w)) != NULL && x->st[0].state == 0);
                ea_restart();
                ea_tip(t + 1);
                ea_answered(t + 1);
                CHECK(ea_started(w) == -1 && ea_kickoffs(mark) == 0);  /* nor from the journal, nor at a later tip */
                ea_report(w, GZ_FUND_R_LIVE, 0);                       /* the command asks for a live factory */
                CHECK(ea_leave_cmd(w) == 202);                         /* asked now: at once */
                CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER && x->started_tip == t + 1);
                CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
                op_replay_end();
                continue;
            }
            if (far || who == 3) {
                CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == why && x->started_tip == t);   /* kills node-aside-person-refused */
                op_replay_end();
                continue;
            }
            CHECK(ea_started(w) == -1);                                /* kills node-gate-near-end, node-aside-always-confirmed */
            CHECK(h_said(&N[SCRATCH], mark, gate ? "exit-attempt-begin-refused" : "exit-attempt-waits-end-date") && (x = ea_x(w)) != NULL && x->st[0].state == 0);
            if (who == 0) {
                ea_tip(EA_E);
                ea_answered(EA_E);
                CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_PAYOUT);
            } else {                                                   /* the gate's is due again, once E is far */
                CHECK(ea_gate_done(w) == 0);
                ea_tip(EA_E - reach - 5);
                ea_answered(EA_E - reach - 5);
                CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_GATE_FAILED);   /* kills node-aside-gate-lost */
            }
            CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
            op_replay_end();
        }
    /* both attempts' own E count: a confirm at or above either one's is not one given below E. The exit set aside had an
     * E 50 sooner (the confirm at that exit's own end), or 50 later with the confirm 3 above this one's E, or exactly at
     * it (rev460d L1). The tip then is one below E, or farther than the path is long. */
    for (int k = 0; k < 6; k++) {
        static const uint32_t at[3] = {(uint32_t)-10, 3, 0};
        const int later = k % 3 != 0;
        const uint32_t by = later ? 50u : (uint32_t)-50, t = EA_E - (k < 3 ? 1u : reach + 1u);
        ea_begin(2);
        CHECK((x = ea_x(w)) != NULL && op_att(SCRATCH, EA_TAG[1]) != NULL);
        if (x) x->plan.end_height += by;
        if (op_att(SCRATCH, EA_TAG[1])) op_att(SCRATCH, EA_TAG[1])->plan.end_height += by;
        ea_tip(EA_E + at[k % 3]);
        ea_leave(w, GZ_XE_WHY_USER);
        CHECK(ea_x(w) && ea_x(w)->started && ea_x(w)->started_tip == EA_E + at[k % 3] && gz_xe_at_end(ea_x(w)) == !later);
        ea_report(w, GZ_FUND_R_DEAD, 1);
        mark = h_mark(&N[SCRATCH]);
        ea_tip(t);
        ea_answered(t);
        CHECK(h_said(&N[SCRATCH], mark, "exit-attempt-waits-end-date") && ea_started(w) == -1 && ea_kickoffs(mark) == 0);   /* kills node-aside-old-end, node-aside-end-confirmed, node-aside-at-end-confirmed */
        op_replay_end();
    }
    /* an exit that begins again is not one more against the budget of exits under way (rev460a L-1) */
    for (int gate = 0; gate < 2; gate++) {
        ea_begin(2);
        ea_report(w, GZ_FUND_R_LIVE, 0);
        ea_report(w, GZ_FUND_R_DEAD, 1);
        ea_tip(EA_E - reach - 40);
        ea_answered(EA_E - reach - 40);
        ea_tip(EA_E + 500);
        ea_answered(EA_E + 500);
        CHECK(ea_started(w) == 0 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_PAYOUT);
        if (gate) CHECK(gz_xs_gate_failed(N[SCRATCH].n, w->scope) == 1);
        ea_tip(EA_E - reach - 39);
        if (!gate) ea_answered(EA_E - reach - 39);
        ea_others(GZ_NODE_MAX_EXITS);                                  /* as many as may be: refused */
        if (gate) ea_answered(EA_E - reach - 39);
        else CHECK(ea_leave_cmd(w) == -1);
        CHECK((x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_PAYOUT);
        ea_others(GZ_NODE_MAX_EXITS - 1);
        if (gate) ea_answered(EA_E - reach - 39);
        else CHECK(ea_leave_cmd(w) == 202);                            /* kills node-leave-counts-itself */
        CHECK((x = ea_x(w)) != NULL && x->reason == (gate ? GZ_XE_WHY_GATE_FAILED : GZ_XE_WHY_USER));   /* kills node-gate-counts-itself */
        ea_others(0);
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
    }
    /* the person's leave begun below E stands for the failed gate's: that entry is done, its place free for the next */
    ea_begin(2);
    ea_report(w, GZ_FUND_R_LIVE, 0);
    ea_report(w, GZ_FUND_R_DEAD, 1);
    ea_tip(EA_E - reach - 6);
    ea_answered(EA_E - reach - 6);
    CHECK(ea_leave_cmd(w) == 202);
    CHECK(gz_xs_gate_failed(N[SCRATCH].n, w->scope) == 1 && ea_gate_done(w) == 0);
    ea_tip(EA_E - reach - 5);
    ea_answered(EA_E - reach - 5);
    CHECK(ea_gate_done(w) == 1 && (x = ea_x(w)) != NULL && x->reason == GZ_XE_WHY_USER);   /* kills node-at-end-any */
    op_replay_end();
}

/* ---- the exit and a breach's penalties in one member ------------------------------------------------------------------
 * The exit of the funded attempt (6.5) and the penalties sent again at every tip (spec/channel.md 10.3b) leave the same
 * node, on the same tips. A penalty spends an output of a revoked commitment, which no plan names: the two never spend
 * one output. But both watch the channel output: the revoked commitment took it, and from E the exit pays it out itself
 * (exit.md 6.4). So: while that commitment has it the exit leaves it alone, and claims it only once it is unspent; the
 * penalties go out all along; and an exit set aside for another attempt ends its own watch, never the channel part's. */
static void bk_rung(gz_ch_penalty_signed_t *q, uint8_t target, uint8_t htlc, const uint8_t prev[32], uint32_t vout,
                    uint32_t k, uint16_t len);
static struct {
    uint8_t chan[32], revoked[32];
    size_t pen, exit, both, freed;     /* inputs spent: of the revoked commitment, others, the channel output; watches freed */
    size_t told;                       /* the breach reported */
    uint32_t conf;                     /* how deep it is, 0: not in the chain */
    int path;                          /* the plan's own transactions are in the chain */
    gz_outpoint_t ask[32];             /* watches set, not answered yet */
    size_t n_ask;
} EB;

static int eb_is_chan(const gz_outpoint_t *o) { return o->vout == 0 && memcmp(o->txid, EB.chan, 32) == 0; }

static void eb_tx(const uint8_t *b, size_t len)
{
    size_t at = len > 5 && b[4] == 0 ? 6 : 4, n;
    CHECK(len > at + 41);
    if (len <= at + 41) return;
    for (n = b[at++]; n && at + 41 <= len; n--, at += 41u + b[at + 36]) {
        if (memcmp(b + at, EB.revoked, 32) == 0) EB.pen++;
        else EB.exit++;
        if (memcmp(b + at, EB.chan, 32) == 0 && memcmp(b + at + 32, "\0\0\0\0", 4) == 0) EB.both++;
    }
}

static void eb_on_action(void *hv, const gz_action_t *a)
{
    (void)hv;
    if (a->kind == GZ_ACTION_BROADCAST) eb_tx(a->u.broadcast.tx.data, a->u.broadcast.tx.len);
    if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) eb_tx(a->u.broadcast_package.txs.data, a->u.broadcast_package.parent_len);
    if (a->kind == GZ_ACTION_UNWATCH && !a->u.unwatch.is_tx)
        EB.freed += eb_is_chan(&a->u.unwatch.what) || memcmp(a->u.unwatch.what.txid, EB.revoked, 32) == 0;
    if (a->kind == GZ_ACTION_WATCH_OUTPOINT) {
        CHECK(EB.n_ask < 32);
        if (EB.n_ask < 32) EB.ask[EB.n_ask++] = a->u.watch_outpoint.outpoint;
    }
}

static void eb_word(const gz_outpoint_t *o, int kind, const uint8_t *by, uint32_t conf, uint32_t height)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = kind;
    c.outpoint = *o;
    if (by) memcpy(c.txid, by, 32);
    c.confirmations = conf;
    c.height = height;
    ea_event(&c);
}

/* What the chain has on output `o`, told to the node: the plan's own transactions, and the breach. */
static void eb_tell(const ct_world_t *w, const gz_outpoint_t *o)
{
    const gz_xe_plan_t *p = ea_x(w) ? &ea_x(w)->plan : NULL;
    if (eb_is_chan(o) && EB.conf) {
        EB.told++;
        eb_word(o, GZ_CHAIN_OUTPOINT_SPENT, EB.revoked, EB.conf, EA_E);
    }
    for (size_t i = 0; p && EB.path && i < p->n_nodes; i++) {
        const gz_xe_node_t *nd = &p->node[i];
        const int root = nd->parent == GZ_XE_FUNDING;
        if (memcmp(o->txid, root ? p->funding.txid : p->node[nd->parent].txid, 32) == 0
            && o->vout == (root ? p->funding.vout : nd->parent_vout))
            eb_word(o, GZ_CHAIN_OUTPOINT_SPENT, nd->txid, 1, EA_E);
    }
}

/* The plan's transactions confirmed, as the host or another member sent them. */
static void eb_path(const ct_world_t *w)
{
    const gz_xe_plan_t *p = &ea_x(w)->plan;
    EB.path = 1;
    for (size_t i = 0; i < p->n_nodes; i++) {
        gz_outpoint_t o = p->funding;
        if (p->node[i].parent != GZ_XE_FUNDING) {
            memcpy(o.txid, p->node[p->node[i].parent].txid, 32);
            o.vout = p->node[i].parent_vout;
        }
        eb_tell(w, &o);
    }
}

/* Every watch set so far answered, and what the answers make it watch. */
static void eb_answer(const ct_world_t *w, uint32_t height)
{
    for (int round = 0; round < 8 && EB.n_ask; round++) {
        gz_outpoint_t was[32];
        size_t n = EB.n_ask;
        memcpy(was, EB.ask, sizeof was);
        EB.n_ask = 0;
        for (size_t i = 0; i < n; i++) {
            eb_tell(w, &was[i]);
            eb_word(&was[i], GZ_CHAIN_WATCH_SYNCED, NULL, 0, height);
        }
    }
    CHECK(EB.n_ask == 0);
}

/* A tip and all its answers. The breach known (`pens`): every rung once for the tip, and once for each time the breach
 * is told again. The exit's own package goes out beside it, and takes the channel output only when `claims`. */
static void eb_tip(const ct_world_t *w, uint32_t height, int pens, int claims)
{
    size_t pen = EB.pen, exit = EB.exit, both = EB.both, told = EB.told;
    ea_tip(height);
    eb_answer(w, height);
    ea_answered(height);
    eb_answer(w, height);
    CHECK(EB.pen == pen + (pens ? GZ_CH_LADDER_RUNGS * (1 + EB.told - told) : 0));
    CHECK(EB.exit > exit);
    CHECK((EB.both > both) == claims);
    CHECK(EB.freed == 0);
}

/* The channel output spent by the revoked commitment; 0: reported unspent, that commitment gone. */
static void eb_breach(const ct_world_t *w, uint32_t conf)
{
    gz_outpoint_t o;
    memset(&o, 0, sizeof o);
    memcpy(o.txid, EB.chan, 32);
    EB.conf = conf;
    if (conf) eb_tell(w, &o);
    else eb_word(&o, GZ_CHAIN_OUTPOINT_UNSPENT, EB.revoked, 0, 0);
}

static void ea_breach(const ct_world_t *w)
{
    static gz_ch_penalty_signed_t pen[GZ_CH_LADDER_RUNGS];
    for (int changed = 0; changed < 2; changed++) {
        chp_chan_t *k = NULL;
        uint32_t h = EA_E;
        LG_NUM[SCRATCH] = 0;                                           /* another journal: its own numbers and acts */
        LG_NIDS[SCRATCH] = 0;
        ea_begin(2);
        for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
            if (N[SCRATCH].n->chp->ch[i].used && N[SCRATCH].n->chp->ch[i].fund_op.txid[0] == EA_TAG[0]) k = &N[SCRATCH].n->chp->ch[i];
        CHECK(k != NULL);
        if (!k) { op_replay_end(); return; }
        memset(&EB, 0, sizeof EB);
        memcpy(EB.chan, k->channel_id, 32);
        memset(EB.revoked, 0xb7, 32);
        for (uint32_t r = 0; r < GZ_CH_LADDER_RUNGS; r++) bk_rung(&pen[r], 0, 0, EB.revoked, 0, r, 297);
        CHECK(gz_chw_add(k->file, 0, pen, GZ_CH_LADDER_RUNGS) == GZ_CHW_OK);
        N[SCRATCH].on_action = eb_on_action;
        if (changed) {                                                 /* no Live on record: the chain view's word */
            ea_tip(h);
            ea_answered(h++);
            ea_word(0, EA_B);
        } else ea_report(w, GZ_FUND_R_LIVE, 0);
        eb_tip(w, h++, 0, 0);                                          /* the funding unspent: the distribution */
        CHECK(ea_started(w) == 0);
        eb_path(w);
        eb_tip(w, h++, 0, 1);                                          /* the channel output is there: paid out */
        eb_breach(w, 1);                                               /* the host's old commitment took it instead */
        CHECK(k->n_breach == 1 && EB.pen == GZ_CH_LADDER_RUNGS);
        eb_tip(w, h++, 1, 0);
        if (changed) {                                                 /* the funding was the other's: the exit changes */
            size_t mark = h_mark(&N[SCRATCH]);
            ea_word(0, 0);
            ea_word(1, EA_B);
            EB.path = 0;
            eb_tip(w, h++, 1, 0);
            CHECK(ea_started(w) == 1 && h_said(&N[SCRATCH], mark, "exit-attempt-changed"));
        }
        eb_breach(w, 0);                                               /* reorganised out: kept, and sent at every tip */
        eb_tip(w, h++, 1, !changed);
        eb_breach(w, 1);                                               /* and back: the report still reaches the channel */
        eb_tip(w, h++, 1, 0);
        CHECK(ea_started(w) == changed && k->n_breach == 1);
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        N[SCRATCH].on_action = NULL;
        op_replay_end();
    }
}

/* ---- the model ------------------------------------------------------------------------------------------------------ */

static uint32_t EA_SEED;
static uint32_t ea_rnd(uint32_t n)
{
    EA_SEED ^= EA_SEED << 13;
    EA_SEED ^= EA_SEED >> 17;
    EA_SEED ^= EA_SEED << 5;
    return EA_SEED % n;
}

typedef struct { int right, none, sole, wrong, changed, restarts, lies, deep, kept, asked, not_live, live; } ea_count_t;

/* One lobby. The chain: attempt `f` funded, or none; before it perhaps another one mined and reorganised out, below B.
 * The view answers when it likes, may put an attempt's word off, and may claim a false burial for some tips: a proved
 * one, which it withdraws, or a failed watch ("too deep", rev451a M-1), which it withdraws or keeps to the end. A
 * failed watch says no more until the node sets it again, as the chain view's does (action.h); a true burial is
 * always proved: nothing honest is deeper than the view follows. The funding engine says Dead of the others in any
 * order once f is buried, and Live of f, "not live", or nothing. */
static void ea_run(const ct_world_t *w, ea_count_t *t)
{
    int n = 1 + (int)ea_rnd(4), f = (int)ea_rnd(5) ? (int)ea_rnd((uint32_t)n) : -1, g = -1, lie = -1, elsewhere;
    int dead_at[4], told_dead[4] = {0}, told[4], failed[4] = {0}, live_at = -1, how, lied = 0, sole = -1, was = -1;
    int lie_deep = 0, lie_kept = 0;
    uint32_t start = EA_E - 12 + ea_rnd(24), mined = start - 8 + ea_rnd(24), gone = 0, lie_from = 0, lie_to = 0, stop, late, h;
    for (int a = 0; a < 4; a++) told[a] = 0;
    elsewhere = f < 0 && ea_rnd(2);
    if (n > 1 && f >= 0 && !ea_rnd(3)) {                               /* another one first, for fewer than B blocks */
        g = (f + 1 + (int)ea_rnd((uint32_t)n - 1u)) % n;
        gone = mined + 1 + ea_rnd(EA_B - 1);
    }
    if (n > 1 && !ea_rnd(3)) {                                         /* a false burial */
        lie = (int)ea_rnd((uint32_t)n);
        if (lie == f) lie = -1;
        lie_from = EA_E - 2 + ea_rnd(16);
        lie_to = lie_from + 1 + ea_rnd(10);
        lie_deep = lie >= 0 && ea_rnd(2);
        lie_kept = lie_deep && !ea_rnd(2);
    }
    late = ea_rnd(4);
    for (int a = 0; a < 4; a++) dead_at[a] = ea_rnd(3) ? (int)((gone ? gone : mined) + EA_B + ea_rnd(16)) : -1;
    how = (int)ea_rnd(3);                                              /* 0 nothing, 1 Live, 2 "not live" */
    if (f >= 0 && how) live_at = (int)((gone ? gone : mined) + EA_B + ea_rnd(20));
    stop = EA_E + 45;
    ea_begin(n);
    for (h = start; h <= stop; h++) {
        int honest = h > EA_E + 36, answers = honest || ea_rnd(4) >= late, restart = !honest && !ea_rnd(12);
        uint32_t at = gone && h >= gone ? gone : mined;
        int now = f < 0 ? -1 : gone && h < gone ? g : f, alive = 0, st;
        ea_tip(h);
        if (restart && ea_rnd(2)) {                                    /* between a tip and its answers */
            ea_restart();
            memset(told, 0, sizeof told);
            memset(failed, 0, sizeof failed);
            t->restarts++;
            restart = 0;
            ea_tip(h);
        }
        for (int i = 0; i < 2; i++) {                                  /* the funding engine, before or after the view */
            if ((int)ea_rnd(2) == i || i == 1) {
                for (int a = 0; a < n; a++)
                    if (!told_dead[a] && a != f && dead_at[a] >= 0 && (int)h >= dead_at[a] && (f >= 0 || elsewhere)) {
                        ea_report(w, GZ_FUND_R_DEAD, a);
                        told_dead[a] = 1;
                    }
                if (live_at >= 0 && (int)h >= live_at) {
                    ea_report(w, how == 1 ? GZ_FUND_R_LIVE : GZ_FUND_R_NOT_LIVE, f);
                    if (how == 1) t->live++; else t->not_live++;
                    live_at = -1;
                }
            }
        }
        for (int a = 0; a < n && answers; a++) {
            const xs_att_t *q = op_att(SCRATCH, EA_TAG[a]);
            uint32_t conf = a == now && h >= at ? h - at + 1 : 0;
            int again;
            if (a == lie && h >= lie_from && (lie_kept || (h < lie_to && !honest)))
                conf = lie_deep ? UINT32_MAX : EA_B + (h - lie_from), lied = 1;
            if (!q || !q->watched) { told[a] = failed[a] = 0; continue; }
            if (failed[a] && q->again != 2) continue;                  /* failed: not asked again until it is set again */
            if (!honest && !ea_rnd(6)) continue;                       /* this one put off */
            again = failed[a];
            t->asked += again;
            if (again) failed[a] = told[a] = 0;
            if (conf == UINT32_MAX) {
                ea_word(a, conf);
                failed[a] = 1;
                continue;
            }
            if (conf || told[a]) ea_word(a, conf);
            if (again) ea_synced(a);                                   /* set again: its first answer, the truth or nothing */
            told[a] = conf != 0;
        }
        for (int a = 0; a < n; a++) if (!told_dead[a]) alive++, sole = a;
        if (answers) ea_answered(h);
        st = ea_started(w);
        CHECK(st >= -1);
        if (st >= 0) CHECK(h >= EA_E);
        /* no other's than the funded one's, but on a false word, or as the only one left */
        /* (the false word excuses the start on the attempt it named, and no other: rev451b N-2) */
        if (st >= 0 && st != f) CHECK((lied && st == lie) || (alive == 1 && sole == st) || (n == 1 || f < 0));   /* kills ea-dead-plan, ea-one-left */
        if (st >= 0 && f < 0 && !(lied && st == lie) && st != was) CHECK(alive == 1);
        if (was >= 0) CHECK(st >= 0);                                  /* an exit begun is only ever changed */
        if (was >= 0 && st != was) t->changed++;
        if (st >= 0 && f >= 0 && st != f && st != was) t->wrong++;
        was = st;
        if (restart) {
            ea_restart();
            memset(told, 0, sizeof told);
            memset(failed, 0, sizeof failed);
            t->restarts++;
            CHECK(ea_started(w) == was);                               /* kills ea-load-changed */
        }
    }
    /* always, in the end, also beside a failed watch that is kept; kills ea-started-stays, ea-deep-as-proved */
    if (f >= 0) CHECK(was == f);
    if (f >= 0 && was != f) printf("    model: n %d funded %d, exit %d (lie %d)\n", n, f, was, lie);
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    t->lies += lied;
    t->deep += lied && lie_deep;
    t->kept += lied && lie_kept && f >= 0;
    if (f >= 0) t->right += was == f;
    else if (was < 0) t->none++;
    else t->sole++;
    op_replay_end();
}

static void op_e_model(const ct_world_t *w)
{
    ea_count_t t;
    memset(&t, 0, sizeof t);
    EA_SEED = 0x20261229u;
    for (int i = 0; i < EA_RUNS; i++) ea_run(w, &t);
    printf("  whose exit: %d runs, %d the funded one's, %d none funded and none started, %d the only one left; "
           "%d wrong starts, %d changes, %d false burials (%d of them a failed watch, %d kept beside a funded one, "
           "%d asked again), %d Live, %d not live, %d restarts\n",
           EA_RUNS, t.right, t.none, t.sole, t.wrong, t.changed, t.lies, t.deep, t.kept, t.asked, t.live, t.not_live,
           t.restarts);
    /* the runs reached what they are for */
    if (EA_ALL) CHECK(t.none && t.sole && t.wrong && t.changed >= t.wrong && t.lies && t.live && t.not_live && t.restarts);
    if (EA_ALL) CHECK(t.deep && t.deep < t.lies && t.kept && t.asked);
}

static void op_at_e(const ct_world_t *w)
{
    for (int n = 1; n <= 3 + EA_ALL; n++)
        for (int late = 0; late < 2; late++) ea_table_run(w, n, late);
    ea_cases(w);
    ea_leaves_early(w);
    ea_near_end(w);
    ea_breach(w);
}

static void ea_body(const ct_world_t *w)
{
    op_world(w);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
    N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
    CT_XMEM = calloc(1, gz_node_exit_size());
    CHECK(gz_xs_init(N[1].n) == GZ_OK);
    N[1].n->xs_att_cap = GZ_NODE_MAX_CHANNELS;
    for (int a = 0; a < 4; a++) {
        if (a) {
            op_next(w, EA_TAG[a]);
            CHECK(op_reserve() == 1);
        }
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
        CHECK(op_complete(w, 1) == 1);
        EA_UPTO[a + 1] = N[1].n_batches;
        op_withheld();
    }
    {
        const gz_xe_t *x = gz_xs_find(N[1].n, w->scope);
        CHECK(x && x->have_plan);
        EA_E = x ? x->plan.end_height : 0;
        EA_B = x ? x->plan.c.B : 1;
    }
    if (EA_ALL) {
        const char *e = getenv("GZ_EA_RUNS");
        EA_RUNS = EA_ARG_RUNS > 0 ? EA_ARG_RUNS : e ? atoi(e) : 400;
    } else {
        EA_RUNS = 12;
    }
    op_at_e(w);
    op_e_model(w);
    free(CT_XMEM);
    CT_XMEM = NULL;
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = N[1].n->xs_mem = NULL;
    N[1].n->xs_cap = N[1].n->xs_att_cap = 0;
    memset(N[1].n->xs_used, 0, sizeof N[1].n->xs_used);
}

/* `test_node_lobby exit-choice` */
static void test_exit_choice(void)
{
    EA_ALL = 1;
    CT_BODY = ea_body;
    zd_gate_at(2);
    CT_BODY = NULL;
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);
    EA_ALL = 0;
}

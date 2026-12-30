/* The host's recovery in a design-2 solo tree (core/exit/exit_hostrec.c; docs/design-2026-12/HOST-RECOVERY.md):
 *   (no argument)        the rules one by one, then 60 random worlds of each kind
 *   hostile [N]          the random worlds alone, N of each kind (default 300; the hostile suite's HH-35)
 * Each mutant of tests/exit/exit_mutants.d/host-recovery.txt is named beside the assertion that kills it. */
#include "hostrec_world.h"

static const uint32_t FORCE_BY = E0 - 2u - 3u * 6u - 8u;   /* exit.md 4.4a at depth 2: E - 28 */

/* ---- running the host ------------------------------------------------------ */

typedef struct { uint32_t crash, lose; } luck_t;          /* percent: cut off at an action; a send that never arrives */

/* One round of the engine at the present view. */
static void host_run(luck_t l)
{
    gz_xhr_act_t a;
    uint32_t guard = 0;
    gz_xhr_round(&H.x);
    while (gz_xhr_next(&H.x, &H.view, &a) != GZ_XHR_NONE) {
        uint32_t m = a.member;
        if (++guard > 5000) { CHECK(!"the round ends"); return; }   /* Kills hr-no-date. */
        if (a.kind == GZ_XHR_SAVE) {
            uint32_t how = pct(l.crash) ? 1u + rnd(3) : 0;
            if (how == 1) { host_restart(); continue; }    /* cut off before the write */
            H.rec_len = gz_xhr_encode(&H.x, H.rec, sizeof H.rec);
            CHECK(H.rec_len != 0);
            if (how == 2) { host_restart(); continue; }    /* after it, before the engine heard */
            gz_xhr_saved(&H.x);
            if (how == 3) host_restart();
            continue;
        }
        if (a.kind == GZ_XHR_STOP) {
            CHECK(H.x.m[m].started_at != 0);
            H.stops++;
            if (!pct(l.lose)) { H.stopped[m] = 1; read_chan(m); }
        } else if (a.kind == GZ_XHR_NOTICE) {
            H.notices[m]++;
            if (!H.told_at[m]) H.told_at[m] = CH.tip;
            H.from[m] = a.force_from;
            CHECK(a.force_from <= a.force_by && a.force_by <= FORCE_BY + 18u);
            CHECK(H.x.m[m].started_at || H.view.t_dl <= a.force_by);   /* never too late to force. Kills hr-notice-past. */
        } else if (a.kind == GZ_XHR_LOSS) {
            H.losses[m]++;
            H.lost[m] = 1;
            H.loss_at[m] = a.height;
            CHECK_EQ(a.capacity, CAP);
            CHECK_EQ(a.balance, H.ch[m].balance);          /* Kills hr-loss-balance. */
        } else if (a.kind == GZ_XHR_LOSS_VOID) {
            H.voids[m]++;
            H.lost[m] = 0;
        } else if (a.kind == GZ_XHR_ALERT) {
            H.alerts[m]++;
            H.why[m] = a.why;
        } else {
            uint32_t e = check_send(&a);
            CHECK(a.kind == GZ_XHR_SEND);
            H.sends++;
            if (!pct(l.lose)) (void)offer(e);
        }
        if (pct(l.crash)) host_restart();
    }
    for (uint32_t m = 0; m < NM; m++) {
        uint32_t s = H.x.m[m].started_at;
        if (s && !H.started[m]) {
            H.started[m] = s;
            CHECK(H.notices[m] != 0 || H.now[m]);          /* nobody is forced out untold */
            CHECK(H.now[m] || (s >= PLAN.wind_down && s - H.x.m[m].noticed_at >= 144u));   /* Kills hr-no-lead. */
            CHECK(H.now[m] || H.far || s - H.told_at[m] >= 144u);   /* the true lead, whole */
        }
    }
}

static const luck_t FAIR = { 0, 0 };

/* n blocks with a fair miner and an honest source, the host running at each. */
static void fair_blocks(uint32_t n)
{
    while (n--) { mine(100, 1); read_view(0, 1); host_run(FAIR); }
}

static void put_conf(uint32_t op, uint8_t kind, uint32_t m, uint32_t v, uint32_t k, uint32_t at)
{
    for (uint32_t e = 0; e < NENT; e++)
        if (ENT[e].op == op && ENT[e].kind == kind && ENT[e].m == m && ENT[e].v == v && ENT[e].k == k) {
            CH.conf[op] = (int32_t)e; CH.at[op] = at;
            return;
        }
    abort();
}

/* ---- the plan ---------------------------------------------------------------- */

static void test_plan(void)
{
    gz_xhr_err_t e;
    CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_OK);
    CHECK_EQ(PLAN.n, NM);
    CHECK_EQ(PLAN.n_nodes, NN);
    CHECK_EQ(PLAN.k.S_spare, 0);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(PLAN.seat[m].capacity, CAP); CHECK_EQ(PLAN.seat[m].depth, 2); }
    for (uint32_t i = 0; i < NN; i++) { CHECK_EQ(PLAN.node[i].fee, 17); CHECK_EQ(PLAN.node[i].vsize, 167); }
    /* the last start is the placement's limit */
    CHECK_EQ(make_plan(FORCE_BY + 1u), GZ_XHR_E_DATES);    /* Kills hr-plan-dates. */
    CHECK_EQ(PLAN.n, 0);
    CHECK_EQ(make_plan(0), GZ_XHR_E_DATES);
    /* only a solo tree */
    TREE.leaf_form = 0;
    CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_FORM);          /* Kills hr-plan-form. */
    TREE.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    /* every signature is checked, each node's own */
    for (uint32_t i = 0; i < NN; i++) {
        SIGS[i][5] ^= 1;
        CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_SIGNATURE); /* Kills hr-plan-verify. */
        SIGS[i][5] ^= 1;
    }
    /* bytes that are not the recorded transaction */
    TREE.node[1].txid[0] ^= 1;
    e = make_plan(FORCE_BY);
    CHECK_EQ(e, GZ_XHR_E_TREE);                            /* Kills hr-plan-txid. */
    TREE.node[1].txid[0] ^= 1;
    TREE.node[2].parent_vout ^= 1;
    CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_TREE);          /* Kills hr-plan-parent. */
    TREE.node[2].parent_vout ^= 1;
    /* a channel seat that is not a channel output, or is another member's */
    {
        uint8_t was = TREE.chan_vout[1];
        TREE.chan_vout[1] = (uint8_t)(TREE.node[TREE.leaf_state[1]].n_out - 1u);
        CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_TREE);      /* Kills hr-plan-seat-kind. */
        TREE.chan_vout[1] = TREE.chan_vout[0];
        CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_TREE);      /* Kills hr-plan-seat-twice. */
        TREE.chan_vout[1] = was;
    }
    CHECK_EQ(gz_xhr_plan(SCOPE, &TREE, (const uint8_t(*)[64])SIGS, &PS, (const uint8_t(*)[34])SCR, NULL, 0, FORCE_BY, &KK,
                         fake_verify, NULL, &PLAN), GZ_XHR_E_ARGUMENT);
    /* the payouts: this tree's, each shared output once */
    PS.n--;
    CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_PAYOUTS);       /* Kills hr-plan-payout-count. */
    PS.n++;
    {
        static gz_payout_t was;
        was = PS.p[PS.n - 1u];
        PS.p[PS.n - 1u] = PS.p[PS.n - 2u];
        CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_PAYOUTS);   /* Kills hr-plan-payout-twice. */
        PS.p[PS.n - 1u] = was;
        PS.p[PS.n - 1u].spent_txid[0] ^= 1;
        CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_E_PAYOUTS);   /* Kills hr-plan-payout-input. */
        PS.p[PS.n - 1u] = was;
    }
    CHECK_EQ(make_plan(FORCE_BY), GZ_XHR_OK);
}

/* ---- everybody gone: the whole recovery, block by block, to the satoshi ------ */

static void test_vanished(void)
{
    ledger_t l;
    gz_xhr_where_t w;
    uint32_t due = FORCE_BY - 144u - 1008u, h;
    chain_new(due - 1u);
    host_new(FORCE_BY);
    read_view(0, 1);
    host_run(FAIR);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(H.notices[m], 0);
    fair_blocks(1);
    CHECK_EQ(CH.tip, due);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(H.notices[m], 1); CHECK_EQ(H.x.m[m].noticed_at, due); }   /* Kills hr-notice-late. */
    fair_blocks(FORCE_BY - 1u - CH.tip);
    CHECK_EQ(H.sends, 0);                                  /* Kills hr-start-early. */
    CHECK_EQ(H.stops, 0);
    fair_blocks(1);                                        /* the one block it may start in (D-hostrec-2) */
    CHECK_EQ(CH.tip, FORCE_BY);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(H.started[m], FORCE_BY); CHECK_EQ(H.notices[m], 1); }   /* Kills hr-last-block. */
    CHECK_EQ(H.sends, 1);                                  /* the root alone: one level at a time. Kills hr-two-levels. */
    CHECK_EQ(H.stops, NM);                                 /* Kills hr-no-stop. */
    fair_blocks(1);
    CHECK_EQ(CH.at[0], FORCE_BY + 1u);
    CHECK_EQ(H.sends, 1u + 3u);                            /* the root again, both lower steps. Kills hr-no-resend. */
    fair_blocks(1);
    CHECK_EQ(H.sends, 4u + 3u + 4u);
    fair_blocks(1);
    h = CH.tip;
    CHECK_EQ(h, FORCE_BY + 3u);                            /* three blocks; it had until E - 2 */
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(CH.at[NN + m], h);
    l = ledger();
    CHECK_EQ(l.total, 401783);
    CHECK_EQ(l.host[0] + l.host[1] + l.host[2] + l.host[3], 400000);
    CHECK_EQ(l.fees + l.anchors, 1783);
    CHECK_EQ(l.fees, 3 * 17 + 4 * 13);
    CHECK_EQ(l.anchors, 7 * 240);
    CHECK_EQ(l.tree + l.close, 0);
    for (uint32_t m = 0; m < NM; m++) {
        CHECK(gz_xhr_where(&H.x, &H.view, m, &w));
        CHECK_EQ(w.place, GZ_XHR_AT_LOCAL);
        CHECK_EQ(w.value, 100000);
        CHECK_EQ(w.spend_from, h + 144u);                  /* Kills hr-local-delay. */
        CHECK(!w.final);
        CHECK(memcmp(w.txid, HC[m][0][0].txid, 32) == 0 && w.vout == 0);
    }
    /* E passes: the payouts find nothing left */
    while (CH.tip < h + 142u) { push_payouts(); fair_blocks(1); }
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w) && !w.final);   /* Kills hr-final-early. */
    h = H.sends;
    fair_blocks(1);
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w) && w.final);  /* 144 deep */
    CHECK_EQ(H.sends, h);                                  /* and done. Kills hr-send-forever. */
    l = ledger();
    CHECK_EQ(l.host[0] + l.host[1] + l.host[2] + l.host[3], 400000);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(H.losses[m], 0); CHECK_EQ(H.alerts[m], 0); }
}

/* ---- dates --------------------------------------------------------------------- */

static void noticed_long_ago(void)
{
    for (uint32_t m = 0; m < NM; m++) { H.x.m[m].noticed_at = H.told_at[m] = 1; H.x.m[m].told = 1; H.notices[m] = 1; }
}

static void test_dates(void)
{
    /* a host that wakes one block too late: nothing starts, the loss is recorded once, and the members are paid at E */
    chain_new(FORCE_BY - 300u);
    host_new(FORCE_BY);
    read_view(0, 1);
    host_run(FAIR);
    while (CH.tip < FORCE_BY + 1u) mine(100, 1);
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.sends, 0);                                  /* Kills hr-start-late. */
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(H.losses[m], 1); CHECK_EQ(H.loss_at[m], FORCE_BY + 1u); }   /* Kills hr-no-loss. */
    while (CH.tip < E0 + 150u) { push_payouts(); fair_blocks(1); }
    CHECK_EQ(H.sends, 0);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(H.losses[m], 1);
    CHECK_EQ(ledger().member[0], 100380);
    CHECK_EQ(ledger().host[0], 0);

    /* the last block it may start in is not yet a loss */
    chain_new(FORCE_BY);
    host_new(FORCE_BY);
    noticed_long_ago();
    H.lost_mem[1] = 1;
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.losses[1], 0);                              /* Kills hr-loss-early. */
    CHECK_EQ(H.started[0], FORCE_BY);

    /* others' steps on chain leave more time: the date follows the steps still missing */
    chain_new(FORCE_BY + 6u);
    CH.conf[0] = 0; CH.at[0] = FORCE_BY - 10u;
    host_new(FORCE_BY);
    read_view(0, 1);
    CHECK_EQ(gz_xhr_force_by(&H.x, &H.view, 0), FORCE_BY + 6u);   /* Kills hr-steps-missing. */
    noticed_long_ago();
    host_run(FAIR);
    CHECK_EQ(H.started[2], FORCE_BY + 6u);

    /* a late notice: the lead is whole, whatever the wind-down says */
    chain_new(FORCE_BY - 200u);
    host_new(FORCE_BY - 190u);
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.notices[0], 1);
    fair_blocks(143);
    CHECK_EQ(H.started[0], 0);
    fair_blocks(1);
    CHECK_EQ(H.started[0], FORCE_BY - 56u);

    /* a failed channel or a close request does not wait: neither the wind-down nor the lead; the others do */
    chain_new(FORCE_BY - 5000u);
    host_new(FORCE_BY);
    H.now[2] = 1;
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.started[2], CH.tip);                        /* Kills hr-now. */
    CHECK_EQ(H.notices[2], 1);
    CHECK_EQ(H.started[0], 0);
    CHECK_EQ(H.notices[0], 0);
    fair_blocks(4);
    CHECK_EQ(CH.conf[NN + 0], -1);
    CHECK_EQ(ENT[CH.conf[NN + 2]].kind, K_HOSTC);
    CHECK_EQ(ledger().host[2], 100000);

    /* a silent source delays no start (exit.md 4.6); before the funding confirms nothing is decided */
    for (int i = 0; i < 2; i++) {
        chain_new(FORCE_BY);
        host_new(FORCE_BY);
        noticed_long_ago();
        read_view(0, i);
        if (i) H.view.funding_height = 0;
        host_run(FAIR);
        CHECK_EQ(H.started[0], i ? 0 : FORCE_BY);          /* Kills hr-unfunded, hr-silent-start. */
    }
    /* but not one for a factory it shows closed */
    chain_new(FORCE_BY);
    for (uint32_t e = 0; e < NENT; e++) if (ENT[e].kind == K_CLOSE) { CH.conf[0] = (int32_t)e; CH.at[0] = FORCE_BY - 500u; }
    host_new(FORCE_BY);
    noticed_long_ago();
    read_view(0, 0);
    host_run(FAIR);
    CHECK_EQ(H.started[0], 0);                             /* Kills hr-silent-closed. */
}

/* ---- heights that are wrong ------------------------------------------------------------- */

/* A new world noticed (or not) at the true tip `at`, wind-down `wd`. */
static void fresh(uint32_t at, uint32_t wd)
{
    chain_new(at);
    host_new(wd);
    read_view(0, 1);
}

static void test_wrong_heights(void)
{
    /* rev443a M-3: the source's tip moves no date, neither a tip that is too far nor one that lags */
    fresh(FORCE_BY - 1300u, FORCE_BY - 100u);
    H.view.tip += 5000u;
    host_run(FAIR);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(H.notices[m], 0); CHECK_EQ(H.losses[m], 0); }   /* Kills hr-notice-tip, hr-loss-tip. */
    mine(100, 1); CH.tip += 200u;
    read_view(0, 1);
    host_run(FAIR);
    CH.tip = FORCE_BY - 100u;
    read_view(90, 1);                                      /* 90 blocks behind, and it says it is synced */
    host_run(FAIR);
    CHECK_EQ(H.started[0], FORCE_BY - 100u);               /* Kills hr-start-tip. */
    fresh(FORCE_BY - 1300u, FORCE_BY - 100u);

    /* rev443a M-2, rev443b M-1: T_dl itself too far once, past the last start, before the notice was due. The loss it
     * records is withdrawn, the notice is given, and the start comes after the whole lead */
    fresh(E0 - 428u, E0 - 128u);
    H.view.t_dl = E0 + 4572u;
    host_run(FAIR);
    CHECK_EQ(H.losses[0], 1);
    CHECK_EQ(H.notices[0], 0);
    fair_blocks(1);
    for (uint32_t m = 0; m < NM; m++) {
        CHECK_EQ(H.notices[m], 1);
        CHECK_EQ(H.x.m[m].noticed_at, E0 - 427u);
        CHECK_EQ(H.x.m[m].loss_at, 0);                     /* Kills hr-loss-final. */
        CHECK_EQ(H.voids[m], 1);
        CHECK(!H.lost[m]);
    }
    fair_blocks(1);
    CHECK_EQ(H.voids[0], 1);
    host_restart();
    fair_blocks(1);
    CHECK_EQ(H.voids[0], 1);                               /* said once, and saved. Kills hr-void-again. */
    fair_blocks(E0 - 128u - CH.tip);
    CHECK_EQ(H.started[0], E0 - 128u);
    fair_blocks(4);
    CHECK_EQ(ledger().host[0], 100000);
    /* a true loss after a withdrawn one is told again */
    fresh(E0 - 428u, E0 - 128u);
    H.view.t_dl = E0 + 4572u;
    host_run(FAIR);
    fair_blocks(1);
    CH.tip = FORCE_BY + 1u;
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.losses[0], 2);                              /* Kills hr-loss-again. */
    CHECK(H.lost[0]);
    /* it stays while no view says better: T_dl missing, the source not synced, a payout on chain not yet deep, a spend
     * nobody knows */
    H.view.t_dl = 0;
    host_run(FAIR);
    CHECK(H.lost[0]);
    CH.tip = FORCE_BY - 1u;
    read_view(0, 0);
    host_run(FAIR);
    CHECK(H.lost[0]);                                      /* Kills hr-void-unsynced. */
    CH.tip = E0 + 5u;
    put_conf(0, K_PAYOUT, 0, 0, 0, E0 + 1u);
    read_view(0, 1);
    host_run(FAIR);
    CHECK(H.lost[0]);                                      /* Kills hr-void-payout. */
    for (uint32_t i = 0; i < NN; i++) { CH.conf[i] = (int32_t)i; CH.at[i] = E0 - 20u + i; }
    put_conf(NN, K_MEMBC, 0, 2, 2, E0);                    /* not one the journal knows */
    read_view(0, 1);
    host_run(FAIR);
    CHECK(H.lost[0]);                                      /* Kills hr-void-unknown. */
    /* and no loss is recorded on the word of a source that is not at the tip */
    fresh(FORCE_BY + 1u, FORCE_BY);
    read_view(0, 0);
    host_run(FAIR);
    CHECK_EQ(H.losses[0], 0);                              /* Kills hr-unsynced. */

    /* T_dl too far at the notice, but before the last start: told again with the right dates, the lead from the truth */
    fresh(E0 - 428u, E0 - 128u);
    H.view.t_dl += 260u;
    host_run(FAIR);
    CHECK_EQ(H.notices[0], 1);
    CHECK_EQ(H.from[0], FORCE_BY);
    H.far = 1;
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.notices[0], 2);                             /* Kills hr-retell. */
    CHECK_EQ(H.from[0], E0 - 128u);
    CHECK_EQ(H.x.m[0].noticed_low, E0 - 428u);
    fair_blocks(300);
    CHECK_EQ(H.started[0], E0 - 128u);                     /* the high word costs no start. Kills hr-high-stays. */
    /* lower again before the lead is out: from the lower one */
    fresh(FORCE_BY - 200u, 1000);
    H.view.t_dl += 190u;
    host_run(FAIR);
    H.far = 1;
    read_view(0, 1);
    host_run(FAIR);
    CH.tip--;
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.started[0], 0);
    fair_blocks(143);
    CHECK_EQ(H.started[0], 0);
    fair_blocks(1);
    CHECK_EQ(H.started[0], FORCE_BY - 57u);                /* Kills hr-low-first. */

    /* rev443a M-2, the other way: a T_dl 250 blocks low after a true notice shortens nothing */
    fresh(FORCE_BY - 400u, FORCE_BY - 340u);
    host_run(FAIR);
    CH.tip += 60u;
    read_view(0, 1);
    H.view.t_dl -= 250u;
    host_run(FAIR);
    CHECK_EQ(H.notices[0], 2);
    fair_blocks(83);
    CHECK_EQ(H.notices[0], 3);                             /* and the right dates again */
    CHECK_EQ(H.started[0], 0);                             /* Kills hr-lead-low. */
    fair_blocks(1);
    CHECK_EQ(H.started[0], FORCE_BY - 256u);

    /* the notice saved and never sent (cut off between): the lead waits for the telling */
    fresh(FORCE_BY - 400u, FORCE_BY - 340u);
    {
        gz_xhr_act_t a;
        gz_xhr_round(&H.x);
        while (gz_xhr_next(&H.x, &H.view, &a) == GZ_XHR_SAVE) { H.rec_len = gz_xhr_encode(&H.x, H.rec, sizeof H.rec); gz_xhr_saved(&H.x); }
        CHECK_EQ(a.kind, GZ_XHR_NOTICE);
        CHECK_EQ(H.x.m[0].noticed_at, FORCE_BY - 400u);
    }
    host_restart();
    CH.tip += 200u;
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.started[0], 0);                             /* Kills hr-untold. */
    CHECK_EQ(H.notices[0], 1);
    host_restart();
    fair_blocks(143);
    CHECK_EQ(H.started[0], 0);
    host_restart();
    fair_blocks(1);
    CHECK_EQ(H.started[0], FORCE_BY - 56u);                /* told is saved: restarts start nothing over. Kills hr-told-unsaved. */

    /* no T_dl: nothing is decided, and the operator hears it at every round; what has started goes on */
    fresh(FORCE_BY, FORCE_BY);
    noticed_long_ago();
    H.now[2] = 1;
    read_view(0, 1);
    H.view.t_dl = 0;
    host_run(FAIR);
    host_run(FAIR);
    for (uint32_t m = 0; m < NM; m++) {
        CHECK_EQ(H.started[m], 0);
        CHECK_EQ(H.alerts[m], 2);                          /* Kills hr-no-date-alert. */
        CHECK_EQ(H.why[m], GZ_XHR_WHY_NO_DATE);
    }
    CHECK_EQ(H.sends, 0);
    read_view(0, 1);
    host_run(FAIR);
    CHECK_EQ(H.sends, 1);
    H.view.t_dl = 0;
    host_run(FAIR);
    CHECK_EQ(H.sends, 2);
}

/* ---- the commitment --------------------------------------------------------------- */

/* A host one block from publishing its commitments, member 0's channel at history v, number k. */
static void at_commit(uint32_t v, uint32_t k)
{
    chain_new(FORCE_BY - 400u);
    host_new(FORCE_BY - 100u);
    H.v[0] = v; H.k[0] = H.jk[0] = k;
    read_view(0, 1);
    host_run(FAIR);
    fair_blocks(301);
    CHECK_EQ(CH.at[0], FORCE_BY - 99u);
    mine(100, 1);                                          /* the lower steps are in; the host has not looked */
    read_view(0, 1);
}

static uint32_t commit_sends;
static gz_xhr_why_t only_member0(void)                     /* one round; the alert about member 0, its commitment's sends */
{
    gz_xhr_act_t a;
    gz_xhr_why_t why = GZ_XHR_WHY_NONE;
    commit_sends = 0;
    gz_xhr_round(&H.x);
    while (gz_xhr_next(&H.x, &H.view, &a) != GZ_XHR_NONE) {
        if (a.kind == GZ_XHR_SAVE) { H.rec_len = gz_xhr_encode(&H.x, H.rec, sizeof H.rec); gz_xhr_saved(&H.x); }
        if (a.kind == GZ_XHR_ALERT && a.member == 0) why = a.why;
        if (a.kind == GZ_XHR_SEND && a.node < 0 && a.member == 0) commit_sends++;
    }
    return why;
}

static void test_commitment(void)
{
    gz_xhr_chan_t *c = &H.ch[0], good;
    uint8_t tx[512];
#define REFUSED(why) do { CHECK_EQ(only_member0(), why); CHECK_EQ(commit_sends, 0); CHECK(!H.x.m[0].chosen); *c = good; } while (0)
    at_commit(1, 1);
    good = *c;
    c->present = 0; REFUSED(GZ_XHR_WHY_NO_COMMIT);
    c->behind = 1; REFUSED(GZ_XHR_WHY_BEHIND);             /* Kills hr-behind. */
    c->may_publish = 0; REFUSED(GZ_XHR_WHY_BEHIND);        /* Kills hr-h22. */
    c->secrets_below = 2; REFUSED(GZ_XHR_WHY_REVOKED);     /* Kills hr-revoked. */
    c->stopped = 0; REFUSED(GZ_XHR_WHY_NONE);              /* Kills hr-choose-unstopped. */
    c->own_txid[3] ^= 1; REFUSED(GZ_XHR_WHY_NO_COMMIT);    /* Kills hr-commit-txid. */
    c->local_value++; REFUSED(GZ_XHR_WHY_NO_COMMIT);       /* Kills hr-local-value. */
    c->local_delay = 0; REFUSED(GZ_XHR_WHY_NO_COMMIT);
    /* another member's channel: it does not spend this output */
    c->tx = HTX[1][0][0]; c->len = HLEN[1][0][0]; memcpy(c->own_txid, HC[1][0][0].txid, 32);
    c->local_value = 100000; REFUSED(GZ_XHR_WHY_NO_COMMIT);   /* Kills hr-commit-input. */
    /* a last output that is not the keyless anchor */
    memcpy(tx, HTX[0][1][1], HLEN[0][1][1]);
    tx[HLEN[0][1][1] - 70u - 1u] ^= 1;
    c->tx = tx; REFUSED(GZ_XHR_WHY_NO_COMMIT);
    /* the good one goes, saved first */
    CHECK_EQ(only_member0(), GZ_XHR_WHY_NONE);
    CHECK_EQ(commit_sends, 1);
    CHECK(H.x.m[0].chosen);
    CHECK_EQ(H.x.m[0].chosen_n, 1);
    /* once chosen: an older number, or the same number with other bytes, is a journal that went back */
    c->own_n = 0; c->secrets_below = 0;
    CHECK_EQ(only_member0(), GZ_XHR_WHY_ROLLED_BACK);      /* Kills hr-rollback-n. */
    CHECK_EQ(commit_sends, 0);
    *c = good;
    c->tx = HTX[0][1][2]; c->len = HLEN[0][1][2]; memcpy(c->own_txid, HC[0][1][2].txid, 32);
    c->local_value = HC[0][1][2].host_main; c->balance = BAL[1][2];
    CHECK_EQ(only_member0(), GZ_XHR_WHY_ROLLED_BACK);      /* Kills hr-rollback-txid. */
    CHECK_EQ(commit_sends, 0);                             /* Kills hr-judge-once. */
    /* a later one, the channel still stopped, takes its place */
    c->own_n = c->secrets_below = 2;
    CHECK_EQ(only_member0(), GZ_XHR_WHY_NONE);
    CHECK_EQ(commit_sends, 1);
    CHECK_EQ(H.x.m[0].chosen_n, 2);                        /* Kills hr-rechoose. */
    /* the secret of the chosen one leaves: never again */
    c->secrets_below = 3;
    CHECK_EQ(only_member0(), GZ_XHR_WHY_REVOKED);
    CHECK_EQ(commit_sends, 0);
#undef REFUSED
}

/* ---- the claim delay D ---------------------------------------------------------------- */

/* The host's wait on a payment it offered (HOST-RECOVERY.md R5) is the D of the factory's signed terms (term 44,
 * terms.md 9), carried by the saved state the commitment is read back from: here 180, not the 144 of a factory saved
 * before the term. The host's own delayed output (R4) waits W, and no date of the forcing window moves with D. */
static void test_claim_delay(void)
{
    static gz_ch_state_t st;
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[2];
    uint32_t n = 0, na, sb, fb, sc, timeouts = 0;
    CHECK_EQ(FACTORY_D, TERMS_D);
    CHECK(FACTORY_D != GZ_CH_CLAIM_DELAY_DEFAULT);
    for (uint32_t v = 0; v < NV; v++)
        for (uint32_t j = 0; j < NK; j++) {
            chan_state(0, v, j, &st);
            CHECK_EQ(st.claim_delay, FACTORY_D);           /* with or without a payment: never 0, "the default" */
            CHECK(gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
            CHECK(memcmp(c.txid, HC[0][v][j].txid, 32) == 0);   /* the commitment the recovery publishes */
            CHECK_EQ(c.delay, 144);                        /* R4: W, not D */
            CHECK(gz_ch_build_htlc_txs(test_ctx(), &st, &c, h, 2, &n) == GZ_CH_OK);
            CHECK_EQ(n, PEND[v][j] ? 1u : 0u);
            for (uint32_t i = 0; i < n; i++) {
                CHECK(!h[i].is_success);
                CHECK_EQ(h[i].tx.in[0].sequence, FACTORY_D);   /* R5: D blocks after the commitment confirms */
                timeouts++;
            }
        }
    CHECK_EQ(timeouts, 1);
    /* the forcing window: H6's dates are the plan's constants and the depth alone */
    CHECK(gz_xf_dates(E0, 2, &KK, &na, &sb, &fb, &sc) == GZ_XF_OK);
    CHECK_EQ(fb, FORCE_BY);
}

/* ---- fees ---------------------------------------------------------------------------- */

static void test_fees(void)
{
    gz_xhr_act_t a;
    chain_new(FORCE_BY);
    for (int round = 0; round < 5; round++) {
        host_new(FORCE_BY);
        noticed_long_ago();
        read_view(0, 1);
        H.view.estimate = round == 0 ? 0 : round == 1 ? 101 : round == 2 ? 102 : 5000;
        if (round == 4) H.view.fee_cap = 100;
        for (int i = 0; i < 20 && gz_xhr_next(&H.x, &H.view, &a) != GZ_XHR_SEND; i++)
            if (a.kind == GZ_XHR_SAVE) gz_xhr_saved(&H.x);
        CHECK_EQ(a.kind, GZ_XHR_SEND);
        if (round < 2) {                                   /* 17 sat for 167 vB is 101 sat/kvB: alone */
            CHECK_EQ(a.fee, 17); CHECK_EQ(a.vsize, 167); CHECK_EQ(a.short_sat, 0);
            CHECK_EQ(a.child_len, 0);                      /* Kills hr-child-always. */
        } else {
            CHECK_EQ(a.child_len, 65); CHECK_EQ(a.fee, 257); CHECK_EQ(a.vsize, 232);   /* Kills hr-child-never. */
        }
        if (round == 2) CHECK_EQ(a.short_sat, 0);
        if (round == 3) { CHECK_EQ(a.short_sat, 903); CHECK_EQ(a.over_cap, 0); }   /* 1,160 asked. Kills hr-short. */
        if (round == 4) CHECK_EQ(a.over_cap, 1);           /* recorded, and sent all the same (FC-0). Kills hr-over-cap. */
    }
    /* one block late: the child goes along, at any estimate */
    host_new(FORCE_BY);
    noticed_long_ago();
    read_view(0, 1);
    host_run(FAIR);
    CH.tip++;                                              /* an empty block */
    read_view(0, 1);
    gz_xhr_round(&H.x);
    CHECK_EQ(gz_xhr_next(&H.x, &H.view, &a), GZ_XHR_SEND);
    CHECK_EQ(a.child_len, 65);                             /* Kills hr-child-late. */
}

/* ---- where the coins are ---------------------------------------------------------------- */

static void test_where(void)
{
    gz_xhr_where_t w;
    uint32_t t = E0 - 300u;
    chain_new(t);
    host_new(FORCE_BY);
    H.v[0] = 1; H.k[0] = H.jk[0] = 1;
#define WHERE(m) do { read_view(0, 1); CHECK(gz_xhr_where(&H.x, &H.view, m, &w)); } while (0)
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_TREE); CHECK_EQ(w.height, 0);
    put_conf(0, K_CLOSE, 0, 0, 0, t); WHERE(3); CHECK_EQ(w.place, GZ_XHR_AT_CLOSED);
    for (uint32_t i = 0; i < NN; i++) { CH.conf[i] = (int32_t)i; CH.at[i] = t - 20u + i; }
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_TREE);
    put_conf(NN, K_MEMBC, 0, 1, 1, t);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_REMOTE); CHECK_EQ(w.value, due_host(0, 40000, 0)); CHECK_EQ(w.spend_from, t + 1u);
    put_conf(NN, K_MEMBC, 0, 1, 0, t);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_OLD); CHECK_EQ(w.value, due_host(0, 0, 0));   /* Kills hr-old-state. */
    H.ch[0].theirs[2] = H.ch[0].theirs[1]; H.ch[0].theirs[2].revoked = 0; H.ch[0].n_theirs = 3;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK_EQ(w.place, GZ_XHR_AT_REMOTE);   /* the same bytes at b = 0. Kills hr-same-bytes. */
    read_view(0, 1);
    CHECK_EQ(only_member0(), GZ_XHR_WHY_OLD_STATE);
    /* rev443a L-2: first seen when it is already deep: told once all the same, and once only */
    put_conf(NN, K_MEMBC, 0, 1, 0, t - 200u);
    host_restart();
    WHERE(0); CHECK(w.final);
    host_run(FAIR); host_run(FAIR);
    CHECK_EQ(H.alerts[0], 1);                              /* Kills hr-deep-alert, hr-deep-again. */
    CHECK_EQ(H.why[0], GZ_XHR_WHY_OLD_STATE);
    put_conf(NN, K_MEMBC, 0, 2, 2, t);                     /* not one the journal knows */
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_UNKNOWN);
    CHECK_EQ(only_member0(), GZ_XHR_WHY_UNKNOWN_SPEND);
    CH.tip = E0 + 5u;
    CH.at[NN] = E0 + 1u;
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_UNKNOWN);        /* after E too: a payout is known by its txid. Kills hr-payout-known. */
    put_conf(NN, K_PAYOUT, 0, 0, 0, E0 + 1u);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_PAYOUT);
    put_conf(NN, K_HOSTC, 0, 1, 1, t);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_LOCAL); CHECK_EQ(w.value, due_host(1, 40000, 0));
    /* payments on the commitment are not the host's yet: said, never counted in the value */
    CHECK_EQ(w.payments, 0);
    H.v[0] = 2; H.k[0] = H.jk[0] = 2;
    put_conf(NN, K_HOSTC, 0, 2, 2, t);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_LOCAL); CHECK_EQ(w.payments, 1);   /* Kills hr-pay-own. */
    CHECK_EQ(w.value, due_host(1, 50000, 20000));
    put_conf(NN, K_MEMBC, 0, 2, 2, t);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_REMOTE); CHECK_EQ(w.payments, 1);   /* R7a, R7b. Kills hr-pay-theirs. */
    CHECK_EQ(w.value, due_host(0, 50000, 20000));
    H.v[0] = 1; H.k[0] = H.jk[0] = 1;
    put_conf(NN, K_HOSTC, 0, 1, 1, t);
    WHERE(0);
    /* the engine's own choice is known without the journal */
    H.x.m[0].chosen = 1; memcpy(H.x.m[0].chosen_txid, HC[0][1][1].txid, 32);
    memset(&H.ch[0], 0, sizeof H.ch[0]);
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK_EQ(w.place, GZ_XHR_AT_LOCAL); CHECK_EQ(w.value, 0);
    CHECK(!gz_xhr_where(&H.x, &H.view, NM, &w));
    /* Depth is the count the source tells (rev443g L-1). A source late with a reorganisation: the step left the
     * chain and came back in a new block, the source still names the old height and its own count is low, while
     * the tip went on. Not deep by any tip; deep at the count, and only from a source that says it is at the tip. */
    H.view.out = H.out; H.out[0].height = CH.tip - 500u; H.out[0].conf = 1;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK(!w.final);   /* Kills hr-deep-by-tip. */
    H.out[0].conf = GZ_XHR_FINAL_DEPTH - 1u;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK(!w.final);
    H.out[0].conf = GZ_XHR_FINAL_DEPTH;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK(w.final);
    H.view.synced = 0;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK(!w.final);   /* Kills hr-deep-unsynced. */
    H.view.synced = 1;
    /* rev443g M-1: a version of the member's commitment that the host signed and took back, the last the list has
     * room for. Not known, it is an unknown spend; known, it is the member's place with the host's value on it
     * while that number is not revoked, and an old state after. */
    put_conf(NN, K_MEMBC, 0, 2, 2, t);
    WHERE(0); CHECK_EQ(w.place, GZ_XHR_AT_UNKNOWN);
    H.ch[0].theirs[GZ_XHR_MAX_THEIRS - 1u] = THEIRS[0][2][2];
    H.ch[0].n_theirs = GZ_XHR_MAX_THEIRS;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK_EQ(w.place, GZ_XHR_AT_REMOTE);   /* Kills hr-theirs-three. */
    CHECK_EQ(w.value, due_host(0, 50000, 20000)); CHECK_EQ(w.payments, 1);
    H.ch[0].theirs[GZ_XHR_MAX_THEIRS - 1u].revoked = 1;
    CHECK(gz_xhr_where(&H.x, &H.view, 0, &w)); CHECK_EQ(w.place, GZ_XHR_AT_OLD);
    CHECK_EQ(w.value, due_host(0, 50000, 20000));
#undef WHERE
}

/* ---- the record ----------------------------------------------------------------------------- */

static void test_record(void)
{
    static gz_xhr_t y;
    static uint8_t a[GZ_XHR_RECORD_MAX], b[GZ_XHR_RECORD_MAX];
    size_t n;
    at_commit(1, 2);
    host_run(FAIR);
    n = gz_xhr_encode(&H.x, a, sizeof a);
    CHECK_EQ(n, 34 + 6 + 6 + 18 + 2 + 4 * 59);
    CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_OK);
    CHECK(memcmp(y.m, H.x.m, sizeof y.m) == 0);
    CHECK_EQ(y.m[0].chosen_n, 2);
    CHECK_EQ(gz_xhr_encode(&y, b, sizeof b), n);
    CHECK(memcmp(a, b, n) == 0);
    for (size_t i = 0; i < n; i++) CHECK_EQ(gz_xhr_encode(&H.x, b, i), 0);
    for (size_t i = 0; i < n; i++) CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, i), GZ_XHR_E_RECORD);
    CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n + 1), GZ_XHR_E_RECORD);
    for (size_t i = 0; i < n - 4 * 59; i++) {              /* another factory's, another version's */
        a[i] ^= 1;
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-scope. */
        CHECK(y.p == NULL);
        a[i] ^= 1;
    }
    {
        uint8_t *m0 = a + n - 4 * 59;
        memset(m0 + 8, 0, 4);                              /* chosen, not started */
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-chosen. */
        (void)gz_xhr_encode(&H.x, a, sizeof a);
        gz_put_u32(m0, gz_get_u32(m0 + 8) + 1u);           /* noticed after the start */
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-noticed. */
        (void)gz_xhr_encode(&H.x, a, sizeof a);
        gz_put_u32(m0 + 4, gz_get_u32(m0));                /* the lower height not lower */
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-low. */
        (void)gz_xhr_encode(&H.x, a, sizeof a);
        gz_put_u32(m0 + 12, 7); m0[17] = 1;                /* a loss on record, and withdrawn */
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-void. */
        (void)gz_xhr_encode(&H.x, a, sizeof a);
        for (int i = 16; i < 18; i++) {
            m0[i] = 2;
            CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-flags. */
            (void)gz_xhr_encode(&H.x, a, sizeof a);
        }
        m0[18] = 2;
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);
        m0[18] = 0;                                        /* not chosen, but named */
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, a, n), GZ_XHR_E_RECORD);   /* Kills hr-record-unchosen. */
    }
    CHECK_EQ(gz_xhr_init(&y, NULL), GZ_XHR_E_ARGUMENT);
    {                                                      /* told, but no notice */
        uint8_t *m0 = b + n - 4 * 59;
        CHECK_EQ(gz_xhr_init(&y, &PLAN), GZ_XHR_OK);
        CHECK_EQ(gz_xhr_encode(&y, b, sizeof b), n);
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, b, n), GZ_XHR_OK);
        m0[16] = 1;
        CHECK_EQ(gz_xhr_restore(&y, &PLAN, b, n), GZ_XHR_E_RECORD);   /* Kills hr-record-told. */
        CHECK_EQ(gz_xhr_init(&y, NULL), GZ_XHR_E_ARGUMENT);
    }
    /* before the first save nothing at all is said */
    {
        gz_xhr_act_t act;
        CHECK_EQ(gz_xhr_init(&y, &PLAN), GZ_XHR_OK);
        for (int i = 0; i < 3; i++) CHECK_EQ(gz_xhr_next(&y, &H.view, &act), GZ_XHR_SAVE);
    }
}

/* ---- random worlds ------------------------------------------------------------------------------ */

static struct { uint64_t worlds, blocks, sends, restarts_seen, local, remote, old, payout, closed, unknown, late, wrong, voids, clean, beside; } SUM;

/* What a source says when it lies: any mix of false spends, hidden spends and garbage. */
static void lie(void)
{
    for (uint32_t i = 0; i < NOP; i++) {
        gz_xhr_spend_t *s = i < NN ? &H.in[i] : &H.out[i - NN];
        switch (rnd(5)) {
        case 0: memset(s, 0, sizeof *s); break;
        case 1: s->height = H.view.tip - rnd(400); memcpy(s->txid, ENT[rnd(NENT)].txid, 32); break;
        case 2: s->height = H.view.tip - rnd(3); memcpy(s->txid, ENT[i < NN ? i : 0].txid, 32); break;
        case 3: s->height = H.view.tip + rnd(10); memset(s->txid, (int)rnd(256), 32); break;
        default: break;
        }
    }
}

/* T_dl wrong for one round: ahead by the clock, far too high, missing, or low. */
static void wrong_dates(int *left)
{
    int low = 0;
    if (*left <= 0) return;
    (*left)--;
    switch (rnd(4)) {
    case 0: H.view.t_dl += 1u + rnd(3); H.far = 1; break;
    case 1: H.view.t_dl += rnd(6000); H.far = 1; break;
    case 2: H.view.t_dl = 0; break;
    default:
        for (uint32_t m = 0; m < NM; m++) H.far |= H.low || !H.told_at[m];
        H.view.t_dl -= rnd(400);
        low = 1;
        break;
    }
    H.low = low;
    SUM.wrong++;
}

/* One world. `kept`: everything that goes wrong stays within what the dates allow for (exit.md 4.3): then every satoshi
 * that is the host's must come back. Else anything at all: then the members must be whole, and what the host lost must
 * be the penalty only, and on record. */
static void world(int kept)
{
    uint32_t margin = kept ? 40u + rnd(110) : rnd(150), wd = FORCE_BY - margin, hostile = pct(60) ? rnd(6) : 0;
    uint32_t trouble = kept ? 6 : 1000000, reorgs = kept ? 1 : 1000000, off = 0, h22 = !kept && pct(20);
    luck_t l;
    ledger_t g;
    int closed_world = pct(5), dates = kept ? (int)rnd(3) : 1000000;   /* rounds in which T_dl is wrong */
    int clean = kept;                                      /* inside the allowances, T_dl never wrong, no lie */
    uint64_t wrong0 = SUM.wrong;
    chain_new(wd - 1200u + (kept ? rnd(900) : rnd(1250)));
    host_new(wd);
    H.estimate = pct(30) ? rnd(3000) : 100;
    l.crash = pct(60) ? rnd(30) : 0;
    l.lose = kept ? 0 : rnd(50);
    for (uint32_t m = 0; m < NM; m++) H.v[m] = rnd(NV);
    while (CH.tip < E0 + 340u) {
        int quiet = CH.tip + 3u < wd && !H.started[0] && !H.started[1] && !H.started[2] && !H.started[3];
        /* channels move on until the host stops them */
        for (uint32_t m = 0; m < NM; m++) {
            if (!H.stopped[m] && CH.conf[NN + m] < 0 && H.k[m] + 1u < NK && pct(quiet ? 10 : 2)) { H.k[m]++; if (!H.lost_mem[m]) H.jk[m] = H.k[m]; }
            if (!kept && pct(1) && rnd(20) == 0) H.now[m] = 1;
        }
        if (h22 && !quiet && pct(5)) {                     /* the disk is lost; an older journal is restored */
            uint32_t m = rnd(NM);
            if (H.k[m] && !H.lost_mem[m]) { H.lost_mem[m] = 1; H.jk[m] = H.k[m] - 1u; }
        }
        if (quiet && CH.tip + 60u < wd && !hostile) CH.tip += rnd(40);
        if (hostile) members_act(hostile);
        if (closed_world && CH.tip + 80u > wd)
            for (uint32_t e = 0; e < NENT; e++) if (ENT[e].kind == K_CLOSE) (void)offer(e);
        push_payouts();
        if (!quiet && reorgs && pct(kept ? 10 : 4) && CH.tip < E0 + 150u) {
            uint32_t d = 1u + rnd(kept ? 2 : 6);
            reorgs--;
            undo(d);
            for (uint32_t i = 0; i < d; i++) mine(kept ? 60 : 30, kept ? 4 : 30);
        }
        mine(kept ? 60 : 5 + rnd(60), kept ? 4 : 30);
        SUM.blocks++;
        /* the last 190 blocks are honest, so that the end is judged on the truth */
        if (CH.tip < E0 + 150u) {
            if (off) { off--; continue; }
            if (!quiet && trouble && pct(kept ? 20 : 8)) {
                uint32_t what = rnd(4);
                trouble--;
                if (what == 0) { off = kept ? 0 : rnd(30); continue; }
                read_view(what == 1 ? 1u + rnd(6) : 0, what != 2);
                if (what == 3) { lie(); clean = 0; }
                if (what == 3 && pct(30)) H.view.tip += rnd(3000);          /* a source's tip moves no date */
                if (what == 3 && pct(30)) H.view.tip -= rnd(3000);
                wrong_dates(&dates);
                host_run(l);
                continue;
            }
        }
        read_view(0, 1);
        if (CH.tip < E0 + 150u && pct(3)) wrong_dates(&dates); else H.low = 0;
        host_run(l);
        if (pct(l.crash)) host_restart();
    }
    SUM.worlds++;
    SUM.sends += H.sends;
    g = ledger();
    CHECK_EQ(g.total, TREE.node[0].spent_amount);          /* every satoshi has an owner */
    CHECK_EQ(g.tree, 0);
    for (uint32_t m = 0; m < NM; m++) {
        const ent_t *e = CH.conf[NN + m] >= 0 ? &ENT[CH.conf[NN + m]] : NULL;
        uint64_t b = BAL[H.v[m]][H.k[m]], pend = PEND[H.v[m]][H.k[m]];
        gz_xhr_where_t w;
        /* with b = 0 every member commitment is the same transaction: then an old one is the latest */
        int latest = e && (e->kind == K_HOSTC ? e->k == H.k[m] :
                           e->kind == K_MEMBC && memcmp(e->txid, THEIRS[m][H.v[m]][H.k[m]].txid, 32) == 0);
        CHECK(gz_xhr_where(&H.x, &H.view, m, &w));
        CHECK(w.final);
        SUM.voids += H.voids[m];
        /* the records agree with the chain in the end: a loss where the payout took the output, and nowhere else but
         * beside a spend the host does not know, where one recorded by a wrong height may still stand (counted) */
        if (w.place == GZ_XHR_AT_UNKNOWN) { SUM.unknown++; SUM.beside += H.lost[m] != 0; }
        else CHECK_EQ(H.lost[m], w.place == GZ_XHR_AT_PAYOUT);
        if (clean && SUM.wrong == wrong0) { SUM.clean++; CHECK_EQ(H.losses[m], 0); }   /* and none was ever recorded */
        CHECK(!e || e->kind != K_HOSTC || latest);         /* never a revoked one of the host's */
        if (latest) {
            /* the latest state: the member has its balance, the host the rest less fees, by hand and by the engine */
            CHECK_EQ(e->v, H.v[m]);
            CHECK_EQ(g.member[m], b);
            CHECK_EQ(g.host[m], due_host(e->kind == K_HOSTC, b, pend));
            CHECK_EQ(g.htlc[m], pend ? pend + 330u : 0u);
            if (!H.lost_mem[m]) {
                CHECK_EQ(w.place, e->kind == K_HOSTC ? GZ_XHR_AT_LOCAL : GZ_XHR_AT_REMOTE);
                CHECK_EQ(w.value, g.host[m]);
            }
            if (e->kind == K_HOSTC) SUM.local++; else SUM.remote++;
        } else if (e && e->kind == K_MEMBC) {
            /* an old state: the host's part of it stands; the penalty is part 6. Alerted at once */
            CHECK(e->k < H.k[m]);
            CHECK_EQ(g.host[m], due_host(0, BAL[e->v][e->k], PEND[e->v][e->k]));
            CHECK(H.alerts[m] != 0);                       /* Kills hr-no-alert. */
            CHECK(w.place == GZ_XHR_AT_OLD || w.place == GZ_XHR_AT_UNKNOWN || H.lost_mem[m]);   /* or an older journal's latest */
            SUM.old++;
        } else if (CH.conf[0] >= 0 && ENT[CH.conf[0]].kind == K_CLOSE) {
            CHECK_EQ(w.place, GZ_XHR_AT_CLOSED);
            SUM.closed++;
        } else {
            /* a payout from E: the member has its whole capacity, so at least b; the host's loss is the penalty only */
            CHECK(!kept);                                  /* never, while the dates' allowances hold */
            CHECK_EQ(w.place, GZ_XHR_AT_PAYOUT);
            CHECK(g.member[m] >= 100000u && g.member[m] >= b);
            CHECK_EQ(g.host[m], 0);
            CHECK(H.lost[m]);                              /* on record. Kills hr-loss-payout. */
            SUM.payout++;
            if (!H.started[m]) SUM.late++;
        }
    }
}

static void worlds(uint32_t n)
{
    memset(&SUM, 0, sizeof SUM);
    for (uint32_t i = 0; i < 2u * n; i++) {
        int before = check_failures;
        RNG = 0x9e3779b97f4a7c15ull * (i + 1u);
        world(i % 2u == 0);
        if (check_failures != before) { printf("  in world %u\n", i); if (check_failures > 40) break; }
    }
    printf("worlds %llu blocks %llu sends %llu; channels: host commitment %llu, member's latest %llu, old state %llu, "
           "payout %llu (never started %llu), closed %llu, unknown %llu (a loss beside it %llu); wrong T_dl %llu, losses withdrawn %llu, channels in clean "
           "worlds %llu\n", (unsigned long long)SUM.worlds, (unsigned long long)SUM.blocks,
           (unsigned long long)SUM.sends, (unsigned long long)SUM.local, (unsigned long long)SUM.remote,
           (unsigned long long)SUM.old, (unsigned long long)SUM.payout, (unsigned long long)SUM.late,
           (unsigned long long)SUM.closed, (unsigned long long)SUM.unknown, (unsigned long long)SUM.beside,
           (unsigned long long)SUM.wrong, (unsigned long long)SUM.voids, (unsigned long long)SUM.clean);
    if (n >= 100) CHECK(SUM.local && SUM.remote && SUM.old && SUM.payout && SUM.closed);   /* each end was reached */
    if (n >= 100) CHECK(SUM.wrong && SUM.voids && SUM.clean && SUM.unknown && SUM.beside);
}

int main(int argc, char **argv)
{
    uint32_t n = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) : argc > 1 ? 300u : 60u;
    world_setup();
    if (argc > 1 && strcmp(argv[1], "hostile") == 0) { worlds(n); return check_done(); }
    RNG = 1;
    test_plan();
    test_vanished();
    test_dates();
    test_wrong_heights();
    test_commitment();
    test_claim_delay();
    test_fees();
    test_where();
    test_record();
    worlds(n);
    return check_done();
}

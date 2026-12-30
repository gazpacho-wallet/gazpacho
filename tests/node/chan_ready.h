/* channel_ready at Live (docs/notes/d2-open.md 3.2 R9; channel.md 8.2; messages.md 14.3; core/node/chanpart.c).
 * Included by test_node_lobby.c after chan_opening.h, whose world it runs in: a host and a member, whole nodes, on one
 * design-2 round, their channel opened inside it, and then its funding buried at each side's own chain view. */

/* This world's host has no wallet, so no funding engine of its own: an empty one, with the node's own hooks, for the
 * guard and its reports. */
static gz_fund_t RD_FUND;
static void rd_fund(void)
{
    if (N[0].n->fund) return;
    memset(&RD_FUND, 0, sizeof RD_FUND);
    RD_FUND.cfg.hooks = N[1].n->fund->cfg.hooks;
    N[0].n->fund = &RD_FUND;
    N[0].n->fund_on = 1;
}
static void rd_fund_end(void)
{
    if (N[0].n->fund != &RD_FUND) return;
    N[0].n->fund = NULL;
    N[0].n->fund_on = 0;
}

/* Node n's funding engine: the factory funded by `txid` in state g (GZ_FUND_G_*; 0: no longer under the guard). */
static void rd_guard(int n, const ct_world_t *w, const uint8_t txid[32], uint8_t g)
{
    gz_fund_guard_t *q = &N[n].n->fund->guard[0];
    memset(q, 0, sizeof *q);
    if (!g) return;
    q->used = 1;
    q->state = g;
    q->seq = 1;
    q->n_in = 1;
    q->depth = q->conf = 3;
    q->conf_known = 1;
    memcpy(q->scope, w->scope, 32);
    memcpy(q->funding.txid, txid, 32);
}

static void rd_report(int n, const ct_world_t *w, uint8_t kind, const uint8_t txid[32])
{
    gz_fund_report_t rep;
    gz_action_list_t al;
    size_t mark = h_mark(&N[n]);
    memset(&rep, 0, sizeof rep);
    rep.kind = kind;
    memcpy(rep.scope, w->scope, 32);
    memcpy(rep.funding.txid, txid, 32);
    gz_action_list_init(&al, N[n].slots, GZ_NODE_LIST_ACTIONS, N[n].bytes, GZ_NODE_LIST_BYTES);
    CHECK(N[n].n->fund->cfg.hooks.report(N[n].n, &rep, &al) == GZ_OK);
    h_execute(&N[n], &al);
    post(n, mark);
    confirm(n);
}

/* Node n's chain view finds the funding `txid` buried: Live, as the funding engine says it in one step on a tip. */
static void rd_live(int n, const ct_world_t *w, const uint8_t txid[32])
{
    rd_guard(n, w, txid, GZ_FUND_G_LIVE);
    rd_report(n, w, GZ_FUND_R_LIVE, txid);
    w_tip(n, 1001);
}

static void rd_open(const ct_world_t *w)   /* the round's openings, both commitments 0 stored on both sides */
{
    op_world(w);
    rd_fund();
    op_start();
    for (int i = 0; i < 8; i++) w_turn();
    CHECK(ct_chan(0) && ct_chan(1) && ct_chan(1)->e.p.own_n == 0 && ct_chan(0)->e.p.own_n == 0);
}

/* The outcome: whichever side sees the burial first, each sends one channel_ready, and both channels run. */
static int RD_FIRST;
static void rd_once(const ct_world_t *w)
{
    uint8_t fund[32];
    size_t s0;
    memset(fund, 0x3d, 32);
    rd_open(w);
    s0 = NSENT;
    rd_live(RD_FIRST, w, fund);
    for (int i = 0; i < 4; i++) w_turn();
    CHECK(sent_count(0, s0, 1032) == 0 && sent_count(1, s0, 1032) == 0);
    rd_live(1 - RD_FIRST, w, fund);
    for (int i = 0; i < 8; i++) w_turn();
    CHECK(sent_count(0, s0, 1032) == 1 && sent_count(1, s0, 1032) == 1);
    CHECK(ct_chan(0)->e.p.have_vnonce && ct_chan(1)->e.p.have_vnonce && !ct_chan(0)->e.p.reest && !ct_chan(1)->e.p.reest);
    rd_fund_end();
}

static void test_chan_ready(void)
{
    for (RD_FIRST = 0; RD_FIRST <= 1; RD_FIRST++) {
        CT_BODY = rd_once;
        zd_gate_at(1);
    }
    CT_BODY = NULL;
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);
}

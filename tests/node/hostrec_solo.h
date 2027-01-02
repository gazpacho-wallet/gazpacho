/* The host's recovery of a solo factory on its own node, nothing handed to it by a port (SOLO-SWITCHES.md rows 15 and 16;
 * core/node/recslot.c, chanpart.c gz_chp_rec_*). Included by test_node_lobby.c, over chan_solo.h's world: both attempts of
 * one lobby open their channel with the same member inside their own rounds (op_channel), so a channel holds the member's
 * two keys as a program's does: the contribution key its link has, and the factory key the tree, and so the plan, has.
 * The second attempt's plan is saved by the node's own command, the program is started again from its journal, and the
 * chain is this file's.
 *
 * What is written by hand: the host's half of each commitment 0 is signed here with the keys the output pays (the
 * stand-in signer signs nothing).
 * Each mutant of tests/node/mutants.d/recslot.txt that ends here is named beside its assertion. */
#include "gazpacho/node_rec.h"

static struct {
    uint32_t tip, fund, in[GZ_REC_MAX_NODES];  /* heights: the funding's, each tree transaction's; 0 not on chain */
    struct { uint8_t txid[32]; uint32_t vout; int is_tx, used, fresh; } w[64];
    uint32_t notes, other_notes, n_sent;      /* notices to the member's link, and to any other */
    uint8_t sent[64][32];                     /* what was handed to a broadcast */
} HP;
static uint8_t HP_ID[2][32], HP_TXID[2][32];  /* each attempt's channel: its id, its transaction */
static uint32_t HP_VOUT[2];
static gz_tree_t HP_T;                        /* the second attempt's tree */
static gz_link_t HP_LINK;

static void hp_sent(const uint8_t *tx, size_t len)
{
    static uint8_t bare[GZ_XHR_MAX_COMMIT];
    size_t bl = 0;
    int wit = 0;
    CHECK(gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) && wit && HP.n_sent < 64);
    if (HP.n_sent < 64) gz_tx_txid(bare, bl, HP.sent[HP.n_sent++]);
}
static int hp_was_sent(const uint8_t txid[32])
{
    for (uint32_t i = 0; i < HP.n_sent; i++) if (!memcmp(HP.sent[i], txid, 32)) return 1;
    return 0;
}

static void hp_action(void *vh, const gz_action_t *a)
{
    (void)vh;
    if (a->kind == GZ_ACTION_BROADCAST) hp_sent(a->u.broadcast.tx.data, a->u.broadcast.tx.len);
    if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) hp_sent(a->u.broadcast_package.txs.data, a->u.broadcast_package.parent_len);
    if (a->kind == GZ_ACTION_SEND && a->u.send.kind == GZ_XF_NOTICE_KIND) {
        if (!memcmp(a->u.send.link.remote.key, HP_LINK.remote.key, 33)) HP.notes++;
        else HP.other_notes++;
    }
    if (a->kind == GZ_ACTION_WATCH_TX || a->kind == GZ_ACTION_WATCH_OUTPOINT) {
        int tx = a->kind == GZ_ACTION_WATCH_TX, i;
        const uint8_t *id = tx ? a->u.watch_tx.txid : a->u.watch_outpoint.outpoint.txid;
        uint32_t vout = tx ? 0 : a->u.watch_outpoint.outpoint.vout;
        for (i = 0; i < 63 && HP.w[i].used; i++)
            if (HP.w[i].is_tx == tx && HP.w[i].vout == vout && !memcmp(HP.w[i].txid, id, 32)) break;
        memcpy(HP.w[i].txid, id, 32);
        HP.w[i].vout = vout;
        HP.w[i].is_tx = tx;
        HP.w[i].used = HP.w[i].fresh = 1;
    }
}

static void hp_give(gz_chain_event_t c)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = c;
    CHECK(w_event(SCRATCH, &ev) == GZ_OK);
}

/* The chain's word on watch i, then that it is answered. */
static void hp_answer(int i)
{
    gz_chain_event_t c;
    const uint8_t *by = NULL;
    uint32_t h = 0;
    memset(&c, 0, sizeof c);
    HP.w[i].fresh = 0;
    c.is_tx = HP.w[i].is_tx;
    if (c.is_tx) {
        memcpy(c.txid, HP.w[i].txid, 32);
        if (!memcmp(c.txid, HP_T.node[0].spent_txid, 32)) h = HP.fund;
    } else {
        memcpy(c.outpoint.txid, HP.w[i].txid, 32);
        c.outpoint.vout = HP.w[i].vout;
        for (uint32_t n = 0; n < HP_T.n_nodes; n++)
            if (HP.in[n] && !memcmp(HP_T.node[n].spent_txid, HP.w[i].txid, 32) && HP_T.node[n].spent_vout == HP.w[i].vout) {
                h = HP.in[n];
                by = HP_T.node[n].txid;
            }
    }
    if (h) {
        c.kind = c.is_tx ? GZ_CHAIN_TX_CONFIRMED : GZ_CHAIN_OUTPOINT_SPENT;
        c.height = h;
        c.confirmations = HP.tip - h + 1u;
        if (by) memcpy(c.txid, by, 32);
        hp_give(c);
        if (by) memset(c.txid, 0, 32);
    }
    c.kind = GZ_CHAIN_WATCH_SYNCED;
    c.confirmations = 0;
    hp_give(c);
}

/* A pass of the chain view at `tip`, every watch answered; then the recovery's own timer, as often as it is set for more. */
static void hp_look(uint32_t tip)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    HP.tip = tip;
    c.kind = GZ_CHAIN_NEW_TIP;
    c.height = tip;
    c.block_time = (uint32_t)(NOW / 1000u);
    hp_give(c);
    for (int i = 0; i < 64; i++) if (HP.w[i].used) hp_answer(i);
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < 64; i++) if (HP.w[i].used && HP.w[i].fresh) { hp_answer(i); again = 1; }
    }
    c.kind = GZ_CHAIN_TIP_SYNCED;
    hp_give(c);
    for (int i = 0; i < 64; i++) if (HP.w[i].used && HP.w[i].fresh) hp_answer(i);
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
}

static chp_chan_t *hp_chan(int a)
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (N[SCRATCH].n->chp->ch[i].used && !memcmp(N[SCRATCH].n->chp->ch[i].channel_id, HP_ID[a], 32)) return &N[SCRATCH].n->chp->ch[i];
    return NULL;
}

/* The host's newest commitment of channel k, output `vout` of seat's transaction, signed by the two keys that output pays. */
static void hp_sign_own(chp_chan_t *k, uint32_t seat, uint32_t vout)
{
    static gz_ch_commit_t cm;
    const uint32_t idx[2] = {0, seat};
    gz_ch_out_t spent;
    uint8_t msg[32], out[32];
    memset(&spent, 0, sizeof spent);
    spent.value = k->e.p.own_state.funding_amount;
    spent.len = 34;
    memcpy(spent.script, HP_T.node[HP_T.leaf_state[seat - 1]].out_script[vout], 34);
    CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.own_state, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
    memcpy(k->e.p.own_txid, cm.txid, 32);
    CHECK(gz_ch_sighash(&cm.tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK);
    CHECK(d2s_sign(TCTX, idx, 2, NULL, msg, k->e.p.own_sig, out) && !memcmp(out, spent.script + 2, 32));
}

/* The second attempt's commitments at the started node, named, and the host's signed. */
static void hp_sign(const ct_world_t *w)
{
    chp_chan_t *k = hp_chan(1);
    CHECK(k && k->active);
    if (!k) return;
    ct_rec_name(k);
    hp_sign_own(k, w->seat, HP_VOUT[1]);
}

/* The host's program ended, and started again from what it saved. */
static void hp_restart(const ct_world_t *w)
{
    h_t *h = &N[SCRATCH];
    memset(HP.w, 0, sizeof HP.w);
    memset(CT_XMEM, 0, gz_node_exit_size());
    memset(CT_RMEM, 0, gz_node_rec_size());
    h->incarnation++;
    h_new_node(h);
    h->n->cfg.tree_crypto = N[0].n->cfg.tree_crypto;
    memset(VW[SCRATCH], 0, sizeof VW[SCRATCH]);
    CHECK(w_start(SCRATCH) == GZ_OK);
    hp_sign(w);
}

/* One attempt's channel, opened by both nodes inside its round (chan_solo.h sc_in_round). */
static int hp_open(const ct_world_t *w, int a)
{
    uint64_t amount = 0;
    if (!a) op_rounds(w);
    else {                                                    /* an ack withheld: the first ends, and the host lets its channel go */
        op_withheld();
        CHECK(!ct_chan(0) && op_idx(0) && op_idx(0)->state == 3);
        op_next(w, 0x71);
    }
    CHECK(gz_tree_solo_channel(&ZD_T, w->seat - 1u, HP_TXID[a], &HP_VOUT[a], &amount) == 1);
    sc_id(HP_TXID[a], HP_VOUT[a], HP_ID[a]);
    memcpy(CT_ID, HP_ID[a], 32);
    CHECK(ct_reserve(1, w, w->prm->depth[w->seat - 1u], &CT_C[1]) == 200);
    op_start();
    for (int i = 0; i < 8; i++) w_turn();
    CHECK(ct_chan(0) && ct_chan(0)->active && ct_chan(0)->in_round && ct_chan(0)->e.p.own_n == 0);
    return ct_chan(0) != NULL;
}

/* The plan of the round r, whose tree is HP_T, made as the creation round will hand it over, by node n's command. */
static int hp_plan(int n, gz_sign_round_t *r, const ct_world_t *w, uint32_t wind_down)
{
    static uint8_t sigs[GZ_REC_MAX_NODES][64];
    gz_tree_build_in_t in;
    gz_rec_def_t def;
    zd_sign(r, w->scripts);
    for (uint32_t i = 0; i < HP_T.n_nodes; i++) memcpy(sigs[i], r->final_sig[i], 64);
    memset(&in, 0, sizeof in);
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.capacity = w->prm->capacity;
    in.levels = w->prm->levels; in.n_levels = w->prm->n_levels; in.fixed_levels = w->pr->fixed_levels; in.n_members = 3;
    in.host_key = w->pr->participants[0].factory_key;
    in.member_keys = (const uint8_t(*)[33])ZD_SOLO_KEYS;
    in.end_height = w->pr->end_height;
    in.tree_feerate = w->pr->tree_feerate;
    in.lstock_csv = w->pr->lstock_delay;
    memcpy(in.funding_txid, w->pr->funding_txid, 32);
    in.funding_vout = w->pr->funding_vout;
    in.funding_amount = w->pr->funding_amount;
    memset(&def, 0, sizeof def);
    def.scope = w->scope; def.in = &in;
    def.sigs = (const uint8_t(*)[64])sigs; def.n_nodes = HP_T.n_nodes;
    def.scripts = w->scripts;
    def.payout_rate = w->pr->tree_feerate;
    def.end_height = w->pr->end_height;
    def.wind_down = wind_down;
    gz_xf_consts_signet(&def.k, 0);
    gz_node_rec_arm(N[n].n, &def);
    return w_cmd(n, GZ_TE_CMD_REC_ARM, NULL, 0);
}

static void hp_body(const ct_world_t *w)
{
    const uint32_t m = w->seat - 1u, wd = ZD_SOLO_E - 200u;
    gz_rec_status_t st;
    chp_chan_t *k;
    gz_node_t *c;
    if (!hp_open(w, 0) || !hp_open(w, 1)) return;
    HP_T = ZD_T;
    /* its funding is buried: the channel is Live, saved by the funding engine's own report. Payments, and so a commitment the
     * host may publish (H22), are for a Live channel only */
    rd_guard(0, w, 0x71, GZ_FUND_G_LIVE);
    rd_report(0, w, GZ_FUND_R_LIVE, 0x71);
    CHECK(ct_chan(0) && ct_chan(0)->live.have);
    /* the member's two keys, as the lobby asks for them (core/lobby/host.c): never the same one */
    CHECK(memcmp(ct_chan(0)->peer.key, ct_chan(0)->other_factory, 33) != 0);
    CHECK(!memcmp(ct_chan(0)->other_factory, ZD_SOLO_KEYS[m], 33));
    HP_LINK = CT_LINK[0];
    memset(&HP, 0, sizeof HP);
    if (!(CT_XMEM = calloc(1, gz_node_exit_size())) || !(CT_RMEM = calloc(1, gz_node_rec_size()))) abort();
    LG_NUM[SCRATCH] = 0;                                      /* another journal: its own numbers and acts */
    LG_NLID[SCRATCH] = LG_NIDS[SCRATCH] = 0;
    CHECK(ct_replay(0, N[0].n_batches, &k) == GZ_OK);
    N[SCRATCH].on_action = hp_action;
    CHECK(hp_plan(SCRATCH, op_round(1), w, wd) == 200);
    HP.fund = 900;
    hp_restart(w);
    c = N[SCRATCH].n;
    CHECK(!hp_chan(0) && hp_chan(1));                         /* the funded attempt's channel, and the failed one's gone for good */
    if (!hp_chan(1)) { ct_replay_end(); return; }
    for (uint32_t h = wd - 400u; h <= wd; h += 50u) {
        NOW += 300000u * 50u;
        hp_look(h);
        if (h == wd - 400u) w_peer(SCRATCH, &HP_LINK, 1, 0, 0, 0);
        CHECK(gz_node_rec_status(c, w->scope, m, &st) && st.why == GZ_XHR_WHY_NONE);   /* its commitment is there to publish. Kills rec-own-seat-txid, rec-own-seat-vout */
        CHECK(h == wd || !hp_chan(1)->e.p.stopped);
    }
    CHECK(st.noticed_at != 0 && st.notice_sent == 1);
    CHECK(HP.notes >= 1 && HP.other_notes == 0);              /* on the member's own link. Kills rec-notice-tree-key */
    /* the stop, saved */
    CHECK(st.started_at == wd);
    CHECK(hp_chan(1)->e.p.stopped);                           /* kills rec-own-stop-op */
    CHECK(hp_was_sent(HP_T.node[0].txid));
    hp_restart(w);
    c = N[SCRATCH].n;
    CHECK(hp_chan(1) && hp_chan(1)->e.p.stopped);
    /* the path confirmed, a step a block, and then its commitment: the one on the plan's output */
    for (uint32_t i = 0, h = wd + 1u; i < HP_T.n_nodes + 2u; i++, h++) {
        NOW += 600000u;
        for (uint32_t n = 0; n < HP_T.n_nodes; n++)
            if (!HP.in[n] && hp_was_sent(HP_T.node[n].txid)) HP.in[n] = h;
        hp_look(h);
    }
    CHECK(hp_was_sent(hp_chan(1)->e.p.own_txid));
    CHECK(gz_node_rec_status(c, w->scope, m, &st) && st.why == GZ_XHR_WHY_NONE && st.loss_at == 0);
    ct_replay_end();
    free(CT_XMEM);
    free(CT_RMEM);
    CT_XMEM = CT_RMEM = NULL;
}

#if SC_ON
/* ---- one host with both: its plan saved, its channels paid over, and started again ------------------------------
 *
 * The two other tests of a host hold one each: this file's has a plan and no payment, chan_pay_on.h's the payments and no
 * plan. Here the plan is saved between the round and its funding, as a program's is, and the host is then ended after the
 * payments and at every record of one. A start gives back both, the plan once, and the recovery reads each channel as
 * the payments left it: that commitment, not the first, is what would get the host its money back. */
static void *PP_MEM;

static void pp_plan(const ct_world_t *w)
{
    static gz_sign_round_t r;
    gz_node_t *c = N[PO_H].n;
    po_exit_mem(PO_H, 1);
    if (!(PP_MEM = calloc(1, gz_node_rec_size()))) abort();
    N[PO_H].cfg.rec_mem = c->cfg.rec_mem = PP_MEM;
    N[PO_H].cfg.rec_mem_size = c->cfg.rec_mem_size = gz_node_rec_size();
    CHECK(gz_rec_init(c) == GZ_OK && gz_rec_on(c));
    HP_T = ZD_T;
    r = *po_round(PO_H);
    CHECK(hp_plan(PO_H, &r, w, ZD_SOLO_E - 200u) == 200);
}

/* The host's plan is there, saved once, and its recovery reads member m's channel with `sat` on the member's side. */
static int pp_holds(const ct_world_t *w, int m, uint64_t sat)
{
    static gz_chhp_t h;
    static gz_chhp_scratch_t sc;
    static gz_xhr_chan_t at;
    static uint8_t tx[GZ_XHR_MAX_COMMIT];
    static gz_che_persist_t was;
    gz_node_t *c = N[PO_H].n;
    gz_outpoint_t fo, op;
    gz_rec_status_t st;
    chp_chan_t *k = po_ch(PO_H, m);
    uint64_t amount = 0;
    int ok;
    memcpy(fo.txid, po_round(PO_H)->def.funding_txid, 32);
    fo.vout = po_round(PO_H)->def.funding_vout;
    ok = gz_rec_planned(c, w->scope, &fo) && h_records_of(&N[PO_H], GZ_REC_INPUTS) == 1 &&
         gz_node_rec_status(c, w->scope, po_seat(m) - 1u, &st) && !st.started_at && !st.noticed_at;
    if (!ok || !k || gz_tree_solo_channel(&HP_T, po_seat(m) - 1u, op.txid, &op.vout, &amount) != 1) return 0;
    memset(&at, 0, sizeof at);
    was = k->e.p;                                                  /* the stand-in signer signs nothing: signed for this read alone */
    hp_sign_own(k, po_seat(m), op.vout);
    ok = gz_chp_rec_read(c, w->scope, ZD_SOLO_KEYS[po_seat(m) - 1u], &op,
                         HP_T.node[HP_T.leaf_state[po_seat(m) - 1u]].out_script[op.vout], &h, &sc, &at, tx, sizeof tx);
    k->e.p = was;
    return ok == 1 && at.present && !at.stopped && !at.behind && at.own_n == k->e.p.own_n && at.balance == sat && (!sat || at.own_n > 0);
}

static void po_planned(const ct_world_t *w)
{
    int cuts = 0, paid = 0, waited = 0;
    PO_BEFORE_LIVE = pp_plan;
    if (po_ready(w)) {
        CHECK(pp_holds(w, PO_A, 0) && pp_holds(w, PO_B, 0));
        CHECK(po_give(PO_A, 60, "pl-a") && po_give(PO_B, 40, "pl-b"));
        CHECK(pp_holds(w, PO_A, 60) && pp_holds(w, PO_B, 40));     /* kills payon-planned-unread */
        CHECK(po_restart(PO_H, N[PO_H].n_batches));
        CHECK(pp_holds(w, PO_A, 60) && pp_holds(w, PO_B, 40));
        w_tip(PO_H, 1001);
        po_turns();
        CHECK(po_bal(PO_A) == 60 && po_bal(PO_B) == 40);
        CHECK(po_give(PO_A, 5, "pl-c"));                           /* and it pays on */
        CHECK(pp_holds(w, PO_A, 65) && pp_holds(w, PO_B, 40));
        for (int cut = 1; cut < 40 && po_kill_at(PO_H, cut, 1, &paid, &waited); cut++, cuts++)
            CHECK(pp_holds(w, PO_A, po_bal(PO_A)) && pp_holds(w, PO_B, 40));
        CHECK(cuts >= 6 && paid > 0);
        no_errors(0);
    }
    PO_BEFORE_LIVE = NULL;
    N[PO_H].n->rec = NULL;
    N[PO_H].cfg.rec_mem = N[PO_H].n->cfg.rec_mem = NULL;
    N[PO_H].cfg.rec_mem_size = N[PO_H].n->cfg.rec_mem_size = 0;
    free(PP_MEM);
    PP_MEM = NULL;
    po_exit_mem(PO_H, 0);
}
#endif

static void test_hostrec_solo(void)
{
    if (!SC_ON) return;
    ZD_SOLO = 1;
    CT_BODY = hp_body;
    for (uint32_t seat = 1; seat <= 3; seat++) zd_gate_at(seat);
    CT_BODY = NULL;
    ZD_SOLO = 0;
}

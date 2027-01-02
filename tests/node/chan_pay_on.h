/* Payments on (docs/notes/d2-open.md 10, S-B and S-C; D-payon-1 to 5; core/node/chanpart.c pay_opens, zbgate.c
 * gz_c_zb_credit_host, chanterms.c gz_ct_fee). Included by test_node_lobby.c after chan_solo.h; HH-47.
 *
 * The world: a host (node 0) and two members (node 1 at seat 2, node 3 at seat 3), whole nodes, on one solo-tree
 * round of real bytes and real signatures. The two members' channels are outputs 0 and 1 of one transaction. The
 * channels are opened inside the round, their funding is found buried by each side's own chain view, and channel_ready
 * goes both ways: from there everything is what the program runs, without --test-pay-live. The gate that opens the
 * payments is the node's own, on the round each side holds.
 *
 * What stands in for a part that is not open yet, and so has never run together: the round is put into each signing
 * engine by hand (no program proposes, joins or loads a solo tree), again at each start where the load would put it;
 * the member's reservation is a command's (D-solochan-5); the channel signer is chan_terms.h's, which signs anything
 * (the real one holds no solo tree: GZ_SG_SOLO_HOLD). The onion and its keys are real. Each member's payouts and exit
 * plan are saved at its ack by the node's own code (po_ack), and a start reads them back from its journal.
 *
 * test_node_solo runs it ("pay-on", the ctests hostile_payments_on and hostile_payments_on_lost). In the library every program links a solo-tree
 * factory gives a channel no terms, so none of this world exists there (node_solo_locked). */

enum { PO_H = 0, PO_A = 1, PO_B = 3 };
static const int PO_NODE[3] = {PO_H, PO_A, PO_B};
static int PO_CTX[NN] = {0, 1, 2, 3, 4, 5, 6};
static uint8_t PO_ID[NN][32];                      /* the member's channel */
static gz_sign_round_t PO_ROUND[NN];               /* what the load would put into the engine at a start */
static uint8_t PO_FKEY[NN][33];
static const ct_world_t *PO_W;
static uint64_t PO_CAP;

static uint32_t po_seat(int n) { return n == PO_A ? 2u : 3u; }
static gz_sign_round_t *po_round(int n) { return op_round(n); }
static uint8_t PO_TAG = 0x3d;                      /* the factory's funding transaction's id, each byte */
static slot_t *po_slot(int n) { return &N[n].n->slots[gz_route_slot_by_scope(N[n].n, PO_W->scope)]; }

/* ---- the port: chan_terms.h's signer, with node keys whose secrets are here ------------------------------------- */

static void po_key(int n, lt_key_t *k, uint8_t sec[32])   /* lobby_test.h's key of this label, and what it is made from */
{
    static const char pre[] = "gazpacho test key: ";
    char l[64];
    if (n == PO_H) snprintf(l, sizeof l, "%snode 0 host key", pre);   /* whost: the key its links have */
    else snprintf(l, sizeof l, "%spay-on node %d", pre, n);
    lt_key(k, l + sizeof pre - 1);
    gz_ch_sha256((const uint8_t *)l, strlen(l), sec);
}
static int po_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                   gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    return fc_keys(NULL, scope, epoch, index, c + 40u * (uint32_t)*(int *)ctx, factory, bp, member_K, payout);
}
/* What a release asks of the signer beyond ct_sign_other: the commitment's own txid (J-1's ladder is on it). And a
 * signature is good for that very commitment only, so the two ends must build the same one each time. */
static int po_txid(const gz_ch_state_t *st, gz_ch_side_t side, uint8_t txid[32])
{
    static gz_ch_commit_t c;
    if (gz_ch_build_commitment(w_ctx(), st, side, &c) != GZ_CH_OK) return 0;
    memcpy(txid, c.txid, 32);
    return 1;
}
static int po_sign_other(void *ctx, const gz_ch_state_t *st, uint64_t n, CT_PAID const uint8_t v[66], gz_che_signed_t *o)
{
    const int s = *(int *)ctx;
#ifdef GZ_CHE_SIGNER_LIMIT
    if (ct_sign_other(ctx, st, n, paid, n_paid, v, o) != 0) return 1;
#else
    if (ct_sign_other(ctx, st, n, v, o) != 0) return 1;
#endif
    if (!po_txid(st, s ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER, o->txid)) return 1;
    memcpy(o->psig + 1, o->txid, 32);
    return 0;
}
static int po_complete(void *ctx, const gz_ch_state_t *st, uint64_t n, CT_PAID const uint8_t psig[GZ_CHE_PSIG_LEN], uint8_t sig[64],
                       uint8_t txid[32])
{
    const int s = *(int *)ctx;
#ifdef GZ_CHE_SIGNER_LIMIT
    if (ct_complete(ctx, st, n, paid, n_paid, psig, sig, txid) != 0) return 1;
#else
    if (ct_complete(ctx, st, n, psig, sig, txid) != 0) return 1;
#endif
    return !po_txid(st, s ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST, txid) || memcmp(psig + 1, txid, 32) != 0;
}
/* The real signer binds no channel whose tree it does not hold, and a restored wallet's seat, round and hold are gone: the
 * lobby whose channels member A's signer binds no more, or NULL (po_restored, with PO_UNBOUND). */
static const uint8_t *PO_UNHELD;
static int PO_UNBOUND;
/* The host's signer binds every channel but the one of this index `c` (1), or none (2) (po_held_at). */
static int PO_LEFT_OUT;
static uint32_t PO_LEFT_C;
static int po_bind(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *sg, uint8_t funding_txid[32], uint64_t *amount)
{
    if (PO_LEFT_OUT && *(int *)ctx == PO_H && (PO_LEFT_OUT == 2 || b->c == PO_LEFT_C)) return 1;
    if (PO_UNHELD && *(int *)ctx == PO_A && !memcmp(b->scope, PO_UNHELD, 32)) return 1;
    if (ct_bind(&CT_SIDE[*(int *)ctx ? 1 : 0], b, sg, funding_txid, amount) != 0) return 1;
    sg->sign_other = po_sign_other;
    sg->complete = po_complete;
    return 0;
}
static int po_hold(void *ctx, const gz_chan_hold_t *h) { return ct_hold(&CT_SIDE[*(int *)ctx ? 1 : 0], h); }
/* The first thing the channel part asks of the signer at a start, after every engine is loaded: the round is there. */
static void po_fee(int n, uint32_t base, uint32_t ppm, uint8_t out[32]);
static int po_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    int n = *(int *)ctx;
    uint8_t d[32];
    (void)scope; (void)epoch; (void)index; (void)c;
    if (PO_ROUND[n].state != GZ_SIGN_ROUND_FREE && po_round(n)->state == GZ_SIGN_ROUND_FREE) {
        memcpy(po_round(n), &PO_ROUND[n], sizeof PO_ROUND[n]);
        memcpy(n ? po_slot(n)->lobby.m.factory_key : po_slot(n)->lobby.h.me.factory_key, PO_FKEY[n], 33);
        po_fee(n, 0, 0, d);                        /* the lobby's saved terms are T1's; this world's have a fee of 0 */
    }
    return 0;
}
static int po_node_id(void *ctx, const uint8_t scope[32], uint32_t c, uint8_t id[33])
{
    lt_key_t k;
    uint8_t sec[32];
    (void)scope; (void)c;
    po_key(*(int *)ctx, &k, sec);
    memcpy(id, k.pub, 33);
    return 0;
}
static int po_ecdh(void *ctx, const uint8_t scope[32], uint32_t c, const uint8_t p[33], uint8_t ss[32])
{
    lt_key_t k;
    secp256k1_pubkey pk;
    uint8_t sec[32], b[33];
    size_t n = 33;
    (void)scope; (void)c;
    po_key(*(int *)ctx, &k, sec);
    if (!secp256k1_ec_pubkey_parse(TCTX, &pk, p, 33) ||
        !secp256k1_ec_pubkey_tweak_mul(TCTX, &pk, sec) ||
        !secp256k1_ec_pubkey_serialize(TCTX, b, &n, &pk, SECP256K1_EC_COMPRESSED))
        return 1;
    gz_ch_sha256(b, 33, ss);
    return 0;
}
static int po_string(void *ctx, const uint8_t scope[32], uint32_t c, const gz_pay_invoice_t *inv, char *out, size_t cap)
{
    (void)ctx; (void)scope; (void)c;
    snprintf(out, cap, "lntbs-pay-on-%02x%02x", inv->hash[0], inv->hash[1]);
    return 0;
}
#define PO_PORT(n) {.ctx = &PO_CTX[n], .keys = po_keys, .bind = po_bind, .unbind = ct_unbind, .index = po_index, .hold = po_hold, \
                    .node_id = po_node_id, .onion_ecdh = po_ecdh, .invoice = po_string}
static const gz_chan_port_t PO_PORTS[4] = {PO_PORT(0), PO_PORT(1), PO_PORT(2), PO_PORT(3)};

/* ---- the world -------------------------------------------------------------------------------------------------- */

static chp_chan_t *po_ch(int n, int m)   /* member m's channel at node n */
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (N[n].n->chp->ch[i].used && !memcmp(N[n].n->chp->ch[i].channel_id, PO_ID[m], 32)) return &N[n].n->chp->ch[i];
    return NULL;
}

static void po_turns(void)
{
    for (int i = 0; i < 6; i++) w_turn();
}

/* One message, the oldest on its way; 0 when there is none. */
static int po_step(void)
{
    for (size_t k = 0; k < NQ; k++) {
        wmsg_t m = Q[k];
        const wconn_t *c;
        if (!m.rec) continue;
        Q[k].rec = NULL;
        c = conn_of_member_key(m.to == 0 ? m.link.remote.key : m.link.local.key);
        if (c && c->up == 1 && ALIVE[m.to]) w_msg(m.to, &m.link, m.kind, m.scope, m.rec, m.len);
        free(m.rec);
        return 1;
    }
    NQ = 0;
    return 0;
}

static void po_final(int n)   /* node n's round as it holds it once complete: the host every signature, a member its own */
{
    gz_sign_round_t *r = po_round(n);
    memset(r->have_final, 0, sizeof r->have_final);
    for (uint16_t i = 0; i < r->def.n_items; i++) {
        r->have_final[i] = n == PO_H;
        for (uint8_t k = 1; k < r->def.items[i].n_signers; k++)
            if (n != PO_H && r->def.items[i].signers[k] == r->me) r->have_final[i] = 1;
    }
    r->tier_state[0] = GZ_SIGN_TIER_DONE;
    r->state = n == PO_H ? GZ_SIGN_ROUND_DONE : GZ_SIGN_ROUND_COMPLETE;
}

/* Member n's ack, as its node makes it: the payouts by the held hook, the plan after them, saved; its end-date walk
 * (exit.md 6.4a) is what the gate asks for last. A host has none of its own: nothing is saved there. */
static void po_ack(int n)
{
    gz_record_t recs[4];
    gz_action_list_t al;
    gz_action_t a;
    const size_t mark = h_mark(&N[n]);
    const gz_xe_t *x;
    memset(recs, 0, sizeof recs);
    CHECK(zd_held(N[n].n, po_round(n), recs) == 1);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = recs;
    a.u.save.n_records = 1;
    gz_action_list_init(&al, N[n].slots, GZ_NODE_LIST_ACTIONS, N[n].bytes, GZ_NODE_LIST_BYTES);
    CHECK(gz_action_list_add(&al, &a) == GZ_OK && gz_xs_plan_at_ack(N[n].n, PO_W->scope, &al) == GZ_OK);
    h_execute(&N[n], &al);
    post(n, mark);
    confirm(n);
    x = gz_xs_find(N[n].n, PO_W->scope);
    CHECK(x && x->have_plan && x->plan.solo && x->have_held);
}
static void po_exit_mem(int n, int on)   /* member n's exit engine: its memory, which a start uses again */
{
    gz_node_t *c = N[n].n;
    free(N[n].cfg.exit_mem);
    N[n].cfg.exit_mem = c->cfg.exit_mem = on ? calloc(1, gz_node_exit_size()) : NULL;
    N[n].cfg.exit_mem_size = c->cfg.exit_mem_size = on ? gz_node_exit_size() : 0;
    if (on && !N[n].cfg.exit_mem) abort();
    memset(c->xs_used, 0, sizeof c->xs_used);
    CHECK(gz_xs_init(c) == GZ_OK && gz_xs_on(c) == on);
}

static void po_conditions(int n)
{
    N[n].n->api.have_cond = 1;
    N[n].n->api.cond.max_channel_feerate = 5000;
}

/* Node n's lobby says that the host's fee is this now, in the bytes it holds as the current terms (its ranges allow
 * it); `out` their digest. The round keeps the digest of what was frozen. */
static void po_fee(int n, uint32_t base, uint32_t ppm, uint8_t out[32])
{
    slot_t *s = po_slot(n);
    gz_terms_outer_t *o = n ? &s->lobby.m.terms : &s->lobby.h.terms;
    uint8_t *cur = n ? s->lobby.m.current : s->lobby.h.current;
    size_t *len = n ? &s->lobby.m.current_len : &s->lobby.h.current_len;
    static gz_terms_current_t v;
    int set = 0;
    for (uint8_t k = 0; k < o->n_adj; k++)
        if (o->adj[k].type == GZ_TT_FEE_BASE || o->adj[k].type == GZ_TT_FEE_PROP) { o->adj[k].min = 0; o->adj[k].max = 100000; }
    if (gz_terms_decode_current(cur, *len, o, &v) != GZ_TERMS_OK) { CHECK(0); return; }
    for (uint8_t k = 0; k < v.n_values; k++) {
        if (v.val[k].type == GZ_TT_FEE_BASE) { v.val[k].value = base; set |= 1; }
        if (v.val[k].type == GZ_TT_FEE_PROP) { v.val[k].value = ppm; set |= 2; }
    }
    CHECK(set == 3);
    *len = gz_terms_encode_current(&v, cur, GZ_TERMS_CURRENT_MAX);
    CHECK(*len > 0);
    gz_terms_current_digest(cur, *len, out);
}

/* Node n's chain view speaks of member m's own output, the one its channel spends. */
static uint32_t PO_CONF = 1;   /* how deep a spend is when it is reported; 0: seen in the mempool alone */
static void po_word(int n, int m, gz_chain_kind_t kind)
{
    gz_event_t ev;
    const chp_chan_t *k = po_ch(n, m);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    memcpy(ev.u.chain.outpoint.txid, k->chan_txid, 32);
    ev.u.chain.outpoint.vout = k->chan_vout;
    ev.u.chain.confirmations = kind == GZ_CHAIN_OUTPOINT_SPENT ? PO_CONF : 0;
    if (kind == GZ_CHAIN_OUTPOINT_SPENT) memset(ev.u.chain.txid, 0xe7, 32);
    CHECK(w_event(n, &ev) == GZ_OK);
}

/* A channel over no factory at the host, by the test command: saved at once, in the first free place. */
static int PO_STANDIN;
static void po_standin(void)
{
    uint8_t peer[33], other[33], K[33], pay[34] = {0x51, 0x20}, ki[4], ci[4], bps[5 * 33];
    gz_ch_basepoints_t bp;
    CHECK(fc_point(20, 0, peer) && fc_point(21, 0, other) && fc_point(23, 0, K) && fc_bp(22, 0, &bp));
    memcpy(pay + 2, K + 1, 32);
    gz_put_u32(ki, 0);
    gz_put_u32(ci, 30);                            /* no reservation's */
    memcpy(bps, bp.revocation, 33);
    memcpy(bps + 33, bp.payment, 33);
    memcpy(bps + 66, bp.delayed, 33);
    memcpy(bps + 99, bp.htlc, 33);
    memcpy(bps + 132, bp.anchor, 33);
    h_arg_t a[8] = {{12, peer, 33}, {14, PO_W->scope, 32}, {16, ki, 4}, {18, ci, 4}, {20, other, 33},
                    {22, bps, sizeof bps}, {24, K, 33}, {26, pay, 34}};
    CHECK(w_cmd(PO_H, 0x7e91, a, 8) == 200);
}

/* The two channels opened inside the round, both commitments 0 stored on every side; nothing is Live. 1 when so. */
static int po_open(const ct_world_t *w)
{
    PO_W = w;
    memset(PO_ROUND, 0, sizeof PO_ROUND);
    memset(PO_ID, 0, sizeof PO_ID);
    memset(CT_HELD, 0, sizeof CT_HELD);
    CHECK(w->seat == 2);
    op_rounds(w);
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);          /* one stand-in signer for both members */
    memcpy(po_round(PO_B), po_round(PO_A), sizeof(gz_sign_round_t));
    po_round(PO_B)->me = 3;
    N[PO_B].rnd += 50000;                          /* two wallets draw different secrets: the harness's draw alike */
    w_tip(PO_B, 1000);
    for (int i = 0; i < 3; i++) {
        const int n = PO_NODE[i];
        slot_t *s = po_slot(n);
        N[n].cfg.chan = N[n].n->cfg.chan = &PO_PORTS[n];
        N[n].cfg.tree_crypto = N[n].n->cfg.tree_crypto = N[PO_A].n->cfg.tree_crypto;
        memcpy(PO_FKEY[n], w->pr->participants[n ? po_seat(n) : 0].factory_key, 33);
        memcpy(n ? s->lobby.m.factory_key : s->lobby.h.me.factory_key, PO_FKEY[n], 33);
        /* record 10 of the signed proposal: the terms as they were frozen, whose fee is 0 as in every lobby the program
         * opens today (T1's is not) */
        CHECK(!memcmp(s->host ? s->lobby.h.current_digest : s->lobby.m.current_digest, po_slot(PO_H)->lobby.h.current_digest, 32));
        po_fee(n, 0, 0, po_round(n)->def.terms_digest);
        CHECK(!memcmp(po_round(n)->def.terms_digest, po_round(PO_H)->def.terms_digest, 32));
        if (n == PO_H) continue;
        if (!gz_xs_on(N[n].n)) po_exit_mem(n, 1);  /* it is there already, with its first factory, when this is a second */
        po_conditions(n);
        s->cond.max_channel_feerate = 5000;
    }
    for (int i = 1; i < 3; i++) {
        const int n = PO_NODE[i];
        ct_world_t at = *w;
        uint8_t txid[32];
        uint32_t vout = 9, c = 0;
        uint64_t amount = 0;
        at.seat = po_seat(n);
        CHECK(gz_tree_solo_channel(&ZD_T, at.seat - 1u, txid, &vout, &amount) == 1 && vout == at.seat - 2u);
        sc_id(txid, vout, PO_ID[n]);
        memcpy(CT_ID, PO_ID[n], 32);
        CHECK(ct_reserve(n, &at, w->prm->depth[at.seat - 1u], &c) == 200);
    }
    CHECK(!memcmp(PO_ID[PO_A], PO_ID[PO_B], 31));  /* two channels of one transaction */
    op_start();
    if (PO_STANDIN == 1) po_standin();             /* between the places the two channels took and their records */
    po_turns();
    for (int i = 1; i < 3; i++) {
        const int n = PO_NODE[i];
        const chp_chan_t *h = po_ch(PO_H, n), *m = po_ch(n, n);
        CHECK(h && m && h->e.p.own_n == 0 && m->e.p.own_n == 0 && h->e.p.other_n == 0 && m->e.p.other_n == 0);
        if (!h || !m) return 0;
        CHECK(!h->pay_open && !m->pay_open);                       /* nothing Live yet; kills payon-host-live */
        PO_CAP = gz_che_unprotected_max(&m->e);
    }
    for (int i = 0; i < 3; i++) po_final(PO_NODE[i]);
    for (int i = 1; i < 3; i++) po_ack(PO_NODE[i]);
    CHECK(PO_CAP > 0 && PO_CAP <= 10000);
    /* the whole round is held, a solo tree and signed; its funding is not found Live: each is asked at a tip, and the
     * gate says no */
    for (int i = 0; i < 3; i++) w_tip(PO_NODE[i], 1000);
    for (int i = 1; i < 3; i++) CHECK(!po_ch(PO_H, PO_NODE[i])->pay_open && !po_ch(PO_NODE[i], PO_NODE[i])->pay_open);   /* kills payon-by-gate */
    return 1;
}

/* A timer of node n's signing engine with nothing to do. */
static void po_tick(int n)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED;
    ev.u.timer.timer_id = gz_timer_pack(GZ_AREA_ROUND, 0, 0x5347u);
    w_event(n, &ev);
}
/* Node n's view has answered the watch of each channel output it holds: until then a member holds every credit back, and
 * a host re-establishes no channel (host_watches). */
static void po_synced(int n)
{
    if (n != PO_H) { po_word(n, n, GZ_CHAIN_WATCH_SYNCED); return; }
    for (int i = 1; i < 3; i++) po_word(PO_H, PO_NODE[i], GZ_CHAIN_WATCH_SYNCED);
}
static int PO_AT_LIVE;   /* channels opened by the report itself, no later tip needed */
static void po_live(int n)
{
    rd_guard(n, PO_W, PO_TAG, GZ_FUND_G_LIVE);
    rd_report(n, PO_W, GZ_FUND_R_LIVE, PO_TAG);
    po_tick(n);                                                /* any event: the step that found it Live ends */
    PO_AT_LIVE += po_ch(n, n ? n : PO_A)->pay_open;
    w_tip(n, 1001);
    po_synced(n);
}

/* The same, Live on every side and ready. */
static void (*PO_BEFORE_LIVE)(const ct_world_t *w);               /* what the host does between the round and its funding */
static int po_ready(const ct_world_t *w)
{
    if (!po_open(w)) return 0;
    if (PO_BEFORE_LIVE) PO_BEFORE_LIVE(w);
    PO_AT_LIVE = 0;
    for (int i = 0; i < 3; i++) po_live(PO_NODE[i]);
    CHECK(PO_AT_LIVE == 3);                                        /* kills payon-at-live */
    po_turns();
    for (int i = 1; i < 3; i++) {
        const chp_chan_t *h = po_ch(PO_H, PO_NODE[i]), *m = po_ch(PO_NODE[i], PO_NODE[i]);
        const int ok = h && m && h->live.alias && h->live.alias == m->live.alias && !h->e.p.reest && !m->e.p.reest;
        CHECK(ok);
        if (!ok) return 0;
    }
    return 1;
}

/* The payments of node n that no time and no block frees. */
static int po_waits_at(int n)
{
    gz_pay_wait_t w;
    gz_pay_records_wait(&N[n].n->chp->pay, &w);
    return (int)w.pending;
}

static void po_end(void)
{
    memset(PO_ROUND, 0, sizeof PO_ROUND);
    H_REQ = "req-1";
}

/* ---- commands and balances -------------------------------------------------------------------------------------- */

/* The member's invoice for `sat`; its decoded form, which every test build prints, into inv. The command's status. */
static int po_invoice(int m, uint64_t sat, uint8_t inv[GZ_PAY_CMD_INVOICE_LEN])
{
    static const char head[] = "pay-test-invoice decoded=";
    uint8_t amt[8], exp[8];
    size_t mark = N[m].n_log;
    int st, got = 0;
    gz_put_u64(amt, sat);
    gz_put_u64(exp, 3600);
    h_arg_t a[2] = {{12, amt, 8}, {14, exp, 8}};
    st = w_cmd(m, 0x0601, a, 2);
    for (size_t i = mark; i < N[m].n_log; i++) {
        char t[600];
        if (N[m].log[i].a.kind != GZ_ACTION_NOTIFY || N[m].log[i].a.u.notify.code != GZ_NOTIFY_LOG) continue;
        h_text(N[m].log[i].a.u.notify.bytes, 0, t, sizeof t);
        if (strncmp(t, head, sizeof head - 1) || strlen(t) != sizeof head - 1 + 2 * GZ_PAY_CMD_INVOICE_LEN) continue;
        for (size_t k = 0; k < GZ_PAY_CMD_INVOICE_LEN; k++) {
            unsigned v = 0;
            CHECK(sscanf(t + sizeof head - 1 + 2 * k, "%2x", &v) == 1);
            inv[k] = (uint8_t)v;
        }
        got++;
    }
    CHECK(got == (st == 201));                                     /* printed without --test-pay-live; kills payon-invoice-live-only */
    return st;
}

static int po_hostpay(int m, const uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], const char *req)
{
    h_arg_t a[2] = {{12, PO_ID[m], 32}, {14, inv, GZ_PAY_CMD_INVOICE_LEN}};
    int st;
    H_REQ = req;
    st = w_cmd(PO_H, 0x7e98, a, 2);
    H_REQ = "req-1";
    return st;
}

static int po_send(int m, const uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], uint64_t total, const char *req)   /* total: sat, the fee in it */
{
    uint8_t limit[8], amount[8], all[8];
    int st;
    gz_put_u64(limit, 100000);
    gz_put_u64(amount, gz_get_u64(inv + 65) / 1000u);
    gz_put_u64(all, total);
    h_arg_t a[4] = {{12, inv, GZ_PAY_CMD_INVOICE_LEN}, {14, limit, 8}, {16, amount, 8}, {18, all, 8}};
    H_REQ = req;
    st = w_cmd(m, 0x0602, a, 4);
    H_REQ = "req-1";
    return st;
}

/* Member m's balance, when both ends hold the same on both commitments and nothing is under way; else ~0. */
static uint64_t po_bal(int m)
{
    const chp_chan_t *h = po_ch(PO_H, m), *k = po_ch(m, m);
    const gz_che_persist_t *a, *b;
    if (!h || !k) return UINT64_MAX;
    a = &h->e.p;
    b = &k->e.p;
    if (a->failed || b->failed || a->own_state.n_htlcs || a->other_state.n_htlcs || b->own_state.n_htlcs || b->other_state.n_htlcs) return UINT64_MAX;
    if (a->own_state.member_balance != b->other_state.member_balance || a->other_state.member_balance != b->own_state.member_balance ||
        a->own_state.member_balance != b->own_state.member_balance)
        return UINT64_MAX;
    return b->own_state.member_balance;
}

/* What a refused payment must leave: every node's journal and messages as they were. */
static struct { size_t batches[NN], sent; uint64_t bal[NN]; } PO_WAS;
static void po_mark(void)
{
    for (int i = 0; i < 3; i++) PO_WAS.batches[PO_NODE[i]] = N[PO_NODE[i]].n_batches;
    PO_WAS.sent = NSENT;
    for (int i = 1; i < 3; i++) PO_WAS.bal[PO_NODE[i]] = po_bal(PO_NODE[i]);
}
static int po_same(int line)
{
    int ok = NSENT == PO_WAS.sent;
    for (int i = 0; i < 3; i++) ok &= N[PO_NODE[i]].n_batches == PO_WAS.batches[PO_NODE[i]];
    for (int i = 1; i < 3; i++) ok &= PO_WAS.bal[PO_NODE[i]] != UINT64_MAX && po_bal(PO_NODE[i]) == PO_WAS.bal[PO_NODE[i]];
    if (!ok) printf("  po_same: line %d: something moved (sent %zu, was %zu)\n", line, NSENT, PO_WAS.sent);
    return ok;
}
#define PO_SAME() CHECK(po_same(__LINE__))

static int po_refused(int n, size_t mark, const char *why)
{
    char t[80];
    snprintf(t, sizeof t, "pay-refused reason=%s", why);
    if (said(n, mark, t) == 1) return 1;
    for (size_t i = mark; i < N[n].n_log; i++)
        if (N[n].log[i].a.kind == GZ_ACTION_NOTIFY) printf("  node %d said: %s\n", n, N[n].log[i].text);
    return 0;
}

/* The host pays member m `sat`, to the end. */
static int po_give(int m, uint64_t sat, const char *req)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    uint64_t was = po_bal(m);
    if (po_invoice(m, sat, inv) != 201 || po_hostpay(m, inv, req) != 202) return 0;
    po_turns();
    return po_bal(m) == was + sat;
}

/* A chan-own-raw line of node n (every test build prints it, at a member too) is the very commitment of member m's
 * channel that it holds as its own now, by its txid, and one of its outputs is `sat`. 1 when so. */
static int po_raw(int n, int m, uint64_t sat)
{
    static uint8_t raw[1024], bare[1024];
    const gz_che_persist_t *e = &po_ch(n, m)->e.p;
    int found = 0;
    for (int i = 0; i < RAW_KEPT && !found; i++) {
        const char *h = strstr(RAW_LINE[n][i], " hex=");
        uint8_t txid[32], le[8];
        size_t len = 0, bl = 0;
        int wit = 0, pays = 0;
        gz_tx_info_t f;
        if (!h) continue;
        for (h += 5; h[0] && h[1] && len < sizeof raw; h += 2) {
            unsigned v = 0;
            CHECK(sscanf(h, "%2x", &v) == 1);
            raw[len++] = (uint8_t)v;
        }
        if (!gz_xe_strip_witness(raw, len, bare, sizeof bare, &bl, &wit) || !wit || !gz_tx_parse(bare, bl, &f)) continue;
        gz_tx_txid(bare, bl, txid);
        for (int k = 0; k < 8; k++) le[k] = (uint8_t)(sat >> (8 * k));
        for (size_t k = 0; k + 8 <= bl; k++) pays |= !memcmp(bare + k, le, 8);
        found = pays && !memcmp(txid, e->own_txid, 32);
    }
    return found;
}

/* ---- the outcomes ----------------------------------------------------------------------------------------------- */

static void po_pays(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], one[GZ_PAY_CMD_INVOICE_LEN];
    size_t mark;
    if (!po_ready(w)) return;
    CHECK(!N[PO_H].n->cfg.test_pay_live && !N[PO_A].n->cfg.test_pay_live);
    for (int i = 1; i < 3; i++) {
        const int m = PO_NODE[i];
        const chp_chan_t *h = po_ch(PO_H, m), *k = po_ch(m, m);
        CHECK(h->pay_open && k->pay_open && h->e.cfg.gate_passed && k->e.cfg.gate_passed);   /* kills payon-never, payon-gate-passed */
        CHECK(h->e.cfg.host_stop_credit == h->ct.stop_credit && k->e.cfg.host_stop_credit == gz_ct_stop(&k->ct, 1));
        CHECK(po_bal(m) == 0);                                     /* row 29: nothing at commitment 0 */
        CHECK(po_raw(m, m, 330) && po_raw(PO_H, m, 100000));   /* its anchor; all of it to the host. Kills payon-own-raw-open */
    }
    /* one satoshi over the cap, at once: refused, nothing moved */
    po_mark();
    mark = h_mark(&N[PO_A]);
    CHECK(po_invoice(PO_A, PO_CAP + 1, inv) == 409 && po_refused(PO_A, mark, "above_receivable"));
    PO_SAME();
    CHECK(po_invoice(PO_A, 1, one) == 201);
    /* the cap itself goes through, and both ends agree */
    CHECK(po_invoice(PO_A, PO_CAP, inv) == 201);
    CHECK(gz_get_u32(inv + 159) == 0 && gz_get_u32(inv + 163) == 0);   /* the host's fee: 0 in these terms */
    CHECK(po_hostpay(PO_A, inv, "cap") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == PO_CAP && po_bal(PO_B) == 0);            /* kills payon-design2 */
    CHECK(po_raw(PO_A, PO_A, PO_CAP) && po_raw(PO_H, PO_A, PO_CAP));   /* kills payon-own-raw-pay */
    /* and one satoshi more, on the invoice the member made while it had room: the host refuses */
    po_mark();
    mark = h_mark(&N[PO_H]);
    CHECK(po_hostpay(PO_A, one, "one-more") == 409 && po_refused(PO_H, mark, "above_receivable"));
    mark = h_mark(&N[PO_A]);
    CHECK(po_invoice(PO_A, 1, inv) == 409 && po_refused(PO_A, mark, "above_receivable"));
    PO_SAME();
    /* the same payment asked for again: the one on record, nothing more */
    CHECK(po_bal(PO_A) == PO_CAP);
    /* the neighbour under the same transaction is paid from it, through the host, at a fee of 0 */
    CHECK(po_invoice(PO_B, PO_CAP - 100, inv) == 201);
    CHECK(po_send(PO_A, inv, PO_CAP - 100, "to-b") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 100 && po_bal(PO_B) == PO_CAP - 100);
    /* over the balance: refused, nothing moved */
    CHECK(po_invoice(PO_B, 100, inv) == 201 && po_invoice(PO_A, 10, one) == 201);
    CHECK(po_send(PO_A, inv, 100, "all") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 0 && po_bal(PO_B) == PO_CAP);
    CHECK(po_send(PO_B, one, 10, "back") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 10 && po_bal(PO_B) == PO_CAP - 10);
    CHECK(po_invoice(PO_B, 10, inv) == 201);
    CHECK(po_send(PO_A, inv, 10, "again") == 202);
    po_turns();
    CHECK(po_invoice(PO_A, 500, inv) == 201 && po_bal(PO_A) == 0);
    CHECK(po_give(PO_A, 50, "fifty"));
    CHECK(po_send(PO_B, inv, 500, "half") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 550 && po_bal(PO_B) == PO_CAP - 500);
    if (PO_CAP > 551) {
        CHECK(po_invoice(PO_B, 500, inv) == 201 && po_send(PO_A, inv, 500, "500") == 202);
        po_turns();
        CHECK(po_give(PO_A, 1, "one") && po_bal(PO_A) == 51);
    }
    no_errors(0);
}

/* ---- a start ---------------------------------------------------------------------------------------------------- */

/* The connection of node n goes, with all that was on its way; then it is there again. */
static void po_cut_links(int n)
{
    lt_key_t hk;
    whost(&hk);
    for (size_t k = 0; k < NQ; k++) { free(Q[k].rec); Q[k].rec = NULL; }
    NQ = 0;
    for (int i = 0; i < 64; i++) {
        wconn_t *c = &C[i];
        const gz_link_t hl = h_link(hk.pub, c->mlink.local.key);
        if (!c->used || (n && c->node != n) || c->up != 1) continue;
        c->up = 0;
        if (n) w_peer(PO_H, &hl, 0, 0, 0, 0);
        else w_peer(c->node, &c->mlink, 0, 1, c->epoch, c->index);
    }
}

static int PO_MOVED;     /* the saved slots were changed by the test: a channel need not come back in the one it had */
static int PO_NO_WORD;   /* the restarted node's chain view has not answered its watches yet */
/* Node n killed with the first `upto` of its batches written, all it had on its way lost, and started again from
 * them. The round is put into its signing engine as it was (PO_ROUND), where the load would put it. */
static size_t PO_STARTED;                 /* the log's length when the last start was over, before anything else happened */
static int po_restart(int n, size_t upto)
{
    h_t *h = &N[n];
    gz_status_t st;
    int was[NN];
    for (int i = 1; i < 3; i++) was[i] = po_ch(n, PO_NODE[i]) ? (int)(po_ch(n, PO_NODE[i]) - h->n->chp->ch) : -1;
    PO_ROUND[n] = *po_round(n);
    ALIVE[n] = 0;
    po_cut_links(n);
    for (int i = 0; i < 64; i++) if (C[i].used && n && C[i].node == n) C[i].wanted = 0;   /* its start asks again */
    CHECK(upto <= h->n_batches);
    while (h->n_batches > upto) {
        h_batch_t *b = &h->batches[--h->n_batches];
        for (size_t k = 0; k < b->n; k++) free((void *)(uintptr_t)b->recs[k].bytes.data);
        free(b->recs);
        memset(b, 0, sizeof *b);
    }
    /* the engine's rounds are the test's own, so its journal cannot know one that has ended (rd_kill) */
    for (size_t b = 0; b < upto; b++)
        if (h->batches[b].n == 1 && h->batches[b].recs[0].type == GZ_SIGN_REC_ROUND_ENDED) {
            free((void *)(uintptr_t)h->batches[b].recs[0].bytes.data);
            h->batches[b].n = 0;
        }
    CT_NOW[n ? 1 : 0] = 0;
    NT[n] = 0;
    view_restart(n);
    NOW += 60000;                                                  /* a link that comes back at once is closed */
    h_new_node(h);
    po_conditions(n);
    st = w_start(n);
    PO_STARTED = h->n_log;
    CHECK(st == GZ_OK && gz_node_error_status(h->n) == GZ_OK);
    if (st != GZ_OK) return 0;
    if (n == PO_H) rd_fund(n);
    rd_guard(n, PO_W, PO_TAG, GZ_FUND_G_LIVE);
    CHECK(po_round(n)->state == PO_ROUND[n].state);
    if (!po_ch(n, n ? n : PO_A)) return 0;
    for (int i = 1; i < 3; i++)                                    /* the payment records name a channel by its slot */
        CHECK(PO_MOVED || (po_ch(n, PO_NODE[i]) ? (int)(po_ch(n, PO_NODE[i]) - h->n->chp->ch) : -1) == was[i]);   /* kills open-slot-unsaved, open-slot-unread */
    if (!PO_NO_WORD) po_synced(n);
    return 1;
}

/* D-fix462b-6: a member with an older channel beside its live one, as after a restore: the older one is a copy of the live
 * one's state in another slot, before or after it (PO_OLD_AT 0 or 1). It is stopped (PO_OLD 0), on chain (1), failed (2),
 * or as good as the live one but another host's (3). Paying and being paid go over the live channel of the invoice's
 * host, whatever its slot; with none live the answer names why, by the one that comes nearest, and of the invoice's host
 * whenever the member has a channel with it. */
static int PO_OLD_AT, PO_OLD;
static void po_older(const ct_world_t *w)
{
    static chp_chan_t keep;                                        /* some megabytes: not on the stack */
    const int live = !PO_OLD_AT;
    h_t *h = &N[PO_A];
    uint8_t a[GZ_PAY_CMD_INVOICE_LEN], b[GZ_PAY_CMD_INVOICE_LEN], paid[GZ_PAY_CMD_INVOICE_LEN];
    chp_chan_t *o, *k;
    gz_bytes_t v;
    size_t mark;
    chp_t *p;
    if (!po_ready(w)) return;
    for (size_t i = 0; i < h->n_batches; i++)                      /* the live one's slot: the other of the two */
        for (size_t j = 0; j < h->batches[i].n; j++)
            if (h->batches[i].recs[j].type == 0x00050002u && gz_rec_find(h->batches[i].recs[j].bytes, 35, &v) == 1)
                *(uint8_t *)(uintptr_t)v.data = (uint8_t)live;
    PO_MOVED = 1;
    CHECK(po_restart(PO_A, h->n_batches));
    PO_MOVED = 0;
    w_tip(PO_A, 1001);
    po_turns();
    p = h->n->chp;
    k = po_ch(PO_A, PO_A);
    CHECK(k == &p->ch[live] && !p->ch[PO_OLD_AT].used);
    if (k != &p->ch[live] || p->ch[PO_OLD_AT].used) return;
    o = &p->ch[PO_OLD_AT];
    keep = *o;
    *o = *k;
    o->file = &((sg_mem_t *)h->n->cfg.sign_mem)->files[PO_OLD_AT];
    o->channel_id[0] ^= 0x55;
    p->pcfg.ch[PO_OLD_AT] = p->pcfg.ch[live];
    p->pay.cfg.ch[PO_OLD_AT] = p->pay.cfg.ch[live];
    p->pcfg.ch[PO_OLD_AT].e = p->pay.cfg.ch[PO_OLD_AT].e = &o->e;
    p->pay.cfg.ch[PO_OLD_AT].alias ^= 0x55;
    if (PO_OLD == 0) o->e.p.stopped = 1;
    if (PO_OLD == 1) o->on_chain = 1;
    if (PO_OLD == 2) o->e.p.failed = 1;
    if (PO_OLD == 3) { o->peer.key[5] ^= 1; p->pay.cfg.ch[PO_OLD_AT].host_id[5] ^= 1; }
    /* being paid (two live ones: either may be asked, so the live one is given its money first), then paying */
    if (PO_OLD == 3) o->used = 0;
    CHECK(po_give(PO_A, 500, "old-in"));                           /* kills pay-pick-first */
    o->used = 1;
    CHECK(po_invoice(PO_B, 40, b) == 201 && po_send(PO_A, b, 40, "old-out") == 202);   /* kills pay-pick-first, pay-pick-any-host */
    memcpy(paid, b, sizeof paid);
    po_turns();
    CHECK(po_bal(PO_A) == 460 && po_ch(PO_B, PO_B)->e.p.own_state.member_balance == 40);
    if (PO_OLD < 3) {
        /* the live one's host is away: that is what is said, not that the older one is not live */
        const uint8_t was = k->have_link;
        k->have_link = 0;
        mark = h_mark(h);
        CHECK(po_invoice(PO_A, 1, a) == 409 && po_refused(PO_A, mark, "host_offline"));   /* kills pay-pick-reason */
        k->have_link = was;
        /* as good as live in all but that it came with a backup */
        k->from_backup = 1;
        mark = h_mark(h);
        CHECK(po_invoice(PO_A, 1, a) == 409 && po_refused(PO_A, mark, "not_live"));   /* kills pay-pick-backup */
        k->from_backup = 0;
        /* and with none live: nothing is asked for, nothing paid */
        k->e.p.stopped = 1;
        mark = h_mark(h);
        CHECK(po_invoice(PO_A, 1, a) == 409 && po_refused(PO_A, mark, "not_live"));
        CHECK(po_invoice(PO_B, 41, b) == 201);
        mark = h_mark(h);
        CHECK(po_send(PO_A, b, 41, "old-none") == 409 && po_refused(PO_A, mark, "not_live"));
        k->e.p.stopped = 0;
    } else {
        /* both live, and another host's: the answer is about the host the invoice names, whatever its channel is */
        const uint8_t was = k->have_link, his = o->have_link;
        CHECK(po_invoice(PO_B, 42, b) == 201);
        k->have_link = 0;
        mark = h_mark(h);
        CHECK(po_send(PO_A, b, 42, "old-away") == 409 && po_refused(PO_A, mark, "host_offline"));   /* kills pay-pick-tie-away */
        k->have_link = was;
        k->e.p.stopped = 1;
        mark = h_mark(h);
        CHECK(po_send(PO_A, b, 42, "old-stop") == 409 && po_refused(PO_A, mark, "not_live"));
        /* nor is the other's engine asked: it would say of an invoice paid before that it was */
        mark = h_mark(h);
        CHECK(po_send(PO_A, paid, 40, "old-paid") == 409 && po_refused(PO_A, mark, "not_live"));   /* kills pay-pick-tie-dead */
        o->have_link = 0;
        mark = h_mark(h);
        CHECK(po_send(PO_A, b, 42, "old-both") == 409 && po_refused(PO_A, mark, "not_live"));
        o->have_link = his;
        k->e.p.stopped = 0;
        k->used = 0;                                               /* no channel with that host at all */
        mark = h_mark(h);
        CHECK(po_send(PO_A, b, 42, "old-alone") == 409 && po_refused(PO_A, mark, "not_live"));
        k->used = 1;
    }
    *o = keep;
    p->pcfg.ch[PO_OLD_AT].e = p->pay.cfg.ch[PO_OLD_AT].e = NULL;
    CHECK(po_bal(PO_A) == 460);
}

/* D-fix462b-5: the slot in a saved channel_open. 0: taken out of every one, as an older program left them; 1: one no node
 * has; 2: the other channel's; 3: as it was. The first starts, in the order of the records; 1 and 2 are no journal of
 * ours. From 1 on the journal ends with the second channel_open, so that no later record can be what refuses it. */
static int PO_SLOT_BAD;
static void po_slot_saved(const ct_world_t *w)
{
    h_t *h = &N[PO_H];
    uint8_t *val[2] = {NULL, NULL};
    gz_bytes_t *rec[2] = {NULL, NULL};
    size_t upto = 0;
    int got = 0;
    gz_bytes_t v;
    if (!po_ready(w)) return;
    for (size_t b = 0; b < h->n_batches; b++)
        for (size_t k = 0; k < h->batches[b].n; k++) {
            if (h->batches[b].recs[k].type != 0x00050002u || got == 2) continue;
            rec[got] = (gz_bytes_t *)(uintptr_t)&h->batches[b].recs[k].bytes;
            CHECK(gz_rec_find(*rec[got], 35, &v) == 1 && v.len == 1 && v.data == rec[got]->data + rec[got]->len - 1);
            val[got++] = (uint8_t *)(uintptr_t)v.data;
            upto = b + 1;
        }
    CHECK(got == 2 && val[0] && val[1] && *val[0] != *val[1]);
    if (got != 2 || !val[1]) return;
    if (PO_SLOT_BAD == 0) { rec[0]->len -= 3; rec[1]->len -= 3; }   /* type, length, value: the last field */
    if (PO_SLOT_BAD == 1) *val[1] = GZ_NODE_MAX_CHANNELS;
    if (PO_SLOT_BAD == 2) *val[1] = *val[0];                        /* kills open-slot-twice */
    while (PO_SLOT_BAD && h->n_batches > upto) {
        h_batch_t *b = &h->batches[--h->n_batches];
        for (size_t k = 0; k < b->n; k++) free((void *)(uintptr_t)b->recs[k].bytes.data);
        free(b->recs);
        memset(b, 0, sizeof *b);
    }
    PO_ROUND[PO_H] = *po_round(PO_H);
    ALIVE[PO_H] = 0;
    po_cut_links(PO_H);
    NT[PO_H] = 0;
    view_restart(PO_H);
    h_new_node(h);
    po_conditions(PO_H);
    CHECK(w_start(PO_H) == (PO_SLOT_BAD == 1 || PO_SLOT_BAD == 2 ? GZ_ERR_CORRUPT : GZ_OK));
    if (!PO_SLOT_BAD) CHECK(po_ch(PO_H, PO_A) && po_ch(PO_H, PO_B));
}

/* The channel of a test command, opened while the two of the round wait for their answers: its record comes before
 * theirs, its place after. Every record names its place, so each channel comes back in its own (PO_STANDIN 1). 2: opened
 * after them, and its record without the field, as the program before this one left it: that journal starts as it did. 3: its record, which no later
 * one speaks of (no terms, no reservation), names a place no node has: no journal of ours. */
static void po_slot_standin(const ct_world_t *w)
{
    h_t *h = &N[PO_H];
    gz_bytes_t v;
    int named = 0, n = 0;
    size_t upto = 0;
    if (!po_ready(w)) return;
    if (PO_STANDIN > 1) po_standin();
    for (size_t b = 0; b < h->n_batches; b++)
        for (size_t k = 0; k < h->batches[b].n; k++) {
            gz_bytes_t *r = (gz_bytes_t *)(uintptr_t)&h->batches[b].recs[k].bytes;
            if (h->batches[b].recs[k].type != 0x00050002u) continue;
            n++;
            named += gz_rec_find(*r, 35, &v) == 1;
            if (gz_rec_find(*r, 34, &v) == 1) continue;
            CHECK(n == (PO_STANDIN == 1 ? 1 : 3));
            if (PO_STANDIN == 2) r->len -= 3;
            if (PO_STANDIN == 3) ((uint8_t *)(uintptr_t)r->data)[r->len - 1] = GZ_NODE_MAX_CHANNELS;
            upto = b + 1;
        }
    CHECK(n == 3 && named == 3);                                   /* kills open-slot-round-only */
    if (PO_STANDIN == 3) {
        while (h->n_batches > upto) {
            h_batch_t *b = &h->batches[--h->n_batches];
            for (size_t k = 0; k < b->n; k++) free((void *)(uintptr_t)b->recs[k].bytes.data);
            free(b->recs);
            memset(b, 0, sizeof *b);
        }
        PO_ROUND[PO_H] = *po_round(PO_H);
        ALIVE[PO_H] = 0;
        po_cut_links(PO_H);
        NT[PO_H] = 0;
        view_restart(PO_H);
        h_new_node(h);
        po_conditions(PO_H);
        CHECK(w_start(PO_H) == GZ_ERR_CORRUPT);                    /* kills open-slot-past-end */
        return;
    }
    CHECK(po_give(PO_A, 50, "before") && po_restart(PO_H, h->n_batches));
    CHECK(op_places(PO_H) == 3);                                   /* the third member never answered: its channel was not saved */
    w_tip(PO_H, 1001);
    po_turns();
    CHECK(po_bal(PO_A) == 50 && po_give(PO_A, 5, "after"));
}

/* ---- a real restore: the stopped channel beside the one made since ------------------------------------------------ */

static ct_world_t PO_W2;                 /* the second factory: another lobby of the same host, the same seats */
static int po_second(void)
{
    static terms_t t;
    static gz_tree_params_t prm;
    static gz_tree_proposal_t pr;
    static gz_tree_participant_t parts[4];
    static uint8_t scripts[3][34], ftx[96];
    const gz_tree_crypto_t *cr = (const gz_tree_crypto_t *)N[PO_A].cfg.tree_crypto;
    gz_rmsg_propose_in_t in;
    gz_rmsg_wr_t wr;
    uint8_t id[32], check[32], rnd[32], sig[64];
    gz_sign_round_t *r;
    size_t n, k;
    W_TREE_DESIGN = 2;
    make_terms(&t, 3, 3, 9400);
    W_TREE_DESIGN = 0;
    rd_fund_end(PO_H);                                             /* an empty engine with no exit slots; rd_guard makes it again */
    CHECK(host_open(&t, 0) == 200);
    for (int m = 1; m <= 3; m++) CHECK(member_join(m, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3 && slot(PO_A, &t) && slot(PO_B, &t));
    if (!slot(PO_A, &t) || !slot(PO_B, &t)) return 0;
    CHECK(slot(PO_A, &t)->key_epoch == N[PO_A].n->np.epoch);       /* a seat of the restored wallet's new keys */
    memset(parts, 0, sizeof parts);
    for (uint32_t i = 0; i < 4; i++) CHECK(d2s_pub(TCTX, i, parts[i].factory_key));
    {   /* as in zd_gate_at: a participant is the lobby seat of its contribution key (terms.md 4.2a; chanterms.c) */
        static const int AT[4] = {PO_H, 2, PO_A, PO_B};
        lt_key_t hk;
        whost(&hk);
        memcpy(parts[0].contribution_key, hk.pub, 33);
        for (int i = 1; i < 4; i++) {
            const slot_t *o = slot(AT[i], &t);
            CHECK(o != NULL);
            if (!o) return 0;
            memcpy(parts[i].contribution_key, o->lobby.m.ckey, 33);
        }
    }
    scripts[0][0] = 0x51; scripts[0][1] = 0x20;
    memcpy(scripts[0] + 2, parts[1].factory_key + 1, 32);
    memcpy(scripts[1], slot(PO_A, &t)->lobby.m.payout_script, 34);
    memcpy(scripts[2], slot(PO_B, &t)->lobby.m.payout_script, 34);
    CHECK(gz_tree_params_solo(&slot(PO_A, &t)->lobby.m.terms, 3, &prm) == GZ_TREE_P_OK);
    memset(&pr, 0, sizeof pr);
    pr.purpose = 1;
    pr.participants = parts;
    pr.n_participants = 4;
    for (k = 0; k < sizeof ftx; k++) ftx[k] = (uint8_t)(k + 1);
    pr.funding_tx = ftx; pr.funding_tx_len = sizeof ftx;
    memset(pr.funding_txid, PO_TAG, 32);
    pr.funding_script[0] = 0x51; pr.funding_script[1] = 0x20;
    pr.funding_script_len = 34;
    pr.nonces_due_ms = pr.sigs_due_ms = 60000;
    zd_solo_propose(&pr, &prm, cr, parts, (const uint8_t(*)[34])scripts, &slot(PO_A, &t)->lobby.m.terms);
    r = po_round(PO_A);
    CHECK(r->state == GZ_SIGN_ROUND_FREE);
    memset(r, 0, sizeof *r);
    r->me = 2;
    r->id[0] = 0x2e;
    memcpy(r->def.outer_digest, t.scope, 32);
    r->def.purpose = 1;
    r->def.n_participants = 4;
    memcpy(r->def.participants, parts, sizeof parts);
    memcpy(r->def.funding_txid, pr.funding_txid, 32);
    r->def.funding_amount = pr.funding_amount;
    r->def.end_height = pr.end_height;
    r->def.design2 = 1;
    r->def.n_tiers = 1;
    r->def.n_items = (uint16_t)zd_items(r, (const uint8_t(*)[34])scripts);
    CHECK(r->def.n_items == ZD_T.n_nodes + ZD_PS.n);
    memset(id, 0x11, 32); memset(check, 0x12, 32); memset(rnd, 0x13, 32); memset(sig, 0x14, 64);
    memset(&in, 0, sizeof in);
    in.round_id = id; in.check_id = check; in.host_random = rnd; in.p = &pr;
    in.distribution = pr.distribution; in.distribution_len = pr.distribution_len;
    n = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, t.scope);
    k = n ? gz_rmsg_propose_encode(&in, r->proposal + n, sizeof r->proposal - n) : 0;
    CHECK(k > 0);
    gz_rmsg_wr_init(&wr, r->proposal + n + k, sizeof r->proposal - n - k);
    gz_rmsg_put(&wr, GZ_RMSG_SIG_TYPE, sig, 64);
    CHECK(gz_rmsg_wr_ok(&wr));
    r->proposal_len = (uint32_t)(n + k + wr.n);
    zd_sign(r, (const uint8_t(*)[34])scripts);
    memset(&PO_W2, 0, sizeof PO_W2);
    PO_W2.seat = 2;
    PO_W2.scope = t.scope;
    PO_W2.r = r;
    PO_W2.leaf = ZD_T.leaf_state[1];
    PO_W2.prm = &prm;
    PO_W2.pr = &pr;
    PO_W2.scripts = (const uint8_t(*)[34])scripts;
    return 1;
}

/* Member A's program gone, and its wallet restored from a backup: the first `upto` batches of its journal. The node makes
 * the restore batch itself (a new key epoch). Its seat is then left out and its round dropped, as a real start does, so
 * none is put into its engine. */
static int po_restore(size_t upto)
{
    h_t *h = &N[PO_A];
    gz_status_t st;
    memset(&PO_ROUND[PO_A], 0, sizeof PO_ROUND[PO_A]);
    ALIVE[PO_A] = 0;
    po_cut_links(PO_A);
    for (int i = 0; i < 64; i++) if (C[i].used && C[i].node == PO_A) C[i].wanted = 0;
    while (h->n_batches > upto) {
        h_batch_t *b = &h->batches[--h->n_batches];
        for (size_t k = 0; k < b->n; k++) free((void *)(uintptr_t)b->recs[k].bytes.data);
        free(b->recs);
        memset(b, 0, sizeof *b);
    }
    for (size_t b = 0; b < upto; b++)                              /* as in po_restart */
        if (h->batches[b].n == 1 && h->batches[b].recs[0].type == GZ_SIGN_REC_ROUND_ENDED) {
            free((void *)(uintptr_t)h->batches[b].recs[0].bytes.data);
            h->batches[b].n = 0;
        }
    CT_NOW[1] = 0;
    NT[PO_A] = 0;
    LG_AT[PO_A] = 0;
    LG_NUM[PO_A] = 0;                                              /* the ledger's oracle reads the journal from its first batch */
    LG_NLID[PO_A] = LG_NIDS[PO_A] = 0;
    view_restart(PO_A);
    NOW += 60000;
    h_new_node(h);
    po_conditions(PO_A);
    h->restored = 1;
    st = w_start(PO_A);
    h->restored = 0;
    CHECK(st == GZ_OK && gz_node_error_status(h->n) == GZ_OK);
    return st == GZ_OK;
}

/* A new tip to member A whose block says `time`, Unix seconds. */
static void po_tip_time(uint32_t height, uint64_t time)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = height;
    ev.u.chain.block_time = (uint32_t)time;
    CHECK(w_event(PO_A, &ev) == GZ_OK);
}

/* After the next tip: the walk of the new factory holds the new channel's balance, and the restored factory's all of
 * its output, whatever its old state says. */
static int po_walks(const uint8_t old_scope[32], uint64_t bal)
{
    const gz_xe_t *was = gz_xs_find(N[PO_A].n, old_scope), *now = gz_xs_find(N[PO_A].n, PO_W->scope);
    int ok;
    w_tip(PO_A, 1001);
    ok = was && now && was != now && now->owed_known && now->owed_sat == bal && was->owed_known &&
         was->owed_sat == was->plan.node[was->plan.n_nodes - 1].chan_amount && was->owed_sat > PO_CAP;
    if (!ok)
        printf("  the walks: new %d owes %llu (wanted %llu), restored %d owes %llu\n", now ? now->owed_known : -1,
               now ? (unsigned long long)now->owed_sat : 0, (unsigned long long)bal, was ? was->owed_known : -1,
               was ? (unsigned long long)was->owed_sat : 0);
    return ok;
}

static int po_no(const uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], const char *why, const char *req)   /* A does not pay it */
{
    const size_t mark = h_mark(&N[PO_A]), sent = NSENT;
    return po_send(PO_A, inv, gz_get_u64(inv + 65) / 1000u, req) == 409 && po_refused(PO_A, mark, why) && NSENT == sent;
}

/* The restored member A joins the second factory, whose channel is in its next place. A host's table has four places: the
 * third member's, whose opening never ended, goes with a start, and A's first one is taken out by hand, since nothing
 * after it asks the host for it. */
static int po_joins_second(void)
{
    CHECK(po_restart(PO_H, N[PO_H].n_batches));
    w_tip(PO_H, 1001);
    po_turns();
    if (po_ch(PO_H, PO_A)) po_ch(PO_H, PO_A)->used = po_ch(PO_H, PO_A)->active = 0;
    OP_RSLOT = GZ_SIGN_MAX_ROUNDS - 2;
    RD_GUARD_AT = 1;
    PO_TAG = 0x4e;
    return po_second() && po_ready(&PO_W2);
}

/* payment.md PM-4a and D-fix462b-6 together, in one wallet. Member A is lost and comes back from a backup that holds a
 * paid and a pending payment, and not the one it paid after it. Its first factory's channel is stopped, in the first
 * place; then it joins another factory of that host, whose channel is in the next one and is the one that pays. With
 * PO_UNBOUND the signer does not bind the first channel again, as the real one does not, so it is only watched. */
static int po_old_kept(const chp_chan_t *old, uint64_t had)   /* the restored channel: not live, what it held unchanged */
{
    if (PO_UNBOUND) return !old->active && old->snap.own_state.member_balance == had;
    return old->active && old->e.p.stopped && old->e.p.own_state.member_balance == had;
}
static void po_restored(const ct_world_t *w)
{
    enum { PAST = GZ_PAY_EXPIRY_MAX_S + GZ_PAY_RESTORE_SLACK_S };
    uint8_t done[GZ_PAY_CMD_INVOICE_LEN], pend[GZ_PAY_CMD_INVOICE_LEN], lost[GZ_PAY_CMD_INVOICE_LEN], inv[GZ_PAY_CMD_INVOICE_LEN],
        in[GZ_PAY_CMD_INVOICE_LEN], old_id[32];
    static uint8_t old_scope[32];
    gz_node_t *c;
    chp_chan_t *old, *k;
    uint64_t t, had;
    uint32_t epoch;
    size_t upto, mark;
    if (!po_ready(w)) return;
    memcpy(old_id, PO_ID[PO_A], 32);
    memcpy(old_scope, w->scope, 32);
    CHECK(po_give(PO_A, 500, "r-in") && po_invoice(PO_B, 40, done) == 201 && po_send(PO_A, done, 40, "r-done") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 460 && po_bal(PO_B) == 40);
    CHECK(po_invoice(PO_B, 30, pend) == 201 && po_invoice(PO_B, 20, lost) == 201);
    CHECK(po_send(PO_A, pend, 30, "r-pend") == 202);
    upto = N[PO_A].n_batches;                                      /* the backup */
    po_turns();
    CHECK(po_send(PO_A, lost, 20, "r-lost") == 202);               /* paid after it */
    po_turns();
    CHECK(po_bal(PO_A) == 410 && po_bal(PO_B) == 90);
    epoch = N[PO_A].n->np.epoch;
    PO_UNHELD = PO_UNBOUND ? old_scope : NULL;
    if (!po_restore(upto)) return;
    c = N[PO_A].n;
    old = &c->chp->ch[0];
    CHECK(old->used && old->from_backup && !memcmp(old->channel_id, old_id, 32) && old->have_snap);
    CHECK(c->np.epoch != epoch && old->key_epoch == epoch && c->np.restore_open && np_restored_at(c) == UINT64_MAX);
    had = PO_UNBOUND ? old->snap.own_state.member_balance : old->e.p.own_state.member_balance;
    CHECK(had >= 430 && po_old_kept(old, had));
    /* nothing but that it came with the backup need keep it out: not its epoch, nor its stop */
    if (!PO_UNBOUND) {
        const uint8_t shown = old->live.shown;
        old->key_epoch = c->np.epoch;
        old->live.shown = 1;
        CHECK(old->live.have && !gz_chp_opened_since(c));          /* kills payonce-since-backup */
        old->key_epoch = epoch;
        old->live.shown = shown;
        mark = h_mark(&N[PO_A]);
        CHECK(po_invoice(PO_A, 1, in) == 409 && po_refused(PO_A, mark, "not_live"));
        old->e.p.stopped = 0;
        mark = h_mark(&N[PO_A]);
        CHECK(po_invoice(PO_A, 1, in) == 409 && po_refused(PO_A, mark, "not_live"));
        old->e.p.stopped = 1;
    }
    if (!po_joins_second()) return;
    k = po_ch(PO_A, PO_A);
    CHECK(k == &c->chp->ch[1] && k->key_epoch == c->np.epoch && !k->from_backup && !memcmp(c->chp->ch[0].channel_id, old_id, 32));
    /* (d) it is paid over the new channel alone: its alias is in the invoice, its balance is what grows */
    CHECK(po_invoice(PO_A, 300, in) == 201 && gz_get_u64(in + 151) == k->live.alias && k->live.alias != old->live.alias);
    CHECK(po_hostpay(PO_A, in, "r-new") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 300 && po_old_kept(old, had));   /* kills lv-since-wallet */
    CHECK(po_walks(old_scope, 300));                               /* (e) */
    /* either of the two marks alone keeps a channel from being credited: asked of this one, which nothing else holds */
    CHECK(k->e.env.hold == 0);
    k->from_backup = 1;
    w_tip(PO_A, 1001);
    CHECK(k->e.env.hold & GZ_CHE_HOLD_RELEASE);                    /* kills lv-since-epoch-only */
    k->from_backup = 0;
    k->key_epoch = epoch;
    w_tip(PO_A, 1001);
    CHECK(k->e.env.hold & GZ_CHE_HOLD_RELEASE);                    /* kills lv-since-backup-only */
    k->key_epoch = c->np.epoch;
    w_tip(PO_A, 1001);
    CHECK(k->e.env.hold == 0);
    /* (a) the restore has no date: whatever is asked for may have been paid, a new invoice too */
    CHECK(c->np.restore_open && po_invoice(PO_B, 10, inv) == 201);
    CHECK(po_no(inv, "maybe_paid", "r-a1") && po_no(lost, "maybe_paid", "r-a2"));   /* kills payonce-restored-told */
    /* (b) what the backup knows of is said so, paid or pending, over whichever channel it went */
    CHECK(po_no(done, "already_paid", "r-b1") && po_no(pend, "already_paid", "r-b2"));
    /* (c) a tip on a chain that holds the new factory's funding dates it */
    t = (NOW + 999u) / 1000u;
    po_tip_time(1002, t);
    CHECK(!c->np.restore_open && np_restored_at(c) >= t && np_restored_at(c) <= t + 1u);
    t = np_restored_at(c);
    CHECK(po_no(lost, "maybe_paid", "r-c1") && po_no(pend, "already_paid", "r-c2") && po_bal(PO_A) == 300);
    NOW = (t + PAST - 3600u) * 1000u;                              /* the last second of the week, the hour and the slack */
    CHECK(po_invoice(PO_B, 10, inv) == 201 && gz_get_u64(inv + 77) == t + PAST && po_no(inv, "maybe_paid", "r-c3"));
    NOW += 1000u;
    CHECK(po_invoice(PO_B, 11, inv) == 201 && gz_get_u64(inv + 77) == t + PAST + 1u);
    CHECK(po_send(PO_A, inv, 11, "r-c4") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 289 && po_old_kept(old, had));
    CHECK(po_walks(old_scope, 289));                               /* (e) again, after paying */
    /* (f) what is pending on the old channel waits for its end: once that is buried it may be given up where no run has
     * the channel (D-heldpay-6), and where this one has it, never (D-fix463-2) */
    CHECK(po_waits_at(PO_A) == 1);
    for (int i = 0; i < 4; i++) {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = i == 2 ? GZ_CHAIN_OUTPOINT_UNSPENT : GZ_CHAIN_OUTPOINT_SPENT;
        memcpy(ev.u.chain.outpoint.txid, c->chp->ch[0].chan_txid, 32);
        ev.u.chain.outpoint.vout = c->chp->ch[0].chan_vout;
        memset(ev.u.chain.txid, i == 2 ? 0xe6 : 0xe7, 32);         /* the word that it is unspent names another spender */
        ev.u.chain.confirmations = i == 0 ? CHP_BURY - 1u : i == 2 ? 0 : CHP_BURY;
        CHECK(w_event(PO_A, &ev) == GZ_OK);
        w_tip(PO_A, 1003 + (uint32_t)i);
        /* kills pay-over-member, pay-over-early, pay-over-gone, pay-over-known */
        CHECK(po_waits_at(PO_A) == (PO_UNBOUND && (i == 1 || i == 3) ? 0 : 1));
    }
    no_errors(0);
}

/* ---- killed at every saved record of a payment ------------------------------------------------------------------ */

static size_t po_released(int n, size_t from)   /* what a node sends that moves a payment: 1034 to 1044 */
{
    size_t c = 0;
    for (size_t i = from; i < NSENT; i++) c += SENT[i].node == n && SENT[i].kind >= 1034 && SENT[i].kind <= 1044;
    return c;
}

/* One payment of 10 sat to member A, node `who` killed once `cut` of the batches it writes for it are on disk. With
 * `sent`, what it sent up to there arrives; else it is lost with the program. 0 when the payment ended before that. */
static int po_kill_at(int who, int cut, int sent, int *paid, int *waited)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    char req[40];
    const uint64_t was = po_bal(PO_A), sat = 10;
    size_t base, s0;
    uint64_t now;
    int n = 0, st;
    snprintf(req, sizeof req, "k-%d-%d-%d", who, cut, sent);
    CHECK(was != UINT64_MAX && po_invoice(PO_A, sat, inv) == 201);
    base = N[who].n_batches;
    CHECK(po_hostpay(PO_A, inv, req) == 202);
    while (N[who].n_batches < base + (size_t)cut && po_step() && ++n < 200) {}
    if (N[who].n_batches < base + (size_t)cut) {
        po_turns();
        CHECK(po_bal(PO_A) == was + sat);
        return 0;
    }
    if (sent && N[who].n_batches == base + (size_t)cut)
        for (size_t k = 0; k < NQ; k++) {
            wmsg_t m = Q[k];
            if (!m.rec || (m.to == PO_H) == (who == PO_H)) continue;
            Q[k].rec = NULL;
            w_msg(m.to, &m.link, m.kind, m.scope, m.rec, m.len);
            free(m.rec);
        }
    if (!po_restart(who, base + (size_t)cut)) { CHECK(0); return 0; }
    /* #435: connected again, but this run has heard no tip: nothing of a payment leaves it, released or not */
    s0 = NSENT;
    po_turns();
    if (who != PO_H) CHECK(po_released(who, s0) == 0);             /* a host only says again what it had signed */
    s0 = NSENT;
    w_tip(who, 1001);
    po_turns();
    *waited += rd_last(who, s0, 1036) != 0;                        /* the secret, given only now */
    NOW += 60000;
    po_turns();
    now = po_bal(PO_A);
    CHECK(now == was || now == was + sat);                         /* paid once, or not at all; nothing under way */
    /* asked for again by the same name, and then by another: never twice */
    st = po_hostpay(PO_A, inv, req);
    CHECK(st == 202 || st == 409 || st == 200);
    po_turns();
    CHECK(po_bal(PO_A) == was || po_bal(PO_A) == was + sat);
    CHECK(now == was || po_bal(PO_A) == now);
    snprintf(req, sizeof req, "l-%d-%d-%d", who, cut, sent);
    (void)po_hostpay(PO_A, inv, req);
    po_turns();
    CHECK(po_bal(PO_A) == was + sat);                              /* and the invoice is still good until it is paid */
    CHECK(po_ch(PO_A, PO_A)->pay_open && po_ch(PO_H, PO_A)->pay_open);   /* the gate, asked again on the saved factory */
    *paid += now == was + sat;
    return 1;
}

static int PO_WHO;
static void po_killed(const ct_world_t *w)
{
    int cuts = 0, paid = 0, waited = 0;
    if (!po_ready(w)) return;
    for (int cut = 1; cut < 40; cut++)
        for (int sent = 0; sent < 2; sent++) {
            if (!po_kill_at(PO_WHO, cut, sent, &paid, &waited)) { cut = 40; break; }
            cuts++;
        }
    printf("  node %d killed at %d places: %d payments went on after the start, %d secrets waited for its first tip\n", PO_WHO, cuts,
           paid, waited);
    CHECK(cuts >= 6 && paid > 0 && paid <= cuts && (PO_WHO == PO_H || waited > 0));
    CHECK(po_bal(PO_B) == 0);
    no_errors(0);
}

/* ---- the gate's answer: no at once, no after a start, no in the middle of a payment ------------------------------ */

/* The last item of node n's path (its own payout): the signature it holds is gone, as after a damaged file. */
static int po_payout_item(int n, int m)
{
    const gz_sign_round_t *r = po_round(n);
    int at = -1;
    for (uint16_t i = 0; i < r->def.n_items; i++)
        for (uint8_t k = 1; k < r->def.items[i].n_signers; k++)
            if (r->def.items[i].signers[k] == po_seat(m) && r->have_final[i]) at = i;
    return at;
}
static int po_lose(int n, int m)
{
    int at = po_payout_item(n, m);
    CHECK(at >= 0);
    if (at >= 0) po_round(n)->have_final[at] = 0;
    return at;
}

static void po_no_payout(const ct_world_t *w)
{
    uint8_t old[GZ_PAY_CMD_INVOICE_LEN], inv[GZ_PAY_CMD_INVOICE_LEN];
    const chp_chan_t *k;
    size_t mark;
    int at;
    if (!po_ready(w)) return;
    CHECK(po_invoice(PO_A, 50, old) == 201);
    /* the host's copy of the member's path has a hole: it pays that member nothing, and the other as before */
    at = po_lose(PO_H, PO_A);
    po_mark();
    mark = h_mark(&N[PO_H]);
    CHECK(po_hostpay(PO_A, old, "h-hole") == 409 && po_refused(PO_H, mark, "not_live"));   /* kills payon-host-call */
    PO_SAME();
    po_round(PO_H)->have_final[at] = 1;
    /* the member's own */
    (void)po_lose(PO_A, PO_A);
    po_mark();
    mark = h_mark(&N[PO_A]);
    CHECK(po_invoice(PO_A, 50, inv) == 409 && po_refused(PO_A, mark, "not_live"));         /* kills payon-call */
    PO_SAME();
    CHECK(po_give(PO_B, 70, "neighbour") && po_bal(PO_A) == 0);
    /* a host that pays it all the same, on an invoice from before: a breach (channel.md 7.3 L1), so the channel fails.
     * Nothing was credited and the member signed no commitment that holds the payment; its neighbour goes on */
    CHECK(po_hostpay(PO_A, old, "m-hole") == 202);
    po_turns();
    k = po_ch(PO_A, PO_A);
    CHECK(k->e.p.failed && k->e.p.own_state.member_balance == 0 && k->e.p.own_state.n_htlcs == 0 && k->e.p.other_state.n_htlcs == 0 &&
          k->e.p.other_state.member_balance == 0);
    CHECK(po_give(PO_B, 30, "neighbour-2") && po_bal(PO_B) == 100);
    no_errors(0);
}

/* A payment that passes through the host, to a member whose path has a hole in the host's own copy. The host's person
 * starts nothing here, so only the host's engine asks (chan_engine.c, the gate at a payment offered). The payee's own
 * copy is whole and it would take the credit. The payer keeps its money, and with the copy whole again the next passes. */
static void po_no_forward(const ct_world_t *w)
{
    uint8_t a[GZ_PAY_CMD_INVOICE_LEN], a2[GZ_PAY_CMD_INVOICE_LEN];
    size_t s0;
    int at;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_B, 100, "b") && po_invoice(PO_A, 40, a) == 201 && po_invoice(PO_A, 40, a2) == 201);
    at = po_lose(PO_H, PO_A);
    s0 = NSENT;
    CHECK(po_send(PO_B, a, 40, "through") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 0 && po_bal(PO_B) == 100);               /* kills payon-forward-gate */
    for (size_t i = s0; i < NSENT; i++)                            /* and it was never offered to that member */
        CHECK(!(SENT[i].node == PO_H && SENT[i].kind == 1034));
    CHECK(!po_ch(PO_H, PO_A)->e.p.failed && !po_ch(PO_H, PO_A)->e.p.stopped && !po_ch(PO_A, PO_A)->e.p.failed);
    po_round(PO_H)->have_final[at] = 1;
    CHECK(po_send(PO_B, a2, 40, "through-2") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 40 && po_bal(PO_B) == 60);
    no_errors(0);
}

/* `sat` to member m in payments of at most 2,000, by the host or (from >= 0) by another member through it: below
 * htlc_min no payment has an output of its own, and this world's stand-in signer signs none. 1 when all are paid. */
static int po_parts(int from, int m, uint64_t sat)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    char req[24];
    static int k;
    while (sat) {
        const uint64_t part = sat < 2000 ? sat : 2000, was = po_bal(m);
        snprintf(req, sizeof req, "part-%d", ++k);
        if (po_invoice(m, part, inv) != 201 || (from < 0 ? po_hostpay(m, inv, req) : po_send(from, inv, part, req)) != 202) return 0;
        po_turns();
        if (po_bal(m) != was + part) return 0;
        sat -= part;
    }
    return 1;
}

/* The cap's own number (exit.md 4.6), in a factory whose channels are 3,000,000 sat: 1 % is 30,000, and the cap is
 * 10,000. At the payee, at the host that pays, and at the host that forwards: 10,000 passes, 10,001 does not. */
static void po_cap_number(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], more[GZ_PAY_CMD_INVOICE_LEN], one[GZ_PAY_CMD_INVOICE_LEN], one2[GZ_PAY_CMD_INVOICE_LEN];
    size_t mark;
    if (!po_ready(w)) return;
    CHECK(po_ch(PO_A, PO_A)->funding_amount > 3000000 && PO_CAP == 10000);
    CHECK(po_invoice(PO_A, 10000, inv) == 201);                                            /* kills payon-cap-number-low */
    CHECK(po_invoice(PO_A, 1, one) == 201 && po_invoice(PO_A, 1, one2) == 201);
    po_mark();
    mark = h_mark(&N[PO_A]);
    CHECK(po_invoice(PO_A, 10001, more) == 409 && po_refused(PO_A, mark, "above_receivable"));   /* kills payon-cap-number-high */
    memcpy(more, inv, sizeof more);
    gz_put_u64(more + 65, 10001000);                               /* what no honest payee would ask for */
    mark = h_mark(&N[PO_H]);
    CHECK(po_hostpay(PO_A, more, "10001") == 409 && po_refused(PO_H, mark, "above_receivable"));
    PO_SAME();
    CHECK(po_parts(-1, PO_A, 10000) && po_bal(PO_A) == 10000);     /* the cap itself is paid */
    /* and one satoshi more: by the host refused; through the host, from its neighbour, failed back */
    po_mark();
    mark = h_mark(&N[PO_H]);
    CHECK(po_hostpay(PO_A, one, "one-more") == 409 && po_refused(PO_H, mark, "above_receivable"));
    PO_SAME();
    CHECK(po_give(PO_B, 1, "b") && po_send(PO_B, one2, 1, "over") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 10000 && po_bal(PO_B) == 1);
    /* forwarded up to the cap as well */
    CHECK(po_parts(PO_A, PO_B, 9999) && po_bal(PO_A) == 1 && po_bal(PO_B) == 10000);
    no_errors(0);
}

/* The member's own last question: its exit engine has the plan and the payouts of this funding, or nothing pays it at E.
 * Without them nothing is invoiced and nothing credited, whatever its host says: a host cannot know, and its own answer
 * is yes. With them again the payments go on. */
static void po_no_walk(const ct_world_t *w)
{
    uint8_t old[GZ_PAY_CMD_INVOICE_LEN], inv[GZ_PAY_CMD_INVOICE_LEN];
    const chp_chan_t *k;
    gz_xe_t *x;
    size_t mark;
    if (!po_ready(w)) return;
    CHECK(po_invoice(PO_A, 50, old) == 201);
    CHECK((x = gz_xs_find(N[PO_A].n, w->scope)) != NULL);
    if (!x) return;
    for (int i = 0; i < 2; i++) {                                  /* no plan, then no payouts in use */
        if (i) x->have_held = 0; else x->have_plan = 0;
        po_mark();
        mark = h_mark(&N[PO_A]);
        CHECK(po_invoice(PO_A, 50, inv) == 409 && po_refused(PO_A, mark, "not_live"));     /* kills zb-solo-walk-unasked */
        PO_SAME();
        x->have_held = x->have_plan = 1;
        CHECK(po_give(PO_A, 20, i ? "with-2" : "with-1") && po_bal(PO_A) == 20u * (uint64_t)(i + 1));
    }
    CHECK(po_restart(PO_A, N[PO_A].n_batches));                    /* both read back from its journal */
    w_tip(PO_A, 1001);
    po_turns();
    CHECK(po_ch(PO_A, PO_A)->pay_open && po_give(PO_A, 5, "after-start") && po_bal(PO_A) == 45);
    /* paid all the same, on the invoice from before: nothing is credited, and what it held is frozen for the claim */
    x = gz_xs_find(N[PO_A].n, w->scope);
    CHECK(x != NULL);
    if (!x) return;
    x->have_plan = 0;
    CHECK(po_hostpay(PO_A, old, "no-walk") == 202);
    po_turns();
    x->have_plan = 1;
    k = po_ch(PO_A, PO_A);
    CHECK(k->e.p.own_state.member_balance == 45 && k->e.p.other_state.member_balance == 45);
    CHECK(po_give(PO_B, 30, "neighbour") && po_bal(PO_B) == 30);
}

/* Yes before a start and no after it. Member A holds a balance: it is frozen, keeps every satoshi and takes nothing
 * more. Member B holds none: nothing is opened, and nothing moves. */
static void po_no_after(const ct_world_t *w)
{
    uint8_t a[GZ_PAY_CMD_INVOICE_LEN], b[GZ_PAY_CMD_INVOICE_LEN], x[GZ_PAY_CMD_INVOICE_LEN];
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 300, "before"));
    CHECK(po_invoice(PO_A, 40, a) == 201 && po_invoice(PO_B, 40, b) == 201);
    (void)po_lose(PO_A, PO_A);
    (void)po_lose(PO_B, PO_B);
    CHECK(po_restart(PO_A, N[PO_A].n_batches) && po_restart(PO_B, N[PO_B].n_batches));
    w_tip(PO_A, 1001);
    w_tip(PO_B, 1001);
    po_turns();
    CHECK(gz_che_frozen(&po_ch(PO_A, PO_A)->e) && !gz_che_frozen(&po_ch(PO_B, PO_B)->e));
    CHECK(!po_ch(PO_A, PO_A)->pay_open && !po_ch(PO_B, PO_B)->pay_open);
    CHECK(po_bal(PO_A) == 300 && po_bal(PO_B) == 0);
    CHECK(po_invoice(PO_A, 5, x) == 409 && po_invoice(PO_B, 5, x) == 409);
    (void)po_hostpay(PO_A, a, "a-after");
    po_turns();
    CHECK(po_ch(PO_A, PO_A)->e.p.own_state.member_balance == 300 && po_ch(PO_A, PO_A)->e.p.other_state.member_balance == 300);
    CHECK(po_bal(PO_B) == 0 && !po_ch(PO_B, PO_B)->e.p.failed);
    /* B's file is whole again: at the next tip it is asked again, and opens. A stays frozen (CN-18) */
    memset(po_round(PO_B)->have_final, 0, sizeof po_round(PO_B)->have_final);
    po_final(PO_B);
    po_round(PO_B)->state = GZ_SIGN_ROUND_LIVE;
    w_tip(PO_B, 1002);
    po_turns();
    CHECK(po_ch(PO_B, PO_B)->pay_open && po_hostpay(PO_B, b, "b-whole") == 202);           /* kills payon-at-tip */
    po_turns();
    CHECK(po_bal(PO_B) == 40 && po_give(PO_B, 30, "b-more"));
    memset(po_round(PO_A)->have_final, 0, sizeof po_round(PO_A)->have_final);
    po_final(PO_A);
    po_round(PO_A)->state = GZ_SIGN_ROUND_LIVE;
    w_tip(PO_A, 1002);
    CHECK(!po_ch(PO_A, PO_A)->pay_open && !po_ch(PO_A, PO_A)->e.cfg.gate_passed);          /* kills payon-frozen-again */
}

/* The answer turns to no after PO_AT messages of a payment to a member that holds a balance. What the member had is
 * whole, and the payment is not credited, credited once, or kept for the claim: never failed back once it was
 * irrevocable, never lost; and a start changes none of that. */
static int PO_AT, PO_ENDED, PO_KEPT, PO_CREDITED;
static uint64_t po_holds(int m, int *kept)   /* the member's own latest commitment: its balance, and a kept payment */
{
    const gz_che_persist_t *e = &po_ch(m, m)->e.p;
    *kept = 0;
    for (uint32_t i = 0; i < e->n_upd; i++) *kept += e->upd[i].kind == GZ_CHE_FULFILL && e->upd[i].from == GZ_CH_SIDE_MEMBER;
    return e->own_state.member_balance;
}
static void po_in_flight(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    uint64_t has;
    int n = 0, kept, was_kept;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 200, "first") && po_invoice(PO_A, 30, inv) == 201);
    CHECK(po_hostpay(PO_A, inv, "second") == 202);
    while (n < PO_AT && po_step()) n++;
    if (n < PO_AT) { PO_ENDED = 1; CHECK(po_bal(PO_A) == 230); return; }
    (void)po_lose(PO_A, PO_A);
    po_turns();
    has = po_holds(PO_A, &kept);
    CHECK(has == 200 || has == 230);
    CHECK(!po_ch(PO_A, PO_A)->e.p.failed && !po_ch(PO_H, PO_A)->e.p.failed);
    CHECK(kept <= 1 && (has == 230 || kept || gz_che_frozen(&po_ch(PO_A, PO_A)->e) || po_bal(PO_A) == 200));
    was_kept = kept;
    PO_KEPT += kept && has == 200;
    PO_CREDITED += has == 230;
    CHECK(po_invoice(PO_A, 5, inv) == 409);
    CHECK(po_restart(PO_A, N[PO_A].n_batches));
    w_tip(PO_A, 1001);
    po_turns();
    CHECK(gz_che_frozen(&po_ch(PO_A, PO_A)->e));
    CHECK(po_holds(PO_A, &kept) >= has && kept >= was_kept);
    CHECK(!po_ch(PO_A, PO_A)->e.p.failed);
}

/* The same, but the member's node stops with the payment under way and its file is damaged when it starts: the gate says
 * no before this run has answered anything. A payment that becomes irrevocable at it then is owed: its secret is saved,
 * for the claim, and it is not failed back. */
static int PO_LATE;   /* secrets first saved after such a start */
static int po_released_upd(const gz_che_persist_t *e, int *failed)
{
    int given = 0;
    *failed = 0;
    for (uint32_t i = 0; i < e->n_upd; i++) {
        given += e->upd[i].from == GZ_CH_SIDE_MEMBER && e->upd[i].kind == GZ_CHE_FULFILL;
        *failed += e->upd[i].from == GZ_CH_SIDE_MEMBER && e->upd[i].kind == GZ_CHE_FAIL;
    }
    return given;
}
static void po_start_in_flight(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    int n = 0, was, now, failed;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 200, "first") && po_invoice(PO_A, 30, inv) == 201);
    CHECK(po_hostpay(PO_A, inv, "second") == 202);
    while (n < PO_AT && po_step()) n++;
    if (n < PO_AT) { PO_ENDED = 1; return; }
    was = po_released_upd(&po_ch(PO_A, PO_A)->e.p, &failed);
    (void)po_lose(PO_A, PO_A);
    CHECK(po_restart(PO_A, N[PO_A].n_batches));
    w_tip(PO_A, 1001);
    po_turns();
    now = po_released_upd(&po_ch(PO_A, PO_A)->e.p, &failed);
    CHECK(gz_che_frozen(&po_ch(PO_A, PO_A)->e) && !po_ch(PO_A, PO_A)->e.p.failed && !po_ch(PO_H, PO_A)->e.p.failed);
    CHECK(failed == 0 && (now >= was || po_ch(PO_A, PO_A)->e.p.own_state.member_balance == 230));
    CHECK(po_ch(PO_A, PO_A)->e.p.own_state.member_balance >= 200);
    PO_LATE += now > was;
}

/* ---- the stop date ---------------------------------------------------------------------------------------------- */

static void po_stop(const ct_world_t *w)
{
    uint8_t old[GZ_PAY_CMD_INVOICE_LEN], inv[GZ_PAY_CMD_INVOICE_LEN];
    uint32_t m, h;
    if (!po_ready(w)) return;
    m = po_ch(PO_A, PO_A)->e.cfg.host_stop_credit;
    h = po_ch(PO_H, PO_A)->e.cfg.host_stop_credit;
    CHECK(m == gz_ct_stop(&po_ch(PO_A, PO_A)->ct, 1) && h == po_ch(PO_H, PO_A)->ct.stop_credit);
    CHECK(m > 1000 && m <= h && h < ZD_SOLO_E);                    /* the factory's own dates, before its end */
    CHECK(po_give(PO_A, 400, "early") && po_invoice(PO_A, 20, old) == 201 && po_invoice(PO_B, 20, inv) == 201);
    /* the member's own date has come and the host does not know it: failed back, nothing credited */
    w_tip(PO_A, m);
    po_turns();
    CHECK(po_hostpay(PO_A, old, "late-m") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 400);                                                            /* kills payon-stop-date */
    /* the host's: nothing leaves it, and nothing passes through it */
    w_tip(PO_H, h);
    w_tip(PO_B, m);
    po_turns();
    CHECK(po_hostpay(PO_B, inv, "late-h") == 409);
    CHECK(po_send(PO_A, inv, 20, "late-a") == 409);
    po_turns();
    CHECK(po_bal(PO_A) == 400 && po_bal(PO_B) == 0);
}

/* ---- the host's fee --------------------------------------------------------------------------------------------- */

/* The fee is the one all signers froze. A host that says another after the freeze: before Live its channel opens no
 * payment, for it has no fee it may charge; after Live the frozen one stays. */
static void po_fee_changed(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], d[32];
    size_t mark;
    if (!po_open(w)) return;
    po_fee(PO_H, 7000, 9000, d);
    CHECK(memcmp(d, po_round(PO_H)->def.terms_digest, 32) != 0);
    for (int i = 0; i < 3; i++) po_live(PO_NODE[i]);
    po_turns();
    CHECK(!po_ch(PO_H, PO_A)->pay_open && !po_ch(PO_H, PO_B)->pay_open);                   /* kills payon-ct-fee-latest, payon-fee-known */
    CHECK(po_ch(PO_A, PO_A)->pay_open && po_invoice(PO_A, 25, inv) == 201);
    po_mark();
    mark = h_mark(&N[PO_H]);
    CHECK(po_hostpay(PO_A, inv, "changed") == 409 && po_refused(PO_H, mark, "not_live"));
    PO_SAME();
    /* the frozen bytes again: at the next tip it is asked again, and opens at the frozen fee */
    po_fee(PO_H, 0, 0, d);
    CHECK(!memcmp(d, po_round(PO_H)->def.terms_digest, 32));
    w_tip(PO_H, 1002);
    po_turns();
    CHECK(po_ch(PO_H, PO_A)->pay_open && po_ch(PO_H, PO_A)->fee_base_msat == 0 && po_ch(PO_H, PO_A)->fee_ppm == 0);
    CHECK(po_hostpay(PO_A, inv, "frozen") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 25 && po_give(PO_A, 175, "more"));
    /* and changed once payments run: the member pays what was frozen, 0, and the host takes it */
    po_fee(PO_H, 7000, 9000, d);
    w_tip(PO_H, 1003);
    CHECK(po_invoice(PO_B, 100, inv) == 201 && po_send(PO_A, inv, 100, "still-0") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 100 && po_bal(PO_B) == 100);
    no_errors(0);
}

/* A fee that was frozen is charged, by the number: 2 sat and 1 % on 100 sat is 3 sat, the payer's. */
static void po_fee_frozen(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], d[3][32];
    if (!po_open(w)) return;
    for (int i = 0; i < 3; i++) {
        po_fee(PO_NODE[i], 2000, 10000, d[i]);
        memcpy(po_round(PO_NODE[i])->def.terms_digest, d[i], 32);
    }
    CHECK(!memcmp(d[0], d[1], 32) && !memcmp(d[0], d[2], 32));
    for (int i = 0; i < 3; i++) po_live(PO_NODE[i]);
    po_turns();
    CHECK(po_give(PO_A, 200, "in") && po_invoice(PO_B, 100, inv) == 201);
    CHECK(gz_get_u32(inv + 159) == 2000 && gz_get_u32(inv + 163) == 10000);                /* kills payon-ct-fee-swapped, payon-fee, payon-fee-ppm */
    po_mark();
    CHECK(po_send(PO_A, inv, 100, "no-fee") == 409);
    PO_SAME();
    CHECK(po_send(PO_A, inv, 103, "fee") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 97 && po_bal(PO_B) == 100);
    no_errors(0);
}

/* ---- two channels of one transaction, one closed ---------------------------------------------------------------- */

static void po_closed(const ct_world_t *w)
{
    uint8_t a[GZ_PAY_CMD_INVOICE_LEN], b[GZ_PAY_CMD_INVOICE_LEN], x[GZ_PAY_CMD_INVOICE_LEN];
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 150, "a") && po_give(PO_B, 150, "b"));
    CHECK(po_invoice(PO_A, 10, a) == 201 && po_invoice(PO_B, 10, b) == 201);
    CHECK(!memcmp(po_ch(PO_H, PO_A)->chan_txid, po_ch(PO_H, PO_B)->chan_txid, 32) &&
          po_ch(PO_H, PO_A)->chan_vout != po_ch(PO_H, PO_B)->chan_vout);
    po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_SPENT);
    po_word(PO_A, PO_A, GZ_CHAIN_OUTPOINT_SPENT);
    po_turns();
    CHECK(po_ch(PO_A, PO_A)->on_chain && !po_ch(PO_B, PO_B)->on_chain && !po_ch(PO_H, PO_B)->on_chain);
    CHECK(po_invoice(PO_A, 10, x) == 409 && po_send(PO_A, b, 10, "from-a") == 409);
    /* the host stopped that channel and no other: it offers nothing there, and whoever pays that member through it
     * keeps the money */
    CHECK(po_ch(PO_H, PO_A)->e.p.stopped && !po_ch(PO_H, PO_B)->e.p.stopped);              /* kills payon-spent-any-channel */
    CHECK(po_hostpay(PO_A, a, "closed") == 409);
    po_turns();
    CHECK(po_ch(PO_A, PO_A)->e.p.own_state.member_balance == 150);
    CHECK(po_ch(PO_A, PO_A)->e.p.own_state.n_htlcs == 0);
    CHECK(po_send(PO_B, a, 10, "to-a") != 202 || (po_turns(), po_bal(PO_B) == 150));
    CHECK(po_hostpay(PO_B, b, "open") == 202);
    po_turns();
    CHECK(po_bal(PO_B) == 160 && po_give(PO_B, 5, "open-2"));
}

/* The dishonest member (HH-47; D-payon-7): its commitment is on chain with its balance, its node says nothing of it, and
 * it pays that same balance through the host to its neighbour. The host's own view is what stops it. `PO_HOST_SEES` is
 * how many messages of the payment pass before the host's view speaks: a payment the host had forwarded by then is the
 * host's loss, at most what the member held (the cap); one it had not is given to nobody. */
static int PO_HOST_SEES, PO_CHEAT_ENDED, PO_CHEAT_LOST, PO_CHEAT_HELD;
static void po_cheats(const ct_world_t *w)
{
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN], x[GZ_PAY_CMD_INVOICE_LEN];
    uint64_t got;
    int n = 0, forwarded = 0;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, PO_CAP, "a") && po_invoice(PO_B, PO_CAP, b) == 201 && po_invoice(PO_B, 1, x) == 201);
    if (PO_HOST_SEES < 0) {   /* the view spoke first, as it does unless the member is quicker than its own block */
        po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_SPENT);
        (void)po_send(PO_A, b, PO_CAP, "twice");
    } else {
        CHECK(po_send(PO_A, b, PO_CAP, "twice") == 202);
        while (n < PO_HOST_SEES && po_step()) {
            n++;
            for (size_t i = 0; i < NQ; i++) forwarded |= Q[i].rec && Q[i].to == PO_B && Q[i].kind == 1034;   /* the add */
        }
        if (n < PO_HOST_SEES) { PO_CHEAT_ENDED = 1; CHECK(po_bal(PO_A) == 0 && po_bal(PO_B) == PO_CAP); return; }
        po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_SPENT);
    }
    CHECK(po_ch(PO_H, PO_A)->e.p.stopped);                         /* kills payon-spent-not-stopped */
    po_turns();
    got = po_ch(PO_B, PO_B)->e.p.own_state.member_balance;
    CHECK(got == 0 || (got == PO_CAP && forwarded));               /* never a payment taken after the word */
    PO_CHEAT_LOST += got != 0;
    PO_CHEAT_HELD += got == 0;
    /* again, by another name; and after a start of the host, whose journal says it is stopped */
    (void)po_send(PO_A, x, 1, "twice-2");
    po_turns();
    CHECK(po_ch(PO_B, PO_B)->e.p.own_state.member_balance == got);
    if (PO_HOST_SEES >= 0) return;
    CHECK(!po_ch(PO_B, PO_B)->e.p.failed && po_give(PO_B, 5, "b-goes-on"));   /* its neighbour's channel is whole */
    CHECK(po_restart(PO_H, N[PO_H].n_batches));
    CHECK(po_ch(PO_H, PO_A)->e.p.stopped && !po_ch(PO_H, PO_B)->e.p.stopped);              /* kills payon-spent-unsaved */
    w_tip(PO_H, 1001);
    po_turns();
    (void)po_send(PO_A, x, 1, "twice-3");
    po_turns();
    CHECK(po_ch(PO_B, PO_B)->e.p.own_state.member_balance == 5 && po_give(PO_B, 5, "b-goes-on-2"));
    /* the spend goes again, by a reorganisation or a replacement: the stop is for good, in this run and the next */
    for (int i = 0; i < 2; i++) {
        po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_UNSPENT);            /* kills payon-spent-undone */
        po_word(PO_H, PO_A, GZ_CHAIN_WATCH_SYNCED);
        w_tip(PO_H, 1002 + (uint32_t)i);
        po_turns();
        CHECK(po_ch(PO_H, PO_A)->e.p.stopped && !po_ch(PO_H, PO_B)->e.p.stopped);
        (void)po_send(PO_A, x, 1, i ? "twice-5" : "twice-4");
        po_turns();
        CHECK(po_ch(PO_B, PO_B)->e.p.own_state.member_balance == 10);
        if (!i) CHECK(po_restart(PO_H, N[PO_H].n_batches));
    }
}

/* D-fix462b-2: a payment the host offered is still pending when its member's commitment is on chain. It holds one of the
 * host's 16 records until the spend is buried, in each run, and no longer: what the host's person is told of a full list
 * counts it, or gives the time and the block at which it makes room. */
static int po_waits(void) { return po_waits_at(PO_H); }   /* the host's */
static int PO_OVER_LEFT;       /* 1: the host's later runs do not bind that channel (D-heldpay-6); 2: they refuse its terms */
static int po_held(void)
{
    const gz_pay_t *y = &N[PO_H].n->chp->pay;
    for (uint32_t i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (y->p.outp[i].used && y->p.outp[i].state == GZ_PAY_OUT_PENDING && y->p.outp[i].committed) return 1;
    return 0;
}
/* Byte `at` of what node n's journal holds of the terms of member m's channel (gz_ct_encode), `by` more than it was. */
static int po_saved_term(int n, int m, size_t at, int by)
{
    const chp_chan_t *k = po_ch(n, m);
    int found = 0;
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t i = 0; i < N[n].batches[b].n; i++) {
            const gz_record_t *r = &N[n].batches[b].recs[i];
            gz_bytes_t v;
            if (r->type != 0x00050022u || gz_rec_find(r->bytes, 2, &v) != 1 || memcmp(v.data, k->channel_id, 32) != 0) continue;
            if (gz_rec_find(r->bytes, 4, &v) != 1 || v.len <= at) continue;
            ((uint8_t *)(uintptr_t)v.data)[at] = (uint8_t)(v.data[at] + by);
            found++;
        }
    return found == 1;
}
static void po_pending_over(const ct_world_t *w)
{
    uint8_t a[GZ_PAY_CMD_INVOICE_LEN];
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 500, "a") && po_invoice(PO_A, 7, a) == 201 && po_waits() == 0);
    CHECK(po_hostpay(PO_A, a, "held") == 202);
    while (!po_held() && po_step()) {}                             /* in a commitment the member has signed for */
    CHECK(po_held());
    ALIVE[PO_A] = 0;                                               /* it never answers */
    po_cut_links(PO_A);
    po_turns();
    CHECK(po_waits() == 1);
    if (PO_OVER_LEFT) {
        const int refused = PO_OVER_LEFT == 2;                     /* its terms are, before the signer is asked */
        PO_LEFT_C = po_ch(PO_H, PO_A)->c;
        PO_LEFT_OUT = !refused;
        CHECK(po_saved_term(PO_H, PO_A, refused ? 2 : 29, refused ? 1 : -1));        /* D, which the round has too; or M_host, the channel's own */
        CHECK(po_restart(PO_H, N[PO_H].n_batches) && !po_ch(PO_H, PO_A)->active && po_waits() == 1);
        CHECK(said(PO_H, 0, "chan-terms-refused") == refused && (po_ch(PO_H, PO_A)->ct.n == 0) == refused);
        if (!refused) CHECK(N[PO_H].n->chp->pcfg.ch[po_ch(PO_H, PO_A) - N[PO_H].n->chp->ch].M_host == 7);   /* kills pay-held-dates-host */
    }
    for (int run = 0; run < 2; run++) {
        PO_CONF = CHP_BURY - 1u;
        po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_SPENT);
        w_tip(PO_H, 1001 + 10 * (uint32_t)run);
        CHECK(po_waits() == 1);                                    /* kills payon-over-early */
        PO_CONF = CHP_BURY;
        po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_SPENT);              /* of a channel stopped already; kills payon-over-untold */
        w_tip(PO_H, 1002 + 10 * (uint32_t)run);
        CHECK(po_waits() == 0);                                    /* kills pay-over-bound, pay-over-refused */
        po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_UNSPENT);
        w_tip(PO_H, 1003 + 10 * (uint32_t)run);
        CHECK(po_waits() == 1);                                    /* kills payon-over-kept */
        PO_CONF = 1;
        if (run) break;
        CHECK(po_restart(PO_H, N[PO_H].n_batches) && po_waits() == 1);
    }
    po_turns();
    CHECK((PO_OVER_LEFT || po_ch(PO_H, PO_A)->e.p.stopped) && po_give(PO_B, 5, "b-goes-on"));
    PO_LEFT_OUT = 0;
}

/* The same while the host was down: it comes back, and before its view has answered nothing is taken. `PO_SPENT` says
 * what that answer is. */
static int PO_SPENT;
static void po_cheats_host_down(const ct_world_t *w)
{
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN], a[GZ_PAY_CMD_INVOICE_LEN];
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 500, "a") && po_invoice(PO_B, 500, b) == 201 && po_invoice(PO_A, 7, a) == 201);
    PO_NO_WORD = 1;
    CHECK(po_restart(PO_H, N[PO_H].n_batches));
    PO_NO_WORD = 0;
    w_tip(PO_H, 1001);
    po_turns();
    CHECK(po_send(PO_A, b, 500, "early") != 202 && po_hostpay(PO_A, a, "early-h") == 409);   /* kills payon-reest-no-watch */
    po_turns();
    CHECK(po_ch(PO_B, PO_B)->e.p.own_state.member_balance == 0);
    if (!PO_SPENT) po_word(PO_H, PO_A, GZ_CHAIN_WATCH_PENDING);    /* put off is no answer: kills payon-watch-put-off */
    po_turns();
    CHECK(po_ch(PO_H, PO_A)->reest_wait);
    if (PO_SPENT) po_word(PO_H, PO_A, GZ_CHAIN_OUTPOINT_SPENT);
    po_synced(PO_H);
    po_turns();
    NOW += 60000;
    po_turns();
    (void)po_send(PO_A, b, 500, "after");
    po_turns();
    CHECK(po_ch(PO_B, PO_B)->e.p.own_state.member_balance == (PO_SPENT ? 0u : 500u));
    CHECK(PO_SPENT ? po_ch(PO_H, PO_A)->e.p.stopped : po_give(PO_A, 9, "goes-on"));
}

/* The host asks for the watch of each channel's own output: at Live, and again at every start. */
static int po_asked(size_t from, size_t to)
{
    int c = 0;
    for (int i = 1; i < 3; i++) {
        const chp_chan_t *k = po_ch(PO_H, PO_NODE[i]);
        int one = 0;
        for (size_t j = from; j < to; j++) {
            const gz_action_t *q = &N[PO_H].log[j].a;
            one |= q->kind == GZ_ACTION_WATCH_OUTPOINT && !memcmp(q->u.watch_outpoint.outpoint.txid, k->chan_txid, 32) &&
                   q->u.watch_outpoint.outpoint.vout == k->chan_vout;
        }
        c += one;
    }
    return c;
}
static int po_chan_watches(int n)   /* the node's registry: the entries its channel part holds */
{
    int c = 0;
    for (size_t i = 0; i < sizeof N[n].n->watches / sizeof N[n].n->watches[0]; i++)
        c += N[n].n->watches[i].used && (N[n].n->watches[i].mask >> ENG_CHAN & 1u);
    return c;
}
static void po_host_watch(const ct_world_t *w)
{
    size_t mark;
    if (!po_open(w)) return;
    mark = h_mark(&N[PO_H]);
    for (int i = 0; i < 3; i++) po_live(PO_NODE[i]);
    CHECK(po_asked(mark, N[PO_H].n_log) == 2);                     /* kills payon-watch-at-live */
    po_turns();
    CHECK(po_give(PO_A, 10, "a"));
    mark = h_mark(&N[PO_H]);                                       /* the log goes on over a start */
    CHECK(po_restart(PO_H, N[PO_H].n_batches));
    CHECK(po_asked(mark, PO_STARTED) == 2);                        /* by the start alone: Live asks again after it. Kills payon-watch-at-start */
    /* an attempt that is over gives its channels' watches back, or later ones would find no room */
    CHECK(po_chan_watches(PO_H) == 2);
    po_round(PO_H)->state = GZ_SIGN_ROUND_FAILED;
    w_tip(PO_H, 1002);
    CHECK(!po_ch(PO_H, PO_A) && !po_ch(PO_H, PO_B) && po_chan_watches(PO_H) == 0);         /* kills payon-unwatch */
}

/* The host's view puts the watch off, or fails it, in the middle of a run: what that member offers, or is offered, is
 * failed back until the view answers again; its neighbour is paid all the while. */
static void po_watch_lost(const ct_world_t *w)
{
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN], b2[GZ_PAY_CMD_INVOICE_LEN], a[GZ_PAY_CMD_INVOICE_LEN];
    size_t mark;
    if (!po_ready(w)) return;
    mark = h_mark(&N[PO_H]);
    CHECK(po_give(PO_A, 500, "a") && po_give(PO_B, 100, "b") && po_invoice(PO_B, 200, b) == 201 &&
          po_invoice(PO_B, 200, b2) == 201 && po_invoice(PO_A, 50, a) == 201);
    CHECK(said(PO_H, mark, "chan-watch-") == 0);
    po_word(PO_H, PO_A, PO_SPENT ? GZ_CHAIN_WATCH_FAILED : GZ_CHAIN_WATCH_PENDING);   /* kills payon-watch-failed */
    po_word(PO_H, PO_A, PO_SPENT ? GZ_CHAIN_WATCH_FAILED : GZ_CHAIN_WATCH_PENDING);
    /* the log says that payments are held and until when, once. Kills payon-watch-unsaid, payon-watch-said-again */
    CHECK(said(PO_H, mark, "chan-watch-lost") == 1 && said(PO_H, mark, PO_SPENT ? "why=failed until=restart" : "why=put_off until=answered") == 1);
    CHECK(po_send(PO_A, b, 200, "lost") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 500 && po_bal(PO_B) == 100);             /* kills payon-watch-lost */
    CHECK(!po_ch(PO_H, PO_A)->e.p.stopped && !po_ch(PO_H, PO_A)->e.p.failed);
    CHECK(po_send(PO_B, a, 50, "to-it") == 202);                   /* nor is anything offered to it */
    po_turns();
    CHECK(po_bal(PO_A) == 500 && po_bal(PO_B) == 100 && po_give(PO_B, 5, "neighbour"));
    po_word(PO_H, PO_A, GZ_CHAIN_WATCH_SYNCED);
    CHECK(said(PO_H, mark, "chan-watch-answered") == 1 && said(PO_H, mark, "chan-watch-") == 2);
    CHECK(po_send(PO_A, b2, 200, "back") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 300 && po_bal(PO_B) == 305);
    no_errors(0);
}

/* The same with a payment from A to B under way, after PO_AT of its messages: the host's watch of the payer's output
 * (PO_WHO_LOST PO_A, put off) or of the payee's (PO_B, failed). Paid whole or failed back, never half and never twice:
 * both ends of both channels agree, none is stopped, and the next payment passes once the view has answered. */
static int PO_WHO_LOST, PO_LOST_PAID, PO_LOST_BACK;
static void po_watch_lost_at(const ct_world_t *w)
{
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN], b2[GZ_PAY_CMD_INVOICE_LEN];
    int n = 0, paid;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 500, "a") && po_give(PO_B, 100, "b") && po_invoice(PO_B, 200, b) == 201 && po_invoice(PO_B, 50, b2) == 201);
    CHECK(po_send(PO_A, b, 200, "under-way") == 202);
    while (n < PO_AT && po_step()) n++;
    if (n < PO_AT) { PO_ENDED = 1; CHECK(po_bal(PO_A) == 300 && po_bal(PO_B) == 300); return; }
    po_word(PO_H, PO_WHO_LOST, PO_WHO_LOST == PO_A ? GZ_CHAIN_WATCH_PENDING : GZ_CHAIN_WATCH_FAILED);
    po_turns();
    paid = po_bal(PO_B) == 300;
    CHECK(paid ? po_bal(PO_A) == 300 : po_bal(PO_A) == 500 && po_bal(PO_B) == 100);
    PO_LOST_PAID += paid;
    PO_LOST_BACK += !paid;
    for (int i = 1; i < 3; i++) {
        const gz_che_persist_t *h = &po_ch(PO_H, PO_NODE[i])->e.p, *m = &po_ch(PO_NODE[i], PO_NODE[i])->e.p;
        CHECK(!h->failed && !h->stopped && !m->failed && !m->stopped && h->n_upd == 0 && m->n_upd == 0);
    }
    po_word(PO_H, PO_WHO_LOST, GZ_CHAIN_WATCH_SYNCED);
    CHECK(po_send(PO_A, b2, 50, "next") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == (paid ? 250u : 450u) && po_bal(PO_B) == (paid ? 350u : 150u));
    no_errors(0);
}

/* ---- --test-pay-live beside a factory's channel (D-fix462-2) ------------------------------------------------------ */

/* The flag fakes the gate, the caps and the chain for a stand-in channel. On a channel with a factory's terms it does
 * none of that, and the capped opening does not open there either: the side that has it pays and takes nothing. */
static uint32_t PO_FLAG;   /* bit i: PO_NODE[i] was started with it */
static void po_flag(const ct_world_t *w)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    for (int i = 0; i < 3; i++) N[PO_NODE[i]].cfg.test_pay_live = N[PO_NODE[i]].n->cfg.test_pay_live = PO_FLAG >> i & 1u;
    if (po_open(w)) {
        for (int i = 0; i < 3; i++) po_live(PO_NODE[i]);
        po_turns();
        for (int i = 1; i < 3; i++)
            for (int side = 0; side < 2; side++) {
                const int n = side ? PO_NODE[i] : PO_H, on = PO_FLAG >> (side ? i : 0) & 1u;
                chp_t *p = N[n].n->chp;
                const chp_chan_t *k = po_ch(n, PO_NODE[i]);
                CHECK(k->ct.factory && k->pay_open == !on);                                /* kills payon-live-too */
                CHECK(k->e.cfg.balance_cap != UINT64_MAX && gz_che_balance_cap(&k->e) == PO_CAP);   /* kills payon-live-factory */
                CHECK(!on || (k->e.cfg.host_stop_credit == 1 && !p->pay.cfg.ch[k - p->ch].design2));   /* 1: the stand-in stop, unknown */
                CHECK(!k->e.env.copy_any && !k->e.env.pkg_ok);
            }
        for (int side = 0; side < 2; side++) {                     /* the second locks, each asked alone */
            const int n = side ? PO_A : PO_H;
            const chp_chan_t *k = po_ch(n, PO_A);
            const int at = PO_FLAG >> side & 1u ? po_lose(n, PO_A) : -1;
            if (at < 0) continue;
            CHECK(k->e.cfg.gate(k->e.cfg.gate_ctx, 0, 1) == 0);    /* the gate is still the real one; kills payon-live-gate */
            po_round(n)->have_final[at] = 1;
            CHECK(k->e.cfg.gate(k->e.cfg.gate_ctx, 0, 1) == 1);
            if (!side) continue;
            w_tip(n, 1002);
            CHECK(!k->e.env.hold);
            po_word(n, PO_A, GZ_CHAIN_WATCH_PENDING);              /* and the member's own watch must have answered */
            w_tip(n, 1003);
            CHECK(k->e.env.hold);                                  /* kills payon-live-answered */
            po_word(n, PO_A, GZ_CHAIN_WATCH_SYNCED);
        }
        if (PO_FLAG & 2u) CHECK(po_invoice(PO_A, 10, inv) == 409);
        else {
            CHECK(po_invoice(PO_A, 10, inv) == 201);
            CHECK((po_hostpay(PO_A, inv, "flag") == 202) == !(PO_FLAG & 1u));
            po_turns();
            CHECK(po_bal(PO_A) == (PO_FLAG & 1u ? 0u : 10u));
        }
    }
    for (int i = 0; i < 3; i++) N[PO_NODE[i]].cfg.test_pay_live = N[PO_NODE[i]].n->cfg.test_pay_live = 0;
}

/* ---- nine later rounds, then a payment (D-fix462-1) --------------------------------------------------------------- */

/* The round engines hold GZ_SIGN_MAX_ROUNDS rounds and the gate reads the factory from its round. Nine attempts more,
 * begun by the host's own engine and proposed to both members' engines, each a round of its own in every engine: the
 * tree's root transaction alone, on another funding output. The builder is the test's, since no program would propose a
 * second factory of this lobby. The world's factory keys are the tree's, not the wallets', so the round signer is the
 * test's too: it gives those keys and the lobby's own signatures, and its nonces have no secret. */
enum { PO_NINE = GZ_SIGN_MAX_ROUNDS + 1 };
static gz_sign_def_t PO_DEF;                       /* what every one of them is */
static uint8_t PO_NINE_FTX[94];
static const gz_sign_round_t *PO_RS_R[NN];         /* the round node n's round signer has open */
static int po_rs_pubs(void *ctx, const uint8_t scope[32], const uint8_t *terms, uint8_t contribution[33], uint8_t *factory)
{
    const int n = *(int *)ctx;
    (void)scope; (void)terms;
    memcpy(contribution, OP_CKEY[n ? po_seat(n) : 0], 33);
    if (factory) memcpy(factory, PO_FKEY[n], 33);
    return 1;
}
static int po_rs_sign_msg(void *ctx, const uint8_t scope[32], uint16_t kind, const uint8_t *records, size_t len, uint8_t sig[64])
{
    const int n = *(int *)ctx;
    const wconn_t *c = n ? conn_of_member_key(OP_CKEY[po_seat(n)]) : NULL;
    uint8_t d[32];
    gz_rmsg_hash(kind, scope, records, len, d);
    return (!n || c) && w_sign(&N[n], !n, c ? c->epoch : 0, c ? c->index : 0, d, sig);
}
static int po_rs_open(void *ctx, const gz_sign_round_t *r, uint32_t *handle)
{
    PO_RS_R[*(int *)ctx] = r;
    *handle = 1;
    return 1;
}
static int po_rs_nonce(void *ctx, uint32_t handle, uint16_t item, uint8_t pubnonce[66], uint8_t attest[64])
{
    const int n = *(int *)ctx;
    const wconn_t *c = n ? conn_of_member_key(OP_CKEY[po_seat(n)]) : NULL;
    uint8_t d[32];
    (void)handle;
    memcpy(pubnonce, OP_CKEY[0], 33);                              /* two points: a public nonce nobody can sign with */
    memcpy(pubnonce + 33, OP_CKEY[1], 33);
    gz_rmsg_nonce_hash(PO_RS_R[n]->id, 0, item, pubnonce, d);
    return (!n || c) && w_sign(&N[n], !n, c ? c->epoch : 0, c ? c->index : 0, d, attest);
}
static void po_rs_close(void *ctx, uint32_t handle) { (void)ctx; (void)handle; }
static uint16_t po_nine_build(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    (void)ctx; (void)in;
    *out = PO_DEF;
    return 0;
}
/* The proposal and the definition of the nine: `p` is the factory's, changed. */
static void po_nine_def(gz_tree_proposal_t *p)
{
    uint8_t *t = PO_NINE_FTX, tx[GZ_SIGN_MAX_TX];
    size_t len = ZD_T.node[0].tx_len;
    memset(t, 0, sizeof PO_NINE_FTX);                              /* one input, one output: the root's */
    t[0] = 2; t[4] = 1;
    memset(t + 5, 0xa7, 32);
    memset(t + 42, 0xff, 4);
    t[46] = 1;
    for (int i = 0; i < 8; i++) t[47 + i] = (uint8_t)(p->funding_amount >> (8 * i));
    t[55] = 34;
    memcpy(t + 56, p->funding_script, 34);
    p->funding_tx = t; p->funding_tx_len = sizeof PO_NINE_FTX;
    gz_sign_txid(t, sizeof PO_NINE_FTX, p->funding_txid);
    p->funding_vout = 0;
    p->tier_sizes[0] = 1;
    p->has_leaf_form = p->has_distribution = 0;
    p->distribution = NULL; p->distribution_len = 0;
    p->payout_scripts = NULL; p->n_payout_scripts = 0;
    CHECK(ZD_T.node[0].count == 3 && len <= sizeof tx);
    memcpy(tx, ZD_T.node[0].tx, len);
    memcpy(tx + 5, p->funding_txid, 32);
    memset(tx + 37, 0, 4);
    memcpy(PO_DEF.host_key, OP_CKEY[0], 33);                       /* the round put in by hand names none */
    PO_DEF.n_items = 1;
    PO_DEF.tx_used = 0;
    CHECK(gz_sign_item_set_tx(&PO_DEF, 0, tx, len));
}
static int po_has_round(int n, const uint8_t id[32])
{
    int c = 0;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        c += N[n].n->sign->rounds[i].state != GZ_SIGN_ROUND_FREE && !memcmp(N[n].n->sign->rounds[i].id, id, 32);
    return c;
}
static void po_nine(const ct_world_t *w)
{
    static gz_action_t slots[2][512];
    static uint8_t bytes[2][1u << 22];
    static gz_sign_config_t was[NN];
    gz_action_list_t out, in;
    gz_tree_participant_t parts[4];
    gz_tree_proposal_t p = *w->pr;
    gz_sign_begin_t b;
    uint8_t id[32], check[32];
    size_t known[NN];
    int taken = 0;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 100, "before"));
    memcpy(id, po_round(PO_A)->id, 32);
    PO_DEF = po_round(PO_H)->def;
    for (int i = 0; i < 4; i++) parts[i] = PO_DEF.participants[i];
    p.participants = parts;
    memcpy(p.terms_digest, PO_DEF.terms_digest, 32);
    po_nine_def(&p);
    memset(check, 0x99, 32);
    for (int i = 0; i < 3; i++) {
        gz_sign_t *e = N[PO_NODE[i]].n->sign;
        was[PO_NODE[i]] = e->cfg;
        known[PO_NODE[i]] = e->n_known;
        /* the input the factory's funding spent, which the round put in by hand does not name: a next attempt of the
         * same lobby spends it too, or a member refuses it (H11) */
        po_round(PO_NODE[i])->n_fin = 1;
        memcpy(po_round(PO_NODE[i])->fin[0], PO_NINE_FTX + 5, 36);
        e->cfg.build = po_nine_build;
        e->cfg.signer.ctx = &PO_CTX[PO_NODE[i]];
        e->cfg.signer.pubs = po_rs_pubs; e->cfg.signer.sign_msg = po_rs_sign_msg; e->cfg.signer.open = po_rs_open;
        e->cfg.signer.nonce = po_rs_nonce; e->cfg.signer.partial = NULL; e->cfg.signer.final = NULL;   /* never reached */
        e->cfg.signer.close = po_rs_close;
        e->cfg.may_take = NULL;
        e->cfg.outcome = NULL;
    }
    for (int a = 1; a <= PO_NINE; a++) {
        memset(&b, 0, sizeof b);
        b.p = &p; b.scope = w->scope; b.check_id = check; b.has_attempt = 1; b.attempt = (uint16_t)a;
        gz_action_list_init(&out, slots[0], 512, bytes[0], sizeof bytes[0]);
        CHECK(gz_sign_begin(N[PO_H].n->sign, &b, &out) == GZ_OK && out.count > 0);
        for (size_t i = 0; i < out.count; i++) {
            const gz_action_t *q = &out.slots[i];
            const wconn_t *c = q->kind == GZ_ACTION_SEND ? conn_of_member_key(q->u.send.link.remote.key) : NULL;
            gz_event_t ev;
            if (!c || q->u.send.kind != GZ_SIGN_MSG_PROPOSE || (c->node != PO_A && c->node != PO_B)) continue;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
            ev.u.message.link = c->mlink;
            ev.u.message.kind = q->u.send.kind;
            memcpy(ev.u.message.scope, w->scope, 32);
            ev.u.message.records = q->u.send.records;
            gz_action_list_init(&in, slots[1], 512, bytes[1], sizeof bytes[1]);
            CHECK(gz_sign_handle(N[c->node].n->sign, &ev, &in) == GZ_OK);
            taken++;
        }
        gz_action_list_init(&out, slots[0], 512, bytes[0], sizeof bytes[0]);
        CHECK(gz_sign_cancel(N[PO_H].n->sign, w->scope, &out) == GZ_OK);
    }
    CHECK(taken == 2 * PO_NINE);
    for (int i = 0; i < 3; i++) {
        const int n = PO_NODE[i];
        gz_sign_t *e = N[n].n->sign;
        int held = 0;
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) held += e->rounds[k].state != GZ_SIGN_ROUND_FREE;
        CHECK(held == GZ_SIGN_MAX_ROUNDS && e->n_known == known[n] + 2);   /* ten rounds in eight places: two have left */
        CHECK(po_has_round(n, id) == 1);                           /* and not the factory's; kills payon-keep-none, payon-keep-unwired */
        /* only a channel's own round is kept: the others make place, and so does this one once its channel is gone */
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
            CHECK(e->cfg.keep && e->cfg.keep(e->cfg.hook_ctx, &e->rounds[k]) == !memcmp(e->rounds[k].id, id, 32));   /* kills payon-keep-all */
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
            gz_sign_round_t *r = &e->rounds[k];
            const uint8_t st = r->state;
            int used[GZ_NODE_MAX_CHANNELS];
            if (memcmp(r->id, id, 32) || !e->cfg.keep) continue;
            r->state = GZ_SIGN_ROUND_DEAD;
            CHECK(!e->cfg.keep(e->cfg.hook_ctx, r));               /* kills payon-keep-dead */
            r->state = GZ_SIGN_ROUND_ABORTED;
            CHECK(!e->cfg.keep(e->cfg.hook_ctx, r));               /* kills payon-keep-aborted */
            r->state = GZ_SIGN_ROUND_FAILED;
            CHECK(!e->cfg.keep(e->cfg.hook_ctx, r));               /* kills payon-keep-failed */
            r->state = st;
            for (int j = 0; j < GZ_NODE_MAX_CHANNELS; j++) { used[j] = N[n].n->chp->ch[j].used; N[n].n->chp->ch[j].used = 0; }
            CHECK(!e->cfg.keep(e->cfg.hook_ctx, r));               /* kills payon-keep-no-channel */
            for (int j = 0; j < GZ_NODE_MAX_CHANNELS; j++) N[n].n->chp->ch[j].used = used[j];
        }
        e->cfg = was[n];
    }
    /* the payment: the gate still reads the factory, nothing is frozen, and the money moves both ways */
    CHECK(po_give(PO_A, 30, "after") && po_bal(PO_A) == 130);
    CHECK(!gz_che_frozen(&po_ch(PO_A, PO_A)->e));
    {
        uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
        CHECK(po_invoice(PO_B, 60, inv) == 201 && po_send(PO_A, inv, 60, "on") == 202);
        po_turns();
        CHECK(po_bal(PO_A) == 70 && po_bal(PO_B) == 60);
    }
}

/* ---- many small payments ---------------------------------------------------------------------------------------- */

static void po_small(const ct_world_t *w)
{
    static uint8_t inv[8][GZ_PAY_CMD_INVOICE_LEN];
    const uint64_t part = PO_CAP / 5 + 1;   /* four fit under the cap, five do not */
    char req[16];
    int taken = 0, st;
    size_t s0;
    if (!po_ready(w)) return;
    for (int i = 0; i < 8; i++) CHECK(po_invoice(PO_A, part, inv[i]) == 201);              /* each alone fits */
    for (int i = 0; i < 8; i++) {                                                          /* all at once */
        snprintf(req, sizeof req, "s-%d", i);
        taken += po_hostpay(PO_A, inv[i], req) == 202;
    }
    po_turns();
    CHECK(taken >= 1 && taken <= 4 && po_bal(PO_A) == (uint64_t)taken * part);
    for (int i = 0; i < 8; i++) {                                                          /* one after another */
        snprintf(req, sizeof req, "t-%d", i);
        (void)po_hostpay(PO_A, inv[i], req);
        po_turns();
        CHECK(po_bal(PO_A) <= PO_CAP);
    }
    CHECK(po_bal(PO_A) == 4 * part && po_bal(PO_A) <= PO_CAP && po_bal(PO_B) == 0);
    /* and by its neighbour, through the host, on an invoice from when there was room: failed back, the payer keeps it */
    CHECK(po_give(PO_B, part, "to-b") && po_send(PO_B, inv[6], part, "forward") == 202);
    po_turns();
    CHECK(po_bal(PO_A) == 4 * part && po_bal(PO_B) == part);
    /* a host that offers what it must not (its own bound put away), on an invoice from when there was room: the member
     * refuses it, holds what it held, and the channel goes on */
    CHECK(po_hostpay(PO_A, inv[7], "over") == 409);
    po_ch(PO_H, PO_A)->e.cfg.balance_cap = PO_CAP * 2;
    po_ch(PO_H, PO_A)->e.cfg.base.funding_amount *= PO_CAP < 10000 ? 2 : 1;                /* UNPROTECTED_MAX: 1 % of it */
    s0 = NSENT;
    st = po_hostpay(PO_A, inv[7], "over-2");
    po_ch(PO_H, PO_A)->e.cfg.base.funding_amount /= PO_CAP < 10000 ? 2 : 1;
    po_turns();
    printf("  over the cap: the host said %d and sent %d\n", st, op_channel_sends(PO_H, s0));
    CHECK(st == 202 && op_channel_sends(PO_H, s0) > 0);
    CHECK(po_ch(PO_A, PO_A)->e.p.own_state.member_balance == 4 * part && po_ch(PO_A, PO_A)->e.p.own_state.n_htlcs == 0);
}

/* ---- the host's own answer (D-payon-2) -------------------------------------------------------------------------- */

static int po_asks(uint32_t seat, int live, gz_zb_t zb, gz_zb_why_t why)   /* 1 sat more for the member at `seat` */
{
    gz_outpoint_t fo;
    gz_tree_profile_t p = GZ_PROFILE_DESIGN2;
    gz_zb_reason_t w = {GZ_ZBW_OK, 99, 99};
    gz_zb_t got;
    int ok;
    memcpy(fo.txid, po_round(PO_H)->def.funding_txid, 32);
    fo.vout = po_round(PO_H)->def.funding_vout;
    got = gz_c_zb_credit_host(N[PO_H].n, PO_W->scope, &fo, seat, live, 0, 1, &p, &w);
    ok = got == zb && w.why == why && (p == GZ_PROFILE_SOLO) == (why == GZ_ZBW_OK || why == GZ_ZBW_NOT_LIVE);
    if (!ok) printf("  the host's answer for seat %u: %d (profile %d, why %d), wanted %d (why %d)\n", seat, (int)got, (int)p, (int)w.why, (int)zb, (int)why);
    return ok;
}

static void po_host_answers(const ct_world_t *w)
{
    gz_sign_round_t *r;
    uint8_t *key;
    gz_zb_why_t why;
    size_t nn;
    int at;
    if (!po_open(w)) return;
    r = po_round(PO_H);
    /* a host holds no member's end-date walk and is not asked for one (D-fix462b-1) */
    CHECK(!gz_xs_find(N[PO_H].n, w->scope));
    CHECK(po_asks(2, 1, GZ_ZB_OK, GZ_ZBW_OK) && po_asks(3, 1, GZ_ZB_OK, GZ_ZBW_OK));        /* kills payon-host-script, payon-host-walk */
    CHECK(po_asks(2, 0, GZ_ZB_REFUSED, GZ_ZBW_NOT_LIVE));
    CHECK(po_asks(0, 1, GZ_ZB_REFUSED, GZ_ZBW_NOT_HELD) && po_asks(4, 1, GZ_ZB_REFUSED, GZ_ZBW_NOT_HELD));   /* kills payon-host-seat-zero */
    /* one member's payout is missing: that member's answer alone turns */
    at = po_lose(PO_H, PO_A);
    CHECK(po_asks(2, 1, GZ_ZB_REFUSED, GZ_ZBW_UNSIGNED) && po_asks(3, 1, GZ_ZB_OK, GZ_ZBW_OK));
    r->have_final[at] = 1;
    /* a round whose signatures or acks are not in is no factory */
    r->state = GZ_SIGN_ROUND_ACTIVE;
    CHECK(po_asks(2, 1, GZ_ZB_REFUSED, GZ_ZBW_NOT_HELD));                                  /* kills payon-host-any-state */
    r->state = GZ_SIGN_ROUND_COMPLETE;
    CHECK(po_asks(2, 1, GZ_ZB_OK, GZ_ZBW_OK));                                             /* kills payon-host-done-only */
    r->state = GZ_SIGN_ROUND_DONE;
    /* the host's own key of the lobby is not the one the round names */
    key = po_slot(PO_H)->lobby.h.me.factory_key;
    key[5] ^= 1;
    CHECK(po_asks(2, 1, GZ_ZB_REFUSED, GZ_ZBW_OWN_KEY));                                   /* kills payon-host-key */
    key[5] ^= 1;
    /* each side answers from its own seat: a member for itself alone, a host from seat 0 */
    CHECK(gz_sg_d2_held(N[PO_A].n, po_round(PO_A), 2, &nn, &why) == GZ_SG_HELD_SOLO);
    CHECK(gz_sg_d2_held(N[PO_A].n, po_round(PO_A), 3, &nn, &why) == 0);                    /* kills payon-seat-any */
    r->me = 2;
    CHECK(gz_sg_d2_held(N[PO_H].n, r, 2, &nn, &why) == 0);                                 /* kills payon-seat-any */
    r->me = 0;
    r->def.design2 = 0;
    CHECK(po_asks(2, 1, GZ_ZB_REFUSED, GZ_ZBW_NOT_HELD));                                  /* kills payon-host-interim */
    r->def.design2 = 1;
    CHECK(po_asks(2, 1, GZ_ZB_OK, GZ_ZBW_OK));
}

/* A leaf-pair factory (record 52) that is whole and buried: its member's own gate answers as it always did, and
 * payments stay shut on both sides, since its rates are not settled (SOLO-SWITCHES.md row 2; D-payon-1). */
static void po_pair(const ct_world_t *w)
{
    const chp_chan_t *h, *m;
    gz_outpoint_t fo;
    gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
    PO_W = w;
    rd_open(w);
    for (int n = 0; n < 2; n++) {
        po_final(n);
        po_fee(n, 0, 0, po_round(n)->def.terms_digest);            /* the frozen fee is known: it is not what shuts this */
    }
    CHECK(po_asks(w->seat, 1, GZ_ZB_REFUSED, GZ_ZBW_RECORDS));                             /* kills payon-host-pair */
    for (int n = 0; n < 2; n++) rd_live(n, w, 0x3d);
    rd_pump();
    h = ct_chan(0);
    m = ct_chan(1);
    /* the member's gate says yes to this factory: what keeps it shut is its form alone */
    memcpy(fo.txid, op_round(1)->def.funding_txid, 32);
    fo.vout = op_round(1)->def.funding_vout;
    CHECK(gz_c_zb_credit(N[1].n, w->scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    {
        uint32_t base = 1, ppm = 1;
        CHECK(gz_ct_fee(N[1].n, po_round(1), &base, &ppm) && !base && !ppm);
    }
    CHECK(h && m && h->live.have && m->live.have && !h->pay_open && !m->pay_open);         /* kills payon-pair-too */
    rd_fund_end(0);
}

static void (*PO_BODY)(const ct_world_t *w);
static void po_body(const ct_world_t *w)   /* what stands in for the host's funding engine ends before the nodes do */
{
    PO_BODY(w);
    rd_fund_end(PO_H);
    for (int i = 1; i < 3; i++) po_exit_mem(PO_NODE[i], 0);
}
static void po_run(void (*body)(const ct_world_t *w))
{
    PO_BODY = body;
    CT_BODY = po_body;
    ZD_SOLO = 1;
    ZD_TWO = 1;
    zd_gate_at(2);
    po_end();
    CT_BODY = NULL;
    ZD_SOLO = 0;
    ZD_TWO = 0;
}

/* ---- a start that does not bind one channel --------------------------------------------------------------------- */

/* D-heldpay-1: the signer may refuse a channel at a start. What the payment engine has in its place knows no payment, and
 * that says nothing of the payments of the channel. A pays B 10 sat through the host, which stops after `at` messages; it
 * starts with member m's channel not bound, and then again with both. Then the payment went through for both members or
 * for neither: one alone is the host's loss. 0 when the payment ended before that. */
static int PO_HELD_PAID, PO_HELD_BACK, PO_HELD_LOST;
static int po_held_at(int m, int at)
{
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    char req[40];
    const uint64_t a = po_bal(PO_A), b = po_bal(PO_B);
    int n = 0;
    snprintf(req, sizeof req, "held-%d-%d", m, at);
    CHECK(a != UINT64_MAX && b != UINT64_MAX && po_invoice(PO_B, 10, inv) == 201 && po_send(PO_A, inv, 10, req) == 202);
    while (n < at && po_step()) n++;
    if (n < at) {
        po_turns();
        CHECK(po_bal(PO_A) == a - 10 && po_bal(PO_B) == b + 10);
        return 0;
    }
    PO_LEFT_C = po_ch(PO_H, m)->c;
    for (int s = 0; s < 2; s++) {                                  /* two such starts in a row, the second at every other place without both */
        PO_LEFT_OUT = s && at % 2 ? 2 : 1;
        CHECK(po_restart(PO_H, N[PO_H].n_batches));
        CHECK(!po_ch(PO_H, m)->active && po_ch(PO_H, m == PO_A ? PO_B : PO_A)->active == (PO_LEFT_OUT == 1));
        for (int i = 0; i < 2; i++) {
            w_tip(PO_H, 1001);
            po_turns();
            NOW += 60000;
        }
    }
    PO_LEFT_OUT = 0;
    CHECK(po_restart(PO_H, N[PO_H].n_batches) && po_ch(PO_H, m)->active);
    for (int i = 0; i < 2; i++) {
        w_tip(PO_H, 1001);
        po_turns();
        NOW += 60000;
    }
    {
        const uint64_t a1 = po_bal(PO_A), b1 = po_bal(PO_B);
        const int paid = a1 == a - 10 && b1 == b + 10, back = a1 == a && b1 == b;
        if (!paid && !back)
            printf("  the channel of node %d left out after %d messages: the payer %llu (had %llu), the payee %llu (had %llu)\n", m, at,
                   (unsigned long long)a1, (unsigned long long)a, (unsigned long long)b1, (unsigned long long)b);
        CHECK(paid || back);                                       /* kills pay-held-out, pay-held-in */
        PO_HELD_PAID += paid;
        PO_HELD_BACK += back;
        PO_HELD_LOST += !paid && !back;
        return paid || back;                                       /* after a loss the balances are no start for the next */
    }
}
static int PO_HELD_WHO, PO_HELD_AT, PO_HELD_ENDED;
static void po_held_host(const ct_world_t *w)                      /* 8 places: the lobby's terms last no longer */
{
    if (!po_ready(w)) { PO_HELD_ENDED = -1; return; }
    CHECK(po_give(PO_A, 500, "held-a") && po_give(PO_B, 100, "held-b"));
    for (int i = 0; i < 8 && !PO_HELD_ENDED; i++) {
        if (!po_held_at(PO_HELD_WHO, PO_HELD_AT)) PO_HELD_ENDED = PO_HELD_LOST ? -1 : 1;
        else PO_HELD_AT++;
    }
    no_errors(0);
}
static void po_held_all(void)
{
    for (int i = 1; i < 3; i++) {
        PO_HELD_WHO = PO_NODE[i];
        PO_HELD_AT = 1;
        PO_HELD_ENDED = PO_HELD_PAID = PO_HELD_BACK = PO_HELD_LOST = 0;
        while (!PO_HELD_ENDED && PO_HELD_AT < 60) po_run(po_held_host);
        printf("  the host started without the %s's channel at %d places of a payment: %d went through, %d came back\n",
               i == 1 ? "payer" : "payee", PO_HELD_AT - 1, PO_HELD_PAID, PO_HELD_BACK);
        /* without the payer's channel nothing comes back: the payer offers again what the host had not taken */
        CHECK(PO_HELD_ENDED == 1 && PO_HELD_AT > 12 && PO_HELD_PAID > 0 && (i == 1) == (PO_HELD_BACK == 0));
    }
}

/* The items of A's lock that wait for a released payment: as the lock reads them, by the same record with no payment engine
 * (as when every channel is left out), and by that record read on its own (the watcher's list). All three say the same. */
static int po_lock_read(void);
static int po_lock_items(void)
{
    gz_il_holds_t h;
    int n;
    memset(&h, 0, sizeof h);
    gz_chp_il_holds(N[PO_A].n, &h);
    n = (int)h.n_items;
    CHECK(po_lock_read() == n);
    return n;
}
static int po_lock_read(void)                                      /* the last two */
{
    static uint8_t b[sizeof(gz_pay_persist_t) + 64];
    gz_node_t *c = N[PO_A].n;
    gz_il_holds_t h;
    gz_record_t rec;
    uint8_t flags[4];
    size_t at = 0;
    int n;
    gz_put_u32(flags, 0);
    memset(&rec, 0, sizeof rec);
    rec.type = 0x00060010u;                                        /* payment_state: no flag */
    CHECK(gz_rec_put(b, sizeof b, &at, 2, flags, 4) == GZ_OK && gz_rec_put(b, sizeof b, &at, 4, (const uint8_t *)&c->chp->pay.p, sizeof c->chp->pay.p) == GZ_OK);
    rec.bytes.data = b;
    rec.bytes.len = at;
    CHECK(gz_chp_il_claims_rec(c, &rec, &h) == 1);
    n = (int)h.n_items;                                            /* kills pay-ended-record */
    c->chp->psnap = c->chp->pay.p;
    c->chp->have_psnap = 1;
    c->chp->pay_ready = 0;
    memset(&h, 0, sizeof h);
    gz_chp_il_holds(c, &h);
    c->chp->pay_ready = 1;
    CHECK((int)h.n_items == n);                                    /* kills pay-ended-no-engine */
    return n;
}

static void po_old_word(gz_chain_kind_t kind, uint32_t conf)       /* of the output of A's old channel */
{
    gz_event_t ev;
    const chp_chan_t *k = &N[PO_A].n->chp->ch[0];
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    memcpy(ev.u.chain.outpoint.txid, k->chan_txid, 32);
    ev.u.chain.outpoint.vout = k->chan_vout;
    memset(ev.u.chain.txid, 0xe7, 32);
    ev.u.chain.confirmations = conf;
    CHECK(w_event(PO_A, &ev) == GZ_OK);
}

/* D-heldpay-7: that channel never comes back. The lock waits for the payment until the channel's output is spent and that is
 * buried, and the host has had its time on chain since; passing the payment's expiry alone ends nothing. What is over keeps
 * its record and its secret until nothing else is left: then a new invoice, or a payment to the new channel, takes its place. */
static void po_held_ends(const gz_pay_in_t *was)
{
    gz_pay_persist_t *q = &N[PO_A].n->chp->pay.p;
    const gz_ct_t *t = &N[PO_A].n->chp->ch[0].ct;
    const uint32_t tip = was->cltv + 100u, at = tip - CHP_BURY + 1u, end = at + t->A + t->B;
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN], more[GZ_PAY_CMD_INVOICE_LEN];
    const uint64_t bal = po_bal(PO_A);
    gz_pay_inv_t *held = NULL;
    gz_pay_persist_t keep;
    int n = 0;
    for (uint32_t i = 0; i < GZ_PAY_MAX_INV; i++)
        if (q->inv[i].used && !memcmp(q->inv[i].hash, was->hash, 32)) held = &q->inv[i];
    CHECK(held != NULL && po_lock_items() == 1);
    if (!held) return;
    w_tip(PO_A, tip);
    CHECK(po_lock_items() == 1);
    po_old_word(GZ_CHAIN_OUTPOINT_SPENT, CHP_BURY - 1u);
    w_tip(PO_A, end + 50u);
    CHECK(po_lock_items() == 1);
    w_tip(PO_A, tip);
    po_old_word(GZ_CHAIN_OUTPOINT_SPENT, CHP_BURY);
    w_tip(PO_A, end - 1u);
    CHECK(po_lock_items() == 1);                                   /* kills pay-ended-at */
    /* every invoice's place: what the lock waits for is not for the taking */
    while (n < (int)GZ_PAY_MAX_INV + 1 && po_invoice(PO_A, 1, inv) == 201) n++;
    CHECK(n > 0 && n < (int)GZ_PAY_MAX_INV && held->state == GZ_PAY_INV_HELD && !memcmp(held->hash, was->hash, 32));   /* kills pay-ended-place-early */
    w_tip(PO_A, end);
    CHECK(po_lock_items() == 0);                                   /* kills pay-ended-untold, pay-ended-never */
    N[PO_A].n->chp->ch[0].active = 1;                              /* on a channel this run has, no such record is over */
    CHECK(po_lock_read() == 1);                                    /* kills pay-ended-active */
    N[PO_A].n->chp->ch[0].active = 0;
    CHECK(memcmp(&q->in[0], was, sizeof *was) == 0 && held->state == GZ_PAY_INV_HELD && !memcmp(held->hash, was->hash, 32));
    po_old_word(GZ_CHAIN_OUTPOINT_UNSPENT, 0);
    w_tip(PO_A, end + 1u);
    CHECK(po_lock_items() == 1);                                   /* that spend is gone */
    po_old_word(GZ_CHAIN_OUTPOINT_SPENT, end + 1u - at + 1u);
    w_tip(PO_A, end + 2u);
    CHECK(po_lock_items() == 0);
    /* the places of the payments, all taken by such records: one that is not over is not for the taking, one that is, is */
    keep = *q;
    for (uint32_t i = 1; i < GZ_PAY_MAX_IN; i++) {
        CHECK(!q->in[i].used);
        q->in[i] = *was;
        q->in[i].id = was->id + 100u + i;
    }
    for (int over = 0; over < 2; over++) {
        if (!over) po_old_word(GZ_CHAIN_OUTPOINT_UNSPENT, 0);
        else po_old_word(GZ_CHAIN_OUTPOINT_SPENT, CHP_BURY + 20u);
        w_tip(PO_A, end + 3u + (uint32_t)over);
        w_tip(PO_H, end + 3u + (uint32_t)over);
        CHECK(po_hostpay(PO_A, inv, over ? "hp-5" : "hp-4") == 202);
        po_turns();
        CHECK(po_bal(PO_A) == bal + (uint64_t)over);               /* kills pay-ended-in-any, pay-ended-in-never */
        CHECK((held->used && held->state == GZ_PAY_INV_HELD) == !over);   /* kills pay-ended-in-invoice */
        for (uint32_t i = 1; !over && i < GZ_PAY_MAX_IN; i++) CHECK(q->in[i].used && q->in[i].ch == 0);
    }
    memcpy(q->inv, keep.inv, sizeof q->inv);                       /* and the invoice's place, as it was before */
    memcpy(q->in, keep.in, sizeof q->in);
    for (uint32_t i = 0; i < GZ_PAY_MAX_INV; i++)
        if (!memcmp(q->inv[i].hash, inv, 32)) q->inv[i].state = GZ_PAY_INV_PAID;
    CHECK(po_invoice(PO_A, 1, more) == 201 && held->state == GZ_PAY_INV_HELD && !memcmp(held->hash, was->hash, 32));   /* a paid one's first: kills pay-ended-place-first */
    CHECK(po_invoice(PO_A, 1, more) == 201);
    CHECK(held->used && memcmp(held->hash, was->hash, 32) != 0 && !q->in[0].used);   /* kills pay-ended-place-never, pay-ended-place-record */
}

/* The same at a member that is paid. A has given the secret of a payment and is lost before the host has answered; it
 * comes back from a backup, its signer binds the old channel no more, and a channel of a second factory sets the payment
 * engine up. The payment is then not credited, its record and its invoice are kept, and the lock still waits for it: the
 * claim on chain is the member's only way to the money. */
static void po_held_payee(const ct_world_t *w)
{
    static uint8_t old_scope[32];
    uint8_t inv[GZ_PAY_CMD_INVOICE_LEN];
    const gz_pay_persist_t *q;
    gz_pay_in_t was;
    gz_pay_view_t v;
    gz_il_holds_t h;
    int n = 0;
    if (!po_ready(w)) return;
    memcpy(old_scope, w->scope, 32);
    CHECK(po_give(PO_A, 500, "hp-1") && po_invoice(PO_A, 30, inv) == 201 && po_hostpay(PO_A, inv, "hp-2") == 202);
    while (N[PO_A].n->chp->pay.p.in[0].state != GZ_PAY_IN_RELEASED && po_step() && ++n < 200) {}
    was = N[PO_A].n->chp->pay.p.in[0];
    CHECK(was.used && was.state == GZ_PAY_IN_RELEASED && was.ch == 0 && was.amount == 30);
    PO_UNBOUND = 1;
    PO_UNHELD = old_scope;
    if (!po_restore(N[PO_A].n_batches) || !po_joins_second()) return;
    w_tip(PO_A, 1001);
    po_turns();
    q = &N[PO_A].n->chp->pay.p;
    CHECK(N[PO_A].n->chp->pay_ready && !N[PO_A].n->chp->ch[0].active && N[PO_A].n->chp->ch[1].active);
    CHECK(memcmp(&q->in[0], &was, sizeof was) == 0);               /* kills pay-held-payee */
    CHECK(gz_pay_view_received(&N[PO_A].n->chp->pay, was.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING);   /* kills pay-held-view */
    for (uint32_t i = 0; i < GZ_PAY_MAX_INV; i++)
        if (q->inv[i].used && !memcmp(q->inv[i].hash, was.hash, 32)) { CHECK(q->inv[i].state == GZ_PAY_INV_HELD); n = -1; }
    CHECK(n == -1);
    memset(&h, 0, sizeof h);
    gz_chp_il_holds(N[PO_A].n, &h);
    CHECK(h.n_items == 1 && h.items[0].kind == GZ_IL_K_PAYMENT_CLAIM && h.items[0].amount_sat == 30);
    {   /* its date is the channel's own, by its own terms, although it is not bound */
        const gz_ct_t *t = &N[PO_A].n->chp->ch[0].ct;
        CHECK(t->n > 0 && h.items[0].deadline == gz_pay_claim_date(was.cltv, N[PO_A].n->tip, t->n, t->A, t->B, t->M, NULL));   /* kills pay-held-dates */
    }
    CHECK(po_give(PO_A, 20, "hp-3"));                              /* and the new channel is paid as any other */
    CHECK(memcmp(&q->in[0], &was, sizeof was) == 0);
    po_held_ends(&was);
    no_errors(0);
}
static void po_planned(const ct_world_t *w);   /* hostrec_solo.h: the host has its recovery's plan saved as well */

static void test_pay_on(void)
{
    po_run(po_pays);
    po_run(po_host_answers);
    CT_BODY = po_pair;
    zd_gate_at(2);
    CT_BODY = NULL;
    po_run(po_no_payout);
    po_run(po_no_forward);
    W_CHANNEL_SAT = 3000000;
    po_run(po_cap_number);
    W_CHANNEL_SAT = 0;
    po_run(po_no_walk);
    po_run(po_no_after);
    po_run(po_stop);
    po_run(po_fee_changed);
    po_run(po_fee_frozen);
    po_run(po_closed);
    po_run(po_host_watch);
    PO_CHEAT_ENDED = PO_CHEAT_LOST = PO_CHEAT_HELD = 0;
    for (PO_HOST_SEES = -1; PO_HOST_SEES < 40 && !PO_CHEAT_ENDED; PO_HOST_SEES++) po_run(po_cheats);
    printf("  a member closed on chain pays its balance again: stopped at %d places, the host's loss at %d\n", PO_CHEAT_HELD, PO_CHEAT_LOST);
    CHECK(PO_CHEAT_ENDED && PO_CHEAT_HELD > 1);
    PO_CONF = 0;                                                   /* the spend seen in the mempool alone stops it too */
    PO_HOST_SEES = -1;
    po_run(po_cheats);                                             /* kills payon-spent-unconfirmed */
    PO_CONF = 1;
    for (PO_OVER_LEFT = 0; PO_OVER_LEFT < 3; PO_OVER_LEFT++) po_run(po_pending_over);
    PO_OVER_LEFT = 0;
    for (PO_OLD_AT = 0; PO_OLD_AT < 2; PO_OLD_AT++)
        for (PO_OLD = 0; PO_OLD < 4; PO_OLD++) po_run(po_older);
    for (PO_SLOT_BAD = 0; PO_SLOT_BAD < 4; PO_SLOT_BAD++) po_run(po_slot_saved);
    for (PO_STANDIN = 1; PO_STANDIN < 4; PO_STANDIN++) po_run(po_slot_standin);
    PO_STANDIN = 0;
    for (PO_UNBOUND = 0; PO_UNBOUND < 2; PO_UNBOUND++) {
        po_run(po_restored);
        PO_UNHELD = NULL;
        OP_RSLOT = GZ_SIGN_MAX_ROUNDS - 1;
        RD_GUARD_AT = 0;
        PO_TAG = 0x3d;
    }
    PO_UNBOUND = 0;
    po_run(po_held_payee);
    PO_UNHELD = NULL;
    PO_UNBOUND = 0;
    OP_RSLOT = GZ_SIGN_MAX_ROUNDS - 1;
    RD_GUARD_AT = 0;
    PO_TAG = 0x3d;
    po_held_all();
    for (PO_SPENT = 0; PO_SPENT < 2; PO_SPENT++) po_run(po_cheats_host_down);
    for (PO_SPENT = 0; PO_SPENT < 2; PO_SPENT++) po_run(po_watch_lost);
    po_run(po_planned);
}

/* The second half of the same, a ctest of its own (under memcheck the two together outlast every other test): a side that
 * loses its watch at every place, then the flags, the rounds, the small channel, and each side stopped or killed. */
static void test_pay_on_lost(void)
{
    for (int i = 1; i < 3; i++) {
        PO_WHO_LOST = PO_NODE[i];
        PO_ENDED = PO_LOST_PAID = PO_LOST_BACK = 0;
        for (PO_AT = 0; PO_AT < 40 && !PO_ENDED; PO_AT++) po_run(po_watch_lost_at);
        printf("  the watch of the %s lost at %d places: %d payments went on, %d came back\n", i == 1 ? "payer" : "payee", PO_AT - 1,
               PO_LOST_PAID, PO_LOST_BACK);
        CHECK(PO_ENDED && PO_LOST_PAID > 0 && PO_LOST_BACK > 0);
    }
    for (PO_FLAG = 1; PO_FLAG < 8; PO_FLAG++) po_run(po_flag);
    po_run(po_nine);
    po_run(po_small);
    PO_ENDED = PO_KEPT = PO_CREDITED = 0;
    for (PO_AT = 0; PO_AT < 30 && !PO_ENDED; PO_AT++) po_run(po_in_flight);
    printf("  the answer turned to no at %d places: %d kept for the claim, %d credited\n", PO_AT - 1, PO_KEPT, PO_CREDITED);
    CHECK(PO_ENDED && PO_KEPT > 0 && PO_CREDITED > 0);
    PO_ENDED = PO_LATE = 0;
    for (PO_AT = 0; PO_AT < 30 && !PO_ENDED; PO_AT++) po_run(po_start_in_flight);
    CHECK(PO_ENDED && PO_LATE > 0);                                /* kills payon-frozen-kept */
    for (int i = 0; i < 2; i++) {
        PO_WHO = PO_NODE[i];
        po_run(po_killed);
    }
}

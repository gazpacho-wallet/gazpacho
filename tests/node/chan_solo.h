/* The solo tree's channel in the node (spec/channel.md CN-1a, CN-1b, CN-6; spec/exit.md 4.4a; core/node/chanterms.c,
 * chanpart.c; D-solo4b-26). Included by test_node_lobby.c, over chan_terms.h's world: a host and a member, whole
 * nodes on one round whose proposal is a real solo tree (zd_solo_propose), the member at each of the three seats.
 * With three members, member 1's channel is output 0 of the root and members 2 and 3 share one last tree transaction,
 * as its outputs 0 and 1: two channels under one transaction.
 *
 * Two builds run it. test_node_solo (ctest node_solo_channel) links the test library with the solo rebuild switched
 * on (GZ_CT_SOLO = 1) and runs sc_body. test_node_lobby (ctest node_solo_locked) links the library every program
 * links and runs sc_locked: a solo-tree factory gives a channel no terms, so none opens (the order rule,
 * docs/design-2026-12/SOLO-TREE.md 6). The pure part (sc_pure) runs in both.
 *
 * Hostile cases, each with what the side attacked holds afterwards: sc_hostile_place (a reservation or an opening that
 * names the neighbour's output, another index, an index no transaction has: no channel, nothing bound, signed or
 * saved), sc_hostile_o1 (the host's open_channel renamed to each of those: no answer, nothing signed, the member's own
 * opening untouched), sc_hostile_saved (a journal whose terms or penalties name another output: not set up, or
 * refused as corrupt). */

#if defined(GZ_CT_SOLO) && GZ_CT_SOLO
#define SC_ON 1
#else
#define SC_ON 0
#endif

/* What each seat's world found, for the comparison across seats (sc_across). */
static struct {
    int done;
    uint8_t txid[32], id[32];
    uint32_t vout;
    uint64_t alias[2];      /* the host's and the member's payment address of the channel */
    char view[2][24];
} SC[4];

static void sc_id(const uint8_t txid[32], uint32_t vout, uint8_t id[32])   /* BOLT 2's channel_id, by hand */
{
    memcpy(id, txid, 32);
    id[30] ^= (uint8_t)(vout >> 8);
    id[31] ^= (uint8_t)vout;
}

static uint64_t sc_alias(const uint8_t txid[32], uint32_t vout)   /* chanterms.h's address of a solo channel, by hand */
{
    uint8_t b[19 + 36], h[32];
    memcpy(b, "gazpacho/solo-alias", 19);
    memcpy(b + 19, txid, 32);
    gz_put_u32(b + 51, vout);
    gz_ch_sha256(b, sizeof b, h);
    return gz_get_u64(h);
}

static int sc_watched(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t i = 0; i < CHP_CH_WATCHES; i++)
        if (k->watch_used[i] && gz_get_u32(k->watched[i] + 32) == vout && !memcmp(k->watched[i], txid, 32)) return 1;
    return 0;
}

static void sc_solo(gz_ct_t *t, uint8_t d, uint8_t D, uint8_t vout)   /* E 10,000, R 100, c 100,253 */
{
    ct_ok(t);
    t->d = d;
    t->D = D;
    t->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    t->vout = vout;
}

/* ---- the pure part: the terms, the id, the output and the address ---------------------------------------------- */

static void sc_pure(void)
{
    /* exit.md 4.4a's table at the signet constants (B 3, A 6, M 14, M_host 8), whole path missing */
    static const struct { uint8_t d; uint32_t n, force, stop, final; } ROW[] = {
        {1, 2, 22, 28, 34}, {2, 3, 28, 34, 40}, {3, 4, 34, 40, 46}, {4, 5, 40, 46, 52}};
    static const uint8_t PAIR[GZ_CT_RECORD] = {   /* a leaf pair's terms as saved before the solo tree: unchanged */
        1, 2, 3, 1, 0, 0, 0x27, 0x10, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0x01, 0x87, 0x9d,
        0, 144, 0, 144, 0, 144, 6, 3, 14, 8, 0, 0};
    gz_ct_t t, u;
    uint8_t b[GZ_CT_RECORD], txid[32], id[32], id2[32], back[32];
    uint32_t vout = 9;
    for (size_t i = 0; i < sizeof ROW / sizeof ROW[0]; i++) {
        sc_solo(&t, ROW[i].d, 4, 1);
        CHECK(gz_ct_finish(&t) && t.factory == 1);
        CHECK(t.n == ROW[i].n);                                             /* kills solo-n-leaf-pair */
        CHECK(t.force_by == 10000u - ROW[i].force && t.stop_credit == 10000u - ROW[i].stop);
        CHECK(t.min_expiry_delta == ROW[i].final);                          /* kills solo-steps-leaf-pair */
        /* L8a: (n + 1) A + (B - 1) + M_host + A; the member's bound: E - (B - 1) - n A - M - PAY_STOP */
        CHECK(t.accept_delta == (ROW[i].n + 1u) * 6u + 2u + 8u + 6u);
        CHECK(t.stop_bound == 10000u - 2u - ROW[i].n * 6u - 14u - 6u);
        /* H18 at the deepest member, n = D + 1: (n + 2) A + (B - 1) + M_host + D_claim */
        CHECK(t.fwd_delta == (4u + 3u) * 6u + 2u + 8u + 144u);
    }
    /* a leaf pair's terms, dates and saved bytes are what they were */
    ct_ok(&t);
    CHECK(gz_ct_finish(&t) && t.n == 5 && t.force_by == 9960 && t.min_expiry_delta == 52 && t.fwd_delta == 202 &&
          t.leaf_form == GZ_TREE_LEAF_FORM_PAIR && t.vout == 0);
    gz_ct_encode(&t, b);
    CHECK(!memcmp(b, PAIR, sizeof b));                                      /* kills solo-version-always */
    CHECK(gz_ct_decode(PAIR, sizeof PAIR, &u) && u.leaf_form == GZ_TREE_LEAF_FORM_PAIR && u.vout == 0 && u.n == 5);
    /* a solo channel's: version 2, the output index in byte 30; read back with the same place */
    sc_solo(&t, 2, 3, 1);
    CHECK(gz_ct_finish(&t));
    gz_ct_encode(&t, b);
    CHECK(b[0] == 2 && b[30] == 1 && b[31] == 0 && !memcmp(b + 1, PAIR + 1, 29));   /* kills solo-vout-not-saved */
    CHECK(gz_ct_decode(b, sizeof b, &u) && u.leaf_form == GZ_TREE_LEAF_FORM_SOLO && u.vout == 1 && u.n == 3);   /* kills solo-saved-as-pair */
    CHECK(gz_ct_same_factory(&t, &u));
    u.vout = 0;
    CHECK(!gz_ct_same_factory(&t, &u));                                     /* kills solo-same-vout */
    u = t;
    u.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
    CHECK(!gz_ct_same_factory(&t, &u));                                     /* kills solo-same-form */
    /* refused: a leaf pair's record with an index, an index no tree transaction has, a set last byte, a version
     * this build does not know */
    b[0] = 1;
    CHECK(!gz_ct_decode(b, sizeof b, &u));                                  /* kills solo-pair-index-read */
    b[0] = 2;
    b[30] = GZ_TREE_MAX_OUTPUTS - 1;
    CHECK(!gz_ct_decode(b, sizeof b, &u));                                  /* kills solo-vout-unbounded */
    b[30] = GZ_TREE_MAX_OUTPUTS - 2;
    CHECK(gz_ct_decode(b, sizeof b, &u) && u.vout == GZ_TREE_MAX_OUTPUTS - 2);
    b[30] = 1;
    b[31] = 1;
    CHECK(!gz_ct_decode(b, sizeof b, &u));
    b[31] = 0;
    b[0] = 3;
    CHECK(!gz_ct_decode(b, sizeof b, &u));
    sc_solo(&t, 2, 3, 0);
    t.leaf_form = 2;
    CHECK(!gz_ct_finish(&t));                                               /* kills solo-form-any */
    ct_ok(&t);
    t.vout = 1;
    CHECK(!gz_ct_finish(&t));                                               /* kills solo-pair-vout */

    /* the id (BOLT 2): the txid with its last two bytes XORed with the index, big-endian */
    for (int i = 0; i < 32; i++) txid[i] = (uint8_t)(i + 1);
    CHECK(gz_ct_channel_id(txid, 0, id) && !memcmp(id, txid, 32));          /* a leaf pair's id: the txid */
    CHECK(gz_ct_channel_id(txid, 1, id) && !memcmp(id, txid, 31) && id[31] == (txid[31] ^ 1));   /* kills solo-id-no-index */
    CHECK(gz_ct_channel_id(txid, 0x0102, id2) && !memcmp(id2, txid, 30) && id2[30] == (txid[30] ^ 1) &&
          id2[31] == (txid[31] ^ 2));                                       /* kills solo-id-low-byte-only */
    memset(id2, 0x55, 32);
    CHECK(!gz_ct_channel_id(txid, 0x10000, id2) && id2[0] == 0 && id2[31] == 0);   /* kills solo-id-wide-index */
    /* the output back from the id and the terms */
    sc_solo(&t, 2, 3, 1);
    CHECK(gz_ct_finish(&t));
    gz_ct_outpoint(&t, id, back, &vout);
    CHECK(vout == 1 && !memcmp(back, txid, 32));                            /* kills solo-outpoint-zero */
    ct_ok(&t);
    CHECK(gz_ct_finish(&t));
    gz_ct_outpoint(&t, txid, back, &vout);
    CHECK(vout == 0 && !memcmp(back, txid, 32));
    sc_solo(&t, 2, 3, 1);   /* terms that are no factory's (not finished): output 0 of the id's transaction */
    gz_ct_outpoint(&t, txid, back, &vout);
    CHECK(vout == 0 && !memcmp(back, txid, 32));

    /* the address: a leaf pair's is the first 8 bytes of its id, as it was; two solo channels of one transaction
     * have ids that share those bytes, and addresses that differ */
    ct_ok(&t);
    CHECK(gz_ct_finish(&t) && gz_ct_alias(&t, txid) == 0x0102030405060708ull);   /* kills solo-alias-pair-hashed */
    sc_solo(&t, 2, 3, 0);
    sc_solo(&u, 2, 3, 1);
    CHECK(gz_ct_finish(&t) && gz_ct_finish(&u));
    CHECK(gz_ct_channel_id(txid, 0, id) && gz_ct_channel_id(txid, 1, id2) && gz_get_u64(id) == gz_get_u64(id2));
    CHECK(gz_ct_alias(&t, id) != gz_ct_alias(&u, id2));                     /* kills solo-alias-id-prefix, solo-alias-no-index */
    CHECK(gz_ct_alias(&t, id) == sc_alias(txid, 0) && gz_ct_alias(&u, id2) == sc_alias(txid, 1));
    CHECK(gz_ct_alias(&u, id2) != 0x0102030405060708ull);
}

/* ---- the world -------------------------------------------------------------------------------------------------- */

static wconn_t *sc_setup(const ct_world_t *w)
{
    gz_node_t *h = N[0].n, *m = N[1].n;
    gz_sign_round_t *hr = &h->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    slot_t *ms = &m->slots[gz_route_slot_by_scope(m, w->scope)];
    lt_key_t hk;
    wconn_t *cn = NULL;
    memset(CT_SG, 0, sizeof CT_SG);
    whost(&hk);
    for (int i = 0; i < 64; i++)
        if (C[i].used && C[i].node == 1 && C[i].up == 1) cn = &C[i];
    CHECK(h->chp && m->chp && cn);
    if (!h->chp || !m->chp || !cn) return NULL;
    CT_LINK[1] = cn->mlink;
    CT_LINK[0] = h_link(hk.pub, cn->mlink.local.key);
    m->api.have_cond = 1;
    m->api.cond.max_channel_feerate = 5000;
    ms->cond.max_channel_feerate = 5000;
    memcpy(hr, w->r, sizeof *hr);
    hr->me = 0;
    w_tip(0, 1000);
    w_tip(1, 1000);
    return cn;
}

static void sc_flush(void)   /* the channel messages under way are dropped: the test hands them over itself */
{
    for (size_t k = 0; k < NQ; k++)
        if (Q[k].rec && Q[k].kind >= 1024 && Q[k].kind <= 1052) { free(Q[k].rec); Q[k].rec = NULL; }
}

/* A reservation of `id` and an opening at it, on node n: refused with `why`, and nothing kept, bound or saved by the
 * opening. The reservation itself stays (the allocator never gives a c back). */
static void sc_refused_at(int n, const ct_world_t *w, const gz_outpoint_t *fo, const uint8_t id[32], uint32_t pos,
                          uint8_t d, const char *why)
{
    ct_world_t cw = *w;
    uint8_t keep[32];
    uint32_t c = 0, was = CT_C[n];
    memcpy(keep, CT_ID, 32);
    memcpy(CT_ID, id, 32);
    cw.seat = pos;
    CHECK(ct_reserve(n, &cw, d, &c) == 200 && c != 0);
    CT_C[n] = c;
    ct_refused_open(n, w, fo, why);
    CHECK(CT_SG[n].signed_other == 0 && CT_SG[n].completed == 0);
    CT_C[n] = was;
    memcpy(CT_ID, keep, 32);
}

/* A reservation, then an opening, that names another output than the member's own (HH-solo-1 to -3). */
static void sc_hostile_place(const ct_world_t *w, const gz_outpoint_t *fo, const uint8_t txid[32], uint32_t vout, uint8_t d)
{
    uint8_t id[32];
    for (int n = 0; n <= 1; n++) {
        sc_id(txid, vout ^ 1u, id);
        sc_refused_at(n, w, fo, id, w->seat, d, "why=leaf");   /* the neighbour's output; kills solo-id-txid-only */
        sc_id(txid, vout + 2u, id);
        sc_refused_at(n, w, fo, id, w->seat, d, "why=leaf");   /* another index of the right transaction */
        sc_id(txid, 0x7fffu, id);
        sc_refused_at(n, w, fo, id, w->seat, d, "why=leaf");   /* an index no transaction has */
        /* the transaction's bare txid, the id of its output 0 alone: not this member's unless that is its output */
        if (vout) sc_refused_at(n, w, fo, txid, w->seat, d, "why=leaf");   /* kills solo-id-txid-only */
    }
}

/* The host's own reservation, of the right id, moved to the neighbour's seat: that member's output is another. */
static void sc_hostile_seat(const ct_world_t *w, const gz_outpoint_t *fo)
{
    chp_idx_t *x = NULL;
    uint16_t was;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (N[0].n->chp->idx[i].used && !memcmp(N[0].n->chp->idx[i].channel_id, CT_ID, 32)) x = &N[0].n->chp->idx[i];
    CHECK(x != NULL);
    if (!x) return;
    was = x->pos;
    x->pos = (uint16_t)(was % 3u + 1u);
    ct_refused_open(0, w, fo, "why=leaf");                                  /* kills solo-own-output */
    x->pos = was;
}

/* The host's open_channel with its channel renamed (field 2), given to the member: no answer, nothing signed. */
static void sc_hostile_o1(const ct_world_t *w, const uint8_t *o1, size_t n1)
{
    static const uint8_t FLIP[3][2] = {{0, 1}, {0, 2}, {0x7f, 0xfe}};   /* the neighbour's; another; none has it */
    for (int i = 0; i < 3; i++) {
        uint8_t bad[1024];
        gz_bytes_t v = {NULL, 0};
        size_t s0 = NSENT, b0 = N[1].n_batches;
        memcpy(bad, o1, n1);
        CHECK(gz_rec_find((gz_bytes_t){bad, n1}, 2, &v) == 1 && v.len == 32);
        if (v.len != 32) return;
        bad[(size_t)(v.data - bad) + 30] ^= FLIP[i][0];
        bad[(size_t)(v.data - bad) + 31] ^= FLIP[i][1];
        w_msg(1, &CT_LINK[1], 1024, w->scope, bad, n1);
        CHECK(ct_sent(1, s0, 1026, bad, sizeof bad) == 0);
        CHECK(CT_SG[1].signed_other == 0 && CT_SG[1].completed == 0 && N[1].n_batches == b0);
        CHECK(ct_chan(1) && !ct_chan(1)->e.p.failed && ct_chan(1)->e.p.own_n == GZ_CHE_NONE);
        sc_flush();
    }
}

/* The member's S3 with penalties in its journal: the batch and record, or NULL. */
static gz_record_t *sc_s3(int n)
{
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            gz_record_t *r = &N[n].batches[b].recs[k];
            gz_bytes_t v = {NULL, 0};
            if (r->type == 0x0005000cu && gz_rec_find(r->bytes, 10, &v) == 1) return r;
        }
    return NULL;
}

/* A journal that names another output than the factory gives (HH-solo-5): the saved terms' index, then the
 * penalties' own. The channel is not set up, or the journal is refused; never watched or answered on output 0. */
static void sc_hostile_saved(int n, uint32_t vout)
{
    gz_record_t *rec = NULL, *s3;
    gz_bytes_t v = {NULL, 0};
    chp_chan_t *k;
    uint8_t *b;
    (void)ct_open_batch(n, &rec, &v);
    if (!rec || v.len != GZ_CT_RECORD) return;
    b = (uint8_t *)(uintptr_t)v.data;
    /* the neighbour's index: another transaction by the id, so the signer's bind is not this channel's */
    b[30] ^= 1;
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT || (k && !k->active));   /* kills solo-bind-other-tx */
    ct_replay_end();
    b[30] ^= 1;
    /* saved as a leaf pair's (version 1, no index) with no kickoff: corrupt */
    b[0] = 1;
    b[30] = 0;
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);              /* kills solo-load-kickoff-form */
    ct_replay_end();
    b[0] = 2;
    b[30] = (uint8_t)vout;
    if (n != 1 || !(s3 = sc_s3(1))) return;
    CHECK(gz_rec_find(s3->bytes, 28, &v) == 1 && v.len == 4);
    if (v.len != 4) return;
    b = (uint8_t *)(uintptr_t)v.data;
    b[3] ^= 1;                                                               /* the penalties name the neighbour's */
    CHECK(ct_replay(1, N[1].n_batches, &k) == GZ_ERR_CORRUPT);              /* kills solo-s3-output-unchecked */
    ct_replay_end();
    b[3] ^= 1;
    /* the penalties name no output at all (field 28, the record's last 6 bytes, cut off): not a solo channel's */
    CHECK(v.data + 4 == s3->bytes.data + s3->bytes.len);
    if (v.data + 4 != s3->bytes.data + s3->bytes.len) return;
    s3->bytes.len -= 6;
    CHECK(gz_rec_valid(s3->bytes) && gz_rec_find(s3->bytes, 28, &v) == 0 && gz_rec_find(s3->bytes, 10, &v) == 1);
    CHECK(ct_replay(1, N[1].n_batches, &k) == GZ_ERR_CORRUPT);              /* kills solo-s3-output-needed */
    ct_replay_end();
    s3->bytes.len += 6;
    CHECK(ct_replay(1, N[1].n_batches, &k) == GZ_OK && k && k->active);     /* the journal as it was: loads */
    ct_replay_end();
}

static void sc_spent(const uint8_t txid[32], uint32_t vout, const uint8_t spender[32])
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, txid, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = 1;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(500, 100);
}

/* D-solo4b-26, the fault itself: the host's revoked commitment spends the member's channel output. Reported on the
 * neighbour's output of the same transaction, or on output 0 of the transaction the id alone would name, it is not
 * this channel's and nothing is answered; reported on the channel's own output it is a breach, recorded and
 * answered with the penalties of the member's file. */
static void sc_breach(const uint8_t txid[32], const uint8_t id[32], uint32_t vout)
{
    static gz_ch_penalty_signed_t pen;
    chp_chan_t *k = ct_chan(1);
    gz_record_t *s3 = sc_s3(1);
    gz_bytes_t v = {NULL, 0};
    size_t mark;
    CHECK(k && s3 && gz_rec_find(s3->bytes, 10, &v) == 1 && v.len >= sizeof pen);
    if (!k || !s3 || v.len < sizeof pen) return;
    memcpy(&pen, v.data, sizeof pen);   /* its first rung spends the revoked commitment: the trigger */
    mark = h_mark(&N[1]);
    sc_spent(txid, vout ^ 1u, pen.prev_txid);
    CHECK(k->n_breach == 0 && !k->on_chain && !h_said(&N[1], mark, "what=breach"));        /* the neighbour's output */
    if (vout) {
        sc_spent(id, 0, pen.prev_txid);
        CHECK(k->n_breach == 0 && !k->on_chain && !h_said(&N[1], mark, "what=breach"));    /* the id as a txid, output 0 */
    }
    sc_spent(txid, vout, pen.prev_txid);
    CHECK(k->n_breach == 1 && !memcmp(k->breach[0], pen.prev_txid, 32));                   /* kills solo-is-output-zero */
    CHECK(k->on_chain && k->fund_seen && k->fund_kind == GZ_XD_SPEND_REVOKED && h_said(&N[1], mark, "what=breach"));
}

static void sc_body(const ct_world_t *w)
{
    gz_node_t *h = N[0].n;
    gz_sign_round_t *hr = &h->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    static gz_sign_round_t dead;
    const uint32_t m = w->seat - 1u, E = w->r->def.end_height;
    const uint32_t d = w->prm->depth[m], D = w->prm->D;
    const int node = (int)ZD_T.leaf_state[m];
    gz_outpoint_t fo;
    uint8_t txid[32], id[32], o1[1024], o2[1024];
    uint32_t vout = 99;
    uint64_t amount = 0;
    size_t n1, n2, s0;
    wconn_t *cn = sc_setup(w);
    if (!cn) return;
    memset(&dead, 0, sizeof dead);
    /* the member's place, from the tree's own bytes: the last tree transaction it signs, and its output there */
    CHECK(gz_tree_solo_channel(&ZD_T, m, txid, &vout, &amount) == 1 && vout == ZD_T.chan_vout[m]);
    CHECK(ZD_T.node[node].out_kind[vout] == GZ_OUT_CHANNEL && amount == ZD_T.node[node].out_amount[vout]);
    CHECK(amount == h->slots[gz_route_slot_by_scope(h, w->scope)].lobby.h.terms.channel_sat + 253u);
    CHECK(d >= 1 && E == ZD_SOLO_E);
    sc_id(txid, vout, id);
    memcpy(CT_ID, id, 32);
    memcpy(fo.txid, w->r->def.funding_txid, 32);
    fo.vout = w->r->def.funding_vout;
    {   /* gz_ct_of_tree on the tree's own bytes (the pure part of the terms) */
        gz_ct_t t;
        gz_tree_proposal_t p = *w->pr;
        gz_tree_params_t prm = *w->prm;
        int leaf, kick;
        uint8_t was;
        gz_ct_constants(&t);
        t.claim_delay = CT_D;   /* term 44 of the round's terms, as gz_ct_from_round hands it in */
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) == NULL && leaf == node && kick == -1);
        CHECK(t.leaf_form == GZ_TREE_LEAF_FORM_SOLO && t.vout == vout && t.n == d + 1u && t.capacity == amount &&
              t.path_seq1 == 1);
        p.has_leaf_form = 0;   /* the tree is a solo tree and the signed proposal does not say so */
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);     /* kills solo-form-unsigned */
        p = *w->pr;
        prm.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);     /* kills solo-form-params */
        prm = *w->prm;
        prm.depth[m]++;        /* a path of another length than the member's depth */
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);     /* kills solo-path-leaf-pair */
        prm = *w->prm;
        ZD_T.node[node].tx[42] ^= 2;   /* input 0's nSequence: not 1 */
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL && t.path_seq1 == 0);
        ZD_T.node[node].tx[42] ^= 2;
        was = ZD_T.chan_vout[m];
        ZD_T.chan_vout[m] = (uint8_t)(ZD_T.node[node].n_out - 1u);   /* the anchor: no channel output */
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);
        ZD_T.chan_vout[m] = GZ_TREE_MAX_OUTPUTS;                      /* out of range */
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);
        ZD_T.chan_vout[m] = was;
    }

    sc_hostile_place(w, &fo, txid, vout, (uint8_t)d);

    CHECK(ct_reserve(0, w, 0, &CT_C[0]) == 200 && ct_reserve(1, w, (uint8_t)d, &CT_C[1]) == 200);
    sc_hostile_seat(w, &fo);
    /* both open it; the member first, so that the host's open_channel finds it */
    CHECK(ct_open(1, w, &fo) == 200);
    s0 = NSENT;
    CHECK(ct_open(0, w, &fo) == 200);
    for (int n = 0; n <= 1; n++) {
        const chp_chan_t *k = ct_chan(n);
        const gz_pay_chan_t *pc;
        CHECK(k && k->active && k->ct.factory);
        if (!k || !k->active) return;
        /* its id and its output: this member's, not output 0 by habit */
        CHECK(!memcmp(k->channel_id, id, 32) && !memcmp(k->chan_txid, txid, 32) && k->chan_vout == vout);
        CHECK(k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO && k->ct.vout == vout);                /* kills solo-vout-zero */
        /* exit.md 4.4a, by hand: n = d + 1 and its dates */
        CHECK(k->ct.d == d && k->ct.n == d + 1u && k->ct.end_height == E && k->ct.path_seq1 == 1);
        CHECK(k->ct.force_by == E - 2u - (d + 1u) * 6u - 8u && k->ct.stop_credit == k->ct.force_by - 6u);
        CHECK(k->ct.stop_bound == E - 2u - (d + 1u) * 6u - 14u - 6u);
        CHECK(k->ct.min_expiry_delta == (d + 2u) * 6u + 2u + 14u && k->ct.fwd_delta == (D + 3u) * 6u + 2u + 8u + 144u);
        CHECK(k->funding_amount == amount && k->e.cfg.base.payout_reserve == 253);
        /* the engine spends this output, with the solo tree's nSequence on the member's commitment (CN-1b) */
        CHECK(!memcmp(k->e.cfg.base.funding_txid, txid, 32) && k->e.cfg.base.funding_vout == vout);   /* kills solo-commit-output-zero */
        CHECK(k->e.cfg.base.leaf_form == GZ_CH_LEAF_FORM_SOLO);                                 /* kills solo-commit-seq-pair */
        /* the bytes held are the last tree transaction's, and there is no kickoff: the signer's bind names none */
        CHECK(k->leaf_len == ZD_T.node[node].tx_len && !memcmp(k->leaf, ZD_T.node[node].tx, k->leaf_len));
        CHECK(k->kickoff_len == 0 && CT_SG[n].bound == 1 && CT_SG[n].kick == 0);               /* kills solo-bind-kickoff */
        /* the payment engine's view: its own n and dates, and an address the neighbour's channel does not have */
        pc = &N[n].n->chp->pay.cfg.ch[k - N[n].n->chp->ch];
        CHECK(pc->n == d + 1u && pc->host_force_by == k->ct.force_by && pc->design2 == 0);
        CHECK(pc->alias == sc_alias(txid, vout));                                              /* kills solo-alias-not-wired */
        SC[w->seat].alias[n] = pc->alias;
        /* the member watches its own output */
        if (n == 1) CHECK(sc_watched(k, txid, vout) && (vout == 0 || !sc_watched(k, id, 0)));  /* kills solo-watch-output-zero */
    }
    n1 = ct_sent(0, s0, 1024, o1, sizeof o1);
    CHECK(n1 > 0);
    sc_flush();
    sc_hostile_o1(w, o1, n1);
    s0 = NSENT;
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    n2 = ct_sent(1, s0, 1026, o2, sizeof o2);
    CHECK(n2 > 0 && !ct_chan(1)->e.p.failed);
    sc_flush();
    CHECK(CT_SG[0].signed_other == 0 && CT_SG[1].signed_other == 0);
    w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);
    for (int i = 0; i < 6; i++) w_turn();             /* funding_created, funding_signed, channel_ready */

    /* commitment 0 on both sides spends the member's own output of the shared transaction */
    for (int n = 0; n <= 1; n++) {
        const chp_chan_t *k = ct_chan(n);
        CHECK(!k->e.p.failed && k->e.p.own_n == 0 && k->e.p.other_n == 0);
        CHECK(CT_SG[n].signed_other == 1 && !memcmp(CT_SG[n].last.funding_txid, txid, 32) &&
              CT_SG[n].last.funding_vout == vout && CT_SG[n].last.funding_amount == amount);
        CHECK(CT_SG[n].last.leaf_form == GZ_CH_LEAF_FORM_SOLO && CT_SG[n].last.member_balance == 0);
        CHECK(gz_che_member_balance(&k->e) == 0);
        memcpy(SC[w->seat].view[n], k->view_id, sizeof k->view_id);
    }
    if (ct_chan(1)->e.p.own_n != 0 || ct_chan(0)->e.p.own_n != 0) return;
    CHECK(!memcmp(ct_chan(0)->snap.own_txid, ct_chan(1)->snap.other_txid, 32) &&
          !memcmp(ct_chan(1)->snap.own_txid, ct_chan(0)->snap.other_txid, 32));   /* the same two transactions */

    /* a payment the host offers and the member fails back (no balance may be held: S-B, S-C): each side's commitment
     * is revoked, so the member's journal holds penalties, and the record names the output they answer for */
    {
        chp_chan_t *k = ct_chan(1);
        uint8_t amt[8], hash[32], cltv[4], yes = 1;
        gz_record_t *s3;
        gz_bytes_t v = {NULL, 0};
        k->lv_sync = 1;
        k->e.cfg.gate_passed = 1;
        k->e.cfg.gate = ct_gate;
        gz_put_u64(amt, 200);
        memset(hash, 0x5c, 32);
        gz_put_u32(cltv, 1200);
        h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
        CHECK(w_cmd(0, 0x7e94, a, 5) == 200);
        for (int i = 0; i < 24; i++) w_turn();
        s3 = sc_s3(1);
        CHECK(s3 != NULL && k->file->n_entries > 0);
        if (s3) CHECK(gz_rec_find(s3->bytes, 28, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == vout);   /* kills solo-s3-output-unsaved */
        CHECK(!memcmp(k->file->funding_txid, txid, 32) && k->file->funding_vout == vout);     /* kills solo-open-file-zero */
        CHECK(gz_che_member_balance(&k->e) == 0 && !k->e.p.failed);
    }

    /* the journal: no kickoff saved, and terms that say the form and the index */
    for (int n = 0; n <= 1; n++) {
        gz_record_t *rec = NULL;
        gz_bytes_t v = {NULL, 0}, kv = {NULL, 0};
        size_t ob = ct_open_batch(n, &rec, &v);
        CHECK(rec && v.len == GZ_CT_RECORD && v.data[0] == 2 && v.data[30] == vout && v.data[31] == 0);
        if (rec) CHECK(rec[-1].type == 0x00050002u && gz_rec_find(rec[-1].bytes, 26, &kv) == 0);   /* kills solo-kickoff-saved */
        (void)ob;
    }

    /* both survive a restart, killed after every save from the opening's on: the same id, output, terms and address */
    for (int n = 0; n <= 1; n++) {
        gz_record_t *rec = NULL;
        gz_bytes_t v = {NULL, 0};
        size_t ob = ct_open_batch(n, &rec, &v);
        const chp_chan_t *live = ct_chan(n);
        chp_chan_t *k;
        int full = 0;
        for (size_t b = ob + 1; b <= N[n].n_batches; b++) {
            CHECK(ct_replay(n, b, &k) == GZ_OK && k != NULL);
            if (k) {
                CHECK(k->active && !memcmp(&k->ct, &live->ct, sizeof k->ct) && k->funding_amount == amount);   /* kills solo-load-output-zero */
                CHECK(!memcmp(k->channel_id, id, 32) && !memcmp(k->chan_txid, txid, 32) && k->chan_vout == vout);
                CHECK(!memcmp(k->e.cfg.base.funding_txid, txid, 32) && k->e.cfg.base.funding_vout == vout &&
                      k->e.cfg.base.leaf_form == GZ_CH_LEAF_FORM_SOLO);                         /* kills solo-load-place */
                CHECK(!memcmp(k->file->funding_txid, txid, 32) && k->file->funding_vout == vout);   /* kills solo-load-file-zero */
                CHECK(k->kickoff_len == 0);
                CHECK(N[SCRATCH].n->chp->pay.cfg.ch[k - N[SCRATCH].n->chp->ch].alias == sc_alias(txid, vout));
                if (n == 1) CHECK(sc_watched(k, txid, vout) && (vout == 0 || !sc_watched(k, id, 0)));   /* kills solo-start-watch-zero */
                full |= k->have_snap && k->snap.own_n == 0;
            }
            ct_replay_end();
        }
        CHECK(full);
        /* the same journal with the round held at the start: compared with the tree, and resumed */
        CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_OK && k != NULL);
        if (k) {
            gz_node_t *c = N[SCRATCH].n;
            gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
            const gz_ct_t was = k->ct;
            uint32_t bound;
            memcpy(r, &N[n].n->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], sizeof *r);
            CHECK(zd_start(c) == GZ_OK && zd_line("chan-resumed", "") && !zd_line("chan-terms-refused", ""));
            /* saved terms that name the neighbour's output, against the round's tree: not set up, nothing bound */
            k->active = 0;
            k->ct.vout ^= 1;
            bound = CT_SG[n].bound;
            CHECK(zd_start(c) == GZ_OK && zd_line("chan-terms-refused", "why=terms") && !zd_line("chan-resumed", ""));   /* kills solo-same-vout */
            CHECK(!k->active && CT_SG[n].bound == bound);
            k->ct = was;
        }
        ct_replay_end();
    }
    sc_hostile_saved(0, vout);
    sc_hostile_saved(1, vout);
    sc_breach(txid, id, vout);   /* last: the channel is on chain after it */
    memcpy(SC[w->seat].txid, txid, 32);
    memcpy(SC[w->seat].id, id, 32);
    SC[w->seat].vout = vout;
    SC[w->seat].done = 1;
    memcpy(hr, &dead, sizeof *hr);
}

/* Across the seats: members 2 and 3 are two outputs of one transaction, and nothing that names a channel is shared. */
static void sc_across(void)
{
    CHECK(SC[1].done && SC[2].done && SC[3].done);
    if (!SC[1].done || !SC[2].done || !SC[3].done) return;
    CHECK(!memcmp(SC[2].txid, SC[3].txid, 32) && memcmp(SC[1].txid, SC[2].txid, 32) != 0);
    CHECK(SC[2].vout == 0 && SC[3].vout == 1 && SC[1].vout == 0);
    /* two ids, which share the 8 bytes that were the address and the name */
    CHECK(memcmp(SC[2].id, SC[3].id, 32) != 0 && !memcmp(SC[2].id, SC[3].id, 8));
    for (int n = 0; n <= 1; n++) {
        CHECK(SC[2].alias[n] != SC[3].alias[n]);                               /* two addresses */
        CHECK(SC[2].alias[n] != gz_get_u64(SC[2].id) && SC[3].alias[n] != gz_get_u64(SC[3].id));
        CHECK(SC[2].view[n][0] && strcmp(SC[2].view[n], SC[3].view[n]) != 0);   /* kills solo-name-id-prefix */
    }
    CHECK(SC[2].alias[0] == SC[2].alias[1] && SC[3].alias[0] == SC[3].alias[1]);   /* both sides: the same address */
}

/* The build every program links: a solo-tree factory gives a channel no terms, on either side, so none opens and
 * nothing is bound, signed or saved for it. */
static void sc_locked(const ct_world_t *w)
{
    gz_outpoint_t fo;
    uint8_t txid[32], id[32];
    uint32_t vout = 0;
    uint64_t amount = 0;
    if (!sc_setup(w)) return;
    CHECK(gz_tree_solo_channel(&ZD_T, w->seat - 1u, txid, &vout, &amount) == 1);
    sc_id(txid, vout, id);
    memcpy(CT_ID, id, 32);
    memcpy(fo.txid, w->r->def.funding_txid, 32);
    fo.vout = w->r->def.funding_vout;
    CHECK(ct_reserve(0, w, 0, &CT_C[0]) == 200 && ct_reserve(1, w, w->prm->depth[w->seat - 1u], &CT_C[1]) == 200);
    for (int n = 0; n <= 1; n++) {
        ct_refused_open(n, w, &fo, "why=solo_not_loaded");                     /* kills solo-switch-open */
        CHECK(CT_SG[n].bound == 0 && CT_SG[n].signed_other == 0);
    }
    memset(&N[0].n->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], 0, sizeof(gz_sign_round_t));
}

static void test_chan_solo(void)
{
    sc_pure();
    memset(SC, 0, sizeof SC);
    ZD_SOLO = 1;
    CT_BODY = SC_ON ? sc_body : sc_locked;
    for (uint32_t seat = 1; seat <= 3; seat++) zd_gate_at(seat);
    CT_BODY = NULL;
    ZD_SOLO = 0;
    if (SC_ON) sc_across();
}

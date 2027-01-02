/* The solo tree's channel in the node (spec/channel.md CN-1a, CN-1b, CN-6; spec/exit.md 4.4a; core/node/chanterms.c,
 * chanpart.c; D-solo4b-26). Included by test_node_lobby.c, over chan_terms.h's world: a host and a member, whole
 * nodes on one round whose proposal is a real solo tree (zd_solo_propose), the member at each of the three seats.
 * With three members, member 1's channel is output 0 of the root and members 2 and 3 share one last tree transaction,
 * as its outputs 0 and 1: two channels under one transaction.
 *
 * Two builds run it. test_node_solo (ctest hostile_solo_channel) links the test library with the solo rebuild switched
 * on (GZ_CT_SOLO = 1) and runs sc_body. test_node_lobby (ctest node_solo_locked) links the library every program
 * links and runs sc_locked: a solo-tree factory gives a channel no terms, so none opens (the order rule,
 * docs/design-2026-12/SOLO-TREE.md 6). The pure part (sc_pure) runs in both.
 *
 * Hostile cases, HH-44 (docs/design-2026-12/THREAT-MODEL-2.md 5.2), each with what the side attacked holds afterwards:
 * sc_hostile_place (a: a reservation or an opening that names another output), sc_hostile_seat (b: the host's
 * reservation at the neighbour's seat), sc_hostile_o1 (c: the host's open_channel renamed), sc_hostile_saved (d: a
 * journal that names another output), sc_breach (e: a revoked commitment reported on another output),
 * sc_watch_words and sc_exit_memory (f: the chain view's words about the neighbour's output; h: a dead attempt at
 * output 1), sc_claim (g: the locked watcher's claim), sc_recovery (i: the host's recovery, both channels in one node). */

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

/* A reservation, then an opening, that names another output than the member's own (HH-44a). */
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

/* The host's own reservation, of the right id, moved to the neighbour's seat: that member's output is another (HH-44b). */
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

/* The host's open_channel with its channel renamed (field 2), given to the member (HH-44c): no answer, nothing signed. */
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
        CHECK(ct_sent(1, s0, 1026, bad, sizeof bad) == 0);                      /* kills solo-find-prefix */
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

/* A journal that names another output than the factory gives (HH-44d): the saved terms' index, then the
 * penalties' own. The channel is not set up, or the journal is refused; never watched or answered on output 0. */
static void sc_hostile_saved(int n, uint32_t vout)
{
    gz_record_t *rec = NULL, *s3;
    gz_bytes_t v = {NULL, 0};
    chp_chan_t *k;
    uint8_t *b;
    size_t ob = ct_open_batch(n, &rec, &v);
    if (!rec || v.len != GZ_CT_RECORD) return;
    b = (uint8_t *)(uintptr_t)v.data;
    /* the neighbour's index: another transaction by the id. The member's penalties name their output, so its journal
     * is damage; the host's holds none, and the signer's bind says it is not this channel's: loaded, not set up */
    b[30] ^= 1;
    {
        const gz_status_t st = ct_replay(n, N[n].n_batches, &k);
        if (n == 1) CHECK(st == GZ_ERR_CORRUPT);
        else CHECK(st == GZ_OK && k && !k->active && h_said(&N[SCRATCH], 0, "chan-bind-refused"));   /* kills solo-bind-other-tx */
    }
    ct_replay_end();
    b[30] ^= 1;
    /* saved as a leaf pair's (version 1, no index) with no kickoff: corrupt */
    b[0] = 1;
    b[30] = 0;
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);              /* kills solo-load-kickoff-form */
    ct_replay_end();
    b[30] = (uint8_t)vout;
    /* terms of a version above this build's: a later program's journal, said so, not damage */
    b[0] = 3;
    CHECK(gz_chp_version_scan(N[n].n, rec) == GZ_ERR_VERSION && N[n].n->chp->ver_type == rec->type &&
          N[n].n->chp->ver_field == 4);                                      /* kills solo-terms-newer */
    N[n].n->chp->ver_have = 0;
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_VERSION);
    ct_replay_end();
    b[0] = 2;
    {   /* the terms gone from the opening's batch: nothing says which output the channel is, so it is not loaded as an
         * older build's and watched at an output that is not there; and a channel_open that names neither a kickoff
         * nor a factory's funding output */
        gz_record_t *open = rec - 1, gone = *rec;
        h_batch_t *bt = NULL;
        size_t after, len = open->bytes.len;
        for (size_t i = 0; i < N[n].n_batches; i++)
            if (rec > N[n].batches[i].recs && rec < N[n].batches[i].recs + N[n].batches[i].n) bt = &N[n].batches[i];
        CHECK(bt != NULL);
        if (!bt) return;
        {   /* a kickoff field with no bytes in it: not the absence a solo channel's record has */
            static uint8_t e[4096];
            gz_bytes_t f = {NULL, 0};
            size_t at = 0;
            CHECK(len + 8 < sizeof e);
            for (uint64_t t = 1; t <= 35; t++) {
                if (t == 26) CHECK(gz_rec_find(open->bytes, 26, &f) == 0 && gz_rec_put(e, sizeof e, &at, 26, e, 0) == GZ_OK);
                else if (gz_rec_find(open->bytes, t, &f) == 1) CHECK(gz_rec_put(e, sizeof e, &at, t, f.data, f.len) == GZ_OK);
            }
            CHECK(at == len + 2);
            CHECK(ct_start_with(n, open, e, at) == GZ_ERR_CORRUPT);          /* kills solo-kickoff-empty */
        }
        after = (size_t)(bt->recs + bt->n - rec) - 1;
        memmove(rec, rec + 1, after * sizeof *rec);
        bt->n--;
        CHECK(ct_replay(n, ob + 1, &k) == GZ_ERR_CORRUPT);                   /* kills solo-load-no-terms */
        ct_replay_end();
        CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);
        ct_replay_end();
        static uint8_t no[4096];
        const gz_bytes_t whole = open->bytes;
        open->bytes.len = ct_without(open, 30, no, sizeof no);
        open->bytes.data = no;
        CHECK(len == open->bytes.len + 38);
        CHECK(ct_replay(n, ob + 1, &k) == GZ_ERR_CORRUPT);                   /* kills solo-open-no-factory */
        ct_replay_end();
        open->bytes = whole;
        memmove(rec + 1, rec, after * sizeof *rec);
        *rec = gone;
        bt->n++;
    }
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

/* The chain view's word on an outpoint, given to the member: `spender` NULL when it names none. */
static void sc_word(gz_chain_kind_t kind, const uint8_t txid[32], uint32_t vout, const uint8_t *spender)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    memcpy(ev.u.chain.outpoint.txid, txid, 32);
    ev.u.chain.outpoint.vout = vout;
    if (spender) memcpy(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = kind == GZ_CHAIN_OUTPOINT_SPENT;
    CHECK(w_event(1, &ev) == GZ_OK);
}

static void sc_spent(const uint8_t txid[32], uint32_t vout, const uint8_t spender[32])
{
    sc_word(GZ_CHAIN_OUTPOINT_SPENT, txid, vout, spender);
    w_run(500, 100);
}

/* The same, as deep as a spend is final. */
static void sc_deep(const uint8_t txid[32], uint32_t vout, const uint8_t spender[32])
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, txid, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = CHP_BURY;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(500, 100);
}

/* The node gives a report to an engine only for an outpoint it asked for (core/node/watches.c). The member's channel
 * part hears of the neighbour's output too, as in a node that has another watch on that transaction: without this no
 * word about it would reach the lines under test. */
static void sc_hears(const uint8_t txid[32], uint32_t vout)
{
    gz_action_t a = {.kind = GZ_ACTION_WATCH_OUTPOINT};
    gz_chain_event_t ce;
    memcpy(a.u.watch_outpoint.outpoint.txid, txid, 32);
    a.u.watch_outpoint.outpoint.vout = vout;
    a.u.watch_outpoint.depth = 1;
    CHECK(gz_watch_note(N[1].n, &a, ENG_CHAN) == 1);
    memset(&ce, 0, sizeof ce);
    ce.kind = GZ_CHAIN_OUTPOINT_SPENT;
    ce.outpoint = a.u.watch_outpoint.outpoint;
    CHECK((gz_watch_mask(N[1].n, &ce) & (1u << ENG_CHAN)) != 0);
}

/* 1 when the member's engine holds every credit back, as it is told at a tip (channel_engine.h, hold). */
static int sc_held(void)
{
    w_tip(1, 1000);
    return (ct_chan(1)->e.env.hold & GZ_CHE_HOLD_RELEASE) != 0;
}

/* 7.3 rule 3 at the channel's own output (HH-44f): the chain view's answer arms the watch, its "put off" and "failed" take
 * that back, and what it says of the neighbour's output, or of output 0 of the id, is nothing to this channel. */
static void sc_watch_words(const uint8_t txid[32], const uint8_t id[32], uint32_t vout)
{
    static const gz_chain_kind_t NO[2] = {GZ_CHAIN_WATCH_PENDING, GZ_CHAIN_WATCH_FAILED};
    chp_chan_t *k = ct_chan(1);
    sc_hears(txid, vout ^ 1u);
    if (vout) sc_hears(id, 0);
    CHECK(!k->lv_sync && sc_held());                                         /* not answered in this run: no credit */
    sc_word(GZ_CHAIN_WATCH_SYNCED, txid, vout ^ 1u, NULL);
    if (vout) sc_word(GZ_CHAIN_WATCH_SYNCED, id, 0, NULL);
    CHECK(!k->lv_sync && sc_held());
    sc_word(GZ_CHAIN_WATCH_SYNCED, txid, vout, NULL);
    CHECK(k->lv_sync == 1);                                                  /* kills solo-word-output-zero */
    CHECK(!sc_held());                                                       /* kills solo-armed-output-zero */
    for (int i = 0; i < 2; i++) {
        sc_word(NO[i], txid, vout ^ 1u, NULL);
        if (vout) sc_word(NO[i], id, 0, NULL);
        CHECK(k->lv_sync == 1 && !sc_held());                                /* kills solo-word-any-output */
        sc_word(NO[i], txid, vout, NULL);
        CHECK(!k->lv_sync && sc_held());                                     /* kills solo-word-output-zero */
        sc_word(GZ_CHAIN_WATCH_SYNCED, txid, vout, NULL);
        CHECK(k->lv_sync == 1 && !sc_held());
    }
}

/* What needs the member's exit memory: its own payout known by the output it spends (7.2 rule 5), and an attempt
 * whose channel can never exist let go by that channel's output (d2-open.md 6.4; HH-44h). */
static void sc_exit_memory(const ct_world_t *w, const uint8_t txid[32], const uint8_t id[32], uint32_t vout)
{
    gz_node_t *c = N[1].n;
    chp_chan_t *k = ct_chan(1);
    void *mem = calloc(1, gz_node_exit_size());
    static gz_xe_held_t h;
    chp_idx_t *x = NULL;
    gz_xe_t *xe;
    uint8_t P[32], Z[32];
    if (!mem) abort();
    memset(P, 0x70, 32);
    memset(Z, 0x7a, 32);
    N[1].cfg.exit_mem = c->cfg.exit_mem = mem;
    N[1].cfg.exit_mem_size = c->cfg.exit_mem_size = gz_node_exit_size();
    CHECK(gz_xs_init(c) == GZ_OK && gz_xs_on(c) && c->xs_att_cap == XS_ATTEMPTS && !gz_xs_find(c, w->scope));

    /* the payout held spends the channel's own output, then the neighbour's, then none is held of that output */
    c->xs_used[0] = 1;
    xe = (gz_xe_t *)c->xs_mem;
    memset(xe, 0, sizeof *xe);
    memcpy(xe->scope, w->scope, 32);
    xe->have_held = 1;
    xe->held.n = 1;
    memcpy(xe->held.p[0].txid, P, 32);
    for (int i = 0; i < 2; i++) {
        memcpy(xe->held.p[0].spent.txid, txid, 32);
        xe->held.p[0].spent.vout = i ? vout ^ 1u : vout;
        sc_word(GZ_CHAIN_OUTPOINT_SPENT, txid, vout, P);
        CHECK(k->lv.sp == (i ? GZ_LV_SP_OTHER : GZ_LV_SP_PAYOUT) && !memcmp(k->lv.sp_txid, P, 32));   /* kills solo-payout-output-zero, solo-payout-any-output */
        CHECK(k->n_breach == 0 && k->on_chain && sc_held());
        /* unspent again: only of this output, and only its own spender */
        sc_word(GZ_CHAIN_OUTPOINT_UNSPENT, txid, vout ^ 1u, P);
        if (vout) sc_word(GZ_CHAIN_OUTPOINT_UNSPENT, id, 0, P);
        sc_word(GZ_CHAIN_OUTPOINT_UNSPENT, txid, vout, Z);
        CHECK(k->lv.sp != GZ_LV_SP_NONE);                                    /* kills solo-unspent-any-output */
        sc_word(GZ_CHAIN_OUTPOINT_UNSPENT, txid, vout, P);
        CHECK(k->lv.sp == GZ_LV_SP_NONE && k->on_chain && sc_held());        /* kills solo-unspent-output-zero; no credit after it all the same */
    }
    c->xs_used[0] = 0;
    k->on_chain = 0;   /* the mark of a spend once seen stands for good: put back by hand for the cases after this one */

    /* one place for an attempt: taken by one whose channel can still exist, given up once its reservation is retired */
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (c->chp->idx[i].used && !memcmp(c->chp->idx[i].channel_id, id, 32)) x = &c->chp->idx[i];
    CHECK(x && x->state == 2u);
    for (int own = 0; x && own <= 1; own++) {
        const uint8_t was = x->state;
        CHECK(gz_xs_init(c) == GZ_OK);
        c->xs_att_cap = 1;
        memset(&h, 0, sizeof h);
        memcpy(h.scope, w->scope, 32);
        memset(h.funding.txid, 0x21, 32);
        h.n = 1;
        h.p[0].kind = GZ_PAYOUT_CHANNEL;
        memcpy(h.p[0].spent.txid, txid, 32);
        h.p[0].spent.vout = own ? vout : vout ^ 1u;
        CHECK(gz_xs_hold_attempt(c, &h) == 1);
        memset(h.funding.txid, 0x22, 32);
        CHECK(gz_xs_hold_attempt(c, &h) == 0);                               /* it can still be needed: kept */
        x->state = 3u;
        /* the neighbour's attempt is not this one's: it is kept; this one's own is over at any index */
        CHECK(gz_xs_hold_attempt(c, &h) == own);                             /* kills solo-over-output-zero, solo-over-txid-alone */
        x->state = was;
    }
    N[1].cfg.exit_mem = c->cfg.exit_mem = NULL;
    N[1].cfg.exit_mem_size = c->cfg.exit_mem_size = 0;
    CHECK(gz_xs_init(c) == GZ_OK && !gz_xs_on(c));
    free(mem);
}

/* The locked watcher's claims (channel.md 10.3a; GZ_CMD_CHAN_LOCKED_CLAIMS) name a channel by its output. One that
 * names the neighbour's, for a penalty of this channel, is given to no one (HH-44g). *pen: the penalty the claim is for. */
static void sc_claim(const uint8_t txid[32], uint32_t vout, gz_chw_pen_t *pen)
{
    chp_chan_t *k = ct_chan(1);
    uint8_t enc[GZ_CHPF_CLAIM_LEN];
    gz_chpf_claim_t cl;
    size_t m;
    h_arg_t a[1] = {{12, enc, sizeof enc}};
    CHECK(k->file->n_entries > 0 && k->file->e[0].count > 0);
    *pen = k->file->pen[k->file->e[0].first];
    memset(&cl, 0, sizeof cl);
    cl.kind = GZ_CHPF_CLAIM_BREACH;
    memcpy(cl.funding_txid, txid, 32);
    cl.funding_vout = vout ^ 1u;
    cl.n = k->file->e[0].n;
    memcpy(cl.spender, pen->prev_txid, 32);
    memcpy(cl.penalty_txid, pen->txid, 32);
    cl.written_while_locked = 1;
    gz_chpf_claim_encode(&cl, enc);
    m = h_mark(&N[1]);
    CHECK(w_cmd(1, GZ_CMD_CHAN_LOCKED_CLAIMS, a, 1) == 200);
    CHECK(h_said(&N[1], m, "chan-lwclaim-refused why=unknown_channel") && k->n_lwc == 0);   /* kills solo-claim-any-output */
    cl.funding_vout = vout;
    gz_chpf_claim_encode(&cl, enc);
    m = h_mark(&N[1]);
    CHECK(w_cmd(1, GZ_CMD_CHAN_LOCKED_CLAIMS, a, 1) == 200);
    CHECK(h_said(&N[1], m, "chan-lwclaim-recorded") && k->n_lwc == 1 && !k->lwc[0].checked);   /* kills solo-claim-output-zero */
}

/* A breach on record, one of its penalties confirmed (`rung`), and the chain's word on the two outputs of the transaction
 * (channel.md 10.3b rules 2 and 7): the neighbour's output spent for good ends nothing here, and the neighbour's output
 * unspent again sends nothing again; the channel's own output does both. */
static void sc_breach_stands(chp_chan_t *k, const uint8_t txid[32], uint32_t vout, const gz_chw_pen_t *rung)
{
    static const uint8_t other[32] = {0x77};
    const uint32_t retry = k->n_retry;
    uint32_t rest = 0;
    size_t mark;
    for (uint32_t i = 0; i < k->n_retry; i++) rest += k->retry[i].conf != 0;
    CHECK(rest == 1 && retry >= 1);                                                        /* the rung rests on its confirmation */
    mark = h_mark(&N[1]);
    sc_deep(txid, vout ^ 1u, other);
    CHECK(k->n_breach == 1 && k->n_retry == retry && !h_said(&N[1], mark, "chan-breach-dropped"));   /* kills solo-final-any-output */
    sc_word(GZ_CHAIN_OUTPOINT_UNSPENT, txid, vout ^ 1u, other);
    CHECK(!h_said(&N[1], mark, "chan-penalty-unspent"));                                   /* kills solo-again-any-output */
    mark = h_mark(&N[1]);
    w_tip(1, 1002);
    CHECK(h_count(&N[1], mark, GZ_ACTION_BROADCAST) == retry - 1u);                        /* the rung still rests */
    mark = h_mark(&N[1]);
    sc_word(GZ_CHAIN_OUTPOINT_UNSPENT, txid, vout, rung->prev_txid);
    CHECK(h_said(&N[1], mark, "chan-penalty-unspent") && k->n_breach == 1);                /* kills solo-again-output-zero */
    mark = h_mark(&N[1]);
    w_tip(1, 1003);
    CHECK(h_count(&N[1], mark, GZ_ACTION_BROADCAST) == retry);
    mark = h_mark(&N[1]);
    sc_deep(txid, vout, other);
    CHECK(k->n_breach == 0 && k->n_retry == 0 && h_said(&N[1], mark, "chan-breach-dropped"));   /* kills solo-final-output-zero */
}

/* D-solo4b-26, the fault itself (HH-44e): the host's revoked commitment spends the member's channel output. Reported on the
 * neighbour's output of the same transaction, or on output 0 of the transaction the id alone would name, it is not
 * this channel's and nothing is answered; reported on the channel's own output it is a breach, recorded and
 * answered with the penalties of the member's file. */
static void sc_breach(const uint8_t txid[32], const uint8_t id[32], uint32_t vout)
{
    static gz_ch_penalty_signed_t pen;
    static gz_chw_pen_t claimed;
    chp_chan_t *k = ct_chan(1);
    gz_record_t *s3 = sc_s3(1);
    gz_bytes_t v = {NULL, 0};
    size_t mark;
    CHECK(k && s3 && gz_rec_find(s3->bytes, 10, &v) == 1 && v.len >= sizeof pen);
    if (!k || !s3 || v.len < sizeof pen) return;
    memcpy(&pen, v.data, sizeof pen);   /* its first rung spends the revoked commitment: the trigger */
    sc_claim(txid, vout, &claimed);
    CHECK(!memcmp(claimed.prev_txid, pen.prev_txid, 32));
    mark = h_mark(&N[1]);
    sc_spent(txid, vout ^ 1u, pen.prev_txid);
    CHECK(k->n_breach == 0 && !k->on_chain && !h_said(&N[1], mark, "what=breach"));        /* the neighbour's output */
    CHECK(k->lv.sp == GZ_LV_SP_NONE);                                                      /* kills solo-is-any-output */
    if (vout) {
        sc_spent(id, 0, pen.prev_txid);
        CHECK(k->n_breach == 0 && !k->on_chain && !h_said(&N[1], mark, "what=breach"));    /* the id as a txid, output 0 */
        CHECK(k->lv.sp == GZ_LV_SP_NONE);
    }
    sc_spent(txid, vout, pen.prev_txid);
    CHECK(k->n_breach == 1 && !memcmp(k->breach[0], pen.prev_txid, 32));                   /* kills solo-is-output-zero */
    CHECK(k->on_chain && k->fund_seen && k->fund_kind == GZ_XD_SPEND_REVOKED && h_said(&N[1], mark, "what=breach"));
    CHECK(h_count(&N[1], mark, GZ_ACTION_BROADCAST) > 0 && k->n_retry > 0);                /* its penalties go out */
    mark = h_mark(&N[1]);
    w_tip(1, 1001);
    CHECK(h_count(&N[1], mark, GZ_ACTION_BROADCAST) == k->n_retry && h_said(&N[1], mark, "chan-penalty-again"));   /* and again at every tip */
    {   /* killed there: the breach is taken up again from the journal, by the channel's own output */
        const uint32_t retry = k->n_retry;
        chp_chan_t *r;
        CHECK(ct_replay(1, N[1].n_batches, &r) == GZ_OK && r && r->n_breach == 1);
        CHECK(h_said(&N[SCRATCH], 0, "chan-breach-resumed") && !h_said(&N[SCRATCH], 0, "chan-breach-lost"));   /* kills solo-resume-output-zero */
        CHECK(r && r->n_retry == retry && r->n_lwc == 1);
        ct_replay_end();
    }
    /* the chain shows the claim's own penalty: checked against the entry of this channel's output */
    mark = h_mark(&N[1]);
    sc_spent(claimed.prev_txid, claimed.prev_vout, claimed.txid);
    CHECK(h_said(&N[1], mark, "chan-lwclaim-checked") && k->lwc[0].checked);               /* kills solo-claim-checked-zero */
    sc_breach_stands(k, txid, vout, &claimed);
}

/* HH-44i: the host's recovery (core/node/recslot.c) names a channel by its member's key and its output, and publishes the commitment it
 * is given. One host node holds both channels of the transaction, the neighbour's put in by hand as a copy at the other
 * output under its own key: each member's seat gets its own channel's commitments, the one published spends that
 * member's own output, a seat's output is never paid out by the other's signature, and a stop stops that channel alone. */
static void sc_recovery(const ct_world_t *w, const uint8_t txid[32], uint32_t vout)
{
    static const char *const LABEL[2] = {"solo recovery own output", "solo recovery neighbour output"};
    static gz_xhr_chan_t d;
    static gz_chhp_t hp;
    static gz_chhp_scratch_t hw;
    static uint8_t tx[GZ_CHHP_MAX_TX];
    chp_chan_t *k = NULL, *at[2];
    uint8_t script[2][34], key[2][33];
    gz_outpoint_t op[2];
    gz_node_t *c;
    CHECK(ct_replay(0, N[0].n_batches, &k) == GZ_OK && k && k->active);
    if (!k || !k->active) { ct_replay_end(); return; }
    c = N[SCRATCH].n;
    at[0] = k;
    at[1] = NULL;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !at[1]; i++)
        if (!c->chp->ch[i].used) at[1] = &c->chp->ch[i];
    CHECK(at[1] != NULL);
    if (!at[1]) { ct_replay_end(); return; }
    *at[1] = *k;
    at[1]->peer.key[9] ^= 1;
    at[1]->other_factory[9] ^= 1;
    at[1]->chan_vout = at[1]->ct.vout = (uint8_t)(vout ^ 1u);
    sc_id(txid, vout ^ 1u, at[1]->channel_id);
    at[1]->e.cfg.base.funding_vout = at[1]->e.p.own_state.funding_vout = at[1]->e.p.other_state.funding_vout = vout ^ 1u;
    for (int i = 0; i < 2; i++) {
        memcpy(key[i], at[i]->other_factory, 33);
        memcpy(op[i].txid, txid, 32);               /* what the plan names for this seat */
        op[i].vout = vout ^ (uint32_t)i;
        ct_rec_name(at[i]);
        ct_rec_sign(at[i], LABEL[i], script[i]);
    }
    CHECK(memcmp(at[0]->e.p.own_txid, at[1]->e.p.own_txid, 32) != 0);
    for (int i = 0; i < 2; i++) {
        CHECK(gz_chp_rec_read(c, w->scope, key[i], &op[i], script[i], &hp, &hw, &d, tx, sizeof tx) == 1 && d.present && d.len > 43);
        CHECK(!memcmp(d.own_txid, at[i]->e.p.own_txid, 32) && d.n_theirs >= 1 &&
              !memcmp(d.theirs[0].txid, at[i]->e.p.other_txid, 32));
        /* version, marker and flag, one input: its outpoint, the index little-endian */
        CHECK(tx[6] == 1 && !memcmp(tx + 7, txid, 32) && tx[39] == (vout ^ (uint32_t)i) && !tx[40] && !tx[41] && !tx[42]);
        CHECK(gz_chp_rec_read(c, w->scope, key[i], &op[i], script[1 - i], &hp, &hw, &d, tx, sizeof tx) == 1 && !d.present);
        /* this member at the neighbour's output of the same transaction: no channel, neither read nor stopped */
        CHECK(gz_chp_rec_read(c, w->scope, key[i], &op[1 - i], script[i], &hp, &hw, &d, tx, sizeof tx) == 0);   /* kills rec-chan-any-vout */
        CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, w->scope, key[i], &op[1 - i], &N[SCRATCH].list));
        CHECK(!at[0]->e.p.stopped && !at[1]->e.p.stopped);
    }
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, w->scope, key[1], &op[1], &N[SCRATCH].list));
    CHECK(at[1]->e.p.stopped && !at[0]->e.p.stopped);
    CHECK(gz_chp_rec_read(c, w->scope, key[0], &op[0], script[0], &hp, &hw, &d, tx, sizeof tx) == 1 && !d.stopped);
    ct_replay_end();
}

/* The proposal both rounds hold, encoded again from the world's (w->pr), as op_next does. */
static void sc_encode(const ct_world_t *w)
{
    for (int n = 0; n <= 1; n++) {
        gz_sign_round_t *r = op_round(n);
        gz_rmsg_wr_t wr;
        uint8_t sig[64];
        size_t h = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, w->scope), k;
        k = h ? gz_rmsg_propose_encode(w->in, r->proposal + h, sizeof r->proposal - h) : 0;
        CHECK(h > 0 && k > 0);
        memset(sig, 0x14, 64);
        gz_rmsg_wr_init(&wr, r->proposal + h + k, sizeof r->proposal - h - k);
        gz_rmsg_put(&wr, GZ_RMSG_SIG_TYPE, sig, 64);
        CHECK(gz_rmsg_wr_ok(&wr));
        r->proposal_len = (uint32_t)(h + k + wr.n);
    }
}

/* A test command names a channel by its id or the id's first bytes. Two channels of one solo transaction share 30 of
 * them, so a name that fits both is no channel's: never the first by chance. */
static void sc_cmd_name(const uint8_t id[32])
{
    chp_t *p = N[1].n->chp;
    chp_chan_t *k = ct_chan(1), *two = NULL;
    h_arg_t a[1] = {{12, id, 32}};
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !two; i++)
        if (!p->ch[i].used) two = &p->ch[i];
    CHECK(two != NULL);
    if (!two) return;
    a[0].len = 30;
    CHECK(w_cmd(1, 0x7e93, a, 1) == 200);
    two->used = 1;                                                           /* the neighbour's, its id alone */
    memcpy(two->channel_id, k->channel_id, 32);
    two->channel_id[31] ^= 1;
    CHECK(w_cmd(1, 0x7e93, a, 1) != 200);                             /* kills solo-cmd-first */
    a[0].len = 32;
    CHECK(w_cmd(1, 0x7e93, a, 1) == 200);
    memset(two, 0, sizeof *two);
}

/* An in-round opening (messages.md 14.2) on a solo-tree round: the host names the member's own output, both sides
 * open at it, the member watches it, and a failed opening lets go of that watch. The member's reservation is given
 * by the test: its own R3 finds only a leaf pair's leaf so far (D-solochan-5; piece P5). */
static int SC_FAIL;
static void sc_in_round(const ct_world_t *w)
{
    const uint32_t m = w->seat - 1u;
    uint8_t txid[32], id[32], o1[1024];
    uint32_t vout = 99;
    uint64_t amount = 0;
    size_t s0, n1;
    op_rounds(w);
    CHECK(gz_tree_solo_channel(&ZD_T, m, txid, &vout, &amount) == 1);
    sc_id(txid, vout, id);
    memcpy(CT_ID, id, 32);
    CHECK(ct_reserve(1, w, w->prm->depth[m], &CT_C[1]) == 200 && op_idx(1) && op_idx(1)->state == 1);
    s0 = NSENT;
    op_start();
    CHECK(op_idx(0) && op_idx(0)->pos == w->seat);                           /* kills solo-leaf-id-zero */
    CHECK(ct_chan(0) && ct_chan(0)->opening && ct_chan(0)->chan_vout == vout && !memcmp(ct_chan(0)->chan_txid, txid, 32));
    if (!op_idx(0) || !ct_chan(0)) return;
    CHECK(ct_chan(0)->file->funding_vout == vout && !memcmp(ct_chan(0)->file->funding_txid, txid, 32));   /* kills solo-round-file-zero */
    n1 = op_o1(s0, o1);
    CHECK(n1 > 0);
    if (!SC_FAIL) {
        for (int i = 0; i < 8; i++) w_turn();
        for (int n = 0; n <= 1; n++) {
            const chp_chan_t *k = ct_chan(n);
            CHECK(k && k->active && k->in_round && !k->opening && !k->e.p.failed);
            if (!k) return;
            CHECK(k->e.p.own_n == 0 && k->e.p.other_n == 0 && k->ct.vout == vout && k->funding_amount == amount);
            CHECK(!memcmp(CT_SG[n].last.funding_txid, txid, 32) && CT_SG[n].last.funding_vout == vout);
        }
        return;
    }
    op_flush();
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    CHECK(ct_chan(1) && ct_chan(1)->opening);
    if (!ct_chan(1)) return;
    CHECK(sc_watched(ct_chan(1), txid, vout) && (vout == 0 || !sc_watched(ct_chan(1), id, 0)));   /* kills solo-round-watch-zero */
    {
        const size_t mark = h_mark(&N[1]);
        int gone = 0;
        w_peer(1, &CT_LINK[1], 0, 1, 0, 0);
        CHECK(!ct_chan(1) && op_idx(1)->state == 3);
        for (size_t i = mark; i < N[1].n_log; i++) {
            const gz_action_t *a = &N[1].log[i].a;
            gone += a->kind == GZ_ACTION_UNWATCH && !a->u.unwatch.is_tx && a->u.unwatch.what.vout == vout &&
                    !memcmp(a->u.unwatch.what.txid, txid, 32);
        }
        CHECK(gone == 1);                                                    /* kills solo-round-unwatch-zero */
    }
}

static void sc_body(const ct_world_t *w)
{
    gz_node_t *h = N[0].n;
    gz_sign_round_t *hr = &h->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    static gz_sign_round_t dead;
    const uint32_t m = w->seat - 1u, E = w->r->def.end_height;
    const uint32_t d = w->prm->depth[m], D = w->prm->D;
    const int node = (int)ZD_T.leaf_state[m];
    const uint64_t reserve = CT_BEFORE_JOIN ? 2337u : 0u;
    gz_outpoint_t fo;
    uint8_t txid[32], id[32], o1[1024], o2[1024];
    uint32_t vout = 99;
    uint64_t amount = 0;
    size_t n1, n2, s0, m0;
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
    {   /* step 1's records (terms.md 4.2b): a delay a solo tree does not have, whose tree would be the same */
        const uint32_t was = w->pr->lstock_delay;
        w->pr->lstock_delay = was + 1u;
        sc_encode(w);
        for (int n = 0; n <= 1; n++) ct_refused_open(n, w, &fo, "why=tree");   /* kills solo-records-skipped */
        w->pr->lstock_delay = was;
        sc_encode(w);
    }
    /* both open it; the member first, so that the host's open_channel finds it */
    m0 = h_mark(&N[1]);
    CHECK(ct_open(1, w, &fo) == 200);
    {   /* what the test build says of it: the output, not the id as a transaction */
        char want[100];
        size_t at = (size_t)snprintf(want, sizeof want, " funding=");
        for (int i = 31; i >= 0; i--) at += (size_t)snprintf(want + at, sizeof want - at, "%02x", txid[i]);
        (void)snprintf(want + at, sizeof want - at, ":%u ", vout);
        CHECK(h_said(&N[1], m0, want));                                      /* kills solo-said-output-zero */
    }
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
        /* the seat's host reserve (terms.md 4.2a) is carried as in a leaf pair: a join cannot know the tree's form */
        CHECK(k->ct.host_reserve == reserve && k->e.cfg.host_reserve == reserve);              /* Kills hostres-solo-dropped */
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
    if (reserve) CHECK(ct_grind(&ct_chan(1)->ct) == reserve);   /* HH-41a over a solo tree: the line, to the satoshi */
    /* exit.md 6.4a: what the walk at E may bid against the host's commitment is the output less b, payments in flight
     * counted in b as L2a counts them: never less than the reserve */
    if (reserve) CHECK(CT_OWED == 100000 - reserve && gz_xe_solo_race_cap(100000, 1, CT_OWED) == reserve);
    CHECK(!memcmp(ct_chan(0)->snap.own_txid, ct_chan(1)->snap.other_txid, 32) &&
          !memcmp(ct_chan(1)->snap.own_txid, ct_chan(0)->snap.other_txid, 32));   /* the same two transactions */

    /* a payment the host offers and the member fails back (no balance may be held: S-B, S-C): each side's commitment
     * is revoked, so the member's journal holds penalties, and the record names the output they answer for */
    {
        chp_chan_t *k = ct_chan(1);
        uint8_t amt[8], hash[32], cltv[4], yes = 1;
        gz_record_t *s3;
        gz_bytes_t v = {NULL, 0};
        sc_watch_words(txid, id, vout);   /* and it ends answered, so no hold fails the payment back */
        k->e.cfg.gate_passed = 1;
        k->e.cfg.gate = ct_gate;
        gz_put_u64(amt, 200);
        memset(hash, 0x5c, 32);
        gz_put_u32(cltv, 1200);
        h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
        CHECK(w_cmd(0, 0x7e94, a, 5) == 200);
        for (int i = 0; i < 24; i++) w_turn();
        for (int n = 0; n <= 1; n++)   /* the later commitments too: asked of the signer on the member's own output */
            CHECK(ct_chan(n)->e.p.other_n > 0 && !memcmp(CT_SG[n].last.funding_txid, txid, 32) && CT_SG[n].last.funding_vout == vout);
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
        if (reserve) ct_reserve_at_start(n, w);
    }
    sc_hostile_saved(0, vout);
    sc_hostile_saved(1, vout);
    sc_cmd_name(id);
    sc_exit_memory(w, txid, id, vout);
    sc_recovery(w, txid, vout);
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
    if (!SC_ON) return;
    sc_across();
    ZD_SOLO = 1;
    CT_BODY = sc_body;
    CT_BEFORE_JOIN = ct_require_reserve;   /* the same channel, at the output its neighbour shares, under a host reserve */
    zd_gate_at(3);
    CT_BEFORE_JOIN = NULL;
    CT_BODY = NULL;
    ZD_SOLO = 0;
    ZD_SOLO = 1;
    CT_BODY = sc_in_round;
    for (SC_FAIL = 0; SC_FAIL <= 1; SC_FAIL++)
        for (uint32_t seat = 2; seat <= 3; seat++) zd_gate_at(seat);
    CT_BODY = NULL;
    ZD_SOLO = 0;
}

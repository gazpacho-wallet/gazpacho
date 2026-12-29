/* B9b (docs/notes/d2-open.md 3.2 R5, 6; core/node/chanpart.c): a member's first channel opened inside its creation
 * round, O1 to O4, as the node starts and ends it itself. Included by test_node_lobby.c, over chan_terms.h's world:
 * a host and a member, whole nodes with their signing engines on one design-2 round of real bytes, the member at each
 * seat, their messages carried by the test. The channel signer is chan_terms.h's stand-in, which counts what it signs;
 * the real signer opens the same channels between separate programs in program_d2_open_regtest.
 *
 * HH-33 (docs/design-2026-12/THREAT-MODEL-2.md 5.2): op_member_hostile, op_host_hostile and op_restarts; each case
 * states what the side attacked holds afterwards: no commitment signed for a refused opening, no ack, its reservation
 * retired. */

#define OP_REC_INDEX 0x0005001cu
#define OP_REC_OPEN 0x00050002u
#define OP_REC_COMMIT0 0x00050006u
static uint32_t OP_SEAT;
static uint8_t OP_CKEY[4][33];   /* the round's contribution keys: 0 the host's, else the node's at that seat */
static gz_sign_round_t OP_HR, OP_MR;   /* both sides' rounds as the openings find them */

static gz_sign_round_t *op_round(int n) { return &N[n].n->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1]; }

static chp_idx_t *op_idx(int n)
{
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (N[n].n->chp->idx[i].used && !memcmp(N[n].n->chp->idx[i].channel_id, CT_ID, 32)) return &N[n].n->chp->idx[i];
    return NULL;
}

static uint32_t op_places(int n)   /* channel places in use */
{
    uint32_t c = 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) c += N[n].n->chp->ch[i].used != 0;
    return c;
}


static void op_flush(void)   /* the channel messages under way are lost: the test hands them over itself */
{
    for (size_t k = 0; k < NQ; k++)
        if (Q[k].rec && Q[k].kind >= 1024 && Q[k].kind <= 1052) { free(Q[k].rec); Q[k].rec = NULL; }
}

static int op_aborts(int n, size_t from, uint16_t reason)   /* round_abort of `reason` node n sent */
{
    int c = 0;
    for (size_t i = from; i < NSENT; i++) {
        gz_bytes_t v = {NULL, 0};
        if (SENT[i].node != n || SENT[i].kind != 78) continue;
        for (uint64_t f = 2; f < 16 && !v.len; f++)
            if (gz_rec_find((gz_bytes_t){SENT[i].rec, SENT[i].len}, f, &v) != 1 || v.len != 2) v.len = 0;
        c += v.len == 2 && gz_get_u16(v.data) == reason;
    }
    return c;
}

/* The open_channel for this member's leaf the host sent since `from`; its length, 0 none. */
static size_t op_o1(size_t from, uint8_t *o1)
{
    size_t n = 0;
    for (size_t i = from; i < NSENT; i++) {
        gz_bytes_t v = {NULL, 0};
        if (SENT[i].node == 0 && SENT[i].kind == 1024 && gz_rec_find((gz_bytes_t){SENT[i].rec, SENT[i].len}, 2, &v) == 1 &&
            v.len == 32 && !memcmp(v.data, CT_ID, 32))
            memcpy(o1, SENT[i].rec, n = SENT[i].len);
    }
    return n;
}

static int op_channel_sends(int n, size_t from)
{
    int c = 0;
    for (size_t i = from; i < NSENT; i++) c += SENT[i].node == n && SENT[i].kind >= 1024 && SENT[i].kind <= 1052;
    return c;
}

/* Both rounds as at R5: every partial signature in at the host, the member's given, no final signature anywhere. */
static void op_world(const ct_world_t *w)
{
    lt_key_t hk;
    int next = 2;
    gz_sign_round_t *mr = op_round(1), *hr = op_round(0);
    memset(CT_SG, 0, sizeof CT_SG);
    OP_SEAT = w->seat;
    whost(&hk);
    memcpy(OP_CKEY[0], hk.pub, 33);
    for (uint32_t j = 1; j <= 3; j++) {
        int node = j == w->seat ? 1 : next++;
        for (int i = 0; i < 64; i++)
            if (C[i].used && C[i].node == node && C[i].up == 1) {
                memcpy(OP_CKEY[j], C[i].mlink.local.key, 33);
                if (node == 1) CT_LINK[1] = C[i].mlink;
            }
    }
    CT_LINK[0] = h_link(hk.pub, CT_LINK[1].local.key);
    memcpy(CT_ID, ZD_T.node[w->leaf].txid, 32);
    for (uint32_t j = 0; j <= 3; j++) memcpy(mr->def.participants[j].contribution_key, OP_CKEY[j], 33);
    memset(mr->have_final, 0, sizeof mr->have_final);
    mr->state = GZ_SIGN_ROUND_ACTIVE;
    mr->ever_partial = 1;
    mr->tier = 0;
    mr->tier_state[0] = GZ_SIGN_TIER_SIGNED;
    memset(mr->slot_have, GZ_SIGN_SLOT_NONCE | GZ_SIGN_SLOT_PSIG, sizeof mr->slot_have);
    memcpy(hr, mr, sizeof *hr);
    hr->me = 0;
    hr->ever_partial = 0;
    N[1].n->api.have_cond = 1;
    N[1].n->api.cond.max_channel_feerate = 5000;
    N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].cond.max_channel_feerate = 5000;
    w_tip(0, 1000);
    w_tip(1, 1000);
    OP_HR = *hr;
    OP_MR = *mr;
    {
        gz_action_list_t al;                       /* R3: the member's reservation, with its partial signatures */
        size_t mark = h_mark(&N[1]);
        gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(N[1].n->sign->cfg.reserve(N[1].n->sign->cfg.hook_ctx, mr, &al) == 1);
        h_execute(&N[1], &al);
        post(1, mark);
        confirm(1);
        CHECK(op_idx(1) && op_idx(1)->state == 1);
    }
}

/* The host's signing engine ticks: commitment 0 is missing (sg_commit0), so the openings start. */
static void op_start(void)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED;
    ev.u.timer.timer_id = gz_timer_pack(GZ_AREA_ROUND, 0, 0x5347u);   /* signing.c's TIMER_ID */
    w_event(0, &ev);
}

/* The member before O1 again: its channel gone, its reservation and its round as they were. */
static void op_member_again(const chp_idx_t *x)
{
    chp_chan_t *k = ct_chan(1);
    CHECK(k == NULL);
    *op_idx(1) = *x;
    *op_round(1) = OP_MR;
}

/* ---- the honest opening ---------------------------------------------------------------------------------------- */

static int op_batch_of(int n, uint32_t type, uint64_t field, uint8_t val, size_t from)
{
    for (size_t b = from; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            const gz_record_t *r = &N[n].batches[b].recs[k];
            gz_bytes_t id = {NULL, 0}, v = {NULL, 0};
            if (r->type != type || (type != GZ_RECORD_GUARD && (gz_rec_find(r->bytes, 2, &id) != 1 || memcmp(id.data, CT_ID, 32) != 0))) continue;
            if (!field || (gz_rec_find(r->bytes, field, &v) == 1 && v.len == 1 && v.data[0] == val)) return (int)b;
        }
    return -1;
}

static void op_honest(const ct_world_t *w)
{
    size_t hb = N[0].n_batches, mb = N[1].n_batches, s0, m0, m1;
    uint32_t took = (uint32_t)PAY_CALLS[1];
    gz_pset_t miss;
    gz_ct_t e;
    uint8_t d, o1[1024];
    chp_chan_t *k;
    size_t n1;
    int o1s = 0;
    op_world(w);
    ct_expect(w, &e, &d);
    s0 = NSENT;
    m0 = h_mark(&N[0]);
    m1 = h_mark(&N[1]);
    op_start();
    CHECK(h_said(&N[0], m0, "chan-hold") && op_idx(0) && op_idx(0)->state == 1 && op_idx(0)->pos == w->seat);
    for (size_t i = s0; i < NSENT; i++) o1s += SENT[i].node == 0 && SENT[i].kind == 1024;
    CHECK(o1s == 3);                                               /* one to each member */
    op_start();                                                    /* asked again, at every tick: no second O1 */
    for (size_t i = s0, c = 0; i < NSENT; i++) CHECK((c += SENT[i].node == 0 && SENT[i].kind == 1024) <= 3);   /* kills b9b3-o1-twice */
    CHECK(op_batch_of(0, OP_REC_INDEX, 18, 1, hb) >= 0 && op_batch_of(0, OP_REC_OPEN, 0, 0, hb) < 0);
    n1 = op_o1(s0, o1);
    CHECK(n1 > 0);
    op_round(0)->ticks = 5;
    for (int i = 0; i < 8; i++) w_turn();
    CHECK(op_round(0)->ticks == 0);                                /* an answer starts the step again */
    for (int n = 0; n <= 1; n++) {
        k = ct_chan(n);
        CHECK(k && k->active && k->in_round && !k->opening && !k->unsaved && !k->e.p.failed);
        if (!k) return;
        CHECK(k->e.p.own_n == 0 && k->e.p.other_n == 0 && k->e.p.open_flags != 0);
        CHECK(k->ct.factory && k->ct.d == d && k->ct.force_by == e.force_by && k->funding_amount == e.capacity);
        CHECK(CT_SG[n].signed_other == 1 && CT_SG[n].completed == 1 && CT_SG[n].last.member_balance == 0 && CT_SG[n].owed == 0);
        CHECK(op_idx(n)->state == 2);
        CHECK(sent_count(n, s0, 1032) == 0);                       /* channel_ready says the factory is buried; kills b9b3-ready-sent */
    }
    /* K: the wallet's next receive index, its key and no basepoint, the same on both sides; one more index taken */
    k = ct_chan(1);
    {
        uint8_t K[33];
        CHECK((uint32_t)PAY_CALLS[1] == took + 1 && w_payout_key(&N[1], k->k_index, K) == 1);
        CHECK(!memcmp(K, k->member_K, 33) && !memcmp(K, ct_chan(0)->member_K, 33));
        CHECK(!memcmp(K, k->e.cfg.base.member_K, 33) && !memcmp(K, ct_chan(0)->e.cfg.base.member_K, 33));   /* kills b9b3-host-k-unset */
        CHECK(k->k_index != N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.payout_index);
        CHECK(!memcmp(k->payout, N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.payout_script, 34));
        CHECK(!memcmp(ct_chan(0)->payout, k->payout, 34));
        CHECK(ct_chan(0)->k_index == 0);
        CHECK(!memcmp(&ct_chan(0)->e.cfg.base.member, &ct_chan(0)->other_bp, sizeof ct_chan(0)->other_bp));   /* kills b9b3-host-bp-unset */
    }
    /* the saves: the member's reservation used, channel_open and the guard with K's index in one batch, commitment 0
     * in a later one; the host's reservation before O1, channel_open at O2, commitment 0 last */
    {
        int used = op_batch_of(1, OP_REC_INDEX, 18, 2, mb), open = op_batch_of(1, OP_REC_OPEN, 0, 0, mb);
        CHECK(used >= 0 && used == open && op_batch_of(1, GZ_RECORD_GUARD, 0, 0, (size_t)open) == open);   /* kills b9b3-no-guard */
        CHECK(op_batch_of(1, OP_REC_COMMIT0, 0, 0, mb) > open);
        used = op_batch_of(0, OP_REC_INDEX, 18, 2, hb);
        open = op_batch_of(0, OP_REC_OPEN, 0, 0, hb);
        CHECK(used > op_batch_of(0, OP_REC_INDEX, 18, 1, hb) && used == open);
        CHECK(op_batch_of(0, OP_REC_COMMIT0, 0, 0, hb) > open);
    }
    /* the member may ack this round now; the host still waits for the two members that answered nothing */
    CHECK(gz_chp_commit0(N[1].n, op_round(1), NULL) == 1);
    memset(&miss, 0, sizeof miss);
    CHECK(gz_chp_commit0(N[0].n, op_round(0), &miss) == 0 && !gz_pset_has(&miss, w->seat) &&
          gz_pset_has(&miss, w->seat % 3u + 1u) && op_round(0)->state == GZ_SIGN_ROUND_ACTIVE);
    CHECK(op_round(0)->tier_state[0] == GZ_SIGN_TIER_SIGNED && !op_round(0)->have_final[0]);
    /* a late O1, a second one, and a later message: nothing more is taken, and nothing changes */
    {
        size_t s1 = NSENT, b1 = N[1].n_batches;
        w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
        w_msg(1, &CT_LINK[1], 1032, w->scope, o1, n1);
        CHECK(h_said(&N[1], m1, "why=not-live"));
        CHECK(op_channel_sends(1, s1) == 0 && N[1].n_batches == b1 && !ct_chan(1)->e.p.failed && op_idx(1)->state == 2);   /* kills b9b3-late-taken */
        CHECK(op_round(1)->ack_refused == 0);
    }
    /* the connection ends and comes back: the opening is over, nothing is re-established before Live */
    {
        size_t s1 = NSENT;
        w_peer(1, &CT_LINK[1], 0, 1, 0, 0);
        w_peer(1, &CT_LINK[1], 1, 1, 0, 0);
        CHECK(op_channel_sends(1, s1) == 0 && ct_chan(1) && !ct_chan(1)->e.p.failed);   /* kills b9b3-reestablish-early */
    }
    CHECK(gz_node_error_status(N[0].n) == GZ_OK && gz_node_error_status(N[1].n) == GZ_OK);
}

/* ---- killed after every save ----------------------------------------------------------------------------------- */

static void op_restarts(int n)
{
    int open = op_batch_of(n, OP_REC_OPEN, 0, 0, 0), c0 = op_batch_of(n, OP_REC_COMMIT0, 0, 0, 0),
        kept = op_batch_of(n, OP_REC_INDEX, 18, 1, 0);
    /* the member's commitment 0 is one save with the host's signed; the host signs the member's (S1) at O2, in the
     * batch of its channel_open or after, and completes its own (S5) at O4 */
    CHECK(kept >= 0 && kept < open && c0 >= open);
    for (int b = kept + 1; b <= (int)N[n].n_batches; b++) {
        chp_chan_t *k;
        chp_idx_t *x;
        CHECK(ct_replay(n, (size_t)b, &k) == GZ_OK);
        x = op_idx(SCRATCH);
        if (b <= open) {
            CHECK(!k && x && x->state == 1);                       /* reserved: a member may still be asked (OF-4) */
        } else if (n == 1 && b <= c0) {
            /* partway: the opening is over, its reservation retired, and that is saved */
            CHECK(!k && x && x->state == 3 && h_said(&N[SCRATCH], 0, "why=restart"));   /* kills b9b3-restart-resumes */
        } else if (b > c0) {
            CHECK(k && k->active && k->in_round && !k->opening && x && x->state == 2);   /* kills b9b3-in-round-unsaved */
            CHECK(k && k->k_index == ct_chan(n)->k_index && !memcmp(k->member_K, ct_chan(n)->member_K, 33));   /* kills b9b3-k-index-unsaved */
        }
        CHECK(op_channel_sends(SCRATCH, NSENT) == 0);
        ct_replay_end();
    }
}

/* The member's opening ended partway by the connection, then killed after every save of it: never again a channel. */
static void op_failed_restarts(const ct_world_t *w)
{
    uint8_t o1[1024];
    size_t s0, n1;
    int open;
    op_world(w);
    s0 = NSENT;
    op_start();
    n1 = op_o1(s0, o1);
    op_flush();
    CHECK(n1 > 0);
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    CHECK(ct_chan(1) && ct_chan(1)->opening);
    w_peer(1, &CT_LINK[1], 0, 1, 0, 0);
    CHECK(!ct_chan(1) && op_idx(1)->state == 3);
    open = op_batch_of(1, OP_REC_OPEN, 0, 0, 0);
    CHECK(open > 0 && op_batch_of(1, OP_REC_INDEX, 18, 3, 0) > open);
    for (int b = open + 1; b <= (int)N[1].n_batches; b++) {
        int retired = b > op_batch_of(1, OP_REC_INDEX, 18, 3, 0);
        chp_chan_t *k;
        CHECK(ct_replay(1, (size_t)b, &k) == GZ_OK);
        CHECK(!k && op_idx(SCRATCH) && op_idx(SCRATCH)->state == 3);
        CHECK(h_said(&N[SCRATCH], 0, "why=restart") == !retired);  /* kills b9b3-load-freed */
        ct_replay_end();
    }
}

/* ---- the hostile host ------------------------------------------------------------------------------------------ */

/* The opening refused at the member: said why, 131 to the host, nothing of the channel kept, no ack ever. */
static void op_refused_at_member(size_t m0, size_t s0, uint32_t signs, const char *why, int line)
{
    int ok = h_said(&N[1], m0, why) && op_aborts(1, s0, 131) == 1 && !ct_chan(1) && op_idx(1)->state == 3 &&
             op_round(1)->ack_refused && op_round(1)->state == GZ_SIGN_ROUND_UNFINISHED && CT_SG[1].signed_other == signs;
    CHECK(ok);                                                     /* kills b9b3-refusal-silent, b9b3-refused-kept */
    if (!ok) printf("  HH-33 at line %d: %s: said %d aborts %d channel %d state %u ack_refused %u\n", line, why,
                    h_said(&N[1], m0, why), op_aborts(1, s0, 131), ct_chan(1) != NULL, op_idx(1)->state, op_round(1)->ack_refused);
}

static void op_member_hostile(const ct_world_t *w)
{
    static const struct { uint64_t field; int64_t by; const char *why; } bad[] = {
        {36, -1, "why=host_force_by"}, {36, 1, "why=host_force_by"}, {38, 1, "why=host_stop_credit"},
        {20, 1, "why=W_host"}, {22, 1, "why=commit_feerate"}, {26, 1000, "why=in_flight"}, {32, 1, "why=fwd_delta"},
        {34, 1, "why=reserve"},
    };
    static const uint64_t keys[] = {4, 6, 8, 10, 16};
    uint8_t o1[1024], b[1024], o3[1024], scope[32];
    size_t s0, m0, n1, b0, n3;
    gz_link_t other;
    chp_idx_t x0;
    int took;
    op_world(w);
    s0 = NSENT;
    op_start();
    n1 = op_o1(s0, o1);
    op_flush();
    CHECK(n1 > 0);
    if (!n1) return;
    x0 = *op_idx(1);
    took = PAY_CALLS[1];

    /* a. early, and for what is not this round's: dropped, nothing answered, saved or signed */
#define DROPPED(stmt, l) do { s0 = NSENT; b0 = N[1].n_batches; m0 = h_mark(&N[1]); stmt; \
        w_msg(1, (l), 1024, w->scope, o1, n1); \
        CHECK(op_channel_sends(1, s0) == 0 && N[1].n_batches == b0 && !ct_chan(1) && op_aborts(1, s0, 131) == 0); \
        CHECK(h_said(&N[1], m0, "chan-drop")); \
        *op_idx(1) = x0; *op_round(1) = OP_MR; } while (0)
    DROPPED(op_round(1)->ever_partial = 0, &CT_LINK[1]);           /* before its partial signatures; kills b9b3-early-o1 */
    DROPPED(op_round(1)->ack_refused = 1, &CT_LINK[1]);            /* a round it has refused; kills b9b3-refused-o1 */
    DROPPED(op_round(1)->state = GZ_SIGN_ROUND_ABANDONED, &CT_LINK[1]);   /* past its unfinished deadline */
    DROPPED(op_idx(1)->round_id[0] ^= 1, &CT_LINK[1]);             /* reserved in another round; kills b9b3-other-round */
    DROPPED(op_idx(1)->state = 3, &CT_LINK[1]);                    /* retired; kills b9b3-retired-o1 */
    other = CT_LINK[1];
    memcpy(other.remote.key, OP_CKEY[w->seat % 3u + 1u], 33);
    DROPPED((void)0, &other);                                      /* from another member's key; kills b9b3-any-link */
    memcpy(scope, w->scope, 32);
    scope[0] ^= 1;
    s0 = NSENT;
    w_msg(1, &CT_LINK[1], 1024, scope, o1, n1);                    /* under another lobby's scope; kills b9b3-any-scope */
    CHECK(op_channel_sends(1, s0) == 0 && !ct_chan(1) && op_idx(1)->state == 1);
    s0 = NSENT;
    memcpy(b, o1, n1);
    b[4] ^= 1;                                                     /* a channel_id no reservation names: another leaf */
    w_msg(1, &CT_LINK[1], 1024, w->scope, b, n1);
    CHECK(op_channel_sends(1, s0) == 0 && !ct_chan(1) && op_idx(1)->state == 1);

    /* b. one field changed: refused, the round told, no receive index spent (each key a point too) */
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memcpy(b, o1, n1);
        ct_add(b, n1, bad[i].field, bad[i].by);
        s0 = NSENT;
        m0 = h_mark(&N[1]);
        w_msg(1, &CT_LINK[1], 1024, w->scope, b, n1);
        op_refused_at_member(m0, s0, 0, bad[i].why, __LINE__);
        CHECK(op_channel_sends(1, s0) == 0);
        op_member_again(&x0);
    }
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        gz_bytes_t v = {NULL, 0};
        memcpy(b, o1, n1);
        CHECK(gz_rec_find((gz_bytes_t){b, n1}, keys[i], &v) == 1 && v.len == 33);
        memset(b + (v.data - b), 0xff, 33);
        s0 = NSENT;
        m0 = h_mark(&N[1]);
        w_msg(1, &CT_LINK[1], 1024, w->scope, b, n1);
        op_refused_at_member(m0, s0, 0, "why=keys", __LINE__);     /* kills b9b3-key-not-point */
        op_member_again(&x0);
    }
    /* the member's own limits, and its place: a rate above its ceiling, the stop date reached, no channel free */
    {
        gz_node_t *c = N[1].n;
        gz_lobby_conditions_t *cd = &c->slots[gz_route_slot_by_scope(c, w->scope)].cond;
        uint32_t tip = c->tip;
        uint8_t *own = c->slots[gz_route_slot_by_scope(c, w->scope)].lobby.m.payout_script;
        for (int i = 0; i < 4; i++) {
            s0 = NSENT;
            m0 = h_mark(&N[1]);
            if (i == 0) cd->max_channel_feerate = 99;
            if (i == 1) c->tip = 0;
            if (i == 3) own[9] ^= 1;                               /* the round pays another script than its own */
            for (int q = 0; i == 2 && q < GZ_NODE_MAX_CHANNELS; q++) c->chp->ch[q].used = 1;
            w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
            for (int q = 0; i == 2 && q < GZ_NODE_MAX_CHANNELS; q++) c->chp->ch[q].used = 0;
            cd->max_channel_feerate = 5000;
            c->tip = tip;
            if (i == 3) own[9] ^= 1;
            op_refused_at_member(m0, s0, 0, i == 0 ? "why=rate" : i == 1 ? "why=late" : i == 2 ? "why=too_many_channels" : "why=payout",
                                 __LINE__);
            op_member_again(&x0);                                  /* kills b9b3-open-rate, b9b3-own-payout */
        }
    }
    CHECK(PAY_CALLS[1] == took);                                   /* kills b9b3-k-before-terms */
    /* its own wallet: no key, or a key that does not pay the script at that index */
    for (int i = 1; i <= 2; i++) {
        PAY_BAD_KEY = i;
        s0 = NSENT;
        m0 = h_mark(&N[1]);
        w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
        op_refused_at_member(m0, s0, 0, "why=receive_key", __LINE__);   /* kills b9b3-k-unchecked */
        op_member_again(&x0);
        PAY_BAD_KEY = 0;
    }

    /* c. after O1 was taken: a second O1, a message out of its order, a bad signature, the connection gone. No
     * commitment 0 is held, so the opening is over for good and its reservation retired */
#define PARTWAY(stmt, text) do { \
        w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1); \
        CHECK(ct_chan(1) && ct_chan(1)->opening && ct_chan(1)->e.p.own_n == GZ_CHE_NONE && op_idx(1)->state == 2); \
        if (!ct_chan(1)) return; \
        s0 = NSENT; m0 = h_mark(&N[1]); stmt; \
        op_refused_at_member(m0, s0, 0, text, __LINE__); \
        CHECK(op_channel_sends(1, s0) == 0); \
        op_flush(); op_member_again(&x0); } while (0)
    n3 = 0;
    {
        uint8_t *p = o3;
        memcpy(p, o1, 34);                                         /* record 2, the channel_id */
        p[34] = 4; p[35] = GZ_CHE_PSIG_LEN;
        memset(p + 36, 0x5a, GZ_CHE_PSIG_LEN);
        p[36] = 0;                                                 /* no payment in it (ct_complete) */
        n3 = 36u + GZ_CHE_PSIG_LEN;
    }
    PARTWAY(w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1), "chan-open-failed");        /* twice: the engine's strict order */
    PARTWAY(w_msg(1, &CT_LINK[1], 1030, w->scope, o3, n3), "why=malformed");           /* its own message back */
    PARTWAY(w_msg(1, &CT_LINK[1], 1032, w->scope, o1, n1), "why=order");               /* channel_ready first; kills b9b3-order */
    PARTWAY(w_msg(1, &CT_LINK[1], 1028, w->scope, o3, 34), "why=malformed");           /* no signature in it */
    CT_BAD_PSIG = 1;                                               /* signed for another commitment than announced */
    PARTWAY(w_msg(1, &CT_LINK[1], 1028, w->scope, o3, n3), "why=engine");              /* kills b9b3-failed-kept */
    CT_BAD_PSIG = 0;
    PARTWAY(w_peer(1, &CT_LINK[1], 0, 1, 0, 0); w_peer(1, &CT_LINK[1], 1, 1, 0, 0), "why=link");   /* kills b9b3-link-kept */
    /* the host has moved on to another attempt of this lobby: the opening partway ends when the new O1 comes */
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    {
        chp_idx_t *old = op_idx(1), *x = NULL;
        chp_chan_t *k = ct_chan(1);
        CHECK(old && k && k->opening);
        if (!old || !k) return;
        for (uint32_t i = 0; i < CHP_IDX_MAX && !x; i++) if (!N[1].n->chp->idx[i].used) x = &N[1].n->chp->idx[i];
        *x = x0;
        x->c = 77;
        old->channel_id[31] ^= 1;
        old->round_id[31] ^= 1;
        k->channel_id[31] ^= 1;
        m0 = h_mark(&N[1]);
        s0 = NSENT;
        w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
        CHECK(h_said(&N[1], m0, "why=superseded") && old->state == 3 && op_places(1) == 1);   /* kills b9b3-superseded */
        CHECK(ct_chan(1) && ct_chan(1)->opening && ct_chan(1)->c == 77 && sent_count(1, s0, 1026) == 1);
        w_peer(1, &CT_LINK[1], 0, 1, 0, 0);
        w_peer(1, &CT_LINK[1], 1, 1, 0, 0);
        CHECK(!ct_chan(1) && x->state == 3 && op_places(1) == 0);
        op_flush();
        op_member_again(&x0);
    }
    /* a second channel's message on a link not the host's leaves the opening as it is */
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    s0 = NSENT;
    w_msg(1, &other, 1028, w->scope, o3, n3);
    CHECK(ct_chan(1) && ct_chan(1)->opening && op_channel_sends(1, s0) == 0 && op_aborts(1, s0, 131) == 0);
    /* and the honest O3 then completes it: both commitments 0, one signature */
    w_msg(1, &CT_LINK[1], 1028, w->scope, o3, n3);
    CHECK(ct_chan(1) && !ct_chan(1)->opening && ct_chan(1)->e.p.own_n == 0 && CT_SG[1].signed_other == 1);
    CHECK(gz_node_error_status(N[1].n) == GZ_OK);
#undef PARTWAY
#undef DROPPED
}

/* ---- the hostile member ---------------------------------------------------------------------------------------- */

/* One bad answer ends the attempt for all (OF-1): the member named with reason 131 (this world's host has no key
 * port to sign the abort with: its bytes are test_signing's, G2), every reservation of it retired and
 * every place free, no result released, and nothing signed after it. */
static void op_failed_at_host(size_t m0, size_t s0, uint32_t signs, const char *why, int line)
{
    int states = 0, ok;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) states += N[0].n->chp->idx[i].used && N[0].n->chp->idx[i].state != 3;
    ok = h_said(&N[0], m0, why) && op_round(0)->state == GZ_SIGN_ROUND_FAILED && op_round(0)->why == GZ_SIGN_WHY_OPENING &&
         op_places(0) == 0 && states == 0 && !op_round(0)->have_final[0] && CT_SG[0].signed_other == signs &&
         gz_sign_reason(op_round(0)->why, 0) == 131 && gz_pset_has(&op_round(0)->blamed, OP_SEAT) && op_channel_sends(0, s0) == (int)signs;
    CHECK(ok);                                                     /* kills b9b3-one-fails-all, b9b3-places-kept */
    if (!ok) printf("  HH-33 at line %d: %s: said %d round %u why %u places %u live %d signs %u sent %d\n", line, why,
                    h_said(&N[0], m0, why), op_round(0)->state, op_round(0)->why, (unsigned)op_places(0), states,
                    (unsigned)CT_SG[0].signed_other, op_channel_sends(0, s0));
}

static void op_forget(void)   /* see op_host_hostile */
{
    chp_t *p = N[0].n->chp;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
        if (!p->idx[i].used) continue;
        gz_put_u32(p->idx[i].channel_id, p->idx[i].c);
        gz_put_u32(p->idx[i].round_id, p->idx[i].c);
    }
    CT_SG[0].signed_other = 0;
}

static void op_host_hostile(const ct_world_t *w)
{
    uint8_t o1[1024], o2[1024], o4[1024], b[1024];
    static const struct { uint64_t field; int64_t by; const char *why; } bad[] = {
        {20, 1, "why=W"}, {26, 1000, "why=in_flight"}, {34, 1, "why=reserve"}, {24, -1000, "why="},
    };
    static const uint64_t keys[] = {4, 8, 10, 16, 36};
    size_t s0, m0, n1, n2, n4;
    uint32_t c_was;
    gz_link_t other;
    op_world(w);
    memcpy(o4, "", 1);
    /* before any opening: an accept_channel or a funding_signed for a channel the host has not opened */
    memset(b, 0, sizeof b);
    b[0] = 2; b[1] = 32;
    memcpy(b + 2, CT_ID, 32);
    s0 = NSENT;
    w_msg(0, &CT_LINK[0], 1026, w->scope, b, 34);
    CHECK(op_channel_sends(0, s0) == 0 && op_places(0) == 0 && op_round(0)->state == GZ_SIGN_ROUND_ACTIVE);
    /* O1, O2 and O4 as the honest member sends them */
#define BEGIN() do { *op_round(0) = OP_HR; op_start(); CHECK(op_places(0) == 3 && op_idx(0)); s0 = NSENT; m0 = h_mark(&N[0]); } while (0)
    s0 = NSENT;
    op_start();
    n1 = op_o1(s0, o1);
    op_flush();
    s0 = NSENT;
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    n2 = ct_sent(1, s0, 1026, o2, sizeof o2);
    op_flush();
    CHECK(n1 > 0 && n2 > 0);
    if (!n2) return;
    memcpy(o4, b, 34);
    o4[34] = 4; o4[35] = GZ_CHE_PSIG_LEN;
    memset(o4 + 36, 0x5a, GZ_CHE_PSIG_LEN);
    o4[36] = 0;
    n4 = 36u + GZ_CHE_PSIG_LEN;
    /* from another member's connection: no effect on this one's opening; kills b9b3-any-link */
    other = CT_LINK[0];
    memcpy(other.remote.key, OP_CKEY[w->seat % 3u + 1u], 33);
    w_msg(0, &other, 1026, w->scope, o2, n2);
    CHECK(ct_chan(0) && ct_chan(0)->opening && ct_chan(0)->unsaved && CT_SG[0].signed_other == 0);
    /* a stop: this member's connection ends after O1 */
    s0 = NSENT;
    m0 = h_mark(&N[0]);
    c_was = op_idx(0)->c;
    w_peer(0, &CT_LINK[0], 0, 0, 0, 0);
    w_peer(0, &CT_LINK[0], 1, 0, 0, 0);
    op_failed_at_host(m0, s0, 0, "why=link", __LINE__);
    /* a failed attempt's c is never given again: these cases run the same round anew, which only a test can do, so
     * its retired reservations are forgotten first; the allocator goes on above them */
#define FORGET() op_forget()
    FORGET();
    BEGIN();
    CHECK(op_idx(0)->c > c_was);   /* the allocator never goes back (4.1) */
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memcpy(b, o2, n2);
        ct_add(b, n2, bad[i].field, bad[i].by);
        w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
        op_failed_at_host(m0, s0, 0, bad[i].why, __LINE__);
        FORGET();
        BEGIN();
    }
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        gz_bytes_t v = {NULL, 0};
        memcpy(b, o2, n2);
        CHECK(gz_rec_find((gz_bytes_t){b, n2}, keys[i], &v) == 1 && v.len == 33);
        memset(b + (v.data - b), 0xff, 33);
        w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
        op_failed_at_host(m0, s0, 0, "why=keys", __LINE__);
        FORGET();
        BEGIN();
    }
    w_msg(0, &CT_LINK[0], 1030, w->scope, o4, n4);                 /* funding_signed before accept_channel (the engine's strict order) */
    op_failed_at_host(m0, s0, 0, "chan-open-failed", __LINE__);
    FORGET();
    BEGIN();
    op_round(0)->ticks = 5;
    w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);                 /* answered, then answered again */
    CHECK(op_round(0)->ticks == 0 && !op_round(0)->have_final[0]);  /* the step starts again; kills b9b3-tick-not-told */
    CHECK(ct_chan(0) && !ct_chan(0)->unsaved && CT_SG[0].signed_other == 1 && op_idx(0)->state == 2);
    m0 = h_mark(&N[0]);
    w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);
    op_failed_at_host(m0, s0, 1, "chan-open-failed", __LINE__);
    FORGET();
    BEGIN();
    w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);
    CT_BAD_PSIG = 1;
    w_msg(0, &CT_LINK[0], 1030, w->scope, o4, n4);                 /* a signature that does not complete commitment 0 */
    CT_BAD_PSIG = 0;
    op_failed_at_host(m0, s0, 1, "why=engine", __LINE__);
    FORGET();
    CT_HOLD_REFUSE = 1;                                            /* its own signer does not hold the tree: no O1 at all */
    memset(N[0].n->op_held, 0, 32);
    *op_round(0) = OP_HR;
    s0 = NSENT;
    m0 = h_mark(&N[0]);
    op_start();
    CT_HOLD_REFUSE = 0;
    CHECK(h_said(&N[0], m0, "why=hold") && op_channel_sends(0, s0) == 0 && op_places(0) == 0);   /* kills b9b3-host-no-hold */
    CHECK(op_round(0)->state == GZ_SIGN_ROUND_FAILED && gz_pset_empty(&op_round(0)->blamed));
    FORGET();
    {   /* it knows no tip, so not whether the stop date has passed: no O1 either */
        uint32_t tip = N[0].n->tip;
        memset(N[0].n->op_held, 0, 32);
        *op_round(0) = OP_HR;
        N[0].n->tip = 0;
        s0 = NSENT;
        m0 = h_mark(&N[0]);
        op_start();
        N[0].n->tip = tip;
        CHECK(h_said(&N[0], m0, "why=late") && op_channel_sends(0, s0) == 0 && op_places(0) == 0);   /* kills b9b3-open-late */
        CHECK(op_round(0)->state == GZ_SIGN_ROUND_FAILED);
    }
    CHECK(gz_node_error_status(N[0].n) == GZ_OK);
#undef BEGIN
#undef FORGET
}

/* RULE-NODE:OP_ROOM: a round of more members than channels this host has places for is not begun. */
static void op_room(void)
{
    chp_t *p = N[0].n->chp;
    CHECK(gz_op_room(N[0].n) == GZ_NODE_MAX_CHANNELS);
    p->ch[1].used = 1;
    CHECK(gz_op_room(N[0].n) == GZ_NODE_MAX_CHANNELS - 1);         /* kills b9b3-room */
    p->ch[1].used = 0;
}

static void op_body_honest(const ct_world_t *w)
{
    op_honest(w);
    if (!ct_chan(0) || !ct_chan(1)) return;
    op_restarts(0);
    op_restarts(1);
    /* an attempt that failed after its results were combined keeps its channels (a member may hold its exit); one
     * that never was has none that can exist */
    op_round(0)->state = GZ_SIGN_ROUND_FAILED;
    op_round(0)->tier_state[0] = GZ_SIGN_TIER_DONE;
    op_start();
    CHECK(op_places(0) == 3 && op_idx(0)->state == 2);             /* kills b9b3-combined-retired */
    op_round(0)->tier_state[0] = GZ_SIGN_TIER_SIGNED;
    CHECK(gz_op_room(N[0].n) == GZ_NODE_MAX_CHANNELS);
    op_start();
    CHECK(op_places(0) == 0 && op_idx(0)->state == 3);
}
static void op_body_failed(const ct_world_t *w) { op_failed_restarts(w); }
static void op_body_member(const ct_world_t *w) { op_member_hostile(w); }
static void op_body_host(const ct_world_t *w) { op_host_hostile(w); op_room(); }

/* The same at the round's begin: three members, two places free, so no round (and no partial signature asked for). */
static void op_begin_room(void)
{
    static gz_tree_crypto_t cr;
    gz_tree_secp_crypto(w_ctx(), &cr);
    for (int full = 0; full <= 1; full++) {
        terms_t t;
        w_reset();
        memset(PAYN, 0, sizeof PAYN);
        FC_ON[0] = 3;
        W_PAYOUT = 1;
        w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
        FC_ON[0] = 0;
        for (int n = 1; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        W_PAYOUT = 0;
        for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
        w_tip(0, 1001);
        N[0].n->cfg.tree_crypto = &cr;
        W_TREE_DESIGN = 2;
        make_terms(&t, 3, 3, 4900 + (uint32_t)full);
        W_TREE_DESIGN = 0;
        CHECK(host_open(&t, 0) == 200);
        for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
        w_run(4000, 100);
        CHECK(host_ready(&t) == 3 && N[0].n->chp_on);
        for (int i = 0; full && i < 2; i++) N[0].n->chp->ch[i].used = 1;
        w_run(60000, 500);
        CHECK((said(0, 0, "sign-begin-refused-channels") >= 1) == full);   /* kills b9b3-begin-no-room */
        CHECK((said(0, 0, "sign-begin scope=") >= 1) == !full);
        w_free(3);
    }
}

static void test_chan_opening(void)
{
    for (uint32_t seat = 1; seat <= 3; seat++) {
        CT_BODY = op_body_honest;
        zd_gate_at(seat);
    }
    CT_BODY = op_body_failed;
    zd_gate_at(1);
    CT_BODY = op_body_member;
    zd_gate_at(2);
    CT_BODY = op_body_host;
    zd_gate_at(3);
    CT_BODY = NULL;
    op_begin_room();
}

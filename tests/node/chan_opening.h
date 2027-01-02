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

static int OP_RSLOT = GZ_SIGN_MAX_ROUNDS - 1;   /* the round's place in each engine; a second factory's is the one before */
static gz_sign_round_t *op_round(int n) { return &N[n].n->sign->rounds[OP_RSLOT]; }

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

/* R3: the member's reservation, with its partial signatures. The hook's answer. */
static int op_reserve(void)
{
    gz_action_list_t al;
    size_t mark = h_mark(&N[1]);
    int rv;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    rv = N[1].n->sign->cfg.reserve(N[1].n->sign->cfg.hook_ctx, op_round(1), &al);
    h_execute(&N[1], &al);
    post(1, mark);
    confirm(1);
    return rv;
}

/* Both rounds as at R5: every partial signature in at the host, the member's given, no final signature anywhere. */
static void op_rounds(const ct_world_t *w)
{
    lt_key_t hk;
    int next = 2;
    gz_sign_round_t *mr = op_round(1), *hr = op_round(0);
    memset(CT_SG, 0, sizeof CT_SG);
    memset(CT_NOW, 0, sizeof CT_NOW);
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
    memcpy(CT_K_SPK, N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.payout_script, 34);
}

/* The same, and the member's reservation saved with its partial signatures. */
static void op_world(const ct_world_t *w)
{
    op_rounds(w);
    CHECK(op_reserve() == 1 && op_idx(1) && op_idx(1)->state == 1);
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
    /* the round's own channels, not begun, are counted: no other round can take their places; kills b9b3-room-due */
    CHECK(gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS - 3 && gz_op_room(N[1].n, NULL) == GZ_NODE_MAX_CHANNELS - 1);
    CHECK(gz_op_room(N[1].n, w->scope) == GZ_NODE_MAX_CHANNELS);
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
        /* the seat's join record 10 (terms.md 4.2a), on both sides, where the member requires it and where not */
        CHECK(k->ct.host_reserve == (CT_BEFORE_JOIN ? 2337u : 0u) && k->e.cfg.host_reserve == k->ct.host_reserve && !k->said_have);
        /* term 44: the channel opened in the round has the D of the signed terms, and so has what its signer signed;
         * at a D other than 144 this also kills cdelay-constant */
        CHECK(k->ct.claim_delay == CT_D && k->ct.fwd_delta == e.fwd_delta && k->e.cfg.base.claim_delay == CT_D &&
              CT_SG[n].last.claim_delay == CT_D);
        CHECK(CT_SG[n].signed_other == 1 && CT_SG[n].completed == 1 && CT_SG[n].last.member_balance == 0 && CT_SG[n].owed == 0);
        CHECK(op_idx(n)->state == 2);
        CHECK(gz_node_payout_held(N[n].n) == n);                   /* the member's; a host has no payout wallet. Kills payout-held-host, payout-held-never */
        CHECK(sent_count(n, s0, 1032) == 0);                       /* channel_ready says the factory is buried; kills b9b3-ready-sent */
    }
    /* K: the key of the seat's payout script, at its index, the same on both sides; no other index is taken */
    k = ct_chan(1);
    {
        uint8_t K[33];
        CHECK((uint32_t)PAY_CALLS[1] == took && w_payout_key(&N[1], k->k_index, K) == 1);
        CHECK(!memcmp(K, k->member_K, 33) && !memcmp(K, ct_chan(0)->member_K, 33));
        CHECK(!memcmp(K, k->e.cfg.base.member_K, 33) && !memcmp(K, ct_chan(0)->e.cfg.base.member_K, 33));   /* kills b9b3-host-k-unset */
        CHECK(k->k_index == N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.payout_index);
        CHECK(!memcmp(k->payout, N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.payout_script, 34));
        CHECK(!memcmp(ct_chan(0)->payout, k->payout, 34));
        CHECK(ct_chan(0)->k_index == 0);
        CHECK(!memcmp(&ct_chan(0)->e.cfg.base.member, &ct_chan(0)->other_bp, sizeof ct_chan(0)->other_bp));   /* kills b9b3-host-bp-unset */
    }
    /* the saves: the member's reservation used and its channel_open in one batch, commitment 0
     * in a later one; the host's reservation before O1, channel_open at O2, commitment 0 last */
    {
        int used = op_batch_of(1, OP_REC_INDEX, 18, 2, mb), open = op_batch_of(1, OP_REC_OPEN, 0, 0, mb);
        CHECK(used >= 0 && used == open);
        CHECK(op_batch_of(1, OP_REC_COMMIT0, 0, 0, mb) > open);
        used = op_batch_of(0, OP_REC_INDEX, 18, 2, hb);
        open = op_batch_of(0, OP_REC_OPEN, 0, 0, hb);
        CHECK(used > op_batch_of(0, OP_REC_INDEX, 18, 1, hb) && used == open);
        CHECK(op_batch_of(0, OP_REC_COMMIT0, 0, 0, hb) > open);
    }
    CHECK(gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS - 3 && gz_op_room(N[1].n, NULL) == GZ_NODE_MAX_CHANNELS - 1);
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
    /* a round the engine no longer holds is not known to be Live: nothing more is taken either */
    {
        size_t m2 = h_mark(&N[1]);
        op_round(1)->state = GZ_SIGN_ROUND_FREE;
        w_msg(1, &CT_LINK[1], 1032, w->scope, o1, n1);
        op_round(1)->state = GZ_SIGN_ROUND_ACTIVE;
        CHECK(h_said(&N[1], m2, "why=not-live") && ct_chan(1) && !ct_chan(1)->e.p.failed);   /* kills b9b3-unheld-taken */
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
            CHECK(k && k->ct.host_reserve == ct_chan(n)->ct.host_reserve && k->e.cfg.host_reserve == k->ct.host_reserve);
        }
        CHECK(op_channel_sends(SCRATCH, NSENT) == 0);
        ct_replay_end();
    }
}

/* channel_open's field 34, before its last (35, the slot, 3 bytes): of another length, or no receive index (the host's is 0), the journal is
 * corrupt. */
static void op_bad_field34(int n)
{
    int open = op_batch_of(n, OP_REC_OPEN, 0, 0, 0);
    gz_record_t *r = NULL;
    uint8_t *v, was[7];
    chp_chan_t *k;
    for (size_t i = 0; open >= 0 && i < N[n].batches[open].n; i++)
        if (N[n].batches[open].recs[i].type == OP_REC_OPEN) r = &N[n].batches[open].recs[i];
    CHECK(r && r->bytes.len > 6);
    if (!r) return;
    v = (uint8_t *)(uintptr_t)r->bytes.data + r->bytes.len - 7;
    CHECK(v[-2] == 34 && v[-1] == 4 && v[4] == 35 && v[5] == 1);
    memcpy(was, v, 4);
    gz_put_u32(v, n ? GZ_LOBBY_PAYOUT_INDEX_END : 1);
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);     /* kills b9b3-f34-range */
    ct_replay_end();
    memcpy(v, was, 4);
    memcpy(was, v, 7);
    v[-1] = 3;
    memmove(v + 3, v + 4, 3);
    r->bytes.len--;
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);     /* kills b9b3-f34-length */
    ct_replay_end();
    v[-1] = 4;
    memcpy(v, was, 7);
    r->bytes.len++;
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
    CHECK(!gz_node_payout_held(N[1].n));                           /* nothing will be paid by it. Kills payout-held-retired */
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
             op_round(1)->ack_refused && op_round(1)->state == GZ_SIGN_ROUND_UNFINISHED && CT_SG[1].signed_other == signs &&
             CT_NOW[1] == 0;
    CHECK(ok);                                                     /* kills b9b3-refusal-silent, b9b3-refused-kept, b9b3-refused-bound */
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
    {   /* HH-38 at O1: signed terms without a D this member may open under: refused, the round told, no channel */
        static const uint16_t no[] = {0, 1, 36, 143, 181, 1008, 65535};
        gz_node_t *c = N[1].n;
        gz_terms_outer_t *o = &c->slots[gz_route_slot_by_scope(c, w->scope)].lobby.m.terms;
        CHECK(o->claim_delay == CT_D);
        for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) {
            s0 = NSENT;
            m0 = h_mark(&N[1]);
            o->claim_delay = no[i];
            w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
            o->claim_delay = CT_D;
            op_refused_at_member(m0, s0, 0, "why=claim_delay", __LINE__);   /* kills cdelay-constant */
            op_member_again(&x0);
        }
    }
    CHECK(PAY_CALLS[1] == took);
    /* its own wallet: no key, or a key that does not pay the seat's payout script */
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
    /* the round is over, or refused, or given up by the host, or the lobby's next attempt is answered, while the
     * opening is partway: it ends at the next event, and the host's late O3 is signed for nothing */
    for (int v = 0; v <= 1; v++)
        for (int i = 0; i < 7; i++) {
            static const uint8_t st[] = {GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_DEAD, GZ_SIGN_ROUND_ABORTED, GZ_SIGN_ROUND_NOT_LIVE,
                                         GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_ACTIVE};
            gz_sign_round_t *r = op_round(1), *nx = &N[1].n->sign->rounds[0];
            static gz_sign_round_t was;
            w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
            CHECK(ct_chan(1) && ct_chan(1)->opening);
            was = *nx;
            r->state = st[i];
            r->ack_refused = i == 4;
            r->why = i == 5 ? GZ_SIGN_WHY_HOST_ABORT : 0;
            if (i == 6) {
                *nx = OP_MR;
                nx->id[0] ^= 0x70;
                nx->ever_partial = 0;
            }
            s0 = NSENT;
            m0 = h_mark(&N[1]);
            if (v) w_msg(1, &CT_LINK[1], 1028, w->scope, o3, n3);      /* kills b9b3-late-o3 */
            else w_tip(1, 1000);      /* kills b9b3-outlives-round, b9b3-abort-ignored (case 5), b9b3-next-ignored (case 6) */
            CHECK(h_said(&N[1], m0, "why=round") && !ct_chan(1) && op_idx(1)->state == 3 && CT_SG[1].signed_other == 0);
            CHECK(CT_NOW[1] == 0 && op_channel_sends(1, s0) == 0);
            if (ct_chan(1)) printf("  round case %d (%d) keeps its opening\n", i, v);
            *nx = was;
            op_flush();
            op_member_again(&x0);
        }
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
         gz_sign_reason(op_round(0)->why, 0) == 131 && gz_pset_has(&op_round(0)->blamed, OP_SEAT) && op_channel_sends(0, s0) == (int)signs && CT_NOW[0] == 0;
    CHECK(ok);                                                     /* kills b9b3-one-fails-all, b9b3-places-kept, b9b3-freed-bound */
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

/* Node 0 started on the journal as a real one is: what was saved before any opening (`pre` batches), then from `from`
 * on. These cases open one channel id again and again, which only a test can do, and a start refuses the second. */
static gz_status_t op_replay_case(size_t pre, size_t from, chp_chan_t **back)
{
    const size_t n = N[0].n_batches;
    h_batch_t *all = malloc(n * sizeof *all);
    gz_status_t st;
    CHECK(all && pre <= from && from <= n);
    memcpy(all, N[0].batches, n * sizeof *all);
    memmove(&N[0].batches[pre], &N[0].batches[from], (n - from) * sizeof *all);
    st = ct_replay(0, pre + (n - from), back);
    memcpy(N[0].batches, all, n * sizeof *all);
    free(all);
    return st;
}

/* The opening of a round this host runs, answered by a member whose accept_channel says another reserve than its join
 * (terms.md 4.2a, D-hostres-2): the round is not spent for it. The value is kept, once, after the channel_open it
 * belongs to, and the larger of the two is what the host offers up to, now and after a restart; an accept_channel the
 * engine does not take leaves nothing. */
static void op_reserve_said(const ct_world_t *w, const uint8_t *o2, size_t n2, size_t pre)
{
    const uint64_t join = N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.host_reserve;
    static const int64_t by[] = {1, 50001, -1};
    uint8_t b[1024];
    uint64_t said = 0;
    for (size_t i = 0; i < sizeof by / sizeof by[0]; i++)
        for (int refuses = 0; refuses <= 1; refuses++) {
            const size_t b0 = N[0].n_batches, m0 = h_mark(&N[0]);
            const uint64_t value = join + (uint64_t)by[i];   /* -1 under a join of none: the largest there is */
            const int had = ct_evidence(0, &said);
            size_t s0;
            chp_chan_t *k, *back;
            *op_round(0) = OP_HR;
            op_start();
            k = ct_chan(0);
            CHECK(k && k->opening && k->ct.host_reserve == join && k->e.cfg.host_reserve == join);
            if (!k) return;
            memcpy(b, o2, n2);
            ct_add(b, n2, 34, by[i]);
            CHECK(ct_u64(b, n2, 34) == value);
            s0 = NSENT;
            CT_SIGN_REFUSES = refuses;
            w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
            CT_SIGN_REFUSES = 0;
            if (refuses) {
                op_failed_at_host(m0, s0, 0, "why=engine", __LINE__);
                CHECK(ct_evidence(0, &said) == had && !h_said(&N[0], m0, "chan-reserve-differs"));
            } else {
                const uint64_t larger = value > join ? value : join;
                int open = op_batch_of(0, OP_REC_OPEN, 0, 0, b0);
                CHECK(!k->e.p.failed && k->opening && !k->unsaved && CT_SG[0].signed_other == 1);
                CHECK(h_said(&N[0], m0, "chan-reserve-differs"));              /* Kills hostres-op-settle */
                CHECK(ct_evidence(0, &said) == had + 1 && said == value);      /* Kills hostres-op-evidence */
                CHECK(k->said_have && k->e.cfg.host_reserve == larger && k->ct.host_reserve == join);
                CHECK(open >= 0 && op_batch_of(0, 0x00050024u, 0, 0, b0) >= open);
                CHECK(op_replay_case(pre, b0, &back) == GZ_OK && back);
                if (back) CHECK(back->said_have && back->said_reserve == value && back->ct.host_reserve == join);
                ct_replay_end();
                /* and the round ends here for the next case: its member's connection is gone */
                s0 = NSENT;
                w_peer(0, &CT_LINK[0], 0, 0, 0, 0);
                w_peer(0, &CT_LINK[0], 1, 0, 0, 0);
                CHECK(op_places(0) == 0 && op_channel_sends(0, s0) == 0);
            }
            op_flush();
            op_forget();
        }
}

static void op_host_hostile(const ct_world_t *w)
{
    uint8_t o1[1024], o2[1024], o4[1024], b[1024];
    static const struct { uint64_t field; int64_t by; const char *why; } bad[] = {
        {20, 1, "why=W"}, {26, 1000, "why=in_flight"}, {24, -1000, "why="},
    };   /* record 34, the member's reserve on the host, is no ground to refuse (D-hostres-2): op_reserve_said */
    static const uint64_t keys[] = {4, 8, 10, 16, 36};
    size_t s0, m0, n1, n2, n4, b0, pre;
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
    b0 = pre = N[0].n_batches;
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
    /* nothing of a channel whose channel_open was never saved is on record: a start could not read it */
    for (size_t q = b0; q < N[0].n_batches; q++)
        for (size_t z = 0; z < N[0].batches[q].n; z++)
            CHECK(N[0].batches[q].recs[z].type >> 16 != 5 || N[0].batches[q].recs[z].type == OP_REC_INDEX);   /* kills b9b3-unsaved-status */
    FORGET();
    BEGIN();
    op_round(0)->state = GZ_SIGN_ROUND_FAILED;                     /* its round over: a late answer is signed for nothing */
    w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);
    CHECK(op_places(0) == 0 && CT_SG[0].signed_other == 0 && op_channel_sends(0, s0) == 0 && CT_NOW[0] == 0);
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
    op_reserve_said(w, o2, n2, pre);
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
    {   /* HH-38 at the host: its own terms without a D a member may open under: no O1, the attempt fails */
        static const uint16_t no[] = {0, 36, 143, 181, 65535};
        gz_node_t *c = N[0].n;
        gz_terms_outer_t *o = &c->slots[gz_route_slot_by_scope(c, w->scope)].lobby.h.terms;
        CHECK(o->claim_delay == CT_D);
        for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) {
            memset(N[0].n->op_held, 0, 32);
            *op_round(0) = OP_HR;
            s0 = NSENT;
            m0 = h_mark(&N[0]);
            o->claim_delay = no[i];
            op_start();
            o->claim_delay = CT_D;
            CHECK(h_said(&N[0], m0, "why=claim_delay") && op_channel_sends(0, s0) == 0 && op_places(0) == 0);   /* kills cdelay-constant */
            CHECK(op_round(0)->state == GZ_SIGN_ROUND_FAILED && CT_SG[0].signed_other == 0);
            FORGET();
        }
    }
    {   /* it knows no tip, so not whether the stop date has passed: no O1 either */
        uint32_t tip = N[0].n->tip, used = 0;
        memset(N[0].n->op_held, 0, 32);
        *op_round(0) = OP_HR;
        N[0].n->tip = 0;
        s0 = NSENT;
        m0 = h_mark(&N[0]);
        for (uint32_t i = 0; i < CHP_IDX_MAX; i++) used -= N[0].n->chp->idx[i].used;
        op_start();
        for (uint32_t i = 0; i < CHP_IDX_MAX; i++) used += N[0].n->chp->idx[i].used;
        CHECK(used == 1);                                          /* one has failed: none is tried after it; kills b9b3-goes-on */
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
    CHECK(gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS);
    p->ch[1].used = 1;
    CHECK(gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS - 1);         /* kills b9b3-room */
    p->ch[1].used = 0;
}

/* When the host's places come back: never while a funding it signed can still be buried, whatever its round says;
 * then at once, also at a start. */
static void op_host_ends(const ct_world_t *w)
{
    gz_fund_t *f = N[0].n->fund;
    gz_fund_ended_t *e;
    gz_fund_factory_t *x = NULL;
    static gz_fund_factory_t was;
    static gz_fund_t none;                               /* this world's host has no wallet, so no funding engine of its own */
    int was_on = N[0].n->fund_on;
    if (!f) f = &none;
    N[0].n->fund = f;
    N[0].n->fund_on = 1;
    e = &f->ended[f->ended_next];
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)   /* what the lobby has planned of its own: put aside */
        if (f->fac[i].used && !memcmp(f->fac[i].scope, w->scope, 32)) f->fac[i].used = 0;
    x = &f->fac[0];
    was = *x;
    memset(x, 0, sizeof *x);
    x->used = 1;
    memcpy(x->scope, w->scope, 32);
    memcpy(x->funding.txid, op_round(0)->def.funding_txid, 32);
#define STAYS(l) do { op_start(); CHECK(op_places(0) == 3 && op_idx(0)->state == 2 && gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS - 3); \
        if (op_places(0) != 3) printf("  %s: not kept\n", l); } while (0)
    op_round(0)->tier_state[0] = GZ_SIGN_TIER_DONE;
    op_round(0)->state = GZ_SIGN_ROUND_FAILED;
    x->state = GZ_FUND_ST_BROADCAST;
    STAYS("signed and sent");                                      /* kills b9b3-signed-retired */
    x->state = GZ_FUND_ST_ABANDONED;
    STAYS("abandoned, and may be buried late");
    x->state = 0;
    x->signed_len = 1;
    STAYS("signed");                                               /* kills b9b3-signed-unseen */
    x->signed_len = 0;
    op_round(0)->state = GZ_SIGN_ROUND_DONE;
    STAYS("every ack in, its funding not signed yet");             /* kills b9b3-planned-retired */
    x->used = 0;
    memcpy(e->scope, w->scope, 32);
    f->ended_next = (f->ended_next + 1) % GZ_FUND_MAX_ENDED;
    f->n_ended++;
    e->state = GZ_FUND_ST_LIVE;
    STAYS("live");                                                 /* kills b9b3-live-retired */
#undef STAYS
    e->state = GZ_FUND_ST_FAILED;                                  /* its plan released, never signed (no exit plan, H1) */
    CHECK(gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS);       /* kills b9b3-released-kept */
    e->state = GZ_FUND_ST_DEAD;                                    /* or an input spent elsewhere and buried */
    CHECK(gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS);       /* kills b9b3-host-dead-kept */
    CHECK(zd_start(N[0].n) == GZ_OK);                              /* a start frees them before it binds anything */
    CHECK(op_places(0) == 0 && op_idx(0)->state == 3 && !zd_line("chan-bind-refused", "") && !zd_line("chan-resumed", ""));   /* kills b9b3-start-no-sweep */
    *x = was;
    N[0].n->fund = f == &none ? NULL : f;
    N[0].n->fund_on = was_on;
}

static void op_body_honest(const ct_world_t *w)
{
    op_honest(w);
    if (!ct_chan(0) || !ct_chan(1)) return;
    op_restarts(0);
    op_restarts(1);
    op_bad_field34(0);
    op_bad_field34(1);
    op_host_ends(w);
}
/* ---- one attempt after another (HH-33e, HH-33f) ------------------------------------------------------------------ */

/* The lobby's next attempt: a new tree on a new funding outpoint, its rounds as at R5 in the engines' last place, the
 * attempts before it kept as they are in the places below. */
static void op_next(const ct_world_t *w, uint8_t tag)
{
    uint8_t id[32];
    memset(id, tag, 32);
    memset(w->pr->funding_txid, tag, 32);
    if (ZD_SOLO) zd_solo_propose(w->pr, w->prm, w->di->crypto, w->pr->participants, w->scripts, w->di->outer);
    else CHECK(gz_tree_d2_propose(w->di, w->pr) == GZ_D2H_OK);
    w->in->distribution = w->pr->distribution;
    w->in->distribution_len = w->pr->distribution_len;
    w->in->round_id = id;
    for (int n = 0; n <= 1; n++) {
        gz_sign_round_t *r = op_round(n), *rs = N[n].n->sign->rounds;
        gz_rmsg_wr_t wr;
        uint8_t sig[64];
        size_t h, k;
        memmove(rs, rs + 1, (GZ_SIGN_MAX_ROUNDS - 1) * sizeof *rs);
        *r = n ? OP_MR : OP_HR;
        memcpy(r->id, id, 32);
        memcpy(r->def.funding_txid, id, 32);
        CHECK(zd_items(r, w->scripts) == r->def.n_items);
        h = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, w->scope);
        k = gz_rmsg_propose_encode(w->in, r->proposal + h, sizeof r->proposal - h);
        CHECK(h > 0 && k > 0);
        memset(sig, 0x14, 64);
        gz_rmsg_wr_init(&wr, r->proposal + h + k, sizeof r->proposal - h - k);
        gz_rmsg_put(&wr, GZ_RMSG_SIG_TYPE, sig, 64);
        r->proposal_len = (uint32_t)(h + k + wr.n);
    }
    memcpy(CT_ID, ZD_T.node[ZD_T.leaf_state[w->seat - 1]].txid, 32);
}

static int OP_KEEP;                    /* 1: the member's own round stays Complete, as when it hears nothing more of it */

/* Another member withholds: the attempt fails at the host once its results were combined, and for this member, whose
 * channel is stored, the round is Unfinished. */
static void op_withheld(void)
{
    gz_sign_round_t *h = op_round(0), *m = op_round(1);
    h->state = GZ_SIGN_ROUND_FAILED;
    h->tier_state[0] = GZ_SIGN_TIER_DONE;
    memset(h->have_final, 1, h->def.n_items);
    if (!OP_KEEP) {
        m->state = GZ_SIGN_ROUND_UNFINISHED;
        m->why = GZ_SIGN_WHY_HOST_ABORT;
    }
    op_start();
}

/* The member's node started again, as far as its channels go: its signer new, every engine set up again. */
static void op_member_restart(void)
{
    CT_NOW[1] = 0;
    memset(CT_HELD[1], 0, 32);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &N[1].n->chp->ch[i];
        if (!k->used) continue;
        if (k->active) k->snap = k->e.p;   /* one that is parked keeps what it was parked with */
        k->have_snap = 1;
        k->active = 0;
        memset(&k->e, 0, sizeof k->e);
    }
    CHECK(zd_start(N[1].n) == GZ_OK);
}

/* The funding engine's report on this attempt's funding. */
static void op_report(const ct_world_t *w, uint8_t kind, uint8_t tag)
{
    gz_fund_report_t rep;
    gz_action_list_t al;
    size_t mark = h_mark(&N[1]);
    memset(&rep, 0, sizeof rep);
    rep.kind = kind;
    memcpy(rep.scope, w->scope, 32);
    memset(rep.funding.txid, tag, 32);
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    CHECK(N[1].n->fund->cfg.hooks.report(N[1].n, &rep, &al) == GZ_OK);
    h_execute(&N[1], &al);
    post(1, mark);
    confirm(1);
}

/* This attempt's funding can never exist (C4(d)). */
static void op_dead(const ct_world_t *w, uint8_t tag) { op_report(w, GZ_FUND_R_DEAD, tag); }

/* One factory Live, and a channel of another lobby whose round is not known to be: at the start the payment engine has
 * the first, and never the second. An attempt after a Live one takes nothing from it. */
static void op_pay_one_live(void)
{
    chp_t *p = N[1].n->chp;
    chp_chan_t *live = NULL, *k = NULL;
    chp_idx_t *x = NULL, *y = NULL;
    gz_chw_file_t *file;
    gz_sign_round_t *r = NULL;
    uint32_t live_c;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used) live = &p->ch[i];
        else k = &p->ch[i];
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
        if (live && p->idx[i].used && !memcmp(p->idx[i].channel_id, live->channel_id, 32)) x = &p->idx[i];
        if (!p->idx[i].used) y = &p->idx[i];
    }
    CHECK(live && k && x && y);
    if (!live || !k || !x || !y) return;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (!memcmp(N[1].n->sign->rounds[i].id, x->round_id, 32)) r = &N[1].n->sign->rounds[i];
    CHECK(r != NULL);
    if (!r) return;
    r->state = GZ_SIGN_ROUND_LIVE;
    live->live.have = 1;                                           /* as its own funding's report saves it (gz_op_live) */
    live->live.alias = 0x51;
    live_c = live->c;
    file = live->file + (k - live);                                /* the slots' files, side by side (take_slot) */
    *y = *x;
    *k = *live;
    k->file = file;
    memset(&k->live, 0, sizeof k->live);
    y->scope[0] ^= 1;
    k->scope[0] ^= 1;
    k->leaf[k->leaf_len - 4] ^= 1;                                 /* another leaf, by its lock time */
    gz_tx_txid(k->leaf, k->leaf_len, k->channel_id);
    memcpy(y->channel_id, k->channel_id, 32);
    memcpy(k->chan_txid, k->channel_id, 32);                       /* a leaf pair's: output 0 of the leaf its id names */
    y->c = k->c = 200;
    gz_chw_init(k->file, k->chan_txid, k->chan_vout);
    op_member_restart();
    CHECK(live->active && k->active && p->pay_ready);              /* the Live one bound before any newer attempt; kills b9b3-start-live-last */
    CHECK(p->pcfg.ch[live - p->ch].e == &live->e && p->pcfg.ch[k - p->ch].e == &p->dead);   /* kills b9b3-pay-setup */
    CHECK(op_reserve() == 0 && live->active && live->c == live_c); /* its signer stays its own; kills b9b3-live-parked */
}

/* HH-33e, f: a member that finishes its opening and withholds its ack, attempt after attempt. The host never signed a
 * funding, so its places are free at once; this honest member keeps each channel whose commitment 0 it stored, and
 * still takes part in the next attempt, until its places are used up: then it answers no ready check, so it is not
 * named for an attempt it could not finish. */
static void op_attempts(const ct_world_t *w)
{
    uint8_t ids[GZ_NODE_MAX_CHANNELS][32];
    int slot_i;
    op_world(w);
    slot_i = gz_route_slot_by_scope(N[1].n, w->scope);
    for (int a = 0; a < (int)GZ_NODE_MAX_CHANNELS; a++) {
        size_t m0 = h_mark(&N[1]);
        chp_chan_t *k;
        if (a) {
            op_next(w, (uint8_t)(0x40 + a));
            CHECK(op_reserve() == 1);                              /* its signer holds the new attempt's tree; kills b9b3-no-park */
            CHECK(h_said(&N[1], m0, "chan-parked") && !h_said(&N[1], m0, "chan-hold-missing"));
        }
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
        k = ct_chan(1);
        CHECK(k && k->active && !k->opening && k->e.p.own_n == 0 && CT_NOW[1] == 1 && gz_chp_commit0(N[1].n, op_round(1), NULL) == 1);
        CHECK(op_idx(0) && op_idx(0)->state == 2 && op_places(0) == 3 && op_places(1) == (uint32_t)a + 1);
        if (!k) return;
        memcpy(ids[a], CT_ID, 32);
        op_withheld();
        CHECK(op_places(0) == 0 && op_idx(0)->state == 3 && gz_op_room(N[0].n, NULL) == GZ_NODE_MAX_CHANNELS && CT_NOW[0] == 0);   /* kills b9b3-host-kept */
        CHECK(op_idx(1)->state == 2 && ct_chan(1));                /* its commitment 0 may still be needed */
        for (int b = 0; b <= a; b++) {
            chp_chan_t *o = NULL;
            for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
                if (N[1].n->chp->ch[i].used && !memcmp(N[1].n->chp->ch[i].channel_id, ids[b], 32)) o = &N[1].n->chp->ch[i];
            CHECK(o && o->active == (b == a) && (b == a || (o->have_snap && o->snap.own_n == 0)));   /* kills b9b3-park-unsnapped */
        }
        if (a != 1) op_member_restart();                           /* killed and started between two attempts; once it runs on, so the next parks what this run signed */
        CHECK(CT_NOW[1] == 1 && ct_chan(1) && ct_chan(1)->active && !memcmp(CT_HELD[1], op_round(1)->id, 32));   /* kills b9b3-start-oldest */
        CHECK(!zd_line("chan-terms-refused", "") && !zd_line("chan-bind-refused", "") && !zd_line("chan-open-failed", ""));
        CHECK(N[1].n->chp->pay_on && !N[1].n->chp->pay_ready);     /* no payment over an unfunded factory; kills b9b3-pay-resumed */
        CHECK(op_places(1) == (uint32_t)a + 1);
        CHECK(gz_op_member_full(N[1].n, w->scope) == (a + 1 == (int)GZ_NODE_MAX_CHANNELS));   /* kills b9b3-member-room */
        CHECK(N[1].n->slots[slot_i].lobby.m.budget.blocked(N[1].n->slots[slot_i].lobby.m.budget.ctx, w->scope) ==
              (a + 1 == (int)GZ_NODE_MAX_CHANNELS));               /* kills b9b3-ready-when-full */
    }
    op_next(w, 0x60);
    CHECK(N[1].n->sign->cfg.may_take(N[1].n->sign->cfg.hook_ctx, op_round(1)) == 0);   /* nor a proposal; kills b9b3-take-when-full */
    /* the first attempt's funding input spent elsewhere and buried: its place, and no other's, is free again */
    {
        uint32_t c0 = 0, un = CT_SG[1].unbound;
        op_dead(w, 0x3d);
        CHECK(op_places(1) == GZ_NODE_MAX_CHANNELS - 1 && !gz_op_member_full(N[1].n, w->scope));   /* kills b9b3-dead-kept */
        for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
            const chp_idx_t *x = &N[1].n->chp->idx[i];
            if (x->used && !memcmp(x->channel_id, ids[0], 32)) c0 = x->state == 3 ? x->c : 0;
        }
        CHECK(c0 > 0 && op_batch_of(1, OP_REC_INDEX, 18, 3, 0) < 0);   /* retired on record; CT_ID is another's */
        op_dead(w, 0x3d);                                          /* told twice: nothing more */
        CHECK(op_places(1) == GZ_NODE_MAX_CHANNELS - 1 && CT_SG[1].unbound == un);
        CHECK(N[1].n->sign->cfg.may_take(N[1].n->sign->cfg.hook_ctx, op_round(1)) == 1);
        CHECK(op_reserve() == 1 && op_idx(1) && op_idx(1)->c > c0);   /* the index is never given again */
    }
    op_pay_one_live();
    CHECK(gz_node_error_status(N[0].n) == GZ_OK && gz_node_error_status(N[1].n) == GZ_OK);
}

/* ---- several completed attempts on one journal (HH-33i; docs/notes/d2-open.md 6.4) -------------------------------- */

/* The restarted node has a signer of its own: the running one's hold and binds are as they were after it. */
static uint32_t OP_NOW;
static uint8_t OP_HELD[32];
static gz_status_t op_replay(int n, size_t upto, chp_chan_t **k)
{
    OP_NOW = CT_NOW[n];
    memcpy(OP_HELD, CT_HELD[n], 32);
    CT_NOW[n] = 0;
    memset(CT_HELD[n], 0, 32);
    return ct_replay(n, upto, k);
}
static void op_replay_end(void)
{
    ct_replay_end();
    CT_NOW[1] = OP_NOW;
    memcpy(CT_HELD[1], OP_HELD, 32);
}

static xs_att_t *op_att(int n, uint8_t tag)   /* node n's payouts of the attempt funded by `tag` */
{
    for (size_t i = 0; i < N[n].n->xs_att_cap; i++) {
        xs_att_t *a = (xs_att_t *)(void *)((uint8_t *)N[n].n->xs_mem + GZ_NODE_EXIT_PLANS * N[n].n->xs_stride +
                                           i * N[n].n->xs_att_stride);
        if (a->used && a->held.funding.txid[0] == tag) return a;
    }
    return NULL;
}

/* The exit engine of node n shows the attempt `tag`: its plan and its payouts, and no other's. */
static void op_shows(const ct_world_t *w, int n, uint8_t tag, int payouts)
{
    const gz_xe_t *x = gz_xs_find(N[n].n, w->scope);
    CHECK(x && x->have_plan && x->plan.funding.txid[0] == tag && !x->started);
    CHECK(x && x->have_held == payouts);
    if (x && x->have_held)
        CHECK(x->held.funding.txid[0] == tag && gz_xe_payouts_fit(x, &x->plan, &x->held));   /* kills b9b3-plan-any-payouts */
}

static void op_finals(const ct_world_t *w)   /* the member's own items' final signatures, held */
{
    gz_sign_round_t *r = op_round(1);
    zd_sign(r, w->scripts);
    for (uint16_t i = 0; i < r->def.n_items; i++)
        for (uint8_t k = 1; k < r->def.items[i].n_signers; k++)
            if (r->def.items[i].signers[k] == r->me) r->have_final[i] = 1;
}

/* The world's rounds are signed by keys of their own: the seat's, while a plan is made; called again, the wallet's. */
static void op_own_key(const ct_world_t *w, int n)
{
    static uint8_t was[33];
    uint8_t *k = N[n].n->slots[gz_route_slot_by_scope(N[n].n, w->scope)].lobby.m.factory_key;
    if (memcmp(k, w->pr->participants[w->seat].factory_key, 33) != 0) {
        memcpy(was, k, 33);
        memcpy(k, w->pr->participants[w->seat].factory_key, 33);
    } else {
        memcpy(k, was, 33);
    }
}

/* The ack's batch of this member's round, as its signing engine saves it: payouts_held with what the hook gives, then
 * exit_plan (sg_join_saves), here a batch of its own, so that a cut between them is seen too. Without `plan`: the
 * payouts alone, as a version saved them that kept the first attempt's plan. */
static int op_complete(const ct_world_t *w, int plan)
{
    gz_sign_round_t *r = op_round(1);
    gz_record_t recs[4];
    gz_action_list_t al;
    gz_action_t a;
    size_t mark = h_mark(&N[1]);
    op_finals(w);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    r->why = 0;
    memset(recs, 0, sizeof recs);
    if (zd_held(N[1].n, r, recs) != 1) return 0;
    CHECK(zd_held(N[1].n, r, recs) == 1);                          /* asked again: the same place */
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = recs;
    a.u.save.n_records = 1;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    CHECK(gz_action_list_add(&al, &a) == GZ_OK);
    if (plan) {
        op_own_key(w, 1);
        CHECK(gz_xs_plan_at_ack(N[1].n, w->scope, &al) == GZ_OK);
        op_own_key(w, 1);
    }
    h_execute(&N[1], &al);
    post(1, mark);
    confirm(1);
    return 1;
}

/* A start from the member's first `upto` batches: it starts, with the payouts of each attempt whose batch is whole. */
static void op_cut(const ct_world_t *w, size_t upto)
{
    chp_chan_t *k;
    uint32_t held = 0, got = 0;
    uint8_t last = 0, plan = 0;
    for (size_t b = 0; b < upto; b++)
        for (size_t i = 0; i < N[1].batches[b].n; i++) {
            const gz_record_t *r = &N[1].batches[b].recs[i];
            gz_bytes_t f;
            if (r->type == GZ_XE_REC_PAYOUTS_HELD && gz_rec_find(r->bytes, 2, &f) == 1) held++, last = f.data[0];
            if (r->type == GZ_XE_REC_PLAN && gz_rec_find(r->bytes, 4, &f) == 1) plan = f.data[0];
        }
    CHECK(op_replay(1, upto, &k) == GZ_OK);                        /* kills b9b3-one-attempt */
    if (N[SCRATCH].n && gz_node_error_status(N[SCRATCH].n) == GZ_OK) {
        for (size_t i = 0; i < N[SCRATCH].n->xs_att_cap; i++) {
            const xs_att_t *a = (const xs_att_t *)(const void *)((uint8_t *)N[SCRATCH].n->xs_mem + GZ_NODE_EXIT_PLANS * N[SCRATCH].n->xs_stride +
                                                                 i * N[SCRATCH].n->xs_att_stride);
            got += a->used != 0;
            for (size_t j = 0; a->used && j < a->held.n; j++)
                if (a->held.p[j].kind == GZ_PAYOUT_DISTRIBUTION) CHECK(!memcmp(a->held.p[j].spent.txid, a->held.funding.txid, 32));
        }
        CHECK(got == held);
        if (plan) op_shows(w, SCRATCH, plan, 1);
        (void)last;
    }
    op_replay_end();
}

/* A journal with one more record at its end: how the start ends. */
static int OP_DROPPED;             /* op_load_with: the start locked the lobby and dropped its exit */
static gz_status_t op_load_with(uint32_t type, const uint8_t *b, size_t n)
{
    chp_chan_t *k;
    gz_status_t st;
    h_batch_t *t = &N[1].batches[N[1].n_batches];
    gz_record_t rec;
    h_batch_t keep = *t;
    *t = N[1].batches[N[1].n_batches - 1];
    rec.type = type;
    rec.bytes.data = b;
    rec.bytes.len = n;
    t->recs = &rec;
    t->n = 1;
    t->id.sequence++;
    st = op_replay(1, N[1].n_batches + 1, &k);
    OP_DROPPED = st == GZ_OK && N[SCRATCH].n->vs.n_dropped == 1 && !gz_xs_find(N[SCRATCH].n, N[SCRATCH].n->vs.dropped[0]);
    *t = keep;
    op_replay_end();
    return st;
}

static const gz_record_t *op_rec(uint32_t type, uint8_t tag)   /* the first of its funding */
{
    for (size_t b = 0; b < N[1].n_batches; b++)
        for (size_t i = 0; i < N[1].batches[b].n; i++) {
            const gz_record_t *r = &N[1].batches[b].recs[i];
            gz_bytes_t f;
            if (r->type == type && gz_rec_find(r->bytes, type == GZ_XE_REC_PLAN ? 4 : 2, &f) == 1 && f.data[0] == tag) return r;
        }
    return NULL;
}

/* `old`: the wallet of a version that saved the first attempt's plan alone (review C of #439, H-1): the payouts of all,
 * and it could not start again. */
static void op_saves(const ct_world_t *w, int old)
{
    static const uint8_t tag[GZ_NODE_MAX_CHANNELS + 1] = {0x3d, 0x71, 0x72, 0x73, 0x74};
    uint32_t left;
    size_t from;
    op_world(w);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
    N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
    CT_XMEM = calloc(1, gz_node_exit_size());
    CHECK(gz_xs_init(N[1].n) == GZ_OK && N[1].n->xs_att_cap == XS_ATTEMPTS);
    N[1].n->xs_att_cap = GZ_NODE_MAX_CHANNELS;                     /* so that four attempts fill it */
    from = N[1].n_batches;
    for (int a = 0; a < 3; a++) {
        if (a) {
            op_next(w, tag[a]);
            CHECK(op_reserve() == 1);
        }
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
        CHECK(op_complete(w, !(old && a)) == 1);
        for (int b = 0; b <= a; b++) CHECK(op_att(1, tag[b]) && op_att(1, tag[b])->have_plan == !(old && b));
        op_shows(w, 1, old ? tag[0] : tag[a], 1);                  /* kills b9b3-first-plan-stays, b9b3-older-round-plan */
        for (size_t b = from; b <= N[1].n_batches; b++) op_cut(w, b);   /* killed at every write, and started after each */
        from = N[1].n_batches;
        op_withheld();                                             /* another's ack never came: the host goes on */
    }
    if (OP_KEEP) goto done;
    if (old) {   /* started again: the newest attempt's plan is made at the next tip, and saved */
        chp_chan_t *k;
        gz_sign_round_t keep = *op_round(1);
        CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK);
        op_shows(w, SCRATCH, tag[0], 1);
        CHECK(h_said(&N[SCRATCH], 0, "exit-attempt scope="));
        keep.state = GZ_SIGN_ROUND_COMPLETE;
        N[SCRATCH].n->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1] = keep;
        op_own_key(w, SCRATCH);
        w_tip(SCRATCH, 1001);
        op_shows(w, SCRATCH, tag[2], 1);                           /* kills b9b3-no-plan-wanted */
        op_replay_end();
        goto done;
    }
    /* the newest is not the one funded: each attempt's own plan and payouts, whichever goes Live, and after a start */
    for (int live = 0; live < 3; live++) {
        chp_chan_t *k;
        gz_fund_report_t rep;
        CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK);
        memset(&rep, 0, sizeof rep);
        memset(rep.funding.txid, tag[live], 32);
        {
            gz_action_list_t al;
            size_t mark = h_mark(&N[SCRATCH]);
            gz_action_list_init(&al, N[SCRATCH].slots, GZ_NODE_LIST_ACTIONS, N[SCRATCH].bytes, GZ_NODE_LIST_BYTES);
            CHECK(gz_c_exit_live_scope(N[SCRATCH].n, w->scope, &rep.funding, &al) == GZ_OK);
            h_execute(&N[SCRATCH], &al);
            post(SCRATCH, mark);
            confirm(SCRATCH);
        }
        op_shows(w, SCRATCH, tag[live], 1);                        /* kills b9b3-attempt-any */
        op_replay_end();
    }
    /* what is damage stays damage: no start is refused for it (journal.md 9.4), and the lobby has no exit here */
    {
        const gz_record_t *h0 = op_rec(GZ_XE_REC_PAYOUTS_HELD, tag[0]), *h2 = op_rec(GZ_XE_REC_PAYOUTS_HELD, tag[2]);
        const gz_record_t *p2 = op_rec(GZ_XE_REC_PLAN, tag[2]);
        uint8_t *bad;
        CHECK(h0 && h2 && p2);
        if (!h0 || !h2 || !p2) return;
        CHECK(op_load_with(GZ_XE_REC_PAYOUTS_HELD, h0->bytes.data, h0->bytes.len) == GZ_OK && OP_DROPPED);   /* doubled: an older one's */
        CHECK(op_load_with(GZ_XE_REC_PAYOUTS_HELD, h2->bytes.data, h2->bytes.len) == GZ_OK && OP_DROPPED);   /* the newest's; kills b9b3-attempt-twice */
        bad = malloc(h2->bytes.len);
        memcpy(bad, h2->bytes.data, h2->bytes.len);
        bad[h2->bytes.len / 2] ^= 1;
        CHECK(op_load_with(GZ_XE_REC_PAYOUTS_HELD, bad, h2->bytes.len) == GZ_OK && OP_DROPPED);
        free(bad);
        /* the plan of an attempt whose saved payouts are of another member's path, or the other way about */
        {
            gz_xe_held_t *h = calloc(1, sizeof *h);
            xs_att_t *a = op_att(1, tag[2]);
            uint8_t *enc = malloc(sizeof *h);
            gz_record_t swap;
            size_t n;
            CHECK(gz_xe_held_decode(h2->bytes.data, h2->bytes.len, h) && a);
            h->member ^= 1;
            n = gz_xe_held_encode(h, enc, sizeof *h);
            swap = *h2;
            CHECK(n == h2->bytes.len);
            memcpy((void *)(uintptr_t)h2->bytes.data, enc, n);     /* its own ack's batch, damaged */
            {
                chp_chan_t *k;
                /* journal.md 9.4: no start is refused for it: the lobby has no exit here, and is said to have none */
                CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK && gz_vs_dropped(N[SCRATCH].n, w->scope) &&
                      !gz_xs_find(N[SCRATCH].n, w->scope));   /* kills b9b3-plan-unfit */
                op_replay_end();
            }
            h->member ^= 1;
            n = gz_xe_held_encode(h, (uint8_t *)(uintptr_t)swap.bytes.data, swap.bytes.len);
            CHECK(n == swap.bytes.len);
            free(enc);
            free(h);
        }
    }
    /* an exit started on one attempt: its own plan and payouts stay, another's record is kept beside them */
    {
        chp_chan_t *k;
        gz_xe_t *x;
        const gz_record_t *h0 = op_rec(GZ_XE_REC_PAYOUTS_HELD, tag[0]), *h1 = op_rec(GZ_XE_REC_PAYOUTS_HELD, tag[1]);
        size_t b = 0;
        while (b < N[1].n_batches && N[1].batches[b].recs != h1) b++;
        CHECK(h0 && h1 && op_replay(1, b, &k) == GZ_OK && (x = gz_xs_find(N[SCRATCH].n, w->scope)) != NULL);
        x = gz_xs_find(N[SCRATCH].n, w->scope);
        if (h0 && h1 && x) {
            gz_batch_id_t at = {1, 999};
            gz_xe_held_t *h = calloc(1, sizeof *h);
            uint8_t *enc = malloc(sizeof *h);
            gz_record_t bad = {GZ_XE_REC_PAYOUTS_HELD, {enc, 0}};
            /* a plan first and then its payouts, the older order: taken when they are its own, else damage */
            CHECK(gz_xe_held_decode(h0->bytes.data, h0->bytes.len, h));
            h->member ^= 1;
            bad.bytes.len = gz_xe_held_encode(h, enc, sizeof *h);
            op_att(SCRATCH, tag[0])->used = 0;
            CHECK(bad.bytes.len && gz_xs_load(N[SCRATCH].n, &bad, at) == GZ_ERR_CORRUPT);   /* kills b9b3-payouts-unfit */
            free(enc);
            free(h);
            for (size_t i = 0; i < N[SCRATCH].n->xs_att_cap; i++) if (op_att(SCRATCH, tag[0])) op_att(SCRATCH, tag[0])->used = 0;
            CHECK(gz_xe_use_payouts(x, NULL) && gz_xs_load(N[SCRATCH].n, h0, at) == GZ_OK && x->have_held);
            x->started = 1;
            CHECK(gz_xs_load(N[SCRATCH].n, h1, at) == GZ_OK && op_att(SCRATCH, tag[1]) != NULL);   /* kills b9b3-started-refuses */
            CHECK(x->have_held && x->held.funding.txid[0] == tag[0] && x->plan.funding.txid[0] == tag[0]);
            op_att(SCRATCH, tag[0])->used = 0;
            CHECK(gz_xs_load(N[SCRATCH].n, h0, at) == GZ_ERR_CORRUPT);   /* its own, after its start; kills b9b3-payouts-after-start */
        }
        op_replay_end();
    }
    /* every place taken: the next one's payouts have none, so it is not acked, and nothing kept is forgotten; once the
     * first attempt is Dead its place is the next's, here and after a start */
    {
        /* one of the lobby's channels still opening, or Live: its signer is not let go (review C of #439, L-1) */
        chp_chan_t *k = ct_chan(1);
        gz_sign_round_t *r = op_round(1);
        const gz_outpoint_t o0 = {{0}, 0};
        gz_outpoint_t o = o0;
        op_gone_t gone = {w->scope, &o, NULL};
        gz_action_list_t al;
        uint8_t was = r->state;
        memset(o.txid, tag[2], 32);
        gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(k && k->active);
        o.vout = 1;                                                /* another output of the same transaction is another's */
        CHECK(gz_op_gone(N[1].n, &gone, &al) == GZ_OK && ct_chan(1) == k && op_idx(1)->state == 2);   /* kills b9b3-gone-any-vout */
        o.vout = 0;
        r->state = GZ_SIGN_ROUND_LIVE;
        CHECK(gz_op_gone(N[1].n, &gone, &al) == GZ_OK && ct_chan(1) == k && op_idx(1)->state == 2);   /* kills b9b3-gone-live */
        r->state = was;
        op_next(w, tag[3]);
        if (k) {
            k->opening = 1;
            CHECK(op_reserve() == 0 && k->active);                 /* kills b9b3-opening-parked */
            k->opening = 0;
        }
    }
    CHECK(op_reserve() == 1);
    op_start();
    for (int i = 0; i < 8; i++) w_turn();
    CHECK(op_complete(w, 1) == 1);
    op_withheld();
    op_next(w, tag[4]);
    op_finals(w);
    {
        gz_record_t recs[4];
        CHECK(zd_held(N[1].n, op_round(1), recs) == 0);            /* kills b9b3-attempt-forgotten, b9b3-attempt-not-kept */
        for (int b = 0; b < 4; b++) CHECK(op_att(1, tag[b]) != NULL);
        op_dead(w, tag[0]);
        op_shows(w, 1, tag[3], 1);
        CHECK(op_reserve() == 1);
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
        CHECK(op_complete(w, 1) == 1);
    }
    CHECK(!op_att(1, tag[0]) && op_att(1, tag[1]) && op_att(1, tag[4]));
    {
        chp_chan_t *k;
        /* the engine's rounds are the test's own, so its journal cannot know the one it says is Dead */
        for (size_t b = 0; b < N[1].n_batches; b++)
            if (N[1].batches[b].n == 1 && N[1].batches[b].recs[0].type == GZ_SIGN_REC_ROUND_ENDED) {
                free((void *)(uintptr_t)N[1].batches[b].recs[0].bytes.data);
                N[1].batches[b].n = 0;
            }
        CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK);          /* kills b9b3-dead-attempt-kept */
        CHECK(!op_att(SCRATCH, tag[0]) && op_att(SCRATCH, tag[1]) && op_att(SCRATCH, tag[4]));
        op_replay_end();
    }
    /* the lobby's exit over: every place of it can be another lobby's */
    {
        const gz_record_t *h1 = op_rec(GZ_XE_REC_PAYOUTS_HELD, tag[1]);
        gz_xe_held_t *h = calloc(1, sizeof *h);
        gz_action_list_t al;
        size_t mark = h_mark(&N[1]);
        CHECK(h1 && gz_xe_held_decode(h1->bytes.data, h1->bytes.len, h));
        h->scope[0] ^= 1;
        CHECK(gz_xs_hold_attempt(N[1].n, h) == 0);
        gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(gz_xs_end_void(N[1].n, w->scope, &al) == GZ_OK);
        h_execute(&N[1], &al);
        post(1, mark);
        confirm(1);
        CHECK(gz_xs_hold_attempt(N[1].n, h) == 1);                 /* kills b9b3-ended-attempt-kept */
        free(h);
    }
done:
    left = op_places(1);
    CHECK(left > 0 && gz_node_error_status(N[1].n) == GZ_OK);
    free(CT_XMEM);
    CT_XMEM = NULL;
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = N[1].n->xs_mem = NULL;
    N[1].n->xs_cap = N[1].n->xs_att_cap = 0;
    memset(N[1].n->xs_used, 0, sizeof N[1].n->xs_used);
}

static void op_body_saves(const ct_world_t *w) { op_saves(w, 0); }
static void op_body_saves_old(const ct_world_t *w) { op_saves(w, 1); }
static void op_body_saves_kept(const ct_world_t *w) { OP_KEEP = 1; op_saves(w, 0); OP_KEEP = 0; }
static void op_body_attempts(const ct_world_t *w) { op_attempts(w); }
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

#include "chan_exit_choice.h" /* whose exit starts at the end date, of several completed attempts */

static void test_chan_opening(void)
{
    for (uint32_t seat = 1; seat <= 3; seat++) {
        CT_BODY = op_body_honest;
        zd_gate_at(seat);
    }
    CT_BODY = op_body_honest;
    CT_BEFORE_JOIN = ct_require_reserve;   /* the same opening with the host reserve required at its join */
    zd_gate_at(1);
    CT_BEFORE_JOIN = NULL;
    CT_D = W_CLAIM_DELAY = 180;   /* the longest D T1's life allows: the round's opening again under it (term 44) */
    CT_BODY = op_body_honest;
    zd_gate_at(2);
    CT_D = W_CLAIM_DELAY = 144;
    CT_BODY = op_body_failed;
    zd_gate_at(1);
    CT_BODY = op_body_attempts;
    zd_gate_at(2);
    CT_BODY = op_body_saves;
    zd_gate_at(2);
    CT_BODY = op_body_saves_old;
    zd_gate_at(1);
    CT_BODY = op_body_saves_kept;
    zd_gate_at(1);
    CT_BODY = ea_body;
    zd_gate_at(2);
    CT_BODY = op_body_member;
    zd_gate_at(2);
    CT_BODY = op_body_host;
    zd_gate_at(3);
    CT_BODY = NULL;
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);
    op_begin_room();
}

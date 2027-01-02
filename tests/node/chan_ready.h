/* channel_ready at Live (docs/notes/d2-open.md 3.2 R9; channel.md 8.2; messages.md 14.3; core/node/chanpart.c).
 * Included by test_node_lobby.c after chan_opening.h, whose world it runs in: a host and a member, whole nodes, on one
 * design-2 round, their channel opened inside it, and then its funding buried at each side's own chain view. */

/* This world's host has no wallet, so no funding engine of its own (nor has one started again from its journal): an
 * empty one, with the node's own hooks, for the guard and its reports. */
static gz_fund_t RD_FUND[NN];
static void rd_fund(int n)
{
    if (N[n].n->fund) return;
    memset(&RD_FUND[n], 0, sizeof RD_FUND[n]);
    RD_FUND[n].cfg.hooks = N[1].n->fund->cfg.hooks;
    N[n].n->fund = &RD_FUND[n];
    N[n].n->fund_on = 1;
}
static void rd_fund_end(int n)
{
    if (N[n].n->fund != &RD_FUND[n]) return;
    N[n].n->fund = NULL;
    N[n].n->fund_on = 0;
}

static int RD_GUARD_AT;   /* the guard's place: a second factory of the same nodes has its own */
/* Node n's funding engine: the factory funded by `tag` in state g (GZ_FUND_G_*; 0: no longer under the guard). */
static void rd_guard(int n, const ct_world_t *w, uint8_t tag, uint8_t g)
{
    gz_fund_guard_t *q;
    rd_fund(n);
    q = &N[n].n->fund->guard[RD_GUARD_AT];
    memset(q, 0, sizeof *q);
    if (!g) return;
    q->used = 1;
    q->state = g;
    q->seq = 1;
    q->n_in = 1;
    q->depth = q->conf = 3;
    q->conf_known = 1;
    memcpy(q->scope, w->scope, 32);
    memset(q->funding.txid, tag, 32);
}

static size_t rd_guard_rec(uint8_t *b, const uint8_t scope[32], uint8_t state);
/* 1: the member's Live report comes with the funding engine's own record of it ahead of it in the step's list, as
 * gz_fund_handle saves it. The channel's record is the very next save, with nothing between the two: one batch. */
static int RD_REC;
static void rd_report(int n, const ct_world_t *w, uint8_t kind, uint8_t tag)
{
    gz_fund_report_t rep;
    gz_action_list_t al;
    size_t mark = h_mark(&N[n]);
    memset(&rep, 0, sizeof rep);
    rep.kind = kind;
    memcpy(rep.scope, w->scope, 32);
    memset(rep.funding.txid, tag, 32);
    gz_action_list_init(&al, N[n].slots, GZ_NODE_LIST_ACTIONS, N[n].bytes, GZ_NODE_LIST_BYTES);
    if (RD_REC && n == 1) {
        uint8_t b[256];
        gz_record_t rec = {GZ_FUND_REC_GUARD, {b, 0}};
        gz_action_t a;
        rec.bytes.len = rd_guard_rec(b, w->scope, GZ_FUND_G_LIVE);
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_SAVE;
        a.u.save.records = &rec;
        a.u.save.n_records = 1;
        CHECK(gz_action_list_add(&al, &a) == GZ_OK);
    }
    CHECK(N[n].n->fund->cfg.hooks.report(N[n].n, &rep, &al) == GZ_OK);
    if (RD_REC && n == 1)
        CHECK(al.count > 1 && al.slots[1].kind == GZ_ACTION_SAVE && al.slots[1].u.save.n_records == 1 &&
              al.slots[1].u.save.records[0].type == 0x00050026u);   /* kills op2-live-own-batch */
    h_execute(&N[n], &al);
    post(n, mark);
    confirm(n);
}

/* Node n's chain view finds the funding `tag` buried: Live, as the funding engine says it in one step on a tip. */
static void rd_live(int n, const ct_world_t *w, uint8_t tag)
{
    rd_guard(n, w, tag, GZ_FUND_G_LIVE);
    rd_report(n, w, GZ_FUND_R_LIVE, tag);
    w_tip(n, 1001);
}

/* The two nodes that play the host and the member (0 and 1, or SCRATCH once started again), and what each sent the
 * other, carried here by hand: RD_AT is the next message on its way. */
static int RD_H, RD_M;
static size_t RD_AT;

static int rd_mine(const wsent_t *m)   /* a channel message between these two */
{
    if (m->kind < 1024 || m->kind > 1052) return 0;
    return m->node == RD_M || (m->node == RD_H && !memcmp(m->to, CT_LINK[0].remote.key, 33));
}

static void rd_give(const wsent_t *m)
{
    if (m->node == RD_H) w_msg(RD_M, &CT_LINK[1], m->kind, m->scope, m->rec, m->len);
    else w_msg(RD_H, &CT_LINK[0], m->kind, m->scope, m->rec, m->len);
}

static void rd_pump(void)
{
    int n = 0;
    for (; RD_AT < NSENT && n < 400; n++) {
        static wsent_t m;
        m = SENT[RD_AT++];
        if (rd_mine(&m)) rd_give(&m);
    }
    CHECK(n < 400);
    op_flush();
}

static void rd_down(void)
{
    if (ALIVE[RD_H]) w_peer(RD_H, &CT_LINK[0], 0, 0, 0, 0);
    if (ALIVE[RD_M]) w_peer(RD_M, &CT_LINK[1], 0, 1, 0, 0);
    RD_AT = NSENT;                                                 /* what was on its way is lost */
}

static void rd_up(void)
{
    NOW += 60000;
    w_peer(RD_H, &CT_LINK[0], 1, 0, 0, 0);
    w_peer(RD_M, &CT_LINK[1], 1, 1, 0, 0);
}

static size_t rd_last(int n, size_t from, uint16_t kind)   /* the last such message node n sent, + 1; 0 none */
{
    size_t at = 0;
    for (size_t i = from; i < NSENT; i++) if (SENT[i].node == n && SENT[i].kind == kind) at = i + 1;
    return at;
}

/* The payment address in the host's channel_ready, from SENT[from]; 0 when it sent none. */
static uint64_t rd_alias(size_t from)
{
    size_t at = rd_last(RD_H, from, 1032);
    gz_bytes_t v;
    if (!at || gz_rec_find((gz_bytes_t){SENT[at - 1].rec, SENT[at - 1].len}, 8, &v) != 1 || v.len != 8) return 0;
    return gz_get_u64(v.data);
}

static int rd_paid(int n, const chp_chan_t *k)   /* node n's payment engine carries this channel */
{
    const chp_t *p = N[n].n->chp;
    return p->pay_on && p->pay_ready && p->pcfg.ch[k - p->ch].e == &k->e;
}

/* Both sides are ready: each sent exactly one channel_ready since SENT[s0], took the other's, and both know one
 * address, the host's. */
static void rd_ready(size_t s0, int line)
{
    const chp_chan_t *h = ct_chan(RD_H), *m = ct_chan(RD_M);
    const int hs = sent_count(RD_H, s0, 1032), ms = sent_count(RD_M, s0, 1032);
    const int ok = h && m && h->active && m->active && hs == 1 && ms == 1 && h->e.p.have_vnonce && m->e.p.have_vnonce && !h->e.p.reest &&
                   !m->e.p.reest && h->live.have && m->live.have && h->live.alias && h->live.alias == m->live.alias &&
                   rd_alias(s0) == h->live.alias && !h->e.p.failed && !m->e.p.failed && h->e.p.own_n == 0 && m->e.p.own_n == 0;
    CHECK(ok);
    if (!ok) printf("  not ready at line %d: channels %d %d, channel_ready sent %d %d, reest %d %d, live %d %d, alias %llx %llx\n", line,
                    h && h->active, m && m->active, hs, ms, h ? h->e.p.reest : -1, m ? m->e.p.reest : -1, h ? h->live.have : -1,
                    m ? m->live.have : -1, h ? (unsigned long long)h->live.alias : 0, m ? (unsigned long long)m->live.alias : 0);
}

static void rd_open(const ct_world_t *w)   /* the round's openings, both commitments 0 stored on both sides */
{
    op_world(w);
    rd_fund(0);
    op_start();
    for (int i = 0; i < 8; i++) w_turn();
    op_flush();
    RD_H = 0;
    RD_M = 1;
    RD_AT = NSENT;
    CHECK(ct_chan(0) && ct_chan(1) && ct_chan(1)->e.p.own_n == 0 && ct_chan(0)->e.p.own_n == 0);
}

static void rd_end(void)
{
    if (RD_H == SCRATCH || RD_M == SCRATCH) {
        rd_fund_end(SCRATCH);
        ct_replay_end();
    }
    rd_fund_end(0);
}

/* Node n killed, with its last batch the `upto`th, and started again from its journal, in SCRATCH. */
static int rd_kill(int n, size_t upto)
{
    chp_chan_t *k;
    ALIVE[n] = 0;
    if (n == 0) RD_H = SCRATCH;
    else RD_M = SCRATCH;
    CT_NOW[n] = 0;
    memset(CT_HELD[n], 0, 32);
    /* the engine's rounds are the test's own, so its journal cannot know one that has ended */
    for (size_t b = 0; b < upto; b++)
        if (N[n].batches[b].n == 1 && N[n].batches[b].recs[0].type == GZ_SIGN_REC_ROUND_ENDED) {
            free((void *)(uintptr_t)N[n].batches[b].recs[0].bytes.data);
            N[n].batches[b].n = 0;
        }
    CHECK(ct_replay(n, upto, &k) == GZ_OK);
    if (!N[SCRATCH].n || gz_node_error_status(N[SCRATCH].n) != GZ_OK) return 0;
    rd_fund(SCRATCH);
    return 1;
}

/* ---- the outcome ------------------------------------------------------------------------------------------------ */

/* Whichever side sees the burial first, each sends one channel_ready once both have, and both channels run. A new
 * connection says it once more, with the same address; and so does a start of either side. */
static int RD_FIRST;
static void rd_once(const ct_world_t *w)
{
    size_t s0, mark;
    uint64_t alias;
    rd_open(w);
    s0 = NSENT;
    CHECK(!gz_chp_commit0_saved(N[1].n, op_round(1)));             /* a member's node never answers for a host */
    rd_live(RD_FIRST, w, 0x3d);
    rd_pump();
    CHECK(sent_count(0, s0, 1032) == 0 && sent_count(1, s0, 1032) == 0);
    rd_live(1 - RD_FIRST, w, 0x3d);
    rd_pump();
    rd_ready(s0, __LINE__);
    if (!ct_chan(0) || !ct_chan(1)) return;
    alias = ct_chan(0)->live.alias;
    CHECK(alias != gz_ct_alias(&ct_chan(0)->ct, CT_ID));           /* not the one anybody can work out; kills op2-alias-derived */
    CHECK(rd_paid(0, ct_chan(0)) && rd_paid(1, ct_chan(1)));   /* kills op2-live-no-pay */
    /* told again, as by a report after a start: nothing more */
    for (int n = 0; n <= 1; n++) {
        size_t b0 = N[n].n_batches, s1 = NSENT;
        rd_report(n, w, GZ_FUND_R_LIVE, 0x3d);
        w_tip(n, 1002);
        CHECK(op_channel_sends(n, s1) == 0);                       /* kills op2-live-twice */
        for (size_t b = b0; b < N[n].n_batches; b++)
            for (size_t i = 0; i < N[n].batches[b].n; i++) CHECK(N[n].batches[b].recs[i].type != 0x00050026u);
    }
    rd_down();
    s0 = NSENT;
    rd_up();
    rd_pump();
    rd_ready(s0, __LINE__);
    CHECK(ct_chan(0)->live.alias == alias);
    /* a start of one side, both of them in turn over the two runs */
    rd_down();
    if (!rd_kill(RD_FIRST, N[RD_FIRST].n_batches)) return;
    CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->live.have && ct_chan(SCRATCH)->live.alias == alias);
    s0 = NSENT;
    mark = h_mark(&N[SCRATCH]);
    w_tip(SCRATCH, 1002);
    rd_up();
    rd_pump();
    rd_ready(s0, __LINE__);
    CHECK(!h_said(&N[SCRATCH], mark, "chan-failed"));
    rd_end();
}

/* ---- killed at every record between the last signature and Live, and after -------------------------------------- */

/* Node RD_WHO is killed with exactly RD_CUT batches written after its commitment 0: the member's ack (payouts_held and
 * exit_plan), its funding's Live with channel_live, and what the exchange saves on either side. Not here, since this
 * world's rounds are set by hand and its host has no wallet: the host's round_signed, round_completed and ack_received
 * (test_signing's g2; the node's own start at the first, rd_kh3) and its funding records (owed: a real factory, P5).
 * RD_GONE 0: what the step that wrote the last of them sent still left; 1: it was lost with the program. The other side
 * never stops. Whatever the cut, both are ready after the start, each says so once on that connection, and both name
 * one address. */
static int RD_WHO, RD_CUT, RD_GONE, RD_MORE;
static size_t RD_BASE;
static int rd_cut(const ct_world_t *w, size_t s_step)   /* after a step: 1 once node RD_WHO was killed and all is done */
{
    const size_t upto = RD_BASE + (size_t)RD_CUT;
    const gz_record_t *r;
    size_t s0;
    int live = 0;
    if (N[RD_WHO].n_batches < upto) return 0;
    if (!RD_GONE && N[RD_WHO].n_batches == upto) {   /* its last sends arrive */
        for (size_t i = s_step; i < NSENT; i++) {
            static wsent_t m;
            m = SENT[i];
            if (m.node == RD_WHO && rd_mine(&m)) rd_give(&m);
        }
    }
    for (size_t b = 0; b < upto; b++)
        for (size_t i = 0; i < N[RD_WHO].batches[b].n; i++) {
            r = &N[RD_WHO].batches[b].recs[i];
            if (r->type == 0x00050026u || r->type == GZ_FUND_REC_GUARD) live = 1;   /* the start makes up the second */
        }
    ALIVE[RD_WHO] = 0;
    rd_down();
    if (!rd_kill(RD_WHO, upto)) return 1;
    CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->active && ct_chan(SCRATCH)->live.have == live);
    CHECK(op_channel_sends(SCRATCH, NSENT) == 0);
    for (int n = 0; n <= 1; n++) {   /* the burial, seen by whichever had not yet */
        const int at = n == RD_WHO ? SCRATCH : n;
        if (!ct_chan(at) || !ct_chan(at)->live.have) rd_live(at, w, 0x3d);
        else rd_guard(at, w, 0x3d, GZ_FUND_G_LIVE);
        w_tip(at, 1002);
    }
    s0 = NSENT;
    rd_up();
    rd_pump();
    rd_ready(s0, __LINE__);
    if (check_failures) printf("  killed: node %d after %d batches, sends %s\n", RD_WHO, RD_CUT, RD_GONE ? "lost" : "gone out");
    return 1;
}

static void rd_killed(const ct_world_t *w)
{
    size_t s;
    int done = 0;
    rd_open(w);
    RD_REC = 1;
    if (RD_WHO == 1) CT_XMEM = calloc(1, gz_node_exit_size());
    RD_BASE = (size_t)op_batch_of(RD_WHO, OP_REC_COMMIT0, 0, 0, 0) + 1;
    done = rd_cut(w, NSENT);
    if (!done) {
        s = NSENT;
        CHECK(op_complete(w, 1) == 1);
        done = rd_cut(w, s);
    }
    for (int n = 0; n <= 1 && !done; n++) {
        s = NSENT;
        rd_guard(n, w, 0x3d, GZ_FUND_G_LIVE);
        rd_report(n, w, GZ_FUND_R_LIVE, 0x3d);
        if ((done = rd_cut(w, s))) break;
        s = NSENT;
        w_tip(n, 1001);
        done = rd_cut(w, s);
    }
    while (!done && RD_AT < NSENT) {   /* one message at a time */
        static wsent_t m;
        m = SENT[RD_AT++];
        if (!rd_mine(&m)) continue;
        s = NSENT;
        rd_give(&m);
        done = rd_cut(w, s);
    }
    RD_MORE = done;
    rd_end();
    RD_REC = 0;
    free(CT_XMEM);
    CT_XMEM = NULL;
}

/* The host's node at K-H3 (gz_chp_commit0_saved, read here for a round of this one member): yes only from the batch
 * that completes commitment 0, and never for a journal that a restore has touched since. */
static void rd_saved(const ct_world_t *w)
{
    static gz_sign_round_t r;
    size_t c0;
    chp_chan_t *k;
    rd_open(w);
    r = *op_round(0);
    r.def.n_participants = 2;                                      /* the member is at seat 1 */
    c0 = (size_t)op_batch_of(0, OP_REC_COMMIT0, 0, 0, 0);
    for (size_t b = 1; b <= N[0].n_batches; b++) {
        CHECK(op_replay(0, b, &k) == GZ_OK);
        CHECK(gz_chp_commit0_saved(N[SCRATCH].n, &r) == (b > c0)); /* kills op2-resume-no-commit0 */
        if (b == N[0].n_batches) {
            gz_node_t *c = N[SCRATCH].n;
            chp_chan_t *q = ct_chan(SCRATCH);
            CHECK(q != NULL);
            if (!q) break;
            r.def.n_participants = 3;
            CHECK(!gz_chp_commit0_saved(c, &r));                   /* member 2's is not there; kills op2-resume-any-member */
            r.def.n_participants = 2;
            r.id[5] ^= 1;
            CHECK(!gz_chp_commit0_saved(c, &r));                   /* another attempt's; kills op2-resume-other-round */
            r.id[5] ^= 1;
            c->np.restores_loaded++;
            CHECK(!gz_chp_commit0_saved(c, &r));                   /* from before a restore (H13); kills op2-resume-old-snap */
            c->np.restores_loaded--;
            c->restored = 1;
            CHECK(!gz_chp_commit0_saved(c, &r));                   /* kills op2-resume-restored */
            c->restored = 0;
            CHECK(gz_chp_commit0_saved(c, &r));
        }
        ct_replay_end();
        CT_NOW[0] = OP_NOW;
        memcpy(CT_HELD[0], OP_HELD, 32);
    }
    rd_end();
}

/* The host's own start at K-H3 (OF-6; core/node/signslot.c wires the question, core/signing asks it): its journal is
 * replayed whole, the signing engine is left with the round as its load of round_signed leaves it (every final
 * signature, nothing released), and the node resumes. With the member's commitment 0 on record the attempt goes on, and
 * the next tick releases it once: one round_completed, then one result and one round_complete to the member. With the
 * journal cut one batch earlier it fails (H13) and nothing leaves. The round is this world's, set by hand, of the host
 * and the member alone; its records through a real journal are test_signing's test_g2_host_kills. */
static gz_sign_round_t *RD_ROUND;
static void rd_loaded(int n)
{
    gz_sign_t *s = N[n].n->sign;
    gz_sign_round_t *r = &s->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    *r = *RD_ROUND;
    r->seq = s->next_seq;
    if (N[n].n->loaded || gz_route_slot_by_scope(N[n].n, r->def.outer_digest) < 0) return;   /* the fence's walk: read again next */
    /* seat 0 has the restarted node's own keys, as its round signer (rs_pubs) gives them: it signs its messages */
    CHECK(s->cfg.signer.pubs && s->cfg.signer.pubs(s->cfg.signer.ctx, r->def.outer_digest, r->def.terms_digest,
                                                   r->def.participants[0].contribution_key,
                                                   r->def.participants[0].factory_key) == 1);
}
static int rd_recs(int n, size_t from, uint32_t type)
{
    int c = 0;
    for (size_t b = from; b < N[n].n_batches; b++)
        for (size_t i = 0; i < N[n].batches[b].n; i++) c += N[n].batches[b].recs[i].type == type;
    return c;
}
/* The messages of a kind among node n's own actions: a result is longer than SENT keeps. */
static size_t rd_sends(int n, uint16_t kind)
{
    size_t c = 0;
    for (size_t i = 0; i < N[n].n_log; i++) c += N[n].log[i].a.kind == GZ_ACTION_SEND && N[n].log[i].a.u.send.kind == kind;
    return c;
}
static void rd_tick(int n)   /* the signing engine's timer */
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED;
    ev.u.timer.timer_id = gz_timer_pack(GZ_AREA_ROUND, 0, 0x5347u);
    w_event(n, &ev);
}
static void rd_kh3(const ct_world_t *w)
{
    static gz_sign_round_t r;
    size_t c0;
    rd_open(w);
    r = *op_round(0);
    zd_sign(&r, w->scripts);
    r.def.n_participants = 2;                                      /* the member is at seat 1 */
    r.state = GZ_SIGN_ROUND_ACTIVE;
    r.tier_state[0] = GZ_SIGN_TIER_NONCES;
    r.result_saved = 0;
    r.complete_len = 0;
    memset(r.have_final, 1, r.def.n_items);
    memset(r.slot_have, 0, sizeof r.slot_have);
    CHECK(r.def.design2 && r.def.n_tiers == 1);
    RD_ROUND = &r;
    c0 = (size_t)op_batch_of(0, OP_REC_COMMIT0, 0, 0, 0);
    rd_down();
    for (int whole = 0; whole <= 1; whole++) {
        const size_t upto = c0 + (size_t)whole;                    /* without, and with, the last commitment 0 */
        size_t b0;
        chp_chan_t *k;
        const gz_sign_round_t *q = NULL;
        W_LOADED = rd_loaded;
        RS_ON[SCRATCH] = 1;
        CHECK(op_replay(0, upto, &k) == GZ_OK);
        RS_ON[SCRATCH] = 0;
        W_LOADED = NULL;
        b0 = upto;
        for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
            if (N[SCRATCH].n->sign->rounds[i].state == GZ_SIGN_ROUND_ACTIVE && !memcmp(N[SCRATCH].n->sign->rounds[i].id, r.id, 32))
                q = &N[SCRATCH].n->sign->rounds[i];
        CHECK((q != NULL) == whole);                               /* kills op2-resume-unwired */
        CHECK(rd_recs(SCRATCH, b0, GZ_SIGN_REC_ROUND_ENDED) == !whole);
        w_peer(SCRATCH, &CT_LINK[0], 1, 0, 0, 0);
        w_tip(SCRATCH, 1000);
        CHECK(rd_sends(SCRATCH, GZ_SIGN_MSG_RESULT) == 0 && rd_recs(SCRATCH, b0, GZ_SIGN_REC_ROUND_COMPLETED) == 0);
        rd_tick(SCRATCH);
        CHECK(rd_sends(SCRATCH, GZ_SIGN_MSG_RESULT) == (size_t)whole && rd_sends(SCRATCH, GZ_SIGN_MSG_COMPLETE) == (size_t)whole);
        CHECK(!q || q->state == GZ_SIGN_ROUND_COMPLETE);
        for (int i = 0; i < 2; i++) rd_tick(SCRATCH);
        CHECK(rd_recs(SCRATCH, b0, GZ_SIGN_REC_ROUND_COMPLETED) == whole);
        CHECK(rd_recs(SCRATCH, b0, GZ_SIGN_REC_ROUND_ENDED) == !whole);
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        ct_replay_end();
        CT_NOW[0] = OP_NOW;
        memcpy(CT_HELD[0], OP_HELD, 32);
        op_flush();
    }
    rd_end();
}

/* ---- a payment over a ready channel (test build: the member's gate opened, as ct_let does) ----------------------- */

static int rd_pay_at(int n, uint8_t tag)   /* ct_pay, asked of node n */
{
    uint8_t amt[8], hash[32], cltv[4], yes = 1;
    gz_put_u64(amt, 200);
    memset(hash, tag, 32);
    gz_put_u32(cltv, 1200);
    h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
    return w_cmd(n, 0x7e94, a, 5);
}
static int rd_fee(int n)
{
    uint8_t rate[4];
    gz_put_u32(rate, 1100);
    h_arg_t a[2] = {{12, CT_ID, 32}, {14, rate, 4}};
    return w_cmd(n, 0x7e92, a, 2);
}
static int rd_invoice(int n, const char *why)   /* member n's PAY_INVOICE is refused for `why` */
{
    uint8_t amt[8], exp[8];
    const size_t m0 = h_mark(&N[n]);
    gz_put_u64(amt, 5000);
    gz_put_u64(exp, 3600);
    h_arg_t i[2] = {{12, amt, 8}, {14, exp, 8}};
    return w_cmd(n, GZ_CMD_PAY_INVOICE, i, 2) == 409 && h_said(&N[n], m0, why);
}
static void rd_let(int n)   /* the member's gate open and its watch answered */
{
    chp_chan_t *k = ct_chan(n);
    k->lv_sync = 1;
    k->e.cfg.gate_passed = 1;
    k->e.frozen = 0;
    k->e.cfg.gate = ct_gate;
}
static int rd_settled(void)   /* the payment ran its course: both sides at commitment 2, nothing pending, nothing failed */
{
    const chp_chan_t *h = ct_chan(RD_H), *m = ct_chan(RD_M);
    return !h->e.p.failed && !m->e.p.failed && !h->e.p.stopped && !m->e.p.stopped && h->e.p.own_n == 2 && m->e.p.own_n == 2 &&
           h->e.p.n_upd == 0 && m->e.p.n_upd == 0 && h->e.p.own_state.n_htlcs == 0 && m->e.p.own_state.n_htlcs == 0;
}
/* The positive control of every "no payment" check here: after channel_ready one is taken and settles. Then the same with
 * the connection lost after 0 to 9 of its messages: channel_ready is said once more by each while both are at
 * commitment 0, and by neither once one is past it; the payment settles all the same (or, when its offer was lost
 * before anything was signed, is offered again). */
static void rd_pays(const ct_world_t *w)
{
    size_t s0;
    rd_open(w);
    rd_live(0, w, 0x3d);
    rd_live(1, w, 0x3d);
    rd_pump();
    rd_let(1);
    CHECK(rd_pay_at(0, 0x71) == 200);
    rd_pump();
    CHECK(rd_settled() && sent_count(0, 0, 1034) == 1);
    s0 = NSENT;
    rd_down();
    rd_up();
    rd_pump();
    CHECK(sent_count(0, s0, 1032) == 0 && sent_count(1, s0, 1032) == 0 && !ct_chan(0)->e.p.reest && !ct_chan(1)->e.p.reest);
    CHECK(rd_settled());
    rd_end();
}
static int RD_LOSE;
static void rd_pays_lost(const ct_world_t *w)
{
    int zero;
    size_t s0;
    rd_open(w);
    rd_live(0, w, 0x3d);
    rd_live(1, w, 0x3d);
    rd_pump();
    rd_let(1);
    CHECK(rd_pay_at(0, 0x72) == 200);
    for (int i = 0; i < RD_LOSE && RD_AT < NSENT;) {
        static wsent_t m;
        m = SENT[RD_AT++];
        if (!rd_mine(&m)) continue;
        rd_give(&m);
        i++;
    }
    rd_down();
    zero = ct_chan(0)->e.p.own_n == 0 && ct_chan(1)->e.p.own_n == 0;
    s0 = NSENT;
    rd_up();
    rd_pump();
    CHECK(sent_count(0, s0, 1032) == zero && sent_count(1, s0, 1032) == zero);
    if (ct_chan(0)->e.p.own_n == 0 && ct_chan(0)->e.p.n_upd == 0) {
        CHECK(rd_pay_at(0, 0x73) == 200);
        rd_pump();
    }
    CHECK(rd_settled());
    if (!rd_settled())
        printf("  a payment lost after %d messages: own_n %llu %llu, n_upd %u %u, failed %d %d\n", RD_LOSE,
               (unsigned long long)ct_chan(0)->e.p.own_n, (unsigned long long)ct_chan(1)->e.p.own_n, ct_chan(0)->e.p.n_upd,
               ct_chan(1)->e.p.n_upd, ct_chan(0)->e.p.failed, ct_chan(1)->e.p.failed);
    rd_end();
}

/* The random port gives the same bytes again, and the address drawn from them is another channel's of this host: it is
 * drawn again, and the two are never the same. */
static void rd_same(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx; (void)purpose;
    memset(out, 0x37, len);
}
/* The same port, and every address about to be drawn from it is another channel's already (RD_TAKEN's): op_alias_draw's
 * own derivation (PROTOCOL.md 8.2, "gazpacho/alias-1"), worked out here a step ahead of it. */
static chp_chan_t *RD_TAKEN;
static uint8_t RD_DRAWS;
static void rd_taken(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    uint8_t b[16 + 32 + 8 + 32 + 1], h[32];
    rd_same(ctx, purpose, out, len);
    if (len != 32) return;
    memcpy(b, "gazpacho/alias-1", 16);
    memset(b + 16, 0x37, 32);
    gz_put_u64(b + 48, N[0].n->incarnation);
    memcpy(b + 56, CT_ID, 32);
    b[88] = RD_DRAWS++;
    gz_ch_sha256(b, sizeof b, h);
    RD_TAKEN->live.alias = gz_get_u64(h);
}
#define ATT_RESTORED_AT_RISK 15
#define ATT_NOT_USABLE       16
static int rd_notice(int n, const char *kind, uint8_t *why);
static void rd_draw(const ct_world_t *w)
{
    uint64_t alias[2] = {0, 0};
    chp_chan_t *k, *o = NULL;
    uint8_t why;
    size_t m0;
    rd_open(w);
    k = ct_chan(0);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !o; i++) if (!N[0].n->chp->ch[i].used) o = &N[0].n->chp->ch[i];
    CHECK(k && o);
    if (!k || !o) return;
    for (int again = 0; again <= 1; again++) {
        void (*const fill)(void *, gz_random_purpose_t, uint8_t *, size_t) = N[0].n->ports.random.fill;
        memset(&k->live, 0, sizeof k->live);
        if (again) {
            o->used = o->in_round = 1;
            o->live.alias = alias[0];
        }
        rd_guard(0, w, 0x3d, GZ_FUND_G_LIVE);
        N[0].n->ports.random.fill = rd_same;
        rd_report(0, w, GZ_FUND_R_LIVE, 0x3d);
        N[0].n->ports.random.fill = fill;
        alias[again] = k->live.alias;
        CHECK(alias[again] != 0);
    }
    CHECK(alias[0] != alias[1]);                                   /* kills op2-draw-any */
    /* every draw is taken: the channel has no address, is not Live, and the person is told why; with a free one it is Live */
    for (int free_one = 0; free_one <= 1; free_one++) {
        void (*const fill)(void *, gz_random_purpose_t, uint8_t *, size_t) = N[0].n->ports.random.fill;
        if (!free_one) memset(&k->live, 0, sizeof k->live);
        memset(o, 0, sizeof *o);
        o->used = o->in_round = 1;
        RD_TAKEN = o;
        RD_DRAWS = 0;
        m0 = h_mark(&N[0]);
        if (!free_one) N[0].n->ports.random.fill = rd_taken;
        rd_report(0, w, GZ_FUND_R_LIVE, 0x3d);
        N[0].n->ports.random.fill = fill;
        memset(o, 0, sizeof *o);
        w_tip(0, 1001 + (uint32_t)free_one);
        CHECK(RD_DRAWS == (free_one ? 0 : 8) && h_said(&N[0], m0, "why=alias") == (free_one ? 0 : 1));
        CHECK(k->live.have == free_one && (k->live.alias != 0) == free_one);
        CHECK(rd_notice(0, "cu", &why) == (free_one ? 0 : ATT_NOT_USABLE) && why == (free_one ? 0 : 4));   /* kills op2-no-address-quiet */
    }
    rd_end();
}

/* ---- hostile ---------------------------------------------------------------------------------------------------- */

static uint8_t RD_B[512];
static size_t rd_ready_msg(const uint8_t id[32], const uint8_t pt[33], const uint8_t vn[66], const uint64_t *alias)
{
    size_t at = 0;
    uint8_t u[8];
    CHECK(gz_rec_put(RD_B, sizeof RD_B, &at, 2, id, 32) == GZ_OK && gz_rec_put(RD_B, sizeof RD_B, &at, 4, pt, 33) == GZ_OK &&
          gz_rec_put(RD_B, sizeof RD_B, &at, 6, vn, 66) == GZ_OK);
    if (alias) {
        gz_put_u64(u, *alias);
        CHECK(gz_rec_put(RD_B, sizeof RD_B, &at, 8, u, 8) == GZ_OK);
    }
    return at;
}

/* Side `to` (0 the host, 1 the member) awaits channel_ready and is sent a bad one: not taken, nothing saved or sent. */
static void rd_bad(int to, const ct_world_t *w, size_t n, const char *why, int line)
{
    const size_t b0 = N[to].n_batches, s0 = NSENT, m0 = h_mark(&N[to]);
    const chp_chan_t *k = ct_chan(to);
    const uint64_t alias = k->live.alias;
    int ok;
    w_msg(to, &CT_LINK[to], 1032, w->scope, RD_B, n);
    ok = h_said(&N[to], m0, why) && N[to].n_batches == b0 && op_channel_sends(to, s0) == 0 && ct_chan(to) == k &&
         k->e.p.reest == GZ_CHE_REEST_READY && !k->e.p.failed && k->live.alias == alias;
    CHECK(ok);
    if (!ok) printf("  HH-33 at line %d: %s: said %d, reest %u, failed %d\n", line, why, h_said(&N[to], m0, why), k->e.p.reest, k->e.p.failed);
}

static void rd_hostile(const ct_world_t *w)
{
    static wsent_t good[2];   /* the honest channel_ready of the host (0) and the member (1) */
    size_t s0, at, m0;
    rd_open(w);
    s0 = NSENT;
    /* a. a member whose own view has not found the funding buried: whatever its host says, nothing moves */
    rd_live(0, w, 0x3d);
    {
        const uint64_t a = 77;
        const size_t b0 = N[1].n_batches;
        size_t n = rd_ready_msg(CT_ID, ct_chan(0)->e.p.reest_vnonce, ct_chan(0)->e.p.reest_vnonce, &a);
        m0 = h_mark(&N[1]);
        s0 = NSENT;
        w_msg(1, &CT_LINK[1], 1032, w->scope, RD_B, n);
        CHECK(h_said(&N[1], m0, "why=not-live") && op_channel_sends(1, s0) == 0 && N[1].n_batches == b0 && !ct_chan(1)->live.alias);   /* kills op2-not-live-taken */
        rd_pump();
        CHECK(ct_chan(1)->reest_msg.have && op_channel_sends(1, s0) == 0 && N[1].n_batches == b0);
        {   /* a late one of a connection that is gone is kept, and gives no connection back */
            const size_t at1 = rd_last(0, 0, 1048);
            CHECK(at1 > 0);
            w_peer(1, &CT_LINK[1], 0, 1, 0, 0);
            CHECK(!ct_chan(1)->have_link);
            if (at1) w_msg(1, &CT_LINK[1], 1048, w->scope, SENT[at1 - 1].rec, SENT[at1 - 1].len);
            CHECK(!ct_chan(1)->have_link);                         /* kills op2-early-links */
            w_peer(1, &CT_LINK[1], 1, 1, 0, 0);
            if (at1) w_msg(1, &CT_LINK[1], 1048, w->scope, SENT[at1 - 1].rec, SENT[at1 - 1].len);
        }
        CHECK(ct_pay(0x51) != 200);
        s0 = NSENT;
        m0 = h_mark(&N[0]);
        ct_chan(0)->reest_sent = 0;                                /* as before its own channel_reestablish */
        CHECK(rd_fee(0) == 409 && h_said(&N[0], m0, "not_ready") && op_channel_sends(0, s0) == 0);   /* kills op2-fee-not-ready */
        ct_chan(0)->reest_sent = 1;
    }
    /* b. Live at the member, the host's channel_reestablish not yet taken: channel_ready comes after it */
    ct_chan(1)->reest_msg.have = 0;
    rd_live(1, w, 0x3d);
    CHECK(ct_chan(1)->e.p.reest == GZ_CHE_REEST_SENT);
    {
        const uint64_t a = 77;
        const size_t n = rd_ready_msg(CT_ID, CT_LINK[0].remote.key, ct_chan(0)->e.p.reest_vnonce, &a);
        s0 = NSENT;
        m0 = h_mark(&N[1]);
        w_msg(1, &CT_LINK[1], 1032, w->scope, RD_B, n);
        CHECK(h_said(&N[1], m0, "chan-not-taken") && op_channel_sends(1, s0) == 0 && !ct_chan(1)->live.alias);   /* refused twice over in a round's channel: op2-ready-before-reest is test_channel_reconnect's */
    }
    /* c. both re-established, each channel_ready held back here, and bad ones sent in its place */
    rd_down();
    /* no invoice of a member whose address has not come: it has nothing to write into one, connected or not. (Connected,
     * the payment engine refuses as well; without a connection this rule answers before "host_offline".) */
    rd_let(1);
    CHECK(!ct_chan(1)->live.alias && rd_invoice(1, "not_live"));   /* kills op2-invoice-no-alias */
    s0 = NSENT;
    rd_up();
    for (; RD_AT < NSENT; RD_AT++) {
        static wsent_t m;
        m = SENT[RD_AT];
        if (rd_mine(&m) && m.kind == 1032) good[m.node == RD_M] = m;
        else if (rd_mine(&m)) rd_give(&m);
    }
    op_flush();
    CHECK(good[0].kind == 1032 && good[1].kind == 1032);
    CHECK(ct_chan(0)->e.p.reest == GZ_CHE_REEST_READY && ct_chan(1)->e.p.reest == GZ_CHE_REEST_READY);
    if (good[0].kind != 1032 || good[1].kind != 1032) return;
    CHECK(ct_pay(0x52) != 200);                                    /* no payment before the member's channel_ready; kills op2-pay-before-ready */
    for (int to = 0; to <= 1; to++) {
        const wsent_t *g = &good[1 - to];
        const gz_bytes_t r = {g->rec, g->len};
        gz_bytes_t pt, vn, al = {NULL, 0};
        uint8_t x[66];
        uint64_t a = 0, b;
        CHECK(gz_rec_find(r, 4, &pt) == 1 && pt.len == 33 && gz_rec_find(r, 6, &vn) == 1 && vn.len == 66);
        CHECK(gz_rec_find(r, 8, &al) == (to == 1));                /* the host's alone names the address */
        if (to) a = gz_get_u64(al.data);
        memcpy(x, vn.data, 66);
        x[40] ^= 1;
        rd_bad(to, w, rd_ready_msg(CT_ID, pt.data, x, to ? &a : NULL), "chan-not-taken", __LINE__);   /* another nonce; kills op2-ready-any-nonce */
        rd_bad(to, w, rd_ready_msg(CT_ID, CT_LINK[0].remote.key, vn.data, to ? &a : NULL), "chan-not-taken", __LINE__);   /* point; kills op2-ready-any-point */
        memcpy(x, CT_ID, 32);
        x[9] ^= 1;
        rd_bad(to, w, rd_ready_msg(x, pt.data, vn.data, to ? &a : NULL), "chan-drop", __LINE__);   /* a channel not held */
        if (!to) {
            b = 5;
            rd_bad(0, w, rd_ready_msg(CT_ID, pt.data, vn.data, &b), "malformed", __LINE__);   /* a member names no address; kills op2-member-alias */
            continue;
        }
        rd_bad(1, w, rd_ready_msg(CT_ID, pt.data, vn.data, NULL), "malformed", __LINE__);     /* none */
        b = 0;
        rd_bad(1, w, rd_ready_msg(CT_ID, pt.data, vn.data, &b), "why=alias", __LINE__);       /* kills op2-alias-zero */
        {   /* the address of another channel this member holds */
            chp_chan_t *o = NULL;
            for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !o; i++) if (!N[1].n->chp->ch[i].used) o = &N[1].n->chp->ch[i];
            CHECK(o != NULL);
            if (o) {
                o->used = o->in_round = 1;
                o->live.alias = 4242;
                b = 4242;
                rd_bad(1, w, rd_ready_msg(CT_ID, pt.data, vn.data, &b), "why=alias", __LINE__);   /* kills op2-alias-shared */
                o->used = o->in_round = 0;
                o->live.alias = 0;
            }
        }
    }
    /* d. the honest ones are then taken, and a second copy of each is not */
    for (int to = 1; to >= 0; to--) {
        rd_give(&good[1 - to]);
        CHECK(!ct_chan(to)->e.p.reest);
        s0 = NSENT;
        m0 = h_mark(&N[to]);
        at = N[to].n_batches;
        w_msg(to, &CT_LINK[to], 1032, w->scope, good[1 - to].rec, good[1 - to].len);
        CHECK(h_said(&N[to], m0, "chan-not-taken") && N[to].n_batches == at && !ct_chan(to)->e.p.failed && op_channel_sends(to, s0) == 0);   /* kills op2-ready-twice */
    }
    /* e. the next connection, with another address: the first one stays */
    rd_down();
    CHECK(ct_chan(1)->live.alias && rd_invoice(1, "host_offline"));   /* the control: now only the connection is missing */
    s0 = NSENT;
    rd_up();
    for (; RD_AT < NSENT; RD_AT++) {
        static wsent_t m;
        m = SENT[RD_AT];
        if (rd_mine(&m) && m.kind == 1032) good[m.node == RD_M] = m;
        else if (rd_mine(&m)) rd_give(&m);
    }
    {
        const gz_bytes_t r = {good[0].rec, good[0].len};
        gz_bytes_t pt, vn;
        uint64_t b = ct_chan(1)->live.alias + 1;
        CHECK(gz_rec_find(r, 4, &pt) == 1 && gz_rec_find(r, 6, &vn) == 1);
        rd_bad(1, w, rd_ready_msg(CT_ID, pt.data, vn.data, &b), "why=alias", __LINE__);       /* kills op2-alias-changes */
    }
    rd_give(&good[0]);
    rd_give(&good[1]);
    rd_pump();
    rd_ready(s0, __LINE__);
    CHECK(gz_node_error_status(N[0].n) == GZ_OK && gz_node_error_status(N[1].n) == GZ_OK);
    rd_end();
}

/* A reorganisation takes the funding away before channel_ready: neither says nor takes it, until it is buried again;
 * a void or unguarded one is never ready. At either side. */
static void rd_reorg(const ct_world_t *w)
{
    /* the last two: Live when last heard of and not asked again since the start (conf_known 0), and off the guard's
     * table, on its list of stopped ones */
    static const uint8_t gone[] = {GZ_FUND_G_REORGED, GZ_FUND_G_VOID, GZ_FUND_G_UNGUARDED, 100, 101};
    size_t s0;
    rd_open(w);
    for (int n = 0; n <= 1; n++) {
        rd_down();
        rd_live(n, w, 0x3d);
        for (size_t i = 0; i < sizeof gone; i++) {
            gz_fund_stopped_t *const q = &N[n].n->fund->stopped[0];
            rd_guard(n, w, 0x3d, gone[i] == 100 ? GZ_FUND_G_LIVE : gone[i] == 101 ? 0 : gone[i]);
            if (gone[i] == 100) N[n].n->fund->guard[0].conf_known = 0;   /* kills op2-word-answered */
            if (gone[i] == 101) {                                  /* kills op2-word-stopped */
                q->used = 1;
                q->state = GZ_FUND_G_VOID;
                memcpy(q->scope, w->scope, 32);
                memset(q->funding.txid, 0x3d, 32);
            }
            rd_guard(1 - n, w, 0x3d, GZ_FUND_G_LIVE);
            if (!ct_chan(1 - n)->live.have) rd_live(1 - n, w, 0x3d);
            s0 = NSENT;
            w_tip(n, 1003);
            rd_up();
            rd_pump();
            CHECK(op_channel_sends(n, s0) == 0 && sent_count(1 - n, s0, 1032) == 0);           /* kills op2-reorged-ready */
            CHECK(ct_pay(0x53) != 200);                            /* kills op2-pay-while-waiting */
            rd_down();
            memset(q, 0, sizeof *q);
        }
        rd_guard(n, w, 0x3d, GZ_FUND_G_REORGED);
        w_tip(n, 1003);
        /* buried again, on a connection that never went: the exchange starts by itself, once */
        rd_up();
        rd_pump();
        s0 = NSENT;
        rd_guard(n, w, 0x3d, GZ_FUND_G_LIVE);
        w_tip(n, 1004);
        rd_pump();
        CHECK(sent_count(n, s0, 1032) == 1 && !ct_chan(0)->e.p.reest && !ct_chan(1)->e.p.reest);   /* kills op2-reburied-silent */
        /* gone and back once more after both were ready, on the same connection: nothing is said twice, and the
         * channel goes on */
        s0 = NSENT;
        rd_guard(n, w, 0x3d, GZ_FUND_G_REORGED);
        w_tip(n, 1005);
        rd_guard(n, w, 0x3d, GZ_FUND_G_LIVE);
        w_tip(n, 1006);
        rd_pump();
        CHECK(op_channel_sends(0, s0) == 0 && op_channel_sends(1, s0) == 0 && !ct_chan(0)->e.p.reest && !ct_chan(1)->e.p.reest);   /* kills op2-reest-twice */
        /* the guard has let it go, 100 blocks deep or for room (it counts as final): the exchange runs (D-openpart2-6) */
        rd_down();
        s0 = NSENT;
        rd_guard(n, w, 0x3d, 0);
        w_tip(n, 1006);
        rd_up();
        rd_pump();
        rd_ready(s0, __LINE__);
        rd_guard(n, w, 0x3d, GZ_FUND_G_LIVE);
        w_tip(n, 1006);
        /* gone with the exchange half done: side n's channel_reestablish is out, and the other's channel_ready comes
         * while it waits. Both are kept, and taken when the funding is back, each side having said each once */
        rd_down();
        s0 = NSENT;
        rd_up();
        rd_guard(n, w, 0x3d, GZ_FUND_G_REORGED);
        w_tip(n, 1007);
        rd_pump();
        CHECK(sent_count(n, s0, 1032) == 0 && ct_chan(n)->e.p.reest == GZ_CHE_REEST_SENT && ct_chan(n)->ready_msg.have);
        rd_guard(n, w, 0x3d, GZ_FUND_G_LIVE);
        w_tip(n, 1008);
        rd_pump();
        rd_ready(s0, __LINE__);                                    /* kills op2-ready-not-kept */
        CHECK(sent_count(0, s0, 1048) == 1 && sent_count(1, s0, 1048) == 1);
    }
    rd_end();
}

/* Node n's attention item of this channel: its code, and its reason in *why; 0 when none is shown. */
static int rd_notice(int n, const char *kind, uint8_t *why)
{
    char id[40];
    const wview_t *v;
    size_t at = (size_t)snprintf(id, sizeof id, "att_%s_", kind);
    for (int i = 0; i < 8; i++) at += (size_t)snprintf(id + at, sizeof id - at, "%02x", CT_ID[i]);
    *why = 0;
    if (!(v = view_of(n, GZ_VIEW_ATTENTION, id)) || v->gone) return 0;
    if (vf8(v, GZ_VAT_WHY) > 0) *why = (uint8_t)vf8(v, GZ_VAT_WHY);
    return (int)vf8(v, GZ_VAT_CODE);
}
/* Live, and the member's own commitment 0 not stored: no channel, nothing sent, nothing owed. And a guard with no room
 * for the funding: it could not be followed, so no channel runs on it. */
static void rd_nothing(const ct_world_t *w)
{
    size_t s0, m0;
    op_world(w);
    rd_fund(0);
    s0 = NSENT;
    rd_live(1, w, 0x3d);
    CHECK(!ct_chan(1) && op_channel_sends(1, s0) == 0);
    rd_guard(1, w, 0x3d, 0);
    op_start();
    for (int i = 0; i < 8; i++) w_turn();
    op_flush();
    RD_H = 0;
    RD_M = 1;
    CHECK(ct_chan(1) && !ct_chan(1)->live.have);
    if (!ct_chan(1)) return;
    s0 = NSENT;
    m0 = h_mark(&N[1]);
    rd_report(1, w, GZ_FUND_R_LIVE, 0x3d);                         /* not under the guard */
    CHECK(!ct_chan(1)->live.have && h_said(&N[1], m0, "why=unguarded"));   /* kills op2-live-unguarded */
    {
        uint8_t why;
        w_tip(1, 1000);
        CHECK(rd_notice(1, "cu", &why) == ATT_NOT_USABLE && why == 3);   /* and the person is told; kills op2-refused-not-told */
    }
    rd_guard(1, w, 0x3e, GZ_FUND_G_LIVE);
    m0 = h_mark(&N[1]);
    rd_report(1, w, GZ_FUND_R_LIVE, 0x3e);                         /* another funding of the same lobby: not its word */
    CHECK(!h_said(&N[1], m0, "chan-live-refused"));                /* kills op2-live-any-funding: by this line alone, the guard's word on its own funding being the second lock behind it */
    w_tip(1, 1001);
    CHECK(!ct_chan(1)->live.have && op_channel_sends(1, s0) == 0);
    rd_end();
}

/* ---- an earlier attempt, funded after all ------------------------------------------------------------------------ */

/* Three attempts of one lobby: the member's channel of each complete, the last still at the signer. The first one's
 * funding is buried after all: its channel, and no other's, is bound, re-established and ready. RD_MODE 0: in one run;
 * 1: a newer opening is partway then; 2: killed right after, and started. */
static int RD_MODE;
static chp_chan_t *rd_chan_of(int n, const uint8_t id[32])
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (N[n].n->chp->ch[i].used && !memcmp(N[n].n->chp->ch[i].channel_id, id, 32)) return &N[n].n->chp->ch[i];
    return NULL;
}
static void rd_late(const ct_world_t *w)
{
    static const uint8_t tag[3] = {0x3d, 0x71, 0x72};
    uint8_t ids[3][32];
    size_t s0, m0;
    int at = 1;
    op_world(w);
    for (int a = 0; a < 3; a++) {
        if (a) {
            op_next(w, tag[a]);
            CHECK(op_reserve() == 1);
        }
        memcpy(ids[a], CT_ID, 32);
        op_start();
        if (RD_MODE == 1 && a == 2) {                              /* the last one's opening stops after O1 */
            uint8_t o1[1024];
            size_t n1 = op_o1(0, o1);
            op_flush();
            w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
            op_flush();
            CHECK(ct_chan(1) && ct_chan(1)->opening);
            break;
        }
        for (int i = 0; i < 8; i++) w_turn();
        CHECK(ct_chan(1) && ct_chan(1)->active);
        op_withheld();
    }
    op_flush();
    s0 = NSENT;
    m0 = h_mark(&N[1]);
    rd_guard(1, w, tag[0], GZ_FUND_G_LIVE);
    rd_report(1, w, GZ_FUND_R_FUNDED_LATE, tag[0]);
    w_tip(1, 1001);
    if (RD_MODE == 2) {
        rd_down();
        if (!rd_kill(1, N[1].n_batches)) return;
        at = SCRATCH;
        s0 = NSENT;
        rd_guard(at, w, tag[0], GZ_FUND_G_LIVE);
        w_tip(at, 1002);
        w_peer(at, &CT_LINK[1], 1, 1, 0, 0);
    } else {
        CHECK(h_said(&N[1], m0, "chan-bound"));
    }
    for (int a = 0; a < 3; a++) {
        const chp_chan_t *k = rd_chan_of(at, ids[a]);
        if (a == 2 && RD_MODE == 1) { CHECK(!k); continue; }       /* kills op2-late-keeps-opening */
        CHECK(k && k->active == (a == 0) && k->live.have == (a == 0) && (a == 0 || (k->have_snap && k->snap.own_n == 0)));   /* kills op2-late-not-bound */
        if (k && a) CHECK(!rd_paid(at, k));
    }
    CHECK(CT_NOW[1] == 1 && ct_count(at, s0, 1048) == 1 && ct_count(at, s0, 1032) == 0);
    for (size_t i = s0; i < NSENT; i++) {
        gz_bytes_t v;
        if (SENT[i].node != at || SENT[i].kind != 1048) continue;
        CHECK(gz_rec_find((gz_bytes_t){SENT[i].rec, SENT[i].len}, 2, &v) == 1 && !memcmp(v.data, ids[0], 32));
    }
    /* its host's channel_reestablish for another attempt's channel: kept at most, answered by nothing */
    s0 = NSENT;
    if (RD_MODE != 1) {
        uint8_t b[512];
        size_t s1 = rd_last(at, 0, 1048), n;
        CHECK(s1 > 0);
        if (s1) {
            n = SENT[s1 - 1].len;
            memcpy(b, SENT[s1 - 1].rec, n);
            memcpy(b + 2, ids[1], 32);
            w_msg(at, &CT_LINK[1], 1048, w->scope, b, n);
            CHECK(op_channel_sends(at, s0) == 0 && !rd_chan_of(at, ids[1])->active);
        }
    }
    CHECK(gz_node_error_status(N[at].n) == GZ_OK);
    RD_H = 0;
    RD_M = at;
    rd_end();
}

/* ---- the record ------------------------------------------------------------------------------------------------- */

static size_t rd_rec(uint8_t *b, const uint8_t id[32], uint8_t tag, uint32_t vout, uint64_t alias, int odd)
{
    uint8_t op[36], u[8];
    size_t at = 0;
    memset(op, tag, 32);
    gz_put_u32(op + 32, vout);
    gz_put_u64(u, alias);
    CHECK(gz_rec_put(b, 256, &at, 2, id, 32) == GZ_OK && gz_rec_put(b, 256, &at, 4, op, 36) == GZ_OK);
    if (alias != ~0ull) CHECK(gz_rec_put(b, 256, &at, 6, u, 8) == GZ_OK);
    if (odd) CHECK(gz_rec_put(b, 256, &at, (uint64_t)odd, u, 8) == GZ_OK);
    return at;
}

static void rd_record(const ct_world_t *w)
{
    uint8_t b[256], id[32];
    size_t n;
    rd_open(w);
#define LOADS(want) CHECK(op_load_with(0x00050026u, b, n) == (want))
    n = rd_rec(b, CT_ID, 0x3d, 0, 9, 0);  LOADS(GZ_OK);
    n = rd_rec(b, CT_ID, 0x3d, 0, ~0ull, 0);  LOADS(GZ_OK);        /* a member that has not heard its address yet */
    n = rd_rec(b, CT_ID, 0x3d, 0, 9, 7);  LOADS(GZ_OK);            /* an odd field it does not know */
    n = rd_rec(b, CT_ID, 0x3d, 0, 9, 8);  LOADS(GZ_ERR_VERSION);   /* an even one; kills op2-live-even */
    n = rd_rec(b, CT_ID, 0x3e, 0, 9, 0);  LOADS(GZ_ERR_CORRUPT);   /* another funding; kills op2-live-rec-funding */
    n = rd_rec(b, CT_ID, 0x3d, 1, 9, 0);  LOADS(GZ_ERR_CORRUPT);
    n = rd_rec(b, CT_ID, 0x3d, 0, 0, 0);  LOADS(GZ_ERR_CORRUPT);
    memcpy(id, CT_ID, 32);
    id[3] ^= 1;
    n = rd_rec(b, id, 0x3d, 0, 9, 0);  LOADS(GZ_ERR_CORRUPT);      /* no such channel */
    rd_live(1, w, 0x3d);
    n = rd_rec(b, CT_ID, 0x3d, 0, ~0ull, 0);  LOADS(GZ_ERR_CORRUPT);   /* twice, and nothing new; kills op2-live-rec-twice */
    n = rd_rec(b, CT_ID, 0x3d, 0, 9, 0);  LOADS(GZ_OK);
    rd_live(0, w, 0x3d);
    rd_pump();
    CHECK(ct_chan(1)->live.alias);
    n = rd_rec(b, CT_ID, 0x3d, 0, 9, 0);  LOADS(GZ_ERR_CORRUPT);   /* its address changed */
#undef LOADS
    rd_end();
}

static size_t rd_guard_rec(uint8_t *b, const uint8_t scope[32], uint8_t state)   /* funding_guard, as funding.c saves it */
{
    uint8_t op[36], u4[4], u8[8] = {0};
    size_t at = 0;
    memset(op, 0x3d, 32);
    memset(op + 32, 0, 4);
    CHECK(gz_rec_put(b, 256, &at, 2, scope, 32) == GZ_OK && gz_rec_put(b, 256, &at, 4, op, 36) == GZ_OK &&
          gz_rec_put(b, 256, &at, 6, &state, 1) == GZ_OK && gz_rec_put(b, 256, &at, 8, op, 36) == GZ_OK);
    gz_put_u32(u4, 3);
    CHECK(gz_rec_put(b, 256, &at, 10, u4, 4) == GZ_OK);
    gz_put_u32(u4, 1000);
    CHECK(gz_rec_put(b, 256, &at, 12, u4, 4) == GZ_OK);
    if (state == GZ_FUND_G_VOID) CHECK(gz_rec_put(b, 256, &at, 14, u8, 8) == GZ_OK);
    return at;
}

/* The start after a program was killed between the funding's Live and its channels': the journal's own guard says it. */
static void rd_repair(const ct_world_t *w)
{
    rd_open(w);
    for (int g = 0; g < 4; g++) {
        static const uint8_t state[] = {GZ_FUND_G_LIVE, GZ_FUND_G_REORGED, GZ_FUND_G_VOID, GZ_FUND_G_UNGUARDED};
        uint8_t why;
        uint8_t b[2][256];
        h_batch_t *t = &N[1].batches[N[1].n_batches], keep = *t;
        gz_record_t rec[2];
        chp_chan_t *k;
        *t = N[1].batches[N[1].n_batches - 1];
        for (int i = 0; i <= 1; i++) {
            rec[i].type = GZ_FUND_REC_GUARD;
            rec[i].bytes.data = b[i];
            rec[i].bytes.len = rd_guard_rec(b[i], w->scope, i || g == 3 ? state[g] : (uint8_t)GZ_FUND_G_LIVE);
        }
        t->recs = rec;
        t->n = g == 1 || g == 2 ? 2 : 1;                           /* a funding never guarded has that one record */
        t->id.sequence++;
        CHECK(op_replay(1, N[1].n_batches + 1, &k) == GZ_OK);
        CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->live.have == (g == 0));   /* kills op2-start-no-repair, op2-start-any-guard */
        CHECK(rd_notice(SCRATCH, "cu", &why) == (g == 3 ? ATT_NOT_USABLE : 0) && why == (g == 3 ? 3 : 0));   /* kills op2-start-refused-quiet */
        op_replay_end();
        *t = keep;
    }
    rd_end();
}

static void rd_append(int n, uint32_t type, const uint8_t *b, size_t len)   /* one more batch in node n's journal */
{
    h_batch_t *t = &N[n].batches[N[n].n_batches];
    uint8_t *d = malloc(len + 1);
    *t = N[n].batches[N[n].n_batches - 1];
    memcpy(d, b, len);
    t->recs = calloc(1, sizeof *t->recs);
    t->recs[0].type = type;
    t->recs[0].bytes.data = d;
    t->recs[0].bytes.len = len;
    t->n = 1;
    t->id.sequence++;
    N[n].n_batches++;
}

/* Node n's journal goes on with what SCRATCH, started from it, saved since. */
static void rd_adopt(int n)
{
    for (size_t b = N[n].n_batches; b < N[SCRATCH].n_batches; b++) {
        const h_batch_t *s = &N[SCRATCH].batches[b];
        h_batch_t *d = &N[n].batches[N[n].n_batches++];
        *d = *s;
        d->recs = calloc(s->n ? s->n : 1, sizeof *d->recs);
        for (size_t i = 0; i < s->n; i++) {
            uint8_t *c = malloc(s->recs[i].bytes.len + 1);
            if (s->recs[i].bytes.len) memcpy(c, s->recs[i].bytes.data, s->recs[i].bytes.len);
            d->recs[i] = s->recs[i];
            d->recs[i].bytes.data = c;
        }
    }
    N[n].incarnation = N[SCRATCH].incarnation;
}

/* The stop's reason (field 29) in node n's newest record of the channel, when that record says it is stopped by one. */
static int rd_saved_why(int n)
{
    int why = 0;
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t i = 0; i < N[n].batches[b].n; i++) {
            const gz_record_t *r = &N[n].batches[b].recs[i];
            gz_bytes_t id, v;
            if (r->type < 0x00050006u || r->type > 0x00050014u || gz_rec_find(r->bytes, 2, &id) != 1 || memcmp(id.data, CT_ID, 32)) continue;
            why = gz_rec_find(r->bytes, 29, &v) == 1 && v.len == 1 ? v.data[0] : 0;
        }
    return why;
}

/* The reason's field (29) as a start reads it, in the member's newest record: 1 or 2, one byte, and only in a record whose
 * channel is stopped. */
static void rd_stop_field(void)
{
    static const uint8_t two = 2;
    const gz_record_t *last = NULL, *c0 = NULL;
    uint8_t *b;
    gz_bytes_t v;
    size_t at;
    for (size_t t = 0; t < N[1].n_batches; t++)
        for (size_t i = 0; i < N[1].batches[t].n; i++) {
            const gz_record_t *r = &N[1].batches[t].recs[i];
            if (r->type < 0x00050006u || r->type > 0x00050014u || gz_rec_find(r->bytes, 2, &v) != 1 || memcmp(v.data, CT_ID, 32)) continue;
            if (r->type == OP_REC_COMMIT0) c0 = r;
            last = r;
        }
    CHECK(c0 && last && gz_rec_find(last->bytes, 29, &v) == 1 && v.len == 1 && v.data == last->bytes.data + last->bytes.len - 1);
    if (!c0 || !last || gz_rec_find(last->bytes, 29, &v) != 1) return;
    b = malloc(last->bytes.len + c0->bytes.len + 16);
    memcpy(b, last->bytes.data, last->bytes.len);
    for (uint8_t x = 0; x <= 3; x++) {
        b[last->bytes.len - 1] = x;
        CHECK(op_load_with(last->type, b, last->bytes.len) == (x == 1 || x == 2 ? GZ_OK : GZ_ERR_CORRUPT));   /* kills op2-stop-any-why */
    }
    memcpy(b, c0->bytes.data, c0->bytes.len);
    at = c0->bytes.len;
    CHECK(gz_rec_put(b, c0->bytes.len + 16, &at, 29, &two, 1) == GZ_OK);
    CHECK(op_load_with(c0->type, b, at) == GZ_ERR_CORRUPT);        /* not stopped; kills op2-stop-why-running */
    free(b);
}

/* The channel's item at node n and its factory's exit (local-api.md 11.4): shown while the exit runs, gone once it is
 * over. The exit is a bare entry of the exit engine, in memory lent to the node for this check alone. */
static void rd_exit_over(int n, const ct_world_t *w, const char *kind)
{
    gz_node_t *c = N[n].n;
    void *mem = calloc(1, gz_node_exit_size());
    gz_xe_t *x;
    uint8_t why;
    if (!mem) abort();
    CHECK(!gz_xs_on(c) && rd_notice(n, kind, &why));
    N[n].cfg.exit_mem = c->cfg.exit_mem = mem;
    N[n].cfg.exit_mem_size = c->cfg.exit_mem_size = gz_node_exit_size();
    CHECK(gz_xs_init(c) == GZ_OK && gz_xs_on(c));
    c->xs_used[0] = 1;
    x = (gz_xe_t *)c->xs_mem;
    memcpy(x->scope, w->scope, 32);
    ct_chan(n)->hint.shown = 1;                                    /* the host's notice was shown (hostrec_chan.h) */
    for (int over = 0; over <= 1; over++) {
        x->ended = over;
        w_tip(n, 1005);
        CHECK(ct_chan(n)->hint.shown == !over);                    /* kills hint-after-exit */
        CHECK(gz_xs_find(c, w->scope) == x && (rd_notice(n, kind, &why) == 0) == over);   /* kills op2-notice-after-exit */
    }
    c->xs_used[0] = 0;
    N[n].cfg.exit_mem = c->cfg.exit_mem = NULL;
    N[n].cfg.exit_mem_size = c->cfg.exit_mem_size = 0;
    CHECK(gz_xs_init(c) == GZ_OK && !gz_xs_on(c));
    free(mem);
}

/* CH-21 (channel.md 12.3; exit.md 6.7): node RD_WHO comes back from a backup taken after both were ready. Its state may
 * be an old one, so the channel is stopped, on record with its reason, before anything is said: it sends no
 * channel_reestablish or channel_ready, takes nothing, and tells the other side with close_request, once a connection;
 * the other side stops too, and nobody pays into the channel. Both persons are shown it. RD_MODE 0; 1: a record of the
 * channel was saved since the restore; 2: this is the very start after the restore, with no record of it yet; 3: the
 * other side's funding is reorganised away when the word comes. */
static void rd_backup(const ct_world_t *w)
{
    static const uint8_t mark[3] = {3, 1, 0};
    const gz_record_t *c0 = NULL;
    const int other = 1 - RD_WHO, host = RD_WHO == 0;
    size_t s0, m0, upto;
    uint8_t why;
    rd_open(w);
    rd_live(0, w, 0x3d);
    rd_live(1, w, 0x3d);
    CHECK(ct_chan(RD_WHO)->live.shown);   /* payment.md PM-4a: this run's chain has the funding. Kills payonce-since-reported */
    rd_pump();
    rd_down();
    CHECK(!rd_notice(other, "rc", &why) && !rd_notice(other, "cu", &why));
    {
        const int b = op_batch_of(RD_WHO, OP_REC_COMMIT0, 0, 0, 0);
        for (size_t i = 0; b >= 0 && i < N[RD_WHO].batches[b].n; i++)
            if (N[RD_WHO].batches[b].recs[i].type == OP_REC_COMMIT0) c0 = &N[RD_WHO].batches[b].recs[i];
    }
    CHECK(c0 != NULL);
    if (RD_MODE != 2) rd_append(RD_WHO, GZ_RECORD_RESTORED, mark, sizeof mark);
    if (RD_MODE == 1 && c0) rd_append(RD_WHO, OP_REC_COMMIT0, c0->bytes.data, c0->bytes.len);
    s0 = NSENT;
    CT_RESTORED = RD_MODE == 2;
    upto = N[RD_WHO].n_batches;
    if (!rd_kill(RD_WHO, upto)) { CT_RESTORED = 0; return; }
    CT_RESTORED = 0;
    CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->active && ct_chan(SCRATCH)->from_backup);   /* kills op2-backup-forgotten, op2-backup-at-start */
    if (!ct_chan(SCRATCH)) return;
    CHECK(ct_chan(SCRATCH)->e.p.stopped && op_channel_sends(SCRATCH, s0) == 0);   /* kills op2-backup-runs */
    CHECK(h_said(&N[SCRATCH], 0, "chan-stopped") && h_said(&N[SCRATCH], 0, "what=restored") && rd_saved_why(SCRATCH) == 1);   /* kills op2-stop-unsaved, op2-stop-no-why */
    CHECK(rd_notice(SCRATCH, host ? "cu" : "rc", &why) == (host ? ATT_NOT_USABLE : ATT_RESTORED_AT_RISK) && why == (host ? 1 : 0));   /* kills op2-restored-not-told */
    if (!host) {   /* payment.md PM-4a: the restore is not dated by a tip, however right, while the only channel is an older one */
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = 1002;
        ev.u.chain.block_time = (uint32_t)(NOW / 1000u);
        CHECK(!ct_chan(SCRATCH)->live.shown);   /* an earlier run's chain showed it, not this one's */
        ct_chan(SCRATCH)->live.shown = 1;
        CHECK(ct_chan(SCRATCH)->live.have && !gz_chp_opened_since(N[SCRATCH].n));   /* kills payonce-since-backup */
        CHECK(w_event(SCRATCH, &ev) == GZ_OK && N[SCRATCH].n->np.restore_open && np_restored_at(N[SCRATCH].n) == UINT64_MAX);
        ct_chan(SCRATCH)->live.shown = 0;
    }
    if (RD_MODE == 3) {
        rd_guard(other, w, 0x3d, GZ_FUND_G_REORGED);
        w_tip(other, 1003);
    }
    w_tip(SCRATCH, 1002);
    for (int conn = 0; conn < 2; conn++) {
        const size_t b0 = N[other].n_batches;
        s0 = NSENT;
        m0 = h_mark(&N[other]);
        rd_up();
        rd_pump();
        CHECK(sent_count(SCRATCH, s0, 1052) == 1 && op_channel_sends(SCRATCH, s0) == 1);   /* kills op2-stop-not-sent, op2-stop-sent-twice, op2-restored-asks-none */
        CHECK(ct_chan(other)->e.p.stopped && rd_saved_why(other) == 2);   /* kills op2-stop-not-heard */
        CHECK(h_said(&N[other], m0, "what=other_side") == !conn && (N[other].n_batches > b0) == !conn);
        CHECK(sent_count(other, s0, 1052) == 0 && (conn == 0 || op_channel_sends(other, s0) == 0));
        CHECK(rd_notice(other, "cu", &why) == ATT_NOT_USABLE && why == 2);   /* kills op2-other-not-told */
        /* nobody pays into it: the host's offer, on either side of the restore, and the member's invoice */
        rd_let(RD_M);
        CHECK(rd_pay_at(RD_H, 0x54) == 409);
        CHECK(rd_invoice(RD_M, "not_live"));
        w_tip(SCRATCH, 1003 + (uint32_t)conn);
        w_tip(other, 1003 + (uint32_t)conn);
        CHECK(sent_count(SCRATCH, s0, 1052) == 1);                 /* once a connection */
        rd_down();
    }
    rd_exit_over(SCRATCH, w, host ? "cu" : "rc");
    rd_exit_over(other, w, "cu");
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK && gz_node_error_status(N[other].n) == GZ_OK);
    if (!host) {   /* a restored member's item stays until the spend of its channel's output is buried */
        chp_chan_t *k = ct_chan(SCRATCH);
        k->on_chain = k->fund_seen = 1;
        k->fund_conf = CHP_BURY - 1;
        w_tip(SCRATCH, 1006);
        CHECK(rd_notice(SCRATCH, "rc", &why) == ATT_RESTORED_AT_RISK);   /* kills op2-notice-ends-early */
        k->fund_conf = CHP_BURY;
        w_tip(SCRATCH, 1007);
        CHECK(!rd_notice(SCRATCH, "rc", &why));                    /* kills op2-notice-forever */
    }
    upto = N[other].n_batches;
    rd_end();
    if (host && RD_MODE == 0) rd_stop_field();
    /* the other side started again: still stopped, for the same reason, still shown, and it says nothing */
    if (!rd_kill(other, upto)) return;
    CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->e.p.stopped);
    CHECK(rd_notice(SCRATCH, "cu", &why) == ATT_NOT_USABLE && why == 2);   /* kills op2-stop-why-unread */
    s0 = NSENT;
    w_tip(SCRATCH, 1010);
    w_peer(SCRATCH, &CT_LINK[other], 1, other, 0, 0);
    CHECK(op_channel_sends(SCRATCH, s0) == 0);
    rd_end();
    /* and the told side comes back from a backup itself, taken after it was told: restored is its reason from now on */
    rd_append(other, GZ_RECORD_RESTORED, mark, sizeof mark);
    if (!rd_kill(other, upto + 1)) return;
    CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->e.p.stopped && rd_saved_why(SCRATCH) == 1);   /* kills op2-told-then-restored */
    CHECK(rd_notice(SCRATCH, other ? "rc" : "cu", &why) == (other ? ATT_RESTORED_AT_RISK : ATT_NOT_USABLE) && why == (other ? 0 : 1));
    s0 = NSENT;
    w_tip(SCRATCH, 1011);
    w_peer(SCRATCH, &CT_LINK[other], 1, other, 0, 0);
    w_tip(SCRATCH, 1012);
    CHECK(sent_count(SCRATCH, s0, 1052) == 1 && op_channel_sends(SCRATCH, s0) == 1);
    /* the restored side's own next start: stopped for the same reason, nothing saved again, said once a connection */
    rd_adopt(other);
    rd_end();
    if (!rd_kill(other, N[other].n_batches)) return;
    CHECK(ct_chan(SCRATCH) && ct_chan(SCRATCH)->e.p.stopped && rd_saved_why(SCRATCH) == 1 && !h_said(&N[SCRATCH], 0, "chan-stopped"));
    CHECK(rd_notice(SCRATCH, other ? "rc" : "cu", &why) == (other ? ATT_RESTORED_AT_RISK : ATT_NOT_USABLE) && why == (other ? 0 : 1));
    s0 = NSENT;
    w_tip(SCRATCH, 1013);
    w_peer(SCRATCH, &CT_LINK[other], 1, other, 0, 0);
    w_tip(SCRATCH, 1014);
    CHECK(sent_count(SCRATCH, s0, 1052) == 1 && op_channel_sends(SCRATCH, s0) == 1);
    rd_end();
}

/* An earlier attempt's channel goes Live while the signer refuses its tree: the person is told, and it is tried again at
 * every new block, not at the next start; once it is bound the item is withdrawn and the exchange begins. RD_MODE 1: it
 * is the channel's index that the signer refused at the start and still does: nothing is asked of it before it takes it. */
static void rd_rebind(const ct_world_t *w)
{
    uint8_t first[32], why;
    size_t s0;
    chp_chan_t *k;
    op_world(w);
    memcpy(first, CT_ID, 32);
    for (int a = 0; a < 2; a++) {
        if (a) {
            op_next(w, 0x71);
            CHECK(op_reserve() == 1);
        }
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
        op_withheld();
    }
    op_flush();
    memcpy(CT_ID, first, 32);
    k = ct_chan(1);
    CHECK(k && !k->active);
    if (!k) return;
    s0 = NSENT;
    CT_HOLD_REFUSE = RD_MODE == 0;
    FC_INDEX_REFUSE = RD_MODE == 1;
    if (RD_MODE == 1) op_idx(1)->refused = 1;
    rd_guard(1, w, 0x3d, GZ_FUND_G_LIVE);
    rd_report(1, w, GZ_FUND_R_FUNDED_LATE, 0x3d);
    w_tip(1, 1001);
    CHECK(!k->active && k->live.have);                             /* kills op2-index-any */
    CHECK(rd_notice(1, "cu", &why) == ATT_NOT_USABLE && why == 5); /* kills op2-bind-not-told */
    w_tip(1, 1002);
    CHECK(!k->active && rd_notice(1, "cu", &why) && op_channel_sends(1, s0) == 0);
    CT_HOLD_REFUSE = 0;
    FC_INDEX_REFUSE = 0;
    w_tip(1, 1003);
    CHECK(k->active && !rd_notice(1, "cu", &why) && sent_count(1, s0, 1048) == 1);   /* kills op2-bind-once, op2-index-not-asked, op2-notice-stays */
    RD_H = 0;
    RD_M = 1;
    rd_end();
}

/* A channel no start binds (its attempt was not the newest), bound only when its funding turns out Live. RD_MODE 0 and 1:
 * the member came back from a backup in between, its connection made before the Live report (0) or after it (1): stopped
 * as it is bound, before anything is said. 2: the host said close_request before the member knew of the Live: it is
 * kept, and the channel is stopped as it is bound. */
static void rd_loaded_all(int n)                                       /* every attempt's round, as its journal gives it back */
{
    memcpy(N[n].n->sign->rounds, N[1].n->sign->rounds, sizeof N[n].n->sign->rounds);
}
static void rd_late_stopped(const ct_world_t *w)
{
    static const uint8_t mark[3] = {3, 1, 0};
    const int from = RD_MODE != 2;
    uint8_t first[32], why;
    size_t s0, m0;
    int at = 1;
    chp_chan_t *k;
    op_world(w);
    memcpy(first, CT_ID, 32);
    for (int a = 0; a < 2; a++) {
        if (a) {
            op_next(w, 0x71);
            CHECK(op_reserve() == 1);
        }
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
        op_withheld();
    }
    op_flush();
    memcpy(CT_ID, first, 32);
    if (from) {
        rd_append(1, GZ_RECORD_RESTORED, mark, sizeof mark);
        rd_down();
        W_LOADED = rd_loaded_all;
        at = rd_kill(1, N[1].n_batches) ? SCRATCH : -1;
        W_LOADED = NULL;
        if (at < 0) return;
    }
    k = rd_chan_of(at, first);
    CHECK(k && !k->active && k->from_backup == from);
    if (!k) return;
    s0 = NSENT;
    m0 = h_mark(&N[at]);
    if (RD_MODE == 0) w_peer(at, &CT_LINK[1], 1, 1, 0, 0);
    if (!from) {
        uint8_t b[34] = {2, 32};
        memcpy(b + 2, first, 32);
        w_msg(at, &CT_LINK[1], 1052, w->scope, b, sizeof b);
        CHECK(!k->active && op_channel_sends(at, s0) == 0);
    }
    rd_guard(at, w, 0x3d, GZ_FUND_G_LIVE);
    if (RD_MODE == 0) N[at].n->chp->lv_saves = CHP_LV_SAVES;       /* another channel's stop took this step's save */
    rd_report(at, w, GZ_FUND_R_FUNDED_LATE, 0x3d);
    if (RD_MODE == 0)                                              /* stopped at once, and neither said nor shown before it is on record */
        CHECK(k->e.p.stopped && k->stop_due && rd_saved_why(at) == 0 && !rd_notice(at, "rc", &why) && op_channel_sends(at, s0) == 0);   /* kills op2-stop-shown-unsaved */
    if (RD_MODE == 1) w_peer(at, &CT_LINK[1], 1, 1, 0, 0);
    w_tip(at, 1002);
    CHECK(k->active && k->e.p.stopped && rd_saved_why(at) == (from ? 1 : 2) && h_said(&N[at], m0, "chan-stopped"));   /* kills op2-late-restored-runs, op2-stop-early-lost, op2-stop-early-unused */
    CHECK(sent_count(at, s0, 1048) == 0 && sent_count(at, s0, 1032) == 0 && sent_count(at, s0, 1052) == from);
    CHECK(rd_notice(at, from ? "rc" : "cu", &why) == (from ? ATT_RESTORED_AT_RISK : ATT_NOT_USABLE) && why == (from ? 0 : 2));
    if (from) {   /* the second lock alone, the stop taken away by hand: still no channel_reestablish on a new connection */
        k->e.p.stopped = 0;
        s0 = NSENT;
        w_peer(at, &CT_LINK[1], 0, 1, 0, 0);
        w_peer(at, &CT_LINK[1], 1, 1, 0, 0);
        w_tip(at, 1003);
        CHECK(sent_count(at, s0, 1048) == 0 && !k->reest_sent);    /* kills op2-restored-reest */
        {   /* nor is anything taken from a host that does not wait for it: its offer is dropped before the engine has it */
            uint8_t b[94] = {2, 32};
            const size_t m1 = h_mark(&N[at]);
            memcpy(b + 2, first, 32);
            b[34] = 4; b[35] = 8;                                  /* payment 0 */
            b[44] = 6; b[45] = 8;
            gz_put_u64(b + 46, 600000u);
            b[54] = 8; b[55] = 32;
            memset(b + 56, 0x5c, 32);
            b[88] = 10; b[89] = 4;
            gz_put_u32(b + 90, 1200u);
            s0 = NSENT;
            w_msg(at, &CT_LINK[1], 1034, w->scope, b, sizeof b);
            CHECK(h_said(&N[at], m1, "chan-drop") && h_said(&N[at], m1, "why=restored"));   /* kills op2-restored-takes */
            CHECK(k->e.p.n_upd == 0 && !k->e.p.failed && NSENT == s0);
        }
    }
    CHECK(gz_node_error_status(N[at].n) == GZ_OK);
    RD_H = 0;
    RD_M = at;
    rd_end();
}

/* The opt-in host reserve (terms.md 4.2a) over the whole of a round's opening: commitment 0, Live, channel_ready, a
 * start of side RD_WHO and its return from a backup. RD_MODE 0: both say 2,337. 1: the member's accept_channel says
 * 40,000, as after a newer join the host did not take; the host keeps that on record and goes by the larger, as far. */
static void rd_reserve(const ct_world_t *w)
{
    static const uint8_t mark[3] = {3, 1, 0};
    const uint64_t mine = RD_MODE ? 40000 : 2337, kept[2] = {2337, mine};
    const int refused = RD_MODE && RD_WHO;                         /* its seat's join says 2,337: that start knows no terms */
    uint64_t said = 0, owed = 1;
    size_t s0, b0;
    uint8_t why;
    chp_chan_t *k;
    N[1].n->slots[gz_route_slot_by_scope(N[1].n, w->scope)].lobby.m.host_reserve = mine;
    rd_open(w);
    if (!ct_chan(0) || !ct_chan(1)) return;
    for (int n = 0; n <= 1; n++) {
        gz_ch_commit_t own, other;
        k = ct_chan(n);
        CHECK(k->ct.host_reserve == kept[n] && k->e.cfg.host_reserve == mine);
        CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.own_state, (gz_ch_side_t)k->role, &own) == GZ_CH_OK);
        CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.other_state, (gz_ch_side_t)!k->role, &other) == GZ_CH_OK);
        CHECK(own.host_main >= mine && other.host_main >= mine && k->e.p.own_state.member_balance == 0);
    }
    CHECK(ct_evidence(0, &said) == RD_MODE && (!RD_MODE || said == mine));
    s0 = NSENT;
    rd_live(0, w, 0x3d);
    rd_live(1, w, 0x3d);
    rd_pump();
    rd_ready(s0, __LINE__);
    CHECK(ct_chan(0)->e.cfg.host_reserve == mine && ct_chan(1)->e.cfg.host_reserve == mine);
    rd_let(1);
    CHECK(ct_grind(&ct_chan(1)->ct) == mine && CT_OWED == 100000 - mine);   /* a hostile host, on a channel at Live */
    rd_down();

    /* a start, its round on record: the same values, and ready again; or, its seat's join another, no terms and no
     * channel, which the person is told, and its state is still read for the end date */
    b0 = N[RD_WHO].n_batches;
    W_LOADED = RD_WHO ? rd_loaded_all : NULL;
    if (!rd_kill(RD_WHO, b0)) { W_LOADED = NULL; return; }
    W_LOADED = NULL;
    k = ct_chan(SCRATCH);
    CHECK(k && h_said(&N[SCRATCH], 0, "chan-terms-refused") == refused);
    if (!k) return;
    s0 = NSENT;
    w_tip(SCRATCH, 1002);
    rd_up();
    rd_pump();
    if (refused) {
        CHECK(h_said(&N[SCRATCH], 0, "why=reserve") && !k->active && op_channel_sends(SCRATCH, s0) == 0);
        /* payment.md PM-4a: nothing is paid over it, so it dates no restore either, though its funding was shown */
        k->live.shown = 1;
        CHECK(k->key_epoch == N[SCRATCH].n->np.epoch && !gz_chp_opened_since(N[SCRATCH].n));
        k->live.shown = 0;
        CHECK(rd_notice(SCRATCH, "cu", &why) == ATT_NOT_USABLE && why == GZ_UNUSABLE_NOT_BOUND);
        CHECK(gz_chp_owed(N[SCRATCH].n, w->scope, NULL, &owed) == 1 && owed == 0);
    } else {
        CHECK(k->ct.host_reserve == kept[RD_WHO] && k->e.cfg.host_reserve == mine);   /* Kills hostres-larger-restart */
        rd_ready(s0, __LINE__);
        k->live.shown = 1;
        CHECK(gz_chp_opened_since(N[SCRATCH].n) == RD_WHO);   /* a member's with a reserve dates one like any other (PM-4a) */
        k->live.shown = 0;
    }
    rd_end();

    /* and back from a backup: stopped, the values as saved, and nothing paid in */
    rd_append(RD_WHO, GZ_RECORD_RESTORED, mark, sizeof mark);
    if (refused || !rd_kill(RD_WHO, N[RD_WHO].n_batches)) return;
    k = ct_chan(SCRATCH);
    CHECK(k && k->active && k->e.p.stopped && k->ct.host_reserve == kept[RD_WHO] && k->e.cfg.host_reserve == mine);
    w_tip(SCRATCH, 1003);
    rd_up();
    rd_pump();
    rd_let(RD_M);
    CHECK(rd_pay_at(RD_H, 0x55) == 409 && rd_invoice(RD_M, "not_live"));
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK && gz_node_error_status(N[1 - RD_WHO].n) == GZ_OK);
    rd_end();
}

/* ---- beside the host's own payments and the penalties sent again (payment.md 15a; channel.md 10.3b) ------------- */

/* The member's invoice of 600 sat as the host's command takes it (GZ_PAY_CMD_INVOICE_LEN), naming the address `scid`. */
static uint64_t RD_MSAT;
static void rd_bill(uint8_t b[GZ_PAY_CMD_INVOICE_LEN], const uint8_t hash[32], const uint8_t secret[32], uint32_t c, uint64_t scid)
{
    const chp_t *h = N[RD_H].n->chp, *m = N[RD_M].n->chp;
    memset(b, 0, GZ_PAY_CMD_INVOICE_LEN);
    memcpy(b, hash, 32);
    memcpy(b + 32, secret, 32);
    b[64] = 1;
    gz_put_u64(b + 65, RD_MSAT);
    gz_put_u32(b + 73, c);
    gz_put_u64(b + 77, NOW / 1000 + 3600);
    memcpy(b + 85, m->pay.cfg.ch[ct_chan(RD_M) - m->ch].node_id, 33);
    memcpy(b + 118, h->pay.cfg.ch[ct_chan(RD_H) - h->ch].host_id, 33);
    gz_put_u64(b + 151, scid);
}
/* The host's own command to pay it (CHP_CMD_HOSTPAY): 1 when it is refused for `why` (NULL: taken), and then nothing of
 * it is saved or sent. */
static int rd_hostpay(const uint8_t b[GZ_PAY_CMD_INVOICE_LEN], const char *why)
{
    static uint8_t rid[4] = {'h', 'p', '-', 0};                   /* a request of its own each time (HP-7) */
    const size_t s0 = NSENT, m0 = h_mark(&N[RD_H]), b0 = N[RD_H].n_batches;
    uint8_t cmd[512], code[2];
    size_t at = 0;
    gz_event_t ev;
    rid[3]++;
    gz_put_u16(code, 0x7e98);
    CHECK(gz_rec_put(cmd, sizeof cmd, &at, GZ_CMD_REC_REQUEST_ID, rid, sizeof rid) == GZ_OK && gz_rec_put(cmd, sizeof cmd, &at, 8, code, 2) == GZ_OK &&
          gz_rec_put(cmd, sizeof cmd, &at, 12, CT_ID, 32) == GZ_OK && gz_rec_put(cmd, sizeof cmd, &at, 14, b, GZ_PAY_CMD_INVOICE_LEN) == GZ_OK);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes = (gz_bytes_t){cmd, at};
    CHECK(w_event(RD_H, &ev) == GZ_OK);
    if (!why && h_said(&N[RD_H], m0, "result 202")) return 1;
    if (why && h_said(&N[RD_H], m0, "result 409") && h_said(&N[RD_H], m0, why) && op_channel_sends(RD_H, s0) == 0 && N[RD_H].n_batches == b0) return 1;
    for (size_t i = m0; i < N[RD_H].n_log; i++) if (N[RD_H].log[i].a.kind == GZ_ACTION_NOTIFY) printf("  not %s: %s\n", why ? why : "taken", N[RD_H].log[i].text);
    return 0;
}
static const gz_pay_outp_t *rd_outp(int n, const uint8_t hash[32])
{
    const gz_pay_t *p = &N[n].n->chp->pay;
    for (uint32_t i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->p.outp[i].used && !memcmp(p->p.outp[i].hash, hash, 32)) return &p->p.outp[i];
    return NULL;
}
/* This world's node keys are no curve points, so BOLT 4's onion cannot be made here (test_payment_onion's): the two hops
 * in the clear, the outer layer telling the inner one apart. */
static int rd_onion(void *ctx, const uint8_t host_id[33], const gz_pay_hop_t *h1, const uint8_t payee_id[33], const gz_pay_hop_t *h2,
                    const uint8_t hash[32], uint8_t onion[GZ_PAY_ONION_LEN])
{
    (void)ctx; (void)host_id; (void)payee_id; (void)hash;
    memset(onion, 0, GZ_PAY_ONION_LEN);
    onion[0] = 1;
    memcpy(onion + 1, h1, sizeof *h1);
    memcpy(onion + 1 + sizeof *h1, h2, sizeof *h2);
    return 0;
}
static uint16_t rd_peel(void *ctx, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32], gz_pay_hop_t *hop,
                        uint8_t next[GZ_PAY_ONION_LEN])
{
    (void)ctx; (void)ch; (void)hash;
    memcpy(hop, onion + 1 + (onion[0] ? 0 : sizeof *hop), sizeof *hop);
    if (!hop->final) {
        memcpy(next, onion, GZ_PAY_ONION_LEN);
        next[0] = 0;
    }
    return 0;
}
static void rd_let_host(int n)   /* rd_let, the host's side */
{
    ct_chan(n)->e.cfg.gate_passed = 1;
    ct_chan(n)->e.cfg.gate = ct_gate;
}

/* Node n's payment engine, the switch of every payment on for its channel: what the gate's yes writes for a solo tree
 * (chanpart.c pay_chan). Written here because nothing opens this world's leaf-pair factory: neither the gate's answer
 * (D-payon-1) nor --test-pay-live, which speaks of a stand-in channel alone (D-fix462-2). */
static void rd_switch(int n)
{
    chp_t *p = N[n].n->chp;
    const chp_chan_t *k = ct_chan(n);
    CHECK(k && !k->pay_open && p->pay_ready && p->pay.cfg.ch[k - p->ch].e == &k->e);
    p->pcfg.ch[k - p->ch].design2 = p->pay.cfg.ch[k - p->ch].design2 = 1;
}

/* The host pays its member's invoice over a channel that has just opened: not before both said channel_ready, and only an
 * invoice that names the address the host drew (never the one anybody can work out). Then the channel stops with a second
 * payment on its way. RD_MODE 0: the member came back from a backup and says close_request; 1: the host itself came back
 * from one. Nothing more is offered, now or at a later tip or connection, and the payment is not on record as failed: the
 * member may hold it. */
static void rd_first_balance(const ct_world_t *w)
{
    static const uint8_t mark[3] = {3, 1, 0};
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN], amt[8], exp[8], hash[32], sec[32], close[34] = {2, 32};
    const gz_pay_outp_t *o;
    const gz_pay_inv_t *v;
    size_t s0;
    RD_MSAT = 600000;
    rd_open(w);
    memset(hash, 0x61, 32);
    memset(sec, 0x62, 32);
    rd_bill(b, hash, sec, 18, 0);
    rd_let_host(0);
    CHECK(rd_hostpay(b, "not_live"));                              /* not Live: no address, and none is 0 */
    rd_live(0, w, 0x3d);
    rd_switch(0);
    rd_bill(b, hash, sec, 18, ct_chan(0)->live.alias);
    CHECK(rd_hostpay(b, "host_offline"));                          /* Live here, and the member has not said so */
    rd_live(1, w, 0x3d);
    rd_switch(1);
    rd_pump();
    rd_let(1);
    ct_chan(1)->e.cfg.host_stop_credit = gz_ct_stop(&ct_chan(1)->ct, 1);   /* the second lock (MT-58), lifted as the tests of the dates do */
    gz_put_u64(amt, 600);
    gz_put_u64(exp, 3600);
    h_arg_t i[2] = {{12, amt, 8}, {14, exp, 8}};
    for (int n = 0; n <= 1; n++) {
        N[n].n->chp->pay.cfg.onion.build = rd_onion;
        N[n].n->chp->pay.cfg.onion.peel = rd_peel;
    }
    (void)w_cmd(1, GZ_CMD_PAY_INVOICE, i, 2);                      /* on record; this world's keys sign no string of it */
    v = &N[1].n->chp->pay.p.inv[0];
    for (uint32_t j = 0; j < GZ_PAY_MAX_INV; j++) if (N[1].n->chp->pay.p.inv[j].used) v = &N[1].n->chp->pay.p.inv[j];
    CHECK(v->used && v->amount_msat == 600000);
    if (!v->used) return;
    memcpy(hash, v->hash, 32);
    rd_bill(b, v->hash, v->secret, v->c, gz_ct_alias(&ct_chan(0)->ct, CT_ID));
    CHECK(rd_hostpay(b, "not_live"));                            /* the address part one derived */
    rd_bill(b, v->hash, v->secret, v->c, ct_chan(0)->live.alias);
    CHECK(rd_hostpay(b, NULL));
    rd_pump();
    o = rd_outp(0, hash);
    /* in both sides' first commitments, and the member's to take; it takes none here: this world's transaction ids are
     * made up, and a member that cannot build the commitment it would claim from keeps its preimage (J-1) */
    CHECK(o && o->state == GZ_PAY_OUT_PENDING);
    for (int n = 0; n <= 1; n++) {
        const gz_che_persist_t *q = &ct_chan(n)->e.p;
        CHECK(!q->failed && !q->stopped && q->own_n == 1 && q->other_n == 1 && q->own_state.n_htlcs == 1 &&
              q->own_state.htlcs[0].amount == 600 && !memcmp(q->own_state.htlcs[0].payment_hash, hash, 32));
    }
    /* a second one is on its way, committed by the host and not yet with the member, when the channel stops */
    memset(hash, 0x63, 32);
    RD_MSAT = 300000;
    rd_bill(b, hash, sec, v->c, ct_chan(0)->live.alias);
    CHECK(rd_hostpay(b, NULL));
    if (RD_MODE == 0) {
        memcpy(close + 2, CT_ID, 32);
        w_msg(0, &CT_LINK[0], 1052, w->scope, close, sizeof close);
    } else {
        rd_append(0, GZ_RECORD_RESTORED, mark, sizeof mark);
        rd_down();
        if (!rd_kill(0, N[0].n_batches)) return;
        rd_let_host(SCRATCH);
    }
    CHECK(ct_chan(RD_H)->e.p.stopped);
    s0 = NSENT;
    memset(hash, 0x64, 32);
    rd_bill(b, hash, sec, v->c, ct_chan(RD_H)->live.alias);
    CHECK(rd_hostpay(b, "not_live"));
    rd_down();
    rd_up();
    w_tip(RD_H, 1003);
    w_tip(RD_H, 1004);
    CHECK(sent_count(RD_H, s0, 1034) == 0 && sent_count(RD_H, s0, 1036) == 0 && sent_count(RD_H, s0, 1048) == 0);
    for (int i = 0; i <= 1; i++) {
        if (i) memset(hash, 0x63, 32);
        else memcpy(hash, v->hash, 32);
        o = rd_outp(RD_H, hash);
        CHECK(o && o->state == GZ_PAY_OUT_PENDING);
    }
    CHECK(gz_node_error_status(N[RD_H].n) == GZ_OK);
    rd_end();
}

static void rd_spend(int n, gz_chain_kind_t kind, const uint8_t txid[32], uint32_t vout, const uint8_t spender[32], uint32_t conf)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    memcpy(ev.u.chain.outpoint.txid, txid, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = conf;
    CHECK(w_event(n, &ev) == GZ_OK);
}
static size_t rd_tip_sends(int n, uint32_t height)
{
    const size_t m0 = h_mark(&N[n]);
    w_tip(n, height);
    return h_count(&N[n], m0, GZ_ACTION_BROADCAST);
}

/* A member that came back from a backup is stopped, and answers an old state of its host all the same: every penalty its
 * file holds, at every tip; at rest on its own confirmation; sent again once a reorganisation takes that away, be it the
 * penalty's or the commitment's. The channel stays stopped, says nothing of its state, and its item stays shown until the
 * spend of its output is buried. */
static void rd_breach_restored(const ct_world_t *w)
{
    static const uint8_t mark[3] = {3, 1, 0};
    const gz_chw_entry_t *e;
    const gz_chw_pen_t *q;
    chp_chan_t *k;
    uint8_t why;
    size_t s0, all;
    rd_open(w);
    rd_live(0, w, 0x3d);
    rd_live(1, w, 0x3d);
    rd_pump();
    rd_let(1);
    CHECK(rd_pay_at(0, 0x74) == 200);
    rd_pump();
    CHECK(rd_settled());
    rd_append(1, GZ_RECORD_RESTORED, mark, sizeof mark);
    rd_down();
    LG_NUM[SCRATCH] = 0;                                           /* another journal: its own numbers and acts */
    LG_NIDS[SCRATCH] = 0;
    if (!rd_kill(1, N[1].n_batches)) return;
    k = ct_chan(SCRATCH);
    CHECK(k && k->e.p.stopped && k->stop_why == 1 && k->file->n_entries >= 2);
    if (!k || k->file->n_entries < 2) return;
    s0 = NSENT;
    e = &k->file->e[1];
    q = &k->file->pen[e->first];
    all = e->count;
    w_tip(SCRATCH, 1002);
    rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_SPENT, k->chan_txid, k->chan_vout, e->txid, 1);
    CHECK(k->n_breach == 1 && all > 0 && rd_tip_sends(SCRATCH, 1003) == all);
    for (int whole = 0; whole <= 1; whole++) {
        size_t rest;
        rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_SPENT, q->prev_txid, q->prev_vout, q->txid, 1);
        rest = rd_tip_sends(SCRATCH, 1004 + 2 * (uint32_t)whole);
        CHECK(rest < all);                                         /* that input's penalties rest */
        if (whole) rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_UNSPENT, k->chan_txid, k->chan_vout, e->txid, 0);
        else rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_UNSPENT, q->prev_txid, q->prev_vout, q->txid, 0);
        CHECK(rd_tip_sends(SCRATCH, 1005 + 2 * (uint32_t)whole) == all);
        CHECK(k->e.p.stopped && rd_notice(SCRATCH, "rc", &why) == ATT_RESTORED_AT_RISK);
    }
    w_peer(SCRATCH, &CT_LINK[1], 1, 1, 0, 0);
    CHECK(sent_count(SCRATCH, s0, 1048) == 0 && sent_count(SCRATCH, s0, 1032) == 0);
    rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_SPENT, k->chan_txid, k->chan_vout, e->txid, CHP_BURY);
    CHECK(rd_tip_sends(SCRATCH, 1010) == all && !rd_notice(SCRATCH, "rc", &why));   /* buried: the item goes, the penalties do not */
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    rd_end();
}

static void rd_run(void (*body)(const ct_world_t *w), uint32_t seat)
{
    CT_BODY = body;
    zd_gate_at(seat);
    CT_BODY = NULL;
}

static void test_chan_ready(void)
{
    for (RD_FIRST = 0; RD_FIRST <= 1; RD_FIRST++) rd_run(rd_once, 1);
    for (RD_WHO = 0; RD_WHO <= 1; RD_WHO++)
        for (RD_GONE = 0; RD_GONE <= 1; RD_GONE++) {
            RD_CUT = 0;
            do rd_run(rd_killed, 2); while (RD_MORE && RD_CUT++ < 40);
            CHECK(RD_CUT >= 3 && RD_CUT < 40);                     /* the live record, the exchange's batches, and the end */
        }
    rd_run(rd_saved, 1);
    rd_run(rd_kh3, 1);
    rd_run(rd_pays, 1);
    for (RD_LOSE = 0; RD_LOSE <= 9; RD_LOSE++) rd_run(rd_pays_lost, 2);
    rd_run(rd_draw, 1);
    rd_run(rd_hostile, 2);
    rd_run(rd_reorg, 3);
    rd_run(rd_nothing, 1);
    for (RD_MODE = 0; RD_MODE <= 2; RD_MODE++) rd_run(rd_late, 2);
    rd_run(rd_record, 1);
    for (RD_WHO = 0; RD_WHO <= 1; RD_WHO++)
        for (RD_MODE = 0; RD_MODE <= 3; RD_MODE++) rd_run(rd_backup, 1);
    CT_BEFORE_JOIN = ct_require_reserve;
    for (RD_WHO = 0; RD_WHO <= 1; RD_WHO++)
        for (RD_MODE = 0; RD_MODE <= 1; RD_MODE++) rd_run(rd_reserve, 1);
    CT_BEFORE_JOIN = NULL;
    for (RD_MODE = 0; RD_MODE <= 1; RD_MODE++) rd_run(rd_rebind, 2);
    for (RD_MODE = 0; RD_MODE <= 2; RD_MODE++) rd_run(rd_late_stopped, 2);
    rd_run(rd_repair, 3);
    for (RD_MODE = 0; RD_MODE <= 1; RD_MODE++) rd_run(rd_first_balance, 1);
    rd_run(rd_breach_restored, 2);
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);
}

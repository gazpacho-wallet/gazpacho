/* The safety lines of the engine (core/signing/signing.c) that no test noticed when they were broken: for each,
 * what the member refuses, never signs, never loses or never leaves behind, live and after a restart where the
 * state is on disk. Included by test_signing_wb.c after wb_survivors.h and wb_survivors_review.h, whose helpers
 * they use; run as their own section ("safety"). First the lines whose break could cost a member money (sf_a_*),
 * then those that cost a wrong refusal, a wrong text or a lost answer (sf_b_*). Each names the mutant it kills
 * by the tool's own name (tools/signing-mutants.py), as on the commit it was written for (lines move). */

/* What party g sent for round `id`: messages of `kind`. */
static size_t sf_sent_for(const harness_t *h, uint32_t g, uint8_t kind, const uint8_t id[32])
{
    size_t n = 0;
    gz_sign_msg_t m;
    for (size_t i = 0; i < h->n_sent; i++)
        if (h->sent[i].party == g && h->sent[i].kind == kind && gz_sign_decode(h->sent[i].b, h->sent[i].len, &m) &&
            m.round_id && same(m.round_id, id, 32)) n++;
    return n;
}

/* The reason of party g's last abort for round `id`, or -1. */
static int sf_abort_reason(const harness_t *h, uint32_t g, const uint8_t id[32])
{
    int reason = -1;
    gz_sign_msg_t m;
    for (size_t i = 0; i < h->n_sent; i++)
        if (h->sent[i].party == g && h->sent[i].kind == GZ_SIGN_MSG_ABORT && gz_sign_decode(h->sent[i].b, h->sent[i].len, &m) &&
            m.round_id && same(m.round_id, id, 32)) reason = m.reason;
    return reason;
}

/* gz_sign_resolve at member 1, its actions applied (the records saved). */
static void sf_resolve(harness_t *h, const uint8_t id[32], uint8_t outcome)
{
    gz_action_list_t list;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(h->p[1].e, id, outcome, &list) == GZ_OK);
    h_apply(h, 1, &list);
}

/* round_ended records of member 1's journal for round `id` with `outcome`. */
static size_t sf_ended(const harness_t *h, const uint8_t id[32], uint8_t outcome)
{
    size_t n = 0;
    for (size_t i = 0; i < h->p[1].n_recs; i++) {
        size_t l = 0, lo = 0;
        const h_rec_t *rec = &h->p[1].recs[i];
        if (rec->type != GZ_SIGN_REC_ROUND_ENDED) continue;
        const uint8_t *q = sv_rec_field(rec, T_ENDED, NFIELDS(T_ENDED), 0, &l), *o = sv_rec_field(rec, T_ENDED, NFIELDS(T_ENDED), 1, &lo);
        n += q && o && same(q, id, 32) && *o == outcome;
    }
    return n;
}

static void sf_tip(harness_t *h, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN; ev.u.chain.kind = GZ_CHAIN_NEW_TIP; ev.u.chain.height = height;
    CHECK(h_event(h, 1, &ev) == GZ_OK);
}

/* The event of a queued message to member 1 from its host. */
static void sf_event(harness_t *h, long k, gz_event_t *ev)
{
    memset(ev, 0, sizeof *ev);
    ev->kind = GZ_EVENT_MESSAGE_RECEIVED;
    memcpy(ev->u.message.link.local.key, w_ckey(&h->builder, 1), 33);
    memcpy(ev->u.message.link.remote.key, w_ckey(&h->builder, 0), 33);
    ev->u.message.kind = h_kind_of(h->q[k].b, h->q[k].len);
    memcpy(ev->u.message.scope, h->q[k].b + 6, 32);
    ev->u.message.records.data = h->q[k].b + GZ_RMSG_HEADER; ev->u.message.records.len = h->q[k].len - GZ_RMSG_HEADER;
}

/* ---- the lines whose break could cost a member money ---- */

/* The host proposes to member 1, as attempt `attempt`, another tree on the funding output of its round `live`
 * (a second world's host with the same fixed keys makes the proposal). The member must refuse: reason 11, no
 * nonce, no partial signature, the round not held. */
static void sf_other_tree_refused(harness_t *h, uint32_t attempt, const uint8_t live[32])
{
    static harness_t h2;
    h_init(&h2, 1);
    h2.p[0].e->cfg.retry = NULL;
    h2.begun = attempt - 1;
    h2.builder.mutate = sv_other_tree;
    CHECK(h_begin(&h2, 1, 1, WF_SAME_TREE) == GZ_OK);
    const gz_sign_round_t *c = h_newest(&h2, 0), *b = h_find(h, 1, live);
    long pi = q_find(&h2, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(c && b && pi >= 0);
    if (c && b && pi >= 0) {
        CHECK(same(c->def.funding_txid, b->def.funding_txid, 32) && c->def.funding_vout == b->def.funding_vout &&
              !same(c->def.tree_digest, b->def.tree_digest, 32) && c->attempt == attempt);
        h->builder.mutate = sv_other_tree;                          /* the member builds the tree it is proposed */
        CHECK(h_inject(h, 0, 1, h2.q[pi].b, h2.q[pi].len) == GZ_OK);
        h->builder.mutate = NULL;
        CHECK(sf_sent_for(h, 1, GZ_SIGN_MSG_NONCES, c->id) == 0 && sf_sent_for(h, 1, GZ_SIGN_MSG_PARTIALS, c->id) == 0);
        CHECK(h_find(h, 1, c->id) == NULL && exposed_of(h->p[1].e, c->id) == NULL);
        CHECK(sf_abort_reason(h, 1, c->id) == 11);
    }
    h_free(&h2);
}

/* C7, "one tree per funding output, ever", after a Dead attempt left the exposure table. Member 1 signed two
 * attempts, A and B, on two outputs that share an input. B is buried (Live), so A can never be funded (Dead) and
 * its entry leaves; B's moves into its place, with its outpoint and its tree. The host then proposes another tree
 * on B's live output: C10 no longer speaks for B, and H11 passes over the same output, so the moved entry is the
 * only thing between the member and a second factory on its live coins. Refused live, after a restart (the
 * entries rebuilt from the journal, A's end dropping its entry again).
 * The same with B buried too late (funded, not live): its output is on the chain and the member's partial
 * signatures for its tree are out, so its entry stays as a Live one's does, moved or not, and no second tree is
 * ever signed there (safety-rule.md C7). */
static void sf_dead_leaves_tree(uint8_t end, uint8_t state)
{
    static harness_t h;
    uint8_t a[32], b[32];
    h_init(&h, 1);
    h.p[0].e->cfg.retry = NULL;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    if (!r) { h_free(&h); return; }
    memcpy(a, r->id, 32);
    CHECK(h_begin(&h, 1, 1, WF_SAME_TREE) == GZ_OK);
    h_flush(&h, 100000);
    r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && !same(r->id, a, 32));
    if (!r || same(r->id, a, 32)) { h_free(&h); return; }
    memcpy(b, r->id, 32);
    CHECK(sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, a) == 1 && sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, b) == 1);
    sf_resolve(&h, b, end);
    sf_other_tree_refused(&h, 3, b);                                /* the control: both entries in their first places */
    sf_resolve(&h, a, GZ_SIGN_END_DEAD);
    for (int pass = 0; pass < 2; pass++) {
        const gz_tree_exposure_t *x = NULL;
        CHECK(gz_sign_exposures(h.p[1].e, &x) == 1 && exposed_of(h.p[1].e, a) == NULL && exposed_of(h.p[1].e, b) != NULL);
        r = h_find(&h, 1, b);
        CHECK(r && r->state == state);
        if (r) CHECK(same(x[0].funding.txid, r->def.funding_txid, 32) && same(x[0].tree_digest, r->def.tree_digest, 32));
        sf_other_tree_refused(&h, (uint32_t)(4 + pass), b);          /* Kills core/signing/signing.c:769 delete */
        if (pass == 0) CHECK(h_restart(&h, 1) == GZ_OK);              /* killed and started again from its journal */
    }
    CHECK(sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, b) == 1);         /* B's own, once, is all it ever signed there */
    h_free(&h);
}

static void test_sf_a_dead_leaves_live_tree(void)
{
    sf_dead_leaves_tree(GZ_SIGN_END_LIVE, GZ_SIGN_ROUND_LIVE);
    sf_dead_leaves_tree(GZ_SIGN_END_NOT_LIVE, GZ_SIGN_ROUND_NOT_LIVE);
}

/* A nonce set for a round that has ended is not answered: whatever ended the round, and even were its saved
 * nonces and secret nonces still there, no partial signature is made and none leaves. */
static void test_sf_a_ended_round_never_signs(void)
{
    static const uint8_t ended[] = {GZ_SIGN_ROUND_ABORTED, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_DEAD,
                                    GZ_SIGN_ROUND_COMPLETE, GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_NOT_LIVE};
    static harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long k = -1;
    while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES)) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r && r->state == GZ_SIGN_ROUND_ACTIVE && r->nonces_len > 0);
    if (k < 0 || !r) { h_free(&h); return; }
    for (size_t i = 0; i < sizeof ended; i++) {
        r->state = ended[i];
        CHECK(h_deliver(&h, (size_t)k, 1) == GZ_OK);
        CHECK(sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, r->id) == 0 && h.p[1].e->n_exposures == 0);   /* Kills core/signing/signing.c:1893 \|\|->&& */
        CHECK(!r->ever_partial && !r->have_all_nonces[0] && r->state == ended[i]);
    }
    r->state = GZ_SIGN_ROUND_ACTIVE;                                /* the control: running, it signs once */
    CHECK(h_deliver(&h, (size_t)k, 1) == GZ_OK && sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, r->id) == 1);
    h_free(&h);
}

/* Another member's nonce that is no point, but signed by that member and passed on by the host: the member
 * makes no partial signature on it. It aborts for the bad nonce (reason 5), saves no exposure, its secret
 * nonces are gone, and the library was never handed a session that was not made. After a restart: still
 * nothing signed. */
static void test_sf_a_unparsable_nonce(void)
{
    static harness_t h;
    uint8_t id[32];
    int bad = 0;
    h_init(&h, 2);
    h.p[0].e->cfg.retry = NULL;
    CHECK(h_begin(&h, 1, 2, 0) == GZ_OK);
    long k = -1;
    while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES)) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r != NULL);
    if (k < 0 || !r) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    gz_sign_msg_t m;
    CHECK(gz_sign_decode(h.q[k].b, h.q[k].len, &m));
    for (uint32_t e = 0; e < m.n && !bad; e++) {
        uint8_t *p = (uint8_t *)(uintptr_t)m.entry[e], ent[134];
        int i = (int)be32(p), s = pos_of(&r->def.items[i], 2);
        if (s < 0) continue;
        memcpy(ent, p, 4); memset(ent + 4, 0xff, 66); memset(ent + 70, 0, 64);
        w_sign_nonce(ent, id, 0, 2);
        memcpy(p + 6 + 130 * s, ent + 4, 130);
        bad = 1;
    }
    CHECK(bad);
    const int before = g_illegal;
    h.p[1].e->port_refused = 1;                                    /* as an earlier step's refusal by its signer left it */
    CHECK(h_deliver(&h, (size_t)k, 0) == GZ_OK);
    CHECK(g_illegal == before);                                    /* Kills core/signing/signing.c:1336 return 0;->return 1; */
    for (int pass = 0; pass < 2; pass++) {
        r = round_of(&h, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_ABORTED && !r->ever_partial && all_zero(r->secnonce, sizeof r->secnonce));
        CHECK(sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, id) == 0 && h.p[1].e->n_exposures == 0);
        CHECK(sf_abort_reason(&h, 1, id) == 5);                    /* the host's fault; Kills core/signing/signing.c:1985 delete */
        if (pass == 0) CHECK(h_restart(&h, 1) == GZ_OK);
    }
    h_free(&h);
}

/* A start on an engine that already held rounds (no crash) reads its journal into an empty table. Three attempts
 * of one lobby: A is Dead (its entry left and B's took its place), B is acked and its funding still to come, C,
 * begun after that, has the member's partial signatures out and no result. The seat's scope is dropped: C is marked to be saved
 * Abandoned, B stays Complete; and the start comes before that was saved. The mark was C's: B is not given up, in
 * the journal or after the next restart, so that the funding the host may still make is watched. */
static void test_sf_a_second_start_marks_nobody(void)
{
    static harness_t h;
    uint8_t id[3][32], scope[32];
    h_init(&h, 1);
    h.p[0].e->cfg.retry = NULL;
    for (int i = 0; i < 3; i++) {
        if (i == 2) sf_resolve(&h, id[0], GZ_SIGN_END_DEAD);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        const gz_sign_round_t *r = h_newest(&h, 0);
        CHECK(r != NULL);
        if (!r) { h_free(&h); return; }
        memcpy(id[i], r->id, 32); memcpy(scope, r->def.outer_digest, 32);
        if (i < 2) h_flush(&h, 100000);
        else while (h.nq && !sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, id[2])) h_deliver(&h, 0, 0);
    }
    gz_sign_t *e = h.p[1].e;
    CHECK(e->n_exposures == 2 && exposed_of(e, id[1]) == &e->exposed[0] && exposed_of(e, id[2]) == &e->exposed[1]);
    gz_sign_drop_scope(e, scope);
    CHECK(e->exposed[0].state == GZ_SIGN_ROUND_COMPLETE && !e->exposed[0].save_abandoned);
    CHECK(e->exposed[1].state == GZ_SIGN_ROUND_ABANDONED && e->exposed[1].save_abandoned);
    CHECK(h_start(&h, 1) == GZ_OK);
    CHECK(sf_ended(&h, id[1], GZ_SIGN_END_ABANDONED) == 0);         /* Kills core/signing/signing.c:3067 delete */
    CHECK(h_restart(&h, 1) == GZ_OK);
    CHECK(h_find(&h, 1, id[1]) && h_find(&h, 1, id[1])->state == GZ_SIGN_ROUND_COMPLETE);
    h_free(&h);
}

/* A journal whose records of a round do not fit the round is refused at the start, before anything is signed or
 * sent: a round_started that lists another number of items than the member's; an exposure record for the tier
 * after the round's last, its message signed by the member's own key; a saved result, signed by the host, whose
 * final signature is not one. (Passed over, the first would let the member make fresh nonces for items it
 * already gave nonces for; the second would mark a tier that does not exist as signed.) */
static void test_sf_a_journal_not_the_round(void)
{
    static harness_t h;
    static uint8_t msg[GZ_SIGN_MAX_LIST68_MSG + 16], list[4 * GZ_SIGN_MAX_ITEMS];
    const uint8_t *f;
    size_t fl = 0, n;
    h_init(&h, 2);
    CHECK(h_begin(&h, 2, 2, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    const long st1 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_STARTED, 1), x1 = sv_rec_at(&h, 1, GZ_SIGN_REC_EXPOSURE, 1),
               sg0 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_SIGNED, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->def.n_tiers == 2 && st1 > 0 && x1 > st1 && sg0 > 0);
    if (!r || st1 <= 0 || x1 <= st1 || sg0 <= 0) { h_free(&h); return; }
    const size_t sent = h.n_sent;

    /* round_started of tier 1 with one item more than the member's, the journal ending there */
    f = sv_rec_field(&h.p[1].recs[st1], T_STARTED, NFIELDS(T_STARTED), 5, &fl);
    CHECK(f && fl >= 4 && fl + 4 <= sizeof list);
    if (f && fl + 4 <= sizeof list) {
        memcpy(list, f, fl); memcpy(list + fl, f, 4);
        n = sv_rec_edit(0, &h.p[1].recs[st1], T_STARTED, NFIELDS(T_STARTED), 5, list, fl + 4, 0);
        CHECK(n && sv_restart_edit(&h, 1, st1, sv_rb[0], n, (size_t)st1 + 1) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3178 return 0;->return 1; */
        CHECK(h.n_sent == sent);
    }
    /* exposure of tier 2 of a round of tiers 0 and 1 */
    f = sv_rec_field(&h.p[1].recs[x1], T_EXPOSURE, NFIELDS(T_EXPOSURE), 7, &fl);
    CHECK(f && fl <= sizeof msg);
    if (f && fl <= sizeof msg) {
        gz_sign_msg_t m;
        h_rec_t once = h.p[1].recs[x1];
        const uint8_t two = 2;
        memcpy(msg, f, fl);
        const size_t at = GZ_RMSG_HEADER + 34 + 2;                    /* record 4 (the tier) after record 2 */
        CHECK(msg[at - 2] == 4 && msg[at - 1] == 1 && msg[at] == 1);
        msg[at] = 2;
        w_resign(msg, fl, 1);
        CHECK(gz_sign_decode(msg, fl, &m) && m.tier == 2);
        once.len = sv_rec_edit(0, &once, T_EXPOSURE, NFIELDS(T_EXPOSURE), 7, msg, fl, 0);
        once.b = sv_rb[0];
        n = once.len ? sv_rec_edit(1, &once, T_EXPOSURE, NFIELDS(T_EXPOSURE), 1, &two, 1, 0) : 0;
        CHECK(n && sv_restart_edit(&h, 1, x1, sv_rb[1], n, (size_t)x1 + 1) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3205 >=->> */ /* Kills core/signing/signing.c:3205 \|\|->&& */
        CHECK(h.n_sent == sent);
    }
    /* the saved result of tier 0 with a final signature that is not one, signed by the host */
    f = sv_rec_field(&h.p[1].recs[sg0], T_SIGNED, NFIELDS(T_SIGNED), 3, &fl);
    CHECK(f && fl <= sizeof msg);
    if (f && fl <= sizeof msg) {
        gz_sign_msg_t m;
        memcpy(msg, f, fl);
        CHECK(gz_sign_decode(msg, fl, &m) && m.n >= 1);
        msg[(size_t)(m.entry[0] - msg) + 4 + 40] ^= 1;
        w_resign(msg, fl, 0);
        n = sv_rec_edit(0, &h.p[1].recs[sg0], T_SIGNED, NFIELDS(T_SIGNED), 3, msg, fl, 0);
        CHECK(n && sv_restart_edit(&h, 1, sg0, sv_rb[0], n, (size_t)sg0 + 1) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3223 return 0;->return 1; */
        CHECK(h.n_sent == sent);
    }
    CHECK(h_restart(&h, 1) == GZ_OK && h_newest(&h, 1) && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    h_free(&h);
}

/* The funding deadline gives up only what it is set for. With no deadline set (0), an acked round is never given
 * up, however far the tip: held, out of memory, and after a restart. With one set, a round already Live and out
 * of memory stays Live past it: the member keeps following its live factory. And one funded, not live stays that,
 * its entry kept: Abandoned instead, its output would no longer read as closed (safety-rule.md C7). */
static void test_sf_a_deadline_gives_up_only_unfunded(void)
{
    for (int live = 0; live < 3; live++) {                          /* 0 acked, 1 Live, 2 funded, not live */
        static harness_t h;
        uint8_t id[32];
        const uint8_t want = live == 2 ? GZ_SIGN_ROUND_NOT_LIVE : live ? GZ_SIGN_ROUND_LIVE : GZ_SIGN_ROUND_COMPLETE;
        h_init(&h, 1);
        h.builder.tip = 1000;
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        h_flush(&h, 100000);
        const gz_sign_round_t *r = h_newest(&h, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->ack_tip == 1000);
        if (!r) { h_free(&h); return; }
        memcpy(id, r->id, 32);
        if (live) sf_resolve(&h, id, live == 2 ? GZ_SIGN_END_NOT_LIVE : GZ_SIGN_END_LIVE);
        const uint32_t blocks = live ? 36 : 0;
        h.p[1].e->cfg.funding_deadline_blocks = blocks;
        sf_tip(&h, 900000);
        CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->state == want);   /* Kills core/signing/signing.c:3491 \|\|->&& */
        CHECK(sf_ended(&h, id, GZ_SIGN_END_ABANDONED) == 0);
        CHECK(h_restart(&h, 1) == GZ_OK);
        h.p[1].e->cfg.funding_deadline_blocks = blocks;
        sf_tip(&h, 900001);
        CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->state == want);
        /* its scope dropped: the round is no longer held, only its exposure entry is, with the tip it acked at */
        uint8_t scope[32] = {0};
        const gz_sign_exposed_t *x;
        if (h_find(&h, 1, id)) memcpy(scope, h_find(&h, 1, id)->def.outer_digest, 32);
        gz_sign_drop_scope(h.p[1].e, scope);
        x = exposed_of(h.p[1].e, id);
        CHECK(!h_find(&h, 1, id) && x && x->state == want && x->ack_tip == 1000);
        sf_tip(&h, 900002);
        x = exposed_of(h.p[1].e, id);
        CHECK(x && x->state == want);                              /* Kills core/signing/signing.c:3503 \|\|->&& */
        CHECK(sf_ended(&h, id, GZ_SIGN_END_ABANDONED) == 0);
        /* started again under a later epoch: still not held, and still what it was */
        h.builder.epoch[1]++;
        CHECK(h_restart(&h, 1) == GZ_OK && !h_find(&h, 1, id) && exposed_of(h.p[1].e, id) && exposed_of(h.p[1].e, id)->state == want);
        h.builder.epoch[1]--;
        h_free(&h);
    }
}

/* A step that fails for room hands out nothing: a member's signing step whose exposure record fits the list but
 * whose partial signatures do not. The caller's own earlier action stays, the step's record is taken back, no
 * partial signature leaves, and the engine refuses everything until it is started again; started from its
 * journal, which has no trace of the step, it signs nothing. */
static void test_sf_a_failed_step_hands_out_nothing(void)
{
    static harness_t h;
    static uint8_t bytes[1u << 20];
    gz_action_t slots[2], a;
    gz_action_list_t list;
    gz_event_t ev;
    uint8_t id[32];
    h_init(&h, 1);
    h.p[0].e->cfg.retry = NULL;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long k = -1;
    while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES)) < 0) h_deliver(&h, 0, 0);
    const gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r != NULL);
    if (k < 0 || !r) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    gz_action_list_init(&list, slots, 2, bytes, sizeof bytes);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SET_TIMER; a.u.set_timer.timer_id = 1; a.u.set_timer.delay_ms = 1;
    CHECK(gz_action_list_add(&list, &a) == GZ_OK);
    const size_t used = list.used;
    sf_event(&h, k, &ev);
    CHECK(gz_sign_handle(h.p[1].e, &ev, &list) == GZ_ERR_NO_SPACE);
    CHECK(list.count == 1 && list.used == used && list.slots[0].kind == GZ_ACTION_SET_TIMER);   /* Kills core/signing/signing.c:3592 delete */
    CHECK(h_deliver(&h, (size_t)k, 1) == GZ_ERR_FAILED);              /* stopped until a start */
    CHECK(h_restart(&h, 1) == GZ_OK);
    CHECK(h_deliver(&h, (size_t)k, 0) == GZ_OK);
    CHECK(sf_sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, id) == 0 && h.p[1].e->n_exposures == 0 && sf_abort_reason(&h, 1, id) == 3);
    h_free(&h);
}

/* gz_sign_drop_scope of a creation round whose signer round is open: the signer is told to forget it (its secret
 * nonces are there), for a round in its nonce step and for one with its partial signatures out. */
static void test_sf_a_dropped_round_closed_in_signer(void)
{
    for (int out = 0; out < 2; out++) {
        static harness_t h;
        uint8_t scope[32], id[32];
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        deliver_until_sent(&h, 1, out ? GZ_SIGN_MSG_PARTIALS : GZ_SIGN_MSG_NONCES);
        gz_sign_t *e = h.p[1].e;
        gz_sign_round_t *r = round_of(&h, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial == out);
        if (!r) { h_free(&h); return; }
        memcpy(scope, r->def.outer_digest, 32); memcpy(id, r->id, 32);
        gz_sign_signer_t saved = e->cfg.signer;
        e->cfg.signer.open = sv_open; e->cfg.signer.close = sv_close;
        sv_n_closed = 0;
        r->sg_handle = 0x66;
        gz_sign_drop_scope(e, scope);
        CHECK(sv_n_closed == 1 && sv_closed[0] == 0x66);            /* Kills core/signing/signing.c:3770 delete */
        CHECK(h_find(&h, 1, id) == NULL);
        e->cfg.signer = saved;
        h_free(&h);
    }
}

/* ---- the lines whose break costs a wrong refusal, a wrong text or a lost answer ---- */

/* A proposal that the member cannot take because every slot runs a round is answered: reason 6 (busy), so that
 * the host does not wait for it. A place past the member's exposures that reads as another tree on the proposed
 * output refuses nothing. */
static void test_sf_b_proposal_answers(void)
{
    static harness_t h;
    uint8_t id[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    const gz_sign_round_t *hr = round_of(&h, 0);
    gz_sign_t *e = h.p[1].e;
    CHECK(k >= 0 && hr != NULL && e->n_exposures == 0);
    if (k < 0 || !hr) { h_free(&h); return; }
    memcpy(id, hr->id, 32);
    sv_fill_running(e);
    CHECK(h_deliver(&h, (size_t)k, 1) == GZ_OK);
    CHECK(sf_abort_reason(&h, 1, id) == 6 && sf_sent_for(&h, 1, GZ_SIGN_MSG_NONCES, id) == 0);   /* Kills core/signing/signing.c:1801 delete */
    memset(e->rounds, 0, sizeof e->rounds);
    e->exposed[0].purpose = GZ_SIGN_PURPOSE_CREATION;               /* past the count (0): not an exposure */
    e->exposed[0].state = GZ_SIGN_ROUND_NOT_LIVE;                   /* nor a closed output */
    memcpy(e->exposures[0].funding.txid, hr->def.funding_txid, 32); e->exposures[0].funding.vout = hr->def.funding_vout;
    memset(e->exposures[0].tree_digest, 0x77, 32);
    CHECK(h_deliver(&h, (size_t)k, 1) == GZ_OK);
    CHECK(sf_sent_for(&h, 1, GZ_SIGN_MSG_NONCES, id) == 1);          /* Kills (?<![<>=!-])<(?![<=])-><= in the walks of closed_outpoint and gz_sign_output_closed */
    memset(&e->exposed[0], 0, sizeof e->exposed[0]); memset(&e->exposures[0], 0, sizeof e->exposures[0]);
    CHECK(h_restart(&h, 1) == GZ_OK && sf_abort_reason(&h, 1, id) == 3);   /* restarted in its nonce step */
    h_free(&h);
}

/* What the member's signing step says of itself (diag-explain.md 6.4): the gate names every check it made (all
 * ten of the registry's), under the round's scope; a gate that made none counts none. */
static void test_sf_b_gate_explained(void)
{
    static harness_t h;
    static gz_explain_t recs[256];
    static gz_x_visit_t vis[64];
    gz_explain_list_t x;
    gz_action_list_t list;
    gz_event_t ev;
    int seen = 0;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long k = -1;
    while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES)) < 0) h_deliver(&h, 0, 0);
    CHECK(k >= 0);
    if (k < 0) { h_free(&h); return; }
    sf_event(&h, k, &ev);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_explain_list_init(&x, recs, 256, vis, 64);
    list.explain = &x;
    CHECK(gz_sign_handle(h.p[1].e, &ev, &list) == GZ_OK && x.dropped == 0);
    CHECK(x.n_visits >= 1 && same(vis[0].scope, h.q[k].b + 6, 32));  /* Kills core/signing/signing.c:1897 delete */
    uint64_t want = 0;
    for (uint16_t r = GZ_RULES_SAFETY_FIRST; r <= GZ_RULES_SAFETY_LAST; r++) want += gz_rule_gate_has(GZ_RULE_SAFETY_GATE_PARTIAL, 0, r) != 0;
    CHECK(want == 10);
    for (size_t i = 0; i < x.count; i++)
        if (recs[i].rule == GZ_RULE_SAFETY_GATE_PARTIAL && recs[i].verdict == GZ_V_PASSED) {
            seen++;
            CHECK(recs[i].args[0] == want);   /* Kills core/signing/signing.c:1939 delete ; :1959 delete ; :1965 delete ; :1969 delete */
        }
    CHECK(seen == 1);
    gate_ran_t none_ran = {{0}};
    CHECK(gate_count(&none_ran, GZ_RULE_SAFETY_GATE_PARTIAL) == 0);   /* Kills core/signing/signing.c:1525 &&->|| */
    h_free(&h);
}

/* Small member rules. An unsigned message (no key under the scope) is not sent and is counted. The unfinished
 * deadline counts from the refusal to ack, and a Complete round's resends from its ack, not from earlier steps.
 * A result for a tier the round does not have changes nothing. The timer runs for entries, not for the place past
 * them. */
static void test_sf_b_member_small_rules(void)
{
    static harness_t h;
    gz_action_list_t list;
    emit_t em;
    gz_link_t link;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(!needs_tick(e) && e->n_exposures == 0);
    e->exposed[0].state = GZ_SIGN_ROUND_UNFINISHED;
    CHECK(!needs_tick(e));                                          /* Kills core/signing/signing.c:214 (?<![<>=!-])<(?![<=])-><= */
    e->n_exposures = 1;
    CHECK(needs_tick(e));                                           /* the control */
    e->n_exposures = 0; memset(&e->exposed[0], 0, sizeof e->exposed[0]);

    memset(&link, 0, sizeof link);
    const uint64_t ign = e->counters[GZ_SIGN_COUNT_IGNORED];
    sv_em(&em, &list, e);
    e->no_key = 1;
    emit_send(&em, &link, h_bytes, 0);
    CHECK(em.st == GZ_OK && list.count == 0 && !e->no_key && e->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);   /* Kills core/signing/signing.c:185 delete */

    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long k = -1;
    while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT)) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r && r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[0] == GZ_SIGN_TIER_SIGNED);
    if (k < 0 || !r) { h_free(&h); return; }
    {
        gz_sign_msg_t m;
        const uint64_t rej = e->counters[GZ_SIGN_COUNT_REJECTED];
        CHECK(gz_sign_decode(h.q[k].b, h.q[k].len, &m));
        m.tier = 1;                                                 /* the round has tier 0 only */
        r->tier_state[1] = GZ_SIGN_TIER_SIGNED;
        sv_em(&em, &list, e);
        member_result(e, r, &m, h.q[k].b, h.q[k].len, &em);
        CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && list.count == 0 && e->counters[GZ_SIGN_COUNT_REJECTED] == rej);   /* Kills core/signing/signing.c:2064 >=->> */
        r->tier_state[1] = GZ_SIGN_TIER_NONE;
    }
    CHECK(h_deliver(&h, (size_t)k, 0) == GZ_OK && r->tier_state[0] == GZ_SIGN_TIER_DONE);
    h_tick(&h, 1); h_tick(&h, 1);                                   /* the round_complete is still on its way */
    CHECK(r->ticks == 2);
    h_flush(&h, 100000);
    CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && r->ticks == 0);       /* Kills core/signing/signing.c:2201 delete */
    r->reported = 1; r->ticks = 9;
    sv_em(&em, &list, e);
    member_refuse_ack(e, r, GZ_SIGN_WHY_ACK_REFUSED, &em);
    CHECK(em.st == GZ_OK && r->state == GZ_SIGN_ROUND_UNFINISHED && r->ticks == 0);   /* Kills core/signing/signing.c:2113 delete */
    h_free(&h);
}

/* The host against a member's short answer, and early answers. A nonce list with the member's last item left out
 * fails the attempt, blaming that member, and the host reads nothing past the list. Nonces of every member for
 * the next tier, in before the host begins it, are used at once: that tier's nonce sets go out in the same step,
 * not at a deadline. */
static void test_sf_b_host_nonce_lists(void)
{
    static harness_t h;
    static uint8_t msg[GZ_SIGN_MAX_LIST68_MSG * 2];
    h_init(&h, 8);
    h.p[0].e->cfg.retry = NULL;
    CHECK(h_begin(&h, 1, 8, 0) == GZ_OK);
    long k = -1;
    while (h.nq && (k = q_find(&h, 1, 0, GZ_SIGN_MSG_NONCES)) < 0) h_deliver(&h, 0, 0);
    CHECK(k >= 0);
    if (k >= 0) {
        gz_sign_msg_t m;
        gz_sign_round_t *hr = round_of(&h, 0);
        CHECK(hr && gz_sign_decode(h.q[k].b, h.q[k].len, &m) && m.n >= 2);
        if (hr && m.n >= 2) {
            w_rec_t recs[3] = {{2, m.round_id, 32}, {4, &m.tier, 1}, {6, m.entry[0], 134u * (m.n - 1u)}};
            size_t n = w_message(msg, sizeof msg, GZ_SIGN_MSG_NONCES, recs, 3, -1);
            CHECK(n > 0 && h_inject(&h, 1, 0, msg, n) == GZ_OK);   /* Kills core/signing/signing.c:2522 >=->> */
            CHECK(hr->state == GZ_SIGN_ROUND_FAILED && hr->why == GZ_SIGN_WHY_BAD_MESSAGE && gz_pset_has(&hr->blamed, 1));
        }
    }
    h_free(&h);

    h_init(&h, 1);
    CHECK(h_begin(&h, 2, 1, 0) == GZ_OK);
    k = -1;
    while (h.nq && (k = q_find(&h, 1, 0, GZ_SIGN_MSG_PARTIALS)) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 0);
    CHECK(k >= 0 && r && r->def.n_tiers == 2);
    if (k >= 0 && r) {
        const int i0 = item_of(r, 1, &(int){0});
        for (int i = 0; i < r->def.n_items; i++) {
            int s = pos_of(&r->def.items[i], 1);
            if (r->def.items[i].tier != 1 || s < 0) continue;
            memcpy(r->nonce[SLOT(r, i, s)], r->nonce[SLOT(r, i0, pos_of(&r->def.items[i0], 1))], 66);   /* any point pair */
            slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
        }
        const size_t sets = h_count_kind(&h, 0, GZ_SIGN_MSG_ALL_NONCES);
        CHECK(h_deliver(&h, (size_t)k, 0) == GZ_OK);
        CHECK(r->tier == 1 && r->tier_state[1] == GZ_SIGN_TIER_SIGNED && h_count_kind(&h, 0, GZ_SIGN_MSG_ALL_NONCES) == sets + 1);   /* Kills core/signing/signing.c:2490 ==->!= */
    }
    h_free(&h);
}

/* The host's kept round answers a member's status: at once the first time, then at most once in status_ticks,
 * and again from exactly that tick on; a Failed round's answer names the fault to the member it blames. The
 * place past the round slots excuses nobody. */
static void test_sf_b_kept_answers_paced(void)
{
    static harness_t h;
    gz_action_list_t list;
    emit_t em;
    gz_link_t link;
    gz_sign_msg_t m, got;
    static uint8_t buf[GZ_SIGN_MAX_SMALL_MSG];
    static const struct { uint32_t tick; int answered; } at[] = {{0, 1}, {0, 0}, {2, 0}, {3, 1}, {4, 0}, {5, 0}, {6, 1}};
    h_init(&h, 1);
    gz_sign_t *e = h.p[0].e;
    gz_sign_kept_t *k = &e->kept[0];
    CHECK(!k->used);
    memset(k, 0, sizeof *k);
    k->used = 1; memset(k->scope, 0x5B, 32); memset(k->id, 0x5C, 32);
    k->n_participants = 2; k->state = GZ_SIGN_ROUND_FAILED; k->n_tiers = 1;
    k->why = GZ_SIGN_WHY_BAD_NONCE; gz_pset_add(&k->blamed, 1);
    memcpy(k->ckeys[0], w_ckey(&h.builder, 0), 33); memcpy(k->ckeys[1], w_ckey(&h.builder, 1), 33);
    memset(&link, 0, sizeof link);
    memcpy(link.local.key, k->ckeys[0], 33); memcpy(link.remote.key, k->ckeys[1], 33);
    memset(&m, 0, sizeof m);
    m.kind = GZ_SIGN_MSG_STATUS; m.scope = k->scope; m.round_id = k->id;
    e->cfg.status_ticks = 3;
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) {
        const uint64_t dup = e->counters[GZ_SIGN_COUNT_DUPLICATES];
        e->tick = at[i].tick;
        sv_em(&em, &list, e);
        kept_message(e, k, &link, &m, &em);
        /* Kills core/signing/signing.c:2794 &&->|| ; :2794 \+ 1\b->- 1 ; :2794 (?<![<>=!-])<(?![<=])-><= ; :2811 \+ 1\b->- 1 ; :2811 delete */
        CHECK(em.st == GZ_OK && list.count == (size_t)at[i].answered);
        CHECK(e->counters[GZ_SIGN_COUNT_DUPLICATES] == dup + !at[i].answered);
        if (list.count == 1) {
            size_t len = w_send_env(&list.slots[0], buf, sizeof buf);
            CHECK(len && gz_sign_decode(buf, len, &got) && got.kind == GZ_SIGN_MSG_ABORT &&
                  got.reason == gz_sign_reason(GZ_SIGN_WHY_BAD_NONCE, 0));   /* Kills core/signing/signing.c:2810 delete */
        }
    }
    memset(k, 0, sizeof *k);
    memset(&e->pending, 0, sizeof e->pending);
    {
        static gz_sign_round_t r;
        gz_sign_round_t *past = sv_past(e);
        sv_one_item(&r); sv_one_item(past);
        memset(r.def.outer_digest, 0x4A, 32); memset(r.def.participants[1].contribution_key, 2, 33);
        past->state = GZ_SIGN_ROUND_FAILED; past->def = r.def;
        gz_pset_add(&past->excused, 1);
        CHECK(excused_before(e, &r, 1) == 0);                       /* Kills core/signing/signing.c:2658 (?<![<>=!-])<(?![<=])-><= */
        memset(past, 0, sizeof *past);
    }
    h_free(&h);
}

/* A begin's bounds, each refused before an attempt number is used and with nothing sent: a funding transaction
 * past what members hold (one of exactly that size begins), a signing budget that ends now (one that ends later
 * begins). And what the host's builder and its retry hook are given: this attempt's number, an empty definition,
 * an empty next begin. */
static int sf_in_calls, sf_in_ok, sf_retry_calls, sf_retry_clean;
static uint16_t sf_attempt;
static uint16_t sf_build(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    if (in->scope == NULL) {                                        /* the host's own build */
        sf_in_calls++;
        sf_in_ok += in->msg->has_attempt == 1 && in->msg->attempt == sf_attempt && all_zero(out, sizeof *out);
    }
    return w_build(ctx, in, out);
}
static int sf_retry(void *ctx, const gz_sign_retry_in_t *in, gz_sign_begin_t *next)
{
    (void)ctx; (void)in;
    sf_retry_calls++;
    sf_retry_clean += all_zero(next, sizeof *next);
    memset(next, 0xEE, sizeof *next);                               /* and no next attempt */
    return 0;
}
/* `tx` (one input script empty) into out, its first input's script padded so that the whole is `want` bytes. */
static size_t sf_pad_tx(const uint8_t *tx, size_t len, size_t want, uint8_t *out)
{
    const size_t at = 4 + 1 + 36, pad = want - len - 2;
    CHECK(tx[4] < 0xfd && tx[at] == 0 && want > len + 0xff);
    memcpy(out, tx, at);
    out[at] = 0xfd; out[at + 1] = (uint8_t)pad; out[at + 2] = (uint8_t)(pad >> 8);
    memset(out + at + 3, 0x51, pad);
    memcpy(out + at + 3 + pad, tx + at + 1, len - at - 1);
    return len + 2 + pad;
}
static void test_sf_b_begin_bounds(void)
{
    static harness_t h;
    static w_begin_t wb;
    static uint8_t tx[GZ_SIGN_MAX_FUNDING_TX + 1];
    gz_action_list_t list;
    uint8_t p[W_PARAMS];
    for (int over = 0; over < 2; over++) {
        for (int budget = 0; budget < 2; budget++) {
            h_init(&h, 1);
            gz_sign_t *e = h.p[0].e;
            w_params(p, 1, 1, w_mask(1), 0);
            CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
            if (budget) { g_h_now = 1000; wb.b.budget_end_ms = 1001u - (unsigned)over; }
            else {
                wb.p.funding_tx_len = sf_pad_tx(wb.funding_tx, wb.p.funding_tx_len, GZ_SIGN_MAX_FUNDING_TX + (size_t)over, tx);
                wb.p.funding_tx = tx;
                gz_sign_txid(tx, wb.p.funding_tx_len, wb.p.funding_txid);
            }
            const uint64_t before = e->attempt_counter;
            h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_begin(e, &wb.b, &list) == GZ_OK);
            /* Kills core/signing/signing.c:2857 (?<![<>=-])>(?![>=])->>= ; :2857 \|\|->&& ; :2858 >=->> */
            CHECK(e->attempt_counter == before + !over && (gz_sign_latest(e) != NULL) == !over);
            g_h_now = 0;
            h_free(&h);
        }
    }
    h_init(&h, 1);
    h.p[0].e->cfg.build = sf_build; h.p[0].e->cfg.retry = sf_retry;
    sf_in_calls = sf_in_ok = sf_retry_calls = sf_retry_clean = 0;
    for (int i = 1; i <= 3; i++) {
        sf_attempt = (uint16_t)i;
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        const gz_sign_round_t *r = h_newest(&h, 0);
        CHECK(r && r->attempt == i);
        while (h.nq) h_drop_msg(&h, 0);
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        if (r) CHECK(gz_sign_member_left(h.p[0].e, r->def.outer_digest, r->def.participants[1].contribution_key, &list) == GZ_OK);
        CHECK(r && r->state == GZ_SIGN_ROUND_FAILED);
    }
    CHECK(sf_in_calls == 3 && sf_in_ok == 3);                       /* Kills core/signing/signing.c:2880 delete ; :2884 delete */
    CHECK(sf_retry_calls == 3 && sf_retry_clean == 3);              /* Kills core/signing/signing.c:2959 delete */
    h_free(&h);
}

/* One round's action a step. Two of the host's rounds past the ack deadline: one fails in a tick, the other in
 * the next. Two of a member's rounds past the result deadline: one becomes Unfinished in a tick. A start answers
 * for one round a call. So a step's actions always fit, whatever the number of rounds. */
static void test_sf_b_one_round_a_step(void)
{
    static harness_t h;
    gz_action_list_t list;
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e, *e1 = h.p[1].e;
    e0->cfg.retry = NULL;
    for (int i = 0; i < 2; i++) {
        g_w_lobby = (uint32_t)i;
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        flush_without(&h, 0, GZ_SIGN_MSG_ACK, GZ_SIGN_MSG_ACK);
    }
    g_w_lobby = 0;
    CHECK(e0->rounds[0].state == GZ_SIGN_ROUND_COMPLETE && e0->rounds[1].state == GZ_SIGN_ROUND_COMPLETE);
    e0->rounds[0].ticks = e0->rounds[1].ticks = e0->cfg.deadline_ticks;
    h_tick(&h, 0);
    CHECK((e0->rounds[0].state == GZ_SIGN_ROUND_FAILED) + (e0->rounds[1].state == GZ_SIGN_ROUND_FAILED) == 1);   /* Kills core/signing/signing.c:2982 return 1;->return 0; */
    h_tick(&h, 0);
    CHECK(e0->rounds[0].state == GZ_SIGN_ROUND_FAILED && e0->rounds[1].state == GZ_SIGN_ROUND_FAILED);
    while (h.nq) h_drop_msg(&h, 0);
    CHECK(e1->rounds[0].state == GZ_SIGN_ROUND_COMPLETE && e1->rounds[1].state == GZ_SIGN_ROUND_COMPLETE);
    /* a start's calls, on the member's rounds as they are: each round's saved ack goes out in a call of its own */
    e1->resume_at = 0;
    for (int call = 0; call < 3; call++) {
        int more = 0;
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resume(e1, &list, &more) == GZ_OK);
        CHECK(more == (call < 2));                                  /* Kills core/signing/signing.c:3413 !=->== */
        if (call < 2) CHECK(list.count > 0 && e1->resume_at == call + 1);
    }
    for (int i = 0; i < 2; i++) {
        gz_sign_round_t *r = &e1->rounds[i];
        r->state = GZ_SIGN_ROUND_ACTIVE; r->ever_partial = 1; r->tier_state[0] = GZ_SIGN_TIER_SIGNED;
        r->ticks = e1->cfg.deadline_ticks;
    }
    h_tick(&h, 1);
    CHECK((e1->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED) + (e1->rounds[1].state == GZ_SIGN_ROUND_UNFINISHED) == 1);   /* Kills core/signing/signing.c:3548 delete */
    h_tick(&h, 1);
    CHECK(e1->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED && e1->rounds[1].state == GZ_SIGN_ROUND_UNFINISHED);
    h_free(&h);
}

/* A missing argument is an error, never read through; a signer port given in part is refused (it would sign with
 * the key hook while the caller believes in its signer); the host's "commitment stored" for a lobby with no
 * round, or with one still collecting nonces, does nothing. */
static int sf_no_pubs(void *ctx, const uint8_t scope[32], const uint8_t *terms, uint8_t c[33], uint8_t *f)
{
    (void)ctx; (void)scope; (void)terms; (void)c; (void)f;
    return 0;
}
static void test_sf_b_arguments(void)
{
    static harness_t h;
    static gz_sign_t fresh;
    gz_action_list_t list;
    uint8_t scope[32] = {9}, key[33] = {2};
    gz_sign_t *volatile none_e = NULL;
    h_init(&h, 1);
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_cancel(none_e, scope, &list) == GZ_ERR_ARGUMENT);             /* Kills core/signing/signing.c:3658 \|\|->&& */
    CHECK(gz_sign_member_left(none_e, scope, key, &list) == GZ_ERR_ARGUMENT);   /* Kills core/signing/signing.c:3688 \|\|->&& */
    CHECK(gz_sign_commit0_stored(none_e, scope, &list) == GZ_ERR_ARGUMENT);     /* Kills core/signing/signing.c:3711 \|\|->&& */
    CHECK(gz_sign_resolve(none_e, scope, GZ_SIGN_END_DEAD, &list) == GZ_ERR_ARGUMENT);   /* Kills core/signing/signing.c:3845 \|\|->&& */
    gz_sign_drop_scope(none_e, scope);                                         /* Kills core/signing/signing.c:3743 \|\|->&& */
    gz_sign_config_t cfg = h.p[1].e->cfg;
    const gz_ports_t ports = h.p[1].e->ports;
    CHECK(gz_sign_init(none_e, &cfg, &ports, 1) == GZ_ERR_ARGUMENT);           /* Kills core/signing/signing.c:3450 \|\|->&& */
    CHECK(gz_sign_init(&fresh, &cfg, &ports, 1) == GZ_OK && !cfg.signer.open);   /* the control: the key hook */
    cfg.signer.close = sv_close;
    CHECK(gz_sign_init(&fresh, &cfg, &ports, 1) == GZ_ERR_ARGUMENT);
    cfg.signer.close = NULL;
    cfg.signer.pubs = sf_no_pubs;
    CHECK(gz_sign_init(&fresh, &cfg, &ports, 1) == GZ_ERR_ARGUMENT);           /* Kills core/signing/signing.c:3449 \|\|->&& */
    CHECK(list.count == 0);
    CHECK(gz_sign_commit0_stored(h.p[0].e, scope, &list) == GZ_OK && list.count == 0);   /* Kills core/signing/signing.c:3713 \|\|->&& */
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    const gz_sign_round_t *r = h_newest(&h, 0);
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    if (r) CHECK(gz_sign_commit0_stored(h.p[0].e, r->def.outer_digest, &list) == GZ_OK && list.count == 0 && r->state == GZ_SIGN_ROUND_ACTIVE);
    h_free(&h);
}

/* The member's walks over its exposures stop at the count, at the entry past it made to read as a match: the
 * funding deadline, the drop of a scope, the archive; and the engine's wipes stop at the slots. An attempt
 * archived once is not archived again. A dropped entry says why (12). */
static void test_sf_b_walks_past_count(void)
{
    static harness_t h;
    gz_action_list_t list;
    uint8_t id[32], scope[32];
    h_init(&h, 1);
    h.builder.tip = 1000;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && e->n_exposures == 1);
    if (!r || e->n_exposures != 1) { h_free(&h); return; }
    memcpy(id, r->id, 32); memcpy(scope, r->def.outer_digest, 32);
    gz_sign_exposed_t *x = &e->exposed[1];
    memset(x, 0, sizeof *x);
    memset(x->round_id, 0x71, 32); x->state = GZ_SIGN_ROUND_COMPLETE; x->ack_tip = 1; x->purpose = GZ_SIGN_PURPOSE_CREATION;
    e->cfg.funding_deadline_blocks = 100;
    sf_tip(&h, 1050);                                               /* past the entry's deadline, not the round's */
    CHECK(x->state == GZ_SIGN_ROUND_COMPLETE && count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == 0);   /* Kills core/signing/signing.c:3501 (?<![<>=!-])<(?![<=])-><= */

    sf_resolve(&h, id, GZ_SIGN_END_ABANDONED);
    x->state = GZ_SIGN_ROUND_ABANDONED; x->has_scope = 1; memset(x->scope, 0x72, 32);
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_archive_scope(e, x->scope, &list) == GZ_OK && list.count == 0 && !x->archived);   /* Kills core/signing/signing.c:3897 (?<![<>=!-])<(?![<=])-><= */
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_archive_scope(e, scope, &list) == GZ_OK && list.count == 1 && e->exposed[0].archived);
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_archive_scope(e, scope, &list) == GZ_OK && list.count == 0);   /* Kills core/signing/signing.c:3900 \|\|->&& */

    memset(x, 0, sizeof *x);
    memcpy(x->round_id, id, 32); x->purpose = GZ_SIGN_PURPOSE_CREATION;
    r->state = GZ_SIGN_ROUND_UNFINISHED;
    gz_sign_drop_scope(e, scope);
    CHECK(e->exposed[0].state == GZ_SIGN_ROUND_ABANDONED && e->exposed[0].why == GZ_SIGN_WHY_STALE_EPOCH);   /* Kills core/signing/signing.c:3736 delete */
    CHECK(x->state == GZ_SIGN_ROUND_FREE && !x->save_abandoned);    /* Kills core/signing/signing.c:3765 (?<![<>=!-])<(?![<=])-><= */
    memset(x, 0, sizeof *x);

    gz_sign_round_t *past = sv_past(e);
    gz_sign_signer_t saved = e->cfg.signer;
    e->cfg.signer.open = sv_open; e->cfg.signer.close = sv_close;
    past->sg_handle = 0x79; sv_n_closed = 0;
    CHECK(fail_engine(e, GZ_ERR_FAILED) == GZ_ERR_FAILED && sv_n_closed == 0 && past->sg_handle == 0x79);   /* Kills core/signing/signing.c:3084 (?<![<>=!-])<(?![<=])-><= */
    gz_sign_wipe(e);
    CHECK(sv_n_closed == 0 && past->sg_handle == 0x79);             /* Kills core/signing/signing.c:3937 (?<![<>=!-])<(?![<=])-><= */
    memset(past, 0, sizeof *past);
    e->cfg.signer = saved;
    h_free(&h);
}

/* A round_ended with an outcome nobody writes, for a round this start does not hold (an earlier epoch's), is
 * damage: the start is refused, not the end passed over. */
static void test_sf_b_unknown_end_refused(void)
{
    static harness_t h;
    uint8_t id[32];
    const uint8_t odd = 99;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r != NULL);
    if (!r) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    sf_resolve(&h, id, GZ_SIGN_END_LIVE);
    const long at = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_ENDED, 0);
    h.builder.epoch[1]++;
    CHECK(h_restart(&h, 1) == GZ_OK && !h_find(&h, 1, id) && exposed_of(h.p[1].e, id) && exposed_of(h.p[1].e, id)->state == GZ_SIGN_ROUND_LIVE);
    CHECK(at >= 0);
    if (at >= 0) {
        size_t n = sv_rec_edit(0, &h.p[1].recs[at], T_ENDED, NFIELDS(T_ENDED), 1, &odd, 1, 0);
        CHECK(n && sv_restart_edit(&h, 1, at, sv_rb[0], n, h.p[1].n_recs) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3301 return 0;->return 1; */
    }
    CHECK(h_restart(&h, 1) == GZ_OK);
    h.builder.epoch[1]--;
    h_free(&h);
}

/* A round of one tier names no tier in its abort: the member sends its nonces, its round is cancelled (the saved
 * nonces erased), and the host's same proposal again is answered with a new abort, reason 3, of the reason alone.
 * The messages of a one-tier round have no tier field (messages.md 7.9), so a host that gets one is told of items
 * it did not ask about. */
static void test_sf_b_one_tier_abort(void)
{
    static harness_t h;
    uint8_t *prop;
    gz_action_list_t list;
    gz_sign_msg_t m;
    uint8_t scope[32], id[32];
    size_t len, aborts;
    long k;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k < 0) { h_free(&h); return; }
    len = h.q[k].len;
    prop = malloc(len);
    CHECK(prop != NULL);
    if (!prop) { h_free(&h); return; }
    memcpy(prop, h.q[k].b, len);
    CHECK(h_deliver(&h, (size_t)k, 0) == GZ_OK);
    const gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->def.n_tiers == 1 && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 1);
    if (!r) { free(prop); h_free(&h); return; }
    memcpy(scope, r->def.outer_digest, 32); memcpy(id, r->id, 32);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_cancel(h.p[1].e, scope, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    while (h.nq) h_drop_msg(&h, 0);
    aborts = h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT);
    h_inject(&h, 0, 1, prop, len);
    free(prop);
    while (h.nq && h.q[0].to == 1) h_deliver(&h, 0, 0);
    const h_sent_t *a = h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, aborts);
    CHECK(a && gz_sign_decode(a->b, a->len, &m) && m.reason == 3 && same(m.round_id, id, 32));
    CHECK(a && !m.has_tier);                     /* Kills core/signing/signing.c:1421 (?<![<>=!-])>(?![>=])->>= */
    h_free(&h);
}

static void test_wb_safety(void)
{
    test_sf_a_dead_leaves_live_tree();
    test_sf_a_ended_round_never_signs();
    test_sf_a_unparsable_nonce();
    test_sf_a_second_start_marks_nobody();
    test_sf_a_journal_not_the_round();
    test_sf_a_deadline_gives_up_only_unfunded();
    test_sf_a_failed_step_hands_out_nothing();
    test_sf_a_dropped_round_closed_in_signer();
    test_sf_b_proposal_answers();
    test_sf_b_gate_explained();
    test_sf_b_member_small_rules();
    test_sf_b_host_nonce_lists();
    test_sf_b_kept_answers_paced();
    test_sf_b_begin_bounds();
    test_sf_b_one_round_a_step();
    test_sf_b_arguments();
    test_sf_b_walks_past_count();
    test_sf_b_unknown_end_refused();
    test_sf_b_one_tier_abort();
}

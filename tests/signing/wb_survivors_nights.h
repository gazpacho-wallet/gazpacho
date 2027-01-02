/* White-box checks of the engine's lines whose mutants outlived the nights of 2026-12-27 and 12-29
 * (docs/notes/signing-survivors.md). Included by test_signing_wb.c after wb_survivors_review.h; each check names
 * the mutant it kills as wb_survivors.h's do, with the lines of main f6cecc52. Most of these lines are second
 * guards: the state each exists for is handed to it here, as no public call leaves it. */

/* The first record of `type` (a type and a length of one byte, or a length of three) in the envelope
 * b[0 .. len), or NULL; its length in *rl. */
static const uint8_t *sn_rec(const uint8_t *b, size_t len, uint8_t type, size_t *rl)
{
    size_t at = GZ_RMSG_HEADER;
    while (at + 2 <= len) {
        uint8_t t = b[at];
        size_t n = b[at + 1], h = 2;
        if (n == 0xfd) { if (at + 4 > len) return NULL; n = (size_t)b[at + 2] << 8 | b[at + 3]; h = 4; }
        if (n > len - at - h) return NULL;
        if (t == type) { *rl = n; return b + at + h; }
        at += h + n;
    }
    return NULL;
}

/* ---- what leaves the engine, and what is saved ---- */

/* A message of no bytes that no missing key explains is one that did not fit its buffer: the step fails
 * (GZ_ERR_NO_SPACE) and the caller starts again from its journal. Taken for an unsigned one it would be lost in
 * silence, the round's state already past it. So every writer of a signed message clears the mark of a missing
 * key first: here each finds it set, as by an earlier message of the step. Their own messages always fit, so what
 * a mark left set loses is a later one: the step's next message, handed in as one that did not fit, must fail it. */
static int sn_next_loss_fails(gz_sign_t *e, emit_t *em, const gz_link_t *link)
{
    const uint64_t ign = e->counters[GZ_SIGN_COUNT_IGNORED];
    const size_t sent = em->out->count;
    emit_send(em, link, h_bytes, 0);
    return em->st == GZ_ERR_NO_SPACE && em->out->count == sent && e->counters[GZ_SIGN_COUNT_IGNORED] == ign;
}
static void test_sn_lost_message_fails_the_step(void)
{
    static harness_t h;
    static gz_sign_round_t copy;
    gz_action_list_t list;
    emit_t em;
    gz_link_t link;
    gz_record_t rec;
    gz_rmsg_wr_t w;
    gz_event_t ev;
    uint8_t few[4], msg[256];
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e, *e1 = h.p[1].e;
    memset(&link, 0, sizeof link);
    sv_em(&em, &list, e1);
    const uint64_t ign = e1->counters[GZ_SIGN_COUNT_IGNORED];
    e1->no_key = 0;
    emit_send(&em, &link, h_bytes, 0);
    CHECK(em.st == GZ_ERR_NO_SPACE && list.count == 0 && e1->counters[GZ_SIGN_COUNT_IGNORED] == ign);   /* Kills core/signing/signing.c:183 &&->|| */

    /* a record that did not fit its buffer is not saved, and fails the step; an earlier failure stays as it was */
    gz_rmsg_wr_init(&w, few, sizeof few);
    gz_rmsg_put(&w, 2, msg, 32);
    CHECK(!gz_rmsg_wr_ok(&w));
    sv_em(&em, &list, e1);
    CHECK(rec_of(&em, &rec, GZ_SIGN_REC_ROUND_ENDED, &w) == 0);   /* Kills core/signing/signing.c:249 return 0;->return 1; */
    CHECK(em.st == GZ_ERR_NO_SPACE);                              /* Kills core/signing/signing.c:249 ==->!= */
    em.st = GZ_ERR_FAILED;
    CHECK(rec_of(&em, &rec, GZ_SIGN_REC_ROUND_ENDED, &w) == 0 && em.st == GZ_ERR_FAILED);

    /* a member's abort of a failed round */
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && !r->ever_partial);
    if (r) {
        copy = *r;
        sv_em(&em, &list, e1);
        e1->no_key = 1;
        member_fail(e1, r, GZ_SIGN_WHY_DEADLINE, &em);
        CHECK(em.st == GZ_OK && r->state == GZ_SIGN_ROUND_ABORTED && r->tail_len > 0);
        CHECK(sn_next_loss_fails(e1, &em, &link));                /* Kills core/signing/signing.c:1734 delete */
        *r = copy;                                                /* as it was: the round goes on below */
        memset(&copy, 0, sizeof copy);
    }
    h_flush(&h, 100000);

    /* the host's results to a member, and its abort to one that asks after a failed round */
    gz_sign_round_t *r0 = round_of(&h, 0);
    CHECK(r0 && r0->state == GZ_SIGN_ROUND_DONE);
    if (r0) {
        sv_em(&em, &list, e0);
        e0->no_key = 1;
        host_send_results(e0, r0, 1, &em);
        CHECK(em.st == GZ_OK && list.count == 2);
        CHECK(sn_next_loss_fails(e0, &em, &link));                /* Kills core/signing/signing.c:2390 delete */
        r0->state = GZ_SIGN_ROUND_FAILED;
        w_rec_t id[1] = {{2, r0->id, 32}};
        size_t n = w_message(msg, sizeof msg, GZ_SIGN_MSG_STATUS, id, 1, -1);
        gz_sign_msg_t m;
        CHECK(n > 0 && w_msg_event(&h.builder, 1, 0, msg, n, &ev) && gz_sign_decode(msg, n, &m));
        sv_em(&em, &list, e0);
        e0->no_key = 1;
        host_message(e0, &ev.u.message.link, &m, &em);
        CHECK(em.st == GZ_OK && list.count == 1);
        CHECK(sn_next_loss_fails(e0, &em, &link));                /* Kills core/signing/signing.c:2803 delete */
        r0->state = GZ_SIGN_ROUND_DONE;
    }
    h_free(&h);
}

/* A host that holds nothing but a kept round still ticks: the rate of its answers counts ticks, so with no timer
 * a member that asks a second time for its result would never get it. */
static void test_sn_kept_round_ticks(void)
{
    static harness_t h;
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    CHECK(!needs_tick(e0));
    e0->kept[GZ_SIGN_MAX_KEPT - 1].used = 1;
    CHECK(needs_tick(e0));                                        /* Kills core/signing/signing.c:213 return 1;->return 0; */
    e0->kept[GZ_SIGN_MAX_KEPT - 1].used = 0;
    h_free(&h);
}

/* An abort names a tier, and the member's items of it, for a tier of a round of several: the host then knows which
 * signatures will not come. Of a one-tier round, or for a tier the round does not have, it is the whole round's. */
static void test_sn_abort_names_its_tier(void)
{
    static harness_t h;
    static uint8_t buf[GZ_SIGN_MAX_MSG];
    size_t rl = 0, n;
    for (uint8_t tiers = 1; tiers <= 2; tiers++) {
        h_init(&h, 2);
        CHECK(h_begin(&h, tiers, 2, 0) == GZ_OK);
        deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *r = round_of(&h, 1);
        CHECK(r && r->def.n_tiers == tiers && count_items(r, 1, 0) > 0);
        if (r) {
            n = build_abort(e, r, r->id, r->def.outer_digest, 3, 0, 0, r->def.purpose, buf, sizeof buf);
            const uint8_t *t9 = sn_rec(buf, n, 9, &rl);
            if (tiers == 1) CHECK(n > 0 && !t9);                  /* Kills core/signing/signing.c:1458 (?<![<>=-])>(?![>=])->>= */
            else {
                CHECK(n > 0 && t9 && rl == 1 && t9[0] == 0);      /* Kills core/signing/signing.c:1458 >=->> */
                CHECK(sn_rec(buf, n, 11, &rl) && rl == 4u * count_items(r, 1, 0));
            }
            n = build_abort(e, r, r->id, r->def.outer_digest, 3, tiers, 0, r->def.purpose, buf, sizeof buf);
            CHECK(n > 0 && !sn_rec(buf, n, 9, &rl));              /* Kills core/signing/signing.c:1458 (?<![<>=!-])<(?![<=])-><= */
        }
        h_free(&h);
    }
}

/* The items a writer takes are the definition's first n_items and no more. The host's finished round is copied and
 * its last item left out of the count, its place still holding it: a member's result and the host's round_signed
 * write nothing for it past their end; and a nonce set for a tier where a member has nothing is no message. */
static void test_sn_writers_stop_at_the_items(void)
{
    static harness_t h;
    static gz_sign_round_t copy;
    static uint8_t buf[GZ_SIGN_MAX_MSG];
    gz_action_list_t list;
    emit_t em;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    gz_sign_t *e0 = h.p[0].e;
    const gz_sign_round_t *r = round_of(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_DONE && r->def.n_items > 1);
    if (!r) { h_free(&h); return; }
    copy = *r;
    const int last = copy.def.n_items - 1;
    const uint8_t t = copy.def.items[last].tier;
    uint8_t j = 0;
    memset(copy.final_sig[last], 0x11, 64);
    copy.def.n_items--;
    for (uint8_t q = 1; q < copy.def.n_participants; q++)
        if (pos_of(&copy.def.items[last], q) >= 0 && count_items(&copy, q, t)) j = q;
    CHECK(j > 0);
    memset(buf, 0xa5, sizeof buf);
    size_t n = build_result(e0, &copy, t, j, buf, sizeof buf);
    CHECK(n > 0 && n + 68 <= sizeof buf && wb_all(buf + n, 68, 0xa5));   /* Kills core/signing/signing.c:1501 (?<![<>=!-])<(?![<=])-><= */
    sv_em(&em, &list, e0);
    memset(e0->work_records, 0xa5, sizeof e0->work_records);
    save_signed(e0, &copy, t, &em);
    CHECK(em.st == GZ_OK && list.count == 1 && list.slots[0].kind == GZ_ACTION_SAVE);
    if (list.count == 1) {
        n = list.slots[0].u.save.records[0].bytes.len;
        CHECK(n + 68 <= sizeof e0->work_records && wb_all(e0->work_records + n, 68, 0xa5));   /* Kills core/signing/signing.c:2080 (?<![<>=!-])<(?![<=])-><= */
    }
    CHECK(build_all_nonces(r, r->def.n_tiers, 1, buf, sizeof buf) == 0);   /* Kills core/signing/signing.c:1479 return 0;->return 1; */
    h_free(&h);
}

/* ---- nonces, partial signatures and keys ---- */

/* The signer behind the port, giving member sn_who's own public keys, and nonces that are none. */
static const gz_sign_round_t *sn_round;
static int sn_pubs(void *ctx, const uint8_t scope[32], const uint8_t *terms, uint8_t c[33], uint8_t *f)
{
    (void)ctx; (void)scope; (void)terms;
    memcpy(c, sn_round->def.participants[sn_round->me].contribution_key, 33);
    if (f) memcpy(f, sn_round->def.participants[sn_round->me].factory_key, 33);
    return 1;
}
static int sn_bad_nonce(void *ctx, uint32_t handle, uint16_t item, uint8_t pubnonce[66], uint8_t attest[64])
{
    (void)ctx; (void)handle; (void)item;
    memset(pubnonce, 0xff, 66); memset(attest, 0x5a, 64);
    return 1;
}
/* What the lobby's hook finds in the engine when it is told of an end. */
static const gz_sign_t *sn_engine;
static int sn_told, sn_keys_when_told;
static gz_status_t sn_outcome(void *ctx, const gz_sign_outcome_t *o, gz_action_list_t *out)
{
    (void)ctx; (void)o; (void)out;
    sn_told++;
    sn_keys_when_told += sn_engine->keys_held != KEYS_NONE;
    return GZ_OK;
}

/* A nonce from the signer that is no public nonce: nothing of it stays in the round's slots (what a slot holds is
 * what a set is checked against), the round is refused for the signer (reason 1), and the lobby hears of it with
 * this party's keys already let go. */
static void test_sn_port_nonce_refused(void)
{
    static harness_t h;
    gz_action_list_t list;
    emit_t em;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = round_of(&h, 1);
    int s = -1, i = r ? item_of(r, 1, &s) : -1;
    CHECK(r && i >= 0 && s >= 0 && r->state == GZ_SIGN_ROUND_ACTIVE);
    if (!r || i < 0 || s < 0) { h_free(&h); return; }
    const gz_sign_config_t saved = e->cfg;
    sn_round = r; sn_engine = e; sn_told = sn_keys_when_told = 0;
    e->cfg.signer.pubs = sn_pubs; e->cfg.signer.open = sv_open_as; e->cfg.signer.nonce = sn_bad_nonce;
    e->cfg.signer.sign_msg = wb_port_sign; e->cfg.signer.close = sv_close; e->cfg.outcome = sn_outcome;
    sv_open_ret = 1; sv_open_handle = 7; wb_port_answer = 1; sv_n_closed = 0;
    /* the tier begun again with no nonce made for it, as a start begins one */
    wipe_nonces(r);
    memset(r->slot_have, 0, sizeof r->slot_have);
    memset(r->nonce, 0, sizeof r->nonce); memset(r->nonce_sig, 0, sizeof r->nonce_sig);
    r->reported = 0;
    sv_em(&em, &list, e);
    member_begin_tier(e, r, 0, &em);
    CHECK(em.st == GZ_OK && r->state == GZ_SIGN_ROUND_ABORTED && r->why == GZ_SIGN_WHY_SIGNER && sv_n_closed == 1);
    CHECK(all_zero(r->nonce, sizeof r->nonce) && all_zero(r->nonce_sig, sizeof r->nonce_sig));   /* Kills core/signing/signing.c:1326 delete */
    CHECK(sn_told == 1 && sn_keys_when_told == 0);                /* Kills core/signing/signing.c:1678 delete */
    CHECK(sv_work_clear(e));
    e->cfg = saved;
    h_free(&h);
}

/* A member signs its items and no other: with the place past the items reading as one more of its own, the tier's
 * partial signatures leave as always (taken for an item it would have no nonce, and the round would be given up). And what it
 * signs its message with is the round's own contribution key: a key held that is another signs nothing. */
static void test_sn_member_signs_its_items(void)
{
    static harness_t h;
    gz_event_t ev;
    gz_action_list_t list;
    for (int pass = 0; pass < 2; pass++) {
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        long k = -1;
        while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES)) < 0) h_deliver(&h, 0, 0);
        gz_sign_t *e = h.p[1].e;
        gz_sign_round_t *r = round_of(&h, 1);
        int s = -1, i = r ? item_of(r, 1, &s) : -1;
        CHECK(k >= 0 && r && i >= 0 && r->def.n_items < GZ_SIGN_MAX_ITEMS);
        if (k < 0 || !r || i < 0) { h_free(&h); continue; }
        if (pass == 0) {
            const int n = r->def.n_items;
            r->def.items[n] = r->def.items[i]; r->first_slot[n] = r->first_slot[i];
            CHECK(h_deliver(&h, (size_t)k, 0) == GZ_OK);
            CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial && h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 1);   /* Kills core/signing/signing.c:2018 (?<![<>=!-])<(?![<=])-><= */
            memset(&r->def.items[n], 0, sizeof r->def.items[n]); r->first_slot[n] = 0;
        } else {
            sf_event(&h, k, &ev);
            CHECK(sv_plant_keys(e, r));
            e->work_ckey[9] ^= 1;
            h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_handle(e, &ev, &list) == GZ_ERR_NO_SPACE && list.count == 0 && e->failed);   /* Kills core/signing/signing.c:2014 delete */
        }
        h_free(&h);
    }
}

/* The exposure record lists the member's items of the tier and reads no place past the items: one there that does
 * not parse does not keep the record, without which no partial signature leaves, from being made. */
static void test_sn_exposure_record_items(void)
{
    static harness_t h;
    static gz_sign_round_t copy;
    gz_rmsg_wr_t w;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_PARTIALS);
    gz_sign_t *e = h.p[1].e;
    const gz_sign_round_t *r = round_of(&h, 1);
    int s = -1, i = r ? item_of(r, 1, &s) : -1;
    CHECK(r && i >= 0 && r->ever_partial && r->def.n_items < GZ_SIGN_MAX_ITEMS);
    if (r && i >= 0) {
        copy = *r;
        copy.def.items[copy.def.n_items] = copy.def.items[i];
        copy.def.items[copy.def.n_items].tx_len = 3;
        CHECK(exposure_record(e, &copy, copy.def.items[i].tier, h_bytes, 60, &w) == 1);   /* Kills core/signing/signing.c:1877 (?<![<>=!-])<(?![<=])-><= */
        CHECK(gz_rmsg_wr_ok(&w));
    }
    h_free(&h);
}

/* No key outlives the operation that took it, in each function that takes one and not only in the public call
 * around it; and each public call lets go what it finds held. */
static void test_sn_keys_let_go(void)
{
    static harness_t h;
    static w_begin_t wb;
    uint8_t p[W_PARAMS];
    gz_action_list_t list;
    emit_t em;
    gz_event_t ev;
    gz_sign_msg_t m;
    h_init(&h, 2);
    gz_sign_t *e0 = h.p[0].e, *e1 = h.p[1].e;
    /* the host's begin, alone */
    w_params(p, 1, ++h.begun, w_mask(2), 0);
    CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
    sv_em(&em, &list, e0);
    CHECK(host_begin(e0, &wb.b, &em) == GZ_OK && em.st == GZ_OK);
    CHECK(sv_work_clear(e0));                                     /* Kills core/signing/signing.c:2984 delete */
    const gz_sign_round_t *r = round_of(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE);
    if (!r) { h_free(&h); return; }
    h_apply(&h, 0, &list);
    /* a member with every slot running a round answers busy, and holds no key after */
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k >= 0) {
        CHECK(w_msg_event(&h.builder, 0, 1, h.q[k].b, h.q[k].len, &ev) && gz_sign_decode(h.q[k].b, h.q[k].len, &m));
        sv_fill_running(e1);
        sv_em(&em, &list, e1);
        member_propose(e1, &ev.u.message.link, &m, h.q[k].b, h.q[k].len, &em);
        CHECK(em.st == GZ_OK && list.count == 1 && list.slots[0].kind == GZ_ACTION_SEND && list.slots[0].u.send.kind == GZ_SIGN_MSG_ABORT);
        CHECK(sv_work_clear(e1));                                 /* Kills core/signing/signing.c:1839 delete */
        memset(e1->rounds, 0, sizeof e1->rounds);
    }
    /* a begin that is ignored (its attempt runs), a member that left, a cancel */
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    const uint64_t ign = e0->counters[GZ_SIGN_COUNT_IGNORED];
    CHECK(sv_plant_keys(e0, r) && gz_sign_begin(e0, &wb.b, &list) == GZ_OK && e0->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);
    CHECK(sv_work_clear(e0));                                     /* Kills core/signing/signing.c:3705 delete */
    e0->cfg.retry = NULL;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(sv_plant_keys(e0, r) && gz_sign_member_left(e0, r->def.outer_digest, r->def.participants[1].contribution_key, &list) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_FAILED && sv_work_clear(e0));   /* Kills core/signing/signing.c:3777 delete */
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(sv_plant_keys(e0, r) && gz_sign_cancel(e0, r->def.outer_digest, &list) == GZ_OK);
    CHECK(sv_work_clear(e0));                                     /* Kills core/signing/signing.c:3752 delete */
    h_free(&h);
}

/* The engine's work round (`pending`) is wiped as the slots are, by a failure and at the end: a secret nonce put
 * there, where none is made, is gone after either. A failed engine has no timer of its own either: the step that
 * set it is not handed out. */
static void test_sn_pending_wiped(void)
{
    static harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(e->pending.secnonce, 0x5a, sizeof e->pending.secnonce);
    e->timer_on = 1;
    CHECK(fail_engine(e, GZ_ERR_CORRUPT) == GZ_ERR_CORRUPT && e->failed);
    CHECK(all_zero(e->pending.secnonce, sizeof e->pending.secnonce));   /* Kills core/signing/signing.c:3146 delete */
    CHECK(e->timer_on == 0);                                      /* Kills core/signing/signing.c:3148 delete */
    memset(e->pending.secnonce, 0x5a, sizeof e->pending.secnonce);
    gz_sign_wipe(e);
    CHECK(all_zero(e->pending.secnonce, sizeof e->pending.secnonce));   /* Kills core/signing/signing.c:4054 delete */
    h_free(&h);
}

/* ---- C7's entries ---- */

/* A new entry starts with nothing of whatever its place held before: another lobby's scope or time would end the
 * wrong round at the wrong hour, an old ack tip would start its funding deadline, and an old archived mark would take
 * it out of the watch budget. */
static void test_sn_new_entry_is_clean(void)
{
    static harness_t h;
    uint8_t txid[32], tree[32], id[32];
    memset(txid, 1, 32); memset(tree, 2, 32); memset(id, 3, 32);
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(e->n_exposures == 0);
    gz_sign_exposed_t *x = &e->exposed[0];
    memset(x, 0xee, sizeof *x);
    CHECK(add_exposure(e, txid, 5, tree, id, NULL, 0, GZ_SIGN_PURPOSE_CREATION) == 1 && e->n_exposures == 1);
    CHECK(x->has_scope == 0 && x->since_ms == 0 && x->ack_tip == 0);   /* Kills core/signing/signing.c:887 delete */
    CHECK(x->has_ack_depth == 0 && x->ack_depth == 0);            /* Kills core/signing/signing.c:888 delete */
    CHECK(x->archived == 0);                                      /* Kills core/signing/signing.c:889 delete */
    h_free(&h);
}

/* The seat's scope dropped while its round is held with a partial signature out: the round's entry is Abandoned,
 * found by the round itself, also when the entry does not know its lobby. Left Unfinished, it would keep the member
 * from leaving a lobby it no longer has a seat in. */
static void test_sn_dropped_round_abandoned(void)
{
    static harness_t h;
    uint8_t scope[32];
    for (int pass = 0; pass < 2; pass++) {
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
        gz_sign_t *e = h.p[1].e;
        gz_sign_round_t *r = round_of(&h, 1);
        CHECK(r && r->ever_partial && r->state == GZ_SIGN_ROUND_ACTIVE && e->n_exposures == 1);
        if (r) {
            memcpy(scope, r->def.outer_digest, 32);
            if (pass) r->state = GZ_SIGN_ROUND_UNFINISHED;
            e->exposed[0].has_scope = 0;
            gz_sign_drop_scope(e, scope);
            CHECK(r->state == GZ_SIGN_ROUND_FREE);
            CHECK(e->exposed[0].state == GZ_SIGN_ROUND_ABANDONED && e->exposed[0].save_abandoned == 1);   /* Kills core/signing/signing.c:3880 \|\|->&& */
        }
        h_free(&h);
    }
}

/* ---- starts ---- */

/* A start on an engine that was running leaves what the journal says and nothing of before: no count of refused
 * identifiers, no C7 output past the entries, and no mark that C7 records were lost, which would refuse every round
 * from then on. */
static void test_sn_start_forgets(void)
{
    static harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    gz_sign_t *e = h.p[1].e;
    CHECK(e->n_exposures == 1 && e->n_known == 0);
    e->n_known = 7; e->exposures_lost = 1;
    memset(&e->exposures[1], 0xee, sizeof e->exposures[1]);
    CHECK(h_start(&h, 1) == GZ_OK && e->n_exposures == 1);
    CHECK(e->n_known == 0);                                       /* Kills core/signing/signing.c:3126 delete */
    CHECK(all_zero(&e->exposures[1], sizeof e->exposures[1]));    /* Kills core/signing/signing.c:3127 delete */
    CHECK(e->exposures_lost == 0);                                /* Kills core/signing/signing.c:3130 delete */
    h_free(&h);
}

static uint16_t sn_build_no(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    (void)ctx; (void)in; (void)out;
    return 9;
}

/* replay, one record at a time. A saved round its builder no longer rebuilds is refused, and nothing of it stays in
 * the work round. A member's exposure record whose partial signatures fill their place exactly is read back; an ack
 * counts for a participant of the round only; and a host's round_completed carries no field that only a member's has. */
static void test_sn_replay_fields(void)
{
    static harness_t h;
    static uint8_t pad[GZ_SIGN_MAX_LIST68_MSG + 16];
    gz_record_t rec;
    size_t n, fl = 0;
    const uint8_t *f;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(h_restart(&h, 0) == GZ_OK && h_restart(&h, 1) == GZ_OK);   /* the controls: both journals load */

    const long mx = sv_rec_at(&h, 1, GZ_SIGN_REC_EXPOSURE, 0), hc = sv_rec_at(&h, 0, GZ_SIGN_REC_ROUND_COMPLETED, 0);
    CHECK(mx >= 0 && hc >= 0);
    if (mx < 0 || hc < 0) { h_free(&h); return; }
    f = sv_rec_field(&h.p[1].recs[mx], T_EXPOSURE, NFIELDS(T_EXPOSURE), 7, &fl);
    CHECK(f && fl < GZ_SIGN_MAX_LIST68_MSG);
    if (f) {
        n = w_pad(f, fl, sv_pad_for(fl, GZ_SIGN_MAX_LIST68_MSG), 1, pad);
        CHECK(n == GZ_SIGN_MAX_LIST68_MSG && n == sizeof round_of(&h, 1)->partials_msg[0]);
        n = sv_rec_edit(0, &h.p[1].recs[mx], T_EXPOSURE, NFIELDS(T_EXPOSURE), 7, pad, n, 0);
        CHECK(n > 0 && sv_restart_edit(&h, 1, mx, sv_rb[0], n, (size_t)mx + 1) == GZ_OK);   /* Kills core/signing/signing.c:3266 (?<![<>=-])>(?![>=])->>= */
    }
    {   /* fields 10 (the host gave the attempt up) and 12 (the leaf depth) are a member's */
        static const uint8_t one[1] = {1};
        f = sv_rec_field(&h.p[0].recs[hc], T_COMPLETED, NFIELDS(T_COMPLETED), 1, &fl);
        CHECK(f != NULL);
        for (size_t k = 4; f && k <= 5; k++) {
            n = k == 4 ? sv_rec_edit(0, &h.p[0].recs[hc], T_COMPLETED, NFIELDS(T_COMPLETED), k, f, fl, 0)
                       : sv_rec_edit(0, &h.p[0].recs[hc], T_COMPLETED, NFIELDS(T_COMPLETED), k, one, 1, 0);
            CHECK(n > h.p[0].recs[hc].len && sv_restart_edit(&h, 0, hc, sv_rb[0], n, (size_t)hc + 1) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3337 \|\|->&& ; :3337 return 0;->return 1; */
        }
    }

    /* the host's journal up to the last member's ack, with that member then past the round's participants */
    CHECK(h_restart(&h, 0) == GZ_OK);
    gz_sign_t *e0 = h.p[0].e;
    int acks = 0;
    CHECK(gz_sign_load_begin(e0) == GZ_OK);
    for (size_t i = 0; i < h.p[0].n_recs && acks < 3; i++) {
        const h_rec_t *q = &h.p[0].recs[i];
        gz_batch_id_t at = {1, q->batch};
        int out = 0;
        if ((q->type >> 16) != GZ_SIGN_REC_AREA) continue;
        rec.type = q->type; rec.bytes.data = q->b; rec.bytes.len = q->len;
        if (rec.type == GZ_SIGN_REC_ACK_RECEIVED) {
            gz_sign_round_t *r = round_of(&h, 0);
            f = sv_rec_field(q, T_ACK, NFIELDS(T_ACK), 1, &fl);
            CHECK(r && f);
            out = r && f && same(r->def.participants[r->def.n_participants - 1].contribution_key, f, 33);
            if (out) r->def.n_participants--;
            acks++;
        }
        gz_status_t st = gz_sign_load(e0, &rec, at);
        if (out) { CHECK(st == GZ_ERR_CORRUPT); acks = 9; }      /* Kills core/signing/signing.c:3346 (?<![<>=!-])<(?![<=])-><= */
        else CHECK(st == GZ_OK);
    }
    CHECK(acks == 9);
    CHECK(h_restart(&h, 0) == GZ_OK);

    /* the member's round, its builder refusing it now */
    gz_sign_t *e1 = h.p[1].e;
    int started = 0;
    CHECK(gz_sign_load_begin(e1) == GZ_OK);
    e1->cfg.build = sn_build_no;
    for (size_t i = 0; i < h.p[1].n_recs && !started; i++) {
        const h_rec_t *q = &h.p[1].recs[i];
        gz_batch_id_t at = {1, q->batch};
        if ((q->type >> 16) != GZ_SIGN_REC_AREA) continue;
        rec.type = q->type; rec.bytes.data = q->b; rec.bytes.len = q->len;
        CHECK(gz_sign_load(e1, &rec, at) == GZ_OK);
        started = rec.type == GZ_SIGN_REC_ROUND_STARTED;
    }
    CHECK(started && e1->n_known == 1 && !gz_sign_latest(e1));
    CHECK(all_zero(&e1->pending, sizeof e1->pending));            /* Kills core/signing/signing.c:3219 delete */
    h_free(&h);
}

/* round_completed asks each of the round's tiers to be done, and none past them: a two-tier round whose second tier
 * never ended, read as one of its first tier alone, is complete. */
static void test_sn_completed_tiers(void)
{
    for (int whole = 0; whole < 2; whole++) {   /* the round read with its two tiers, then as one of a single tier */
        static harness_t h;
        gz_record_t rec;
        int ends = 0, done = 0;
        h_init(&h, 2);
        CHECK(h_begin(&h, 2, 2, 0) == GZ_OK);
        h_flush(&h, 100000);
        gz_sign_t *e = h.p[1].e;
        CHECK(gz_sign_load_begin(e) == GZ_OK);
        for (size_t i = 0; i < h.p[1].n_recs && !done; i++) {
            const h_rec_t *q = &h.p[1].recs[i];
            gz_batch_id_t at = {1, q->batch};
            if ((q->type >> 16) != GZ_SIGN_REC_AREA || (q->type == GZ_SIGN_REC_ROUND_SIGNED && ends++ == 1)) continue;
            rec.type = q->type; rec.bytes.data = q->b; rec.bytes.len = q->len;
            gz_sign_round_t *r = round_of(&h, 1);
            if (rec.type == GZ_SIGN_REC_ROUND_COMPLETED) {
                CHECK(r && r->def.n_tiers == 2 && r->tier_state[1] == GZ_SIGN_TIER_SIGNED && count_items(r, 1, 1) > 0);
                if (r && whole) r->def.n_tiers = 1;
                done = 1;
            }
            const gz_status_t st = gz_sign_load(e, &rec, at);
            if (done && !whole) CHECK(st == GZ_ERR_CORRUPT);      /* Kills core/signing/signing.c:3323 return 0;->return 1; */
            else CHECK(st == GZ_OK);                              /* Kills core/signing/signing.c:3323 (?<![<>=!-])<(?![<=])-><= */
        }
        CHECK(done && ends == 2);
        if (whole) CHECK(round_of(&h, 1) && round_of(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
        h_free(&h);
    }
}

/* A saved round_signed names each final signature twice: in its list, and in the host's signed result. A list
 * holding another signature, though a good one of the very same transaction, is not what was saved: the start
 * stops. The other signature is the same round's in a second world, whose parties draw other nonces. */
static void test_sn_saved_finals_are_the_results(void)
{
    static harness_t h, h2;
    static uint8_t list[68 * GZ_SIGN_MAX_ITEMS];
    size_t fl = 0, fl2 = 0, n;
    h_init(&h, 3);
    h_init(&h2, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    h_flush(&h, 100000);
    for (int q = 0; q < 4; q++) h2.p[q].e->incarnation++;          /* the worlds draw alike: other nonces, as after a start */
    CHECK(h_begin(&h2, 1, 3, WF_SAME_TREE) == GZ_OK);
    h_flush(&h2, 100000);
    const gz_sign_round_t *a = h_newest(&h, 1), *b = h_newest(&h2, 1);
    const long k = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_SIGNED, 0), k2 = sv_rec_at(&h2, 1, GZ_SIGN_REC_ROUND_SIGNED, 0);
    CHECK(a && b && k >= 0 && k2 >= 0 && a->state == GZ_SIGN_ROUND_COMPLETE && b->state == GZ_SIGN_ROUND_COMPLETE);
    if (a && b && k >= 0 && k2 >= 0) {
        const uint8_t *f = sv_rec_field(&h.p[1].recs[k], T_SIGNED, NFIELDS(T_SIGNED), 2, &fl);
        const uint8_t *f2 = sv_rec_field(&h2.p[1].recs[k2], T_SIGNED, NFIELDS(T_SIGNED), 2, &fl2);
        CHECK(f && f2 && fl == fl2 && fl >= 68 && fl <= sizeof list && a->def.n_items == b->def.n_items &&
              memcmp(a->digest, b->digest, 32u * a->def.n_items) == 0 &&               /* the same transactions, */
              memcmp(f, f2, 4) == 0 && memcmp(f + 4, f2 + 4, 64) != 0);                /* signed anew */
        if (f && f2 && fl == fl2 && fl <= sizeof list) {
            memcpy(list, f2, fl);
            n = sv_rec_edit(0, &h.p[1].recs[k], T_SIGNED, NFIELDS(T_SIGNED), 2, f, fl, 0);
            CHECK(n && sv_restart_edit(&h, 1, k, sv_rb[0], n, (size_t)k + 1) == GZ_OK);              /* the control */
            n = sv_rec_edit(0, &h.p[1].recs[k], T_SIGNED, NFIELDS(T_SIGNED), 2, list, fl, 0);
            CHECK(n && sv_restart_edit(&h, 1, k, sv_rb[0], n, (size_t)k + 1) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3294 return 0;->return 1; */
        }
    }
    h_free(&h);
    h_free(&h2);
}

/* ---- the host's next attempt ---- */

static w_begin_t sn_next;
static int sn_retry(void *ctx, const gz_sign_retry_in_t *in, gz_sign_begin_t *next)
{
    (void)ctx; (void)in;
    *next = sn_next.b;
    return 1;
}

/* After a failed attempt the lobby hears Retry exactly when the engine did not begin the next one itself: told
 * beside a running attempt, it would begin a second; not told when there is none, it would wait for ever. */
static void test_sn_retry_told_once(void)
{
    static harness_t h;
    uint8_t p[W_PARAMS];
    gz_action_list_t list;
    for (int begins = 0; begins < 2; begins++) {
        h_init(&h, 2);
        gz_sign_t *e = h.p[0].e;
        CHECK(h_begin(&h, 1, 2, 0) == GZ_OK);
        gz_sign_round_t *r = round_of(&h, 0);
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE);
        if (!r) { h_free(&h); continue; }
        w_params(p, 1, ++h.begun, w_mask(2), 0);
        CHECK(w_make_begin(&h.builder, p, W_PARAMS, &sn_next));
        if (!begins) sn_next.b.p = NULL;                          /* a begin with no proposal: refused */
        e->cfg.retry = sn_retry;
        const size_t told = h.builder.n_outcomes;
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_member_left(e, r->def.outer_digest, r->def.participants[1].contribution_key, &list) == GZ_OK);
        const gz_sign_round_t *now = round_of(&h, 0);
        CHECK(r->state == GZ_SIGN_ROUND_FAILED && r->reported);
        CHECK((now != r && now->state == GZ_SIGN_ROUND_ACTIVE) == begins);
        CHECK(h.builder.n_outcomes == told + (begins ? 0u : 1u));   /* Kills core/signing/signing.c:3021 ==->!= */
        h_free(&h);
    }
}

/* ---- what a step says of itself ---- */

/* A gate counts the checks of its own range, first and last number included, and a number past the range marks
 * nothing. The range's last number is no check of either gate, so that leaving it out counts the same: the proof of
 * gate_count's `<=` to `<` rests on that (gate_count/19da2f70efc60e29, tools/signing-mutants.d/proven.txt). If the
 * last check here fails because a new rule is now the last number and belongs to a gate, that proof is void: take it
 * and its row out and kill the mutant, do not just edit this test. */
static void test_sn_gate_range(void)
{
    struct { gate_ran_t g; uint8_t past[8]; } s;
    memset(&s, 0, sizeof s);
    gate_ran(&s.g, GZ_RULES_SAFETY_LAST + 1);
    CHECK(all_zero(&s, sizeof s));                                /* Kills core/signing/signing.c:1553 \|\|->&& */
    gate_ran(&s.g, GZ_RULES_SAFETY_LAST);
    CHECK(s.g.b[(GZ_RULES_SAFETY_LAST - GZ_RULES_SAFETY_FIRST) / 8] != 0 && all_zero(s.past, sizeof s.past));   /* Kills core/signing/signing.c:1553 (?<![<>=-])>(?![>=])->>= */
    CHECK(!gz_rule_gate_has(GZ_RULE_SAFETY_GATE_NONCE, 0, GZ_RULES_SAFETY_LAST) &&
          !gz_rule_gate_has(GZ_RULE_SAFETY_GATE_PARTIAL, 0, GZ_RULES_SAFETY_LAST));
}

static gz_explain_t sn_recs[256];
static gz_x_visit_t sn_vis[64];
static size_t sn_visits(const gz_explain_list_t *x, const uint8_t scope[32])
{
    size_t n = 0;
    for (size_t i = 0; i < x->n_visits; i++) n += same(sn_vis[i].scope, scope, 32);
    return n;
}

/* The explanation of a step, which support and the audit read to see why a round stopped: a proposal with no key
 * for it, ignored; the nonces of a later tier, with every check of the nonce gate counted; and a deadline passed. */
static void test_sn_steps_explained(void)
{
    static harness_t h;
    gz_explain_list_t x;
    gz_action_list_t list;
    gz_event_t ev;
    uint8_t scope[32];
    uint64_t want = 0;
    int seen = 0;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(h_begin(&h, 2, 1, 0) == GZ_OK);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k < 0) { h_free(&h); return; }
    memcpy(scope, h.q[k].b + 6, 32);
    sf_event(&h, k, &ev);
    h.builder.no_keys = 1u << 1;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_explain_list_init(&x, sn_recs, 256, sn_vis, 64); list.explain = &x;
    CHECK(gz_sign_handle(e, &ev, &list) == GZ_OK && list.count == 0 && !gz_sign_latest(e));
    CHECK(sn_visits(&x, scope) >= 1);                             /* Kills core/signing/signing.c:1808 delete */
    h.builder.no_keys = 0;

    k = -1;
    while (h.nq && (k = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT)) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r && r->def.n_tiers == 2 && r->tier == 0);
    if (k < 0 || !r) { h_free(&h); return; }
    sf_event(&h, k, &ev);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_explain_list_init(&x, sn_recs, 256, sn_vis, 64); list.explain = &x;
    CHECK(gz_sign_handle(e, &ev, &list) == GZ_OK && r->tier == 1 && r->tier_state[1] == GZ_SIGN_TIER_NONCES);
    CHECK(sn_visits(&x, scope) >= 1);                             /* Kills core/signing/signing.c:1660 delete */
    for (uint16_t q = GZ_RULES_SAFETY_FIRST; q <= GZ_RULES_SAFETY_LAST; q++) want += gz_rule_gate_has(GZ_RULE_SAFETY_GATE_NONCE, 0, q) != 0;
    for (size_t i = 0; i < x.count; i++)
        if (sn_recs[i].rule == GZ_RULE_SAFETY_GATE_NONCE && sn_recs[i].verdict == GZ_V_PASSED) {
            seen++;
            CHECK(want > 0 && sn_recs[i].args[0] == want);        /* Kills core/signing/signing.c:1661 ==->!= ; :1662 delete */
        }
    CHECK(seen == 1);

    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED; ev.u.timer.timer_id = TIMER_ID;
    r->ticks = r->nonce_ticks;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_explain_list_init(&x, sn_recs, 256, sn_vis, 64); list.explain = &x;
    CHECK(gz_sign_handle(e, &ev, &list) == GZ_OK && r->why == GZ_SIGN_WHY_DEADLINE);
    CHECK(sn_visits(&x, scope) >= 1);                             /* Kills core/signing/signing.c:1725 delete */
    seen = 0;
    for (size_t i = 0; i < x.count; i++) seen += sn_recs[i].rule == gz_rule_of_why(GZ_SIGN_WHY_DEADLINE) && sn_recs[i].verdict == GZ_V_REFUSED;
    CHECK(seen == 1);                                             /* Kills core/signing/signing.c:1726 delete */
    h_free(&h);
}

/* RULE:C7_NONCE_STEP asks for the same outpoint and another tree, both. A round of ours in its nonce step, of
 * another check (so nothing supersedes it):
 * (a) on the proposal's outpoint with the proposal's own tree: C7 is one tree an output, and this is it: taken;
 * (b) on another output of the same transaction, with another tree: not this rule's (H11 judges it). */
static void test_sn_nonce_step_asks_for_both(void)
{
    for (int k = 0; k < 2; k++) {
        harness_t h;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *a = h_newest(&h, 1);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        const gz_sign_round_t *b = h_newest(&h, 0);
        int s = -1;
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS && s < 0; i++) if (e->rounds[i].state == GZ_SIGN_ROUND_FREE) s = i;
        CHECK(a && b && s >= 0);
        if (!a || !b || s < 0) { h_free(&h); continue; }
        gz_sign_round_t *o = &e->rounds[s];
        memcpy(o, a, sizeof *o);
        o->state = GZ_SIGN_ROUND_ACTIVE;
        o->ever_partial = 0; o->sg_handle = 0;
        memset(o->id, 0x6E, 32); memset(o->check_id, 0x6F, 32);
        memcpy(o->def.funding_txid, b->def.funding_txid, 32); o->def.funding_vout = b->def.funding_vout + (uint32_t)k;
        memcpy(o->def.tree_digest, b->def.tree_digest, 32); o->def.tree_digest[0] ^= (uint8_t)k;
        uint64_t made = e->counters[GZ_SIGN_COUNT_NONCES_MADE];
        size_t aborts = h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT);
        h_flush(&h, 100000);
        const h_sent_t *ab = h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, aborts);
        gz_sign_msg_t am;
        if (k == 0) CHECK(!ab && e->counters[GZ_SIGN_COUNT_NONCES_MADE] > made);   /* Kills core/signing/signing.c:1279 \|\|->&& */
        else CHECK(ab && gz_sign_decode(ab->b, ab->len, &am) && am.reason == gz_sign_reason(GZ_SIGN_WHY_H11, 0) &&
                   am.reason != gz_sign_reason(GZ_SIGN_WHY_OTHER_TREE, 0) && e->counters[GZ_SIGN_COUNT_NONCES_MADE] == made);
        memset(o, 0, sizeof *o);
        h_free(&h);
    }
}

static void test_wb_survivors_nights(void)
{
    test_sn_nonce_step_asks_for_both();
    test_sn_lost_message_fails_the_step();
    test_sn_kept_round_ticks();
    test_sn_abort_names_its_tier();
    test_sn_writers_stop_at_the_items();
    test_sn_port_nonce_refused();
    test_sn_member_signs_its_items();
    test_sn_exposure_record_items();
    test_sn_keys_let_go();
    test_sn_pending_wiped();
    test_sn_new_entry_is_clean();
    test_sn_dropped_round_abandoned();
    test_sn_start_forgets();
    test_sn_replay_fields();
    test_sn_completed_tiers();
    test_sn_saved_finals_are_the_results();
    test_sn_retry_told_once();
    test_sn_gate_range();
    test_sn_steps_explained();
}

/* White-box checks for surviving mutants of the engine (core/signing/signing.c) once judged equivalent, that a
 * review found to change an outcome or to touch memory past an array at a ceiling. Included by
 * test_signing_wb.c after wb_survivors.h, whose helpers they use; run as their own section ("survivors").
 * Each names the mutant it kills by the tool's own name, as on the commit it was written for (lines move). */

/* replay, round_started: one batch holding a round's proposal, then the round_started of an unknown round
 * whose key is this party's current one (the round's own record, its identifier changed by one byte), then
 * the round's real round_started. The middle record does not fit the proposal: the load is refused (CORRUPT),
 * and the round is not held; nothing later in the batch takes the proposal up. */
static void test_sv_replay_other_started_same_batch(void)
{
    harness_t h;
    uint8_t id[32], other[32];
    size_t n;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    const long mp = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_PROPOSAL, 0), ms0 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_STARTED, 0);
    CHECK(r0 && mp >= 0 && ms0 == mp + 1);
    if (!r0 || mp < 0 || ms0 != mp + 1) { h_free(&h); return; }
    memcpy(id, r0->id, 32);
    memcpy(other, id, 32); other[31] ^= 1;
    CHECK(h.p[1].recs[ms0].batch == h.p[1].recs[mp].batch);
    n = sv_rec_edit(0, &h.p[1].recs[ms0], T_STARTED, NFIELDS(T_STARTED), 0, other, 32, 0);
    h_rec_t *l = malloc((h.p[1].n_recs + 1) * sizeof *l);
    CHECK(n && l);
    if (n && l) {
        size_t k = 0;
        for (long i = 0; i <= mp; i++) l[k++] = h.p[1].recs[i];
        l[k] = h.p[1].recs[ms0]; l[k].b = sv_rb[0]; l[k].len = n; k++;   /* the other round's, in the same batch */
        for (size_t i = (size_t)ms0; i < h.p[1].n_recs; i++) l[k++] = h.p[1].recs[i];
        CHECK(sv_restart_with(&h, 1, h.p[1].recs, h.p[1].n_recs) == GZ_OK && h_find(&h, 1, id));   /* the control */
        CHECK(sv_restart_with(&h, 1, l, k) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3154 return 0;->return 1; */
        CHECK(h_find(&h, 1, id) == NULL);
        /* a builder that no longer rebuilds the saved round (refused, never resumed), the journal ending at the
         * other round's round_started: that record is still refused as not fitting its proposal */
        h.builder.refuse_replay = 1;
        CHECK(sv_restart_with(&h, 1, h.p[1].recs, (size_t)ms0 + 1) == GZ_OK && h_find(&h, 1, id) == NULL);   /* the control */
        CHECK(sv_restart_with(&h, 1, l, (size_t)mp + 2) == GZ_ERR_CORRUPT);
        h.builder.refuse_replay = 0;
    }
    free(l);
    CHECK(h_restart(&h, 1) == GZ_OK && h_find(&h, 1, id));
    h_free(&h);
}

/* check_def's tier bound comes before the slot pool's: a definition whose items after the last real one are
 * copies of the root in tier n_tiers, enough of them to overflow the slot pool, is refused as a bad round
 * (INVALID_ROUND, 2), not for room (CAPACITY, 9): the first such item is refused, nothing after it counted.
 * Nine participants (a root of nine signers); the definition unchanged is the control. */
static void test_sv_definition_tier_first(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 8);
    CHECK(h_begin(&h, 1, 8, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    int slots = 0, ok = 0;
    if (r) for (int i = 0; i < r->def.n_items; i++) slots += r->def.items[i].n_signers;
    int ns = r ? r->def.items[0].n_signers : 0, room = r ? GZ_SIGN_MAX_ITEMS - r->def.n_items : 0;
    ok = r && r->def.n_participants == 9 && r->def.n_tiers == 1 && ns == 9 && slots + room * ns > GZ_SIGN_MAX_SLOTS;
    CHECK(ok);
    if (ok) {
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
        d = r->def;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);                                 /* the control */
        for (int i = r->def.n_items; i < GZ_SIGN_MAX_ITEMS; i++) { d.items[i] = d.items[0]; d.items[i].tier = d.n_tiers; }
        d.n_items = GZ_SIGN_MAX_ITEMS;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);   /* Kills core/signing/signing.c:494 >=->> */
        /* the same copies in the last real tier: refused for room, the pool's own reason */
        for (int i = r->def.n_items; i < GZ_SIGN_MAX_ITEMS; i++) d.items[i].tier = (uint8_t)(d.n_tiers - 1);
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_CAPACITY);
        drop_keys(e);
    }
    wipe_secrets(e, &scratch);
    h_free(&h);
}

/* What the host's own build is given (gz_sign_build_in_t, signing.h; scope NULL: not the read-back of its own
 * proposal, which is built again as a member reads it): the proposal it built, and none of a member's inputs: no exposures, no unresolved outpoints, no prior closes; of the decoded proposal, only what
 * the host set (no signature, no participants list, no lstock hashes, no distribution pointer). The engine's
 * proposal area is left full of stale bytes before the begin. */
static struct {
    int calls, clean;
} sv_hin;
static int sv_host_in_clean(const gz_sign_build_in_t *in)
{
    int ok = in->link == NULL && !in->replay && in->exposures == NULL && in->n_exposures == 0 &&
             in->unresolved == NULL && in->n_unresolved == 0 && in->n_prior == 0;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) ok = ok && in->prior_tx[i] == NULL && in->prior_len[i] == 0;
    const gz_rmsg_propose_t *m = in->msg;
    ok = ok && m && m->sig == NULL && m->lstock_hashes == NULL && m->distribution == NULL && m->distribution_len == 0 &&
         m->signed_len == 0 && m->creation_records == 0 && all_zero(m->parts, sizeof m->parts);
    return ok;
}
static uint16_t sv_build_host(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    if (in->scope == NULL) {                                            /* the host's own build, not its read-back */
        sv_hin.calls++;
        sv_hin.clean += sv_host_in_clean(in);
    }
    return w_build(ctx, in, out);
}
static void test_sv_host_build_inputs(void)
{
    harness_t h;
    h_init(&h, 2);
    gz_sign_t *e = h.p[0].e;
    memset(&sv_hin, 0, sizeof sv_hin);
    e->cfg.build = sv_build_host;
    memset(&e->prop, 0xEE, sizeof e->prop);                            /* stale bytes, as after a member's read */
    CHECK(h_begin(&h, 1, 2, 0) == GZ_OK && h_newest(&h, 0) != NULL);
    CHECK(sv_hin.calls == 1);
    CHECK(sv_hin.clean == sv_hin.calls);   /* Kills core/signing/signing.c:2877 delete ; :2885 delete (MSan) */
    h_flush(&h, 100000);
    CHECK(h_newest(&h, 1) && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);   /* the round runs as ever */
    h_free(&h);
}

/* fail_engine is the wipe of every error return of gz_sign_load and gz_sign_resume: keys taken before the call
 * are gone after it fails, for a record of another area, for a damaged record, and for a resume whose actions
 * do not fit. */
static void test_sv_fail_engine_wipes(void)
{
    harness_t h;
    gz_action_list_t small;
    gz_action_t slots[1];
    uint8_t bytes[16], junk[5] = {1, 2, 3, 4, 5};
    int more = 0;
    gz_record_t rec;
    gz_batch_id_t at = {1, 1};
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    const gz_sign_round_t *r = h_newest(&h, 0);
    gz_sign_t *e0 = h.p[0].e;
    CHECK(r != NULL);
    if (!r) { h_free(&h); return; }
    static gz_sign_round_t copy;
    copy = *r;                                                          /* the round's scope, for the key hook */
    /* (1) a record of another area */
    CHECK(gz_sign_load_begin(e0) == GZ_OK);
    CHECK(sv_plant_keys(e0, &copy));
    rec.type = 0x7FFF0001u; rec.bytes.data = junk; rec.bytes.len = sizeof junk;
    CHECK(gz_sign_load(e0, &rec, at) == GZ_ERR_CORRUPT && e0->failed);
    CHECK(sv_work_clear(e0));                                          /* Kills core/signing/signing.c:3086 delete */
    /* (2) a damaged round_started (too short) */
    CHECK(gz_sign_load_begin(e0) == GZ_OK);
    CHECK(sv_plant_keys(e0, &copy));
    rec.type = GZ_SIGN_REC_ROUND_STARTED;
    CHECK(gz_sign_load(e0, &rec, at) == GZ_ERR_CORRUPT && e0->failed);
    CHECK(sv_work_clear(e0));                                          /* Kills core/signing/signing.c:3086 delete */
    /* (3) a resume whose first action (the host failing its running round, H13) does not fit */
    CHECK(gz_sign_load_begin(e0) == GZ_OK);
    for (size_t i = 0; i < h.p[0].n_recs; i++) {
        gz_record_t x;
        gz_batch_id_t b = {1, h.p[0].recs[i].batch};
        x.type = h.p[0].recs[i].type; x.bytes.data = h.p[0].recs[i].b; x.bytes.len = h.p[0].recs[i].len;
        if ((x.type >> 16) == GZ_SIGN_REC_AREA) CHECK(gz_sign_load(e0, &x, b) == GZ_OK);
    }
    CHECK(find(e0, copy.id) != NULL);
    gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
    CHECK(sv_plant_keys(e0, &copy));
    CHECK(gz_sign_resume(e0, &small, &more) == GZ_ERR_NO_SPACE && e0->failed && small.count == 0 && more == 0);
    CHECK(sv_work_clear(e0));                                          /* Kills core/signing/signing.c:3086 delete */
    wipe_secrets(e0, &copy);
    CHECK(h_restart(&h, 0) == GZ_OK);
    h_free(&h);
}

/* ---- the ceilings: each loop bound at its array's size (run under ASan+UBSan: a mutant reading or writing
 * one place past the array is reported there; D-sigsurv-3) ---- */

/* A host's kept round at every ceiling: 65 participants, 512 items, 4 tiers, all done; a status request from
 * member 1 is answered with exactly its items of each tier (one result per tier), signed, and the work round
 * is left clear. */
static void test_sv_kept_at_ceilings(void)
{
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    gz_link_t link;
    gz_sign_msg_t m, got;
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    gz_sign_kept_t *k = &e0->kept[0];
    CHECK(!k->used);
    memset(k, 0, sizeof *k);
    k->used = 1; memset(k->scope, 0x5B, 32); memset(k->id, 0x5C, 32);
    k->n_participants = GZ_SIGN_MAX_PARTICIPANTS; k->state = GZ_SIGN_ROUND_DONE; k->n_tiers = GZ_SIGN_MAX_TIERS;
    k->tiers_done = (uint8_t)((1u << GZ_SIGN_MAX_TIERS) - 1u); k->n_items = GZ_SIGN_MAX_ITEMS;
    for (int q = 0; q < GZ_SIGN_MAX_PARTICIPANTS; q++) { memset(k->ckeys[q], 0x02, 33); k->ckeys[q][32] = (uint8_t)q; }
    memcpy(k->ckeys[0], w_ckey(&h.builder, 0), 33); memcpy(k->ckeys[1], w_ckey(&h.builder, 1), 33);
    for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) {
        k->item_tier[i] = (uint8_t)(i * GZ_SIGN_MAX_TIERS / GZ_SIGN_MAX_ITEMS);
        gz_pset_clear(&k->item_signers[i]);
        gz_pset_add(&k->item_signers[i], 0); gz_pset_add(&k->item_signers[i], 1u + (unsigned)(i % 64));
        memset(k->final_sig[i], (uint8_t)i, 64); k->final_sig[i][0] = (uint8_t)(i >> 8);
    }
    memset(&link, 0, sizeof link);
    memcpy(link.local.key, k->ckeys[0], 33); memcpy(link.remote.key, k->ckeys[1], 33);
    memset(&m, 0, sizeof m);
    m.kind = GZ_SIGN_MSG_STATUS; m.scope = k->scope; m.round_id = k->id;
    sv_em(&em, &list, e0);
    kept_message(e0, k, &link, &m, &em);   /* Kills core/signing/signing.c:2348 (?<![<>=!-])<(?![<=])-><= ; :2799 ; :2800 (UBSan) */
    CHECK(em.st == GZ_OK && list.count == GZ_SIGN_MAX_TIERS);
    for (size_t a = 0; a < list.count && a < GZ_SIGN_MAX_TIERS; a++) {
        const gz_action_t *x = &list.slots[a];
        CHECK(x->kind == GZ_ACTION_SEND && x->u.send.kind == GZ_SIGN_MSG_RESULT && same(x->u.send.scope, k->scope, 32));
        CHECK(same(x->u.send.link.remote.key, k->ckeys[1], 33));
        /* member 1 signs items 0, 64, ..., 448: two a tier */
        static uint8_t buf[GZ_SIGN_MAX_MSG];
        size_t len = w_send_env(x, buf, sizeof buf);
        CHECK(len > 0 && gz_sign_decode(buf, len, &got) && got.kind == GZ_SIGN_MSG_RESULT && got.tier == a && got.n == 2 &&
              got.sig != NULL);
        if (got.n == 2)
            for (uint32_t s = 0; s < 2; s++) {
                uint32_t i = (uint32_t)(a * (GZ_SIGN_MAX_ITEMS / GZ_SIGN_MAX_TIERS) + s * 64u);
                CHECK(be32(got.entry[s]) == i && memcmp(got.entry[s] + 4, k->final_sig[i], 64) == 0);
            }
    }
    CHECK(all_zero(&e0->pending, sizeof e0->pending));
    memset(k, 0, sizeof *k);
    h_free(&h);
}

/* member_result: a result naming the tier just past a 4-tier round's last is not taken (nothing sent, nothing
 * counted, the round as it was). */
static void test_sv_member_result_tier_past(void)
{
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    gz_sign_msg_t m;
    static gz_sign_round_t r, before;
    h_init(&h, 1);
    gz_sign_t *e1 = h.p[1].e;
    memset(&r, 0, sizeof r);
    r.def.n_tiers = GZ_SIGN_MAX_TIERS; r.def.n_items = GZ_SIGN_MAX_TIERS; r.def.n_participants = 2; r.me = 1;
    for (int t = 0; t < GZ_SIGN_MAX_TIERS; t++) {
        r.def.items[t].tier = (uint8_t)t; r.def.items[t].n_signers = 2; r.def.items[t].signers[1] = 1;
        r.tier_state[t] = GZ_SIGN_TIER_DONE;
    }
    r.tier = GZ_SIGN_MAX_TIERS - 1; r.state = GZ_SIGN_ROUND_ACTIVE; r.nonces_len = 10;
    before = r;
    uint64_t counters[GZ_SIGN_COUNT_N];
    memcpy(counters, e1->counters, sizeof counters);
    memset(&m, 0, sizeof m);
    m.kind = GZ_SIGN_MSG_RESULT; m.tier = GZ_SIGN_MAX_TIERS;
    sv_em(&em, &list, e1);
    member_result(e1, &r, &m, NULL, 0, &em);   /* Kills core/signing/signing.c:2056 (?<![<>=!-])<(?![<=])-><= (UBSan) */
    CHECK(em.st == GZ_OK && list.count == 0 && memcmp(&r, &before, sizeof r) == 0 && memcmp(counters, e1->counters, sizeof counters) == 0);
    h_free(&h);
}

/* replay, round_signed of a host: a final naming the index at the item count of a full (512-item) round is
 * refused, whatever lies past the items. */
static void test_sv_replay_signed_index_past(void)
{
    harness_t h;
    static uint8_t lst[68 * GZ_SIGN_MAX_ITEMS];
    gz_rmsg_wr_t w;
    gz_record_t rec;
    const uint8_t *pp = NULL;
    size_t pl = 0;
    uint8_t t0 = 0;
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    gz_sign_round_t *r = &e0->rounds[0];
    CHECK(r->state == GZ_SIGN_ROUND_FREE);
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_ACTIVE; memset(r->id, 0x6A, 32);
    r->def.n_tiers = 1; r->def.n_items = GZ_SIGN_MAX_ITEMS; r->def.n_participants = 2;
    for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) { r->def.items[i].n_signers = 2; r->def.items[i].signers[1] = 1; }
    memset(lst, 0, sizeof lst);
    for (uint32_t i = 0; i < GZ_SIGN_MAX_ITEMS; i++) wr32(lst + 68 * i, i == 0 ? GZ_SIGN_MAX_ITEMS : i);
    gz_rmsg_wr_init(&w, sv_rb[1], sizeof sv_rb[1]);
    gz_rmsg_put(&w, 2, r->id, 32); gz_rmsg_put(&w, 4, &t0, 1); gz_rmsg_put(&w, 6, lst, sizeof lst);
    CHECK(gz_rmsg_wr_ok(&w));
    rec.type = GZ_SIGN_REC_ROUND_SIGNED; rec.bytes.data = sv_rb[1]; rec.bytes.len = w.n;
    CHECK(replay(e0, &rec, &pp, &pl) == 0);   /* Kills core/signing/signing.c:3230 >=->> (UBSan) */
    CHECK(r->tier_state[0] == 0 && all_zero(r->have_final, sizeof r->have_final));
    memset(r, 0, sizeof *r);
    h_free(&h);
}

/* The abort reason party g last sent, or -1. */
static int sv_last_abort(const harness_t *h, uint32_t g)
{
    int reason = -1;
    for (size_t i = 0; i < h->n_sent; i++) {
        gz_sign_msg_t m;
        if (h->sent[i].party == g && h->sent[i].kind == GZ_SIGN_MSG_ABORT && gz_sign_decode(h->sent[i].b, h->sent[i].len, &m))
            reason = (int)m.reason;
    }
    return reason;
}

/* load_round counts the items of each tier the proposal names, and only those (t < n_tiers): a member whose
 * builder gives a definition with one item more, in tier n_tiers, and a transaction pool past its ceiling is
 * refused for room (reason 9, check_def's pool check), not as a bad round (the tier is check_def's to judge,
 * later). */
static int sv_extra_tier_item;
static uint16_t sv_build_extra(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    uint16_t why = w_build(ctx, in, out);
    if (why || in->replay || !in->scope || !sv_extra_tier_item || out->n_items >= GZ_SIGN_MAX_ITEMS) return why;
    out->items[out->n_items] = out->items[out->n_items - 1];
    out->items[out->n_items].tier = out->n_tiers;
    out->n_items++;
    out->tx_used = GZ_SIGN_MAX_TX_BYTES + 1;
    return 0;
}
static void test_sv_load_counts_named_tiers(void)
{
    harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h.p[1].e->cfg.build = sv_build_extra;
    sv_extra_tier_item = 1;
    h_flush(&h, 100000);
    sv_extra_tier_item = 0;
    CHECK(h_newest(&h, 1) == NULL || h_newest(&h, 1)->state != GZ_SIGN_ROUND_ACTIVE);
    CHECK(sv_last_abort(&h, 1) == (int)gz_sign_reason(GZ_SIGN_WHY_CAPACITY, 0));   /* Kills core/signing/signing.c:1189 (?<![<>=!-])<(?![<=])-><= */
    h_free(&h);
}

/* take_keys starts from nothing held: keys of an earlier operation (here both, as a signer port's take leaves
 * the mark) are gone first, so a take of the contribution key alone through the key hook holds exactly that:
 * no factory key, no port's mark (a later signature would go to the port). */
static void test_sv_take_keys_fresh(void)
{
    harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e0 = h.p[0].e;
    CHECK(r != NULL);
    if (r) {
        CHECK(sv_plant_keys(e0, r));
        e0->keys_port = 1;
        CHECK(take_keys(e0, r->def.outer_digest, NULL, 0, r->def.purpose) == 1 && e0->keys_held == KEYS_CONTRIBUTION);
        CHECK(e0->keys_port == 0);                                      /* Kills core/signing/signing.c:310 delete */
        CHECK(all_zero(&e0->work_fkp, sizeof e0->work_fkp) && all_zero(e0->work_fkey, 33) && all_zero(&e0->work_fpk, sizeof e0->work_fpk));
        CHECK(same(e0->work_ckey, r->def.participants[0].contribution_key, 33));
        drop_keys(e0);
    }
    h_free(&h);
}

/* hold_keys with the keys already held (by the operation that called it): used as they are, the key hook not
 * called again, and not handed back for dropping (took 0), so the caller still holds them after. */
static int sv_key_calls;
static int (*sv_keys_next)(void *, const uint8_t *, const uint8_t *, secp256k1_keypair *, secp256k1_keypair *);
static int sv_keys_count(void *ctx, const uint8_t scope[32], const uint8_t *terms_digest, secp256k1_keypair *f, secp256k1_keypair *c)
{
    sv_key_calls++;
    return sv_keys_next(ctx, scope, terms_digest, f, c);
}
static void test_sv_hold_keys_held(void)
{
    harness_t h;
    int took = 7;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e0 = h.p[0].e;
    CHECK(r != NULL);
    if (r) {
        sv_keys_next = e0->cfg.keys; e0->cfg.keys = sv_keys_count; sv_key_calls = 0;
        CHECK(sv_plant_keys(e0, r) && sv_key_calls == 1);
        CHECK(hold_keys(e0, r, 1, &took) == 1 && took == 0);           /* Kills core/signing/signing.c:1535 \|\|->&& */
        CHECK(sv_key_calls == 1 && e0->keys_held == KEYS_BOTH);
        CHECK(take_keys(e0, r->def.outer_digest, NULL, 0, r->def.purpose) && sv_key_calls == 2);
        CHECK(hold_keys(e0, r, 0, &took) == 1 && took == 0 && sv_key_calls == 2 && e0->keys_held == KEYS_CONTRIBUTION);
        drop_keys(e0);
        CHECK(hold_keys(e0, r, 1, &took) == 1 && took == 1 && sv_key_calls == 3);   /* the control: none held, taken */
        put_keys(e0, took);
        /* the contribution key alone, none held: taken (no caller asks for it alone today; the call is still defined) */
        CHECK(hold_keys(e0, r, 0, &took) == 1 && took == 1 && sv_key_calls == 4 &&
              e0->keys_held == KEYS_CONTRIBUTION);                       /* Kills core/signing/signing.c:1535 &&->|| */
        put_keys(e0, took);
        CHECK(sv_work_clear(e0));
        e0->cfg.keys = sv_keys_next;
    }
    h_free(&h);
}

/* host_combine takes the keys it signs with and drops them again: called with none held, it leaves none (the
 * same tick may go on to another round's resend, which must take that round's own). The host's round waits
 * for its release (design 2, commit0 not yet stored), and is combined here directly. */
static void test_sv_combine_drops_keys(void)
{
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    long k = -1;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    while (h.nq && (k = q_find(&h, 1, 0, GZ_SIGN_MSG_PARTIALS)) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *hr = round_of(&h, 0);
    gz_sign_t *e0 = h.p[0].e;
    CHECK(k >= 0 && hr != NULL);
    if (k >= 0 && hr) {
        hr->def.design2 = 1;
        h_deliver(&h, (size_t)k, 0);
        CHECK(host_waiting_release(hr) && sv_work_clear(e0));
        sv_em(&em, &list, e0);
        host_combine(e0, hr, 1, &em);
        CHECK(em.st == GZ_OK && hr->tier_state[hr->tier] == GZ_SIGN_TIER_DONE);
        CHECK(sv_work_clear(e0));                                      /* Kills core/signing/signing.c:2512 delete */
    }
    h_free(&h);
}

/* host_begin refused when its own proposal, read back as a member reads it, is refused (here the builder
 * refuses the read-back): nothing held after, no key, no round. */
static void test_sv_host_begin_readback_refused(void)
{
    harness_t h;
    static w_begin_t wb;
    gz_action_list_t list;
    emit_t em;
    uint8_t p[W_PARAMS];
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    w_params(p, 1, 78, w_mask(1), 0);
    CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
    h.builder.refuse = 5;
    sv_em(&em, &list, e0);
    CHECK(host_begin(e0, &wb.b, &em) == GZ_ERR_REFUSED && em.st == GZ_OK && list.count == 0);
    CHECK(sv_work_clear(e0));                                          /* Kills core/signing/signing.c:2910 delete */
    CHECK(gz_sign_latest(e0) == NULL && all_zero(&e0->pending, sizeof e0->pending));
    h.builder.refuse = 0;
    sv_em(&em, &list, e0);
    CHECK(host_begin(e0, &wb.b, &em) == GZ_OK && gz_sign_latest(e0) != NULL);   /* the control */
    drop_keys(e0);
    h_free(&h);
}

/* replay, round_started taken up: a proposal and its round_started, both naming the all-zero identifier (the
 * proposal's own identifier record zeroed and the message signed again by the host): the round rebuilt has
 * another identifier, so the record is damage, refused (CORRUPT), never a round adopted half loaded. */
static void test_sv_replay_zero_id(void)
{
    harness_t h;
    static uint8_t msg[GZ_SIGN_MAX_PROPOSAL + 64], prop[GZ_SIGN_MAX_PROPOSAL + 256], st[GZ_SIGN_REC_STARTED_MAX + 64];
    static const uint8_t zero[32];
    uint8_t id[32];
    size_t fl = 0, n1 = 0, n2 = 0, hits = 0, at = 0;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    const long mp = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_PROPOSAL, 0), ms0 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_STARTED, 0);
    const uint8_t *f = mp >= 0 ? sv_rec_field(&h.p[1].recs[mp], T_PROPOSAL, NFIELDS(T_PROPOSAL), 1, &fl) : NULL;
    CHECK(r0 && mp >= 0 && ms0 == mp + 1 && f && fl <= sizeof msg && fl > GZ_RMSG_HEADER + 64);
    if (!r0 || mp < 0 || ms0 != mp + 1 || !f || fl > sizeof msg || fl <= GZ_RMSG_HEADER + 64) { h_free(&h); return; }
    memcpy(id, r0->id, 32);
    memcpy(msg, f, fl);
    for (size_t i = GZ_RMSG_HEADER; i + 32 <= fl - 64; i++) if (memcmp(msg + i, id, 32) == 0) { hits++; at = i; }
    CHECK(hits == 1);
    if (hits == 1) {
        memset(msg + at, 0, 32);
        w_resign(msg, fl, 0);
        n1 = sv_rec_edit(0, &h.p[1].recs[mp], T_PROPOSAL, NFIELDS(T_PROPOSAL), 1, msg, fl, 0);
        if (n1 && n1 <= sizeof prop) {
            h_rec_t tmp = h.p[1].recs[mp];
            memcpy(prop, sv_rb[0], n1);
            tmp.b = prop; tmp.len = n1;
            n1 = sv_rec_edit(0, &tmp, T_PROPOSAL, NFIELDS(T_PROPOSAL), 0, zero, 32, 0);
            if (n1 && n1 <= sizeof prop) memcpy(prop, sv_rb[0], n1); else n1 = 0;
        } else n1 = 0;
        n2 = sv_rec_edit(1, &h.p[1].recs[ms0], T_STARTED, NFIELDS(T_STARTED), 0, zero, 32, 0);
        if (n2 && n2 <= sizeof st) memcpy(st, sv_rb[1], n2); else n2 = 0;
        h_rec_t *l = malloc(((size_t)ms0 + 1) * sizeof *l);
        CHECK(n1 && n2 && l);
        if (n1 && n2 && l) {
            memcpy(l, h.p[1].recs, ((size_t)ms0 + 1) * sizeof *l);
            l[mp].b = prop; l[mp].len = n1;
            l[ms0].b = st; l[ms0].len = n2;
            CHECK(sv_restart_with(&h, 1, h.p[1].recs, (size_t)ms0 + 1) == GZ_OK && h_find(&h, 1, id));   /* the control */
            CHECK(sv_restart_with(&h, 1, l, (size_t)ms0 + 1) == GZ_ERR_CORRUPT);   /* Kills core/signing/signing.c:3157 \|\|->&& */
            CHECK(h_find(&h, 1, zero) == NULL && gz_sign_latest(h.p[1].e) == NULL);
        }
        free(l);
    }
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* replay, round_signed of a member: a copy of the round's round_signed saved again after its round_completed
 * (a damaged journal) leaves the acked round Complete; only a round left Unfinished runs again on its result. */
static void test_sv_replay_signed_after_complete(void)
{
    harness_t h;
    uint8_t id[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    const long sg = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_SIGNED, 0), mc = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_COMPLETED, 0);
    CHECK(r0 && r0->state == GZ_SIGN_ROUND_COMPLETE && r0->def.purpose != GZ_SIGN_PURPOSE_CLOSE && sg >= 0 && mc > sg);
    if (!r0 || sg < 0 || mc <= sg) { h_free(&h); return; }
    memcpy(id, r0->id, 32);
    h_rec_t *l = malloc((h.p[1].n_recs + 1) * sizeof *l);
    CHECK(l != NULL);
    if (l) {
        size_t k = 0;
        for (long i = 0; i <= mc; i++) l[k++] = h.p[1].recs[i];
        l[k] = h.p[1].recs[sg]; l[k].batch = h.p[1].recs[mc].batch; k++;
        for (size_t i = (size_t)mc + 1; i < h.p[1].n_recs; i++) l[k++] = h.p[1].recs[i];
        CHECK(sv_restart_with(&h, 1, h.p[1].recs, h.p[1].n_recs) == GZ_OK && h_find(&h, 1, id) &&
              h_find(&h, 1, id)->state == GZ_SIGN_ROUND_COMPLETE);                   /* the control */
        CHECK(sv_restart_with(&h, 1, l, k) == GZ_OK && h_find(&h, 1, id));
        CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_COMPLETE);   /* Kills core/signing/signing.c:3240 &&->|| */
    }
    free(l);
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* add_exposure for a round that already has its entry (its next tier signed; in a damaged journal, its tier's
 * exposure record after a round_ended that left it Abandoned): the entry reads as held again (Free), with no
 * reason and no deadline count left from before; the funding, digest and round stay one entry. */
static void test_sv_exposure_again_resets(void)
{
    harness_t h;
    uint8_t txid[32], dig[32], id[32];
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(txid, 0x31, 32); memset(dig, 0x32, 32); memset(id, 0x33, 32);
    CHECK(e->n_exposures == 0);
    CHECK(add_exposure(e, txid, 3, dig, id, NULL, 0, GZ_SIGN_PURPOSE_CREATION) == 1 && e->n_exposures == 1);
    e->exposed[0].state = GZ_SIGN_ROUND_ABANDONED; e->exposed[0].why = GZ_SIGN_WHY_SUPERSEDED; e->exposed[0].ticks = 7;
    CHECK(add_exposure(e, txid, 3, dig, id, NULL, 0, GZ_SIGN_PURPOSE_CREATION) == 1 && e->n_exposures == 1);
    CHECK(e->exposed[0].state == GZ_SIGN_ROUND_FREE);                  /* Kills core/signing/signing.c:892 delete */
    CHECK(e->exposed[0].why == 0 && e->exposed[0].ticks == 0);         /* Kills core/signing/signing.c:893 delete */
    memset(e->exposed, 0, sizeof e->exposed[0]); memset(e->exposures, 0, sizeof e->exposures[0]);
    e->n_exposures = 0;
    h_free(&h);
}

/* gz_sign_drop_scope: a held close round of the scope keeps its exposure's state and is gone from its slot;
 * nothing else is touched, also not an entry whose round identifier is all zero (no held round has it; a damaged
 * journal's refused round can leave such an entry Unfinished). */
static void test_sv_drop_scope_close_only(void)
{
    harness_t h;
    uint8_t scope[32], cid[32], txid[32];
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(scope, 0x41, 32); memset(cid, 0x42, 32); memset(txid, 0x43, 32);
    gz_sign_round_t *c = &e->rounds[0];
    CHECK(c->state == GZ_SIGN_ROUND_FREE && e->n_exposures == 0);
    memset(c, 0, sizeof *c);
    c->state = GZ_SIGN_ROUND_ACTIVE; memcpy(c->id, cid, 32); memcpy(c->def.outer_digest, scope, 32);
    c->def.purpose = GZ_SIGN_PURPOSE_CLOSE; c->ever_partial = 1;
    e->n_exposures = 2;
    memset(e->exposed, 0, 2 * sizeof e->exposed[0]); memset(e->exposures, 0, 2 * sizeof e->exposures[0]);
    e->exposed[0].state = GZ_SIGN_ROUND_UNFINISHED; e->exposed[0].purpose = GZ_SIGN_PURPOSE_CREATION;   /* round id all zero */
    memcpy(e->exposures[0].funding.txid, txid, 32);
    memcpy(e->exposed[1].round_id, cid, 32); e->exposed[1].state = GZ_SIGN_ROUND_FREE; e->exposed[1].purpose = GZ_SIGN_PURPOSE_CLOSE;
    gz_sign_drop_scope(e, scope);
    CHECK(c->state == GZ_SIGN_ROUND_FREE && e->exposed[1].state == GZ_SIGN_ROUND_UNFINISHED);
    CHECK(e->exposed[0].state == GZ_SIGN_ROUND_UNFINISHED);            /* Kills core/signing/signing.c:3756 delete */
    memset(e->exposed, 0, 2 * sizeof e->exposed[0]); memset(e->exposures, 0, 2 * sizeof e->exposures[0]);
    e->n_exposures = 0;
    h_free(&h);
}

static void test_wb_survivors_review(void)
{
    test_sv_replay_other_started_same_batch();
    test_sv_definition_tier_first();
    test_sv_host_build_inputs();
    test_sv_fail_engine_wipes();
    test_sv_kept_at_ceilings();
    test_sv_member_result_tier_past();
    test_sv_replay_signed_index_past();
    test_sv_load_counts_named_tiers();
    test_sv_take_keys_fresh();
    test_sv_hold_keys_held();
    test_sv_combine_drops_keys();
    test_sv_host_begin_readback_refused();
    test_sv_replay_zero_id();
    test_sv_replay_signed_after_complete();
    test_sv_exposure_again_resets();
    test_sv_drop_scope_close_only();
}

/* White-box checks that kill the surviving mutants of the engine (core/signing/signing.c) found by the
 * nightly mutation run of tools/signing-mutants.py. Included by test_signing_wb.c, after its helpers.
 *
 * Each check names the mutant it kills by the tool's own name (file:line, then the operator), as it was on
 * the commit the check was written for; lines move when the engine changes, the operator and the function
 * stay. A guard no public call reaches is handed here exactly the state it exists for, as
 * test_signing_wb.c's own checks do (its header). */
#if defined(__unix__)
#include <unistd.h>   /* alarm: a watchdog for a loop that must end */
#endif

/* An action list holding one NOTIFY of 10 bytes already, with little room left: an error must leave
 * exactly that (signing.h, "Any error leaves the action list as it was"). sv_used: its bytes used. */
static gz_action_t sv_slots[2];
static uint8_t sv_bytes[64], sv_rec[10];
static size_t sv_used;
static void sv_small_list(gz_action_list_t *l)
{
    gz_action_t a;
    gz_action_list_init(l, sv_slots, 2, sv_bytes, sizeof sv_bytes);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_NOTIFY;
    memset(sv_rec, 7, sizeof sv_rec);
    a.u.notify.code = 1; a.u.notify.bytes.data = sv_rec; a.u.notify.bytes.len = sizeof sv_rec;
    CHECK(gz_action_list_add(l, &a) == GZ_OK && l->count == 1 && l->used >= 10);
    sv_used = l->used;
}

/* gz_sign_holds_scope (composite-node.md 4: round kinds under a scope route to the engine that holds it):
 * 1 for the scope of a round held, 0 for another scope and for a missing argument. */
static void test_sv_holds_scope(void)
{
    harness_t h;
    uint8_t scope[32], other[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(r != NULL);
    if (!r) { h_free(&h); return; }
    memcpy(scope, r->def.outer_digest, 32); memcpy(other, scope, 32); other[31] ^= 1;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) CHECK(!h.p[0].e->kept[k].used);   /* held in full, not compactly */
    /* Kills core/signing/signing.c:3822 !(?=[a-z(])-> ; :3824 !=->== ; :3824 return 1;->return 0; */
    CHECK(gz_sign_holds_scope(h.p[0].e, scope) == 1);
    CHECK(gz_sign_holds_scope(h.p[0].e, other) == 0);   /* Kills core/signing/signing.c:3824 &&->|| */
    CHECK(gz_sign_holds_scope(NULL, scope) == 0 && gz_sign_holds_scope(h.p[0].e, NULL) == 0);
    h_free(&h);
}

/* A missing argument: GZ_ERR_ARGUMENT, and nothing read through it (each mutant below goes on and reads the
 * missing pointer). The forget calls with no scope or no predicate change nothing. */
static void test_sv_arguments(void)
{
    harness_t h;
    gz_action_list_t list;
    gz_record_t rec;
    gz_batch_id_t at;
    gz_storage_reader_t rd;
    gz_sign_begin_t b;
    gz_tree_proposal_t p;
    uint8_t scope[32] = {1}, check[32] = {2};
    int more = 1;
    h_init(&h, 1);
    memset(&rec, 0, sizeof rec); memset(&at, 0, sizeof at); memset(&b, 0, sizeof b); memset(&p, 0, sizeof p);
    b.p = &p; b.scope = scope; b.check_id = check; b.has_attempt = 1; b.attempt = 1;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_load(h.p[1].e, NULL, at) == GZ_ERR_ARGUMENT);              /* Kills core/signing/signing.c:3347 \|\|->&& */
    CHECK(gz_sign_resume(h.p[1].e, NULL, &more) == GZ_ERR_ARGUMENT);         /* Kills core/signing/signing.c:3372 \|\|->&& */
    CHECK(gz_sign_start(h.p[1].e, NULL, &list, &more) == GZ_ERR_ARGUMENT);   /* Kills core/signing/signing.c:3420 \|\|->&& */
    memset(&rd, 0, sizeof rd);
    CHECK(gz_sign_start(h.p[1].e, &rd, &list, &more) == GZ_ERR_ARGUMENT);
    CHECK(gz_sign_begin(h.p[0].e, &b, NULL) == GZ_ERR_ARGUMENT);              /* Kills core/signing/signing.c:3615 \|\|->&& */
    CHECK(list.count == 0 && !h.p[0].e->failed && !h.p[1].e->failed);
    /* a kept host round of `scope`: forgotten only for its own scope */
    gz_sign_kept_t *k = &h.p[0].e->kept[0];
    CHECK(!k->used);
    k->used = 1; memcpy(k->scope, scope, 32);
    gz_sign_forget_scope(h.p[0].e, NULL);                                    /* Kills core/signing/signing.c:3717 \|\|->&& */
    CHECK(k->used == 1 && gz_sign_holds_scope(h.p[0].e, scope) == 1);
    {   /* through a volatile pointer: with the engine compiled into this test, a constant NULL could be folded away */
        int (*volatile no_keep)(void *, const uint8_t *) = NULL;
        gz_sign_forget_kept_unless(h.p[0].e, no_keep, NULL);                 /* Kills core/signing/signing.c:3777 \|\|->&& */
    }
    CHECK(k->used == 1);
    gz_sign_forget_scope(h.p[0].e, scope);
    CHECK(k->used == 0 && gz_sign_holds_scope(h.p[0].e, scope) == 0);
    h_free(&h);
}

/* make_nonce with this party's keys not held (every caller holds them first): no nonce, the slot and the
 * secret untouched, nothing counted. */
static void test_sv_nonce_needs_keys(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    int s, i = r ? item_of(r, 1, &s) : -1;
    CHECK(r && i >= 0 && h.p[1].e->keys_held == KEYS_NONE);
    if (r && i >= 0) {
        uint64_t made = h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE], serial = r->secnonce_serial[i];
        uint8_t nonce[66];
        memcpy(nonce, r->nonce[SLOT(r, i, s)], 66);
        r->secnonce_serial[i] = 0;
        r->slot_have[SLOT(r, i, s)] &= (uint8_t)~GZ_SIGN_SLOT_NONCE;            /* only the key line left */
        CHECK(make_nonce(h.p[1].e, r, i) == 0);                              /* Kills core/signing/signing.c:1273 return 0;->return 1; */
        CHECK(!slot_has(r, i, s, GZ_SIGN_SLOT_NONCE) && r->secnonce_serial[i] == 0);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == made && memcmp(nonce, r->nonce[SLOT(r, i, s)], 66) == 0);
        r->secnonce_serial[i] = serial;
        slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
    }
    h_free(&h);
}

/* A signed envelope needs this party's key and a whole message. With no key from the hook (or the signer
 * port), sign_env signs nothing and says so, and msg_end_signed gives nothing to send; a message the
 * writer could not hold gives nothing to send; a message without record 240 is signed by no one. */
static void test_sv_signed_envelope(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(r && e->keys_held == KEYS_NONE);
    if (r) {
        uint8_t sig[64], zero[64] = {0}, rec[4] = {2, 1, 0, 0}, buf[GZ_SIGN_MAX_SMALL_MSG];
        msg_t m;
        gz_sign_msg_t d;
        size_t n;
        /* with the key: a signature by participant 1's contribution key */
        CHECK(sign_env(e, r->def.outer_digest, GZ_SIGN_MSG_ABORT, rec, sizeof rec, sig, 0, NULL, r->def.purpose) == 1);
        msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_COMPLETE, r->def.outer_digest);
        m.purpose = r->def.purpose;
        gz_rmsg_put(&m.w, 2, r->id, 32);
        n = msg_end_signed(e, &m, 0);
        CHECK(n > 0 && gz_sign_decode(buf, n, &d) && d.sig != NULL);
        CHECK(n > 0 && signed_by(e, &d, r->def.participants[1].contribution_key) == 1);
        CHECK(e->keys_held == KEYS_NONE);
        /* the same message without its signature record: signed by no one */
        d.sig = NULL;
        CHECK(signed_by(e, &d, r->def.participants[1].contribution_key) == 0);   /* Kills core/signing/signing.c:358 return 0;->return 1; */
        /* no key for this party */
        h.builder.no_keys = 1u << h.p[1].hctx.g;
        e->no_key = 0;
        memset(sig, 0xA5, sizeof sig);
        CHECK(sign_env(e, r->def.outer_digest, GZ_SIGN_MSG_ABORT, rec, sizeof rec, sig, 0, NULL, r->def.purpose) == 0);   /* Kills core/signing/signing.c:385 return 0;->return 1; */
        CHECK(memcmp(sig, zero, 64) == 0 && e->no_key == 1 && e->keys_held == KEYS_NONE);
        msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_COMPLETE, r->def.outer_digest);
        m.purpose = r->def.purpose;
        gz_rmsg_put(&m.w, 2, r->id, 32);
        CHECK(msg_end_signed(e, &m, 0) == 0);                                 /* Kills core/signing/signing.c:385 return 0;->return 1; */
        h.builder.no_keys = 0;
        /* a buffer too small for the header: nothing to send, with the key there */
        e->no_key = 0;
        msg_begin(&m, buf, GZ_RMSG_HEADER - 1, GZ_SIGN_MSG_COMPLETE, r->def.outer_digest);
        m.purpose = r->def.purpose;
        CHECK(msg_end_signed(e, &m, 0) == 0);                                 /* Kills core/signing/signing.c:401 return 0;->return 1; */
        /* room for the header and the round id, not for the signature: msg_end_signed's own put fails */
        msg_begin(&m, buf, GZ_RMSG_HEADER + 34 + 10, GZ_SIGN_MSG_COMPLETE, r->def.outer_digest);
        m.purpose = r->def.purpose;
        gz_rmsg_put(&m.w, 2, r->id, 32);
        CHECK(msg_end_signed(e, &m, 0) == 0);
        CHECK(e->keys_held == KEYS_NONE);
    }
    h_free(&h);
}

/* Another tree on the same funding output: the last item's transaction changed (as scenarios.h's other_tree). */
static void sv_other_tree(gz_sign_def_t *dd, int which)
{
    (void)which;
    gz_sign_item_txw(dd, (uint16_t)(dd->n_items - 1))[0] ^= 1;
}

/* RULE:C7_NONCE_STEP's exception: a newer attempt of the same check in the same lobby supersedes a round of
 * ours still in its nonce step (no partial signature out), even with another tree on the same outpoint. Member
 * 1 takes attempt 2 (tree T2) while attempt 1 (tree T1) waits for its nonce sets: attempt 2 runs (its nonces
 * sent), attempt 1 is superseded (its abort sent, the only one). A second world's host stands in for the same host (the worlds'
 * keys are fixed), as in test_c7_audit.c: the harness host itself holds one round per outpoint. (With a partial
 * signature out, the exposure record refuses another tree first, RULE:C7_OTHER_TREE: sc_exposure.) */
static void test_sv_supersede_other_tree(void)
{
    static harness_t h, h2;
    h_init(&h, 3);
    h_init(&h2, 3);
    h.p[0].e->cfg.retry = NULL;
    h2.p[0].e->cfg.retry = NULL;
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);                    /* attempt 1, tree T1 */
    long pi = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(pi >= 0);
    if (pi >= 0) h_deliver(&h, (size_t)pi, 0);
    const gz_sign_round_t *a = h_newest(&h, 1);
    CHECK(a && a->state == GZ_SIGN_ROUND_ACTIVE && !a->ever_partial && h.p[1].e->n_exposures == 0);
    uint8_t ida[32] = {0};
    if (a) memcpy(ida, a->id, 32);
    while (h.nq) h_drop_msg(&h, 0);                                 /* attempt 1 hears nothing more */
    size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES), aborts = h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT);
    h2.begun = 1;                                                    /* the next begin is attempt 2 */
    h2.builder.mutate = sv_other_tree;
    CHECK(h_begin(&h2, 1, 3, WF_SAME_TREE) == GZ_OK);                   /* attempt 2, tree T2, the same outpoint */
    const gz_sign_round_t *b0 = h_newest(&h2, 0);
    CHECK(b0 && a && memcmp(b0->def.tree_digest, a->def.tree_digest, 32) != 0 &&
          memcmp(b0->def.funding_txid, a->def.funding_txid, 32) == 0 && b0->def.funding_vout == a->def.funding_vout &&
          memcmp(b0->check_id, a->check_id, 32) == 0 && b0->attempt > a->attempt);
    pi = q_find(&h2, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(pi >= 0 && b0);
    if (pi >= 0 && b0) {
        h.builder.mutate = sv_other_tree;                            /* member 1 builds T2 from its parameters */
        h_inject(&h, 0, 1, h2.q[pi].b, h2.q[pi].len);
        h.builder.mutate = NULL;
        const gz_sign_round_t *b = h_find(&h, 1, b0->id);
        CHECK(b != NULL && b->state == GZ_SIGN_ROUND_ACTIVE);            /* Kills core/signing/signing.c:1243 !(?=[a-z(])-> */
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces + 1 && h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT) == aborts + 1);
        for (size_t k = 0; k < h.nq; k++) {                          /* the one abort is attempt 1's, never attempt 2's */
            gz_sign_msg_t am;
            if (h.q[k].from == 1 && h_kind_of(h.q[k].b, h.q[k].len) == GZ_SIGN_MSG_ABORT)
                CHECK(gz_sign_decode(h.q[k].b, h.q[k].len, &am) && am.round_id && memcmp(am.round_id, ida, 32) == 0);
        }
        a = h_find(&h, 1, ida);
        CHECK(a && a->state != GZ_SIGN_ROUND_ACTIVE && a->why == GZ_SIGN_WHY_SUPERSEDED);
    }
    h_free(&h);
    h_free(&h2);
}

/* RULE:NONCES_DUE_ONE_TICK's bound: nonces due in exactly one tick are not "less than one tick" (test_signing's
 * test_handoff_calls has 4 ms against a 5 ms tick, refused): the round begins, its proposal goes out, no outcome. */
static void test_sv_nonces_due_one_tick(void)
{
    harness_t h;
    h_init(&h, 3);
    h.p[0].e->cfg.tick_ms = 5;
    h.builder.nonces_due_ms = 5;
    size_t outcomes = h.builder.n_outcomes;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    CHECK(h.builder.n_outcomes == outcomes && q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE) >= 0);   /* Kills core/signing/signing.c:2846 (?<![<>=!-])<(?![<=])-><= */
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE);
    h_free(&h);
}

/* What load_round gives the build hook (gz_sign_build_in_t, signing.h): this party's own keys under the scope
 * (the factory key only when the key hook gave both: none at a replay), every exposure record held and the
 * funding outpoints of its unresolved rounds (none at a replay). A recording hook in front of the world's. */
static struct {
    int calls, replay;
    uint8_t fkey[33], ckey[33];
    int has_fkey, has_ckey;
    const gz_tree_exposure_t *exposures; size_t n_exposures, n_unresolved;
    gz_tree_outpoint_t unresolved0;
} sv_in;
static uint16_t sv_build(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    sv_in.calls++;
    sv_in.replay = in->replay;
    sv_in.has_fkey = in->own_factory_key != NULL;
    if (in->own_factory_key) memcpy(sv_in.fkey, in->own_factory_key, 33);
    sv_in.has_ckey = in->own_contribution_key != NULL;
    if (in->own_contribution_key) memcpy(sv_in.ckey, in->own_contribution_key, 33);
    sv_in.exposures = in->exposures; sv_in.n_exposures = in->n_exposures; sv_in.n_unresolved = in->n_unresolved;
    if (in->n_unresolved && in->unresolved) sv_in.unresolved0 = in->unresolved[0];
    return w_build(ctx, in, out);
}

static void test_sv_build_inputs(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);   /* round A: member 1's partials out, no result */
    const gz_sign_round_t *a = h_newest(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(a && a->ever_partial && e->n_exposures == 1);
    uint8_t a_txid[32] = {0};
    uint32_t a_vout = 0;
    if (a) { memcpy(a_txid, a->def.funding_txid, 32); a_vout = a->def.funding_vout; }
    /* round B on another outpoint, read by member 1 through the recording hook */
    memset(&sv_in, 0, sizeof sv_in);
    e->cfg.build = sv_build;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    long pi = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(pi >= 0);
    if (pi >= 0) h_deliver(&h, (size_t)pi, 0);
    const gz_sign_round_t *b = h_newest(&h, 1);
    CHECK(sv_in.calls == 1 && !sv_in.replay && b && b != a && b->state == GZ_SIGN_ROUND_ACTIVE);
    if (b) {
        const gz_tree_participant_t *me = &b->def.participants[b->me];
        CHECK(sv_in.has_fkey && memcmp(sv_in.fkey, me->factory_key, 33) == 0);   /* Kills core/signing/signing.c:1155 ==->!= */ /* Kills core/signing/signing.c:1155 delete */
        CHECK(sv_in.has_ckey && memcmp(sv_in.ckey, me->contribution_key, 33) == 0);
    }
    CHECK(sv_in.exposures == e->exposures && sv_in.n_exposures == 1);   /* Kills core/signing/signing.c:1156 delete */
    CHECK(sv_in.n_unresolved == 1 && memcmp(sv_in.unresolved0.txid, a_txid, 32) == 0 && sv_in.unresolved0.vout == a_vout);   /* Kills core/signing/signing.c:1157 delete */
    /* a start: both rounds rebuilt through the hook, as replays, with no factory key and no unresolved list */
    gz_sign_wipe(h.p[1].e);
    h_build(&h, 1);
    memset(&sv_in, 0, sizeof sv_in);
    h.p[1].e->cfg.build = sv_build;
    CHECK(h_start(&h, 1) == GZ_OK);
    CHECK(sv_in.calls >= 2 && sv_in.replay && !sv_in.has_fkey && sv_in.has_ckey && sv_in.n_unresolved == 0);   /* Kills core/signing/signing.c:1155 ==->!= */
    h_free(&h);
}

/* gz_sign_round_id (public; the signer computes it too, signer/round.c) hashes each item's spent outpoint, all
 * zero for an item whose transaction does not parse: never the item before it's. An item made unparsable (its
 * length cut) gives the same identifier as the same item with a transaction that spends the zero outpoint, and
 * gz_sign_item_set_tx refuses an index past the items (the definition untouched). */
static void test_sv_round_id_spent(void)
{
    harness_t h;
    static gz_sign_def_t dd;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(r && r->def.n_items >= 2);
    if (r && r->def.n_items >= 2) {
        uint8_t id0[32], ida[32], idb[32], hr[32];
        const uint8_t (*dg)[32] = (const uint8_t (*)[32])r->digest, (*tw)[32] = (const uint8_t (*)[32])r->tweak;
        memset(hr, 9, 32);
        dd = r->def;
        uint8_t *tx1 = gz_sign_item_txw(&dd, 1);
        uint32_t len1 = dd.items[1].tx_len;
        CHECK(len1 > 41 && tx1[4] == 1 && tx1[5 + 36] == 0);           /* one input, no witness, an empty script */
        gz_sign_round_id(&dd, dg, tw, hr, id0);
        dd.items[1].tx_len = 5;                                         /* item 1 does not parse */
        gz_sign_round_id(&dd, dg, tw, hr, ida);
        dd.items[1].tx_len = len1;
        memset(tx1 + 5, 0, 36);                                         /* item 1 spends the zero outpoint */
        gz_sign_round_id(&dd, dg, tw, hr, idb);
        CHECK(memcmp(ida, idb, 32) == 0);                                /* Kills core/signing/signing.c:567 delete */
        CHECK(memcmp(id0, idb, 32) != 0);                                /* the control: the outpoint is hashed */
        /* an index past the items: refused, nothing written */
        dd = r->def;
        uint32_t used = dd.tx_used;
        CHECK(gz_sign_item_set_tx(&dd, GZ_SIGN_MAX_ITEMS, tx1, 60) == 0 && dd.tx_used == used);   /* Kills core/signing/signing.c:419 >=->> */
        CHECK(gz_sign_item_set_tx(&dd, GZ_SIGN_MAX_ITEMS - 1, gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len) == 1);   /* the control */
    }
    h_free(&h);
}

/* S6 (RULE:S2_KNOWN_ROUND): other bytes for a round already known, under the host's valid signature, are
 * evidence of the host signing two proposals: the round is marked and the counter counts it once, however
 * often it comes. The second proposal: the first with an unknown odd record before its signature (messages.md
 * 4.2, skipped by readers), signed again by the host (world.h's w_pad). */
static void test_sv_evidence_once(void)
{
    harness_t h;
    static uint8_t prop[GZ_SIGN_MAX_PROPOSAL], other[GZ_SIGN_MAX_PROPOSAL + 64];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    long pi = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(pi >= 0 && h.q[pi].len <= sizeof prop);
    if (pi >= 0 && h.q[pi].len <= sizeof prop) {
        size_t n = h.q[pi].len;
        memcpy(prop, h.q[pi].b, n);
        h_deliver(&h, (size_t)pi, 0);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *r = h_newest(&h, 1);
        uint64_t ev0 = e->counters[GZ_SIGN_COUNT_EVIDENCE];
        CHECK(r && !r->evidence);
        h_inject(&h, 0, 1, prop, n);                                    /* the same bytes again: no evidence */
        CHECK(r && !r->evidence && e->counters[GZ_SIGN_COUNT_EVIDENCE] == ev0);
        size_t m = w_pad(prop, n, 8, 0, other);
        CHECK(m == n + 10 && memcmp(other, prop, 40) == 0);
        h_inject(&h, 0, 1, other, m);
        CHECK(r && r->evidence && e->counters[GZ_SIGN_COUNT_EVIDENCE] == ev0 + 1);   /* Kills core/signing/signing.c:1757 !(?=[a-z(])-> */
        h_inject(&h, 0, 1, other, m);                                   /* again: counted once */
        CHECK(e->counters[GZ_SIGN_COUNT_EVIDENCE] == ev0 + 1);          /* Kills core/signing/signing.c:1758 delete */
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE);
    }
    h_free(&h);
}

/* excused_before (review A of PR 52, H1): participant j's reason 3 was excused already in another round of the
 * same scope, held in full or kept compactly, under the same contribution key. Each case on its own, against
 * the host's round r: another round (or kept entry) of the scope with j's key excused: 1; with j's key in it
 * but another participant excused, or of another scope, or unused: 0. */
static void test_sv_excused_before(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_t *e = h.p[0].e;
    gz_sign_round_t *r = round_of(&h, 0), *o = NULL;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (e->rounds[i].state == GZ_SIGN_ROUND_FREE) { o = &e->rounds[i]; break; }
    CHECK(r && o && r->def.n_participants == 4 && gz_pset_empty(&r->excused));
    int k = -1;
    for (int i = 0; i < GZ_SIGN_MAX_KEPT; i++)
        if (!e->kept[i].used) { k = i; break; }
    CHECK(k >= 0);
    if (r && o && k >= 0) {
        gz_sign_kept_t *kp = &e->kept[k];
        CHECK(excused_before(e, r, 1) == 0);
        r->excused = gz_pset_one(1);                                     /* the round's own excusal is not one before */
        CHECK(excused_before(e, r, 1) == 0);                             /* Kills core/signing/signing.c:2652 \|\|->&& */
        gz_pset_clear(&r->excused);
        /* another round of the scope (Failed), participant 1 excused: 1; participant 2 excused instead: 0 */
        o->def = r->def; o->state = GZ_SIGN_ROUND_FAILED; o->id[0] = (uint8_t)(r->id[0] ^ 1);
        o->excused = gz_pset_one(1);
        CHECK(excused_before(e, r, 1) == 1);                             /* Kills core/signing/signing.c:2654 return 1;->return 0; */
        CHECK(excused_before(e, r, 2) == 0);                             /* Kills core/signing/signing.c:2654 &&->|| */
        o->def.outer_digest[0] ^= 1;                                     /* another scope */
        CHECK(excused_before(e, r, 1) == 0);
        memset(o, 0, sizeof *o);
        /* a kept entry of the scope, participant 1 excused: 1; participant 2 excused instead: 0 */
        memset(kp, 0, sizeof *kp);
        kp->used = 1; kp->n_participants = r->def.n_participants;
        memcpy(kp->scope, r->def.outer_digest, 32);
        for (int q = 0; q < r->def.n_participants; q++) memcpy(kp->ckeys[q], r->def.participants[q].contribution_key, 33);
        kp->excused = gz_pset_one(1);
        CHECK(excused_before(e, r, 1) == 1);                             /* Kills core/signing/signing.c:2658 !(?=[a-z(])-> */ /* Kills core/signing/signing.c:2660 return 1;->return 0; */
        CHECK(excused_before(e, r, 2) == 0);                             /* Kills core/signing/signing.c:2660 &&->|| */
        kp->scope[0] ^= 1;                                               /* another scope */
        CHECK(excused_before(e, r, 1) == 0);                             /* Kills core/signing/signing.c:2658 \|\|->&& */
        kp->scope[0] ^= 1;
        kp->used = 0;                                                    /* unused */
        CHECK(excused_before(e, r, 1) == 0);
        memset(kp, 0, sizeof *kp);
    }
    h_free(&h);
}

/* A new exposure entry carries nothing of the one that held its place before: drop_exposure clears the place
 * it empties. Entries A and B (B marked to save its round_ended at the resume, as gz_sign_drop_scope marks one);
 * A is dropped, so B moves into A's place; C then takes B's old place, unmarked, with its own fields. */
static void test_sv_exposure_place(void)
{
    harness_t h;
    uint8_t txid[32], dig[32], a[32], b[32], c[32];
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(txid, 0x31, 32); memset(dig, 0x32, 32); memset(a, 0xa1, 32); memset(b, 0xb2, 32); memset(c, 0xc3, 32);
    size_t n0 = e->n_exposures;
    CHECK(add_exposure(e, txid, 1, dig, a, NULL, 0, GZ_SIGN_PURPOSE_CREATION));
    CHECK(add_exposure(e, txid, 2, dig, b, NULL, 0, GZ_SIGN_PURPOSE_CREATION) && e->n_exposures == n0 + 2);
    gz_sign_exposed_t *xb = exposed_of(e, b);
    CHECK(xb != NULL);
    if (xb) { xb->save_abandoned = 1; xb->state = GZ_SIGN_ROUND_ABANDONED; }
    drop_exposure(e, a);
    xb = exposed_of(e, b);
    CHECK(e->n_exposures == n0 + 1 && xb == &e->exposed[n0] && xb->save_abandoned == 1);
    CHECK(add_exposure(e, txid, 3, dig, c, NULL, 0, GZ_SIGN_PURPOSE_CREATION) && e->n_exposures == n0 + 2);
    gz_sign_exposed_t *xc = exposed_of(e, c);
    CHECK(xc == &e->exposed[n0 + 1] && xc->save_abandoned == 0 && xc->state == GZ_SIGN_ROUND_FREE);   /* Kills core/signing/signing.c:771 delete */
    CHECK(e->exposures[n0 + 1].funding.vout == 3 && memcmp(e->exposures[n0 + 1].tree_digest, dig, 32) == 0);
    h_free(&h);
}

/* An error leaves the action list exactly as it was: a member's start that must answer a round restarted in
 * its nonce step (an abort, RULE:RESTART_ANSWERS_ABORT) into a list with no room; the host's member_left
 * that fails the round into the same. */
static void test_sv_error_keeps_list(void)
{
    harness_t h;
    gz_action_list_t list;
    int more = 1;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    CHECK(round_of(&h, 1) && round_of(&h, 1)->state == GZ_SIGN_ROUND_ACTIVE);
    /* the host: member 1 still owes its partial signatures (its nonces are still queued) */
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE);
    if (hr) {
        sv_small_list(&list);
        CHECK(gz_sign_member_left(h.p[0].e, hr->def.outer_digest, hr->def.participants[1].contribution_key, &list) == GZ_ERR_NO_SPACE);
        CHECK(list.count == 1 && list.used == sv_used && h.p[0].e->failed);       /* Kills core/signing/signing.c:3689 delete */
    }
    /* the member, rebuilt from its journal */
    gz_sign_wipe(h.p[1].e);
    h_build(&h, 1);
    gz_storage_reader_t rd = {h_next, h_rewind, &h.p[1], h.p[1].incarnation, 0, {NULL, 0}};
    sv_small_list(&list);
    CHECK(gz_sign_start(h.p[1].e, &rd, &list, &more) == GZ_ERR_NO_SPACE);
    CHECK(list.count == 1 && list.used == sv_used && more == 0);                  /* Kills core/signing/signing.c:3374 delete */
    h_free(&h);
}

/* check_def's counts and keys, each refused before this party's position is set (scratch.me untouched), for
 * the reason the definition carries (INVALID_ROUND, never NOT_MY_KEY); a contribution key that is another
 * participant's factory key; a spent script of another witness version or length, with the funding's made
 * to agree. A real round's definition is the control. */
static void test_sv_definition(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && r->def.n_participants == 4 && r->def.items[0].n_signers == 4);   /* item 0 the root, as in test_definition_lines */
    if (r && r->def.n_participants == 4 && r->def.items[0].n_signers == 4) {
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
#define SV_DEF(why, me_after) do { memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE; \
        CHECK(check_def(e, &d, &scratch) == (why) && scratch.me == (me_after)); } while (0)
        d = r->def; SV_DEF(GZ_SIGN_WHY_NONE, 0);                                       /* the control */
        d = r->def; d.n_participants = 1; SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0xEE);     /* Kills core/signing/signing.c:453 \|\|->&& */
        d = r->def; d.n_participants = 0; SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0xEE);
        d = r->def; d.n_tiers = 0; SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0xEE);            /* Kills core/signing/signing.c:454 \|\|->&& */
        d = r->def; d.n_tiers = GZ_SIGN_MAX_TIERS + 1; SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0xEE);
        /* participant 2's contribution key is participant 1's factory key: one key, two roles */
        d = r->def; memcpy(d.participants[2].contribution_key, d.participants[1].factory_key, 33);
        SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0xEE);                                       /* Kills core/signing/signing.c:465 \+ 1\b->- 1 */
        /* the root's spent script and the funding's, both of witness version 2 (0x52) or with a push of 33 */
        d = r->def; d.items[0].spent_script[0] = 0x52; d.funding_script[0] = 0x52;
        SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0);                                          /* Kills core/signing/signing.c:515 \|\|->&& */
        d = r->def; d.items[0].spent_script[1] = 0x21; d.funding_script[1] = 0x21;
        SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0);
#undef SV_DEF
        drop_keys(e);
    }
    wipe_secrets(h.p[0].e, &scratch);
    h_free(&h);
}

/* The tick is needed by a member holding only a round that left memory Unfinished (its unfinished deadline
 * runs on the tick), not by one holding only a settled entry (signing.c, needs_tick). */
static void test_sv_needs_tick(void)
{
    harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(e->n_exposures == 0 && needs_tick(e) == 0);
    e->n_exposures = 1;
    memset(&e->exposed[0], 0, sizeof e->exposed[0]);
    e->exposed[0].round_id[0] = 9;
    e->exposed[0].state = GZ_SIGN_ROUND_UNFINISHED;
    CHECK(needs_tick(e) == 1);                                    /* Kills core/signing/signing.c:214 return 1;->return 0; */
    e->exposed[0].state = GZ_SIGN_ROUND_LIVE;
    CHECK(needs_tick(e) == 0);                                    /* Kills core/signing/signing.c:214 ==->!= */
    memset(&e->exposed[0], 0, sizeof e->exposed[0]);
    e->n_exposures = 0;
    h_free(&h);
}

/* evicted: the entry of exactly this round, and only once it has left memory (Free: held in a slot). */
static void test_sv_evicted(void)
{
    harness_t h;
    uint8_t a[32] = {1}, b[32] = {2};
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    e->n_exposures = 2;
    memset(e->exposed, 0, 2 * sizeof e->exposed[0]);
    memcpy(e->exposed[0].round_id, a, 32); e->exposed[0].state = GZ_SIGN_ROUND_UNFINISHED;
    memcpy(e->exposed[1].round_id, b, 32); e->exposed[1].state = GZ_SIGN_ROUND_FREE;
    CHECK(evicted(e, a) == &e->exposed[0]);
    CHECK(evicted(e, b) == NULL);                                  /* Kills core/signing/signing.c:778 &&->|| */
    e->exposed[1].state = GZ_SIGN_ROUND_LIVE;
    CHECK(evicted(e, b) == &e->exposed[1]);
    memset(e->exposed, 0, 2 * sizeof e->exposed[0]);
    e->n_exposures = 0;
    h_free(&h);
}

/* skip_empty_tiers (7.6: a result names only the recipient's items): from tier t, each tier with nothing of
 * this party's is done for it; the first tier with an item of its is returned, or the last tier. A watchdog
 * stops a run that never leaves a tier. */
static void test_sv_skip_empty_tiers(void)
{
    static gz_sign_round_t r;
    memset(&r, 0, sizeof r);
    r.def.n_tiers = 3; r.def.n_items = 2; r.def.n_participants = 3;
    r.def.items[0].tier = 0; r.def.items[0].n_signers = 2; r.def.items[0].signers[0] = 0; r.def.items[0].signers[1] = 2;
    r.def.items[1].tier = 2; r.def.items[1].n_signers = 2; r.def.items[1].signers[0] = 0; r.def.items[1].signers[1] = 1;
#if defined(__unix__)
    alarm(60);
#endif
    r.me = 1;                                                      /* nothing in tiers 0 and 1, an item in 2 */
    CHECK(skip_empty_tiers(&r, 0) == 2);                           /* Kills core/signing/signing.c:1555 ==->!= ; :1556 delete */
    CHECK(r.tier_state[0] == GZ_SIGN_TIER_DONE && r.tier_state[1] == GZ_SIGN_TIER_DONE);   /* Kills core/signing/signing.c:1554 delete */
    CHECK(r.tier_state[2] == 0);
    memset(r.tier_state, 0, sizeof r.tier_state);
    r.me = 2;                                                      /* an item in tier 0 only: from tier 1, the last */
    CHECK(skip_empty_tiers(&r, 1) == 2);                           /* Kills core/signing/signing.c:1555 \+ 1\b->- 1 */
    CHECK(r.tier_state[1] == GZ_SIGN_TIER_DONE && r.tier_state[2] == GZ_SIGN_TIER_DONE && r.tier_state[0] == 0);
    CHECK(skip_empty_tiers(&r, 0) == 0);
#if defined(__unix__)
    alarm(0);
#endif
}

static void test_wb_survivors(void)
{
    test_sv_holds_scope();
    test_sv_arguments();
    test_sv_nonce_needs_keys();
    test_sv_signed_envelope();
    test_sv_supersede_other_tree();
    test_sv_nonces_due_one_tick();
    test_sv_build_inputs();
    test_sv_round_id_spent();
    test_sv_evidence_once();
    test_sv_excused_before();
    test_sv_exposure_place();
    test_sv_error_keeps_list();
    test_sv_definition();
    test_sv_needs_tick();
    test_sv_evicted();
    test_sv_skip_empty_tiers();
}

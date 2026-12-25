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
    /* A member holding only an exposure entry of `scope` (its round left memory Unfinished): the entry says a
     * partial signature may be out for the scope, but the engine does not hold the scope, as the header says
     * (no slot holds a round of it, and the engine answers only the rounds it holds: D-sigsurv-5). */
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(scope, 0x5a, 32);
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) CHECK(e->rounds[i].state == GZ_SIGN_ROUND_FREE);
    e->n_exposures = 1;
    memset(&e->exposed[0], 0, sizeof e->exposed[0]);
    e->exposed[0].round_id[0] = 7;
    e->exposed[0].state = GZ_SIGN_ROUND_UNFINISHED;
    memcpy(e->exposed[0].scope, scope, 32); e->exposed[0].has_scope = 1;
    CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_THIS);
    CHECK(gz_sign_holds_scope(e, scope) == 0);
    memset(&e->exposed[0], 0, sizeof e->exposed[0]);
    e->n_exposures = 0;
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
    memset(e->unresolved, 0xEE, sizeof e->unresolved);              /* stale bytes: each outpoint listed is written whole */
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
    CHECK(sv_in.n_unresolved == 1 && memcmp(sv_in.unresolved0.txid, a_txid, 32) == 0 && sv_in.unresolved0.vout == a_vout);   /* Kills core/signing/signing.c:1157 delete */ /* Kills core/signing/signing.c:938 delete */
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
        /* a tier with no item: the items end before the last tier (each item's tier is checked in order) */
        d = r->def; d.n_tiers = (uint8_t)(r->def.n_tiers + 1);
        SV_DEF(GZ_SIGN_WHY_INVALID_ROUND, 0);                                          /* Kills core/signing/signing.c:542 \|\|->&& */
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
    CHECK(needs_tick(e) == 1);                                    /* Kills core/signing/signing.c:214 return 1;->return 0; */ /* Kills core/signing/signing.c:213 !(?=[a-z(])-> */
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

/* The engine holds no secret key between calls (P4.3 item 5; RULE:WIPE_KEYS), also between the load's calls,
 * which the composite makes one record at a time (core/node/composite.c): after each gz_sign_load the key area
 * is wiped (gz_sign_start's resume wipes it at its end, so only a load call by call shows it). Both for a
 * saved round taken up, its key current, and for one refused as an earlier epoch's (the key hook now gives
 * another key under the scope). */
static int sv_keys_clear(const gz_sign_t *e)
{
    return e->keys_held == 0 && all_zero(&e->work_ckp, sizeof e->work_ckp) && all_zero(&e->work_fkp, sizeof e->work_fkp) &&
           all_zero(e->work_sk, sizeof e->work_sk);
}
/* Party g's saved records, loaded one call at a time; the number of calls after which a key was held. */
static int sv_load_each(harness_t *h, uint32_t g, size_t *started)
{
    h_party_t *p = &h->p[g];
    int held = 0;
    *started = 0;
    CHECK(gz_sign_load_begin(p->e) == GZ_OK);
    for (size_t i = 0; i < p->n_recs; i++) {
        gz_record_t rec;
        gz_batch_id_t at = {1, p->recs[i].batch};
        if ((p->recs[i].type >> 16) != GZ_SIGN_REC_AREA) continue;
        rec.type = p->recs[i].type; rec.bytes.data = p->recs[i].b; rec.bytes.len = p->recs[i].len;
        CHECK(gz_sign_load(p->e, &rec, at) == GZ_OK);
        *started += rec.type == GZ_SIGN_REC_ROUND_STARTED;
        held += !sv_keys_clear(p->e);
    }
    return held;
}
static void test_sv_load_drops_keys(void)
{
    harness_t h;
    size_t started = 0;
    uint8_t id[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    for (int step = 0; h.nq && !h_newest(&h, 1) && step < 1000; step++) h_deliver(&h, 0, 0);   /* the proposal reaches the member */
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r != NULL);
    if (!r) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    /* its key current: the round is taken up again, and no key is left after any call */
    CHECK(sv_load_each(&h, 1, &started) == 0);                     /* Kills core/signing/signing.c:3148 delete */
    CHECK(started > 0 && h_find(&h, 1, id) != NULL);
    /* an earlier epoch's: the key hook gives member 1 another key now; refused, and no key left either */
    h.builder.epoch[1]++;
    CHECK(sv_load_each(&h, 1, &started) == 0);                     /* Kills core/signing/signing.c:3137 delete */
    CHECK(started > 0 && h_find(&h, 1, id) == NULL);
    h.builder.epoch[1]--;
    h_free(&h);
}

/* take_slot (review A, F3; RULE:EVICT_SETTLED_FIRST): with every slot running a round, a new round gets no
 * slot (refused busy, nothing pushed out); only a start takes one, the oldest running round's, handed back
 * cleared (Free), its signer round closed then (RULE:PORT_CLOSE_ON_WIPE: the signer forgets it and wipes its secret nonces); and a
 * host keeps (keep_round) only an evicted round that is Complete, Done or Failed, never a running one.
 * The signer port is a stand-in here: open is never called by take_slot; close counts. */
static uint32_t sv_closed[GZ_SIGN_MAX_ROUNDS + 1];
static size_t sv_n_closed;
static int sv_open(void *ctx, const gz_sign_round_t *r, uint32_t *handle) { (void)ctx; (void)r; (void)handle; return 0; }
static void sv_close(void *ctx, uint32_t handle) { (void)ctx; if (sv_n_closed <= GZ_SIGN_MAX_ROUNDS) sv_closed[sv_n_closed++] = handle; }
static int sv_kept_used(const gz_sign_t *e)
{
    int n = 0;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) n += e->kept[k].used;
    return n;
}
static void sv_fill_running(gz_sign_t *e)
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        gz_sign_round_t *r = &e->rounds[i];
        memset(r, 0, sizeof *r);
        r->state = GZ_SIGN_ROUND_ACTIVE;
        r->seq = (uint32_t)(GZ_SIGN_MAX_ROUNDS - i) + 10u;         /* the oldest in the last slot */
        r->id[0] = (uint8_t)(0x40 + i);
        r->sg_handle = 100u + (uint32_t)i;
    }
}
static void test_sv_take_slot(void)
{
    harness_t h;
    h_init(&h, 1);
    for (uint32_t g = 0; g < 2; g++) {
        gz_sign_t *e = h.p[g].e;
        gz_sign_signer_t saved = e->cfg.signer;
        e->cfg.signer.open = sv_open; e->cfg.signer.close = sv_close;
        sv_n_closed = 0;
        int kept0 = sv_kept_used(e);
        sv_fill_running(e);
        /* every slot runs a round: no slot, nothing evicted, no signer round closed */
        CHECK(take_slot(e, 0) == NULL);                            /* Kills core/signing/signing.c:823 delete */
        CHECK(sv_n_closed == 0);
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) CHECK(e->rounds[i].state == GZ_SIGN_ROUND_ACTIVE);
        /* a start: the oldest running round goes, its signer round closed, and a host does not keep it */
        gz_sign_round_t *got = take_slot(e, 1);
        CHECK(got == &e->rounds[GZ_SIGN_MAX_ROUNDS - 1] && got->state == GZ_SIGN_ROUND_FREE && got->sg_handle == 0);   /* Kills core/signing/signing.c:837 delete */
        CHECK(sv_n_closed == 1 && sv_closed[0] == 100u + GZ_SIGN_MAX_ROUNDS - 1);
        CHECK(sv_kept_used(e) == kept0);                           /* Kills core/signing/signing.c:835 ==->!= */
        /* a host's Failed round, the only one not running: it goes first, and is kept */
        if (g == 0) {
            sv_fill_running(e);
            e->rounds[2].state = GZ_SIGN_ROUND_FAILED;
            CHECK(take_slot(e, 0) == &e->rounds[2]);
            CHECK(sv_kept_used(e) == kept0 + 1);
        }
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) { e->rounds[i].sg_handle = 0; memset(&e->rounds[i], 0, sizeof e->rounds[i]); }
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) memset(&e->kept[k], 0, sizeof e->kept[k]);
        e->cfg.signer = saved;
    }
    h_free(&h);
}

/* RULE:D2_RESERVE_AT_R3 is design 2's alone: a round without a distribution (not design 2) asks no channel
 * index to be reserved, so a reserve hook that would refuse does not stop it: its partial signatures go out
 * and the round completes. */
static int sv_refuse_reserve(struct w_builder *b, uint32_t g, const gz_sign_round_t *r, gz_action_list_t *out)
{
    (void)b; (void)g; (void)r; (void)out;
    return 0;
}
static void test_sv_reserve_design2_only(void)
{
    harness_t h;
    h_init(&h, 1);
    h.builder.reserve_hook = sv_refuse_reserve;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *m = h_newest(&h, 1), *o = h_newest(&h, 0);
    CHECK(m != NULL && o != NULL);
    if (m && o) {
        CHECK(!m->def.design2 && m->ever_partial && m->why != GZ_SIGN_WHY_BUILD);   /* Kills core/signing/signing.c:1963 &&->|| */
        CHECK(m->state == GZ_SIGN_ROUND_COMPLETE && (o->state == GZ_SIGN_ROUND_COMPLETE || o->state == GZ_SIGN_ROUND_DONE));
    }
    CHECK(h.builder.reserve_calls[1] == 0 && h.builder.reserve_calls[0] == 0);
    h.builder.reserve_hook = NULL;
    h_free(&h);
}

/* early_nonces (P4.3 item 9): nonces for a later tier than the one under way are early only for a tier of the
 * round; a tier past the last is never early, so a nonces message naming it is ignored (counted a duplicate)
 * and fails nothing, though its sender has no item from the tier under way on. */
static void test_sv_early_nonces(void)
{
    static gz_sign_round_t r;
    memset(&r, 0, sizeof r);
    r.def.n_participants = 3; r.def.n_tiers = 2; r.def.n_items = 2;
    r.def.items[0].tier = 0; r.def.items[0].n_signers = 2; r.def.items[0].signers[0] = 0; r.def.items[0].signers[1] = 1;
    r.def.items[1].tier = 1; r.def.items[1].n_signers = 2; r.def.items[1].signers[0] = 0; r.def.items[1].signers[1] = 2;
    r.tier = 0; r.tier_state[0] = GZ_SIGN_TIER_NONCES;
    CHECK(early_nonces(&r, 2, 1) == 1);                            /* member 2: nothing in tier 0, its tier 1 is early */
    CHECK(early_nonces(&r, 1, 1) == 0);                            /* member 1 has an item in tier 0 */
    r.tier = 1; r.tier_state[0] = GZ_SIGN_TIER_DONE; r.tier_state[1] = GZ_SIGN_TIER_NONCES;
    CHECK(early_nonces(&r, 1, 2) == 0);                            /* Kills core/signing/signing.c:2525 (?<![<>=!-])<(?![<=])-><= */
    CHECK(early_nonces(&r, 1, 1) == 0);                            /* the tier under way is not early */
}

/* member_complete's gate (7.7, 9): round_complete is taken only by a round still running (Active) with every
 * tier's result held, and up to the size the round keeps (complete_msg, inclusive). A member whose round went
 * Unfinished after the last result (the host gave the attempt up) does not ack a round_complete coming later;
 * one of exactly GZ_SIGN_MAX_SMALL_MSG bytes, validly signed by the host, is acked. The real round_complete is
 * held back from the member; the long one is the host's own signature over padded records (an odd record the
 * reader skips). */
static void sv_hold(harness_t *h, uint8_t kind, uint8_t **held, size_t *held_len)
{
    *held = NULL; *held_len = 0;
    for (int step = 0; h->nq && step < 100000; step++) {
        if (h->q[0].to == 1 && h_kind_of(h->q[0].b, h->q[0].len) == kind && !*held) {
            *held = malloc(h->q[0].len);
            if (!*held) abort();
            memcpy(*held, h->q[0].b, h->q[0].len); *held_len = h->q[0].len;
            h_drop_msg(h, 0);
        } else h_deliver(h, 0, 0);
    }
}
static void test_sv_complete_gate(void)
{
    harness_t h;
    uint8_t *held, buf[2 * GZ_SIGN_MAX_SMALL_MSG], pad[GZ_SIGN_MAX_SMALL_MSG] = {0};
    size_t held_len, n = 0;
    for (int mode = 0; mode < 2; mode++) {
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        sv_hold(&h, GZ_SIGN_MSG_COMPLETE, &held, &held_len);
        const gz_sign_round_t *c = h_newest(&h, 1);
        CHECK(held != NULL && c != NULL);
        if (!held || !c) { free(held); h_free(&h); return; }
        gz_sign_round_t *r = &h.p[1].e->rounds[c - h.p[1].e->rounds];
        CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[0] == GZ_SIGN_TIER_DONE && r->tail_len == 0);
        size_t acks = h_count_kind(&h, 1, GZ_SIGN_MSG_ACK);
        if (mode == 0) {
            r->state = GZ_SIGN_ROUND_UNFINISHED;                   /* as the host's abort with the last result held leaves it */
            CHECK(h_inject(&h, 0, 1, held, held_len) == GZ_OK);
            CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED && r->tail_len == 0);   /* Kills core/signing/signing.c:2133 \|\|->&& */
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks);
        } else {
            gz_sign_t *host = h.p[0].e;
            for (size_t p = 0; p < sizeof pad && n != GZ_SIGN_MAX_SMALL_MSG; p++) {
                msg_t m;
                msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_COMPLETE, r->def.outer_digest);
                m.purpose = r->def.purpose;
                gz_rmsg_put(&m.w, 2, r->id, 32);
                gz_rmsg_put(&m.w, 9, pad, p);
                n = msg_end_signed(host, &m, 0);
            }
            CHECK(n == GZ_SIGN_MAX_SMALL_MSG && host->keys_held == 0);
            CHECK(h_inject(&h, 0, 1, buf, n) == GZ_OK);
            CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && r->tail_len > 0);   /* Kills core/signing/signing.c:2133 (?<![<>=-])>(?![>=])->>= */
            CHECK(r->complete_len == n && memcmp(r->complete_msg, buf, n) == 0);
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks + 1);
        }
        free(held);
        h_free(&h);
    }
}

/* check_def at the participant ceiling: a definition of GZ_SIGN_MAX_PARTICIPANTS participants (distinct valid
 * keys) whose item names a signer equal to the count, one past the last participant, is refused before that
 * signer is counted or its key read (RULE:DUPLICATE_SIGNERS' loop; a signer position must be a participant's).
 * Any read or count of position GZ_SIGN_MAX_PARTICIPANTS is past check_def's arrays, which ASan+UBSan report. */
static void test_sv_signer_ceiling(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && r->def.n_participants == 4);
    if (r && r->def.n_participants == 4) {
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
        d = r->def;
        for (uint32_t g = 4; g < GZ_SIGN_MAX_PARTICIPANTS; g++) {
            memcpy(d.participants[g].factory_key, w_keys(g)->f, 33);
            memcpy(d.participants[g].contribution_key, w_keys(g)->c, 33);
        }
        d.n_participants = GZ_SIGN_MAX_PARTICIPANTS;
        d.items[0].n_signers = 2; d.items[0].signers[0] = 0; d.items[0].signers[1] = (uint8_t)GZ_SIGN_MAX_PARTICIPANTS;
        memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE;
        /* under ASan+UBSan: */
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);   /* Kills core/signing/signing.c:498 >=->> */
        CHECK(scratch.me == 0);                                    /* the keys passed: refused at the item */
        /* an item of one signer more than the ceiling, every participant in order before it: refused before its
         * signer list is read past its array */
        d.items[0].n_signers = (uint8_t)(GZ_SIGN_MAX_SIGNERS + 1);
        for (int k = 0; k < GZ_SIGN_MAX_SIGNERS; k++) d.items[0].signers[k] = (uint8_t)k;
        memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE;
        /* under ASan+UBSan: */
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND && scratch.me == 0);   /* Kills core/signing/signing.c:496 \|\|->&& */
        drop_keys(e);
    }
    wipe_secrets(e, &scratch);
    h_free(&h);
}

/* At the ceilings (P4.3 item 8, keep_round; evicted): a host round of GZ_SIGN_MAX_PARTICIPANTS participants,
 * GZ_SIGN_MAX_TIERS tiers and GZ_SIGN_MAX_ITEMS items, the last item signed by every participant, kept when
 * every kept place is used: it takes the oldest place, and the entry holds this round's own facts only (its
 * keys, the tier of each item, its signers, the tiers done), nothing of the entry it replaced. A loop past any
 * of these counts leaves its array, which ASan+UBSan report. A member at GZ_SIGN_MAX_EXPOSURES entries
 * finds no evicted round among entries that are all held (Free). */
static void test_sv_ceilings(void)
{
    harness_t h;
    static gz_sign_round_t r;
    uint8_t id[32] = {0x77};
    h_init(&h, 1);
    gz_sign_t *e = h.p[0].e;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) {
        memset(&e->kept[k], 0, sizeof e->kept[k]);
        e->kept[k].used = 1; e->kept[k].seq = 100u + (uint32_t)k; e->kept[k].id[0] = (uint8_t)k;
    }
    gz_sign_kept_t *old = &e->kept[0];                             /* the oldest: its place is taken */
    old->tiers_done = 0x0f; old->answered = 5;
    gz_pset_add(&old->acked, 3); gz_pset_add(&old->excused, 2);
    for (unsigned j = 0; j < GZ_SIGN_MAX_PARTICIPANTS; j++) gz_pset_add(&old->item_signers[0], j);
    memset(old->item_tier, 3, sizeof old->item_tier);
    memset(&r, 0, sizeof r);
    r.state = GZ_SIGN_ROUND_DONE; r.seq = 999; r.id[0] = 0x99;
    r.def.n_participants = GZ_SIGN_MAX_PARTICIPANTS; r.def.n_tiers = GZ_SIGN_MAX_TIERS; r.def.n_items = GZ_SIGN_MAX_ITEMS;
    for (int j = 0; j < GZ_SIGN_MAX_PARTICIPANTS; j++) memset(r.def.participants[j].contribution_key, j + 1, 33);
    for (int t = 0; t + 1 < GZ_SIGN_MAX_TIERS; t++) r.tier_state[t] = GZ_SIGN_TIER_DONE;
    for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) {
        gz_sign_item_t *it = &r.def.items[i];
        it->tier = (uint8_t)(i * GZ_SIGN_MAX_TIERS / GZ_SIGN_MAX_ITEMS);
        it->n_signers = 2; it->signers[0] = 0; it->signers[1] = (uint8_t)(1 + i % (GZ_SIGN_MAX_PARTICIPANTS - 1));
        memset(r.final_sig[i], i & 0xff, 64);
    }
    gz_sign_item_t *last = &r.def.items[GZ_SIGN_MAX_ITEMS - 1];
    last->n_signers = GZ_SIGN_MAX_SIGNERS;
    for (int s = 0; s < GZ_SIGN_MAX_SIGNERS; s++) last->signers[s] = (uint8_t)s;
    /* under ASan+UBSan: */
    keep_round(e, &r);
    CHECK(old->used && old->seq == 999 && old->id[0] == 0x99);     /* Kills core/signing/signing.c:790 (?<![<>=!-])<(?![<=])-><= */
    CHECK(old->answered == 0 && !gz_pset_has(&old->acked, 3) && !gz_pset_has(&old->excused, 2));   /* Kills core/signing/signing.c:795 delete */
    CHECK(old->tiers_done == (1u << (GZ_SIGN_MAX_TIERS - 1)) - 1);   /* Kills core/signing/signing.c:803 (?<![<>=!-])<(?![<=])-><= */
    CHECK(old->n_participants == GZ_SIGN_MAX_PARTICIPANTS && old->ckeys[GZ_SIGN_MAX_PARTICIPANTS - 1][0] == GZ_SIGN_MAX_PARTICIPANTS);   /* Kills core/signing/signing.c:802 (?<![<>=!-])<(?![<=])-><= */
    int tiers_ok = 1;
    for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) tiers_ok &= old->item_tier[i] == r.def.items[i].tier;
    CHECK(tiers_ok && old->item_tier[0] == 0);                     /* Kills core/signing/signing.c:806 delete */
    CHECK(old->item_tier[GZ_SIGN_MAX_ITEMS - 1] == GZ_SIGN_MAX_TIERS - 1);   /* Kills core/signing/signing.c:805 (?<![<>=!-])<(?![<=])-><= */
    CHECK(gz_pset_has(&old->item_signers[0], 0) && gz_pset_has(&old->item_signers[0], 1) && !gz_pset_has(&old->item_signers[0], 2));
    CHECK(gz_pset_has(&old->item_signers[GZ_SIGN_MAX_ITEMS - 1], GZ_SIGN_MAX_SIGNERS - 1));   /* Kills core/signing/signing.c:807 (?<![<>=!-])<(?![<=])-><= */
    CHECK(memcmp(old->final_sig[GZ_SIGN_MAX_ITEMS - 1], r.final_sig[GZ_SIGN_MAX_ITEMS - 1], 64) == 0);
    for (int k = 1; k < GZ_SIGN_MAX_KEPT; k++) CHECK(e->kept[k].seq == 100u + (uint32_t)k);   /* the others stay */
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) memset(&e->kept[k], 0, sizeof e->kept[k]);
    /* a member at the exposure ceiling, every entry held */
    gz_sign_t *m = h.p[1].e;
    CHECK(m->n_exposures == 0);
    memset(m->exposed, 0, sizeof m->exposed);
    m->n_exposures = GZ_SIGN_MAX_EXPOSURES;
    CHECK(evicted(m, id) == NULL);                                 /* Kills core/signing/signing.c:777 (?<![<>=!-])<(?![<=])-><= */
    m->n_exposures = 0;
    /* the refused identifiers' exact list full (GZ_SIGN_MAX_KNOWN, all zero): an identifier not in it is not known
     * exactly, even one whose bytes are those just past the list (what a look one entry too far would compare) */
    memset(m->known, 0, sizeof m->known);
    m->n_known = GZ_SIGN_MAX_KNOWN;
    CHECK(known_exactly(m, id) == 0);
    {
        uint8_t past[32];
        CHECK(offsetof(gz_sign_t, known) + sizeof m->known + 32 <= sizeof *m);
        memcpy(past, (const uint8_t *)m + offsetof(gz_sign_t, known) + sizeof m->known, 32);
        CHECK(!all_zero(past, 32));                                /* so it is not in the list */
        CHECK(known_exactly(m, past) == 0);                        /* Kills core/signing/signing.c:660 (?<![<>=!-])<(?![<=])-><= */
    }
    m->n_known = 0;
    h_free(&h);
}

/* gz_sign_load_begin (signing.h): every round and refused identifier held in memory is dropped, so that a
 * start rebuilds exactly what the journal says: the work round, the refused identifiers and their filter,
 * the kept host rounds, the order counter, the attempt count, the load's waiting proposal and the resume's
 * place, and any key held (RULE:WIPE_KEYS: the key area is zero after it). */
static void test_sv_load_begin_resets(void)
{
    harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[0].e;
    uint8_t scope[32] = {5};
    e->pending.state = GZ_SIGN_ROUND_ACTIVE; e->pending.id[0] = 1;
    e->known[0][0] = 1; e->known_filter[0] = 1;
    e->kept[0].used = 1; e->kept[0].id[0] = 2;
    e->next_seq = 7; e->attempts = 3; e->load_have_prop = 1; e->load_prop_len = 5; e->resume_at = 2;
    CHECK(take_keys(e, scope, NULL, 0, GZ_SIGN_PURPOSE_CREATION) == 1 && e->keys_held != 0);
    CHECK(gz_sign_load_begin(e) == GZ_OK && e->failed);
    CHECK(all_zero(&e->pending, sizeof e->pending));               /* Kills core/signing/signing.c:3054 delete */
    CHECK(all_zero(e->known, sizeof e->known));                    /* Kills core/signing/signing.c:3055 delete */
    CHECK(all_zero(e->known_filter, sizeof e->known_filter));      /* Kills core/signing/signing.c:3056 delete */
    CHECK(all_zero(e->kept, sizeof e->kept));                      /* Kills core/signing/signing.c:3062 delete */
    CHECK(e->next_seq == 0);                                       /* Kills core/signing/signing.c:3063 delete */
    CHECK(e->attempts == 0);                                       /* Kills core/signing/signing.c:3064 delete */
    CHECK(e->load_have_prop == 0);                                 /* Kills core/signing/signing.c:3065 delete */
    CHECK(e->load_prop_len == 0);                                  /* Kills core/signing/signing.c:3066 delete */
    CHECK(e->resume_at == 0);                                      /* Kills core/signing/signing.c:3067 delete */
    CHECK(sv_keys_clear(e) && all_zero(e->work_ckey, 33));         /* Kills core/signing/signing.c:3068 delete */
    h_restart(&h, 0);
    h_free(&h);
}

/* member_result's size bound (7.6): a tier result up to the size the round keeps (result_msg, inclusive) is
 * taken. The host's real result is held back from the member; the same entries, padded with an odd record the
 * reader skips to exactly GZ_SIGN_MAX_LIST68_MSG bytes and signed by the host as it signs results
 * (deterministically), are verified and stored, and the round goes on to round_complete. */
static void test_sv_result_size(void)
{
    harness_t h;
    static gz_sign_msg_t rm;
    static uint8_t buf[2 * GZ_SIGN_MAX_LIST68_MSG], pad[GZ_SIGN_MAX_LIST68_MSG];
    uint8_t *held;
    size_t held_len, n = 0;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    sv_hold(&h, GZ_SIGN_MSG_RESULT, &held, &held_len);
    const gz_sign_round_t *c = h_newest(&h, 1);
    CHECK(held != NULL && c != NULL);
    if (held && c && gz_sign_decode(held, held_len, &rm) && rm.n > 0) {
        gz_sign_round_t *r = &h.p[1].e->rounds[c - h.p[1].e->rounds];
        CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[0] == GZ_SIGN_TIER_SIGNED);
        gz_sign_t *host = h.p[0].e;
        uint8_t tier = 0;
        for (size_t p = 0; p < sizeof pad && n != GZ_SIGN_MAX_LIST68_MSG; p++) {
            msg_t m;
            msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_RESULT, r->def.outer_digest);
            m.purpose = r->def.purpose;
            gz_rmsg_put(&m.w, 2, r->id, 32);
            gz_rmsg_put(&m.w, 4, &tier, 1);
            gz_rmsg_put(&m.w, 6, rm.entry[0], 68u * rm.n);
            gz_rmsg_put(&m.w, 9, pad, p);
            n = msg_end_signed(host, &m, 1);
        }
        CHECK(n == GZ_SIGN_MAX_LIST68_MSG && n == sizeof r->result_msg[0] && host->keys_held == 0);
        CHECK(h_inject(&h, 0, 1, buf, n) == GZ_OK);
        CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[0] == GZ_SIGN_TIER_DONE);   /* Kills core/signing/signing.c:2058 (?<![<>=-])>(?![>=])->>= */
        CHECK(r->result_len[0] == n && memcmp(r->result_msg[0], buf, n) == 0);
    } else CHECK(0);
    free(held);
    h_free(&h);
}

/* The member's ack and a result in the nonce step (7.6 to 7.8):
 * (a) the ack is signed by the round's own contribution key only: when the key hook gives member 1 another key
 *     under the scope by the time the ack is signed (changed here inside the may_ack hook, after the message
 *     passed the link checks), round_complete gets no ack and the round waits, as with no key
 *     (RULE:KEYS_SAME_CONTRIBUTION_SIGN through the ack's expected key);
 * (b) a depth the may_ack hook gives that no tree has (GZ_TREE_MAX_DEPTH) is saved as no depth, so what
 *     follows the factory fails closed (RULE:ACK_DEPTH_SAVED);
 * (c) a member in its nonce step resends its nonces only when the host asks again from a later tier; a result
 *     for the tier it is in answers nothing. */
static uint8_t sv_depth;
static uint32_t *sv_bump;   /* an epoch the hook moves on, or NULL */
static int sv_may_ack(void *ctx, const gz_sign_round_t *r, uint32_t *ack_tip, uint8_t *depth)
{
    (void)ctx; (void)r;
    *ack_tip = 0; *depth = sv_depth;
    if (sv_bump) (*sv_bump)++;
    return 1;
}
static void test_sv_ack_checks(void)
{
    harness_t h;
    uint8_t *held, buf[GZ_SIGN_MAX_SMALL_MSG + 200], zero68[68] = {0};
    size_t held_len;
    for (int mode = 0; mode < 2; mode++) {
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        sv_hold(&h, GZ_SIGN_MSG_COMPLETE, &held, &held_len);
        const gz_sign_round_t *c = h_newest(&h, 1);
        CHECK(held != NULL && c != NULL);
        if (!held || !c) { free(held); h_free(&h); return; }
        gz_sign_round_t *r = &h.p[1].e->rounds[c - h.p[1].e->rounds];
        size_t acks = h_count_kind(&h, 1, GZ_SIGN_MSG_ACK);
        if (mode == 0) {
            /* the may_ack hook says yes, so that only the key decides */
            int (*saved)(void *, const gz_sign_round_t *, uint32_t *, uint8_t *) = h.p[1].e->cfg.may_ack;
            h.p[1].e->cfg.may_ack = sv_may_ack;
            sv_depth = 1;
            uint64_t ign = h.p[1].e->counters[GZ_SIGN_COUNT_IGNORED];
            sv_bump = &h.builder.epoch[1];
            CHECK(h_inject(&h, 0, 1, held, held_len) == GZ_OK);
            sv_bump = NULL;
            CHECK(h.builder.epoch[1] == 1);                                 /* the hook ran: the message reached the ack */
            CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->tail_len == 0);   /* Kills core/signing/signing.c:2179 delete */
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks && h.p[1].e->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);
            h.builder.epoch[1] = 0;
            /* the control: the round's own key again, and the same round_complete is acked */
            CHECK(h_inject(&h, 0, 1, held, held_len) == GZ_OK);
            CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks + 1);
            h.p[1].e->cfg.may_ack = saved;
        } else {
            int (*saved)(void *, const gz_sign_round_t *, uint32_t *, uint8_t *) = h.p[1].e->cfg.may_ack;
            h.p[1].e->cfg.may_ack = sv_may_ack;
            sv_depth = GZ_TREE_MAX_DEPTH;
            CHECK(h_inject(&h, 0, 1, held, held_len) == GZ_OK);
            CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks + 1);
            CHECK(r->has_ack_depth == 0 && r->ack_depth == 0);     /* Kills core/signing/signing.c:2190 (?<![<>=!-])<(?![<=])-><= */
            h.p[1].e->cfg.may_ack = saved;
        }
        free(held);
        h_free(&h);
    }
    /* (c) */
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    const gz_sign_round_t *c = h_newest(&h, 1);
    CHECK(c && c->state == GZ_SIGN_ROUND_ACTIVE && c->tier_state[0] == GZ_SIGN_TIER_NONCES && c->nonces_len > 0);
    if (c) {
        msg_t m;
        uint8_t tier = 0;
        size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
        msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_RESULT, c->def.outer_digest);
        gz_rmsg_put(&m.w, 2, c->id, 32);
        gz_rmsg_put(&m.w, 4, &tier, 1);
        gz_rmsg_put(&m.w, 6, zero68, 68);
        size_t n = msg_end_signed(h.p[0].e, &m, 1);
        CHECK(n > 0 && h_inject(&h, 0, 1, buf, n) == GZ_OK);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces);   /* Kills core/signing/signing.c:2049 &&->|| */
        CHECK(c->state == GZ_SIGN_ROUND_ACTIVE && c->tier_state[0] == GZ_SIGN_TIER_NONCES);
    }
    h_free(&h);
}

/* S6, the same length: other proposal bytes of exactly the saved proposal's length, validly signed by the host
 * under the saved identifier, are evidence too (the saved proposal here carries an odd padding record; the
 * other differs in one padding byte and is signed again). */
static void test_sv_evidence_same_len(void)
{
    harness_t h;
    static uint8_t other[GZ_SIGN_MAX_PROPOSAL + 64], other2[GZ_SIGN_MAX_PROPOSAL + 64];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long pi = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(pi >= 0 && h.q[pi].len + 10 <= sizeof other);
    if (pi >= 0 && h.q[pi].len + 10 <= sizeof other) {
        size_t m = w_pad(h.q[pi].b, h.q[pi].len, 8, 0, other);
        uint8_t *b = malloc(m);
        if (!b) abort();
        memcpy(b, other, m);
        free(h.q[pi].b); h.q[pi].b = b; h.q[pi].len = m;
        h_deliver(&h, (size_t)pi, 0);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *r = h_newest(&h, 1);
        CHECK(r && r->proposal_len == m && !r->evidence);
        uint64_t ev0 = e->counters[GZ_SIGN_COUNT_EVIDENCE];
        memcpy(other2, other, m);
        other2[m - 67] ^= 1;                                       /* the last padding byte, before the signature */
        w_resign(other2, m, 0);
        h_inject(&h, 0, 1, other2, m);
        CHECK(r && r->evidence && e->counters[GZ_SIGN_COUNT_EVIDENCE] == ev0 + 1);   /* Kills core/signing/signing.c:1756 \|\|->&& */
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->proposal_len == m && memcmp(r->proposal, other, m) == 0);
    }
    h_free(&h);
}

/* messages.md 7.9, the acked case: a host's round_abort to a member that acked (Complete) is saved with the
 * round (round_completed again, the abort in it) and the lobby hears Retry, for an abort up to
 * GZ_SIGN_MAX_SMALL_MSG bytes, inclusive (the record keeps it whole). One of exactly that size, its detail
 * text making up the length, signed by the host, is taken. */
static void test_sv_gave_up_size(void)
{
    harness_t h;
    uint8_t buf[2 * GZ_SIGN_MAX_SMALL_MSG], detail[256], reason[2] = {0, 4};
    size_t n = 0;
    memset(detail, 'a', sizeof detail);
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *c = h_newest(&h, 1);
    CHECK(c && c->state == GZ_SIGN_ROUND_COMPLETE && !c->host_gave_up);
    if (c) {
        for (size_t p = 1; p <= sizeof detail && n != GZ_SIGN_MAX_SMALL_MSG; p++) {
            msg_t m;
            msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_ABORT, c->def.outer_digest);
            m.purpose = c->def.purpose;
            gz_rmsg_put(&m.w, 2, c->id, 32);
            gz_rmsg_put(&m.w, 4, reason, 2);
            gz_rmsg_put(&m.w, 7, detail, p);
            n = msg_end_signed(h.p[0].e, &m, 1);
        }
        CHECK(n == GZ_SIGN_MAX_SMALL_MSG);
        size_t saved = h.p[1].n_recs;
        CHECK(h_inject(&h, 0, 1, buf, n) == GZ_OK);
        CHECK(c->host_gave_up == 1 && c->state == GZ_SIGN_ROUND_COMPLETE);   /* Kills core/signing/signing.c:2290 <=->< */
        CHECK(h.p[1].n_recs == saved + 1 && h.p[1].recs[saved].type == GZ_SIGN_REC_ROUND_COMPLETED);
    }
    h_free(&h);
}

/* Loops over the items and the exposures at their ceilings, so that one entry too many leaves the array (the
 * entry past the count is zero and changes no outcome; only ASan+UBSan see the read, D-sigsurv-8):
 * (a) round_all_nonces for participant 1 of a round of GZ_SIGN_MAX_ITEMS items, only item 0 in the tier asked,
 *     the bytes past the item array made to look like another item of it: the same bytes as for the round of
 *     item 0 alone (a count one too far is seen in Release, a write one too far under ASan+UBSan);
 * (b) the C7 check again before the partials (signing-round.md 6 step 5) with the exposure table full, one of
 *     its entries this round's own (so there is room): the member still sends its partials;
 * (c) a member's round_all_nonces naming the tier past the last (white-box, a stand-in round). */
static void test_sv_loops_at_ceilings(void)
{
    static gz_sign_round_t r;
    static uint8_t one[GZ_SIGN_MAX_SMALL_MSG + 512];
    memset(&r, 0, sizeof r);
    for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) r.def.items[i].tier = 1;
    r.def.items[0].tier = 0; r.def.items[0].n_signers = 2; r.def.items[0].signers[1] = 1;
    memset(r.nonce[0], 0x11, 66); memset(r.nonce[1], 0x22, 66);
    /* The bytes just past the item array (the start of the transaction pool) made to read as an item of the
     * tier with participant 1 among its signers: a loop one item too far takes it in. */
    {
        gz_sign_item_t past;
        size_t at = offsetof(gz_sign_round_t, def) + offsetof(gz_sign_def_t, items) + sizeof r.def.items;
        CHECK(at + sizeof past <= offsetof(gz_sign_round_t, def) + offsetof(gz_sign_def_t, tree_digest));
        memset(&past, 0, sizeof past);
        past.n_signers = 2; past.signers[1] = 1;
        memcpy((uint8_t *)&r + at, &past, sizeof past);
    }
    r.def.n_items = 1;
    size_t n1 = build_all_nonces(&r, 0, 1, one, sizeof one);
    CHECK(n1 > 0);
    uint8_t *all = malloc(n1 ? n1 : 1);   /* exactly the message's size: a write past it is outside the block */
    if (!all) abort();
    r.def.n_items = GZ_SIGN_MAX_ITEMS;
    size_t n = build_all_nonces(&r, 0, 1, all, n1);
    CHECK(n == n1 && memcmp(one, all, n1) == 0);             /* Kills core/signing/signing.c:1429 (?<![<>=!-])<(?![<=])-><= */
    /* under ASan+UBSan: */
    CHECK(n == n1);                                          /* Kills core/signing/signing.c:1435 (?<![<>=!-])<(?![<=])-><= */
    free(all);
    /* (b) */
    harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    const gz_sign_round_t *c = h_newest(&h, 1);
    gz_sign_t *e = h.p[1].e;
    CHECK(c && c->state == GZ_SIGN_ROUND_ACTIVE && c->def.purpose == GZ_SIGN_PURPOSE_CREATION && e->n_exposures < GZ_SIGN_MAX_EXPOSURES);
    if (c && e->n_exposures < GZ_SIGN_MAX_EXPOSURES) {
        size_t partials = h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS);
        for (size_t k = e->n_exposures; k < GZ_SIGN_MAX_EXPOSURES - 1; k++) {   /* other outpoints, kept and not consulted */
            memset(&e->exposures[k], 0, sizeof e->exposures[k]); memset(&e->exposed[k], 0, sizeof e->exposed[k]);
            e->exposures[k].funding.txid[0] = 0xE7; wr32(e->exposures[k].funding.txid + 1, (uint32_t)k);
            e->exposures[k].tree_digest[0] = 0x7E;
            e->exposed[k].round_id[0] = 0xE7; wr32(e->exposed[k].round_id + 1, (uint32_t)k);
            e->exposed[k].state = GZ_SIGN_ROUND_LIVE; e->exposed[k].archived = 1; e->exposed[k].purpose = GZ_SIGN_PURPOSE_CREATION;
        }
        size_t k = GZ_SIGN_MAX_EXPOSURES - 1;                                      /* this round's own */
        memset(&e->exposures[k], 0, sizeof e->exposures[k]); memset(&e->exposed[k], 0, sizeof e->exposed[k]);
        memcpy(e->exposures[k].funding.txid, c->def.funding_txid, 32); e->exposures[k].funding.vout = c->def.funding_vout;
        memcpy(e->exposures[k].tree_digest, c->def.tree_digest, 32);
        memcpy(e->exposed[k].round_id, c->id, 32);
        e->exposed[k].state = GZ_SIGN_ROUND_FREE; e->exposed[k].purpose = GZ_SIGN_PURPOSE_CREATION;
        e->n_exposures = GZ_SIGN_MAX_EXPOSURES;
        deliver_until_sent(&h, 1, GZ_SIGN_MSG_PARTIALS);
        /* under ASan+UBSan: */
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == partials + 1 && c->state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:1932 (?<![<>=!-])<(?![<=])-><= */
        CHECK(e->n_exposures == GZ_SIGN_MAX_EXPOSURES && !e->exposures_lost);
        /* the table's other walks, full, for an identifier it does not hold: nothing found, nothing changed */
        static gz_sign_round_t other;
        uint8_t scope[32];
        memset(&other, 0, sizeof other); memset(other.id, 0x5A, 32); memset(scope, 0x5B, 32);
        other.state = GZ_SIGN_ROUND_COMPLETE; other.why = 7;
        gz_sign_exposed_t last = e->exposed[GZ_SIGN_MAX_EXPOSURES - 1];
        /* under ASan+UBSan: */
        CHECK(exposed_of(e, other.id) == NULL);                    /* Kills core/signing/signing.c:753 (?<![<>=!-])<(?![<=])-><= */
        /* under ASan+UBSan: */
        keep_exposed_state(e, &other);
        CHECK(memcmp(&e->exposed[GZ_SIGN_MAX_EXPOSURES - 1], &last, sizeof last) == 0);   /* Kills core/signing/signing.c:743 (?<![<>=!-])<(?![<=])-><= */
        exposure_meta(e, other.id, scope, 1);
        CHECK(memcmp(&e->exposed[GZ_SIGN_MAX_EXPOSURES - 1], &last, sizeof last) == 0);
        /* under ASan+UBSan: */
        CHECK(unresolved(e) == 1);                                 /* the round itself; Kills core/signing/signing.c:943 (?<![<>=!-])<(?![<=])-><= */
    }
    /* (c) round_all_nonces for the tier past the last of a round of GZ_SIGN_MAX_TIERS tiers: nothing is read,
     * nothing changes, nothing is counted */
    {
        static gz_sign_round_t q, before;
        uint8_t rec[8] = {0};
        gz_action_list_t out;
        gz_action_list_init(&out, sv_slots, 2, sv_bytes, sizeof sv_bytes);
        emit_t em = {&out, GZ_OK, e};
        gz_sign_msg_t m;
        memset(&q, 0, sizeof q); memset(&m, 0, sizeof m);
        q.def.n_tiers = GZ_SIGN_MAX_TIERS; q.state = GZ_SIGN_ROUND_ACTIVE; q.nonces_len = 1;
        memcpy(&before, &q, sizeof q);
        uint64_t rejected = e->counters[GZ_SIGN_COUNT_REJECTED];
        m.kind = GZ_SIGN_MSG_ALL_NONCES; m.records = rec; m.records_len = sizeof rec; m.tier = GZ_SIGN_MAX_TIERS; m.has_tier = 1;
        /* under ASan+UBSan: */
        member_all_nonces(e, &q, &m, &em);
        CHECK(memcmp(&q, &before, sizeof q) == 0 && e->counters[GZ_SIGN_COUNT_REJECTED] == rejected && em.st == GZ_OK);   /* Kills core/signing/signing.c:1876 >=->> */
    }
    e->n_exposures = 0;
    h_free(&h);
}

/* gz_sign_handle's dispatch (contract v2 node rules 1, 6; C11):
 * (a) a received message whose records are missing but given a length is refused (counted), never read;
 * (b) the reconnect step resends only the rounds held on the link that came up: another link's connection
 *     resends nothing, the host's resends the member's partials;
 * (c) an event of another kind (a timer of another module) whose bytes read as a chain tip past the funding
 *     deadline ends nothing; the real tip does, and the round's secrets go with it: its signer round is closed
 *     and its secret nonces wiped;
 * (d) an event of another kind (a timer of another module) whose bytes read as the host's link makes no
 *     reconnect step and is not the engine's tick. */
static void test_sv_handle_events(void)
{
    harness_t h;
    gz_event_t ev;
    h_init(&h, 1);
    h.builder.tip = 1000;
    gz_sign_t *e = h.p[1].e;
    e->cfg.funding_deadline_blocks = 36;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    /* (a) */
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    memcpy(ev.u.message.link.local.key, w_ckey(&h.builder, 1), 33);
    memcpy(ev.u.message.link.remote.key, w_ckey(&h.builder, 0), 33);
    ev.u.message.kind = GZ_SIGN_MSG_STATUS;
    ev.u.message.records.data = NULL; ev.u.message.records.len = 5;
    uint64_t rejected = e->counters[GZ_SIGN_COUNT_REJECTED];
    CHECK(h_event(&h, 1, &ev) == GZ_OK && e->counters[GZ_SIGN_COUNT_REJECTED] == rejected + 1);   /* Kills core/signing/signing.c:3571 \|\|->&& */
    /* (a') a message of exactly the largest size a received message may have (GZ_SIGN_MAX_MSG: a status padded
     * with odd records) is read, not refused; one byte more is refused */
    {
        static uint8_t big[GZ_SIGN_MAX_MSG + 64], pad[60000];
        uint8_t id[32];
        size_t n = 0;
        memset(id, 0x6C, 32);
        for (int more = 0; more < 2; more++) {
            size_t want = GZ_SIGN_MAX_MSG + (size_t)more;
            size_t room = want - GZ_RMSG_HEADER - 34, full = 0;
            while (room > sizeof pad + 16) { room -= sizeof pad + 4; full++; }   /* pad records of 60000 bytes; the rest in one */
            for (size_t last = room > 16 ? room - 16 : 0; last <= room && n != want; last++) {
                msg_t m;
                msg_begin(&m, big, sizeof big, GZ_SIGN_MSG_STATUS, id);
                gz_rmsg_put(&m.w, 2, id, 32);
                for (size_t k = 0; k < full; k++) gz_rmsg_put(&m.w, 9 + 2 * k, pad, sizeof pad);
                gz_rmsg_put(&m.w, 1001, pad, last);
                n = msg_end(&m);
            }
            gz_sign_msg_t dm;
            CHECK(n == want && gz_sign_decode(big, n, &dm) == 1 && dm.kind == GZ_SIGN_MSG_STATUS);
            rejected = e->counters[GZ_SIGN_COUNT_REJECTED];
            CHECK(h_inject(&h, 0, 1, big, n) == GZ_OK);
            if (!more) CHECK(e->counters[GZ_SIGN_COUNT_REJECTED] == rejected);       /* Kills core/signing/signing.c:3571 (?<![<>=-])>(?![>=])->>= */
            else CHECK(e->counters[GZ_SIGN_COUNT_REJECTED] == rejected + 1);
        }
    }
    /* (b) and (d), with the member's partials out (a round in its nonce step has nothing to resend) */
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_PARTIALS);
    size_t partials = h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS);
    CHECK(partials == 1);
    /* under ASan+UBSan: */
    CHECK(h_connect(&h, 1, 100) == GZ_OK);                           /* a link no round is held on */
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == partials);         /* Kills core/signing/signing.c:3601 &&->|| */
    memset(&ev, 0, sizeof ev);
    memcpy(ev.u.peer.link.local.key, w_ckey(&h.builder, 1), 33);
    memcpy(ev.u.peer.link.remote.key, w_ckey(&h.builder, 0), 33);
    ev.kind = GZ_EVENT_TIMER_FIRED;                                   /* not the engine's timer: its id is key bytes */
    CHECK(ev.u.timer.timer_id != 0x5347u);
    const gz_sign_round_t *held = h_newest(&h, 1);
    uint32_t ticks = held ? held->ticks : 0;
    CHECK(h_event(&h, 1, &ev) == GZ_OK);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == partials);
    CHECK(held && held->ticks == ticks);                              /* not the engine's tick; Kills core/signing/signing.c:3593 &&->|| */
    h_tick(&h, 1);
    CHECK(held && held->ticks == ticks + 1);                          /* the control: its own timer */
    CHECK(h_connect(&h, 1, 0) == GZ_OK);                             /* the control: the host's link */
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == partials + 1);
    /* (c) */
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->ack_tip == 1000);
    memset(&ev, 0, sizeof ev);
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP; ev.u.chain.height = 1100;
    ev.kind = GZ_EVENT_TIMER_FIRED;
    CHECK(ev.u.timer.timer_id != 0x5347u);
    CHECK(h_event(&h, 1, &ev) == GZ_OK);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);                   /* Kills core/signing/signing.c:3595 &&->|| */
    /* the control: the same bytes as a tip. The Complete round still has a signer round open (here a stand-in
     * signer's, with secret nonce bytes beside it): past the deadline both go (wipe_secrets) */
    gz_sign_signer_t saved_signer = e->cfg.signer;
    gz_sign_round_t *rw = r ? &e->rounds[r - e->rounds] : NULL;
    if (rw) { rw->sg_handle = 0x77; memset(rw->secnonce, 0x5E, sizeof rw->secnonce); }
    e->cfg.signer.open = sv_open; e->cfg.signer.close = sv_close;
    sv_n_closed = 0;
    ev.kind = GZ_EVENT_CHAIN;
    CHECK(h_event(&h, 1, &ev) == GZ_OK);
    CHECK(r && r->state == GZ_SIGN_ROUND_ABANDONED);
    CHECK(sv_n_closed == 1 && sv_closed[0] == 0x77 && rw && rw->sg_handle == 0);   /* Kills core/signing/signing.c:3488 delete */
    CHECK(rw && all_zero(rw->secnonce, sizeof rw->secnonce));
    e->cfg.signer = saved_signer;
    CHECK(h.errors == 0);
    h_free(&h);
}

/* Two small rules, white-box:
 * - the keep clock: the first reading takes the wall time only (the monotonic clock's value is a moment of
 *   its own, never a time); after it, the monotonic progress counts while the wall clock lags;
 * - H11's shared input: only the first n inputs of each side count, whatever lies past them. */
static uint64_t sv_mono_v, sv_wall_v;
static uint64_t sv_mono(void *ctx) { (void)ctx; return sv_mono_v; }
static uint64_t sv_wall(void *ctx) { (void)ctx; return sv_wall_v; }
static void test_sv_keep_clock_and_inputs(void)
{
    harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    gz_ports_t saved = e->ports;
    e->ports.clock.mono_ms = sv_mono; e->ports.clock.now_ms = sv_wall;
    e->keep_now = 0; e->keep_mono = 0; e->keep_mono_set = 0;
    sv_mono_v = 5000000; sv_wall_v = 1000;
    CHECK(keep_clock(e) == 1000);                                  /* Kills core/signing/signing.c:630 &&->|| */
    sv_mono_v += 500;                                              /* the wall clock stands still */
    CHECK(keep_clock(e) == 1500);                                  /* Kills core/signing/signing.c:632 delete */
    sv_wall_v = 9000;
    CHECK(keep_clock(e) == 9000);
    e->ports = saved;
    /* H11 */
    static gz_sign_round_t r;
    uint8_t fin[GZ_SIGN_FUND_INPUTS_KEPT][36];
    memset(&r, 0, sizeof r); memset(fin, 0, sizeof fin);
    memset(fin[0], 0x41, 36); memset(fin[1], 0x42, 36);           /* one input, and bytes past it */
    r.n_fin = 1; memset(r.fin[0], 0x42, 36);
    CHECK(shares_input((const uint8_t (*)[36])fin, 1, &r) == 0);   /* Kills core/signing/signing.c:978 (?<![<>=!-])<(?![<=])-><= */
    memset(r.fin[0], 0x43, 36); memset(r.fin[1], 0x41, 36);       /* the round's one input, and bytes past it */
    CHECK(shares_input((const uint8_t (*)[36])fin, 1, &r) == 0);   /* Kills core/signing/signing.c:979 (?<![<>=!-])<(?![<=])-><= */
    memset(r.fin[0], 0x41, 36);
    CHECK(shares_input((const uint8_t (*)[36])fin, 1, &r) == 1);   /* the control */
    h_free(&h);
}

/* Loops over the round slots one slot too far read the bytes just past the slot array (the host's kept
 * rounds, which a member never uses), not a slot: no sanitizer sees that read inside the engine. Those bytes
 * are made here to read as a round, so that a walk one slot too far changes what it finds:
 * - C10's unresolved outpoints list the held rounds only (933);
 * - H11 (another funding transaction of the same lobby while one is unresolved) looks at the held rounds only
 *   (1025), and at the exposure entries below the count only (1037: the place just past it, inside the array,
 *   made to read as an entry);
 * - a round's lobby and time are written to its exposure entries only (900). */
static gz_sign_round_t *sv_past_rounds(gz_sign_t *e, int *ok)
{
    /* the fields set below must lie inside the kept area */
    size_t base = offsetof(gz_sign_t, rounds) + sizeof e->rounds, end = offsetof(gz_sign_t, kept) + sizeof e->kept;
    size_t d = offsetof(gz_sign_round_t, def), top = 0;
    size_t ends[] = {offsetof(gz_sign_round_t, state) + 1, offsetof(gz_sign_round_t, ever_partial) + 1, offsetof(gz_sign_round_t, n_fin) + 1,
                     d + offsetof(gz_sign_def_t, funding_txid) + 32, d + offsetof(gz_sign_def_t, funding_vout) + 4,
                     d + offsetof(gz_sign_def_t, outer_digest) + 32, d + offsetof(gz_sign_def_t, purpose) + 1};
    for (size_t k = 0; k < sizeof ends / sizeof ends[0]; k++) if (ends[k] > top) top = ends[k];
    *ok = base == offsetof(gz_sign_t, kept) && base + top <= end && !e->cfg.host;
    return (gz_sign_round_t *)((uint8_t *)e + base);
}
static void test_sv_slots_one_too_far(void)
{
    harness_t h;
    int ok = 0;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);   /* member 1's partials out: one unresolved round */
    gz_sign_t *e = h.p[1].e;
    const gz_sign_round_t *a = h_newest(&h, 1);
    gz_sign_round_t *past = sv_past_rounds(e, &ok);
    CHECK(ok && a && a->ever_partial);
    if (ok && a) {
        static uint8_t saved[sizeof e->kept];
        memcpy(saved, e->kept, sizeof saved);
        CHECK(unresolved(e) == 1);
        /* the bytes past the slots read as a Complete round on another outpoint */
        past->state = GZ_SIGN_ROUND_COMPLETE; past->ever_partial = 1;
        memset(past->def.funding_txid, 0x9C, 32); past->def.funding_vout = 7;
        CHECK(unresolved(e) == 1);                                     /* Kills core/signing/signing.c:933 (?<![<>=!-])<(?![<=])-><= */
        /* ... and as a Complete round of a's lobby on another output of a's funding transaction, whose funding
         * shares no input with a: H11 would refuse a */
        memcpy(past->def.outer_digest, a->def.outer_digest, 32);
        memcpy(past->def.funding_txid, a->def.funding_txid, 32); past->def.funding_vout = a->def.funding_vout + 1;
        past->def.purpose = GZ_SIGN_PURPOSE_CREATION; past->n_fin = 0;
        CHECK(h11_refuses(e, a) == 0);                                 /* Kills core/signing/signing.c:1025 (?<![<>=!-])<(?![<=])-><= */
        {   /* the control: the same round in a slot is refused */
            static gz_sign_round_t keep;
            int k = (int)(a - e->rounds) == 0 ? 1 : 0;
            keep = e->rounds[k];
            e->rounds[k] = *past;
            CHECK(h11_refuses(e, a) == 1);
            e->rounds[k] = keep;
        }
        memcpy(e->kept, saved, sizeof saved);
        /* the same for the exposure table: the place just past its count made to read as an entry of a's lobby on
         * another output of a's funding transaction (only the first n_exposures places are entries) */
        size_t n = e->n_exposures;
        CHECK(n < GZ_SIGN_MAX_EXPOSURES && all_zero(&e->exposed[n], sizeof e->exposed[n]));
        if (n < GZ_SIGN_MAX_EXPOSURES) {
            gz_sign_exposed_t *x = &e->exposed[n];
            x->state = GZ_SIGN_ROUND_COMPLETE; x->has_scope = 1; memcpy(x->scope, a->def.outer_digest, 32);
            x->purpose = GZ_SIGN_PURPOSE_CREATION; memset(x->round_id, 0x9D, 32);
            memcpy(e->exposures[n].funding.txid, a->def.funding_txid, 32); e->exposures[n].funding.vout = a->def.funding_vout + 1;
            CHECK(h11_refuses(e, a) == 0);                             /* Kills core/signing/signing.c:1037 (?<![<>=!-])<(?![<=])-><= */
            e->n_exposures = n + 1;                                    /* the control: counted, it is refused */
            CHECK(h11_refuses(e, a) == 1);
            e->n_exposures = n;
            memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
            /* the round's lobby and first time are written to its entries only, not to a place past the count
             * holding its identifier */
            uint8_t scope[32];
            memset(scope, 0x3C, 32);
            memset(x->round_id, 0x9E, 32);
            exposure_meta(e, x->round_id, scope, 5);
            CHECK(x->has_scope == 0 && x->since_ms == 0 && all_zero(x->scope, 32));   /* Kills core/signing/signing.c:900 (?<![<>=!-])<(?![<=])-><= */
            memset(x, 0, sizeof *x);
        }
    }
    h_free(&h);
}

/* gz_sign_handle's last drop_keys (RULE:WIPE_KEYS: no key is held between calls), on every way out of it.
 * The ways out: (1) a missing argument and (2) a failed engine return before the call takes anything, and
 * no public call returns with a key held (the world's w_keys_wiped checks after every call), so nothing is
 * there to wipe; every other way passes the final drop_keys, then returns GZ_OK (3) or fails the engine (4),
 * fail_engine dropping the keys again. The inner operations drop their own keys too, so the final drop is
 * seen only with key material in the work area when the call begins: the real keys of the round's scope,
 * taken through the key hook as an operation takes them. Each event kind of (3): a message refused before
 * decoding, a member's and the host's real messages, another timer and the engine's own, a chain tip, a
 * chain event of another kind, a peer connected with no round on its link, an event kind the engine does
 * not take. */
static int sv_work_clear(const gz_sign_t *e)   /* sv_keys_clear, and the public halves and the port's mark */
{
    return sv_keys_clear(e) && !e->keys_port && all_zero(&e->work_fpk, sizeof e->work_fpk) && all_zero(e->work_fkey, 33) &&
           all_zero(e->work_ckey, 33);
}
static int sv_plant_keys(gz_sign_t *e, const gz_sign_round_t *r)
{
    return take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose) && e->keys_held == KEYS_BOTH &&
           !all_zero(&e->work_fkp, sizeof e->work_fkp) && !all_zero(&e->work_ckp, sizeof e->work_ckp) &&
           !all_zero(e->work_fkey, 33) && !all_zero(e->work_ckey, 33);
}
static gz_status_t sv_handle_planted(gz_sign_t *e, const gz_sign_round_t *r, const gz_event_t *ev)
{
    gz_action_list_t list;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(sv_plant_keys(e, r));
    return gz_sign_handle(e, ev, &list);
}
static void test_sv_handle_wipes(void)
{
    harness_t h;
    gz_event_t ev;
    gz_action_list_t small;
    gz_action_t slots[1];
    uint8_t bytes[16];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    gz_sign_t *e0 = h.p[0].e, *e1 = h.p[1].e;
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(r != NULL && sv_work_clear(e0) && sv_work_clear(e1));
    if (!r) { h_free(&h); return; }
    /* (1) */
    memset(&ev, 0, sizeof ev);
    gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
    CHECK(gz_sign_handle(e1, NULL, &small) == GZ_ERR_ARGUMENT && gz_sign_handle(NULL, &ev, &small) == GZ_ERR_ARGUMENT);
    CHECK(sv_work_clear(e1));
    /* (3) Kills core/signing/signing.c:3605 delete (each check below on its own) */
    memset(&ev, 0, sizeof ev);                                    /* a message refused before decoding */
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    memcpy(ev.u.message.link.local.key, w_ckey(&h.builder, 1), 33);
    memcpy(ev.u.message.link.remote.key, w_ckey(&h.builder, 0), 33);
    ev.u.message.kind = GZ_SIGN_MSG_STATUS;
    ev.u.message.records.data = NULL; ev.u.message.records.len = 5;
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    memset(&ev, 0, sizeof ev);                                    /* another timer */
    ev.kind = GZ_EVENT_TIMER_FIRED; ev.u.timer.timer_id = TIMER_ID + 1;
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    CHECK(sv_handle_planted(e0, r, &ev) == GZ_OK && sv_work_clear(e0));
    memset(&ev, 0, sizeof ev);                                    /* a chain tip; another chain event */
    ev.kind = GZ_EVENT_CHAIN; ev.u.chain.kind = GZ_CHAIN_NEW_TIP; ev.u.chain.height = 900;
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    CHECK(sv_handle_planted(e0, r, &ev) == GZ_OK && sv_work_clear(e0));
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    memset(&ev, 0, sizeof ev);                                    /* a peer with no round on its link */
    ev.kind = GZ_EVENT_PEER_CONNECTED;
    memcpy(ev.u.peer.link.local.key, w_ckey(&h.builder, 1), 33);
    memset(ev.u.peer.link.remote.key, 0x02, 33);
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    memset(&ev, 0, sizeof ev);                                    /* a kind the engine does not take */
    ev.kind = GZ_EVENT_STORAGE_CONFIRMED;
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    ev.kind = GZ_EVENT_PEER_DISCONNECTED;
    CHECK(sv_handle_planted(e0, r, &ev) == GZ_OK && sv_work_clear(e0));
    /* the member's proposal, its round_start, the host's nonces and partials, then the engine's own timer:
     * each real message through h_event (w_keys_wiped after each), and the keys planted before the next */
    for (int step = 0; step < 64 && h.nq > 0; step++) {
        CHECK(sv_plant_keys(h.p[h.q[0].to].e, r));
        CHECK(h_deliver(&h, 0, 0) == GZ_OK);
        CHECK(sv_work_clear(e0) && sv_work_clear(e1));
    }
    const gz_sign_round_t *m = h_newest(&h, 1);
    CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && h.errors == 0);   /* the round still completes */
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED; ev.u.timer.timer_id = TIMER_ID;
    CHECK(sv_handle_planted(e1, r, &ev) == GZ_OK && sv_work_clear(e1));
    CHECK(sv_handle_planted(e0, r, &ev) == GZ_OK && sv_work_clear(e0));
    h_free(&h);
    /* (4) the member's proposal, its actions not fitting: the engine fails, the keys are gone */
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    e1 = h.p[1].e; r = h_newest(&h, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(r && k >= 0);
    if (r && k >= 0) {
        CHECK(w_msg_event(&h.builder, 0, 1, h.q[k].b, h.q[k].len, &ev));
        gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
        CHECK(sv_plant_keys(e1, r));
        CHECK(gz_sign_handle(e1, &ev, &small) == GZ_ERR_NO_SPACE && e1->failed && sv_work_clear(e1));
        /* (2) */
        CHECK(gz_sign_handle(e1, &ev, &small) == GZ_ERR_FAILED && sv_work_clear(e1));
    }
    h_free(&h);
}

/* round_all_nonces names items by index: one at the item count is refused (reason: a bad message), however
 * the place past the items reads. Here the place just past the definition's items is made to read as a copy
 * of one of the member's items, with its slots, and the host's set names it there in place of the real item,
 * every nonce signed by its own signer for that index: still a bad message, and no partial signature leaves
 * (only the first n_items places are items; D-sigsurv-8). */
static void test_sv_all_nonces_index_past(void)
{
    harness_t h;
    gz_sign_msg_t dm;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = (gz_sign_round_t *)gz_sign_latest(e);
    CHECK(k >= 0 && r && r->state == GZ_SIGN_ROUND_ACTIVE && r->def.n_items < GZ_SIGN_MAX_ITEMS);
    if (k < 0 || !r || r->def.n_items >= GZ_SIGN_MAX_ITEMS) { h_free(&h); return; }
    uint16_t n = r->def.n_items;
    uint8_t t = r->tier, *b = h.q[k].b;
    int j = -1, at = -1;
    for (int i = 0; i < n && j < 0; i++) if (r->def.items[i].tier == t && pos_of(&r->def.items[i], r->me) >= 0) j = i;
    CHECK(j >= 0 && gz_sign_decode(b, h.q[k].len, &dm) && dm.kind == GZ_SIGN_MSG_ALL_NONCES);
    for (int x = 0; j >= 0 && x < (int)dm.n; x++) if (be32(dm.entry[x]) == (uint32_t)j) at = x;
    CHECK(at >= 0);
    if (at < 0) { h_free(&h); return; }
    r->def.items[n] = r->def.items[j];
    r->first_slot[n] = r->first_slot[j];
    uint8_t *p = b + (dm.entry[at] - b);
    const gz_sign_item_t *it = &r->def.items[j];
    int signed_all = 1;
    for (int s = 0; s < it->n_signers; s++) {
        uint8_t nd[32], *nonce = p + 6 + 130 * s;
        gz_sign_t *o = NULL;
        for (uint32_t g = 0; g < h.n; g++)
            if (same(w_ckey(&h.builder, g), r->def.participants[it->signers[s]].contribution_key, 33)) o = h.p[g].e;
        signed_all &= o && take_keys(o, r->def.outer_digest, NULL, 0, r->def.purpose) && !o->keys_port;
        gz_rmsg_nonce_hash(r->id, t, n, nonce, nd);
        signed_all &= o && secp256k1_schnorrsig_sign32(w_ctx(), nonce + 66, nd, &o->work_ckp, NULL);
        if (o) drop_keys(o);
    }
    CHECK(signed_all);
    wr32(p, n);
    size_t partials = h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS);
    h_deliver(&h, (size_t)k, 0);
    CHECK(r->why == GZ_SIGN_WHY_BAD_MESSAGE && r->state != GZ_SIGN_ROUND_ACTIVE && !r->ever_partial);   /* Kills core/signing/signing.c:1898 >=->> */
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == partials);
    h_free(&h);
}

/* check_def: an item's parent is searched among the definition's items only. The last item's parent (item p,
 * which nothing else spends) is moved past the last item and the count made one smaller: the place past the
 * count still holds p's bytes, and check_def's transaction id cache still holds p's id there from the check of
 * the full definition just before. The child's parent is then not in the definition: refused. */
static void test_sv_parent_past_count(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
    if (!r) { h_free(&h); return; }
    d = r->def;
    memset(&scratch, 0, sizeof scratch);
    CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);
    int n = d.n_items, last = n - 1, p = -1, others = 0;
    gz_sign_tx_t tx;
    uint8_t sp[36];
    for (int i = 0; i < n; i++) {
        if (!gz_sign_tx_parse(gz_sign_item_tx(&d, (uint16_t)i), d.items[i].tx_len, &tx)) continue;
        spent_of(&tx, sp);
        for (int j = 0; j < n; j++)
            if (i == last && same(e->work_txid[j], sp, 32)) p = j;
    }
    for (int i = 0; i < last && p >= 0; i++) {   /* nothing but the last item spends p */
        if (!gz_sign_tx_parse(gz_sign_item_tx(&d, (uint16_t)i), d.items[i].tx_len, &tx)) continue;
        spent_of(&tx, sp);
        others += same(e->work_txid[p], sp, 32);
    }
    CHECK(p > 0 && p < last && others == 0 && d.items[p].tier == d.items[last].tier);
    if (p > 0 && p < last && others == 0) {
        for (int i = p; i < last; i++) d.items[i] = r->def.items[i + 1];   /* p moved to the end, the order kept */
        d.items[last] = r->def.items[p];
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);            /* the control: counted, p is found */
        CHECK(e->work_txok[last]);                                         /* p's id stays cached at its place */
        d.n_items = (uint16_t)last;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);   /* Kills core/signing/signing.c:527 (?<![<>=!-])<(?![<=])-><= */
    }
    drop_keys(e);
    wipe_secrets(e, &scratch);
    h_free(&h);
}

/* Two checks on a member's round before its partial signatures:
 * - may_have_released reads the round's tiers only: a state past the last tier saying "signed" is no
 *   release (only the first n_tiers places are tiers; D-sigsurv-8);
 * - save_exposure with an item of the member's own it cannot read back (its bytes gone): a fault, and
 *   neither a record nor an exposure entry (the record would name no outpoint for that item). */
static void test_sv_release_and_exposure(void)
{
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = (gz_sign_round_t *)gz_sign_latest(e);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && !r->ever_partial && r->def.n_tiers < GZ_SIGN_MAX_TIERS &&
          r->def.purpose == GZ_SIGN_PURPOSE_CREATION);
    if (!r || r->def.n_tiers >= GZ_SIGN_MAX_TIERS) { h_free(&h); return; }
    uint8_t keep = r->tier_state[r->def.n_tiers];
    CHECK(may_have_released(r, GZ_SIGN_WHY_DEADLINE) == 0);
    r->tier_state[r->def.n_tiers] = GZ_SIGN_TIER_SIGNED;
    CHECK(may_have_released(r, GZ_SIGN_WHY_DEADLINE) == 0);   /* Kills core/signing/signing.c:2368 (?<![<>=!-])<(?![<=])-><= */
    r->tier_state[r->def.n_tiers] = keep;
    r->tier_state[r->def.n_tiers - 1] = GZ_SIGN_TIER_SIGNED;    /* the control: the last tier signed */
    CHECK(may_have_released(r, GZ_SIGN_WHY_DEADLINE) == 1);
    r->tier_state[r->def.n_tiers - 1] = GZ_SIGN_TIER_NONCES;
    int j = -1;
    for (int i = 0; i < r->def.n_items && j < 0; i++) if (r->def.items[i].tier == r->tier && pos_of(&r->def.items[i], r->me) >= 0) j = i;
    CHECK(j >= 0);
    if (j >= 0) {
        size_t n0 = e->n_exposures;
        uint32_t len = r->def.items[j].tx_len;
        r->def.items[j].tx_len = 0;
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        em.out = &list; em.st = GZ_OK; em.e = e;
        save_exposure(e, r, r->tier, &em);
        CHECK(em.st == GZ_ERR_ARGUMENT && list.count == 0 && e->n_exposures == n0);   /* Kills core/signing/signing.c:1858 delete */
        r->def.items[j].tx_len = len;
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);   /* the control */
        em.out = &list; em.st = GZ_OK; em.e = e;
        save_exposure(e, r, r->tier, &em);
        CHECK(em.st == GZ_OK && list.count == 1 && e->n_exposures == n0 + 1);
    }
    h_free(&h);
}

/* gz_sign_item_set_tx refused (no room): the item is left empty, also an item that held bytes before (a
 * builder setting it again), so that no item points at bytes the definition no longer accounts for. */
static void test_sv_set_tx_refused_empties(void)
{
    static gz_sign_def_t d;
    static uint8_t big[GZ_SIGN_MAX_TX + 1];
    memset(&d, 0, sizeof d);
    memset(big, 0x5a, sizeof big);
    CHECK(gz_sign_item_set_tx(&d, 0, big, 10) == 1 && gz_sign_item_set_tx(&d, 1, big, 20) == 1);
    CHECK(d.items[1].tx_off == 10 && d.items[1].tx_len == 20 && d.tx_used == 30);
    CHECK(gz_sign_item_set_tx(&d, 1, big, GZ_SIGN_MAX_TX + 1u) == 0 && d.tx_used > GZ_SIGN_MAX_TX_BYTES);
    CHECK(d.items[1].tx_off == 0);   /* Kills core/signing/signing.c:422 delete */
    CHECK(d.items[1].tx_len == 0);   /* Kills core/signing/signing.c:423 delete */
    CHECK(d.items[0].tx_off == 0 && d.items[0].tx_len == 10);
}

/* take_slot pushes out a settled round before an unsettled one, whatever their ages (RULE:EVICT_SETTLED_FIRST):
 * for each settled state after the chain (Live, Dead, funded-not-live), a newer round in it goes before an
 * older Unfinished one. */
static void test_sv_evict_settled_states(void)
{
    static const uint8_t states[] = {GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_DEAD, GZ_SIGN_ROUND_NOT_LIVE};
    harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    gz_sign_signer_t saved = e->cfg.signer;
    e->cfg.signer.open = sv_open; e->cfg.signer.close = sv_close;
    for (size_t k = 0; k < sizeof states; k++) {
        sv_n_closed = 0;
        sv_fill_running(e);
        e->rounds[2].state = states[k];                    /* newer */
        e->rounds[3].state = GZ_SIGN_ROUND_UNFINISHED;     /* older */
        CHECK(e->rounds[2].seq > e->rounds[3].seq);
        CHECK(take_slot(e, 0) == &e->rounds[2]);   /* Kills core/signing/signing.c:688 \|\|->&& */
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) memset(&e->rounds[i], 0, sizeof e->rounds[i]);
    }
    e->cfg.signer = saved;
    h_free(&h);
}

/* port_open (RULE:PORT_OPEN_REFUSES): the signer opens a round only by answering 1 with a handle that is not 0;
 * a 1 without a handle, or a handle with a refusal, is a refusal, and the round holds no handle. */
static int sv_open_ret, sv_open_handle;
static int sv_open_as(void *ctx, const gz_sign_round_t *r, uint32_t *handle) { (void)ctx; (void)r; *handle = (uint32_t)sv_open_handle; return sv_open_ret; }
static void test_sv_port_open_answers(void)
{
    static gz_sign_round_t r;
    harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    gz_sign_signer_t saved = e->cfg.signer;
    e->cfg.signer.open = sv_open_as; e->cfg.signer.close = sv_close;
    memset(&r, 0, sizeof r);
    r.def.purpose = GZ_SIGN_PURPOSE_CREATION;
    CHECK(via_port(e, r.def.purpose));
    sv_open_ret = 1; sv_open_handle = 0;
    CHECK(port_open(e, &r) == 0 && r.sg_handle == 0);   /* Kills core/signing/signing.c:727 \|\|->&& */
    sv_open_ret = 0; sv_open_handle = 5;
    CHECK(port_open(e, &r) == 0 && r.sg_handle == 0);
    sv_open_ret = 1; sv_open_handle = 7;                /* the control */
    CHECK(port_open(e, &r) == 1 && r.sg_handle == 7);
    r.sg_handle = 0;
    e->cfg.signer = saved;
    h_free(&h);
}

/* H11 over the exposure entries (RULE:H11_SETTLED_ABANDONED, RULE:H11_CREATION_ONLY_EXPOSED): an entry of the
 * lobby on another output of the round's funding transaction refuses the round, unless it is Dead (its funding
 * can never be buried). */
static void test_sv_h11_dead_exposed(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
    gz_sign_t *e = h.p[1].e;
    const gz_sign_round_t *a = h_newest(&h, 1);
    size_t n = e->n_exposures;
    CHECK(a && a->ever_partial && n < GZ_SIGN_MAX_EXPOSURES);
    if (a && n < GZ_SIGN_MAX_EXPOSURES) {
        CHECK(h11_refuses(e, a) == 0);
        gz_sign_exposed_t *x = &e->exposed[n];
        memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
        x->state = GZ_SIGN_ROUND_DEAD; x->has_scope = 1; memcpy(x->scope, a->def.outer_digest, 32);
        x->purpose = GZ_SIGN_PURPOSE_CREATION; memset(x->round_id, 0x9F, 32);
        memcpy(e->exposures[n].funding.txid, a->def.funding_txid, 32); e->exposures[n].funding.vout = a->def.funding_vout + 1;
        e->n_exposures = n + 1;
        CHECK(h11_refuses(e, a) == 0);         /* Kills core/signing/signing.c:1041 \|\|->&& */
        x->state = GZ_SIGN_ROUND_ABANDONED;    /* the control */
        CHECK(h11_refuses(e, a) == 1);
        e->n_exposures = n;
        memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
    }
    h_free(&h);
}

/* The earlier close attempts handed to the builder (gz_sign_build_in_t.prior_tx, CCL-12) are for a close only:
 * a member holding an unresolved close round of the lobby, given a creation proposal of that lobby, hands its
 * builder none. */
static size_t sv_n_prior;
static gz_sign_build_fn sv_build_orig;
static uint16_t sv_build_rec(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    sv_n_prior = in->n_prior;
    return sv_build_orig(ctx, in, out);
}
static void test_sv_prior_close_only(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    gz_sign_t *e = h.p[1].e;
    const gz_sign_round_t *a = h_newest(&h, 1);
    CHECK(a && a->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    const gz_sign_round_t *b = h_newest(&h, 0);
    int k = -1;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS && k < 0; i++) if (e->rounds[i].state == GZ_SIGN_ROUND_FREE) k = i;
    CHECK(b && k >= 0);
    if (a && b && k >= 0) {
        gz_sign_round_t *c = &e->rounds[k];   /* an unresolved close round of b's lobby, its partial signature out */
        *c = *a;
        c->def.purpose = GZ_SIGN_PURPOSE_CLOSE; c->state = GZ_SIGN_ROUND_COMPLETE; c->ever_partial = 1;
        memcpy(c->def.outer_digest, b->def.outer_digest, 32);
        memset(c->id, 0x6D, 32);
        CHECK(c->def.n_items > 0);
        sv_build_orig = e->cfg.build; e->cfg.build = sv_build_rec;
        sv_n_prior = 99;
        h_flush(&h, 100000);
        CHECK(sv_n_prior == 0);   /* Kills core/signing/signing.c:1158 &&->|| */
        const gz_sign_round_t *m = h_newest(&h, 1);
        CHECK(m && m != c && m->def.purpose == GZ_SIGN_PURPOSE_CREATION && same(m->def.outer_digest, b->def.outer_digest, 32));
        e->cfg.build = sv_build_orig;
        memset(c, 0, sizeof *c);
    }
    h_free(&h);
}

/* C7 for the rounds still in their nonce step (RULE:C7_NONCE_STEP): only a round of the slots that is Active
 * on the proposal's funding output with another tree refuses it.
 * (a) an Aborted round there (its nonce step over, nothing released) does not: the proposal is taken;
 * (b) the place just past the slots (the start of the host's compact area, which a member never uses) made to
 *     read as an Active round there does not either; the control: the same round in a slot refuses it. */
static void test_sv_c7_nonce_step_rounds(void)
{
    for (int k = 0; k < 3; k++) {
        harness_t h;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *a = h_newest(&h, 1);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        const gz_sign_round_t *b = h_newest(&h, 0);
        int s = -1, fits = offsetof(gz_sign_t, kept) == offsetof(gz_sign_t, rounds) + sizeof e->rounds &&
                         sizeof e->kept >= sizeof(gz_sign_round_t);
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS && s < 0; i++) if (e->rounds[i].state == GZ_SIGN_ROUND_FREE) s = i;
        for (int i = 0; i < GZ_SIGN_MAX_KEPT; i++) CHECK(!e->kept[i].used);
        CHECK(a && b && s >= 0 && fits && a->def.purpose == GZ_SIGN_PURPOSE_CREATION);
        if (!a || !b || s < 0 || !fits) { h_free(&h); continue; }
        gz_sign_round_t *o = k == 1 ? (gz_sign_round_t *)(void *)e->kept : &e->rounds[s];
        memcpy(o, a, sizeof *o);
        o->state = k == 0 ? GZ_SIGN_ROUND_ABORTED : GZ_SIGN_ROUND_ACTIVE;
        o->ever_partial = 0; o->sg_handle = 0;
        memset(o->id, 0x6E, 32); memset(o->check_id, 0x6F, 32);
        memcpy(o->def.funding_txid, b->def.funding_txid, 32); o->def.funding_vout = b->def.funding_vout;
        memcpy(o->def.tree_digest, b->def.tree_digest, 32); o->def.tree_digest[0] ^= 1;
        uint64_t made = e->counters[GZ_SIGN_COUNT_NONCES_MADE];
        size_t aborts = h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT);
        h_flush(&h, 100000);
        const gz_sign_round_t *m = h_newest(&h, 1);
        const h_sent_t *ab = h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, aborts);
        gz_sign_msg_t am;
        if (k < 2)   /* (a) Kills core/signing/signing.c:1239 \|\|->&& ; (b) Kills core/signing/signing.c:1237 (?<![<>=!-])<(?![<=])-><= */
            CHECK(m && m != o && same(m->def.tree_digest, b->def.tree_digest, 32) && e->counters[GZ_SIGN_COUNT_NONCES_MADE] > made);
        else         /* the control */
            CHECK(e->counters[GZ_SIGN_COUNT_NONCES_MADE] == made && ab && gz_sign_decode(ab->b, ab->len, &am) &&
                  am.reason == gz_sign_reason(GZ_SIGN_WHY_OTHER_TREE, 0));
        memset(o, 0, sizeof *o);
        h_free(&h);
    }
}

/* Memory-only survivors that ASan does not see (D-sigsurv-8 (d)): one past the slots, the entries or the items.
 * (a) gz_sign_lobby_abandoned reads the slots and the exposure entries only: an Abandoned round of the lobby just
 *     past the slots, or an entry just past the count, is not one (controls: in a slot, counted);
 * (b) a member's round_abort of one tier names its own items of the tier only: with the place past the items
 *     reading as another own item of the tier, and the buffer ending exactly where the item list ends (no room
 *     for the signature: nothing to send), nothing is written past the buffer (ASan);
 * (c) a member's nonces for its next tier are made for its items only: with the place past the items reading
 *     as an own item of that tier, exactly one nonce is made, and the tier's nonces go out. */
static void test_sv_past_items_and_slots(void)
{
    harness_t h;
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    uint8_t scope[32];
    memset(scope, 0x3A, 32);
    int fits = offsetof(gz_sign_t, kept) == offsetof(gz_sign_t, rounds) + sizeof e->rounds && sizeof e->kept >= sizeof(gz_sign_round_t);
    CHECK(fits && e->n_exposures == 0 && gz_sign_lobby_abandoned(e, scope) == 0);
    if (fits) {
        gz_sign_round_t *past = (gz_sign_round_t *)(void *)e->kept;
        past->state = GZ_SIGN_ROUND_ABANDONED; memcpy(past->def.outer_digest, scope, 32); memset(past->id, 0x3B, 32);
        CHECK(gz_sign_lobby_abandoned(e, scope) == 0);   /* Kills core/signing/signing.c:1070 (?<![<>=!-])<(?![<=])-><= */
        memcpy(&e->rounds[0], past, sizeof e->rounds[0]);
        CHECK(gz_sign_lobby_abandoned(e, scope) == 1);   /* the control */
        memset(&e->rounds[0], 0, sizeof e->rounds[0]); memset(past, 0, sizeof *past);
        gz_sign_exposed_t *x = &e->exposed[0];
        x->state = GZ_SIGN_ROUND_ABANDONED; x->has_scope = 1; memcpy(x->scope, scope, 32); memset(x->round_id, 0x3C, 32);
        CHECK(gz_sign_lobby_abandoned(e, scope) == 0);   /* Kills core/signing/signing.c:1075 (?<![<>=!-])<(?![<=])-><= */
        e->n_exposures = 1;
        CHECK(gz_sign_lobby_abandoned(e, scope) == 1);   /* the control */
        e->n_exposures = 0; memset(x, 0, sizeof *x);
    }
    h_free(&h);
    /* (b) and (c): a two-tier round */
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    e = h.p[1].e;
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT) < 0) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->def.n_tiers == 2 && r->tier == 0 && r->def.n_items < GZ_SIGN_MAX_ITEMS);
    if (r && r->def.n_tiers == 2 && r->def.n_items < GZ_SIGN_MAX_ITEMS) {
        int n = r->def.n_items, j = -1;
        for (int i = 0; i < n && j < 0; i++) if (r->def.items[i].tier == 1 && pos_of(&r->def.items[i], r->me) >= 0) j = i;
        CHECK(j >= 0 && count_items(r, r->me, 1) == 1 && (size_t)r->n_slots + r->def.items[j].n_signers <= GZ_SIGN_MAX_SLOTS);
        if (j >= 0) {
            r->def.items[n] = r->def.items[j];
            r->first_slot[n] = r->n_slots;                     /* slots no item uses */
            r->cache[n] = r->cache[j]; memcpy(r->digest[n], r->digest[j], 32); memcpy(r->tweak[n], r->tweak[j], 32);
            /* (b) */
            static uint8_t big[GZ_SIGN_MAX_SMALL_MSG];
            size_t len = build_abort(e, r, r->id, r->def.outer_digest, 4, 1, 1, r->def.purpose, big, sizeof big);
            CHECK(len > 66 && big[len - 66] == 240 && big[len - 65] == 64);   /* the signature record ends it */
            if (len > 66) {
                uint8_t *exact = malloc(len - 66);
                CHECK(exact && build_abort(e, r, r->id, r->def.outer_digest, 4, 1, 1, r->def.purpose, exact, len - 66) == 0);   /* under ASan: Kills core/signing/signing.c:1417 (?<![<>=!-])<(?![<=])-><= */
                free(exact);
            }
            /* (c) */
            uint64_t made = e->counters[GZ_SIGN_COUNT_NONCES_MADE];
            size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
            long k = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT);
            if (k >= 0) h_deliver(&h, (size_t)k, 0);
            CHECK(r->tier == 1 && e->counters[GZ_SIGN_COUNT_NONCES_MADE] == made + 1);   /* Kills core/signing/signing.c:1626 (?<![<>=!-])<(?![<=])-><= */
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces + 1 && h.errors == 0);
        }
    }
    h_free(&h);
}

/* A tier result names the member's items by index: an index at the item count is a bad result, however the
 * place past the items reads. That place made to read as a copy of one of the member's items, and the host's
 * result (signed by the host again) naming it in place of the real item, whose final signature verifies for it:
 * still a bad result; the round is Unfinished, never Complete (D-sigsurv-8 (d)). */
static void test_sv_result_index_past(void)
{
    harness_t h;
    gz_sign_msg_t dm;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r && r->state == GZ_SIGN_ROUND_ACTIVE && r->def.n_items < GZ_SIGN_MAX_ITEMS);
    if (k < 0 || !r || r->def.n_items >= GZ_SIGN_MAX_ITEMS) { h_free(&h); return; }
    uint16_t n = r->def.n_items;
    uint8_t *b = h.q[k].b;
    int j = -1, at = -1;
    for (int i = 0; i < n && j < 0; i++) if (pos_of(&r->def.items[i], r->me) >= 0) j = i;
    CHECK(j >= 0 && gz_sign_decode(b, h.q[k].len, &dm) && dm.kind == GZ_SIGN_MSG_RESULT);
    for (int x = 0; j >= 0 && x < (int)dm.n; x++) if (be32(dm.entry[x]) == (uint32_t)j) at = x;
    CHECK(at >= 0);
    if (at >= 0) {
        r->def.items[n] = r->def.items[j];
        wr32(b + (dm.entry[at] - b), n);
        w_resign(b, h.q[k].len, 0);
        h_deliver(&h, (size_t)k, 0);
        CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED && r->why == GZ_SIGN_WHY_BAD_RESULT && !r->have_final[n]);   /* Kills core/signing/signing.c:2007 >=->> */
        memset(&r->def.items[n], 0, sizeof r->def.items[n]);
    }
    h_free(&h);
}

/* More walks that must stop at their count, where the place past it is still inside the engine (D-sigsurv-8 (d)):
 * the bytes past the count made to read as a match, so that the wrong read changes the outcome; each with a
 * control that counts the same bytes. A member's slots end where the host's compact area begins, which a member
 * never uses; the round helpers are handed a round of one item of two signers (host and member 1). */
static gz_sign_round_t *sv_past(gz_sign_t *e)
{
    CHECK(offsetof(gz_sign_t, kept) == offsetof(gz_sign_t, rounds) + sizeof e->rounds && sizeof e->kept >= sizeof(gz_sign_round_t));
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) CHECK(!e->kept[k].used);
    return (gz_sign_round_t *)(void *)e->kept;
}
static void sv_em(emit_t *em, gz_action_list_t *l, gz_sign_t *e)
{
    h_list_init(l, h_slots, 512, h_bytes, sizeof h_bytes);
    em->out = l; em->st = GZ_OK; em->e = e;
}
static void sv_one_item(gz_sign_round_t *r)
{
    memset(r, 0, sizeof *r);
    r->def.n_items = 1; r->def.n_tiers = 1; r->def.n_participants = 2;
    r->def.items[0].n_signers = 2; r->def.items[0].signers[0] = 0; r->def.items[0].signers[1] = 1;
    r->first_slot[0] = 0; r->n_slots = 2;
    r->slot_have[0] = r->slot_have[1] = GZ_SIGN_SLOT_NONCE;
}
static void test_sv_walks_past_count(void)
{
    static gz_sign_round_t s;
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    uint8_t scope[32], key[33];
    memset(scope, 0x4A, 32); memset(key, 0x02, 33);
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e, *e1 = h.p[1].e;
    gz_sign_round_t *past = sv_past(e1);
    gz_sign_signer_t saved = e1->cfg.signer;
    e1->cfg.signer.open = sv_open; e1->cfg.signer.close = sv_close;
    /* gz_sign_holds_scope over the slots */
    past->state = GZ_SIGN_ROUND_ACTIVE; memcpy(past->def.outer_digest, scope, 32);
    CHECK(gz_sign_holds_scope(e1, scope) == 0);   /* Kills core/signing/signing.c:3823 (?<![<>=!-])<(?![<=])-><= */
    /* gz_sign_cancel's wipe over the slots: no signer round closed for the bytes past them */
    past->sg_handle = 0x98; sv_n_closed = 0;
    sv_em(&em, &list, e1);
    CHECK(gz_sign_cancel(e1, scope, &list) == GZ_OK && sv_n_closed == 0 && past->sg_handle == 0x98);   /* Kills core/signing/signing.c:3661 (?<![<>=!-])<(?![<=])-><= */
    /* the tick's clock over the slots */
    past->ticks = 5;
    h_tick(&h, 1);
    CHECK(past->ticks == 5);   /* Kills core/signing/signing.c:3510 (?<![<>=!-])<(?![<=])-><= */
    /* the tick's unfinished deadline over the exposure entries: an entry past the count is not ended */
    {
        size_t n = e1->n_exposures;
        gz_sign_exposed_t *x = &e1->exposed[n];
        uint32_t keep = e1->cfg.unfinished_ticks;
        e1->cfg.unfinished_ticks = 2;
        x->state = GZ_SIGN_ROUND_UNFINISHED; x->purpose = GZ_SIGN_PURPOSE_CREATION; x->ticks = 1; memset(x->round_id, 0x4B, 32);
        size_t recs = h.p[1].n_recs;
        h_tick(&h, 1);
        CHECK(x->state == GZ_SIGN_ROUND_UNFINISHED && x->ticks == 1 && h.p[1].n_recs == recs);   /* Kills core/signing/signing.c:3554 (?<![<>=!-])<(?![<=])-><= */
        e1->n_exposures = n + 1;                                                                     /* the control */
        h_tick(&h, 1);
        CHECK(x->state == GZ_SIGN_ROUND_ABANDONED && h.p[1].n_recs > recs);
        e1->n_exposures = n; memset(x, 0, sizeof *x);
        e1->cfg.unfinished_ticks = keep;
    }
    /* gz_sign_load_begin's wipe over the slots (last: the engine then waits for its resume) */
    past->state = GZ_SIGN_ROUND_ACTIVE; past->sg_handle = 0x97;
    sv_n_closed = 0;
    CHECK(gz_sign_load_begin(e1) == GZ_OK && sv_n_closed == 0);   /* Kills core/signing/signing.c:3051 (?<![<>=!-])<(?![<=])-><= */
    memset(past, 0, sizeof *past);
    e1->cfg.signer = saved;
    /* the round helpers over items and signers */
    sv_one_item(&s);
    s.def.items[1] = s.def.items[0]; s.first_slot[1] = 2;   /* past the items: an item of member 1, no nonce */
    CHECK(holds_nonces_of(&s, 1) == 1);   /* Kills core/signing/signing.c:2635 (?<![<>=!-])<(?![<=])-><= */
    {
        gz_sign_msg_t m;
        uint8_t ent[4] = {0, 0, 0, 0};
        memset(&m, 0, sizeof m);
        m.tier = 0; m.n = 1; m.entry[0] = ent;
        CHECK(exact_items(&s, 1, &m) == 1);   /* Kills core/signing/signing.c:2512 (?<![<>=!-])<(?![<=])-><= */
    }
    sv_one_item(&s);
    s.def.items[0].signers[2] = 3;            /* past item 0's signers: member 3, its slot (2) empty */
    gz_pset_t miss = members_missing(&s, 0);
    CHECK(gz_pset_empty(&miss));               /* Kills core/signing/signing.c:2323 (?<![<>=!-])<(?![<=])-><= */
    /* the host: excused_before over a held round's participants and a kept round's keys */
    sv_one_item(&s);
    memcpy(s.def.outer_digest, scope, 32); memcpy(s.def.participants[1].contribution_key, key, 33);
    {
        gz_sign_round_t *o = &e0->rounds[GZ_SIGN_MAX_ROUNDS - 1];
        CHECK(o->state == GZ_SIGN_ROUND_FREE);
        sv_one_item(o);
        o->state = GZ_SIGN_ROUND_FAILED; memcpy(o->def.outer_digest, scope, 32); memset(o->id, 0x4C, 32);
        gz_pset_add(&o->excused, 2); memcpy(o->def.participants[2].contribution_key, key, 33);   /* past its 2 */
        CHECK(excused_before(e0, &s, 1) == 0);   /* Kills core/signing/signing.c:2653 (?<![<>=!-])<(?![<=])-><= */
        o->def.n_participants = 3;               /* the control */
        CHECK(excused_before(e0, &s, 1) == 1);
        memset(o, 0, sizeof *o);
        gz_sign_kept_t *k = &e0->kept[GZ_SIGN_MAX_KEPT - 1];
        CHECK(!k->used);
        memset(k, 0, sizeof *k);
        k->used = 1; memcpy(k->scope, scope, 32); k->n_participants = 2; memset(k->id, 0x4D, 32);
        gz_pset_add(&k->excused, 2); memcpy(k->ckeys[2], key, 33);
        CHECK(excused_before(e0, &s, 1) == 0);   /* Kills core/signing/signing.c:2659 (?<![<>=!-])<(?![<=])-><= */
        k->n_participants = 3;                   /* the control */
        CHECK(excused_before(e0, &s, 1) == 1);
        /* kept_message: a status on a link whose remote key lies just past the kept round's keys is no
         * participant's: unanswered */
        gz_link_t link;
        gz_sign_msg_t m;
        k->n_participants = 2; k->state = GZ_SIGN_ROUND_FAILED; k->n_tiers = 1;
        memcpy(k->ckeys[0], w_ckey(&h.builder, 0), 33); memcpy(k->ckeys[1], w_ckey(&h.builder, 1), 33);
        memset(&link, 0, sizeof link);
        memcpy(link.local.key, k->ckeys[0], 33); memcpy(link.remote.key, k->ckeys[2], 33);
        memset(&m, 0, sizeof m);
        m.kind = GZ_SIGN_MSG_STATUS; m.scope = k->scope; m.round_id = k->id;
        sv_em(&em, &list, e0);
        kept_message(e0, k, &link, &m, &em);
        CHECK(em.st == GZ_OK && list.count == 0);   /* Kills core/signing/signing.c:2782 (?<![<>=!-])<(?![<=])-><= */
        memcpy(link.remote.key, k->ckeys[1], 33);   /* the control: member 1 is answered */
        sv_em(&em, &list, e0);
        kept_message(e0, k, &link, &m, &em);
        CHECK(em.st == GZ_OK && list.count == 1);
        memset(k, 0, sizeof *k);
        memset(&e0->pending, 0, sizeof e0->pending);
    }
    /* report_of: a host's Retry blames its round's participants only */
    sv_one_item(&s);
    gz_pset_add(&s.blamed, 2); memcpy(s.def.participants[2].contribution_key, key, 33);
    {
        size_t o0 = h.builder.n_outcomes;
        sv_em(&em, &list, e0);
        report_of(e0, GZ_SIGN_OUTCOME_RETRY, scope, scope, 1, &s, 0, &em);
        CHECK(h.builder.n_outcomes == o0 + 1 && h.builder.outcome_blamed[o0] == 0);   /* Kills core/signing/signing.c:2928 (?<![<>=!-])<(?![<=])-><= */
    }
    h_free(&h);
    /* host_message: a status from a party whose key lies just past the round's participants is no participant's */
    h_init(&h, 4);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    CHECK(r && r->def.n_participants == 4);
    if (r && r->def.n_participants == 4) {
        uint8_t buf[256];
        msg_t m;
        r->state = GZ_SIGN_ROUND_FAILED;
        memcpy(r->def.participants[4].contribution_key, w_ckey(&h.builder, 4), 33);
        msg_begin(&m, buf, sizeof buf, GZ_SIGN_MSG_STATUS, r->def.outer_digest);
        gz_rmsg_put(&m.w, 2, r->id, 32);
        size_t len = msg_end(&m), sent = h.n_sent;
        CHECK(len > 0 && h_inject(&h, 4, 0, buf, len) == GZ_OK);
        CHECK(h.n_sent == sent);   /* Kills core/signing/signing.c:2729 (?<![<>=!-])<(?![<=])-><= */
        CHECK(h_inject(&h, 3, 0, buf, len) == GZ_OK && h.n_sent == sent + 1);   /* the control: member 3 is answered */
        memset(r->def.participants[4].contribution_key, 0, 33);
    }
    h_free(&h);
}

/* link_to (composite-node.md 3): a round's link to participant j is (this party's key, j's key), whatever the
 * link held before. */
static void test_sv_link_to(void)
{
    static gz_sign_round_t s;
    gz_link_t l;
    sv_one_item(&s);
    s.me = 1;
    memset(s.def.participants[0].contribution_key, 0x02, 33);
    memset(s.def.participants[1].contribution_key, 0x03, 33);
    memset(&l, 0xEE, sizeof l);
    link_to(&s, 0, &l);
    CHECK(same(l.local.key, s.def.participants[1].contribution_key, 33));   /* Kills core/signing/signing.c:965 delete */
    CHECK(same(l.remote.key, s.def.participants[0].contribution_key, 33) && is_link_of(&s, 0, &l));
}

/* kept_message at the participant ceiling: a host's compact round of GZ_SIGN_MAX_PARTICIPANTS participants,
 * Failed, answers a member's status with its abort under the round's own scope (the round rebuilt for the
 * answer copies exactly its participants' keys, nothing past them). */
static void test_sv_kept_full_participants(void)
{
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    gz_link_t link;
    gz_sign_msg_t m;
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    gz_sign_kept_t *k = &e0->kept[0];
    CHECK(!k->used);
    memset(k, 0, sizeof *k);
    k->used = 1; memset(k->scope, 0x5B, 32); memset(k->id, 0x5C, 32);
    k->n_participants = GZ_SIGN_MAX_PARTICIPANTS; k->state = GZ_SIGN_ROUND_FAILED; k->n_tiers = 1;
    for (int q = 0; q < GZ_SIGN_MAX_PARTICIPANTS; q++) { memset(k->ckeys[q], 0x02, 33); k->ckeys[q][32] = (uint8_t)q; }
    memcpy(k->ckeys[0], w_ckey(&h.builder, 0), 33); memcpy(k->ckeys[1], w_ckey(&h.builder, 1), 33);
    memset(&link, 0, sizeof link);
    memcpy(link.local.key, k->ckeys[0], 33); memcpy(link.remote.key, k->ckeys[1], 33);
    memset(&m, 0, sizeof m);
    m.kind = GZ_SIGN_MSG_STATUS; m.scope = k->scope; m.round_id = k->id;
    sv_em(&em, &list, e0);
    kept_message(e0, k, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 1);
    if (list.count == 1) {
        const gz_action_t *a = &list.slots[0];
        CHECK(a->kind == GZ_ACTION_SEND && a->u.send.kind == GZ_SIGN_MSG_ABORT);
        CHECK(same(a->u.send.scope, k->scope, 32));   /* Kills core/signing/signing.c:2791 (?<![<>=!-])<(?![<=])-><= */
        CHECK(same(a->u.send.link.remote.key, k->ckeys[1], 33) && same(a->u.send.link.local.key, k->ckeys[0], 33));
    }
    memset(k, 0, sizeof *k);
    memset(&e0->pending, 0, sizeof e0->pending);
    h_free(&h);
}


/* ---- replay: the journal's records, each check of the reader, one damaged field at a time ---- */

static uint8_t sv_rb[2][GZ_SIGN_WORK_RECORDS + 4096];

/* Record `rec` rebuilt from its fields (table T) into sv_rb[slot]: field k replaced by `v` (vlen bytes), or
 * left out with `drop`. Returns the length, or 0. */
static size_t sv_rec_edit(int slot, const h_rec_t *rec, const gz_rmsg_field_t *T, size_t nT, size_t k, const uint8_t *v,
                          size_t vlen, int drop)
{
    gz_rmsg_got_t g[8];
    gz_rmsg_wr_t w;
    if (nT > 8 || gz_rmsg_fields(rec->b, rec->len, T, nT, g, NULL) != GZ_RMSG_OK) return 0;
    gz_rmsg_wr_init(&w, sv_rb[slot], sizeof sv_rb[slot]);
    for (size_t i = 0; i < nT; i++) {
        if (i == k) { if (!drop) gz_rmsg_put(&w, T[i].type, v, vlen); }
        else if (g[i].present) gz_rmsg_put(&w, T[i].type, g[i].v, g[i].len);
    }
    return gz_rmsg_wr_ok(&w) ? w.n : 0;
}

/* Field k of record `rec` (table T), or NULL. */
static const uint8_t *sv_rec_field(const h_rec_t *rec, const gz_rmsg_field_t *T, size_t nT, size_t k, size_t *len)
{
    gz_rmsg_got_t g[8];
    if (nT > 8 || gz_rmsg_fields(rec->b, rec->len, T, nT, g, NULL) != GZ_RMSG_OK || !g[k].present) return NULL;
    *len = g[k].len;
    return g[k].v;
}

/* The index of the nth record of `type` in party g's journal, or -1. */
static long sv_rec_at(const harness_t *h, uint32_t g, uint32_t type, int nth)
{
    for (size_t i = 0; i < h->p[g].n_recs; i++)
        if (h->p[g].recs[i].type == type && nth-- == 0) return (long)i;
    return -1;
}

/* Party g started again from the journal `list` (n records) in place of its own, which is kept as it was:
 * after a crash (`fresh`: memory gone, built again), or on the engine as it is (a start without a crash). */
static gz_status_t sv_start_from(harness_t *h, uint32_t g, const h_rec_t *list, size_t n, int fresh)
{
    h_party_t *p = &h->p[g];
    h_rec_t *recs = p->recs;
    size_t nr = p->n_recs, cap = p->cap_recs;
    gz_status_t st;
    p->cap_recs = n + 256;
    p->recs = calloc(p->cap_recs, sizeof *p->recs);
    if (!p->recs) { p->recs = recs; p->cap_recs = cap; return GZ_ERR_ARGUMENT; }
    if (n) memcpy(p->recs, list, n * sizeof *list);
    p->n_recs = n;
    st = fresh ? h_restart(h, g) : h_start(h, g);
    for (size_t i = n; i < p->n_recs; i++) free(p->recs[i].b);   /* what this start saved */
    free(p->recs);
    p->recs = recs; p->n_recs = nr; p->cap_recs = cap;
    return st;
}
static gz_status_t sv_restart_with(harness_t *h, uint32_t g, const h_rec_t *list, size_t n) { return sv_start_from(h, g, list, n, 1); }

/* Party g's journal with record i replaced by (b, len) (b NULL: as it is), cut after record `upto` - 1,
 * started again. */
static gz_status_t sv_restart_edit(harness_t *h, uint32_t g, long i, const uint8_t *b, size_t len, size_t upto)
{
    h_party_t *p = &h->p[g];
    h_rec_t *l;
    gz_status_t st;
    if (i < 0 || (size_t)i >= p->n_recs || upto > p->n_recs || !(l = malloc((p->n_recs + 1) * sizeof *l))) return GZ_ERR_ARGUMENT;
    memcpy(l, p->recs, p->n_recs * sizeof *l);
    if (b) { l[i].b = (uint8_t *)(uintptr_t)b; l[i].len = len; }
    st = sv_restart_with(h, g, l, upto);
    free(l);
    return st;
}

/* w_pad's padding that makes a message of `len` bytes exactly `want` bytes long. */
static size_t sv_pad_for(size_t len, size_t want)
{
    size_t p = want - len - 2;
    return p < 253 ? p : want - len - 4;
}

/* replay's checks of a round's records (round_started, round_signed, round_completed), each
 * refusing its damaged record, with the journal cut right after it where a later record would refuse it
 * anyway (a journal may end anywhere: a crash between saves). A 2-tier round of a host and two members. */
static void test_sv_replay_round_records(void)
{
    harness_t h;
    static uint8_t lst[68 * (GZ_SIGN_MAX_ITEMS + 1)], pad[GZ_SIGN_MAX_LIST68_MSG + 16], res[GZ_SIGN_MAX_LIST68_MSG];
    uint8_t id[32], op[36], other[32];
    const uint8_t *f, *f1;
    size_t n, fl = 0, fl1 = 0, rl = 0;
    h_init(&h, 2);
    CHECK(h_begin(&h, 2, 2, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    const long mp = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_PROPOSAL, 0), ms0 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_STARTED, 0),
               mx1 = sv_rec_at(&h, 1, GZ_SIGN_REC_EXPOSURE, 1), msg0 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_SIGNED, 0),
               mc = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_COMPLETED, 0), hsg0 = sv_rec_at(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, 0),
               hsg1 = sv_rec_at(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, 1), hc = sv_rec_at(&h, 0, GZ_SIGN_REC_ROUND_COMPLETED, 0);
    CHECK(r0 && r0->state == GZ_SIGN_ROUND_COMPLETE && r0->def.n_tiers == 2);
    CHECK(mp >= 0 && ms0 > mp && mx1 > ms0 && msg0 > ms0 && mc > msg0 && hsg0 >= 0 && hsg1 > hsg0 && hc > hsg1);
    if (!r0 || mp < 0 || ms0 < 0 || mx1 < 0 || msg0 < 0 || mc < 0 || hsg0 < 0 || hsg1 < 0 || hc < 0) { h_free(&h); return; }
    memcpy(id, r0->id, 32);
    memset(other, 0xa5, 32);
    f = sv_rec_field(&h.p[1].recs[msg0], T_SIGNED, NFIELDS(T_SIGNED), 3, &rl);   /* the member's saved result, tier 0 */
    CHECK(f && rl <= sizeof res);
    if (!f || rl > sizeof res) { h_free(&h); return; }
    memcpy(res, f, rl);
    CHECK(h_restart(&h, 0) == GZ_OK && h_restart(&h, 1) == GZ_OK);   /* the controls: both journals load */

    /* round_proposal: cut by its last byte, as the journal's last record: refused (nothing is left pending
     * for the resume to refuse) */
    CHECK(sv_restart_edit(&h, 1, mp, h.p[1].recs[mp].b, h.p[1].recs[mp].len - 1, (size_t)mp + 1) != GZ_OK);   /* Kills core/signing/signing.c:3116 return 0;->return 1; */
    /* round_proposal holding another message of the round (the member's nonces, same round id), in a journal
     * whose round is an earlier epoch's (so that its round_started would refuse the round, not the record):
     * refused */
    {
        long k = -1;
        for (size_t i = 0; i < h.n_sent && k < 0; i++)
            if (h.sent[i].party == 1 && h.sent[i].kind == GZ_SIGN_MSG_NONCES) k = (long)i;
        CHECK(k >= 0);
        if (k >= 0) {
            n = sv_rec_edit(0, &h.p[1].recs[mp], T_PROPOSAL, NFIELDS(T_PROPOSAL), 1, h.sent[k].b, h.sent[k].len, 0);
            h.builder.epoch[1]++;
            CHECK(h_restart(&h, 1) == GZ_OK && !h_find(&h, 1, id));        /* the control: the round refused */
            CHECK(n && sv_restart_edit(&h, 1, mp, sv_rb[0], n, h.p[1].n_recs) != GZ_OK);   /* Kills core/signing/signing.c:3116 \|\|->&& */
            h.builder.epoch[1]--;
        }
    }
    /* round_started saved in another batch than its proposal (the same incarnation): refused */
    {
        h_rec_t *l = malloc(h.p[1].n_recs * sizeof *l);
        CHECK(l != NULL);
        if (l) {
            memcpy(l, h.p[1].recs, h.p[1].n_recs * sizeof *l);
            CHECK(l[ms0].batch == l[mp].batch);
            l[ms0].batch = l[mp].batch + 1000;
            CHECK(sv_restart_with(&h, 1, l, h.p[1].n_recs) != GZ_OK);   /* Kills core/signing/signing.c:3350 \|\|->&& */
            free(l);
        }
    }
    /* round_started of another round id than the saved proposal's, as the journal's last record: refused (by
     * replay, or by the resume for the proposal left without its round_started; the record's own refusal is
     * test_sv_replay_other_started_same_batch's) */
    n = sv_rec_edit(0, &h.p[1].recs[ms0], T_STARTED, NFIELDS(T_STARTED), 0, other, 32, 0);
    CHECK(n && sv_restart_edit(&h, 1, ms0, NULL, 0, (size_t)ms0 + 1) == GZ_OK);
    CHECK(sv_restart_edit(&h, 1, ms0, sv_rb[0], n, (size_t)ms0 + 1) != GZ_OK);
    /* round_started naming another output of the funding transaction: refused (the whole journal after it) */
    f = sv_rec_field(&h.p[1].recs[ms0], T_STARTED, NFIELDS(T_STARTED), 1, &fl);
    CHECK(f && fl == 36);
    if (f && fl == 36) {
        memcpy(op, f, 36); op[35] ^= 1;
        n = sv_rec_edit(0, &h.p[1].recs[ms0], T_STARTED, NFIELDS(T_STARTED), 1, op, 36, 0);
        CHECK(n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK);   /* Kills core/signing/signing.c:3168 \|\|->&& */ /* Kills core/signing/signing.c:3168 return 0;->return 1; */
    }

    /* round_signed: a member's cut by its last byte; a host's carrying a result (a member's record's field);
     * a host's with one final more than the tier's, with one of the other tier's, with one signature
     * damaged: each refused */
    CHECK(sv_restart_edit(&h, 1, msg0, NULL, 0, (size_t)msg0 + 1) == GZ_OK);
    CHECK(sv_restart_edit(&h, 1, msg0, h.p[1].recs[msg0].b, h.p[1].recs[msg0].len - 1, (size_t)msg0 + 1) != GZ_OK);   /* Kills core/signing/signing.c:3206 return 0;->return 1; */
    CHECK(sv_restart_edit(&h, 0, hsg0, NULL, 0, (size_t)hsg0 + 1) == GZ_OK);
    n = sv_rec_edit(0, &h.p[0].recs[hsg0], T_SIGNED, NFIELDS(T_SIGNED), 3, res, rl, 0);
    CHECK(n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK);   /* Kills core/signing/signing.c:3210 \|\|->&& */ /* Kills core/signing/signing.c:3210 return 0;->return 1; */
    f = sv_rec_field(&h.p[0].recs[hsg0], T_SIGNED, NFIELDS(T_SIGNED), 2, &fl);
    f1 = sv_rec_field(&h.p[0].recs[hsg1], T_SIGNED, NFIELDS(T_SIGNED), 2, &fl1);
    CHECK(f && f1 && fl >= 68 && fl1 >= 68 && fl + 68 <= sizeof lst);
    if (f && f1 && fl >= 68 && fl1 >= 68 && fl + 68 <= sizeof lst) {
        memcpy(lst, f, fl); memcpy(lst + fl, f + fl - 68, 68);
        n = sv_rec_edit(0, &h.p[0].recs[hsg0], T_SIGNED, NFIELDS(T_SIGNED), 2, lst, fl + 68, 0);
        CHECK(n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK);   /* Kills core/signing/signing.c:3212 return 0;->return 1; */
        memcpy(lst, f, fl); memcpy(lst, f1, 68);
        n = sv_rec_edit(0, &h.p[0].recs[hsg0], T_SIGNED, NFIELDS(T_SIGNED), 2, lst, fl, 0);
        CHECK(n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK);   /* Kills core/signing/signing.c:3222 \|\|->&& */ /* Kills core/signing/signing.c:3222 return 0;->return 1; */
        memcpy(lst, f, fl); lst[4] ^= 1;
        n = sv_rec_edit(0, &h.p[0].recs[hsg0], T_SIGNED, NFIELDS(T_SIGNED), 2, lst, fl, 0);
        CHECK(n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK);   /* Kills core/signing/signing.c:3224 return 0;->return 1; */
    }
    /* the member's saved result is loaded back byte for byte, also one of exactly the room's size (padded with
     * a record no reader knows, signed again by the host) */
    CHECK(h_restart(&h, 1) == GZ_OK && h_find(&h, 1, id) && h_find(&h, 1, id)->result_len[0] == rl &&
          memcmp(h_find(&h, 1, id)->result_msg[0], res, rl) == 0);   /* Kills core/signing/signing.c:3216 delete */
    n = w_pad(res, rl, sv_pad_for(rl, GZ_SIGN_MAX_LIST68_MSG), 0, pad);
    CHECK(n == GZ_SIGN_MAX_LIST68_MSG && n == sizeof h_find(&h, 1, id)->result_msg[0]);
    n = sv_rec_edit(0, &h.p[1].recs[msg0], T_SIGNED, NFIELDS(T_SIGNED), 3, pad, n, 0);
    CHECK(n && sv_restart_edit(&h, 1, msg0, sv_rb[0], n, h.p[1].n_recs) == GZ_OK);   /* Kills core/signing/signing.c:3214 (?<![<>=-])>(?![>=])->>= */
    CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->result_len[0] == GZ_SIGN_MAX_LIST68_MSG);

    /* round_completed: a member's with its ack damaged; a host's carrying a tip: refused */
    f = sv_rec_field(&h.p[1].recs[mc], T_COMPLETED, NFIELDS(T_COMPLETED), 2, &fl);
    CHECK(f && fl > 64 && fl <= sizeof lst);
    if (f && fl > 64 && fl <= sizeof lst) {
        memcpy(lst, f, fl); lst[fl - 1] ^= 1;
        n = sv_rec_edit(0, &h.p[1].recs[mc], T_COMPLETED, NFIELDS(T_COMPLETED), 2, lst, fl, 0);
        CHECK(sv_restart_edit(&h, 1, mc, NULL, 0, (size_t)mc + 1) == GZ_OK);
        CHECK(n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, (size_t)mc + 1) != GZ_OK);   /* Kills core/signing/signing.c:3257 return 0;->return 1; */
    }
    {
        static const uint8_t tip[4] = {0, 0, 0, 7};
        n = sv_rec_edit(0, &h.p[0].recs[hc], T_COMPLETED, NFIELDS(T_COMPLETED), 3, tip, 4, 0);
        CHECK(n && sv_restart_edit(&h, 0, hc, sv_rb[0], n, h.p[0].n_recs) != GZ_OK);   /* Kills core/signing/signing.c:3252 \|\|->&& */ /* Kills core/signing/signing.c:3252 return 0;->return 1; */
    }

    /* An earlier epoch's round (the key hook gives member 1 another key now): not held, its exposure entry
     * Complete from the saved ack, with the ack's depth when the record has one; a depth past the tree's
     * refused. */
    h.builder.epoch[1]++;
    {
        uint8_t dep = 2;
        CHECK(h_restart(&h, 1) == GZ_OK && !h_find(&h, 1, id) && evicted(h.p[1].e, id) &&
              evicted(h.p[1].e, id)->state == GZ_SIGN_ROUND_COMPLETE);
        n = sv_rec_edit(0, &h.p[1].recs[mc], T_COMPLETED, NFIELDS(T_COMPLETED), 5, &dep, 1, 0);
        CHECK(n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, h.p[1].n_recs) == GZ_OK);
        CHECK(evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->state == GZ_SIGN_ROUND_COMPLETE);
        CHECK(evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->has_ack_depth == 1);   /* Kills core/signing/signing.c:3247 delete */
        CHECK(evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->ack_depth == 2);       /* Kills core/signing/signing.c:3248 delete */
        dep = GZ_TREE_MAX_DEPTH;
        n = sv_rec_edit(0, &h.p[1].recs[mc], T_COMPLETED, NFIELDS(T_COMPLETED), 5, &dep, 1, 0);
        CHECK(n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, h.p[1].n_recs) != GZ_OK);   /* Kills core/signing/signing.c:3243 return 0;->return 1; */
    }
    h.builder.epoch[1]--;
    CHECK(h_restart(&h, 1) == GZ_OK && h_restart(&h, 0) == GZ_OK);
    h_free(&h);
}

/* replay's checks of round_ended: member 1's nonce sets never come (what is sent to it is lost), so it aborts
 * at its deadline (saved with the abort it sent) and the host fails the round (saved with whom it blames). */
static void test_sv_replay_ended(void)
{
    harness_t h;
    static uint8_t buf[GZ_SIGN_MAX_SMALL_MSG + 16], ab[GZ_SIGN_MAX_SMALL_MSG];
    uint8_t id[32], oc;
    size_t n, al = 0;
    const uint8_t *f;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    h.drop_to |= 1u << 1;
    h_ticks(&h, 40);
    const long me = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_ENDED, 0), he = sv_rec_at(&h, 0, GZ_SIGN_REC_ROUND_ENDED, 0);
    const gz_sign_round_t *r = round_of(&h, 1);
    f = me >= 0 ? sv_rec_field(&h.p[1].recs[me], T_ENDED, NFIELDS(T_ENDED), 5, &al) : NULL;
    CHECK(me >= 0 && he >= 0 && r && r->state == GZ_SIGN_ROUND_ABORTED && f && al > 66 && al < sizeof ab);
    if (me < 0 || he < 0 || !r || !f || al <= 66 || al >= sizeof ab) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    memcpy(ab, f, al);
    CHECK(h_restart(&h, 1) == GZ_OK && h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_ABORTED &&
          h_find(&h, 1, id)->tail_len == al);                                        /* the control */
    /* the member's: cut by its last byte, of an outcome no member saves, with its abort damaged: refused */
    CHECK(sv_restart_edit(&h, 1, me, h.p[1].recs[me].b, h.p[1].recs[me].len - 1, (size_t)me + 1) != GZ_OK);   /* Kills core/signing/signing.c:3286 return 0;->return 1; */
    oc = 99;
    n = sv_rec_edit(0, &h.p[1].recs[me], T_ENDED, NFIELDS(T_ENDED), 1, &oc, 1, 0);
    CHECK(n && sv_restart_edit(&h, 1, me, sv_rb[0], n, (size_t)me + 1) != GZ_OK);   /* Kills core/signing/signing.c:3317 return 0;->return 1; */
    memcpy(buf, ab, al); buf[al - 1] ^= 1;
    n = sv_rec_edit(0, &h.p[1].recs[me], T_ENDED, NFIELDS(T_ENDED), 5, buf, al, 0);
    CHECK(n && sv_restart_edit(&h, 1, me, sv_rb[0], n, (size_t)me + 1) != GZ_OK);   /* Kills core/signing/signing.c:3309 \|\|->&& */
    /* its abort of exactly the room's size (padded with a record no reader knows, signed again): loaded */
    n = w_pad(ab, al, sv_pad_for(al, GZ_SIGN_MAX_SMALL_MSG), 1, buf);
    CHECK(n == GZ_SIGN_MAX_SMALL_MSG && n == sizeof h_find(&h, 1, id)->tail_msg);
    n = sv_rec_edit(0, &h.p[1].recs[me], T_ENDED, NFIELDS(T_ENDED), 5, buf, n, 0);
    CHECK(n && sv_restart_edit(&h, 1, me, sv_rb[0], n, h.p[1].n_recs) == GZ_OK);   /* Kills core/signing/signing.c:3309 (?<![<>=-])>(?![>=])->>= */
    CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->tail_len == GZ_SIGN_MAX_SMALL_MSG);
    /* the host's (a failed round, with whom it blames) saying another outcome: refused */
    oc = GZ_SIGN_END_ABORTED;
    n = sv_rec_edit(0, &h.p[0].recs[he], T_ENDED, NFIELDS(T_ENDED), 1, &oc, 1, 0);
    CHECK(sv_restart_edit(&h, 0, he, NULL, 0, (size_t)he + 1) == GZ_OK);
    CHECK(n && sv_restart_edit(&h, 0, he, sv_rb[0], n, (size_t)he + 1) != GZ_OK);   /* Kills core/signing/signing.c:3301 \|\|->&& */
    CHECK(h_restart(&h, 0) == GZ_OK && h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* replay's checks of exposure_archived: member 1's completed round given up (Abandoned) and its lobby dropped
 * under the watch budget (gz_sign_archive_scope). */
static void test_sv_replay_archived(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t id[32], scope[32], other[32];
    size_t n;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    gz_sign_exposed_t *x = r0 ? exposed_of(h.p[1].e, r0->id) : NULL;
    CHECK(r0 && x && x->has_scope);
    if (!r0 || !x || !x->has_scope) { h_free(&h); return; }
    memcpy(id, r0->id, 32); memcpy(scope, x->scope, 32);
    memset(other, 0x5c, 32);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_ABANDONED, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_archive_scope(h.p[1].e, scope, &list) == GZ_OK && list.count >= 1);
    h_apply(&h, 1, &list);
    const long ka = sv_rec_at(&h, 1, GZ_SIGN_REC_EXPOSURE_ARCHIVED, 0);
    CHECK(ka >= 0 && gz_sign_archived(h.p[1].e, id) == 1);
    if (ka < 0) { h_free(&h); return; }
    /* loaded back: archived */
    CHECK(h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1);   /* Kills core/signing/signing.c:3327 return 1;->return 0; */ /* Kills core/signing/signing.c:3324 !=->== */ /* Kills core/signing/signing.c:3326 !=->== */ /* Kills core/signing/signing.c:3898 delete */
    /* the record under another lobby's scope archives nothing */
    n = sv_rec_edit(0, &h.p[1].recs[ka], T_ARCHIVED, NFIELDS(T_ARCHIVED), 0, other, 32, 0);
    CHECK(n && sv_restart_edit(&h, 1, ka, sv_rb[0], n, h.p[1].n_recs) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 0);   /* Kills core/signing/signing.c:3326 &&->|| */
    /* a record listing another round, followed in the reader's buffer (past its length) by this round's id:
     * nothing past the list is read */
    {
        gz_rmsg_wr_t w;
        gz_record_t rec;
        const uint8_t *pp = NULL;
        size_t pl = 0;
        gz_rmsg_wr_init(&w, sv_rb[1], sizeof sv_rb[1]);
        gz_rmsg_put(&w, 2, scope, 32); gz_rmsg_put(&w, 4, other, 32);
        CHECK(gz_rmsg_wr_ok(&w) && w.n + 32 <= sizeof sv_rb[1]);
        memcpy(sv_rb[1] + w.n, id, 32);
        rec.type = GZ_SIGN_REC_EXPOSURE_ARCHIVED; rec.bytes.data = sv_rb[1]; rec.bytes.len = w.n;
        CHECK(replay(h.p[1].e, &rec, &pp, &pl) == 1 && gz_sign_archived(h.p[1].e, id) == 0);   /* Kills core/signing/signing.c:3325 (?<![<>=!-])<(?![<=])-><= */
        gz_rmsg_wr_init(&w, sv_rb[1], sizeof sv_rb[1]);
        gz_rmsg_put(&w, 2, scope, 32); gz_rmsg_put(&w, 4, id, 32);
        rec.bytes.len = w.n;
        CHECK(replay(h.p[1].e, &rec, &pp, &pl) == 1 && gz_sign_archived(h.p[1].e, id) == 1);   /* the control */
    }
    /* cut by its last byte: refused; in a host's journal: refused */
    CHECK(sv_restart_edit(&h, 1, ka, h.p[1].recs[ka].b, h.p[1].recs[ka].len - 1, (size_t)ka + 1) != GZ_OK);   /* Kills core/signing/signing.c:3324 return 0;->return 1; */
    {
        h_rec_t *l = malloc((h.p[0].n_recs + 1) * sizeof *l);
        CHECK(l != NULL);
        if (l) {
            memcpy(l, h.p[0].recs, h.p[0].n_recs * sizeof *l);
            CHECK(sv_restart_with(&h, 0, l, h.p[0].n_recs) == GZ_OK);                 /* the control */
            l[h.p[0].n_recs] = h.p[1].recs[ka];
            CHECK(sv_restart_with(&h, 0, l, h.p[0].n_recs + 1) != GZ_OK);   /* Kills core/signing/signing.c:3324 \|\|->&& */
            free(l);
        }
    }
    CHECK(h_restart(&h, 0) == GZ_OK && h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* replay of an exposure record for a round this start does not hold, with the exposure table full: the entry is
 * lost (counted as lost, C7), never read. Member 1's two rounds A and B of an earlier epoch; between them, A's
 * exposure record again on other outputs of its funding transaction until the table is full. */
static void test_sv_replay_exposure_full(void)
{
    harness_t h;
    uint8_t a[32], b[32], op[36];
    const uint8_t *f;
    size_t fl = 0;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *ra = h_newest(&h, 1);
    CHECK(ra != NULL);
    if (!ra) { h_free(&h); return; }
    memcpy(a, ra->id, 32);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *rb = h_newest(&h, 1);
    const long xa = sv_rec_at(&h, 1, GZ_SIGN_REC_EXPOSURE, 0), pb = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_PROPOSAL, 1);
    f = xa >= 0 ? sv_rec_field(&h.p[1].recs[xa], T_EXPOSURE, NFIELDS(T_EXPOSURE), 2, &fl) : NULL;
    CHECK(rb && !same(rb->id, a, 32) && xa >= 0 && pb > xa && f && fl == 36);
    if (!rb || xa < 0 || pb <= xa || !f || fl != 36) { h_free(&h); return; }
    memcpy(b, rb->id, 32);
    memcpy(op, f, 36);
    const size_t fill = GZ_SIGN_MAX_EXPOSURES - 1, n = h.p[1].n_recs + fill;
    h_rec_t *l = malloc(n * sizeof *l);
    uint8_t *copies = malloc(fill * (h.p[1].recs[xa].len + 64));
    CHECK(l && copies);
    if (l && copies) {
        size_t k = 0, at = 0;
        for (long i = 0; i < pb; i++) l[k++] = h.p[1].recs[i];
        for (size_t c = 0; c < fill; c++) {
            uint32_t vout = 1000u + (uint32_t)c;
            op[32] = (uint8_t)(vout >> 24); op[33] = (uint8_t)(vout >> 16); op[34] = (uint8_t)(vout >> 8); op[35] = (uint8_t)vout;
            size_t m = sv_rec_edit(0, &h.p[1].recs[xa], T_EXPOSURE, NFIELDS(T_EXPOSURE), 2, op, 36, 0);
            memcpy(copies + at, sv_rb[0], m);
            l[k] = h.p[1].recs[xa]; l[k].b = copies + at; l[k].len = m;
            k++; at += m;
        }
        for (size_t i = (size_t)pb; i < h.p[1].n_recs; i++) l[k++] = h.p[1].recs[i];
        h.builder.epoch[1]++;                                           /* both rounds an earlier epoch's */
        gz_status_t st = sv_restart_with(&h, 1, l, k);
        CHECK(st == GZ_OK && h.p[1].e->exposures_lost && h.p[1].e->n_exposures == GZ_SIGN_MAX_EXPOSURES);   /* Kills core/signing/signing.c:3193 &&->|| */
        CHECK(exposed_of(h.p[1].e, a) != NULL && exposed_of(h.p[1].e, b) == NULL);
        h.builder.epoch[1]--;
    }
    free(l); free(copies);
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* gz_sign_resume: (1) a start without a crash on an engine left marked "no key" (by an earlier signing) begins a
 * member's next tier all the same; (2) every exit leaves no key behind, also with keys taken before the call;
 * (3) the round_ended records of the entries gz_sign_drop_scope marked, one a call, each once, and none for a
 * place past the entries. */
static void test_sv_resume_checks(void)
{
    harness_t h;
    gz_action_list_t list;
    int more = 0;
    uint8_t id[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 2, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    const long sg0 = sv_rec_at(&h, 1, GZ_SIGN_REC_ROUND_SIGNED, 0);
    CHECK(r0 && r0->def.n_tiers == 2 && sg0 > 0);
    if (!r0 || sg0 <= 0) { h_free(&h); return; }
    memcpy(id, r0->id, 32);
    /* (1) the journal cut after tier 0's round_signed: the resume begins tier 1 */
    CHECK(sv_start_from(&h, 1, h.p[1].recs, (size_t)sg0 + 1, 1) == GZ_OK && h_find(&h, 1, id) && h_find(&h, 1, id)->tier == 1 &&
          h_find(&h, 1, id)->tier_state[1] == GZ_SIGN_TIER_NONCES);               /* the control */
    h.p[1].e->no_key = 1;
    CHECK(sv_start_from(&h, 1, h.p[1].recs, (size_t)sg0 + 1, 0) == GZ_OK);   /* Kills core/signing/signing.c:3376 delete */
    CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->tier == 1 && h_find(&h, 1, id)->tier_state[1] == GZ_SIGN_TIER_NONCES);
    /* (2) keys taken before a resume: none left after it, when it ends well and when it fails */
    CHECK(h_restart(&h, 1) == GZ_OK && h_find(&h, 1, id));
    if (h_find(&h, 1, id)) {
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *r = h_find(&h, 1, id);
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(sv_plant_keys(e, r));
        CHECK(gz_sign_resume(e, &list, &more) == GZ_OK && !more && !e->failed);
        CHECK(sv_work_clear(e));   /* Kills core/signing/signing.c:3412 delete */
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(sv_plant_keys(e, r));
        e->load_have_prop = 1;                                          /* a proposal without its round_started */
        CHECK(gz_sign_resume(e, &list, &more) == GZ_ERR_CORRUPT && e->failed && list.count == 0);
        CHECK(sv_work_clear(e));
    }
    /* (3) a second round, then both exposure entries marked */
    CHECK(h_restart(&h, 1) == GZ_OK && h_begin(&h, 2, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    {
        gz_sign_t *e = h.p[1].e;
        gz_rmsg_got_t g[NFIELDS(T_ENDED)];
        uint8_t got[2][32];
        size_t ended = count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED);
        CHECK(e->n_exposures == 2);
        if (e->n_exposures == 2) {
            e->exposed[0].save_abandoned = e->exposed[1].save_abandoned = 1;
            for (int call = 0; call < 2; call++) {
                h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
                CHECK(gz_sign_resume(e, &list, &more) == GZ_OK && more == 1);
                h_apply(&h, 1, &list);
                CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 1 + (size_t)call);   /* Kills core/signing/signing.c:3385 delete */
                const h_rec_t *rec = &h.p[1].recs[h.p[1].n_recs - 1];
                CHECK(rec->type == GZ_SIGN_REC_ROUND_ENDED && gz_rmsg_fields(rec->b, rec->len, T_ENDED, NFIELDS(T_ENDED), g, NULL) == GZ_RMSG_OK);
                if (rec->type == GZ_SIGN_REC_ROUND_ENDED) memcpy(got[call], g[0].v, 32);
            }
            CHECK(!same(got[0], got[1], 32));   /* Kills core/signing/signing.c:3381 delete */
            CHECK(same(got[0], e->exposed[0].round_id, 32) && same(got[1], e->exposed[1].round_id, 32));
            h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_resume(e, &list, &more) == GZ_OK && more == 0);
            h_apply(&h, 1, &list);
            CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 2);
            /* the place just past the entries, marked like entry 0: not read */
            e->exposed[2] = e->exposed[0];
            e->exposed[2].save_abandoned = 1;
            h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_resume(e, &list, &more) == GZ_OK && more == 0);
            h_apply(&h, 1, &list);
            CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 2);   /* Kills core/signing/signing.c:3379 (?<![<>=!-])<(?![<=])-><= */
            memset(&e->exposed[2], 0, sizeof e->exposed[2]);
        }
    }
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* A list with one free slot less than none: one action already in it and no room for another. Returns the
 * action count to expect back after a call that fails for room (1). */
static size_t sv_list_full(gz_action_list_t *l, gz_action_t *slots, uint8_t *bytes, size_t n_bytes)
{
    gz_action_t a;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SET_TIMER; a.u.set_timer.timer_id = 1; a.u.set_timer.delay_ms = 1;
    gz_action_list_init(l, slots, 1, bytes, n_bytes);
    return gz_action_list_add(l, &a) == GZ_OK ? l->count : 0;
}

/* gz_sign_wipe leaves no key and no secret scalar behind. */
static void test_sv_wipe_clears(void)
{
    harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_t *e = h.p[1].e;
    const gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r != NULL);
    if (r) {
        CHECK(sv_plant_keys(e, r));
        memset(e->work_sk, 0x5a, sizeof e->work_sk);
        gz_sign_wipe(e);
        CHECK(sv_work_clear(e));                              /* Kills core/signing/signing.c:3931 delete */
        CHECK(all_zero(e->work_sk, sizeof e->work_sk));       /* Kills core/signing/signing.c:3932 delete */
    }
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

static int sv_commit0_stored_yes(struct w_builder *b, uint32_t g, const gz_sign_round_t *r, gz_pset_t *missing)
{
    (void)b; (void)g; (void)r; (void)missing;
    return 1;
}

/* gz_sign_commit0_stored: the host holding a tier until commitment 0 is stored (design 2: here the round made
 * one by hand before the last partial signatures came, the hook saying "not yet"), told it is stored, releases
 * it and leaves no key behind, also with keys taken before the call; the same call failing for room gives the
 * list back as it was. */
static void test_sv_commit0_wipes(void)
{
    for (int pass = 0; pass < 2; pass++) {
        harness_t h;
        gz_action_list_t list;
        gz_action_t slot1[1];
        uint8_t b1[64];
        long k = -1;
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        while (h.nq && (k = q_find(&h, 1, 0, GZ_SIGN_MSG_PARTIALS)) < 0) h_deliver(&h, 0, 0);
        gz_sign_round_t *hr = round_of(&h, 0);
        CHECK(k >= 0 && hr != NULL);
        if (k < 0 || !hr) { h_free(&h); continue; }
        hr->def.design2 = 1;
        h_deliver(&h, (size_t)k, 0);
        CHECK(hr->state == GZ_SIGN_ROUND_ACTIVE && hr->tier_state[hr->tier] == GZ_SIGN_TIER_SIGNED && h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0);
        h.builder.commit0_hook = sv_commit0_stored_yes;
        if (pass == 0) {
            const size_t c0 = sv_list_full(&list, slot1, b1, sizeof b1), u0 = list.used;
            CHECK(c0 == 1 && gz_sign_commit0_stored(h.p[0].e, hr->def.outer_digest, &list) == GZ_ERR_NO_SPACE);
            CHECK(list.count == c0 && list.used == u0 && sv_work_clear(h.p[0].e));   /* Kills core/signing/signing.c:3706 delete */
        } else {
            h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(sv_plant_keys(h.p[0].e, hr));
            CHECK(gz_sign_commit0_stored(h.p[0].e, hr->def.outer_digest, &list) == GZ_OK && list.count > 0);
            CHECK(sv_work_clear(h.p[0].e));   /* Kills core/signing/signing.c:3710 delete */
            h_apply(&h, 0, &list);
            CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) > 0);
        }
        h.builder.commit0_hook = NULL;
        h_free(&h);
    }
}

/* The place just past the kept rounds (the refused identifiers' ring, which follows them) made to read as a
 * kept round of `scope`, for the walks over the kept rounds one place too far. ok: the fields lie there. */
static gz_sign_kept_t *sv_past_kept(gz_sign_t *e, int *ok)
{
    size_t base = offsetof(gz_sign_t, kept) + sizeof e->kept;
    size_t top = offsetof(gz_sign_kept_t, scope) + 32;
    if (offsetof(gz_sign_kept_t, used) + 1 > top) top = offsetof(gz_sign_kept_t, used) + 1;
    *ok = base == offsetof(gz_sign_t, known) && top <= sizeof e->known;
    return (gz_sign_kept_t *)((uint8_t *)e + base);
}
static int sv_keep_none(void *ctx, const uint8_t scope[32]) { (void)ctx; (void)scope; return 0; }

/* The member's calls by lobby: gz_sign_drop_scope, gz_sign_forget_scope, gz_sign_forget_kept_unless,
 * gz_sign_partials_out, gz_sign_holds_scope and gz_sign_archive_scope's argument check. Rounds A and B in two
 * lobbies (no start after: a start rebuilds the world's lobby only). */
static void test_sv_scope_calls(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t ia[32], ib[32], sa[32], sb[32], s9[32];
    static uint8_t known_keep[sizeof ((gz_sign_t *)0)->known];
    int ok = 0;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *ra = h_newest(&h, 1);
    CHECK(ra != NULL);
    if (!ra) { h_free(&h); return; }
    memcpy(ia, ra->id, 32); memcpy(sa, ra->def.outer_digest, 32);
    g_w_lobby = 1;                                                      /* round B in another lobby */
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    g_w_lobby = 0;                                                      /* (a start rebuilds round A only now) */
    const gz_sign_round_t *rb = h_newest(&h, 1);
    CHECK(rb && !same(rb->id, ia, 32) && !same(rb->def.outer_digest, sa, 32));
    if (!rb) { h_free(&h); return; }
    memcpy(ib, rb->id, 32); memcpy(sb, rb->def.outer_digest, 32);
    memset(s9, 0x9d, 32);
    gz_sign_t *e = h.p[1].e;

    /* holds_scope and archive_scope: a missing argument */
    CHECK(gz_sign_holds_scope(NULL, sa) == 0 && gz_sign_holds_scope(e, NULL) == 0);   /* Kills core/signing/signing.c:3822 \|\|->&& */ /* Kills core/signing/signing.c:3822 return 0;->return 1; */
    CHECK(gz_sign_holds_scope(e, sa) == 1);                                            /* the control */
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_archive_scope(NULL, sa, &list) == GZ_ERR_ARGUMENT && list.count == 0);   /* Kills core/signing/signing.c:3887 \|\|->&& */

    /* the place past the kept rounds read as a kept round of lobby s9: no walk reads it */
    gz_sign_kept_t *pk = sv_past_kept(e, &ok);
    CHECK(ok);
    if (ok) {
        memcpy(known_keep, e->known, sizeof known_keep);
        pk->used = 1; memcpy(pk->scope, s9, 32);
        CHECK(gz_sign_holds_scope(e, s9) == 0);   /* Kills core/signing/signing.c:3825 (?<![<>=!-])<(?![<=])-><= */
        gz_sign_forget_scope(e, s9);
        CHECK(pk->used == 1 && same(pk->scope, s9, 32));   /* Kills core/signing/signing.c:3718 (?<![<>=!-])<(?![<=])-><= */
        gz_sign_forget_kept_unless(e, sv_keep_none, NULL);
        CHECK(pk->used == 1 && same(pk->scope, s9, 32));   /* Kills core/signing/signing.c:3778 (?<![<>=!-])<(?![<=])-><= */
        memcpy(e->known, known_keep, sizeof known_keep);
    }

    /* the place past the exposure entries read as an Unfinished creation of lobby s9: not read */
    {
        gz_sign_exposed_t *x = &e->exposed[e->n_exposures];
        CHECK(e->n_exposures == 2);
        memset(x, 0, sizeof *x);
        memset(x->round_id, 0x9e, 32); x->has_scope = 1; memcpy(x->scope, s9, 32);
        x->purpose = GZ_SIGN_PURPOSE_CREATION; x->state = GZ_SIGN_ROUND_UNFINISHED;
        CHECK(gz_sign_partials_out(e, s9) == GZ_SIGN_OUT_NONE);   /* Kills core/signing/signing.c:3796 (?<![<>=!-])<(?![<=])-><= */
        gz_sign_drop_scope(e, s9);
        CHECK(x->state == GZ_SIGN_ROUND_UNFINISHED && !x->save_abandoned);   /* Kills core/signing/signing.c:3767 (?<![<>=!-])<(?![<=])-><= */
        /* counted, the same entry is Abandoned by the drop (and marked to be saved) */
        e->n_exposures++;
        CHECK(gz_sign_partials_out(e, s9) == GZ_SIGN_OUT_THIS);
        gz_sign_drop_scope(e, s9);
        CHECK(x->state == GZ_SIGN_ROUND_ABANDONED && x->save_abandoned);   /* Kills core/signing/signing.c:3770 \|\|->&& */ /* Kills core/signing/signing.c:3771 delete */
        e->n_exposures--;
        memset(x, 0, sizeof *x);
    }

    /* the place past the round slots read as an Active round of lobby s9: the drop leaves it */
    {
        gz_sign_round_t *pr = sv_past_rounds(e, &ok);
        CHECK(ok);
        if (ok) {
            memcpy(known_keep, e->known, sizeof known_keep);
            pr->state = GZ_SIGN_ROUND_ACTIVE; memcpy(pr->def.outer_digest, s9, 32); pr->def.purpose = GZ_SIGN_PURPOSE_CREATION;
            for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) CHECK(!(e->kept[k].used && same(e->kept[k].scope, s9, 32)));
            gz_sign_drop_scope(e, s9);
            CHECK(pr->state == GZ_SIGN_ROUND_ACTIVE && same(pr->def.outer_digest, s9, 32));   /* Kills core/signing/signing.c:3739 (?<![<>=!-])<(?![<=])-><= */
            memset(e->kept, 0, sizeof e->kept);
            memcpy(e->known, known_keep, sizeof known_keep);
        }
    }

    /* round A's lobby dropped: round A leaves, nothing of another lobby does */
    gz_sign_drop_scope(e, sa);
    CHECK(h_find(&h, 1, ia) == NULL && h_find(&h, 1, ib) != NULL);   /* Kills core/signing/signing.c:3741 \|\|->&& */
    /* a close round held, in a signer port: dropped, its signer round closed */
    {
        gz_sign_round_t *r = (gz_sign_round_t *)(uintptr_t)h_find(&h, 1, ib);
        gz_sign_signer_t saved = e->cfg.signer;
        CHECK(r != NULL);
        if (r) {
            e->cfg.signer.open = sv_open; e->cfg.signer.close = sv_close;
            sv_n_closed = 0;
            r->def.purpose = GZ_SIGN_PURPOSE_CLOSE; r->sg_handle = 0x55;
            gz_sign_drop_scope(e, sb);
            CHECK(h_find(&h, 1, ib) == NULL && sv_n_closed == 1 && sv_closed[0] == 0x55);   /* Kills core/signing/signing.c:3746 delete */
            e->cfg.signer = saved;
        }
    }
    h_free(&h);
}

/* gz_sign_resolve and gz_sign_archive_scope failing for room give the list back as it was. */
static void test_sv_list_back(void)
{
    harness_t h;
    gz_action_list_t list;
    gz_action_t slot1[1];
    uint8_t b1[64], ia[32], sa[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *ra = h_newest(&h, 1);
    CHECK(ra != NULL);
    if (!ra) { h_free(&h); return; }
    memcpy(ia, ra->id, 32); memcpy(sa, ra->def.outer_digest, 32);
    gz_sign_t *e = h.p[1].e;
    {
        size_t c0 = sv_list_full(&list, slot1, b1, sizeof b1), u0 = list.used;
        CHECK(c0 == 1 && gz_sign_resolve(e, ia, GZ_SIGN_END_ABANDONED, &list) == GZ_ERR_NO_SPACE);
        CHECK(list.count == c0 && list.used == u0);   /* Kills core/signing/signing.c:3861 delete */
    }
    CHECK(h_restart(&h, 1) == GZ_OK);
    e = h.p[1].e;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(e, ia, GZ_SIGN_END_ABANDONED, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    {
        size_t c0 = sv_list_full(&list, slot1, b1, sizeof b1), u0 = list.used;
        CHECK(c0 == 1 && gz_sign_archive_scope(e, sa, &list) == GZ_ERR_NO_SPACE);
        CHECK(list.count == c0 && list.used == u0);   /* Kills core/signing/signing.c:3902 delete */
    }
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_free(&h);
}

/* gz_sign_cancel: a member in its nonce step erases its saved nonces (none resent after); a host failing for room
 * gives the list back as it was. */
static void test_sv_cancel_checks(void)
{
    harness_t h;
    gz_action_list_t list;
    gz_action_t slot1[1];
    uint8_t b1[64], scope[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1), *hr = round_of(&h, 0);
    CHECK(r && hr && r->nonces_len > 0);
    if (r && hr) {
        memcpy(scope, r->def.outer_digest, 32);
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_cancel(h.p[1].e, scope, &list) == GZ_OK);
        h_apply(&h, 1, &list);
        CHECK(r->nonces_len == 0);   /* Kills core/signing/signing.c:3664 delete */
        size_t c0 = sv_list_full(&list, slot1, b1, sizeof b1), u0 = list.used;
        CHECK(c0 == 1 && gz_sign_cancel(h.p[0].e, scope, &list) == GZ_ERR_NO_SPACE);
        CHECK(list.count == c0 && list.used == u0);   /* Kills core/signing/signing.c:3652 delete */
    }
    h_free(&h);
}

/* Three rounds of host 0 and member 1 (in three lobbies), both in the nonce step (what is sent to the host is
 * lost), in slots 0 to 2 of each. */
static int sv_three_waiting(harness_t *h)
{
    h_init(h, 1);
    h->drop_to |= 1u << 0;
    for (int i = 0; i < 3; i++) {
        g_w_lobby = (uint32_t)i;                                        /* one running attempt a lobby */
        if (h_begin(h, 1, 1, 0) != GZ_OK) { g_w_lobby = 0; return 0; }
        h_flush(h, 1000);
    }
    g_w_lobby = 0;
    for (int i = 0; i < 3; i++)
        if (h->p[0].e->rounds[i].state != GZ_SIGN_ROUND_ACTIVE || h->p[1].e->rounds[i].state != GZ_SIGN_ROUND_ACTIVE ||
            h->p[1].e->rounds[i].tier_state[0] != GZ_SIGN_TIER_NONCES) return 0;
    return h->p[0].e->rounds[3].state == GZ_SIGN_ROUND_FREE && h->p[1].e->rounds[3].state == GZ_SIGN_ROUND_FREE;
}

/* The tick (R3): at most one round's deadline action in a tick, the next found round-robin from the slot after
 * the one that acted. Three rounds all due, the last tick having stopped at slot 0 (so the next starts at slot
 * 1): the first tick acts on slot 1 only, the second on slot 2 (not on slot 0, which comes last). For each
 * deadline: the member's nonce step, its unfinished deadline, the host's nonce step, and the host's release. */
static void test_sv_tick_round_robin(void)
{
    harness_t h;
    gz_sign_t *e;
    /* the member's nonce step */
    CHECK(sv_three_waiting(&h));
    e = h.p[1].e;
    for (int i = 0; i < 3; i++) e->rounds[i].ticks = e->rounds[i].nonce_ticks - 1;
    e->rr = 1;
    h_tick(&h, 1);
    CHECK(e->rounds[1].state == GZ_SIGN_ROUND_ABORTED);
    CHECK(e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE && e->rounds[2].state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:3532 delete */
    h_tick(&h, 1);
    CHECK(e->rounds[2].state == GZ_SIGN_ROUND_ABORTED && e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:3532 \+ 1\b->- 1 */
    h_free(&h);

    /* the member's unfinished deadline (Unfinished creations, due) */
    CHECK(sv_three_waiting(&h));
    e = h.p[1].e;
    e->cfg.unfinished_ticks = 1;
    for (int i = 0; i < 3; i++) { e->rounds[i].state = GZ_SIGN_ROUND_UNFINISHED; e->rounds[i].ticks = 5; }
    e->rr = 1;
    h_tick(&h, 1);
    CHECK(e->rounds[1].state == GZ_SIGN_ROUND_ABANDONED);
    CHECK(e->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED && e->rounds[2].state == GZ_SIGN_ROUND_UNFINISHED);   /* Kills core/signing/signing.c:3546 delete */
    h_tick(&h, 1);
    CHECK(e->rounds[2].state == GZ_SIGN_ROUND_ABANDONED && e->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED);   /* Kills core/signing/signing.c:3546 \+ 1\b->- 1 */
    h_free(&h);

    /* the host's nonce step; then, slot 1 failed before slot 0 in the scan, a failed round is not due */
    CHECK(sv_three_waiting(&h));
    e = h.p[0].e;
    for (int i = 0; i < 3; i++) e->rounds[i].ticks = e->rounds[i].nonce_ticks - 1;
    e->rr = 1;
    h_tick(&h, 0);
    CHECK(e->rounds[1].state == GZ_SIGN_ROUND_FAILED);
    CHECK(e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE && e->rounds[2].state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:3524 delete */
    h_tick(&h, 0);
    CHECK(e->rounds[2].state == GZ_SIGN_ROUND_FAILED && e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:3524 \+ 1\b->- 1 */
    e->rr = 1;
    h_tick(&h, 0);
    CHECK(e->rounds[0].state == GZ_SIGN_ROUND_FAILED);   /* Kills core/signing/signing.c:2963 return 0;->return 1; */
    h_free(&h);

    /* the host's signing budget past for two rounds: one fails in a tick */
    CHECK(sv_three_waiting(&h));
    e = h.p[0].e;
    e->rounds[0].budget_end_ms = 1; e->rounds[1].budget_end_ms = 1;
    e->rr = 0;
    g_h_now = 5;
    h_tick(&h, 0);
    CHECK(e->rounds[0].state == GZ_SIGN_ROUND_FAILED && e->rounds[0].why == GZ_SIGN_WHY_BUDGET);
    CHECK(e->rounds[1].state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:2968 return 1;->return 0; */
    g_h_now = 0;
    h_free(&h);

    /* the host's release (design 2: each round made one by hand before its last partial signatures came, the
     * commitment hook saying "not yet", then "stored") */
    h_init(&h, 1);
    e = h.p[0].e;
    for (int i = 0; i < 3; i++) {
        long k = -1;
        g_w_lobby = (uint32_t)i;
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        while (h.nq && (k = q_find(&h, 1, 0, GZ_SIGN_MSG_PARTIALS)) < 0) h_deliver(&h, 0, 0);
        CHECK(k >= 0 && e->rounds[i].state == GZ_SIGN_ROUND_ACTIVE);
        if (k < 0) break;
        e->rounds[i].def.design2 = 1;
        h_deliver(&h, (size_t)k, 0);
        CHECK(e->rounds[i].tier_state[0] == GZ_SIGN_TIER_SIGNED);
    }
    g_w_lobby = 0;
    while (h.nq) h_drop_msg(&h, 0);
    h.builder.commit0_hook = sv_commit0_stored_yes;
    e->rr = 1;
    h_tick(&h, 0);
    CHECK(e->rounds[1].tier_state[0] == GZ_SIGN_TIER_DONE);
    CHECK(e->rounds[0].tier_state[0] == GZ_SIGN_TIER_SIGNED && e->rounds[2].tier_state[0] == GZ_SIGN_TIER_SIGNED);   /* Kills core/signing/signing.c:3522 delete */
    h_tick(&h, 0);
    CHECK(e->rounds[2].tier_state[0] == GZ_SIGN_TIER_DONE && e->rounds[0].tier_state[0] == GZ_SIGN_TIER_SIGNED);   /* Kills core/signing/signing.c:3522 \+ 1\b->- 1 */
    h.builder.commit0_hook = NULL;
    h_free(&h);
}

/* "A few in a step" (at most GZ_SIGN_MAX_ROUNDS round_ended records, so that they always fit one step's
 * actions): C11's funding deadline over the held rounds and then the exposure entries, and the tick's unfinished
 * deadline over the entries. */
static void test_sv_ended_per_step(void)
{
    harness_t h;
    gz_event_t ev;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    gz_sign_t *e = h.p[1].e;
    CHECK(e->rounds[0].state == GZ_SIGN_ROUND_COMPLETE && e->n_exposures == 1);
    if (e->rounds[0].state != GZ_SIGN_ROUND_COMPLETE || e->n_exposures != 1) { h_free(&h); return; }
    const size_t n0 = e->n_exposures;
    /* every slot a Complete round past its funding deadline, and one entry more past it: the slots take the step */
    e->cfg.funding_deadline_blocks = 1;
    e->rounds[0].ack_tip = 1;
    for (int i = 1; i < GZ_SIGN_MAX_ROUNDS; i++) { e->rounds[i] = e->rounds[0]; e->rounds[i].id[0] ^= (uint8_t)i; e->rounds[i].id[1] ^= 0x5a; }
    {
        gz_sign_exposed_t *x = &e->exposed[n0];
        memset(x, 0, sizeof *x);
        memset(x->round_id, 0x71, 32); x->state = GZ_SIGN_ROUND_COMPLETE; x->ack_tip = 1; x->purpose = GZ_SIGN_PURPOSE_CREATION;
        e->n_exposures = n0 + 1;
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN; ev.u.chain.kind = GZ_CHAIN_NEW_TIP; ev.u.chain.height = 10;
    size_t ended = count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED);
    h_event(&h, 1, &ev);
    CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS);
    CHECK(e->exposed[n0].state == GZ_SIGN_ROUND_COMPLETE);   /* Kills core/signing/signing.c:3491 delete */
    /* the slots settled: GZ_SIGN_MAX_ROUNDS + 1 entries past the deadline, of which a step takes GZ_SIGN_MAX_ROUNDS */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS + 1; i++) {
        gz_sign_exposed_t *x = &e->exposed[n0 + (size_t)i];
        memset(x, 0, sizeof *x);
        memset(x->round_id, 0x72, 32); x->round_id[0] = (uint8_t)i;
        x->state = GZ_SIGN_ROUND_COMPLETE; x->ack_tip = 1; x->purpose = GZ_SIGN_PURPOSE_CREATION;
    }
    e->n_exposures = n0 + GZ_SIGN_MAX_ROUNDS + 1;
    ended = count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED);
    h_event(&h, 1, &ev);
    CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS);   /* Kills core/signing/signing.c:3499 delete */
    CHECK(e->exposed[n0 + GZ_SIGN_MAX_ROUNDS].state == GZ_SIGN_ROUND_COMPLETE);
    /* the same entries Unfinished, their deadline due: a tick abandons GZ_SIGN_MAX_ROUNDS */
    e->cfg.unfinished_ticks = 1;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS + 1; i++) { e->exposed[n0 + (size_t)i].state = GZ_SIGN_ROUND_UNFINISHED; e->exposed[n0 + (size_t)i].ticks = 0; }
    ended = count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED);
    h_tick(&h, 1);
    CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS);   /* Kills core/signing/signing.c:3561 delete */
    CHECK(e->exposed[n0 + GZ_SIGN_MAX_ROUNDS].state == GZ_SIGN_ROUND_UNFINISHED);
    memset(&e->exposed[n0], 0, (GZ_SIGN_MAX_ROUNDS + 1) * sizeof e->exposed[0]);
    e->n_exposures = n0;
    h_free(&h);
}

/* unfinished_due (the unfinished deadline of a member's round, on the keep clock since its exposure record):
 * no entry, not due (nothing read through it); the places past the entries not read; due exactly when
 * unfinished_ticks ticks of time have passed. */
static void test_sv_unfinished_due(void)
{
    harness_t h;
    uint8_t q[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    gz_sign_t *e = h.p[1].e;
    const size_t n = e->n_exposures;
    CHECK(n == 1 && n + 5 < GZ_SIGN_MAX_EXPOSURES);
    if (n != 1) { h_free(&h); return; }
    memset(q, 0x6b, 32);
    e->cfg.unfinished_ticks = 10;
    g_h_now = 1000000;
    const uint64_t now = keep_clock(e);
    CHECK(now >= 1000000);
    CHECK(unfinished_due(e, 0, q) == 0);   /* Kills core/signing/signing.c:3470 \|\|->&& */
    {
        gz_sign_exposed_t *x = &e->exposed[n], *y = &e->exposed[n + 5];
        memset(x, 0, sizeof *x); memcpy(x->round_id, q, 32); x->has_scope = 1; x->since_ms = 1;
        CHECK(unfinished_due(e, 0, q) == 0);   /* Kills core/signing/signing.c:3468 (?<![<>=!-])<(?![<=])-><= */
        *y = *x; memset(x, 0, sizeof *x);
        CHECK(unfinished_due(e, 0, q) == 0);   /* Kills core/signing/signing.c:3468 &&->|| */
        memset(y, 0, sizeof *y);
    }
    {
        gz_sign_exposed_t *z = &e->exposed[0];
        z->has_scope = 1;
        z->since_ms = now - (uint64_t)e->cfg.unfinished_ticks * e->cfg.tick_ms;
        CHECK(unfinished_due(e, 0, z->round_id) == 1);   /* Kills core/signing/signing.c:3472 >=->> */
        z->since_ms++;
        CHECK(unfinished_due(e, 0, z->round_id) == 0);
    }
    g_h_now = 0;
    h_free(&h);
}

/* member_begin_tier: (a) a nonce the engine cannot make (one is made already) is a fault, not the signer's
 * refusal, whatever an earlier call left marked; (b) a tier with nothing of this member's is done for it, and
 * its nonces are for the next tier with items of its (the round's tier 0 relabelled as tier 1 by hand, its
 * nonces wiped). */
static void test_sv_begin_tier(void)
{
    for (int pass = 0; pass < 2; pass++) {
        harness_t h;
        gz_action_list_t list;
        emit_t em;
        h_init(&h, 1);
        CHECK(h_begin(&h, 2, 1, 0) == GZ_OK);
        deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
        gz_sign_t *e = h.p[1].e;
        gz_sign_round_t *r = round_of(&h, 1);
        CHECK(r && r->def.n_tiers == 2 && r->tier == 0 && count_items(r, r->me, 0) > 0 && count_items(r, r->me, 1) > 0);
        if (!r || r->def.n_tiers != 2) { h_free(&h); continue; }
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        em.out = &list; em.st = GZ_OK; em.e = e;
        if (pass == 0) {
            e->port_refused = 1;
            member_begin_tier(e, r, 0, &em);
            CHECK(em.st == GZ_ERR_ARGUMENT && r->state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:1629 delete */
        } else {
            const uint16_t mine = (uint16_t)(count_items(r, r->me, 0) + count_items(r, r->me, 1));
            for (int i = 0; i < r->def.n_items; i++) if (r->def.items[i].tier == 0) r->def.items[i].tier = 1;
            wipe_nonces(r);
            memset(r->slot_have, 0, sizeof r->slot_have);
            r->tier_state[0] = GZ_SIGN_TIER_NONE;
            CHECK(count_items(r, r->me, 0) == 0 && count_items(r, r->me, 1) == mine);
            member_begin_tier(e, r, 0, &em);
            CHECK(em.st == GZ_OK && r->tier == 1 && r->tier_state[0] == GZ_SIGN_TIER_DONE);   /* Kills core/signing/signing.c:1610 delete */
            CHECK(r->tier_state[1] == GZ_SIGN_TIER_NONCES && r->nonces_len > 0);
        }
        drop_keys(e);
        h_free(&h);
    }
}

/* The host's answers from a kept round (a round that left the slots, kept compactly): to a status of member 1,
 * one tier result per tier holding its items, each for this round (a kept round of 4 tiers, one item each);
 * none to a message for another round, nor to a round_propose naming it. */
static void test_sv_kept_answers(void)
{
    harness_t h;
    gz_action_list_t list;
    emit_t em;
    gz_link_t link;
    gz_sign_msg_t m;
    uint8_t other[32];
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    gz_sign_kept_t *k = &e0->kept[0];
    CHECK(!k->used);
    memset(k, 0, sizeof *k);
    k->used = 1; memset(k->scope, 0x5B, 32); memset(k->id, 0x4E, 32);
    k->n_participants = 2; k->state = GZ_SIGN_ROUND_COMPLETE; k->n_tiers = 4; k->n_items = 4; k->tiers_done = 0x0F;
    memcpy(k->ckeys[0], w_ckey(&h.builder, 0), 33); memcpy(k->ckeys[1], w_ckey(&h.builder, 1), 33);
    for (int i = 0; i < 4; i++) { k->item_tier[i] = (uint8_t)i; gz_pset_add(&k->item_signers[i], 1); memset(k->final_sig[i], 0x30 + i, 64); }
    memset(&link, 0, sizeof link);
    memcpy(link.local.key, k->ckeys[0], 33); memcpy(link.remote.key, k->ckeys[1], 33);
    memset(&m, 0, sizeof m);
    m.kind = GZ_SIGN_MSG_STATUS; m.scope = k->scope; m.round_id = k->id;
    sv_em(&em, &list, e0);
    kept_message(e0, k, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 4);   /* Kills core/signing/signing.c:2794 delete */
    for (size_t a = 0; a < list.count && a < 4; a++) {
        const gz_action_t *x = &list.slots[a];
        CHECK(x->kind == GZ_ACTION_SEND && x->u.send.kind == GZ_SIGN_MSG_RESULT && x->u.send.records.len > 34 &&
              x->u.send.records.data[0] == 2 && x->u.send.records.data[1] == 32 && same(x->u.send.records.data + 2, k->id, 32));
    }
    /* a tier bit past the count (keep_round never sets one): the answers are the same, each for this round */
    k->tiers_done = 0x1F; k->answered = 0;
    sv_em(&em, &list, e0);
    kept_message(e0, k, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 4);
    for (size_t a = 0; a < list.count && a < 4; a++)
        CHECK(list.slots[a].u.send.records.len > 34 && same(list.slots[a].u.send.records.data + 2, k->id, 32));   /* Kills core/signing/signing.c:2799 (?<![<>=!-])<(?![<=])-><= */
    k->tiers_done = 0x0F;
    drop_keys(e0);
    /* through host_message: another round's identifier, then a round_propose naming the kept round */
    memset(other, 0x4F, 32);
    k->answered = 0;
    m.round_id = other;
    sv_em(&em, &list, e0);
    host_message(e0, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 0);   /* Kills core/signing/signing.c:2725 &&->|| */
    k->answered = 0;
    m.round_id = k->id; m.kind = GZ_SIGN_MSG_PROPOSE;
    sv_em(&em, &list, e0);
    host_message(e0, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 0);
    k->answered = 0;
    m.round_id = NULL; m.kind = GZ_SIGN_MSG_STATUS;                     /* a status naming no round */
    sv_em(&em, &list, e0);
    host_message(e0, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 0);   /* Kills core/signing/signing.c:2720 \|\|->&& */
    m.round_id = k->id;
    k->answered = 0;
    m.kind = GZ_SIGN_MSG_STATUS;                                        /* the control */
    sv_em(&em, &list, e0);
    host_message(e0, &link, &m, &em);
    CHECK(em.st == GZ_OK && list.count == 4);
    drop_keys(e0);
    memset(k, 0, sizeof *k);
    memset(&e0->pending, 0, sizeof e0->pending);
    h_free(&h);
}

static uint8_t sv_retry_ids[32];
static int sv_retry_no_proposal(void *ctx, const gz_sign_retry_in_t *in, gz_sign_begin_t *next)
{
    (void)ctx; (void)in;
    memset(next, 0, sizeof *next);
    memset(sv_retry_ids, 0x3c, 32);
    next->check_id = sv_retry_ids; next->scope = sv_retry_ids; next->has_attempt = 1; next->attempt = 2;
    return 1;
}

/* A round_abort from a member that is not signed by it does not fail the host's round; signed, it does (and the
 * retry hook's next attempt, given without its proposal, is refused). */
static void test_sv_host_abort_signed(void)
{
    harness_t h;
    uint8_t msg[512], reason[2] = {0, 1};
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    gz_sign_round_t *hr = round_of(&h, 0);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE);
    if (!hr) { h_free(&h); return; }
    w_rec_t recs[2] = {{2, hr->id, 32}, {4, reason, 2}};
    size_t n = w_message(msg, sizeof msg, GZ_SIGN_MSG_ABORT, recs, 2, 1);
    CHECK(n > 64);
    msg[n - 1] ^= 1;
    CHECK(h_inject(&h, 1, 0, msg, n) == GZ_OK);
    CHECK(hr->state == GZ_SIGN_ROUND_ACTIVE);   /* Kills core/signing/signing.c:2765 &&->|| */
    msg[n - 1] ^= 1;                                                    /* the control */
    h.p[0].e->cfg.retry = sv_retry_no_proposal;                         /* its next attempt: a begin without a proposal */
    CHECK(h_inject(&h, 1, 0, msg, n) == GZ_OK);
    CHECK(hr->state == GZ_SIGN_ROUND_FAILED && !h.p[0].e->failed);   /* Kills core/signing/signing.c:2826 \|\|->&& */
    h_free(&h);
}

/* gz_sign_begin: a begin without its attempt is refused before anything changes (counted, an outcome, no round,
 * no attempt number used); a (check, attempt)
 * of a kept round, or of a held one, is ignored (counted); the same begin otherwise starts its round. */
static void test_sv_begin_refusals(void)
{
    harness_t h;
    static w_begin_t wb;
    gz_action_list_t list;
    uint8_t p[W_PARAMS];
    h_init(&h, 1);
    gz_sign_t *e0 = h.p[0].e;
    w_params(p, 1, 77, w_mask(1), 0);
    CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
    const uint64_t rej = e0->counters[GZ_SIGN_COUNT_REJECTED];
    const size_t o0 = h.builder.n_outcomes;
    const uint64_t ac0 = e0->attempt_counter;
    wb.b.has_attempt = 0;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_begin(e0, &wb.b, &list) == GZ_OK && gz_sign_latest(e0) == NULL);
    CHECK(e0->attempt_counter == ac0);   /* Kills core/signing/signing.c:2844 \|\|->&& */
    CHECK(e0->counters[GZ_SIGN_COUNT_REJECTED] == rej + 1 && h.builder.n_outcomes == o0 + 1);
    wb.b.has_attempt = 1;
    {
        gz_sign_kept_t *k = &e0->kept[0];
        CHECK(!k->used);
        memset(k, 0, sizeof *k);
        k->used = 1; memcpy(k->check_id, wb.b.check_id, 32); k->attempt = wb.b.attempt;
        const uint64_t ign = e0->counters[GZ_SIGN_COUNT_IGNORED];
        h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        const size_t o1 = h.builder.n_outcomes;
        CHECK(gz_sign_begin(e0, &wb.b, &list) == GZ_OK && gz_sign_latest(e0) == NULL && h.builder.n_outcomes == o1);
        CHECK(e0->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);   /* Kills core/signing/signing.c:2840 delete */
        memset(k, 0, sizeof *k);
    }
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_begin(e0, &wb.b, &list) == GZ_OK && gz_sign_latest(e0) != NULL);   /* the control */
    const gz_sign_round_t *r1 = gz_sign_latest(e0);
    const uint64_t ign = e0->counters[GZ_SIGN_COUNT_IGNORED];
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_begin(e0, &wb.b, &list) == GZ_OK && list.count == 0 && gz_sign_latest(e0) == r1);
    CHECK(e0->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);
    h_free(&h);
}

/* A tick with a round held leaves the timer set; a member's cancel of one lobby leaves another lobby's round
 * as it was; a member that will not ack tells its lobby Retry. */
static void test_sv_tick_cancel_refuse(void)
{
    harness_t h;
    gz_action_list_t list;
    gz_event_t ev;
    emit_t em;
    CHECK(sv_three_waiting(&h));
    gz_sign_t *e = h.p[1].e;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED; ev.u.timer.timer_id = 0x5347u;
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_handle(e, &ev, &list) == GZ_OK);
    {
        int timer = 0;
        for (size_t a = 0; a < list.count; a++) timer |= list.slots[a].kind == GZ_ACTION_SET_TIMER;
        CHECK(timer && e->timer_on);
    }
    h_apply(&h, 1, &list);
    const uint32_t n1 = e->rounds[1].nonces_len;
    CHECK(n1 > 0 && e->rounds[0].nonces_len > 0 && !e->rounds[1].reported);
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_cancel(e, e->rounds[0].def.outer_digest, &list) == GZ_OK);
    CHECK(e->rounds[0].nonces_len == 0);
    CHECK(e->rounds[1].nonces_len == n1 && !e->rounds[1].reported);   /* Kills core/signing/signing.c:3662 &&->|| */
    const size_t m0 = h.builder.m_n_outcomes[1];
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    em.out = &list; em.st = GZ_OK; em.e = e;
    member_refuse_ack(e, &e->rounds[2], GZ_SIGN_WHY_ACK_REFUSED, &em);
    CHECK(em.st == GZ_OK && e->rounds[2].state == GZ_SIGN_ROUND_UNFINISHED);
    CHECK(h.builder.m_n_outcomes[1] == m0 + 1 && h.builder.m_outcomes[1][m0] == GZ_SIGN_OUTCOME_RETRY);   /* Kills core/signing/signing.c:2102 delete */
    h_free(&h);
}

/* abort_blame for a member's abort saying "superseded" (6): excused only by a round of the same funding output
 * that may have released, held or kept; a kept round of another output, or the place just past the item list,
 * excuses nobody. members_missing reads the items below the count only. */
static void test_sv_blame_and_missing(void)
{
    harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_t *e0 = h.p[0].e;
    gz_sign_round_t *r = round_of(&h, 0);
    CHECK(r != NULL);
    if (!r) { h_free(&h); return; }
    {
        gz_sign_kept_t *k = &e0->kept[0];
        CHECK(!k->used);
        memset(k, 0, sizeof *k);
        k->used = 1; k->released = 0; memcpy(k->funding_txid, r->def.funding_txid, 32); k->funding_vout = r->def.funding_vout + 1;
        gz_pset_t b = abort_blame(e0, r, 1, 6);
        CHECK(gz_pset_has(&b, 1));   /* Kills core/signing/signing.c:2683 &&->|| */
        k->released = 1; k->funding_vout = r->def.funding_vout;          /* the control */
        b = abort_blame(e0, r, 1, 6);
        CHECK(gz_pset_empty(&b));
        memset(k, 0, sizeof *k);
    }
    {
        /* the bytes just past the slots read as a round of the same funding output that may have released
         * (left at a host restart): no slot round, so member 1 is blamed */
        static uint8_t saved[sizeof e0->kept];
        size_t base = offsetof(gz_sign_t, rounds) + sizeof e0->rounds, end = offsetof(gz_sign_t, kept) + sizeof e0->kept;
        size_t d = offsetof(gz_sign_round_t, def), top = 0;
        size_t ends[] = {offsetof(gz_sign_round_t, state) + 1, offsetof(gz_sign_round_t, why) + 1,
                         d + offsetof(gz_sign_def_t, funding_txid) + 32, d + offsetof(gz_sign_def_t, funding_vout) + 4,
                         d + offsetof(gz_sign_def_t, n_tiers) + 1};
        for (size_t q = 0; q < sizeof ends / sizeof ends[0]; q++) if (ends[q] > top) top = ends[q];
        CHECK(base == offsetof(gz_sign_t, kept) && base + top <= end);
        if (base == offsetof(gz_sign_t, kept) && base + top <= end) {
            gz_sign_round_t *past = (gz_sign_round_t *)((uint8_t *)e0 + base);
            memcpy(saved, e0->kept, sizeof saved);
            past->state = GZ_SIGN_ROUND_FAILED; past->why = GZ_SIGN_WHY_HOST_RESTART; past->def.n_tiers = 0;
            memcpy(past->def.funding_txid, r->def.funding_txid, 32); past->def.funding_vout = r->def.funding_vout;
            CHECK(may_have_released(past, past->why));
            for (int q = 0; q < GZ_SIGN_MAX_KEPT; q++)   /* no kept entry excuses either */
                CHECK(!(e0->kept[q].used && e0->kept[q].released && same(e0->kept[q].funding_txid, r->def.funding_txid, 32) &&
                        e0->kept[q].funding_vout == r->def.funding_vout));
            gz_pset_t b = abort_blame(e0, r, 1, 6);
            CHECK(gz_pset_has(&b, 1));   /* Kills core/signing/signing.c:2675 (?<![<>=!-])<(?![<=])-><= */
            memcpy(e0->kept, saved, sizeof saved);
        }
    }
    {
        /* the host holds member 1's nonces of every item but one: the missing set names member 1; with every
         * nonce in and the place past the items made to read as an item of member 1 with an empty slot, none */
        gz_pset_t miss = members_missing(r, 0);
        const uint16_t n = r->def.n_items;
        CHECK(!gz_pset_empty(&miss));
        for (int i = 0; i < n; i++) for (int s = 0; s < r->def.items[i].n_signers; s++) slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
        miss = members_missing(r, 0);
        CHECK(gz_pset_empty(&miss));
        r->def.items[n] = r->def.items[0];
        r->first_slot[n] = (uint16_t)(r->first_slot[n - 1] + r->def.items[n - 1].n_signers + 8);
        CHECK(!slot_has(r, n, 0, GZ_SIGN_SLOT_NONCE));
        miss = members_missing(r, 0);
        CHECK(gz_pset_empty(&miss));   /* Kills core/signing/signing.c:2319 (?<![<>=!-])<(?![<=])-><= */
        memset(&r->def.items[n], 0, sizeof r->def.items[n]);
        r->first_slot[n] = 0;
    }
    h_free(&h);
}

/* gz_sign_member_left matches the participants below the count only: the place just past them made to read
 * as member 1's key does not hide member 1, who still owes its nonces, so the round fails. */
static void test_sv_member_left_past(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t key[33];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    gz_sign_t *e0 = h.p[0].e;
    gz_sign_round_t *r = round_of(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->def.n_participants == 2);
    if (!r || r->def.n_participants != 2) { h_free(&h); return; }
    memcpy(key, r->def.participants[1].contribution_key, 33);
    r->def.participants[2] = r->def.participants[1];
    h_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_member_left(e0, r->def.outer_digest, key, &list) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_FAILED && gz_pset_has(&r->blamed, 1));   /* Kills core/signing/signing.c:3683 (?<![<>=!-])<(?![<=])-><= */
    h_free(&h);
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
    test_sv_load_drops_keys();
    test_sv_take_slot();
    test_sv_reserve_design2_only();
    test_sv_early_nonces();
    test_sv_complete_gate();
    test_sv_signer_ceiling();
    test_sv_ceilings();
    test_sv_load_begin_resets();
    test_sv_result_size();
    test_sv_ack_checks();
    test_sv_evidence_same_len();
    test_sv_gave_up_size();
    test_sv_loops_at_ceilings();
    test_sv_handle_events();
    test_sv_keep_clock_and_inputs();
    test_sv_slots_one_too_far();
    test_sv_handle_wipes();
    test_sv_all_nonces_index_past();
    test_sv_parent_past_count();
    test_sv_release_and_exposure();
    test_sv_set_tx_refused_empties();
    test_sv_evict_settled_states();
    test_sv_port_open_answers();
    test_sv_h11_dead_exposed();
    test_sv_prior_close_only();
    test_sv_c7_nonce_step_rounds();
    test_sv_past_items_and_slots();
    test_sv_result_index_past();
    test_sv_walks_past_count();
    test_sv_link_to();
    test_sv_kept_full_participants();
    test_sv_replay_round_records();
    test_sv_replay_ended();
    test_sv_replay_archived();
    test_sv_replay_exposure_full();
    test_sv_resume_checks();
    test_sv_wipe_clears();
    test_sv_commit0_wipes();
    test_sv_scope_calls();
    test_sv_list_back();
    test_sv_cancel_checks();
    test_sv_tick_round_robin();
    test_sv_ended_per_step();
    test_sv_unfinished_due();
    test_sv_begin_tier();
    test_sv_kept_answers();
    test_sv_host_abort_signed();
    test_sv_begin_refusals();
    test_sv_tick_cancel_refuse();
    test_sv_blame_and_missing();
    test_sv_member_left_past();
}

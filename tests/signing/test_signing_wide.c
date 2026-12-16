/* The signing engine past 32 participants (Slice 2b, piece 2: docs/design-2026-12/SIGNING-64.md 7.2 and 8.1).
 *
 * One host and 64 members, each its own engine, in the harness of test_signing (tests/signing/harness.h)
 * sized for 65 parties. The round is a small one of the test's own making, three items, so that it fits
 * the engine's dense tables until the sparse slot pool (7.3, piece 3) lets a round hold 498 items:
 *   item 0 spends the funding output and every participant signs it (65 signers, the most an item has);
 *   item 1 spends item 0's output 0 and is signed by the host and member 64;
 *   item 2 spends item 0's output 1 and is signed by the host and members 1, 33 and 64.
 * Its own section of E-64 and E-65, the participant ceiling (65 taken, 66 refused), and the part of E-SETS
 * that piece 1 left to this piece (D-s2b-1-2): participant 64 blamed, acked and excused in a running engine,
 * each set saved and read back at a start.
 *
 * Every party holds a whole engine (about 12 MB with P = 65), so this is a test of its own, outside
 * test_signing's sections and the valgrind run of those. */
#define W_MAX_NODES 65
#define H_MAX 65
#include "harness.h"
#include "../check.h"

#define WIDE_PARTIES 65u
#define WIDE_ITEMS 3u

static const uint8_t WIDE_SIGNERS_2[] = {0, 1, 33, 64};

/* A transaction of one input (txid, vout) and `n_out` outputs, version 2, no lock time. */
static size_t wide_tx(const uint8_t txid[32], uint32_t vout, const uint64_t *amount, const uint8_t (*spk)[34], size_t n_out, uint8_t *out)
{
    size_t n = 0;
    out[n++] = 2; out[n++] = 0; out[n++] = 0; out[n++] = 0;
    out[n++] = 1;
    memcpy(out + n, txid, 32); n += 32;
    for (int b = 0; b < 4; b++) out[n++] = (uint8_t)(vout >> (8 * b));
    out[n++] = 0;
    out[n++] = 0xfd; out[n++] = 0xff; out[n++] = 0xff; out[n++] = 0xff;
    out[n++] = (uint8_t)n_out;
    for (size_t o = 0; o < n_out; o++) {
        for (int b = 0; b < 8; b++) out[n++] = (uint8_t)(amount[o] >> (8 * b));
        out[n++] = 34; memcpy(out + n, spk[o], 34); n += 34;
    }
    memset(out + n, 0, 4); n += 4;
    return n;
}

/* The P2TR output of the aggregate of the participants `who` (positions) of proposal p. */
static int wide_script(const gz_tree_proposal_t *p, const uint8_t *who, size_t n, uint8_t spk[34])
{
    uint8_t keys[GZ_SIGN_MAX_PARTICIPANTS][33];
    if (n > GZ_SIGN_MAX_PARTICIPANTS) return 0;
    for (size_t i = 0; i < n; i++) {
        if (who[i] >= p->n_participants) return 0;
        memcpy(keys[i], p->participants[who[i]].factory_key, 33);
    }
    return w_agg_script((const uint8_t (*)[33])keys, n, spk);
}

/* Every party's builder: the three items from the proposal alone. */
static unsigned g_wide_build_calls;
static uint16_t wide_build(w_builder_t *b, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    const gz_tree_proposal_t *p = &in->msg->p;
    uint8_t all[256], s1[2] = {0, 64}, spk[2][34], txid0[32];
    uint64_t amt[2];
    (void)b;
    g_wide_build_calls++;
    if (p->n_participants != WIDE_PARTIES || WIDE_PARTIES > GZ_SIGN_MAX_SIGNERS) return 9;
    for (uint32_t j = 0; j < WIDE_PARTIES; j++) all[j] = (uint8_t)j;
    w_chain(out->chain); w_outer(out->outer_digest);
    memcpy(out->host_key, w_keys(0)->c, 33);
    out->n_tiers = 1; out->n_items = WIDE_ITEMS;
    /* item 0: the funding output, every participant */
    gz_sign_item_t *it = &out->items[0];
    it->n_signers = (uint8_t)WIDE_PARTIES;
    memcpy(it->signers, all, WIDE_PARTIES < GZ_SIGN_MAX_SIGNERS ? WIDE_PARTIES : GZ_SIGN_MAX_SIGNERS);
    it->spent_amount = p->funding_amount;
    memcpy(it->spent_script, p->funding_script, 34);
    if (!wide_script(p, s1, 2, spk[0]) || !wide_script(p, WIDE_SIGNERS_2, 4, spk[1])) return 9;
    amt[0] = p->funding_amount / 2; amt[1] = p->funding_amount - amt[0] - 1000u;
    it->tx_len = (uint16_t)wide_tx(p->funding_txid, p->funding_vout, amt, (const uint8_t (*)[34])spk, 2, it->tx);
    gz_sign_txid(it->tx, it->tx_len, txid0);
    /* item 1: output 0, the host and member 64 */
    it = &out->items[1];
    it->n_signers = 2; it->signers[0] = 0; it->signers[1] = 64;
    it->spent_amount = amt[0];
    memcpy(it->spent_script, spk[0], 34);
    {
        uint64_t a = amt[0] - 500u;
        it->tx_len = (uint16_t)wide_tx(txid0, 0, &a, (const uint8_t (*)[34])spk[0], 1, it->tx);
    }
    /* item 2: output 1, the host and members 1, 33 and 64 */
    it = &out->items[2];
    it->n_signers = 4;
    memcpy(it->signers, WIDE_SIGNERS_2, 4);
    it->spent_amount = amt[1];
    memcpy(it->spent_script, spk[1], 34);
    {
        uint64_t a = amt[1] - 500u;
        it->tx_len = (uint16_t)wide_tx(txid0, 1, &a, (const uint8_t (*)[34])spk[1], 1, it->tx);
    }
    return 0;
}

/* The host's begin: the tier's size (one tier of three items). */
static int wide_begin_hook(w_builder_t *b, w_begin_t *wb, int phase)
{
    (void)b;
    if (phase == 1) wb->p.tier_sizes[0] = WIDE_ITEMS;
    return 1;
}

static void wide_init(harness_t *h)
{
    h_init(h, WIDE_PARTIES - 1u);
    h->builder.wide = WIDE_PARTIES;
    h->builder.build_hook = wide_build;
    h->builder.begin_hook = wide_begin_hook;
}

/* The host begins an attempt of the 65 parties (a new funding outpoint each). */
static gz_status_t wide_begin(harness_t *h, gz_action_list_t *keep)
{
    uint8_t p[W_PARAMS];
    gz_action_list_t list;
    w_params(p, 1, ++h->begun, 0, 0);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_status_t st = w_begin_params(h->p[0].e, &h->builder, p, W_PARAMS, &list);
    if (keep) *keep = list;
    if (st == GZ_OK) h_apply(h, 0, &list);
    return st;
}

static size_t wide_abort(uint8_t *out, const uint8_t id[32], uint16_t reason, uint32_t from)
{
    uint8_t r2[2] = {(uint8_t)(reason >> 8), (uint8_t)reason};
    w_rec_t recs[2] = {{2, id, 32}, {4, r2, 2}};
    return w_message(out, 512, GZ_SIGN_MSG_ABORT, recs, 2, (int)from);
}

/* The set {a, b, c} (an index of 256 or more: left out). */
static gz_pset_t set3(unsigned a, unsigned b, unsigned c)
{
    gz_pset_t s;
    gz_pset_clear(&s);
    gz_pset_add(&s, a); gz_pset_add(&s, b); gz_pset_add(&s, c);
    return s;
}

/* The host's newest round_ended of round `id`: its field 8 (the blamed set as saved). */
static const gz_rmsg_field_t ENDED_T[] = {{2, 1, GZ_RMSG_FIX, 32, 0, 0}, {4, 1, GZ_RMSG_FIX, 1, 0, 0}, {6, 1, GZ_RMSG_FIX, 2, 0, 0},
                                          {8, 0, GZ_RMSG_VAR, 0, 1, 64}, {10, 1, GZ_RMSG_FIX, 1, 0, 0}};
static int ended_blamed(const harness_t *h, const uint8_t id[32], const uint8_t **v, size_t *len)
{
    gz_rmsg_got_t g[5];
    for (size_t k = h->p[0].n_recs; k-- > 0;) {
        const h_rec_t *rec = &h->p[0].recs[k];
        if (rec->type == GZ_SIGN_REC_ROUND_ENDED && gz_rmsg_fields(rec->b, rec->len, ENDED_T, 5, g, NULL) == GZ_RMSG_OK &&
            memcmp(g[0].v, id, 32) == 0 && g[3].present) { *v = g[3].v; *len = g[3].len; return 1; }
    }
    return 0;
}

static size_t count_type(const harness_t *h, uint32_t g, uint32_t type)
{
    size_t n = 0;
    for (size_t i = 0; i < h->p[g].n_recs; i++) n += h->p[g].recs[i].type == type;
    return n;
}

/* E-64 at 65 participants: the round signs; every final signature verifies against its transaction's
 * digest; every member's tree digest is the host's; the host's acked set is exactly members 1 to 64, and
 * a start of the host reads it back from the acks it saved. Member 64's messages carry its three items,
 * and the host's round_all_nonces to member 64 carries 65 nonces for item 0. */
static void test_wide_round(void)
{
    harness_t h;
    uint8_t id[32];
    gz_pset_t members;
    wide_init(&h);
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr && hr->def.n_participants == WIDE_PARTIES && hr->def.n_items == WIDE_ITEMS && hr->def.items[0].n_signers == WIDE_PARTIES);
    if (!hr) { h_free(&h); return; }
    memcpy(id, hr->id, 32);
    /* the proposal names 65 participants and fits one envelope */
    {
        const h_sent_t *s = h_sent_kind(&h, 0, GZ_SIGN_MSG_PROPOSE, 0);
        gz_sign_msg_t m;
        static gz_rmsg_propose_t pm;
        CHECK(s && s->len - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE && gz_sign_decode(s->b, s->len, &m) &&
              gz_rmsg_propose_decode(m.records, m.records_len, &pm) == GZ_RMSG_OK && pm.p.n_participants == WIDE_PARTIES);
        CHECK(memcmp(pm.parts[64].contribution_key, w_keys(64)->c, 33) == 0);
    }
    h_flush(&h, 1000000);
    hr = h_find(&h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE);
    if (!hr) { h_free(&h); return; }
    /* every final signature, against the digest of its transaction (control: one bit off fails) */
    for (unsigned i = 0; i < WIDE_ITEMS; i++) {
        secp256k1_xonly_pubkey xk;
        uint8_t bad[64];
        CHECK(hr->have_final[i] && secp256k1_xonly_pubkey_parse(w_ctx(), &xk, hr->def.items[i].spent_script + 2) &&
              secp256k1_schnorrsig_verify(w_ctx(), hr->final_sig[i], hr->digest[i], 32, &xk));
        memcpy(bad, hr->final_sig[i], 64); bad[63] ^= 1;
        CHECK(!secp256k1_schnorrsig_verify(w_ctx(), bad, hr->digest[i], 32, &xk));
    }
    /* acked: exactly members 1 to 64, the host not, nothing past the round */
    gz_pset_clear(&members);
    for (unsigned j = 1; j < WIDE_PARTIES; j++) gz_pset_add(&members, j);
    CHECK(gz_pset_eq(&hr->acked, &members) && gz_pset_count(&hr->acked) == 64 && gz_pset_has(&hr->acked, 64) &&
          gz_pset_has(&hr->acked, 32) && !gz_pset_has(&hr->acked, 0) && !gz_pset_has(&hr->acked, 65));
    CHECK(gz_pset_empty(&hr->blamed) && gz_pset_empty(&hr->excused));
    CHECK(count_type(&h, 0, GZ_SIGN_REC_ACK_RECEIVED) == 64);
    /* every member: Complete, the host's tree digest, its own position */
    for (uint32_t g = 1; g < WIDE_PARTIES; g++) {
        const gz_sign_round_t *r = h_find(&h, g, id);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->me == g && memcmp(r->def.tree_digest, hr->def.tree_digest, 32) == 0);
    }
    /* member 64 signs all three items; member 1 items 0 and 2; member 2 item 0 alone: its nonces say so */
    {
        static const size_t want[4][2] = {{64, 3}, {33, 2}, {1, 2}, {2, 1}};
        for (int k = 0; k < 4; k++) {
            const h_sent_t *s = h_sent_kind(&h, (uint32_t)want[k][0], GZ_SIGN_MSG_NONCES, 0);
            gz_sign_msg_t m;
            CHECK(s && gz_sign_decode(s->b, s->len, &m) && m.n == want[k][1]);
        }
    }
    /* the host's round_all_nonces to member 64: item 0 with 65 nonces, item 1 with 2, item 2 with 4 */
    {
        gz_rmsg_all_nonces_t an;
        int found = 0;
        for (size_t i = 0; i < h.n_sent && !found; i++) {
            const h_sent_t *s = &h.sent[i];
            if (s->party != 0 || s->peer != 64 || s->kind != GZ_SIGN_MSG_ALL_NONCES) continue;
            found = 1;
            CHECK(gz_rmsg_all_nonces_decode(s->b + GZ_RMSG_HEADER, s->len - GZ_RMSG_HEADER, &an) == GZ_RMSG_OK && an.n == 3 &&
                  an.n_signers[0] == WIDE_PARTIES && an.n_signers[1] == 2 && an.n_signers[2] == 4);
            CHECK(s->len - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE);
        }
        CHECK(found);
    }
    /* a start of the host: the round as it was, in memory and Done, its acked set rebuilt from the saved
     * acks and its signer lists (participant 64 included) read back from its records; nothing kept for it */
    CHECK(h_restart(&h, 0) == GZ_OK);
    hr = h_find(&h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE && gz_pset_eq(&hr->acked, &members));
    if (hr) {
        static const uint8_t s1[2] = {0, 64};
        int all_in_order = hr->def.n_items == WIDE_ITEMS && hr->def.items[0].n_signers == WIDE_PARTIES;
        for (uint32_t j = 0; all_in_order && j < WIDE_PARTIES; j++) all_in_order = hr->def.items[0].signers[j] == j;
        CHECK(all_in_order);
        CHECK(hr->def.items[1].n_signers == 2 && memcmp(hr->def.items[1].signers, s1, 2) == 0);
        CHECK(hr->def.items[2].n_signers == 4 && memcmp(hr->def.items[2].signers, WIDE_SIGNERS_2, 4) == 0);
    }
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
        CHECK(!(h.p[0].e->kept[k].used && memcmp(h.p[0].e->kept[k].id, id, 32) == 0));
    CHECK(h.errors == 0);
    h_free(&h);
}

/* Participant 64 blamed: alone (its early reason 4), and with members 32 and 63 (silent at the nonce
 * deadline). Saved in round_ended's 32-byte form, read back the same at a start; the retry hook is told
 * the same set. */
static void test_wide_blamed(void)
{
    harness_t h;
    uint8_t buf[512], id[32], want_b[GZ_PSET_BYTES];
    const uint8_t *v = NULL;
    size_t len = 0;
    const gz_sign_round_t *f;
    gz_pset_t want;
    /* alone */
    wide_init(&h);
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_inject(&h, 64, 0, buf, wide_abort(buf, id, 4, 64));
    f = h_find(&h, 0, id);
    gz_pset_clear(&want); gz_pset_add(&want, 64);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && gz_pset_eq(&f->blamed, &want));
    CHECK(h.builder.wide_retries == 1 && gz_pset_eq(&h.builder.wide_blamed, &want));
    CHECK(h.builder.n_outcomes >= 1 && h.builder.outcome_blamed[h.builder.n_outcomes - 1] == 1);
    CHECK(ended_blamed(&h, id, &v, &len) && len == GZ_PSET_BYTES && gz_pset_put(&want, want_b) == GZ_PSET_BYTES &&
          memcmp(v, want_b, GZ_PSET_BYTES) == 0 && v[8] == 0x01);
    CHECK(h_restart(&h, 0) == GZ_OK);
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && gz_pset_eq(&f->blamed, &want) && gz_pset_count(&f->blamed) == 1);
    h_free(&h);
    /* with 32 and 63: their nonces never reach the host, every other's does; the nonce deadline passes */
    wide_init(&h);
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    for (size_t guard = 0; h.nq && guard < 1000000; guard++) {
        uint32_t from = h.q[0].from;
        if (from == 32 || from == 63 || from == 64) h_drop_msg(&h, 0);
        else h_deliver(&h, 0, 0);
    }
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_ACTIVE);
    for (uint32_t t = 0; t < 100u && f && f->state == GZ_SIGN_ROUND_ACTIVE; t++) {
        h_tick(&h, 0);
        while (h.nq) h_drop_msg(&h, 0);
        f = h_find(&h, 0, id);
    }
    want = set3(32, 63, 64);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && gz_pset_eq(&f->blamed, &want) && gz_pset_count(&f->blamed) == 3);
    CHECK(gz_pset_eq(&h.builder.wide_blamed, &want));
    CHECK(ended_blamed(&h, id, &v, &len) && len == GZ_PSET_BYTES && gz_pset_put(&want, want_b) == GZ_PSET_BYTES &&
          memcmp(v, want_b, GZ_PSET_BYTES) == 0 && v[4] == 0x01 && v[7] == 0x80 && v[8] == 0x01);
    CHECK(h_restart(&h, 0) == GZ_OK);
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && gz_pset_eq(&f->blamed, &want));
    h_free(&h);
}

/* Participant 64 excused: it says it restarted (reason 3) after the host holds its nonces: excused once,
 * nobody blamed; in a second attempt of the same scope the same says it again: blamed (once per scope and
 * key, review A of PR 52, H1, read from participant 64 of the earlier round). */
static void test_wide_excused(void)
{
    harness_t h;
    uint8_t buf[512], id[32];
    const gz_sign_round_t *f;
    gz_pset_t want;
    wide_init(&h);
    gz_pset_clear(&want); gz_pset_add(&want, 64);
    for (int attempt = 0; attempt < 2; attempt++) {
        CHECK(wide_begin(&h, NULL) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        /* member 1 is silent, so the host waits with every other nonce held, member 64's included */
        for (size_t guard = 0; h.nq && guard < 1000000; guard++) {
            if (h.q[0].from == 1) h_drop_msg(&h, 0);
            else h_deliver(&h, 0, 0);
        }
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_ACTIVE);
        h_inject(&h, 64, 0, buf, wide_abort(buf, id, 3, 64));
        f = h_find(&h, 0, id);
        if (attempt == 0) CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && gz_pset_empty(&f->blamed) && gz_pset_eq(&f->excused, &want));
        else CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && gz_pset_eq(&f->blamed, &want) && gz_pset_empty(&f->excused));
        while (h.nq) h_drop_msg(&h, 0);
    }
    h_free(&h);
}

/* E-65: 66 participants refused before any nonce, on both sides, at the engine's own ceilings.
 *   The host's begin of 66: refused before its builder is asked (the builder here would accept it), with
 *     nothing saved or sent. A refused hand-off is the outcome Failed and carries no reason (composite-node.md
 *     8.1): the host has no peer to tell; reason 9 is what a member answers.
 *   A member given a signed proposal of 66 (the host's 65 and one more) answers round_abort reason 9 and
 *     saves nothing.
 *   A member whose builder returns GZ_SIGN_MAX_ITEMS + 1 items answers reason 9 and saves nothing; the
 *     host's begin with that builder is Failed. (check_def's own item ceiling: test_signing_wb.) */
static uint8_t g_wide_extra;     /* 1: the host's proposal has 66 participants; 2: every builder returns I + 1 items */
static void wide_one_more(gz_tree_proposal_t *p, int which)
{
    (void)which;
    if (g_wide_extra == 1) p->n_participants = GZ_SIGN_MAX_PARTICIPANTS + 1;
}
static uint16_t wide_build_items(w_builder_t *b, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    if (g_wide_extra == 1) { g_wide_build_calls++; return 0; }   /* accepts anything: the engine must refuse first */
    uint16_t r = wide_build(b, in, out);
    if (r || g_wide_extra != 2) return r;
    out->n_items = GZ_SIGN_MAX_ITEMS + 1;       /* the count alone: the engine refuses it before reading an item */
    return 0;
}
static void test_wide_refused(void)
{
    harness_t h;
    gz_action_list_t list;
    wide_init(&h);
    h.builder.build_hook = wide_build_items;
    /* the host: 66 participants, a builder that would take them */
    g_wide_extra = 1;
    h.builder.mutate_proposal = wide_one_more;
    size_t recs0 = h.p[0].n_recs, sent0 = h.n_sent, out0 = h.builder.n_outcomes;
    unsigned calls0 = g_wide_build_calls;
    CHECK(wide_begin(&h, &list) == GZ_OK && list.count == 0);
    CHECK(g_wide_build_calls == calls0);                                    /* refused at the ceiling, not by the builder */
    CHECK(h.p[0].n_recs == recs0 && h.n_sent == sent0 && h_newest(&h, 0) == NULL);
    CHECK(h.builder.n_outcomes == out0 + 1 && h.builder.outcomes[out0] == GZ_SIGN_OUTCOME_FAILED);
    h.builder.mutate_proposal = NULL;
    /* the host: GZ_SIGN_MAX_ITEMS + 1 items */
    g_wide_extra = 2;
    calls0 = g_wide_build_calls;
    CHECK(wide_begin(&h, &list) == GZ_OK && list.count == 0);
    CHECK(g_wide_build_calls == calls0 + 1);
    CHECK(h.p[0].n_recs == recs0 && h.n_sent == sent0 && h_newest(&h, 0) == NULL);
    CHECK(h.builder.n_outcomes == out0 + 2 && h.builder.outcomes[out0 + 1] == GZ_SIGN_OUTCOME_FAILED);
    g_wide_extra = 0;
    /* a member: the host's proposal of 65 again with a 66th participant, signed by the host */
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    const h_sent_t *s = h_sent_kind(&h, 0, GZ_SIGN_MSG_PROPOSE, 0);
    gz_sign_msg_t m;
    static gz_rmsg_propose_t pm;
    static gz_tree_participant_t parts[GZ_SIGN_MAX_PARTICIPANTS + 1];
    static uint8_t msg[GZ_SIGN_MAX_PROPOSAL + 256], orig[GZ_SIGN_MAX_PROPOSAL];
    size_t orig_len = s && s->len <= sizeof orig ? s->len : 0;
    if (orig_len) memcpy(orig, s->b, orig_len);                             /* h.sent moves as it grows */
    CHECK(orig_len && gz_sign_decode(orig, orig_len, &m) && gz_rmsg_propose_decode(m.records, m.records_len, &pm) == GZ_RMSG_OK);
    if (!orig_len || pm.p.n_participants != WIDE_PARTIES) { CHECK(0); h_free(&h); return; }
    memcpy(parts, pm.parts, WIDE_PARTIES * sizeof parts[0]);
    memcpy(parts[WIDE_PARTIES].factory_key, w_keys(WIDE_PARTIES)->f, 33);
    memcpy(parts[WIDE_PARTIES].contribution_key, w_keys(WIDE_PARTIES)->c, 33);
    gz_tree_proposal_t p66 = pm.p;
    p66.participants = parts; p66.n_participants = WIDE_PARTIES + 1;
    gz_rmsg_propose_in_t in;
    memset(&in, 0, sizeof in);
    in.round_id = pm.round_id; in.check_id = pm.check_id; in.host_random = pm.host_random;
    in.has_attempt = pm.has_attempt; in.attempt = pm.attempt; in.p = &p66;
    size_t hd = gz_rmsg_header(msg, sizeof msg, GZ_SIGN_MSG_PROPOSE, m.scope);
    size_t n = hd ? gz_rmsg_propose_encode(&in, msg + hd, sizeof msg - hd - 67) : 0;
    CHECK(n > 0);
    gz_rmsg_wr_t w;
    uint8_t zero[64] = {0};
    gz_rmsg_wr_init(&w, msg + hd, sizeof msg - hd);
    w.n = n; w.last = 50;
    gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, zero, 64);
    CHECK(gz_rmsg_wr_ok(&w));
    w_resign(msg, hd + w.n, 0);
    /* to member 2, which has not seen the 65's proposal yet (nothing was delivered) */
    size_t m_recs = h.p[2].n_recs, m_aborts = h_count_kind(&h, 2, GZ_SIGN_MSG_ABORT);
    while (h.nq) h_drop_msg(&h, 0);
    h_inject(&h, 0, 2, msg, hd + w.n);
    CHECK(h.p[2].n_recs == m_recs);                                         /* nothing saved */
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == 0 && h_newest(&h, 2) == NULL);
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_ABORT) == m_aborts + 1);
    {
        const h_sent_t *a = h_sent_kind(&h, 2, GZ_SIGN_MSG_ABORT, m_aborts);
        gz_sign_msg_t am;
        CHECK(a && a->peer == 0 && gz_sign_decode(a->b, a->len, &am) && am.reason == 9);
    }
    /* member 3, the proposal of 65 as sent, its builder returning I + 1 items: reason 9, nothing saved */
    size_t m3_recs = h.p[3].n_recs, m3_aborts = h_count_kind(&h, 3, GZ_SIGN_MSG_ABORT);
    g_wide_extra = 2;
    calls0 = g_wide_build_calls;
    h_inject(&h, 0, 3, orig, orig_len);
    g_wide_extra = 0;
    CHECK(g_wide_build_calls == calls0 + 1);
    CHECK(h.p[3].n_recs == m3_recs && h_count_kind(&h, 3, GZ_SIGN_MSG_NONCES) == 0 && h_newest(&h, 3) == NULL);
    CHECK(h_count_kind(&h, 3, GZ_SIGN_MSG_ABORT) == m3_aborts + 1);
    {
        const h_sent_t *a = h_sent_kind(&h, 3, GZ_SIGN_MSG_ABORT, m3_aborts);
        gz_sign_msg_t am;
        CHECK(a && a->peer == 0 && gz_sign_decode(a->b, a->len, &am) && am.reason == 9);
    }
    /* the control: the same proposal of 65, delivered, is taken (member 2 saves its round and sends nonces) */
    h_inject(&h, 0, 2, orig, orig_len);
    CHECK(h_newest(&h, 2) != NULL && h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == 1 && h.p[2].n_recs > m_recs);
    h_free(&h);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_wide_round();
    test_wide_blamed();
    test_wide_excused();
    test_wide_refused();
    printf("  illegal-argument callbacks: %d\n", g_illegal);
    CHECK(g_illegal == 0);
    if (g_ctx) secp256k1_context_destroy(g_ctx);
    return check_done();
}

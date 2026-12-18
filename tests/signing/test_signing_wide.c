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
#include "d2world.h"
#include "../check.h"
#include <secp256k1_schnorrsig.h>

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

/* E-POOL (D-s2b-3-1): when not 0, the chain builder pads its items' transactions with zero-amount outputs
 * so that they take exactly this many pool bytes in all (layout g_lay[0]: g_pool[0]; g_lay[1]: g_pool[1]). */
static size_t g_pool[2];

/* A wide_tx transaction (one input, its output count at byte 46) grown to exactly `want` bytes with more
 * outputs of at most 252 script bytes before the lock time; 0 if it cannot be. */
static size_t pad_outputs(uint8_t *tx, size_t len, size_t want)
{
    uint8_t lock[4];
    size_t add = want - len, at = len - 4;
    if (want < len || (add && add < 9) || want > GZ_SIGN_MAX_TX) return 0;
    memcpy(lock, tx + len - 4, 4);
    while (add) {
        size_t script = add - 9 > 252 ? (add - 9 - 252 < 9 ? add - 9 - 9 : 252) : add - 9;
        tx[46]++;
        memset(tx + at, 0, 8);
        tx[at + 8] = (uint8_t)script;
        memset(tx + at + 9, 0x6a, script);
        at += 9 + script; add -= 9 + script;
    }
    memcpy(tx + at, lock, 4);
    return at + 4;
}

/* Rounds of a given signer layout (Slice 2b piece 3: E-64 and E-SLOTS, SIGNING-64.md 8.1). A layout is each
 * item's signers (positions, the host first); the round signs it as a chain: item 0 spends the funding
 * output and must be signed by every participant (C1), each next item spends output 0 of the one before,
 * and output 0 of each pays the next item's signers (the last: its own). The slot pool, the messages and
 * their sizes depend on the layout alone, not on what the transactions pay. g_lay[0] is every party's;
 * with g_lay_split a member builds g_lay[1] instead (the host keeps g_lay[0]). g_lay_on 0: the three items. */
typedef struct { uint16_t n; uint8_t ns[GZ_SIGN_MAX_ITEMS]; uint8_t who[GZ_SIGN_MAX_ITEMS][GZ_SIGN_MAX_SIGNERS]; } lay_t;
static lay_t g_lay[2];
static int g_lay_on, g_lay_split;
static uint16_t wide_build_chain(const gz_sign_build_in_t *in, const lay_t *L, gz_sign_def_t *out)
{
    const gz_tree_proposal_t *p = &in->msg->p;
    uint8_t spk[34], txid[32], buf[GZ_SIGN_MAX_TX];
    uint64_t amt = p->funding_amount;
    size_t pool = g_pool[L == &g_lay[0] ? 0 : 1];
    if (p->n_participants != WIDE_PARTIES || L->n < 1 || L->n > GZ_SIGN_MAX_ITEMS || L->ns[0] != WIDE_PARTIES) return 9;
    w_chain(out->chain); w_outer(out->outer_digest);
    memcpy(out->host_key, w_keys(0)->c, 33);
    out->n_tiers = 1; out->n_items = L->n;
    for (unsigned i = 0; i < L->n; i++) {
        gz_sign_item_t *it = &out->items[i];
        uint64_t next = amt - (i == 0 ? 1000u : 1u);
        unsigned nx = i + 1u < L->n ? i + 1u : i;
        it->n_signers = L->ns[i];
        memcpy(it->signers, L->who[i], L->ns[i]);
        it->spent_amount = amt;
        if (i == 0) memcpy(it->spent_script, p->funding_script, 34);
        else memcpy(it->spent_script, spk, 34);
        if (!wide_script(p, L->who[nx], L->ns[nx], spk)) return 9;
        size_t len = wide_tx(i == 0 ? p->funding_txid : txid, i == 0 ? p->funding_vout : 0, &next,
                             (const uint8_t (*)[34])spk, 1, buf);
        if (pool && !(len = pad_outputs(buf, len, pool / L->n + (i < pool % L->n)))) return 9;
        (void)gz_sign_item_set_tx(out, (uint16_t)i, buf, len);   /* past the pool: left to the engine (E-POOL) */
        gz_sign_txid(buf, len, txid);
        amt = next;
    }
    return 0;
}

/* E-SLOTS' layout: exactly `slots` signer slots (2,048, the pool's ceiling, or 2,049) in SLOTS_ITEMS items.
 * Item 0 is every participant's (65 slots); each next item is the host's and three members' taken in turn
 * (4 slots), but at 2,048 the last item is the host's and two members' (3): 65 + 495 x 4 + 3 = 2,048, and
 * 65 + 496 x 4 = 2,049. Each member signs 24 or 25 items, inside I_m. */
#define SLOTS_ITEMS 497u
static void lay_slots(lay_t *L, unsigned slots)
{
    unsigned c = 0;
    memset(L, 0, sizeof *L);
    L->n = SLOTS_ITEMS;
    L->ns[0] = WIDE_PARTIES;
    for (unsigned j = 0; j < WIDE_PARTIES; j++) L->who[0][j] = (uint8_t)j;
    for (unsigned i = 1; i < SLOTS_ITEMS; i++) {
        uint8_t m[3];
        unsigned kn = slots == 2048u && i == SLOTS_ITEMS - 1u ? 2u : 3u;
        for (unsigned k = 0; k < kn; k++) m[k] = (uint8_t)(1u + (c++ % 64u));
        for (unsigned a = 0; a < kn; a++)                                   /* in increasing order */
            for (unsigned z = a + 1; z < kn; z++) if (m[z] < m[a]) { uint8_t t = m[a]; m[a] = m[z]; m[z] = t; }
        L->ns[i] = (uint8_t)(kn + 1u);
        L->who[i][0] = 0;
        memcpy(L->who[i] + 1, m, kn);
    }
}

/* Review A of #281, L4: I items exactly (GZ_SIGN_MAX_ITEMS), item 0 signed by all, every other by the host
 * and one member in turn: 1,087 slots, at most 9 items a member. */
static void lay_items(lay_t *L)
{
    memset(L, 0, sizeof *L);
    L->n = GZ_SIGN_MAX_ITEMS;
    L->ns[0] = WIDE_PARTIES;
    for (unsigned j = 0; j < WIDE_PARTIES; j++) L->who[0][j] = (uint8_t)j;
    for (unsigned i = 1; i < GZ_SIGN_MAX_ITEMS; i++) { L->ns[i] = 2; L->who[i][0] = 0; L->who[i][1] = (uint8_t)(1u + (i - 1u) % 64u); }
}

/* Every party's builder: the three items from the proposal alone. */
static unsigned g_wide_build_calls;
static uint16_t wide_build(w_builder_t *b, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    const gz_tree_proposal_t *p = &in->msg->p;
    uint8_t all[256], s1[2] = {0, 64}, spk[2][34], txid0[32], buf[GZ_SIGN_MAX_TX];
    uint64_t amt[2];
    (void)b;
    g_wide_build_calls++;
    if (g_lay_on) {
        int host = in->own_contribution_key && memcmp(in->own_contribution_key, p->participants[0].contribution_key, 33) == 0;
        return wide_build_chain(in, &g_lay[host || !g_lay_split ? 0 : 1], out);
    }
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
    if (!gz_sign_item_set_tx(out, 0, buf, wide_tx(p->funding_txid, p->funding_vout, amt, (const uint8_t (*)[34])spk, 2, buf))) return 9;
    gz_sign_txid(gz_sign_item_tx(out, 0), it->tx_len, txid0);
    /* item 1: output 0, the host and member 64 */
    it = &out->items[1];
    it->n_signers = 2; it->signers[0] = 0; it->signers[1] = 64;
    it->spent_amount = amt[0];
    memcpy(it->spent_script, spk[0], 34);
    {
        uint64_t a = amt[0] - 500u;
        if (!gz_sign_item_set_tx(out, 1, buf, wide_tx(txid0, 0, &a, (const uint8_t (*)[34])spk[0], 1, buf))) return 9;
    }
    /* item 2: output 1, the host and members 1, 33 and 64 */
    it = &out->items[2];
    it->n_signers = 4;
    memcpy(it->signers, WIDE_SIGNERS_2, 4);
    it->spent_amount = amt[1];
    memcpy(it->spent_script, spk[1], 34);
    {
        uint64_t a = amt[1] - 500u;
        if (!gz_sign_item_set_tx(out, 2, buf, wide_tx(txid0, 1, &a, (const uint8_t (*)[34])spk[1], 1, buf))) return 9;
    }
    return 0;
}

/* The host's begin: the tier's size (one tier of three items). */
static int wide_begin_hook(w_builder_t *b, w_begin_t *wb, int phase)
{
    (void)b;
    if (phase == 1) wb->p.tier_sizes[0] = g_lay_on ? g_lay[0].n : WIDE_ITEMS;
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

/* A record's bytes in a message: its type, its BigSize length, its value (messages.md 4.2). */
static size_t rl(size_t n) { return 1u + (n < 253u ? 1u : n <= 0xffffu ? 3u : 5u) + n; }

/* Every final signature of a round the host holds, against its transaction's own bytes (BIP 341 key path,
 * gz_sign_tx_verify on the signed transaction), with a one-bit control. */
static void finals_verify(const gz_sign_round_t *hr)
{
    static uint8_t tx[GZ_SIGN_MAX_TX + 80];
    size_t ok = 0;
    for (unsigned i = 0; i < hr->def.n_items; i++) {
        const gz_sign_item_t *it = &hr->def.items[i];
        size_t len = hr->have_final[i] ? gz_sign_tx_attach(gz_sign_item_tx(&hr->def, (uint16_t)i), it->tx_len, hr->final_sig[i], tx, sizeof tx) : 0;
        ok += len && gz_sign_tx_verify(w_ctx(), tx, len, it->spent_amount, it->spent_script);
    }
    CHECK(ok == hr->def.n_items);
    {
        uint8_t bad[64];
        const gz_sign_item_t *it = &hr->def.items[hr->def.n_items - 1];
        memcpy(bad, hr->final_sig[hr->def.n_items - 1], 64); bad[0] ^= 1;
        size_t len = gz_sign_tx_attach(gz_sign_item_tx(&hr->def, (uint16_t)(hr->def.n_items - 1)), it->tx_len, bad, tx, sizeof tx);
        CHECK(len && !gz_sign_tx_verify(w_ctx(), tx, len, it->spent_amount, it->spent_script));   /* the control */
    }
}

/* The signer layout of the design-2 creation round of the host and 64 members by the rules, tree shape `lv`
 * (levels as gz_tree_levels gives them): gz_tree_build with profile D2 and gz_tree_payouts, with the kickoff
 * payouts of #215, the items in the order d2world signs them (the tree's transactions, then the payouts).
 * Also each item's transaction size: the largest, and how many pass a tree transaction's 720 (an item's limit
 * before the pool, D-s2b-3-1). 0 if the rules give none. */
static int lay_d2(lay_t *L, const uint8_t *lv, size_t nlv, size_t *largest_tx, unsigned *over_tx)
{
    static gz_tree_participant_t parts[WIDE_PARTIES];
    static uint8_t scripts[WIDE_PARTIES][34], keys[WIDE_PARTIES][33];
    gz_tree_proposal_t p;
    uint8_t txid[32], sh[32];
    size_t len;
    harness_t h;
    d2w_init(&h, 1);                                 /* D2W, the tree crypto */
    h_free(&h);
    D2W_LV = lv; D2W_NLV = nlv;
    memset(&p, 0, sizeof p);
    for (uint32_t g = 0; g < WIDE_PARTIES; g++) {
        memcpy(parts[g].factory_key, w_keys(g)->f, 33);
        memcpy(parts[g].contribution_key, w_keys(g)->c, 33);
        memcpy(keys[g], w_keys(g)->f, 33);
    }
    p.participants = parts; p.n_participants = WIDE_PARTIES;
    p.end_height = 1000; p.tree_feerate = 100; p.lstock_delay = 144;
    if (!gz_tree_requirement(lv, nlv, WIDE_PARTIES - 1u, 100000 + gz_tree_payout_reserve(100), 100, &p.funding_amount) ||
        !w_agg_script((const uint8_t (*)[33])keys, WIDE_PARTIES, p.funding_script) || !d2w_tree(&p)) return 0;
    memset(L, 0, sizeof *L);
    for (uint16_t i = 0; i < D2W->tree.n_nodes; i++, L->n++) {
        const gz_tree_node_t *nd = &D2W->tree.node[i];
        L->ns[L->n] = (uint8_t)(1u + nd->count);
        for (uint16_t k = 0; k < nd->count; k++) L->who[L->n][1 + k] = (uint8_t)(1u + nd->first + k);
    }
    *largest_tx = 0; *over_tx = 0;
    for (uint32_t m = 0; m < WIDE_PARTIES - 1u; m++) d2w_script(m, scripts[m]);
    for (uint16_t j = 0; j < D2W->pay.n; j++, L->n++) {
        const gz_payout_t *py = &D2W->pay.p[j];
        L->ns[L->n] = (uint8_t)(1u + py->count);
        for (uint16_t k = 0; k < py->count; k++) L->who[L->n][1 + k] = (uint8_t)(1u + py->first + k);
        if (gz_payout_tx(&D2W->pay, py, (const uint8_t (*)[34])scripts, D2W->buf, sizeof D2W->buf, &len, txid, sh) != GZ_PAYOUT_OK) return 0;
        if (len > *largest_tx) *largest_tx = len;
        *over_tx += len > GZ_SIGN_TREE_TX;
    }
    return 1;
}

/* E-64 (SIGNING-64.md 8.1) at the items' ceiling: the host and 64 members, each its own engine, sign the real
 * 64-member design-2 round: every party builds its definition from the proposal by the rules (d2world: the
 * tree, then every payout of #215 with the proposal's payout scripts), so the distribution and the widest
 * tree payouts, up to 2,816 bytes, are items in the transaction pool (D-s2b-3-1; review A of #281, L5).
 * Asserted: the item, tree and slot counts (section 3's table, the layout lay_d2 reads from the rules); the
 * round Done at the host and Complete at every member with the host's tree digest; the host made exactly
 * one nonce per item; every item's bytes are the rules' transaction (the tree's, and gz_payout_tx's with its
 * sighash), some past 720, inside the pool; every final signature verifies against those bytes; the slots
 * laid out item by item; per member, its items (at most I_m) and slots, its round_nonces and the host's
 * round_all_nonces to it the exact encoding of them, inside one envelope and inside section 3's model (its
 * 102-byte envelope allowance); the deepest member's items and slots, and the host's whole step inside the
 * model's. */
static void e64_shape(const char *name, const uint8_t *lv, size_t nlv, unsigned want_items, unsigned want_tree, unsigned want_slots,
                      unsigned want_deep_items, unsigned want_deep_slots, size_t model_step)
{
    harness_t h;
    uint8_t id[32];
    unsigned k_of[WIDE_PARTIES] = {0}, s_of[WIDE_PARTIES] = {0}, deep = 1, over_tx = 0;
    size_t step = 0, n_all = 0, largest_tx = 0;
    CHECK(lay_d2(&g_lay[0], lv, nlv, &largest_tx, &over_tx));
    unsigned tree = D2W->tree.n_nodes;
    printf("  E-64 %s: the rules give %u items (tree %u); payout transactions up to %zu bytes, %u past %d\n",
           name, (unsigned)g_lay[0].n, tree, largest_tx, over_tx, GZ_SIGN_TREE_TX);
    CHECK(g_lay[0].n == want_items && tree == want_tree && over_tx >= 1 && largest_tx > GZ_SIGN_TREE_TX);
    d2w_init(&h, WIDE_PARTIES - 1u);                 /* the design-2 builder of every party, at 64 members */
    D2W_LV = lv; D2W_NLV = nlv;
    h.builder.wide = WIDE_PARTIES;
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr && hr->def.n_participants == WIDE_PARTIES && hr->def.n_items == want_items);
    if (!hr) { g_lay_on = 0; h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 4000000);
    hr = h_find(&h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE);
    if (!hr) { g_lay_on = 0; h_free(&h); return; }
    printf("  E-64 %s: %u items, %u slots\n", name, (unsigned)hr->def.n_items, (unsigned)hr->n_slots);
    CHECK(hr->n_slots == want_slots && hr->n_slots <= GZ_SIGN_MAX_SLOTS && hr->def.n_items <= GZ_SIGN_MAX_ITEMS);
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == want_items);
    {   /* the real transactions: the tree's bytes, then each payout gz_payout_tx's for the proposal's scripts */
        static uint8_t scripts[WIDE_PARTIES][34];
        uint8_t txid[32], sh[32];
        size_t len, most = 0, same_tree = 0, same_pay = 0;
        unsigned big = 0;
        for (uint32_t m = 0; m < WIDE_PARTIES - 1u; m++) d2w_script(m, scripts[m]);
        for (unsigned i = 0; i < tree && i < hr->def.n_items; i++)
            same_tree += hr->def.items[i].tx_len == D2W->tree.node[i].tx_len &&
                         memcmp(gz_sign_item_tx(&hr->def, (uint16_t)i), D2W->tree.node[i].tx, D2W->tree.node[i].tx_len) == 0;
        for (uint16_t j = 0; j < D2W->pay.n && tree + j < hr->def.n_items; j++) {
            const gz_sign_item_t *it = &hr->def.items[tree + j];
            if (gz_payout_tx(&D2W->pay, &D2W->pay.p[j], (const uint8_t (*)[34])scripts, D2W->buf, sizeof D2W->buf, &len, txid, sh) != GZ_PAYOUT_OK) continue;
            same_pay += len == it->tx_len && memcmp(D2W->buf, gz_sign_item_tx(&hr->def, (uint16_t)(tree + j)), len) == 0 &&
                        memcmp(hr->digest[tree + j], sh, 32) == 0;
            big += len > GZ_SIGN_TREE_TX;
            if (len > most) most = len;
        }
        printf("  E-64 %s: real transactions, %u payouts past 720, the largest %zu bytes; the pool %u of %d bytes\n",
               name, big, most, (unsigned)hr->def.tx_used, GZ_SIGN_MAX_TX_BYTES);
        CHECK(same_tree == tree && same_pay == D2W->pay.n && tree + D2W->pay.n == hr->def.n_items);
        CHECK(big == over_tx && most == largest_tx && hr->def.tx_used <= GZ_SIGN_MAX_TX_BYTES);
    }
    finals_verify(hr);
    {
        unsigned at = 0, laid = 1;
        for (unsigned i = 0; i < hr->def.n_items; i++) { laid &= hr->first_slot[i] == at; at += hr->def.items[i].n_signers; }
        CHECK(laid && at == hr->n_slots);
    }
    for (unsigned i = 0; i < hr->def.n_items; i++)
        for (unsigned q = 1; q < hr->def.items[i].n_signers; q++) {
            uint8_t j = hr->def.items[i].signers[q];
            k_of[j]++; s_of[j] += hr->def.items[i].n_signers;
        }
    for (uint32_t g = 1; g < WIDE_PARTIES; g++) {
        const gz_sign_round_t *r = h_find(&h, g, id);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && memcmp(r->def.tree_digest, hr->def.tree_digest, 32) == 0);
        CHECK(k_of[g] >= 1 && k_of[g] <= GZ_SIGN_MAX_OWN_ITEMS);
        if (s_of[g] > s_of[deep]) deep = g;
        const h_sent_t *ns = h_sent_kind(&h, g, GZ_SIGN_MSG_NONCES, 0);
        gz_sign_msg_t mn;
        CHECK(ns && ns->len == GZ_RMSG_HEADER + rl(32) + rl(1) + rl((size_t)k_of[g] * 134) &&
              gz_sign_decode(ns->b, ns->len, &mn) && mn.n == k_of[g] && ns->len - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE &&
              ns->len <= 102u + 134u * k_of[g]);
    }
    for (size_t nth = 0;; nth++) {
        const h_sent_t *a = h_sent_kind(&h, 0, GZ_SIGN_MSG_ALL_NONCES, nth);
        if (!a) break;
        n_all++;
        step += a->len;
        CHECK(a->peer >= 1 && a->peer < WIDE_PARTIES &&
              a->len == GZ_RMSG_HEADER + rl(32) + rl(1) + rl((size_t)6 * k_of[a->peer] + (size_t)130 * s_of[a->peer]) &&
              a->len - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE && a->len <= 102u + 6u * k_of[a->peer] + 130u * s_of[a->peer]);
    }
    printf("  E-64 %s: deepest member %u, %u items and %u slots; the host's round_all_nonces: %zu messages, %zu bytes\n",
           name, deep, k_of[deep], s_of[deep], n_all, step);
    CHECK(n_all == WIDE_PARTIES - 1u && step <= model_step);
    CHECK(k_of[deep] == want_deep_items && s_of[deep] == want_deep_slots);
    h_free(&h);
}

static void test_e64_items_8(void)
{
    static const uint8_t L8[2] = {8, 3};
    /* shape [8] with #215's kickoff payouts: section 3's 498 items, 185 tree transactions, 1,394 slots, the
     * deepest member 14 items and 176 slots, the host's round_all_nonces 1,476,224 bytes in the model */
    e64_shape("[8]", L8, 2, 498, 185, 1394, 14, 176, 1476224u);
}

static void test_e64_items_binary(void)
{
    static const uint8_t L2[1] = {3};
    /* the largest shape at 64 (no interior level, binary): 510 items and 191 tree transactions (T_max), and
     * the every-shape table's most slots (1,662) and most items of a member (18); 2,309,760 bytes */
    e64_shape("binary", L2, 1, 510, 191, 1662, 18, 276, 2309760u);
}

/* E-SLOTS (SIGNING-64.md 8.1): a round of exactly 2,048 signer slots signs, at the host and every member; one
 * of 2,049 is refused before any nonce: the host's begin is Failed with nothing saved or sent, and a member
 * whose own build has 2,049 answers the host's proposal with round_abort reason 9 and saves nothing. */
static void test_e_slots(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t id[32];
    static uint8_t orig[GZ_SIGN_MAX_PROPOSAL];
    lay_slots(&g_lay[0], 2048);
    lay_slots(&g_lay[1], 2049);
    g_lay_on = 1; g_lay_split = 0;
    wide_init(&h);
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr && hr->def.n_items == SLOTS_ITEMS && hr->n_slots == GZ_SIGN_MAX_SLOTS);
    if (!hr) { g_lay_on = 0; h_free(&h); return; }
    memcpy(id, hr->id, 32);
    const h_sent_t *ps = h_sent_kind(&h, 0, GZ_SIGN_MSG_PROPOSE, 4);
    size_t orig_len = ps && ps->len <= sizeof orig ? ps->len : 0;
    if (orig_len) memcpy(orig, ps->b, orig_len);
    CHECK(orig_len && ps->peer == 5);                                        /* the proposal to member 5 */
    h_flush(&h, 4000000);
    hr = h_find(&h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE && hr->n_slots == 2048u);
    if (hr) finals_verify(hr);
    for (uint32_t g = 1; g < WIDE_PARTIES; g++) {
        const gz_sign_round_t *r = h_find(&h, g, id);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->n_slots == 2048u && hr && memcmp(r->def.tree_digest, hr->def.tree_digest, 32) == 0);
    }
    /* 2,049 at the host: Failed, nothing saved or sent */
    size_t recs0 = h.p[0].n_recs, sent0 = h.n_sent, out0 = h.builder.n_outcomes;
    g_lay[0] = g_lay[1];
    CHECK(wide_begin(&h, &list) == GZ_OK && list.count == 0);
    CHECK(h.p[0].n_recs == recs0 && h.n_sent == sent0 && h_newest(&h, 0) && h_newest(&h, 0)->n_slots == 2048u &&
          h.builder.n_outcomes == out0 + 1 && h.builder.outcomes[out0] == GZ_SIGN_OUTCOME_FAILED);
    h_free(&h);
    /* 2,049 at a member (a fresh world: member 5 never took the proposal): round_abort reason 9, nothing
     * saved, no nonce; the control, its own build of 2,048, takes the same proposal */
    lay_slots(&g_lay[0], 2048);
    wide_init(&h);
    g_lay_split = 1;
    h_inject(&h, 0, 5, orig, orig_len);
    CHECK(h.p[5].n_recs == 0 && h_newest(&h, 5) == NULL && h_count_kind(&h, 5, GZ_SIGN_MSG_NONCES) == 0);
    {
        const h_sent_t *a = h_sent_kind(&h, 5, GZ_SIGN_MSG_ABORT, 0);
        gz_sign_msg_t am;
        CHECK(a && a->peer == 0 && gz_sign_decode(a->b, a->len, &am) && am.reason == 9);
    }
    g_lay_split = 0;
    h_inject(&h, 0, 5, orig, orig_len);
    CHECK(h_newest(&h, 5) != NULL && h_newest(&h, 5)->n_slots == 2048u && h_count_kind(&h, 5, GZ_SIGN_MSG_NONCES) == 1);
    g_lay_on = 0;
    h_free(&h);
}

/* L4 and E-POOL (D-s2b-3-1): a round of exactly I items whose transactions fill the pool exactly
 * (GZ_SIGN_MAX_TX_BYTES, each item padded to its share) signs end to end: Done at the host, every final
 * verifies, Complete at every member with the host's tree digest (one past I is refused at the count:
 * test_signing_wb's test_items_ceiling, before any item is read). One byte past the pool is refused before
 * any nonce (RULE:TX_POOL_CEILING, reason 9): the host's begin is Failed with nothing saved or sent, and a
 * member whose own build is one byte past answers the host's proposal with round_abort reason 9, saving
 * nothing; the control, its own build exactly at the pool, takes the same proposal. */
static void test_e_items_ceiling(void)
{
    harness_t h;
    gz_action_list_t list;
    static uint8_t orig[GZ_SIGN_MAX_PROPOSAL];
    size_t orig_len = 0;
    lay_items(&g_lay[0]);
    g_lay[1] = g_lay[0];
    g_pool[0] = GZ_SIGN_MAX_TX_BYTES; g_pool[1] = GZ_SIGN_MAX_TX_BYTES + 1u;
    g_lay_on = 1; g_lay_split = 0;
    wide_init(&h);
    CHECK(wide_begin(&h, NULL) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr && hr->def.n_items == GZ_SIGN_MAX_ITEMS && hr->n_slots == WIDE_PARTIES + 2u * (GZ_SIGN_MAX_ITEMS - 1u));
    CHECK(hr && hr->def.tx_used == GZ_SIGN_MAX_TX_BYTES);
    if (hr) {
        uint8_t id[32];
        size_t sum = 0;
        for (unsigned i = 0; i < hr->def.n_items; i++) sum += hr->def.items[i].tx_len;
        CHECK(sum == GZ_SIGN_MAX_TX_BYTES);                                          /* every pool byte an item's */
        memcpy(id, hr->id, 32);
        const h_sent_t *ps = h_sent_kind(&h, 0, GZ_SIGN_MSG_PROPOSE, 4);
        orig_len = ps && ps->len <= sizeof orig ? ps->len : 0;
        if (orig_len) memcpy(orig, ps->b, orig_len);
        CHECK(orig_len && ps->peer == 5);                                            /* the proposal to member 5 */
        h_flush(&h, 4000000);
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE && hr->def.n_items == GZ_SIGN_MAX_ITEMS);
        if (hr) finals_verify(hr);
        for (uint32_t g = 1; g < WIDE_PARTIES; g++) {
            const gz_sign_round_t *r = h_find(&h, g, id);
            CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && hr && memcmp(r->def.tree_digest, hr->def.tree_digest, 32) == 0);
        }
    }
    /* one byte past the pool at the host: Failed, nothing saved or sent */
    size_t recs0 = h.p[0].n_recs, sent0 = h.n_sent, out0 = h.builder.n_outcomes;
    g_pool[0] = GZ_SIGN_MAX_TX_BYTES + 1u;
    CHECK(wide_begin(&h, &list) == GZ_OK && list.count == 0);
    CHECK(h.p[0].n_recs == recs0 && h.n_sent == sent0 && h.builder.n_outcomes == out0 + 1 &&
          h.builder.outcomes[out0] == GZ_SIGN_OUTCOME_FAILED);
    CHECK(h_newest(&h, 0) && h_newest(&h, 0)->def.tx_used == GZ_SIGN_MAX_TX_BYTES);   /* the round before it */
    h_free(&h);
    /* one byte past at a member (a fresh world: member 5 never took the proposal) */
    g_pool[0] = GZ_SIGN_MAX_TX_BYTES;
    wide_init(&h);
    g_lay_split = 1;
    h_inject(&h, 0, 5, orig, orig_len);
    CHECK(h.p[5].n_recs == 0 && h_newest(&h, 5) == NULL && h_count_kind(&h, 5, GZ_SIGN_MSG_NONCES) == 0);
    {
        const h_sent_t *a = h_sent_kind(&h, 5, GZ_SIGN_MSG_ABORT, 0);
        gz_sign_msg_t am;
        CHECK(a && a->peer == 0 && gz_sign_decode(a->b, a->len, &am) && am.reason == 9);
    }
    g_lay_split = 0;
    h_inject(&h, 0, 5, orig, orig_len);
    CHECK(h_newest(&h, 5) != NULL && h_newest(&h, 5)->def.tx_used == GZ_SIGN_MAX_TX_BYTES &&
          h_count_kind(&h, 5, GZ_SIGN_MSG_NONCES) == 1);
    g_pool[0] = g_pool[1] = 0;
    g_lay_on = 0;
    h_free(&h);
}

/* The items' cases, one CTest entry each (CMakeLists.txt registers signing_wide_items_<case> for every name
 * in this line, read from this file): in one piece "items" took 46 minutes under valgrind, longer than any
 * other test. "items" (and no argument) runs every case. Keep the list on one line. */
static const char *const ITEMS_CASES[] = {"items-e64-8", "items-e64-binary", "items-slots", "items-ceiling"};
static unsigned g_sections_run;
/* Whether to run section `name`. An items case that is not in ITEMS_CASES would have no CTest entry and so
 * never run: every run fails then, whatever its argument. */
static int section(int argc, char **argv, const char *name)
{
    if (strncmp(name, "items-", 6) == 0) {
        int listed = 0;
        for (size_t i = 0; i < sizeof ITEMS_CASES / sizeof ITEMS_CASES[0]; i++) listed |= strcmp(name, ITEMS_CASES[i]) == 0;
        CHECK(listed);
    }
    int on = argc < 2 || strcmp(argv[1], name) == 0 || (strncmp(name, "items-", 6) == 0 && strcmp(argv[1], "items") == 0);
    g_sections_run += (unsigned)on;
    return on;
}

int main(int argc, char **argv)
{
    /* sections: "participants" (the 65-participant round, sets and refusals), "items" (E-64 at 498 and 510
     * items, E-SLOTS, a round of exactly I items) or one of its four cases; none: all */
    setvbuf(stdout, NULL, _IONBF, 0);
    if (section(argc, argv, "participants")) {
        test_wide_round();
        test_wide_blamed();
        test_wide_excused();
        test_wide_refused();
    }
    if (section(argc, argv, "items-e64-8")) test_e64_items_8();
    if (section(argc, argv, "items-e64-binary")) test_e64_items_binary();
    if (section(argc, argv, "items-slots")) test_e_slots();
    if (section(argc, argv, "items-ceiling")) test_e_items_ceiling();
    /* an unknown argument, or a listed case with no section of its own, ran nothing: a failure, not a pass */
    printf("  sections run: %u\n", g_sections_run);
    CHECK(g_sections_run >= 1);
    printf("  illegal-argument callbacks: %d\n", g_illegal);
    CHECK(g_illegal == 0);
    if (g_ctx) secp256k1_context_destroy(g_ctx);
    return check_done();
}

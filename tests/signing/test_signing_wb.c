/* White-box tests of the engine's guards that no input through the public
 * calls reaches: the engine's own source is compiled into this test, so a
 * guard can be handed the state it exists for.
 *
 * The rule-removed runs (tools/signing-mutants.py) found five rules whose
 * removal no test through the public interface detects, and each is
 * equivalent there:
 *   S2_ONE_NONCE    make_nonce runs once per item: a tier begins once
 *                   (member_begin_tier from the proposal and from a verified
 *                   result, host_begin_tier once per tier), and a restarted
 *                   round in the nonce phase is failed, never begun again.
 *   S2_ONE_PARTIAL  sign_item runs once per item: a member's only from
 *                   member_all_nonces in the nonce phase (a second nonce set
 *                   finds the tier Signed), the host's from host_combine once
 *                   per tier. The library also refuses a second signature
 *                   (it zeroes the secret nonce when it signs).
 *   NO_UNSET_SLOT   make_session runs only when every slot is filled: the
 *                   host after members_missing is empty and its own nonce is
 *                   made, a member after it filled every slot itself.
 *   HOST_VERIFY_FINAL  every partial signature was verified against the
 *                   session, so by MuSig2's correctness their aggregate is a
 *                   valid signature on the digest and key the item names.
 *   WIPE_AFTER_SIGN the library zeroes the secret nonce whatever the outcome
 *                   once it is called; when make_session fails first, the
 *                   caller fails the round, and wipe_secrets erases every
 *                   secret nonce of it within the same event.
 * Each guard is the line that holds if an earlier one is ever wrong; here
 * each is handed exactly the state it guards against, so removing it fails a
 * check. Step 3's checks of a definition added three more such lines
 * (FUNDING_MATCH, SCRIPT_MATCH, DUPLICATE_SIGNERS): see test_definition_lines. */
#include "../../core/signing/signing.c"
#include "world.h"
#include "../check.h"
#include "harness.h"

/* Index of the first queued message from -> to of `kind`, or -1. */
static long q_find(const harness_t *h, uint32_t from, uint32_t to, uint8_t kind)
{
    for (size_t i = 0; i < h->nq; i++)
        if (h->q[i].from == from && h->q[i].to == to && h_kind_of(h->q[i].b, h->q[i].len) == kind) return (long)i;
    return -1;
}

static gz_sign_round_t *round_of(harness_t *h, uint32_t g)
{
    gz_sign_round_t *best = NULL;
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        gz_sign_round_t *r = &h->p[g].e->rounds[k];
        if (r->state != GZ_SIGN_ROUND_FREE && (!best || r->seq > best->seq)) best = r;
    }
    return best;
}

/* The first item party g signs in tier 0, and its position. */
static int item_of(const gz_sign_round_t *r, uint8_t g, int *pos)
{
    for (int i = 0; i < r->def.n_items; i++) {
        int s = pos_of(&r->def.items[i], g);
        if (r->def.items[i].tier == 0 && s >= 0) { *pos = s; return i; }
    }
    return -1;
}

static int all_zero(const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) if (b[i]) return 0;
    return 1;
}

static void deliver_until_sent(harness_t *h, uint32_t from, uint8_t kind)
{
    while (h->nq && h_count_kind(h, from, kind) == 0) h_deliver(h, 0, 0);
}

/* S2_ONE_NONCE: a second nonce for an item whose nonce exists is refused,
 * whether the secret is still held or only the slot is filled. */
static void test_one_nonce(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    int s, i = r ? item_of(r, 1, &s) : -1;
    CHECK(r && i >= 0 && r->secnonce_serial[i] && slot_has(r, i, s, GZ_SIGN_SLOT_NONCE));
    if (r && i >= 0) {
        uint8_t nonce[66], sn[132];
        uint64_t made = h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE], serial = r->secnonce_serial[i];
        /* The engine gives its keys back after each step (P4.3); hand them over again, so that the only
         * line left between a second call and a second nonce is this rule's. */
        int took = 0;
        CHECK(hold_keys(h.p[1].e, r, 1, &took) && h.p[1].e->keys_held == KEYS_BOTH);
        memcpy(nonce, r->nonce[SLOT(r, i, s)], 66); memcpy(sn, r->secnonce[i].data, 132);
        CHECK(make_nonce(h.p[1].e, r, i) == 0);                          /* secret held, slot filled */
        CHECK(memcmp(nonce, r->nonce[SLOT(r, i, s)], 66) == 0 && memcmp(sn, r->secnonce[i].data, 132) == 0);
        CHECK(r->secnonce_serial[i] == serial && h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == made);
        r->secnonce_serial[i] = 0;                                        /* the secret gone, the slot filled */
        CHECK(make_nonce(h.p[1].e, r, i) == 0 && memcmp(nonce, r->nonce[SLOT(r, i, s)], 66) == 0);
        r->secnonce_serial[i] = serial;
        r->slot_have[SLOT(r, i, s)] &= (uint8_t)~GZ_SIGN_SLOT_NONCE;                           /* the slot empty, the secret held */
        CHECK(make_nonce(h.p[1].e, r, i) == 0 && memcmp(sn, r->secnonce[i].data, 132) == 0);
        slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == made);
        put_keys(h.p[1].e, took);
    }
    h_free(&h);
}

/* S2_ONE_PARTIAL: no second partial signature for an item: none without a
 * secret nonce, none for a filled slot; the library is never handed a spent
 * secret (its illegal-argument callback would count). */
static void test_one_partial(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_PARTIALS);
    gz_sign_round_t *r = round_of(&h, 1);
    int s, i = r ? item_of(r, 1, &s) : -1;
    CHECK(r && i >= 0 && slot_has(r, i, s, GZ_SIGN_SLOT_PSIG) && !r->secnonce_serial[i]);
    if (r && i >= 0) {
        uint8_t out[32], psig[32];
        int illegal = g_illegal;
        uint64_t made = h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE];
        int took = 0;
        memcpy(psig, r->psig[SLOT(r, i, s)], 32);
        /* As in test_one_nonce: the keys held, so that only this rule stands in the way. */
        CHECK(hold_keys(h.p[1].e, r, 1, &took) && h.p[1].e->keys_held == KEYS_BOTH);
        CHECK(sign_item(h.p[1].e, r, i, out) == 0);                      /* no secret nonce */
        r->secnonce_serial[i] = 77;                                       /* a serial, the slot filled */
        CHECK(sign_item(h.p[1].e, r, i, out) == 0);
        CHECK(g_illegal == illegal && memcmp(psig, r->psig[SLOT(r, i, s)], 32) == 0);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == made);
        r->secnonce_serial[i] = 0;
        r->slot_have[SLOT(r, i, s)] &= (uint8_t)~GZ_SIGN_SLOT_PSIG;                            /* no secret, the slot empty (review B, L5) */
        CHECK(sign_item(h.p[1].e, r, i, out) == 0 && g_illegal == illegal && memcmp(psig, r->psig[SLOT(r, i, s)], 32) == 0);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == made);
        slot_add(r, i, s, GZ_SIGN_SLOT_PSIG);
        put_keys(h.p[1].e, took);
    }
    h_free(&h);
}

/* NO_UNSET_SLOT: a session is never made from an unset slot, even one whose
 * bytes are a valid nonce (left there, say, by an earlier use). */
static void test_no_unset_slot(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && h_newest(&h, 0)->tier_state[0] != GZ_SIGN_TIER_SIGNED) h_deliver(&h, 0, 0);
    gz_sign_round_t *r = round_of(&h, 0);
    int s, i = r ? item_of(r, 2, &s) : -1;
    CHECK(r && i >= 0 && slots_full(r, i, GZ_SIGN_SLOT_NONCE));
    if (r && i >= 0) {
        int illegal = g_illegal;
        r->slot_have[SLOT(r, i, s)] &= (uint8_t)~GZ_SIGN_SLOT_NONCE;                           /* member 2's slot unset, its bytes valid */
        CHECK(make_session(h.p[0].e, r, i) == 0);
        slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
        CHECK(make_session(h.p[0].e, r, i) == 1 && g_illegal == illegal); /* the control */
    }
    h_free(&h);
}

/* HOST_VERIFY_FINAL: a combined signature that does not verify from the
 * transaction's bytes is never sent. Here the item's spent amount differs
 * from the one its session signed (an engine or library defect stands in). */
static void test_host_verify_final(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    /* deliver until only member 3's partial signatures are missing at the host */
    while (h.nq) {
        long k = q_find(&h, 3, 0, GZ_SIGN_MSG_PARTIALS);
        if (k >= 0) break;
        h_deliver(&h, 0, 0);
    }
    long k = q_find(&h, 3, 0, GZ_SIGN_MSG_PARTIALS);
    gz_sign_round_t *r = round_of(&h, 0);
    CHECK(k >= 0 && r && r->tier_state[0] == GZ_SIGN_TIER_SIGNED);
    while (h.nq) {                                                        /* everything else first */
        size_t j = 0;
        while (j < h.nq && h.q[j].from == 3 && h.q[j].to == 0) j++;
        if (j == h.nq) break;
        h_deliver(&h, j, 0);
    }
    if (k >= 0 && r) {
        size_t results = h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT);
        r->def.items[0].spent_amount++;
        h_deliver(&h, (size_t)q_find(&h, 3, 0, GZ_SIGN_MSG_PARTIALS), 0);
        CHECK(r->state == GZ_SIGN_ROUND_FAILED && r->why == GZ_SIGN_WHY_BAD_RESULT);
        CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == results);
    }
    h_free(&h);
}

/* WIPE_AFTER_SIGN: when signing fails before the library is called (the
 * session cannot be made), the secret nonce is erased there and then. */
static void test_wipe_after_sign(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    int s, i = r ? item_of(r, 1, &s) : -1;
    CHECK(r && i >= 0 && r->secnonce_serial[i] && !all_zero(r->secnonce[i].data, 132));
    if (r && i >= 0) {
        uint8_t out[32];
        int illegal = g_illegal;
        /* the member's own slot is its only one filled: make_session refuses */
        CHECK(sign_item(h.p[1].e, r, i, out) == 0);
        CHECK(all_zero(r->secnonce[i].data, sizeof r->secnonce[i]) && r->secnonce_serial[i] == 0 && g_illegal == illegal);
    }
    h_free(&h);
}

/* The P2TR output of item `it`'s signers in the order listed, tweaked as the engine tweaks them. */
static void script_for(const gz_sign_def_t *d, const gz_sign_item_t *it, uint8_t out[34])
{
    secp256k1_pubkey pks[GZ_SIGN_MAX_SIGNERS], tw;
    const secp256k1_pubkey *ptr[GZ_SIGN_MAX_SIGNERS];
    secp256k1_xonly_pubkey agg, x;
    secp256k1_musig_keyagg_cache c;
    uint8_t ser[32], t32[32];
    for (int k = 0; k < it->n_signers; k++) {
        CHECK(secp256k1_ec_pubkey_parse(w_ctx(), &pks[k], d->participants[it->signers[k]].factory_key, 33));
        ptr[k] = &pks[k];
    }
    CHECK(secp256k1_musig_pubkey_agg(w_ctx(), NULL, &agg, &c, ptr, it->n_signers) && secp256k1_xonly_pubkey_serialize(w_ctx(), ser, &agg));
    tagged("TapTweak", ser, 32, it->merkle_root, it->has_merkle_root ? 32 : 0, t32);
    CHECK(secp256k1_musig_pubkey_xonly_tweak_add(w_ctx(), &tw, &c, t32) && secp256k1_xonly_pubkey_from_pubkey(w_ctx(), &x, NULL, &tw));
    out[0] = 0x51; out[1] = 0x20;
    CHECK(secp256k1_xonly_pubkey_serialize(w_ctx(), out + 2, &x));
}

/* Three more of check_def's lines are second lines behind others through any
 * tree whose outputs are consistent (each item spends exactly what its parent
 * or the funding pays): FUNDING_MATCH (the root's amount and script are the
 * funding's), SCRIPT_MATCH (an item's script is its signers' aggregate) and
 * DUPLICATE_SIGNERS (signers strictly increasing). Each is handed a
 * definition that only it refuses. */
static void test_definition_lines(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && r->def.items[0].n_signers == 4);
    if (r && r->def.items[0].n_signers == 4) {
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));            /* the host's own keys, as at begin */
        d = r->def;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);                     /* the control */
        /* FUNDING_MATCH: the root spends the funding with another amount (nothing else looks) */
        d = r->def; d.items[0].spent_amount++;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        /* SCRIPT_MATCH: the root's script and the funding's agree, and are not the signers' aggregate */
        d = r->def; d.items[0].spent_script[5] ^= 1; d.funding_script[5] ^= 1;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        /* DUPLICATE_SIGNERS: the root's members out of order, and twice, each with the script and the
         * funding made to match that list: only the order refuses it */
        d = r->def;
        d.items[0].signers[1] = r->def.items[0].signers[2]; d.items[0].signers[2] = r->def.items[0].signers[1];
        script_for(&d, &d.items[0], d.items[0].spent_script); memcpy(d.funding_script, d.items[0].spent_script, 34);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        d = r->def;
        d.items[0].signers[2] = d.items[0].signers[1];
        script_for(&d, &d.items[0], d.items[0].spent_script); memcpy(d.funding_script, d.items[0].spent_script, 34);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        drop_keys(e);
    }
    wipe_secrets(h.p[0].e, &scratch);
    h_free(&h);
}

/* E-65 (SIGNING-64.md 8.1): check_def's item ceiling refuses GZ_SIGN_MAX_ITEMS + 1 items at the count,
 * before it reads a key or an item (it sets the round's own position, r->me, only after the keys); at
 * GZ_SIGN_MAX_ITEMS the count passes and the definition is refused later, at its first empty item.
 * Its participant ceiling is a second line: host_begin refuses a begin of 66 before the builder
 * (test_signing_wide) and the proposal decoder refuses 66 from a host, so no round reaches check_def with
 * them; past it check_def would read and write past its arrays of GZ_SIGN_MAX_PARTICIPANTS, which no test
 * can observe safely. It is checked here as an outcome only. */
static void test_items_ceiling(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && r->def.n_items >= 1 && r->def.n_items < GZ_SIGN_MAX_ITEMS);
    if (r && r->def.n_items >= 1 && r->def.n_items < GZ_SIGN_MAX_ITEMS) {
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
        d = r->def;
        memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE && scratch.me == 0);           /* the control */
        d = r->def; d.n_items = GZ_SIGN_MAX_ITEMS;                  /* at the ceiling: past the count, refused at an empty item */
        memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND && scratch.me == 0);
        d = r->def; d.n_items = GZ_SIGN_MAX_ITEMS + 1;              /* one past it: refused at the count */
        memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND && scratch.me == 0xEE);
        d = r->def; d.n_participants = GZ_SIGN_MAX_PARTICIPANTS + 1;   /* and 66 participants, at theirs */
        memset(&scratch, 0, sizeof scratch); scratch.me = 0xEE;
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND && scratch.me == 0xEE);
        drop_keys(e);
    }
    wipe_secrets(h.p[0].e, &scratch);
    h_free(&h);
}

/* D-s2b-3-1, the transaction pool: check_def's ceiling and layout, and the builder helper, at their edges.
 * A real round's definition is the control; each change is refused for its own reason, and the ceiling
 * exactly is taken. */
static void test_tx_pool(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    static uint8_t big[GZ_SIGN_MAX_TX + 300];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && r->def.n_items >= 2 && r->def.tx_used > 0);
    if (r && r->def.n_items >= 2) {
        const uint16_t last = (uint16_t)(r->def.n_items - 1);
        const gz_sign_item_t *li = &r->def.items[last];
        uint32_t sum = 0;
        for (int i = 0; i < r->def.n_items; i++) {                                      /* the builder's layout */
            CHECK(r->def.items[i].tx_off == sum);
            sum += r->def.items[i].tx_len;
        }
        CHECK(sum == r->def.tx_used);
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
        /* the ceiling: bytes in use exactly the pool's, taken; one more, refused with reason 9 */
        d = r->def; d.tx_used = GZ_SIGN_MAX_TX_BYTES;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);
        d.tx_used = GZ_SIGN_MAX_TX_BYTES + 1u;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_CAPACITY && gz_sign_reason(GZ_SIGN_WHY_CAPACITY, 0) == 9);
        /* an item's bytes ending exactly at the bytes in use: taken; one byte short of them: refused */
        d = r->def;
        memset(&scratch, 0, sizeof scratch);
        CHECK(li->tx_off + li->tx_len == d.tx_used && check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);
        d.tx_used--;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        /* an item placed wholly past the bytes in use (its bytes still there, valid): refused, though its length
         * fits what the subtraction would wrap to */
        d = r->def;
        d.tx_used++;                                                                     /* a gap byte */
        CHECK(gz_sign_item_set_tx(&d, last, gz_sign_item_tx(&r->def, last), li->tx_len) == 1);
        CHECK(d.items[last].tx_off == r->def.tx_used + 1u);
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_NONE);                            /* the control: moved, taken */
        d.tx_used = r->def.tx_used;                                                      /* in use: up to the gap */
        memset(&scratch, 0, sizeof scratch);
        CHECK(d.items[last].tx_off > d.tx_used && check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        /* review A of #283, L-1: offsets whose sum with the length wraps a u32 (to 0, and to 0 with one byte), which
         * an "off + len > used" form of the layout check would take and then read about 4 GB past the pool */
        d = r->def;
        d.items[last].tx_off = 0u - (uint32_t)d.items[last].tx_len;
        memset(&scratch, 0, sizeof scratch);
        CHECK((uint32_t)(d.items[last].tx_off + d.items[last].tx_len) == 0u && check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        d = r->def;
        d.items[last].tx_off = 0xffffffffu; d.items[last].tx_len = 1;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        /* the last item (a leaf nobody spends) grown with outputs to GZ_SIGN_MAX_TX bytes, placed by hand past the
         * bytes in use: taken; to GZ_SIGN_MAX_TX + 1 (bytes that parse, inside the bytes in use): refused */
        for (size_t want = GZ_SIGN_MAX_TX; want <= GZ_SIGN_MAX_TX + 1u; want++) {
            gz_sign_tx_t tx;
            size_t at, add = want - li->tx_len;
            d = r->def;
            CHECK(gz_sign_tx_parse(gz_sign_item_tx(&d, last), li->tx_len, &tx) && tx.outputs_at >= 1);
            memcpy(big, gz_sign_item_tx(&d, last), tx.outputs_end);
            at = tx.outputs_end;
            while (add) {                              /* outputs of at most 252 script bytes (a one-byte length) */
                size_t script = add - 9 > 252 ? (add - 9 - 252 < 9 ? add - 9 - 9 : 252) : add - 9;
                big[tx.outputs_at - 1]++;
                memset(big + at, 0, 8);
                big[at + 8] = (uint8_t)script;
                memset(big + at + 9, 0x6a, script);
                at += 9 + script; add -= 9 + script;
            }
            memcpy(big + at, gz_sign_item_tx(&d, last) + li->tx_len - 4, 4);
            CHECK(at + 4 == want && gz_sign_tx_parse(big, want, &tx));
            memcpy(d.tx_bytes + d.tx_used, big, want);
            d.items[last].tx_off = d.tx_used; d.items[last].tx_len = (uint16_t)want; d.tx_used += (uint32_t)want;
            memset(&scratch, 0, sizeof scratch);
            CHECK(check_def(e, &d, &scratch) == (want == GZ_SIGN_MAX_TX ? GZ_SIGN_WHY_NONE : GZ_SIGN_WHY_INVALID_ROUND));
        }
        drop_keys(e);
    }
    /* the helper: GZ_SIGN_MAX_TX bytes taken, one more not; the pool filled to the byte, then one byte past:
     * nothing written, the item left empty, the definition marked full (and kept full) */
    memset(&d, 0, sizeof d);
    memset(big, 0x5a, sizeof big);
    CHECK(gz_sign_item_set_tx(&d, 0, big, GZ_SIGN_MAX_TX) == 1 && d.items[0].tx_off == 0 && d.items[0].tx_len == GZ_SIGN_MAX_TX &&
          d.tx_used == GZ_SIGN_MAX_TX && memcmp(gz_sign_item_tx(&d, 0), big, GZ_SIGN_MAX_TX) == 0);
    CHECK(gz_sign_item_set_tx(&d, 1, big, GZ_SIGN_MAX_TX + 1u) == 0 && d.items[1].tx_len == 0 && d.tx_used > GZ_SIGN_MAX_TX_BYTES);
    memset(&d, 0, sizeof d);
    d.tx_used = GZ_SIGN_MAX_TX_BYTES - 10u;
    CHECK(gz_sign_item_set_tx(&d, 3, big, 10) == 1 && d.items[3].tx_off == GZ_SIGN_MAX_TX_BYTES - 10u && d.tx_used == GZ_SIGN_MAX_TX_BYTES);
    d.tx_bytes[GZ_SIGN_MAX_TX_BYTES - 1] = 0x11;
    CHECK(gz_sign_item_set_tx(&d, 4, big, 1) == 0 && d.items[4].tx_len == 0 && d.items[4].tx_off == 0 &&
          d.tx_used == GZ_SIGN_MAX_TX_BYTES + 1u && d.tx_bytes[GZ_SIGN_MAX_TX_BYTES - 1] == 0x11);
    CHECK(gz_sign_item_set_tx(&d, 5, big, 0) == 0 && d.tx_used == GZ_SIGN_MAX_TX_BYTES + 1u);   /* full stays full */
    CHECK(gz_sign_item_set_tx(&d, GZ_SIGN_MAX_ITEMS, big, 1) == 0);                          /* no such item */
    wipe_secrets(h.p[0].e, &scratch);
    h_free(&h);
}

/* Each member's own items, counted as check_def counts them (every item it signs, the host's not counted). */
static void own_counts(const gz_sign_def_t *d, uint16_t own[GZ_SIGN_MAX_PARTICIPANTS])
{
    memset(own, 0, GZ_SIGN_MAX_PARTICIPANTS * sizeof *own);
    for (int i = 0; i < d->n_items; i++)
        for (int s = 1; s < d->items[i].n_signers; s++) own[d->items[i].signers[s]]++;
}

/* `src` with copies of the item member j signs with the fewest others appended, until j signs I_m items
 * (with `over`, I_m + 1). Returns 1 when every other member then signs at most I_m (each case's
 * precondition: only j is past the ceiling). */
static int fill_member(gz_sign_def_t *d, const gz_sign_def_t *src, int j, int over)
{
    uint16_t own[GZ_SIGN_MAX_PARTICIPANTS];
    int pick = -1;
    *d = *src;
    for (int i = 0; i < d->n_items; i++) {
        int has = 0;
        for (int s = 1; s < d->items[i].n_signers; s++) has |= d->items[i].signers[s] == j;
        if (has && (pick < 0 || d->items[i].n_signers < d->items[pick].n_signers)) pick = i;
    }
    if (pick < 0) return 0;
    own_counts(d, own);
    while (own[j] < GZ_SIGN_MAX_OWN_ITEMS + (over ? 1 : 0) && d->n_items < GZ_SIGN_MAX_ITEMS) {
        d->items[d->n_items++] = src->items[pick];
        own_counts(d, own);
    }
    if (own[j] != GZ_SIGN_MAX_OWN_ITEMS + (over ? 1 : 0)) return 0;
    for (int k = 1; k < d->n_participants; k++) if (k != j && own[k] > GZ_SIGN_MAX_OWN_ITEMS) return 0;
    return 1;
}

/* Review B of #281 (L-2, and review A's L1): check_def's own-item ceiling (RULE:OWN_ITEMS_CEILING) holds
 * for every member, the first and the last: one member at I_m is taken, the same member at I_m + 1 is
 * refused with reason 9 (capacity), every other member at or under I_m. Review A's L3: at I items with
 * the last one empty (definition damage 25's shape) the refusal is the empty item's (invalid round),
 * reached before the own-item count. Review B's L-1: an item longer than GZ_SIGN_MAX_TX is never parsed
 * nor hashed for the txid cache: the last item of a definition that ends its allocation says 65,535
 * bytes, and a parse of them would succeed (its one output's script runs to the end) and the hash read
 * 64 KB past the allocation (ASan, or the end of the mapping, stops the test); the round is refused. */
static void test_own_items_each(void)
{
    harness_t h;
    static gz_sign_def_t d;
    static gz_sign_round_t scratch;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    gz_sign_round_t *r = round_of(&h, 0);
    gz_sign_t *e = h.p[0].e;
    CHECK(r && r->def.n_participants == 4 && r->def.n_tiers == 1);
    if (r && r->def.n_participants == 4 && r->def.n_tiers == 1) {
        const int last = r->def.n_participants - 1;
        CHECK(take_keys(e, r->def.outer_digest, r->def.terms_digest, 1, r->def.purpose));
        for (int pass = 0; pass < 2; pass++) {
            const int j = pass ? last : 1;
            for (int over = 0; over <= 1; over++) {
                int ok = fill_member(&d, &r->def, j, over);
                CHECK(ok);
                if (!ok) continue;
                memset(&scratch, 0, sizeof scratch);
                uint8_t why = check_def(e, &d, &scratch);
                if (why != (over ? GZ_SIGN_WHY_CAPACITY : GZ_SIGN_WHY_NONE))
                    printf("  member %d at I_m%s: check_def gave %u\n", j, over ? " + 1" : "", (unsigned)why);
                CHECK(why == (over ? GZ_SIGN_WHY_CAPACITY : GZ_SIGN_WHY_NONE));
            }
        }
        /* L3: I copies, the last one empty: the empty item refuses (not the own-item ceiling, also passed) */
        d = r->def;
        for (int i = d.n_items; i < GZ_SIGN_MAX_ITEMS; i++) d.items[i] = d.items[i % r->def.n_items];
        d.n_items = GZ_SIGN_MAX_ITEMS; d.items[GZ_SIGN_MAX_ITEMS - 1].tx_len = 0;
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
        d.items[GZ_SIGN_MAX_ITEMS - 1] = d.items[0];                 /* the control: only the ceiling left */
        memset(&scratch, 0, sizeof scratch);
        CHECK(check_def(e, &d, &scratch) == GZ_SIGN_WHY_CAPACITY);
        /* L-1: the cache's length guard, and the pool's layout before it (D-s2b-3-1): an item whose length
         * runs past the bytes in use is refused before any of its bytes are read */
        {
            gz_sign_def_t *hd = malloc(sizeof *hd);
            gz_sign_item_t *it;
            gz_sign_tx_t tx;
            uint8_t head[4 + 1 + 36 + 1 + 4 + 1 + 8 + 3] = {0};
            CHECK(hd != NULL);
            if (hd) {
                *hd = r->def;
                for (int i = hd->n_items; i < GZ_SIGN_MAX_ITEMS; i++) hd->items[i] = hd->items[0];
                hd->n_items = GZ_SIGN_MAX_ITEMS;
                /* version, one input (outpoint, empty script, sequence), one output: amount and a script of
                 * 0xfffd ... bytes, which with the locktime ends the transaction at 65,535 */
                size_t at = 4 + 1 + 36 + 1 + 4 + 1 + 8;
                head[0] = 2; head[4] = 1; head[46] = 1;
                size_t script = 65535u - (at + 3) - 4;
                head[at] = 0xfd; head[at + 1] = (uint8_t)script; head[at + 2] = (uint8_t)(script >> 8);
                hd->tx_used = (uint32_t)(GZ_SIGN_MAX_TX_BYTES - sizeof head);      /* the head is the pool's last bytes */
                CHECK(gz_sign_item_set_tx(hd, GZ_SIGN_MAX_ITEMS - 1, head, sizeof head) == 1);
                CHECK(hd->tx_used == GZ_SIGN_MAX_TX_BYTES);
                it = &hd->items[GZ_SIGN_MAX_ITEMS - 1];
                it->tx_len = 65535;
                /* the precondition: the bytes would parse, and run past the pool */
                CHECK((size_t)it->tx_off + it->tx_len > sizeof hd->tx_bytes);
                {   /* parsed from a buffer of their own length: they parse */
                    uint8_t *full = calloc(1, 65535);
                    CHECK(full != NULL);
                    if (full) { memcpy(full, head, sizeof head); CHECK(gz_sign_tx_parse(full, 65535, &tx) == 1); free(full); }
                }
                memset(&scratch, 0, sizeof scratch);
                e->work_txok[GZ_SIGN_MAX_ITEMS - 1] = 0xaa;                        /* not reached: the layout refuses first */
                CHECK(check_def(e, hd, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
                CHECK(e->work_txok[GZ_SIGN_MAX_ITEMS - 1] == 0xaa);
                /* inside the item limit but past the bytes in use: refused all the same */
                it->tx_len = (uint16_t)(sizeof head + 1u);
                memset(&scratch, 0, sizeof scratch);
                CHECK(check_def(e, hd, &scratch) == GZ_SIGN_WHY_INVALID_ROUND);
                CHECK(e->work_txok[GZ_SIGN_MAX_ITEMS - 1] == 0xaa);
                free(hd);
            }
        }
        drop_keys(e);
    }
    wipe_secrets(h.p[0].e, &scratch);
    h_free(&h);
}

/* E-SETS (SIGNING-64.md 7.1, 8.1): the engine's set helpers at their width, past the old 32-bit masks. */
static void test_masks(void)
{
    gz_sign_item_t it;
    gz_sign_round_t *r = calloc(1, sizeof *r);
    gz_pset_t s;
    CHECK(r != NULL);
    if (!r) return;
    memset(&it, 0, sizeof it);
    (void)it;
    /* slots_full over the slot pool (7.3), at 32 and at 65 signers: item 1's slots follow item 0's, and
     * only an item's own slots count (a full neighbour does not fill it) */
    r->def.n_items = 2;
    r->def.items[0].n_signers = 32; r->first_slot[0] = 0;
    r->def.items[1].n_signers = 65; r->first_slot[1] = 32;
    for (int k = 0; k < 32; k++) r->slot_have[k] = GZ_SIGN_SLOT_NONCE;
    CHECK(slots_full(r, 0, GZ_SIGN_SLOT_NONCE) && !slots_full(r, 0, GZ_SIGN_SLOT_PSIG) && !slots_full(r, 1, GZ_SIGN_SLOT_NONCE));
    for (int k = 32; k < 32 + 64; k++) r->slot_have[k] = GZ_SIGN_SLOT_NONCE | GZ_SIGN_SLOT_PSIG;
    CHECK(!slots_full(r, 1, GZ_SIGN_SLOT_NONCE) && !slots_full(r, 1, GZ_SIGN_SLOT_PSIG));   /* position 64 missing */
    r->slot_have[32 + 64] = GZ_SIGN_SLOT_PSIG;
    CHECK(!slots_full(r, 1, GZ_SIGN_SLOT_NONCE) && slots_full(r, 1, GZ_SIGN_SLOT_PSIG) && slot_has(r, 1, 64, GZ_SIGN_SLOT_PSIG));
    r->slot_have[32 + 64] |= GZ_SIGN_SLOT_NONCE;
    CHECK(slots_full(r, 1, GZ_SIGN_SLOT_NONCE) && SLOT(r, 1, 64) == 96);
    r->slot_have[31] = 0;                                  /* item 0's last signer: item 1 unchanged */
    CHECK(!slots_full(r, 0, GZ_SIGN_SLOT_NONCE) && slots_full(r, 1, GZ_SIGN_SLOT_NONCE));
    memset(r, 0, sizeof *r);
    /* members_of: every participant but the host; all_acked compares with it exactly */
    r->def.n_participants = 66;
    s = members_of(r);
    CHECK(gz_pset_count(&s) == 65 && !gz_pset_has(&s, 0) && gz_pset_has(&s, 1) && gz_pset_has(&s, 65) && !gz_pset_has(&s, 66));
    r->acked = s;
    CHECK(all_acked(r));
    gz_pset_del(&r->acked, 64);
    CHECK(!all_acked(r));
    gz_pset_add(&r->acked, 64); gz_pset_add(&r->acked, 0);   /* the host is not a member */
    CHECK(!all_acked(r));
    s = none();
    CHECK(gz_pset_empty(&s) && gz_pset_lowest(&s) == -1);
    free(r);
}

/* ---- review A ---- */

static size_t count_recs(const harness_t *h, uint32_t g, uint32_t type)
{
    size_t n = 0;
    for (size_t i = 0; i < h->p[g].n_recs; i++) n += h->p[g].recs[i].type == type;
    return n;
}

/* Messages of `kind` that party g sent for round `id`. */
static size_t sent_for(const harness_t *h, uint32_t g, uint8_t kind, const uint8_t id[32])
{
    size_t n = 0;
    for (size_t i = 0; i < h->n_sent; i++) {
        const h_sent_t *s = &h->sent[i];
        if (s->party == g && s->kind == kind && s->len >= GZ_RMSG_HEADER + 34 && !memcmp(s->b + GZ_RMSG_HEADER + 2, id, 32)) n++;
    }
    return n;
}

/* Every round_partial_sigs party g ever sent belongs to a round with an exposure record in its journal (C7). */
static int partials_all_exposed(const harness_t *h, uint32_t g)
{
    for (size_t i = 0; i < h->n_sent; i++) {
        const h_sent_t *s = &h->sent[i];
        int found = 0;
        if (s->party != g || s->kind != GZ_SIGN_MSG_PARTIALS || s->len < GZ_RMSG_HEADER + 34) continue;
        for (size_t k = 0; k < h->p[g].n_recs && !found; k++) {
            const h_rec_t *rec = &h->p[g].recs[k];
            found = rec->type == GZ_SIGN_REC_EXPOSURE && rec->len >= 34 && rec->b[0] == 2 && rec->b[1] == 32 &&
                    !memcmp(rec->b + 2, s->b + GZ_RMSG_HEADER + 2, 32);
        }
        if (!found) return 0;
    }
    return 1;
}

/* F1 (review A's probes nospace-*): a round_all_nonces handled with an action
 * list too short for the exposure batch. The engine is failed: given the
 * same event again with room (retry), or a reconnect, it sends nothing; after
 * a restart no partial signature has left without its exposure record. */
static void test_nospace_exposure(void)
{
    harness_t h;
    static gz_action_t slots[8];
    static uint8_t bytes[256];
    gz_action_list_t small;
    gz_event_t ev;
    uint8_t id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(k >= 0 && r != NULL);
    if (k < 0 || !r) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    gz_action_list_init(&small, slots, 8, bytes, sizeof bytes);
    CHECK(w_msg_event(&h.builder, 0, 1, h.q[k].b, h.q[k].len, &ev));
    CHECK(gz_sign_handle(h.p[1].e, &ev, &small) == GZ_ERR_NO_SPACE && small.count == 0 && small.used == 0);
    CHECK(h.p[1].e->failed && h.p[1].e->n_exposures == 0);
    /* retry: the same event with room */
    CHECK(h_deliver(&h, (size_t)k, 1) == GZ_ERR_FAILED);
    CHECK(sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, id) == 0 && count_recs(&h, 1, GZ_SIGN_REC_EXPOSURE) == 0);
    /* reconnect */
    CHECK(h_connect(&h, 1, 0) == GZ_ERR_FAILED);
    CHECK(sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, id) == 0);
    /* restart: built from the journal, which holds no exposure; the round was in the nonce phase */
    CHECK(h_restart(&h, 1) == GZ_OK && !h.p[1].e->failed && h.p[1].e->n_exposures == 0);
    CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_ABORTED && !h_find(&h, 1, id)->ever_partial);
    h_deliver(&h, (size_t)k, 0);                                    /* the old all_nonces now: refused */
    CHECK(sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, id) == 0);
    h_flush(&h, 100000);
    for (uint32_t g = 1; g <= 3; g++) CHECK(partials_all_exposed(&h, g));
    h_free(&h);
}

/* F1: an action list one slot short at every step of a two-tier round, each
 * party in turn. Whatever the step, the engine is failed until a start, and
 * no partial signature ever leaves without its exposure record. */
static void test_short_lists(void)
{
    static gz_action_t slots[1];
    static uint8_t bytes[64];
    size_t steps = 0, failed = 0;
    for (int at = 0; at < 60; at++) {
        harness_t h;
        gz_action_list_t small;
        h_init(&h, 3);
        CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
        for (int s = 0; s < at && h.nq; s++) h_deliver(&h, 0, 0);
        if (h.nq) {
            h_msg_t m = h.q[0];
            gz_event_t ev;
            if (!w_msg_event(&h.builder, m.from, m.to, m.b, m.len, &ev)) abort();
            gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
            gz_status_t st = gz_sign_handle(h.p[m.to].e, &ev, &small);
            steps++;
            if (st != GZ_OK) {
                failed++;
                CHECK(small.count == 0 && small.used == 0 && h.p[m.to].e->failed);
                CHECK(h_deliver(&h, 0, 1) == GZ_ERR_FAILED);          /* again, with room: still refused */
                CHECK(h_restart(&h, m.to) == GZ_OK);
            }
        }
        h_flush(&h, 100000);
        h_ticks(&h, 40);
        for (uint32_t g = 1; g <= 3; g++) CHECK(partials_all_exposed(&h, g));
        h_free(&h);
    }
    printf("  short lists: %zu steps, %zu refused for room\n", steps, failed);
    CHECK(failed > 10);
}

/* F3 (review A's probe evict-unresolved): a Complete round pushed out of memory
 * by later rounds is still unresolved for C10, across a restart, and still
 * reachable by gz_sign_resolve. */
static void test_evicted_unresolved(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t a[32], c[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *ra = h_newest(&h, 1);
    CHECK(ra && ra->state == GZ_SIGN_ROUND_COMPLETE);
    if (!ra) { h_free(&h); return; }
    memcpy(a, ra->id, 32);
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) { CHECK(h_begin(&h, 1, 3, 0) == GZ_OK); h_flush(&h, 100000); }
    CHECK(h_find(&h, 1, a) == NULL && evicted(h.p[1].e, a) && evicted(h.p[1].e, a)->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(unresolved(h.p[1].e) == GZ_SIGN_MAX_ROUNDS + 1);
    for (int pass = 0; pass < 2; pass++) {                          /* before and after a restart */
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);           /* the same tree on A's outpoint: C10 refuses */
        memcpy(c, h_newest(&h, 0)->id, 32);
        h_flush(&h, 100000);
        CHECK(sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, c) == 0);
        if (pass == 0) CHECK(h_restart(&h, 1) == GZ_OK && evicted(h.p[1].e, a) && evicted(h.p[1].e, a)->state == GZ_SIGN_ROUND_COMPLETE);
    }
    /* resolve reaches it, and the outcome is kept across a restart */
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(h.p[1].e, a, GZ_SIGN_END_LIVE, &list) == GZ_OK && list.count == 1);
    h_apply(&h, 1, &list);
    CHECK(evicted(h.p[1].e, a)->state == GZ_SIGN_ROUND_LIVE);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(h.p[1].e, a, GZ_SIGN_END_DEAD, &list) == GZ_OK && list.count == 0);   /* Live is final: a counted no-op (8.1) */
    CHECK(evicted(h.p[1].e, a)->state == GZ_SIGN_ROUND_LIVE);
    CHECK(h_restart(&h, 1) == GZ_OK && evicted(h.p[1].e, a) && evicted(h.p[1].e, a)->state == GZ_SIGN_ROUND_LIVE);
    h_free(&h);
    /* the control: without the eviction the second round on the outpoint is refused the same way */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    memcpy(c, h_newest(&h, 0)->id, 32);
    h_flush(&h, 100000);
    CHECK(sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, c) == 0);
    h_free(&h);
}

/* A round the embedding keeps (cfg.keep; the node's: a channel's factory) never leaves memory for a new one, at the
 * host or at a member, nor at a start, which asks again while it reads the journal. The others make place in their
 * order. With every place kept a new round is refused and none is lost; a start then still succeeds. */
static uint8_t KEEP_ID[32];
static int KEEP_ALL;
static int keep_it(void *ctx, const gz_sign_round_t *r) { (void)ctx; return KEEP_ALL || memcmp(r->id, KEEP_ID, 32) == 0; }
static gz_status_t keep_restart(harness_t *h, uint32_t g, int keep)
{
    gz_sign_wipe(h->p[g].e);
    h_build(h, g);
    h->p[g].e->cfg.keep = keep ? keep_it : NULL;
    return h_start(h, g);
}
static void test_kept_round(void)
{
    harness_t h;
    uint8_t second[32], third[32], last[32];
    h_init(&h, 3);
    KEEP_ALL = 0;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    memcpy(KEEP_ID, h_newest(&h, 1)->id, 32);
    for (uint32_t g = 0; g < 3; g++) h.p[g].e->cfg.keep = keep_it;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS + 1; i++) {
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        if (i == 0) memcpy(second, h_newest(&h, 1)->id, 32);
        if (i == 2) memcpy(third, h_newest(&h, 1)->id, 32);
    }
    for (uint32_t g = 0; g < 3; g++) {                               /* ten rounds in eight places */
        const gz_sign_round_t *r = h_find(&h, g, KEEP_ID);
        CHECK(r && r->state == (g ? GZ_SIGN_ROUND_COMPLETE : GZ_SIGN_ROUND_DONE));         /* RULE:KEEP_ROUND */
        CHECK(!h_find(&h, g, second) && h_find(&h, g, third));       /* the oldest of the others went */
    }
    CHECK(keep_restart(&h, 1, 1) == GZ_OK && h_find(&h, 1, KEEP_ID) && !h_find(&h, 1, second));
    CHECK(keep_restart(&h, 1, 0) == GZ_OK && !h_find(&h, 1, KEEP_ID));   /* the control: not kept, not held */
    CHECK(keep_restart(&h, 1, 1) == GZ_OK && h_find(&h, 1, KEEP_ID));    /* and a later start that keeps it holds it again */
    /* every place kept */
    KEEP_ALL = 1;
    memcpy(last, h_newest(&h, 1)->id, 32);
    h.p[0].e->cfg.keep = NULL;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    {
        uint8_t n[32];
        memcpy(n, h_newest(&h, 0)->id, 32);
        h_flush(&h, 100000);
        CHECK(!h_find(&h, 1, n) && sent_for(&h, 1, GZ_SIGN_MSG_NONCES, n) == 0 && sent_for(&h, 1, GZ_SIGN_MSG_PARTIALS, n) == 0);
    }
    CHECK(h_find(&h, 1, KEEP_ID) && h_find(&h, 1, last));
    CHECK(keep_restart(&h, 1, 1) == GZ_OK);                          /* RULE:KEEP_START_HAS_ROOM */
    CHECK(h.errors == 0);
    KEEP_ALL = 0;
    h_free(&h);
}

/* F2: when the C7 set has no room (here: a start found more records than
 * fit), every new round is refused with reason 9 before any nonce, never
 * signed with an exposure dropped. */
static void test_exposure_room(void)
{
    harness_t h;
    uint8_t z[32] = {1};
    h_init(&h, 3);
    gz_sign_t *e1 = h.p[1].e;
    size_t n0 = e1->n_exposures;
    e1->n_exposures = GZ_SIGN_MAX_EXPOSURES;                        /* as if full */
    CHECK(add_exposure(e1, z, 0, z, z, NULL, 0, GZ_SIGN_PURPOSE_CREATION) == 0 && e1->exposures_lost);  /* not dropped silently */
    e1->n_exposures = n0;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES), sent = h.n_sent;
    if (k >= 0) h_deliver(&h, (size_t)k, 0);
    gz_sign_msg_t m;
    CHECK(h.n_sent == sent + 1 && gz_sign_decode(h.sent[sent].b, h.sent[sent].len, &m) && m.kind == GZ_SIGN_MSG_ABORT && m.reason == 9);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces && h.p[1].e->n_exposures == 0);
    h_free(&h);
    /* and when the room goes between the proposal and the nonce set: no partial signature */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    CHECK(k >= 0);
    h.p[1].e->exposures_lost = 1;
    if (k >= 0) h_deliver(&h, (size_t)k, 0);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ABORTED && r->why == GZ_SIGN_WHY_CAPACITY && !r->ever_partial);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 0 && h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    h_free(&h);
}

/* Review A, N10 (the secret nonce wiped after a failed nonce_gen) stays
 * equivalent against the pinned library: secp256k1_musig_nonce_gen zeroes
 * the secret nonce on entry and invalidates it on failure, and serialising
 * the public nonce it has just made cannot fail. The engine's wipe is the
 * line that holds if either ever changes. */

/* Review A, N09: the nonce's secret inputs (the session randomness, the
 * session id and its preimage) are wiped once the nonce is made, in every
 * party, whatever round it made them for. */
static void test_nonce_inputs_wiped(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    for (int step = 0; h.nq && step < 100000; step++) {
        h_deliver(&h, 0, 0);
        for (uint32_t g = 0; g < h.n; g++) {
            const gz_sign_t *e = h.p[g].e;
            CHECK(all_zero(e->work_rnd, sizeof e->work_rnd) && all_zero(e->work_sid, sizeof e->work_sid) &&
                  all_zero(e->work_pre, sizeof e->work_pre));
        }
    }
    CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] > 0);
    h_free(&h);
}

/* Review A, A06: a round_all_nonces entry that names an item of another tier
 * (one the member signs, with as many signers) is refused as a bad message,
 * before any nonce signature is looked at. */
static void test_all_nonces_other_tier(void)
{
    harness_t h;
    static uint8_t b[GZ_SIGN_MAX_MSG];
    gz_sign_msg_t m;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES);
    gz_sign_round_t *r = round_of(&h, 2);          /* member 2: items as wide in both tiers */
    CHECK(k >= 0 && r != NULL);
    if (k < 0 || !r) { h_free(&h); return; }
    size_t len = h.q[k].len;
    memcpy(b, h.q[k].b, len);
    CHECK(gz_sign_decode(b, len, &m) && m.n >= 1 && m.tier == 0);
    uint8_t *e0 = NULL;
    uint32_t x = 0xffffffffu;
    for (int q = 0; q < m.n && x == 0xffffffffu; q++) {                /* an entry, and a tier-1 item of the member's as wide */
        e0 = (uint8_t *)(uintptr_t)m.entry[q];
        for (uint32_t i = 0; i < r->def.n_items && x == 0xffffffffu; i++)
            if (r->def.items[i].tier == 1 && pos_of(&r->def.items[i], r->me) >= 0 && r->def.items[i].n_signers == r->def.items[be32(e0)].n_signers) x = i;
    }
    CHECK(x != 0xffffffffu);
    if (x == 0xffffffffu) { h_free(&h); return; }
    wr32(e0, x);
    w_resign(b, len, 0);
    h_drop_msg(&h, (size_t)k);
    h_inject(&h, 0, 2, b, len);
    CHECK(r->state == GZ_SIGN_ROUND_ABORTED && r->why == GZ_SIGN_WHY_BAD_MESSAGE);
    CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    h_free(&h);
}

/* RULE:DECODE_FIRST: a message is decoded whole before anything reads it. A
 * round_all_nonces with one byte after its signature does not decode (240
 * is last, messages.md 4.2), even though every record before it would: the
 * member counts it refused and signs nothing. */
static void test_decode_first(void)
{
    harness_t h;
    static uint8_t b[GZ_SIGN_MAX_MSG + 1];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    CHECK(k >= 0);
    if (k < 0) { h_free(&h); return; }
    size_t len = h.q[k].len;
    memcpy(b, h.q[k].b, len);
    b[len] = 0;
    uint64_t rejected = h.p[1].e->counters[GZ_SIGN_COUNT_REJECTED];
    size_t sent = h.n_sent;
    h_inject(&h, 0, 1, b, len + 1);
    CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_REJECTED] == rejected + 1 && h.n_sent == sent);
    CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    h_deliver(&h, (size_t)k, 0);                                    /* the bytes as sent: signed */
    CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] > 0);
    h_free(&h);
}

/* ---- review B ---- */

static size_t live_secrets(const gz_sign_t *e)
{
    size_t n = 0;
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
        for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) n += e->rounds[k].secnonce_serial[i] != 0 || !all_zero(&e->rounds[k].secnonce[i], sizeof e->rounds[k].secnonce[i]);
    for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) n += e->pending.secnonce_serial[i] != 0 || !all_zero(&e->pending.secnonce[i], sizeof e->pending.secnonce[i]);
    return n;
}

/* B1 (the reviewer's probe P13): a member pads its round_ack with an unknown
 * odd record under its own signature. Up to the size its record's field
 * takes, the ack is taken, saved, and read back by the next start. One byte
 * longer, and at 374 and 3,176 bytes, it is counted and dropped: nothing is
 * saved, the call succeeds, the engine is not failed, the next start
 * succeeds, and the member's plain ack still completes the round. */
static void test_padded_ack(void)
{
    static const size_t pads[] = {0, 59, 60, 200, 3000};
    static uint8_t ack[GZ_SIGN_MAX_SMALL_MSG], big[4096];
    for (size_t pi = 0; pi < sizeof pads / sizeof pads[0]; pi++) {
        harness_t h;
        size_t alen = 0, len;
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        while (h.nq) {
            if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) {
                if (!alen && h.q[0].len <= sizeof ack) { alen = h.q[0].len; memcpy(ack, h.q[0].b, alen); }
                h_drop_msg(&h, 0);
                continue;
            }
            h_deliver(&h, 0, 0);
        }
        CHECK(alen == 172);
        if (!alen) { h_free(&h); continue; }
        len = w_pad(ack, alen, pads[pi], 1, big);
        gz_sign_msg_t m;
        CHECK(gz_sign_decode(big, len, &m) && m.kind == GZ_SIGN_MSG_ACK);          /* a valid message of the codec */
        int fits = len <= GZ_SIGN_MAX_SMALL_MSG;
        CHECK(fits == (pi < 2) && (pi != 1 || len == GZ_SIGN_MAX_SMALL_MSG) && (pi != 2 || len == GZ_SIGN_MAX_SMALL_MSG + 1) &&
              (pi != 3 || len == 374) && (pi != 4 || len == 3176));
        size_t recs = h.p[0].n_recs;
        uint64_t rejected = h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED];
        CHECK(h_inject(&h, 1, 0, big, len) == GZ_OK && !h.p[0].e->failed);
        const gz_sign_round_t *r = h_newest(&h, 0);
        CHECK(r != NULL);
        if (!r) { h_free(&h); continue; }
        if (fits) {
            CHECK(SET_IS(r->acked, 2u) && r->state == GZ_SIGN_ROUND_DONE && h.p[0].n_recs == recs + 1);
            CHECK(h.p[0].recs[recs].type == GZ_SIGN_REC_ACK_RECEIVED && h.p[0].recs[recs].len <= GZ_SIGN_REC_ACK_MAX);
        } else {
            CHECK(SET_IS(r->acked, 0) && r->state == GZ_SIGN_ROUND_COMPLETE && h.p[0].n_recs == recs);
            CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED] == rejected + 1);
        }
        CHECK(h_restart(&h, 0) == GZ_OK && !h.p[0].e->failed);                     /* a saved record is always loadable */
        r = h_newest(&h, 0);
        CHECK(r && r->state == (fits ? GZ_SIGN_ROUND_DONE : GZ_SIGN_ROUND_COMPLETE));
        if (!fits) {
            CHECK(h_inject(&h, 1, 0, ack, alen) == GZ_OK);
            CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE && h_restart(&h, 0) == GZ_OK && h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE);
        }
        CHECK(h.errors == 0);
        h_free(&h);
    }
}

/* B2 (probe P1): a proposal padded by the host up to the engine's limit is
 * taken, saved and read back by the next start; one byte past the limit it
 * is refused with reason 9 before anything is made or saved. Never an error. */
static void test_padded_proposal(void)
{
    static const int less[] = {0, 1, 20, 38, 39, 600, -1};
    static uint8_t b[GZ_SIGN_MAX_PROPOSAL + 16];
    for (size_t di = 0; di < sizeof less / sizeof less[0]; di++) {
        harness_t h;
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        long qi = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
        CHECK(qi >= 0);
        if (qi < 0) { h_free(&h); continue; }
        size_t want = (size_t)((int)GZ_SIGN_MAX_PROPOSAL - less[di]);
        size_t len = w_pad(h.q[qi].b, h.q[qi].len, want - h.q[qi].len - 4, 0, b);
        CHECK(len == want);
        h_drop_msg(&h, (size_t)qi);
        size_t recs = h.p[1].n_recs, sent = h.n_sent;
        CHECK(h_inject(&h, 0, 1, b, len) == GZ_OK && !h.p[1].e->failed);
        if (less[di] >= 0) {
            const gz_sign_round_t *r = h_newest(&h, 1);
            CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->proposal_len == len && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 1);
            CHECK(h.p[1].n_recs > recs && h.p[1].recs[recs].type == GZ_SIGN_REC_ROUND_PROPOSAL && h.p[1].recs[recs].len <= GZ_SIGN_REC_PROPOSAL_MAX);
            if (less[di] == 0) CHECK(h.p[1].recs[recs].len == GZ_SIGN_REC_PROPOSAL_MAX);
            h_flush(&h, 100000);                                                    /* and the round completes with it */
            CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
            CHECK(h_restart(&h, 1) == GZ_OK && h_newest(&h, 1) && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE && h_newest(&h, 1)->proposal_len == len);
        } else {
            gz_sign_msg_t m;
            CHECK(h.n_sent == sent + 1 && gz_sign_decode(h.sent[sent].b, h.sent[sent].len, &m) && m.kind == GZ_SIGN_MSG_ABORT && m.reason == 9);
            CHECK(h_newest(&h, 1) == NULL && h.p[1].n_recs == recs && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 0);
            CHECK(h_restart(&h, 1) == GZ_OK);
        }
        CHECK(h.errors == 0);
        h_free(&h);
    }
}

static int fields_ok(const gz_rmsg_wr_t *w, const gz_rmsg_field_t *table, size_t n)
{
    gz_rmsg_got_t g[8];
    return gz_rmsg_wr_ok(w) && gz_rmsg_fields(w->p, w->n, table, n, g, NULL) == GZ_RMSG_OK;
}

/* B1, B2, B12: every record the engine saves, written by its own writer at
 * the largest size its contents can have (64 items of the party in one tier,
 * a funding transaction, a proposal and every kept message at their limits),
 * fits the work area it is written in and is accepted by the reader's table
 * of the start. One byte more does not fit the writer, so the bound is the
 * record's and not some slack. */
static void test_record_bounds(void)
{
    harness_t h;
    static gz_sign_round_t r;
    static uint8_t funding[GZ_SIGN_MAX_FUNDING_TX + 1], msg[GZ_SIGN_MAX_SMALL_MSG + 1];
    gz_rmsg_wr_t w;
    gz_action_list_t list;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    for (uint32_t g = 0; g < 2; g++) {
        gz_sign_t *e = h.p[g].e;
        const gz_sign_round_t *r0 = h_newest(&h, g);
        emit_t em;
        CHECK(r0 && sizeof e->work_records == GZ_SIGN_WORK_RECORDS && sizeof e->work_rec2 == GZ_SIGN_WORK_REC2);
        if (!r0) break;
        r = *r0;
        /* the host signs every item (I); a member at most its own I_m (SIGNING-64.md 7.2, 7.6) */
        const int n_fill = g == 0 ? GZ_SIGN_MAX_ITEMS : GZ_SIGN_MAX_OWN_ITEMS;
        const size_t own_dif = g == 0 ? 0 : GZ_SIGN_FIELD(4u * GZ_SIGN_MAX_ITEMS) - GZ_SIGN_FIELD(4u * GZ_SIGN_MAX_OWN_ITEMS);
        for (int i = r.def.n_items; i < n_fill; i++) r.def.items[i] = r.def.items[i % r0->def.n_items];
        r.def.n_items = (uint16_t)n_fill; r.def.n_tiers = 1;
        CHECK(count_items(&r, r.me, 0) == n_fill);
        r.proposal_len = GZ_SIGN_MAX_PROPOSAL; r.proposal_saved = 0;
        r.partials_len[0] = r.result_len[0] = GZ_SIGN_MAX_LIST68_MSG;
        r.complete_len = r.tail_len = GZ_SIGN_MAX_SMALL_MSG;
        /* round_started, and round_proposal in its batch */
        started_record(e, &r, 0, &w, e->work_rec2, sizeof e->work_rec2);
        CHECK(fields_ok(&w, T_STARTED, NFIELDS(T_STARTED)) && w.n == GZ_SIGN_REC_STARTED_MAX - own_dif);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        em.out = &list; em.st = GZ_OK; em.e = e;
        save_started(e, &r, 0, &em);
        CHECK(em.st == GZ_OK && list.count == 1 && list.slots[0].u.save.n_records >= 2);
        if (em.st == GZ_OK && list.count == 1) {
            const gz_record_t *rec = list.slots[0].u.save.records;
            gz_rmsg_got_t got[8];
            CHECK(rec[0].type == GZ_SIGN_REC_ROUND_PROPOSAL && rec[0].bytes.len == GZ_SIGN_REC_PROPOSAL_MAX &&
                  gz_rmsg_fields(rec[0].bytes.data, rec[0].bytes.len, T_PROPOSAL, NFIELDS(T_PROPOSAL), got, NULL) == GZ_RMSG_OK);
            CHECK(rec[1].type == GZ_SIGN_REC_ROUND_STARTED && rec[1].bytes.len == GZ_SIGN_REC_STARTED_MAX - own_dif);
        }
        /* exposure (a member's, of its I_m own items) */
        if (g) {
            CHECK(exposure_record(e, &r, 0, funding, GZ_SIGN_MAX_FUNDING_TX, &w));
            CHECK(fields_ok(&w, T_EXPOSURE, NFIELDS(T_EXPOSURE)) && w.n == GZ_SIGN_REC_EXPOSURE_MAX);
            /* one byte more: the reader's bound is the writer's (the start refuses such a record) */
            CHECK(exposure_record(e, &r, 0, funding, GZ_SIGN_MAX_FUNDING_TX + 1, &w) &&
                  !fields_ok(&w, T_EXPOSURE, NFIELDS(T_EXPOSURE)));
        } else {
            /* a party of I items (more than I_m) never writes an exposure record the start takes */
            CHECK(!exposure_record(e, &r, 0, funding, GZ_SIGN_MAX_FUNDING_TX, &w) || !fields_ok(&w, T_EXPOSURE, NFIELDS(T_EXPOSURE)));
        }
        /* The large area is the largest record of all (SIGNING-64.md 7.6): from I = 8N on round_signed's, the
         * host's finals of every item, which fills it exactly */
        CHECK(GZ_SIGN_WORK_RECORDS == GZ_SIGN_REC_SIGNED_MAX && GZ_SIGN_REC_SIGNED_MAX > GZ_SIGN_REC_PROPOSAL_MAX &&
              GZ_SIGN_REC_SIGNED_MAX > GZ_SIGN_REC_EXPOSURE_MAX);
        /* round_signed: a member's carries its result, the host's every item */
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        em.out = &list; em.st = GZ_OK; em.e = e;
        save_signed(e, &r, 0, &em);
        CHECK(em.st == GZ_OK && list.count == 1);
        if (em.st == GZ_OK && list.count == 1) {
            const gz_record_t *rec = list.slots[0].u.save.records;
            gz_rmsg_got_t got[8];
            CHECK(rec[0].bytes.len == (g == 0 ? GZ_SIGN_REC_SIGNED_MAX - GZ_SIGN_FIELD(GZ_SIGN_MAX_LIST68_MSG)
                                              : GZ_SIGN_REC_SIGNED_MAX - GZ_SIGN_FIELD(68u * GZ_SIGN_MAX_ITEMS) + GZ_SIGN_FIELD(68u * GZ_SIGN_MAX_OWN_ITEMS)) &&
                  gz_rmsg_fields(rec[0].bytes.data, rec[0].bytes.len, T_SIGNED, NFIELDS(T_SIGNED), got, NULL) == GZ_RMSG_OK);
        }
        /* round_completed: a member's in the large area, the host's in the small one */
        if (g) completed_record(&r, 1, &w, e->work_records, sizeof e->work_records);
        else completed_record(&r, 0, &w, e->work_rec2, sizeof e->work_rec2);
        CHECK(fields_ok(&w, T_COMPLETED, NFIELDS(T_COMPLETED)));
        CHECK(w.n == (g ? GZ_SIGN_REC_COMPLETED_MAX : GZ_SIGN_FIELD(32u) + GZ_SIGN_FIELD(GZ_SIGN_MAX_SMALL_MSG)));
        /* ack_received (the host's) */
        ack_record(&r, 1, msg, GZ_SIGN_MAX_SMALL_MSG, &w, e->work_rec2, sizeof e->work_rec2);
        CHECK(fields_ok(&w, T_ACK, NFIELDS(T_ACK)) && w.n == GZ_SIGN_REC_ACK_MAX);
        ack_record(&r, 1, msg, GZ_SIGN_MAX_SMALL_MSG + 1, &w, e->work_rec2, sizeof e->work_rec2);
        CHECK(!fields_ok(&w, T_ACK, NFIELDS(T_ACK)));                               /* the reader's bound is the writer's */
        /* round_ended: a member's Aborted with its abort; the host's with whom it blames */
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        em.out = &list; em.st = GZ_OK; em.e = e;
        { gz_pset_t all = gz_pset_first(GZ_PSET_BITS);   /* the largest field 8: 32 bytes */
          save_ended_of(e, r.id, &all, 1, msg, GZ_SIGN_MAX_SMALL_MSG, GZ_SIGN_END_ABORTED, 9, &em); }
        CHECK(em.st == GZ_OK && list.count == 1);
        if (em.st == GZ_OK && list.count == 1) {
            const gz_record_t *rec = list.slots[0].u.save.records;
            gz_rmsg_got_t got[8];
            CHECK(rec[0].bytes.len == GZ_SIGN_REC_ENDED_MAX - (g ? GZ_SIGN_FIELD(GZ_PSET_BYTES) : 0) &&
                  gz_rmsg_fields(rec[0].bytes.data, rec[0].bytes.len, T_ENDED, NFIELDS(T_ENDED), got, NULL) == GZ_RMSG_OK);
        }
    }
    h_free(&h);
}

/* Review A of #281, L2 (D-s2b-3-3): an exposure record of I_m + 1 own items, as the engine's own writer
 * writes it, is refused by the reader (field 12 is bounded by I_m), and a start whose journal holds it in
 * place of the member's real exposure record fails closed; with the real record back it starts. */
static void test_exposure_over_own(void)
{
    harness_t h;
    static gz_sign_round_t r;
    static uint8_t funding[60];
    gz_rmsg_wr_t w;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    long at = -1;
    for (size_t i = 0; i < h.p[1].n_recs; i++)
        if (h.p[1].recs[i].type == GZ_SIGN_REC_EXPOSURE) at = (long)i;
    CHECK(r0 && at >= 0 && r0->def.n_tiers == 1);
    if (r0 && at >= 0 && r0->def.n_tiers == 1) {
        gz_sign_t *e = h.p[1].e;
        r = *r0;
        for (int over = 0; over <= 1; over++) {
            const int n_fill = GZ_SIGN_MAX_OWN_ITEMS + over;
            for (int i = r0->def.n_items; i < n_fill; i++) r.def.items[i] = r0->def.items[i % r0->def.n_items];
            r.def.n_items = (uint16_t)n_fill;
            CHECK(count_items(&r, r.me, 0) == n_fill);
            CHECK(exposure_record(e, &r, 0, funding, sizeof funding, &w));
            CHECK(fields_ok(&w, T_EXPOSURE, NFIELDS(T_EXPOSURE)) == !over);   /* I_m read back; I_m + 1 not */
        }
        /* the I_m + 1 record in the journal, in place of the member's own: the start fails closed */
        h_rec_t keep = h.p[1].recs[at];
        uint8_t *b = malloc(w.n);
        CHECK(b != NULL);
        if (b) {
            memcpy(b, e->work_records, w.n);
            h.p[1].recs[at].b = b; h.p[1].recs[at].len = w.n;
            CHECK(h_restart(&h, 1) != GZ_OK);
            free(b);
            h.p[1].recs[at] = keep;
            CHECK(h_restart(&h, 1) == GZ_OK);                     /* the control: the real record */
            CHECK(h_newest(&h, 1) != NULL);
        }
    }
    h_free(&h);
}

/* B1's property: after any sequence of events the engine accepted, a start
 * over the journal it wrote succeeds. Here every message in flight is padded
 * by its sender with an unknown odd record of some size (signed again where
 * the message is signed), through whole rounds of one and two tiers; then
 * every party starts again. No call fails, whatever is refused. */
static void test_restart_after_padding(void)
{
    static const size_t pads[] = {0, 1, 40, 59, 60, 61, 300, 3000, 9000, 15000};
    static uint8_t b[GZ_SIGN_MAX_MSG + 16384];
    size_t rounds_done = 0, refused = 0;
    for (size_t pi = 0; pi < sizeof pads / sizeof pads[0]; pi++)
        for (uint8_t tiers = 1; tiers <= 2; tiers++)
            for (int who = 0; who < 3; who++) {             /* the host's messages, the members', or all */
                harness_t h;
                h_init(&h, 3);
                CHECK(h_begin(&h, tiers, 3, 0) == GZ_OK);
                for (int step = 0; step < 4000 && h.nq; step++) {
                    h_msg_t m = h.q[0];
                    uint8_t kind = h_kind_of(m.b, m.len);
                    int is_signed = kind != GZ_SIGN_MSG_NONCES && kind != GZ_SIGN_MSG_ALL_NONCES && kind != GZ_SIGN_MSG_STATUS;
                    if ((who == 0 && m.from != 0) || (who == 1 && m.from == 0) || m.len + pads[pi] + 8 > sizeof b) { h_deliver(&h, 0, 0); continue; }
                    size_t len = w_pad(m.b, m.len, pads[pi], is_signed ? (int)m.from : -1, b);
                    uint32_t from = m.from, to = m.to;
                    h_drop_msg(&h, 0);
                    CHECK(h_inject(&h, from, to, b, len) == GZ_OK);
                }
                h_ticks(&h, 30);                                /* deadlines, resends (unpadded), retries */
                rounds_done += h_newest(&h, 0) && h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE;
                for (uint32_t g = 0; g < h.n; g++) {
                    refused += h.p[g].e->counters[GZ_SIGN_COUNT_REJECTED];
                    CHECK(!h.p[g].e->failed);
                    CHECK(h_restart(&h, g) == GZ_OK && !h.p[g].e->failed);
                }
                h_ticks(&h, 30);
                for (uint32_t g = 0; g < h.n; g++) CHECK(h_restart(&h, g) == GZ_OK);
                CHECK(h.errors == 0);
                for (uint32_t g = 1; g < h.n; g++) CHECK(partials_all_exposed(&h, g));
                h_free(&h);
            }
    printf("  padded rounds: %zu done, %zu refusals counted\n", rounds_done, refused);
    CHECK(rounds_done > 0 && refused > 0);
}

/* Drop every queued message to `to` of kind k1 or k2, deliver the rest. */
static void flush_without(harness_t *h, uint32_t to, uint8_t k1, uint8_t k2)
{
    for (size_t guard = 0; h->nq && guard < 200000; guard++) {
        uint8_t k = h_kind_of(h->q[0].b, h->q[0].len);
        if (h->q[0].to == to && (k == k1 || k == k2)) h_drop_msg(h, 0);
        else h_deliver(h, 0, 0);
    }
}

/* B5 (probe P4): five rounds of a member, each with its partial signatures
 * sent and its result withheld. The first leaves memory Unfinished. With and
 * without a restart of the member it is still Unfinished, counted by C10,
 * reachable by gz_sign_resolve, and C10 lets go of its outpoint when it is
 * resolved; the unfinished deadline ends the others, also the one that has
 * left memory in the second run. */
#define UN (GZ_SIGN_MAX_ROUNDS + 1)   /* one round more than the engine holds in full */
static void test_unfinished_across_restart(void)
{
    for (int restart = 0; restart < 2; restart++)
        for (int by_deadline = 0; by_deadline < 2; by_deadline++) {
            harness_t h;
            uint8_t id1[32], id5[32];
            gz_action_list_t list;
            h_init(&h, 1);
            for (int k = 0; k < UN; k++) {
                CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
                flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
                const gz_sign_round_t *r = h_newest(&h, 1);
                CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial);
                if (r && k == 0) memcpy(id1, r->id, 32);
                if (r && k == UN - 1) memcpy(id5, r->id, 32);
                if (k < UN - 1) h_host_settle(&h);     /* the host's Complete round ends, so the host has room */
            }
            gz_sign_t *e = h.p[1].e;
            CHECK(!find(e, id1) && evicted(e, id1) && evicted(e, id1)->state == GZ_SIGN_ROUND_UNFINISHED);
            CHECK(unresolved(e) == UN && e->n_exposures == UN);
            if (restart) {
                CHECK(h_restart(&h, 1) == GZ_OK);
                e = h.p[1].e;
                /* its true state again: Unfinished, not Active; and the same rounds in memory as before */
                CHECK(!find(e, id1) && evicted(e, id1) && evicted(e, id1)->state == GZ_SIGN_ROUND_UNFINISHED);
                CHECK(unresolved(e) == UN && e->n_exposures == UN);
                CHECK(find(e, id5) && find(e, id5)->state == GZ_SIGN_ROUND_ACTIVE && find(e, id5)->ever_partial);
                for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
                    CHECK(e->rounds[k].state == (same(e->rounds[k].id, id5, 32) ? GZ_SIGN_ROUND_ACTIVE : GZ_SIGN_ROUND_UNFINISHED));
            }
            e->cfg.unfinished_ticks = 5;
            if (!by_deadline) {
                size_t recs = h.p[1].n_recs;
                gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
                CHECK(gz_sign_resolve(e, id1, GZ_SIGN_END_ABANDONED, &list) == GZ_OK && list.count == 1);
                h_apply(&h, 1, &list);
                CHECK(h.p[1].n_recs == recs + 1 && evicted(e, id1)->state == GZ_SIGN_ROUND_ABANDONED && unresolved(e) == UN - 1);   /* C10 lets go */
            }
            for (int i = 0; i < 80; i++) h_tick(&h, 1);
            CHECK(unresolved(e) == 0 && evicted(e, id1) && evicted(e, id1)->state == GZ_SIGN_ROUND_ABANDONED);
            CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == UN);               /* one each, no more */
            CHECK(h_restart(&h, 1) == GZ_OK && unresolved(h.p[1].e) == 0);
            CHECK(evicted(h.p[1].e, id1) && evicted(h.p[1].e, id1)->state == GZ_SIGN_ROUND_ABANDONED);
            /* Abandoned moves on to Dead, also for the round that left memory: then its record leaves C7 (B8) */
            gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_resolve(h.p[1].e, id1, GZ_SIGN_END_DEAD, &list) == GZ_OK && h.p[1].e->n_exposures == UN - 1);
            h_apply(&h, 1, &list);
            CHECK(h_restart(&h, 1) == GZ_OK && h.p[1].e->n_exposures == UN - 1 && !evicted(h.p[1].e, id1) && h.errors == 0);
            h_free(&h);
        }
}

/* safety-rule.md section 2 and C11 (the hostile suite's fund_late): an acked round, Abandoned, then funded, not live
 * (its own funding buried, not live for this member): round_ended outcome 6 saved once, the round funded-not-live, its
 * exposure record KEPT (C7: the output is on the chain, one tree on it, ever), final (a later Live is a counted no-op,
 * nothing saved), and all of it kept across a restart; held in memory, and left memory (reached through its exposure
 * entry). Then the host proposes on that outpoint again, another tree and the same one: refused with reason 11, no
 * partial signature, before and after a restart. The journal read back holds the records every version wrote for such
 * an end (exposure, round_ended 5, round_ended 6), so the entry a former version dropped is there again. */
static void nl_other_tree(gz_sign_def_t *dd, int which)
{
    (void)which;
    gz_sign_item_txw(dd, (uint16_t)(dd->n_items - 1))[0] ^= 1;
}

/* A round begun on the closed outpoint is refused by member 1 with reason 11; nothing is signed or recorded. */
static void nl_refused(harness_t *h, int other)
{
    gz_sign_msg_t m;
    size_t nx = h->p[1].e->n_exposures, aborts = h_count_kind(h, 1, GZ_SIGN_MSG_ABORT);
    size_t partials = h_count_kind(h, 1, GZ_SIGN_MSG_PARTIALS), nonces = h_count_kind(h, 1, GZ_SIGN_MSG_NONCES);
    size_t saved = count_recs(h, 1, GZ_SIGN_REC_EXPOSURE);
    h->builder.mutate = other ? nl_other_tree : NULL;
    CHECK(h_begin(h, 1, 3, WF_SAME_TREE) == GZ_OK);
    h_flush(h, 100000);
    h->builder.mutate = NULL;
    const h_sent_t *a = h_sent_kind(h, 1, GZ_SIGN_MSG_ABORT, aborts);
    CHECK(a && gz_sign_decode(a->b, a->len, &m) && m.reason == 11);          /* Kills C7_NOT_LIVE_CLOSED, C7_AT_PROPOSAL */
    CHECK(h_count_kind(h, 1, GZ_SIGN_MSG_NONCES) == nonces && h_count_kind(h, 1, GZ_SIGN_MSG_PARTIALS) == partials);
    CHECK(h->p[1].e->n_exposures == nx && count_recs(h, 1, GZ_SIGN_REC_EXPOSURE) == saved);
}

static void test_not_live(void)
{
    for (int evict = 0; evict < 2; evict++) {
        harness_t h;
        gz_action_list_t list;
        uint8_t a[32];
        size_t nx, ended;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
        h_flush(&h, 100000);
        const gz_sign_round_t *ra = h_newest(&h, 1);
        CHECK(ra && ra->state == GZ_SIGN_ROUND_COMPLETE);
        if (!ra) { h_free(&h); return; }
        memcpy(a, ra->id, 32);
        for (int i = 0; evict && i < GZ_SIGN_MAX_ROUNDS; i++) { CHECK(h_begin(&h, 1, 3, 0) == GZ_OK); h_flush(&h, 100000); }
        CHECK((h_find(&h, 1, a) == NULL) == evict && exposed_of(h.p[1].e, a) != NULL);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, a, GZ_SIGN_END_ABANDONED, &list) == GZ_OK && list.count == 1);
        h_apply(&h, 1, &list);
        {   /* Abandoned is not closed: a late burial can still make it Live (C11) */
            const gz_tree_exposure_t *x = &h.p[1].e->exposures[exposed_of(h.p[1].e, a) - h.p[1].e->exposed];
            CHECK(gz_sign_output_closed(h.p[1].e, x->funding.txid, x->funding.vout) == 0);
        }
        nx = h.p[1].e->n_exposures;
        ended = count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, a, GZ_SIGN_END_NOT_LIVE, &list) == GZ_OK && list.count == 1);
        h_apply(&h, 1, &list);
        CHECK(count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 1);
        {   /* the record saved: this round, outcome 6 */
            const h_rec_t *r = &h.p[1].recs[h.p[1].n_recs - 1];
            gz_rmsg_got_t g[NFIELDS(T_ENDED)];
            CHECK(r->type == GZ_SIGN_REC_ROUND_ENDED &&
                  gz_rmsg_fields(r->b, r->len, T_ENDED, NFIELDS(T_ENDED), g, NULL) == GZ_RMSG_OK &&
                  same(g[0].v, a, 32) && g[1].v[0] == GZ_SIGN_END_NOT_LIVE);
        }
        /* kept in C7: the output exists (Kills DEAD_LEAVES_C7_ALONE) */
        CHECK(h.p[1].e->n_exposures == nx && exposed_of(h.p[1].e, a) &&
              exposed_of(h.p[1].e, a)->state == (evict ? GZ_SIGN_ROUND_NOT_LIVE : GZ_SIGN_ROUND_FREE));
        CHECK(evict || h_find(&h, 1, a)->state == GZ_SIGN_ROUND_NOT_LIVE);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, a, GZ_SIGN_END_LIVE, &list) == GZ_OK && list.count == 0);   /* terminal */
        h.p[0].e->cfg.retry = NULL;
        for (int again = 0; again < 2; again++) {
            if (!evict || again) {   /* evict: a new round refused at the proposal takes no slot of the others */
                nl_refused(&h, 1);
                nl_refused(&h, 0);
            }
            CHECK(unresolved(h.p[1].e) == (evict ? GZ_SIGN_MAX_ROUNDS : 0));                 /* C10: counted as Dead */
            {   /* what the funding engine asks: this output, no other of its transaction; without an answer, closed */
                const gz_tree_exposure_t *x = &h.p[1].e->exposures[exposed_of(h.p[1].e, a) - h.p[1].e->exposed];
                CHECK(gz_sign_output_closed(h.p[1].e, x->funding.txid, x->funding.vout) == 1);
                CHECK(gz_sign_output_closed(h.p[1].e, x->funding.txid, x->funding.vout + 1) == 0);
                CHECK(gz_sign_output_closed(NULL, x->funding.txid, 0) == 1 && gz_sign_output_closed(h.p[1].e, NULL, 0) == 1);
                h.p[1].e->exposures_lost = 1;   /* records lost: closed where one says so, never open anywhere else */
                CHECK(gz_sign_output_closed(h.p[1].e, x->funding.txid, x->funding.vout) == GZ_SIGN_OUTPUT_CLOSED);
                CHECK(gz_sign_output_closed(h.p[1].e, x->funding.txid, x->funding.vout + 1) == GZ_SIGN_OUTPUT_UNKNOWN);   /* Kills C7_LOST_UNKNOWN */
                h.p[1].e->exposures_lost = 0;
            }
            CHECK(!gz_sign_lobby_abandoned(h.p[1].e, exposed_of(h.p[1].e, a)->scope));       /* and by the watch budget */
            /* Kills REPLAY_NOT_LIVE_KEPT (left memory), REPLAY_NOT_LIVE_HELD */
            CHECK(h_restart(&h, 1) == GZ_OK && h.p[1].e->n_exposures == nx && exposed_of(h.p[1].e, a) && h.errors == 0);
            CHECK(exposed_of(h.p[1].e, a)->state == (evict ? GZ_SIGN_ROUND_NOT_LIVE : GZ_SIGN_ROUND_FREE));
            CHECK(evict || (h_find(&h, 1, a) && h_find(&h, 1, a)->state == GZ_SIGN_ROUND_NOT_LIVE));
        }
        h_free(&h);
    }
    {   /* The lobby is not refused for ever: once the round has left memory, a next attempt on another transaction that
         * spends none of its inputs (they are spent) is signed; its own outpoint and transaction stay refused. */
        harness_t h;
        gz_action_list_t list;
        gz_sign_round_t *ra;
        uint8_t a[32];
        h_init(&h, 3);
        h.p[0].e->cfg.retry = NULL;
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
        h_flush(&h, 100000);
        ra = (gz_sign_round_t *)h_newest(&h, 1);
        CHECK(ra && ra->state == GZ_SIGN_ROUND_COMPLETE);
        if (!ra) { h_free(&h); return; }
        memcpy(a, ra->id, 32);
        for (uint32_t g = 1; g <= 3; g++) {     /* every member's attempt 1 ends so, and leaves its memory */
            ra = (gz_sign_round_t *)h_find(&h, g, a);
            CHECK(ra != NULL);
            if (!ra) { h_free(&h); return; }
            gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_resolve(h.p[g].e, a, GZ_SIGN_END_NOT_LIVE, &list) == GZ_OK);
            h_apply(&h, g, &list);
            add_known(h.p[g].e, a);             /* as take_slot does when it needs the slot */
            keep_exposed_state(h.p[g].e, ra);
            memset(ra, 0, sizeof *ra);
            CHECK(evicted(h.p[g].e, a) && evicted(h.p[g].e, a)->state == GZ_SIGN_ROUND_NOT_LIVE);
        }
        nl_refused(&h, 1);
        CHECK(h_begin(&h, 1, 3, WF_FRESH_INPUTS) == GZ_OK);
        h_flush(&h, 100000);
        CHECK(h_newest(&h, 1) && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);          /* Kills H11_NOT_LIVE_PASSED */
        CHECK(h.p[1].e->n_exposures == 2 && h.errors == 0);
        h_free(&h);
    }
    {   /* an outcome past the four is refused, nothing saved */
        harness_t h;
        gz_action_list_t list;
        uint8_t id[32] = {0};
        h_init(&h, 1);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_NOT_LIVE + 1, &list) == GZ_ERR_ARGUMENT && list.count == 0);
        h_free(&h);
    }
}

/* Every message delivered but a round_complete to member 1, which stays queued. */
static void flush_but_complete(harness_t *h)
{
    size_t i = 0;
    for (size_t guard = 0; i < h->nq && guard < 200000; guard++) {
        if (h->q[i].to == 1 && h_kind_of(h->q[i].b, h->q[i].len) == GZ_SIGN_MSG_COMPLETE) i++;
        else h_deliver(h, i, 0);
    }
}

/* As nl_other_tree for every definition but the first one built since NL_BUILT was cleared: a start rebuilds round 1's
 * tree, then round 2's. */
static int NL_BUILT;
static void nl_second_tree(gz_sign_def_t *dd, int which)
{
    if (NL_BUILT++) nl_other_tree(dd, which);
}

/* C7 at the ack (safety-rule.md C7; review of #434): the partial signatures of a second tree left under a version that
 * had forgotten the first one's record when it ended funded, not live. Started again with this version, the member
 * holds both records and never acks the second tree, however often the round_complete comes. And with records lost at
 * the start (lost = 1) it acks nothing at all: no record held says the output is closed, and none can say it is open. */
static void test_c7_at_ack(void)
{
    for (int lost = 0; lost < 2; lost++) {
        harness_t h;
        gz_action_list_t list;
        uint8_t a[32], b[32];
        h_init(&h, 3);
        h.p[0].e->cfg.retry = NULL;
        if (!lost) {
            CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
            h_flush(&h, 100000);
            const gz_sign_round_t *ra = h_newest(&h, 1);
            CHECK(ra && ra->state == GZ_SIGN_ROUND_COMPLETE);
            if (!ra) { h_free(&h); return; }
            memcpy(a, ra->id, 32);
            for (uint32_t g = 1; g <= 3; g++) {
                gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
                CHECK(gz_sign_resolve(h.p[g].e, a, GZ_SIGN_END_NOT_LIVE, &list) == GZ_OK);
                h_apply(&h, g, &list);
                drop_exposure(h.p[g].e, a);                /* as that version did, in memory only */
            }
            h.builder.mutate = nl_other_tree;
        }
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
        flush_but_complete(&h);
        const gz_sign_round_t *r = h_newest(&h, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial && r->tier_state[r->def.n_tiers - 1] == GZ_SIGN_TIER_DONE);
        CHECK(q_find(&h, 0, 1, GZ_SIGN_MSG_COMPLETE) >= 0);
        if (!r) { h_free(&h); return; }
        memcpy(b, r->id, 32);
        const size_t acks = h_count_kind(&h, 1, GZ_SIGN_MSG_ACK), done = count_recs(&h, 1, GZ_SIGN_REC_ROUND_COMPLETED);
        CHECK(acks == (lost ? 0u : 1u));                   /* the first tree's */
        if (!lost) h.builder.mutate = nl_second_tree;
        for (int again = 0; again < 2; again++) {
            NL_BUILT = 0;
            CHECK(h_restart(&h, 1) == GZ_OK && h.p[1].e->n_exposures == (lost ? 1u : 2u));
            if (lost) h.p[1].e->exposures_lost = 1;
            long k = q_find(&h, 0, 1, GZ_SIGN_MSG_COMPLETE);
            CHECK(k >= 0);
            if (k < 0) break;
            h_inject(&h, 0, 1, h.q[k].b, h.q[k].len);      /* a copy: the queued one comes again after the next start */
            r = h_find(&h, 1, b);
            CHECK(r && r->state == GZ_SIGN_ROUND_UNFINISHED && r->ack_refused);              /* Kills C7_AT_ACK, C7_LOST_AT_ACK */
            CHECK(r && r->why == (lost ? GZ_SIGN_WHY_CAPACITY : GZ_SIGN_WHY_OTHER_TREE));
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks && count_recs(&h, 1, GZ_SIGN_REC_ROUND_COMPLETED) == done);
        }
        CHECK(h.errors == 0);
        h_free(&h);
    }
    {   /* the control: the same start with its one record whole acks */
        harness_t h;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
        flush_but_complete(&h);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == 0 && h_restart(&h, 1) == GZ_OK);
        h_flush(&h, 100000);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) >= 1 && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
        h_free(&h);
    }
}

/* B10 (probe P10): at a start, a round whose identifier the filter of refused
 * identifiers happens to answer "known" for (a false positive: here its ten
 * positions are set by hand, with nothing in the exact list) is taken up all
 * the same, with its exposure and its place in C10. */
static void test_replay_filter_hit(void)
{
    for (int hit = 0; hit < 2; hit++) {
        harness_t h;
        uint8_t id[32];
        gz_stored_batch_t batch;
        int ok = 1;
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
        const gz_sign_round_t *r = h_newest(&h, 1);
        CHECK(r && r->ever_partial);
        if (!r) { h_free(&h); continue; }
        memcpy(id, r->id, 32);
        gz_sign_t *e = h.p[1].e;
        h_party_t *p = &h.p[1];
        reset_rounds(e);
        if (hit) {
            uint32_t pos[GZ_SIGN_KNOWN_FILTER_K];
            filter_positions(e, id, pos);
            for (int k = 0; k < GZ_SIGN_KNOWN_FILTER_K; k++) e->known_filter[pos[k] >> 3] |= (uint8_t)(1u << (pos[k] & 7));
            CHECK(is_known(e, id) && !known_exactly(e, id));
        }
        h_rewind(p);
        while (h_next(p, &batch)) {
            const uint8_t *prop = NULL;
            size_t plen = 0;
            for (size_t i = 0; i < batch.n_records; i++)
                if ((batch.records[i].type >> 16) == GZ_SIGN_REC_AREA && !replay(e, &batch.records[i], &prop, &plen)) ok = 0;
        }
        CHECK(ok && find(e, id) && find(e, id)->ever_partial && e->n_exposures == 1 && unresolved(e) == 1);
        /* an identifier held exactly is still not taken up twice */
        h_rewind(p);
        add_known(e, id);
        size_t held = 0;
        memset(e->rounds, 0, sizeof e->rounds);
        while (h_next(p, &batch)) {
            const uint8_t *prop = NULL;
            size_t plen = 0;
            for (size_t i = 0; i < batch.n_records; i++)
                if ((batch.records[i].type >> 16) == GZ_SIGN_REC_AREA && !replay(e, &batch.records[i], &prop, &plen)) ok = 0;
        }
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) held += e->rounds[k].state != GZ_SIGN_ROUND_FREE;
        CHECK(ok && held == 0);
        /* its partial signatures are out all the same: the round is Unfinished, counted by C10 and reachable */
        CHECK(evicted(e, id) && evicted(e, id)->state == GZ_SIGN_ROUND_UNFINISHED && unresolved(e) == 1);
        CHECK(h_restart(&h, 1) == GZ_OK);
        h_free(&h);
    }
}

static int has_rec(const h_party_t *p, uint32_t type)
{
    for (size_t i = 0; i < p->n_recs; i++) if (p->recs[i].type == type) return 1;
    return 0;
}

/* B11 (probe P8) and mutant N17: a member's journal that ends between the
 * round_signed of tier 0 and the round_started of tier 1 (a crash between
 * the two batches). A start begins tier 1: new nonces, saved, then sent.
 * When that start's actions do not fit, it fails, the engine is failed, and
 * no secret nonce is left in memory. */
static void test_start_begins_next_tier(void)
{
    for (int room = 0; room < 2; room++) {
        harness_t h;
        static gz_action_t slots[1];
        static uint8_t bytes[64];
        gz_action_list_t list;
        int more = 1;
        h_init(&h, 1);
        CHECK(h_begin(&h, 2, 1, 0) == GZ_OK);
        h_party_t *p = &h.p[1];
        while (h.nq && !has_rec(p, GZ_SIGN_REC_ROUND_SIGNED)) h_deliver(&h, 0, 0);
        size_t cut = p->n_recs;
        for (size_t i = 0; i < p->n_recs && cut == p->n_recs; i++)
            if (p->recs[i].type == GZ_SIGN_REC_ROUND_SIGNED)
                for (size_t j = i + 1; j < p->n_recs; j++) if (p->recs[j].type == GZ_SIGN_REC_ROUND_STARTED) { cut = j; break; }
        CHECK(cut < p->n_recs);
        for (size_t i = cut; i < p->n_recs; i++) free(p->recs[i].b);
        p->n_recs = cut;
        while (h.nq) h_drop_msg(&h, 0);
        size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
        uint64_t made;
        gz_sign_wipe(p->e);
        h_build(&h, 1);
        made = p->e->counters[GZ_SIGN_COUNT_NONCES_MADE];
        if (room) {
            CHECK(h_start(&h, 1) == GZ_OK);
            const gz_sign_round_t *r = h_newest(&h, 1);
            CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->tier == 1 && r->tier_state[0] == GZ_SIGN_TIER_DONE && r->tier_state[1] == GZ_SIGN_TIER_NONCES);
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces + 1 && p->e->counters[GZ_SIGN_COUNT_NONCES_MADE] > made);
            CHECK(p->n_recs > cut && p->recs[cut].type == GZ_SIGN_REC_ROUND_STARTED);
            h_flush(&h, 100000);                                    /* and the round completes */
            CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
        } else {
            gz_storage_reader_t rd = {h_next, h_rewind, p, p->incarnation, 0, {NULL, 0}};
            gz_action_list_init(&list, slots, 1, bytes, sizeof bytes);
            CHECK(gz_sign_start(p->e, &rd, &list, &more) == GZ_ERR_NO_SPACE && list.count == 0 && p->e->failed);
            CHECK(p->e->counters[GZ_SIGN_COUNT_NONCES_MADE] > made);              /* it did make them */
            CHECK(live_secrets(p->e) == 0);
            CHECK(h_start(&h, 1) == GZ_OK && !p->e->failed);                        /* and a start with room recovers */
        }
        h_free(&h);
    }
}

/* Mutant N16: an engine that fails wipes every secret nonce it holds (here a
 * member's proposal whose answer does not fit: the nonces were made). */
static void test_failed_engine_holds_no_secret(void)
{
    harness_t h;
    static gz_action_t slots[1];
    static uint8_t bytes[64];
    gz_action_list_t small;
    gz_event_t ev;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    CHECK(live_secrets(h.p[0].e) > 0);                                              /* the host's own, made at begin */
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k >= 0) {
        uint64_t made = h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE];
        CHECK(w_msg_event(&h.builder, 0, 1, h.q[k].b, h.q[k].len, &ev));
        gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
        CHECK(gz_sign_handle(h.p[1].e, &ev, &small) == GZ_ERR_NO_SPACE && h.p[1].e->failed);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] > made && live_secrets(h.p[1].e) == 0);
    }
    /* the host: a timer step whose actions do not fit (a resend) */
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED; ev.u.timer.timer_id = TIMER_ID;
    gz_action_list_init(&small, slots, 0, bytes, 0);
    CHECK(gz_sign_handle(h.p[0].e, &ev, &small) != GZ_OK && h.p[0].e->failed && live_secrets(h.p[0].e) == 0);
    h_free(&h);
}

/* Mutants F23 and F26: gz_sign_resolve is refused while the engine is failed,
 * and a resolve whose record does not fit fails the engine and changes
 * nothing; a start recovers. */
static void test_resolve_errors(void)
{
    harness_t h;
    static gz_action_t slots[1];
    static uint8_t bytes[8];
    gz_action_list_t list;
    uint8_t id[32];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    if (!r) { h_free(&h); return; }
    memcpy(id, r->id, 32);
    gz_action_list_init(&list, slots, 1, bytes, sizeof bytes);                     /* no room for round_ended */
    CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_LIVE, &list) == GZ_ERR_NO_SPACE && list.count == 0 && list.used == 0);
    CHECK(h.p[1].e->failed && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_LIVE, &list) == GZ_ERR_FAILED && list.count == 0);
    CHECK(h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(h_restart(&h, 1) == GZ_OK && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_LIVE, &list) == GZ_OK && list.count == 1 && h_newest(&h, 1)->state == GZ_SIGN_ROUND_LIVE);
    h_free(&h);
}

/* Mutant K34: while a member waits for the result of a round it sent partial
 * signatures for (Active, in memory), C10 counts that round: a second round
 * with the same tree on its outpoint is refused with reason 6. */
static void test_c10_active_with_partials(void)
{
    harness_t h;
    uint8_t c[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial && unresolved(h.p[1].e) == 1);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    memcpy(c, h_newest(&h, 0)->id, 32);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k >= 0) {
        size_t sent = h.n_sent;
        gz_sign_msg_t m;
        h_deliver(&h, (size_t)k, 0);
        CHECK(h.n_sent == sent + 1 && gz_sign_decode(h.sent[sent].b, h.sent[sent].len, &m) && m.kind == GZ_SIGN_MSG_ABORT && m.reason == 6);
        CHECK(!find(h.p[1].e, c) && sent_for(&h, 1, GZ_SIGN_MSG_NONCES, c) == 0);
        CHECK(r->state == GZ_SIGN_ROUND_ACTIVE);                                    /* and the waiting round is not given up for it */
    }
    h_free(&h);
}

/* B8: the C7 set at its limit refuses new rounds (reason 9) only until a
 * creation is resolved Dead (C4(d)): its record leaves the set, in memory and
 * at the next start, and the member signs again. Live and Abandoned records
 * stay: one tree per funding output, as long as the output can exist. */
static void test_exposures_recover(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t ids[3][32], fill[32] = {0};
    h_init(&h, 1);
    for (int k = 0; k < 3; k++) {
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        h_flush(&h, 100000);
        CHECK(h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
        memcpy(ids[k], h_newest(&h, 1)->id, 32);
    }
    gz_sign_t *e = h.p[1].e;
    CHECK(e->n_exposures == 3);
    /* the set filled to its limit with records of rounds that left memory Unfinished, of this lobby:
     * their fundings spend the world's fixed host-coin input, as the rounds above do (H11 holds) */
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    CHECK(r0->n_fin >= 1);
    for (size_t i = e->n_exposures; i < GZ_SIGN_MAX_EXPOSURES; i++) {
        fill[0] = (uint8_t)i; fill[1] = (uint8_t)(i >> 8); fill[2] = 0xee;
        CHECK(add_exposure(e, fill, 7, fill, fill, (const uint8_t (*)[36])r0->fin, 1, GZ_SIGN_PURPOSE_CREATION));
        e->exposed[i].state = GZ_SIGN_ROUND_UNFINISHED;
    }
    CHECK(e->n_exposures == GZ_SIGN_MAX_EXPOSURES && !e->exposures_lost);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);                                          /* full: refused, reason 9 */
    {
        size_t sent = h.n_sent;
        gz_sign_msg_t m;
        h_flush(&h, 1);
        CHECK(h.n_sent == sent + 1 && gz_sign_decode(h.sent[sent].b, h.sent[sent].len, &m) && m.kind == GZ_SIGN_MSG_ABORT && m.reason == 9);
        h_flush(&h, 100000);
    }
    /* Live and Abandoned do not make room */
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(e, ids[0], GZ_SIGN_END_LIVE, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(e, ids[1], GZ_SIGN_END_ABANDONED, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    CHECK(e->n_exposures == GZ_SIGN_MAX_EXPOSURES);
    /* Dead does: of a round in memory (ids[2]) and of one that left it (the first filler) */
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(e, ids[2], GZ_SIGN_END_DEAD, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    CHECK(e->n_exposures == GZ_SIGN_MAX_EXPOSURES - 1 && !exposed_of(e, ids[2]) && exposed_of(e, ids[0]) && exposed_of(e, ids[1]));
    fill[0] = 3; fill[1] = 0; fill[2] = 0xee;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(e, fill, GZ_SIGN_END_DEAD, &list) == GZ_OK && e->n_exposures == GZ_SIGN_MAX_EXPOSURES - 2 && !exposed_of(e, fill));
    for (size_t i = 0; i < e->n_exposures; i++)                                     /* the set stays whole: no hole, no entry twice */
        CHECK(!all_zero(e->exposed[i].round_id, 32) && exposed_of(e, e->exposed[i].round_id) == &e->exposed[i]);
    /* Re-reviews of #137, round 4 (safety-rule.md C7, "No attempt after an abandonment"): there is room again,
     * but ids[1], an attempt of this lobby with partial signatures out, is Abandoned, so the member takes part in
     * no further attempt of the lobby (reason 129) until it is Dead. (Before round 4 this attempt was signed.) */
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    {
        size_t sent = h.n_sent;
        gz_sign_msg_t m;
        h_flush(&h, 1);
        CHECK(h.n_sent == sent + 1 && gz_sign_decode(h.sent[sent].b, h.sent[sent].len, &m) && m.kind == GZ_SIGN_MSG_ABORT && m.reason == 129);
        h_flush(&h, 100000);
    }
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_resolve(e, ids[1], GZ_SIGN_END_DEAD, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    CHECK(e->n_exposures == GZ_SIGN_MAX_EXPOSURES - 3 && !exposed_of(e, ids[1]));
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);                                          /* room again, ids[1] Dead: signed */
    h_flush(&h, 100000);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(e->n_exposures == GZ_SIGN_MAX_EXPOSURES - 2);
    /* a start reads the same from the journal: the Dead rounds' records are not in the set, the others are */
    CHECK(h_restart(&h, 1) == GZ_OK);
    e = h.p[1].e;
    CHECK(e->n_exposures == 2 && !exposed_of(e, ids[2]) && !exposed_of(e, ids[1]) && exposed_of(e, ids[0]) && !e->exposures_lost);
    /* the Dead outpoint is free for C7 (it can never exist); the Live one still holds its one tree */
    h_free(&h);
}

/* Review B's confirmation, N2 (probe C6): round A's result is withheld, round
 * B is proposed (A is Unfinished, superseded), then A's result arrives and A
 * runs again. A crash before round_complete: the start must bring A back
 * running, as it was, so that it acks and completes when the host answers.
 * With and without the restart. */
static void test_revived_round_across_restart(void)
{
    for (int restart = 0; restart < 2; restart++) {
        harness_t h;
        uint8_t a_id[32];
        gz_sign_round_t *a;
        h_init(&h, 1);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
        CHECK(h_newest(&h, 1) != NULL);
        if (!h_newest(&h, 1)) { h_free(&h); continue; }
        memcpy(a_id, h_newest(&h, 1)->id, 32);
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        flush_without(&h, 1, GZ_SIGN_MSG_RESULT, GZ_SIGN_MSG_COMPLETE);
        a = find(h.p[1].e, a_id);
        CHECK(a && a->state == GZ_SIGN_ROUND_UNFINISHED && a->why == GZ_SIGN_WHY_SUPERSEDED);
        h_connect(&h, 1, 0);                                 /* the member asks again */
        for (size_t guard = 0; h.nq && guard < 10000; guard++) {      /* of the host's answers only A's result arrives */
            const h_msg_t *m = &h.q[0];
            if (m->to == 1 && !(h_kind_of(m->b, m->len) == GZ_SIGN_MSG_RESULT && same(m->b + GZ_RMSG_HEADER + 2, a_id, 32))) h_drop_msg(&h, 0);
            else h_deliver(&h, 0, 0);
        }
        a = find(h.p[1].e, a_id);
        CHECK(a && a->state == GZ_SIGN_ROUND_ACTIVE && a->tier_state[0] == GZ_SIGN_TIER_DONE);
        if (restart) {
            CHECK(h_restart(&h, 1) == GZ_OK);
            a = find(h.p[1].e, a_id);
            CHECK(a && a->state == GZ_SIGN_ROUND_ACTIVE && a->tier_state[0] == GZ_SIGN_TIER_DONE && a->ever_partial);
        }
        while (h.nq) h_drop_msg(&h, 0);
        h_tick(&h, 0);                                       /* a tick later the host answers a request again */
        while (h.nq) h_drop_msg(&h, 0);
        h_connect(&h, 1, 0);
        h_flush(&h, 10000);
        a = find(h.p[1].e, a_id);
        CHECK(a && a->state == GZ_SIGN_ROUND_COMPLETE && sent_for(&h, 1, GZ_SIGN_MSG_ACK, a_id) == 1);
        CHECK(h_find(&h, 0, a_id) && h_find(&h, 0, a_id)->state == GZ_SIGN_ROUND_DONE && h.errors == 0);
        h_free(&h);
    }
}

/* Audit e2e H1, signing-round.md 6 step 5: before its partial signatures a member checks C7 again. An
 * exposure for another tree on the round's outpoint, recorded after the proposal was taken (here set
 * straight into the engine's exposure list, as a start reads one back from the journal), refuses the
 * round with reason 11, and no partial signature leaves. With the proposal-time check in place no honest
 * journal reaches this state; the recheck is what the spec asks for, and this test holds it. */
static void c7_at_signing(int not_live)
{
    harness_t h;
    uint8_t other[32], fid[32];
    gz_sign_msg_t m;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    gz_sign_round_t *r = (gz_sign_round_t *)gz_sign_latest(h.p[1].e);
    CHECK(k >= 0 && r && r->state == GZ_SIGN_ROUND_ACTIVE && !r->ever_partial);
    if (k < 0 || !r) { h_free(&h); return; }
    memcpy(other, r->def.tree_digest, 32);
    other[0] ^= !not_live;
    memset(fid, 0x5a, 32);
    CHECK(add_exposure(h.p[1].e, r->def.funding_txid, r->def.funding_vout, other, fid, NULL, 0, GZ_SIGN_PURPOSE_CREATION));
    if (not_live) h.p[1].e->exposed[h.p[1].e->n_exposures - 1].state = GZ_SIGN_ROUND_NOT_LIVE;
    size_t partials = h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS), aborts = h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT);
    h_deliver(&h, (size_t)k, 0);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == partials);
    const h_sent_t *a = h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, aborts);
    CHECK(a && gz_sign_decode(a->b, a->len, &m) && m.reason == gz_sign_reason(GZ_SIGN_WHY_OTHER_TREE, 0));
    CHECK(r->state != GZ_SIGN_ROUND_ACTIVE && !r->ever_partial);
    h_free(&h);
}

static void test_c7_at_signing(void)
{
    c7_at_signing(0);
    c7_at_signing(1);   /* the same tree, its creation ended funded, not live meanwhile: refused the same way */
}

/* MEMBER_REPORTS_FUNDING, MEMBER_REPORTS, REPORT_ONCE: a member's lobby hears of each round once:
 * Funding (released) when its ack is saved; Retry (nothing released) when the round ends for it before
 * any partial signature; and never a second time for the same round. */
static void test_member_outcomes(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    for (uint32_t g = 1; g <= 3; g++)
        CHECK(h.builder.m_n_outcomes[g] == 1 && h.builder.m_outcomes[g][0] == GZ_SIGN_OUTCOME_FUNDING &&
              h.builder.m_released[g][0] == 1);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->reported);
    if (r) {
        gz_action_list_t list;
        emit_t em;
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        em.out = &list; em.st = GZ_OK; em.e = h.p[1].e;
        report(h.p[1].e, GZ_SIGN_OUTCOME_RETRY, r, 0, &em);          /* reported already: nothing more */
        CHECK(em.st == GZ_OK && h.builder.m_n_outcomes[1] == 1 && list.count == 0);
    }
    h_free(&h);

    /* member 1's nonce sets never come (what is sent to it is lost): its round ends at its deadline */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    CHECK(h.builder.m_n_outcomes[1] == 0);
    h.drop_to |= 1u << 1;
    h_ticks(&h, 40);
    r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ABORTED && !r->ever_partial);
    CHECK(h.builder.m_n_outcomes[1] == 1 && h.builder.m_outcomes[1][0] == GZ_SIGN_OUTCOME_RETRY && h.builder.m_released[1][0] == 0);
    h_free(&h);
}

/* IGNORE_UNACCEPTED: a proposal for a check the member's lobby did not accept (its builder answers
 * GZ_SIGN_BUILD_IGNORE) is ignored: counted, no answer at all (no abort a hostile host could collect,
 * 13, A8), no round, and the keys taken for it given back. */
static void test_ignore_unaccepted(void)
{
    harness_t h;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h.builder.refuse = GZ_SIGN_BUILD_IGNORE;          /* the member's builder, from here on */
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k >= 0) {
        gz_sign_t *e = h.p[1].e;
        uint64_t ign = e->counters[GZ_SIGN_COUNT_IGNORED], rej = e->counters[GZ_SIGN_COUNT_REJECTED];
        size_t sent = h.n_sent;
        h_deliver(&h, (size_t)k, 0);
        CHECK(e->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1 && e->counters[GZ_SIGN_COUNT_REJECTED] == rej);
        CHECK(h.n_sent == sent && h_newest(&h, 1) == NULL && e->keys_held == KEYS_NONE);
    }
    h.builder.refuse = 0;
    h_free(&h);
}

/* A signed round message without record `type`, signed again by party g (one-byte record types, lengths
 * as w_pad writes them). Returns the new length, 0 if the message does not parse that way. */
static size_t strip_record(const uint8_t *in, size_t len, uint8_t type, uint32_t g, uint8_t *out)
{
    size_t at = GZ_RMSG_HEADER, n = GZ_RMSG_HEADER;
    memcpy(out, in, GZ_RMSG_HEADER);
    while (at < len) {
        size_t start = at, rl;
        uint8_t t = in[at++];
        if (t >= 253 || at >= len) return 0;
        if (in[at] < 253) rl = in[at++];
        else if (in[at] == 0xfd && at + 2 < len) { rl = (size_t)in[at + 1] << 8 | in[at + 2]; at += 3; }
        else return 0;
        if (at + rl > len) return 0;
        at += rl;
        if (t != type) { memcpy(out + n, in + start, at - start); n += at - start; }
    }
    w_resign(out, n, g);
    return n;
}

/* ATTEMPT_REQUIRED: a proposal without record 7 (the attempt), signed by its host, is refused as an
 * invalid round (messages.md 7.2): no round, no nonces. */
static void test_attempt_required(void)
{
    harness_t h;
    static uint8_t b[GZ_SIGN_MAX_PROPOSAL];
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    if (k >= 0) {
        size_t len = strip_record(h.q[k].b, h.q[k].len, 7, 0, b), sent;
        gz_sign_msg_t m;
        CHECK(len > 0 && len < h.q[k].len);
        h_drop_msg(&h, (size_t)k);
        sent = h.n_sent;
        CHECK(h_inject(&h, 0, 1, b, len) == GZ_OK && !h.p[1].e->failed);
        CHECK(h.n_sent == sent + 1 && gz_sign_decode(h.sent[sent].b, h.sent[sent].len, &m) && m.kind == GZ_SIGN_MSG_ABORT &&
              m.reason == gz_sign_reason(GZ_SIGN_WHY_INVALID_ROUND, 0));
        CHECK(h_newest(&h, 1) == NULL && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 0);
    }
    h_free(&h);
}

/* KEYS_STILL_ROUNDS: keys taken again for a round must still be the round's own. Member 1's key hook
 * gives another factory key once its nonces have left (the contribution key, and so its links, stay);
 * when the nonce sets arrive it signs nothing with it: the round fails NOT_MY_KEY and no key stays held. */
static void keys_still_rounds(int contribution)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && h.p[1].e->keys_held == KEYS_NONE);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    CHECK(k >= 0);
    /* member 1's hook now gives another factory key, or another contribution key */
    if (contribution) h.builder.other_contribution = 1u << 1;
    else h.builder.other_factory = 1u << 1;
    if (k >= 0 && r) {
        uint64_t made = h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE];
        h_deliver(&h, (size_t)k, 0);
        CHECK(r->state == GZ_SIGN_ROUND_ABORTED && r->why == GZ_SIGN_WHY_NOT_MY_KEY);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == made && h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 0);
        CHECK(h.p[1].e->keys_held == KEYS_NONE);
    }
    if (r && r->why != GZ_SIGN_WHY_NOT_MY_KEY) printf("  keys_still_rounds: round state %d, why %d\n", (int)r->state, (int)r->why);
    h.builder.other_factory = h.builder.other_contribution = 0;
    h_free(&h);
}

static void test_keys_still_rounds(void)
{
    keys_still_rounds(0);   /* the factory key */
    keys_still_rounds(1);   /* the contribution key */
}

/* Review B of #115: a message of a round signed with a key taken for it alone (sign_digest) is signed only by
 * the round's own contribution key. Member 1's key hook gives another contribution key (as after a restore,
 * a new seat's): its abort for the round is not built (no signature, nothing to send), so the old seat and
 * the new are never linked; with its own key back, it is. */
static void test_sign_digest_own_key(void)
{
    harness_t h;
    static uint8_t buf[4096];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && e->keys_held == KEYS_NONE);
    if (r) {
        h.builder.other_contribution = 1u << 1;
        CHECK(build_abort(e, r, r->id, r->def.outer_digest, 4, -1, 0, r->def.purpose, buf, sizeof buf) == 0 && e->keys_held == KEYS_NONE);
        h.builder.other_contribution = 0;
        CHECK(build_abort(e, r, r->id, r->def.outer_digest, 4, -1, 0, r->def.purpose, buf, sizeof buf) > 0 && e->keys_held == KEYS_NONE);
    }
    h.builder.other_contribution = 0;
    h_free(&h);
}

/* A signer port for test_sign_env_zeroes_refused: its sign_msg writes 0x5A bytes, then answers `wb_port_answer`. */
static int wb_port_answer;
static int wb_port_sign(void *ctx, const uint8_t scope[32], uint16_t kind, const uint8_t *records, size_t len,
                        uint8_t sig[64])
{
    (void)ctx; (void)scope; (void)kind; (void)records; (void)len;
    memset(sig, 0x5a, 64);
    return wb_port_answer;
}

static int wb_all(const uint8_t *p, size_t n, uint8_t v)
{
    for (size_t i = 0; i < n; i++)
        if (p[i] != v) return 0;
    return 1;
}

/* The premise of the HOST_PROPOSE_SIGNED triage (tools/signing-mutants.d/harmless.txt; review A of #383, M1): every
 * way sign_env returns 0 leaves the signature all zero, whatever the buffer held before and whatever the signer
 * port wrote into it. The rule's removal is unobservable only because a zero BIP 340 signature never verifies, so
 * that load_round's read-back refuses on the rule's own branch. A failing path that left bytes in `sig` (a port's
 * valid signature written before its refusal) would make the mutant observable while its triage stayed; this test
 * then fails, and the triage must be argued again. Each path, with `sig` filled with 0xA5 first:
 *   no key           the key hook gives none: take_keys fails
 *   wrong key        the key held is not the round's own: sign_digest's check (KEYS_SAME_CONTRIBUTION_SIGN)
 *   sign fails       secp256k1_schnorrsig_sign32 refuses: an invalid keypair held
 *   port refuses     the port's sign_msg writes a signature, then answers 0
 *   port, wrong key  the port's key is not the round's own: sign_msg is not asked (PORT_SAME_CONTRIBUTION)
 * and, as controls, the key hook's signature (which verifies) and the port's bytes when it agrees, so that the
 * zeros above are the engine's own doing. */
static void test_sign_env_zeroes_refused(void)
{
    harness_t h;
    static const uint8_t recs[] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t sig[64], d[32], other[33], own[33];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && e->keys_held == KEYS_NONE && !e->keys_port);
    if (r) {
        const uint8_t *scope = r->def.outer_digest;
        uint8_t purpose = r->def.purpose;
        /* control: the key hook's own signature, which verifies under the round's own key */
        memset(sig, 0xa5, 64);
        CHECK(take_keys(e, scope, NULL, 0, purpose));
        memcpy(own, e->work_ckey, 33);
        drop_keys(e);
        CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 1, own, purpose) == 1);
        gz_rmsg_hash(GZ_SIGN_MSG_ABORT, scope, recs, sizeof recs, d);
        CHECK(verify33(e, own, d, sig) && e->keys_held == KEYS_NONE);
        /* no key */
        h.builder.no_keys = 1u << 1;
        memset(sig, 0xa5, 64);
        CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 1, NULL, purpose) == 0);
        CHECK(wb_all(sig, 64, 0) && e->keys_held == KEYS_NONE);
        h.builder.no_keys = 0;
        /* wrong key: held by the operation (as host_begin holds them), not the round's own */
        memcpy(other, own, 33); other[7] ^= 1;
        CHECK(take_keys(e, scope, NULL, 0, purpose));
        memset(sig, 0xa5, 64);
        CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 1, other, purpose) == 0);
        CHECK(wb_all(sig, 64, 0));
        /* sign fails: the keypair held is not a keypair (the library's illegal-argument callback fires once or
         * more for it; that count is put back after) */
        {
            int illegal = g_illegal;
            memset(&e->work_ckp, 0, sizeof e->work_ckp);
            memset(sig, 0xa5, 64);
            CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 1, NULL, purpose) == 0);
            CHECK(wb_all(sig, 64, 0) && g_illegal > illegal);
            g_illegal = illegal;
        }
        drop_keys(e);
        /* the signer port: held as take_keys holds a port's keys (public keys only), its sign_msg a stand-in */
        {
            gz_sign_signer_t saved = e->cfg.signer;
            e->cfg.signer.sign_msg = wb_port_sign;
            e->keys_held = KEYS_CONTRIBUTION; e->keys_port = 1; memcpy(e->work_ckey, own, 33);
            wb_port_answer = 1;                                    /* control: its bytes pass when it agrees */
            memset(sig, 0xa5, 64);
            CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 0, own, purpose) == 1 && wb_all(sig, 64, 0x5a));
            wb_port_answer = 0;                                    /* port refuses, after writing */
            memset(sig, 0xa5, 64);
            CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 0, NULL, purpose) == 0 && wb_all(sig, 64, 0));
            wb_port_answer = 1;                                    /* port, wrong key: never asked */
            memset(sig, 0xa5, 64);
            CHECK(sign_env(e, scope, GZ_SIGN_MSG_ABORT, recs, sizeof recs, sig, 0, other, purpose) == 0 && wb_all(sig, 64, 0));
            drop_keys(e);
            e->cfg.signer = saved;
        }
    }
    h_free(&h);
}

/* The key-hook build's settled wipe (review A of #383, L1; test_port_settled_wipe is the port build's, where the
 * engine never holds a secret nonce). A member's round settled by gz_sign_resolve (Live, Abandoned, not live,
 * Dead) holds no secret nonce after the call: wipe_secrets runs wipe_nonces. No path of this build brings a round to
 * gz_sign_resolve still holding one (signing wipes them, test_wipe_after_sign; a failing round wipes them,
 * wipe_failed), so the secret is put in its slot here, as a round would hold it between its nonces and its
 * partial: only this way can the settle's own wipe be seen. RULE:WIPE_ON_ABORT RULE:PORT_WIPE_MADE */
static void test_settled_wipe_key_hook(void)
{
    static const uint8_t ends[] = {GZ_SIGN_END_LIVE, GZ_SIGN_END_ABANDONED, GZ_SIGN_END_NOT_LIVE, GZ_SIGN_END_DEAD};
    static const int states[] = {GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_NOT_LIVE, GZ_SIGN_ROUND_DEAD};
    for (size_t k = 0; k < sizeof ends; k++) {
        harness_t h;
        gz_action_list_t list;
        uint8_t id[32];
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        gz_sign_round_t *m = (gz_sign_round_t *)h_newest(&h, 1);
        CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && !m->sg_handle);
        if (!m) { h_free(&h); continue; }
        CHECK(wb_all((const uint8_t *)m->secnonce, sizeof m->secnonce, 0));    /* signing wiped them already */
        memset(m->secnonce, 0x3c, sizeof m->secnonce);                        /* a secret held, as before a partial */
        for (size_t i = 0; i < GZ_SIGN_MAX_ITEMS; i++) m->secnonce_serial[i] = 7 + i;
        m->sg_partial = 1;
        memcpy(id, m->id, 32);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, id, ends[k], &list) == GZ_OK);
        h_apply(&h, 1, &list);
        m = (gz_sign_round_t *)h_find(&h, 1, id);
        CHECK(m && (int)m->state == states[k]);
        CHECK(m && wb_all((const uint8_t *)m->secnonce, sizeof m->secnonce, 0) &&
              wb_all((const uint8_t *)m->secnonce_serial, sizeof m->secnonce_serial, 0));        /* RULE:WIPE_ON_ABORT */
        CHECK(m && m->sg_partial == 0);                                                          /* RULE:PORT_WIPE_MADE */
        h_free(&h);
    }
}

/* SUPERSEDE_OWN_CHECK: a proposal supersedes only an older attempt of its own check in its own lobby;
 * the same attempt, a later one, another check or another lobby runs on. */
static void test_older_attempt(void)
{
    harness_t h;
    static gz_sign_round_t a, b;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r0 = h_newest(&h, 1);
    CHECK(r0 != NULL);
    if (r0) {
        a = *r0; b = *r0;
        b.id[0] ^= 1;
        a.attempt = 2; b.attempt = 3;
        CHECK(older_attempt(&a, &b) == 1 && older_attempt(&b, &a) == 0);
        b.attempt = 2;
        CHECK(older_attempt(&a, &b) == 0 && older_attempt(&b, &a) == 0);
        b.attempt = 3; b.check_id[0] ^= 1;
        CHECK(older_attempt(&a, &b) == 0);
        b.check_id[0] ^= 1; b.def.outer_digest[0] ^= 1;
        CHECK(older_attempt(&a, &b) == 0);
    }
    h_free(&h);
}

/* EXPOSURE_PER_ROUND: two rounds of one tree on one outpoint each have their exposure entry (each is
 * resolved on its own); a round's own exposure again is the same entry. */
static void test_exposure_per_round(void)
{
    harness_t h;
    uint8_t txid[32], dig[32], a[32], b[32];
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(txid, 0x11, 32); memset(dig, 0x22, 32); memset(a, 0xa1, 32); memset(b, 0xb2, 32);
    size_t n0 = e->n_exposures;
    CHECK(add_exposure(e, txid, 3, dig, a, NULL, 0, GZ_SIGN_PURPOSE_CREATION) && e->n_exposures == n0 + 1);
    CHECK(add_exposure(e, txid, 3, dig, a, NULL, 0, GZ_SIGN_PURPOSE_CREATION) && e->n_exposures == n0 + 1);
    CHECK(add_exposure(e, txid, 3, dig, b, NULL, 0, GZ_SIGN_PURPOSE_CREATION) && e->n_exposures == n0 + 2);
    CHECK(!memcmp(e->exposed[n0].round_id, a, 32) && !memcmp(e->exposed[n0 + 1].round_id, b, 32));
    h_free(&h);
}

/* EXCUSE_ONLY_RELEASED: a member's reason-6 abort (another round of the outpoint) is excused only if a
 * round on that outpoint may have released partial signatures; one that never did excuses nothing. */
static void test_excuse_only_released(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    gz_sign_t *e = h.p[0].e;
    gz_sign_round_t *r = round_of(&h, 0);
    int fs = -1;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS && r && fs < 0; i++) if (e->rounds[i].state == GZ_SIGN_ROUND_FREE) fs = i;
    CHECK(r && fs >= 0);
    if (r && fs >= 0) {
        gz_sign_round_t *o = &e->rounds[fs];
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) CHECK(!e->kept[k].used);
        *o = *r;
        o->id[0] ^= 1; o->why = 0;
        for (int t = 0; t < o->def.n_tiers; t++) o->tier_state[t] = GZ_SIGN_TIER_NONCES;
        CHECK(SET_IS(abort_blame(e, r, 1, 6), 2u));
        o->tier_state[0] = GZ_SIGN_TIER_SIGNED;
        CHECK(SET_IS(abort_blame(e, r, 1, 6), 0));
        memset(o, 0, sizeof *o);
    }
    h_free(&h);
}

/* EARLY_NONCES: nonces for a later tier are early (kept) only from a member with no item in any tier from
 * the one under way up to theirs. A round of three tiers: the first item alone in tier 0, the items
 * without member 3 in tier 1, the rest in tier 2; tier 1 under way. */
/* ACK_WAITS_FOR_TIP (review B of PR 52, L4): a may_ack with nothing to judge from yet answers -1: the
 * member neither acks nor refuses (no Retry, the round still Active), and once it can judge, the host's
 * next round_complete is acked and the round completes. */
static void test_ack_waits_for_tip(void)
{
    harness_t h;
    h_init(&h, 1);
    h.builder.ack_wait = 1u << 1;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && !r->ack_refused && r->why == 0);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == 0 && h.builder.m_n_outcomes[1] == 0 && h.builder.may_ack_calls >= 1);
    h.builder.ack_wait = 0;
    h_ticks(&h, 8);                                                 /* the host's round_complete again */
    r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) >= 1);
    CHECK(h_newest(&h, 0) && h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE);
    CHECK(h.builder.m_n_outcomes[1] == 1 && h.builder.m_outcomes[1][0] == GZ_SIGN_OUTCOME_FUNDING);
    h_free(&h);
}

static void test_early_nonces(void)
{
    harness_t h;
    static gz_sign_round_t r;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_NONCES);
    const gz_sign_round_t *r0 = round_of(&h, 0);
    CHECK(r0 != NULL);
    if (r0) {
        uint8_t other = 0;
        r = *r0;
        r.def.n_tiers = 3;
        for (int i = 0; i < r.def.n_items; i++) r.def.items[i].tier = (uint8_t)(i == 0 ? 0 : pos_of(&r.def.items[i], 3) < 0 ? 1 : 2);
        r.tier = 1; r.tier_state[0] = GZ_SIGN_TIER_SIGNED; r.tier_state[1] = GZ_SIGN_TIER_NONCES;
        CHECK(count_items(&r, 3, 1) == 0 && count_items(&r, 3, 2) > 0);
        for (uint8_t j = 1; j <= 3 && !other; j++) if (count_items(&r, j, 1) > 0) other = j;
        CHECK(other != 0);
        CHECK(early_nonces(&r, 3, 2) == 1);
        CHECK(early_nonces(&r, 3, 1) == 0);
        if (other) CHECK(early_nonces(&r, other, 2) == 0);
        r.tier_state[1] = GZ_SIGN_TIER_NONE;
        CHECK(early_nonces(&r, 3, 2) == 0);
    }
    h_free(&h);
}

/* PARTIALS_OUT_HELD, PARTIALS_OUT_FAIL_CLOSED (Slice 1 blocker C1): the partials-out fact. A round of the
 * scope that sent a partial signature, while Active, Unfinished or Complete; not once resolved, not before
 * any was sent, not for another scope. An exposure whose round left memory unresolved: every scope (its
 * scope is not kept); resolved: none. */
static void test_partials_out(void)
{
    harness_t h;
    static const uint8_t open_states[] = {GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_COMPLETE};
    static const uint8_t ended[] = {GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_DEAD, GZ_SIGN_ROUND_ABANDONED};
    uint8_t scope[32], other[32];
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = &e->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    memset(scope, 0x31, 32); memset(other, 0x32, 32);
    CHECK(gz_sign_partials_out(e, scope) == 0 && gz_sign_partials_out(NULL, scope) == 0 && gz_sign_partials_out(e, NULL) == 0);
    memset(r, 0, sizeof *r);
    memcpy(r->def.outer_digest, scope, 32);
    for (size_t k = 0; k < sizeof open_states; k++) {
        r->state = open_states[k];
        r->ever_partial = 1;
        CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_THIS && gz_sign_partials_out(e, other) == GZ_SIGN_OUT_NONE);
        r->ever_partial = 0;
        CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_NONE);
    }
    r->ever_partial = 1;
    for (size_t k = 0; k < sizeof ended; k++) { r->state = ended[k]; CHECK(gz_sign_partials_out(e, scope) == 0); }
    memset(r, 0, sizeof *r);
    size_t n0 = e->n_exposures;
    CHECK(n0 < GZ_SIGN_MAX_EXPOSURES);
    if (n0 < GZ_SIGN_MAX_EXPOSURES) {
        memset(&e->exposed[n0], 0, sizeof e->exposed[n0]);
        e->n_exposures = n0 + 1;
        e->exposed[n0].state = GZ_SIGN_ROUND_FREE;                   /* held in a slot: the round's own test */
        CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_NONE);
        for (size_t k = 0; k < sizeof open_states; k++) {
            if (open_states[k] == GZ_SIGN_ROUND_ACTIVE) continue;     /* a round leaving memory Active is Unfinished */
            e->exposed[n0].state = open_states[k];
            /* its lobby not known: fail closed, for every lobby, with its own answer */
            e->exposed[n0].has_scope = 0;
            CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_UNKNOWN && gz_sign_partials_out(e, other) == GZ_SIGN_OUT_UNKNOWN);
            /* its lobby known (the saved scope): that lobby only */
            e->exposed[n0].has_scope = 1;
            memcpy(e->exposed[n0].scope, scope, 32);
            CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_THIS && gz_sign_partials_out(e, other) == GZ_SIGN_OUT_NONE);
        }
        for (size_t k = 0; k < sizeof ended; k++) {
            e->exposed[n0].state = ended[k];
            e->exposed[n0].has_scope = 0;
            CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_NONE);
        }
        memset(&e->exposed[n0], 0, sizeof e->exposed[n0]);
        e->n_exposures = n0;
    }
    h_free(&h);
}

/* The fail-closed case of gz_sign_partials_out clears: an exposure whose round left memory Unfinished is
 * Abandoned at the unfinished deadline (RULE:EVICTED_ABANDONED, saved as round_ended), and then counts
 * for no lobby. (One that left memory Complete is cleared only by gz_sign_resolve, from the funding
 * engine's Live or Dead: P4.6.) */
static void test_partials_out_clears(void)
{
    harness_t h;
    uint8_t scope[32];
    h_init(&h, 1);
    gz_sign_t *e = h.p[1].e;
    memset(scope, 0x33, 32);
    e->cfg.unfinished_ticks = 3;
    size_t n0 = e->n_exposures;
    CHECK(n0 < GZ_SIGN_MAX_EXPOSURES);
    if (n0 < GZ_SIGN_MAX_EXPOSURES) {
        memset(&e->exposures[n0], 0, sizeof e->exposures[n0]);
        memset(&e->exposed[n0], 0, sizeof e->exposed[n0]);
        e->exposed[n0].round_id[0] = 0xc3;
        e->exposed[n0].state = GZ_SIGN_ROUND_UNFINISHED;
        e->exposed[n0].has_scope = 1;
        memcpy(e->exposed[n0].scope, scope, 32);
        e->n_exposures = n0 + 1;
        size_t recs = h.p[1].n_recs;
        CHECK(gz_sign_partials_out(e, scope) == 1);
        h_tick(&h, 1);
        h_tick(&h, 1);
        CHECK(gz_sign_partials_out(e, scope) == 1);                 /* before the deadline: still out */
        h_tick(&h, 1);
        CHECK(e->exposed[n0].state == GZ_SIGN_ROUND_ABANDONED && gz_sign_partials_out(e, scope) == 0);
        CHECK(h.p[1].n_recs > recs && h.p[1].recs[h.p[1].n_recs - 1].type == GZ_SIGN_REC_ROUND_ENDED);   /* saved */
    }
    h_free(&h);
}

/* Review A of PR 81, M1: the unfinished deadline counts from the time the exposure record was saved, on the
 * keep clock, so a start does not begin it again. Member 1's partial signatures are out, its round goes
 * Unfinished at the step deadline, and the member restarts 50 minutes later: the round is still out then, and
 * Abandoned (the lobby leavable) at 60 minutes, not 110. */
static void test_unfinished_deadline_across_restart(void)
{
    harness_t h;
    const uint64_t t0 = 1700000000000ull, minute = 60000ull;
    uint8_t scope[32];
    g_h_now = t0;
    h_init(&h, 3);
    h.unfinished_ticks = 3600000;                                  /* an hour of 1 ms ticks */
    for (uint32_t g = 0; g < h.n; g++) h.p[g].e->cfg.unfinished_ticks = h.unfinished_ticks;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    deliver_until_sent(&h, 1, GZ_SIGN_MSG_PARTIALS);
    gz_sign_round_t *r = round_of(&h, 1);
    CHECK(r && r->ever_partial);
    if (!r) { h_free(&h); g_h_now = 0; return; }
    memcpy(scope, r->def.outer_digest, 32);
    h.drop_to |= 1u << 1;                                            /* the results never reach it */
    for (uint32_t k = 0; k <= h.deadline_ticks + 2; k++) h_tick(&h, 1);
    r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_UNFINISHED && gz_sign_partials_out(h.p[1].e, scope) == GZ_SIGN_OUT_THIS);
    g_h_now = t0 + 50 * minute;
    CHECK(h_restart(&h, 1) == GZ_OK);
    h_tick(&h, 1);
    CHECK(gz_sign_partials_out(h.p[1].e, scope) == GZ_SIGN_OUT_THIS);     /* 50 minutes: still out */
    g_h_now = t0 + 60 * minute + 1000;
    for (uint32_t k = 0; k <= h.deadline_ticks + 2; k++) h_tick(&h, 1);   /* (Active again at the start: its step first) */
    r = round_of(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_ABANDONED && gz_sign_partials_out(h.p[1].e, scope) == GZ_SIGN_OUT_NONE);
    CHECK(h.errors == 0);
    h_free(&h);
    g_h_now = 0;
}

/* Review A of PR 81: a round this start does not hold (here its builder no longer rebuilds it, as for an
 * earlier epoch's) whose ack was saved comes back Complete, not Unfinished: the host may fund it, so it is
 * never Abandoned at the unfinished deadline and its lobby stays unleavable. */
static void test_unheld_complete_stays_complete(void)
{
    harness_t h;
    uint8_t id[32], scope[32];
    h_init(&h, 1);
    h.builder.tip = 1000;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    if (!r) { h_free(&h); return; }
    memcpy(id, r->id, 32); memcpy(scope, r->def.outer_digest, 32);
    h.unfinished_ticks = 3;
    h.builder.refuse_replay = 1;
    CHECK(h_restart(&h, 1) == GZ_OK);
    gz_sign_t *e = h.p[1].e;
    gz_sign_exposed_t *x = evicted(e, id);
    CHECK(h_find(&h, 1, id) == NULL && x != NULL);
    if (x) {
        CHECK(x->state == GZ_SIGN_ROUND_COMPLETE && x->ack_tip == 1000 && x->has_scope && !memcmp(x->scope, scope, 32));
        for (int k = 0; k < 6; k++) h_tick(&h, 1);
        CHECK(x->state == GZ_SIGN_ROUND_COMPLETE && gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_THIS);
    }
    h.builder.refuse_replay = 0;
    h_free(&h);
}

static void tip_to(harness_t *h, uint32_t g, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = height;
    h_event(h, g, &ev);
}

/* Through the real flow (review B of PR 81, B-4; review A, S1): a member acks a round, and GZ_SIGN_MAX_ROUNDS
 * newer rounds push it out of memory Complete. Its exposure entry knows its lobby: that lobby's leave is
 * refused, another lobby's is not. Then C11's funding deadline (B-1): a host that never funds keeps it until
 * a tip reaches the ack tip plus funding_deadline_blocks, no longer; every Complete round, held or not, is
 * Abandoned and saved so, and after a restart the lobby can be left. */
static void test_partials_out_real_flow(void)
{
    harness_t h;
    uint8_t first[32], scope[32], other[32];
    memset(other, 0x7d, 32);
    h_init(&h, 1);
    h.builder.tip = 1000;
    gz_sign_t *e = h.p[1].e;
    e->cfg.funding_deadline_blocks = 36;
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    if (!r) { h_free(&h); return; }
    memcpy(first, r->id, 32); memcpy(scope, r->def.outer_digest, 32);
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        h_flush(&h, 100000);
    }
    gz_sign_exposed_t *x = evicted(e, first);
    CHECK(h_find(&h, 1, first) == NULL && x != NULL);
    if (x) CHECK(x->state == GZ_SIGN_ROUND_COMPLETE && x->has_scope && !memcmp(x->scope, scope, 32) && x->ack_tip == 1000);
    CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_THIS && gz_sign_partials_out(e, other) == GZ_SIGN_OUT_NONE);
    tip_to(&h, 1, 1035);
    tip_to(&h, 1, 1036);                                             /* at the deadline: not yet (C11: past it, B-6) */
    CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_THIS && (!x || x->state == GZ_SIGN_ROUND_COMPLETE));
    {
        int abandoned = 0;
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) abandoned += e->rounds[i].state == GZ_SIGN_ROUND_ABANDONED;
        CHECK(abandoned == 0);                                       /* none of the held ones either */
    }
    for (int k = 0; k < 4; k++) tip_to(&h, 1, 1037 + (uint32_t)k);    /* past it: a few each step */
    if (x) CHECK(x->state == GZ_SIGN_ROUND_ABANDONED);
    CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_NONE);
    CHECK(h_restart(&h, 1) == GZ_OK);                                /* saved: it stays so */
    e = h.p[1].e;
    CHECK(gz_sign_partials_out(e, scope) == GZ_SIGN_OUT_NONE);
    CHECK(h.errors == 0);
    h_free(&h);
}

/* The evicted path through the real flow (review B of PR 81, B-4): a member acks a round of lobby A, then
 * GZ_SIGN_MAX_ROUNDS newer rounds of lobby B push it out of memory Complete. No round of A is held then, so
 * its exposure entry alone, which knows its lobby, answers for A: A's leave is refused, B's too (its own
 * rounds), a third lobby's is not. Past the funding deadline, both end. */
static void test_partials_out_two_lobbies(void)
{
    harness_t h;
    uint8_t first[32], a_scope[32], b_scope[32], other[32];
    memset(other, 0x7d, 32);
    h_init(&h, 1);
    h.builder.tip = 1000;
    gz_sign_t *e = h.p[1].e;
    e->cfg.funding_deadline_blocks = 36;
    g_w_lobby = 1;                                                   /* lobby A */
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    if (!r) { g_w_lobby = 0; h_free(&h); return; }
    memcpy(first, r->id, 32); memcpy(a_scope, r->def.outer_digest, 32);
    g_w_lobby = 0;                                                   /* lobby B */
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        h_flush(&h, 100000);
    }
    r = h_newest(&h, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    if (r) memcpy(b_scope, r->def.outer_digest, 32); else memset(b_scope, 0, 32);
    CHECK(memcmp(a_scope, b_scope, 32) != 0);
    int a_held = 0;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        a_held += e->rounds[i].state != GZ_SIGN_ROUND_FREE && !memcmp(e->rounds[i].def.outer_digest, a_scope, 32);
    gz_sign_exposed_t *x = evicted(e, first);
    CHECK(a_held == 0 && h_find(&h, 1, first) == NULL && x != NULL);
    if (x) CHECK(x->state == GZ_SIGN_ROUND_COMPLETE && x->has_scope && !memcmp(x->scope, a_scope, 32));
    CHECK(gz_sign_partials_out(e, a_scope) == GZ_SIGN_OUT_THIS);       /* the evicted entry alone */
    CHECK(gz_sign_partials_out(e, b_scope) == GZ_SIGN_OUT_THIS && gz_sign_partials_out(e, other) == GZ_SIGN_OUT_NONE);
    for (int k = 0; k < 4; k++) tip_to(&h, 1, 1037 + (uint32_t)k);    /* past the deadline */
    CHECK(gz_sign_partials_out(e, a_scope) == GZ_SIGN_OUT_NONE && gz_sign_partials_out(e, b_scope) == GZ_SIGN_OUT_NONE);
    CHECK(h.errors == 0);
    h_free(&h);
}

/* MEM (SIGNING-64.md 8.1, 7.3), the engine's part: the ceilings of piece 3 and the memory they cost, against
 * the sizes measured for it (gcc 13, x86-64), so that a dense table, or a bound that grows unnoticed, fails
 * here. The engine was 11,598,784 bytes at P = 65 and I = 64 in dense tables, and would be 72.6 MB at I = 512
 * (2.2); with the slot pool it was 16,909,864 (16,896 of it check_def's per-item txid cache), one round
 * 1,144,272. With the transaction pool (D-s2b-3-1: 259,728 bytes a definition in place of 512 x 720) it is
 * 15,822,968, one round 1,035,368, one definition 346,264. */
#define MEM_SIGN_MAX  15830000u
#define MEM_ROUND_MAX 1040000u
#define MEM_DEF_MAX   350000u
#include "wb_survivors.h"
#include "wb_survivors_review.h"
#include "wb_safety.h"
#include "wb_survivors_nights.h"

static void test_mem(void)
{
    printf("  gz_sign_t %zu, gz_sign_round_t %zu, gz_sign_def_t %zu, gz_sign_kept_t %zu\n", sizeof(gz_sign_t),
           sizeof(gz_sign_round_t), sizeof(gz_sign_def_t), sizeof(gz_sign_kept_t));
    CHECK(GZ_SIGN_MAX_MEMBERS == 64 && GZ_SIGN_MAX_PARTICIPANTS == 65 && GZ_SIGN_MAX_ITEMS == 512 && GZ_SIGN_MAX_SLOTS == 2048 &&
          GZ_SIGN_MAX_OWN_ITEMS == 32 && GZ_SIGN_MAX_TREE == 191);
    CHECK(sizeof(gz_sign_t) <= MEM_SIGN_MAX && sizeof(gz_sign_round_t) <= MEM_ROUND_MAX && sizeof(gz_sign_def_t) <= MEM_DEF_MAX);
    CHECK(GZ_SIGN_MAX_TX == 2861 && GZ_SIGN_MAX_TX_BYTES == 259728);   /* D-s2b-3-1: 66 + 43 P, and the pool's formula at N = 64 */
    /* the pool, not a dense table: a round is below the dense table's nonces, nonce signatures and partial
     * signatures alone (162 bytes per item and signer) */
    CHECK(sizeof(gz_sign_round_t) < (size_t)GZ_SIGN_MAX_ITEMS * GZ_SIGN_MAX_SIGNERS * 162u);
    /* the bounds of 7.4 and 7.6 at the ceilings, to the byte */
    CHECK(GZ_SIGN_MAX_NONCES_MSG == 4390 && GZ_SIGN_MAX_LIST68_MSG == 2345 && GZ_SIGN_MAX_MSG == 270694 && GZ_SIGN_MAX_PROPOSAL == 22729);
    CHECK(GZ_SIGN_REC_STARTED_MAX == 2169 && GZ_SIGN_REC_SIGNED_MAX == 37206 && GZ_SIGN_WORK_RECORDS == GZ_SIGN_REC_SIGNED_MAX);
}

/* Sections: "survivors" (the checks of the surviving mutants, wb_survivors*.h), "main" (the rest); none: both,
 * the survivors first (seconds, so that a mutant they kill, under a sanitizer too, stops early). Each is its own
 * ctest entry, so that no one entry nears its time limit. */
static void test_wb_main(void);
int main(int argc, char **argv)
{
    int surv = argc < 2 || strcmp(argv[1], "survivors") == 0, safe = argc < 2 || strcmp(argv[1], "safety") == 0,
        rest = argc < 2 || strcmp(argv[1], "main") == 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!surv && !safe && !rest) { fprintf(stderr, "usage: %s [survivors|safety|main]\n", argv[0]); return 2; }
    if (surv) { test_wb_survivors_nights(); test_wb_survivors(); test_wb_survivors_review(); }
    if (safe) test_wb_safety();
    if (rest) test_wb_main();
    printf("  illegal-argument callbacks: %d\n", g_illegal);
    CHECK(g_illegal == 0);
    if (g_ctx) secp256k1_context_destroy(g_ctx);
    return check_done();
}

static void test_wb_main(void)
{
    test_mem();
    test_masks();
    test_one_nonce();
    test_one_partial();
    test_no_unset_slot();
    test_host_verify_final();
    test_wipe_after_sign();
    test_definition_lines();
    test_items_ceiling();
    test_tx_pool();
    test_own_items_each();
    test_nospace_exposure();
    test_short_lists();
    test_evicted_unresolved();
    test_kept_round();
    test_not_live();
    test_c7_at_ack();
    test_exposure_room();
    test_padded_ack();
    test_padded_proposal();
    test_record_bounds();
    test_exposure_over_own();
    test_restart_after_padding();
    test_unfinished_across_restart();
    test_replay_filter_hit();
    test_start_begins_next_tier();
    test_failed_engine_holds_no_secret();
    test_resolve_errors();
    test_c10_active_with_partials();
    test_exposures_recover();
    test_nonce_inputs_wiped();
    test_all_nonces_other_tier();
    test_decode_first();
    test_revived_round_across_restart();
    test_c7_at_signing();
    test_member_outcomes();
    test_ignore_unaccepted();
    test_attempt_required();
    test_keys_still_rounds();
    test_sign_digest_own_key();
    test_sign_env_zeroes_refused();
    test_settled_wipe_key_hook();
    test_older_attempt();
    test_exposure_per_round();
    test_excuse_only_released();
    test_early_nonces();
    test_ack_waits_for_tip();
    test_partials_out();
    test_partials_out_clears();
    test_unfinished_deadline_across_restart();
    test_unheld_complete_stays_complete();
    test_partials_out_real_flow();
    test_partials_out_two_lobbies();
}

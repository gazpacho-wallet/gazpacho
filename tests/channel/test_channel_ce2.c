/* CE-2, the ladder signed at release and the rung message (docs/MILESTONE-PLAN.md
 * 4, G2; COVER-1.0.md 0W.6; the release-gates spec pass #376, channel.md
 * RG-11 step 2 and messages.md 14.12), in the channel engine and the
 * two-party simulator (sim_channel.h):
 * - claim_rung_sigs (1062): its records, and what reading refuses;
 * - the member's check of the host's signatures against its own rungs, and
 *   the engine's reading (gz_che_rung_sigs): accepted, ignored (stale, not
 *   its turn, the same again) or refused (wrong amount, wrong outpoint,
 *   wrong key, replayed from another payment, count off, uncovered, other
 *   bytes, the host's engine), with nothing changed;
 * - a covered release: without the host's signatures for n it waits, and a
 *   kept message that no longer matches is refused, before the signer is
 *   asked and with nothing saved or sent; with them, the ladder and the
 *   host's signatures leave in the release batch, before the fulfil;
 * - a crash at each action of a covered release;
 * - CS-20 (a fee update crossing the release) and CS-21 (reconnects at each
 *   point of CLAIM-SAFETY 6.7's table): no host commitment after n carries
 *   the payment, and the fulfil goes before any commitment_signed.
 * Amounts are asserted to the satoshi. The host's signatures are made with a
 * test key under signer/ (gazpacho_signer_exit_test_keys): no build signs
 * rungs for a host yet (D-ce2-2). */
#include "gazpacho/channel_engine.h"
#include "../check.h"
#include "sim_channel.h"
#include "exit_test_keys.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static gz_ch_rung_sigs_t kept;       /* the caller's storage for the host's 1062 (S.out.cover) */

static const uint8_t SK_COVER[32] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x01, 0x02, 0x03, 0x04,
                                     0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
                                     0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19};
static const uint8_t SK_OTHER[32] = {0x21, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x01, 0x02, 0x03, 0x04,
                                     0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
                                     0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19};
static uint8_t key_cover[32], key_other[32];

/* ---- the seat's cover terms, as a test sets them ---- */
static int cover_on;
static uint64_t covered_asked;
static int t_covered(void *c, uint64_t id, uint64_t amount, uint8_t key[32])
{
    (void)c;
    (void)id;
    (void)amount;
    covered_asked++;
    memcpy(key, key_cover, 32);   /* the key even when uncovered: only the answer may refuse */
    return cover_on ? 1 : 0;
}

/* ---- the member's signer, counted: nothing is signed before the checks ---- */
static uint32_t n_claims;
static int claims_counted(void *c, const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t secret[32],
                          gz_che_rung_t *out, uint32_t *count)
{
    n_claims++;
    return simp_claims(c, st, n, htlc, secret, out, count);
}

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0xce;
    gz_ch_sha256(pre, 32, h);
}

static int xonly_of(const uint8_t sk[32], uint32_t slot, uint8_t out[32])
{
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    return gzst_xk_factory(ctx, slot, sk, &pk) && secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &pk) &&
           secp256k1_xonly_pubkey_serialize(ctx, out, &x);
}

/* The simulator, covered or not, the signer counted, the caller's 1062 storage empty. */
static int start(int covered)
{
    if (!sim_init(&S, ctx, 1, 1) || !sim_open(&S)) return 0;
    S.member.e->cfg.covered = t_covered;
    S.member.e->cfg.signer.claims = claims_counted;
    S.member.cfg.covered = t_covered;   /* kept across a restart */
    S.member.cfg.signer.claims = claims_counted;
    cover_on = covered;
    memset(&kept, 0, sizeof kept);
    S.out.cover = &kept;
    n_claims = 0;
    return 1;
}

/* One payment of `amount` to the member, committed both ways. */
static int add_one(uint64_t amount, uint8_t pre[32], int k)
{
    uint8_t hs[32];
    hash_of(pre, hs, k);
    return sim_call_add(&S, &S.host, amount, hs, 700) == GZ_CHE_OK && sim_sync(&S) == 0;
}

/* The index of the host's payment of hash H(pre) in `st`. */
static uint32_t index_of(const gz_ch_state_t *st, const uint8_t pre[32])
{
    uint8_t h[32];
    uint32_t k;
    gz_ch_sha256(pre, 32, h);
    for (k = 0; k < st->n_htlcs; k++)
        if (memcmp(st->htlcs[k].payment_hash, h, 32) == 0) return k;
    return 0xffffffffu;
}

/* The host's 1062 for payment `id` (state index `k` of `st`) on commitment
 * `n`: one signature by `sk` per rung of the member's ladder built from `st`. */
static int make_sigs(const gz_ch_state_t *st, uint32_t k, uint64_t id, uint64_t n, const uint8_t sk[32],
                     gz_ch_rung_sigs_t *m)
{
    static gz_ch_commit_t c;
    static gz_ch_claim_rung_t r;
    uint32_t j, L = 0;
    memset(m, 0, sizeof *m);
    if (gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &c) != GZ_CH_OK) return 0;
    if (gz_ch_claim_rung(ctx, st, &c, k, S.w.payout, 34, 0, &r, &L) != GZ_CH_OK || L == 0 || L > GZ_CH_RUNG_SIGS_MAX)
        return 0;
    for (j = 0; j < L; j++)
        if (gz_ch_claim_rung(ctx, st, &c, k, S.w.payout, 34, j, &r, &L) != GZ_CH_OK ||
            !gzst_xk_sign_key(ctx, sk, NULL, 0, r.sighash, m->sig[j]))
            return 0;
    m->id = id;
    m->n = n;
    memcpy(m->txid, c.txid, 32);
    m->count = L;
    return 1;
}

/* The host's honest 1062 for the member's payment `id` (hash H(pre)) on its latest host commitment. */
static int honest(uint64_t id, const uint8_t pre[32], gz_ch_rung_sigs_t *m)
{
    const gz_ch_state_t *st = &S.member.e->p.other_state;
    return make_sigs(st, index_of(st, pre), id, S.member.e->p.other_n, SK_COVER, m);
}

static int same_persist(const gz_che_persist_t *a, const gz_che_persist_t *b) { return memcmp(a, b, sizeof *a) == 0; }

/* ---- 1. claim_rung_sigs: the records ---- */
static void ce2_codec(void)
{
    static gz_ch_rung_sigs_t m, d;
    static uint8_t b[4096], x[4096];
    size_t len = 0, xl;
    uint32_t i;
    memset(&m, 0, sizeof m);
    for (i = 0; i < 32; i++) m.channel_id[i] = (uint8_t)(0xa0 + i), m.txid[i] = (uint8_t)i;
    m.id = 0x0102030405060708ull;
    m.n = 9;
    m.count = 3;
    for (i = 0; i < 3 * 64; i++) m.sig[i / 64][i % 64] = (uint8_t)(i * 7);
    CHECK(gz_ch_rung_sigs_encode(&m, b, sizeof b, &len) == GZ_CH_OK);
    /* 2 (32), 4 (8), 6 (8), 8 (32), 10 (192: a one-byte length, below 0xfd) */
    CHECK(len == 2 + 32 + 2 + 8 + 2 + 8 + 2 + 32 + 2 + 192);
    CHECK(b[0] == 2 && b[1] == 32 && b[34] == 4 && b[35] == 8 && b[44] == 6 && b[54] == 8 && b[88] == 10 &&
          b[89] == 192);
    CHECK(gz_ch_rung_sigs_decode(b, len, &d) == GZ_CH_OK && d.id == m.id && d.n == 9 && d.count == 3 &&
          memcmp(d.channel_id, m.channel_id, 32) == 0 && memcmp(d.txid, m.txid, 32) == 0 &&
          memcmp(d.sig, m.sig, 3 * 64) == 0);
    /* an unknown odd record is skipped (11, after 10) */
    memcpy(x, b, len);
    x[len] = 11, x[len + 1] = 1, x[len + 2] = 0x5a;
    CHECK(gz_ch_rung_sigs_decode(x, len + 3, &d) == GZ_CH_OK && d.count == 3);
    /* an unknown even record is refused (12) */
    x[len] = 12;
    CHECK(gz_ch_rung_sigs_decode(x, len + 3, &d) == GZ_CH_E_ARG && d.count == 0);   /* Kills ce2-rs-even */
    /* out of order: record 10 first */
    memcpy(x, b + 88, len - 88);
    memcpy(x + len - 88, b, 88);
    CHECK(gz_ch_rung_sigs_decode(x, len, &d) == GZ_CH_E_ARG);   /* Kills ce2-rs-order */
    /* a record twice */
    memcpy(x, b, 34);
    memcpy(x + 34, b, len);
    CHECK(gz_ch_rung_sigs_decode(x, len + 34, &d) == GZ_CH_E_ARG);
    /* each record missing */
    {
        static const size_t at[5] = {0, 34, 44, 54, 88}, sz[5] = {34, 10, 10, 34, 194};
        int miss = 0;
        for (i = 0; i < 5; i++) {
            memcpy(x, b, at[i]);
            memcpy(x + at[i], b + at[i] + sz[i], len - at[i] - sz[i]);
            miss += gz_ch_rung_sigs_decode(x, len - sz[i], &d) == GZ_CH_E_ARG;
        }
        CHECK(miss == 5);   /* Kills ce2-rs-required */
    }
    /* a count off: 63 bytes of signatures, and none */
    memcpy(x, b, 88);
    x[88] = 10, x[89] = 63;
    memset(x + 90, 1, 63);
    CHECK(gz_ch_rung_sigs_decode(x, 90 + 63, &d) == GZ_CH_E_ARG);   /* Kills ce2-rs-whole */
    x[89] = 0;
    CHECK(gz_ch_rung_sigs_decode(x, 90, &d) == GZ_CH_E_ARG);
    /* 41 signatures: refused, and not encoded */
    xl = 88;
    x[xl++] = 10, x[xl++] = 0xfd, x[xl++] = (uint8_t)((41 * 64) >> 8), x[xl++] = (uint8_t)(41 * 64);
    memset(x + xl, 2, 41 * 64);
    CHECK(gz_ch_rung_sigs_decode(x, xl + 41 * 64, &d) == GZ_CH_E_ARG);   /* Kills ce2-rs-max */
    m.count = 41;
    CHECK(gz_ch_rung_sigs_encode(&m, b, sizeof b, &len) == GZ_CH_E_ARG && len == 0);
    m.count = 0;
    CHECK(gz_ch_rung_sigs_encode(&m, b, sizeof b, &len) == GZ_CH_E_ARG);
    /* 40 is the most */
    m.count = 40;
    CHECK(gz_ch_rung_sigs_encode(&m, b, sizeof b, &len) == GZ_CH_OK && gz_ch_rung_sigs_decode(b, len, &d) == GZ_CH_OK &&
          d.count == 40);
    /* a bigsize not minimal (the id's length 8 as 0xfd 0x00 0x08) */
    m.count = 1;
    CHECK(gz_ch_rung_sigs_encode(&m, b, sizeof b, &len) == GZ_CH_OK);
    memcpy(x, b, 35);
    x[35] = 0xfd, x[36] = 0, x[37] = 8;
    memcpy(x + 38, b + 36, len - 36);
    CHECK(gz_ch_rung_sigs_decode(x, len + 2, &d) == GZ_CH_E_ARG);
    /* cut short anywhere */
    {
        int cut = 0;
        for (i = 0; i < len; i++) cut += gz_ch_rung_sigs_decode(b, i, &d) == GZ_CH_E_ARG;
        CHECK(cut == (int)len);
    }
}

/* ---- 2. the engine's reading of the host's 1062 ---- */
static void ce2_read(void)
{
    static gz_ch_rung_sigs_t m, b, other;
    static gz_che_persist_t before;
    uint8_t pre[32], pre2[32];
    gz_ch_state_t st;
    uint32_t k;
    CHECK(start(1) && add_one(50000, pre, 1));
    before = S.member.e->p;
    st = S.member.e->p.other_state;
    k = index_of(&st, pre);
    CHECK(honest(0, pre, &m) && m.count >= 2 && m.count <= GZ_CH_RUNG_SIGS_MAX);
    /* wrong amount: signatures over the rungs of the same payment at 49,000 sat */
    {
        gz_ch_state_t w = st;
        w.htlcs[k].amount = 49000;
        CHECK(make_sigs(&w, k, 0, m.n, SK_COVER, &b));
        memcpy(b.txid, m.txid, 32);   /* the true outpoint: only the rungs differ */
        CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);   /* Kills ce2-rs-sig */
    }
    /* wrong outpoint: n's txid not the one the member co-signed */
    b = m;
    b.txid[0] ^= 1;
    /* ce2-rs-outpoint is equivalent here: ce2-claim-outpoint (below) is the guard that refuses it */
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);
    /* wrong key: every signature by another key */
    CHECK(make_sigs(&st, k, 0, m.n, SK_OTHER, &b));
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);
    /* one signature of another rung (two swapped) */
    b = m;
    memcpy(b.sig[0], m.sig[1], 64);
    memcpy(b.sig[1], m.sig[0], 64);
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED);
    /* a count off by one, each way */
    b = m;
    b.count--;
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED);   /* Kills ce2-rs-count */
    b = m;
    memcpy(b.sig[b.count], m.sig[0], 64);
    b.count++;
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED);
    /* stale: another commitment number is ignored, not refused */
    b = m;
    b.n = m.n - 1;
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_WAIT && kept.count == 0);   /* Kills ce2-rs-stale */
    /* an id that is no pending payment */
    b = m;
    b.id = 7;
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED);
    /* uncovered by the terms: refused */
    cover_on = 0;
    CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);   /* Kills ce2-rs-uncovered */
    cover_on = 1;
    /* on the host's engine (the wrong direction), even with cover terms there */
    S.host.e->cfg.covered = t_covered;
    CHECK(gz_che_rung_sigs(S.host.e, &m, &kept) == GZ_CHE_E_REFUSED);
    /* a stale number there is refused too, not ignored: the direction comes first */
    b = m;
    b.n = S.host.e->p.other_n + 1;
    CHECK(gz_che_rung_sigs(S.host.e, &b, &kept) == GZ_CHE_E_REFUSED);   /* Kills ce2-rs-direction */
    S.host.e->cfg.covered = NULL;
    /* the member's check itself refuses another commitment's txid (the engine asks first, too) */
    {
        static gz_ch_commit_t c;
        static gz_ch_claim_rung_t r;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        CHECK(gz_ch_rung_sigs_ok(ctx, &st, &c, k, S.w.payout, 34, key_cover, &m, &r));
        b = m;
        b.txid[31] ^= 0x40;
        CHECK(!gz_ch_rung_sigs_ok(ctx, &st, &c, k, S.w.payout, 34, key_cover, &b, &r));   /* Kills ce2-claim-outpoint */
        CHECK(!gz_ch_rung_sigs_ok(ctx, &st, &c, k, S.w.payout, 34, key_other, &m, &r));
    }
    /* nothing above changed the engine */
    CHECK(same_persist(&before, &S.member.e->p));
    CHECK(n_claims == 0);
    /* audit L-409-3: a payment being failed back is not pending: refused, not ignored as "not its turn" */
    {
        gz_che_upd_t *u = NULL;
        for (uint32_t i = 0; i < S.member.e->p.n_upd; i++)
            if (S.member.e->p.upd[i].kind == GZ_CHE_ADD && S.member.e->p.upd[i].from == (uint8_t)GZ_CH_SIDE_HOST &&
                S.member.e->p.upd[i].id == m.id)
                u = &S.member.e->p.upd[i];
        CHECK(u != NULL);
        if (u) {
            u->fail_back = 1;
            CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);   /* Kills ce2-rs-failback */
            u->fail_back = 0;
        }
    }
    /* the honest one: accepted and kept */
    CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_OK && kept.count == m.count && kept.id == 0);
    /* the same bytes again: ignored; other bytes for the same (id, n): refused, the first kept */
    CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_E_WAIT);   /* Kills ce2-rs-dup */
    b = m;
    b.sig[0][5] ^= 1;
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED && memcmp(kept.sig, m.sig, 64) == 0);
    CHECK(same_persist(&before, &S.member.e->p) && n_claims == 0);
    /* replayed from another payment: a second payment (id 1) arrives; its own honest 1062 is not its turn
     * (id 0 is next) and is ignored; carried under id 0 it is refused */
    memset(&kept, 0, sizeof kept);
    CHECK(add_one(30000, pre2, 2));
    CHECK(honest(1, pre2, &other));
    CHECK(gz_che_rung_sigs(S.member.e, &other, &kept) == GZ_CHE_E_WAIT && kept.count == 0);   /* Kills ce2-rs-turn */
    b = other;
    b.id = 0;
    CHECK(gz_che_rung_sigs(S.member.e, &b, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);
    /* and payment 0's message for the commitment before the second payment: stale now */
    CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_E_WAIT && kept.count == 0);
    CHECK(n_claims == 0);
    sim_free(&S);
}

/* ---- 3. a covered release ---- */
static void ce2_release(void)
{
    static gz_ch_rung_sigs_t m, stale, bad;
    static gz_che_persist_t before;
    uint8_t pre[32], pre2[32];
    uint32_t saves, sent, i;
    gz_ch_state_t st;
    CHECK(start(1) && add_one(50000, pre, 3));
    saves = S.member.n_saves;
    sent = S.member.n_sent;
    before = S.member.e->p;
    /* no host signatures yet: it waits, the signer is not asked, nothing saved or sent */
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_WAIT);   /* Kills ce2-cover-wait */
    CHECK(S.out.n == 0 && S.member.n_saves == saves && S.member.n_sent == sent && n_claims == 0);
    CHECK(same_persist(&before, &S.member.e->p));
    /* kept for another commitment: waits too */
    CHECK(honest(0, pre, &stale));
    stale.n++;
    kept = stale;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_WAIT && n_claims == 0 && S.out.n == 0);   /* Kills ce2-cover-match */
    /* kept, but one signature flipped since (a caller's fault): refused before the signer */
    CHECK(honest(0, pre, &bad));
    bad.sig[bad.count - 1][7] ^= 1;
    kept = bad;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_REFUSED);   /* Kills ce2-cover-checked */
    CHECK(S.out.n == 0 && S.member.n_saves == saves && S.member.n_sent == sent && n_claims == 0);
    CHECK(same_persist(&before, &S.member.e->p) && S.member.e->p.own_state.member_balance == 0);
    /* the honest one, read and kept: released, the ladder and the host's signatures in the batch first */
    memset(&kept, 0, sizeof kept);
    CHECK(honest(0, pre, &m));
    CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_OK);
    st = S.member.e->p.other_state;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK && n_claims == 1);
    CHECK(S.out.n == 2 && S.out.act[0].kind == GZ_CHE_ACT_SAVE &&
          (S.out.act[0].records & (GZ_CHE_REC_S4 | GZ_CHE_REC_J1)) == (GZ_CHE_REC_S4 | GZ_CHE_REC_J1) &&
          S.out.act[1].kind == GZ_CHE_ACT_SEND && S.out.act[1].msg.type == GZ_CHE_MSG_FULFILL);
    CHECK(S.out.j1->count == m.count && S.out.j1->n_host == m.count);   /* Kills ce2-host-sigs-dropped */
    CHECK(memcmp(S.out.j1->host_key, key_cover, 32) == 0 && memcmp(S.out.j1->host_sig, m.sig, 64u * m.count) == 0);
    CHECK(S.out.j1->n == m.n && memcmp(S.out.j1->txid, m.txid, 32) == 0 && S.out.j1->id == 0);
    /* the journaled host signatures verify against the journaled ladder's own rungs */
    {
        static gz_ch_commit_t c;
        static gz_ch_claim_rung_t r;
        static gz_ch_rung_sigs_t j;
        memset(&j, 0, sizeof j);
        j.id = S.out.j1->id, j.n = S.out.j1->n, j.count = S.out.j1->n_host;
        memcpy(j.txid, S.out.j1->txid, 32);
        memcpy(j.sig, S.out.j1->host_sig, 64u * j.count);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        CHECK(gz_ch_rung_sigs_ok(ctx, &st, &c, S.out.j1->htlc, S.w.payout, 34, S.out.j1->host_key, &j, &r));
    }
    /* audit L-409-3: the same bytes as the kept message, its payment now released: refused, not ignored as a
     * duplicate (the pending check comes first) */
    CHECK(kept.count == m.count && gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_E_REFUSED);   /* Kills ce2-rs-dup-first */
    /* a 1062 for the payment now released (its fulfil sent, not yet settled): refused */
    memset(&kept, 0, sizeof kept);
    CHECK(gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_E_REFUSED && kept.count == 0);   /* Kills ce2-rs-pending */
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    /* an uncovered payment needs no host signatures: released with the ladder alone */
    cover_on = 0;
    memset(&kept, 0, sizeof kept);
    CHECK(add_one(20000, pre2, 4));
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre2) == GZ_CHE_OK && S.out.j1->n_host == 0 &&
          (S.out.act[0].records & GZ_CHE_REC_J1));
    CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 70000 &&
          S.host.e->p.own_state.member_balance == 70000);
    for (i = 0; i < S.host.n_saves; i++) CHECK((S.host.saves[i].records & GZ_CHE_REC_J1) == 0);
    sim_free(&S);
}

/* ---- 4. a crash at each action of a covered release, then a restart from the journal: before the save,
 * nothing released and the kept 1062 lost with the process (the member waits for a fresh one); after it, the
 * batch holds the ladder with the host's signatures and the fulfil goes again on reconnection ---- */
static void ce2_crash(void)
{
    static gz_ch_rung_sigs_t m;
    uint8_t pre[32];
    long at;
    for (at = 0; at <= 2; at++) {
        uint32_t saves;
        CHECK(start(1) && add_one(50000, pre, 5 + (int)at));
        CHECK(honest(0, pre, &m) && gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_OK);
        saves = S.member.n_saves;
        S.member.crash_at = S.member.acts + at;
        CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
        if (at < 2) CHECK(S.member.crashed);
        S.member.crash_at = -1;
        if (at == 0) {
            CHECK(S.member.n_saves == saves && S.host.in.head == S.host.in.tail);
        } else {
            CHECK(S.member.n_saves == saves + 1 &&
                  (S.member.saves[saves].records & (GZ_CHE_REC_S4 | GZ_CHE_REC_J1)) == (GZ_CHE_REC_S4 | GZ_CHE_REC_J1));
            CHECK(S.out.j1->n_host == m.count);
        }
        if (S.member.crashed) {
            memset(&kept, 0, sizeof kept);   /* the process's memory is gone */
            CHECK(sim_restart(&S, &S.member));
            CHECK(sim_reconnect(&S) == 0);
        }
        if (at == 0) {
            /* cleanly not released: it waits for the host's 1062 on the commitment current now */
            CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_WAIT);   /* Kills ce2-cover-wait */
            CHECK(S.member.e->p.own_state.member_balance == 0);
            CHECK(honest(0, pre, &m) && gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_OK);
            CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK && S.out.j1->n_host == m.count);
        }
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
        sim_free(&S);
    }
}

/* Every host commitment the member signed from the one its ladder spends on carries the payment of hash h only
 * at that one: the newest has none of it. */
static int none_after(const uint8_t pre[32])
{
    const gz_ch_state_t *st = &S.member.e->p.other_state;
    return index_of(st, pre) == 0xffffffffu && index_of(&S.host.e->p.own_state, pre) == 0xffffffffu;
}

/* The member's first update or commitment message from sent[from] is the fulfil. */
static int fulfil_first(uint32_t from)
{
    uint32_t i;
    for (i = from; i < S.member.n_sent; i++) {
        uint8_t t = S.member.sent[i].type;
        if (t == GZ_CHE_MSG_COMMIT) return 0;
        if (t == GZ_CHE_MSG_FULFILL) return 1;
    }
    return 0;
}

/* ---- 5. CS-20 (CLAIM-SAFETY 9.3 item 10, adapted to the one-batch release): the host's update_fee and
 * commitment_signed cross the member's release; the member signs the host's next commitment only after its
 * fulfil, so that commitment carries the fee and not the payment ---- */
static void ce2_cs20(void)
{
    static gz_ch_rung_sigs_t m;
    uint8_t pre[32];
    uint64_t n_ladder;
    int covered;
    for (covered = 0; covered <= 1; covered++) {
        CHECK(start(covered) && add_one(50000, pre, 10 + covered));
        /* the host's update_fee and commitment_signed, in flight to the member */
        CHECK(sim_call_fee(&S, &S.host, 2000) == GZ_CHE_OK && sim_call_commit(&S, &S.host) == GZ_CHE_OK);
        if (covered) CHECK(honest(0, pre, &m) && gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_OK);
        n_ladder = S.member.e->p.other_n;
        CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK && S.out.j1->n == n_ladder);
        CHECK(S.out.j1->n_host == (covered ? m.count : 0u));
        CHECK(sim_sync(&S) == 0);
        /* host commitments after n_ladder carry the fee and not the payment; the payment is in the balance */
        CHECK(S.member.e->p.other_n > n_ladder && none_after(pre));
        CHECK(S.member.e->p.other_state.commit_feerate == 2000 && S.host.e->p.own_state.commit_feerate == 2000);
        CHECK(S.member.e->p.other_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
        CHECK(S.member.e->p.own_state.member_balance == 50000);
        sim_free(&S);
    }
}

/* ---- 6. CS-21 (CLAIM-SAFETY 9.3 item 11; 6.7's table): reconnects at each point of a release ---- */
static void ce2_cs21(void)
{
    static gz_ch_rung_sigs_t m;
    uint8_t pre[32];
    uint32_t from;
    uint64_t n_ladder;
    int point;
    for (point = 0; point < 3; point++) {
        CHECK(start(1) && add_one(50000, pre, 20 + point));
        CHECK(honest(0, pre, &m) && gz_che_rung_sigs(S.member.e, &m, &kept) == GZ_CHE_OK);
        n_ladder = S.member.e->p.other_n;
        if (point == 2) S.member.crash_at = S.member.acts + 1;   /* stopped after the batch, before the send */
        CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
        if (point == 1) {
            /* the fulfil and the member's commitment_signed delivered; the host's revocation lost */
            CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
            CHECK(sim_call_commit(&S, &S.member) == GZ_CHE_OK && sim_deliver(&S, &S.host) == GZ_CHE_OK);
        }
        if (point == 2) {
            CHECK(S.member.crashed);
            S.member.crash_at = -1;
            memset(&kept, 0, sizeof kept);
            CHECK(sim_restart(&S, &S.member));
        }
        from = S.member.n_sent;
        CHECK(sim_reconnect(&S) == 0);
        /* points 0 and 2: the fulfil is sent again first, before any commitment_signed;
         * point 1: BOLT 2 retransmits in order, the member's commitment_signed already covering it */
        if (point != 1) CHECK(fulfil_first(from));
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.other_n > n_ladder && none_after(pre));
        CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
        sim_free(&S);
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    CHECK(xonly_of(SK_COVER, 0, key_cover) && xonly_of(SK_OTHER, 1, key_other));
    ce2_codec();
    ce2_read();
    ce2_release();
    ce2_crash();
    ce2_cs20();
    ce2_cs21();
    CHECK(covered_asked > 0);
    secp256k1_context_destroy(ctx);
    return check_done();
}

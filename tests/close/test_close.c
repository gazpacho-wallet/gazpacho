/* The cooperative close library (core/close; spec/close.md draft 3): the
 * transaction of section 3 against vectors V-CL-1 to V-CL-5, the codecs of
 * 6.1 to 6.3, and the member's checks C40 against every row of V-CL-4,
 * V-CL-6 and T-CL-16, -17 and -18 that a check alone decides. Every refusal
 * asserts its reason AND that nothing was built to sign; every pass asserts
 * the exact amounts paid.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "gazpacho/close.h"
#include "gazpacho/round_msg.h"
#include "../tree/tree_test.h"

#include <secp256k1_schnorrsig.h>

#define NM 4                               /* V-CL-1: T1-4, four members */
#define NP (NM + 1)

static gz_tree_participant_t PARTS[NP];
static uint8_t PAYOUT[NM][34];
static uint8_t HOST_SCRIPT[34];
static uint8_t FUND_TXID[32];
static uint8_t FUND_SCRIPT[34];
static uint8_t SCOPE[32];
static uint8_t CHECK[32], OLD_CHECK[32];
static uint8_t TERMS_DIGEST[32];
static const uint32_t TERMS_VERSION = 3;
static const uint64_t VCL1_B[NM] = {30000, 12345, 0, 330};
static const uint64_t VCL1_FUNDING = 804835;

static void contribution_label(uint32_t j, char *out, size_t cap) { snprintf(out, cap, "close member %u contribution", j); }

static void setup(void)
{
    char l[64];
    for (uint32_t i = 0; i < NP; i++) {
        snprintf(l, sizeof l, "close participant %u factory", i);
        test_pub(l, PARTS[i].factory_key);
        if (i == 0) test_pub("close host", PARTS[i].contribution_key);
        else { contribution_label(i, l, sizeof l); test_pub(l, PARTS[i].contribution_key); }
        memset(PARTS[i].bind_by_contribution, (int)(0x40 + i), 64);
    }
    for (uint32_t i = 0; i < NM; i++) { PAYOUT[i][0] = 0x51; PAYOUT[i][1] = 0x20; memset(PAYOUT[i] + 2, (int)(0xa0 + i), 32); }
    HOST_SCRIPT[0] = 0x51; HOST_SCRIPT[1] = 0x20; memset(HOST_SCRIPT + 2, 0x77, 32);
    FUND_SCRIPT[0] = 0x51; FUND_SCRIPT[1] = 0x20; memset(FUND_SCRIPT + 2, 0x66, 32);
    for (int i = 0; i < 32; i++) { FUND_TXID[i] = (uint8_t)(i * 7 + 1); SCOPE[i] = (uint8_t)(0x90 ^ i); CHECK[i] = (uint8_t)(0x31 + i); OLD_CHECK[i] = (uint8_t)(0x13 + i); TERMS_DIGEST[i] = (uint8_t)(0xd0 ^ i); }
}

static int verify_cb(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    (void)ctx;
    return (pub[0] == 2 || pub[0] == 3) && secp256k1_xonly_pubkey_parse(test_ctx(), &pk, pub + 1) &&
           secp256k1_schnorrsig_verify(test_ctx(), sig, msg, 32, &pk);
}

/* A signed close_answer of member j (1-based), its records with 240. */
static size_t answer(uint32_t j, const uint8_t check[32], const uint8_t fund_txid[32], uint32_t vout, uint64_t bal,
                     int flip, uint8_t *out, size_t cap)
{
    gz_close_answer_t a;
    char l[64];
    uint8_t d[32], sig[64];
    memset(&a, 0, sizeof a);
    memcpy(a.check_id, check, 32);
    a.ready = 1;
    a.balance_sat = bal;
    gz_close_outpoint(fund_txid, vout, a.funding);
    size_t n = gz_close_answer_encode(&a, out, cap);
    gz_rmsg_hash(GZ_KIND_CLOSE_ANSWER, SCOPE, out, n, d);
    contribution_label(j, l, sizeof l);
    test_sign(l, d, sig);
    if (flip) sig[5] ^= 0x01;
    gz_rmsg_wr_t w;
    gz_rmsg_wr_init(&w, out + n, cap - n);
    gz_rmsg_put(&w, 240, sig, 64);
    return n + w.n;
}

/* A proposal under construction. */
typedef struct {
    gz_tree_proposal_t p;
    gz_close_proposal_t q;
    uint8_t amounts[NM * 8];
    uint8_t answers[NM * 200];
    uint8_t host_script[34];
} prop_t;

static void wr64(uint8_t *p, uint64_t v) { for (int i = 7; i >= 0; i--) { p[i] = (uint8_t)v; v >>= 8; } }

/* The honest proposal for balances b (every answer states its member's b), rate 100. */
static void honest(prop_t *x, const uint64_t *b, uint64_t funding)
{
    memset(x, 0, sizeof *x);
    x->p.purpose = 4;
    x->p.terms_version = TERMS_VERSION;
    memcpy(x->p.terms_digest, TERMS_DIGEST, 32);
    memcpy(x->p.funding_txid, FUND_TXID, 32);
    x->p.funding_vout = 1;
    x->p.funding_amount = funding;
    memcpy(x->p.funding_script, FUND_SCRIPT, 34);
    x->p.funding_script_len = 34;
    x->p.participants = PARTS;
    x->p.n_participants = NP;
    x->p.n_tiers = 1;
    x->p.tier_sizes[0] = 1;
    for (int i = 0; i < NM; i++) wr64(x->amounts + 8 * i, b[i]);
    memcpy(x->host_script, HOST_SCRIPT, 34);
    const uint8_t *recs[NM];
    size_t lens[NM];
    uint8_t buf[NM][200];
    for (uint32_t j = 1; j <= NM; j++) {
        lens[j - 1] = answer(j, CHECK, FUND_TXID, 1, b[j - 1], 0, buf[j - 1], sizeof buf[j - 1]);
        recs[j - 1] = buf[j - 1];
    }
    size_t al = gz_close_answers_put(recs, lens, NM, x->answers, sizeof x->answers);
    x->q.p = &x->p;
    x->q.check_id = CHECK;
    x->q.cp.amounts = x->amounts;
    x->q.cp.n_amounts = NM;
    x->q.cp.host_script = x->host_script;
    x->q.cp.feerate = 100;
    x->q.cp.answers = x->answers;
    x->q.cp.answers_len = al;
}

/* Replace answer j (1-based) of the proposal by `rec` (NULL: drop it). */
static void set_answer(prop_t *x, uint32_t j, const uint8_t *rec, size_t len)
{
    const uint8_t *recs[NM];
    size_t lens[NM], n = 0;
    uint8_t copy[NM * 200];
    memcpy(copy, x->answers, x->q.cp.answers_len);
    gz_close_profile_t cp = x->q.cp;
    cp.answers = copy;
    for (uint32_t i = 1; i <= NM; i++) {
        const uint8_t *r;
        size_t l;
        if (i == j) { if (rec) { recs[n] = rec; lens[n++] = len; } continue; }
        CHECK(gz_close_answer_at(&cp, i - 1, &r, &l));
        recs[n] = r; lens[n++] = l;
    }
    x->q.cp.answers_len = gz_close_answers_put(recs, lens, n, x->answers, sizeof x->answers);
}

/* Member `me`'s own view of the V-CL-1 factory (design 2) or the INTERIM one. */
static void member(gz_close_member_t *m, uint32_t me, uint64_t b, int interim, uint64_t funding)
{
    memset(m, 0, sizeof *m);
    m->live = m->epoch_current = m->profile_ok = 1;
    m->interim = interim;
    m->scope = SCOPE;
    memcpy(m->funding_txid, FUND_TXID, 32);
    m->funding_vout = 1;
    m->funding_amount = funding;
    memcpy(m->funding_script, FUND_SCRIPT, 34);
    m->terms_version = TERMS_VERSION;
    memcpy(m->terms_digest, TERMS_DIGEST, 32);
    m->participants = PARTS;
    m->n_participants = NP;
    m->payout_scripts = interim ? NULL : (const uint8_t (*)[34])PAYOUT;
    m->me = me;
    m->b = b;
    m->exit_feerate = 100;
    m->min_tree_feerate = 100;
    m->max_feerate = 5000;
    m->have_tip = 1;
    m->tip = 500;
    m->end_height = 1000;
    m->e_life = 400;
    m->funding_buried_unspent = 1;
    m->answered_check = CHECK;
    m->channel_quiet = 1;
    m->gate_open = 1;
    m->verify = verify_cb;
}

/* Run the check; on a refusal nothing may have been built to sign. */
static uint16_t run(const gz_close_member_t *m, const prop_t *x, gz_cc_t *cc, gz_close_tx_t *t)
{
    memset(t, 0xee, sizeof *t);
    uint16_t r = gz_close_member_check(m, &x->q, t, cc);
    return r;
}

static uint64_t out_amount(const gz_close_tx_t *t, size_t i, uint8_t script[34])
{
    /* outputs start after version 4, count 1, input 41, output count 1 */
    size_t at = 4 + 1 + 41 + 1;
    for (size_t k = 0; k < i; k++) at += 9 + t->tx[at + 8];
    uint64_t v = 0;
    for (int b = 7; b >= 0; b--) v = v << 8 | t->tx[at + (size_t)b];
    if (script) memcpy(script, t->tx + at + 9, t->tx[at + 8] < 34 ? t->tx[at + 8] : 34);
    return v;
}

/* ---- section 3 ---- */

static void test_vsize(void)
{
    CHECK(gz_close_vsize(1) == 124);            /* V-CL-2 */
    CHECK(gz_close_vsize(4) == 253);            /* V-CL-1 */
    CHECK(gz_close_vsize(230) == 9971);         /* V-CL-3 */
    CHECK(gz_close_vsize(231) == 10014);
    CHECK(gz_close_fee(100, 124) == 13);
    CHECK(gz_close_fee(100, 253) == 26);
}

/* V-CL-2: the zero-balance close of Slice 1.5's S14. */
static void test_vcl2(void)
{
    uint64_t a[3] = {0, 0, 0};
    gz_close_in_t in;
    gz_close_tx_t t;
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 0;
    in.funding_amount = 82811;
    in.n_members = 3;
    in.amounts = a;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(t.k == 1 && t.vsize == 124 && t.fee == 13 && t.host_sat == 82558 && t.host_output);
    CHECK(82558 + 240 + 13 == 82811);
    uint8_t s[34];
    CHECK(out_amount(&t, 0, s) == 82558 && memcmp(s, HOST_SCRIPT, 34) == 0);
    CHECK(out_amount(&t, 1, s) == 240 && memcmp(s, "\x51\x02\x4e\x73", 4) == 0);
    /* version 3, one input with nSequence 1, lock time 0 */
    CHECK(t.tx[0] == 3 && t.tx[1] == 0 && t.tx[4] == 1);
    CHECK(memcmp(t.tx + 5, FUND_TXID, 32) == 0);
    CHECK(t.tx[42] == 1 && t.tx[43] == 0 && t.tx[44] == 0 && t.tx[45] == 0);
    CHECK(t.len == 4 + 1 + 41 + 1 + 43 + 13 + 4);
    CHECK(t.tx[t.len - 4] == 0 && t.tx[t.len - 1] == 0);
    CHECK(gz_close_shape(t.tx, t.len, &in, 1) == GZ_CCL_NONE);
}

/* V-CL-1 (and V-CL-5's raise: m4's 200 is paid 330). */
static void test_vcl1(void)
{
    gz_close_in_t in;
    gz_close_tx_t t;
    uint8_t s[34];
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.funding_amount = VCL1_FUNDING;
    in.n_members = NM;
    in.amounts = VCL1_B;
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(t.k == 4 && t.vsize == 253 && t.fee == 26 && t.host_sat == 761894);
    CHECK(out_amount(&t, 0, s) == 30000 && memcmp(s, PAYOUT[0], 34) == 0);
    CHECK(out_amount(&t, 1, s) == 12345 && memcmp(s, PAYOUT[1], 34) == 0);
    CHECK(out_amount(&t, 2, s) == 330 && memcmp(s, PAYOUT[3], 34) == 0);   /* m3 has none */
    CHECK(out_amount(&t, 3, s) == 761894 && memcmp(s, HOST_SCRIPT, 34) == 0);
    CHECK(out_amount(&t, 4, s) == 240);
    CHECK(30000 + 12345 + 330 + 761894 + 240 + 26 == VCL1_FUNDING);
    for (uint32_t me = 1; me <= NM; me++) CHECK(gz_close_shape(t.tx, t.len, &in, me) == GZ_CCL_NONE);
    /* V-CL-5: unraised 200 is refused (below 330) */
    uint64_t raw[NM] = {30000, 12345, 0, 200};
    in.amounts = raw;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_E_DUST);
}

/* V-CL-3: k = 230 fits, 231 does not. */
static void test_vcl3(void)
{
    static uint64_t a[GZ_CLOSE_MAX_MEMBERS];
    static uint8_t ps[GZ_CLOSE_MAX_MEMBERS][34];
    gz_close_in_t in;
    gz_close_tx_t t;
    for (uint32_t i = 0; i < GZ_CLOSE_MAX_MEMBERS; i++) {
        a[i] = 1000;
        ps[i][0] = 0x51; ps[i][1] = 0x20; memset(ps[i] + 2, 0, 32); ps[i][2] = (uint8_t)i; ps[i][3] = (uint8_t)(i >> 8); ps[i][4] = 1;
    }
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.payout_scripts = (const uint8_t (*)[34])ps;
    in.amounts = a;
    in.feerate = 100;
    /* 229 members with a balance and the host: V = 9,971, accepted (T-CL-15) */
    in.n_members = 229;
    in.funding_amount = 229u * 1000u + 240u + 998u + 50000u;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(t.k == 230 && t.vsize == 9971 && t.fee == 998 && t.host_sat == 50000 && t.host_output);
    CHECK(gz_close_shape(t.tx, t.len, &in, 7) == GZ_CCL_NONE);
    /* 230 members with a balance and a host share: 10,014, refused (CCL-11) */
    in.n_members = 230;
    in.funding_amount = 230u * 1000u + 240u + 1002u + 50000u;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_E_SIZE);
    /* 230 members and no host share: fits */
    in.funding_amount = 230u * 1000u + 240u + 998u + 100u;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(t.k == 230 && !t.host_output && t.fee == 998u + 100u);
    CHECK(gz_close_shape(t.tx, t.len, &in, 1) == GZ_CCL_NONE);
}

/* The host's share below 330: omitted, and the remainder is fee. */
static void test_host_omitted(void)
{
    uint64_t a[1] = {50000};
    gz_close_in_t in;
    gz_close_tx_t t;
    memset(&in, 0, sizeof in);
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    in.n_members = 1;
    in.amounts = a;
    in.feerate = 100;
    in.funding_amount = 50000 + 240 + 17 + 329;    /* fee at k = 2 is 17: share 329 */
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(!t.host_output && t.k == 1 && t.fee == 17 + 329 && t.host_sat == 0);
    CHECK(gz_close_shape(t.tx, t.len, &in, 1) == GZ_CCL_NONE);
    in.funding_amount = 50000 + 240 + 17 + 330;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(t.host_output && t.host_sat == 330 && t.fee == 17);
    in.funding_amount = 50000 + 240 + 12;           /* not even the fee at k = 1 (13) */
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_E_SUM);
}

/* V-CL-4's shape rows, read back from changed bytes (CCL-6, CCL-8 to CCL-11). */
static void test_shape_rows(void)
{
    gz_close_in_t in;
    gz_close_tx_t t, x;
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.funding_amount = VCL1_FUNDING;
    in.n_members = NM;
    in.amounts = VCL1_B;
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    size_t outs = 4 + 1 + 41 + 1;
    size_t anchor = t.len - 4 - 13;
    /* version 2 */
    x = t; x.tx[0] = 2; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* lock time 1, lock time E */
    x = t; x.tx[x.len - 4] = 1; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    x = t; x.tx[x.len - 4] = 0xe8; x.tx[x.len - 3] = 0x03; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* nSequence 0xfffffffe */
    x = t; memcpy(x.tx + 42, "\xfe\xff\xff\xff", 4); CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* a second input */
    x = t; x.tx[4] = 2; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* another outpoint */
    x = t; x.tx[5] ^= 1; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* anchor 330 */
    x = t; x.tx[anchor] = 0x4a; x.tx[anchor + 1] = 0x01; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* no anchor: drop it, one output fewer */
    x = t; x.tx[outs - 1] = 4; memmove(x.tx + anchor, x.tx + anchor + 13, 4); x.len -= 13;
    CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* anchor not last: swap it with the host output */
    {
        size_t host_at = anchor - 43;
        uint8_t h[43], a[13];
        x = t;
        memcpy(h, x.tx + host_at, 43); memcpy(a, x.tx + anchor, 13);
        memcpy(x.tx + host_at, a, 13); memcpy(x.tx + host_at + 13, h, 43);
        CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    }
    /* m1's output to another script */
    x = t; x.tx[outs + 9 + 5] ^= 1; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* m1 paid 29,999 with the host output adjusted to keep the sum */
    x = t; x.tx[outs] = (uint8_t)(x.tx[outs] - 1);
    { size_t h = anchor - 43; x.tx[h] = (uint8_t)(x.tx[h] + 1); }
    CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* the fee one satoshi off its rule, the host output adjusted to keep the sum */
    x = t; { size_t h = anchor - 43; x.tx[h] = (uint8_t)(x.tx[h] - 1); }
    CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_10);
    x = t; { size_t h = anchor - 43; x.tx[h] = (uint8_t)(x.tx[h] + 1); }
    CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_10);
    /* the host's script equal to m2's payout script */
    gz_close_in_t in2 = in;
    memcpy(in2.host_script, PAYOUT[1], 34);
    CHECK(gz_close_build(&in2, &x) == GZ_CLOSE_OK);
    CHECK(gz_close_shape(x.tx, x.len, &in2, 1) == GZ_CCL_9);
    CHECK(gz_close_shape(x.tx, x.len, &in2, 2) == GZ_CCL_8);
    /* a second output to m1's script: m2's script made m1's */
    uint8_t ps[NM][34];
    memcpy(ps, PAYOUT, sizeof ps);
    memcpy(ps[1], PAYOUT[0], 34);
    in2 = in; in2.payout_scripts = (const uint8_t (*)[34])ps;
    CHECK(gz_close_build(&in2, &x) == GZ_CLOSE_OK);
    CHECK(gz_close_shape(x.tx, x.len, &in2, 1) == GZ_CCL_8);
    CHECK(gz_close_shape(x.tx, x.len, &in2, 3) == GZ_CCL_9);
    /* a non-P2TR host script */
    in2 = in; in2.host_script[1] = 0x14;
    CHECK(gz_close_build(&in2, &x) == GZ_CLOSE_OK);
    CHECK(gz_close_shape(x.tx, x.len, &in2, 0) == GZ_CCL_9);
    /* trailing bytes, a short read */
    x = t; CHECK(gz_close_shape(x.tx, x.len - 1, &in, 1) == GZ_CCL_6);
    CHECK(gz_close_shape(x.tx, x.len + 1, &in, 1) == GZ_CCL_6);
}

/* ---- codecs ---- */

static void test_codecs(void)
{
    uint8_t buf[300];
    const uint8_t *sig;
    size_t sl;
    gz_close_check_t c, c2;
    memset(&c, 0, sizeof c);
    gz_close_outpoint(FUND_TXID, 1, c.funding);
    memcpy(c.check_id, CHECK, 32);
    c.answer_due_ms = 30000; c.pause_ms = 300000;
    size_t n = gz_close_check_encode(&c, buf, sizeof buf);
    CHECK(n > 0);
    CHECK(!gz_close_check_decode(buf, n, &c2, &sig, &sl));        /* no 240: refused */
    uint8_t zero[64] = {0};
    gz_rmsg_wr_t w; gz_rmsg_wr_init(&w, buf + n, sizeof buf - n); gz_rmsg_put(&w, 240, zero, 64);
    CHECK(gz_close_check_decode(buf, n + w.n, &c2, &sig, &sl));
    CHECK(sl == n && memcmp(&c, &c2, sizeof c) == 0);

    /* answer: ready with a balance; not ready with a reason; never both */
    size_t an = answer(2, CHECK, FUND_TXID, 1, 12345, 0, buf, sizeof buf);
    gz_close_answer_t a;
    CHECK(gz_close_answer_decode(buf, an, &a, &sig, &sl));
    CHECK(a.ready == 1 && a.balance_sat == 12345 && a.reason == 0 && memcmp(a.check_id, CHECK, 32) == 0);
    memset(&a, 0, sizeof a); a.ready = 1; a.reason = 3;
    CHECK(gz_close_answer_encode(&a, buf, sizeof buf) == 0);
    a.ready = 0; a.reason = 0;
    CHECK(gz_close_answer_encode(&a, buf, sizeof buf) == 0);
    a.reason = 3;
    n = gz_close_answer_encode(&a, buf, sizeof buf);
    CHECK(n > 0);
    gz_rmsg_wr_init(&w, buf + n, sizeof buf - n); gz_rmsg_put(&w, 240, zero, 64);
    CHECK(gz_close_answer_decode(buf, n + w.n, &a, &sig, &sl) && !a.ready && a.reason == 3);
    /* a hand-made not-ready answer that carries a balance: refused */
    {
        uint8_t b8[8] = {0}, r2[2] = {0, 3}, z = 0, fund[36];
        gz_close_outpoint(FUND_TXID, 1, fund);
        gz_rmsg_wr_init(&w, buf, sizeof buf);
        gz_rmsg_put(&w, 2, CHECK, 32); gz_rmsg_put(&w, 4, &z, 1); gz_rmsg_put(&w, 6, r2, 2);
        gz_rmsg_put(&w, 8, b8, 8); gz_rmsg_put(&w, 10, fund, 36); gz_rmsg_put(&w, 240, zero, 64);
        CHECK(!gz_close_answer_decode(buf, w.n, &a, &sig, &sl));
    }
    /* cancel */
    gz_close_cancel_t k, k2;
    memcpy(k.check_id, CHECK, 32); k.reason = GZ_CLOSE_C_REFUSED;
    n = gz_close_cancel_encode(&k, buf, sizeof buf);
    gz_rmsg_wr_init(&w, buf + n, sizeof buf - n); gz_rmsg_put(&w, 240, zero, 64);
    CHECK(gz_close_cancel_decode(buf, n + w.n, &k2, &sig, &sl) && k2.reason == 2 && memcmp(k2.check_id, CHECK, 32) == 0);
    /* record 96: whole entries only */
    gz_close_profile_t cp;
    uint8_t list[8] = {0, 2, 0xaa, 0xbb, 0, 1, 0xcc, 0};
    memset(&cp, 0, sizeof cp);
    cp.answers = list; cp.answers_len = 7;
    CHECK(gz_close_answers_count(&cp) == 2);
    cp.answers_len = 8;
    CHECK(gz_close_answers_count(&cp) == -1);
    cp.answers_len = 6;
    CHECK(gz_close_answers_count(&cp) == -1);
}

/* ---- the member's checks ---- */

/* T-CL-1's check half: every member of V-CL-1 signs the honest close, which pays exactly b. */
static void test_honest_design2(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint8_t s[34];
    honest(&x, VCL1_B, VCL1_FUNDING);
    uint8_t txid0[32];
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, VCL1_B[me - 1], 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == 0 && cc == GZ_CCL_NONE);
        CHECK(t.host_sat == 761894 && t.fee == 26 && t.vsize == 253);
        CHECK(out_amount(&t, 0, s) == 30000 && memcmp(s, PAYOUT[0], 34) == 0);
        CHECK(out_amount(&t, 1, s) == 12345 && memcmp(s, PAYOUT[1], 34) == 0);
        CHECK(out_amount(&t, 2, s) == 330 && memcmp(s, PAYOUT[3], 34) == 0);
        if (me == 1) memcpy(txid0, t.txid, 32);
        else CHECK(memcmp(txid0, t.txid, 32) == 0);            /* every member built the same close */
    }
}

/* S14a's check half: the INTERIM close of every b = 0 pays the host F - 253 (T-CL-16's second half). */
static void test_honest_interim(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint64_t z[NM] = {0, 0, 0, 0};
    honest(&x, z, 82811);
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, 0, 1, 82811);
        CHECK(run(&m, &x, &cc, &t) == 0 && cc == GZ_CCL_NONE);
        CHECK(t.k == 1 && t.host_sat == 82811 - 253 && t.fee == 13 && t.vsize == 124);
    }
}

/* V-CL-4, the rows a proposal can carry, as m1 unless named. */
static void test_vcl4_member(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint64_t b[NM];
    /* m1's amount 29,999 or 30,001 (its answer says the same, so only CCL-7 can refuse it) */
    for (int d = -1; d <= 1; d += 2) {
        memcpy(b, VCL1_B, sizeof b); b[0] = (uint64_t)((int64_t)b[0] + d);
        honest(&x, b, VCL1_FUNDING);
        member(&m, 1, 30000, 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_7);
    }
    /* m4's amount 200 (not raised), as m4 */
    memcpy(b, VCL1_B, sizeof b); b[3] = 200;
    honest(&x, b, VCL1_FUNDING);
    member(&m, 4, 330, 0, VCL1_FUNDING);
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_7);
    /* the host's script equal to m2's payout script */
    honest(&x, VCL1_B, VCL1_FUNDING);
    memcpy(x.host_script, PAYOUT[1], 34);
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_9);
    member(&m, 2, 12345, 0, VCL1_FUNDING);
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_8);
    /* close_feerate 99 with R = 100; above the member's ceiling */
    honest(&x, VCL1_B, VCL1_FUNDING);
    x.q.cp.feerate = 99;
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_10);
    x.q.cp.feerate = 5001;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_10);
    x.q.cp.feerate = 5000;
    CHECK(run(&m, &x, &cc, &t) == 0);
    /* R above 100: the rate must reach it */
    x.q.cp.feerate = 150;
    m.exit_feerate = 151;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_10);
    m.exit_feerate = 150;
    CHECK(run(&m, &x, &cc, &t) == 0);
    /* an HTLC pending on m1's channel */
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    m.channel_quiet = 0;
    CHECK(run(&m, &x, &cc, &t) == 138 && cc == GZ_CCL_4);
    /* T_dl = E; the root kickoff in a mempool; the funding spent */
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    m.tip = m.end_height;
    CHECK(run(&m, &x, &cc, &t) == 140 && cc == GZ_CCL_3);
    m.tip = m.end_height - 1;
    CHECK(run(&m, &x, &cc, &t) == 0);
    m.tree_tx_seen = 1;
    CHECK(run(&m, &x, &cc, &t) == 140);
    m.tree_tx_seen = 0; m.foreign_spend_seen = 1;
    CHECK(run(&m, &x, &cc, &t) == 140);
    m.foreign_spend_seen = 0; m.funding_buried_unspent = 0;
    CHECK(run(&m, &x, &cc, &t) == 140);
    m.funding_buried_unspent = 1; m.have_tip = 0;
    CHECK(run(&m, &x, &cc, &t) == 140);
    /* before E_life with no approval; declined; gate closed */
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    m.tip = m.e_life - 1;
    CHECK(run(&m, &x, &cc, &t) == 139 && cc == GZ_CCL_3);
    m.approved = 1;
    CHECK(run(&m, &x, &cc, &t) == 0);
    m.tip = m.e_life;
    m.approved = 0;
    CHECK(run(&m, &x, &cc, &t) == 0);
    m.declined = 1;
    CHECK(run(&m, &x, &cc, &t) == 139 && cc == GZ_CCL_3);
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    m.gate_open = 0;
    CHECK(run(&m, &x, &cc, &t) == 139 && cc == GZ_CCL_13);
    /* record 18 funding_tx present under purpose 4 */
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    x.p.funding_tx = (const uint8_t *)"x"; x.p.funding_tx_len = 1;
    CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2);
    honest(&x, VCL1_B, VCL1_FUNDING);
    /* CCL-1: not Live; an older epoch; the profile differs */
    m.live = 0; CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_1);
    m.live = 1; m.epoch_current = 0; CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_1);
    m.epoch_current = 1; m.profile_ok = 0; CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_1);
    m.profile_ok = 1;
    /* CCL-2: purpose 1; another funding amount, outpoint, script; a participant changed; two tiers */
    x.p.purpose = 1; CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2); x.p.purpose = 4;
    x.p.funding_amount++; CHECK(run(&m, &x, &cc, &t) == 9); x.p.funding_amount--;
    x.p.funding_vout = 0; CHECK(run(&m, &x, &cc, &t) == 9); x.p.funding_vout = 1;
    x.p.funding_script[5] ^= 1; CHECK(run(&m, &x, &cc, &t) == 9); x.p.funding_script[5] ^= 1;
    {
        gz_tree_participant_t other[NP];
        memcpy(other, PARTS, sizeof other);
        other[3].factory_key[10] ^= 1;
        x.p.participants = other;
        CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2);
        x.p.participants = PARTS;
    }
    x.p.n_tiers = 2; x.p.tier_sizes[1] = 1; CHECK(run(&m, &x, &cc, &t) == 9); x.p.n_tiers = 1;
    x.q.cp.n_amounts = 3; CHECK(run(&m, &x, &cc, &t) == 9); x.q.cp.n_amounts = NM;
    CHECK(run(&m, &x, &cc, &t) == 0);
}

/* CCL-4 (R1): an answer from another incarnation, or to another check, does not count. */
static void test_cc4(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 2, 12345, 0, VCL1_FUNDING);
    m.answered_check = NULL;                    /* restarted: no ready answer in this incarnation */
    CHECK(run(&m, &x, &cc, &t) == 138 && cc == GZ_CCL_4);
    m.answered_check = OLD_CHECK;
    CHECK(run(&m, &x, &cc, &t) == 138 && cc == GZ_CCL_4);
    m.answered_check = CHECK;
    CHECK(run(&m, &x, &cc, &t) == 0);
}

/* T-CL-17 / V-CL-6: m1 underpaid by 1 sat (or overpaid) against its own signed 30,000: m1 refuses by CCL-7, every
 * other member by CCL-14 (141); then the variants where only CCL-14 can refuse. */
static void test_tcl17(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint8_t rec[200];
    for (int d = -1; d <= 1; d += 2) {
        honest(&x, VCL1_B, VCL1_FUNDING);                  /* every answer states its true b */
        wr64(x.amounts, (uint64_t)(30000 + d));            /* the host changes m1's amount only */
        member(&m, 1, 30000, 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_7);
        for (uint32_t me = 2; me <= NM; me++) {
            member(&m, me, VCL1_B[me - 1], 0, VCL1_FUNDING);
            CHECK(run(&m, &x, &cc, &t) == 141 && cc == GZ_CCL_14);
        }
    }
    /* m2's answer missing; to an older check; for another factory; one signature bit flipped; signed by m3 */
    for (int variant = 0; variant < 6; variant++) {
        honest(&x, VCL1_B, VCL1_FUNDING);
        size_t n = 0;
        uint8_t other[32];
        memcpy(other, FUND_TXID, 32); other[0] ^= 0x55;
        switch (variant) {
        case 0: set_answer(&x, 2, NULL, 0); break;
        case 1: n = answer(2, OLD_CHECK, FUND_TXID, 1, 12345, 0, rec, sizeof rec); set_answer(&x, 2, rec, n); break;
        case 2: n = answer(2, CHECK, other, 1, 12345, 0, rec, sizeof rec); set_answer(&x, 2, rec, n); break;
        case 3: n = answer(2, CHECK, FUND_TXID, 1, 12345, 1, rec, sizeof rec); set_answer(&x, 2, rec, n); break;
        case 4: n = answer(3, CHECK, FUND_TXID, 1, 12345, 0, rec, sizeof rec); set_answer(&x, 2, rec, n); break;
        case 5: n = answer(2, CHECK, FUND_TXID, 0, 12345, 0, rec, sizeof rec); set_answer(&x, 2, rec, n); break;
        }
        for (uint32_t me = 1; me <= NM; me++) {
            if (me == 2) continue;
            member(&m, me, VCL1_B[me - 1], 0, VCL1_FUNDING);
            CHECK(run(&m, &x, &cc, &t) == 141 && cc == GZ_CCL_14);
        }
    }
    /* answers out of order (m1's and m2's swapped) */
    honest(&x, VCL1_B, VCL1_FUNDING);
    {
        uint8_t r1[200], r2[200];
        size_t l1 = answer(1, CHECK, FUND_TXID, 1, 30000, 0, r1, sizeof r1);
        size_t l2 = answer(2, CHECK, FUND_TXID, 1, 12345, 0, r2, sizeof r2);
        set_answer(&x, 1, r2, l2);
        set_answer(&x, 2, r1, l1);
        member(&m, 3, 0, 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == 141);
    }
    /* one answer too many */
    honest(&x, VCL1_B, VCL1_FUNDING);
    {
        const uint8_t *recs[NM + 1];
        size_t lens[NM + 1];
        uint8_t copy[NM * 200];
        gz_close_profile_t cp = x.q.cp;
        memcpy(copy, x.answers, cp.answers_len);
        cp.answers = copy;
        for (size_t i = 0; i < NM; i++) CHECK(gz_close_answer_at(&cp, i, &recs[i], &lens[i]));
        recs[NM] = recs[0]; lens[NM] = lens[0];
        x.q.cp.answers_len = gz_close_answers_put(recs, lens, NM + 1, x.answers, sizeof x.answers);
        member(&m, 2, 12345, 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == 141);
    }
    /* the honest proposal then pays exactly 30,000, 12,345, none and 330, the host 761,894 */
    honest(&x, VCL1_B, VCL1_FUNDING);
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, VCL1_B[me - 1], 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == 0 && t.host_sat == 761894);
    }
}

/* T-CL-16 and S14e (INTERIM): a member amount of 1 (or 330) is refused by every member with 137, m1 by CCL-7 and
 * the others by CCL-9's INTERIM rule, all before any rebuild; m1 answering balance 1 with the amounts 0 is refused by
 * every member with 141; the honest close pays the host F - 253. */
static void test_tcl16_interim(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint64_t a[NM] = {0, 0, 0, 0};
    for (int v = 0; v < 2; v++) {
        a[0] = v ? 330 : 1;
        honest(&x, a, 82811);              /* even with m1's answer saying the same amount */
        member(&m, 1, 0, 1, 82811);
        CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_7);
        for (uint32_t me = 2; me <= NM; me++) {
            member(&m, me, 0, 1, 82811);
            CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_9);
        }
    }
    /* only CCL-14 can refuse: m1's signed 1, every amount 0 */
    a[0] = 0;
    honest(&x, a, 82811);
    {
        uint8_t rec[200];
        size_t n = answer(1, CHECK, FUND_TXID, 1, 1, 0, rec, sizeof rec);
        set_answer(&x, 1, rec, n);
    }
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, 0, 1, 82811);
        CHECK(run(&m, &x, &cc, &t) == 141 && cc == GZ_CCL_14);
    }
    honest(&x, a, 82811);
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, 0, 1, 82811);
        CHECK(run(&m, &x, &cc, &t) == 0 && t.host_sat == 82558);
    }
}

/* CCL-12 (6.5) and T-CL-18's check half: an unresolved attempt holding m1's partial signature paid it 30,000; m1's b
 * can no longer change while paused, but if its journal said 35,000 it would still refuse (reason 6), so the old
 * close cannot pay it less than its new balance while a new one is signed. */
static void test_cc12(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    gz_close_prior_t pr;
    memset(&pr, 0, sizeof pr);
    pr.amount = 30000;
    memcpy(pr.script, PAYOUT[0], 34);
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    m.prior = &pr; m.n_prior = 1;
    CHECK(run(&m, &x, &cc, &t) == 0);                      /* identical output: signed */
    uint64_t b[NM];
    memcpy(b, VCL1_B, sizeof b); b[0] = 35000;
    honest(&x, b, VCL1_FUNDING);
    member(&m, 1, 35000, 0, VCL1_FUNDING);
    m.prior = &pr; m.n_prior = 1;
    CHECK(run(&m, &x, &cc, &t) == 6 && cc == GZ_CCL_12);
    pr.amount = 35000; pr.script[7] ^= 1;
    CHECK(run(&m, &x, &cc, &t) == 6 && cc == GZ_CCL_12);    /* same amount, another script */
    m.prior = NULL; m.n_prior = 0;
    m.other_round = 1;
    CHECK(run(&m, &x, &cc, &t) == 6 && cc == GZ_CCL_12);
    /* a member with no output: a prior attempt that paid it something differs */
    memset(&pr, 0, sizeof pr); pr.amount = 330;
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 3, 0, 0, VCL1_FUNDING);
    m.prior = &pr; m.n_prior = 1;
    CHECK(run(&m, &x, &cc, &t) == 6);
    pr.amount = 0;
    CHECK(run(&m, &x, &cc, &t) == 0);
}

/* close_check (6.1): the ready subset and the answer's reasons. */
static void test_ready(void)
{
    gz_close_member_t m;
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    CHECK(gz_close_ready(&m) == 0);
    m.epoch_current = 0; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_RESTORED); m.epoch_current = 1;
    m.gate_failed_with_balance = 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_GATE_FAILED); m.gate_failed_with_balance = 0;
    /* the fail-closed gate before balances (audit of #382, M-3): any balance the node records, 1 sat included,
     * answers not ready with its own reason, whatever b the view carries; before the chain and approval reasons.
     * Kills READY_BALANCE_HELD and READY_BALANCE_HELD/one (1 sat), READY_BALANCE_HELD/equal (b = 1) and
     * READY_BALANCE_HELD/late (the tip at the end height). */
    m.recorded_balance = 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_BALANCE_HELD);
    m.b = 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_BALANCE_HELD); m.b = 30000;
    m.tip = m.end_height; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_BALANCE_HELD); m.tip = 500;
    m.recorded_balance = 0; CHECK(gz_close_ready(&m) == 0);
    m.tip = m.end_height; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_LATE); m.tip = 500;
    m.tree_tx_seen = 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_CHAIN); m.tree_tx_seen = 0;
    m.channel_quiet = 0; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_INFLIGHT); m.channel_quiet = 1;
    m.other_round = 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_BUSY); m.other_round = 0;
    m.tip = m.e_life - 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_NOT_APPROVED);
    m.approved = 1; CHECK(gz_close_ready(&m) == 0);
    m.declined = 1; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_NOT_APPROVED); m.declined = 0;
    m.gate_open = 0; CHECK(gz_close_ready(&m) == GZ_CLOSE_A_LOCKED);
}

/* H40 item 10: the host refuses its own proposal unless every amount equals its record and the ready answer. */
static void test_host_check(void)
{
    prop_t x;
    gz_close_member_t f;
    uint32_t who;
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&f, 1, 0, 0, VCL1_FUNDING);
    CHECK(gz_close_host_check(&f, &x.q, VCL1_B, &who) == GZ_CCL_NONE && who == 0);
    uint64_t plan[NM];
    memcpy(plan, VCL1_B, sizeof plan); plan[1] = 12344;
    CHECK(gz_close_host_check(&f, &x.q, plan, &who) == GZ_CCL_14 && who == 2);
    /* m3's answer states 1 against the host's 0 */
    uint8_t rec[200];
    size_t n = answer(3, CHECK, FUND_TXID, 1, 1, 0, rec, sizeof rec);
    set_answer(&x, 3, rec, n);
    CHECK(gz_close_host_check(&f, &x.q, VCL1_B, &who) == GZ_CCL_14 && who == 3);
}

/* ---- revclose1 M1 and L2: the rules no test reached ---- */

/* Nothing was written into `t` (run() fills it with 0xee): a refusal before the rebuild built nothing to sign. */
static int untouched(const gz_close_tx_t *t)
{
    const uint8_t *p = (const uint8_t *)t;
    for (size_t i = 0; i < sizeof *t; i++) if (p[i] != 0xee) return 0;
    return 1;
}

static void wl32t(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) { p[i] = (uint8_t)v; v >>= 8; } }
static void wl64t(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) { p[i] = (uint8_t)v; v >>= 8; } }

/* A close's bytes as section 3 lays them out, written here without the library's builder (for shapes it
 * refuses): the members' outputs (amount 0: none), the host's (host_sat 0: none), the anchor. Its length. */
static size_t raw_close(const gz_close_in_t *in, uint64_t host_sat, uint8_t *tx)
{
    size_t n = 0, k = host_sat != 0;
    for (uint32_t i = 0; i < in->n_members; i++) k += in->amounts[i] != 0;
    wl32t(tx, 3); n = 4;                                   /* version 3 */
    tx[n++] = 1;
    memcpy(tx + n, in->funding_txid, 32); n += 32;
    wl32t(tx + n, in->funding_vout); n += 4;
    tx[n++] = 0;
    wl32t(tx + n, 1); n += 4;                              /* nSequence 1 */
    if (k + 1 < 253) tx[n++] = (uint8_t)(k + 1);
    else { tx[n++] = 0xfd; tx[n++] = (uint8_t)(k + 1); tx[n++] = (uint8_t)((k + 1) >> 8); }
    for (uint32_t i = 0; i < in->n_members; i++) {
        if (!in->amounts[i]) continue;
        wl64t(tx + n, in->amounts[i]); tx[n + 8] = 34; memcpy(tx + n + 9, in->payout_scripts[i], 34); n += 43;
    }
    if (host_sat) { wl64t(tx + n, host_sat); tx[n + 8] = 34; memcpy(tx + n + 9, in->host_script, 34); n += 43; }
    wl64t(tx + n, 240); tx[n + 8] = 4; memcpy(tx + n + 9, "\x51\x02\x4e\x73", 4); n += 13;
    wl32t(tx + n, 0); n += 4;                              /* lock time 0 */
    return n;
}

/* CCL-2 (6.3, records 8 and 10: "the factory's frozen values, unchanged since creation"; revclose1 L2): a proposal
 * under another terms version or digest, or on another funding txid, is refused with 9 by every member before
 * anything is built; under the held terms each signs the close that pays exactly V-CL-1's amounts. */
static void test_cc2_terms(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint8_t s[34];
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, VCL1_B[me - 1], 0, VCL1_FUNDING);
        honest(&x, VCL1_B, VCL1_FUNDING);
        x.p.terms_version = TERMS_VERSION + 1;
        CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2 && untouched(&t));
        x.p.terms_version = TERMS_VERSION - 1;
        CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2 && untouched(&t));
        x.p.terms_version = TERMS_VERSION;
        x.p.terms_digest[31] ^= 1;
        CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2 && untouched(&t));
        x.p.terms_digest[31] ^= 1;
        x.p.funding_txid[0] ^= 1;
        CHECK(run(&m, &x, &cc, &t) == 9 && cc == GZ_CCL_2 && untouched(&t));
        x.p.funding_txid[0] ^= 1;
        CHECK(run(&m, &x, &cc, &t) == 0 && cc == GZ_CCL_NONE && t.host_sat == 761894 && t.fee == 26);
        CHECK(out_amount(&t, 0, s) == 30000 && memcmp(s, PAYOUT[0], 34) == 0);
        CHECK(out_amount(&t, 2, s) == 330 && memcmp(s, PAYOUT[3], 34) == 0);
    }
}

/* "329 for 330" (12.1): a member output of 329 sat would not relay. The host's build refuses it (E_DUST) and pays
 * 330 exactly; the independent reader refuses the bytes of a close paying 329 (CCL-9), from every seat; and every
 * member refuses a proposal paying 329 with 137, even when the paid member's own records and answer say 329. */
static void test_dust_329(void)
{
    gz_close_in_t in;
    gz_close_tx_t t, x;
    prop_t p;
    gz_close_member_t m;
    gz_cc_t cc;
    uint8_t s[34];
    uint64_t a[NM] = {30000, 12345, 0, 329};
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.funding_amount = VCL1_FUNDING;
    in.n_members = NM;
    in.amounts = a;
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_E_DUST && t.len == 0 && t.k == 0);
    a[3] = 330;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK && t.host_sat == 761894 && t.fee == 26);
    CHECK(out_amount(&t, 2, s) == 330 && memcmp(s, PAYOUT[3], 34) == 0);
    /* the same bytes with m4's 330 made 329 and the host's output one more: the sum and the fee kept */
    x = t;
    {
        size_t m4 = 4 + 1 + 41 + 1 + 2 * 43, host = m4 + 43;
        CHECK(x.tx[m4] == 0x4a && x.tx[m4 + 1] == 0x01);
        x.tx[m4] = 0x49;
        x.tx[host] = (uint8_t)(x.tx[host] + 1);
    }
    a[3] = 329;
    CHECK(out_amount(&x, 2, NULL) == 329 && out_amount(&x, 3, NULL) == 761895);
    for (uint32_t me = 0; me <= NM; me++) CHECK(gz_close_shape(x.tx, x.len, &in, me) == GZ_CCL_9);
    a[3] = 330;
    CHECK(gz_close_shape(t.tx, t.len, &in, 4) == GZ_CCL_NONE);
    /* proposals: every seat's records agree on 329 (m4's journal too, as a broken one would) */
    a[3] = 329;
    honest(&p, a, VCL1_FUNDING);
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, a[me - 1], 0, VCL1_FUNDING);
        CHECK(run(&m, &p, &cc, &t) == 137 && cc == GZ_CCL_9 && t.len == 0);
    }
}

/* CCL-7 at the proposal (B-L1): a member whose factory failed the zero-balance gate while holding a balance refuses
 * with 137 before anything is built, though the amount at its position equals its b and every answer agrees. The
 * same member with the gate passed signs the close paying it exactly 12,345. */
static void test_gate_failed_at_proposal(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint8_t s[34];
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 2, 12345, 0, VCL1_FUNDING);
    CHECK(run(&m, &x, &cc, &t) == 0 && out_amount(&t, 1, s) == 12345 && memcmp(s, PAYOUT[1], 34) == 0);
    m.gate_failed_with_balance = 1;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_7 && untouched(&t));
}

/* The fail-closed gate before balances (second-opinion audit of #382, M-3; of the exit engine, F-cl-1). The node
 * fills b and "channel quiet" with constants until the close reads the channel (closeslot.c view_of), so a member
 * for which the node records any balance signs no close: C40 refuses first, with its own check GZ_CCL_BALANCE and
 * abort 137, and builds nothing. It refuses even a close that pays the recorded balance exactly (the constants
 * prove nothing about it), and an INTERIM close that pays the member 0, the case that would lose the balance.
 * Kills CCL_BALANCE_HELD and CCL_BALANCE_HELD/equal (the amount the close pays), CCL_BALANCE_HELD/one (1 sat),
 * CCL_BALANCE_HELD/interim (the INTERIM view) and CCL_BALANCE_HELD/behind-ccl7 (the last check). */
static void test_balance_held_at_proposal(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint8_t s[34];
    uint64_t z[NM] = {0, 0, 0, 0};
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 2, 12345, 0, VCL1_FUNDING);
    CHECK(m.recorded_balance == 0);
    CHECK(run(&m, &x, &cc, &t) == 0 && out_amount(&t, 1, s) == 12345 && memcmp(s, PAYOUT[1], 34) == 0);
    m.recorded_balance = 12345;                      /* even the amount the close pays */
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_BALANCE && untouched(&t));
    m.recorded_balance = 1;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_BALANCE && untouched(&t));
    m.recorded_balance = UINT64_MAX;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_BALANCE && untouched(&t));
    /* the latent loss itself: an INTERIM view (b = 0, every amount 0) of a member that holds 5,000 sat */
    honest(&x, z, 82811);
    member(&m, 2, 0, 1, 82811);
    CHECK(run(&m, &x, &cc, &t) == 0);                /* with nothing recorded the close paying it 0 is signed */
    m.recorded_balance = 5000;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_BALANCE && untouched(&t));
    /* it is the first content refusal: a proposal that also fails CCL-7 is refused for the balance */
    m.b = 7;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_BALANCE && untouched(&t));
}

/* CCL-8 with b = 0: the host's script equal to the member's own payout script is refused (137) even when the host's
 * output is omitted, so that no output pays that script at all. In V-CL-1 m3 has b = 0; a funding of 43,270 leaves
 * the host a share of 329 (fee 26 at k = 4): omitted, the fee 355. m3 refuses; m1, whose script it is not, signs the
 * close that pays exactly 30,000, 12,345 and 330 and no host output. With the host's output present m3 refuses too. */
static void test_cc8_host_own_b0(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    uint8_t s[34];
    const uint64_t F = 30000 + 12345 + 330 + 240 + 26 + 329;
    honest(&x, VCL1_B, F);
    memcpy(x.host_script, PAYOUT[2], 34);
    member(&m, 3, 0, 0, F);
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_8);
    member(&m, 1, 30000, 0, F);
    CHECK(run(&m, &x, &cc, &t) == 0 && !t.host_output && t.k == 3 && t.fee == 355);
    CHECK(out_amount(&t, 0, s) == 30000 && memcmp(s, PAYOUT[0], 34) == 0);
    CHECK(out_amount(&t, 1, s) == 12345 && memcmp(s, PAYOUT[1], 34) == 0);
    CHECK(out_amount(&t, 2, s) == 330 && memcmp(s, PAYOUT[3], 34) == 0);
    CHECK(out_amount(&t, 3, s) == 240);
    /* the host's script its own, the host's output present */
    honest(&x, VCL1_B, VCL1_FUNDING);
    memcpy(x.host_script, PAYOUT[2], 34);
    member(&m, 3, 0, 0, VCL1_FUNDING);
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_8);
    /* the honest host script: m3 signs, nothing paid to it */
    honest(&x, VCL1_B, F);
    member(&m, 3, 0, 0, F);
    CHECK(run(&m, &x, &cc, &t) == 0 && !t.host_output && t.fee == 355);
}

/* CCL-8's count: two outputs paying the member's script, both of b (m2's script made m1's, m2's amount m1's): the
 * reader refuses at CCL-8 for m1, at CCL-9 for the others. */
static void test_cc8_two_outputs(void)
{
    uint8_t ps[NM][34];
    uint64_t a[NM] = {30000, 30000, 0, 330};
    gz_close_in_t in;
    gz_close_tx_t t;
    memcpy(ps, PAYOUT, sizeof ps);
    memcpy(ps[1], PAYOUT[0], 34);
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.funding_amount = VCL1_FUNDING;
    in.n_members = NM;
    in.amounts = a;
    in.payout_scripts = (const uint8_t (*)[34])ps;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(gz_close_shape(t.tx, t.len, &in, 1) == GZ_CCL_8);
    CHECK(gz_close_shape(t.tx, t.len, &in, 3) == GZ_CCL_9);
    CHECK(gz_close_shape(t.tx, t.len, &in, 4) == GZ_CCL_9);
}

/* CCL-10's floor (12.1: "rate >= R - 1"): the rate is at least max(R, 100, min_tree_feerate). With R and the
 * member's own floor at 50, 99 is refused and 100 signed (fee 26); with its own floor at 200, 199 is refused and 200
 * signed: fee 51, the host 761,869; with R at 300, 299 is refused and 300 signed: fee 76, the host 761,844. */
static void test_cc10_floor(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc;
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 1, 30000, 0, VCL1_FUNDING);
    m.exit_feerate = 50; m.min_tree_feerate = 50;
    x.q.cp.feerate = 99;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_10 && untouched(&t));
    x.q.cp.feerate = 100;
    CHECK(run(&m, &x, &cc, &t) == 0 && t.fee == 26 && t.host_sat == 761894);
    m.min_tree_feerate = 200;
    x.q.cp.feerate = 199;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_10 && untouched(&t));
    x.q.cp.feerate = 200;
    CHECK(run(&m, &x, &cc, &t) == 0 && t.fee == 51 && t.host_sat == 761869);
    m.min_tree_feerate = 100; m.exit_feerate = 300;
    x.q.cp.feerate = 299;
    CHECK(run(&m, &x, &cc, &t) == 137 && cc == GZ_CCL_10 && untouched(&t));
    x.q.cp.feerate = 300;
    CHECK(run(&m, &x, &cc, &t) == 0 && t.fee == 76 && t.host_sat == 761844);
}

/* CCL-14 as gz_close_attested states it (exposed for the host and the tests): member me's own answer must state its
 * b; the host's read (me 0) has no own answer; in an INTERIM factory every balance is 0, so the host's own check
 * (H40 item 10) refuses a plan paying a member there even when the answers agree with it. */
static void test_attested_rules(void)
{
    prop_t x;
    gz_close_member_t m;
    uint32_t who = 9;
    honest(&x, VCL1_B, VCL1_FUNDING);
    member(&m, 2, 12345, 0, VCL1_FUNDING);
    CHECK(gz_close_attested(&m, &x.q, 2) == 1);
    m.b = 12346;
    CHECK(gz_close_attested(&m, &x.q, 2) == 0);
    CHECK(gz_close_attested(&m, &x.q, 0) == 1);
    /* one amount fewer than members, the missing one the last member's 0: not attested */
    {
        const uint64_t b2[NM] = {30000, 12345, 330, 0};
        honest(&x, b2, VCL1_FUNDING);
        member(&m, 1, 30000, 0, VCL1_FUNDING);
        CHECK(gz_close_attested(&m, &x.q, 1) == 1);
        x.q.cp.n_amounts = NM - 1;
        CHECK(gz_close_attested(&m, &x.q, 1) == 0 && gz_close_attested(&m, &x.q, 0) == 0);
    }
    uint64_t a[NM] = {1, 0, 0, 0};
    honest(&x, a, 82811);
    member(&m, 1, 0, 1, 82811);
    CHECK(gz_close_attested(&m, &x.q, 0) == 0);
    CHECK(gz_close_host_check(&m, &x.q, a, &who) == GZ_CCL_14 && who == 1);
    a[0] = 0;
    honest(&x, a, 82811);
    CHECK(gz_close_host_check(&m, &x.q, a, &who) == GZ_CCL_NONE && who == 0);
    /* a not-ready answer (it states no balance, so reads as 0) does not attest a 0 in record 90: every member of the
     * INTERIM factory refuses with 141, nothing built; the host's own check names m2 */
    {
        gz_close_answer_t na;
        gz_close_tx_t t;
        gz_cc_t cc;
        uint8_t rec[200], d[32], sig[64];
        char l[64];
        memset(&na, 0, sizeof na);
        memcpy(na.check_id, CHECK, 32);
        na.reason = GZ_CLOSE_A_INFLIGHT;
        gz_close_outpoint(FUND_TXID, 1, na.funding);
        size_t n = gz_close_answer_encode(&na, rec, sizeof rec);
        CHECK(n > 0);
        gz_rmsg_hash(GZ_KIND_CLOSE_ANSWER, SCOPE, rec, n, d);
        contribution_label(2, l, sizeof l);
        test_sign(l, d, sig);
        gz_rmsg_wr_t w;
        gz_rmsg_wr_init(&w, rec + n, sizeof rec - n);
        gz_rmsg_put(&w, 240, sig, 64);
        set_answer(&x, 2, rec, n + w.n);
        for (uint32_t me = 1; me <= NM; me++) {
            member(&m, me, 0, 1, 82811);
            CHECK(run(&m, &x, &cc, &t) == 141 && cc == GZ_CCL_14 && untouched(&t));
        }
        CHECK(gz_close_host_check(&m, &x.q, a, &who) == GZ_CCL_14 && who == 2);
    }
}

/* CCL-11 in the reader. (12.1's "V <= 10,001" is no mutant any count of outputs reaches: V is 81 + 43k, two more
 * from k = 252, so 9,971 at k = 230 and 10,014 at 231.) Bytes of 230 members and a host output (k = 231), written
 * here since the builder refuses them, are refused with CCL-11; the same 230 members with no host output (k = 230)
 * pass. The writer is first checked against the builder on V-CL-1, byte for byte. */
static void test_shape_size(void)
{
    static uint64_t a[GZ_CLOSE_MAX_MEMBERS];
    static uint8_t ps[GZ_CLOSE_MAX_MEMBERS][34];
    static uint8_t raw[GZ_CLOSE_MAX_TX + 64];
    gz_close_in_t in;
    gz_close_tx_t t;
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.funding_amount = VCL1_FUNDING;
    in.n_members = NM;
    in.amounts = VCL1_B;
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    CHECK(raw_close(&in, 761894, raw) == t.len && memcmp(raw, t.tx, t.len) == 0);
    for (uint32_t i = 0; i < GZ_CLOSE_MAX_MEMBERS; i++) {
        a[i] = 1000;
        ps[i][0] = 0x51; ps[i][1] = 0x20; memset(ps[i] + 2, 0, 32); ps[i][2] = (uint8_t)i; ps[i][3] = (uint8_t)(i >> 8); ps[i][4] = 1;
    }
    in.amounts = a;
    in.payout_scripts = (const uint8_t (*)[34])ps;
    in.n_members = GZ_CLOSE_MAX_MEMBERS;
    in.funding_amount = 230u * 1000u + 240u + 1002u + 50000u;   /* k = 231: V 10,014, fee 1,002 */
    size_t n = raw_close(&in, 50000, raw);
    CHECK(n == 4 + 1 + 41 + 1 + 43u * 231u + 13 + 4 && gz_close_vsize(231) == 10014);
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_E_SIZE);
    for (uint32_t me = 0; me <= 2; me++) CHECK(gz_close_shape(raw, n, &in, me) == GZ_CCL_11);
    in.funding_amount = 230u * 1000u + 240u + 998u + 100u;      /* k = 230, no host output */
    n = raw_close(&in, 0, raw);
    CHECK(gz_close_shape(raw, n, &in, 1) == GZ_CCL_NONE);
}

/* CCL-10 with the host's output omitted, read from bytes the builder would not write: the fee one below its rule
 * (12 at k = 1, the rule 13) is refused; exactly the rule with no share passes; a share of exactly 330 left as fee
 * (the host's output owed at 330: fee 17 at k = 2) is refused, one of 329 passes. m1 is paid exactly 50,000. */
static void test_shape_omitted_fee(void)
{
    static uint8_t raw[1024];
    uint64_t a[1] = {50000};
    gz_close_in_t in;
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.n_members = 1;
    in.amounts = a;
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    const uint64_t fee[4] = {12, 13, 17 + 330, 17 + 329};
    const gz_cc_t want[4] = {GZ_CCL_10, GZ_CCL_NONE, GZ_CCL_10, GZ_CCL_NONE};
    for (int i = 0; i < 4; i++) {
        in.funding_amount = 50000 + 240 + fee[i];
        size_t n = raw_close(&in, 0, raw);
        CHECK(n == 4 + 1 + 41 + 1 + 43 + 13 + 4 && raw[47] == 0x50 && raw[48] == 0xc3);   /* 50,000 to m1 */
        CHECK(gz_close_shape(raw, n, &in, 1) == want[i]);
    }
}

/* CCL-6's outpoint, anchor, host output and "nothing else", each changed alone in V-CL-1's bytes with every
 * other rule still met: refused 6 by each member that would sign the bytes it was built from. */
static void test_shape_outputs(void)
{
    gz_close_in_t in, in3;
    gz_close_tx_t t, x;
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, FUND_TXID, 32);
    in.funding_vout = 1;
    in.funding_amount = VCL1_FUNDING;
    in.n_members = NM;
    in.amounts = VCL1_B;
    in.payout_scripts = (const uint8_t (*)[34])PAYOUT;
    memcpy(in.host_script, HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &t) == GZ_CLOSE_OK);
    const size_t outs = 4 + 1 + 41 + 1, anchor = t.len - 4 - 13, host_at = anchor - 43;
    for (uint32_t me = 0; me <= NM; me++) CHECK(gz_close_shape(t.tx, t.len, &in, me) == GZ_CCL_NONE);
    /* the funding txid right, its vout 0 or 2 */
    for (uint8_t v = 0; v <= 2; v += 2) {
        x = t; x.tx[5 + 32] = v;
        for (uint32_t me = 0; me <= NM; me++) CHECK(gz_close_shape(x.tx, x.len, &in, me) == GZ_CCL_6);
    }
    /* the anchor's 240 kept, its script another of four bytes */
    x = t; x.tx[anchor + 9 + 3] ^= 1; CHECK(gz_close_shape(x.tx, x.len, &in, 1) == GZ_CCL_6);
    /* the host's amount kept, its script another P2TR key: the host's share paid to someone else */
    x = t; x.tx[host_at + 9 + 7] ^= 1;
    CHECK(x.tx[host_at + 8] == 34 && x.tx[host_at + 9] == 0x51 && x.tx[host_at + 10] == 0x20);
    for (uint32_t me = 0; me <= NM; me++) CHECK(gz_close_shape(x.tx, x.len, &in, me) == GZ_CCL_6);
    /* a 330-sat P2TR output more before the anchor, the funding raised by it and the fee its 43 bytes add
     * (k 5: v 296, fee 30 at 0.1 sat/vB): every other rule met, refused for the extra output alone */
    in3 = in; in3.funding_amount = VCL1_FUNDING + 330 + 4;
    CHECK(gz_close_vsize(5) == 296);
    memcpy(x.tx, t.tx, anchor);
    x.tx[outs - 1] = (uint8_t)(t.tx[outs - 1] + 1);
    memcpy(x.tx + anchor, t.tx + host_at, 43);
    wl64t(x.tx + anchor, 330); x.tx[anchor + 9 + 7] ^= 1;
    memcpy(x.tx + anchor + 43, t.tx + anchor, 13 + 4);
    x.len = t.len + 43;
    for (uint32_t me = 0; me <= NM; me++) CHECK(gz_close_shape(x.tx, x.len, &in3, me) == GZ_CCL_6);
}

#ifdef GZ_AX_TEST_DROP
/* spec/safety-rule.md 3b and 3b.1 (reviews a M1, b M-1): the register compiled without AX-21, the withheld co-signed
 * close (ctest ax_drop_close_21, a test build only). The honest close every member signs in the full build
 * (test_honest_design2, test_honest_interim) is refused at C40 first, for the family, nothing built to sign. */
static void test_ax_drop(void)
{
    prop_t x;
    gz_close_member_t m;
    gz_close_tx_t t;
    gz_cc_t cc = GZ_CCL_NONE;
    honest(&x, VCL1_B, VCL1_FUNDING);
    for (uint32_t me = 1; me <= NM; me++) {
        member(&m, me, VCL1_B[me - 1], 0, VCL1_FUNDING);
        CHECK(run(&m, &x, &cc, &t) == GZ_CLOSE_R_INVALID && cc == GZ_CCL_AX);
        CHECK(t.len == 0 || t.tx[0] == 0xee);              /* nothing built */
    }
    CHECK(gz_close_member_check(NULL, &x.q, &t, &cc) == GZ_CLOSE_R_INVALID && cc == GZ_CCL_AX);   /* first */
}
#endif

int main(void)
{
    setup();
#ifdef GZ_AX_TEST_DROP
    RUN_COUNTED(test_ax_drop);
    return check_done();
#endif
    RUN_COUNTED(test_vsize);
    RUN_COUNTED(test_vcl2);
    RUN_COUNTED(test_vcl1);
    RUN_COUNTED(test_vcl3);
    RUN_COUNTED(test_host_omitted);
    RUN_COUNTED(test_shape_rows);
    RUN_COUNTED(test_codecs);
    RUN_COUNTED(test_honest_design2);
    RUN_COUNTED(test_honest_interim);
    RUN_COUNTED(test_vcl4_member);
    RUN_COUNTED(test_cc4);
    RUN_COUNTED(test_tcl17);
    RUN_COUNTED(test_tcl16_interim);
    RUN_COUNTED(test_cc12);
    RUN_COUNTED(test_ready);
    RUN_COUNTED(test_host_check);
    RUN_COUNTED(test_cc2_terms);
    RUN_COUNTED(test_dust_329);
    RUN_COUNTED(test_gate_failed_at_proposal);
    RUN_COUNTED(test_balance_held_at_proposal);
    RUN_COUNTED(test_cc8_host_own_b0);
    RUN_COUNTED(test_cc8_two_outputs);
    RUN_COUNTED(test_cc10_floor);
    RUN_COUNTED(test_attested_rules);
    RUN_COUNTED(test_shape_size);
    RUN_COUNTED(test_shape_omitted_fee);
    RUN_COUNTED(test_shape_outputs);
    return check_done();
}

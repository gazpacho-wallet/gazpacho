/* Discovery, piece 1: the listing and the withdrawal (spec/discovery.md 5, 9;
 * 07-discovery.md 13, design C row). Vectors D2, D2t, D4, D4w, D4x, the
 * largest listing, D6 (content), D11 and D23 of section 20, and the [C]
 * tests of section 21 that concern a listing on its own: 1 to 3 (encoding),
 * 6 to 10 and 12 (listing and withdrawal), 22 to 25 (anchors), and
 * 11's second half (a withdrawal told apart by content). Hostile first:
 * 07-discovery.md 5.3's D3 (a listing that fails a check), D5 (a
 * withdrawal), D6 (a replay) each have their own function.
 *
 * Signatures are real BIP 340 signatures by the test keys of terms.md 11
 * (auxiliary randomness 32 zero bytes, so they equal the published bytes),
 * but this program makes none: the module signs nothing, and neither do its
 * tests (the signer boundary, docs/notes/signer.md 7.1). Every key and every
 * signature comes from disc_sigs.h, written by tools/disc-vectors.py, where
 * signing for vectors happens; a missing one is printed as a NEED line and
 * fails the run. Verification and the BIP 86 tweak check use public-key
 * operations only. The chain view is a table. No network. */
#include "../check.h"
#include <stdlib.h>
#include <string.h>
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include "gazpacho/listing.h"
#include "gazpacho/tree_import.h"
#include "../../core/tree/internal.h"
#include "disc_sigs.h"

/* ------------------------------------------------------------ vectors */

static const char *T1_OUTER =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02"
    "00030e08000000006af501801001001204000075301404000927c016040000ea"
    "6018090004000300100104031a04000000901c04000000241e08000000000001"
    "86a02004000000642201004010000000000000000000000000000007d0421000"
    "0000000000000000000000000003e84410000000000000006400000000000009"
    "c4";
static const char *T1_DIGEST = "75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2";
static const char *HOST_PUB = "02b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473349156";
/* D2 */
static const char *D2_Q = "7623edf9580bec93335131c7e0d085ba224d2c0a74566ba105654049d0b5b137";
static const char *D2_DIGEST = "cd85b08e27342c96496fe3b24687dc9526589452467a6acd0bd4bee43d6138d0";
static const char *D2_ANCHOR =
    "0424151f73e48f9bc78a94686e9aeb373dcba70e326588a4262b993cb40de4c7"
    "11c1000000000604000470c00840dc45f44c60d5a3e849471f1f02d487ac13d1"
    "1351876ee006a9c17741f0dd4442b69da472d6c32638fa51ab16679102e72788"
    "4f0d961f21a8669695d95e5a555f";
/* D2t */
static const char *D2T_P = "423c865efd3497f92d6cc83ce2a3b9bd29c5897209d16f5f7e845a6a8945c3e8";
static const char *D2T_T = "0836d29656ac7504c2e4513978e1a3927484a699b5a4b6deaa62bc4b75682380";
static const char *D2T_Q = "b8bfc1f0f719dafc839d391db8204079bc39920bdb622a08c52b2afca3a224e2";
static const char *D2T_SIG = "f4da16fec68afb7745bc746e9f31c4cef70a26b6db9b59dcc0ae69167e52feaa"
                             "21d6fb7cf5343f0ba4671e856be31a8bcbaed136bcfd2af69368a412172434a3";
/* D4: the parts around T1's outer record and D2's anchor value. */
static const char *D4_HEAD = "022102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e347334915604e1";
static const char *D4_MID = "060400046cd0080400046d600a6e";
static const char *D4_TAIL = "f04011f57a568a04f5ad16628447aff60954aedc6be72c005fb57a44612609cf"
                             "b248ef5cd0ee86a5962c49c84707af3d86b85b6f31f4255b40c20229d7074a78ba9d";
static const char *D4_DIGEST = "c31b4bc7a6db26eabb8c8e3e7c92149214ab364aab7fc2a5c238fb5f16d08b06";
/* D4w */
static const char *D4W =
    "022102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473"
    "349156042075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb84314196"
    "59f0a424f2060400046cdaf0405d1c793658586b9d9cf4e046fa7ebcf16652ff"
    "ead9b4b1f6686ccdf26c067f663c6988f3cc01e2c036a633791760ebcb794379"
    "1d345d6edcb4d620203a9f147e";
static const char *D4W_DIGEST = "efdc71259cbe1859882392cc0a8329a2f3012b05c2d94465e38335139a7feb98";
/* D4x: expiry start + 1,009, validly signed. */
static const char *D4X_SIG = "9005404e1095d98411d04d23747e14fced6d82c8ea62519e4722657cc6760c1f"
                             "607ef336768ac24d734d1cf11c8e5904a1e8b5afe9089bbfb577e52626d6c263";

#define TIP 290000u
#define START TIP
#define EXPIRY (TIP + 144u)
#define VALID_UNTIL (TIP + 1008u)
#define WD_HEIGHT (TIP + 10u)
#define NOW 1790000000ull   /* before T1's deadline, 1,794,441,600 */

/* ------------------------------------------------------------ helpers */

static size_t unhex(const char *h, uint8_t *out, size_t cap)
{
    size_t n = strlen(h) / 2, i;
    if (n > cap) abort();
    for (i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1) abort();
        out[i] = (uint8_t)v;
    }
    return n;
}

static int eqhex(const uint8_t *b, size_t n, const char *h)
{
    uint8_t x[6000];
    size_t m = unhex(h, x, sizeof x);
    return m == n && memcmp(b, x, n) == 0;
}

static secp256k1_context *CTX;
static gz_tree_crypto_t CRYPTO;

typedef struct { char label[48]; uint8_t pub[33]; uint8_t x[32]; } tkey_t;

static int MISSING;   /* keys and signatures disc_sigs.h lacks (NEED lines printed) */

static void tohex(const uint8_t *b, size_t n, char *out)
{
    static const char *H = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) { out[2 * i] = H[b[i] >> 4]; out[2 * i + 1] = H[b[i] & 15]; }
    out[2 * n] = 0;
}

/* terms.md 11's test key named `label`: its public key from disc_sigs.h. */
static tkey_t test_key(const char *label)
{
    tkey_t k;
    size_t i;
    memset(&k, 0, sizeof k);
    snprintf(k.label, sizeof k.label, "%s", label);
    for (i = 0; DISC_KEYS[i].label; i++)
        if (strcmp(DISC_KEYS[i].label, label) == 0) {
            unhex(DISC_KEYS[i].pub, k.pub, 33);
            memcpy(k.x, k.pub + 1, 32);
            return k;
        }
    printf("NEED-KEY\t%s\n", label);
    fflush(stdout);
    MISSING++;
    k.pub[0] = 2;
    return k;
}

/* The signature by `k` over `msg`, from disc_sigs.h (made by
 * tools/disc-vectors.py, never here). A miss prints a NEED line and leaves a
 * signature of zeros, which verifies under no key. */
static void schnorr(const tkey_t *k, const uint8_t msg[32], uint8_t sig[64])
{
    char hx[65];
    size_t i;
    tohex(msg, 32, hx);
    for (i = 0; DISC_SIGS[i].label; i++)
        if (strcmp(DISC_SIGS[i].label, k->label) == 0 && strcmp(DISC_SIGS[i].digest, hx) == 0) {
            unhex(DISC_SIGS[i].sig, sig, 64);
            return;
        }
    printf("NEED-SIG\t%s\t%s\n", k->label, hx);
    fflush(stdout);
    MISSING++;
    memset(sig, 0, 64);
}

static void th(const char *tag, const uint8_t *b, size_t n, uint8_t out[32])
{
    tr_sha256_t s;
    tr_tagged_init(&s, tag);
    tr_sha256_write(&s, b, n);
    tr_sha256_done(&s, out);
}

static tkey_t HOST, OTHER, COIN, COIN86;   /* COIN86: D2t's output key Q (the tweaked internal key) */
static uint8_t CHAIN[32];

/* The chain view: a table of coins, and how often it was asked. */
typedef struct { uint8_t op[36]; gz_disc_coin_t c; } fcoin_t;
static fcoin_t COINS[64];
static int N_COINS, CHAIN_CALLS, CHAIN_DOWN;

static int fchain(void *ctx, const uint8_t op[36], gz_disc_coin_t *out)
{
    int i;
    (void)ctx;
    CHAIN_CALLS++;
    if (CHAIN_DOWN) return 0;
    for (i = 0; i < N_COINS; i++)
        if (memcmp(COINS[i].op, op, 36) == 0) { *out = COINS[i].c; return 1; }
    return 0;
}

static gz_disc_chain_t CHAINV = {NULL, fchain};

static fcoin_t *put_coin(const uint8_t op[36], const uint8_t q[32], uint64_t value, uint32_t conf, int spent)
{
    fcoin_t *f = NULL;
    int i;
    for (i = 0; i < N_COINS; i++)
        if (memcmp(COINS[i].op, op, 36) == 0) f = &COINS[i];
    if (!f) { if (N_COINS == 64) abort(); f = &COINS[N_COINS++]; }
    memset(f, 0, sizeof *f);
    memcpy(f->op, op, 36);
    f->c.script[0] = 0x51; f->c.script[1] = 0x20;
    memcpy(f->c.script + 2, q, 32);
    f->c.script_len = 34;
    f->c.value_sat = value;
    f->c.confirmations = conf;
    f->c.spent = spent;
    return f;
}

static uint8_t D2_OP[36];

static gz_disc_ctx_t ctx_default(void)
{
    gz_disc_ctx_t c;
    memset(&c, 0, sizeof c);
    memcpy(c.chain, CHAIN, 32);
    c.policy.slice1 = 1;
    c.crypto = &CRYPTO;
    c.chain_view = &CHAINV;
    return c;
}

/* A test TLV writer, independent of the module's. */
typedef struct { uint8_t b[8000]; size_t n; } buf_t;

static void put_bigsize(buf_t *o, uint64_t v)
{
    if (v < 0xfd) { o->b[o->n++] = (uint8_t)v; return; }
    if (v <= 0xffff) { o->b[o->n++] = 0xfd; o->b[o->n++] = (uint8_t)(v >> 8); o->b[o->n++] = (uint8_t)v; return; }
    o->b[o->n++] = 0xfe;
    o->b[o->n++] = (uint8_t)(v >> 24); o->b[o->n++] = (uint8_t)(v >> 16);
    o->b[o->n++] = (uint8_t)(v >> 8); o->b[o->n++] = (uint8_t)v;
}

static void put(buf_t *o, uint64_t type, const uint8_t *v, size_t len)
{
    put_bigsize(o, type);
    put_bigsize(o, len);
    memcpy(o->b + o->n, v, len);
    o->n += len;
}

static void put32(buf_t *o, uint64_t type, uint32_t x)
{
    uint8_t v[4] = {(uint8_t)(x >> 24), (uint8_t)(x >> 16), (uint8_t)(x >> 8), (uint8_t)x};
    put(o, type, v, 4);
}

/* Append record 240: `k`'s signature over TH(tag, what is in `o`). */
static void seal(buf_t *o, const char *tag, const tkey_t *k)
{
    uint8_t dg[32], sig[64];
    th(tag, o->b, o->n, dg);
    schnorr(k, dg, sig);
    put(o, 240, sig, 64);
}

/* The module's two steps, with `k`'s signature handed in between. */
static gz_disc_err_t build_listing(const gz_disc_listing_in_t *in, const tkey_t *k, uint8_t *out, size_t cap,
                                   size_t *len)
{
    uint8_t dg[32], sig[64];
    size_t bl = 7;
    gz_disc_err_t e = gz_disc_listing_prepare(in, out, cap, &bl, dg);
    *len = 0;
    if (e != GZ_DISC_OK) return e;
    schnorr(k, dg, sig);
    return gz_disc_listing_seal(out, cap, bl, sig, &CRYPTO, len);
}

static gz_disc_err_t build_withdrawal(const tkey_t *k, const uint8_t id[32], uint32_t height, uint8_t *out,
                                      size_t cap, size_t *len)
{
    uint8_t dg[32], sig[64];
    size_t bl = 7;
    gz_disc_err_t e = gz_disc_withdrawal_prepare(k->pub, id, height, &CRYPTO, out, cap, &bl, dg);
    *len = 0;
    if (e != GZ_DISC_OK) return e;
    schnorr(k, dg, sig);
    return gz_disc_withdrawal_seal(out, cap, bl, sig, &CRYPTO, len);
}

static gz_disc_err_t build_anchor(const uint8_t host[33], const uint8_t op[36], uint32_t until, const tkey_t *coin,
                                  uint8_t *out, size_t cap, size_t *len)
{
    uint8_t dg[32], sig[64];
    gz_disc_anchor_digest(CHAIN, host, op, until, dg);
    schnorr(coin, dg, sig);
    return gz_disc_coin_anchor_build(CHAIN, host, op, until, coin->x, sig, &CRYPTO, out, cap, len);
}

/* An outer record: T1 with another host key, salt (seed), profile or deadline. */
typedef struct { const uint8_t *host; int salt; int profile; uint64_t deadline; } outer_opts_t;

static size_t mk_outer(const outer_opts_t *op, uint8_t *out, size_t cap)
{
    gz_terms_outer_t o;
    uint8_t t1[512];
    size_t n = unhex(T1_OUTER, t1, sizeof t1);
    if (gz_terms_parse_outer(t1, n, &o) != GZ_TERMS_OK) abort();
    if (op && op->host) memcpy(o.host_key, op->host, 33);
    if (op && op->salt) {
        uint8_t h[32];
        char s[32];
        snprintf(s, sizeof s, "salt %d", op->salt);
        tr_sha256((const uint8_t *)s, strlen(s), h);
        memcpy(o.lobby_salt, h, 16);
    }
    if (op && op->profile) o.profile = (uint8_t)op->profile;
    if (op && op->deadline) o.deadline = op->deadline;
    n = gz_terms_encode_outer(&o, out, cap);
    if (!n) abort();
    return n;
}

/* A listing put together by hand (so a test can break any part of it). */
typedef struct {
    const tkey_t *signer;            /* who signs (default HOST) */
    const uint8_t *host_key;        /* record 2 (default the signer's) */
    const uint8_t *outer; size_t outer_len;  /* default T1 */
    uint32_t start, expiry;
    const uint8_t *anchor; size_t anchor_len;
    int odd11;                      /* add an unknown odd record 11 */
} lst_t;

static void mk_listing(const lst_t *l, buf_t *o)
{
    uint8_t t1[512];
    const tkey_t *k = l->signer ? l->signer : &HOST;
    const uint8_t *outer = l->outer;
    size_t outer_len = l->outer_len;
    if (!outer) { outer_len = unhex(T1_OUTER, t1, sizeof t1); outer = t1; }
    o->n = 0;
    put(o, 2, l->host_key ? l->host_key : k->pub, 33);
    put(o, 4, outer, outer_len);
    put32(o, 6, l->start);
    put32(o, 8, l->expiry);
    if (l->anchor) put(o, 10, l->anchor, l->anchor_len);
    if (l->odd11) { static const uint8_t z[3] = {1, 2, 3}; put(o, 11, z, 3); }
    seal(o, "gazpacho/listing", k);
}

static void mk_withdrawal(const tkey_t *k, const uint8_t id[32], uint32_t height, buf_t *o)
{
    o->n = 0;
    put(o, 2, k->pub, 33);
    put(o, 4, id, 32);
    put32(o, 6, height);
    seal(o, "gazpacho/withdrawal", k);
}

/* A coin anchor for `host` on `op`, signed by the key with secret `coin`. */
static size_t mk_anchor(const uint8_t host[33], const uint8_t op[36], uint32_t until, const tkey_t *coin, uint8_t *out)
{
    uint8_t dg[32], sig[64];
    buf_t o;
    o.n = 0;
    gz_disc_anchor_digest(CHAIN, host, op, until, dg);
    schnorr(coin, dg, sig);
    put(&o, 4, op, 36);
    put32(&o, 6, until);
    put(&o, 8, sig, 64);
    memcpy(out, o.b, o.n);
    return o.n;
}

static void outpoint(const char *label, uint32_t index, uint8_t op[36])
{
    tr_sha256((const uint8_t *)label, strlen(label), op);
    op[32] = (uint8_t)(index >> 24); op[33] = (uint8_t)(index >> 16);
    op[34] = (uint8_t)(index >> 8); op[35] = (uint8_t)index;
}

static void reset_chain(void)
{
    N_COINS = 0;
    CHAIN_DOWN = 0;
    put_coin(D2_OP, COIN.x, 100000, 10, 0);
}

static gz_disc_reader_t RD;   /* large: static */

static void reader(void)
{
    gz_disc_ctx_t c = ctx_default();
    reset_chain();
    if (gz_disc_reader_init(&RD, &c) != GZ_DISC_OK) abort();
}

static size_t shown(uint32_t tip, gz_disc_entry_t *out, size_t cap)
{
    size_t total = 0, n = gz_disc_reader_shown(&RD, tip, NOW, out, cap, &total);
    if (n != total && total <= cap) abort();
    return total;
}

static uint8_t T1[512];
static size_t T1N;
static uint8_t D4[600], D4W_B[160];
static size_t D4N, D4WN;

/* ------------------------------------------------------------ vectors */

/* Section 21 test 1: D2, D2t, D4, D4w encode to exactly the published bytes;
 * digests and signatures match. Built through the builders and the signer. */
static void test_vectors(void)
{
    uint8_t a[700], dg[32], b[5000], t1d[32], P[32];
    size_t n = 0, m;
    gz_disc_listing_in_t in;
    gz_disc_listing_t l;
    gz_disc_withdrawal_t w;
    gz_disc_anchor_t an;
    secp256k1_xonly_pubkey xo;
    secp256k1_pubkey tw;
    tkey_t internal = test_key("host coin internal");
    uint8_t sig[64], q33[33];
    size_t bl = 0, ql = 33;

    CHECK(eqhex(HOST.pub, 33, HOST_PUB));
    CHECK(eqhex(COIN.x, 32, D2_Q));
    gz_terms_outer_digest(T1, T1N, t1d);
    CHECK(eqhex(t1d, 32, T1_DIGEST));
    /* D2 */
    gz_disc_anchor_digest(CHAIN, HOST.pub, D2_OP, VALID_UNTIL, dg);
    CHECK(eqhex(dg, 32, D2_DIGEST));
    CHECK(build_anchor(HOST.pub, D2_OP, VALID_UNTIL, &COIN, a, sizeof a, &n) == GZ_DISC_OK);
    CHECK(eqhex(a, n, D2_ANCHOR) && n == 110);
    CHECK(gz_disc_anchor_parse(a, n, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANCHOR_COIN &&
          an.valid_until == VALID_UNTIL && memcmp(an.outpoint, D2_OP, 36) == 0);
    /* D2's allowances at the signet unit. */
    CHECK(gz_disc_allowance(2499, GZ_DISC_UNIT_SIGNET) == 0);
    CHECK(gz_disc_allowance(2500, GZ_DISC_UNIT_SIGNET) == 1);   /* Kills disc-allowance-quarter. */   /* Kills disc-allowance-floor. */
    CHECK(gz_disc_allowance(19999, GZ_DISC_UNIT_SIGNET) == 1);
    CHECK(gz_disc_allowance(20000, GZ_DISC_UNIT_SIGNET) == 2);
    CHECK(gz_disc_allowance(100000, GZ_DISC_UNIT_SIGNET) == 4);   /* Kills disc-allowance-cap. */
    /* D2t: P, t = TH("TapTweak", x(P)), Q = P + tG (public-key arithmetic
     * only), coin_sig by the tweaked key. */
    CHECK(eqhex(internal.x, 32, D2T_P));
    th("TapTweak", internal.x, 32, dg);
    CHECK(eqhex(dg, 32, D2T_T));
    if (!secp256k1_xonly_pubkey_parse(CTX, &xo, internal.x) || !secp256k1_xonly_pubkey_tweak_add(CTX, &tw, &xo, dg))
        abort();
    secp256k1_ec_pubkey_serialize(CTX, q33, &ql, &tw, SECP256K1_EC_COMPRESSED);
    memcpy(P, q33 + 1, 32);
    CHECK(eqhex(COIN86.x, 32, D2T_Q) && memcmp(P, COIN86.x, 32) == 0);
    CHECK(build_anchor(HOST.pub, D2_OP, VALID_UNTIL, &COIN86, a, sizeof a, &m) == GZ_DISC_OK);
    CHECK(m == 110 && eqhex(a + 46, 64, D2T_SIG));
    /* A coin_sig that does not verify under Q: nothing written. */
    gz_disc_anchor_digest(CHAIN, HOST.pub, D2_OP, VALID_UNTIL, dg);
    schnorr(&COIN, dg, sig);
    m = 7;
    CHECK(gz_disc_coin_anchor_build(CHAIN, HOST.pub, D2_OP, VALID_UNTIL, COIN86.x, sig, &CRYPTO, a, sizeof a, &m)
          == GZ_DISC_E_SIG_IN && m == 0);   /* Kills disc-build-verify-anchor. */
    /* D4 */
    memset(&in, 0, sizeof in);
    in.outer = T1; in.outer_len = T1N; in.start_height = START; in.expiry_height = EXPIRY;
    unhex(D2_ANCHOR, a, sizeof a);
    in.anchor = a; in.anchor_len = 110;
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, dg) == GZ_DISC_OK && bl == 452 - 66);
    CHECK(eqhex(dg, 32, D4_DIGEST));   /* the digest handed out to be signed is the published one */
    CHECK(build_listing(&in, &HOST, b, sizeof b, &n) == GZ_DISC_OK);
    CHECK(n == 452);
    CHECK(n == 452 && eqhex(b, 37, D4_HEAD) && memcmp(b + 37, T1, T1N) == 0 && eqhex(b + 37 + T1N, 14, D4_MID) &&
          eqhex(b + 51 + T1N, 110, D2_ANCHOR) && eqhex(b + 161 + T1N, 66, D4_TAIL));
    memcpy(D4, b, n); D4N = n;
    CHECK(gz_disc_listing_parse(D4, D4N, &l) == GZ_DISC_OK);
    CHECK(eqhex(l.listing_digest, 32, D4_DIGEST) && eqhex(l.listing_id, 32, T1_DIGEST));   /* Kills disc-digest-span. */
    CHECK(l.start_height == START && l.expiry_height == EXPIRY && l.anchor.kind == GZ_DISC_ANCHOR_COIN &&
          l.outer_len == T1N && memcmp(l.outer, T1, T1N) == 0 && memcmp(l.host_key, HOST.pub, 33) == 0);
    /* D4w */
    CHECK(gz_disc_withdrawal_prepare(HOST.pub, t1d, WD_HEIGHT, &CRYPTO, b, sizeof b, &bl, dg) == GZ_DISC_OK &&
          bl == GZ_DISC_WITHDRAWAL_LEN - 66 && eqhex(dg, 32, D4W_DIGEST));
    CHECK(build_withdrawal(&HOST, t1d, WD_HEIGHT, b, sizeof b, &n) == GZ_DISC_OK);
    CHECK(n == GZ_DISC_WITHDRAWAL_LEN && eqhex(b, n, D4W));
    memcpy(D4W_B, b, n); D4WN = n;
    CHECK(gz_disc_withdrawal_parse(D4W_B, D4WN, &w) == GZ_DISC_OK && eqhex(w.digest, 32, D4W_DIGEST) &&
          w.withdrawn_height == WD_HEIGHT && memcmp(w.listing_id, t1d, 32) == 0);
    /* D4x: the builder will not make it; signed by hand, it is the published
     * signature, and a reader drops it at L4. */
    in.expiry_height = START + 1009;
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, dg) == GZ_DISC_E_ARGUMENT && bl == 0);   /* Kills disc-build-lifetime. */
    {
        buf_t o;
        gz_disc_ctx_t c = ctx_default();
        gz_disc_checked_t ck;
        lst_t L;
        memset(&L, 0, sizeof L);
        L.start = START; L.expiry = START + 1009; L.anchor = a; L.anchor_len = 110;
        reset_chain();
        mk_listing(&L, &o);
        CHECK(eqhex(o.b + o.n - 64, 64, D4X_SIG));
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_HEIGHTS);   /* Kills disc-l4-lifetime. */
        L.expiry = START + 1008; L.anchor = NULL;
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK);
    }
}

/* D6: the Nostr content is base64 (RFC 4648, padded) of D4's bytes. The
 * annex itself is a later piece; this pins the bytes it will carry. */
static void test_d6_content(void)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char s[700];
    size_t i, k = 0;
    for (i = 0; i < D4N; i += 3) {
        uint32_t v = (uint32_t)D4[i] << 16 | (i + 1 < D4N ? (uint32_t)D4[i + 1] << 8 : 0) | (i + 2 < D4N ? D4[i + 2] : 0);
        s[k++] = A[(v >> 18) & 63];
        s[k++] = A[(v >> 12) & 63];
        s[k++] = i + 1 < D4N ? A[(v >> 6) & 63] : '=';
        s[k++] = i + 2 < D4N ? A[v & 63] : '=';
    }
    s[k] = 0;
    CHECK(k == 604);
    CHECK(strncmp(s, "AiECuN1zml0rBwn+xc6k6E63gRuQTM+HHHehp4seNHM0kVYE4QIg9h7uO2Oj", 60) == 0);
    CHECK(strcmp(s + k - 13, "CAinXB0p4up0=") == 0);
}

/* ------------------------------------------------------------ encoding */

/* Section 21 tests 2 and 3, each record type: every malformed encoding is
 * dropped with the rule it breaks; the largest records are accepted at the
 * limit and dropped one byte over. */
static void test_encoding(void)
{
    gz_disc_listing_t l;
    gz_disc_withdrawal_t w;
    gz_disc_anchor_t a;
    uint8_t b[6000], big[5000];
    buf_t o;
    size_t i;

    /* Truncation anywhere: never accepted. */
    for (i = 0; i < D4N; i++) CHECK(gz_disc_listing_parse(D4, i, &l) != GZ_DISC_OK);   /* Kills disc-trunc-len. */   /* Kills disc-missing. */
    for (i = 0; i < D4WN; i++) CHECK(gz_disc_withdrawal_parse(D4W_B, i, &w) != GZ_DISC_OK);   /* Kills disc-missing-w. */
    CHECK(gz_disc_listing_parse(D4, D4N - 1, &l) == GZ_DISC_E_TRUNCATED);
    /* A non-minimal BigSize: record 2's length as fd 00 21. */
    memcpy(b, "\x02\xfd\x00\x21", 4);
    memcpy(b + 4, D4 + 2, D4N - 2);
    CHECK(gz_disc_listing_parse(b, D4N + 2, &l) == GZ_DISC_E_NOT_MINIMAL);   /* Kills disc-bigsize-minimal. */
    memcpy(b, "\x02\xfd\x00\x21", 4);
    memcpy(b + 4, D4W_B + 2, D4WN - 2);
    CHECK(gz_disc_withdrawal_parse(b, D4WN + 2, &w) == GZ_DISC_E_NOT_MINIMAL);
    /* Types out of order, or repeated. */
    o.n = 0; put32(&o, 6, START); put(&o, 2, HOST.pub, 33);
    CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_ORDER);
    o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 2, HOST.pub, 33);
    CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_ORDER);   /* Kills disc-order-listing. */
    CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_ORDER);
    /* A fixed-width field one byte short or long. */
    {
        uint8_t k34[34];
        memcpy(k34, HOST.pub, 33); k34[33] = 0;
        o.n = 0; put(&o, 2, HOST.pub, 32);
        CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);
        CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_LENGTH);
        o.n = 0; put(&o, 2, k34, 34);
        CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, T1N); put(&o, 6, T1, 3);
        CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 31);
        CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_LENGTH);
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 33);
        CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_LENGTH);   /* Kills disc-wd-id-len. */
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 32); put(&o, 6, T1, 5);
        CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_LENGTH);
        o.n = 0; put(&o, 240, T1, 63);
        CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);
        CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_LENGTH);
        /* an empty outer record; an empty anchor */
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 0);
        CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);   /* Kills disc-outer-len. */
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, T1N); put32(&o, 6, 1); put32(&o, 8, 2); put(&o, 10, T1, 0);
        CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);
    }
    /* A length past the end. */
    o.n = 0; put(&o, 2, HOST.pub, 33); o.b[1] = 34;
    CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_TRUNCATED);
    CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_TRUNCATED);
    /* A required record missing (each of them). */
    {
        static const uint64_t req[5] = {2, 4, 6, 8, 240};
        int skip;
        for (skip = 0; skip < 5; skip++) {
            o.n = 0;
            if (req[skip] != 2) put(&o, 2, HOST.pub, 33);
            if (req[skip] != 4) put(&o, 4, T1, T1N);
            if (req[skip] != 6) put32(&o, 6, START);
            if (req[skip] != 8) put32(&o, 8, EXPIRY);
            if (req[skip] != 240) put(&o, 240, D4 + D4N - 64, 64);
            CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_MISSING);
        }
        for (skip = 0; skip < 4; skip++) {
            o.n = 0;
            if (skip != 0) put(&o, 2, HOST.pub, 33);
            if (skip != 1) put(&o, 4, T1, 32);
            if (skip != 2) put32(&o, 6, START);
            if (skip != 3) put(&o, 240, D4 + D4N - 64, 64);
            CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_MISSING);
        }
    }
    /* An unknown even record (and record 10 in a withdrawal, record 8 too). */
    o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 12, T1, 1);
    CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_UNKNOWN_EVEN);   /* Kills disc-unknown-even. */
    o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 32); put32(&o, 6, 1); put32(&o, 8, 1);
    CHECK(gz_disc_withdrawal_parse(o.b, o.n, &w) == GZ_DISC_E_UNKNOWN_EVEN);
    /* A record after 240 is outside the signature: dropped, odd or not. */
    memcpy(b, D4, D4N); b[D4N] = 241; b[D4N + 1] = 0;
    CHECK(gz_disc_listing_parse(b, D4N + 2, &l) == GZ_DISC_E_AFTER_SIG);   /* Kills disc-after-sig. */
    memcpy(b, D4W_B, D4WN); b[D4WN] = 243; b[D4WN + 1] = 1; b[D4WN + 2] = 0;
    CHECK(gz_disc_withdrawal_parse(b, D4WN + 3, &w) == GZ_DISC_E_AFTER_SIG);   /* Kills disc-after-sig-w. */
    /* Anchors (9.1): exactly one kind. */
    unhex(D2_ANCHOR, b, sizeof b);
    CHECK(gz_disc_anchor_parse(b, 110, &a) == GZ_DISC_OK && a.kind == GZ_DISC_ANCHOR_COIN);
    CHECK(gz_disc_anchor_parse(b, 44, &a) == GZ_DISC_E_ANCHOR);           /* 4 and 6 only */
    CHECK(gz_disc_anchor_parse(b + 38, 72, &a) == GZ_DISC_E_ANCHOR);      /* 6 and 8 only */
    o.n = 0; put(&o, 2, T1, 10);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_OK && a.kind == GZ_DISC_ANCHOR_CHANNEL && a.channel_len == 10);
    o.n = 0; put(&o, 2, T1, 10); memcpy(o.b + o.n, b, 110); o.n += 110;   /* both kinds */
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_ANCHOR);   /* Kills disc-anchor-kind. */
    o.n = 0; put(&o, 2, T1, 0);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 2, T1, 10); put(&o, 12, T1, 1);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_UNKNOWN_EVEN);
    o.n = 0; put(&o, 2, T1, 10); put(&o, 13, T1, 1);                      /* unknown odd: skipped */
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_OK);
    o.n = 0; put(&o, 4, T1, 35); put32(&o, 6, 1); put(&o, 8, T1, 64);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 4, T1, 36); put(&o, 6, T1, 3); put(&o, 8, T1, 64);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 4, T1, 36); put32(&o, 6, 1); put(&o, 8, T1, 65);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_LENGTH);
    o.n = 0; put32(&o, 6, 1); put(&o, 4, T1, 36);
    CHECK(gz_disc_anchor_parse(o.b, o.n, &a) == GZ_DISC_E_ORDER);
    CHECK(gz_disc_anchor_parse(o.b, 0, &a) == GZ_DISC_E_LENGTH);   /* Kills disc-anchor-len0. */
    /* The largest listing: 4,817 bytes decode (L1); 4,818 do not. Outer
     * 4,096 bytes, a channel anchor of 600. */
    memset(big, 0x41, sizeof big);
    o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, big, 4096); put32(&o, 6, 1); put32(&o, 8, 2);
    {
        buf_t an;
        an.n = 0; put(&an, 2, big, 596);
        CHECK(an.n == 600);
        put(&o, 10, an.b, an.n);
    }
    put(&o, 240, big, 64);
    CHECK(o.n == GZ_DISC_LISTING_MAX);
    CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_OK && l.anchor.kind == GZ_DISC_ANCHOR_CHANNEL);
    o.b[o.n] = 0;
    CHECK(gz_disc_listing_parse(o.b, o.n + 1, &l) == GZ_DISC_E_TOO_LONG);   /* Kills disc-too-long. */
    /* An outer record of 4,097 bytes; an anchor of 601. */
    o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, big, 4097);
    CHECK(gz_disc_listing_parse(o.b, o.n, &l) == GZ_DISC_E_LENGTH);
    CHECK(gz_disc_anchor_parse(big, 601, &a) == GZ_DISC_E_TOO_LONG);   /* Kills disc-anchor-max. */
    /* A withdrawal of 256 bytes with an unknown odd record decodes and its
     * signature covers it; 257 does not decode. */
    {
        buf_t ow;
        gz_disc_ctx_t c = ctx_default();
        uint8_t id[32];
        memcpy(id, l.listing_id, 32);
        ow.n = 0; put(&ow, 2, HOST.pub, 33); put(&ow, 4, id, 32); put32(&ow, 6, TIP);
        put(&ow, 7, big, 256 - ow.n - 66 - 2);
        seal(&ow, "gazpacho/withdrawal", &HOST);
        CHECK(ow.n == 256);
        CHECK(gz_disc_withdrawal_check(ow.b, ow.n, &c, TIP, &w) == GZ_DISC_OK && w.n_unknown_odd == 1);
        ow.b[50 + 33] ^= 1;   /* inside record 7: the signature fails */
        CHECK(gz_disc_withdrawal_check(ow.b, ow.n, &c, TIP, &w) == GZ_DISC_E_SIG);
        ow.n = 0; put(&ow, 2, HOST.pub, 33); put(&ow, 4, id, 32); put32(&ow, 6, TIP);
        put(&ow, 7, big, 257 - ow.n - 66 - 2);
        seal(&ow, "gazpacho/withdrawal", &HOST);
        CHECK(ow.n == 257 && gz_disc_withdrawal_parse(ow.b, ow.n, &w) == GZ_DISC_E_TOO_LONG);   /* Kills disc-too-long-w. */
    }
}

/* 17 (N12) and test 11's second half: a withdrawal is told from a listing by
 * its content, never by a label. */
static void test_classify(void)
{
    uint8_t b[600];
    CHECK(gz_disc_classify(D4, D4N) == GZ_DISC_REC_LISTING);
    CHECK(gz_disc_classify(D4W_B, D4WN) == GZ_DISC_REC_WITHDRAWAL);
    CHECK(gz_disc_classify(D4, D4N - 1) == GZ_DISC_REC_NONE);
    CHECK(gz_disc_classify(D4W_B, D4WN - 1) == GZ_DISC_REC_NONE);
    memcpy(b, D4W_B, D4WN); b[D4WN] = 241; b[D4WN + 1] = 0;
    CHECK(gz_disc_classify(b, D4WN + 2) == GZ_DISC_REC_NONE);
    /* A listing-shaped record whose record 4 is 32 bytes: neither. */
    {
        buf_t o;
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 32); put32(&o, 6, 1); put32(&o, 8, 2); put(&o, 240, T1, 64);
        CHECK(gz_disc_classify(o.b, o.n) == GZ_DISC_REC_NONE);   /* Kills disc-classify. */
        o.n = 0; put(&o, 2, HOST.pub, 33); put(&o, 4, T1, 33); put32(&o, 6, 1); put32(&o, 8, 2); put(&o, 240, T1, 64);
        CHECK(gz_disc_classify(o.b, o.n) == GZ_DISC_REC_LISTING);
    }
}

/* ------------------------------------------------------------ hostile: D3 */

/* 07-discovery.md 5.3 D3, section 21 tests 6 and 7: a listing that fails a
 * check is dropped, each by its own rule, and a reader never holds it. */
static void test_d3_listing_fails(void)
{
    gz_disc_ctx_t c = ctx_default();
    gz_disc_checked_t ck;
    lst_t L;
    buf_t o;
    uint8_t ob[600], other_outer[600];
    size_t on, oon;
    outer_opts_t op;
    memset(&L, 0, sizeof L);
    L.start = START; L.expiry = EXPIRY;
    reset_chain();
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK);
    CHECK(ck.profile == 2 && ck.deadline == 1794441600ull && ck.channel_sat == 100000);
    /* Signed by another key (record 2 still the host's). */
    L.signer = &OTHER; L.host_key = HOST.pub;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_SIG);   /* Kills disc-l3-sig. */
    /* host_key not the outer record's (validly signed by that other key). */
    L.signer = &OTHER; L.host_key = NULL;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_HOST_KEY);   /* Kills disc-l3-hostkey. */
    /* One bit flipped anywhere in the signed part: the signature fails. */
    L.signer = NULL;
    mk_listing(&L, &o);
    {
        size_t at;
        int all = 1;
        for (at = 37 + 60; at < o.n - 66; at += 7) {
            buf_t x = o;
            gz_disc_err_t e;
            x.b[at] ^= 0x01;
            e = gz_disc_listing_check(x.b, x.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck);
            if (e == GZ_DISC_OK) all = 0;
        }
        CHECK(all);
    }
    /* A bad outer record (a bound broken: target 2) and a host key that is
     * not a point. */
    {
        gz_terms_outer_t t;
        uint8_t bad[33];
        CHECK(gz_terms_parse_outer(T1, T1N, &t) == GZ_TERMS_OK);
        t.target = 2;
        on = gz_terms_encode_outer(&t, ob, sizeof ob);
        L.outer = ob; L.outer_len = on;
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_OUTER);   /* Kills disc-l2-outer. */
        L.outer = T1; L.outer_len = 5;   /* not a terms record at all */
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_OUTER);
        memset(bad, 0, 33); bad[0] = 2;   /* x = 0: not on the curve */
        memset(&op, 0, sizeof op); op.host = bad;
        on = mk_outer(&op, ob, sizeof ob);
        L.outer = ob; L.outer_len = on; L.host_key = bad;
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_OUTER);   /* Kills disc-l2-point. */
        L.host_key = NULL;
    }
    /* Outer profile 4 (Circle) is never listed: with a policy that would
     * accept profile 4 terms, the listing rule still drops it. */
    {
        gz_disc_ctx_t c0 = c;
        c0.policy.slice1 = 0;
        memset(&op, 0, sizeof op); op.profile = 4;
        on = mk_outer(&op, ob, sizeof ob);
        L.outer = ob; L.outer_len = on;
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) != GZ_DISC_OK);
        CHECK(gz_disc_listing_check(o.b, o.n, &c0, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_CIRCLE);   /* Kills disc-l2-circle. */
        memset(&op, 0, sizeof op); op.profile = 2;
        on = mk_outer(&op, ob, sizeof ob);
        L.outer = ob; L.outer_len = on;
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c0, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK);
        /* Another chain than the reader's (under a policy that leaves the chain to the reader). */
        {
            gz_terms_outer_t t;
            CHECK(gz_terms_parse_outer(T1, T1N, &t) == GZ_TERMS_OK);
            t.chain[0] ^= 1;
            oon = gz_terms_encode_outer(&t, other_outer, sizeof other_outer);
            L.outer = other_outer; L.outer_len = oon;
            mk_listing(&L, &o);
            CHECK(gz_disc_listing_check(o.b, o.n, &c0, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_CHAIN);   /* Kills disc-l2-chain. */
            CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) != GZ_DISC_OK);
        }
        L.outer = NULL; L.outer_len = 0;
    }
    /* L4, each edge: start at tip + 6 accepted, tip + 7 dropped; expiry below
     * start dropped, equal accepted; start + 1,008 accepted, + 1,009 dropped
     * (D4x above); the tip at expiry dropped, one below accepted; the clock
     * at the deadline dropped, one second before accepted. */
    L.start = TIP + 6; L.expiry = TIP + 100;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK);
    L.start = TIP + 7;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_AHEAD);   /* Kills disc-l4-ahead. */
    L.start = TIP; L.expiry = TIP - 1;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP - 2, NOW, &ck) == GZ_DISC_E_HEIGHTS);   /* Kills disc-l4-order. */
    L.start = TIP; L.expiry = TIP;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP - 1, NOW, &ck) == GZ_DISC_OK);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_EXPIRED);   /* Kills disc-l4-expired. */
    L.start = TIP; L.expiry = TIP + 1008;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP + 1007, NOW, &ck) == GZ_DISC_OK);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP + 1008, NOW, &ck) == GZ_DISC_E_EXPIRED);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, 1794441600ull - 1, &ck) == GZ_DISC_OK);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, 1794441600ull, &ck) == GZ_DISC_E_DEADLINE);   /* Kills disc-l4-deadline. */
    /* Heights near 2^32 do not wrap. */
    L.start = 0xfffffff0u; L.expiry = 0xffffffffu;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, 0xfffffff0u, NOW, &ck) == GZ_DISC_OK);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, 10, NOW, &ck) == GZ_DISC_E_AHEAD);
    /* A reader holds none of them. */
    {
        gz_disc_entry_t out[8];
        reader();
        L.start = TIP + 7; L.expiry = TIP + 100;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_E_AHEAD);
        L.signer = &OTHER; L.host_key = HOST.pub; L.start = TIP;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_E_SIG);
        CHECK(RD.n_listings == 0 && shown(TIP, out, 8) == 0);
    }
}

/* Section 21 tests 22 to 25 and 07-discovery.md T-DC3: anchors. */
static void test_d3_anchor(void)
{
    gz_disc_ctx_t c = ctx_default();
    gz_disc_checked_t ck;
    gz_disc_entry_t out[8];
    lst_t L;
    buf_t o;
    uint8_t a[200], ob[600];
    size_t an;
    outer_opts_t op;

    memset(&L, 0, sizeof L);
    L.start = START; L.expiry = EXPIRY;
    an = unhex(D2_ANCHOR, a, sizeof a);
    L.anchor = a; L.anchor_len = an;
    mk_listing(&L, &o);
    /* 22: 6 confirmations accepted, 5 dropped; spent dropped. */
    reset_chain();
    put_coin(D2_OP, COIN.x, 100000, 6, 0);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_OK && ck.anchor_value == 100000);   /* Kills disc-a1-statement. */
    put_coin(D2_OP, COIN.x, 100000, 5, 0);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_CONF);   /* Kills disc-a1-conf. */   /* Kills disc-l5-coin. */
    put_coin(D2_OP, COIN.x, 100000, 50, 1);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SPENT);   /* Kills disc-a1-spent. */
    /* An anchor present on a direct answer is checked too (L5). */
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SPENT);
    /* Not P2TR; a chain view that cannot answer; none at all: fail closed. */
    reset_chain();
    COINS[0].c.script[0] = 0x00;
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SCRIPT);   /* Kills disc-a1-script. */
    reset_chain();
    COINS[0].c.script_len = 33;
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SCRIPT);
    reset_chain();
    COINS[0].c.script[1] = 0x21;
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SCRIPT);
    reset_chain();
    CHAIN_DOWN = 1;
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_UNKNOWN);   /* Kills disc-a1-unknown. */
    {
        gz_disc_ctx_t nc = c;
        nc.chain_view = NULL;
        CHECK(gz_disc_listing_check(o.b, o.n, &nc, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_UNKNOWN);
    }
    reset_chain();
    /* coin_valid_until: at least the listing's expiry and above the tip. */
    an = mk_anchor(HOST.pub, D2_OP, EXPIRY - 1, &COIN, a);
    L.anchor = a; L.anchor_len = an;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_UNTIL);   /* Kills disc-a1-until. */
    an = mk_anchor(HOST.pub, D2_OP, EXPIRY, &COIN, a);
    L.anchor = a; L.anchor_len = an;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_OK);
    {
        gz_disc_anchor_t aa;
        uint64_t v = 0;
        CHECK(gz_disc_anchor_parse(a, an, &aa) == GZ_DISC_OK);
        CHECK(gz_disc_coin_check(&c, HOST.pub, &aa, EXPIRY, EXPIRY - 1, &v) == GZ_DISC_OK && v == 100000);
        CHECK(gz_disc_coin_check(&c, HOST.pub, &aa, EXPIRY, EXPIRY, &v) == GZ_DISC_E_ANCHOR_UNTIL);   /* Kills disc-a1-until-tip. */
    }
    /* 23: D11, D2's coin_sig in a listing by another host. */
    memset(&op, 0, sizeof op); op.host = OTHER.pub;
    {
        size_t on = mk_outer(&op, ob, sizeof ob);
        lst_t M = L;
        M.signer = &OTHER; M.outer = ob; M.outer_len = on;
        M.anchor = a; M.anchor_len = unhex(D2_ANCHOR, a, sizeof a);
        mk_listing(&M, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SIG);   /* Kills disc-a1-sig. */
        /* One coin under two live host keys (each statement genuinely signed
         * by the coin): both hidden (A6). */
        reader();
        M.anchor_len = mk_anchor(OTHER.pub, D2_OP, VALID_UNTIL, &COIN, a);
        mk_listing(&M, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
        CHECK(shown(TIP, out, 8) == 1);
        CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
        CHECK(shown(TIP, out, 8) == 0);   /* Kills disc-a6. */
        /* Once one of them is gone, the other shows again. */
        {
            uint8_t wd[160], id[32];
            size_t wn;
            gz_terms_outer_digest(ob, on, id);
            CHECK(build_withdrawal(&OTHER, id, TIP, wd, sizeof wd, &wn) == GZ_DISC_OK);
            CHECK(gz_disc_reader_add_withdrawal(&RD, wd, wn, TIP) == GZ_DISC_OK);
            CHECK(shown(TIP, out, 8) == 1 && memcmp(out[0].host_key, HOST.pub, 33) == 0);
        }
    }
    /* 24: D2t accepted (the chain shows Q); under the untweaked internal key
     * P the same signature fails. */
    {
        tkey_t internal = test_key("host coin internal");
        uint8_t op86[36];
        outpoint("d2t coin", 0, op86);
        reset_chain();
        an = mk_anchor(HOST.pub, op86, VALID_UNTIL, &COIN86, a);
        L.anchor = a; L.anchor_len = an; L.signer = NULL; L.outer = NULL;
        mk_listing(&L, &o);
        put_coin(op86, COIN86.x, 30000, 10, 0);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_OK);
        put_coin(op86, internal.x, 30000, 10, 0);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_SIG);
    }
    /* 25: a Nostr listing without an anchor is dropped; with one it is not
     * needed on a direct answer. */
    reset_chain();
    L.anchor = NULL; L.anchor_len = 0;
    mk_listing(&L, &o);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_MISSING);   /* Kills disc-l5-missing. */
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK);
    CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_STORE, TIP, NOW, &ck) == GZ_DISC_OK);
    /* 14.1: a channel anchor is dropped on Nostr (and from a store node);
     * from a direct query it is shown, with no anchor needed. */
    {
        buf_t ch;
        ch.n = 0; put(&ch, 2, T1, 40);
        L.anchor = ch.b; L.anchor_len = ch.n;
        mk_listing(&L, &o);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_NOSTR, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_KIND);   /* Kills disc-l5-channel. */
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_STORE, TIP, NOW, &ck) == GZ_DISC_E_ANCHOR_KIND);
        CHECK(gz_disc_listing_check(o.b, o.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK && ck.anchor_value == 0);
        reader();
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_E_ANCHOR_KIND);
        CHECK(shown(TIP, out, 8) == 1 && out[0].carriers == GZ_DISC_DIRECT && out[0].coin == 0);
    }
}

/* T-DC3 and test 22's last part: a coin spent between two reads is dropped
 * before the next display once its check is more than 6 blocks old. */
static void test_anchor_recheck(void)
{
    gz_disc_entry_t out[8];
    int calls;
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP, out, 8) == 1 && out[0].coin && out[0].value == 100000 && out[0].checked_height == TIP);
    put_coin(D2_OP, COIN.x, 100000, 10, 1);   /* spent now */
    calls = CHAIN_CALLS;
    CHECK(shown(TIP + 6, out, 8) == 1);       /* checked 6 blocks ago: still cached */
    CHECK(CHAIN_CALLS == calls);
    CHECK(shown(TIP + 7, out, 8) == 0);   /* Kills disc-a2-spent. */
    CHECK(RD.n_listings == 0);                /* dropped, not just hidden */   /* Kills disc-a2-recheck. */
    /* A chain view that cannot answer hides it, keeps it, and it shows again
     * when an answer comes. */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
    CHAIN_DOWN = 1;
    CHECK(shown(TIP + 7, out, 8) == 0 && RD.n_listings == 1);   /* Kills disc-a2-hide. */
    CHAIN_DOWN = 0;
    CHECK(shown(TIP + 8, out, 8) == 1 && out[0].checked_height == TIP + 8);
    /* A reorganisation takes it below 6 confirmations: dropped at the re-check. */
    put_coin(D2_OP, COIN.x, 100000, 5, 0);
    CHECK(shown(TIP + 15, out, 8) == 0);   /* Kills disc-a2-conf. */
    /* valid_until reached: dropped without asking. */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP + 143, out, 8) == 1);
    /* The same bytes arriving again re-check the coin (and add the carrier). */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
    put_coin(D2_OP, COIN.x, 40000, 10, 0);
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP + 5, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP + 5, out, 8) == 1 && out[0].carriers == (GZ_DISC_NOSTR | GZ_DISC_DIRECT) &&   /* Kills disc-same-bytes. */   /* Kills disc-same-bytes-check. */
          out[0].value == 40000 && out[0].checked_height == TIP + 5);
    put_coin(D2_OP, COIN.x, 40000, 10, 1);
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP + 5, NOW) == GZ_DISC_E_ANCHOR_SPENT);
}

/* ------------------------------------------------------------ withdrawals */

/* W1 and test 10: a withdrawal's own checks, and how long it is kept. */
static void test_withdrawal(void)
{
    gz_disc_ctx_t c = ctx_default();
    gz_disc_withdrawal_t w;
    gz_disc_entry_t out[8];
    buf_t o;
    uint8_t id[32];
    lst_t L;
    gz_terms_outer_digest(T1, T1N, id);
    CHECK(gz_disc_withdrawal_check(D4W_B, D4WN, &c, WD_HEIGHT, &w) == GZ_DISC_OK);
    CHECK(gz_disc_withdrawal_check(D4W_B, D4WN, &c, WD_HEIGHT - 6, &w) == GZ_DISC_OK);
    CHECK(gz_disc_withdrawal_check(D4W_B, D4WN, &c, WD_HEIGHT - 7, &w) == GZ_DISC_E_AHEAD);   /* Kills disc-w1-ahead. */
    memcpy(o.b, D4W_B, D4WN); o.n = D4WN;
    o.b[D4WN - 1] ^= 1;
    CHECK(gz_disc_withdrawal_check(o.b, o.n, &c, WD_HEIGHT, &w) == GZ_DISC_E_SIG);   /* Kills disc-w1-sig. */
    memcpy(o.b, D4W_B, D4WN);
    o.b[2] = 0x04;   /* prefix 04: not a compressed point */
    CHECK(gz_disc_withdrawal_check(o.b, o.n, &c, WD_HEIGHT, &w) == GZ_DISC_E_HOST_KEY);   /* Kills disc-w1-point. */
    /* Test 10: kept 1,014 blocks. At withdrawn_height + 1,013 a listing for
     * the lobby (signed before the withdrawal, still live) stays hidden; at
     * + 1,014 the withdrawal is forgotten. */
    reader();
    mk_withdrawal(&HOST, id, TIP, &o);
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP) == GZ_DISC_OK && RD.n_tombs == 1);
    memset(&L, 0, sizeof L);
    L.start = TIP + 6; L.expiry = TIP + 1014;
    {
        buf_t ls;
        mk_listing(&L, &ls);
        CHECK(gz_disc_reader_add_listing(&RD, ls.b, ls.n, GZ_DISC_DIRECT, TIP + 1013, NOW) == GZ_DISC_E_WITHDRAWN);   /* Kills disc-w2-keep. */
        CHECK(shown(TIP + 1013, out, 8) == 0 && RD.n_tombs == 1);
        CHECK(shown(TIP + 1014, out, 8) == 0 && RD.n_tombs == 0);   /* Kills disc-w2-forget. */
        CHECK(gz_disc_reader_add_listing(&RD, ls.b, ls.n, GZ_DISC_DIRECT, TIP + 1014, NOW) == GZ_DISC_E_EXPIRED);
    }
    /* A withdrawal already past its window is not kept. */
    reader();
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 1014) == GZ_DISC_OK && RD.n_tombs == 0);
    /* The same lobby withdrawn twice: one entry, the later height. */
    reader();
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP) == GZ_DISC_OK);
    mk_withdrawal(&HOST, id, TIP + 20, &o);
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 20) == GZ_DISC_OK);
    CHECK(RD.n_tombs == 1 && RD.tombs[0].withdrawn_height == TIP + 20);
    mk_withdrawal(&HOST, id, TIP + 5, &o);
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 20) == GZ_DISC_OK);
    CHECK(RD.n_tombs == 1 && RD.tombs[0].withdrawn_height == TIP + 20);   /* Kills disc-w2-later. */
}

/* 07-discovery.md 5.3 D5 and D6, section 21 tests 8, 9 (D23 in full) and 12:
 * withdrawals in either order, replays of older listings, the caps. */
static void test_d6_replay_and_d23(void)
{
    gz_disc_entry_t out[16];
    uint8_t id_t1[32], ob[600], old_ids[4][32], new_id[32];
    buf_t o, w;
    lst_t L;
    outer_opts_t op;
    int i;
    size_t n;

    gz_terms_outer_digest(T1, T1N, id_t1);
    /* D23 (a): D4 and D4w in either order: nothing shown. */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP + 10, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP + 10, out, 16) == 1);
    CHECK(gz_disc_reader_add_withdrawal(&RD, D4W_B, D4WN, TIP + 10) == GZ_DISC_OK);
    CHECK(shown(TIP + 10, out, 16) == 0 && RD.n_listings == 0);   /* Kills disc-w3-drop. */
    reader();
    CHECK(gz_disc_reader_add_withdrawal(&RD, D4W_B, D4WN, TIP + 10) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP + 10, NOW) == GZ_DISC_E_WITHDRAWN);   /* Kills disc-w3-first. */
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_E_WITHDRAWN);
    CHECK(shown(TIP + 10, out, 16) == 0);
    /* D23 (b): a withdrawal of T1 signed by another host: ignored, D4 shown. */
    reader();
    mk_withdrawal(&OTHER, id_t1, WD_HEIGHT, &w);
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP + 10, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 10) == GZ_DISC_OK);
    CHECK(shown(TIP + 10, out, 16) == 1);
    CHECK(eqhex(out[0].listing_id, 32, T1_DIGEST) && memcmp(out[0].host_key, HOST.pub, 33) == 0);
    /* The host's own withdrawal with a forged signature: ignored. */
    memcpy(w.b, D4W_B, D4WN); w.n = D4WN; w.b[100] ^= 0x20;
    CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 10) == GZ_DISC_E_SIG);
    CHECK(shown(TIP + 10, out, 16) == 1);
    /* D23 (c): four old listings (start 290,000, expiry 291,008, no anchor)
     * replayed beside the host's new lobby (start 290,100), tip 290,101: the
     * new lobby is shown. */
    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 4; i++) {
        {
            /* the tool's lobby_outer(i): T1 with salt SHA256("salt i")[0:16] */
            gz_terms_outer_t t;
            uint8_t h[32];
            char s[16];
            CHECK(gz_terms_parse_outer(T1, T1N, &t) == GZ_TERMS_OK);
            snprintf(s, sizeof s, "salt %d", i);
            tr_sha256((const uint8_t *)s, strlen(s), h);
            memcpy(t.lobby_salt, h, 16);
            n = gz_terms_encode_outer(&t, ob, sizeof ob);
        }
        L.outer = ob; L.outer_len = n; L.start = TIP; L.expiry = TIP + 1008;
        gz_terms_outer_digest(ob, n, old_ids[i]);
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_STORE, TIP + 101, NOW) == GZ_DISC_OK);
    }
    memset(&op, 0, sizeof op); op.salt = 9;
    n = mk_outer(&op, ob, sizeof ob);
    gz_terms_outer_digest(ob, n, new_id);
    L.outer = ob; L.outer_len = n; L.start = TIP + 100; L.expiry = TIP + 244;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_STORE, TIP + 101, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP + 101, out, 16) == 4);   /* Kills disc-a4-cap. */   /* Kills disc-a4-rank. */
    CHECK(memcmp(out[0].listing_id, new_id, 32) == 0);   /* latest start first; Kills disc-a5-latest. */   /* Kills disc-a5-latest. */
    /* D23 (d): with the four old lobbies' withdrawals: only the new lobby. */
    for (i = 0; i < 4; i++) {
        mk_withdrawal(&HOST, old_ids[i], TIP + 50, &w);
        CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 101) == GZ_DISC_OK);
    }
    CHECK(shown(TIP + 101, out, 16) == 1 && memcmp(out[0].listing_id, new_id, 32) == 0);
    /* The old ones replayed again, by any carrier: still hidden. */
    for (i = 0; i < 4; i++) {
        gz_terms_outer_t t;
        uint8_t h[32];
        char s[16];
        CHECK(gz_terms_parse_outer(T1, T1N, &t) == GZ_TERMS_OK);
        snprintf(s, sizeof s, "salt %d", i);
        tr_sha256((const uint8_t *)s, strlen(s), h);
        memcpy(t.lobby_salt, h, 16);
        n = gz_terms_encode_outer(&t, ob, sizeof ob);
        L.outer = ob; L.outer_len = n; L.start = TIP; L.expiry = TIP + 1008;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 101, NOW) == GZ_DISC_E_WITHDRAWN);
    }
    CHECK(shown(TIP + 101, out, 16) == 1);
}

/* Test 8 and 07-discovery.md 5.3 D6: two versions of one lobby: the shorter
 * expiry wins whichever arrives first; a replay of the older, longer version
 * never displaces the host's re-signed one. */
static void test_l6_versions(void)
{
    gz_disc_entry_t out[4];
    buf_t a, b, c2;
    lst_t L;
    gz_disc_listing_t la, lb, lc;
    memset(&L, 0, sizeof L);
    L.start = TIP; L.expiry = TIP + 500;
    mk_listing(&L, &a);
    L.expiry = TIP + 200;   /* the host re-signs with an earlier expiry (5.1) */
    mk_listing(&L, &b);
    CHECK(gz_disc_listing_parse(a.b, a.n, &la) == GZ_DISC_OK && gz_disc_listing_parse(b.b, b.n, &lb) == GZ_DISC_OK);
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, a.b, a.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_listing(&RD, b.b, b.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_listing(&RD, a.b, a.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_E_ANCHOR_MISSING);
    CHECK(gz_disc_reader_add_listing(&RD, a.b, a.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_E_SUPERSEDED);   /* Kills disc-l6-expiry. */
    CHECK(shown(TIP, out, 4) == 1 && memcmp(out[0].listing_digest, lb.listing_digest, 32) == 0 &&
          out[0].expiry_height == TIP + 200);
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, b.b, b.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_listing(&RD, a.b, a.n, GZ_DISC_STORE, TIP, NOW) == GZ_DISC_E_SUPERSEDED);
    CHECK(shown(TIP, out, 4) == 1 && memcmp(out[0].listing_digest, lb.listing_digest, 32) == 0);
    /* A tie on expiry: the smaller listing_digest, in both orders. */
    L.expiry = TIP + 200; L.odd11 = 1;
    mk_listing(&L, &c2);
    CHECK(gz_disc_listing_parse(c2.b, c2.n, &lc) == GZ_DISC_OK);
    {
        const buf_t *lo = memcmp(lb.listing_digest, lc.listing_digest, 32) < 0 ? &b : &c2;
        const buf_t *hi = lo == &b ? &c2 : &b;
        const uint8_t *lod = lo == &b ? lb.listing_digest : lc.listing_digest;
        reader();
        CHECK(gz_disc_reader_add_listing(&RD, hi->b, hi->n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
        CHECK(gz_disc_reader_add_listing(&RD, lo->b, lo->n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
        CHECK(shown(TIP, out, 4) == 1 && memcmp(out[0].listing_digest, lod, 32) == 0);   /* Kills disc-l6-tie. */
        reader();
        CHECK(gz_disc_reader_add_listing(&RD, lo->b, lo->n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
        CHECK(gz_disc_reader_add_listing(&RD, hi->b, hi->n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_E_SUPERSEDED);
        CHECK(shown(TIP, out, 4) == 1 && memcmp(out[0].listing_digest, lod, 32) == 0);
    }
    /* An unknown odd record is covered by the signature: stripped, it fails. */
    {
        gz_disc_ctx_t c = ctx_default();
        gz_disc_checked_t ck;
        buf_t s;
        size_t at = c2.n - 66 - 5;   /* record 11 is the 5 bytes before record 240 */
        CHECK(c2.b[at] == 11);
        memcpy(s.b, c2.b, at);
        memcpy(s.b + at, c2.b + at + 5, 66);
        s.n = c2.n - 5;
        CHECK(gz_disc_listing_check(c2.b, c2.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_OK && ck.l.n_unknown_odd == 1);
        CHECK(gz_disc_listing_check(s.b, s.n, &c, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_SIG);
    }
}

/* Test 12, 25's second half and T-DC5: the caps. A host with 5 (or 64) live
 * listings: the 4 latest shown. On Nostr, a coin backs its allowance; a
 * listing also seen directly is under the host cap only. */
static void test_caps(void)
{
    gz_disc_entry_t out[16];
    uint8_t ob[600], a[200], ids[64][32];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i;
    size_t n, an;

    /* 64 listings from one host, starts 290,000 to 290,063. */
    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 64; i++) {
        memset(&op, 0, sizeof op); op.salt = 100 + i;
        n = mk_outer(&op, ob, sizeof ob);
        gz_terms_outer_digest(ob, n, ids[i]);
        L.outer = ob; L.outer_len = n; L.start = TIP + (uint32_t)i; L.expiry = TIP + 500;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 63, NOW) == GZ_DISC_OK);
    }
    CHECK(shown(TIP + 63, out, 16) == 4);
    for (i = 0; i < 4; i++) CHECK(out[i].start_height == TIP + 63 - (uint32_t)i);
    /* A tie on start: the smaller listing_id first. */
    reader();
    for (i = 0; i < 6; i++) {
        memset(&op, 0, sizeof op); op.salt = 200 + i;
        n = mk_outer(&op, ob, sizeof ob);
        gz_terms_outer_digest(ob, n, ids[i]);
        L.outer = ob; L.outer_len = n; L.start = TIP; L.expiry = TIP + 500;
        mk_listing(&L, &o);
        {
            /* held, or refused at insert when four smaller ids are held (A4, A5) */
            gz_disc_err_t e = gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW);
            CHECK(e == GZ_DISC_OK || e == GZ_DISC_E_OVER_CAP);
        }
    }
    CHECK(RD.n_listings == 4);
    CHECK(shown(TIP, out, 16) == 4);
    {
        int ok = 1, j;
        for (i = 0; i < 4; i++) {
            int smaller = 0;   /* how many of the 6 ids are below out[i] */
            for (j = 0; j < 6; j++) if (memcmp(ids[j], out[i].listing_id, 32) < 0) smaller++;
            if (smaller != i) ok = 0;
        }
        CHECK(ok);   /* Kills disc-a5-tie. */
    }
    /* Another host's listings are under their own cap. */
    memset(&op, 0, sizeof op); op.host = OTHER.pub; op.salt = 300;
    n = mk_outer(&op, ob, sizeof ob);
    L.signer = &OTHER; L.outer = ob; L.outer_len = n;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP, out, 16) == 5);
    /* The output is ordered by host key. */
    CHECK(memcmp(out[0].host_key, out[4].host_key, 33) < 0);   /* Kills disc-out-order. */
    /* Nostr: a coin of 100,000 sat (allowance 4) behind 4 listings, the first
     * also seen directly: all 4 held and shown. Re-checked at 20,000
     * (allowance 2): the 2 latest Nostr-only ones and the direct one are
     * shown (A3, test 25; the cap applies to listings seen on Nostr alone). */
    reader();
    put_coin(D2_OP, COIN.x, 100000, 10, 0);
    L.signer = NULL;
    an = mk_anchor(HOST.pub, D2_OP, VALID_UNTIL, &COIN, a);
    for (i = 0; i < 4; i++) {
        memset(&op, 0, sizeof op); op.salt = 400 + i;
        n = mk_outer(&op, ob, sizeof ob);
        L.outer = ob; L.outer_len = n; L.start = TIP + (uint32_t)i; L.expiry = TIP + 500;
        L.anchor = a; L.anchor_len = an;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP + 4, NOW) == GZ_DISC_OK);
        /* the first one also arrives directly from the host */
        if (i == 0) CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 4, NOW) == GZ_DISC_OK);
    }
    CHECK(shown(TIP + 4, out, 16) == 4);
    put_coin(D2_OP, COIN.x, 20000, 10, 0);
    CHECK(shown(TIP + 11, out, 16) == 3);   /* re-checked at + 11: value now 20,000 */   /* Kills disc-a2-value. */   /* Kills disc-a3-coin. */   /* Kills disc-a3-nostr-only. */
    CHECK(out[0].start_height == TIP + 3 && out[1].start_height == TIP + 2 && out[2].start_height == TIP);
    /* Below unit / 4: nothing on Nostr alone. */
    put_coin(D2_OP, COIN.x, 2499, 10, 0);
    CHECK(shown(TIP + 18, out, 16) == 1 && out[0].start_height == TIP && out[0].carriers & GZ_DISC_DIRECT);   /* Kills disc-a3-zero. */
    /* The cap at show time still holds when the tip goes back (a
     * reorganisation): a listing that had expired at the insert of four newer
     * ones is live again, and only the 4 latest starts are shown (A4). */
    reader();
    L.anchor = NULL; L.anchor_len = 0;
    memset(&op, 0, sizeof op); op.salt = 450;
    L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP + 5; L.expiry = TIP + 20;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 5, NOW) == GZ_DISC_OK);
    for (i = 0; i < 4; i++) {
        memset(&op, 0, sizeof op); op.salt = 451 + i;
        L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP + 10 + (uint32_t)i; L.expiry = TIP + 500;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 20, NOW) == GZ_DISC_OK);
    }
    CHECK(RD.n_listings == 5);
    CHECK(shown(TIP + 19, out, 16) == 4 && out[3].start_height == TIP + 10);   /* Kills disc-a4-cap. */   /* Kills disc-a4-rank. */
}

/* The reader's bounds: full tables drop (L8), never grow, and a full
 * withdrawal table still takes a withdrawal that hides a held listing. */
static void test_bounds(void)
{
    static tkey_t keys[40];
    gz_disc_entry_t out[8];
    uint8_t ob[600], id[32], a[200], opc[36];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i, j;
    size_t n;
    char label[32];

    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 33; i++) {
        snprintf(label, sizeof label, "bounds %d", i);
        keys[i] = test_key(label);
    }
    /* 32 hosts x 4 lobbies, each host on its own coin, fill the coin-backed
     * places (M-2: coinless listings have places of their own). */
    for (i = 0; i < 32; i++) {
        outpoint("bounds coin", (uint32_t)i, opc);
        put_coin(opc, COIN.x, 100000, 10, 0);
        L.anchor = a; L.anchor_len = mk_anchor(keys[i].pub, opc, VALID_UNTIL, &COIN, a);
        for (j = 0; j < 4; j++) {
            memset(&op, 0, sizeof op); op.host = keys[i].pub; op.salt = 1 + i * 4 + j;
            n = mk_outer(&op, ob, sizeof ob);
            L.signer = &keys[i]; L.outer = ob; L.outer_len = n;
            L.start = TIP; L.expiry = TIP + (j == 0 && i == 0 ? 10u : 500u);
            mk_listing(&L, &o);
            CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
        }
    }
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    memset(&op, 0, sizeof op); op.host = keys[32].pub; op.salt = 999;
    n = mk_outer(&op, ob, sizeof ob);
    outpoint("bounds coin", 32, opc);
    put_coin(opc, COIN.x, 100000, 10, 0);
    L.anchor = a; L.anchor_len = mk_anchor(keys[32].pub, opc, VALID_UNTIL, &COIN, a);
    L.signer = &keys[32]; L.outer = ob; L.outer_len = n; L.start = TIP; L.expiry = TIP + 500;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_E_FULL);   /* Kills disc-full-listings. */
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    /* Once one has expired, the newcomer takes its place. */
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_OK);   /* Kills disc-full-dead. */
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    /* 256 withdrawals of lobbies nobody listed, by a host with nothing held. */
    for (i = 0; i < (int)GZ_DISC_READER_WITHDRAWALS; i++) {
        memset(id, 0, 32); id[0] = (uint8_t)i; id[1] = (uint8_t)(i >> 8); id[2] = 0xee;
        mk_withdrawal(&OTHER, id, TIP + (uint32_t)(i % 7), &o);
        CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 10) == GZ_DISC_OK);
    }
    CHECK(RD.n_tombs == GZ_DISC_READER_WITHDRAWALS);
    /* One more of those: dropped. */
    memset(id, 0x77, 32);
    mk_withdrawal(&OTHER, id, TIP, &o);
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 10) == GZ_DISC_E_FULL);   /* Kills disc-full-orphan. */
    /* A withdrawal hiding a held listing evicts one of them, and hides it. */
    memset(&op, 0, sizeof op); op.host = keys[5].pub; op.salt = 1 + 5 * 4 + 2;
    n = mk_outer(&op, ob, sizeof ob);
    gz_terms_outer_digest(ob, n, id);
    mk_withdrawal(&keys[5], id, TIP + 10, &o);
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 10) == GZ_DISC_OK);   /* Kills disc-full-hides. */
    CHECK(RD.n_tombs == GZ_DISC_READER_WITHDRAWALS && RD.n_listings == GZ_DISC_READER_LISTINGS - 1);
    {
        size_t total = 0;
        gz_disc_reader_shown(&RD, TIP + 10, NOW, out, 8, &total);
        CHECK(total == GZ_DISC_READER_LISTINGS - 1);
        CHECK(gz_disc_reader_shown(&RD, TIP + 10, NOW, out, 8, NULL) == 8);   /* Kills disc-out-cap. */
        CHECK(gz_disc_reader_shown(&RD, TIP + 10, NOW, NULL, 0, &total) == 0 && total == GZ_DISC_READER_LISTINGS - 1);
    }
    /* The evicted one was the oldest withdrawn_height (TIP + 0). */
    {
        int still = 0;
        for (i = 0; i < (int)RD.n_tombs; i++) if (RD.tombs[i].withdrawn_height == TIP) still++;
        CHECK(still == 36);   /* 37 of the 256 had height TIP (i % 7 == 0); one went */   /* Kills disc-full-oldest. */
    }
}

/* The builders: a signature handed in that does not verify, bad inputs; the
 * reader's network; arguments. */
static void test_builders_and_arguments(void)
{
    gz_disc_listing_in_t in;
    gz_disc_ctx_t c = ctx_default();
    gz_disc_checked_t ck;
    gz_disc_withdrawal_t w;
    uint8_t b[6000], id[32], big[5000], dg[32], sig[64];
    size_t n = 7, bl = 7;
    gz_disc_reader_t *r = &RD;

    memset(&in, 0, sizeof in);
    in.outer = T1; in.outer_len = T1N; in.start_height = TIP; in.expiry_height = TIP + 10;
    /* A signature with one bit flipped, or another key's over the same
     * digest: refused, nothing returned. */
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, dg) == GZ_DISC_OK);
    schnorr(&HOST, dg, sig);
    sig[5] ^= 1;
    CHECK(gz_disc_listing_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_E_SIG_IN && n == 0);   /* Kills disc-build-verify. */
    schnorr(&OTHER, dg, sig);
    CHECK(gz_disc_listing_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_E_SIG_IN && n == 0);
    schnorr(&HOST, dg, sig);
    CHECK(gz_disc_listing_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_OK && n == bl + 66);
    gz_terms_outer_digest(T1, T1N, id);
    CHECK(gz_disc_withdrawal_prepare(HOST.pub, id, TIP, &CRYPTO, b, sizeof b, &bl, dg) == GZ_DISC_OK);
    schnorr(&OTHER, dg, sig);
    CHECK(gz_disc_withdrawal_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_E_SIG_IN && n == 0);   /* Kills disc-build-verify-w. */
    schnorr(&HOST, dg, sig);
    CHECK(gz_disc_withdrawal_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_OK && n == GZ_DISC_WITHDRAWAL_LEN);
    /* A seal over bytes that are not what a prepare wrote: refused. */
    CHECK(gz_disc_withdrawal_seal(b, sizeof b, bl - 1, sig, &CRYPTO, &n) == GZ_DISC_E_ARGUMENT && n == 0);
    CHECK(gz_disc_listing_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_E_ARGUMENT && n == 0);
    CHECK(gz_disc_listing_seal(b, sizeof b, bl, NULL, &CRYPTO, &n) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_listing_seal(b, sizeof b, bl, sig, NULL, &n) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_withdrawal_seal(b, sizeof b, bl, sig, NULL, &n) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_coin_anchor_build(CHAIN, HOST.pub, D2_OP, TIP, COIN.x, NULL, &CRYPTO, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    /* Inputs a builder refuses. */
    CHECK(gz_disc_listing_prepare(&in, b, 100, &bl, dg) == GZ_DISC_E_ARGUMENT && bl == 0);
    CHECK(gz_disc_listing_prepare(&in, b, 37 + T1N + 12, &bl, dg) == GZ_DISC_E_ARGUMENT);   /* no room for 240 */
    CHECK(gz_disc_listing_prepare(&in, b, 37 + T1N + 12 + 65, &bl, dg) == GZ_DISC_E_ARGUMENT);   /* Kills disc-build-room. */
    CHECK(gz_disc_listing_prepare(&in, b, 37 + T1N + 12 + 66, &bl, dg) == GZ_DISC_OK && bl == 37 + T1N + 12);
    schnorr(&HOST, dg, sig);
    CHECK(gz_disc_listing_seal(b, 37 + T1N + 12 + 66, bl, sig, &CRYPTO, &n) == GZ_DISC_OK);
    CHECK(gz_disc_listing_seal(b, 37 + T1N + 12 + 65, bl, sig, &CRYPTO, &n) == GZ_DISC_E_ARGUMENT && n == 0);
    in.expiry_height = TIP - 1;
    CHECK(build_listing(&in, &HOST, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    in.expiry_height = TIP + 1008;
    CHECK(build_listing(&in, &HOST, b, sizeof b, &n) == GZ_DISC_OK);
    in.outer_len = 5;
    CHECK(build_listing(&in, &HOST, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    in.outer_len = 0;
    CHECK(build_listing(&in, &HOST, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    in.outer_len = T1N;
    {
        uint8_t ob[600];
        outer_opts_t op;
        memset(&op, 0, sizeof op); op.profile = 4;
        in.outer = ob; in.outer_len = mk_outer(&op, ob, sizeof ob);
        CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, dg) == GZ_DISC_E_ARGUMENT);   /* Kills disc-build-circle. */
        in.outer = T1; in.outer_len = T1N;
    }
    memset(big, 0, sizeof big);
    in.anchor = big; in.anchor_len = 10;
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, dg) == GZ_DISC_E_ARGUMENT);
    in.anchor_len = 601;
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, dg) == GZ_DISC_E_ARGUMENT);
    in.anchor = NULL; in.anchor_len = 0;
    CHECK(gz_disc_listing_prepare(NULL, b, sizeof b, &bl, dg) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &bl, NULL) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_withdrawal_prepare(HOST.pub, id, TIP, &CRYPTO, b, 140, &bl, dg) == GZ_DISC_E_ARGUMENT);   /* Kills disc-put-room. */
    CHECK(gz_disc_withdrawal_prepare(HOST.pub, id, TIP, &CRYPTO, b, 141, &bl, dg) == GZ_DISC_OK);
    CHECK(gz_disc_withdrawal_prepare(HOST.pub, id, TIP, NULL, b, 141, &bl, dg) == GZ_DISC_E_ARGUMENT);
    {
        uint8_t bad[33];
        memset(bad, 0, 33); bad[0] = 2;
        CHECK(gz_disc_withdrawal_prepare(bad, id, TIP, &CRYPTO, b, sizeof b, &bl, dg) == GZ_DISC_E_ARGUMENT);   /* Kills disc-build-wd-point. */
    }
    CHECK(build_anchor(HOST.pub, D2_OP, TIP, &COIN, b, 109, &n) == GZ_DISC_E_ARGUMENT);
    /* The reader: signet only; a crypto provider required; bad carriers. */
    {
        gz_disc_ctx_t x = c;
        x.chain[0] ^= 1;
        CHECK(gz_disc_reader_init(r, &x) == GZ_DISC_E_CHAIN);   /* Kills disc-init-signet. */
        x = c; x.crypto = NULL;
        CHECK(gz_disc_reader_init(r, &x) == GZ_DISC_E_ARGUMENT);
        CHECK(gz_disc_reader_init(r, &c) == GZ_DISC_OK);
        CHECK(gz_disc_reader_add_listing(r, D4, D4N, (gz_disc_carrier_t)3, TIP, NOW) == GZ_DISC_E_ARGUMENT);
        CHECK(gz_disc_reader_add_listing(r, D4, D4N, (gz_disc_carrier_t)0, TIP, NOW) == GZ_DISC_E_ARGUMENT);
        CHECK(gz_disc_reader_add_listing(r, NULL, 0, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_E_ARGUMENT);
        CHECK(gz_disc_reader_add_withdrawal(r, NULL, 0, TIP) == GZ_DISC_E_ARGUMENT);
        CHECK(gz_disc_reader_shown(NULL, TIP, NOW, NULL, 0, NULL) == 0);
    }
    CHECK(gz_disc_listing_check(D4, D4N, NULL, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_withdrawal_check(D4W_B, D4WN, NULL, TIP, &w) == GZ_DISC_E_ARGUMENT);
    {
        gz_disc_ctx_t x = c;
        x.crypto = NULL;
        CHECK(gz_disc_listing_check(D4, D4N, &x, GZ_DISC_DIRECT, TIP, NOW, &ck) == GZ_DISC_E_ARGUMENT);
    }
    CHECK(gz_disc_listing_parse(NULL, 0, NULL) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_withdrawal_parse(NULL, 0, NULL) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_anchor_parse(NULL, 0, NULL) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_allowance(5, 0) == 0);
    /* Every code has a name. */
    {
        int e, ok = 1;
        for (e = GZ_DISC_OK; e <= GZ_DISC_E_ARGUMENT; e++)
            if (strcmp(gz_disc_err_name((gz_disc_err_t)e), "?") == 0) ok = 0;
        CHECK(ok && strcmp(gz_disc_err_name((gz_disc_err_t)999), "?") == 0);
        CHECK(strcmp(gz_disc_err_name(GZ_DISC_E_WITHDRAWN), "withdrawn") == 0);
    }
}

/* 07-discovery.md T-DC6's part that this piece can show: nothing here moves
 * money or asks the chain for anything but coin facts. A whole find-and-read
 * flow calls the chain view only for coin lookups and signs nothing. */
/* The faults the first mutation run left alive, each a test of its own. */
static void test_mutation_followups(void)
{
    gz_disc_listing_in_t in;
    gz_disc_entry_t out[8];
    uint8_t b[6000], id[32], zero[16], a[200], dg[32];
    size_t n = 0;
    buf_t o;
    lst_t L;

    /* An anchor that is not one kind of 9.1 is refused before anything is
     * handed out to be signed. */
    memset(&in, 0, sizeof in);
    in.outer = T1; in.outer_len = T1N; in.start_height = TIP; in.expiry_height = TIP + 10;
    memset(zero, 0, sizeof zero);
    in.anchor = zero; in.anchor_len = sizeof zero;
    memset(dg, 0, sizeof dg);
    n = 7;
    CHECK(gz_disc_listing_prepare(&in, b, sizeof b, &n, dg) == GZ_DISC_E_ARGUMENT && n == 0);   /* Kills disc-build-anchor. */
    {
        static const uint8_t z32[32] = {0};
        CHECK(memcmp(dg, z32, 32) == 0);
    }
    /* A withdrawal arriving at withdrawn_height + 1,013 is still kept (W2). */
    gz_terms_outer_digest(T1, T1N, id);
    reader();
    mk_withdrawal(&HOST, id, TIP, &o);
    CHECK(gz_disc_reader_add_withdrawal(&RD, o.b, o.n, TIP + 1013) == GZ_DISC_OK && RD.n_tombs == 1);   /* Kills disc-w2-past. */
    /* The shown list does not rely on the tables' invariant: a listing held
     * beside its own withdrawal (put there by hand) is not shown. */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    memcpy(RD.tombs[0].host_key, HOST.pub, 33);
    memcpy(RD.tombs[0].listing_id, id, 32);
    RD.tombs[0].withdrawn_height = TIP;
    RD.n_tombs = 1;
    CHECK(shown(TIP, out, 8) == 0);   /* Kills disc-w3-shown. */
    /* Past the outer deadline a held listing is no longer shown (5.1). */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_shown(&RD, TIP, 1794441600ull - 1, out, 8, NULL) == 1);
    CHECK(gz_disc_reader_shown(&RD, TIP, 1794441600ull, out, 8, NULL) == 0);   /* Kills disc-live-deadline. */
    CHECK(RD.n_listings == 0);
    /* A chain view whose answer about the coin's script changes: the re-check
     * drops the listing (only a P2TR output can anchor). */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
    COINS[0].c.script[0] = 0x00;
    CHECK(shown(TIP + 7, out, 8) == 0 && RD.n_listings == 0);   /* Kills disc-a2-script. */
    /* A3 takes the smallest value its coin's listings last saw: two Nostr
     * listings on one coin, one re-checked lower (10,000: allowance 1). */
    reader();
    put_coin(D2_OP, COIN.x, 40000, 10, 0);
    memset(&L, 0, sizeof L);
    L.anchor = a; L.anchor_len = mk_anchor(HOST.pub, D2_OP, VALID_UNTIL, &COIN, a);
    {
        uint8_t ob[600];
        outer_opts_t op;
        buf_t first;
        memset(&op, 0, sizeof op); op.salt = 600;
        L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP; L.expiry = TIP + 500;
        mk_listing(&L, &first);
        CHECK(gz_disc_reader_add_listing(&RD, first.b, first.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
        memset(&op, 0, sizeof op); op.salt = 601;
        L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP + 1;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP + 1, NOW) == GZ_DISC_OK);
        CHECK(shown(TIP + 1, out, 8) == 2);
        put_coin(D2_OP, COIN.x, 10000, 10, 0);
        CHECK(gz_disc_reader_add_listing(&RD, first.b, first.n, GZ_DISC_NOSTR, TIP + 2, NOW) == GZ_DISC_OK);
        CHECK(shown(TIP + 2, out, 8) == 1 && out[0].start_height == TIP + 1);   /* Kills disc-a3-min. */
    }
}

/* Reading signs nothing: the module has no signing port at all (CI's signer
 * boundary check counts any), and a whole read of a listing and its
 * withdrawal ends with nothing shown. */
static void test_no_signing_on_read(void)
{
    gz_disc_entry_t out[4];
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_withdrawal(&RD, D4W_B, D4WN, TIP + 10) == GZ_DISC_OK);
    CHECK(shown(TIP + 10, out, 4) == 0 && RD.n_listings == 0 && RD.n_tombs == 1);
}

/* ------------------------------------------------------------ review of #389 */

/* M-1: one host with one coin of 2,500 sat (allowance 1) sends 200 Nostr
 * lobbies. The reader holds at most one of them (A3 at insert), and a second
 * host's listing from a direct query is accepted and shown, then and 499
 * blocks later. */
static void test_m1_one_coin_cannot_fill(void)
{
    gz_disc_entry_t out[8];
    uint8_t ob[600], a[200], op_small[36];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i, refused = 0;
    size_t an;
    gz_disc_err_t e;

    reader();
    outpoint("m1 small coin", 0, op_small);
    put_coin(op_small, COIN.x, 2500, 10, 0);
    an = mk_anchor(HOST.pub, op_small, VALID_UNTIL, &COIN, a);
    memset(&L, 0, sizeof L);
    for (i = 0; i < 200; i++) {
        memset(&op, 0, sizeof op); op.salt = 1000 + i;
        L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
        L.start = TIP; L.expiry = TIP + 500; L.anchor = a; L.anchor_len = an;
        mk_listing(&L, &o);
        e = gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW);
        if (e == GZ_DISC_E_OVER_CAP) refused++;
        else CHECK(e == GZ_DISC_OK);
    }
    CHECK(RD.n_listings == 1);   /* Kills disc-ins-coin. */
    CHECK(refused > 0);
    /* The honest second host, asked directly. */
    memset(&op, 0, sizeof op); op.host = OTHER.pub; op.salt = 1300;
    memset(&L, 0, sizeof L);
    L.signer = &OTHER; L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
    L.start = TIP; L.expiry = TIP + 600;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP, out, 8) == 2);
    CHECK(shown(TIP + 499, out, 8) == 2);
    /* A coin below unit / 4 backs no Nostr listing: refused at once. */
    reader();
    put_coin(op_small, COIN.x, 2499, 10, 0);
    memset(&L, 0, sizeof L);
    memset(&op, 0, sizeof op); op.salt = 1000;
    L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
    L.start = TIP; L.expiry = TIP + 500; L.anchor = a; L.anchor_len = an;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_E_OVER_CAP);
    CHECK(RD.n_listings == 0);
    /* The same bytes from the host directly: held (no coin cap there). */
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK && RD.n_listings == 1);
}

/* M-1, the host cap at insert (A4, A5): ten listings of one host hold four,
 * the latest starts; an older fifth is refused, a newer one takes the place
 * of the oldest held. */
static void test_m1_host_cap_at_insert(void)
{
    gz_disc_entry_t out[8];
    uint8_t ob[600];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i, ok = 1;
    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 10; i++) {
        memset(&op, 0, sizeof op); op.salt = 1400 + i;
        L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
        L.start = TIP + (uint32_t)i; L.expiry = TIP + 500;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 9, NOW) == GZ_DISC_OK);
    }
    CHECK(RD.n_listings == GZ_DISC_HOST_CAP);   /* Kills disc-ins-host, disc-ins-drop, disc-ins-drop-apply. */
    for (i = 0; i < (int)RD.n_listings; i++) if (RD.listings[i].start_height < TIP + 6) ok = 0;
    CHECK(ok);   /* Kills disc-ins-rank. */
    /* Older than all four held: refused. */
    memset(&op, 0, sizeof op); op.salt = 1420;
    L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP + 1;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 9, NOW) == GZ_DISC_E_OVER_CAP);
    CHECK(shown(TIP + 9, out, 8) == 4 && out[0].start_height == TIP + 9 && out[3].start_height == TIP + 6);
    /* Once the four held have expired they do not count: an older start is held. */
    L.expiry = TIP + 600;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 500, NOW) == GZ_DISC_OK);   /* Kills disc-ins-live. */
}

/* M-1, room for a host the user asked: a table full of Nostr listings (32
 * hosts, each 4 lobbies on its own coin of 100,000 sat) still takes a listing
 * from a direct query, in place of a Nostr one. Another Nostr listing is
 * refused; a table full of direct answers refuses a direct one too (L8). */
static void test_m1_direct_room(void)
{
    static tkey_t keys[40];
    gz_disc_entry_t out[8];
    uint8_t ob[600], a[200], opc[36];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i, j, direct = 0;
    size_t an;
    char label[32];

    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 33; i++) {
        snprintf(label, sizeof label, "bounds %d", i);
        keys[i] = test_key(label);
    }
    for (i = 0; i < 32; i++) {
        outpoint("m1 coin", (uint32_t)i, opc);
        put_coin(opc, COIN.x, 100000, 10, 0);
        an = mk_anchor(keys[i].pub, opc, VALID_UNTIL, &COIN, a);
        for (j = 0; j < 4; j++) {
            memset(&op, 0, sizeof op); op.host = keys[i].pub; op.salt = 1 + i * 4 + j;
            L.signer = &keys[i]; L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
            L.start = TIP; L.expiry = TIP + 500; L.anchor = a; L.anchor_len = an;
            mk_listing(&L, &o);
            CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
        }
    }
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    /* Another Nostr listing (a 33rd host): full. */
    outpoint("m1 coin", 99, opc);
    put_coin(opc, COIN.x, 100000, 10, 0);
    memset(&op, 0, sizeof op); op.host = keys[32].pub; op.salt = 999;
    L.signer = &keys[32]; L.outer_len = mk_outer(&op, ob, sizeof ob);
    L.anchor_len = mk_anchor(keys[32].pub, opc, VALID_UNTIL, &COIN, a);
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_E_FULL);
    /* The same host asked directly, on its coin: held, in place of a Nostr
     * one (a coin-backed direct answer; M-2 keeps coinless ones apart). */
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);   /* Kills disc-ins-direct. */
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    {
        size_t total = 0;
        gz_disc_reader_shown(&RD, TIP, NOW, out, 8, &total);
        CHECK(total == GZ_DISC_READER_LISTINGS);
    }
    for (i = 0; i < (int)RD.n_listings; i++) if (RD.listings[i].carriers & GZ_DISC_DIRECT) direct++;
    CHECK(direct == 1);
    /* The Nostr entry that went was from a host holding the most, its last by A5. */
    {
        int per[33], most = 0;
        memset(per, 0, sizeof per);
        for (i = 0; i < (int)RD.n_listings; i++)
            for (j = 0; j < 33; j++) if (memcmp(RD.listings[i].host_key, keys[j].pub, 33) == 0) per[j]++;
        for (j = 0; j < 32; j++) if (per[j] == 3) most++;
        CHECK(most == 1 && per[32] == 1);   /* Kills disc-ins-victim. */
    }
    /* Three more of that host's lobbies, asked directly, with an earlier
     * start: it now holds 4, all seen directly and last by A5. A fifth host's
     * direct answer still takes a Nostr entry's place, never a direct one. */
    for (i = 0; i < 3; i++) {
        memset(&op, 0, sizeof op); op.host = keys[32].pub; op.salt = 1000 + i;
        L.signer = &keys[32]; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP - 1;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    }
    memset(&op, 0, sizeof op); op.host = OTHER.pub; op.salt = 1010;
    outpoint("m1 coin", 100, opc);
    put_coin(opc, COIN.x, 100000, 10, 0);
    L.anchor_len = mk_anchor(OTHER.pub, opc, VALID_UNTIL, &COIN, a);
    L.signer = &OTHER; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    direct = 0;
    for (i = 0; i < (int)RD.n_listings; i++) if (RD.listings[i].carriers & GZ_DISC_DIRECT) direct++;
    CHECK(direct == 5 && RD.n_listings == GZ_DISC_READER_LISTINGS);   /* Kills disc-ins-skip-direct. */
    /* M-2: a coinless direct answer goes into the coinless places; every
     * coin-backed entry stays. */
    memset(&op, 0, sizeof op); op.host = OTHER.pub; op.salt = 1011;
    L.anchor = NULL; L.anchor_len = 0;
    L.signer = &OTHER; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS + 1);
    {
        int coins = 0;
        for (i = 0; i < (int)RD.n_listings; i++) if (RD.listings[i].coin) coins++;
        CHECK(coins == (int)GZ_DISC_READER_LISTINGS);   /* Kills disc-m2-kind. */
    }
}

/* M-2 (review of #396), hostile first: listings without a coin (a direct
 * answer needs none) cannot push coin-backed ones out. 128 coin-backed
 * entries, then 33 coinless hosts polled (not chosen by the user): 32 are
 * held in the coinless places, the 33rd is refused, and every coin-backed
 * entry stays. A host the user added (DIRECT | CHOSEN) still gets a coinless
 * place, from a host it did not choose, and keeps it. */
static void test_m2_coinless(void)
{
    static tkey_t keys[40], polled[34], chosen;
    uint8_t ob[600], a[200], opc[36];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i, j, coins, coinless, has_chosen;
    size_t an, total = 0;
    char label[32];

    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 32; i++) {
        snprintf(label, sizeof label, "bounds %d", i);
        keys[i] = test_key(label);
    }
    for (i = 0; i < 32; i++) {   /* the same 128 listings as test_m1_direct_room */
        outpoint("m1 coin", (uint32_t)i, opc);
        put_coin(opc, COIN.x, 100000, 10, 0);
        an = mk_anchor(keys[i].pub, opc, VALID_UNTIL, &COIN, a);
        for (j = 0; j < 4; j++) {
            memset(&op, 0, sizeof op); op.host = keys[i].pub; op.salt = 1 + i * 4 + j;
            L.signer = &keys[i]; L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
            L.start = TIP; L.expiry = TIP + 500; L.anchor = a; L.anchor_len = an;
            mk_listing(&L, &o);
            CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
        }
    }
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    L.anchor = NULL; L.anchor_len = 0;
    for (i = 0; i < 33; i++) {
        snprintf(label, sizeof label, "m2 polled %d", i);
        polled[i] = test_key(label);
        memset(&op, 0, sizeof op); op.host = polled[i].pub; op.salt = 3000 + i;
        L.signer = &polled[i]; L.outer_len = mk_outer(&op, ob, sizeof ob);
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) ==
              (i < 32 ? GZ_DISC_OK : GZ_DISC_E_FULL));   /* Kills disc-m2-two. */   /* Kills disc-m2-cap. */
    }
    coins = coinless = 0;
    for (i = 0; i < (int)RD.n_listings; i++) {
        if (RD.listings[i].coin) coins++;
        else coinless++;
    }
    CHECK(coins == (int)GZ_DISC_READER_LISTINGS && coinless == (int)GZ_DISC_READER_COINLESS);   /* Kills disc-m2-kind. */
    gz_disc_reader_shown(&RD, TIP, NOW, NULL, 0, &total);
    CHECK(total == GZ_DISC_READER_ALL);
    /* a host the user added */
    chosen = test_key("m2 chosen");
    memset(&op, 0, sizeof op); op.host = chosen.pub; op.salt = 3100;
    L.signer = &chosen; L.outer_len = mk_outer(&op, ob, sizeof ob);
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, (gz_disc_carrier_t)(GZ_DISC_DIRECT | GZ_DISC_CHOSEN), TIP, NOW) ==
          GZ_DISC_OK);   /* Kills disc-m2-chosen. */
    /* the 33rd polled host again: still refused, and the chosen entry stays */
    memset(&op, 0, sizeof op); op.host = polled[32].pub; op.salt = 3000 + 32;
    L.signer = &polled[32]; L.outer_len = mk_outer(&op, ob, sizeof ob);
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_E_FULL);
    coins = coinless = has_chosen = 0;
    for (i = 0; i < (int)RD.n_listings; i++) {
        if (RD.listings[i].coin) coins++;
        else coinless++;
        if (memcmp(RD.listings[i].host_key, chosen.pub, 33) == 0) has_chosen = 1;
    }
    CHECK(coins == (int)GZ_DISC_READER_LISTINGS && coinless == (int)GZ_DISC_READER_COINLESS && has_chosen);   /* Kills disc-m2-skip-coin. */
    /* a carrier the reader does not take */
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, (gz_disc_carrier_t)(GZ_DISC_NOSTR | GZ_DISC_CHOSEN), TIP, NOW) ==
          GZ_DISC_E_ARGUMENT);   /* Kills disc-m2-carrier. */

    /* Which coinless entry goes. Polled host P0 holds 3, P1 to P25 one each,
     * chosen host CA 4: full. A second chosen host CB takes P0's last place:
     * a host not chosen before a chosen one, then the host holding the most. */
    {
        static tkey_t pb[26], ca, cb, hx;
        int per0 = 0, perca = 0, ones = 0;
        reader();
        memset(&L, 0, sizeof L);
        L.outer = ob; L.start = TIP; L.expiry = TIP + 500;
        for (i = 0; i < 26; i++) {
            snprintf(label, sizeof label, "m2b polled %d", i);
            pb[i] = test_key(label);
            for (j = 0; j < (i == 0 ? 3 : 1); j++) {
                memset(&op, 0, sizeof op); op.host = pb[i].pub; op.salt = 3200 + i * 4 + j;
                L.signer = &pb[i]; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP + (uint32_t)j;
                mk_listing(&L, &o);
                CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 3, NOW) == GZ_DISC_OK);
            }
        }
        ca = test_key("m2b chosen a");
        for (j = 0; j < 4; j++) {
            memset(&op, 0, sizeof op); op.host = ca.pub; op.salt = 3400 + j;
            L.signer = &ca; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
            mk_listing(&L, &o);
            CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, (gz_disc_carrier_t)(GZ_DISC_DIRECT | GZ_DISC_CHOSEN), TIP + 3,
                                             NOW) == GZ_DISC_OK);
        }
        CHECK(RD.n_listings == GZ_DISC_READER_COINLESS);
        cb = test_key("m2b chosen b");
        memset(&op, 0, sizeof op); op.host = cb.pub; op.salt = 3500;
        L.signer = &cb; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, (gz_disc_carrier_t)(GZ_DISC_DIRECT | GZ_DISC_CHOSEN), TIP + 3,
                                         NOW) == GZ_DISC_OK);
        for (i = 0; i < (int)RD.n_listings; i++) {
            if (memcmp(RD.listings[i].host_key, pb[0].pub, 33) == 0) per0++;
            if (memcmp(RD.listings[i].host_key, ca.pub, 33) == 0) perca++;
            for (j = 1; j < 26; j++) if (memcmp(RD.listings[i].host_key, pb[j].pub, 33) == 0) ones++;
        }
        CHECK(perca == 4);   /* Kills disc-m2-prefer. */
        CHECK(per0 == 2 && ones == 25);   /* Kills disc-m2-victim. */
        /* A lobby held coin-backed, then a coinless version that replaces it
         * (L6: the smaller expiry): it moves to the coinless places, which
         * stay at 32. */
        hx = test_key("m2b coin host");
        outpoint("m2b coin", 0, opc);
        put_coin(opc, COIN.x, 100000, 10, 0);
        memset(&op, 0, sizeof op); op.host = hx.pub; op.salt = 3600;
        L.signer = &hx; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
        L.anchor = a; L.anchor_len = mk_anchor(hx.pub, opc, VALID_UNTIL, &COIN, a);
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 3, NOW) == GZ_DISC_OK);
        L.anchor = NULL; L.anchor_len = 0; L.expiry = TIP + 400;
        mk_listing(&L, &o);
        CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 3, NOW) == GZ_DISC_OK);
        coins = coinless = 0;
        for (i = 0; i < (int)RD.n_listings; i++) {
            if (RD.listings[i].coin) coins++;
            else coinless++;
        }
        CHECK(coins == 0 && coinless == (int)GZ_DISC_READER_COINLESS);   /* Kills disc-m2-other-kind. */
        /* A host holding 3 coin-backed entries and no coinless one: its
         * coinless listing counts only its coinless places (none), so it may
         * take a place of CA, which holds 4. */
        hx = test_key("m2b mixed host");
        outpoint("m2b coin", 1, opc);
        put_coin(opc, COIN.x, 100000, 10, 0);
        L.anchor = a; L.anchor_len = mk_anchor(hx.pub, opc, VALID_UNTIL, &COIN, a); L.expiry = TIP + 500;
        for (j = 0; j < 4; j++) {
            if (j == 3) { L.anchor = NULL; L.anchor_len = 0; }
            memset(&op, 0, sizeof op); op.host = hx.pub; op.salt = 3700 + j;
            L.signer = &hx; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
            mk_listing(&L, &o);
            CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 3, NOW) == GZ_DISC_OK);   /* Kills disc-m2-host-kind. */
        }
    }
}

/* M-1, the two choices inside the caps. (a) The direct query's place comes
 * from the host holding the most: with 31 hosts at 4 and four at 1, a host
 * at 1 keeps its place. (b) The coin cap counts only Nostr-only listings of
 * the coin: a direct listing on the same coin, started later, does not use
 * up the coin's one Nostr place. */
static void test_m1_cap_choices(void)
{
    static tkey_t keys[40];
    uint8_t ob[600], a[200], opc[36];
    buf_t o;
    lst_t L;
    outer_opts_t op;
    int i, j, singles = 0;
    size_t an;
    char label[32];

    reader();
    memset(&L, 0, sizeof L);
    for (i = 0; i < 35; i++) {
        snprintf(label, sizeof label, "bounds %d", i);
        keys[i] = test_key(label);
    }
    for (i = 0; i < 35; i++) {
        outpoint("m1 coin", (uint32_t)i, opc);
        put_coin(opc, COIN.x, 100000, 10, 0);
        an = mk_anchor(keys[i].pub, opc, VALID_UNTIL, &COIN, a);
        for (j = 0; j < (i < 31 ? 4 : 1); j++) {
            memset(&op, 0, sizeof op); op.host = keys[i].pub; op.salt = 1 + i * 4 + j;
            L.signer = &keys[i]; L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
            L.start = TIP; L.expiry = TIP + 500; L.anchor = a; L.anchor_len = an;
            mk_listing(&L, &o);
            CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP, NOW) == GZ_DISC_OK);
        }
    }
    CHECK(RD.n_listings == GZ_DISC_READER_LISTINGS);
    memset(&op, 0, sizeof op); op.host = OTHER.pub; op.salt = 1500;
    memset(&L, 0, sizeof L);
    outpoint("m1 coin", 101, opc);
    put_coin(opc, COIN.x, 100000, 10, 0);
    L.anchor = a; L.anchor_len = mk_anchor(OTHER.pub, opc, VALID_UNTIL, &COIN, a);   /* coin-backed (M-2) */
    L.signer = &OTHER; L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
    L.start = TIP; L.expiry = TIP + 500;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    for (j = 31; j < 35; j++)
        for (i = 0; i < (int)RD.n_listings; i++)
            if (memcmp(RD.listings[i].host_key, keys[j].pub, 33) == 0) singles++;
    CHECK(singles == 4);   /* Kills disc-ins-victim. */
    /* (b) */
    reader();
    outpoint("m1 small coin", 0, opc);
    put_coin(opc, COIN.x, 2500, 10, 0);   /* allowance 1 */
    an = mk_anchor(HOST.pub, opc, VALID_UNTIL, &COIN, a);
    memset(&L, 0, sizeof L);
    memset(&op, 0, sizeof op); op.salt = 1600;
    L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob);
    L.start = TIP + 1; L.expiry = TIP + 500; L.anchor = a; L.anchor_len = an;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 1, NOW) == GZ_DISC_OK);
    memset(&op, 0, sizeof op); op.salt = 1601;
    L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_NOSTR, TIP + 1, NOW) == GZ_DISC_OK);   /* Kills disc-ins-coin-group. */
    CHECK(RD.n_listings == 2);
}

/* L-1: a withdrawal that hid a held listing is not the first to go when the
 * withdrawal table is full: free withdrawals from a key never seen with a
 * listing go first, so the withdrawn lobby is never shown again. */
static void test_l1_hiding_tomb_kept(void)
{
    gz_disc_entry_t out[8];
    uint8_t ob[600], id[32], id_k0[32];
    buf_t o, w;
    lst_t L;
    outer_opts_t op;
    int i;
    tkey_t k0 = test_key("bounds 0");

    reader();
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_withdrawal(&RD, D4W_B, D4WN, TIP + 10) == GZ_DISC_OK && RD.n_listings == 0);
    /* 255 free withdrawals of lobbies nobody listed, withdrawn later. */
    for (i = 0; i < (int)GZ_DISC_READER_WITHDRAWALS - 1; i++) {
        memset(id, 0, 32); id[0] = (uint8_t)i; id[1] = 0x5a;
        mk_withdrawal(&OTHER, id, TIP + 16, &w);
        CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 10) == GZ_DISC_OK);
    }
    CHECK(RD.n_tombs == GZ_DISC_READER_WITHDRAWALS);
    /* A third host's lobby, then its withdrawal: it hides a held listing, so
     * it takes a place. */
    memset(&op, 0, sizeof op); op.host = k0.pub; op.salt = 1500;
    memset(&L, 0, sizeof L);
    L.signer = &k0; L.outer = ob; L.outer_len = mk_outer(&op, ob, sizeof ob); L.start = TIP; L.expiry = TIP + 500;
    mk_listing(&L, &o);
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_OK);
    gz_terms_outer_digest(ob, L.outer_len, id_k0);
    mk_withdrawal(&k0, id_k0, TIP + 10, &w);
    CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 10) == GZ_DISC_OK && RD.n_listings == 0);
    /* T1's withdrawal is still held: D4 replayed is refused, never shown. */
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP + 10, NOW) == GZ_DISC_E_WITHDRAWN);   /* Kills disc-tomb-hid, disc-tomb-hid-set. */
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_E_WITHDRAWN);
    CHECK(shown(TIP + 10, out, 8) == 0);
    /* The other order: the withdrawal first (it hid nothing yet), then the
     * listing, refused, which marks it; the same flood does not evict it. */
    reader();
    CHECK(gz_disc_reader_add_withdrawal(&RD, D4W_B, D4WN, TIP + 10) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_NOSTR, TIP + 10, NOW) == GZ_DISC_E_WITHDRAWN);
    for (i = 0; i < (int)GZ_DISC_READER_WITHDRAWALS - 1; i++) {
        memset(id, 0, 32); id[0] = (uint8_t)i; id[1] = 0x5a;
        mk_withdrawal(&OTHER, id, TIP + 16, &w);
        CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 10) == GZ_DISC_OK);
    }
    CHECK(gz_disc_reader_add_listing(&RD, o.b, o.n, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_OK);
    mk_withdrawal(&k0, id_k0, TIP + 10, &w);
    CHECK(gz_disc_reader_add_withdrawal(&RD, w.b, w.n, TIP + 10) == GZ_DISC_OK && RD.n_listings == 0);
    CHECK(gz_disc_reader_add_listing(&RD, D4, D4N, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_E_WITHDRAWN);   /* Kills disc-tomb-hid-refused. */
}

/* L-2: a held version that is no longer live does not supersede a valid
 * newcomer of the same lobby with a later expiry. N-3: a listing at
 * tip == expiry_height is not shown. */
static void test_l2_dead_held_and_n3(void)
{
    gz_disc_entry_t out[4];
    buf_t a, b;
    lst_t L;
    memset(&L, 0, sizeof L);
    L.start = TIP; L.expiry = TIP + 10;
    mk_listing(&L, &a);
    L.expiry = TIP + 200;
    mk_listing(&L, &b);
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, a.b, a.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(shown(TIP + 9, out, 4) == 1);
    CHECK(shown(TIP + 10, out, 4) == 0);   /* N-3: at tip == expiry_height, not shown */
    reader();
    CHECK(gz_disc_reader_add_listing(&RD, a.b, a.n, GZ_DISC_DIRECT, TIP, NOW) == GZ_DISC_OK);
    CHECK(gz_disc_reader_add_listing(&RD, b.b, b.n, GZ_DISC_DIRECT, TIP + 9, NOW) == GZ_DISC_E_SUPERSEDED);
    CHECK(gz_disc_reader_add_listing(&RD, b.b, b.n, GZ_DISC_DIRECT, TIP + 10, NOW) == GZ_DISC_OK);   /* Kills disc-l6-dead. */
    CHECK(shown(TIP + 10, out, 4) == 1 && out[0].expiry_height == TIP + 200);
}

int main(void)
{
    uint8_t chain[32];
    CTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(CTX, &CRYPTO);
    memcpy(chain, gz_terms_signet(), 32);
    memcpy(CHAIN, chain, 32);
    HOST = test_key("host");
    OTHER = test_key("other host");
    COIN = test_key("host coin");
    COIN86 = test_key("host coin internal, BIP 86 tweaked");
    T1N = unhex(T1_OUTER, T1, sizeof T1);
    tr_sha256((const uint8_t *)"gazpacho test coin txid", 23, D2_OP);
    memset(D2_OP + 32, 0, 4);

    RUN_COUNTED(test_vectors);
    RUN_COUNTED(test_d6_content);
    RUN_COUNTED(test_encoding);
    RUN_COUNTED(test_classify);
    RUN_COUNTED(test_d3_listing_fails);
    RUN_COUNTED(test_d3_anchor);
    RUN_COUNTED(test_anchor_recheck);
    RUN_COUNTED(test_withdrawal);
    RUN_COUNTED(test_d6_replay_and_d23);
    RUN_COUNTED(test_l6_versions);
    RUN_COUNTED(test_caps);
    RUN_COUNTED(test_bounds);
    RUN_COUNTED(test_builders_and_arguments);
    RUN_COUNTED(test_no_signing_on_read);
    RUN_COUNTED(test_mutation_followups);
    RUN_COUNTED(test_m1_one_coin_cannot_fill);
    RUN_COUNTED(test_m1_host_cap_at_insert);
    RUN_COUNTED(test_m1_direct_room);
    RUN_COUNTED(test_m1_cap_choices);
    RUN_COUNTED(test_m2_coinless);
    RUN_COUNTED(test_l1_hiding_tomb_kept);
    RUN_COUNTED(test_l2_dead_held_and_n3);
    secp256k1_context_destroy(CTX);
    if (MISSING) {
        printf("FAIL: %d keys or signatures missing from disc_sigs.h: save the NEED lines above to a file and run\n"
               "  python3 tools/disc-vectors.py --add tests/discovery/disc_sigs.h FILE\n", MISSING);
        return 1;
    }
    return check_done();
}

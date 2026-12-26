/* Discovery, piece 2: the direct queries of design C (spec/discovery.md 3,
 * 6.1, 6.3 to 6.5, 14). Vector D5 of section 20 and the [C] tests of section
 * 21 that concern queries: 1 (D5), 2 and 3 (records), 5 (the bit), 14 to 19.
 * Hostile first: an asker that floods (H2), a host that answers with
 * oversize or malformed records, for a lobby it does not own, or unasked
 * (Q1, Q4, Q5).
 *
 * As in test_listing.c, this program signs nothing: every key and signature
 * comes from disc_sigs.h (tools/disc-vectors.py); a missing one is printed
 * as a NEED line and fails the run. The two sides talk through buffers; the
 * chain view is a table. No network. */
#include "../check.h"
#include <stdlib.h>
#include <string.h>
#include <secp256k1.h>
#include "gazpacho/query.h"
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
static const char *D2_ANCHOR =
    "0424151f73e48f9bc78a94686e9aeb373dcba70e326588a4262b993cb40de4c7"
    "11c1000000000604000470c00840dc45f44c60d5a3e849471f1f02d487ac13d1"
    "1351876ee006a9c17741f0dd4442b69da472d6c32638fa51ab16679102e72788"
    "4f0d961f21a8669695d95e5a555f";
/* D5 */
static const char *D5_INDEX_REQ = "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e973988108000000";
static const char *D5_INDEX_DIGEST = "fbaa6c4d52499b52cc466a804957e27f3ecdc550f9d48e03c9e0a6905d4ae93b";
static const char *D5_INDEX =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "3473349156060400046cd0083175e970b6d95c7de97bf35f67033e2c9f55de1e"
    "a54beecb8431419659f0a424f2000000006af501800200000000000186a0f040"
    "46d41d6a629e2a116e39aca95c56c399a743baed5ef2b5b94f468b610acf3daf"
    "e70ba57689efa21ced4ec72d2008a2feb01eeb085bb2c5c9d93dc930c6c34ae8";
static const char *D5_LISTING_REQ =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659"
    "f0a424f2";
static const char *D5_UNKNOWN = "042075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2";

#define TIP 290000u
#define START TIP
#define EXPIRY (TIP + 144u)
#define VALID_UNTIL (TIP + 1008u)
#define NOW 1790000000ull   /* before T1's deadline */
#define DEADLINE 1794441600ull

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
static int MISSING;

typedef struct { char label[48]; uint8_t pub[33]; } tkey_t;

static void tohex(const uint8_t *b, size_t n, char *out)
{
    static const char *H = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) { out[2 * i] = H[b[i] >> 4]; out[2 * i + 1] = H[b[i] & 15]; }
    out[2 * n] = 0;
}

static tkey_t test_key(const char *label)
{
    tkey_t k;
    size_t i;
    memset(&k, 0, sizeof k);
    snprintf(k.label, sizeof k.label, "%s", label);
    for (i = 0; DISC_KEYS[i].label; i++)
        if (strcmp(DISC_KEYS[i].label, label) == 0) {
            unhex(DISC_KEYS[i].pub, k.pub, 33);
            return k;
        }
    printf("NEED-KEY\t%s\n", label);
    fflush(stdout);
    MISSING++;
    k.pub[0] = 2;
    return k;
}

/* `k`'s signature over `msg`, from disc_sigs.h; never made here. */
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

static tkey_t HOST, OTHER, COIN;
static uint8_t CHAIN[32], T1[512], D2_OP[36], D4[600];
static size_t T1N, D4N;
static uint8_t T1_ID[32];

/* A test TLV writer, independent of the module's. */
typedef struct { uint8_t b[8000]; size_t n; } buf_t;

static void put_bigsize(buf_t *o, uint64_t v)
{
    if (v < 0xfd) { o->b[o->n++] = (uint8_t)v; return; }
    o->b[o->n++] = 0xfd; o->b[o->n++] = (uint8_t)(v >> 8); o->b[o->n++] = (uint8_t)v;
}

static void put(buf_t *o, uint64_t type, const uint8_t *v, size_t len)
{
    put_bigsize(o, type);
    put_bigsize(o, len);
    if (len) memcpy(o->b + o->n, v, len);
    o->n += len;
}

static void put32(buf_t *o, uint64_t type, uint32_t x)
{
    uint8_t v[4] = {(uint8_t)(x >> 24), (uint8_t)(x >> 16), (uint8_t)(x >> 8), (uint8_t)x};
    put(o, type, v, 4);
}

static void th(const char *tag, const uint8_t *b, size_t n, uint8_t out[32])
{
    tr_sha256_t s;
    tr_tagged_init(&s, tag);
    tr_sha256_write(&s, b, n);
    tr_sha256_done(&s, out);
}

/* T1 with another host key, salt or profile. */
static size_t mk_outer(const uint8_t *host, int salt, int profile, uint8_t *out, size_t cap)
{
    gz_terms_outer_t o;
    if (gz_terms_parse_outer(T1, T1N, &o) != GZ_TERMS_OK) abort();
    if (host) memcpy(o.host_key, host, 33);
    if (salt) {
        uint8_t h[32];
        char s[32];
        snprintf(s, sizeof s, "salt %d", salt);
        tr_sha256((const uint8_t *)s, strlen(s), h);
        memcpy(o.lobby_salt, h, 16);
    }
    if (profile) o.profile = (uint8_t)profile;
    return gz_terms_encode_outer(&o, out, cap);
}

/* A listing by hand (so profile 4 can be signed too), sealed by `k`. */
static size_t mk_listing(const tkey_t *k, const uint8_t *outer, size_t on, uint32_t start, uint32_t expiry,
                         uint8_t *out)
{
    buf_t o;
    uint8_t dg[32], sig[64];
    o.n = 0;
    put(&o, 2, k->pub, 33);
    put(&o, 4, outer, on);
    put32(&o, 6, start);
    put32(&o, 8, expiry);
    th("gazpacho/listing", o.b, o.n, dg);
    schnorr(k, dg, sig);
    put(&o, 240, sig, 64);
    memcpy(out, o.b, o.n);
    return o.n;
}

static size_t mk_withdrawal(const tkey_t *k, const uint8_t id[32], uint32_t height, uint8_t *out)
{
    uint8_t dg[32], sig[64];
    size_t bl, n;
    if (gz_disc_withdrawal_prepare(k->pub, id, height, &CRYPTO, out, 300, &bl, dg) != GZ_DISC_OK) abort();
    schnorr(k, dg, sig);
    if (gz_disc_withdrawal_seal(out, 300, bl, sig, &CRYPTO, &n) != GZ_DISC_OK) n = 0;
    return n;
}

/* An index record by hand: any key in record 4, any entries, signed by `k`. */
static size_t mk_index(const tkey_t *k, const uint8_t host_key[33], const uint8_t chain[32], uint32_t as_of,
                       const uint8_t *entries, size_t elen, uint8_t *out)
{
    buf_t o;
    uint8_t dg[32], sig[64];
    o.n = 0;
    put(&o, 2, chain, 32);
    put(&o, 4, host_key, 33);
    put32(&o, 6, as_of);
    put(&o, 8, entries, elen);
    th("gazpacho/index", o.b, o.n, dg);
    schnorr(k, dg, sig);
    put(&o, 240, sig, 64);
    memcpy(out, o.b, o.n);
    return o.n;
}

static void entry_bytes(const uint8_t id[32], uint8_t *p)
{
    static const uint8_t tail[17] = {0, 0, 0, 0, 0x6a, 0xf5, 0x01, 0x80, 2, 0, 0, 0, 0, 0, 0x01, 0x86, 0xa0};
    memcpy(p, id, 32);
    memcpy(p + 32, tail, 17);
}

/* The chain view: one coin, D2's. */
static int fchain(void *ctx, const uint8_t op[36], gz_disc_coin_t *out)
{
    (void)ctx;
    if (memcmp(op, D2_OP, 36) != 0) return 0;
    memset(out, 0, sizeof *out);
    out->script[0] = 0x51; out->script[1] = 0x20;
    memcpy(out->script + 2, COIN.pub + 1, 32);
    out->script_len = 34;
    out->value_sat = 100000;
    out->confirmations = 10;
    return 1;
}

static gz_disc_chain_t CHAINV = {NULL, fchain};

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

static gz_disc_host_t HS;
static gz_disc_asker_t AS;
static gz_disc_reader_t RD;

/* A host for HOST with D4 listed and a fresh index signed at `as_of`. */
static void host_up(uint32_t as_of)
{
    gz_disc_ctx_t c = ctx_default();
    uint8_t b[700], dg[32], sig[64];
    size_t bl, n;
    if (gz_disc_host_init(&HS, &c, HOST.pub) != GZ_DISC_OK) abort();
    if (gz_disc_host_list(&HS, D4, D4N) != GZ_DISC_OK) abort();
    if (gz_disc_host_index_prepare(&HS, as_of, NOW, b, sizeof b, &bl, dg) != GZ_DISC_OK) abort();
    schnorr(&HOST, dg, sig);
    if (gz_disc_host_index_seal(&HS, b, sizeof b, bl, sig, &n) != GZ_DISC_OK) MISSING += 0;
}

static void reindex(uint32_t as_of)
{
    uint8_t b[700], dg[32], sig[64];
    size_t bl, n;
    if (gz_disc_host_index_prepare(&HS, as_of, NOW, b, sizeof b, &bl, dg) != GZ_DISC_OK) abort();
    schnorr(&HOST, dg, sig);
    (void)gz_disc_host_index_seal(&HS, b, sizeof b, bl, sig, &n);
}

static void asker_up(void)
{
    gz_disc_ctx_t c = ctx_default();
    if (gz_disc_asker_init(&AS, &c) != GZ_DISC_OK) abort();
    if (gz_disc_reader_init(&RD, &c) != GZ_DISC_OK) abort();
}

static gz_disc_source_t src_clear(int group, int conn)
{
    gz_disc_source_t s;
    memset(&s, 0, sizeof s);
    s.conn[0] = 2; s.conn[1] = (uint8_t)(conn >> 8); s.conn[2] = (uint8_t)conn; s.conn[3] = 0xc1;
    s.group[0] = (uint8_t)(group >> 8); s.group[1] = (uint8_t)group;
    return s;
}

static gz_disc_source_t src_tor(int conn, int resource)
{
    gz_disc_source_t s;
    memset(&s, 0, sizeof s);
    s.conn[0] = 3; s.conn[1] = (uint8_t)(conn >> 8); s.conn[2] = (uint8_t)conn; s.conn[3] = 0x70;
    s.tor = 1;
    s.resource = (uint8_t)resource;
    return s;
}

static uint8_t IREQ[64], LREQ[128];
static size_t IREQN, LREQN;

/* Every answer the host may give at `t`; counts per kind. */
static uint8_t ANS[GZ_DISC_ANSWER_MAX + 16];
static size_t ANSN;
static uint8_t ANS_CONN[33];
static uint16_t ANS_KIND;

static void lreq_for(int n);

static int drain(uint64_t t, int *n_index, int *n_listing)
{
    int n = 0;
    while (gz_disc_host_next(&HS, t, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK) {
        n++;
        if (ANS_KIND == GZ_DISC_KIND_INDEX && n_index) (*n_index)++;
        if (ANS_KIND == GZ_DISC_KIND_LISTING && n_listing) (*n_listing)++;
        if (n > 10000) abort();
    }
    return n;
}

/* ------------------------------------------------------------ vectors */

/* Section 21 test 1: D5 encodes to exactly the published bytes. */
static void test_d5(void)
{
    gz_disc_index_req_t q;
    gz_disc_listing_req_t lq;
    gz_disc_entry_hint_t e;
    gz_disc_index_t ix;
    uint8_t b[700], dg[32], sig[64], nat[200];
    size_t n, bl;
    memset(&q, 0, sizeof q);
    memcpy(q.chain, CHAIN, 32);
    CHECK(gz_disc_index_req_build(&q, b, sizeof b, &n) == GZ_DISC_OK && n == 34 && eqhex(b, n, D5_INDEX_REQ));
    /* the native message: type 52791, protocol 67 7a 66 01, kind 129, a zero scope, the records (74 bytes) */
    nat[0] = 0xce; nat[1] = 0x37; nat[2] = 0x67; nat[3] = 0x7a; nat[4] = 0x66; nat[5] = 0x01;
    nat[6] = (uint8_t)(GZ_DISC_KIND_INDEX_REQ >> 8); nat[7] = (uint8_t)GZ_DISC_KIND_INDEX_REQ;
    memset(nat + 8, 0, 32);
    memcpy(nat + 40, b, n);
    CHECK(eqhex(nat, 74, "ce37677a66010081" "0000000000000000000000000000000000000000000000000000000000000000"
                         "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e973988108000000"));
    CHECK(gz_disc_native_check(GZ_DISC_KIND_INDEX_REQ, nat + 8, GZ_DISC_AT_HOST) == GZ_DISC_OK);
    /* the index record: chain, host_key, as_of 290,000, one T1 entry */
    memcpy(e.outer_digest, T1_ID, 32);
    e.deadline = DEADLINE; e.profile = 2; e.channel_sat = 100000;
    CHECK(gz_disc_index_prepare(CHAIN, HOST.pub, TIP, &e, 1, b, sizeof b, &bl, dg) == GZ_DISC_OK && bl == 192 - 66);
    CHECK(eqhex(dg, 32, D5_INDEX_DIGEST));
    schnorr(&HOST, dg, sig);
    CHECK(gz_disc_index_seal(b, sizeof b, bl, sig, &CRYPTO, &n) == GZ_DISC_OK && n == 192 && eqhex(b, n, D5_INDEX));
    CHECK(gz_disc_index_parse(b, n, &ix) == GZ_DISC_OK && ix.n_entries == 1 && ix.as_of_height == TIP &&
          ix.entries[0].deadline == DEADLINE && ix.entries[0].profile == 2 && ix.entries[0].channel_sat == 100000);
    {
        uint8_t m[700];
        size_t mn;
        const uint8_t *in;
        size_t il;
        CHECK(gz_disc_index_msg_build(b, n, m, sizeof m, &mn) == GZ_DISC_OK && mn == 194 && m[0] == 2 && m[1] == 0xc0 &&
              memcmp(m + 2, b, 192) == 0);
        CHECK(gz_disc_index_msg_parse(m, mn, &in, &il) == GZ_DISC_OK && il == 192 && in == m + 2);
    }
    /* the same host's index from its own state (one listed lobby, D4) */
    host_up(TIP);
    CHECK(HS.index_len == 192 && eqhex(HS.index, HS.index_len, D5_INDEX));
    /* listing_request, the listing answer (456 bytes), unknown */
    memcpy(lq.chain, CHAIN, 32);
    memcpy(lq.outer_digest, T1_ID, 32);
    CHECK(gz_disc_listing_req_build(&lq, b, sizeof b, &n) == GZ_DISC_OK && n == 68 && eqhex(b, n, D5_LISTING_REQ));
    {
        static uint8_t a[5000];
        CHECK(gz_disc_answer_build(GZ_DISC_ANS_LISTING, D4, D4N, a, sizeof a, &n) == GZ_DISC_OK && n == 456 &&
              eqhex(a, 4, "02fd01c4") && memcmp(a + 4, D4, D4N) == 0);
        CHECK(gz_disc_answer_build(GZ_DISC_ANS_UNKNOWN, T1_ID, 32, a, sizeof a, &n) == GZ_DISC_OK && n == 34 &&
              eqhex(a, n, D5_UNKNOWN));
    }
}

/* Test 5 and section 3: bit 449 alone, never 448, 450 or 451. */
static void test_bit(void)
{
    uint8_t f[80];
    size_t n = 0, i;
    int only = 1;
    memset(f, 0xaa, sizeof f);
    CHECK(gz_disc_feature_set(f, &n, sizeof f) == GZ_DISC_OK && n == GZ_DISC_FEATURE_BYTES);
    CHECK(f[0] == 0x02);   /* bit 449: byte 0 of 57, bit 1 */   /* Kills disc-bit-pos. */
    for (i = 1; i < n; i++) if (f[i]) only = 0;
    CHECK(only && gz_disc_feature_has(f, n));
    /* an existing field keeps its bits and is widened in front */
    f[0] = 0x02; f[1] = 0x81; n = 2;
    CHECK(gz_disc_feature_set(f, &n, sizeof f) == GZ_DISC_OK && n == 57 && f[55] == 0x02 && f[56] == 0x81 && f[0] == 0x02);
    /* a field already longer: the same length */
    memset(f, 0, sizeof f); n = 60;
    CHECK(gz_disc_feature_set(f, &n, sizeof f) == GZ_DISC_OK && n == 60 && f[3] == 0x02);
    n = 0;
    CHECK(gz_disc_feature_set(f, &n, 56) == GZ_DISC_E_ARGUMENT);   /* Kills disc-bit-cap. */
    /* reading: 448 also says discovery; 450, 451 or a short field do not */
    memset(f, 0, sizeof f); f[0] = 0x01;
    CHECK(gz_disc_feature_has(f, 57));   /* Kills disc-bit-even. */
    f[0] = 0x0c;
    CHECK(!gz_disc_feature_has(f, 57));
    CHECK(!gz_disc_feature_has(f, 56) && !gz_disc_feature_has(NULL, 57));
    f[0] = 0x02;
    CHECK(gz_disc_feature_has(f, 57) && !gz_disc_feature_has(f + 1, 56));   /* Kills disc-bit-short. */
}

/* Test 19 and 6.3: the table. Every case is "ignore", never "refuse". */
static void test_native_table(void)
{
    uint8_t z[32], nz[32];
    uint16_t k;
    int ok = 1;
    memset(z, 0, 32);
    memset(nz, 0, 32); nz[31] = 1;
    CHECK(gz_disc_native_check(129, z, GZ_DISC_AT_HOST) == GZ_DISC_OK);
    CHECK(gz_disc_native_check(133, z, GZ_DISC_AT_HOST) == GZ_DISC_OK);
    CHECK(gz_disc_native_check(131, z, GZ_DISC_AT_ASKER) == GZ_DISC_OK);
    CHECK(gz_disc_native_check(135, z, GZ_DISC_AT_ASKER) == GZ_DISC_OK);
    CHECK(gz_disc_native_check(129, z, GZ_DISC_AT_ASKER) == GZ_DISC_E_DIRECTION);   /* Kills disc-table-dir. */
    CHECK(gz_disc_native_check(131, z, GZ_DISC_AT_HOST) == GZ_DISC_E_DIRECTION);
    CHECK(gz_disc_native_check(135, z, GZ_DISC_AT_HOST) == GZ_DISC_E_DIRECTION);
    CHECK(gz_disc_native_check(129, nz, GZ_DISC_AT_HOST) == GZ_DISC_E_SCOPE);   /* Kills disc-table-scope. */
    CHECK(gz_disc_native_check(135, nz, GZ_DISC_AT_ASKER) == GZ_DISC_E_SCOPE);
    for (k = 128; k <= 160; k++)
        if (k != 129 && k != 131 && k != 133 && k != 135 && gz_disc_native_check(k, z, GZ_DISC_AT_HOST) != GZ_DISC_E_KIND)
            ok = 0;
    CHECK(ok);
    CHECK(gz_disc_native_check(129, NULL, GZ_DISC_AT_HOST) == GZ_DISC_E_ARGUMENT);
}

/* Tests 2 and 3: each record broken in each way: dropped. */
static void test_records_hostile(void)
{
    gz_disc_index_req_t q;
    gz_disc_listing_req_t lq;
    gz_disc_index_t ix;
    gz_disc_answer_t an;
    buf_t o;
    uint8_t ent[6 * 49], idx[1000], id2[32];
    size_t n, i;

    /* lobby_index_request */
    o.n = 0; put(&o, 2, CHAIN, 32);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_OK && !q.has_profiles);
    put(&o, 3, (const uint8_t *)"\x02", 1);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_OK && q.has_profiles && q.profiles == 2);
    o.b[o.n - 1] = 0x08;   /* bit 3: zero by 6.1 */
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_LENGTH);   /* Kills disc-req-profiles. */
    o.n = 0; put(&o, 2, CHAIN, 31);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 3, (const uint8_t *)"\x01", 1); put(&o, 3, (const uint8_t *)"\x01", 1);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_ORDER);   /* a record twice */
    o.n = 0; put(&o, 3, (const uint8_t *)"\x01", 1); put(&o, 2, CHAIN, 32);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_ORDER);
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 6, CHAIN, 1);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_UNKNOWN_EVEN);
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 7, CHAIN, 1);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_OK);
    o.n = 0; put(&o, 5, CHAIN, 1);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_MISSING);
    o.n = 0; o.b[o.n++] = 0xfd; o.b[o.n++] = 0; o.b[o.n++] = 2; o.b[o.n++] = 32; memcpy(o.b + o.n, CHAIN, 32); o.n += 32;
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_NOT_MINIMAL);
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 7, idx, 40);
    CHECK(gz_disc_index_req_parse(o.b, o.n, &q) == GZ_DISC_E_TOO_LONG);   /* Kills disc-req-max. */
    for (i = 0; i < 34; i++) CHECK(gz_disc_index_req_parse(o.b, i, &q) != GZ_DISC_OK);
    /* the index record: 5 entries, a 48-byte entry, record 10, unsorted, repeated, 641 bytes */
    memcpy(id2, T1_ID, 32); id2[31] ^= 1;
    for (i = 0; i < 5; i++) { uint8_t d[32]; memset(d, (int)i + 1, 32); entry_bytes(d, ent + i * 49); }
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 4 * 49, idx);
    CHECK(gz_disc_index_parse(idx, n, &ix) == GZ_DISC_OK && ix.n_entries == 4);
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 5 * 49, idx);
    CHECK(gz_disc_index_parse(idx, n, &ix) == GZ_DISC_E_ENTRIES);   /* Kills disc-index-four. */
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 48, idx);
    CHECK(gz_disc_index_parse(idx, n, &ix) == GZ_DISC_E_ENTRIES);   /* Kills disc-index-49. */
    entry_bytes(id2, ent); entry_bytes(T1_ID, ent + 49);   /* id2 > T1_ID: out of order */
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 2 * 49, idx);
    CHECK(gz_disc_index_parse(idx, n, &ix) == GZ_DISC_E_ENTRIES);   /* Kills disc-index-sorted. */
    entry_bytes(T1_ID, ent); entry_bytes(T1_ID, ent + 49);
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 2 * 49, idx);
    CHECK(gz_disc_index_parse(idx, n, &ix) == GZ_DISC_E_ENTRIES);   /* Kills disc-index-distinct. */
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 4, HOST.pub, 33); put32(&o, 6, TIP); put(&o, 10, CHAIN, 1); put(&o, 240, idx, 64);
    CHECK(gz_disc_index_parse(o.b, o.n, &ix) == GZ_DISC_E_RESERVED);   /* Kills disc-index-reserved. */
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 4, HOST.pub, 33); put32(&o, 6, TIP); put(&o, 240, idx, 64);
    CHECK(gz_disc_index_parse(o.b, o.n, &ix) == GZ_DISC_OK && ix.n_entries == 0);   /* record 8 absent: no entries */
    put(&o, 241, idx, 0);
    CHECK(gz_disc_index_parse(o.b, o.n, &ix) == GZ_DISC_E_AFTER_SIG);   /* Kills disc-index-after-sig. */
    o.n = 0; put(&o, 2, CHAIN, 32); put32(&o, 6, TIP); put(&o, 240, idx, 64);
    CHECK(gz_disc_index_parse(o.b, o.n, &ix) == GZ_DISC_E_MISSING);   /* Kills disc-index-missing. */
    o.n = 0; put(&o, 2, CHAIN, 32); put(&o, 4, HOST.pub, 33); put32(&o, 6, TIP); put(&o, 7, idx, 641 - 145);
    put(&o, 240, idx, 64);
    CHECK(o.n == 641 && gz_disc_index_parse(o.b, o.n, &ix) == GZ_DISC_E_TOO_LONG);   /* Kills disc-index-max. */
    {
        buf_t p;
        p.n = 0; put(&p, 2, CHAIN, 32); put(&p, 4, HOST.pub, 33); put32(&p, 6, TIP); put(&p, 7, idx, 640 - 145);
        put(&p, 240, idx, 64);
        CHECK(p.n == 640 && gz_disc_index_parse(p.b, p.n, &ix) == GZ_DISC_OK);
    }
    /* lobby_index: one record 2 within 643 bytes */
    {
        const uint8_t *in;
        size_t il;
        o.n = 0; put(&o, 4, idx, 10);
        CHECK(gz_disc_index_msg_parse(o.b, o.n, &in, &il) == GZ_DISC_E_UNKNOWN_EVEN);
        o.n = 0; put(&o, 3, idx, 10);
        CHECK(gz_disc_index_msg_parse(o.b, o.n, &in, &il) == GZ_DISC_E_MISSING);
        o.n = 0; put(&o, 2, idx, 641);
        CHECK(gz_disc_index_msg_parse(o.b, o.n, &in, &il) != GZ_DISC_OK);
        o.n = 0; put(&o, 2, idx, 0);
        CHECK(gz_disc_index_msg_parse(o.b, o.n, &in, &il) == GZ_DISC_E_LENGTH);
    }
    /* listing_request */
    o.n = 0; put(&o, 2, CHAIN, 32);
    CHECK(gz_disc_listing_req_parse(o.b, o.n, &lq) == GZ_DISC_E_MISSING);   /* Kills disc-lreq-both. */
    put(&o, 4, T1_ID, 31);
    CHECK(gz_disc_listing_req_parse(o.b, o.n, &lq) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 4, T1_ID, 32);
    CHECK(gz_disc_listing_req_parse(o.b, o.n, &lq) == GZ_DISC_E_MISSING);
    /* the listing answer: exactly one of 2, 4, 6, 8, each of its size */
    o.n = 0; put(&o, 4, T1_ID, 32); put(&o, 6, D4, 141);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_E_ONE_OF);   /* Kills disc-answer-one. */
    o.n = 0; put(&o, 5, T1_ID, 3);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_E_ONE_OF);
    o.n = 0; put(&o, 4, T1_ID, 31);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 6, D4, 257);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_E_LENGTH);   /* Kills disc-answer-wd-max. */
    o.n = 0; put(&o, 8, D4, 3);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_E_LENGTH);
    o.n = 0; put(&o, 8, (const uint8_t *)"\x80\x42", 2);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANS_TOO_LARGE && an.too_large == 32834);
    o.n = 0; put(&o, 10, D4, 3);
    CHECK(gz_disc_answer_parse(o.b, o.n, &an) == GZ_DISC_E_UNKNOWN_EVEN);
    {
        static buf_t big;
        static uint8_t zero[4818];
        big.n = 0; put(&big, 2, zero, 4817);
        CHECK(big.n == 4821 && gz_disc_answer_parse(big.b, big.n, &an) == GZ_DISC_OK && an.rec == big.b + 4);
        big.n = 0; put(&big, 2, zero, 4818);
        CHECK(gz_disc_answer_parse(big.b, big.n, &an) == GZ_DISC_E_TOO_LONG);   /* Kills disc-answer-max. */
        big.n = 0; put(&big, 2, zero, 4817); put(&big, 3, zero, 0);
        CHECK(gz_disc_answer_parse(big.b, big.n, &an) == GZ_DISC_E_TOO_LONG);
    }
    /* builders refuse what the parsers would */
    {
        uint8_t b[100];
        CHECK(gz_disc_answer_build(GZ_DISC_ANS_UNKNOWN, T1_ID, 31, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
        CHECK(gz_disc_index_msg_build(idx, 0, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
        memset(&q, 0, sizeof q); q.has_profiles = 1; q.profiles = 0x10;
        CHECK(gz_disc_index_req_build(&q, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    }
}

/* ------------------------------------------------------------ honest */

/* Test 14: honest, natively: index, then each listing, into a reader. */
static void test_honest(void)
{
    gz_disc_entry_hint_t hints[4];
    gz_disc_entry_t out[8];
    gz_disc_source_t s = src_clear(1, 1);
    gz_disc_ans_kind_t k;
    uint8_t ob[600], l2[700];
    size_t nh, on, n2;
    int i;

    host_up(TIP);
    /* a second lobby, without an anchor */
    on = mk_outer(HOST.pub, 7, 0, ob, sizeof ob);
    n2 = mk_listing(&HOST, ob, on, TIP + 1, TIP + 300, l2);
    CHECK(gz_disc_host_list(&HS, l2, n2) == GZ_DISC_OK);
    reindex(TIP);
    asker_up();
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, 0, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK && IREQN == 34);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 100) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 100, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(ANS_KIND == GZ_DISC_KIND_INDEX && memcmp(ANS_CONN, s.conn, 33) == 0);
    CHECK(gz_disc_on_index(&AS, HOST.pub, ANS, ANSN, TIP + 3, 200, hints, &nh) == GZ_DISC_OK && nh == 2);
    for (i = 0; i < (int)nh; i++) {
        CHECK(gz_disc_ask_listing(&AS, HOST.pub, hints[i].outer_digest, 300, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_OK);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 300) == GZ_DISC_OK);
        CHECK(gz_disc_host_next(&HS, 300, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK &&
              ANS_KIND == GZ_DISC_KIND_LISTING);
        CHECK(gz_disc_on_listing(&AS, &RD, HOST.pub, ANS, ANSN, TIP + 3, NOW, 400, &k) == GZ_DISC_OK &&
              k == GZ_DISC_ANS_LISTING);
    }
    CHECK(gz_disc_reader_shown(&RD, TIP + 3, NOW, out, 8, NULL) == 2);
    CHECK(gz_disc_host_next(&HS, 500, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_E_NONE);   /* H5 */
}

/* ------------------------------------------------------------ hostile hosts */

static gz_disc_err_t answer_index(const uint8_t *index, size_t n, uint32_t tip, uint64_t t, size_t *nh)
{
    gz_disc_entry_hint_t hints[4];
    uint8_t m[800];
    size_t mn;
    if (gz_disc_index_msg_build(index, n, m, sizeof m, &mn) != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
    return gz_disc_on_index(&AS, HOST.pub, m, mn, tip, t, hints, nh);
}

static void ask_host_index(uint64_t t)
{
    if (gz_disc_ask_index(&AS, HOST.pub, 0, t, IREQ, sizeof IREQ, &IREQN) != GZ_DISC_OK) abort();
}

/* Test 16 (Q1) and Q5: a lobby_index signed by another key, for another
 * host, another chain, as_of 7 blocks off, entries unsorted or repeated,
 * unasked or late: dropped. */
static void test_q1_index_hostile(void)
{
    uint8_t idx[800], ent[2 * 49], other_chain[32];
    size_t n, nh;
    uint64_t t = 0;
    entry_bytes(T1_ID, ent);
    asker_up();
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 49, idx);
    CHECK(answer_index(idx, n, TIP, t, &nh) == GZ_DISC_E_UNASKED);   /* unasked */   /* Kills disc-q5-unasked. */
    ask_host_index(t);
    n = mk_index(&OTHER, HOST.pub, CHAIN, TIP, ent, 49, idx);
    CHECK(answer_index(idx, n, TIP, t + 1, &nh) == GZ_DISC_E_SIG && nh == 0);   /* Kills disc-q1-sig. */
    t += 3600000;
    ask_host_index(t);
    n = mk_index(&OTHER, OTHER.pub, CHAIN, TIP, ent, 49, idx);
    CHECK(answer_index(idx, n, TIP, t + 1, &nh) == GZ_DISC_E_WRONG_HOST);   /* Kills disc-q1-host. */
    t += 3600000;
    ask_host_index(t);
    memcpy(other_chain, CHAIN, 32); other_chain[0] ^= 1;
    n = mk_index(&HOST, HOST.pub, other_chain, TIP, ent, 49, idx);
    CHECK(answer_index(idx, n, TIP, t + 1, &nh) == GZ_DISC_E_CHAIN);   /* Kills disc-q1-chain. */
    t += 3600000;
    ask_host_index(t);
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 49, idx);
    CHECK(answer_index(idx, n, TIP + 7, t + 1, &nh) == GZ_DISC_E_AS_OF);   /* Kills disc-q1-as-of-low. */
    t += 3600000;
    ask_host_index(t);
    CHECK(answer_index(idx, n, TIP - 7, t + 1, &nh) == GZ_DISC_E_AS_OF);   /* Kills disc-q1-as-of-high. */
    t += 3600000;
    ask_host_index(t);
    CHECK(answer_index(idx, n, TIP + 6, t + 1, &nh) == GZ_DISC_OK && nh == 1);
    t += 3600000;
    ask_host_index(t);
    CHECK(answer_index(idx, n, TIP - 6, t + 1, &nh) == GZ_DISC_OK && nh == 1);
    /* the same answer again: the request is over */
    CHECK(answer_index(idx, n, TIP, t + 2, &nh) == GZ_DISC_E_UNASKED);
    t += 3600000;
    ask_host_index(t);
    {
        uint8_t id2[32];
        memcpy(id2, T1_ID, 32); id2[31] ^= 1;
        entry_bytes(id2, ent); entry_bytes(T1_ID, ent + 49);
        n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 98, idx);
        CHECK(answer_index(idx, n, TIP, t + 1, &nh) == GZ_DISC_E_ENTRIES);
    }
    /* late: 30 s after the request */
    t += 3600000;
    ask_host_index(t);
    entry_bytes(T1_ID, ent);
    n = mk_index(&HOST, HOST.pub, CHAIN, TIP, ent, 49, idx);
    CHECK(answer_index(idx, n, TIP, t + 29999, &nh) == GZ_DISC_OK);
    t += 3600000;
    ask_host_index(t);
    CHECK(answer_index(idx, n, TIP, t + 30000, &nh) == GZ_DISC_E_LATE && nh == 0);   /* Kills disc-q5-late. */
    /* from a node not asked */
    {
        gz_disc_entry_hint_t hints[4];
        uint8_t m[800];
        size_t mn;
        t += 3600000;
        ask_host_index(t);
        n = mk_index(&OTHER, OTHER.pub, CHAIN, TIP, ent, 49, idx);
        gz_disc_index_msg_build(idx, n, m, sizeof m, &mn);
        CHECK(gz_disc_on_index(&AS, OTHER.pub, m, mn, TIP, t + 1, hints, &nh) == GZ_DISC_E_UNASKED);
        /* malformed answers from the host asked */
        CHECK(gz_disc_on_index(&AS, HOST.pub, m, 5, TIP, t + 1, hints, &nh) != GZ_DISC_OK);
    }
}

static gz_disc_err_t answer_listing(gz_disc_ans_kind_t kind, const uint8_t *v, size_t vn, uint64_t t,
                                    gz_disc_ans_kind_t *k)
{
    static uint8_t m[5000];
    size_t mn;
    if (gz_disc_answer_build(kind, v, vn, m, sizeof m, &mn) != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
    return gz_disc_on_listing(&AS, &RD, HOST.pub, m, mn, TIP, NOW, t, k);
}

static void ask_host_listing(const uint8_t id[32], uint64_t t)
{
    if (gz_disc_ask_listing(&AS, HOST.pub, id, t, LREQ, sizeof LREQ, &LREQN) != GZ_DISC_OK) abort();
}

/* Test 15 and Q4: a listing answer unasked, for another lobby, a lobby the
 * host does not own, a withdrawal by another key, `unknown` naming another
 * digest, too_large on the native carrier, oversize or malformed: dropped,
 * and the reader holds nothing from it. */
static void test_q4_listing_hostile(void)
{
    gz_disc_ans_kind_t k;
    gz_disc_entry_t out[4];
    uint8_t ob[600], lo[700], w[300], id_o[32], id2[32];
    size_t on, ln, wn;
    uint64_t t = 0;

    asker_up();
    CHECK(answer_listing(GZ_DISC_ANS_LISTING, D4, D4N, t, &k) == GZ_DISC_E_UNASKED);   /* unasked */
    ask_host_listing(T1_ID, t);
    memcpy(id2, T1_ID, 32); id2[0] ^= 1;
    CHECK(answer_listing(GZ_DISC_ANS_UNKNOWN, id2, 32, t + 1, &k) == GZ_DISC_E_NOT_ASKED);   /* Kills disc-q4-digest. */
    /* another host's lobby, asked of HOST, answered with OTHER's listing */
    on = mk_outer(OTHER.pub, 21, 0, ob, sizeof ob);
    ln = mk_listing(&OTHER, ob, on, TIP, TIP + 200, lo);
    gz_terms_outer_digest(ob, on, id_o);
    ask_host_listing(id_o, t);
    CHECK(answer_listing(GZ_DISC_ANS_LISTING, lo, ln, t + 1, &k) == GZ_DISC_E_WRONG_HOST);   /* Kills disc-q4-host. */
    CHECK(RD.n_listings == 0);
    /* a withdrawal of a lobby asked, signed by another key */
    ask_host_listing(id_o, t);
    wn = mk_withdrawal(&OTHER, id_o, TIP, w);
    CHECK(answer_listing(GZ_DISC_ANS_WITHDRAWN, w, wn, t + 1, &k) == GZ_DISC_E_WRONG_HOST);
    CHECK(RD.n_tombs == 0);
    /* too_large: onion only */
    CHECK(answer_listing(GZ_DISC_ANS_TOO_LARGE, (const uint8_t *)"\x80\x42", 2, t + 1, &k) == GZ_DISC_E_KIND);
    /* a listing that does not decode, inside a well-formed answer */
    CHECK(answer_listing(GZ_DISC_ANS_LISTING, D4, D4N - 1, t + 1, &k) != GZ_DISC_OK);
    /* the asked one, late */
    CHECK(answer_listing(GZ_DISC_ANS_LISTING, D4, D4N, t + 30000, &k) == GZ_DISC_E_LATE);   /* Kills disc-q4-late. */
    CHECK(RD.n_listings == 0);
    /* the asked one, in time: held */
    ask_host_listing(T1_ID, t + 40000);
    CHECK(answer_listing(GZ_DISC_ANS_LISTING, D4, D4N, t + 40001, &k) == GZ_DISC_OK && RD.n_listings == 1);
    CHECK(answer_listing(GZ_DISC_ANS_LISTING, D4, D4N, t + 40002, &k) == GZ_DISC_E_UNASKED);   /* the request is over */
    /* the host's withdrawal of it: held, the lobby hidden */
    ask_host_listing(T1_ID, t + 50000);
    wn = mk_withdrawal(&HOST, T1_ID, TIP, w);
    CHECK(answer_listing(GZ_DISC_ANS_WITHDRAWN, w, wn, t + 50001, &k) == GZ_DISC_OK && k == GZ_DISC_ANS_WITHDRAWN);
    CHECK(gz_disc_reader_shown(&RD, TIP, NOW, out, 4, NULL) == 0 && RD.n_tombs == 1);
    /* `unknown` for the digest asked */
    ask_host_listing(id2, t + 60000);
    CHECK(answer_listing(GZ_DISC_ANS_UNKNOWN, id2, 32, t + 60001, &k) == GZ_DISC_OK && k == GZ_DISC_ANS_UNKNOWN);
    /* an answer too large for any listing */
    {
        static uint8_t big[6000];
        memset(big, 0, sizeof big);
        big[0] = 2; big[1] = 0xfd; big[2] = 0x12; big[3] = 0xd2;   /* record 2 of 4,818 bytes */
        ask_host_listing(T1_ID, t + 70000);
        CHECK(gz_disc_on_listing(&AS, &RD, HOST.pub, big, 4822, TIP, NOW, t + 70001, &k) == GZ_DISC_E_TOO_LONG);
    }
}

/* ------------------------------------------------------------ the host */

/* DQ1 and section 3 rule 3: a host with nothing listed answers an empty
 * index (record 8 present, empty), and the asker takes it. */
static void test_empty_index(void)
{
    gz_disc_ctx_t c = ctx_default();
    gz_disc_index_t ix;
    gz_disc_entry_hint_t hints[4];
    gz_disc_source_t s = src_clear(2, 2);
    uint8_t b[700], dg[32], sig[64];
    size_t bl, n, nh = 9;
    CHECK(gz_disc_host_init(&HS, &c, HOST.pub) == GZ_DISC_OK);
    CHECK(gz_disc_host_index_prepare(&HS, TIP, NOW, b, sizeof b, &bl, dg) == GZ_DISC_OK);
    schnorr(&HOST, dg, sig);
    CHECK(gz_disc_host_index_seal(&HS, b, sizeof b, bl, sig, &n) == GZ_DISC_OK && n == 143);
    CHECK(gz_disc_index_parse(HS.index, HS.index_len, &ix) == GZ_DISC_OK && ix.n_entries == 0 &&
          HS.index[75] == 8 && HS.index[76] == 0);
    asker_up();
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, 0, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 0, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_on_index(&AS, HOST.pub, ANS, ANSN, TIP, 1, hints, &nh) == GZ_DISC_OK && nh == 0);
}

/* Test 18, H1, H3 to H6 and W4, W7 on the host's side. */
static void test_host_answers(void)
{
    gz_disc_source_t a = src_clear(1, 1), b = src_tor(2, 0);
    gz_disc_listing_req_t lq;
    gz_disc_index_t ix;
    const uint8_t *in;
    size_t il, i, on, ln;
    uint8_t ob[600], l[700], w[300], other_chain[32], ans_a[5000];
    size_t ans_an, wn;
    gz_disc_answer_t an;
    uint8_t ids[6][32];
    int ok;

    host_up(TIP);
    /* a Circle cannot be listed; another host's listing cannot be either */
    on = mk_outer(HOST.pub, 30, 4, ob, sizeof ob);
    ln = mk_listing(&HOST, ob, on, TIP, TIP + 100, l);
    CHECK(gz_disc_host_list(&HS, l, ln) == GZ_DISC_E_CIRCLE);   /* Kills disc-host-circle. */
    /* record 2 another key over this host's lobby; this host's key over another's lobby */
    ln = mk_listing(&OTHER, T1, T1N, TIP, TIP + 100, l);
    CHECK(gz_disc_host_list(&HS, l, ln) == GZ_DISC_E_WRONG_HOST);   /* Kills disc-host-own. */
    on = mk_outer(OTHER.pub, 31, 0, ob, sizeof ob);
    ln = mk_listing(&HOST, ob, on, TIP, TIP + 100, l);
    CHECK(gz_disc_host_list(&HS, l, ln) == GZ_DISC_E_HOST_KEY);   /* Kills disc-host-outer-key. */
    {
        uint8_t bad[700];
        memcpy(bad, D4, D4N); bad[D4N - 1] ^= 1;
        CHECK(gz_disc_host_list(&HS, bad, D4N) == GZ_DISC_E_SIG);   /* Kills disc-host-sig. */
    }
    /* six listed lobbies, starts TIP .. TIP + 5: the index holds the four latest */
    for (i = 0; i < 6; i++) {
        on = mk_outer(HOST.pub, 40 + (int)i, 0, ob, sizeof ob);
        ln = mk_listing(&HOST, ob, on, TIP + (uint32_t)i, TIP + 500, l);
        gz_terms_outer_digest(ob, on, ids[i]);
        CHECK(gz_disc_host_list(&HS, l, ln) == GZ_DISC_OK);
    }
    CHECK(HS.n_lobbies == 7);
    reindex(TIP + 5);
    CHECK(gz_disc_index_parse(HS.index, HS.index_len, &ix) == GZ_DISC_OK && ix.n_entries == 4);   /* Kills disc-host-four. */
    ok = 1;
    for (i = 0; i < ix.n_entries; i++) {
        size_t j, found = 0;
        for (j = 2; j < 6; j++) if (memcmp(ix.entries[i].outer_digest, ids[j], 32) == 0) found = 1;
        if (!found) ok = 0;
    }
    CHECK(ok);   /* Kills disc-host-latest. */
    /* unlisted, withdrawn: never an entry; the listing answer says unknown, or gives the withdrawal */
    gz_disc_host_unlist(&HS, ids[5]);
    wn = mk_withdrawal(&HOST, ids[4], TIP + 5, w);
    CHECK(gz_disc_host_withdraw(&HS, w, wn, TIP + 5) == GZ_DISC_OK);
    reindex(TIP + 5);
    CHECK(gz_disc_index_parse(HS.index, HS.index_len, &ix) == GZ_DISC_OK && ix.n_entries == 4);
    ok = 1;
    for (i = 0; i < ix.n_entries; i++)
        if (memcmp(ix.entries[i].outer_digest, ids[5], 32) == 0 || memcmp(ix.entries[i].outer_digest, ids[4], 32) == 0) ok = 0;
    CHECK(ok);
    /* W4: a withdrawn lobby cannot be listed again */
    on = mk_outer(HOST.pub, 44, 0, ob, sizeof ob);
    ln = mk_listing(&HOST, ob, on, TIP + 4, TIP + 500, l);
    CHECK(gz_disc_host_list(&HS, l, ln) == GZ_DISC_E_WITHDRAWN);   /* Kills disc-host-w4. */
    /* the answers, asked by two sources: the same bytes (H3) */
    memcpy(lq.chain, CHAIN, 32);
    memcpy(lq.outer_digest, ids[4], 32);
    gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 0, TIP + 5, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_answer_parse(ANS, ANSN, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANS_WITHDRAWN && an.rec_len == wn &&
          memcmp(an.rec, w, wn) == 0);   /* Kills disc-host-wd-first. */
    memcpy(ans_a, ANS, ANSN); ans_an = ANSN;
    CHECK(gz_disc_host_receive(&HS, &b, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 0, TIP + 5, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(ANSN == ans_an && memcmp(ANS, ans_a, ans_an) == 0 && memcmp(ANS_CONN, b.conn, 33) == 0);
    /* unlisted: unknown, naming the digest */
    memcpy(lq.outer_digest, ids[5], 32);
    gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 1) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 1, TIP + 5, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_answer_parse(ANS, ANSN, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANS_UNKNOWN &&
          memcmp(an.digest, ids[5], 32) == 0);
    /* listed but expired at the host's tip: unknown */
    memcpy(lq.outer_digest, ids[3], 32);
    gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 2) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 2, TIP + 500, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_answer_parse(ANS, ANSN, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANS_UNKNOWN);   /* Kills disc-host-live. */
    /* H6: another chain: ignored, nothing waits */
    memcpy(other_chain, CHAIN, 32); other_chain[0] ^= 1;
    memcpy(lq.chain, other_chain, 32);
    gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 3) == GZ_DISC_E_CHAIN);   /* Kills disc-host-h6. */
    {
        gz_disc_index_req_t q;
        memset(&q, 0, sizeof q); memcpy(q.chain, other_chain, 32);
        gz_disc_index_req_build(&q, IREQ, sizeof IREQ, &IREQN);
        CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 3) == GZ_DISC_E_CHAIN);   /* Kills disc-host-h6-index. */
    }
    CHECK(gz_disc_host_next(&HS, 3, TIP + 5, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_E_NONE);
    /* test 19: a malformed request, or a kind the host does not take: ignored */
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, 10, 4) != GZ_DISC_OK);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING, LREQ, LREQN, 4) == GZ_DISC_E_KIND);
    CHECK(gz_disc_host_next(&HS, 4, TIP + 5, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_E_NONE);
    /* the index answer is the current signed index, whoever asks */
    {
        gz_disc_index_req_t q;
        memset(&q, 0, sizeof q); memcpy(q.chain, CHAIN, 32); q.has_profiles = 1; q.profiles = 1;
        gz_disc_index_req_build(&q, IREQ, sizeof IREQ, &IREQN);
        CHECK(gz_disc_host_receive(&HS, &b, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 20000) == GZ_DISC_OK);
        CHECK(gz_disc_host_next(&HS, 20000, TIP + 5, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
        CHECK(gz_disc_index_msg_parse(ANS, ANSN, &in, &il) == GZ_DISC_OK && il == HS.index_len &&
              memcmp(in, HS.index, il) == 0);
        /* an index more than 6 blocks old is not served: the request waits for a fresh one */
        CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 30000) == GZ_DISC_OK);
        CHECK(gz_disc_host_next(&HS, 30000, TIP + 12, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_E_NONE);   /* Kills disc-host-fresh. */
        reindex(TIP + 12);
        CHECK(gz_disc_host_next(&HS, 30001, TIP + 12, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    }
    /* a seal for another host's index is refused */
    {
        uint8_t bb[700], dg[32], sig[64];
        size_t bl, n;
        gz_disc_entry_hint_t e;
        memset(&e, 0, sizeof e);
        CHECK(gz_disc_index_prepare(CHAIN, OTHER.pub, TIP, &e, 1, bb, sizeof bb, &bl, dg) == GZ_DISC_OK);
        schnorr(&OTHER, dg, sig);
        CHECK(gz_disc_host_index_seal(&HS, bb, sizeof bb, bl, sig, &n) == GZ_DISC_E_WRONG_HOST);   /* Kills disc-host-seal-own. */
    }
    /* W2 on the host: the withdrawal is served until withdrawn_height + 1,014 */
    memcpy(lq.chain, CHAIN, 32);
    memcpy(lq.outer_digest, ids[4], 32);
    gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 40000) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 40000, TIP + 5 + 1013, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_answer_parse(ANS, ANSN, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANS_WITHDRAWN);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 40001) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 40001, TIP + 5 + 1014, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_answer_parse(ANS, ANSN, &an) == GZ_DISC_OK && an.kind == GZ_DISC_ANS_UNKNOWN);   /* Kills disc-host-w2. */
}

/* H2 at serve time (review of #404: the two mutants once noted as
 * equivalent). A connection's source is the one it named last: a request
 * taken under one group's budget and still waiting when the same connection
 * names another group is served only within that other group's budget. */
static void test_h2_serve_budget(void)
{
    gz_disc_source_t a, b;
    int ni = 0, nl = 0, i;
    memset(IREQ, 0, sizeof IREQ);
    {
        gz_disc_index_req_t q;
        memset(&q, 0, sizeof q); memcpy(q.chain, CHAIN, 32);
        gz_disc_index_req_build(&q, IREQ, sizeof IREQ, &IREQN);
    }
    /* index: group 41 has had its one answer of the window */
    host_up(TIP);
    b = src_clear(41, 401);
    CHECK(gz_disc_host_receive(&HS, &b, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    drain(0, &ni, NULL);
    CHECK(ni == 1);
    /* A asks the index from group 40 (taken), then names group 41 with a listing request */
    a = src_clear(40, 400);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    a = src_clear(41, 400);
    lreq_for(400);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
    ni = nl = 0;
    drain(0, &ni, &nl);
    CHECK(nl == 1);
    CHECK(ni == 0);   /* group 41's index budget is spent: Kills disc-h2-src-serve. */
    /* listing: group 51 has had its four listing answers of the window */
    host_up(TIP);
    b = src_clear(51, 501);
    for (i = 0; i < 4; i++) {
        lreq_for(510 + i);
        CHECK(gz_disc_host_receive(&HS, &b, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
    }
    nl = 0;
    drain(0, NULL, &nl);
    CHECK(nl == 4);
    a = src_clear(50, 500);
    lreq_for(500);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
    a = src_clear(51, 500);
    CHECK(gz_disc_host_receive(&HS, &a, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    ni = nl = 0;
    drain(0, &ni, &nl);
    CHECK(ni == 1);
    CHECK(nl == 0);   /* group 51's listing budget is spent: Kills disc-h2-lst-serve. */
    /* the next window: served */
    drain(GZ_DISC_WINDOW_MS, &ni, &nl);
    CHECK(nl == 1);
}

/* Test 17 and H2: budgets per clearnet address group, per second in total. */
static void test_h2_clearnet(void)
{
    gz_disc_source_t s;
    int ni = 0, nl = 0, i, t, full = 0;
    host_up(TIP);
    memset(IREQ, 0, sizeof IREQ);
    {
        gz_disc_index_req_t q;
        memset(&q, 0, sizeof q); memcpy(q.chain, CHAIN, 32);
        gz_disc_index_req_build(&q, IREQ, sizeof IREQ, &IREQN);
    }
    /* one group, one connection, 10 index requests in 10 s: 1 answer */
    s = src_clear(7, 1);
    for (t = 0; t < 10; t++) {
        gz_disc_err_t e = gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, (uint64_t)t * 1000);
        CHECK(t == 0 ? e == GZ_DISC_OK : e == GZ_DISC_E_BUDGET);   /* Kills disc-h2-src. */
        drain((uint64_t)t * 1000, &ni, NULL);
    }
    CHECK(ni == 1);
    /* the next window: one more */
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 10000) == GZ_DISC_OK);
    drain(10000, &ni, NULL);
    CHECK(ni == 2);
    /* 100 fresh keys from one group: the same, 1 answer in 10 s; no more than 4 wait */
    host_up(TIP);
    ni = 0;
    for (i = 0; i < 100; i++) {
        s = src_clear(8, 100 + i);
        if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 20000 + (uint64_t)i * 50) == GZ_DISC_OK) full++;
        drain(20000 + (uint64_t)i * 50, &ni, NULL);
    }
    CHECK(ni == 1 && full == 1);   /* Kills disc-h2-group. */
    /* with nothing to answer yet, one index request of the group waits, from
     * whichever connection (M-1: the group's waiting requests count against
     * its budget) */
    host_up(TIP);
    HS.index_len = 0;
    full = 0;
    for (i = 0; i < 10; i++) {
        s = src_clear(8, 300 + i);
        if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK) full++;
    }
    CHECK(full == 1);
    /* and no more than 4 connections of one group hold a place: four with a
     * listing request each, then a fifth is refused */
    for (i = 0; i < 4; i++) {
        s = src_clear(18, 320 + i);
        lreq_for(320 + i);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
    }
    s = src_clear(18, 330);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_E_FULL);   /* Kills disc-h2-group-slots. */
    for (i = 0; i < (int)GZ_DISC_HOST_CONNS; i++)
        if (HS.conns[i].used && HS.conns[i].src.group[1] == 18) gz_disc_host_gone(&HS, HS.conns[i].src.conn);
    reindex(TIP);
    ni = 0;
    drain(0, &ni, NULL);
    drain(9999, &ni, NULL);
    CHECK(ni == 1);   /* the group's one answer of the window */
    /* 100 groups at once: at most 50 answers in that second */
    host_up(TIP);
    ni = 0;
    for (i = 0; i < 100; i++) {
        s = src_clear(1000 + i, 1000 + i);
        gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 50000);
    }
    drain(50000, &ni, NULL);
    drain(50999, &ni, NULL);
    CHECK(ni == 50);   /* Kills disc-h2-second. */
    drain(51000, &ni, NULL);
    CHECK(ni == (int)GZ_DISC_HOST_CONNS);   /* the rest, the next second; no more than 64 waited */
    /* listing requests: 4 per source per window */
    host_up(TIP);
    s = src_clear(9, 9);
    nl = 0;
    {
        gz_disc_listing_req_t lq;
        int okc = 0;
        memcpy(lq.chain, CHAIN, 32);
        for (i = 0; i < 6; i++) {
            memset(lq.outer_digest, i + 1, 32);
            gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
            if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 60000) == GZ_DISC_OK) okc++;
        }
        CHECK(okc == 4);   /* Kills disc-h2-lst. */
        drain(60000, NULL, &nl);
        CHECK(nl == 4);
        memset(lq.outer_digest, 9, 32);
        gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 65000) == GZ_DISC_E_BUDGET);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 70000) == GZ_DISC_OK);
        /* the same digest twice while waiting: once */
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 70001) == GZ_DISC_E_BUDGET);   /* Kills disc-h2-dup. */
    }
    /* two connections of one group share its 4 listing answers a window */
    host_up(TIP);
    {
        gz_disc_listing_req_t lq;
        gz_disc_source_t s1 = src_clear(11, 11), s2 = src_clear(11, 12);
        int okc = 0;
        memcpy(lq.chain, CHAIN, 32);
        for (i = 0; i < 4; i++) {
            memset(lq.outer_digest, 0x20 + i, 32);
            gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
            if (gz_disc_host_receive(&HS, &s1, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 80000) == GZ_DISC_OK) okc++;
            if (gz_disc_host_receive(&HS, &s2, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 80000) == GZ_DISC_OK) okc++;
        }
        CHECK(okc == 4);   /* M-1: what waits counts against the group's budget, across its connections */
        nl = 0;
        drain(80000, NULL, &nl);
        drain(89999, NULL, &nl);
        CHECK(nl == 4);
        drain(90000, NULL, &nl);
        CHECK(nl == 4);
    }
    /* a listing request not answered in 30 s is not answered */
    host_up(TIP);
    s = src_clear(12, 13);
    {
        gz_disc_listing_req_t lq;
        memcpy(lq.chain, CHAIN, 32);
        memcpy(lq.outer_digest, T1_ID, 32);
        gz_disc_listing_req_build(&lq, LREQ, sizeof LREQ, &LREQN);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK);
        CHECK(drain(30000, NULL, NULL) == 0);   /* Kills disc-h2-stale-lst. */
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 30001) == GZ_DISC_OK);
        CHECK(drain(59999, NULL, NULL) == 1);
    }
    /* a request waiting 30 s is dropped */
    host_up(TIP);
    HS.index_len = 0;   /* no index yet: index requests wait */
    s = src_clear(10, 10);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    CHECK(drain(29999, NULL, NULL) == 0);
    reindex(TIP);
    CHECK(drain(30000, NULL, NULL) == 0);   /* Kills disc-h2-stale. */
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 30001) == GZ_DISC_OK);
    CHECK(drain(30001, NULL, NULL) == 1);
    /* a connection gone: its waiting requests go */
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 40001) == GZ_DISC_OK);
    gz_disc_host_gone(&HS, s.conn);
    CHECK(drain(40001, NULL, NULL) == 0);
}

/* Test 17a, H2 and D27: Tor connections, each its own source, served in
 * turn from a shared Tor total; a resource first. */
static void test_h2_tor(void)
{
    gz_disc_source_t att = src_tor(1, 0), hon = src_tor(2, 0), res = src_tor(3, 1);
    int t10, honest_at = -1, i, ni = 0, full = 0;
    host_up(TIP);
    {
        gz_disc_index_req_t q;
        memset(&q, 0, sizeof q); memcpy(q.chain, CHAIN, 32);
        gz_disc_index_req_build(&q, IREQ, sizeof IREQ, &IREQN);
    }
    /* D27: one attacker at 10 a second from t = 0, one honest wallet once at t = 5 s */
    for (t10 = 0; t10 < 300 && honest_at < 0; t10++) {
        uint64_t t = (uint64_t)t10 * 100;
        (void)gz_disc_host_receive(&HS, &att, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, t);
        if (t10 == 50) CHECK(gz_disc_host_receive(&HS, &hon, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, t) == GZ_DISC_OK);
        while (gz_disc_host_next(&HS, t, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK)
            if (memcmp(ANS_CONN, hon.conn, 33) == 0) honest_at = t10;
    }
    CHECK(honest_at == 50);   /* answered at t = 5.0 s */   /* Kills disc-h2-tor-conn. */
    /* ten Tor connections at once: 8 in this window (the Tor total), 2 in the next */
    host_up(TIP);
    for (i = 0; i < 10; i++) {
        gz_disc_source_t s = src_tor(100 + i, 0);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    }
    drain(0, &ni, NULL);
    CHECK(ni == (int)GZ_DISC_TOR_INDEX);   /* Kills disc-h2-tor-total. */
    drain(10000, &ni, NULL);
    CHECK(ni == 10);
    /* in turn: a connection never served goes before one served in the last window */
    host_up(TIP);
    ni = 0;
    for (i = 0; i < 8; i++) {
        gz_disc_source_t s = src_tor(200 + i, 0);
        gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0);
    }
    drain(0, &ni, NULL);
    CHECK(ni == 8);
    /* the next window: the 8 ask again, then a ninth never served; the ninth goes first */
    for (i = 0; i < 8; i++) {
        gz_disc_source_t s = src_tor(200 + i, 0);
        CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 10000) == GZ_DISC_OK);
    }
    CHECK(gz_disc_host_receive(&HS, &hon, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 10000) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, 10000, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK &&
          memcmp(ANS_CONN, hon.conn, 33) == 0);   /* Kills disc-h2-turn. */
    /* a resource first */
    host_up(TIP);
    {
        gz_disc_source_t s = src_tor(300, 0);
        gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0);
        gz_disc_host_receive(&HS, &res, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 1);
        CHECK(gz_disc_host_next(&HS, 2, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK &&
              memcmp(ANS_CONN, res.conn, 33) == 0);   /* Kills disc-h2-resource. */
    }
    /* free Tor keys take at most half the places; a clearnet asker and a resource still get one */
    host_up(TIP);
    HS.index_len = 0;   /* nothing answered: every request keeps its place */
    for (i = 0; i < 40; i++) {
        gz_disc_source_t s = src_tor(400 + i, 0);
        if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_E_FULL) full++;
    }
    CHECK(full == 8);   /* Kills disc-h2-tor-slots. */   /* Kills disc-m1-tor-conn. */   /* Kills disc-m1-same-tor. */
    {
        gz_disc_source_t c = src_clear(77, 77);
        CHECK(gz_disc_host_receive(&HS, &c, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    }
    /* fill the rest with clearnet groups; a resource still finds a place */
    for (i = 0; i < 40; i++) {
        gz_disc_source_t c = src_clear(500 + i, 500 + i);
        (void)gz_disc_host_receive(&HS, &c, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0);
    }
    {
        /* M-1 (review of #396): a newcomer of a group not yet in the table
         * takes a place of the free Tor keys, which hold the most. */
        gz_disc_source_t c = src_clear(900, 900);
        CHECK(gz_disc_host_receive(&HS, &c, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    }
    CHECK(gz_disc_host_receive(&HS, &res, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);   /* Kills disc-h2-resource-room. */
}

/* A listing request for the digest made of `n`. */
static void lreq_for(int n)
{
    gz_disc_listing_req_t q;
    memset(&q, 0, sizeof q);
    memcpy(q.chain, CHAIN, 32);
    q.outer_digest[0] = 0x4d; q.outer_digest[1] = (uint8_t)(n >> 8); q.outer_digest[2] = (uint8_t)n;
    if (gz_disc_listing_req_build(&q, LREQ, sizeof LREQ, &LREQN) != GZ_DISC_OK) abort();
}

static int tor_places(void)
{
    int i, n = 0;
    for (i = 0; i < (int)GZ_DISC_HOST_CONNS; i++)
        if (HS.conns[i].used && HS.conns[i].src.tor && !HS.conns[i].src.resource &&
            (HS.conns[i].idx_pending || HS.conns[i].n_lst))
            n++;
    return n;
}

/* M-1 (review of #396), hostile first: a few address groups and free Tor keys
 * cannot fill the host's table so that honest newcomers are refused, and the
 * connections of one group share one budget for what waits. The bound: a
 * newcomer of a group holding no place is refused only while 64 different
 * sources hold one place each. */
static void test_m1_table(void)
{
    int i, j, ok = 0;
    gz_disc_source_t s;
    /* 16 groups x 4 connections, each with a listing request waiting: 64 places */
    host_up(TIP);
    HS.index_len = 0;
    for (i = 0; i < 16; i++)
        for (j = 0; j < 4; j++) {
            s = src_clear(2000 + i, 2000 + i * 4 + j);
            lreq_for(i * 4 + j);
            if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK) ok++;
        }
    CHECK(ok == 64);
    s = src_clear(2100, 2100);   /* an honest asker of a new group */
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);   /* Kills disc-m1-evict. */
    reindex(TIP);
    {
        int got = 0;
        while (gz_disc_host_next(&HS, 0, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK)
            if (ANS_KIND == GZ_DISC_KIND_INDEX && memcmp(ANS_CONN, s.conn, 33) == 0) got = 1;
        CHECK(got == 1);   /* and it is answered */
    }
    /* 32 free Tor keys and 8 groups x 4: 64 places; an honest clearnet
     * newcomer still gets in, in place of a free Tor key */
    host_up(TIP);
    HS.index_len = 0;
    ok = 0;
    for (i = 0; i < 32; i++) {
        s = src_tor(2200 + i, 0);
        if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK) ok++;
    }
    for (i = 0; i < 8; i++)
        for (j = 0; j < 4; j++) {
            s = src_clear(2300 + i, 2300 + i * 4 + j);
            lreq_for(100 + i * 4 + j);
            if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK) ok++;
        }
    CHECK(ok == 64 && tor_places() == 32);
    s = src_clear(2400, 2400);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK);
    CHECK(tor_places() == 31);   /* Kills disc-m1-most. */
    /* the bound: 64 groups, one place each; the 65th group is refused, and
     * so is a second connection of a group already holding one */
    host_up(TIP);
    HS.index_len = 0;
    ok = 0;
    for (i = 0; i < 64; i++) {
        s = src_clear(2500 + i, 2500 + i);
        if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK) ok++;
    }
    CHECK(ok == 64);
    s = src_clear(2600, 2600);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_E_FULL);   /* Kills disc-m1-two. */
    s = src_clear(2500, 2601);
    lreq_for(7);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_E_FULL);
    /* one group's connections share its budget for what waits: 4 connections
     * with 2 listing requests each queue 4, not 8 */
    host_up(TIP);
    ok = 0;
    for (j = 0; j < 4; j++)
        for (i = 0; i < 2; i++) {
            s = src_clear(2700, 2700 + j);
            lreq_for(200 + j * 2 + i);
            if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_LISTING_REQ, LREQ, LREQN, 0) == GZ_DISC_OK) ok++;
        }
    CHECK(ok == (int)GZ_DISC_SRC_LISTING);   /* Kills disc-m1-src-waiting. */
    /* and one index request waits for the whole group */
    ok = 0;
    for (j = 0; j < 4; j++) {
        s = src_clear(2800, 2800 + j);
        if (gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, IREQ, IREQN, 0) == GZ_DISC_OK) ok++;
    }
    CHECK(ok == 1);   /* Kills disc-m1-src-index. */
}

/* ------------------------------------------------------------ the asker */

/* DQ2 and F3: once per node per hour, at most 32 nodes per hour; a node that
 * did not answer in 30 s is left alone for 10 minutes; at most 4 listing
 * requests pending per node. */
/* A query the person starts (gz_disc_ask_index_now; local-api.md 21): once
 * per 10 s per host, outside DQ2's hour and 32 nodes, still under a pending
 * request and F3. Hostile first: the person cannot be made to flood a host,
 * and a host that did not answer is still left alone. */
static void ask_answered_now(uint64_t t)
{
    gz_disc_source_t s = src_clear((int)(t / 1000) + 1, (int)(t / 1000) + 1);
    gz_disc_entry_hint_t hints[4];
    size_t nh = 0;
    gz_disc_index_req_t q;
    uint8_t r[64];
    size_t rn = 0;
    memset(&q, 0, sizeof q);
    memcpy(q.chain, gz_terms_signet(), 32);   /* the request as the asker wrote it (a refused ask clears IREQ) */
    CHECK(gz_disc_index_req_build(&q, r, sizeof r, &rn) == GZ_DISC_OK);
    CHECK(gz_disc_host_receive(&HS, &s, GZ_DISC_KIND_INDEX_REQ, r, rn, t) == GZ_DISC_OK);
    CHECK(gz_disc_host_next(&HS, t, TIP, NOW, ANS_CONN, &ANS_KIND, ANS, sizeof ANS, &ANSN) == GZ_DISC_OK);
    CHECK(gz_disc_on_index(&AS, HOST.pub, ANS, ANSN, TIP, t, hints, &nh) == GZ_DISC_OK);
}

static void test_person_query(void)
{
    uint8_t node[33];
    int i, rate = 0;
    host_up(TIP);
    asker_up();
    /* every 10 s, never sooner (the API's own limit) */
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 0, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK && IREQN == 34);
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 1, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);
    ask_answered_now(100);
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 9999, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);   /* Kills disc-now-10s, disc-now-ever. */
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 10000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);   /* Kills disc-now-10s-edge. */
    ask_answered_now(10100);
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 15000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);   /* Kills disc-now-stamp. */
    /* outside DQ2's hour for that node: the asker's own poll is still refused, the person's is not */
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, 20100, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);   /* the program's first poll */
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 20150, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);   /* pending. Kills disc-now-pending. */
    ask_answered_now(20200);
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, 30200, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 30200, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);   /* Kills disc-now-hour. */
    /* a host that did not answer: F3 holds for the person too */
    gz_disc_asker_tick(&AS, 30200 + 30000);
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 30200 + 30000 + 599999, IREQ, sizeof IREQ, &IREQN) ==
          GZ_DISC_E_RATE);   /* Kills disc-now-f3. */
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0, 30200 + 30000 + 600000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    /* the person's asks are not counted in DQ2's 32 nodes an hour */
    asker_up();
    memset(node, 0, 33);
    node[0] = 2;
    for (i = 0; i < 40; i++) {
        node[1] = (uint8_t)i;
        CHECK(gz_disc_ask_index_now(&AS, node, 0, (uint64_t)i * 1000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    }
    node[1] = 200;
    for (i = 0; i < 32; i++)
        if (gz_disc_ask_index(&AS, node, 0, 50000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE) rate++;
    CHECK(rate == 31);   /* the first poll passes (DQ2 has 32 free), then this node waits its hour */
    /* arguments, as gz_disc_ask_index */
    CHECK(gz_disc_ask_index_now(NULL, HOST.pub, 0, 0, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_ask_index_now(&AS, HOST.pub, 0x08, 0, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_ARGUMENT);
}

static void test_dq2_asker(void)
{
    uint8_t node[33], id[32];
    int i, rate = 0;
    uint64_t t = 0;
    asker_up();
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, t, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, t + 1, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);   /* pending */
    gz_disc_asker_tick(&AS, t + 30000);   /* no answer: F3 */
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, t + 3599999, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);   /* Kills disc-dq2-node. */
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, t + 3600000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    /* F3 after an index request that lapsed: no listing request to that node for 10 minutes */
    asker_up();
    memset(id, 1, 32);
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0, 0, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 30000, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE);   /* Kills disc-f3-index. */
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 629999, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE);
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 630000, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_OK);
    /* 32 nodes an hour (HOST was the first in this hour) */
    asker_up();
    memset(node, 0, 33); node[0] = 2;
    for (i = 0; i < 40; i++) {
        node[1] = (uint8_t)i;
        if (gz_disc_ask_index(&AS, node, 0, (uint64_t)i * 1000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE) rate++;
    }
    CHECK(rate == 8);   /* Kills disc-dq2-nodes. */
    node[1] = 39;
    CHECK(gz_disc_ask_index(&AS, node, 0, 3600000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);   /* the first slot is free again */
    node[1] = 38;
    CHECK(gz_disc_ask_index(&AS, node, 0, 3600001, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_E_RATE);
    CHECK(gz_disc_ask_index(&AS, node, 0, 3601000, IREQ, sizeof IREQ, &IREQN) == GZ_DISC_OK);
    /* F3 on listings: no answer in 30 s, that node is left alone 10 minutes */
    asker_up();
    memset(id, 1, 32);
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 0, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_OK && LREQN == 68);
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 1, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE);   /* the same, pending */
    id[0] = 2;
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 29999, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_OK);
    id[0] = 3;
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 30000, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE);   /* Kills disc-f3. */
    /* the second request lapsed too (at 59,999): 10 minutes from then, however late it is noticed */
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 59999 + 599999, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE);
    CHECK(gz_disc_ask_listing(&AS, HOST.pub, id, 59999 + 600000, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_OK);   /* Kills disc-f3-from. */
    /* at most 4 pending to one node */
    asker_up();
    rate = 0;
    for (i = 0; i < 6; i++) {
        memset(id, 10 + i, 32);
        if (gz_disc_ask_listing(&AS, HOST.pub, id, 0, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE) rate++;
    }
    CHECK(rate == 2);   /* Kills disc-ask-four. */
    /* at most 64 nodes remembered: a flood of hosts does not grow the asker */
    asker_up();
    rate = 0;
    memset(id, 1, 32);
    for (i = 0; i < 100; i++) {
        node[1] = (uint8_t)i; node[2] = 0x55;
        if (gz_disc_ask_listing(&AS, node, id, 0, LREQ, sizeof LREQ, &LREQN) == GZ_DISC_E_RATE) rate++;
    }
    CHECK(rate == 100 - (int)GZ_DISC_ASK_NODES);   /* Kills disc-ask-node-busy. */
}

/* Arguments and every name. */
static void test_arguments(void)
{
    gz_disc_ctx_t c = ctx_default(), x;
    uint8_t b[100];
    size_t n;
    gz_disc_entry_hint_t hints[4];
    gz_disc_ans_kind_t k;
    x = c; x.chain[0] ^= 1;
    CHECK(gz_disc_host_init(&HS, &x, HOST.pub) == GZ_DISC_E_CHAIN);
    CHECK(gz_disc_asker_init(&AS, &x) == GZ_DISC_E_CHAIN);
    {
        uint8_t bad[33];
        memset(bad, 0, 33); bad[0] = 2;
        CHECK(gz_disc_host_init(&HS, &c, bad) == GZ_DISC_E_ARGUMENT);
    }
    x = c; x.crypto = NULL;
    CHECK(gz_disc_host_init(&HS, &x, HOST.pub) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_asker_init(&AS, &x) == GZ_DISC_E_ARGUMENT);
    host_up(TIP);
    CHECK(gz_disc_host_next(&HS, 0, TIP, NOW, ANS_CONN, &ANS_KIND, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_host_receive(&HS, NULL, GZ_DISC_KIND_INDEX_REQ, b, 0, 0) == GZ_DISC_E_ARGUMENT);
    asker_up();
    CHECK(gz_disc_ask_index(&AS, HOST.pub, 0x08, 0, b, sizeof b, &n) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_on_index(&AS, HOST.pub, NULL, 0, TIP, 0, hints, &n) == GZ_DISC_E_ARGUMENT);
    CHECK(gz_disc_on_listing(&AS, &RD, HOST.pub, NULL, 0, TIP, NOW, 0, &k) == GZ_DISC_E_ARGUMENT);
    {
        int e, ok = 1;
        for (e = GZ_DISC_OK; e <= GZ_DISC_E_ARGUMENT; e++)
            if (strcmp(gz_disc_err_name((gz_disc_err_t)e), "?") == 0) ok = 0;
        CHECK(ok);
    }
}

int main(void)
{
    uint8_t dg[32], sig[64], a[200];
    size_t bl;
    gz_disc_listing_in_t in;
    CTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(CTX, &CRYPTO);
    memcpy(CHAIN, gz_terms_signet(), 32);
    HOST = test_key("host");
    OTHER = test_key("other host");
    COIN = test_key("host coin");
    T1N = unhex(T1_OUTER, T1, sizeof T1);
    unhex(T1_DIGEST, T1_ID, 32);
    tr_sha256((const uint8_t *)"gazpacho test coin txid", 23, D2_OP);
    memset(D2_OP + 32, 0, 4);
    /* D4, through piece 1's builder with the book's signature */
    memset(&in, 0, sizeof in);
    in.outer = T1; in.outer_len = T1N; in.start_height = START; in.expiry_height = EXPIRY;
    in.anchor = a; in.anchor_len = unhex(D2_ANCHOR, a, sizeof a);
    if (gz_disc_listing_prepare(&in, D4, sizeof D4, &bl, dg) != GZ_DISC_OK) abort();
    schnorr(&HOST, dg, sig);
    if (gz_disc_listing_seal(D4, sizeof D4, bl, sig, &CRYPTO, &D4N) != GZ_DISC_OK) D4N = bl;

    RUN_COUNTED(test_d5);
    RUN_COUNTED(test_bit);
    RUN_COUNTED(test_native_table);
    RUN_COUNTED(test_records_hostile);
    RUN_COUNTED(test_honest);
    RUN_COUNTED(test_q1_index_hostile);
    RUN_COUNTED(test_q4_listing_hostile);
    RUN_COUNTED(test_empty_index);
    RUN_COUNTED(test_host_answers);
    RUN_COUNTED(test_h2_clearnet);
    RUN_COUNTED(test_h2_serve_budget);
    RUN_COUNTED(test_h2_tor);
    RUN_COUNTED(test_m1_table);
    RUN_COUNTED(test_dq2_asker);
    RUN_COUNTED(test_person_query);
    RUN_COUNTED(test_arguments);
    secp256k1_context_destroy(CTX);
    if (MISSING) {
        printf("FAIL: %d keys or signatures missing from disc_sigs.h: save the NEED lines above to a file and run\n"
               "  python3 tools/disc-vectors.py --add tests/discovery/disc_sigs.h FILE\n", MISSING);
        return 1;
    }
    return check_done();
}

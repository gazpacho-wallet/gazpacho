/* terms.md: vectors T1 to T7 and the tests of section 12 (encoding, shape,
 * signatures and identity, versions and freezing, comparison), with every
 * bound refused one past its edge and accepted at it. */
#include "tree_test.h"
#include "gazpacho/tree_import.h"
#include "../../core/tree/internal.h"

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
static const char *T1_SIG = "0bb885ba5dbf0f21fda26a90c68d6736f71619b72583d8691581319efafdfeb5"
                            "db7c87c85def6708994c5b78dc93be56fd9dd9f670147f353d74787d922bf54d";
static const char *T2_CUR =
    "022075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a4"
    "24f2040400000001400800000000000001f4420800000000000003e844080000"
    "0000000003e8";
static const char *T2_DIGEST = "d1db6ddfd5a2c12ae197036f285457ae6ceaf468c2a47fb71691dde4b1153942";
static const char *T2_SIG = "a739c225be7e2842c2e7925c12b8e824751ba1d019e31c9f16342cf78f02633f"
                            "f00d0ef1ff618b18456f472818758017a0e682b211d553d00edf3e2d1b1c140d";
static const char *T3_CUR =
    "022075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a4"
    "24f2040400000002400800000000000005dc420800000000000003e844080000"
    "0000000003e8";
static const char *T3_DIGEST = "ba3bccb892b8b65321956753d973bfba1bbdcbf2e5c68e28052683a713b2b7be";
static const char *T3_SIG = "7a692794d41ad38a845e6533b2499b197a3d63d86f196d274a14d4aa33478bf3"
                            "f563f2503def1c0b1bf53e096cd2e7be0f45f10c30066f5a6be5d98ff53fff5b";
static const char *T5_CUR =
    "022075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a4"
    "24f2040400000003400800000000000007d1420800000000000003e844080000"
    "0000000003e8";

/* T9 (terms.md 11): T1 with tree_design 2 and claim_delay 144, by tools/spec-vectors.py. */
static const char *T9_OUTER =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02"
    "00030e08000000006af501801001001204000075301404000927c016040000ea"
    "6018090004000300100104031a04000000901c04000000241e08000000000001"
    "86a02004000000642201002801022c0200904010000000000000000000000000"
    "000007d04210000000000000000000000000000003e844100000000000000064"
    "00000000000009c4";
static const char *T9_DIGEST = "0a9af9449cbc01316380649e8c2ad61fc1635939c8b28e3e43b82300285f65da";
static const char *T9_SIG = "c546ea5766725af5e13249acb8adcb758e03b71a598c021126d0293df4fe46af"
                            "83be954c4535ca616e2dc9de70159bb137c2ec665f0067bc447a7bbad048b135";
static const char *T9_145_DIGEST = "97a12637f94f528d8667086327a2eeb3d422000a64710a9a6240b2bcceebf62e";

static const gz_terms_policy_t SLICE1 = {1};
static const gz_terms_policy_t ANY = {0};

/* ---- an independent TLV writer for hostile records ---- */
typedef struct { uint8_t b[5000]; size_t n; } rec_t;
static void bs(rec_t *r, uint64_t x)
{
    if (x < 0xfd) r->b[r->n++] = (uint8_t)x;
    else if (x < 0x10000) { r->b[r->n++] = 0xfd; r->b[r->n++] = (uint8_t)(x >> 8); r->b[r->n++] = (uint8_t)x; }
    else { int i; r->b[r->n++] = 0xfe; for (i = 3; i >= 0; i--) r->b[r->n++] = (uint8_t)(x >> (8 * i)); }
}
static void add(rec_t *r, uint64_t type, const uint8_t *v, size_t len)
{
    bs(r, type); bs(r, len); memcpy(r->b + r->n, v, len); r->n += len;
}

/* Re-encode T1 with one field replaced by an arbitrary value (same type). */
static void t1_with(rec_t *r, uint64_t type, const uint8_t *v, size_t len, uint64_t extra_type,
                    const uint8_t *ev, size_t elen)
{
    uint8_t outer[GZ_TERMS_OUTER_MAX];
    size_t n = unhex(T1_OUTER, outer, sizeof outer), i = 0;
    int extra_done = extra_type == 0;
    r->n = 0;
    while (i < n) {
        uint64_t t = outer[i], l = outer[i + 1];
        if (!extra_done && extra_type < t) { add(r, extra_type, ev, elen); extra_done = 1; }
        if (t == type) add(r, t, v, len);
        else add(r, t, outer + i + 2, (size_t)l);
        i += 2 + (size_t)l;
    }
    if (!extra_done) add(r, extra_type, ev, elen);
}

static gz_terms_err_t dec(const rec_t *r, const gz_terms_policy_t *pol)
{
    static gz_terms_outer_t o;
    return gz_terms_decode_outer(r->b, r->n, pol, &o);
}

static void u16be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void u32be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void u64be(uint8_t *p, uint64_t v) { u32be(p, (uint32_t)(v >> 32)); u32be(p + 4, (uint32_t)v); }

/* One bound: value `bad` refused with `e`, value `good` accepted. */
static void bound_u16(uint64_t type, uint32_t good, uint32_t bad, gz_terms_err_t e)
{
    rec_t r; uint8_t v[2];
    u16be(v, good); t1_with(&r, type, v, 2, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
    u16be(v, bad); t1_with(&r, type, v, 2, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == e);
}
static void bound_u32(uint64_t type, uint32_t good, uint32_t bad, gz_terms_err_t e)
{
    rec_t r; uint8_t v[4];
    u32be(v, good); t1_with(&r, type, v, 4, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
    u32be(v, bad); t1_with(&r, type, v, 4, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == e);
    if (dec(&r, &SLICE1) != e) printf("  type %llu value %u gave %s\n", (unsigned long long)type, bad, gz_terms_err_name(dec(&r, &SLICE1)));
}
static void bound_u64(uint64_t type, uint64_t good, uint64_t bad, gz_terms_err_t e)
{
    rec_t r; uint8_t v[8];
    u64be(v, good); t1_with(&r, type, v, 8, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
    u64be(v, bad); t1_with(&r, type, v, 8, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == e);
}
static void bound_range(uint64_t type, uint64_t lo, uint64_t hi, gz_terms_err_t e)
{
    rec_t r; uint8_t v[16];
    u64be(v, lo); u64be(v + 8, hi); t1_with(&r, type, v, 16, 0, NULL, 0); CHECK(dec(&r, &SLICE1) == e);
}
static gz_terms_err_t shapes(const char *hex)
{
    rec_t r; uint8_t v[1100];
    size_t n = unhex(hex, v, sizeof v);
    t1_with(&r, 24, v, n, 0, NULL, 0);
    return dec(&r, &SLICE1);
}

static void test_sha256(void)
{
    uint8_t h[32], big[1000];
    tr_sha256((const uint8_t *)"", 0, h);
    CHECK(eqhex(h, 32, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    tr_sha256((const uint8_t *)"abc", 3, h);
    CHECK(eqhex(h, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    tr_sha256((const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
    CHECK(eqhex(h, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    memset(big, 'a', sizeof big);
    {   /* one million 'a', written in uneven pieces */
        tr_sha256_t s; size_t done = 0, piece = 1;
        tr_sha256_init(&s);
        while (done < 1000000) {
            size_t k = 1000000 - done < piece ? 1000000 - done : piece;
            tr_sha256_write(&s, big, k); done += k; piece = piece % 997 + 1;
        }
        tr_sha256_done(&s, h);
        CHECK(eqhex(h, 32, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
    }
}

static void test_vectors(void)
{
    gz_terms_outer_t t, d;
    gz_terms_current_t c, cd;
    uint8_t out[GZ_TERMS_OUTER_MAX], dig[32], sig[64], cur[1024], want[1024];
    size_t n, m;
    char hx[200];

    /* T1: the struct encodes to exactly the published bytes, digest, signature. */
    t1_terms(&t);
    n = gz_terms_encode_outer(&t, out, sizeof out);
    CHECK(n == 225);
    CHECK(eqhex(out, n, T1_OUTER));
    gz_terms_outer_digest(out, n, dig);
    CHECK(eqhex(dig, 32, T1_DIGEST));
    test_sign("host", dig, sig);
    CHECK(eqhex(sig, 64, T1_SIG));
    tohex(t.host_key, 33, hx);
    CHECK(strcmp(hx, "02b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473349156") == 0);
    {
        uint8_t k[33];
        test_pub("member 1 factory", k);
        CHECK(eqhex(k, 33, "0223a26c411e719d542783e3bb05fa00a467fb73227d495ab89734fef0ecec3974"));
        test_pub("member 1 contribution", k);
        CHECK(eqhex(k, 33, "024322bd904fa9770421b0b48f08e961d473f3ee9a36a5bc85fa3cac30fa2e15ae"));
    }
    /* ...and the bytes decode to the same struct. */
    CHECK(gz_terms_decode_outer(out, n, &SLICE1, &d) == GZ_TERMS_OK);
    CHECK(memcmp(&d, &t, sizeof t) == 0);

    /* T2 and T3. */
    t1_current(dig, 1, 500, 1000, 1000, &c);
    m = gz_terms_encode_current(&c, cur, sizeof cur);
    CHECK(m == 70 && eqhex(cur, m, T2_CUR));
    gz_terms_current_digest(cur, m, want);
    CHECK(eqhex(want, 32, T2_DIGEST));
    test_sign("host", want, sig);
    CHECK(eqhex(sig, 64, T2_SIG));
    CHECK(gz_terms_decode_current(cur, m, &d, &cd) == GZ_TERMS_OK && memcmp(&cd, &c, sizeof c) == 0);
    t1_current(dig, 2, 1500, 1000, 1000, &c);
    m = gz_terms_encode_current(&c, cur, sizeof cur);
    CHECK(m == 70 && eqhex(cur, m, T3_CUR));
    gz_terms_current_digest(cur, m, want);
    CHECK(eqhex(want, 32, T3_DIGEST));
    test_sign("host", want, sig);
    CHECK(eqhex(sig, 64, T3_SIG));

    /* T4: record 10's length written fd0002 is refused; the bytes differ from offset 91. */
    {
        uint8_t bad[300];
        size_t k = unhex(T1_OUTER, bad, sizeof bad), i, at = 0;
        for (i = 0; i + 3 < k; i++)
            if (bad[i] == 0x0a && bad[i + 1] == 0x02 && bad[i + 2] == 0x00 && bad[i + 3] == 0x08) { at = i; break; }
        CHECK(at == 90);
        memmove(bad + at + 4, bad + at + 2, k - at - 2);
        bad[at + 1] = 0xfd; bad[at + 2] = 0x00; bad[at + 3] = 0x02;
        k += 2;
        CHECK(gz_terms_decode_outer(bad, k, &ANY, &d) == GZ_TERMS_E_NOT_MINIMAL);
        gz_terms_outer_digest(bad, k, want);
        tohex(want, 32, hx);
        CHECK(strncmp(hx, "adb3a733", 8) == 0 && strcmp(hx + 56, "eb352a4d") == 0);
    }
    /* T5: joining fee 2,001 outside 0 to 2,000. */
    CHECK(gz_terms_decode_outer(out, n, &SLICE1, &d) == GZ_TERMS_OK);
    m = unhex(T5_CUR, cur, sizeof cur);
    CHECK(gz_terms_decode_current(cur, m, &d, &cd) == GZ_TERMS_E_ADJ_VALUE);
}

static void test_receive(void)
{
    uint8_t outer[300], cur[100], cur3[100], osig[64], csig[64], csig3[64], od[32], cd[32], pinned[33], scope[32];
    size_t on = unhex(T1_OUTER, outer, sizeof outer), cn = unhex(T2_CUR, cur, sizeof cur), c3 = unhex(T3_CUR, cur3, sizeof cur3);
    gz_terms_outer_t o;
    gz_terms_current_t c;
    gz_tree_crypto_t cr;
    gz_tree_secp_crypto(test_ctx(), &cr);
    unhex(T1_SIG, osig, 64); unhex(T2_SIG, csig, 64); unhex(T3_SIG, csig3, 64);
    unhex(T1_DIGEST, scope, 32);
    test_pub("host", pinned);
    CHECK(gz_terms_receive(outer, on, osig, cur, cn, csig, scope, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_OK);
    CHECK(eqhex(cd, 32, T2_DIGEST) && c.version == 1);
    CHECK(gz_terms_receive(outer, on, osig, cur3, c3, csig3, scope, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_OK);
    /* Test 7: another key's signature; a host key that is not the pinned key;
     * a signature over the wrong digest, both ways. */
    {
        uint8_t other[33], s2[64], dig2[32];
        test_pub("member 1 factory", other);
        CHECK(gz_terms_receive(outer, on, osig, cur, cn, csig, scope, other, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_PINNED_KEY);
        unhex(T1_DIGEST, dig2, 32);
        test_sign("member 1 factory", dig2, s2);
        CHECK(gz_terms_receive(outer, on, s2, cur, cn, csig, scope, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_OUTER_SIG);
        /* the outer digest signed, presented as the current signature, and the other way round */
        CHECK(gz_terms_receive(outer, on, osig, cur, cn, osig, scope, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_CURRENT_SIG);
        CHECK(gz_terms_receive(outer, on, csig, cur, cn, csig, scope, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_OUTER_SIG);
        /* the outer digest put through the current tag is not the current digest */
        gz_terms_current_digest(outer, on, dig2);
        CHECK(!eqhex(dig2, 32, T1_DIGEST));
    }
    /* Scope mismatch (step 2) and a current record naming another outer digest (step 6). */
    {
        uint8_t sc[32], bad[100], bsig[64], bd[32];
        memcpy(sc, scope, 32); sc[0] ^= 1;
        CHECK(gz_terms_receive(outer, on, osig, cur, cn, csig, sc, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_SCOPE);
        memcpy(bad, cur, cn); bad[2] ^= 1;
        gz_terms_current_digest(bad, cn, bd);
        test_sign("host", bd, bsig);
        CHECK(gz_terms_receive(outer, on, osig, bad, cn, bsig, scope, pinned, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_OUTER_DIGEST);
    }
    /* Test 9: a mainnet chain hash is refused by a Slice 1 app; another app may decode it. */
    {
        rec_t r; uint8_t main_chain[32];
        unhex("6fe28c0ab6f1b372c1a6a246ae63f74f931e8365e15a089c68d6190000000000", main_chain, 32);
        t1_with(&r, 2, main_chain, 32, 0, NULL, 0);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_CHAIN);
        CHECK(dec(&r, &ANY) == GZ_TERMS_OK);
    }
    /* Test 8: equal rules, another salt: another identifier. */
    {
        rec_t r; uint8_t salt[16] = {1}, d1[32];
        t1_with(&r, 6, salt, 16, 0, NULL, 0);
        gz_terms_outer_digest(r.b, r.n, d1);
        CHECK(!eqhex(d1, 32, T1_DIGEST));
    }
    /* A host key with prefix 02 that is not on the curve: refused at step 3. */
    {
        rec_t r; uint8_t k[33], d1[32], s1[64];
        memset(k, 0xff, 33); k[0] = 2;            /* x >= p: not a point */
        t1_with(&r, 4, k, 33, 0, NULL, 0);
        gz_terms_outer_digest(r.b, r.n, d1);
        test_sign("host", d1, s1);
        CHECK(gz_terms_receive(r.b, r.n, s1, cur, cn, csig, d1, k, &SLICE1, &cr, &o, od, &c, cd) == GZ_TERMS_E_HOST_KEY);
    }
}

static void test_encoding_rules(void)
{
    rec_t r;
    uint8_t outer[300], v[64];
    size_t n = unhex(T1_OUTER, outer, sizeof outer);
    gz_terms_outer_t o;
    gz_terms_current_t c;
    uint8_t dig[32];
    unhex(T1_DIGEST, dig, 32);

    /* Types out of order and repeated. */
    {
        uint8_t b[300];
        memcpy(b, outer, n);
        CHECK(gz_terms_decode_outer(b, n, &SLICE1, &o) == GZ_TERMS_OK);
        /* swap the order of records 2 and 4 */
        r.n = 0;
        add(&r, 4, outer + 36, 33);
        add(&r, 2, outer + 2, 32);
        memcpy(r.b + r.n, outer + 69, n - 69); r.n += n - 69;
        CHECK(dec(&r, &ANY) == GZ_TERMS_E_ORDER);
        r.n = 0;
        add(&r, 2, outer + 2, 32);
        add(&r, 2, outer + 2, 32);
        memcpy(r.b + r.n, outer + 34, n - 34); r.n += n - 34;
        CHECK(dec(&r, &ANY) == GZ_TERMS_E_ORDER);
    }
    /* Each fixed-width value one byte short and one long. */
    {
        static const struct { uint8_t type; uint8_t size; } F[] = {
            {2, 32}, {4, 33}, {6, 16}, {8, 1}, {10, 2}, {12, 2}, {14, 8}, {16, 1}, {18, 4}, {20, 4}, {22, 4},
            {26, 4}, {28, 4}, {30, 8}, {32, 4}, {34, 1}, {64, 16}, {66, 16}, {68, 16}};
        size_t i;
        memset(v, 0, sizeof v);
        for (i = 0; i < sizeof F / sizeof F[0]; i++) {
            t1_with(&r, F[i].type, v, F[i].size - 1u, 0, NULL, 0);
            CHECK(dec(&r, &ANY) == GZ_TERMS_E_LENGTH);
            t1_with(&r, F[i].type, v, F[i].size + 1u, 0, NULL, 0);
            CHECK(dec(&r, &ANY) == GZ_TERMS_E_LENGTH);
        }
    }
    /* A truncated last record; a length past the end. */
    CHECK(gz_terms_decode_outer(outer, n - 1, &SLICE1, &o) == GZ_TERMS_E_TRUNCATED);
    {
        uint8_t b[300];
        memcpy(b, outer, n);
        b[n - 17] = 17;   /* record 68's length 0x10 -> 0x11 */
        CHECK(gz_terms_decode_outer(b, n, &SLICE1, &o) == GZ_TERMS_E_TRUNCATED);
    }
    /* Size limits: an outer record of 4,096 bytes is read; 4,097 is not. The
     * description fills the room (odd types of 1..63 are skipped: use 63). */
    {
        uint8_t pad[4096];
        size_t room;
        memset(pad, 'a', sizeof pad);
        t1_with(&r, 0, NULL, 0, 63, pad, 1);
        room = 4096 - r.n + 1;   /* grow the one-byte value to fill exactly 4,096 */
        t1_with(&r, 0, NULL, 0, 63, pad, room - 2);   /* the length becomes fd xx xx: two more bytes */
        CHECK(r.n == 4096);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        t1_with(&r, 0, NULL, 0, 63, pad, room - 1);
        CHECK(r.n == 4097);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_TOO_LONG);
    }
    {
        rec_t cr;
        uint8_t pad[1100];
        uint8_t d8[8] = {0};
        memset(pad, 0, sizeof pad);
        cr.n = 0;
        add(&cr, 2, dig, 32);
        u32be(v, 1); add(&cr, 4, v, 4);
        add(&cr, 64, d8, 8); add(&cr, 66, d8, 8); u64be(d8, 100); add(&cr, 68, d8, 8);
        CHECK(gz_terms_decode_outer(outer, n, &SLICE1, &o) == GZ_TERMS_OK);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_OK);
        /* pad with an unknown odd adjustable type? Not allowed in the outer;
         * use the size check directly: 1,025 bytes is refused before parsing. */
        memcpy(pad, cr.b, cr.n);
        CHECK(gz_terms_decode_current(pad, 1025, &o, &c) == GZ_TERMS_E_TOO_LONG);
        CHECK(gz_terms_decode_current(pad, 1024, &o, &c) != GZ_TERMS_E_TOO_LONG);
    }
    /* Test 3: unknown even types in 1..63, in 64..127 and from 128: refused.
     * An unknown odd type of 1..63 is skipped, but changes the digest. */
    memset(v, 0, sizeof v);
    t1_with(&r, 0, NULL, 0, 36, v, 1);  CHECK(dec(&r, &ANY) == GZ_TERMS_E_UNKNOWN_EVEN);   /* reserved even 36 */
    t1_with(&r, 0, NULL, 0, 38, v, 1);  CHECK(dec(&r, &ANY) == GZ_TERMS_E_UNKNOWN_EVEN);
    t1_with(&r, 0, NULL, 0, 70, v, 16); CHECK(dec(&r, &ANY) == GZ_TERMS_E_UNKNOWN_EVEN);
    t1_with(&r, 0, NULL, 0, 72, v, 16); CHECK(dec(&r, &ANY) == GZ_TERMS_E_UNKNOWN_EVEN);
    t1_with(&r, 0, NULL, 0, 128, v, 1); CHECK(dec(&r, &ANY) == GZ_TERMS_E_RESERVED_TYPE);
    t1_with(&r, 0, NULL, 0, 129, v, 1); CHECK(dec(&r, &ANY) == GZ_TERMS_E_RESERVED_TYPE);
    t1_with(&r, 0, NULL, 0, 0, v, 0);   CHECK(dec(&r, &ANY) == GZ_TERMS_OK);   /* extra_type 0: nothing added */
    {
        uint8_t d1[32];
        t1_with(&r, 0, NULL, 0, 35, v, 3);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        gz_terms_outer_digest(r.b, r.n, d1);
        CHECK(!eqhex(d1, 32, T1_DIGEST));
        CHECK(gz_terms_decode_outer(r.b, r.n, &SLICE1, &o) == GZ_TERMS_OK && o.n_unknown_odd == 1);
    }
    /* An odd adjustable type 65 is a range; its current record must carry it. */
    {
        uint8_t rg[16];
        u64be(rg, 1); u64be(rg + 8, 5);
        t1_with(&r, 0, NULL, 0, 65, rg, 16);
        CHECK(gz_terms_decode_outer(r.b, r.n, &SLICE1, &o) == GZ_TERMS_OK && o.n_adj == 4);
    }
    /* UTF-8 in the display texts: an overlong form and a surrogate are refused. */
    {
        static const uint8_t overlong[2] = {0xc0, 0xaf}, surrogate[3] = {0xed, 0xa0, 0x80}, ok[4] = {0xf0, 0x9f, 0x8d, 0x85};
        t1_with(&r, 0, NULL, 0, 3, overlong, 2);  CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 5, surrogate, 3); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 3, ok, 4);        CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        memset(v, 'x', 33);
        t1_with(&r, 0, NULL, 0, 3, v, 32);        CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        t1_with(&r, 0, NULL, 0, 3, v, 33);        CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);
        t1_with(&r, 0, NULL, 0, 3, v, 0);         CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);
    }
    /* The other UTF-8 rules (review B, B7): an overlong 4-byte form, a code
     * point above U+10FFFF, a bad continuation byte, a sequence cut short at
     * the end of the value; and the edges that are accepted. */
    {
        static const uint8_t over4[4] = {0xf0, 0x8f, 0xbf, 0xbf}, min4[4] = {0xf0, 0x90, 0x80, 0x80},
                             above[4] = {0xf4, 0x90, 0x80, 0x80}, top[4] = {0xf4, 0x8f, 0xbf, 0xbf},
                             cont[2] = {0xc3, 0x28}, cont3[3] = {0xe2, 0x82, 0x28}, cut[2] = {0xe2, 0x82},
                             euro[3] = {0xe2, 0x82, 0xac}, f5[4] = {0xf5, 0x80, 0x80, 0x80};
        t1_with(&r, 0, NULL, 0, 3, over4, 4); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 3, min4, 4);  CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        t1_with(&r, 0, NULL, 0, 3, above, 4); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 3, top, 4);   CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        t1_with(&r, 0, NULL, 0, 3, f5, 4);    CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 5, cont, 2);  CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 5, cont3, 3); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        t1_with(&r, 0, NULL, 0, 5, euro, 3);  CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
        t1_with(&r, 0, NULL, 0, 5, cut, 2);   CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_UTF8);
        /* Cut short with a continuation byte right after the value: the next
         * record's type 129 (one byte, 0x81). Read one byte too far, the
         * sequence would look complete and the refusal would be the type's. */
        {
            rec_t q;
            q.n = 0;
            add(&q, 2, outer + 2, 32);
            add(&q, 3, cut, 2);
            add(&q, 129, cut, 0);
            CHECK(q.b[q.n - 2] == 0x81);
            CHECK(dec(&q, &ANY) == GZ_TERMS_E_UTF8);
        }
    }
    /* A BigSize cut short at the very end of an exactly-sized buffer
     * (review B, B7): as a length after a skipped odd type, and as a type. */
    {
        uint8_t *b = malloc(n + 3);
        if (!b) abort();
        memcpy(b, outer, n);
        b[n] = 0x3f; b[n + 1] = 0xfd; b[n + 2] = 0x01;    /* type 63, length fd 01 .. */
        CHECK(gz_terms_decode_outer(b, n + 3, &ANY, &o) == GZ_TERMS_E_TRUNCATED);
        b[n] = 0xfd; b[n + 1] = 0x01;                      /* a type fd 01 .. */
        CHECK(gz_terms_decode_outer(b, n + 2, &ANY, &o) == GZ_TERMS_E_TRUNCATED);
        b[n] = 0xfe; b[n + 1] = 0x01; b[n + 2] = 0x00;     /* fe and 2 of its 4 bytes */
        CHECK(gz_terms_decode_outer(b, n + 3, &ANY, &o) == GZ_TERMS_E_TRUNCATED);
        free(b);
    }
    /* Each required type missing in turn. */
    {
        static const uint8_t REQ[] = {2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 64, 66, 68};
        size_t k;
        for (k = 0; k < sizeof REQ; k++) {
            rec_t m;
            size_t i = 0;
            m.n = 0;
            while (i < n) {
                uint8_t t = outer[i], l = outer[i + 1];
                if (t != REQ[k]) add(&m, t, outer + i + 2, l);
                i += 2 + (size_t)l;
            }
            CHECK(dec(&m, &ANY) == GZ_TERMS_E_MISSING);
        }
    }
    /* BigSize minimality at each width's edge: 0xfc in three bytes, 0xffff
     * in five, 0xffffffff in nine are refused; 0xfd in three is the shortest. */
    {
        static const char *NONMIN[3] = {"fd00fc", "fe0000ffff", "ff00000000ffffffff"};
        size_t k;
        for (k = 0; k < 3; k++) {
            uint8_t tail[16];
            size_t tl = unhex(NONMIN[k], tail, sizeof tail);
            memcpy(r.b, outer, n);
            memcpy(r.b + n, tail, tl);
            r.b[n + tl] = 0;     /* length 0 */
            r.n = n + tl + 1;
            CHECK(dec(&r, &ANY) == GZ_TERMS_E_NOT_MINIMAL);
        }
        memset(v, 'd', 64);
        {
            uint8_t desc[300];
            memset(desc, 'd', sizeof desc);
            t1_with(&r, 0, NULL, 0, 5, desc, 253);   /* length fd00fd: minimal */
            CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
            t1_with(&r, 0, NULL, 0, 5, desc, 280);
            CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
            t1_with(&r, 0, NULL, 0, 5, desc, 281);
            CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);
            t1_with(&r, 0, NULL, 0, 5, desc, 0);
            CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);
        }
    }
    /* Test 4: a current record missing an adjustable type, or carrying one the outer lacks. */
    {
        rec_t cr;
        uint8_t d8[8] = {0};
        CHECK(gz_terms_decode_outer(outer, n, &SLICE1, &o) == GZ_TERMS_OK);
        cr.n = 0;
        add(&cr, 2, dig, 32); u32be(v, 1); add(&cr, 4, v, 4); add(&cr, 64, d8, 8); add(&cr, 66, d8, 8);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_ADJ_SET);
        u64be(d8, 100); add(&cr, 68, d8, 8); add(&cr, 69, d8, 8);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_ADJ_SET);
        /* version 0; a type other than 2 and 4 below 64, odd or even */
        cr.n = 0;
        add(&cr, 2, dig, 32); u32be(v, 0); add(&cr, 4, v, 4);
        u64be(d8, 0); add(&cr, 64, d8, 8); add(&cr, 66, d8, 8); u64be(d8, 100); add(&cr, 68, d8, 8);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_VERSION);
        cr.n = 0;
        add(&cr, 2, dig, 32); u32be(v, 1); add(&cr, 4, v, 4); add(&cr, 5, v, 1);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_TYPE_NOT_ALLOWED);
        cr.n = 0;
        add(&cr, 2, dig, 32); u32be(v, 1); add(&cr, 4, v, 4); add(&cr, 6, v, 1);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_UNKNOWN_EVEN);
        cr.n = 0;
        add(&cr, 2, dig, 32);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_MISSING);
        /* A value at its range's lower edge, and one below (proportional fee 100..2,500). */
        cr.n = 0;
        add(&cr, 2, dig, 32); u32be(v, 1); add(&cr, 4, v, 4);
        u64be(d8, 0); add(&cr, 64, d8, 8); add(&cr, 66, d8, 8); u64be(d8, 100); add(&cr, 68, d8, 8);
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_OK);
        cr.b[cr.n - 1] = 99;
        CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_ADJ_VALUE);
        /* The outer digest one byte short and one long. */
        {
            uint8_t d33[33];
            memcpy(d33, dig, 32); d33[32] = 0;
            cr.n = 0; add(&cr, 2, d33, 33); u32be(v, 1); add(&cr, 4, v, 4);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_E_LENGTH);
            cr.n = 0; add(&cr, 2, d33, 31); u32be(v, 1); add(&cr, 4, v, 4);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_E_LENGTH);
            cr.n = 0; add(&cr, 2, d33, 32); add(&cr, 4, v, 3);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_E_LENGTH);
            /* the version in 5 bytes (review B, B7): read as 4, one record would have two encodings */
            u32be(v, 1); v[4] = 0;
            cr.n = 0; add(&cr, 2, d33, 32); add(&cr, 4, v, 5);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_E_LENGTH);
            cr.n = 0; add(&cr, 2, d33, 32); add(&cr, 4, v, 4);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_OK && c.version == 1);
            cr.n = 0; add(&cr, 2, d33, 32); add(&cr, 4, v, 4); add(&cr, 64, d8, 7);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_E_LENGTH);
        }
        /* In a current record too: an unknown even adjustable type, type 128. */
        cr.n = 0;
        add(&cr, 2, dig, 32); u32be(v, 1); add(&cr, 4, v, 4);
        u64be(d8, 0); add(&cr, 64, d8, 8); add(&cr, 66, d8, 8); u64be(d8, 100); add(&cr, 68, d8, 8);
        {
            size_t base = cr.n;
            add(&cr, 70, d8, 8);
            CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_UNKNOWN_EVEN);
            CHECK(gz_terms_decode_current(cr.b, cr.n, NULL, &c) == GZ_TERMS_E_UNKNOWN_EVEN);
            cr.n = base;
            add(&cr, 128, d8, 8);
            CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_RESERVED_TYPE);
            cr.n = base;
            add(&cr, 129, d8, 8);
            CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_E_RESERVED_TYPE);
            cr.n = base;
            CHECK(gz_terms_decode_current(cr.b, cr.n, &o, &c) == GZ_TERMS_OK);
        }
    }
}

static void test_bounds(void)
{
    rec_t r;
    uint8_t v[16];
    /* Test 5: every bound at its edge (accepted) and one past it (refused). */
    bound_u16(10, 16, 1001, GZ_TERMS_E_TARGET);     /* the 1,000 edge: test_target_edge */
    bound_u16(10, 3, 2, GZ_TERMS_E_TARGET);
    bound_u16(12, 8, 9, GZ_TERMS_E_MINIMUM);        /* minimum > target */
    bound_u16(12, 3, 2, GZ_TERMS_E_MINIMUM);
    bound_u32(18, 1000, 999, GZ_TERMS_E_READY_WINDOW);
    bound_u32(18, 600000, 600001, GZ_TERMS_E_READY_WINDOW);
    bound_u32(22, 60000, 59999, GZ_TERMS_E_STEP_TIMEOUT);
    bound_u32(20, 60000, 59999, GZ_TERMS_E_SIGNING_BUDGET);   /* budget below the step timeout */
    bound_u32(20, 86400000, 86400001, GZ_TERMS_E_SIGNING_BUDGET);
    bound_u32(26, 1, 0, GZ_TERMS_E_LIFETIME);
    bound_u32(26, 52560, 52561, GZ_TERMS_E_LIFETIME);
    bound_u32(28, 1, 0, GZ_TERMS_E_WINDDOWN);
    bound_u32(28, 52560, 52561, GZ_TERMS_E_WINDDOWN);
    /* channel_sat's floor, 546: T1 cannot be funded there at its rate (8 members need 685,
     * test_fundable), so the bound is checked on a lobby of 3. */
    bound_u64(30, 685, 545, GZ_TERMS_E_CHANNEL);
    {
        gz_terms_outer_t t3, d3;
        uint8_t b3[GZ_TERMS_OUTER_MAX];
        size_t n3;
        t1_terms(&t3);
        t3.minimum = 3; t3.target = 3; t3.channel_sat = 546;
        n3 = gz_terms_encode_outer(&t3, b3, sizeof b3);
        CHECK(gz_terms_decode_outer(b3, n3, &SLICE1, &d3) == GZ_TERMS_OK);
        t3.channel_sat = 545;
        n3 = gz_terms_encode_outer(&t3, b3, sizeof b3);
        CHECK(gz_terms_decode_outer(b3, n3, &SLICE1, &d3) == GZ_TERMS_E_CHANNEL);
    }
    {   /* channel_sat's ceiling passes its bound; T1's tree then exceeds the money supply. */
        rec_t r2; uint8_t b8[8];
        u64be(b8, 2100000000000001ull); t1_with(&r2, 30, b8, 8, 0, NULL, 0); CHECK(dec(&r2, &SLICE1) == GZ_TERMS_E_CHANNEL);
        u64be(b8, 2100000000000000ull); t1_with(&r2, 30, b8, 8, 0, NULL, 0); CHECK(dec(&r2, &SLICE1) == GZ_TERMS_E_UNFUNDABLE);
    }
    bound_u32(32, 1, 0, GZ_TERMS_E_FEERATE);
    {   /* the fee rate's ceiling passes its bound, and T1's tree can still be funded at it
         * (each transaction pays for its own size, and R(root) carries every fee). */
        rec_t r2; uint8_t b4[4];
        u32be(b4, 1000001); t1_with(&r2, 32, b4, 4, 0, NULL, 0); CHECK(dec(&r2, &SLICE1) == GZ_TERMS_E_FEERATE);
        u32be(b4, 1000000); t1_with(&r2, 32, b4, 4, 0, NULL, 0); CHECK(dec(&r2, &SLICE1) == GZ_TERMS_OK);
    }
    /* Step timeout above 600,000 (with the budget raised to keep it valid). */
    {
        uint8_t b[4];
        u32be(b, 600001);
        t1_with(&r, 22, b, 4, 0, NULL, 0);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_STEP_TIMEOUT);
    }
    /* Target 1,000 needs a shape reaching 1,000; with T1's table it is refused
     * for the shape, not the bound. */
    {
        uint8_t b[2];
        u16be(b, 17);
        t1_with(&r, 10, b, 2, 0, NULL, 0);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_SHAPE_TARGET);
        u16be(b, 16);
        t1_with(&r, 10, b, 2, 0, NULL, 0);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_OK);
    }
    /* Profile 1..4, Slice 1 only 2; shortfall 0..1, Slice 1 only 0; switches. */
    v[0] = 0; t1_with(&r, 8, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_E_PROFILE);
    v[0] = 5; t1_with(&r, 8, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_E_PROFILE);
    v[0] = 4; t1_with(&r, 8, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_OK);
    CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_SLICE1);
    v[0] = 2; v[1] = 0;
    v[0] = 1; t1_with(&r, 16, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_OK);
    CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_SLICE1);
    v[0] = 2; t1_with(&r, 16, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_E_SHORTFALL);
    v[0] = 7; t1_with(&r, 34, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_OK);
    CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_SLICE1);
    v[0] = 8; t1_with(&r, 34, v, 1, 0, NULL, 0); CHECK(dec(&r, &ANY) == GZ_TERMS_E_SWITCHES);
    /* Ranges: min > max; above their ceilings; at them. */
    bound_range(64, 5, 4, GZ_TERMS_E_RANGE);
    bound_range(64, 4, 4, GZ_TERMS_OK);
    bound_range(64, 0, 2100000000000000ull, GZ_TERMS_OK);
    bound_range(64, 0, 2100000000000001ull, GZ_TERMS_E_RANGE);
    bound_range(66, 0, 4294967295ull, GZ_TERMS_OK);
    bound_range(66, 0, 4294967296ull, GZ_TERMS_E_RANGE);
    bound_range(68, 0, 4294967295ull, GZ_TERMS_OK);
    bound_range(68, 0, 4294967296ull, GZ_TERMS_E_RANGE);
    /* A host key prefix other than 2 or 3. */
    {
        uint8_t k[33];
        test_pub("host", k);
        k[0] = 4;
        t1_with(&r, 4, k, 33, 0, NULL, 0);
        CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_HOST_KEY);
    }
}

static void test_shapes(void)
{
    gz_terms_outer_t t;
    gz_tree_params_t p;
    uint8_t depths[16];
    static const uint8_t L4[1] = {4}, L43[2] = {4, 3};
    uint32_t n;
    /* T1's table, and section 4.1's bounds one past each edge. */
    CHECK(shapes("0004000300100104 03") == GZ_TERMS_OK);
    CHECK(shapes("0004000300040104 03") == GZ_TERMS_E_SHAPE_MAX_MEMBERS);   /* not increasing */
    CHECK(shapes("0002000300100104 03") == GZ_TERMS_E_SHAPE_MAX_MEMBERS);   /* 2 < 3 */
    CHECK(shapes("0003000300100104 03") == GZ_TERMS_E_SHAPE_SPLIT);          /* 4 members under width 4 */
    CHECK(shapes("000300030004000300100104 03") == GZ_TERMS_OK);             /* 3 itself as an entry */
    CHECK(shapes("000400030007010403") == GZ_TERMS_E_SHAPE_TARGET);           /* last 7 < target 8 */
    CHECK(shapes("000400030008010403") == GZ_TERMS_OK);                       /* last 8 = target */
    CHECK(shapes("000f000303e8010f03") == GZ_TERMS_OK);                       /* 1,000, width 15 */
    CHECK(shapes("000f000303e9010f03") == GZ_TERMS_E_SHAPE_MAX_MEMBERS);      /* 1,001 */
    CHECK(shapes("0004000300100110 03") == GZ_TERMS_E_SHAPE_WIDTH);           /* width 16 */
    CHECK(shapes("0004000300100103 03") == GZ_TERMS_E_SHAPE_WIDTH);           /* width 3 */
    CHECK(shapes("0004000200100104 03") == GZ_TERMS_E_SHAPE_LEAF_KIND);       /* leaf kind 2 */
    CHECK(shapes("0004000400100104 03") == GZ_TERMS_E_SHAPE_LEAF_KIND);       /* leaf kind 4 */
    CHECK(shapes("03e8060404040404 0403") == GZ_TERMS_E_SHAPE_SPLIT);         /* 6 interior: valid size, bad split */
    CHECK(shapes("03e8070404040404 040403") == GZ_TERMS_E_SHAPE_N_INTERIOR);  /* 7 interior */
    /* ... refused by the parse itself, before any shape check (the parse alone takes 6) */
    {
        rec_t r;
        uint8_t v[16];
        static gz_terms_outer_t o;
        size_t n = unhex("03e8070404040404 040403", v, sizeof v);
        t1_with(&r, 24, v, n, 0, NULL, 0);
        CHECK(gz_terms_parse_outer(r.b, r.n, &o) == GZ_TERMS_E_SHAPE_N_INTERIOR);
        n = unhex("03e8060404040404 0403", v, sizeof v);
        t1_with(&r, 24, v, n, 0, NULL, 0);
        CHECK(gz_terms_parse_outer(r.b, r.n, &o) == GZ_TERMS_OK && o.n_shapes == 1 && o.shapes[0].n_interior == 6);
    }
    CHECK(shapes("0004000300100104") == GZ_TERMS_E_SHAPE_ENCODING);           /* last entry cut */
    CHECK(shapes("00040003001001040300") == GZ_TERMS_E_SHAPE_ENCODING);       /* a stray byte */
    /* Test 18 and T7: draft 1's {4: width 4} and review 3's [4, 3] at 3 members. */
    CHECK(shapes("0004010403 00100104 03") == GZ_TERMS_E_SHAPE_SPLIT);
    /* Only the last n of an entry fails: {16: leaf only}, {17: widths 4, 4}. */
    CHECK(shapes("00040003 00100003 0011020404 03") == GZ_TERMS_E_SHAPE_SPLIT);
    CHECK(shapes("00040003 00130003 0014020404 03") == GZ_TERMS_OK);       /* 20 = 5 + 5 + 5 + 5 */
    CHECK(!gz_tree_split(L4, 1, 3, depths));
    CHECK(!gz_tree_split(L43, 2, 3, depths));
    /* T7 and test 17: for 3..16 the split gives n one-member leaves, D as stated. */
    t1_terms(&t);
    for (n = 3; n <= 16; n++) {
        uint8_t want_D = n <= 8 ? 2 : 3;
        CHECK(gz_tree_params(&t, n, &p) == GZ_TREE_P_OK);
        CHECK(p.D == want_D);
        CHECK(p.n_levels == (n <= 4 ? 1u : 2u));
        CHECK(p.tree_feerate == 100u);
        CHECK(p.max_children == (n <= 4 ? 2u : 4u));
        CHECK(p.V == (n <= 4 ? 167u : 253u));
    }
    /* Test 19: the build-server table. */
    CHECK(gz_tree_params(&t, 3, &p) == GZ_TREE_P_OK && p.funding_amount == 802811);
    CHECK(gz_tree_params(&t, 4, &p) == GZ_TREE_P_OK && p.funding_amount == 802811);
    CHECK(gz_tree_params(&t, 5, &p) == GZ_TREE_P_OK && p.funding_amount == 1605374);
    CHECK(gz_tree_params(&t, 8, &p) == GZ_TREE_P_OK && p.funding_amount == 1605374);
    CHECK(gz_tree_params(&t, 16, &p) == GZ_TREE_P_OK && p.funding_amount == 3211510);
    CHECK(gz_tree_params(&t, 2, &p) == GZ_TREE_P_COUNT);
    CHECK(gz_tree_params(&t, 17, &p) == GZ_TREE_P_NO_SHAPE);
    /* R(root) overflow: in the addition, in the multiplication, and just below. */
    {
        static const uint8_t L3[1] = {3};
        uint64_t R;
        static const uint8_t W16[2] = {16, 3}, W15[2] = {15, 3};
        uint8_t dd[40];
        CHECK(!gz_tree_requirement(L3, 1, 1, 0x8000000000000000ull, 0, &R));     /* 2 x channel */
        CHECK(!gz_tree_requirement(L3, 1, 1, 0, 0x8000000000000000ull, &R));     /* 2 x fee */
        CHECK(!gz_tree_requirement(L3, 1, 1, 0x7fffffffffffffffull, 1, &R));      /* + two fees and two anchors */
        CHECK(gz_tree_requirement(L3, 1, 1, 0x7fffffffffffffffull, 0, &R) && R == 0xfffffffffffffffeull);  /* rate 0: no fee, no anchor */
        /* Widths 16 and 3 are not widths (the anchor would be the 17th output). */
        CHECK(!gz_tree_split(W16, 2, 32, dd) && gz_tree_split(W15, 2, 32, dd));
        CHECK(!gz_tree_requirement(W16, 2, 32, 1000, 1, &R) && gz_tree_requirement(W15, 2, 32, 1000, 1, &R));
        /* The leaf's two fees and two anchors fill the last 0x1ff exactly at rate 104 (13 + 18 + 480 = 511). */
        CHECK(gz_tree_requirement(L3, 1, 1, 0x7fffffffffffff00ull, 1, &R) && R == 0xffffffffffffffe2ull);
        CHECK(gz_tree_requirement(L3, 1, 1, 0x7fffffffffffff00ull, 104, &R) && R == 0xffffffffffffffffull);
        CHECK(!gz_tree_requirement(L3, 1, 1, 0x7fffffffffffff00ull, 105, &R));
        CHECK(!gz_tree_requirement(L3, 1, 2, 0x7fffffffffffff00ull, 0, &R));
        CHECK(!gz_tree_requirement(L3, 1, 2, 0x3fffffffffffff00ull, 0xffffffffull, &R));
        CHECK(!gz_tree_requirement(L3, 1, 2, 0x3fffffffffffff00ull, 1, &R));   /* the node's fee + 240 overflows */
        CHECK(gz_tree_requirement(L3, 1, 2, 0x3ffffffffffffe00ull, 1, &R) && R == 0xfffffffffffffcb5ull);
    }
    /* X2's depths. */
    CHECK(gz_tree_params(&t, 3, &p) == GZ_TREE_P_OK && p.depth[0] == 1 && p.depth[1] == 2 && p.depth[2] == 2);
    CHECK(gz_tree_params(&t, 16, &p) == GZ_TREE_P_OK && p.depth[0] == 3 && p.depth[15] == 3);
}

static void test_versions_and_classes(void)
{
    uint8_t a[32] = {1}, b[32] = {2};
    gz_terms_outer_t t;
    gz_terms_current_t c;
    gz_terms_limits_t l;
    uint8_t dig[32];
    /* Test 10 and 11. */
    CHECK(gz_terms_version_rule(0, 0, a, 0, 1, a) == GZ_TERMS_V_ACCEPT);
    CHECK(gz_terms_version_rule(1, 2, a, 0, 1, b) == GZ_TERMS_V_IGNORE_OLDER);
    CHECK(gz_terms_version_rule(1, 2, a, 0, 2, a) == GZ_TERMS_V_DUPLICATE);
    CHECK(gz_terms_version_rule(1, 2, a, 0, 2, b) == GZ_TERMS_V_EQUIVOCATION);
    CHECK(gz_terms_version_rule(1, 2, a, 0, 3, b) == GZ_TERMS_V_ACCEPT);
    CHECK(gz_terms_version_rule(1, 2, a, 1, 3, b) == GZ_TERMS_V_FROZEN_BREACH);
    CHECK(gz_terms_version_rule(1, 2, a, 1, 2, a) == GZ_TERMS_V_DUPLICATE);
    CHECK(gz_terms_version_rule(1, 2, a, 1, 1, b) == GZ_TERMS_V_FROZEN_BREACH);
    /* T6 and test 14. */
    t1_terms(&t);
    unhex(T1_DIGEST, dig, 32);
    memset(&l, 0, sizeof l);
    l.n_max = 3;
    l.max[0].type = 64; l.max[0].max = 1000;
    l.max[1].type = 66; l.max[1].max = 1000;
    l.max[2].type = 68; l.max[2].max = 2500;
    t1_current(dig, 1, 500, 1000, 1000, &c);
    CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS_ONLY_NOW);
    t1_current(dig, 2, 1500, 1000, 1000, &c);
    CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.max[0].max = 2000;   /* the whole range: fits, whatever the host moves */
    CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    l.max[0].max = 1999;
    t1_current(dig, 1, 1999, 1000, 1000, &c);
    CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS_ONLY_NOW);
    t1_current(dig, 1, 2000, 1000, 1000, &c);
    CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    /* Fixed terms. */
    l.max[0].max = 2000;
    l.min_channel_sat = 100000; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    l.min_channel_sat = 100001; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.min_channel_sat = 0; l.max_tree_feerate = 99; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.max_tree_feerate = 100; l.profiles = 1u << 3; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.profiles = 1u << 2; l.min_members = 4; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.min_members = 3; l.min_lifetime = 145; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.min_lifetime = 144; l.max_lifetime = 143; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.max_lifetime = 144; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
}

/* Target 1,000 needs a shape table reaching 1,000. */
static void test_target_edge(void)
{
    gz_terms_outer_t t, d;
    uint8_t b[GZ_TERMS_OUTER_MAX];
    size_t n;
    t1_terms(&t);
    t.n_shapes = 1;
    t.shapes[0].max_members = 1000; t.shapes[0].n_interior = 0; t.shapes[0].leaf_kind = 3;
    t.target = 1000;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(n > 0 && gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
    t.target = 1001;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(n > 0 && gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_TARGET);
    /* The encoder refuses what it cannot write. */
    t.target = 8;
    CHECK(gz_terms_encode_outer(&t, b, 100) == 0);
    t.n_shapes = 0;
    CHECK(gz_terms_encode_outer(&t, b, sizeof b) == 0);
}

/* Every refusal's name, against its enum value. */
static void names(void)
{
    static const struct { gz_terms_err_t e; const char *n; } NAMES[] = {
        {GZ_TERMS_OK, "ok"},
        {GZ_TERMS_E_TOO_LONG, "too_long"},
        {GZ_TERMS_E_TRUNCATED, "truncated"},
        {GZ_TERMS_E_NOT_MINIMAL, "not_minimal"},
        {GZ_TERMS_E_ORDER, "order"},
        {GZ_TERMS_E_UNKNOWN_EVEN, "unknown_even"},
        {GZ_TERMS_E_RESERVED_TYPE, "reserved_type"},
        {GZ_TERMS_E_TYPE_NOT_ALLOWED, "type_not_allowed"},
        {GZ_TERMS_E_LENGTH, "length"},
        {GZ_TERMS_E_MISSING, "missing"},
        {GZ_TERMS_E_UTF8, "utf8"},
        {GZ_TERMS_E_HOST_KEY, "host_key"},
        {GZ_TERMS_E_PROFILE, "profile"},
        {GZ_TERMS_E_TARGET, "target"},
        {GZ_TERMS_E_MINIMUM, "minimum"},
        {GZ_TERMS_E_SHORTFALL, "shortfall"},
        {GZ_TERMS_E_READY_WINDOW, "ready_window"},
        {GZ_TERMS_E_SIGNING_BUDGET, "signing_budget"},
        {GZ_TERMS_E_STEP_TIMEOUT, "step_timeout"},
        {GZ_TERMS_E_LIFETIME, "lifetime"},
        {GZ_TERMS_E_WINDDOWN, "winddown"},
        {GZ_TERMS_E_CHANNEL, "channel"},
        {GZ_TERMS_E_FEERATE, "feerate"},
        {GZ_TERMS_E_SWITCHES, "switches"},
        {GZ_TERMS_E_RANGE, "range"},
        {GZ_TERMS_E_SHAPE_ENCODING, "shape_encoding"},
        {GZ_TERMS_E_SHAPE_MAX_MEMBERS, "shape_max_members"},
        {GZ_TERMS_E_SHAPE_N_INTERIOR, "shape_n_interior"},
        {GZ_TERMS_E_SHAPE_WIDTH, "shape_width"},
        {GZ_TERMS_E_SHAPE_LEAF_KIND, "shape_leaf_kind"},
        {GZ_TERMS_E_SHAPE_TARGET, "shape_target"},
        {GZ_TERMS_E_SHAPE_SPLIT, "shape_split"},
        {GZ_TERMS_E_UNFUNDABLE, "unfundable"},
        {GZ_TERMS_E_CHAIN, "chain"},
        {GZ_TERMS_E_SLICE1, "slice1"},
        {GZ_TERMS_E_VERSION, "version"},
        {GZ_TERMS_E_ADJ_SET, "adj_set"},
        {GZ_TERMS_E_ADJ_VALUE, "adj_value"},
        {GZ_TERMS_E_SCOPE, "scope"},
        {GZ_TERMS_E_PINNED_KEY, "pinned_key"},
        {GZ_TERMS_E_OUTER_SIG, "outer_sig"},
        {GZ_TERMS_E_CURRENT_SIG, "current_sig"},
        {GZ_TERMS_E_OUTER_DIGEST, "outer_digest"},
        {GZ_TERMS_E_ARGUMENT, "argument"},
        {GZ_TERMS_E_TREE_SIZE, "tree_size"},
        {GZ_TERMS_E_TREE_DESIGN, "tree_design"},
        {GZ_TERMS_E_CLAIM_DELAY, "claim_delay"},
    };
    size_t i;
    for (i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++) CHECK(strcmp(gz_terms_err_name(NAMES[i].e), NAMES[i].n) == 0);
}

/* Type 40, tree_design (SL2-B9 B9-1; terms.md 3; docs/notes/d2-open.md 2 item 1): 2 is design 2, absent is
 * INTERIM, any other value or length refused; it round-trips through the encoder and the equality. */
static void test_tree_design(void)
{
    rec_t r, plain;
    static gz_terms_outer_t o, p;
    uint8_t v[2] = {2, 0}, out[GZ_TERMS_OUTER_MAX];
    size_t n;
    t1_with(&plain, 0, NULL, 0, 0, NULL, 0);
    CHECK(gz_terms_decode_outer(plain.b, plain.n, &SLICE1, &p) == GZ_TERMS_OK && p.tree_design == 0);
    t1_with(&r, 0, NULL, 0, GZ_TT_TREE_DESIGN, v, 1);
    CHECK(gz_terms_decode_outer(r.b, r.n, &SLICE1, &o) == GZ_TERMS_OK && o.tree_design == 2);
    n = gz_terms_encode_outer(&o, out, sizeof out);
    CHECK(n == r.n && memcmp(out, r.b, n) == 0);                       /* canonical: the same bytes */
    CHECK(!gz_terms_outer_equal(&o, &p));
    p.tree_design = 2;
    CHECK(gz_terms_outer_equal(&o, &p));
    v[0] = 3; t1_with(&r, 0, NULL, 0, GZ_TT_TREE_DESIGN, v, 1); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_TREE_DESIGN);
    v[0] = 1; t1_with(&r, 0, NULL, 0, GZ_TT_TREE_DESIGN, v, 1); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_TREE_DESIGN);
    v[0] = 0; t1_with(&r, 0, NULL, 0, GZ_TT_TREE_DESIGN, v, 1); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_TREE_DESIGN);
    v[0] = 2; t1_with(&r, 0, NULL, 0, GZ_TT_TREE_DESIGN, v, 2); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);
    /* a struct never decoded: the check alone refuses another value */
    o.tree_design = 3;
    CHECK(gz_terms_check_outer(&o, &SLICE1) == GZ_TERMS_E_TREE_DESIGN);
    o.tree_design = 0;
    CHECK(gz_terms_check_outer(&o, &SLICE1) == GZ_TERMS_OK);
}

/* HH-38's rule written a second time, from terms.md 9's words and not from terms.c: `floor` the network's (0: none
 * decided), D at least it, at most 1,008 and at most the factory's life, only for design 2. */
static int cd_model(uint32_t floor, uint32_t design, uint32_t d, uint64_t life, uint64_t wind)
{
    if (design != 2) return 1;
    if (floor == 0) return 0;
    if (d < floor) return 0;
    if (d > 1008) return 0;
    return d <= life + wind;
}

/* Type 44, claim_delay (terms.md 3 and 9 "The claim delay"; D-354-9): the record, and the rule on every value a u16
 * can hold. */
static void test_claim_delay(void)
{
    static const uint32_t LIFE[][2] = {{144, 36}, {100, 36}, {107, 36}, {108, 36}, {900, 108}, {900, 107}, {4320, 432},
                                       {UINT32_MAX, UINT32_MAX}, {UINT32_MAX, 5}};
    rec_t r;
    static gz_terms_outer_t o, p;
    uint8_t v[3] = {0, 144, 0}, out[GZ_TERMS_OUTER_MAX];
    size_t n;
    CHECK(GZ_TT_CLAIM_DELAY == 44);
    /* the record: with design 2 it round-trips, after record 40 and before record 64; two bytes, never 0 */
    t1_with(&r, 0, NULL, 0, GZ_TT_TREE_DESIGN, (const uint8_t *)"\x02", 1);
    CHECK(gz_terms_decode_outer(r.b, r.n, &SLICE1, &o) == GZ_TERMS_OK && o.claim_delay == 0);   /* a saved record without it reads */
    p = o;
    for (uint32_t d = 1; d <= 65535; d += d < 1100 ? 1 : 977) {
        p.claim_delay = (uint16_t)d;
        n = gz_terms_encode_outer(&p, out, sizeof out);
        CHECK(n == r.n + 4);   /* Kills cd-not-encoded */
        CHECK(gz_terms_decode_outer(out, n, &SLICE1, &o) == GZ_TERMS_OK && o.claim_delay == d && gz_terms_outer_equal(&o, &p));
    }
    {   /* vector T9, read and written; the same terms at 145 are another lobby; D 0 in those bytes is malformed */
        uint8_t t9[GZ_TERMS_OUTER_MAX], dig[32], sig[64];
        size_t k = unhex(T9_OUTER, t9, sizeof t9), at = 0;
        CHECK(gz_terms_decode_outer(t9, k, &SLICE1, &o) == GZ_TERMS_OK && o.tree_design == 2 && o.claim_delay == 144);
        p.claim_delay = 144;
        CHECK(gz_terms_outer_equal(&o, &p) && gz_claim_delay_ok(&o));
        n = gz_terms_encode_outer(&p, out, sizeof out);
        CHECK(eqhex(out, n, T9_OUTER));
        gz_terms_outer_digest(out, n, dig);
        test_sign("host", dig, sig);
        CHECK(eqhex(dig, 32, T9_DIGEST) && eqhex(sig, 64, T9_SIG));
        p.claim_delay = 145;
        n = gz_terms_encode_outer(&p, out, sizeof out);
        gz_terms_outer_digest(out, n, dig);
        CHECK(eqhex(dig, 32, T9_145_DIGEST));
        for (size_t i = 0; i + 4 <= k; i++) if (t9[i] == 0x2c && t9[i + 1] == 2 && t9[i + 2] == 0 && t9[i + 3] == 0x90) at = i;
        CHECK(at != 0);
        if (at >= 3 && at + 4 + 18 <= k && k + 4 <= sizeof t9) {   /* rev447b L4: the record's own wire cases, on T9's bytes */
            uint8_t w[GZ_TERMS_OUTER_MAX];
            CHECK(t9[at - 3] == 0x28 && t9[at - 2] == 1 && t9[at - 1] == 2 && t9[at + 4] == 0x40 && t9[at + 5] == 0x10);
            /* twice, with the same value and with another */
            for (int other = 0; other < 2; other++) {
                memcpy(w, t9, at + 4);
                memcpy(w + at + 4, t9 + at, 4);
                w[at + 7] = (uint8_t)(w[at + 7] + other);
                memcpy(w + at + 8, t9 + at + 4, k - at - 4);
                CHECK(gz_terms_decode_outer(w, k + 4, &SLICE1, &o) == GZ_TERMS_E_ORDER);
            }
            /* before record 40 */
            memcpy(w, t9, k);
            memcpy(w + at - 3, t9 + at, 4);
            memcpy(w + at + 1, t9 + at - 3, 3);
            CHECK(gz_terms_decode_outer(w, k, &SLICE1, &o) == GZ_TERMS_E_ORDER);
            /* after record 64 */
            memcpy(w, t9, at);
            memcpy(w + at, t9 + at + 4, 18);
            memcpy(w + at + 18, t9 + at, 4);
            memcpy(w + at + 22, t9 + at + 22, k - at - 22);
            CHECK(gz_terms_decode_outer(w, k, &SLICE1, &o) == GZ_TERMS_E_ORDER);
            CHECK(gz_terms_decode_outer(t9, k, &SLICE1, &o) == GZ_TERMS_OK);   /* the bytes they were made from still read */
        } else {
            CHECK(0);
        }
        t9[at + 3] = 0;
        CHECK(gz_terms_decode_outer(t9, k, &SLICE1, &o) == GZ_TERMS_E_CLAIM_DELAY);
        CHECK(gz_terms_decode_outer(out, n, &SLICE1, &o) == GZ_TERMS_OK);
    }
    p.claim_delay = 0x0190;
    n = gz_terms_encode_outer(&p, out, sizeof out);
    {   /* its place and bytes: 2c 02 01 90, between record 40 and record 64 */
        static const uint8_t want[] = {0x28, 1, 2, 0x2c, 2, 0x01, 0x90, 0x40, 0x10};
        size_t at = 0;
        for (size_t i = 0; i + sizeof want <= n; i++) at |= memcmp(out + i, want, sizeof want) == 0 ? i : 0;
        CHECK(at != 0);
    }
    o = p;
    o.claim_delay++;
    CHECK(!gz_terms_outer_equal(&o, &p));   /* Kills cd-not-compared */
    /* without design 2 the record is refused, decoded or built; 0 and another length always */
    t1_with(&r, 0, NULL, 0, GZ_TT_CLAIM_DELAY, v, 2);
    CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_CLAIM_DELAY);   /* Kills cd-without-design2 */
    o = p;
    o.tree_design = 0;
    CHECK(gz_terms_check_outer(&o, &SLICE1) == GZ_TERMS_E_CLAIM_DELAY);
    v[1] = 0;
    t1_with(&r, 0, NULL, 0, GZ_TT_CLAIM_DELAY, v, 2);
    CHECK(gz_terms_parse_outer(r.b, r.n, &o) == GZ_TERMS_E_CLAIM_DELAY);   /* Kills cd-zero-taken */
    v[1] = 144;
    t1_with(&r, 0, NULL, 0, GZ_TT_CLAIM_DELAY, v, 1); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);
    t1_with(&r, 0, NULL, 0, GZ_TT_CLAIM_DELAY, v, 3); CHECK(dec(&r, &SLICE1) == GZ_TERMS_E_LENGTH);

    /* the rule: signet's floor 144, every other network none, so nothing of design 2 is joined there */
    CHECK(gz_claim_delay_floor(p.chain) == 144 && gz_claim_delay_floor(NULL) == 0);   /* Kills cd-floor-36, cd-floor-143 */
    for (size_t l = 0; l < sizeof LIFE / sizeof LIFE[0]; l++) {
        p.lifetime_blocks = LIFE[l][0];
        p.winddown_blocks = LIFE[l][1];
        for (uint32_t d = 0; d <= 65535; d++) {
            p.claim_delay = (uint16_t)d;
            /* Kills cd-floor-off, cd-floor-strict, cd-ceiling-off, cd-ceiling-strict, cd-cap-1009, cd-life-lifetime-only, cd-life-wraps */
            if (gz_claim_delay_ok(&p) != cd_model(144, 2, d, LIFE[l][0], LIFE[l][1])) {
                CHECK(gz_claim_delay_ok(&p) == cd_model(144, 2, d, LIFE[l][0], LIFE[l][1]));
                break;
            }
        }
    }
    p.lifetime_blocks = 144;
    p.winddown_blocks = 36;
    p.claim_delay = 143; CHECK(gz_claim_delay_bound(&p) == 144);   /* the bound told to the person: the one it broke */
    p.claim_delay = 0; CHECK(gz_claim_delay_bound(&p) == 144);
    p.claim_delay = 181; CHECK(gz_claim_delay_bound(&p) == 180);   /* Kills cd-bound-floor-always */
    p.lifetime_blocks = 5000;
    p.claim_delay = 65535; CHECK(gz_claim_delay_bound(&p) == 1008);
    p.claim_delay = 144; p.chain[0] ^= 1; CHECK(gz_claim_delay_bound(&p) == 0); p.chain[0] ^= 1;   /* no floor there. Kills cd-bound-none */
    p.claim_delay = 144;
    CHECK(gz_claim_delay_ok(&p) && !gz_claim_delay_ok(NULL));
    /* another network, one bit away or all zero: no floor, so no design-2 factory whatever it offers; an INTERIM
     * lobby has no such channel and is not concerned. Kills cd-any-network, cd-undecided-passes, cd-interim-judged */
    for (int k = 0; k < 2; k++) {
        o = p;
        if (k == 0) o.chain[31] ^= 1;
        else memset(o.chain, 0, 32);
        for (uint32_t d = 0; d <= 65535; d++) {
            o.claim_delay = (uint16_t)d;
            if (gz_claim_delay_ok(&o)) { CHECK(!gz_claim_delay_ok(&o)); break; }
        }
        CHECK(gz_claim_delay_floor(o.chain) == 0);
        o.tree_design = 0;
        o.claim_delay = 0;
        CHECK(gz_claim_delay_ok(&o));
    }
}

/* Terms no member could ever sign (review A, S3), each at its boundary. */
static void test_fundable(void)
{
    gz_terms_outer_t t, d;
    uint8_t b[GZ_TERMS_OUTER_MAX];
    size_t n;
    /* The import's minimum: 4 members at T1's rate 100, where it is
     * 14 x (13 + 240) + 4 x 1,092 = 7,910. Channel 638 (R = 7,915) passes;
     * 637 (R = 7,907) does not. */
    t1_terms(&t);
    t.minimum = 4; t.target = 4; t.channel_sat = 638;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
    t.channel_sat = 637;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    /* All of T1's member counts (3 to 8): 8 members need the most, 685. */
    t1_terms(&t);
    t.channel_sat = 685;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
    t.channel_sat = 684;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    /* Review A's probe P11: T1 with channel 546 and fee rate 1,000,000. */
    t1_terms(&t);
    t.channel_sat = 546; t.tree_feerate = 1000000;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    /* The money supply: 3 members (R = 8 channel + 2,811 at rate 100).
     * 262,499,999,999,648 gives 2,099,999,999,999,995; one more, 2,100,000,000,000,003. */
    t1_terms(&t);
    t.minimum = 3; t.target = 3;
    t.channel_sat = 262499999999648ull;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
    t.channel_sat = 262499999999649ull;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    /* Only member counts the lobby can start with count: with minimum 5, the
     * 4-member tree's minimum does not matter. */
    t1_terms(&t);
    t.channel_sat = 637; t.minimum = 5; t.target = 5;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
    t.minimum = 4;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    /* Above 64 members (review B, B7). A leaf-only table splits in two at
     * every depth, so R(65) is about twice R(64): with the largest channel
     * that keeps R(64) within the money supply, a target of 64 is fundable
     * and 65 is not. */
    {
        gz_tree_params_t p;
        uint64_t lo = 546, hi = 2100000000000000ull;
        t1_terms(&t);
        t.n_shapes = 1; t.shapes[0].max_members = 1000; t.shapes[0].n_interior = 0; t.shapes[0].leaf_kind = 3;
        t.minimum = 3; t.target = 64;
        while (lo < hi) {
            uint64_t mid = lo + (hi - lo + 1) / 2;
            t.channel_sat = mid;
            if (gz_tree_params(&t, 64, &p) == GZ_TREE_P_OK && p.funding_amount <= 2100000000000000ull) lo = mid;
            else hi = mid - 1;
        }
        t.channel_sat = lo;
        CHECK(gz_tree_params(&t, 64, &p) == GZ_TREE_P_OK && p.funding_amount <= 2100000000000000ull);
        CHECK(gz_tree_params(&t, 65, &p) != GZ_TREE_P_OK || p.funding_amount > 2100000000000000ull);
        n = gz_terms_encode_outer(&t, b, sizeof b);
        CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
        t.target = 65;
        n = gz_terms_encode_outer(&t, b, sizeof b);
        CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
        t.minimum = 64;
        n = gz_terms_encode_outer(&t, b, sizeof b);
        CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
        t.minimum = 3; t.target = 300;
        n = gz_terms_encode_outer(&t, b, sizeof b);
        CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    }
    /* A minimum above 256 leaves no member count a factory can have (review
     * B, B4); a target above 256 is fine (a round above 256 is refused at signing). */
    t1_terms(&t);
    t.n_shapes = 1; t.shapes[0].max_members = 1000; t.shapes[0].n_interior = 0; t.shapes[0].leaf_kind = 3;
    t.target = 1000; t.minimum = 256;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
    t.minimum = 257;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    t.minimum = 1000;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_E_UNFUNDABLE);
    t.minimum = 3;
    n = gz_terms_encode_outer(&t, b, sizeof b);
    CHECK(gz_terms_decode_outer(b, n, &SLICE1, &d) == GZ_TERMS_OK);
}

/* The struct-level checks the member check runs again (review B, B1). */
static void test_struct_checks(void)
{
    gz_terms_outer_t t, u;
    gz_terms_current_t c, e;
    uint8_t dig[32];
    unhex(T1_DIGEST, dig, 32);
    t1_terms(&t);
    t1_current(dig, 1, 500, 1000, 1000, &c);
    CHECK(gz_terms_check_current(&t, &c) == GZ_TERMS_OK);
    CHECK(gz_terms_check_current(NULL, &c) == GZ_TERMS_E_ARGUMENT && gz_terms_check_current(&t, NULL) == GZ_TERMS_E_ARGUMENT);
    e = c; e.version = 0; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_E_VERSION);
    e = c; e.n_values = 2; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_E_ADJ_SET);
    e = c; e.val[1].type = 65; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_E_ADJ_SET);
    e = c; e.val[1].type = 64; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_E_ADJ_SET);   /* 64 twice */
    e = c; e.val[0].value = 2001; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_E_ADJ_VALUE);
    e = c; e.val[2].value = 99; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_E_ADJ_VALUE);
    e = c; e.val[2].value = 100; CHECK(gz_terms_check_current(&t, &e) == GZ_TERMS_OK);
    u = t; u.n_adj = 37; CHECK(gz_terms_check_current(&u, &c) == GZ_TERMS_E_ADJ_SET);
    CHECK(gz_terms_check_outer(&u, &SLICE1) == GZ_TERMS_E_RANGE);
    u = t; u.n_shapes = GZ_TERMS_MAX_SHAPES + 1; CHECK(gz_terms_check_outer(&u, &SLICE1) == GZ_TERMS_E_SHAPE_ENCODING);
    /* Equality: field by field, unused bytes ignored. */
    u = t; CHECK(gz_terms_outer_equal(&t, &u));
    u.alias[5] = 'x'; u.shapes[0].interior[3] = 9; u.adj[10].min = 7; CHECK(gz_terms_outer_equal(&t, &u));
    u = t; u.deadline++; CHECK(!gz_terms_outer_equal(&t, &u));
    u = t; u.shapes[1].interior[0] = 5; CHECK(!gz_terms_outer_equal(&t, &u));
    u = t; u.adj[2].max--; CHECK(!gz_terms_outer_equal(&t, &u));
    u = t; u.host_key[32] ^= 1; CHECK(!gz_terms_outer_equal(&t, &u));
    u = t; u.n_unknown_odd = 2; CHECK(!gz_terms_outer_equal(&t, &u));
    u = t; u.alias_len = 1; CHECK(!gz_terms_outer_equal(&t, &u));
    CHECK(!gz_terms_outer_equal(&t, NULL));
    e = c; CHECK(gz_terms_current_equal(&c, &e));
    e.val[5].value = 3; CHECK(gz_terms_current_equal(&c, &e));
    e = c; e.outer_digest[0] ^= 1; CHECK(!gz_terms_current_equal(&c, &e));
    e = c; e.version = 2; CHECK(!gz_terms_current_equal(&c, &e));
    e = c; e.val[1].value++; CHECK(!gz_terms_current_equal(&c, &e));
    e = c; e.n_values = 2; CHECK(!gz_terms_current_equal(&c, &e));
}

/* exit.md 5.10 and terms.md 9 (S3; register row 193; DESIGN-2-BUILD.md TM-2
 * to TM-4, piece F1): the worst-case exit cost, and the member's floor on R
 * and limit on that cost in the comparison. The figures are the specs'
 * (exit.md 5.10's T1-4 table; EXIT-FEES 1.2's "No pin" and "worst pin"
 * columns; exit.md 5.9's prepaid column), not recomputed here. */
static void test_exit_cost_conditions(void)
{
    gz_terms_outer_t t;
    gz_terms_current_t c;
    gz_terms_limits_t l;
    gz_exit_cost_t e;
    uint8_t dig[32];
    /* Each step at R = 100 and r = 10,000 sat/kvB: EXIT-FEES 1.2. */
    CHECK(gz_exit_step_cost(100, 10000, 124, 0) == 2337 && gz_exit_step_cost(100, 10000, 124, 1) == 11337);
    CHECK(gz_exit_step_cost(100, 10000, 167, 0) == 2763 && gz_exit_step_cost(100, 10000, 167, 1) == 11763);
    CHECK(gz_exit_step_cost(100, 10000, 253, 0) == 3614 && gz_exit_step_cost(100, 10000, 253, 1) == 12614);
    CHECK(gz_exit_step_cost(100, 10000, 769, 0) == 8723 && gz_exit_step_cost(100, 10000, 769, 1) == 17723);
    CHECK(gz_exit_step_cost(100, 2000, 124, 1) == 2345 && gz_exit_step_cost(100, 20000, 253, 1) == 25144);
    /* A step whose own rate covers r: no bump, so no pin, and nothing below zero. */
    CHECK(gz_exit_step_cost(100000, 10000, 167, 1) == gz_exit_step_cost(100000, 10000, 167, 0));
    CHECK(gz_exit_step_cost(100000, 10000, 167, 0) == 0);
    /* T1-4 (d = 2): C_E 5,100 (23,100 pinned), C_leave 10,626 (46,626), prepaid 64. */
    t1_terms(&t);
    t.minimum = 4; t.target = 4;
    CHECK(gz_exit_cost(&t, 10000, &e));
    CHECK(e.at_end_date_sat == 5100 && e.at_end_date_pinned_sat == 23100);
    CHECK(e.leave_alone_sat == 10626 && e.leave_alone_pinned_sat == 46626);
    CHECK(e.depth == 2 && e.host_prepaid_sat == 64 && e.capacity_sat == 100000 && e.exit_fee_rate == 100);
    CHECK(e.planning_feerate == 10000 && gz_exit_cost_worst(&e) == 10626);
    CHECK(gz_exit_cost(&t, 0, &e) && e.planning_feerate == 10000 && e.leave_alone_sat == 10626);   /* the default r */
    /* T1 (3 to 8 members): the costliest path is 8 members' (a four-output
     * root, 3,614 at r): 11,477 (47,477 pinned), prepaid 73 (exit.md 5.9). */
    t1_terms(&t);
    CHECK(gz_exit_cost(&t, 10000, &e) && e.leave_alone_sat == 3614 + 2763 + 2337 + 2763);
    CHECK(e.leave_alone_pinned_sat == 12614 + 11763 + 11337 + 11763 && e.host_prepaid_sat == 73 && e.depth == 2);
    CHECK(e.at_end_date_sat == 5100);                   /* C_E does not depend on the depth */
    /* T1-16 (d = 3): 878 vB, prepaid 90 (exit.md 5.9). */
    t.minimum = 16; t.target = 16;
    CHECK(gz_exit_cost(&t, 10000, &e) && e.depth == 3 && e.host_prepaid_sat == 90);
    CHECK(e.leave_alone_sat == 3614 + 2763 + 2763 + 2337 + 2763);
    /* No tree for any count; R or r out of bounds: no figure (0, zeroed). */
    t.n_shapes = 1;                                     /* only up to 4 members: no tree for 16 */
    CHECK(!gz_exit_cost(&t, 10000, &e) && e.leave_alone_sat == 0);
    t1_terms(&t); t.tree_feerate = 0; CHECK(!gz_exit_cost(&t, 10000, &e));
    t1_terms(&t); CHECK(!gz_exit_cost(&t, GZ_EXIT_PLANNING_MAX + 1, &e) && gz_exit_cost(&t, GZ_EXIT_PLANNING_MAX, &e));
    CHECK(!gz_exit_cost(NULL, 10000, &e) && !gz_exit_cost(&t, 10000, NULL));
    /* The member counts run from the minimum up, not the target alone: with
     * trees only up to 4 members, terms of 3 to 16 still give a figure (3 and 4 members). */
    t1_terms(&t); t.target = 16; t.n_shapes = 1;
    CHECK(gz_exit_cost(&t, 10000, &e) && e.leave_alone_sat == 10626 && e.depth == 2);
    /* No figure to compare: the worst is the largest, so a limit refuses it. */
    CHECK(gz_exit_cost_worst(NULL) == UINT64_MAX);
    /* The worst of the two, whichever is larger: gz_exit_cost gives a C_leave at least
     * C_E (the leaf path holds both of its transactions), so a figure set by hand. */
    memset(&e, 0, sizeof e);
    e.at_end_date_sat = 2; e.leave_alone_sat = 1; CHECK(gz_exit_cost_worst(&e) == 2);
    e.at_end_date_sat = 1; e.leave_alone_sat = 2; CHECK(gz_exit_cost_worst(&e) == 2);

    /* The comparison. T1-4's terms and current values that fit. */
    t1_terms(&t);
    t.minimum = 4; t.target = 4;
    unhex(T1_DIGEST, dig, 32);
    t1_current(dig, 1, 500, 1000, 1000, &c);
    memset(&l, 0, sizeof l);
    CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    /* The floor on R: one above R refused, at R accepted; never below 100
     * once a floor is set (terms.md 9: max(100, min_tree_feerate)). */
    {   /* the join rule's minimum R: per network, none for one without a decided value (terms.md 9) */
        uint8_t other[32];
        memcpy(other, gz_terms_signet(), 32);
        /* Kills jr-min-99, jr-min-101. */
        CHECK(gz_join_min_rate(other) == 100 && GZ_JOIN_MIN_RATE_SIGNET == 100);
        /* Kills jr-off (and jr-min-99 again). */
        CHECK(!gz_join_rate_ok(other, 0) && !gz_join_rate_ok(other, 1) && !gz_join_rate_ok(other, 99));
        /* Kills jr-strict (and jr-min-101 again). */
        CHECK(gz_join_rate_ok(other, 100) && gz_join_rate_ok(other, 101) && gz_join_rate_ok(other, UINT32_MAX));
        /* Kills jr-cut-32. */
        CHECK(gz_join_rate_ok(other, 1ull << 32) && gz_join_rate_ok(other, UINT64_MAX));   /* not cut to 32 bits */
        /* Kills jr-no-chain, jr-undecided-passes. */
        CHECK(gz_join_min_rate(NULL) == 0 && !gz_join_rate_ok(NULL, 100));
        other[31] ^= 1;
        /* Kills jr-any-network (and jr-undecided-passes again). */
        CHECK(gz_join_min_rate(other) == 0 && !gz_join_rate_ok(other, 0) && !gz_join_rate_ok(other, 1000000));
        memset(other, 0, sizeof other);
        CHECK(gz_join_min_rate(other) == 0 && !gz_join_rate_ok(other, UINT64_MAX));
    }
    l.min_tree_feerate = 101; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.min_tree_feerate = 100; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    t.tree_feerate = 99;
    l.min_tree_feerate = 1; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    /* Switched off (no floor): the member would join at 99 sat/kvB, below the relay floor. */
    l.min_tree_feerate = 0; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    t.tree_feerate = 100;
    /* max_exit_cost: max(C_E, C_leave) = 10,626 at r = 10,000; at the limit
     * fits, one sat below does not. The pinned 46,626 is shown, not compared. */
    l.max_exit_cost = 10626; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    l.max_exit_cost = 10625; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    /* At the member's own r = 5 sat/vB: C_leave 1,373 + 1,373 + 1,162 + 1,373 = 5,281, C_E 2,535. */
    CHECK(gz_exit_cost(&t, 5000, &e) && e.leave_alone_sat == 5281 && e.at_end_date_sat == 2535);
    l.max_exit_cost = 5281; l.planning_feerate = 5000; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    l.max_exit_cost = 5280; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.planning_feerate = 0;
    /* Switched off (no limit): a member whose limit is 8,000 would join a
     * lobby whose exit can cost it 10,626 sat at its planning rate. */
    l.max_exit_cost = 8000; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.max_exit_cost = 0; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
    /* Fail closed: terms with no tree for which a cost can be computed do not fit a limit. */
    l.max_exit_cost = 1000000; t.n_shapes = 0; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_DOES_NOT_FIT);
    l.max_exit_cost = 0; CHECK(gz_terms_classify(&t, &c, &l) == GZ_TERMS_FITS);
}

/* OD-16 (b), 2026-12-13: the exit-cost display (terms.md 4.2a "The display",
 * test 37; exit.md 5.10; channel.md 6.4). Display only: no fit, no reserve.
 * The figures are the specs' (terms.md 4.2a's C_leaf 0 / 2,337 / 11,737;
 * SPARE-LIQUIDITY.md 7's leaving alone 137 / 15,306 / 78,186; exit.md 5.10's
 * 11,680 and 11,337 pins), and for C_factory an independent model of the
 * builder and the payouts (funding 804,835 for T1-4, as test_close's VCL1). */
static void test_exit_cost_display(void)
{
    gz_terms_outer_t t;
    gz_tree_t *tree = malloc(sizeof *tree);
    gz_payouts_t *ps = malloc(sizeof *ps);
    gz_exit_cost_rate_t x[4];
    uint64_t rates[4] = {1000, 10000, 50000, 0};
    uint32_t used = 99;
    CHECK(tree && ps);
    if (!tree || !ps) { free(tree); free(ps); return; }
    /* The pieces. C_leaf is the channel payout's bump; 0 where the anchor-only child reaches r
     * (about 1.34 sat/vB on 124 vB: 1,338 sat/kvB reaches, 1,339 does not). */
    CHECK(gz_exit_cost_leaf(100, 1000) == 0 && gz_exit_cost_leaf(100, 10000) == 2337 && gz_exit_cost_leaf(100, 50000) == 11737);
    CHECK(gz_exit_cost_leaf(100, 1338) == 0 && gz_exit_cost_leaf(100, 1339) == 302);
    CHECK(gz_exit_cost_bump(100, 10000, 167) == 2763 && gz_exit_cost_bump(100, 10000, 253) == 3614);
    CHECK(gz_exit_cost_bump(100, 1000, 253) == 338 && gz_exit_cost_bump(100, 1000, 167) == 0);
    /* The worst pin beside C_leaf: the host's pinned leaf transaction, 11,680 at 10 sat/vB, above a
     * stranger's P2A pin (11,337); at 1 sat/vB the stranger's (1,221); none where R reaches r. */
    CHECK(gz_exit_cost_leaf_pinned(100, 10000) == 11680 && gz_exit_step_cost(100, 10000, 124, 1) == 11337);
    CHECK(gz_exit_cost_leaf_pinned(100, 50000) == 58360 && gz_exit_cost_leaf_pinned(100, 1000) == 1221);
    CHECK(gz_exit_cost_leaf_pinned(100000, 10000) == 0);
    /* channel.md 6.4: C_commit(r, 0) + C_sweep(r): 3,310 + 1,370 at 10 sat/vB; 0 + 137 at 1. */
    CHECK(gz_exit_cost_commitment(100, 10000) == 3310 + 1370 && gz_exit_cost_commitment(100, 1000) == 137);
    CHECK(gz_exit_cost_commitment(100, 50000) == 17950 + 6850);

    /* T1-4 at 1, 10 and 50 sat/vB and the default r. */
    t1_terms(&t);
    t.minimum = 4; t.target = 4;
    CHECK(gz_exit_cost_rates(&t, 0, rates, 4, tree, ps, x, &used) && used == 4);
    CHECK(x[0].feerate == 1000 && x[0].leaf_sat == 0 && x[0].factory_sat == 0 && x[0].leave_now_sat == 137);
    CHECK(x[1].leaf_sat == 2337 && x[1].leaf_pinned_sat == 11680 && x[1].factory_sat == 2337 && x[1].leave_now_sat == 15306);
    CHECK(x[2].leaf_sat == 11737 && x[2].factory_sat == 11737 && x[2].leave_now_sat == 78186);
    CHECK(x[3].feerate == 10000 && x[3].leaf_sat == 2337);            /* 0: the default planning rate */
    /* exit.md 5.10's worst pin on leaving alone (rev276a M2): every tree step pinned (46,626 at 10 sat/vB,
     * as gz_exit_cost's leave_alone_pinned_sat) plus the commitment and sweep: 51,306; 5,138 and 256,426
     * at 1 and 50 sat/vB. Never below the unpinned figure. */
    CHECK(x[1].leave_now_pinned_sat == 46626 + 3310 + 1370 && x[0].leave_now_pinned_sat == 5138);
    CHECK(x[2].leave_now_pinned_sat == 256426);
    /* The fixed rates: a function, not an exported table (rev276a M1). */
    CHECK(gz_exit_cost_fixed_rate(0) == 1000 && gz_exit_cost_fixed_rate(1) == 10000 && gz_exit_cost_fixed_rate(2) == 50000);
    CHECK(gz_exit_cost_fixed_rate(GZ_EXIT_COST_FIXED_RATES) == 0);
    /* The fake backend's "now" at 2 sat/vB (ports/api/fake): 457, pin 2,345, leaving 2,730, pinned 10,282. */
    {
        uint64_t two = 2000;
        gz_exit_cost_rate_t y;
        CHECK(gz_exit_cost_rates(&t, 0, &two, 1, tree, ps, &y, &used) && y.leaf_sat == 457 && y.leaf_pinned_sat == 2345);
        CHECK(y.factory_sat == 457 && y.leave_now_sat == 2730 && y.leave_now_pinned_sat == 10282);
    }
    /* The receiving room without the opt-in reserve and with it (channel_sat - C_leaf). */
    CHECK(x[1].room_sat == 100000 && x[1].room_with_reserve_sat == 97663);
    CHECK(x[0].room_sat == 100000 && x[0].room_with_reserve_sat == 100000);
    /* The tree really is the one the member signs: T1-4's funding and its payouts' amounts. */
    CHECK(tree->n_members == 4 && tree->node[0].spent_amount == 804835);
    CHECK(gz_payout_amount(ps, &ps->p[0], 1) == 201142 && gz_payout_amount(ps, &ps->p[0], 0) == 201143);

    /* A shared state above the member's own leaf: 23 members ([4, 3]) with 10,000-sat channels at
     * 50 sat/vB. The distribution transaction (1,070 vB) pays each member only about 15,400 above
     * its channel, so a member that pushes it alone is 43,556 short: C_factory, shown, while
     * C_leaf (the reserve's figure) stays 11,737. At 10 sat/vB both are 2,337. */
    t1_terms(&t);
    t.n_shapes = 1;
    t.shapes[0].max_members = 23; t.shapes[0].n_interior = 1; t.shapes[0].interior[0] = 4; t.shapes[0].leaf_kind = 3;
    t.minimum = 23; t.target = 23; t.channel_sat = 10000;
    CHECK(gz_exit_cost_rates(&t, 0, rates, 3, tree, ps, x, &used) && used == 23);
    CHECK(tree->node[0].spent_amount == 679974);
    CHECK(x[2].leaf_sat == 11737 && x[2].factory_sat == 43556 && x[1].factory_sat == 2337 && x[0].factory_sat == 0);
    /* a reserve above the channel leaves no room, never a wrapped figure */
    CHECK(x[2].room_with_reserve_sat == 0 && x[1].room_with_reserve_sat == 7663 && x[2].room_sat == 10000);
    /* The same terms with 100,000-sat channels: the surplus covers every shared bump. */
    t.channel_sat = 100000;
    CHECK(gz_exit_cost_rates(&t, 0, rates, 3, tree, ps, x, &used) && used == 23 && tree->node[0].spent_amount == 6439974);
    CHECK(x[2].factory_sat == 11737 && x[1].factory_sat == 2337);
    /* The target (8 members, shape [4, 3]) by default; a live factory's own count when given. */
    t1_terms(&t);
    CHECK(gz_exit_cost_rates(&t, 0, rates + 1, 1, tree, ps, x, &used) && used == 8 && tree->node[0].spent_amount == 1609422);
    CHECK(gz_exit_cost_rates(&t, 4, rates + 1, 1, tree, ps, x, &used) && used == 4 && tree->node[0].spent_amount == 804835);

    /* No figure (zeroed) without a tree, with R or r out of bounds, or missing buffers. */
    t1_terms(&t);
    t.n_shapes = 0;
    CHECK(!gz_exit_cost_rates(&t, 0, rates, 3, tree, ps, x, &used) && used == 0 && x[1].leaf_sat == 0 && x[1].room_sat == 0);
    t1_terms(&t); t.tree_feerate = 0; CHECK(!gz_exit_cost_rates(&t, 0, rates, 3, tree, ps, x, &used));
    t1_terms(&t);
    rates[3] = GZ_EXIT_PLANNING_MAX + 1;
    CHECK(!gz_exit_cost_rates(&t, 0, rates, 4, tree, ps, x, &used));
    CHECK(!gz_exit_cost_rates(&t, 0, rates, 3, NULL, ps, x, &used) && !gz_exit_cost_rates(&t, 0, rates, 3, tree, NULL, x, &used));
    CHECK(!gz_exit_cost_rates(NULL, 0, rates, 3, tree, ps, x, &used));
    free(tree);
    free(ps);
}

/* Terms of `n` members, one shape with the interior levels `lv`, T1's rate and 100,000-sat channels. */
static void solo_c_terms(gz_terms_outer_t *t, uint32_t n, const uint8_t *lv, size_t nlv)
{
    t1_terms(t);
    t->minimum = n; t->target = n; t->n_shapes = 1;
    t->shapes[0].max_members = (uint16_t)n; t->shapes[0].n_interior = (uint8_t)nlv; t->shapes[0].leaf_kind = 3;
    for (size_t i = 0; i < nlv; i++) t->shapes[0].interior[i] = lv[i];
}

/* Solo tree, piece 5 (SOLO-TREE.md 6 solo-5; exit.md 5.10a): the exit-cost
 * display for a solo factory. The figures are section SOLO-C of
 * tools/spec-vectors.py (exit.md 5.10a's table, T1 at R = 0.1 sat/vB), at
 * 1, 10, 50 and 200 sat/vB:
 *   C_E = C_leaf, the channel payout's bump    0 / 2,337 / 11,737 / 46,987
 *   the whole tree path (T1-4: two steps)      0 / 5,526 / 27,766 / 111,166
 *   C_leave with the commitment and sweep      137 / 10,206 / 52,566 / 211,416
 *   C_factory, 4 members                       0 / 3,235 / 17,795 / 72,395
 *   C_factory, 23 members ([4, 3])             613 / 11,242 / 58,482 / 235,632
 *   C_factory, 64 members ([4, 4, 3])          2,202 / 28,698 / 146,458 / 588,058
 * Leaf-pair factories keep 5.10's figures (test_exit_cost_display above). */
static void test_exit_cost_solo(void)
{
    static const uint64_t rates[4] = {1000, 10000, 50000, 200000};
    static const uint64_t want_ce[4] = {0, 2337, 11737, 46987}, want_path[4] = {0, 5526, 27766, 111166};
    static const uint64_t want_leave[4] = {137, 10206, 52566, 211416};
    static const struct { uint32_t n; uint8_t lv[2]; size_t nlv; uint64_t cf[4]; } want_cf[3] = {
        {4, {0, 0}, 0, {0, 3235, 17795, 72395}},
        {23, {4, 0}, 1, {613, 11242, 58482, 235632}},
        {64, {4, 4}, 2, {2202, 28698, 146458, 588058}},
    };
    gz_terms_outer_t t;
    gz_tree_t *tree = malloc(sizeof *tree);
    gz_payouts_t *ps = malloc(sizeof *ps);
    gz_exit_cost_rate_t x[4];
    gz_exit_cost_t e, p;
    uint32_t used = 99;
    size_t i, k;
    CHECK(tree && ps);
    if (!tree || !ps) { free(tree); free(ps); return; }

    /* gz_exit_cost (exit.md 5.10a): C_E is the channel payout's bump alone; the tree path is the d
     * tree transactions, two fewer steps than the leaf pair's (no leaf kickoff, no leaf transaction). */
    solo_c_terms(&t, 4, NULL, 0);
    for (i = 0; i < 4; i++) {
        CHECK(gz_exit_cost_form(&t, rates[i], GZ_TREE_LEAF_FORM_SOLO, &e));
        CHECK(e.at_end_date_sat == want_ce[i] && e.leave_alone_sat == want_path[i]);
        CHECK(e.planning_feerate == rates[i] && e.capacity_sat == 100000 && e.exit_fee_rate == 100);
        CHECK(e.depth == 2);                                   /* T1-4: root N and N.0, the leaf pair's d (5.10a: d steps, not d + 2) */
        CHECK(e.host_prepaid_sat == 17 + 17);                  /* two 167-vB tree transactions at 0.1 sat/vB */
        CHECK(gz_exit_cost_worst(&e) == (want_ce[i] > want_path[i] ? want_ce[i] : want_path[i]));
        /* the leaf pair's, unchanged and equal to gz_exit_cost's */
        CHECK(gz_exit_cost_form(&t, rates[i], GZ_TREE_LEAF_FORM_PAIR, &p) && gz_exit_cost(&t, rates[i], &e));
        CHECK(memcmp(&p, &e, sizeof e) == 0);
    }
    CHECK(gz_exit_cost(&t, 10000, &p) && p.at_end_date_sat == 2763 + 2337 && p.leave_alone_sat == 10626);
    /* and 5.10's steps keep no anchor-only exemption: 3 x 261 + 222 at 1 sat/vB (5.10a's solo path is 0 there) */
    CHECK(gz_exit_cost(&t, 1000, &p) && p.leave_alone_sat == 3 * 261 + 222 && p.at_end_date_sat == 261 + 222);
    /* the pins beside them (exit.md 5.10's worst pin, D-solo5-2, D-solo5-5): at the channel output the
     * host's commitment competes for the payout (exit.md 6.4a step 3). Its worst case is V_cm(8), the
     * commitment with every payment output 7.5 allows (197 + 43 x 8 = 541 vB), held just below r with
     * TRUC's 1,000-vB child; the channel payout and its own 111-vB child replace that package at the
     * 1 sat/vB incremental relay fee, less the payout's 13 sat prepaid at R:
     * 15,409 + 235 - 13 = 15,631 at 10 sat/vB (11,337 for a stranger's P2A pin alone; 12,191 against
     * V_cm(0)). Each 167-vB tree step keeps its P2A pin (11,763). */
    CHECK(gz_exit_cost_form(&t, 10000, GZ_TREE_LEAF_FORM_SOLO, &e));
    CHECK(e.at_end_date_pinned_sat == 15631 && e.leave_alone_pinned_sat == 2 * 11763);
    {
        static const uint64_t want_cp[4] = {1762, 15631, 77271, 308421};
        for (i = 0; i < 4; i++) {
            uint64_t cp = gz_exit_cost_channel_pinned(100, rates[i]);
            CHECK(cp == want_cp[i]);
            CHECK(cp >= gz_exit_cost_leaf(100, rates[i]));                  /* never below the unpinned C_E */
            CHECK(cp >= gz_exit_step_cost(100, rates[i], 124, 1));          /* nor below the stranger's P2A pin */
            CHECK(cp >= gz_exit_cost_leaf_pinned(100, rates[i]));           /* nor below the leaf pair's own worst pin */
            CHECK(gz_exit_cost_form(&t, rates[i], GZ_TREE_LEAF_FORM_SOLO, &e) && e.at_end_date_pinned_sat == cp);
        }
        /* the commitment with no payment output would give less: the figure is V_cm(8)'s */
        CHECK(gz_exit_cost_channel_pinned(100, 10000) > 12191);
        /* the payout's own rate reaching r does not help (rev341a RM1): the host's commitment is a
         * conflicting spend of the channel output, valid in the same block (nSequence 1 on both,
         * channel.md 4.1), and the payout's package must pay the competing package's whole fee plus
         * the incremental fee, whatever its own rate. Only a stranger's P2A pin needs R < r.
         *   R = 100 sat/vB, r = 10:  15,409 + 235 - 12,400 = 3,244 (C_E 0)
         *   R = r = 12 sat/vB:       18,491 + 235 - 1,488 = 17,238 (C_E 1,332) */
        CHECK(gz_exit_cost_channel_pinned(100000, 10000) == 3244);
        CHECK(gz_exit_cost_channel_pinned(12000, 12000) == 17238 && gz_exit_cost_leaf(12000, 12000) == 1332);
        /* no jump at 0.104 / 0.105 sat/vB, where 13 sat over 124 vB stops reaching r:
         * 160 - 1 + 235 - 13 = 382, then 162 - 1 + 235 - 13 = 383 */
        CHECK(gz_exit_cost_channel_pinned(100, 104) == 382 && gz_exit_cost_channel_pinned(100, 105) == 383);
        /* R = r at each column: 1,651 / 14,404 / 71,084 / 283,634, never C_E (0 / 1,110 / 5,550 / 22,200) */
        {
            static const uint64_t want_rr[4] = {1651, 14404, 71084, 283634}, want_ce_rr[4] = {0, 1110, 5550, 22200};
            for (i = 0; i < 4; i++) {
                CHECK(gz_exit_cost_channel_pinned(rates[i], rates[i]) == want_rr[i]);
                CHECK(gz_exit_cost_leaf(rates[i], rates[i]) == want_ce_rr[i]);
            }
        }
        /* the property, at R in {r / 100, r, 10 r}: never below C_E, the P2A pin, or the host's
         * package worked out here independently: ceil(r * 1,541 / 1000) - 1 + 235 - ceil(R * 124 / 1000) */
        for (i = 0; i < 4; i++) {
            uint64_t Rs[3] = {rates[i] / 100, rates[i], rates[i] * 10}, R, pin, host, f1;
            for (k = 0; k < 3; k++) {
                R = Rs[k] ? Rs[k] : 1;
                pin = gz_exit_cost_channel_pinned(R, rates[i]);
                host = (rates[i] * 1541 + 999) / 1000 - 1 + 235;
                f1 = (R * 124 + 999) / 1000;
                host = host > f1 ? host - f1 : 0;
                CHECK(pin >= gz_exit_cost_leaf(R, rates[i]) && pin >= gz_exit_step_cost(R, rates[i], 124, 1));
                CHECK(pin >= host && pin > 0);
            }
        }
    }
    /* where R reaches r a stranger's P2A pin is gone, but the host's commitment still competes at the
     * channel output (3,244 at R = 100, r = 10 sat/vB); the tree steps' P2A pins are gone too */
    t.tree_feerate = 100000;
    CHECK(gz_exit_cost_form(&t, 10000, GZ_TREE_LEAF_FORM_SOLO, &e) && e.at_end_date_pinned_sat == 3244 && e.leave_alone_pinned_sat == 0);
    CHECK(e.at_end_date_sat == 0);
    /* the counts are the solo tree's own (gz_tree_params_solo): with T1's shapes for 3 to 5 members
     * the deepest path is 5 members' ([4, PS]), C_leave 6,377 at 10 sat/vB; with channels of 6e14 sat
     * the solo tree funds 3 members (about 1.8e15) but not 4 or 5 (above GZ_TREE_CAPACITY_MAX), so
     * only 3 members' path counts (5,526), while the leaf pair's figures stay its own (11,477) */
    t1_terms(&t);
    t.minimum = 3; t.target = 5;
    {
        uint64_t ten = 10000;
        CHECK(gz_exit_cost_form(&t, 10000, GZ_TREE_LEAF_FORM_SOLO, &e) && e.leave_alone_sat == 6377);
        CHECK(gz_exit_cost_rates_form(&t, 0, &ten, 1, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == 5);
        CHECK(x[0].leave_now_sat == 6377 + 3310 + 1370);
        t.channel_sat = 600000000000000ull;
        CHECK(gz_exit_cost_form(&t, 10000, GZ_TREE_LEAF_FORM_SOLO, &e) && e.leave_alone_sat == 5526);
        CHECK(e.capacity_sat == t.channel_sat && e.at_end_date_sat == 2337);
        CHECK(gz_exit_cost_rates_form(&t, 0, &ten, 1, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == 3);
        CHECK(x[0].leave_now_sat == 5526 + 3310 + 1370);
        CHECK(gz_exit_cost(&t, 10000, &p) && p.leave_alone_sat == 11477);
    }
    /* no figure for an unknown form, as for no tree */
    solo_c_terms(&t, 4, NULL, 0);
    CHECK(!gz_exit_cost_form(&t, 10000, 2, &e) && e.at_end_date_sat == 0 && e.leave_alone_sat == 0);
    CHECK(!gz_exit_cost_form(NULL, 10000, GZ_TREE_LEAF_FORM_SOLO, &e) && !gz_exit_cost_form(&t, 10000, GZ_TREE_LEAF_FORM_SOLO, NULL));

    /* gz_exit_cost_rates (#276's display): C_leaf = C_E, C_leave with the commitment and sweep,
     * C_factory over every stop of the solo tree the builder makes (exit.md 5.10a). */
    CHECK(gz_exit_cost_rates_form(&t, 0, rates, 4, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == 4);
    CHECK(tree->leaf_form == GZ_TREE_LEAF_FORM_SOLO && tree->n_nodes == 3);   /* SOLO-X: N, N.0, N.1 */
    CHECK(tree->node[0].spent_amount == 401783);                               /* SOLO-A: T1-4's funding */
    for (i = 0; i < 4; i++) {
        CHECK(x[i].feerate == rates[i] && x[i].leaf_sat == want_ce[i] && x[i].leave_now_sat == want_leave[i]);
        CHECK(x[i].factory_sat == want_cf[0].cf[i]);
        CHECK(x[i].room_sat == 100000 && x[i].room_with_reserve_sat == 100000 - want_ce[i]);  /* the reserve stays C_leaf */
        CHECK(x[i].leave_now_sat == want_path[i] + gz_exit_cost_commitment(100, rates[i]));
    }
    /* the pins: the host's commitment at the channel output (D-solo5-5), and every tree step pinned */
    CHECK(x[1].leaf_pinned_sat == 15631 && x[1].leave_now_pinned_sat == 2 * 11763 + 3310 + 1370);
    CHECK(x[0].leaf_pinned_sat == 1762 && x[2].leaf_pinned_sat == 77271 && x[3].leaf_pinned_sat == 308421);
    for (i = 0; i < 4; i++) {
        CHECK(x[i].leaf_pinned_sat >= x[i].leaf_sat && x[i].leave_now_pinned_sat >= x[i].leave_now_sat);
        CHECK(x[i].leaf_pinned_sat == gz_exit_cost_channel_pinned(100, rates[i]));
    }
    /* where R reaches r: no P2A pin on the tree steps, but the host's commitment still competes */
    t.tree_feerate = 100000;
    CHECK(gz_exit_cost_rates_form(&t, 0, rates + 1, 1, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used));
    CHECK(x[0].leaf_sat == 0 && x[0].leaf_pinned_sat == 3244 && x[0].leave_now_pinned_sat == x[0].leave_now_sat);

    /* Beyond T1-4 (rev341a re-check 1): 4, 23 and 64 members with R at 1, 10 and 50 sat/vB, at
     * every column. The pinned end-date figure is the channel output's, the same for every shape,
     * and never below C_E or the host's commitment package, whether R is below r or reaches it. */
    for (k = 0; k < 3; k++) {
        static const uint64_t Rs[3] = {1000, 10000, 50000};
        size_t j;
        for (j = 0; j < 3; j++) {
            solo_c_terms(&t, want_cf[k].n, want_cf[k].lv, want_cf[k].nlv);
            t.tree_feerate = Rs[j];
            CHECK(gz_exit_cost_rates_form(&t, 0, rates, 4, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == want_cf[k].n);
            for (i = 0; i < 4; i++) {
                CHECK(x[i].leaf_pinned_sat == gz_exit_cost_channel_pinned(Rs[j], rates[i]));
                CHECK(x[i].leaf_pinned_sat >= x[i].leaf_sat && x[i].leave_now_pinned_sat >= x[i].leave_now_sat);
                CHECK(gz_exit_cost_form(&t, rates[i], GZ_TREE_LEAF_FORM_SOLO, &e));
                CHECK(e.at_end_date_pinned_sat == x[i].leaf_pinned_sat && e.at_end_date_pinned_sat >= e.at_end_date_sat);
            }
        }
        /* R = r = 10 sat/vB: 14,404 against C_E's 1,110 */
        t.tree_feerate = 10000;
        CHECK(gz_exit_cost_rates_form(&t, 0, rates + 1, 1, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used));
        CHECK(x[0].leaf_sat == 1110 && x[0].leaf_pinned_sat == 14404);
    }

    /* C_factory at 4, 23 and 64 members */
    for (k = 0; k < 3; k++) {
        solo_c_terms(&t, want_cf[k].n, want_cf[k].lv, want_cf[k].nlv);
        CHECK(gz_exit_cost_rates_form(&t, 0, rates, 4, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == want_cf[k].n);
        for (i = 0; i < 4; i++) {
            CHECK(x[i].factory_sat == want_cf[k].cf[i]);
            CHECK(x[i].leaf_sat == want_ce[i]);              /* C_leaf does not depend on the count */
        }
        /* the leaf pair's figures for the same terms are 5.10's, not 5.10a's */
        CHECK(gz_exit_cost_rates_form(&t, 0, rates, 4, GZ_TREE_LEAF_FORM_PAIR, tree, ps, x, &used) && used == want_cf[k].n);
        CHECK(tree->leaf_form == GZ_TREE_LEAF_FORM_PAIR);
    }
    /* the leaf pair through the _form call is test_exit_cost_display's: 23 members with 100,000-sat
     * channels, 2,337 at 10 sat/vB (the display's leaf-pair tree is rule 0's; 5.10a's leaf-pair
     * column is rule 1's, unchanged by this piece) */
    solo_c_terms(&t, 23, want_cf[1].lv, 1);
    CHECK(gz_exit_cost_rates_form(&t, 0, rates + 1, 1, GZ_TREE_LEAF_FORM_PAIR, tree, ps, x, &used) && x[0].factory_sat == 2337);
    CHECK(tree->node[0].spent_amount == 6439974);
    solo_c_terms(&t, 4, NULL, 0);
    CHECK(gz_exit_cost_rates_form(&t, 0, rates + 1, 1, GZ_TREE_LEAF_FORM_PAIR, tree, ps, x, &used) && x[0].factory_sat == 2337);
    CHECK(x[0].leave_now_sat == 15306 && x[0].leaf_pinned_sat == 11680);
    /* the old call is the leaf pair's */
    {
        gz_exit_cost_rate_t y;
        CHECK(gz_exit_cost_rates(&t, 0, rates + 1, 1, tree, ps, &y, &used) && memcmp(&x[0], &y, sizeof y) == 0);
    }
    /* T1's own terms (target 8): the largest solo count that builds, as for the leaf pair */
    t1_terms(&t);
    CHECK(gz_exit_cost_rates_form(&t, 0, rates + 1, 1, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == 8);
    CHECK(gz_exit_cost_rates_form(&t, 4, rates + 1, 1, GZ_TREE_LEAF_FORM_SOLO, tree, ps, x, &used) && used == 4);
    CHECK(x[0].factory_sat == 3235 && tree->node[0].spent_amount == 401783);
    /* no figure (zeroed) for an unknown form */
    CHECK(!gz_exit_cost_rates_form(&t, 4, rates + 1, 1, 2, tree, ps, x, &used) && used == 0 && x[0].leaf_sat == 0);
    free(tree);
    free(ps);
}

int main(void)
{
    test_fundable();
    test_struct_checks();
    test_sha256();
    test_target_edge();
    test_vectors();
    test_receive();
    test_encoding_rules();
    test_bounds();
    test_shapes();
    test_versions_and_classes();
    test_exit_cost_conditions();
    test_exit_cost_display();
    test_exit_cost_solo();
    names();
    test_tree_design();
    test_claim_delay();
    return check_done();
}

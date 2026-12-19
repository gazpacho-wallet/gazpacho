/* SL2-C4b, the BOLT 4 onion (core/onion): BOLT 4's test vector, built byte
 * for byte and peeled hop by hop with each node's key; RFC 4231's HMAC
 * vectors; ChaCha20 against OpenSSL's; tampering refused with its error;
 * the hop payload under BOLT 1's rules. Each rule of
 * gazpacho/onion_rules.h switched off in a build of its own shows what it
 * stops. Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/onion.h"
#include "gazpacho/onion_rules.h"
#include "../check.h"
#include "bolt04_vector.h"

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <secp256k1.h>
#include <secp256k1_ecdh.h>
#include <stdlib.h>
#include <string.h>

/* the stack probe's deliberate reads (probe_defined) */
#if defined(__has_include)
#if __has_include(<valgrind/memcheck.h>)
#include <valgrind/memcheck.h>
#define ONION_TEST_MEMCHECK 1
#endif
#endif
#ifndef ONION_TEST_MEMCHECK
#define ONION_TEST_MEMCHECK 0
#endif
#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/msan_interface.h>
#define ONION_TEST_MSAN 1
#endif
#endif
#ifndef ONION_TEST_MSAN
#define ONION_TEST_MSAN 0
#endif

static secp256k1_context *ctx;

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

/* ---- the ECDH port, as the signer would answer it: one key per slot ---- */

typedef struct {
    uint8_t key[GZ_ONION_MAX_HOPS][32];
    int calls;
} keys_t;

static int test_ecdh(void *c, uint32_t ch, const uint8_t point[33], uint8_t ss[32])
{
    keys_t *k = c;
    secp256k1_pubkey pk;
    k->calls++;
    if (ch >= GZ_ONION_MAX_HOPS || !secp256k1_ec_pubkey_parse(ctx, &pk, point, 33)) return 1;
    return secp256k1_ecdh(ctx, ss, &pk, k->key[ch], NULL, NULL) ? 0 : 1;
}

/* ---- ChaCha20 against OpenSSL's ---- */

static void chacha(void)
{
    static const size_t lens[] = {0, 1, 63, 64, 65, 1300, 2600};
    uint8_t key[32], nonce[12], a[2600], b[2600], iv[16];
    size_t t, i;
    for (t = 0; t < sizeof lens / sizeof lens[0]; t++) {
        uint32_t counter = (uint32_t)(t * 7);
        EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
        int ol = 0;
        for (i = 0; i < 32; i++) key[i] = (uint8_t)(i * 13 + t);
        for (i = 0; i < 12; i++) nonce[i] = (uint8_t)(i * 7 + t);
        for (i = 0; i < sizeof a; i++) a[i] = b[i] = (uint8_t)(i ^ t);
        gz_onion_chacha20(key, counter, nonce, a, lens[t]);
        iv[0] = (uint8_t)counter;
        iv[1] = (uint8_t)(counter >> 8);
        iv[2] = (uint8_t)(counter >> 16);
        iv[3] = (uint8_t)(counter >> 24);
        memcpy(iv + 4, nonce, 12);
        CHECK(c && EVP_EncryptInit_ex(c, EVP_chacha20(), NULL, key, iv) == 1);
        if (lens[t]) CHECK(EVP_EncryptUpdate(c, b, &ol, b, (int)lens[t]) == 1 && (size_t)ol == lens[t]);
        CHECK(memcmp(a, b, sizeof a) == 0);
        EVP_CIPHER_CTX_free(c);
    }
}

/* ---- HMAC-SHA256: RFC 4231 cases 1, 2, 6, 7, and against OpenSSL ---- */

static void hmac(void)
{
    static const struct {
        const char *key_hex;
        size_t key_rep;   /* a key of key_rep times its one byte */
        const char *data;
        const char *mac;
    } v[] = {
        {"0b", 20, "Hi There", "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"},
        {"4a656665", 0, "what do ya want for nothing?", "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"},
        {"aa", 131, "Test Using Larger Than Block-Size Key - Hash Key First",
         "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"},
        {"aa", 131,
         "This is a test using a larger than block-size key and a larger than block-size data. The key needs to be "
         "hashed before being used by the HMAC algorithm.",
         "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2"},
    };
    size_t t;
    for (t = 0; t < sizeof v / sizeof v[0]; t++) {
        uint8_t key[256], want[32], got[32], ossl[32];
        size_t kl, dl = strlen(v[t].data), cut;
        unsigned ol = 0;
        if (v[t].key_rep) {
            uint8_t one = 0;
            unhex(v[t].key_hex, &one, 1);
            memset(key, one, v[t].key_rep);
            kl = v[t].key_rep;
        } else {
            kl = unhex(v[t].key_hex, key, sizeof key);
        }
        unhex(v[t].mac, want, 32);
        gz_onion_hmac(key, kl, (const uint8_t *)v[t].data, dl, NULL, 0, got);
        CHECK(memcmp(got, want, 32) == 0);
        /* the two-part form: every split gives the same */
        for (cut = 0; cut <= dl; cut += 7) {
            gz_onion_hmac(key, kl, (const uint8_t *)v[t].data, cut, (const uint8_t *)v[t].data + cut, dl - cut, got);
            CHECK(memcmp(got, want, 32) == 0);
        }
        CHECK(HMAC(EVP_sha256(), key, (int)kl, (const uint8_t *)v[t].data, dl, ossl, &ol) && ol == 32);
        CHECK(memcmp(ossl, want, 32) == 0);
    }
}

/* ---- BOLT 4's vector ---- */

typedef struct {
    uint8_t pub[V_HOPS][33];
    uint8_t framed[V_HOPS][1300];
    size_t framed_len[V_HOPS];
    gz_onion_hop_t hop[V_HOPS];
    uint8_t sk[32], ad[32], onion[GZ_ONION_LEN];
    keys_t keys;
} vec_t;

static vec_t V;

static void load(void)
{
    const char *pubs[V_HOPS] = {V_HOP0_PUBKEY, V_HOP1_PUBKEY, V_HOP2_PUBKEY, V_HOP3_PUBKEY, V_HOP4_PUBKEY};
    const char *pls[V_HOPS] = {V_HOP0_PAYLOAD, V_HOP1_PAYLOAD, V_HOP2_PAYLOAD, V_HOP3_PAYLOAD, V_HOP4_PAYLOAD};
    const char *keys[V_HOPS] = {V_HOP0_KEY, V_HOP1_KEY, V_HOP2_KEY, V_HOP3_KEY, V_HOP4_KEY};
    size_t i;
    memset(&V, 0, sizeof V);
    unhex(V_SESSION_KEY, V.sk, 32);
    unhex(V_ASSOCIATED_DATA, V.ad, 32);
    CHECK(unhex(V_ONION, V.onion, sizeof V.onion) == GZ_ONION_LEN);
    for (i = 0; i < V_HOPS; i++) {
        secp256k1_pubkey pk;
        uint8_t derived[33];
        size_t pl = 33, hdr;
        unhex(pubs[i], V.pub[i], 33);
        V.framed_len[i] = unhex(pls[i], V.framed[i], sizeof V.framed[i]);
        unhex(keys[i], V.keys.key[i], 32);
        /* the decode keys are the hops' node keys */
        CHECK(secp256k1_ec_pubkey_create(ctx, &pk, V.keys.key[i]));
        secp256k1_ec_pubkey_serialize(ctx, derived, &pl, &pk, SECP256K1_EC_COMPRESSED);
        CHECK(memcmp(derived, V.pub[i], 33) == 0);
        /* the vector's payloads carry their BigSize length: strip it */
        hdr = V.framed[i][0] == 0xfd ? 3u : 1u;
        memcpy(V.hop[i].pubkey, V.pub[i], 33);
        V.hop[i].payload = V.framed[i] + hdr;
        V.hop[i].len = V.framed_len[i] - hdr;
    }
    /* the vector's comment says the third payload is 275 bytes long; it is
     * the fifth, 272 bytes and its 3-byte length (the comment is stale) */
    CHECK(V.framed_len[4] == 275 && V.hop[4].len == 272);
}

static void vector(void)
{
    uint8_t out[GZ_ONION_LEN], cur[GZ_ONION_LEN];
    gz_onion_ecdh_t port = {&V.keys, test_ecdh};
    gz_onion_peeled_t pk;
    size_t i;
    load();
    CHECK(gz_onion_build(ctx, V.sk, V.hop, V_HOPS, V.ad, 32, out) == GZ_ONION_OK);
#if GZ_ONION_RULE_OFF == 2 /* AD */
    CHECK(memcmp(out, V.onion, GZ_ONION_LEN) != 0);   /* off: not BOLT 4's packet */
#else
    CHECK(memcmp(out, V.onion, GZ_ONION_LEN) == 0);   /* byte for byte */
#endif
    /* peeled by each hop with its key: its payload, and the next packet */
    memcpy(cur, out, GZ_ONION_LEN);
    for (i = 0; i < V_HOPS; i++) {
        CHECK(gz_onion_peel(ctx, &port, (uint32_t)i, cur, V.ad, 32, &pk) == GZ_ONION_OK);
        CHECK(pk.len == V.hop[i].len && memcmp(pk.payload, V.hop[i].payload, pk.len) == 0);
        CHECK(pk.final == (i == V_HOPS - 1));
        memcpy(cur, pk.next, GZ_ONION_LEN);
    }
#if GZ_ONION_RULE_OFF != 1 /* HMAC */
    /* a hop's key for another position: the HMAC fails */
    CHECK(gz_onion_peel(ctx, &port, 1, out, V.ad, 32, &pk) == GZ_ONION_E_HMAC);
#endif
}

/* ---- tampering (rules 1 and 2) ---- */

static void tamper(void)
{
    uint8_t bad[GZ_ONION_LEN], other_ad[32], built[GZ_ONION_LEN];
    gz_onion_ecdh_t port = {&V.keys, test_ecdh};
    gz_onion_peeled_t pk;
    gz_onion_err_t r;
    load();
    CHECK(gz_onion_build(ctx, V.sk, V.hop, V_HOPS, V.ad, 32, built) == GZ_ONION_OK);
    CHECK(gz_onion_peel(ctx, &port, 0, built, V.ad, 32, &pk) == GZ_ONION_OK);
    memcpy(bad, built, GZ_ONION_LEN);
    bad[0] = 1;
    CHECK(gz_onion_peel(ctx, &port, 0, bad, V.ad, 32, &pk) == GZ_ONION_E_VERSION);
    memcpy(bad, built, GZ_ONION_LEN);
    bad[1] = 0x05;   /* not a compressed point */
    CHECK(gz_onion_peel(ctx, &port, 0, bad, V.ad, 32, &pk) == GZ_ONION_E_KEY);
    /* a bit of hop 0's amt_to_forward flipped in transit (byte 4 of
     * hop_payloads: 12 02 02 3a 98, the amount's low byte) */
    memcpy(bad, built, GZ_ONION_LEN);
    bad[34 + 4] ^= 0x01;
    r = gz_onion_peel(ctx, &port, 0, bad, V.ad, 32, &pk);
#if GZ_ONION_RULE_OFF == 1 /* HMAC */
    /* off: read as genuine, with the amount the attacker chose */
    CHECK(r == GZ_ONION_OK && pk.payload[3] == (0x98 ^ 0x01));
#else
    CHECK(r == GZ_ONION_E_HMAC && pk.len == 0);
#endif
    memcpy(bad, built, GZ_ONION_LEN);
    bad[GZ_ONION_LEN - 1] ^= 0x80;   /* the HMAC itself */
    r = gz_onion_peel(ctx, &port, 0, bad, V.ad, 32, &pk);
#if GZ_ONION_RULE_OFF == 1 /* HMAC */
    CHECK(r == GZ_ONION_OK);
#else
    CHECK(r == GZ_ONION_E_HMAC);
#endif
    /* the same onion under another payment hash */
    memcpy(other_ad, V.ad, 32);
    other_ad[31] ^= 1;
    r = gz_onion_peel(ctx, &port, 0, built, other_ad, 32, &pk);
#if GZ_ONION_RULE_OFF == 2 /* AD */ || GZ_ONION_RULE_OFF == 1 /* HMAC */
    /* off: an onion taken from one payment verifies under any other */
    CHECK(r == GZ_ONION_OK && pk.len == V.hop[0].len);
#else
    CHECK(r == GZ_ONION_E_HMAC);
#endif
    /* the ECDH port failing */
    {
        keys_t none;
        gz_onion_ecdh_t dead = {&none, test_ecdh};
        memset(&none, 0, sizeof none);
        CHECK(gz_onion_peel(ctx, &dead, GZ_ONION_MAX_HOPS, built, V.ad, 32, &pk) == GZ_ONION_E_ECDH);
    }
}

/* ---- the final hop is the one whose next HMAC is zero (rule 3) ---- */

static void final_by_hmac(void)
{
    /* the payer lies: a relay's payload with payment_data in it */
    static const uint8_t relay_lie[] = {0x02, 0x02, 0x3a, 0x98, 0x04, 0x02, 0x05, 0xdc,
                                        0x08, 0x21, 1,    2,    3,    4,    5,    6,
                                        7,    8,    9,    10,   11,   12,   13,   14,
                                        15,   16,   17,   18,   19,   20,   21,   22,
                                        23,   24,   25,   26,   27,   28,   29,   30,
                                        31,   32,   0x10};
    gz_onion_hop_t hops[2];
    uint8_t out[GZ_ONION_LEN];
    gz_onion_ecdh_t port = {&V.keys, test_ecdh};
    gz_onion_peeled_t pk;
    load();
    hops[0] = V.hop[0];
    hops[0].payload = relay_lie;
    hops[0].len = sizeof relay_lie;
    hops[1] = V.hop[4];
    CHECK(gz_onion_build(ctx, V.sk, hops, 2, V.ad, 32, out) == GZ_ONION_OK);
    CHECK(gz_onion_peel(ctx, &port, 0, out, V.ad, 32, &pk) == GZ_ONION_OK);
#if GZ_ONION_RULE_OFF == 3 /* FINAL */
    /* off: the relay is told it is the destination, and keeps no next packet */
    CHECK(pk.final == 1);
#else
    CHECK(pk.final == 0);
    {
        gz_onion_peeled_t p2;
        CHECK(gz_onion_peel(ctx, &port, 4, pk.next, V.ad, 32, &p2) == GZ_ONION_OK && p2.final == 1);
        CHECK(p2.len == V.hop[4].len && memcmp(p2.payload, V.hop[4].payload, p2.len) == 0);
    }
#endif
}

/* ---- the hop payload ---- */

static gz_onion_err_t rd(const char *hex, int final, gz_onion_payload_t *p)
{
    uint8_t b[400];
    size_t n = unhex(hex, b, sizeof b);
    return gz_onion_payload_read(b, n, final, p);
}

static void payload(void)
{
    gz_onion_payload_t p, q;
    uint8_t b[GZ_ONION_PAYLOAD_MAX];
    size_t n, i;
    load();
    /* the vector's relay payload: read, and written back byte for byte */
    CHECK(gz_onion_payload_read(V.hop[0].payload, V.hop[0].len, 0, &p) == GZ_ONION_OK);
    CHECK(p.amt_msat == 15000 && p.cltv == 1500 && p.has_scid && p.scid == 1 && !p.has_payment_data);
    CHECK(gz_onion_payload_write(&p, b, &n) == GZ_ONION_OK && n == V.hop[0].len && memcmp(b, V.hop[0].payload, n) == 0);
    /* hop 1: an unknown odd record (513) after the known ones is skipped */
    CHECK(gz_onion_payload_read(V.hop[1].payload, V.hop[1].len, 0, &p) == GZ_ONION_OK);
    CHECK(p.amt_msat == 14000 && p.cltv == 1400 && p.scid == 2);
    /* the final hop: payment_data with a two-byte total, then record 301 */
    CHECK(gz_onion_payload_read(V.hop[4].payload, V.hop[4].len, 1, &p) == GZ_ONION_OK);
    CHECK(p.amt_msat == 10000 && p.cltv == 1000 && p.has_payment_data && p.total_msat == 10000 && !p.has_scid);
    CHECK(p.secret[0] == 0x24 && p.secret[31] == 0x04);
    /* a final payload as a relay's: no short_channel_id */
    CHECK(gz_onion_payload_read(V.hop[4].payload, V.hop[4].len, 0, &q) == GZ_ONION_E_PAYLOAD);
    /* write: minimal, round trip */
    memset(&p, 0, sizeof p);
    p.amt_msat = 0;
    p.cltv = 0x01000000u;
    p.has_payment_data = 1;
    for (i = 0; i < 32; i++) p.secret[i] = (uint8_t)i;
    p.total_msat = 255;
    CHECK(gz_onion_payload_write(&p, b, &n) == GZ_ONION_OK);
    CHECK(n == 2 + 2 + 4 + 2 + 33 && b[0] == 2 && b[1] == 0 && b[2] == 4 && b[3] == 4 && b[8] == 8 && b[9] == 33);
    CHECK(gz_onion_payload_read(b, n, 1, &q) == GZ_ONION_OK && memcmp(&p, &q, sizeof p) == 0);
    p.has_scid = 1;
    CHECK(gz_onion_payload_write(&p, b, &n) == GZ_ONION_E_ARG);   /* both 6 and 8 */
    /* BOLT 1 */
    CHECK(rd("0203003a98040205dc06080000000000000001", 0, &p) == GZ_ONION_E_PAYLOAD);   /* tu64 not minimal */
    CHECK(rd("0202003a040205dc06080000000000000001", 0, &p) == GZ_ONION_E_PAYLOAD);     /* tu64 leading zero */
    CHECK(rd("020900000000000000003a040205dc0608" "0000000000000001", 0, &p) == GZ_ONION_E_PAYLOAD);   /* 9 bytes */
    CHECK(rd("0202" "3a98" "0405" "00000005dc" "06080000000000000001", 0, &p) == GZ_ONION_E_PAYLOAD); /* tu32 > 4 */
    CHECK(rd("040205dc02023a9806080000000000000001", 0, &p) == GZ_ONION_E_PAYLOAD);   /* out of order */
    CHECK(rd("02023a9802023a98040205dc06080000000000000001", 0, &p) == GZ_ONION_E_PAYLOAD);   /* twice */
    CHECK(rd("02023a98040205dc060700000000000001", 0, &p) == GZ_ONION_E_PAYLOAD);   /* scid of 7 bytes */
    CHECK(rd("02023a98040205dc0608000000000000", 0, &p) == GZ_ONION_E_PAYLOAD);     /* truncated */
    CHECK(rd("fd0002023a98040205dc", 1, &p) == GZ_ONION_E_PAYLOAD);   /* BigSize type not minimal */
    CHECK(rd("040205dc", 1, &p) == GZ_ONION_E_PAYLOAD);             /* no amount */
    CHECK(rd("02023a98", 1, &p) == GZ_ONION_E_PAYLOAD);             /* no expiry */
    CHECK(rd("02023a98040205dc", 0, &p) == GZ_ONION_E_PAYLOAD);     /* a relay without short_channel_id */
    CHECK(rd("02023a98040205dc06080000000000000001", 1, &p) == GZ_ONION_E_PAYLOAD);   /* final with one */
    CHECK(rd("02023a98040205dc081f" "00000000000000000000000000000000000000000000000000000000000000", 1, &p) ==
          GZ_ONION_E_PAYLOAD);   /* payment_data shorter than its secret */
    CHECK(rd("02023a98040205dc0609000102030405060708", 0, &p) == GZ_ONION_E_PAYLOAD);   /* scid of 9 */
    /* an unknown odd record is skipped */
    CHECK(rd("02023a98040205dc06080000000000000001", 0, &p) == GZ_ONION_OK);
    CHECK(rd("02023a98040205dc0608000000000000000107021234", 0, &p) == GZ_ONION_OK);
    /* an unknown even one (route blinding's 10, metadata's 16) is refused (rule 4) */
#if GZ_ONION_RULE_OFF == 4 /* TLV */
    /* off: a mandatory record this node does not understand is ignored */
    CHECK(rd("02023a98040205dc0a021234", 1, &p) == GZ_ONION_OK);
    CHECK(rd("02023a98040205dc1002abcd", 1, &p) == GZ_ONION_OK);
#else
    CHECK(rd("02023a98040205dc0a021234", 1, &p) == GZ_ONION_E_PAYLOAD);
    CHECK(rd("02023a98040205dc1002abcd", 1, &p) == GZ_ONION_E_PAYLOAD);
#endif
}

/* ---- the build's limits ---- */

static void limits(void)
{
    gz_onion_hop_t hops[GZ_ONION_MAX_HOPS + 1];
    uint8_t out[GZ_ONION_LEN], big[1300];
    gz_onion_ecdh_t port = {&V.keys, test_ecdh};
    gz_onion_peeled_t pk;
    size_t i;
    load();
    memset(big, 0x2a, sizeof big);
    for (i = 0; i <= GZ_ONION_MAX_HOPS; i++) hops[i] = V.hop[i % V_HOPS];
    CHECK(gz_onion_build(ctx, V.sk, hops, GZ_ONION_MAX_HOPS + 1, V.ad, 32, out) == GZ_ONION_E_ARG);
    CHECK(gz_onion_build(ctx, V.sk, hops, 0, V.ad, 32, out) == GZ_ONION_E_ARG);
    /* payloads whose shifts sum past 1,300 bytes: refused, not truncated */
    hops[0].payload = big;
    hops[0].len = 1300 - 3 - 32;   /* one hop exactly fills it */
    CHECK(gz_onion_build(ctx, V.sk, hops, 1, V.ad, 32, out) == GZ_ONION_OK);
    CHECK(gz_onion_peel(ctx, &port, 0, out, V.ad, 32, &pk) == GZ_ONION_OK && pk.len == 1265);
#if GZ_ONION_RULE_OFF != 3 /* FINAL */
    CHECK(pk.final);
#endif
    hops[0].len = 1300 - 3 - 32 + 1;
    CHECK(gz_onion_build(ctx, V.sk, hops, 1, V.ad, 32, out) == GZ_ONION_E_ARG);
    hops[0].len = 600;
    hops[1].payload = big;
    hops[1].len = 700;
    CHECK(gz_onion_build(ctx, V.sk, hops, 2, V.ad, 32, out) == GZ_ONION_E_ARG);
    hops[0].len = 1;   /* lengths 0 and 1 are reserved */
    CHECK(gz_onion_build(ctx, V.sk, hops, 1, V.ad, 32, out) == GZ_ONION_E_ARG);
    /* an invalid session key */
    memset(big, 0, 32);
    CHECK(gz_onion_build(ctx, big, V.hop, V_HOPS, V.ad, 32, out) == GZ_ONION_E_ARG);
}

/* ---- rev2nd202 L-1: the build leaves a hop's raw rho stream on the stack
 * (filler()'s 2,600-byte `st` is not wiped). Best effort: Release only, the
 * residue is read back from the stack region the build used. ---- */
__attribute__((noinline, unused)) static gz_onion_err_t build_once(uint8_t *out)
{
    return gz_onion_build(ctx, V.sk, V.hop, V_HOPS, V.ad, 32, out);
}

/* The probe reads stack bytes nothing here wrote: that is the point (what
 * the build left behind). Memcheck and MemorySanitizer are told so, as the
 * constant-time tests declassify their reads; the bytes are unchanged, so
 * the check is the same under them (merge group of #202: both flagged it). */
static void probe_defined(volatile void *p, size_t n)
{
    (void)p;
    (void)n;
#if ONION_TEST_MEMCHECK
    VALGRIND_MAKE_MEM_DEFINED((void *)p, n);
#endif
#if ONION_TEST_MSAN
    __msan_unpoison((void *)p, n);
#endif
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wuninitialized"
#if defined(__GNUC__) && !defined(__clang__) /* gcc's own warning; clang has no such group */
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
__attribute__((noinline, unused)) static int stack_has(const uint8_t *needle, size_t n)
{
    volatile uint8_t probe[12000];
    size_t i, j;
    probe_defined(probe, sizeof probe);
    for (i = 0; i + n <= sizeof probe; i++) {
        for (j = 0; j < n && probe[i + j] == needle[j]; j++) {
        }
        if (j == n) return 1;
    }
    return 0;
}
#pragma GCC diagnostic pop

__attribute__((unused)) static void residue(void)
{
    uint8_t ss[32], rho[32], st[2600], out[GZ_ONION_LEN];
    secp256k1_pubkey pk;
    uint8_t ek[32];
    size_t i;
    load();
    /* hop 3's shared secret (the last filler() round, i = n - 2) */
    memcpy(ek, V.sk, 32);
    for (i = 0; i <= 3; i++) {
        uint8_t epk[33], bf[65], b[32];
        size_t pl = 33;
        secp256k1_pubkey e;
        unsigned int ol = 0;
        CHECK(secp256k1_ec_pubkey_create(ctx, &e, ek));
        secp256k1_ec_pubkey_serialize(ctx, epk, &pl, &e, SECP256K1_EC_COMPRESSED);
        CHECK(secp256k1_ec_pubkey_parse(ctx, &pk, V.pub[i], 33));
        CHECK(secp256k1_ecdh(ctx, ss, &pk, ek, NULL, NULL));
        memcpy(bf, epk, 33);
        memcpy(bf + 33, ss, 32);
        CHECK(EVP_Digest(bf, 65, b, &ol, EVP_sha256(), NULL));
        if (i < 3) CHECK(secp256k1_ec_seckey_tweak_mul(ctx, ek, b));
    }
    gz_onion_hmac((const uint8_t *)"rho", 3, ss, 32, NULL, 0, rho);
    memset(st, 0, sizeof st);
    {
        static const uint8_t z[12] = {0};
        gz_onion_chacha20(rho, 0, z, st, sizeof st);
    }
    CHECK(build_once(out) == GZ_ONION_OK);
    /* bytes 2,000 to 2,031 of the stream appear in no output of the build */
    if (stack_has(st + 2000, 32)) printf("  L-1: hop 3's rho stream left on the stack after gz_onion_build\n");
    CHECK(!stack_has(st + 2000, 32));
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    chacha();
    hmac();
    vector();
    tamper();
    final_by_hmac();
    payload();
    limits();
#if !defined(__SANITIZE_ADDRESS__) && GZ_ONION_RULE_OFF == 0
    residue();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

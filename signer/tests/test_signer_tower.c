/* The tower keys behind the signer boundary (gazpacho/signer_tower.h;
 * spec/watchtower.md WT-8, gap G25). Outcomes: which keys import, the
 * public keys they give, which messages each role signs, and that every
 * signature verifies under the key's x-only public key over the tagged hash
 * of exactly the given preimage (computed here independently). Every
 * refusal leaves a zeroed signature. TEST KEYS ONLY. */

#include "gazpacho/signer_tower.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c)                                                                    \
    do {                                                                            \
        checks++;                                                                   \
        if (!(c)) {                                                                 \
            fails++;                                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
        }                                                                           \
    } while (0)

static const uint8_t ZERO64[64];

static void unhex(const char *h, uint8_t *out, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned v;
        sscanf(h + 2 * i, "%2x", &v);
        out[i] = (uint8_t)v;
    }
}

static void tagged(const char *tag, const uint8_t *pre, size_t len, uint8_t out[32])
{
    uint8_t th[32];
    crypto_hash_sha256_state st;
    crypto_hash_sha256(th, (const unsigned char *)tag, strlen(tag));
    crypto_hash_sha256_init(&st);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, pre, len);
    crypto_hash_sha256_final(&st, out);
}

static int verifies(const secp256k1_context *ctx, const uint8_t xonly[32], const uint8_t digest[32],
                    const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    return secp256k1_xonly_pubkey_parse(ctx, &pk, xonly) && secp256k1_schnorrsig_verify(ctx, sig, digest, 32, &pk);
}

/* The table every caller relies on: tag, length and role of each kind. */
static void test_kinds(void)
{
    static const struct {
        gz_sg_tw_kind kind;
        const char *tag;
        size_t len;
    } want[] = {
        {GZ_SG_TW_SESSION, "gazpacho/tower-session", 69}, {GZ_SG_TW_STORE, "gazpacho/tower-store", 53},
        {GZ_SG_TW_EXTEND, "gazpacho/tower-extend", 85},   {GZ_SG_TW_DELETE, "gazpacho/tower-delete", 81},
        {GZ_SG_TW_QUERY, "gazpacho/tower-query", 113},    {GZ_SG_TW_ACK, "gazpacho/tower-ack", 89},
        {GZ_SG_TW_CHECK, "gazpacho/tower-check", 112},    {GZ_SG_TW_STATUS, "gazpacho/tower-status", 104},
    };
    size_t i;
    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
        CHECK(gz_sg_tw_kind_tag(want[i].kind) && strcmp(gz_sg_tw_kind_tag(want[i].kind), want[i].tag) == 0);
        CHECK(gz_sg_tw_kind_len(want[i].kind) == want[i].len);
        CHECK(want[i].len <= GZ_SG_TW_PRE_MAX);
    }
    CHECK(gz_sg_tw_kind_tag((gz_sg_tw_kind)0) == NULL && gz_sg_tw_kind_len((gz_sg_tw_kind)0) == 0);
    CHECK(gz_sg_tw_kind_tag((gz_sg_tw_kind)9) == NULL && gz_sg_tw_kind_len((gz_sg_tw_kind)9) == 0);
}

/* Which secrets are keys: 0, the group order n and above are not. */
static void test_import(void)
{
    uint8_t s[32], x[32], c[33];
    gz_sg_tw_key *k;
    memset(s, 0, 32);
    CHECK(gz_sg_tw_secret_ok(s) == 0);
    CHECK(gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, s) == NULL);
    unhex("FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141", s, 32);   /* n */
    CHECK(gz_sg_tw_secret_ok(s) == 0);
    CHECK(gz_sg_tw_key_import(GZ_SG_TW_ROLE_SESSION, s) == NULL);
    s[31] = 0x40;   /* n - 1 */
    CHECK(gz_sg_tw_secret_ok(s) == 1);
    k = gz_sg_tw_key_import(GZ_SG_TW_ROLE_SESSION, s);
    CHECK(k != NULL);
    gz_sg_tw_key_free(k);
    memset(s, 0xff, 32);
    CHECK(gz_sg_tw_secret_ok(s) == 0);
    CHECK(gz_sg_tw_secret_ok(NULL) == 0);
    /* an unknown role is refused even with a good secret */
    memset(s, 0, 32);
    s[31] = 3;
    CHECK(gz_sg_tw_key_import((gz_sg_tw_role)0, s) == NULL);
    CHECK(gz_sg_tw_key_import((gz_sg_tw_role)3, s) == NULL);
    CHECK(gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, NULL) == NULL);
    /* the public keys of secret 3 (BIP 340 test vector 0's key) */
    k = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, s);
    CHECK(k != NULL && gz_sg_tw_key_role(k) == GZ_SG_TW_ROLE_TOWER);
    CHECK(gz_sg_tw_key_pubkeys(k, x, c) == 0);
    {
        uint8_t want[32];
        unhex("F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9", want, 32);
        CHECK(memcmp(x, want, 32) == 0);
        CHECK(c[0] == 2 && memcmp(c + 1, want, 32) == 0);   /* 3G has an even y */
    }
    CHECK(gz_sg_tw_key_pubkeys(k, NULL, c) == 0 && gz_sg_tw_key_pubkeys(k, x, NULL) == 0);
    gz_sg_tw_key_free(k);
    /* no key: the outputs are zeroed */
    memset(x, 7, 32);
    memset(c, 7, 33);
    CHECK(gz_sg_tw_key_pubkeys(NULL, x, c) == -1);
    CHECK(memcmp(x, ZERO64, 32) == 0 && memcmp(c, ZERO64, 33) == 0);
    CHECK(gz_sg_tw_key_role(NULL) == 0);
    gz_sg_tw_key_free(NULL);
}

/* Each role signs its own kinds, at their exact lengths, and nothing else. */
static void test_sign(const secp256k1_context *ctx)
{
    uint8_t ts[32], ms[32], tx[32], mx[32], pre[GZ_SG_TW_PRE_MAX + 2], sig[64], sig2[64], d[32];
    gz_sg_tw_key *tower, *member;
    unsigned kind;
    size_t i;
    for (i = 0; i < sizeof pre; i++) pre[i] = (uint8_t)(i * 7 + 1);
    memset(ts, 0, 32);
    ts[31] = 11;
    memset(ms, 0, 32);
    ms[31] = 12;
    tower = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, ts);
    member = gz_sg_tw_key_import(GZ_SG_TW_ROLE_SESSION, ms);
    CHECK(tower && member);
    CHECK(gz_sg_tw_key_pubkeys(tower, tx, NULL) == 0 && gz_sg_tw_key_pubkeys(member, mx, NULL) == 0);
    for (kind = 1; kind <= 8; kind++) {
        gz_sg_tw_kind k = (gz_sg_tw_kind)kind;
        size_t len = gz_sg_tw_kind_len(k);
        int tower_kind = kind >= GZ_SG_TW_ACK;
        gz_sg_tw_key *own = tower_kind ? tower : member, *other = tower_kind ? member : tower;
        const uint8_t *own_x = tower_kind ? tx : mx;
        tagged(gz_sg_tw_kind_tag(k), pre, len, d);
        /* the right key, the right length: a signature over TH(tag, pre) */
        CHECK(gz_sg_tw_sign(own, k, pre, len, sig) == 0);
        CHECK(verifies(ctx, own_x, d, sig));
        /* deterministic, as before the move (an answer re-signed is the same) */
        CHECK(gz_sg_tw_sign(own, k, pre, len, sig2) == 0 && memcmp(sig, sig2, 64) == 0);
        /* not a signature over the bare preimage's first 32 bytes, nor under the other key */
        CHECK(!verifies(ctx, own_x, pre, sig));
        CHECK(!verifies(ctx, tower_kind ? mx : tx, d, sig));
        /* the other role: refused, zeroed */
        memset(sig, 9, 64);
        CHECK(gz_sg_tw_sign(other, k, pre, len, sig) == -1);
        CHECK(memcmp(sig, ZERO64, 64) == 0);
        /* one byte short or long: refused, zeroed */
        memset(sig, 9, 64);
        CHECK(gz_sg_tw_sign(own, k, pre, len - 1, sig) == -1);
        CHECK(memcmp(sig, ZERO64, 64) == 0);
        memset(sig, 9, 64);
        CHECK(gz_sg_tw_sign(own, k, pre, len + 1, sig) == -1);
        CHECK(memcmp(sig, ZERO64, 64) == 0);
        /* a 32-byte "digest" is never signable as such */
        CHECK(gz_sg_tw_sign(own, k, pre, 32, sig) == -1);
        /* no key, no preimage */
        CHECK(gz_sg_tw_sign(NULL, k, pre, len, sig) == -1);
        CHECK(gz_sg_tw_sign(own, k, NULL, len, sig) == -1);
    }
    /* unknown kinds */
    memset(sig, 9, 64);
    CHECK(gz_sg_tw_sign(tower, (gz_sg_tw_kind)0, pre, 0, sig) == -1);
    CHECK(memcmp(sig, ZERO64, 64) == 0);
    CHECK(gz_sg_tw_sign(tower, (gz_sg_tw_kind)9, pre, 32, sig) == -1);
    CHECK(gz_sg_tw_sign(member, (gz_sg_tw_kind)9, pre, 32, sig) == -1);
    CHECK(gz_sg_tw_sign(tower, GZ_SG_TW_ACK, pre, gz_sg_tw_kind_len(GZ_SG_TW_ACK), NULL) == -1);
    /* the same secret under the two roles: one public key, disjoint kinds */
    {
        gz_sg_tw_key *as_session = gz_sg_tw_key_import(GZ_SG_TW_ROLE_SESSION, ts);
        uint8_t sx[32];
        CHECK(as_session && gz_sg_tw_key_pubkeys(as_session, sx, NULL) == 0 && memcmp(sx, tx, 32) == 0);
        CHECK(gz_sg_tw_sign(as_session, GZ_SG_TW_ACK, pre, 89, sig) == -1);
        CHECK(gz_sg_tw_sign(tower, GZ_SG_TW_STORE, pre, 53, sig) == -1);
        gz_sg_tw_key_free(as_session);
    }
    gz_sg_tw_key_free(tower);
    gz_sg_tw_key_free(member);
}

int main(void)
{
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (sodium_init() < 0 || !ctx) return 1;
    test_kinds();
    test_import();
    test_sign(ctx);
    secp256k1_context_destroy(ctx);
    printf("signer_tower: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

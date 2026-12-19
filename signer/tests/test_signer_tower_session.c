/* A member's tower session keys and the tower backup root on the wallet's
 * signer (docs/notes/signer-process.md 5.9, requests 0x0801 to 0x0803; SP-8;
 * B0-6). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 * Outcomes: the public key of session t is the key at
 * m/254315617'/net'/9'/epoch'/t' (tools/keys_ref.py's vectors, cross-checked
 * with embit); each session kind is signed over the tagged hash of exactly
 * the given preimage (computed here independently) and verifies under that
 * key and no other; two signatures of one preimage differ (fresh aux_rand
 * from the random port, K20); a tower kind is refused under every session
 * number; a new epoch gives new keys; the refusals come in 5.9's order and
 * zero every output; backup_root is keys.md 13's value, frozen or not.
 * THE SEEDS HERE ARE PUBLIC TEST SEEDS. */

#include "gazpacho/signer.h"
#include "gazpacho/signer_tower.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "keys_vectors.h"

static int fails, checks;
#define CHECK(c)                                                                    \
    do {                                                                            \
        checks++;                                                                   \
        if (!(c)) {                                                                 \
            fails++;                                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
        }                                                                           \
    } while (0)

static const uint8_t ZERO[64];

static void unhex(const char *h, uint8_t *out, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned v;
        sscanf(h + 2 * i, "%2x", &v);
        out[i] = (uint8_t)v;
    }
}

typedef struct {
    uint8_t seed[64];
    int locked;
} seed_src;

static int seed_fn(void *ctx, uint8_t out[64])
{
    seed_src *s = ctx;
    if (s->locked) return 0;
    memcpy(out, s->seed, 64);
    return 1;
}

/* The random port: a counter, so every call gives other bytes; it counts
 * the calls and the bytes asked for as secrets. */
typedef struct {
    uint64_t next;
    unsigned calls, secret_bytes;
} rnd_src;

static void rnd_fn(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    rnd_src *r = ctx;
    size_t i;
    r->calls++;
    if (purpose == GZ_RANDOM_SECRET) r->secret_bytes += (unsigned)len;
    for (i = 0; i < len; i++) out[i] = (uint8_t)((r->next * 0x9e3779b97f4a7c15ull) >> (8 * (i % 8))) ^ (uint8_t)i;
    r->next++;
}

typedef struct {
    gz_signer_t *sg;
    seed_src seed;
    rnd_src rnd;
} party;

static secp256k1_context *ctx;

static void make(party *p, int seed_i, gzw_network net, uint32_t epoch, int frozen)
{
    gz_sg_config_t c;
    memset(p, 0, sizeof *p);
    unhex(KV_SEED[seed_i], p->seed.seed, 64);
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = GZ_SG_ROLE_MEMBER;
    c.network = net;
    c.epoch = epoch;
    c.frozen = frozen;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.seed.ctx = &p->seed;
    c.random.fill = rnd_fn;
    c.random.ctx = &p->rnd;
    p->sg = malloc(gz_signer_size());
    if (!p->sg || gz_signer_init(p->sg, gz_signer_size(), &c) != GZ_SG_OK) abort();
    /* init draws its own context's blinding (row 170); the counts below are the operations' own */
    p->rnd.calls = 0;
    p->rnd.secret_bytes = 0;
}

static void drop(party *p)
{
    gz_signer_wipe(p->sg);
    free(p->sg);
    p->sg = NULL;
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

static int verifies(const uint8_t xonly[32], const uint8_t digest[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    return secp256k1_xonly_pubkey_parse(ctx, &pk, xonly) && secp256k1_schnorrsig_verify(ctx, sig, digest, 32, &pk);
}

/* 0x0801 against keys_ref.py: compressed and x-only, every vector. */
static void test_vectors(void)
{
    size_t i;
    for (i = 0; i < sizeof KV_TOWER_SESSION / sizeof KV_TOWER_SESSION[0]; i++) {
        party p;
        uint8_t want[33], x[32], c[33];
        make(&p, KV_TOWER_SESSION[i].seed, KV_TOWER_SESSION[i].net, KV_TOWER_SESSION[i].epoch, 0);
        unhex(KV_TOWER_SESSION[i].pub, want, 33);
        CHECK(gz_sg_tw_session_pub(p.sg, KV_TOWER_SESSION[i].t, x, c) == GZ_SG_OK);
        CHECK(memcmp(c, want, 33) == 0);
        CHECK(memcmp(x, want + 1, 32) == 0);
        /* either output alone gives the same */
        memset(x, 0, 32);
        CHECK(gz_sg_tw_session_pub(p.sg, KV_TOWER_SESSION[i].t, x, NULL) == GZ_SG_OK && !memcmp(x, want + 1, 32));
        memset(c, 0, 33);
        CHECK(gz_sg_tw_session_pub(p.sg, KV_TOWER_SESSION[i].t, NULL, c) == GZ_SG_OK && !memcmp(c, want, 33));
        drop(&p);
    }
    /* the session key is not the lobby key of the same epoch and index (another branch) */
    {
        party p;
        uint8_t c[33], lobby[33];
        make(&p, 0, GZW_NET_SIGNET, 0, 0);
        CHECK(gz_sg_tw_session_pub(p.sg, 0, NULL, c) == GZ_SG_OK);
        CHECK(KV_LOBBY[0].net == GZW_NET_SIGNET && KV_LOBBY[0].epoch == 0 && KV_LOBBY[0].index == 0 && !KV_LOBBY[0].host);
        unhex(KV_LOBBY[0].pub, lobby, 33);
        CHECK(memcmp(c, lobby, 33) != 0);
        drop(&p);
    }
}

/* 0x0802: the five session kinds, right and wrong. */
static void test_sign(void)
{
    party p;
    uint8_t pre[GZ_SG_TW_PRE_MAX + 2], x0[32], x1[32], sig[64], sig2[64], d[32];
    unsigned kind;
    size_t i;
    for (i = 0; i < sizeof pre; i++) pre[i] = (uint8_t)(i * 13 + 5);
    make(&p, 1, GZW_NET_REGTEST, 0, 0);
    CHECK(gz_sg_tw_session_pub(p.sg, 0, x0, NULL) == GZ_SG_OK);
    CHECK(gz_sg_tw_session_pub(p.sg, 1, x1, NULL) == GZ_SG_OK);
    CHECK(memcmp(x0, x1, 32) != 0);
    for (kind = GZ_SG_TW_SESSION; kind <= GZ_SG_TW_QUERY; kind++) {
        gz_sg_tw_kind k = (gz_sg_tw_kind)kind;
        size_t len = gz_sg_tw_kind_len(k);
        unsigned calls, bytes;
        tagged(gz_sg_tw_kind_tag(k), pre, len, d);
        calls = p.rnd.calls;
        bytes = p.rnd.secret_bytes;
        CHECK(gz_sg_tw_session_sign(p.sg, 0, k, pre, len, sig) == GZ_SG_OK);
        /* one draw of 32 secret bytes from the signer's random port (K20) */
        CHECK(p.rnd.calls == calls + 1 && p.rnd.secret_bytes == bytes + 32);
        CHECK(verifies(x0, d, sig));
        /* under session 0's key only, over TH(tag, pre) only */
        CHECK(!verifies(x1, d, sig));
        CHECK(!verifies(x0, pre, sig));
        /* two signatures of one preimage differ, and both verify (K20, SP-8) */
        CHECK(gz_sg_tw_session_sign(p.sg, 0, k, pre, len, sig2) == GZ_SG_OK);
        CHECK(memcmp(sig, sig2, 64) != 0);
        CHECK(verifies(x0, d, sig2));
        /* session 1 signs under its own key */
        CHECK(gz_sg_tw_session_sign(p.sg, 1, k, pre, len, sig) == GZ_SG_OK);
        CHECK(verifies(x1, d, sig) && !verifies(x0, d, sig));
        /* one byte short or long: GZ_SG_E_ARG, zeroed */
        memset(sig, 9, 64);
        CHECK(gz_sg_tw_session_sign(p.sg, 0, k, pre, len - 1, sig) == GZ_SG_E_ARG);
        CHECK(memcmp(sig, ZERO, 64) == 0);
        memset(sig, 9, 64);
        CHECK(gz_sg_tw_session_sign(p.sg, 0, k, pre, len + 1, sig) == GZ_SG_E_ARG);
        CHECK(memcmp(sig, ZERO, 64) == 0);
        /* a bare 32-byte digest is never signable */
        CHECK(gz_sg_tw_session_sign(p.sg, 0, k, d, 32, sig) == GZ_SG_E_ARG);
        CHECK(memcmp(sig, ZERO, 64) == 0);
        CHECK(gz_sg_tw_session_sign(p.sg, 0, k, NULL, len, sig) == GZ_SG_E_ARG);
    }
    /* the three tower kinds, at their exact lengths, under every kind of t:
     * GZ_SG_E_KIND, zeroed, no randomness drawn (a member never signs a
     * tower's answer) */
    for (kind = GZ_SG_TW_ACK; kind <= GZ_SG_TW_STATUS; kind++) {
        static const uint32_t ts[] = {0, 1, 0x7fffffffu};
        for (i = 0; i < 3; i++) {
            unsigned calls = p.rnd.calls;
            memset(sig, 9, 64);
            CHECK(gz_sg_tw_session_sign(p.sg, ts[i], (gz_sg_tw_kind)kind, pre, gz_sg_tw_kind_len((gz_sg_tw_kind)kind),
                                        sig) == GZ_SG_E_KIND);
            CHECK(memcmp(sig, ZERO, 64) == 0 && p.rnd.calls == calls);
        }
    }
    /* unknown kinds */
    memset(sig, 9, 64);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, (gz_sg_tw_kind)0, pre, 32, sig) == GZ_SG_E_KIND);
    CHECK(memcmp(sig, ZERO, 64) == 0);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, (gz_sg_tw_kind)9, pre, 32, sig) == GZ_SG_E_KIND);
    /* t: 2^31 - 1 is the last; 2^31 and above are refused */
    CHECK(gz_sg_tw_session_sign(p.sg, 0x7fffffffu, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_OK);
    memset(sig, 9, 64);
    CHECK(gz_sg_tw_session_sign(p.sg, 0x80000000u, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_E_ARG);
    CHECK(memcmp(sig, ZERO, 64) == 0);
    CHECK(gz_sg_tw_session_sign(p.sg, 0xffffffffu, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_E_ARG);
    memset(x0, 9, 32);
    CHECK(gz_sg_tw_session_pub(p.sg, 0x80000000u, x0, NULL) == GZ_SG_E_ARG);
    CHECK(memcmp(x0, ZERO, 32) == 0);
    CHECK(gz_sg_tw_session_pub(p.sg, 0, NULL, NULL) == GZ_SG_E_ARG);
    /* no signer, no output */
    CHECK(gz_sg_tw_session_sign(NULL, 0, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_E_ARG);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, GZ_SG_TW_STORE, pre, 53, NULL) == GZ_SG_E_ARG);
    CHECK(gz_sg_tw_session_pub(NULL, 0, x0, NULL) == GZ_SG_E_ARG);
    drop(&p);
}

/* Check 1: locked and frozen, before anything else; and the order of 2 to 4. */
static void test_order(void)
{
    party p;
    uint8_t pre[GZ_SG_TW_PRE_MAX], sig[64], x[32], c[33];
    memset(pre, 3, sizeof pre);
    make(&p, 0, GZW_NET_SIGNET, 0, 0);
    p.seed.locked = 1;
    memset(sig, 9, 64);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_E_NO_SEED);
    CHECK(memcmp(sig, ZERO, 64) == 0);
    /* locked comes first: a bad t, a tower kind or a bad length still says locked */
    CHECK(gz_sg_tw_session_sign(p.sg, 0x80000000u, GZ_SG_TW_ACK, pre, 1, sig) == GZ_SG_E_NO_SEED);
    memset(x, 9, 32);
    memset(c, 9, 33);
    CHECK(gz_sg_tw_session_pub(p.sg, 0, x, c) == GZ_SG_E_NO_SEED);
    CHECK(memcmp(x, ZERO, 32) == 0 && memcmp(c, ZERO, 33) == 0);
    p.seed.locked = 0;
    /* then t, then the kind, then the length */
    CHECK(gz_sg_tw_session_sign(p.sg, 0x80000000u, GZ_SG_TW_ACK, pre, 1, sig) == GZ_SG_E_ARG);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, GZ_SG_TW_ACK, pre, 1, sig) == GZ_SG_E_KIND);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, GZ_SG_TW_STORE, pre, 1, sig) == GZ_SG_E_ARG);
    drop(&p);
    /* frozen (a restore not yet lifted): no session key is derived or used */
    make(&p, 0, GZW_NET_SIGNET, 1, 1);
    memset(sig, 9, 64);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_E_EPOCH);
    CHECK(memcmp(sig, ZERO, 64) == 0 && p.rnd.calls == 0);
    CHECK(gz_sg_tw_session_sign(p.sg, 0x80000000u, GZ_SG_TW_ACK, pre, 1, sig) == GZ_SG_E_EPOCH);
    memset(x, 9, 32);
    CHECK(gz_sg_tw_session_pub(p.sg, 0, x, NULL) == GZ_SG_E_EPOCH);
    CHECK(memcmp(x, ZERO, 32) == 0);
    /* locked and frozen: the seed is asked first, so locked wins (review B Low-3) */
    p.seed.locked = 1;
    memset(sig, 9, 64);
    CHECK(gz_sg_tw_session_sign(p.sg, 0, GZ_SG_TW_STORE, pre, 53, sig) == GZ_SG_E_NO_SEED);
    CHECK(memcmp(sig, ZERO, 64) == 0 && p.rnd.calls == 0);
    memset(x, 9, 32);
    CHECK(gz_sg_tw_session_pub(p.sg, 0, x, NULL) == GZ_SG_E_NO_SEED);
    CHECK(memcmp(x, ZERO, 32) == 0);
    drop(&p);
}

/* After a restore the epoch is new: t = 0 is another key, and a signature
 * under the old epoch's key does not verify under the new one (SP-8; the
 * old blobs cannot be extended, watchtower.md 2.4.1). */
static void test_epoch(void)
{
    party a, b;
    uint8_t xa[32], xb[32], pre[85], sig[64], d[32];
    memset(pre, 0x42, sizeof pre);
    make(&a, 0, GZW_NET_REGTEST, 0, 0);
    make(&b, 0, GZW_NET_REGTEST, 1, 0);
    CHECK(gz_sg_tw_session_pub(a.sg, 0, xa, NULL) == GZ_SG_OK);
    CHECK(gz_sg_tw_session_pub(b.sg, 0, xb, NULL) == GZ_SG_OK);
    CHECK(memcmp(xa, xb, 32) != 0);
    tagged("gazpacho/tower-extend", pre, sizeof pre, d);
    CHECK(gz_sg_tw_session_sign(b.sg, 0, GZ_SG_TW_EXTEND, pre, sizeof pre, sig) == GZ_SG_OK);
    CHECK(verifies(xb, d, sig) && !verifies(xa, d, sig));
    drop(&a);
    drop(&b);
    /* and another network is another key */
    make(&a, 0, GZW_NET_SIGNET, 0, 0);
    CHECK(gz_sg_tw_session_pub(a.sg, 0, xb, NULL) == GZ_SG_OK && memcmp(xa, xb, 32) != 0);
    drop(&a);
}

/* 0x0803: keys.md 13's root, frozen or not; refused while locked. */
static void test_root(void)
{
    size_t i;
    for (i = 0; i < sizeof KV_TOWER_ROOT / sizeof KV_TOWER_ROOT[0]; i++) {
        party p;
        uint8_t root[32], want[32];
        unhex(KV_TOWER_ROOT[i].root, want, 32);
        make(&p, KV_TOWER_ROOT[i].seed, KV_TOWER_ROOT[i].net, 0, 0);
        CHECK(gz_sg_tw_backup_root(p.sg, root) == GZ_SG_OK && memcmp(root, want, 32) == 0);
        drop(&p);
        /* no epoch in the path: a restored, frozen signer at another epoch reads the same root */
        make(&p, KV_TOWER_ROOT[i].seed, KV_TOWER_ROOT[i].net, 7, 1);
        memset(root, 0, 32);
        CHECK(gz_sg_tw_backup_root(p.sg, root) == GZ_SG_OK && memcmp(root, want, 32) == 0);
        p.seed.locked = 1;
        memset(root, 9, 32);
        CHECK(gz_sg_tw_backup_root(p.sg, root) == GZ_SG_E_NO_SEED);
        CHECK(memcmp(root, ZERO, 32) == 0);
        CHECK(gz_sg_tw_backup_root(p.sg, NULL) == GZ_SG_E_ARG);
        drop(&p);
    }
    {
        uint8_t root[32];
        memset(root, 9, 32);
        CHECK(gz_sg_tw_backup_root(NULL, root) == GZ_SG_E_ARG && memcmp(root, ZERO, 32) == 0);
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (sodium_init() < 0 || !ctx) return 1;
    test_vectors();
    test_sign();
    test_order();
    test_epoch();
    test_root();
    secp256k1_context_destroy(ctx);
    printf("signer_tower_session: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

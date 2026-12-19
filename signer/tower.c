/* The tower keys behind the signer boundary: see gazpacho/signer_tower.h
 * (spec/watchtower.md WT-8, gap G25). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */

#include "gazpacho/signer_tower.h"
#include "tower_internal.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>
#include <stdatomic.h>
#include <string.h>

struct gz_sg_tw_key {
    secp256k1_context *ctx;
    secp256k1_keypair kp;
    gz_sg_tw_role role;
    /* libsecp256k1's illegal-argument callback counts here instead of
     * aborting (docs/notes/signer-process.md 9, option (c)): an operation
     * during which it fired refuses even when every call returned 1. Atomic,
     * so one key used from two threads is free of data races (review A of
     * #267, Note-3); a callback fired in one thread may then also refuse a
     * call running at the same time in another, which fails closed. */
    atomic_ulong illegal;
};

static void on_illegal(const char *msg, void *data)
{
    (void)msg;
    atomic_fetch_add((atomic_ulong *)data, 1);
}

static const struct {
    const char *tag;
    size_t len;
    gz_sg_tw_role role;
} KINDS[] = {
    {NULL, 0, 0},
    {"gazpacho/tower-session", 33 + 32 + 4, GZ_SG_TW_ROLE_SESSION},
    {"gazpacho/tower-store", 16 + 1 + 4 + 32, GZ_SG_TW_ROLE_SESSION},
    {"gazpacho/tower-extend", 33 + 32 + 16 + 4, GZ_SG_TW_ROLE_SESSION},
    {"gazpacho/tower-delete", 33 + 32 + 16, GZ_SG_TW_ROLE_SESSION},
    {"gazpacho/tower-query", 33 + 32 + 32 + 16, GZ_SG_TW_ROLE_SESSION},
    {"gazpacho/tower-ack", 32 + 16 + 1 + 4 + 4 + 32, GZ_SG_TW_ROLE_TOWER},
    {"gazpacho/tower-check", 32 + 32 + 16 + 32, GZ_SG_TW_ROLE_TOWER},
    {"gazpacho/tower-status", 32 + 32 + 4 + 32 + 4, GZ_SG_TW_ROLE_TOWER},
};
#define NKINDS (sizeof KINDS / sizeof KINDS[0])

static int kind_known(gz_sg_tw_kind kind)
{
    return (unsigned)kind >= 1 && (unsigned)kind < NKINDS;
}

const char *gz_sg_tw_kind_tag(gz_sg_tw_kind kind)
{
    return kind_known(kind) ? KINDS[kind].tag : NULL;
}

size_t gz_sg_tw_kind_len(gz_sg_tw_kind kind)
{
    return kind_known(kind) ? KINDS[kind].len : 0;
}

int gz_sg_tw_secret_ok(const uint8_t secret[32])
{
    secp256k1_context *ctx;
    int ok;
    if (!secret) return 0;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!ctx) return 0;
    ok = secp256k1_ec_seckey_verify(ctx, secret);
    secp256k1_context_destroy(ctx);
    return ok ? 1 : 0;
}

gz_sg_tw_key *gz_sg_tw_key_import(gz_sg_tw_role role, const uint8_t secret[32])
{
    gz_sg_tw_key *k;
    uint8_t seed[32];
    /* only the tower's static key is imported: a member's session key is
     * derived by the wallet's signer and never leaves it (signer-process.md
     * 5.9, gz_sg_tw_session_sign) */
    if (!secret || role != GZ_SG_TW_ROLE_TOWER) return NULL;
    if (sodium_init() < 0) return NULL;
    k = sodium_malloc(sizeof *k);
    if (!k) return NULL;
    memset(k, 0, sizeof *k);
    k->role = role;
    k->ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (k->ctx) secp256k1_context_set_illegal_callback(k->ctx, on_illegal, &k->illegal);
    randombytes_buf(seed, sizeof seed);
    if (!k->ctx || !secp256k1_context_randomize(k->ctx, seed) || !secp256k1_keypair_create(k->ctx, &k->kp, secret)) {
        sodium_memzero(seed, sizeof seed);
        gz_sg_tw_key_free(k);
        return NULL;
    }
    sodium_memzero(seed, sizeof seed);
    return k;
}

void gz_sg_tw_key_free(gz_sg_tw_key *k)
{
    if (!k) return;
    if (k->ctx) secp256k1_context_destroy(k->ctx);
    sodium_memzero(k, sizeof *k);
    sodium_free(k);
}

gz_sg_tw_role gz_sg_tw_key_role(const gz_sg_tw_key *k)
{
    return k ? k->role : (gz_sg_tw_role)0;
}

int gz_sg_tw_key_pubkeys(const gz_sg_tw_key *k, uint8_t xonly[32], uint8_t compressed[33])
{
    secp256k1_pubkey pub;
    secp256k1_xonly_pubkey xpk;
    size_t n = 33;
    int ok = k && secp256k1_keypair_pub(k->ctx, &pub, &k->kp) && secp256k1_keypair_xonly_pub(k->ctx, &xpk, NULL, &k->kp);
    if (ok && xonly) ok = secp256k1_xonly_pubkey_serialize(k->ctx, xonly, &xpk);
    if (ok && compressed) ok = secp256k1_ec_pubkey_serialize(k->ctx, compressed, &n, &pub, SECP256K1_EC_COMPRESSED);
    if (!ok) {
        if (xonly) memset(xonly, 0, 32);
        if (compressed) memset(compressed, 0, 33);
    }
    return ok ? 0 : -1;
}

/* TH(tag, pre) = SHA256(SHA256(tag) || SHA256(tag) || pre) (BIP 340). */
static void tagged(const char *tag, const uint8_t *pre, size_t len, uint8_t out[32])
{
    uint8_t th[32];
    crypto_hash_sha256_state st;
    crypto_hash_sha256(th, (const unsigned char *)tag, (unsigned long long)strlen(tag));
    crypto_hash_sha256_init(&st);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, pre, (unsigned long long)len);
    crypto_hash_sha256_final(&st, out);
}

int gz_sg_tw_sign(const gz_sg_tw_key *k, gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64])
{
    uint8_t digest[32], aux[32];
    secp256k1_xonly_pubkey pk;
    unsigned long illegal;
    int ok;
    if (!sig) return -1;
    memset(sig, 0, 64);
    if (!k || !pre || !kind_known(kind)) return -1;
    if (len != KINDS[kind].len) return -1;
    if (KINDS[kind].role != k->role) return -1;
    illegal = atomic_load(&((gz_sg_tw_key *)k)->illegal);
    tagged(KINDS[kind].tag, pre, len, digest);
    /* 32 fresh bytes of aux_rand for every signature (decision K20;
     * signer-process.md 5.9): never the deterministic nonce */
    randombytes_buf(aux, sizeof aux);
    ok = secp256k1_schnorrsig_sign32(k->ctx, sig, digest, &k->kp, aux);
    sodium_memzero(aux, sizeof aux);
    /* the signature verifies under the key's own x-only key before it leaves */
    if (ok) ok = secp256k1_keypair_xonly_pub(k->ctx, &pk, NULL, &k->kp);
    if (ok) ok = secp256k1_schnorrsig_verify(k->ctx, sig, digest, 32, &pk);
    if (atomic_load(&((gz_sg_tw_key *)k)->illegal) != illegal) ok = 0;
    if (!ok) memset(sig, 0, 64);
    return ok ? 0 : -1;
}

void gz_sg_tw_tagged(gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t out[32])
{
    tagged(KINDS[kind].tag, pre, len, out);
}

int gz_sg_tw_kind_is_session(gz_sg_tw_kind kind)
{
    return kind_known(kind) && KINDS[kind].role == GZ_SG_TW_ROLE_SESSION;
}

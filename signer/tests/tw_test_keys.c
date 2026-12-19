/* See tw_test_keys.h. TEST KEYS ONLY; never shipped. */
#include "tw_test_keys.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>
#include <string.h>

int twtk_session_sign(const uint8_t sk[32], gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64])
{
    secp256k1_context *ctx;
    secp256k1_keypair kp;
    uint8_t th[32], d[32], aux[32];
    crypto_hash_sha256_state st;
    const char *tag = gz_sg_tw_kind_tag(kind);
    int ok;
    if (!sig) return -1;
    memset(sig, 0, 64);
    if (!sk || !pre || !tag || kind > GZ_SG_TW_QUERY || len != gz_sg_tw_kind_len(kind)) return -1;
    if (sodium_init() < 0) return -1;
    crypto_hash_sha256(th, (const unsigned char *)tag, strlen(tag));
    crypto_hash_sha256_init(&st);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, pre, len);
    crypto_hash_sha256_final(&st, d);
    randombytes_buf(aux, sizeof aux);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    ok = ctx && secp256k1_keypair_create(ctx, &kp, sk) && secp256k1_schnorrsig_sign32(ctx, sig, d, &kp, aux);
    if (ctx) secp256k1_context_destroy(ctx);
    sodium_memzero(&kp, sizeof kp);
    if (!ok) memset(sig, 0, 64);
    return ok ? 0 : -1;
}

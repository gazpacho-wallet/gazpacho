/* See bench_keys.h. TEST KEYS ONLY; never shipped. */
#include "bench_keys.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>
#include <string.h>

static secp256k1_context *ctx_(void)
{
    static secp256k1_context *c;
    if (!c) c = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    return c;
}

static int keypair_(const uint8_t sk[32], const uint8_t *tweak32, secp256k1_keypair *kp)
{
    secp256k1_context *c = ctx_();
    if (!c || !secp256k1_keypair_create(c, kp, sk)) return -1;
    if (tweak32 && !secp256k1_keypair_xonly_tweak_add(c, kp, tweak32)) return -1;
    return 0;
}

int bk_xonly(const uint8_t sk[32], const uint8_t *tweak32, uint8_t xonly[32], int *parity)
{
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey pk;
    int par = 0, ok;
    ok = keypair_(sk, tweak32, &kp) == 0 && secp256k1_keypair_xonly_pub(ctx_(), &pk, &par, &kp) &&
         secp256k1_xonly_pubkey_serialize(ctx_(), xonly, &pk);
    sodium_memzero(&kp, sizeof kp);
    if (parity) *parity = par;
    return ok ? 0 : -1;
}

int bk_sign(const uint8_t sk[32], const uint8_t *tweak32, const uint8_t digest[32], uint8_t sig[64])
{
    secp256k1_keypair kp;
    uint8_t aux[32];
    int ok;
    memset(sig, 0, 64);
    if (sodium_init() < 0) return -1;
    randombytes_buf(aux, sizeof aux);
    ok = keypair_(sk, tweak32, &kp) == 0 && secp256k1_schnorrsig_sign32(ctx_(), sig, digest, &kp, aux);
    sodium_memzero(&kp, sizeof kp);
    if (!ok) memset(sig, 0, 64);
    return ok ? 0 : -1;
}

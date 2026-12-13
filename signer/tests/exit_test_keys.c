/* Test signing for tests/regtest/exit_regtest.c and force_regtest.c (exit_test_keys.h): test only, never shipped. */
#include "exit_test_keys.h"

#include <string.h>

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#include "superscalar/musig.h"

static secp256k1_keypair FACTORY[GZST_XK_MAX], PAYOUT[GZST_XK_MAX - 1];
static secp256k1_pubkey FACTORY_PK[GZST_XK_MAX];
static uint8_t HAVE_FACTORY[GZST_XK_MAX], HAVE_PAYOUT[GZST_XK_MAX - 1];

int gzst_xk_factory(const secp256k1_context *ctx, uint32_t i, const uint8_t sk[32], secp256k1_pubkey *pk)
{
    if (i >= GZST_XK_MAX || !secp256k1_keypair_create(ctx, &FACTORY[i], sk) ||
        !secp256k1_keypair_pub(ctx, &FACTORY_PK[i], &FACTORY[i]))
        return 0;
    HAVE_FACTORY[i] = 1;
    if (pk) *pk = FACTORY_PK[i];
    return 1;
}

int gzst_xk_payout(const secp256k1_context *ctx, uint32_t m, const uint8_t sk[32])
{
    secp256k1_xonly_pubkey xo;
    int parity;
    /* the payout script is the key itself (no tweak): BIP 340 signs with the even-y key */
    if (m >= GZST_XK_MAX - 1 || !secp256k1_keypair_create(ctx, &PAYOUT[m], sk) ||
        !secp256k1_keypair_xonly_pub(ctx, &xo, &parity, &PAYOUT[m]))
        return 0;
    HAVE_PAYOUT[m] = 1;
    return 1;
}

int gzst_xk_sign_tree(const secp256k1_context *ctx, uint32_t first, uint32_t count, const uint8_t *merkle,
                      const uint8_t sighash[32], uint8_t sig[64])
{
    secp256k1_keypair kps[GZST_XK_MAX];
    secp256k1_pubkey pks[GZST_XK_MAX];
    musig_keyagg_t ka;
    if (count == 0 || first + count >= GZST_XK_MAX || !HAVE_FACTORY[0]) return 0;
    kps[0] = FACTORY[0];
    pks[0] = FACTORY_PK[0];
    for (uint32_t i = 0; i < count; i++) {
        if (!HAVE_FACTORY[1 + first + i]) return 0;
        kps[1 + i] = FACTORY[1 + first + i];
        pks[1 + i] = FACTORY_PK[1 + first + i];
    }
    return musig_aggregate_keys(ctx, &ka, pks, (size_t)count + 1) &&
           musig_sign_taproot(ctx, sig, sighash, kps, (size_t)count + 1, &ka, merkle);
}

int gzst_xk_sign_payout(const secp256k1_context *ctx, uint32_t m, const uint8_t sighash[32], uint8_t sig[64])
{
    if (m >= GZST_XK_MAX - 1 || !HAVE_PAYOUT[m]) return 0;
    return secp256k1_schnorrsig_sign32(ctx, sig, sighash, &PAYOUT[m], NULL);
}

int gzst_xk_sign_host(const secp256k1_context *ctx, const uint8_t sighash[32], uint8_t sig[64])
{
    if (!HAVE_FACTORY[0]) return 0;
    return secp256k1_schnorrsig_sign32(ctx, sig, sighash, &FACTORY[0], NULL);
}

int gzst_xk_sign_key(const secp256k1_context *ctx, const uint8_t sk[32], const uint8_t *add, int bip86,
                     const uint8_t sighash[32], uint8_t sig[64])
{
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey x;
    uint8_t k[32], xb[32], tw[32];
    int ok;
    memcpy(k, sk, 32);
    ok = (!add || secp256k1_ec_seckey_tweak_add(ctx, k, add)) && secp256k1_keypair_create(ctx, &kp, k);
    if (ok && bip86)
        ok = secp256k1_keypair_xonly_pub(ctx, &x, NULL, &kp) && secp256k1_xonly_pubkey_serialize(ctx, xb, &x) &&
             secp256k1_tagged_sha256(ctx, tw, (const unsigned char *)"TapTweak", 8, xb, 32) &&
             secp256k1_keypair_xonly_tweak_add(ctx, &kp, tw);
    ok = ok && secp256k1_schnorrsig_sign32(ctx, sig, sighash, &kp, NULL);
    memset(k, 0, sizeof k);
    memset(&kp, 0, sizeof kp);
    return ok;
}

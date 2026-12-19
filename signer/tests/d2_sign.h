/* Test-only: final signatures for a held design-2 round in whole-node tests (tests/node), kept under signer/
 * with the other test signing (tools/signer-boundary-allowed.txt: test signing goes to signer/ test helpers).
 *
 * Keys: index i's secret is 29 zero bytes, 0x5d, then i + 1 in two bytes (big endian). Never a real key.
 * d2s_sign makes the BIP 327 MuSig2 signature of the keys named, in the order given (as core/tree's
 * KeyAgg: no sorting), for the BIP 341 key path of their aggregate tweaked with TapTweak(internal ||
 * merkle) (merkle NULL: TapTweak(internal)), every signer's nonce and partial signature made here. */
#ifndef GZ_SIGNER_TESTS_D2_SIGN_H
#define GZ_SIGNER_TESTS_D2_SIGN_H

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <stdint.h>
#include <string.h>

#define D2S_MAX 16

static inline void d2s_sec(uint32_t index, uint8_t sec[32])
{
    memset(sec, 0, 32);
    sec[29] = 0x5d;
    sec[30] = (uint8_t)(index >> 8);
    sec[31] = (uint8_t)(index + 1);
}

/* index's compressed public key; 1, or 0 on a failure */
static inline int d2s_pub(const secp256k1_context *ctx, uint32_t index, uint8_t pub[33])
{
    uint8_t s[32];
    secp256k1_pubkey pk;
    size_t n = 33;
    d2s_sec(index, s);
    return secp256k1_ec_pubkey_create(ctx, &pk, s) && secp256k1_ec_pubkey_serialize(ctx, pub, &n, &pk, SECP256K1_EC_COMPRESSED);
}

/* The signature of msg by the keys idx[0..n-1]; output, if not NULL, gets the tweaked x-only key it verifies
 * under (the caller compares it with the spent script). 1, or 0 on a failure. */
static inline int d2s_sign(const secp256k1_context *ctx, const uint32_t *idx, size_t n, const uint8_t *merkle,
                           const uint8_t msg[32], uint8_t sig[64], uint8_t output[32])
{
    secp256k1_pubkey pks[D2S_MAX], tweaked;
    const secp256k1_pubkey *pp[D2S_MAX];
    secp256k1_xonly_pubkey agg, outx;
    secp256k1_musig_keyagg_cache cache;
    secp256k1_musig_secnonce sn[D2S_MAX];
    secp256k1_musig_pubnonce pn[D2S_MAX];
    const secp256k1_musig_pubnonce *pnp[D2S_MAX];
    secp256k1_musig_aggnonce an;
    secp256k1_musig_session session;
    secp256k1_musig_partial_sig ps[D2S_MAX];
    const secp256k1_musig_partial_sig *psp[D2S_MAX];
    secp256k1_keypair kp;
    uint8_t sec[32], buf[64], tweak[32], sid[32];
    size_t i;
    int ok = 1;
    if (n < 1 || n > D2S_MAX) return 0;
    for (i = 0; i < n && ok; i++) {
        d2s_sec(idx[i], sec);
        ok = secp256k1_ec_pubkey_create(ctx, &pks[i], sec);
        pp[i] = &pks[i];
    }
    ok = ok && secp256k1_musig_pubkey_agg(ctx, NULL, &agg, &cache, pp, n) && secp256k1_xonly_pubkey_serialize(ctx, buf, &agg);
    if (ok && merkle) memcpy(buf + 32, merkle, 32);
    ok = ok && secp256k1_tagged_sha256(ctx, tweak, (const unsigned char *)"TapTweak", 8, buf, merkle ? 64 : 32) &&
         secp256k1_musig_pubkey_xonly_tweak_add(ctx, &tweaked, &cache, tweak) &&
         secp256k1_xonly_pubkey_from_pubkey(ctx, &outx, NULL, &tweaked);
    if (ok && output) ok = secp256k1_xonly_pubkey_serialize(ctx, output, &outx);
    for (i = 0; i < n && ok; i++) {
        d2s_sec(idx[i], sec);
        memset(sid, 0, sizeof sid);
        memcpy(sid, msg, 28);
        sid[28] = (uint8_t)i; sid[29] = 0xd2; sid[30] = (uint8_t)(idx[i] >> 8); sid[31] = (uint8_t)idx[i];   /* fresh per signer and message */
        ok = secp256k1_musig_nonce_gen(ctx, &sn[i], &pn[i], sid, sec, &pks[i], msg, &cache, NULL);
        pnp[i] = &pn[i];
    }
    ok = ok && secp256k1_musig_nonce_agg(ctx, &an, pnp, n) && secp256k1_musig_nonce_process(ctx, &session, &an, msg, &cache, NULL);
    for (i = 0; i < n && ok; i++) {
        d2s_sec(idx[i], sec);
        ok = secp256k1_keypair_create(ctx, &kp, sec) && secp256k1_musig_partial_sign(ctx, &ps[i], &sn[i], &kp, &cache, &session);
        psp[i] = &ps[i];
    }
    ok = ok && secp256k1_musig_partial_sig_agg(ctx, sig, &session, psp, n);
    memset(sec, 0, sizeof sec);
    memset(&kp, 0, sizeof kp);
    return ok;
}

#endif

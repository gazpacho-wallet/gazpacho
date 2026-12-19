/* Test-only: a key port and a crypto port for whole-node tests (tests/node), with
 * the signing they need, kept under signer/ with the other test signing
 * (tools/signer-boundary-allowed.txt: test signing goes to signer/ test helpers).
 *
 * Keys: index i's secret is 29 zero bytes, 0x5a, then i + 1 in two bytes (big
 * endian, the low byte wrapping); epoch 0 only. The host's long-term key is
 * index NK.host_index, given only where NK.is_host(ctx) says this node is the
 * host. Never a real key: tests only. */
#ifndef GZ_SIGNER_TESTS_NODE_KEYS_H
#define GZ_SIGNER_TESTS_NODE_KEYS_H

#include "gazpacho/node.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

static struct {
    secp256k1_context *secp;
    uint32_t host_index;
    int (*is_host)(void *ctx);
} NK;

static inline void nk_sec(uint32_t index, uint8_t sec[32])
{
    memset(sec, 0, 32);
    sec[29] = 0x5a;
    sec[30] = (uint8_t)(index >> 8);
    sec[31] = (uint8_t)(index + 1);
}

/* index's compressed public key; 1, or 0 on a failure */
static inline int nk_pub_of(uint32_t index, uint8_t pub[33])
{
    uint8_t s[32];
    secp256k1_pubkey pk;
    size_t n = 33;
    nk_sec(index, s);
    return secp256k1_ec_pubkey_create(NK.secp, &pk, s) &&
           secp256k1_ec_pubkey_serialize(NK.secp, pub, &n, &pk, SECP256K1_EC_COMPRESSED);
}

/* BIP 340 by index's key, no auxiliary randomness; 1, or 0 on a failure */
static inline int nk_sign_by(uint32_t index, const uint8_t msg[32], uint8_t sig[64])
{
    uint8_t s[32];
    secp256k1_keypair kp;
    nk_sec(index, s);
    return secp256k1_keypair_create(NK.secp, &kp, s) && secp256k1_schnorrsig_sign32(NK.secp, sig, msg, &kp, NULL);
}

static inline int nk_secret(void *ctx, uint32_t epoch, uint32_t index, uint8_t sec[32])
{
    (void)ctx;
    if (epoch != 0) return 0;
    nk_sec(index, sec);
    return 1;
}

static inline int nk_pub(void *ctx, uint32_t epoch, uint32_t index, uint8_t pub[33])
{
    (void)ctx;
    return epoch == 0 && nk_pub_of(index, pub);
}

static inline int nk_host_secret(void *ctx, uint8_t sec[32])
{
    if (!NK.is_host(ctx)) return 0;
    nk_sec(NK.host_index, sec);
    return 1;
}

static inline int nk_host_pub(void *ctx, uint8_t pub[33])
{
    return NK.is_host(ctx) && nk_pub_of(NK.host_index, pub);
}

static inline int nk_crypto_sign(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64])
{
    if (host) return NK.is_host(ctx) && nk_sign_by(NK.host_index, msg, sig);
    return epoch == 0 && nk_sign_by(index, msg, sig);
}

/* The ports on cfg, with ctx (the test's node) given to each hook. */
static inline void nk_install(gz_node_config_t *cfg, void *ctx)
{
    cfg->keys.ctx = ctx;
    cfg->keys.secret = nk_secret;
    cfg->keys.pub = nk_pub;
    cfg->keys.host_secret = nk_host_secret;
    cfg->keys.host_pub = nk_host_pub;
    cfg->crypto.ctx = ctx;
    cfg->crypto.sign = nk_crypto_sign;
}

#endif

/* Test checks for tests/program/test_lobby_keys.c: test only, never shipped
 * (lobby_test_keys.h). */
#include "lobby_test_keys.h"

#include <string.h>

#include "gazpacho/wallet_keys.h"

int gzst_lk_secret_is(const secp256k1_context *ctx, const uint8_t sec[32], const uint8_t pub33[33])
{
    secp256k1_pubkey pk;
    uint8_t pub[33];
    size_t len = sizeof pub;
    return secp256k1_ec_pubkey_create(ctx, &pk, sec) &&
           secp256k1_ec_pubkey_serialize(ctx, pub, &len, &pk, SECP256K1_EC_COMPRESSED) && len == 33 &&
           memcmp(pub, pub33, 33) == 0;
}

static int master(const secp256k1_context *ctx, const uint8_t *seed, size_t seed_len, gzw_xprv *m)
{
    gzw_reason r = GZW_REASON_OK;
    return gzw_bip32_master(ctx, seed, seed_len, m, &r) == 1;
}

int gzst_lk_master_pub(const secp256k1_context *ctx, const uint8_t *seed, size_t seed_len, uint8_t pub33[33])
{
    gzw_xprv m;
    gzw_xpub p;
    int ok = master(ctx, seed, seed_len, &m) && gzw_bip32_neuter(ctx, &m, &p) == 1;
    if (ok) memcpy(pub33, p.pubkey, 33);
    else memset(pub33, 0, 33);
    gzw_wipe(&m, sizeof m);
    gzw_wipe(&p, sizeof p);
    return ok;
}

int gzst_lk_is_master_secret(const secp256k1_context *ctx, const uint8_t *seed, size_t seed_len,
                             const uint8_t sec[32])
{
    gzw_xprv m;
    int same = master(ctx, seed, seed_len, &m) && gzw_ct_equal(m.key, sec, 32);
    gzw_wipe(&m, sizeof m);
    return same;
}

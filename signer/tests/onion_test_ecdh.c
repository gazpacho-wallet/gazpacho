/* The node-key ECDH for the onion differential (onion_test_ecdh.h): test
 * only. Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers. */
#include "onion_test_ecdh.h"

#include <secp256k1_ecdh.h>

int gzst_onion_ecdh(const secp256k1_context *ctx, const uint8_t key[32], const uint8_t point[33], uint8_t ss[32])
{
    secp256k1_pubkey pk;
    if (!ctx || !key || !point || !ss || !secp256k1_ec_pubkey_parse(ctx, &pk, point, 33)) return 1;
    return secp256k1_ecdh(ctx, ss, &pk, key, NULL, NULL) ? 0 : 1;
}

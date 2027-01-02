/* The signing half of the fake host's node (signer/tests/fake_node_keys.h).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "fake_node_keys.h"
#include "superscalar/bolt11.h"

#include <string.h>

int gzst_fn_pub(const secp256k1_context *ctx, const uint8_t sec[32], uint8_t pub[33])
{
    secp256k1_pubkey pk;
    size_t n = 33;
    return secp256k1_ec_pubkey_create(ctx, &pk, sec) &&
           secp256k1_ec_pubkey_serialize(ctx, pub, &n, &pk, SECP256K1_EC_COMPRESSED);
}

static int invoice(secp256k1_context *ctx, const uint8_t sec[32], const char *network, const uint8_t payment_hash[32],
                   uint64_t amt_msat, uint32_t c, uint64_t timestamp, uint64_t expiry_s,
                   const uint8_t *description_hash, size_t meta_len, char *out, size_t cap)
{
    bolt11_invoice_t b;
    size_t i;
    if (!ctx || !sec || !network || !payment_hash || !out || timestamp > 0xffffffffu || expiry_s > 0xffffffffu ||
        c > 0x7fffffffu || meta_len > sizeof b.metadata)
        return 0;
    memset(&b, 0, sizeof b);
    for (i = 0; i + 1u < sizeof b.network && network[i]; i++) b.network[i] = network[i];
    b.amount_msat = amt_msat;
    b.has_amount = amt_msat != 0;
    b.timestamp = (uint32_t)timestamp;
    b.expiry = (uint32_t)expiry_s;
    memcpy(b.payment_hash, payment_hash, 32);
    memset(b.payment_secret, 0x5a, 32);
    b.has_payment_secret = 1;
    b.features = (uint16_t)((1u << BOLT11_FEATURE_VAR_ONION) | (1u << BOLT11_FEATURE_PAYMENT_SECRET));
    if (description_hash) {
        b.has_description_hash = 1;
        memcpy(b.description_hash, description_hash, 32);
    } else {
        memcpy(b.description, "fake node", sizeof "fake node");
    }
    if (meta_len) {
        b.has_metadata = 1;
        b.metadata_len = meta_len;
        memset(b.metadata, 0x4d, meta_len);
    }
    b.min_final_cltv_expiry = (int)c;
    if (!gzst_fn_pub(ctx, sec, b.payee_pubkey)) return 0;
    return bolt11_encode(&b, sec, ctx, out, cap) ? 1 : 0;
}

int gzst_fn_invoice(secp256k1_context *ctx, const uint8_t sec[32], const char *network, const uint8_t payment_hash[32],
                    uint64_t amt_msat, uint32_t c, uint64_t timestamp, uint64_t expiry_s,
                    const uint8_t *description_hash, char *out, size_t cap)
{
    return invoice(ctx, sec, network, payment_hash, amt_msat, c, timestamp, expiry_s, description_hash, 0, out, cap);
}

int gzst_fn_invoice_meta(secp256k1_context *ctx, const uint8_t sec[32], const char *network,
                         const uint8_t payment_hash[32], uint64_t amt_msat, uint32_t c, uint64_t timestamp,
                         uint64_t expiry_s, size_t meta_len, char *out, size_t cap)
{
    return invoice(ctx, sec, network, payment_hash, amt_msat, c, timestamp, expiry_s, NULL, meta_len, out, cap);
}

/* The signing half of the fake host's node (tests/payment/fake_node.c;
 * spec/host-node.md HN-9): test only, never shipped. Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * The fake node and the outside payees it pays sign real BOLT 11 invoices
 * with test keys. That secret-key work (the public key of a secret, the
 * invoice's signature) is made here, under signer/, so that no signing
 * symbol is used outside it (docs/notes/signer.md 7.1;
 * tools/check-signer-boundary.sh). */
#ifndef GZ_SIGNER_FAKE_NODE_KEYS_H
#define GZ_SIGNER_FAKE_NODE_KEYS_H

#include <stddef.h>
#include <stdint.h>

#include <secp256k1.h>

/* pub = the compressed public key of sec. 1 on success. */
int gzst_fn_pub(const secp256k1_context *ctx, const uint8_t sec[32], uint8_t pub[33]);

/* A BOLT 11 invoice on `network` ("bcrt", ...) for `payment_hash`, `amt_msat`
 * (0: none), min_final_cltv_expiry `c`, created at `timestamp`, expiring
 * `expiry_s` after it, with `description_hash` (32 bytes) or the description
 * "fake node" when NULL, a payment_secret, and the payee key of `sec`, signed
 * by `sec`: NUL-terminated in out. 1 on success. */
int gzst_fn_invoice(secp256k1_context *ctx, const uint8_t sec[32], const char *network, const uint8_t payment_hash[32],
                    uint64_t amt_msat, uint32_t c, uint64_t timestamp, uint64_t expiry_s,
                    const uint8_t *description_hash, char *out, size_t cap);
/* The same with `meta_len` bytes (1 to 64) of payment metadata, no description hash. */
int gzst_fn_invoice_meta(secp256k1_context *ctx, const uint8_t sec[32], const char *network,
                         const uint8_t payment_hash[32], uint64_t amt_msat, uint32_t c, uint64_t timestamp,
                         uint64_t expiry_s, size_t meta_len, char *out, size_t cap);

#endif

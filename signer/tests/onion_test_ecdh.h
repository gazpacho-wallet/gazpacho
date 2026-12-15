/* The node-key ECDH for the onion differential's C side
 * (tests/onion/onion_diff_tool.c; gate B0-9): test only, never shipped.
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The differential peels with a test node key, answering the onion's ECDH
 * port as the signer would (gz_sg_ch_onion_ecdh, signer/chan_pay.c). That
 * secret-key arithmetic is made here, under signer/, so that no secret-key
 * symbol is used outside it (docs/notes/signer.md 7.1;
 * tools/check-signer-boundary.sh). */
#ifndef GZ_SIGNER_ONION_TEST_ECDH_H
#define GZ_SIGNER_ONION_TEST_ECDH_H

#include <stdint.h>

#include <secp256k1.h>

/* ss = SHA256(compressed(point * key)), secp256k1_ecdh's default hash. 0 on
 * success, 1 if the point or the key is invalid (ss then unspecified). */
int gzst_onion_ecdh(const secp256k1_context *ctx, const uint8_t key[32], const uint8_t point[33], uint8_t ss[32]);

#endif

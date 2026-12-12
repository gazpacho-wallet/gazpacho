/* Test signing for tests/regtest/exit_regtest.c: test only, never shipped.
 *
 * The regtest drivers (exit_regtest.c, force_regtest.c) sign the factory's
 * tree, a member's payout children and the channel's test transactions with
 * the test keys of terms.md 11 (tests/tree/tree_test.h),
 * as the signer would. The key pairs and every signature are made here,
 * under signer/, so that no signing or secret-key symbol is used outside
 * it (docs/notes/signer.md 7.1; tools/check-signer-boundary.sh). The
 * driver passes each test secret once and keeps only public keys.
 */
#ifndef GZ_SIGNER_EXIT_TEST_KEYS_H
#define GZ_SIGNER_EXIT_TEST_KEYS_H

#include <stdint.h>

#include <secp256k1.h>

/* The most factory keys held: the host (index 0) and 16 members. */
#define GZST_XK_MAX 17

/* Hold factory key i (0 the host, 1.. the members) from its test secret;
 * its public key in *pk. 1 on success. */
int gzst_xk_factory(const secp256k1_context *ctx, uint32_t i, const uint8_t sk[32], secp256k1_pubkey *pk);

/* Hold member m's payout key (0-based) from its test secret. 1 on success. */
int gzst_xk_payout(const secp256k1_context *ctx, uint32_t m, const uint8_t sk[32]);

/* The host's and members [first, first + count)'s MuSig2 signature of
 * sighash, tweaked with merkle (NULL for none). 1 on success. */
int gzst_xk_sign_tree(const secp256k1_context *ctx, uint32_t first, uint32_t count, const uint8_t *merkle,
                      const uint8_t sighash[32], uint8_t sig[64]);

/* Member m's BIP 340 key-path signature of sighash with its payout key. */
int gzst_xk_sign_payout(const secp256k1_context *ctx, uint32_t m, const uint8_t sighash[32], uint8_t sig[64]);

/* The host's BIP 340 signature of sighash with its factory key alone (no
 * aggregate): the host-alone spend a node must refuse (RD2-9). */
int gzst_xk_sign_host(const secp256k1_context *ctx, const uint8_t sighash[32], uint8_t sig[64]);

/* A BIP 340 signature of sighash with the test secret sk, first plus `add`
 * (a BOLT 3 per-commitment tweak; NULL for none), then, with bip86, tweaked
 * as a BIP 86 key path (TapTweak of its x-only key, no script tree). For the
 * channel keys of tests/regtest/force_regtest.c (the HTLC-timeout's two
 * signatures and its anchor child). 1 on success. */
int gzst_xk_sign_key(const secp256k1_context *ctx, const uint8_t sk[32], const uint8_t *add, int bip86,
                     const uint8_t sighash[32], uint8_t sig[64]);

#endif

/* Test checks for tests/program/test_lobby_keys.c (G35, B0-5): test only,
 * never shipped.
 *
 * The test compares the key port's and the signer's per-lobby keys with each
 * other and with the wallet's master key. The two checks that need a secret
 * key's arithmetic (a secret's public key; the master key from the seed) are
 * made here, under signer/, so that no secret-key symbol is used outside it
 * (docs/notes/signer.md 7.1; tools/check-signer-boundary.sh). The master
 * secret never leaves this file.
 */
#ifndef GZ_SIGNER_LOBBY_TEST_KEYS_H
#define GZ_SIGNER_LOBBY_TEST_KEYS_H

#include <stddef.h>
#include <stdint.h>

#include <secp256k1.h>

/* 1 if the secret key sec's compressed public key is pub33, else 0. */
int gzst_lk_secret_is(const secp256k1_context *ctx, const uint8_t sec[32], const uint8_t pub33[33]);

/* The BIP 32 master key of the seed: its compressed public key in pub33.
 * 1 on success, else 0 with pub33 zeroed. */
int gzst_lk_master_pub(const secp256k1_context *ctx, const uint8_t *seed, size_t seed_len, uint8_t pub33[33]);

/* 1 if sec is the BIP 32 master secret of the seed, 0 if not or on failure
 * (compared in constant time). */
int gzst_lk_is_master_secret(const secp256k1_context *ctx, const uint8_t *seed, size_t seed_len,
                             const uint8_t sec[32]);

#endif

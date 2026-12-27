/* Test-only: BIP 340 signatures by fixed test secrets for the tower's
 * benchmarks (tests/tower/bench), which need valid taproot spends to time a
 * check and to send to a regtest node. Kept under signer/ with the other test
 * signing (signer.md 7.1). Built only with -DGZ_TOWER_BENCH=ON, never linked
 * into a product and never shipped. TEST KEYS ONLY. */
#ifndef GZ_SIGNER_TESTS_BENCH_KEYS_H
#define GZ_SIGNER_TESTS_BENCH_KEYS_H

#include <stdint.h>

/* The x-only public key of test secret sk: untweaked (tweak32 NULL), or the
 * BIP 341 output key P + tweak32·G (tweak32 = hash_TapTweak(P || root)
 * computed by the caller). *parity gets the output key's parity (may be
 * NULL). 0, or -1. */
int bk_xonly(const uint8_t sk[32], const uint8_t *tweak32, uint8_t xonly[32], int *parity);

/* BIP 340 over a 32-byte digest by sk, untweaked or tweaked as above;
 * fresh aux_rand. 0, or -1 with sig zeroed. */
int bk_sign(const uint8_t sk[32], const uint8_t *tweak32, const uint8_t digest[32], uint8_t sig[64]);

#endif

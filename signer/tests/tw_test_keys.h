/* Test-only: a member's tower requests signed by a fixed test secret, for the
 * tower's own tests (tests/tower), which play many members against one
 * engine. Kept under signer/ with the other test signing (signer.md 7.1;
 * tools/signer-boundary-allowed.txt). The real session keys are the wallet
 * signer's (gz_sg_tw_session_sign; signer-process.md 5.9) and are never
 * imported; this library exists only for tests and is never shipped.
 * TEST KEYS ONLY. */
#ifndef GZ_SIGNER_TESTS_TW_TEST_KEYS_H
#define GZ_SIGNER_TESTS_TW_TEST_KEYS_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/signer_tower.h"

/* BIP 340 by test secret sk over TH(tag(kind), pre), for the five session
 * kinds at their exact lengths only; fresh aux_rand. 0, or -1 with sig
 * zeroed. */
int twtk_session_sign(const uint8_t sk[32], gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64]);

#endif

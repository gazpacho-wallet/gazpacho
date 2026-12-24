/* TEST ONLY: the member's sweep signed with a test secret, behind the
 * proposed purpose's check. Never shipped, never in a release program.
 *
 * Signer purpose 0x0612 (the member's to_local and second-stage sweeps,
 * docs/notes/signer-process.md 5.8) is RESERVED: the signer's allow list
 * does not grow without the owner's yes (D-sweeps-1, [OPTIONS][CRITICAL]).
 * Until then the sweep engine (core/exit/exit_sweep.h), its construction
 * (wallet/sweep) and their tests sign through this hook, which exists only
 * in test builds: its library is linked by tests only, and its one entry
 * point is compiled only with GZ_SWEEP_TEST_HOOK, which only this library's
 * target defines (tests/program/release_build.py keeps every test library
 * out of the release programs).
 *
 * It signs exactly what the proposed purpose would sign and nothing wider:
 * gzs_check (wallet/sweep) first, with the destinations and the rate
 * ceiling passed as the signer's own; any refusal signs nothing. The key is
 * the member's delayed key at the commitment's per-commitment point,
 * basepoint secret + SHA256(pcp || basepoint) (BOLT 3), made and wiped here
 * under signer/ (docs/notes/signer.md 7.1). */
#ifndef GZ_SIGNER_SWEEP_TEST_HOOK_H
#define GZ_SIGNER_SWEEP_TEST_HOOK_H

#include <stdint.h>
#include <secp256k1.h>
#include "gazpacho/wallet_sweep.h"

/* Check `tx` against the proposed purpose and, if it passes, sign every
 * input with the delayed key and put the signatures in. `delayed_secret` is
 * the member's delayed basepoint secret (a test secret; its public key must
 * be st->member.delayed). Returns GZS_OK, the check's GZS_E_REFUSED with
 * `why`, GZS_E_KEY, or GZS_E_ARG. */
gzs_err_t gzst_sweep_sign_test_only(const secp256k1_context *ctx, const gz_ch_state_t *st,
                                    const uint8_t delayed_secret[32], gzt_tx *tx, const uint8_t (*dest)[34],
                                    uint32_t n_dest, uint64_t max_feerate, gzs_why_t *why);

#endif

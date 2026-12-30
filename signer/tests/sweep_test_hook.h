/* TEST ONLY: the member's sweep signed by the signer's own operation for
 * purpose 0x0612, which is OFF. Never shipped, never in a release program.
 *
 * Signer purpose 0x0612 (the member's to_local and second-stage sweeps,
 * docs/notes/signer-process.md 5.8) is RESERVED: the owner has not allowed
 * it (D-sweeps-1, [OPTIONS][CRITICAL]). The shipped signer's entry,
 * gz_sg_ch_sweep, refuses every request (signer/chan_sweep.c). The operation
 * behind that refusal is compiled only into this test library, under the
 * name gzst_sg_ch_sweep, with GZ_SWEEP_TEST_HOOK, which only this library's
 * target and the white-box test test_signer_msweep define
 * (tests/program/release_build.py keeps every test library out of the
 * release programs; ctest signer_msweep_off_guard reads the shipped
 * library's symbols).
 *
 * This header is the sweep engine's and its regtest drivers' way to that
 * operation: a real signer (gz_signer_t, a member's, with the seed of the
 * test words) whose record of one channel's completed own commitment is put
 * in by gzst_sweep_signer_own_done. The drivers' channels are built with the
 * test keys of terms.md 11, not by two signers in a round, so that record
 * stands in for gz_sg_ch_complete; signer/tests/test_signer_msweep.c runs
 * the operation on records the real channel operations made. Everything the
 * operation judges by is then the signer's own (chan_sweep.c): the state it
 * recorded, the delay it computes from it, its own receive mark and pins,
 * its own fee ceiling and absolute fee limit, the script and the key it
 * derives from its seed. The request names the channel's handle, the own
 * commitment's number, the unsigned sweep and the destination's receive
 * index; nothing else. */
#ifndef GZ_SIGNER_SWEEP_TEST_HOOK_H
#define GZ_SIGNER_SWEEP_TEST_HOOK_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>
#include "gazpacho/signer.h"
#include "gazpacho/signer_channel.h"
#include "gazpacho/wallet_keys.h"
#include "gazpacho/wallet_sweep.h"

#define GZST_SWEEP_GAP GZ_SG_SWEEP_GAP                        /* the index is below the signer's own mark + 20 */
#define GZST_SWEEP_INDEX_CAP GZ_SG_SWEEP_INDEX_CAP_DEFAULT    /* the default absolute bound on the index */
#define GZST_SWEEP_C 1u                                       /* the channel index of the test channel's keys */

typedef struct {
    gz_signer_t *sg;                  /* the real signer (its own memory, from malloc) */
    uint8_t seed[64];                 /* SECRET: the test words' seed, for the signer's seed source */
    uint64_t rnd;                     /* the test random port's state */
} gzst_sweep_signer_t;

/* Start the test signer: a member's signer on `net` with the seed of the
 * BIP 39 words `phrase` (no passphrase), its sweep ceiling pol->max_feerate
 * and absolute fee limit pol->max_fee (both above 0, each within the
 * signer's compiled bound, or GZS_E_ARG), and its index cap (0: the
 * default). */
gzs_err_t gzst_sweep_signer_init_words(gzst_sweep_signer_t *sg, const secp256k1_context *ctx, const char *phrase,
                                       gzw_network net, const gzs_policy_t *pol, uint32_t index_cap);

/* The delayed-payment basepoint this signer derives for the test channel:
 * the member's commitment must carry it, or the signer's key does not sign
 * its outputs. */
gzs_err_t gzst_sweep_signer_delayed(const gzst_sweep_signer_t *sg, uint8_t delayed[33]);

/* Stands for gz_sg_ch_complete: the signer completed its own commitment n of
 * channel `handle` (1 to GZ_SG_CH_MAX) on state `st` (the member's side) and
 * keeps the state. GZS_E_KEY unless st->member.delayed is this signer's own
 * basepoint. A later n replaces an earlier one; the number never goes back. */
gzs_err_t gzst_sweep_signer_own_done(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, const gz_ch_state_t *st);

/* Stands for the first round of a factory this wallet joined (round.c, P-4):
 * the signer pinned receive index `index` as a payout index, so its own
 * receive mark is at least index + 1. */
gzs_err_t gzst_sweep_signer_payout_pin(gzst_sweep_signer_t *sg, uint32_t index);

/* Stands for a wallet restored from its words: the signer is frozen (a
 * restore's signer), and signs no sweep. */
gzs_err_t gzst_sweep_signer_freeze(gzst_sweep_signer_t *sg);

/* The signer's own receive mark. */
uint32_t gzst_sweep_signer_mark(const gzst_sweep_signer_t *sg);

/* The receive script m/86'/coin'/0'/0/index of the wallet whose BIP 39 words
 * are `phrase` (no passphrase) on `net`, from the words alone: what a wallet
 * restored from them derives. Test only; the seed stays under signer/
 * (tools/check-signer-boundary.sh). */
gzs_err_t gzst_words_receive(const secp256k1_context *ctx, const char *phrase, gzw_network net, uint32_t index,
                             uint8_t spk[34]);

/* The request: the signer's operation on `tx` (its unsigned bytes) and, if
 * it signs, the signatures put into `tx`. Returns GZS_OK, GZS_E_REFUSED with
 * `why`, GZS_E_KEY, or GZS_E_ARG. */
gzs_err_t gzst_sweep_sign_test_only(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, gzt_tx *tx,
                                    uint32_t wallet_index, gzs_why_t *why);

void gzst_sweep_signer_wipe(gzst_sweep_signer_t *sg);

#endif

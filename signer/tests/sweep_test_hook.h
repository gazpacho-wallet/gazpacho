/* TEST ONLY: the member's sweep signed with a test seed, behind the
 * proposed purpose's check. Never shipped, never in a release program.
 *
 * Signer purpose 0x0612 (the member's to_local and second-stage sweeps,
 * docs/notes/signer-process.md 5.8) is RESERVED: the signer's allow list
 * does not grow without the owner's yes (D-sweeps-1, [OPTIONS][CRITICAL]).
 * Until then the sweep engine (core/exit/exit_sweep.h), its construction
 * (wallet/sweep) and their tests sign through this hook, which exists only
 * in test builds: its library is linked by tests only, and its entry points
 * are compiled only with GZ_SWEEP_TEST_HOOK, which only this library's
 * target defines (tests/program/release_build.py keeps every test library
 * out of the release programs).
 *
 * It models the narrowed purpose (fix round 1 of #410, D-sweeps-1): the
 * request names only the channel's handle, the own commitment's number, the
 * unsigned sweep, the destination's receive index and the receive mark the
 * program reports. EVERYTHING the check judges by is the signer's own:
 *   - the channel state: the one the signer recorded when it completed its
 *     own commitment n of that channel (gzst_sweep_signer_own_done stands
 *     for that completion; the real 1.0 keeps it beside sg_ch_t's own_done):
 *     a request for another number, or an unknown handle, is refused, and a
 *     sweep built from any other state spends outputs the signer does not
 *     recompute (GZS_WHY_INPUT);
 *   - the fee: at most ceil(max_feerate x vsize / 1000) AND at most max_fee,
 *     both from the signer's own policy set when it starts;
 *   - the destination: the BIP 86 key-path script of m/86'/coin'/0'/0/index
 *     derived here from the seed, with the index below the signer's own
 *     index cap, below the reported mark + GZST_SWEEP_GAP (the wallet's gap
 *     window, as host_sweep's D38), and equal to the channel's pin once one
 *     sweep was signed (the first signature pins it: one address per
 *     channel, exit.md 3.4 "One allocator", register row 89).
 * Any refusal signs nothing and changes nothing. The key is the member's
 * delayed key at the commitment's per-commitment point, basepoint secret +
 * SHA256(pcp || basepoint) (BOLT 3), made and wiped here under signer/
 * (docs/notes/signer.md 7.1). */
#ifndef GZ_SIGNER_SWEEP_TEST_HOOK_H
#define GZ_SIGNER_SWEEP_TEST_HOOK_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>
#include "gazpacho/wallet_keys.h"
#include "gazpacho/wallet_sweep.h"

#define GZST_SWEEP_GAP 20u            /* the receive chain's gap: the index is below the reported mark + 20 */
#define GZST_SWEEP_INDEX_CAP 1000u    /* the default absolute bound on the index */
#define GZST_SWEEP_CHANNELS 4u

typedef struct {
    int used;
    uint32_t handle;
    uint64_t n;                       /* the own commitment completed */
    gz_ch_state_t st;                 /* its state, as the signer recorded it */
    uint8_t delayed_secret[32];       /* SECRET: stands for the signer's own derivation of the basepoint secret */
    int pinned;
    uint32_t pin;                     /* the destination index of the first sweep signed */
} gzst_sweep_ch_t;

typedef struct {
    const secp256k1_context *ctx;
    gzw_xprv master;                  /* SECRET: the seed's master key (a test seed) */
    gzw_network net;
    gzs_policy_t pol;                 /* the signer's own fee ceilings */
    uint32_t index_cap;
    gzst_sweep_ch_t ch[GZST_SWEEP_CHANNELS];
} gzst_sweep_signer_t;

/* Start the test signer: its seed (16 to 64 bytes), network, policy (both
 * ceilings above 0) and index cap (0: GZST_SWEEP_INDEX_CAP). */
gzs_err_t gzst_sweep_signer_init(gzst_sweep_signer_t *sg, const secp256k1_context *ctx, const uint8_t *seed,
                                 size_t seed_len, gzw_network net, const gzs_policy_t *pol, uint32_t index_cap);

/* The signer completed its own commitment n of channel `handle` on state
 * `st` (the member's side): it keeps the state. `delayed_secret` must be the
 * secret of st->member.delayed. A later n replaces an earlier one. */
gzs_err_t gzst_sweep_signer_own_done(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, const gz_ch_state_t *st,
                                     const uint8_t delayed_secret[32]);

/* As gzst_sweep_signer_init, the seed from BIP 39 words (no passphrase). */
gzs_err_t gzst_sweep_signer_init_words(gzst_sweep_signer_t *sg, const secp256k1_context *ctx, const char *phrase,
                                       gzw_network net, const gzs_policy_t *pol, uint32_t index_cap);

/* The receive script m/86'/coin'/0'/0/index of the wallet whose BIP 39 words
 * are `phrase` (no passphrase) on `net`, from the words alone: what a wallet
 * restored from them derives. Test only; the seed stays under signer/
 * (tools/check-signer-boundary.sh). */
gzs_err_t gzst_words_receive(const secp256k1_context *ctx, const char *phrase, gzw_network net, uint32_t index,
                             uint8_t spk[34]);

/* The script the signer pays for `index` (what the wallet also derives). */
gzs_err_t gzst_sweep_signer_dest(const gzst_sweep_signer_t *sg, uint32_t index, uint8_t spk[34]);

/* The request: check `tx` against the narrowed purpose and, if it passes,
 * sign every input with the delayed key and put the signatures in. Returns
 * GZS_OK, GZS_E_REFUSED with `why`, GZS_E_KEY, or GZS_E_ARG. */
gzs_err_t gzst_sweep_sign_test_only(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, gzt_tx *tx,
                                    uint32_t wallet_index, uint32_t reported_mark, gzs_why_t *why);

void gzst_sweep_signer_wipe(gzst_sweep_signer_t *sg);

#endif

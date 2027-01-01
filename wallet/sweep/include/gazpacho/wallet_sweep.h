/* The member's sweep transactions after leaving alone (spec/exit.md 6.3
 * step 7; docs/design-2026-12/UPSTREAM-COMPARE.md X-9, X-10). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * Three things, all without a secret key:
 *   1. gzs_items: the outputs of the member's own commitment that are its
 *      alone after their delay, with what spends them: the delayed to_local
 *      (P2TR, internal key NUMS, leaves {delay, revoke}: spent by the delay
 *      leaf, control block 65 bytes) and output 0 of each of that
 *      commitment's HTLC transactions (P2TR, internal key the revocation
 *      key, one delay leaf: control block 33 bytes). Each recomputed from
 *      the state and checked against the output it spends.
 *   2. gzs_build: one sweep of any of them, version 2, locktime 0, each
 *      input's nSequence its delay, one output to the destination, the fee
 *      taken from the swept value, and each input's BIP 341 script-path
 *      signature hash (SIGHASH_DEFAULT). wallet/tx's gzt_tx carries it (the
 *      channel's own transaction type holds two inputs only).
 *   3. gzs_check: THE PROPOSED SIGNER PURPOSE 0x0612 (D-sweeps-1,
 *      [OPTIONS][CRITICAL], not in the signer: its allow list does not grow
 *      without the owner's yes). What a signer would sign, and nothing
 *      wider, judged against the SIGNER'S OWN records and policy only
 *      (fix round 1: nothing in it comes from the request): every input is
 *      the to_local output of this member's own completed commitment,
 *      rebuilt from the state the signer itself recorded for it, or output
 *      0 of one of that commitment's HTLC transactions, each recomputed
 *      here; no input twice; each nSequence equal to that output's delay;
 *      version 2, locktime 0, empty scriptSigs; exactly one output, paying
 *      the one script the signer derived itself from its own receive chain
 *      (the index bounded by the signer's own mark: signer/chan_sweep.c), at
 *      least 330 sat; a fee above 0, at most the signer's own max rate
 *      times the sweep's signed size AND at most the signer's own absolute
 *      fee ceiling. The signer's operation (signer/chan_sweep.c, purpose
 *      0x0612, off: compiled only into tests) signs only what this passes.
 *   4. gzs_pays_own: whether a transaction that spent one of the outputs
 *      pays only this wallet's own receive chain (another copy of this
 *      wallet swept it: the engine's spender_ours).
 *
 * The weights here are exact for the signed form (one 64-byte signature
 * per input, SIGHASH_DEFAULT) and are the figures the engine
 * (core/exit/exit_sweep.h) prices with. */
#ifndef GAZPACHO_WALLET_SWEEP_H
#define GAZPACHO_WALLET_SWEEP_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>
#include "gazpacho/channel.h"
#include "gazpacho/exit_sweep.h"
#include "gazpacho/wallet_tx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZS_OK = 0,
    GZS_E_ARG,          /* NULL, a count out of range, a commitment that is not the member's own */
    GZS_E_KEY,          /* a key or tweak failed */
    GZS_E_MISMATCH,     /* a recomputed script differs from the output it would spend */
    GZS_E_REFUSED       /* gzs_check: not a sweep the purpose allows (see `why`) */
} gzs_err_t;

/* Why gzs_check refused (one reason: the first found, in this order). */
typedef enum {
    GZS_WHY_NONE = 0,
    GZS_WHY_SHAPE,      /* no input, more than GZ_XSW_MAX_ITEMS, or not exactly one output */
    GZS_WHY_VERSION,    /* version is not 2 */
    GZS_WHY_LOCKTIME,   /* locktime is not 0 */
    GZS_WHY_SCRIPTSIG,  /* an input carries a scriptSig */
    GZS_WHY_INPUT,      /* an input is not one of the member's own delayed outputs of that commitment */
    GZS_WHY_TWICE,      /* one output spent twice */
    GZS_WHY_SEQUENCE,   /* an input's nSequence is not its output's delay */
    GZS_WHY_DEST,       /* the output pays a script the signer did not derive */
    GZS_WHY_DUST,       /* the output is below 330 sat */
    GZS_WHY_FEE,        /* no fee, or a fee above the signer's max_feerate times the signed size */
    GZS_WHY_FEE_ABS,    /* a fee above the signer's own absolute fee ceiling */
    GZS_WHY_CHANNEL,    /* the hook: no record of a completed own commitment for this channel and number */
    GZS_WHY_INDEX,      /* the hook: a destination index past the signer's cap, the gap window, or its pin */
    GZS_WHY_FEE_INPUT,  /* a fee above GZ_XSW_FEE_INPUT_MAX sat for each input (compiled in) */
    GZS_WHY_FEE_SHARE,  /* a fee above one part in GZ_XSW_FEE_VALUE_PART of the swept value (compiled in) */
    GZS_WHY_OUTPUTS     /* the recorded state has more swept outputs than a channel holds (GZ_XSW_CHANNEL_OUTPUTS) */
} gzs_why_t;

/* The signer's own policy for 0x0612 (from its settings, never from a request). */
typedef struct {
    uint64_t max_feerate;  /* sat/kvB: the sweep ceiling */
    uint64_t max_fee;      /* sat: the absolute fee ceiling */
} gzs_policy_t;

#define GZS_SWEEP_VERSION 2u
#define GZS_TO_LOCAL_CONTROL 65u   /* 0xc0|parity, NUMS, the revoke leaf's hash */
#define GZS_SECOND_CONTROL 33u     /* 0xc0|parity, the revocation key */

typedef struct {
    gz_xsw_item_t core;            /* kind, outpoint, value, csv, weight: what the engine needs */
    uint8_t spk[34];               /* the output it spends */
    gz_ch_script_t leaf;           /* the delay leaf it spends by */
    uint8_t leaf_hash[32];
    uint8_t control[65];
    uint8_t control_len;
} gzs_item_t;

/* The member's own commitment's swept outputs: its to_local (if it has one)
 * first, then output 0 of each HTLC transaction in `htlc` (from
 * gz_ch_build_htlc_txs on the same commitment; n_htlc may be 0). `own` must
 * be the member's side (GZ_CH_SIDE_MEMBER) of `st`. */
gzs_err_t gzs_items(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *own,
                    const gz_ch_htlc_tx_t *htlc, uint32_t n_htlc, gzs_item_t *out, uint32_t cap, uint32_t *n);

/* The weight an item's input adds to a sweep (signed form). */
uint32_t gzs_input_weight(uint8_t leaf_len, uint8_t control_len);

/* The sweep of the items in `mask` (bit i: items[i]), in item order, paying
 * sum - fee to `dest` (34 bytes, a P2TR script). `spent` receives the outputs
 * spent (one per input), `sighash` each input's script-path hash. The
 * witness of each input is [64 zero bytes, leaf, control]: gzs_attach puts
 * the signature in. GZS_E_ARG when sum - fee < 330 or fee is 0. */
gzs_err_t gzs_build(const gzs_item_t *items, uint32_t n_items, uint32_t mask, const uint8_t dest[34], uint64_t fee,
                    gzt_tx *tx, gzt_spent_output *spent, uint8_t (*sighash)[32]);

/* BIP 341 script-path signature hash (key version 0, no code separator, no
 * annex) of input `in` with SIGHASH_DEFAULT. */
gzs_err_t gzs_sighash(const gzt_tx *tx, const gzt_spent_output *spent, uint32_t in, const uint8_t leaf_hash[32],
                      uint8_t out[32]);

/* Put a 64-byte signature in input `in` (its witness built by gzs_build). */
gzs_err_t gzs_attach(gzt_tx *tx, uint32_t in, const uint8_t sig[64]);

/* The proposed purpose 0x0612 (D-sweeps-1): GZS_OK only for a sweep it
 * allows, else GZS_E_REFUSED with `why`. Besides the policy's two limits it
 * holds every sweep to the limits compiled in (exit_sweep.h, THE FEE LIMITS
 * COMPILED IN): at most GZ_XSW_FEE_INPUT_MAX sat an input, at most a quarter
 * of the swept value, and a state of at most GZ_XSW_CHANNEL_OUTPUTS swept
 * outputs; so all the sweeps of one commitment together pay at most
 * GZ_XSW_FEE_CHANNEL_MAX sat, whatever the policy and however many are asked. `st` is the state the SIGNER
 * recorded for its own completed commitment (never a request's), `dest` the
 * one script it derived itself, `pol` its own policy. On GZS_OK,
 * `matched[j]` is the item input j spends (cap GZ_XSW_MAX_ITEMS). */
gzs_err_t gzs_check(const secp256k1_context *ctx, const gz_ch_state_t *st, const gzt_tx *tx, const uint8_t dest[34],
                    const gzs_policy_t *pol, gzs_item_t *matched, gzs_why_t *why);

/* 1 if `spender` has at least one output and every output pays one of the
 * `n_own` scripts of this wallet's own receive chain (the gap window the
 * wallet watches); 0 otherwise (anyone else: a counterparty's claim, a
 * penalty). */
int gzs_pays_own(const gzt_tx *spender, const uint8_t (*own)[34], uint32_t n_own);

#ifdef __cplusplus
}
#endif

#endif

/* The channel half of leaving alone, and the member's payment claims
 * (spec/exit.md 6.1, 6.3, P-1; spec/channel.md 4.4, 5.1, 5.3, 13.1;
 * docs/SLICE-2-PLAN.md SL2-D3a, SL2-D3b). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 *   The trigger (P-1, `payment_on_chain`): an incoming payment whose secret
 *   the member released (its fulfil in the log) that the host has not
 *   removed from the member's latest commitment by go_on_chain_by(h) =
 *   h - (B - 1) - (n + 1)·A - M = cltv_expiry - min_expiry_delta starts the
 *   member leaving alone: past h the host could take the payment back by its
 *   timeout path.
 *
 *   The package (SL2-D3a, after P4's tree path): the member's latest
 *   complete commitment, with its aggregated signature, and its anchor-only
 *   child (4.4); then (SL2-D3b) per released payment still on that
 *   commitment, its HTLC-success transaction (5.1: the host's signature
 *   from the host's commitment_signed, the member's, the preimage) and its
 *   anchor-only child (5.3). Never before the leaf transaction is buried
 *   (the commitment spends it), and never by a side proven behind (12.2).
 *
 * The signatures are the signer's (gz_sg_ch_sign_own); this file checks
 * each before it puts it in. Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_CHANNEL_CLAIM_H
#define GAZPACHO_CHANNEL_CLAIM_H

#include "gazpacho/channel_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZ_CHCL_OK = 0,
    GZ_CHCL_E_ARG,      /* not a member's channel, or no complete commitment */
    GZ_CHCL_E_PATH,     /* the tree path is not done: the leaf transaction is not buried (P4) */
    GZ_CHCL_E_BEHIND,   /* proven behind (12.2): its latest commitment may be revoked */
    GZ_CHCL_E_STATE,    /* the saved commitment does not build to its saved txid */
    GZ_CHCL_E_SIG       /* a signature that does not verify */
} gz_chcl_err_t;

/* ---- the trigger ---- */

typedef struct {
    uint8_t htlc;                    /* its index in the member's latest commitment's state */
    uint64_t amount;
    uint32_t cltv_expiry;            /* h */
    uint32_t go_on_chain_by;         /* h - min_expiry_delta */
    uint8_t preimage[32];
} gz_chcl_due_t;

/* The released payments still on the member's latest commitment, into
 * out[0 .. cap); returns how many. *due: 1 when the tip has reached the
 * earliest go_on_chain_by among them (payment_on_chain). */
uint32_t gz_chcl_released(const gz_che_t *e, uint32_t tip, gz_chcl_due_t *out, uint32_t cap, int *due);

/* ---- the package ---- */

typedef struct {
    gz_ch_tx_t tx;                   /* signed */
    uint8_t txid[32];
    uint64_t amount;                 /* the payment, on the HTLC transaction's output 0 */
    gz_ch_tx_t child;                /* its anchor-only child, signed */
    uint64_t child_vsize;
} gz_chcl_claim_t;

typedef struct {
    gz_ch_tx_t commitment;           /* signed: the funding output's key path */
    uint8_t txid[32];
    uint64_t to_local;               /* the member's balance output (W_host delayed), 0 none */
    gz_ch_tx_t child;                /* the commitment's anchor-only child, signed */
    uint64_t child_vsize;
    uint32_t n_claim;
    gz_chcl_claim_t claim[GZ_CH_MAX_HTLC];
} gz_chcl_pkg_t;

/* The signer's part (gz_sg_ch_sign_own's output, field for field). */
typedef struct {
    uint8_t child_sig[64];
    uint32_t n_htlc;
    uint8_t has_sig[GZ_CH_MAX_HTLC];
    uint8_t htlc_sig[GZ_CH_MAX_HTLC][64];
    uint8_t htlc_child_sig[GZ_CH_MAX_HTLC][64];
} gz_chcl_sigs_t;

/* Builds the package from the engine's saved state (S2: own_state,
 * own_sig, own_txid, own_htlc_sig) and the released preimages in its log.
 * `path_buried`: P4's tree path is done (the leaf transaction has its
 * burial). Every released payment with an output on the commitment is
 * claimed: a missing or failing signature for one refuses the whole package
 * (GZ_CHCL_E_SIG), never an OK without that claim. `sc` is work space (no static storage). */
typedef struct {
    gz_ch_commit_t c;
    gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
} gz_chcl_scratch_t;
gz_chcl_err_t gz_chcl_package(const gz_che_t *e, int path_buried, const gz_chcl_sigs_t *sigs, gz_chcl_pkg_t *out,
                              gz_chcl_scratch_t *sc);

#ifdef __cplusplus
}
#endif

#endif

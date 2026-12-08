/* The signer's channel keys and secrets (spec/channel.md 3.1 to 3.3,
 * spec/exit.md CH-18 and CH-OP-3, docs/notes/keys.md 12; SL2-B2).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Every key is derived from the seed, hardened at every step, in the
 * signer's current restore epoch only, and wiped before the call returns;
 * only public keys and per-commitment points leave the signer, with one
 * exception, the host's random per-commitment secret, which the host's own
 * journal keeps (CH-OP-3). No operation here signs: the HTLC signatures,
 * nonces and completion come with the update protocol (SL2-B3, SL2-B4a1),
 * where the journal fixes one commitment per number (CN-13).
 *
 *   m/254315617'/net'/4'/epoch'/c'/0'  member delayed_payment_basepoint
 *                                 /1'  member htlc_basepoint
 *                                 /2'  member anchor key A_m
 *                                 /3'  member per-commitment base (pcs_seed's input; never returned)
 *   m/254315617'/net'/5'/epoch'/c'     member revocation_basepoint (CH-18's own family)
 *   m/254315617'/net'/6'/epoch'/c'/0'..3'  host delayed, htlc, anchor A_h, payment basepoint
 *   m/254315617'/net'/7'/epoch'/c'     host revocation_basepoint
 *
 * The C12 exceptions of keys.md 12.2 (an earlier epoch's branch 5' for a
 * penalty, and the sweep of a confirmed commitment after a restore) are not
 * here: every operation refuses any epoch but the current one, and refuses
 * while frozen. They come with the penalties (SL2-B6) and the restore
 * (SL2-B8). */
#ifndef GAZPACHO_SIGNER_CHANNEL_H
#define GAZPACHO_SIGNER_CHANNEL_H

#include "gazpacho/channel.h"
#include "gazpacho/signer.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The largest commitment number: BOLT 3's index space, 2^48 - 1. */
#define GZ_SG_CH_MAX_N 0xFFFFFFFFFFFFull

/* This signer's basepoints for its channel index `c` (1 to 2^31 - 1, keys.md
 * 12.2) in the current epoch, as compressed public keys: on a member the
 * revocation (5'), delayed (/0'), HTLC (/1') and anchor (/2') keys, with
 * `payment` zeroed (the member's output is its CH-16 key, not a basepoint);
 * on a host the same from 7' and 6', and its static payment basepoint (/3').
 *   - a live signer, `out`, c in range                         GZ_SG_E_ARG
 *   - not frozen (C12, R3)                                     GZ_SG_E_EPOCH
 *   - the seed source has a seed                               GZ_SG_E_NO_SEED
 *   - an invalid child anywhere on the paths (BIP 32's rare
 *     case): refused, never skipped to another key             GZ_SG_E_INTERNAL */
gz_sg_err_t gz_sg_ch_basepoints(gz_signer_t *sg, uint32_t c, gz_ch_basepoints_t *out);

/* The member's per-commitment point n (0 to GZ_SG_CH_MAX_N) of its channel
 * `c` funded by (funding_txid, vout): BOLT 3's shachain secret at index
 * 2^48 - 1 - n from
 *   pcs_seed = TH("gazpacho/chan-pcs", s3 || funding_txid || u32le(vout)),
 * s3 the secret key at 4'/epoch'/c'/3' (keys.md 12.3), times G. The seed and
 * the secret are wiped; only the point leaves. Member only  GZ_SG_E_KIND. */
gz_sg_err_t gz_sg_ch_member_point(gz_signer_t *sg, uint32_t c, const uint8_t funding_txid[32], uint32_t vout,
                                  uint64_t n, uint8_t point[33]);

/* The host's next per-commitment secret, random (CH-OP-3): 32 bytes from the
 * random port (GZ_RANDOM_SECRET), drawn again in BIP 340's rare invalid case,
 * and its point. The host journals the secret (`local_secret`) before it
 * sends the point. Host only                                  GZ_SG_E_KIND. */
gz_sg_err_t gz_sg_ch_host_secret(gz_signer_t *sg, uint8_t secret[32], uint8_t point[33]);

/* CH-23 and 3.3: GZ_SG_OK when `secret` is a valid scalar whose point is
 * `point` (the host's per-commitment point the member holds for that
 * number); GZ_SG_E_SECRET otherwise. Either role. */
gz_sg_err_t gz_sg_ch_check_secret(gz_signer_t *sg, const uint8_t point[33], const uint8_t secret[32]);

#ifdef __cplusplus
}
#endif

#endif

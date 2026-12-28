/* TEST BUILDS ONLY: a stand-in tree hold for the channel tests' stand-in
 * leaves (tests/channel/ch_world.h) and the test program's stand-in opening
 * (program/chan_signer.c, CHP_CMD_OPEN). Never linked into a release
 * program (tests/program/release_build.py refuses the name).
 *
 * [MILESTONE-ONLY] MT-54, The stand-in hold. Here: until the opening runs
 * inside the creation round (SL2-B9 B9-5), the test channels are opened on
 * a stand-in kickoff and leaf that no proposal names, so the test builds
 * hold that one pair, taken from the node's bytes, for the bind's TH-4
 * check. Real 1.0: every hold built by gz_sg_tree_hold from the round's
 * proposal and terms (docs/notes/d2-open.md 7), and this library deleted.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#ifndef GAZPACHO_SIGNER_STANDIN_HOLD_H
#define GAZPACHO_SIGNER_STANDIN_HOLD_H

#include "gazpacho/signer_channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Hold the stand-in pair (kickoff, leaf) under `slot`'s scope: the other
 * side's factory key `other_factory`, this signer's own from the slot. The
 * pair gets the next member position of the scope's stand-in hold (or its
 * position if already held), returned in *member; on a member signer that
 * position becomes its own leaf. GZ_SG_E_ARG for bytes that do not parse,
 * GZ_SG_E_SLOT for an unknown slot or no room. `member_K` (NULL on a host):
 * the member's receive key of the test channel, a stand-in for the key of
 * the payout script a real hold derives (A5, CH-16). */
gz_sg_err_t gz_sg_test_hold_standin(gz_signer_t *sg, const gz_sg_slot_t *slot, const uint8_t other_factory[33],
                                    const uint8_t *kickoff, size_t kickoff_len, const uint8_t *leaf, size_t leaf_len,
                                    const uint8_t *member_K, uint32_t *member);

/* The balance rule's two limits for the tests' funded channels (A5,
 * signer-process.md 5.10 P-5, 5.11 C3): `cap` sat in place of
 * UNPROTECTED_MAX (0: the shipped one again), and with `opening` a
 * commitment 0 of any balance and payments. The derivation of every later
 * balance and CH-14 stay as they are. [MILESTONE-ONLY] MT-54, with this library: until the
 * signer's page raises the cap (S1-11) and a splice funds a channel. */
void gz_sg_test_balance(gz_signer_t *sg, uint64_t cap, int opening);

#ifdef __cplusplus
}
#endif

#endif

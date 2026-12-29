/* TEST BUILDS ONLY: the stand-ins of CHP_CMD_OPEN's stand-in channel, over
 * the production channel port (chan_port.c; SL2-B9 piece B9-4). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * Stand-ins until the opening runs inside the creation round (SL2-B9 B9-5):
 * the member's payout_script is BIP 86 of its own factory key and its CH-16
 * receive key K is its delayed basepoint for channel index c + 100, as
 * tests/channel/ch_world.h makes them; and the stand-in leaf is held for the
 * bind's TH-4 check ([MILESTONE-ONLY] MT-54).
 *
 * Both stand-ins are test-build only (G35, B0-5; revlkb Low 2): this file is
 * compiled into the test libraries alone (program/CMakeLists.txt), and the
 * tripwire below stops it from reaching a release build while they stand.
 * The production port (chan_port.c) has neither: K from the receive
 * allocator and the slot's own payout_script, never the factory key
 * (docs/notes/lobby-keys-check.md 6, P-2 and P-3). */
#ifndef GZP_TEST_BUILD
#error "program/chan_signer.c carries the K and payout_script stand-ins: test builds only (lobby-keys-check.md 6, P-2, P-3)"
#endif
#include "chan_signer.h"

#include "standin_hold.h"   /* signer/tests: test builds only, [MILESTONE-ONLY] MT-54 */

#include <string.h>

/* K at c + 100 (recorded for the slot's scope first: the register, B9-4) and BIP 86 of the factory key. */
static int standin_keys(const secp256k1_context *secp, gz_signer_t *sg, const gz_sg_slot_t *slot,
                        const uint8_t factory[33], uint32_t c, uint8_t member_K[33], uint8_t payout[34])
{
    gz_ch_basepoints_t k;
    if (c >= 0x80000000u - 100u || gz_sg_ch_index(sg, slot, c + 100u) != GZ_SG_OK ||
        gz_sg_ch_basepoints(sg, slot->scope, c + 100u, &k) != GZ_SG_OK)
        return -1;
    memcpy(member_K, k.delayed, 33);
    return gz_ch_bip86_script(secp, factory, payout) == GZ_CH_OK ? 0 : -1;
}

/* [MILESTONE-ONLY] MT-54: the stand-in opening's kickoff and leaf, held for
 * the bind's TH-4 check until the opening runs inside the creation round and
 * the node hands the signer the round's proposal (SL2-B9 B9-5). */
static int standin_bind(int host, gz_signer_t *sg, const gz_sg_slot_t *slot, gz_sg_ch_bind_t *b)
{
    gz_ch_basepoints_t k;
    if (!host && gz_sg_ch_basepoints(sg, slot->scope, b->c + 100u, &k) != GZ_SG_OK) return -1;   /* standin_keys' K */
    if (gz_sg_test_hold_standin(sg, slot, b->other_factory, b->kickoff, b->kickoff_len, b->leaf, b->leaf_len,
                                host ? NULL : k.delayed, &b->member) != GZ_SG_OK)
        return -1;
    if (!host) b->member = 0;
    gz_sg_test_balance(sg, UINT64_MAX, 1);   /* the test program's channels open funded (A5; test_pay_live) */
    return 0;
}

static const gzp_chan_standin_t STANDINS = {standin_keys, standin_bind};

const gzp_chan_standin_t *gzp_chan_standins(void) { return &STANDINS; }

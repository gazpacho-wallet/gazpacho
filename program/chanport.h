/* The production channel port over the signer (chan_port.c; SL2-E1a, SL2-B9
 * piece B9-4, docs/notes/d2-open.md 4.2 P-4 and docs/notes/lobby-keys-check.md
 * 6). Built on tentative owner decisions (2026-12-07); to be compared with
 * the owner's final answers.
 *
 * Compiled into the release program and the test builds. It derives no K
 * and no payout_script: the member's CH-16 receive key K comes from the one
 * receive allocator (P-2) and its payout_script is the seat's record-64
 * script (P-3), both given by the node at the opening (B9-5), never by this
 * port, and never the factory key or a basepoint. The test builds' stand-ins
 * (chan_signer.h) are installed over it by the executor, test builds only. */
#ifndef GZP_CHANPORT_H
#define GZP_CHANPORT_H

#include <stdint.h>

#include <secp256k1.h>

#include "gazpacho/chan_port.h"
#include "gazpacho/ports.h"
#include "gazpacho/signer.h"
#include "gazpacho/signer_channel.h"
#include "keys.h"

#define GZP_CHAN_MAX_SLOTS 8u      /* slots with a channel, as GZ_NODE_MAX_SLOTS */
#define GZP_CHAN_MAX_BINDINGS 4u   /* GZ_NODE_MAX_CHANNELS */

typedef struct gzp_chan gzp_chan_t;

typedef struct {
    const secp256k1_context *secp;
    int host;
    /* The key port's keys: their network, epoch, freeze and seed source,
     * read at the first call (after the journal set the epoch). */
    const gzp_keys_t *keys;
    gz_random_port_t random;
    uint64_t incarnation;
} gzp_chan_cfg_t;

gzp_chan_t *gzp_chan_new(void);
/* Start an incarnation's port (the previous one wiped). */
const gz_chan_port_t *gzp_chan_start(gzp_chan_t *ch, const gzp_chan_cfg_t *cfg);
/* Wipe every key, nonce and binding (the incarnation ends). */
void gzp_chan_wipe(gzp_chan_t *ch);
void gzp_chan_free(gzp_chan_t *ch);

#ifdef GZP_TEST_BUILD
/* TEST BUILDS ONLY: the stand-ins of CHP_CMD_OPEN's stand-in channel
 * (chan_signer.c), installed after gzp_chan_start. `keys` gives a member's
 * K and payout_script for channel c of `slot` (its factory key `factory`);
 * `bind` holds the stand-in leaf before the bind (MT-54). Never in a release
 * program (#241's tripwire in chan_signer.c). */
typedef struct {
    int (*keys)(const secp256k1_context *secp, gz_signer_t *sg, const gz_sg_slot_t *slot, const uint8_t factory[33],
                uint32_t c, uint8_t member_K[33], uint8_t payout[34]);
    int (*bind)(int host, gz_signer_t *sg, const gz_sg_slot_t *slot, gz_sg_ch_bind_t *b);
} gzp_chan_standin_t;
void gzp_chan_set_standin(gzp_chan_t *ch, const gzp_chan_standin_t *s);
#endif

#endif

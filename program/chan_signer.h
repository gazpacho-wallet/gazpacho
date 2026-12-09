/* The channel port over the signer (chan_signer.c; SL2-E1a). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. */
#ifndef GZP_CHAN_SIGNER_H
#define GZP_CHAN_SIGNER_H

#include <stdint.h>

#include <secp256k1.h>

#include "gazpacho/chan_port.h"
#include "gazpacho/ports.h"
#include "gazpacho/signer.h"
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

#endif

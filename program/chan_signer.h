/* TEST BUILDS ONLY: the stand-ins of CHP_CMD_OPEN's stand-in channel over
 * the production channel port (chanport.h; chan_signer.c). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. */
#ifndef GZP_CHAN_SIGNER_H
#define GZP_CHAN_SIGNER_H

#include "chanport.h"

/* The stand-ins, for gzp_chan_set_standin after each gzp_chan_start. */
const gzp_chan_standin_t *gzp_chan_standins(void);

#endif

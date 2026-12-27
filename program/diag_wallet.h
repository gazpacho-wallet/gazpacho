/* SPDX-License-Identifier: MIT */
/* The diagnostic trace of the wallet port (spec/diagnostics.md B11): a
 * tracing gz_wallet_port_t around the program's, one wallet.call per call,
 * caused by the engine step that made it. Never transaction bytes, never a
 * script. */
#ifndef GZP_DIAG_WALLET_H
#define GZP_DIAG_WALLET_H

#include "gazpacho/funding.h"

/* The tracing port over inner (NULL stays NULL). One per process. */
const gz_wallet_port_t *gzpd_wallet_wrap(const gz_wallet_port_t *inner);

#endif

/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check (tests/program/diag_hooks.py offpath): every static
 * inline function of the hook headers made a function of its own, so its OFF
 * path can be read. Compiled with GZP_DIAG_OFFPATH (diag.h: the mode OFF a
 * constant) into an object that is never linked. Everything the hook headers
 * include comes first, unchanged; then `static` and `inline` are taken away
 * for the hook headers alone, which the compiler emits each function of. A
 * hook added to a header is in this object with no change here. */
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/action.h"
#include "gazpacho/api.h"
#include "gazpacho/chain.h"
#include "gazpacho/chain_http.h"
#include "gazpacho/event.h"
#include "gazpacho/funding.h"
#include "gazpacho/node.h"
#include "gazpacho/tree.h"
#include "gz_storage_crypto.h"
#include "peers.h"

#include "diag.h"

#define static
#define inline __attribute__((noinline))
#include "diag_chain.h"
#include "diag_exec.h"
#include "diag_file.h"
#include "diag_net.h"
#include "diag_prog.h"
#include "diag_wallet.h"

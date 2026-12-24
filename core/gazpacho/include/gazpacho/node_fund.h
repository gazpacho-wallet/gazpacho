/* The funding engine's record of a lobby's creation, for the local API's
 * reads of a stuck funding (spec/local-api.md 15.7, D-speedup-3): on the
 * executor's thread between node calls, like gz_node_exit_engine, never
 * kept and never written through. */
#ifndef GAZPACHO_NODE_FUND_H
#define GAZPACHO_NODE_FUND_H

#include <stdint.h>

#include "gazpacho/funding.h"

struct gz_node;
/* The newest factory of `scope` in the funding engine's table (the highest
 * seq), or NULL when there is none or the engine does not run. *tip (optional)
 * gets the newest tip the node was given, *host (optional) 1 on a host. */
const gz_fund_factory_t *gz_node_fund_factory(const struct gz_node *c, const uint8_t scope[32], uint32_t *tip,
                                              int *host);

#endif

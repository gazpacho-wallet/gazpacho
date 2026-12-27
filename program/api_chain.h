/* SPDX-License-Identifier: MIT */
/* The chain sources in the local API (spec/local-api.md 20.3, the D-chainwire-9 fields): read them with their
 * status, change them, confirm an Electrum server's key; and the strip's chain state from them (11.2). A file of
 * its own beside api.c, which calls in at four places (the connections calls, the status, the dispatch turn). */
#ifndef GZP_API_CHAIN_H
#define GZP_API_CHAIN_H

#include "api.h"

/* GET and PATCH /api/v1/settings/connections, POST /api/v1/settings/connections/chain/key. An HTTP status. */
int gzp_api_chain_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
/* The strip's chain state (enum gz_api_chain_state), servers agreeing and operators, by 11.2's table. */
void gzp_api_chain_strip(gzp_api_t *a, int *state, int *servers, int *operators);
/* At each dispatch: a change in what the sources show is told on the "chain" and "status" topics. */
void gzp_api_chain_turn(gzp_api_t *a);

#endif

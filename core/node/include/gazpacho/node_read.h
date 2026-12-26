/* Read-only answers the local API's factory calls take from the node
 * (spec/local-api.md 16.1). Loop-thread calls between events;
 * each reads memory only and changes nothing. */
#ifndef GAZPACHO_NODE_READ_H
#define GAZPACHO_NODE_READ_H

#include <stdint.h>

#include "gazpacho/node.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the funding engine knows of one factory's funding now (16.1 `funding`). Chain facts are memory only: the
 * watches report them again after every start, so `seen` is 0 until the first answer of this run. */
typedef struct {
    int seen;                   /* the funding txid was reported this run (confirmed or not) */
    uint32_t conf_height;       /* its block, 0 while unconfirmed or unknown */
    uint32_t tip;               /* the funding engine's tip, 0 when none is known */
    uint32_t needed;            /* the burial it goes (or went) Live at: the guard's depth, else the member's
                                 * larger of B and the floor, else the floor */
    int guard;                  /* the live-funding guard's word (GZ_FUND_G_*), 0 when it guards none */
} gz_node_funding_t;

/* 1 with `out` filled when the funding engine follows (or guards) the factory of `scope` whose funding txid is
 * `txid`; 0 otherwise (no funding engine, or neither table holds it). */
int gz_node_funding_read(const gz_node_t *node, const uint8_t scope[32], const uint8_t txid[32],
                         gz_node_funding_t *out);

#ifdef __cplusplus
}
#endif

#endif

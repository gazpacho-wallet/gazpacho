/* SPDX-License-Identifier: MIT */
/* The host's exit port (core/gazpacho/include/gazpacho/node_exit.h; spec/exit.md
 * 6.8; P5 build step 5), over the signer and the wallet port.
 *
 *   hold       the tree of a live factory, rebuilt from its exit_hold record by the
 *              node and handed to the signer, which rebuilds it again with its own
 *              key aggregation and holds only what it built (gz_sg_sweep_hold);
 *   take_dest  a receive index of the wallet, the mark kept first (wport.h);
 *   sweep      the timeout sweep, built and signed by the signer (gz_sg_host_sweep)
 *              at the engine's rate, its fee from the signed bytes' own size.
 *
 * One signer per incarnation, made at the first hold with the keys' epoch and
 * freeze of that moment, and wiped when the incarnation ends: every start holds
 * every live factory's tree again from the journal (TENTATIVE, 2026-12-08). */
#ifndef GZP_EXITPORT_H
#define GZP_EXITPORT_H

#include <secp256k1.h>
#include <stdint.h>

#include "gazpacho/node_exit.h"
#include "gazpacho/signer.h"
#include "keys.h"
#include "wport.h"

typedef struct {
    const secp256k1_context *secp;
    gzp_keys_t *keys;
    gzp_wport_t *wport;
    gz_signer_t *sg;          /* gz_signer_size() bytes, made once per process */
    int on;                   /* the signer is made for this incarnation */
    int failed;               /* it could not be made: no tree is held this incarnation */
    gz_node_exit_port_t port;
} gzp_exitport_t;

/* A sweep input's sequence (exit.md 6.8): the spare's CSV delay exactly; a timeout leaf, the lock time enforced
 * and no relative delay. The port signs with it and the recover preview builds with it: ONE rule, so the
 * preview's txid is the signed sweep's (rev2nd181 N1). */
static inline uint32_t gzp_exit_sweep_sequence(uint32_t csv)
{
    return csv ? csv : 0xfffffffdu;
}

/* Ready the port for an incarnation (the signer is made at the first hold). */
void gzp_exitport_start(gzp_exitport_t *p, const secp256k1_context *secp, gzp_keys_t *keys, gzp_wport_t *wport);
/* The incarnation ends: the signer's keys and trees wiped. */
void gzp_exitport_end(gzp_exitport_t *p);

#endif

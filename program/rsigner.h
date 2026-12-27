/* SPDX-License-Identifier: MIT */
/* The round signer: the program's one signer (signer/, gz_signer_t) for the
 * lobbies and their signing rounds (docs/notes/signer-process.md 5.10 and
 * 11.1; S1-A A1a part 2, piece 3).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Its jobs:
 *   - a member's ready (messages.md kind 22) is signed by the signer, which
 *     decodes it first (P-2: the slot's own seat key and binding) and records
 *     it for C8a (piece 3). Every other lobby envelope is still signed by the
 *     program's key port over its hash (gzp_net_sign);
 *   - the node's round signer (node.h, gz_node_round_signer_t; step 2): every
 *     key, nonce, partial signature and envelope signature of a CREATION
 *     round, on both roles, for a round the signer opened and checked itself
 *     (gz_sg_round_open). A cooperative close still signs through the key
 *     hook until A1b: INTERIM (D-s1a1b-13).
 *
 * One signer per incarnation, made at its first use with the key port's
 * epoch and freeze of that moment, made again when either changes (a restore
 * draws a new epoch: every slot, round and recorded ready of the old one is
 * gone), and wiped when the incarnation ends. A slot is registered with the
 * signer at the first use of its lobby (a member's first ready, a host's
 * first round key) and dropped when the node's slot closes, with its open
 * rounds; a later use of the same lobby registers it again. The signer's
 * memory is its own: a restart forgets every recorded ready, so a member's
 * round rebuilt at a start is refused by C8a until it readies again
 * (D-s1a1b-5; durable at A4). */
#ifndef GZP_RSIGNER_H
#define GZP_RSIGNER_H

#include <secp256k1.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/node.h"
#include "gazpacho/signer.h"
#include "keys.h"

/* A slot the signer holds, with the public keys slot_add gave for it. */
typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint8_t contribution[33], factory[33];
} gzp_rsigner_slot_t;

/* An open round's slot, by the node's handle: which keys its nonces and partial signatures use, for the trace
 * (B7). handle 0: free. */
typedef struct {
    uint32_t handle;
    uint32_t epoch, key_index;
    uint8_t scope[32];
} gzp_rsigner_round_t;

typedef struct {
    const secp256k1_context *secp;
    gzp_keys_t *keys;
    int host;                 /* the program's role: a host signer or a member signer */
    gz_signer_t *sg;          /* gz_signer_size() bytes, made once per process */
    int on;                   /* the signer is made for this incarnation */
    uint32_t epoch;           /* the key port's epoch and freeze it was made with */
    int frozen;
    gz_clock_port_t clock;    /* the wall clock, for round_open's tip ceiling (5.11 C5) */
    gzp_rsigner_slot_t slots[GZ_SG_MAX_SLOTS];
    uint32_t gen;             /* how many times the signer was made this incarnation: the high byte of every
                                 handle given out, so that a handle of a signer made before is refused, never
                                 taken for a round of the new one (review A of #329, L2) */
    gzp_rsigner_round_t rounds[GZ_SG_ROUNDS];   /* the rounds opened and not closed, the signer's own bound */
    unsigned rounds_next;     /* the entry taken when none is free (a round the signer ended on its own) */
} gzp_rsigner_t;

/* A new incarnation: nothing is made until the first use. `clock` is the program's wall clock. */
void gzp_rsigner_start(gzp_rsigner_t *r, const secp256k1_context *secp, gzp_keys_t *keys, int host,
                       const gz_clock_port_t *clock);
/* A member's ready (kind 22) of the lobby `scope`, the slot's pair at (epoch, key_index), signed by the
 * signer over its envelope (gz_sg_sign_envelope; `records` are the records before record 240). 1 with `sig`,
 * or 0: refused (the signer's reason is logged), `sig` zeroed. */
int gzp_rsigner_ready(gzp_rsigner_t *r, uint32_t epoch, uint32_t key_index, const uint8_t scope[32],
                      const uint8_t *records, size_t len, uint8_t sig[64]);
/* THE NODE'S ROUND SIGNER (node.h): the hooks of gz_node_round_signer_t, on `r`. Each answers 1, or 0
 * refused (the signer's reason logged, outputs zeroed). `host` must be the program's role; the slot is the
 * node's (epoch, index) under `scope`, registered at its first use. */
void gzp_rsigner_port(gzp_rsigner_t *r, gz_node_round_signer_t *out);
/* The node's handle of the signer's round `h` (its low 24 bits) under the signer made now (the high byte); 0
 * if there is none to give (no signer, or `h` past 24 bits). And back: 1 with the signer's round in *h, or 0
 * for a handle of a signer made before (or none). */
uint32_t gzp_rsigner_handle(const gzp_rsigner_t *r, gz_sg_round_t h);
int gzp_rsigner_round_of(const gzp_rsigner_t *r, uint32_t handle, gz_sg_round_t *h);
/* The node's slot of `scope` closed: its keys, recorded ready and open rounds wiped in the signer. Unknown
 * scopes are ignored. */
void gzp_rsigner_drop(gzp_rsigner_t *r, const uint8_t scope[32]);
/* The incarnation ends: every key and byte of the signer wiped. */
void gzp_rsigner_end(gzp_rsigner_t *r);

#endif /* GZP_RSIGNER_H */

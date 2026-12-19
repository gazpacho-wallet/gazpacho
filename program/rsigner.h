/* SPDX-License-Identifier: MIT */
/* The round signer: the program's one signer (signer/, gz_signer_t) for the
 * lobbies and their signing rounds (docs/notes/signer-process.md 5.10 and
 * 11.1; S1-A A1a part 2, piece 3).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Piece 3 gives it one job: a member's ready (messages.md kind 22) is signed
 * by the signer, which decodes it first (P-2: the slot's own seat key and
 * binding) and records it for C8a. Every other lobby envelope is still signed
 * by the program's key port over its hash (gzp_net_sign).
 *
 * One signer per incarnation, made at the first ready with the key port's
 * epoch and freeze of that moment, made again when either changes (a restore
 * draws a new epoch: every slot and recorded ready of the old one is gone),
 * and wiped when the incarnation ends. A slot is registered with the signer at
 * the first ready of its lobby and dropped when the node's slot closes. The
 * signer's memory is its own: a restart forgets every recorded ready
 * (D-s1a1b-5; durable at A4). */
#ifndef GZP_RSIGNER_H
#define GZP_RSIGNER_H

#include <secp256k1.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/signer.h"
#include "keys.h"

typedef struct {
    const secp256k1_context *secp;
    gzp_keys_t *keys;
    int host;                 /* the program's role: a host signer or a member signer */
    gz_signer_t *sg;          /* gz_signer_size() bytes, made once per process */
    int on;                   /* the signer is made for this incarnation */
    uint32_t epoch;           /* the key port's epoch and freeze it was made with */
    int frozen;
} gzp_rsigner_t;

/* A new incarnation: nothing is made until the first signature. */
void gzp_rsigner_start(gzp_rsigner_t *r, const secp256k1_context *secp, gzp_keys_t *keys, int host);
/* A member's ready (kind 22) of the lobby `scope`, the slot's pair at (epoch, key_index), signed by the
 * signer over its envelope (gz_sg_sign_envelope; `records` are the records before record 240). 1 with `sig`,
 * or 0: refused (the signer's reason is logged), `sig` zeroed. */
int gzp_rsigner_ready(gzp_rsigner_t *r, uint32_t epoch, uint32_t key_index, const uint8_t scope[32],
                      const uint8_t *records, size_t len, uint8_t sig[64]);
/* The node's slot of `scope` closed: its keys and recorded ready wiped in the signer. Unknown scopes are
 * ignored. */
void gzp_rsigner_drop(gzp_rsigner_t *r, const uint8_t scope[32]);
/* The incarnation ends: every key and byte of the signer wiped. */
void gzp_rsigner_end(gzp_rsigner_t *r);

#endif /* GZP_RSIGNER_H */

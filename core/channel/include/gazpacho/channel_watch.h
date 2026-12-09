/* The member's penalty file (spec/channel.md 10.1, 10.3a; docs/SLICE-2-PLAN.md
 * SL2-E1a): S3's entries held in memory. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_CHANNEL_WATCH_H
#define GAZPACHO_CHANNEL_WATCH_H

#include "gazpacho/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_CHW_MAX_ENTRIES 256u   /* revoked host commitments held */
#define GZ_CHW_MAX_PEN 512u       /* their penalties, together */

typedef enum {
    GZ_CHW_OK = 0,
    GZ_CHW_E_ARG,     /* an entry that is not one commitment's penalties, target 0 first */
    GZ_CHW_E_FULL,    /* no room: the caller fails closed before it can happen (gz_chw_room) */
    GZ_CHW_E_CONFLICT /* number n held already, with other penalties */
} gz_chw_err_t;

typedef struct {
    uint64_t n;                      /* the host's revoked commitment number */
    uint8_t txid[32];                /* that commitment's txid */
    uint16_t first, count;           /* its penalties in pen[] */
} gz_chw_entry_t;

typedef struct {
    uint8_t funding_txid[32];        /* the channel output: the leaf transaction's ... */
    uint32_t funding_vout;           /* ... output 0 */
    uint32_t n_entries, n_pen;
    gz_chw_entry_t e[GZ_CHW_MAX_ENTRIES];
    gz_ch_penalty_signed_t pen[GZ_CHW_MAX_PEN];
} gz_chw_file_t;

void gz_chw_init(gz_chw_file_t *f, const uint8_t funding_txid[32], uint32_t funding_vout);
/* 1 when `entries` more revocations, each with the most penalties a
 * commitment can have (GZ_CH_MAX_PENALTY), fit. */
int gz_chw_room(const gz_chw_file_t *f, uint32_t entries);
/* S3's entry: every penalty of the host's revoked commitment n, as the
 * engine's batch carries them (target 0 first; every target 0 and 1 spends
 * one commitment, whose txid the entry takes). The same n again with the
 * same penalties is a no-op (a batch loaded twice); with others, refused. */
gz_chw_err_t gz_chw_add(gz_chw_file_t *f, uint64_t n, const gz_ch_penalty_signed_t *pen, uint32_t count);
/* The entry for the commitment `txid`, or NULL. */
const gz_chw_entry_t *gz_chw_find(const gz_chw_file_t *f, const uint8_t txid[32]);

#ifdef __cplusplus
}
#endif

#endif

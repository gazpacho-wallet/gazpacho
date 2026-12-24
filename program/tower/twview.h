/* The tower program's view of the chain (spec/watchtower.md 4.1, 11): every
 * transaction it has seen that the scheduler may ask about, with its height
 * (a block's, or GZ_TW_HEIGHT_MEMPOOL), and every spend of a watched
 * outpoint, with its spender. The scheduler asks it for a height or a
 * spender once or more per running ladder per tick (gz_tw_chain_ops), so
 * each lookup is O(1) through an index, never a scan of what was seen
 * (review rev381e H-2). */
#ifndef GZ_TWVIEW_H
#define GZ_TWVIEW_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/tower.h"

typedef struct gz_twv_seen {
    uint8_t txid[32];
    uint32_t height;
    uint8_t *raw;
    size_t len;
} gz_twv_seen;

typedef struct gz_twv_spend {
    uint8_t txid[32];
    uint32_t vout;
    uint8_t by[32];
    uint32_t height;
    uint8_t *raw;
    size_t len;
} gz_twv_spend;

typedef struct gz_twv {
    gz_twv_seen *sn;
    size_t nsn, cap_sn;
    gz_tw_map sn_ix;          /* txid -> its index in sn */
    gz_twv_spend *sp;
    size_t nsp, cap_sp;
    gz_tw_map sp_ix;          /* outpoint -> its index in sp */
} gz_twv;

/* 0, or -1 when out of memory. */
int gz_twv_init(gz_twv *v);
void gz_twv_free(gz_twv *v);

/* Notes txid at h (a block's height, or GZ_TW_HEIGHT_MEMPOOL); a block's
 * word stands over the mempool's. Returns 1 when the view changed. */
int gz_twv_note_seen(gz_twv *v, const uint8_t txid[32], uint32_t h, const uint8_t *raw, size_t len);
/* Notes that by spends txid:vout at h, likewise. Returns 1 when it changed. */
int gz_twv_note_spend(gz_twv *v, const uint8_t txid[32], uint32_t vout, const uint8_t by[32], uint32_t h,
                      const uint8_t *raw, size_t len);
/* Forgets every sighting and spend gone(ctx, height, txid) names (for a
 * spend, txid is its spender's); the indexes are made again only when one
 * was forgotten. Returns the number forgotten. */
size_t gz_twv_forget(gz_twv *v, int (*gone)(void *ctx, uint32_t h, const uint8_t txid[32]), void *ctx);

/* gz_tw_chain_ops for the scheduler, ctx a gz_twv: O(1) each. */
uint32_t gz_twv_tx(void *ctx, const uint8_t txid[32], const uint8_t **raw, size_t *len);
uint32_t gz_twv_spender(void *ctx, const uint8_t txid[32], uint32_t vout, uint8_t by[32], const uint8_t **raw,
                        size_t *len);

#endif

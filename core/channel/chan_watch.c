/* The member's penalty file in memory (gazpacho/channel_watch.h; SL2-E1a).
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/channel_watch.h"

#include <string.h>

void gz_chw_init(gz_chw_file_t *f, const uint8_t funding_txid[32], uint32_t funding_vout)
{
    memset(f, 0, sizeof *f);
    memcpy(f->funding_txid, funding_txid, 32);
    f->funding_vout = funding_vout;
}

int gz_chw_room(const gz_chw_file_t *f, uint32_t entries)
{
    return f->n_entries + entries <= GZ_CHW_MAX_ENTRIES &&
           (uint64_t)f->n_pen + (uint64_t)entries * GZ_CH_MAX_PENALTY <= GZ_CHW_MAX_PEN;
}

const gz_chw_entry_t *gz_chw_find(const gz_chw_file_t *f, const uint8_t txid[32])
{
    uint32_t i;
    for (i = 0; i < f->n_entries; i++)
        if (memcmp(f->e[i].txid, txid, 32) == 0) return &f->e[i];
    return NULL;
}

static int same_pen(const gz_ch_penalty_signed_t *a, const gz_ch_penalty_signed_t *b)
{
    return a->target == b->target && a->htlc == b->htlc && a->len == b->len && memcmp(a->txid, b->txid, 32) == 0 &&
           memcmp(a->raw, b->raw, a->len) == 0;
}

gz_chw_err_t gz_chw_add(gz_chw_file_t *f, uint64_t n, const gz_ch_penalty_signed_t *pen, uint32_t count)
{
    uint32_t i;
    gz_chw_entry_t *e;
    if (!f || !pen || count == 0 || count > GZ_CH_MAX_PENALTY || pen[0].target != 0) return GZ_CHW_E_ARG;
    for (i = 0; i < count; i++) {
        if (pen[i].target > 2 || pen[i].len == 0 || pen[i].len > GZ_CH_PENALTY_RAW) return GZ_CHW_E_ARG;
        if (i > 0 && pen[i].target == 0) return GZ_CHW_E_ARG;   /* one to_local per commitment */
        /* targets 0 and 1 spend the revoked commitment itself */
        if (pen[i].target != 2 && memcmp(pen[i].prev_txid, pen[0].prev_txid, 32) != 0) return GZ_CHW_E_ARG;
    }
    for (i = 0; i < f->n_entries; i++) {
        uint32_t k;
        if (f->e[i].n != n && memcmp(f->e[i].txid, pen[0].prev_txid, 32) != 0) continue;
        if (f->e[i].n != n || f->e[i].count != count || memcmp(f->e[i].txid, pen[0].prev_txid, 32) != 0)
            return GZ_CHW_E_CONFLICT;
        for (k = 0; k < count; k++)
            if (!same_pen(&f->pen[f->e[i].first + k], &pen[k])) return GZ_CHW_E_CONFLICT;
        return GZ_CHW_OK;   /* loaded again */
    }
    if (f->n_entries >= GZ_CHW_MAX_ENTRIES || f->n_pen + count > GZ_CHW_MAX_PEN) return GZ_CHW_E_FULL;
    e = &f->e[f->n_entries++];
    e->n = n;
    memcpy(e->txid, pen[0].prev_txid, 32);
    e->first = (uint16_t)f->n_pen;
    e->count = (uint16_t)count;
    memcpy(&f->pen[f->n_pen], pen, count * sizeof *pen);
    f->n_pen += count;
    return GZ_CHW_OK;
}

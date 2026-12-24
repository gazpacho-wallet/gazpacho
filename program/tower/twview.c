/* The tower program's view of the chain (twview.h). */
#include "twview.h"

#include <stdlib.h>
#include <string.h>

static void op_key(const uint8_t txid[32], uint32_t vout, uint8_t k[36])
{
    memcpy(k, txid, 32);
    memcpy(k + 32, &vout, 4);
}

static void put_ix(gz_tw_map *m, const uint8_t *k, size_t v)
{
    if (gz_tw_map_put(m, k, (int64_t)v)) abort();
}

static int confirmed(uint32_t h)
{
    return h != GZ_TW_HEIGHT_NONE && h != GZ_TW_HEIGHT_MEMPOOL;
}

static uint8_t *dup_bytes(const uint8_t *b, size_t n)
{
    uint8_t *d = malloc(n ? n : 1);
    if (!d) abort();
    if (n) memcpy(d, b, n);
    return d;
}

int gz_twv_init(gz_twv *v)
{
    memset(v, 0, sizeof *v);
    if (gz_tw_map_init(&v->sn_ix, 32)) return -1;
    if (gz_tw_map_init(&v->sp_ix, 36)) {
        gz_tw_map_free(&v->sn_ix);
        return -1;
    }
    return 0;
}

void gz_twv_free(gz_twv *v)
{
    size_t i;
    for (i = 0; i < v->nsn; i++) free(v->sn[i].raw);
    for (i = 0; i < v->nsp; i++) free(v->sp[i].raw);
    free(v->sn);
    free(v->sp);
    gz_tw_map_free(&v->sn_ix);
    gz_tw_map_free(&v->sp_ix);
    memset(v, 0, sizeof *v);
}

int gz_twv_note_seen(gz_twv *v, const uint8_t txid[32], uint32_t h, const uint8_t *raw, size_t len)
{
    int64_t ix = gz_tw_map_get(&v->sn_ix, txid);
    if (ix >= 0) {
        gz_twv_seen *s = &v->sn[ix];
        int changed;
        if (confirmed(s->height) && !confirmed(h)) return 0;   /* a block's word stands over the mempool's */
        changed = s->height != h;
        s->height = h;
        return changed;
    }
    if (v->nsn == v->cap_sn) {
        size_t nc = v->cap_sn ? v->cap_sn * 2 : 32;
        gz_twv_seen *n = realloc(v->sn, nc * sizeof *n);
        if (!n) abort();
        v->sn = n;
        v->cap_sn = nc;
    }
    memcpy(v->sn[v->nsn].txid, txid, 32);
    v->sn[v->nsn].height = h;
    v->sn[v->nsn].raw = dup_bytes(raw, len);
    v->sn[v->nsn].len = len;
    put_ix(&v->sn_ix, txid, v->nsn);
    v->nsn++;
    return 1;
}

int gz_twv_note_spend(gz_twv *v, const uint8_t txid[32], uint32_t vout, const uint8_t by[32], uint32_t h,
                      const uint8_t *raw, size_t len)
{
    uint8_t k[36];
    int64_t ix;
    op_key(txid, vout, k);
    ix = gz_tw_map_get(&v->sp_ix, k);
    if (ix >= 0) {
        gz_twv_spend *s = &v->sp[ix];
        int changed;
        if (confirmed(s->height) && !confirmed(h)) return 0;
        if (memcmp(s->by, by, 32) != 0) {
            free(s->raw);
            s->raw = dup_bytes(raw, len);
            s->len = len;
            memcpy(s->by, by, 32);
        }
        changed = s->height != h;
        s->height = h;
        return changed;
    }
    if (v->nsp == v->cap_sp) {
        size_t nc = v->cap_sp ? v->cap_sp * 2 : 32;
        gz_twv_spend *n = realloc(v->sp, nc * sizeof *n);
        if (!n) abort();
        v->sp = n;
        v->cap_sp = nc;
    }
    memcpy(v->sp[v->nsp].txid, txid, 32);
    v->sp[v->nsp].vout = vout;
    memcpy(v->sp[v->nsp].by, by, 32);
    v->sp[v->nsp].height = h;
    v->sp[v->nsp].raw = dup_bytes(raw, len);
    v->sp[v->nsp].len = len;
    put_ix(&v->sp_ix, k, v->nsp);
    v->nsp++;
    return 1;
}

size_t gz_twv_forget(gz_twv *v, int (*gone)(void *ctx, uint32_t h, const uint8_t txid[32]), void *ctx)
{
    size_t i, k = 0, n0 = v->nsn + v->nsp;
    for (i = 0; i < v->nsn; i++) {
        if (gone(ctx, v->sn[i].height, v->sn[i].txid)) free(v->sn[i].raw);
        else v->sn[k++] = v->sn[i];
    }
    v->nsn = k;
    k = 0;
    for (i = 0; i < v->nsp; i++) {
        if (gone(ctx, v->sp[i].height, v->sp[i].by)) free(v->sp[i].raw);
        else v->sp[k++] = v->sp[i];
    }
    v->nsp = k;
    if (v->nsn + v->nsp != n0) {
        /* their places moved: the indexes are made again, only when something was forgotten */
        gz_tw_map_clear(&v->sn_ix);
        gz_tw_map_clear(&v->sp_ix);
        for (i = 0; i < v->nsn; i++) put_ix(&v->sn_ix, v->sn[i].txid, i);
        for (i = 0; i < v->nsp; i++) {
            uint8_t key[36];
            op_key(v->sp[i].txid, v->sp[i].vout, key);
            put_ix(&v->sp_ix, key, i);
        }
    }
    return n0 - (v->nsn + v->nsp);
}

/* O(1): through the index (review rev381e H-2: a scan of every transaction
 * seen, once or more per running ladder per tick). */
uint32_t gz_twv_tx(void *ctx, const uint8_t txid[32], const uint8_t **raw, size_t *len)
{
    const gz_twv *v = ctx;
    int64_t ix = gz_tw_map_get(&v->sn_ix, txid);
    if (ix < 0) return GZ_TW_HEIGHT_NONE;
    *raw = v->sn[ix].raw;
    *len = v->sn[ix].len;
    return v->sn[ix].height;
}

uint32_t gz_twv_spender(void *ctx, const uint8_t txid[32], uint32_t vout, uint8_t by[32], const uint8_t **raw,
                        size_t *len)
{
    const gz_twv *v = ctx;
    uint8_t k[36];
    int64_t ix;
    op_key(txid, vout, k);
    ix = gz_tw_map_get(&v->sp_ix, k);
    if (ix < 0) return GZ_TW_HEIGHT_NONE;
    memcpy(by, v->sp[ix].by, 32);
    *raw = v->sp[ix].raw;
    *len = v->sp[ix].len;
    return v->sp[ix].height;
}

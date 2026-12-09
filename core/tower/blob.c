/* The state blob's plaintext (spec/watchtower.md 2.2; TB-L2) and the record
 * checks of 4.2 with 11's bounds (TB-L3, E8). */
#include "gazpacho/tower.h"

#include <string.h>

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

#define REC_HDR 5   /* kind u8, length u32 */
#define HEADER_BODY 7
#define LADDER_FIXED (1 + 32 + 4 + 1)

static size_t ladder_body_len(const gz_tw_ladder *l)
{
    size_t n = LADDER_FIXED;
    unsigned k;
    for (k = 0; k < l->n_rungs; k++) n += 4 + l->rung_len[k];
    return n;
}

int gz_tw_blob_build(const gz_tw_header *h, const gz_tw_record_in *recs, size_t n, size_t blob_size, uint8_t *out)
{
    size_t off = 0, i, need = REC_HDR + HEADER_BODY;
    for (i = 0; i < n; i++) {
        const gz_tw_ladder *l = &recs[i].ladder;
        if (recs[i].kind != GZ_TW_KIND_LADDER) return -1;   /* kind 3: never in 1.0.0 */
        if (l->n_rungs == 0 || l->n_rungs > GZ_TW_MAX_RUNGS || l->target > GZ_TW_TARGET_SECOND) return -1;
        need += REC_HDR + ladder_body_len(l);
    }
    /* the padding record's own header must fit, unless the records fill it exactly */
    if (need > blob_size || (need < blob_size && blob_size - need < REC_HDR)) return -1;
    out[off] = GZ_TW_KIND_HEADER;
    put32(out + off + 1, HEADER_BODY);
    off += REC_HDR;
    out[off] = h->version;
    put32(out + off + 1, h->send_by_delta);
    out[off + 5] = (uint8_t)(h->rush >> 8);
    out[off + 6] = (uint8_t)h->rush;
    off += HEADER_BODY;
    for (i = 0; i < n; i++) {
        const gz_tw_ladder *l = &recs[i].ladder;
        unsigned k;
        out[off] = GZ_TW_KIND_LADDER;
        put32(out + off + 1, (uint32_t)ladder_body_len(l));
        off += REC_HDR;
        out[off++] = l->target;
        memcpy(out + off, l->spent_txid, 32);
        off += 32;
        put32(out + off, l->spent_vout);
        off += 4;
        out[off++] = l->n_rungs;
        for (k = 0; k < l->n_rungs; k++) {
            put32(out + off, l->rung_len[k]);
            off += 4;
            memcpy(out + off, l->rung[k], l->rung_len[k]);
            off += l->rung_len[k];
        }
    }
    if (off < blob_size) {
        out[off] = GZ_TW_KIND_PADDING;
        put32(out + off + 1, (uint32_t)(blob_size - off - REC_HDR));
        memset(out + off + REC_HDR, 0, blob_size - off - REC_HDR);
    }
    return 0;
}

static int parse_ladder(const uint8_t *b, size_t len, gz_tw_ladder *l)
{
    size_t off = LADDER_FIXED;
    unsigned k;
    if (len < LADDER_FIXED) return -1;
    memset(l, 0, sizeof *l);
    l->target = b[0];
    memcpy(l->spent_txid, b + 1, 32);
    l->spent_vout = get32(b + 33);
    l->n_rungs = b[37];
    if (l->n_rungs == 0 || l->n_rungs > GZ_TW_MAX_RUNGS) return -1;
    for (k = 0; k < l->n_rungs; k++) {
        uint32_t rl;
        if (len - off < 4) return -1;
        rl = get32(b + off);
        off += 4;
        if (rl == 0 || rl > GZ_TW_TX_MAX || len - off < rl) return -1;
        l->rung[k] = b + off;
        l->rung_len[k] = rl;
        off += rl;
    }
    return off == len ? 0 : -1;
}

gz_tw_parse_status gz_tw_blob_parse(const uint8_t *pt, size_t len, gz_tw_parsed *out)
{
    size_t off = 0, n_target2 = 0, n_ladder_records = 0;
    int first = 1;
    memset(out, 0, sizeof *out);
    while (off < len) {
        uint8_t kind;
        uint32_t blen;
        if (len - off < REC_HDR) return first ? GZ_TW_PARSE_NO_HEADER : GZ_TW_PARSE_TRUNCATED;
        kind = pt[off];
        blen = get32(pt + off + 1);
        off += REC_HDR;
        if (len - off < blen) return first ? GZ_TW_PARSE_NO_HEADER : GZ_TW_PARSE_TRUNCATED;
        if (first) {
            /* the header is present, first, and version 1 (4.2) */
            if (kind != GZ_TW_KIND_HEADER || blen != HEADER_BODY || pt[off] != 1) return GZ_TW_PARSE_NO_HEADER;
            out->header.version = pt[off];
            out->header.send_by_delta = get32(pt + off + 1);
            out->header.rush = (uint16_t)((uint16_t)pt[off + 5] << 8 | pt[off + 6]);
            first = 0;
        } else if (kind == GZ_TW_KIND_LADDER) {
            n_ladder_records++;
            /* E8: at most 49 ladders and 24 target-2 ladders, else the whole blob */
            if (n_ladder_records > GZ_TW_MAX_LADDERS) return GZ_TW_PARSE_TOO_MANY;
            {
                gz_tw_ladder *l = &out->ladder[out->n_ladders];
                out->ladder_ok[out->n_ladders] = parse_ladder(pt + off, blen, l) == 0;
                if (blen >= 1 && pt[off] == GZ_TW_TARGET_SECOND && ++n_target2 > GZ_TW_MAX_TARGET2)
                    return GZ_TW_PARSE_TOO_MANY;
                out->n_ladders++;
            }
        } else if (kind != GZ_TW_KIND_PADDING) {
            out->n_ignored++;   /* kind 3 and unknown kinds: ignored (2.2) */
        }
        off += blen;
    }
    return first ? GZ_TW_PARSE_NO_HEADER : GZ_TW_PARSE_OK;
}

uint32_t gz_tw_lock(uint32_t k, uint32_t n_rungs, uint32_t send_by_delta, uint32_t rush)
{
    uint64_t L;
    if (k == 0 || n_rungs < 2) return 0;   /* E5: lock_0 = 0; one rung is rung 0 alone */
    L = send_by_delta > rush ? (uint64_t)(send_by_delta - rush) : 0;
    return (uint32_t)((uint64_t)k * L / (n_rungs - 1));
}

gz_tw_check gz_tw_check_structure(const gz_tw_ladder *l, const uint8_t trigger_txid[32])
{
    unsigned k;
    long prev_lock = 0;
    if (l->n_rungs == 0) return GZ_TW_CHECK_EMPTY;
    if (l->target > GZ_TW_TARGET_SECOND) return GZ_TW_CHECK_TARGET;
    if (l->target != GZ_TW_TARGET_SECOND && memcmp(l->spent_txid, trigger_txid, 32) != 0)
        return GZ_TW_CHECK_SPENT_TXID;
    for (k = 0; k < l->n_rungs; k++) {
        gz_tw_tx tx;
        long lock;
        if (gz_tw_tx_parse_rung(l->rung[k], l->rung_len[k], &tx)) return GZ_TW_CHECK_RUNG_PARSE;
        if (tx.n_in != 1 || tx.n_out != 1) {
            gz_tw_tx_free(&tx);
            return GZ_TW_CHECK_SHAPE;
        }
        if (memcmp(tx.in[0].prev_txid, l->spent_txid, 32) != 0 || tx.in[0].prev_vout != l->spent_vout) {
            gz_tw_tx_free(&tx);
            return GZ_TW_CHECK_OUTPOINT;
        }
        lock = gz_tw_seq_blocks(tx.in[0].sequence, tx.version);
        gz_tw_tx_free(&tx);
        /* none on rung 0 (lock_0 = 0, 2.2), present after it, block-based, not decreasing */
        if (lock < 0 || (k == 0 && lock != 0) || (k > 0 && lock == 0) || lock < prev_lock) return GZ_TW_CHECK_LOCK;
        prev_lock = lock;
    }
    return GZ_TW_CHECK_OK;
}

gz_tw_check gz_tw_check_fees(const gz_tw_ladder *l, uint64_t spent_value, uint64_t incr_sat_per_kvb)
{
    unsigned k;
    uint64_t prev_fee = 0, prev_vsize = 0;
    for (k = 0; k < l->n_rungs; k++) {
        gz_tw_tx tx;
        uint64_t fee, vs;
        if (gz_tw_tx_parse_rung(l->rung[k], l->rung_len[k], &tx) || tx.n_out != 1) {
            if (tx.out) gz_tw_tx_free(&tx);
            return GZ_TW_CHECK_RUNG_PARSE;
        }
        vs = tx.vsize;
        if (tx.out[0].value >= spent_value) {
            gz_tw_tx_free(&tx);
            return GZ_TW_CHECK_FEE;
        }
        fee = spent_value - tx.out[0].value;
        gz_tw_tx_free(&tx);
        if (k > 0) {
            uint64_t min_step = (incr_sat_per_kvb * vs + 999) / 1000;
            /* rule 3: fee up by the incremental relay fee times size; rule 4: a higher rate */
            if (fee < prev_fee + min_step || fee * prev_vsize <= prev_fee * vs) return GZ_TW_CHECK_FEE;
        }
        prev_fee = fee;
        prev_vsize = vs;
    }
    return GZ_TW_CHECK_OK;
}

gz_tw_check gz_tw_check_ladder(const gz_tw_ladder *l, const gz_tw_tx *trigger, uint64_t incr_sat_per_kvb)
{
    gz_tw_check c = gz_tw_check_structure(l, trigger->txid);
    if (c != GZ_TW_CHECK_OK) return c;
    if (l->spent_vout >= trigger->n_out) return GZ_TW_CHECK_NO_OUTPUT;
    return gz_tw_check_fees(l, trigger->out[l->spent_vout].value, incr_sat_per_kvb);
}

/* Bitcoin transactions, two ways (TB-L3, TB-P4). A rung a member gave is
 * parsed strictly: the tower's own limits on size, inputs, outputs and
 * scripts. A transaction from the chain (a block's, the mempool's, a trigger,
 * a spender, an HTLC transaction) is parsed within consensus bounds only, so
 * no valid transaction, however large, makes the tower stop reading a block
 * (review rev2nd184 H1). */
#include "gazpacho/tower.h"

#include <stdlib.h>
#include <string.h>

typedef struct rd {
    const uint8_t *p;
    size_t len, off;
} rd;

static int need(rd *r, size_t n)
{
    return r->off <= r->len && r->len - r->off >= n;
}

static int u8(rd *r, uint8_t *v)
{
    if (!need(r, 1)) return -1;
    *v = r->p[r->off++];
    return 0;
}

static int u32le(rd *r, uint32_t *v)
{
    if (!need(r, 4)) return -1;
    *v = (uint32_t)r->p[r->off] | (uint32_t)r->p[r->off + 1] << 8 | (uint32_t)r->p[r->off + 2] << 16 |
         (uint32_t)r->p[r->off + 3] << 24;
    r->off += 4;
    return 0;
}

static int u64le(rd *r, uint64_t *v)
{
    uint32_t lo, hi;
    if (u32le(r, &lo) || u32le(r, &hi)) return -1;
    *v = (uint64_t)hi << 32 | lo;
    return 0;
}

/* CompactSize, minimally encoded. */
static int varint(rd *r, uint64_t *v)
{
    uint8_t b;
    if (u8(r, &b)) return -1;
    if (b < 0xfd) {
        *v = b;
        return 0;
    }
    if (b == 0xfd) {
        if (!need(r, 2)) return -1;
        *v = (uint64_t)r->p[r->off] | (uint64_t)r->p[r->off + 1] << 8;
        r->off += 2;
        return *v < 0xfd ? -1 : 0;
    }
    if (b == 0xfe) {
        uint32_t x;
        if (u32le(r, &x)) return -1;
        *v = x;
        return *v <= 0xffff ? -1 : 0;
    }
    if (u64le(r, v)) return -1;
    return *v <= 0xffffffffu ? -1 : 0;
}

static int skip(rd *r, uint64_t n)
{
    if (n > r->len || !need(r, (size_t)n)) return -1;
    r->off += (size_t)n;
    return 0;
}

void gz_tw_tx_free(gz_tw_tx *tx)
{
    if (!tx) return;
    free(tx->in);
    free(tx->out);
    tx->in = NULL;
    tx->out = NULL;
    tx->n_in = tx->n_out = 0;
}

/* The txid hashes the serialization without marker, flag and witnesses:
 * version || inputs and outputs || locktime, gathered from the two ranges. */
static void txid_of(const uint8_t *raw, size_t start, size_t io_start, size_t io_end, size_t lock_off,
                    uint8_t out[32])
{
    uint8_t h[32];
    size_t n = 4 + (io_end - io_start) + 4;
    uint8_t *buf = malloc(n);
    if (!buf) abort();
    memcpy(buf, raw + start, 4);
    memcpy(buf + 4, raw + io_start, io_end - io_start);
    memcpy(buf + 4 + (io_end - io_start), raw + lock_off, 4);
    gz_tw_sha256(buf, n, h);
    gz_tw_sha256(h, 32, out);
    free(buf);
}

/* The least bytes an input (outpoint, empty script, sequence) and an output
 * (value, empty script) take: a count larger than the bytes left can hold is
 * refused before anything is allocated. */
#define MIN_IN 41u
#define MIN_OUT 9u

static int parse(const uint8_t *raw, size_t len, size_t *off, gz_tw_tx *tx, int strict)
{
    rd r;
    uint64_t n_in, n_out, i;
    size_t start, io_start, io_end, lock_off, wit_bytes = 0, base_bytes;
    int segwit = 0;
    memset(tx, 0, sizeof *tx);
    r.p = raw;
    r.len = len;
    r.off = *off;
    start = r.off;
    if (u32le(&r, &tx->version)) goto bad;
    if (need(&r, 2) && r.p[r.off] == 0x00) {
        if (r.p[r.off + 1] != 0x01) goto bad;
        segwit = 1;
        r.off += 2;
    }
    io_start = r.off;
    if (varint(&r, &n_in) || n_in == 0 || n_in > (r.len - r.off) / MIN_IN) goto bad;
    if (strict && n_in > GZ_TW_TX_MAX_IO) goto bad;
    tx->in = calloc((size_t)n_in, sizeof *tx->in);
    if (!tx->in) goto bad;
    tx->n_in = (size_t)n_in;
    for (i = 0; i < n_in; i++) {
        uint64_t sl;
        if (!need(&r, 36)) goto bad;
        memcpy(tx->in[i].prev_txid, r.p + r.off, 32);
        r.off += 32;
        if (u32le(&r, &tx->in[i].prev_vout)) goto bad;
        if (varint(&r, &sl) || skip(&r, sl)) goto bad;
        if (u32le(&r, &tx->in[i].sequence)) goto bad;
    }
    if (varint(&r, &n_out) || n_out == 0 || n_out > (r.len - r.off) / MIN_OUT) goto bad;
    if (strict && n_out > GZ_TW_TX_MAX_IO) goto bad;
    tx->out = calloc((size_t)n_out, sizeof *tx->out);
    if (!tx->out) goto bad;
    tx->n_out = (size_t)n_out;
    for (i = 0; i < n_out; i++) {
        uint64_t sl;
        if (u64le(&r, &tx->out[i].value)) goto bad;
        if (tx->out[i].value > 2100000000000000ull) goto bad;
        if (varint(&r, &sl) || (strict && sl > 10000)) goto bad;
        tx->out[i].spk = r.p + r.off;
        tx->out[i].spk_len = (size_t)sl;
        if (skip(&r, sl)) goto bad;
    }
    io_end = r.off;
    if (segwit) {
        size_t w0 = r.off;
        int any = 0;
        for (i = 0; i < n_in; i++) {
            uint64_t items, k;
            if (varint(&r, &items) || items > r.len - r.off) goto bad;
            if (items) any = 1;
            for (k = 0; k < items; k++) {
                uint64_t il;
                if (varint(&r, &il) || skip(&r, il)) goto bad;
            }
        }
        if (!any) goto bad;   /* a segwit serialization with no witness is not canonical */
        wit_bytes = 2 + (r.off - w0);
    }
    lock_off = r.off;
    if (u32le(&r, &tx->locktime)) goto bad;
    base_bytes = (r.off - start) - wit_bytes;
    if (strict && r.off - start > GZ_TW_TX_MAX) goto bad;
    tx->weight = (uint64_t)base_bytes * 4 + wit_bytes;
    tx->vsize = (tx->weight + 3) / 4;
    txid_of(raw, start, io_start, io_end, lock_off, tx->txid);
    *off = r.off;
    return 0;
bad:
    gz_tw_tx_free(tx);
    return -1;
}

int gz_tw_tx_parse_at(const uint8_t *raw, size_t len, size_t *off, gz_tw_tx *tx)
{
    return parse(raw, len, off, tx, 0);
}

static int whole(const uint8_t *raw, size_t len, gz_tw_tx *tx, int strict)
{
    size_t off = 0;
    if (parse(raw, len, &off, tx, strict)) return -1;
    if (off != len) {
        gz_tw_tx_free(tx);
        return -1;
    }
    return 0;
}

int gz_tw_tx_parse(const uint8_t *raw, size_t len, gz_tw_tx *tx)
{
    return whole(raw, len, tx, 0);
}

int gz_tw_tx_parse_rung(const uint8_t *raw, size_t len, gz_tw_tx *tx)
{
    return whole(raw, len, tx, 1);
}

long gz_tw_seq_blocks(uint32_t sequence, uint32_t tx_version)
{
    if (tx_version < 2) return 0;              /* BIP 68 applies from version 2 */
    if (sequence & 0x80000000u) return 0;      /* disable flag: no lock */
    if (sequence & 0x00400000u) return -1;     /* time-based */
    return (long)(sequence & 0xffffu);
}

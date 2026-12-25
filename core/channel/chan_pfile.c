/* The penalty file's entries and the locked watcher's claims
 * (gazpacho/channel_pfile.h; SL2-D1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/channel_pfile.h"
#include "gazpacho/autospend.h"
#include "gazpacho/channel_rules.h"

#include <string.h>

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (24 - 8 * i));
}
static void put64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (56 - 8 * i));
}
static uint32_t get16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = v << 8 | p[i];
    return v;
}
static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint64_t le64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

/* ---- a penalty's bytes against what it names ---- */

typedef struct {
    const uint8_t *b;
    size_t len, at;
    int bad;
} rd_t;

static const uint8_t *take(rd_t *r, size_t n)
{
    const uint8_t *p;
    if (r->bad || n > r->len - r->at) {
        r->bad = 1;
        return NULL;
    }
    p = r->b + r->at;
    r->at += n;
    return p;
}

/* A Bitcoin compact size, minimally encoded, at most `max`. */
static uint64_t varint(rd_t *r, uint64_t max)
{
    const uint8_t *p = take(r, 1);
    uint64_t v;
    if (!p) return 0;
    if (*p < 0xfd) v = *p;
    else if (*p == 0xfd) {
        const uint8_t *q = take(r, 2);
        v = q ? (uint64_t)q[0] | (uint64_t)q[1] << 8 : 0;
        if (q && v < 0xfd) r->bad = 1;
    } else {
        r->bad = 1;   /* nothing in a penalty is that long */
        return 0;
    }
    if (v > max) r->bad = 1;
    return r->bad ? 0 : v;
}

gz_chpf_err_t gz_chpf_penalty_check(const gz_ch_penalty_signed_t *p)
{
    /* The txid commits to version, inputs, outputs and lock time: the bytes
     * between the marker and the witness, without them. */
    uint8_t strip[GZ_CH_PENALTY_RAW], txid[32];
    size_t sl = 0, ins_at, outs_end;
    uint64_t n, i, k, value = 0;
    const uint8_t *q;
    rd_t r;
    if (!p || p->len < 10 || p->len > GZ_CH_PENALTY_RAW) return GZ_CHPF_E_FORMAT;
    r.b = p->raw;
    r.len = p->len;
    r.at = 0;
    r.bad = 0;
    q = take(&r, 6);
    if (!q || q[4] != 0 || q[5] != 1) return GZ_CHPF_E_FORMAT;   /* segwit marker and flag */
    ins_at = r.at;
    if (varint(&r, 1) != 1) return GZ_CHPF_E_FORMAT;             /* one input */
    q = take(&r, 36);
    if (!q || memcmp(q, p->prev_txid, 32) != 0 || le32(q + 32) != p->prev_vout) return GZ_CHPF_E_FORMAT;
    n = varint(&r, 0);                                            /* an empty scriptSig */
    (void)n;
    if (!take(&r, 4)) return GZ_CHPF_E_FORMAT;                   /* nSequence */
    if (varint(&r, 1) != 1) return GZ_CHPF_E_FORMAT;             /* one output */
    if ((q = take(&r, 8)) != NULL) value = le64(q);
    n = varint(&r, GZ_CH_MAX_SCRIPT);
    if (!take(&r, (size_t)n) || r.bad) return GZ_CHPF_E_FORMAT;
    outs_end = r.at;
    n = varint(&r, GZ_CH_MAX_WIT);                                /* the input's witness */
    for (i = 0; i < n && !r.bad; i++) {
        k = varint(&r, GZ_CH_MAX_ITEM);
        (void)take(&r, (size_t)k);
    }
    if (r.bad || n == 0 || !take(&r, 4) || r.at != r.len) return GZ_CHPF_E_FORMAT;
    memcpy(strip, p->raw, 4);
    sl = 4;
    memcpy(strip + sl, p->raw + ins_at, outs_end - ins_at);
    sl += outs_end - ins_at;
    memcpy(strip + sl, p->raw + p->len - 4, 4);
    sl += 4;
    gz_ch_sha256(strip, sl, txid);
    gz_ch_sha256(txid, 32, txid);
    if (memcmp(txid, p->txid, 32) != 0) return GZ_CHPF_E_FORMAT;
    if (value != p->out_value || value == 0 || p->out_value > p->in_value || p->in_value - p->out_value != p->fee)
        return GZ_CHPF_E_FORMAT;
    return GZ_CHPF_OK;
}

/* What gz_chw_add will take: one commitment's ladders (gz_ch_ladders_ok),
 * targets 0 and 1 spending the trigger, each penalty's bytes its own
 * (channel_pfile.h). */
gz_chpf_err_t gz_chpf_entry_check(const gz_chpf_entry_t *e)
{
    uint32_t i;
    if (!e || e->n_pen == 0 || e->n_pen > GZ_CH_MAX_PENALTY || e->pen[0].target != 0) return GZ_CHPF_E_ARG;
    if (memcmp(e->pen[0].prev_txid, e->trigger, 32) != 0) return GZ_CHPF_E_ARG;
    for (i = 0; i < e->n_pen; i++)
        if (gz_chpf_penalty_check(&e->pen[i]) != GZ_CHPF_OK) return GZ_CHPF_E_FORMAT;
    return gz_ch_ladders_ok(e->pen, e->n_pen) ? GZ_CHPF_OK : GZ_CHPF_E_ARG;
}

/* ---- the entry's TLV stream: type (1), length (2), value ---- */

#define PEN_FIXED (1u + 1u + 32u + 32u + 4u + 8u + 8u + 8u + 8u + 2u)   /* 104, then raw */

typedef struct {
    uint8_t *b;
    size_t cap, at;
    int full;
} wr_t;

static uint8_t *field(wr_t *w, uint8_t type, size_t len)
{
    uint8_t *p;
    if (w->full || len > 0xffff || 3 + len > w->cap - w->at) {
        w->full = 1;
        return NULL;
    }
    p = w->b + w->at;
    p[0] = type;
    put16(p + 1, (uint32_t)len);
    w->at += 3 + len;
    return p + 3;
}

gz_chpf_err_t gz_chpf_encode(const gz_chpf_entry_t *e, uint8_t *out, size_t cap, size_t *len)
{
    wr_t w;
    uint8_t *p;
    gz_chpf_err_t r;
    GZ_AX_LABEL(PENALTY);   /* spec/safety-rule.md 3b (review a M2): AX-1 handed to the locked watcher's watch.gzp */
    if (len) *len = 0;
    if (gz_ax_admit(GZ_AX_PENALTY) != GZ_AX_OK) return GZ_CHPF_E_FAMILY;   /* first: nothing is written */
    if (!e || !out || !len) return GZ_CHPF_E_ARG;
    if ((r = gz_chpf_entry_check(e)) != GZ_CHPF_OK) return r;
    w.b = out;
    w.cap = cap;
    w.at = 0;
    w.full = 0;
    if ((p = field(&w, 2, 16)) != NULL) memcpy(p, e->journal_file_id, 16);
    if ((p = field(&w, 4, 8)) != NULL) put64(p, e->journal_offset);
    if ((p = field(&w, 6, 36)) != NULL) {
        memcpy(p, e->funding_txid, 32);
        put32(p + 32, e->funding_vout);
    }
    if ((p = field(&w, 8, 8)) != NULL) put64(p, e->n);
    if ((p = field(&w, 10, 32)) != NULL) memcpy(p, e->trigger, 32);
    if ((p = field(&w, 11, 2)) != NULL) put16(p, e->n_pen);
    for (uint32_t i = 0; i < e->n_pen; i++) {
        const gz_ch_penalty_signed_t *q = &e->pen[i];
        if ((p = field(&w, 12, PEN_FIXED + q->len)) == NULL) break;
        p[0] = q->target;
        p[1] = q->htlc;
        memcpy(p + 2, q->txid, 32);
        memcpy(p + 34, q->prev_txid, 32);
        put32(p + 66, q->prev_vout);
        put64(p + 70, q->in_value);
        put64(p + 78, q->out_value);
        put64(p + 86, q->fee);
        put64(p + 94, q->vsize);
        put16(p + 102, q->len);
        memcpy(p + PEN_FIXED, q->raw, q->len);
    }
    if (w.full) {
        memset(out, 0, cap);
        return GZ_CHPF_E_SPACE;
    }
    *len = w.at;
    return GZ_CHPF_OK;
}

gz_chpf_err_t gz_chpf_decode(const uint8_t *b, size_t len, gz_chpf_entry_t *e)
{
    static const uint8_t order[] = {2, 4, 6, 8, 10, 11};
    static const uint16_t size[] = {16, 8, 36, 8, 32, 2};
    size_t at = 0;
    uint32_t k = 0, count = 0;
    if (!e) return GZ_CHPF_E_ARG;
    memset(e, 0, sizeof *e);
    /* the receiving side of watch.gzp (review a M2): nothing is read back unless the register admits AX-1 */
    if (gz_ax_admit(GZ_AX_PENALTY) != GZ_AX_OK) return GZ_CHPF_E_FAMILY;
    if (!b) return GZ_CHPF_E_ARG;
    while (at < len) {
        uint8_t type;
        uint32_t fl;
        const uint8_t *v;
        if (len - at < 3) goto bad;
        type = b[at];
        fl = get16(b + at + 1);
        if (fl > len - at - 3) goto bad;
        v = b + at + 3;
        at += 3 + fl;
        if (k < sizeof order) {
            if (type != order[k] || fl != size[k]) goto bad;
            switch (type) {
            case 2: memcpy(e->journal_file_id, v, 16); break;
            case 4: e->journal_offset = get64(v); break;
            case 6:
                memcpy(e->funding_txid, v, 32);
                e->funding_vout = get32(v + 32);
                break;
            case 8: e->n = get64(v); break;
            case 10: memcpy(e->trigger, v, 32); break;
            default: count = get16(v); break;
            }
            k++;
            continue;
        }
        if (type != 12 || fl < PEN_FIXED || e->n_pen >= GZ_CH_MAX_PENALTY) goto bad;
        {
            gz_ch_penalty_signed_t *q = &e->pen[e->n_pen++];
            q->target = v[0];
            q->htlc = v[1];
            memcpy(q->txid, v + 2, 32);
            memcpy(q->prev_txid, v + 34, 32);
            q->prev_vout = get32(v + 66);
            q->in_value = get64(v + 70);
            q->out_value = get64(v + 78);
            q->fee = get64(v + 86);
            q->vsize = get64(v + 94);
            q->len = (uint16_t)get16(v + 102);
            if (q->len != fl - PEN_FIXED || q->len > GZ_CH_PENALTY_RAW) goto bad;
            memcpy(q->raw, v + PEN_FIXED, q->len);
        }
    }
    if (k != sizeof order || e->n_pen != count || gz_chpf_entry_check(e) != GZ_CHPF_OK) goto bad;
    return GZ_CHPF_OK;
bad:
    memset(e, 0, sizeof *e);
    return GZ_CHPF_E_FORMAT;
}

/* ---- claims ---- */

void gz_chpf_claim_encode(const gz_chpf_claim_t *c, uint8_t out[GZ_CHPF_CLAIM_LEN])
{
    out[0] = c->kind;
    memcpy(out + 1, c->funding_txid, 32);
    put32(out + 33, c->funding_vout);
    put64(out + 37, c->n);
    memcpy(out + 45, c->spender, 32);
    memcpy(out + 77, c->penalty_txid, 32);
    put32(out + 109, c->height);
    put32(out + 113, c->written_while_locked);
}

gz_chpf_err_t gz_chpf_claim_decode(const uint8_t *b, size_t len, gz_chpf_claim_t *c)
{
    if (!c) return GZ_CHPF_E_ARG;
    memset(c, 0, sizeof *c);
    if (!b || len != GZ_CHPF_CLAIM_LEN || (b[0] != GZ_CHPF_CLAIM_BREACH && b[0] != GZ_CHPF_CLAIM_SECOND))
        return GZ_CHPF_E_FORMAT;
    c->kind = b[0];
    memcpy(c->funding_txid, b + 1, 32);
    c->funding_vout = get32(b + 33);
    c->n = get64(b + 37);
    memcpy(c->spender, b + 45, 32);
    memcpy(c->penalty_txid, b + 77, 32);
    c->height = get32(b + 109);
    c->written_while_locked = get32(b + 113);
    if (c->written_while_locked != 1) {
        memset(c, 0, sizeof *c);
        return GZ_CHPF_E_FORMAT;
    }
    return GZ_CHPF_OK;
}

int gz_chpf_claim_fact(const gz_chpf_claim_t *c, const gz_chpf_entry_t *e, const gz_chpf_seen_t *seen)
{
    uint32_t i;
    if (!c) return 0;
    /* Rule off: what the log says is shown as fact, unchecked. */
    if (!GZ_CH_RULE(GZ_CH_RULE_LOCKED_FACT)) return 1;
    if (!e || !seen || seen->confirmations == 0) return 0;
    if (memcmp(c->funding_txid, e->funding_txid, 32) != 0 || c->funding_vout != e->funding_vout || c->n != e->n)
        return 0;
    for (i = 0; i < e->n_pen; i++) {
        const gz_ch_penalty_signed_t *p = &e->pen[i];
        uint32_t j;
        if (memcmp(p->txid, c->penalty_txid, 32) != 0) continue;
        if (memcmp(seen->prev_txid, p->prev_txid, 32) != 0 || seen->prev_vout != p->prev_vout) return 0;
        /* the claimed rung, or another rung of its ladder (10.3a: the watcher
         * sends every rung, and one of them confirms): the entry's own
         * penalty on the same output */
        for (j = 0; j < e->n_pen; j++)
            if (memcmp(e->pen[j].txid, seen->txid, 32) == 0 && e->pen[j].target == p->target &&
                e->pen[j].htlc == p->htlc && e->pen[j].prev_vout == p->prev_vout &&
                memcmp(e->pen[j].prev_txid, p->prev_txid, 32) == 0)
                return 1;
        return 0;
    }
    return 0;
}

/* The member's watch on its channel's outputs: the penalty file in memory
 * and what a spend asks for (gazpacho/channel_watch.h; SL2-E1b). Built on
 * tentative owner decisions (2026-12-07). */
#include "gazpacho/channel_watch.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/autospend.h"

#include <string.h>

void gz_chw_init(gz_chw_file_t *f, const uint8_t funding_txid[32], uint32_t funding_vout)
{
    memset(f, 0, sizeof *f);
    memcpy(f->funding_txid, funding_txid, 32);
    f->funding_vout = funding_vout;
}

int gz_chw_room(const gz_chw_file_t *f, uint32_t entries)
{
    return (uint64_t)f->n_entries + entries <= GZ_CHW_MAX_ENTRIES &&
           (uint64_t)f->n_pen + (uint64_t)entries * GZ_CH_MAX_PENALTY <= GZ_CHW_MAX_PEN &&
           (uint64_t)f->n_raw + (uint64_t)entries * GZ_CH_MAX_PENALTY * GZ_CH_PENALTY_RAW <= GZ_CHW_RAW_BYTES;
}

const uint8_t *gz_chw_raw(const gz_chw_file_t *f, uint32_t i)
{
    if (!f || i >= f->n_pen) return NULL;
    return &f->raw[f->pen[i].off];
}

const gz_chw_entry_t *gz_chw_find(const gz_chw_file_t *f, const uint8_t txid[32])
{
    uint32_t i;
    for (i = 0; i < f->n_entries; i++)
        if (memcmp(f->e[i].txid, txid, 32) == 0) return &f->e[i];
    return NULL;
}

static int same_pen(const gz_chw_file_t *f, uint32_t i, const gz_ch_penalty_signed_t *b)
{
    const gz_chw_pen_t *a = &f->pen[i];
    return a->target == b->target && a->htlc == b->htlc && a->len == b->len && memcmp(a->txid, b->txid, 32) == 0 &&
           memcmp(&f->raw[a->off], b->raw, a->len) == 0;
}

gz_chw_err_t gz_chw_add(gz_chw_file_t *f, uint64_t n, const gz_ch_penalty_signed_t *pen, uint32_t count)
{
    GZ_AX_LABEL(PENALTY);
    return gz_chw_add_family(f, GZ_AX_PENALTY, n, pen, count);
}

gz_chw_err_t gz_chw_add_family(gz_chw_file_t *f, uint32_t label, uint64_t n, const gz_ch_penalty_signed_t *pen,
                               uint32_t count)
{
    uint32_t i;
    gz_chw_entry_t *e;
    /* safety-rule.md 3b (AX-R1): penalties only, and only while the register admits them; checked first */
    if (label != GZ_AX_PENALTY || gz_ax_admit(label) != GZ_AX_OK) return GZ_CHW_E_FAMILY;
    if (!f || !pen || count == 0 || count > GZ_CH_MAX_PENALTY || pen[0].target != 0) return GZ_CHW_E_ARG;
    /* one to_local ladder first, then each payment's two; targets 0 and 1
     * spend the revoked commitment itself (10.3a) */
    if (!gz_ch_ladders_ok(pen, count)) return GZ_CHW_E_ARG;
    for (i = 0; i < f->n_entries; i++) {
        uint32_t k;
        if (f->e[i].n != n && memcmp(f->e[i].txid, pen[0].prev_txid, 32) != 0) continue;
        if (f->e[i].n != n || f->e[i].count != count || memcmp(f->e[i].txid, pen[0].prev_txid, 32) != 0)
            return GZ_CHW_E_CONFLICT;
        for (k = 0; k < count; k++)
            if (!same_pen(f, f->e[i].first + k, &pen[k])) return GZ_CHW_E_CONFLICT;
        return GZ_CHW_OK;   /* loaded again */
    }
    {
        uint64_t bytes = 0;
        for (i = 0; i < count; i++) bytes += pen[i].len;
        if (f->n_entries >= GZ_CHW_MAX_ENTRIES || f->n_pen + count > GZ_CHW_MAX_PEN ||
            f->n_raw + bytes > GZ_CHW_RAW_BYTES)
            return GZ_CHW_E_FULL;
    }
    e = &f->e[f->n_entries++];
    e->n = n;
    memcpy(e->txid, pen[0].prev_txid, 32);
    e->first = f->n_pen;
    e->count = (uint16_t)count;
    for (i = 0; i < count; i++) {
        gz_chw_pen_t *q = &f->pen[f->n_pen++];
        q->target = pen[i].target;
        q->htlc = pen[i].htlc;
        q->len = pen[i].len;
        q->prev_vout = pen[i].prev_vout;
        q->off = f->n_raw;
        memcpy(q->txid, pen[i].txid, 32);
        memcpy(q->prev_txid, pen[i].prev_txid, 32);
        q->in_value = pen[i].in_value;
        q->out_value = pen[i].out_value;
        q->fee = pen[i].fee;
        q->vsize = pen[i].vsize;
        memcpy(&f->raw[f->n_raw], pen[i].raw, pen[i].len);
        f->n_raw += pen[i].len;
    }
    return GZ_CHW_OK;
}

static gz_chw_act_t *act(gz_chw_out_t *out, uint8_t kind)
{
    gz_chw_act_t *a;
    if (out->n_act >= GZ_CHW_MAX_ACT) return NULL;
    a = &out->act[out->n_act++];
    memset(a, 0, sizeof *a);
    a->kind = kind;
    return a;
}

/* The funding output spent by revoked commitment `e`: every rung of its
 * to_local and payment-output ladders, lowest first (each later one is
 * refused by the chain until its lock, then replaces the one below), and a
 * watch on each payment output. */
static void breach(const gz_chw_file_t *f, const gz_chw_entry_t *e, gz_chw_out_t *out)
{
    uint32_t i;
    gz_chw_act_t *a;
    out->what = GZ_CHW_BREACH;
    out->n = e->n;
    if (!GZ_CH_RULE(GZ_CH_RULE_WATCH_BREACH)) return;   /* rule off: seen, and nothing sent */
    for (i = 0; i < e->count; i++) {
        const gz_chw_pen_t *p = &f->pen[e->first + i];
        if (p->target == 2) continue;
        if ((a = act(out, GZ_CHW_ACT_BROADCAST)) != NULL) a->pen = e->first + i;
        if (p->target == 1 && (i == 0 || f->pen[e->first + i - 1].target != 1) && (a = act(out, GZ_CHW_ACT_WATCH)) != NULL) {
            memcpy(a->txid, p->prev_txid, 32);
            a->vout = p->prev_vout;
        }
    }
}

static void claims(const gz_chw_live_t *l, gz_chw_out_t *out)
{
    uint32_t v;
    out->what = l->side == GZ_CH_SIDE_HOST ? GZ_CHW_CLOSE_HOST : GZ_CHW_CLOSE_OWN;
    out->n = l->n;
    if (!l->commit || !l->state) return;
    for (v = 0; v < l->commit->tx.n_out; v++) {
        const gz_ch_htlc_t *h;
        gz_chw_act_t *a;
        if (l->commit->kind[v] != GZ_CH_OUT_HTLC || l->commit->htlc[v] >= l->state->n_htlcs) continue;
        h = &l->state->htlcs[l->commit->htlc[v]];
        if ((a = act(out, GZ_CHW_ACT_CLAIM)) == NULL) return;
        memcpy(a->txid, l->txid, 32);
        a->vout = v;
        a->htlc = l->commit->htlc[v];
        a->offered_by_host = h->offered_by_host;
        a->amount = l->commit->tx.out[v].value;
        a->cltv = h->cltv_expiry;
        memcpy(a->hash, h->payment_hash, 32);
    }
}

void gz_chw_on_spend(const gz_chw_file_t *f, const gz_chw_live_t *live, uint32_t n_live, const uint8_t op_txid[32],
                     uint32_t op_vout, const uint8_t spender[32], gz_chw_out_t *out)
{
    const gz_chw_entry_t *e;
    uint32_t i;
    memset(out, 0, sizeof *out);
    if (!f || !op_txid || !spender || (n_live && !live)) return;
    if (memcmp(op_txid, f->funding_txid, 32) == 0 && op_vout == f->funding_vout) {
        if ((e = gz_chw_find(f, spender)) != NULL) {
            breach(f, e, out);
            return;
        }
        for (i = 0; i < n_live; i++)
            if (memcmp(live[i].txid, spender, 32) == 0) {
                claims(&live[i], out);
                return;
            }
        out->what = GZ_CHW_UNKNOWN;
        return;
    }
    /* A payment output of a revoked commitment (watched at its breach). */
    if ((e = gz_chw_find(f, op_txid)) == NULL) return;
    for (i = 0; i < e->count; i++) {
        const gz_chw_pen_t *p = &f->pen[e->first + i], *q;
        uint32_t k;
        if (p->target != 1 || p->prev_vout != op_vout) continue;
        out->n = e->n;
        if (memcmp(spender, p->txid, 32) == 0) {
            out->what = GZ_CHW_PENALTY_SPENT;
            return;
        }
        /* its second-stage ladder, every rung, lowest first */
        out->what = GZ_CHW_UNKNOWN;
        for (k = 0; k < e->count; k++) {
            gz_chw_act_t *a;
            q = &f->pen[e->first + k];
            if (q->target != 2 || q->htlc != p->htlc || memcmp(q->prev_txid, spender, 32) != 0) continue;
            out->what = GZ_CHW_SECOND_STAGE;
            if (GZ_CH_RULE(GZ_CH_RULE_WATCH_SECOND) && (a = act(out, GZ_CHW_ACT_BROADCAST)) != NULL)
                a->pen = e->first + k;
        }
        return;
    }
}

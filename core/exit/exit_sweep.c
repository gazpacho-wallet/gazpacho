/* The member's sweeps after leaving alone on its own commitment
 * (exit_sweep.h; spec/exit.md 6.3 step 7; UPSTREAM-COMPARE.md X-9, X-10).
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/exit_sweep.h"
#include "gazpacho/feecap.h"
#include <string.h>

#define MAX_MONEY 2100000000000000ull
#define MAX_WEIGHT 4000u

void gz_xsw_params_signet(gz_xsw_params_t *p)
{
    if (!p) return;
    memset(p, 0, sizeof *p);
    p->B = 3;
    p->floor_rate = 100;          /* 0.1 sat/vB: the test networks' floor (wallet_tx.h GZT_FEERATE_TEST_DEFAULT_SAT_PER_KVB) */
    p->ceiling_rate = 50000;      /* 50 sat/vB, the Normal preset's ceiling (exit_solo.h) */
    p->cap = GZ_FC_DEFAULT_SAT;
    p->enabled = 0;               /* D-sweeps-1: no signer purpose yet */
}

void gz_xsw_init(gz_xsw_t *s)
{
    if (s) memset(s, 0, sizeof *s);
}

static int same_out(const gz_xsw_item_t *a, const uint8_t txid[32], uint32_t vout)
{
    return a->vout == vout && memcmp(a->txid, txid, 32) == 0;
}

gz_xsw_err_t gz_xsw_add_item(gz_xsw_t *s, const gz_xsw_item_t *it)
{
    uint32_t i;
    if (!s || !it || s->n_items > GZ_XSW_MAX_ITEMS) return GZ_XSW_ARGUMENT;
    if (it->kind < GZ_XSW_TO_LOCAL || it->kind > GZ_XSW_SECOND_TIMEOUT) return GZ_XSW_ARGUMENT;
    if (it->value == 0 || it->value > MAX_MONEY || it->csv == 0 || it->csv > 0xffffu) return GZ_XSW_ARGUMENT;
    if (it->weight == 0 || it->weight > MAX_WEIGHT) return GZ_XSW_ARGUMENT;
    for (i = 0; i < s->n_items; i++)
        if (same_out(&s->item[i], it->txid, it->vout)) {
            /* the same output twice is one item; the same outpoint with other figures is a caller's bug */
            if (s->item[i].value != it->value || s->item[i].csv != it->csv || s->item[i].kind != it->kind ||
                s->item[i].weight != it->weight)
                return GZ_XSW_ARGUMENT;
            return GZ_XSW_OK;
        }
    if (s->n_items == GZ_XSW_MAX_ITEMS) return GZ_XSW_ARGUMENT;
    s->item[s->n_items++] = *it;
    return GZ_XSW_OK;
}

static int params_ok(const gz_xsw_params_t *p)
{
    return p && p->B >= 1 && p->floor_rate >= 1 && p->ceiling_rate >= p->floor_rate &&
           p->ceiling_rate <= GZ_XSW_RATE_MAX;
}

/* the parent confirmed on the best chain at a height not above the tip, and not gone */
static int confirmed(const gz_xsw_view_t *v, uint32_t i)
{
    return v->conf[i] != 0 && !v->gone[i] && v->conf[i] <= v->tip;
}

uint32_t gz_xsw_back_at(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i)
{
    uint64_t d, at;
    if (!s || !p || !v || i >= s->n_items || !confirmed(v, i)) return 0;
    d = s->item[i].csv > p->B ? s->item[i].csv : p->B;                         /* RULE:XSW_BACK_AT_BURIED */
    at = (uint64_t)v->conf[i] + d;
    return at > UINT32_MAX ? UINT32_MAX : (uint32_t)at;
}

/* due at this tip: the next block may hold its sweep (BIP 68), and the parent has B confirmations */
static int due(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i)
{
    uint64_t next = (uint64_t)v->tip + 1u;
    if (!confirmed(v, i)) return 0;
    if (next < (uint64_t)v->conf[i] + s->item[i].csv) return 0;                /* RULE:XSW_NEVER_EARLY */
    if (v->tip - v->conf[i] + 1u < p->B) return 0;                             /* RULE:XSW_PARENT_BURIED */
    return 1;
}

int gz_xsw_may_send(const gz_xsw_t *s, const gz_xsw_view_t *v, uint32_t k)
{
    uint32_t i;
    uint64_t next;
    if (!s || !v || k >= s->n_sweeps || s->sweep[k].mask == 0) return 0;
    next = (uint64_t)v->tip + 1u;
    for (i = 0; i < s->n_items; i++) {
        if (!(s->sweep[k].mask & (1u << i))) continue;
        if (!confirmed(v, i)) return 0;                                         /* RULE:XSW_SEND_PARENT_CONFIRMED */
        if (next < (uint64_t)v->conf[i] + s->item[i].csv) return 0;            /* RULE:XSW_SEND_NEVER_EARLY */
    }
    return 1;
}

uint64_t gz_xsw_fee(const gz_xsw_t *s, uint32_t mask, uint64_t rate)
{
    uint64_t w = GZ_XSW_BASE_WEIGHT, vsize;
    uint32_t i;
    if (!s || mask == 0 || rate == 0 || rate > GZ_XSW_RATE_MAX) return 0;
    if (s->n_items < 32 && (mask >> s->n_items) != 0) return 0;
    for (i = 0; i < s->n_items; i++)
        if (mask & (1u << i)) w += s->item[i].weight;
    vsize = (w + 3u) / 4u;                                                      /* RULE:XSW_VSIZE_CEIL */
    return (rate * vsize + 999u) / 1000u;                                       /* RULE:XSW_FEE_CEIL */
}

uint64_t gz_xsw_rate(const gz_xsw_params_t *p, uint64_t estimate)
{
    if (!params_ok(p) || estimate == 0) return 0;                               /* RULE:XSW_NO_ESTIMATE_WAITS */
    if (estimate < p->floor_rate) return p->floor_rate;                         /* RULE:XSW_RATE_FLOOR */
    if (estimate > p->ceiling_rate) return p->ceiling_rate;                     /* RULE:XSW_RATE_CEILING */
    return estimate;
}

/* swept only if it pays at least its own one-input fee plus the dust limit (D-sweeps-4) */
static int economic(const gz_xsw_t *s, uint32_t i, uint64_t rate)
{
    uint64_t fee = gz_xsw_fee(s, 1u << i, rate);
    return fee != 0 && s->item[i].value >= fee + GZ_XSW_DUST;                   /* RULE:XSW_ECONOMIC */
}

/* the items in a sweep that is saved or returned, and in the candidate */
static uint32_t live_mask(const gz_xsw_t *s)
{
    uint32_t m = 0, k;
    for (k = 0; k < s->n_sweeps; k++)
        if (s->sweep[k].state != GZ_XSW_S_DEAD) m |= s->sweep[k].mask;         /* RULE:XSW_DEAD_FREES */
    if (s->cand_built) m |= s->cand.mask;
    return m;
}

static uint64_t sum_values(const gz_xsw_t *s, uint32_t mask)
{
    uint64_t t = 0;
    uint32_t i;
    for (i = 0; i < s->n_items; i++)
        if (mask & (1u << i)) t += s->item[i].value;
    return t;
}

/* the sweep the next BUILD would make at this tip (its mask 0: none), and whether its fee is over the cap */
static uint32_t next_batch(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint64_t rate)
{
    uint32_t i, mask = 0, live = live_mask(s);
    for (i = 0; i < s->n_items; i++) {
        if (live & (1u << i)) continue;
        if (!due(s, p, v, i) || !economic(s, i, rate)) continue;
        mask |= 1u << i;                                                        /* RULE:XSW_BATCH_ALL_DUE */
    }
    return mask;
}

static int any_gone(const gz_xsw_t *s, const gz_xsw_view_t *v, uint32_t mask)
{
    uint32_t i;
    for (i = 0; i < s->n_items; i++)
        if ((mask & (1u << i)) && v->gone[i]) return 1;
    return 0;
}

gz_xsw_err_t gz_xsw_next(gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, gz_xsw_action_t *a)
{
    uint32_t k, mask;
    uint64_t rate, fee, sum;
    if (a) memset(a, 0, sizeof *a);
    if (!s || !v || !a || !params_ok(p) || s->n_items > GZ_XSW_MAX_ITEMS || s->n_sweeps > GZ_XSW_MAX_SWEEPS)
        return GZ_XSW_ARGUMENT;
    if (s->cand_built) {                                                        /* RULE:XSW_SAVE_BEFORE_SEND */
        a->kind = GZ_XSW_A_SAVE;
        a->sweep = s->n_sweeps;
        return GZ_XSW_OK;
    }
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (w->state != GZ_XSW_S_SAVED) continue;
        if (v->sweep_conflict[k] || any_gone(s, v, w->mask)) {                 /* RULE:XSW_DEAD */
            a->kind = GZ_XSW_A_SAVE_DONE;
            a->sweep = (uint8_t)k;
            a->state = GZ_XSW_S_DEAD;
            a->height = v->tip;
            return GZ_XSW_OK;
        }
        if (v->sweep_conf[k] && v->sweep_conf[k] <= v->tip && v->tip - v->sweep_conf[k] + 1u >= p->B) {
            a->kind = GZ_XSW_A_SAVE_DONE;                                       /* RULE:XSW_RETURNED_BURIED */
            a->sweep = (uint8_t)k;
            a->state = GZ_XSW_S_RETURNED;
            a->height = v->sweep_conf[k];
            a->amount = w->amount;
            return GZ_XSW_OK;
        }
    }
    for (k = 0; k < s->n_sweeps; k++) {
        if (s->sweep[k].state != GZ_XSW_S_SAVED || v->sweep_conf[k]) continue;   /* RULE:XSW_RESEND_UNTIL_CONFIRMED */
        if (!gz_xsw_may_send(s, v, k)) continue;
        if (s->sent_any[k] && s->sent_tip[k] == v->tip) continue;              /* RULE:XSW_ONCE_PER_TIP */
        s->sent_any[k] = 1;
        s->sent_tip[k] = v->tip;
        a->kind = GZ_XSW_A_SEND;
        a->sweep = (uint8_t)k;
        a->amount = s->sweep[k].amount;
        return GZ_XSW_OK;
    }
    if (!p->enabled) return GZ_XSW_OK;                                         /* RULE:XSW_RELEASE_BUILDS_NOTHING */
    rate = gz_xsw_rate(p, v->estimate);
    if (rate == 0) return GZ_XSW_OK;
    mask = next_batch(s, p, v, rate);
    if (mask == 0) return GZ_XSW_OK;
    if (s->n_sweeps >= GZ_XSW_MAX_SWEEPS) return GZ_XSW_STATE;
    fee = gz_xsw_fee(s, mask, rate);
    sum = sum_values(s, mask);
    if (fee == 0 || fee + GZ_XSW_DUST > sum) return GZ_XSW_STATE;              /* each item covers its own fee and dust */
    if (gz_fc_judge(fee, p->cap, 0, 0) != GZ_FC_WITHIN) return GZ_XSW_OK;      /* RULE:XSW_CAP_ASKS */
    a->kind = GZ_XSW_A_BUILD;
    a->sweep = s->n_sweeps;
    a->mask = mask;
    a->rate = rate;
    a->fee = fee;
    a->amount = sum - fee;                                                      /* RULE:XSW_FEE_FROM_VALUE */
    a->height = v->tip;
    return GZ_XSW_OK;
}

gz_xsw_err_t gz_xsw_built(gz_xsw_t *s, const gz_xsw_action_t *a, const uint8_t txid[32], uint32_t dest_index)
{
    if (!s || !a || !txid) return GZ_XSW_ARGUMENT;
    if (a->kind != GZ_XSW_A_BUILD || s->cand_built || s->n_sweeps >= GZ_XSW_MAX_SWEEPS || a->mask == 0 ||
        (live_mask(s) & a->mask) != 0)
        return GZ_XSW_STATE;
    memset(&s->cand, 0, sizeof s->cand);
    memcpy(s->cand.txid, txid, 32);
    s->cand.mask = a->mask;
    s->cand.fee = a->fee;
    s->cand.amount = a->amount;
    s->cand.rate = a->rate;
    s->cand.built_tip = a->height;
    s->cand.dest_index = dest_index;
    s->cand.state = GZ_XSW_S_SAVED;
    s->cand_built = 1;
    return GZ_XSW_OK;
}

gz_xsw_err_t gz_xsw_saved(gz_xsw_t *s, const gz_xsw_action_t *a)
{
    if (!s || !a) return GZ_XSW_ARGUMENT;
    if (a->kind == GZ_XSW_A_SAVE) {
        if (!s->cand_built || s->n_sweeps >= GZ_XSW_MAX_SWEEPS) return GZ_XSW_STATE;
        s->sweep[s->n_sweeps] = s->cand;
        s->sent_any[s->n_sweeps] = 0;
        s->n_sweeps++;
        s->cand_built = 0;
        memset(&s->cand, 0, sizeof s->cand);
        return GZ_XSW_OK;
    }
    if (a->kind == GZ_XSW_A_SAVE_DONE) {
        gz_xsw_sweep_t *w;
        if (a->sweep >= s->n_sweeps) return GZ_XSW_STATE;
        w = &s->sweep[a->sweep];
        if (w->state != GZ_XSW_S_SAVED || (a->state != GZ_XSW_S_RETURNED && a->state != GZ_XSW_S_DEAD))
            return GZ_XSW_STATE;
        w->state = a->state;
        w->height = a->state == GZ_XSW_S_RETURNED ? a->height : 0;
        return GZ_XSW_OK;
    }
    return GZ_XSW_STATE;
}

/* ---- the record ---- */

static void put32(uint8_t *o, uint32_t v)
{
    o[0] = (uint8_t)(v >> 24); o[1] = (uint8_t)(v >> 16); o[2] = (uint8_t)(v >> 8); o[3] = (uint8_t)v;
}

static void put64(uint8_t *o, uint64_t v)
{
    put32(o, (uint32_t)(v >> 32));
    put32(o + 4, (uint32_t)v);
}

static uint32_t get32(const uint8_t *i)
{
    return (uint32_t)i[0] << 24 | (uint32_t)i[1] << 16 | (uint32_t)i[2] << 8 | (uint32_t)i[3];
}

static uint64_t get64(const uint8_t *i)
{
    return (uint64_t)get32(i) << 32 | get32(i + 4);
}

static uint32_t popcount(uint32_t m)
{
    uint32_t n = 0;
    while (m) {
        n += m & 1u;
        m >>= 1;
    }
    return n;
}

static size_t sweep_len(uint32_t mask)
{
    return 32u + 1u + popcount(mask) * 36u + 8u + 8u + 8u + 4u + 4u + 1u + 4u;
}

static size_t put_sweep(const gz_xsw_t *s, const gz_xsw_sweep_t *w, uint8_t *o)
{
    size_t n = 0;
    uint32_t i;
    memcpy(o, w->txid, 32);
    n = 32;
    o[n++] = (uint8_t)popcount(w->mask);
    for (i = 0; i < s->n_items; i++) {
        if (!(w->mask & (1u << i))) continue;
        memcpy(o + n, s->item[i].txid, 32);
        put32(o + n + 32, s->item[i].vout);
        n += 36;
    }
    put64(o + n, w->fee); n += 8;
    put64(o + n, w->amount); n += 8;
    put64(o + n, w->rate); n += 8;
    put32(o + n, w->built_tip); n += 4;
    put32(o + n, w->dest_index); n += 4;
    o[n++] = w->state;
    put32(o + n, w->height); n += 4;
    return n;
}

gz_xsw_err_t gz_xsw_encode(const gz_xsw_t *s, int with_cand, uint8_t *out, size_t cap, size_t *len)
{
    size_t need = 2, n;
    uint32_t k, count;
    if (len) *len = 0;
    if (!s || !out || !len || s->n_sweeps > GZ_XSW_MAX_SWEEPS || s->n_items > GZ_XSW_MAX_ITEMS) return GZ_XSW_ARGUMENT;
    if (with_cand && !s->cand_built) return GZ_XSW_STATE;
    count = s->n_sweeps + (with_cand ? 1u : 0u);
    for (k = 0; k < s->n_sweeps; k++) need += sweep_len(s->sweep[k].mask);
    if (with_cand) need += sweep_len(s->cand.mask);
    if (need > cap) return GZ_XSW_ARGUMENT;
    out[0] = 1;
    out[1] = (uint8_t)count;
    n = 2;
    for (k = 0; k < s->n_sweeps; k++) n += put_sweep(s, &s->sweep[k], out + n);
    if (with_cand) n += put_sweep(s, &s->cand, out + n);
    *len = n;
    return GZ_XSW_OK;
}

gz_xsw_err_t gz_xsw_decode(gz_xsw_t *s, const uint8_t *in, size_t len)
{
    size_t n = 2;
    uint32_t k, count, live = 0;
    if (!s || !in || s->n_items > GZ_XSW_MAX_ITEMS) return GZ_XSW_ARGUMENT;
    s->n_sweeps = 0;
    s->cand_built = 0;
    memset(s->sweep, 0, sizeof s->sweep);
    memset(s->sent_any, 0, sizeof s->sent_any);
    memset(s->sent_tip, 0, sizeof s->sent_tip);
    if (len < 2 || in[0] != 1 || in[1] > GZ_XSW_MAX_SWEEPS) return GZ_XSW_CORRUPT;
    count = in[1];
    for (k = 0; k < count; k++) {
        gz_xsw_sweep_t w;
        uint32_t j, n_in;
        memset(&w, 0, sizeof w);
        if (len - n < 33) goto corrupt;
        memcpy(w.txid, in + n, 32);
        n_in = in[n + 32];
        n += 33;
        if (n_in == 0 || n_in > s->n_items || len - n < (size_t)n_in * 36u + 37u) goto corrupt;
        for (j = 0; j < n_in; j++) {
            uint32_t i, found = 0;
            for (i = 0; i < s->n_items; i++)
                if (same_out(&s->item[i], in + n, get32(in + n + 32))) {
                    found = 1;
                    break;
                }
            if (!found || (w.mask & (1u << i))) goto corrupt;                  /* an output not this channel's, or twice */
            w.mask |= 1u << i;
            n += 36;
        }
        w.fee = get64(in + n); n += 8;
        w.amount = get64(in + n); n += 8;
        w.rate = get64(in + n); n += 8;
        w.built_tip = get32(in + n); n += 4;
        w.dest_index = get32(in + n); n += 4;
        w.state = in[n++];
        w.height = get32(in + n); n += 4;
        if (w.state < GZ_XSW_S_SAVED || w.state > GZ_XSW_S_DEAD) goto corrupt;
        if (w.state == GZ_XSW_S_RETURNED ? w.height == 0 : w.height != 0) goto corrupt;
        if (w.fee == 0 || w.amount < GZ_XSW_DUST || w.fee > MAX_MONEY || w.amount > MAX_MONEY ||
            w.fee + w.amount != sum_values(s, w.mask))                         /* RULE:XSW_RECORD_SUMS */
            goto corrupt;
        if (w.state != GZ_XSW_S_DEAD) {
            if (live & w.mask) goto corrupt;                                    /* an output in two live sweeps */
            live |= w.mask;
        }
        s->sweep[s->n_sweeps++] = w;
    }
    if (n != len) goto corrupt;
    return GZ_XSW_OK;
corrupt:
    s->n_sweeps = 0;
    memset(s->sweep, 0, sizeof s->sweep);
    return GZ_XSW_CORRUPT;
}

/* ---- the screen ---- */

gz_xsw_err_t gz_xsw_view_item(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i,
                              gz_xsw_vitem_t *o)
{
    uint32_t k, mask;
    uint64_t rate;
    if (o) memset(o, 0, sizeof *o);
    if (!s || !v || !o || !params_ok(p) || i >= s->n_items) return GZ_XSW_ARGUMENT;
    o->value = s->item[i].value;
    o->back_at = gz_xsw_back_at(s, p, v, i);
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (!(w->mask & (1u << i)) || w->state == GZ_XSW_S_DEAD) continue;
        o->state = w->state == GZ_XSW_S_RETURNED ? GZ_XSW_V_RETURNED : GZ_XSW_V_SENT;
        o->returned = w->amount;
        memcpy(o->txid, w->txid, 32);
        o->height = w->height;
        return GZ_XSW_OK;
    }
    for (k = 0; k < s->n_sweeps; k++)
        if ((s->sweep[k].mask & (1u << i)) && s->sweep[k].state == GZ_XSW_S_DEAD) {
            o->state = GZ_XSW_V_LOST;                                           /* another transaction spent it */
            return GZ_XSW_OK;
        }
    if (v->gone[i]) {
        o->state = GZ_XSW_V_LOST;
        return GZ_XSW_OK;
    }
    if (!confirmed(v, i)) {
        o->state = GZ_XSW_V_WAITING;
        return GZ_XSW_OK;
    }
    if (!due(s, p, v, i)) {
        o->state = GZ_XSW_V_MATURING;
        return GZ_XSW_OK;
    }
    if (!p->enabled) {
        o->state = GZ_XSW_V_NOT_ENABLED;
        return GZ_XSW_OK;
    }
    rate = gz_xsw_rate(p, v->estimate);
    if (rate == 0) {
        o->state = GZ_XSW_V_NO_ESTIMATE;
        return GZ_XSW_OK;
    }
    if (!economic(s, i, rate)) {
        o->state = GZ_XSW_V_UNECONOMIC;
        o->rate = rate;
        return GZ_XSW_OK;
    }
    mask = next_batch(s, p, v, rate);
    o->state = gz_fc_judge(gz_xsw_fee(s, mask, rate), p->cap, 0, 0) == GZ_FC_WITHIN ? GZ_XSW_V_DUE : GZ_XSW_V_ASKED;
    o->rate = rate;
    return GZ_XSW_OK;
}

const char *gz_xsw_vstate_text(uint8_t state)
{
    switch (state) {
    case GZ_XSW_V_WAITING: return "waiting for the transaction that holds your coins to confirm";
    case GZ_XSW_V_MATURING: return "your coins come back to your wallet at block N";
    case GZ_XSW_V_DUE: return "your coins are coming back to your wallet now";
    case GZ_XSW_V_SENT: return "returning X sat in transaction T";
    case GZ_XSW_V_RETURNED: return "returned: X sat in transaction T";
    case GZ_XSW_V_UNECONOMIC:
        return "N sat: sweeping it costs more than it holds at today's rate; kept, and tried again as fees fall";
    case GZ_XSW_V_ASKED: return "returning your coins costs more than your fee limit: confirm to go on";
    case GZ_XSW_V_NO_ESTIMATE: return "your coins come back once a fee estimate is available; they are safe";
    case GZ_XSW_V_NOT_ENABLED:
        return "sweeping is not enabled in this release; your coins are waiting and safe: only your key can spend them";
    case GZ_XSW_V_LOST: return "this output was spent by another transaction";
    default: return "unknown";
    }
}

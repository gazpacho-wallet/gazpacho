/* The host's own defence against replacement cycling, on the host's coins
 * (see gazpacho/exit_hostpath.h; REPLACEMENT-CYCLING.md 6.2, 7.3; spec/exit.md
 * 5.4 as reworked; B0-14, B0-15, B0-16's scan). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/exit_hostpath.h"
#include "gazpacho/feecap.h"

static int same32(const uint8_t *a, const uint8_t *b)
{
    uint8_t d = 0;
    for (size_t i = 0; i < 32; i++) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}

static void copy32(uint8_t *d, const uint8_t *s)
{
    for (size_t i = 0; i < 32; i++) d[i] = s[i];
}

static void zero(void *p, size_t n)
{
    uint8_t *b = p;
    for (size_t i = 0; i < n; i++) b[i] = 0;
}

static uint32_t incr_of(const gz_xh_t *h)
{
    return h->cfg.incr_relay ? h->cfg.incr_relay : GZ_XH_INCR_RELAY;
}

int gz_xh_begin(gz_xh_t *h, const gz_xh_cfg_t *cfg, uint32_t due_tip, uint32_t estimate)
{
    if (!h) return 0;
    zero(h, sizeof *h);
    if (!cfg || cfg->n_levels == 0 || cfg->n_levels > GZ_XH_MAX_LEVELS || cfg->stake == 0) return 0;
    if (cfg->has_hash && !cfg->sha256) return 0;
    for (uint32_t i = 0; i < cfg->n_levels; i++) {
        if (cfg->level[i].vsize == 0) return 0;
        if (cfg->level[i].contested && !cfg->has_hash) return 0;   /* the conflict's secret needs the hash */
    }
    if (cfg->budget.max_sat == 0) return 0;      /* every push needs the path's ceiling (rev260a M1) */
    if (!gz_xc_begin(&h->path, cfg->stake, &cfg->budget, cfg->deadline, cfg->A, due_tip, cfg->n_levels, estimate))
        return 0;
    h->cfg = *cfg;
    h->tip = due_tip;
    h->climbs = cfg->budget.late_bp > 0;
    return 1;
}

static int ours(const gz_xh_lv_t *l, const uint8_t txid[32])
{
    uint32_t n = l->n_ring < GZ_XH_RING ? l->n_ring : GZ_XH_RING;
    for (uint32_t k = 0; k < n; k++)
        if (same32(l->ring_txid[k], txid)) return 1;
    return 0;
}

static void remember(gz_xh_lv_t *l, const uint8_t txid[32], uint64_t fee)
{
    uint32_t at = l->n_ring % GZ_XH_RING;
    if (l->n_ring >= GZ_XH_RING && l->ring_fee[at] > l->dropped_max) l->dropped_max = l->ring_fee[at];
    copy32(l->ring_txid[at], txid);
    l->ring_fee[at] = fee;
    l->n_ring++;
    if (fee > l->max_fee) l->max_fee = fee;
    l->fee = fee;
}

/* The first unconfirmed level, or n_levels. */
static uint32_t current(const gz_xh_t *h)
{
    uint32_t i = 0;
    while (i < h->cfg.n_levels && h->lv[i].height) i++;
    return i;
}

/* The first height at which level j can be mined, the level before it
 * confirmed at prev_h (j = 0: the due tip); 0: no lock. */
static uint32_t first_valid(const gz_xh_t *h, uint32_t j, uint32_t prev_h)
{
    const gz_xh_level_t *l = &h->cfg.level[j];
    uint64_t v = l->lock ? (uint64_t)l->lock + 1u : 0;
    if (j > 0 && l->csv > 1 && (uint64_t)prev_h + l->csv > v) v = (uint64_t)prev_h + l->csv;
    return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

/* The path's L and paid from the due tip and the levels' heights. A level
 * waiting on its own locks loses no block: its wait is taken off the tips
 * counted (blocks between the level before and its first valid height). */
static void derive(gz_xh_t *h, uint32_t tip)
{
    uint32_t cur = current(h), prev = h->path.due_tip;
    uint64_t idle = 0, paid = 0;
    for (uint32_t j = 0; j < h->cfg.n_levels && j <= cur; j++) {
        uint64_t v = first_valid(h, j, prev), until = j < cur ? v : (v < (uint64_t)tip + 1u ? v : (uint64_t)tip + 1u);
        if (until > (uint64_t)prev + 1u) idle += until - ((uint64_t)prev + 1u);
        if (j < cur) {
            paid += h->lv[j].paid;
            prev = h->lv[j].height;
        }
    }
    h->path.paid = paid;
    if ((uint64_t)tip > idle) gz_xc_tip(&h->path, (uint32_t)((uint64_t)tip - idle), cur);
}

void gz_xh_restore(gz_xh_t *h, uint32_t level, const uint8_t child[32], uint64_t fee)
{
    if (!h || !child || level >= h->cfg.n_levels || ours(&h->lv[level], child)) return;
    remember(&h->lv[level], child, fee);
}

void gz_xh_confirmed(gz_xh_t *h, uint32_t level, uint32_t height, const uint8_t anchor_spender[32])
{
    gz_xh_lv_t *l;
    uint32_t n;
    if (!h || level >= h->cfg.n_levels) return;
    l = &h->lv[level];
    l->height = height;
    l->paid = 0;
    if (height == 0) return;                      /* a reorganisation: missing again */
    n = l->n_ring < GZ_XH_RING ? l->n_ring : GZ_XH_RING;
    if (!anchor_spender) { l->paid = l->max_fee; return; }   /* not followed: the most (D-cyc-4) */
    for (uint32_t k = 0; k < n; k++)
        if (same32(l->ring_txid[k], anchor_spender)) { l->paid = l->ring_fee[k]; return; }
    if (l->n_ring > GZ_XH_RING) l->paid = l->dropped_max;  /* it left the ring: at most that (D-cyc-10) */
}

static uint64_t child_start(const gz_xh_t *h, uint32_t j, uint32_t estimate)
{
    const gz_xh_level_t *l = &h->cfg.level[j];
    return gz_xc_fee_at(gz_xc_start_rate(estimate), l->vsize + GZ_XC_CHILD_VSIZE, l->fee);
}

/* The most any push's child on level j may pay (rev260a M1, rev260b M2;
 * D-rework260-4): the path's ceiling min(stake, max_sat) less what its
 * confirmed levels paid, and the host's absolute fee cap less the level's own
 * fee (the package; a child is a fee from another coin: no rescue, FC-3). */
static uint64_t bound(const gz_xh_t *h, uint32_t j)
{
    uint64_t whole = h->cfg.stake < h->cfg.budget.max_sat ? h->cfg.stake : h->cfg.budget.max_sat;
    uint64_t paid = gz_xh_paid(h), cap = gz_fc_cap(h->cfg.fee_cap), lf = h->cfg.level[j].fee;
    uint64_t room = whole > paid ? whole - paid : 0, c = cap > lf ? cap - lf : 0;
    return room < c ? room : c;
}

int gz_xh_tip(gz_xh_t *h, uint32_t tip, uint32_t estimate, gz_xh_push_t *push, uint8_t *alert)
{
    uint32_t cur, k, prev;
    uint64_t lvl = 0, reserve, fee, least, bnd;
    uint8_t kind;
    gz_xc_bid_t b;
    const gz_xh_level_t *l;
    if (push) zero(push, sizeof *push);
    if (alert) *alert = GZ_XH_ALERT_NONE;
    if (!h || !push || !alert || h->cfg.n_levels == 0) return 0;
    h->tip = tip;
    cur = current(h);
    if (cur == h->cfg.n_levels) {
        if (!h->done_alerted) { h->done_alerted = 1; *alert = GZ_XH_ALERT_DONE; }
        return 0;
    }
    if (h->taken_on) return 0;                    /* the contested input is spent in the chain: nothing can confirm */
    derive(h, tip);
    if (tip >= h->cfg.deadline && !h->past_alerted) {   /* the next block is past the date */
        h->past_alerted = 1;
        *alert = GZ_XH_ALERT_PAST;
    }
    prev = cur ? h->lv[cur - 1].height : h->path.due_tip;
    if ((uint64_t)tip + 1u < first_valid(h, cur, prev)) return 0;   /* its locks: not yet */
    if (h->lv[cur].pushed_tip == tip + 1u) return 0;                /* one a tip */
    l = &h->cfg.level[cur];
    k = h->cfg.n_levels - cur;
    for (uint32_t j = cur; j < h->cfg.n_levels; j++) {
        uint64_t f = child_start(h, j, estimate);
        if (f > lvl) lvl = f;
    }
    reserve = ((uint64_t)incr_of(h) * GZ_XC_CHILD_VSIZE + 999u) / 1000u;
    if (h->climbs && gz_xc_bid(&h->path, tip, k, estimate, l->vsize + GZ_XC_CHILD_VSIZE, l->fee, reserve, lvl, &b)) {
        kind = GZ_XH_PUSH_CLIMB;
        fee = b.fee;
        least = b.start_fee;
    } else {
        kind = GZ_XH_PUSH_PLAIN;                  /* no climb, or the bid failed closed: the estimate */
        fee = least = child_start(h, cur, estimate);
    }
    bnd = bound(h, cur);
    if (fee > bnd) {
        if (bnd < least) {                        /* not even the estimate fits: nothing, counted (the operator's log) */
            h->held++;
            h->lv[cur].pushed_tip = tip + 1u;
            return 0;
        }
        fee = bnd;                                /* a climb stops at the bound */
    }
    push->kind = kind;
    push->fee = fee;
    push->level = cur;
    push->lock = tip;
    h->lv[cur].pushed_tip = tip + 1u;
    return 1;
}

/* A push again on level j at once (an eviction push, or a re-push on a
 * vanished conflict): the current level, valid now, a child of ours already
 * out, no taking spend confirmed, once a tip on its own latch (D-cyc-10); the
 * last fee plus the increment, within the share when climbing, never past the
 * bound (else nothing, `held` counted); a block back: a fresh txid at the
 * same tip. 1 when the latch was taken. */
static int again(gz_xh_t *h, uint32_t j, uint8_t kind, gz_xh_push_t *p)
{
    gz_xh_lv_t *l = &h->lv[j];
    uint32_t *latch = kind == GZ_XH_PUSH_GONE ? &l->gone_tip : &l->evict_tip;
    uint32_t prev;
    uint64_t limit, bnd, fee;
    if (j != current(h) || l->fee == 0 || h->taken_on || *latch == h->tip + 1u) return 0;
    prev = j ? h->lv[j - 1u].height : h->path.due_tip;
    if ((uint64_t)h->tip + 1u < first_valid(h, j, prev)) return 0;
    limit = bnd = bound(h, j);
    if (h->climbs) {
        uint64_t share = gz_xc_share(&h->path, h->tip, h->cfg.n_levels - j);
        uint64_t s = share > l->fee ? share : l->fee;   /* within the share, never lower than the last */
        if (s < limit) limit = s;
    }
    fee = gz_xc_evict_fee(l->fee, incr_of(h), GZ_XC_CHILD_VSIZE, limit);
    *latch = h->tip + 1u;
    if (fee > bnd) {                              /* the last child was dearer than the bound now allows */
        h->held++;
        return 1;
    }
    p->kind = kind;
    p->level = j;
    p->fee = fee;
    p->lock = h->tip ? h->tip - 1u : 0;
    return 1;
}

/* An eviction push on level j against `spender`: not this spender again. */
static void evict(gz_xh_t *h, uint32_t j, const uint8_t spender[32], gz_xh_push_t *p)
{
    if (same32(h->lv[j].evicted, spender)) return;
    if (again(h, j, GZ_XH_PUSH_EVICT, p)) copy32(h->lv[j].evicted, spender);
}

void gz_xh_spend_seen(gz_xh_t *h, const uint8_t txid[32], uint32_t vout, const uint8_t spender[32], uint32_t conf,
                      uint32_t servers, const uint8_t *tx, size_t len, uint32_t estimate, gz_xh_seen_t *out)
{
    (void)estimate;                               /* a push again is the last fee plus the increment */
    if (!out) return;
    zero(out, sizeof *out);
    if (!h || !txid || !spender || h->cfg.n_levels == 0) return;
    for (uint32_t j = 0; j < h->cfg.n_levels; j++) {
        const gz_xh_level_t *l = &h->cfg.level[j];
        if (same32(txid, l->txid) && (vout == l->anchor_vout || (l->handle_vout != GZ_XH_NONE && vout == l->handle_vout))) {
            /* an eviction: a foreign child on a keyless anchor, or the handle taken */
            if (conf == 0 && !ours(&h->lv[j], spender) && (vout != l->anchor_vout || l->keyless))
                evict(h, j, spender, &out->push);
            return;
        }
        if (l->contested && same32(txid, l->contested_txid) && vout == l->contested_vout) {
            if (same32(spender, l->txid)) return;  /* the level itself */
            if (h->cfg.has_hash && tx && !h->settled
                && gz_xh_secret(tx, len, txid, vout, h->cfg.hash, h->cfg.sha256, out->secret)) {
                h->settled = 1;
                out->settle = 1;                   /* checked by its hash: one source is enough */
            }
            if (conf >= GZ_XH_TAKEN_CONF) {        /* a chain fact (the host's own node): taken */
                if (!h->taken_on || !same32(h->taken_txid, spender)) {
                    h->taken_on = 1;
                    copy32(h->taken_txid, spender);
                    out->alert = GZ_XH_ALERT_TAKEN;
                }
                h->conflict_on = 0;
                return;
            }
            if (h->taken_on) {
                if (!same32(h->taken_txid, spender)) return;   /* the input is spent in the chain */
                h->taken_on = 0;                   /* reorganised back into the mempool: re-checked (4.3) */
                out->alert = GZ_XH_ALERT_UNTAKEN;
            }
            if (!h->conflict_on || !same32(h->conflict_txid, spender)) {
                h->conflicts++;
                h->conflict_on = 1;
                copy32(h->conflict_txid, spender);
                h->conflict_servers = servers;
            } else if (servers > h->conflict_servers) {
                h->conflict_servers = servers;
            }
            evict(h, j, spender, &out->push);
            return;
        }
    }
}

void gz_xh_spend_gone(gz_xh_t *h, const uint8_t txid[32], uint32_t vout, const uint8_t spender[32], gz_xh_seen_t *out)
{
    if (!out) return;
    zero(out, sizeof *out);
    if (!h || !txid || !spender) return;
    for (uint32_t j = 0; j < h->cfg.n_levels; j++) {
        const gz_xh_level_t *l = &h->cfg.level[j];
        if (!l->contested || !same32(txid, l->contested_txid) || vout != l->contested_vout) continue;
        if (h->taken_on && same32(h->taken_txid, spender)) {
            h->taken_on = 0;                       /* reorganised out of the chain (4.3) */
            out->alert = GZ_XH_ALERT_UNTAKEN;
        } else if (h->conflict_on && same32(h->conflict_txid, spender)) {
            if (h->conflict_servers >= GZ_XH_SERVERS) h->cycling_suspected++;   /* telemetry only (4.3) */
            h->conflict_on = 0;
        } else {
            return;                                /* not the spender reported: nothing vanished */
        }
        (void)again(h, j, GZ_XH_PUSH_GONE, &out->push);   /* 7.3: re-pushed at once */
        return;
    }
}

int gz_xh_pushed(gz_xh_t *h, uint32_t level, const uint8_t child[32], uint64_t fee)
{
    if (!h || !child || level >= h->cfg.n_levels || ours(&h->lv[level], child)) return 0;
    if (fee > bound(h, level)) return 0;          /* never sent above the bound (rev260a M1) */
    remember(&h->lv[level], child, fee);
    return 1;
}

uint64_t gz_xh_paid(const gz_xh_t *h)
{
    uint64_t s = 0;
    if (!h) return 0;
    for (uint32_t j = 0; j < h->cfg.n_levels; j++)
        if (h->lv[j].height) s += h->lv[j].paid;
    return s;
}

/* ---- the secret in a witness ---------------------------------------------- */

static int cs(const uint8_t *tx, size_t len, size_t *at, uint64_t *v)
{
    uint8_t b;
    size_t n;
    if (*at >= len) return 0;
    b = tx[(*at)++];
    if (b < 0xfd) { *v = b; return 1; }
    n = b == 0xfd ? 2u : b == 0xfe ? 4u : 8u;
    if (len - *at < n) return 0;
    *v = 0;
    for (size_t i = 0; i < n; i++) *v |= (uint64_t)tx[*at + i] << (8u * i);
    *at += n;
    return 1;
}

static int skip(size_t len, size_t *at, uint64_t n)
{
    if (n > len - *at) return 0;
    *at += (size_t)n;
    return 1;
}

int gz_xh_secret(const uint8_t *tx, size_t len, const uint8_t txid[32], uint32_t vout, const uint8_t hash[32],
                 void (*sha256)(const uint8_t *, size_t, uint8_t[32]), uint8_t secret[32])
{
    size_t at = 4;
    uint64_t n_in, n_out, v;
    uint64_t which = UINT64_MAX;
    int found = 0;
    uint8_t got[32], cand[32];
    if (!tx || !txid || !hash || !sha256 || !secret || len < 10) return 0;
    if (tx[4] != 0 || tx[5] != 1) return 0;       /* no witness: nothing to find */
    at = 6;
    if (!cs(tx, len, &at, &n_in) || n_in == 0 || n_in > len) return 0;
    for (uint64_t i = 0; i < n_in; i++) {
        uint32_t idx;
        if (len - at < 36) return 0;
        idx = (uint32_t)tx[at + 32] | (uint32_t)tx[at + 33] << 8 | (uint32_t)tx[at + 34] << 16 | (uint32_t)tx[at + 35] << 24;
        if (same32(tx + at, txid) && idx == vout) which = i;
        at += 36;
        if (!cs(tx, len, &at, &v) || !skip(len, &at, v) || !skip(len, &at, 4)) return 0;
    }
    if (!cs(tx, len, &at, &n_out) || n_out > len) return 0;
    for (uint64_t i = 0; i < n_out; i++)
        if (!skip(len, &at, 8) || !cs(tx, len, &at, &v) || !skip(len, &at, v)) return 0;
    for (uint64_t i = 0; i < n_in; i++) {
        uint64_t items;
        if (!cs(tx, len, &at, &items) || items > len) return 0;
        for (uint64_t k = 0; k < items; k++) {
            if (!cs(tx, len, &at, &v) || v > len - at) return 0;
            if (i == which && v == 32 && !found) {
                sha256(tx + at, 32, got);
                if (same32(got, hash)) {
                    copy32(cand, tx + at);
                    found = 1;
                }
            }
            at += (size_t)v;
        }
    }
    if (len - at != 4) found = 0;                 /* the lock time, and nothing after it */
    if (found) copy32(secret, cand);              /* written only once the whole transaction parsed (rev260a N1) */
    zero(got, sizeof got);
    zero(cand, sizeof cand);
    return found;
}

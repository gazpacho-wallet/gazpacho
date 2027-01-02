/* The member's sweeps after leaving alone on its own commitment
 * (exit_sweep.h; spec/exit.md 6.3 step 7; UPSTREAM-COMPARE.md X-9, X-10).
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/exit_sweep.h"
#include "gazpacho/feecap.h"
#include <string.h>

#define MAX_MONEY 2100000000000000ull
#define MAX_WEIGHT 4000u

_Static_assert(GZ_XSW_FEE_INPUT_MAX <= GZ_XSW_FEE_SWEEP_MAX, "one output's own sweep fits the limit of one sweep");
_Static_assert(GZ_XSW_FEE_SWEEP_MAX == GZ_FC_DEFAULT_SAT, "the sweep's compiled limit is the fee cap's default");
_Static_assert(GZ_XSW_CHANNEL_OUTPUTS <= GZ_XSW_MAX_ITEMS, "a channel's outputs fit the items");

static uint32_t popcount(uint32_t m)
{
    uint32_t n = 0;
    while (m) {
        n += m & 1u;
        m >>= 1;
    }
    return n;
}

void gz_xsw_params_signet(gz_xsw_params_t *p)
{
    if (!p) return;
    memset(p, 0, sizeof *p);
    p->B = 3;
    p->floor_rate = 100;          /* 0.1 sat/vB: the test networks' floor (wallet_tx.h GZT_FEERATE_TEST_DEFAULT_SAT_PER_KVB) */
    p->ceiling_rate = 50000;      /* 50 sat/vB, the Normal preset's ceiling (exit_solo.h) */
    p->incr_rate = 1000;          /* 1 sat/vB: the incremental relay fee a replacement is sized for (exit_hostpath.h) */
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
           p->ceiling_rate <= GZ_XSW_RATE_MAX && p->incr_rate <= GZ_XSW_RATE_MAX;
}

/* the parent confirmed on the best chain at a height not above the tip, and not gone */
static int confirmed(const gz_xsw_view_t *v, uint32_t i)
{
    return v->conf[i] != 0 && !v->gone[i] && v->conf[i] <= v->tip;
}

/* a height at or below the tip with at least B confirmations */
static int buried(const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t h)
{
    return h != 0 && h <= v->tip && v->tip - h + 1u >= p->B;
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

static uint64_t vsize_of(const gz_xsw_t *s, uint32_t mask)
{
    uint64_t w = GZ_XSW_BASE_WEIGHT;
    uint32_t i;
    for (i = 0; i < s->n_items; i++)
        if (mask & (1u << i)) w += s->item[i].weight;
    return (w + 3u) / 4u;                                                       /* RULE:XSW_VSIZE_CEIL */
}

/* Rounded up without adding 999 first: a compiler that must allow for that sum to wrap compares a fee with a limit
 * through a constant near 2^64, which tools/check-core-isolation.sh refuses as a fixed address (clang 18). */
uint64_t gz_xsw_fee(const gz_xsw_t *s, uint32_t mask, uint64_t rate)
{
    uint64_t n;
    if (!s || mask == 0 || rate == 0 || rate > GZ_XSW_RATE_MAX) return 0;
    if (s->n_items < 32 && (mask >> s->n_items) != 0) return 0;
    n = rate * vsize_of(s, mask);
    return n / 1000u + (n % 1000u != 0);                                        /* RULE:XSW_FEE_CEIL */
}

uint64_t gz_xsw_rate(const gz_xsw_params_t *p, uint64_t estimate)
{
    if (!params_ok(p) || estimate == 0) return 0;                               /* RULE:XSW_NO_ESTIMATE_WAITS */
    if (estimate < p->floor_rate) return p->floor_rate;                         /* RULE:XSW_RATE_FLOOR */
    if (estimate > p->ceiling_rate) return p->ceiling_rate;                     /* RULE:XSW_RATE_CEILING */
    return estimate;
}

uint32_t gz_xsw_backoff(uint8_t strikes)
{
    if (strikes == 0) return 0;
    if (strikes > 8u) return GZ_XSW_BACKOFF_MAX;                                /* RULE:XSW_BACKOFF_BOUNDED */
    return (1u << (strikes - 1u)) < GZ_XSW_BACKOFF_MAX ? (1u << (strikes - 1u)) : GZ_XSW_BACKOFF_MAX;
}

/* swept only if it pays at least its own one-input fee plus the dust limit (D-sweeps-4), and that fee is within
 * the limits compiled in: so much an output, and a quarter of what the output holds (D-sweeps3-1). A batch of
 * such outputs is within them too: its fee is at most the sum of their own. */
static int economic(const gz_xsw_t *s, uint32_t i, uint64_t rate)
{
    uint64_t fee = gz_xsw_fee(s, 1u << i, rate);
    if (fee > GZ_XSW_FEE_INPUT_MAX) return 0;                                   /* RULE:XSW_FEE_PER_OUTPUT */
    if (fee > s->item[i].value / GZ_XSW_FEE_VALUE_PART) return 0;               /* RULE:XSW_FEE_SHARE_FIRST */
    return fee != 0 && s->item[i].value >= fee + GZ_XSW_DUST;                   /* RULE:XSW_ECONOMIC */
}

/* the items in a sweep that is saved or returned, and in a new candidate */
static uint32_t live_mask(const gz_xsw_t *s)
{
    uint32_t m = 0, k;
    for (k = 0; k < s->n_sweeps; k++)
        if (s->sweep[k].state != GZ_XSW_S_DEAD) m |= s->sweep[k].mask;         /* RULE:XSW_DEAD_FREES */
    if (s->cand_built && !s->cand_bump) m |= s->cand.mask;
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

/* the version of sweep k whose txid is `txid`: 0 the current, j + 1 old[j]; -1 none */
static int version_of(const gz_xsw_sweep_t *w, const uint8_t txid[32])
{
    uint32_t j;
    if (memcmp(w->txid, txid, 32) == 0) return 0;
    for (j = 0; j < w->n_old && j < GZ_XSW_MAX_VERSIONS - 1u; j++)
        if (memcmp(w->old[j].txid, txid, 32) == 0) return (int)j + 1;
    return -1;
}

/* 1 if `txid` is a version of any sweep of this channel's record */
static int in_record(const gz_xsw_t *s, const uint8_t txid[32])
{
    uint32_t k;
    for (k = 0; k < s->n_sweeps; k++)
        if (version_of(&s->sweep[k], txid) >= 0) return 1;
    return 0;
}

/* item i is spent by a confirmed transaction that is not one of this channel's own sweeps */
static int spent_elsewhere(const gz_xsw_t *s, const gz_xsw_view_t *v, uint32_t i)
{
    return v->spent_h[i] != 0 && v->spent_h[i] <= v->tip && !in_record(s, v->spender[i]);
}

/* the items whose output a confirmed transaction spends (any), or whose parent is gone: never built */
static uint32_t spent_mask(const gz_xsw_t *s, const gz_xsw_view_t *v)
{
    uint32_t i, m = 0;
    for (i = 0; i < s->n_items; i++)
        if ((v->spent_h[i] != 0 && v->spent_h[i] <= v->tip) || v->gone[i]) m |= 1u << i;   /* RULE:XSW_SPENT_LEAVES */
    return m;
}

/* The sweep the next BUILD would make at this tip (mask 0: none): the due, economic items not live and not
 * spent, the largest first, each added while the sweep's fee stays within the cap (M3: split, never stall). */
static uint32_t next_batch(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint64_t rate)
{
    uint32_t i, mask = 0, cand = 0, skip = live_mask(s) | spent_mask(s, v);
    for (i = 0; i < s->n_items; i++) {
        if (skip & (1u << i)) continue;
        if (!due(s, p, v, i) || !economic(s, i, rate)) continue;
        cand |= 1u << i;                                                        /* RULE:XSW_BATCH_ALL_DUE */
    }
    while (cand) {
        uint32_t best = 32, j;
        for (j = 0; j < s->n_items; j++)
            if ((cand & (1u << j)) && (best == 32 || s->item[j].value > s->item[best].value)) best = j;
        cand &= ~(1u << best);
        if (gz_xsw_fee(s, mask | (1u << best), rate) > GZ_XSW_FEE_SWEEP_MAX) continue;   /* RULE:XSW_SPLIT_AT_COMPILED */
        if (gz_fc_judge(gz_xsw_fee(s, mask | (1u << best), rate), p->cap, 0, 0) == GZ_FC_WITHIN)   /* RULE:XSW_SPLIT_AT_CAP */
            mask |= 1u << best;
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

/* sweep k's inputs: any spent by a confirmed transaction (whatever it is) */
static int any_spent(const gz_xsw_t *s, const gz_xsw_view_t *v, uint32_t mask)
{
    uint32_t i;
    for (i = 0; i < s->n_items; i++)
        if ((mask & (1u << i)) && v->spent_h[i] != 0 && v->spent_h[i] <= v->tip) return 1;
    return 0;
}

/* The version of sweep k buried (B confirmations) and its height: from the view's sweep_conf for the current
 * version, or from an input spent by one of its versions. -1 none. */
static int buried_version(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t k,
                          uint32_t *height)
{
    const gz_xsw_sweep_t *w = &s->sweep[k];
    uint32_t i;
    if (buried(p, v, v->sweep_conf[k])) {                                       /* RULE:XSW_RETURNED_BURIED */
        *height = v->sweep_conf[k];
        return 0;
    }
    for (i = 0; i < s->n_items; i++) {
        int ver;
        if (!(w->mask & (1u << i)) || !buried(p, v, v->spent_h[i])) continue;
        ver = version_of(w, v->spender[i]);
        if (ver >= 0) {                                                         /* RULE:XSW_ANY_VERSION_RETURNS */
            *height = v->spent_h[i];
            return ver;
        }
    }
    return -1;
}

/* sweep k can never confirm: an input's parent gone, or an input spent (buried) by a transaction that is none
 * of its versions */
static int dead_now(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t k)
{
    const gz_xsw_sweep_t *w = &s->sweep[k];
    uint32_t i;
    if (any_gone(s, v, w->mask)) return 1;                                      /* RULE:XSW_DEAD_GONE */
    for (i = 0; i < s->n_items; i++)
        if ((w->mask & (1u << i)) && buried(p, v, v->spent_h[i]) && version_of(w, v->spender[i]) < 0)
            return 1;                                                           /* RULE:XSW_DEAD_SPENT */
    return 0;
}

/* the slot a new sweep is saved in: the next unused, else the first dead one; GZ_XSW_MAX_SWEEPS none */
static uint32_t free_slot(const gz_xsw_t *s)
{
    uint32_t k;
    if (s->n_sweeps < GZ_XSW_MAX_SWEEPS) return s->n_sweeps;
    for (k = 0; k < s->n_sweeps; k++)
        if (s->sweep[k].state == GZ_XSW_S_DEAD) return k;                       /* RULE:XSW_REUSE_DEAD_SLOT */
    return GZ_XSW_MAX_SWEEPS;
}

/* The next version of sweep k, if one is due now (RE-FEE in exit_sweep.h): 1 with its rate and fee. The clock
 * alone never raises a fee (D-sweeps2-4): a new version needs an estimate risen past the version's rate, pays
 * that estimate and no more, and is bounded by what the coin is worth and by the cap. */
static int bump_of(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t k, uint64_t *rate,
                   uint64_t *fee)
{
    const gz_xsw_sweep_t *w = &s->sweep[k];
    uint64_t target, step, r, f, vs, incr_fee, sum;
    if (w->n_old >= GZ_XSW_MAX_VERSIONS - 1u) return 0;                         /* RULE:XSW_VERSIONS_BOUNDED */
    if ((uint64_t)v->tip < (uint64_t)w->built_tip + GZ_XSW_REFEE_GAP) return 0; /* RULE:XSW_REFEE_WAITS */
    target = gz_xsw_rate(p, v->estimate);                                       /* within [floor, ceiling]; 0: none */
    step = w->rate / GZ_XSW_REFEE_STEP_PART;
    if (step < p->incr_rate) step = p->incr_rate;
    if (target < w->rate + step) return 0;                                      /* RULE:XSW_REFEE_ESTIMATE_ROSE */
    r = target;                                                                 /* RULE:XSW_REFEE_AT_ESTIMATE */
    if (r <= w->rate) return 0;                                                 /* RULE:XSW_REFEE_ONLY_HIGHER */
    f = gz_xsw_fee(s, w->mask, r);
    vs = vsize_of(s, w->mask);
    incr_fee = (p->incr_rate * vs + 999u) / 1000u;
    if (f < w->fee + incr_fee) return 0;                                        /* RULE:XSW_REFEE_BIP125 */
    sum = sum_values(s, w->mask);
    if (f + GZ_XSW_DUST > sum) return 0;
    if (f > sum / GZ_XSW_REFEE_VALUE_PART) return 0;                            /* RULE:XSW_REFEE_VALUE */
    if (gz_fc_judge(f, p->cap, 0, 0) != GZ_FC_WITHIN) return 0;                /* RULE:XSW_REFEE_CAP */
    if (f > GZ_XSW_FEE_SWEEP_MAX) return 0;                                     /* RULE:XSW_REFEE_COMPILED */
    if (f > (uint64_t)popcount(w->mask) * GZ_XSW_FEE_INPUT_MAX) return 0;       /* RULE:XSW_REFEE_PER_OUTPUT */
    *rate = r;
    *fee = f;
    return 1;
}

/* sweep k's current version is confirmed on this view: by its own height, or as the spender of one of its inputs */
static int still_confirmed(const gz_xsw_t *s, const gz_xsw_view_t *v, uint32_t k)
{
    const gz_xsw_sweep_t *w = &s->sweep[k];
    uint32_t i;
    if (v->sweep_conf[k] != 0 && v->sweep_conf[k] <= v->tip) return 1;
    for (i = 0; i < s->n_items; i++) {
        if (!(w->mask & (1u << i)) || v->spent_h[i] == 0 || v->spent_h[i] > v->tip) continue;
        if (memcmp(v->spender[i], w->txid, 32) == 0) return 1;                  /* RULE:XSW_RETURNED_BY_SPEND */
    }
    return 0;
}

/* a returned sweep is looked at again until its block is GZ_XSW_DEEP deep (or the tip went back below it) */
static int shallow(const gz_xsw_view_t *v, uint32_t height)
{
    return height > v->tip || v->tip - height + 1u < GZ_XSW_DEEP;
}

/* the items of every sweep but k that is not dead, and of a new candidate */
static uint32_t live_mask_but(const gz_xsw_t *s, uint32_t but)
{
    uint32_t m = 0, k;
    for (k = 0; k < s->n_sweeps; k++)
        if (k != but && s->sweep[k].state != GZ_XSW_S_DEAD) m |= s->sweep[k].mask;
    if (s->cand_built && !s->cand_bump) m |= s->cand.mask;
    return m;
}

/* signing was refused and the next try is not yet due (A REFUSED SIGNATURE in exit_sweep.h) */
static int refused_now(const gz_xsw_t *s, const gz_xsw_view_t *v)
{
    return s->refused != 0 && (uint64_t)v->tip < (uint64_t)s->refused_tip + GZ_XSW_REFUSED_RETRY;
}

/* The next saved sweep to offer for broadcast at this tip (1: `a` is the SEND). On the agreed view a confirmed
 * sweep and one with a spent input are not sent; on one source's view they are (its "confirmed" and its "spent"
 * stop nothing: sending is the fund-protecting direction, local-api.md 20.3). */
static int send_next(gz_xsw_t *s, const gz_xsw_view_t *v, gz_xsw_action_t *a)
{
    uint32_t k;
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (w->state != GZ_XSW_S_SAVED) continue;
        if (v->agreed && v->sweep_conf[k]) continue;                            /* RULE:XSW_RESEND_UNTIL_CONFIRMED */
        if (v->agreed && any_spent(s, v, w->mask)) continue;                    /* an input spent: nothing to send */
        if (!gz_xsw_may_send(s, v, k)) continue;
        if (s->sent_any[k] && s->sent_tip[k] == v->tip) continue;              /* RULE:XSW_ONCE_PER_TIP */
        s->sent_any[k] = 1;
        s->sent_tip[k] = v->tip;
        s->refused_send &= ~(1u << k);                                          /* asked anew at each offer */
        a->kind = GZ_XSW_A_SEND;
        a->sweep = (uint8_t)k;
        a->amount = w->amount;
        a->height = v->tip;
        return 1;
    }
    return 0;
}

gz_xsw_err_t gz_xsw_next(gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, gz_xsw_action_t *a)
{
    uint32_t k, i, mask, slot;
    uint64_t rate, fee, sum;
    if (a) memset(a, 0, sizeof *a);
    if (!s || !v || !a || !params_ok(p) || s->n_items > GZ_XSW_MAX_ITEMS || s->n_sweeps > GZ_XSW_MAX_SWEEPS)
        return GZ_XSW_ARGUMENT;
    if (s->cand_built) {                                                        /* RULE:XSW_SAVE_BEFORE_SEND */
        a->kind = GZ_XSW_A_SAVE;
        a->sweep = s->cand_bump ? s->cand_slot : (uint8_t)free_slot(s);
        return GZ_XSW_OK;
    }
    if (!v->agreed) {                                                           /* RULE:XSW_ONE_SOURCE_NOTHING_FINAL */
        (void)send_next(s, v, a);                                               /* RULE:XSW_ONE_SOURCE_SENDS_ON */
        return GZ_XSW_OK;
    }
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        uint32_t h = 0;
        int ver;
        if (w->state != GZ_XSW_S_SAVED) continue;
        ver = buried_version(s, p, v, k, &h);
        if (ver >= 0) {
            a->kind = GZ_XSW_A_SAVE_DONE;
            a->sweep = (uint8_t)k;
            a->state = GZ_XSW_S_RETURNED;
            a->height = h;
            a->ver = (uint8_t)ver;
            a->amount = ver == 0 ? w->amount : sum_values(s, w->mask) - w->old[ver - 1].fee;
            return GZ_XSW_OK;
        }
        if (dead_now(s, p, v, k)) {                                             /* RULE:XSW_DEAD */
            a->kind = GZ_XSW_A_SAVE_DONE;
            a->sweep = (uint8_t)k;
            a->state = GZ_XSW_S_DEAD;
            a->height = v->tip;
            return GZ_XSW_OK;
        }
    }
    /* A RETURNED SWEEP THAT IS NO LONGER CONFIRMED (reviews of #410: rev a M4, rev b L1): its block was
     * reorganised away, or the report that buried it was false. It is a saved sweep again and is sent again. */
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (w->state != GZ_XSW_S_RETURNED || !shallow(v, w->height)) continue;  /* RULE:XSW_RETURNED_DEEP_IS_FINAL */
        if (still_confirmed(s, v, k)) continue;                                 /* RULE:XSW_RETURNED_RECHECKED */
        a->kind = GZ_XSW_A_SAVE_DONE;
        a->sweep = (uint8_t)k;
        a->state = GZ_XSW_S_SAVED;
        a->height = v->tip;
        return GZ_XSW_OK;
    }
    /* A DEAD SWEEP THAT CONFIRMED AFTER ALL (rev a L4, rev b L2: it was recorded dead on a spend that was later
     * withdrawn, or a reorganisation deeper than B): one of its versions is buried as the spender of its
     * inputs, and no live sweep holds one of them any more. The coins are home: it is recorded returned. */
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        uint32_t h = 0;
        int ver;
        if (w->state != GZ_XSW_S_DEAD || w->mask == 0) continue;
        ver = buried_version(s, p, v, k, &h);
        if (ver < 0 || (live_mask_but(s, k) & w->mask) != 0) continue;         /* RULE:XSW_DEAD_CONFIRMED_RETURNS */
        a->kind = GZ_XSW_A_SAVE_DONE;
        a->sweep = (uint8_t)k;
        a->state = GZ_XSW_S_RETURNED;
        a->height = h;
        a->ver = (uint8_t)ver;
        a->amount = ver == 0 ? w->amount : sum_values(s, w->mask) - w->old[ver - 1].fee;
        return GZ_XSW_OK;
    }
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (w->state != GZ_XSW_S_SAVED || !v->sweep_conflict[k]) continue;
        if (any_spent(s, v, w->mask) || any_gone(s, v, w->mask)) continue;      /* known: wait for its burial */
        if (s->look_any[k] && s->look_tip[k] == v->tip) continue;              /* RULE:XSW_LOOKUP_ONCE_PER_TIP */
        s->look_any[k] = 1;
        s->look_tip[k] = v->tip;
        a->kind = GZ_XSW_A_LOOKUP;                                              /* RULE:XSW_LOOKUP_ON_CONFLICT */
        a->sweep = (uint8_t)k;
        a->mask = w->mask;
        return GZ_XSW_OK;
    }
    for (i = 0; i < s->n_items; i++) {
        if (s->alerted & (1u << i)) continue;
        if (v->gone[i]) {                                                       /* RULE:XSW_ALERT_GONE */
            a->cls = GZ_XSW_C_GONE;
            a->height = v->tip;
        } else if (spent_elsewhere(s, v, i) && buried(p, v, v->spent_h[i])) {
            a->cls = v->spender_ours[i] ? GZ_XSW_C_OURS_ELSEWHERE : GZ_XSW_C_TAKEN;   /* RULE:XSW_CLASSIFY_SPENDER */
            a->height = v->spent_h[i];
            memcpy(a->txid, v->spender[i], 32);
        } else {
            continue;
        }
        a->kind = GZ_XSW_A_ALERT;
        a->item = (uint8_t)i;
        a->serious = a->cls != GZ_XSW_C_OURS_ELSEWHERE;                         /* RULE:XSW_TAKEN_IS_SERIOUS */
        return GZ_XSW_OK;
    }
    if (send_next(s, v, a)) return GZ_XSW_OK;
    if (!p->enabled) return GZ_XSW_OK;                                         /* RULE:XSW_RELEASE_BUILDS_NOTHING */
    if (refused_now(s, v)) return GZ_XSW_OK;                                    /* RULE:XSW_REFUSED_WAITS */
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (w->state != GZ_XSW_S_SAVED || v->sweep_conf[k] || any_spent(s, v, w->mask) || !gz_xsw_may_send(s, v, k))
            continue;
        if (!bump_of(s, p, v, k, &rate, &fee)) continue;
        a->kind = GZ_XSW_A_BUMP;                                                /* RULE:XSW_REFEE */
        a->sweep = (uint8_t)k;
        a->mask = w->mask;
        a->rate = rate;
        a->fee = fee;
        a->amount = sum_values(s, w->mask) - fee;
        a->height = v->tip;
        return GZ_XSW_OK;
    }
    rate = gz_xsw_rate(p, v->estimate);
    if (rate == 0) return GZ_XSW_OK;
    if (s->strikes && (uint64_t)v->tip < (uint64_t)s->strike_tip + gz_xsw_backoff(s->strikes))
        return GZ_XSW_OK;                                                       /* RULE:XSW_BACKOFF */
    mask = next_batch(s, p, v, rate);
    if (mask == 0) return GZ_XSW_OK;
    if (s->dest_state == GZ_XSW_DEST_NONE) {                                    /* RULE:XSW_DEST_LAZY */
        a->kind = GZ_XSW_A_TAKE_DEST;
        return GZ_XSW_OK;
    }
    if (s->dest_state == GZ_XSW_DEST_TAKEN) {                                   /* RULE:XSW_DEST_SAVED_FIRST */
        a->kind = GZ_XSW_A_SAVE_DEST;
        return GZ_XSW_OK;
    }
    slot = free_slot(s);
    if (slot >= GZ_XSW_MAX_SWEEPS) return GZ_XSW_OK;                            /* cannot happen: see live sweeps */
    fee = gz_xsw_fee(s, mask, rate);
    sum = sum_values(s, mask);
    if (fee == 0 || fee + GZ_XSW_DUST > sum) return GZ_XSW_STATE;              /* each item covers its own fee and dust */
    a->kind = GZ_XSW_A_BUILD;
    a->sweep = (uint8_t)slot;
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
    if ((a->kind != GZ_XSW_A_BUILD && a->kind != GZ_XSW_A_BUMP) || s->cand_built || a->mask == 0 ||
        s->dest_state != GZ_XSW_DEST_SAVED || dest_index != s->dest_index)    /* RULE:XSW_ONE_DEST */
        return GZ_XSW_STATE;
    if (a->kind == GZ_XSW_A_BUILD && ((live_mask(s) & a->mask) != 0 || free_slot(s) >= GZ_XSW_MAX_SWEEPS))
        return GZ_XSW_STATE;
    if (a->kind == GZ_XSW_A_BUMP &&
        (a->sweep >= s->n_sweeps || s->sweep[a->sweep].state != GZ_XSW_S_SAVED || s->sweep[a->sweep].mask != a->mask ||
         s->sweep[a->sweep].n_old >= GZ_XSW_MAX_VERSIONS - 1u || a->fee <= s->sweep[a->sweep].fee))
        return GZ_XSW_STATE;
    memset(&s->cand, 0, sizeof s->cand);
    memcpy(s->cand.txid, txid, 32);
    s->cand.mask = a->mask;
    s->cand.fee = a->fee;
    s->cand.amount = a->amount;
    s->cand.rate = a->rate;
    s->cand.built_tip = a->height;
    s->cand.state = GZ_XSW_S_SAVED;
    s->cand_bump = a->kind == GZ_XSW_A_BUMP;
    s->cand_slot = a->sweep;
    s->cand_built = 1;
    s->refused = 0;                                                             /* RULE:XSW_SIGNED_CLEARS_REFUSAL */
    s->refused_tip = 0;
    return GZ_XSW_OK;
}

gz_xsw_err_t gz_xsw_refused(gz_xsw_t *s, const gz_xsw_action_t *a, uint8_t why)
{
    if (!s || !a) return GZ_XSW_ARGUMENT;
    if (a->kind == GZ_XSW_A_SEND) {
        if (a->sweep >= s->n_sweeps || s->sweep[a->sweep].state != GZ_XSW_S_SAVED) return GZ_XSW_STATE;
    } else if ((a->kind != GZ_XSW_A_BUILD && a->kind != GZ_XSW_A_BUMP) || s->cand_built) {
        return GZ_XSW_STATE;
    }
    if (why < GZ_XSW_R_ADDRESS || why > GZ_XSW_R_OTHER) why = GZ_XSW_R_OTHER;
    if (a->kind == GZ_XSW_A_SEND) {
        /* that sweep's own matter: the wait for a BUILD or a BUMP (refused, refused_tip) is not touched */
        s->refused_send |= 1u << a->sweep;                                      /* RULE:XSW_REFUSED_SEND_SHOWN */
        s->refused_send_why[a->sweep] = why;
        return GZ_XSW_OK;                                                       /* RULE:XSW_REFUSED_SEND_ALONE */
    }
    s->refused = why;
    s->refused_tip = a->height;
    return GZ_XSW_OK;
}

gz_xsw_err_t gz_xsw_dest_taken(gz_xsw_t *s, const gz_xsw_action_t *a, uint32_t index)
{
    if (!s || !a) return GZ_XSW_ARGUMENT;
    if (a->kind != GZ_XSW_A_TAKE_DEST || s->dest_state != GZ_XSW_DEST_NONE || index >= 0x80000000u)
        return GZ_XSW_STATE;
    s->dest_index = index;
    s->dest_state = GZ_XSW_DEST_TAKEN;
    return GZ_XSW_OK;
}

/* the candidate applied to the state: a new sweep in its slot, or a new version of its sweep */
static void apply_cand(gz_xsw_t *s)
{
    if (s->cand_bump) {
        gz_xsw_sweep_t *w = &s->sweep[s->cand_slot];
        gz_xsw_ver_t *o = &w->old[w->n_old++];
        memcpy(o->txid, w->txid, 32);
        o->fee = w->fee;
        o->rate = w->rate;
        o->built_tip = w->built_tip;
        memcpy(w->txid, s->cand.txid, 32);
        w->fee = s->cand.fee;
        w->amount = s->cand.amount;
        w->rate = s->cand.rate;
        w->built_tip = s->cand.built_tip;
    } else {
        uint32_t k = free_slot(s);
        s->sweep[k] = s->cand;
        if (k == s->n_sweeps) s->n_sweeps++;
    }
}

gz_xsw_err_t gz_xsw_saved(gz_xsw_t *s, const gz_xsw_action_t *a)
{
    if (!s || !a) return GZ_XSW_ARGUMENT;
    if (a->kind == GZ_XSW_A_SAVE) {
        uint32_t k;
        if (!s->cand_built) return GZ_XSW_STATE;
        if (s->cand_bump ? (s->cand_slot >= s->n_sweeps || s->sweep[s->cand_slot].n_old >= GZ_XSW_MAX_VERSIONS - 1u)
                         : free_slot(s) >= GZ_XSW_MAX_SWEEPS)
            return GZ_XSW_STATE;
        k = s->cand_bump ? s->cand_slot : free_slot(s);
        apply_cand(s);
        s->sent_any[k] = 0;
        s->look_any[k] = 0;
        s->cand_built = 0;
        s->cand_bump = 0;
        memset(&s->cand, 0, sizeof s->cand);
        return GZ_XSW_OK;
    }
    if (a->kind == GZ_XSW_A_SAVE_DEST) {
        if (s->dest_state != GZ_XSW_DEST_TAKEN) return GZ_XSW_STATE;
        s->dest_state = GZ_XSW_DEST_SAVED;
        return GZ_XSW_OK;
    }
    if (a->kind == GZ_XSW_A_ALERT) {
        if (a->item >= s->n_items) return GZ_XSW_STATE;
        s->alerted |= 1u << a->item;
        return GZ_XSW_OK;
    }
    if (a->kind == GZ_XSW_A_SAVE_DONE) {
        gz_xsw_sweep_t *w;
        if (a->sweep >= s->n_sweeps) return GZ_XSW_STATE;
        w = &s->sweep[a->sweep];
        if (a->state == GZ_XSW_S_SAVED) {
            /* a returned sweep that lost its confirmation: saved again, sent again at this tip */
            if (w->state != GZ_XSW_S_RETURNED) return GZ_XSW_STATE;
            w->state = GZ_XSW_S_SAVED;
            w->height = 0;
            s->sent_any[a->sweep] = 0;
            s->look_any[a->sweep] = 0;
            return GZ_XSW_OK;
        }
        if (a->state != GZ_XSW_S_RETURNED && a->state != GZ_XSW_S_DEAD) return GZ_XSW_STATE;
        if (w->state != GZ_XSW_S_SAVED && !(w->state == GZ_XSW_S_DEAD && a->state == GZ_XSW_S_RETURNED))
            return GZ_XSW_STATE;
        if (w->state == GZ_XSW_S_DEAD && (live_mask_but(s, a->sweep) & w->mask) != 0) return GZ_XSW_STATE;
        if (a->state == GZ_XSW_S_RETURNED) {
            if (a->ver > w->n_old) return GZ_XSW_STATE;
            if (a->ver) {
                /* an earlier version confirmed: it becomes the current one, the newest goes to its place */
                gz_xsw_ver_t won = w->old[a->ver - 1u];
                gz_xsw_ver_t *o = &w->old[a->ver - 1u];
                memcpy(o->txid, w->txid, 32);
                o->fee = w->fee;
                o->rate = w->rate;
                o->built_tip = w->built_tip;
                memcpy(w->txid, won.txid, 32);
                w->fee = won.fee;
                w->rate = won.rate;
                w->built_tip = won.built_tip;
                w->amount = sum_values(s, w->mask) - won.fee;
            }
            w->height = a->height;
            s->strikes = 0;                                                     /* RULE:XSW_RETURN_RESETS_BACKOFF */
        } else {
            w->height = 0;
            if (s->strikes < 255u) s->strikes++;                                /* RULE:XSW_DEAD_STRIKES */
            s->strike_tip = a->height;
        }
        w->state = a->state;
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

#define HEAD_LEN 16u
#define VER_LEN 52u

static size_t sweep_len(const gz_xsw_sweep_t *w)
{
    return 32u + 1u + popcount(w->mask) * 36u + 8u + 8u + 8u + 4u + 1u + 4u + 1u + w->n_old * VER_LEN;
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
    o[n++] = w->state;
    put32(o + n, w->height); n += 4;
    o[n++] = w->n_old;
    for (i = 0; i < w->n_old; i++) {
        memcpy(o + n, w->old[i].txid, 32); n += 32;
        put64(o + n, w->old[i].fee); n += 8;
        put64(o + n, w->old[i].rate); n += 8;
        put32(o + n, w->old[i].built_tip); n += 4;
    }
    return n;
}

gz_xsw_err_t gz_xsw_encode(const gz_xsw_t *s, int with_cand, uint8_t *out, size_t cap, size_t *len)
{
    gz_xsw_t t;
    size_t need = HEAD_LEN, n;
    uint32_t k;
    if (len) *len = 0;
    if (!s || !out || !len || s->n_sweeps > GZ_XSW_MAX_SWEEPS || s->n_items > GZ_XSW_MAX_ITEMS) return GZ_XSW_ARGUMENT;
    if (with_cand && !s->cand_built) return GZ_XSW_STATE;
    t = *s;
    if (with_cand) {
        if (t.cand_bump ? (t.cand_slot >= t.n_sweeps || t.sweep[t.cand_slot].n_old >= GZ_XSW_MAX_VERSIONS - 1u)
                        : free_slot(&t) >= GZ_XSW_MAX_SWEEPS)
            return GZ_XSW_STATE;
        apply_cand(&t);
    }
    for (k = 0; k < t.n_sweeps; k++) {
        if (t.sweep[k].n_old > GZ_XSW_MAX_VERSIONS - 1u) return GZ_XSW_ARGUMENT;
        need += sweep_len(&t.sweep[k]);
    }
    if (need > cap) return GZ_XSW_ARGUMENT;
    out[0] = 1;
    out[1] = t.dest_state != GZ_XSW_DEST_NONE ? 1u : 0u;   /* a TAKEN destination is written by SAVE_DEST */
    put32(out + 2, t.dest_state != GZ_XSW_DEST_NONE ? t.dest_index : 0u);
    out[6] = t.strikes;
    put32(out + 7, t.strike_tip);
    put32(out + 11, t.alerted);
    out[15] = t.n_sweeps;
    n = HEAD_LEN;
    for (k = 0; k < t.n_sweeps; k++) n += put_sweep(&t, &t.sweep[k], out + n);
    *len = n;
    return GZ_XSW_OK;
}

static gz_xsw_err_t corrupt(gz_xsw_t *s)
{
    s->n_sweeps = 0;
    memset(s->sweep, 0, sizeof s->sweep);
    s->dest_state = GZ_XSW_DEST_NONE;
    s->dest_index = 0;
    s->strikes = 0;
    s->strike_tip = 0;
    s->alerted = 0;
    return GZ_XSW_CORRUPT;
}

/* a version's figures agree with the items it spends: a fee, an output at least the dust limit */
static int version_ok(uint64_t fee, uint64_t sum)
{
    return fee != 0 && fee <= MAX_MONEY && fee < sum && sum - fee >= GZ_XSW_DUST;
}

gz_xsw_err_t gz_xsw_decode(gz_xsw_t *s, const uint8_t *in, size_t len)
{
    size_t n = HEAD_LEN;
    uint32_t k, count, live = 0;
    if (!s || !in || s->n_items > GZ_XSW_MAX_ITEMS) return GZ_XSW_ARGUMENT;
    s->n_sweeps = 0;
    s->cand_built = 0;
    s->cand_bump = 0;
    memset(s->sweep, 0, sizeof s->sweep);
    memset(s->sent_any, 0, sizeof s->sent_any);
    memset(s->sent_tip, 0, sizeof s->sent_tip);
    memset(s->look_any, 0, sizeof s->look_any);
    memset(s->look_tip, 0, sizeof s->look_tip);
    if (len < HEAD_LEN || in[0] != 1 || in[1] > 1 || in[15] > GZ_XSW_MAX_SWEEPS) return corrupt(s);
    s->dest_state = in[1] ? GZ_XSW_DEST_SAVED : GZ_XSW_DEST_NONE;
    s->dest_index = get32(in + 2);
    s->strikes = in[6];
    s->strike_tip = get32(in + 7);
    s->alerted = get32(in + 11);
    count = in[15];
    if ((!in[1] && s->dest_index != 0) || s->dest_index >= 0x80000000u) return corrupt(s);
    if (s->n_items < 32 && (s->alerted >> s->n_items) != 0) return corrupt(s);   /* an alert for no item */
    if (count && !in[1]) return corrupt(s);                                     /* RULE:XSW_RECORD_DEST_FIRST */
    for (k = 0; k < count; k++) {
        gz_xsw_sweep_t w;
        uint32_t j, n_in;
        uint64_t sum;
        memset(&w, 0, sizeof w);
        if (len - n < 33) return corrupt(s);
        memcpy(w.txid, in + n, 32);
        n_in = in[n + 32];
        n += 33;
        if (n_in == 0 || n_in > s->n_items || len - n < (size_t)n_in * 36u + 34u) return corrupt(s);
        for (j = 0; j < n_in; j++) {
            uint32_t i, found = 0;
            for (i = 0; i < s->n_items; i++)
                if (same_out(&s->item[i], in + n, get32(in + n + 32))) {
                    found = 1;
                    break;
                }
            if (!found || (w.mask & (1u << i))) return corrupt(s);             /* an output not this channel's, or twice */
            w.mask |= 1u << i;
            n += 36;
        }
        w.fee = get64(in + n); n += 8;
        w.amount = get64(in + n); n += 8;
        w.rate = get64(in + n); n += 8;
        w.built_tip = get32(in + n); n += 4;
        w.state = in[n++];
        w.height = get32(in + n); n += 4;
        w.n_old = in[n++];
        sum = sum_values(s, w.mask);
        if (w.state < GZ_XSW_S_SAVED || w.state > GZ_XSW_S_DEAD) return corrupt(s);
        if (w.state == GZ_XSW_S_RETURNED ? w.height == 0 : w.height != 0) return corrupt(s);
        if (!version_ok(w.fee, sum) || w.amount > MAX_MONEY || w.fee + w.amount != sum)   /* RULE:XSW_RECORD_SUMS */
            return corrupt(s);
        if (w.n_old > GZ_XSW_MAX_VERSIONS - 1u || len - n < (size_t)w.n_old * VER_LEN) return corrupt(s);
        for (j = 0; j < w.n_old; j++) {
            memcpy(w.old[j].txid, in + n, 32); n += 32;
            w.old[j].fee = get64(in + n); n += 8;
            w.old[j].rate = get64(in + n); n += 8;
            w.old[j].built_tip = get32(in + n); n += 4;
            if (!version_ok(w.old[j].fee, sum) || version_of(&w, w.old[j].txid) != (int)j + 1)
                return corrupt(s);                                              /* a version's sum, or a txid twice */
        }
        if (w.state != GZ_XSW_S_DEAD) {
            if (live & w.mask) return corrupt(s);                               /* an output in two live sweeps */
            live |= w.mask;
        }
        s->sweep[s->n_sweeps++] = w;
    }
    if (n != len) return corrupt(s);
    return GZ_XSW_OK;
}

/* ---- the screen ---- */

gz_xsw_err_t gz_xsw_view_item(const gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, uint32_t i,
                              gz_xsw_vitem_t *o)
{
    uint32_t k;
    uint64_t rate;
    int final;
    if (o) memset(o, 0, sizeof *o);
    if (!s || !v || !o || !params_ok(p) || i >= s->n_items) return GZ_XSW_ARGUMENT;
    o->value = s->item[i].value;
    o->back_at = gz_xsw_back_at(s, p, v, i);
    o->one_source = !v->agreed;
    final = v->agreed || ((s->alerted >> i) & 1u);                              /* a loss already alerted stays shown */
    if (final && v->gone[i]) {
        o->state = GZ_XSW_V_GONE;                                               /* never a quiet "lost" */
        o->alert = 1;
        return GZ_XSW_OK;
    }
    if (final && spent_elsewhere(s, v, i)) {                                    /* RULE:XSW_ONE_SOURCE_NO_LOSS_SHOWN */
        o->state = v->spender_ours[i] ? GZ_XSW_V_ELSEWHERE : GZ_XSW_V_TAKEN;
        o->alert = !v->spender_ours[i];
        memcpy(o->txid, v->spender[i], 32);
        o->height = v->spent_h[i];
        return GZ_XSW_OK;
    }
    for (k = 0; k < s->n_sweeps; k++) {
        const gz_xsw_sweep_t *w = &s->sweep[k];
        if (!(w->mask & (1u << i)) || w->state == GZ_XSW_S_DEAD) continue;
        o->state = w->state == GZ_XSW_S_RETURNED ? GZ_XSW_V_RETURNED : GZ_XSW_V_SENT;
        if (w->state == GZ_XSW_S_SAVED && ((s->refused_send >> k) & 1u) &&
            !(v->agreed && (v->sweep_conf[k] || any_spent(s, v, w->mask)))) {   /* RULE:XSW_REFUSED_SEND_WHILE_OFFERED */
            /* saved, and the signer would not sign it again for this broadcast: never "returning". Not once it is
             * confirmed (an earlier broadcast's) or an input is spent: send_next then offers it no more. */
            o->state = GZ_XSW_V_REFUSED;
            o->alert = 1;
            o->why = s->refused_send_why[k];                                    /* RULE:XSW_REFUSED_SEND_WHY */
            o->back_at = v->tip == UINT32_MAX ? UINT32_MAX : v->tip + 1u;
        }
        o->returned = w->amount;
        memcpy(o->txid, w->txid, 32);
        o->height = w->height;
        return GZ_XSW_OK;
    }
    if (!confirmed(v, i)) {
        o->state = GZ_XSW_V_WAITING;
        return GZ_XSW_OK;
    }
    if (!p->enabled) {
        /* before the date too: a build that cannot sweep never promises "at block N" (rev b L5) */
        o->state = GZ_XSW_V_NOT_ENABLED;                                        /* RULE:XSW_NO_DATE_WHEN_OFF */
        return GZ_XSW_OK;
    }
    if (!due(s, p, v, i)) {
        o->state = GZ_XSW_V_MATURING;
        return GZ_XSW_OK;
    }
    rate = gz_xsw_rate(p, v->estimate);
    if (rate == 0) {
        o->state = GZ_XSW_V_NO_ESTIMATE;
        return GZ_XSW_OK;
    }
    o->rate = rate;
    if (!economic(s, i, rate)) {
        o->state = GZ_XSW_V_UNECONOMIC;
        return GZ_XSW_OK;
    }
    if (gz_fc_judge(gz_xsw_fee(s, 1u << i, rate), p->cap, 0, 0) != GZ_FC_WITHIN) {
        o->state = GZ_XSW_V_ASKED;                                              /* its own sweep is over the cap */
        return GZ_XSW_OK;
    }
    if (refused_now(s, v)) {
        uint64_t at = (uint64_t)s->refused_tip + GZ_XSW_REFUSED_RETRY;
        o->state = GZ_XSW_V_REFUSED;                                            /* RULE:XSW_REFUSED_SHOWN */
        o->alert = 1;
        o->why = s->refused;
        o->back_at = at > UINT32_MAX ? UINT32_MAX : (uint32_t)at;
        return GZ_XSW_OK;
    }
    if (s->strikes && (uint64_t)v->tip < (uint64_t)s->strike_tip + gz_xsw_backoff(s->strikes)) {
        uint64_t at = (uint64_t)s->strike_tip + gz_xsw_backoff(s->strikes);
        o->state = GZ_XSW_V_RETRY;
        o->back_at = at > UINT32_MAX ? UINT32_MAX : (uint32_t)at;
        return GZ_XSW_OK;
    }
    o->state = GZ_XSW_V_DUE;
    return GZ_XSW_OK;
}

const char *gz_xsw_one_source_text(void)
{
    return "only one chain source is answering: nothing here is final until a second one agrees; sweeps already "
           "made are still being sent";
}

const char *gz_xsw_refused_text(uint8_t why)
{
    switch (why) {
    case GZ_XSW_R_ADDRESS:
        return "the signer does not accept the wallet address these coins would return to: this wallet has given "
               "out more addresses than the signer knows of; a later release cures it";
    case GZ_XSW_R_RESTORED:
        return "this wallet was restored from its words, and a restored signer signs no sweep yet; a later release "
               "cures it";
    case GZ_XSW_R_FEE: return "the fee is above the signer's own limit";
    case GZ_XSW_R_NOT_ALLOWED: return "the signer does not sign sweeps in this release";
    default: return "the signer refused the sweep";
    }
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
        return "N sat: sweeping it costs too much of what it holds at today's rate; kept, and tried again as fees fall";
    case GZ_XSW_V_ASKED: return "returning these coins costs more than your fee limit: confirm to go on";
    case GZ_XSW_V_NO_ESTIMATE: return "your coins come back once a fee estimate is available; they are safe";
    case GZ_XSW_V_NOT_ENABLED:
        return "sweeping is not enabled in this release; your coins are waiting and safe: only your key can spend them";
    case GZ_XSW_V_ELSEWHERE:
        return "already returned to your wallet in transaction T (another copy of this wallet swept it)";
    case GZ_XSW_V_TAKEN:
        return "ALERT: output O was spent by transaction T, not by this wallet: a penalty (only the revocation key can "
               "spend it besides yours)";
    case GZ_XSW_V_GONE:
        return "ALERT: the transaction that would hold output O can no longer confirm: another transaction took its input";
    case GZ_XSW_V_RETRY: return "the last sweep of these coins was spent elsewhere; trying again at block N";
    case GZ_XSW_V_REFUSED:
        return "ALERT: your signer refused to sign the return of these coins (reason R); they are safe: only your key "
               "can spend them; asked again at block N";
    default: return "unknown";
    }
}

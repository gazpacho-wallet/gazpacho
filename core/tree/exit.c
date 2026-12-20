/* spec/exit.md sections 4.1 to 4.4 (and 5.6's unlock_by): deadline
 * arithmetic on heights. Signed 64-bit throughout: an end height near zero
 * gives dates below zero, never a wrapped huge one. */
#include "gazpacho/tree.h"

#include <string.h>

gz_exit_consts_t gz_exit_signet(void)
{
    gz_exit_consts_t c = GZ_EXIT_SIGNET_INIT;
    return c;
}

#define STEP ((int64_t)GZ_TREE_TIMEOUT_STEP)

int64_t gz_exit_path_timeout(int64_t E, uint32_t d, uint32_t i, int *none)
{
    int64_t j = i;
    if (none) *none = 0;
    if (i < d) {                          /* a fixed kickoff at depth j = i */
        if (j == 0) { if (none) *none = 1; return 0; }
        return E - (2 * j - 1) * STEP;
    }
    if (i == d) {                         /* the leaf's kickoff at depth d */
        if (d == 0) { if (none) *none = 1; return 0; }
        return E - (2 * (int64_t)d - 1) * STEP;
    }
    return gz_exit_h_leaf(E, d);          /* the leaf transaction and the commitment */
}

int64_t gz_exit_h_leaf(int64_t E, uint32_t d)
{
    return E - 2 * (int64_t)d * STEP;
}

int64_t gz_exit_last_safe_confirm(int64_t E, uint32_t d, const gz_exit_consts_t *c)
{
    return gz_exit_h_leaf(E, d) - ((int64_t)c->B - 1);
}

int64_t gz_exit_leave_by(int64_t E, uint32_t d, uint32_t n_missing, const gz_exit_consts_t *c)
{
    return gz_exit_last_safe_confirm(E, d, c) - (int64_t)n_missing * c->A - c->M;
}

int64_t gz_exit_step_due(int64_t E, uint32_t d, uint32_t i, uint32_t n_missing, const gz_exit_consts_t *c)
{
    return gz_exit_last_safe_confirm(E, d, c) - ((int64_t)n_missing - (int64_t)i) * c->A - c->M;
}

int64_t gz_exit_host_force_by(int64_t E, uint32_t d, uint32_t n_host, const gz_exit_consts_t *c)
{
    return gz_exit_last_safe_confirm(E, d, c) - (int64_t)n_host * c->A - c->M_host;
}

int64_t gz_exit_unlock_by(int64_t E, uint32_t d, uint32_t n_missing, int tree_late, const gz_exit_consts_t *c)
{
    if (!tree_late) return gz_exit_last_safe_confirm(E, d, c) - c->A - c->M;
    return gz_exit_leave_by(E, d, n_missing, c);
}

int gz_exit_close_answer_ok(uint32_t D, const gz_exit_consts_t *c, uint32_t blocks)
{
    if (!c) return 0;
    return (uint64_t)blocks >= ((uint64_t)D + 3u) * c->A + c->M_host;                          /* RULE:S3_CLOSE_ANSWER_FLOOR */
}

int gz_exit_signing_check(int64_t E, uint32_t d, int64_t funding_deadline, const gz_exit_consts_t *c)
{
    return gz_exit_leave_by(E, d, d + 3, c) >= funding_deadline + (int64_t)c->B + 1;
}

/* ---- exit.md 5.10: the member's worst-case exit cost ---------------------------- */

uint64_t gz_exit_step_cost(uint64_t R, uint64_t r, uint32_t vsize, int pinned)
{
    uint64_t f = (R * vsize + 999) / 1000;
    uint64_t need = (r * (vsize + GZ_EXIT_COST_CHILD_VB) + 999) / 1000;
    uint64_t c = need > f ? need - f : 0, pin, evict;
    /* A pin matters only for a step whose own rate is below r (EXIT-FEES 1.2). */
    if (!pinned || f * 1000 >= r * vsize) return c;
    pin = (r * (vsize + GZ_EXIT_COST_PIN_VB) + 999) / 1000;
    pin = pin > f + 1 ? pin - f - 1 : 0;
    evict = pin + (GZ_EXIT_COST_INCREMENTAL * GZ_EXIT_COST_CHILD_VB + 999) / 1000;
    return evict > c ? evict : c;
}

int gz_exit_cost(const gz_terms_outer_t *o, uint64_t r, gz_exit_cost_t *out)
{
    return gz_exit_cost_form(o, r, GZ_TREE_LEAF_FORM_PAIR, out);
}

/* Solo tree, piece 5 (exit.md 5.10a): a solo member's path is the d tree
 * transactions of gz_tree_member_path, without its last two steps (the leaf
 * kickoff and the leaf transaction, which the solo tree does not have). */
static size_t form_steps(uint8_t form, size_t len)
{
    if (form != GZ_TREE_LEAF_FORM_SOLO) return len;
    return len > 2 ? len - 2 : 0;
}

int gz_exit_cost_form(const gz_terms_outer_t *o, uint64_t r, uint8_t form, gz_exit_cost_t *out)
{
    gz_tree_params_t prm;
    uint8_t outs[GZ_TREE_MAX_DEPTH + 2], d;
    uint32_t n, m, lo, hi, v;
    size_t k, len;
    uint64_t R, c, cp, f;
    int any = 0;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!o || (form != GZ_TREE_LEAF_FORM_PAIR && form != GZ_TREE_LEAF_FORM_SOLO)) return 0;
    if (r == 0) r = GZ_EXIT_PLANNING_DEFAULT;
    R = o->tree_feerate;
    if (R == 0 || R > 1000000 || r > GZ_EXIT_PLANNING_MAX) return 0;
    lo = o->minimum < 3 ? 3 : o->minimum;
    hi = o->target > GZ_TREE_MAX_MEMBERS ? GZ_TREE_MAX_MEMBERS : o->target;
    for (n = lo; n <= hi; n++) {
        if ((form == GZ_TREE_LEAF_FORM_SOLO ? gz_tree_params_solo(o, n, &prm) : gz_tree_params(o, n, &prm)) != GZ_TREE_P_OK)
            continue;
        for (m = 0; m < n; m++) {
            len = form_steps(form, gz_tree_member_path(prm.levels, prm.n_levels, n, m, &d, outs));
            if (len == 0) continue;
            c = cp = f = 0;
            for (k = 0; k < len; k++) {
                v = gz_tree_vsize(outs[k]);
                /* 5.10a's c_t is 0 while the anchor-only child reaches r; 5.10's has no such exemption */
                c += form == GZ_TREE_LEAF_FORM_SOLO ? gz_exit_cost_bump(R, r, v) : gz_exit_step_cost(R, r, v, 0);
                cp += gz_exit_step_cost(R, r, v, 1);
                f += (R * v + 999) / 1000;
            }
            if (!any || c > out->leave_alone_sat || (c == out->leave_alone_sat && d > out->depth)) {
                out->leave_alone_sat = c;
                out->host_prepaid_sat = f;
                out->depth = d;
            }
            if (cp > out->leave_alone_pinned_sat) out->leave_alone_pinned_sat = cp;
            any = 1;
        }
    }
    if (!any) { memset(out, 0, sizeof *out); return 0; }
    out->capacity_sat = o->channel_sat;
    out->exit_fee_rate = o->tree_feerate;
    out->planning_feerate = r;
    if (form == GZ_TREE_LEAF_FORM_SOLO) {
        /* exit.md 5.10a: the channel payout alone (124 vB), paid from the payout itself */
        out->at_end_date_sat = gz_exit_cost_bump(R, r, gz_tree_vsize(1));
        out->at_end_date_pinned_sat = gz_exit_cost_channel_pinned(R, r);   /* the host's commitment competes (D-solo5-5) */
        return 1;
    }
    /* D2-5: the leaf transaction (two outputs and the anchor) and the channel payout (one). */
    out->at_end_date_sat = gz_exit_step_cost(R, r, gz_tree_vsize(2), 0) + gz_exit_step_cost(R, r, gz_tree_vsize(1), 0);
    out->at_end_date_pinned_sat = gz_exit_step_cost(R, r, gz_tree_vsize(2), 1) + gz_exit_step_cost(R, r, gz_tree_vsize(1), 1);
    return 1;
}

uint64_t gz_exit_cost_worst(const gz_exit_cost_t *c)
{
    if (!c) return UINT64_MAX;
    return c->at_end_date_sat > c->leave_alone_sat ? c->at_end_date_sat : c->leave_alone_sat;
}

/* ---- OD-16 (b), 2026-12-13: the exit-cost display (tree.h; terms.md 4.2a "The display") ---- */

uint64_t gz_exit_cost_fixed_rate(size_t i)
{
    switch (i) {
    case 0: return 1000;
    case 1: return 10000;
    case 2: return 50000;
    default: return 0;
    }
}

static uint64_t ceil_k(uint64_t rate, uint64_t vsize)
{
    return (rate * vsize + 999) / 1000;
}

uint64_t gz_exit_cost_bump(uint64_t R, uint64_t r, uint32_t vsize)
{
    uint64_t f = ceil_k(R, vsize), need;
    /* the keyless anchor-only child already reaches r: no coin, no key, no bump */
    if ((f + GZ_TREE_ANCHOR_SAT) * 1000 >= r * ((uint64_t)vsize + GZ_EXIT_COST_ANCHOR_ONLY_VB)) return 0;
    need = ceil_k(r, (uint64_t)vsize + GZ_EXIT_COST_CHILD_VB);
    return need > f ? need - f : 0;
}

uint64_t gz_exit_cost_leaf(uint64_t R, uint64_t r)
{
    return gz_exit_cost_bump(R, r, gz_tree_vsize(1));
}

uint64_t gz_exit_cost_leaf_pinned(uint64_t R, uint64_t r)
{
    uint32_t v1 = gz_tree_vsize(1), v2 = gz_tree_vsize(2);
    uint64_t c = gz_exit_cost_leaf(R, r), p2a, host, f1 = ceil_k(R, v1);
    if (f1 * 1000 >= r * v1) return c;                      /* the payout's own rate reaches r: nothing to pin */
    p2a = gz_exit_step_cost(R, r, v1, 1);
    /* the host's leaf transaction and a 1,000-vB child, just below r, replaced by the payout and its own child */
    host = ceil_k(r, (uint64_t)v2 + GZ_EXIT_COST_PIN_VB);
    host = host > 0 ? host - 1 : 0;
    host += ceil_k(GZ_EXIT_COST_RELAY_INCR_29, (uint64_t)v1 + GZ_EXIT_COST_CHILD_VB);
    host = host > f1 ? host - f1 : 0;
    if (p2a > c) c = p2a;
    return host > c ? host : c;
}

uint64_t gz_exit_cost_channel_pinned(uint64_t R, uint64_t r)
{
    uint32_t v1 = gz_tree_vsize(1);
    uint64_t c = gz_exit_cost_leaf(R, r), p2a = 0, host, f1 = ceil_k(R, v1);
    /* a stranger's P2A pin attaches to the payout: none once the payout's own rate reaches r */
    if (f1 * 1000 < r * v1) p2a = gz_exit_step_cost(R, r, v1, 1);
    /* The host's commitment does not attach to the payout: it spends the same channel output and is
     * valid in the same block (nSequence 1 on both, channel.md 4.1), so whatever the payout's own rate,
     * its package must pay the competing package's whole fee plus the incremental fee (exit.md 6.4a,
     * Y). The commitment at its largest, and a 1,000-vB child just below r, replaced by the channel
     * payout and its own child at the 1 sat/vB incremental relay fee (Core 28.x and 29.0). */
    host = ceil_k(r, (uint64_t)GZ_EXIT_COST_COMMIT_VB + GZ_EXIT_COST_COMMIT_HTLC_VB * GZ_EXIT_COST_COMMIT_MAX_HTLC +
                         GZ_EXIT_COST_PIN_VB);
    host = host > 0 ? host - 1 : 0;
    host += ceil_k(GZ_EXIT_COST_INCREMENTAL, (uint64_t)v1 + GZ_EXIT_COST_CHILD_VB);
    host = host > f1 ? host - f1 : 0;
    if (p2a > c) c = p2a;
    return host > c ? host : c;
}

uint64_t gz_exit_cost_commitment(uint64_t R, uint64_t r)
{
    uint64_t f = ceil_k(R, GZ_EXIT_COST_COMMIT_VB) + GZ_EXIT_COST_COMMIT_ANCHOR, commit = 0, need;
    if (ceil_k(r, GZ_EXIT_COST_COMMIT_VB + GZ_EXIT_COST_COMMIT_AO_VB) > f) {
        need = ceil_k(r, GZ_EXIT_COST_COMMIT_VB + GZ_EXIT_COST_COMMIT_WC_VB);
        commit = need > f ? need - f : 0;
    }
    return commit + ceil_k(r, GZ_EXIT_COST_SWEEP_VB);
}

/* Placeholder keys: the builder's amounts do not depend on them (model.c), and
 * nothing built with them leaves gz_exit_cost_rates. */
static int display_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest,
                       const uint8_t *merkle, uint8_t internal[32], uint8_t output[32])
{
    (void)ctx; (void)first; (void)rest; (void)n_rest; (void)merkle;
    memset(internal, 0x02, 32);
    memset(output, 0x03, 32);
    return 1;
}

/* What member m is short of channel_sat after bumping a state of `vsize` that pays it `pay`. */
static uint64_t short_of(uint64_t R, uint64_t r, uint32_t vsize, uint64_t pay, uint64_t channel)
{
    uint64_t b = gz_exit_cost_bump(R, r, vsize);
    if (pay < channel) return b + (channel - pay);           /* never in a checked tree: fail closed */
    return b > pay - channel ? b - (pay - channel) : 0;
}

int gz_exit_cost_rates(const gz_terms_outer_t *o, uint32_t members, const uint64_t *rates, size_t n,
                       gz_tree_t *tree, gz_payouts_t *ps, gz_exit_cost_rate_t *out, uint32_t *members_used)
{
    return gz_exit_cost_rates_form(o, members, rates, n, GZ_TREE_LEAF_FORM_PAIR, tree, ps, out, members_used);
}

int gz_exit_cost_rates_form(const gz_terms_outer_t *o, uint32_t members, const uint64_t *rates, size_t n, uint8_t form,
                            gz_tree_t *tree, gz_payouts_t *ps, gz_exit_cost_rate_t *out, uint32_t *members_used)
{
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33], host[33];   /* placeholders on the stack: the core holds no data */
    gz_tree_crypto_t cr;
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t outs[GZ_TREE_MAX_DEPTH + 2], d;
    uint32_t lo, hi, cnt, m, k, used = 0;
    uint64_t R, r, leave, pinned, best_leave, best_pinned;
    size_t i, j, len;
    if (members_used) *members_used = 0;
    if (!out) return 0;
    if (n) memset(out, 0, n * sizeof *out);
    if (!o || !rates || !n || !tree || !ps || (form != GZ_TREE_LEAF_FORM_PAIR && form != GZ_TREE_LEAF_FORM_SOLO)) return 0;
    memset(keys, 0, sizeof keys);
    memset(host, 0, sizeof host);
    R = o->tree_feerate;
    if (R == 0 || R > 1000000) return 0;
    for (i = 0; i < n; i++)
        if (rates[i] > GZ_EXIT_PLANNING_MAX) return 0;
    lo = o->minimum < 3 ? 3 : o->minimum;
    hi = o->target > GZ_TREE_MAX_MEMBERS ? GZ_TREE_MAX_MEMBERS : o->target;
    if (members) lo = hi = members;
    /* the tree at the largest count up to hi that builds and pays (C_factory grows with it) */
    for (cnt = hi; cnt >= lo && cnt >= 3 && !used; cnt--) {
        if ((form == GZ_TREE_LEAF_FORM_SOLO ? gz_tree_params_solo(o, cnt, &prm)
                                            : gz_tree_params_profile(o, cnt, GZ_TREE_PROFILE_D2, &prm)) != GZ_TREE_P_OK)
            continue;
        memset(&cr, 0, sizeof cr);
        cr.agg_tweak = display_agg;
        memset(&bi, 0, sizeof bi);
        bi.profile = GZ_TREE_PROFILE_D2;
        if (form == GZ_TREE_LEAF_FORM_SOLO) {
            /* solo-2's inputs (terms.md 4.2b): c; spare rule 0 is bi's zero, and no spare CSV is read */
            bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
            bi.capacity = prm.capacity;
        }
        bi.levels = prm.levels;
        bi.n_levels = prm.n_levels;
        bi.fixed_levels = prm.D;
        bi.n_members = cnt;
        bi.host_key = host;
        bi.member_keys = (const uint8_t (*)[33])keys;
        bi.tree_feerate = R;
        bi.funding_amount = prm.funding_amount;
        if (gz_tree_build(&bi, &cr, tree) != GZ_TREE_B_OK) continue;
        if (gz_tree_payouts(tree, 1000u, R, ps) != GZ_PAYOUT_OK) continue;   /* any E: it is only the lock time */
        used = cnt;
    }
    if (!used) return 0;
    for (i = 0; i < n; i++) {
        r = rates[i] ? rates[i] : GZ_EXIT_PLANNING_DEFAULT;
        out[i].feerate = r;
        out[i].leaf_sat = gz_exit_cost_leaf(R, r);
        /* the solo tree has no leaf transaction for the host to pin, but its commitment competes for
         * the channel output (exit.md 6.4a step 3; D-solo5-2, D-solo5-5) */
        out[i].leaf_pinned_sat = form == GZ_TREE_LEAF_FORM_SOLO ? gz_exit_cost_channel_pinned(R, r)
                                                                : gz_exit_cost_leaf_pinned(R, r);
        /* every state of every member: the distribution, the tree and kickoff payouts, the channel payout */
        for (j = 0; j < ps->n; j++) {
            const gz_payout_t *p = &ps->p[j];
            uint64_t s;
            if (p->kind == GZ_PAYOUT_SPARE) continue;       /* the spare is the host's windfall at E, not the member's due */
            for (m = p->first; m < (uint32_t)p->first + p->count; m++) {
                s = short_of(R, r, gz_tree_vsize(p->count), gz_payout_amount(ps, p, m), o->channel_sat);
                if (s > out[i].factory_sat) out[i].factory_sat = s;
                if (p->count == 1 && s > out[i].leaf_sat) out[i].leaf_sat = s;   /* fail closed: never below a one-member state */
            }
        }
        /* leaving alone now: the costliest path of any count the member might be placed in */
        best_leave = best_pinned = 0;
        for (cnt = lo; cnt <= hi; cnt++) {
            if ((form == GZ_TREE_LEAF_FORM_SOLO ? gz_tree_params_solo(o, cnt, &prm) : gz_tree_params(o, cnt, &prm)) != GZ_TREE_P_OK)
                continue;
            for (m = 0; m < cnt; m++) {
                len = form_steps(form, gz_tree_member_path(prm.levels, prm.n_levels, cnt, m, &d, outs));
                for (leave = pinned = 0, k = 0; k < len; k++) {
                    leave += gz_exit_cost_bump(R, r, gz_tree_vsize(outs[k]));
                    pinned += gz_exit_step_cost(R, r, gz_tree_vsize(outs[k]), 1);
                }
                if (len && leave > best_leave) best_leave = leave;
                if (len && pinned > best_pinned) best_pinned = pinned;
            }
        }
        out[i].leave_now_sat = best_leave + gz_exit_cost_commitment(R, r);
        out[i].leave_now_pinned_sat = best_pinned + gz_exit_cost_commitment(R, r);
        if (out[i].leave_now_pinned_sat < out[i].leave_now_sat) out[i].leave_now_pinned_sat = out[i].leave_now_sat;
        out[i].room_sat = o->channel_sat;
        out[i].room_with_reserve_sat = o->channel_sat > out[i].leaf_sat ? o->channel_sat - out[i].leaf_sat : 0;
    }
    if (members_used) *members_used = used;
    return 1;
}

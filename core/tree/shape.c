/* terms.md section 4: the split rule, D, each transaction's fee and the
 * funding amount, written out from the import's behaviour (pin 50f7fa13,
 * src/factory.c:1132-1197 the leaf rule and split_clients_for_arity,
 * :588-608 a node's fee and anchor, :2131-2142 and :1611-1616 amounts;
 * src/fee.c:39-47 and :92-114 the fee and the size). */
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

size_t gz_tree_levels(const gz_shape_entry_t *e, uint8_t levels[GZ_TREE_MAX_LEVELS])
{
    size_t i, n;
    if (!e || e->n_interior > GZ_TERMS_MAX_INTERIOR) return 0;
    n = e->n_interior;
    for (i = 0; i < n; i++) levels[i] = e->interior[i];
    levels[n] = e->leaf_kind;
    return n + 1;
}

const gz_shape_entry_t *gz_tree_shape_for(const gz_terms_outer_t *t, uint32_t n)
{
    size_t i;
    if (!t) return NULL;
    for (i = 0; i < t->n_shapes && i < GZ_TERMS_MAX_SHAPES; i++)
        if (t->shapes[i].max_members >= n) return &t->shapes[i];
    return NULL;
}

uint32_t tr_children(const uint8_t *levels, size_t n_levels, uint32_t m, uint32_t d, uint32_t sizes[16])
{
    uint32_t a = tr_level(levels, n_levels, d), j, rem = m, k = 0;
    if (a == GZ_TERMS_LEAF_PS) {
        if (m < 2) return 0;
        sizes[0] = m / 2;
        sizes[1] = m - m / 2;
        return 2;
    }
    if (a < 4 || a > 15 || m <= a) return 0;
    for (j = 0; j < a && rem > 0; j++) {
        uint32_t c = (rem + (a - j) - 1) / (a - j);
        if (c > rem) c = rem;
        sizes[k++] = c;
        rem -= c;
    }
    return k;
}

int tr_split(const uint8_t *levels, size_t n_levels, uint32_t m, uint32_t d, uint8_t *depths, uint32_t *k,
             uint32_t max_depth)
{
    uint32_t sizes[16], n, i;
    if (d > max_depth || m == 0) return 0;
    if (tr_level(levels, n_levels, d) == GZ_TERMS_LEAF_PS && m == 1) {
        if (depths) depths[*k] = (uint8_t)d;
        (*k)++;
        return 1;
    }
    n = tr_children(levels, n_levels, m, d, sizes);
    if (n == 0) return 0;
    for (i = 0; i < n; i++)
        if (!tr_split(levels, n_levels, sizes[i], d + 1, depths, k, max_depth)) return 0;
    return 1;
}

static int levels_ok(const uint8_t *levels, size_t n_levels)
{
    return levels && n_levels >= 1 && n_levels <= GZ_TREE_MAX_LEVELS;
}

int gz_tree_split(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint8_t *depths)
{
    uint32_t k = 0;
    if (!levels_ok(levels, n_levels) || !depths || n_members == 0) return 0;
    return tr_split(levels, n_levels, n_members, 0, depths, &k, GZ_TREE_MAX_DEPTH) && k == n_members;
}

uint32_t gz_tree_vsize(uint32_t k)
{
    return (4 * (64 + 43 * k) + 2 + 66 + 3) / 4;
}

uint64_t gz_tree_fee(uint64_t feerate, uint32_t k)
{
    uint64_t v = gz_tree_vsize(k), fee;
    if (feerate == 0) return 0;
    /* fee_at_rate: bounded before the product is formed, so it never overflows. */
    if (feerate > GZ_TREE_FEE_MAX_SAT * 1000 / v) return GZ_TREE_FEE_INVALID;
    fee = (feerate * v + 999) / 1000;
    return fee > GZ_TREE_FEE_MAX_SAT ? GZ_TREE_FEE_INVALID : fee;
}

uint64_t gz_tree_anchor(uint64_t feerate)
{
    return feerate == 0 ? 0 : GZ_TREE_ANCHOR_SAT;
}

static int add_ok(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a > UINT64_MAX - b) return 0;
    *out = a + b;
    return 1;
}

static int mul_ok(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a && b > UINT64_MAX / a) return 0;
    *out = a * b;
    return 1;
}

/* What a transaction with k P2TR outputs takes out of its input: its fee and
 * its anchor (the import's node_reserve). 0 if the rate gives no payable fee. */
static int cost_ok(uint64_t rate, uint32_t k, uint64_t *out)
{
    uint64_t fee = gz_tree_fee(rate, k);
    return fee != GZ_TREE_FEE_INVALID && add_ok(fee, gz_tree_anchor(rate), out);
}

static int requirement(const uint8_t *levels, size_t nl, uint32_t m, uint32_t d, uint64_t channel, uint64_t rate,
                       uint64_t *out)
{
    uint32_t sizes[16], n, i;
    uint64_t best = 0, r, x;
    if (d > GZ_TREE_MAX_DEPTH || m == 0) return 0;
    if (tr_level(levels, nl, d) == GZ_TERMS_LEAF_PS && m == 1) {
        /* R(leaf) = 2 channel + fee(1) + anchor (its kickoff) + fee(2) + anchor (the leaf transaction) */
        return mul_ok(channel, 2, &r) && cost_ok(rate, 1, &x) && add_ok(r, x, &r)
            && cost_ok(rate, 2, &x) && add_ok(r, x, out);
    }
    n = tr_children(levels, nl, m, d, sizes);
    if (n == 0) return 0;
    for (i = 0; i < n; i++) {
        if (!requirement(levels, nl, sizes[i], d + 1, channel, rate, &r)) return 0;
        if (r > best) best = r;
    }
    /* R(node with k children) = k max R(child) + fee(k) + anchor */
    return mul_ok(best, n, &r) && cost_ok(rate, n, &x) && add_ok(r, x, out);
}

int gz_tree_requirement(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint64_t channel_sat,
                        uint64_t feerate, uint64_t *out)
{
    if (!levels_ok(levels, n_levels) || !out) return 0;
    return requirement(levels, n_levels, n_members, 0, channel_sat, feerate, out);
}

/* terms.md 4.2a, spare rule 1: R1 of a node of m members at depth d, every
 * capacity c and every leaf's stock S. Bounded by GZ_TREE_CAPACITY_MAX at
 * every step, so no sum can wrap. */
int tr_requirement_r1(const uint8_t *levels, size_t nl, uint32_t m, uint32_t d, uint64_t capacity, uint64_t stock,
                      uint64_t rate, uint64_t *out)
{
    uint32_t sizes[16], n, i;
    uint64_t sum = 0, r, x;
    if (d > GZ_TREE_MAX_DEPTH || m == 0 || capacity > GZ_TREE_CAPACITY_MAX || stock > GZ_TREE_CAPACITY_MAX) return 0;
    if (tr_level(levels, nl, d) == GZ_TERMS_LEAF_PS && m == 1) {
        /* R1(leaf) = c + S + fee(1) + anchor (its kickoff) + fee(2) + anchor (the leaf transaction) */
        if (!cost_ok(rate, 1, &x) || !add_ok(capacity + stock, x, &r) || !cost_ok(rate, 2, &x) || !add_ok(r, x, &r)
            || r > GZ_TREE_CAPACITY_MAX)
            return 0;
        *out = r;
        return 1;
    }
    n = tr_children(levels, nl, m, d, sizes);
    if (n == 0) return 0;
    for (i = 0; i < n; i++) {
        if (!tr_requirement_r1(levels, nl, sizes[i], d + 1, capacity, stock, rate, &r)) return 0;
        sum += r;                                       /* each at most 2.1e15, at most 16 of them */
        if (sum > GZ_TREE_CAPACITY_MAX) return 0;
    }
    /* R1(node with k children) = the sum of R1(child) + fee(k) + anchor */
    if (!cost_ok(rate, n, &x) || !add_ok(sum, x, &r) || r > GZ_TREE_CAPACITY_MAX) return 0;
    *out = r;
    return 1;
}

int gz_tree_requirement_r1(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint64_t capacity,
                           uint64_t stock, uint64_t feerate, uint64_t *out)
{
    if (!levels_ok(levels, n_levels) || !out) return 0;
    return tr_requirement_r1(levels, n_levels, n_members, 0, capacity, stock, feerate, out);
}

static uint32_t max_children(const uint8_t *levels, size_t nl, uint32_t m, uint32_t d)
{
    uint32_t sizes[16], n, i, best;
    if (tr_level(levels, nl, d) == GZ_TERMS_LEAF_PS && m == 1) return 2;   /* the leaf transaction */
    n = tr_children(levels, nl, m, d, sizes);
    best = n;
    for (i = 0; i < n; i++) {
        uint32_t c = max_children(levels, nl, sizes[i], d + 1);
        if (c > best) best = c;
    }
    return best;
}

static uint32_t node_count(const uint8_t *levels, size_t nl, uint32_t m, uint32_t d)
{
    uint32_t sizes[16], n, i, total = 1;
    if (d >= GZ_TREE_MAX_DEPTH) return 0;
    if (tr_level(levels, nl, d) == GZ_TERMS_LEAF_PS && m == 1) return 2;   /* the leaf's kickoff and state */
    n = tr_children(levels, nl, m, d, sizes);
    if (n == 0) return 0;
    for (i = 0; i < n; i++) total += node_count(levels, nl, sizes[i], d + 1);
    return total;
}

uint32_t gz_tree_node_count(const gz_tree_params_t *p)
{
    if (!p || !p->n_levels) return 0;
    return node_count(p->levels, p->n_levels, p->n_members, 0);
}

gz_tree_p_err_t gz_tree_params(const gz_terms_outer_t *t, uint32_t n, gz_tree_params_t *p)
{
    return gz_tree_params_profile(t, n, GZ_TREE_PROFILE_INTERIM, p);
}

gz_tree_p_err_t gz_tree_params_profile(const gz_terms_outer_t *t, uint32_t n, uint8_t profile, gz_tree_params_t *p)
{
    return gz_tree_params_rule(t, n, profile, GZ_TREE_SPARE_RULE_0, p);
}

gz_tree_p_err_t gz_tree_params_rule(const gz_terms_outer_t *t, uint32_t n, uint8_t profile, uint8_t spare_rule,
                                    gz_tree_params_t *p)
{
    const gz_shape_entry_t *e;
    uint32_t i;
    uint64_t channel, reserve, stock;
    if (!t || !p) return GZ_TREE_P_COUNT;
    memset(p, 0, sizeof *p);
    /* Rule 1 exists for design-2 trees only (terms.md 4.2a's table). */
    if (spare_rule != GZ_TREE_SPARE_RULE_0 && (spare_rule != GZ_TREE_SPARE_RULE_1 || profile != GZ_TREE_PROFILE_D2))
        return GZ_TREE_P_RULE;
    if (n < 3 || n > GZ_TREE_MAX_MEMBERS) return GZ_TREE_P_COUNT;
    e = gz_tree_shape_for(t, n);
    if (!e) return GZ_TREE_P_NO_SHAPE;
    p->n_members = n;
    p->n_levels = gz_tree_levels(e, p->levels);
    if (!p->n_levels || !gz_tree_split(p->levels, p->n_levels, n, p->depth)) return GZ_TREE_P_SPLIT;
    for (i = 0; i < n; i++)
        if (p->depth[i] > p->D) p->D = p->depth[i];
    p->max_children = max_children(p->levels, p->n_levels, n, 0);
    p->V = gz_tree_vsize(p->max_children);
    p->tree_feerate = t->tree_feerate;
    channel = t->channel_sat;
    if (profile == GZ_TREE_PROFILE_D2) {
        /* terms.md 4.2's design-2 R(leaf): every capacity is channel_sat + P(R). */
        reserve = gz_tree_payout_reserve(p->tree_feerate);
        if (reserve == GZ_TREE_FEE_INVALID || channel > UINT64_MAX - reserve) return GZ_TREE_P_OVERFLOW;
        channel += reserve;
    } else if (profile != 0 && profile != GZ_TREE_PROFILE_INTERIM) {
        return GZ_TREE_P_COUNT;
    }
    p->spare_rule = spare_rule;
    p->capacity = channel;
    if (spare_rule == GZ_TREE_SPARE_RULE_1) {
        /* terms.md 4.2a: c and R1(root) at most 2.1e15 (the import's capacity bound). */
        stock = gz_tree_spare_min(p->tree_feerate);
        if (channel > GZ_TREE_CAPACITY_MAX || stock == GZ_TREE_FEE_INVALID
            || !gz_tree_requirement_r1(p->levels, p->n_levels, n, channel, stock, p->tree_feerate, &p->funding_amount))
            return GZ_TREE_P_OVERFLOW;
        return GZ_TREE_P_OK;
    }
    if (!gz_tree_requirement(p->levels, p->n_levels, n, channel, p->tree_feerate, &p->funding_amount))
        return GZ_TREE_P_OVERFLOW;
    return GZ_TREE_P_OK;
}

static int path(const uint8_t *levels, size_t nl, uint32_t m, uint32_t d, uint32_t offset, uint32_t member,
                uint8_t *outs, size_t *n)
{
    uint32_t sizes[16], k, i, off = offset;
    if (d >= GZ_TREE_MAX_DEPTH) return 0;   /* keeps outs[] inside GZ_TREE_MAX_DEPTH + 2 */
    if (tr_level(levels, nl, d) == GZ_TERMS_LEAF_PS && m == 1) {
        if (offset != member) return 0;
        outs[(*n)++] = 1;      /* the leaf's kickoff: the leaf transaction's output */
        outs[(*n)++] = 2;      /* the leaf transaction: channel and spare liquidity */
        return 1;
    }
    k = tr_children(levels, nl, m, d, sizes);
    if (k == 0) return 0;
    for (i = 0; i < k; i++) {
        if (member >= off && member < off + sizes[i]) {
            outs[(*n)++] = (uint8_t)k;
            return path(levels, nl, sizes[i], d + 1, off, member, outs, n);
        }
        off += sizes[i];
    }
    return 0;
}

size_t gz_tree_member_path(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint32_t member,
                           uint8_t *depth, uint8_t outs[GZ_TREE_MAX_DEPTH + 2])
{
    size_t n = 0;
    if (!levels_ok(levels, n_levels) || !depth || !outs || member >= n_members) return 0;
    if (!path(levels, n_levels, n_members, 0, 0, member, outs, &n)) return 0;
    *depth = (uint8_t)(n - 2);
    return n;
}

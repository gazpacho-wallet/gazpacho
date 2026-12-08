/* Design 2's payouts, from the rules (tree.h, "design 2: the payouts").
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. docs/design-2026-12/DESIGN-2-BUILD.md 1.2 to 1.4
 * and 2.5, written from spec/exit.md 3.1 and #508's payout rule (upstream
 * draft, factory_payout.c at 6e79b537, read, not imported):
 *   tree payout     each member under the spent output its payout capacity +
 *                   (value - fee - anchor - capacities) / k; the remainder
 *                   of the division to the fee
 *   channel payout  value - fee - anchor
 *   spare payout    value - fee - anchor, if at least 546; else none
 *   distribution    the import's balanced distribution with the capacities
 *                   read from the leaves (factory.c:5358-5389, 5523-5602):
 *                   each capacity + (budget - capacities) / n, remainder to
 *                   the first member, budget = funding - fee - anchor
 * Pure like the rest of the core: no allocation, no I/O. */
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

uint64_t gz_tree_payout_reserve(uint64_t feerate)
{
    /* 125 vbytes: a one-member payout with room for a 65-byte signature. */
    if (feerate > GZ_TREE_FEE_MAX_SAT * 1000 / 125) return GZ_TREE_FEE_INVALID;
    return (feerate * 125 + 999) / 1000 + gz_tree_anchor(feerate);
}

static gz_payout_t *next(gz_payouts_t *ps)
{
    gz_payout_t *p;
    if (ps->n >= GZ_PAYOUT_MAX) return NULL;
    p = &ps->p[ps->n++];
    memset(p, 0, sizeof *p);
    return p;
}

/* The spent output: output `vout` of node `node`, or the funding (node -1). */
static void spends(gz_payout_t *p, const gz_tree_t *t, int node, uint32_t vout)
{
    p->node = (int16_t)node;
    if (node < 0) {
        const gz_tree_node_t *root = &t->node[0];
        memcpy(p->spent_txid, root->spent_txid, 32);
        p->spent_vout = root->spent_vout;
        p->vout = (uint8_t)root->spent_vout;
        p->spent_amount = root->spent_amount;
        memcpy(p->spent_script, root->spent_script, 34);
    } else {
        const gz_tree_node_t *n = &t->node[node];
        memcpy(p->spent_txid, n->txid, 32);
        p->spent_vout = vout;
        p->vout = (uint8_t)vout;
        p->spent_amount = n->out_amount[vout];
        memcpy(p->spent_script, n->out_script[vout], 34);
    }
}

/* Members [first, first + count) paid from p->spent_amount: their capacities
 * first, then an equal share of the rest. The remainder of the division goes
 * to the fee (tree payouts) or to the first member (the distribution). */
static gz_payout_err_t split(gz_payouts_t *ps, gz_payout_t *p, uint32_t first, uint32_t count, int rem_to_first)
{
    uint64_t fee, anchor = gz_tree_anchor(ps->tree_feerate), caps = 0, rest, rem;
    uint32_t m;
    if (count == 0) return GZ_PAYOUT_ARGUMENT;
    if (count > GZ_PAYOUT_MAX_MEMBERS) return GZ_PAYOUT_TOO_MANY;
    fee = gz_tree_fee(ps->tree_feerate, count);
    if (fee == GZ_TREE_FEE_INVALID) return GZ_PAYOUT_ARGUMENT;
    for (m = first; m < first + count; m++) caps += ps->capacity[m];   /* at most 256 x 2^51: no overflow */
    if (p->spent_amount < caps || p->spent_amount - caps < fee + anchor) return GZ_PAYOUT_SHORT;
    rest = p->spent_amount - caps - fee - anchor;
    p->first = (uint16_t)first;
    p->count = (uint16_t)count;
    p->share = rest / count;
    rem = rest - p->share * count;
    p->anchor = anchor;
    p->fee = rem_to_first ? fee : fee + rem;
    return GZ_PAYOUT_OK;
}

/* A one-member payout of output `vout` of leaf transaction `node`. */
static gz_payout_err_t single(gz_payouts_t *ps, const gz_tree_t *t, int node, uint32_t vout, uint8_t kind)
{
    uint64_t fee = gz_tree_fee(ps->tree_feerate, 1), anchor = gz_tree_anchor(ps->tree_feerate), value;
    gz_payout_t *p;
    if (fee == GZ_TREE_FEE_INVALID) return GZ_PAYOUT_ARGUMENT;
    value = t->node[node].out_amount[vout];
    if (value < fee + anchor || value - fee - anchor < GZ_TREE_DUST_SAT) {
        /* The spare: no payout when it cannot pay 546 after its fee and
         * anchor (#508); the channel: a refusal. */
        return kind == GZ_PAYOUT_SPARE ? GZ_PAYOUT_OK : GZ_PAYOUT_DUST;
    }
    if (!(p = next(ps))) return GZ_PAYOUT_ARGUMENT;
    p->kind = kind;
    spends(p, t, node, vout);
    p->first = t->node[node].first;
    p->count = 1;
    p->share = value - fee - anchor;
    p->fee = fee;
    p->anchor = anchor;
    return GZ_PAYOUT_OK;
}

gz_payout_err_t gz_tree_payouts(const gz_tree_t *t, uint32_t E, uint64_t feerate, gz_payouts_t *out)
{
    uint32_t i, j, o, m;
    gz_payout_err_t e;
    gz_payout_t *p;
    if (!t || !out) return GZ_PAYOUT_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (t->n_members < 1 || t->n_members > GZ_TREE_MAX_MEMBERS || t->n_nodes < 2 || t->n_nodes > GZ_TREE_MAX_NODES
        || E == 0 || E >= 500000000 || feerate == 0 || gz_tree_payout_reserve(feerate) == GZ_TREE_FEE_INVALID)
        return GZ_PAYOUT_ARGUMENT;
    /* A D2 tree only: no timeout leaf and nSequence 1 on every transaction. */
    for (i = 0; i < t->n_nodes; i++)
        if (t->node[i].has_merkle || t->node[i].cltv != 0 || t->node[i].nsequence != GZ_TREE_D2_NSEQUENCE)
            return GZ_PAYOUT_NOT_D2;
    out->n_members = t->n_members;
    out->end_height = E;
    out->tree_feerate = feerate;
    for (m = 0; m < t->n_members; m++) {
        const gz_tree_node_t *s = &t->node[t->leaf_state[m]];
        if (s->kind != GZ_NODE_LEAF_STATE || s->first != m || s->n_out != 3 || s->out_kind[0] != GZ_OUT_CHANNEL)
            return GZ_PAYOUT_ARGUMENT;
        out->capacity[m] = s->out_amount[0];
    }
    /* The distribution transaction, on the funding output. */
    p = next(out);
    p->kind = GZ_PAYOUT_DISTRIBUTION;
    spends(p, t, -1, 0);
    if ((e = split(out, p, 0, t->n_members, 1)) != GZ_PAYOUT_OK) return e;
    /* Every other shared output, by node and output index. */
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        for (o = 0; o < n->n_out; o++) {
            switch (n->out_kind[o]) {
            case GZ_OUT_CHILD:
                for (j = i + 1; j < t->n_nodes; j++)
                    if (t->node[j].parent == (int16_t)i && t->node[j].parent_vout == o) break;
                if (j == t->n_nodes) return GZ_PAYOUT_ARGUMENT;
                if (!(p = next(out))) return GZ_PAYOUT_ARGUMENT;
                p->kind = GZ_PAYOUT_TREE;
                spends(p, t, (int)i, o);
                if ((e = split(out, p, t->node[j].first, t->node[j].count, 0)) != GZ_PAYOUT_OK) return e;
                break;
            case GZ_OUT_CHANNEL:
                if ((e = single(out, t, (int)i, o, GZ_PAYOUT_CHANNEL)) != GZ_PAYOUT_OK) return e;
                break;
            case GZ_OUT_LSTOCK:
                if ((e = single(out, t, (int)i, o, GZ_PAYOUT_SPARE)) != GZ_PAYOUT_OK) return e;
                break;
            case GZ_OUT_STATE:      /* the leaf kickoff's output into the leaf transaction: none (D2-13R) */
            case GZ_OUT_ANCHOR:
                break;
            default:
                return GZ_PAYOUT_ARGUMENT;
            }
        }
    }
    return GZ_PAYOUT_OK;
}

uint64_t gz_payout_amount(const gz_payouts_t *ps, const gz_payout_t *p, uint32_t m)
{
    uint64_t rest, rem;
    if (!ps || !p || m < p->first || m >= (uint32_t)p->first + p->count || m >= GZ_TREE_MAX_MEMBERS) return 0;
    switch (p->kind) {
    case GZ_PAYOUT_CHANNEL:
    case GZ_PAYOUT_SPARE:
        return p->share;
    case GZ_PAYOUT_TREE:
        return ps->capacity[m] + p->share;
    case GZ_PAYOUT_DISTRIBUTION:
        if (m != p->first) return ps->capacity[m] + p->share;
        /* the remainder of the equal split, which the fee does not keep */
        rest = p->spent_amount - p->fee - p->anchor;
        for (uint32_t k = p->first; k < (uint32_t)p->first + p->count; k++) rest -= ps->capacity[k];
        rem = rest - p->share * p->count;
        return ps->capacity[m] + p->share + rem;
    }
    return 0;
}

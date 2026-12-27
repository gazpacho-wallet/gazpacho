/* Design 2's payouts, from the rules (tree.h, "design 2: the payouts").
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. docs/design-2026-12/DESIGN-2-BUILD.md 1.2 to 1.4
 * and 2.5, written from spec/exit.md 3.1 and #508's payout rule (upstream
 * draft, factory_payout.c at 6e79b537, read, not imported):
 *   tree payout     each member under the spent output its payout capacity +
 *                   (value - fee - anchor - capacities) / k; the remainder
 *                   of the division to the fee; on every output whose child
 *                   is fixed (relative lock at most 1), the leaf kickoff's
 *                   output into a one-member leaf included (the kickoff
 *                   payout, B0-1; exit.md 3.1, owner OD-1 (a))
 *   channel payout  value - fee - anchor
 *   spare payout    value - fee - anchor, if at least 546; else none
 *   distribution    the import's balanced distribution with the capacities
 *                   read from the leaves (factory.c:5358-5389, 5523-5602):
 *                   each capacity + (budget - capacities) / n, remainder to
 *                   the first member, budget = funding - fee - anchor
 * Pure like the rest of the core: no allocation, no I/O. */
#include "gazpacho/autospend.h"
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

uint64_t gz_tree_payout_reserve(uint64_t feerate)
{
    /* 125 vbytes: a one-member payout with room for a 65-byte signature. */
    if (feerate > GZ_TREE_FEE_MAX_SAT * 1000 / 125) return GZ_TREE_FEE_INVALID;
    return (feerate * 125 + 999) / 1000 + gz_tree_anchor(feerate);
}

uint64_t gz_tree_spare_min(uint64_t feerate)
{
    /* terms.md 4.2a: S_min(R) = P(R) + 546, so the spare payout pays at least 546 at every rate. */
    uint64_t p = gz_tree_payout_reserve(feerate);
    return p == GZ_TREE_FEE_INVALID ? GZ_TREE_FEE_INVALID : p + GZ_TREE_DUST_SAT;
}

static void taptweak(const uint8_t internal[32], const uint8_t *merkle, uint8_t out[32])
{
    tr_sha256_t s;
    tr_tagged_init(&s, "TapTweak");
    tr_sha256_write(&s, internal, 32);
    if (merkle) tr_sha256_write(&s, merkle, 32);
    tr_sha256_done(&s, out);
}

/* The key the payout's signers sign under: `internal`, tweaked with `merkle`
 * (NULL: BIP 86). */
static void signers_key(gz_payout_t *p, const uint8_t internal[32], const uint8_t *merkle)
{
    memcpy(p->internal, internal, 32);
    p->has_merkle = merkle != NULL;
    if (merkle) memcpy(p->merkle, merkle, 32);
    taptweak(internal, merkle, p->tweak);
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

int gz_tree_payout_on_child(uint8_t out_kind, const gz_tree_node_t *child)
{
    uint32_t seq;
    if (!child || (out_kind != GZ_OUT_CHILD && out_kind != GZ_OUT_STATE)) return 0;
    seq = child->nsequence;
    /* BIP 68: bit 31 disables the lock; bit 22 makes it time-based (not fixed,
     * fail closed); else the low 16 bits are blocks. */
    if (!(seq & 0x80000000u) && ((seq & 0x00400000u) || (seq & 0xffffu) > 1u)) return 0;
    /* The leaf kickoff's output: one member under it only (exit.md 3.1, the
     * 1.1.0 blocker for K >= 2). */
    if (out_kind == GZ_OUT_STATE && child->count != 1) return 0;
    return 1;
}

int gz_payout_invariant_ok(uint64_t pays, uint64_t later_at_end)
{
    return pays >= later_at_end;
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
    /* The channel is the leaf transaction's own key (BIP 86 under D2); the
     * spare is that aggregate with its one CSV leaf. */
    signers_key(p, t->node[node].internal, kind == GZ_PAYOUT_SPARE ? t->node[node].lstock_merkle : NULL);
    p->first = t->node[node].first;
    p->count = 1;
    p->share = value - fee - anchor;
    p->fee = fee;
    p->anchor = anchor;
    return GZ_PAYOUT_OK;
}

/* The tree payout of node i's output o into child node j: its members, the
 * child's own key (BIP 86 under D2). */
static gz_payout_err_t tree_payout(gz_payouts_t *out, const gz_tree_t *t, uint32_t i, uint32_t o, uint32_t j)
{
    gz_payout_t *p = next(out);
    if (!p) return GZ_PAYOUT_ARGUMENT;
    p->kind = GZ_PAYOUT_TREE;
    spends(p, t, (int)i, o);
    signers_key(p, t->node[j].internal, NULL);
    return split(out, p, t->node[j].first, t->node[j].count, 0);
}

/* solo-2 (exit.md 3.1a; safety-rule.md 3a, the payouts row): the solo tree's
 * payouts, in gz_tree_payouts' order: the distribution, then by node and
 * output index a tree payout on every output into a node and a channel payout
 * on every channel output; nothing else (no kickoff or spare payout). Each
 * member's payout capacity is its channel output, exactly c. */
static gz_payout_err_t solo_payouts(const gz_tree_t *t, gz_payouts_t *out)
{
    uint32_t i, j, o, m;
    gz_payout_err_t e;
    gz_payout_t *p;
    uint64_t fee = gz_tree_fee(out->tree_feerate, 1), anchor = gz_tree_anchor(out->tree_feerate);
    for (m = 0; m < t->n_members; m++) {
        const gz_tree_node_t *n;
        if (t->leaf_state[m] >= t->n_nodes) return GZ_PAYOUT_ARGUMENT;
        n = &t->node[t->leaf_state[m]];
        o = t->chan_vout[m];
        if (n->kind != GZ_NODE_FIXED || o >= n->n_out || n->out_kind[o] != GZ_OUT_CHANNEL || m < n->first
            || m >= (uint32_t)n->first + n->count)
            return GZ_PAYOUT_ARGUMENT;
        out->capacity[m] = n->out_amount[o];
    }
    p = next(out);
    GZ_AX_LABEL(DISTRIBUTION);   /* spec/safety-rule.md 3b: the solo tree's distribution (S-A refuses to sign it) */
    p->kind = GZ_PAYOUT_DISTRIBUTION;
    spends(p, t, -1, 0);
    signers_key(p, t->funding_internal, NULL);
    if ((e = split(out, p, 0, t->n_members, 1)) != GZ_PAYOUT_OK) return e;
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        uint32_t off = n->first;
        if (n->kind != GZ_NODE_FIXED) return GZ_PAYOUT_ARGUMENT;
        for (o = 0; o < n->n_out; o++) {
            switch (n->out_kind[o]) {
            case GZ_OUT_CHILD:
                for (j = i + 1; j < t->n_nodes; j++)
                    if (t->node[j].parent == (int16_t)i && t->node[j].parent_vout == o) break;
                if (j == t->n_nodes || t->node[j].first != off) return GZ_PAYOUT_ARGUMENT;
                if (!gz_tree_payout_on_child(GZ_OUT_CHILD, &t->node[j])) return GZ_PAYOUT_ARGUMENT;
                if ((e = tree_payout(out, t, i, o, j)) != GZ_PAYOUT_OK) return e;
                off += t->node[j].count;
                break;
            case GZ_OUT_CHANNEL:
                /* the member whose channel this is, in member order */
                if (off >= t->n_members || t->leaf_state[off] != i || t->chan_vout[off] != o) return GZ_PAYOUT_ARGUMENT;
                if (fee == GZ_TREE_FEE_INVALID || n->out_amount[o] < fee + anchor
                    || n->out_amount[o] - fee - anchor < GZ_TREE_DUST_SAT)
                    return GZ_PAYOUT_DUST;
                if (!(p = next(out))) return GZ_PAYOUT_ARGUMENT;
                p->kind = GZ_PAYOUT_CHANNEL;
                spends(p, t, (int)i, o);
                signers_key(p, t->chan_internal[off], NULL);
                p->first = (uint16_t)off;
                p->count = 1;
                p->share = n->out_amount[o] - fee - anchor;
                p->fee = fee;
                p->anchor = anchor;
                off++;
                break;
            case GZ_OUT_ANCHOR:
                break;
            default:
                return GZ_PAYOUT_ARGUMENT;              /* a spare or stock: none in this tree */
            }
        }
        if (off != (uint32_t)n->first + n->count) return GZ_PAYOUT_ARGUMENT;
    }
    return GZ_PAYOUT_OK;
}

gz_payout_err_t gz_tree_payouts(const gz_tree_t *t, uint32_t E, uint64_t feerate, gz_payouts_t *out)
{
    GZ_AX_LABEL(PAYOUT);   /* spec/safety-rule.md 3b: AX family PAYOUT, created here */
    uint32_t i, j, o, m;
    gz_payout_err_t e;
    gz_payout_t *p;
    if (!t || !out) return GZ_PAYOUT_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (t->n_members < 1 || t->n_members > GZ_TREE_MAX_MEMBERS
        || t->n_nodes < (t->leaf_form == GZ_TREE_LEAF_FORM_SOLO ? 1 : 2) || t->n_nodes > GZ_TREE_MAX_NODES
        || E == 0 || E >= 500000000 || feerate == 0 || gz_tree_payout_reserve(feerate) == GZ_TREE_FEE_INVALID)
        return GZ_PAYOUT_ARGUMENT;
    /* A D2 tree only: no timeout leaf and nSequence 1 on every transaction. */
    for (i = 0; i < t->n_nodes; i++)
        if (t->node[i].has_merkle || t->node[i].cltv != 0 || t->node[i].nsequence != GZ_TREE_D2_NSEQUENCE)
            return GZ_PAYOUT_NOT_D2;
    out->n_members = t->n_members;
    out->end_height = E;
    out->tree_feerate = feerate;
    if (t->leaf_form == GZ_TREE_LEAF_FORM_SOLO) return solo_payouts(t, out);
    if (t->leaf_form != GZ_TREE_LEAF_FORM_PAIR) return GZ_PAYOUT_ARGUMENT;
    for (m = 0; m < t->n_members; m++) {
        const gz_tree_node_t *s = &t->node[t->leaf_state[m]];
        if (s->kind != GZ_NODE_LEAF_STATE || s->first != m || s->n_out != 3 || s->out_kind[0] != GZ_OUT_CHANNEL)
            return GZ_PAYOUT_ARGUMENT;
        out->capacity[m] = s->out_amount[0];
    }
    /* The distribution transaction, on the funding output. */
    GZ_AX_LABEL(DISTRIBUTION);   /* spec/safety-rule.md 3b and 3b.1: AX family DISTRIBUTION, created here */
    p = next(out);
    p->kind = GZ_PAYOUT_DISTRIBUTION;
    spends(p, t, -1, 0);
    signers_key(p, t->funding_internal, NULL);
    if ((e = split(out, p, 0, t->n_members, 1)) != GZ_PAYOUT_OK) return e;
    /* Every other shared output, by node and output index. */
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        for (o = 0; o < n->n_out; o++) {
            switch (n->out_kind[o]) {
            case GZ_OUT_CHILD:
            case GZ_OUT_STATE:      /* the leaf kickoff's output: the kickoff payout (B0-1) */
                for (j = i + 1; j < t->n_nodes; j++)
                    if (t->node[j].parent == (int16_t)i && t->node[j].parent_vout == o) break;
                if (j == t->n_nodes) return GZ_PAYOUT_ARGUMENT;
                /* classified by its child: none for a child that is not fixed */
                if (!gz_tree_payout_on_child(n->out_kind[o], &t->node[j])) break;
                if (!(p = next(out))) return GZ_PAYOUT_ARGUMENT;
                p->kind = GZ_PAYOUT_TREE;
                spends(p, t, (int)i, o);
                signers_key(p, t->node[j].internal, NULL);
                if ((e = split(out, p, t->node[j].first, t->node[j].count, 0)) != GZ_PAYOUT_OK) return e;
                break;
            case GZ_OUT_CHANNEL:
                if ((e = single(out, t, (int)i, o, GZ_PAYOUT_CHANNEL)) != GZ_PAYOUT_OK) return e;
                break;
            case GZ_OUT_LSTOCK:
                if ((e = single(out, t, (int)i, o, GZ_PAYOUT_SPARE)) != GZ_PAYOUT_OK) return e;
                break;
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

/* ------------------------------------------------- piece B4: the bytes */

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

size_t gz_payout_tx_len(const gz_payout_t *p)
{
    return p ? 64 + 43 * (size_t)p->count : 0;
}

gz_payout_err_t gz_payout_tx(const gz_payouts_t *ps, const gz_payout_t *p, const uint8_t (*scripts)[34], uint8_t *buf,
                             size_t cap, size_t *len, uint8_t txid[32], uint8_t sighash[32])
{
    size_t i = 0, need;
    uint32_t m;
    if (!ps || !p || !scripts || !buf || !len || !txid || !sighash || p->count == 0
        || p->count > GZ_PAYOUT_MAX_MEMBERS || (uint32_t)p->first + p->count > ps->n_members
        || ps->end_height == 0 || ps->end_height >= 500000000)
        return GZ_PAYOUT_ARGUMENT;
    need = gz_payout_tx_len(p);
    if (cap < need) return GZ_PAYOUT_BUFFER;
    for (m = p->first; m < (uint32_t)p->first + p->count; m++)
        if (scripts[m][0] != 0x51 || scripts[m][1] != 0x20) return GZ_PAYOUT_SCRIPT;
    tr_le32(buf, GZ_TREE_TX_VERSION); i = 4;                      /* version 3: TRUC */
    buf[i++] = 1;
    memcpy(buf + i, p->spent_txid, 32); i += 32;
    tr_le32(buf + i, p->spent_vout); i += 4;
    buf[i++] = 0;                                                  /* empty scriptSig */
    tr_le32(buf + i, p->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_PAYOUT_DIST_NSEQUENCE : GZ_TREE_D2_NSEQUENCE); i += 4;
    buf[i++] = (uint8_t)(p->count + 1);                            /* at most 231: one byte */
    for (m = p->first; m < (uint32_t)p->first + p->count; m++) {
        tr_le64(buf + i, gz_payout_amount(ps, p, m)); i += 8;
        buf[i++] = 34;
        memcpy(buf + i, scripts[m], 34); i += 34;
    }
    tr_le64(buf + i, p->anchor); i += 8;                           /* the P2A, last */
    buf[i++] = 4;
    memcpy(buf + i, P2A, 4); i += 4;
    tr_le32(buf + i, ps->end_height); i += 4;                      /* lock time E */
    *len = i;
    tr_sha256d(buf, i, txid);
    if (!gz_tx_sighash1(buf, i, p->spent_amount, p->spent_script, 34, sighash)) return GZ_PAYOUT_ARGUMENT;
    return GZ_PAYOUT_OK;
}

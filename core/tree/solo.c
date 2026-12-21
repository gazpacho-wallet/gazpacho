/* The solo tree's member checks (solo-2; tree.h, "the solo tree").
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. spec/terms.md 4.2b steps 1 to 5, spec/safety-rule.md
 * 3a (C1, C5, C8's tree-form, leaf-kind, amount, spare-record and payout
 * rows), spec/signing-round.md 13a (the prefix check), exit.md 3.1a.
 *
 *   gz_tree_solo_records       step 1 and the spare records: 54 = 1, no 52,
 *                              no 56, 32 = 144, 34 empty
 *   gz_tree_solo_cut           the import's prefix build cut at its leaf
 *                              pairs, every assertion of E1
 *   gz_tree_solo_prefix_check  the cut, then gz_tree_import_compare (today's
 *                              nSequence and outpoint patches, every byte)
 *   gz_tree_solo_tree_check    step 4 on the bytes, independently of both
 *                              builders
 *   gz_tree_solo_payout_check  step 5: the payouts and record 44
 *   gz_tree_solo_channel       channel.md CN-1a: a member's channel outpoint
 *                              and amount, from the held tree (solo-3)
 *
 * Until the switch (solo-6) no proposal reaches these: the member's check
 * refuses record 54. Pure like the rest of the core. */
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

gz_chk_t gz_tree_solo_records(const gz_tree_proposal_t *p)
{
    if (!p) return GZ_CHK_ARGUMENT;
    if (!p->has_leaf_form || p->leaf_form != GZ_TREE_LEAF_FORM_SOLO || p->has_spare_rule || p->has_slot_kinds)
        return GZ_CHK_C8_TREE_FORM;
    /* D-solospec-5: no spare, but the import's prefix build needs a delay for the leaf states it then drops */
    if (p->lstock_delay != GZ_TREE_LSTOCK_DEFAULT) return GZ_CHK_C8_LSTOCK_DELAY;
    if (p->n_lstock_hashes != 0) return GZ_CHK_C8_HASHES;
    return GZ_CHK_OK;
}

/* ------------------------------------------------- the prefix check's cut */

gz_chk_t gz_tree_solo_cut(const gz_tree_t *t, gz_tree_import_t *im, int32_t *at)
{
    int16_t map[GZ_TREE_MAX_NODES];
    uint8_t seen[GZ_TREE_MAX_MEMBERS];
    uint32_t i, kept = 0, dropped = 0;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || !im) return GZ_CHK_ARGUMENT;
    if (t->leaf_form != GZ_TREE_LEAF_FORM_SOLO || im->n_nodes > GZ_TREE_MAX_NODES || t->n_members > GZ_TREE_MAX_MEMBERS)
        return GZ_CHK_C1_IMPORT_DIFFERS;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < im->n_nodes; i++) {
        const uint8_t *ptx;
        uint8_t ptxid[32];
        gz_tx_info_t info;
        const uint8_t *op, *sc;
        size_t sl;
        uint64_t amount;
        uint32_t seq, m, vout;
        int32_t par = im->node[i].parent;
        int sp;
        *at = (int32_t)i;
        map[i] = -1;
        /* kept: a fixed kickoff, never a leaf */
        if (im->node[i].kind == GZ_NODE_FIXED && !im->node[i].is_ps_leaf) {
            map[i] = (int16_t)kept++;
            continue;
        }
        /* dropped: a two-signer node under an earlier one */
        if (im->node[i].n_signers != 2 || par < 0 || par >= (int32_t)i) return GZ_CHK_C1_IMPORT_DIFFERS;
        if (im->node[i].kind == GZ_NODE_LEAF_STATE) {
            /* a leaf state, under a dropped leaf kickoff */
            if (!im->node[i].is_ps_leaf || im->node[par].kind != GZ_NODE_LEAF_KICKOFF || map[par] >= 0)
                return GZ_CHK_C1_IMPORT_DIFFERS;
            continue;
        }
        if (im->node[i].kind != GZ_NODE_LEAF_KICKOFF || im->node[i].is_ps_leaf) return GZ_CHK_C1_IMPORT_DIFFERS;
        /* a leaf kickoff under a kept node, in a slot the solo tree pays a channel */
        sp = map[par];
        vout = im->node[i].parent_vout;
        if (sp < 0 || sp >= (int)t->n_nodes || vout >= t->node[sp].n_out || t->node[sp].out_kind[vout] != GZ_OUT_CHANNEL)
            return GZ_CHK_C1_IMPORT_DIFFERS;
        for (m = t->node[sp].first; m < (uint32_t)t->node[sp].first + t->node[sp].count; m++)
            if (t->leaf_state[m] == (uint16_t)sp && t->chan_vout[m] == vout) break;
        if (m == (uint32_t)t->node[sp].first + t->node[sp].count || seen[m]) return GZ_CHK_C1_IMPORT_DIFFERS;
        seen[m] = 1;
        /* it spends exactly that channel output: the same script and amount, as the import's parent pays it */
        if (!tr_eq(im->node[i].spent_script, t->node[sp].out_script[vout], 34)
            || im->node[i].spent_amount != t->node[sp].out_amount[vout])
            return GZ_CHK_C1_IMPORT_DIFFERS;
        ptx = im->node[par].tx;
        if (im->node[par].tx_len > GZ_TREE_MAX_TX || !gz_tx_parse(ptx, im->node[par].tx_len, &info)
            || !gz_tx_output(ptx, im->node[par].tx_len, &info, vout, &amount, &sc, &sl) || amount != im->node[i].spent_amount
            || sl != 34 || !tr_eq(sc, im->node[i].spent_script, 34))
            return GZ_CHK_C1_IMPORT_DIFFERS;
        /* and its outpoint is the import's own parent, unpatched, at that index */
        gz_tx_txid(ptx, im->node[par].tx_len, ptxid);
        if (im->node[i].tx_len > GZ_TREE_MAX_TX || !gz_tx_parse(im->node[i].tx, im->node[i].tx_len, &info)
            || info.n_in != 1 || !gz_tx_input(im->node[i].tx, im->node[i].tx_len, &info, 0, &op, &sl, &seq)
            || !tr_eq(op, ptxid, 32) || tr_rd_le32(op + 32) != vout)
            return GZ_CHK_C1_IMPORT_DIFFERS;
        dropped++;
    }
    *at = -1;
    if (kept != t->n_nodes || dropped != t->n_members) return GZ_CHK_C1_IMPORT_DIFFERS;
    /* keep the kept, in order, their parents renumbered */
    for (i = 0; i < im->n_nodes; i++) {
        int32_t par = im->node[i].parent;
        if (map[i] < 0) continue;
        if (par >= 0 && map[par] < 0) { *at = (int32_t)i; return GZ_CHK_C1_IMPORT_DIFFERS; }
        if ((uint32_t)map[i] != i) im->node[map[i]] = im->node[i];
        im->node[map[i]].parent = (int16_t)(par >= 0 ? map[par] : -1);
    }
    im->n_nodes = (uint16_t)kept;
    return GZ_CHK_OK;
}

gz_chk_t gz_tree_solo_prefix_check(const gz_tree_build_in_t *bi, const gz_tree_t *t, gz_tree_import_t *im, int32_t *at)
{
    gz_chk_t c;
    if (!bi || !t || !im) return GZ_CHK_ARGUMENT;
    if (bi->leaf_form != GZ_TREE_LEAF_FORM_SOLO || bi->profile != GZ_TREE_PROFILE_D2) return GZ_CHK_ARGUMENT;
    if ((c = gz_tree_solo_cut(t, im, at)) != GZ_CHK_OK) return c;
    return gz_tree_import_compare(bi, t, im, at);
}

/* ------------------------------------------------- step 4, on the bytes */

typedef struct {
    const gz_tree_t *t;
    const gz_tree_build_in_t *bi;
    const gz_tree_crypto_t *cr;
    uint32_t next;              /* the next node, in the split's depth-first order */
    int32_t *at;
    gz_chk_t err;
    uint8_t csv_leaf[32];       /* the spare's one leaf: a spare output is a leaf pair's, refused */
} sw_t;

static int sw_fail(sw_t *w, gz_chk_t c, int32_t at)
{
    w->err = c;
    *w->at = at;
    return 0;
}

/* BIP 86 of KeyAgg(host, members [first, first + count)), with `merkle`. */
static int sw_key(sw_t *w, uint32_t first, uint32_t count, const uint8_t *merkle, uint8_t script[34])
{
    uint8_t internal[32];
    script[0] = 0x51;
    script[1] = 0x20;
    return w->cr->agg_tweak(w->cr->ctx, w->bi->host_key, w->bi->member_keys + first, count, merkle, internal, script + 2);
}

/* The node of `count` members from `first` at `depth`, spending (txid, vout)
 * of `amount` under `script`: its bytes, its outputs, then its children. */
static int sw_node(sw_t *w, uint32_t first, uint32_t count, uint32_t depth, const uint8_t txid[32], uint32_t vout,
                   uint64_t amount)
{
    const gz_tree_t *t = w->t;
    const gz_tree_build_in_t *bi = w->bi;
    uint64_t rate = bi->tree_feerate, need[16], sum = 0, value, fee;
    uint32_t sizes[16], k, j, off = first, seq, idx;
    uint8_t own_txid[32], want[34], other[34];
    const gz_tree_node_t *n;
    gz_tx_info_t info;
    const uint8_t *op, *sc;
    size_t sl;
    if (w->next >= t->n_nodes) return sw_fail(w, GZ_CHK_C5_UNKNOWN_PATH, -1);
    idx = w->next++;
    n = &t->node[idx];
    k = tr_children(bi->levels, bi->n_levels, count, depth, sizes);
    if (k == 0) return sw_fail(w, GZ_CHK_C8_LEAF_KIND, (int32_t)idx);     /* a one-member node: a leaf pair */
    if (n->tx_len > GZ_TREE_MAX_TX || !gz_tx_parse(n->tx, n->tx_len, &info) || info.n_in != 1
        || info.version != GZ_TREE_TX_VERSION || info.locktime != 0
        || !gz_tx_input(n->tx, n->tx_len, &info, 0, &op, &sl, &seq) || sl != 0)
        return sw_fail(w, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)idx);
    if (!tr_eq(op, txid, 32) || tr_rd_le32(op + 32) != vout) return sw_fail(w, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)idx);
    if (seq != GZ_TREE_D2_NSEQUENCE) return sw_fail(w, GZ_CHK_C8_SCRIPT_PATH, (int32_t)idx);
    if (info.n_out != (size_t)k + 1) return sw_fail(w, GZ_CHK_C8_LEAF_KIND, (int32_t)idx);
    gz_tx_txid(n->tx, n->tx_len, own_txid);
    /* every output: a channel of exactly c with CN-2's key, or a node of exactly its R_S with its signers' key */
    for (j = 0; j < k; j++) {
        int chan = tr_level(bi->levels, bi->n_levels, depth + 1) == GZ_TERMS_LEAF_PS && sizes[j] == 1;
        if (!tr_requirement_solo(bi->levels, bi->n_levels, sizes[j], depth + 1, bi->capacity, rate, &need[j]))
            return sw_fail(w, GZ_CHK_C8_SOLO_AMOUNT, (int32_t)idx);
        if (!gz_tx_output(n->tx, n->tx_len, &info, j, &value, &sc, &sl)) return sw_fail(w, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)idx);
        if (!sw_key(w, off, sizes[j], NULL, want)) return sw_fail(w, GZ_CHK_CRYPTO, (int32_t)idx);
        if (sl != 34 || !tr_eq(sc, want, 34)) {
            /* a channel's position holding the spare's script, or any other path */
            if (chan && sl == 34 && sw_key(w, off, 1, w->csv_leaf, other) && tr_eq(sc, other, 34))
                return sw_fail(w, GZ_CHK_C8_LEAF_KIND, (int32_t)idx);
            return sw_fail(w, GZ_CHK_C8_SCRIPT_PATH, (int32_t)idx);
        }
        if (value != need[j]) return sw_fail(w, GZ_CHK_C8_SOLO_AMOUNT, (int32_t)idx);
        sum += value;
        off += sizes[j];
    }
    /* the P2A, 240, last; the input its outputs plus its fee */
    if (!gz_tx_output(n->tx, n->tx_len, &info, k, &value, &sc, &sl) || sl != 4 || !tr_eq(sc, P2A, 4)
        || value != GZ_TREE_ANCHOR_SAT)
        return sw_fail(w, GZ_CHK_C5_UNKNOWN_PATH, (int32_t)idx);
    fee = gz_tree_fee(rate, k);
    if (fee == GZ_TREE_FEE_INVALID || amount < GZ_TREE_ANCHOR_SAT || amount - GZ_TREE_ANCHOR_SAT < sum
        || amount - GZ_TREE_ANCHOR_SAT - sum != fee)
        return sw_fail(w, GZ_CHK_C8_SOLO_AMOUNT, (int32_t)idx);
    /* the children, depth first; a channel output is spent by no tree transaction */
    off = first;
    for (j = 0; j < k; j++) {
        int chan = tr_level(bi->levels, bi->n_levels, depth + 1) == GZ_TERMS_LEAF_PS && sizes[j] == 1;
        if (!chan && !sw_node(w, off, sizes[j], depth + 1, own_txid, j, need[j])) return 0;
        off += sizes[j];
    }
    return 1;
}

gz_chk_t gz_tree_solo_tree_check(const gz_tree_t *t, const gz_tree_build_in_t *bi, const gz_tree_crypto_t *cr, int32_t *at)
{
    sw_t w;
    uint64_t root;
    int32_t dummy;
    uint32_t i;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || !bi || !cr || !cr->agg_tweak || !bi->levels || !bi->host_key || !bi->member_keys || bi->n_levels < 1
        || bi->n_levels > GZ_TREE_MAX_LEVELS || bi->n_members < 2 || bi->n_members > GZ_TREE_MAX_MEMBERS
        || t->n_members != bi->n_members || t->n_nodes > GZ_TREE_MAX_NODES)
        return GZ_CHK_ARGUMENT;
    if (bi->leaf_form != GZ_TREE_LEAF_FORM_SOLO || bi->profile != GZ_TREE_PROFILE_D2) return GZ_CHK_C8_TREE_FORM;
    /* no node carries a timeout or any script path on what it spends */
    for (i = 0; i < t->n_nodes; i++)
        if (t->node[i].cltv != 0 || t->node[i].has_merkle) { *at = (int32_t)i; return GZ_CHK_C8_SCRIPT_PATH; }
    /* the funding, R_S(root) */
    if (!gz_tree_requirement_solo(bi->levels, bi->n_levels, bi->n_members, bi->capacity, bi->tree_feerate, &root)
        || root != bi->funding_amount)
        return GZ_CHK_C8_SOLO_AMOUNT;
    memset(&w, 0, sizeof w);
    w.t = t; w.bi = bi; w.cr = cr; w.at = at; w.err = GZ_CHK_OK;
    tr_timelock_leaf(GZ_TREE_LSTOCK_DEFAULT, 0xb2, bi->host_key, w.csv_leaf);
    if (!sw_node(&w, 0, bi->n_members, 0, bi->funding_txid, bi->funding_vout, bi->funding_amount)) return w.err;
    /* every node visited: any other is a leaf kickoff or leaf transaction */
    if (w.next != t->n_nodes) { *at = (int32_t)w.next; return GZ_CHK_C8_LEAF_KIND; }
    *at = -1;
    return GZ_CHK_OK;
}

/* ------------------------------------------------- step 5, the payouts */

gz_chk_t gz_tree_solo_payout_check(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34],
                                   const uint8_t *rec44, size_t rec44_len, uint8_t *buf, size_t cap, int32_t *at)
{
    uint32_t i, o, j, m, want = 1, chans = 0;
    uint64_t fee, amount, rest;
    size_t len, sl, k;
    uint8_t txid[32], sighash[32];
    const uint8_t *sc;
    gz_tx_info_t info;
    int32_t dummy;
    if (!at) at = &dummy;
    *at = -1;
    if (!t || !ps || !scripts || !buf || cap < GZ_PAYOUT_TX_MAX || t->leaf_form != GZ_TREE_LEAF_FORM_SOLO
        || ps->n_members != t->n_members || ps->n > GZ_PAYOUT_MAX)
        return GZ_CHK_ARGUMENT;
    /* exactly the distribution, one tree payout on every output into a node and one channel payout on every
     * channel output, in that order (exit.md 3.1a); none on anything else */
    if (ps->n < 1 || ps->p[0].kind != GZ_PAYOUT_DISTRIBUTION || ps->p[0].node != -1 || ps->p[0].first != 0
        || ps->p[0].count != t->n_members || ps->p[0].has_merkle || !tr_eq(ps->p[0].internal, t->funding_internal, 32))
        return GZ_CHK_C2_PAYOUT_PATH;
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        for (o = 0; o < n->n_out; o++) {
            uint8_t kind = n->out_kind[o] == GZ_OUT_CHILD ? GZ_PAYOUT_TREE
                         : n->out_kind[o] == GZ_OUT_CHANNEL ? GZ_PAYOUT_CHANNEL : 0;
            const gz_payout_t *p;
            if (n->out_kind[o] == GZ_OUT_ANCHOR) continue;
            *at = (int32_t)want;
            if (!kind) return GZ_CHK_C5_UNKNOWN_PATH;
            if (want >= ps->n) return GZ_CHK_C2_PAYOUT_PATH;
            p = &ps->p[want];
            if (p->kind != kind || p->node != (int16_t)i || p->vout != o || p->spent_amount != n->out_amount[o]
                || !tr_eq(p->spent_txid, n->txid, 32) || p->spent_vout != o
                || !tr_eq(p->spent_script, n->out_script[o], 34) || p->has_merkle)
                return GZ_CHK_C2_PAYOUT_PATH;
            /* the members under this output and their key (RS-5): a tree payout pays exactly the members of the
             * node spending (i, o), signed by that node's key; a channel payout pays the one member whose
             * channel this is, signed by the channel's key */
            if (kind == GZ_PAYOUT_TREE) {
                for (j = i + 1; j < t->n_nodes; j++)
                    if (t->node[j].parent == (int16_t)i && t->node[j].parent_vout == o) break;
                if (j == t->n_nodes || p->first != t->node[j].first || p->count != t->node[j].count
                    || !tr_eq(p->internal, t->node[j].internal, 32))
                    return GZ_CHK_C2_PAYOUT_PATH;
            } else if (p->count != 1 || p->first >= t->n_members || t->leaf_state[p->first] != i
                       || t->chan_vout[p->first] != o || !tr_eq(p->internal, t->chan_internal[p->first], 32)) {
                return GZ_CHK_C2_PAYOUT_PATH;
            }
            chans += kind == GZ_PAYOUT_CHANNEL;
            want++;
        }
    }
    *at = (int32_t)want;
    if (want != ps->n || chans != t->n_members) return want < ps->n ? GZ_CHK_C2_PAYOUT_DIFFERS : GZ_CHK_C2_PAYOUT_PATH;
    /* each payout's bytes: the members under it, each its own script, in order, then the 240-sat P2A; lock time
     * E; nSequence 1 (the distribution 0xFFFFFFFE); each member paid at least its capacity, the channel payout
     * exactly c less its fee and anchor, the distribution exactly its capacity plus the equal share; every satoshi
     * accounted for */
    for (j = 0; j < ps->n; j++) {
        const gz_payout_t *p = &ps->p[j];
        uint64_t out_sum = 0, caps = 0, share = 0, rem = 0;
        *at = (int32_t)j;
        /* the distribution's equal share (exit.md 3.1a; rev320a RM2): what the funding holds beyond the members'
         * capacities, its fee and its anchor, divided equally, the remainder to the first member */
        if (p->kind == GZ_PAYOUT_DISTRIBUTION) {
            fee = gz_tree_fee(ps->tree_feerate, p->count);
            for (m = 0; m < p->count; m++) caps += ps->capacity[m];       /* at most 256 x 2^51: no overflow */
            if (fee == GZ_TREE_FEE_INVALID || p->spent_amount < caps
                || p->spent_amount - caps < fee + GZ_TREE_ANCHOR_SAT)
                return GZ_CHK_C2_PAYOUT_DIFFERS;
            share = (p->spent_amount - caps - fee - GZ_TREE_ANCHOR_SAT) / p->count;
            rem = p->spent_amount - caps - fee - GZ_TREE_ANCHOR_SAT - share * p->count;
        }
        if (gz_payout_tx(ps, p, scripts, buf, cap, &len, txid, sighash) != GZ_PAYOUT_OK || !gz_tx_parse(buf, len, &info)
            || info.n_out != (size_t)p->count + 1 || info.locktime != ps->end_height)
            return GZ_CHK_C2_PAYOUT_DIFFERS;
        {
            const uint8_t *op;
            uint32_t seq;
            if (!gz_tx_input(buf, len, &info, 0, &op, &sl, &seq)
                || seq != (p->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_PAYOUT_DIST_NSEQUENCE : GZ_TREE_D2_NSEQUENCE))
                return GZ_CHK_C2_PAYOUT_DIFFERS;
        }
        for (k = 0; k <= p->count; k++) {
            if (!gz_tx_output(buf, len, &info, k, &amount, &sc, &sl)) return GZ_CHK_C2_PAYOUT_DIFFERS;
            if (k == p->count) {
                if (sl != 4 || !tr_eq(sc, P2A, 4) || amount != GZ_TREE_ANCHOR_SAT) return GZ_CHK_C2_HOST_OUTPUT;
            } else {
                m = p->first + (uint32_t)k;
                if (sl != 34 || !tr_eq(sc, scripts[m], 34)) return GZ_CHK_C2_HOST_OUTPUT;
                if (p->kind == GZ_PAYOUT_CHANNEL) {
                    uint64_t f1 = gz_tree_fee(ps->tree_feerate, 1);
                    if (f1 == GZ_TREE_FEE_INVALID || amount + f1 + GZ_TREE_ANCHOR_SAT != ps->capacity[m])
                        return GZ_CHK_C2_CAPACITY;
                } else if (amount < ps->capacity[m]) {
                    return GZ_CHK_C2_CAPACITY;
                } else if (p->kind == GZ_PAYOUT_DISTRIBUTION && amount != ps->capacity[m] + share + (k == 0 ? rem : 0)) {
                    return GZ_CHK_C2_PAYOUT_DIFFERS;
                }
            }
            /* no sum past the spent amount, so none wraps 2^64 back below it */
            if (amount > p->spent_amount - out_sum) return GZ_CHK_C2_PAYOUT_DIFFERS;
            out_sum += amount;
        }
        fee = gz_tree_fee(ps->tree_feerate, p->count);
        if (fee == GZ_TREE_FEE_INVALID || p->spent_amount < out_sum) return GZ_CHK_C2_PAYOUT_DIFFERS;
        rest = p->spent_amount - out_sum;
        /* the fee is the rate's for the size; a tree payout's also keeps the division's remainder */
        if (rest < fee || (p->kind != GZ_PAYOUT_TREE && rest != fee) || (p->kind == GZ_PAYOUT_TREE && rest - fee >= p->count))
            return GZ_CHK_C2_PAYOUT_DIFFERS;
        /* record 44: the distribution's lock time and outputs as the host sent them, equal to the rebuild */
        if (j == 0 && rec44) {
            uint8_t mine[GZ_PAYOUT_TX_MAX];
            size_t ml = gz_tree_record44(buf, len, mine, sizeof mine), at44 = 4;
            if (!ml || rec44_len < 4 || tr_rd_be32(rec44) != ps->end_height) return GZ_CHK_C2_PAYOUT_DIFFERS;
            /* each output a member's script at its place, or the P2A last; anything else pays someone else */
            for (k = 0; at44 < rec44_len; k++) {
                size_t l;
                if (rec44_len - at44 < 9) return GZ_CHK_C2_PAYOUT_DIFFERS;
                l = rec44[at44 + 8];
                if (rec44_len - at44 - 9 < l) return GZ_CHK_C2_PAYOUT_DIFFERS;
                if (k < t->n_members ? (l != 34 || !tr_eq(rec44 + at44 + 9, scripts[k], 34))
                                     : (k != t->n_members || l != 4 || !tr_eq(rec44 + at44 + 9, P2A, 4)))
                    return GZ_CHK_C2_HOST_OUTPUT;
                at44 += 9 + l;
            }
            if (ml != rec44_len || !tr_eq(mine, rec44, ml)) return GZ_CHK_C2_PAYOUT_DIFFERS;
        }
    }
    *at = -1;
    return GZ_CHK_OK;
}

/* ------------------------------------------- CN-1a (solo-3; channel.md 2a) */

int gz_tree_solo_channel(const gz_tree_t *t, uint32_t m, uint8_t txid[32], uint32_t *vout, uint64_t *amount)
{
    const gz_tree_node_t *n;
    uint32_t o;
    if (txid) memset(txid, 0, 32);
    if (vout) *vout = 0;
    if (amount) *amount = 0;
    if (!t || !txid || !vout || !amount || t->leaf_form != GZ_TREE_LEAF_FORM_SOLO || m >= t->n_members
        || t->leaf_state[m] >= t->n_nodes)
        return 0;
    n = &t->node[t->leaf_state[m]];
    o = t->chan_vout[m];
    /* the recorded slot is a channel output of a node m signs with the host (CN-2's two-signer key); unsigned,
     * so m below the node's first member is refused too */
    if (o >= n->n_out || n->out_kind[o] != GZ_OUT_CHANNEL || m - n->first >= n->count) return 0;
    memcpy(txid, n->txid, 32);
    *vout = o;
    *amount = n->out_amount[o];
    return 1;
}

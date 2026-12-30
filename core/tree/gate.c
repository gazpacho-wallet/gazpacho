/* The zero-balance gate (spec/safety-rule.md 12; spec/exit.md 1.2, 3.1 to
 * 3.3): the tree's profile from the member's own held bytes, and the
 * decision on a change to what the member is owed.
 *
 * Every tree a member can sign today is INTERIM (host-only timeouts below the
 * root, no payouts), and in an INTERIM tree the host alone can take every
 * output from E - 5 on. So nothing is credited to a member in any factory
 * unless its held tree is design 2, checked here on the bytes. A tree that is
 * neither is refused like an INTERIM one: the gate fails closed. */
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

static const uint8_t P2A_SCRIPT[4] = {0x51, 0x02, 0x4e, 0x73};

/* 1 if `script` is the P2TR output of x-only key `key`. */
static int is_p2tr(const uint8_t *script, size_t len, const uint8_t key[32])
{
    return len == 34 && script[0] == 0x51 && script[1] == 0x20 && tr_eq(script + 2, key, 32);
}

/* 1 if `script` is the P2TR output of host + the node's signers, tweaked
 * with the one-leaf tree `merkle` (NULL: BIP 86, key path only). */
static int signers_output(const gz_tree_profile_in_t *in, const uint8_t (*keys)[33], const gz_tree_node_t *n,
                          const uint8_t *merkle, const uint8_t *script, size_t len)
{
    uint8_t internal[32], key[32];
    if (!in->crypto->agg_tweak(in->crypto->ctx, in->participants[0].factory_key, keys + n->first, n->count, merkle,
                               internal, key))
        return 0;
    return is_p2tr(script, len, key);
}

/* INTERIM (exit.md 3.2): the output a node at place j of its path spends
 * carries the host-only leaf <h> CLTV DROP <host> CHECKSIG. h is a kickoff's
 * E - 5 (2j - 1) or a leaf transaction's E - 10 (j - 1); a height of 0 or
 * less is no leaf at all, and so not INTERIM. */
static int host_timeout_output(const gz_tree_profile_in_t *in, const uint8_t (*keys)[33], const gz_tree_node_t *n,
                               uint32_t j, const uint8_t *script, size_t len)
{
    int64_t h[2];
    uint8_t leaf[32];
    int k;
    h[0] = (int64_t)in->end_height - (int64_t)GZ_TREE_TIMEOUT_STEP * (2 * (int64_t)j - 1);
    h[1] = (int64_t)in->end_height - (int64_t)GZ_TREE_TIMEOUT_STEP * 2 * ((int64_t)j - 1);
    for (k = 0; k < 2; k++) {
        if (h[k] <= 0) continue;
        tr_timelock_leaf((uint32_t)h[k], 0xb1, in->participants[0].factory_key, leaf);
        if (signers_output(in, keys, n, leaf, script, len)) return 1;
    }
    return 0;
}

/* Design 2: every output of the tree no tree transaction spends is an anchor,
 * a key-path-only output of its node's signers (the channel), or, once on a
 * one-member node, the spare liquidity with its relative delay (exit.md 3.1:
 * the only path the host may use alone). */
static int design2_leaves(const gz_tree_profile_in_t *in, const uint8_t (*keys)[33], const uint16_t *spent)
{
    const gz_tree_t *t = in->t;
    gz_tx_info_t info;
    const uint8_t *script;
    size_t len, o;
    uint64_t amount;
    uint8_t spare[32];
    uint32_t i;
    int spare_seen;
    tr_timelock_leaf(in->lstock_csv ? in->lstock_csv : GZ_TREE_LSTOCK_DEFAULT, 0xb2, in->participants[0].factory_key,
                     spare);
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        spare_seen = 0;
        if (!gz_tx_parse(n->tx, n->tx_len, &info)) return 0;
        for (o = 0; o < info.n_out; o++) {
            if (spent[i] >> o & 1u) continue;
            if (!gz_tx_output(n->tx, n->tx_len, &info, o, &amount, &script, &len)) return 0;
            if (len == 4 && tr_eq(script, P2A_SCRIPT, 4)) {
                if (amount != GZ_TREE_ANCHOR_SAT) return 0;
                continue;
            }
            if (signers_output(in, keys, n, NULL, script, len)) continue;
            if (n->count == 1 && !spare_seen && signers_output(in, keys, n, spare, script, len)) {
                spare_seen = 1;
                continue;
            }
            return 0;
        }
    }
    return 1;
}

/* The solo tree (solo-2; terms.md 4.2b): every node has two or more members;
 * walking each node's outputs in order, an output a child node spends takes
 * that child's members (which must start where the walk is), any other is
 * the P2A (240 sat) or the channel of the next member, KeyAgg(host, m) with
 * no script; the walk ends exactly at the node's last member. So every
 * member has exactly one channel, in member order, and nothing else is paid:
 * no spare, no stock, no leaf pair. */
static int solo_leaves(const gz_tree_profile_in_t *in, const uint8_t (*keys)[33], const int16_t *parent,
                       const uint8_t *pvout)
{
    const gz_tree_t *t = in->t;
    gz_tx_info_t info;
    const uint8_t *script;
    size_t len, o;
    uint64_t amount;
    uint8_t internal[32], key[32];
    uint32_t i, j, off;
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        if (n->count < 2 || !gz_tx_parse(n->tx, n->tx_len, &info)) return 0;
        off = n->first;
        for (o = 0; o < info.n_out; o++) {
            for (j = i + 1; j < t->n_nodes && !(parent[j] == (int16_t)i && pvout[j] == o); j++) {}
            if (j < t->n_nodes) {
                if (t->node[j].first != off) return 0;
                off += t->node[j].count;
                continue;
            }
            if (!gz_tx_output(n->tx, n->tx_len, &info, o, &amount, &script, &len)) return 0;
            if (len == 4 && tr_eq(script, P2A_SCRIPT, 4)) {
                if (amount != GZ_TREE_ANCHOR_SAT) return 0;
                continue;
            }
            if (off >= (uint32_t)n->first + n->count
                || !in->crypto->agg_tweak(in->crypto->ctx, in->participants[0].factory_key, keys + off, 1, NULL,
                                          internal, key)
                || !is_p2tr(script, len, key))
                return 0;
            off++;
        }
        if (off != (uint32_t)n->first + n->count) return 0;
    }
    return 1;
}

int gz_tree_profile_form_agree(gz_tree_profile_t profile, uint8_t form)
{
    switch (profile) {
    case GZ_PROFILE_INTERIM: return form == GZ_TREE_FORM_INTERIM;
    case GZ_PROFILE_DESIGN2: return form == GZ_TREE_FORM_D2_RULE0 || form == GZ_TREE_FORM_D2_RULE1;
    case GZ_PROFILE_SOLO: return form == GZ_TREE_FORM_SOLO;
    case GZ_PROFILE_UNKNOWN: break;
    }
    return 0;
}

gz_tree_profile_t gz_tree_profile(const gz_tree_profile_in_t *in)
{
    int16_t parent[GZ_TREE_MAX_NODES];
    uint8_t pvout[GZ_TREE_MAX_NODES];
    int solo;
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    uint16_t depth[GZ_TREE_MAX_NODES];
    uint16_t spent[GZ_TREE_MAX_NODES];
    uint8_t txid[32];
    gz_tx_info_t info, pinfo;
    const uint8_t *op, *script;
    size_t sl, len;
    uint64_t amount;
    uint32_t i, j, m, seq, vout;
    int interim = 1, design2 = 1;
    const gz_tree_t *t;
    if (!in || !in->t || !in->participants || !in->funding_txid || !in->crypto || !in->crypto->agg_tweak)
        return GZ_PROFILE_UNKNOWN;
    t = in->t;
    if (t->n_nodes < 2 || t->n_nodes > GZ_TREE_MAX_NODES || t->n_members < 1 || t->n_members > GZ_TREE_MAX_MEMBERS
        || in->n_participants != (size_t)t->n_members + 1)
        return GZ_PROFILE_UNKNOWN;
    for (m = 0; m < t->n_members; m++) memcpy(keys[m], in->participants[1 + m].factory_key, 33);
    /* the loop never indexes past node[], depth[] or spent[] on its own; the
     * check above is what refuses a longer tree */
    for (i = 0; i < t->n_nodes && i < GZ_TREE_MAX_NODES; i++) {
        const gz_tree_node_t *n = &t->node[i];
        const gz_tree_node_t *p;
        spent[i] = 0;
        if (n->tx_len > GZ_TREE_MAX_TX || !gz_tx_parse(n->tx, n->tx_len, &info) || info.n_in != 1
            || info.n_out > GZ_TREE_MAX_OUTPUTS || info.version != GZ_TREE_TX_VERSION || info.locktime != 0)
            return GZ_PROFILE_UNKNOWN;
        if (!gz_tx_input(n->tx, n->tx_len, &info, 0, &op, &sl, &seq) || sl != 0) return GZ_PROFILE_UNKNOWN;
        gz_tx_txid(n->tx, n->tx_len, txid);
        if (!tr_eq(txid, n->txid, 32)) return GZ_PROFILE_UNKNOWN;
        if (n->count < 1 || n->first >= t->n_members || n->count > t->n_members - n->first) return GZ_PROFILE_UNKNOWN;
        if (seq != 1) design2 = 0;
        vout = tr_rd_le32(op + 32);
        if (i == 0) {
            /* The root spends the funding output, on its key path (C1). */
            if (!tr_eq(op, in->funding_txid, 32) || vout != in->funding_vout) return GZ_PROFILE_UNKNOWN;
            depth[0] = 0;
            parent[0] = -1;
            pvout[0] = 0;
            continue;
        }
        /* Every other node spends an output of an earlier node, found by the
         * txid its outpoint names (each checked against its bytes above). */
        for (j = 0; j < i && !tr_eq(op, t->node[j].txid, 32); j++) {}
        if (j == i) return GZ_PROFILE_UNKNOWN;
        p = &t->node[j];
        /* an output of the parent (so vout < its outputs, at most GZ_TREE_MAX_OUTPUTS), spent once */
        if (!gz_tx_parse(p->tx, p->tx_len, &pinfo) || !gz_tx_output(p->tx, p->tx_len, &pinfo, vout, &amount, &script, &len)
            || (spent[j] >> vout & 1u))
            return GZ_PROFILE_UNKNOWN;
        spent[j] = (uint16_t)(spent[j] | 1u << vout);
        depth[i] = (uint16_t)(depth[j] + 1u);
        parent[i] = (int16_t)j;
        pvout[i] = (uint8_t)vout;
        if (interim) interim = host_timeout_output(in, (const uint8_t(*)[33])keys, n, depth[i], script, len);
        if (design2) design2 = signers_output(in, (const uint8_t(*)[33])keys, n, NULL, script, len);
    }
    /* INTERIM holds no payout (safety-rule.md 12 value 1). */
    if (interim) return in->n_payouts == 0 ? GZ_PROFILE_INTERIM : GZ_PROFILE_UNKNOWN;
    if (!design2) return GZ_PROFILE_UNKNOWN;
    /* the leaf-pair tree's outputs, else the solo tree's: the two never both hold (a solo node has two or more
     * members, and its channels are one member's key, never the node's signers') */
    solo = 0;
    if (!design2_leaves(in, (const uint8_t(*)[33])keys, spent)) {
        if (!solo_leaves(in, (const uint8_t(*)[33])keys, parent, pvout)) return GZ_PROFILE_UNKNOWN;
        solo = 1;
    }
    if (in->n_payouts == 0 || !in->design2_payouts || in->design2_payouts(in->design2_ctx, t) != 1)
        return GZ_PROFILE_UNKNOWN;
    return solo ? GZ_PROFILE_SOLO : GZ_PROFILE_DESIGN2;
}

gz_zb_t gz_tree_zb_decide(gz_tree_profile_t profile, uint64_t owed_held, uint64_t owed_new)
{
    if (profile == GZ_PROFILE_DESIGN2) return GZ_ZB_OK;
    if (owed_held > 0) return GZ_ZB_GATE_FAILED;
    if (owed_new > 0) return GZ_ZB_REFUSED;
    return GZ_ZB_OK;
}

gz_zb_t gz_tree_zb_check(const gz_tree_profile_in_t *in, uint64_t owed_held, uint64_t owed_new,
                         gz_tree_profile_t *profile)
{
    gz_tree_profile_t p = gz_tree_profile(in);
    if (profile) *profile = p;
    return gz_tree_zb_decide(p, owed_held, owed_new);
}

/* ---- C4: a design-2 held set, rebuilt and compared (DESIGN-2-BUILD.md 4.1) ---- */

static int held_equal(const gz_tree_held_d2_t *h, size_t i, const uint8_t *tx, size_t len)
{
    return i < h->n_held && h->held_tx[i] && h->held_len[i] == len && tr_eq(h->held_tx[i], tx, len);
}

int gz_tree_held_d2_check(const gz_tree_held_d2_t *h)
{
    gz_tx_info_t info;
    const uint8_t *script;
    size_t sl, len, i;
    uint64_t amount;
    uint8_t txid[32], sighash[32];
    gz_tree_t *t;
    gz_payouts_t *ps;
    if (!h || !h->bi || !h->crypto || !h->own_script || !h->held_tx || !h->held_len || !h->t || !h->ps
        || !h->scripts || !h->buf || h->cap < GZ_PAYOUT_TX_MAX || h->bi->profile != GZ_TREE_PROFILE_D2)
        return 0;
    t = h->t;
    ps = h->ps;
    /* the tree, as the rules build it, and as held */
    if (gz_tree_build(h->bi, h->crypto, t) != GZ_TREE_B_OK) return 0;
    if (gz_tree_d2_tree_check(t, h->bi, h->crypto, NULL) != GZ_CHK_OK) return 0;
    if (h->own >= t->n_members) return 0;
    for (i = 0; i < t->n_nodes; i++)
        if (!held_equal(h, i, t->node[i].tx, t->node[i].tx_len)) return 0;
    /* the payouts, as many as held */
    if (gz_tree_payouts(t, h->end_height, h->bi->tree_feerate, ps) != GZ_PAYOUT_OK) return 0;
    if (h->n_held != (size_t)t->n_nodes + ps->n || ps->n < 1 || ps->p[0].kind != GZ_PAYOUT_DISTRIBUTION) return 0;
    /* the payout scripts, from the held distribution's outputs (one per member, the P2A last) */
    {
        const uint8_t *d = h->held_tx[t->n_nodes];
        size_t dl = h->held_len[t->n_nodes];
        if (!d || !gz_tx_parse(d, dl, &info) || info.n_out != (size_t)t->n_members + 1) return 0;
        for (i = 0; i < t->n_members; i++) {
            if (!gz_tx_output(d, dl, &info, i, &amount, &script, &sl) || sl != 34) return 0;
            memcpy(h->scripts[i], script, 34);
        }
    }
    if (gz_tree_d2_scripts((const uint8_t(*)[34])h->scripts, t->n_members, t->n_members, h->own, h->own_script, NULL)
        != GZ_CHK_OK)
        return 0;
    for (i = 0; i < ps->n; i++) {
        if (gz_payout_tx(ps, &ps->p[i], (const uint8_t(*)[34])h->scripts, h->buf, h->cap, &len, txid, sighash)
            != GZ_PAYOUT_OK)
            return 0;
        if (!held_equal(h, (size_t)t->n_nodes + i, h->buf, len)) return 0;
    }
    return gz_tree_d2_payout_check(t, ps, (const uint8_t(*)[34])h->scripts, h->own, h->buf, h->cap, NULL) == GZ_CHK_OK;
}

int gz_tree_held_d2_payouts(void *ctx, const gz_tree_t *t)
{
    const gz_tree_held_d2_t *h = ctx;
    size_t i;
    if (!h || !t || !h->held_tx || !h->held_len || t->n_nodes > h->n_held) return 0;
    for (i = 0; i < t->n_nodes; i++)
        if (!held_equal(h, i, t->node[i].tx, t->node[i].tx_len)) return 0;
    return gz_tree_held_d2_check(h);
}

/* ---- P4: the zero-balance gate on a solo tree's held set (safety-rule.md 3a): not built yet ---- */

int gz_tree_held_solo_check(const gz_tree_held_d2_t *h, gz_zb_reason_t *why)
{
    (void)h;
    if (why) {
        why->why = GZ_ZBW_REBUILD;
        why->what = GZ_ZB_ITEM_NONE;
        why->item = -1;
    }
    return 0;
}

int gz_tree_held_solo_payouts(void *ctx, const gz_tree_t *t)
{
    (void)ctx;
    (void)t;
    return 0;
}

int gz_tree_solo_path_signed(const gz_tree_solo_signed_t *g, gz_zb_reason_t *why)
{
    (void)g;
    if (why) {
        why->why = GZ_ZBW_PATH;
        why->what = GZ_ZB_ITEM_NONE;
        why->item = -1;
    }
    return 0;
}

gz_zb_t gz_tree_zb_decide_solo(gz_tree_profile_t profile, int solo_signed_live, uint64_t owed_held, uint64_t owed_new)
{
    (void)solo_signed_live;
    return gz_tree_zb_decide(profile, owed_held, owed_new);
}

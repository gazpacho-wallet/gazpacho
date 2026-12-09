/* Design 2 in the signing test world (DESIGN-2-BUILD.md 4.1 piece G1;
 * signing-round.md 5): the creation round signs the tree and, in the same
 * tier, every payout, each with one nonce and one partial signature per
 * signer. Every party builds its definition from the proposal by the rules
 * (gz_tree_build with profile D2, gz_tree_payouts, gz_payout_tx): the tree's
 * nodes as items 0 .. n_nodes - 1, then the payouts in gz_tree_payouts'
 * order, each signed by the host and the members under the output it spends.
 * The scripts come from the proposal's record 64, so a member signs what
 * reached it on the wire. Tests switch parts off through D2W. */
#ifndef GZ_TEST_SIGNING_D2WORLD_H
#define GZ_TEST_SIGNING_D2WORLD_H

#include "harness.h"
#include "gazpacho/tree_import.h"

typedef struct {
    gz_tree_crypto_t cr;
    gz_tree_t tree;
    gz_payouts_t pay;
    uint8_t keys[GZ_SIGN_MAX_PARTICIPANTS][33];
    uint8_t buf[GZ_PAYOUT_TX_MAX];
    int extra;              /* the host's definition asks member 1 for one more payout of its channel output */
    int extra_members;      /* ... and every member's definition too: the member's own rebuild switched off */
    int no_payouts;         /* every definition leaves the payouts out (the INTERIM items) */
    uint32_t host_builds, member_builds;
} d2w_t;
static d2w_t *D2W;

/* T1's levels: [3], D the deepest leaf (terms.md T7 at its smallest). */
static const uint8_t D2W_L3[1] = {3};
static uint8_t d2w_depth(uint32_t members)
{
    uint8_t depths[GZ_TREE_MAX_MEMBERS], D = 0;
    if (!gz_tree_split(D2W_L3, 1, members, depths)) return 0;
    for (uint32_t k = 0; k < members; k++) if (depths[k] > D) D = depths[k];
    return D;
}

/* Member m's payout script (m from 0): OP_1 0x20 <32 bytes>, distinct per member. */
static void d2w_script(uint32_t m, uint8_t out[34])
{
    uint8_t b[4] = {(uint8_t)(m >> 24), (uint8_t)(m >> 16), (uint8_t)(m >> 8), (uint8_t)m};
    out[0] = 0x51; out[1] = 0x20;
    sha256_tagged("test/payout", b, 4, out + 2);
}

/* The D2 tree and payouts of proposal p, into D2W. 0 if the rules give none. */
static int d2w_tree(const gz_tree_proposal_t *p)
{
    gz_tree_build_in_t bi;
    uint32_t n = (uint32_t)p->n_participants - 1;
    if (p->n_participants < 2 || p->n_participants > GZ_SIGN_MAX_PARTICIPANTS) return 0;
    for (uint32_t i = 0; i < n; i++) memcpy(D2W->keys[i], p->participants[i + 1].factory_key, 33);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = D2W_L3; bi.n_levels = 1; bi.fixed_levels = d2w_depth(n); bi.n_members = n;
    bi.host_key = p->participants[0].factory_key; bi.member_keys = (const uint8_t (*)[33])D2W->keys;
    bi.end_height = p->end_height; bi.tree_feerate = p->tree_feerate; bi.lstock_csv = p->lstock_delay;
    memcpy(bi.funding_txid, p->funding_txid, 32);
    bi.funding_vout = p->funding_vout; bi.funding_amount = p->funding_amount;
    memcpy(bi.funding_script, p->funding_script, 34);
    if (gz_tree_build(&bi, &D2W->cr, &D2W->tree) != GZ_TREE_B_OK) return 0;
    return gz_tree_payouts(&D2W->tree, p->end_height, p->tree_feerate, &D2W->pay) == GZ_PAYOUT_OK;
}

/* Item i of the definition: payout j of D2W, with the proposal's scripts. */
static int d2w_payout_item(const gz_payout_t *py, const uint8_t (*scripts)[34], gz_sign_item_t *it)
{
    size_t len;
    uint8_t txid[32], sh[32];
    if (1u + py->count > GZ_SIGN_MAX_SIGNERS ||
        gz_payout_tx(&D2W->pay, py, scripts, it->tx, GZ_SIGN_MAX_TX, &len, txid, sh) != GZ_PAYOUT_OK) return 0;
    it->tier = 0;
    it->mode = GZ_SIGN_MODE_KEYPATH;
    it->has_merkle_root = py->has_merkle;
    if (py->has_merkle) memcpy(it->merkle_root, py->merkle, 32);
    it->n_signers = (uint8_t)(1u + py->count);
    it->signers[0] = 0;
    for (uint16_t k = 0; k < py->count; k++) it->signers[1 + k] = (uint8_t)(1u + py->first + k);
    it->spent_amount = py->spent_amount;
    memcpy(it->spent_script, py->spent_script, 34);
    it->tx_len = (uint16_t)len;
    return 1;
}

/* Member 1's channel payout, paying another script: the "one more" a host might ask for. */
static int d2w_extra_item(const uint8_t (*scripts)[34], gz_sign_item_t *it)
{
    for (uint16_t j = 0; j < D2W->pay.n; j++)
        if (D2W->pay.p[j].kind == GZ_PAYOUT_CHANNEL && D2W->pay.p[j].first == 0) {
            if (!d2w_payout_item(&D2W->pay.p[j], scripts, it)) return 0;
            it->tx[4 + 1 + 41 + 1 + 8 + 1 + 2] ^= 1;   /* version, input count, input, output count, amount, length, OP_1 0x20 */
            return 1;
        }
    return 0;
}

/* The builder of every party (w_builder_t.build_hook). */
static uint16_t d2w_build(w_builder_t *b, const gz_sign_build_in_t *in, gz_sign_def_t *d)
{
    const gz_tree_proposal_t *p = &in->msg->p;
    uint32_t n = (uint32_t)p->n_participants - 1;
    /* the host: its own build at begin and its read-back of its proposal (scope set) */
    int host = in->own_contribution_key && memcmp(in->own_contribution_key, p->participants[0].contribution_key, 33) == 0;
    (void)b;
    if (host) D2W->host_builds++; else D2W->member_builds++;
    if (!p->payout_scripts || p->n_payout_scripts != n || !d2w_tree(p)) return 9;
    memset(d, 0, sizeof *d);
    w_chain(d->chain); w_outer(d->outer_digest);
    memcpy(d->host_key, w_keys(0)->c, 33);
    d->n_participants = (uint8_t)p->n_participants;
    for (size_t i = 0; i < p->n_participants; i++) d->participants[i] = p->participants[i];
    d->n_tiers = 1;
    const gz_tree_t *t = &D2W->tree;
    size_t total = t->n_nodes + (D2W->no_payouts ? 0u : D2W->pay.n) + ((D2W->extra && host) || D2W->extra_members ? 1u : 0u);
    if (total > GZ_SIGN_MAX_ITEMS) return 9;
    for (uint16_t i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        gz_sign_item_t *it = &d->items[i];
        if (1u + nd->count > GZ_SIGN_MAX_SIGNERS || nd->tx_len > GZ_SIGN_MAX_TX) return 9;
        it->tier = 0; it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = nd->has_merkle ? 1 : 0;
        if (nd->has_merkle) memcpy(it->merkle_root, nd->merkle, 32);
        it->n_signers = (uint8_t)(1u + nd->count);
        it->signers[0] = 0;
        for (uint16_t k = 0; k < nd->count; k++) it->signers[1 + k] = (uint8_t)(1u + nd->first + k);
        it->spent_amount = nd->spent_amount;
        memcpy(it->spent_script, nd->spent_script, 34);
        it->tx_len = nd->tx_len;
        memcpy(it->tx, nd->tx, nd->tx_len);
    }
    d->n_items = t->n_nodes;
    for (uint16_t j = 0; !D2W->no_payouts && j < D2W->pay.n; j++)
        if (!d2w_payout_item(&D2W->pay.p[j], p->payout_scripts, &d->items[d->n_items++])) return 9;
    if ((D2W->extra && host) || D2W->extra_members)
        if (!d2w_extra_item(p->payout_scripts, &d->items[d->n_items++])) return 9;
    return 0;
}

/* The host's begin (w_builder_t.begin_hook): the funding amount T1 needs for a
 * 100,000-sat channel and P(R) (terms.md 4.4), then the tier, record 64 and record 44. */
static int d2w_begin(w_builder_t *b, w_begin_t *wb, int phase)
{
    gz_tree_proposal_t *q = &wb->p;
    uint32_t n = (uint32_t)q->n_participants - 1;
    size_t len;
    uint8_t txid[32], sh[32];
    (void)b;
    if (q->n_participants < 2 || q->n_participants > GZ_SIGN_MAX_PARTICIPANTS) return 0;
    if (phase == 0) {
        q->tree_feerate = 100;
        return gz_tree_requirement(D2W_L3, 1, n, 100000 + gz_tree_payout_reserve(100), 100, &q->funding_amount);
    }
    for (uint32_t m = 0; m < n; m++) d2w_script(m, wb->scripts[m]);
    q->payout_scripts = (const uint8_t (*)[34])wb->scripts; q->n_payout_scripts = n;
    q->fixed_levels = d2w_depth(n);
    if (!d2w_tree(q)) return 0;
    q->n_tiers = 1;
    q->tier_sizes[0] = D2W->tree.n_nodes + (D2W->no_payouts ? 0u : D2W->pay.n) + (D2W->extra || D2W->extra_members ? 1u : 0u);
    /* record 44: the distribution transaction's lock time and outputs */
    if (gz_payout_tx(&D2W->pay, &D2W->pay.p[0], q->payout_scripts, D2W->buf, sizeof D2W->buf, &len, txid, sh) != GZ_PAYOUT_OK) return 0;
    q->distribution_len = gz_tree_record44(D2W->buf, len, wb->dist, sizeof wb->dist);
    q->distribution = wb->dist; q->has_distribution = q->distribution_len != 0;
    return q->has_distribution;
}

/* A harness of `members` members whose parties build design-2 definitions. */
static void d2w_init(harness_t *h, uint32_t members)
{
    if (!D2W) { D2W = calloc(1, sizeof *D2W); if (!D2W) abort(); }
    gz_tree_crypto_t cr;
    gz_tree_secp_crypto(w_ctx(), &cr);
    memset(D2W, 0, sizeof *D2W);
    D2W->cr = cr;
    h_init(h, members);
    h->builder.build_hook = d2w_build;
    h->builder.begin_hook = d2w_begin;
}

#endif

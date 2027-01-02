/* The exit engine, tree half. See gazpacho/exit_engine.h and spec/exit.md 6.8. */
#include "gazpacho/autospend.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/feecap.h"
#include <stddef.h>
#include <string.h>

#define CLEAR(p) memset((p), 0, sizeof *(p))

/* Record fields (exit.md 6.8; every required type even). */
enum { F_SCOPE = 0 };
enum { PL_ROLE = 2, PL_FUND = 4, PL_E = 6, PL_MEMBER = 8, PL_CONSTS = 10, PL_NODES = 12, PL_STEPS = 14, PL_OWED = 16,
       PL_PROFILE = 18, PL_CHAN = 20, PL_SOLO = 22 };
enum { SR_WHY = 2, SR_TIP = 4, SR_RATE = 8 };
enum { RL_RATE = 2, RL_OUTPOINTS = 4 };
enum { SP_INDEX = 2, SP_TXID = 4, SP_STATE = 6, SP_HEIGHT = 8, SP_KIND = 10, SP_SPENT = 12 };
enum { SW_TXID = 2, SW_TX = 4, SW_TIP = 6 };
enum { SD_TXID = 2, SD_HOW = 4, SD_TIP = 6, SD_FEE = 8 };
enum { EN_HOW = 2, EN_HEIGHT = 4, EN_OUTPUTS = 6 };
enum { SE_OUTPOINT = 2, SE_SPENDER = 4, SE_CLASS = 6, SE_HEIGHT = 8 };
enum { XS_WHAT = 2, XS_TXID = 4, XS_AMOUNT = 6, XS_FEE = 8, XS_CAP = 10, XS_VERDICT = 12, XS_AT_RISK = 14, XS_TIP = 16,
       XS_CARRIES = 18, XS_CHILD = 21, XS_REFUSED = 23 };

/* What a fact is about. */
enum { K_IN = 1, K_CHAN, K_SPARE, K_ANCHOR, K_TX, K_PTX };   /* K_PTX: a held payout's own txid (solo) */

static const uint8_t P2A[4] = { 0x51, 0x02, 0x4e, 0x73 };

/* The payout procedure (design 2; pieces W1, W2), at the end of this file. */
static gz_status_t decide_payouts(gz_xe_t *x, gz_action_list_t *out);
static gz_status_t decide_planned_member(gz_xe_t *x, gz_action_list_t *out);
static int held_fits(const gz_xe_t *x, const gz_xe_held_t *h);
static int held_decode(const uint8_t *bytes, size_t len, int solo_ok, gz_xe_held_t *out);
static int held_fits_plan(const gz_xe_t *x, const gz_xe_plan_t *p, const gz_xe_held_t *h);
static int own_payout(const gz_xe_t *x, int kind, size_t node, const uint8_t spender[32]);
static gz_status_t send_pay(gz_xe_t *x, size_t j, const uint8_t *child, size_t child_len, gz_action_list_t *out);
/* The solo tree's end-date walk (exit.md 6.4a; solo-4 part 2a), after it. */
static gz_status_t decide_solo(gz_xe_t *x, gz_action_list_t *out);
static int solo_ready(gz_xe_t *x);
static gz_status_t solo_load_spend(gz_xe_t *x, gz_bytes_t s, uint8_t verdict, const uint8_t txid[32]);
static gz_status_t solo_load_hold(gz_xe_t *x, gz_bytes_t s);

/* ---- transactions --------------------------------------------------------- */

static int varint(const uint8_t *p, size_t len, size_t *at, uint64_t *v)
{
    if (*at >= len) return 0;
    uint8_t b = p[(*at)++];
    size_t n = b < 0xfd ? 0 : b == 0xfd ? 2 : b == 0xfe ? 4 : 8;
    if (n == 0) { *v = b; return 1; }
    if (n > len - *at) return 0;
    *v = 0;
    for (size_t i = 0; i < n; i++) *v |= (uint64_t)p[*at + i] << (8 * i);
    *at += n;
    return 1;
}

static int skip(size_t len, size_t *at, uint64_t n)
{
    if (n > len - *at) return 0;
    *at += (size_t)n;
    return 1;
}

int gz_xe_strip_witness(const uint8_t *tx, size_t len, uint8_t *out, size_t cap, size_t *out_len, int *had_witness)
{
    size_t at = 6, body;
    uint64_t n_in, n_out, v, items;
    gz_tx_info_t info;
    if (!tx || !out || !out_len || !had_witness || len < 10) return 0;
    if (tx[4] != 0 || tx[5] != 1) {
        if (len > cap || !gz_tx_parse(tx, len, &info)) return 0;
        memcpy(out, tx, len);
        *out_len = len;
        *had_witness = 0;
        return 1;
    }
    if (!varint(tx, len, &at, &n_in) || n_in == 0 || n_in > 100000) return 0;
    for (uint64_t i = 0; i < n_in; i++)
        if (!skip(len, &at, 36) || !varint(tx, len, &at, &v) || !skip(len, &at, v) || !skip(len, &at, 4)) return 0;
    if (!varint(tx, len, &at, &n_out) || n_out > 100000) return 0;
    for (uint64_t i = 0; i < n_out; i++)
        if (!skip(len, &at, 8) || !varint(tx, len, &at, &v) || !skip(len, &at, v)) return 0;
    body = at;
    for (uint64_t i = 0; i < n_in; i++) {
        if (!varint(tx, len, &at, &items)) return 0;
        for (uint64_t k = 0; k < items; k++)
            if (!varint(tx, len, &at, &v) || !skip(len, &at, v)) return 0;
    }
    if (len - at != 4 || body - 6 + 8 > cap) return 0;
    memcpy(out, tx, 4);
    memcpy(out + 4, tx + 6, body - 6);
    memcpy(out + 4 + (body - 6), tx + len - 4, 4);
    *out_len = body - 6 + 8;
    *had_witness = 1;
    return gz_tx_parse(out, *out_len, &info);
}

void gz_xe_anchor_child(const uint8_t txid[32], uint32_t vout, uint8_t out[GZ_XE_CHILD_LEN])
{
    GZ_AX_LABEL(ANCHOR_CHILD);   /* spec/safety-rule.md 3b: AX family ANCHOR_CHILD, prebuilt here, no signature */
    size_t at = 0;
    out[at++] = 3; out[at++] = 0; out[at++] = 0; out[at++] = 0;          /* version 3 */
    out[at++] = 1;
    memcpy(out + at, txid, 32); at += 32;
    for (int i = 0; i < 4; i++) out[at++] = (uint8_t)(vout >> (8 * i));
    out[at++] = 0;                                                       /* empty scriptSig */
    out[at++] = 0xfd; out[at++] = 0xff; out[at++] = 0xff; out[at++] = 0xff;
    out[at++] = 1;
    memset(out + at, 0, 8); at += 8;                                     /* 0 sat */
    out[at++] = 5;
    out[at++] = 0x6a; out[at++] = 0x03; out[at++] = 0; out[at++] = 0; out[at++] = 0;
    memset(out + at, 0, 4);                                              /* lock time 0 */
}

static void op_bytes(const gz_outpoint_t *o, uint8_t b[36])
{
    memcpy(b, o->txid, 32);
    for (int i = 0; i < 4; i++) b[32 + i] = (uint8_t)(o->vout >> (8 * i));
}

static int same_op(const gz_outpoint_t *a, const gz_outpoint_t *b)
{
    return a->vout == b->vout && memcmp(a->txid, b->txid, 32) == 0;
}

/* An unsigned tree transaction: version 3, one input spending `in`, the txid
 * `txid`, `n_out` outputs of which the last is a 240-sat P2A. */
static int check_unsigned(const uint8_t *tx, size_t len, const gz_outpoint_t *in, const uint8_t txid[32], uint8_t n_out)
{
    gz_tx_info_t info;
    const uint8_t *op, *script;
    size_t sl;
    uint32_t seq;
    uint64_t amount;
    uint8_t want[36], got[32];
    if (!gz_tx_parse(tx, len, &info) || info.version != GZ_TREE_TX_VERSION || info.n_in != 1) return 0;
    if (info.n_out != n_out || n_out < 2) return 0;
    if (!gz_tx_input(tx, len, &info, 0, &op, &sl, &seq) || sl != 0) return 0;
    op_bytes(in, want);
    if (memcmp(op, want, 36) != 0) return 0;
    if (!gz_tx_output(tx, len, &info, info.n_out - 1, &amount, &script, &sl)) return 0;
    if (amount != GZ_TREE_ANCHOR_SAT || sl != 4 || memcmp(script, P2A, 4) != 0) return 0;
    gz_tx_txid(tx, len, got);
    return memcmp(got, txid, 32) == 0;
}

static void input_of(const gz_xe_plan_t *p, size_t i, gz_outpoint_t *o)
{
    const gz_xe_node_t *n = &p->node[i];
    if (n->parent == GZ_XE_FUNDING) { *o = p->funding; return; }
    memcpy(o->txid, p->node[n->parent].txid, 32);
    o->vout = n->parent_vout;
}

/* A solo plan: a member's, every node a fixed one, and the channel output named (not the anchor), worth the last
 * node's chan_amount in the signed bytes the txid covers. `bare` is the last step without its witness. */
static int solo_plan_ok(const gz_xe_plan_t *p, const uint8_t *bare, size_t bl)
{
    const gz_xe_node_t *L = &p->node[p->n_nodes - 1u];
    gz_tx_info_t info;
    const uint8_t *script;
    size_t sl;
    uint64_t v;
    if (p->host || p->solo != 1 || p->chan_vout + 1u >= L->n_out) return 0;
    for (size_t i = 0; i < p->n_nodes; i++)
        if (p->node[i].kind != GZ_NODE_FIXED || p->node[i].cltv != 0) return 0;
    return gz_tx_parse(bare, bl, &info) && gz_tx_output(bare, bl, &info, p->chan_vout, &v, &script, &sl) && sl == 34
           && v != 0 && v == L->chan_amount;
}

/* The structure of a plan, and every step's signed bytes against it. */
static int plan_check(const gz_xe_plan_t *p)
{
    uint8_t bare[GZ_XE_MAX_SIGNED];
    gz_outpoint_t in;
    size_t bl = 0;
    int wit;
    if (p->n_nodes == 0 || p->n_nodes > GZ_XE_MAX_NODES || p->n_steps == 0 || p->n_steps > GZ_XE_MAX_STEPS) return 0;
    if (p->c.B == 0) return 0;
    for (size_t i = 0; i < p->n_nodes; i++) {
        const gz_xe_node_t *n = &p->node[i];
        if (n->kind < GZ_NODE_FIXED || n->kind > GZ_NODE_LEAF_STATE) return 0;
        if (n->n_out < 2 || n->n_out > GZ_TREE_MAX_OUTPUTS) return 0;
        if (i == 0) { if (n->parent != GZ_XE_FUNDING) return 0; continue; }
        if (n->parent >= i) return 0;                       /* parents first: no cycle */
        if (n->parent_vout + 1u >= p->node[n->parent].n_out) return 0;   /* never the anchor */
        if (n->kind == GZ_NODE_LEAF_STATE && n->n_out < 3) return 0;
    }
    for (size_t k = 0; k < p->n_steps; k++) {
        const gz_xe_step_t *s = &p->step[k];
        if (s->node >= p->n_nodes || s->len > GZ_XE_MAX_SIGNED) return 0;
        if (k > 0 && p->node[s->node].parent != p->step[k - 1].node) return 0;   /* a path, root first */
        if (k == 0 && s->node != 0) return 0;
        if (!gz_xe_strip_witness(s->tx, s->len, bare, sizeof bare, &bl, &wit) || !wit) return 0;
        input_of(p, s->node, &in);
        if (!check_unsigned(bare, bl, &in, p->node[s->node].txid, p->node[s->node].n_out)) return 0;
    }
    if (!p->host && p->n_steps != p->n_nodes) return 0;
    if (p->host && p->n_steps != 1) return 0;
    if (p->solo && !solo_plan_ok(p, bare, bl)) return 0;       /* `bare`: the last step's */
    return 1;
}

static void derive_children(gz_xe_plan_t *p)
{
    for (size_t k = 0; k < p->n_steps; k++) {
        gz_xe_step_t *s = &p->step[k];
        const gz_xe_node_t *n = &p->node[s->node];
        gz_xe_anchor_child(n->txid, n->n_out - 1u, s->child);
        gz_tx_txid(s->child, GZ_XE_CHILD_LEN, s->child_txid);
    }
}

/* ---- plans ------------------------------------------------------------------ */

static int copy_node(const gz_tree_node_t *s, uint16_t parent, gz_xe_node_t *d)
{
    CLEAR(d);
    if (s->n_out < 2 || s->n_out > GZ_TREE_MAX_OUTPUTS) return 0;
    memcpy(d->txid, s->txid, 32);
    d->parent = parent;
    d->parent_vout = s->parent_vout;
    d->kind = s->kind;
    d->depth = s->depth;
    d->n_out = s->n_out;
    d->first = s->first;
    d->count = s->count;
    d->cltv = s->cltv;
    d->in_amount = s->spent_amount;
    if (s->kind == GZ_NODE_LEAF_STATE) {
        if (s->n_out < 3 || s->out_kind[0] != GZ_OUT_CHANNEL || s->out_kind[1] != GZ_OUT_LSTOCK) return 0;
        d->chan_amount = s->out_amount[0];
        d->spare_amount = s->out_amount[1];
        d->spare_csv = s->lstock_csv;
    }
    return 1;
}

static int make_signed(const gz_tree_node_t *s, const uint8_t sig[64], gz_xe_step_t *d)
{
    size_t ul = s->tx_len, at = 0;
    if (ul < 10 || ul + 68 > GZ_XE_MAX_SIGNED) return 0;
    memcpy(d->tx, s->tx, 4); at = 4;
    d->tx[at++] = 0; d->tx[at++] = 1;
    memcpy(d->tx + at, s->tx + 4, ul - 8); at += ul - 8;
    d->tx[at++] = 1; d->tx[at++] = 64;
    memcpy(d->tx + at, sig, 64); at += 64;
    memcpy(d->tx + at, s->tx + ul - 4, 4); at += 4;
    d->len = (uint16_t)at;
    return 1;
}

static gz_xe_plan_err_t plan_args(const gz_xe_tree_in_t *in, gz_xe_plan_t *out)
{
    const gz_tree_t *t;
    if (!in || !in->tree || !in->sigs || !in->member_keys || !in->verify || !out) return GZ_XE_PLAN_ARGUMENT;
    t = in->tree;
    if (t->n_nodes == 0 || t->n_nodes > GZ_XE_MAX_NODES || t->n_members == 0 || t->n_members > GZ_TREE_MAX_MEMBERS
        || in->n_members != t->n_members || in->c.B == 0)
        return GZ_XE_PLAN_ARGUMENT;
    memset(out, 0, sizeof *out);
    memcpy(out->scope, in->scope, 32);
    memcpy(out->funding.txid, t->node[0].spent_txid, 32);
    out->funding.vout = t->node[0].spent_vout;
    out->end_height = in->end_height;
    out->c = in->c;
    return GZ_XE_PLAN_OK;
}

/* The program's signature check of every publishable step (exit.md 6.8). */
static int steps_verified(const gz_xe_tree_in_t *in, const gz_xe_plan_t *p, const uint16_t *tree_index)
{
    for (size_t k = 0; k < p->n_steps; k++) {
        const gz_tree_node_t *s = &in->tree->node[tree_index[k]];
        if (in->verify(in->verify_ctx, p->step[k].tx, p->step[k].len, s->spent_amount, s->spent_script) != 1) return 0;
    }
    return 1;
}

gz_xe_plan_err_t gz_xe_plan_member(const gz_xe_tree_in_t *in, uint32_t member, const uint8_t own_key[33],
                                   gz_xe_plan_t *out)
{
    uint16_t idx[GZ_XE_MAX_STEPS], order[GZ_XE_MAX_STEPS];
    size_t n = 0;
    uint64_t chan = 0;
    gz_xe_plan_err_t e;
    if (!own_key) return GZ_XE_PLAN_ARGUMENT;
    if ((e = plan_args(in, out)) != GZ_XE_PLAN_OK) return e;
    if (!in->d2 && (in->has_channel || in->balance_sat)) return GZ_XE_PLAN_NOT_TREE_HALF;
    const gz_tree_t *t = in->tree;
    if (member >= t->n_members || memcmp(in->member_keys[member], own_key, 33) != 0) return GZ_XE_PLAN_NOT_OURS;
    uint16_t leaf = t->leaf_state[member];
    if (leaf >= t->n_nodes) return GZ_XE_PLAN_BAD_TREE;
    const gz_tree_node_t *L = &t->node[leaf];
    if (in->solo) {                                /* its channel an output of its last tree transaction (3.1a) */
        uint32_t cv = t->chan_vout[member];        /* as gz_tree_solo_channel; read here, the exit core calls no more of the tree */
        if (!in->d2) return GZ_XE_PLAN_ARGUMENT;
        if (t->leaf_form != GZ_TREE_LEAF_FORM_SOLO || cv >= L->n_out || cv > 254u || L->out_kind[cv] != GZ_OUT_CHANNEL
            || member - L->first >= L->count)
            return GZ_XE_PLAN_NOT_OURS;
        chan = L->out_amount[cv];
        out->solo = 1;
        out->chan_vout = (uint8_t)cv;
    } else if (L->kind != GZ_NODE_LEAF_STATE || L->count != 1 || L->first != member) return GZ_XE_PLAN_NOT_OURS;
    for (int cur = leaf;;) {
        if (n == GZ_XE_MAX_STEPS) return GZ_XE_PLAN_BAD_TREE;
        idx[n++] = (uint16_t)cur;
        int par = t->node[cur].parent;
        if (par < 0) break;
        if (par >= cur) return GZ_XE_PLAN_BAD_TREE;
        cur = par;
    }
    if (idx[n - 1] != 0) return GZ_XE_PLAN_BAD_TREE;
    if (in->d2)                                    /* design 2: no timeout anywhere on the path */
        for (size_t k = 0; k < n; k++)
            if (t->node[idx[k]].cltv != 0 || t->node[idx[k]].has_merkle) return GZ_XE_PLAN_BAD_TREE;
    out->member = member;
    out->n_nodes = (uint16_t)n;
    out->n_steps = (uint16_t)n;
    for (size_t k = 0; k < n; k++) {
        const gz_tree_node_t *s = &t->node[idx[n - 1 - k]];
        order[k] = idx[n - 1 - k];
        if (!copy_node(s, k == 0 ? GZ_XE_FUNDING : (uint16_t)(k - 1), &out->node[k])) return GZ_XE_PLAN_BAD_TREE;
        out->step[k].node = (uint16_t)k;
        if (!make_signed(s, in->sigs[idx[n - 1 - k]], &out->step[k])) return GZ_XE_PLAN_BAD_TREE;
    }
    if (in->solo) out->node[n - 1].chan_amount = chan;
    if (!plan_check(out)) return GZ_XE_PLAN_BAD_TREE;
    if (!steps_verified(in, out, order)) return GZ_XE_PLAN_BAD_SIGNATURE;
    derive_children(out);
    return GZ_XE_PLAN_OK;
}

/* Every output kind an INTERIM tree has (tree.h); anything else, a payout
 * among them, is not INTERIM. Every kind tree.h defines today is one, so
 * this refuses only a kind tree.h does not define; a design-2 tree is
 * refused by the leaf check (review A of #154, L-2). A new kind breaks the
 * build here until it is classified. */
_Static_assert(GZ_OUT_KINDS == 6, "classify the new tree output kind in interim_output");
static int interim_output(uint8_t kind)
{
    return kind == GZ_OUT_CHILD || kind == GZ_OUT_CHANNEL || kind == GZ_OUT_LSTOCK || kind == GZ_OUT_ANCHOR
        || kind == GZ_OUT_STATE;
}

/* The profile rests on the tree's derived fields; the ones a tree input's
 * script comes from are tied here to bytes a txid covers (review A of #154,
 * L-1): each node's spent script is its parent's output script, and every
 * output a tree child spends is the script in the node's own transaction.
 * A channel output's script stays untied: a false one either holds the
 * output (fails closed) or makes a sweep the chain refuses (6.8, D35). The
 * tweak (internal key and Merkle root to the output key) is C1's. */
int gz_xe_profile_host(const gz_tree_t *t, const uint8_t host_key[33])
{
    uint8_t leaf[32];
    if (!t || !host_key || t->n_nodes == 0 || t->n_nodes > GZ_XE_MAX_NODES) return 0;
    for (size_t i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        gz_tx_info_t info;
        if (n->n_out > GZ_TREE_MAX_OUTPUTS) return 0;
        if (!gz_tx_parse(n->tx, n->tx_len, &info) || info.n_out != n->n_out) return 0;
        if (i == 0) {
            if (n->cltv != 0 || n->has_merkle) return 0;           /* the root spends the funding: no host leaf */
        } else {
            const gz_tree_node_t *up;
            if (n->parent < 0 || (size_t)n->parent >= t->n_nodes || (size_t)n->parent == i) return 0;
            up = &t->node[n->parent];
            if (n->parent_vout >= up->n_out || up->out_script_len[n->parent_vout] != 34
                || memcmp(up->out_script[n->parent_vout], n->spent_script, 34) != 0)
                return 0;                                           /* the script it spends is its parent's */
            if (n->cltv == 0 || !n->has_merkle) return 0;          /* every input below carries the host leaf */
            gz_tree_timeout_leaf(n->cltv, host_key, leaf);
            if (memcmp(leaf, n->merkle, 32) != 0) return 0;         /* at that height, for that key */
        }
        for (size_t o = 0; o < n->n_out; o++) {
            if (!interim_output(n->out_kind[o])) return 0;
            if (n->out_kind[o] == GZ_OUT_CHILD || n->out_kind[o] == GZ_OUT_STATE) {
                uint64_t v;
                const uint8_t *sc;
                size_t sl;
                if (!gz_tx_output(n->tx, n->tx_len, &info, o, &v, &sc, &sl) || sl != n->out_script_len[o]
                    || memcmp(sc, n->out_script[o], sl) != 0)
                    return 0;                                       /* as the txid covers it */
            }
        }
    }
    return GZ_XE_PROFILE_INTERIM;
}

void gz_xe_owed_snapshot(gz_xe_owed_fn fn, void *ctx, uint32_t n_members, uint8_t out[GZ_TREE_MAX_MEMBERS / 8])
{
    if (!out) return;
    memset(out, 0, GZ_TREE_MAX_MEMBERS / 8);
    for (uint32_t m = 0; m < n_members && m < GZ_TREE_MAX_MEMBERS; m++)
        if (!fn || fn(ctx, m) != GZ_XE_OWED_NO) out[m / 8] |= (uint8_t)(1u << (m % 8));   /* fails closed (D2) */
}

int gz_xe_owed_no_channels(void *ctx, uint32_t member)
{
    (void)ctx; (void)member;
    return GZ_XE_OWED_NO;
}

static gz_xe_plan_err_t plan_host_fill(const gz_xe_tree_in_t *in, const uint8_t *owed, gz_xe_plan_t *out)
{
    uint16_t root[1];
    gz_xe_plan_err_t e;
    gz_outpoint_t inp;
    root[0] = 0;
    if (!owed || !in || !in->host_key) return GZ_XE_PLAN_ARGUMENT;     /* no snapshot is never "nobody owed" */
    if ((e = plan_args(in, out)) != GZ_XE_PLAN_OK) return e;
    const gz_tree_t *t = in->tree;
    /* The profile first, from the held tree's bytes (6.8): nothing is
     * planned for a tree that is not INTERIM. */
    if (gz_xe_profile_host(t, in->host_key) != GZ_XE_PROFILE_INTERIM) {
        memset(out, 0, sizeof *out);
        return GZ_XE_PLAN_PAYOUT_TREE;
    }
    out->host = 1;
    out->profile = GZ_XE_PROFILE_INTERIM;
    out->n_nodes = t->n_nodes;
    for (size_t i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *s = &t->node[i];
        uint16_t parent;
        if (i == 0) { if (s->parent >= 0) return GZ_XE_PLAN_BAD_TREE; parent = GZ_XE_FUNDING; }
        else { if (s->parent < 0 || (size_t)s->parent >= i) return GZ_XE_PLAN_BAD_TREE; parent = (uint16_t)s->parent; }
        if (!copy_node(s, parent, &out->node[i])) return GZ_XE_PLAN_BAD_TREE;
        /* The channel output's host leaf is its own script's (D35): the
         * leaf transaction's spending script, whose one leaf the profile
         * check rebuilt at the node's cltv; any other script has none. */
        if (s->kind == GZ_NODE_LEAF_STATE && s->out_script_len[0] == 34 && memcmp(s->out_script[0], s->spent_script, 34) == 0)
            out->node[i].chan_cltv = s->cltv;
        input_of(out, i, &inp);
        if (!check_unsigned(s->tx, s->tx_len, &inp, s->txid, s->n_out)) return GZ_XE_PLAN_BAD_TREE;
    }
    out->n_steps = 1;
    out->step[0].node = 0;
    if (!make_signed(&t->node[0], in->sigs[0], &out->step[0])) return GZ_XE_PLAN_BAD_TREE;
    for (size_t m = 0; m < t->n_members; m++)
        if (owed[m / 8] & (1u << (m % 8))) out->owed[m / 8] |= (uint8_t)(1u << (m % 8));
    if (!plan_check(out)) return GZ_XE_PLAN_BAD_TREE;
    if (!steps_verified(in, out, root)) return GZ_XE_PLAN_BAD_SIGNATURE;
    derive_children(out);
    return GZ_XE_PLAN_OK;
}

/* No partial plan on any refusal (review A of #154, N-1). */
gz_xe_plan_err_t gz_xe_plan_host(const gz_xe_tree_in_t *in, const uint8_t *owed, gz_xe_plan_t *out)
{
    gz_xe_plan_err_t e = plan_host_fill(in, owed, out);
    if (e != GZ_XE_PLAN_OK && out) memset(out, 0, sizeof *out);
    return e;
}

/* ---- actions ---------------------------------------------------------------- */

static gz_status_t add(gz_action_list_t *out, const gz_action_t *a)
{
    return gz_action_list_add(out, a);
}

static gz_status_t broadcast(gz_action_list_t *out, const uint8_t *tx, size_t len)
{
    gz_action_t a;
    CLEAR(&a);
    a.kind = GZ_ACTION_BROADCAST;
    a.u.broadcast.tx.data = tx;
    a.u.broadcast.tx.len = len;
    return add(out, &a);
}

static gz_status_t save(gz_action_list_t *out, const gz_record_t *recs, size_t n)
{
    gz_action_t a;
    CLEAR(&a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = recs;
    a.u.save.n_records = n;
    return add(out, &a);
}

static void hex8(const uint8_t *p, char *s)
{
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) { s[2 * i] = h[p[i] >> 4]; s[2 * i + 1] = h[p[i] & 15]; }
}

/* A log notice: "<what> scope=<16 hex>". */
static gz_status_t log_note(const gz_xe_t *x, gz_action_list_t *out, const char *what)
{
    char text[96];
    uint8_t buf[128];
    size_t n = 0, at = 0;
    gz_action_t a;
    gz_status_t st;
    while (what[n] && n < 60) n++;
    memcpy(text, what, n);
    memcpy(text + n, " scope=", 7);
    hex8(x->scope, text + n + 7);
    if ((st = gz_rec_put(buf, sizeof buf, &at, 0, (const uint8_t *)text, n + 7 + 16)) != GZ_OK) return st;
    CLEAR(&a);
    a.kind = GZ_ACTION_NOTIFY;
    a.u.notify.code = GZ_NOTIFY_LOG;
    a.u.notify.bytes.data = buf;
    a.u.notify.bytes.len = at;
    return add(out, &a);
}

/* ---- facts and watches -------------------------------------------------------- */

static gz_xe_fact_t *fact_of(gz_xe_t *x, int kind, size_t i)
{
    switch (kind) {
    case K_IN: return &x->in[i];
    case K_CHAN: return &x->chan[i];
    case K_SPARE: return &x->spare[i];
    case K_TX: return &x->txw[i];
    case K_PTX: return &x->solo->ptx[i];           /* set only by the solo walk */
    default: return &x->anchor[i];
    }
}

static void outpoint_of(const gz_xe_t *x, int kind, size_t i, gz_outpoint_t *o)
{
    const gz_xe_plan_t *p = &x->plan;
    if (kind == K_IN) { input_of(p, i, o); return; }
    if (kind == K_ANCHOR) {
        const gz_xe_node_t *n = &p->node[p->step[i].node];
        memcpy(o->txid, n->txid, 32);
        o->vout = n->n_out - 1u;
        return;
    }
    if (kind == K_PTX) { memcpy(o->txid, x->held.p[i].txid, 32); o->vout = 0; return; }
    memcpy(o->txid, p->node[i].txid, 32);
    o->vout = kind == K_SPARE ? 1 : kind == K_CHAN ? p->chan_vout : 0;   /* chan_vout: 0 but in a solo plan; K_TX: the txid alone */
}

/* Which watched outpoint `o` is: 1 and (*kind, *idx), or 0. */
static int locate(const gz_xe_t *x, const gz_outpoint_t *o, int *kind, size_t *idx)
{
    const gz_xe_plan_t *p = &x->plan;
    gz_outpoint_t c;
    for (size_t i = 0; i < p->n_nodes; i++) {
        input_of(p, i, &c);
        if (same_op(&c, o)) { *kind = K_IN; *idx = i; return 1; }
        if (p->node[i].kind == GZ_NODE_LEAF_STATE && memcmp(p->node[i].txid, o->txid, 32) == 0) {
            if (o->vout == 0) { *kind = K_CHAN; *idx = i; return 1; }
            if (o->vout == 1) { *kind = K_SPARE; *idx = i; return 1; }
        }
    }
    if (p->solo) {                                 /* the channel output of the last path transaction */
        outpoint_of(x, K_CHAN, p->n_nodes - 1u, &c);
        if (same_op(&c, o)) { *kind = K_CHAN; *idx = p->n_nodes - 1u; return 1; }
    }
    for (size_t k = 0; k < p->n_steps; k++) {
        outpoint_of(x, K_ANCHOR, k, &c);
        if (same_op(&c, o)) { *kind = K_ANCHOR; *idx = k; return 1; }
    }
    return 0;
}

static const gz_xe_fact_t *cfact(const gz_xe_t *x, int kind, size_t i)
{
    switch (kind) {
    case K_IN: return &x->in[i];
    case K_CHAN: return &x->chan[i];
    case K_SPARE: return &x->spare[i];
    case K_TX: return &x->txw[i];
    default: return &x->anchor[i];
    }
}

/* The outpoint watch of `o`, or NULL. */
static gz_xe_fact_t *find_fact(gz_xe_t *x, const gz_outpoint_t *o, int *kind, size_t *idx)
{
    return locate(x, o, kind, idx) ? fact_of(x, *kind, *idx) : NULL;
}

/* The txid watch of `txid`, or NULL. */
static gz_xe_fact_t *find_txw(gz_xe_t *x, const uint8_t txid[32])
{
    for (size_t i = 0; i < x->plan.n_nodes; i++)
        if (memcmp(x->plan.node[i].txid, txid, 32) == 0) return &x->txw[i];
    for (size_t j = 0; x->plan.solo && x->solo && x->have_held && j < x->held.n; j++)
        if (memcmp(x->held.p[j].txid, txid, 32) == 0) return &x->solo->ptx[j];
    return NULL;
}

/* Set a watch (again, when `again`): its facts start afresh. */
static gz_status_t set_watch(gz_xe_t *x, int kind, size_t i, int again, gz_action_list_t *out)
{
    gz_xe_fact_t *f = fact_of(x, kind, i);
    gz_action_t a;
    gz_status_t st;
    if (f->watched && !again) return GZ_OK;
    CLEAR(&a);
    if (kind == K_TX || kind == K_PTX) {
        a.kind = GZ_ACTION_WATCH_TX;
        memcpy(a.u.watch_tx.txid, kind == K_PTX ? x->held.p[i].txid : x->plan.node[i].txid, 32);
        a.u.watch_tx.depth = x->plan.c.B;
    } else {
        a.kind = GZ_ACTION_WATCH_OUTPOINT;
        outpoint_of(x, kind, i, &a.u.watch_outpoint.outpoint);
        a.u.watch_outpoint.depth = x->plan.c.B;
    }
    if ((st = add(out, &a)) != GZ_OK) return st;
    if (!f->watched) x->n_watches++;
    if (f->watched && !f->synced && f->gate) x->n_unsynced--;
    f->gate = kind != K_ANCHOR;                    /* an anchor's spend decides nothing (L-2) */
    if (f->gate) x->n_unsynced++;
    f->watched = 1;
    f->synced = 0;
    f->known = 0;
    f->failed = 0;
    f->zero_known = 0;
    f->left = 0;
    f->doubt = 0;
    f->conf = 0;
    f->height = 0;
    return GZ_OK;
}

static gz_status_t watch(gz_xe_t *x, int kind, size_t i, gz_action_list_t *out)
{
    return set_watch(x, kind, i, 0, out);
}

static gz_status_t unwatch(gz_xe_t *x, int kind, size_t i, gz_action_list_t *out)
{
    gz_xe_fact_t *f = fact_of(x, kind, i);
    gz_action_t a;
    gz_status_t st;
    if (!f->watched) return GZ_OK;
    CLEAR(&a);
    a.kind = GZ_ACTION_UNWATCH;
    a.u.unwatch.is_tx = kind == K_TX || kind == K_PTX;
    outpoint_of(x, kind, i, &a.u.unwatch.what);
    if ((st = add(out, &a)) != GZ_OK) return st;
    if (!f->synced && f->gate) x->n_unsynced--;
    f->watched = 0;
    x->n_watches--;
    return GZ_OK;
}

/* Confirmations now. A member's: the count the source told (each one up to
 * B), never one counted from the tip over the height told: a source late
 * with a reorganisation would bury a payout that left the chain. The host's:
 * counted from the block when known, past the watch's depth (its spare's delay). */
static uint32_t confs(const gz_xe_t *x, const gz_xe_fact_t *f)
{
    if (!f->known || f->conf == 0) return 0;
    if (!x->plan.host) return f->conf;                                  /* RULE-EXIT:WALK_DEPTH_TOLD */
    if (f->height && x->tip_known && x->tip >= f->height) {
        uint32_t c = x->tip - f->height + 1;
        return c > f->conf ? c : f->conf;
    }
    return f->conf;
}

/* Node i's own transaction is on chain: its confirmations, else 0. When its
 * input's watch failed (spent deeper than the view follows), its txid
 * watch answers: a confirmation, or a failure (deeper still). */
static uint32_t node_conf(const gz_xe_t *x, size_t i)
{
    const gz_xe_fact_t *f = &x->in[i], *t = &x->txw[i];
    if (f->known && memcmp(f->spender, x->plan.node[i].txid, 32) == 0) return confs(x, f);
    if (f->failed && t->watched && t->synced) {
        if (t->failed) return GZ_XE_DEEP;
        return confs(x, t);
    }
    return 0;
}

/* The height node i's own transaction confirmed at, as node_conf reads it; 0 if not on chain or unknown. */
static uint32_t node_height(const gz_xe_t *x, size_t i)
{
    const gz_xe_fact_t *f = &x->in[i], *t = &x->txw[i];
    if (f->known && memcmp(f->spender, x->plan.node[i].txid, 32) == 0) return f->conf ? f->height : 0;
    if (f->failed && t->watched && t->synced && !t->failed) return t->conf ? t->height : 0;
    return 0;
}

/* ---- records ------------------------------------------------------------------ */

typedef struct {
    uint8_t *buf;
    size_t cap, at;
    gz_status_t st;
} enc_t;

static void put(enc_t *e, uint64_t type, const void *data, size_t len)
{
    if (e->st == GZ_OK) e->st = gz_rec_put(e->buf, e->cap, &e->at, type, (const uint8_t *)data, len);
}
static void put_u8(enc_t *e, uint64_t type, uint8_t v) { put(e, type, &v, 1); }
static void put_u16(enc_t *e, uint64_t type, uint16_t v) { uint8_t b[2]; gz_put_u16(b, v); put(e, type, b, 2); }
static void put_u32(enc_t *e, uint64_t type, uint32_t v) { uint8_t b[4]; gz_put_u32(b, v); put(e, type, b, 4); }
static void put_u64(enc_t *e, uint64_t type, uint64_t v) { uint8_t b[8]; gz_put_u64(b, v); put(e, type, b, 8); }

/* A record header written in place, its value to follow at e->at. */
static uint8_t *put_hdr(enc_t *e, uint64_t type, size_t len)
{
    uint8_t h[18];
    size_t n;
    if (e->st != GZ_OK) return NULL;
    n = gz_bigsize_put(type, h);
    n += gz_bigsize_put(len, h + n);
    if (n > e->cap - e->at || len > e->cap - e->at - n) { e->st = GZ_ERR_NO_SPACE; return NULL; }
    memcpy(e->buf + e->at, h, n);
    e->at += n;
    uint8_t *v = e->buf + e->at;
    e->at += len;
    return v;
}

static void put_outpoint(enc_t *e, uint64_t type, const gz_outpoint_t *o)
{
    uint8_t b[36];
    memcpy(b, o->txid, 32);
    gz_put_u32(b + 32, o->vout);
    put(e, type, b, 36);
}

static void get_outpoint(const uint8_t b[36], gz_outpoint_t *o)
{
    memcpy(o->txid, b, 32);
    o->vout = gz_get_u32(b + 32);
}

static size_t enc_plan(const gz_xe_plan_t *p, uint8_t *buf, size_t cap, gz_status_t *st)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    uint8_t c[16], *v;
    size_t steps = 0;
    put(&e, F_SCOPE, p->scope, 32);
    put_u8(&e, PL_ROLE, (uint8_t)(p->host ? 1 : 0));
    put_outpoint(&e, PL_FUND, &p->funding);
    put_u32(&e, PL_E, p->end_height);
    put_u32(&e, PL_MEMBER, p->member);
    gz_put_u32(c, p->c.A); gz_put_u32(c + 4, p->c.B); gz_put_u32(c + 8, p->c.M); gz_put_u32(c + 12, p->c.M_host);
    put(&e, PL_CONSTS, c, 16);
    if ((v = put_hdr(&e, PL_NODES, (size_t)p->n_nodes * GZ_XE_NODE_ENC)) != NULL) {
        for (size_t i = 0; i < p->n_nodes; i++, v += GZ_XE_NODE_ENC) {
            const gz_xe_node_t *n = &p->node[i];
            memcpy(v, n->txid, 32);
            gz_put_u16(v + 32, n->parent);
            v[34] = n->parent_vout; v[35] = n->kind; v[36] = n->depth; v[37] = n->n_out;
            gz_put_u16(v + 38, n->first);
            gz_put_u16(v + 40, n->count);
            gz_put_u32(v + 42, n->cltv);
            gz_put_u64(v + 46, n->in_amount);
            gz_put_u64(v + 54, n->chan_amount);
            gz_put_u64(v + 62, n->spare_amount);
            gz_put_u32(v + 70, n->spare_csv);
        }
    }
    for (size_t k = 0; k < p->n_steps; k++) steps += 4u + p->step[k].len;
    if ((v = put_hdr(&e, PL_STEPS, steps)) != NULL) {
        for (size_t k = 0; k < p->n_steps; k++) {
            gz_put_u16(v, p->step[k].node);
            gz_put_u16(v + 2, p->step[k].len);
            memcpy(v + 4, p->step[k].tx, p->step[k].len);
            v += 4u + p->step[k].len;
        }
    }
    if (p->host) {
        put(&e, PL_OWED, p->owed, sizeof p->owed);
        put_u8(&e, PL_PROFILE, p->profile);
        if ((v = put_hdr(&e, PL_CHAN, (size_t)p->n_nodes * 4u)) != NULL)
            for (size_t i = 0; i < p->n_nodes; i++) gz_put_u32(v + 4 * i, p->node[i].chan_cltv);
    }
    if (p->solo) put_u8(&e, PL_SOLO, p->chan_vout);
    *st = e.st;
    return e.at;
}

static int fields_ok(gz_bytes_t s, const uint8_t *allowed, size_t n_allowed)
{
    size_t at = 0, k;
    uint64_t type, len;
    if (!gz_rec_valid(s)) return 0;
    while (at < s.len) {
        if (!(k = gz_bigsize_get(s.data + at, s.len - at, &type))) return 0;
        at += k;
        if (!(k = gz_bigsize_get(s.data + at, s.len - at, &len))) return 0;
        at += k;
        if (len > s.len - at) return 0;
        at += (size_t)len;
        if (!(type & 1)) {
            size_t i;
            for (i = 0; i < n_allowed; i++)
                if (allowed[i] == type) break;
            if (i == n_allowed) return 0;
        }
    }
    return 1;
}

/* An even field of s that is not in `allowed`; 0 also for a record that is not well formed (its load's to refuse). */
static int field_unknown(gz_bytes_t s, const uint8_t *allowed, size_t n_allowed)
{
    return gz_rec_valid(s) && !fields_ok(s, allowed, n_allowed);
}

static int field(gz_bytes_t s, uint64_t type, size_t len, gz_bytes_t *v)
{
    if (gz_rec_find(s, type, v) != 1) return 0;
    return len == 0 || v->len == len;
}

static const uint8_t PLAN_FIELDS[] = { F_SCOPE, PL_ROLE, PL_FUND, PL_E, PL_MEMBER, PL_CONSTS, PL_NODES, PL_STEPS, PL_OWED,
                                       PL_PROFILE, PL_CHAN, PL_SOLO };

static int dec_plan(gz_bytes_t s, gz_xe_plan_t *p)
{
    gz_bytes_t v;
    int r;
    if (!fields_ok(s, PLAN_FIELDS, sizeof PLAN_FIELDS)) return 0;
    memset(p, 0, sizeof *p);
    if (!field(s, F_SCOPE, 32, &v)) return 0;
    memcpy(p->scope, v.data, 32);
    if (!field(s, PL_ROLE, 1, &v) || v.data[0] > 1) return 0;
    p->host = v.data[0];
    if (!field(s, PL_FUND, 36, &v)) return 0;
    get_outpoint(v.data, &p->funding);
    if (!field(s, PL_E, 4, &v)) return 0;
    p->end_height = gz_get_u32(v.data);
    if (!field(s, PL_MEMBER, 4, &v)) return 0;
    p->member = gz_get_u32(v.data);
    if (!field(s, PL_CONSTS, 16, &v)) return 0;
    p->c.A = gz_get_u32(v.data); p->c.B = gz_get_u32(v.data + 4);
    p->c.M = gz_get_u32(v.data + 8); p->c.M_host = gz_get_u32(v.data + 12);
    if (!field(s, PL_NODES, 0, &v) || v.len == 0 || v.len % GZ_XE_NODE_ENC != 0
        || v.len / GZ_XE_NODE_ENC > GZ_XE_MAX_NODES)
        return 0;
    p->n_nodes = (uint16_t)(v.len / GZ_XE_NODE_ENC);
    for (size_t i = 0; i < p->n_nodes; i++) {
        const uint8_t *b = v.data + i * GZ_XE_NODE_ENC;
        gz_xe_node_t *n = &p->node[i];
        memcpy(n->txid, b, 32);
        n->parent = gz_get_u16(b + 32);
        n->parent_vout = b[34]; n->kind = b[35]; n->depth = b[36]; n->n_out = b[37];
        n->first = gz_get_u16(b + 38);
        n->count = gz_get_u16(b + 40);
        n->cltv = gz_get_u32(b + 42);
        n->in_amount = gz_get_u64(b + 46);
        n->chan_amount = gz_get_u64(b + 54);
        n->spare_amount = gz_get_u64(b + 62);
        n->spare_csv = gz_get_u32(b + 70);
    }
    if (!field(s, PL_STEPS, 0, &v)) return 0;
    for (size_t at = 0; at < v.len;) {
        if (p->n_steps == GZ_XE_MAX_STEPS || v.len - at < 4) return 0;
        gz_xe_step_t *st = &p->step[p->n_steps++];
        st->node = gz_get_u16(v.data + at);
        st->len = gz_get_u16(v.data + at + 2);
        at += 4;
        if (st->len > GZ_XE_MAX_SIGNED || st->len > v.len - at) return 0;
        memcpy(st->tx, v.data + at, st->len);
        at += st->len;
    }
    /* The owed list: required for the host, absent for a member (6.8). */
    if ((r = gz_rec_find(s, PL_OWED, &v)) < 0) return 0;
    if (p->host) {
        if (r != 1 || v.len != sizeof p->owed) return 0;
        memcpy(p->owed, v.data, sizeof p->owed);
    } else if (r == 1) {
        return 0;
    }
    /* The profile and the channel outputs' heights: host only. A plan is
     * made only for an INTERIM tree, so any other profile is refused. */
    if ((r = gz_rec_find(s, PL_PROFILE, &v)) < 0) return 0;
    if (p->host) {
        if (r != 1 || v.len != 1 || v.data[0] != GZ_XE_PROFILE_INTERIM) return 0;
        p->profile = v.data[0];
    } else if (r == 1) {
        return 0;
    }
    if ((r = gz_rec_find(s, PL_CHAN, &v)) < 0) return 0;
    if (p->host) {
        if (r != 1 || v.len != (size_t)p->n_nodes * 4u) return 0;
        for (size_t i = 0; i < p->n_nodes; i++) {
            uint32_t c = gz_get_u32(v.data + 4 * i);
            if (c != 0 && (c != p->node[i].cltv || p->node[i].kind != GZ_NODE_LEAF_STATE)) return 0;
            p->node[i].chan_cltv = c;
        }
    } else if (r == 1) {
        return 0;
    }
    /* A solo tree's member plan: the channel output's index (plan_check refuses it on a host's). */
    if ((r = gz_rec_find(s, PL_SOLO, &v)) < 0 || (r == 1 && v.len != 1)) return 0;
    if (r == 1) {
        p->solo = 1;
        p->chan_vout = v.data[0];
    }
    return plan_check(p);
}

static gz_status_t save_step(gz_xe_t *x, size_t i, uint8_t state, uint32_t height, gz_action_list_t *out)
{
    uint8_t buf[128];
    enc_t e = { buf, sizeof buf, 0, GZ_OK };
    gz_record_t r;
    put(&e, F_SCOPE, x->scope, 32);
    put_u16(&e, SP_INDEX, (uint16_t)i);
    put(&e, SP_TXID, x->plan.node[x->plan.step[i].node].txid, 32);
    put_u8(&e, SP_STATE, state);
    put_u32(&e, SP_HEIGHT, height);
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_STEP;
    r.bytes.data = buf;
    r.bytes.len = e.at;
    x->st[i].state = state;
    return save(out, &r, 1);
}

static gz_status_t save_seen(gz_xe_t *x, const gz_outpoint_t *o, const gz_xe_fact_t *f, uint8_t cls, gz_action_list_t *out)
{
    uint8_t buf[160];
    enc_t e = { buf, sizeof buf, 0, GZ_OK };
    gz_record_t r;
    put(&e, F_SCOPE, x->scope, 32);
    put_outpoint(&e, SE_OUTPOINT, o);
    put(&e, SE_SPENDER, f->spender, 32);
    put_u8(&e, SE_CLASS, cls);
    put_u32(&e, SE_HEIGHT, f->height);
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_SEEN;
    r.bytes.data = buf;
    r.bytes.len = e.at;
    return save(out, &r, 1);
}

/* ---- the engine --------------------------------------------------------------- */

gz_status_t gz_xe_init(gz_xe_t *x, const uint8_t scope[32], const gz_xe_port_t *port)
{
    if (!x || !scope) return GZ_ERR_ARGUMENT;
    /* a port that bumps verifies (B0-1 follow-up, revkp6b L3, revkp5b L1): without verify every child read back
     * at a start is dropped with its bid, so each start would set the bids back to the estimate's first */
    if (port && port->bump && !port->verify) return GZ_ERR_ARGUMENT;
    memset(x, 0, sizeof *x);
    memcpy(x->scope, scope, 32);
    if (port) x->port = *port;
    x->fee_cap = GZ_FC_DEFAULT_SAT;
    return GZ_OK;
}

void gz_xe_set_fee_cap(gz_xe_t *x, uint64_t cap)
{
    if (x) x->fee_cap = gz_fc_cap(cap);
}

/* ---- B0-10: the automatic spends, judged by the fee cap and recorded (rows 234, 239) ---- */

/* A transaction's value paid out, its anchor (a P2A output, which the
 * anchor-only child gives to the miners) left out when `anchor_child`: with
 * `in` the value it spends, the package's fee is in - *paid. 1, or 0 if it
 * does not parse or pays more than `in`. */
static int pkg_paid(gz_xe_t *x, const uint8_t *tx, size_t len, uint64_t in, int anchor_child, uint64_t *paid)
{
    gz_tx_info_t info;
    const uint8_t *script;
    size_t bl, sl;
    uint64_t v, sum = 0;
    int wit;
    if (!gz_xe_strip_witness(tx, len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info))
        return 0;
    for (size_t o = 0; o < info.n_out; o++) {
        if (!gz_tx_output(x->work2, bl, &info, o, &v, &script, &sl)) return 0;
        if (anchor_child && sl == 4 && memcmp(script, P2A, 4) == 0) continue;
        if (v > in - sum) return 0;
        sum += v;
    }
    *paid = sum;
    return 1;
}

/* Record one automatic spend as the cap judged it (`v`, GZ_FC_*; feecap.h):
 * exit_spend appended to the save at `save_at` (< out->count), else in a save
 * of its own. */
static gz_status_t spend_note_cap(gz_xe_t *x, uint8_t what, const uint8_t txid[32], uint64_t amount, uint64_t fee,
                                  uint64_t cap, int v, uint64_t at_risk, const uint8_t *carries, size_t save_at,
                                  const uint8_t *child, size_t child_len, const uint32_t *refused, gz_action_list_t *out)
{
    uint8_t buf[192 + GZ_XE_MAX_BUMP + 16u];
    enc_t e = { buf, sizeof buf, 0, GZ_OK };
    gz_record_t r;
    put(&e, F_SCOPE, x->scope, 32);
    put_u8(&e, XS_WHAT, what);
    put(&e, XS_TXID, txid, 32);
    put_u64(&e, XS_AMOUNT, amount);
    put_u64(&e, XS_FEE, fee);
    put_u64(&e, XS_CAP, cap);
    put_u8(&e, XS_VERDICT, (uint8_t)v);
    put_u64(&e, XS_AT_RISK, at_risk);
    put_u32(&e, XS_TIP, x->tip);
    if (carries) put(&e, XS_CARRIES, carries, 32);
    if (child) put(&e, XS_CHILD, child, child_len);
    if (refused) put_u32(&e, XS_REFUSED, *refused);       /* B0-1 fix round 3 (D-b012-20): a bump's refused bids */
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_SPEND;
    r.bytes.data = buf;
    r.bytes.len = e.at;
    if (save_at < out->count && out->slots[save_at].kind == GZ_ACTION_SAVE)
        return gz_action_list_save_append(out, save_at, &r, 1);
    {
        gz_action_t a;
        CLEAR(&a);
        a.kind = GZ_ACTION_SAVE;
        a.u.save.records = &r;
        a.u.save.n_records = 1;
        return gz_action_list_add(out, &a);
    }
}

static gz_status_t spend_note_child(gz_xe_t *x, uint8_t what, const uint8_t txid[32], uint64_t amount, uint64_t fee,
                                    int v, uint64_t at_risk, const uint8_t *carries, size_t save_at, const uint8_t *child,
                                    size_t child_len, const uint32_t *refused, gz_action_list_t *out)
{
    return spend_note_cap(x, what, txid, amount, fee, x->fee_cap, v, at_risk, carries, save_at, child, child_len, refused, out);
}

static gz_status_t spend_note(gz_xe_t *x, uint8_t what, const uint8_t txid[32], uint64_t amount, uint64_t fee, int v,
                              uint64_t at_risk, const uint8_t *carries, size_t save_at, gz_action_list_t *out)
{
    return spend_note_child(x, what, txid, amount, fee, v, at_risk, carries, save_at, NULL, 0, NULL, out);
}

/* A refused spend (FC-3) is recorded once per txid (revfcb L-1, revfca L-4): the
 * txids refused, restored from their exit_spend at load, GZ_XE_MAX_ASKED kept
 * (the oldest goes). 1 if `txid` was refused already, else noted and 0. */
static int asked_before(gz_xe_t *x, const uint8_t txid[32])
{
    size_t n = x->n_asked < GZ_XE_MAX_ASKED ? x->n_asked : GZ_XE_MAX_ASKED;
    for (size_t k = 0; k < n; k++)
        if (memcmp(x->asked[k], txid, 32) == 0) return 1;
    memcpy(x->asked[x->n_asked % GZ_XE_MAX_ASKED], txid, 32);
    x->n_asked++;                                   /* GZ_XE_MAX_ASKED divides 2^32: the ring survives a wrap */
    return 0;
}

static int live_index(const gz_xe_t *x, const uint8_t txid[32])
{
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
        if (x->sweep[k].used && memcmp(x->sweep[k].txid, txid, 32) == 0) return (int)k;
    return -1;
}

static gz_xe_sweep_t *live_sweep(gz_xe_t *x, const uint8_t txid[32])
{
    int k = live_index(x, txid);
    return k < 0 ? NULL : &x->sweep[k];
}

/* A sweep the host made: live, or among the last done (review A N2, B L-1). */
static int our_sweep(const gz_xe_t *x, const uint8_t txid[32])
{
    if (live_index(x, txid) >= 0) return 1;
    for (size_t k = 0; k < x->n_old; k++)
        if (memcmp(x->old_sweep[k], txid, 32) == 0) return 1;
    return 0;
}

static void remember_old(gz_xe_t *x, const uint8_t txid[32])
{
    memcpy(x->old_sweep[x->old_next], txid, 32);
    x->old_next = (x->old_next + 1) % GZ_XE_OLD_SWEEPS;
    if (x->n_old < GZ_XE_OLD_SWEEPS) x->n_old++;
}

/* exit.md 8, without the spender's bytes (6.8, "Classes"). A spend is
 * classified at its first confirmation, while the sweep it may be is live. */
static uint8_t classify(const gz_xe_t *x, int kind, size_t i, const gz_xe_fact_t *f)
{
    const gz_xe_plan_t *p = &x->plan;
    /* the member's own held payout on this output is its expected spend, not
     * an unexplained one (rev2nd193 L1) */
    if (kind != K_ANCHOR && own_payout(x, kind, i, f->spender)) return GZ_XE_S1;
    switch (kind) {
    case K_IN: {
        const gz_xe_node_t *n = &p->node[i];
        if (memcmp(f->spender, n->txid, 32) == 0) return GZ_XE_S1;
        if (p->host) return our_sweep(x, f->spender) ? GZ_XE_S2 : GZ_XE_S8;
        return n->cltv != 0 && f->height > n->cltv ? GZ_XE_S2 : GZ_XE_S8;
    }
    case K_CHAN:
        return p->host && our_sweep(x, f->spender) ? GZ_XE_S2 : GZ_XE_S8;
    case K_SPARE:
        return p->host && our_sweep(x, f->spender) ? GZ_XE_S3 : GZ_XE_S8;
    default:
        return memcmp(f->spender, p->step[i].child_txid, 32) == 0 ? GZ_XE_S9A : GZ_XE_S9B;
    }
}

/* Save spend_seen for every confirmed spend not yet recorded. */
static gz_status_t classify_all(gz_xe_t *x, gz_action_list_t *out)
{
    static const int kinds[] = { K_IN, K_CHAN, K_SPARE, K_ANCHOR };
    gz_status_t st;
    gz_outpoint_t o;
    for (size_t k = 0; k < 4; k++) {
        size_t n = kinds[k] == K_ANCHOR ? x->plan.n_steps : x->plan.n_nodes;
        for (size_t i = 0; i < n; i++) {
            gz_xe_fact_t *f = fact_of(x, kinds[k], i);
            if (!f->watched || !f->known || f->conf == 0) continue;
            if (f->recorded && memcmp(f->rec_spender, f->spender, 32) == 0) continue;
            outpoint_of(x, kinds[k], i, &o);
            if ((st = save_seen(x, &o, f, classify(x, kinds[k], i, f), out)) != GZ_OK) return st;
            f->recorded = 1;
            memcpy(f->rec_spender, f->spender, 32);
        }
    }
    return GZ_OK;
}

/* One exit_watch_failed notice per failed watch. */
static gz_status_t note_failed(gz_xe_t *x, gz_xe_fact_t *f, gz_action_list_t *out)
{
    if (f->noted) return GZ_OK;
    f->noted = 1;
    return log_note(x, out, "exit_watch_failed");
}

/* exit_started: the reason, the tip, and on the host the sweeps' rate. */
static gz_status_t started_rec(const gz_xe_t *x, uint8_t reason, uint32_t rate, uint8_t *buf, size_t cap, gz_record_t *r)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    put(&e, F_SCOPE, x->scope, 32);
    put_u8(&e, SR_WHY, reason);
    put_u32(&e, SR_TIP, x->tip);
    if (x->plan.host) put_u32(&e, SR_RATE, rate);
    if (e.st != GZ_OK) return e.st;
    r->type = GZ_XE_REC_STARTED;
    r->bytes.data = buf;
    r->bytes.len = e.at;
    return GZ_OK;
}

static gz_status_t ended_rec(const gz_xe_t *x, uint8_t how, uint8_t *buf, size_t cap, gz_record_t *r)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    put(&e, F_SCOPE, x->scope, 32);
    put_u8(&e, EN_HOW, how);
    put_u32(&e, EN_HEIGHT, x->tip);
    if (e.st != GZ_OK) return e.st;
    r->type = GZ_XE_REC_ENDED;
    r->bytes.data = buf;
    r->bytes.len = e.at;
    return GZ_OK;
}

static gz_status_t finish(gz_xe_t *x, uint8_t how, gz_action_list_t *out);

static gz_status_t end_exit(gz_xe_t *x, uint8_t how, gz_action_list_t *out)
{
    uint8_t buf[96];
    gz_record_t r;
    gz_status_t st;
    if ((st = ended_rec(x, how, buf, sizeof buf, &r)) != GZ_OK || (st = save(out, &r, 1)) != GZ_OK) return st;
    return finish(x, how, out);
}

/* A host plan that never started ends `funding_spent_elsewhere` (6.8,
 * "Ending a plan that never started"): exit_started (host_auto) and
 * exit_ended in ONE batch, so the journal never holds an end without a
 * start. No destination index is taken. */
static gz_status_t end_planned(gz_xe_t *x, uint32_t rate, gz_action_list_t *out)
{
    uint8_t b1[96], b2[96];
    gz_record_t r[2];
    gz_status_t st;
    if ((st = started_rec(x, GZ_XE_WHY_HOST_AUTO, rate, b1, sizeof b1, &r[0])) != GZ_OK
        || (st = ended_rec(x, GZ_XE_END_FUNDING_SPENT, b2, sizeof b2, &r[1])) != GZ_OK
        || (st = save(out, r, 2)) != GZ_OK)
        return st;
    x->started = 1;
    x->reason = GZ_XE_WHY_HOST_AUTO;
    x->rate = rate;
    return finish(x, GZ_XE_END_FUNDING_SPENT, out);
}

static gz_status_t unwatch_all(gz_xe_t *x, gz_action_list_t *out)
{
    gz_status_t st;
    for (size_t i = 0; i < x->plan.n_nodes; i++) {
        if ((st = unwatch(x, K_IN, i, out)) != GZ_OK || (st = unwatch(x, K_CHAN, i, out)) != GZ_OK
            || (st = unwatch(x, K_SPARE, i, out)) != GZ_OK || (st = unwatch(x, K_TX, i, out)) != GZ_OK)
            return st;
    }
    for (size_t k = 0; k < x->plan.n_steps; k++)
        if ((st = unwatch(x, K_ANCHOR, k, out)) != GZ_OK) return st;
    for (size_t j = 0; x->plan.solo && x->solo && x->have_held && j < x->held.n; j++)
        if ((st = unwatch(x, K_PTX, j, out)) != GZ_OK) return st;
    return GZ_OK;
}

/* The end saved: drop every watch, one notice. */
static gz_status_t finish(gz_xe_t *x, uint8_t how, gz_action_list_t *out)
{
    gz_status_t st;
    const char *note;
    x->ended = 1;
    x->ended_how = how;
    if ((st = unwatch_all(x, out)) != GZ_OK) return st;
    note = how == GZ_XE_END_UNEXPLAINED ? "unexplained_spend at_risk exit_ended"
         : how == GZ_XE_END_FUNDING_SPENT ? "funding_spent_elsewhere exit_ended"
         : how == GZ_XE_END_ALL_SIGNED_CLOSE ? "all_signed_close exit_ended"
         : how == GZ_XE_END_VOID_FUNDING ? "void_funding exit_ended" : "exit_ended";
    return log_note(x, out, note);
}

gz_status_t gz_xe_end_closed(gz_xe_t *x, gz_action_list_t *out, size_t save_at, int *refused)
{
    uint8_t buf[96];
    gz_record_t r;
    gz_status_t st;
    if (!x || !out || !refused) return GZ_ERR_ARGUMENT;
    *refused = 0;
    if (x->ended) { *refused = GZ_XE_REFUSED_STARTED; return GZ_OK; }               /* RULE-EXIT:CLOSE_END_ONCE */
    if ((st = ended_rec(x, GZ_XE_END_ALL_SIGNED_CLOSE, buf, sizeof buf, &r)) != GZ_OK) return st;
    st = save_at < out->count ? gz_action_list_save_append(out, save_at, &r, 1) : save(out, &r, 1);
    if (st != GZ_OK) return st;
    return finish(x, GZ_XE_END_ALL_SIGNED_CLOSE, out);
}

gz_status_t gz_xe_end_void(gz_xe_t *x, gz_action_list_t *out, int *refused)
{
    uint8_t buf[96];
    gz_record_t r;
    gz_status_t st;
    if (!x || !out || !refused) return GZ_ERR_ARGUMENT;
    *refused = 0;
    if (x->ended) { *refused = GZ_XE_REFUSED_STARTED; return GZ_OK; }               /* RULE-EXIT:VOID_END_ONCE */
    if ((st = ended_rec(x, GZ_XE_END_VOID_FUNDING, buf, sizeof buf, &r)) != GZ_OK || (st = save(out, &r, 1)) != GZ_OK)
        return st;
    return finish(x, GZ_XE_END_VOID_FUNDING, out);
}

/* A step goes with its anchor-only child as one package (action.h,
 * PACKAGES; the review of #104, M6): the program falls back to the two one
 * after the other where no server has a package endpoint. */
static gz_status_t send_step(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    const gz_xe_step_t *s = &x->plan.step[i];
    gz_status_t st;
    gz_action_t a;
    memcpy(x->work, s->tx, s->len);                /* the list copies them at once */
    memcpy(x->work + s->len, s->child, GZ_XE_CHILD_LEN);
    CLEAR(&a);
    a.kind = GZ_ACTION_BROADCAST_PACKAGE;
    a.u.broadcast_package.txs.data = x->work;
    a.u.broadcast_package.txs.len = (size_t)s->len + GZ_XE_CHILD_LEN;
    a.u.broadcast_package.parent_len = s->len;
    if ((st = add(out, &a)) != GZ_OK) return st;
    x->st[i].last_bcast = x->tip;
    x->st[i].bcast_known = 1;
    return GZ_OK;
}

/* A step's own transaction reported with 0 confirmations after a
 * confirmation, or reported gone from the chain and the mempools: a
 * reorganisation, the only way back to missing. */
static int own_reorged(const gz_xe_t *x, size_t node)
{
    const gz_xe_fact_t *f = &x->in[node], *t = &x->txw[node];
    if (f->known && f->conf == 0 && memcmp(f->spender, x->plan.node[node].txid, 32) == 0) return 1;
    if (!f->known && f->left) return 1;
    return f->failed && t->watched && t->known && t->conf == 0;
}

/* Bring step i's journaled state up to the chain's. */
static gz_status_t step_records(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    size_t node = x->plan.step[i].node;
    uint32_t c = node_conf(x, node), B = x->plan.c.B;
    gz_status_t st;
    uint8_t now = x->st[i].state;
    if (c >= B && now < GZ_XE_ST_BURIED) {
        if ((st = save_step(x, i, GZ_XE_ST_BURIED, x->in[node].height, out)) != GZ_OK) return st;
        return unwatch(x, K_ANCHOR, i, out);
    }
    if (c >= 1 && c < B && now < GZ_XE_ST_CONFIRMED)
        return save_step(x, i, GZ_XE_ST_CONFIRMED, x->in[node].height, out);
    if (c == 0 && now >= GZ_XE_ST_CONFIRMED && own_reorged(x, node)) {   /* never on absence alone */
        if ((st = save_step(x, i, GZ_XE_ST_SENT, x->tip, out)) != GZ_OK) return st;
        x->st[i].bcast_known = 0;
        return watch(x, K_ANCHOR, i, out);
    }
    return GZ_OK;
}

/* A refused spend: its exit_spend in a save of its own (once per txid), and
 * a notice; nothing is broadcast (FC-3). */
static gz_status_t spend_refused(gz_xe_t *x, uint8_t what, const uint8_t txid[32], uint64_t amount, uint64_t fee,
                                 uint64_t at_risk, const uint8_t *carries, gz_action_list_t *out)
{
    gz_status_t st;
    if (asked_before(x, txid)) return GZ_OK;
    if ((st = spend_note(x, what, txid, amount, fee, GZ_FC_ASK, at_risk, carries, out->count, out)) != GZ_OK)
        return st;
    return log_note(x, out, "exit_spend_asked");
}

/* Step i's package: what it pays out and its fee (its anchor to the miners).
 * A step that does not parse is recorded as costing everything. */
static void step_cost(gz_xe_t *x, size_t i, uint64_t *in, uint64_t *paid, uint64_t *fee)
{
    const gz_xe_step_t *s = &x->plan.step[i];
    *in = x->plan.node[s->node].in_amount;
    if (!pkg_paid(x, s->tx, s->len, *in, 1, paid)) { *paid = 0; *fee = UINT64_MAX; return; }
    *fee = *in - *paid;
}

/* ---- B0-15: a step's wallet child, a fresh txid every tip (exit.md 5.4 as reworked) ----
 * REPLACEMENT-CYCLING.md 7.3 (PR #333): no engine climbs. A member never
 * spends its own money against cycling (D-cycle-3, MT-81); the host's
 * climb, on its own coins under its operator's budget, is
 * gazpacho/exit_hostpath.h. What stays here, for any started plan whose
 * port has a `child`: at every tip a wallet child at the estimate, a fresh
 * txid, and at once on a seen eviction the incremental relay fee higher. */

/* The dearest package this engine sent step i in. */
static void pkg_sent(gz_xe_t *x, size_t i, uint64_t fee)
{
    if (fee != UINT64_MAX && fee > x->st[i].pkg_fee) x->st[i].pkg_fee = fee;
}

/* A started plan whose port can make a wallet child. */
static int pushes(const gz_xe_t *x)
{
    return x->port.child != NULL && x->started;
}

/* A signed transaction's vsize. */
static uint32_t tx_vsize(gz_xe_t *x, const uint8_t *tx, size_t len)
{
    size_t bl;
    int wit;
    if (!gz_xe_strip_witness(tx, len, x->work2, sizeof x->work2, &bl, &wit)) return (uint32_t)len;
    return (uint32_t)((bl * 3u + len + 3u) / 4u);
}

static int child_ours(const gz_xe_t *x, size_t i, const uint8_t txid[32])
{
    uint32_t n = x->dc[i].n_ring < GZ_XE_CHILD_RING ? x->dc[i].n_ring : GZ_XE_CHILD_RING;
    for (uint32_t k = 0; k < n; k++)
        if (memcmp(x->dc[i].ring_txid[k], txid, 32) == 0) return 1;
    return 0;
}

static void child_remember(gz_xe_t *x, size_t i, const uint8_t txid[32])
{
    if (child_ours(x, i, txid)) return;
    memcpy(x->dc[i].ring_txid[x->dc[i].n_ring % GZ_XE_CHILD_RING], txid, 32);
    x->dc[i].n_ring++;
}

/* The wallet child the port made, checked: version 3, lock time `lock`, the
 * step's anchor among its inputs, outputs worth anchor + coin - fee, at most
 * the 153 vB its fee was sized on. 1 and its txid and what it pays back, or 0. */
static int child_bytes_ok(gz_xe_t *x, size_t i, const uint8_t *tx, size_t len, uint32_t lock, uint64_t anchor,
                          uint64_t coin, uint64_t fee, uint8_t txid[32], uint64_t *back)
{
    gz_tx_info_t info;
    gz_outpoint_t ao;
    size_t bl, sl;
    int wit, found = 0;
    uint8_t want[36];
    uint64_t sum = 0, v;
    const uint8_t *script;
    if (tx_vsize(x, tx, len) > GZ_XC_CHILD_VSIZE) return 0;   /* the fee was sized on 153 vB (rev260a L5) */
    if (!gz_xe_strip_witness(tx, len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info)) return 0;
    if (info.version != 3 || info.locktime != lock || info.n_in < 2) return 0;
    outpoint_of(x, K_ANCHOR, i, &ao);
    op_bytes(&ao, want);
    for (size_t k = 0; k < info.n_in; k++) {
        const uint8_t *op;
        uint32_t seq;
        if (!gz_tx_input(x->work2, bl, &info, k, &op, &sl, &seq)) return 0;
        if (memcmp(op, want, 36) == 0) found = 1;
    }
    if (!found || anchor > UINT64_MAX - coin || anchor + coin < fee) return 0;
    for (size_t o = 0; o < info.n_out; o++) {
        if (!gz_tx_output(x->work2, bl, &info, o, &v, &script, &sl) || v > UINT64_MAX - sum) return 0;
        sum += v;
    }
    if (sum != anchor + coin - fee) return 0;
    gz_tx_txid(x->work2, bl, txid);
    *back = sum;
    return 1;
}

/* The step's anchor value: its last output's. */
static uint64_t anchor_value(gz_xe_t *x, size_t i)
{
    const gz_xe_step_t *s = &x->plan.step[i];
    gz_tx_info_t info;
    size_t bl, sl;
    int wit;
    uint64_t v = 0;
    const uint8_t *script;
    if (!gz_xe_strip_witness(s->tx, s->len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info)
        || info.n_out == 0 || !gz_tx_output(x->work2, bl, &info, info.n_out - 1u, &v, &script, &sl))
        return 0;
    return v;
}

/* The anchor-only child instead (no coin, locked, a child refused, or asked
 * of the person): once a tip, as with no child port; exit_child_none once. */
static gz_status_t child_fallback(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    gz_status_t st;
    if (!x->child_none_noted) {
        x->child_none_noted = 1;
        if ((st = log_note(x, out, "exit_child_none")) != GZ_OK) return st;
    }
    x->dc[i].pushed = 1;                           /* tried at this tip: the port is asked once a tip */
    x->dc[i].tip = x->tip;
    if (!x->st[i].bcast_known || x->st[i].last_bcast != x->tip) return send_step(x, i, out);
    return GZ_OK;
}

/* Step i with a wallet child (5.4 rules 1, 2, 3, 5 without the climb): at
 * each new tip a child at the estimate with a fresh txid, and at once on a
 * seen eviction the incremental relay fee higher, once a tip (D-cyc-10). */
static gz_status_t child_push(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    const gz_xe_plan_t *p = &x->plan;
    const gz_xe_step_t *s = &p->step[i];
    const gz_xe_node_t *nd = &p->node[s->node];
    const gz_xe_fact_t *af = &x->anchor[i];
    uint64_t in = nd->in_amount, outs, fp, anchor, coin = 0, fee, back = 0;
    uint32_t vs, est;
    const uint32_t lock = x->tip;
    int evicted, v;
    size_t len = 0;
    uint8_t txid[32];
    gz_status_t st;
    gz_action_t a;
    est = x->port.estimate ? x->port.estimate(x->port.ctx, p->c.A ? p->c.A : 1u) : 0;
    if (!pkg_paid(x, s->tx, s->len, in, 0, &outs) || !(anchor = anchor_value(x, i))) return child_fallback(x, i, out);
    fp = in - outs;                                /* the step's own fee, its anchor not counted */
    vs = tx_vsize(x, s->tx, s->len) + GZ_XC_CHILD_VSIZE;
    /* An eviction: the anchor spent in a mempool by a child that is not one
     * of ours (nor the anchor-only child), not yet pushed against. */
    evicted = x->dc[i].fee && af->known && af->conf == 0 && !child_ours(x, i, af->spender)
              && memcmp(af->spender, s->child_txid, 32) != 0 && memcmp(af->spender, x->dc[i].evicted, 32) != 0;
    if (x->dc[i].pushed && x->dc[i].tip == x->tip) {
        /* one push a tip, and one eviction push a tip (D-cyc-10) */
        if (!evicted || x->dc[i].evict_at == x->tip + 1u) return GZ_OK;
        x->dc[i].evict_at = x->tip + 1u;
        fee = gz_xc_evict_fee(x->dc[i].fee, GZ_XE_INCR_RELAY, GZ_XC_CHILD_VSIZE, UINT64_MAX);
    } else {
        fee = gz_xc_fee_at(gz_xc_start_rate(est), vs, fp);   /* the estimate, every block, never a climb */
    }
    if (evicted) memcpy(x->dc[i].evicted, af->spender, 32);
    /* one more try than children remembered: a fresh one is always found, however many starts or reorganisations came
     * back to this height (three tries left a block with nothing sent) */
    for (uint32_t round = 0; round <= GZ_XE_CHILD_RING; round++) {                    /* RULE-EXIT:CHILD_ALWAYS_FRESH */
        if (!x->port.child(x->port.ctx, x->scope, nd->txid, nd->n_out - 1u, anchor, fee, lock, x->child_buf,
                           sizeof x->child_buf, &len, &coin))
            return child_fallback(x, i, out);      /* no coin, or locked: an outcome */
        if (len > sizeof x->child_buf || !child_bytes_ok(x, i, x->child_buf, len, lock, anchor, coin, fee, txid, &back)) {
            x->port_refused++;                     /* the port got it wrong: counted, never sent */
            return child_fallback(x, i, out);
        }
        if (!child_ours(x, i, txid)) break;        /* a fresh txid (rule 1, rule 5) */
        if (round == GZ_XE_CHILD_RING) return GZ_ERR_BUG;
        fee++;                                     /* the same child at the same tip (a restart): one sat more
                                                      (D-rework260-5; a block back would be the last tip's) */
    }
    /* The child's fee comes from another wallet coin of the person, never
     * out of the step's own input (the node's input is other members' money
     * too), and a member's exit has no deadline (REPLACEMENT-CYCLING.md 1.2):
     * gain 0, so over the person's absolute cap it is asked, never sent
     * (feecap.h FC-3; rev260a H1, rev260b H1; D-rework260-6) */
    v = gz_fc_judge_bump(fp, fee, x->fee_cap, 0);
    if (v == GZ_FC_ASK) {
        /* past the person's fee cap: never sent; one record per step and
         * fee, never one a tip for a fresh txid (rev260b L2) */
        if (x->dc[i].asked_fee != fee) {
            x->dc[i].asked_fee = fee;
            if ((st = spend_note(x, GZ_XE_SPEND_CHILD, txid, back, gz_fc_package(fp, fee), GZ_FC_ASK, 0, nd->txid,
                                 out->count, out)) != GZ_OK
                || (st = log_note(x, out, "exit_spend_asked")) != GZ_OK)
                return st;
        }
        return child_fallback(x, i, out);
    }
    /* recorded before it is sent: a restart knows its children */
    if ((st = spend_note(x, GZ_XE_SPEND_CHILD, txid, back, gz_fc_package(fp, fee), v, 0, nd->txid, out->count, out))
        != GZ_OK)
        return st;
    child_remember(x, i, txid);
    memcpy(x->work, s->tx, s->len);
    memcpy(x->work + s->len, x->child_buf, len);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_BROADCAST_PACKAGE;
    a.u.broadcast_package.txs.data = x->work;
    a.u.broadcast_package.txs.len = (size_t)s->len + len;
    a.u.broadcast_package.parent_len = s->len;
    if ((st = add(out, &a)) != GZ_OK) return st;
    pkg_sent(x, i, gz_fc_package(fp, fee));
    x->dc[i].fee = fee;
    x->dc[i].tip = x->tip;
    x->dc[i].pushed = 1;
    x->st[i].last_bcast = x->tip;
    x->st[i].bcast_known = 1;
    return GZ_OK;
}

/* Step i is due: send it, or send it again at a new tip. This engine's first
 * send of it is judged by the fee cap: a tree step's fee was fixed at
 * signing, so it is never refused (FC-0), only recorded over the cap, at risk
 * its input. That exit_spend is also the mark that this engine sent the step
 * (`ours`): the state alone does not say it, as a reorganisation journals
 * `sent` for a step somebody else published. With a child port the step goes
 * with a wallet child instead (5.4). */
static gz_status_t step_due(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    gz_status_t st;
    if (!x->st[i].ours) {
        const uint8_t *txid = x->plan.node[x->plan.step[i].node].txid;
        uint64_t in, paid, fee;
        size_t at = out->count;                    /* a save of its own, or the step's record's */
        step_cost(x, i, &in, &paid, &fee);
        if (x->st[i].state == 0 && (st = save_step(x, i, GZ_XE_ST_SENT, x->tip, out)) != GZ_OK) return st;
        if ((st = spend_note(x, GZ_XE_SPEND_STEP, txid, paid, fee, gz_fc_judge_fixed(fee, x->fee_cap), in, NULL,
                             at, out)) != GZ_OK)
            return st;
        x->st[i].ours = 1;
        pkg_sent(x, i, fee);
        return pushes(x) ? child_push(x, i, out) : send_step(x, i, out);
    }
    if (pushes(x)) return child_push(x, i, out);
    if (!x->st[i].bcast_known || x->st[i].last_bcast != x->tip) return send_step(x, i, out);
    return GZ_OK;
}

/* The input of a node's watch failed: learn from its txid. *wait is 1
 * while the txid watch is being set. */
static gz_status_t failed_input(gz_xe_t *x, size_t node, int *wait, gz_action_list_t *out)
{
    gz_xe_fact_t *f = &x->in[node], *t = &x->txw[node];
    gz_status_t st;
    *wait = 1;
    if ((st = note_failed(x, f, out)) != GZ_OK) return st;
    if (!t->watched) return watch(x, K_TX, node, out);
    *wait = 0;                                     /* synced (decide waits for every watch) */
    return GZ_OK;
}

/* One unexplained_spend notice per step and incarnation (at_risk). */
static gz_status_t at_risk(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    if (x->st[i].at_risk) return GZ_OK;
    x->st[i].at_risk = 1;
    return log_note(x, out, "unexplained_spend at_risk");
}

/* Design 2 (DESIGN-2-BUILD 4.1, W1; rev158a L-1): the leaf transaction of a
 * member plan with no timeout on its path is first sent no earlier than
 * E - S_spare + B (sent at that tip, confirmed after it), so that a host
 * that returns cannot sweep the spare by its CSV leaf before the spare
 * payout is valid at E. 1: hold it now. */
static int leaf_wait_spare(const gz_xe_t *x, size_t i)
{
    const gz_xe_plan_t *p = &x->plan;
    const gz_xe_node_t *nd = &p->node[p->step[i].node];
    if (p->host || nd->kind != GZ_NODE_LEAF_STATE || nd->spare_csv == 0 || x->st[i].state != 0) return 0;
    for (size_t k = 0; k < p->n_nodes; k++)
        if (p->node[k].cltv != 0) return 0;                 /* design 1: its timeouts come first */
    return (int64_t)x->tip < (int64_t)p->end_height - (int64_t)nd->spare_csv + (int64_t)p->c.B;
}

/* The path's length, n steps of A blocks each, reaches E from here (6.3 step 0). */
static int within_path(const gz_xe_t *x, const gz_xe_plan_t *p)
{
    return (uint64_t)x->tip + (uint64_t)p->n_steps * p->c.A >= p->end_height;
}

/* An exit begun at or after E is the distribution (6.4), not the path. */
static int end_started(const gz_xe_t *x)
{
    return x->have_held && (x->reason == GZ_XE_WHY_PAYOUT || x->started_tip >= x->plan.end_height);
}

/* The tip is back below E after such a start: wait for E again, as before it
 * (6.1, 6.4: never the root kickoff to be paid), however far below: a source
 * far behind must not void the distribution, and the person may ask again
 * (gz_xe_begin). A deadline and the gate do not ask again, and their exit is
 * due before E: it waits only within the path's length of E (6.3 step 0);
 * farther back the tip that said E was wrong and the kickoff goes; while that
 * kickoff is in a mempool or on chain it is too late to wait: the path goes
 * on. One that nobody took, or that is gone, leaves the distribution valid. */
static int waits_end(const gz_xe_t *x)
{
    const gz_xe_plan_t *p = &x->plan;
    const gz_xe_fact_t *f = &x->in[0];
    if (!end_started(x) || x->tip >= p->end_height) return 0;
    if (x->st[0].ours && (node_conf(x, 0) || (f->known && memcmp(f->spender, p->node[0].txid, 32) == 0))) return 0;
    if (x->reason != GZ_XE_WHY_DEADLINE && x->reason != GZ_XE_WHY_GATE_FAILED) return 1;
    return within_path(x, p);
}

static gz_status_t decide_member(gz_xe_t *x, gz_action_list_t *out)
{
    const gz_xe_plan_t *p = &x->plan;
    gz_status_t st;
    size_t i;
    int wait;
    /* Design 2 from E: the payouts (exit.md 6.4), whatever started the exit (6.3 step 5). */
    if (x->have_held && x->tip >= p->end_height) return decide_payouts(x, out);
    for (i = 0; i < p->n_steps; i++)
        if ((st = step_records(x, i, out)) != GZ_OK) return st;
    for (i = 0; i < p->n_steps; i++)
        if (node_conf(x, p->step[i].node) == 0) break;
    if (i == p->n_steps) {
        /* Design 2 with the payouts held: not the end. The leaf's channel and
         * spare payouts go at E (exit.md 6.3 step 5, 6.4; decision 2b's claim
         * of the spare), else nobody claims the spare before the host's CSV
         * leaf (rev2nd193 M3). */
        if (x->st[i - 1].state == GZ_XE_ST_BURIED && node_conf(x, p->step[i - 1].node) >= p->c.B && !x->have_held)
            return end_exit(x, GZ_XE_END_TREE_PATH_DONE, out);
        return GZ_OK;
    }
    /* Nothing new below E; a step this engine sent itself goes on (never one
     * that only a reorganisation journaled `sent`: the host's). */
    if (waits_end(x) && (i == 0 || !x->st[i].ours)) return GZ_OK;       /* RULE-EXIT:WAITS_END */
    {
        size_t node = p->step[i].node;
        const gz_xe_fact_t *f = &x->in[node];
        if (f->failed) {                           /* spent long ago */
            if ((st = failed_input(x, node, &wait, out)) != GZ_OK || wait) return st;
            /* Its txid is not on chain: something else spent it, long ago, at
             * a height nobody can say. Below the funding output the only other
             * spend the member signed for is the host's timeout leaf, valid
             * only in a block above its height: once the tip has passed it,
             * the host's lawful sweep (S2), the end (audit A, M1). At or below
             * it, and for the funding (no host path): unexplained, at risk,
             * and the step is still sent (reviews of P4, M1). */
            if (p->node[node].cltv != 0 && x->tip > p->node[node].cltv) return end_exit(x, GZ_XE_END_HOST_TIMEOUT, out);
            if ((st = at_risk(x, i, out)) != GZ_OK) return st;
        } else if (f->known && f->conf >= 1 && memcmp(f->spender, p->node[node].txid, 32) != 0) {
            /* Taken by something else, buried: the host's sweep (S2) ends the
             * exit; anything else (S8) marks it at risk and the step is still
             * rebroadcast, free and harmless, and right if the view was wrong
             * (6.8; audit A, M1). */
            if (confs(x, f) >= p->c.B) {
                if (classify(x, K_IN, node, f) == GZ_XE_S2) return end_exit(x, GZ_XE_END_HOST_TIMEOUT, out);
                if ((st = at_risk(x, i, out)) != GZ_OK) return st;
            }
        }
    }
    if (leaf_wait_spare(x, i)) {
        if (x->st[i].spare_wait) return GZ_OK;
        x->st[i].spare_wait = 1;
        return log_note(x, out, "exit_leaf_wait_spare");
    }
    if ((st = step_due(x, i, out)) != GZ_OK) return st;
    {
        uint32_t d = (uint32_t)p->n_steps - 2u;
        int64_t due = gz_exit_step_due((int64_t)p->end_height, d, (uint32_t)i, d + 3u, &p->c);
        if ((int64_t)x->tip > due && !x->st[i].late) {
            x->st[i].late = 1;
            return log_note(x, out, "exit_step_late");
        }
    }
    return GZ_OK;
}

static int owed_below(const gz_xe_plan_t *p, uint32_t first, uint32_t count)
{
    for (uint32_t m = first; m < first + count && m < GZ_TREE_MAX_MEMBERS; m++)
        if (p->owed[m / 8] & (1u << (m % 8))) return 1;
    return 0;
}

static int in_sweep(const gz_xe_t *x, const gz_outpoint_t *o)
{
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++) {
        const gz_xe_sweep_t *s = &x->sweep[k];
        if (!s->used) continue;
        for (size_t j = 0; j < s->n_in; j++)
            if (same_op(&s->in[j], o)) return 1;
    }
    return 0;
}

/* Free of any spender that counts: unspent, or spent only in a mempool by
 * something that is neither the output's own tree transaction nor a live
 * sweep of ours. A failed watch is spent (6.8). */
static int sweepable(const gz_xe_t *x, const gz_xe_fact_t *f, const uint8_t *own_txid)
{
    if (!f->watched || !f->synced || f->failed) return 0;
    if (!f->known) return 1;
    if (f->conf != 0) return 0;
    if (own_txid && memcmp(f->spender, own_txid, 32) == 0) return 0;
    return !our_sweep(x, f->spender);
}

/* Every input of a segwit transaction carries a witness of at least one item. */
static int all_witnessed(const uint8_t *tx, size_t len)
{
    size_t at = 6;
    uint64_t n_in, n_out, v, items;
    if (len < 10 || tx[4] != 0 || tx[5] != 1) return 0;
    if (!varint(tx, len, &at, &n_in)) return 0;
    for (uint64_t i = 0; i < n_in; i++)
        if (!skip(len, &at, 36) || !varint(tx, len, &at, &v) || !skip(len, &at, v) || !skip(len, &at, 4)) return 0;
    if (!varint(tx, len, &at, &n_out)) return 0;
    for (uint64_t i = 0; i < n_out; i++)
        if (!skip(len, &at, 8) || !varint(tx, len, &at, &v) || !skip(len, &at, v)) return 0;
    for (uint64_t i = 0; i < n_in; i++) {
        if (!varint(tx, len, &at, &items) || items == 0) return 0;
        for (uint64_t k = 0; k < items; k++)
            if (!varint(tx, len, &at, &v) || !skip(len, &at, v)) return 0;
    }
    return len - at == 4;
}

/* Read a sweep's inputs; check them against `want` when given (6.8). */
static int sweep_parse(const uint8_t *tx, size_t len, uint8_t *work, size_t cap, gz_xe_sweep_t *s,
                       const gz_xe_sweep_in_t *want, size_t n_want, uint32_t locktime)
{
    size_t bl, sl;
    int wit;
    gz_tx_info_t info;
    const uint8_t *op;
    uint32_t seq;
    uint8_t b[36];
    if (len > GZ_XE_MAX_SWEEP || !gz_xe_strip_witness(tx, len, work, cap, &bl, &wit) || !wit) return 0;
    if (!all_witnessed(tx, len)) return 0;
    if (!gz_tx_parse(work, bl, &info) || info.n_in == 0 || info.n_in > GZ_XE_MAX_SWEEP_IN) return 0;
    if (want && (info.n_in != n_want || info.locktime != locktime || info.version < 2)) return 0;
    for (size_t k = 0; k < info.n_in; k++) {
        if (!gz_tx_input(work, bl, &info, k, &op, &sl, &seq)) return 0;
        s->in[k].vout = (uint32_t)op[32] | (uint32_t)op[33] << 8 | (uint32_t)op[34] << 16 | (uint32_t)op[35] << 24;
        memcpy(s->in[k].txid, op, 32);
        if (want) {
            op_bytes(&want[k].outpoint, b);
            if (memcmp(op, b, 36) != 0 || sl != 0) return 0;
            /* A spare input carries its delay; every other input a sequence with
             * bit 31 set (no relative lock) and below 0xffffffff (the lock time
             * binds): review A of #104, N4. */
            if (want[k].csv ? seq != want[k].csv : (seq == 0xffffffffu || !(seq & 0x80000000u))) return 0;
        }
    }
    s->n_in = (uint16_t)info.n_in;
    gz_tx_txid(work, bl, s->txid);
    memcpy(s->tx, tx, len);
    s->len = (uint16_t)len;
    return 1;
}

static gz_xe_sweep_t *sweep_slot(gz_xe_t *x)
{
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
        if (!x->sweep[k].used) return &x->sweep[k];
    return NULL;
}

/* The fee hold of a sweepable outpoint (a tree input, a channel output or a
 * spare), or NULL (an anchor, the funding's own fact is node 0's input). */
static gz_xe_hold_t *hold_of(gz_xe_t *x, const gz_outpoint_t *o)
{
    int kind;
    size_t idx;
    if (!find_fact(x, o, &kind, &idx)) return NULL;
    switch (kind) {
    case K_IN: return idx == 0 ? NULL : &x->hold_in[idx];
    case K_CHAN: return &x->hold_chan[idx];
    case K_SPARE: return &x->hold_spare[idx];
    default: return NULL;
    }
}

/* A fee retirement (6.8): one more for every input of `s`, counted per
 * outpoint, not per input set. 1 when one of them is now held. */
static int count_fee(gz_xe_t *x, const gz_xe_sweep_t *s)
{
    int held = 0;
    for (size_t j = 0; j < s->n_in; j++) {
        gz_xe_hold_t *h = hold_of(x, &s->in[j]);
        if (!h) continue;
        if (h->fee_count < GZ_XE_FEE_HOLD) h->fee_count++;
        if (h->fee_count >= GZ_XE_FEE_HOLD) held = 1;
    }
    return held;
}

/* A sweep settled, dead or retired: saved, then its slot and inputs free. */
static gz_status_t sweep_done(gz_xe_t *x, gz_xe_sweep_t *s, uint8_t how, gz_action_list_t *out)
{
    uint8_t buf[96];
    enc_t e = { buf, sizeof buf, 0, GZ_OK };
    gz_record_t r;
    gz_status_t st;
    put(&e, F_SCOPE, x->scope, 32);
    put(&e, SD_TXID, s->txid, 32);
    put_u8(&e, SD_HOW, how);
    put_u32(&e, SD_TIP, x->tip);
    put_u8(&e, SD_FEE, s->fee_refused ? 1 : 0);
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_SWEEP_DONE;
    r.bytes.data = buf;
    r.bytes.len = e.at;
    if ((st = save(out, &r, 1)) != GZ_OK) return st;
    remember_old(x, s->txid);
    memset(s, 0, sizeof *s);
    if (how == GZ_XE_SWEEP_DEAD) return log_note(x, out, "host_sweep_dead");
    if (how == GZ_XE_SWEEP_RETIRED || how == GZ_XE_SWEEP_HELD) return log_note(x, out, "host_sweep_retired");
    return GZ_OK;
}

/* Unseen for SWEEP_LIFE tips: retired. After fee refusals its inputs count
 * one more fee retirement each, and one that reaches the hold is held. */
static gz_status_t retire(gz_xe_t *x, gz_xe_sweep_t *s, gz_action_list_t *out)
{
    int held = s->fee_refused ? count_fee(x, s) : 0;
    gz_status_t st;
    if ((st = sweep_done(x, s, held ? GZ_XE_SWEEP_HELD : GZ_XE_SWEEP_RETIRED, out)) != GZ_OK) return st;
    return held ? log_note(x, out, "host_sweep_below_floor") : GZ_OK;
}

/* What a sweep the cap refused was made of (FNV-1a over its inputs, the rate and the cap): the same
 * candidates at the same rate under the same cap would be refused again, so they are not offered to the
 * port (and its signer) again (revfca L-1). */
static uint64_t sweep_key(const gz_xe_t *x, const gz_xe_sweep_in_t *c, size_t n, uint32_t rate)
{
    uint64_t h = 1469598103934665603ull;
    uint8_t b[8];
    for (size_t k = 0; k < n; k++) {
        for (size_t i = 0; i < 32; i++) h = (h ^ c[k].outpoint.txid[i]) * 1099511628211ull;
        gz_put_u32(b, c[k].outpoint.vout);
        for (size_t i = 0; i < 4; i++) h = (h ^ b[i]) * 1099511628211ull;
    }
    gz_put_u32(b, rate);
    for (size_t i = 0; i < 4; i++) h = (h ^ b[i]) * 1099511628211ull;
    gz_put_u64(b, x->fee_cap);
    for (size_t i = 0; i < 8; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

static gz_status_t new_sweep(gz_xe_t *x, gz_xe_sweep_t *s, const gz_xe_sweep_in_t *c, size_t n, uint32_t rate,
                             gz_action_list_t *out)
{
    uint32_t lock = 0;
    size_t len = 0;
    gz_status_t st;
    uint64_t in = 0, paid, fee, key;
    int v;
    enc_t e = { x->rec, sizeof x->rec, 0, GZ_OK };
    gz_record_t r;
    x->port_tip = x->tip;                          /* once per tip (6.8) */
    x->port_tip_known = 1;
    if (!x->port.sweep) return GZ_OK;
    for (size_t k = 0; k < n; k++)
        if (c[k].lock > lock) lock = c[k].lock;
    key = sweep_key(x, c, n, rate);
    if (x->sweep_asked && x->sweep_asked_key == key) return GZ_OK;   /* refused as it stands: not signed again */
    memset(s, 0, sizeof *s);
    if (!x->port.sweep(x->port.ctx, x->scope, c, n, lock, rate, x->work, sizeof x->work, &len) || len > sizeof x->work) {
        x->port_refused++;
        return GZ_OK;
    }
    if (!sweep_parse(x->work, len, x->work2, sizeof x->work2, s, c, n, lock)) {
        memset(s, 0, sizeof *s);
        x->port_refused++;
        return GZ_OK;
    }
    /* B0-10: the sweep's fee by the cap. Its fee is chosen now (the rate), and losing a race to a member's
     * late tree transaction only delays the host: the money exits along the tree to its owners (revfca
     * L-1). So it is not deadline-bound: over the cap it is refused and asked (FC-3), its inputs left
     * free, and the same candidates at the same rate and cap are not offered to the port again. */
    for (size_t k = 0; k < n; k++) {
        if (c[k].amount > UINT64_MAX - in) { in = UINT64_MAX; break; }
        in += c[k].amount;
    }
    if (!pkg_paid(x, s->tx, s->len, in, 0, &paid)) { paid = 0; fee = UINT64_MAX; }
    else fee = in - paid;
    if ((v = gz_fc_judge(fee, x->fee_cap, 0, 0)) == GZ_FC_ASK) {
        uint8_t txid[32];
        memcpy(txid, s->txid, 32);
        memset(s, 0, sizeof *s);
        x->sweep_asked = 1;
        x->sweep_asked_key = key;
        return spend_refused(x, GZ_XE_SPEND_SWEEP, txid, paid, fee, 0, NULL, out);
    }
    put(&e, F_SCOPE, x->scope, 32);
    put(&e, SW_TXID, s->txid, 32);
    put(&e, SW_TX, s->tx, s->len);
    put_u32(&e, SW_TIP, x->tip);
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_SWEEP;
    r.bytes.data = x->rec;
    r.bytes.len = e.at;
    if ((st = save(out, &r, 1)) != GZ_OK) return st;
    x->sweep_asked = 0;
    if ((st = spend_note(x, GZ_XE_SPEND_SWEEP, s->txid, paid, fee, v, 0, NULL, out->count - 1u, out)) != GZ_OK)
        return st;
    s->used = 1;
    s->born_tip = x->tip;
    s->last_seen = x->tip;
    if ((st = broadcast(out, s->tx, s->len)) != GZ_OK) return st;
    s->last_bcast = x->tip;
    s->bcast_known = 1;
    s->fee_refused = 0;                            /* judged by its last broadcast's result */
    return GZ_OK;
}

/* Every live sweep: settled, dead, retired, or sent again at a new tip. */
static gz_status_t tend_sweeps(gz_xe_t *x, gz_action_list_t *out)
{
    uint32_t B = x->plan.c.B;
    gz_status_t st;
    int kind;
    size_t idx;
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++) {
        gz_xe_sweep_t *s = &x->sweep[k];
        int dead = 0, settled = 1;
        if (!s->used) continue;
        for (size_t j = 0; j < s->n_in; j++) {
            const gz_xe_fact_t *f = find_fact(x, &s->in[j], &kind, &idx);
            int ours = f && f->known && memcmp(f->spender, s->txid, 32) == 0;
            if (ours) {                            /* seen: in a block now, or in a mempool when reported */
                uint32_t seen = f->conf ? x->tip : f->zero_known ? f->zero_tip : s->last_seen;
                if (seen > s->last_seen) s->last_seen = seen;
            }
            if (!f || f->failed || (f->known && !ours && confs(x, f) >= B)) dead = 1;
            if (!(ours && confs(x, f) >= B)) settled = 0;
        }
        if (dead) { if ((st = sweep_done(x, s, GZ_XE_SWEEP_DEAD, out)) != GZ_OK) return st; continue; }
        if (settled) { if ((st = sweep_done(x, s, GZ_XE_SWEEP_SETTLED, out)) != GZ_OK) return st; continue; }
        if (x->tip >= s->last_seen + GZ_XE_SWEEP_LIFE) {
            if ((st = retire(x, s, out)) != GZ_OK) return st;
            continue;
        }
        if (!s->bcast_known || s->last_bcast != x->tip) {
            if ((st = broadcast(out, s->tx, s->len)) != GZ_OK) return st;
            s->last_bcast = x->tip;
            s->bcast_known = 1;
            s->fee_refused = 0;
        }
    }
    return GZ_OK;
}

/* ---- the due test: one function, the engine's and the preview's (D6) ---- */

/* What a decision sees of the chain: the engine's facts, or the preview's
 * model of a later tip. `conf`: confirmations of node n's own transaction at
 * `tip`; `free`: output (kind, n) is spendable by a sweep and in no live (or
 * scheduled) sweep. */
typedef struct due_view {
    const gz_xe_plan_t *p;
    const gz_xe_hold_t *hold[3];               /* K_IN, K_CHAN, K_SPARE */
    uint32_t tip, rate;
    uint32_t (*conf)(const struct due_view *v, size_t n);
    int (*free)(const struct due_view *v, int kind, size_t n, const gz_outpoint_t *o);
    const void *ctx;
} due_view_t;

static const gz_xe_hold_t *hold_at(const due_view_t *v, int kind, size_t n)
{
    return &v->hold[kind - K_IN][n];
}

/* Output (kind, n) is due for the sweep at v->tip (6.8; H15): its timeout
 * has passed (a tree input from tip cltv once its parent is confirmed, a
 * confirmed leaf's channel output from its own host-leaf height, its spare
 * at spare_csv confirmations), nobody below it is owed (the spare has no
 * owed check, INTERIM), it is not held below the floor, and it is free. */
static int due_out(const due_view_t *v, int kind, size_t n, gz_outpoint_t *o)
{
    const gz_xe_plan_t *p = v->p;
    const gz_xe_node_t *nd = &p->node[n];
    uint32_t c;
    if (kind == K_IN) {
        if (nd->parent == GZ_XE_FUNDING || v->conf(v, nd->parent) == 0) return 0;
        if (nd->cltv == 0 || v->tip < nd->cltv || owed_below(p, nd->first, nd->count)) return 0;
        input_of(p, n, o);
    } else {
        if (nd->kind != GZ_NODE_LEAF_STATE || (c = v->conf(v, n)) == 0) return 0;
        if (kind == K_CHAN) {
            if (nd->chan_cltv == 0 || v->tip < nd->chan_cltv || owed_below(p, nd->first, 1)) return 0;
        } else if (nd->spare_csv == 0 || c < nd->spare_csv) {
            return 0;
        }
        memcpy(o->txid, nd->txid, 32);
        o->vout = kind == K_SPARE ? 1 : 0;
    }
    if (hold_at(v, kind, n)->fee_count >= GZ_XE_FEE_HOLD) return 0;
    return v->free(v, kind, n, o);
}

static uint32_t rate_of(const due_view_t *v, int kind, size_t n)
{
    uint32_t r = hold_at(v, kind, n)->rate;
    return r ? r : v->rate;
}

static void add_due(const due_view_t *v, int kind, size_t n, gz_xe_sweep_in_t *cand, size_t *n_c, uint32_t *rate)
{
    const gz_xe_node_t *nd = &v->p->node[n];
    gz_xe_sweep_in_t *c = &cand[*n_c];
    gz_outpoint_t o;
    uint32_t r;
    if (!due_out(v, kind, n, &o)) return;
    r = rate_of(v, kind, n);
    if (*n_c && r != *rate) return;                /* another rate: the next tip */
    *rate = r;
    memset(c, 0, sizeof *c);
    c->outpoint = o;
    c->node = (uint16_t)n;
    c->what = kind == K_IN ? GZ_XE_OUT_INPUT : kind == K_CHAN ? GZ_XE_OUT_CHANNEL : GZ_XE_OUT_SPARE;
    c->amount = kind == K_IN ? nd->in_amount : kind == K_CHAN ? nd->chan_amount : nd->spare_amount;
    c->lock = kind == K_IN ? nd->cltv : kind == K_CHAN ? nd->chan_cltv : 0;
    c->csv = kind == K_SPARE ? nd->spare_csv : 0;
    (*n_c)++;
}

/* Every output due at v->tip, in the engine's order (tree inputs, then each
 * leaf's channel output and spare), at most 32, all at one rate (the
 * first's; an output due at another rate waits for the next tip). None
 * unless the profile is INTERIM, tested before any cltv (6.8). Each
 * parent's children are found by scanning every node: O(N) per tip. */
static size_t due_set(const due_view_t *v, gz_xe_sweep_in_t *cand, uint32_t *rate)
{
    const gz_xe_plan_t *p = v->p;
    size_t n_c = 0;
    *rate = 0;
    if (p->profile != GZ_XE_PROFILE_INTERIM) return 0;
    for (size_t n = 1; n < p->n_nodes && n_c < GZ_XE_MAX_SWEEP_IN; n++) add_due(v, K_IN, n, cand, &n_c, rate);
    for (size_t n = 0; n < p->n_nodes && n_c < GZ_XE_MAX_SWEEP_IN; n++) {
        add_due(v, K_CHAN, n, cand, &n_c, rate);
        if (n_c < GZ_XE_MAX_SWEEP_IN) add_due(v, K_SPARE, n, cand, &n_c, rate);
    }
    return n_c;
}

static uint32_t eng_conf(const due_view_t *v, size_t n)
{
    return node_conf((const gz_xe_t *)v->ctx, n);
}

static int eng_free(const due_view_t *v, int kind, size_t n, const gz_outpoint_t *o)
{
    const gz_xe_t *x = v->ctx;
    const gz_xe_fact_t *f = kind == K_IN ? &x->in[n] : kind == K_CHAN ? &x->chan[n] : &x->spare[n];
    return sweepable(x, f, kind == K_IN ? x->plan.node[n].txid : NULL) && !in_sweep(x, o);
}

static void view_init(const gz_xe_t *x, due_view_t *v)
{
    v->p = &x->plan;
    v->hold[0] = x->hold_in;
    v->hold[1] = x->hold_chan;
    v->hold[2] = x->hold_spare;
    v->tip = x->tip;
    v->rate = x->rate;
    v->conf = eng_conf;
    v->free = eng_free;
    v->ctx = x;
}

/* What is due now: one sweep, once per tip. */
static gz_status_t offer(gz_xe_t *x, gz_action_list_t *out)
{
    due_view_t v;
    gz_xe_sweep_t *s;
    size_t n_c;
    uint32_t rate;
    if (x->port_tip_known && x->port_tip == x->tip) return GZ_OK;
    view_init(x, &v);
    if (!(n_c = due_set(&v, x->cand, &rate))) return GZ_OK;
    if (!(s = sweep_slot(x))) {
        if (x->slot_tip_known && x->slot_tip == x->tip) return GZ_OK;
        x->slot_tip = x->tip;
        x->slot_tip_known = 1;
        return log_note(x, out, "host_sweep_no_slot");
    }
    return new_sweep(x, s, x->cand, n_c, rate, out);
}

static gz_status_t decide_host(gz_xe_t *x, gz_action_list_t *out)
{
    const gz_xe_plan_t *p = &x->plan;
    uint32_t B = p->c.B;
    gz_status_t st;
    int added = 0, wait;

    if ((st = step_records(x, 0, out)) != GZ_OK) return st;
    if (node_conf(x, 0) == 0) {
        const gz_xe_fact_t *f = &x->in[0];
        if (f->failed) {                           /* the funding spent long ago */
            if ((st = failed_input(x, 0, &wait, out)) != GZ_OK || wait) return st;
            return end_exit(x, GZ_XE_END_FUNDING_SPENT, out);
        }
        if (f->known && f->conf >= 1) {           /* the funding went elsewhere (S8) */
            if (confs(x, f) >= B) return end_exit(x, GZ_XE_END_FUNDING_SPENT, out);
            return GZ_OK;
        }
        return step_due(x, 0, out);
    }

    /* The frontier: the outputs of every confirmed tree transaction, and the
     * txid of every child whose input's watch failed. */
    for (size_t n = 0; n < p->n_nodes; n++) {
        if (node_conf(x, n) == 0) continue;
        for (size_t c = n + 1; c < p->n_nodes; c++) {
            if (p->node[c].parent != n) continue;
            if (!x->in[c].watched) {
                if ((st = watch(x, K_IN, c, out)) != GZ_OK) return st;
                added = 1;
            } else if (x->in[c].failed && !x->txw[c].watched) {
                if ((st = note_failed(x, &x->in[c], out)) != GZ_OK || (st = watch(x, K_TX, c, out)) != GZ_OK) return st;
                added = 1;
            }
        }
        if (p->node[n].kind == GZ_NODE_LEAF_STATE && (!x->chan[n].watched || !x->spare[n].watched)) {
            if ((st = watch(x, K_CHAN, n, out)) != GZ_OK || (st = watch(x, K_SPARE, n, out)) != GZ_OK) return st;
            added = 1;
        }
    }
    for (size_t n = 0; n < p->n_nodes; n++) {     /* a leaf output's failed watch: noted */
        if (x->chan[n].failed && (st = note_failed(x, &x->chan[n], out)) != GZ_OK) return st;
        if (x->spare[n].failed && (st = note_failed(x, &x->spare[n], out)) != GZ_OK) return st;
    }
    if (added) return GZ_OK;                       /* their answers first */

    if ((st = tend_sweeps(x, out)) != GZ_OK) return st;
    if ((st = offer(x, out)) != GZ_OK) return st;

    /* The end: the root buried and every output watched spent and buried
     * (a failed watch: spent long ago). */
    if (node_conf(x, 0) < B) return GZ_OK;
    for (size_t n = 0; n < p->n_nodes; n++) {
        const gz_xe_fact_t *fs[3];
        fs[0] = &x->in[n]; fs[1] = &x->chan[n]; fs[2] = &x->spare[n];
        for (size_t k = 0; k < 3; k++)
            if (fs[k]->watched && !fs[k]->failed && !(fs[k]->known && confs(x, fs[k]) >= B)) return GZ_OK;
    }
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
        if (x->sweep[k].used) return GZ_OK;
    return end_exit(x, GZ_XE_END_HOST_RECOVERED, out);
}

/* A spend seen only in a mempool for GZ_XE_STALE_TIPS tips is asked about
 * again: a spender that vanishes is never reported (action.h). */
static gz_status_t refresh_stale(gz_xe_t *x, int *again, gz_action_list_t *out)
{
    static const int kinds[] = { K_IN, K_CHAN, K_SPARE, K_TX, K_ANCHOR };
    gz_status_t st;
    *again = 0;
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
        size_t n = kinds[k] == K_ANCHOR ? x->plan.n_steps : x->plan.n_nodes;
        for (size_t i = 0; i < n; i++) {
            gz_xe_fact_t *f = fact_of(x, kinds[k], i);
            if (!f->watched || !f->known) continue;
            if (!f->doubt) {
                if (f->conf != 0 || !f->zero_known) continue;
                if (x->tip < f->zero_tip + GZ_XE_STALE_TIPS) continue;
            }
            if ((st = set_watch(x, kinds[k], i, 1, out)) != GZ_OK) return st;
            *again = 1;
        }
    }
    return GZ_OK;
}

static gz_status_t start(gz_xe_t *x, const gz_xe_plan_t *plan, uint8_t reason, uint32_t rate, gz_action_list_t *out);

static uint32_t auto_rate(const gz_xe_t *x)
{
    uint32_t r = x->port.fee_rate ? x->port.fee_rate(x->port.ctx) : 0;
    return r ? r : GZ_XE_RATE_DEFAULT;
}

uint32_t gz_xe_auto_begin(const gz_xe_plan_t *p)
{
    uint32_t m = 0;
    if (!p || !p->host) return 0;
    for (size_t n = 1; n < p->n_nodes && n < GZ_XE_MAX_NODES; n++)
        if (p->node[n].parent == 0 && p->node[n].cltv != 0 && (m == 0 || p->node[n].cltv < m)) m = p->node[n].cltv;
    if (m == 0) return 0;
    return m > p->c.A ? m - p->c.A : 1;
}

/* A host plan held, not started (6.8, "The automatic start"), on a synced
 * tip with its funding watch answered. The profile first, then the chain. */
static gz_status_t decide_planned(gz_xe_t *x, gz_action_list_t *out)
{
    const gz_xe_plan_t *p = &x->plan;
    gz_xe_fact_t *f = &x->in[0], *t = &x->txw[0];
    uint32_t ab;
    gz_status_t st;
    if (p->profile != GZ_XE_PROFILE_INTERIM) return GZ_OK;              /* never starts */
    if (!f->watched || !f->synced) return GZ_OK;                        /* nothing on absence alone */
    if (f->failed) {
        /* Spent deeper than the view follows: never read as unspent. The
         * root kickoff's own txid says by what (D36). */
        if (!t->watched) {
            if ((st = note_failed(x, f, out)) != GZ_OK) return st;
            return watch(x, K_TX, 0, out);
        }
        if (t->failed || (t->known && confs(x, t) >= 1)) return start(x, NULL, GZ_XE_WHY_HOST_AUTO, auto_rate(x), out);
        /* Synced with no confirmation: another spender, at least B deep. */
        return end_planned(x, auto_rate(x), out);
    }
    if (f->known && f->conf >= 1) {
        if (memcmp(f->spender, p->node[0].txid, 32) == 0)              /* the second rule */
            return start(x, NULL, GZ_XE_WHY_HOST_AUTO, auto_rate(x), out);
        if (confs(x, f) >= p->c.B) return end_planned(x, auto_rate(x), out);
        return GZ_OK;                                                   /* another spender, not yet B deep */
    }
    ab = gz_xe_auto_begin(p);
    if (ab != 0 && x->tip >= ab) return start(x, NULL, GZ_XE_WHY_HOST_AUTO, auto_rate(x), out);   /* the first rule */
    return GZ_OK;
}

static gz_status_t decide(gz_xe_t *x, gz_action_list_t *out)
{
    gz_status_t st;
    int again;
    if (!x->have_plan || x->ended || !x->tip_known || !x->tip_synced) return GZ_OK;
    if (x->plan.solo) return decide_solo(x, out);
    if (x->n_unsynced) return GZ_OK;
    if (!x->started && !x->plan.host) return decide_planned_member(x, out);
    if ((st = refresh_stale(x, &again, out)) != GZ_OK || again) return st;
    if ((st = classify_all(x, out)) != GZ_OK) return st;
    if (!x->started) return decide_planned(x, out);
    return x->plan.host ? decide_host(x, out) : decide_member(x, out);
}

static gz_status_t set_watches(gz_xe_t *x, gz_action_list_t *out)
{
    gz_status_t st;
    int kind;
    size_t idx;
    if (x->plan.host) {
        if ((st = watch(x, K_IN, 0, out)) != GZ_OK) return st;
        if (x->st[0].state != GZ_XE_ST_BURIED && (st = watch(x, K_ANCHOR, 0, out)) != GZ_OK) return st;
        for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++) {
            const gz_xe_sweep_t *s = &x->sweep[k];
            if (!s->used) continue;
            for (size_t j = 0; j < s->n_in; j++) {
                if (find_fact(x, &s->in[j], &kind, &idx) && (st = watch(x, kind, idx, out)) != GZ_OK) return st;
            }
        }
        return GZ_OK;
    }
    if (x->plan.solo) {                            /* every output on the payout path; the anchors only when steps are sent */
        for (size_t i = 0; i < x->plan.n_nodes; i++)
            if ((st = watch(x, K_IN, i, out)) != GZ_OK) return st;
        for (size_t i = 0; i < x->plan.n_steps && !end_started(x); i++)
            if (x->st[i].state != GZ_XE_ST_BURIED && (st = watch(x, K_ANCHOR, i, out)) != GZ_OK) return st;
        return watch(x, K_CHAN, x->plan.n_nodes - 1u, out);
    }
    for (size_t i = 0; i < x->plan.n_steps; i++) {
        if ((st = watch(x, K_IN, x->plan.step[i].node, out)) != GZ_OK) return st;
        if (x->st[i].state != GZ_XE_ST_BURIED && (st = watch(x, K_ANCHOR, i, out)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* Hold `plan` and append its exit_plan record to `r` (in x->scratch). */
static gz_status_t hold_plan(gz_xe_t *x, const gz_xe_plan_t *plan, gz_record_t *r, size_t *used)
{
    gz_status_t st;
    size_t n;
    x->plan = *plan;
    derive_children(&x->plan);
    n = enc_plan(&x->plan, x->scratch, sizeof x->scratch, &st);
    if (st != GZ_OK) return st;
    r->type = GZ_XE_REC_PLAN;
    r->bytes.data = x->scratch;
    r->bytes.len = n;
    *used = n;
    x->have_plan = 1;
    return GZ_OK;
}

static int plan_refusal(const gz_xe_t *x, const gz_xe_plan_t *plan)
{
    if (plan && memcmp(plan->scope, x->scope, 32) != 0) return GZ_XE_REFUSED_SCOPE;
    if (x->started || x->ended) return GZ_XE_REFUSED_STARTED;
    return 0;
}

/* A new plan after the payouts are held must be their path's, as the load
 * requires (rev2nd193 M2b): otherwise refused, the held plan kept. */
static int plan_held_refusal(const gz_xe_t *x, const gz_xe_plan_t *plan)
{
    if (plan && x->have_held && !held_fits_plan(x, plan, &x->held)) return GZ_XE_REFUSED_PAYOUTS;
    return 0;
}

gz_status_t gz_xe_set_plan(gz_xe_t *x, const gz_xe_plan_t *plan, gz_action_list_t *out, int *refused)
{
    gz_record_t r;
    gz_status_t st;
    size_t n;
    if (!x || !plan || !out || !refused) return GZ_ERR_ARGUMENT;
    if ((*refused = plan_refusal(x, plan)) != 0) return GZ_OK;
    if (!plan_check(plan)) return GZ_ERR_ARGUMENT;              /* not a plan from gz_xe_plan_* */
    if (plan->solo && !x->solo) { *refused = GZ_XE_REFUSED_SOLO; return GZ_OK; }            /* RULE-EXIT:SOLO_ON */
    if (plan->host && plan->profile != GZ_XE_PROFILE_INTERIM) { *refused = GZ_XE_REFUSED_PROFILE; return GZ_OK; }
    if ((*refused = plan_held_refusal(x, plan)) != 0) return GZ_OK;
    if ((st = hold_plan(x, plan, &r, &n)) != GZ_OK) return st;
    if (x->have_held && !solo_ready(x)) return GZ_ERR_BUG;
    if ((st = save(out, &r, 1)) != GZ_OK) return st;
    /* The planned host engine's one watch: the funding outpoint (D1, D36). */
    return plan->host ? watch(x, K_IN, 0, out) : GZ_OK;
}

static void mark_block(const gz_xe_t *x, gz_xe_block_t *b);

/* Save exit_started (with the plan, when given), then watch and decide. */
static gz_status_t start(gz_xe_t *x, const gz_xe_plan_t *plan, uint8_t reason, uint32_t rate, gz_action_list_t *out)
{
    gz_record_t r[2];
    gz_status_t st;
    size_t n1 = 0, k = 0;
    if (plan && (st = hold_plan(x, plan, &r[k++], &n1)) != GZ_OK) return st;
    if ((st = started_rec(x, reason, rate, x->scratch + n1, sizeof x->scratch - n1, &r[k++])) != GZ_OK) return st;
    if ((st = save(out, r, k)) != GZ_OK) return st;
    x->started = 1;
    x->started_tip = x->tip;
    x->reason = reason;
    x->rate = x->plan.host ? rate : 0;
    if (x->plan.solo) mark_block(x, &x->solo->asked);          /* the watches set now: their answers are due in this block */
    if ((st = set_watches(x, out)) != GZ_OK) return st;
    return decide(x, out);
}

/* An exit begun at or after E, the tip `tip` now below it: the person, a
 * deadline or the gate may still ask for the path (a second exit_started). */
static int may_begin_again(const gz_xe_t *x, uint8_t reason, uint32_t tip)
{
    return x->started && !x->ended && end_started(x) && reason != GZ_XE_WHY_PAYOUT && tip < x->plan.end_height;
}

/* The reason of a begin the person confirms now, for the path as it is. */
#define PERSON_NOW (GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED)

/* Too near E to begin with plan `p` (exit.md 6.3 step 0): below E within the path's length of it the root kickoff would
 * void the distribution, which pays every member, for a payout that is valid some blocks later. Every begin is judged
 * here but the one the person confirms now; one of an exit begun at or after E only at a tip answered whole (6.4). */
static int near_end(const gz_xe_t *x, const gz_xe_plan_t *p, uint8_t reason)
{
    if (reason == PERSON_NOW || !x->have_held || x->tip >= p->end_height) return 0;           /* RULE-EXIT:NEAR_END_PERSON */
    if (x->started && !x->tip_synced) return 1;                                             /* RULE-EXIT:NEAR_END_SYNCED */
    return within_path(x, p);                                                               /* RULE-EXIT:NEAR_END_WAITS */
}

int gz_xe_may_begin(const gz_xe_t *x, uint8_t reason)
{
    if (!x || x->ended) return 0;
    if (x->started && (!x->tip_known || !may_begin_again(x, reason, x->tip))) return 0;
    return !near_end(x, &x->plan, reason);
}

int gz_xe_at_end(const gz_xe_t *x)
{
    return x && x->started && !x->ended && end_started(x);
}

gz_status_t gz_xe_begin(gz_xe_t *x, const gz_xe_plan_t *plan, uint8_t reason, uint32_t rate, gz_action_list_t *out,
                        int *refused)
{
    const gz_xe_plan_t *use;
    if (!x || !out || !refused) return GZ_ERR_ARGUMENT;
    if ((reason & GZ_XE_WHY_CONFIRMED) && reason != PERSON_NOW) return GZ_ERR_ARGUMENT;     /* RULE-EXIT:CONFIRMED_PERSON_ONLY */
    *refused = 0;
    if (plan || !x->tip_known || !may_begin_again(x, reason, x->tip)) *refused = plan_refusal(x, plan);
    if (*refused) return GZ_OK;
    if (!x->tip_known) { *refused = GZ_XE_REFUSED_NO_TIP; return GZ_OK; }
    if (!plan && !x->have_plan) { *refused = GZ_XE_REFUSED_NO_PLAN; return GZ_OK; }
    if (plan && !plan_check(plan)) return GZ_ERR_ARGUMENT;
    if ((*refused = plan_held_refusal(x, plan)) != 0) return GZ_OK;
    use = plan ? plan : &x->plan;
    /* a solo tree: the walk's memory, and the payouts that pay the member at E wherever the path stops (part 2c) */
    if (use->solo && !x->solo) { *refused = GZ_XE_REFUSED_SOLO; return GZ_OK; }             /* RULE-EXIT:SOLO_BEGIN_ON */
    if (use->solo && !x->have_held) { *refused = GZ_XE_REFUSED_PAYOUTS; return GZ_OK; }     /* RULE-EXIT:SOLO_BEGIN_HELD */
    if (near_end(x, use, reason)) { *refused = GZ_XE_REFUSED_NEAR_END; return GZ_OK; }      /* RULE-EXIT:BEGIN_NOT_NEAR_E */
    if (use->host) {
        if (use->profile != GZ_XE_PROFILE_INTERIM) { *refused = GZ_XE_REFUSED_PROFILE; return GZ_OK; }
        if (rate == 0) return GZ_ERR_ARGUMENT;          /* any other rate: its bound (the fee share) is the program's */
    }
    return start(x, plan, reason & (uint8_t)~GZ_XE_WHY_CONFIRMED, rate, out);
}

gz_status_t gz_xe_release(gz_xe_t *x, const gz_outpoint_t *ops, size_t n, uint32_t rate, gz_action_list_t *out,
                          int *refused)
{
    enc_t e;
    uint8_t *v;
    gz_record_t r;
    gz_status_t st;
    /* Any nonzero rate: its bound (the fee share and the 330-sat output) is the program's (15.6). */
    if (!x || !ops || !out || !refused || n == 0 || n > GZ_XE_PV_MAX_IN || rate == 0) return GZ_ERR_ARGUMENT;
    *refused = GZ_XE_REFUSED_NOT_HELD;
    if (!x->have_plan || !x->plan.host || !x->started || x->ended) return GZ_OK;
    for (size_t i = 0; i < n; i++) {
        const gz_xe_hold_t *h = hold_of(x, &ops[i]);
        if (!h || h->fee_count < GZ_XE_FEE_HOLD) return GZ_OK;
        for (size_t j = 0; j < i; j++)
            if (same_op(&ops[i], &ops[j])) return GZ_OK;
    }
    e.buf = x->scratch; e.cap = sizeof x->scratch; e.at = 0; e.st = GZ_OK;
    put(&e, F_SCOPE, x->scope, 32);
    put_u32(&e, RL_RATE, rate);
    if ((v = put_hdr(&e, RL_OUTPOINTS, n * 36u)) != NULL)
        for (size_t i = 0; i < n; i++) {
            memcpy(v + 36 * i, ops[i].txid, 32);
            gz_put_u32(v + 36 * i + 32, ops[i].vout);
        }
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_RELEASE;
    r.bytes.data = x->scratch;
    r.bytes.len = e.at;
    if ((st = save(out, &r, 1)) != GZ_OK) return st;
    for (size_t i = 0; i < n; i++) {
        gz_xe_hold_t *h = hold_of(x, &ops[i]);
        h->fee_count = 0;
        h->rate = rate;
    }
    *refused = 0;
    return GZ_OK;
}

static int child_ok(gz_xe_t *x, size_t j, const uint8_t *tx, size_t len, uint64_t bid, uint8_t txid[32]);

/* A child read back for payout j signed for the member's own output of it (B0-1 fix round 4, revkp4b L4: its
 * txid leaves the witness out, so a journal whose child's signature was changed still matched): the port's
 * verify, the program's BIP 340 check against that output's amount and script; 0 without the port. */
static int child_signed(gz_xe_t *x, size_t j, const uint8_t *tx, size_t len)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    gz_tx_info_t info;
    const uint8_t *script;
    size_t bl, sl;
    uint64_t v;
    uint8_t own[34];
    int wit;
    if (!x->port.verify) return 0;
    /* a key-path spend: one witness item of 64 bytes (SIGHASH_DEFAULT), as the node's xs_verify requires, so a
     * port that reads the signature from the last 64 bytes cannot pass a script-path witness (B0-1 fix round 5,
     * revkp5a L4). child_ok has checked one input; the witness of a segwit transaction lies between its outputs
     * and its lock time: count 1, length 64, the signature */
    if (!gz_xe_strip_witness(tx, len, x->work2, sizeof x->work2, &bl, &wit) || !wit || bl < 4u || len != bl + 2u + 66u
        || tx[bl - 4u + 2u] != 1u || tx[bl - 4u + 3u] != 64u)
        return 0;
    if (!gz_xe_strip_witness(h->tx, h->len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info)
        || !gz_tx_output(x->work2, bl, &info, h->own_index, &v, &script, &sl) || sl != sizeof own)
        return 0;
    memcpy(own, script, sizeof own);
    return x->port.verify(x->port.ctx, tx, len, h->own_amount, own) == 1;
}

/* B0-1 fix round 2 (revkpa L2, revkp2b L2; D-b012-17): a payout's bid state read back from its fee bumps'
 * exit_spend, so a start neither climbs past the member's own child nor asks again. A bump sent (verdict 0 or
 * 1) with its child's bytes (field 21): the last child, resent each tip in place of the anchor-only one, and its
 * bid (the payout's own amount less the child's output, field 6); a bump refused and asked (verdict 2): asked
 * at that cap (field 10). The last record of a payout wins. A bump of a payout not held, or one saved without
 * its child (before this field), changes nothing. Fix round 3: the count of the payout's bids refused for their
 * fee (field 23, D-b012-20), so a start allows no more climbs than one run; and the child must still be the
 * payout's own (revkp3b L4): one input, the member's output of the payout, one output to the payout's own
 * script worth field 6. Fix round 4: a child that is not (or not the record's txid, or not signed for that
 * output: child_signed) is dropped with its bid, and the engine loads on (revkp4a L2: the bid state is not
 * worth the member's exit; revkp4b L4); an ask whose count is above the last bid's own means that bid's
 * refusal is in it, so the same bid refused again after the start is not counted twice. */
static gz_status_t load_bid(gz_xe_t *x, gz_bytes_t s, uint8_t verdict, const uint8_t txid[32])
{
    gz_bytes_t w, ca, am, cap, ch, rf;
    uint8_t ctxid[32];
    size_t j;
    int r;
    uint32_t n = 0;
    uint64_t amount;
    if (!field(s, XS_WHAT, 1, &w) || w.data[0] != GZ_XE_SPEND_BUMP || !field(s, XS_CARRIES, 32, &ca) || !x->have_held)
        return GZ_OK;
    for (j = 0; j < x->held.n && memcmp(x->held.p[j].txid, ca.data, 32) != 0; j++)
        ;
    if (j == x->held.n) return GZ_OK;
    if ((r = gz_rec_find(s, XS_REFUSED, &rf)) < 0 || (r == 1 && rf.len != 4)) return GZ_ERR_CORRUPT;
    if (r == 1) n = gz_get_u32(rf.data);
    if (verdict == GZ_FC_ASK) {
        if (!field(s, XS_CAP, 8, &cap)) return GZ_ERR_CORRUPT;
        if (n > x->pst[j].bids_refused) {
            x->pst[j].bids_refused = n;
            x->pst[j].bid_counted = 1;                    /* the last bid's refusal is in this count */
        }
        x->pst[j].asked = 1;
        x->pst[j].asked_cap = gz_get_u64(cap.data);
        return GZ_OK;
    }
    if (n > x->pst[j].bids_refused) x->pst[j].bids_refused = n;
    if ((r = gz_rec_find(s, XS_CHILD, &ch)) < 0) return GZ_ERR_CORRUPT;
    if (r == 0) return GZ_OK;
    if (ch.len == 0 || ch.len > GZ_XE_MAX_BUMP || !field(s, XS_AMOUNT, 8, &am)) return GZ_ERR_CORRUPT;
    if ((amount = gz_get_u64(am.data)) >= x->held.p[j].own_amount
        || !child_ok(x, j, ch.data, ch.len, x->held.p[j].own_amount - amount, ctxid) || memcmp(ctxid, txid, 32) != 0
        || !child_signed(x, j, ch.data, ch.len)) {
        /* fix round 5 (revkp5b L1, L2): its bid state goes with it, so the start bids anew as a first run would:
         * no refused bids counted against a bid it no longer has, and no ask latched for a cap a sent bid
         * had already answered */
        x->pst[j].bids_refused = 0;                       /* dropped: counted anew */
        x->pst[j].asked = 0;                              /* dropped: asked anew */
        x->pst[j].child_len = 0;                          /* dropped: the anchor-only child, a bid anew */
        x->pst[j].bump_fee = 0;
        x->pst[j].bid_counted = 0;
        return GZ_OK;
    }
    memcpy(x->pst[j].child, ch.data, ch.len);
    x->pst[j].child_len = ch.len;
    memcpy(x->pst[j].child_txid, ctxid, 32);
    x->pst[j].bump_fee = x->held.p[j].own_amount - amount;
    x->pst[j].asked = 0;
    x->pst[j].bid_counted = 0;
    return GZ_OK;
}

/* The exit_spend of a tree step this engine sent itself (what 1). */
static void load_step_sent(gz_xe_t *x, const uint8_t txid[32], gz_bytes_t s)
{
    gz_bytes_t v;
    for (size_t i = 0; i < x->plan.n_steps; i++)
        if (memcmp(x->plan.node[x->plan.step[i].node].txid, txid, 32) == 0) {
            x->st[i].ours = 1;
            if (field(s, XS_FEE, 8, &v)) pkg_sent(x, i, gz_get_u64(v.data));
        }
}

gz_status_t gz_xe_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    static const uint8_t f_started[] = { F_SCOPE, SR_WHY, SR_TIP, SR_RATE };
    static const uint8_t f_step[] = { F_SCOPE, SP_INDEX, SP_TXID, SP_STATE, SP_HEIGHT, SP_KIND, SP_SPENT };
    static const uint8_t f_sweep[] = { F_SCOPE, SW_TXID, SW_TX, SW_TIP };
    static const uint8_t f_done[] = { F_SCOPE, SD_TXID, SD_HOW, SD_TIP, SD_FEE };
    static const uint8_t f_release[] = { F_SCOPE, RL_RATE, RL_OUTPOINTS };
    static const uint8_t f_ended[] = { F_SCOPE, EN_HOW, EN_HEIGHT, EN_OUTPUTS };
    static const uint8_t f_seen[] = { F_SCOPE, SE_OUTPOINT, SE_SPENDER, SE_CLASS, SE_HEIGHT };
    gz_xe_t *x = e;
    gz_bytes_t s, v, id, sp, tp;
    gz_xe_sweep_t *slot = NULL;
    gz_outpoint_t o;
    int kind;
    size_t idx;
    gz_xe_fact_t *f;
    int r;
    if (!x || !rec) return GZ_ERR_ARGUMENT;
    switch (rec->type) {
    case GZ_XE_REC_PLAN: case GZ_XE_REC_STARTED: case GZ_XE_REC_STEP: case GZ_XE_REC_SWEEP:
    case GZ_XE_REC_SWEEP_DONE: case GZ_XE_REC_ENDED: case GZ_XE_REC_SEEN: case GZ_XE_REC_RELEASE:
    case GZ_XE_REC_PAYOUTS_HELD: case GZ_XE_REC_SPEND: case GZ_XSO_REC_HOLD:
        break;
    default:
        return GZ_OK;                                            /* not this engine's */
    }
    s = rec->bytes;
    if (!gz_rec_valid(s) || !field(s, F_SCOPE, 32, &v)) return GZ_ERR_CORRUPT;
    if (memcmp(v.data, x->scope, 32) != 0) return GZ_OK;         /* another factory's */
    if (rec->type == GZ_XE_REC_SPEND) {                          /* B0-10: a refusal is remembered (revfcb L-1) */
        if (!field(s, XS_TXID, 32, &id) || !field(s, XS_VERDICT, 1, &v) || v.data[0] > GZ_FC_ASK) return GZ_ERR_CORRUPT;
        if (field(s, XS_WHAT, 1, &sp) && sp.data[0] == GZ_XE_SPEND_CHILD) {
            if (!x->have_plan || v.data[0] == GZ_FC_ASK) return GZ_OK;   /* a refusal: off the asked ring (L2) */
            /* B0-15: a step's wallet child, so a start never sends it again as fresh */
            if (!field(s, XS_CARRIES, 32, &tp) || !field(s, XS_FEE, 8, &v)) return GZ_ERR_CORRUPT;
            for (size_t i = 0; i < x->plan.n_steps; i++)
                if (memcmp(x->plan.node[x->plan.step[i].node].txid, tp.data, 32) == 0) {
                    child_remember(x, i, id.data);
                    pkg_sent(x, i, gz_get_u64(v.data));
                }
            return GZ_OK;
        }
        if (x->plan.solo) return solo_load_spend(x, s, v.data[0], id.data);
        if (v.data[0] == GZ_FC_ASK) (void)asked_before(x, id.data);
        /* A tree step this engine sent itself. A journal with no such record (an older one) does not say who sent a
         * step journaled `sent`: read as not this engine's, so nothing of the tree goes below E on a guess. */
        else if (x->have_plan && field(s, XS_WHAT, 1, &sp) && sp.data[0] == GZ_XE_SPEND_STEP)
            load_step_sent(x, id.data, s);
        return load_bid(x, s, v.data[0], id.data);
    }
    if (rec->type == GZ_XE_REC_PLAN) {                           /* a later plan replaces, until started */
        if (x->started || x->ended || !dec_plan(s, &x->plan)) return GZ_ERR_CORRUPT;
        if (x->plan.solo && !x->solo) { x->plan.solo = 0; return GZ_ERR_VERSION; }   /* nothing of it acted on */
        derive_children(&x->plan);
        x->have_plan = 1;
        if (x->have_held && (!held_fits(x, &x->held) || !solo_ready(x))) return GZ_ERR_CORRUPT;   /* W1: the payouts of its path */
        return GZ_OK;
    }
    if (rec->type == GZ_XE_REC_PAYOUTS_HELD) {                   /* one per factory, never replaced (J1) */
        GZ_AX_LABEL(PAYOUT);   /* spec/safety-rule.md 3b: AX family PAYOUT, journaled here */
        GZ_AX_LABEL(DISTRIBUTION);   /* 3b.1: AX-9, the record's one distribution (review b H-1) */
        /* a family this build's register does not admit: another build's record, nothing of it acted on */
        if (!gz_xe_held_admitted()) return GZ_ERR_VERSION;
        if (x->have_held || x->started || !held_decode(s.data, s.len, x->solo != NULL, &x->held)) return GZ_ERR_CORRUPT;
        if (x->have_plan && !held_fits(x, &x->held)) return GZ_ERR_CORRUPT;
        x->have_held = 1;
        return x->have_plan && !solo_ready(x) ? GZ_ERR_CORRUPT : GZ_OK;
    }
    if (rec->type == GZ_XSO_REC_HOLD) return x->solo ? solo_load_hold(x, s) : GZ_OK;
    if (!x->have_plan) return GZ_ERR_CORRUPT;
    switch (rec->type) {
    case GZ_XE_REC_STARTED:
        if (!fields_ok(s, f_started, sizeof f_started) || !field(s, SR_WHY, 1, &v)) return GZ_ERR_CORRUPT;
        if (x->started && !(field(s, SR_TIP, 4, &tp) && may_begin_again(x, v.data[0], gz_get_u32(tp.data))))
            return GZ_ERR_CORRUPT;
        x->reason = v.data[0];
        if (field(s, SR_TIP, 4, &v)) x->started_tip = gz_get_u32(v.data);
        /* The sweeps' rate: required for the host, absent for a member. */
        if ((r = gz_rec_find(s, SR_RATE, &v)) < 0) return GZ_ERR_CORRUPT;
        if (x->plan.host) {
            if (r != 1 || v.len != 4 || gz_get_u32(v.data) == 0) return GZ_ERR_CORRUPT;
            x->rate = gz_get_u32(v.data);
        } else if (r == 1) {
            return GZ_ERR_CORRUPT;
        }
        x->started = 1;
        x->started_at = at;
        return GZ_OK;
    case GZ_XE_REC_STEP: {
        uint16_t i;
        if (!fields_ok(s, f_step, sizeof f_step) || !field(s, SP_INDEX, 2, &v)) return GZ_ERR_CORRUPT;
        i = gz_get_u16(v.data);
        /* A payout or distribution step (W1): its index is the held payout's, its txid and
         * (a payout) the shared outpoint it spends the held one's. */
        if ((r = gz_rec_find(s, SP_KIND, &sp)) == 1 && sp.len == 1
            && (sp.data[0] == GZ_XE_KIND_PAYOUT || sp.data[0] == GZ_XE_KIND_DISTRIBUTION)) {
            GZ_AX_LABEL(DISTRIBUTION);   /* spec/safety-rule.md 3b.1: step kind 5, the distribution sent at E */
            const gz_xe_held_payout_t *h;
            int dist = sp.data[0] == GZ_XE_KIND_DISTRIBUTION;
            gz_outpoint_t o2;
            if (!x->have_held || i >= x->held.n) return GZ_ERR_CORRUPT;
            h = &x->held.p[i];
            if (dist != (h->kind == GZ_PAYOUT_DISTRIBUTION) || !field(s, SP_TXID, 32, &v) || memcmp(v.data, h->txid, 32) != 0)
                return GZ_ERR_CORRUPT;
            if ((r = gz_rec_find(s, SP_SPENT, &tp)) < 0 || r == (dist ? 1 : 0)) return GZ_ERR_CORRUPT;
            if (r == 1) {
                if (tp.len != 36) return GZ_ERR_CORRUPT;
                get_outpoint(tp.data, &o2);
                if (!same_op(&o2, &h->spent)) return GZ_ERR_CORRUPT;
            }
            if (!field(s, SP_STATE, 1, &v) || v.data[0] < GZ_XE_ST_SENT || v.data[0] > GZ_XE_ST_BURIED) return GZ_ERR_CORRUPT;
            x->pst[i].state = v.data[0];
            return GZ_OK;
        }
        if (i >= x->plan.n_steps || !field(s, SP_TXID, 32, &v)
            || memcmp(v.data, x->plan.node[x->plan.step[i].node].txid, 32) != 0 || !field(s, SP_STATE, 1, &v)
            || v.data[0] < GZ_XE_ST_SENT || v.data[0] > GZ_XE_ST_BURIED)
            return GZ_ERR_CORRUPT;
        /* Design 2's fields (S4): 10 the step's kind, 12 for a payout the shared outpoint it
         * spends. A tree step's kind is its node's; this engine's plans hold the tree's steps
         * only, so a payout or distribution step names a step the plan does not have (W1 adds
         * them): corrupt, never read as a tree step. */
        if (r < 0) return GZ_ERR_CORRUPT;
        if (r == 1 && (sp.len != 1 || sp.data[0] < GZ_XE_KIND_FIXED_KICKOFF || sp.data[0] > GZ_XE_KIND_DISTRIBUTION))
            return GZ_ERR_CORRUPT;
        if (r == 1 && (sp.data[0] >= GZ_XE_KIND_PAYOUT || sp.data[0] != x->plan.node[x->plan.step[i].node].kind))
            return GZ_ERR_CORRUPT;
        if ((r = gz_rec_find(s, SP_SPENT, &sp)) != 0) return GZ_ERR_CORRUPT;   /* only a payout names it */
        x->st[i].state = v.data[0];
        return GZ_OK;
    }
    case GZ_XE_REC_SWEEP:
        if (!x->plan.host || !fields_ok(s, f_sweep, sizeof f_sweep) || !field(s, SW_TX, 0, &v)
            || !field(s, SW_TXID, 32, &id) || !field(s, SW_TIP, 4, &tp))
            return GZ_ERR_CORRUPT;
        if (live_sweep(x, id.data) || !(slot = sweep_slot(x))) return GZ_ERR_CORRUPT;   /* more than 16 live */
        if (!sweep_parse(v.data, v.len, x->work, sizeof x->work, slot, NULL, 0, 0)
            || memcmp(slot->txid, id.data, 32) != 0) {
            memset(slot, 0, sizeof *slot);
            return GZ_ERR_CORRUPT;
        }
        slot->used = 1;
        slot->born_tip = gz_get_u32(tp.data);
        slot->last_seen = slot->born_tip;
        return GZ_OK;
    case GZ_XE_REC_SWEEP_DONE: {
        uint8_t how;
        if (!fields_ok(s, f_done, sizeof f_done) || !field(s, SD_TXID, 32, &id) || !(slot = live_sweep(x, id.data))
            || !field(s, SD_HOW, 1, &v) || !field(s, SD_FEE, 1, &tp) || tp.data[0] > 1)
            return GZ_ERR_CORRUPT;
        how = v.data[0];
        if (how < GZ_XE_SWEEP_SETTLED || how > GZ_XE_SWEEP_HELD || (how == GZ_XE_SWEEP_HELD && tp.data[0] != 1))
            return GZ_ERR_CORRUPT;
        /* The fee counts come back from the fee retirements (6.8, "A start"). */
        if (tp.data[0] && (how == GZ_XE_SWEEP_RETIRED || how == GZ_XE_SWEEP_HELD)) (void)count_fee(x, slot);
        remember_old(x, slot->txid);
        memset(slot, 0, sizeof *slot);
        return GZ_OK;
    }
    case GZ_XE_REC_RELEASE: {
        uint32_t rate;
        if (!x->plan.host || !x->started || x->ended || !fields_ok(s, f_release, sizeof f_release)
            || !field(s, RL_RATE, 4, &v) || !field(s, RL_OUTPOINTS, 0, &sp) || sp.len == 0 || sp.len % 36 != 0)
            return GZ_ERR_CORRUPT;
        if ((rate = gz_get_u32(v.data)) == 0) return GZ_ERR_CORRUPT;
        for (size_t i = 0; i < sp.len / 36; i++) {
            gz_xe_hold_t *h;
            get_outpoint(sp.data + 36 * i, &o);
            if (!(h = hold_of(x, &o))) return GZ_ERR_CORRUPT;
            h->fee_count = 0;                                    /* released: its count starts again */
            h->rate = rate;                                      /* and its sweeps pay this rate */
        }
        return GZ_OK;
    }
    case GZ_XE_REC_ENDED:
        if (!fields_ok(s, f_ended, sizeof f_ended) || !field(s, EN_HOW, 1, &v)) return GZ_ERR_CORRUPT;
        /* Never an end without a start; in the start's own batch only for a
         * host plan that never started (6.8, "Ending a plan that never started").
         * The cooperative close's end needs none (close.md 8): it is not an exit. */
        if (v.data[0] == GZ_XE_END_ALL_SIGNED_CLOSE || v.data[0] == GZ_XE_END_VOID_FUNDING) {   /* RULE-EXIT:CLOSE_END_ALONE */
            if (x->ended) return GZ_ERR_CORRUPT;                              /* one end: RULE-EXIT:CLOSE_ONE_END */
        } else {
            if (!x->started) return GZ_ERR_CORRUPT;
            if (at.incarnation == x->started_at.incarnation && at.sequence == x->started_at.sequence
                && !(x->plan.host && v.data[0] == GZ_XE_END_FUNDING_SPENT && x->reason == GZ_XE_WHY_HOST_AUTO))
                return GZ_ERR_CORRUPT;
        }
        /* ended_how: 1 to 15 (S4); 6 to 15 are design 2's, with field 6 per output received:
         * outpoint (36), amount (u64), and which of 6 to 14 paid it; never with 1 to 5. */
        if (v.data[0] < GZ_XE_END_TREE_PATH_DONE || v.data[0] > GZ_XE_END_MAX) return GZ_ERR_CORRUPT;
        if ((r = gz_rec_find(s, EN_OUTPUTS, &sp)) < 0) return GZ_ERR_CORRUPT;
        if (r == 1) {
            if (v.data[0] < GZ_XE_END_ALL_SIGNED_CLOSE || sp.len % 45 != 0) return GZ_ERR_CORRUPT;
            for (size_t k = 0; k < sp.len / 45; k++)
                if (sp.data[45 * k + 44] < GZ_XE_END_ALL_SIGNED_CLOSE || sp.data[45 * k + 44] > GZ_XE_END_VOID_FUNDING)
                    return GZ_ERR_CORRUPT;
        }
        x->ended = 1;
        x->ended_how = v.data[0];
        return GZ_OK;
    default:                                                     /* spend_seen */
        if (!fields_ok(s, f_seen, sizeof f_seen) || !field(s, SE_OUTPOINT, 36, &v) || !field(s, SE_SPENDER, 32, &sp))
            return GZ_ERR_CORRUPT;
        get_outpoint(v.data, &o);
        if (!(f = find_fact(x, &o, &kind, &idx))) return GZ_OK;   /* not in the plan: ignored (6.8) */
        f->recorded = 1;
        memcpy(f->rec_spender, sp.data, 32);
        return GZ_OK;
    }
}

gz_status_t gz_xe_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_xe_t *x = e;
    gz_status_t st;
    if (!x || !out || !more) return GZ_ERR_ARGUMENT;
    *more = 0;
    if (!x->have_plan || x->ended) return GZ_OK;
    if (!x->started) return x->plan.host ? watch(x, K_IN, 0, out) : GZ_OK;   /* planned: the funding (D1) */
    /* A solo tree: nothing before a tip is known. At or above E no transaction of the path may go, below it no payout;
     * what was sent goes again at the first tip that allows it, before any watch answers. */
    if (x->plan.solo) return set_watches(x, out);
    /* Every step journaled sent, and every live sweep, before anything else (6.3). */
    for (size_t i = 0; i < x->plan.n_steps; i++)
        /* For an exit begun at or after E, never the root kickoff (the tip is not known yet; the first one sends
         * it if it is due), and no step this engine did not send: `sent` only since a reorganisation (6.4). */
        if (x->st[i].state == GZ_XE_ST_SENT && !(end_started(x) && (i == 0 || !x->st[i].ours))) {
            if ((st = send_step(x, i, out)) != GZ_OK) return st;
            x->st[i].bcast_known = 0;                            /* no tip yet */
        }
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
        if (x->sweep[k].used && (st = broadcast(out, x->sweep[k].tx, x->sweep[k].len)) != GZ_OK) return st;
    for (size_t j = 0; x->have_held && j < x->held.n; j++)     /* and every payout journaled sent (W1), */
        if (x->pst[j].state == GZ_XE_ST_SENT) {                 /* with its last own-output child (D-b012-17) */
            if ((st = send_pay(x, j, x->pst[j].child_len ? x->pst[j].child : NULL, x->pst[j].child_len, out)) != GZ_OK)
                return st;
            x->pst[j].bcast_known = 0;
        }
    return set_watches(x, out);
}

/* An accepted broadcast of a payout or of its current child ends the payout's backoff (B0-1 fix round 3,
 * revkp3a L2): what refused it (a missing input, a server fault) has gone. */
static void on_accepted(gz_xe_t *x, const gz_chain_event_t *c)
{
    if (!x->have_plan || !x->started || x->ended) return;
    for (size_t j = 0; x->have_held && j < x->held.n; j++)
        if (memcmp(x->held.p[j].txid, c->txid, 32) == 0
            || (x->pst[j].child_len != 0 && memcmp(x->pst[j].child_txid, c->txid, 32) == 0)) {
            x->pst[j].other_n = 0;
            x->pst[j].retry_tip = 0;
        }
}

/* A refused broadcast: counted per step, logged per sweep (6.8). */
static gz_status_t on_refused(gz_xe_t *x, const gz_chain_event_t *c, gz_action_list_t *out)
{
    if (!x->have_plan || !x->started || x->ended) return GZ_OK;
    for (size_t i = 0; i < x->plan.n_steps; i++) {
        /* The step, or its anchor-only child (review of #130, L-a: a child
         * refused at every tip, the step accepted, is held back too, 5.4). */
        if (memcmp(x->plan.node[x->plan.step[i].node].txid, c->txid, 32) != 0 &&
            memcmp(x->plan.step[i].child_txid, c->txid, 32) != 0)
            continue;
        /* At most one refusal a tip counts: a step and its child refused at
         * the same tip are one (L-1 of the review of #130). */
        if (x->st[i].refused_tip_known && x->st[i].refused_tip == x->tip) return GZ_OK;
        x->st[i].refused_tip = x->tip;
        x->st[i].refused_tip_known = 1;
        if (++x->st[i].refused >= (x->plan.c.A ? x->plan.c.A : 1) && !x->st[i].held) {
            x->st[i].held = 1;
            return log_note(x, out, "exit_step_held_back");
        }
        return GZ_OK;
    }
    for (size_t j = 0; x->have_held && j < x->held.n; j++) {
        int is_pay = memcmp(x->held.p[j].txid, c->txid, 32) == 0;
        int is_own = x->pst[j].child_len != 0 && memcmp(x->pst[j].child_txid, c->txid, 32) == 0;
        int fee = c->refusal == GZ_REFUSAL_FEE, first;
        uint8_t atx[32];
        gz_status_t st;
        /* its anchor-only child, by its txid (fix round 3: it was compared by its first 32 bytes, so its refusal
         * was never heard) */
        gz_tx_txid(x->held.p[j].child, GZ_XE_CHILD_LEN, atx);
        if (!is_pay && !is_own && memcmp(atx, c->txid, 32) != 0) continue;
        if (x->plan.solo) return GZ_OK;            /* no back-off, no bid at once, never held back: pushed at every block (6.4a step 4) */
        /* B0-1 fix round 2 (revkp2b M1; D-b012-15): only a fee refusal of a package carrying the member's own
         * child says that bid paid too little, so the next one climbs past it whatever the estimate. Any other
         * class, or none given, says nothing about the fee: never climbed. Fix round 3: an earlier child's
         * refusal, heard after a newer bid, says nothing about the newer one; each bid refused for its fee
         * counts once toward the A after which no bid climbs (revkp3b M2, revkp3a L1; D-b012-20). */
        if (fee && x->pst[j].child_len && (is_pay || is_own)) {
            x->pst[j].bump_refused = 1;
            if (!x->pst[j].bid_counted) {
                x->pst[j].bid_counted = 1;
                if (x->pst[j].bids_refused < UINT32_MAX) x->pst[j].bids_refused++;
            }
        }
        first = !x->pst[j].refused_tip_known || x->pst[j].refused_tip != x->tip;
        if (first) {
            x->pst[j].refused_tip = x->tip;
            x->pst[j].refused_tip_known = 1;
            if (++x->pst[j].refused >= (x->plan.c.A ? x->plan.c.A : 1) && !x->pst[j].held) {
                x->pst[j].held = 1;
                if ((st = log_note(x, out, "exit_step_held_back")) != GZ_OK) return st;
            }
        }
        if (!fee) {
            /* Refused for anything but the fee (its lock time, a missing input, a node or server fault, no
             * class given): sent again at the same bid after 1, 2, 4 tips, then every GZ_XE_RETRY_MAX. Once a
             * tip: a later refusal in the same tip (a package's child) does not lengthen it. */
            uint32_t wait;
            if (!first) return GZ_OK;
            if (x->pst[j].other_n < 31u) x->pst[j].other_n++;
            wait = x->pst[j].other_n > 4u ? GZ_XE_RETRY_MAX : 1u << (x->pst[j].other_n - 1u);
            if (wait > GZ_XE_RETRY_MAX) wait = GZ_XE_RETRY_MAX;
            x->pst[j].retry_tip = x->tip + wait;
            return GZ_OK;
        }
        /* Refused for the fee (a relay or mempool floor, a replacement paying too little), even after a
         * refusal of another class in this tip (revkp3b L3): the backoff ends, and the next bid goes at once,
         * in this tip, not a tip later (one bid a tip still holds). A refusal heard before the tip is synced
         * is about a broadcast at a tip the engine no longer stands on: no bid at once for it. */
        x->pst[j].other_n = 0;
        x->pst[j].retry_tip = 0;
        if (!x->tip_synced) return GZ_OK;
        x->pst[j].again = 1;
        x->pst[j].again_tip = x->tip;
        return decide(x, out);
    }
    {
        gz_xe_sweep_t *s = live_sweep(x, c->txid);
        if (!s) return GZ_OK;
        /* Only a fee class counts toward the hold: non_final, missing
         * inputs, any other class and none given never do (6.8). */
        s->fee_refused = c->refusal == GZ_REFUSAL_FEE;
        return log_note(x, out, "host_sweep_refused");
    }
}

/* Another block at a height already seen, or below it (a reorganisation, or a
 * source whose tip was wrong): what waits for a height counted from the tip
 * that is gone waits from this one, else a payout is silent until then. */
static void tip_replaced(gz_xe_t *x, uint32_t tip)
{
    static const int kinds[] = { K_IN, K_CHAN, K_SPARE, K_TX, K_ANCHOR };
    /* A live sweep is sent again at this block, though it was sent at this height before (5.4, every block;
     * program_slice15_s1 step 6), and so are a step and a payout. */
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++) x->sweep[k].bcast_known = 0;
    for (size_t i = 0; x->have_plan && i < x->plan.n_steps; i++) {
        x->st[i].bcast_known = 0;
        x->dc[i].pushed = 0;
    }
    for (size_t j = 0; x->have_held && j < x->held.n; j++) {
        x->pst[j].bcast_known = 0;
        if (tip < x->tip) {                        /* at the same height a backoff still holds */
            x->pst[j].retry_tip = 0;
            x->pst[j].other_n = 0;
        }
        if (x->pst[j].sent_tip > tip) x->pst[j].sent_tip = tip;
        if (x->pst[j].bump_tip > tip) x->pst[j].bump_tip = tip;
    }
    for (size_t k = 0; x->have_plan && k < sizeof kinds / sizeof kinds[0]; k++)
        for (size_t i = 0; i < (kinds[k] == K_ANCHOR ? x->plan.n_steps : x->plan.n_nodes); i++) {
            gz_xe_fact_t *f = fact_of(x, kinds[k], i);
            if (f->zero_tip > tip) f->zero_tip = tip;
            /* A member's count that this tip makes impossible (compared up to B: beyond it a source tells
             * nothing new) is asked about again before anything is decided, unless the source tells it first. */
            if (!x->plan.host && f->conf && (uint64_t)f->height + (f->conf < x->plan.c.B ? f->conf : x->plan.c.B)
                                                > (uint64_t)tip + 1u)
                f->doubt = 1;                                            /* RULE-EXIT:COUNT_DOUBT */
        }
}

gz_status_t gz_xe_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_xe_t *x = e;
    const gz_chain_event_t *c;
    gz_xe_fact_t *f;
    int kind;
    size_t idx;
    if (!x || !ev || !out) return GZ_ERR_ARGUMENT;
    if (ev->kind != GZ_EVENT_CHAIN) return GZ_OK;
    c = &ev->u.chain;
    switch (c->kind) {
    case GZ_CHAIN_NEW_TIP:
        if (x->tip_known && (c->height < x->tip || (c->height == x->tip && memcmp(c->block_hash, x->tip_hash, 32) != 0)))
            tip_replaced(x, c->height);
        x->tip = c->height;
        x->tip_known = 1;
        x->tip_synced = 0;
        memcpy(x->tip_hash, c->block_hash, 32);
        return GZ_OK;
    case GZ_CHAIN_TIP_SYNCED: {
        int given = 0;
        for (size_t k = 0; k < 32; k++) given |= c->block_hash[k];
        if (!x->tip_known || c->height != x->tip || (given && memcmp(c->block_hash, x->tip_hash, 32) != 0)) {
            x->dropped++;
            return GZ_OK;
        }
        x->tip_synced = 1;
        break;
    }
    case GZ_CHAIN_OUTPOINT_SPENT:
        f = x->have_plan ? find_fact(x, &c->outpoint, &kind, &idx) : NULL;
        if (!f || !f->watched) { x->dropped++; return GZ_OK; }
        f->known = 1;
        f->left = 0;
        f->doubt = 0;
        memcpy(f->spender, c->txid, 32);
        f->conf = c->confirmations;
        f->height = c->confirmations ? c->height : 0;
        f->zero_known = c->confirmations == 0 && x->tip_known;
        f->zero_tip = x->tip;
        break;
    case GZ_CHAIN_OUTPOINT_UNSPENT:
        /* The spender reported has left the chain and the mempools (review rev2nd191 F1): the outpoint is
         * unspent again, and its old block's confirmations are no longer counted. A live sweep that held it is
         * neither settled nor seen (sent again, retired once unseen, its inputs then offered again). When the
         * spender was the node's own tree transaction, `left` makes own_reorged reopen its step (a report, not
         * absence). A report about another spender than the one held is stale: dropped. */
        f = x->have_plan ? find_fact(x, &c->outpoint, &kind, &idx) : NULL;
        if (!f || !f->watched || !f->known || memcmp(f->spender, c->txid, 32) != 0) { x->dropped++; return GZ_OK; }
        f->left = kind == K_IN && memcmp(c->txid, x->plan.node[idx].txid, 32) == 0;
        f->known = 0;
        memset(f->spender, 0, 32);
        f->conf = 0;
        f->height = 0;
        f->zero_known = 0;
        break;
    case GZ_CHAIN_TX_CONFIRMED:
    case GZ_CHAIN_TX_UNCONFIRMED:
        f = x->have_plan ? find_txw(x, c->txid) : NULL;
        if (!f || !f->watched) { x->dropped++; return GZ_OK; }
        f->known = 1;
        f->doubt = 0;
        memcpy(f->spender, c->txid, 32);
        f->conf = c->kind == GZ_CHAIN_TX_CONFIRMED ? c->confirmations : 0;
        f->height = f->conf ? c->height : 0;
        break;
    case GZ_CHAIN_WATCH_SYNCED:
    case GZ_CHAIN_WATCH_FAILED:
        if (!x->have_plan) f = NULL;
        else if (c->is_tx) f = find_txw(x, c->txid);
        else f = find_fact(x, &c->outpoint, &kind, &idx);
        if (!f || !f->watched) { x->dropped++; return GZ_OK; }
        if (!f->synced) { f->synced = 1; if (f->gate) x->n_unsynced--; }
        if (c->kind == GZ_CHAIN_WATCH_FAILED) f->failed = 1;
        break;
    case GZ_CHAIN_BROADCAST_RESULT:
        if (c->outcome == GZ_BROADCAST_REFUSED) return on_refused(x, c, out);
        if (c->outcome == GZ_BROADCAST_ACCEPTED) on_accepted(x, c);
        return GZ_OK;
    default:
        return GZ_OK;                                            /* PENDING holds the factory */
    }
    return decide(x, out);
}

int gz_xe_step_state(const gz_xe_t *x, size_t i)
{
    size_t first;
    if (!x || !x->have_plan || i >= x->plan.n_steps) return 0;
    {
        size_t node = x->plan.step[i].node;
        uint32_t c = node_conf(x, node);
        if (c >= x->plan.c.B) return GZ_XE_ST_BURIED;
        if (c >= 1) return GZ_XE_ST_CONFIRMED;
        /* Before the chain view has answered for the step (after a start, or
         * an ended exit, which watches nothing), the journal's word for it
         * (engineering review of #135, M5). */
        if (!x->in[node].synced && !x->txw[node].synced &&
            (x->st[i].state == GZ_XE_ST_BURIED || x->st[i].state == GZ_XE_ST_CONFIRMED))
            return x->st[i].state;
    }
    if (x->st[i].state == GZ_XE_ST_SENT) return GZ_XE_ST_SENT;
    if (!x->started) return GZ_XE_ST_PENDING;
    for (first = 0; first < x->plan.n_steps; first++)
        if (node_conf(x, x->plan.step[first].node) == 0) break;
    if (i == first) return GZ_XE_ST_DUE;
    return i == first + 1 ? GZ_XE_ST_WAITING : GZ_XE_ST_PENDING;
}

int gz_xe_has_ended(const gz_xe_t *x, uint8_t *how)
{
    if (!x || !x->ended) return 0;
    if (how) *how = x->ended_how;
    return 1;
}

/* ---- the preview (host; 6.8 "The preview"; D6) ------------------------------ */

/* Each sweepable outpoint's state in the walk. */
enum { W_FREE = 0, W_TAKEN, W_OWN, W_ELSEWHERE, W_FAILED };

typedef struct {
    const gz_xe_t *x;
    const gz_xe_schedule_t *s;
} pv_ctx_t;

static uint32_t pv_conf(const due_view_t *v, size_t n)
{
    const gz_xe_schedule_t *s = ((const pv_ctx_t *)v->ctx)->s;
    uint32_t h = s->w_height[n];
    return h && v->tip >= h ? v->tip - h + 1 : 0;
}

static int pv_free(const due_view_t *v, int kind, size_t n, const gz_outpoint_t *o)
{
    (void)o;
    return ((const pv_ctx_t *)v->ctx)->s->w_state[kind - K_IN][n] == W_FREE;
}

/* What the engine knows of output (kind, n) now. An output not watched yet
 * is assumed unspent: the walk assumes no new spends. */
static uint8_t pv_initial(const gz_xe_t *x, int kind, size_t n)
{
    const gz_xe_fact_t *f = cfact(x, kind, n);
    const uint8_t *own = kind == K_IN ? x->plan.node[n].txid : NULL;
    gz_outpoint_t o;
    outpoint_of(x, kind, n, &o);
    if (in_sweep(x, &o)) return W_TAKEN;
    if (kind == K_IN && node_conf(x, n) > 0) return W_OWN;
    if (!f->watched) return W_FREE;
    if (f->failed) return W_FAILED;
    if (!f->known) return W_FREE;
    if (own && memcmp(f->spender, own, 32) == 0) return W_OWN;     /* its own tree transaction */
    if (our_sweep(x, f->spender)) return W_TAKEN;
    return f->conf == 0 ? W_FREE : W_ELSEWHERE;                    /* a stranger's mempool spend is raced */
}

/* The earliest tip after h at which anything can change; 0 when nothing can. */
static uint32_t pv_next(const due_view_t *v, const gz_xe_schedule_t *s, uint32_t h, int started, uint32_t s0)
{
    const gz_xe_plan_t *p = v->p;
    uint32_t next = 0, t;
#define PV_CAND(c) do { uint32_t c_ = (c); if (c_ > h && (next == 0 || c_ < next)) next = c_; } while (0)
    if (!started) PV_CAND(s0);
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
        if (s->w_slot[k]) PV_CAND(s->w_slot[k]);
    if (!started) return next;
    for (size_t n = 0; n < p->n_nodes; n++) {
        const gz_xe_node_t *nd = &p->node[n];
        uint32_t ph = nd->parent == GZ_XE_FUNDING ? 0 : s->w_height[nd->parent], H = s->w_height[n];
        if (n > 0 && ph && nd->cltv && s->w_state[0][n] == W_FREE && !owed_below(p, nd->first, nd->count)
            && v->hold[0][n].fee_count < GZ_XE_FEE_HOLD) {
            t = nd->cltv > ph ? nd->cltv : ph;
            PV_CAND(t > h ? t : h + 1);
        }
        if (nd->kind != GZ_NODE_LEAF_STATE || !H) continue;
        if (nd->chan_cltv && s->w_state[1][n] == W_FREE && !owed_below(p, nd->first, 1)
            && v->hold[1][n].fee_count < GZ_XE_FEE_HOLD) {
            t = nd->chan_cltv > H ? nd->chan_cltv : H;
            PV_CAND(t > h ? t : h + 1);
        }
        if (nd->spare_csv && s->w_state[2][n] == W_FREE && v->hold[2][n].fee_count < GZ_XE_FEE_HOLD) {
            t = H + nd->spare_csv - 1;
            PV_CAND(t > h ? t : h + 1);
        }
    }
#undef PV_CAND
    return next;
}

static void pv_held(const gz_xe_t *x, gz_xe_schedule_t *s)
{
    const gz_xe_plan_t *p = &x->plan;
    for (size_t n = 0; n < p->n_nodes; n++) {
        const gz_xe_node_t *nd = &p->node[n];
        for (int kind = K_IN; kind <= K_SPARE; kind++) {
            uint8_t st = s->w_state[kind - K_IN][n], why = 0;
            const gz_xe_hold_t *h = kind == K_IN ? &x->hold_in[n] : kind == K_CHAN ? &x->hold_chan[n] : &x->hold_spare[n];
            gz_xe_pv_held_t *e;
            if (kind == K_IN ? (n == 0 || !s->w_height[nd->parent]) : (nd->kind != GZ_NODE_LEAF_STATE || !s->w_height[n]))
                continue;                                          /* not reachable without new spends */
            if (st == W_TAKEN || st == W_OWN) continue;
            if (st == W_FAILED) why = GZ_XE_HELD_WATCH;
            else if (st == W_ELSEWHERE) why = GZ_XE_HELD_ELSEWHERE;
            else if (kind != K_SPARE && owed_below(p, nd->first, kind == K_IN ? nd->count : 1u)) why = GZ_XE_HELD_OWED;
            else if (h->fee_count >= GZ_XE_FEE_HOLD) why = GZ_XE_HELD_FLOOR;
            else if (kind == K_CHAN && nd->chan_cltv == 0) why = GZ_XE_HELD_NO_LEAF;
            if (!why || s->n_held >= GZ_XE_PV_MAX_IN) continue;
            e = &s->held[s->n_held++];
            memset(e, 0, sizeof *e);
            outpoint_of(x, kind, n, &e->outpoint);
            e->node = (uint16_t)n;
            e->what = kind == K_IN ? GZ_XE_OUT_INPUT : kind == K_CHAN ? GZ_XE_OUT_CHANNEL : GZ_XE_OUT_SPARE;
            e->why = why;
        }
    }
}

gz_xe_pv_err_t gz_xe_preview_host(const gz_xe_t *x, uint32_t tip, int start_now, gz_xe_schedule_t *out)
{
    const gz_xe_plan_t *p;
    pv_ctx_t c;
    due_view_t v;
    gz_xe_sweep_in_t cand[GZ_XE_MAX_SWEEP_IN];
    uint32_t h, s0 = 0, B, rate;
    int started, need_kick, no_offer;
    uint32_t guard = 0;
    if (!x || !out) return GZ_XE_PV_ARGUMENT;
    if (!x->have_plan) return GZ_XE_PV_NO_PLAN;
    p = &x->plan;
    if (!p->host) return GZ_XE_PV_ARGUMENT;
    if (p->profile != GZ_XE_PROFILE_INTERIM) return GZ_XE_PV_PAYOUT;
    if (x->ended) return GZ_XE_PV_ENDED;
    if (!x->tip_known || !x->tip_synced || x->n_unsynced || tip != x->tip) return GZ_XE_PV_IN_DOUBT;
    memset(out, 0, offsetof(gz_xe_schedule_t, tx));
    memset(out->w_height, 0, sizeof out->w_height);
    memset(out->w_state, 0, sizeof out->w_state);
    memset(out->w_slot, 0, sizeof out->w_slot);
    out->tip = tip;
    out->started = x->started;
    B = p->c.B;
    started = x->started;
    if (!started) {
        /* A planned engine decides at every synced tip: its funding is
         * unspent, or its start or end is due at this very tip. */
        const gz_xe_fact_t *f = &x->in[0];
        uint32_t ab = gz_xe_auto_begin(p);
        if (!f->watched || f->failed || (f->known && f->conf)) return GZ_XE_PV_IN_DOUBT;
        if (start_now) s0 = tip;
        else if (ab == 0) s0 = 0;
        else s0 = ab > tip ? ab : tip;
        need_kick = s0 != 0;
        out->start_tip = s0;
    } else {
        const gz_xe_fact_t *f = &x->in[0];
        need_kick = node_conf(x, 0) == 0 && !f->failed && !(f->known && f->conf);
    }
    for (size_t n = 0; n < p->n_nodes; n++) {
        uint32_t k = node_conf(x, n);
        out->w_height[n] = k == 0 ? 0 : k >= tip ? 1 : tip - k + 1;
        out->w_state[0][n] = pv_initial(x, K_IN, n);
        if (p->node[n].kind == GZ_NODE_LEAF_STATE) {
            out->w_state[1][n] = pv_initial(x, K_CHAN, n);
            out->w_state[2][n] = pv_initial(x, K_SPARE, n);
        }
    }
    for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++) {
        const gz_xe_sweep_t *sw = &x->sweep[k];
        const gz_xe_fact_t *f;
        int kind;
        size_t idx;
        if (!sw->used) continue;
        out->w_slot[k] = tip + B;                                   /* mined in the next block */
        f = locate(x, &sw->in[0], &kind, &idx) ? cfact(x, kind, idx) : NULL;
        if (f && f->known && f->conf && f->height && memcmp(f->spender, sw->txid, 32) == 0)
            out->w_slot[k] = f->height + B - 1;
        if (out->w_slot[k] <= tip) out->w_slot[k] = tip + 1;
    }
    c.x = x;
    c.s = out;
    view_init(x, &v);
    if (!x->started) v.rate = auto_rate(x);                         /* the rate its start will save */
    v.conf = pv_conf;
    v.free = pv_free;
    v.ctx = &c;
    no_offer = started && x->port_tip_known && x->port_tip == tip;
    for (h = tip; guard < 4u * GZ_XE_PV_MAX_IN * (B + 2u); guard++) {
        size_t n_c;
        if (!started && s0 && h >= s0) started = 1;
        if (started && need_kick) {                                 /* sent (again) at h, mined at h + 1 */
            gz_xe_pv_tx_t *t = &out->tx[out->n_tx++];
            memset(t, 0, sizeof *t);
            t->kind = GZ_XE_PV_TREE;
            t->tip = h;
            t->amount_in = p->node[0].in_amount;
            out->w_height[0] = h + 1;
            need_kick = 0;
        }
        if (started) {
            for (size_t k = 0; k < GZ_XE_MAX_SWEEPS; k++)
                if (out->w_slot[k] && out->w_slot[k] <= h) out->w_slot[k] = 0;
            v.tip = h;
            if (!(h == tip && no_offer) && (n_c = due_set(&v, cand, &rate)) != 0) {
                size_t k;
                for (k = 0; k < GZ_XE_MAX_SWEEPS && out->w_slot[k]; k++) {}
                if (k < GZ_XE_MAX_SWEEPS && out->n_tx < GZ_XE_PV_MAX_TX && out->n_in + n_c <= GZ_XE_PV_MAX_IN) {
                    gz_xe_pv_tx_t *t = &out->tx[out->n_tx++];
                    memset(t, 0, sizeof *t);
                    t->kind = GZ_XE_PV_SWEEP;
                    t->tip = h;
                    t->rate = rate;
                    t->first_in = (uint32_t)out->n_in;
                    t->n_in = (uint32_t)n_c;
                    for (size_t i = 0; i < n_c; i++) {
                        const gz_xe_sweep_in_t *ci = &cand[i];
                        int kind = ci->what == GZ_XE_OUT_INPUT ? K_IN : ci->what == GZ_XE_OUT_CHANNEL ? K_CHAN : K_SPARE;
                        out->in[out->n_in++] = *ci;
                        out->w_state[kind - K_IN][ci->node] = W_TAKEN;
                        t->amount_in += ci->amount;
                        if (ci->lock > t->locktime) t->locktime = ci->lock;
                    }
                    out->w_slot[k] = h + B;                         /* mined at h + 1, B deep at h + B */
                }
            }
        }
        if ((h = pv_next(&v, out, h, started, s0)) == 0) break;
    }
    out->first_valid = out->n_tx ? out->tx[0].tip : 0;
    pv_held(x, out);
    return GZ_XE_PV_OK;
}

/* ---- payouts_held, the bundle's payout entries, the keep rule (piece J1) ----------- */

enum { PH_FUND = 2, PH_E = 4, PH_MEMBER = 6, PH_PAYOUTS = 8, PH_LEAF = 10 };
enum { BE_INDEX = 2, BE_KIND = 4, BE_TX = 6, BE_ANCHOR = 8, BE_CHILD = 10, BE_SPENT = 14 };
#define PH_ENTRY_FIXED (1u + 36u + 32u + 2u + 8u + 2u + GZ_XE_CHILD_LEN)

/* An unsigned one-input transaction of `ul` bytes in buf, signed in place
 * with one 64-byte witness item. 0 if `cap` is short. */
static int sign_in_place(uint8_t *buf, size_t ul, size_t cap, const uint8_t sig[64], size_t *len)
{
    uint8_t lock[4];
    if (ul < 10 || ul + 68 > cap) return 0;
    memcpy(lock, buf + ul - 4, 4);
    memmove(buf + 6, buf + 4, ul - 8);                 /* the body, after the marker and flag */
    buf[4] = 0; buf[5] = 1;
    buf[ul - 2] = 1; buf[ul - 1] = 64;                 /* one witness item of 64 bytes */
    memcpy(buf + ul, sig, 64);
    memcpy(buf + ul + 64, lock, 4);
    *len = ul + 68;
    return 1;
}

int gz_xe_held_admitted(void)
{
    return gz_ax_admit(GZ_AX_PAYOUT) == GZ_AX_OK && gz_ax_admit(GZ_AX_DISTRIBUTION) == GZ_AX_OK &&
           gz_ax_admit(GZ_AX_TREE) == GZ_AX_OK;
}

gz_xe_held_err_t gz_xe_held_make(const uint8_t scope[32], const gz_tree_t *t, const gz_payouts_t *ps,
                                 const uint8_t (*scripts)[34], uint32_t own, const uint8_t (*payout_sigs)[64],
                                 const uint8_t leaf_sig[64],
                                 int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount,
                                               const uint8_t script[34]),
                                 void *verify_ctx, gz_xe_held_t *out)
{
    const gz_tree_node_t *leaf;
    size_t len;
    uint8_t sh[32];
    int solo;
    GZ_AX_LABEL(PAYOUT);         /* spec/safety-rule.md 3b and 3b.1: the held set, journaled as payouts_held: */
    GZ_AX_LABEL(DISTRIBUTION);   /* its payouts, its one distribution */
    GZ_AX_LABEL(TREE);           /* and the member's leaf transaction */
    if (!gz_xe_held_admitted()) return GZ_XE_HELD_FAMILY;   /* first: nothing is made */
    solo = t && t->leaf_form == GZ_TREE_LEAF_FORM_SOLO;
    if (!scope || !t || !ps || !scripts || !payout_sigs || (solo ? leaf_sig != NULL : !leaf_sig) || !verify || !out || own >= t->n_members ||
        ps->n_members != t->n_members || ps->n > GZ_PAYOUT_MAX)
        return GZ_XE_HELD_ARGUMENT;
    memset(out, 0, offsetof(gz_xe_held_t, work));
    memcpy(out->scope, scope, 32);
    memcpy(out->funding.txid, ps->p[0].spent_txid, 32);
    out->funding.vout = ps->p[0].spent_vout;
    out->end_height = ps->end_height;
    out->member = own;
    for (uint16_t j = 0; j < ps->n; j++) {
        const gz_payout_t *p = &ps->p[j];
        gz_xe_held_payout_t *h;
        if (own < p->first || own >= (uint32_t)p->first + p->count) continue;   /* not on its path */
        if (out->n == GZ_XE_MAX_HELD) return GZ_XE_HELD_PATH;
        h = &out->p[out->n++];
        h->kind = p->kind;
        memcpy(h->spent.txid, p->spent_txid, 32);
        h->spent.vout = p->spent_vout;
        if (gz_payout_tx(ps, p, scripts, h->tx, sizeof h->tx, &len, h->txid, sh) != GZ_PAYOUT_OK) return GZ_XE_HELD_BAD_TX;
        h->own_index = (uint16_t)(own - p->first);
        h->own_amount = gz_payout_amount(ps, p, own);
        if (!sign_in_place(h->tx, len, sizeof h->tx, payout_sigs[j], &len)) return GZ_XE_HELD_PATH;
        h->len = (uint16_t)len;
        if (verify(verify_ctx, h->tx, h->len, p->spent_amount, p->spent_script) != 1) return GZ_XE_HELD_BAD_SIGNATURE;
        gz_xe_anchor_child(h->txid, (uint32_t)p->count, h->child);   /* the members' outputs, then the anchor */
    }
    if (solo) return GZ_XE_HELD_OK;                     /* no leaf transaction (journal.md 9.4) */
    leaf = &t->node[t->leaf_state[own]];
    if (leaf->tx_len > sizeof out->leaf) return GZ_XE_HELD_PATH;
    memcpy(out->leaf, leaf->tx, leaf->tx_len);
    if (!sign_in_place(out->leaf, leaf->tx_len, sizeof out->leaf, leaf_sig, &len)) return GZ_XE_HELD_PATH;
    out->leaf_len = (uint16_t)len;
    if (verify(verify_ctx, out->leaf, out->leaf_len, leaf->spent_amount, leaf->spent_script) != 1)
        return GZ_XE_HELD_BAD_SIGNATURE;
    return GZ_XE_HELD_OK;
}

size_t gz_xe_held_encode(const gz_xe_held_t *h, uint8_t *buf, size_t cap)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    size_t total = 0;
    uint8_t *v;
    if (!h || !buf || h->n > GZ_XE_MAX_HELD) return 0;
    put(&e, F_SCOPE, h->scope, 32);
    put_outpoint(&e, PH_FUND, &h->funding);
    put_u32(&e, PH_E, h->end_height);
    put_u32(&e, PH_MEMBER, h->member);
    for (size_t k = 0; k < h->n; k++) total += PH_ENTRY_FIXED + h->p[k].len;
    if ((v = put_hdr(&e, PH_PAYOUTS, total)) != NULL)
        for (size_t k = 0; k < h->n; k++) {
            const gz_xe_held_payout_t *p = &h->p[k];
            v[0] = p->kind;
            memcpy(v + 1, p->spent.txid, 32);
            gz_put_u32(v + 33, p->spent.vout);
            memcpy(v + 37, p->txid, 32);
            gz_put_u16(v + 69, p->own_index);
            gz_put_u64(v + 71, p->own_amount);
            gz_put_u16(v + 79, p->len);
            memcpy(v + 81, p->tx, p->len);
            memcpy(v + 81 + p->len, p->child, GZ_XE_CHILD_LEN);
            v += PH_ENTRY_FIXED + p->len;
        }
    if (h->leaf_len) put(&e, PH_LEAF, h->leaf, h->leaf_len);      /* a solo set has none */
    return e.st == GZ_OK ? e.at : 0;
}

/* A held payout's bytes against its own fields and E (gz_xe_held_decode). */
static int held_payout_ok(gz_xe_held_t *h, const gz_xe_held_payout_t *p)
{
    gz_tx_info_t info;
    const uint8_t *op, *script;
    size_t bl, sl;
    uint32_t seq;
    uint64_t amount;
    uint8_t want[36], got[32], child[GZ_XE_CHILD_LEN];
    int wit;
    if (p->kind < GZ_PAYOUT_DISTRIBUTION || p->kind > GZ_PAYOUT_SPARE) return 0;
    if (!gz_xe_strip_witness(p->tx, p->len, h->work, sizeof h->work, &bl, &wit) || !wit) return 0;
    if (!gz_tx_parse(h->work, bl, &info) || info.version != GZ_TREE_TX_VERSION || info.n_in != 1 || info.n_out < 2 ||
        info.locktime != h->end_height)
        return 0;
    if (!gz_tx_input(h->work, bl, &info, 0, &op, &sl, &seq) || sl != 0) return 0;
    op_bytes(&p->spent, want);
    if (memcmp(op, want, 36) != 0) return 0;
    if (seq != (p->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_PAYOUT_DIST_NSEQUENCE : GZ_TREE_D2_NSEQUENCE)) return 0;
    if (!gz_tx_output(h->work, bl, &info, info.n_out - 1, &amount, &script, &sl) || amount != GZ_TREE_ANCHOR_SAT ||
        sl != 4 || memcmp(script, P2A, 4) != 0)
        return 0;
    if ((size_t)p->own_index + 1u >= info.n_out || !gz_tx_output(h->work, bl, &info, p->own_index, &amount, &script, &sl) ||
        amount != p->own_amount)
        return 0;
    gz_tx_txid(h->work, bl, got);
    if (memcmp(got, p->txid, 32) != 0) return 0;
    gz_xe_anchor_child(p->txid, (uint32_t)(info.n_out - 1), child);
    return memcmp(child, p->child, GZ_XE_CHILD_LEN) == 0;
}

int gz_xe_held_decode(const uint8_t *bytes, size_t len, gz_xe_held_t *out)
{
    return held_decode(bytes, len, 0, out);
}

static const uint8_t HELD_FIELDS[] = { F_SCOPE, PH_FUND, PH_E, PH_MEMBER, PH_PAYOUTS, PH_LEAF };

int gz_xe_form_known(const gz_record_t *rec, int solo)
{
    gz_bytes_t v;
    if (!rec || (rec->type != GZ_XE_REC_PLAN && rec->type != GZ_XE_REC_PAYOUTS_HELD)) return 1;
    if (rec->type == GZ_XE_REC_PLAN)
        return !field_unknown(rec->bytes, PLAN_FIELDS, sizeof PLAN_FIELDS) &&           /* RULE-EXIT:FORM_PLAN_FIELDS */
               (solo || gz_rec_find(rec->bytes, PL_SOLO, &v) != 1);                     /* RULE-EXIT:FORM_PLAN_SOLO */
    return !field_unknown(rec->bytes, HELD_FIELDS, sizeof HELD_FIELDS) &&               /* RULE-EXIT:FORM_HELD_FIELDS */
           (solo || gz_rec_find(rec->bytes, PH_LEAF, &v) != 0);         /* RULE-EXIT:FORM_HELD_SOLO */
}

/* `solo_ok`: a set with no leaf transaction, a solo tree's, is read too (journal.md 9.4). */
static int held_decode(const uint8_t *bytes, size_t len, int solo_ok, gz_xe_held_t *out)
{
    gz_bytes_t s, v;
    size_t at = 0, bl;
    unsigned n_kind[GZ_PAYOUT_SPARE + 1] = { 0 };
    int wit;
    if (!bytes || !out) return 0;
    s.data = bytes; s.len = len;
    memset(out, 0, offsetof(gz_xe_held_t, work));
    if (!fields_ok(s, HELD_FIELDS, sizeof HELD_FIELDS) || !field(s, F_SCOPE, 32, &v)) return 0;
    memcpy(out->scope, v.data, 32);
    if (!field(s, PH_FUND, 36, &v)) return 0;
    get_outpoint(v.data, &out->funding);
    if (!field(s, PH_E, 4, &v) || (out->end_height = gz_get_u32(v.data)) == 0 || out->end_height >= 500000000u) return 0;
    if (!field(s, PH_MEMBER, 4, &v)) return 0;
    out->member = gz_get_u32(v.data);
    if (!field(s, PH_PAYOUTS, 0, &v)) return 0;
    while (at < v.len) {
        gz_xe_held_payout_t *p;
        size_t tl;
        if (out->n == GZ_XE_MAX_HELD || v.len - at < PH_ENTRY_FIXED) return 0;
        p = &out->p[out->n++];
        p->kind = v.data[at];
        memcpy(p->spent.txid, v.data + at + 1, 32);
        p->spent.vout = gz_get_u32(v.data + at + 33);
        memcpy(p->txid, v.data + at + 37, 32);
        p->own_index = gz_get_u16(v.data + at + 69);
        p->own_amount = gz_get_u64(v.data + at + 71);
        tl = gz_get_u16(v.data + at + 79);
        if (tl > sizeof p->tx || v.len - at - PH_ENTRY_FIXED < tl) return 0;
        p->len = (uint16_t)tl;
        memcpy(p->tx, v.data + at + 81, tl);
        memcpy(p->child, v.data + at + 81 + tl, GZ_XE_CHILD_LEN);
        at += PH_ENTRY_FIXED + tl;
        if (!held_payout_ok(out, p)) return 0;
        n_kind[p->kind]++;
    }
    /* the distribution spends the funding output; one channel payout; a spare payout at most */
    if (n_kind[GZ_PAYOUT_DISTRIBUTION] != 1 || n_kind[GZ_PAYOUT_CHANNEL] != 1 || n_kind[GZ_PAYOUT_SPARE] > 1) return 0;
    for (size_t k = 0; k < out->n; k++)
        if (out->p[k].kind == GZ_PAYOUT_DISTRIBUTION && !same_op(&out->p[k].spent, &out->funding)) return 0;
    if (solo_ok && gz_rec_find(s, PH_LEAF, &v) == 0) return n_kind[GZ_PAYOUT_SPARE] == 0;
    if (!field(s, PH_LEAF, 0, &v) || v.len > sizeof out->leaf) return 0;
    if (!gz_xe_strip_witness(v.data, v.len, out->work, sizeof out->work, &bl, &wit) || !wit) return 0;
    memcpy(out->leaf, v.data, v.len);
    out->leaf_len = (uint16_t)v.len;
    return 1;
}

size_t gz_xe_bundle_payout(gz_xe_held_t *h, size_t i, uint8_t *buf, size_t cap)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    const gz_xe_held_payout_t *p;
    size_t bl;
    int wit;
    gz_tx_info_t info;
    if (!h || !buf || i >= h->n || i > 255) return 0;
    p = &h->p[i];
    if (!gz_xe_strip_witness(p->tx, p->len, h->work, sizeof h->work, &bl, &wit) || !wit ||
        !gz_tx_parse(h->work, bl, &info) || info.locktime != h->end_height || info.n_out < 2)
        return 0;                                      /* refused at write: a lock time other than E */
    put_u8(&e, BE_INDEX, (uint8_t)i);
    put_u8(&e, BE_KIND, p->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_KIND_DISTRIBUTION : GZ_XE_KIND_PAYOUT);
    put(&e, BE_TX, p->tx, p->len);
    put_u8(&e, BE_ANCHOR, (uint8_t)(info.n_out - 1));
    put(&e, BE_CHILD, p->child, GZ_XE_CHILD_LEN);
    if (p->kind != GZ_PAYOUT_DISTRIBUTION) put_outpoint(&e, BE_SPENT, &p->spent);
    return e.st == GZ_OK ? e.at : 0;
}

int gz_xe_bundle_payout_check(const uint8_t *entry, size_t len, uint32_t end_height, uint8_t *work, size_t cap)
{
    static const uint8_t allowed[] = { BE_INDEX, BE_KIND, BE_TX, BE_ANCHOR, BE_CHILD, BE_SPENT };
    gz_bytes_t s, kind, tx, anchor, child, spent;
    gz_tx_info_t info;
    const uint8_t *op;
    size_t sl, bl;
    uint32_t seq;
    int wit, r;
    uint8_t want[36], txid[32], c[GZ_XE_CHILD_LEN];
    gz_outpoint_t o;
    if (!entry || !work) return 0;
    s.data = entry; s.len = len;
    if (!fields_ok(s, allowed, sizeof allowed) || !field(s, BE_KIND, 1, &kind) || !field(s, BE_TX, 0, &tx) ||
        !field(s, BE_ANCHOR, 1, &anchor) || !field(s, BE_CHILD, GZ_XE_CHILD_LEN, &child))
        return 0;
    if (kind.data[0] != GZ_XE_KIND_PAYOUT && kind.data[0] != GZ_XE_KIND_DISTRIBUTION) return 0;
    if (!gz_xe_strip_witness(tx.data, tx.len, work, cap, &bl, &wit) || !wit ||
        !gz_tx_parse(work, bl, &info) || info.n_in != 1 || info.locktime != end_height ||
        anchor.data[0] + 1u != info.n_out || !gz_tx_input(work, bl, &info, 0, &op, &sl, &seq))
        return 0;                                      /* refused at read: a lock time other than E */
    if ((r = gz_rec_find(s, BE_SPENT, &spent)) < 0) return 0;
    if (kind.data[0] == GZ_XE_KIND_PAYOUT) {           /* a payout names the shared output it spends */
        if (r != 1 || spent.len != 36) return 0;
        get_outpoint(spent.data, &o);
        op_bytes(&o, want);
        if (memcmp(op, want, 36) != 0) return 0;
    } else if (r == 1) {
        return 0;
    }
    gz_tx_txid(work, bl, txid);
    gz_xe_anchor_child(txid, anchor.data[0], c);
    return memcmp(c, child.data, GZ_XE_CHILD_LEN) == 0;
}

int gz_xe_keep_record(uint32_t type, int factory_ended_or_dead)
{
    switch (type) {
    case GZ_XE_REC_PLAN: case GZ_XE_REC_STARTED: case GZ_XE_REC_STEP: case 0x00070008u /* coin_reserved */:
    case 0x0007000au /* fee_child */: case GZ_XE_REC_ENDED: case GZ_XE_REC_SWEEP: case GZ_XE_REC_SWEEP_DONE:
    case GZ_XE_REC_RELEASE: case GZ_XE_REC_SEEN: case 0x00080004u /* response_sent */:
    case GZ_XE_REC_PAYOUTS_HELD: case GZ_XE_REC_FORCE_PLAN: case GZ_XE_REC_END_LOSS: case GZ_XE_REC_SPEND:
    case 0x0007002eu /* payout_hold (solo-4, gazpacho/exit_solo.h) */:
        return !factory_ended_or_dead;
    case 0x00070014u /* exit_destination */: case 0x00070018u /* exit_dest_returned */:
        return 1;                                      /* never compacted */
    default:
        return 0;                                      /* not this rule's */
    }
}

/* ---- the payout procedure (member, design 2; exit.md 6.4; pieces W1, W2) ---------- */

/* Where held payout j sits on the plan's path: the plan node whose input it
 * spends (0 the distribution, 1 .. L - 1 a tree payout, L the kickoff payout
 * on the leaf kickoff's output, B0-1), or for the leaf's outputs K_CHAN /
 * K_SPARE with node L. 1, or 0. */
static int pay_place(const gz_xe_plan_t *p, const gz_xe_held_payout_t *h, int *kind, size_t *node)
{
    gz_outpoint_t in;
    size_t L;
    if (p->n_nodes < (p->solo ? 1u : 2u)) return 0;
    L = (size_t)p->n_nodes - 1u;
    if (p->solo ? h->kind == GZ_PAYOUT_SPARE : p->node[L].kind != GZ_NODE_LEAF_STATE) return 0;
    switch (h->kind) {
    case GZ_PAYOUT_DISTRIBUTION:
        *kind = K_IN; *node = 0;
        return same_op(&h->spent, &p->funding);
    case GZ_PAYOUT_TREE:
        for (size_t k = 1; k <= L; k++) {
            input_of(p, k, &in);
            if (same_op(&h->spent, &in)) { *kind = K_IN; *node = k; return 1; }
        }
        return 0;
    case GZ_PAYOUT_CHANNEL:
    case GZ_PAYOUT_SPARE:
        *kind = h->kind == GZ_PAYOUT_CHANNEL ? K_CHAN : K_SPARE;
        *node = L;
        return memcmp(h->spent.txid, p->node[L].txid, 32) == 0 && h->spent.vout == (h->kind == GZ_PAYOUT_CHANNEL ? p->chan_vout : 1u);
    default:
        return 0;
    }
}

/* The held payouts are exactly those of the member plan's path (exit.md
 * 3.3): the same factory, E and member; one distribution, one tree payout
 * on every path input but the leaf transaction's, at most one kickoff payout
 * on the leaf transaction's input (B0-1: the signing check requires it where
 * the leaf has one member; a held set without it walks the leaf transaction,
 * as before), one channel payout, at most one spare payout; and its leaf
 * transaction the plan's own. */
static int held_fits_plan(const gz_xe_t *x, const gz_xe_plan_t *p, const gz_xe_held_t *h)
{
    uint8_t seen[GZ_XE_MAX_NODES + 2] = { 0 };
    unsigned chan = 0, spare = 0;
    size_t L;
    if (p->host || p->n_nodes < (p->solo ? 1u : 2u) || p->n_steps != p->n_nodes) return 0;
    L = (size_t)p->n_nodes - 1u;
    if (memcmp(h->scope, x->scope, 32) != 0 || !same_op(&h->funding, &p->funding) || h->end_height != p->end_height
        || h->member != p->member)
        return 0;
    if (p->solo ? h->leaf_len != 0 : h->leaf_len != p->step[L].len || memcmp(h->leaf, p->step[L].tx, h->leaf_len) != 0) return 0;
    for (size_t j = 0; j < h->n; j++) {
        int kind;
        size_t node;
        if (!pay_place(p, &h->p[j], &kind, &node)) return 0;
        if (kind == K_IN) { if (seen[node]++) return 0; }
        else if (kind == K_CHAN) chan++;
        else spare++;
    }
    for (size_t k = 0; k < L + p->solo; k++)            /* a solo tree: every output into a node, the last one's too */
        if (seen[k] != 1) return 0;
    return chan == 1 && spare <= 1;
}

static int held_fits(const gz_xe_t *x, const gz_xe_held_t *h)
{
    return held_fits_plan(x, &x->plan, h);
}

/* 1: `spender` is the member's own held payout of the output (kind, node). */
static int own_payout(const gz_xe_t *x, int kind, size_t node, const uint8_t spender[32])
{
    for (size_t j = 0; x->have_held && !x->plan.host && j < x->held.n; j++) {
        int k;
        size_t n;
        if (pay_place(&x->plan, &x->held.p[j], &k, &n) && k == kind && n == node
            && memcmp(x->held.p[j].txid, spender, 32) == 0)
            return 1;
    }
    return 0;
}

/* Held payout j's fact: the watch on the output it spends. */
static gz_xe_fact_t *pay_fact(gz_xe_t *x, size_t j, int *kind, size_t *node)
{
    if (!pay_place(&x->plan, &x->held.p[j], kind, node)) return NULL;
    return fact_of(x, *kind, *node);
}

/* The held payout spending node k's input (k < L), or -1. */
static int pay_on_input(const gz_xe_t *x, size_t k)
{
    for (size_t j = 0; j < x->held.n; j++) {
        int kind;
        size_t node;
        if (pay_place(&x->plan, &x->held.p[j], &kind, &node) && kind == K_IN && node == k) return (int)j;
    }
    return -1;
}

static int pay_of_kind(const gz_xe_t *x, uint8_t kind)
{
    for (size_t j = 0; j < x->held.n; j++)
        if (x->held.p[j].kind == kind) return (int)j;
    return -1;
}

static gz_status_t save_pay_step(gz_xe_t *x, size_t j, uint8_t state, uint32_t height, gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint8_t buf[192];
    enc_t e = { buf, sizeof buf, 0, GZ_OK };
    gz_record_t r;
    put(&e, F_SCOPE, x->scope, 32);
    put_u16(&e, SP_INDEX, (uint16_t)j);
    put(&e, SP_TXID, h->txid, 32);
    put_u8(&e, SP_STATE, state);
    put_u32(&e, SP_HEIGHT, height);
    put_u8(&e, SP_KIND, h->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_KIND_DISTRIBUTION : GZ_XE_KIND_PAYOUT);
    if (h->kind != GZ_PAYOUT_DISTRIBUTION) put_outpoint(&e, SP_SPENT, &h->spent);
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_STEP;
    r.bytes.data = buf;
    r.bytes.len = e.at;
    x->pst[j].state = state;
    return save(out, &r, 1);
}

/* Payout j with its anchor-only child, or with `child` (W2), as one package. */
static gz_status_t send_pay(gz_xe_t *x, size_t j, const uint8_t *child, size_t child_len, gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    gz_action_t a;
    gz_status_t st;
    if (!child) { child = h->child; child_len = GZ_XE_CHILD_LEN; }
    if ((size_t)h->len + child_len > sizeof x->work) return GZ_ERR_BUG;
    memcpy(x->work, h->tx, h->len);
    memcpy(x->work + h->len, child, child_len);
    CLEAR(&a);
    a.kind = GZ_ACTION_BROADCAST_PACKAGE;
    a.u.broadcast_package.txs.data = x->work;
    a.u.broadcast_package.txs.len = (size_t)h->len + child_len;
    a.u.broadcast_package.parent_len = h->len;
    if ((st = add(out, &a)) != GZ_OK) return st;
    x->pst[j].last_bcast = x->tip;
    x->pst[j].bcast_known = 1;
    return GZ_OK;
}

static uint64_t pay_spent_amount(const gz_xe_t *x, size_t j);

/* Payout j is due: saved `sent` before it is sent, then sent again at every new tip. */
static gz_status_t pay_due(gz_xe_t *x, size_t j, gz_action_list_t *out)
{
    gz_status_t st;
    if (x->pst[j].state == 0) {
        const gz_xe_held_payout_t *h = &x->held.p[j];
        uint64_t in = pay_spent_amount(x, j), paid, fee;
        /* B0-10, revfcb M-1: a payout's fee was fixed at signing and is shared by every party it pays, so
         * it can exceed the member's own amount. Refusing it saves no fee and can lose that amount: never
         * refused (FC-0), recorded over the cap when it is, at risk the input it spends. */
        if (!pkg_paid(x, h->tx, h->len, in, 1, &paid)) { paid = 0; fee = UINT64_MAX; }
        else fee = in - paid;
        x->pst[j].sent_tip = x->tip;
        if ((st = save_pay_step(x, j, GZ_XE_ST_SENT, x->tip, out)) != GZ_OK) return st;
        if ((st = spend_note(x, GZ_XE_SPEND_PAYOUT, h->txid, h->own_amount, fee, gz_fc_judge_fixed(fee, x->fee_cap),
                             in, NULL, out->count - 1u, out)) != GZ_OK)
            return st;
        return send_pay(x, j, NULL, 0, out);
    }
    /* again each tip, with the last own-output child it was sent with (revkpa N2: the anchor-only
     * one would be refused against it, a TRUC sibling paying less); after a refusal but the fee's, once its
     * backoff has passed (D-b012-15) */
    if (x->pst[j].retry_tip > x->tip) return GZ_OK;
    if (!x->pst[j].bcast_known || x->pst[j].last_bcast != x->tip)
        return send_pay(x, j, x->pst[j].child_len ? x->pst[j].child : NULL, x->pst[j].child_len, out);
    return GZ_OK;
}

/* Bring payout j's journaled state up to the chain's: confirmed, buried,
 * or (its own spend reported back at 0 confirmations) sent again. */
static gz_status_t pay_records(gz_xe_t *x, size_t j, gz_action_list_t *out)
{
    int kind;
    size_t node;
    const gz_xe_fact_t *f = pay_fact(x, j, &kind, &node);
    uint32_t c;
    uint8_t now = x->pst[j].state;
    if (!f || !f->known || memcmp(f->spender, x->held.p[j].txid, 32) != 0) return GZ_OK;
    c = confs(x, f);
    if (c >= x->plan.c.B && now < GZ_XE_ST_BURIED) return save_pay_step(x, j, GZ_XE_ST_BURIED, f->height, out);
    if (c >= 1 && c < x->plan.c.B && now < GZ_XE_ST_CONFIRMED) return save_pay_step(x, j, GZ_XE_ST_CONFIRMED, f->height, out);
    if (c == 0 && now >= GZ_XE_ST_CONFIRMED) {
        x->pst[j].bcast_known = 0;
        x->pst[j].retry_tip = 0;                                  /* out of a block: sent again at once */
        x->pst[j].other_n = 0;
        return save_pay_step(x, j, GZ_XE_ST_SENT, x->tip, out);
    }
    return GZ_OK;
}

/* The fee and virtual size of a signed one-input transaction spending `amount`. */
static int tx_fee_vsize(gz_xe_t *x, const uint8_t *tx, size_t len, uint64_t amount, uint64_t *fee, uint64_t *vsize)
{
    gz_tx_info_t info;
    const uint8_t *script;
    size_t bl, sl;
    uint64_t v, sum = 0;
    int wit;
    if (!gz_xe_strip_witness(tx, len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info))
        return 0;
    for (size_t o = 0; o < info.n_out; o++) {
        if (!gz_tx_output(x->work2, bl, &info, o, &v, &script, &sl)) return 0;
        sum += v;
    }
    if (sum > amount) return 0;
    *fee = amount - sum;
    *vsize = (3u * (uint64_t)bl + (uint64_t)len + 3u) / 4u;
    return 1;
}

/* The value payout j spends. */
static uint64_t pay_spent_amount(const gz_xe_t *x, size_t j)
{
    int kind;
    size_t node;
    if (!pay_place(&x->plan, &x->held.p[j], &kind, &node)) return 0;
    if (kind == K_CHAN) return x->plan.node[node].chan_amount;
    if (kind == K_SPARE) return x->plan.node[node].spare_amount;
    return x->plan.node[node].in_amount;
}

/* What the member gets below path node k once node k's own transaction is
 * on chain: the next payout down, or at the leaf its channel and spare
 * payouts (exit.md 6.4 step 2: the competitor is the path's own transaction). */
static uint64_t below_value(const gz_xe_t *x, size_t k)
{
    size_t L = (size_t)x->plan.n_nodes - 1u;
    int j;
    if (k + 1u < L) {
        j = pay_on_input(x, k + 1u);
        return j < 0 ? 0 : x->held.p[j].own_amount;
    }
    /* below the leaf kickoff: its kickoff payout when held (B0-1) */
    if (k + 1u == L && (j = pay_on_input(x, L)) >= 0) return x->held.p[j].own_amount;
    uint64_t v = 0;
    if ((j = pay_of_kind(x, GZ_PAYOUT_CHANNEL)) >= 0) v += x->held.p[j].own_amount;
    if ((j = pay_of_kind(x, GZ_PAYOUT_SPARE)) >= 0) v += x->held.p[j].own_amount;
    return v;
}

/* W2's budget: the gain of payout j over the competitor `spender` of its
 * output, not the whole amount (exit.md 6.4 step 2). */
static uint64_t pay_gain(const gz_xe_t *x, size_t j, int kind, size_t node, const uint8_t spender[32])
{
    uint64_t mine = x->held.p[j].own_amount, theirs = 0;
    if (kind == K_IN) {
        /* only the path's own transaction is known; any other spender of a path
         * input may be a close the member co-signed (a friendly close at E-1, a
         * rotation close at E-3, exit.md 3.1) that pays the member: no budget,
         * fail closed (rev2nd193 M1) */
        if (node >= (size_t)x->plan.n_nodes || memcmp(spender, x->plan.node[node].txid, 32) != 0) return 0;
        /* The kickoff payout against the leaf transaction stuck in a mempool
         * (B0-1; exit.md 6.4 step 2, KP): a competitor stuck in a mempool pays
         * the member nothing while it is stuck, so 5.4's budget on the whole
         * payout, a quarter of it, not the gain over the payouts below. */
        if (node == (size_t)x->plan.n_nodes - 1u) return mine / GZ_XE_PAY_BUDGET_DIV;
        theirs = below_value(x, node);
    } else if (kind == K_CHAN) {
        /* the host's commitment pays the balance; unknown (never told since the
         * engine's init, a start included): no budget at all, fail closed (qr193 M1) */
        if (!x->owed_known) return 0;
        theirs = x->owed_sat;
    }
    return mine > theirs ? mine - theirs : 0;
}

/* What the member risks if the plan's leaf transaction wins the leaf
 * kickoff's output from kickoff payout j (B0-1 fix round 2, revkpa M1,
 * revkp2b M2; D-b012-14): what waiting for it can lose. Fix round 4
 * (revkp4a H1): the kickoff payout less only what the member secures without
 * the host once the leaf transaction confirms: b, what the host's commitment
 * pays it (unknown: nothing), never more than the channel payout; never the
 * spare payout, which races the host's 144-block CSV and whose anchor a host
 * can pin (revkp4b L1). Round 2's 510 (less the channel and spare payouts at
 * face value) counted the leaf's payouts as certain. 200,510 - 30,000 =
 * 170,510 at T1-4 with b = 30,000. The fee cap judges the bid against this,
 * not against 5.4's budget, which is only the bid's ceiling (FC-2: over the
 * cap only to rescue more than the fee). */
static uint64_t pay_risk(const gz_xe_t *x, size_t j)
{
    uint64_t mine = x->held.p[j].own_amount, sure = 0;
    int jc = pay_of_kind(x, GZ_PAYOUT_CHANNEL);
    if (x->owed_known) {
        sure = x->owed_sat;
        if (jc >= 0 && x->held.p[jc].own_amount < sure) sure = x->held.p[jc].own_amount;
    }
    return mine > sure ? mine - sure : 0;
}

/* The competitor's fee and virtual size when it is the path's own
 * transaction (its signed bytes are the plan's); 0 when it is unknown. */
static uint64_t competitor_fee_vs(gz_xe_t *x, int kind, size_t node, const uint8_t spender[32], uint64_t *vsize)
{
    uint64_t fee, vs;
    *vsize = 0;
    if (kind != K_IN || node >= x->plan.n_steps || memcmp(spender, x->plan.node[node].txid, 32) != 0) return 0;
    if (!tx_fee_vsize(x, x->plan.step[node].tx, x->plan.step[node].len, x->plan.node[node].in_amount, &fee, &vs))
        return 0;
    *vsize = vs;
    return fee;
}

static uint64_t competitor_fee(gz_xe_t *x, int kind, size_t node, const uint8_t spender[32])
{
    uint64_t vs;
    return competitor_fee_vs(x, kind, node, spender, &vs);
}

static gz_status_t pay_bump(gz_xe_t *x, size_t j, uint64_t bid, uint64_t gain, uint64_t pfee, gz_action_list_t *out);
static uint64_t raise_of(uint64_t last);
static int asked_still(const gz_xe_t *x, size_t j);
static int may_climb(const gz_xe_t *x, size_t j);
static gz_status_t pay_vs_leaf(gz_xe_t *x, size_t j, size_t node, const gz_xe_fact_t *f, uint64_t gain,
                               gz_action_list_t *out);

/* W2: payout j's output is spent only in a mempool by another transaction. */
static gz_status_t pay_conflict(gz_xe_t *x, size_t j, int kind, size_t node, const gz_xe_fact_t *f,
                                gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint64_t gain = pay_gain(x, j, kind, node, f->spender), pfee, pv, cfee, need, bid;
    /* The kickoff payout against the plan's leaf transaction (B0-1, KP 4) */
    if (kind == K_IN && node == (size_t)x->plan.n_nodes - 1u && gain != 0) return pay_vs_leaf(x, j, node, f, gain, out);
    /* The spare is never bumped (6.4 step 3); a host spend of it ends it. No gain, no key: wait. */
    if (h->kind == GZ_PAYOUT_SPARE || gain == 0 || !x->port.bump) {
        if (x->pst[j].conflict_noted) return GZ_OK;
        x->pst[j].conflict_noted = 1;
        return log_note(x, out, "payout_conflict_kept");
    }
    if (x->pst[j].bump_fee != 0 && x->pst[j].bump_tip == x->tip) return GZ_OK;   /* one bid a tip */
    if (!tx_fee_vsize(x, h->tx, h->len, pay_spent_amount(x, j), &pfee, &pv)) return GZ_ERR_BUG;
    cfee = competitor_fee(x, kind, node, f->spender);
    /* The first bid: the competitor's fee, plus the incremental relay fee on
     * the package; each later tip a quarter more; never above the gain. */
    need = cfee + ((pv + GZ_XE_CHILD_VSIZE) * GZ_XE_INCR_RELAY + 999u) / 1000u;
    bid = need > pfee ? need - pfee : 1u;
    if (x->pst[j].bump_fee != 0) bid = raise_of(x->pst[j].bump_fee);
    if (bid > gain) bid = gain;
    return pay_bump(x, j, bid, gain, pfee, out);
}

/* The kickoff payout against the plan's leaf transaction in a mempool (B0-1;
 * KP 4; fix rounds 1 and 2, revkpa L4, revkpb M2, revkp2a M1, revkp2b M1,
 * M2, L1; RD2-15f). First its anchor-only package, at once: it replaces an
 * unbumped leaf transaction (i), and is all a locked watcher (no `bump`
 * port) sends. Refused for the fee, in that tip (or, with no answer,
 * GZ_XE_CLIMB tips later): the payout with a child on the member's own
 * output out-paying the worst pin the leaf transaction can carry below the
 * market, a GZ_XE_PIN_VSIZE TRUC child that with the leaf transaction pays
 * just under the wallet's estimate: the leaf transaction's fee, plus the
 * estimate on the leaf's vsize and the pin's, plus the incremental relay fee
 * on this package (package RBF, BIP 125 rules 3 and 4), so any pin below the
 * estimate is replaced at once (ii, v; D-b012-16). Then a new bid only when the
 * estimate needs more, or the node refused the last for its fee (raise_of,
 * D-b012-15), and no climb once A of its bids were refused for their fee.
 * Never above the `budget`, a quarter of the whole payout (iii: a pin above it
 * is left; the payouts below follow if it confirms). The fee cap judges the
 * bid against what waiting can lose (pay_risk), so over the cap it goes while
 * below that and is asked once per cap otherwise (D-b012-14). B0-1 fix round
 * 4 reverts round 3's D-b012-21, which held the bid at 510 and waited for the
 * leaf transaction (revkp4a H1: the host then chooses when it confirms, takes
 * the channel output above b and races the spare's CSV; revkp4b M1: a 289-sat
 * pin froze the member indefinitely). */
static gz_status_t pay_vs_leaf(gz_xe_t *x, size_t j, size_t node, const gz_xe_fact_t *f, uint64_t budget,
                               gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint64_t pfee, pv, need, bid, r, lvs, cfee, last = x->pst[j].bump_fee;
    int now = x->pst[j].again && x->pst[j].again_tip == x->tip;
    if (!x->port.bump || x->pst[j].state == 0) return pay_due(x, j, out);
    if (last != 0 && x->pst[j].bump_tip == x->tip) return pay_due(x, j, out);          /* one bid a tip */
    if (!now && last == 0 && x->tip < x->pst[j].sent_tip + GZ_XE_CLIMB) return pay_due(x, j, out);
    if (!tx_fee_vsize(x, h->tx, h->len, pay_spent_amount(x, j), &pfee, &pv)) return GZ_ERR_BUG;
    r = x->port.fee_rate ? x->port.fee_rate(x->port.ctx) : 0;
    cfee = competitor_fee_vs(x, K_IN, node, f->spender, &lvs);
    need = cfee + (r * (GZ_XE_PIN_VSIZE + lvs) + 999u) / 1000u
           + ((pv + GZ_XE_CHILD_VSIZE) * GZ_XE_INCR_RELAY + 999u) / 1000u;
    bid = need > pfee ? need - pfee : 1u;
    if (last != 0) {
        if (bid <= last && !may_climb(x, j)) return pay_due(x, j, out);             /* the estimate met */
        if (bid < raise_of(last)) bid = raise_of(last);
    }
    if (bid > budget) bid = budget;
    if (bid <= last) return pay_due(x, j, out);                                      /* at the budget already */
    return pay_bump(x, j, bid, pay_risk(x, j), pfee, out);
}

/* The port's child for payout j (W2; B0-1): version 3, one input, the member's own output of the payout, one
 * output to the payout's own script (the member's) worth the payout's own amount less `bid` (fix round 3,
 * revkp3b L4: also when it is read back from the journal). 1 and its txid, or 0. */
static int child_ok(gz_xe_t *x, size_t j, const uint8_t *tx, size_t len, uint64_t bid, uint8_t txid[32])
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    gz_tx_info_t info;
    const uint8_t *op, *script;
    size_t bl, sl, own_len;
    uint32_t seq;
    uint64_t v;
    uint8_t want[32 + 4], own[64];
    int wit;
    /* the payout's own output's script */
    if (!gz_xe_strip_witness(h->tx, h->len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info)
        || !gz_tx_output(x->work2, bl, &info, h->own_index, &v, &script, &sl) || sl > sizeof own)
        return 0;
    memcpy(own, script, sl);
    own_len = sl;
    if (!gz_xe_strip_witness(tx, len, x->work2, sizeof x->work2, &bl, &wit) || !gz_tx_parse(x->work2, bl, &info)
        || info.version != GZ_TREE_TX_VERSION || info.n_in != 1 || !gz_tx_input(x->work2, bl, &info, 0, &op, &sl, &seq))
        return 0;
    memcpy(want, h->txid, 32);
    for (int k = 0; k < 4; k++) want[32 + k] = (uint8_t)((uint32_t)h->own_index >> (8 * k));
    if (memcmp(op, want, 36) != 0 || info.n_out != 1 || !gz_tx_output(x->work2, bl, &info, 0, &v, &script, &sl))
        return 0;
    if (sl != own_len || memcmp(script, own, sl) != 0 || bid > h->own_amount || v != h->own_amount - bid) return 0;
    gz_tx_txid(x->work2, bl, txid);
    return 1;
}

/* Payout j with a child on the member's own output paying `bid` (W2; B0-1),
 * judged by the fee cap against `gain` (0: nothing races it, so over the cap
 * it is refused and asked). */
static gz_status_t pay_bump(gz_xe_t *x, size_t j, uint64_t bid, uint64_t gain, uint64_t pfee, gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    size_t clen = 0;
    gz_status_t st;
    uint8_t ctxid[32];
    int vd;
    size_t save_at = out->count;
    /* Every caller sends no bid without the port (a locked watcher): reaching here without it is a bug, not a
     * call through a null pointer (fix round 2, revkp2b L3; D-b012-18). */
    if (!x->port.bump) return GZ_ERR_BUG;
    if (h->own_amount < bid + 330u) {                       /* a child output below P2TR dust: not sent */
        if (h->own_amount <= 330u) return GZ_OK;
        bid = h->own_amount - 330u;
    }
    /* B0-10: the bump by the fee cap, as its package (revfcb L-2, revfca L-2): the payout's fixed fee plus
     * the bid. The child races a competing spend that would take the gain, and pays from the member's own
     * output: over the cap it goes while the bid, the only part chosen now, is below the gain (FC-2); a
     * bid held at the gain itself saves nothing, so over the cap it is refused and asked (FC-3). */
    vd = gz_fc_judge_bump(pfee, bid, x->fee_cap, gain);
    /* Asked at this cap already: no second ask, and the payout goes on as it is. Only the ask is latched: a
     * bid within the cap, the market having fallen, is made and sent (fix round 3, revkp3b M1; D-b012-19). */
    if (vd == GZ_FC_ASK && asked_still(x, j)) return pay_due(x, j, out);
    if (!x->port.bump(x->port.ctx, x->scope, h->txid, h->own_index, h->own_amount, bid, x->bump, sizeof x->bump, &clen)
        || clen == 0 || clen > sizeof x->bump || !child_ok(x, j, x->bump, clen, bid, ctxid)) {
        x->port_refused++;
        return GZ_OK;
    }
    if (vd == GZ_FC_ASK) {
        /* asked once at this cap (revkpa L3), whatever the child's txid (revkp3b L1: a cap raised too little
         * is a new question, though the child is the same): no second ask until the cap changes, and the payout
         * goes on as it is, with its last child, every tip */
        if ((st = spend_note_child(x, GZ_XE_SPEND_BUMP, ctxid, h->own_amount - bid, gz_fc_package(pfee, bid), GZ_FC_ASK,
                                   gain, h->txid, out->count, NULL, 0, &x->pst[j].bids_refused, out)) != GZ_OK)
            return st;
        if ((st = log_note(x, out, "exit_spend_asked")) != GZ_OK) return st;
        x->pst[j].asked = 1;
        x->pst[j].asked_cap = x->fee_cap;
        return pay_due(x, j, out);
    }
    if (x->pst[j].state == 0) {
        /* sent with this child, not its anchor-only one: the anchor stays unspent, not a fee */
        uint64_t in = pay_spent_amount(x, j), paid, fee;
        if (!pkg_paid(x, h->tx, h->len, in, 0, &paid)) { paid = 0; fee = UINT64_MAX; }
        else fee = in - paid;
        x->pst[j].sent_tip = x->tip;
        if ((st = save_pay_step(x, j, GZ_XE_ST_SENT, x->tip, out)) != GZ_OK) return st;
        if ((st = spend_note(x, GZ_XE_SPEND_PAYOUT, h->txid, h->own_amount, fee, gz_fc_judge_fixed(fee, x->fee_cap),
                             in, NULL, out->count - 1u, out)) != GZ_OK)
            return st;
        save_at = out->count - 1u;
    }
    /* with the child's bytes and the count of refused bids, read back at a start (D-b012-17, D-b012-20) */
    if ((st = spend_note_child(x, GZ_XE_SPEND_BUMP, ctxid, h->own_amount - bid, gz_fc_package(pfee, bid), vd, gain, h->txid,
                               save_at, x->bump, clen, &x->pst[j].bids_refused, out)) != GZ_OK)
        return st;
    x->pst[j].bump_fee = bid;
    x->pst[j].bump_tip = x->tip;
    x->pst[j].bump_refused = 0;
    x->pst[j].bid_counted = 0;
    x->pst[j].asked = 0;                                   /* a bid sent: a later one over the cap is asked anew */
    memcpy(x->pst[j].child, x->bump, clen);
    x->pst[j].child_len = clen;
    memcpy(x->pst[j].child_txid, ctxid, 32);
    return send_pay(x, j, x->bump, clen, out);
}

/* The smallest raise of a child the node takes in place of the last (revkpa L2):
 * a quarter more, and at least the incremental relay fee on its 111 vB
 * (exit.md 5.3 (a)). */
static uint64_t raise_of(uint64_t last)
{
    uint64_t q = last / 4u, incr = (GZ_XE_CHILD_VSIZE * GZ_XE_INCR_RELAY + 999u) / 1000u;
    return last + (q > incr ? q : incr);
}

/* No second ask for payout j: asked over the fee cap at the cap still set (a bid within it still goes). */
static int asked_still(const gz_xe_t *x, size_t j)
{
    return x->pst[j].asked && x->pst[j].asked_cap == x->fee_cap;
}

/* Payout j's next bid may climb past its last whatever the estimate: the node refused the last for its fee
 * (D-b012-15), and fewer than A of its bids were refused for their fee, in this run and before a start
 * (fix round 3, revkp3b M2; D-b012-20). */
static int spare_racing(const gz_xe_t *x, size_t j);
static int may_climb(const gz_xe_t *x, size_t j)
{
    if (x->pst[j].bump_refused && spare_racing(x, j)) return 1;           /* D-b012-27: no A stop */
    return x->pst[j].bump_refused && x->pst[j].bids_refused < (x->plan.c.A ? x->plan.c.A : 1u);
}

/* Payout j is the spare payout racing the host's CSV sweep (B0-1 fix round 5, revkp5b M1; D-b012-27): the leaf
 * transaction confirmed at hl, and the next block cannot yet hold the sweep (its spare_csv blocks not past). Its
 * bid climbs on each fee refusal without A's stop, to its own cap (a tenth of its output less one sat): A pin on
 * its P2A anchor is beaten up to that cap. Once the CSV opens the stop of every payout applies again. The host
 * chooses hl, so from E the race lasts at most hl + csv - 1 - E tips; a leaf transaction confirmed within csv
 * blocks before E shortens it (tentative; revkp6b L1, exit.md 6.4 step 3). */
static int spare_racing(const gz_xe_t *x, size_t j)
{
    size_t L;
    uint32_t hl, csv;
    if (x->held.p[j].kind != GZ_PAYOUT_SPARE || x->plan.n_nodes == 0) return 0;
    L = (size_t)x->plan.n_nodes - 1u;
    hl = node_height(x, L);
    csv = x->plan.node[L].spare_csv;
    return hl != 0 && csv != 0 && (uint64_t)x->tip + 1u < (uint64_t)hl + csv;
}

/* Payout j, the member's own, sent and not mined: in a mempool, or refused
 * by the node (B0-1; exit.md 5.3, 5.4; fix round, revkpa M1, revkpb M1: a
 * relay or mempool floor above its anchor-only package leaves it in no
 * mempool, and waiting for it there freezes a coinless member). Unlocked
 * (the bump port) with the wallet's estimate, after GZ_XE_CLIMB tips, or at
 * once in the tip the node refused it: the payout with a child on the
 * member's own output, as one package, paying the estimate for the package,
 * ceil(r x (vsize + 111) / 1000) less the payout's fee, once that out-pays
 * the anchor-only child (its 240 sat plus the incremental relay fee on 111
 * vB). Then every GZ_XE_CLIMB tips while the estimate is above the last
 * child, or the node refused it for its fee and the payout is not held back
 * (D-b012-15), max(estimate, raise_of(last)). Never above
 * a quarter of the member's amount (5.4); one bid a tip; over the fee cap
 * asked once per cap, and a bid within it sent whenever the estimate allows
 * one (fix round 3, revkp3b M1; D-b012-19). Otherwise sent again with its
 * last child. The spare (6.4 step 3) only while its own output exceeds ten
 * times the child's fee, so the bid at most a tenth of it less one sat (B0-1
 * fix round 4, revkp4a H1, revkp4b L1: never bumped before, under rule 0 it
 * sat at 1.34 sat/vB through the host's 144-block CSV; rule 1's 546 never). */
static gz_status_t pay_stuck(gz_xe_t *x, size_t j, gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint64_t pfee, pv, need, bid, budget, floor, r, last = x->pst[j].bump_fee;
    int now = x->pst[j].again && x->pst[j].again_tip == x->tip;
    if (!x->port.bump || !x->port.fee_rate || x->pst[j].state == 0) return pay_due(x, j, out);
    if (last != 0 && x->pst[j].bump_tip == x->tip) return pay_due(x, j, out);          /* one bid a tip */
    if (!now && x->tip < (last != 0 ? x->pst[j].bump_tip : x->pst[j].sent_tip) + GZ_XE_CLIMB)
        return pay_due(x, j, out);
    if ((r = x->port.fee_rate(x->port.ctx)) == 0) return pay_due(x, j, out);
    if (!tx_fee_vsize(x, h->tx, h->len, pay_spent_amount(x, j), &pfee, &pv)) return GZ_ERR_BUG;
    need = (r * (pv + GZ_XE_CHILD_VSIZE) + 999u) / 1000u;
    need = need > pfee ? need - pfee : 0;
    floor = GZ_TREE_ANCHOR_SAT + (GZ_XE_CHILD_VSIZE * GZ_XE_INCR_RELAY + 999u) / 1000u;
    bid = need;
    if (last != 0) {
        if (need <= last && !may_climb(x, j)) return pay_due(x, j, out);           /* the estimate met */
        if (bid < raise_of(last)) bid = raise_of(last);
    }
    budget = h->own_amount / GZ_XE_PAY_BUDGET_DIV;
    if (h->kind == GZ_PAYOUT_SPARE && (h->own_amount ? (h->own_amount - 1u) / 10u : 0) < budget)
        budget = h->own_amount ? (h->own_amount - 1u) / 10u : 0;                     /* output > 10 x fee */
    if (bid > budget) bid = budget;
    if (bid <= last || bid <= floor) return pay_due(x, j, out);                     /* at the budget already */
    /* judged by the cap against what waiting loses: the spare, all of it, to the host's CSV sweep (fix round 5,
     * revkp5b L3, revkp5a L5; D-b012-28), so a bid within its cap goes over the fee cap unasked (FC-2); any other
     * stuck payout, nothing races it: 0, asked over the cap */
    return pay_bump(x, j, bid, h->kind == GZ_PAYOUT_SPARE ? h->own_amount : 0u, pfee, out);
}

/* Payout j buried, by the count told now: the record alone may be of a block since gone (a stop between the two
 * saves, or the channel's while the spare's is awaited). */
static int pay_buried(gz_xe_t *x, size_t j)
{
    int kind;
    size_t node;
    const gz_xe_fact_t *f = pay_fact(x, j, &kind, &node);
    if (x->pst[j].state != GZ_XE_ST_BURIED || !f) return 0;
    return f->failed || (f->known && memcmp(f->spender, x->held.p[j].txid, 32) == 0 && confs(x, f) >= x->plan.c.B);
}

/* One output of the walk: payout j on the output of fact f. *done is 1 when
 * the walk ends here (this payout is the member's, or the output went
 * elsewhere), *went 1 when the output was taken by another transaction at
 * least B deep. */
static gz_status_t pay_output(gz_xe_t *x, size_t j, int kind, size_t node, gz_action_list_t *out, int *went)
{
    gz_xe_fact_t *f = fact_of(x, kind, node);
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint32_t ih = kind != K_IN ? node_height(x, node) : node ? node_height(x, node - 1u) : 0;
    *went = 0;
    /* its input newly confirmed (or confirmed again in another block): what refused it for a missing input
     * has gone, so the backoff ends (B0-1 fix round 3, revkp3a L2) */
    if (ih != x->pst[j].in_height) {
        x->pst[j].in_height = ih;
        x->pst[j].other_n = 0;
        x->pst[j].retry_tip = 0;
    }
    if (f->failed) return log_note(x, out, "exit_watch_failed");        /* never read as unspent */
    /* unspent: due; or sent and refused by the node, not mined: as stuck (revkpa M1, revkpb M1) */
    if (!f->known) return x->pst[j].state ? pay_stuck(x, j, out) : pay_due(x, j, out);
    if (memcmp(f->spender, h->txid, 32) == 0) {
        if (f->conf == 0) return pay_stuck(x, j, out);                   /* ours, in a mempool: again each tip, or bumped */
        return GZ_OK;                                                    /* ours, confirmed */
    }
    if (f->conf == 0) return pay_conflict(x, j, kind, node, f, out);     /* another, in a mempool only (W2) */
    if (confs(x, f) >= x->plan.c.B) *went = 1;                           /* another, confirmed */
    return GZ_OK;
}

/* exit_ended with the payouts received (field 6: outpoint, amount, how). */
static gz_status_t end_paid(gz_xe_t *x, uint8_t how, const size_t *js, size_t n, gz_action_list_t *out)
{
    enc_t e = { x->rec, sizeof x->rec, 0, GZ_OK };
    gz_record_t r;
    uint8_t *v;
    gz_status_t st;
    put(&e, F_SCOPE, x->scope, 32);
    put_u8(&e, EN_HOW, how);
    put_u32(&e, EN_HEIGHT, x->tip);
    if (n && (v = put_hdr(&e, EN_OUTPUTS, 45u * n)) != NULL)
        for (size_t k = 0; k < n; k++) {
            const gz_xe_held_payout_t *h = &x->held.p[js[k]];
            memcpy(v + 45 * k, h->spent.txid, 32);
            gz_put_u32(v + 45 * k + 32, h->spent.vout);
            for (int b = 0; b < 8; b++) v[45 * k + 36 + b] = (uint8_t)(h->own_amount >> (56 - 8 * b));
            v[45 * k + 44] = h->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_END_DISTRIBUTION : GZ_XE_END_PAID_AT_END_DATE;
        }
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_XE_REC_ENDED;
    r.bytes.data = x->rec;
    r.bytes.len = e.at;
    if ((st = save(out, &r, 1)) != GZ_OK) return st;
    return finish(x, how, out);
}

/* Path node k not on chain: the payouts spending its outputs have no confirmed input, so a later confirmation
 * of it, at any height (a one-block reorganisation re-mines at the same one), ends their backoff (B0-1 fix round
 * 4, revkp4a L3). */
static void unconfirmed_below(gz_xe_t *x, size_t k)
{
    size_t L = (size_t)x->plan.n_nodes - 1u;
    int j;
    /* every node below k is off chain too (each spends the one above): all their payouts (fix round 5, revkp5b
     * L4: a reorganisation of several nodes left the deeper payouts in their backoff) */
    for (size_t i = k; i <= L; i++) {
        if (i < L && (j = pay_on_input(x, i + 1u)) >= 0) x->pst[j].in_height = 0;
        if (i == L && (j = pay_of_kind(x, GZ_PAYOUT_CHANNEL)) >= 0) x->pst[j].in_height = 0;
        if (i == L && (j = pay_of_kind(x, GZ_PAYOUT_SPARE)) >= 0) x->pst[j].in_height = 0;
    }
}

/* exit.md 6.4, at a synced tip at or above E. */
static gz_status_t decide_payouts(gz_xe_t *x, gz_action_list_t *out)
{
    const gz_xe_plan_t *p = &x->plan;
    size_t L = (size_t)p->n_nodes - 1u, k, paid[2], n_paid = 0;
    gz_status_t st;
    int j, went, jc, js;
    size_t before = x->n_watches;
    /* the leaf's outputs are watched too (a start before E watched the path only) */
    if ((st = watch(x, K_CHAN, L, out)) != GZ_OK || (st = watch(x, K_SPARE, L, out)) != GZ_OK) return st;
    if (x->n_watches != before) return GZ_OK;                              /* wait for their answers */
    for (size_t i = 0; i < p->n_steps; i++)
        if ((st = step_records(x, i, out)) != GZ_OK) return st;
    for (size_t i = 0; i < x->held.n; i++)
        if ((st = pay_records(x, i, out)) != GZ_OK) return st;
    /* Down the path from the funding output (step 2): never the root kickoff
     * while the funding output is unspent (step 1: the distribution). */
    for (k = 0; k <= L; k++) {
        if (node_conf(x, k) >= 1) continue;                               /* spent by the path: go down */
        unconfirmed_below(x, k);
        if ((j = pay_on_input(x, k)) < 0) {
            if (k < L) return GZ_ERR_BUG;                                 /* held_fits says every one has one */
            break;                                                        /* no kickoff payout held */
        }
        if ((st = pay_output(x, (size_t)j, K_IN, k, out, &went)) != GZ_OK) return st;
        if (went) return end_exit(x, GZ_XE_END_UNEXPLAINED, out);          /* taken elsewhere, B deep */
        if (pay_buried(x, (size_t)j)) {
            paid[0] = (size_t)j;
            return end_paid(x, x->held.p[j].kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_END_DISTRIBUTION
                                                                          : GZ_XE_END_PAID_AT_END_DATE, paid, 1, out);
        }
        return GZ_OK;
    }
    /* The leaf kickoff's output into the leaf transaction with no kickoff payout
     * held: the leaf transaction itself, pre-signed, then its outputs (step 2,
     * last bullet). With one, only once the leaf transaction is on chain (it
     * confirmed first, B0-1): its outputs. */
    if (node_conf(x, L) == 0) return step_due(x, L, out);
    jc = pay_of_kind(x, GZ_PAYOUT_CHANNEL);
    js = pay_of_kind(x, GZ_PAYOUT_SPARE);
    {
        int chan_went = 0, spare_went = 0, chan_done, spare_done;
        if ((st = pay_output(x, (size_t)jc, K_CHAN, L, out, &chan_went)) != GZ_OK) return st;
        /* the spare: anchor-only child; a host spend of it, seen anywhere, ends it (step 3) */
        if (js >= 0) {
            const gz_xe_fact_t *f = &x->spare[L];
            if (f->known && memcmp(f->spender, x->held.p[js].txid, 32) != 0) spare_went = confs(x, f) >= p->c.B;
            else if ((st = pay_output(x, (size_t)js, K_SPARE, L, out, &spare_went)) != GZ_OK) return st;
        }
        chan_done = chan_went || pay_buried(x, (size_t)jc);
        spare_done = js < 0 || spare_went || pay_buried(x, (size_t)js);
        if (!chan_done || !spare_done) return GZ_OK;
        if (pay_buried(x, (size_t)jc)) paid[n_paid++] = (size_t)jc;
        if (js >= 0 && pay_buried(x, (size_t)js)) paid[n_paid++] = (size_t)js;
        if (chan_went) {
            /* the channel output went to another transaction (the host's commitment, S4) */
            uint8_t how = x->chan[L].height > p->end_height ? GZ_XE_END_HOST_AFTER_END : GZ_XE_END_FORCED_BY_HOST;
            return end_paid(x, n_paid ? GZ_XE_END_MIXED : how, paid, n_paid, out);
        }
        return end_paid(x, GZ_XE_END_PAID_AT_END_DATE, paid, n_paid, out);
    }
}

static gz_status_t decide_planned_member(gz_xe_t *x, gz_action_list_t *out)
{
    if (x->have_held && x->tip >= x->plan.end_height) return start(x, NULL, GZ_XE_WHY_PAYOUT, 0, out);
    return GZ_OK;
}

gz_status_t gz_xe_set_payouts(gz_xe_t *x, const gz_xe_held_t *h, gz_action_list_t *out, int *refused)
{
    gz_record_t r;
    size_t n;
    if (!x || !h || !out || !refused) return GZ_ERR_ARGUMENT;
    *refused = 0;
    /* safety-rule.md 3b.1: the held set's families admitted, before anything is checked, held or journaled */
    if (!gz_xe_held_admitted()) { *refused = GZ_XE_REFUSED_FAMILY; return GZ_OK; }
    if (memcmp(h->scope, x->scope, 32) != 0) { *refused = GZ_XE_REFUSED_SCOPE; return GZ_OK; }
    /* after a start, as the load refuses it (rev2nd193 M2a) */
    if (x->started || x->ended) { *refused = GZ_XE_REFUSED_STARTED; return GZ_OK; }
    if (x->have_held || (x->have_plan && x->plan.host)) { *refused = GZ_XE_REFUSED_PAYOUTS; return GZ_OK; }
    if ((n = gz_xe_held_encode(h, x->scratch, sizeof x->scratch)) == 0) return GZ_ERR_ARGUMENT;
    if (!held_decode(x->scratch, n, x->solo != NULL, &x->held)) return GZ_ERR_ARGUMENT;     /* not a set from gz_xe_held_make */
    if (x->have_plan && !held_fits(x, &x->held)) { *refused = GZ_XE_REFUSED_PAYOUTS; return GZ_OK; }
    r.type = GZ_XE_REC_PAYOUTS_HELD;
    r.bytes.data = x->scratch;
    r.bytes.len = n;
    x->have_held = 1;
    if (x->have_plan && !solo_ready(x)) return GZ_ERR_BUG;
    return save(out, &r, 1);
}

/* The solo walk as gz_xe_solo_on left it: its parameters, limits and port stay, every payout's state goes. What the
 * channel owes goes with it: b is one channel's, and another creation has another channel. */
static void solo_forget(gz_xe_t *x)
{
    gz_xe_solo_t *s = x->solo;
    gz_xso_params_t params;
    gz_xso_limits_t lim;
    gz_xe_solo_port_t port;
    if (!s) return;
    params = s->params;
    lim = s->lim;
    port = s->port;
    memset(s, 0, sizeof *s);
    s->params = params;
    s->lim = lim;
    s->port = port;
    x->owed_known = 0;                                                          /* RULE-EXIT:SOLO_OWED_ONE_CHANNEL */
    x->owed_sat = 0;
}

int gz_xe_use_payouts(gz_xe_t *x, const gz_xe_held_t *h)
{
    if (!x || x->started || x->ended || (h && memcmp(h->scope, x->scope, 32) != 0)) return 0;
    memset(x->pst, 0, sizeof x->pst);                            /* another set: nothing of the last one's bids */
    solo_forget(x);                                                             /* RULE-EXIT:SOLO_STATE_ONE_SET */
    x->have_held = h != NULL;
    if (h) memcpy(&x->held, h, sizeof x->held);
    /* the plan held is this set's own (a load): the walk is made ready now; else gz_xe_set_plan does it */
    if (h && x->have_plan && x->plan.solo && held_fits(x, &x->held) && !solo_ready(x)) {
        x->have_held = 0;
        return 0;
    }
    return 1;
}

int gz_xe_held_read(const gz_xe_t *x, const uint8_t *bytes, size_t len, gz_xe_held_t *out)
{
    return x && held_decode(bytes, len, x->solo != NULL, out);
}

int gz_xe_set_aside(gz_xe_t *x, gz_action_list_t *out, gz_status_t *st)
{
    uint8_t scope[32], hash[32];
    gz_xe_port_t port;
    uint64_t cap, owed;
    uint8_t owed_known;
    uint32_t tip;
    int tip_known, tip_synced;
    gz_xe_solo_t *solo;
    *st = GZ_OK;
    if (x->ended || (x->have_plan && x->plan.host)) return 0;
    if (out && (*st = unwatch_all(x, out)) != GZ_OK) return 0;
    solo_forget(x);                                                             /* RULE-EXIT:SOLO_ASIDE_FORGETS */
    solo = x->solo;
    memcpy(scope, x->scope, 32);
    memcpy(hash, x->tip_hash, 32);
    port = x->port;
    cap = x->fee_cap;
    owed = x->owed_sat;
    owed_known = x->owed_known;
    tip = x->tip;
    tip_known = x->tip_known;
    tip_synced = x->tip_synced;
    memset(x, 0, sizeof *x);
    memcpy(x->scope, scope, 32);
    memcpy(x->tip_hash, hash, 32);
    x->port = port;
    x->solo = solo;                                                             /* RULE-EXIT:SOLO_ASIDE_KEEPS_WALK */
    x->fee_cap = cap;
    x->owed_sat = owed;
    x->owed_known = owed_known;
    x->tip = tip;
    x->tip_known = tip_known;
    x->tip_synced = tip_synced;
    return 1;
}

int gz_xe_payouts_fit(const gz_xe_t *x, const gz_xe_plan_t *p, const gz_xe_held_t *h)
{
    return x && p && h && held_fits_plan(x, p, h);
}

void gz_xe_set_owed(gz_xe_t *x, uint64_t owed_sat)
{
    if (!x) return;
    x->owed_sat = owed_sat;
    x->owed_known = 1;
}

int gz_xe_payout_state(const gz_xe_t *x, size_t j)
{
    if (!x || !x->have_held || j >= x->held.n) return 0;
    return x->pst[j].state;
}

/* ---- the solo tree's end-date walk (member; exit.md 6.4a; solo-4 part 2a) ---------- */

/* Built on tentative owner decisions (2026-12-07; the fee numbers and #350's rulings 30 to 34 wait for the owner). The
 * procedure for one payout is exit_solo.c's; this is what drives it: which payout is due, once a block, the child
 * signed and saved before it is sent, and the push at every block. The leaf-pair walk above is not used by a solo
 * plan, nor this by a leaf-pair one. */

gz_status_t gz_xe_solo_on(gz_xe_t *x, gz_xe_solo_t *solo, const gz_xso_params_t *params, const gz_xso_setting_t *setting,
                          const gz_xe_solo_port_t *port)
{
    if (!x || !solo || x->have_plan || x->have_held || x->solo) return GZ_ERR_ARGUMENT;
    memset(solo, 0, sizeof *solo);
    if (params) solo->params = *params;
    else gz_xso_params_default(&solo->params);
    gz_xso_limits_of(&solo->params, setting, &solo->lim);
    if (port) solo->port = *port;
    x->solo = solo;
    return GZ_OK;
}

uint64_t gz_xe_solo_race_cap(uint64_t own_amount, int owed_known, uint64_t owed_sat)
{
    if (!owed_known || owed_sat >= own_amount) return 0;
    return own_amount - owed_sat;
}

uint64_t gz_xe_solo_fit_cap(uint64_t max_sat, uint64_t payout_fee, uint64_t fee_cap)
{
    if (payout_fee >= fee_cap || (max_sat != 0 && max_sat <= fee_cap - payout_fee)) return max_sat;
    return fee_cap - payout_fee;
}

static int at_block(const gz_xe_t *x, const gz_xe_block_t *b)
{
    return b->known && b->tip == x->tip && memcmp(b->hash, x->tip_hash, 32) == 0;
}

static void mark_block(const gz_xe_t *x, gz_xe_block_t *b)
{
    b->known = 1;
    b->tip = x->tip;
    memcpy(b->hash, x->tip_hash, 32);
}

/* The walk's outputs, top first: output i below the last is path node i's input, the last the channel output. */
static size_t solo_n_out(const gz_xe_t *x) { return (size_t)x->plan.n_nodes + 1u; }

/* The held payout spending output i (held_fits: every one has exactly one), or -1. */
static int solo_pay(const gz_xe_t *x, size_t i)
{
    return i < x->plan.n_nodes ? pay_on_input(x, i) : pay_of_kind(x, GZ_PAYOUT_CHANNEL);
}

/* The procedure's state of every held payout, once plan and payouts are both held. 1, or 0 for a payout that is none. */
static int solo_ready(gz_xe_t *x)
{
    gz_xe_solo_t *s = x->solo;
    if (!x->plan.solo) return 1;
    if (!s) return 0;
    if (s->ready) return 1;                                    /* a later plan is the same path's (held_fits_plan) */
    for (size_t j = 0; j < x->held.n; j++) {
        const gz_xe_held_payout_t *h = &x->held.p[j];
        gz_xso_payout_t po;
        uint64_t fee, vs;
        CLEAR(&po);
        if (!tx_fee_vsize(x, h->tx, h->len, pay_spent_amount(x, j), &fee, &vs)) return 0;
        po.kind = h->kind;
        memcpy(po.txid, h->txid, 32);
        po.own_amount = h->own_amount;
        po.vsize = (uint32_t)vs;
        po.fee = fee;
        if (gz_xso_init(&s->st[j], GZ_TREE_LEAF_FORM_SOLO, &po) != GZ_XSO_OK) return 0;
    }
    s->ready = 1;
    return 1;
}

static int solo_own(const gz_xso_state_t *st, const uint8_t txid[32])
{
    for (uint32_t k = 0; k < st->n_own && k < GZ_XSO_MAX_OWN; k++)
        if (memcmp(st->own[k], txid, 32) == 0) return 1;
    return 0;
}

/* payout_hold of payout j, appended to the save at `save_at`, or a save of its own (save_at == out->count). */
static gz_status_t solo_save_hold(gz_xe_t *x, size_t j, size_t save_at, gz_action_list_t *out)
{
    gz_record_t r;
    r.type = GZ_XSO_REC_HOLD;
    r.bytes.data = x->solo->rec;
    r.bytes.len = gz_xso_hold_encode(x->scope, &x->solo->st[j], x->solo->rec, sizeof x->solo->rec);
    if (r.bytes.len == 0) return GZ_ERR_BUG;
    return save_at < out->count ? gz_action_list_save_append(out, save_at, &r, 1) : save(out, &r, 1);
}

/* The decision's events as log lines, once their save is in the list. Alerts are part 2d's: until then a line only. */
static gz_status_t solo_events(gz_xe_t *x, const gz_xso_decision_t *d, gz_action_list_t *out)
{
    char text[320];
    uint8_t buf[344];
    gz_status_t st;
    for (uint8_t k = 0; k < d->n_ev; k++) {
        gz_action_t a;
        size_t at = 0, n = gz_xso_log_text(&d->ev[k], text, sizeof text - 24u);
        if (n == 0) return GZ_ERR_BUG;
        memcpy(text + n, " scope=", 7);
        hex8(x->scope, text + n + 7);
        if ((st = gz_rec_put(buf, sizeof buf, &at, 0, (const uint8_t *)text, n + 7u + 16u)) != GZ_OK) return st;
        CLEAR(&a);
        a.kind = GZ_ACTION_NOTIFY;
        a.u.notify.code = GZ_NOTIFY_LOG;
        a.u.notify.bytes.data = buf;
        a.u.notify.bytes.len = at;
        if ((st = add(out, &a)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* A child of payout j taking `fee` from the member's own output, in x->bump: 1, its length and txid. 0: no port, a
 * locked wallet, or bytes that are not that child or not signed for that output. */
static int solo_sign(gz_xe_t *x, size_t j, uint64_t fee, size_t *len, uint8_t txid[32])
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    *len = 0;
    if (!x->port.bump || fee >= h->own_amount || h->own_amount - fee < 330u) return 0;     /* 330: P2TR dust */
    if (x->port.bump(x->port.ctx, x->scope, h->txid, h->own_index, h->own_amount, fee, x->bump, sizeof x->bump, len)
        && *len != 0 && *len <= sizeof x->bump && child_ok(x, j, x->bump, *len, fee, txid) && child_signed(x, j, x->bump, *len))
        return 1;
    x->port_refused++;
    return 0;
}

static void solo_keep_child(gz_xe_t *x, size_t j, size_t len, const uint8_t txid[32], uint64_t fee)
{
    memcpy(x->pst[j].child, x->bump, len);
    x->pst[j].child_len = len;
    memcpy(x->pst[j].child_txid, txid, 32);
    x->pst[j].bump_fee = fee;
}

/* Payout j's first save: exit_step `sent` and its exit_spend, in a save of their own (the caller may add to it).
 * `own_child`: it goes with a child on the member's output, so its anchor is no fee. */
static gz_status_t solo_first(gz_xe_t *x, size_t j, int own_child, gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint64_t in = pay_spent_amount(x, j), paid, fee = UINT64_MAX;
    gz_status_t st;
    if (pkg_paid(x, h->tx, h->len, in, !own_child, &paid)) fee = in - paid;
    x->pst[j].sent_tip = x->tip;
    if ((st = save_pay_step(x, j, GZ_XE_ST_SENT, x->tip, out)) != GZ_OK) return st;
    return spend_note(x, GZ_XE_SPEND_PAYOUT, h->txid, h->own_amount, fee, gz_fc_judge_fixed(fee, x->fee_cap), in, NULL,
                      out->count - 1u, out);
}

/* The push: payout j with the child the wallet holds, or with its anchor-only one (`plain`, or none held). A held child
 * whose bytes a start dropped (not the record's, or its signature fails) is signed again at the same fee and sent only
 * when it is the very transaction recorded. */
static gz_status_t solo_push(gz_xe_t *x, size_t j, int plain, gz_action_list_t *out)
{
    const gz_xso_state_t *st = &x->solo->st[j];
    uint64_t held = st->child_fee;
    int have = held != 0 && x->pst[j].child_len != 0 && x->pst[j].bump_fee == held && solo_own(st, x->pst[j].child_txid);
    uint8_t txid[32];
    size_t len;
    gz_status_t r;
    if (!plain && held != 0 && !have && solo_sign(x, j, held, &len, txid) && solo_own(st, txid)) {
        solo_keep_child(x, j, len, txid, held);
        have = 1;
    }
    if (x->pst[j].state == 0 && (r = solo_first(x, j, 0, out)) != GZ_OK) return r;
    mark_block(x, &x->solo->pushed[j]);
    if (plain || !have) return send_pay(x, j, NULL, 0, out);
    return send_pay(x, j, x->pst[j].child, x->pst[j].child_len, out);
}

/* The child just signed (x->bump, `len`, `txid`, taking `fee`): its exit_spend, H or the choice, and its txid in one
 * save, with the payout's own first records when it was never sent; then the package. */
static gz_status_t solo_child(gz_xe_t *x, size_t j, uint8_t what, uint64_t fee, uint8_t verdict, size_t len,
                              const uint8_t txid[32], gz_action_list_t *out)
{
    const gz_xe_held_payout_t *h = &x->held.p[j];
    size_t save_at = out->count;
    gz_status_t r;
    if (x->pst[j].state == 0) {
        if ((r = solo_first(x, j, 1, out)) != GZ_OK) return r;
        save_at = out->count - 1u;
    }
    if ((r = spend_note_cap(x, what, txid, h->own_amount - fee, gz_fc_package(x->solo->st[j].po.fee, fee),
                            what == GZ_XE_SPEND_CHOSEN ? fee : x->fee_cap, verdict, 0, h->txid, save_at, x->bump, len, NULL,
                            out)) != GZ_OK)
        return r;
    if ((r = solo_save_hold(x, j, save_at, out)) != GZ_OK) return r;
    solo_keep_child(x, j, len, txid, fee);
    mark_block(x, &x->solo->pushed[j]);
    return send_pay(x, j, x->pst[j].child, len, out);
}

/* Payout j's contest is over: it, or another spend of its output, is confirmed. Its hold's resolved event, once. */
static gz_status_t solo_over(gz_xe_t *x, size_t j, gz_action_list_t *out)
{
    gz_xe_solo_t *s = x->solo;
    gz_status_t r;
    if (s->st[j].done) return GZ_OK;
    memset(&s->obs, 0, sizeof s->obs);
    s->obs.tip = x->tip;
    s->obs.confirmed = 1;
    if (gz_xso_tip(&s->params, &s->lim, &s->st[j], &s->obs, &s->dec) != GZ_XSO_OK) return GZ_ERR_BUG;
    if (s->dec.save && (r = solo_save_hold(x, j, out->count, out)) != GZ_OK) return r;
    return solo_events(x, &s->dec, out);
}

/* The race cap on payout j, when it is the channel payout: 1 and *cap. */
static int solo_race(const gz_xe_t *x, size_t j, uint64_t *cap)
{
    if (x->held.p[j].kind != GZ_PAYOUT_CHANNEL) return 0;
    *cap = gz_xe_solo_race_cap(x->held.p[j].own_amount, x->owed_known, x->owed_sat);
    return 1;
}

/* Another transaction than payout j is known on the channel output, in a mempool: the chain view shows it, or at least
 * two of the wallet's servers agree on it (a live hold by a competitor). */
static int solo_in_race(const gz_xe_t *x, size_t j)
{
    const gz_xe_fact_t *f = &x->chan[x->plan.n_nodes - 1u];
    const gz_xso_state_t *st = &x->solo->st[j];
    if (x->held.p[j].kind != GZ_PAYOUT_CHANNEL) return 0;
    if (f->known && f->conf == 0 && memcmp(f->spender, x->held.p[j].txid, 32) != 0) return 1;
    return st->live && st->live_contest == GZ_XSO_CONTEST_COMPETITOR;
}

/* The child held for payout j takes more than the race allows, so pushed into it the member would end with less than
 * the host's commitment pays: signed before the race, or before b was told or changed. The person's own choice stands
 * while b is not told. */
static int solo_too_dear(const gz_xe_t *x, size_t j)
{
    const gz_xso_state_t *st = &x->solo->st[j];
    uint64_t cap;
    if (st->child_fee == 0 || !solo_race(x, j, &cap) || (!x->owed_known && st->child_fee == st->chosen)) return 0;
    return st->child_fee > cap;
}

/* 1 when the chain view has answered for the channel output and shows no race on it. */
static int solo_race_clear(const gz_xe_t *x, size_t j)
{
    const gz_xe_fact_t *f = &x->chan[x->plan.n_nodes - 1u];
    return f->watched && f->synced && !f->failed && !solo_in_race(x, j);
}

/* What the fee cap keeps back from the preset's own limit is asked about once in each run (High, Off: a limit above the cap). */
static void solo_ask_rest(const gz_xe_t *x, size_t j)
{
    gz_xe_solo_t *s = x->solo;
    gz_xso_state_t *st = &s->st[j];
    gz_xso_event_t *e;
    uint64_t full = gz_xso_auto_limit(&s->params, &s->lim, &st->po, s->dec.estimate);
    if (st->asked_fee || st->live || solo_in_race(x, j) || !s->obs.can_sign || s->dec.n_ev >= GZ_XSO_MAX_EVENTS
        || (s->lim.max_sat != 0 && s->lim.max_sat <= x->fee_cap) || gz_fc_package(st->po.fee, full) <= x->fee_cap)
        return;
    st->asked_fee = full;
    st->asked = 1;                                         /* Off's own question after its try is the same one */
    e = &s->dec.ev[s->dec.n_ev++];
    memset(e, 0, sizeof *e);
    e->kind = GZ_XSO_EV_ASK;
    e->log = e->alert = 1;
    e->tip = x->tip;
    memcpy(e->payout_txid, st->po.txid, 32);
    e->action = s->dec.action;
    e->fee = full;
}

/* The conflict a server reports on payout j is the path's own transaction in a package no dearer than one this wallet
 * sent it in before E. Its fee alone does not say whose child it carries, so it is no hold only while the payout goes out
 * in a package that replaces it (gz_xso_tip); in a dearer package it is a competitor at once. */
static int solo_own_step(const gz_xe_t *x, size_t j, const gz_xso_server_t *s)
{
    for (size_t i = 0; i < x->plan.n_nodes; i++)
        if (solo_pay(x, i) == (int)j)
            return memcmp(s->txid, x->plan.node[i].txid, 32) == 0 && s->pkg_fee <= x->st[i].pkg_fee;   /* 0: never sent */
    return 0;
}

/* Payout j is due at this block: one decision, then the push. */
static gz_status_t solo_due(gz_xe_t *x, size_t j, gz_action_list_t *out)
{
    gz_xe_solo_t *s = x->solo;
    gz_xso_state_t *st = &s->st[j];
    const gz_xe_held_payout_t *h = &x->held.p[j];
    uint64_t cap;
    uint8_t txid[32];
    size_t len;
    int n;
    gz_status_t r;
    if (at_block(x, &s->run[j])) return GZ_OK;                                  /* RULE-EXIT:SOLO_ONCE_A_BLOCK */
    mark_block(x, &s->run[j]);
    s->has_due = 1;
    s->due = (uint16_t)j;
    st->done = 0;                           /* due again: what had ended its contest left the chain (a reorganisation) */
    memset(&s->obs, 0, sizeof s->obs);
    s->obs.tip = x->tip;
    if (s->port.observe) {
        n = s->port.observe(s->port.ctx, x->scope, &h->spent, h->txid, x->tip, s->obs.srv);
        s->obs.n_servers = n < 0 || n > GZ_XSO_MAX_SERVERS ? 0 : (uint8_t)n;
        /* The anchor-only child is the wallet's own push (or anyone's, the same bytes): no occupant. */
        gz_tx_txid(h->child, GZ_XE_CHILD_LEN, txid);
        for (uint8_t k = 0; k < s->obs.n_servers; k++) {
            if (s->obs.srv[k].conflict == GZ_XSO_CONTEST_OCCUPANT && memcmp(s->obs.srv[k].txid, txid, 32) == 0)
                s->obs.srv[k].conflict = GZ_XSO_CONTEST_NONE;
            s->obs.srv[k].own_step = s->obs.srv[k].conflict == GZ_XSO_CONTEST_COMPETITOR
                                     && solo_own_step(x, j, &s->obs.srv[k]);     /* RULE-EXIT:SOLO_OWN_STEP */
        }
    }
    s->obs.can_sign = x->port.bump != NULL;
    s->obs.owed_known = x->owed_known;
    s->obs.owed_sat = x->owed_sat;
    s->obs.fee_cap = x->fee_cap;
    s->lim_now = s->lim;
    s->lim_now.max_sat = gz_xe_solo_fit_cap(s->lim.max_sat, st->po.fee, x->fee_cap);
    /* The race after the end date: another spend of the channel output in a mempool. */
    if (solo_in_race(x, j) && solo_race(x, j, &cap)) {
        if (cap == 0) s->obs.can_sign = 0;
        else if (s->lim_now.max_sat == 0 || cap < s->lim_now.max_sat) s->lim_now.max_sat = cap;
    }
    s->was = *st;
    if (gz_xso_tip(&s->params, &s->lim_now, st, &s->obs, &s->dec) != GZ_XSO_OK) return GZ_ERR_BUG;
    if (s->dec.action == GZ_XSO_ACT_CHILD) {
        uint64_t fee = s->dec.fee;
        if (solo_sign(x, j, fee, &len, txid) && gz_xso_child_signed(&s->params, st, txid, fee)) {
            solo_ask_rest(x, j);
            if ((r = solo_child(x, j, GZ_XE_SPEND_BUMP, fee, s->dec.verdict, len, txid, out)) != GZ_OK) return r;
            return solo_events(x, &s->dec, out);
        }
        /* not signed (locked): nothing of that decision stands, H least of all; decided again without a child */
        *st = s->was;
        s->obs.can_sign = 0;
        if (gz_xso_tip(&s->params, &s->lim_now, st, &s->obs, &s->dec) != GZ_XSO_OK) return GZ_ERR_BUG;
    }
    solo_ask_rest(x, j);
    /* The race cap, or a locked wallet, shut the automatic child only: the person's choice at this block is judged by
     * itself, and signs if the wallet can (gz_xe_solo_confirm). */
    s->obs.can_sign = x->port.bump != NULL;                                     /* RULE-EXIT:SOLO_PERSON_MAY */
    if (s->dec.save && (r = solo_save_hold(x, j, out->count, out)) != GZ_OK) return r;
    if ((r = solo_events(x, &s->dec, out)) != GZ_OK) return r;
    /* Pushed whatever was decided. The host's commitment that pays b is not bid against: the anchor-only child, which
     * takes nothing from the member, so servers that lie about such a commitment never keep the payout back. Nor does a
     * child already held go into the race above the cap. */
    return solo_push(x, j, (s->dec.action == GZ_XSO_ACT_NONE && st->yielded)
                               || (solo_in_race(x, j) && solo_too_dear(x, j)), out);   /* RULE-EXIT:SOLO_RACE_HELD */
}

/* Output i as the walk reads it. *wait: its watch failed (spent deeper than the view follows) and the txids that say by
 * what are not answered yet. *deep: what the walk may act on for good, a spend B deep by the count the source told (it
 * tells each one up to B). Never by the tip over an old height: a reorganisation the source keeps quiet about would end
 * the walk with the payout off the chain. */
static gz_status_t solo_output(gz_xe_t *x, size_t i, size_t j, uint8_t *state, int *wait, int *deep, gz_action_list_t *out)
{
    size_t node = i < x->plan.n_nodes ? i : i - 1u;
    int chan = i == x->plan.n_nodes;
    gz_xe_fact_t *f = chan ? &x->chan[node] : &x->in[node], *t = &x->solo->ptx[j];
    gz_status_t r;
    *wait = 0;
    *deep = 0;
    *state = GZ_XSO_OUT_UNSPENT;
    if (!chan && node_conf(x, node) >= 1) { *state = GZ_XSO_OUT_PATH; return GZ_OK; }
    if (f->failed) {
        if ((r = note_failed(x, f, out)) != GZ_OK) return r;
        if (!chan && (r = watch(x, K_TX, node, out)) != GZ_OK) return r;
        if ((r = watch(x, K_PTX, j, out)) != GZ_OK) return r;
        if (!t->synced || (!chan && !x->txw[node].synced)) { mark_block(x, &x->solo->asked); *wait = 1; return GZ_OK; }
        *deep = 1;
        if (t->failed) { *state = GZ_XSO_OUT_PAID; return GZ_OK; }
        *state = GZ_XSO_OUT_ELSEWHERE;
        if (t->known && confs(x, t) >= 1) {
            *state = GZ_XSO_OUT_PAID;
            *deep = t->conf >= x->plan.c.B;
        }
        return GZ_OK;
    }
    if (!f->known || f->conf == 0) return GZ_OK;                                /* in a mempool only: a contest */
    *deep = f->conf >= x->plan.c.B;                                             /* RULE-EXIT:SOLO_DEPTH_TOLD */
    *state = memcmp(f->spender, x->held.p[j].txid, 32) == 0 ? GZ_XSO_OUT_PAID : GZ_XSO_OUT_ELSEWHERE;
    return GZ_OK;
}

/* Every watch from the funding output down to the first output no path transaction spends has answered: what the payout
 * due rests on. A watch lower down decides nothing yet. */
static int solo_answered(const gz_xe_t *x)
{
    for (size_t i = 0; i < solo_n_out(x); i++) {
        int chan = i == x->plan.n_nodes, j;
        const gz_xe_fact_t *f = chan ? &x->chan[i - 1u] : &x->in[i], *t;
        if (!f->synced) return 0;
        if (f->failed) {                            /* its txids answer, once solo_output has asked them */
            if ((j = solo_pay(x, i)) < 0) return 0;
            t = &x->solo->ptx[j];
            if ((t->watched && !t->synced) || (!chan && x->txw[i].watched && !x->txw[i].synced)) return 0;
        }
        if (chan || node_conf(x, i) == 0) return 1;
    }
    return 1;
}

/* ---- leaving before E (exit.md 6.3; part 2c): the path, root first, one level a block ---- */

/* Too late for step i: the steps still missing and the commitment after them, A blocks each, would end at E or later
 * (6.3 step 0). The payouts pay the member at least as much, for less, so nothing more of the path goes. */
static int solo_too_late(const gz_xe_t *x, size_t i)
{
    const gz_xe_plan_t *p = &x->plan;
    return (uint64_t)x->tip + ((uint64_t)p->n_steps - i + 1u) * p->c.A >= p->end_height;   /* RULE-EXIT:SOLO_LAST_START */
}

/* Below E: output i is the first no path transaction has taken. Below the channel output, its step is due. At the
 * channel output the path is done: the member's commitment is not this engine's (D-solo4c-1), and its payout waits
 * for E. */
static gz_status_t solo_step(gz_xe_t *x, size_t i, gz_action_list_t *out)
{
    const gz_xe_plan_t *p = &x->plan;
    gz_status_t r;
    if (i >= p->n_steps) return GZ_OK;
    if (solo_too_late(x, i)) {
        if (x->solo->waits_said) return GZ_OK;
        x->solo->waits_said = 1;
        return log_note(x, out, "exit_waits_end_date");
    }
    if ((r = step_due(x, i, out)) != GZ_OK) return r;
    /* depth 0: no output of a solo tree has a timeout before E, unlike the older trees' 10 blocks a level */
    if ((int64_t)x->tip > gz_exit_step_due((int64_t)p->end_height, 0, (uint32_t)i, (uint32_t)p->n_steps + 1u, &p->c)
        && !x->st[i].late) {
        x->st[i].late = 1;
        return log_note(x, out, "exit_step_late");
    }
    return GZ_OK;
}

/* Below E with a source that does not answer: the step under way again, if this engine sent it; nothing new. */
static gz_status_t solo_step_again(gz_xe_t *x, gz_action_list_t *out)
{
    for (size_t i = 0; i < x->plan.n_steps; i++) {
        if (x->st[i].state > GZ_XE_ST_SENT || node_conf(x, i) != 0) continue;
        return x->st[i].ours && !solo_too_late(x, i) ? step_due(x, i, out) : GZ_OK;
    }
    return GZ_OK;
}

/* exit.md 6.4a at a synced tip at or above E, every watch it rests on answered; below E, for an exit begun there, the
 * same way down with the path's next step at its end in the payout's place. Below E it never ends: the walk at E looks
 * again, and costs nothing. */
static gz_status_t solo_walk(gz_xe_t *x, gz_action_list_t *out)
{
    uint8_t state[GZ_XE_MAX_STEPS + 1u];
    size_t n = 0, at = 0;
    int j = -1, wait, deep = 0, what, below = x->tip < x->plan.end_height;
    gz_status_t r;
    for (;;) {                                                                  /* down to the first one not passed */
        if (n == solo_n_out(x) || (j = solo_pay(x, n)) < 0) return GZ_ERR_BUG;
        if ((r = solo_output(x, n, (size_t)j, &state[n], &wait, &deep, out)) != GZ_OK || wait) return r;
        if (state[n++] != GZ_XSO_OUT_PATH) break;
    }
    what = gz_xso_walk(state, n, &at);
    if (what == GZ_XSO_WALK_BAD || at + 1u != n) return GZ_ERR_BUG;
    for (size_t k = 0; k < x->held.n; k++)                                      /* confirmed once, reorganised out */
        if (x->pst[k].state > GZ_XE_ST_SENT && !(what == GZ_XSO_WALK_PAID && k == (size_t)j)
            && (r = save_pay_step(x, k, GZ_XE_ST_SENT, x->tip, out)) != GZ_OK)
            return r;
    for (size_t i = 0; i < at; i++)                                             /* passed: the path took them */
        if ((r = solo_over(x, (size_t)solo_pay(x, i), out)) != GZ_OK) return r;
    if (what == GZ_XSO_WALK_DUE) return below ? solo_step(x, at, out) : solo_due(x, (size_t)j, out);
    if (what == GZ_XSO_WALK_ENDED && at < x->plan.n_nodes) {
        /* A path output taken by a transaction the plan does not know. Buried it is said once; it never ends the walk
         * (a source may lie, and the push costs nothing): only the close's own record ends it (gz_xe_end_closed). */
        if (deep && !x->solo->told[j]) {
            x->solo->told[j] = 1;
            if ((r = log_note(x, out, "unexplained_spend at_risk")) != GZ_OK) return r;
        }
        return below ? solo_step(x, at, out) : solo_due(x, (size_t)j, out);
    }
    if (below) return GZ_OK;                                                    /* RULE-EXIT:SOLO_NO_END_BELOW_E */
    x->solo->has_due = 0;
    if ((r = solo_over(x, (size_t)j, out)) != GZ_OK) return r;
    if (what == GZ_XSO_WALK_PAID) {
        const gz_xe_held_payout_t *h = &x->held.p[j];
        size_t js = (size_t)j;
        uint8_t now = deep ? GZ_XE_ST_BURIED : GZ_XE_ST_CONFIRMED;
        if (x->pst[j].state != now) {
            const gz_xe_fact_t *f = at == x->plan.n_nodes ? &x->chan[at - 1u] : &x->in[at];
            if ((r = save_pay_step(x, js, now, f->height, out)) != GZ_OK) return r;
        }
        if (!deep) return GZ_OK;
        return end_paid(x, h->kind == GZ_PAYOUT_DISTRIBUTION ? GZ_XE_END_DISTRIBUTION : GZ_XE_END_PAID_AT_END_DATE, &js, 1, out);
    }
    /* The channel output went to another transaction: the host's commitment, which pays b (exit.md 8, S4). */
    if (!deep) return GZ_OK;
    {   /* no height is known when the output's watch failed: not said to be from before E */
        uint32_t at_h = x->chan[at - 1u].height;
        what = at_h != 0 && at_h <= x->plan.end_height ? GZ_XE_END_FORCED_BY_HOST : GZ_XE_END_HOST_AFTER_END;
    }
    return end_paid(x, (uint8_t)what,
                    NULL, 0, out);
}

/* A synced tip and a solo plan (decide). */
static gz_status_t decide_solo(gz_xe_t *x, gz_action_list_t *out)
{
    gz_status_t r;
    int again;
    if (!x->solo) return GZ_ERR_BUG;
    if (x->tip < x->plan.end_height && (!x->started || waits_end(x))) return GZ_OK;   /* RULE-EXIT:SOLO_BELOW_E */
    if (!x->have_held) return GZ_OK;
    if (!x->started) return start(x, NULL, GZ_XE_WHY_PAYOUT, 0, out);
    if (x->n_unsynced && !solo_answered(x)) {
        /* Asked in this very block: the answers come. In a later one the source is late: nothing new is decided, and
         * what was sent is pushed again, once a block; a child too dear for a race goes only when none is there. */
        if (x->solo->late_since > x->tip) x->solo->late_since = x->tip;         /* RULE-EXIT:SOLO_LATE_TIP_GONE */
        if (at_block(x, &x->solo->asked)) return GZ_OK;
        if (!x->solo->late) {
            x->solo->late = 1;
            x->solo->late_since = x->tip;
        } else if (x->solo->late == 1 && x->tip >= x->solo->late_since + GZ_XE_SOLO_LATE_SAY) {
            x->solo->late = 2;
            if ((r = log_note(x, out, "exit_payout_source_late")) != GZ_OK) return r;
        }
        if (x->tip < x->plan.end_height) return solo_step_again(x, out);
        for (size_t j = 0; j < x->held.n; j++)
            if (x->pst[j].state == GZ_XE_ST_SENT && !at_block(x, &x->solo->pushed[j])
                && (r = solo_push(x, j, x->solo->st[j].yielded || (!solo_race_clear(x, j) && solo_too_dear(x, j)), out)) != GZ_OK)
                return r;
        return GZ_OK;
    }
    x->solo->late = 0;
    if ((r = refresh_stale(x, &again, out)) != GZ_OK) return r;
    if (again) { mark_block(x, &x->solo->asked); return GZ_OK; }
    if (x->n_unsynced == 0 && (r = classify_all(x, out)) != GZ_OK) return r;
    for (size_t i = 0; i < x->plan.n_steps && !end_started(x); i++)             /* also from E on: a step that was on its way */
        if ((r = step_records(x, i, out)) != GZ_OK) return r;
    return solo_walk(x, out);
}

int gz_xe_solo_leaving(const gz_xe_t *x, gz_xe_solo_leave_t *l)
{
    const gz_xe_plan_t *p;
    size_t i = 0;
    if (!l) return 0;
    memset(l, 0, sizeof *l);
    if (!x || !x->solo || !x->have_plan || !x->plan.solo || x->ended) return 0;
    p = &x->plan;
    while (i < p->n_steps && gz_xe_step_state(x, i) >= GZ_XE_ST_CONFIRMED) i++;
    l->steps = (uint8_t)p->n_steps;
    l->confirmed = (uint8_t)i;
    if ((uint64_t)p->end_height > ((uint64_t)p->n_steps + 1u) * p->c.A)
        l->last_start = p->end_height - (uint32_t)((p->n_steps + 1u) * p->c.A) - 1u;
    if (!x->started || !x->tip_known || x->tip >= p->end_height) return 1;
    l->waits = waits_end(x) || i == p->n_steps || solo_too_late(x, i);
    l->leaving = !l->waits;
    return 1;
}

/* What a start reads back of a payout's children (exit_spend): the last child's bytes (what 3 and 5), and the blocks
 * the wait before a raise is counted from, so a restart never puts a raise off. A child that is not the payout's, or
 * not signed for its output, is dropped, never the journal: solo_push signs it again (the bytes are the wallet's own). */
static gz_status_t solo_load_spend(gz_xe_t *x, gz_bytes_t s, uint8_t verdict, const uint8_t txid[32])
{
    gz_bytes_t w, ca, am, tp, ch;
    gz_xso_state_t *st;
    uint8_t ctxid[32];
    const uint8_t *pay = txid;
    uint32_t tip;
    uint64_t amount, own;
    size_t j;
    int r;
    static const uint8_t allowed[] = { F_SCOPE, XS_WHAT, XS_TXID, XS_AMOUNT, XS_FEE, XS_CAP, XS_VERDICT, XS_AT_RISK, XS_TIP,
                                       XS_CARRIES };
    if (!fields_ok(s, allowed, sizeof allowed)) return GZ_ERR_CORRUPT;          /* unknown and even: refused (journal.md) */
    if (!x->have_held || !field(s, XS_WHAT, 1, &w) || verdict == GZ_FC_ASK) return GZ_OK;
    if (w.data[0] == GZ_XE_SPEND_BUMP || w.data[0] == GZ_XE_SPEND_CHOSEN) {
        if (!field(s, XS_CARRIES, 32, &ca)) return GZ_ERR_CORRUPT;
        pay = ca.data;
    } else if (w.data[0] == GZ_XE_SPEND_STEP) {                                 /* a step this engine sent itself */
        load_step_sent(x, txid, s);
        return GZ_OK;
    } else if (w.data[0] != GZ_XE_SPEND_PAYOUT) {
        return GZ_OK;
    }
    for (j = 0; j < x->held.n && memcmp(x->held.p[j].txid, pay, 32) != 0; j++)
        ;
    if (j == x->held.n) return GZ_OK;
    if (!field(s, XS_TIP, 4, &tp)) return GZ_ERR_CORRUPT;
    st = &x->solo->st[j];
    tip = gz_get_u32(tp.data);
    if (w.data[0] == GZ_XE_SPEND_PAYOUT) {
        st->sent_tip = tip;
        st->sign_tip = tip;
        return GZ_OK;
    }
    if (w.data[0] == GZ_XE_SPEND_BUMP) {
        st->sign_tip = tip;
        st->tries++;
    }
    if ((r = gz_rec_find(s, XS_CHILD, &ch)) < 0 || !field(s, XS_AMOUNT, 8, &am)) return GZ_ERR_CORRUPT;
    x->pst[j].child_len = 0;                                                    /* the last one stands, or none */
    amount = gz_get_u64(am.data);
    own = x->held.p[j].own_amount;
    if (r == 0 || ch.len == 0 || ch.len > GZ_XE_MAX_BUMP || amount >= own
        || !child_ok(x, j, ch.data, ch.len, own - amount, ctxid) || memcmp(ctxid, txid, 32) != 0
        || !child_signed(x, j, ch.data, ch.len))
        return GZ_OK;
    memcpy(x->bump, ch.data, ch.len);
    solo_keep_child(x, j, ch.len, ctxid, own - amount);
    return GZ_OK;
}

/* payout_hold: the latest of a payout stands (exit_solo.c never lowers Z, H or the choice). */
static gz_status_t solo_load_hold(gz_xe_t *x, gz_bytes_t s)
{
    uint8_t scope[32];
    gz_bytes_t v;
    size_t j;
    if (!x->have_plan || !x->plan.solo || !x->have_held || !field(s, 2, 32, &v)) return GZ_ERR_CORRUPT;
    for (j = 0; j < x->held.n && memcmp(x->held.p[j].txid, v.data, 32) != 0; j++)
        ;
    if (j == x->held.n) return GZ_ERR_CORRUPT;
    x->solo->st[j].live = 0;                                                    /* field 18 is there only while live */
    x->solo->st[j].n_own = 0;                                                   /* each record carries the whole list */
    return gz_xso_hold_decode(s.data, s.len, scope, &x->solo->st[j]) ? GZ_OK : GZ_ERR_CORRUPT;
}

/* The payout the person's choice is about: decided at this very block, its answers still held. */
static int solo_choice(const gz_xe_t *x)
{
    return x && x->solo && x->plan.solo && x->started && !x->ended && x->tip_synced && x->solo->has_due
           && at_block(x, &x->solo->run[x->solo->due]);
}

/* Above the race cap: more than the host's penalty (a competitor at the channel output, b known). */
static int solo_over_race(const gz_xe_t *x, const gz_xso_preview_t *pv, uint64_t amount)
{
    uint64_t cap;
    return (pv->contest == GZ_XSO_CONTEST_COMPETITOR || solo_in_race(x, x->solo->due)) && x->owed_known
           && solo_race(x, x->solo->due, &cap) && amount > cap;
}

int gz_xe_solo_preview(const gz_xe_t *x, gz_xso_preview_t *pv)
{
    int code;
    if (!pv) return GZ_XSO_ARGUMENT;
    memset(pv, 0, sizeof *pv);
    if (!solo_choice(x)) return GZ_XSO_NOT_HELD;
    code = gz_xso_preview(&x->solo->params, &x->solo->st[x->solo->due], &x->solo->obs, pv);
    if (code == GZ_XSO_OK && solo_over_race(x, pv, pv->has_y ? pv->y : pv->least)) pv->possible = 0;
    return code;
}

gz_status_t gz_xe_solo_confirm(gz_xe_t *x, const gz_xso_preview_t *pv, uint64_t amount, const uint8_t request_id[16],
                               gz_action_list_t *out, int *code)
{
    gz_xe_solo_t *s;
    gz_xso_state_t *st;
    gz_xso_preview_t now;
    uint8_t txid[32];
    size_t len;
    if (!x || !pv || !request_id || !out || !code) return GZ_ERR_ARGUMENT;
    *code = GZ_XSO_NOT_HELD;
    if (!solo_choice(x)) return GZ_OK;
    s = x->solo;
    st = &s->st[s->due];
    if ((*code = gz_xso_preview(&s->params, st, &s->obs, &now)) != GZ_XSO_OK) return GZ_OK;
    s->was = *st;
    if ((*code = gz_xso_confirm(&s->params, st, &s->obs, pv, amount, request_id, &s->dec)) != GZ_XSO_OK) return GZ_OK;
    if (solo_over_race(x, &now, amount)) *code = GZ_XSO_NOT_POSSIBLE;
    else if (!solo_sign(x, s->due, amount, &len, txid)) *code = GZ_XSO_NO_SIGN;
    else if (!gz_xso_child_signed(&s->params, st, txid, amount)) *code = GZ_XSO_BELOW_HELD;
    if (*code != GZ_XSO_OK) {
        *st = s->was;                                                           /* nothing changes on a refusal */
        return GZ_OK;
    }
    return solo_child(x, s->due, GZ_XE_SPEND_CHOSEN, amount, s->dec.verdict, len, txid, out);
}

const gz_xso_state_t *gz_xe_solo_state(const gz_xe_t *x, size_t j)
{
    return x && x->solo && x->solo->ready && j < x->held.n ? &x->solo->st[j] : NULL;
}

/* The tree, rebuilt from the rules (tree.h, "Two builds, one tree").
 *
 * What the import does for an advanceless tree, written out (pin 50f7fa13,
 * src/factory.c):
 *   add_node :234-312        a node's spending script: P2TR of the MuSig2
 *                            aggregate of host + its members, tweaked with
 *                            the one-leaf tree <h> CLTV DROP <host> CHECKSIG
 *                            when h > 0, else BIP 86
 *   node_reserve :588-594    what a node takes out of its input: its fee,
 *                            the agreed rate for its exact signed size
 *                            (factory_tree_tx_fee :604, fee.c:92-114), and
 *                            its anchor
 *   build_subtree :2030-2321 ko height E - 5 (2d - 1), state E - 10 d, root
 *                            kickoff none (saturating at 0); a fixed kickoff
 *                            pays (input - fee - anchor) to its children in
 *                            equal shares, the remainder to the last; a leaf
 *                            kickoff pays input - fee - anchor to its state
 *   setup_ps_leaf_outputs :1604-1649  channel (the state's own spending
 *                            script) and spare liquidity, half each of
 *                            input - fee - anchor, the remainder to the
 *                            spare liquidity; dust 546
 *   build_l_stock_spk :396   spare liquidity: the state's aggregate tweaked
 *                            with the one-leaf tree <csv> CSV DROP <host> CHECKSIG
 *   node_nsequence :217-230  fixed kickoff and pseudo-Spilman leaf 0xFFFFFFFE,
 *                            leaf kickoff 0xFFFFFFFF
 *   factory_append_tree_anchor :628  the P2A output, last: 240 sat, or 0 at
 *                            fee rate 0 (factory_tree_anchor_sats :600)
 *   build_all_unsigned_txs :748, tx_builder.c:80-110  version 3 (TRUC,
 *                            FACTORY_TREE_TX_VERSION), one input, empty
 *                            scriptSig, lock time 0
 *   factory_build_tree :2323 its minimum funding check (:2388-2404); the
 *                            funding script must be the root's (:2415-2425)
 *
 * The D2 profile (DESIGN-2-BUILD.md 2.4 (c)): the same tree with no timeout
 * leaf anywhere (every node's CLTV 0, as the import built with end height 0)
 * and nSequence 1 on every tree transaction (owner decision 3), which the
 * import does not write: check_import rebuilds the import's bytes top-down
 * before comparing (gz_tree_import_compare, checks.c).
 */
#include "gazpacho/autospend.h"
#include "gazpacho/tree.h"
#include "internal.h"

#include <string.h>

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

/* encode_scriptnum (tapscript.c:11-38): OP_0, OP_1..OP_16, else a minimal
 * little-endian push with a sign byte when the top bit is set. */
static size_t scriptnum(uint8_t *out, uint32_t v)
{
    uint8_t tmp[5];
    size_t n = 0;
    if (v == 0) { out[0] = 0x00; return 1; }
    if (v <= 16) { out[0] = (uint8_t)(0x50 + v); return 1; }
    while (v) { tmp[n++] = (uint8_t)v; v >>= 8; }
    if (tmp[n - 1] & 0x80) tmp[n++] = 0;
    out[0] = (uint8_t)n;
    memcpy(out + 1, tmp, n);
    return n + 1;
}

/* <v> OP_CLTV (0xb1) or OP_CSV (0xb2), OP_DROP, <32-byte key>, OP_CHECKSIG;
 * then its BIP 341 leaf hash (leaf version 0xc0). */
static void timelock_leaf(uint32_t v, uint8_t op, const uint8_t host33[33], uint8_t leaf_hash[32])
{
    uint8_t script[64];
    size_t n = scriptnum(script, v);
    uint8_t pre[2];
    tr_sha256_t s;
    script[n++] = op;
    script[n++] = 0x75;
    script[n++] = 0x20;
    memcpy(script + n, host33 + 1, 32);
    n += 32;
    script[n++] = 0xac;
    pre[0] = 0xc0;
    pre[1] = (uint8_t)n;
    tr_tagged_init(&s, "TapLeaf");
    tr_sha256_write(&s, pre, 2);
    tr_sha256_write(&s, script, n);
    tr_sha256_done(&s, leaf_hash);
}

void tr_timelock_leaf(uint32_t v, uint8_t op, const uint8_t host33[33], uint8_t leaf_hash[32])
{
    timelock_leaf(v, op, host33, leaf_hash);
}

void gz_tree_timeout_leaf(uint32_t cltv, const uint8_t host_key[33], uint8_t leaf_hash[32])
{
    timelock_leaf(cltv, 0xb1, host_key, leaf_hash);
}

void gz_tree_csv_leaf(uint32_t csv, const uint8_t host_key[33], uint8_t leaf_hash[32])
{
    timelock_leaf(csv, 0xb2, host_key, leaf_hash);
}

static void taptweak(const uint8_t internal[32], const uint8_t *merkle, uint8_t out[32])
{
    tr_sha256_t s;
    tr_tagged_init(&s, "TapTweak");
    tr_sha256_write(&s, internal, 32);
    if (merkle) tr_sha256_write(&s, merkle, 32);
    tr_sha256_done(&s, out);
}

static void p2tr(uint8_t script[34], const uint8_t key[32])
{
    script[0] = 0x51;
    script[1] = 0x20;
    memcpy(script + 2, key, 32);
}

typedef struct {
    const gz_tree_build_in_t *in;
    const gz_tree_crypto_t *cr;
    gz_tree_t *t;
    gz_tree_b_err_t err;
    int rule1;                  /* spare rule 1 (terms.md 4.2a): sized bottom-up */
    uint64_t stock;             /* its S_min(R) */
    int solo;                   /* the solo tree (terms.md 4.2b): channels on the last tree transactions */
} bld_t;

/* The solo tree's child kinds (SOLO-TREE.md 3, reservation 2): never
 * serialised. This stage builds nodes and channels; a stock is refused. */
enum { TR_CHILD_NODE = 0, TR_CHILD_CHANNEL = 1, TR_CHILD_STOCK = 2 };

static int solo_child_kind(const gz_tree_build_in_t *in, uint32_t size, uint32_t depth)
{
    return tr_level(in->levels, in->n_levels, depth) == GZ_TERMS_LEAF_PS && size == 1 ? TR_CHILD_CHANNEL : TR_CHILD_NODE;
}

static uint32_t height_less(uint32_t E, uint32_t off) { return E > off ? E - off : 0; }

/* node_reserve: the fee of a transaction with k P2TR outputs and its anchor;
 * UINT64_MAX when the rate gives no payable fee (then no input covers it). */
static uint64_t node_cost(uint64_t rate, uint32_t k)
{
    uint64_t fee = gz_tree_fee(rate, k);
    return fee == GZ_TREE_FEE_INVALID ? UINT64_MAX : fee + gz_tree_anchor(rate);
}

/* add_node: kind, signers, parent link, the node's own spending script. */
static int add_node(bld_t *b, uint8_t kind, uint32_t depth, uint32_t first, uint32_t count, int parent,
                    uint32_t parent_vout, uint32_t cltv, uint64_t input)
{
    gz_tree_t *t = b->t;
    gz_tree_node_t *n;
    uint8_t out_key[32];
    if (t->n_nodes >= GZ_TREE_MAX_NODES) { b->err = GZ_TREE_B_ARGUMENT; return -1; }
    n = &t->node[t->n_nodes];
    memset(n, 0, sizeof *n);
    n->kind = kind;
    n->depth = (uint8_t)depth;
    n->parent = (int16_t)parent;
    n->parent_vout = (uint8_t)parent_vout;
    n->first = (uint16_t)first;
    n->count = (uint16_t)count;
    n->cltv = cltv;
    n->spent_amount = input;
    n->nsequence = b->in->profile == GZ_TREE_PROFILE_D2 ? GZ_TREE_D2_NSEQUENCE
                 : kind == GZ_NODE_LEAF_KICKOFF ? 0xffffffffu : 0xfffffffeu;
    if (cltv > 0) {
        timelock_leaf(cltv, 0xb1, b->in->host_key, n->merkle);
        n->has_merkle = 1;
    }
    if (!b->cr->agg_tweak(b->cr->ctx, b->in->host_key, b->in->member_keys + first, count,
                          n->has_merkle ? n->merkle : NULL, n->internal, out_key)) {
        b->err = GZ_TREE_B_CRYPTO;
        return -1;
    }
    taptweak(n->internal, n->has_merkle ? n->merkle : NULL, n->tweak);
    p2tr(n->spent_script, out_key);
    return (int)t->n_nodes++;
}

static void add_output(gz_tree_node_t *n, uint8_t kind, uint64_t amount, const uint8_t *script, uint8_t len)
{
    n->out_kind[n->n_out] = kind;
    n->out_amount[n->n_out] = amount;
    n->out_script_len[n->n_out] = len;
    memcpy(n->out_script[n->n_out], script, len);
    n->n_out++;
}

static int subtree(bld_t *b, uint32_t first, uint32_t count, int parent, uint32_t parent_vout, uint32_t depth,
                   uint64_t input);

/* terms.md 4.2b: node `idx` of the solo tree, its k children of `sizes`
 * members from `first`, its input less fee and anchor `budget`. Each child is
 * a node of exactly its R_S or a channel of exactly c (CN-2's key), in member
 * order, and they add up to the budget exactly; then the P2A. */
static int solo_node(bld_t *b, int idx, uint32_t first, uint32_t k, const uint32_t *sizes, uint32_t depth,
                     uint64_t budget)
{
    const gz_tree_build_in_t *in = b->in;
    gz_tree_t *t = b->t;
    uint64_t need[16], sum = 0, rate = in->tree_feerate;
    uint8_t script[16][34], key[32];
    uint32_t j, off = first;
    int kind[16];
    for (j = 0; j < k; j++) {
        kind[j] = solo_child_kind(in, sizes[j], depth + 1);
        if (kind[j] == TR_CHILD_STOCK) { b->err = GZ_TREE_B_ARGUMENT; return 0; }
        if (!tr_requirement_solo(in->levels, in->n_levels, sizes[j], depth + 1, in->capacity, rate, &need[j])) {
            b->err = GZ_TREE_B_SOLO_FUNDING;
            return 0;
        }
        sum += need[j];                                     /* each at most 2.1e15 */
    }
    if (sum != budget) { b->err = GZ_TREE_B_SOLO_FUNDING; return 0; }
    for (j = 0; j < k; j++) {
        if (kind[j] == TR_CHILD_CHANNEL) {
            /* CN-2: the channel's key is KeyAgg(host, member), BIP 86, no script */
            if (!b->cr->agg_tweak(b->cr->ctx, in->host_key, in->member_keys + off, 1, NULL, t->chan_internal[off], key)) {
                b->err = GZ_TREE_B_CRYPTO;
                return 0;
            }
            p2tr(script[j], key);
            t->leaf_state[off] = (uint16_t)idx;
            t->chan_vout[off] = (uint8_t)j;
        } else {
            uint16_t child = t->n_nodes;
            if (!subtree(b, off, sizes[j], idx, j, depth + 1, need[j])) return 0;
            memcpy(script[j], t->node[child].spent_script, 34);
        }
        off += sizes[j];
    }
    for (j = 0; j < k; j++)
        add_output(&t->node[idx], kind[j] == TR_CHILD_CHANNEL ? GZ_OUT_CHANNEL : GZ_OUT_CHILD, need[j], script[j], 34);
    add_output(&t->node[idx], GZ_OUT_ANCHOR, gz_tree_anchor(rate), P2A, 4);
    return 1;
}

static int subtree(bld_t *b, uint32_t first, uint32_t count, int parent, uint32_t parent_vout, uint32_t depth,
                   uint64_t input)
{
    const gz_tree_build_in_t *in = b->in;
    gz_tree_t *t = b->t;
    uint64_t rate = in->tree_feerate, anchor = gz_tree_anchor(rate), cost;
    uint32_t a = tr_level(in->levels, in->n_levels, depth);
    /* D2: the builder's end height is 0, so no node has a timeout (SR-8). */
    uint32_t E = in->profile == GZ_TREE_PROFILE_D2 ? 0 : in->end_height;
    uint32_t ko = depth == 0 ? 0 : height_less(E, (2 * depth - 1) * GZ_TREE_TIMEOUT_STEP);
    uint32_t st = depth == 0 ? E : height_less(E, 2 * depth * GZ_TREE_TIMEOUT_STEP);
    int leaf = a == GZ_TERMS_LEAF_PS && count == 1;
    if (depth >= GZ_TREE_MAX_DEPTH) { b->err = GZ_TREE_B_ARGUMENT; return 0; }
    if (leaf && b->solo) { b->err = GZ_TREE_B_SPLIT; return 0; }     /* a channel is never a node */
    if (!leaf) {
        uint32_t sizes[16], k, j, off = first;
        int ko_idx, child_first[16];
        uint64_t budget, per, rem, need[16];
        k = tr_children(in->levels, in->n_levels, count, depth, sizes);
        if (k == 0) { b->err = GZ_TREE_B_SPLIT; return 0; }
        /* Every interior node must be fixed (kickoff-only): fixed_levels = D. */
        if (depth >= in->fixed_levels) { b->err = GZ_TREE_B_FIXED_LEVELS; return 0; }
        cost = node_cost(rate, k);                     /* k children and the anchor */
        ko_idx = add_node(b, GZ_NODE_FIXED, depth, first, count, parent, parent_vout, ko, input);
        if (ko_idx < 0) return 0;
        if (input <= cost) { b->err = GZ_TREE_B_UNDERFUNDED; return 0; }
        budget = input - cost;
        per = budget / k;
        rem = budget - per * k;
        if (b->solo) return solo_node(b, ko_idx, first, k, sizes, depth, budget);
        if (b->rule1) {
            /* Spare rule 1: output j is exactly R1(child j), and they add up
             * to the budget exactly (the import's child_budgets_for). */
            uint64_t sum = 0;
            for (j = 0; j < k; j++) {
                if (!tr_requirement_r1(in->levels, in->n_levels, sizes[j], depth + 1, in->capacity, b->stock, rate,
                                       &need[j])) {
                    b->err = GZ_TREE_B_RULE1_FUNDING;
                    return 0;
                }
                sum += need[j];                      /* each at most 2.1e15 */
            }
            if (sum != budget) { b->err = GZ_TREE_B_RULE1_FUNDING; return 0; }
        } else {
            for (j = 0; j < k; j++) need[j] = per + (j == k - 1 ? rem : 0);
        }
        for (j = 0; j < k; j++) {
            child_first[j] = t->n_nodes;
            if (!subtree(b, off, sizes[j], ko_idx, j, depth + 1, need[j])) return 0;
            off += sizes[j];
        }
        for (j = 0; j < k; j++)
            add_output(&t->node[ko_idx], GZ_OUT_CHILD, need[j], t->node[child_first[j]].spent_script, 34);
        add_output(&t->node[ko_idx], GZ_OUT_ANCHOR, anchor, P2A, 4);
        return 1;
    } else {
        int ko_idx, st_idx;
        uint64_t ko_out, total, per, leaf_cost, chan, spare;
        gz_tree_node_t *s;
        uint8_t lmerkle[32], linternal[32], lkey[32], lscript[34];
        uint32_t csv = in->lstock_csv ? in->lstock_csv : GZ_TREE_LSTOCK_DEFAULT;
        cost = node_cost(rate, 1);                     /* the kickoff: the leaf transaction's output and the anchor */
        leaf_cost = node_cost(rate, 2);                /* the leaf transaction: channel, spare liquidity, anchor */
        ko_idx = add_node(b, GZ_NODE_LEAF_KICKOFF, depth, first, 1, parent, parent_vout, ko, input);
        if (ko_idx < 0) return 0;
        st_idx = add_node(b, GZ_NODE_LEAF_STATE, depth, first, 1, ko_idx, 0, st, 0);
        if (st_idx < 0) return 0;
        if (input <= cost) { b->err = GZ_TREE_B_UNDERFUNDED; return 0; }
        ko_out = input - cost;
        add_output(&t->node[ko_idx], GZ_OUT_STATE, ko_out, t->node[st_idx].spent_script, 34);
        add_output(&t->node[ko_idx], GZ_OUT_ANCHOR, anchor, P2A, 4);
        s = &t->node[st_idx];
        s->spent_amount = ko_out;
        total = ko_out > leaf_cost ? ko_out - leaf_cost : 0;
        per = total / 2;
        if (b->rule1) {
            /* Spare rule 1: the channel exactly c, the spare the rest, which
             * the bottom-up sizing makes S_min(R) (the import's
             * leaf_output_amounts with member capacities: below 546 refused). */
            if (total < in->capacity || total - in->capacity < GZ_TREE_DUST_SAT) { b->err = GZ_TREE_B_DUST; return 0; }
            chan = in->capacity;
            spare = total - in->capacity;
        } else {
            if (per < GZ_TREE_DUST_SAT) { b->err = GZ_TREE_B_DUST; return 0; }
            chan = per;
            spare = per + (total - per * 2);
        }
        timelock_leaf(csv, 0xb2, in->host_key, lmerkle);
        if (!b->cr->agg_tweak(b->cr->ctx, in->host_key, in->member_keys + first, 1, lmerkle, linternal, lkey)
            || !tr_eq(linternal, s->internal, 32)) {
            b->err = GZ_TREE_B_CRYPTO;
            return 0;
        }
        p2tr(lscript, lkey);
        s->lstock_csv = csv;
        memcpy(s->lstock_merkle, lmerkle, 32);
        add_output(s, GZ_OUT_CHANNEL, chan, s->spent_script, 34);
        add_output(s, GZ_OUT_LSTOCK, spare, lscript, 34);
        add_output(s, GZ_OUT_ANCHOR, anchor, P2A, 4);
        t->leaf_state[first] = (uint16_t)st_idx;
        return 1;
    }
}

static size_t put_varint(uint8_t *p, uint64_t v)
{
    if (v < 0xfd) { p[0] = (uint8_t)v; return 1; }
    p[0] = 0xfd; p[1] = (uint8_t)v; p[2] = (uint8_t)(v >> 8);   /* never more than 0xffff here */
    return 3;
}

static void serialise(gz_tree_node_t *n)
{
    uint8_t *p = n->tx;
    size_t i = 0, o;
    tr_le32(p, GZ_TREE_TX_VERSION); i = 4;      /* version 3: TRUC */
    p[i++] = 1;                                 /* one input */
    memcpy(p + i, n->spent_txid, 32); i += 32;
    tr_le32(p + i, n->spent_vout); i += 4;
    p[i++] = 0;                                 /* empty scriptSig */
    tr_le32(p + i, n->nsequence); i += 4;
    p[i++] = n->n_out;
    for (o = 0; o < n->n_out; o++) {
        tr_le64(p + i, n->out_amount[o]); i += 8;
        i += put_varint(p + i, n->out_script_len[o]);
        memcpy(p + i, n->out_script[o], n->out_script_len[o]);
        i += n->out_script_len[o];
    }
    tr_le32(p + i, 0); i += 4;                  /* lock time */
    n->tx_len = (uint16_t)i;
    tr_sha256d(n->tx, i, n->txid);
}

gz_tree_b_err_t gz_tree_build(const gz_tree_build_in_t *in, const gz_tree_crypto_t *cr, gz_tree_t *t)
{
    GZ_AX_LABEL(TREE);   /* spec/safety-rule.md 3b: AX family TREE, created here */
    bld_t b;
    uint8_t depths[GZ_TREE_MAX_MEMBERS], D = 0, out_key[32];
    uint32_t i;
    uint64_t ub, fee1, min_funding;
    if (!in || !cr || !cr->agg_tweak || !t || !in->host_key || !in->member_keys || !in->levels
        || in->n_levels < 1 || in->n_levels > GZ_TREE_MAX_LEVELS || in->n_members < 1
        || in->n_members > GZ_TREE_MAX_MEMBERS)
        return GZ_TREE_B_ARGUMENT;
    if (in->profile != 0 && in->profile != GZ_TREE_PROFILE_INTERIM && in->profile != GZ_TREE_PROFILE_D2)
        return GZ_TREE_B_ARGUMENT;
    /* Spare rule 1: design 2 only, every capacity at least 546 and at most the
     * import's bound (factory_set_member_capacities). */
    if (in->spare_rule != GZ_TREE_SPARE_RULE_0
        && (in->spare_rule != GZ_TREE_SPARE_RULE_1 || in->profile != GZ_TREE_PROFILE_D2
            || in->capacity < GZ_TREE_DUST_SAT || in->capacity > GZ_TREE_CAPACITY_MAX))
        return GZ_TREE_B_ARGUMENT;
    /* The solo tree (terms.md 4.2b): design 2, no spare rule, c within the bound. */
    if (in->leaf_form != GZ_TREE_LEAF_FORM_PAIR
        && (in->leaf_form != GZ_TREE_LEAF_FORM_SOLO || in->profile != GZ_TREE_PROFILE_D2
            || in->spare_rule != GZ_TREE_SPARE_RULE_0 || in->capacity < GZ_TREE_DUST_SAT
            || in->capacity > GZ_TREE_CAPACITY_MAX))
        return GZ_TREE_B_ARGUMENT;
    memset(t, 0, sizeof *t);
    t->n_members = in->n_members;
    if (!gz_tree_split(in->levels, in->n_levels, in->n_members, depths)) return GZ_TREE_B_SPLIT;
    for (i = 0; i < in->n_members; i++)
        if (depths[i] > D) D = depths[i];
    if (in->fixed_levels != D) return GZ_TREE_B_FIXED_LEVELS;
    /* factory_build_tree's minimum: 2 (2 leaves - 1) times the fee and anchor
     * of a one-output transaction, + 1,092 per leaf; and a rate whose fees
     * could pass the money supply is refused. */
    ub = 2 * (2 * (uint64_t)in->n_members - 1);
    fee1 = gz_tree_fee(in->tree_feerate, 1);
    if (fee1 == GZ_TREE_FEE_INVALID || fee1 > GZ_TREE_FEE_MAX_SAT / (ub + 1)) return GZ_TREE_B_IMPORT_MINIMUM;
    min_funding = ub * (fee1 + gz_tree_anchor(in->tree_feerate)) + 1092 * (uint64_t)in->n_members;
    if (in->funding_amount < min_funding) return GZ_TREE_B_IMPORT_MINIMUM;
    if (!cr->agg_tweak(cr->ctx, in->host_key, in->member_keys, in->n_members, NULL, t->funding_internal, out_key))
        return GZ_TREE_B_CRYPTO;
    b.in = in; b.cr = cr; b.t = t; b.err = GZ_TREE_B_OK;
    b.rule1 = in->spare_rule == GZ_TREE_SPARE_RULE_1;
    b.stock = 0;
    b.solo = in->leaf_form == GZ_TREE_LEAF_FORM_SOLO;
    if (b.solo) {
        /* The funding output must be exactly R_S(root), checked before any node. */
        uint64_t need;
        if (!tr_requirement_solo(in->levels, in->n_levels, in->n_members, 0, in->capacity, in->tree_feerate, &need)
            || need != in->funding_amount)
            return GZ_TREE_B_SOLO_FUNDING;
        t->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    }
    if (b.rule1) {
        /* The funding output must be exactly what the root needs (the import's
         * factory_build_tree with member capacities), checked before any node. */
        uint64_t need;
        b.stock = gz_tree_spare_min(in->tree_feerate);
        if (b.stock == GZ_TREE_FEE_INVALID
            || !tr_requirement_r1(in->levels, in->n_levels, in->n_members, 0, in->capacity, b.stock, in->tree_feerate,
                                  &need)
            || need != in->funding_amount)
            return GZ_TREE_B_RULE1_FUNDING;
    }
    if (!subtree(&b, 0, in->n_members, -1, 0, 0, in->funding_amount)) return b.err ? b.err : GZ_TREE_B_SPLIT;
    for (i = 0; i < t->n_nodes; i++) {
        gz_tree_node_t *n = &t->node[i];
        if (n->parent < 0) {
            memcpy(n->spent_txid, in->funding_txid, 32);
            n->spent_vout = in->funding_vout;
        } else {
            memcpy(n->spent_txid, t->node[n->parent].txid, 32);
            n->spent_vout = n->parent_vout;
        }
        serialise(n);
        gz_tx_sighash1(n->tx, n->tx_len, n->spent_amount, n->spent_script, 34, n->sighash);
    }
    return GZ_TREE_B_OK;
}

/* ---------------------------------------------------------- transactions */

static int read_varint(const uint8_t *p, size_t len, size_t *i, uint64_t *v)
{
    uint8_t f;
    size_t need, k;
    if (*i >= len) return 0;
    f = p[(*i)++];
    if (f < 0xfd) { *v = f; return 1; }
    need = f == 0xfd ? 2 : f == 0xfe ? 4 : 8;
    if (len - *i < need) return 0;
    *v = 0;
    for (k = need; k > 0; k--) *v = *v << 8 | p[*i + k - 1];
    *i += need;
    /* canonical only, as Bitcoin Core's deserialiser */
    return !((f == 0xfd && *v < 0xfd) || (f == 0xfe && *v < 0x10000) || (f == 0xff && *v < 0x100000000ull));
}

int gz_tx_parse(const uint8_t *tx, size_t len, gz_tx_info_t *info)
{
    size_t i = 4, k;
    uint64_t n, l;
    if (!tx || !info || len < 10) return 0;
    info->version = tr_rd_le32(tx);
    if (!read_varint(tx, len, &i, &n) || n == 0 || n > 10000) return 0;   /* 0: a witness marker */
    info->n_in = (size_t)n;
    info->in_at = i;
    for (k = 0; k < info->n_in; k++) {
        if (len - i < 36) return 0;
        i += 36;
        if (!read_varint(tx, len, &i, &l) || l > len - i) return 0;
        i += (size_t)l;
        if (len - i < 4) return 0;
        i += 4;
    }
    if (!read_varint(tx, len, &i, &n) || n > 10000) return 0;
    info->n_out = (size_t)n;
    info->out_at = i;
    for (k = 0; k < info->n_out; k++) {
        if (len - i < 8) return 0;
        i += 8;
        if (!read_varint(tx, len, &i, &l) || l > len - i) return 0;
        i += (size_t)l;
    }
    if (len - i != 4) return 0;
    info->locktime = tr_rd_le32(tx + i);
    return 1;
}

int gz_tx_output(const uint8_t *tx, size_t len, const gz_tx_info_t *info, size_t idx, uint64_t *amount,
                 const uint8_t **script, size_t *script_len)
{
    size_t i = info->out_at, k;
    uint64_t l;
    if (idx >= info->n_out) return 0;
    for (k = 0; k <= idx; k++) {
        uint64_t a = tr_rd_le64(tx + i);
        i += 8;
        if (!read_varint(tx, len, &i, &l)) return 0;
        if (k == idx) {
            if (amount) *amount = a;
            if (script) *script = tx + i;
            if (script_len) *script_len = (size_t)l;
            return 1;
        }
        i += (size_t)l;
    }
    return 0;
}

int gz_tx_input(const uint8_t *tx, size_t len, const gz_tx_info_t *info, size_t idx, const uint8_t **outpoint,
                size_t *script_len, uint32_t *sequence)
{
    size_t i = info->in_at, k;
    uint64_t l;
    if (idx >= info->n_in) return 0;
    for (k = 0; k <= idx; k++) {
        const uint8_t *op = tx + i;
        i += 36;
        if (!read_varint(tx, len, &i, &l)) return 0;
        if (k == idx) {
            if (outpoint) *outpoint = op;
            if (script_len) *script_len = (size_t)l;
            if (sequence) *sequence = tr_rd_le32(tx + i + (size_t)l);
            return 1;
        }
        i += (size_t)l + 4;
    }
    return 0;
}

void gz_tx_txid(const uint8_t *tx, size_t len, uint8_t txid[32])
{
    tr_sha256d(tx, len, txid);
}

int gz_tx_sighash1(const uint8_t *tx, size_t len, uint64_t amount, const uint8_t *script, size_t script_len,
                   uint8_t out[32])
{
    gz_tx_info_t info;
    const uint8_t *op;
    size_t sl;
    uint32_t seq;
    uint8_t h[32], b[9], m[1 + 4 + 4];
    tr_sha256_t s, x;
    if (!gz_tx_parse(tx, len, &info) || info.n_in != 1 || !script || script_len > 0xfc) return 0;
    if (!gz_tx_input(tx, len, &info, 0, &op, &sl, &seq)) return 0;
    tr_tagged_init(&s, "TapSighash");
    m[0] = 0x00;                               /* epoch */
    tr_sha256_write(&s, m, 1);
    m[0] = 0x00;                               /* SIGHASH_DEFAULT */
    tr_le32(m + 1, info.version);
    tr_le32(m + 5, info.locktime);
    tr_sha256_write(&s, m, 9);
    tr_sha256(op, 36, h);                      /* sha_prevouts */
    tr_sha256_write(&s, h, 32);
    tr_le64(b, amount);                        /* sha_amounts */
    tr_sha256(b, 8, h);
    tr_sha256_write(&s, h, 32);
    tr_sha256_init(&x);                        /* sha_scriptpubkeys */
    b[0] = (uint8_t)script_len;
    tr_sha256_write(&x, b, 1);
    tr_sha256_write(&x, script, script_len);
    tr_sha256_done(&x, h);
    tr_sha256_write(&s, h, 32);
    tr_le32(b, seq);                           /* sha_sequences */
    tr_sha256(b, 4, h);
    tr_sha256_write(&s, h, 32);
    tr_sha256(tx + info.out_at, len - 4 - info.out_at, h);   /* sha_outputs */
    tr_sha256_write(&s, h, 32);
    m[0] = 0x00;                               /* spend type: key path, no annex */
    tr_le32(m + 1, 0);                         /* input index */
    tr_sha256_write(&s, m, 5);
    tr_sha256_done(&s, out);
    return 1;
}

/* -------------------------------------------------- 7.12 and 7.1 digests */

static void w_u8(tr_sha256_t *s, uint32_t v) { uint8_t b = (uint8_t)v; tr_sha256_write(s, &b, 1); }
static void w_u16(tr_sha256_t *s, uint32_t v) { uint8_t b[2]; tr_be16(b, v); tr_sha256_write(s, b, 2); }
static void w_u32(tr_sha256_t *s, uint32_t v) { uint8_t b[4]; tr_be32(b, v); tr_sha256_write(s, b, 4); }
static void w_u64(tr_sha256_t *s, uint64_t v) { uint8_t b[8]; tr_be64(b, v); tr_sha256_write(s, b, 8); }
static void w_outpoint(tr_sha256_t *s, const uint8_t txid[32], uint32_t vout)
{
    tr_sha256_write(s, txid, 32);
    w_u32(s, vout);                             /* big-endian here (messages.md section 1) */
}

/* Every node as one key-path item, indices 0 .. n_nodes - 1 (the count is the caller's). */
static void w_node_items(tr_sha256_t *s, const gz_tree_t *t)
{
    uint32_t i, k;
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *n = &t->node[i];
        w_u32(s, i);
        w_outpoint(s, n->spent_txid, n->spent_vout);
        tr_sha256_write(s, n->sighash, 32);
        w_u8(s, 0);                             /* key path */
        tr_sha256_write(s, n->tweak, 32);
        w_u16(s, 1 + (uint32_t)n->count);
        w_u16(s, 0);                            /* the host */
        for (k = 0; k < n->count; k++) w_u16(s, 1 + (uint32_t)n->first + k);
    }
}

static void w_items(tr_sha256_t *s, const gz_tree_t *t)
{
    w_u32(s, t->n_nodes);
    w_node_items(s, t);
}

static void w_tree_head(tr_sha256_t *s, const uint8_t chain[32], const uint8_t funding_txid[32], uint32_t funding_vout,
                        uint64_t funding_amount, const gz_tree_participant_t *ps, size_t np)
{
    size_t i;
    tr_tagged_init(s, "gazpacho/tree");
    tr_sha256_write(s, chain, 32);
    w_outpoint(s, funding_txid, funding_vout);
    w_u64(s, funding_amount);
    w_u16(s, (uint32_t)np);
    for (i = 0; i < np; i++) tr_sha256_write(s, ps[i].factory_key, 33);
}

void gz_tree_digest(const gz_tree_t *t, const uint8_t chain[32], const uint8_t funding_txid[32], uint32_t funding_vout,
                    uint64_t funding_amount, const gz_tree_participant_t *ps, size_t np, uint8_t out[32])
{
    tr_sha256_t s;
    w_tree_head(&s, chain, funding_txid, funding_vout, funding_amount, ps, np);
    w_items(&s, t);
    tr_sha256_done(&s, out);
}

int gz_tree_d2_digest(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34], const uint8_t chain[32],
                      const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t funding_amount,
                      const gz_tree_participant_t *parts, size_t np, uint8_t *buf, size_t cap, uint8_t out[32])
{
    tr_sha256_t s;
    uint8_t txid[32], sighash[32];
    size_t len;
    uint32_t j, k;
    if (!t || !ps || !scripts || !buf || ps->n > GZ_PAYOUT_MAX || ps->n_members != t->n_members) return 0;
    w_tree_head(&s, chain, funding_txid, funding_vout, funding_amount, parts, np);
    w_u32(&s, (uint32_t)t->n_nodes + ps->n);
    w_node_items(&s, t);
    for (j = 0; j < ps->n; j++) {               /* then each payout, in gz_tree_payouts' order */
        const gz_payout_t *p = &ps->p[j];
        if (gz_payout_tx(ps, p, scripts, buf, cap, &len, txid, sighash) != GZ_PAYOUT_OK) return 0;
        w_u32(&s, (uint32_t)t->n_nodes + j);
        w_outpoint(&s, p->spent_txid, p->spent_vout);
        tr_sha256_write(&s, sighash, 32);
        w_u8(&s, 0);                            /* key path (the spare's: its one leaf in the tweak) */
        tr_sha256_write(&s, p->tweak, 32);
        w_u16(&s, 1 + (uint32_t)p->count);
        w_u16(&s, 0);                           /* the host */
        for (k = 0; k < p->count; k++) w_u16(&s, 1 + (uint32_t)p->first + k);
    }
    tr_sha256_done(&s, out);
    return 1;
}

void gz_tree_round_id(const gz_tree_t *t, const uint8_t chain[32], const uint8_t host_key[33],
                      const uint8_t outer_digest[32], const uint8_t terms_digest[32], const uint8_t funding_txid[32],
                      uint32_t funding_vout, uint64_t funding_amount, const gz_tree_participant_t *ps, size_t np,
                      const uint8_t host_random[32], uint8_t out[32])
{
    static const uint8_t protocol[4] = {0x67, 0x7a, 0x66, 0x01};
    tr_sha256_t s;
    size_t i;
    tr_tagged_init(&s, "gazpacho/round_id");
    tr_sha256_write(&s, protocol, 4);
    tr_sha256_write(&s, chain, 32);
    tr_sha256_write(&s, host_key, 33);
    tr_sha256_write(&s, outer_digest, 32);
    tr_sha256_write(&s, terms_digest, 32);
    w_outpoint(&s, funding_txid, funding_vout);
    w_u64(&s, funding_amount);
    w_u16(&s, (uint32_t)np);
    for (i = 0; i < np; i++) tr_sha256_write(&s, ps[i].factory_key, 33);
    for (i = 0; i < np; i++) tr_sha256_write(&s, ps[i].contribution_key, 33);
    w_u8(&s, 1);                                /* purpose: creation */
    w_u8(&s, 1);                                /* one tier */
    w_u32(&s, t->n_nodes);                      /* its size */
    w_items(&s, t);
    tr_sha256_write(&s, host_random, 32);
    tr_sha256_done(&s, out);
}

/* Each payout of `ps` as an item after the tree's nodes, in gz_tree_payouts' order (as gz_tree_d2_digest). */
static int w_payout_items(tr_sha256_t *s, const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34],
                          uint8_t *buf, size_t cap)
{
    uint8_t txid[32], sighash[32];
    size_t len;
    uint32_t j, k;
    for (j = 0; j < ps->n; j++) {
        const gz_payout_t *p = &ps->p[j];
        if (gz_payout_tx(ps, p, scripts, buf, cap, &len, txid, sighash) != GZ_PAYOUT_OK) return 0;
        w_u32(s, (uint32_t)t->n_nodes + j);
        w_outpoint(s, p->spent_txid, p->spent_vout);
        tr_sha256_write(s, sighash, 32);
        w_u8(s, 0);                             /* key path */
        tr_sha256_write(s, p->tweak, 32);
        w_u16(s, 1 + (uint32_t)p->count);
        w_u16(s, 0);                            /* the host */
        for (k = 0; k < p->count; k++) w_u16(s, 1 + (uint32_t)p->first + k);
    }
    return 1;
}

int gz_tree_d2_round_id(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34], const uint8_t chain[32],
                        const uint8_t host_key[33], const uint8_t outer_digest[32], const uint8_t terms_digest[32],
                        const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t funding_amount,
                        const gz_tree_participant_t *parts, size_t np, const uint8_t host_random[32], uint8_t *buf,
                        size_t cap, uint8_t out[32])
{
    static const uint8_t protocol[4] = {0x67, 0x7a, 0x66, 0x01};
    tr_sha256_t s;
    size_t i;
    if (!t || !ps || !scripts || !parts || !buf || ps->n > GZ_PAYOUT_MAX || ps->n_members != t->n_members) return 0;
    tr_tagged_init(&s, "gazpacho/round_id");
    tr_sha256_write(&s, protocol, 4);
    tr_sha256_write(&s, chain, 32);
    tr_sha256_write(&s, host_key, 33);
    tr_sha256_write(&s, outer_digest, 32);
    tr_sha256_write(&s, terms_digest, 32);
    w_outpoint(&s, funding_txid, funding_vout);
    w_u64(&s, funding_amount);
    w_u16(&s, (uint32_t)np);
    for (i = 0; i < np; i++) tr_sha256_write(&s, parts[i].factory_key, 33);
    for (i = 0; i < np; i++) tr_sha256_write(&s, parts[i].contribution_key, 33);
    w_u8(&s, 1);                                /* purpose: creation */
    w_u8(&s, 1);                                /* one tier */
    w_u32(&s, (uint32_t)t->n_nodes + ps->n);    /* its size: the nodes and the payouts (G1) */
    w_u32(&s, (uint32_t)t->n_nodes + ps->n);    /* the items */
    w_node_items(&s, t);
    if (!w_payout_items(&s, t, ps, scripts, buf, cap)) return 0;
    tr_sha256_write(&s, host_random, 32);
    tr_sha256_done(&s, out);
    return 1;
}

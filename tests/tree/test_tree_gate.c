/* The zero-balance gate (spec/safety-rule.md 12; spec/exit.md 1.2, 3.1 to
 * 3.3), on real trees built from the T1 terms with the test keys:
 *   - an INTERIM tree with any nonzero member balance is refused, and a
 *     factory that already holds one fails closed;
 *   - a design-2 tree is not refused by this gate;
 *   - the profile comes from the held bytes alone: every condition of the
 *     derivation is broken once and gives UNKNOWN, which is refused;
 *   - a tree rebuilt after a restart, or filled from the bytes only, gives
 *     the same profile.
 *
 * REQUIRED TEST (tools/check-zero-balance-gate.py): the ctest name
 * tree_zero_balance_gate and the functions interim_nonzero_balance_refused
 * and design2_balance_not_refused must stay; channel work keeps them. */
#include "tree_test.h"
#include "gazpacho/tree_import.h"
#include "../../core/tree/internal.h"

#include <stddef.h>

#define TIP 290000u
#define E_T1 (TIP + 180u)

static gz_tree_t TREE, TREE2;
static gz_tree_crypto_t CR;
static gz_tree_participant_t PARTS[GZ_TREE_MAX_MEMBERS + 1];
static uint8_t FUND_TXID[32];
static int PAYOUTS_ANSWER, PAYOUTS_CALLS;

static int payouts(void *ctx, const gz_tree_t *t)
{
    (void)ctx;
    (void)t;
    PAYOUTS_CALLS++;
    return PAYOUTS_ANSWER;
}

/* A tree of n members at end height E, as the member's rebuild makes it. */
static int build(uint32_t n, uint32_t E, gz_tree_t *t)
{
    gz_terms_outer_t o;
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    uint32_t i;
    char label[64];
    t1_terms(&o);
    if (gz_tree_params(&o, n, &prm) != GZ_TREE_P_OK) return 0;
    memset(PARTS, 0, sizeof PARTS);
    test_pub("host factory 0", PARTS[0].factory_key);
    for (i = 0; i < n; i++) {
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, PARTS[i + 1].factory_key);
        memcpy(keys[i], PARTS[i + 1].factory_key, 33);
    }
    for (i = 0; i < 32; i++) FUND_TXID[i] = (uint8_t)(0xa0 + i);
    memset(&bi, 0, sizeof bi);
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = prm.D;
    bi.n_members = n;
    bi.host_key = PARTS[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = E;
    bi.tree_feerate = prm.tree_feerate;
    bi.lstock_csv = 144;
    memcpy(bi.funding_txid, FUND_TXID, 32);
    bi.funding_vout = 1;
    bi.funding_amount = prm.funding_amount;
    return gz_tree_build(&bi, &CR, t) == GZ_TREE_B_OK;
}

static gz_tree_profile_in_t input(const gz_tree_t *t, uint32_t E)
{
    gz_tree_profile_in_t in;
    memset(&in, 0, sizeof in);
    in.t = t;
    in.participants = PARTS;
    in.n_participants = t->n_members + 1;
    in.funding_txid = FUND_TXID;
    in.funding_vout = 1;
    in.end_height = E;
    in.lstock_csv = 144;
    in.crypto = &CR;
    return in;
}

/* After a change to node bytes: every txid again, and each child's outpoint
 * (nodes come parents first). */
static void relink(gz_tree_t *t)
{
    uint16_t i;
    for (i = 0; i < t->n_nodes; i++) {
        gz_tree_node_t *n = &t->node[i];
        if (n->parent >= 0) memcpy(n->tx + 5, t->node[n->parent].txid, 32);
        gz_tx_txid(n->tx, n->tx_len, n->txid);
    }
}

/* Node i's outpoint names no node any more (one byte of its txid); later nodes relinked to it. */
static void orphan(gz_tree_t *t, uint16_t i)
{
    uint16_t k;
    t->node[i].tx[5] ^= 1;
    gz_tx_txid(t->node[i].tx, t->node[i].tx_len, t->node[i].txid);
    for (k = (uint16_t)(i + 1); k < t->n_nodes; k++) {
        gz_tree_node_t *n = &t->node[k];
        if (n->parent >= 0) memcpy(n->tx + 5, t->node[n->parent].txid, 32);
        gz_tx_txid(n->tx, n->tx_len, n->txid);
    }
}

static void set_sequence(gz_tree_node_t *n, uint32_t seq)
{
    n->tx[42] = (uint8_t)seq; n->tx[43] = (uint8_t)(seq >> 8); n->tx[44] = (uint8_t)(seq >> 16); n->tx[45] = (uint8_t)(seq >> 24);
}

/* A one-byte scriptSig (OP_TRUE) on the node's input. */
static void insert_scriptsig(gz_tree_node_t *n)
{
    memmove(n->tx + 43, n->tx + 42, n->tx_len - 42u);
    n->tx[41] = 1;
    n->tx[42] = 0x51;
    n->tx_len++;
}

/* A second input (another outpoint, empty scriptSig) after the first. */
static void add_input(gz_tree_node_t *n)
{
    memmove(n->tx + 46 + 41, n->tx + 46, n->tx_len - 46u);
    memset(n->tx + 46, 0x77, 36);
    n->tx[46 + 36] = 0;
    memset(n->tx + 46 + 37, 0xff, 4);
    n->tx[4] = 2;
    n->tx_len = (uint16_t)(n->tx_len + 41);
}

/* Nodes a and b change places (bytes and all): the order no longer puts a parent first. */
static void swap_nodes(gz_tree_t *t, uint16_t a, uint16_t b)
{
    static gz_tree_node_t tmp;
    tmp = t->node[a];
    t->node[a] = t->node[b];
    t->node[b] = tmp;
}

/* Output o's script: where it starts in the bytes (one input, empty scriptSig). */
static uint8_t *out_script(gz_tree_node_t *n, size_t o, uint8_t **amount)
{
    gz_tx_info_t info;
    const uint8_t *s;
    size_t len;
    uint64_t a;
    if (!gz_tx_parse(n->tx, n->tx_len, &info) || !gz_tx_output(n->tx, n->tx_len, &info, o, &a, &s, &len)) abort();
    if (amount) *amount = (uint8_t *)s - 9;
    return (uint8_t *)s;
}

/* The last node that spends an output of the root. */
static uint16_t root_child(const gz_tree_t *t)
{
    uint16_t i, k = 0;
    for (i = 1; i < t->n_nodes; i++)
        if (t->node[i].parent == 0) k = i;
    if (k == 0) abort();
    return k;
}

/* A copy of node i, its first output's amount changed (so another txid),
 * appended: the outpoint node i spends is spent a second time, by a node
 * with the same signers at the same depth. */
static void spend_again(gz_tree_t *t, uint16_t i)
{
    gz_tree_node_t *c = &t->node[t->n_nodes];
    uint8_t *a;
    *c = t->node[i];
    (void)out_script(c, 0, &a);
    a[0] ^= 1;
    gz_tx_txid(c->tx, c->tx_len, c->txid);
    t->n_nodes++;
}

/* Output o's script one byte longer (a 0 after the key): 35 bytes that start
 * as the P2TR output they were. */
static void longer_script(gz_tree_node_t *n, size_t o)
{
    uint8_t *s = out_script(n, o, NULL);
    size_t at = (size_t)(s - n->tx) + 34u;
    memmove(n->tx + at + 1, n->tx + at, n->tx_len - at);
    n->tx[at] = 0;
    s[-1] = 35;
    n->tx_len++;
}

/* Bytes again from the node's output fields (one input kept as it is). */
static void reserialise(gz_tree_node_t *n)
{
    uint8_t tx[GZ_TREE_MAX_TX], lock[4];
    size_t i = 46, o;
    memcpy(tx, n->tx, 46);
    memcpy(lock, n->tx + n->tx_len - 4, 4);
    tx[i++] = n->n_out;
    for (o = 0; o < n->n_out; o++) {
        uint64_t a = n->out_amount[o];
        int k;
        for (k = 0; k < 8; k++) tx[i++] = (uint8_t)(a >> (8 * k));
        tx[i++] = n->out_script_len[o];
        memcpy(tx + i, n->out_script[o], n->out_script_len[o]);
        i += n->out_script_len[o];
    }
    memcpy(tx + i, lock, 4);
    i += 4;
    memcpy(n->tx, tx, i);
    n->tx_len = (uint16_t)i;
}

/* Output o of node n becomes the node's signers tweaked with the spare
 * liquidity's leaf <144> CSV DROP <host> CHECKSIG: the host alone after a
 * relative delay. */
static void spare_like(gz_tree_node_t *n, size_t o)
{
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33], leaf[32], internal[32], key[32];
    uint16_t k;
    for (k = 0; k < n->count; k++) memcpy(keys[k], PARTS[1 + n->first + k].factory_key, 33);
    tr_timelock_leaf(144, 0xb2, PARTS[0].factory_key, leaf);
    if (!CR.agg_tweak(CR.ctx, PARTS[0].factory_key, (const uint8_t(*)[33])keys, n->count, leaf, internal, key)) abort();
    n->out_script_len[o] = 34;
    n->out_script[o][0] = 0x51;
    n->out_script[o][1] = 0x20;
    memcpy(n->out_script[o] + 2, key, 32);
    n->out_amount[o] = 240;
    reserialise(n);
}

/* Output o of node n becomes the host's key alone, key path only (BIP 86). */
static void host_alone(gz_tree_node_t *n, size_t o)
{
    uint8_t internal[32], key[32];
    if (!CR.agg_tweak(CR.ctx, PARTS[0].factory_key, NULL, 0, NULL, internal, key)) abort();
    n->out_script[o][0] = 0x51;
    n->out_script[o][1] = 0x20;
    memcpy(n->out_script[o] + 2, key, 32);
    reserialise(n);
}

/* A design-2 tree: key path only below the root (E = 0 builds no timeout
 * leaf), every input's nSequence 1 (owner decision 3), relinked. */
static int build_design2(uint32_t n, gz_tree_t *t)
{
    uint16_t i;
    if (!build(n, 0, t)) return 0;
    for (i = 0; i < t->n_nodes; i++) set_sequence(&t->node[i], 1);
    relink(t);
    return 1;
}

static gz_tree_profile_t profile_d2(const gz_tree_t *t)
{
    gz_tree_profile_in_t in = input(t, 0);
    in.n_payouts = 1;
    in.design2_payouts = payouts;
    PAYOUTS_ANSWER = 1;
    return gz_tree_profile(&in);
}

/* ---- the two outcome tests the channel work must keep ------------------------------ */

/* An INTERIM tree: any nonzero balance is refused; one already held fails closed;
 * zero stays allowed (a Slice 1 factory still opens). */
static void interim_nonzero_balance_refused(void)
{
    uint32_t n;
    for (n = 3; n <= 16; n++) {
        gz_tree_profile_in_t in;
        gz_tree_profile_t p = GZ_PROFILE_DESIGN2;
        CHECK(build(n, E_T1, &TREE));
        in = input(&TREE, E_T1);
        CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
        /* the opening split, an HTLC added, a fee credit: any sum above zero */
        CHECK(gz_tree_zb_check(&in, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_INTERIM);
        CHECK(gz_tree_zb_check(&in, 0, 100000, NULL) == GZ_ZB_REFUSED);
        CHECK(gz_tree_zb_check(&in, 0, UINT64_MAX, NULL) == GZ_ZB_REFUSED);
        /* a balance already held (a builder change, a damaged record, a restore): fail closed,
         * whether the change would raise it, keep it or lower it */
        CHECK(gz_tree_zb_check(&in, 1, 0, NULL) == GZ_ZB_GATE_FAILED);
        CHECK(gz_tree_zb_check(&in, 100000, 100000, NULL) == GZ_ZB_GATE_FAILED);
        CHECK(gz_tree_zb_check(&in, 100000, 200000, NULL) == GZ_ZB_GATE_FAILED);
        CHECK(gz_tree_zb_check(&in, 0, 0, NULL) == GZ_ZB_OK);
        /* a verifier that would pass payouts does not turn INTERIM into design 2 */
        in.n_payouts = 0;
        in.design2_payouts = payouts;
        PAYOUTS_ANSWER = 1;
        CHECK(gz_tree_zb_check(&in, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_INTERIM);
        /* an INTERIM tree with a payout held (refused at signing in Slice 1): not INTERIM, not design 2 */
        in.n_payouts = 1;
        CHECK(gz_tree_zb_check(&in, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    }
}

/* A design-2 tree: this gate refuses no balance in it. */
static void design2_balance_not_refused(void)
{
    uint32_t n;
    for (n = 3; n <= 16; n++) {
        gz_tree_profile_in_t in;
        gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
        CHECK(build_design2(n, &TREE));
        in = input(&TREE, 0);
        in.n_payouts = (size_t)n + 1;
        in.design2_payouts = payouts;
        PAYOUTS_ANSWER = 1;
        PAYOUTS_CALLS = 0;
        CHECK(gz_tree_zb_check(&in, 0, 100000, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2 && PAYOUTS_CALLS == 1);
        CHECK(gz_tree_zb_check(&in, 100000, 250000, NULL) == GZ_ZB_OK);
        CHECK(gz_tree_zb_check(&in, 250000, 0, NULL) == GZ_ZB_OK);
        /* the payouts are part of design 2: without them, or failing, it is refused */
        PAYOUTS_ANSWER = 0;
        CHECK(gz_tree_zb_check(&in, 0, 100000, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
        PAYOUTS_ANSWER = 2;   /* only exactly 1 is a pass */
        CHECK(gz_tree_zb_check(&in, 0, 100000, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
        PAYOUTS_ANSWER = 1;
        in.n_payouts = 0;
        PAYOUTS_CALLS = 0;
        CHECK(gz_tree_zb_check(&in, 0, 100000, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN && PAYOUTS_CALLS == 0);
        in.n_payouts = 1;
        in.design2_payouts = NULL;
        CHECK(gz_tree_zb_check(&in, 0, 100000, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    }
}

/* ---- the decision ---------------------------------------------------------------- */

static void decision(void)
{
    static const gz_tree_profile_t P[] = {GZ_PROFILE_UNKNOWN, GZ_PROFILE_INTERIM, GZ_PROFILE_DESIGN2, (gz_tree_profile_t)3};
    size_t k;
    for (k = 0; k < sizeof P / sizeof P[0]; k++) {
        int d2 = P[k] == GZ_PROFILE_DESIGN2;
        CHECK(gz_tree_zb_decide(P[k], 0, 0) == GZ_ZB_OK);
        CHECK(gz_tree_zb_decide(P[k], 0, 1) == (d2 ? GZ_ZB_OK : GZ_ZB_REFUSED));
        CHECK(gz_tree_zb_decide(P[k], 1, 0) == (d2 ? GZ_ZB_OK : GZ_ZB_GATE_FAILED));
        CHECK(gz_tree_zb_decide(P[k], 1, 1) == (d2 ? GZ_ZB_OK : GZ_ZB_GATE_FAILED));
        CHECK(gz_tree_zb_decide(P[k], UINT64_MAX, 1) == (d2 ? GZ_ZB_OK : GZ_ZB_GATE_FAILED));
    }
    /* no input: UNKNOWN, refused */
    {
        gz_tree_profile_t p = GZ_PROFILE_DESIGN2;
        CHECK(gz_tree_zb_check(NULL, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
        CHECK(gz_tree_zb_check(NULL, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    }
}

/* ---- the derivation, one broken condition at a time ------------------------------- */

#define INTERIM_AFTER(stmt) do { CHECK(build(4, E_T1, &TREE)); { stmt; } \
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN); in = input(&TREE, E_T1); } while (0)

static void arguments(void)
{
    gz_tree_profile_in_t in;
    gz_tree_crypto_t nocr;
    CHECK(build(4, E_T1, &TREE));
    in = input(&TREE, E_T1);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
    in.t = NULL; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN); in.t = &TREE;
    in.participants = NULL; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN); in.participants = PARTS;
    in.funding_txid = NULL; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN); in.funding_txid = FUND_TXID;
    in.crypto = NULL; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    nocr = CR; nocr.agg_tweak = NULL; in.crypto = &nocr; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    in.crypto = &CR;
    in.n_participants = 4; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    in.n_participants = 6; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    in.n_participants = 5; CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
    /* a tree of one transaction (no input below the root): nothing to derive from */
    TREE.n_nodes = 1; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    TREE.n_nodes = GZ_TREE_MAX_NODES + 1; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    CHECK(build(4, E_T1, &TREE));
    TREE.n_members = 0; in.n_participants = 1; CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    TREE.n_members = GZ_TREE_MAX_MEMBERS + 1; in.n_participants = GZ_TREE_MAX_MEMBERS + 2;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    /* a crypto provider that fails: never a profile */
    CHECK(build(4, E_T1, &TREE));
    in = input(&TREE, E_T1);
}

static int fail_agg;
static int f_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n, const uint8_t *merkle,
                 uint8_t internal[32], uint8_t out[32])
{
    if (fail_agg) return 0;
    return CR.agg_tweak(ctx, first, rest, n, merkle, internal, out);
}

static void bytes_and_links(void)
{
    gz_tree_profile_in_t in;
    gz_tree_crypto_t fcr;
    uint8_t *a;
    CHECK(build(4, E_T1, &TREE));
    in = input(&TREE, E_T1);
    /* the bytes, not the struct's hints */
    INTERIM_AFTER(TREE.node[2].tx[TREE.node[2].tx_len - 5] ^= 1);                 /* bytes changed, txid kept */
    INTERIM_AFTER(TREE.node[2].txid[0] ^= 1);                                     /* txid not the bytes' hash */
    INTERIM_AFTER(TREE.node[0].tx_len = 3);                                       /* does not parse */
    INTERIM_AFTER(TREE.node[1].tx_len = GZ_TREE_MAX_TX + 1);
    INTERIM_AFTER((TREE.node[1].tx[0] = 2, relink(&TREE)));                       /* version 2, not TRUC */
    INTERIM_AFTER((TREE.node[1].tx[TREE.node[1].tx_len - 4] = 1, relink(&TREE))); /* lock time 1 */
    INTERIM_AFTER((TREE.node[1].tx[TREE.node[1].tx_len - 1] = 0x80, relink(&TREE)));
    /* the root: node 0, spending the funding outpoint */
    INTERIM_AFTER(in.funding_vout = 0);
    INTERIM_AFTER(in.funding_txid = TREE.node[1].txid);
    /* every other node: an output of an earlier node, found by its txid (the struct's parent is never read) */
    INTERIM_AFTER(orphan(&TREE, 3));                                              /* no such node (the root's output 1 would fit) */
    INTERIM_AFTER((swap_nodes(&TREE, 1, 2)));                                    /* a child before its parent */
    INTERIM_AFTER((memcpy(TREE.node[1].tx + 5, FUND_TXID, 32), TREE.node[1].tx[37] = 1, TREE.node[1].tx[38] = 0,
                   TREE.node[1].tx[39] = 0, TREE.node[1].tx[40] = 0, TREE.node[1].parent = -1, relink(&TREE)));   /* a second root */
    INTERIM_AFTER((TREE.node[1].tx[37] = 16, relink(&TREE)));                     /* past GZ_TREE_MAX_OUTPUTS */
    INTERIM_AFTER((TREE.node[1].tx[37] = 9, relink(&TREE)));                      /* past the parent's outputs */
    /* an output spent twice: node 2 and node 1 both spend the root's output 0 */
    INTERIM_AFTER((TREE.node[2].parent = 0, memcpy(TREE.node[2].tx + 5, TREE.node[1].tx + 5, 36), relink(&TREE)));
    /* ... and by a copy of a leaf transaction (same signers, same depth, same host leaf): only the second spend
     * is wrong */
    INTERIM_AFTER(spend_again(&TREE, TREE.leaf_state[0]));
    /* a node that spends the root directly, its outpoint naming no node: not taken as the root's */
    INTERIM_AFTER(orphan(&TREE, root_child(&TREE)));
    /* the spent output one byte longer than P2TR, its first 34 bytes unchanged */
    INTERIM_AFTER((longer_script(&TREE.node[0], 0), relink(&TREE)));
    /* signers out of range */
    INTERIM_AFTER(TREE.node[1].count = 0);
    INTERIM_AFTER(TREE.node[1].first = 4);
    INTERIM_AFTER((TREE.node[1].first = 2, TREE.node[1].count = 3));
    /* other signers than the bytes say */
    INTERIM_AFTER(TREE.node[1].first ^= 1);
    INTERIM_AFTER(TREE.node[1].count = (uint16_t)(TREE.node[1].count == 1 ? 2 : 1));
    /* other keys, other heights */
    INTERIM_AFTER(PARTS[0].factory_key[5] ^= 1);
    CHECK(build(4, E_T1, &TREE));
    INTERIM_AFTER(in.end_height = E_T1 + 1);
    INTERIM_AFTER(in.end_height = E_T1 - 1);
    /* the spending script itself: one byte of a child output's key */
    INTERIM_AFTER((out_script(&TREE.node[0], 0, NULL)[20] ^= 1, relink(&TREE)));
    /* a scriptSig */
    INTERIM_AFTER((insert_scriptsig(&TREE.node[1]), relink(&TREE)));
    /* two inputs */
    INTERIM_AFTER((add_input(&TREE.node[1]), relink(&TREE)));
    /* the P2TR form itself: the version byte, the push, the length (a 33-byte script whose next byte,
     * the next output's amount, is the key's last) */
    INTERIM_AFTER((out_script(&TREE.node[0], 0, NULL)[0] = 0x52, relink(&TREE)));
    INTERIM_AFTER((out_script(&TREE.node[0], 0, NULL)[1] = 0x21, relink(&TREE)));
    /* mixed the other way: the first input key path only, the rest INTERIM */
    CHECK(build(4, 0, &TREE2));
    INTERIM_AFTER((memcpy(out_script(&TREE.node[0], 0, NULL), TREE2.node[0].out_script[0], 34), relink(&TREE)));
    /* the crypto provider fails */
    fcr = CR; fcr.agg_tweak = f_agg; fail_agg = 1;
    INTERIM_AFTER(in.crypto = &fcr);
    fail_agg = 0;
    /* an amount changed: still the bytes (relinked), still INTERIM; the profile is about who can spend */
    CHECK(build(4, E_T1, &TREE));
    (void)out_script(&TREE.node[0], 0, &a);
    a[0] ^= 1;
    relink(&TREE);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
}

/* A design-2 tree broken one way at a time. */
#define D2_AFTER(stmt) do { CHECK(build_design2(4, &TREE)); CHECK(profile_d2(&TREE) == GZ_PROFILE_DESIGN2); { stmt; } \
    CHECK(profile_d2(&TREE) == GZ_PROFILE_UNKNOWN); } while (0)

static void design2_conditions(void)
{
    gz_tree_node_t *leaf;
    uint8_t *a;
    uint16_t i;
    /* nSequence 1 on every tree transaction (owner decision 3): one other is enough to refuse */
    for (i = 0; i < 6; i++) {
        CHECK(build_design2(4, &TREE));
        if (i >= TREE.n_nodes) break;
        set_sequence(&TREE.node[i], 0xfffffffeu);
        relink(&TREE);
        CHECK(profile_d2(&TREE) == GZ_PROFILE_UNKNOWN);
    }
    D2_AFTER((set_sequence(&TREE.node[TREE.n_nodes - 1], 0), relink(&TREE)));
    D2_AFTER((set_sequence(&TREE.node[0], 2), relink(&TREE)));
    /* an output no node spends: the anchor exactly 240 sat */
    D2_AFTER(((void)out_script(&TREE.node[0], TREE.node[0].n_out - 1u, &a), a[0] ^= 1, relink(&TREE)));
    /* the leaf transaction's outputs: channel, spare liquidity, anchor */
    CHECK(build_design2(4, &TREE));
    leaf = &TREE.node[TREE.leaf_state[0]];
    CHECK(leaf->count == 1 && leaf->n_out == 3);
    /* the channel output with a host-only path: refused */
    D2_AFTER((leaf = &TREE.node[TREE.leaf_state[1]], memcpy(out_script(leaf, 0, NULL), TREE.node[TREE.leaf_state[0]].out_script[0], 34),
              relink(&TREE)));                                             /* another leaf's key */
    D2_AFTER((leaf = &TREE.node[TREE.leaf_state[0]], memcpy(out_script(leaf, 0, NULL), leaf->out_script[1], 34), relink(&TREE)));   /* two spares */
    D2_AFTER((leaf = &TREE.node[TREE.leaf_state[0]], out_script(leaf, 1, NULL)[33] ^= 1, relink(&TREE)));       /* the spare's key */
    D2_AFTER((leaf = &TREE.node[TREE.leaf_state[0]], out_script(leaf, 2, NULL)[3] ^= 1, relink(&TREE)));        /* not P2A */
    /* the channel output one byte short, the byte after it (the spare's amount) equal to its key's last */
    D2_AFTER((leaf = &TREE.node[TREE.leaf_state[0]], leaf->out_amount[1] = (leaf->out_amount[1] & ~(uint64_t)0xff) | leaf->out_script[0][33],
              leaf->out_script_len[0] = 33, reserialise(leaf), relink(&TREE)));
    /* a script that starts as the anchor but is longer, at the anchor's amount: not an anchor */
    D2_AFTER((leaf = &TREE.node[TREE.leaf_state[0]], leaf->out_script[0][0] = 0x51, leaf->out_script[0][1] = 0x02,
              leaf->out_script[0][2] = 0x4e, leaf->out_script[0][3] = 0x73, leaf->out_amount[0] = 240, reserialise(leaf),
              relink(&TREE)));
    /* a node with no member among its signers: its input would be the host's key alone, key path only,
     * which is no shared output at all */
    D2_AFTER((host_alone(&TREE.node[0], 0), relink(&TREE), TREE.node[1].count = 0));
    /* the spare on its relative delay, with another delay than the terms' */
    CHECK(build_design2(4, &TREE));
    {
        gz_tree_profile_in_t in = input(&TREE, 0);
        in.n_payouts = 1; in.design2_payouts = payouts; PAYOUTS_ANSWER = 1;
        CHECK(gz_tree_profile(&in) == GZ_PROFILE_DESIGN2);
        in.lstock_csv = 0;                      /* 0: the import's default, 144 */
        CHECK(gz_tree_profile(&in) == GZ_PROFILE_DESIGN2);
        in.lstock_csv = 145;
        CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    }
    /* a spare-like output (the host alone after a relative delay) on a node of several members: refused;
     * the control puts the same kind of output, for its own signers, on a one-member node */
    D2_AFTER((spare_like(&TREE.node[0], TREE.node[0].n_out - 1), relink(&TREE)));
    CHECK(build_design2(4, &TREE));
    leaf = &TREE.node[TREE.leaf_state[2]];
    spare_like(leaf, 1);                       /* the same script the builder made: still design 2 */
    relink(&TREE);
    CHECK(profile_d2(&TREE) == GZ_PROFILE_DESIGN2);
    /* an INTERIM output on one input of an otherwise design-2 tree: mixed, refused */
    CHECK(build(4, E_T1, &TREE2));
    D2_AFTER((memcpy(out_script(&TREE.node[0], 0, NULL), TREE2.node[0].out_script[0], 34), relink(&TREE)));
    /* the links, on a design-2 tree: an output spent twice by a copy of a leaf transaction (its own outputs
     * all channel, spare and anchor), a direct child of the root that names no node, and the channel output
     * one byte longer than P2TR */
    D2_AFTER(spend_again(&TREE, TREE.leaf_state[0]));
    D2_AFTER(orphan(&TREE, root_child(&TREE)));
    D2_AFTER((longer_script(&TREE.node[TREE.leaf_state[0]], 0), relink(&TREE)));
}

/* The profile is derived from the bytes on every call: a tree rebuilt after
 * a restart (the signing engine's replay) and a tree holding only what the
 * signing items hold give the same answer; no stored hint changes it. */
static void restart_and_hints(void)
{
    gz_tree_profile_in_t in;
    uint16_t i;
    CHECK(build(5, E_T1, &TREE));
    CHECK(build(5, E_T1, &TREE2));
    in = input(&TREE2, E_T1);
    CHECK(memcmp(&TREE, &TREE2, sizeof TREE) == 0 && gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
    /* every field the derivation does not read, wiped or set to the design-2 look */
    for (i = 0; i < TREE2.n_nodes; i++) {
        gz_tree_node_t *n = &TREE2.node[i];
        n->kind = 0;
        n->cltv = 0;
        n->has_merkle = 0;
        memset(n->merkle, 0, 32);
        memset(n->tweak, 0, 32);
        memset(n->spent_script, 0, 34);
        n->nsequence = 1;
        n->n_out = 0;
        memset(n->out_kind, 0, sizeof n->out_kind);
        memset(n->out_script, 0, sizeof n->out_script);
    }
    memset(TREE2.leaf_state, 0, sizeof TREE2.leaf_state);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
    CHECK(gz_tree_zb_check(&in, 0, 1, NULL) == GZ_ZB_REFUSED);
    /* and a design-2 tree's struct dressed as INTERIM is still design 2 */
    CHECK(build_design2(5, &TREE2));
    for (i = 0; i < TREE2.n_nodes; i++) {
        TREE2.node[i].cltv = 12345;
        TREE2.node[i].has_merkle = 1;
        TREE2.node[i].nsequence = 0xfffffffeu;
    }
    CHECK(profile_d2(&TREE2) == GZ_PROFILE_DESIGN2);
}

/* ---- the bounds: a tree one node longer than the array, a node of 17 outputs, a signer run past the keys ---- */

/* A tree and one node right after its array: node[GZ_TREE_MAX_NODES], were it
 * read, would be `past`. */
typedef struct {
    gz_tree_t t;
    gz_tree_node_t past;
} big_tree_t;
_Static_assert(sizeof(gz_tree_t) == offsetof(gz_tree_t, node) + GZ_TREE_MAX_NODES * sizeof(gz_tree_node_t),
               "node[] ends gz_tree_t");
_Static_assert(offsetof(big_tree_t, past) == sizeof(gz_tree_t), "past follows the array");
static big_tree_t BIG;

/* A one-member chain link: spends output `vout` of `prev`, signed by the host
 * and member 1, its one output the INTERIM kickoff output a child at depth
 * child_depth spends (the host-only leaf at E - 5 (2j - 1)). */
static void chain_node(gz_tree_node_t *n, const uint8_t prev[32], uint32_t vout, uint32_t child_depth, uint32_t E)
{
    uint8_t leaf[32], internal[32], key[32];
    size_t i = 0;
    int k;
    memset(n, 0, sizeof *n);
    n->first = 0;
    n->count = 1;
    tr_timelock_leaf(E - 5u * (2u * child_depth - 1u), 0xb1, PARTS[0].factory_key, leaf);
    if (!CR.agg_tweak(CR.ctx, PARTS[0].factory_key, (const uint8_t(*)[33])PARTS[1].factory_key, 1, leaf, internal, key))
        abort();
    n->tx[i++] = 3; n->tx[i++] = 0; n->tx[i++] = 0; n->tx[i++] = 0;
    n->tx[i++] = 1;
    memcpy(n->tx + i, prev, 32); i += 32;
    for (k = 0; k < 4; k++) n->tx[i++] = (uint8_t)(vout >> (8 * k));
    n->tx[i++] = 0;
    n->tx[i++] = 0xfe; n->tx[i++] = 0xff; n->tx[i++] = 0xff; n->tx[i++] = 0xff;
    n->tx[i++] = 1;
    for (k = 0; k < 8; k++) n->tx[i++] = (uint8_t)((uint64_t)100000u >> (8 * k));
    n->tx[i++] = 34;
    n->tx[i++] = 0x51; n->tx[i++] = 0x20;
    memcpy(n->tx + i, key, 32); i += 32;
    memset(n->tx + i, 0, 4); i += 4;
    n->tx_len = (uint16_t)i;
    gz_tx_txid(n->tx, n->tx_len, n->txid);
}

/* Node n given outputs up to `total`, each 0 sat with an empty script, before
 * its lock time (one input, empty scriptSig: the count is byte 46). */
static void more_outputs(gz_tree_node_t *n, uint8_t total)
{
    size_t at = (size_t)n->tx_len - 4u, add = (size_t)(total - n->tx[46]) * 9u;
    memmove(n->tx + at + add, n->tx + at, 4);
    memset(n->tx + at, 0, add);
    n->tx[46] = total;
    n->tx_len = (uint16_t)(n->tx_len + add);
    gz_tx_txid(n->tx, n->tx_len, n->txid);
}

static void bounds(void)
{
    const uint32_t E = 100000u;
    gz_tree_profile_in_t in;
    uint32_t k;
    /* a chain of GZ_TREE_MAX_NODES + 1 valid INTERIM links: the whole array is INTERIM, and the tree one node
     * longer is UNKNOWN (were the length not checked, the loop, bounded by the array, would stop after the
     * array's INTERIM links and answer INTERIM; and the node right after the array is valid too) */
    CHECK(build(4, E_T1, &TREE));            /* the keys */
    memset(&BIG, 0, sizeof BIG);
    BIG.t.n_members = 1;
    for (k = 0; k <= GZ_TREE_MAX_NODES; k++) {
        gz_tree_node_t *x = k < GZ_TREE_MAX_NODES ? &BIG.t.node[k] : &BIG.past;
        chain_node(x, k == 0 ? FUND_TXID : BIG.t.node[k - 1].txid, k == 0 ? 1u : 0u, k + 1u, E);
    }
    in = input(&BIG.t, E);
    BIG.t.n_nodes = GZ_TREE_MAX_NODES;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
    BIG.t.n_nodes = GZ_TREE_MAX_NODES + 1;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    CHECK(gz_tree_zb_check(&in, 0, 1, NULL) == GZ_ZB_REFUSED);
    /* a leaf transaction of 16 outputs (its extra ones unspent, which INTERIM does not read): still INTERIM;
     * of 17, past what the spent mask holds: UNKNOWN */
    CHECK(build(4, E_T1, &TREE));
    in = input(&TREE, E_T1);
    more_outputs(&TREE.node[TREE.leaf_state[0]], GZ_TREE_MAX_OUTPUTS);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_INTERIM);
    more_outputs(&TREE.node[TREE.leaf_state[0]], GZ_TREE_MAX_OUTPUTS + 1);
    CHECK(TREE.node[TREE.leaf_state[0]].tx_len <= GZ_TREE_MAX_TX);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    /* a signer run starting past the members: inside the key array (5) and just past it (256, which an
     * ASan build reports if it is ever read) */
    CHECK(build(4, E_T1, &TREE));
    in = input(&TREE, E_T1);
    TREE.node[1].first = 5;
    TREE.node[1].count = 1;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    TREE.node[1].first = GZ_TREE_MAX_MEMBERS;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
}

/* P4: the gate on a solo tree (safety-rule.md 3a) */
#include "solo_gate.h"

int main(void)
{
    gz_tree_secp_crypto(test_ctx(), &CR);
    RUN_COUNTED(interim_nonzero_balance_refused);
    RUN_COUNTED(design2_balance_not_refused);
    decision();
    arguments();
    bytes_and_links();
    design2_conditions();
    restart_and_hints();
    bounds();
    RUN_COUNTED(solo_gate_every_depth);
    RUN_COUNTED(solo_gate_foreign_signatures);
    RUN_COUNTED(solo_gate_held_set);
    RUN_COUNTED(solo_gate_restart);
    RUN_COUNTED(solo_gate_path_alone);
    RUN_COUNTED(solo_gate_decision);
    return check_done();
}

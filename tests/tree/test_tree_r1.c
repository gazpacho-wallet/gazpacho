/* Spare rule 1, the minimum spare (spec/terms.md 4.2a; balance gate B0-3).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. OD-16 decided (b) by the owner on 2026-12-13; the
 * build approved on 2026-12-17.
 *
 *   T8 / test 21  T1 at 4 members, R = 100: funding 407,019 (rule 0:
 *                 804,835); root outputs 203,381 each; depth-1 outputs
 *                 101,562; each leaf kickoff 101,562 in, 101,309 out; each
 *                 leaf transaction 100,253 to the channel, 799 to the spare,
 *                 fee 17, anchor 240; the distribution 101,689 to member 1
 *                 and 101,688 to each other (fee 26); the root outputs'
 *                 payouts 101,562 to each of two members; the depth-1
 *                 outputs' 101,309; the kickoff payouts 101,056; every
 *                 channel payout 100,000 and spare payout 546; 19 payouts.
 *   test 24       T1 at 3 members: 305,200; every channel 100,253 (rule 0:
 *                 member 1's 200,889); every spare 799; root outputs
 *                 101,562 and 203,381.
 *   test 25       The import itself in capacity mode (#495):
 *                 factory_capacity_funding_amount gives 305,200, 407,019,
 *                 508,333, 813,790 and 1,628,342 at 3, 4, 5, 8 and 16
 *                 members at 100 sat/kvB, equal to R1(root) at 100, 1,000
 *                 and 10,000; its tree equals Gazpacho's byte for byte after
 *                 the design-2 patches, and its distribution transaction
 *                 equals the rules' (bytes and sighash).
 *   test 22       Moved satoshis: a leaf at 100,252 / 800 or 100,254 / 798,
 *                 root outputs 203,382 / 203,380, funding 407,020 with the
 *                 excess on the last child: refused by step 4 on the bytes
 *                 even when both builders were changed in step, and refused
 *                 by both builders where they are given that funding.
 *   test 28       A design-2 proposal saved without record 52 rebuilds under
 *                 rule 0 to exactly its saved txids (804,835; spares
 *                 100,253; spare payouts 100,000), and its rule is never
 *                 read from the software; INTERIM with record 52, or record
 *                 52 = 2, is refused on a rebuild.
 *   test 32       The bounds: c above 2,100,000,000,000,000, or R1(root)
 *                 above it, refused.
 *   step 5        A missing spare payout: reason 1; a wrong amount: reason 9.
 *
 * THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "tree_test.h"
#include "gazpacho/tree_import.h"

#define FUND_LABEL "gazpacho test funding"
#define END 290400u

static gz_tree_crypto_t CR;
static uint8_t HOST[33];
static uint8_t MEMBERS[GZ_TREE_MAX_MEMBERS][33];
static gz_tree_t TREE, T0;
static gz_tree_import_t IMPORT;
static gz_payouts_t PAY;
static uint8_t SCRIPTS[GZ_TREE_MAX_MEMBERS][34];
static uint8_t TXA[GZ_PAYOUT_TX_MAX], TXB[GZ_PAYOUT_TX_MAX];

static void keys(uint32_t n)
{
    char label[64];
    test_pub("host", HOST);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t pub[33];
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEMBERS[i]);
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
    }
}

/* T1's build inputs for n members at `rate` under `rule`, the funding the
 * rule's (gz_tree_params_rule). */
static void inputs(uint32_t n, uint64_t rate, uint8_t rule, gz_tree_params_t *p, gz_tree_build_in_t *in)
{
    gz_terms_outer_t t;
    uint8_t internal[32], out_key[32];
    t1_terms(&t);
    t.tree_feerate = rate;
    keys(n);
    if (gz_tree_params_rule(&t, n, GZ_TREE_PROFILE_D2, rule, p) != GZ_TREE_P_OK) abort();
    memset(in, 0, sizeof *in);
    in->profile = GZ_TREE_PROFILE_D2;
    in->spare_rule = rule;
    in->capacity = p->capacity;
    in->levels = p->levels;
    in->n_levels = p->n_levels;
    in->fixed_levels = p->D;
    in->n_members = n;
    in->host_key = HOST;
    in->member_keys = (const uint8_t(*)[33])MEMBERS;
    in->end_height = END;
    in->tree_feerate = rate;
    in->lstock_csv = 144;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), in->funding_txid);
    in->funding_vout = 0;
    in->funding_amount = p->funding_amount;
    if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEMBERS, n, NULL, internal, out_key)) abort();
    in->funding_script[0] = 0x51; in->funding_script[1] = 0x20;
    memcpy(in->funding_script + 2, out_key, 32);
}

static const gz_payout_t *payout_on(uint8_t kind, int node, uint32_t vout)
{
    for (uint32_t k = 0; k < PAY.n; k++)
        if (PAY.p[k].kind == kind && PAY.p[k].node == node && (node < 0 || PAY.p[k].vout == vout)) return &PAY.p[k];
    return NULL;
}

/* Output j's amount, as the node's bytes carry it. */
static uint64_t byte_amount(const gz_tree_node_t *n, size_t j)
{
    gz_tx_info_t info;
    uint64_t a = 0;
    const uint8_t *sc;
    size_t sl;
    if (!gz_tx_parse(n->tx, n->tx_len, &info) || !gz_tx_output(n->tx, n->tx_len, &info, j, &a, &sc, &sl)) return 0;
    return a;
}

/* A host that moves satoshis: output j of node i set to `amount` in the
 * struct and in the bytes (the amount is the first 8 bytes of the output). */
static void set_out(gz_tree_t *t, int i, size_t j, uint64_t amount)
{
    gz_tree_node_t *n = &t->node[i];
    gz_tx_info_t info;
    size_t at;
    if (!gz_tx_parse(n->tx, n->tx_len, &info)) abort();
    at = info.out_at;
    for (size_t k = 0; k < j; k++) at += 8 + 1 + n->tx[at + 8];
    for (int b = 0; b < 8; b++) n->tx[at + b] = (uint8_t)(amount >> (8 * b));
    n->out_amount[j] = amount;
}

/* T8 at 4 members, test 21's unit half. */
static void t8_four(void)
{
    gz_tree_params_t p, p0;
    gz_tree_build_in_t in;
    uint32_t m, n_tree = 0, n_kick = 0, n_chan = 0, n_spare = 0;
    int32_t at = 99;
    CHECK(gz_tree_spare_min(100) == 799 && gz_tree_spare_min(1000) == 911 && gz_tree_spare_min(10000) == 2036);
    inputs(4, 100, GZ_TREE_SPARE_RULE_1, &p, &in);
    CHECK(p.spare_rule == 1 && p.capacity == 100253 && p.funding_amount == 407019);
    /* rule 0 for comparison: 804,835 (terms.md 4.2 with the reserve); the host locks 397,816 less */
    {
        gz_terms_outer_t t;
        t1_terms(&t);
        CHECK(gz_tree_params_profile(&t, 4, GZ_TREE_PROFILE_D2, &p0) == GZ_TREE_P_OK && p0.funding_amount == 804835);
        CHECK(p0.spare_rule == 0 && p0.funding_amount - p.funding_amount == 397816);
    }
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(TREE.n_nodes == 11);
    /* the root: 407,019 in, 203,381 and 203,381 out, fee 17, anchor 240 */
    CHECK(TREE.node[0].spent_amount == 407019 && byte_amount(&TREE.node[0], 0) == 203381
          && byte_amount(&TREE.node[0], 1) == 203381 && byte_amount(&TREE.node[0], 2) == 240);
    for (m = 0; m < 4; m++) {
        const gz_tree_node_t *s = &TREE.node[TREE.leaf_state[m]], *k = &TREE.node[s->parent], *d1 = &TREE.node[k->parent];
        CHECK(d1->kind == GZ_NODE_FIXED && d1->spent_amount == 203381);
        CHECK(byte_amount(d1, k->parent_vout) == 101562);
        CHECK(k->kind == GZ_NODE_LEAF_KICKOFF && k->spent_amount == 101562 && byte_amount(k, 0) == 101309);
        /* the leaf transaction: channel 100,253, spare 799, fee 17, anchor 240 */
        CHECK(s->spent_amount == 101309 && byte_amount(s, 0) == 100253 && byte_amount(s, 1) == 799
              && byte_amount(s, 2) == 240 && s->spent_amount - 100253 - 799 - 240 == 17);
    }
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_OK && at == -1);
    /* the payouts */
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(PAY.n == 19);                            /* 15 as under rule 0, + 4 kickoff payouts (B0-1) */
    CHECK(gz_payout_amount(&PAY, &PAY.p[0], 0) == 101689 && PAY.p[0].fee == 26 && PAY.p[0].anchor == 240);
    for (m = 1; m < 4; m++) CHECK(gz_payout_amount(&PAY, &PAY.p[0], m) == 101688);
    for (uint32_t k = 1; k < PAY.n; k++) {
        const gz_payout_t *q = &PAY.p[k];
        const gz_tree_node_t *nd = &TREE.node[q->node];
        if (q->kind == GZ_PAYOUT_TREE && nd->kind == GZ_NODE_FIXED && q->node == 0) {
            CHECK(q->count == 2 && gz_payout_amount(&PAY, q, q->first) == 101562
                  && gz_payout_amount(&PAY, q, q->first + 1) == 101562 && q->fee == 17);
            n_tree++;
        } else if (q->kind == GZ_PAYOUT_TREE && nd->kind == GZ_NODE_FIXED) {
            CHECK(q->count == 1 && gz_payout_amount(&PAY, q, q->first) == 101309 && q->fee == 13);
            n_tree++;
        } else if (q->kind == GZ_PAYOUT_TREE) {      /* the kickoff payout: 101,309 - 13 - 240 */
            CHECK(nd->kind == GZ_NODE_LEAF_KICKOFF && q->count == 1 && gz_payout_amount(&PAY, q, q->first) == 101056);
            n_kick++;
        } else if (q->kind == GZ_PAYOUT_CHANNEL) {
            CHECK(gz_payout_amount(&PAY, q, q->first) == 100000 && q->fee == 13);
            n_chan++;
        } else if (q->kind == GZ_PAYOUT_SPARE) {     /* 799 - 13 - 240 */
            CHECK(gz_payout_amount(&PAY, q, q->first) == 546 && q->fee == 13);
            n_spare++;
        } else {
            CHECK(0);
        }
    }
    CHECK(n_tree == 6 && n_kick == 4 && n_chan == 4 && n_spare == 4);
    CHECK(gz_tree_r1_spare_payouts(&TREE, &PAY, 100, &at) == GZ_CHK_OK);
    /* B0-2's count: 11 transactions and 19 payouts, 30 items (test 29) */
    CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 30);
}

/* Test 24: the unbalanced count. */
static void t8_three(void)
{
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    int32_t at;
    inputs(3, 100, GZ_TREE_SPARE_RULE_1, &p, &in);
    CHECK(p.funding_amount == 305200);
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(byte_amount(&TREE.node[0], 0) == 101562 && byte_amount(&TREE.node[0], 1) == 203381);
    for (uint32_t m = 0; m < 3; m++) {
        const gz_tree_node_t *s = &TREE.node[TREE.leaf_state[m]];
        CHECK(byte_amount(s, 0) == 100253 && byte_amount(s, 1) == 799);
    }
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 305200, &at) == GZ_CHK_OK);
    /* Rule 0 at 3 members, for comparison: member 1's channel 200,889 (open point 6). */
    {
        gz_tree_params_t p0;
        gz_tree_build_in_t i0;
        inputs(3, 100, GZ_TREE_SPARE_RULE_0, &p0, &i0);
        CHECK(p0.funding_amount == 804835 && gz_tree_build(&i0, &CR, &T0) == GZ_TREE_B_OK);
        CHECK(T0.node[T0.leaf_state[0]].out_amount[0] == 200889 && T0.node[T0.leaf_state[1]].out_amount[0] == 100253);
        /* rule 1's check refuses it on its bytes */
        CHECK(gz_tree_r1_amounts(&T0, 100253, 100, 804835, &at) == GZ_CHK_C8_RULE1_AMOUNT);
    }
}

/* Test 25: the import agrees, called itself. */
static void import_agrees(void)
{
    static const uint32_t NS[5] = {3, 4, 5, 8, 16};
    static const uint64_t AT100[5] = {305200, 407019, 508333, 813790, 1628342};
    static const uint64_t RATES[3] = {100, 1000, 10000};
    for (int r = 0; r < 3; r++)
        for (int i = 0; i < 5; i++) {
            gz_tree_params_t p;
            gz_tree_build_in_t in;
            uint64_t want = 0;
            int32_t at = 99;
            size_t la = 0, lb = 0;
            uint8_t txid[32], sha[32], shb[32];
            inputs(NS[i], RATES[r], GZ_TREE_SPARE_RULE_1, &p, &in);
            CHECK(gz_tree_import_capacity_funding(test_ctx(), &in, &want) == GZ_TREE_I_OK);
            CHECK(want == p.funding_amount);
            if (r == 0) CHECK(want == AT100[i]);
            CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
            CHECK(gz_tree_r1_amounts(&TREE, p.capacity, RATES[r], want, &at) == GZ_CHK_OK);
            CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_OK);
            CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_OK && at == -1);
            for (uint32_t k = 0; k < TREE.n_nodes; k++)
                CHECK(IMPORT.node[k].tx_len == TREE.node[k].tx_len
                      && memcmp(IMPORT.node[k].tx, TREE.node[k].tx, TREE.node[k].tx_len) == 0
                      && memcmp(IMPORT.node[k].txid, TREE.node[k].txid, 32) == 0);
            /* the distribution: the import's capacity branch is the rules' split */
            CHECK(gz_tree_payouts(&TREE, END, RATES[r], &PAY) == GZ_PAYOUT_OK);
            CHECK(gz_tree_r1_spare_payouts(&TREE, &PAY, RATES[r], &at) == GZ_CHK_OK);
            CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXA, sizeof TXA, &la, txid, sha)
                  == GZ_PAYOUT_OK);
            CHECK(gz_tree_import_distribution(test_ctx(), &in, (const uint8_t(*)[34])SCRIPTS, END, TXB, sizeof TXB,
                                              &lb, shb) == GZ_TREE_I_OK);
            CHECK(la == lb && memcmp(TXA, TXB, la) == 0 && memcmp(sha, shb, 32) == 0);
            /* the import refuses any other funding in capacity mode, as the rules do */
            in.funding_amount = want + 1;
            CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_REFUSED);
            CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_RULE1_FUNDING);
            in.funding_amount = want - 1;
            CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_REFUSED);
            CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_RULE1_FUNDING);
        }
    /* Rule 1 outside design 2 is refused by both builders. */
    {
        gz_tree_params_t p;
        gz_tree_build_in_t in;
        inputs(4, 100, GZ_TREE_SPARE_RULE_1, &p, &in);
        in.profile = GZ_TREE_PROFILE_INTERIM;
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_ARGUMENT);
        CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_ARGUMENT);
        uint64_t got = 1;
        CHECK(gz_tree_import_capacity_funding(test_ctx(), &in, &got) == GZ_TREE_I_ARGUMENT && got == 0);
        in.profile = GZ_TREE_PROFILE_D2;
        in.spare_rule = 2;
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_ARGUMENT);
        CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_ARGUMENT);
        /* capacity mode is rule 1's: asked under rule 0 it gives no amount */
        in.spare_rule = GZ_TREE_SPARE_RULE_0;
        got = 1;
        CHECK(gz_tree_import_capacity_funding(test_ctx(), &in, &got) == GZ_TREE_I_ARGUMENT && got == 0);
    }
}

/* Test 22: moved satoshis, caught on the bytes by step 4. */
static void moved_satoshis(void)
{
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    int32_t at;
    int s0;
    inputs(4, 100, GZ_TREE_SPARE_RULE_1, &p, &in);
    CHECK(gz_tree_build(&in, &CR, &T0) == GZ_TREE_B_OK);
    s0 = T0.leaf_state[0];
    /* one leaf: channel 100,252, spare 800 */
    TREE = T0; set_out(&TREE, s0, 0, 100252); set_out(&TREE, s0, 1, 800);
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == s0);
    CHECK(gz_tree_reason(GZ_CHK_C8_RULE1_AMOUNT) == GZ_REASON_CONDITIONS);
    /* channel 100,254, spare 798 */
    TREE = T0; set_out(&TREE, s0, 0, 100254); set_out(&TREE, s0, 1, 798);
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == s0);
    /* one root output 203,382, the other 203,380 (the children's inputs moved with them) */
    TREE = T0; set_out(&TREE, 0, 0, 203382); set_out(&TREE, 0, 1, 203380);
    TREE.node[1].spent_amount = 203382;
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT);
    /* funding 407,020, the excess on the last child */
    TREE = T0; TREE.node[0].spent_amount = 407020; set_out(&TREE, 0, 1, 203382);
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407020, &at) == GZ_CHK_C8_RULE1_AMOUNT);
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT);
    /* the builders refuse that funding */
    in.funding_amount = 407020;
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_RULE1_FUNDING);
    CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_REFUSED);
    /* the honest tree, as built: passes; its root input against another funding: refused */
    CHECK(gz_tree_r1_amounts(&T0, 100253, 100, 407019, &at) == GZ_CHK_OK);
    CHECK(gz_tree_r1_amounts(&T0, 100253, 100, 407018, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == 0);
    /* a builder's struct that disagrees with its bytes: the bytes are what is checked */
    TREE = T0; TREE.node[s0].out_amount[1] = 800;
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_OK);
    /* Test 29 (a): the host's builder and both rebuilds changed in step, so
     * that every input and output above the leaf is consistent and the
     * funding is the tree's own need (407,020): one spare 800 with the
     * channel exact. Only the exact-spare row of step 4 can catch it. The
     * same with the channel 100,254 and the spare exact: only the
     * exact-channel row can; and with the anchor 241: only the anchor's. */
    for (size_t which = 0; which < 3; which++) {
        static const size_t vout[3] = {1, 0, 2};
        static const uint64_t moved[3] = {800, 100254, 241};
        int k = T0.node[s0].parent, d1 = T0.node[k].parent;
        TREE = T0;
        set_out(&TREE, s0, vout[which], moved[which]);
        TREE.node[s0].spent_amount = 101310;
        set_out(&TREE, k, 0, 101310);
        TREE.node[k].spent_amount = 101563;
        set_out(&TREE, d1, T0.node[k].parent_vout, 101563);
        TREE.node[d1].spent_amount = 203382;
        set_out(&TREE, 0, T0.node[d1].parent_vout, 203382);
        TREE.node[0].spent_amount = 407020;
        CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407020, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == s0);
    }
    /* the leaf's fee moved into its anchor (241), its input unchanged: refused at the leaf */
    TREE = T0; set_out(&TREE, s0, 2, 241);
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == s0);
    /* one root output 203,382 and the other 203,380, every child as built: each child needs 203,381, so the
     * root's own bytes are refused (at the root) */
    TREE = T0; set_out(&TREE, 0, 0, 203382); set_out(&TREE, 0, 1, 203380);
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == 0);
    /* a leaf's input amount (what its signature commits to) one above its parent's output: refused */
    TREE = T0; TREE.node[s0].spent_amount += 1;
    CHECK(gz_tree_r1_amounts(&TREE, 100253, 100, 407019, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == s0);
}

/* Step 5: every leaf's spare payout. */
static void spare_payouts(void)
{
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    int32_t at;
    uint32_t k, removed = 0;
    inputs(4, 100, GZ_TREE_SPARE_RULE_1, &p, &in);
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK && gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    /* member 3's spare payout taken out: reason 1 */
    for (k = 0; k < PAY.n; k++)
        if (PAY.p[k].kind == GZ_PAYOUT_SPARE && PAY.p[k].first == 2) {
            PAY.p[k].kind = GZ_PAYOUT_CHANNEL;     /* no longer a spare payout */
            removed = 1;
        }
    CHECK(removed == 1);
    CHECK(gz_tree_r1_spare_payouts(&TREE, &PAY, 100, &at) == GZ_CHK_C2_SPARE_PAYOUT && at == 2);
    CHECK(gz_tree_reason(GZ_CHK_C2_SPARE_PAYOUT) == GZ_REASON_UNSAFE);
    /* a spare payout paying 545: reason 9 */
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    {
        const gz_payout_t *q = payout_on(GZ_PAYOUT_SPARE, TREE.leaf_state[1], 1);
        CHECK(q != NULL);
        if (q) {
            ((gz_payout_t *)q)->share -= 1;
            ((gz_payout_t *)q)->fee += 1;
        }
    }
    CHECK(gz_tree_r1_spare_payouts(&TREE, &PAY, 100, &at) == GZ_CHK_C8_RULE1_AMOUNT && at == 1);
    /* two spare payouts on member 4's spare: refused, even both at 546 */
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    {
        const gz_payout_t *q = payout_on(GZ_PAYOUT_SPARE, TREE.leaf_state[3], 1);
        CHECK(q != NULL && PAY.n < sizeof PAY.p / sizeof PAY.p[0]);
        if (q && PAY.n < sizeof PAY.p / sizeof PAY.p[0]) PAY.p[PAY.n++] = *q;
    }
    CHECK(gz_tree_r1_spare_payouts(&TREE, &PAY, 100, &at) == GZ_CHK_C2_PAYOUT_DIFFERS && at == 3);
}

/* Test 28: saved design-2 factories keep rule 0; the rule comes from the saved proposal. */
static void old_factories(void)
{
    gz_tree_params_t p0, pr;
    gz_tree_build_in_t i0, ir;
    gz_tree_proposal_t prop;
    gz_terms_outer_t t;
    uint8_t rule = 9;
    inputs(4, 100, GZ_TREE_SPARE_RULE_0, &p0, &i0);
    CHECK(p0.funding_amount == 804835 && gz_tree_build(&i0, &CR, &T0) == GZ_TREE_B_OK);
    /* a saved design-2 proposal without record 52: rule 0 */
    memset(&prop, 0, sizeof prop);
    CHECK(gz_tree_proposal_rule(&prop, GZ_TREE_PROFILE_D2, &rule) == 1 && rule == GZ_TREE_SPARE_RULE_0);
    t1_terms(&t);
    CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, rule, &pr) == GZ_TREE_P_OK && pr.funding_amount == 804835);
    ir = i0;
    ir.spare_rule = pr.spare_rule;
    ir.capacity = pr.capacity;
    CHECK(gz_tree_build(&ir, &CR, &TREE) == GZ_TREE_B_OK && TREE.n_nodes == T0.n_nodes);
    for (uint32_t k = 0; k < TREE.n_nodes; k++) CHECK(memcmp(TREE.node[k].txid, T0.node[k].txid, 32) == 0);
    for (uint32_t m = 0; m < 4; m++) CHECK(TREE.node[TREE.leaf_state[m]].out_amount[1] == 100253);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    for (uint32_t k = 0; k < PAY.n; k++)
        if (PAY.p[k].kind == GZ_PAYOUT_SPARE || PAY.p[k].kind == GZ_PAYOUT_CHANNEL)
            CHECK(gz_payout_amount(&PAY, &PAY.p[k], PAY.p[k].first) == 100000);
    /* rebuilt under rule 1 instead (record 52 ignored on load, mutant (c)): another tree, refused */
    ir.spare_rule = GZ_TREE_SPARE_RULE_1;
    ir.capacity = 100253;
    CHECK(gz_tree_build(&ir, &CR, &TREE) == GZ_TREE_B_RULE1_FUNDING);
    /* record 52 = 1 read back as rule 1; = 0 as rule 0; = 2 refused; INTERIM with it refused */
    prop.has_spare_rule = 1; prop.spare_rule = 1;
    CHECK(gz_tree_proposal_rule(&prop, GZ_TREE_PROFILE_D2, &rule) == 1 && rule == GZ_TREE_SPARE_RULE_1);
    prop.spare_rule = 0;
    CHECK(gz_tree_proposal_rule(&prop, GZ_TREE_PROFILE_D2, &rule) == 1 && rule == GZ_TREE_SPARE_RULE_0);
    prop.spare_rule = 2;
    CHECK(gz_tree_proposal_rule(&prop, GZ_TREE_PROFILE_D2, &rule) == 0);
    prop.spare_rule = 1;
    CHECK(gz_tree_proposal_rule(&prop, GZ_TREE_PROFILE_INTERIM, &rule) == 0);
    prop.has_spare_rule = 0;
    CHECK(gz_tree_proposal_rule(&prop, GZ_TREE_PROFILE_INTERIM, &rule) == 1 && rule == GZ_TREE_SPARE_RULE_0);
    /* the params refuse rule 1 outside design 2, and an unknown rule */
    CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_INTERIM, 1, &pr) == GZ_TREE_P_RULE);
    CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, 2, &pr) == GZ_TREE_P_RULE);
}

/* Test 32's bounds (4.2a "Bounds"). */
static void bounds(void)
{
    gz_terms_outer_t t;
    gz_tree_params_t p;
    uint64_t r1;
    t1_terms(&t);
    /* c = channel_sat + 253 exactly at the bound: accepted alone, but R1(root) at 4 members is above it */
    t.channel_sat = GZ_TREE_CAPACITY_MAX - 253;
    CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, 1, &p) == GZ_TREE_P_OVERFLOW);
    t.channel_sat = GZ_TREE_CAPACITY_MAX - 252;                 /* c one above */
    CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, 1, &p) == GZ_TREE_P_OVERFLOW);
    /* the largest c whose R1(root) at 4 members fits */
    t.channel_sat = 100000;
    CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, 1, &p) == GZ_TREE_P_OK);
    {
        uint64_t over = p.funding_amount - 4 * 100253;            /* everything but the capacities */
        uint64_t cmax = (GZ_TREE_CAPACITY_MAX - over) / 4;
        CHECK(gz_tree_requirement_r1(p.levels, p.n_levels, 4, cmax, 799, 100, &r1) && r1 <= GZ_TREE_CAPACITY_MAX);
        CHECK(!gz_tree_requirement_r1(p.levels, p.n_levels, 4, cmax + 1, 799, 100, &r1));
        t.channel_sat = cmax - 253;
        CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, 1, &p) == GZ_TREE_P_OK && p.funding_amount == r1);
        t.channel_sat = cmax - 252;
        CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, 1, &p) == GZ_TREE_P_OVERFLOW);
    }
    /* the import's own refusal of a capacity above its bound */
    {
        gz_tree_params_t q;
        gz_tree_build_in_t in;
        uint64_t got;
        inputs(4, 100, GZ_TREE_SPARE_RULE_1, &q, &in);
        in.capacity = GZ_TREE_CAPACITY_MAX + 1;
        CHECK(gz_tree_import_capacity_funding(test_ctx(), &in, &got) == GZ_TREE_I_REFUSED && got == 0);
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_ARGUMENT);
        in.capacity = 545;
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_ARGUMENT);
    }
}

int main(void)
{
    gz_tree_secp_crypto(test_ctx(), &CR);
    t8_four();
    t8_three();
    import_agrees();
    moved_satoshis();
    spare_payouts();
    old_factories();
    bounds();
    return check_done();
}

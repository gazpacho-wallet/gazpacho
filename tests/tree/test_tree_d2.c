/* Design 2 trees (docs/design-2026-12/DESIGN-2-BUILD.md, pieces B1 to B4).
 *
 * B1, the import at end height 0 (2.3, SR-8, D2B-2): for every T1 shape from
 * 3 to 16 members, every output of every tree transaction the imported
 * builder makes under the D2 profile is read from its bytes and compared with
 * a script derived here, independently of both builders: the BIP 86 key of
 * the MuSig2 aggregate of the host and the members under the output (no
 * Merkle root, so no one can spend it alone), except the spare liquidity,
 * which is exactly the aggregate tweaked with its one CSV leaf. With the
 * rule switched off (the INTERIM profile, the end height reaching the
 * builder), the same outputs carry the host-only timeout leaf: the host
 * could take them alone from that height, which is the loss design 2
 * removes.
 *
 * B2, the rules under D2 and check_import's top-down rebuild (2.4 (c)): the
 * model builds every node with CLTV 0 and nSequence 1; after the rebuild
 * (link check, nSequence 1, outpoints rewritten, txids recomputed) the
 * import equals the model in every byte, outpoints included, and every
 * sighash, for every T1 shape from 3 to 16 at 100, 1,000 and 10,000 sat/kvB;
 * each fee is the INTERIM tree's. An import child whose outpoint is not its
 * unpatched parent's txid and index, a changed funding outpoint, a changed
 * spent amount or script, or a parent after its child: refused. Without the
 * rebuild an honest D2 import never matches the rules (nothing could be
 * signed). INTERIM trees are unchanged (test_tree_build's pinned txids).
 *
 * B3, the payouts' amounts (1.4, SR-6, SR-7): the T1-4 table of 1.4 to the
 * satoshi at 0.1 sat/vB (funding 804,835 with P(R) = 253): the distribution
 * 201,143 and 3 x 201,142, the root outputs' tree payouts 2 x 201,016, the
 * depth-1 outputs' 200,763, each channel and spare payout exactly 100,000,
 * the host nothing anywhere; no payout on the leaf kickoff's output into the
 * leaf transaction nor on an anchor. Every T1 shape 3 to 16 at 100, 1,000
 * and 10,000 sat/kvB: every satoshi of each spent output accounted for, every
 * member at least its payout capacity, every channel payout at least
 * channel_sat. Refusals: a spare that cannot pay 546 gets no payout; 231
 * members under one output refused (230 accepted); an INTERIM tree; an
 * output short of its capacities. Rules off: without P(R) the channel payout
 * pays 253 below channel_sat; a 231-member distribution is above TRUC's
 * 10,000 vB; a 545-sat spare payout is below the dust limit.
 *
 * THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "tree_test.h"
#include "gazpacho/tree_import.h"

#include <secp256k1_extrakeys.h>

#define FUND_LABEL "gazpacho test funding"
#define TIP 290000u
#define END (TIP + 144 + 36)

static gz_tree_crypto_t CR;
static uint8_t HOST[33];
static uint8_t MEMBERS[GZ_TREE_MAX_MEMBERS][33];
static gz_tree_t TREE;
static gz_tree_import_t IMPORT;

static void keys(uint32_t n)
{
    uint32_t i;
    char label[64];
    test_pub("host", HOST);
    for (i = 0; i < n; i++) {
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEMBERS[i]);
    }
}

/* T1's inputs for n members (terms.md 4.2), in the given profile. */
static void t1_inputs(uint32_t n, uint8_t profile, gz_tree_params_t *p, gz_tree_build_in_t *in)
{
    gz_terms_outer_t t;
    uint8_t internal[32], out_key[32];
    t1_terms(&t);
    keys(n);
    if (gz_tree_params(&t, n, p) != GZ_TREE_P_OK) abort();
    memset(in, 0, sizeof *in);
    in->profile = profile;
    in->levels = p->levels;
    in->n_levels = p->n_levels;
    in->fixed_levels = p->D;
    in->n_members = n;
    in->host_key = HOST;
    in->member_keys = (const uint8_t(*)[33])MEMBERS;
    in->end_height = END;
    in->tree_feerate = p->tree_feerate;
    in->lstock_csv = 144;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), in->funding_txid);
    in->funding_vout = 0;
    in->funding_amount = p->funding_amount;
    if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEMBERS, n, NULL, internal, out_key)) abort();
    in->funding_script[0] = 0x51; in->funding_script[1] = 0x20;
    memcpy(in->funding_script + 2, out_key, 32);
}

/* The P2TR script of the aggregate of the host and members [first, first +
 * count), tweaked with `merkle` (NULL: BIP 86). */
static void agg_script(uint32_t first, uint32_t count, const uint8_t *merkle, uint8_t script[34])
{
    uint8_t internal[32], q[32];
    if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])(MEMBERS + first), count, merkle, internal, q)) abort();
    script[0] = 0x51; script[1] = 0x20;
    memcpy(script + 2, q, 32);
}

/* The BIP 341 leaf hash of <v> OP_CSV OP_DROP <host x> OP_CHECKSIG, written
 * out here byte by byte (BIP 112 and 342), hashed by secp256k1. */
static void csv_leaf(uint32_t v, uint8_t leaf[32])
{
    uint8_t buf[80], num[5];
    size_t n = 0, k = 0, i;
    uint32_t x = v;
    while (x) { num[k++] = (uint8_t)x; x >>= 8; }
    if (k && (num[k - 1] & 0x80)) num[k++] = 0;
    buf[n++] = 0xc0;                                   /* leaf version */
    buf[n++] = 0;                                      /* script length, below */
    if (v >= 1 && v <= 16) buf[n++] = (uint8_t)(0x50 + v);
    else { buf[n++] = (uint8_t)k; for (i = 0; i < k; i++) buf[n++] = num[i]; }
    buf[n++] = 0xb2; buf[n++] = 0x75; buf[n++] = 0x20;
    memcpy(buf + n, HOST + 1, 32); n += 32;
    buf[n++] = 0xac;
    buf[1] = (uint8_t)(n - 2);
    if (!secp256k1_tagged_sha256(test_ctx(), leaf, (const unsigned char *)"TapLeaf", 7, buf, n)) abort();
}

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

/* The node of `t` that spends output `vout` of node `i`, or -1. */
static int spender(const gz_tree_t *t, uint32_t i, uint32_t vout)
{
    uint32_t j;
    for (j = 0; j < t->n_nodes; j++)
        if (t->node[j].parent == (int16_t)i && t->node[j].parent_vout == vout) return (int)j;
    return -1;
}

/* Counts what the import's bytes `im` show, output by output, against the
 * shape of `shape` (a tree of the same inputs, used only for who sits under
 * each output: signers do not depend on the profile):
 *   bip86   outputs equal to the BIP 86 key of the signers under them
 *   timeout outputs equal to that aggregate tweaked with the host's timeout
 *           leaf at the height the INTERIM rules give the spending node
 *   spare   spare-liquidity outputs equal to the CSV-leaf script
 *   other   anything else (a P2A anchor of 240 is not counted). */
typedef struct { uint32_t bip86, timeout, spare, other, anchors, outputs; } tally_t;

static tally_t tally(const gz_tree_t *shape, const gz_tree_import_t *im)
{
    tally_t c;
    uint32_t i;
    memset(&c, 0, sizeof c);
    CHECK(im->n_nodes == shape->n_nodes);
    for (i = 0; i < im->n_nodes && i < shape->n_nodes; i++) {
        const gz_tree_node_t *nd = &shape->node[i];
        gz_tx_info_t info;
        size_t o;
        CHECK(gz_tx_parse(im->node[i].tx, im->node[i].tx_len, &info));
        CHECK(info.n_out == nd->n_out);
        for (o = 0; o < info.n_out; o++) {
            uint64_t amount;
            const uint8_t *s;
            size_t sl;
            uint8_t want[34], tl[34], leaf[32];
            int j;
            CHECK(gz_tx_output(im->node[i].tx, im->node[i].tx_len, &info, o, &amount, &s, &sl));
            c.outputs++;
            if (sl == 4 && memcmp(s, P2A, 4) == 0) {
                CHECK(o == info.n_out - 1 && amount == GZ_TREE_ANCHOR_SAT);
                c.anchors++;
                continue;
            }
            if (sl != 34) { c.other++; continue; }
            if (nd->kind == GZ_NODE_LEAF_STATE) {
                /* output 0 the channel (the leaf's own signers), output 1 the spare liquidity */
                agg_script(nd->first, 1, NULL, want);
                gz_tree_timeout_leaf(nd->cltv, HOST, leaf);
                agg_script(nd->first, 1, leaf, tl);
                if (o == 1) {
                    csv_leaf(144, leaf);
                    agg_script(nd->first, 1, leaf, want);
                    if (memcmp(s, want, 34) == 0) c.spare++;
                    else c.other++;
                    continue;
                }
            } else {
                j = spender(shape, i, (uint32_t)o);
                CHECK(j >= 0);
                if (j < 0) { c.other++; continue; }
                agg_script(shape->node[j].first, shape->node[j].count, NULL, want);
                gz_tree_timeout_leaf(shape->node[j].cltv, HOST, leaf);
                agg_script(shape->node[j].first, shape->node[j].count, leaf, tl);
            }
            if (memcmp(s, want, 34) == 0) c.bip86++;
            else if (memcmp(s, tl, 34) == 0) c.timeout++;
            else c.other++;
        }
    }
    return c;
}

/* B1: no output of any T1 shape carries a Merkle root except the spare. */
static void b1_no_merkle_root(void)
{
    uint32_t n;
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    for (n = 3; n <= 16; n++) {
        tally_t d2, off;
        uint32_t i, shared = 0;
        /* the shape (signers under each output, the INTERIM heights) from the rules */
        t1_inputs(n, GZ_TREE_PROFILE_INTERIM, &p, &in);
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
        for (i = 0; i < TREE.n_nodes; i++) shared += (uint32_t)TREE.node[i].n_out - 1;
        /* D2: every shared output BIP 86, every spare its CSV leaf, nothing else. */
        in.profile = GZ_TREE_PROFILE_D2;
        CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_OK);
        d2 = tally(&TREE, &IMPORT);
        CHECK(d2.spare == n);
        CHECK(d2.bip86 == shared - n);
        CHECK(d2.timeout == 0 && d2.other == 0);
        CHECK(d2.anchors == TREE.n_nodes);
        /* The rule switched off: the end height reaches the builder. Every
         * tree output except the spare (every kickoff output, the root's
         * included, and every channel) carries the host's timeout leaf: the
         * host alone can spend it from that height. */
        in.profile = GZ_TREE_PROFILE_INTERIM;
        CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_OK);
        off = tally(&TREE, &IMPORT);
        CHECK(off.spare == n);
        CHECK(off.timeout == shared - n);
        CHECK(off.bip86 == 0 && off.other == 0);
        /* D2 changes scripts only: every amount, and so every fee, is the same. */
        {
            static gz_tree_import_t A;
            uint32_t k;
            in.profile = GZ_TREE_PROFILE_D2;
            CHECK(gz_tree_import_build(test_ctx(), &in, &A) == GZ_TREE_I_OK);
            for (k = 0; k < A.n_nodes; k++) {
                gz_tx_info_t ia, ib;
                size_t o;
                CHECK(A.node[k].tx_len == IMPORT.node[k].tx_len);
                CHECK(gz_tx_parse(A.node[k].tx, A.node[k].tx_len, &ia) && gz_tx_parse(IMPORT.node[k].tx, IMPORT.node[k].tx_len, &ib));
                for (o = 0; o < ia.n_out; o++) {
                    uint64_t x, y;
                    CHECK(gz_tx_output(A.node[k].tx, A.node[k].tx_len, &ia, o, &x, NULL, NULL));
                    CHECK(gz_tx_output(IMPORT.node[k].tx, IMPORT.node[k].tx_len, &ib, o, &y, NULL, NULL));
                    CHECK(x == y && x == TREE.node[k].out_amount[o]);
                }
            }
        }
    }
}

/* B1: E never reaches the builder under D2. The same tree at any end height,
 * 0 included; under INTERIM the end height changes the bytes. */
static void b1_end_height_ignored(void)
{
    static gz_tree_import_t A, B;
    static const uint32_t ENDS[4] = {0, 1, END, 499999999};
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    size_t k;
    uint32_t i;
    t1_inputs(8, GZ_TREE_PROFILE_D2, &p, &in);
    in.end_height = 0;
    CHECK(gz_tree_import_build(test_ctx(), &in, &A) == GZ_TREE_I_OK);
    for (k = 0; k < 4; k++) {
        in.end_height = ENDS[k];
        CHECK(gz_tree_import_build(test_ctx(), &in, &B) == GZ_TREE_I_OK);
        CHECK(A.n_nodes == B.n_nodes);
        for (i = 0; i < A.n_nodes; i++)
            CHECK(A.node[i].tx_len == B.node[i].tx_len && memcmp(A.node[i].tx, B.node[i].tx, A.node[i].tx_len) == 0);
    }
    in.profile = GZ_TREE_PROFILE_INTERIM;
    in.end_height = END;
    CHECK(gz_tree_import_build(test_ctx(), &in, &B) == GZ_TREE_I_OK);
    CHECK(A.n_nodes == B.n_nodes);
    {
        uint32_t differ = 0;
        for (i = 0; i < A.n_nodes; i++)
            differ += A.node[i].tx_len != B.node[i].tx_len || memcmp(A.node[i].tx, B.node[i].tx, A.node[i].tx_len) != 0;
        CHECK(differ == A.n_nodes);   /* every transaction spends a changed txid or pays a changed script */
    }
    /* Profile 0 is INTERIM (a zeroed struct builds what it built before);
     * an unknown profile is refused by both builders. */
    in.profile = 0;
    CHECK(gz_tree_import_build(test_ctx(), &in, &A) == GZ_TREE_I_OK);
    for (i = 0; i < A.n_nodes; i++)
        CHECK(A.node[i].tx_len == B.node[i].tx_len && memcmp(A.node[i].tx, B.node[i].tx, A.node[i].tx_len) == 0);
    in.profile = 3;
    CHECK(gz_tree_import_build(test_ctx(), &in, &A) == GZ_TREE_I_ARGUMENT);
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_ARGUMENT);
    in.profile = 255;
    CHECK(gz_tree_import_build(test_ctx(), &in, &A) == GZ_TREE_I_ARGUMENT);
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_ARGUMENT);
}

static gz_tree_t INTERIM_TREE;
static gz_tree_import_t FRESH;

/* A D2 tree of n members at `rate` from both builders; the import in IMPORT. */
static void d2_pair(uint32_t n, uint64_t rate, gz_tree_build_in_t *in)
{
    static gz_tree_params_t p;           /* in->levels points into it */
    t1_inputs(n, GZ_TREE_PROFILE_D2, &p, in);
    in->tree_feerate = rate;
    if (!gz_tree_requirement(p.levels, p.n_levels, n, 100000, rate, &in->funding_amount)) abort();
    CHECK(gz_tree_build(in, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(gz_tree_import_build(test_ctx(), in, &IMPORT) == GZ_TREE_I_OK);
}

static void b2_model_equals_import(void)
{
    static const uint64_t RATES[3] = {100, 1000, 10000};
    uint32_t n, i;
    size_t r;
    for (r = 0; r < 3; r++)
        for (n = 3; n <= 16; n++) {
            gz_tree_build_in_t in;
            int32_t at = 99;
            d2_pair(n, RATES[r], &in);
            /* The rules' D2 tree: no timeout, nSequence 1 in the bytes. */
            for (i = 0; i < TREE.n_nodes; i++) {
                const gz_tree_node_t *nd = &TREE.node[i];
                CHECK(nd->cltv == 0 && nd->has_merkle == 0 && nd->nsequence == 1);
                CHECK(nd->tx[42] == 1 && nd->tx[43] == 0 && nd->tx[44] == 0 && nd->tx[45] == 0);
            }
            /* The import as built has the pin's nSequence values, not 1. */
            for (i = 0; i < IMPORT.n_nodes; i++)
                CHECK(IMPORT.node[i].tx[42] == 0xfe || IMPORT.node[i].tx[42] == 0xff);
            CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_OK && at == -1);
            for (i = 0; i < TREE.n_nodes; i++) {
                CHECK(memcmp(IMPORT.node[i].txid, TREE.node[i].txid, 32) == 0);
                CHECK(memcmp(IMPORT.node[i].sighash, TREE.node[i].sighash, 32) == 0);
                CHECK(IMPORT.node[i].tx_len == TREE.node[i].tx_len
                      && memcmp(IMPORT.node[i].tx, TREE.node[i].tx, TREE.node[i].tx_len) == 0);
                /* the outpoint: the funding for the root, the parent's D2 txid below */
                if (TREE.node[i].parent < 0) CHECK(memcmp(TREE.node[i].tx + 5, in.funding_txid, 32) == 0);
                else CHECK(memcmp(TREE.node[i].tx + 5, TREE.node[TREE.node[i].parent].txid, 32) == 0);
            }
            /* Each fee and amount is the INTERIM tree's (same sizes). */
            in.profile = GZ_TREE_PROFILE_INTERIM;
            CHECK(gz_tree_build(&in, &CR, &INTERIM_TREE) == GZ_TREE_B_OK);
            CHECK(INTERIM_TREE.n_nodes == TREE.n_nodes);
            for (i = 0; i < TREE.n_nodes; i++) {
                const gz_tree_node_t *a = &TREE.node[i], *b = &INTERIM_TREE.node[i];
                uint64_t fa = a->spent_amount, fb = b->spent_amount;
                size_t o;
                CHECK(a->tx_len == b->tx_len && a->n_out == b->n_out && a->spent_amount == b->spent_amount);
                for (o = 0; o < a->n_out; o++) {
                    CHECK(a->out_amount[o] == b->out_amount[o]);
                    fa -= a->out_amount[o];
                    fb -= b->out_amount[o];
                }
                CHECK(fa == fb && fa == gz_tree_fee(RATES[r], (uint32_t)a->n_out - 1));
                CHECK(memcmp(a->txid, b->txid, 32) != 0);
            }
            /* The rule switched off: without the rebuild (the comparison
             * run as INTERIM), an honest D2 import never equals the rules. */
            CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_OK);   /* INTERIM bytes */
            CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 0);
            in.profile = GZ_TREE_PROFILE_D2;
            CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_OK);
            in.profile = GZ_TREE_PROFILE_INTERIM;
            CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 0);
            /* and the D2 output scripts of the rules are the B1 ones */
            {
                tally_t c = tally(&TREE, &IMPORT);
                CHECK(c.spare == n && c.timeout == 0 && c.other == 0);
            }
        }
    /* INTERIM: the comparison as before, sighashes included. */
    {
        gz_tree_build_in_t in;
        gz_tree_params_t p;
        int32_t at;
        t1_inputs(8, GZ_TREE_PROFILE_INTERIM, &p, &in);
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
        CHECK(gz_tree_import_build(test_ctx(), &in, &IMPORT) == GZ_TREE_I_OK);
        CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_OK);
        for (i = 0; i < TREE.n_nodes; i++) CHECK(TREE.node[i].nsequence != 1 && TREE.node[i].has_merkle == (i != 0));
    }
}

/* Tampered imports: each refused, and where it is refused. */
static void b2_tampered(void)
{
    gz_tree_build_in_t in;
    int32_t at;
    uint32_t i, child = 0;
    d2_pair(8, 100, &in);
    FRESH = IMPORT;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_OK);
    for (i = 1; i < TREE.n_nodes; i++)
        if (TREE.node[i].parent > 0) { child = i; break; }
    CHECK(child > 1);
    /* A child whose outpoint is not its unpatched parent's txid: refused at
     * the link, though the rewrite would have replaced exactly those bytes. */
    IMPORT = FRESH;
    IMPORT.node[child].tx[5 + 7] ^= 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == (int32_t)child);
    /* ... nor its parent's index. */
    IMPORT = FRESH;
    IMPORT.node[child].tx[37] ^= 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == (int32_t)child);
    /* The import's index field agreeing with the changed byte: still refused
     * (the child's own txid changed, so its children's links fail, and the
     * links are compared with the rules' too). */
    IMPORT = FRESH;
    IMPORT.node[child].tx[37] ^= 1;
    IMPORT.node[child].parent_vout ^= 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at >= (int32_t)child);
    /* The root's outpoint changed alone: its children no longer link to it. */
    IMPORT = FRESH;
    IMPORT.node[0].tx[5] ^= 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 1);
    /* A whole import built on another funding outpoint: every link of its own
     * holds, so only the comparison of the root's outpoint bytes refuses it. */
    {
        gz_tree_build_in_t other = in;
        other.funding_txid[0] ^= 1;
        CHECK(gz_tree_import_build(test_ctx(), &other, &IMPORT) == GZ_TREE_I_OK);
        CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 0);
        other = in;
        other.funding_vout = 1;
        CHECK(gz_tree_import_build(test_ctx(), &other, &IMPORT) == GZ_TREE_I_OK);
        CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 0);
    }
    /* Same bytes, but the import says it spends another amount or script:
     * the sighash differs. */
    IMPORT = FRESH;
    IMPORT.node[3].spent_amount += 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 3);
    IMPORT = FRESH;
    IMPORT.node[3].spent_script[9] ^= 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 3);
    /* One satoshi moved from an output to the fee of a node with children:
     * refused (its txid changes, so its child's link fails first). */
    IMPORT = FRESH;
    IMPORT.node[TREE.node[child].parent].tx[47] ^= 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at >= TREE.node[child].parent);
    /* A parent listed after its child. */
    IMPORT = FRESH;
    IMPORT.node[1].parent = 5;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 1);
    IMPORT = FRESH;
    IMPORT.node[1].parent = -2;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 1);
    /* A scriptSig byte, a second input: not a tree transaction. */
    IMPORT = FRESH;
    IMPORT.node[2].tx[41] = 1;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 2);
    /* The nSequence of a transaction no other spends (a leaf transaction) is
     * replaced by 1 whatever the import wrote: the rebuild's own step. On a
     * transaction with children it is covered by their links. */
    IMPORT = FRESH;
    IMPORT.node[TREE.leaf_state[0]].tx[43] = 0x12;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_OK);
    IMPORT = FRESH;
    IMPORT.node[1].tx[43] = 0x12;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at > 1);
    /* A node count that differs; NULL arguments. */
    IMPORT = FRESH;
    IMPORT.n_nodes--;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == -1);
    CHECK(gz_tree_import_compare(NULL, &TREE, &FRESH, &at) == GZ_CHK_ARGUMENT);
    CHECK(gz_tree_import_compare(&in, NULL, &FRESH, &at) == GZ_CHK_ARGUMENT);
    CHECK(gz_tree_import_compare(&in, &TREE, NULL, &at) == GZ_CHK_ARGUMENT);
    IMPORT = FRESH;
    CHECK(gz_tree_import_compare(&in, &TREE, &IMPORT, NULL) == GZ_CHK_OK);
}

static gz_payouts_t PAY;

/* A D2 tree of n members at `rate` funded for channel_sat + P(rate) (terms.md
 * 4.4, the writer's rule), in TREE. */
static void d2_funded(uint32_t n, uint64_t rate, uint64_t channel, gz_tree_build_in_t *in)
{
    static gz_tree_params_t p;
    t1_inputs(n, GZ_TREE_PROFILE_D2, &p, in);
    in->tree_feerate = rate;
    if (!gz_tree_requirement(p.levels, p.n_levels, n, channel + gz_tree_payout_reserve(rate), rate, &in->funding_amount))
        abort();
    CHECK(gz_tree_build(in, &CR, &TREE) == GZ_TREE_B_OK);
}

static const gz_payout_t *payout_of(int node, uint32_t vout)
{
    uint32_t i;
    for (i = 0; i < PAY.n; i++)
        if (PAY.p[i].node == node && (node < 0 || PAY.p[i].vout == vout)) return &PAY.p[i];
    return NULL;
}

/* Every satoshi of the spent output: outputs + fee + anchor; the fee at
 * least the rate for the payout's size, and above it by less than k. */
static void conserved(const gz_payout_t *p)
{
    uint64_t sum = 0, base = gz_tree_fee(PAY.tree_feerate, p->count);
    uint32_t m;
    for (m = p->first; m < (uint32_t)p->first + p->count; m++) sum += gz_payout_amount(&PAY, p, m);
    CHECK(sum + p->fee + p->anchor == p->spent_amount);
    CHECK(p->anchor == 240);
    CHECK(p->fee >= base && p->fee - base < p->count);
    if (p->kind == GZ_PAYOUT_DISTRIBUTION || p->kind == GZ_PAYOUT_CHANNEL || p->kind == GZ_PAYOUT_SPARE) CHECK(p->fee == base);
}

static void b3_t1_4_table(void)
{
    gz_tree_build_in_t in;
    uint32_t i, m, n_tree = 0, n_chan = 0, n_spare = 0;
    CHECK(gz_tree_payout_reserve(100) == 253 && gz_tree_payout_reserve(1000) == 365 && gz_tree_payout_reserve(10000) == 1490);
    d2_funded(4, 100, 100000, &in);
    CHECK(in.funding_amount == 804835);
    /* The tree of 1.4, bottom up. */
    for (m = 0; m < 4; m++) {
        const gz_tree_node_t *s = &TREE.node[TREE.leaf_state[m]], *k = &TREE.node[s->parent];
        CHECK(s->out_amount[0] == 100253 && s->out_amount[1] == 100253 && s->spent_amount == 200763);
        CHECK(k->kind == GZ_NODE_LEAF_KICKOFF && k->spent_amount == 201016 && k->depth == 2);
        CHECK(TREE.node[k->parent].spent_amount == 402289);
    }
    CHECK(TREE.node[0].spent_amount == 804835 && TREE.node[0].out_amount[0] == 402289 && TREE.node[0].out_amount[1] == 402289);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(PAY.n == 15 && PAY.end_height == END && PAY.tree_feerate == 100);
    /* The distribution: 201,143 to the first member, 201,142 to the others, fee 26, anchor 240. */
    CHECK(PAY.p[0].kind == GZ_PAYOUT_DISTRIBUTION && payout_of(-1, 0) == &PAY.p[0]);
    CHECK(PAY.p[0].spent_amount == 804835 && PAY.p[0].first == 0 && PAY.p[0].count == 4);
    CHECK(memcmp(PAY.p[0].spent_txid, in.funding_txid, 32) == 0 && PAY.p[0].spent_vout == 0);
    CHECK(memcmp(PAY.p[0].spent_script, in.funding_script, 34) == 0);
    CHECK(gz_payout_amount(&PAY, &PAY.p[0], 0) == 201143);
    for (m = 1; m < 4; m++) CHECK(gz_payout_amount(&PAY, &PAY.p[0], m) == 201142);
    CHECK(PAY.p[0].fee == 26 && PAY.p[0].anchor == 240);
    conserved(&PAY.p[0]);
    for (i = 1; i < PAY.n; i++) {
        const gz_payout_t *p = &PAY.p[i];
        const gz_tree_node_t *nd = &TREE.node[p->node];
        conserved(p);
        CHECK(memcmp(p->spent_txid, nd->txid, 32) == 0 && p->spent_amount == nd->out_amount[p->vout]);
        CHECK(memcmp(p->spent_script, nd->out_script[p->vout], 34) == 0);
        CHECK(nd->out_kind[p->vout] != GZ_OUT_STATE && nd->out_kind[p->vout] != GZ_OUT_ANCHOR);
        switch (p->kind) {
        case GZ_PAYOUT_TREE:
            n_tree++;
            if (p->node == 0) {   /* the root's outputs: two members each */
                CHECK(p->spent_amount == 402289 && p->count == 2 && p->fee == 17);
                for (m = p->first; m < p->first + 2u; m++) CHECK(gz_payout_amount(&PAY, p, m) == 201016);
            } else {              /* a depth-1 kickoff's outputs: one member */
                CHECK(p->spent_amount == 201016 && p->count == 1 && p->fee == 13);
                CHECK(gz_payout_amount(&PAY, p, p->first) == 200763);
            }
            break;
        case GZ_PAYOUT_CHANNEL:
            n_chan++;
            CHECK(nd->kind == GZ_NODE_LEAF_STATE && p->vout == 0 && p->count == 1 && p->fee == 13);
            CHECK(gz_payout_amount(&PAY, p, p->first) == 100000);
            break;
        case GZ_PAYOUT_SPARE:
            n_spare++;
            CHECK(nd->kind == GZ_NODE_LEAF_STATE && p->vout == 1 && p->count == 1 && p->fee == 13);
            CHECK(gz_payout_amount(&PAY, p, p->first) == 100000);
            break;
        default:
            CHECK(0);
        }
        /* nobody outside the payout's members is paid by it */
        for (m = 0; m < 4; m++)
            if (m < p->first || m >= (uint32_t)p->first + p->count) CHECK(gz_payout_amount(&PAY, p, m) == 0);
    }
    CHECK(n_tree == 6 && n_chan == 4 && n_spare == 4);
    /* No payout on a leaf kickoff (its output goes into the leaf transaction). */
    for (i = 0; i < TREE.n_nodes; i++)
        if (TREE.node[i].kind == GZ_NODE_LEAF_KICKOFF) CHECK(payout_of((int)i, 0) == NULL && payout_of((int)i, 1) == NULL);
    /* The host's worst case (1.5): the members get the funding less 266. */
    {
        uint64_t to_members = 0;
        for (m = 0; m < 4; m++) to_members += gz_payout_amount(&PAY, &PAY.p[0], m);
        CHECK(to_members == 804569);
    }
    /* Rule off, P(R): funded for channel_sat alone, the channel payout pays
     * 253 below channel_sat, out of the member's capacity. */
    d2_funded(4, 100, 100000 - 253, &in);
    CHECK(in.funding_amount == 802811);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    for (i = 0; i < PAY.n; i++)
        if (PAY.p[i].kind == GZ_PAYOUT_CHANNEL) CHECK(gz_payout_amount(&PAY, &PAY.p[i], PAY.p[i].first) == 100000 - 253);
}

/* Every T1 shape at three rates: accounted to the satoshi, never below a capacity. */
static void b3_every_shape(void)
{
    static const uint64_t RATES[3] = {100, 1000, 10000};
    uint32_t n, i, m;
    size_t r;
    for (r = 0; r < 3; r++)
        for (n = 3; n <= 16; n++) {
            gz_tree_build_in_t in;
            uint32_t n_chan = 0, n_spare = 0, n_tree = 0, kick_children = 0;
            d2_funded(n, RATES[r], 100000, &in);
            CHECK(gz_tree_payouts(&TREE, END, RATES[r], &PAY) == GZ_PAYOUT_OK);
            for (i = 0; i < TREE.n_nodes; i++)
                if (TREE.node[i].kind == GZ_NODE_FIXED) kick_children += (uint32_t)TREE.node[i].n_out - 1;
            for (i = 0; i < PAY.n; i++) {
                const gz_payout_t *p = &PAY.p[i];
                conserved(p);
                for (m = p->first; m < (uint32_t)p->first + p->count; m++) {
                    uint64_t a = gz_payout_amount(&PAY, p, m);
                    if (p->kind == GZ_PAYOUT_TREE || p->kind == GZ_PAYOUT_DISTRIBUTION) CHECK(a >= PAY.capacity[m]);
                    if (p->kind == GZ_PAYOUT_CHANNEL) CHECK(a >= 100000 && a + gz_tree_payout_reserve(RATES[r]) >= PAY.capacity[m]);
                }
                n_tree += p->kind == GZ_PAYOUT_TREE;
                n_chan += p->kind == GZ_PAYOUT_CHANNEL;
                n_spare += p->kind == GZ_PAYOUT_SPARE;
            }
            CHECK(PAY.p[0].kind == GZ_PAYOUT_DISTRIBUTION && PAY.p[0].count == n);
            CHECK(n_chan == n && n_spare == n && n_tree == kick_children && PAY.n == 1 + n_tree + 2 * n);
        }
}

static void b3_refusals(void)
{
    gz_tree_build_in_t in;
    uint32_t i, leaf;
    const gz_payout_t *p;
    /* The spare: 799 pays 546 after 13 and 240; 798 would pay 545, below the
     * dust limit: no payout (the member's capacity is in the channel). */
    d2_funded(4, 100, 100000, &in);
    leaf = TREE.leaf_state[2];
    TREE.node[leaf].out_amount[1] = 799;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    p = payout_of((int)leaf, 1);
    CHECK(p && p->kind == GZ_PAYOUT_SPARE && gz_payout_amount(&PAY, p, 2) == 546 && PAY.n == 15);
    TREE.node[leaf].out_amount[1] = 798;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(payout_of((int)leaf, 1) == NULL && PAY.n == 14);
    CHECK(payout_of((int)leaf, 0) != NULL);
    /* A channel that cannot pay 546: refused, not skipped. */
    TREE.node[leaf].out_amount[0] = 798;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_DUST);
    /* An output short of its members' capacities, fee and anchor: the root's
     * first output needs 2 x 100,253 + 17 + 240 = 200,763. */
    d2_funded(4, 100, 100000, &in);
    TREE.node[0].out_amount[0] = 200763;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    p = payout_of(0, 0);
    CHECK(p && gz_payout_amount(&PAY, p, 0) == 100253 && gz_payout_amount(&PAY, p, 1) == 100253);
    TREE.node[0].out_amount[0] = 200762;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_SHORT);
    /* The funding short of every capacity: the distribution refused. */
    d2_funded(4, 100, 100000, &in);
    TREE.node[0].spent_amount = 4 * 100253 + 26 + 240 - 1;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_SHORT);
    /* An INTERIM tree, or one node with a timeout leaf or another nSequence. */
    d2_funded(4, 100, 100000, &in);
    TREE.node[3].nsequence = 0xfffffffeu;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_NOT_D2);
    d2_funded(4, 100, 100000, &in);
    TREE.node[3].has_merkle = 1;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_NOT_D2);
    in.profile = GZ_TREE_PROFILE_INTERIM;
    CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_NOT_D2);
    /* E 0 or a Unix time, rate 0, NULL. */
    d2_funded(4, 100, 100000, &in);
    CHECK(gz_tree_payouts(&TREE, 0, 100, &PAY) == GZ_PAYOUT_ARGUMENT);
    CHECK(gz_tree_payouts(&TREE, 500000000, 100, &PAY) == GZ_PAYOUT_ARGUMENT);
    CHECK(gz_tree_payouts(&TREE, 499999999, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(gz_tree_payouts(&TREE, END, 0, &PAY) == GZ_PAYOUT_ARGUMENT);
    CHECK(gz_tree_payouts(NULL, END, 100, &PAY) == GZ_PAYOUT_ARGUMENT);
    CHECK(gz_tree_payouts(&TREE, END, 100, NULL) == GZ_PAYOUT_ARGUMENT);
    /* 231 members under one output (the funding): refused; 230 accepted. A
     * 231-output distribution would be 10,014 vB, above TRUC's 10,000. */
    CHECK(gz_tree_vsize(230) <= 10000 && gz_tree_vsize(231) > 10000);
    for (i = 230; i <= 231; i++) {
        static const uint8_t L3[1] = {3};
        uint8_t depths[GZ_TREE_MAX_MEMBERS], D = 0, internal[32], q[32];
        uint32_t k;
        keys(i);
        CHECK(gz_tree_split(L3, 1, i, depths));
        for (k = 0; k < i; k++) if (depths[k] > D) D = depths[k];
        memset(&in, 0, sizeof in);
        in.profile = GZ_TREE_PROFILE_D2;
        in.levels = L3; in.n_levels = 1; in.fixed_levels = D; in.n_members = i;
        in.host_key = HOST; in.member_keys = (const uint8_t(*)[33])MEMBERS;
        in.end_height = END; in.tree_feerate = 100; in.lstock_csv = 144;
        CHECK(gz_tree_requirement(L3, 1, i, 1000 + 253, 100, &in.funding_amount));
        tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), in.funding_txid);
        CHECK(CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEMBERS, i, NULL, internal, q));
        in.funding_script[0] = 0x51; in.funding_script[1] = 0x20; memcpy(in.funding_script + 2, q, 32);
        CHECK(gz_tree_build(&in, &CR, &TREE) == GZ_TREE_B_OK);
        if (i == 230) {
            CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
            CHECK(PAY.p[0].count == 230);
            conserved(&PAY.p[0]);
        } else {
            CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_TOO_MANY);
        }
    }
}

int main(void)
{
    gz_tree_secp_crypto(test_ctx(), &CR);
    b1_no_merkle_root();
    b1_end_height_ignored();
    b2_model_equals_import();
    b2_tampered();
    b3_t1_4_table();
    b3_every_shape();
    b3_refusals();
    return check_done();
}

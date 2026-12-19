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
 * the host nothing anywhere; the kickoff payout on the leaf kickoff's output
 * into the leaf transaction, 200,510 (B0-1), and none on an anchor. Every T1 shape 3 to 16 at 100, 1,000
 * and 10,000 sat/kvB: every satoshi of each spent output accounted for, every
 * member at least its payout capacity, every channel payout at least
 * channel_sat. Refusals: a spare that cannot pay 546 gets no payout; 231
 * members under one output refused (230 accepted); an INTERIM tree; an
 * output short of its capacities. Rules off: without P(R) the channel payout
 * pays 253 below channel_sat; a 231-member distribution is above TRUC's
 * 10,000 vB; a 545-sat spare payout is below the dust limit.
 *
 * B4, the payouts' bytes (2.5, SR-6, SR-7): every payout of every T1 shape 3
 * to 16 at 100, 1,000 and 10,000 sat/kvB read back from its bytes: version
 * 3, one input spending exactly the payout's output, nSequence 1 (the
 * distribution 0xFFFFFFFE), the members' payout scripts in member order at
 * their amounts, the 240-sat P2A last, lock time E, the size gz_tree_vsize
 * gives; the sighash is BIP 341's over those bytes; the distribution
 * transaction built through the import is the same bytes and sighash. Each
 * payout signed by its signers (MuSig2 of the host and the members under the
 * output, the import's musig_sign_taproot) verifies under the spent output's
 * key, and under no other payout's sighash. A payout script that is not a
 * 34-byte P2TR is refused by both builds. Rule off, the lock time: a
 * distribution for E - 1 has another sighash, so no signature made for E
 * spends earlier. Regtest: tests/regtest/payout_regtest.py.
 *
 * THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "tree_test.h"
#include "gazpacho/tree_import.h"
#include "superscalar/musig.h"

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
    uint32_t i, m, n_tree = 0, n_chan = 0, n_spare = 0, n_kick = 0;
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
    /* 19: the distribution, 6 tree payouts, 4 kickoff payouts (B0-1), 4 channel, 4 spare */
    CHECK(PAY.n == 19 && PAY.end_height == END && PAY.tree_feerate == 100);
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
        CHECK(nd->out_kind[p->vout] != GZ_OUT_ANCHOR);
        CHECK((nd->out_kind[p->vout] == GZ_OUT_STATE) == (nd->kind == GZ_NODE_LEAF_KICKOFF));
        switch (p->kind) {
        case GZ_PAYOUT_TREE:
            n_tree++;
            if (p->node == 0) {   /* the root's outputs: two members each */
                CHECK(p->spent_amount == 402289 && p->count == 2 && p->fee == 17);
                for (m = p->first; m < p->first + 2u; m++) CHECK(gz_payout_amount(&PAY, p, m) == 201016);
            } else if (nd->kind == GZ_NODE_LEAF_KICKOFF) {
                /* the kickoff payout (B0-1, KP 4 (a)): 200,763 - 13 - 240 = 200,510 */
                n_kick++;
                CHECK(p->vout == 0 && p->spent_amount == 200763 && p->count == 1 && p->fee == 13 && p->anchor == 240);
                CHECK(p->first == TREE.node[TREE.leaf_state[p->first]].first);
                CHECK(TREE.node[TREE.leaf_state[p->first]].parent == p->node);
                CHECK(gz_payout_amount(&PAY, p, p->first) == 200510);
                CHECK(memcmp(p->internal, TREE.node[TREE.leaf_state[p->first]].internal, 32) == 0 && !p->has_merkle);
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
    CHECK(n_tree == 10 && n_kick == 4 && n_chan == 4 && n_spare == 4);
    /* The kickoff payout on each leaf kickoff's output 0 into its leaf
     * transaction, none on its anchor. */
    for (i = 0; i < TREE.n_nodes; i++)
        if (TREE.node[i].kind == GZ_NODE_LEAF_KICKOFF) CHECK(payout_of((int)i, 0) != NULL && payout_of((int)i, 1) == NULL);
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
                    if (p->kind == GZ_PAYOUT_CHANNEL)
                        CHECK(a >= 100000 && a == PAY.capacity[m] - gz_tree_fee(RATES[r], 1) - 240);
                }
                n_tree += p->kind == GZ_PAYOUT_TREE;
                n_chan += p->kind == GZ_PAYOUT_CHANNEL;
                n_spare += p->kind == GZ_PAYOUT_SPARE;
            }
            CHECK(PAY.p[0].kind == GZ_PAYOUT_DISTRIBUTION && PAY.p[0].count == n);
            /* a tree payout on every fixed kickoff's child output and a kickoff
             * payout on every leaf kickoff's (B0-1): T - 1 in all */
            CHECK(n_chan == n && n_spare == n && n_tree == kick_children + n && n_tree == TREE.n_nodes - 1u);
            CHECK(PAY.n == 1 + n_tree + 2 * n);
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
    CHECK(p && p->kind == GZ_PAYOUT_SPARE && gz_payout_amount(&PAY, p, 2) == 546 && PAY.n == 19);
    TREE.node[leaf].out_amount[1] = 798;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(payout_of((int)leaf, 1) == NULL && PAY.n == 18);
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

static uint8_t SCRIPTS[GZ_TREE_MAX_MEMBERS][34];
static uint8_t TXBUF[64 + 43 * GZ_PAYOUT_MAX_MEMBERS], ITX[64 + 43 * GZ_PAYOUT_MAX_MEMBERS];

static void payout_scripts(uint32_t n)
{
    uint32_t i;
    char label[64];
    for (i = 0; i < n; i++) {
        uint8_t pub[33];
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
    }
}

/* Payout p's bytes, read back field by field. */
static void check_bytes(const gz_payout_t *p, const uint8_t *tx, size_t len, const uint8_t txid[32], const uint8_t sighash[32])
{
    gz_tx_info_t info;
    const uint8_t *op, *sc;
    size_t sl, o;
    uint32_t seq;
    uint64_t a;
    uint8_t h[32];
    CHECK(len == gz_payout_tx_len(p) && len == 64 + 43 * (size_t)p->count);
    CHECK(gz_tx_parse(tx, len, &info));
    CHECK(info.version == 3 && info.locktime == PAY.end_height && info.n_in == 1 && info.n_out == (size_t)p->count + 1);
    CHECK(gz_tx_input(tx, len, &info, 0, &op, &sl, &seq));
    CHECK(memcmp(op, p->spent_txid, 32) == 0 && op[32] == (uint8_t)p->spent_vout && op[33] == 0 && sl == 0);
    CHECK(seq == (p->kind == GZ_PAYOUT_DISTRIBUTION ? 0xfffffffeu : 1u));
    for (o = 0; o < p->count; o++) {
        CHECK(gz_tx_output(tx, len, &info, o, &a, &sc, &sl));
        CHECK(sl == 34 && memcmp(sc, SCRIPTS[p->first + o], 34) == 0);
        CHECK(a == gz_payout_amount(&PAY, p, p->first + (uint32_t)o));
    }
    CHECK(gz_tx_output(tx, len, &info, p->count, &a, &sc, &sl));
    CHECK(a == 240 && sl == 4 && memcmp(sc, P2A, 4) == 0);
    CHECK((4 * len + 2 + 66 + 3) / 4 == gz_tree_vsize(p->count));
    gz_tx_txid(tx, len, h);
    CHECK(memcmp(h, txid, 32) == 0);
    CHECK(gz_tx_sighash1(tx, len, p->spent_amount, p->spent_script, 34, h) && memcmp(h, sighash, 32) == 0);
}

/* MuSig2 of the host and members [first, first + count) over `msg`, the
 * aggregate tweaked with `merkle`; 1 if it verifies under `script`'s key. */
static int signs(uint32_t first, uint32_t count, const uint8_t *merkle, const uint8_t msg[32], const uint8_t script[34],
                 const uint8_t other[32])
{
    static secp256k1_keypair kps[GZ_TREE_MAX_MEMBERS + 1];
    static secp256k1_pubkey pks[GZ_TREE_MAX_MEMBERS + 1];
    musig_keyagg_t ka;
    secp256k1_xonly_pubkey x;
    uint8_t sk[32], sig[64];
    char label[64];
    uint32_t i;
    for (i = 0; i <= count; i++) {
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", first + i);
        test_secret(label, sk);
        if (!secp256k1_keypair_create(test_ctx(), &kps[i], sk) || !secp256k1_keypair_pub(test_ctx(), &pks[i], &kps[i])) return 0;
    }
    if (!musig_aggregate_keys(test_ctx(), &ka, pks, (size_t)count + 1)
        || !musig_sign_taproot(test_ctx(), sig, msg, kps, (size_t)count + 1, &ka, merkle)
        || !secp256k1_xonly_pubkey_parse(test_ctx(), &x, script + 2))
        return 0;
    if (other && secp256k1_schnorrsig_verify(test_ctx(), sig, other, 32, &x)) return 0;
    return secp256k1_schnorrsig_verify(test_ctx(), sig, msg, 32, &x);
}

static void b4_bytes(void)
{
    static const uint64_t RATES[3] = {100, 1000, 10000};
    uint32_t n, i;
    size_t r;
    for (r = 0; r < 3; r++)
        for (n = 3; n <= 16; n++) {
            gz_tree_build_in_t in;
            uint8_t txid[32], sighash[32], isig[32], prev[32] = {0};
            size_t len, ilen;
            d2_funded(n, RATES[r], 100000, &in);
            payout_scripts(n);
            CHECK(gz_tree_payouts(&TREE, END, RATES[r], &PAY) == GZ_PAYOUT_OK);
            for (i = 0; i < PAY.n; i++) {
                const gz_payout_t *p = &PAY.p[i];
                CHECK(gz_payout_tx(&PAY, p, (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_OK);
                check_bytes(p, TXBUF, len, txid, sighash);
                /* who can spend: the host and the members under the output, together */
                if (r == 0 && (n == 4 || n == 9)) CHECK(signs(p->first, p->count, p->has_merkle ? p->merkle : NULL, sighash, p->spent_script, i ? prev : NULL));
                CHECK(p->has_merkle == (p->kind == GZ_PAYOUT_SPARE));
                memcpy(prev, sighash, 32);
            }
            /* The distribution through the import: the same bytes and sighash. */
            CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_OK);
            CHECK(gz_tree_import_distribution(test_ctx(), &in, (const uint8_t(*)[34])SCRIPTS, END, ITX, sizeof ITX, &ilen, isig) == GZ_TREE_I_OK);
            CHECK(ilen == len && memcmp(ITX, TXBUF, len) == 0 && memcmp(isig, sighash, 32) == 0);
        }
}

static void b4_refusals_and_rules_off(void)
{
    gz_tree_build_in_t in;
    uint8_t txid[32], sighash[32], isig[32], s0[32];
    size_t len, ilen;
    d2_funded(4, 100, 100000, &in);
    payout_scripts(4);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    /* The T1-4 distribution at E: 253 vB, fee 26, bytes 236. */
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, s0) == GZ_PAYOUT_OK);
    CHECK(len == 236 && gz_tree_vsize(4) == 253);
    /* A payout script that is not a 34-byte P2TR (a P2WSH): refused by both. */
    SCRIPTS[2][0] = 0x00;
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_SCRIPT);
    CHECK(gz_tree_import_distribution(test_ctx(), &in, (const uint8_t(*)[34])SCRIPTS, END, ITX, sizeof ITX, &ilen, isig) == GZ_TREE_I_ARGUMENT);
    SCRIPTS[2][0] = 0x51; SCRIPTS[2][1] = 0x21;
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_SCRIPT);
    payout_scripts(4);
    /* Only the scripts of the payout's own members are read. */
    SCRIPTS[0][0] = 0x00;
    {
        const gz_payout_t *p = NULL;
        uint32_t i;
        for (i = 0; i < PAY.n; i++) if (PAY.p[i].first == 3) { p = &PAY.p[i]; break; }
        CHECK(p && gz_payout_tx(&PAY, p, (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_OK);
    }
    payout_scripts(4);
    /* A buffer one byte short; NULL arguments. */
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, 235, &len, txid, sighash) == GZ_PAYOUT_BUFFER);
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], NULL, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_ARGUMENT);
    CHECK(gz_payout_tx(NULL, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_ARGUMENT);
    /* The import refuses the distribution of an INTERIM build. */
    in.profile = GZ_TREE_PROFILE_INTERIM;
    CHECK(gz_tree_import_distribution(test_ctx(), &in, (const uint8_t(*)[34])SCRIPTS, END, ITX, sizeof ITX, &ilen, isig) == GZ_TREE_I_ARGUMENT);
    in.profile = GZ_TREE_PROFILE_D2;
    /* Rule off, the lock time: a distribution for E - 1 is another
     * transaction; a signature for it does not spend at E's sighash. */
    PAY.end_height = END - 1;
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &len, txid, sighash) == GZ_PAYOUT_OK);
    CHECK(memcmp(sighash, s0, 32) != 0);
    CHECK(gz_tree_import_distribution(test_ctx(), &in, (const uint8_t(*)[34])SCRIPTS, END, ITX, sizeof ITX, &ilen, isig) == GZ_TREE_I_OK);
    CHECK(memcmp(isig, s0, 32) == 0 && memcmp(isig, sighash, 32) != 0);
    PAY.end_height = END;
}

/* DESIGN-2-BUILD 1.2 and 1.3: the key each payout is signed under.
 * Its signers come from the tree, not from the payout: everyone for the
 * distribution; the members under the child kickoff a tree payout's output
 * feeds; the leaf's member for its channel and spare payouts; the host first
 * in every case. Its internal key is BIP 327's KeyAgg of the host then those
 * members in tree order (secp256k1's musig module, here); the tweak is BIP 86
 * (no script tree) except the spare's, whose script tree is the one leaf
 * <S_spare> CSV DROP <host> CHECKSIG; and that key tweaked is the key of the
 * output the payout spends, so these signers, and only they, can spend it. */
static void signer_keys(void)
{
    static const uint64_t RATES[2] = {100, 10000};
    static secp256k1_pubkey pks[GZ_TREE_MAX_MEMBERS + 1];
    const secp256k1_pubkey *ptrs[GZ_TREE_MAX_MEMBERS + 1];
    uint32_t n, i, j, k, first, count;
    size_t r;
    for (r = 0; r < 2; r++)
        for (n = 3; n <= 16; n++) {
            gz_tree_build_in_t in;
            uint32_t seen[5] = {0, 0, 0, 0, 0};
            d2_funded(n, RATES[r], 100000, &in);
            CHECK(gz_tree_payouts(&TREE, END, RATES[r], &PAY) == GZ_PAYOUT_OK);
            for (i = 0; i < PAY.n; i++) {
                const gz_payout_t *p = &PAY.p[i];
                secp256k1_xonly_pubkey agg, ik;
                secp256k1_pubkey tweaked;
                uint8_t want_internal[32], merkle[32], tw_in[64], want_tweak[32], q[32], script[34];
                int has_merkle = 0, parity;
                if (p->kind == GZ_PAYOUT_DISTRIBUTION) {
                    first = 0; count = n;
                } else if (p->kind == GZ_PAYOUT_TREE) {
                    for (j = 0; j < TREE.n_nodes; j++)
                        if (TREE.node[j].parent == p->node && TREE.node[j].parent_vout == p->vout) break;
                    CHECK(j < TREE.n_nodes);
                    if (j >= TREE.n_nodes) continue;
                    /* a fixed or leaf kickoff, or (the kickoff payout, B0-1) a one-member leaf transaction */
                    CHECK(TREE.node[j].kind == GZ_NODE_FIXED || TREE.node[j].kind == GZ_NODE_LEAF_KICKOFF
                          || (TREE.node[j].kind == GZ_NODE_LEAF_STATE && TREE.node[j].count == 1));
                    first = TREE.node[j].first; count = TREE.node[j].count;
                } else {
                    CHECK(TREE.node[p->node].kind == GZ_NODE_LEAF_STATE && TREE.node[p->node].count == 1);
                    first = TREE.node[p->node].first; count = 1;
                    if (p->kind == GZ_PAYOUT_SPARE) { csv_leaf(144, merkle); has_merkle = 1; }
                }
                seen[p->kind <= 4 ? p->kind : 0]++;
                /* who signs */
                CHECK(p->first == first && p->count == count);
                if (!secp256k1_ec_pubkey_parse(test_ctx(), &pks[0], HOST, 33)) abort();
                for (k = 0; k < count; k++)
                    if (!secp256k1_ec_pubkey_parse(test_ctx(), &pks[k + 1], MEMBERS[first + k], 33)) abort();
                for (k = 0; k <= count; k++) ptrs[k] = &pks[k];
                if (!secp256k1_musig_pubkey_agg(test_ctx(), NULL, &agg, NULL, ptrs, (size_t)count + 1)
                    || !secp256k1_xonly_pubkey_serialize(test_ctx(), want_internal, &agg))
                    abort();
                /* under which key */
                CHECK(memcmp(p->internal, want_internal, 32) == 0);
                CHECK(p->has_merkle == has_merkle);
                if (has_merkle) CHECK(memcmp(p->merkle, merkle, 32) == 0);
                memcpy(tw_in, want_internal, 32);
                memcpy(tw_in + 32, merkle, 32);
                if (!secp256k1_tagged_sha256(test_ctx(), want_tweak, (const unsigned char *)"TapTweak", 8, tw_in,
                                             has_merkle ? 64 : 32))
                    abort();
                CHECK(memcmp(p->tweak, want_tweak, 32) == 0);
                /* the key of the output it spends, and the script 1.2 gives that output */
                if (!secp256k1_xonly_pubkey_parse(test_ctx(), &ik, want_internal)
                    || !secp256k1_xonly_pubkey_tweak_add(test_ctx(), &tweaked, &ik, want_tweak)
                    || !secp256k1_xonly_pubkey_from_pubkey(test_ctx(), &agg, &parity, &tweaked)
                    || !secp256k1_xonly_pubkey_serialize(test_ctx(), q, &agg))
                    abort();
                CHECK(p->spent_script[0] == 0x51 && p->spent_script[1] == 0x20 && memcmp(p->spent_script + 2, q, 32) == 0);
                agg_script(first, count, has_merkle ? merkle : NULL, script);
                CHECK(memcmp(p->spent_script, script, 34) == 0);
                /* control: one signer fewer is another key */
                if (count > 1) {
                    if (!secp256k1_musig_pubkey_agg(test_ctx(), NULL, &agg, NULL, ptrs, (size_t)count)
                        || !secp256k1_xonly_pubkey_serialize(test_ctx(), q, &agg))
                        abort();
                    CHECK(memcmp(q, want_internal, 32) != 0);
                }
            }
            CHECK(seen[GZ_PAYOUT_DISTRIBUTION] == 1 && seen[GZ_PAYOUT_CHANNEL] == n && seen[GZ_PAYOUT_SPARE] == n);
        }
}

/* ------------------------------------------------ C4: the gate on the held set */

/* Built on tentative owner decisions (2026-12-07). DESIGN-2-BUILD.md 4.1
 * piece C4 (safety-rule.md 12, SR-9): the profile of a design-2 factory is
 * derived from what the member holds (its tree and its payouts, unsigned,
 * as the creation tier listed them) and passes only if the rules build
 * exactly that again. The held set below is member 2's of a T1-4 tree. */
#define C4_OWN 1u
#define C4_MAX (GZ_TREE_MAX_NODES + GZ_PAYOUT_MAX)
static uint8_t C4_BYTES[C4_MAX][64 + 43 * GZ_PAYOUT_MAX_MEMBERS];
static const uint8_t *C4_TX[C4_MAX];
static size_t C4_LEN[C4_MAX];
static size_t C4_N;
static gz_tree_t C4_T;
static gz_payouts_t C4_PS;
static uint8_t C4_SCR[GZ_TREE_MAX_MEMBERS][34];
static uint8_t C4_BUF[GZ_PAYOUT_TX_MAX];
static gz_tree_build_in_t C4_IN;
static gz_tree_participant_t C4_PARTS[GZ_TREE_MAX_MEMBERS + 1];

/* The held set of a T1-n tree at `rate`, every payout with `scripts` at lock time E. */
static void c4_hold(uint32_t n, uint64_t rate, uint32_t E, const uint8_t (*scripts)[34])
{
    uint32_t i;
    size_t len;
    uint8_t txid[32], sighash[32];
    d2_funded(n, rate, 100000, &C4_IN);
    CHECK(gz_tree_payouts(&TREE, E, rate, &PAY) == GZ_PAYOUT_OK);
    C4_N = 0;
    for (i = 0; i < TREE.n_nodes; i++, C4_N++) {
        memcpy(C4_BYTES[C4_N], TREE.node[i].tx, TREE.node[i].tx_len);
        C4_LEN[C4_N] = TREE.node[i].tx_len;
        C4_TX[C4_N] = C4_BYTES[C4_N];
    }
    for (i = 0; i < PAY.n; i++, C4_N++) {
        CHECK(gz_payout_tx(&PAY, &PAY.p[i], scripts, C4_BYTES[C4_N], sizeof C4_BYTES[C4_N], &len, txid, sighash)
              == GZ_PAYOUT_OK);
        C4_LEN[C4_N] = len;
        C4_TX[C4_N] = C4_BYTES[C4_N];
    }
    memcpy(C4_PARTS[0].factory_key, HOST, 33);
    for (i = 0; i < n; i++) memcpy(C4_PARTS[1 + i].factory_key, MEMBERS[i], 33);
}

static gz_tree_held_d2_t c4_input(void)
{
    gz_tree_held_d2_t h;
    memset(&h, 0, sizeof h);
    h.bi = &C4_IN;
    h.crypto = &CR;
    h.end_height = END;
    h.own = C4_OWN;
    h.own_script = SCRIPTS[C4_OWN];
    h.held_tx = C4_TX;
    h.held_len = C4_LEN;
    h.n_held = C4_N;
    h.t = &C4_T;
    h.ps = &C4_PS;
    h.scripts = C4_SCR;
    h.buf = C4_BUF;
    h.cap = sizeof C4_BUF;
    return h;
}

/* The profile from the held tree's bytes, the payouts verified by the held-set check. */
static gz_tree_profile_t c4_profile(gz_tree_held_d2_t *h)
{
    gz_tree_profile_in_t in;
    memset(&in, 0, sizeof in);
    in.t = &TREE;
    in.participants = C4_PARTS;
    in.n_participants = (size_t)TREE.n_members + 1;
    in.funding_txid = TREE.node[0].spent_txid;
    in.funding_vout = TREE.node[0].spent_vout;
    in.end_height = END;
    in.lstock_csv = 144;
    in.crypto = &CR;
    in.n_payouts = PAY.n;
    in.design2_payouts = gz_tree_held_d2_payouts;
    in.design2_ctx = h;
    return gz_tree_profile(&in);
}

/* One held byte changed, the check run, the byte put back. */
static int c4_with_byte(size_t item, size_t at)
{
    gz_tree_held_d2_t h = c4_input();
    int r;
    C4_BYTES[item][at] ^= 1;
    r = gz_tree_held_d2_check(&h);
    C4_BYTES[item][at] ^= 1;
    return r;
}

static void c4_held_set(void)
{
    gz_tree_held_d2_t h;
    uint8_t swapped[GZ_TREE_MAX_MEMBERS][34];
    uint32_t n;
    size_t i, t_nodes;
    for (n = 3; n <= 16; n += 13) {
        payout_scripts(n);
        c4_hold(n, 100, END, (const uint8_t(*)[34])SCRIPTS);
        t_nodes = TREE.n_nodes;
        h = c4_input();
        /* held exactly as built: passes, and the profile is design 2 */
        CHECK(gz_tree_held_d2_check(&h) == 1);
        CHECK(c4_profile(&h) == GZ_PROFILE_DESIGN2);
        CHECK(C4_N == t_nodes + PAY.n && PAY.n == 1 + (TREE.n_nodes - 1) + 2 * n);   /* the kickoff payouts too (B0-1) */
        /* every held transaction matters: a tree transaction, each payout, at
         * its lock time, its own output's amount and an anchor */
        CHECK(c4_with_byte(0, 10) == 0);
        CHECK(c4_with_byte(t_nodes - 1, C4_LEN[t_nodes - 1] - 5) == 0);
        for (i = t_nodes; i < C4_N; i++) {
            CHECK(c4_with_byte(i, C4_LEN[i] - 1) == 0);           /* lock time */
            CHECK(c4_with_byte(i, 42) == 0);                       /* nSequence */
            CHECK(c4_with_byte(i, 47) == 0);                       /* the first output's amount */
        }
        /* a held transaction with one byte more (the same bytes first): refused, the
         * tree's and a payout's; the length is part of what is compared */
        for (i = 0; i < C4_N; i += C4_N - 1) {
            C4_BYTES[i][C4_LEN[i]] = 0;
            C4_LEN[i]++;
            CHECK(gz_tree_held_d2_check(&h) == 0);
            C4_LEN[i]--;
        }
        /* control: the check reads the bytes it is given, the same ones again pass */
        CHECK(gz_tree_held_d2_check(&h) == 1);
        /* one payout fewer, or one more (the last held again), or two swapped */
        h.n_held = C4_N - 1;
        CHECK(gz_tree_held_d2_check(&h) == 0);
        h.n_held = C4_N;
        C4_TX[C4_N] = C4_TX[C4_N - 1]; C4_LEN[C4_N] = C4_LEN[C4_N - 1];
        h.n_held = C4_N + 1;
        CHECK(gz_tree_held_d2_check(&h) == 0);
        h.n_held = C4_N;
        C4_TX[t_nodes + 1] = C4_BYTES[t_nodes + 2]; C4_LEN[t_nodes + 1] = C4_LEN[t_nodes + 2];
        CHECK(gz_tree_held_d2_check(&h) == 0);
        C4_TX[t_nodes + 1] = C4_BYTES[t_nodes + 1]; C4_LEN[t_nodes + 1] = gz_payout_tx_len(&PAY.p[1]);
        CHECK(gz_tree_held_d2_check(&h) == 1);
        /* the member's own script: another member's position, or another script */
        h.own = 0;
        CHECK(gz_tree_held_d2_check(&h) == 0);
        h.own = C4_OWN;
        h.own_script = SCRIPTS[0];
        CHECK(gz_tree_held_d2_check(&h) == 0);
        h.own_script = SCRIPTS[C4_OWN];
        /* payouts signed with members 1 and 2's scripts swapped: consistent, but not this member's */
        memcpy(swapped, SCRIPTS, sizeof swapped);
        memcpy(swapped[0], SCRIPTS[1], 34); memcpy(swapped[1], SCRIPTS[0], 34);
        c4_hold(n, 100, END, (const uint8_t(*)[34])swapped);
        h = c4_input();
        CHECK(gz_tree_held_d2_check(&h) == 0);
        CHECK(c4_profile(&h) == GZ_PROFILE_UNKNOWN);
        /* payouts at lock time E - 1 held, checked at E */
        c4_hold(n, 100, END - 1, (const uint8_t(*)[34])SCRIPTS);
        h = c4_input();
        CHECK(gz_tree_held_d2_check(&h) == 0);
        /* the rules at another rate than the payouts were built at */
        c4_hold(n, 100, END, (const uint8_t(*)[34])SCRIPTS);
        h = c4_input();
        C4_IN.tree_feerate = 101;
        CHECK(gz_tree_held_d2_check(&h) == 0);
        C4_IN.tree_feerate = 100;
        CHECK(gz_tree_held_d2_check(&h) == 1);
        /* an INTERIM profile given as the rules: refused */
        C4_IN.profile = GZ_TREE_PROFILE_INTERIM;
        CHECK(gz_tree_held_d2_check(&h) == 0);
        C4_IN.profile = GZ_TREE_PROFILE_D2;
        /* the profile's tree is not the held one: refused by the adapter */
        TREE.node[1].tx[10] ^= 1;
        CHECK(gz_tree_held_d2_payouts(&h, &TREE) == 0);
        TREE.node[1].tx[10] ^= 1;
        CHECK(gz_tree_held_d2_payouts(&h, &TREE) == 1);
        CHECK(gz_tree_held_d2_payouts(NULL, &TREE) == 0 && gz_tree_held_d2_payouts(&h, NULL) == 0);
        h.cap = GZ_PAYOUT_TX_MAX - 1;
        CHECK(gz_tree_held_d2_check(&h) == 0);
        h.cap = sizeof C4_BUF;
        h.held_tx = NULL;
        CHECK(gz_tree_held_d2_check(&h) == 0);
    }
}

/* channel.md 19, SIM-CH-13, 14 and 22, at the gate (no channel engine
 * exists yet: the gate's answer is what such an engine acts on). Each asserts
 * what the member is credited. */
static void sim_ch_13_14_22(void)
{
    gz_tree_held_d2_t h;
    gz_tree_profile_t prof;
    gz_tree_profile_in_t in;
    payout_scripts(4);
    /* SIM-CH-13 and 22 (L1): an INTERIM factory, a payment toward the member
     * offered: refused, the balance stays 0; a 13th payment refused alike */
    {
        gz_tree_build_in_t bi;
        gz_tree_params_t prm;
        t1_inputs(4, GZ_TREE_PROFILE_INTERIM, &prm, &bi);
        CHECK(gz_tree_build(&bi, &CR, &INTERIM_TREE) == GZ_TREE_B_OK);
        memcpy(C4_PARTS[0].factory_key, HOST, 33);
        for (uint32_t i = 0; i < 4; i++) memcpy(C4_PARTS[1 + i].factory_key, MEMBERS[i], 33);
        memset(&in, 0, sizeof in);
        in.t = &INTERIM_TREE;
        in.participants = C4_PARTS;
        in.n_participants = 5;
        in.funding_txid = INTERIM_TREE.node[0].spent_txid;
        in.funding_vout = INTERIM_TREE.node[0].spent_vout;
        in.end_height = END;
        in.lstock_csv = 144;
        in.crypto = &CR;
        CHECK(gz_tree_zb_check(&in, 0, 50000, &prof) == GZ_ZB_REFUSED && prof == GZ_PROFILE_INTERIM);
        CHECK(gz_tree_zb_check(&in, 0, 1, &prof) == GZ_ZB_REFUSED);
        CHECK(gz_tree_zb_check(&in, 0, 0, &prof) == GZ_ZB_OK);           /* owed nothing stays nothing */
        /* the same tree with a payout verifier that would pass: still never credited */
        h = c4_input();
        in.n_payouts = 1;
        in.design2_payouts = gz_tree_held_d2_payouts;
        in.design2_ctx = &h;
        CHECK(gz_tree_zb_check(&in, 0, 50000, &prof) == GZ_ZB_REFUSED && prof == GZ_PROFILE_UNKNOWN);
    }
    /* a design-2 factory: credited */
    c4_hold(4, 100, END, (const uint8_t(*)[34])SCRIPTS);
    h = c4_input();
    memset(&in, 0, sizeof in);
    in.t = &TREE;
    in.participants = C4_PARTS;
    in.n_participants = 5;
    in.funding_txid = TREE.node[0].spent_txid;
    in.funding_vout = TREE.node[0].spent_vout;
    in.end_height = END;
    in.lstock_csv = 144;
    in.crypto = &CR;
    in.n_payouts = PAY.n;
    in.design2_payouts = gz_tree_held_d2_payouts;
    in.design2_ctx = &h;
    CHECK(gz_tree_zb_check(&in, 0, 30000, &prof) == GZ_ZB_OK && prof == GZ_PROFILE_DESIGN2);
    CHECK(gz_tree_zb_check(&in, 30000, 60000, &prof) == GZ_ZB_OK);
    /* rule switched off: no payout verifier, or no payouts held: not design 2, refused */
    in.design2_payouts = NULL;
    CHECK(gz_tree_zb_check(&in, 0, 30000, &prof) == GZ_ZB_REFUSED && prof == GZ_PROFILE_UNKNOWN);
    in.design2_payouts = gz_tree_held_d2_payouts;
    in.n_payouts = 0;
    CHECK(gz_tree_zb_check(&in, 0, 30000, &prof) == GZ_ZB_REFUSED);
    in.n_payouts = PAY.n;
    /* SIM-CH-14: the gate fails after a balance exists (one held payout's
     * amount corrupted): gate_failed, nothing more credited, and the owed
     * amount is never lowered (a lower one is refused too) */
    C4_BYTES[TREE.n_nodes + 1][47] ^= 1;
    CHECK(gz_tree_zb_check(&in, 30000, 60000, &prof) == GZ_ZB_GATE_FAILED && prof == GZ_PROFILE_UNKNOWN);
    CHECK(gz_tree_zb_check(&in, 30000, 30000, &prof) == GZ_ZB_GATE_FAILED);
    CHECK(gz_tree_zb_check(&in, 30000, 0, &prof) == GZ_ZB_GATE_FAILED);
    C4_BYTES[TREE.n_nodes + 1][47] ^= 1;
    CHECK(gz_tree_zb_check(&in, 30000, 60000, &prof) == GZ_ZB_OK && prof == GZ_PROFILE_DESIGN2);
}

/* B0-1: the kickoff payout (docs/design-2026-12/KICKOFF-PAYOUT.md, exit.md
 * 3.1, owner OD-1 (a)), classified by its child (INVERSION-PLACEMENT.md 6). */
static void b0_1_kickoff_payout(void)
{
    gz_tree_build_in_t in;
    gz_tree_node_t c;
    const gz_payout_t *kp, *ch, *sp;
    uint32_t m, leaf, ko;
    int32_t at;
    /* The classification: a relative lock of at most 1 block is fixed. */
    memset(&c, 0, sizeof c);
    c.count = 1;
    c.nsequence = 1;           CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 1);
    CHECK(gz_tree_payout_on_child(GZ_OUT_CHILD, &c) == 1);
    c.nsequence = 0;           CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 1);
    c.nsequence = 0xfffffffeu; CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 1);   /* bit 31: no lock */
    c.nsequence = 0x80000090u; CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 1);
    c.nsequence = 2;           CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 0);   /* above 1: none */
    CHECK(gz_tree_payout_on_child(GZ_OUT_CHILD, &c) == 0);
    c.nsequence = 144;         CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 0);
    c.nsequence = 0x00010001u; CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 1);   /* bits 16-21 ignored by BIP 68 */
    c.nsequence = 0x00400001u; CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 0);   /* time-based: not fixed */
    c.nsequence = 1;
    c.count = 2;               CHECK(gz_tree_payout_on_child(GZ_OUT_STATE, &c) == 0);   /* K = 2: the 1.1.0 blocker */
    CHECK(gz_tree_payout_on_child(GZ_OUT_CHILD, &c) == 1);                             /* an upper kickoff: any K */
    c.count = 1;
    CHECK(gz_tree_payout_on_child(GZ_OUT_CHANNEL, &c) == 0 && gz_tree_payout_on_child(GZ_OUT_LSTOCK, &c) == 0);
    CHECK(gz_tree_payout_on_child(GZ_OUT_ANCHOR, &c) == 0 && gz_tree_payout_on_child(GZ_OUT_STATE, NULL) == 0);
    /* The payout invariant, AC6's three vectors (rule 0) and rule 1's two. */
    CHECK(gz_payout_invariant_ok(200510, 200000));      /* case 1: K = 1 kickoff payout */
    CHECK(gz_payout_invariant_ok(201016, 200763));      /* case 2: the root output's payout */
    CHECK(!gz_payout_invariant_ok(200255, 274616));     /* case 3: K = 2 after a sale: refused */
    CHECK(gz_payout_invariant_ok(101056, 100546) && gz_payout_invariant_ok(101562, 101309));
    CHECK(gz_payout_invariant_ok(100546, 100546) && !gz_payout_invariant_ok(100545, 100546));
    /* "No payout when the child's lock is above 1": a leaf transaction with
     * nSequence 2 gets no kickoff payout; the builder refuses the whole tree
     * (no design-2 tree has such a child yet: 03's timed levels), so nothing
     * is signed on that output. */
    d2_funded(4, 100, 100000, &in);
    TREE.node[TREE.leaf_state[1]].nsequence = 2;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_NOT_D2 && PAY.n == 0);
    TREE.node[TREE.leaf_state[1]].nsequence = 144;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_NOT_D2 && PAY.n == 0);
    /* Rule 0 (the builder today), T1-4: each member's kickoff payout pays
     * 200,510 and the leaf transaction's state at E 200,000; the checker
     * accepts every member's path with it. */
    payout_scripts(4);
    d2_funded(4, 100, 100000, &in);
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK && PAY.n == 19);
    for (m = 0; m < 4; m++) {
        leaf = TREE.leaf_state[m];
        ko = (uint32_t)TREE.node[leaf].parent;
        kp = payout_of((int)ko, 0);
        ch = payout_of((int)leaf, 0);
        sp = payout_of((int)leaf, 1);
        CHECK(kp && ch && sp && kp->kind == GZ_PAYOUT_TREE && kp->first == m && kp->count == 1);
        if (!kp || !ch || !sp) return;
        CHECK(gz_payout_amount(&PAY, kp, m) == 200510);
        CHECK(gz_payout_amount(&PAY, ch, m) + gz_payout_amount(&PAY, sp, m) == 200000);
        CHECK(gz_payout_tx(&PAY, kp, (const uint8_t(*)[34])SCRIPTS, TXBUF, sizeof TXBUF, &(size_t){0}, ITX, ITX + 32)
              == GZ_PAYOUT_OK);
        CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])SCRIPTS, m, TXBUF, sizeof TXBUF, &at) == GZ_CHK_OK);
    }
    /* The invariant at the checker: the leaf transaction's spare raised by
     * 511 (the leaf kickoff's output unchanged), so its state at E pays
     * 200,511 against the kickoff payout's 200,510: refused at the leaf
     * kickoff; by 510 (200,510 against 200,510): accepted. */
    leaf = TREE.leaf_state[2];
    ko = (uint32_t)TREE.node[leaf].parent;
    TREE.node[leaf].out_amount[1] += 511;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(gz_payout_amount(&PAY, payout_of((int)ko, 0), 2) == 200510);
    CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])SCRIPTS, 2, TXBUF, sizeof TXBUF, &at)
          == GZ_CHK_C2_CAPACITY && at == (int32_t)ko);
    TREE.node[leaf].out_amount[1] -= 1;
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])SCRIPTS, 2, TXBUF, sizeof TXBUF, &at) == GZ_CHK_OK);
    /* Rule 1's amounts (#215 section 12; terms.md 4.2a T8), set into the
     * leaves of the same tree (the builder of rule 1 is B0-3's): the leaf
     * transaction pays 100,253 + 799 + 240 from 101,309, the leaf kickoff's
     * output. The kickoff payout pays 101,056 (fee 13, anchor 240), the
     * channel payout 100,000 and the spare payout 546: 101,056 >= 100,546. */
    d2_funded(4, 100, 100000, &in);
    for (m = 0; m < 4; m++) {
        gz_tree_node_t *st = &TREE.node[TREE.leaf_state[m]];
        st->out_amount[1] = 799;
        st->spent_amount = 101309;
        TREE.node[st->parent].out_amount[0] = 101309;
    }
    CHECK(gz_tree_payouts(&TREE, END, 100, &PAY) == GZ_PAYOUT_OK && PAY.n == 19);
    for (m = 0; m < 4; m++) {
        leaf = TREE.leaf_state[m];
        kp = payout_of(TREE.node[leaf].parent, 0);
        CHECK(kp && kp->spent_amount == 101309 && kp->fee == 13 && kp->anchor == 240);
        if (!kp) return;
        CHECK(gz_payout_amount(&PAY, kp, m) == 101056);
        CHECK(gz_payout_amount(&PAY, payout_of((int)leaf, 0), m) == 100000);
        CHECK(gz_payout_amount(&PAY, payout_of((int)leaf, 1), m) == 546);
        CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])SCRIPTS, m, TXBUF, sizeof TXBUF, &at) == GZ_CHK_OK);
    }
    /* At 1,000 and 10,000 sat/kvB (rule 0), the figures stated (revkpa N3): each leaf output the
     * channel plus P(R) = ceil(R x 125 / 1000) + 240 (terms.md 4.2), 100,365 (101,490 at 10,000); the
     * leaf kickoff's output with the leaf transaction's 167 vB (DESIGN-2-BUILD 1.4) and its anchor,
     * 2 x 100,365 + 167 + 240 = 201,137 (2 x 101,490 + 1,670 + 240 = 204,890); the kickoff payout less
     * its 124 vB and anchor, 201,137 - 124 - 240 = 200,773 (204,890 - 1,240 - 240 = 203,410). */
    for (m = 0; m < 2; m++) {
        static const uint64_t R[2] = {1000, 10000}, OUT[2] = {201137, 204890}, KP[2] = {200773, 203410};
        d2_funded(4, R[m], 100000, &in);
        CHECK(gz_tree_payouts(&TREE, END, R[m], &PAY) == GZ_PAYOUT_OK && PAY.n == 19);
        leaf = TREE.leaf_state[3];
        kp = payout_of(TREE.node[leaf].parent, 0);
        CHECK(TREE.node[TREE.node[leaf].parent].out_amount[0] == OUT[m]);
        CHECK(kp && kp->spent_amount == OUT[m] && gz_payout_amount(&PAY, kp, 3) == KP[m]);
    }
}

/* R-B0-2 (docs/full-scope/05-member-cap.md section 3, step 1): M2 counts the
 * creation round's items under design 2, the builder's tier exactly. */
static void b0_2_item_count(void)
{
    gz_terms_outer_t t;
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    uint32_t n;
    t1_terms(&t);
    /* Reconciled with the builder: every T1 size, 3 to 16 members, at three
     * rates: the count is the tree's transactions plus gz_tree_payouts' payouts. */
    for (n = 3; n <= 16; n++) {
        static const uint64_t RATES[3] = {100, 1000, 10000};
        for (size_t r = 0; r < 3; r++) {
            CHECK(gz_tree_params_profile(&t, n, GZ_TREE_PROFILE_D2, &p) == GZ_TREE_P_OK);
            d2_funded(n, RATES[r], 100000, &in);
            CHECK(gz_tree_payouts(&TREE, END, RATES[r], &PAY) == GZ_PAYOUT_OK);
            CHECK(gz_tree_node_count(&p) == TREE.n_nodes);
            CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == (uint32_t)TREE.n_nodes + PAY.n);
            CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 2u * TREE.n_nodes + 2u * n);
            CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_INTERIM) == TREE.n_nodes);
        }
    }
    /* T1-4: 11 transactions and 19 payouts (the distribution, 6 tree payouts,
     * 4 kickoff payouts, 4 channel and 4 spare payouts; 15 before B0-1), 30 items. */
    CHECK(gz_tree_params_profile(&t, 4, GZ_TREE_PROFILE_D2, &p) == GZ_TREE_P_OK);
    CHECK(gz_tree_node_count(&p) == 11 && gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 30);
    /* Shape [4] (T1 from 5 members; T = 3n - 3, items 8n - 6) at the signing
     * engine's 64 items (GZ_SIGN_MAX_ITEMS): 8 members (58 items) accepted,
     * 9 (66) refused, at the open as on receipt (both call this check). */
    t.target = 8; CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 64) == GZ_TERMS_OK);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 58) == GZ_TERMS_OK);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 57) == GZ_TERMS_E_TREE_SIZE);
    t.target = 9; CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 64) == GZ_TERMS_E_TREE_SIZE);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 66) == GZ_TERMS_OK);
    /* The first-written R-B0-2, "10 accepted, 11 refused" at 64, counted no
     * kickoff payout (2T + n: 64 and 71 items). With B0-1 they need 74 and 82. */
    t.target = 10; CHECK(gz_tree_params_profile(&t, 10, GZ_TREE_PROFILE_D2, &p) == GZ_TREE_P_OK);
    CHECK(gz_tree_node_count(&p) == 27 && 2u * 27u + 10u == 64u && gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 74);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 64) == GZ_TERMS_E_TREE_SIZE);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 74) == GZ_TERMS_OK);
    t.target = 11; CHECK(gz_tree_params_profile(&t, 11, GZ_TREE_PROFILE_D2, &p) == GZ_TREE_P_OK);
    CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 82);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 74) == GZ_TERMS_E_TREE_SIZE);
    /* INTERIM counts transactions only: 16 members, 45, fit 64; as design 2
     * (122 items) they do not. gz_terms_check_tree_size uses the profile a
     * member signs these terms under, INTERIM until a design-2 lobby profile
     * exists, so no real lobby's limit moves before then. */
    t.target = 16;
    CHECK(gz_tree_params(&t, 16, &p) == GZ_TREE_P_OK && gz_tree_node_count(&p) == 45);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_INTERIM, 64) == GZ_TERMS_OK);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_INTERIM, 44) == GZ_TERMS_E_TREE_SIZE);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 64) == GZ_TERMS_E_TREE_SIZE);
    CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 122) == GZ_TERMS_OK);
    CHECK(gz_tree_member_profile(&t) == GZ_TREE_PROFILE_INTERIM);
    /* U-1 (docs/notes/d2-open.md 2 items 1 and 3; B9-2): term 40 = 2 alone makes the profile D2, and a lobby
     * of term 40 counts its payouts against the item bound (B0-2) */
    t.tree_design = 2;
    CHECK(gz_tree_member_profile(&t) == GZ_TREE_PROFILE_D2 && gz_tree_member_profile(NULL) == GZ_TREE_PROFILE_INTERIM);
    CHECK(gz_terms_check_tree_size(&t, 64) == GZ_TERMS_E_TREE_SIZE && gz_terms_check_tree_size(&t, 122) == GZ_TERMS_OK);
    t.tree_design = 0;
    CHECK(gz_terms_check_tree_size(&t, 64) == GZ_TERMS_OK && gz_terms_check_tree_size(&t, 44) == GZ_TERMS_E_TREE_SIZE);
    CHECK(gz_terms_check_tree_items(NULL, GZ_TREE_PROFILE_D2, 64) == GZ_TERMS_E_ARGUMENT);
    t.target = 17; CHECK(gz_terms_check_tree_items(&t, GZ_TREE_PROFILE_D2, 1000) == GZ_TERMS_E_UNFUNDABLE);   /* no shape */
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
    b4_bytes();
    b4_refusals_and_rules_off();
    signer_keys();
    c4_held_set();
    sim_ch_13_14_22();
    b0_1_kickoff_payout();
    b0_2_item_count();
    return check_done();
}

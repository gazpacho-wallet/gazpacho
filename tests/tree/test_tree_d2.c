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

int main(void)
{
    gz_tree_secp_crypto(test_ctx(), &CR);
    b1_no_merkle_root();
    b1_end_height_ignored();
    return check_done();
}

/* host_sweep's checks behind the hold (docs/notes/signer.md 2.3; Slice 1.5,
 * P5, INTERIM), white box.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * gz_sg_sweep_hold keeps only the complete tree the signer rebuilt itself
 * from the factory's terms (review A of #155, H1), and core/tree builds only
 * INTERIM trees with real amounts. So the checks that stand behind that
 * rebuild cannot be reached through the public calls: the profile (check 2),
 * the 5% share and the dust limit (check 10), read_tree's own refusals of a
 * malformed tree, the factory key's self-check and the script number's sign
 * padding. They stay as defence in depth, and this test reaches them by
 * compiling the signer's sources in (as test_signer_ctime does) and putting
 * a changed tree straight through read_tree, the hold's last step. Every
 * refusal is checked for its reason and zeroed output, every accepted sweep
 * for its one output's value.
 *
 * usage: test_signer_sweep_raw */
#include "../signer.c"
#include "../sweep.c"
#include "gazpacho/tree_import.h"
#include "../../tests/tree/tree_test.h"
#include "sweep_tree.h"

#include <stdio.h>
#include <stdlib.h>

#define E_HEIGHT 1000u
#define BIG 8192

static int r_seed(void *c, uint8_t out[64])
{
    (void)c;
    for (int i = 0; i < 64; i++) out[i] = (uint8_t)i;
    return 1;
}
static uint8_t r_next;
static void r_fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)c; (void)purpose;
    for (size_t i = 0; i < len; i++) out[i] = r_next++;
}

static gz_signer_t *r_make(void)
{
    gz_sg_config_t c;
    gz_signer_t *sg = malloc(gz_signer_size());
    memset(&c, 0, sizeof c);
    c.secp = test_ctx();
    c.role = GZ_SG_ROLE_HOST;
    c.network = GZW_NET_SIGNET;
    c.epoch = 7;
    c.max_feerate = 1000;
    c.seed.seed = r_seed;
    c.random.fill = r_fill;
    CHECK(sg && gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
    return sg;
}
static void r_drop(gz_signer_t *sg) { gz_signer_wipe(sg); free(sg); }

static gz_sg_slot_t r_slot(void)
{
    gz_sg_slot_t s;
    for (int i = 0; i < 32; i++) s.scope[i] = (uint8_t)(0x40 + i);
    s.epoch = 7;
    s.key_index = 1;
    return s;
}

/* The hold's last step alone: read_tree on `t`, as if the rebuild had given it. */
static gz_sg_err_t r_hold(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_tree_t *t)
{
    sg_slot_t *s;
    sg_held_t *h = &sg->held[0];
    gz_sg_err_t e = named_slot(sg, slot, &s);
    if (e != GZ_SG_OK) return e;
    memset(h, 0, sizeof *h);
    e = read_tree(sg, s, t, h);
    if (e != GZ_SG_OK) {
        memset(h, 0, sizeof *h);
        return e;
    }
    h->slot = s->slot;
    h->pin = GZ_SG_SWEEP_NO_PIN;
    h->used = 1;
    return GZ_SG_OK;
}

static gz_tree_t TREE, ALT;
static uint8_t HOSTF[33];

static void r_patch(gz_tree_t *t, uint16_t i, uint32_t vout, uint64_t value, const uint8_t *script34)
{
    static gzt_tx tx;
    size_t len = 0;
    gz_tree_node_t *nd = &t->node[i];
    CHECK(gzt_tx_parse(nd->tx, nd->tx_len, &tx) == GZT_OK && vout < tx.n_out);
    tx.out[vout].value = value;
    if (script34) {
        tx.out[vout].script_len = 34;
        memcpy(tx.out[vout].script, script34, 34);
    }
    CHECK(gzt_tx_serialize(&tx, GZT_SER_NO_WITNESS, nd->tx, sizeof nd->tx, &len) == GZT_OK);
    nd->tx_len = (uint16_t)len;
    CHECK(gzt_tx_txid(&tx, nd->txid) == GZT_OK);
    nd->out_amount[vout] = value;
    if (script34) memcpy(nd->out_script[vout], script34, 34);
}

static gz_sg_sweep_in_t r_root(const gz_tree_t *t, uint32_t vout)
{
    gz_sg_sweep_in_t in;
    memcpy(in.txid, t->node[0].txid, 32);
    in.vout = vout;
    in.sequence = 0xfffffffdu;
    return in;
}
static gz_sg_sweep_in_t r_chan(const gz_tree_t *t)
{
    gz_sg_sweep_in_t in;
    memcpy(in.txid, t->node[t->leaf_state[0]].txid, 32);
    in.vout = 0;
    in.sequence = 0xfffffffdu;
    return in;
}

static int r_all0(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (p[i]) return 0;
    return 1;
}

/* A sweep refused for `want`, its output zeroed. */
static int r_refused(gz_signer_t *sg, const gz_sg_slot_t *sl, const gz_sg_sweep_in_t *in, size_t n, uint32_t lock,
                     uint64_t fee, gz_sg_err_t want)
{
    static uint8_t buf[BIG];
    size_t len = 7;
    memset(buf, 0xee, sizeof buf);
    gz_sg_err_t e = gz_sg_host_sweep(sg, sl, in, n, lock, 3, 4, fee, buf, sizeof buf, &len);
    int ok = e == want && len == 0 && r_all0(buf, sizeof buf);
    if (!ok) printf("  refusal: got %d, want %d\n", e, want);
    return ok;
}

/* A sweep signed: one output of `value`. */
static int r_value(gz_signer_t *sg, const gz_sg_slot_t *sl, const gz_sg_sweep_in_t *in, size_t n, uint32_t lock,
                   uint64_t fee, uint64_t value)
{
    static uint8_t buf[BIG];
    static gzt_tx tx;
    size_t len = 0;
    gz_sg_err_t e = gz_sg_host_sweep(sg, sl, in, n, lock, 3, 4, fee, buf, sizeof buf, &len);
    int ok = e == GZ_SG_OK && gzt_tx_parse(buf, len, &tx) == GZT_OK && tx.n_out == 1 && tx.out[0].value == value;
    if (!ok) printf("  sweep: got %d\n", e);
    return ok;
}

/* signer_sweep_refuses_design2_tree: a spare that pays a member on its key
 * path alone is a payout; nothing of that tree is signed, the host's own
 * leaves included. One tree input whose output does not carry the host's
 * leaf for that input's height; a tree of another host key. */
static void test_profile(void)
{
    gz_sg_slot_t sl = r_slot();
    gz_signer_t *sg = r_make();
    uint8_t c[33], member[33], spk[34], internal[32], q[32];
    gz_tree_crypto_t cr;
    uint16_t L = TREE.leaf_state[0];
    gz_sg_sweep_in_t in[1];
    CHECK(gz_sg_slot_add(sg, &sl, c, NULL) == GZ_SG_OK);
    /* the real tree, through the same path: INTERIM, signed */
    CHECK(r_hold(sg, &sl, &TREE) == GZ_SG_OK && sg->held[0].interim == 1);
    in[0] = r_root(&TREE, 0);
    CHECK(r_value(sg, &sl, in, 1, E_HEIGHT - 5, 60, TREE.node[0].out_amount[0] - 60));
    /* design 2: a payout on leaf 0's spare */
    test_pub("member 1 factory", member);
    gz_tree_secp_crypto(test_ctx(), &cr);
    CHECK(cr.agg_tweak(cr.ctx, member, NULL, 0, NULL, internal, q));
    spk[0] = 0x51; spk[1] = 0x20;
    memcpy(spk + 2, q, 32);
    ALT = TREE;
    r_patch(&ALT, L, 1, ALT.node[L].out_amount[1], spk);
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_OK && sg->held[0].interim == 0);
    in[0] = r_root(&ALT, 0);
    CHECK(r_refused(sg, &sl, in, 1, E_HEIGHT - 5, 60, GZ_SG_E_SWEEP_PROFILE));
    in[0] = r_chan(&ALT);
    CHECK(r_refused(sg, &sl, in, 1, ALT.node[L].cltv, 60, GZ_SG_E_SWEEP_PROFILE));
    /* a child whose cltv the bytes do not commit to */
    {
        uint16_t bad = 0, good = 0;
        for (uint16_t j = 1; j < TREE.n_nodes; j++)
            if (TREE.node[j].parent == 0) {
                if (!bad) bad = j;
                else if (!good) good = j;
            }
        CHECK(bad && good);
        ALT = TREE;
        ALT.node[bad].cltv += 1;
        CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_OK && sg->held[0].interim == 0);
        in[0] = r_root(&ALT, ALT.node[good].parent_vout);
        CHECK(r_refused(sg, &sl, in, 1, E_HEIGHT - 5, 60, GZ_SG_E_SWEEP_PROFILE));
    }
    /* a tree of another host key: no output is this slot's leaf */
    {
        static gz_tree_t other;
        static sweep_tree_in_t ow;
        uint8_t h2[33];
        test_pub("host", h2);
        CHECK(sweep_tree_build(&other, h2, 4, E_HEIGHT, NULL, 1, &ow));
        CHECK(r_hold(sg, &sl, &other) == GZ_SG_OK && sg->held[0].interim == 0);
        in[0] = r_root(&other, 0);
        CHECK(r_refused(sg, &sl, in, 1, E_HEIGHT - 5, 60, GZ_SG_E_SWEEP_PROFILE));
    }
    r_drop(sg);
}

/* read_tree's own refusals of a malformed tree */
static void test_shape(void)
{
    gz_sg_slot_t sl = r_slot();
    gz_signer_t *sg = r_make();
    uint8_t c[33];
    CHECK(gz_sg_slot_add(sg, &sl, c, NULL) == GZ_SG_OK);
    ALT = TREE;
    ALT.node[1].parent_vout = (uint8_t)(ALT.node[1].parent_vout + 1);   /* not its parent's output */
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG);
    /* moved onto the root's anchor, an output no other node spends: only the
     * check that the node's input is its parent's named output refuses it */
    ALT = TREE;
    ALT.node[1].parent_vout = (uint8_t)(TREE.node[0].n_out - 1u);
    CHECK(TREE.node[0].out_kind[TREE.node[0].n_out - 1] == GZ_OUT_ANCHOR);
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG && sg->held[0].used == 0);
    ALT = TREE;
    ALT.n_nodes = 0;
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG);
    ALT = TREE;
    ALT.node[0].parent = 0;
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG);
    ALT = TREE;
    ALT.node[2].parent = 2;                                             /* parents come first */
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG);
    ALT = TREE;
    ALT.node[0].tx[0] ^= 0xff;
    ALT.node[0].tx_len = 3;
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG);
    /* two tree transactions on one output */
    ALT = TREE;
    {
        uint16_t a = 0, b = 0;
        for (uint16_t j = 1; j < TREE.n_nodes; j++)
            if (TREE.node[j].parent == 0) {
                if (!a) a = j;
                else if (!b) b = j;
            }
        CHECK(a && b);
        ALT.node[b].parent_vout = ALT.node[a].parent_vout;
        CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_E_ARG);
    }
    r_drop(sg);
}

/* signer_sweep_refuses_fee_above_5pct, _output_below_dust: a channel of
 * 1,000 sat pays at most 50; one of 340 sat at most 10 (330 left) */
static void test_fee(void)
{
    gz_sg_slot_t sl = r_slot();
    gz_signer_t *sg = r_make();
    uint8_t c[33];
    uint16_t L = TREE.leaf_state[0];
    uint32_t h = TREE.node[L].cltv;
    gz_sg_sweep_in_t in[1];
    CHECK(gz_sg_slot_add(sg, &sl, c, NULL) == GZ_SG_OK);
    ALT = TREE;
    r_patch(&ALT, L, 0, 1000, NULL);
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_OK && sg->held[0].interim == 1);
    in[0] = r_chan(&ALT);
    CHECK(r_refused(sg, &sl, in, 1, h, 51, GZ_SG_E_FEE));
    CHECK(r_value(sg, &sl, in, 1, h, 50, 950));               /* the rate allows 51 and more */
    /* a fee above the value swept: refused, never a wrapped output */
    CHECK(r_refused(sg, &sl, in, 1, h, 1001, GZ_SG_E_FEE));
    CHECK(r_refused(sg, &sl, in, 1, h, UINT64_MAX / 100u + 1u, GZ_SG_E_FEE));
    ALT = TREE;
    r_patch(&ALT, L, 0, 340, NULL);
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_OK);
    in[0] = r_chan(&ALT);
    CHECK(r_refused(sg, &sl, in, 1, h, 11, GZ_SG_E_FEE));
    CHECK(r_value(sg, &sl, in, 1, h, 10, 330));
    ALT = TREE;
    r_patch(&ALT, L, 0, 329, NULL);
    CHECK(r_hold(sg, &sl, &ALT) == GZ_SG_OK);
    in[0] = r_chan(&ALT);
    CHECK(r_refused(sg, &sl, in, 1, h, 0, GZ_SG_E_FEE));
    r_drop(sg);
}

/* The factory key is derived again at signing and must be the slot's: a
 * slot whose recorded key differs signs nothing (GZ_SG_E_INTERNAL). */
static void test_key(void)
{
    gz_sg_slot_t sl = r_slot();
    gz_signer_t *sg = r_make();
    uint8_t c[33];
    gz_sg_sweep_in_t in[1] = {r_root(&TREE, 0)};
    sg_slot_t *s;
    CHECK(gz_sg_slot_add(sg, &sl, c, NULL) == GZ_SG_OK && r_hold(sg, &sl, &TREE) == GZ_SG_OK);
    s = sg_find(sg, sl.scope);
    CHECK(s != NULL);
    if (s) s->factory_pub[5] ^= 1;
    CHECK(r_refused(sg, &sl, in, 1, E_HEIGHT - 5, 60, GZ_SG_E_INTERNAL));
    r_drop(sg);
}

/* BIP 341's minimal script number: a top byte with bit 7 set gets a 0x00 */
static void test_scriptnum(void)
{
    static const struct { uint32_t v; uint8_t len; uint8_t b[6]; } V[] = {
        {0, 1, {0x00}}, {16, 1, {0x60}}, {17, 2, {0x01, 0x11}}, {127, 2, {0x01, 0x7f}},
        {128, 3, {0x02, 0x80, 0x00}}, {255, 3, {0x02, 0xff, 0x00}}, {995, 3, {0x02, 0xe3, 0x03}},
        {32768, 4, {0x03, 0x00, 0x80, 0x00}}, {500000095u, 5, {0x04, 0x5f, 0x65, 0xcd, 0x1d}},
        {0x80000000u, 6, {0x05, 0x00, 0x00, 0x00, 0x80, 0x00}},
    };
    for (size_t i = 0; i < sizeof V / sizeof V[0]; i++) {
        uint8_t out[6] = {0};
        size_t n = scriptnum(out, V[i].v);
        CHECK(n == V[i].len && memcmp(out, V[i].b, n) == 0);
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    {
        gz_signer_t *sg = r_make();
        gz_sg_slot_t sl = r_slot();
        uint8_t c[33];
        CHECK(gz_sg_slot_add(sg, &sl, c, HOSTF) == GZ_SG_OK);
        r_drop(sg);
    }
    {
        static sweep_tree_in_t w;
        CHECK(sweep_tree_build(&TREE, HOSTF, 4, E_HEIGHT, NULL, 1, &w));
    }
    printf("signer sweep raw: T1 tree of 4 members, %u transactions\n", (unsigned)TREE.n_nodes);
    test_profile();
    test_shape();
    test_fee();
    test_key();
    test_scriptnum();
    return check_done();
}

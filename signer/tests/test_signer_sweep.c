/* The host's timeout sweep, gz_sg_host_sweep (docs/notes/signer.md 2.3 and
 * 8; spec/exit.md 6.8). Slice 1.5, P5, INTERIM.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The tree is T1's, rebuilt by core/tree's rules (the same bytes the import
 * signs on regtest, tests/regtest/tree_regtest.c) with the signer's own
 * factory key as the host's. Every accepted sweep is checked for its
 * outcome against the test's own view of the tree and an independent
 * BIP 341 script-path sighash written here: the outpoints and sequences,
 * version 3, the lock time, one output paying the wallet's receive script
 * at the index (signer/tests/vectors.txt, from tools/signer-vectors.py), the
 * value swept minus the fee, and each 64-byte signature valid under the
 * host's factory key for the tree's own amounts and scripts only. Every
 * refusal is checked for its reason, every output zeroed and the signer's
 * bytes unchanged. signer/tests/sweep_regtest.py takes the same sweeps to a
 * real Bitcoin Core regtest node.
 *
 * usage: test_signer_sweep [VECTORS-FILE] */
#include "gazpacho/signer.h"
#include "gazpacho/tree_import.h"
#include "../../tests/tree/tree_test.h"
#include "sweep_tree.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#ifndef GZ_SIGNER_VECTORS
#define GZ_SIGNER_VECTORS "signer/tests/vectors.txt"
#endif

#define E_HEIGHT 1000u      /* the tree's end height: the root's outputs time out at E - 5 */
#define BIG 8192

/* ---- vectors (tools/signer-vectors.py) ---- */

typedef struct { char name[64]; char value[200]; } vec_t;
static vec_t vecs[96];
static int n_vecs;

static void load(const char *path)
{
    char line[300];
    FILE *f = fopen(path, "r");
    if (!f) { printf("FAIL cannot open %s\n", path); check_failures++; return; }
    while (fgets(line, sizeof line, f) && n_vecs < 96) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, "%63s %199s", vecs[n_vecs].name, vecs[n_vecs].value) == 2) n_vecs++;
    }
    fclose(f);
}

static const char *vget(const char *name)
{
    for (int i = 0; i < n_vecs; i++)
        if (strcmp(vecs[i].name, name) == 0) return vecs[i].value;
    printf("FAIL no vector %s\n", name);
    check_failures++;
    return "";
}

/* ---- the world ---- */

static uint8_t g_seed[64];
static int g_locked;
static int seed_fn(void *c, uint8_t out[64])
{
    (void)c;
    if (g_locked) return 0;
    memcpy(out, g_seed, 64);
    return 1;
}
static uint8_t g_next;
static void fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)c; (void)purpose;
    for (size_t i = 0; i < len; i++) out[i] = g_next++;
}

static gz_signer_t *make_with(gz_sg_role_t role, uint32_t epoch, uint64_t sweep_ceiling)
{
    gz_sg_config_t c;
    gz_signer_t *sg = malloc(gz_signer_size());
    memset(&c, 0, sizeof c);
    c.secp = test_ctx();
    c.role = role;
    c.network = GZW_NET_SIGNET;
    c.epoch = epoch;
    c.max_feerate = 1000;
    c.sweep_ceiling = sweep_ceiling;
    c.seed.seed = seed_fn;
    c.random.fill = fill;
    CHECK(sg && gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
    return sg;
}
static gz_signer_t *make(void) { return make_with(GZ_SG_ROLE_HOST, 7, 0); }
static void drop(gz_signer_t *sg) { gz_signer_wipe(sg); free(sg); }

static int all(const void *p, int byte, size_t n)
{
    const uint8_t *q = p;
    for (size_t i = 0; i < n; i++)
        if (q[i] != (uint8_t)byte) return 0;
    return 1;
}
static uint8_t *snap(const gz_signer_t *sg)
{
    uint8_t *s = malloc(gz_signer_size());
    memcpy(s, sg, gz_signer_size());
    return s;
}
static int same(const gz_signer_t *sg, uint8_t *s)
{
    int r = memcmp(sg, s, gz_signer_size()) == 0;
    free(s);
    return r;
}

static gz_sg_slot_t slot_of(uint8_t tag, uint32_t index)
{
    gz_sg_slot_t s;
    for (int i = 0; i < 32; i++) s.scope[i] = (uint8_t)(0x40 + i);
    s.scope[31] ^= tag;
    s.epoch = 7;
    s.key_index = index;
    return s;
}

/* ---- the tree ---- */

static gz_tree_t TREE, ALT;   /* T1, and a copy a test changes */
static uint8_t HOSTF[33];     /* the signer's factory key of slot (7, 1) */

static void build_tree(gz_tree_t *t, const uint8_t host[33], uint32_t n, uint32_t end)
{
    static sweep_tree_in_t w;
    CHECK(sweep_tree_build(t, host, n, end, NULL, 1, &w));
}

/* Change output `vout` of node `i` (its value, and its script when given),
 * re-serialise the node and give it its new txid. Only for nodes no other
 * node spends (a leaf transaction). */
static void patch_output(gz_tree_t *t, uint16_t i, uint32_t vout, uint64_t value, const uint8_t *script34)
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

/* The test's own view of an output of `t`: amount, script, and the host's
 * leaf it can be swept by (kind 1 CLTV, 2 CSV) with its lock and internal key. */
typedef struct { uint64_t amount; uint8_t script[34]; int kind; uint32_t lock; uint8_t internal[32]; } view_t;
static int view_of(const gz_tree_t *t, const gz_sg_sweep_in_t *in, view_t *v)
{
    memset(v, 0, sizeof *v);
    for (uint16_t i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        if (memcmp(nd->txid, in->txid, 32) != 0 || in->vout >= nd->n_out) continue;
        v->amount = nd->out_amount[in->vout];
        memcpy(v->script, nd->out_script[in->vout], 34);
        for (uint16_t j = 1; j < t->n_nodes; j++)
            if (t->node[j].parent == i && t->node[j].parent_vout == in->vout) {
                v->kind = 1;
                v->lock = t->node[j].cltv;
                memcpy(v->internal, t->node[j].internal, 32);
                return 1;
            }
        if (nd->kind == GZ_NODE_LEAF_STATE && in->vout < 2) {
            v->kind = in->vout == 0 ? 1 : 2;
            v->lock = in->vout == 0 ? nd->cltv : nd->lstock_csv;
            memcpy(v->internal, nd->internal, 32);
        }
        return 1;
    }
    return 0;
}

/* Inputs: the root's outputs (CLTV, E - 5), member 1's channel (CLTV) and spare (CSV). */
static gz_sg_sweep_in_t root_out(const gz_tree_t *t, uint32_t vout)
{
    gz_sg_sweep_in_t in;
    memcpy(in.txid, t->node[0].txid, 32);
    in.vout = vout;
    in.sequence = 0xfffffffdu;
    return in;
}
static uint16_t leaf0(const gz_tree_t *t) { return t->leaf_state[0]; }
static gz_sg_sweep_in_t chan_of(const gz_tree_t *t)
{
    gz_sg_sweep_in_t in;
    memcpy(in.txid, t->node[leaf0(t)].txid, 32);
    in.vout = 0;
    in.sequence = 0xfffffffdu;
    return in;
}
static gz_sg_sweep_in_t spare_of(const gz_tree_t *t)
{
    gz_sg_sweep_in_t in;
    memcpy(in.txid, t->node[leaf0(t)].txid, 32);
    in.vout = 1;
    in.sequence = t->node[leaf0(t)].lstock_csv;
    return in;
}
/* The number of the root's outputs that a tree transaction spends. */
static uint32_t root_children(const gz_tree_t *t)
{
    uint32_t n = 0;
    for (uint16_t j = 1; j < t->n_nodes; j++)
        if (t->node[j].parent == 0) n++;
    return n;
}

/* ---- an independent BIP 341 script-path sighash (hash type 0, ext_flag 1) ---- */

static void sha(const uint8_t *d, size_t n, uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, d, n);
    gz_sign_sha256_done(&s, out);
}
static void le(uint8_t *p, uint64_t v, int n)
{
    for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static void sighash(const gzt_tx *tx, const uint64_t *amounts, const uint8_t (*scripts)[34], uint32_t idx,
                    const uint8_t leafhash[32], uint8_t out[32])
{
    static uint8_t buf[64 * 64];
    uint8_t h[5][32], b[8];
    size_t at = 0;
    gz_sign_sha256_t s;
    for (uint32_t i = 0; i < tx->n_in; i++) { memcpy(buf + at, tx->in[i].prev_txid, 32); le(buf + at + 32, tx->in[i].prev_vout, 4); at += 36; }
    sha(buf, at, h[0]);
    at = 0;
    for (uint32_t i = 0; i < tx->n_in; i++) { le(buf + at, amounts[i], 8); at += 8; }
    sha(buf, at, h[1]);
    at = 0;
    for (uint32_t i = 0; i < tx->n_in; i++) { buf[at] = 34; memcpy(buf + at + 1, scripts[i], 34); at += 35; }
    sha(buf, at, h[2]);
    at = 0;
    for (uint32_t i = 0; i < tx->n_in; i++) { le(buf + at, tx->in[i].sequence, 4); at += 4; }
    sha(buf, at, h[3]);
    at = 0;
    for (uint32_t i = 0; i < tx->n_out; i++) {
        le(buf + at, tx->out[i].value, 8);
        buf[at + 8] = (uint8_t)tx->out[i].script_len;
        memcpy(buf + at + 9, tx->out[i].script, tx->out[i].script_len);
        at += 9 + tx->out[i].script_len;
    }
    sha(buf, at, h[4]);
    gz_sign_tagged_init(&s, "TapSighash");
    b[0] = 0x00; b[1] = 0x00;                        /* epoch, hash type SIGHASH_DEFAULT */
    gz_sign_sha256_write(&s, b, 2);
    le(b, tx->version, 4); gz_sign_sha256_write(&s, b, 4);
    le(b, tx->locktime, 4); gz_sign_sha256_write(&s, b, 4);
    for (int k = 0; k < 5; k++) gz_sign_sha256_write(&s, h[k], 32);
    b[0] = 0x02;                                     /* spend_type: ext_flag 1, no annex */
    gz_sign_sha256_write(&s, b, 1);
    le(b, idx, 4); gz_sign_sha256_write(&s, b, 4);
    gz_sign_sha256_write(&s, leafhash, 32);
    b[0] = 0x00; b[1] = b[2] = b[3] = b[4] = 0xff;   /* key_version 0, codesep_pos none */
    gz_sign_sha256_write(&s, b, 5);
    gz_sign_sha256_done(&s, out);
}

/* The host's leaf script, written out here: <v> CLTV|CSV DROP <key> CHECKSIG. */
static size_t leaf_script(int kind, uint32_t v, const uint8_t key33[33], uint8_t *out)
{
    size_t n = 0;
    uint8_t num[5];
    size_t k = 0;
    if (v <= 16) out[n++] = v ? (uint8_t)(0x50 + v) : 0;
    else {
        while (v) { num[k++] = (uint8_t)v; v >>= 8; }
        if (num[k - 1] & 0x80) num[k++] = 0;
        out[n++] = (uint8_t)k;
        memcpy(out + n, num, k);
        n += k;
    }
    out[n++] = kind == 2 ? 0xb2 : 0xb1;
    out[n++] = 0x75;
    out[n++] = 0x20;
    memcpy(out + n, key33 + 1, 32);
    n += 32;
    out[n++] = 0xac;
    return n;
}

/* BIP 341's leaf hash, leaf version 0xc0. */
static void tap_leaf(const uint8_t *script, size_t n, uint8_t out[32])
{
    uint8_t pre[2] = {0xc0, (uint8_t)n};
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "TapLeaf");
    gz_sign_sha256_write(&s, pre, 2);
    gz_sign_sha256_write(&s, script, n);
    gz_sign_sha256_done(&s, out);
}

/* ---- outcomes ---- */

static int dest_script(uint32_t index, uint8_t out[34])
{
    gzw_xprv m;
    gzw_bip86_output o;
    gzw_reason why;
    int ok = gzw_bip32_master(test_ctx(), g_seed, 64, &m, &why) &&
             gzw_bip86_output_from_master(test_ctx(), &m, GZW_NET_SIGNET, 0, 0, index, &o, &why);
    gzw_wipe(&m, sizeof m);
    if (ok) memcpy(out, o.script_pubkey, 34);
    return ok;
}

/* Every signature the suite gets back: 64 bytes, never 65 (signer_never_other_sighash). */
static int sigs_seen, sigs_64;

/* Sign, and check the outcome against `t`, the test's own view. Returns the
 * signed transaction's vsize, or 0. */
static uint64_t sweep_ok(gz_signer_t *sg, const gz_sg_slot_t *sl, const gz_tree_t *t, const gz_sg_sweep_in_t *in,
                         size_t n, uint32_t lock, uint32_t idx, uint32_t mark, uint64_t fee, gzt_tx *got)
{
    static uint8_t buf[BIG];
    static gzt_tx tx;
    uint64_t amounts[GZ_SG_SWEEP_MAX_IN], total = 0, weight = 0, vsize = 0;
    uint8_t scripts[GZ_SG_SWEEP_MAX_IN][34], dest[34], ls[64], lh[GZ_SG_SWEEP_MAX_IN][32], msg[32];
    size_t len = 0;
    int ok = 1;
    gz_sg_err_t e = gz_sg_host_sweep(sg, sl, in, n, lock, idx, mark, fee, buf, sizeof buf, &len);
    if (e != GZ_SG_OK) { printf("  sweep refused: %d\n", e); return 0; }
    ok = ok && len > 0 && gzt_tx_parse(buf, len, &tx) == GZT_OK;
    ok = ok && tx.version == 3 && tx.locktime == lock && tx.n_in == n && tx.n_out == 1;
    ok = ok && dest_script(idx, dest) && tx.out[0].script_len == 34 && memcmp(tx.out[0].script, dest, 34) == 0;
    for (size_t i = 0; ok && i < n; i++) {
        view_t v;
        const gzt_txin *ti = &tx.in[i];
        secp256k1_xonly_pubkey ik;
        uint8_t tweak[32];
        size_t sl_len;
        ok = view_of(t, &in[i], &v) && v.kind != 0;
        ok = ok && memcmp(ti->prev_txid, in[i].txid, 32) == 0 && ti->prev_vout == in[i].vout &&
             ti->sequence == in[i].sequence && ti->script_sig_len == 0 && ti->witness_count == 3;
        amounts[i] = v.amount;
        memcpy(scripts[i], v.script, 34);
        total += v.amount;
        /* the leaf: the host's own, as the tree commits to it */
        sl_len = leaf_script(v.kind, v.lock, HOSTF, ls);
        ok = ok && ti->witness[1].len == sl_len && memcmp(ti->witness[1].data, ls, sl_len) == 0;
        tap_leaf(ls, sl_len, lh[i]);
        {
            gz_sign_sha256_t s;
            gz_sign_tagged_init(&s, "TapTweak");
            gz_sign_sha256_write(&s, v.internal, 32);
            gz_sign_sha256_write(&s, lh[i], 32);
            gz_sign_sha256_done(&s, tweak);
        }
        /* the control block opens the tree's own output script */
        ok = ok && ti->witness[2].len == 33 && (ti->witness[2].data[0] & 0xfe) == 0xc0 &&
             memcmp(ti->witness[2].data + 1, v.internal, 32) == 0 &&
             secp256k1_xonly_pubkey_parse(test_ctx(), &ik, v.internal) &&
             secp256k1_xonly_pubkey_tweak_add_check(test_ctx(), v.script + 2, ti->witness[2].data[0] & 1, &ik, tweak);
        sigs_seen++;
        if (ti->witness[0].len == 64) sigs_64++;
        ok = ok && ti->witness[0].len == 64;
    }
    ok = ok && tx.out[0].value == total - fee;
    /* each signature: valid under the factory key, over the tree's amounts and scripts */
    for (size_t i = 0; ok && i < n; i++) {
        secp256k1_xonly_pubkey hk;
        sighash(&tx, amounts, (const uint8_t(*)[34])scripts, (uint32_t)i, lh[i], msg);
        ok = secp256k1_xonly_pubkey_parse(test_ctx(), &hk, HOSTF + 1) &&
             secp256k1_schnorrsig_verify(test_ctx(), tx.in[i].witness[0].data, msg, 32, &hk);
    }
    ok = ok && gzt_tx_weight(&tx, &weight, &vsize) == GZT_OK;
    if (!ok) { printf("  sweep outcome wrong\n"); return 0; }
    if (got) *got = tx;
    return vsize;
}

/* A refusal: its reason, `out` and `len` zeroed, the signer unchanged. */
static int refused(gz_signer_t *sg, const gz_sg_slot_t *sl, const gz_sg_sweep_in_t *in, size_t n, uint32_t lock,
                   uint32_t idx, uint32_t mark, uint64_t fee, gz_sg_err_t want)
{
    static uint8_t buf[BIG];
    uint8_t *before = snap(sg);
    size_t len = 77;
    memset(buf, 0xee, sizeof buf);
    gz_sg_err_t e = gz_sg_host_sweep(sg, sl, in, n, lock, idx, mark, fee, buf, sizeof buf, &len);
    int ok = e == want && all(buf, 0, sizeof buf) && len == 0;
    ok = same(sg, before) && ok;
    if (!ok) printf("  refusal: got %d, want %d\n", e, want);
    return ok;
}

/* A host signer with slot (7, 1) holding `t`. */
static gz_signer_t *holding(const gz_tree_t *t, gz_sg_slot_t *sl, uint32_t pin)
{
    gz_signer_t *sg = make();
    uint8_t c[33], f[33];
    *sl = slot_of(0, 1);
    CHECK(gz_sg_slot_add(sg, sl, c, f) == GZ_SG_OK && memcmp(f, HOSTF, 33) == 0);
    CHECK(gz_sg_sweep_hold(sg, sl, t, pin) == GZ_SG_OK);
    return sg;
}

/* ---- the tests, named as in signer.md 8 ---- */

static void test_setup(void)
{
    uint8_t want[33], b[64];
    CHECK(unhex(vget("host_factory_pub"), want, 33) == 33 && memcmp(HOSTF, want, 33) == 0);
    /* the leaves written out here are the independent vectors' */
    CHECK(eqhex(b, leaf_script(1, 995, HOSTF, b), vget("sweep_leaf_cltv_995")));
    CHECK(eqhex(b, leaf_script(2, 144, HOSTF, b), vget("sweep_leaf_csv_144")));
    CHECK(root_children(&TREE) >= 2 && TREE.node[1].cltv == E_HEIGHT - 5);
    CHECK(TREE.node[leaf0(&TREE)].kind == GZ_NODE_LEAF_STATE && TREE.node[leaf0(&TREE)].lstock_csv == 144);
    for (uint32_t i = 0; i < 3; i++) {
        uint8_t d[34];
        char name[64];
        snprintf(name, sizeof name, "sweep_dest_signet_%u", i == 0 ? 0u : i == 1 ? 3u : 22u);
        CHECK(dest_script(i == 0 ? 0 : i == 1 ? 3 : 22, d) && eqhex(d, 34, vget(name)));
    }
}

/* A valid sweep of every output of the root (signer_sweep_pays_own_script,
 * signer_sweep_is_version_3); then member 1's channel and spare together. */
static void test_valid(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[GZ_SG_SWEEP_MAX_IN];
    uint32_t n = 0, pin = 0;
    static gzt_tx tx;
    for (uint16_t j = 1; j < TREE.n_nodes; j++)
        if (TREE.node[j].parent == 0) in[n++] = root_out(&TREE, TREE.node[j].parent_vout);
    CHECK(gz_sg_sweep_pin(sg, &sl, &pin) == GZ_SG_OK && pin == GZ_SG_SWEEP_NO_PIN);
    uint64_t v = sweep_ok(sg, &sl, &TREE, in, n, E_HEIGHT - 5, 3, 4, 60, &tx);
    CHECK(v > 0);
    CHECK(tx.n_out == 1 && tx.version == 3);
    /* the first signature pinned the index */
    CHECK(gz_sg_sweep_pin(sg, &sl, &pin) == GZ_SG_OK && pin == 3);
    /* the same sweep again, at the ceiling on its own size (1,000 sat/kvB: one sat per vbyte) */
    CHECK(sweep_ok(sg, &sl, &TREE, in, n, E_HEIGHT - 5, 3, 4, v, NULL) == v);
    /* member 1's channel (CLTV at its leaf's height) and spare (CSV 144) in one sweep */
    {
        gz_sg_sweep_in_t two[2] = {chan_of(&TREE), spare_of(&TREE)};
        uint32_t h = TREE.node[leaf0(&TREE)].cltv;
        CHECK(h > 0 && h < E_HEIGHT - 5);
        CHECK(sweep_ok(sg, &sl, &TREE, two, 2, h, 3, 4, 60, &tx) > 0);
        CHECK(tx.in[1].sequence == 144 && tx.in[1].witness[1].data[tx.in[1].witness[1].len - 36] == 0xb2);
        /* the spare alone: lock time 0 */
        CHECK(sweep_ok(sg, &sl, &TREE, two + 1, 1, 0, 3, 4, 60, NULL) > 0);
        CHECK(refused(sg, &sl, two + 1, 1, 1, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));
    }
    /* a deeper tree input: a node below the root's children */
    for (uint16_t j = 1; j < TREE.n_nodes; j++) {
        const gz_tree_node_t *nd = &TREE.node[j];
        if (nd->parent <= 0) continue;
        gz_sg_sweep_in_t one;
        memcpy(one.txid, TREE.node[nd->parent].txid, 32);
        one.vout = nd->parent_vout;
        one.sequence = 0xfffffffeu;
        CHECK(sweep_ok(sg, &sl, &TREE, &one, 1, nd->cltv, 3, 4, 60, NULL) > 0);
        break;
    }
    drop(sg);
}

/* signer_sweep_amounts_from_own_tree: the caller names no amount; each
 * signature verifies only over the tree's amounts. */
static void test_amounts(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[2] = {root_out(&TREE, 0), root_out(&TREE, 1)};
    static gzt_tx tx;
    uint64_t amounts[2];
    uint8_t scripts[2][34], ls[64], lh[32], msg[32];
    secp256k1_xonly_pubkey hk;
    view_t v;
    CHECK(sweep_ok(sg, &sl, &TREE, in, 2, E_HEIGHT - 5, 3, 4, 60, &tx) > 0);
    for (int i = 0; i < 2; i++) {
        CHECK(view_of(&TREE, &in[i], &v));
        amounts[i] = v.amount;
        memcpy(scripts[i], v.script, 34);
    }
    tap_leaf(ls, leaf_script(1, E_HEIGHT - 5, HOSTF, ls), lh);
    CHECK(secp256k1_xonly_pubkey_parse(test_ctx(), &hk, HOSTF + 1));
    sighash(&tx, amounts, (const uint8_t(*)[34])scripts, 0, lh, msg);
    CHECK(secp256k1_schnorrsig_verify(test_ctx(), tx.in[0].witness[0].data, msg, 32, &hk));
    amounts[1] += 1;   /* a program-side amount one satoshi off */
    sighash(&tx, amounts, (const uint8_t(*)[34])scripts, 0, lh, msg);
    CHECK(!secp256k1_schnorrsig_verify(test_ctx(), tx.in[0].witness[0].data, msg, 32, &hk));
    drop(sg);
}

/* signer_sweep_refuses_foreign_input; no tree held */
static void test_tree(void)
{
    gz_sg_slot_t sl, other = slot_of(1, 3);
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[2] = {root_out(&TREE, 0), root_out(&TREE, 0)};
    uint8_t c[33];
    in[1].txid[0] ^= 1;                              /* not an output of the held tree */
    CHECK(refused(sg, &sl, in, 2, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_TREE));
    in[1] = root_out(&TREE, 0);
    in[1].vout = 40;                                 /* past the root's outputs */
    CHECK(refused(sg, &sl, in, 2, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_TREE));
    /* the funding outpoint is the tree's input, not its output */
    memcpy(in[1].txid, TREE.node[0].spent_txid, 32);
    in[1].vout = TREE.node[0].spent_vout;
    CHECK(refused(sg, &sl, in, 2, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_TREE));
    /* a slot with no tree held: never a tree the caller supplies */
    CHECK(gz_sg_slot_add(sg, &other, c, NULL) == GZ_SG_OK);
    CHECK(refused(sg, &other, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_TREE));
    {
        uint32_t pin = 7;
        CHECK(gz_sg_sweep_pin(sg, &other, &pin) == GZ_SG_E_SWEEP_TREE && pin == GZ_SG_SWEEP_NO_PIN);
    }
    drop(sg);
}

/* signer_sweep_refuses_design2_tree: a spare that pays a member on its key
 * path alone is a payout; the profile is not INTERIM, and nothing of that
 * tree is signed, the host's own leaves included. */
static void test_profile(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg;
    uint8_t member[33], spk[34], ok_out[32];
    gz_tree_crypto_t cr;
    uint16_t L = leaf0(&TREE);
    gz_sg_sweep_in_t in[1];
    test_pub("member 1 factory", member);
    gz_tree_secp_crypto(test_ctx(), &cr);
    {
        uint8_t internal[32];
        CHECK(cr.agg_tweak(cr.ctx, member, NULL, 0, NULL, internal, ok_out));
    }
    spk[0] = 0x51; spk[1] = 0x20;
    memcpy(spk + 2, ok_out, 32);
    ALT = TREE;
    patch_output(&ALT, L, 1, ALT.node[L].out_amount[1], spk);
    sg = holding(&ALT, &sl, GZ_SG_SWEEP_NO_PIN);
    in[0] = root_out(&ALT, 0);
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_PROFILE));
    in[0] = chan_of(&ALT);
    CHECK(refused(sg, &sl, in, 1, ALT.node[L].cltv, 3, 4, 60, GZ_SG_E_SWEEP_PROFILE));
    drop(sg);
    /* one tree input below the root whose output does not carry the host's
     * leaf for that input's height (the struct says another cltv than the
     * bytes commit to): every other output is still refused */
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
        sg = holding(&ALT, &sl, GZ_SG_SWEEP_NO_PIN);
        in[0] = root_out(&ALT, ALT.node[good].parent_vout);
        CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_PROFILE));
        drop(sg);
    }
    /* a tree of another host key */
    {
        static gz_tree_t other;
        uint8_t h2[33];
        test_pub("host", h2);
        build_tree(&other, h2, 4, E_HEIGHT);
        sg = holding(&other, &sl, GZ_SG_SWEEP_NO_PIN);
        in[0] = root_out(&other, 0);
        CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_PROFILE));
        drop(sg);
    }
    /* a tree whose end height is 0 has no timeout leaf at all (cltv 0) */
    {
        static gz_tree_t none;
        build_tree(&none, HOSTF, 4, 0);
        CHECK(none.node[1].cltv == 0);
        sg = holding(&none, &sl, GZ_SG_SWEEP_NO_PIN);
        in[0] = root_out(&none, 0);
        CHECK(refused(sg, &sl, in, 1, 0, 3, 4, 60, GZ_SG_E_SWEEP_PROFILE));
        drop(sg);
    }
}

/* signer_sweep_refuses_other_leaf: an anchor is an output of the held tree,
 * but no host leaf spends it */
static void test_leaf(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[2] = {root_out(&TREE, 0), root_out(&TREE, TREE.node[0].n_out - 1u)};
    CHECK(TREE.node[0].out_kind[TREE.node[0].n_out - 1] == GZ_OUT_ANCHOR);
    CHECK(refused(sg, &sl, in, 2, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_LEAF));
    in[1] = chan_of(&TREE);
    in[1].vout = 2;                                  /* the leaf transaction's anchor */
    CHECK(refused(sg, &sl, in + 1, 1, 0, 3, 4, 60, GZ_SG_E_SWEEP_LEAF));
    drop(sg);
}

/* signer_sweep_refuses_duplicate, signer_sweep_refuses_33, and none */
static void test_inputs(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[33];
    in[0] = root_out(&TREE, 0);
    in[1] = root_out(&TREE, 1);
    in[2] = root_out(&TREE, 0);
    CHECK(refused(sg, &sl, in, 3, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_ARG));
    in[2].sequence = 0xfffffffeu;                    /* the same outpoint with another sequence */
    CHECK(refused(sg, &sl, in, 3, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_ARG));
    for (int i = 0; i < 33; i++) {
        in[i] = root_out(&TREE, 0);
        in[i].txid[1] = (uint8_t)i;                  /* 33 distinct outpoints */
    }
    CHECK(refused(sg, &sl, in, 33, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_ARG));
    CHECK(refused(sg, &sl, in, 0, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_ARG));
    drop(sg);
}

/* signer_sweep_seq_vectors */
static void test_seq(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[2] = {chan_of(&TREE), spare_of(&TREE)};
    uint32_t h = TREE.node[leaf0(&TREE)].cltv;
    in[0].sequence = 0x7ffffffdu;
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_SEQ));
    in[0].sequence = 0xffffffffu;
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_SEQ));
    in[0].sequence = 0;
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_SEQ));
    in[0].sequence = 0xfffffffdu;
    in[1].sequence = 143;
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_SEQ));
    in[1].sequence = 145;
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_SEQ));
    in[1].sequence = 0xfffffffdu;
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_SEQ));
    in[1].sequence = 144;
    CHECK(sweep_ok(sg, &sl, &TREE, in, 2, h, 3, 4, 60, NULL) > 0);
    in[0].sequence = 0x80000000u;                    /* the lowest with bit 31 set */
    CHECK(sweep_ok(sg, &sl, &TREE, in, 2, h, 3, 4, 60, NULL) > 0);
    in[0].sequence = 0xfffffffeu;
    CHECK(sweep_ok(sg, &sl, &TREE, in, 2, h, 3, 4, 60, NULL) > 0);
    drop(sg);
}

/* signer_sweep_refuses_lock_low, _lock_high, _lock_time_based */
static void test_lock(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[2] = {root_out(&TREE, 0), chan_of(&TREE)};
    uint32_t h = TREE.node[leaf0(&TREE)].cltv;
    CHECK(refused(sg, &sl, in, 2, E_HEIGHT - 6, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));
    CHECK(refused(sg, &sl, in, 2, h, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));     /* the smaller cltv */
    CHECK(refused(sg, &sl, in, 2, E_HEIGHT - 4, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));
    CHECK(refused(sg, &sl, in, 2, 0, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));
    CHECK(refused(sg, &sl, in, 2, 500000001u, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));
    CHECK(sweep_ok(sg, &sl, &TREE, in, 2, E_HEIGHT - 5, 3, 4, 60, NULL) > 0);
    drop(sg);
    /* a tree whose heights are past 500,000,000: its lock time would be a time */
    {
        static gz_tree_t late;
        build_tree(&late, HOSTF, 4, 500000100u);
        sg = holding(&late, &sl, GZ_SG_SWEEP_NO_PIN);
        in[0] = root_out(&late, 0);
        CHECK(late.node[1].cltv == 500000095u);
        CHECK(refused(sg, &sl, in, 1, 500000095u, 3, 4, 60, GZ_SG_E_SWEEP_LOCK));
        drop(sg);
    }
}

/* signer_sweep_refuses_index_at_mark (D38: the reported mark + 20),
 * signer_sweep_refuses_second_index */
static void test_dest(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[1] = {root_out(&TREE, 0)};
    uint32_t pin = 0;
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 24, 4, 60, GZ_SG_E_SWEEP_DEST));   /* at the cap */
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 25, 4, 60, GZ_SG_E_SWEEP_DEST));
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 0x80000000u, 0xfffffff0u, 300, GZ_SG_E_SWEEP_DEST));
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 20, 0, 60, GZ_SG_E_SWEEP_DEST));
    /* just below the cap: admitted, pinned; the destination is index 23's script */
    CHECK(sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 23, 4, 60, NULL) > 0);
    CHECK(gz_sg_sweep_pin(sg, &sl, &pin) == GZ_SG_OK && pin == 23);
    /* the pin holds: any other index is refused, a lower one too */
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SWEEP_DEST));
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 22, 100, 60, GZ_SG_E_SWEEP_DEST));
    /* and the bound still applies to the pinned index */
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 23, 3, 60, GZ_SG_E_SWEEP_DEST));
    CHECK(sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 23, 4, 60, NULL) > 0);
    drop(sg);
    /* at a mark of 0 the first 20 indexes are admitted */
    sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    CHECK(sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 19, 0, 60, NULL) > 0);
    drop(sg);
}

/* signer_sweep_pin_survives_restart: the program journals the index and
 * holds the tree again with it after a restart */
static void test_restart(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[1] = {root_out(&TREE, 0)};
    uint32_t pin = 0;
    CHECK(sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 5, 4, 60, NULL) > 0);
    CHECK(gz_sg_sweep_pin(sg, &sl, &pin) == GZ_SG_OK && pin == 5);
    drop(sg);                                        /* the restart */
    sg = holding(&TREE, &sl, pin);
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 6, 10, 60, GZ_SG_E_SWEEP_DEST));
    CHECK(sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 5, 4, 60, NULL) > 0);
    drop(sg);
    /* a pin is an index below 2^31 */
    sg = make();
    {
        uint8_t c[33];
        CHECK(gz_sg_slot_add(sg, &sl, c, NULL) == GZ_SG_OK);
        uint8_t *before = snap(sg);
        CHECK(gz_sg_sweep_hold(sg, &sl, &TREE, 0x80000000u) == GZ_SG_E_ARG);
        CHECK(same(sg, before));
    }
    drop(sg);
}

/* signer_sweep_refuses_rate_above_ceiling, _fee_above_5pct, _output_below_dust */
static void test_fee(void)
{
    gz_sg_slot_t sl;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[1] = {root_out(&TREE, 0)};
    uint64_t v = sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 3, 4, 0, NULL);
    CHECK(v > 100 && v < 200);
    /* the default ceiling, 1,000 sat/kvB: v sat on v vbytes, and not one more */
    CHECK(sweep_ok(sg, &sl, &TREE, in, 1, E_HEIGHT - 5, 3, 4, v, NULL) == v);
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, v + 1, GZ_SG_E_FEE));
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, UINT64_MAX, GZ_SG_E_FEE));
    drop(sg);
    /* the signer's own setting, never the caller's: at 100 sat/kvB, ceil(v / 10) */
    {
        gz_signer_t *low = make_with(GZ_SG_ROLE_HOST, 7, 100);
        uint8_t c[33];
        CHECK(gz_sg_slot_add(low, &sl, c, NULL) == GZ_SG_OK && gz_sg_sweep_hold(low, &sl, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_OK);
        CHECK(sweep_ok(low, &sl, &TREE, in, 1, E_HEIGHT - 5, 3, 4, (v + 9) / 10, NULL) == v);
        CHECK(refused(low, &sl, in, 1, E_HEIGHT - 5, 3, 4, (v + 9) / 10 + 1, GZ_SG_E_FEE));
        drop(low);
    }
    /* 5%: a channel of 1,000 sat (a changed copy of the tree) pays at most 50 */
    {
        uint16_t L = leaf0(&TREE);
        gz_sg_sweep_in_t c[1];
        uint32_t h = TREE.node[L].cltv;
        ALT = TREE;
        patch_output(&ALT, L, 0, 1000, NULL);
        sg = holding(&ALT, &sl, GZ_SG_SWEEP_NO_PIN);
        c[0] = chan_of(&ALT);
        CHECK(refused(sg, &sl, c, 1, h, 3, 4, 51, GZ_SG_E_FEE));
        CHECK(sweep_ok(sg, &sl, &ALT, c, 1, h, 3, 4, 50, NULL) > 50);   /* the rate allows 51 and more */
        drop(sg);
        /* the dust limit: 340 sat less 11 is 329 */
        ALT = TREE;
        patch_output(&ALT, L, 0, 340, NULL);
        sg = holding(&ALT, &sl, GZ_SG_SWEEP_NO_PIN);
        c[0] = chan_of(&ALT);
        CHECK(refused(sg, &sl, c, 1, h, 3, 4, 11, GZ_SG_E_FEE));
        CHECK(sweep_ok(sg, &sl, &ALT, c, 1, h, 3, 4, 10, NULL) > 0);
        drop(sg);
        /* below the dust limit even at no fee */
        ALT = TREE;
        patch_output(&ALT, L, 0, 329, NULL);
        sg = holding(&ALT, &sl, GZ_SG_SWEEP_NO_PIN);
        c[0] = chan_of(&ALT);
        CHECK(refused(sg, &sl, c, 1, h, 3, 4, 0, GZ_SG_E_FEE));
        drop(sg);
    }
}

/* the caller, the role, the epoch, the slot, the seed, the buffer */
static void test_args(void)
{
    gz_sg_slot_t sl, bad;
    gz_signer_t *sg = holding(&TREE, &sl, GZ_SG_SWEEP_NO_PIN);
    gz_sg_sweep_in_t in[1] = {root_out(&TREE, 0)};
    static uint8_t buf[BIG];
    size_t len = 9;
    CHECK(gz_sg_host_sweep(NULL, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, buf, sizeof buf, &len) == GZ_SG_E_ARG && len == 0);
    CHECK(refused(sg, NULL, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_ARG));
    CHECK(refused(sg, &sl, NULL, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_ARG));
    len = 9;
    memset(buf, 0xee, 64);
    CHECK(gz_sg_host_sweep(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, buf, 64, NULL) == GZ_SG_E_ARG && all(buf, 0, 64));
    bad = sl;
    bad.epoch = 6;
    CHECK(refused(sg, &bad, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_EPOCH));
    bad = sl;
    bad.key_index = 3;                               /* the scope's slot, another key */
    CHECK(refused(sg, &bad, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SLOT));
    bad = slot_of(9, 1);
    CHECK(refused(sg, &bad, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_SLOT));
    /* a buffer too small: refused, zeroed, nothing pinned */
    {
        uint8_t *before = snap(sg);
        len = 9;
        memset(buf, 0xee, sizeof buf);
        CHECK(gz_sg_host_sweep(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, buf, 100, &len) == GZ_SG_E_ARG);
        CHECK(all(buf, 0, 100) && len == 0 && same(sg, before));
    }
    /* locked: no seed, no destination, no key */
    g_locked = 1;
    CHECK(refused(sg, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_NO_SEED));
    g_locked = 0;
    drop(sg);
    /* the sweep ceiling is the signer's setting, bounded like max_feerate */
    {
        gz_sg_config_t c;
        gz_signer_t *x = malloc(gz_signer_size());
        memset(&c, 0, sizeof c);
        c.secp = test_ctx();
        c.role = GZ_SG_ROLE_HOST;
        c.network = GZW_NET_SIGNET;
        c.epoch = 7;
        c.max_feerate = 1000;
        c.seed.seed = seed_fn;
        c.random.fill = fill;
        c.sweep_ceiling = GZ_SG_FEERATE_HARD_MAX + 1;
        CHECK(gz_signer_init(x, gz_signer_size(), &c) == GZ_SG_E_ARG);
        c.sweep_ceiling = GZ_SG_FEERATE_HARD_MAX;
        CHECK(gz_signer_init(x, gz_signer_size(), &c) == GZ_SG_OK);
        drop(x);
    }
    /* a member signs no sweep and holds no tree */
    {
        gz_signer_t *m = make_with(GZ_SG_ROLE_MEMBER, 7, 0);
        uint8_t c[33];
        uint32_t pin;
        CHECK(gz_sg_slot_add(m, &sl, c, NULL) == GZ_SG_OK);
        CHECK(gz_sg_sweep_hold(m, &sl, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_KIND);
        CHECK(refused(m, &sl, in, 1, E_HEIGHT - 5, 3, 4, 60, GZ_SG_E_KIND));
        CHECK(gz_sg_sweep_pin(m, &sl, &pin) == GZ_SG_E_KIND);
        drop(m);
    }
}

/* gz_sg_sweep_hold's own refusals, and slot_drop */
static void test_hold(void)
{
    gz_sg_slot_t sl = slot_of(0, 1), s2;
    gz_signer_t *sg = make();
    uint8_t c[33], *before;
    CHECK(gz_sg_sweep_hold(sg, &sl, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_SLOT);   /* no slot yet */
    CHECK(gz_sg_slot_add(sg, &sl, c, NULL) == GZ_SG_OK);
    CHECK(gz_sg_sweep_hold(sg, &sl, NULL, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_ARG);
    s2 = sl;
    s2.epoch = 8;
    CHECK(gz_sg_sweep_hold(sg, &s2, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_EPOCH);
    /* malformed: a node that does not spend its parent's output */
    ALT = TREE;
    ALT.node[1].parent_vout = (uint8_t)(ALT.node[1].parent_vout + 1);
    before = snap(sg);
    CHECK(gz_sg_sweep_hold(sg, &sl, &ALT, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_ARG && same(sg, before));
    ALT = TREE;
    ALT.n_nodes = 0;
    CHECK(gz_sg_sweep_hold(sg, &sl, &ALT, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_ARG);
    ALT = TREE;
    ALT.node[0].parent = 0;
    CHECK(gz_sg_sweep_hold(sg, &sl, &ALT, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_ARG);
    ALT = TREE;
    ALT.node[2].parent = 2;                          /* parents come first */
    CHECK(gz_sg_sweep_hold(sg, &sl, &ALT, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_ARG);
    ALT = TREE;
    ALT.node[0].tx[0] ^= 0xff;                       /* the bytes, not the struct, give the txid */
    ALT.node[0].tx_len = 3;
    CHECK(gz_sg_sweep_hold(sg, &sl, &ALT, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_ARG);
    /* one tree per scope (C10) */
    CHECK(gz_sg_sweep_hold(sg, &sl, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_OK);
    before = snap(sg);
    CHECK(gz_sg_sweep_hold(sg, &sl, &TREE, 3) == GZ_SG_E_SWEEP_TREE && same(sg, before));
    /* room for GZ_SG_SWEEP_MAX_TREES */
    for (uint32_t i = 1; i < GZ_SG_SWEEP_MAX_TREES; i++) {
        s2 = slot_of((uint8_t)i, 2 * i + 1);
        CHECK(gz_sg_slot_add(sg, &s2, c, NULL) == GZ_SG_OK && gz_sg_sweep_hold(sg, &s2, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_OK);
    }
    s2 = slot_of(0x30, 99);
    CHECK(gz_sg_slot_add(sg, &s2, c, NULL) == GZ_SG_OK);
    before = snap(sg);
    CHECK(gz_sg_sweep_hold(sg, &s2, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_E_SLOT && same(sg, before));
    /* a slot dropped takes its tree with it, and frees the room */
    s2 = slot_of(1, 3);
    gz_sg_slot_drop(sg, s2.scope);
    s2 = slot_of(0x30, 99);
    CHECK(gz_sg_sweep_hold(sg, &s2, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_OK);
    drop(sg);
    /* after a drop the signer's bytes are those of one that never held a tree */
    {
        gz_signer_t *a = make(), *b = make();
        gz_sg_sweep_in_t in[1] = {root_out(&TREE, 0)};
        CHECK(gz_sg_slot_add(a, &sl, c, NULL) == GZ_SG_OK && gz_sg_slot_add(b, &sl, c, NULL) == GZ_SG_OK);
        CHECK(gz_sg_sweep_hold(a, &sl, &TREE, GZ_SG_SWEEP_NO_PIN) == GZ_SG_OK);
        CHECK(sweep_ok(a, &sl, &TREE, in, 1, E_HEIGHT - 5, 3, 4, 60, NULL) > 0);
        gz_sg_slot_drop(a, sl.scope);
        gz_sg_slot_drop(b, sl.scope);
        CHECK(memcmp(a, b, gz_signer_size()) == 0);
        drop(a);
        drop(b);
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    load(argc > 1 ? argv[1] : GZ_SIGNER_VECTORS);
    CHECK(unhex(vget("seed"), g_seed, 64) == 64);
    {
        gz_signer_t *sg = make();
        gz_sg_slot_t sl = slot_of(0, 1);
        uint8_t c[33];
        CHECK(gz_sg_slot_add(sg, &sl, c, HOSTF) == GZ_SG_OK);
        drop(sg);
    }
    build_tree(&TREE, HOSTF, 4, E_HEIGHT);
    printf("signer sweep: T1 tree of 4 members, %u transactions\n", (unsigned)TREE.n_nodes);
    test_setup();
    test_valid();
    test_amounts();
    test_tree();
    test_profile();
    test_leaf();
    test_inputs();
    test_seq();
    test_lock();
    test_dest();
    test_restart();
    test_fee();
    test_args();
    test_hold();
    /* signer_never_other_sighash: every signature returned is 64 bytes */
    CHECK(sigs_seen > 20 && sigs_64 == sigs_seen);
    return check_done();
}

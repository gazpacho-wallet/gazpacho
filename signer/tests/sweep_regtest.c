/* signer_sweep_regtest: host_sweep's sweeps for a real regtest node
 * (signer/tests/sweep_regtest.py; docs/notes/signer.md 2.3, Slice 1.5 P5,
 * INTERIM). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 * The host is a regtest signer over the test seed 00 01 .. 3f (a test value,
 * never for coins) with slot (epoch 7, key_index K): its factory key is the
 * tree's participant 0. The tree is T1's for 4 members (the test keys of
 * terms.md 11), built by core/tree's rules and signed by the import with
 * every key: the members' test keys, and the host's factory key derived HERE,
 * in the test, from the test seed (m/254315617'/4'/2'/7'/(K+1)'), since the
 * signer gives no secret out and its rounds are step S4's. The sweep is the
 * signer's alone: a fresh signer holds the rebuilt tree and signs.
 *
 *   signer_sweep_regtest params K
 *       -> "funding R script HEX"
 *   signer_sweep_regtest build K TXID VOUT END
 *       -> one line per node: "node I parent P anchor A txid T tx HEX"
 *   signer_sweep_regtest sweep K TXID VOUT END root|leaf INDEX RATE
 *       -> "sweep locktime L value V fee F vsize S script HEX tx HEX"
 *          root: every output of the root (CLTV, E - 5); leaf: member 1's
 *          channel (CLTV) and spare (CSV); the fee is ceil(RATE x vsize /
 *          1000), the receive mark reported as INDEX + 1.
 * TXID in display order. Exit 0 on success, 1 on a refusal, 2 on bad arguments. */
#include "gazpacho/signer.h"
#include "gazpacho/tree_import.h"
#include "../../tests/tree/tree_test.h"
#include "sweep_tree.h"
#include "superscalar/factory.h"

#define N_MEMBERS 4u

static uint8_t SEED[64];
static int seed_fn(void *c, uint8_t out[64])
{
    (void)c;
    memcpy(out, SEED, 64);
    return 1;
}
static void fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    FILE *f = fopen("/dev/urandom", "rb");
    (void)c; (void)purpose;
    if (!f || fread(out, 1, len, f) != len) abort();
    fclose(f);
}

static void print_hex(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) printf("%02x", b[i]);
}

static gz_signer_t *g_sg;   /* wiped and freed at exit, on every path */
static void signer_free(void)
{
    if (g_sg) {
        gz_signer_wipe(g_sg);
        free(g_sg);
        g_sg = NULL;
    }
}

static gz_signer_t *signer(const gz_sg_slot_t *sl, uint8_t factory[33])
{
    gz_sg_config_t c;
    uint8_t contribution[33];
    gz_signer_t *sg = malloc(gz_signer_size());
    g_sg = sg;
    if (atexit(signer_free) != 0) exit(1);
    memset(&c, 0, sizeof c);
    c.secp = test_ctx();
    c.role = GZ_SG_ROLE_HOST;
    c.network = GZW_NET_REGTEST;
    c.epoch = 7;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.random.fill = fill;
    if (!sg || gz_signer_init(sg, gz_signer_size(), &c) != GZ_SG_OK ||
        gz_sg_slot_add(sg, sl, contribution, factory) != GZ_SG_OK)
        exit(1);
    return sg;
}

/* The test's own derivation of the host's factory secret, for signing the tree only. */
static int factory_secret(uint32_t key_index, const uint8_t want[33], secp256k1_keypair *kp)
{
    uint32_t path[5] = {254315617u | GZW_HARDENED, 4u | GZW_HARDENED, 2u | GZW_HARDENED, 7u | GZW_HARDENED,
                        (key_index + 1) | GZW_HARDENED};
    gzw_xprv m, x;
    gzw_reason why;
    secp256k1_pubkey p;
    uint8_t pub[33];
    size_t len = 33;
    int ok = gzw_bip32_master(test_ctx(), SEED, 64, &m, &why) &&
             gzw_bip32_derive_priv(test_ctx(), &m, path, 5, &x, &why) &&
             secp256k1_keypair_create(test_ctx(), kp, x.key) && secp256k1_keypair_pub(test_ctx(), &p, kp) &&
             secp256k1_ec_pubkey_serialize(test_ctx(), pub, &len, &p, SECP256K1_EC_COMPRESSED) &&
             memcmp(pub, want, 33) == 0;
    gzw_wipe(&m, sizeof m);
    gzw_wipe(&x, sizeof x);
    return ok;
}

static int display_txid(const char *s, uint8_t out[32])
{
    if (strlen(s) != 64) return 0;
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (sscanf(s + 2 * (31 - i), "%2x", &v) != 1) return 0;
        out[i] = (uint8_t)v;
    }
    return 1;
}

int main(int argc, char **argv)
{
    static gz_tree_t T;
    static sweep_tree_in_t w;
    static uint8_t buf[8192];
    gz_sg_slot_t sl;
    uint8_t hf[33], txid[32];
    uint32_t vout, end;
    (void)check_done;
    for (int i = 0; i < 64; i++) SEED[i] = (uint8_t)i;
    if (argc < 3) return 2;
    for (int i = 0; i < 32; i++) sl.scope[i] = (uint8_t)(0x40 + i);
    sl.epoch = 7;
    sl.key_index = (uint32_t)strtoul(argv[2], NULL, 10);
    if (sl.key_index == 0 || sl.key_index > 1000) return 2;
    sl.scope[0] ^= (uint8_t)sl.key_index;
    gz_signer_t *sg = signer(&sl, hf);

    if (strcmp(argv[1], "params") == 0) {
        if (!sweep_tree_build(&T, hf, N_MEMBERS, 1000, NULL, 0, &w)) return 1;
        printf("funding %llu script ", (unsigned long long)w.in.funding_amount);
        print_hex(w.in.funding_script, 34);
        printf("\n");
        return 0;
    }
    if (argc < 6 || !display_txid(argv[3], txid)) return 2;
    vout = (uint32_t)strtoul(argv[4], NULL, 10);
    end = (uint32_t)strtoul(argv[5], NULL, 10);
    if (!sweep_tree_build(&T, hf, N_MEMBERS, end, txid, vout, &w)) { fprintf(stderr, "no tree\n"); return 1; }

    if (strcmp(argv[1], "build") == 0) {
        /* the import, every key; the host's is the test's derivation of the signer's factory key */
        size_t np = N_MEMBERS + 1;
        secp256k1_keypair kps[N_MEMBERS + 1];
        if (!factory_secret(sl.key_index, hf, &kps[0])) { fprintf(stderr, "factory key differs\n"); return 1; }
        for (size_t i = 1; i < np; i++) {
            uint8_t sk[32];
            char label[64];
            snprintf(label, sizeof label, "member %zu factory", i);
            test_secret(label, sk);
            if (!secp256k1_keypair_create(test_ctx(), &kps[i], sk)) return 1;
        }
        factory_t *f = calloc(1, sizeof *f);
        if (!f || !factory_init(f, test_ctx(), kps, np, GZ_TREE_SLICE1_STEP, GZ_TREE_SLICE1_STATES)) return 1;
        int ok = factory_set_level_arity(f, w.in.levels, w.in.n_levels);
        factory_set_static_near_root(f, w.in.fixed_levels);
        factory_set_ps_subfactory_arity(f, 1);
        factory_set_l_stock_csv(f, w.in.lstock_csv);
        ok = ok && factory_set_placement_mode(f, PLACEMENT_SEQUENTIAL);
        f->use_tree_anchor = 1;
        f->use_hashlock_poison = 0;
        f->tree_fee_rate = w.in.tree_feerate;
        f->build_quiet = 1;
        f->cltv_timeout = w.in.end_height;
        ok = ok && factory_set_funding(f, w.in.funding_txid, w.in.funding_vout, w.in.funding_amount,
                                       w.in.funding_script, 34) &&
             factory_build_tree(f) && factory_sign_all(f) && factory_verify_all(f);
        gzw_wipe(kps, sizeof kps);
        if (!ok || f->n_nodes != T.n_nodes) {
            fprintf(stderr, "the import refuses or differs\n");
            factory_free(f);
            free(f);
            return 1;
        }
        for (uint32_t i = 0; i < T.n_nodes; i++) {
            const factory_node_t *nd = &f->nodes[i];
            const gz_tree_node_t *m = &T.node[i];
            uint8_t disp[32];
            if (nd->unsigned_tx.len != m->tx_len || memcmp(nd->unsigned_tx.data, m->tx, m->tx_len) != 0) return 1;
            for (int j = 0; j < 32; j++) disp[j] = m->txid[31 - j];
            printf("node %u parent %d anchor %u txid ", i, m->parent, (unsigned)m->n_out - 1);
            print_hex(disp, 32);
            printf(" tx ");
            print_hex(nd->signed_tx.data, nd->signed_tx.len);
            printf("\n");
        }
        factory_free(f);
        free(f);
        return 0;
    }

    if (strcmp(argv[1], "sweep") == 0 && argc == 9) {
        gz_sg_sweep_in_t in[GZ_SG_SWEEP_MAX_IN];
        size_t n = 0, len = 0;
        uint32_t lock = 0, index = (uint32_t)strtoul(argv[7], NULL, 10);
        uint64_t rate = strtoull(argv[8], NULL, 10), fee, vsize, weight;
        gzt_tx tx;
        gz_sg_err_t e;
        if (strcmp(argv[6], "root") == 0) {
            for (uint16_t j = 1; j < T.n_nodes; j++)
                if (T.node[j].parent == 0) {
                    memcpy(in[n].txid, T.node[0].txid, 32);
                    in[n].vout = T.node[j].parent_vout;
                    in[n].sequence = 0xfffffffdu;
                    lock = T.node[j].cltv;
                    n++;
                }
        } else if (strcmp(argv[6], "leaf") == 0) {
            const gz_tree_node_t *L = &T.node[T.leaf_state[0]];
            memcpy(in[0].txid, L->txid, 32);
            in[0].vout = 0;
            in[0].sequence = 0xfffffffdu;
            memcpy(in[1].txid, L->txid, 32);
            in[1].vout = 1;
            in[1].sequence = L->lstock_csv;
            n = 2;
            lock = L->cltv;
        } else {
            return 2;
        }
        if (gz_sg_sweep_hold(sg, &sl, &w.in, &T, GZ_SG_SWEEP_NO_PIN) != GZ_SG_OK) return 1;
        /* the size at no fee, then the fee at RATE for that size (the size does not depend on it) */
        e = gz_sg_host_sweep(sg, &sl, in, n, lock, index, index + 1, 0, buf, sizeof buf, &len);
        if (e != GZ_SG_OK || gzt_tx_parse(buf, len, &tx) != GZT_OK || gzt_tx_weight(&tx, &weight, &vsize) != GZT_OK) {
            fprintf(stderr, "refused: %d\n", e);
            return 1;
        }
        fee = (rate * vsize + 999) / 1000;
        e = gz_sg_host_sweep(sg, &sl, in, n, lock, index, index + 1, fee, buf, sizeof buf, &len);
        if (e != GZ_SG_OK || gzt_tx_parse(buf, len, &tx) != GZT_OK) { fprintf(stderr, "refused: %d\n", e); return 1; }
        printf("sweep locktime %u value %llu fee %llu vsize %llu script ", tx.locktime,
               (unsigned long long)tx.out[0].value, (unsigned long long)fee, (unsigned long long)vsize);
        print_hex(tx.out[0].script, tx.out[0].script_len);
        printf(" tx ");
        print_hex(buf, len);
        printf("\n");
        return 0;
    }
    return 2;
}

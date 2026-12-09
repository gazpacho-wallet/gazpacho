/* payout_regtest: a design-2 T1 tree and its payouts, signed with the test
 * keys, for a real regtest node (tests/regtest/payout_regtest.py;
 * docs/design-2026-12/DESIGN-2-BUILD.md piece B4). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 * THE KEYS ARE TEST KEYS (terms.md section 11); never use them for coins.
 *
 *   payout_regtest params N RATE
 *       -> "funding R script HEX"  (the D2 funding for N members at RATE
 *          sat/kvB, channel_sat + P(RATE) per member; HEX its script)
 *   payout_regtest build N RATE TXID VOUT AMOUNT E
 *       TXID in display order. Builds the D2 tree with the rules (core/tree)
 *       and compares it with the import after the top-down rebuild; builds
 *       every payout with gz_tree_payouts and gz_payout_tx and the
 *       distribution transaction through the import too (they must agree);
 *       signs every transaction with every test key (MuSig2, the import's
 *       musig_sign_taproot) under the sighash the rules give, and checks
 *       each signature under the spent output's own key. Prints
 *         "node I parent P vout V txid T tx HEX"
 *         "payout K kind KIND node I vout V first F count C txid T tx HEX"
 *         "pays K M AMOUNT SCRIPT"   (payout K's output to member M)
 *       HEX the signed transaction. Member m's payout script is the
 *       x-only key of the test key "member m payout" (P2TR).
 * Exit 0 on success, 1 on a refusal, 2 on bad arguments. */
#include "../tree/tree_test.h"
#include "gazpacho/tree_import.h"
#include "superscalar/musig.h"

static gz_tree_t TREE;
static gz_tree_import_t IMPORT;
static gz_payouts_t PAY;
static uint8_t HOST[33], MEMBERS[GZ_TREE_MAX_MEMBERS][33], SCRIPTS[GZ_TREE_MAX_MEMBERS][34];
static secp256k1_keypair KPS[GZ_TREE_MAX_MEMBERS + 1];
static secp256k1_pubkey PKS[GZ_TREE_MAX_MEMBERS + 1];

static int hexbyte(const char *s, uint8_t *out)
{
    unsigned v;
    if (sscanf(s, "%2x", &v) != 1) return 0;
    *out = (uint8_t)v;
    return 1;
}

static void print_hex(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) printf("%02x", b[i]);
}

static void print_txid(const uint8_t txid[32])
{
    for (int j = 31; j >= 0; j--) printf("%02x", txid[j]);
}

static int params_for(uint32_t n, uint64_t rate, gz_tree_params_t *p)
{
    gz_terms_outer_t t;
    t1_terms(&t);
    t.target = 16;
    t.tree_feerate = (uint32_t)rate;
    if (gz_tree_params(&t, n, p) != GZ_TREE_P_OK) return 0;
    /* The writer's rule under design 2 (terms.md 4.4): channel_sat + P(R). */
    return gz_tree_requirement(p->levels, p->n_levels, n, t.channel_sat + gz_tree_payout_reserve(rate), rate,
                               &p->funding_amount);
}

/* Sign `sighash` as the host and members [first, first + count), the
 * aggregate tweaked with `merkle` (NULL: BIP 86), and check the signature
 * under the x-only key of `spent_script`. */
static int sign(uint32_t first, uint32_t count, const uint8_t *merkle, const uint8_t sighash[32],
                const uint8_t spent_script[34], uint8_t sig[64])
{
    secp256k1_keypair kps[GZ_TREE_MAX_MEMBERS + 1];
    secp256k1_pubkey pks[GZ_TREE_MAX_MEMBERS + 1];
    musig_keyagg_t ka;
    secp256k1_xonly_pubkey x;
    kps[0] = KPS[0];
    pks[0] = PKS[0];
    for (uint32_t i = 0; i < count; i++) {
        kps[1 + i] = KPS[1 + first + i];
        pks[1 + i] = PKS[1 + first + i];
    }
    return musig_aggregate_keys(test_ctx(), &ka, pks, (size_t)count + 1)
           && musig_sign_taproot(test_ctx(), sig, sighash, kps, (size_t)count + 1, &ka, merkle)
           && secp256k1_xonly_pubkey_parse(test_ctx(), &x, spent_script + 2)
           && secp256k1_schnorrsig_verify(test_ctx(), sig, sighash, 32, &x);
}

/* The unsigned one-input transaction with its key-path witness: the segwit
 * marker and flag after the version, one 64-byte signature before the lock
 * time. */
static void print_signed(const uint8_t *tx, size_t len, const uint8_t sig[64])
{
    print_hex(tx, 4);
    printf("0001");
    print_hex(tx + 4, len - 8);
    printf("0140");
    print_hex(sig, 64);
    print_hex(tx + len - 4, 4);
}

int main(int argc, char **argv)
{
    gz_tree_crypto_t cr;
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    uint8_t internal[32], out_key[32];
    char label[64];
    if (argc < 4) { fprintf(stderr, "usage: see the top of tests/regtest/payout_regtest.c\n"); return 2; }
    uint32_t n = (uint32_t)strtoul(argv[2], NULL, 10);
    uint64_t rate = strtoull(argv[3], NULL, 10);
    if (n < 3 || n > 16 || rate < 100 || rate > 1000000 || !params_for(n, rate, &p)) { fprintf(stderr, "no T1 tree\n"); return 2; }
    gz_tree_secp_crypto(test_ctx(), &cr);
    for (uint32_t i = 0; i <= n; i++) {
        uint8_t sk[32];
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", i);
        test_secret(label, sk);
        if (!secp256k1_keypair_create(test_ctx(), &KPS[i], sk) || !secp256k1_keypair_pub(test_ctx(), &PKS[i], &KPS[i])) return 1;
        if (i == 0) test_pub(label, HOST);
        else test_pub(label, MEMBERS[i - 1]);
    }
    for (uint32_t i = 0; i < n; i++) {
        uint8_t pub[33];
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
    }
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, n, NULL, internal, out_key)) return 1;
    if (strcmp(argv[1], "params") == 0) {
        printf("funding %llu script 5120", (unsigned long long)p.funding_amount);
        print_hex(out_key, 32);
        printf("\n");
        return 0;
    }
    if (strcmp(argv[1], "build") != 0 || argc != 8 || strlen(argv[4]) != 64) { fprintf(stderr, "bad arguments\n"); return 2; }

    memset(&in, 0, sizeof in);
    for (int i = 0; i < 32; i++)                       /* display order -> internal order */
        if (!hexbyte(argv[4] + 2 * (31 - i), &in.funding_txid[i])) return 2;
    in.profile = GZ_TREE_PROFILE_D2;
    in.funding_vout = (uint32_t)strtoul(argv[5], NULL, 10);
    in.funding_amount = strtoull(argv[6], NULL, 10);
    uint32_t E = (uint32_t)strtoul(argv[7], NULL, 10);
    in.end_height = E;
    in.levels = p.levels;
    in.n_levels = p.n_levels;
    in.fixed_levels = p.D;
    in.n_members = n;
    in.host_key = HOST;
    in.member_keys = (const uint8_t(*)[33])MEMBERS;
    in.tree_feerate = rate;
    in.lstock_csv = 144;
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, out_key, 32);
    if (in.funding_amount != p.funding_amount) { fprintf(stderr, "the amount is not the D2 funding %llu\n", (unsigned long long)p.funding_amount); return 1; }
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK) { fprintf(stderr, "the rules refuse the tree\n"); return 1; }
    if (gz_tree_import_build(test_ctx(), &in, &IMPORT) != GZ_TREE_I_OK || gz_tree_import_compare(&in, &TREE, &IMPORT, NULL) != GZ_CHK_OK) {
        fprintf(stderr, "the import refuses or differs\n");
        return 1;
    }
    for (uint32_t i = 0; i < TREE.n_nodes; i++) {
        const gz_tree_node_t *m = &TREE.node[i];
        uint8_t sig[64];
        if (!sign(m->first, m->count, NULL, m->sighash, m->spent_script, sig)) { fprintf(stderr, "node %u: no signature\n", i); return 1; }
        printf("node %u parent %d vout %u txid ", i, m->parent, m->parent_vout);
        print_txid(m->txid);
        printf(" tx ");
        print_signed(m->tx, m->tx_len, sig);
        printf("\n");
    }
    if (gz_tree_payouts(&TREE, E, rate, &PAY) != GZ_PAYOUT_OK) { fprintf(stderr, "no payouts\n"); return 1; }
    for (uint32_t k = 0; k < PAY.n; k++) {
        static uint8_t tx[64 + 43 * GZ_PAYOUT_MAX_MEMBERS], itx[64 + 43 * GZ_PAYOUT_MAX_MEMBERS];
        const gz_payout_t *q = &PAY.p[k];
        uint8_t txid[32], sighash[32], isig[32], sig[64];
        size_t len, ilen;
        if (gz_payout_tx(&PAY, q, (const uint8_t(*)[34])SCRIPTS, tx, sizeof tx, &len, txid, sighash) != GZ_PAYOUT_OK) return 1;
        if (q->kind == GZ_PAYOUT_DISTRIBUTION
            && (gz_tree_import_distribution(test_ctx(), &in, (const uint8_t(*)[34])SCRIPTS, E, itx, sizeof itx, &ilen, isig) != GZ_TREE_I_OK
                || ilen != len || memcmp(itx, tx, len) != 0 || memcmp(isig, sighash, 32) != 0)) {
            fprintf(stderr, "the distribution transaction differs from the import's\n");
            return 1;
        }
        if (!sign(q->first, q->count, q->has_merkle ? q->merkle : NULL, sighash, q->spent_script, sig)) {
            fprintf(stderr, "payout %u: no signature\n", k);
            return 1;
        }
        printf("payout %u kind %u node %d vout %u first %u count %u txid ", k, q->kind, q->node, q->spent_vout, q->first, q->count);
        print_txid(txid);
        printf(" tx ");
        print_signed(tx, len, sig);
        printf("\n");
        for (uint32_t m = q->first; m < (uint32_t)q->first + q->count; m++) {
            printf("pays %u %u %llu ", k, m, (unsigned long long)gz_payout_amount(&PAY, q, m));
            print_hex(SCRIPTS[m], 34);
            printf("\n");
        }
    }
    return check_done();          /* no CHECK failed: "RESULT: PASS (0 checks)" */
}

/* sweep_regtest: the member's sweeps after leaving alone, for a real regtest
 * node (tests/regtest/sweep_regtest.py; spec/exit.md 6.3 step 7;
 * UPSTREAM-COMPARE.md X-9, X-10, section 3a; SLICE-3-PLAN S3-T4 (a)). Built
 * on tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. THE KEYS ARE TEST KEYS (terms.md section 11); never use them
 * for coins. Signed through the test-only hook (signer/tests/
 * sweep_test_hook.c): signer purpose 0x0612 is reserved (D-sweeps-1).
 *
 *   sweep_regtest params
 *       -> "funding AMOUNT script HEX" (T1-4's D2 funding at 100 sat/kvB)
 *   sweep_regtest build TXID VOUT AMOUNT E BAL X
 *       Member 1's path (root to leaf), its own commitment of balance BAL
 *       (W_host 144, at 100 sat/kvB) and, with X > 0, the two payments of
 *       tests/exit/sweep_fixture.h in flight, their HTLC-success (A, 20,000,
 *       with the preimage) and HTLC-timeout (B, 15,000, locktime X), each with
 *       its anchor-only child. Prints
 *         "node I txid T tx HEX"                         (the path, in order)
 *         "own txid T tx HEX to_local_vout V to_local X delay W fee F"
 *         "htlc KIND txid T tx HEX amount A locktime L child_txid C child HEX"
 *         "item I kind K txid T vout V value X weight W"  (the engine's items)
 *         "dest index 0 script S"                        (member 1's fresh address)
 *   sweep_regtest run TXID VOUT AMOUNT E BAL X STATE TIP EST ENABLED KILL [pI=H] [sK=H] [gI=1] [xK=1]
 *       One tip of the engine (core/exit/exit_sweep.h): the record kept in the
 *       file STATE across runs (absent: none yet), the parent of item I
 *       confirmed at H (pI=H; absent: unconfirmed), saved sweep K confirmed
 *       at H (sK=H), item I's parent gone (gI=1), sweep K's input spent by
 *       another (xK=1); EST the fee estimate (sat/kvB; 0 none); ENABLED 1
 *       (the test builds' hook) or 0 (release: nothing built). KILL "-",
 *       "after_build" (exit 3 once built, nothing saved), "after_save" (exit
 *       3 once the record is written, nothing sent) or "after_done" (exit 3
 *       once a return is written). Prints, in order of the engine's actions,
 *         "built K txid T fee F amount A rate R"
 *         "saved K"
 *         "send K txid T tx HEX amount A fee F"       (signed again: the txid saved must match)
 *         "returned K txid T amount A height H" | "dead K"
 *       then for each item
 *         "view I state S back_at N value V returned R txid T height H rate R"
 *   sweep_regtest early TXID VOUT AMOUNT E BAL X MASK FEE
 *       The sweep of the items in MASK at FEE, whatever the engine says, for
 *       the node to refuse one block early (never sent by the engine).
 * Exit 0 on success, 1 on a failure, 2 on bad arguments, 3 at a KILL. */
#include "../exit/sweep_fixture.h"
#include "gazpacho/exit_sweep.h"
#include "gazpacho/tree_import.h"
#include "gazpacho/wallet_sweep.h"
#include "exit_test_keys.h"   /* the tree's and the commitment's test signatures, under signer/ */
#include "sweep_test_hook.h"  /* the sweep's, behind the proposed purpose 0x0612 (test only) */

#define N_MEMBERS 4u
#define RATE 100u
#define CSV 144u
#define CEIL 50000u

static gz_tree_t TREE;
static gz_tree_import_t IMPORT;
static uint8_t HOST[33], MEMBERS[GZ_TREE_MAX_MEMBERS][33];
static secp256k1_pubkey PKS[GZ_TREE_MAX_MEMBERS + 1];
static gz_ch_state_t ST;
static gz_ch_commit_t OWN;
static gz_ch_out_t FUND_OUT;
static gz_ch_htlc_tx_t HT[GZ_CH_MAX_HTLC];
static uint32_t NH;
static gzs_item_t IT[GZ_XSW_MAX_ITEMS];
static uint32_t NI;
static uint8_t DEST[1][34];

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

static int params_for(gz_tree_params_t *p)
{
    gz_terms_outer_t t;
    t1_terms(&t);
    t.target = 16;
    t.tree_feerate = RATE;
    if (gz_tree_params(&t, N_MEMBERS, p) != GZ_TREE_P_OK) return 0;
    return gz_tree_requirement(p->levels, p->n_levels, N_MEMBERS, t.channel_sat + gz_tree_payout_reserve(RATE), RATE,
                               &p->funding_amount);
}

static int sign(uint32_t first, uint32_t count, const uint8_t *merkle, const uint8_t sighash[32],
                const uint8_t spent_script[34], uint8_t sig[64])
{
    secp256k1_xonly_pubkey x;
    return gzst_xk_sign_tree(test_ctx(), first, count, merkle, sighash, sig)
           && secp256k1_xonly_pubkey_parse(test_ctx(), &x, spent_script + 2)
           && secp256k1_schnorrsig_verify(test_ctx(), sig, sighash, 32, &x);
}

static void print_signed(const uint8_t *tx, size_t len, const uint8_t sig[64])
{
    print_hex(tx, 4);
    printf("0001");
    print_hex(tx + 4, len - 8);
    printf("0140");
    print_hex(sig, 64);
    print_hex(tx + len - 4, 4);
}

static void keys(void)
{
    char label[64];
    for (uint32_t i = 0; i <= N_MEMBERS; i++) {
        uint8_t sk[32];
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", i);
        test_secret(label, sk);
        if (!gzst_xk_factory(test_ctx(), i, sk, &PKS[i])) abort();
        if (i == 0) test_pub(label, HOST);
        else test_pub(label, MEMBERS[i - 1]);
    }
}

static int derived_sign(const char *label, const uint8_t pcp[33], const uint8_t sighash[32], uint8_t sig[64])
{
    uint8_t sk[32], base[33], buf[66], t[32];
    test_secret(label, sk);
    test_pub(label, base);
    memcpy(buf, pcp, 33); memcpy(buf + 33, base, 33);
    gz_ch_sha256(buf, 66, t);
    return gzst_xk_sign_key(test_ctx(), sk, t, 0, sighash, sig);
}

/* The tree from the funding (T1-4, D2), member 1's state on its leaf's channel output, its own commitment,
 * its HTLC transactions and the sweep items. print: 1 prints the path's transactions. */
static int setup(char **argv, int print)
{
    gz_tree_crypto_t cr;
    gz_tree_build_in_t in;
    gz_tree_params_t p;
    uint8_t internal[32], out_key[32], fs[34];
    if (strlen(argv[2]) != 64 || !params_for(&p)) return 0;
    gz_tree_secp_crypto(test_ctx(), &cr);
    keys();
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, N_MEMBERS, NULL, internal, out_key)) return 0;
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 32; i++)
        if (!hexbyte(argv[2] + 2 * (31 - i), &in.funding_txid[i])) return 0;
    in.profile = GZ_TREE_PROFILE_D2;
    in.funding_vout = (uint32_t)strtoul(argv[3], NULL, 10);
    in.funding_amount = strtoull(argv[4], NULL, 10);
    in.end_height = (uint32_t)strtoul(argv[5], NULL, 10);
    in.levels = p.levels; in.n_levels = p.n_levels; in.fixed_levels = p.D;
    in.n_members = N_MEMBERS;
    in.host_key = HOST;
    in.member_keys = (const uint8_t(*)[33])MEMBERS;
    in.tree_feerate = RATE;
    in.lstock_csv = CSV;
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, out_key, 32);
    if (in.funding_amount != p.funding_amount) { fprintf(stderr, "not the D2 funding\n"); return 0; }
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK) { fprintf(stderr, "the rules refuse the tree\n"); return 0; }
    if (gz_tree_import_build(test_ctx(), &in, &IMPORT) != GZ_TREE_I_OK || gz_tree_import_compare(&in, &TREE, &IMPORT, NULL) != GZ_CHK_OK) {
        fprintf(stderr, "the import refuses or differs\n");
        return 0;
    }
    int leaf = TREE.leaf_state[0], path[16], n = 0;
    for (int i = leaf; i >= 0 && n < 16; i = TREE.node[i].parent) path[n++] = i;
    for (int k = n - 1; print && k >= 0; k--) {
        const gz_tree_node_t *m = &TREE.node[path[k]];
        uint8_t sig[64];
        if (!sign(m->first, m->count, NULL, m->sighash, m->spent_script, sig)) { fprintf(stderr, "no signature\n"); return 0; }
        printf("node %d txid ", path[k]);
        print_txid(m->txid);
        printf(" tx ");
        print_signed(m->tx, m->tx_len, sig);
        printf("\n");
    }
    const gz_tree_node_t *s = &TREE.node[leaf];
    if (s->out_kind[0] != GZ_OUT_CHANNEL || gz_ch_funding_script(test_ctx(), HOST, MEMBERS[0], fs) != GZ_CH_OK ||
        memcmp(fs, s->out_script[0], 34) != 0) { fprintf(stderr, "channel output is not MuSig2(host, member) BIP 86\n"); return 0; }
    FUND_OUT.value = s->out_amount[0]; FUND_OUT.len = 34; memcpy(FUND_OUT.script, fs, 34);
    uint64_t bal = strtoull(argv[6], NULL, 10);
    uint32_t X = (uint32_t)strtoul(argv[7], NULL, 10);
    swf_state(&ST, s->txid, s->out_amount[0], gz_tree_payout_reserve(RATE), bal, RATE, X);
    if (gz_ch_build_commitment(test_ctx(), &ST, GZ_CH_SIDE_MEMBER, &OWN) != GZ_CH_OK) { fprintf(stderr, "no own commitment\n"); return 0; }
    NH = 0;
    if (X && (gz_ch_build_htlc_txs(test_ctx(), &ST, &OWN, HT, GZ_CH_MAX_HTLC, &NH) != GZ_CH_OK || NH != 2)) {
        fprintf(stderr, "no HTLC transactions\n");
        return 0;
    }
    if (gzs_items(test_ctx(), &ST, &OWN, HT, NH, IT, GZ_XSW_MAX_ITEMS, &NI) != GZS_OK) { fprintf(stderr, "no items\n"); return 0; }
    return swf_dest(0, DEST[0]);
}

static int print_own(void)
{
    gz_ch_tx_t tx = OWN.tx;
    uint8_t sh[32], sig[64], txid[32], buf[GZ_CH_MAX_TX_BYTES];
    size_t len;
    if (gz_ch_sighash(&tx, &FUND_OUT, 0, 0x00, NULL, sh) != GZ_CH_OK || !sign(0, 1, NULL, sh, FUND_OUT.script, sig)) return 0;
    tx.in[0].n_wit = 1; tx.in[0].wit[0].len = 64; memcpy(tx.in[0].wit[0].b, sig, 64);
    if (gz_ch_tx_serialize(&tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&tx, txid) != GZ_CH_OK) return 0;
    int lv = -1;
    for (uint8_t o = 0; o < OWN.tx.n_out; o++)
        if (OWN.kind[o] == GZ_CH_OUT_TO_LOCAL) lv = o;
    if (lv < 0) return 0;
    printf("own txid ");
    print_txid(txid);
    printf(" tx ");
    print_hex(buf, len);
    printf(" to_local_vout %d to_local %llu delay %u fee %llu\n", lv, (unsigned long long)OWN.tx.out[lv].value, OWN.delay,
           (unsigned long long)OWN.fee);
    return 1;
}

/* member 1's HTLC-success (with the preimage) and HTLC-timeout on its own commitment, both signatures at its
 * per-commitment point, and each one's anchor-only child (member 1's anchor key, BIP 86) */
static int print_htlcs(void)
{
    for (uint32_t k = 0; k < NH; k++) {
        const gz_ch_htlc_tx_t *h = &HT[k];
        gz_ch_tx_t signed_tx, child;
        gz_ch_out_t spent;
        uint8_t local[64], remote[64], pre[32], sh[32], sk[32], txid[32], ctxid[32], buf[GZ_CH_MAX_TX_BYTES], cbuf[512];
        size_t len, clen;
        uint64_t vs = 0;
        memset(pre, SWF_PRE, 32);
        if (!derived_sign("member 1 htlc basepoint", ST.pcp_member, h->sighash, local) ||
            !derived_sign("host htlc basepoint", ST.pcp_member, h->sighash, remote))
            return 0;
        if (gz_ch_htlc_finalize(test_ctx(), &OWN, h, remote, local, h->is_success ? pre : NULL, &signed_tx) != GZ_CH_OK) {
            fprintf(stderr, "htlc %u: not finalized\n", k);
            return 0;
        }
        if (gz_ch_tx_serialize(&signed_tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&signed_tx, txid) != GZ_CH_OK ||
            memcmp(txid, h->txid, 32) != 0)
            return 0;
        if (gz_ch_htlc_anchor_child(h, &child, &vs) != GZ_CH_OK) return 0;
        test_secret("member 1 anchor basepoint", sk);
        spent = signed_tx.out[1];
        if (gz_ch_sighash(&child, &spent, 0, 0x00, NULL, sh) != GZ_CH_OK || !gzst_xk_sign_key(test_ctx(), sk, NULL, 1, sh, local))
            return 0;
        child.in[0].n_wit = 1; child.in[0].wit[0].len = 64; memcpy(child.in[0].wit[0].b, local, 64);
        if (gz_ch_tx_serialize(&child, 1, cbuf, sizeof cbuf, &clen) != GZ_CH_OK || gz_ch_tx_txid(&child, ctxid) != GZ_CH_OK) return 0;
        printf("htlc %s txid ", h->is_success ? "success" : "timeout");
        print_txid(txid);
        printf(" tx ");
        print_hex(buf, len);
        printf(" amount %llu locktime %u child_txid ", (unsigned long long)signed_tx.out[0].value, signed_tx.locktime);
        print_txid(ctxid);
        printf(" child ");
        print_hex(cbuf, clen);
        printf("\n");
    }
    return 1;
}

static void print_items(void)
{
    for (uint32_t i = 0; i < NI; i++) {
        printf("item %u kind %u txid ", i, IT[i].core.kind);
        print_txid(IT[i].core.txid);
        printf(" vout %u value %llu weight %u\n", IT[i].core.vout, (unsigned long long)IT[i].core.value, IT[i].core.weight);
    }
    printf("dest index 0 script ");
    print_hex(DEST[0], 34);
    printf("\n");
}

/* build and sign the sweep of `mask` at `fee` through the test-only hook */
static int make_sweep(uint32_t mask, uint64_t fee, uint8_t *buf, size_t cap, size_t *len, uint8_t txid[32])
{
    static gzt_tx tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32], sk[32];
    gzs_why_t why = GZS_WHY_NONE;
    if (gzs_build(IT, NI, mask, DEST[0], fee, &tx, spent, sh) != GZS_OK) { fprintf(stderr, "sweep not built\n"); return 0; }
    test_secret("member 1 delayed basepoint", sk);
    if (gzst_sweep_sign_test_only(test_ctx(), &ST, sk, &tx, (const uint8_t(*)[34])DEST, 1, CEIL, &why) != GZS_OK) {
        fprintf(stderr, "the purpose refused the sweep (why %d)\n", why);
        return 0;
    }
    memset(sk, 0, sizeof sk);
    return gzt_tx_serialize(&tx, GZT_SER_WITNESS, buf, cap, len) == GZT_OK && gzt_tx_txid(&tx, txid) == GZT_OK;
}

static int load(const char *path, gz_xsw_t *s)
{
    static uint8_t rec[GZ_XSW_REC_MAX];
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 1;   /* no record yet */
    n = fread(rec, 1, sizeof rec, f);
    fclose(f);
    return gz_xsw_decode(s, rec, n) == GZ_XSW_OK;
}

static int store(const char *path, const gz_xsw_t *s, int with_cand)
{
    static uint8_t rec[GZ_XSW_REC_MAX];
    char tmp[1024];
    size_t n = 0;
    FILE *f;
    if (gz_xsw_encode(s, with_cand, rec, sizeof rec, &n) != GZ_XSW_OK) return 0;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f) return 0;
    if (fwrite(rec, 1, n, f) != n || fflush(f) != 0) { fclose(f); return 0; }
    fclose(f);
    return rename(tmp, path) == 0;   /* the record is replaced whole, or not at all */
}

static const char *state_name(uint8_t st)
{
    static const char *n[] = {"?", "waiting", "maturing", "due", "sent", "returned", "uneconomic", "asked", "no_estimate",
                              "not_enabled", "lost"};
    return st <= GZ_XSW_V_LOST ? n[st] : "?";
}

static int run(int argc, char **argv)
{
    static gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    static uint8_t buf[GZT_MAX_TX_BYTES];
    const char *path = argv[8], *kill = argv[12];
    gz_xsw_init(&s);
    for (uint32_t i = 0; i < NI; i++)
        if (gz_xsw_add_item(&s, &IT[i].core) != GZ_XSW_OK) return 1;
    if (!load(path, &s)) { fprintf(stderr, "corrupt record\n"); return 1; }
    gz_xsw_params_signet(&p);
    p.enabled = (uint8_t)(strcmp(argv[11], "1") == 0);
    memset(&v, 0, sizeof v);
    v.tip = (uint32_t)strtoul(argv[9], NULL, 10);
    v.estimate = strtoull(argv[10], NULL, 10);
    for (int i = 13; i < argc; i++) {
        unsigned k = (unsigned)strtoul(argv[i] + 1, NULL, 10);
        const char *eq = strchr(argv[i], '=');
        if (!eq || k >= GZ_XSW_MAX_ITEMS) return 2;
        uint32_t h = (uint32_t)strtoul(eq + 1, NULL, 10);
        if (argv[i][0] == 'p') v.conf[k] = h;
        else if (argv[i][0] == 's') v.sweep_conf[k] = h;
        else if (argv[i][0] == 'g') v.gone[k] = 1;
        else if (argv[i][0] == 'x') v.sweep_conflict[k] = 1;
        else return 2;
    }
    for (int guard = 0; guard < 64; guard++) {
        if (gz_xsw_next(&s, &p, &v, &a) != GZ_XSW_OK) { fprintf(stderr, "engine error\n"); return 1; }
        if (a.kind == GZ_XSW_A_NONE) break;
        if (a.kind == GZ_XSW_A_BUILD) {
            uint8_t txid[32];
            size_t len = 0;
            if (!make_sweep(a.mask, a.fee, buf, sizeof buf, &len, txid) || gz_xsw_built(&s, &a, txid, 0) != GZ_XSW_OK) return 1;
            printf("built %u txid ", a.sweep);
            print_txid(txid);
            printf(" fee %llu amount %llu rate %llu\n", (unsigned long long)a.fee, (unsigned long long)a.amount,
                   (unsigned long long)a.rate);
            if (strcmp(kill, "after_build") == 0) { fflush(stdout); return 3; }
        } else if (a.kind == GZ_XSW_A_SAVE) {
            /* journal before broadcast: the record with the candidate, written whole, before any send */
            if (!store(path, &s, 1) || gz_xsw_saved(&s, &a) != GZ_XSW_OK) return 1;
            printf("saved %u\n", a.sweep);
            if (strcmp(kill, "after_save") == 0) { fflush(stdout); return 3; }
        } else if (a.kind == GZ_XSW_A_SEND) {
            const gz_xsw_sweep_t *w = &s.sweep[a.sweep];
            uint8_t txid[32];
            size_t len = 0;
            if (!gz_xsw_may_send(&s, &v, a.sweep)) { fprintf(stderr, "a send before its time\n"); return 1; }
            if (!make_sweep(w->mask, w->fee, buf, sizeof buf, &len, txid) || memcmp(txid, w->txid, 32) != 0) {
                fprintf(stderr, "the sweep signed again is not the one saved\n");
                return 1;
            }
            printf("send %u txid ", a.sweep);
            print_txid(txid);
            printf(" tx ");
            print_hex(buf, len);
            printf(" amount %llu fee %llu\n", (unsigned long long)w->amount, (unsigned long long)w->fee);
        } else if (a.kind == GZ_XSW_A_SAVE_DONE) {
            gz_xsw_t next = s;
            if (gz_xsw_saved(&next, &a) != GZ_XSW_OK || !store(path, &next, 0)) return 1;
            s = next;
            if (a.state == GZ_XSW_S_RETURNED) {
                printf("returned %u txid ", a.sweep);
                print_txid(s.sweep[a.sweep].txid);
                printf(" amount %llu height %u\n", (unsigned long long)s.sweep[a.sweep].amount, s.sweep[a.sweep].height);
            } else {
                printf("dead %u\n", a.sweep);
            }
            if (strcmp(kill, "after_done") == 0) { fflush(stdout); return 3; }
        }
    }
    for (uint32_t i = 0; i < NI; i++) {
        gz_xsw_vitem_t vi;
        if (gz_xsw_view_item(&s, &p, &v, i, &vi) != GZ_XSW_OK) return 1;
        printf("view %u state %s back_at %u value %llu returned %llu txid ", i, state_name(vi.state), vi.back_at,
               (unsigned long long)vi.value, (unsigned long long)vi.returned);
        print_txid(vi.txid);
        printf(" height %u rate %llu\n", vi.height, (unsigned long long)vi.rate);
    }
    return 0;
}

int main(int argc, char **argv)
{
    gz_tree_params_t p;
    if (argc < 2) { fprintf(stderr, "usage: see the top of tests/regtest/sweep_regtest.c\n"); return 2; }
    if (strcmp(argv[1], "params") == 0) {
        gz_tree_crypto_t cr;
        uint8_t internal[32], out_key[32];
        if (!params_for(&p)) return 2;
        gz_tree_secp_crypto(test_ctx(), &cr);
        keys();
        if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, N_MEMBERS, NULL, internal, out_key)) return 1;
        printf("funding %llu script 5120", (unsigned long long)p.funding_amount);
        print_hex(out_key, 32);
        printf("\n");
        return 0;
    }
    if (strcmp(argv[1], "build") == 0) {
        if (argc != 8) return 2;
        if (!setup(argv, 1) || !print_own() || !print_htlcs()) return 1;
        print_items();
        return check_done();
    }
    if (strcmp(argv[1], "run") == 0) {
        if (argc < 13) return 2;
        if (!setup(argv, 0)) return 1;
        return run(argc, argv);
    }
    if (strcmp(argv[1], "early") == 0) {
        static uint8_t buf[GZT_MAX_TX_BYTES];
        uint8_t txid[32];
        size_t len = 0;
        if (argc != 10) return 2;
        if (!setup(argv, 0)) return 1;
        if (!make_sweep((uint32_t)strtoul(argv[8], NULL, 10), strtoull(argv[9], NULL, 10), buf, sizeof buf, &len, txid)) return 1;
        printf("early txid ");
        print_txid(txid);
        printf(" tx ");
        print_hex(buf, len);
        printf("\n");
        return 0;
    }
    return 2;
}

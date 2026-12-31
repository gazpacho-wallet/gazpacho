/* The host's recovery on regtest: the driver of tests/regtest/hostrec_regtest.py (docs/design-2026-12/HOST-RECOVERY.md).
 * Each call is one start of a host's program: T1-4's solo tree built by the rules and signed with the test keys, the
 * host's commitments made and signed, its recovery engine (core/exit/exit_hostrec.c) taken from the saved record in
 * STATE alone, one round run on the view given on standard input, and every action printed. THE KEYS ARE TEST KEYS.
 *
 *   hostrec_regtest params                                       the funding's amount and script
 *   hostrec_regtest round STATE TXID VOUT E E_WD BALANCE [KILL]  one round; KILL 1: cut off before the first save is
 *                                                                written, 2: just after it, 3: after the first send
 *   hostrec_regtest payouts TXID VOUT E E_WD BALANCE             the signed payouts from E
 *   hostrec_regtest sweep TXID VOUT E E_WD BALANCE M             the test's own spend of the delayed output of member
 *                                                                M's commitment (no part of the product: the signer
 *                                                                has no purpose for it, D-hostrec-1)
 * The view, one fact a line: "tip H", "estimate R", "in NODE HEIGHT TXID", "out M HEIGHT TXID", "stopped M". */
#include "../tree/tree_test.h"
#include "exit_test_keys.h"
#include "gazpacho/channel.h"
#include "gazpacho/exit_hostrec.h"
#include "gazpacho/tree_import.h"
#include <unistd.h>

#define N 4u
static gz_tree_params_t PRM;
static gz_tree_t TREE;
static gz_payouts_t PS;
static gz_xhr_plan_t PLAN;
static gz_xhr_t X;
static uint8_t HOST[33], MEMBERS[N][33], SCR[N][34], SIGS[GZ_TREE_MAX_NODES][64], BUF[GZ_PAYOUT_TX_MAX];
static gz_ch_state_t ST[N];
static gz_ch_commit_t CM[N];
static uint8_t RAW[N][GZ_CH_MAX_TX_BYTES];
static size_t RAWLEN[N];

static void die(const char *why) { (void)check_done; fprintf(stderr, "hostrec_regtest: %s\n", why); exit(1); }
static void hex(const uint8_t *b, size_t n) { while (n--) printf("%02x", *b++); }
static void hex_txid(const uint8_t t[32]) { for (int i = 31; i >= 0; i--) printf("%02x", t[i]); }
static void read_txid(const char *s, uint8_t t[32])
{
    uint8_t b[32];
    if (unhex(s, b, 32) != 32) die("a txid");
    for (int i = 0; i < 32; i++) t[i] = b[31 - i];
}

static int check_sig(const uint8_t sig[64], const uint8_t msg[32], const uint8_t script[34])
{
    secp256k1_xonly_pubkey x;
    return secp256k1_xonly_pubkey_parse(test_ctx(), &x, script + 2) && secp256k1_schnorrsig_verify(test_ctx(), sig, msg, 32, &x);
}

/* The verify port: the tree's own sighash for these bytes, and the signature in them. */
static int verify(void *c, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    uint8_t bare[GZ_TREE_MAX_TX];
    size_t bl;
    int wit;
    (void)c;
    if (!gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !wit) return 0;
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        if (TREE.node[i].tx_len == bl && memcmp(TREE.node[i].tx, bare, bl) == 0)
            return TREE.node[i].spent_amount == amount && memcmp(TREE.node[i].spent_script, script, 34) == 0 &&
                   check_sig(tx + len - 68, TREE.node[i].sighash, script);
    return 0;
}

static void keys(uint8_t script[34], uint8_t internal[32])
{
    gz_terms_outer_t t;
    gz_tree_crypto_t cr;
    char label[64];
    t1_terms(&t);
    t.tree_feerate = 100;
    if (gz_tree_params_solo(&t, N, &PRM) != GZ_TREE_P_OK) die("the terms");
    for (uint32_t i = 0; i <= N; i++) {
        uint8_t sk[32];
        secp256k1_pubkey pk;
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", i);
        test_secret(label, sk);
        if (!gzst_xk_factory(test_ctx(), i, sk, &pk)) die("a key");
        test_pub(label, i == 0 ? HOST : MEMBERS[i - 1]);
        if (i) {
            uint8_t p[33];
            snprintf(label, sizeof label, "member %u payout", i);
            test_pub(label, p);
            SCR[i - 1][0] = 0x51; SCR[i - 1][1] = 0x20;
            memcpy(SCR[i - 1] + 2, p + 1, 32);
        }
    }
    gz_tree_secp_crypto(test_ctx(), &cr);
    script[0] = 0x51; script[1] = 0x20;
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, N, NULL, internal, script + 2)) die("the funding key");
}

static void build(char **a)                                /* TXID VOUT E E_WD BALANCE */
{
    gz_tree_crypto_t cr;
    gz_tree_build_in_t in;
    gz_xf_consts_t k;
    uint8_t internal[32];
    static const uint8_t scope[32] = { 0x77 };
    gz_xhr_err_t e;
    memset(&in, 0, sizeof in);
    keys(in.funding_script, internal);
    gz_tree_secp_crypto(test_ctx(), &cr);
    read_txid(a[0], in.funding_txid);
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.spare_rule = GZ_TREE_SPARE_RULE_0;
    in.capacity = PRM.capacity;
    in.funding_vout = (uint32_t)strtoul(a[1], NULL, 10);
    in.funding_amount = PRM.funding_amount;
    in.end_height = (uint32_t)strtoul(a[2], NULL, 10);
    in.levels = PRM.levels; in.n_levels = PRM.n_levels; in.fixed_levels = PRM.D; in.n_members = N;
    in.host_key = HOST; in.member_keys = (const uint8_t(*)[33])MEMBERS;
    in.tree_feerate = 100; in.lstock_csv = 144;
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK || gz_tree_payouts(&TREE, in.end_height, 100, &PS) != GZ_PAYOUT_OK)
        die("the tree");
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        if (!gzst_xk_sign_tree(test_ctx(), TREE.node[i].first, TREE.node[i].count, NULL, TREE.node[i].sighash, SIGS[i]))
            die("a tree signature");
    gz_xf_consts_signet(&k, 0);
    e = gz_xhr_plan(scope, &TREE, (const uint8_t(*)[64])SIGS, &PS, (const uint8_t(*)[34])SCR, BUF, sizeof BUF,
                    (uint32_t)strtoul(a[3], NULL, 10), &k, verify, NULL, &PLAN);
    if (e != GZ_XHR_OK) { fprintf(stderr, "plan %d\n", (int)e); die("the plan"); }
}

static void commitments(uint64_t balance)
{
    char label[64];
    for (uint32_t m = 0; m < N; m++) {
        gz_ch_state_t *st = &ST[m];
        gz_ch_out_t spent;
        gz_ch_tx_t tx;
        uint8_t msg[32], sig[64];
        memset(st, 0, sizeof *st);
        memset(&spent, 0, sizeof spent);
        if (!gz_tree_solo_channel(&TREE, m, st->funding_txid, &st->funding_vout, &st->funding_amount)) die("a channel");
        st->payout_reserve = gz_tree_payout_reserve(100);
        st->W = st->W_host = 144;
#define BP(side, field) snprintf(label, sizeof label, "hostrec " #side " %u " #field, m + 1); test_pub(label, st->side.field)
        BP(host, revocation); BP(host, delayed); BP(host, htlc); BP(host, anchor); BP(host, payment);
        BP(member, revocation); BP(member, delayed); BP(member, htlc); BP(member, anchor);
#undef BP
        snprintf(label, sizeof label, "hostrec member %u receive", m + 1); test_pub(label, st->member_K);
        snprintf(label, sizeof label, "hostrec member %u point", m + 1); test_pub(label, st->pcp_member);
        snprintf(label, sizeof label, "hostrec host %u point", m + 1); test_pub(label, st->pcp_host);
        st->member_balance = m == 0 ? balance : 0;
        st->commit_feerate = 100;
        st->penalty_rate = GZ_CH_PROTECT_RATE;
        st->leaf_form = GZ_CH_LEAF_FORM_SOLO;
        if (gz_ch_build_commitment(test_ctx(), st, GZ_CH_SIDE_HOST, &CM[m]) != GZ_CH_OK) die("a commitment");
        spent.value = st->funding_amount;
        spent.len = 34;
        memcpy(spent.script, TREE.node[TREE.leaf_state[m]].out_script[TREE.chan_vout[m]], 34);
        if (gz_ch_sighash(&CM[m].tx, &spent, 0, 0x00, NULL, msg) != GZ_CH_OK ||
            !gzst_xk_sign_tree(test_ctx(), m, 1, NULL, msg, sig) || !check_sig(sig, msg, spent.script)) die("a commitment's signature");
        tx = CM[m].tx;
        tx.in[0].n_wit = 1; tx.in[0].wit[0].len = 64;
        memcpy(tx.in[0].wit[0].b, sig, 64);
        if (gz_ch_tx_serialize(&tx, 1, RAW[m], sizeof RAW[m], &RAWLEN[m]) != GZ_CH_OK) die("a commitment's bytes");
    }
}

static int do_round(const char *state, int kill)
{
    static uint8_t rec[GZ_XHR_RECORD_MAX + 1];
    static gz_xhr_spend_t in[GZ_TREE_MAX_NODES], out[N];
    static gz_xhr_chan_t ch[N];
    gz_xhr_view_t v;
    gz_xhr_act_t a;
    char line[256], t[80];
    unsigned i, h;
    size_t len = 0;
    FILE *f = fopen(state, "rb");
    if (f) { len = fread(rec, 1, sizeof rec, f); fclose(f); }
    if ((f ? gz_xhr_restore(&X, &PLAN, rec, len) : gz_xhr_init(&X, &PLAN)) != GZ_XHR_OK) die("the record");
    memset(&v, 0, sizeof v);
    v.synced = 1; v.funding_height = 1; v.in = in; v.out = out; v.chan = ch;
    for (uint32_t m = 0; m < N; m++) {
        gz_xhr_chan_t *c = &ch[m];
        c->present = c->may_publish = 1;
        memcpy(c->own_txid, CM[m].txid, 32);
        c->tx = RAW[m]; c->len = RAWLEN[m];
        c->local_delay = CM[m].delay; c->local_value = CM[m].host_main;
        c->balance = ST[m].member_balance;
    }
    while (fgets(line, sizeof line, stdin)) {
        if (sscanf(line, "tip %u", &h) == 1) v.tip = v.t_dl = h;   /* the test's own node: its tip is counted */
        else if (sscanf(line, "estimate %u", &h) == 1) v.estimate = h;
        else if (sscanf(line, "in %u %u %79s", &i, &h, t) == 3 && i < TREE.n_nodes) { in[i].height = h; read_txid(t, in[i].txid); }
        else if (sscanf(line, "out %u %u %79s", &i, &h, t) == 3 && i < N) { out[i].height = h; read_txid(t, out[i].txid); }
        else if (sscanf(line, "stopped %u", &i) == 1 && i < N) ch[i].stopped = 1;
        else die("the view");
    }
    /* the count of each spend, as the test's own node counts it at this tip: its confirmations */
    for (i = 0; i < TREE.n_nodes; i++) in[i].conf = in[i].height && in[i].height <= v.tip ? v.tip - in[i].height + 1u : 0;
    for (i = 0; i < N; i++) out[i].conf = out[i].height && out[i].height <= v.tip ? v.tip - out[i].height + 1u : 0;
    gz_xhr_round(&X);
    while (gz_xhr_next(&X, &v, &a) != GZ_XHR_NONE) {
        switch (a.kind) {
        case GZ_XHR_SAVE:
            if (kill == 1) { printf("killed\n"); return 0; }
            len = gz_xhr_encode(&X, rec, sizeof rec);
            snprintf(line, sizeof line, "%s.new", state);
            if (!len || !(f = fopen(line, "wb")) || fwrite(rec, 1, len, f) != len || fflush(f) || fsync(fileno(f)) ||
                fclose(f) || rename(line, state)) die("the save");
            if (kill == 2) { printf("killed\n"); return 0; }
            gz_xhr_saved(&X);
            printf("saved\n");
            break;
        case GZ_XHR_NOTICE: printf("notice %u from %u by %u\n", a.member, a.force_from, a.force_by); break;
        case GZ_XHR_STOP: printf("stop %u\n", a.member); break;
        case GZ_XHR_LOSS_VOID: printf("void %u\n", a.member); break;
        case GZ_XHR_LOSS: printf("loss %u height %u\n", a.member, a.height); break;
        case GZ_XHR_ALERT: printf("alert %u why %d\n", a.member, (int)a.why); break;
        default:
            printf("send %d member %u fee %llu vsize %llu txid ", (int)a.node, a.member, (unsigned long long)a.fee,
                   (unsigned long long)a.vsize);
            hex_txid(a.txid);
            printf(" tx ");
            hex(a.tx, a.len);
            printf(" child ");
            if (a.child_len) hex(a.child, a.child_len); else printf("-");
            printf("\n");
            if (kill == 3) { printf("killed\n"); return 0; }
        }
    }
    for (uint32_t m = 0; m < N; m++) {
        gz_xhr_where_t w;
        (void)gz_xhr_where(&X, &v, m, &w);
        printf("where %u place %d final %d vout %u value %llu from %u txid ", m, (int)w.place, w.final, w.vout,
               (unsigned long long)w.value, w.spend_from);
        hex_txid(w.txid);
        printf("\n");
    }
    return 0;
}

static int do_payouts(void)
{
    for (uint32_t i = 0; i < PS.n; i++) {
        const gz_payout_t *p = &PS.p[i];
        uint8_t txid[32], sh[32], sig[64];
        size_t len;
        if (gz_payout_tx(&PS, p, (const uint8_t(*)[34])SCR, BUF, sizeof BUF, &len, txid, sh) != GZ_PAYOUT_OK ||
            !gzst_xk_sign_tree(test_ctx(), p->first, p->count, NULL, sh, sig) || !check_sig(sig, sh, p->spent_script)) die("a payout");
        printf("payout kind %u first %u txid ", p->kind, p->first);
        hex_txid(txid);
        printf(" tx ");
        hex(BUF, 4); printf("0001"); hex(BUF + 4, len - 8); printf("0140"); hex(sig, 64); hex(BUF + len - 4, 4);
        printf("\n");
    }
    return 0;
}

/* The delay leaf's spend of m's to_local, to a P2TR of a host test key; fee 20. */
static int do_sweep(uint32_t m)
{
    gz_ch_tx_t tx;
    gz_ch_out_t spent;
    gz_ch_script_t d, r;
    uint8_t ld[32], lr[32], root[32], q[32], pre[66], add[32], sk[32], sh[32], sig[64], txid[32], hp[33];
    static uint8_t raw[GZ_CH_MAX_TX_BYTES];
    char label[64];
    int parity = 0;
    size_t len;
    if (m >= N || !gz_ch_script_delay(CM[m].delayed, CM[m].delay, &d) || !gz_ch_script_revoke(CM[m].delayed, CM[m].revocation, &r)) die("the leaves");
    gz_ch_tapleaf(d.b, d.len, ld); gz_ch_tapleaf(r.b, r.len, lr); gz_ch_tapbranch(ld, lr, root);
    if (gz_ch_taproot(test_ctx(), gz_ch_nums_x(), root, q, &parity) != GZ_CH_OK) die("the output");
    memset(&tx, 0, sizeof tx);
    memset(&spent, 0, sizeof spent);
    spent = CM[m].tx.out[0];
    if (memcmp(spent.script + 2, q, 32) != 0) die("not the delayed output");
    tx.version = 2; tx.n_in = 1; tx.n_out = 1;
    memcpy(tx.in[0].txid, CM[m].txid, 32);
    tx.in[0].sequence = CM[m].delay;
    tx.out[0].value = spent.value - 20; tx.out[0].len = 34;
    test_pub("hostrec host wallet", hp);
    tx.out[0].script[0] = 0x51; tx.out[0].script[1] = 0x20; memcpy(tx.out[0].script + 2, hp + 1, 32);
    snprintf(label, sizeof label, "hostrec host %u delayed", m + 1);
    test_secret(label, sk);
    memcpy(pre, ST[m].pcp_host, 33); memcpy(pre + 33, ST[m].host.delayed, 33);
    gz_ch_sha256(pre, 66, add);
    if (gz_ch_sighash(&tx, &spent, 0, 0x00, ld, sh) != GZ_CH_OK || !gzst_xk_sign_key(test_ctx(), sk, add, 0, sh, sig)) die("the sweep's signature");
    tx.in[0].n_wit = 3;
    tx.in[0].wit[0].len = 64; memcpy(tx.in[0].wit[0].b, sig, 64);
    tx.in[0].wit[1].len = d.len; memcpy(tx.in[0].wit[1].b, d.b, d.len);
    tx.in[0].wit[2].len = 65;
    tx.in[0].wit[2].b[0] = (uint8_t)(0xc0 | (parity & 1));
    memcpy(tx.in[0].wit[2].b + 1, gz_ch_nums_x(), 32);
    memcpy(tx.in[0].wit[2].b + 33, lr, 32);
    if (gz_ch_tx_serialize(&tx, 1, raw, sizeof raw, &len) != GZ_CH_OK || gz_ch_tx_txid(&tx, txid) != GZ_CH_OK) die("the sweep");
    printf("sweep %u value %llu txid ", m, (unsigned long long)tx.out[0].value);
    hex_txid(txid);
    printf(" tx ");
    hex(raw, len);
    printf("\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "params") == 0) {
        uint8_t script[34], internal[32];
        keys(script, internal);
        printf("%llu ", (unsigned long long)PRM.funding_amount);
        hex(script, 34);
        printf("\n");
        return 0;
    }
    if (argc >= 8 && strcmp(argv[1], "round") == 0) {
        build(argv + 3);
        commitments(strtoull(argv[7], NULL, 10));
        return do_round(argv[2], argc > 8 ? atoi(argv[8]) : 0);
    }
    if (argc >= 7 && (strcmp(argv[1], "payouts") == 0 || strcmp(argv[1], "sweep") == 0)) {
        build(argv + 2);
        commitments(strtoull(argv[6], NULL, 10));
        return argv[1][0] == 'p' ? do_payouts() : do_sweep(argc > 7 ? (uint32_t)atoi(argv[7]) : 0);
    }
    fprintf(stderr, "usage: see the top of tests/regtest/hostrec_regtest.c\n");
    return 2;
}

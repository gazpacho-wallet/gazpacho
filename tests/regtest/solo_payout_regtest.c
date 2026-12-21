/* solo_payout_regtest: the solo tree's end-date payouts (solo-4; exit.md
 * 6.4a; SOLO-TREE.md 6) for a real regtest node, driven by
 * tests/regtest/solo_payout_regtest.py. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. Every fee
 * number the procedure uses is [TENTATIVE, owner to confirm]
 * (gz_xso_params_default). THE KEYS ARE TEST KEYS (terms.md section 11);
 * never use them for coins.
 *
 *   solo_payout_regtest params RATE
 *       -> "funding R script HEX"   (R_S(root) of T1-4's solo tree at RATE)
 *   solo_payout_regtest build RATE TXID VOUT AMOUNT E
 *       TXID in display order. Builds T1-4's solo tree with the rules
 *       (core/tree, leaf form SOLO), runs the member's prefix check against
 *       the import, signs every tree transaction and every payout
 *       (gz_tree_payouts: the distribution, each tree payout, each channel
 *       payout) with the host and the members under the spent output
 *       (MuSig2 key path), and prints
 *         "node I parent P vout V txid T tx HEX"
 *         "payout K kind K node N vout V first F count C vsize Z fee F txid T tx HEX"
 *         "pays K M AMOUNT INDEX SCRIPT"   (payout K's output INDEX to member M)
 *         "chan M node I vout V amount A"
 *   solo_payout_regtest child TXID VOUT AMOUNT FEE MEMBER LOCKTIME
 *       A child of a payout spending member MEMBER's own output (TXID:VOUT,
 *       worth AMOUNT) with its payout key: version 3, one input, one output
 *       of AMOUNT - FEE to the member's payout script, lock time LOCKTIME
 *       (a fresh txid at the same fee). -> "child txid T vsize Z tx HEX"
 *   solo_payout_regtest hostcommit TXID VOUT AMOUNT SCRIPT MEMBER B RATE
 *       A stand-in for the host's commitment on member MEMBER's channel
 *       output (the competitor of 6.4a step 3): version 3, nSequence 1,
 *       paying exactly B to the member's payout script, the rest less its
 *       fee at RATE and a 240-sat P2A to the host's payout script; signed by
 *       the host and the member (CN-2). -> "hostcommit txid T vsize Z tx HEX"
 *   solo_payout_regtest decide STATE PRESET KIND OWN VSIZE FEE TIP CONFIRMED CANSIGN OWEDKNOWN OWED CAP SERVER...
 *       One tip of the procedure (core/exit/exit_solo.c) for one payout;
 *       STATE is a file holding the procedure's state between calls (made
 *       on the first). SERVER is "EST,CONFLICT,TXID,PKGFEE,PKGVSIZE,HC" with
 *       EST 0 for no answer, CONFLICT 0/1/2, TXID display order or "-".
 *       -> "action A fee F automatic U save S verdict V estimate R"
 *          and one "event KIND log L alert A text TEXT" per event.
 *   solo_payout_regtest signed STATE TXID FEE
 *   solo_payout_regtest preview STATE TIP CANSIGN SERVER...
 *       -> "preview y Y has_y H possible P limit L z Z" or "refused CODE"
 *   solo_payout_regtest confirm STATE TIP CANSIGN AMOUNT SERVER...
 *       the preview at TIP, then the person's confirm of AMOUNT.
 *       -> "confirm code C action A fee F"
 * Exit 0 on success, 1 on a refusal, 2 on bad arguments. */
#include "../tree/tree_test.h"
#include "exit_test_keys.h"
#include "gazpacho/exit_solo.h"
#include "gazpacho/tree_import.h"
#include "superscalar/tx_builder.h"

#define N 4u

static gz_tree_t TREE;
static gz_tree_import_t IMPORT;
static gz_payouts_t PAY;
static gz_tree_params_t PRM;
static uint8_t HOST[33], MEMBERS[N][33], SCRIPTS[N][34], HOST_PAY[34];

static void print_hex(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) printf("%02x", b[i]);
}

static void print_txid(const uint8_t txid[32])
{
    for (int j = 31; j >= 0; j--) printf("%02x", txid[j]);
}

static int txid_in(const char *s, uint8_t out[32])
{
    if (strlen(s) != 64) return 0;
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (sscanf(s + 2 * (31 - i), "%2x", &v) != 1) return 0;
        out[i] = (uint8_t)v;
    }
    return 1;
}

static int params_for(uint64_t rate)
{
    gz_terms_outer_t t;
    t1_terms(&t);
    t.tree_feerate = (uint32_t)rate;
    return gz_tree_params_solo(&t, N, &PRM) == GZ_TREE_P_OK && PRM.leaf_form == GZ_TREE_LEAF_FORM_SOLO;
}

/* The host and members [first, first + count), MuSig2 key path (signed under
 * signer/, gzst_xk_sign_tree), checked under `spent`. */
static int sign(uint32_t first, uint32_t count, const uint8_t *merkle, const uint8_t sighash[32], const uint8_t spent[34],
                uint8_t sig[64])
{
    secp256k1_xonly_pubkey x;
    return gzst_xk_sign_tree(test_ctx(), first, count, merkle, sighash, sig)
           && secp256k1_xonly_pubkey_parse(test_ctx(), &x, spent + 2)
           && secp256k1_schnorrsig_verify(test_ctx(), sig, sighash, 32, &x);
}

/* The witness form of an unsigned one-input transaction and its signature. */
static size_t signed_form(const uint8_t *tx, size_t len, const uint8_t sig[64], uint8_t *out)
{
    size_t at = 0;
    memcpy(out, tx, 4); at = 4;
    out[at++] = 0; out[at++] = 1;
    memcpy(out + at, tx + 4, len - 8); at += len - 8;
    out[at++] = 1; out[at++] = 64;
    memcpy(out + at, sig, 64); at += 64;
    memcpy(out + at, tx + len - 4, 4); at += 4;
    return at;
}

static uint64_t vsize_of(size_t unsigned_len)
{
    /* weight: the stripped bytes x 4, plus the marker, flag and one 64-byte item (2 + 1 + 1 + 64) */
    uint64_t w = (uint64_t)unsigned_len * 4u + 68u;
    return (w + 3u) / 4u;
}

static void le32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void le64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

typedef struct { uint64_t value; const uint8_t *spk; size_t spk_len; } out_t;

/* A version-3 one-input transaction, unsigned. */
static size_t raw_tx(const uint8_t txid[32], uint32_t vout, uint32_t seq, const out_t *outs, size_t n_out,
                     uint32_t locktime, uint8_t *tx)
{
    size_t at = 0;
    le32(tx, 3); at = 4;
    tx[at++] = 1;
    memcpy(tx + at, txid, 32); at += 32;
    le32(tx + at, vout); at += 4;
    tx[at++] = 0;
    le32(tx + at, seq); at += 4;
    tx[at++] = (uint8_t)n_out;
    for (size_t i = 0; i < n_out; i++) {
        le64(tx + at, outs[i].value); at += 8;
        tx[at++] = (uint8_t)outs[i].spk_len;
        memcpy(tx + at, outs[i].spk, outs[i].spk_len); at += outs[i].spk_len;
    }
    le32(tx + at, locktime); at += 4;
    return at;
}

static void tx_id(const uint8_t *tx, size_t len, uint8_t txid[32])
{
    gz_tx_txid(tx, len, txid);
}

static void keys(void)
{
    char label[64];
    for (uint32_t i = 0; i <= N; i++) {
        uint8_t sk[32];
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", i);
        test_secret(label, sk);
        if (!gzst_xk_factory(test_ctx(), i, sk, NULL)) exit(1);
        if (i == 0) test_pub(label, HOST);
        else test_pub(label, MEMBERS[i - 1]);
    }
    for (uint32_t i = 0; i < N; i++) {
        uint8_t pub[33], sk[32];
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        test_secret(label, sk);
        if (!gzst_xk_payout(test_ctx(), i, sk)) exit(1);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
    }
    {
        uint8_t hp[33];
        test_pub("host payout", hp);
        HOST_PAY[0] = 0x51; HOST_PAY[1] = 0x20;
        memcpy(HOST_PAY + 2, hp + 1, 32);
    }
}

static int cmd_build(char **argv, uint64_t rate, const uint8_t out_key[32])
{
    gz_tree_crypto_t cr;
    gz_tree_build_in_t in;
    gz_tree_secp_crypto(test_ctx(), &cr);
    memset(&in, 0, sizeof in);
    if (!txid_in(argv[3], in.funding_txid)) return 2;
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.spare_rule = GZ_TREE_SPARE_RULE_0;
    in.capacity = PRM.capacity;
    in.funding_vout = (uint32_t)strtoul(argv[4], NULL, 10);
    in.funding_amount = strtoull(argv[5], NULL, 10);
    uint32_t E = (uint32_t)strtoul(argv[6], NULL, 10);
    in.end_height = E;
    in.levels = PRM.levels;
    in.n_levels = PRM.n_levels;
    in.fixed_levels = PRM.D;
    in.n_members = N;
    in.host_key = HOST;
    in.member_keys = (const uint8_t(*)[33])MEMBERS;
    in.tree_feerate = rate;
    in.lstock_csv = 144;
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, out_key, 32);
    if (in.funding_amount != PRM.funding_amount) { fprintf(stderr, "the amount is not R_S(root)\n"); return 1; }
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK || TREE.leaf_form != GZ_TREE_LEAF_FORM_SOLO) {
        fprintf(stderr, "the rules refuse the solo tree\n");
        return 1;
    }
    if (gz_tree_import_build(test_ctx(), &in, &IMPORT) != GZ_TREE_I_OK
        || gz_tree_solo_prefix_check(&in, &TREE, &IMPORT, NULL) != GZ_CHK_OK) {
        fprintf(stderr, "the prefix check against the import fails\n");
        return 1;
    }
    for (uint32_t i = 0; i < TREE.n_nodes; i++) {
        static uint8_t stx[GZ_TREE_MAX_TX + 80];
        const gz_tree_node_t *nd = &TREE.node[i];
        uint8_t sig[64];
        if (nd->nsequence != 1 || !sign(nd->first, nd->count, NULL, nd->sighash, nd->spent_script, sig)) {
            fprintf(stderr, "node %u: no signature\n", i);
            return 1;
        }
        size_t sl = signed_form(nd->tx, nd->tx_len, sig, stx);
        printf("node %u parent %d vout %u txid ", i, nd->parent, nd->parent_vout);
        print_txid(nd->txid);
        printf(" tx ");
        print_hex(stx, sl);
        printf("\n");
    }
    if (gz_tree_payouts(&TREE, E, rate, &PAY) != GZ_PAYOUT_OK) { fprintf(stderr, "no payouts\n"); return 1; }
    for (uint32_t k = 0; k < PAY.n; k++) {
        static uint8_t tx[GZ_PAYOUT_TX_MAX], stx[GZ_PAYOUT_TX_MAX + 80];
        const gz_payout_t *q = &PAY.p[k];
        uint8_t txid[32], sighash[32], sig[64];
        size_t len;
        if (gz_payout_tx(&PAY, q, (const uint8_t(*)[34])SCRIPTS, tx, sizeof tx, &len, txid, sighash) != GZ_PAYOUT_OK) return 1;
        if (!sign(q->first, q->count, q->has_merkle ? q->merkle : NULL, sighash, q->spent_script, sig)) {
            fprintf(stderr, "payout %u: no signature\n", k);
            return 1;
        }
        size_t sl = signed_form(tx, len, sig, stx);
        printf("payout %u kind %u node %d vout %u first %u count %u vsize %llu fee %llu txid ", k, q->kind, q->node,
               q->spent_vout, q->first, q->count, (unsigned long long)vsize_of(len), (unsigned long long)q->fee);
        print_txid(txid);
        printf(" tx ");
        print_hex(stx, sl);
        printf("\n");
        for (uint32_t m = q->first; m < (uint32_t)q->first + q->count; m++) {
            printf("pays %u %u %llu %u ", k, m, (unsigned long long)gz_payout_amount(&PAY, q, m), m - q->first);
            print_hex(SCRIPTS[m], 34);
            printf("\n");
        }
    }
    for (uint32_t m = 0; m < N; m++) {
        uint8_t txid[32];
        uint32_t vout;
        uint64_t amount;
        if (!gz_tree_solo_channel(&TREE, m, txid, &vout, &amount) || amount != PRM.capacity) return 1;
        printf("chan %u node %d vout %u amount %llu\n", m, TREE.leaf_state[m], vout, (unsigned long long)amount);
    }
    return check_done();
}

static int cmd_child(char **argv)
{
    uint8_t txid[32], tx[256], stx[400], cid[32], sighash[32], sig[64];
    if (!txid_in(argv[2], txid)) return 2;
    uint32_t vout = (uint32_t)strtoul(argv[3], NULL, 10);
    uint64_t amount = strtoull(argv[4], NULL, 10), fee = strtoull(argv[5], NULL, 10);
    uint32_t m = (uint32_t)strtoul(argv[6], NULL, 10), lock = (uint32_t)strtoul(argv[7], NULL, 10);
    if (m >= N || fee >= amount || amount - fee < 546) return 2;
    out_t o = { amount - fee, SCRIPTS[m], 34 };
    size_t len = raw_tx(txid, vout, 0xfffffffdu, &o, 1, lock, tx);
    if (!compute_taproot_sighash(sighash, tx, len, 0, SCRIPTS[m], 34, amount, 0xfffffffdu)) return 1;
    if (!gzst_xk_sign_payout(test_ctx(), m, sighash, sig)) return 1;
    {
        secp256k1_xonly_pubkey x;
        if (!secp256k1_xonly_pubkey_parse(test_ctx(), &x, SCRIPTS[m] + 2)
            || !secp256k1_schnorrsig_verify(test_ctx(), sig, sighash, 32, &x))
            return 1;
    }
    tx_id(tx, len, cid);
    size_t sl = signed_form(tx, len, sig, stx);
    printf("child txid ");
    print_txid(cid);
    printf(" vsize %llu tx ", (unsigned long long)vsize_of(len));
    print_hex(stx, sl);
    printf("\n");
    return 0;
}

static int cmd_hostcommit(char **argv)
{
    uint8_t txid[32], tx[256], stx[400], cid[32], sighash[32], sig[64], spent[34];
    static const uint8_t p2a[4] = { 0x51, 0x02, 0x4e, 0x73 };
    if (!txid_in(argv[2], txid)) return 2;
    uint32_t vout = (uint32_t)strtoul(argv[3], NULL, 10);
    uint64_t amount = strtoull(argv[4], NULL, 10);
    uint32_t m = (uint32_t)strtoul(argv[6], NULL, 10);
    uint64_t b = strtoull(argv[7], NULL, 10), rate = strtoull(argv[8], NULL, 10);
    if (m >= N || b + 240 + 546 >= amount || strlen(argv[5]) != 68 || unhex(argv[5], spent, 34) != 34) return 2;
    /* the channel output's script (the node's view of the held tree's output, CN-1a): KeyAgg(host, member) */
    out_t o[3] = { { b, SCRIPTS[m], 34 }, { 0, HOST_PAY, 34 }, { 240, p2a, 4 } };
    size_t len = raw_tx(txid, vout, 1, o, 3, 0, tx);
    uint64_t fee = (rate * vsize_of(len) + 999) / 1000;
    o[1].value = amount - b - 240 - fee;
    len = raw_tx(txid, vout, 1, o, 3, 0, tx);
    if (!compute_taproot_sighash(sighash, tx, len, 0, spent, 34, amount, 1)) return 1;
    if (!sign(m, 1, NULL, sighash, spent, sig)) return 1;
    tx_id(tx, len, cid);
    size_t sl = signed_form(tx, len, sig, stx);
    printf("hostcommit txid ");
    print_txid(cid);
    printf(" vsize %llu fee %llu tx ", (unsigned long long)vsize_of(len), (unsigned long long)fee);
    print_hex(stx, sl);
    printf("\n");
    return 0;
}

/* ---- the procedure, one call per tip -------------------------------------------- */

typedef struct {
    uint8_t preset;
    gz_xso_state_t st;
} saved_t;

static int load_state(const char *path, saved_t *s)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(s, 1, sizeof *s, f);
    fclose(f);
    return n == sizeof *s;
}

static int save_state(const char *path, const saved_t *s)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    size_t n = fwrite(s, 1, sizeof *s, f);
    return fclose(f) == 0 && n == sizeof *s;
}

static int parse_servers(char **argv, int argc, int at, gz_xso_obs_t *o)
{
    o->n_servers = 0;
    for (int i = at; i < argc; i++) {
        gz_xso_server_t *s;
        char txid[80];
        unsigned long long est, kind, fee, vs, hc;
        if (o->n_servers >= GZ_XSO_MAX_SERVERS) return 0;
        s = &o->srv[o->n_servers++];
        memset(s, 0, sizeof *s);
        if (sscanf(argv[i], "%llu,%llu,%70[^,],%llu,%llu,%llu", &est, &kind, txid, &fee, &vs, &hc) != 6) return 0;
        s->answered = est != 0;
        s->estimate = (uint32_t)est;
        s->conflict = (uint8_t)kind;
        if (kind && !txid_in(txid, s->txid)) return 0;
        s->pkg_fee = fee;
        s->pkg_vsize = (uint32_t)vs;
        s->host_commitment = (uint8_t)hc;
    }
    return 1;
}

static void print_decision(const gz_xso_decision_t *d)
{
    printf("action %u fee %llu automatic %u save %u verdict %u estimate %u\n", d->action, (unsigned long long)d->fee,
           d->automatic, d->save, d->verdict, d->estimate);
    for (uint8_t i = 0; i < d->n_ev; i++) {
        char text[256];
        gz_xso_log_text(&d->ev[i], text, sizeof text);
        printf("event %u log %u alert %u text %s\n", d->ev[i].kind, d->ev[i].log, d->ev[i].alert, text);
    }
}

static gz_xso_params_t PARAMS;

static int cmd_decide(int argc, char **argv)
{
    saved_t s;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_setting_t set;
    gz_xso_limits_t lim;
    if (argc < 14) return 2;
    if (!load_state(argv[2], &s)) {
        gz_xso_payout_t po;
        memset(&po, 0, sizeof po);
        memset(&s, 0, sizeof s);
        s.preset = (uint8_t)strtoul(argv[3], NULL, 10);
        po.kind = (uint8_t)strtoul(argv[4], NULL, 10);
        po.own_amount = strtoull(argv[5], NULL, 10);
        po.vsize = (uint32_t)strtoul(argv[6], NULL, 10);
        po.fee = strtoull(argv[7], NULL, 10);
        memset(po.txid, 0x50, 32);
        if (gz_xso_init(&s.st, GZ_TREE_LEAF_FORM_SOLO, &po) != GZ_XSO_OK) return 2;
    }
    memset(&o, 0, sizeof o);
    o.tip = (uint32_t)strtoul(argv[8], NULL, 10);
    o.confirmed = (uint8_t)strtoul(argv[9], NULL, 10);
    o.can_sign = (uint8_t)strtoul(argv[10], NULL, 10);
    o.owed_known = (uint8_t)strtoul(argv[11], NULL, 10);
    o.owed_sat = strtoull(argv[12], NULL, 10);
    o.fee_cap = strtoull(argv[13], NULL, 10);
    if (!parse_servers(argv, argc, 14, &o)) return 2;
    memset(&set, 0, sizeof set);
    set.preset = s.preset;
    gz_xso_limits_of(&PARAMS, &set, &lim);
    if (gz_xso_tip(&PARAMS, &lim, &s.st, &o, &d) != GZ_XSO_OK) return 1;
    print_decision(&d);
    return save_state(argv[2], &s) ? 0 : 1;
}

static int cmd_signed(int argc, char **argv)
{
    saved_t s;
    uint8_t txid[32];
    if (argc != 5 || !load_state(argv[2], &s) || !txid_in(argv[3], txid)) return 2;
    if (gz_xso_child_signed(&PARAMS, &s.st, txid, strtoull(argv[4], NULL, 10)) != 1) return 1;   /* never a child it would forget */
    return save_state(argv[2], &s) ? 0 : 1;
}

static int cmd_preview(int argc, char **argv, int confirm)
{
    saved_t s;
    gz_xso_obs_t o;
    gz_xso_preview_t pv;
    gz_xso_decision_t d;
    int at = confirm ? 6 : 5, rc;
    uint8_t rid[16];
    if (argc < at || !load_state(argv[2], &s)) return 2;
    memset(&o, 0, sizeof o);
    o.tip = (uint32_t)strtoul(argv[3], NULL, 10);
    o.can_sign = (uint8_t)strtoul(argv[4], NULL, 10);
    if (!parse_servers(argv, argc, at, &o)) return 2;
    rc = gz_xso_preview(&PARAMS, &s.st, &o, &pv);
    if (!confirm) {
        if (rc != GZ_XSO_OK) printf("refused %d\n", rc);
        else
            printf("preview y %llu has_y %u possible %u limit %llu z %llu\n", (unsigned long long)pv.y, pv.has_y,
                   pv.possible, (unsigned long long)pv.limit, (unsigned long long)pv.z);
        return 0;
    }
    memset(rid, 0x52, sizeof rid);
    if (rc != GZ_XSO_OK) { printf("confirm code %d action 0 fee 0\n", rc); return 0; }
    rc = gz_xso_confirm(&PARAMS, &s.st, &o, &pv, strtoull(argv[5], NULL, 10), rid, &d);
    printf("confirm code %d action %u fee %llu\n", rc, rc == GZ_XSO_OK ? d.action : 0,
           rc == GZ_XSO_OK ? (unsigned long long)d.fee : 0ull);
    return save_state(argv[2], &s) ? 0 : 1;
}

int main(int argc, char **argv)
{
    gz_tree_crypto_t cr;
    uint8_t internal[32], out_key[32];
    if (argc < 2) { fprintf(stderr, "usage: see the top of tests/regtest/solo_payout_regtest.c\n"); return 2; }
    gz_xso_params_default(&PARAMS);
    if (strcmp(argv[1], "decide") == 0) return cmd_decide(argc, argv);
    if (strcmp(argv[1], "signed") == 0) return cmd_signed(argc, argv);
    if (strcmp(argv[1], "preview") == 0) return cmd_preview(argc, argv, 0);
    if (strcmp(argv[1], "confirm") == 0) return cmd_preview(argc, argv, 1);
    keys();
    if (strcmp(argv[1], "child") == 0) return argc == 8 ? cmd_child(argv) : 2;
    if (strcmp(argv[1], "hostcommit") == 0) return argc == 9 ? cmd_hostcommit(argv) : 2;
    if (argc < 3) return 2;
    uint64_t rate = strtoull(argv[2], NULL, 10);
    if (rate < 100 || rate > 1000000 || !params_for(rate)) { fprintf(stderr, "no T1-4 solo tree\n"); return 2; }
    gz_tree_secp_crypto(test_ctx(), &cr);
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, N, NULL, internal, out_key)) return 1;
    if (strcmp(argv[1], "params") == 0) {
        printf("funding %llu script 5120", (unsigned long long)PRM.funding_amount);
        print_hex(out_key, 32);
        printf("\n");
        return 0;
    }
    if (strcmp(argv[1], "build") == 0 && argc == 7) return cmd_build(argv, rate, out_key);
    fprintf(stderr, "bad arguments\n");
    return 2;
}

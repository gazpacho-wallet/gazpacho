/* solo_regtest: a T1-4 solo tree (terms.md 4.2b; SOLO-TREE.md), its
 * channels' pre-signed spends and the sockpuppet's fresh spend, signed with
 * the test keys, for a real regtest node (tests/regtest/solo_regtest.py,
 * SOLO-TREE.md 6 solo-3: RS-2, RS-2b, RS-2c). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 * THE KEYS ARE TEST KEYS (terms.md section 11); never use them for coins.
 *
 *   solo_regtest params RATE
 *       -> "funding R script HEX capacity C"  (R_S(root) of T1-4's solo tree
 *          at RATE sat/kvB; HEX the funding script; C = channel_sat + P(RATE))
 *   solo_regtest build RATE TXID VOUT AMOUNT E BALANCE
 *       TXID in display order. Builds the solo tree with the rules
 *       (core/tree, leaf form SOLO) and runs the member's prefix check
 *       against the import (gz_tree_solo_prefix_check); signs every tree
 *       transaction with the host and the members under it. Then, for every
 *       member m (from 0), on its channel (gz_tree_solo_channel, CN-1a):
 *         - its own commitment 0, built by core/channel with the solo leaf
 *           form (CN-1b: nSequence 1), and the same commitment built with
 *           the leaf-pair form (nSequence 0xFFFFFFFE), member balance BALANCE;
 *         - its release at b = 0 (01-early-leave.md 4.3 b', not specified
 *           yet; D-solo3rt-1): v3, nSequence 1, lock time 0, the whole
 *           channel less fee(R) and a 240-sat P2A to the host's payout script;
 *         - a fresh spend at nSequence 0 (RS-2c; revssb L1), what the host and
 *           that member can sign together: v3, exactly 1,000 vB, fee
 *           ceil(RATE x 1000 / 1000), 21 outputs to the host's payout script
 *           and an 18-byte OP_RETURN.
 *       Every spend of a channel output is a MuSig2 key-path signature of the
 *       host and member m (CN-2: KeyAgg(host, member), BIP 86), made by
 *       signer/tests/exit_test_keys.c (under signer/) and checked under
 *       the spent output's own key. Prints
 *         "node I parent P vout V txid T tx HEX"
 *         "chan M node I vout V amount A script HEX"
 *         "commit M form solo|pair seq S fee F vsize Z txid T tx HEX"
 *         "release M fee F host A script HEX txid T tx HEX"
 *         "puppet M fee F txid T tx HEX"
 * Exit 0 on success, 1 on a refusal, 2 on bad arguments. */
#include "../tree/tree_test.h"
#include "gazpacho/channel.h"
#include "gazpacho/tree_import.h"
#include "exit_test_keys.h"

#define N 4u

static gz_tree_t TREE;
static gz_tree_import_t IMPORT;
static gz_tree_params_t PRM;
static uint8_t HOST[33], MEMBERS[N][33], HOST_PAY[34];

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

/* T1's terms for four members, shape [3] (two last transactions), at `rate`. */
static int params_for(uint64_t rate)
{
    gz_terms_outer_t t;
    t1_terms(&t);
    t.tree_feerate = (uint32_t)rate;
    return gz_tree_params_solo(&t, N, &PRM) == GZ_TREE_P_OK && PRM.leaf_form == GZ_TREE_LEAF_FORM_SOLO;
}

/* Sign `sighash` as the host and members [first, first + count) (BIP 86
 * aggregate; the signing is signer/tests/exit_test_keys.c's, under signer/),
 * and check the signature under the x-only key of `spent`. */
static int sign(uint32_t first, uint32_t count, const uint8_t sighash[32], const uint8_t spent[34], uint8_t sig[64])
{
    secp256k1_xonly_pubkey x;
    return gzst_xk_sign_tree(test_ctx(), first, count, NULL, sighash, sig)
           && secp256k1_xonly_pubkey_parse(test_ctx(), &x, spent + 2)
           && secp256k1_schnorrsig_verify(test_ctx(), sig, sighash, 32, &x);
}

static void print_signed_tree(const uint8_t *tx, size_t len, const uint8_t sig[64])
{
    print_hex(tx, 4);
    printf("0001");
    print_hex(tx + 4, len - 8);
    printf("0140");
    print_hex(sig, 64);
    print_hex(tx + len - 4, 4);
}

/* Sign input 0 of a one-input channel transaction spending member m's
 * channel output `spent` as host and member m, put the signature in its
 * witness, and print "txid T tx HEX". */
static int sign_and_print(gz_ch_tx_t *tx, uint32_t m, const gz_ch_out_t *spent)
{
    static uint8_t raw[GZ_CH_MAX_TX_BYTES];
    uint8_t msg[32], sig[64], txid[32];
    size_t len;
    if (gz_ch_sighash(tx, spent, 0, 0x00, NULL, msg) != GZ_CH_OK || !sign(m, 1, msg, spent->script, sig)) return 0;
    tx->in[0].n_wit = 1;
    tx->in[0].wit[0].len = 64;
    memcpy(tx->in[0].wit[0].b, sig, 64);
    if (gz_ch_tx_txid(tx, txid) != GZ_CH_OK || gz_ch_tx_serialize(tx, 1, raw, sizeof raw, &len) != GZ_CH_OK) return 0;
    printf("txid ");
    print_txid(txid);
    printf(" tx ");
    print_hex(raw, len);
    printf("\n");
    return 1;
}

/* Channel state 0 of member m's channel: the basepoints and points are test
 * keys (only valid keys matter for the bytes); the factory's leaf form `form`. */
static void chan_state(uint32_t m, const uint8_t txid[32], uint32_t vout, uint64_t amount, uint64_t rate,
                       uint64_t balance, uint8_t form, gz_ch_state_t *st)
{
    char label[64];
    memset(st, 0, sizeof *st);
    memcpy(st->funding_txid, txid, 32);
    st->funding_vout = vout;
    st->funding_amount = amount;
    st->payout_reserve = gz_tree_payout_reserve(rate);
    st->W = st->W_host = 144;
#define BP(side, field, who)                                                     \
    snprintf(label, sizeof label, "solo regtest %s %u " #field, who, m + 1);   \
    test_pub(label, st->side.field)
    BP(host, revocation, "host"); BP(host, delayed, "host"); BP(host, htlc, "host"); BP(host, anchor, "host");
    BP(host, payment, "host");
    BP(member, revocation, "member"); BP(member, delayed, "member"); BP(member, htlc, "member");
    BP(member, anchor, "member");
#undef BP
    snprintf(label, sizeof label, "solo regtest member %u receive", m + 1);
    test_pub(label, st->member_K);
    snprintf(label, sizeof label, "solo regtest member %u point 0", m + 1);
    test_pub(label, st->pcp_member);
    snprintf(label, sizeof label, "solo regtest host %u point 0", m + 1);
    test_pub(label, st->pcp_host);
    st->member_balance = balance;
    st->commit_feerate = rate;
    st->penalty_rate = GZ_CH_PROTECT_RATE;
    st->leaf_form = form;
}

static uint64_t fee_at(uint64_t rate, uint64_t vsize)
{
    return (rate * vsize + 999) / 1000;
}

int main(int argc, char **argv)
{
    gz_tree_crypto_t cr;
    gz_tree_build_in_t in;
    uint8_t internal[32], out_key[32], hp[33];
    char label[64];
    if (argc < 3) { fprintf(stderr, "usage: see the top of tests/regtest/solo_regtest.c\n"); return 2; }
    uint64_t rate = strtoull(argv[2], NULL, 10);
    if (rate < 100 || rate > 1000000 || !params_for(rate)) { fprintf(stderr, "no T1-4 solo tree\n"); return 2; }
    gz_tree_secp_crypto(test_ctx(), &cr);
    for (uint32_t i = 0; i <= N; i++) {
        uint8_t sk[32];
        secp256k1_pubkey pk;
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", i);
        test_secret(label, sk);
        if (!gzst_xk_factory(test_ctx(), i, sk, &pk)) return 1;
        if (i == 0) test_pub(label, HOST);
        else test_pub(label, MEMBERS[i - 1]);
    }
    test_pub("host payout", hp);
    HOST_PAY[0] = 0x51; HOST_PAY[1] = 0x20;
    memcpy(HOST_PAY + 2, hp + 1, 32);
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, N, NULL, internal, out_key)) return 1;
    if (strcmp(argv[1], "params") == 0) {
        printf("funding %llu script 5120", (unsigned long long)PRM.funding_amount);
        print_hex(out_key, 32);
        printf(" capacity %llu\n", (unsigned long long)PRM.capacity);
        return 0;
    }
    if (strcmp(argv[1], "build") != 0 || argc != 8 || strlen(argv[3]) != 64) { fprintf(stderr, "bad arguments\n"); return 2; }

    memset(&in, 0, sizeof in);
    for (int i = 0; i < 32; i++)                       /* display order -> internal order */
        if (!hexbyte(argv[3] + 2 * (31 - i), &in.funding_txid[i])) return 2;
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.spare_rule = GZ_TREE_SPARE_RULE_0;
    in.capacity = PRM.capacity;
    in.funding_vout = (uint32_t)strtoul(argv[4], NULL, 10);
    in.funding_amount = strtoull(argv[5], NULL, 10);
    in.end_height = (uint32_t)strtoul(argv[6], NULL, 10);
    uint64_t balance = strtoull(argv[7], NULL, 10);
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
    if (in.funding_amount != PRM.funding_amount) { fprintf(stderr, "the amount is not R_S(root) %llu\n", (unsigned long long)PRM.funding_amount); return 1; }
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
        const gz_tree_node_t *nd = &TREE.node[i];
        uint8_t sig[64];
        if (nd->nsequence != 1 || !sign(nd->first, nd->count, nd->sighash, nd->spent_script, sig)) {
            fprintf(stderr, "node %u: no signature\n", i);
            return 1;
        }
        printf("node %u parent %d vout %u txid ", i, nd->parent, nd->parent_vout);
        print_txid(nd->txid);
        printf(" tx ");
        print_signed_tree(nd->tx, nd->tx_len, sig);
        printf("\n");
    }
    for (uint32_t m = 0; m < N; m++) {
        static gz_ch_commit_t cm;
        gz_ch_state_t st;
        gz_ch_out_t spent;
        gz_ch_tx_t tx;
        uint8_t txid[32];
        uint32_t vout;
        uint64_t amount, vs;
        int node = TREE.leaf_state[m];
        if (!gz_tree_solo_channel(&TREE, m, txid, &vout, &amount) || memcmp(txid, TREE.node[node].txid, 32) != 0
            || vout != TREE.chan_vout[m] || amount != PRM.capacity) {
            fprintf(stderr, "member %u: no channel\n", m);
            return 1;
        }
        memset(&spent, 0, sizeof spent);
        spent.value = amount;
        spent.len = 34;
        memcpy(spent.script, TREE.node[node].out_script[vout], 34);
        printf("chan %u node %d vout %u amount %llu script ", m, node, vout, (unsigned long long)amount);
        print_hex(spent.script, 34);
        printf("\n");

        /* the member's own commitment 0, in the solo form and (the control) the leaf-pair form */
        static const uint8_t forms[2] = {GZ_CH_LEAF_FORM_SOLO, GZ_CH_LEAF_FORM_PAIR};
        for (int f = 0; f < 2; f++) {
            chan_state(m, txid, vout, amount, rate, balance, forms[f], &st);
            if (gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_MEMBER, &cm) != GZ_CH_OK
                || gz_ch_check_rate(&cm, rate) != GZ_CH_OK || cm.tx.in[0].sequence != gz_ch_seq_member(forms[f])
                || cm.tx.in[0].vout != vout || memcmp(cm.tx.in[0].txid, txid, 32) != 0) {
                fprintf(stderr, "member %u: no commitment\n", m);
                return 1;
            }
            printf("commit %u form %s seq %u fee %llu vsize %llu ", m, f == 0 ? "solo" : "pair", cm.tx.in[0].sequence,
                   (unsigned long long)cm.fee,
                   (unsigned long long)cm.vsize);
            if (!sign_and_print(&cm.tx, m, &spent)) return 1;
        }

        /* the release at b = 0: the channel to the host, nSequence 1 */
        memset(&tx, 0, sizeof tx);
        tx.version = 3;
        tx.n_in = 1;
        memcpy(tx.in[0].txid, txid, 32);
        tx.in[0].vout = vout;
        tx.in[0].sequence = 1;
        tx.n_out = 2;
        tx.out[0].len = 34;
        memcpy(tx.out[0].script, HOST_PAY, 34);
        tx.out[1].value = GZ_CH_ANCHOR_HOST;
        tx.out[1].len = GZ_CH_P2A_LEN;
        memcpy(tx.out[1].script, gz_ch_p2a(), GZ_CH_P2A_LEN);
        tx.in[0].n_wit = 1;
        tx.in[0].wit[0].len = 64;                      /* sized signed */
        if (gz_ch_tx_vsize(&tx, &vs) != GZ_CH_OK) return 1;
        tx.in[0].n_wit = 0;
        uint64_t rfee = fee_at(rate, vs);
        tx.out[0].value = amount - rfee - GZ_CH_ANCHOR_HOST;
        printf("release %u fee %llu host %llu script ", m, (unsigned long long)rfee, (unsigned long long)tx.out[0].value);
        print_hex(HOST_PAY, 34);
        printf(" ");
        if (!sign_and_print(&tx, m, &spent)) return 1;

        /* the sockpuppet's fresh spend: nSequence 0, exactly 1,000 vB at RATE */
        memset(&tx, 0, sizeof tx);
        tx.version = 3;
        tx.n_in = 1;
        memcpy(tx.in[0].txid, txid, 32);
        tx.in[0].vout = vout;
        tx.in[0].sequence = 0;
        tx.n_out = 22;
        uint64_t pfee = fee_at(rate, 1000), left = amount - pfee;
        for (uint32_t j = 0; j < 21; j++) {
            tx.out[j].len = 34;
            memcpy(tx.out[j].script, HOST_PAY, 34);
            tx.out[j].value = j < 20 ? left / 21 : left - 20 * (left / 21);
        }
        tx.out[21].len = 20;                           /* OP_RETURN, 18 bytes */
        tx.out[21].script[0] = 0x6a;
        tx.out[21].script[1] = 18;
        memcpy(tx.out[21].script + 2, "solo-tree sock pin", 18);
        tx.in[0].n_wit = 1;
        tx.in[0].wit[0].len = 64;
        if (gz_ch_tx_vsize(&tx, &vs) != GZ_CH_OK || vs != 1000) { fprintf(stderr, "puppet %u: %llu vB\n", m, (unsigned long long)vs); return 1; }
        tx.in[0].n_wit = 0;
        printf("puppet %u fee %llu ", m, (unsigned long long)pfee);
        if (!sign_and_print(&tx, m, &spent)) return 1;
    }
    return check_done();
}

/* The member's sweep construction and the proposed signer purpose 0x0612
 * (wallet/sweep; signer/tests/sweep_test_hook.c; spec/exit.md 6.3 step 7;
 * UPSTREAM-COMPARE.md X-9, X-10; D-sweeps-1). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 * THE KEYS ARE TEST KEYS.
 *
 * On member 1's own commitment of b = 60,000 with two payments in flight (A,
 * 20,000 received; B, 15,000 sent; tests/exit/sweep_fixture.h):
 *   - the items are its to_local (60,000) and the two second stages (20,000
 *     and 15,000), each recomputed and matched to the output it spends, with
 *     the weights the engine prices with (335 and 303 WU);
 *   - one sweep of all three at 0.1 sat/vB weighs exactly 1,155 WU signed
 *     (vsize 289), pays 95,000 - 29 = 94,971 to member 1's fresh address,
 *     and each signature verifies under the delayed key; the script-path
 *     signature hash equals the channel's own (gz_ch_sighash) on the same
 *     transaction;
 *   - hostile (run alone with "hostile"): every request wider than the
 *     proposed purpose is refused with its reason and nothing is signed: an
 *     input that is the host's output, the anchor, the commitment's payment
 *     output, a wallet coin or an older state's to_local; one output twice;
 *     a short or missing delay; another destination; two outputs; version 3;
 *     a locktime; a scriptSig; a dust output; no fee; a fee one sat above
 *     the ceiling; and, since fix round 1 (the narrowed purpose), a request
 *     whose sweep was built from a forged state (the signer judges by its
 *     own record of its completed commitment), a request for another
 *     commitment number or channel, a fee above the signer's own absolute
 *     ceiling with any rate ceiling (review: 59,670 sat was signed), and a
 *     destination index past the gap window, past the signer's cap, or not
 *     the channel's pinned one;
 *   - the destination (fix round 1, M2): the one receive index the receive
 *     mark gives, and a wallet restored from its words alone finds the
 *     swept coins on its receive chain within the gap, to the sat;
 *   - the spender's class: a transaction paying only this wallet's receive
 *     chain is ours (another copy of the wallet), any other output is not. */
#include "sweep_fixture.h"
#include "gazpacho/exit_sweep.h"
#include "gazpacho/wallet_sweep.h"
#include "sweep_test_hook.h"
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#define BAL 60000u
#define RATE 100u
#define CEIL 50000u
#define MAXFEE 10000u
#define EXPIRY 500u
#define HANDLE 1u
#define NUM 7u          /* the own commitment number the signer completed */
#define MARK 5u         /* the receive mark: indexes 0 to 4 were given out before the exit, index 4 as the payout
                         * index of the wallet's factory, which the signer pinned itself: its own mark is 5 too */

static gz_ch_state_t ST;
static gz_ch_commit_t OWN;
static gz_ch_htlc_tx_t HT[GZ_CH_MAX_HTLC];
static uint32_t NH;
static gzs_item_t IT[GZ_XSW_MAX_ITEMS];
static uint32_t NI;
static uint8_t DEST[1][34];   /* the channel's one destination: receive index MARK */
static int TL = -1, SUC = -1, TMO = -1;
static gzst_sweep_signer_t SG;

/* a fresh test signer (the real signer, a member's, on the words' seed) with its own limits */
static int signer_only(uint64_t max_feerate, uint64_t max_fee)
{
    gzs_policy_t pol;
    pol.max_feerate = max_feerate;
    pol.max_fee = max_fee;
    gzst_sweep_signer_wipe(&SG);
    return gzst_sweep_signer_init_words(&SG, test_ctx(), SWF_PHRASE, GZW_NET_REGTEST, &pol, 0) == GZS_OK;
}

/* ... that pinned payout index MARK - 1 itself (its own receive mark is MARK) and completed own commitment NUM
 * of channel HANDLE on ST */
static int signer(uint64_t max_feerate, uint64_t max_fee)
{
    return signer_only(max_feerate, max_fee) && gzst_sweep_signer_payout_pin(&SG, MARK - 1u) == GZS_OK &&
           gzst_sweep_signer_mark(&SG) == MARK && gzst_sweep_signer_own_done(&SG, HANDLE, NUM, &ST) == GZS_OK;
}

/* the request: the channel, the number, the sweep and the index; no mark is reported */
static gzs_err_t sign_req(gzt_tx *tx, uint32_t index, gzs_why_t *why)
{
    return gzst_sweep_sign_test_only(&SG, HANDLE, NUM, tx, index, why);
}

static int setup(void)
{
    uint8_t ftx[32];
    uint32_t i;
    memset(ftx, 0x11, 32);
    swf_state(&ST, ftx, 200000u + gz_tree_payout_reserve(RATE), gz_tree_payout_reserve(RATE), BAL, RATE, EXPIRY);
    /* the member's delayed key is the signer's own, from the words' seed */
    if (!signer_only(CEIL, MAXFEE) || !swf_own_delayed(&SG, &ST)) return 0;
    if (gz_ch_build_commitment(test_ctx(), &ST, GZ_CH_SIDE_MEMBER, &OWN) != GZ_CH_OK) return 0;
    if (gz_ch_build_htlc_txs(test_ctx(), &ST, &OWN, HT, GZ_CH_MAX_HTLC, &NH) != GZ_CH_OK || NH != 2) return 0;
    if (gzs_items(test_ctx(), &ST, &OWN, HT, NH, IT, GZ_XSW_MAX_ITEMS, &NI) != GZS_OK) return 0;
    for (i = 0; i < NI; i++) {
        if (IT[i].core.kind == GZ_XSW_TO_LOCAL) TL = (int)i;
        if (IT[i].core.kind == GZ_XSW_SECOND_SUCCESS) SUC = (int)i;
        if (IT[i].core.kind == GZ_XSW_SECOND_TIMEOUT) TMO = (int)i;
    }
    return swf_dest(MARK, DEST[0]) && signer(CEIL, MAXFEE);
}

/* the engine's view of the items */
static void engine(gz_xsw_t *s)
{
    uint32_t i;
    gz_xsw_init(s);
    for (i = 0; i < NI; i++) gz_xsw_add_item(s, &IT[i].core);
}

static int build(uint32_t mask, uint64_t fee, gzt_tx *tx, gzt_spent_output *spent, uint8_t (*sh)[32])
{
    return gzs_build(IT, NI, mask, DEST[0], fee, tx, spent, sh) == GZS_OK;
}

static int unsigned_sig(const gzt_tx *tx)
{
    static const uint8_t zero[64];
    uint32_t j;
    for (j = 0; j < tx->n_in; j++)
        if (tx->in[j].witness_count && memcmp(tx->in[j].witness[0].data, zero, 64) != 0) return 0;
    return 1;
}

static void test_items(void)
{
    CHECK(NI == 3 && TL >= 0 && SUC >= 0 && TMO >= 0);
    if (NI != 3 || TL < 0 || SUC < 0 || TMO < 0) return;
    CHECK(IT[TL].core.value == BAL && OWN.kind[IT[TL].core.vout] == GZ_CH_OUT_TO_LOCAL &&
          memcmp(IT[TL].core.txid, OWN.txid, 32) == 0);
    CHECK(IT[SUC].core.value == SWF_A && IT[TMO].core.value == SWF_B && IT[SUC].core.vout == 0 && IT[TMO].core.vout == 0);
    CHECK(IT[TL].core.csv == SWF_W && IT[SUC].core.csv == SWF_W && IT[TMO].core.csv == SWF_W);
    /* the control blocks: NUMS and the revoke leaf for to_local; the revocation key alone for a second stage */
    CHECK(IT[TL].control_len == 65 && IT[SUC].control_len == 33 && memcmp(IT[TL].control + 1, gz_ch_nums_x(), 32) == 0 &&
          memcmp(IT[SUC].control + 1, OWN.revocation + 1, 32) == 0);
    /* the weights the engine prices with (tests/exit/test_exit_sweep.c uses these figures) */
    CHECK(IT[TL].core.weight == 335 && IT[SUC].core.weight == 303 && IT[TMO].core.weight == 303);   /* Kills swp-weight. */
    /* a host commitment has nothing of the member's to sweep this way */
    {
        gz_ch_commit_t host;
        gzs_item_t tmp[4];
        uint32_t n = 9;
        CHECK(gz_ch_build_commitment(test_ctx(), &ST, GZ_CH_SIDE_HOST, &host) == GZ_CH_OK);
        CHECK(gzs_items(test_ctx(), &ST, &host, NULL, 0, tmp, 4, &n) == GZS_E_ARG && n == 0);
    }
    /* a doctored output script does not match its recomputed tree */
    {
        gz_ch_commit_t bad = OWN;
        gzs_item_t tmp[4];
        uint32_t n = 0;
        bad.tx.out[IT[TL].core.vout].script[10] ^= 1;
        CHECK(gzs_items(test_ctx(), &ST, &bad, NULL, 0, tmp, 4, &n) == GZS_E_MISMATCH);
    }
}

/* No other exit spends what a sweep spends (the merge of #449 and #451). The host's recovery sends the host's
 * commitment, the exit engine the path and the payout: each spends the channel's output, never one of the items. And
 * on the host's commitment of the same state, its HTLC transactions included, there is no item: the outputs are other
 * outputs, and none of those transactions' inputs is an item either. */
static void test_other_exits_apart(void)
{
    static gz_ch_commit_t host;
    static gz_ch_htlc_tx_t hh[GZ_CH_MAX_HTLC];
    uint32_t nh = 0, i, k;
    CHECK(gz_ch_build_commitment(test_ctx(), &ST, GZ_CH_SIDE_HOST, &host) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(test_ctx(), &ST, &host, hh, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 2);
    /* both commitments spend the channel's output, so at most one of them ever confirms */
    CHECK(host.tx.n_in == 1 && OWN.tx.n_in == 1 && memcmp(host.txid, OWN.txid, 32) != 0);
    CHECK(memcmp(host.tx.in[0].txid, ST.funding_txid, 32) == 0 && host.tx.in[0].vout == ST.funding_vout);
    CHECK(memcmp(OWN.tx.in[0].txid, ST.funding_txid, 32) == 0 && OWN.tx.in[0].vout == ST.funding_vout);
    for (i = 0; i < NI; i++) {
        CHECK(memcmp(IT[i].core.txid, ST.funding_txid, 32) != 0 && memcmp(IT[i].core.txid, host.txid, 32) != 0);
        for (k = 0; k < nh; k++)
            CHECK(memcmp(IT[i].core.txid, hh[k].txid, 32) != 0 &&
                  (memcmp(IT[i].core.txid, hh[k].tx.in[0].txid, 32) != 0 || IT[i].core.vout != hh[k].tx.in[0].vout));
    }
    /* the claim delay of the factory's terms (term 44, #447) is a rule of the host's commitment alone: under another
     * one the member's own outputs, and so the sweep and what the signer judges it by, are the same to the byte */
    {
        gz_ch_state_t st = ST;
        static gz_ch_commit_t own;
        static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
        static gzs_item_t it[GZ_XSW_MAX_ITEMS];
        uint32_t n = 0, ni = 0;
        st.claim_delay = 1008;
        CHECK(gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_MEMBER, &own) == GZ_CH_OK);
        CHECK(gz_ch_build_htlc_txs(test_ctx(), &st, &own, ht, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK && n == NH);
        CHECK(gzs_items(test_ctx(), &st, &own, ht, n, it, GZ_XSW_MAX_ITEMS, &ni) == GZS_OK && ni == NI);
        for (i = 0; i < NI && i < ni; i++)
            CHECK(memcmp(it[i].core.txid, IT[i].core.txid, 32) == 0 && it[i].core.vout == IT[i].core.vout &&
                  it[i].core.csv == IT[i].core.csv && memcmp(it[i].spk, IT[i].spk, 34) == 0);
        CHECK(gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_HOST, &own) == GZ_CH_OK);
        CHECK(gz_ch_build_htlc_txs(test_ctx(), &st, &own, ht, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK && n == nh);
        for (k = i = 0; i < n && i < nh; i++) k += memcmp(ht[i].txid, hh[i].txid, 32) != 0;
        CHECK(k == 1);                                     /* the check can see D: the host's timeout of the payment */
    }
}

static void test_build_and_sign(void)
{
    gz_xsw_t s;
    gzt_tx tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32];
    uint64_t weight = 0, vsize = 0, fee;
    gzs_why_t why = GZS_WHY_SHAPE;
    secp256k1_xonly_pubkey dx;
    uint32_t j;
    if (NI != 3) return;
    engine(&s);
    fee = gz_xsw_fee(&s, 7u, RATE);
    CHECK(fee == 29);
    CHECK(build(7u, fee, &tx, spent, sh));
    CHECK(tx.version == 2 && tx.locktime == 0 && tx.n_in == 3 && tx.n_out == 1 && tx.out[0].value == 95000u - 29u);
    CHECK(memcmp(tx.out[0].script, DEST[0], 34) == 0);
    for (j = 0; j < 3; j++) CHECK(tx.in[j].sequence == SWF_W);   /* Kills swp-build-sequence. */
    CHECK(sign_req(&tx, MARK, &why) == GZS_OK && why == GZS_WHY_NONE);
    /* the signed weight is exactly the engine's figure: 214 + 335 + 303 + 303 */
    CHECK(gzt_tx_weight(&tx, &weight, &vsize) == GZT_OK && weight == 1155 && vsize == 289);
    /* every signature verifies under the delayed key, over the script-path hash */
    CHECK(secp256k1_xonly_pubkey_parse(test_ctx(), &dx, OWN.delayed + 1));
    for (j = 0; j < 3; j++)
        CHECK(secp256k1_schnorrsig_verify(test_ctx(), tx.in[j].witness[0].data, sh[j], 32, &dx));
    /* to_local alone: 14 sat, paying 59,986 (S3-T4 (a)'s figure at 0.1 sat/vB) */
    CHECK(gz_xsw_fee(&s, 1u << TL, RATE) == 14);
    CHECK(build(1u << TL, 14, &tx, spent, sh) && tx.out[0].value == 59986u);
    CHECK(sign_req(&tx, MARK, &why) == GZS_OK);
    CHECK(gzt_tx_weight(&tx, &weight, &vsize) == GZT_OK && weight == 214u + 335u && vsize == 138);
    /* gzs_build refuses an output below dust and no fee */
    CHECK(gzs_build(IT, NI, 1u << SUC, DEST[0], SWF_A - 329u, &tx, spent, sh) == GZS_E_ARG);
    CHECK(gzs_build(IT, NI, 1u << SUC, DEST[0], 0, &tx, spent, sh) == GZS_E_ARG);
}

/* the script-path hash against the channel's own implementation, on the same two-input transaction */
static void test_sighash(void)
{
    gzt_tx tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32], ch[32];
    gz_ch_tx_t c;
    gz_ch_out_t cs[2];
    uint32_t j, mask;
    if (NI != 3) return;
    mask = (1u << TL) | (1u << TMO);
    CHECK(build(mask, 40, &tx, spent, sh));
    memset(&c, 0, sizeof c);
    c.version = tx.version;
    c.locktime = tx.locktime;
    c.n_in = 2;
    c.n_out = 1;
    for (j = 0; j < 2; j++) {
        memcpy(c.in[j].txid, tx.in[j].prev_txid, 32);
        c.in[j].vout = tx.in[j].prev_vout;
        c.in[j].sequence = tx.in[j].sequence;
        cs[j].value = spent[j].amount;
        cs[j].len = 34;
        memcpy(cs[j].script, spent[j].script, 34);
    }
    c.out[0].value = tx.out[0].value;
    c.out[0].len = 34;
    memcpy(c.out[0].script, tx.out[0].script, 34);
    for (j = 0; j < 2; j++) {
        const gzs_item_t *it = &IT[j == 0 ? (TL < TMO ? TL : TMO) : (TL < TMO ? TMO : TL)];
        CHECK(gz_ch_sighash(&c, cs, j, 0x00, it->leaf_hash, ch) == GZ_CH_OK && memcmp(ch, sh[j], 32) == 0);   /* Kills swp-sighash-ext. */
    }
    /* and the txid */
    {
        uint8_t a[32], b[32];
        CHECK(gzt_tx_txid(&tx, a) == GZT_OK && gz_ch_tx_txid(&c, b) == GZ_CH_OK && memcmp(a, b, 32) == 0);
    }
}

/* ---- hostile: the proposed purpose refuses every wider request ---- */

static void refused(const char *what, gzt_tx *tx, gzs_why_t want)
{
    gzs_why_t why = GZS_WHY_NONE;
    gzs_err_t e = sign_req(tx, MARK, &why);
    CHECK(e == GZS_E_REFUSED && why == want && unsigned_sig(tx));
    if (!(e == GZS_E_REFUSED && why == want)) printf("  refusal case %s: got %d why %d, want why %d\n", what, e, why, want);
}

static void test_wider(void)
{
    gzt_tx base, tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32], host_spk[34];
    uint32_t o, j;
    gzs_why_t why;
    if (NI != 3) return;
    CHECK(build(1u << TL, 14, &base, spent, sh));
    /* an input that is another output of the member's own commitment: the host's main output, the anchor, a
     * payment output (before its second stage). Kills swp-own-output-only. */
    for (o = 0; o < OWN.tx.n_out; o++) {
        if (OWN.kind[o] == GZ_CH_OUT_TO_LOCAL) continue;
        tx = base;
        tx.in[0].prev_vout = o;
        refused("commitment output", &tx, GZS_WHY_INPUT);
    }
    /* a wallet coin; an older state's to_local (the signer recomputes from the bound state, never the caller's) */
    tx = base;
    memset(tx.in[0].prev_txid, 0x77, 32);
    refused("wallet coin", &tx, GZS_WHY_INPUT);
    {
        gz_ch_state_t old = ST;
        gz_ch_commit_t oc;
        test_pub("member 1 per-commitment point 1", old.pcp_member);
        CHECK(gz_ch_build_commitment(test_ctx(), &old, GZ_CH_SIDE_MEMBER, &oc) == GZ_CH_OK);
        tx = base;
        memcpy(tx.in[0].prev_txid, oc.txid, 32);
        refused("older state", &tx, GZS_WHY_INPUT);
    }
    /* one output twice. Kills swp-twice. */
    tx = base;
    tx.n_in = 2;
    tx.in[1] = tx.in[0];
    tx.out[0].value = 2u * BAL - 30u;
    refused("twice", &tx, GZS_WHY_TWICE);
    /* the delay: one block short, and none. Kills swp-sequence-ignored. */
    tx = base;
    tx.in[0].sequence = SWF_W - 1u;
    refused("short delay", &tx, GZS_WHY_SEQUENCE);
    tx = base;
    tx.in[0].sequence = 0xffffffffu;
    refused("no delay", &tx, GZS_WHY_SEQUENCE);
    /* another destination (the host's script). Kills swp-dest-ignored. */
    CHECK(gz_ch_bip86_script(test_ctx(), ST.host.delayed, host_spk) == GZ_CH_OK);
    tx = base;
    memcpy(tx.out[0].script, host_spk, 34);
    refused("host destination", &tx, GZS_WHY_DEST);
    /* the member's own script with one byte after it (OP_DROP: a bare script anyone can spend), and one byte
     * short: the length is part of the script (review of #410, M1). Kills swp-dest-length. */
    tx = base;
    tx.out[0].script[34] = 0x75;
    tx.out[0].script_len = 35;
    refused("own script and one byte", &tx, GZS_WHY_DEST);
    tx = base;
    tx.out[0].script_len = 33;
    refused("own script one byte short", &tx, GZS_WHY_DEST);
    /* two outputs; none in; version 3; a locktime; a scriptSig */
    tx = base;
    tx.n_out = 2;
    tx.out[1] = tx.out[0];
    tx.out[0].value = 1000;
    tx.out[1].value = BAL - 14u - 1000u;
    refused("two outputs", &tx, GZS_WHY_SHAPE);
    tx = base;
    tx.n_in = 0;
    refused("no input", &tx, GZS_WHY_SHAPE);
    tx = base;   /* Kills swp-version, swp-locktime, swp-scriptsig, swp-shape-outputs (with the two above) */
    tx.version = 3;
    refused("version 3", &tx, GZS_WHY_VERSION);
    tx = base;
    tx.locktime = 1;
    refused("locktime", &tx, GZS_WHY_LOCKTIME);
    tx = base;
    tx.in[0].script_sig_len = 1;
    tx.in[0].script_sig[0] = 0x51;
    refused("scriptSig", &tx, GZS_WHY_SCRIPTSIG);
    /* dust; no fee; a fee one sat above the ceiling at that ceiling. Kills swp-dust, swp-fee-unbounded. */
    tx = base;
    tx.out[0].value = 329;
    refused("dust", &tx, GZS_WHY_DUST);
    tx = base;
    tx.out[0].value = BAL;
    refused("no fee", &tx, GZS_WHY_FEE);   /* Kills swp-fee-positive. */
    /* fee 14 at vsize 138: allowed at the signer's own 100 sat/kvB (13.8 -> 14), refused at 15 */
    CHECK(signer(100, MAXFEE));
    tx = base;
    tx.out[0].value = BAL - 15u;
    refused("fee above the ceiling", &tx, GZS_WHY_FEE);
    tx = base;
    why = GZS_WHY_SHAPE;
    CHECK(sign_req(&tx, MARK, &why) == GZS_OK && why == GZS_WHY_NONE);   /* Kills swp-fee-ceil. */
    CHECK(signer(CEIL, MAXFEE));
    /* a state with another delayed key (the host's basepoint) is not one this signer completed: no record */
    {
        gz_ch_state_t wrong = ST;
        memcpy(wrong.member.delayed, ST.host.delayed, 33);
        CHECK(gzst_sweep_signer_own_done(&SG, 2, 0, &wrong) == GZS_E_KEY);
        CHECK(gzst_sweep_signer_own_done(&SG, 2, 0, &ST) == GZS_OK);
    }
    CHECK(signer(CEIL, MAXFEE));
    for (j = 0; j < 1; j++) (void)spent[j];
}

/* The narrowed purpose (fix round 1 of #410): nothing the check judges by comes from the request. */
static void test_narrowed(void)
{
    gzt_tx base, tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32], far_spk[34];
    gzs_why_t why;
    if (NI != 3) return;
    CHECK(signer(CEIL, MAXFEE));
    CHECK(build(1u << TL, 14, &base, spent, sh));
    /* A FORGED STATE: the request's sweep built from a state with 1,000 sat more for the member (and so a
     * commitment of its own making). The signer rebuilds from the state IT recorded: the input is not its
     * own output (refused by the own-output check: swp-own-output-only). */
    {
        gz_ch_state_t forged = ST;
        gz_ch_commit_t fc;
        gz_ch_htlc_tx_t fh[GZ_CH_MAX_HTLC];
        gzs_item_t fit[GZ_XSW_MAX_ITEMS];
        uint32_t fnh = 0, fni = 0;
        forged.member_balance += 1000u;
        CHECK(gz_ch_build_commitment(test_ctx(), &forged, GZ_CH_SIDE_MEMBER, &fc) == GZ_CH_OK);
        CHECK(gz_ch_build_htlc_txs(test_ctx(), &forged, &fc, fh, GZ_CH_MAX_HTLC, &fnh) == GZ_CH_OK);
        CHECK(gzs_items(test_ctx(), &forged, &fc, fh, fnh, fit, GZ_XSW_MAX_ITEMS, &fni) == GZS_OK && fni == 3);
        CHECK(fit[0].core.kind == GZ_XSW_TO_LOCAL && fit[0].core.value == BAL + 1000u);
        CHECK(gzs_build(fit, fni, 1u, DEST[0], 14, &tx, spent, sh) == GZS_OK);
        refused("forged state", &tx, GZS_WHY_INPUT);
    }
    /* another commitment number, another channel: no record, refused before anything is read (the
     * signer's own check: sg-msweep-own-record, sg-msweep-bound-channel, run in test_signer_msweep). */
    tx = base;
    why = GZS_WHY_NONE;
    CHECK(gzst_sweep_sign_test_only(&SG, HANDLE, NUM + 1u, &tx, MARK, &why) == GZS_E_REFUSED &&
          why == GZS_WHY_CHANNEL && unsigned_sig(&tx));
    CHECK(gzst_sweep_sign_test_only(&SG, HANDLE, NUM - 1u, &tx, MARK, &why) == GZS_E_REFUSED &&
          why == GZS_WHY_CHANNEL && unsigned_sig(&tx));
    CHECK(gzst_sweep_sign_test_only(&SG, HANDLE + 1u, NUM, &tx, MARK, &why) == GZS_E_REFUSED &&
          why == GZS_WHY_CHANNEL && unsigned_sig(&tx));
    /* A HUGE FEE: review's 59,670 sat signed with a large request ceiling. The request has no ceiling now;
     * a signer whose own RATE ceiling would allow it (1,000,000 sat/kvB: 138,000 sat on 138 vB) still
     * refuses by its own absolute ceiling, 10,000; 10,000 itself passes. Kills swp-fee-absolute. */
    CHECK(signer(1000000u, MAXFEE));
    tx = base;
    tx.out[0].value = BAL - 59670u;
    refused("huge fee", &tx, GZS_WHY_FEE_ABS);
    tx = base;
    tx.out[0].value = BAL - MAXFEE - 1u;
    refused("fee one above the absolute ceiling", &tx, GZS_WHY_FEE_ABS);
    /* 10,000 itself passes on the three outputs together (one output alone is held to 7,000 sat by the limit
     * compiled in, and to a quarter of its value: fix round 3) */
    CHECK(build(7u, MAXFEE + 1u, &tx, spent, sh));
    refused("three outputs, one above the absolute ceiling", &tx, GZS_WHY_FEE_ABS);
    CHECK(build(7u, MAXFEE, &tx, spent, sh));
    why = GZS_WHY_SHAPE;
    CHECK(sign_req(&tx, MARK, &why) == GZS_OK && why == GZS_WHY_NONE);
    /* THE LIMITS COMPILED IN, with the signer's settings at their widest: 7,000 sat an input and a quarter of
     * the value swept. to_local (60,000) alone: 7,000 passes, 7,001 does not; the 20,000-sat second stage
     * alone: 5,000 passes, 5,001 does not. Kills swp-fee-per-input, swp-fee-share. */
    CHECK(signer(1000000u, 100000u));
    tx = base;
    tx.out[0].value = BAL - 7001u;
    refused("above 7,000 sat an input", &tx, GZS_WHY_FEE_INPUT);
    tx = base;
    tx.out[0].value = BAL - 7000u;
    CHECK(sign_req(&tx, MARK, &why) == GZS_OK);
    CHECK(build(1u << SUC, SWF_A / 4u + 1u, &tx, spent, sh));
    refused("above a quarter of the value", &tx, GZS_WHY_FEE_SHARE);
    CHECK(build(1u << SUC, SWF_A / 4u, &tx, spent, sh));
    CHECK(sign_req(&tx, MARK, &why) == GZS_OK);
    /* the quarter is rounded down (review rev410c, L2): the check itself on a payment of 15,001 sat, no multiple
     * of 4: 3,750 passes, 3,751 does not. Kills swp-fee-share-round-up. */
    {
        gz_ch_state_t odd = ST;
        gz_ch_commit_t oc;
        gz_ch_htlc_tx_t oh[GZ_CH_MAX_HTLC];
        gzs_item_t oit[GZ_XSW_MAX_ITEMS], matched[GZ_XSW_MAX_ITEMS];
        gzs_policy_t pol;
        uint32_t onh = 0, oni = 0, i;
        pol.max_feerate = 1000000u;
        pol.max_fee = 100000u;
        odd.htlcs[1].amount = SWF_B + 1u;
        CHECK(gz_ch_build_commitment(test_ctx(), &odd, GZ_CH_SIDE_MEMBER, &oc) == GZ_CH_OK);
        CHECK(gz_ch_build_htlc_txs(test_ctx(), &odd, &oc, oh, GZ_CH_MAX_HTLC, &onh) == GZ_CH_OK);
        CHECK(gzs_items(test_ctx(), &odd, &oc, oh, onh, oit, GZ_XSW_MAX_ITEMS, &oni) == GZS_OK && oni == 3);
        for (i = 0; i < oni && oit[i].core.value != 15001u; i++) { }
        CHECK(i < oni);
        if (i < oni) {
            CHECK(gzs_build(oit, oni, 1u << i, DEST[0], 3751, &tx, spent, sh) == GZS_OK);
            CHECK(gzs_check(test_ctx(), &odd, &tx, DEST[0], &pol, matched, &why) == GZS_E_REFUSED &&
                  why == GZS_WHY_FEE_SHARE);
            CHECK(gzs_build(oit, oni, 1u << i, DEST[0], 3750, &tx, spent, sh) == GZS_OK);
            CHECK(gzs_check(test_ctx(), &odd, &tx, DEST[0], &pol, matched, &why) == GZS_OK && why == GZS_WHY_NONE);
        }
    }
    /* AN INDEX FAR AWAY: the destination the signer derives at index MARK + 20 (and the script matches the
     * request's): past the gap window of the SIGNER'S OWN mark (it pinned payout index MARK - 1 itself; the
     * request reports none). MARK + 19 is the last allowed. Kills sg-msweep-index-own-mark. */
    CHECK(signer(CEIL, MAXFEE));
    CHECK(swf_dest(MARK + GZST_SWEEP_GAP, far_spk));
    CHECK(gzs_build(IT, NI, 1u << TL, far_spk, 14, &tx, spent, sh) == GZS_OK);
    why = GZS_WHY_NONE;
    CHECK(sign_req(&tx, MARK + GZST_SWEEP_GAP, &why) == GZS_E_REFUSED && why == GZS_WHY_INDEX && unsigned_sig(&tx));
    /* the signer's own cap bounds it too (index 1,000), and with a pin just below the cap it alone does */
    CHECK(swf_dest(GZST_SWEEP_INDEX_CAP, far_spk));
    CHECK(gzs_build(IT, NI, 1u << TL, far_spk, 14, &tx, spent, sh) == GZS_OK);
    CHECK(gzst_sweep_sign_test_only(&SG, HANDLE, NUM, &tx, GZST_SWEEP_INDEX_CAP, &why) ==
              GZS_E_REFUSED && why == GZS_WHY_INDEX && unsigned_sig(&tx));
    CHECK(gzst_sweep_signer_payout_pin(&SG, GZST_SWEEP_INDEX_CAP - 1u) == GZS_OK);
    CHECK(gzst_sweep_sign_test_only(&SG, HANDLE, NUM, &tx, GZST_SWEEP_INDEX_CAP, &why) ==
              GZS_E_REFUSED && why == GZS_WHY_INDEX && unsigned_sig(&tx));   /* the cap and the compiled limit: both 1,000 */
    CHECK(signer(CEIL, MAXFEE));
    CHECK(swf_dest(MARK + GZST_SWEEP_GAP - 1u, far_spk));
    CHECK(gzs_build(IT, NI, 1u << TL, far_spk, 14, &tx, spent, sh) == GZS_OK);
    CHECK(sign_req(&tx, MARK + GZST_SWEEP_GAP - 1u, &why) == GZS_OK);
    /* the pin: that first signature pinned index MARK + 19 for the channel; index MARK is refused after it,
     * so one channel's sweeps pay one address (the signer's sg-msweep-pin, run in test_signer_msweep). */
    tx = base;
    CHECK(sign_req(&tx, MARK, &why) == GZS_E_REFUSED && why == GZS_WHY_INDEX && unsigned_sig(&tx));
    /* a script for another index than the one named: the derived script differs */
    CHECK(signer(CEIL, MAXFEE));
    tx = base;   /* pays index MARK */
    CHECK(sign_req(&tx, MARK + 1u, &why) == GZS_E_REFUSED && why == GZS_WHY_DEST && unsigned_sig(&tx));
    CHECK(signer(CEIL, MAXFEE));
}

/* M2: the destination is the receive mark's next index, and a wallet restored from its words alone finds the
 * swept coins on its receive chain within the gap (20), to the sat. */
static void test_restore_finds(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gzt_tx tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32], txid[32], chain[MARK + 1u][34];
    uint64_t amount[MARK + 1u], found = 0;
    uint32_t mark = MARK, i, unused = 0, n_chain = 0, seen = 0;
    gzs_why_t why;
    if (NI != 3) return;
    CHECK(signer(CEIL, MAXFEE));
    engine(&s);
    gz_xsw_params_signet(&p);
    p.enabled = 1;
    memset(&v, 0, sizeof v);
    v.tip = 2000;
    v.estimate = RATE;
    v.agreed = 1;
    for (i = 0; i < NI; i++) v.conf[i] = 1000;
    /* the coins of the indexes given out before (0 to 4): what the chain holds besides the sweep */
    for (i = 0; i < MARK; i++) {
        CHECK(swf_dest(i, chain[n_chain]));
        amount[n_chain++] = 1000u + i;
    }
    /* the engine asks for the destination first, saves it, then builds the batch to it */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_TAKE_DEST);
    CHECK(gz_xsw_dest_taken(&s, &a, mark++) == GZ_XSW_OK);   /* the mark is raised past it and kept first */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DEST && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 7u && a.fee == 29);
    CHECK(gzs_build(IT, NI, a.mask, DEST[0], a.fee, &tx, spent, sh) == GZS_OK);
    CHECK(sign_req(&tx, s.dest_index, &why) == GZS_OK && gzt_tx_txid(&tx, txid) == GZT_OK);
    CHECK(gz_xsw_built(&s, &a, txid, MARK + 1u) == GZ_XSW_STATE);   /* another index: refused. Kills xsw-one-dest. */
    CHECK(gz_xsw_built(&s, &a, txid, s.dest_index) == GZ_XSW_OK);
    memcpy(chain[n_chain], tx.out[0].script, 34);
    amount[n_chain++] = tx.out[0].value;
    /* restored from the words: walk the receive chain, stop after 20 unused in a row */
    for (i = 0; unused < 20u; i++) {
        uint8_t spk[34];
        uint32_t k;
        int hit = 0;
        CHECK(swf_dest(i, spk));
        for (k = 0; k < n_chain; k++)
            if (memcmp(spk, chain[k], 34) == 0) {
                hit = 1;
                seen++;
                if (k == MARK) found = amount[k];
            }
        unused = hit ? 0 : unused + 1u;
    }
    CHECK(seen == MARK + 1u && found == 95000u - 29u);
    CHECK(s.dest_index == MARK && i == MARK + 1u + 20u);
}

/* the spender's class (the engine's spender_ours): every output pays this wallet's receive chain, or not */
static void test_pays_own(void)
{
    gzt_tx t;
    uint8_t own[2][34], host_spk[34];
    CHECK(swf_dest(MARK, own[0]) && swf_dest(MARK + 3u, own[1]));
    CHECK(gz_ch_bip86_script(test_ctx(), ST.host.delayed, host_spk) == GZ_CH_OK);
    memset(&t, 0, sizeof t);
    t.n_out = 1;
    t.out[0].script_len = 34;
    memcpy(t.out[0].script, own[1], 34);
    CHECK(gzs_pays_own(&t, (const uint8_t(*)[34])own, 2) == 1);
    t.n_out = 2;
    t.out[1].script_len = 34;
    memcpy(t.out[1].script, host_spk, 34);
    CHECK(gzs_pays_own(&t, (const uint8_t(*)[34])own, 2) == 0);   /* Kills swp-ours-any-output. */
    t.n_out = 1;
    memcpy(t.out[0].script, host_spk, 34);
    CHECK(gzs_pays_own(&t, (const uint8_t(*)[34])own, 2) == 0);
    t.n_out = 0;
    CHECK(gzs_pays_own(&t, (const uint8_t(*)[34])own, 2) == 0);
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0;
    CHECK(setup());
    if (!hostile) {
        RUN_COUNTED(test_items);
        RUN_COUNTED(test_other_exits_apart);
        RUN_COUNTED(test_build_and_sign);
        RUN_COUNTED(test_sighash);
        RUN_COUNTED(test_restore_finds);
        RUN_COUNTED(test_pays_own);
    }
    RUN_COUNTED(test_wider);
    RUN_COUNTED(test_narrowed);
    gzst_sweep_signer_wipe(&SG);
    return check_done();
}

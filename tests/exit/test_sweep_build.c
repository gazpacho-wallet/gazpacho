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
 *     the ceiling; another key. */
#include "sweep_fixture.h"
#include "gazpacho/exit_sweep.h"
#include "gazpacho/wallet_sweep.h"
#include "sweep_test_hook.h"
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#define BAL 60000u
#define RATE 100u
#define CEIL 50000u
#define EXPIRY 500u

static gz_ch_state_t ST;
static gz_ch_commit_t OWN;
static gz_ch_htlc_tx_t HT[GZ_CH_MAX_HTLC];
static uint32_t NH;
static gzs_item_t IT[GZ_XSW_MAX_ITEMS];
static uint32_t NI;
static uint8_t DEST[1][34];
static uint8_t SK[32];
static int TL = -1, SUC = -1, TMO = -1;

static int setup(void)
{
    uint8_t ftx[32];
    uint32_t i;
    memset(ftx, 0x11, 32);
    swf_state(&ST, ftx, 200000u + gz_tree_payout_reserve(RATE), gz_tree_payout_reserve(RATE), BAL, RATE, EXPIRY);
    if (gz_ch_build_commitment(test_ctx(), &ST, GZ_CH_SIDE_MEMBER, &OWN) != GZ_CH_OK) return 0;
    if (gz_ch_build_htlc_txs(test_ctx(), &ST, &OWN, HT, GZ_CH_MAX_HTLC, &NH) != GZ_CH_OK || NH != 2) return 0;
    if (gzs_items(test_ctx(), &ST, &OWN, HT, NH, IT, GZ_XSW_MAX_ITEMS, &NI) != GZS_OK) return 0;
    for (i = 0; i < NI; i++) {
        if (IT[i].core.kind == GZ_XSW_TO_LOCAL) TL = (int)i;
        if (IT[i].core.kind == GZ_XSW_SECOND_SUCCESS) SUC = (int)i;
        if (IT[i].core.kind == GZ_XSW_SECOND_TIMEOUT) TMO = (int)i;
    }
    test_secret("member 1 delayed basepoint", SK);
    return swf_dest(0, DEST[0]);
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
    CHECK(gzst_sweep_sign_test_only(test_ctx(), &ST, SK, &tx, (const uint8_t(*)[34])DEST, 1, CEIL, &why) == GZS_OK &&
          why == GZS_WHY_NONE);
    /* the signed weight is exactly the engine's figure: 214 + 335 + 303 + 303 */
    CHECK(gzt_tx_weight(&tx, &weight, &vsize) == GZT_OK && weight == 1155 && vsize == 289);
    /* every signature verifies under the delayed key, over the script-path hash */
    CHECK(secp256k1_xonly_pubkey_parse(test_ctx(), &dx, OWN.delayed + 1));
    for (j = 0; j < 3; j++)
        CHECK(secp256k1_schnorrsig_verify(test_ctx(), tx.in[j].witness[0].data, sh[j], 32, &dx));
    /* to_local alone: 14 sat, paying 59,986 (S3-T4 (a)'s figure at 0.1 sat/vB) */
    CHECK(gz_xsw_fee(&s, 1u << TL, RATE) == 14);
    CHECK(build(1u << TL, 14, &tx, spent, sh) && tx.out[0].value == 59986u);
    CHECK(gzst_sweep_sign_test_only(test_ctx(), &ST, SK, &tx, (const uint8_t(*)[34])DEST, 1, CEIL, &why) == GZS_OK);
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

static void refused(const char *what, gzt_tx *tx, const uint8_t (*dest)[34], uint64_t ceil_rate, gzs_why_t want)
{
    gzs_why_t why = GZS_WHY_NONE;
    gzs_err_t e = gzst_sweep_sign_test_only(test_ctx(), &ST, SK, tx, dest, 1, ceil_rate, &why);
    CHECK(e == GZS_E_REFUSED && why == want && unsigned_sig(tx));
    if (!(e == GZS_E_REFUSED && why == want)) printf("  refusal case %s: got %d why %d, want why %d\n", what, e, why, want);
}

static void test_wider(void)
{
    gzt_tx base, tx;
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    uint8_t sh[GZ_XSW_MAX_ITEMS][32], host_spk[34];
    const uint8_t(*D)[34] = (const uint8_t(*)[34])DEST;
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
        refused("commitment output", &tx, D, CEIL, GZS_WHY_INPUT);
    }
    /* a wallet coin; an older state's to_local (the signer recomputes from the bound state, never the caller's) */
    tx = base;
    memset(tx.in[0].prev_txid, 0x77, 32);
    refused("wallet coin", &tx, D, CEIL, GZS_WHY_INPUT);
    {
        gz_ch_state_t old = ST;
        gz_ch_commit_t oc;
        test_pub("member 1 per-commitment point 1", old.pcp_member);
        CHECK(gz_ch_build_commitment(test_ctx(), &old, GZ_CH_SIDE_MEMBER, &oc) == GZ_CH_OK);
        tx = base;
        memcpy(tx.in[0].prev_txid, oc.txid, 32);
        refused("older state", &tx, D, CEIL, GZS_WHY_INPUT);
    }
    /* one output twice. Kills swp-twice. */
    tx = base;
    tx.n_in = 2;
    tx.in[1] = tx.in[0];
    tx.out[0].value = 2u * BAL - 30u;
    refused("twice", &tx, D, CEIL, GZS_WHY_TWICE);
    /* the delay: one block short, and none. Kills swp-sequence-ignored. */
    tx = base;
    tx.in[0].sequence = SWF_W - 1u;
    refused("short delay", &tx, D, CEIL, GZS_WHY_SEQUENCE);
    tx = base;
    tx.in[0].sequence = 0xffffffffu;
    refused("no delay", &tx, D, CEIL, GZS_WHY_SEQUENCE);
    /* another destination (the host's script). Kills swp-dest-ignored. */
    CHECK(gz_ch_bip86_script(test_ctx(), ST.host.delayed, host_spk) == GZ_CH_OK);
    tx = base;
    memcpy(tx.out[0].script, host_spk, 34);
    refused("host destination", &tx, D, CEIL, GZS_WHY_DEST);
    /* two outputs; none in; version 3; a locktime; a scriptSig */
    tx = base;
    tx.n_out = 2;
    tx.out[1] = tx.out[0];
    tx.out[0].value = 1000;
    tx.out[1].value = BAL - 14u - 1000u;
    refused("two outputs", &tx, D, CEIL, GZS_WHY_SHAPE);
    tx = base;
    tx.n_in = 0;
    refused("no input", &tx, D, CEIL, GZS_WHY_SHAPE);
    tx = base;   /* Kills swp-version, swp-locktime, swp-scriptsig, swp-shape-outputs (with the two above) */
    tx.version = 3;
    refused("version 3", &tx, D, CEIL, GZS_WHY_VERSION);
    tx = base;
    tx.locktime = 1;
    refused("locktime", &tx, D, CEIL, GZS_WHY_LOCKTIME);
    tx = base;
    tx.in[0].script_sig_len = 1;
    tx.in[0].script_sig[0] = 0x51;
    refused("scriptSig", &tx, D, CEIL, GZS_WHY_SCRIPTSIG);
    /* dust; no fee; a fee one sat above the ceiling at that ceiling. Kills swp-dust, swp-fee-unbounded. */
    tx = base;
    tx.out[0].value = 329;
    refused("dust", &tx, D, CEIL, GZS_WHY_DUST);
    tx = base;
    tx.out[0].value = BAL;
    refused("no fee", &tx, D, CEIL, GZS_WHY_FEE);   /* Kills swp-fee-positive. */
    tx = base;   /* fee 14 at vsize 138: allowed at 100 sat/kvB (13.8 -> 14), refused at 15 */
    tx.out[0].value = BAL - 15u;
    refused("fee above the ceiling", &tx, D, 100, GZS_WHY_FEE);
    tx = base;
    why = GZS_WHY_SHAPE;
    CHECK(gzst_sweep_sign_test_only(test_ctx(), &ST, SK, &tx, D, 1, 100, &why) == GZS_OK && why == GZS_WHY_NONE);   /* Kills swp-fee-ceil. */
    /* another key (the host's delayed basepoint): nothing signed */
    {
        uint8_t hsk[32];
        test_secret("host delayed basepoint", hsk);
        tx = base;
        CHECK(gzst_sweep_sign_test_only(test_ctx(), &ST, hsk, &tx, D, 1, CEIL, &why) == GZS_E_KEY && unsigned_sig(&tx));
    }
    for (j = 0; j < 1; j++) (void)spent[j];
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0;
    CHECK(setup());
    if (!hostile) {
        RUN_COUNTED(test_items);
        RUN_COUNTED(test_build_and_sign);
        RUN_COUNTED(test_sighash);
    }
    RUN_COUNTED(test_wider);
    return check_done();
}

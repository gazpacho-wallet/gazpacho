/* force_regtest: RD2-4, the host forces member 1 out on time (design 2,
 * H6; DESIGN-2-BUILD.md 4.1 piece H2 and 4.2), for a real regtest node
 * (tests/regtest/force_regtest.py). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 * THE KEYS ARE TEST KEYS (terms.md section 11); never use them for coins.
 *
 *   force_regtest params
 *       -> "funding AMOUNT script HEX" (the T1-4 D2 funding at 100 sat/kvB)
 *   force_regtest build TXID VOUT AMOUNT E [X] [bal=B]
 *       TXID in display order. bal=B: member 1's balance b on the commitment
 *       (default 30,000; Slice 3's answered close request runs at or below
 *       UNPROTECTED_MAX, 1,000 and 200). Builds the D2 tree with the rules (compared
 *       with the import), every payout, member 1's host commitment and the
 *       host's spare sweep, all signed with the test keys. With X, the
 *       commitment also carries an HTLC of HTLC_SAT the host offered member 1
 *       (forwarded from upstream), expiring at X, and the host's
 *       HTLC-timeout for it (member 1's signature and the host's) with its
 *       anchor-only child is printed too. Prints
 *         "node I parent P vout V txid T tx HEX"
 *         "payout K kind KIND node I vout V first F count C txid T tx HEX"
 *         "pays K M AMOUNT SCRIPT"
 *         "member M depth D path N"           (N: its tree transactions)
 *         "commit txid T tx HEX member_vout V member_value X member_script S fee F
 *          host_value H topup U balance B channel C"  (member_vout -1: no output)
 *         "sweep txid T tx HEX csv S value X script S"
 *         "own txid T tx HEX to_local_vout V to_local X delay W fee F"   (member 1's own commitment)
 *         "bad amount|script|fee txid T tx HEX member_value X member_script_ok K fee F"
 *                                              (wrong answers: the host's key alone; no node takes them; at b <= 330 the wrong amount is b + 200)
 *         "htlc txid T tx HEX vout V amount A expiry X child_txid C child HEX" (with X)
 *   force_regtest due E EWD TIP NOTIFIED FLAGS CAPACITY BALANCE SPARE MODE D1 .. Dn
 *       The host's forcing scheduler (core/exit/exit_force.h) for members of
 *       depths D1 .. Dn; member 1 is in, told at height NOTIFIED ("-": not
 *       yet; saved in the plan as force_plan saves it), with FLAGS (four
 *       digits: forcing, forced out, end_loss saved, channel failed), the
 *       others moved. MODE
 *       "on", or "off": forcing starts at host_force_by instead of
 *       host_spare_by (mutant 20 of DESIGN-2-BUILD.md 4.4). Prints
 *         "plan notice N spare_by S force_by F stop_credit C lead L"
 *         then one line per action due for member 1:
 *         "act NOTICE|FORCE|END_LOSS" (END_LOSS with
 *         " capacity C balance B spare S record HEX").
 *   force_regtest host PLAN E EWD TIP FLAGS ASKED ZERO KILL D1 .. Dn
 *       Slice 3, piece S3-2 (H-4): the host's scheduler with force_plan kept
 *       in the file PLAN across runs (a restart reads it; made at the first
 *       run). Member 1 is in, the others moved; FLAGS as for due (forcing,
 *       forced out, end_loss saved, channel failed). ASKED 1: member 1's
 *       close_request was received at TIP (gz_xf_request); a new request is
 *       saved to PLAN before anything is due, so before any broadcast. ZERO
 *       1: member 1 has nothing at stake. KILL "-", or "before_save" (exit 3
 *       after the receipt, the plan not written: K-H1) or "after_save" (exit
 *       3 once the plan is written, before any action: K-H2). A due notice
 *       is saved to PLAN too. Prints
 *         "request save|held|late|nothing|none"
 *         "answer start_by S due D"        (once a request is saved)
 *         "act NOTICE|FORCE|END_LOSS"      (for member 1)
 *   force_regtest member REC E TIP ask ORIGIN STAKE INFLIGHT WAITED KILL
 *   force_regtest member REC E TIP send LIVE KILL
 *   force_regtest member REC E TIP view INSIDE BALANCE WAIT N
 *   force_regtest member REC E TIP spend KIND CONFS SECRET COSIGNED MVAL MSCRIPT FEE WVAL WFEE
 *       Slice 3, piece S3-3: member 1's close request (core/exit/
 *       exit_request.h), its two closing entries kept in the file REC across
 *       runs. Every run first prints
 *         "state saved S t_req T delivered D t_sent T origin O may_update U close_check C"
 *       ask: the person's (ORIGIN 0), a restored wallet's (1) or a failed
 *       channel's (2) request at TIP, close_ask_by from E at d = 2; KILL "-",
 *       "before_save" (exit 3, nothing written: K-M1) or "after_save" (exit
 *       3 once request_saved is written: K-M2). Prints
 *         "ask save|wait|held|late|no_stake|close_held|ended ask_by A t_req T may_update U"
 *       send: before a send on a connection (LIVE 1: established and
 *       authenticated); KILL "after_delivered" (exit 3 once
 *       request_delivered is written, before the bytes leave: K-M3). Prints
 *         "send save_first|now|not_live|none t_sent T"
 *       view: close_unanswered at TIP; INSIDE 1 while the balance is inside
 *       the factory, BALANCE b, WAIT the payout that applies, N the
 *       transactions still to confirm to leave alone. Prints
 *         "offer due D raised R leave_now L leave V wait W wait_value V may_answer M"  (due -1: none yet)
 *       spend: classify a spend of the channel output (gz_xq_spend_t's
 *       fields in order). Prints "end open|answered|revoked|own|payout|close|unexplained|refused"
 *   force_regtest drain TIP OWN HOST OWN_HTLCS HOST_HTLCS PENDING RESTORED SPEND DEPTH PAYOUT ARMED [TOWER...]
 *       Slice 3, piece S3-5: member 1's drained state and watch duty (core/
 *       exit/exit_drain.h) at TIP: OWN and HOST its balance in msat on its own
 *       and the host's current commitment, the payments on each, PENDING 1
 *       for an update under way, RESTORED 1 after a restore, SPEND what spent
 *       the channel output (none, payout, current, revoked or unexplained)
 *       and DEPTH its confirmations, PAYOUT the payout that applies, ARMED 1
 *       when its penalty watch is armed, and each TOWER as
 *       COUNTS:BLOBS:ACKED:RETAIN_UNTIL. The watch interval is signet's 121 and B
 *       is 3. Prints
 *         "duty drained D penalty_duty P watch_by W payout_watch X keep K not_owed N payout V closed C breach R
 *          escalate E towers T may_credit M credit REASON"
 *       (build bal=0 builds member 1 drained: its host commitment has no
 *       main output, and no own commitment or wrong answers are printed)
 *   force_regtest how COMMIT_HEIGHT E
 *       The host's ended_how for member 1 whose host commitment confirmed at
 *       COMMIT_HEIGHT: forced_by_host (9) when it is buried (B = 3) by tip
 *       E, before any payout can be mined; else host_commitment_after_end (12).
 * Exit 0 on success, 1 on a refusal, 2 on bad arguments. */
#include "../tree/tree_test.h"
#include "gazpacho/channel.h"
#include "gazpacho/exit_drain.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/exit_force.h"
#include "gazpacho/exit_request.h"
#include "gazpacho/tree_import.h"
#include "exit_test_keys.h"   /* the test keys and every signature, under signer/ (signer/tests) */

#define N_MEMBERS 4u
#define RATE 100u
#define CSV 144u
#define BALANCE 30000u   /* b: member 1's balance on the host's latest commitment, by default */
#define HTLC_SAT 10000u  /* the HTLC in flight on a failed channel (RD2-4 "failed") */

static gz_tree_t TREE;
static gz_tree_import_t IMPORT;
static gz_payouts_t PAY;
static uint8_t HOST[33], MEMBERS[GZ_TREE_MAX_MEMBERS][33], SCRIPTS[GZ_TREE_MAX_MEMBERS][34];
static secp256k1_pubkey PKS[GZ_TREE_MAX_MEMBERS + 1];
static uint64_t BAL = BALANCE;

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

/* As payout_regtest: the host and members [first, first + count) sign under the tweaked aggregate. */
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
    for (uint32_t i = 0; i < N_MEMBERS; i++) {
        uint8_t pub[33];
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
    }
}

/* A BOLT 3 per-commitment key's signature: basepoint secret + SHA256(pcp || basepoint), signed under signer/. */
static int derived_sign(const char *label, const uint8_t pcp[33], const uint8_t sighash[32], uint8_t sig[64])
{
    uint8_t sk[32], base[33], buf[66], t[32];
    test_secret(label, sk);
    test_pub(label, base);
    memcpy(buf, pcp, 33); memcpy(buf + 33, base, 33);
    gz_ch_sha256(buf, 66, t);
    return gzst_xk_sign_key(test_ctx(), sk, t, 0, sighash, sig);
}

/* The host's HTLC-timeout of the commitment's one HTLC, signed by member 1 and the host, and its anchor-only
 * child paying the whole 330-sat anchor as fee (the parent has none, 5.1), signed by the host's anchor key
 * (BIP 86). */
static int htlc_timeout(const gz_ch_state_t *st, const gz_ch_commit_t *c)
{
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_tx_t signed_tx, child;
    gz_ch_out_t spent;
    uint8_t msig[64], hsig[64], sh[32], txid[32], ctxid[32], sk[32];
    uint8_t buf[GZ_CH_MAX_TX_BYTES], cbuf[512];
    size_t len, clen;
    uint32_t n = 0;
    uint64_t vs = 0;
    if (gz_ch_build_htlc_txs(test_ctx(), st, c, h, GZ_CH_MAX_HTLC, &n) != GZ_CH_OK || n != 1 || h[0].is_success) return 0;
    if (!derived_sign("member 1 htlc basepoint", st->pcp_host, h[0].sighash, msig) ||
        !derived_sign("host htlc basepoint", st->pcp_host, h[0].sighash, hsig))
        return 0;
    if (gz_ch_htlc_sig_check(test_ctx(), &h[0], c->remote_htlc, msig, 64) != GZ_CH_OK ||
        gz_ch_htlc_sig_check(test_ctx(), &h[0], c->local_htlc, hsig, 64) != GZ_CH_OK) { fprintf(stderr, "htlc: keys\n"); return 0; }
    if (gz_ch_htlc_finalize(test_ctx(), c, &h[0], msig, hsig, NULL, &signed_tx) != GZ_CH_OK) return 0;
    if (gz_ch_tx_serialize(&signed_tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&signed_tx, txid) != GZ_CH_OK) return 0;
    /* the child: the host's anchor key, BIP 86 */
    if (gz_ch_htlc_anchor_child(&h[0], &child, &vs) != GZ_CH_OK) return 0;
    test_secret("host anchor basepoint", sk);
    spent.value = signed_tx.out[1].value; spent.len = signed_tx.out[1].len;
    memcpy(spent.script, signed_tx.out[1].script, spent.len);
    if (gz_ch_sighash(&child, &spent, 0, 0x00, NULL, sh) != GZ_CH_OK ||
        !gzst_xk_sign_key(test_ctx(), sk, NULL, 1, sh, msig)) return 0;
    child.in[0].n_wit = 1; child.in[0].wit[0].len = 64; memcpy(child.in[0].wit[0].b, msig, 64);
    if (gz_ch_tx_serialize(&child, 1, cbuf, sizeof cbuf, &clen) != GZ_CH_OK || gz_ch_tx_txid(&child, ctxid) != GZ_CH_OK) return 0;
    printf("htlc txid ");
    print_txid(txid);
    printf(" tx ");
    print_hex(buf, len);
    printf(" vout %u amount %llu expiry %u child_txid ", h[0].vout, (unsigned long long)signed_tx.out[0].value,
           signed_tx.locktime);
    print_txid(ctxid);
    printf(" child ");
    print_hex(cbuf, clen);
    printf("\n");
    return 1;
}

/* Slice 3, piece S3-3: member 1's own commitment of the same state (U-1, leaving now: its to_local holds b,
 * delayed by W_host), signed by both keys as the member completes it (CH-1). */
static int own_commitment(const gz_ch_state_t *st, const gz_ch_out_t *spent)
{
    gz_ch_commit_t c;
    uint8_t sh[32], sig[64], txid[32], buf[GZ_CH_MAX_TX_BYTES];
    size_t len;
    if (gz_ch_build_commitment(test_ctx(), st, GZ_CH_SIDE_MEMBER, &c) != GZ_CH_OK) { fprintf(stderr, "no own commitment\n"); return 0; }
    if (gz_ch_sighash(&c.tx, spent, 0, 0x00, NULL, sh) != GZ_CH_OK || !sign(0, 1, NULL, sh, spent->script, sig)) return 0;
    c.tx.in[0].n_wit = 1; c.tx.in[0].wit[0].len = 64; memcpy(c.tx.in[0].wit[0].b, sig, 64);
    if (gz_ch_tx_serialize(&c.tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&c.tx, txid) != GZ_CH_OK) return 0;
    int lv = -1;
    for (uint8_t o = 0; o < c.tx.n_out; o++)
        if (c.kind[o] == GZ_CH_OUT_TO_LOCAL) lv = o;
    if (lv < 0) { fprintf(stderr, "own commitment: no to_local\n"); return 0; }
    printf("own txid ");
    print_txid(txid);
    printf(" tx ");
    print_hex(buf, len);
    printf(" to_local_vout %d to_local %llu delay %u fee %llu\n", lv, (unsigned long long)c.tx.out[lv].value, c.delay,
           (unsigned long long)c.fee);
    return 1;
}

/* Slice 3, piece S3-3, hostile: the host's wrong answers to a close request, each a host commitment the member
 * never co-signed (one sat short; another receive key; another fee rate), so signed by the host's key alone: no
 * node takes them, and the member's core refuses them as answers. */
static int wrong_answers(const gz_ch_state_t *good, const gz_ch_out_t *spent, const gz_ch_commit_t *cosigned)
{
    static const char *names[] = {"amount", "script", "fee"};
    for (int w = 0; w < 3; w++) {
        gz_ch_state_t st = *good;
        gz_ch_commit_t c;
        uint8_t sh[32], sig[64], txid[32], buf[GZ_CH_MAX_TX_BYTES];
        size_t len;
        /* one sat short; at or below the 330 floor a sat less changes nothing (the topup, channel.md 4.5), so
         * there the wrong amount is 200 sat more */
        if (w == 0) st.member_balance = good->member_balance > GZ_CH_DUST ? good->member_balance - 1 : good->member_balance + 200;
        if (w == 1) test_pub("member 2 receive K", st.member_K);
        if (w == 2) st.commit_feerate = good->commit_feerate * 2;
        if (gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_HOST, &c) != GZ_CH_OK) return 0;
        if (gz_ch_sighash(&c.tx, spent, 0, 0x00, NULL, sh) != GZ_CH_OK || !gzst_xk_sign_host(test_ctx(), sh, sig)) return 0;
        c.tx.in[0].n_wit = 1; c.tx.in[0].wit[0].len = 64; memcpy(c.tx.in[0].wit[0].b, sig, 64);
        if (gz_ch_tx_serialize(&c.tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&c.tx, txid) != GZ_CH_OK) return 0;
        if (memcmp(txid, cosigned->txid, 32) == 0) { fprintf(stderr, "a wrong answer equals the co-signed one\n"); return 0; }
        int mv = -1;
        for (uint8_t o = 0; o < c.tx.n_out; o++)
            if (c.kind[o] == GZ_CH_OUT_TO_REMOTE) mv = o;
        int script_ok = mv >= 0 && memcmp(c.tx.out[mv].script, cosigned->tx.out[mv].script, 34) == 0;
        printf("bad %s txid ", names[w]);
        print_txid(txid);
        printf(" tx ");
        print_hex(buf, len);
        printf(" member_value %llu member_script_ok %d fee %llu\n", (unsigned long long)(mv >= 0 ? c.tx.out[mv].value : 0),
               script_ok, (unsigned long long)c.fee);
    }
    return 1;
}

/* Member 1's host commitment: the host's latest co-signed state, member balance b, at R; with expiry X > 0,
 * also an HTLC of HTLC_SAT the host offered member 1, and its HTLC-timeout. */
static int commitment(int leaf, uint64_t channel_amount, uint32_t htlc_expiry)
{
    const gz_tree_node_t *s = &TREE.node[leaf];
    gz_ch_state_t st;
    gz_ch_commit_t c;
    gz_ch_out_t spent;
    uint8_t sh[32], sig[64], fs[34], txid[32], buf[GZ_CH_MAX_TX_BYTES];
    size_t len;
    memset(&st, 0, sizeof st);
    memcpy(st.funding_txid, s->txid, 32);
    st.funding_vout = 0;
    st.funding_amount = channel_amount;
    st.payout_reserve = gz_tree_payout_reserve(RATE);
    st.W = 144; st.W_host = 144;
    test_pub("host revocation basepoint", st.host.revocation);
    test_pub("host delayed basepoint", st.host.delayed);
    test_pub("host htlc basepoint", st.host.htlc);
    test_pub("host anchor basepoint", st.host.anchor);
    test_pub("host payment basepoint", st.host.payment);
    test_pub("member 1 revocation basepoint", st.member.revocation);
    test_pub("member 1 delayed basepoint", st.member.delayed);
    test_pub("member 1 htlc basepoint", st.member.htlc);
    test_pub("member 1 anchor basepoint", st.member.anchor);
    test_pub("member 1 receive K", st.member_K);
    test_pub("host per-commitment point 0", st.pcp_host);
    test_pub("member 1 per-commitment point 0", st.pcp_member);
    st.member_balance = BAL;
    st.commit_feerate = RATE;
    st.penalty_rate = GZ_CH_PROTECT_RATE;
    if (htlc_expiry) {
        st.n_htlcs = 1;
        st.htlcs[0].amount = HTLC_SAT;
        st.htlcs[0].cltv_expiry = htlc_expiry;
        st.htlcs[0].offered_by_host = 1;
        uint8_t pre[32];
        memset(pre, 0x42, 32);                          /* member 1's preimage, withheld */
        gz_ch_sha256(pre, 32, st.htlcs[0].payment_hash);
    }
    /* the channel output is the BIP 86 key of MuSig2(host, member) (CH-1), the leaf transaction's output 0 */
    if (s->out_kind[0] != GZ_OUT_CHANNEL || gz_ch_funding_script(test_ctx(), HOST, MEMBERS[0], fs) != GZ_CH_OK ||
        memcmp(fs, s->out_script[0], 34) != 0) { fprintf(stderr, "channel output is not MuSig2(host, member) BIP 86\n"); return 0; }
    if (gz_ch_build_commitment(test_ctx(), &st, GZ_CH_SIDE_HOST, &c) != GZ_CH_OK) { fprintf(stderr, "no commitment\n"); return 0; }
    if (gz_ch_check_rate(&c, RATE) != GZ_CH_OK) { fprintf(stderr, "commitment below R\n"); return 0; }
    spent.value = channel_amount; spent.len = 34; memcpy(spent.script, fs, 34);
    /* the MuSig2 key-path signature under SIGHASH_DEFAULT: 64 bytes, the size the engine's fee counts
     * (gz_ch_commit_t.vsize; CN-12's SIGHASH_ALL is for the HTLC transactions only) */
    if (gz_ch_sighash(&c.tx, &spent, 0, 0x00, NULL, sh) != GZ_CH_OK || !sign(0, 1, NULL, sh, fs, sig)) {
        fprintf(stderr, "commitment: no signature\n"); return 0;
    }
    c.tx.in[0].n_wit = 1;
    c.tx.in[0].wit[0].len = 64;
    memcpy(c.tx.in[0].wit[0].b, sig, 64);
    uint64_t real = 0;
    if (gz_ch_tx_vsize(&c.tx, &real) != GZ_CH_OK || real != c.vsize) { fprintf(stderr, "commitment: size differs\n"); return 0; }
    if (gz_ch_tx_serialize(&c.tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&c.tx, txid) != GZ_CH_OK) return 0;
    int mv = -1, hv = -1;
    for (uint8_t o = 0; o < c.tx.n_out; o++) {
        if (c.kind[o] == GZ_CH_OUT_TO_REMOTE) mv = o;
        if (c.kind[o] == GZ_CH_OUT_TO_LOCAL) hv = o;
    }
    /* channel.md 4.5: max(b, 330), none at b = 0 */
    uint64_t want = BAL == 0 ? 0 : (BAL < GZ_CH_DUST ? GZ_CH_DUST : BAL);
    if (hv < 0 || (want ? (mv < 0 || c.tx.out[mv].value != want) : mv >= 0) || c.member_main != want) {
        fprintf(stderr, "member output is not max(b, 330)\n");
        return 0;
    }
    printf("commit txid ");
    print_txid(txid);
    printf(" tx ");
    print_hex(buf, len);
    printf(" member_vout %d member_value %llu member_script ", mv, (unsigned long long)(mv >= 0 ? c.tx.out[mv].value : 0));
    if (mv >= 0) print_hex(c.tx.out[mv].script, c.tx.out[mv].len);
    else printf("-");
    printf(" fee %llu host_value %llu topup %llu balance %llu channel %llu\n", (unsigned long long)c.fee,
           (unsigned long long)c.tx.out[hv].value, (unsigned long long)c.topup, (unsigned long long)BAL,
           (unsigned long long)channel_amount);
    if (htlc_expiry) return htlc_timeout(&st, &c);
    if (BAL == 0) return 1;      /* S3-5's drained member: no to_local of its own to leave with, no amount to get wrong */
    return own_commitment(&st, &spent) && wrong_answers(&st, &spent, &c);
}

/* The host's spare sweep: the spare output's CSV leaf, the host's key alone, nSequence S_spare. */
static int sweep(int leaf)
{
    const gz_tree_node_t *s = &TREE.node[leaf];
    gz_ch_tx_t tx;
    gz_ch_out_t spent;
    uint8_t script[64], lh[32], out_x[32], sh[32], sig[64], txid[32], buf[GZ_CH_MAX_TX_BYTES];
    size_t n = 0, len;
    int parity = 0;
    if (s->out_kind[1] != GZ_OUT_LSTOCK || s->lstock_csv != CSV) { fprintf(stderr, "no spare output\n"); return 0; }
    script[n++] = 0x02; script[n++] = (uint8_t)(CSV & 0xff); script[n++] = (uint8_t)(CSV >> 8);   /* 144: 0x9000 */
    script[n++] = 0xb2; script[n++] = 0x75; script[n++] = 0x20;
    memcpy(script + n, HOST + 1, 32); n += 32;
    script[n++] = 0xac;
    gz_ch_tapleaf(script, n, lh);
    if (memcmp(lh, s->lstock_merkle, 32) != 0 || gz_ch_taproot(test_ctx(), s->internal, lh, out_x, &parity) != GZ_CH_OK ||
        memcmp(out_x, s->out_script[1] + 2, 32) != 0) { fprintf(stderr, "spare leaf differs\n"); return 0; }
    memset(&tx, 0, sizeof tx);
    tx.version = 2; tx.locktime = 0; tx.n_in = 1; tx.n_out = 1;
    memcpy(tx.in[0].txid, s->txid, 32); tx.in[0].vout = 1; tx.in[0].sequence = CSV;
    tx.out[0].value = s->out_amount[1];
    tx.out[0].len = 34;
    if (gz_ch_bip86_script(test_ctx(), HOST, tx.out[0].script) != GZ_CH_OK) return 0;
    spent.value = s->out_amount[1]; spent.len = 34; memcpy(spent.script, s->out_script[1], 34);
    /* the witness first (its size does not depend on the signature's bytes), then the fee at R from the
     * sweep's own size: the owner's 0.1 sat/vB, rounded up */
    tx.in[0].n_wit = 3;
    tx.in[0].wit[0].len = 64; memset(tx.in[0].wit[0].b, 0, 64);
    tx.in[0].wit[1].len = (uint16_t)n; memcpy(tx.in[0].wit[1].b, script, n);
    tx.in[0].wit[2].len = 33; tx.in[0].wit[2].b[0] = (uint8_t)(0xc0 | (parity & 1)); memcpy(tx.in[0].wit[2].b + 1, s->internal, 32);
    uint64_t vsize = 0;
    if (gz_ch_tx_vsize(&tx, &vsize) != GZ_CH_OK) return 0;
    uint64_t fee = (vsize * RATE + 999u) / 1000u;
    tx.out[0].value = s->out_amount[1] - fee;
    if (gz_ch_sighash(&tx, &spent, 0, 0x00, lh, sh) != GZ_CH_OK ||
        !gzst_xk_sign_host(test_ctx(), sh, sig)) return 0;
    memcpy(tx.in[0].wit[0].b, sig, 64);
    if (gz_ch_tx_serialize(&tx, 1, buf, sizeof buf, &len) != GZ_CH_OK || gz_ch_tx_txid(&tx, txid) != GZ_CH_OK) return 0;
    printf("sweep txid ");
    print_txid(txid);
    printf(" tx ");
    print_hex(buf, len);
    printf(" csv %u value %llu fee %llu script ", CSV, (unsigned long long)tx.out[0].value, (unsigned long long)fee);
    print_hex(tx.out[0].script, 34);
    printf("\n");
    return 1;
}

static int build(int argc, char **argv, const gz_tree_params_t *p, const uint8_t out_key[32])
{
    gz_tree_crypto_t cr;
    gz_tree_build_in_t in;
    if (argc < 6 || argc > 8 || strlen(argv[2]) != 64) return 2;
    uint32_t X = 0;
    for (int a = 6; a < argc; a++) {
        if (strncmp(argv[a], "bal=", 4) == 0) BAL = strtoull(argv[a] + 4, NULL, 10);
        else X = (uint32_t)strtoul(argv[a], NULL, 10);
    }
    gz_tree_secp_crypto(test_ctx(), &cr);
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 32; i++)
        if (!hexbyte(argv[2] + 2 * (31 - i), &in.funding_txid[i])) return 2;
    in.profile = GZ_TREE_PROFILE_D2;
    in.funding_vout = (uint32_t)strtoul(argv[3], NULL, 10);
    in.funding_amount = strtoull(argv[4], NULL, 10);
    uint32_t E = (uint32_t)strtoul(argv[5], NULL, 10);
    in.end_height = E;
    in.levels = p->levels; in.n_levels = p->n_levels; in.fixed_levels = p->D;
    in.n_members = N_MEMBERS;
    in.host_key = HOST;
    in.member_keys = (const uint8_t(*)[33])MEMBERS;
    in.tree_feerate = RATE;
    in.lstock_csv = CSV;
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, out_key, 32);
    if (in.funding_amount != p->funding_amount) { fprintf(stderr, "not the D2 funding\n"); return 1; }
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
    if (gz_tree_payouts(&TREE, E, RATE, &PAY) != GZ_PAYOUT_OK) { fprintf(stderr, "no payouts\n"); return 1; }
    for (uint32_t k = 0; k < PAY.n; k++) {
        static uint8_t tx[64 + 43 * GZ_PAYOUT_MAX_MEMBERS];
        const gz_payout_t *q = &PAY.p[k];
        uint8_t txid[32], sighash[32], sig[64];
        size_t len;
        if (gz_payout_tx(&PAY, q, (const uint8_t(*)[34])SCRIPTS, tx, sizeof tx, &len, txid, sighash) != GZ_PAYOUT_OK) return 1;
        if (!sign(q->first, q->count, q->has_merkle ? q->merkle : NULL, sighash, q->spent_script, sig)) return 1;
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
    /* each member's path: its tree transactions, root to leaf; d = that count - 2 (exit.md 4.4: d + 2 steps) */
    for (uint32_t m = 0; m < N_MEMBERS; m++) {
        int len = 0;
        for (int i = TREE.leaf_state[m]; i >= 0; i = TREE.node[i].parent) len++;
        printf("member %u depth %d path %d\n", m, len - 2, len);
    }
    int leaf = TREE.leaf_state[0];
    if (!commitment(leaf, TREE.node[leaf].out_amount[0], X) || !sweep(leaf)) return 1;
    return check_done();
}

static int due(int argc, char **argv)
{
    static gz_xf_plan_t plan;
    static gz_xf_state_t st[GZ_TREE_MAX_MEMBERS];
    gz_xf_consts_t k;
    gz_xf_act_t acts[3 * GZ_TREE_MAX_MEMBERS];
    uint8_t depth[GZ_TREE_MAX_MEMBERS], scope[32], rec[128];
    if (argc < 13 || strlen(argv[6]) != 4) return 2;
    uint32_t E = (uint32_t)strtoul(argv[2], NULL, 10), ewd = (uint32_t)strtoul(argv[3], NULL, 10);
    uint32_t tip = (uint32_t)strtoul(argv[4], NULL, 10);
    int told = strcmp(argv[5], "-") != 0;
    uint32_t told_at = told ? (uint32_t)strtoul(argv[5], NULL, 10) : 0;
    uint64_t capacity = strtoull(argv[7], NULL, 10), balance = strtoull(argv[8], NULL, 10);
    uint64_t spare = strtoull(argv[9], NULL, 10);
    int off = strcmp(argv[10], "off") == 0;
    uint32_t n = (uint32_t)(argc - 11);
    if (n > GZ_TREE_MAX_MEMBERS) return 2;
    for (uint32_t i = 0; i < n; i++) depth[i] = (uint8_t)strtoul(argv[11 + i], NULL, 10);
    memset(scope, 0x5a, 32);
    gz_xf_consts_signet(&k, CSV);
    if (gz_xf_plan(scope, E, ewd, &k, n, depth, NULL, NULL, &plan) != GZ_XF_OK) { fprintf(stderr, "no plan\n"); return 1; }
    printf("plan notice %u spare_by %u force_by %u stop_credit %u lead %u\n", plan.m[0].notice_at, plan.m[0].spare_by,
           plan.m[0].force_by, plan.m[0].stop_credit, plan.k.notice_lead);
    if (told && gz_xf_noticed(&plan, 0, told_at) != GZ_XF_OK) return 1;
    if (off) plan.m[0].spare_by = plan.m[0].force_by;   /* mutant 20: forcing starts at host_force_by */
    memset(st, 0, sizeof st);
    for (uint32_t i = 1; i < n; i++) st[i].status = GZ_XF_MOVED;
    st[0].status = GZ_XF_IN;
    st[0].forcing = argv[6][0] == '1'; st[0].forced_out = argv[6][1] == '1'; st[0].loss_recorded = argv[6][2] == '1';
    st[0].chan_failed = argv[6][3] == '1';
    st[0].capacity = capacity; st[0].balance = balance; st[0].spare = spare;
    size_t na = gz_xf_due(&plan, st, tip, acts, sizeof acts / sizeof acts[0]);
    for (size_t i = 0; i < na; i++) {
        if (acts[i].member != 0) { fprintf(stderr, "an action for a moved member\n"); return 1; }
        static const char *names[] = {"", "NOTICE", "FORCE", "END_LOSS"};
        printf("act %s", names[acts[i].kind]);
        if (acts[i].kind == GZ_XF_ACT_END_LOSS) {
            size_t len = gz_xf_end_loss_encode(scope, 0, capacity, balance, spare, tip, rec, sizeof rec);
            uint8_t sc[32];
            uint32_t mm, h;
            uint64_t c2, b2, s2;
            if (!len || !gz_xf_end_loss_decode(rec, len, sc, &mm, &c2, &b2, &s2, &h) || c2 != capacity || b2 != balance ||
                s2 != spare || h != tip)
                return 1;
            printf(" capacity %llu balance %llu spare %llu record ", (unsigned long long)c2, (unsigned long long)b2,
                   (unsigned long long)s2);
            print_hex(rec, len);
        }
        printf("\n");
    }
    return 0;
}

/* force_plan in a file: read (1), absent (0) or corrupt (-1) */
static int plan_load(const char *path, gz_xf_plan_t *p)
{
    static uint8_t b[64 * 1024];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    return gz_xf_plan_decode(b, n, p) ? 1 : -1;
}

/* written whole, then renamed over the old one: a crash leaves the old plan or the new one */
static int plan_save(const char *path, const gz_xf_plan_t *p)
{
    static uint8_t b[64 * 1024];
    char tmp[4096];
    size_t n = gz_xf_plan_encode(p, b, sizeof b);
    if (!n || snprintf(tmp, sizeof tmp, "%s.new", path) >= (int)sizeof tmp) return 0;
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    int ok = fwrite(b, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    return ok && rename(tmp, path) == 0;
}

static int host(int argc, char **argv)
{
    static gz_xf_plan_t plan;
    static gz_xf_state_t st[GZ_TREE_MAX_MEMBERS];
    gz_xf_consts_t k;
    gz_xf_act_t acts[3 * GZ_TREE_MAX_MEMBERS];
    uint8_t depth[GZ_TREE_MAX_MEMBERS], scope[32];
    if (argc < 11 || strlen(argv[6]) != 4) return 2;
    const char *path = argv[2], *kill = argv[9];
    uint32_t E = (uint32_t)strtoul(argv[3], NULL, 10), ewd = (uint32_t)strtoul(argv[4], NULL, 10);
    uint32_t tip = (uint32_t)strtoul(argv[5], NULL, 10);
    int ask = strcmp(argv[7], "1") == 0, zero = strcmp(argv[8], "1") == 0;
    uint32_t n = (uint32_t)(argc - 10);
    if (n > GZ_TREE_MAX_MEMBERS) return 2;
    for (uint32_t i = 0; i < n; i++) depth[i] = (uint8_t)strtoul(argv[10 + i], NULL, 10);
    memset(scope, 0x5a, 32);
    int r = plan_load(path, &plan);
    if (r < 0) { fprintf(stderr, "force_plan corrupt\n"); return 1; }
    if (r == 0) {
        gz_xf_consts_signet(&k, CSV);
        if (gz_xf_plan(scope, E, ewd, &k, n, depth, NULL, NULL, &plan) != GZ_XF_OK || !plan_save(path, &plan)) {
            fprintf(stderr, "no plan\n");
            return 1;
        }
    }
    if (plan.n != n || plan.end_height != E || plan.wind_down != ewd || memcmp(plan.scope, scope, 32) != 0) {
        fprintf(stderr, "another factory's plan\n");
        return 1;
    }
    memset(st, 0, sizeof st);
    for (uint32_t i = 1; i < n; i++) st[i].status = GZ_XF_MOVED;
    st[0].status = GZ_XF_IN;
    st[0].forcing = argv[6][0] == '1'; st[0].forced_out = argv[6][1] == '1'; st[0].loss_recorded = argv[6][2] == '1';
    st[0].chan_failed = argv[6][3] == '1';
    st[0].zero_stake = (uint8_t)zero;
    st[0].capacity = 100000; st[0].balance = BAL;
    if (ask) {
        static const char *names[] = {"save", "held", "late", "nothing", "bad"};
        gz_xf_req_t q = gz_xf_request(&plan, 0, &st[0], tip);
        if (q == GZ_XF_REQ_BAD) return 1;
        if (q == GZ_XF_REQ_SAVE && strcmp(kill, "before_save") == 0) return 3;       /* K-H1: never saved */
        if (q == GZ_XF_REQ_SAVE && !plan_save(path, &plan)) { fprintf(stderr, "save failed\n"); return 1; }
        if (strcmp(kill, "after_save") == 0) return 3;                               /* K-H2: before any broadcast */
        printf("request %s\n", names[q]);
    } else {
        printf("request none\n");
    }
    uint32_t sb, due;
    if (plan.m[0].requested) {
        if (gz_xf_answer_dates(&plan, 0, &sb, &due) != GZ_XF_OK) return 1;
        printf("answer start_by %u due %u t_recv %u\n", sb, due, plan.m[0].requested_at);
    }
    printf("plan notice %u spare_by %u force_by %u stop_credit %u lead %u\n", plan.m[0].notice_at, plan.m[0].spare_by,
           plan.m[0].force_by, plan.m[0].stop_credit, plan.k.notice_lead);
    size_t na = gz_xf_due(&plan, st, tip, acts, sizeof acts / sizeof acts[0]);
    for (size_t i = 0; i < na; i++) {
        static const char *names[] = {"", "NOTICE", "FORCE", "END_LOSS"};
        if (acts[i].member != 0) { fprintf(stderr, "an action for a moved member\n"); return 1; }
        if (acts[i].kind == GZ_XF_ACT_NOTICE && (gz_xf_noticed(&plan, 0, tip) != GZ_XF_OK || !plan_save(path, &plan))) return 1;
        printf("act %s\n", names[acts[i].kind]);
    }
    return 0;
}

/* Slice 3, piece S3-3: the member's close request (core/exit/exit_request.h), its two closing entries kept in the
 * file REC across runs (written whole, then renamed: a crash leaves the old entries or the new ones). */
static int rec_load(const char *path, gz_xq_t *q)
{
    uint8_t b[64];
    memset(q, 0, sizeof *q);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    return gz_xq_decode(b, n, q) ? 1 : -1;
}

static int rec_save(const char *path, const gz_xq_t *q)
{
    uint8_t b[GZ_XQ_RECORD_MAX];
    char tmp[4096];
    size_t n = gz_xq_encode(q, b, sizeof b);
    if (!n || snprintf(tmp, sizeof tmp, "%s.new", path) >= (int)sizeof tmp) return 0;
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    int ok = fwrite(b, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    return ok && rename(tmp, path) == 0;
}

static int member(int argc, char **argv)
{
    gz_xq_consts_t k;
    gz_xq_t q;
    if (argc < 6) return 2;
    const char *path = argv[2], *act = argv[5];
    uint32_t E = (uint32_t)strtoul(argv[3], NULL, 10), tip = (uint32_t)strtoul(argv[4], NULL, 10);
    gz_xq_consts_signet(&k);
    int r = rec_load(path, &q);
    if (r < 0) { fprintf(stderr, "closing entries corrupt\n"); return 1; }
    printf("state saved %d t_req %u delivered %d t_sent %u origin %u may_update %d close_check %u\n", q.saved, q.t_req,
           q.delivered, q.t_sent, q.origin, gz_xq_may_update(&q), gz_xq_close_check(&q));
    if (strcmp(act, "ask") == 0) {          /* ORIGIN STAKE INFLIGHT WAITED KILL */
        static const char *names[] = {"save", "wait", "held", "late", "no_stake", "close_held", "ended", "bad"};
        gz_xf_consts_t xk;
        gz_xq_ask_in_t in;
        uint32_t na, sb, fb, sc;
        if (argc != 11) return 2;
        gz_xf_consts_signet(&xk, CSV);
        /* host_force_by(m), design 2, as the member computes it from its exit_plan: d = 2, the whole path */
        if (gz_xf_dates(E, 4, &xk, &na, &sb, &fb, &sc) != GZ_XF_OK) return 1;
        memset(&in, 0, sizeof in);
        in.tip = tip;
        if (gz_xq_ask_by(fb, &k, &in.ask_by) != GZ_XQ_OK) return 1;
        in.origin = (uint8_t)strtoul(argv[6], NULL, 10);
        in.stake = (uint8_t)strtoul(argv[7], NULL, 10);
        in.in_flight = (uint32_t)strtoul(argv[8], NULL, 10);
        in.waited_s = (uint32_t)strtoul(argv[9], NULL, 10);
        gz_xq_ask_t a = gz_xq_ask(&q, &k, &in);
        if (a == GZ_XQ_ASK_BAD) return 1;
        if (a == GZ_XQ_ASK_SAVE && strcmp(argv[10], "before_save") == 0) return 3;       /* K-M1: never saved */
        if (a == GZ_XQ_ASK_SAVE && !rec_save(path, &q)) {
            gz_xq_abandon(&q);                                                           /* no request: say so */
            fprintf(stderr, "save failed\n");
            return 1;
        }
        if (a == GZ_XQ_ASK_SAVE && strcmp(argv[10], "after_save") == 0) return 3;        /* K-M2 */
        printf("ask %s ask_by %u t_req %u may_update %d\n", names[a], in.ask_by, q.t_req, gz_xq_may_update(&q));
        return 0;
    }
    if (strcmp(act, "send") == 0) {         /* LIVE KILL */
        static const char *names[] = {"save_first", "now", "not_live", "none"};
        if (argc != 8) return 2;
        gz_xq_send_t s = gz_xq_send(&q, &k, tip, strcmp(argv[6], "1") == 0);
        if (s == GZ_XQ_SEND_SAVE_FIRST && !rec_save(path, &q)) { fprintf(stderr, "save failed\n"); return 1; }
        if (s == GZ_XQ_SEND_SAVE_FIRST && strcmp(argv[7], "after_delivered") == 0) return 3;   /* K-M3: before the bytes leave */
        printf("send %s t_sent %u\n", names[s], q.t_sent);
        return 0;
    }
    if (strcmp(act, "view") == 0) {         /* INSIDE BALANCE WAIT N */
        gz_xq_view_t v;
        gz_xq_offer_t o;
        uint32_t due = 0;
        if (argc != 10) return 2;
        memset(&v, 0, sizeof v);
        v.tip = tip; v.end_height = E;
        v.inside = (uint8_t)strtoul(argv[6], NULL, 10);
        v.balance = strtoull(argv[7], NULL, 10);
        v.wait_value = strtoull(argv[8], NULL, 10);
        v.n = (uint32_t)strtoul(argv[9], NULL, 10);
        gz_xq_err_t e = gz_xq_answer_due(&q, &k, &due);
        if (e == GZ_XQ_ARGUMENT) return 1;
        gz_xq_unanswered(&q, &k, &v, &o);
        printf("offer due %d raised %d leave_now %d leave %llu wait %d wait_value %llu may_answer %d\n",
               e == GZ_XQ_OK ? (int)due : -1, o.raised, o.leave_now, (unsigned long long)o.leave_value, o.wait,
               (unsigned long long)o.wait_value, o.may_answer);
        return 0;
    }
    if (strcmp(act, "spend") == 0) {        /* KIND CONFS SECRET COSIGNED MVAL MSCRIPT FEE WVAL WFEE */
        static const char *names[] = {"open", "answered", "revoked", "own", "payout", "close", "unexplained", "refused"};
        gz_xq_spend_t s;
        if (argc != 15) return 2;
        memset(&s, 0, sizeof s);
        s.kind = (uint8_t)strtoul(argv[6], NULL, 10);
        s.confs = (uint32_t)strtoul(argv[7], NULL, 10);
        s.secret_held = (uint8_t)strtoul(argv[8], NULL, 10);
        s.cosigned = (uint8_t)strtoul(argv[9], NULL, 10);
        s.member_value = strtoull(argv[10], NULL, 10);
        s.member_script = (uint8_t)strtoul(argv[11], NULL, 10);
        s.fee = strtoull(argv[12], NULL, 10);
        s.want_value = strtoull(argv[13], NULL, 10);
        s.want_fee = strtoull(argv[14], NULL, 10);
        printf("end %s\n", names[gz_xq_spent(&q, &s, tip)]);
        return 0;
    }
    return 2;
}

/* Slice 3, piece S3-5: member 1's drained state and watch duty at TIP (gz_xd_duty, gz_xd_credit). */
static int drain(int argc, char **argv)
{
    static const char *kinds[] = {"none", "payout", "current", "revoked", "unexplained"};
    static const char *why[] = {"yes", "argument", "breach", "unexplained", "closed", "no_duty", "unarmed",
                                "no_tower", "uncovered"};
    gz_xd_chan_t ch;
    gz_xd_in_t in;
    gz_xd_duty_t d;
    gz_xd_tower_t t[GZ_XD_MAX_TOWERS];
    if (argc < 13 || argc - 13 > (int)GZ_XD_MAX_TOWERS) return 2;
    memset(&ch, 0, sizeof ch);
    memset(&in, 0, sizeof in);
    memset(t, 0, sizeof t);
    in.tip = (uint32_t)strtoul(argv[2], NULL, 10);
    ch.own_msat = strtoull(argv[3], NULL, 10);
    ch.host_msat = strtoull(argv[4], NULL, 10);
    ch.own_htlcs = (uint32_t)strtoul(argv[5], NULL, 10);
    ch.host_htlcs = (uint32_t)strtoul(argv[6], NULL, 10);
    ch.pending = (uint8_t)strtoul(argv[7], NULL, 10);
    ch.restored = (uint8_t)strtoul(argv[8], NULL, 10);
    size_t k = 0;
    while (k < sizeof kinds / sizeof kinds[0] && strcmp(argv[9], kinds[k]) != 0) k++;
    if (k == sizeof kinds / sizeof kinds[0]) return 2;
    in.spend.kind = (uint8_t)k;
    in.spend.depth = (uint32_t)strtoul(argv[10], NULL, 10);
    in.payout_at_e = strtoull(argv[11], NULL, 10);
    for (int i = 13; i < argc; i++) {
        unsigned c, b, a;
        unsigned long r;
        if (sscanf(argv[i], "%u:%u:%u:%lu", &c, &b, &a, &r) != 4 || r > UINT32_MAX) return 2;
        t[i - 13].counts = (uint8_t)(c != 0); t[i - 13].blobs = b; t[i - 13].acked = a;
        t[i - 13].retain_until = (uint32_t)r;
    }
    in.towers = t;
    in.n_towers = (size_t)(argc - 13);
    in.interval = 144u - 3u - 6u - 14u;      /* W - B - A - M on signet (exit.md 4.3) */
    in.bury = 3u;
    if (gz_xd_duty(&ch, &in, &d) != GZ_XD_OK) return 1;
    gz_xd_credit_t cr = gz_xd_credit(&ch, &in, strcmp(argv[12], "1") == 0);
    printf("duty drained %d penalty_duty %d watch_by %u payout_watch %d keep %d not_owed %d payout %llu closed %d "
           "breach %d escalate %d towers %u may_credit %d credit %s\n",
           d.drained, d.penalty_duty, d.watch_by, d.payout_watch, d.keep_copies, d.not_owed,
           (unsigned long long)d.payout_at_e, d.closed, d.breach, d.escalate, d.towers_covering,
           cr == GZ_XD_CREDIT_YES, why[cr]);
    return 0;
}

int main(int argc, char **argv)
{
    gz_tree_crypto_t cr;
    gz_tree_params_t p;
    uint8_t internal[32], out_key[32];
    if (argc < 2) { fprintf(stderr, "usage: see the top of tests/regtest/force_regtest.c\n"); return 2; }
    if (strcmp(argv[1], "due") == 0) return due(argc, argv);
    if (strcmp(argv[1], "host") == 0) return host(argc, argv);
    if (strcmp(argv[1], "member") == 0) return member(argc, argv);
    if (strcmp(argv[1], "drain") == 0) return drain(argc, argv);
    if (strcmp(argv[1], "how") == 0) {
        if (argc != 4) return 2;
        uint32_t ch = (uint32_t)strtoul(argv[2], NULL, 10), E = (uint32_t)strtoul(argv[3], NULL, 10);
        gz_xf_consts_t k;
        gz_xf_consts_signet(&k, CSV);
        /* buried (B confirmations) by tip E: before any payout can be mined in block E + 1 */
        printf("ended_how %d\n", ch + k.B - 1u <= E ? GZ_XE_END_FORCED_BY_HOST : GZ_XE_END_HOST_AFTER_END);
        return 0;
    }
    if (!params_for(&p)) { fprintf(stderr, "no T1 tree\n"); return 2; }
    gz_tree_secp_crypto(test_ctx(), &cr);
    keys();
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, N_MEMBERS, NULL, internal, out_key)) return 1;
    if (strcmp(argv[1], "params") == 0) {
        printf("funding %llu script 5120", (unsigned long long)p.funding_amount);
        print_hex(out_key, 32);
        printf("\n");
        return 0;
    }
    if (strcmp(argv[1], "build") == 0) return build(argc, argv, &p, out_key);
    return 2;
}

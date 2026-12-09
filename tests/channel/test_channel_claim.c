/* Leaving alone on the member's own commitment, and its payment claims
 * (gazpacho/channel_claim.h, gz_sg_ch_sign_own; docs/SLICE-2-PLAN.md
 * SL2-D3a, SL2-D3b) in the two-party simulator (sim_channel.h), with the
 * real signer. Built on tentative owner decisions (2026-12-07).
 *
 * The member holds 400,000; the host offers 60,000 at h = 720; the member
 * releases the secret and the host never removes the payment (the late
 * payee of 4.2, `--test-host-no-remove`). A second payment, 30,000 at 760,
 * is pending with no secret released.
 *
 *   CL-1  The trigger: before go_on_chain_by(h) = 720 - 40 = 680 nothing is
 *         due; at 680 payment_on_chain is due, for the released payment
 *         alone.
 *   CL-2  The package: refused before the tree path is buried and for a side
 *         proven behind. After the path: the member's latest commitment, its
 *         txid the one completed, its witness the aggregated signature (it
 *         spends the leaf's output 0 under the funding key); its anchor-only
 *         child; and one HTLC-success for the released payment: 60,000 on
 *         its output 0, spending that payment's output. Who can spend what:
 *         the member's to_local (its balance) and the 60,000 go to the
 *         member's keys; nothing is claimed for the payment without a
 *         secret.
 *   CL-3  The signer: no signature for an older commitment (it may be
 *         revoked), none for the host, none for a payment whose preimage is
 *         not given.
 *
 * Built again as test_channel_claim_off28 with rule 28 (ON_CHAIN_BY) off:
 * nothing is due at 680, only at h itself, when the host's timeout is
 * already valid (the loss). */
#include "gazpacho/channel_claim.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/signer_channel.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static uint8_t PRE[32], PRE2[32];

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[3] = 0xd3;
    gz_ch_sha256(pre, 32, h);
}

static void late_payee(void)
{
    uint8_t pre[32], hs[32], hs2[32];
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    hash_of(pre, hs, 1);
    CHECK(sim_call_add(&S, &S.host, 400000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    hash_of(PRE, hs, 2);
    hash_of(PRE2, hs2, 3);
    CHECK(sim_call_add(&S, &S.host, 60000, hs, 720) == GZ_CHE_OK);
    CHECK(sim_call_add(&S, &S.host, 30000, hs2, 760) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    /* the secret leaves; the host never removes the payment */
    CHECK(sim_call_fulfill(&S, &S.member, 1, PRE) == GZ_CHE_OK);
    S.member.peer->in.head = S.member.peer->in.tail;   /* the fulfil never reaches the host */
    CHECK(S.member.e->p.own_state.n_htlcs == 2 && S.member.e->p.own_state.member_balance == 400000);
}

static void cl1_trigger(void)
{
    gz_chcl_due_t d[4];
    uint32_t n;
    int due;
    late_payee();
    n = gz_chcl_released(S.member.e, 679, d, 4, &due);
    CHECK(n == 1 && d[0].amount == 60000 && d[0].cltv_expiry == 720 && memcmp(d[0].preimage, PRE, 32) == 0);
#if GZ_CH_RULE_OFF == 0
    CHECK(d[0].go_on_chain_by == 680 && due == 0);
    n = gz_chcl_released(S.member.e, 680, d, 4, &due);
    CHECK(n == 1 && due == 1);
    printf("CL-1: payment_on_chain due at 680 for the released 60,000 (h 720)\n");
#else
    CHECK(due == 0);
    n = gz_chcl_released(S.member.e, 680, d, 4, &due);
    CHECK(n == 1 && due == 0 && d[0].go_on_chain_by == 720);
    printf("rule 28 off: nothing due at 680; only at h = 720, when the host's timeout is valid\n");
#endif
    /* not the host's */
    CHECK(gz_chcl_released(S.host.e, 900, d, 4, &due) == 0 && due == 0);
    sim_free(&S);
}

#if GZ_CH_RULE_OFF == 0
static uint64_t le64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

static void cl2_package(void)
{
    static gz_chcl_pkg_t pkg;
    static gz_chcl_scratch_t sc;
    static gz_ch_commit_t c;
    gz_sg_ch_own_t own;
    gz_chcl_sigs_t sg;
    const gz_che_persist_t *p;
    uint8_t pres[2][32];
    uint32_t i, pay_vout = 0;
    late_payee();
    p = &S.member.e->p;
    memcpy(pres[0], PRE, 32);
    memset(pres[1], 0x77, 32);   /* a preimage of nothing here */
    CHECK(gz_sg_ch_sign_own(S.member.party->sg, S.member.party->h, &p->own_state, p->own_n, (const uint8_t(*)[32])pres,
                            2, &own) == GZ_SG_OK);
    CHECK(own.n_htlc == 2 && own.has_sig[0] + own.has_sig[1] == 1);
    memset(&sg, 0, sizeof sg);
    memcpy(sg.child_sig, own.child_sig, 64);
    sg.n_htlc = own.n_htlc;
    memcpy(sg.has_sig, own.has_sig, sizeof sg.has_sig);
    memcpy(sg.htlc_sig, own.htlc_sig, sizeof sg.htlc_sig);
    memcpy(sg.htlc_child_sig, own.htlc_child_sig, sizeof sg.htlc_child_sig);

    /* before P4's path is done, and for a side proven behind: nothing */
    CHECK(gz_chcl_package(S.member.e, 0, &sg, &pkg, &sc) == GZ_CHCL_E_PATH && pkg.n_claim == 0);
    S.member.e->p.behind = 1;
    CHECK(gz_chcl_package(S.member.e, 1, &sg, &pkg, &sc) == GZ_CHCL_E_BEHIND);
    S.member.e->p.behind = 0;
    /* a signature for something else: refused, nothing built */
    sg.child_sig[0] ^= 1;
    CHECK(gz_chcl_package(S.member.e, 1, &sg, &pkg, &sc) == GZ_CHCL_E_SIG && pkg.n_claim == 0);
    sg.child_sig[0] ^= 1;

    CHECK(gz_chcl_package(S.member.e, 1, &sg, &pkg, &sc) == GZ_CHCL_OK);
    CHECK(gz_ch_build_commitment(ctx, &p->own_state, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
    /* the commitment completed, under the funding key */
    CHECK(memcmp(pkg.txid, p->own_txid, 32) == 0 && memcmp(pkg.commitment.in[0].txid, S.w.funding_txid, 32) == 0 &&
          pkg.commitment.in[0].vout == 0 && pkg.commitment.in[0].n_wit == 1);
    CHECK(chw_spends(&S.w, &p->own_state, GZ_CH_SIDE_MEMBER, pkg.commitment.in[0].wit[0].b, CHW_FUNDING));
    CHECK(pkg.to_local == c.member_main && c.member_main > 0 && c.member_main <= 400000);
    /* its anchor-only child spends the member's anchor */
    CHECK(memcmp(pkg.child.in[0].txid, pkg.txid, 32) == 0 && pkg.child.in[0].vout == c.tx.n_out - 1u &&
          pkg.child.in[0].n_wit == 1 && c.tx.out[c.tx.n_out - 1].value == GZ_CH_ANCHOR_MEMBER);
    /* one claim: the released 60,000, through its HTLC-success */
    CHECK(pkg.n_claim == 1);
    for (i = 0; i < c.tx.n_out; i++)
        if (c.kind[i] == GZ_CH_OUT_HTLC && c.tx.out[i].value == 60000 + GZ_CH_HTLC_ANCHOR) pay_vout = i;
    CHECK(pay_vout != 0);
    CHECK(memcmp(pkg.claim[0].tx.in[0].txid, pkg.txid, 32) == 0 && pkg.claim[0].tx.in[0].vout == pay_vout);
    CHECK(pkg.claim[0].amount == 60000 && pkg.claim[0].tx.out[0].value == 60000);
    CHECK(pkg.claim[0].tx.in[0].n_wit == 5);   /* sigs, preimage, leaf, control block */
    CHECK(memcmp(pkg.claim[0].tx.in[0].wit[2].b, PRE, 32) == 0);
    CHECK(memcmp(pkg.claim[0].child.in[0].txid, pkg.claim[0].txid, 32) == 0 && pkg.claim[0].child.in[0].n_wit == 1);
    {   /* the serialised commitment: the bytes a broadcast sends */
        uint8_t raw[GZ_CH_MAX_TX_BYTES];
        size_t len = 0;
        CHECK(gz_ch_tx_serialize(&pkg.commitment, 1, raw, sizeof raw, &len) == GZ_CH_OK && len > 100);
        CHECK(le64(raw + 4 + 2 + 1 + 36 + 1 + 4 + 1) == c.tx.out[0].value);
    }
    printf("CL-2: leaving alone: commitment %llu to the member, its HTLC-success 60,000, two anchor-only children\n",
           (unsigned long long)pkg.to_local);
    sim_free(&S);
}

static void cl3_signer(void)
{
    gz_sg_ch_own_t own;
    const gz_che_persist_t *p;
    late_payee();
    p = &S.member.e->p;
    /* an older commitment: refused, nothing signed */
    CHECK(p->own_n > 0);
    CHECK(gz_sg_ch_sign_own(S.member.party->sg, S.member.party->h, &p->own_state, p->own_n - 1,
                            (const uint8_t(*)[32])PRE, 1, &own) == GZ_SG_E_NUMBER);
    CHECK(own.n_htlc == 0 && own.has_sig[0] == 0);
    /* the host's signer signs no member claim */
    CHECK(gz_sg_ch_sign_own(S.host.party->sg, S.host.party->h, &S.host.e->p.other_state, S.host.e->p.other_n,
                            (const uint8_t(*)[32])PRE, 1, &own) == GZ_SG_E_KIND);
    /* no preimage given: the child only */
    CHECK(gz_sg_ch_sign_own(S.member.party->sg, S.member.party->h, &p->own_state, p->own_n, NULL, 0, &own) == GZ_SG_OK);
    CHECK(own.n_htlc == 2 && own.has_sig[0] == 0 && own.has_sig[1] == 0);
    /* another state under the same number: its point is not the member's */
    {
        gz_ch_state_t st = p->own_state;
        st.pcp_member[5] ^= 1;
        CHECK(gz_sg_ch_sign_own(S.member.party->sg, S.member.party->h, &st, p->own_n, NULL, 0, &own) != GZ_SG_OK);
    }
    sim_free(&S);
}
/* rev2nd203 M-3: the package must not come back OK without the claim of a
 * payment whose secret the member released. Signed with no preimage (the
 * program forgot to pass it, or passed the wrong one), the signer gives no
 * HTLC-success signature, and gz_chcl_package returns GZ_CHCL_OK with
 * n_claim 0: the caller broadcasts the commitment, the 60,000 sits on it
 * unclaimed, and after h = 720 the host takes it by its timeout. */
static void cl4_released_left_out(void)
{
    static gz_chcl_pkg_t pkg;
    static gz_chcl_scratch_t sc;
    gz_sg_ch_own_t own;
    gz_chcl_sigs_t sg;
    gz_chcl_due_t due[GZ_CH_MAX_HTLC];
    const gz_che_persist_t *p;
    int d = 0;
    late_payee();
    p = &S.member.e->p;
    CHECK(gz_chcl_released(S.member.e, 0, due, GZ_CH_MAX_HTLC, &d) == 1 && due[0].amount == 60000);
    CHECK(gz_sg_ch_sign_own(S.member.party->sg, S.member.party->h, &p->own_state, p->own_n, NULL, 0, &own) == GZ_SG_OK);
    memset(&sg, 0, sizeof sg);
    memcpy(sg.child_sig, own.child_sig, 64);
    sg.n_htlc = own.n_htlc;
    /* has_sig all 0 */
    {
        gz_chcl_err_t r = gz_chcl_package(S.member.e, 1, &sg, &pkg, &sc);
        /* was GZ_CHCL_OK with n_claim 0: now refused, nothing to broadcast */
        CHECK(r != GZ_CHCL_OK || pkg.n_claim == 1);
        CHECK(r == GZ_CHCL_E_SIG && pkg.n_claim == 0);
    }
    sim_free(&S);
}
#endif

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    cl1_trigger();
#if GZ_CH_RULE_OFF == 0
    cl2_package();
    cl3_signer();
    cl4_released_left_out();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

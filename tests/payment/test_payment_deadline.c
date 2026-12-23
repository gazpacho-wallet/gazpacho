/* SL2-C3b fix round (second review of #201, F2): the host's own on-chain
 * deadlines, signalled (spec/payment.md PM-13, PM-D10; SIM-PM-11's
 * trigger). go_on_chain_by(h) = h − (B − 1) − (n + 1)·A − M_host = h − 46
 * on the simulator's terms. Going on chain itself is SL2-D3b's; this checks
 * that the payment engine asks for it on the right channel at the right
 * block, and not a block before. Off (rule 13): never signalled, not even at
 * the expiry. I-2, fix round 1: no payer-chosen expiry makes the host force
 * an answering payee, and no payee releases after the host's date. */
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define AMT 50000u
#define FEE 51u
#define GOCB (SP_N + 1u) * SP_A_ + (SP_B_ - 1u) + SP_MH   /* 46 */
#define L8A (GOCB + SP_A_)   /* 52: the payee's L8a, the host's least outgoing expiry (I-2, fix round 1) */

static void at_tip(uint32_t tip)
{
    sp_set_tip(&S, tip);
    CHECK(sp_tick(&S, &S.host) >= 0);
}

/* The host's forward of the one payment */
static const gz_pay_fwd_t *fwd(void)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++)
        if (S.host.pay->p.fwd[i].used) return &S.host.pay->p.fwd[i];
    return NULL;
}

/* The action index of the payee's first fulfil in a clean run */
static long fulfil_at(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    uint32_t i;
    long at = -1;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    for (i = 0; i < S.payee.n_log && at < 0; i++)
        if (S.payee.log[i].kind == GZ_PAY_ACT_SEND && S.payee.log[i].type == GZ_CHE_MSG_FULFILL) at = (long)i;
    CHECK(at > 0);
    sp_free(&S);
    return at;
}

/* ---- ch_out (PM-D10): the payee committed the payment and went silent
 * before fulfilling; the host holds no secret. At go_on_chain_by(h_out)
 * the host must go on chain for ch_out (else a colluding payee claims
 * after h_out, too late for the host to claim upstream by h_in) ---- */
static void out_side(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_fwd_t *f;
    uint32_t dl;
    long at = fulfil_at();
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    S.payee.crash_at = at;
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payee.crashed);
    S.payee.silent = 1;
    CHECK(sp_sync(&S) == 0);
    f = fwd();
    if (!f) {
        CHECK(0);
        sp_free(&S);
        return;
    }
    CHECK(f->state == GZ_PAY_FWD_OUT && f->out_committed && !f->has_preimage && !f->down_failed);
    dl = f->h_out - (GOCB);
    CHECK(dl == f->h_out - 46u && dl > S.tip);
    at_tip(dl - 1u);
    CHECK(S.host.forced[SP_B] == 0 && S.host.forced[SP_A] == 0);
    at_tip(dl);
    if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE)) {
        CHECK(S.host.forced[SP_B] >= 1 && S.host.force_tip[SP_B] == dl);
    } else {
        at_tip(f->h_out);   /* not even at the expiry */
        CHECK(S.host.forced[SP_B] == 0);
    }
    CHECK(S.host.forced[SP_A] == 0);   /* the payer's channel holds nothing to claim yet */
    /* still signalled on the next step (a restart loses nothing) */
    if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE)) {
        uint32_t before = S.host.forced[SP_B];
        at_tip(dl + 1u);
        CHECK(S.host.forced[SP_B] > before);
    }
    sp_free(&S);
}

/* ---- ch_in (PM-13): the host holds the secret, the payer went silent
 * before taking the fulfil. At go_on_chain_by(h_in) the host must go on
 * chain for ch_in; nothing for ch_out (paid) ---- */
static void in_side(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_fwd_t *f;
    uint32_t dl;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    S.silent_on_forward = &S.payer;
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payer.silent);
    f = fwd();
    if (!f) {
        CHECK(0);
        sp_free(&S);
        return;
    }
    CHECK(f->state == GZ_PAY_FWD_OUT && f->has_preimage);
    CHECK(sp_bal(&S.payee, 0) == AMT);   /* the host paid the payee */
    dl = f->h_in - (GOCB);
    CHECK(dl > f->h_out && dl > S.tip);
    at_tip(dl - 1u);
    CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
    at_tip(dl);
    if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE)) {
        CHECK(S.host.forced[SP_A] >= 1 && S.host.force_tip[SP_A] == dl);
    } else {
        at_tip(f->h_in);
        CHECK(S.host.forced[SP_A] == 0);
    }
    CHECK(S.host.forced[SP_B] == 0);
    sp_free(&S);
}

/* ---- no signal for a payment resolved off chain in time ---- */
static void none_when_paid(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_fwd_t *f;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    f = fwd();
    CHECK(f && f->state == GZ_PAY_FWD_DONE && f->fulfilled_up);
    if (f) at_tip(f->h_in);
    CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
    CHECK(sp_bal(&S.payer, 0) == SP_FUND - AMT - FEE && sp_bal(&S.payee, 0) == AMT);
    sp_free(&S);
}

/* Whether the payee's last saved batch holds a released incoming payment */
static int released_saved(void)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_IN; i++)
        if (S.payee.jp->in[i].used && S.payee.jp->in[i].state == GZ_PAY_IN_RELEASED) return 1;
    return 0;
}

/* Every tip from `from` to `to`, the host ticked at each */
static void tips(uint32_t from, uint32_t to)
{
    uint32_t t;
    for (t = from; t <= to; t++) at_tip(t);
}

/* ---- I-2, fix round 1 (review A of #361 H-1, review B H-1): a payer
 * cannot make the host force the payee's channel. The payer writes the
 * least expiry the host forwards (PM-10 step 7: the payee's L8a = 52 at
 * the host's tip); the host's date for ch_out is then A = 6 blocks after
 * the offer, and the payee's last commit or release A blocks before that,
 * so an honest payee settles or fails the payment back in time ---- */
static void payer_at_floor(void)
{
    gz_pay_invoice_t inv, x;
    uint8_t why = 0;
    const gz_pay_fwd_t *f;
    const gz_pay_outp_t *o;
    long at = fulfil_at();
    CHECK(gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) == L8A && L8A == 52u);
    /* (1) an honest payee: paid, and never a forced exit, at any tip up to h_in */
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    x = inv;
    x.c = L8A - GZ_PAY_PAD;   /* h_out = tip + c + PAD = tip + 52 */
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    f = fwd();
    o = sp_payment(&S, 1);
    CHECK(f && o && o->state == GZ_PAY_OUT_DONE && f->h_out == SP_TIP + L8A);
    if (f) {
        CHECK(f->h_out - (GOCB) == SP_TIP + SP_A_);   /* the host's date: A blocks after the offer */
        tips(SP_TIP, f->h_in);
    }
    CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
    CHECK(sp_bal(&S.payer, 0) == SP_FUND - AMT - FEE && sp_bal(&S.payee, 0) == AMT);
    sp_free(&S);
    /* (2) an unknown hash at the same expiry: the payee fails it back, no force */
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    x = inv;
    x.c = L8A - GZ_PAY_PAD;
    x.hash[0] ^= 1u;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED);
    tips(SP_TIP, SP_TIP + L8A);
    CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
    CHECK(sp_bal(&S.payer, 0) == SP_FUND && sp_bal(&S.payee, 0) == 0);
    sp_free(&S);
    /* (3) the payee commits and stops before its release, back one block
     * later, still A − 1 blocks before the host's date: past its own L8a
     * date, it fails the payment back instead of releasing; no force */
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    x = inv;
    x.c = L8A - GZ_PAY_PAD;
    S.payee.crash_at = at - 2;   /* the payee stops before the batch that saves its release (S4) */
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payee.crashed && !released_saved());
    S.payee.silent = 1;
    CHECK(sp_sync(&S) == 0);
    f = fwd();
    CHECK(f && f->out_committed && !f->has_preimage);
    at_tip(SP_TIP + 1u);
    S.payee.silent = 0;
    CHECK(sp_restart(&S, &S.payee));
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED);
    tips(SP_TIP + 1u, SP_TIP + L8A);
    CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
    CHECK(sp_bal(&S.payer, 0) == SP_FUND && sp_bal(&S.payee, 0) == 0);
    sp_free(&S);
}

/* ---- I-2, fix round 1 (review A of #361 H-1): a payee never releases
 * after the host's forced exit toward it has started. An honest invoice
 * (c = 58, h_out = tip + 61): the host's date is tip + 15, the payee's last
 * commit or release tip + 9, A blocks before it. The payee stops between
 * commit and release and comes back at `back` ---- */
static void late_payee_at(uint32_t back_off)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_fwd_t *f;
    const gz_pay_outp_t *o;
    uint32_t dl, cut, back;
    long at = fulfil_at();
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(inv.c == 58u);
    S.payee.crash_at = at - 2;   /* the payee stops before the batch that saves its release (S4) */
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payee.crashed && !released_saved());
    S.payee.silent = 1;
    CHECK(sp_sync(&S) == 0);
    f = fwd();
    if (!f) {
        CHECK(0);
        sp_free(&S);
        return;
    }
    CHECK(f->h_out == SP_TIP + 61u && f->out_committed && !f->has_preimage);
    dl = f->h_out - (GOCB);
    cut = f->h_out - S.payee.e[0]->cfg.accept_delta;
    CHECK(dl == SP_TIP + 15u && cut == SP_TIP + 9u && cut + SP_A_ == dl);
    back = SP_TIP + back_off;
    tips(SP_TIP, back);
    S.payee.silent = 0;
    CHECK(sp_restart(&S, &S.payee));
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    if (back <= cut) {
        /* back by its last block: released and paid, the host never forces */
        CHECK(o && o->state == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == AMT);
        tips(back, f->h_in);
        CHECK(S.host.forced[SP_B] == 0);
    } else {
        /* back later: failed back, never released, whatever the host did meanwhile */
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == 0 && sp_bal(&S.payer, 0) == SP_FUND);
        if (back < dl) {
            tips(back, f->h_out);
            CHECK(S.host.forced[SP_B] == 0);   /* removed before the host's date */
        } else if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE)) {
            CHECK(S.host.forced[SP_B] >= 1 && S.host.force_tip[SP_B] == dl);   /* the silent payee, forced at dl */
        }
    }
    CHECK(S.host.forced[SP_A] == 0);
    sp_free(&S);
}

/* ---- HH-16e (proposed for THREAT-MODEL-2 5.2; I-2 fix round 1, review B
 * of #361 H-1): a payer chooses the expiry in its onion. For every h_out
 * from the host's H18 delta − 2 to L8a + 1 at the host's tip, with an
 * honest payee and with an unknown hash: the host either refuses it
 * (expiry_too_soon, nothing moves) or forwards it and never forces the
 * payee's channel, at any tip up to h_in. Round 0 forwarded from 46, where
 * the host's date is the offer block: forced at once ---- */
static void hh16e_scan(void)
{
    uint32_t rel;
    int bad;
    for (bad = 0; bad <= 1; bad++) {
        for (rel = GOCB - 2u; rel <= L8A + 1u; rel++) {
            gz_pay_invoice_t inv, x;
            uint8_t why = 0;
            const gz_pay_outp_t *o;
            CHECK(sp_init(&S, ctx));
            CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            x = inv;
            x.c = rel - GZ_PAY_PAD;
            if (bad) x.hash[0] ^= 1u;
            CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            o = sp_payment(&S, 1);
            CHECK(o != NULL);
            if (rel < L8A) {
                CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_EXPIRY_TOO_SOON);
                CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
            } else {
                CHECK(o && o->state == (bad ? GZ_PAY_OUT_FAILED : GZ_PAY_OUT_DONE) && o->h_out == SP_TIP + rel);
                CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
            }
            if (o) tips(SP_TIP, o->h_in);
            CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
            if (S.host.forced[SP_B]) printf("  HH-16e: h_out tip + %u forced the payee's channel at tip + %u\n", rel,
                                            S.host.force_tip[SP_B] - SP_TIP);
            CHECK(sp_bal(&S.payee, 0) == (!bad && rel >= L8A ? AMT : 0u));
            sp_free(&S);
        }
    }
}

static void late_payee(void)
{
    late_payee_at(9u);    /* at its last block: released */
    late_payee_at(10u);   /* one block later, 5 before the host's date: failed back, no force */
    late_payee_at(15u);   /* at the host's date: failed back, not released */
    late_payee_at(17u);   /* past it (round 0 released here, at L8a = 38): failed back */
}

int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (argc > 1 && strcmp(argv[1], "hh16e") == 0) {   /* ctest hostile_hh16e_payer_forced_close */
        hh16e_scan();
        payer_at_floor();
        late_payee();
        secp256k1_context_destroy(ctx);
        return check_done();
    }
    out_side();
    in_side();
    none_when_paid();
    hh16e_scan();
    payer_at_floor();
    late_payee();
    secp256k1_context_destroy(ctx);
    return check_done();
}

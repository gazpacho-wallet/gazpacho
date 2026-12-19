/* SL2-C3b fix round (second review of #201, F2): the host's own on-chain
 * deadlines, signalled (spec/payment.md PM-13, PM-D10; SIM-PM-11's
 * trigger). go_on_chain_by(h) = h − (B − 1) − (n + 1)·A − M_host = h − 46
 * on the simulator's terms. Going on chain itself is SL2-D3b's; this checks
 * that the payment engine asks for it on the right channel at the right
 * block, and not a block before. Off (rule 13): never signalled, not even at
 * the expiry. */
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define AMT 50000u
#define FEE 51u
#define GOCB (SP_N + 1u) * SP_A_ + (SP_B_ - 1u) + SP_MH   /* 46 */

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

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    out_side();
    in_side();
    none_when_paid();
    secp256k1_context_destroy(ctx);
    return check_done();
}

/* SL2-C2, the payer (spec/payment.md PM-4, PM-6, PM-8, payment.md 9;
 * SIM-PM-6) in the three-node simulator: the payment record idempotent by
 * request_id and saved before update_add_htlc, crashes before and after the
 * add, too_close_to_end, the routing-fee limit. Every case asserts who ends
 * with which satoshis. Built on tentative owner decisions (2026-12-07). */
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

static void balances(uint64_t payer, uint64_t payee, uint64_t host_gain)
{
    uint64_t a = sp_bal(&S.payer, 0), b = sp_bal(&S.payee, 0);
    CHECK(a == payer);
    CHECK(b == payee);
    CHECK(SP_FUND - a - b == host_gain);
}

static void start_with_invoice(gz_pay_invoice_t *inv)
{
    uint8_t why = 0;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
}

/* ---- rule 5: one payment per request_id, and per invoice. Off: a
 * repeated request sends a second payment ---- */
static void repeated_request(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);   /* the same request, before it settles */
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);   /* and after */
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    if (GZ_PAY_RULE(GZ_PAY_RULE_REQUEST)) {
        CHECK(sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 1);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
        /* the same invoice under another request: returns, sends nothing */
        CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID);
        CHECK(sp_payment(&S, 2) == NULL && sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 1);
    } else {
        /* the loss: three payments sent for one request; the payee's own
         * rule (paid once) fails the two late ones back */
        CHECK(sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 3);
        CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_INCORRECT_OR_UNKNOWN) == 2);
    }
    CHECK(S.v_p2 == 0);
    sp_free(&S);
}

/* ---- rule 9: the routing-fee limit. Off: the fee is paid above it ---- */
static void routing_limit(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    gz_pay_err_t r;
    start_with_invoice(&inv);
    r = sp_pay(&S, 1, &inv, FEE * 1000u - 1u, &why);   /* 51,000 msat fee, limit one below */
    CHECK(sp_sync(&S) == 0);
    if (GZ_PAY_RULE(GZ_PAY_RULE_ROUTING)) {
        CHECK(r == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_OVER_ROUTING_LIMIT);
        CHECK(sp_payment(&S, 1) == NULL && sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 0);
        balances(SP_FUND, 0, 0);
        /* exactly at the limit: paid */
        CHECK(sp_pay(&S, 2, &inv, FEE * 1000u, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_payment(&S, 2) && sp_payment(&S, 2)->state == GZ_PAY_OUT_DONE);
    } else {
        CHECK(r == GZ_PAY_OK);   /* the loss: a fee above the person's limit, paid */
    }
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
}

/* ---- PM-4: the payer's refusals; nothing sent for any ---- */
static void refusals(void)
{
    gz_pay_invoice_t inv, x;
    uint8_t why = 0;
    start_with_invoice(&inv);
    x = inv;
    x.has_secret = 0;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NOT_AN_INVOICE);
    x = inv;
    x.amount_msat = 0;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NOT_AN_INVOICE);
    x = inv;
    x.amount_msat += 1;   /* not whole satoshis */
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NOT_AN_INVOICE);
    x = inv;
    x.expires_at = S.now;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_EXPIRED);
    x = inv;
    x.host_id[5] ^= 1;   /* the route hint names another host */
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
    x = inv;
    x.amount_msat = 999000u;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_BELOW_PAYMENT_MIN);
    x = inv;
    x.amount_msat = 500001000u;
    CHECK(sp_pay(&S, 1, &x, 100000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_PAYMENT_MAX);
    x = inv;
    x.amount_msat = 199900000u;   /* + its fee of 200,900 msat > 200,000 sat */
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NOT_ENOUGH_BALANCE);
    x = inv;
    /* c so large that h_in would pass tip + CLTV_MAX (2,016 − 58 − 3 = 1,955 is the most) */
    x.c = 1956u;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NOT_AN_INVOICE);
    /* a claim delay gz_ch_claim_delay refuses on the payer's channel: no incoming delta can be
     * computed, so nothing is sent (fail closed; critic round of #354, LT-05). Kills pay-payer-d-refused */
    {
        uint16_t keep = S.payer.e[0]->cfg.base.claim_delay;
        S.payer.e[0]->cfg.base.claim_delay = 1;
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
        S.payer.e[0]->cfg.base.claim_delay = keep;
    }
    CHECK(sp_payment(&S, 1) == NULL && sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    CHECK(sp_sync(&S) == 0);
    balances(SP_FUND, 0, 0);
    sp_free(&S);
}

/* ---- 7.5 (SL2-B6c, the ladder profile): at most 4 of the payer's
 * payments pending on its channel. The fifth is refused before its record
 * is saved or anything is sent, and pays once the four have settled ---- */
#define SMALL 3000u     /* five fit what the payee may receive (L2, L5), all pending at once */
#define SMALL_FEE 4u    /* 1,000 msat + 1,000 ppm of 3,000,000 msat */
static void too_many_pending(void)
{
    gz_pay_invoice_t inv[5];
    uint8_t why = 0, k;
    CHECK(sp_init(&S, ctx));
    for (k = 0; k < 5; k++) CHECK(sp_invoice(&S, SMALL * 1000u, &inv[k], &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(memcmp(inv[3].hash, inv[4].hash, 32) != 0);
    /* four sent, none settled yet (stuck, as far as the payer can tell) */
    for (k = 0; k < 4; k++) CHECK(sp_pay(&S, (uint8_t)(1 + k), &inv[k], 1000000, &why) == GZ_PAY_OK);
    CHECK(gz_che_pending_way(S.payer.e[0], GZ_CH_SIDE_MEMBER) == 4);
    CHECK(sp_pay(&S, 5, &inv[4], 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_MANY_PENDING);
    CHECK(sp_payment(&S, 5) == NULL && sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 4);
    /* the check answers the same, without sending */
    why = 0;
    CHECK(gz_pay_check(S.payer.pay, 0, &inv[4], 1000000, &why, NULL) == GZ_PAY_E_REFUSED &&
          why == GZ_PAY_WHY_TOO_MANY_PENDING);
    CHECK(sp_sync(&S) == 0);
    for (k = 0; k < 4; k++) CHECK(sp_payment(&S, (uint8_t)(1 + k)) && sp_payment(&S, (uint8_t)(1 + k))->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - 4u * (SMALL + SMALL_FEE), 4u * SMALL, 4u * SMALL_FEE);
    /* the four settled: the fifth pays */
    CHECK(sp_pay(&S, 5, &inv[4], 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_payment(&S, 5) && sp_payment(&S, 5)->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - 5u * (SMALL + SMALL_FEE), 5u * SMALL, 5u * SMALL_FEE);
    sp_free(&S);
}

/* ---- PM-4, PM-D4 (a): too_close_to_end, at the payer's own dates ---- */
static void too_close_to_end(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start_with_invoice(&inv);
    /* h_out = tip + 58 + 3: one block past host_force_by (1,006) at tip 946 */
    sp_set_tip(&S, 946);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_CLOSE_TO_END);
    /* at host_stop_credit */
    sp_set_tip(&S, SP_HSC);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_CLOSE_TO_END);
    CHECK(sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    /* at host_stop_credit with h_out well inside host_force_by: the stop
     * date alone refuses */
    S.payer.pay->cfg.ch[0].host_force_by = SP_HSC + 1000u;
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_CLOSE_TO_END);
    CHECK(sp_payment(&S, 1) == NULL && sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    S.payer.pay->cfg.ch[0].host_force_by = SP_HFB;
    /* h_out exactly host_force_by: paid */
    sp_set_tip(&S, 945);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->state == GZ_PAY_OUT_DONE && sp_payment(&S, 1)->h_out == SP_HFB);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
}

/* ---- PM-6: the amounts and expiries of the add ---- */
static void add_fields(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    o = sp_payment(&S, 1);
    /* h_out = 100 + 58 + 3; h_in = h_out + max(fwd_delta 58 + D, (5 + 2)·6 + 2 + 8 + D = 52 + D),
     * D = 144 (CE-1) */
    CHECK(o && o->h_out == 161u && o->h_in == 363u   /* Kills pay-in-delta-d */ && o->amt_in == AMT + FEE && o->amt_out_msat == AMT * 1000u);
    CHECK(S.out->n == 2 && S.out->act[0].kind == GZ_PAY_ACT_SAVE && (S.out->act[0].records & GZ_PAY_REC_PAYMENT) &&
          S.out->act[1].kind == GZ_PAY_ACT_SEND && S.out->act[1].w.m.type == GZ_CHE_MSG_ADD &&
          S.out->act[1].w.m.amount == AMT + FEE && S.out->act[1].w.m.cltv == 363u && S.out->act[1].w.has_onion);
    CHECK(sp_sync(&S) == 0);
    sp_free(&S);
}

/* ---- PM-6: a fee that is not whole satoshis is rounded up, and the
 * host takes it (rounded down, it would be one msat short) ---- */
static void fee_rounded_up(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, 50001u * 1000u, &inv, &why) == GZ_PAY_OK);
    /* fee = 1,000 + 50,001 = 51,001 msat: amt_in = 50,052,001 msat → 50,053 sat */
    CHECK(gz_pay_fee_msat(50001000u, 1000, 1000) == 51001u);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && o->amt_in == 50053u);
    balances(SP_FUND - 50053u, 50001u, 52u);
    sp_free(&S);
}

/* ---- SIM-PM-6: the payer killed at each of its actions from the request
 * on: one add in any commitment, ever; the payment ends done (or, killed
 * before its record, the request repeated pays once) ---- */
static void kill_each(void)
{
    long k, n_acts = 0;
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    /* a clean run counts the payer's actions */
    start_with_invoice(&inv);
    {
        long before = S.payer.acts;
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        n_acts = S.payer.acts - before;
    }
    sp_free(&S);
    CHECK(n_acts > 4);
    for (k = 0; k < n_acts; k++) {
        int failed_before = check_failures;
        const gz_pay_outp_t *o;
        gz_pay_err_t r;
        start_with_invoice(&inv);
        S.payer.crash_at = S.payer.acts + k;
        r = sp_pay(&S, 1, &inv, 1000000, &why);
        CHECK(r == GZ_PAY_OK);
        if (!S.payer.crashed) CHECK(sp_sync(&S) == 0);
        CHECK(S.payer.crashed);
        CHECK(sp_restart(&S, &S.payer));
        CHECK(sp_sync(&S) == 0);
        /* the person repeats the request (as a client does after an error) */
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 1);
        CHECK(o && o->state == GZ_PAY_OUT_DONE);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
        /* one payment reached the payee: one release, one forward */
        CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
        CHECK(S.v_p2 == 0 && S.v_p3 == 0 && S.v_early == 0 && S.v_p4 == 0 && S.v_p5 == 0 && S.v_up == 0);
        if (check_failures != failed_before) {
            printf("  (payer killed at action %ld of %ld)\n", k, n_acts);
            break;
        }
        sp_free(&S);
    }
    if (k < n_acts) sp_free(&S);
}

/* ---- PM-4a: one invoice is paid once, whatever was paid since. The member's 16 records (GZ_PAY_MAX_OUTP) ---- */
#define N16 GZ_PAY_MAX_OUTP
#define LITTLE 1000u

static uint8_t state_of(uint8_t req)
{
    const gz_pay_outp_t *o = sp_payment(&S, req);
    return o ? o->state : 0;
}

static void paid_now(uint8_t req, const gz_pay_invoice_t *inv)
{
    uint64_t had = sp_bal(&S.payee, 0);
    uint8_t why = 0;
    CHECK(sp_pay(&S, req, inv, 1000000, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE);
    CHECK(sp_sync(&S) == 0);
    CHECK(state_of(req) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == had + inv->amount_msat / 1000u);
}

/* Invoice A paid, 16 more payments, A given again (rev454c P1): its hash is sent once, ever. */
static void once_after_sixteen(void)
{
    static gz_pay_invoice_t v[N16 + 1u];
    uint8_t why = 0;
    uint32_t i, sent;
    CHECK(sp_init(&S, ctx));
    for (i = 0; i <= N16; i++) {
        CHECK(sp_invoice(&S, LITTLE * 1000u, &v[i], &why) == GZ_PAY_OK);
        if (i < N16) paid_now((uint8_t)(i + 1u), &v[i]);
    }
    (void)sp_pay(&S, N16 + 1u, &v[N16], 1000000, &why);   /* the 16th after A: paid or refused, A is remembered */
    CHECK(sp_sync(&S) == 0);
    sent = sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD);
    CHECK(sent >= N16 && state_of(N16) == GZ_PAY_OUT_DONE);
    CHECK(sp_pay(&S, 100, &v[0], 1000000, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == sent);   /* A is not sent a second time */
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    repeated_request();
    routing_limit();
#if GZ_PAY_RULE_OFF == 0
    refusals();
    too_many_pending();
    too_close_to_end();
    add_fields();
    fee_rounded_up();
    kill_each();
    once_after_sixteen();
#else
    (void)fee_rounded_up;
    (void)refusals;
    (void)too_many_pending;
    (void)too_close_to_end;
    (void)add_fields;
    (void)kill_each;
    (void)once_after_sixteen;
    (void)paid_now;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

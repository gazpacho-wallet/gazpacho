/* SL2-C2, the payer (spec/payment.md PM-4, PM-6, PM-8, payment.md 9;
 * SIM-PM-6) in the three-node simulator: the payment record idempotent by
 * request_id and saved before update_add_htlc, crashes before and after the
 * add, too_close_to_end, the routing-fee limit. Every case asserts who ends
 * with which satoshis. Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "../check.h"
#include "sim_pay.h"
#include "../../core/payment/pay_internal.h"   /* pay_once_place, pay_once_note */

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

/* The payer's records as they are now, and byte for byte the same later, in memory and in the journal. */
static gz_pay_outp_t kept[N16];
static void keep(void) { memcpy(kept, S.payer.pay->p.outp, sizeof kept); }
static void all_kept(void)
{
    CHECK(memcmp(kept, S.payer.pay->p.outp, sizeof kept) == 0);
    CHECK(memcmp(kept, S.payer.jp->outp, sizeof kept) == 0);
}

static void at(uint32_t tip, uint64_t now)
{
    S.now = now;
    sp_set_tip(&S, tip);
}

static void payer_killed(void)
{
    S.payer.crashed = 1;
    CHECK(sp_restart(&S, &S.payer));
    CHECK(sp_sync(&S) == 0);
}

/* `inv` given under request `req`: `want` and `w`; nothing saved, nothing sent, every record kept; and
 * gz_pay_check gives the same reason. */
static void not_paid(uint8_t req, const gz_pay_invoice_t *inv, gz_pay_err_t want, uint8_t w)
{
    uint32_t saves = S.payer.n_saves, adds = sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD);
    uint8_t why = 0;
    keep();
    CHECK(gz_pay_check(S.payer.pay, 0, inv, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == w);   /* Kills payonce-check-full */
    S.out->n = 9;
    CHECK(sp_pay(&S, req, inv, 1000000, &why) == want && why == w);
    CHECK(S.out->n == 0 && S.payer.n_saves == saves && state_of(req) == 0);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == adds);
    all_kept();
}

/* `n` invoices paid one after another, one second apart, under requests 1 to n. */
static void pay_many(gz_pay_invoice_t *v, uint32_t n)
{
    uint32_t i;
    uint8_t why = 0;
    for (i = 0; i < n; i++) {
        at(S.tip, S.now + 1u);
        CHECK(sp_invoice(&S, LITTLE * 1000u, &v[i], &why) == GZ_PAY_OK);
        paid_now((uint8_t)(i + 1u), &v[i]);
    }
}

/* A paid under request 1, and the other 15 records its like, for other invoices (requests 2 to 16) */
static void fill(gz_pay_invoice_t *a)
{
    gz_pay_outp_t *p = S.payer.pay->p.outp;
    uint32_t i;
    pay_many(a, 1);
    for (i = 1; i < N16; i++) {
        p[i] = p[0];
        p[i].hash[0] ^= (uint8_t)i;
        memset(p[i].request_id, (int)(i + 1u), sizeof p[i].request_id);
    }
    *S.payer.jp = S.payer.pay->p;
}

static void waits_for(uint32_t pending, uint64_t expires_at, uint32_t block)
{
    gz_pay_wait_t w;
    gz_pay_records_wait(S.payer.pay, &w);
    CHECK(w.pending == pending && w.expires_at == expires_at && w.block == block);
}

/* An onion port that fails */
static int no_onion(void *ctx, const uint8_t host_id[33], const gz_pay_hop_t *h1, const uint8_t payee_id[33],
                    const gz_pay_hop_t *h2, const uint8_t hash[32], uint8_t onion[GZ_PAY_ONION_LEN])
{
    (void)ctx; (void)host_id; (void)h1; (void)payee_id; (void)h2; (void)hash; (void)onion;
    return -1;
}

/* What may be forgotten, when, and what stays (PM-4a) */
static void records(void)
{
    static gz_pay_invoice_t v[N16];
    gz_pay_invoice_t x, y, bad;
    uint8_t why = 0;
    uint32_t h_out;
    uint64_t t0;
    long k, n_acts = 1;
    /* (a) 16 paid: a 17th refused with the reason and what to wait for; A still already paid, after a restart too.
     * Kills payonce-full-why, payonce-wait-block */
    CHECK(sp_init(&S, ctx));
    pay_many(v, N16);
    CHECK(sp_invoice(&S, LITTLE * 1000u, &x, &why) == GZ_PAY_OK);
    h_out = sp_payment(&S, 1)->h_out;
    not_paid(100, &x, GZ_PAY_E_FULL, GZ_PAY_WHY_RECORDS_FULL);
    waits_for(0, v[0].expires_at, h_out + 1u);
    not_paid(101, &v[0], GZ_PAY_OK, GZ_PAY_WHY_ALREADY_PAID);
    payer_killed();
    all_kept();
    not_paid(100, &x, GZ_PAY_E_FULL, GZ_PAY_WHY_RECORDS_FULL);
    not_paid(101, &v[0], GZ_PAY_OK, GZ_PAY_WHY_ALREADY_PAID);
    /* (b) the clock alone, then the chain alone: kept */
    t0 = S.now;
    at(h_out + 1u, v[0].expires_at - 1u);
    not_paid(100, &x, GZ_PAY_E_FULL, GZ_PAY_WHY_RECORDS_FULL);
    at(h_out, v[0].expires_at);
    not_paid(100, &x, GZ_PAY_E_FULL, GZ_PAY_WHY_RECORDS_FULL);
    /* (c) both: A's record gives its place; A is never paid again, with the clock back and after a restart, under
     * its old request or another. Kills payonce-note */
    at(h_out + 1u, v[0].expires_at);
    CHECK(sp_invoice(&S, LITTLE * 1000u, &y, &why) == GZ_PAY_OK);
    paid_now(100, &y);
    CHECK(state_of(1) == 0 && state_of(2) == GZ_PAY_OUT_DONE);
    not_paid(101, &v[0], GZ_PAY_E_REFUSED, GZ_PAY_WHY_EXPIRED);
    at(S.tip, t0);
    not_paid(1, &v[0], GZ_PAY_E_REFUSED, GZ_PAY_WHY_MAYBE_PAID);   /* not `expired`: it is not, by this clock */
    payer_killed();
    not_paid(101, &v[0], GZ_PAY_E_REFUSED, GZ_PAY_WHY_MAYBE_PAID);
    CHECK(S.v_p2 == 0);
    sp_free(&S);

    /* (d) the payer killed at each action of the payment that takes A's place (its record, its send, every record
     * after): the new invoice is paid once, and A never again, at every point */
    for (k = -1; k < n_acts; k++) {
        long before;
        CHECK(sp_init(&S, ctx));
        fill(v);
        t0 = S.now;
        at(sp_payment(&S, 1)->h_out + 1u, v[0].expires_at);
        CHECK(sp_invoice(&S, LITTLE * 1000u, &y, &why) == GZ_PAY_OK);
        before = S.payer.acts;
        if (k >= 0) S.payer.crash_at = before + k;
        CHECK(sp_pay(&S, 100, &y, 1000000, &why) == GZ_PAY_OK);
        if (!S.payer.crashed) CHECK(sp_sync(&S) == 0);
        if (k < 0) n_acts = S.payer.acts - before;
        else payer_killed();
        CHECK(sp_pay(&S, 100, &y, 1000000, &why) == GZ_PAY_OK);   /* asked again, as a client does */
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(100) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == 2u * LITTLE);
        at(S.tip, t0);
        not_paid(101, &v[0], GZ_PAY_E_REFUSED, GZ_PAY_WHY_MAYBE_PAID);
        CHECK(S.v_p2 == 0);
        sp_free(&S);
    }
    CHECK(n_acts > 4);

    /* (e) a failed payment's record goes before any paid one; a command the channel refuses after its place was
     * chosen forgets nothing. Kills payonce-slot-back */
    CHECK(sp_init(&S, ctx));
    fill(v);
    memset(&S.payer.pay->p.outp[N16 - 1u], 0, sizeof S.payer.pay->p.outp[0]);
    CHECK(sp_invoice(&S, LITTLE * 1000u, &x, &why) == GZ_PAY_OK);
    bad = x;
    bad.secret[4] ^= 1;
    CHECK(sp_pay(&S, 90, &bad, 1000000, &why) == GZ_PAY_OK && sp_sync(&S) == 0);
    CHECK(state_of(90) == GZ_PAY_OUT_FAILED);
    keep();
    S.payer.e[0]->p.reest = 1;
    CHECK(sp_pay(&S, 100, &x, 1000000, &why) == GZ_PAY_E_STATE && why == GZ_PAY_WHY_HOST_OFFLINE);
    S.payer.e[0]->p.reest = 0;
    all_kept();
    /* nor does one whose onion cannot be built. Kills payonce-onion-back (rev463b L-3) */
    {
        gz_pay_onion_t *n = &S.payer.pay->cfg.onion, works = *n;
        n->build = no_onion;
        CHECK(sp_pay(&S, 100, &x, 1000000, &why) == GZ_PAY_E_STATE);
        *n = works;
        all_kept();
    }
    paid_now(100, &x);
    CHECK(state_of(90) == 0 && state_of(1) == GZ_PAY_OUT_DONE);
    sp_free(&S);
}

/* Every record held by a withheld payment: the person is told what is pending; no record is given up, whatever the
 * dates and the channel's end (PM-4a, D-fix463-2) */
static void withheld(void)
{
    static gz_pay_invoice_t v[4];
    gz_pay_invoice_t x;
    gz_pay_outp_t *p;
    uint8_t why = 0;
    uint32_t i, h_in;
    uint64_t t0;
    CHECK(sp_init(&S, ctx));
    S.hold_fulfill_b = 1;
    for (i = 0; i < 4; i++) {
        at(S.tip, S.now + 1u);
        CHECK(sp_invoice(&S, LITTLE * 1000u, &v[i], &why) == GZ_PAY_OK);
        CHECK(sp_pay(&S, (uint8_t)(i + 1u), &v[i], 1000000, &why) == GZ_PAY_OK && sp_sync(&S) == 0);
        CHECK(state_of((uint8_t)(i + 1u)) == GZ_PAY_OUT_PENDING);
    }
    /* the other twelve on three more channels, which this world does not have */
    p = S.payer.pay->p.outp;
    for (i = 4; i < N16; i++) {
        p[i] = p[0];
        p[i].ch = 1u + i / 4u;
        p[i].hash[0] ^= (uint8_t)i;
        memset(p[i].request_id, (int)(i + 1u), sizeof p[i].request_id);
    }
    *S.payer.jp = S.payer.pay->p;
    t0 = S.now;
    h_in = p[0].h_in;
    waits_for(N16, 0, 0);   /* nothing but a payment ending. Kills payonce-wait-pending */
    /* past every date: never forgotten, and an invoice is refused with every record as it was. Kills
     * payonce-pending-live, payonce-pending-h-in */
    at(h_in + 5000u, v[3].expires_at + GZ_PAY_EXPIRY_MAX_S);
    CHECK(pay_once_place(S.payer.pay) == -1);
    waits_for(N16, 0, 0);
    S.payer.pay->cfg.ch[0].host_stop_credit = S.payer.pay->cfg.ch[0].host_force_by = 1000000u;
    CHECK(sp_invoice(&S, LITTLE * 1000u, &x, &why) == GZ_PAY_OK);
    CHECK(gz_pay_check(S.payer.pay, 0, &x, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_MANY_PENDING);
    CHECK(gz_pay_check(S.payer.pay, 0, &v[0], 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ALREADY_PAID);
    /* its channel stopped for good: the same */
    S.payer.e[0]->p.failed = 1;
    CHECK(pay_once_place(S.payer.pay) == -1);
    waits_for(N16, 0, 0);
    S.payer.e[0]->p.failed = 0;
    /* what the mark takes from the record it replaces: the later of the expiry of a payment not failed, and the
     * place's own mark. Kills payonce-mark-done, payonce-mark-later */
    {
        gz_pay_outp_t was = p[0], o;
        uint64_t e = v[0].expires_at;
        was.q.quote_expiry = e;
        was.q.route_fee_limit_msat = e - 100u;
        memset(&o, 0, sizeof o);
        pay_once_note(&o, e + 900u, &was);   /* pending: it may have been paid */
        CHECK(o.q.quote_expiry == e + 900u && o.q.route_fee_limit_msat == e);
        was.q.route_fee_limit_msat = e + 100u;
        pay_once_note(&o, e + 900u, &was);
        CHECK(o.q.route_fee_limit_msat == e + 100u);
        was.q.route_fee_limit_msat = e - 100u;
        was.state = GZ_PAY_OUT_FAILED;
        pay_once_note(&o, e + 900u, &was);
        CHECK(o.q.route_fee_limit_msat == e - 100u);
        was.state = GZ_PAY_OUT_PENDING;
        pay_once_note(&o, x.expires_at, &was);
        o.used = 1;
        o.state = GZ_PAY_OUT_FAILED;
        p[0] = o;
    }
    at(S.tip, t0);
    CHECK(gz_pay_check(S.payer.pay, 0, &v[0], 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    /* a record of an older build, its invoice's expiry not known: never forgotten. Kills payonce-unknown-expiry */
    p[0] = p[1];
    p[0].state = GZ_PAY_OUT_DONE;
    p[0].q.quote_expiry = 0;
    p[1].ch = p[2].ch = p[3].ch = 1;
    at(h_in + 1u, v[3].expires_at);
    CHECK(pay_once_place(S.payer.pay) == -1);
    sp_free(&S);
}

/* The bound on an invoice's expiry (D-payonce-2), to the second, for a member and for the host */
static void expiry_bound(void)
{
    gz_pay_invoice_t inv, x;
    uint8_t why = 0;
    start_with_invoice(&inv);
    x = inv;
    x.expires_at = S.now + GZ_PAY_EXPIRY_MAX_S + 1u;
    not_paid(1, &x, GZ_PAY_E_REFUSED, GZ_PAY_WHY_EXPIRES_TOO_LATE);   /* Kills payonce-bound, payonce-bound-edge, payonce-once-why */
    CHECK(sp_host_pay(&S, SP_B, 1, &x, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_EXPIRES_TOO_LATE);
    x.expires_at = UINT64_MAX;
    not_paid(1, &x, GZ_PAY_E_REFUSED, GZ_PAY_WHY_EXPIRES_TOO_LATE);
    x.expires_at = S.now + GZ_PAY_EXPIRY_MAX_S;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_OK && sp_sync(&S) == 0);
    CHECK(state_of(1) == GZ_PAY_OUT_DONE);
    sp_free(&S);
}

/* A backup from before A was paid, restored: A is on no record. The caller says when the restore was, and A, like
 * every invoice that may have been paid since the backup, is refused (D-payonce-4) */
static void backup(void)
{
    static gz_pay_persist_t bp;
    gz_pay_invoice_t inv, x;
    uint8_t why = 0;
    start_with_invoice(&inv);
    bp = S.payer.pay->p;
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK && sp_sync(&S) == 0);
    CHECK(state_of(1) == GZ_PAY_OUT_DONE);
    CHECK(gz_pay_restore(S.payer.pay, &S.payer.cfg, &bp) == GZ_PAY_OK);   /* over a channel that works: one opened since */
    gz_pay_set_env(S.payer.pay, S.tip, S.now);
    CHECK(state_of(1) == 0);
    /* what a wallet that does not say so would do: A is payable again as far as its records tell */
    CHECK(gz_pay_check(S.payer.pay, 0, &inv, 1000000, &why, NULL) == GZ_PAY_OK);
    gz_pay_set_restored(S.payer.pay, S.now);
    CHECK(gz_pay_check(S.payer.pay, 0, &inv, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);   /* Kills payonce-restored */
    /* the last invoice it can have paid, and the first it cannot. Kills payonce-restored-edge */
    x = inv;
    S.now += 10u + GZ_PAY_RESTORE_SLACK_S;
    gz_pay_set_env(S.payer.pay, S.tip, S.now);
    x.expires_at = S.now - 10u + GZ_PAY_EXPIRY_MAX_S;   /* the clock that paid ran two hours ahead. Kills payonce-restored-slack */
    CHECK(gz_pay_check(S.payer.pay, 0, &x, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    x.expires_at++;
    CHECK(gz_pay_check(S.payer.pay, 0, &x, 1000000, &why, NULL) == GZ_PAY_OK);
    /* a clock behind the restore: an invoice that expires before it is refused too. Kills payonce-restored-before */
    gz_pay_set_env(S.payer.pay, S.tip, S.now - 50000u);
    x.expires_at = S.now - 40000u;
    CHECK(gz_pay_check(S.payer.pay, 0, &x, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    /* restored, not known when: every invoice is refused, the longest and the shortest */
    gz_pay_set_restored(S.payer.pay, UINT64_MAX);
    gz_pay_set_env(S.payer.pay, S.tip, S.now);
    x.expires_at = S.now + GZ_PAY_EXPIRY_MAX_S;
    CHECK(gz_pay_check(S.payer.pay, 0, &x, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    x.expires_at = S.now + 1u;
    CHECK(gz_pay_check(S.payer.pay, 0, &x, 1000000, &why, NULL) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_MAYBE_PAID);
    /* the host is not asked this way: a restored one pays nothing (H22) */
    gz_pay_set_restored(S.host.pay, S.now);
    CHECK(S.host.pay->restored_at == 0);   /* Kills payonce-restored-member */
    sp_free(&S);
}

/* ---- HH-46 (ctest hostile_hh46_paid_twice): a host and a payee that know an invoice's secret hand it out again and
 * again, to be paid twice. The member's wallet through long use: new invoices, the clock moving both ways, blocks,
 * the wallet killed at any action. The payee's own record, and the balances, say what was paid ---- */
static uint64_t rs;
static uint32_t rnd(uint32_t n)
{
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return (uint32_t)(rs % n);
}

static void hh46(uint32_t seed, uint32_t n)
{
    enum { MANY = 200 };
    static gz_pay_invoice_t v[MANY];
    static uint8_t paid[MANY];
    gz_pay_chan_t *cf[4] = {&S.payer.cfg.ch[0], &S.payee.cfg.ch[0], &S.host.cfg.ch[SP_A], &S.host.cfg.ch[SP_B]};
    uint32_t i, k, n_v = 0, n_paid = 0, again = 0, full = 0;
    int before = check_failures;
    uint8_t why = 0;
    gz_pay_err_t r;
    rs = 0x9e3779b97f4a7c15ull * (seed + 1u);
    memset(paid, 0, sizeof paid);
    CHECK(n <= MANY && sp_init(&S, ctx));
    for (k = 0; k < 4; k++) cf[k]->host_stop_credit = cf[k]->host_force_by = 1000000u;
    S.payer.pay->cfg.ch[0] = S.payer.cfg.ch[0];
    S.payee.pay->cfg.ch[0] = S.payee.cfg.ch[0];
    S.host.pay->cfg.ch[SP_A] = S.host.cfg.ch[SP_A];
    S.host.pay->cfg.ch[SP_B] = S.host.cfg.ch[SP_B];
    for (i = 0; i < n && check_failures == before; i++) {
        uint64_t now = S.now + rnd(900);
        uint32_t tip = S.tip + (rnd(3) == 0 ? rnd(60) : 0);
        if (rnd(10) == 0) now -= rnd(6000);
        if (rnd(25) == 0) now += 90000u;
        at(tip, now);
        if (sp_invoice(&S, LITTLE * 1000u, &v[n_v], &why) == GZ_PAY_OK) {
            CHECK(sp_sync(&S) == 0);
            k = n_v++;
            if (rnd(4) == 0) S.payer.crash_at = S.payer.acts + (long)rnd(8);
            r = sp_pay(&S, (uint8_t)(1u + k % 250u), &v[k], 1000000, &why);
            if (r == GZ_PAY_E_FULL) full++;
            if (!S.payer.crashed) CHECK(sp_sync(&S) == 0);
            S.payer.crash_at = -1;
            if (S.payer.crashed) payer_killed();
            for (uint32_t j = 0; j < GZ_PAY_MAX_INV; j++)
                if (S.payee.pay->p.inv[j].used && S.payee.pay->p.inv[j].state == GZ_PAY_INV_PAID &&
                    memcmp(S.payee.pay->p.inv[j].hash, v[k].hash, 32) == 0) paid[k] = 1;
            n_paid += paid[k];
        }
        for (k = 0; k < n_v; k++) {   /* every invoice ever paid, handed over again */
            uint8_t rid[GZ_PAY_REQ_LEN];
            if (!paid[k]) continue;
            memset(rid, 0xee, sizeof rid);
            r = gz_pay_send(S.payer.pay, 0, rid, &v[k], 1000000, &why, S.out);
            CHECK(S.out->n == 0 && !gz_pay_payment(S.payer.pay, rid));
            CHECK((r == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID) || (r == GZ_PAY_E_REFUSED && (why == GZ_PAY_WHY_EXPIRED || why == GZ_PAY_WHY_MAYBE_PAID)));
            again++;
        }
    }
    /* to the satoshi: the wallet paid each once, with its fee */
    CHECK(sp_bal(&S.payee, 0) == (uint64_t)n_paid * LITTLE && sp_bal(&S.payer, 0) == SP_FUND - (uint64_t)n_paid * (LITTLE + 2u));
    CHECK(n_paid > 2u * N16 && again > 500u && full > 0 && S.payer.restarts > 5 && S.v_p2 == 0);
    printf("hh46, seed %u: %u paid once each, %u handed over again, %u refused with the records full, %d restarts\n", seed,
           n_paid, again, full, S.payer.restarts);
    sp_free(&S);
}

int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_PAY_RULE_OFF == 0
    if (argc > 1 && strcmp(argv[1], "hh46") == 0) {   /* ctest hostile_hh46_paid_twice */
        hh46(1, 120);
        secp256k1_context_destroy(ctx);
        return check_done();
    }
#else
    (void)argc;
    (void)argv;
#endif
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
    records();
    withheld();
    expiry_bound();
    backup();
#else
    (void)fee_rounded_up;
    (void)refusals;
    (void)too_many_pending;
    (void)too_close_to_end;
    (void)add_fields;
    (void)kill_each;
    (void)once_after_sixteen;
    (void)records;
    (void)withheld;
    (void)expiry_bound;
    (void)backup;
    (void)hh46;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

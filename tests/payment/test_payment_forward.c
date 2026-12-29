/* SL2-C3a, the host forwarding out (spec/payment.md PM-10, PM-11 steps 1
 * and 2, PM-12; SIM-PM-4, SIM-PM-5, R2-4's arithmetic boundary, R2-5) in
 * the three-node simulator: no outgoing add without its forwarding record;
 * each of the host's checks fails the payment back with its code and
 * offers nothing toward the payee. These rules are the host's own money;
 * the rule-off builds show the host's loss. Built on tentative owner
 * decisions (2026-12-07). */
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

/* The payment `inv` is failed back by the host with `code`; nothing
 * offered toward the payee; nothing moved. */
static void refused_by_host(const gz_pay_invoice_t *inv, uint16_t code, uint8_t why_expected)
{
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    CHECK(sp_pay(&S, 1, inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == code && o->why == why_expected);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
    CHECK(sp_fails_with(&S.host, SP_A, code) == 1);
    balances(SP_FUND, 0, 0);
}

static void done(uint8_t req)
{
    const gz_pay_outp_t *o = sp_payment(&S, req);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
}

/* ---- R2-4's boundary in arithmetic, each step delayed to its allowance
 * (PM-12): the payee holds the payment and reveals the secret on chain as
 * late as it can, A + D after h_out (its claim races the host's own
 * timeout, which CE-1 holds D blocks after the host's commitment); the host then forces the silent payer's whole path and claims:
 * (n(payer) + 1)·A + (B − 1) + max(M, M_host) blocks more (PM-OP-5: the
 * margin the host plans with until channel.md 7.3 settles it). It collects
 * amt_in only if that is done by h_in; otherwise the payer reclaims by
 * timeout. The host paid amt_out either way. The host's net, in sat. ---- */
#define SP_MIN_MARGIN (SP_M > SP_MH ? SP_M : SP_MH)
static int64_t r24_host_net(uint32_t h_in, uint32_t h_out, uint64_t amt_in, uint64_t amt_out)
{
    uint64_t learn = (uint64_t)h_out + SP_A_ + SP_D;   /* CE-1: the host's timeout waits D after its commitment */
    uint64_t claimed = learn + (SP_N + 1u) * SP_A_ + (SP_B_ - 1u) + SP_MIN_MARGIN;
    return (claimed <= h_in ? (int64_t)amt_in : 0) - (int64_t)amt_out;
}

/* ---- rule 6, SIM-PM-4: the incoming delta one block short. Off: the
 * host forwards, and in R2-4 loses the amount ---- */
static void in_delta(void)
{
    gz_pay_invoice_t inv, x;
    const gz_pay_outp_t *o;
    uint8_t why = 0;
    start_with_invoice(&inv);
    /* the payer's view of the delta one short: (5 + 2)·6 + 2 + 13 + D = 57 + 144 = 201
     * (its M one short; M = 14 > M_host = 8 is the margin, PM-OP-5), and
     * no fwd_delta in the hint */
    x = inv;
    x.cltv_expiry_delta = 0;
    S.payer.pay->cfg.ch[0].M = SP_M - 1u;
    CHECK(sp_pay(&S, 1, &x, 1000000, &why) == GZ_PAY_OK);
    o = sp_payment(&S, 1);
    CHECK(o && o->h_in - o->h_out == 57u + SP_D);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    if (GZ_PAY_RULE(GZ_PAY_RULE_IN_DELTA)) {
        /* Kills pay-fwd-member: without D the host forwards the delta D short */
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_CLTV_EXPIRY);
        CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
        balances(SP_FUND, 0, 0);
    } else {
        /* forwarded; had the payee held it and claimed on chain at the
         * last moment, the host is out the amount, to the satoshi */
        CHECK(o && o->state == GZ_PAY_OUT_DONE);
        CHECK(r24_host_net(o->h_in, o->h_out, o->amt_in, AMT) == -(int64_t)AMT);
    }
    /* at exactly the delta: forwarded, and in R2-4 the host collects */
    S.payer.pay->cfg.ch[0].M = SP_M;
    {
        gz_pay_invoice_t y;
        CHECK(sp_invoice(&S, AMT * 1000u, &y, &why) == GZ_PAY_OK);
        y.cltv_expiry_delta = 0;
        CHECK(sp_pay(&S, 2, &y, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 2);
        CHECK(o && o->state == GZ_PAY_OUT_DONE && o->h_in - o->h_out == 58u + SP_D);
        CHECK(o && r24_host_net(o->h_in, o->h_out, o->amt_in, AMT) == (int64_t)FEE);
        CHECK(o && r24_host_net(o->h_in - 1u, o->h_out, o->amt_in, AMT) == -(int64_t)AMT);
    }
    sp_free(&S);
}

/* The payer's channel output at E if nothing reached the chain (exit.md P-1
 * step 6): its balance and every payment pending on it, both ways. */
static uint64_t e_payout(const gz_che_t *e)
{
    uint64_t v = e->p.own_state.member_balance;
    uint32_t i;
    for (i = 0; i < e->p.own_state.n_htlcs; i++) v += e->p.own_state.htlcs[i].amount;
    return v;
}

/* ---- rule 7, SIM-PM-5, PM-D3: a payment from a payer at its
 * host_stop_credit; one with h_out one block past its host_force_by, and
 * one at it. Off: forwarded; the payer goes silent, and at E its payout
 * returns the amount to it: the host's loss ---- */
static void stop_payer(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_A].host_stop_credit = SP_TIP;   /* the host's view: the payer's stop date is now */
    S.silent_on_forward = &S.payer;
    if (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYER)) {
        refused_by_host(&inv, GZ_PAY_F_CHANNEL_DISABLED, GZ_PAY_WHY_TOO_CLOSE_TO_END);
    } else {
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(S.payer.silent);
        /* the payee was paid by the host; the payer never removed its payment */
        CHECK(sp_bal(&S.payee, 0) == AMT);
        CHECK(S.host.e[SP_A]->p.own_state.n_htlcs == 1);
        /* at E: the payer's whole channel output returns to it */
        CHECK(e_payout(S.host.e[SP_A]) == SP_FUND);
        /* the host: paid AMT on B, collected nothing on A */
    }
    sp_free(&S);
    if (!GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYER)) return;
    /* h_out one past host_force_by(payer): refused; at it: forwarded */
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_A].host_force_by = 160;   /* h_out = 161 */
    refused_by_host(&inv, GZ_PAY_F_CHANNEL_DISABLED, GZ_PAY_WHY_TOO_CLOSE_TO_END);
    S.host.pay->cfg.ch[SP_A].host_force_by = 161;
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    done(2);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
    /* one block before host_stop_credit(payer): forwarded */
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_A].host_stop_credit = SP_TIP + 1u;
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    done(1);
    sp_free(&S);
}

/* ---- rule 10, R2-5: after host_stop_credit(payee) the host refuses at
 * once, no add toward the payee. Off: offered and credited after the
 * stop date ---- */
static void stop_payee(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_B].host_stop_credit = SP_TIP;
    if (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYEE)) {
        refused_by_host(&inv, GZ_PAY_F_CHANNEL_DISABLED, GZ_PAY_WHY_TOO_CLOSE_TO_END);
    } else {
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);   /* credit toward m after its stop date */
        done(1);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
    }
    sp_free(&S);
}

/* ---- PM-10's other checks, each with its code ---- */
static void other_checks(void)
{
    gz_pay_invoice_t inv, x;
    /* 7 (I-2, fix round 1): h_out one block short of the payee's L8a at the
     * host's tip, the host's H18 delta toward the payee (46) plus the release
     * margin A: 51, where the host's date for ch_out would fall 5 blocks
     * after the offer. Refused (round 0 forwarded from 46, the offer block
     * itself being the host's date: review B of #361 H-1) */
    start_with_invoice(&inv);
    x = inv;
    x.c = gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) - GZ_PAY_PAD - 1u;
    CHECK(x.c + GZ_PAY_PAD == 51u);
    refused_by_host(&x, GZ_PAY_F_EXPIRY_TOO_SOON, GZ_PAY_WHY_TOO_CLOSE_TO_END);   /* Kills pay-i2-fwd, pay-i2-margin. */
    sp_free(&S);
    /* at exactly L8a (52): forwarded and paid, the host's date A blocks after
     * the offer, never forced */
    start_with_invoice(&inv);
    x = inv;
    x.c = gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) - GZ_PAY_PAD;
    {
        uint8_t w = 0;
        CHECK(sp_pay(&S, 1, &x, 1000000, &w) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->state == GZ_PAY_OUT_DONE &&
              sp_payment(&S, 1)->h_out == SP_TIP + 52u);
        CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
    }
    sp_free(&S);
    /* 6: the fee one satoshi short */
    start_with_invoice(&inv);
    x = inv;
    x.fee_base_msat = 0;
    refused_by_host(&x, GZ_PAY_F_FEE_INSUFFICIENT, GZ_PAY_WHY_FAILED);
    sp_free(&S);
    /* 2: no such alias */
    start_with_invoice(&inv);
    x = inv;
    x.scid = 0x99;
    refused_by_host(&x, GZ_PAY_F_UNKNOWN_NEXT_PEER, GZ_PAY_WHY_NO_CHANNEL);
    sp_free(&S);
    /* 2: the alias of the channel it came in on: not sent back to the payer */
    start_with_invoice(&inv);
    x = inv;
    x.scid = S.host.pay->cfg.ch[SP_A].alias;
    refused_by_host(&x, GZ_PAY_F_UNKNOWN_NEXT_PEER, GZ_PAY_WHY_NO_CHANNEL);
    CHECK(sp_sent(&S.host, SP_A, GZ_CHE_MSG_ADD) == 0);
    sp_free(&S);
    /* 3: the payee offline */
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_B].connected = 0;
    refused_by_host(&inv, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE, GZ_PAY_WHY_FAILED);
    sp_free(&S);
    /* 5: below the terms' payment_min_sat; above max_in_flight_sat */
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_B].payment_min_sat = AMT + 1u;
    refused_by_host(&inv, GZ_PAY_F_AMOUNT_BELOW_MINIMUM, GZ_PAY_WHY_BELOW_PAYMENT_MIN);
    sp_free(&S);
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_B].max_in_flight_sat = AMT - 1u;
    refused_by_host(&inv, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE, GZ_PAY_WHY_FAILED);
    sp_free(&S);
    /* at exactly max_in_flight_sat, and at payment_min_sat: forwarded */
    start_with_invoice(&inv);
    S.host.pay->cfg.ch[SP_B].max_in_flight_sat = AMT;
    S.host.pay->cfg.ch[SP_B].payment_min_sat = AMT;
    {
        uint8_t why = 0;
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        done(1);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
    }
    sp_free(&S);
    /* 1: an onion not for the host's key */
    start_with_invoice(&inv);
    S.host.cfg.ch[0].host_id[9] ^= 1;   /* the key the host peels with */
    refused_by_host(&inv, GZ_PAY_F_INVALID_ONION_KEY, GZ_PAY_WHY_FAILED);
    sp_free(&S);
    /* 5a: h_in one block beyond tip + CLTV_MAX at the host (the payer's view
     * one block ahead) */
    start_with_invoice(&inv);
    {
        uint32_t k;
        S.payer.pay->cfg.ch[0].host_force_by = S.host.pay->cfg.ch[SP_A].host_force_by = 5000;
        for (k = 0; k < 2; k++) S.host.pay->cfg.ch[k].host_stop_credit = 4000;
        S.payer.pay->cfg.ch[0].host_stop_credit = 4000;
        x = inv;
        x.c = GZ_PAY_CLTV_MAX - SP_FWD - GZ_PAY_PAD;   /* the most the payer accepts */
        gz_pay_set_env(S.payer.pay, SP_TIP + 1u, S.now);
        refused_by_host(&x, GZ_PAY_F_EXPIRY_TOO_FAR, GZ_PAY_WHY_FAILED);
        CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->h_in == SP_TIP + 1u + GZ_PAY_CLTV_MAX);
    }
    sp_free(&S);
}

/* ---- a payee connected that has not re-established its channel (it knows no tip yet; channel.md 12.1, D-435-2):
 * the payment waits at the host, never offered; paid once the payee answers, else failed back by the first tip at
 * which the payee's L8a no longer fits ---- */
static void payee_waits(void)
{
    gz_pay_invoice_t inv;
    int late;
    for (late = 0; late <= 1; late++) {
        const gz_pay_outp_t *o;
        uint8_t why = 0;
        uint32_t slack, k;
        start_with_invoice(&inv);
        slack = inv.c + GZ_PAY_PAD - gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH);
        CHECK(gz_pay_reconnect(S.host.pay, SP_B, S.out) == GZ_PAY_OK && S.host.e[SP_B]->p.reest == 1);
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        for (k = 1; late && k <= slack; k++) {   /* every tip that still fits: kept, nothing offered */
            sp_set_tip(&S, SP_TIP + k);
            CHECK(sp_sync(&S) == 0);
        }
        o = sp_payment(&S, 1);
        CHECK(o && o->state != GZ_PAY_OUT_DONE && o->state != GZ_PAY_OUT_FAILED);
        CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
        if (late) {
            sp_set_tip(&S, SP_TIP + slack + 1u);
            CHECK(sp_tick(&S, &S.host) && sp_sync(&S) == 0);
            o = sp_payment(&S, 1);
            CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_EXPIRY_TOO_SOON);
            CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
            balances(SP_FUND, 0, 0);
        } else {
            CHECK(sp_reconnect(&S, &S.host, SP_B) && sp_sync(&S) == 0);
            done(1);
            balances(SP_FUND - AMT - FEE, AMT, FEE);
        }
        sp_free(&S);
    }
}

/* ---- P3: the host killed at each of its actions from the payment's
 * arrival on: no outgoing add without its forward on record; on restart
 * the add is sent once or the payment failed back, never two payments
 * toward the payee for one forward (SIM-PM-8, first case) ---- */
static void kill_host_each(void)
{
    long k, n_acts = 0;
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start_with_invoice(&inv);
    {
        long before = S.host.acts;
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        n_acts = S.host.acts - before;
    }
    sp_free(&S);
    CHECK(n_acts > 8);
    for (k = 0; k < n_acts; k++) {
        int failed_before = check_failures;
        start_with_invoice(&inv);
        S.host.crash_at = S.host.acts + k;
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(S.host.crashed);
        CHECK(sp_restart(&S, &S.host));
        CHECK(sp_sync(&S) == 0);
        done(1);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
        CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
        CHECK(S.v_p3 == 0 && S.v_early == 0 && S.v_p4 == 0 && S.v_up == 0 && S.v_failup == 0);
        if (check_failures != failed_before) {
            printf("  (host killed at action %ld of %ld)\n", k, n_acts);
            break;
        }
        sp_free(&S);
    }
    if (k < n_acts) sp_free(&S);
}

/* channel.md 7.4 (rule 38): the host keeps a version of the payee's commitment it took back at a refusal. A payment for
 * the payee waits until that number is revoked, with no update needed for it, and is then forwarded and paid; it is
 * not failed back to the payer. */
static void refusal_waits(void)
{
    gz_pay_invoice_t inv;
    gz_che_t *e;
    uint64_t held;
    uint8_t why = 0;
    start_with_invoice(&inv);
    e = S.host.e[SP_B];
    /* a number a few rounds ahead: the payment comes to be forwarded while the host still waits */
    held = e->p.held_n = e->p.other_n + 6;
    CHECK(gz_che_offer_waits(e) && gz_che_pending(e));
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(!gz_che_offer_waits(e) && e->p.other_revoked >= held && e->p.held_n == held);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);   /* Kills chr-pay-waits */
    done(1);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    in_delta();
    stop_payer();
    stop_payee();
#if GZ_PAY_RULE_OFF == 0
    other_checks();
    payee_waits();
    kill_host_each();
    refusal_waits();
#else
    (void)other_checks;
    (void)payee_waits;
    (void)kill_host_each;
    (void)refusal_waits;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

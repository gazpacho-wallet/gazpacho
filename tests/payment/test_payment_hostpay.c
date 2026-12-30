/* The host pays a member's invoice (spec/payment.md 15a, HP-1 to HP-10) in
 * the three-node simulator. Both channels open at zero under the shipped
 * signer rules (commitment 0 at balance 0, the cap UNPROTECTED_MAX in both
 * signers and both engines), as in a real factory: a member's first balance
 * comes from the host's own payment. Every case asserts who ends with which
 * satoshis, on both ends of each channel.
 *
 *   zero_to_600      balance 0 to 600 on both ends, the record before the add
 *   kill_matrix      host or member killed before each of its actions (each
 *                    save, each send): paid once or not at all, never twice
 *   cap              one satoshi above the cap refused with nothing saved
 *   twice            the same invoice twice pays once
 *   expired          an expired invoice, at the command and at a re-add
 *   other_member     an invoice of another member, field by field
 *   two_at_once      two host payments at once; both members at once
 *   beside_forward   a host payment beside a member's payment through the host
 *   hostile          a member that withholds, delays or answers twice
 *   locks            the gate, H22, the member's refusal, the reconnection
 *   random N         N random histories: host payments, members' payments
 *                    through the host, kills and reconnections
 *
 * Rule-off builds (gazpacho/payment_rules.h): 5 (one payment per request and
 * invoice), 33 (the cap, HP-4), 34 (the member's own invoice, HP-3), 35 (one
 * payment of a hash toward a member, HP-9): each
 * shows what the rule prevents, and that the member still refuses what it
 * refuses today. Built on tentative owner decisions (2026-12-07). */
#define SP_FUND 0u
#define SP_PAY_MIN 1u
#define SP_CAP 0u       /* the shipped cap: UNPROTECTED_MAX */
#define SP_SHIPPED 1    /* commitment 0 opens at zero */
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define CAP 10000u   /* UNPROTECTED_MAX of a channel of 1,000,000 sat (exit.md 4.6) */
#define AMT 600u

/* Run until nothing moves, every killed node started again. */
static void settle(void)
{
    sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
    int round, n, again = 1;
    for (round = 0; round < 40 && again; round++) {
        CHECK(sp_sync(&S) == 0);
        again = 0;
        for (n = 0; n < 3; n++)
            if (nodes[n]->crashed && !nodes[n]->silent) {
                CHECK(sp_restart(&S, nodes[n]));
                again = 1;
            }
    }
    CHECK(!again);
}

/* Every action ran with its record saved first (sim_pay.h's checks). */
static void clean(void)
{
    CHECK(S.v_hp5 == 0 && S.v_hp9 == 0);
    CHECK(S.v_p2 == 0 && S.v_p3 == 0 && S.v_p4 == 0 && S.v_p5 == 0 && S.v_up == 0 && S.v_failup == 0 && S.v_early == 0);
}

static void no_force(void) { CHECK(S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0); }

static uint8_t state_of(uint8_t req)
{
    const gz_pay_outp_t *o = sp_host_payment(&S, req);
    return o ? o->state : 0;
}

static void start(gz_pay_invoice_t *inv, uint64_t sat)
{
    uint8_t why = 0;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_bal(&S.payer, 0) == 0 && sp_bal(&S.payee, 0) == 0);
    CHECK(sp_invoice(&S, sat * 1000u, inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
}

/* Nothing was saved and nothing sent by the host since `saves` and `acts`. */
static void untouched(uint32_t saves, long acts)
{
    uint32_t i;
    CHECK(S.out->n == 0);
    CHECK(S.host.n_saves == saves && S.host.acts == acts);
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) CHECK(!S.host.pay->p.outp[i].used && !S.host.jp->outp[i].used);
    CHECK(S.host.e[SP_A]->p.n_upd == 0 && S.host.e[SP_B]->p.n_upd == 0);
}

#if GZ_PAY_RULE_OFF == 0

/* ---- balance 0 to 600 on both ends, to the satoshi ---- */
static void zero_to_600(void)
{
    gz_pay_invoice_t inv;
    gz_pay_view_t v;
    const gz_pay_outp_t *o;
    uint8_t why = 0, rid[GZ_PAY_REQ_LEN], h[32];
    uint32_t a_before;
    start(&inv, AMT);
    a_before = S.host.n_log;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE);
    /* saved first, then sent, once: the payer's record (P2, anchored), then update_add_htlc of the amount.
     * Kills hostpay-saved-first */
    CHECK(S.out->n == 2);
    CHECK(S.out->act[0].kind == GZ_PAY_ACT_SAVE && (S.out->act[0].records & GZ_PAY_REC_PAYMENT));
    CHECK(gz_pay_record_type(S.out->act[0].records) == 0x00060004u);
    CHECK(S.out->act[1].kind == GZ_PAY_ACT_SEND && S.out->act[1].ch == SP_B && S.out->act[1].w.m.type == GZ_CHE_MSG_ADD);
    CHECK(S.out->act[1].w.m.amount == AMT && S.out->act[1].w.has_onion);   /* no fee: the invoice's amount */
    CHECK(memcmp(S.out->act[1].w.m.hash, inv.hash, 32) == 0);
    CHECK(S.out->act[1].w.m.cltv == S.tip + inv.c + GZ_PAY_PAD);
    o = sp_host_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_PENDING && o->amt_in == AMT && o->amt_out_msat == AMT * 1000u);
    CHECK(o && o->h_in == o->h_out && o->h_out == S.tip + inv.c + GZ_PAY_PAD && o->ch == SP_B);
    memset(rid, 1, sizeof rid);
    CHECK(gz_pay_view_sent(S.host.pay, rid, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING);
    CHECK(sp_sync(&S) == 0);
    /* 600 on both ends of the member's channel; the other channel untouched */
    CHECK(gz_che_member_balance(S.host.e[SP_B]) == AMT && gz_che_member_balance(S.payee.e[0]) == AMT);
    CHECK(sp_bal(&S.payee, 0) == AMT && sp_bal(&S.payer, 0) == 0);
    CHECK(S.host.e[SP_B]->p.own_state.n_htlcs == 0 && S.payee.e[0]->p.own_state.n_htlcs == 0);
    CHECK(S.host.e[SP_B]->p.n_upd == 0 && S.host.e[SP_A]->p.n_upd == 0);
    /* from the host's side only: nothing was asked of, or sent to, any other member */
    {
        uint32_t i;
        for (i = a_before; i < S.host.n_log; i++) CHECK(S.host.log[i].kind != GZ_PAY_ACT_SEND || S.host.log[i].ch == SP_B);
    }
    CHECK(S.payer.n_log == 0 || S.payer.log[S.payer.n_log - 1].kind != GZ_PAY_ACT_SEND || sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    o = sp_host_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && o->has_preimage);   /* Kills hostpay-fulfil-own */
    if (o) {
        gz_ch_sha256(o->preimage, 32, h);
        CHECK(memcmp(h, inv.hash, 32) == 0);   /* the host's proof of payment */
    }
    CHECK(gz_pay_view_sent(S.host.pay, rid, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE && v.amount_msat == AMT * 1000u);
    CHECK(gz_pay_view_received(S.payee.pay, inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1 && sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
    /* no forward and no hold was made of it */
    {
        uint32_t i;
        for (i = 0; i < GZ_PAY_MAX_FWD; i++) CHECK(!S.host.pay->p.fwd[i].used);
        for (i = 0; i < GZ_PAY_MAX_XHOLD; i++) CHECK(!S.host.pay->p.xhold[i].used);
    }
    /* the journal holds the same */
    CHECK(S.host.jp->outp[0].used && S.host.jp->outp[0].state == GZ_PAY_OUT_DONE && S.host.jc[SP_B]->own_state.member_balance == AMT);
    clean();
    no_force();
    /* a member cannot start one, and the host cannot use the member's call. Kills hostpay-role, hostpay-ch-range */
    CHECK(sp_invoice(&S, 100000u, &inv, &why) == GZ_PAY_OK);
    S.out->n = 7;
    CHECK(gz_pay_host_send(S.payee.pay, 0, rid, &inv, &why, S.out) == GZ_PAY_E_ARG && S.out->n == 7);
    CHECK(gz_pay_send(S.host.pay, SP_B, rid, &inv, 0, &why, S.out) == GZ_PAY_E_ARG);
    CHECK(gz_pay_host_send(S.host.pay, 2, rid, &inv, &why, S.out) == GZ_PAY_E_ARG);
    CHECK(gz_pay_host_send(S.host.pay, SP_B, NULL, &inv, &why, S.out) == GZ_PAY_E_ARG);
    CHECK(gz_pay_host_send(S.host.pay, SP_B, rid, NULL, &why, S.out) == GZ_PAY_E_ARG);
    sp_free(&S);
}

/* ---- the host or the member killed before each of its actions: every
 * record, and before and after each send. Paid once or not at all; the
 * command repeated, and then given again under a new request, pays the
 * invoice exactly once in all ---- */
static void kill_matrix(int only)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    int which;
    for (which = 0; which < 2; which++) {
        long k, n_acts, before;
        sp_node_t *nd;
        if (only >= 0 && which != only) continue;
        start(&inv, AMT);
        nd = which == 0 ? &S.host : &S.payee;
        before = nd->acts;
        CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        n_acts = nd->acts - before;
        CHECK(n_acts >= 6);
        sp_free(&S);
        for (k = 0; k < n_acts; k++) {
            int failed_before = check_failures;
            uint8_t st1, st2;
            uint64_t mid;
            start(&inv, AMT);
            nd = which == 0 ? &S.host : &S.payee;
            nd->crash_at = nd->acts + k;
            sp_host_pay(&S, SP_B, 1, &inv, &why);   /* killed inside it: at k = 0 before the record is saved */
            if (!nd->crashed) CHECK(sp_sync(&S) == 0);
            CHECK(nd->crashed);
            /* at the kill: nothing above the amount on either end's commitment */
            CHECK(gz_che_member_balance(S.host.e[SP_B]) <= AMT && gz_che_member_balance(S.payee.e[0]) <= AMT);
            settle();
            st1 = state_of(1);
            mid = sp_bal(&S.payee, 0);
            /* paid once or not at all: both ends agree, and the record says which */
            CHECK(mid == 0 || mid == AMT);
            CHECK((st1 == GZ_PAY_OUT_DONE) == (mid == AMT));
            CHECK(st1 == GZ_PAY_OUT_DONE || st1 == GZ_PAY_OUT_FAILED || st1 == 0);
            /* the host's person repeats the command: the same request pays nothing more */
            CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) != GZ_PAY_E_ARG);
            settle();
            if (st1) CHECK(sp_bal(&S.payee, 0) == mid && state_of(1) == st1);
            /* and gives the invoice again under a new request: paid now if it was not, never twice */
            CHECK(sp_host_pay(&S, SP_B, 2, &inv, &why) == GZ_PAY_OK);
            settle();
            st1 = state_of(1);
            st2 = state_of(2);
            CHECK(sp_bal(&S.payee, 0) == AMT && sp_bal(&S.payer, 0) == 0);
            CHECK((st1 == GZ_PAY_OUT_DONE) + (st2 == GZ_PAY_OUT_DONE) == 1);
            CHECK(st1 != GZ_PAY_OUT_PENDING && st2 != GZ_PAY_OUT_PENDING);
            CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
            CHECK(S.host.e[SP_B]->p.n_upd == 0 && S.payee.e[0]->p.n_upd == 0);
            clean();
            no_force();
            if (check_failures != failed_before) {
                printf("  (%s killed at action %ld of %ld)\n", nd->name, k, n_acts);
                break;
            }
            sp_free(&S);
        }
        if (k < n_acts) sp_free(&S);
    }
}

/* ---- the cap: one satoshi above it refused with nothing saved; at it, paid ---- */
static void cap(void)
{
    gz_pay_invoice_t inv, big, one;
    uint8_t why = 0;
    uint32_t saves;
    long acts;
    CHECK(sp_init(&S, ctx));
    CHECK(gz_che_unprotected_max(S.host.e[SP_B]) == CAP && gz_che_balance_cap(S.host.e[SP_B]) == CAP);
    /* the member itself issues none above what it can receive (PM-3) */
    CHECK(sp_invoice(&S, (CAP + 1u) * 1000u, &big, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(sp_invoice(&S, CAP * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* its invoice with one satoshi more (a member whose program is not ours) */
    big = inv;
    big.amount_msat = (CAP + 1u) * 1000u;
    saves = S.host.n_saves;
    acts = S.host.acts;
    S.out->n = 5;
    CHECK(sp_host_pay(&S, SP_B, 1, &big, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    untouched(saves, acts);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == 0 && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
    /* exactly the cap: paid. Kills hostpay-cap-edge */
    CHECK(sp_host_pay(&S, SP_B, 2, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == CAP && state_of(2) == GZ_PAY_OUT_DONE);
    /* at the cap: not one satoshi more, by the member or by the host */
    CHECK(sp_invoice(&S, 1000u, &one, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    one = inv;
    one.amount_msat = 1000u;
    one.hash[0] ^= 1;
    saves = S.host.n_saves;
    acts = S.host.acts;
    CHECK(sp_host_pay(&S, SP_B, 3, &one, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(S.out->n == 0 && S.host.n_saves == saves && S.host.acts == acts && state_of(3) == 0);
    CHECK(sp_bal(&S.payee, 0) == CAP);
    clean();
    sp_free(&S);
    /* whatever cap the channel's signer is configured with (a stand-in's is lifted, MT-54): the host's own
     * payment keeps the member's sum at UNPROTECTED_MAX, pending payments counted. Kills hostpay-cap,
     * hostpay-cap-over, hostpay-cap-pending */
    {
        gz_pay_invoice_t half;
        start(&inv, CAP);
        S.host.e[SP_B]->cfg.balance_cap = UINT64_MAX;
        big = inv;
        big.amount_msat = (CAP + 1u) * 1000u;
        saves = S.host.n_saves;
        acts = S.host.acts;
        CHECK(sp_host_pay(&S, SP_B, 1, &big, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
        untouched(saves, acts);
        CHECK(sp_invoice(&S, 5000000u, &half, &why) == GZ_PAY_OK);
        S.hold_fulfill_b = 1;   /* 5,000 pending, not yet the member's */
        CHECK(sp_host_pay(&S, SP_B, 2, &half, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(2) == GZ_PAY_OUT_PENDING);
        one = inv;
        one.hash[3] ^= 1;
        one.amount_msat = 5001000u;
        saves = S.host.n_saves;
        CHECK(sp_host_pay(&S, SP_B, 3, &one, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
        CHECK(S.out->n == 0 && S.host.n_saves == saves && state_of(3) == 0);
        S.hold_fulfill_b = 0;
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_bal(&S.payee, 0) == 5000u);
        sp_free(&S);
        /* and a signer's cap below it is kept too, by the same answer. Kills hostpay-cap-engine */
        start(&inv, AMT);
        S.host.e[SP_B]->cfg.balance_cap = AMT - 1u;
        saves = S.host.n_saves;
        acts = S.host.acts;
        CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
        untouched(saves, acts);
        sp_free(&S);
    }
    /* the terms' limits: below payment_min, above payment_max, above the in-flight limit, not whole satoshis,
     * no amount, no payment_secret: each refused with nothing saved. Kills (by case) hostpay-min, hostpay-max,
     * hostpay-inflight, hostpay-whole-sat, hostpay-secret, hostpay-cltv-max, hostpay-l8a, hostpay-stop-date,
     * hostpay-force-by, hostpay-l1, hostpay-offline, hostpay-gate-open */
    {
        static const struct { int f; uint8_t why; } C[] = {
            {0, GZ_PAY_WHY_BELOW_PAYMENT_MIN}, {1, GZ_PAY_WHY_ABOVE_PAYMENT_MAX}, {2, GZ_PAY_WHY_ABOVE_RECEIVABLE},
            {3, GZ_PAY_WHY_NOT_AN_INVOICE},    {4, GZ_PAY_WHY_NOT_AN_INVOICE},    {5, GZ_PAY_WHY_NOT_AN_INVOICE},
            {6, GZ_PAY_WHY_NOT_AN_INVOICE},    {7, GZ_PAY_WHY_TOO_CLOSE_TO_END},  {8, GZ_PAY_WHY_TOO_CLOSE_TO_END},
            {9, GZ_PAY_WHY_TOO_CLOSE_TO_END},  {10, GZ_PAY_WHY_NO_CHANNEL},       {11, GZ_PAY_WHY_HOST_OFFLINE},
            {12, GZ_PAY_WHY_NO_CHANNEL}};
        uint32_t i;
        for (i = 0; i < sizeof C / sizeof C[0]; i++) {
            gz_pay_chan_t *hc;
            gz_pay_invoice_t x;
            int f = C[i].f, failed_before = check_failures;
            start(&inv, AMT);
            hc = &S.host.pay->cfg.ch[SP_B];
            x = inv;
            if (f == 0) hc->payment_min_sat = AMT + 1u;
            if (f == 1) hc->payment_max_sat = AMT - 1u;
            if (f == 2) hc->max_in_flight_sat = AMT - 1u;
            if (f == 3) x.amount_msat += 1u;
            if (f == 4) x.amount_msat = 0;
            if (f == 5) x.has_secret = 0;
            if (f == 6) x.c = GZ_PAY_CLTV_MAX - GZ_PAY_PAD + 1u;                                  /* locked too long */
            if (f == 7) x.c = gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) - GZ_PAY_PAD - 1u;   /* one block under L8a */
            if (f == 8) hc->host_stop_credit = S.tip;                                             /* the stop date */
            if (f == 9) hc->host_force_by = S.tip + x.c + GZ_PAY_PAD - 1u;                        /* the host's date */
            if (f == 10) hc->design2 = 0;                                                         /* L1 */
            if (f == 11) hc->connected = 0;
            if (f == 12) S.host.e[SP_B]->cfg.gate_passed = 0;                                     /* the gate's answer at the open */
            saves = S.host.n_saves;
            acts = S.host.acts;
            why = 0;
            CHECK(sp_host_pay(&S, SP_B, 1, &x, &why) == GZ_PAY_E_REFUSED && why == C[i].why);
            untouched(saves, acts);
            /* each at its edge: paid */
            if (f == 0) hc->payment_min_sat = AMT;
            if (f == 1) hc->payment_max_sat = AMT;
            if (f == 2) hc->max_in_flight_sat = AMT;
            if (f == 6) x.c = GZ_PAY_CLTV_MAX - GZ_PAY_PAD;
            if (f == 7) x.c = gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) - GZ_PAY_PAD;
            if (f == 8) hc->host_stop_credit = S.tip + 1u;
            if (f == 9) hc->host_force_by = S.tip + x.c + GZ_PAY_PAD;
            if (f <= 2 || (f >= 7 && f <= 9)) {
                CHECK(sp_host_pay(&S, SP_B, 1, &x, &why) == GZ_PAY_OK);
                CHECK(sp_sync(&S) == 0);
                CHECK(sp_bal(&S.payee, 0) == AMT && state_of(1) == GZ_PAY_OUT_DONE);
            } else if (f == 6) {
                /* at the bound the lock time is no longer the reason: the host's own date for this member is */
                CHECK(sp_host_pay(&S, SP_B, 1, &x, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_CLOSE_TO_END);
                untouched(saves, acts);
            }
            if (check_failures != failed_before) printf("  (limit case %d)\n", f);
            sp_free(&S);
        }
    }
}

/* ---- the same invoice twice pays once ---- */
static void twice(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start(&inv, AMT);
    /* twice before anything settles, under one request and under two */
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE);
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK && S.out->n == 0);
    CHECK(sp_host_pay(&S, SP_B, 2, &inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID && S.out->n == 0);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == AMT && state_of(1) == GZ_PAY_OUT_DONE && state_of(2) == 0);
    /* and after it is paid. Kills hostpay-invoice-once */
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK && S.out->n == 0);
    CHECK(sp_host_pay(&S, SP_B, 3, &inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID && S.out->n == 0);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == AMT && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1 && state_of(3) == 0);
    /* a failed payment's invoice may be paid again (a wrong payment_secret: the member fails it back) */
    {
        gz_pay_invoice_t b, bad;
        CHECK(sp_invoice(&S, 400000u, &b, &why) == GZ_PAY_OK);
        bad = b;
        bad.secret[5] ^= 1;
        CHECK(sp_host_pay(&S, SP_B, 4, &bad, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(4) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == AMT);   /* Kills hostpay-done-preimage */
        CHECK(sp_host_payment(&S, 4)->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
        /* its request again, even with the right invoice: the failed payment on record, nothing sent.
         * Kills hostpay-request-once */
        CHECK(sp_host_pay(&S, SP_B, 4, &b, &why) == GZ_PAY_OK && S.out->n == 0);
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(4) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == AMT);
        CHECK(sp_host_pay(&S, SP_B, 5, &b, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE);
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(5) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == AMT + 400u);
    }
    clean();
    no_force();
    sp_free(&S);
}

/* ---- an expired invoice: refused at the command; and one that expires
 * while the host is down between its record and its send is not offered ---- */
static void expired(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    uint32_t saves;
    long acts;
    start(&inv, AMT);
    S.now = inv.expires_at;   /* at its expiry: expired. Kills hostpay-expired */
    sp_set_tip(&S, S.tip);
    saves = S.host.n_saves;
    acts = S.host.acts;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_EXPIRED);
    untouched(saves, acts);
    S.now = inv.expires_at - 1u;   /* one second before: paid */
    sp_set_tip(&S, S.tip);
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == AMT && state_of(1) == GZ_PAY_OUT_DONE);
    sp_free(&S);

    start(&inv, AMT);
    S.host.crash_at = S.host.acts + 1;   /* the record saved, the add not sent */
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(S.host.crashed && S.host.jp->outp[0].used && S.host.jp->outp[0].state == GZ_PAY_OUT_PENDING);
    S.now = inv.expires_at;
    sp_set_tip(&S, S.tip);
    settle();
    CHECK(state_of(1) == GZ_PAY_OUT_FAILED && sp_host_payment(&S, 1)->why == GZ_PAY_WHY_EXPIRED);   /* Kills hostpay-readd-expiry */
    CHECK(sp_bal(&S.payee, 0) == 0 && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
    sp_free(&S);

    /* the same, the host back in time: offered once under the same record, and paid */
    start(&inv, AMT);
    S.host.crash_at = S.host.acts + 1;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(S.host.crashed);
    settle();
    CHECK(state_of(1) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == AMT && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    clean();
    sp_free(&S);

    /* the host back after the payment's own dates: not offered */
    start(&inv, AMT);
    S.host.crash_at = S.host.acts + 1;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(S.host.crashed);
    sp_set_tip(&S, S.tip + inv.c + GZ_PAY_PAD - gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) + 1u);   /* one block past L8a */
    settle();
    CHECK(state_of(1) == GZ_PAY_OUT_FAILED && sp_host_payment(&S, 1)->why == GZ_PAY_WHY_TOO_CLOSE_TO_END);   /* Kills hostpay-readd-dates */
    CHECK(sp_bal(&S.payee, 0) == 0 && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0);
    sp_free(&S);
}

/* ---- an invoice of another member, or for another channel or host ---- */
static void other_member(void)
{
    gz_pay_invoice_t mine, theirs, x;
    uint8_t why = 0;
    uint32_t saves;
    long acts;
    int f;
    start(&mine, AMT);
    CHECK(sp_invoice_of(&S, &S.payer, AMT * 1000u, &theirs, &why) == GZ_PAY_OK);   /* the other member's, for channel A */
    CHECK(sp_sync(&S) == 0);
    saves = S.host.n_saves;
    acts = S.host.acts;
    /* the other member's invoice over this member's channel, and this member's over the other's */
    CHECK(sp_host_pay(&S, SP_B, 1, &theirs, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
    untouched(saves, acts);
    CHECK(sp_host_pay(&S, SP_A, 1, &mine, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
    untouched(saves, acts);
    /* field by field: another payee key, another alias, another host. Kills hostpay-own-payee, hostpay-own-alias,
     * hostpay-own-host */
    for (f = 0; f < 3; f++) {
        x = mine;
        if (f == 0) memcpy(x.payee_id, theirs.payee_id, 33);
        if (f == 1) x.scid = theirs.scid;
        if (f == 2) x.host_id[7] ^= 1;
        CHECK(sp_host_pay(&S, SP_B, 1, &x, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
        untouched(saves, acts);
    }
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == 0 && sp_bal(&S.payer, 0) == 0);
    /* a host whose configuration does not name the member's node key is bound by its own key and the alias: the
     * other member's invoice, and this member's for the other channel, are still refused; this member's invoice
     * with another payee key is offered, cannot be read by the member, and fails: nothing is paid.
     * Kills hostpay-own-key-known */
    memset(S.host.pay->cfg.ch[SP_B].node_id, 0, 33);
    CHECK(sp_host_pay(&S, SP_B, 1, &theirs, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
    untouched(saves, acts);
    x = mine;
    memcpy(x.payee_id, theirs.payee_id, 33);
    CHECK(sp_host_pay(&S, SP_B, 9, &x, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(state_of(9) == GZ_PAY_OUT_FAILED && sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(sp_bal(&S.payee, 0) == 0 && sp_bal(&S.payer, 0) == 0);
    /* each over its own channel: paid */
    CHECK(sp_host_pay(&S, SP_B, 1, &mine, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_A, 2, &theirs, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == AMT && sp_bal(&S.payer, 0) == AMT);
    CHECK(state_of(1) == GZ_PAY_OUT_DONE && state_of(2) == GZ_PAY_OUT_DONE);
    clean();
    no_force();
    sp_free(&S);
}

/* ---- two host payments at once ---- */
static void two_at_once(void)
{
    gz_pay_invoice_t a, b, c;
    uint8_t why = 0;
    uint32_t saves;
    start(&a, AMT);
    CHECK(sp_invoice(&S, 400000u, &b, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 1, &a, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 2, &b, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == AMT + 400u && state_of(1) == GZ_PAY_OUT_DONE && state_of(2) == GZ_PAY_OUT_DONE);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);
    /* two that pass the cap together: the member may issue both (each fits by itself); the host pays the
     * first, and refuses the second while the first is pending, with nothing saved for it */
    CHECK(sp_invoice(&S, 5000000u, &a, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, 4001000u, &b, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, 4000000u, &c, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 3, &a, &why) == GZ_PAY_OK);
    saves = S.host.n_saves;
    CHECK(sp_host_pay(&S, SP_B, 4, &b, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(S.out->n == 0 && S.host.n_saves == saves && state_of(4) == 0);
    CHECK(sp_host_pay(&S, SP_B, 5, &c, &why) == GZ_PAY_OK);   /* 1,000 + 5,000 + 4,000: the cap exactly */
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == CAP && state_of(3) == GZ_PAY_OUT_DONE && state_of(5) == GZ_PAY_OUT_DONE);
    /* and after: still refused, the member at the cap */
    CHECK(sp_host_pay(&S, SP_B, 6, &b, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    clean();
    no_force();
    sp_free(&S);
    /* both members at once, each over its own channel */
    start(&a, AMT);
    CHECK(sp_invoice_of(&S, &S.payer, 700000u, &b, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 1, &a, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_A, 2, &b, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == AMT && sp_bal(&S.payer, 0) == 700u);
    CHECK(state_of(1) == GZ_PAY_OUT_DONE && state_of(2) == GZ_PAY_OUT_DONE);
    clean();
    sp_free(&S);
    /* the host's own pending payments count in the in-flight limit (PM-10 step 5). Kills hostpay-inflight-own */
    start(&a, AMT);
    S.host.pay->cfg.ch[SP_B].max_in_flight_sat = 1000u;
    S.hold_fulfill_b = 1;
    CHECK(sp_host_pay(&S, SP_B, 1, &a, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    b = a;
    b.hash[2] ^= 1;
    b.amount_msat = 401000u;
    saves = S.host.n_saves;
    CHECK(sp_host_pay(&S, SP_B, 2, &b, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(S.out->n == 0 && S.host.n_saves == saves && state_of(2) == 0);
    CHECK(sp_invoice(&S, 400000u, &c, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 3, &c, &why) == GZ_PAY_OK);
    S.hold_fulfill_b = 0;
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == 1000u);
    sp_free(&S);
    /* five at once: the channel takes four each way (7.5); the fifth is refused with nothing saved.
     * Kills hostpay-count */
    {
        gz_pay_invoice_t v[5];
        uint8_t i;
        start(&v[0], 100u);
        for (i = 1; i < 5; i++) CHECK(sp_invoice(&S, 100000u, &v[i], &why) == GZ_PAY_OK);
        for (i = 0; i < 4; i++) CHECK(sp_host_pay(&S, SP_B, (uint8_t)(10u + i), &v[i], &why) == GZ_PAY_OK);
        saves = S.host.n_saves;
        CHECK(sp_host_pay(&S, SP_B, 14, &v[4], &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_TOO_MANY_PENDING);
        CHECK(S.out->n == 0 && S.host.n_saves == saves && state_of(14) == 0);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_bal(&S.payee, 0) == 400u);
        CHECK(sp_host_pay(&S, SP_B, 14, &v[4], &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_bal(&S.payee, 0) == 500u);
        clean();
        sp_free(&S);
    }
}

static uint64_t fee_in(uint64_t sat)
{
    uint64_t msat = sat * 1000u + gz_pay_fee_msat(sat * 1000u, 1000, 1000);
    return msat / 1000u + (msat % 1000u ? 1u : 0u);
}

/* The payer's payment travels until the host has offered it to the payee (and no further). */
static void until_forwarded(void)
{
    int guard;
    for (guard = 0; guard < 200 && gz_che_pending_way(S.host.e[SP_B], GZ_CH_SIDE_HOST) == 0; guard++) {
        sp_node_t *nodes[2] = {&S.host, &S.payer};
        int n;
        for (n = 0; n < 2; n++) {
            gz_che_t *e = nodes[n]->e[SP_A];
            if (nodes[n]->in[SP_A].head != nodes[n]->in[SP_A].tail) sp_deliver(&S, nodes[n], SP_A);
            else if (gz_che_pending(e) && !e->p.waiting_revoke && e->p.have_vnonce && !e->p.reest &&
                     gz_pay_commit(nodes[n]->pay, SP_A, S.out) == GZ_PAY_OK)
                sp_run(&S, nodes[n]);
        }
        if (gz_che_pending_way(S.host.e[SP_B], GZ_CH_SIDE_HOST) == 0) sp_tick(&S, &S.host);
    }
    CHECK(gz_che_pending_way(S.host.e[SP_B], GZ_CH_SIDE_HOST) == 1);
}

/* ---- a host payment beside a member's payment through the host ---- */
static void beside_forward(void)
{
    gz_pay_invoice_t first, a, b;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    /* the payer's first balance is the host's payment too */
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice_of(&S, &S.payer, 5000000u, &first, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_A, 1, &first, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payer, 0) == 5000u);
    /* at once: the payer pays 2,000 to the payee through the host, the host pays the payee 600 */
    CHECK(sp_invoice(&S, 2000000u, &a, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, AMT * 1000u, &b, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 7, &a, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 2, &b, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payer, 0) == 5000u - fee_in(2000u));
    CHECK(sp_bal(&S.payee, 0) == 2000u + AMT);
    o = sp_payment(&S, 7);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && state_of(2) == GZ_PAY_OUT_DONE);
    /* the host: 5,000 and 600 paid of its own, the fee of the forward earned; nothing else moved */
    CHECK(fee_in(2000u) - 2000u == 3u);
    clean();
    no_force();
    /* the other order of arrival, and the forward failing (a wrong secret) beside a host payment that is paid */
    CHECK(sp_invoice(&S, 1000000u, &a, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, 300000u, &b, &why) == GZ_PAY_OK);
    a.secret[1] ^= 1;
    CHECK(sp_host_pay(&S, SP_B, 3, &b, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 8, &a, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payer, 0) == 5000u - fee_in(2000u) && sp_bal(&S.payee, 0) == 2000u + AMT + 300u);
    o = sp_payment(&S, 8);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && state_of(3) == GZ_PAY_OUT_DONE);
    clean();
    /* the cap counts both: with 2,900 held, a forward of 4,000 pending and a host payment of 3,101 would
     * pass 10,000: the host's own payment is refused, the member's goes through */
    CHECK(sp_invoice_of(&S, &S.payer, 5000000u, &first, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_A, 4, &first, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_invoice(&S, 4000000u, &a, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, 3101000u, &b, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 9, &a, 1000000, &why) == GZ_PAY_OK);
    until_forwarded();   /* the forward reaches the host's channel with the payee first */
    CHECK(sp_host_pay(&S, SP_B, 5, &b, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(S.out->n == 0 && state_of(5) == 0);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == 2900u + 4000u);
    b.amount_msat = 3100000u;   /* 6,900 + 3,100: the cap exactly */
    CHECK(sp_host_pay(&S, SP_B, 6, &b, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* the member asked 3,101 in its invoice: 3,100 is short, failed back by its own check, nothing paid */
    CHECK(state_of(6) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == 6900u);
    clean();
    no_force();
    sp_free(&S);

    /* one invoice given to both: the payer pays it through the host while the host pays it itself. The
     * host offers the member one payment of a hash, never a second beside its own (HP-9): the member is paid
     * once, and the host never keeps a payer's money with the secret of its own payment */
    {
        uint64_t payer0;
        uint32_t saves;
        /* the host's own first: the payer's is failed back by the host, never offered to the member.
         * Kills hostpay-one-forward */
        CHECK(sp_init(&S, ctx));
        CHECK(sp_invoice_of(&S, &S.payer, 5000000u, &first, &why) == GZ_PAY_OK);
        CHECK(sp_host_pay(&S, SP_A, 1, &first, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        payer0 = sp_bal(&S.payer, 0);
        CHECK(sp_invoice(&S, 1000000u, &a, &why) == GZ_PAY_OK);
        S.hold_fulfill_b = 1;   /* the host's own stays pending while the payer's arrives */
        CHECK(sp_host_pay(&S, SP_B, 2, &a, &why) == GZ_PAY_OK);
        CHECK(sp_pay(&S, 7, &a, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 7);
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
        CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1 && sp_fails_with(&S.host, SP_A, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 1);
        CHECK(sp_bal(&S.payer, 0) == payer0);
        S.hold_fulfill_b = 0;
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(2) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == 1000u && sp_bal(&S.payer, 0) == payer0);
        /* the host has the secret now: a payer's late payment of the same invoice is still not taken with
         * it (the member fails it: paid once) */
        CHECK(sp_pay(&S, 8, &a, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 8);
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && sp_bal(&S.payer, 0) == payer0 && sp_bal(&S.payee, 0) == 1000u);
        clean();
        no_force();
        sp_free(&S);
        /* the payer's first: the host's own is refused with nothing saved, and the payer's is paid.
         * Kills hostpay-one-own */
        CHECK(sp_init(&S, ctx));
        CHECK(sp_invoice_of(&S, &S.payer, 5000000u, &first, &why) == GZ_PAY_OK);
        CHECK(sp_host_pay(&S, SP_A, 1, &first, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_invoice(&S, 1000000u, &a, &why) == GZ_PAY_OK);
        CHECK(sp_pay(&S, 7, &a, 1000000, &why) == GZ_PAY_OK);
        until_forwarded();
        saves = S.host.n_saves;
        S.out->n = 4;
        CHECK(sp_host_pay(&S, SP_B, 2, &a, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ALREADY_PAID);
        CHECK(S.out->n == 0 && S.host.n_saves == saves && state_of(2) == 0);
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 7);
        CHECK(o && o->state == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == 1000u);
        CHECK(sp_bal(&S.payer, 0) == 5000u - fee_in(1000u) && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
        /* the forward ended and the invoice paid: the host's own is offered now, and failed by the member */
        CHECK(sp_host_pay(&S, SP_B, 2, &a, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(state_of(2) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == 1000u);
        clean();
        no_force();
        sp_free(&S);
    }
}

/* The host's update_fulfill_htlc from the payee is held at the head of its queue (sim_pay.h). */
static gz_pay_wire_t *held_fulfil(void)
{
    sp_q_t *q = &S.host.in[SP_B];
    if (q->head == q->tail || q->m[q->head % SP_QUEUE].m.type != GZ_CHE_MSG_FULFILL) return NULL;
    return &q->m[q->head % SP_QUEUE];
}

/* ---- a hostile member: it withholds its answer, delays it, or answers twice ---- */
static void hostile(void)
{
    gz_pay_invoice_t inv, b;
    uint8_t why = 0;
    uint32_t saves, h_out, t;
    /* (a) it withholds: the payment committed on both sides, no fulfil and no failure ever reaches the host */
    start(&inv, AMT);
    S.hold_fulfill_b = 1;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(held_fulfil() != NULL);
    h_out = sp_host_payment(&S, 1)->h_out;
    CHECK(state_of(1) == GZ_PAY_OUT_PENDING && sp_host_payment(&S, 1)->committed);
    /* the host's own commitment: the member at 0, the 600 in a payment output, not paid */
    CHECK(gz_che_member_balance(S.host.e[SP_B]) == 0 && S.host.e[SP_B]->p.own_state.n_htlcs == 1);
    /* through its expiry and long past it: the host signals no forced exit for it, pays nothing, loses nothing */
    for (t = S.tip + 1u; t <= h_out + 60u; t += 7u) {
        sp_set_tip(&S, t);
        CHECK(sp_sync(&S) == 0);
    }
    no_force();
    CHECK(state_of(1) == GZ_PAY_OUT_PENDING && gz_che_member_balance(S.host.e[SP_B]) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    /* the invoice again: nothing sent; the withheld amount counts in the cap */
    saves = S.host.n_saves;
    CHECK(sp_host_pay(&S, SP_B, 2, &inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID && S.out->n == 0);
    b = inv;
    b.hash[0] ^= 1;
    b.amount_msat = (CAP - AMT + 1u) * 1000u;
    CHECK(sp_host_pay(&S, SP_B, 3, &b, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(S.out->n == 0 && S.host.n_saves == saves);
    /* a host killed and started again meanwhile: the same */
    S.host.crash_at = S.host.acts;
    sp_tick(&S, &S.host);
    S.host.crashed = 1;
    S.host.crash_at = -1;
    S.hold_fulfill_b = 0;   /* its queue is lost with the connection; the member's log still holds its fulfil */
    CHECK(sp_restart(&S, &S.host));
    S.hold_fulfill_b = 1;   /* and it is withheld again */
    CHECK(sp_sync(&S) == 0);
    CHECK(state_of(1) == GZ_PAY_OUT_PENDING && gz_che_member_balance(S.host.e[SP_B]) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    no_force();
    /* (b) it delays: the answer comes after all that. Paid once, the amount of the invoice */
    S.hold_fulfill_b = 0;
    settle();
    CHECK(state_of(1) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == AMT);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    clean();
    no_force();
    sp_free(&S);

    /* (c) it answers twice: its fulfil twice; its fulfil, then a failure; a failure, then its fulfil. The
     * host's commitments never hold more than the amount, and its record never says failed for a payment
     * its commitments paid */
    {
        int kind;
        for (kind = 0; kind < 3; kind++) {
            gz_pay_wire_t *f, copy;
            sp_q_t *q;
            uint64_t hb;
            int r, failed_before = check_failures;
            start(&inv, AMT);
            S.hold_fulfill_b = 1;
            CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            f = held_fulfil();
            CHECK(f != NULL);
            if (!f) {
                sp_free(&S);
                continue;
            }
            copy = *f;
            q = &S.host.in[SP_B];
            if (kind == 1) copy.m.type = GZ_CHE_MSG_FAIL;
            if (kind == 2) {
                f->m.type = GZ_CHE_MSG_FAIL;   /* the failure first, the fulfil after it */
                f->fail_code = GZ_PAY_F_INCORRECT_OR_UNKNOWN;
            }
            /* the second answer right behind the first */
            {
                uint32_t i;
                for (i = q->tail; i > q->head + 1u; i--) q->m[i % SP_QUEUE] = q->m[(i - 1u) % SP_QUEUE];
                q->m[(q->head + 1u) % SP_QUEUE] = copy;
                q->tail++;
            }
            S.hold_fulfill_b = 0;
            r = sp_sync(&S);
            hb = gz_che_member_balance(S.host.e[SP_B]);
            CHECK(hb == 0 || hb == AMT);   /* never twice */
            CHECK(r != 0 || !S.host.e[SP_B]->p.failed || hb <= AMT);
            if (state_of(1) == GZ_PAY_OUT_FAILED) CHECK(hb == 0);
            if (state_of(1) == GZ_PAY_OUT_DONE) CHECK(hb == AMT);
            if (kind == 2) CHECK(hb == 0);   /* a failure first: the later fulfil buys nothing */
            /* the second answer is no update of this channel: it fails, with everything kept (13.3) */
            CHECK(r == (int)GZ_CHE_E_FAILED || r == 0);
            CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
            CHECK(S.v_hp5 == 0 && S.v_hp9 == 0);
            no_force();
            if (check_failures != failed_before) printf("  (answers twice, kind %d, sync %d, state %u)\n", kind, r, state_of(1));
            sp_free(&S);
        }
    }
    /* (d) a fulfil whose preimage is not the payment's: no update of this channel; nothing paid */
    {
        gz_pay_wire_t *f;
        int r;
        start(&inv, AMT);
        S.hold_fulfill_b = 1;
        CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        f = held_fulfil();
        CHECK(f != NULL);
        if (f) f->m.preimage[9] ^= 1;
        S.hold_fulfill_b = 0;
        r = sp_sync(&S);
        CHECK(r != 0);
        CHECK(gz_che_member_balance(S.host.e[SP_B]) == 0 && state_of(1) != GZ_PAY_OUT_DONE);
        CHECK(!sp_host_payment(&S, 1)->has_preimage);
        sp_free(&S);
    }
}

static int gate_no(void *c, uint64_t held, uint64_t new_)
{
    (void)c;
    (void)held;
    (void)new_;
    return 0;
}

/* ---- the locks that stand: the zero-balance gate on both sides, H22, the
 * member's refusal, a reconnection ---- */
static void locks(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    uint32_t saves;
    long acts;
    /* the host's own gate says no to the credit: refused by the channel engine, nothing saved */
    start(&inv, AMT);
    S.host.e[SP_B]->cfg.gate = gate_no;
    saves = S.host.n_saves;
    acts = S.host.acts;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_CHANNEL_REFUSED);
    untouched(saves, acts);
    sp_free(&S);
    /* the member's own gate says no (CN-17): the offer is a breach to it, as today: its channel fails with
     * everything kept, and nothing is paid */
    start(&inv, AMT);
    S.payee.e[0]->cfg.gate = gate_no;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == (int)GZ_CHE_E_FAILED);
    CHECK(S.payee.e[0]->p.failed && sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(gz_che_member_balance(S.payee.e[0]) == 0 && gz_che_member_balance(S.host.e[SP_B]) == 0);
    CHECK(state_of(1) != GZ_PAY_OUT_DONE);
    no_force();
    sp_free(&S);
    /* a member whose own cap is lower (L5) refuses the credit (update_refused), as it refuses any payment
     * above it today: the payment fails, nothing is paid, and it is not offered again. Kills hostpay-refused-once */
    start(&inv, AMT);
    S.payee.e[0]->cfg.balance_cap = AMT - 1u;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_REFUSED) == 1 && sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(state_of(1) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    CHECK(!S.host.e[SP_B]->p.failed && !S.payee.e[0]->p.failed);   /* a refusal never fails the channel (7.4) */
    CHECK(S.host.e[SP_B]->p.n_upd == 0);
    no_force();
    sp_free(&S);
    /* H22: a host restored from a backup and not proved current pays nothing. Kills hostpay-h22 */
    {
        gz_pay_persist_t *bp = calloc(1, sizeof *bp);
        gz_che_persist_t *bc[2];
        bc[0] = calloc(1, sizeof *bc[0]);
        bc[1] = calloc(1, sizeof *bc[1]);
        start(&inv, AMT);
        CHECK(bp && bc[0] && bc[1]);
        if (bp && bc[0] && bc[1]) {
            *bp = *S.host.jp;
            *bc[0] = *S.host.jc[0];
            *bc[1] = *S.host.jc[1];
            CHECK(sp_restore_backup(&S, &S.host, bp, bc, NULL, 0));
            CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
            saves = S.host.n_saves;
            S.out->n = 3;
            CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_E_STATE);
            CHECK(S.out->n == 0 && S.host.n_saves == saves && state_of(1) == 0);
        }
        free(bp);
        free(bc[0]);
        free(bc[1]);
        sp_free(&S);
    }
    /* a reconnection forgets the offer before any commitment: offered again once under the same record,
     * paid once; forgotten twice, failed and never a third add. Kills hostpay-readd-once */
    start(&inv, AMT);
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_reconnect(&S, &S.host, SP_B));
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2 && state_of(1) == GZ_PAY_OUT_DONE && sp_bal(&S.payee, 0) == AMT);
    CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
    clean();
    sp_free(&S);
    start(&inv, AMT);
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_reconnect(&S, &S.host, SP_B));
    CHECK(sp_tick(&S, &S.host) >= 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 0 || sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) <= 2);
    {
        /* the re-add is on its way: the link drops again before any commitment */
        sp_q_t *q = &S.payee.in[0];
        int guard;
        for (guard = 0; guard < 50 && sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) < 2; guard++) {
            if (S.host.in[SP_B].head != S.host.in[SP_B].tail) sp_deliver(&S, &S.host, SP_B);
            else if (q->head != q->tail && q->m[q->head % SP_QUEUE].m.type == GZ_CHE_MSG_REESTABLISH) sp_deliver(&S, &S.payee, 0);
            else sp_tick(&S, &S.host);
        }
    }
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);
    CHECK(sp_reconnect(&S, &S.host, SP_B));
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2 && state_of(1) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == 0);
    clean();
    no_force();
    sp_free(&S);
}

/* ---- random histories ---- */

static uint64_t rs;
static uint32_t rnd(uint32_t n)
{
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return (uint32_t)((rs >> 11) % n);
}

typedef struct {
    uint8_t issuer;          /* 0 the payer node (channel A), 1 the payee node (channel B) */
    uint8_t by_host;         /* the host pays it, else the other member through the host */
    uint8_t req;
    uint8_t asked;           /* the payer's call returned OK */
    uint64_t sat;
    uint8_t hash[32];
} rh_inv_t;

#define RH_OPS 11u

/* what the histories held, summed: a run in which nothing was paid or no node was killed proves nothing */
static uint32_t rh_host_paid, rh_member_paid, rh_unpaid, rh_restarts;

static int inv_paid(sp_node_t *nd, const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (nd->pay->p.inv[i].used && memcmp(nd->pay->p.inv[i].hash, hash, 32) == 0)
            return nd->pay->p.inv[i].state == GZ_PAY_INV_PAID;
    return 0;
}

/* One history: host payments to either member, payments between the members through the host, each node
 * killed at a random action and started again, links dropped, blocks arriving. At the end, to the satoshi:
 * each member holds what its paid invoices brought less what its own payments took; every payment is done
 * exactly when its invoice is paid; no member was ever above the cap; every record was saved before its
 * send. */
static void history(uint32_t seed)
{
    rh_inv_t v[RH_OPS];
    sp_node_t *mem[2], *all[3];
    uint32_t n = 0, op, i;
    uint64_t want[2] = {0, 0};
    int failed_before = check_failures;
    uint8_t why;
    rs = 0x9e3779b97f4a7c15ull * (seed + 1u) + 0x1234567ull;
    CHECK(sp_init(&S, ctx));
    mem[0] = &S.payer;
    mem[1] = &S.payee;
    all[0] = &S.payer;
    all[1] = &S.host;
    all[2] = &S.payee;
    for (op = 0; op < RH_OPS; op++) {
        rh_inv_t *x = &v[n];
        gz_pay_invoice_t inv;
        uint32_t who = rnd(2), kind = rnd(3);
        uint8_t rid[GZ_PAY_REQ_LEN];
        gz_pay_err_t r;
        memset(x, 0, sizeof *x);
        x->issuer = (uint8_t)who;
        x->by_host = kind != 0;
        x->req = (uint8_t)(op + 1u);
        x->sat = 1u + rnd(kind == 2 ? 6000u : 2500u);
        why = 0;
        if (rnd(4) == 0) sp_set_tip(&S, S.tip + rnd(3));
        if (mem[who]->crashed || sp_invoice_of(&S, mem[who], x->sat * 1000u, &inv, &why) != GZ_PAY_OK) {
            settle();
            continue;   /* above what it can receive, or killed at its record: no invoice */
        }
        if (mem[who]->crashed) {   /* killed before the invoice was returned: never shown */
            settle();
            continue;
        }
        memcpy(x->hash, inv.hash, 32);
        n++;
        if (rnd(3) == 0) {
            sp_node_t *nd = all[rnd(3)];
            nd->crash_at = nd->acts + (long)rnd(14);
        }
        if (rnd(8) == 0) CHECK(sp_reconnect(&S, &S.host, rnd(2)));
        memset(rid, x->req, sizeof rid);
        if (x->by_host) {
            r = S.host.crashed ? GZ_PAY_E_STATE : sp_host_pay(&S, who == 0 ? SP_A : SP_B, x->req, &inv, &why);
        } else {
            sp_node_t *from = mem[1u - who];
            r = from->crashed ? GZ_PAY_E_STATE : gz_pay_send(from->pay, 0, rid, &inv, 1000000, &why, S.out);
            if (r == GZ_PAY_OK) sp_run(&S, from);
        }
        x->asked = r == GZ_PAY_OK;
        if (rnd(3) == 0) {   /* a second one at once, before the first settles */
            op++;
            if (op < RH_OPS && n < RH_OPS) {
                rh_inv_t *y = &v[n];
                gz_pay_invoice_t inv2;
                memset(y, 0, sizeof *y);
                y->issuer = (uint8_t)who;
                y->by_host = 1;
                y->req = (uint8_t)(op + 1u);
                y->sat = 1u + rnd(1500u);
                if (!mem[who]->crashed && !S.host.crashed &&
                    sp_invoice_of(&S, mem[who], y->sat * 1000u, &inv2, &why) == GZ_PAY_OK && !mem[who]->crashed) {
                    memcpy(y->hash, inv2.hash, 32);
                    n++;
                    y->asked = !S.host.crashed && sp_host_pay(&S, who == 0 ? SP_A : SP_B, y->req, &inv2, &why) == GZ_PAY_OK;
                }
            }
        }
        settle();
        /* never above the cap, on either end of either channel */
        CHECK(gz_che_member_balance(S.host.e[SP_A]) <= CAP && gz_che_member_balance(S.host.e[SP_B]) <= CAP);
        CHECK(gz_che_member_balance(S.payer.e[0]) <= CAP && gz_che_member_balance(S.payee.e[0]) <= CAP);
        if (check_failures != failed_before) break;
    }
    /* the end: every node up, nothing armed, everything settled */
    S.payer.crash_at = S.host.crash_at = S.payee.crash_at = -1;
    settle();
    for (i = 0; i < n; i++) {
        const rh_inv_t *x = &v[i];
        uint8_t rid[GZ_PAY_REQ_LEN];
        const gz_pay_outp_t *o;
        int paid = inv_paid(mem[x->issuer], x->hash);
        memset(rid, x->req, sizeof rid);
        o = gz_pay_payment(x->by_host ? S.host.pay : mem[1u - x->issuer]->pay, rid);
        CHECK(!o || o->state != GZ_PAY_OUT_PENDING);
        CHECK((o && o->state == GZ_PAY_OUT_DONE) == paid);   /* done exactly when the member was paid */
        if (o && !x->asked) CHECK(memcmp(o->hash, x->hash, 32) == 0);
        if (paid) rh_host_paid += x->by_host, rh_member_paid += !x->by_host;
        else rh_unpaid++;
        if (paid) {
            want[x->issuer] += x->sat;
            if (!x->by_host) {
                CHECK(o && want[1u - x->issuer] >= o->amt_in);
                if (o) want[1u - x->issuer] -= o->amt_in;   /* with the host's fee */
            }
        }
    }
    CHECK(sp_bal(&S.payer, 0) == want[0]);
    CHECK(sp_bal(&S.payee, 0) == want[1]);
    rh_restarts += (uint32_t)(S.payer.restarts + S.host.restarts + S.payee.restarts);
    CHECK(S.host.e[SP_A]->p.n_upd == 0 && S.host.e[SP_B]->p.n_upd == 0);
    clean();
    no_force();
    if (check_failures != failed_before) printf("  (random history, seed %u)\n", seed);
    sp_free(&S);
}

static void random_runs(uint32_t from, uint32_t count)
{
    uint32_t s;
    for (s = from; s < from + count; s++) {
        int before = check_failures;
        history(s);
        if (check_failures != before) break;
    }
    printf("random histories %u..%u: %u paid by the host, %u by a member through it, %u not paid, %u restarts\n", from,
           from + count - 1u, rh_host_paid, rh_member_paid, rh_unpaid, rh_restarts);
    /* every kind of outcome was in the run */
    if (count >= 10u) CHECK(rh_host_paid >= count && rh_member_paid > 0 && rh_unpaid > 0 && rh_restarts >= count / 2u);
}

#endif

#if GZ_PAY_RULE_OFF == 5   /* GZ_PAY_RULE_REQUEST */
/* Rule 5 off: the same request, and the same invoice, send a second add.
 * The member's own rule (an invoice is paid once) fails it back. */
static void twice_off(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start(&inv, AMT);
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_host_pay(&S, SP_B, 2, &inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);                       /* the double send */
    CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_INCORRECT_OR_UNKNOWN) == 1);    /* the member's own rule */
    CHECK(sp_bal(&S.payee, 0) == AMT);
    sp_free(&S);
}
#endif

#if GZ_PAY_RULE_OFF == 33   /* GZ_PAY_RULE_HOST_CAP */
/* Rule 33 off: the host's payment engine no longer asks the cap. */
static void cap_off(void)
{
    gz_pay_invoice_t inv, big;
    uint8_t why = 0;
    uint32_t saves;
    long acts;
    /* the channel engine still asks L5 of every offer of the host (RULE-CH:L5_HOST_OFFER): refused there */
    start(&inv, CAP);
    big = inv;
    big.amount_msat = (CAP + 1u) * 1000u;
    saves = S.host.n_saves;
    acts = S.host.acts;
    CHECK(sp_host_pay(&S, SP_B, 1, &big, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_CHANNEL_REFUSED);
    untouched(saves, acts);
    /* and with the host's engine told a cap above it (a stand-in signer, MT-54): the offer goes out, and the
     * member refuses it as it refuses any payment above its cap today (update_refused): nothing is paid */
    S.host.e[SP_B]->cfg.balance_cap = UINT64_MAX;
    CHECK(sp_host_pay(&S, SP_B, 1, &big, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);                       /* what the rule prevents */
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_REFUSED) == 1);
    CHECK(sp_bal(&S.payee, 0) == 0 && state_of(1) == GZ_PAY_OUT_FAILED);
    CHECK(!S.host.e[SP_B]->p.failed && !S.payee.e[0]->p.failed);
    sp_free(&S);
    /* the host's floor (7.1): with the member's side raised by hand to all but 100 sat of the channel, the
     * channel engine refuses an offer of 600 that the host's side cannot fund, nothing saved */
    start(&inv, AMT);
    S.host.e[SP_B]->cfg.balance_cap = UINT64_MAX;
    S.host.e[SP_B]->p.member_base = 1000000u - 100u;
    saves = S.host.n_saves;
    acts = S.host.acts;
    CHECK(sp_host_pay(&S, SP_B, 1, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_CHANNEL_REFUSED);
    CHECK(S.out->n == 0 && S.host.n_saves == saves && S.host.acts == acts && state_of(1) == 0);
    sp_free(&S);
}
#endif

#if GZ_PAY_RULE_OFF == 34   /* GZ_PAY_RULE_HOST_OWN */
/* Rule 34 off: the host offers this member the other member's invoice. The
 * member knows no such invoice and fails it back: nothing is paid. */
static void own_off(void)
{
    gz_pay_invoice_t mine, theirs;
    uint8_t why = 0;
    start(&mine, AMT);
    CHECK(sp_invoice_of(&S, &S.payer, AMT * 1000u, &theirs, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_host_pay(&S, SP_B, 1, &theirs, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);   /* what the rule prevents */
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 1 && sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(state_of(1) == GZ_PAY_OUT_FAILED && sp_bal(&S.payee, 0) == 0 && sp_bal(&S.payer, 0) == 0);
    sp_free(&S);
}
#endif

#if GZ_PAY_RULE_OFF == 35   /* GZ_PAY_RULE_HOST_ONE */
/* Rule 35 off: the host offers the member a payer's payment of the hash it
 * is paying itself: two payments of one invoice on one channel. The member
 * signs no such pair (its signer refuses, as today): the channel fails. */
static void one_off(void)
{
    gz_pay_invoice_t first, a;
    uint8_t why = 0;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice_of(&S, &S.payer, 5000000u, &first, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_A, 1, &first, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_invoice(&S, 1000000u, &a, &why) == GZ_PAY_OK);
    CHECK(sp_host_pay(&S, SP_B, 2, &a, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 7, &a, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) != 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);   /* what the rule prevents */
    CHECK(S.payee.e[0]->p.failed);
    CHECK(gz_che_member_balance(S.payee.e[0]) <= 1000u && gz_che_member_balance(S.host.e[SP_B]) <= 1000u);
    sp_free(&S);
}
#endif

/* The parts of the default run, each a test entry of its own (core/payment/CMakeLists.txt reads this list). */
#if GZ_PAY_RULE_OFF == 0
static const char *const PARTS[] = {"zero", "kill-host", "kill-member", "cap", "twice", "expired", "other", "two", "beside", "hostile", "locks", "random"};
#endif

int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_PAY_RULE_OFF == 0
    {
        const char *only = argc > 1 ? argv[1] : NULL;
        uint32_t i, ran = 0;
        for (i = 0; i < sizeof PARTS / sizeof PARTS[0]; i++) {
            if (only && strcmp(only, PARTS[i]) != 0) continue;
            ran++;
            switch (i) {
            case 0: RUN_COUNTED(zero_to_600); break;
            case 1: kill_matrix(0); break;
            case 2: kill_matrix(1); break;
            case 3: RUN_COUNTED(cap); break;
            case 4: RUN_COUNTED(twice); break;
            case 5: RUN_COUNTED(expired); break;
            case 6: RUN_COUNTED(other_member); break;
            case 7: RUN_COUNTED(two_at_once); break;
            case 8: RUN_COUNTED(beside_forward); break;
            case 9: RUN_COUNTED(hostile); break;
            case 10: RUN_COUNTED(locks); break;
            default: random_runs(argc > 3 ? (uint32_t)atoi(argv[3]) : 1u, argc > 2 ? (uint32_t)atoi(argv[2]) : 10u); break;
            }
        }
        CHECK(ran > 0);   /* an argument that names no part runs nothing: a failure */
    }
#elif GZ_PAY_RULE_OFF == 5
    (void)argc;
    (void)argv;
    (void)settle;
    (void)clean;
    (void)no_force;
    (void)untouched;
    (void)state_of;
    twice_off();
#elif GZ_PAY_RULE_OFF == 33
    (void)argc;
    (void)argv;
    (void)settle;
    (void)clean;
    (void)no_force;
    cap_off();
#elif GZ_PAY_RULE_OFF == 34
    (void)argc;
    (void)argv;
    (void)settle;
    (void)clean;
    (void)no_force;
    (void)untouched;
    own_off();
#elif GZ_PAY_RULE_OFF == 35
    (void)argc;
    (void)argv;
    (void)settle;
    (void)clean;
    (void)no_force;
    (void)untouched;
    (void)start;
    (void)state_of;
    one_off();
#else
#error "no host-payment test for this rule"
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

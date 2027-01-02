/* SL2-C1, the payee (spec/payment.md PM-2, PM-3, PM-14, PM-16; SIM-PM-1,
 * SIM-PM-2, SIM-PM-9, SIM-PM-12) in the three-node simulator. Every case
 * asserts who ends with which satoshis. Each rule's case runs in the rule's
 * own off build too (gazpacho/payment_rules.h), where it asserts the loss.
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/channel_claim.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define AMT 50000u                                   /* sat */
#define FEE 51u                                      /* 1 sat + 0.1 % of 50,000 */

static void start(void) { CHECK(sp_init(&S, ctx)); }

/* The payer pays `inv` under request `req`; everything settles. */
static const gz_pay_outp_t *pay(uint8_t req, const gz_pay_invoice_t *inv)
{
    uint8_t why = 0;
    CHECK(sp_pay(&S, req, inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    return sp_payment(&S, req);
}

/* The payer forgets a payment, as a second wallet holding the same invoice
 * would (the payee's own rule is under test, not the payer's). */
static void forget_payment(uint8_t req)
{
    const gz_pay_outp_t *o = sp_payment(&S, req);
    if (o) memset((void *)o, 0, sizeof *o);
}

static void balances(uint64_t payer, uint64_t payee, uint64_t host_gain)
{
    uint64_t a = sp_bal(&S.payer, 0), b = sp_bal(&S.payee, 0);
    CHECK(a == payer);
    CHECK(b == payee);
    /* the host's gain: what the payer lost less what the payee got */
    CHECK(SP_FUND - a - b == host_gain);
}

/* ---- PM-2, PM-3: the invoice ---- */
static void invoice_issue(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    uint32_t i, found = 0;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    /* I-2 (PM-2, fix round 1): c = L8a + FINAL_SLACK = (n + 1)·A + (B − 1) +
     * M_host + A + A = 6·6 + 2 + 8 + 6 + 6 = 58 at d = 2; the member's M is
     * not in it (at signet's constants M = M_host + A, so 58 as before I-2) */
    CHECK(inv.c == 58 && gz_pay_invoice_c(SP_N, SP_A_, SP_B_, SP_MH) == 58);   /* Kills pay-i2-c. */
    CHECK(gz_pay_invoice_c(SP_N, SP_A_, SP_B_, SP_MH) == gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) + SP_A_);
    CHECK(inv.has_secret && inv.amount_msat == AMT * 1000u && inv.scid == 0xB2 && inv.cltv_expiry_delta == SP_FWD);
    CHECK(inv.fee_base_msat == 1000 && inv.fee_ppm == 1000);
    CHECK(memcmp(inv.payee_id, S.payee.cfg.ch[0].node_id, 33) == 0);
    CHECK(memcmp(inv.host_id, S.payee.cfg.ch[0].host_id, 33) == 0);
    /* the preimage hashes to the invoice's hash, and the record is on the
     * journal once returned */
    CHECK(S.returned);
    for (i = 0; i < GZ_PAY_MAX_INV; i++) {
        const gz_pay_inv_t *r = &S.payee.jp->inv[i];
        uint8_t h[32];
        if (!r->used) continue;
        gz_ch_sha256(r->preimage, 32, h);
        if (memcmp(h, inv.hash, 32) == 0 && memcmp(r->secret, inv.secret, 32) == 0 && r->c == 58) found++;
    }
    CHECK(found == 1);
    /* a second invoice: another preimage and secret */
    {
        gz_pay_invoice_t two;
        CHECK(sp_invoice(&S, AMT * 1000u, &two, &why) == GZ_PAY_OK);
        CHECK(memcmp(two.hash, inv.hash, 32) != 0 && memcmp(two.secret, inv.secret, 32) != 0);
    }
    /* refused: above what the channel can receive (L2: channel_sat 1,000,000) */
    CHECK(sp_invoice(&S, 1000001000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
    CHECK(sp_invoice(&S, 1000000000u, &inv, &why) == GZ_PAY_OK);
    /* L5 with no copy yet: 10,000 less the balance and every pending payment, the member's own too (it comes back
     * if it fails; signer-process.md A5). A balance of 1,000 with 3,000 on the way out leaves 6,000 */
    {
        gz_che_t *e = S.payee.e[0];
        gz_che_persist_t keep = e->p;
        gz_che_upd_t *u = &e->p.upd[e->p.n_upd++];
        e->env.copy_any = 0;
        e->p.member_base = 4000;
        memset(u, 0, sizeof *u);
        u->kind = GZ_CHE_ADD;
        u->from = GZ_CH_SIDE_MEMBER;
        u->amount = 3000;
        CHECK(sp_invoice(&S, 6001000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);   /* Kills sg-a5-l5-payee */
        CHECK(sp_invoice(&S, 6000000u, &inv, &why) == GZ_PAY_OK);
        e->env.copy_any = 1;
        /* L2a (terms.md 4.2a): under a host reserve of 2,337 the room ends that much lower, the member's own pending
         * payment counted there too: 1,000,000 - 2,337 - 3,000 - 1,000. One of the whole channel or more: none */
        {
            uint64_t can = 0, before = 0;
            gz_pay_amounts(S.payee.pay, 0, NULL, &before);
            e->cfg.host_reserve = 2337;
            gz_pay_amounts(S.payee.pay, 0, NULL, &can);
            CHECK(before == 996000 && can == 993663);                                /* Kills hostres-payee-room */
            CHECK(sp_invoice(&S, 993664000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);   /* Kills hostres-payee-invoice */
            CHECK(sp_invoice(&S, 993663000u, &inv, &why) == GZ_PAY_OK);
            {   /* rev450a L4: a payment of the host's that the member failed back still counts, as in the engine's
                 * own sum, until its removal leaves the log: 500 less room, with a reserve and without */
                const uint32_t n0 = e->p.n_upd;
                gz_che_upd_t *a = &e->p.upd[e->p.n_upd++], *f = &e->p.upd[e->p.n_upd++];
                memset(a, 0, sizeof *a);
                a->kind = GZ_CHE_ADD;
                a->from = GZ_CH_SIDE_HOST;
                a->id = 77;
                a->amount = 500;
                memset(f, 0, sizeof *f);
                f->kind = GZ_CHE_FAIL;
                f->from = GZ_CH_SIDE_MEMBER;
                f->id = 77;
                gz_pay_amounts(S.payee.pay, 0, NULL, &can);
                CHECK(can == 993163);                                                /* Kills hostres-payee-failed-back */
                CHECK(sp_invoice(&S, 993164000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
                e->cfg.host_reserve = 0;
                gz_pay_amounts(S.payee.pay, 0, NULL, &can);
                CHECK(can == 995500);
                f->kind = GZ_CHE_FULFILL;                                            /* fulfilled: in the balance instead */
                gz_pay_amounts(S.payee.pay, 0, NULL, &can);
                CHECK(can == 995500);
                e->p.n_upd = n0;
                gz_pay_amounts(S.payee.pay, 0, NULL, &can);
                CHECK(can == 996000);
                e->cfg.host_reserve = 2337;
            }
            e->cfg.host_reserve = 1000000;
            gz_pay_amounts(S.payee.pay, 0, NULL, &can);
            CHECK(can == 0);
            e->cfg.host_reserve = UINT64_MAX;
            CHECK(sp_invoice(&S, 1000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ABOVE_RECEIVABLE);
            e->cfg.host_reserve = 0;
        }
        e->p = keep;
    }
    /* refused: whole satoshis only; none without an amount */
    CHECK(sp_invoice(&S, 1500u, &inv, &why) == GZ_PAY_E_ARG);
    CHECK(sp_invoice(&S, 0, &inv, &why) == GZ_PAY_E_ARG);
    /* SIM-PM-12: a path transaction with nSequence above 1: no invoice */
    S.payee.pay->cfg.ch[0].path_seq1 = 0;
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_PATH_DELAY);
    S.payee.pay->cfg.ch[0].path_seq1 = 1;
    /* L1: not a design-2 factory past the gate */
    S.payee.pay->cfg.ch[0].design2 = 0;
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_NO_CHANNEL);
    S.payee.pay->cfg.ch[0].design2 = 1;
    sp_free(&S);
}

/* ---- P1 (rule 1): the invoice on record before it is returned; a crash
 * at the save leaves nothing shown. Off: shown, then lost, unpayable ---- */
static void invoice_saved_first(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    uint32_t i, kept = 0;
    start();
    S.payee.crash_at = S.payee.acts + (GZ_PAY_RULE(GZ_PAY_RULE_P1) ? 0 : 1);   /* at the invoice's save */
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(S.payee.crashed);
    CHECK(sp_restart(&S, &S.payee));
    CHECK(sp_sync(&S) == 0);
    for (i = 0; i < GZ_PAY_MAX_INV; i++) kept += S.payee.jp->inv[i].used;
    CHECK(kept == 0);
    /* whatever was shown, the payer pays it */
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
    balances(SP_FUND, 0, 0);
    if (GZ_PAY_RULE(GZ_PAY_RULE_P1)) {
        CHECK(!S.returned);   /* never shown: nobody could pay it */
    } else {
        CHECK(S.returned);    /* the loss: an invoice shown that can never be paid */
    }
    sp_free(&S);
}

/* ---- SIM-PM-1 (rule 2): an invoice paid once; a second payment of the
 * same invoice fails. Off: paid twice ---- */
static void paid_once(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    uint32_t i;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && o->has_preimage && o->amt_in == AMT + FEE);
    {
        uint8_t h[32];
        gz_ch_sha256(o->preimage, 32, h);
        CHECK(memcmp(h, inv.hash, 32) == 0);   /* the proof of payment */
    }
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (S.payee.jp->inv[i].used && memcmp(S.payee.jp->inv[i].hash, inv.hash, 32) == 0)
            CHECK(S.payee.jp->inv[i].state == GZ_PAY_INV_PAID);
    CHECK(S.v_p2 == 0 && S.v_p3 == 0 && S.v_early == 0 && S.v_p4 == 0 && S.v_p5 == 0 && S.v_up == 0);
    /* the same invoice again, from a wallet that has no record of the first */
    forget_payment(1);
    o = pay(2, &inv);
    if (GZ_PAY_RULE(GZ_PAY_RULE_ONCE)) {
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN &&
              o->why == GZ_PAY_WHY_FAILED);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
        CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_INCORRECT_OR_UNKNOWN) == 1);
    } else {
        CHECK(o && o->state == GZ_PAY_OUT_DONE);   /* the loss: one invoice paid twice */
        balances(SP_FUND - 2 * (AMT + FEE), 2 * AMT, 2 * FEE);
    }
    sp_free(&S);
}

/* ---- SIM-PM-2: two payments of one invoice pending at once: one done,
 * the other failed ---- */
static void two_pending(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *a, *b;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    /* a second wallet's payment of the same invoice, sent before the first settles */
    {
        gz_pay_outp_t keep = *sp_payment(&S, 1);
        forget_payment(1);
        CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
        {
            uint32_t i;
            for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
                if (!S.payer.pay->p.outp[i].used) {
                    S.payer.pay->p.outp[i] = keep;
                    break;
                }
        }
    }
    CHECK(sp_sync(&S) == 0);
    a = sp_payment(&S, 1);
    b = sp_payment(&S, 2);
    CHECK(a && b);
    if (a && b) {
        CHECK((a->state == GZ_PAY_OUT_DONE) + (b->state == GZ_PAY_OUT_DONE) == 1);
        CHECK((a->state == GZ_PAY_OUT_FAILED) + (b->state == GZ_PAY_OUT_FAILED) == 1);
    }
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
}

/* ---- SIM-PM-2 (rule 4): paid short. Off: the payee takes less than its
 * invoice ---- */
static void paid_short(void)
{
    gz_pay_invoice_t inv, shortp;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    shortp = inv;
    shortp.amount_msat = (AMT - 1000u) * 1000u;   /* the payer's copy says 49,000 */
    o = pay(1, &shortp);
    if (GZ_PAY_RULE(GZ_PAY_RULE_FINAL_AMT)) {
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
        balances(SP_FUND, 0, 0);
    } else {
        CHECK(o && o->state == GZ_PAY_OUT_DONE);   /* the loss: 1,000 sat short, and the invoice spent */
        balances(SP_FUND - (AMT - 1000u) - 50u, AMT - 1000u, 50u);
    }
    sp_free(&S);
}

/* ---- SIM-PM-2 (rule 3): a wrong payment_secret. Off: accepted ---- */
static void wrong_secret(void)
{
    gz_pay_invoice_t inv, bad;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    bad = inv;
    bad.secret[7] ^= 0x10;
    o = pay(1, &bad);
    if (GZ_PAY_RULE(GZ_PAY_RULE_SECRET)) {
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
        balances(SP_FUND, 0, 0);
    } else {
        /* the loss: a payer without the secret (a prober, BOLT 11's reason
         * for it) spends the invoice */
        CHECK(o && o->state == GZ_PAY_OUT_DONE);
        balances(SP_FUND - AMT - FEE, AMT, FEE);
    }
    sp_free(&S);
}

/* ---- SIM-PM-2: above twice the amount; L8 one block short at the
 * payee's check, and exactly at it ---- */
static void above_twice(void)
{
    gz_pay_invoice_t inv, big;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    big = inv;
    big.amount_msat = (2u * AMT + 1u) * 1000u;
    o = pay(1, &big);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
    balances(SP_FUND, 0, 0);
    /* exactly twice: accepted (PM-D7) */
    big.amount_msat = 2u * AMT * 1000u;
    o = pay(2, &big);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - 2u * AMT - 101u, 2u * AMT, 101u);
    sp_free(&S);
}

/* I-2 (CLAIM-SAFETY 9.6, 9.7; fix round 1): L8a, the floor (n + 1)·A +
 * (B − 1) + M_host + A = 52 at d = 2, is what the final hop asks, and the
 * host's least outgoing expiry (PM-10 step 7) too. The payee here has the
 * real factory's M = 152, so its own route (L8b) needs 190, which gates no
 * payment: at the floor, 138 blocks short of it, the payment is taken and
 * paid to the satoshi (failed back before I-2, when the final hop asked
 * L8b); one block short it is failed back and nothing moves. */
static void l8_boundary(int short_by_one)
{
    gz_pay_invoice_t inv, tight;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start();
    S.payee.pay->cfg.ch[0].M = 152u;
    S.payee.e[0]->cfg.min_expiry_delta = gz_pay_final_delta(SP_N, SP_A_, SP_B_, 152u);
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(inv.c == 58u);   /* the member's M is not in c */
    CHECK(gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) == 52u && gz_pay_final_delta(SP_N, SP_A_, SP_B_, 152u) == 190u);
    tight = inv;
    /* h_out = tip + c + PAY_PAD = 100 + 52 = 152: exactly L8a at tip 100,
     * 138 blocks short of the own route (290) */
    tight.c = gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH) - GZ_PAY_PAD;
    CHECK(sp_pay(&S, 1, &tight, 1000000, &why) == GZ_PAY_OK);
    /* the payee's view one block on when it checks */
    if (short_by_one) {
        gz_pay_set_env(S.payee.pay, S.tip + 1u, S.now);
        {
            gz_che_env_t env = S.payee.e[0]->env;
            env.tip = S.tip + 1u;
            gz_che_set_env(S.payee.e[0], &env);
        }
    }
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    if (short_by_one) {
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
        balances(SP_FUND, 0, 0);
    } else {
        CHECK(o && o->state == GZ_PAY_OUT_DONE && o->h_out == 152u);   /* Kills pay-i2-floor. */
        balances(SP_FUND - AMT - FEE, AMT, FEE);
    }
    sp_free(&S);
}

/* ---- SIM-PM-12: a path delay after the invoice: failed back, nothing
 * released ---- */
static void path_delay_fails_back(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    S.payee.pay->cfg.ch[0].path_seq1 = 0;
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(SP_FUND, 0, 0);
    sp_free(&S);
}

/* ---- P5: the release record (S4) is saved immediately before every
 * update_fulfill_htlc the payee sends; and the payee killed after P5,
 * before the fulfil (SIM-PM-9): retransmitted, credited once ---- */
static void release_first(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    uint32_t i, fulfils = 0;
    long at = -1;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    for (i = 0; i < S.payee.n_log; i++) {
        const sp_log_t *l = &S.payee.log[i];
        if (l->kind != GZ_PAY_ACT_SEND || l->type != GZ_CHE_MSG_FULFILL) continue;
        fulfils++;
        CHECK(i > 0 && S.payee.log[i - 1].kind == GZ_PAY_ACT_SAVE &&
              (S.payee.log[i - 1].records & GZ_CHE_REC_S4) && (S.payee.log[i - 1].records & GZ_PAY_REC_PAYMENT_IN));
        CHECK(S.payee.log[i - 1].records & GZ_CHE_REC_J1);   /* J-1: its claim ladder in the same batch */
        if (at < 0) at = (long)i;   /* the action index of the first fulfil */
    }
    CHECK(fulfils == 1);
    sp_free(&S);
    /* again, the payee killed between its release record and the fulfil */
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    S.payee.crash_at = at;   /* the same run is deterministic: the fulfil's action */
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payee.crashed);
    CHECK(sp_restart(&S, &S.payee));
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    CHECK(S.v_p5 == 0);
    sp_free(&S);
}

/* ---- J-1 (journal.md 9.2a): two payments to the payee on one channel,
 * committed together: each released with its own claim ladder, never two
 * ladders on the channel in one call (the second waits for the next) ---- */
static void j1_two_at_once(void)
{
    gz_pay_invoice_t inv1, inv2;
    uint8_t why = 0;
    const gz_pay_outp_t *a, *b;
    uint32_t i, fulfils = 0, laddered = 0;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv1, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, AMT * 1000u, &inv2, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 1, &inv1, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 2, &inv2, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    a = sp_payment(&S, 1);
    b = sp_payment(&S, 2);
    CHECK(a && b && a->state == GZ_PAY_OUT_DONE && b->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - 2 * (AMT + FEE), 2 * AMT, 2 * FEE);
    for (i = 0; i < S.payee.n_log; i++) {
        const sp_log_t *l = &S.payee.log[i];
        if (l->kind == GZ_PAY_ACT_SAVE && (l->records & GZ_CHE_REC_J1)) {
            laddered++;
            CHECK(l->records & GZ_CHE_REC_S4);
        }
        if (l->kind != GZ_PAY_ACT_SEND || l->type != GZ_CHE_MSG_FULFILL) continue;
        fulfils++;
        CHECK(i > 0 && S.payee.log[i - 1].kind == GZ_PAY_ACT_SAVE && (S.payee.log[i - 1].records & GZ_CHE_REC_J1));
    }
    CHECK(fulfils == 2 && laddered == 2);
    CHECK(S.j1_twice == 0);   /* Kills j1-one-a-call */
    sp_free(&S);
}

/* ---- PM-14 step 3: an invoice expired at the payee's clock when the
 * payment arrives (the payer's clock behind): failed back ---- */
static void expired_at_payee(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    gz_pay_set_env(S.payee.pay, S.tip, inv.expires_at);
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
    balances(SP_FUND, 0, 0);
    sp_free(&S);
    /* one second before: paid */
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    gz_pay_set_env(S.payee.pay, S.tip, inv.expires_at - 1u);
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
}

/* Run the payment until the host's update_add_htlc waits for the payee;
 * the message itself. */
static gz_pay_wire_t *until_payee_add(void)
{
    int guard;
    for (guard = 0; guard < 200 && S.payee.in[0].head == S.payee.in[0].tail; guard++) {
        int moved = 0;
        if (S.host.in[SP_A].head != S.host.in[SP_A].tail) moved = sp_deliver(&S, &S.host, SP_A) >= 0;
        if (S.payer.in[0].head != S.payer.in[0].tail) moved = sp_deliver(&S, &S.payer, 0) >= 0 || moved;
        if (!moved && gz_pay_commit(S.payer.pay, 0, S.out) == GZ_PAY_OK) sp_run(&S, &S.payer);
        else if (!moved && gz_pay_commit(S.host.pay, SP_A, S.out) == GZ_PAY_OK) sp_run(&S, &S.host);
    }
    if (S.payee.in[0].head == S.payee.in[0].tail) return NULL;
    return &S.payee.in[0].m[S.payee.in[0].head % SP_QUEUE];
}

/* ---- PM-14 steps 2, 5, 6: a final payload that disagrees with its
 * payment (the payer lying in it, the onion altered on the way). The
 * onion is not in the commitment, so the channel holds; each is failed
 * back with its code, nothing released ---- */
enum { T_CLTV, T_AMOUNT, T_NOT_FINAL, T_TOTAL, T_TAG };

static void bad_payload(int how, uint16_t code)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    gz_pay_wire_t *w;
    gz_pay_hop_t hop;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    w = until_payee_add();
    CHECK(w && w->m.type == GZ_CHE_MSG_ADD && w->has_onion);
    if (w) {
        const uint8_t *pl = w->onion + 34;
        memset(&hop, 0, sizeof hop);
        hop.amt_msat = sp_get64(pl);
        hop.cltv = (uint32_t)sp_get64(pl + 8);
        hop.scid = sp_get64(pl + 16);
        hop.final = pl[24];
        hop.has_secret = pl[25];
        memcpy(hop.secret, pl + 26, 32);
        hop.total_msat = sp_get64(pl + 58);
        CHECK(hop.final && hop.cltv == w->m.cltv && hop.amt_msat == w->m.amount * 1000u);
        if (how == T_CLTV) hop.cltv = w->m.cltv + 1u;
        if (how == T_AMOUNT) hop.amt_msat = hop.total_msat = (AMT + 1u) * 1000u;
        if (how == T_NOT_FINAL) hop.final = 0;
        if (how == T_TOTAL) hop.total_msat = 2u * AMT * 1000u;
        if (how == T_TAG) {
            w->onion[34 + 9] ^= 1;   /* the payload altered, the tag not */
        } else {
            sp_layer(w->onion, S.payee.cfg.ch[0].node_id, &hop, w->m.hash);
        }
    }
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == code);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(SP_FUND, 0, 0);
    sp_free(&S);
}

/* ---- an incoming payment with no record (the table full when it came):
 * failed back once committed, never kept ---- */
static void no_record(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    uint32_t i;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    /* the host's add reaches the payee; its record is dropped as if the
     * table had been full */
    while (S.payee.in[0].head == S.payee.in[0].tail) {
        int moved = 0;
        if (S.host.in[SP_A].head != S.host.in[SP_A].tail) moved = sp_deliver(&S, &S.host, SP_A) >= 0;
        if (S.payer.in[0].head != S.payer.in[0].tail) moved = sp_deliver(&S, &S.payer, 0) >= 0 || moved;
        if (!moved && gz_pay_commit(S.payer.pay, 0, S.out) == GZ_PAY_OK) sp_run(&S, &S.payer);
        else if (!moved && gz_pay_commit(S.host.pay, SP_A, S.out) == GZ_PAY_OK) sp_run(&S, &S.host);
    }
    CHECK(sp_deliver(&S, &S.payee, 0) == GZ_PAY_OK);
    for (i = 0; i < GZ_PAY_MAX_IN; i++) memset(&S.payee.pay->p.in[i], 0, sizeof S.payee.pay->p.in[i]);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(SP_FUND, 0, 0);
    sp_free(&S);
}

/* ---- CN-18 (revcnb M-1): the payee holding AMT; a second payment of AMT is irrevocably committed, and at its
 * release the gate fails with the balance held. The payee's channel freezes; the payment is neither failed back nor
 * fulfilled off chain: its secret is kept (S4, the invoice with it) and the payee's claim list holds it, so the
 * payee ends with 2·AMT on chain. ---- */
static uint64_t gf_above;
static int gate_fails_above(void *c, uint64_t owed_held, uint64_t owed_new)
{
    (void)c;
    (void)owed_new;
    return owed_held > gf_above ? GZ_CHE_GATE_FAILED : 1;   /* fails once the second payment is held */
}

/* Runs to sp_sync's end, a frozen member's refusals (E_FROZEN: the host's new signature not taken) included. */
static int sync_frozen(void)
{
    int r = 0, k;
    for (k = 0; k < 16; k++)
        if ((r = sp_sync(&S)) != GZ_CHE_E_FROZEN) break;
    return r;
}

/* at_start 0: the gate fails at the release itself; 1: the release waited (L9) and the payee's next start finds the
 * gate failed with the balance held (cfg.gate_failed), so the payment layer's frozen step keeps it */
static void frozen_keeps(int at_start)
{
    gz_pay_invoice_t inv, inv2;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    gz_chcl_due_t d[4];
    const gz_ch_state_t *st;
    uint32_t i, fulfils = 0, kept = 0, sv = 0;
    int due = 0;
    const uint8_t *pre2 = NULL;
    start();
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    o = pay(1, &inv);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    gf_above = AMT;
    if (!at_start) {
        S.payee.e[0]->cfg.gate = gate_fails_above;
        S.payee.ccfg[0].gate = gate_fails_above;
    }
    CHECK(sp_invoice(&S, AMT * 1000u, &inv2, &why) == GZ_PAY_OK);
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (S.payee.jp->inv[i].used && memcmp(S.payee.jp->inv[i].hash, inv2.hash, 32) == 0) pre2 = S.payee.jp->inv[i].preimage;
    CHECK(pre2 != NULL);
    if (at_start) {
        /* the release held for the copy's acknowledgement (L9): payment 2 irrevocably committed, nothing released */
        gz_che_env_t env = S.payee.e[0]->env;
        env.copy_through = 0;
        gz_che_set_env(S.payee.e[0], &env);
        CHECK(sp_pay(&S, 2, &inv2, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(gz_che_irrevocable(S.payee.e[0], GZ_CH_SIDE_HOST, 1) && gz_chcl_released(S.payee.e[0], 0, d, 4, &due) == 0);
        /* the payee stops; its start finds the gate failed with the balance held */
        S.payee.ccfg[0].gate_failed = 1;
        S.payee.ccfg[0].gate_passed = 0;
        CHECK(sp_restart(&S, &S.payee));
        CHECK(gz_che_frozen(S.payee.e[0]));
        sv = S.payee.n_log;
        CHECK(sync_frozen() == 0);
        o = sp_payment(&S, 2);
    } else {
        sv = S.payee.n_log;
        o = pay(2, &inv2);
    }
    CHECK(gz_che_frozen(S.payee.e[0]) && S.payee.e[0]->cfg.gate_passed == 0);
    /* the payer's payment neither done nor failed: the host holds it, never told the secret */
    CHECK(o && o->state == GZ_PAY_OUT_PENDING && !o->has_preimage);
    for (i = sv; i < S.payee.n_log; i++) {
        const sp_log_t *l = &S.payee.log[i];
        if (l->kind == GZ_PAY_ACT_SEND && (l->type == GZ_CHE_MSG_FULFILL || l->type == GZ_CHE_MSG_FAIL)) fulfils++;
        if (l->kind == GZ_PAY_ACT_SAVE && (l->records & GZ_CHE_REC_S4) && (l->records & GZ_PAY_REC_PAYMENT_IN)) {
            kept++;
        }
    }
    CHECK(fulfils == 0 && kept == 1);   /* no fulfil, no fail; one release record with the invoice */
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (S.payee.jp->inv[i].used && memcmp(S.payee.jp->inv[i].hash, inv2.hash, 32) == 0)
            CHECK(S.payee.jp->inv[i].state == GZ_PAY_INV_HELD);
    /* the payee's latest commitment: AMT its own, AMT the payment; the claim list holds the payment, its secret */
    st = &S.payee.e[0]->p.own_state;
    CHECK(st->member_balance == AMT && st->n_htlcs == 1 && st->htlcs[0].amount == AMT && st->htlcs[0].offered_by_host);
    CHECK(gz_chcl_released(S.payee.e[0], 0, d, 4, &due) == 1 && d[0].amount == AMT && memcmp(d[0].preimage, pre2, 32) == 0);
    CHECK(d[0].go_on_chain_by < d[0].cltv_expiry);
    /* more steps change nothing: no fail back later either */
    CHECK(sync_frozen() == 0);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 0);
    CHECK(gz_chcl_released(S.payee.e[0], 0, d, 4, &due) == 1);
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    invoice_saved_first();
    paid_once();
    paid_short();
    wrong_secret();
#if GZ_PAY_RULE_OFF == 0
    frozen_keeps(0);
    frozen_keeps(1);
    invoice_issue();
    two_pending();
    above_twice();
    l8_boundary(1);
    l8_boundary(0);
    path_delay_fails_back();
    release_first();
    j1_two_at_once();
    no_record();
    expired_at_payee();
    bad_payload(T_CLTV, GZ_PAY_F_FINAL_INCORRECT_CLTV);
    bad_payload(T_AMOUNT, GZ_PAY_F_FINAL_INCORRECT_AMOUNT);
    bad_payload(T_NOT_FINAL, GZ_PAY_F_INVALID_ONION_PAYLOAD);
    bad_payload(T_TOTAL, GZ_PAY_F_INCORRECT_OR_UNKNOWN);
    bad_payload(T_TAG, GZ_PAY_F_INVALID_ONION_HMAC);
#else
    (void)frozen_keeps;
    (void)bad_payload;
    (void)expired_at_payee;
    (void)no_record;
    /* the rule-off builds run the rules' cases only */
    (void)invoice_issue;
    (void)two_pending;
    (void)above_twice;
    (void)l8_boundary;
    (void)path_delay_fails_back;
    (void)release_first;
    (void)j1_two_at_once;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

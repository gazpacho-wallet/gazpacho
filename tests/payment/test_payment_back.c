/* SL2-C3b, the host forwarding back (spec/payment.md PM-11 steps 3 to 5,
 * PM-13; SIM-PM-7, SIM-PM-8, SIM-PM-10 for the payment's own cells) in the
 * three-node simulator: the learned preimage on record on receipt of
 * update_fulfill_htlc (S2-D4, PM-D11), the fulfil upstream, the failure
 * carried back once the outgoing payment is removed, and every node killed
 * at each of its actions. Rule 8's off build shows the host's loss. Built on
 * tentative owner decisions (2026-12-07). */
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

/* who ends with what: the payer's and the payee's balances, the host's
 * gain (negative: a loss) */
static void balances(uint64_t payer, uint64_t payee, int64_t host_gain)
{
    uint64_t a = sp_bal(&S.payer, 0), b = sp_bal(&S.payee, 0);
    CHECK(a == payer);
    CHECK(b == payee);
    CHECK((int64_t)(SP_FUND - a) - (int64_t)b == host_gain);
}

static void start_with_invoice(gz_pay_invoice_t *inv)
{
    uint8_t why = 0;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
}

/* The index, among `nd`'s actions, of the first logged action matching. */
static long find_act(const sp_node_t *nd, long from, uint8_t kind, uint32_t ch, uint32_t records, uint8_t type)
{
    uint32_t i;
    for (i = (uint32_t)from; i < nd->n_log; i++) {
        const sp_log_t *l = &nd->log[i];
        if (l->kind != kind || l->ch != ch) continue;
        if (kind == GZ_PAY_ACT_SAVE && (l->records & records)) return (long)i;
        if (kind == GZ_PAY_ACT_SEND && l->type == type) return (long)i;
    }
    return -1;
}

/* A clean run of one payment; the index of the host's action matching. */
static long clean_index(const gz_pay_invoice_t *bad, uint8_t kind, uint32_t ch, uint32_t records, uint8_t type)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    long from, at;
    start_with_invoice(&inv);
    from = S.host.acts;
    CHECK(sp_pay(&S, 1, bad ? bad : &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    at = find_act(&S.host, from, kind, ch, records, type);
    sp_free(&S);
    CHECK(at >= 0);
    return at;
}

/* ---- SIM-PM-7: the host killed after receiving the payee's fulfil,
 * before P4; and after P4. Rule 8 off: P4 placed after the S2 mirror on
 * ch_out; killed between: the payee does not resend, the payer is refunded,
 * and the host has paid the payee ---- */
static void p4_kills(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    long at = clean_index(NULL, GZ_PAY_ACT_SAVE, SP_B, GZ_PAY_REC_PREIMAGE, 0);
    int after;
    for (after = 0; after < 2; after++) {
        start_with_invoice(&inv);
        S.host.crash_at = at + after;   /* at P4's save, or just after it */
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(S.host.crashed);
        if (!after) CHECK(!sp_has_pre_out(S.host.jp, SP_B, 0));   /* nothing on record */
        else CHECK(sp_has_pre_out(S.host.jp, SP_B, 0) || !GZ_PAY_RULE(GZ_PAY_RULE_P4));
        CHECK(sp_restart(&S, &S.host));
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 1);
        if (GZ_PAY_RULE(GZ_PAY_RULE_P4) || after) {
            /* (off, killed once the late record is saved: nothing lost) */
            CHECK(o && o->state == GZ_PAY_OUT_DONE);
            balances(SP_FUND - AMT - FEE, AMT, FEE);
            if (!after) CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 2);   /* resent at reestablish */
            CHECK(S.v_up == 0);
            CHECK(S.v_p4 == 0 || !GZ_PAY_RULE(GZ_PAY_RULE_P4));
        } else {
            /* the loss, to the satoshi: the host paid the payee and was
             * refunded nothing */
            CHECK(o && o->state == GZ_PAY_OUT_FAILED);
            balances(SP_FUND, AMT, -(int64_t)AMT);
            CHECK(S.v_p4 > 0);
            CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);   /* never resent */
        }
        sp_free(&S);
    }
}

/* ---- PM-11 step 5, SIM-PM-8: a payment the payee fails back; the
 * failure carried upstream with the payee's code once the outgoing payment
 * is removed; the host killed just before failing back: failed back at
 * once on restart with the stored failure, never re-added ---- */
static void fail_back(void)
{
    gz_pay_invoice_t inv, bad;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    long at;
    int kill;
    memset(&bad, 0, sizeof bad);
    for (kill = 0; kill < 2; kill++) {
        start_with_invoice(&inv);
        bad = inv;
        bad.secret[0] ^= 1;   /* the payee fails it back (PM-14 step 4) */
        sp_free(&S);
        at = clean_index(&bad, GZ_PAY_ACT_SEND, SP_A, 0, GZ_CHE_MSG_FAIL);
        start_with_invoice(&inv);
        CHECK(memcmp(inv.hash, bad.hash, 32) == 0);   /* the same run, the same invoice */
        if (kill) S.host.crash_at = at;
        CHECK(sp_pay(&S, 1, &bad, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        if (kill) {
            CHECK(S.host.crashed);
            CHECK(sp_restart(&S, &S.host));
            CHECK(sp_sync(&S) == 0);
        }
        o = sp_payment(&S, 1);
        CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
        balances(SP_FUND, 0, 0);
        CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);   /* never re-added */
        CHECK(sp_distinct(&S.host, SP_A, GZ_CHE_MSG_FAIL) == 1);
        CHECK(S.v_failup == 0);
        sp_free(&S);
    }
}

/* sp_sync without signing on ch_out (host's SP_B, payee's 0): an add sent
 * there stays uncommitted, for a reconnection to forget */
static void sync_unsigned_b(void)
{
    sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
    int guard, n, moved;
    uint32_t k;
    for (guard = 0; guard < 4000; guard++) {
        moved = 0;
        for (n = 0; n < 3; n++)
            for (k = 0; k < nodes[n]->n_ch; k++)
                if (nodes[n]->in[k].head != nodes[n]->in[k].tail) {
                    CHECK(sp_deliver(&S, nodes[n], k) <= 0);
                    moved = 1;
                }
        if (moved) continue;
        for (n = 0; n < 3; n++)
            for (k = 0; k < nodes[n]->n_ch; k++) {
                gz_che_t *e = nodes[n]->e[k];
                if ((nodes[n] == &S.host && k == SP_B) || nodes[n] == &S.payee) continue;
                if (!gz_che_pending(e) || e->p.waiting_revoke || !e->p.have_vnonce || e->p.reest) continue;
                if (gz_pay_commit(nodes[n]->pay, k, S.out) == GZ_PAY_OK) {
                    sp_run(&S, nodes[n]);
                    moved = 1;
                }
            }
        if (!moved) return;
    }
    CHECK(0);
}

/* ---- PM-11: a forwarded payment forgotten on ch_out by a reconnection is
 * re-added once; forgotten again, it is failed back and the payer keeps
 * every satoshi ---- */
static void readd_once(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    sync_unsigned_b();
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 1);
    CHECK(sp_reconnect(&S, &S.host, SP_B));   /* forgotten: in no commitment */
    sync_unsigned_b();
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);   /* re-added once */
    CHECK(sp_reconnect(&S, &S.host, SP_B));   /* forgotten again */
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);   /* not a third time */
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
    CHECK(sp_fails_with(&S.host, SP_A, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 1);
    balances(SP_FUND, 0, 0);
    CHECK(S.v_p3 == 0 && S.v_early == 0 && S.v_failup == 0);
    sp_free(&S);
}

/* ---- SIM-PM-10: each node killed at each of its actions during a
 * payment, for a payment that succeeds and one the payee fails: on restart
 * nothing is lost, nothing paid twice, every record before its send. The
 * host never removes a payment on ch_out, and never fails one back while
 * its outgoing payment is in ch_out's log ---- */
static void kill_matrix(int only, int failing)
{
    gz_pay_invoice_t inv, use;
    uint8_t why = 0;
    int which;
    for (which = 0; which < 3; which++) {
        if (only >= 0 && which != only) continue;
        long k, n_acts;
        sp_node_t *nd;
        start_with_invoice(&inv);
        use = inv;
        if (failing) use.secret[3] ^= 1;
        nd = which == 0 ? &S.payer : which == 1 ? &S.host : &S.payee;
        {
            long before = nd->acts;
            CHECK(sp_pay(&S, 1, &use, 1000000, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            n_acts = nd->acts - before;
        }
        sp_free(&S);
        for (k = 0; k < n_acts; k++) {
            int failed_before = check_failures;
            const gz_pay_outp_t *o;
            start_with_invoice(&inv);
            use = inv;
            if (failing) use.secret[3] ^= 1;
            nd = which == 0 ? &S.payer : which == 1 ? &S.host : &S.payee;
            nd->crash_at = nd->acts + k;
            CHECK(sp_pay(&S, 1, &use, 1000000, &why) == GZ_PAY_OK);
            if (!nd->crashed) CHECK(sp_sync(&S) == 0);
            CHECK(nd->crashed);
            CHECK(sp_restart(&S, nd));
            CHECK(sp_sync(&S) == 0);
            /* the person repeats the request after an error */
            CHECK(sp_pay(&S, 1, &use, 1000000, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            o = sp_payment(&S, 1);
            if (failing) {
                CHECK(o && o->state == GZ_PAY_OUT_FAILED);
                balances(SP_FUND, 0, 0);
                CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
            } else {
                CHECK(o && o->state == GZ_PAY_OUT_DONE);
                balances(SP_FUND - AMT - FEE, AMT, FEE);
                CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
            }
            CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_FAIL) == 0 && sp_sent(&S.host, SP_B, GZ_CHE_MSG_FULFILL) == 0);
            CHECK(S.v_p2 == 0 && S.v_p3 == 0 && S.v_early == 0 && S.v_p4 == 0 && S.v_p5 == 0 && S.v_up == 0 && S.v_failup == 0);
            /* every record settled: nothing pending at any node */
            CHECK(S.host.e[SP_A]->p.n_upd == 0 && S.host.e[SP_B]->p.n_upd == 0);
            if (check_failures != failed_before) {
                printf("  (%s killed at action %ld of %ld, %s)\n", nd->name, k, n_acts, failing ? "failing" : "paid");
                break;
            }
            sp_free(&S);
        }
        if (k < n_acts) sp_free(&S);
    }
}

/* ---- two payments in flight at once, both ways of ending ---- */
static void concurrent(void)
{
    gz_pay_invoice_t a, b;
    uint8_t why = 0;
    start_with_invoice(&a);
    CHECK(sp_invoice(&S, 20000u * 1000u, &b, &why) == GZ_PAY_OK);
    b.secret[0] ^= 1;   /* the second is failed back by the payee */
    CHECK(sp_pay(&S, 1, &a, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 2, &b, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->state == GZ_PAY_OUT_DONE);
    CHECK(sp_payment(&S, 2) && sp_payment(&S, 2)->state == GZ_PAY_OUT_FAILED);
    balances(SP_FUND - AMT - FEE, AMT, FEE);
    sp_free(&S);
}

/* ---- D-heldpay-1: a start whose signer does not bind one channel again. What stands in its place knows no payment, and
 * nothing is concluded from that: a forward whose payee's channel is not there is not failed back, one whose secret the
 * host holds is not taken as settled upstream, and a payee does not take a release as credited. Node `nd`'s program stops
 * at each of its actions, starts without the channels of `without`, once or twice in a row, runs and hears of two blocks
 * each time, and starts again with them. Then the payment was made once, or not at all ---- */
static uint32_t held_paid, held_back, held_kept;

/* While the channel is not there: each record that needs its answer is as it was. */
static void held_records(const sp_node_t *nd, uint32_t ch, const gz_pay_persist_t *was)
{
    const gz_pay_persist_t *q = &nd->pay->p;
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        const gz_pay_fwd_t *f = &was->fwd[i];
        if (!f->used || f->state != GZ_PAY_FWD_OUT) continue;
        if (f->ch_out == ch && !f->has_preimage && !f->down_failed) {
            CHECK(memcmp(&q->fwd[i], f, sizeof *f) == 0);          /* kills pay-held-out */
            held_kept++;
        }
        if (f->ch_in == ch) {
            /* one the payee's channel forgot, with the payer's not there, waits to be offered again: nothing of it is out */
            CHECK(q->fwd[i].used && (q->fwd[i].state == GZ_PAY_FWD_OUT ||
                                     (q->fwd[i].state == GZ_PAY_FWD_ADDING && !f->out_committed && !f->has_preimage)));   /* kills pay-held-in */
            CHECK(!f->has_preimage || (q->fwd[i].has_preimage && memcmp(q->fwd[i].preimage, f->preimage, 32) == 0));
            held_kept++;
        }
    }
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        const gz_pay_in_t *r = &was->in[i];
        if (!r->used || r->ch != ch) continue;
        CHECK(memcmp(&q->in[i], r, sizeof *r) == 0);               /* kills pay-held-new, pay-held-payee */
        held_kept++;
    }
    for (i = 0; nd->role == GZ_CH_SIDE_MEMBER && i < GZ_PAY_MAX_INV; i++)
        if (was->inv[i].used && was->inv[i].ch == ch) CHECK(memcmp(&q->inv[i], &was->inv[i], sizeof was->inv[i]) == 0);
}

static void held_start(int host, uint32_t without, int failing, int starts)
{
    static gz_pay_persist_t was;
    gz_pay_invoice_t inv, use;
    uint8_t why = 0;
    long k;
    int ended = 0, before, j;
    uint32_t ch;
    held_paid = held_back = held_kept = 0;
    for (k = 0; !ended && k < 200; k++) {
        const gz_pay_outp_t *o;
        sp_node_t *nd;
        before = check_failures;
        start_with_invoice(&inv);
        use = inv;
        if (failing) use.secret[3] ^= 1;
        nd = host ? &S.host : &S.payee;
        nd->crash_at = nd->acts + k;
        CHECK(sp_pay(&S, 1, &use, 1000000, &why) == GZ_PAY_OK && sp_sync(&S) == 0);
        ended = !nd->crashed;
        if (!ended) {
            was = *nd->jp;
            for (j = 0; j < starts; j++) {
                CHECK(sp_restart_without(&S, nd, without) && sp_sync(&S) == 0);
                sp_set_tip(&S, S.tip + 1u);
                CHECK(sp_sync(&S) == 0);
                sp_set_tip(&S, S.tip + 1u);
                CHECK(sp_sync(&S) == 0);
                for (ch = 0; ch < nd->n_ch; ch++)
                    if (without & (1u << ch)) held_records(nd, ch, &was);
            }
            CHECK(sp_restart(&S, nd) && sp_sync(&S) == 0);
        }
        o = sp_payment(&S, 1);
        CHECK(o && (o->state == GZ_PAY_OUT_DONE || o->state == GZ_PAY_OUT_FAILED));
        if (o && o->state == GZ_PAY_OUT_DONE) {
            CHECK(!failing);
            balances(SP_FUND - AMT - FEE, AMT, FEE);
            held_paid++;
        } else {
            balances(SP_FUND, 0, 0);
            held_back++;
        }
        CHECK(S.v_p4 == 0 && S.v_p5 == 0 && S.v_up == 0 && S.v_failup == 0 && S.v_early == 0);
        CHECK(S.host.e[SP_A]->p.n_upd == 0 && S.host.e[SP_B]->p.n_upd == 0);
        if (check_failures != before) printf("  (%s without its channels %x from action %ld, %s)\n", nd->name, without, k, failing ? "failing" : "paid");
        sp_free(&S);
    }
    CHECK(ended && k > 8 && held_kept > 0 && (failing ? held_back > 0 : held_paid > 0));
}

/* The next node action at which the payment's own record is as asked, the program stopped there; 1 when it was found. */
static int stop_when(sp_node_t *nd, int (*is)(const gz_pay_persist_t *))
{
    int i;
    for (i = 0; i < 400; i++) {
        int n, moved = 0;
        sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
        uint32_t k;
        if (is(nd->jp)) { nd->crashed = 1; return 1; }
        for (n = 0; n < 3 && !moved; n++)
            for (k = 0; k < nodes[n]->n_ch && !moved; k++)
                if (nodes[n]->in[k].head != nodes[n]->in[k].tail) { CHECK(sp_deliver(&S, nodes[n], k) <= 0); moved = 1; }
        for (n = 0; n < 3 && !moved; n++)
            for (k = 0; k < nodes[n]->n_ch && !moved; k++) {
                const gz_che_t *e = nodes[n]->e[k];
                if (!gz_che_pending(e) || e->p.waiting_revoke || !e->p.have_vnonce || e->p.reest) continue;
                if (gz_pay_commit(nodes[n]->pay, k, S.out) == GZ_PAY_OK) { sp_run(&S, nodes[n]); moved = 1; }
            }
        for (n = 0; n < 3 && !moved; n++) moved = sp_tick(&S, nodes[n]) > 0;
        if (!moved) return 0;
    }
    return 0;
}
static int is_out(const gz_pay_persist_t *p) { return p->fwd[0].used && p->fwd[0].out_committed && !p->fwd[0].has_preimage; }
static int is_added(const gz_pay_persist_t *p) { return p->fwd[0].used && p->fwd[0].state == GZ_PAY_FWD_OUT && !p->fwd[0].out_committed; }
static int is_secret(const gz_pay_persist_t *p) { return p->fwd[0].used && p->fwd[0].state == GZ_PAY_FWD_OUT && p->fwd[0].has_preimage; }
static int is_new(const gz_pay_persist_t *p) { return p->in[0].used && p->in[0].state == GZ_PAY_IN_NEW; }
static int is_released(const gz_pay_persist_t *p) { return p->in[0].used && p->in[0].state == GZ_PAY_IN_RELEASED; }

/* D-heldpay-2: a channel that is not bound does not stop the host's dates. The channel is called for at its own date, not a
 * block before: the payee's while its answer is not known, the payer's while the host holds the secret and was not paid;
 * and the other channel never. */
static void held_dates(void)
{
    int at;
    for (at = 0; at < 3; at++) {                                   /* 0: the payee has signed for it, 1: only added, as far as the record says */
        const int secret = at == 2;
        const uint32_t ch = secret ? SP_A : SP_B;
        gz_pay_invoice_t inv;
        gz_pay_fwd_t *f = NULL;
        const gz_pay_chan_t *c;
        uint8_t why = 0;
        uint32_t by;
        start_with_invoice(&inv);
        CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK && stop_when(&S.host, secret ? is_secret : at ? is_added : is_out));
        CHECK(sp_restart_without(&S, &S.host, 1u << ch) && sp_sync(&S) == 0);
        f = &S.host.pay->p.fwd[0];
        c = &S.host.cfg.ch[ch];
        CHECK(f->used && f->state == GZ_PAY_FWD_OUT);
        by = (secret ? f->h_in : f->h_out) - gz_pay_final_delta(c->n, c->A, c->B, c->M_host);
        CHECK(by > S.tip + 1u && S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
        sp_set_tip(&S, by - 1u);
        CHECK(sp_tick(&S, &S.host) == 0 && S.host.forced[SP_A] == 0 && S.host.forced[SP_B] == 0);
        sp_set_tip(&S, by);
        CHECK(sp_tick(&S, &S.host) == 0);
        CHECK(S.host.forced[ch] == 1 && S.host.force_tip[ch] == by && S.host.forced[SP_A + SP_B - ch] == 0);   /* kills pay-held-date-out, pay-held-date-out-signed, pay-held-date-in */
        CHECK(f->used && f->state == GZ_PAY_FWD_OUT && !f->down_failed);   /* held past its date too: never failed back by it */
        sp_free(&S);
    }
}

/* A forward whose record says that nothing of it is on the payee's channel (it waits to be offered again) does not need
 * that channel's answer: with the channel not there it is failed back at once, and nobody has lost anything. */
static void held_not_offered(void)
{
    gz_pay_invoice_t inv, other;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    sync_unsigned_b();
    CHECK(sp_reconnect(&S, &S.host, SP_B) && sp_tick(&S, &S.host) == 0);
    CHECK(S.host.pay->p.fwd[0].state == GZ_PAY_FWD_ADDING);
    CHECK(sp_invoice(&S, AMT * 1000u, &other, &why) == GZ_PAY_OK);
    S.host.in[SP_B].head = S.host.in[SP_B].tail;
    S.payee.crashed = S.payee.silent = 1;                          /* does not answer */
    CHECK(sp_pay(&S, 2, &other, 1000000, &why) == GZ_PAY_OK && sp_sync(&S) == 0);
    CHECK(S.host.jp->fwd[0].state == GZ_PAY_FWD_ADDING);           /* on record so */
    S.host.crashed = 1;
    S.payee.silent = 0;
    CHECK(sp_restart(&S, &S.payee) && sp_restart_without(&S, &S.host, 1u << SP_B) && sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && S.host.pay->p.fwd[0].state == GZ_PAY_FWD_DONE);
    CHECK(sp_restart(&S, &S.host) && sp_sync(&S) == 0);
    CHECK(sp_bal(&S.payee, 0) == 0 && S.payee.e[0]->p.n_upd == 0);
    sp_free(&S);
}

/* What a payee is shown of a payment it has released, on a channel that is not there: pending, and near its date that the
 * chain may be needed; never done. And the lock waits for it, by the channel's own date. */
static void held_view(void)
{
    gz_pay_invoice_t inv;
    gz_pay_view_t v;
    gz_pay_hold_t h;
    const gz_pay_chan_t *c;
    uint8_t why = 0;
    uint32_t by;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK && stop_when(&S.payee, is_released));
    CHECK(sp_restart_without(&S, &S.payee, 1u) && sp_sync(&S) == 0);
    c = &S.payee.cfg.ch[0];
    by = gz_pay_go_on_chain_by(S.payee.pay->p.in[0].cltv, c->n, c->A, c->B, c->M);
    CHECK(gz_pay_view_received(S.payee.pay, inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING && v.back_by == by);   /* kills pay-held-view */
    CHECK(gz_pay_holds(S.payee.pay, &h, 1) == 1 && h.amount_sat == AMT && h.go_on_chain_by == by);
    sp_set_tip(&S, by);
    CHECK(sp_tick(&S, &S.payee) == 0);
    CHECK(gz_pay_view_received(S.payee.pay, inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_STUCK && v.may_need_chain);
    sp_free(&S);
}

/* D-heldpay-7: what a payee released on a channel that no run has again, whose output is spent, holds the lock until the host
 * has had its time on chain, and not for ever: A + B blocks (the channel's own) from the later of that spend and the
 * payment's expiry. Never on a channel this run has, or while the spend is not buried or its block not known. The record,
 * the invoice and the secret stay. */
static void held_ended(int released)
{
    gz_pay_invoice_t inv;
    gz_pay_view_t v;
    gz_pay_in_t was;
    gz_pay_inv_t iwas;
    gz_pay_chan_t *c;
    uint8_t why = 0;
    int late;
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK && stop_when(&S.payee, released ? is_released : is_new));
    CHECK(sp_restart_without(&S, &S.payee, 1u) && sp_sync(&S) == 0);
    c = &S.payee.pay->cfg.ch[0];
    was = S.payee.pay->p.in[0];
    iwas = S.payee.pay->p.inv[0];
    for (late = 0; late < 2; late++) {                             /* the spend before the payment's expiry, or after it */
        const uint32_t at = late ? was.cltv + 40u : was.cltv - 20u, end = (late ? at : was.cltv) + c->A + c->B;
        int i;
        for (i = 0; i < 6; i++) {
            /* 0: not buried, 1: its block not known, 2: the last block, 3: the first past it, 4: that spend gone, 5: again */
            const int over = i != 0 && i != 4, ended = i == 3 || i == 5;
            c->over = (uint8_t)over;
            c->over_at = i == 1 ? 0 : at;
            sp_set_tip(&S, i == 2 ? end - 1u : i == 3 ? end : end + 500u);
            CHECK(sp_tick(&S, &S.payee) == 0);
            CHECK(gz_pay_holds(S.payee.pay, NULL, 0) == (released && !ended ? 1u : 0u));   /* kills pay-ended-never, pay-ended-expiry, pay-ended-spend, pay-ended-margin-a, pay-ended-margin-b, pay-ended-unburied, pay-ended-unknown, pay-ended-hold */
            CHECK(gz_pay_unreleased_in(S.payee.pay) == (!released && !ended ? 1u : 0u));   /* kills pay-ended-unreleased */
            CHECK(gz_pay_view_received(S.payee.pay, inv.hash, &v) == GZ_PAY_OK && v.state != GZ_PAY_ST_DONE && v.state != GZ_PAY_ST_FAILED);
            CHECK((v.state == GZ_PAY_ST_STUCK && v.may_need_chain && v.back_by == 0) == ended);   /* kills pay-ended-view */
            CHECK(memcmp(&S.payee.pay->p.in[0], &was, sizeof was) == 0 && memcmp(&S.payee.pay->p.inv[0], &iwas, sizeof iwas) == 0);
        }
    }
    CHECK(sp_restart(&S, &S.payee));                               /* the channel is back: the record waits for it again */
    c = &S.payee.pay->cfg.ch[0];
    c->over = 1;
    c->over_at = was.cltv;
    sp_env(&S, &S.payee);
    CHECK(gz_pay_holds(S.payee.pay, NULL, 0) + gz_pay_unreleased_in(S.payee.pay) == 1u);   /* kills pay-ended-known */
    sp_free(&S);
}

/* With no argument: everything but the kill matrix and the starts with a channel left out at every action. "matrix NODE
 * OUTCOME" (NODE 0 payer, 1 host, 2 payee; OUTCOME 0 paid, 1 failed) and "held WHO WHAT" (WHO 0 the host without the
 * payee's channel, 1 without the payer's, 2 without both, 3 the payee without its own; WHAT 0 paid, 1 paid with two such
 * starts in a row, 2 failed): one part of each, so that each test entry stays short under the sanitizers. */
int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_PAY_RULE_OFF == 0
    if (argc == 4 && strcmp(argv[1], "matrix") == 0) {
        kill_matrix(atoi(argv[2]), atoi(argv[3]));
        secp256k1_context_destroy(ctx);
        return check_done();
    }
    if (argc == 4 && strcmp(argv[1], "held") == 0) {
        static const uint32_t WITHOUT[4] = {1u << SP_B, 1u << SP_A, 1u << SP_A | 1u << SP_B, 1u};
        const int who = atoi(argv[2]), what = atoi(argv[3]);
        CHECK(who >= 0 && who < 4 && what >= 0 && what < 3);
        if (!check_failures) held_start(who != 3, WITHOUT[who], what == 2, what == 1 ? 2 : 1);
        secp256k1_context_destroy(ctx);
        return check_done();
    }
    p4_kills();
    fail_back();
    concurrent();
    readd_once();
    held_dates();
    held_not_offered();
    held_view();
    held_ended(1);
    held_ended(0);
#else
    (void)argc;
    (void)argv;
    p4_kills();
    (void)fail_back;
    (void)concurrent;
    (void)readd_once;
    (void)kill_matrix;
    (void)held_start;
    (void)held_dates;
    (void)held_not_offered;
    (void)held_view;
    (void)held_ended;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

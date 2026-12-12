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

/* With no argument: everything but the kill matrix. "matrix NODE OUTCOME"
 * (NODE 0 payer, 1 host, 2 payee; OUTCOME 0 paid, 1 failed): one part of
 * it, so that each test entry stays short under the sanitizers. */
int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_PAY_RULE_OFF == 0
    if (argc == 4 && strcmp(argv[1], "matrix") == 0) {
        kill_matrix(atoi(argv[2]), atoi(argv[3]));
        secp256k1_context_destroy(ctx);
        return check_done();
    }
    p4_kills();
    fail_back();
    concurrent();
    readd_once();
#else
    (void)argc;
    (void)argv;
    p4_kills();
    (void)fail_back;
    (void)concurrent;
    (void)readd_once;
    (void)kill_matrix;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

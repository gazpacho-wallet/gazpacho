/* SL2-C3c, the host's restore guard (safety-rule.md H22; spec/payment.md
 * 9, 11; R2-13) in the three-node simulator. The host is restored from a
 * backup older than its last payment: it publishes no commitment of its
 * own and forces no member out, forwards and fulfils nothing, and shows
 * its attention code; the members' balances are unchanged. Restored from
 * a current backup, or with a guard older than its journal, it runs on. No
 * guard at all fails closed. Rule 11 switched off: the restored host would
 * publish a commitment the member has revoked, and lose its share of the
 * channel to the member's penalty. Built on tentative owner decisions
 * (2026-12-07). */
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;
static gz_pay_persist_t BP;          /* the host's backup */
static gz_che_persist_t BC[2];
static gz_che_persist_t *BCP[2] = {&BC[0], &BC[1]};

#define AMT 50000u
#define FEE 51u

static void start(void)
{
    CHECK(sp_init(&S, ctx));
}

/* one payment, paid: request `req` for a new invoice */
static void pay(uint8_t req)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_pay(&S, req, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, req);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
}

static void backup(void)
{
    BP = *S.host.jp;
    BC[0] = *S.host.jc[0];
    BC[1] = *S.host.jc[1];
}

/* the members' balances, from their own engines */
static void members(uint64_t payer, uint64_t payee)
{
    CHECK(gz_che_member_balance(S.payer.e[0]) == payer);
    CHECK(gz_che_member_balance(S.payee.e[0]) == payee);
}

static uint32_t host_sends(void)
{
    return sp_sent(&S.host, SP_A, GZ_CHE_MSG_FULFILL) + sp_sent(&S.host, SP_A, GZ_CHE_MSG_FAIL) +
           sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD);
}

/* ---- R2-13: restored from a backup older than its last payment, the
 * members offline: only the guard can tell it is behind ---- */
static void stale_offline(void)
{
    gz_pay_guard_t guard;
    const gz_che_t *ha;
    uint64_t share;
    start();
    pay(1);
    backup();
    pay(2);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    guard = S.hguard;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &guard, 0));
    ha = S.host.e[SP_A];
    /* what it holds is stale: its latest own commitment on ch_in is one the
     * guard has seen superseded, and the payer holds its revocation */
    CHECK(ha->p.own_n < guard.own_n[SP_A]);
    CHECK(S.payer.e[0]->p.other_revoked != GZ_CHE_NONE && S.payer.e[0]->p.other_revoked >= ha->p.own_n);
    CHECK(gz_che_may_close(ha));   /* nothing in the channel engine knows yet */
    /* its share of that commitment: what the member's penalty would take */
    share = ha->p.own_state.funding_amount - ha->p.own_state.member_balance;
    CHECK(ha->p.own_state.member_balance == SP_FUND - (AMT + FEE) && ha->p.own_state.n_htlcs == 0);
    CHECK(share > 0);
#if GZ_PAY_RULE_OFF == 11
    /* off: it would publish the revoked commitment (or force the payer out
     * with it), and lose `share` to the payer's penalty */
    CHECK(gz_pay_may_publish(S.host.pay, SP_A) && gz_pay_may_force(S.host.pay, SP_A));
    CHECK(gz_pay_attention(S.host.pay) == 0);
    printf("  rule 11 off: the restored host may publish commitment %llu, revoked; it loses %llu sat\n",
           (unsigned long long)ha->p.own_n, (unsigned long long)share);
#else
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_force(S.host.pay, SP_A));
    CHECK(!gz_pay_may_publish(S.host.pay, SP_B) && !gz_pay_may_force(S.host.pay, SP_B));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    CHECK(S.host.pay->p.h22_stale == (GZ_PAY_H22_RECORDS | 0x01u | 0x02u));
    /* saved: a restart from its own journal keeps the block */
    CHECK(S.host.jp->h22_stale == S.host.pay->p.h22_stale);
#endif
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* ---- the same, the members online: nothing forwarded, fulfilled or
 * failed by the host; the balances unchanged ---- */
static void stale_online(void)
{
    gz_pay_guard_t guard;
    uint32_t before;
    start();
    pay(1);
    backup();
    pay(2);
    guard = S.hguard;
    before = host_sends();
    (void)before;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &guard, 1));
    (void)sp_sync(&S);   /* the payer and the payee find the host behind */
#if GZ_PAY_RULE_OFF != 11
    CHECK(host_sends() == before);
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    /* a restart from its own journal alone: still blocked */
    {
        gz_pay_t *again = calloc(1, sizeof *again);
        CHECK(again && gz_pay_restore(again, &S.host.cfg, S.host.jp) == GZ_PAY_OK);
        CHECK(again && gz_pay_attention(again) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
        CHECK(again && !gz_pay_may_publish(again, SP_A) && !gz_pay_may_publish(again, SP_B));
        free(again);
    }
    CHECK(host_sends() == before);
#endif
    CHECK(!gz_che_may_close(S.host.e[SP_A]) || !gz_pay_may_publish(S.host.pay, SP_A) || GZ_PAY_RULE_OFF == 11);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* ---- restored from its latest batch: proved, it runs on ---- */
static void current(void)
{
    gz_pay_guard_t guard;
    start();
    pay(1);
    backup();
    guard = S.hguard;
    CHECK(guard.seq == BP.seq && guard.own_n[SP_A] == BC[SP_A].own_n && guard.own_n[SP_B] == BC[SP_B].own_n);
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &guard, 1));
    CHECK(sp_sync(&S) == 0);
    CHECK(gz_pay_attention(S.host.pay) == 0 && S.host.pay->p.h22_stale == 0);
    CHECK(gz_pay_may_publish(S.host.pay, SP_A) && gz_pay_may_force(S.host.pay, SP_A));
    CHECK(gz_pay_may_publish(S.host.pay, SP_B) && gz_pay_may_force(S.host.pay, SP_B));
    pay(2);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* ---- a guard copy older than the journal (its last write lost): the
 * journal is newer, so it is current ---- */
static void guard_older(void)
{
    gz_pay_guard_t old;
    start();
    pay(1);
    old = S.hguard;
    pay(2);
    backup();
    CHECK(old.seq < BP.seq);
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &old, 1));
    CHECK(sp_sync(&S) == 0);
    CHECK(gz_pay_attention(S.host.pay) == 0);
    pay(3);
    members(SP_FUND - 3 * (AMT + FEE), 3 * AMT);
    sp_free(&S);
}

/* ---- no guard found: fails closed, even with its latest batch ---- */
static void no_guard(void)
{
    start();
    pay(1);
    backup();
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, NULL, 0));
#if GZ_PAY_RULE_OFF == 11
    CHECK(gz_pay_may_publish(S.host.pay, SP_A));
#else
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_publish(S.host.pay, SP_B));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
#endif
    members(SP_FUND - (AMT + FEE), AMT);
    sp_free(&S);
}

/* ---- a guard of another node (another channel count): fails closed ---- */
static void wrong_guard(void)
{
    gz_pay_guard_t g;
    start();
    pay(1);
    backup();
    g = S.hguard;
    g.n_ch = 1;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &g, 0));
#if GZ_PAY_RULE_OFF != 11
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_publish(S.host.pay, SP_B));
#endif
    sp_free(&S);
}

/* ---- members never rely on H22 ---- */
static void members_not(void)
{
    gz_pay_guard_t g;
    start();
    pay(1);
    memset(&g, 0, sizeof g);
    CHECK(gz_pay_restored(S.payer.pay, &g, S.out) == GZ_PAY_E_ARG);
    CHECK(gz_pay_may_publish(S.payer.pay, 0) == gz_che_may_close(S.payer.e[0]));
    CHECK(!gz_pay_may_force(S.payer.pay, 0));
    CHECK(gz_pay_attention(S.payer.pay) == 0);
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    stale_offline();
    stale_online();
    current();
    guard_older();
    no_guard();
    wrong_guard();
    members_not();
    secp256k1_context_destroy(ctx);
    return check_done();
}

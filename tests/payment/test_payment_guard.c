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

/* ---- rev2nd202 M-3 (qr202 M2): the block is never lifted. Restored from
 * its latest batch before its guard copy was reachable (NULL), then the
 * guard found and shown current: it must run again ---- */
__attribute__((unused)) static void block_lifted(void)
{
    gz_pay_guard_t g;
    start();
    pay(1);
    backup();
    g = S.hguard;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, NULL, 0));
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A));
    CHECK(gz_pay_restored(S.host.pay, &g, S.out) == GZ_PAY_OK);
    sp_run(&S, &S.host);
    CHECK(gz_pay_may_publish(S.host.pay, SP_A) && gz_pay_may_publish(S.host.pay, SP_B));
    CHECK(gz_pay_attention(S.host.pay) == 0);
    sp_free(&S);
}

/* ---- rev2nd202 M-2 (qr202 M1): a host restored by gz_pay_restore alone
 * (the caller never says it was a restore) runs unblocked ---- */
__attribute__((unused)) static void restore_without_guard_call(void)
{
    sp_node_t *nd = &S.host;
    uint32_t k;
    start();
    pay(1);
    backup();
    pay(2);
    *nd->jp = BP;
    for (k = 0; k < nd->n_ch; k++) *nd->jc[k] = *BCP[k];
    nd->crashed = 1;
    for (k = 0; k < nd->n_ch; k++) {
        CHECK(sp_signer_restart(nd->w[k], nd->party[k], nd->jc[k]));
        CHECK(gz_che_restore(nd->e[k], &nd->ccfg[k], nd->jc[k]) == GZ_CHE_OK);
        nd->cfg.ch[k].e = nd->e[k];
    }
    CHECK(gz_pay_restore(nd->pay, &nd->cfg, nd->jp) == GZ_PAY_OK);
    nd->crashed = 0;
    sp_env(&S, nd);
    /* fail closed until a guard proves it current */
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    sp_free(&S);
}

/* ---- rev2nd202 M-1: a guard of another host with the same channel
 * count. The guard names no node, so its numbers are compared as if they
 * were this host's; a stale backup then passes as current. ---- */
static sp_t S2;
__attribute__((unused)) static void foreign_guard_same_count(void)
{
    gz_pay_guard_t g;
    const gz_che_t *ha;
    uint64_t share;
    /* another host: same shape, no payments yet */
    CHECK(sp_init(&S2, ctx));
    gz_pay_guard(S2.host.pay, &g);
    CHECK(g.n_ch == S2.host.pay->cfg.n_ch);
    /* this host: restored from a backup older than its last payment */
    start();
    pay(1);
    backup();
    pay(2);
    CHECK(g.n_ch == S.host.pay->cfg.n_ch);
    CHECK(S.hguard.own_n[SP_A] > BC[SP_A].own_n);   /* its own guard would block */
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &g, 0));
    ha = S.host.e[SP_A];
    CHECK(S.payer.e[0]->p.other_revoked != GZ_CHE_NONE && S.payer.e[0]->p.other_revoked >= ha->p.own_n);
    share = ha->p.own_state.funding_amount - ha->p.own_state.member_balance;
    CHECK(share > 0);
    /* must fail closed: the commitment it holds is revoked */
    if (gz_pay_may_publish(S.host.pay, SP_A))
        printf("  M-1: with another host's guard the restored host may publish revoked commitment %llu; loses %llu sat\n",
               (unsigned long long)ha->p.own_n, (unsigned long long)share);
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_force(S.host.pay, SP_A));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    sp_free(&S);
    sp_free(&S2);
}

/* ---- payfix: what a guard shows behind stays blocked, even when the same
 * stale guard is shown again after the restore raised seq to it; and a
 * blocked host writes no guard of its own (it would vouch for stale
 * records) ---- */
__attribute__((unused)) static void behind_stays(void)
{
    gz_pay_guard_t g, mine;
    const gz_che_t *ha;
    start();
    pay(1);
    backup();
    pay(2);
    g = S.hguard;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &g, 0));
    CHECK(S.host.pay->p.h22_behind == (GZ_PAY_H22_RECORDS | 0x01u | 0x02u));
    CHECK(S.host.pay->p.seq >= g.seq);
    /* shown again: the seq no longer differs, the block stays */
    CHECK(gz_pay_restored(S.host.pay, &g, S.out) == GZ_PAY_OK);
    sp_run(&S, &S.host);
    CHECK(S.host.pay->p.h22_stale == (GZ_PAY_H22_RECORDS | 0x01u | 0x02u));
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_force(S.host.pay, SP_A));
    /* rev421a M-5 (S3-4, fix round 1): the member's close_request reaches this host with no
     * channel_reestablish (the member stopped its channel: CH-21, D12), so the two never compared their
     * numbers. The host stops the channel and is still not allowed to publish or force on it: the answer to
     * such a request must pass this gate, or a host restored from old records publishes a revoked commitment */
    {
        gz_che_out_t *o = malloc(sizeof *o);
        gz_che_msg_t *m = calloc(1, sizeof *m);
        CHECK(o && m);
        if (o && m) {
            CHECK(gz_che_reconnect(S.host.e[SP_A], o) == GZ_CHE_OK && S.host.e[SP_A]->p.reest == 1);
            m->type = GZ_CHE_MSG_CLOSE;
            CHECK(gz_che_recv(S.host.e[SP_A], m, o) == GZ_CHE_OK && S.host.e[SP_A]->p.stopped == 1);
            CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_force(S.host.pay, SP_A));
        }
        free(o);
        free(m);
    }
    /* a restart from its own journal, its guard shown: still blocked */
    CHECK(S.host.jp->h22_behind == (GZ_PAY_H22_RECORDS | 0x01u | 0x02u));
    S.host.crashed = 1;
    CHECK(sp_restart(&S, &S.host));
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_publish(S.host.pay, SP_B));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    /* blocked: it writes no guard */
    CHECK(gz_pay_guard(S.host.pay, &mine) == 0);
    ha = S.host.e[SP_A];
    CHECK(S.payer.e[0]->p.other_revoked != GZ_CHE_NONE && S.payer.e[0]->p.other_revoked >= ha->p.own_n);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* ---- payfix: restored with no guard found, it writes no guard from its
 * unproven records, so the copy cannot be replaced by a stale one; the
 * real copy, found later, still shows it behind ---- */
__attribute__((unused)) static void no_self_proof(void)
{
    gz_pay_guard_t real = {0}, mine;
    start();
    pay(1);
    backup();
    pay(2);
    real = S.hguard;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, NULL, 1));
    (void)sp_sync(&S);
    CHECK(gz_pay_guard(S.host.pay, &mine) == 0);
    CHECK(memcmp(&S.hguard, &real, sizeof real) == 0);   /* the sim's copy untouched */
    CHECK(gz_pay_restored(S.host.pay, &real, S.out) == GZ_PAY_OK);
    sp_run(&S, &S.host);
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_force(S.host.pay, SP_A));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* ---- payfix: the guard names the host's key and its channels' funding
 * outpoints; a guard current in every number but naming another key, or
 * another outpoint, proves nothing ---- */
__attribute__((unused)) static void identity_bound(void)
{
    gz_pay_guard_t g;
    int which;
    for (which = 0; which < 4; which++) {
        start();
        pay(1);
        backup();
        g = S.hguard;
        if (which == 0) g.host_id[7] ^= 1;
        if (which == 1) g.funding_txid[SP_B][0] ^= 1;
        if (which == 2) g.funding_vout[SP_A] ^= 1;
        if (which == 3) g.instance[31] ^= 1;
        CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &g, 0));
        CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_publish(S.host.pay, SP_B));
        CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
        /* the right guard then lifts it: the backup was current */
        CHECK(gz_pay_restored(S.host.pay, &S.hguard, S.out) == GZ_PAY_OK);
        CHECK(gz_pay_may_publish(S.host.pay, SP_A) && gz_pay_may_force(S.host.pay, SP_B));
        CHECK(gz_pay_attention(S.host.pay) == 0);
        sp_free(&S);
    }
}

/* ---- rev2nd202 R2-1: blocked (no guard found yet), the host still signs
 * and revokes on a current channel through gz_pay_recv, but writes no
 * guard. A later restore from the backup taken before that revocation
 * passes the frozen guard, and the host may publish a revoked commitment */
__attribute__((unused)) static void blocked_revokes_unguarded(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    const gz_che_t *ha;
    uint64_t share, own_bk;
    start();
    pay(1);
    backup();                                   /* the latest state: the guard matches it */
    own_bk = BC[SP_A].own_n;
    CHECK(S.hguard.own_n[SP_A] == own_bk);
    /* the guard copy is unreachable at this restart: all blocked */
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, NULL, 1));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    /* the payer pays meanwhile: the host takes the add on ch_in and revokes */
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    (void)sp_sync(&S);
    CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
    (void)sp_sync(&S);
    printf("  R2-1: host own_n on A %llu (backup %llu), guard %llu, payer holds revocation up to %llu\n",
           (unsigned long long)S.host.e[SP_A]->p.own_n, (unsigned long long)own_bk,
           (unsigned long long)S.hguard.own_n[SP_A], (unsigned long long)S.payer.e[0]->p.other_revoked);
    /* the H22 invariant: the guard copy is never below a number the host revoked */
    CHECK(S.payer.e[0]->p.other_revoked == GZ_CHE_NONE || S.hguard.own_n[SP_A] > S.payer.e[0]->p.other_revoked);
    /* restored again from the earlier backup, its guard found this time */
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &S.hguard, 0));
    ha = S.host.e[SP_A];
    share = ha->p.own_state.funding_amount - ha->p.own_state.member_balance;
    if (gz_pay_may_publish(S.host.pay, SP_A) && S.payer.e[0]->p.other_revoked != GZ_CHE_NONE &&
        S.payer.e[0]->p.other_revoked >= ha->p.own_n)
        printf("  R2-1: the restored host may publish revoked commitment %llu; loses %llu sat\n",
               (unsigned long long)ha->p.own_n, (unsigned long long)share);
    CHECK(!(gz_pay_may_publish(S.host.pay, SP_A) && S.payer.e[0]->p.other_revoked != GZ_CHE_NONE &&
            S.payer.e[0]->p.other_revoked >= ha->p.own_n));
    sp_free(&S);
}

/* ---- rev2nd202 R2-2: a host that lost its payment records but restores
 * its channel engines starts with gz_pay_init: nothing blocks it ---- */
__attribute__((unused)) static void fresh_init_over_restored_channels(void)
{
    sp_node_t *nd = &S.host;
    uint32_t k;
    start();
    pay(1);
    backup();
    pay(2);
    for (k = 0; k < nd->n_ch; k++) *nd->jc[k] = *BCP[k];
    nd->crashed = 1;
    for (k = 0; k < nd->n_ch; k++) {
        CHECK(sp_signer_restart(nd->w[k], nd->party[k], nd->jc[k]));
        CHECK(gz_che_restore(nd->e[k], &nd->ccfg[k], nd->jc[k]) == GZ_CHE_OK);
        nd->cfg.ch[k].e = nd->e[k];
    }
    CHECK(gz_pay_init(nd->pay, &nd->cfg) == GZ_PAY_OK || 1);
    nd->crashed = 0;
    sp_env(&S, nd);
    CHECK(S.payer.e[0]->p.other_revoked >= nd->e[SP_A]->p.own_n);   /* it holds a revoked commitment */
    if (gz_pay_may_publish(nd->pay, SP_A)) printf("  R2-2: fresh gz_pay_init over restored channels may publish revoked commitment\n");
    CHECK(!gz_pay_may_publish(nd->pay, SP_A));
    sp_free(&S);
}

/* ---- payfix round 2 (R2-1): a blocked host signs and revokes nothing.
 * Every call that reaches a channel engine (gz_pay_recv with every message
 * type, gz_pay_commit, gz_pay_reconnect) is refused and changes no
 * channel; the payer's real payment meanwhile moves nothing; once the
 * right guard lifts the block, its latest commitment is unrevoked and a
 * payment goes through again ---- */
__attribute__((unused)) static void blocked_refuses_all(void)
{
    gz_pay_invoice_t inv;
    gz_pay_guard_t g, mine;
    gz_che_persist_t c0[2];
    gz_pay_wire_t w;
    gz_che_err_t ce;
    uint8_t why = 0, t;
    uint32_t k, sends0, i;
    uint64_t rev0;
    start();
    pay(1);
    backup();
    g = S.hguard;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, NULL, 1));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    for (k = 0; k < 2; k++) c0[k] = S.host.e[k]->p;
    rev0 = S.payer.e[0]->p.other_revoked;
    sends0 = 0;
    for (i = 0; i < S.host.n_log; i++) sends0 += S.host.log[i].kind == GZ_PAY_ACT_SEND;
    /* the payer pays: its add and commitment_signed reach the host */
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    (void)sp_sync(&S);
    CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == GZ_PAY_E_STATE);   /* the host refused what it was sent */
    (void)sp_sync(&S);
    /* every message type, on both channels */
    for (k = 0; k < 2; k++)
        for (t = GZ_CHE_MSG_OPEN; t <= GZ_CHE_MSG_CLOSE; t++) {
            memset(&w, 0, sizeof w);
            w.m.type = t;
            ce = GZ_CHE_E_ARG;
            CHECK(gz_pay_recv(S.host.pay, k, &w, &ce, S.out) == GZ_PAY_E_STATE);
            CHECK(S.out->n == 0 && ce == GZ_CHE_OK);
        }
    for (k = 0; k < 2; k++) CHECK(gz_pay_commit(S.host.pay, k, S.out) == GZ_PAY_E_STATE && S.out->n == 0);
    CHECK(gz_pay_tick(S.host.pay, S.out) == GZ_PAY_OK && S.out->n == 0);
    CHECK(gz_pay_guard(S.host.pay, &mine) == 0);
    /* nothing signed, nothing revoked, nothing sent */
    for (k = 0; k < 2; k++) CHECK(memcmp(&S.host.e[k]->p, &c0[k], sizeof c0[k]) == 0);
    /* reconnecting is allowed: channel_reestablish only, no number moves */
    for (k = 0; k < 2; k++) {
        CHECK(gz_pay_reconnect(S.host.pay, k, S.out) == GZ_PAY_OK && S.out->n >= 1);
        for (i = 0; i < S.out->n; i++)
            CHECK(S.out->act[i].kind == GZ_PAY_ACT_SAVE ||
                  (S.out->act[i].kind == GZ_PAY_ACT_SEND && S.out->act[i].w.m.type == GZ_CHE_MSG_REESTABLISH));
        CHECK(S.host.e[k]->p.own_n == c0[k].own_n && S.host.e[k]->p.other_n == c0[k].other_n &&
              S.host.e[k]->p.other_revoked == c0[k].other_revoked);
        S.out->n = 0;   /* not sent */
    }
    CHECK(S.payer.e[0]->p.other_revoked == rev0);
    {
        uint32_t sends = 0;
        for (i = 0; i < S.host.n_log; i++) sends += S.host.log[i].kind == GZ_PAY_ACT_SEND;
        CHECK(sends == sends0);
    }
    members(SP_FUND - (AMT + FEE), AMT);
    /* the guard found: the block lifts over an unrevoked commitment */
    CHECK(gz_pay_restored(S.host.pay, &g, S.out) == GZ_PAY_OK);
    sp_run(&S, &S.host);
    CHECK(gz_pay_attention(S.host.pay) == 0);
    CHECK(gz_pay_may_publish(S.host.pay, SP_A) && gz_pay_may_force(S.host.pay, SP_A));
    CHECK(S.payer.e[0]->p.other_revoked == GZ_CHE_NONE || S.payer.e[0]->p.other_revoked < S.host.e[SP_A]->p.own_n);
    /* reconnected, it runs on: the held payment completes */
    for (k = 0; k < 2; k++) CHECK(sp_reconnect(&S, &S.host, k));
    CHECK(sp_sync(&S) == 0);
    {
        const gz_pay_outp_t *o = sp_payment(&S, 2);
        if (!(o && o->state == GZ_PAY_OUT_DONE)) {
            CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);   /* the person repeats it */
            CHECK(sp_sync(&S) == 0);
            o = sp_payment(&S, 2);
        }
        CHECK(o && o->state == GZ_PAY_OUT_DONE);
    }
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* ---- payfix round 2 (R2-1): gz_pay_commit refused with something to
 * sign. The live host takes the payer's add, then is told no guard was
 * found (blocked); asked to sign, it signs nothing ---- */
__attribute__((unused)) static void blocked_commit_refused(void)
{
    gz_pay_invoice_t inv;
    gz_che_persist_t c0;
    gz_che_out_t *co;
    uint8_t why = 0;
    uint32_t i;
    const gz_pay_fwd_t *f = NULL;
    start();
    pay(1);
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* the payee goes silent once the host forwards: the host holds the
     * payer's payment on ch_in, irrevocably committed */
    S.silent_on_forward = &S.payee;
    CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
    (void)sp_sync(&S);
    for (i = 0; i < GZ_PAY_MAX_FWD; i++)
        if (S.host.pay->p.fwd[i].used) f = &S.host.pay->p.fwd[i];
    CHECK(f != NULL);
    if (!f) {
        sp_free(&S);
        return;
    }
    /* an update of the host's own on ch_in, not yet signed */
    co = calloc(1, sizeof *co);
    CHECK(co && gz_che_fail(S.host.e[SP_A], f->id_in, co) == GZ_CHE_OK);
    free(co);
    CHECK(gz_che_pending(S.host.e[SP_A]) && !S.host.e[SP_A]->p.waiting_revoke && S.host.e[SP_A]->p.have_vnonce);
    /* no guard found: blocked; asked to sign, it signs nothing */
    CHECK(gz_pay_restored(S.host.pay, NULL, S.out) == GZ_PAY_OK);
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    c0 = S.host.e[SP_A]->p;
    CHECK(gz_pay_commit(S.host.pay, SP_A, S.out) == GZ_PAY_E_STATE && S.out->n == 0);
    CHECK(memcmp(&S.host.e[SP_A]->p, &c0, sizeof c0) == 0);
    CHECK(gz_che_pending(S.host.e[SP_A]));
    sp_free(&S);
}

/* ---- rev206b M-1: a start from the host's own journal that is not a
 * restore (journal.md 8.3 proved it current) takes its records with
 * gz_pay_reload: H22 neither re-armed nor lifted ---- */

/* The host restarts from `jp` with gz_pay_reload: its channel engines and
 * signers again, no guard shown, every channel reconnected. */
static int reload_host(const gz_pay_persist_t *jp)
{
    sp_node_t *nd = &S.host;
    uint32_t k;
    nd->crashed = 1;
    for (k = 0; k < nd->n_ch; k++) {
        if (!sp_signer_restart(nd->w[k], nd->party[k], nd->jc[k])) return 0;
        if (gz_che_restore(nd->e[k], &nd->ccfg[k], nd->jc[k]) != GZ_CHE_OK) return 0;
        nd->cfg.ch[k].e = nd->e[k];
    }
    if (gz_pay_reload(nd->pay, &nd->cfg, jp) != GZ_PAY_OK) return 0;
    nd->crashed = 0;
    nd->restarts++;
    sp_env(&S, nd);
    for (k = 0; k < nd->n_ch; k++) {
        nd->in[k].head = nd->in[k].tail;
        if (!sp_reconnect(&S, nd, k)) return 0;
    }
    return 1;
}

/* a current host restarted from its own journal runs on: the next payment
 * is forwarded and fulfilled (with the H22 block re-armed, as rev206b M-1
 * found, it signs nothing and the payment never completes) */
static void reload_runs_on(void)
{
    gz_pay_persist_t before;
    start();
    pay(1);
    before = *S.host.jp;
    CHECK(before.h22_stale == 0);
    CHECK(reload_host(S.host.jp));
    CHECK(sp_sync(&S) == 0);
    CHECK(S.host.pay->p.h22_stale == 0 && gz_pay_attention(S.host.pay) == 0);
    CHECK(S.host.pay->p.seq >= before.seq && memcmp(S.host.pay->p.instance, before.instance, 32) == 0);
    CHECK(gz_pay_may_publish(S.host.pay, SP_A) && gz_pay_may_publish(S.host.pay, SP_B));
    pay(2);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    /* and again, the second restart from the journal the first one wrote */
    CHECK(reload_host(S.host.jp));
    CHECK(sp_sync(&S) == 0);
    pay(3);
    members(SP_FUND - 3 * (AMT + FEE), 3 * AMT);
    sp_free(&S);
}

/* a new channel set on a live engine: the engine reloaded from a copy of its
 * own state keeps it all, block status included */
static void reload_live_copy(void)
{
    gz_pay_persist_t *copy = malloc(sizeof *copy);
    CHECK(copy != NULL);
    if (!copy) return;
    start();
    pay(1);
    *copy = S.host.pay->p;
    CHECK(gz_pay_reload(S.host.pay, &S.host.cfg, &S.host.pay->p) == GZ_PAY_E_ARG);   /* its own p: refused */
    CHECK(gz_pay_reload(S.host.pay, &S.host.cfg, copy) == GZ_PAY_OK);
    CHECK(memcmp(&S.host.pay->p, copy, sizeof *copy) == 0);
    CHECK(sp_sync(&S) == 0);
    pay(2);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    free(copy);
    sp_free(&S);
}

#if GZ_PAY_RULE_OFF != 11
/* a restore's block, once saved, survives a later start that is not a
 * restore: gz_pay_reload lifts nothing */
static void reload_keeps_block(void)
{
    gz_pay_guard_t guard;
    uint32_t before;
    start();
    pay(1);
    backup();
    pay(2);
    guard = S.hguard;
    CHECK(sp_restore_backup(&S, &S.host, &BP, BCP, &guard, 0));
    CHECK(S.host.jp->h22_stale == (GZ_PAY_H22_RECORDS | 0x01u | 0x02u));   /* saved */
    before = host_sends();
    CHECK(reload_host(S.host.jp));
    (void)sp_sync(&S);
    CHECK(S.host.pay->p.h22_stale == (GZ_PAY_H22_RECORDS | 0x01u | 0x02u));
    CHECK(gz_pay_attention(S.host.pay) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    CHECK(!gz_pay_may_publish(S.host.pay, SP_A) && !gz_pay_may_publish(S.host.pay, SP_B));
    CHECK(gz_pay_commit(S.host.pay, SP_A, S.out) == GZ_PAY_E_STATE);
    CHECK(host_sends() == before);
    members(SP_FUND - 2 * (AMT + FEE), 2 * AMT);
    sp_free(&S);
}

/* no record saved yet: gz_pay_reload(NULL) over channels that hold a
 * commitment is not blocked; gz_pay_init over the same is, for good (R2-2,
 * a restore's case) */
static void reload_no_record(void)
{
    gz_pay_t *a = calloc(1, sizeof *a), *b = calloc(1, sizeof *b);
    CHECK(a && b);
    if (!a || !b) return;
    start();
    pay(1);
    CHECK(S.host.e[SP_A]->p.own_n != GZ_CHE_NONE);
    CHECK(gz_pay_reload(a, &S.host.cfg, NULL) == GZ_PAY_OK);
    CHECK(a->p.h22_stale == 0 && gz_pay_attention(a) == 0);
    CHECK(gz_pay_init(b, &S.host.cfg) == GZ_PAY_OK);
    CHECK(b->p.h22_stale != 0 && gz_pay_attention(b) == GZ_PAY_ATT_HOST_RESTORE_UNPROVEN);
    free(a);
    free(b);
    sp_free(&S);
}
#endif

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
    reload_runs_on();
    reload_live_copy();
#if GZ_PAY_RULE_OFF != 11
    reload_keeps_block();
    reload_no_record();
    blocked_revokes_unguarded();
    fresh_init_over_restored_channels();
    blocked_refuses_all();
    blocked_commit_refused();
#endif
#if GZ_PAY_RULE_OFF != 11
    foreign_guard_same_count();
    restore_without_guard_call();
    block_lifted();
    behind_stays();
    no_self_proof();
    identity_bound();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

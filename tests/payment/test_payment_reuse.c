/* SL2-C3b fix round (second review of #201): reused HTLC ids on ch_out (F1). */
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

/* sp_sync without signing on one channel (`nd`'s slot `k` and its peer) */
static void sync_unsigned(const sp_node_t *nd, uint32_t k);
static void sync_unsigned_b(void)
{
    sync_unsigned(&S.host, SP_B);
}

static void sync_unsigned(const sp_node_t *skip, uint32_t skip_k)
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
                if (nodes[n] == skip && k == skip_k) continue;
                if (skip == &S.host && skip_k == SP_B && nodes[n] == &S.payee) continue;
                if (skip == &S.payer && nodes[n] == &S.host && k == SP_A) continue;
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

/* A payee that releases any payment of its own invoice whatever the onion
 * says (it colludes with the payer; PM-12: the host's money only). */
static uint16_t evil_peel(void *c, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32],
                          gz_pay_hop_t *hop, uint8_t next[GZ_PAY_ONION_LEN])
{
    sp_node_t *nd = c;
    uint32_t i;
    (void)onion;
    memset(next, 0, GZ_PAY_ONION_LEN);
    for (i = 0; i < GZ_PAY_MAX_INV; i++) {
        const gz_pay_inv_t *v = &nd->pay->p.inv[i];
        if (v->used && v->ch == ch && memcmp(v->hash, hash, 32) == 0) {
            const gz_pay_in_t *r = NULL;
            uint32_t j;
            for (j = 0; j < GZ_PAY_MAX_IN; j++)
                if (nd->pay->p.in[j].used && memcmp(nd->pay->p.in[j].hash, hash, 32) == 0) r = &nd->pay->p.in[j];
            if (!r) return GZ_PAY_F_INVALID_ONION_HMAC;
            memset(hop, 0, sizeof *hop);
            hop->final = 1;
            hop->has_secret = 1;
            memcpy(hop->secret, v->secret, 32);
            hop->amt_msat = hop->total_msat = r->amount * 1000u;
            hop->cltv = r->cltv;
            return 0;
        }
    }
    return GZ_PAY_F_INVALID_ONION_HMAC;
}

/* ---- F1 (rule 12): two forwards forgotten on ch_out by one reconnection;
 * the first (B) fails PM-10 at its re-add, the second (A) is re-added and
 * takes B's old id (BOLT 2 id reuse, chan_engine.c next_id). The payee
 * fulfils A. The host must keep A's preimage (P4) and collect from the
 * payer. `honest`: the payee checks the onion (the host must send A's own).
 * Off: B's stale id catches A's fulfil, the preimage is dropped, A is
 * failed upstream and the host is out amt_out (the reviewer's run: host
 * -50,000 with the colluding payee) ---- */
static void stale_id(int honest)
{
    gz_pay_invoice_t a, b;
    uint8_t why = 0;
    int64_t a_bal, b_bal, host_gain;
    const gz_pay_fwd_t *fa, *fb;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, &a, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, 20000u * 1000u, &b, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* B first (fwd slot 0, id_out 0, h_out 161), then A five blocks later
     * (fwd slot 1, id_out 1, h_out 166); neither signed on ch_out */
    CHECK(sp_pay(&S, 2, &b, 1000000, &why) == GZ_PAY_OK);
    sync_unsigned_b();
    sp_set_tip(&S, SP_TIP + 5u);
    CHECK(sp_pay(&S, 1, &a, 1000000, &why) == GZ_PAY_OK);
    sync_unsigned_b();
    CHECK(sp_sent(&S.host, SP_B, GZ_CHE_MSG_ADD) == 2);
    fb = &S.host.pay->p.fwd[0];
    fa = &S.host.pay->p.fwd[1];
    CHECK(fb->id_out == 0 && memcmp(fb->hash, b.hash, 32) == 0);
    CHECK(fa->id_out == 1 && memcmp(fa->hash, a.hash, 32) == 0);
    /* the payer is slow to answer on ch_in */
    S.payer.crashed = S.payer.silent = 1;
    /* at tip 110, B's h_out 161 < 110 + 52 (the payee's final delta): B
     * fails PM-10 at its re-add; A (166) passes */
    sp_set_tip(&S, SP_TIP + 10u);
    if (!honest) S.payee.pay->cfg.onion.peel = evil_peel;
    CHECK(sp_reconnect(&S, &S.host, SP_B));
    CHECK(sp_sync(&S) == 0);
    /* the mechanism: A was re-added under id 0, B's old id */
    if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID)) CHECK(fa->state == GZ_PAY_FWD_OUT && !fa->down_failed && fa->id_out == 0);
    CHECK(fb->down_failed);
    CHECK(fb->id_out == (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) ? GZ_CHE_NONE : 0u));
    S.payer.crashed = S.payer.silent = 0;
    CHECK(sp_sync(&S) == 0);
    a_bal = (int64_t)sp_bal(&S.payer, 0);
    b_bal = (int64_t)sp_bal(&S.payee, 0);
    host_gain = (int64_t)SP_FUND - a_bal - b_bal;
    printf("  F1 %s: payer %lld payee %lld host %+lld; A %d B %d\n", honest ? "honest" : "colluding",
           (long long)a_bal, (long long)b_bal, (long long)host_gain,
           sp_payment(&S, 1) ? sp_payment(&S, 1)->state : -1, sp_payment(&S, 2) ? sp_payment(&S, 2)->state : -1);
    CHECK(sp_payment(&S, 2) && sp_payment(&S, 2)->state == GZ_PAY_OUT_FAILED);
    if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID)) {
        /* A paid end to end: the host kept A's preimage and collected */
        CHECK(sp_has_pre_out(S.host.jp, SP_B, 0));
        CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->state == GZ_PAY_OUT_DONE);
        CHECK(a_bal == (int64_t)(SP_FUND - AMT - FEE));
        CHECK(b_bal == (int64_t)AMT);
        CHECK(host_gain == (int64_t)FEE);
    } else if (!honest) {
        /* the loss the rule prevents, to the satoshi */
        CHECK(a_bal == (int64_t)SP_FUND);
        CHECK(b_bal == (int64_t)AMT);
        CHECK(host_gain == -(int64_t)AMT);
    } else {
        /* the host sent B's onion for A's add (the stale record's): the
         * honest payee refused it; nobody paid */
        CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->state == GZ_PAY_OUT_FAILED);
        CHECK(a_bal == (int64_t)SP_FUND && b_bal == 0);
    }
    sp_free(&S);
}

/* ---- F4 (rule 12), the payer: two payments forgotten by one
 * reconnection, the later-sent one in the lower slot (all 16 slots in use,
 * the oldest ended slot reused). Re-added in slot order, the first takes
 * the second's old id. Both must be paid. Off: the second takes the
 * first's add for its own and is failed although it was never sent ---- */
static void payer_reuse(void)
{
    gz_pay_invoice_t x, iy, iz;
    uint8_t why = 0;
    uint32_t i;
    const uint32_t amt = 1000u, fee = 2u;   /* 1 sat + 0.1 % of 1,000 */
    const gz_pay_outp_t *y, *z;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, (uint64_t)amt * 1000u, &x, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, (uint64_t)amt * 1000u, &iy, &why) == GZ_PAY_OK);
    CHECK(sp_invoice(&S, (uint64_t)amt * 1000u, &iz, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* 15 ended: payer slots 0 to 14, channel ids 0 to 14, each failed back
     * by the host (a channel it does not know) */
    x.scid ^= 0x5a5a;
    for (i = 0; i + 1u < GZ_PAY_MAX_OUTP; i++) {
        CHECK(sp_pay(&S, (uint8_t)(i + 1u), &x, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(sp_payment(&S, (uint8_t)(i + 1u)) && sp_payment(&S, (uint8_t)(i + 1u))->state == GZ_PAY_OUT_FAILED);
    }
    /* Y in slot 15 (id 15), Z in slot 0 (id 16); neither signed */
    CHECK(sp_pay(&S, 100, &iy, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 101, &iz, 1000000, &why) == GZ_PAY_OK);
    y = sp_payment(&S, 100);
    z = sp_payment(&S, 101);
    if (!y || !z) {
        CHECK(0);
        sp_free(&S);
        return;
    }
    CHECK(y == &S.payer.pay->p.outp[GZ_PAY_MAX_OUTP - 1u] && z == &S.payer.pay->p.outp[0]);
    CHECK(y->id == 15u && z->id == 16u);
    sync_unsigned(&S.payer, 0);
    CHECK(sp_reconnect(&S, &S.payer, 0));
    CHECK(sp_sync(&S) == 0);
    printf("  F4: Y %d (id %llu) Z %d (id %llu); payer %llu payee %llu\n", y->state, (unsigned long long)y->id,
           z->state, (unsigned long long)z->id, (unsigned long long)sp_bal(&S.payer, 0),
           (unsigned long long)sp_bal(&S.payee, 0));
    if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID)) {
        CHECK(y->state == GZ_PAY_OUT_DONE && z->state == GZ_PAY_OUT_DONE);
        CHECK(sp_bal(&S.payer, 0) == SP_FUND - 2u * (amt + fee));
        CHECK(sp_bal(&S.payee, 0) == 2u * amt);
    } else {
        CHECK(z->state == GZ_PAY_OUT_DONE);
        CHECK(y->state == GZ_PAY_OUT_FAILED);   /* never sent again, reported failed */
        CHECK(sp_bal(&S.payer, 0) == SP_FUND - (amt + fee));
    }
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    stale_id(0);
    stale_id(1);
    payer_reuse();
    secp256k1_context_destroy(ctx);
    return check_done();
}

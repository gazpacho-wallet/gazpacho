/* SL2-C5, payment states and replay at start (local-api.md 17; payment.md
 * 10) in the three-node simulator: the payer's and the payee's pending,
 * done, failed and stuck, with back_by and may_need_chain, each reached,
 * then rebuilt by an engine restored from the journal alone; every node
 * killed at each of its actions and restarted shows the same end. Rule 14
 * switched off: the payee shows done at release, before the fulfil's
 * removal is irrevocable, and is not told to claim on chain when the host
 * stops: it holds nothing for a payment it was told is done. Built on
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

static void rid(uint8_t req, uint8_t out[GZ_PAY_REQ_LEN])
{
    memset(out, req, GZ_PAY_REQ_LEN);
}

static void start_with_invoice(gz_pay_invoice_t *inv)
{
    uint8_t why = 0;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, AMT * 1000u, inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
}

/* An engine restored from `nd`'s last batch alone, at the same tip: its
 * view must be the live one. */
static gz_pay_t *restored(sp_node_t *nd, gz_che_t **e)
{
    gz_pay_t *q = calloc(1, sizeof *q);
    gz_pay_config_t cfg = nd->cfg;
    uint32_t k;
    if (!q) return NULL;
    for (k = 0; k < nd->n_ch; k++) {
        e[k] = calloc(1, sizeof(gz_che_t));
        CHECK(e[k] && gz_che_restore(e[k], &nd->ccfg[k], nd->jc[k]) == GZ_CHE_OK);
        cfg.ch[k].e = e[k];
    }
    CHECK(gz_pay_restore(q, &cfg, nd->jp) == GZ_PAY_OK);
    gz_pay_set_env(q, S.tip, S.now);
    return q;
}

static void unrestore(sp_node_t *nd, gz_pay_t *q, gz_che_t **e)
{
    uint32_t k;
    for (k = 0; k < nd->n_ch; k++) free(e[k]);
    free(q);
}

static void from_journal(sp_node_t *nd, int sent, const uint8_t *key, const gz_pay_view_t *live, gz_pay_err_t lr)
{
    gz_che_t *e[2] = {NULL, NULL};
    gz_pay_t *q = restored(nd, e);
    gz_pay_view_t v;
    gz_pay_err_t r;
    CHECK(q != NULL);
    if (!q) return;
    r = sent ? gz_pay_view_sent(q, key, &v) : gz_pay_view_received(q, key, &v);
    CHECK(r == lr);
    if (r == GZ_PAY_OK && lr == GZ_PAY_OK) CHECK(memcmp(&v, live, sizeof v) == 0);
    unrestore(nd, q, e);
}

static gz_pay_err_t sent(uint8_t req, gz_pay_view_t *v)
{
    uint8_t id[GZ_PAY_REQ_LEN];
    gz_pay_err_t r;
    rid(req, id);
    r = gz_pay_view_sent(S.payer.pay, id, v);
    from_journal(&S.payer, 1, id, v, r);
    return r;
}

static gz_pay_err_t received(const uint8_t hash[32], gz_pay_view_t *v)
{
    gz_pay_err_t r = gz_pay_view_received(S.payee.pay, hash, v);
    from_journal(&S.payee, 0, hash, v, r);
    return r;
}

/* sp_sync, one message at a time, stopping as soon as `until` holds */
static int sync_until(int (*until)(void))
{
    sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
    int guard, n, moved;
    uint32_t k;
    for (guard = 0; guard < 4000; guard++) {
        if (until()) return 1;
        moved = 0;
        for (n = 0; n < 3 && !moved; n++)
            for (k = 0; k < nodes[n]->n_ch && !moved; k++)
                if (!nodes[n]->crashed && nodes[n]->in[k].head != nodes[n]->in[k].tail) {
                    (void)sp_deliver(&S, nodes[n], k);
                    moved = 1;
                }
        if (moved) continue;
        for (n = 0; n < 3 && !moved; n++)
            for (k = 0; k < nodes[n]->n_ch && !moved; k++) {
                gz_che_t *e = nodes[n]->e[k];
                if (nodes[n]->crashed || !gz_che_pending(e) || e->p.waiting_revoke || !e->p.have_vnonce || e->p.reest)
                    continue;
                if (gz_pay_commit(nodes[n]->pay, k, S.out) == GZ_PAY_OK) {
                    sp_run(&S, nodes[n]);
                    moved = 1;
                }
            }
        if (moved) continue;
        for (n = 0; n < 3; n++)
            if (sp_tick(&S, nodes[n]) > 0) moved = 1;
        if (!moved) return until();
    }
    return 0;
}

/* an incoming payment the payee has signed into its own commitment */
static int payee_has_in(void)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        gz_che_htlc_t info;
        const gz_pay_in_t *r = &S.payee.pay->p.in[i];
        if (r->used && gz_che_htlc(S.payee.e[0], GZ_CH_SIDE_HOST, r->id, &info) && info.own_signed) return 1;
    }
    return 0;
}

static int payee_released(void)
{
    return sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) > 0;
}

/* ---- the payer ---- */

static void payer_states(void)
{
    gz_pay_invoice_t inv, bad;
    gz_pay_view_t v;
    uint8_t why = 0;
    const gz_pay_outp_t *o;
    uint32_t h_in;
    start_with_invoice(&inv);
    CHECK(sent(1, &v) == GZ_PAY_E_STATE);   /* no such request */
    /* pending: the payment saved, its add sent */
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    o = sp_payment(&S, 1);
    CHECK(o != NULL);
    h_in = o ? o->h_in : 0;
    CHECK(h_in == SP_TIP + 58u + GZ_PAY_PAD + gz_pay_in_delta(SP_N, SP_A_, SP_B_, SP_MH) + SP_D ||
          h_in == SP_TIP + 58u + GZ_PAY_PAD + SP_FWD);
    CHECK(sent(1, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING && v.back_by == h_in && !v.may_need_chain);
    CHECK(v.amount_msat == AMT * 1000u);
    /* done */
    CHECK(sp_sync(&S) == 0);
    CHECK(sent(1, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE && v.back_by == 0 && !v.may_need_chain);
    sp_free(&S);
    /* failed: the payee fails it back */
    start_with_invoice(&inv);
    bad = inv;
    bad.secret[0] ^= 1;
    CHECK(sp_pay(&S, 2, &bad, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sent(2, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_FAILED && v.why == GZ_PAY_WHY_FAILED &&
          v.fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN && v.back_by == 0);
    CHECK(sp_bal(&S.payer, 0) == SP_FUND);
    sp_free(&S);
    /* stuck: the host goes silent once it has forwarded */
    start_with_invoice(&inv);
    S.silent_on_forward = &S.host;
    CHECK(sp_pay(&S, 3, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 3);
    h_in = o ? o->h_in : 0;
    sp_set_tip(&S, h_in - SP_A_ - 1u);
    CHECK(sent(3, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING && v.back_by == h_in && !v.may_need_chain);
    sp_set_tip(&S, h_in - SP_A_);
    CHECK(sent(3, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_STUCK && v.back_by == h_in && v.may_need_chain);
    sp_free(&S);
}

/* ---- the payee ---- */

static void payee_states(void)
{
    gz_pay_invoice_t inv, bad;
    gz_pay_view_t v;
    uint8_t why = 0;
    uint32_t back_by;
    start_with_invoice(&inv);
    CHECK(received(inv.hash, &v) == GZ_PAY_E_STATE);   /* no payment of it yet */
    CHECK(inv.c == 58u);   /* h = tip + 58 + 3, 9 blocks inside the payee's own route (L8b, 52) */
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    /* pending: an incoming payment committed, not yet released */
    CHECK(sync_until(payee_has_in));
    CHECK(!payee_released());
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING && v.back_by == 0 && !v.may_need_chain);
    /* released: back_by is go_on_chain_by(h), h = h_out = tip + 58 + 3 */
    CHECK(sync_until(payee_released));
    back_by = gz_pay_go_on_chain_by(SP_TIP + 58u + GZ_PAY_PAD, SP_N, SP_A_, SP_B_, SP_M);
    CHECK(back_by == SP_TIP + 9u);   /* h − (B − 1) − (n + 1)·A − M = h − 52 */
    CHECK(received(inv.hash, &v) == GZ_PAY_OK);
#if GZ_PAY_RULE_OFF == 14
    /* off: done at release, while the payee holds nothing of it; the host
     * stops, and at go_on_chain_by(h) − A nothing says to claim on chain:
     * by h the host takes the payment back and the payee is out AMT */
    CHECK(v.state == GZ_PAY_ST_DONE && !v.may_need_chain);
    sp_set_tip(&S, back_by - SP_A_);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE && !v.may_need_chain);
    CHECK(gz_che_member_balance(S.payee.e[0]) == 0);
    printf("  rule 14 off: shown done with %llu sat held; nothing says to claim it on chain\n",
           (unsigned long long)gz_che_member_balance(S.payee.e[0]));
#else
    CHECK(v.state == GZ_PAY_ST_PENDING && v.back_by == back_by && !v.may_need_chain);
    sp_set_tip(&S, back_by - SP_A_ - 1u);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING);
    /* stuck: released, not removed, at go_on_chain_by(h) − A */
    sp_set_tip(&S, back_by - SP_A_);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_STUCK && v.back_by == back_by && v.may_need_chain);
    CHECK(gz_che_member_balance(S.payee.e[0]) == 0);   /* not credited: told so */
#endif
    /* done: the removal irrevocably committed */
    sp_set_tip(&S, SP_TIP);
    CHECK(sp_sync(&S) == 0);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE && v.back_by == 0 && !v.may_need_chain);
    CHECK(sp_bal(&S.payee, 0) == AMT);
    sp_free(&S);
    /* I-2 (fix round 1; review A of #361 M-1, review B M-1): a released
     * payment whose own route has closed. The payee here has the real
     * factory's M (152): h = tip + 61, so go_on_chain_by(h) at M is 0 (far
     * past) and its own commitment would lose the payment to the host's
     * timeout. The view never says stuck nor may_need_chain: pending,
     * waiting for the host to go first, back_by h − A = 155, and the lock's
     * date (H3 a) the same; done once removed, credited */
    start_with_invoice(&inv);
    S.payee.pay->cfg.ch[0].M = 152u;
    S.payee.cfg.ch[0].M = 152u;   /* the restored engine's (from_journal) */
    S.payee.e[0]->cfg.min_expiry_delta = gz_pay_final_delta(SP_N, SP_A_, SP_B_, 152u);
    CHECK(inv.c == 58u && sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sync_until(payee_released));
    CHECK(gz_pay_go_on_chain_by(SP_TIP + 61u, SP_N, SP_A_, SP_B_, 152u) == 0);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK);
#if GZ_PAY_RULE_OFF != 14
    CHECK(v.state == GZ_PAY_ST_PENDING && v.back_by == SP_TIP + 61u - SP_A_ && !v.may_need_chain);
    {
        gz_pay_hold_t ph;
        int own = 1;
        CHECK(gz_pay_holds(S.payee.pay, &ph, 1) == 1 && ph.go_on_chain_by == SP_TIP + 55u && ph.h == SP_TIP + 61u);   /* Kills pay-i2-holds. */
        CHECK(gz_pay_claim_date(ph.h, SP_TIP, SP_N, SP_A_, SP_B_, 152u, &own) == SP_TIP + 55u && !own);
        /* nearer its expiry it stays pending: no own-route move at any tip */
        sp_set_tip(&S, SP_TIP + 55u);
        CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING && !v.may_need_chain);   /* Kills pay-i2-view. */
        sp_set_tip(&S, SP_TIP);
    }
#endif
    CHECK(sp_sync(&S) == 0);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE && sp_bal(&S.payee, 0) == AMT);
    sp_free(&S);
    /* the same at signet's M (14), the own route open at release (its date
     * tip + 9): stuck from tip + 3 as above, and still at the date itself
     * (L8b holds with equality: h − tip = W + M, the path's whole budget
     * left); once the tip has passed the date (tip + 10) the route is closed
     * and the view is pending again, back_by h − A, not stuck: the person is
     * never told to make the losing move */
    start_with_invoice(&inv);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sync_until(payee_released));
#if GZ_PAY_RULE_OFF != 14
    {
        int own = 0;
        CHECK(gz_pay_claim_date(SP_TIP + 61u, SP_TIP + 8u, SP_N, SP_A_, SP_B_, SP_M, &own) == SP_TIP + 9u && own);
        /* by − 1, by (kills pay-i2-own-edge), by + 1 */
        CHECK(gz_pay_claim_date(SP_TIP + 61u, SP_TIP + 9u, SP_N, SP_A_, SP_B_, SP_M, &own) == SP_TIP + 9u && own);
        CHECK(gz_pay_claim_date(SP_TIP + 61u, SP_TIP + 10u, SP_N, SP_A_, SP_B_, SP_M, &own) == SP_TIP + 55u && !own);
    }
    sp_set_tip(&S, SP_TIP + 8u);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_STUCK && v.back_by == SP_TIP + 9u && v.may_need_chain);
    sp_set_tip(&S, SP_TIP + 9u);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_STUCK && v.back_by == SP_TIP + 9u &&
          v.may_need_chain);   /* Kills pay-i2-own-edge. */
    sp_set_tip(&S, SP_TIP + 10u);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_PENDING && v.back_by == SP_TIP + 55u &&
          !v.may_need_chain);   /* Kills pay-i2-date. */
    sp_set_tip(&S, SP_TIP);
#endif
    CHECK(sp_sync(&S) == 0);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE && sp_bal(&S.payee, 0) == AMT);
    sp_free(&S);
    /* failed: failed back (a wrong payment_secret), on record with the invoice */
    start_with_invoice(&inv);
    bad = inv;
    bad.secret[0] ^= 1;
    CHECK(sp_pay(&S, 2, &bad, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_FAILED &&
          v.fail_code == GZ_PAY_F_INCORRECT_OR_UNKNOWN);
    CHECK(sp_bal(&S.payee, 0) == 0);
    /* paid after all, by a later payment of the same invoice: done */
    {
        gz_pay_view_t w;
        CHECK(sp_pay(&S, 3, &inv, 1000000, &why) == GZ_PAY_OK);
        CHECK(sp_sync(&S) == 0);
        CHECK(received(inv.hash, &w) == GZ_PAY_OK && w.state == GZ_PAY_ST_DONE);
        CHECK(sp_bal(&S.payee, 0) == AMT);
    }
    sp_free(&S);
}

/* ---- replay at start: each member killed at each of its actions, then
 * restarted from its journal: the same end, shown from the journal ---- */

static void replay(void)
{
    gz_pay_invoice_t inv;
    gz_pay_view_t v;
    uint8_t why = 0;
    int which;
    for (which = 0; which < 2; which++) {
        long k, n_acts;
        sp_node_t *nd;
        start_with_invoice(&inv);
        nd = which == 0 ? &S.payer : &S.payee;
        {
            long before = nd->acts;
            CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
            CHECK(sp_sync(&S) == 0);
            n_acts = nd->acts - before;
        }
        sp_free(&S);
        for (k = 0; k < n_acts; k++) {
            int failed_before = check_failures;
            start_with_invoice(&inv);
            nd = which == 0 ? &S.payer : &S.payee;
            nd->crash_at = nd->acts + k;
            CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
            if (!nd->crashed) CHECK(sp_sync(&S) == 0);
            CHECK(nd->crashed);
            /* while down, what its journal shows: a state, or none yet */
            if (which == 0) {
                uint8_t id[GZ_PAY_REQ_LEN];
                gz_che_t *e[2] = {NULL, NULL};
                gz_pay_t *q = restored(nd, e);
                gz_pay_err_t r;
                rid(1, id);
                if (q) {
                    r = gz_pay_view_sent(q, id, &v);
                    CHECK(r == GZ_PAY_E_STATE ||
                          (r == GZ_PAY_OK && (v.state == GZ_PAY_ST_PENDING || v.state == GZ_PAY_ST_DONE)));
                    unrestore(nd, q, e);
                }
            }
            CHECK(sp_restart(&S, nd));
            CHECK(sp_sync(&S) == 0);
            CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);   /* the person repeats the request */
            CHECK(sp_sync(&S) == 0);
            CHECK(sent(1, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE);
            CHECK(received(inv.hash, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE);
            CHECK(sp_bal(&S.payer, 0) == SP_FUND - AMT - FEE && sp_bal(&S.payee, 0) == AMT);
            if (check_failures != failed_before) {
                printf("  (%s killed at action %ld of %ld)\n", nd->name, k, n_acts);
                sp_free(&S);
                break;
            }
            sp_free(&S);
        }
    }
}

/* ---- the secret scan's note (diagnostics 8.3; review B's M3) ---- */

#define NOTES 64u
typedef struct {
    uint32_t n;
    char what[NOTES][24];
    uint8_t v[NOTES][32];
} notes_t;
static notes_t N_payer, N_host, N_payee;

static void note(void *ctx, const char *what, const uint8_t *v, size_t n)
{
    notes_t *t = ctx;
    CHECK(n == 32);
    if (t->n >= NOTES || n != 32) return;
    strncpy(t->what[t->n], what, sizeof t->what[0] - 1);
    memcpy(t->v[t->n], v, 32);
    t->n++;
}

/* How many notes of `what` carry the value whose SHA256 is `hash` (or `v` itself, hash NULL) */
static uint32_t noted(const notes_t *t, const char *what, const uint8_t *hash, const uint8_t *v)
{
    uint32_t i, c = 0;
    uint8_t h[32];
    for (i = 0; i < t->n; i++) {
        if (strcmp(t->what[i], what) != 0) continue;
        gz_ch_sha256(t->v[i], 32, h);
        if (hash ? !memcmp(h, hash, 32) : !memcmp(t->v[i], v, 32)) c++;
    }
    return c;
}

static void with_notes(sp_node_t *nd, notes_t *t)
{
    memset(t, 0, sizeof *t);
    nd->cfg.note.ctx = t;
    nd->cfg.note.told = note;
    nd->pay->cfg.note = nd->cfg.note;
}

/* Every preimage the engine draws, receives or restores is told to the note,
 * with its own kind: the payee's as drawn, with its payment_secret; the
 * payer's and the host's as the fulfil brings it; each node's from its
 * records at a restore. A note dropped from any place fails here. */
static void secret_notes(void)
{
    gz_pay_invoice_t inv;
    gz_pay_view_t v;
    gz_che_t *e[2];
    gz_pay_t *q;
    uint8_t why = 0;
    printf("secret notes\n");
    CHECK(sp_init(&S, ctx));
    with_notes(&S.payer, &N_payer);
    with_notes(&S.host, &N_host);
    with_notes(&S.payee, &N_payee);
    CHECK(sp_invoice(&S, AMT * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(noted(&N_payee, "preimage", inv.hash, NULL) == 1);
    CHECK(noted(&N_payee, "payment_secret", NULL, inv.secret) == 1);
    CHECK(noted(&N_payer, "preimage_received", inv.hash, NULL) == 0 && noted(&N_host, "preimage_received", inv.hash, NULL) == 0);
    CHECK(sp_pay(&S, 1, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sent(1, &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE);
    CHECK(noted(&N_payer, "preimage_received", inv.hash, NULL) == 1);
    CHECK(noted(&N_host, "preimage_received", inv.hash, NULL) == 1);
    CHECK(noted(&N_payee, "preimage_received", inv.hash, NULL) == 0);   /* the payee drew it */
    /* each node's records, loaded again */
    {
        sp_node_t *nds[3] = {&S.payer, &S.host, &S.payee};
        notes_t *ts[3] = {&N_payer, &N_host, &N_payee};
        for (int i = 0; i < 3; i++) {
            uint32_t before = noted(ts[i], "preimage_restored", inv.hash, NULL);
            uint32_t sbefore = noted(&N_payee, "payment_secret", NULL, inv.secret);
            q = restored(nds[i], e);
            CHECK(q != NULL);
            if (q) unrestore(nds[i], q, e);
            CHECK(noted(ts[i], "preimage_restored", inv.hash, NULL) == before + 1);
            CHECK(noted(&N_payee, "payment_secret", NULL, inv.secret) == sbefore + (i == 2));   /* the payee's invoice */
            /* and a start from its own journal (gz_pay_reload) */
            q = calloc(1, sizeof *q);
            CHECK(q && gz_pay_reload(q, &nds[i]->cfg, nds[i]->jp) == GZ_PAY_OK);
            free(q);
            CHECK(noted(ts[i], "preimage_restored", inv.hash, NULL) == before + 2);
        }
    }
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_PAY_RULE_OFF == 14
    payee_states();
    (void)payer_states;
    (void)replay;
#else
    payer_states();
    payee_states();
    replay();
#endif
    secret_notes();
    secp256k1_context_destroy(ctx);
    return check_done();
}

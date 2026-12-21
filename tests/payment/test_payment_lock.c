/* T-B0-5 items 7, 8 and 9 (spec/local-api.md 4.10 IL-5, IL-10; B0-4,
 * B0-13) with the real channel and payment engines: the three-node
 * simulator (sim_pay.h) and the idle lock's controller (core/lock), whose
 * port is the payee's payment engine (gz_pay_freeze, gz_pay_holds,
 * gz_pay_unreleased_in, a tick). Every case asserts outcomes: whether the
 * keys drop, the payee's balance, the release records, the fail-backs, and
 * the items the wait reports with their amounts and deadlines.
 *
 * Item 7: an incoming payment of X sat becomes irrevocably committed (its
 * last revoke_and_ack is held back until then), and the payee's engine tries
 * to fulfil it, at each moment of IL-5. The host takes nothing after that
 * (it withholds the removal). Before the freeze the secret is released and
 * the lock waits on a payment_claim of exactly X; from the freeze on it is
 * failed back, with no release record and X not credited. Never locked with
 * a released payment. In the freeze's rule-off build (payment rule 15) the
 * moments after the freeze release the secret instead: the loss of a hold
 * the person must then attend to.
 *
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/channel_claim.h"
#include "gazpacho/payment.h"
#include "gazpacho/payment_rules.h"
#include "gazpacho/idle_lock.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define X 7000u      /* sat, below UNPROTECTED_MAX: released at once when not frozen */
#define Z 50000u     /* sat, above it: held for a copy's acknowledgement (L9) when the copy lags */
#define W 3000u
#define DIV 300u     /* --test-idle-lock-div 300: N = 3 s, PREFREEZE_S = 200 ms */

#define FREEZE_OFF (GZ_PAY_RULE_OFF == GZ_PAY_RULE_FREEZE)

/* ---- the port: the payee's engine, plus scripted holds ---- */

enum { M_NONE = 0, M_DUE, M_STEP1_2, M_STEP2_3, M_FAILBACK, M_STEP3_4 };

static struct {
    int moment;                 /* when to fire the payment */
    int fired;
    int holds_calls;
    int round;                  /* a scripted H1 */
    int extra;                  /* a scripted H3 item that is not a payment (an exit step) */
    int settled;                /* the payee's claims settled on chain (both_freezes) */
} T;

static void fire(void);

static void p_freeze(void *c, int on)
{
    (void)c;
    gz_pay_freeze(S.payee.pay, on);
    if (on && T.moment == M_STEP1_2) fire();
}

static void p_holds(void *c, gz_il_holds_t *h)
{
    gz_pay_hold_t ph[GZ_IL_MAX_ITEMS];
    uint32_t n, i;
    (void)c;
    T.holds_calls++;
    /* the first ask is the due tick's (before the freeze); the fourth is
     * step 4's guard, after step 3 */
    if (T.holds_calls == 1 && T.moment == M_DUE) fire();
    if (T.holds_calls == 4 && T.moment == M_STEP3_4) fire();
    memset(h, 0, sizeof *h);
    /* a claim settled on chain ends its hold (IL-4: its spend buried). The
     * payment engine has no chain view; in the program the claim's outcome
     * ends the record, so the port stands in for it here */
    n = T.settled ? 0 : gz_pay_holds(S.payee.pay, ph, GZ_IL_MAX_ITEMS);
    for (i = 0; i < n && h->n_items < GZ_IL_MAX_ITEMS; i++) {
        gz_il_item_t *it = &h->items[h->n_items++];
        it->kind = GZ_IL_K_PAYMENT_CLAIM;
        it->ch = ph[i].ch;
        it->id = ph[i].id;
        it->amount_sat = ph[i].amount_sat;
        it->deadline = ph[i].go_on_chain_by;
    }
    if (T.extra && h->n_items < GZ_IL_MAX_ITEMS) {
        gz_il_item_t *it = &h->items[h->n_items++];
        it->kind = GZ_IL_K_EXIT_STEP;
        it->amount_sat = 1234;
        it->deadline = 900;
    }
    if (T.round) h->n_round = 1;
}

static uint32_t p_unreleased(void *c)
{
    (void)c;
    return gz_pay_unreleased_in(S.payee.pay);
}

static void p_kick(void *c)
{
    (void)c;
    if (T.moment == M_STEP2_3) fire();
    if (!S.payee.crashed) (void)sp_tick(&S, &S.payee);
    if (T.moment == M_FAILBACK) fire();
}

static const gz_il_port_t PORT = {NULL, p_freeze, p_holds, p_unreleased, p_kick};

/* ---- staging ---- */

static void start(void)
{
    CHECK(sp_init(&S, ctx));
    memset(&T, 0, sizeof T);
}

/* The host stops taking anything from the payee (it withholds the removal). */
static void host_away(void)
{
    S.host.crashed = 1;
    S.host.silent = 1;
}

/* The payer pays the payee `amt`; everything settles except the payee's
 * last revoke_and_ack, so the payment is committed but not yet irrevocable
 * at the payee. */
static void stage(uint64_t amt, uint8_t req)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    CHECK(sp_invoice(&S, amt * 1000u, &inv, &why) == GZ_PAY_OK);
    S.hold_payee_revoke = 1;
    CHECK(sp_pay(&S, req, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payee.in[0].head != S.payee.in[0].tail);   /* the revoke waits */
}

/* The payment becomes irrevocable at the payee now; its engine fulfils it,
 * or fails it back, and sends that to a host that takes nothing. */
static void fire(void)
{
    if (T.fired) return;
    T.fired = 1;
    host_away();
    S.hold_payee_revoke = 0;
    while (sp_deliver(&S, &S.payee, 0) != -1) {
    }
    (void)sp_tick(&S, &S.payee);
}

/* Release (S4) batches the payee saved, and fail-backs it sent. */
static uint32_t releases(void)
{
    uint32_t i, c = 0;
    for (i = 0; i < S.payee.n_log; i++)
        if (S.payee.log[i].kind == GZ_PAY_ACT_SAVE && (S.payee.log[i].records & GZ_CHE_REC_S4)) c++;
    return c;
}
static uint32_t released_on_record(void)
{
    uint32_t i, c = 0;
    for (i = 0; i < GZ_PAY_MAX_IN; i++)
        if (S.payee.jp->in[i].used && S.payee.jp->in[i].state == GZ_PAY_IN_RELEASED) c++;
    return c;
}

/* ---- item 7 ---- */

/* The lock at moment `m`: drives the controller until it drops or waits. */
static int run_lock(gz_il_t *il, int64_t *now)
{
    int r = GZ_IL_NONE, i;
    for (i = 0; i < 400; i++) {
        r = gz_il_check(il, *now, &PORT);
        if (r == GZ_IL_DROP || il->state == GZ_IL_S_WAITING) return r;
        *now += gz_il_scaled_ms(il, GZ_IL_CHECK_MS);
    }
    return r;
}

static void moment(int m)
{
    gz_il_t il;
    int64_t now = 0;
    int r;
    uint64_t before;
    uint32_t rel0;
    start();
    T.moment = m;
    stage(X, 1);
    before = sp_bal(&S.payee, 0);
    rel0 = releases();
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    now = gz_il_due_ms(&il);
    r = run_lock(&il, &now);
    CHECK(T.fired);
    /* never locked with a released payment */
    if (r == GZ_IL_DROP) CHECK(gz_pay_holds(S.payee.pay, NULL, 0) == 0 && released_on_record() == 0);
    if (m == M_DUE || FREEZE_OFF) {
        /* released before the freeze (or with no freeze): the lock waits on
         * exactly X, with its go_on_chain_by */
        uint32_t h = 0;
        gz_pay_hold_t ph;
        CHECK(r != GZ_IL_DROP && il.state == GZ_IL_S_WAITING);
        CHECK(releases() == rel0 + 1 && released_on_record() == 1);
        CHECK(il.last.n_items == 1 && il.last.items[0].kind == GZ_IL_K_PAYMENT_CLAIM && il.last.items[0].amount_sat == X);
        CHECK(gz_pay_holds(S.payee.pay, &ph, 1) == 1);
        h = ph.h;
        CHECK(il.last.items[0].deadline == gz_pay_go_on_chain_by(h, SP_N, SP_A_, SP_B_, SP_M) && h > 0);
        CHECK(il.last.items[0].deadline == h - (SP_B_ - 1u) - (SP_N + 1u) * SP_A_ - SP_M);
    } else {
        /* frozen: failed back, no release record, X not credited; the lock
         * drops (the host's fail-back untaken: at most PREFREEZE_S, IL-D16) */
        CHECK(r == GZ_IL_DROP);
        CHECK(releases() == rel0 && released_on_record() == 0);
        CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 1);
        CHECK(gz_che_member_balance(S.payee.e[0]) == before);
        CHECK(now >= gz_il_due_ms(&il) + gz_il_scaled_ms(&il, GZ_IL_PREFREEZE_MS) - gz_il_scaled_ms(&il, GZ_IL_CHECK_MS));
    }
    sp_free(&S);
}

/* "(a) ends at h" (IL-10's mutant 3; revlbb M3): the payee released X, the
 * host withholds the removal, and the payee's tip passes go_on_chain_by(h)
 * and then h itself, the claim unconfirmed. The hold stays: the lock keeps
 * waiting on exactly X with the same deadline, and never drops (IL-4:
 * "Passing h does not end it"). */
static void claim_past_h(void)
{
    gz_il_t il;
    int64_t now = 0;
    int r, k;
    uint32_t h, by;
    gz_pay_hold_t ph;
    start();
    T.moment = M_DUE;
    stage(X, 1);
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    now = gz_il_due_ms(&il);
    r = run_lock(&il, &now);
    CHECK(T.fired && r != GZ_IL_DROP && il.state == GZ_IL_S_WAITING && released_on_record() == 1);
    CHECK(gz_pay_holds(S.payee.pay, &ph, 1) == 1);
    h = ph.h;
    by = ph.go_on_chain_by;
    CHECK(h > 0 && by < h);
    for (k = 0; k < 5; k++) {
        /* one block before go_on_chain_by, at it, one past it, at h, and past
         * h. I-2: the payee's own route is open through go_on_chain_by itself
         * (L8b with equality, fix round 2), so the date stays by there; once
         * the tip has passed it the route is closed and the date is h − A
         * (gz_pay_claim_date), never earlier: the item stays until its
         * outcome is settled */
        sp_set_tip(&S, k == 0 ? by - 1u : k == 1 ? by : k == 2 ? by + 1u : k == 3 ? h : h + 1u);
        if (!S.payee.crashed) (void)sp_tick(&S, &S.payee);
        now += gz_il_scaled_ms(&il, GZ_IL_CHECK_MS);
        r = gz_il_check(&il, now, &PORT);
        CHECK(r != GZ_IL_DROP && il.state == GZ_IL_S_WAITING);
        CHECK(il.last.n_items == 1 && il.last.items[0].kind == GZ_IL_K_PAYMENT_CLAIM);
        CHECK(il.last.items[0].amount_sat == X && il.last.items[0].deadline == (k <= 1 ? by : h - SP_A_));
        CHECK(gz_pay_holds(S.payee.pay, NULL, 0) == 1 && released_on_record() == 1);
    }
    sp_free(&S);
}

static void item7_moments(void)
{
    moment(M_DUE);
    moment(M_STEP1_2);
    moment(M_STEP2_3);
    moment(M_FAILBACK);
    moment(M_STEP3_4);
}

/* Item 7, the manual lock's held_for_signing wait: the payment arrives
 * during the round wait; it is failed back (frozen), and the lock drops
 * after the round. With no freeze it is released, and the lock is not done. */
static void item7_manual_round(void)
{
    gz_il_t il;
    gz_il_holds_t out;
    int r, i;
    int64_t now = 10;
    start();
    stage(X, 1);
    T.round = 1;
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, now, &PORT, &out) == GZ_IL_HELD_FOR_SIGNING);
    fire();   /* during the wait */
    T.round = 0;
    r = GZ_IL_NONE;
    for (i = 0; i < 400 && r == GZ_IL_NONE; i++) {
        now += 3;
        r = gz_il_check(&il, now, &PORT);
    }
    if (FREEZE_OFF) {
        CHECK(r == GZ_IL_LOCK_NOT_DONE && released_on_record() == 1);
        CHECK(il.last.n_items == 1 && il.last.items[0].amount_sat == X);
    } else {
        CHECK(r == GZ_IL_DROP && released_on_record() == 0);
        CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 1);
    }
    sp_free(&S);
}

/* Item 7, the reconnection moment: during a wait held by another item, the
 * host's connection drops and comes back. A secret released before the
 * freeze is sent again with no new release record; an add the host sends
 * again after the reconnection is failed back and not credited; the wallet
 * is still waiting. */
static void item7_reconnect(void)
{
    gz_il_t il;
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    int64_t now;
    uint32_t rel, fulfils;
    uint64_t bal;
    start();
    T.extra = 1;   /* the other item */
    stage(X, 1);
    fire();        /* X released before the freeze; the host takes nothing */
    CHECK(released_on_record() == 1);
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    now = gz_il_due_ms(&il);
    CHECK(gz_il_check(&il, now, &PORT) == GZ_IL_END_SESSIONS && il.state == GZ_IL_S_WAITING);
    rel = releases();
    fulfils = sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL);
    /* a second payment Y: the host adds it, the payee gets nothing yet */
    S.host.crashed = 0;
    S.host.silent = 0;
    S.host.in[SP_B].head = S.host.in[SP_B].tail;   /* what the payee sent is lost */
    CHECK(sp_invoice(&S, (uint64_t)W * 1000u, &inv, &why) == GZ_PAY_OK);
    S.payee.crashed = 1;
    S.payee.silent = 1;
    CHECK(sp_pay(&S, 2, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* the connection drops and comes back: the host sends its add again */
    S.payee.crashed = 0;
    S.payee.silent = 0;
    bal = gz_che_member_balance(S.payee.e[0]);
    CHECK(sp_reconnect(&S, &S.payee, 0));
    CHECK(sp_sync(&S) == 0);
    now += 3;
    (void)gz_il_check(&il, now, &PORT);
    CHECK(sp_sync(&S) == 0);
    /* X: its fulfil sent again */
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) > fulfils);
    if (FREEZE_OFF) {
        /* the loss: Y's secret released during the wait, a new hold */
        CHECK(releases() == rel + 1);
        CHECK(gz_che_member_balance(S.payee.e[0]) == bal + X + W);
    } else {
        /* no new release record; Y failed back, not credited (X is credited
         * now that the host took the fulfil sent again) */
        CHECK(releases() == rel);
        CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) >= 1);
        CHECK(gz_che_member_balance(S.payee.e[0]) == bal + X);
    }
    /* still waiting, on the other item */
    now += 3;
    CHECK(gz_il_check(&il, now, &PORT) == GZ_IL_NONE && il.state == GZ_IL_S_WAITING);
    CHECK(il.last.n_items >= 1 && il.last.items[il.last.n_items - 1].kind == GZ_IL_K_EXIT_STEP);
    sp_free(&S);
}

/* ---- item 8: a payment committed just before the freeze, not fulfilled
 * (held for a copy's acknowledgement), is failed back promptly while a
 * round keeps the lock waiting ---- */
static void item8(void)
{
    gz_il_t il;
    gz_che_env_t env;
    int64_t now, freeze_at;
    uint64_t bal;
    int i;
    start();
    T.round = 1;
    bal = gz_che_member_balance(S.payee.e[0]);
    stage(Z, 1);
    /* the copy lags: the fulfil of Z waits (L9) */
    env = S.payee.e[0]->env;
    env.copy_through = GZ_CHE_NONE;
    gz_che_set_env(S.payee.e[0], &env);
    S.hold_payee_revoke = 0;
    CHECK(sp_sync(&S) == 0);
    CHECK(gz_pay_unreleased_in(S.payee.pay) == 1 && released_on_record() == 0);
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    now = gz_il_due_ms(&il);
    freeze_at = now;
    CHECK(gz_il_check(&il, now, &PORT) == GZ_IL_END_SESSIONS);
    for (i = 0; i < 100 && gz_pay_unreleased_in(S.payee.pay); i++) {
        CHECK(sp_sync(&S) == 0);
        now += 3;
        (void)gz_il_check(&il, now, &PORT);
    }
    if (FREEZE_OFF) {
        /* the loss (revlockb M2-1): Z stays committed and unanswered through
         * the wait, until the host must go on chain for it */
        CHECK(gz_pay_unreleased_in(S.payee.pay) == 1 && sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 0);
        sp_free(&S);
        return;
    }
    /* the fail-back taken within PREFREEZE_S scaled */
    CHECK(gz_pay_unreleased_in(S.payee.pay) == 0);
    CHECK(now - freeze_at <= gz_il_scaled_ms(&il, GZ_IL_PREFREEZE_MS));
    CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 1);
    CHECK(released_on_record() == 0 && releases() == 0);
    CHECK(gz_che_member_balance(S.payee.e[0]) == bal);
    /* waiting with only the round */
    CHECK(il.state == GZ_IL_S_WAITING && il.last.n_items == 0 && il.last.n_round == 1);
    sp_free(&S);
}

/* ---- item 9: a refused manual lock lifts the freeze ---- */
static void item9(void)
{
    gz_il_t il;
    gz_il_holds_t out;
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    uint64_t bal;
    start();
    T.extra = 1;   /* a deadline-bound action: refused before Q11 */
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &PORT, &out) == GZ_IL_REFUSE_DEADLINE);
    CHECK(out.n_items == 1 && gz_il_amount(&out) == 1234 && gz_il_earliest(&out) == 900);
    CHECK(!S.payee.pay->frozen && strcmp(gz_il_state_name(&il), "waiting") != 0);
    bal = gz_che_member_balance(S.payee.e[0]);
    CHECK(sp_invoice(&S, (uint64_t)W * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_pay(&S, 3, &inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    /* W fulfilled and credited; no fail-back */
    CHECK(gz_che_member_balance(S.payee.e[0]) == bal + W);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 0);
    sp_free(&S);
}

/* ---- both freezes at once (D-235-merge-1; revlba, revlbb): CN-18's keep runs
 * ahead of the idle lock's freeze. The payee's gate fails at the release of
 * an incoming payment of X (the balance held: its channel freezes), and the
 * idle lock becomes due at that same moment. The payment is kept for the
 * claim on chain (one release record, the invoice with it): never failed
 * back, never sent to the host. The kept payment holds the lock (H3 a), so
 * the lock waits on exactly X instead of firing; once the claim is settled
 * on chain, the lock fires. In the freeze's rule-off build the same holds:
 * the keep is CN-18's, not the freeze's. ---- */
static int gate_bad;
static int lock_gate(void *c, uint64_t owed_held, uint64_t owed_new)
{
    (void)c;
    (void)owed_held;
    (void)owed_new;
    if (!gate_bad) return 1;
    gz_pay_freeze(S.payee.pay, 1);   /* the idle lock due now: both freezes on at once */
    return GZ_CHE_GATE_FAILED;
}

static void both_freezes(void)
{
    gz_il_t il;
    gz_chcl_due_t d[4];
    const gz_pay_outp_t *o;
    int64_t now;
    int r = GZ_IL_NONE, i, due = 0, waited = 0;
    uint32_t sv, kept = 0, sent = 0, k;
    start();
    S.payee.e[0]->cfg.gate = lock_gate;
    S.payee.ccfg[0].gate = lock_gate;
    gate_bad = 0;
    stage(X, 1);
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    sv = S.payee.n_log;
    gate_bad = 1;
    fire();   /* irrevocable at the payee: its release meets the failed gate */
    for (k = 0; k < 8; k++)
        if (!S.payee.crashed) (void)sp_tick(&S, &S.payee);
    CHECK(gz_che_frozen(S.payee.e[0]) && S.payee.pay->frozen);
    /* kept: one release record with the invoice; no fulfil, no fail sent */
    for (k = sv; k < S.payee.n_log; k++) {
        const sp_log_t *l = &S.payee.log[k];
        if (l->kind == GZ_PAY_ACT_SEND && (l->type == GZ_CHE_MSG_FULFILL || l->type == GZ_CHE_MSG_FAIL)) sent++;
        if (l->kind == GZ_PAY_ACT_SAVE && (l->records & GZ_CHE_REC_S4) && (l->records & GZ_PAY_REC_PAYMENT_IN)) kept++;
    }
    CHECK(kept == 1 && sent == 0 && released_on_record() == 1);
    CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 0);
    CHECK(gz_chcl_released(S.payee.e[0], 0, d, 4, &due) == 1 && d[0].amount == X);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_PENDING && !o->has_preimage);   /* the host was never told */
    /* the lock is due: it waits on the kept payment, and never fires */
    now = gz_il_due_ms(&il);
    for (i = 0; i < 400; i++) {
        r = gz_il_check(&il, now, &PORT);
        CHECK(r != GZ_IL_DROP);
        if (r == GZ_IL_DROP) break;
        if (il.state == GZ_IL_S_WAITING) waited++;
        now += gz_il_scaled_ms(&il, GZ_IL_CHECK_MS);
    }
    CHECK(waited > 0 && il.state == GZ_IL_S_WAITING);
    CHECK(il.last.n_items == 1 && il.last.items[0].kind == GZ_IL_K_PAYMENT_CLAIM && il.last.items[0].amount_sat == X);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 0 && sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(released_on_record() == 1);
    /* the claim settled on chain: the lock fires */
    T.settled = 1;
    for (i = 0; i < 400 && r != GZ_IL_DROP; i++) {
        now += gz_il_scaled_ms(&il, GZ_IL_CHECK_MS);
        r = gz_il_check(&il, now, &PORT);
    }
    CHECK(r == GZ_IL_DROP);
    sp_free(&S);
}

/* ---- CN-18 already on when the payment becomes irrevocable (D-235-merge-1;
 * qrmerge M-1). both_freezes freezes the channel inside the release, after
 * the payee has passed the idle lock's check, so it never reaches the order
 * of the two blocks in pay_payee_step. Here the payee restarts with its gate
 * failed (RULE-CH:CN18_START: frozen from the start) while an incoming
 * payment of X is committed but not yet irrevocable. The idle lock becomes
 * due, and at its freeze the payment becomes irrevocable: the payee's engine
 * meets it on a channel CN-18 froze earlier, with the lock's freeze on.
 * CN-18's keep runs first: X is kept (one release record with the invoice),
 * never failed back or sent to the host, and the lock waits on exactly X,
 * with the claim's deadline, and never fires while it is pending. With the
 * blocks swapped (deep-checks il-cn18-order), the lock's fail-back takes it,
 * the frozen channel refuses the fail, X is neither kept nor answered, and
 * the lock fires with no hold for it. In the freeze's rule-off build the
 * same holds: the keep is CN-18's. ---- */
static void cn18_first(void)
{
    gz_il_t il;
    gz_pay_hold_t ph;
    const gz_pay_outp_t *o;
    int64_t now;
    int r, i;
    uint32_t sv, kept = 0, sent = 0, k;
    start();
    stage(X, 1);
    /* the payee crashes and starts again from its last batch, its factory
     * failing the gate with a balance held: frozen before the payment is
     * irrevocable; the host's revoke_and_ack sent again is still held */
    S.payee.crashed = 1;
    S.payee.ccfg[0].gate_failed = 1;
    CHECK(sp_restart(&S, &S.payee));
    CHECK(gz_che_frozen(S.payee.e[0]));
    CHECK(sp_sync(&S) == 0);
    CHECK(S.payee.in[0].head != S.payee.in[0].tail);   /* the revoke waits */
    CHECK(released_on_record() == 0 && !S.payee.pay->frozen);
    sv = S.payee.n_log;
    /* the lock becomes due; at its freeze the payment becomes irrevocable */
    T.moment = M_STEP1_2;
    gz_il_init(&il, 900, DIV);
    gz_il_unlocked(&il, 0);
    now = gz_il_due_ms(&il);
    r = run_lock(&il, &now);
    CHECK(T.fired && S.payee.pay->frozen && gz_che_frozen(S.payee.e[0]));
    /* kept: one release record with the invoice; no fulfil, no fail sent */
    for (k = sv; k < S.payee.n_log; k++) {
        const sp_log_t *l = &S.payee.log[k];
        if (l->kind == GZ_PAY_ACT_SEND && (l->type == GZ_CHE_MSG_FULFILL || l->type == GZ_CHE_MSG_FAIL)) sent++;
        if (l->kind == GZ_PAY_ACT_SAVE && (l->records & GZ_CHE_REC_S4) && (l->records & GZ_PAY_REC_PAYMENT_IN)) kept++;
    }
    CHECK(kept == 1 && sent == 0 && released_on_record() == 1);
    CHECK(gz_pay_unreleased_in(S.payee.pay) == 0);
    CHECK(sp_fails_with(&S.payee, 0, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_PENDING && !o->has_preimage);   /* the host was never told */
    /* the lock waits on the kept payment, with the claim's deadline */
    CHECK(r != GZ_IL_DROP && il.state == GZ_IL_S_WAITING);
    CHECK(gz_pay_holds(S.payee.pay, &ph, 1) == 1 && ph.h > 0 && ph.amount_sat == X);
    CHECK(ph.go_on_chain_by == gz_pay_go_on_chain_by(ph.h, SP_N, SP_A_, SP_B_, SP_M));
    CHECK(il.last.n_items == 1 && il.last.items[0].kind == GZ_IL_K_PAYMENT_CLAIM);
    CHECK(il.last.items[0].amount_sat == X && il.last.items[0].deadline == ph.go_on_chain_by);
    /* and never fires while it is pending */
    for (i = 0; i < 400; i++) {
        now += gz_il_scaled_ms(&il, GZ_IL_CHECK_MS);
        r = gz_il_check(&il, now, &PORT);
        if (r == GZ_IL_DROP) break;
    }
    CHECK(r != GZ_IL_DROP && il.state == GZ_IL_S_WAITING);
    CHECK(il.last.n_items == 1 && il.last.items[0].amount_sat == X && il.last.items[0].deadline == ph.go_on_chain_by);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 0 && sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(released_on_record() == 1);
    sp_free(&S);
}

/* While frozen the payee's engine offers nothing (IL-5 step 1). */
static void no_outgoing(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0;
    start();
    CHECK(sp_invoice(&S, (uint64_t)W * 1000u, &inv, &why) == GZ_PAY_OK);
    gz_pay_freeze(S.payer.pay, 1);
    CHECK(sp_pay(&S, 4, &inv, 1000000, &why) == (FREEZE_OFF ? GZ_PAY_OK : GZ_PAY_E_REFUSED));
    if (!FREEZE_OFF) CHECK(why == GZ_PAY_WHY_LOCKING && sp_sent(&S.payer, 0, GZ_CHE_MSG_ADD) == 0);
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    RUN_COUNTED(item7_moments);
    RUN_COUNTED(claim_past_h);
    RUN_COUNTED(item7_manual_round);
    RUN_COUNTED(item7_reconnect);
    RUN_COUNTED(item8);
    RUN_COUNTED(item9);
    RUN_COUNTED(no_outgoing);
    RUN_COUNTED(both_freezes);
    RUN_COUNTED(cn18_first);
    secp256k1_context_destroy(ctx);
    return check_done();
}

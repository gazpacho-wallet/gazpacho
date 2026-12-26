/* The member's leaving, wired (core/node/leave.c; docs/SLICE-3-PLAN.md 7.2,
 * 7.3; piece S3-4): what the node asks the two pure cores for one channel,
 * with the plan's amounts and dates.
 *
 *   test_node_leave            the outcome tests
 *   test_node_leave hostile    the host's hostile moves (THREAT-MODEL-2 HH-19,
 *                              HH-20, as the wiring sees them)
 *
 * Amounts as tests/regtest/request_regtest.py and drain_regtest.py: a member
 * balance of 1,000 sat, at or below UNPROTECTED_MAX. */
#include "leave.h"
#include "gazpacho/exit_force.h"
#include "../check.h"
#include <string.h>

/* The plan: E = 2000, a path of 4 tree steps (d = 2), signet's constants.
 * host_force_by = E - (B - 1) - (n_tree + 1) * A - M_host = 2000 - 2 - 30 - 8;
 * close_ask_by = host_force_by - M_lag. */
#define E_ 2000u
#define FORCE_BY 1960u
#define ASK_BY 1958u
#define TIP 1000u
#define BAL 1000u
#define WAIT_VALUE 900u
#define INTERVAL 121u      /* W - B - A - M = 144 - 3 - 6 - 14 */
#define ANSWER 152u        /* CLOSE_ANSWER_BLOCKS + M_lag + M_safe */

static const uint8_t TX_A[32] = {0xa1}, TX_B[32] = {0xb2};

static void facts(gz_lv_facts_t *f)
{
    memset(f, 0, sizeof *f);
    f->tip = TIP;
    f->now_ms = 5000;
    f->have_plan = 1;
    f->end_height = E_;
    f->n_tree = 4;
    f->n_missing = 5;
    f->wait_value = WAIT_VALUE;
    f->own_sat = BAL;
    f->host_sat = BAL;
    f->live = 1;
    f->armed = 1;
    f->interval = INTERVAL;
    f->bury = 6;
    f->A = 6;
    f->B = 3;
    f->M_host = 8;
}

/* A request saved at TIP and first sent at TIP + 1. */
static void sent(gz_lv_t *lv, gz_lv_facts_t *f)
{
    memset(lv, 0, sizeof *lv);
    facts(f);
    CHECK(gz_lv_ask(lv, f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    f->tip = TIP + 1;
    CHECK(gz_lv_send(lv, f) == GZ_LV_SEND_SAVE_FIRST);
}

/* 7.2 rule 4: the dates are the member's own plan's. */
static void leave_dates(void)
{
    gz_lv_facts_t f;
    uint32_t fb = 0, ab = 0;
    facts(&f);
    CHECK(gz_lv_dates(&f, &fb, &ab) == 1 && fb == FORCE_BY && ab == ASK_BY);
    f.A = 7;   /* the plan's own allowance moves every date: 2000 - 2 - 35 - 8 */
    CHECK(gz_lv_dates(&f, &fb, &ab) == 1 && fb == 1955u && ab == 1953u);   /* Kills lv-dates-plan-a. */
    f.A = 6;
    f.n_tree = 3;   /* a shorter path: 2000 - 2 - 24 - 8 */
    CHECK(gz_lv_dates(&f, &fb, &ab) == 1 && fb == 1966u && ab == 1964u);
    f.n_tree = 4;
    f.M_host = 9;
    CHECK(gz_lv_dates(&f, &fb, &ab) == 1 && fb == 1959u);   /* Kills lv-dates-m-host. */
    f.M_host = 8;
    f.B = 4;
    CHECK(gz_lv_dates(&f, &fb, &ab) == 1 && fb == 1959u);   /* Kills lv-dates-b. */
    f.B = 3;
    fb = ab = 7;
    f.have_plan = 0;
    CHECK(gz_lv_dates(&f, &fb, &ab) == 0 && fb == 7 && ab == 7);   /* Kills lv-dates-no-plan. */
    f.have_plan = 1;
    f.end_height = 0;
    CHECK(gz_lv_dates(&f, &fb, &ab) == 0);
    f.end_height = E_;
    f.n_tree = 0;
    CHECK(gz_lv_dates(&f, &fb, &ab) == 0);
    f.n_tree = 4;
    f.end_height = 30;   /* a date would wrap */
    CHECK(gz_lv_dates(&f, &fb, &ab) == 0);
    CHECK(gz_lv_dates(NULL, &fb, &ab) == 0);
}

/* 7.2 rule 1: accepted only with the request in q, to be saved first;
 * T_req is the tip of the save and never moves. */
static void leave_ask_saves(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    CHECK(!gz_lv_frozen(&lv));
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    CHECK(lv.q.saved == 1 && lv.q.t_req == TIP && lv.q.origin == GZ_XQ_PERSON && !lv.q.delivered);
    CHECK(gz_lv_frozen(&lv));   /* Kills lv-frozen-never. */
    CHECK(!gz_lv_waiting(&lv));
    f.tip = TIP + 50;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_HELD);
    CHECK(lv.q.t_req == TIP);
    f.tip = ASK_BY + 10;   /* held is held, also after the last date */
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_HELD && lv.q.t_req == TIP);
    CHECK(gz_lv_ask(NULL, &f, GZ_XQ_PERSON) == GZ_LV_ASK_BAD);
    CHECK(gz_lv_ask(&lv, NULL, GZ_XQ_PERSON) == GZ_LV_ASK_BAD);
    CHECK(gz_lv_ask(&lv, &f, 3) == GZ_LV_ASK_BAD);
}

/* S3-T6: at close_ask_by accepted, one block later refused, nothing saved,
 * nothing sent, the channel works again. */
static void leave_ask_late(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.tip = ASK_BY + 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_LATE);
    CHECK(!lv.q.saved && !lv.q.delivered && lv.q.t_req == 0);
    CHECK(!gz_lv_frozen(&lv) && !gz_lv_waiting(&lv));
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);
    f.tip = ASK_BY;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT && lv.q.t_req == ASK_BY);
}

/* The other refusals: nothing saved, the channel given back. */
static void leave_ask_refused(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_sat = f.host_sat = 0;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_NO_STAKE && !lv.q.saved && !gz_lv_frozen(&lv));
    f.host_sat = 1;   /* a balance on either commitment is a stake */
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);   /* Kills lv-stake-host-side. */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.close_held = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_CLOSE_HELD && !lv.q.saved && !gz_lv_frozen(&lv));
    facts(&f);
    f.have_plan = 0;   /* no plan, no date: fail closed */
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_NO_PLAN && !lv.q.saved && !gz_lv_frozen(&lv));   /* Kills lv-ask-no-plan. */
    facts(&f);
    f.tip = 0;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_NO_TIP && !lv.q.saved && !gz_lv_frozen(&lv));   /* Kills lv-ask-no-tip. */
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);
}

/* 7.2 rule 3: the pre-freeze. Frozen from the first call; the wait is the
 * node's clock since that call and never passes PREFREEZE_S. */
static void leave_prefreeze(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_htlcs = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    CHECK(gz_lv_frozen(&lv) && gz_lv_waiting(&lv) && !lv.q.saved);
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);   /* nothing is sent before the save */
    f.now_ms = 5000 + 59999;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT && !lv.q.saved);   /* Kills lv-wait-unit. */
    f.now_ms = 5000 + 60000;
    f.tip = TIP + 2;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);   /* Kills lv-wait-restarts. */
    CHECK(lv.q.saved && lv.q.t_req == TIP + 2 && !gz_lv_waiting(&lv) && gz_lv_frozen(&lv));

    /* the payments settle first: saved at once */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.pending = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);   /* Kills lv-in-flight-pending. */
    f.pending = 0;
    f.now_ms = 5000 + 1000;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT && lv.q.t_req == TIP);

    /* a clock that went back ends the wait: it can only end sooner */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.host_htlcs = 2;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    f.now_ms = 4999;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);   /* Kills lv-wait-clock-back. */

    /* the wait counts from the FIRST call, whatever the later calls */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_htlcs = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    f.now_ms = 5000 + 40000;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    f.now_ms = 5000 + 60000;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);

    /* too late while it waited: refused, and the channel works again */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_htlcs = 1;
    f.tip = ASK_BY;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT && gz_lv_frozen(&lv));
    f.tip = ASK_BY + 1;
    f.now_ms = 5000 + 30000;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_LATE);
    CHECK(!gz_lv_frozen(&lv) && !gz_lv_waiting(&lv) && !lv.q.saved);
    /* the tip lost while it waited (the chain view gone): the wiring's own refusal, which the core never
     * sees, gives the channel back too. Kills lv-give-back-stays-frozen. */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_htlcs = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT && gz_lv_frozen(&lv));
    f.tip = 0;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_NO_TIP);
    CHECK(!gz_lv_frozen(&lv) && !gz_lv_waiting(&lv) && !lv.q.saved);
}

/* 7.2 rules 1 and 2: the send. Nothing on a connection that is not live;
 * the first send holds T_sent to be saved first; once per connection. */
static void leave_send(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);   /* no request */
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    f.live = 0;
    f.tip = TIP + 3;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE && !lv.q.delivered && lv.q.t_sent == 0);   /* S3-T4b */   /* Kills lv-send-not-live. */
    f.live = 1;
    f.tip = 0;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE && !lv.q.delivered);   /* Kills lv-send-no-tip. */
    f.tip = TIP + 5;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_SAVE_FIRST);
    CHECK(lv.q.delivered == 1 && lv.q.t_sent == TIP + 5 && lv.q.t_req == TIP);
    f.tip = TIP + 6;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);   /* once per connection */   /* Kills lv-send-every-event. */
    gz_lv_link_down(&lv);
    f.live = 0;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);
    f.live = 1;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NOW && lv.q.t_sent == TIP + 5);   /* Kills lv-link-down-keeps. */
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);
    gz_lv_link_down(NULL);
    CHECK(gz_lv_send(NULL, &f) == GZ_LV_SEND_NONE && gz_lv_send(&lv, NULL) == GZ_LV_SEND_NONE);
}

/* S3-T7's kill points: what the journal holds comes back as it was. */
static void leave_reload(void)
{
    gz_lv_t lv, back;
    gz_lv_facts_t f;
    /* K-M2: killed after request_saved, before any send */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    memset(&back, 0, sizeof back);
    gz_lv_reload(&back, &lv.q);
    CHECK(back.q.saved && back.q.t_req == TIP && !back.q.delivered && back.q.t_sent == 0);
    CHECK(gz_lv_frozen(&back) && !gz_lv_waiting(&back));
    f.tip = TIP + 9;
    CHECK(gz_lv_ask(&back, &f, GZ_XQ_PERSON) == GZ_LV_ASK_HELD && back.q.t_req == TIP);
    CHECK(gz_lv_send(&back, &f) == GZ_LV_SEND_SAVE_FIRST && back.q.t_sent == TIP + 9);
    /* K-M3: killed after request_delivered; sent again on the new connection, T_sent unchanged */
    lv = back;
    memset(&back, 0, sizeof back);
    gz_lv_reload(&back, &lv.q);
    f.tip = TIP + 20;
    CHECK(back.q.delivered && back.q.t_sent == TIP + 9 && back.q.t_req == TIP);   /* Kills lv-reload-t-sent. */
    CHECK(gz_lv_send(&back, &f) == GZ_LV_SEND_NOW && back.q.t_sent == TIP + 9);
    /* K-M1: killed during the pre-freeze wait: it is this run's only, nothing of it comes back, the channel
     * works again */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_htlcs = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    gz_lv_reload(&lv, NULL);
    CHECK(!gz_lv_frozen(&lv) && !gz_lv_waiting(&lv) && !lv.q.saved);
    gz_lv_reload(NULL, NULL);
}

/* 7.2 rule 5: every spend of the channel output through the core. */
static void leave_classify(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    /* the host commitment the member last co-signed, confirmed: the answer, with the co-signed amounts */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 0, TX_A) == GZ_XQ_END_OPEN && !lv.q.ended);   /* Kills lv-cosigned-never. */
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A) == GZ_XQ_END_ANSWERED);
    CHECK(lv.q.ended && lv.q.end == GZ_XQ_END_ANSWERED && lv.q.end_height == f.tip);
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NONE);
    /* the one before it, its revocation still owed: co-signed and not revoked, also an answer */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_PREVIOUS, 2, TX_A) == GZ_XQ_END_ANSWERED);
    /* a revoked one: never an answer */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 1, TX_A) == GZ_XQ_END_REVOKED);   /* Kills lv-revoked-as-answer. */
    /* its own */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OWN, 1, TX_A) == GZ_XQ_END_OWN);
    /* a payout */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_PAYOUT, 1, TX_A) == GZ_XQ_END_PAYOUT);
    /* a transaction its records do not know: refused while unconfirmed, unexplained once confirmed */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 0, TX_A) == GZ_XQ_END_REFUSED && !lv.q.ended);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 1, TX_A) == GZ_XQ_END_UNEXPLAINED && lv.q.ended);
    /* without a request the spend is still kept for the duty */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 4, TX_A);
    CHECK(lv.sp == GZ_LV_SP_HOST_CURRENT && lv.sp_conf == 4 && memcmp(lv.sp_txid, TX_A, 32) == 0);
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ENDED && !lv.q.saved);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, NULL) == GZ_XQ_END_OPEN);
    CHECK(gz_lv_spent(NULL, &f, GZ_LV_SP_NONE, 0, NULL) == GZ_XQ_END_OPEN);
}

/* S3-R7, S3-T4: close_answer_due and close_unanswered with its offer. */
static void leave_unanswered(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.request == GZ_LV_REQ_NONE && v.answer_due == 0 && !v.offer.raised && v.t_req == 0 && v.t_sent == 0);
    CHECK(v.may_ask == 1 && v.ask_by == ASK_BY && v.end_height == E_);
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    f.live = 0;
    f.tip = TIP + 400;   /* S3-T4b: saved while unreachable: no date, no trigger, however long */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.request == GZ_LV_REQ_SAVED && v.t_req == TIP && v.answer_due == 0 && !v.offer.raised);
    CHECK(v.may_ask == 0 && v.ask_why == GZ_LV_ASK_HELD);
    f.live = 1;
    f.tip = TIP + 1;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_SAVE_FIRST);
    f.tip = TIP + 1 + ANSWER;   /* at the due height: not yet */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.request == GZ_LV_REQ_SENT && v.t_sent == TIP + 1 && v.answer_due == TIP + 1 + ANSWER);
    CHECK(!v.offer.raised);
    f.tip = TIP + 1 + ANSWER + 1;   /* one block later: raised, with both options and their amounts */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.offer.raised == 1 && v.offer.leave_now == 1 && v.offer.wait == 1);
    CHECK(v.offer.leave_value == BAL && v.offer.wait_value == WAIT_VALUE && v.offer.due == TIP + 1 + ANSWER);   /* Kills lv-offer-wait-value. */
    /* the amounts are the member's own: its own commitment's balance, the payout that applies */
    f.own_sat = 777;
    f.wait_value = 555;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.offer.leave_value == 777 && v.offer.wait_value == 555);   /* Kills lv-offer-host-balance. */
    /* an unconfirmed spend does not take the balance out of the factory; a confirmed one does */
    facts(&f);
    f.tip = TIP + 1 + ANSWER + 1;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 0, TX_B);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.offer.raised == 1 && v.offer.leave_now == 1);   /* Kills lv-inside-mempool. */
    /* the answer confirmed: ended, no trigger */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.request == GZ_LV_REQ_ENDED && v.ended_how == GZ_XQ_END_ANSWERED && !v.offer.raised);
    gz_lv_view(NULL, &f, &v);
    CHECK(v.request == 0 && v.may_ask == 0);
    gz_lv_view(&lv, &f, NULL);
}

/* S3-R3: the offer on the screen is what a request would be answered. */
static void leave_offer(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_htlcs = 1;   /* payments in flight do not hide the offer: asking starts the wait */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.may_ask == 1);   /* Kills lv-offer-hidden-in-flight. */
    CHECK(!gz_lv_frozen(&lv) && !gz_lv_waiting(&lv));   /* looking changes nothing */
    f.tip = ASK_BY + 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.may_ask == 0 && v.ask_why == GZ_LV_ASK_LATE && v.ask_by == ASK_BY);
    facts(&f);
    f.own_sat = f.host_sat = 0;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.may_ask == 0 && v.ask_why == GZ_LV_ASK_NO_STAKE);
    facts(&f);
    f.have_plan = 0;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.may_ask == 0 && v.ask_why == GZ_LV_ASK_NO_PLAN && v.ask_by == 0 && v.end_height == 0);
    facts(&f);
    f.own_htlcs = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.request == GZ_LV_REQ_FREEZING);
}

/* 7.3 rules 1 and 2, S3-T9: the drained state from the member's own
 * records; only the date is dropped. */
static void leave_drained(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty_known == 1 && v.duty.drained == 0 && v.duty.penalty_duty == 1);
    CHECK(v.duty.watch_by == TIP + INTERVAL && v.duty.not_owed == 0 && v.duty.payout_at_e == WAIT_VALUE);   /* Kills lv-payout-at-e-dropped. */
    f.own_sat = f.host_sat = 0;   /* paid out, both commitments, nothing on them, nothing under way */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.drained == 1 && v.duty.penalty_duty == 0 && v.duty.watch_by == 0 && v.duty.not_owed == 1);
    CHECK(v.duty.payout_watch == 1 && v.duty.keep_copies == 1 && v.duty.payout_at_e == WAIT_VALUE);
    /* each fact alone keeps the duty */
    f.own_sat = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(!v.duty.drained && v.duty.watch_by == TIP + INTERVAL);   /* Kills lv-own-balance-dropped. */
    f.own_sat = 0;
    f.host_sat = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(!v.duty.drained && v.duty.penalty_duty);   /* Kills lv-host-balance-dropped. */
    f.host_sat = 0;
    f.own_htlcs = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(!v.duty.drained);   /* Kills lv-own-htlcs-dropped. */
    f.own_htlcs = 0;
    f.host_htlcs = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(!v.duty.drained);   /* Kills lv-host-htlcs-dropped. */
    f.host_htlcs = 0;
    f.pending = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(!v.duty.drained);
    f.pending = 0;
    f.restored = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(!v.duty.drained && v.duty.penalty_duty);   /* Kills lv-restored-dropped. */
    f.restored = 0;
    f.interval = 0;   /* the core refuses its input: nothing is known, nothing is dropped */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty_known == 0);
}

/* 7.3 rule 3, S3-T10: the watch is back before any credit; a frozen
 * channel takes no new payment in. */
static void leave_hold(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_xd_credit_t why;
    gz_xd_tower_t tw[2];
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_sat = f.host_sat = 0;   /* drained: the payment offered is the update under way, so the duty is back */
    why = GZ_XD_CREDIT_ARGUMENT;
    CHECK(gz_lv_hold(&lv, &f, &why) == 0 && why == GZ_XD_CREDIT_YES);   /* Kills lv-credit-not-pending. */
    CHECK(gz_lv_credit(&lv, &f) == GZ_XD_CREDIT_YES);
    f.armed = 0;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_UNARMED);   /* Kills lv-credit-unarmed. Kills lv-hold-release-off. */
    f.armed = 1;
    /* towers: needs one working tower of two; one that acknowledged every blob */
    memset(tw, 0, sizeof tw);
    tw[0].counts = 1;
    tw[0].blobs = 3;
    tw[0].acked = 2;
    tw[0].retain_until = TIP + 1000;
    f.towers = tw;
    f.n_towers = 1;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_NO_TOWER);   /* Kills lv-towers-dropped. */
    tw[1].counts = 1;
    tw[1].blobs = 3;
    tw[1].acked = 3;
    tw[1].retain_until = TIP + 1000;
    f.n_towers = 2;
    CHECK(gz_lv_hold(&lv, &f, &why) == 0 && why == GZ_XD_CREDIT_YES);
    tw[1].counts = 0;   /* stopped counting */
    CHECK(gz_lv_hold(&lv, &f, &why) != 0 && why == GZ_XD_CREDIT_NO_TOWER);
    f.towers = NULL;
    f.n_towers = 0;
    f.factory_ended = 1;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_CLOSED);
    /* the factory ended beside a spend the member's records do not explain: closed is the answer (the core
     * alone would say "unexplained"; no credit either way) */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 0, TX_A);
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_CLOSED);   /* Kills lv-factory-ended-credit. */
    f.factory_ended = 0;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_UNEXPLAINED);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    /* a spend of the channel output, buried or not: no credit */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 0, TX_A);
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_CLOSED);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(gz_lv_hold(&lv, &f, &why) == 0);
    /* the pre-freeze and a saved request: no new payment, those in flight still settle */
    facts(&f);
    f.own_htlcs = 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_WAIT);
    CHECK(gz_lv_hold(&lv, &f, &why) == GZ_LV_HOLD_NEW && why == GZ_XD_CREDIT_YES);   /* Kills lv-hold-not-frozen. */
    f.own_htlcs = 0;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    /* saved: the channel signs nothing more, so nothing is released either; the gate itself says so (audit
     * fab-s3, #399 L3; before fix round 1 this was GZ_LV_HOLD_NEW alone, with the engine stopped beside it) */
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_CLOSING);   /* Kills lv-closing-credit. */
    /* the journal's on-chain mark: closed, whatever else holds. Kills lv-on-chain-credit. */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    CHECK(gz_lv_hold(&lv, &f, &why) == 0 && why == GZ_XD_CREDIT_YES);
    f.on_chain = 1;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_CLOSED);
    f.armed = 0;
    CHECK(gz_lv_credit(&lv, &f) == GZ_XD_CREDIT_CLOSED);
    f.on_chain = 0;
    f.armed = 1;
    /* a restored wallet: never credited, armed and covered or not. Kills lv-restored-dropped. */
    f.restored = 1;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_RESTORED);
    f.restored = 0;
    CHECK(gz_lv_hold(NULL, &f, &why) != 0);
    CHECK(gz_lv_credit(NULL, &f) == GZ_XD_CREDIT_ARGUMENT && gz_lv_credit(&lv, NULL) == GZ_XD_CREDIT_ARGUMENT);
}

/* 7.3 rule 4: a spend ends a duty only by what spent it and how deep. */
static void leave_duty_ends(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    gz_xd_out_t outs[3];
    memset(&lv, 0, sizeof lv);
    facts(&f);
    /* a current commitment: the duty ends only once buried (bury 6 here), and comes back on a reorg */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 5, TX_A);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 1 && v.duty.closed == 1 && v.duty.watch_by != 0);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 6, TX_A);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 0 && v.duty.watch_by == 0);   /* Kills lv-depth-zero. */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 2, TX_A);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 1);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 1 && v.duty.closed == 0 && v.duty.watch_by == TIP + INTERVAL);
    /* a revoked commitment: a breach from the first sighting, over its outputs, buried or not */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 0, TX_B);
    f.n_pay = 1;
    f.outs = outs;
    f.n_outs = 0;   /* none of its outputs in the chain view yet: missing, never spent */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.penalty_duty == 1 && v.duty.missing == 2 && v.duty.owed == 2);   /* Kills lv-revoked-not-breach. Kills lv-n-pay-dropped. */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 50, TX_B);
    memset(outs, 0, sizeof outs);
    outs[0].role = GZ_XD_ROLE_TO_LOCAL;
    outs[0].by = GZ_XD_BY_OUR_PENALTY;
    outs[0].depth = 6;
    outs[1].role = GZ_XD_ROLE_PAYMENT;
    outs[1].by = GZ_XD_BY_OUR_PENALTY;
    outs[1].depth = 5;
    f.n_outs = 2;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.penalty_duty == 1 && v.duty.owed == 1 && v.duty.missing == 0);
    outs[1].depth = 6;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 0 && v.duty.penalty_duty == 0 && v.duty.owed == 0);
    outs[1].by = GZ_XD_BY_UNKNOWN;   /* not explained: escalate, the duty stays */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 1 && v.duty.escalate == 1);
    /* something else spent the channel output: escalate, every duty stays */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 100, TX_A);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 1 && v.duty.escalate == 1);   /* Kills lv-other-as-current. */
}

/* Audit fab-s3, #399 L1: the factory's end (a close, a move, the member's own exit, as the exit engine saved
 * it) is a spend kind of its own: every duty of the channel ends, no date stays, and no credit. */
static void leave_factory_closed(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty_known && v.duty.penalty_duty == 1 && v.duty.watch_by == TIP + INTERVAL && !v.duty.closed);
    f.factory_ended = 1;
    gz_lv_view(&lv, &f, &v);
    /* Kills lv-factory-ended-kind. */
    CHECK(v.duty_known && v.duty.closed == 1 && v.duty.penalty_duty == 0 && v.duty.watch_by == 0 &&
          v.duty.payout_watch == 0 && v.duty.keep_copies == 0 && v.duty.escalate == 0);
    CHECK(gz_lv_credit(&lv, &f) == GZ_XD_CREDIT_CLOSED);
    /* a spender the chain view names still decides: a revoked commitment under an ended factory is a breach */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 1, TX_B);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.penalty_duty == 1);
}

/* Fix round 1 (rev421a M-1, rev421b M-3, audit fab-s3 #398 L4): the origin saved is never the person's for a
 * restored wallet or a failed channel, whoever asks, and a restored wallet is never offered "leave now". */
static void leave_origin(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    /* a restored wallet's person presses "close": saved as a restored request, at any height, with no wait */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.restored = 1;
    f.tip = ASK_BY + 100;
    f.own_htlcs = 2;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT);
    CHECK(lv.q.saved && lv.q.origin == GZ_XQ_RESTORED && lv.q.t_req == ASK_BY + 100);   /* Kills lv-origin-restored. */
    f.own_htlcs = 0;
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_SAVE_FIRST);
    f.tip = lv.q.t_sent + ANSWER + 1;
    f.end_height = f.tip + 10000;   /* far from E: a person's request would be offered "leave now" here */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.origin == GZ_XQ_RESTORED && v.offer.raised == 1 && v.offer.wait == 1);
    CHECK(v.offer.leave_now == 0 && v.offer.leave_value == 0);
    /* a request saved as the person's (before the restore, or by an older build), then the wallet restored: the
     * record's origin is the person's, the offer is still waiting only */
    sent(&lv, &f);
    CHECK(lv.q.origin == GZ_XQ_PERSON);
    f.tip = lv.q.t_sent + ANSWER + 1;
    f.end_height = f.tip + 10000;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.origin == GZ_XQ_PERSON && v.offer.raised == 1 && v.offer.leave_now == 1 && v.offer.leave_value == BAL);
    f.restored = 1;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.offer.raised == 1 && v.offer.wait == 1 && v.offer.leave_now == 0 && v.offer.leave_value == 0);   /* Kills lv-restored-leave-now. */
    /* a failed channel: a failed request */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.failed = 1;
    f.tip = ASK_BY + 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_ACCEPT && lv.q.origin == GZ_XQ_FAILED);   /* Kills lv-origin-failed. */
    /* neither: the person's, with its dates */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.tip = ASK_BY + 1;
    CHECK(gz_lv_ask(&lv, &f, GZ_XQ_PERSON) == GZ_LV_ASK_LATE && !lv.q.saved);
}

/* Fix round 1: the durable part of the leaving state, to and from the journal's bytes. */
static void leave_saved(void)
{
    gz_lv_t lv, back;
    gz_lv_facts_t f;
    gz_lv_saved_t s, s2;
    uint8_t raw[GZ_LV_SAVED_LEN], bad[GZ_LV_SAVED_LEN];
    memset(&lv, 0, sizeof lv);
    facts(&f);
    gz_lv_saved(&lv, &s);
    CHECK(!gz_lv_saved_differs(&lv, &s) && s.sp == GZ_LV_SP_NONE && !s.breach_seen);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 0, TX_A);
    CHECK(gz_lv_saved_differs(&lv, &s));                        /* a spender in a mempool: saved */
    gz_lv_saved(&lv, &s);
    CHECK(s.sp == GZ_LV_SP_HOST_CURRENT && s.sp_height == 0 && memcmp(s.sp_txid, TX_A, 32) == 0);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 3, TX_A);
    CHECK(gz_lv_saved_differs(&lv, &s));                        /* confirmed: its height */
    gz_lv_saved(&lv, &s);
    CHECK(s.sp_height == TIP - 2);                              /* Kills lv-spender-height. */
    f.tip = TIP + 1;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 4, TX_A);
    CHECK(!gz_lv_saved_differs(&lv, &s));                       /* a block deeper, the same height: nothing to save */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 1, TX_B);
    CHECK(gz_lv_saved_differs(&lv, &s));
    gz_lv_saved(&lv, &s);
    CHECK(s.sp == GZ_LV_SP_HOST_REVOKED && s.breach_seen == 1 && s.sp_height == TIP + 1 && memcmp(s.sp_txid, TX_B, 32) == 0);
    CHECK(gz_lv_saved_encode(&s, raw) == GZ_LV_SAVED_LEN && gz_lv_saved_decode(raw, sizeof raw, &s2));
    CHECK(s2.sp == s.sp && s2.breach_seen == 1 && s2.sp_height == s.sp_height && memcmp(s2.sp_txid, TX_B, 32) == 0);
    memset(&back, 0, sizeof back);
    gz_lv_restore(&back, &s2);
    CHECK(back.sp == GZ_LV_SP_HOST_REVOKED && back.breach_seen == 1 && back.sp_height == TIP + 1 && back.sp_conf == 1 &&
          !gz_lv_saved_differs(&back, &s));
    /* the unspent report after it: the spender goes, the breach seen stays, and that is saved */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(gz_lv_saved_differs(&lv, &s));
    gz_lv_saved(&lv, &s);
    CHECK(s.sp == GZ_LV_SP_NONE && s.breach_seen == 1 && s.sp_height == 0);
    CHECK(gz_lv_saved_encode(&s, raw) == GZ_LV_SAVED_LEN && gz_lv_saved_decode(raw, sizeof raw, &s2) && s2.breach_seen == 1);
    /* refusals: a length, a kind, a flag, a spender with no name, a revoked spender not marked as a breach */
    CHECK(!gz_lv_saved_decode(raw, sizeof raw - 1, &s2) && !gz_lv_saved_decode(NULL, sizeof raw, &s2));
    memcpy(bad, raw, sizeof bad); bad[0] = GZ_LV_SP_OTHER + 1;
    CHECK(!gz_lv_saved_decode(bad, sizeof bad, &s2));
    memcpy(bad, raw, sizeof bad); bad[1] = 2;
    CHECK(!gz_lv_saved_decode(bad, sizeof bad, &s2));
    memcpy(bad, raw, sizeof bad); bad[5] = 9;                   /* no spender, yet a height */
    CHECK(!gz_lv_saved_decode(bad, sizeof bad, &s2));
    memcpy(bad, raw, sizeof bad); bad[0] = GZ_LV_SP_HOST_REVOKED; bad[1] = 0;
    CHECK(!gz_lv_saved_decode(bad, sizeof bad, &s2));           /* Kills lv-saved-revoked-unmarked. */
    CHECK(gz_lv_saved_encode(NULL, raw) == 0);
}

/* ---- the hostile cases (THREAT-MODEL-2 HH-19, HH-20, through the wiring) ---- */

/* HH-20m (fix round 1; rev421a H-1, rev421b H-1): a revoked close, the member restarts, and the host offers a
 * payment before the member's chain view has reported the spend again. Never credited: with the breach
 * journaled, the reason is BREACH from the first moment of the new run; killed before the journal held it, the
 * watch is not armed until the view has answered, and then it is BREACH again. */
static void hostile_breach_restart(void)
{
    gz_lv_t lv, run2;
    gz_lv_facts_t f;
    gz_lv_saved_t journal, s;
    gz_xd_credit_t why;
    uint8_t raw[GZ_LV_SAVED_LEN];
    memset(&lv, 0, sizeof lv);
    memset(&journal, 0, sizeof journal);
    facts(&f);
    CHECK(gz_lv_hold(&lv, &f, &why) == 0);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 1, TX_B);            /* seen */
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
    CHECK(gz_lv_saved_differs(&lv, &journal));                             /* the caller must save it now */
    /* (a) killed before the save: the new run holds nothing of it. The chain view has not answered the watch
     * yet, so the caller's `armed` is 0: no credit. The view then reports the spend: a breach. */
    memset(&run2, 0, sizeof run2);
    gz_lv_restore(&run2, &journal);
    f.armed = 0;
    CHECK(gz_lv_hold(&run2, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_UNARMED);
    (void)gz_lv_spent(&run2, &f, GZ_LV_SP_HOST_REVOKED, 2, TX_B);
    f.armed = 1;
    CHECK(gz_lv_hold(&run2, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
    /* (b) killed after the save: restored before anything else; a breach at once, whatever `armed` says and
     * before any report of this run */
    gz_lv_saved(&lv, &s);
    CHECK(gz_lv_saved_encode(&s, raw) == GZ_LV_SAVED_LEN && gz_lv_saved_decode(raw, sizeof raw, &journal));
    for (int armed = 0; armed < 2; armed++) {
        memset(&run2, 0, sizeof run2);
        gz_lv_restore(&run2, &journal);
        f.armed = (uint8_t)armed;
        /* Kills lv-restore-forgets-breach lv-breach-not-for-good. */
        CHECK(gz_lv_hold(&run2, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
    }
    /* (c) the view, asked afresh, says the output is unspent (a reorganisation while away, or a view that
     * lies): the duty is back, and there is still no credit on a channel a revoked commitment once closed */
    f.armed = 1;
    (void)gz_lv_spent(&run2, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(run2.sp == GZ_LV_SP_NONE && run2.breach_seen == 1);
    CHECK(gz_lv_hold(&run2, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);   /* Kills lv-breach-seen-unset. */
    /* (d) a current commitment journaled as the spender: closed after the restart, armed or not */
    memset(&lv, 0, sizeof lv);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A);
    gz_lv_saved(&lv, &journal);
    memset(&run2, 0, sizeof run2);
    gz_lv_restore(&run2, &journal);
    CHECK(gz_lv_hold(&run2, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_CLOSED);
    /* and a record alone never buries a spender: the duty stays until the view says how deep */
    {
        gz_lv_view_t v;
        f.tip = TIP + 500;
        gz_lv_view(&run2, &f, &v);
        CHECK(v.duty.closed == 1 && v.duty.penalty_duty == 1 && v.duty.watch_by != 0);   /* Kills lv-restore-buries. */
    }
}

/* HH-20n (fix round 1; rev421a H-2): during a breach the date shown must not slide forward with the tip. The
 * chain view reports a spender at each depth up to the watch's (6) and then says nothing more; tips go on. */
static void hostile_breach_date_slides(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    static const gz_lv_spender_t kinds[] = {GZ_LV_SP_HOST_REVOKED, GZ_LV_SP_OTHER};
    for (size_t i = 0; i < 2; i++) {
        memset(&lv, 0, sizeof lv);
        facts(&f);                                   /* a revoked close confirmed in block TIP */
        for (uint32_t d = 1; d <= 6; d++) {
            f.tip = TIP + d - 1;
            (void)gz_lv_spent(&lv, &f, kinds[i], d, TX_B);
            gz_lv_view(&lv, &f, &v);
            CHECK(v.duty.penalty_duty == 1 && v.duty.watch_by == TIP + INTERVAL);
        }
        /* tips only, far beyond depth 6: the date stays the block's height plus the watch interval, before
         * the host's delay leaf (the block's height + W) */
        static const uint32_t later[] = {10, 50, 100, 121, 200, 1000};
        for (size_t j = 0; j < sizeof later / sizeof later[0]; j++) {
            f.tip = TIP + later[j];
            gz_lv_view(&lv, &f, &v);
            /* Kills lv-depth-last-report lv-depth-now-off. */
            CHECK(v.duty.penalty_duty == 1 && v.duty.watch_by == TIP + INTERVAL && v.duty.watch_by < TIP + 144u);
        }
        /* a reorganisation: reported again one block deep in a later block: the date follows that block */
        f.tip = TIP + 1000;
        (void)gz_lv_spent(&lv, &f, kinds[i], 1, TX_B);
        gz_lv_view(&lv, &f, &v);
        CHECK(v.duty.watch_by == TIP + 1000 + INTERVAL);
        /* back to a mempool: no block, the plain date */
        (void)gz_lv_spent(&lv, &f, kinds[i], 0, TX_B);
        gz_lv_view(&lv, &f, &v);
        CHECK(lv.sp_height == 0 && v.duty.watch_by == TIP + 1000 + INTERVAL);
    }
    /* what ends a duty when buried is buried only by the view's report, never by a count of tips */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A);
    f.tip = TIP + 500;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.penalty_duty == 1 && v.duty.closed == 1);   /* Kills lv-buried-by-tips. */
    /* the payouts at E stay watched until the revoked commitment is buried (audit fab-s3, #399 L2) */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 0, TX_B);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.payout_watch == 1);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 5, TX_B);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.payout_watch == 1);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 6, TX_B);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.payout_watch == 0);
}

/* The host answers with wrong amounts: a transaction that is not the one
 * the member co-signed. Unconfirmed it is refused and nothing changes;
 * confirmed it is never "closed at your request". */
static void hostile_wrong_amounts(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 0, TX_B) == GZ_XQ_END_REFUSED);
    CHECK(!lv.q.ended && lv.q.saved && lv.q.t_req == TIP && lv.q.t_sent == TIP + 1);
    f.tip = TIP + 1 + ANSWER + 1;   /* the trigger still comes */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.offer.raised == 1 && v.request == GZ_LV_REQ_SENT);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 1, TX_B) == GZ_XQ_END_UNEXPLAINED);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.ended_how == GZ_XQ_END_UNEXPLAINED && v.ended_how != GZ_XQ_END_ANSWERED);
    CHECK(v.duty.escalate == 1 && v.duty.penalty_duty == 1);   /* and the person is told; no duty is dropped */
    CHECK(gz_lv_credit(&lv, &f) == GZ_XD_CREDIT_UNEXPLAINED);
}

/* The host withholds its answer: nothing ends the request; the offer comes
 * at close_answer_due + 1, never before, and never without a first send. */
static void hostile_withholds(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    sent(&lv, &f);
    for (uint32_t t = TIP + 1; t <= TIP + 1 + ANSWER; t++) {
        f.tip = t;
        gz_lv_view(&lv, &f, &v);
        CHECK(!v.offer.raised && v.answer_due == TIP + 1 + ANSWER);
    }
    f.tip = TIP + 2 + ANSWER;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.offer.raised && v.offer.leave_value == BAL);
    /* a host that keeps the member reconnecting moves no date */
    gz_lv_link_down(&lv);
    CHECK(gz_lv_send(&lv, &f) == GZ_LV_SEND_NOW && lv.q.t_sent == TIP + 1);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.answer_due == TIP + 1 + ANSWER && v.offer.raised);
    CHECK(gz_lv_frozen(&lv));   /* and the channel stays frozen: nothing is credited meanwhile */
    CHECK(gz_lv_hold(&lv, &f, NULL) & GZ_LV_HOLD_NEW);
}

/* The host answers twice: the first confirmed answer stands against a
 * second transaction that is not in the chain; only the chain view moves it. */
static void hostile_answers_twice(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A) == GZ_XQ_END_ANSWERED);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 0, TX_B) == GZ_XQ_END_ANSWERED);   /* Kills lv-second-answer-wins. */
    CHECK(lv.q.end == GZ_XQ_END_ANSWERED && lv.sp == GZ_LV_SP_HOST_CURRENT && memcmp(lv.sp_txid, TX_A, 32) == 0);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 0, TX_B) == GZ_XQ_END_ANSWERED);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 3, TX_A) == GZ_XQ_END_ANSWERED && lv.sp_conf == 3);
}

/* The host answers for another member's channel: a spend the member's own
 * records do not name is never its answer. */
static void hostile_other_channel(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 0, TX_B) == GZ_XQ_END_REFUSED && !lv.q.ended);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 6, TX_B) != GZ_XQ_END_ANSWERED);
    CHECK(lv.q.end != GZ_XQ_END_ANSWERED);
}

/* A reorganisation under the close: the answer leaves the chain, the
 * request is open again with its dates unchanged, and what confirms next is
 * classified afresh. */
static void hostile_reorg(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 2, TX_A) == GZ_XQ_END_ANSWERED);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL) == GZ_XQ_END_OPEN);   /* Kills lv-reorg-keeps-ended. */
    CHECK(!lv.q.ended && lv.q.saved && lv.q.t_req == TIP && lv.q.t_sent == TIP + 1 && gz_lv_frozen(&lv));
    f.tip = TIP + 2 + ANSWER;
    gz_lv_view(&lv, &f, &v);
    CHECK(v.request == GZ_LV_REQ_SENT && v.offer.raised && v.answer_due == TIP + 1 + ANSWER);
    /* the same transaction back to the mempool: open, and no credit */
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A) == GZ_XQ_END_ANSWERED);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 0, TX_A) == GZ_XQ_END_OPEN && !lv.q.ended);
    CHECK(gz_lv_credit(&lv, &f) == GZ_XD_CREDIT_CLOSED);
    /* the host replaces it by a revoked commitment after the reorg: a breach, never an answer */
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A) == GZ_XQ_END_ANSWERED);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 1, TX_B) == GZ_XQ_END_REVOKED);
    CHECK(lv.q.end == GZ_XQ_END_REVOKED && lv.sp == GZ_LV_SP_HOST_REVOKED);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1);
}

/* A revoked close, then a payment offered: never credited, at any depth,
 * and not after the breach is resolved either (rev399 "before S3-4": the
 * credit refused after a revoked close). */
static void hostile_revoked_then_credit(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_xd_credit_t why;
    gz_xd_out_t outs[1];
    memset(&lv, 0, sizeof lv);
    facts(&f);
    f.own_sat = f.host_sat = 0;
    for (uint32_t d = 0; d <= 200; d += 50) {
        (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, d, TX_B);
        CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
    }
    memset(outs, 0, sizeof outs);
    outs[0].role = GZ_XD_ROLE_TO_LOCAL;
    outs[0].by = GZ_XD_BY_OUR_PENALTY;
    outs[0].depth = 100;
    f.outs = outs;
    f.n_outs = 1;
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why != GZ_XD_CREDIT_YES);
    /* an unarmed watch and a lapsed tower refuse as well, whatever the host offers */
    memset(&lv, 0, sizeof lv);
    f.outs = NULL;
    f.n_outs = 0;
    f.armed = 0;
    CHECK(gz_lv_hold(&lv, &f, &why) & GZ_LV_HOLD_RELEASE);
}

/* HH-22 as the wiring sees it (the merge after #423; rev421c M-3, rev421d M-2; channel.md 10.3b): a breach the
 * channel part is answering is given up only when another spender of the channel output is buried, and the
 * channel part says when (the fact breach_held falls). Until then the spender held, its block and so the date
 * shown stand against another spender in a mempool or one to five blocks deep, against "unspent", and against
 * the chain view's first word of a new run; the member is shown a breach for as long as its penalties go out. */
static void hostile_breach_second_spender(void)
{
    gz_lv_t lv, run2;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    gz_lv_saved_t journal;
    gz_xd_credit_t why;
    static const gz_lv_spender_t other[] = {GZ_LV_SP_OTHER, GZ_LV_SP_HOST_CURRENT, GZ_LV_SP_PAYOUT, GZ_LV_SP_HOST_REVOKED};
    memset(&lv, 0, sizeof lv);
    facts(&f);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 1, TX_B);          /* the revoked commitment, in block TIP */
    f.breach_held = 1;                                                    /* the channel part answers it */
    gz_lv_saved(&lv, &journal);
    for (size_t i = 0; i < sizeof other / sizeof other[0]; i++)
        for (uint32_t d = 0; d < 6; d++) {
            f.tip = TIP + d + (uint32_t)i;
            (void)gz_lv_spent(&lv, &f, other[i], d, TX_A);
            /* Kills lv-breach-held-off. */
            CHECK(lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(lv.sp_txid, TX_B, 32) == 0 && lv.sp_height == TIP);
            CHECK(!gz_lv_saved_differs(&lv, &journal));                   /* nothing new for the journal */
            gz_lv_view(&lv, &f, &v);
            CHECK(v.duty.breach == 1 && v.duty.penalty_duty == 1 && v.duty.watch_by == TIP + INTERVAL);
            CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
        }
    /* "unspent": the breach, its block and its date stand */
    f.tip = TIP + 9;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(lv.sp == GZ_LV_SP_HOST_REVOKED && lv.sp_height == TIP && !gz_lv_saved_differs(&lv, &journal));
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.watch_by == TIP + INTERVAL);
    /* the revoked spender's own reports still count: deeper, and in another block after a reorganisation */
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 4, TX_B);
    CHECK(lv.sp_conf == 4 && lv.sp_height == TIP + 6);                    /* Kills lv-breach-held-same. */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.watch_by == TIP + 6 + INTERVAL);
    /* the chain has chosen another spender (six deep): the channel part gives the breach up, and only then is
     * the spender held displaced; a revoked commitment was still seen: no credit, ever */
    f.breach_held = 0;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_OTHER, 6, TX_A);
    CHECK(lv.sp == GZ_LV_SP_OTHER && memcmp(lv.sp_txid, TX_A, 32) == 0 && lv.breach_seen == 1);   /* Kills lv-breach-held-untold. */
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 0);
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
    /* a start: the journal's spender back, the breaches armed again from the journal before the view speaks
     * (breach_held); the view's first word is "unspent", then another spender in a mempool (rev421d B2, B4) */
    memset(&run2, 0, sizeof run2);
    gz_lv_restore(&run2, &journal);
    facts(&f);
    f.breach_held = 1;
    f.tip = TIP + 50;
    (void)gz_lv_spent(&run2, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(run2.sp == GZ_LV_SP_HOST_REVOKED && run2.sp_height == TIP);
    (void)gz_lv_spent(&run2, &f, GZ_LV_SP_OTHER, 0, TX_A);
    CHECK(run2.sp == GZ_LV_SP_HOST_REVOKED && run2.sp_height == TIP && memcmp(run2.sp_txid, TX_B, 32) == 0);
    static const uint32_t later[] = {51, 120, 121, 143, 144, 200};
    for (size_t j = 0; j < sizeof later / sizeof later[0]; j++) {
        f.tip = TIP + later[j];
        (void)gz_lv_spent(&run2, &f, GZ_LV_SP_OTHER, 1 + (uint32_t)(j % 5), TX_A);
        gz_lv_view(&run2, &f, &v);
        CHECK(v.duty.breach == 1 && v.duty.watch_by == TIP + INTERVAL && v.duty.watch_by < TIP + 144u);
    }
    /* the fact covers a revoked spender only: a current commitment held is cleared by "unspent" as before */
    memset(&lv, 0, sizeof lv);
    facts(&f);
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 1, TX_A);
    f.breach_held = 1;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(lv.sp == GZ_LV_SP_NONE);                                        /* Kills lv-breach-held-any-kind. */
}

/* The channel part answers a breach the spender held does not name (a journal with field 11 and no field 10, as
 * written before this piece; a revoked commitment named while an earlier confirmed spender stood): it is the
 * spender held from then on, a revoked commitment was seen, and the request's own state is not touched. */
static void hostile_breach_adopted(void)
{
    gz_lv_t lv;
    gz_lv_facts_t f;
    gz_lv_view_t v;
    gz_lv_saved_t s;
    gz_xd_credit_t why;
    memset(&lv, 0, sizeof lv);
    facts(&f);
    CHECK(gz_lv_hold(&lv, &f, &why) == 0);
    gz_lv_breach(&lv, TX_B);
    CHECK(lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(lv.sp_txid, TX_B, 32) == 0);   /* Kills lv-breach-adopted-kind and lv-breach-adopted-txid. */
    CHECK(lv.sp_conf == 0 && lv.sp_height == 0 && lv.breach_seen == 1 && !lv.q.ended);
    gz_lv_view(&lv, &f, &v);
    CHECK(v.duty.breach == 1 && v.duty.penalty_duty == 1);
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);
    gz_lv_saved(&lv, &s);
    CHECK(s.sp == GZ_LV_SP_HOST_REVOKED && s.breach_seen == 1 && s.sp_height == 0);
    /* the view then reports it: its block, and the date from that block */
    f.breach_held = 1;
    f.tip = TIP + 3;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 2, TX_B);
    gz_lv_view(&lv, &f, &v);
    CHECK(lv.sp_height == TIP + 2 && v.duty.breach == 1 && v.duty.watch_by == TIP + 2 + INTERVAL);
    /* over an earlier, confirmed spender that ended a request: the request's end stands, the breach is held;
     * and the mark alone holds every credit once the spender is displaced (the view says "unspent") */
    sent(&lv, &f);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_CURRENT, 2, TX_A) == GZ_XQ_END_ANSWERED);
    CHECK(gz_lv_spent(&lv, &f, GZ_LV_SP_HOST_REVOKED, 0, TX_B) == GZ_XQ_END_ANSWERED && lv.sp == GZ_LV_SP_HOST_CURRENT);
    gz_lv_breach(&lv, TX_B);
    CHECK(lv.sp == GZ_LV_SP_HOST_REVOKED && lv.sp_conf == 0 && lv.sp_height == 0 && memcmp(lv.sp_txid, TX_B, 32) == 0);
    CHECK(lv.q.ended && lv.q.end == GZ_XQ_END_ANSWERED && lv.q.saved);
    f.breach_held = 0;
    (void)gz_lv_spent(&lv, &f, GZ_LV_SP_NONE, 0, NULL);
    CHECK(lv.sp == GZ_LV_SP_NONE);
    CHECK(gz_lv_hold(&lv, &f, &why) == (GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE) && why == GZ_XD_CREDIT_BREACH);   /* Kills lv-breach-adopted-unseen. */
    gz_lv_breach(NULL, TX_B);
    gz_lv_breach(&lv, NULL);
    CHECK(lv.sp == GZ_LV_SP_NONE);
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "hostile") == 0) {
        RUN_COUNTED(hostile_wrong_amounts);
        RUN_COUNTED(hostile_withholds);
        RUN_COUNTED(hostile_answers_twice);
        RUN_COUNTED(hostile_other_channel);
        RUN_COUNTED(hostile_reorg);
        RUN_COUNTED(hostile_revoked_then_credit);
        RUN_COUNTED(hostile_breach_restart);
        RUN_COUNTED(hostile_breach_date_slides);
        RUN_COUNTED(hostile_breach_second_spender);
        RUN_COUNTED(hostile_breach_adopted);
        return check_done();
    }
    RUN_COUNTED(leave_dates);
    RUN_COUNTED(leave_ask_saves);
    RUN_COUNTED(leave_ask_late);
    RUN_COUNTED(leave_ask_refused);
    RUN_COUNTED(leave_prefreeze);
    RUN_COUNTED(leave_send);
    RUN_COUNTED(leave_reload);
    RUN_COUNTED(leave_classify);
    RUN_COUNTED(leave_unanswered);
    RUN_COUNTED(leave_offer);
    RUN_COUNTED(leave_drained);
    RUN_COUNTED(leave_hold);
    RUN_COUNTED(leave_duty_ends);
    RUN_COUNTED(leave_factory_closed);
    RUN_COUNTED(leave_origin);
    RUN_COUNTED(leave_saved);
    return check_done();
}

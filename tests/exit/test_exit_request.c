/* The member's close request, design 2 (core/exit/exit_request.c; spec/exit.md
 * CH-21, 4.4, 6.1, U-4; docs/SLICE-3-PLAN.md S3-R2, S3-R4, piece S3-3). Built
 * on tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * Outcomes, every date to the block and every amount to the sat:
 *   - S3-T4: close_unanswered is raised at T_sent + 144 + M_lag + M_safe + 1
 *     and not one block earlier, naming the balance (leave now) and the
 *     payout that applies (wait); nothing in the core acts;
 *   - S3-T4b: a request saved while the host is unreachable has no due date
 *     until its first live send, so it is never raised from T_req; the host's
 *     answer ends it; past E - n*A at the trigger, waiting only;
 *   - S3-T5: a revoked host commitment, the member's own commitment, a payout
 *     or a close ends the request and never raises the trigger;
 *   - S3-T7: the kill points K-M1 (no save: no request, the channel works),
 *     K-M2 (T_req kept, T_sent saved at the next connection), K-M3 (T_sent
 *     kept and resent), through the record's bytes; the freeze mid-update
 *     (the previous unrevoked commitment answers);
 *   - S3-T13 at the core: a restored wallet asks at any height without the
 *     wait and is offered only waiting;
 *   - hostile: a host "answer" with a wrong amount, a wrong address, a wrong
 *     fee, one the member never co-signed, or a revoked (stale) one is never
 *     counted as an answer: unconfirmed it is refused and the trigger and
 *     the member's own exit stay open; confirmed it is unexplained or
 *     revoked, never answered.
 * The regtest outcomes are tests/regtest/request_regtest.py. */
#include "../check.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_force.h"
#include "gazpacho/exit_request.h"
#include <string.h>

#define E 10000u
#define D 2u
#define BAL 1000u           /* b, at UNPROTECTED_MAX until the balance gate closes (plan section 6) */
#define WAIT_SAT 101689u    /* the distribution transaction's amount for member 1 (plan section 5) */
#define CFEE 17u            /* the commitment's fee, 0.1 sat/vB */

static gz_xq_consts_t K;

static uint32_t ask_by_d2(void)
{
    gz_xf_consts_t xk;
    uint32_t na, sb, fb = 0, sc, ab = 0;
    gz_xf_consts_signet(&xk, 144);
    CHECK(gz_xf_dates(E, D + 2u, &xk, &na, &sb, &fb, &sc) == GZ_XF_OK);   /* design 2, the whole path missing */
    CHECK(fb == E - 2 - 30 - 8);                            /* exit.md 4.4's table: host_force_by = E - 40 at d = 2 */
    CHECK(gz_xq_ask_by(fb, &K, &ab) == GZ_XQ_OK);
    return ab;
}

static gz_xq_ask_in_t person(uint32_t tip)
{
    gz_xq_ask_in_t in;
    memset(&in, 0, sizeof in);
    in.tip = tip; in.ask_by = ask_by_d2(); in.origin = GZ_XQ_PERSON; in.stake = 1;
    return in;
}

static gz_xq_view_t view(uint32_t tip)
{
    gz_xq_view_t v;
    memset(&v, 0, sizeof v);
    v.tip = tip; v.end_height = E; v.n = D + 3u; v.inside = 1; v.balance = BAL; v.wait_value = WAIT_SAT;
    return v;
}

/* the host's current commitment, as the member co-signed it */
static gz_xq_spend_t answer(uint32_t confs)
{
    gz_xq_spend_t s;
    memset(&s, 0, sizeof s);
    s.kind = GZ_XQ_SPEND_HOST_COMMIT; s.confs = confs; s.cosigned = 1;
    s.member_value = BAL; s.member_script = 1; s.fee = CFEE; s.want_value = BAL; s.want_fee = CFEE;
    return s;
}

/* a person's request at t_req, sent at t_sent on a live connection, both saved */
static void asked(gz_xq_t *q, uint32_t t_req, uint32_t t_sent)
{
    gz_xq_ask_in_t in = person(t_req);
    memset(q, 0, sizeof *q);
    CHECK(gz_xq_ask(q, &K, &in) == GZ_XQ_ASK_SAVE && q->t_req == t_req);
    CHECK(gz_xq_send(q, &K, t_sent, 1) == GZ_XQ_SEND_SAVE_FIRST && q->t_sent == t_sent);
}

static void test_dates(void)
{
    gz_xq_t q;
    uint32_t due = 0, ab = 0;
    gz_xq_consts_signet(&K);
    CHECK(K.A == 6 && K.M_lag == 2 && K.M_safe == 6 && K.answer == 144 && K.prefreeze_s == 60);
    /* Kills s3q-ask-by-no-lag */
    CHECK(ask_by_d2() == E - 42);                           /* close_ask_by = host_force_by - M_lag */
    CHECK(gz_xq_ask_by(1, &K, &ab) == GZ_XQ_ARGUMENT);      /* no wrap */
    CHECK(gz_xq_ask_by(2, &K, &ab) == GZ_XQ_OK && ab == 0);
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_answer_due(&q, &K, &due) == GZ_XQ_NO_DATE);
    asked(&q, 900, 1000);
    /* Kills s3q-due-cab-minus-1 s3q-due-from-t-req s3q-due-no-margin */
    CHECK(gz_xq_answer_due(&q, &K, &due) == GZ_XQ_OK && due == 1000 + 144 + 2 + 6);   /* from T_sent, not T_req */
    q.t_sent = UINT32_MAX - 151;
    CHECK(gz_xq_answer_due(&q, &K, &due) == GZ_XQ_ARGUMENT);
    q.t_sent = UINT32_MAX - 152;
    CHECK(gz_xq_answer_due(&q, &K, &due) == GZ_XQ_OK && due == UINT32_MAX);
    gz_xq_consts_t z = K;
    z.answer = 0;
    CHECK(gz_xq_answer_due(&q, &z, &due) == GZ_XQ_ARGUMENT);
}

/* S3-R3 at the core: the person's request only by close_ask_by, with a stake, no close holding its signature */
static void test_ask_offer(void)
{
    gz_xq_t q;
    gz_xq_ask_in_t in;
    uint32_t ab = ask_by_d2();
    memset(&q, 0, sizeof q);
    in = person(ab + 1);
    /* Kills s3q-ask-late-never */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_LATE && !q.saved && gz_xq_may_update(&q));
    CHECK(gz_xq_send(&q, &K, ab + 1, 1) == GZ_XQ_SEND_NONE);                 /* nothing saved, nothing sent */
    in = person(ab);
    in.stake = 0;
    /* Kills s3q-ask-late-at-edge s3q-ask-no-stake */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_NO_STAKE && !q.saved);
    in = person(ab);
    in.close_held = 1;
    /* Kills s3q-ask-close-held */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_CLOSE_HELD && !q.saved);
    in = person(ab);
    /* Kills s3q-accepted-before-save */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE && q.saved && q.t_req == ab && q.origin == GZ_XQ_PERSON);
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_HELD);
    in = person(ab - 5);
    /* Kills s3q-t-req-moved */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_HELD && q.t_req == ab);       /* T_req never moves */
    in.origin = 3;
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_BAD);
    CHECK(gz_xq_ask(NULL, &K, &in) == GZ_XQ_ASK_BAD);
}

/* S3-R2: the pre-freeze, bounded; payments stop from the first call; "accepted" only after the save */
static void test_prefreeze(void)
{
    gz_xq_t q;
    gz_xq_ask_in_t in = person(5000);
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_may_update(&q) && gz_xq_close_check(&q) == 0);
    in.in_flight = 2;
    in.waited_s = 0;
    /* Kills s3q-prefreeze-off s3q-prefreeze-payments-go-on */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_WAIT && !q.saved && !gz_xq_may_update(&q));   /* no payment added */
    CHECK(gz_xq_close_check(&q) == 0);                                       /* not saved yet */
    in.waited_s = 59;
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_WAIT && !q.saved);
    in.waited_s = 60;                                                        /* never past PREFREEZE_S */
    /* Kills s3q-prefreeze-unbounded */
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE && q.saved && q.t_req == 5000);
    /* Kills s3q-close-check-ready */
    CHECK(!gz_xq_may_update(&q) && gz_xq_close_check(&q) == GZ_XQ_CLOSE_NOT_READY && GZ_XQ_CLOSE_NOT_READY == 138);
    /* they settled in time */
    memset(&q, 0, sizeof q);
    in.in_flight = 2; in.waited_s = 10;
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_WAIT);
    in.in_flight = 0;
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE && q.t_req == 5000);
    /* audit fab-s3, #398 L1: a pre-freeze that ends in a refusal gives the channel back: it is not left
     * frozen with no request. Each of the three refusals, after a wait began. */
    for (int why = 0; why < 3; why++) {
        memset(&q, 0, sizeof q);
        in = person(5000);
        in.in_flight = 1; in.waited_s = 5;
        CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_WAIT && !gz_xq_may_update(&q));
        if (why == 0) in.tip = ask_by_d2() + 1;              /* the tip passed close_ask_by during the wait */
        if (why == 1) { in.stake = 0; in.in_flight = 0; }    /* the payment in flight took the balance to 0 */
        if (why == 2) in.close_held = 1;                     /* a close came to hold the signature */
        /* Kills s3q-refusal-stays-frozen */
        CHECK(gz_xq_ask(&q, &K, &in) == (why == 0 ? GZ_XQ_ASK_LATE : why == 1 ? GZ_XQ_ASK_NO_STAKE : GZ_XQ_ASK_CLOSE_HELD));
        CHECK(!q.saved && gz_xq_may_update(&q) && gz_xq_close_check(&q) == 0);   /* the channel works again */
    }
    /* a failed channel and a restored wallet: no wait, at any height, with no known stake */
    for (uint8_t o = GZ_XQ_RESTORED; o <= GZ_XQ_FAILED; o++) {
        memset(&q, 0, sizeof q);
        in = person(ask_by_d2() + 100);
        in.origin = o; in.in_flight = 3; in.stake = 0; in.close_held = 1;
        CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE && q.origin == o && q.t_req == ask_by_d2() + 100);
    }
}

/* S3-T7: the kill points, through the record's bytes */
static void test_kill_points(void)
{
    gz_xq_t q, back;
    uint8_t rec[GZ_XQ_RECORD_MAX];
    size_t n;
    gz_xq_ask_in_t in = person(3000);
    /* K-M1: killed during the pre-freeze, or before the request_saved save: nothing on disk */
    memset(&q, 0, sizeof q);
    in.in_flight = 1;
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_WAIT && gz_xq_encode(&q, rec, sizeof rec) == 0);
    in.in_flight = 0;
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE);
    gz_xq_abandon(&q);                                                       /* the save failed: no request */
    /* Kills s3q-abandon-keeps */
    CHECK(!q.saved && gz_xq_may_update(&q) && gz_xq_close_check(&q) == 0 && gz_xq_send(&q, &K, 3001, 1) == GZ_XQ_SEND_NONE);
    /* K-M2: request_saved on disk, killed before request_delivered */
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE);
    n = gz_xq_encode(&q, rec, sizeof rec);
    CHECK(n == 8 && gz_xq_decode(rec, n, &back) == 1 && back.saved && back.t_req == 3000 && !back.delivered);
    /* Kills s3q-t-sent-not-live */
    CHECK(gz_xq_send(&back, &K, 3010, 0) == GZ_XQ_SEND_NOT_LIVE && !back.delivered);    /* no live connection */
    CHECK(gz_xq_send(&back, &K, 3020, 1) == GZ_XQ_SEND_SAVE_FIRST && back.t_sent == 3020 && back.t_req == 3000);
    /* K-M3: request_delivered on disk, killed before the bytes left */
    n = gz_xq_encode(&back, rec, sizeof rec);
    CHECK(n == 15 && gz_xq_decode(rec, n, &q) == 1 && q.delivered && q.t_sent == 3020 && q.t_req == 3000);
    /* Kills s3q-t-sent-resaved */
    CHECK(gz_xq_send(&q, &K, 3025, 1) == GZ_XQ_SEND_NOW && q.t_sent == 3020);      /* resent, never re-saved */
    CHECK(!q.resent_late);
    /* Kills s3q-late-resend-edge */
    CHECK(gz_xq_send(&q, &K, 3028, 1) == GZ_XQ_SEND_NOW && !q.resent_late);         /* t_sent + 8: on time */
    CHECK(gz_xq_send(&q, &K, 3029, 1) == GZ_XQ_SEND_NOW && q.resent_late && q.t_sent == 3020);
    uint32_t due = 0;
    CHECK(gz_xq_answer_due(&q, &K, &due) == GZ_XQ_OK && due == 3020 + 152);
    /* a restart keeps the closing state: no signature, close_check not ready */
    /* Kills s3q-signs-after-save */
    CHECK(!gz_xq_may_update(&q) && gz_xq_close_check(&q) == 138);
}

static void test_record_damage(void)
{
    gz_xq_t q, back;
    uint8_t rec[64], bad[64];
    asked(&q, 700, 900);
    q.origin = GZ_XQ_RESTORED;
    size_t n = gz_xq_encode(&q, rec, sizeof rec);
    CHECK(n == 15 && gz_xq_decode(rec, n, &back) == 1 && back.origin == GZ_XQ_RESTORED && back.t_sent == 900);
    CHECK(!back.freezing && !back.resent_late && !back.ended);
    CHECK(gz_xq_encode(&q, rec, 14) == 0 && gz_xq_encode(&q, rec, 7) == 0);
    for (size_t cut = 0; cut < n; cut++) CHECK(gz_xq_decode(rec, cut, &back) == (cut == 8));   /* only whole fields */
    memcpy(bad, rec, n); bad[2] = GZ_XQ_REASON_DELIVERED;
    CHECK(gz_xq_decode(bad, n, &back) == 0);                                 /* wrong reason */
    memcpy(bad, rec, n); bad[3] = 3;
    CHECK(gz_xq_decode(bad, n, &back) == 0);                                 /* no such origin */
    memcpy(bad, rec, n); bad[10] = GZ_XQ_REASON_SAVED;
    /* Kills s3q-decode-reason */
    CHECK(gz_xq_decode(bad, n, &back) == 0);
    /* Kills s3q-decode-delivered-alone */
    CHECK(gz_xq_decode(rec + 8, n - 8, &back) == 0);                         /* delivered without saved */
    memcpy(bad, rec, n); bad[n] = 6; bad[n + 1] = 0;
    /* Kills s3q-decode-even-field */
    CHECK(gz_xq_decode(bad, n + 2, &back) == 0);                             /* an unknown even field */
    bad[n] = 7;
    CHECK(gz_xq_decode(bad, n + 2, &back) == 1 && back.t_sent == 900);      /* odd: ignored */
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_encode(&q, rec, sizeof rec) == 0);                           /* no request, no entry */
}

/* S3-T4: raised exactly past the due date, an offer naming both amounts, never an action */
static void test_unanswered(void)
{
    gz_xq_t q;
    gz_xq_offer_t o;
    gz_xq_view_t v;
    asked(&q, 1000, 1000);
    uint32_t due = 1000 + 144 + 2 + 6;
    v = view(due);
    /* Kills s3q-trigger-at-due */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0 && !o.raised && o.due == due);   /* not one block earlier */
    v = view(1000 + 144);                                                    /* the host's own due date */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0);
    v = view(due + 1);
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.raised && o.leave_now && o.wait && !o.may_answer);
    /* Kills s3q-leave-value */
    CHECK(o.leave_value == BAL && o.wait_value == WAIT_SAT);
    /* the balance has left the factory: never raised */
    v.inside = 0;
    /* Kills s3q-trigger-not-inside */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0 && !o.raised);
    /* waiting only once T_dl + n*A >= E */
    v = view(E - 5u * 6u);
    /* Kills s3q-wait-only-never s3q-wait-only-edge */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && !o.leave_now && o.wait && o.leave_value == 0);
    v = view(E - 5u * 6u - 1u);
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.leave_now && o.wait);
    /* a late resend: the offer says the host may still be answering */
    CHECK(gz_xq_send(&q, &K, 1009, 1) == GZ_XQ_SEND_NOW);
    v = view(due + 1);
    /* Kills s3q-may-answer-lost */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.may_answer && o.leave_now);
    CHECK(gz_xq_unanswered(NULL, &K, &v, &o) == 0 && gz_xq_unanswered(&q, &K, &v, NULL) == 0);
}

/* S3-T4b: saved while the host is unreachable for 200 blocks; the date counts from the first live send */
static void test_unreachable(void)
{
    gz_xq_t q;
    gz_xq_offer_t o;
    gz_xq_view_t v;
    gz_xq_ask_in_t in = person(500);
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE);
    for (uint32_t t = 500; t < 700; t++) {
        CHECK(gz_xq_send(&q, &K, t, 0) == GZ_XQ_SEND_NOT_LIVE);
        v = view(t);
        /* Kills s3q-due-before-send */
        CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0);
    }
    v = view(500 + 153);                                                     /* T_req's date would have fired here */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0);
    CHECK(gz_xq_send(&q, &K, 700, 1) == GZ_XQ_SEND_SAVE_FIRST && q.t_sent == 700);
    for (uint32_t t = 700; t <= 852; t++) {
        v = view(t);
        CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0);
    }
    /* the host answers at T_recv = 700 + 2, confirmed by T_recv + 144: ends the request, no trigger after */
    gz_xq_spend_t s = answer(0);
    /* Kills s3q-unconfirmed-ends */
    CHECK(gz_xq_spent(&q, &s, 800) == GZ_XQ_END_OPEN && !q.ended);          /* in a mempool: not yet */
    s.confs = 1;
    CHECK(gz_xq_spent(&q, &s, 846) == GZ_XQ_END_ANSWERED && q.ended && q.end_height == 846);
    v = view(853);
    /* Kills s3q-trigger-after-end */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0 && !o.raised);
    /* Kills s3q-resend-after-end */
    CHECK(gz_xq_send(&q, &K, 853, 1) == GZ_XQ_SEND_NONE);                    /* resent only until a spend confirms */
    /* a second run: T_dl past E - n*A at the trigger: waiting only */
    memset(&q, 0, sizeof q);
    in = person(E - 300);
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE);
    CHECK(gz_xq_send(&q, &K, E - 180, 1) == GZ_XQ_SEND_SAVE_FIRST);
    v = view(E - 180 + 153);                                                 /* E - 27: 27 < n*A = 30 */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.wait && !o.leave_now && o.wait_value == WAIT_SAT);
}

/* S3-T5 and CH-21's classes: what ends a request, and the trigger never raised after it */
static void test_endings(void)
{
    gz_xq_t q;
    gz_xq_offer_t o;
    gz_xq_view_t v = view(2000);
    gz_xq_spend_t s;
    static const struct { uint8_t kind; uint8_t secret; gz_xq_end_t want; } cases[] = {
        {GZ_XQ_SPEND_HOST_COMMIT, 1, GZ_XQ_END_REVOKED},
        {GZ_XQ_SPEND_OWN_COMMIT, 0, GZ_XQ_END_OWN},
        {GZ_XQ_SPEND_PAYOUT, 0, GZ_XQ_END_PAYOUT},
        {GZ_XQ_SPEND_CLOSE_OR_MOVE, 0, GZ_XQ_END_CLOSE},
        {GZ_XQ_SPEND_OTHER, 0, GZ_XQ_END_UNEXPLAINED},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        asked(&q, 1000, 1000);
        s = answer(1);
        s.kind = cases[i].kind; s.secret_held = cases[i].secret;
        /* Kills s3q-other-answered */
        CHECK(gz_xq_spent(&q, &s, 1100) == cases[i].want && q.ended);
        CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0 && !o.raised);
        s = answer(1);                                                       /* the first classification stands */
        /* Kills s3q-first-not-kept */
        CHECK(gz_xq_spent(&q, &s, 1101) == cases[i].want && q.end_height == 1100);
    }
    /* a revoked commitment, even one paying the member exactly its balance, is never an answer */
    asked(&q, 1000, 1000);
    s = answer(1);
    s.secret_held = 1;
    /* Kills s3q-revoked-answered */
    CHECK(gz_xq_spent(&q, &s, 1100) == GZ_XQ_END_REVOKED);
    /* the freeze mid-update: the previous commitment, its revocation outstanding, co-signed: answered */
    asked(&q, 1000, 1000);
    s = answer(1);
    s.member_value = 600; s.want_value = 600;                                /* n's amounts, not n + 1's */
    CHECK(gz_xq_spent(&q, &s, 1100) == GZ_XQ_END_ANSWERED);
    /* B_m = 0 (drained): no main output on the answer */
    asked(&q, 1000, 1000);
    s = answer(1);
    s.member_value = 0; s.want_value = 0; s.member_script = 0;
    CHECK(gz_xq_spent(&q, &s, 1100) == GZ_XQ_END_ANSWERED);
    /* B_m = 200: the answer pays 330 (the topup) */
    asked(&q, 1000, 1000);
    s = answer(1);
    s.member_value = 330; s.want_value = 330;
    CHECK(gz_xq_spent(&q, &s, 1100) == GZ_XQ_END_ANSWERED);
    CHECK(gz_xq_spent(NULL, &s, 1) == GZ_XQ_END_OPEN && gz_xq_spent(&q, NULL, 1) == GZ_XQ_END_OPEN);
    /* audit fab-s3, #398 L2: an end at one confirmation does not survive a reorganisation. Answered at one
     * confirmation; the block is reorganised out and the host stays silent: the request is open again with its
     * dates, resent, and its offer is raised after the due date; a revoked commitment confirming in its place is
     * classified afresh, never "answered". */
    asked(&q, 1000, 1000);
    s = answer(1);
    CHECK(gz_xq_spent(&q, &s, 1100) == GZ_XQ_END_ANSWERED && q.ended);
    v = view(1000 + 152 + 1);
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 0 && gz_xq_send(&q, &K, 1101, 1) == GZ_XQ_SEND_NONE);
    gz_xq_reopen(&q);
    /* Kills s3q-reopen-keeps-ended */
    CHECK(!q.ended && q.end == 0 && q.end_height == 0 && q.saved && q.t_req == 1000 && q.delivered && q.t_sent == 1000);
    CHECK(gz_xq_send(&q, &K, 1101, 1) == GZ_XQ_SEND_NOW && q.t_sent == 1000);
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.raised && o.leave_now && o.leave_value == BAL);
    s = answer(1);
    s.secret_held = 1;
    CHECK(gz_xq_spent(&q, &s, 1160) == GZ_XQ_END_REVOKED && q.end_height == 1160);
    gz_xq_reopen(NULL);
}

/* hostile: the host answers wrong; refused, and the member can still leave by force */
static void test_wrong_answers(void)
{
    gz_xq_t q;
    gz_xq_offer_t o;
    gz_xq_view_t v;
    gz_xq_spend_t s;
    for (int w = 0; w < 5; w++) {
        asked(&q, 1000, 1000);
        s = answer(0);
        if (w == 0) s.member_value = BAL - 1;                                /* one sat short */
        if (w == 1) s.member_script = 0;                                     /* another address */
        if (w == 2) s.fee = CFEE + 1;                                        /* another fee (taken from the member) */
        if (w == 3) s.cosigned = 0;                                          /* a commitment the member never signed */
        if (w == 4) { s.member_value = BAL + 1; }                            /* more is still not the co-signed state */
        /* Kills s3q-answer-not-cosigned s3q-answer-amount s3q-answer-amount-short
         * s3q-answer-script s3q-answer-fee s3q-wrong-answer-open */
        CHECK(gz_xq_spent(&q, &s, 1050) == GZ_XQ_END_REFUSED && !q.ended);
        /* the request stays open: the trigger raises at its date and leaving now is offered */
        v = view(1153);
        CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.leave_now && o.leave_value == BAL);
        CHECK(gz_xq_send(&q, &K, 1153, 1) == GZ_XQ_SEND_NOW);               /* and it keeps asking */
        /* confirmed all the same (it could not be, without the member's signature): never answered */
        s.confs = 1;
        CHECK(gz_xq_spent(&q, &s, 1160) == GZ_XQ_END_UNEXPLAINED && q.ended);
    }
    /* a stale (revoked) commitment: in a mempool nothing ends; confirmed, the penalty's, never an answer */
    asked(&q, 1000, 1000);
    s = answer(0);
    s.secret_held = 1;
    CHECK(gz_xq_spent(&q, &s, 1050) == GZ_XQ_END_OPEN && !q.ended);
    v = view(1153);
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.leave_now);
    s.confs = 1;
    CHECK(gz_xq_spent(&q, &s, 1160) == GZ_XQ_END_REVOKED);
}

/* S3-T13 at the core: a restored wallet */
static void test_restored(void)
{
    gz_xq_t q;
    gz_xq_offer_t o;
    gz_xq_view_t v;
    gz_xq_spend_t s;
    gz_xq_ask_in_t in = person(ask_by_d2() + 10);                            /* past close_ask_by */
    in.origin = GZ_XQ_RESTORED; in.stake = 0; in.in_flight = 4;
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE);
    CHECK(gz_xq_send(&q, &K, 1000, 1) == GZ_XQ_SEND_SAVE_FIRST);
    v = view(1153);
    /* Kills s3q-restored-leaves */
    CHECK(gz_xq_unanswered(&q, &K, &v, &o) == 1 && o.wait && !o.leave_now && o.leave_value == 0 && o.wait_value == WAIT_SAT);
    /* (iv): a host commitment it holds no secret for counts as answered, co-signed or not (6.7's stated risk) */
    s = answer(1);
    s.cosigned = 0; s.member_value = 0;
    /* Kills s3q-restored-strict */
    CHECK(gz_xq_spent(&q, &s, 1160) == GZ_XQ_END_ANSWERED);
    /* (ii): one it holds the secret for is the penalty's */
    memset(&q, 0, sizeof q);
    CHECK(gz_xq_ask(&q, &K, &in) == GZ_XQ_ASK_SAVE);
    s = answer(1);
    s.secret_held = 1;
    CHECK(gz_xq_spent(&q, &s, 1160) == GZ_XQ_END_REVOKED);
}

int main(void)
{
    test_dates();
    test_ask_offer();
    test_prefreeze();
    test_kill_points();
    test_record_damage();
    test_unanswered();
    test_unreachable();
    test_endings();
    test_wrong_answers();
    test_restored();
    return check_done();
}

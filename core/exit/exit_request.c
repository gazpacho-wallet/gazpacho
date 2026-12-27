/* The member's close request, design 2 (exit_request.h; spec/exit.md CH-21,
 * 4.4, 6.1, U-4; docs/SLICE-3-PLAN.md S3-R2, S3-R4; piece S3-3). Built on
 * tentative owner decisions (2026-12-07). */
#include "gazpacho/exit_request.h"
#include "gazpacho/envelope.h"
#include <string.h>

void gz_xq_consts_signet(gz_xq_consts_t *k)
{
    if (!k) return;
    k->A = 6; k->M_lag = 2; k->M_safe = 6; k->answer = GZ_EXIT_CLOSE_ANSWER_BLOCKS; k->prefreeze_s = GZ_XQ_PREFREEZE_S;
}

static int consts_ok(const gz_xq_consts_t *k)
{
    return k && k->A && k->answer && k->prefreeze_s;
}

gz_xq_err_t gz_xq_ask_by(uint32_t host_force_by, const gz_xq_consts_t *k, uint32_t *ask_by)
{
    if (!consts_ok(k) || !ask_by || host_force_by < k->M_lag) return GZ_XQ_ARGUMENT;
    *ask_by = host_force_by - k->M_lag;                                                     /* RULE:S3_ASK_BY */
    return GZ_XQ_OK;
}

gz_xq_err_t gz_xq_answer_due(const gz_xq_t *q, const gz_xq_consts_t *k, uint32_t *due)
{
    if (!q || !consts_ok(k) || !due) return GZ_XQ_ARGUMENT;
    if (!q->saved || !q->delivered) return GZ_XQ_NO_DATE;                                   /* RULE:S3_DUE_FROM_T_SENT */
    uint64_t d = (uint64_t)q->t_sent + k->answer + k->M_lag + k->M_safe;                   /* RULE:S3_ANSWER_DUE */
    if (d > UINT32_MAX) return GZ_XQ_ARGUMENT;
    *due = (uint32_t)d;
    return GZ_XQ_OK;
}

/* ---- asking ---- */

gz_xq_ask_t gz_xq_ask(gz_xq_t *q, const gz_xq_consts_t *k, const gz_xq_ask_in_t *in)
{
    if (!q || !consts_ok(k) || !in || in->origin > GZ_XQ_FAILED) return GZ_XQ_ASK_BAD;
    if (q->ended) return GZ_XQ_ASK_ENDED;
    if (q->saved) return GZ_XQ_ASK_HELD;                                                    /* RULE:S3_T_REQ_NEVER_MOVED */
    if (in->origin == GZ_XQ_PERSON) {
        /* S3-R3: offered only by close_ask_by, with something at stake, and no close holding its signature */
        /* a refusal, also one that ends a pre-freeze already begun, gives the channel back: it is not left
         * frozen with no request (audit fab-s3, #398 L1) */
        q->freezing = 0;                                                                    /* RULE:S3_REFUSAL_UNFREEZES */
        if (in->tip > in->ask_by) return GZ_XQ_ASK_LATE;                                    /* RULE:S3_ASK_LATE_REFUSED */
        if (!in->stake) return GZ_XQ_ASK_NO_STAKE;                                          /* RULE:S3_ASK_NEEDS_STAKE */
        if (in->close_held) return GZ_XQ_ASK_CLOSE_HELD;                                    /* RULE:S3_ASK_CLOSE_HELD */
        /* S3-R2: stop adding and accepting payments, let those in flight settle, at most PREFREEZE_S */
        q->freezing = 1;                                                                    /* RULE:S3_PREFREEZE_STOPS_PAYMENTS */
        if (in->in_flight && in->waited_s < k->prefreeze_s) return GZ_XQ_ASK_WAIT;                 /* RULE:S3_PREFREEZE_BOUNDED */
    }
    /* a restored wallet and a failed channel: at any height, no wait */
    q->origin = in->origin;
    q->saved = 1;
    q->t_req = in->tip;
    q->delivered = 0;
    q->t_sent = 0;
    return GZ_XQ_ASK_SAVE;
}

void gz_xq_abandon(gz_xq_t *q)
{
    if (!q) return;
    memset(q, 0, sizeof *q);                                                                /* RULE:S3_NO_SAVE_NO_REQUEST */
}

int gz_xq_may_update(const gz_xq_t *q)
{
    if (!q) return 0;
    return !q->saved && !q->freezing;                                                       /* RULE:S3_SIGNS_NOTHING_MORE */
}

uint32_t gz_xq_close_check(const gz_xq_t *q)
{
    return q && q->saved ? GZ_XQ_CLOSE_NOT_READY : 0u;                                      /* RULE:S3_CLOSE_CHECK_NOT_READY */
}

/* ---- sending ---- */

gz_xq_send_t gz_xq_send(gz_xq_t *q, const gz_xq_consts_t *k, uint32_t tip, int live)
{
    if (!q || !consts_ok(k) || !q->saved || q->ended) return GZ_XQ_SEND_NONE;              /* RULE:S3_RESEND_UNTIL_SPENT */
    if (!live) return GZ_XQ_SEND_NOT_LIVE;                                                  /* RULE:S3_T_SENT_LIVE_ONLY */
    if (!q->delivered) {
        q->delivered = 1;
        q->t_sent = tip;
        return GZ_XQ_SEND_SAVE_FIRST;
    }
    /* a resend; T_sent stands */
    if ((uint64_t)tip > (uint64_t)q->t_sent + k->M_lag + k->M_safe) q->resent_late = 1;    /* RULE:S3_LATE_RESEND_NOTED */
    return GZ_XQ_SEND_NOW;                                                                  /* RULE:S3_T_SENT_NEVER_MOVED */
}

/* ---- what ends it ---- */

/* the host's answer, checked against what the member co-signed: never taken from the host */
static int answer_ok(const gz_xq_spend_t *s)
{
    if (!s->cosigned) return 0;                                                             /* RULE:S3_ANSWER_COSIGNED */
    if (s->member_value != s->want_value) return 0;                                         /* RULE:S3_ANSWER_AMOUNT */
    if (s->want_value && !s->member_script) return 0;                                       /* RULE:S3_ANSWER_SCRIPT */
    return s->fee == s->want_fee;                                                           /* RULE:S3_ANSWER_FEE */
}

static gz_xq_end_t classify(const gz_xq_t *q, const gz_xq_spend_t *s)
{
    switch (s->kind) {
    case GZ_XQ_SPEND_HOST_COMMIT:
        if (s->secret_held) return GZ_XQ_END_REVOKED;                                       /* RULE:S3_REVOKED_NOT_ANSWER */
        if (q->origin == GZ_XQ_RESTORED) return GZ_XQ_END_ANSWERED;                         /* 6.7: it cannot tell more */
        return answer_ok(s) ? GZ_XQ_END_ANSWERED : GZ_XQ_END_UNEXPLAINED;
    case GZ_XQ_SPEND_OWN_COMMIT: return GZ_XQ_END_OWN;
    case GZ_XQ_SPEND_PAYOUT: return GZ_XQ_END_PAYOUT;
    case GZ_XQ_SPEND_CLOSE_OR_MOVE: return GZ_XQ_END_CLOSE;
    default: return GZ_XQ_END_UNEXPLAINED;
    }
}

gz_xq_end_t gz_xq_spent(gz_xq_t *q, const gz_xq_spend_t *s, uint32_t height)
{
    if (!q || !s) return GZ_XQ_END_OPEN;
    if (q->ended) return (gz_xq_end_t)q->end;                                               /* the first stands */
    if (s->confs < 1) {
        /* classified at one confirmation; an unconfirmed "answer" the member did not co-sign is refused */
        if (s->kind == GZ_XQ_SPEND_HOST_COMMIT && !s->secret_held && q->origin != GZ_XQ_RESTORED && !answer_ok(s))
            return GZ_XQ_END_REFUSED;                                                       /* RULE:S3_WRONG_ANSWER_REFUSED */
        return GZ_XQ_END_OPEN;                                                              /* RULE:S3_ONE_CONFIRMATION */
    }
    gz_xq_end_t e = classify(q, s);
    q->ended = 1;
    q->end = (uint8_t)e;
    q->end_height = height;
    return e;
}

void gz_xq_reopen(gz_xq_t *q)
{
    if (!q) return;
    q->ended = 0;                                                                           /* RULE:S3_REORG_REOPENS */
    q->end = 0;
    q->end_height = 0;
}

/* ---- unanswered ---- */

int gz_xq_unanswered(const gz_xq_t *q, const gz_xq_consts_t *k, const gz_xq_view_t *v, gz_xq_offer_t *o)
{
    uint32_t due;
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    if (!q || !v || gz_xq_answer_due(q, k, &due) != GZ_XQ_OK) return 0;                    /* never before a send */
    o->due = due;
    if (q->ended || !v->inside) return 0;                                                   /* RULE:S3_TRIGGER_INSIDE_ONLY */
    if (v->tip <= due) return 0;                                                            /* RULE:S3_TRIGGER_AFTER_DUE */
    o->raised = 1;
    o->wait = 1;
    o->wait_value = v->wait_value;
    o->may_answer = q->resent_late;
    /* waiting only once T_dl + n*A >= E (6.3 step 0, step 5), and for a restored channel (CN-9) */
    uint64_t done = (uint64_t)v->tip + (uint64_t)v->n * k->A;
    int near_e = done >= v->end_height;                                                     /* RULE:S3_WAIT_ONLY_NEAR_E */
    int restored = q->origin == GZ_XQ_RESTORED;                                             /* RULE:S3_RESTORED_WAIT_ONLY */
    if (!near_e && !restored) {
        o->leave_now = 1;
        o->leave_value = v->balance;
    }
    return 1;
}

/* ---- the two closing entries ---- */

size_t gz_xq_encode(const gz_xq_t *q, uint8_t *buf, size_t cap)
{
    uint8_t v[6];
    size_t at = 0;
    if (!q || !buf || !q->saved || q->origin > GZ_XQ_FAILED) return 0;
    v[0] = GZ_XQ_REASON_SAVED; v[1] = q->origin;
    gz_put_u32(v + 2, q->t_req);
    if (gz_rec_put(buf, cap, &at, 2, v, 6) != GZ_OK) return 0;
    if (!q->delivered) return at;
    v[0] = GZ_XQ_REASON_DELIVERED;
    gz_put_u32(v + 1, q->t_sent);
    if (gz_rec_put(buf, cap, &at, 4, v, 5) != GZ_OK) return 0;
    return at;
}

int gz_xq_decode(const uint8_t *bytes, size_t len, gz_xq_t *q)
{
    gz_bytes_t s, v;
    uint64_t type, l;
    size_t at = 0;
    if (!bytes || !q) return 0;
    s.data = bytes; s.len = len;
    if (!gz_rec_valid(s)) return 0;
    while (at < len) {
        size_t a = gz_bigsize_get(bytes + at, len - at, &type), b;
        if (!a) return 0;
        if (type != 2 && type != 4 && !(type & 1u)) return 0;                               /* an unknown even field */
        b = gz_bigsize_get(bytes + at + a, len - at - a, &l);
        if (!b) return 0;
        at += a + b + (size_t)l;
    }
    gz_xq_t r;
    memset(&r, 0, sizeof r);
    if (gz_rec_find(s, 2, &v) != 1 || v.len != 6 || v.data[0] != GZ_XQ_REASON_SAVED || v.data[1] > GZ_XQ_FAILED)
        return 0;
    r.saved = 1;
    r.origin = v.data[1];
    r.t_req = gz_get_u32(v.data + 2);
    int f = gz_rec_find(s, 4, &v);
    if (f < 0) return 0;
    if (f == 1) {
        if (v.len != 5 || v.data[0] != GZ_XQ_REASON_DELIVERED) return 0;
        r.delivered = 1;
        r.t_sent = gz_get_u32(v.data + 1);
    }
    *q = r;
    return 1;
}

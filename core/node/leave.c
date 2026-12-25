/* The member's leaving, wired: see leave.h (docs/SLICE-3-PLAN.md 7.2, 7.3;
 * piece S3-4). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. */
#include "leave.h"
#include "gazpacho/exit_force.h"
#include <string.h>

static void lv_consts(const gz_lv_facts_t *f, gz_xq_consts_t *k)
{
    gz_xq_consts_signet(k);
    if (f->A) k->A = f->A;   /* the plan's own allowance (exit_plan), never loosened below it */
}

int gz_lv_dates(const gz_lv_facts_t *f, uint32_t *force_by, uint32_t *ask_by)
{
    gz_xf_consts_t xk;
    gz_xq_consts_t k;
    uint32_t na, sb, fb, sc, ab;
    if (!f || !f->have_plan || !f->end_height || !f->n_tree) return 0;                  /* RULE-NODE:LV_DATES_OWN_PLAN */
    lv_consts(f, &k);
    memset(&xk, 0, sizeof xk);
    xk.B = f->B;
    xk.A = k.A;
    xk.M_host = f->M_host;
    xk.pay_stop = k.A;
    xk.notice_lead = 1;      /* not used by host_force_by */
    if (gz_xf_dates(f->end_height, f->n_tree, &xk, &na, &sb, &fb, &sc) != GZ_XF_OK) return 0;
    if (gz_xq_ask_by(fb, &k, &ab) != GZ_XQ_OK) return 0;
    if (force_by) *force_by = fb;
    if (ask_by) *ask_by = ab;
    return 1;
}

/* The channel given back after a request that was not saved: it works
 * again. What the chain said (ended) is kept. */
static void lv_give_back(gz_lv_t *lv)
{
    gz_xq_t keep = lv->q;
    lv->freeze_on = 0;
    lv->freeze_ms = 0;
    if (keep.saved) return;
    gz_xq_abandon(&lv->q);                                                              /* RULE-NODE:LV_REFUSAL_GIVES_BACK */
    lv->q.ended = keep.ended;
    lv->q.end = keep.end;
    lv->q.end_height = keep.end_height;
}

static int lv_stake(const gz_lv_facts_t *f)
{
    return f->own_sat > 0 || f->host_sat > 0 || f->own_htlcs > 0 || f->host_htlcs > 0;
}

static uint32_t lv_in_flight(const gz_lv_facts_t *f)
{
    uint32_t n = f->own_htlcs > f->host_htlcs ? f->own_htlcs : f->host_htlcs;
    return n + (f->pending ? 1u : 0u);
}

/* The seconds the pre-freeze has lasted, on the node's clock. A clock that
 * went back counts as the whole wait: the wait can only end sooner. */
static uint32_t lv_waited(const gz_lv_t *lv, const gz_lv_facts_t *f, const gz_xq_consts_t *k)
{
    uint64_t s;
    if (!lv->freeze_on) return 0;
    if (f->now_ms < lv->freeze_ms) return k->prefreeze_s;                               /* RULE-NODE:LV_WAIT_CLOCK_BACK */
    s = (f->now_ms - lv->freeze_ms) / 1000u;
    return s > UINT32_MAX ? UINT32_MAX : (uint32_t)s;
}

static void lv_ask_in(const gz_lv_t *lv, const gz_lv_facts_t *f, uint8_t origin, const gz_xq_consts_t *k,
                      gz_xq_ask_in_t *in, int *no_plan)
{
    memset(in, 0, sizeof *in);
    *no_plan = 0;
    in->tip = f->tip;
    in->origin = origin;
    if (origin != GZ_XQ_PERSON) return;
    if (!gz_lv_dates(f, NULL, &in->ask_by)) *no_plan = 1;
    in->stake = (uint8_t)lv_stake(f);
    in->close_held = f->close_held;
    in->in_flight = lv_in_flight(f);
    in->waited_s = lv_waited(lv, f, k);
}

static gz_lv_ask_t lv_ask_map(gz_xq_ask_t r)
{
    switch (r) {
    case GZ_XQ_ASK_SAVE: return GZ_LV_ASK_ACCEPT;
    case GZ_XQ_ASK_WAIT: return GZ_LV_ASK_WAIT;
    case GZ_XQ_ASK_HELD: return GZ_LV_ASK_HELD;
    case GZ_XQ_ASK_LATE: return GZ_LV_ASK_LATE;
    case GZ_XQ_ASK_NO_STAKE: return GZ_LV_ASK_NO_STAKE;
    case GZ_XQ_ASK_CLOSE_HELD: return GZ_LV_ASK_CLOSE_HELD;
    case GZ_XQ_ASK_ENDED: return GZ_LV_ASK_ENDED;
    default: return GZ_LV_ASK_BAD;
    }
}

gz_lv_ask_t gz_lv_ask(gz_lv_t *lv, const gz_lv_facts_t *f, uint8_t origin)
{
    gz_xq_consts_t k;
    gz_xq_ask_in_t in;
    gz_lv_ask_t a;
    int no_plan;
    if (!lv || !f || origin > GZ_XQ_FAILED) return GZ_LV_ASK_BAD;
    lv_consts(f, &k);
    if (lv->q.ended) {
        lv_give_back(lv);
        return GZ_LV_ASK_ENDED;
    }
    if (lv->q.saved) return GZ_LV_ASK_HELD;                                             /* T_req stands */
    if (f->tip == 0) {                                                                  /* RULE-NODE:LV_ASK_NEEDS_TIP */
        lv_give_back(lv);
        return GZ_LV_ASK_NO_TIP;
    }
    lv_ask_in(lv, f, origin, &k, &in, &no_plan);
    if (no_plan) {                                                                      /* RULE-NODE:LV_ASK_NEEDS_PLAN */
        lv_give_back(lv);
        return GZ_LV_ASK_NO_PLAN;
    }
    a = lv_ask_map(gz_xq_ask(&lv->q, &k, &in));
    if (a == GZ_LV_ASK_WAIT) {
        if (!lv->freeze_on) {                                                           /* RULE-NODE:LV_WAIT_FROM_FIRST_CALL */
            lv->freeze_on = 1;
            lv->freeze_ms = f->now_ms;
        }
        return a;
    }
    if (a == GZ_LV_ASK_ACCEPT) {
        lv->freeze_on = 0;
        return a;
    }
    lv_give_back(lv);
    return a;
}

int gz_lv_waiting(const gz_lv_t *lv)
{
    return lv && lv->freeze_on && !lv->q.saved;
}

void gz_lv_reload(gz_lv_t *lv, const gz_xq_t *saved)
{
    gz_xq_t keep;
    if (!lv) return;
    keep = lv->q;
    memset(&lv->q, 0, sizeof lv->q);
    if (saved && saved->saved) {
        lv->q.origin = saved->origin;
        lv->q.saved = 1;
        lv->q.t_req = saved->t_req;
        lv->q.delivered = saved->delivered;
        lv->q.t_sent = saved->delivered ? saved->t_sent : 0;
    }
    lv->q.ended = keep.ended;
    lv->q.end = keep.end;
    lv->q.end_height = keep.end_height;
    lv->freeze_on = 0;
    lv->freeze_ms = 0;
    lv->sent_on_link = 0;
}

int gz_lv_frozen(const gz_lv_t *lv)
{
    return !lv || !gz_xq_may_update(&lv->q);                                            /* RULE-NODE:LV_FROZEN */
}

gz_lv_send_t gz_lv_send(gz_lv_t *lv, const gz_lv_facts_t *f)
{
    gz_xq_consts_t k;
    gz_xq_send_t r;
    if (!lv || !f) return GZ_LV_SEND_NONE;
    if (f->tip == 0) return GZ_LV_SEND_NONE;                 /* T_sent is a height: none without a tip */
    if (lv->sent_on_link) return GZ_LV_SEND_NONE;                                       /* RULE-NODE:LV_ONCE_PER_CONNECTION */
    lv_consts(f, &k);
    r = gz_xq_send(&lv->q, &k, f->tip, f->live ? 1 : 0);                                /* RULE-NODE:LV_SEND_LIVE_ONLY */
    if (r == GZ_XQ_SEND_SAVE_FIRST) {
        lv->sent_on_link = 1;
        return GZ_LV_SEND_SAVE_FIRST;
    }
    if (r == GZ_XQ_SEND_NOW) {
        lv->sent_on_link = 1;
        return GZ_LV_SEND_NOW;
    }
    return GZ_LV_SEND_NONE;
}

void gz_lv_link_down(gz_lv_t *lv)
{
    if (lv) lv->sent_on_link = 0;
}

/* ---- the channel output's spend ---- */

static void lv_reopen(gz_lv_t *lv)
{
    lv->q.ended = 0;
    lv->q.end = 0;
    lv->q.end_height = 0;
}

gz_xq_end_t gz_lv_spent(gz_lv_t *lv, const gz_lv_facts_t *f, gz_lv_spender_t by, uint32_t conf,
                        const uint8_t txid[32])
{
    gz_xq_spend_t s;
    int same;
    if (!lv || !f || (by != GZ_LV_SP_NONE && !txid)) return GZ_XQ_END_OPEN;
    same = by != GZ_LV_SP_NONE && lv->sp != GZ_LV_SP_NONE && memcmp(lv->sp_txid, txid, 32) == 0;
    if (lv->q.ended && lv->sp != GZ_LV_SP_NONE && lv->sp_conf > 0) {
        /* A confirmed spend ended the request. It stands against a second "answer" that is not in the chain
         * (another transaction, unconfirmed): nothing changes. It falls only when the chain view says so: the
         * output unspent again, the same spender back to no confirmation, or another spender confirmed in its
         * place (a reorganisation). */
        if (by != GZ_LV_SP_NONE && !same && conf == 0) return (gz_xq_end_t)lv->q.end;   /* RULE-NODE:LV_FIRST_ANSWER_STANDS */
        if (by == GZ_LV_SP_NONE || conf == 0 || !same) lv_reopen(lv);                   /* RULE-NODE:LV_REORG_REOPENS */
    }
    lv->sp = (uint8_t)by;
    lv->sp_conf = by == GZ_LV_SP_NONE ? 0 : conf;
    if (by == GZ_LV_SP_NONE) {
        memset(lv->sp_txid, 0, 32);
        return lv->q.ended ? (gz_xq_end_t)lv->q.end : GZ_XQ_END_OPEN;
    }
    memcpy(lv->sp_txid, txid, 32);
    memset(&s, 0, sizeof s);
    s.confs = conf;
    switch (by) {
    case GZ_LV_SP_HOST_CURRENT:
    case GZ_LV_SP_HOST_PREVIOUS:
        /* Its txid is that of a commitment the member co-signed and has not revoked: the transaction's
         * outputs and fee are the co-signed ones (a txid commits to them) */
        s.kind = GZ_XQ_SPEND_HOST_COMMIT;
        s.cosigned = 1;                                                                 /* RULE-NODE:LV_COSIGNED_BY_TXID */
        s.want_value = f->host_sat ? (f->host_sat < 330u ? 330u : f->host_sat) : 0;
        s.member_value = s.want_value;
        s.member_script = 1;
        break;
    case GZ_LV_SP_HOST_REVOKED:
        s.kind = GZ_XQ_SPEND_HOST_COMMIT;
        s.secret_held = 1;                                                              /* RULE-NODE:LV_REVOKED_NOT_ANSWER */
        break;
    case GZ_LV_SP_OWN: s.kind = GZ_XQ_SPEND_OWN_COMMIT; break;
    case GZ_LV_SP_PAYOUT: s.kind = GZ_XQ_SPEND_PAYOUT; break;
    default:
        /* A transaction the member's records do not know: offered as the host's answer, it is one the member
         * did not co-sign (refused while unconfirmed; unexplained once confirmed). A restored wallet cannot
         * know its host's commitments: 6.7's stated risk, in the core. */
        s.kind = GZ_XQ_SPEND_HOST_COMMIT;
        s.cosigned = 0;                                                                 /* RULE-NODE:LV_UNKNOWN_NOT_COSIGNED */
        break;
    }
    return gz_xq_spent(&lv->q, &s, f->tip);
}

/* ---- the duty ---- */

static void lv_duty_in(const gz_lv_t *lv, const gz_lv_facts_t *f, int crediting, gz_xd_chan_t *ch, gz_xd_in_t *in)
{
    memset(ch, 0, sizeof *ch);
    memset(in, 0, sizeof *in);
    ch->own_msat = f->own_sat * 1000u;
    ch->host_msat = f->host_sat * 1000u;
    ch->own_htlcs = f->own_htlcs;
    ch->host_htlcs = f->host_htlcs;
    ch->pending = (uint8_t)(f->pending || crediting);        /* the payment offered is an update under way */
    ch->restored = f->restored;
    in->tip = f->tip;
    in->interval = f->interval;
    in->bury = f->bury;
    in->towers = f->towers;
    in->n_towers = f->n_towers;
    switch ((gz_lv_spender_t)lv->sp) {
    case GZ_LV_SP_NONE: in->spend.kind = GZ_XD_SPEND_NONE; break;
    case GZ_LV_SP_PAYOUT: in->spend.kind = GZ_XD_SPEND_PAYOUT; break;
    case GZ_LV_SP_HOST_CURRENT:
    case GZ_LV_SP_HOST_PREVIOUS:
    case GZ_LV_SP_OWN: in->spend.kind = GZ_XD_SPEND_CURRENT; break;
    case GZ_LV_SP_HOST_REVOKED: in->spend.kind = GZ_XD_SPEND_REVOKED; break;            /* RULE-NODE:LV_REVOKED_IS_BREACH */
    default: in->spend.kind = GZ_XD_SPEND_UNEXPLAINED; break;
    }
    in->spend.depth = lv->sp_conf;                           /* the chain view's depth now: a reorg lowers it */
    if (in->spend.kind == GZ_XD_SPEND_REVOKED) {
        in->outs = f->outs;
        in->n_outs = f->n_outs;
        in->n_pay = f->n_pay;                                /* the penalty record's ladders, never the chain's count */
    }
    in->payout_at_e = f->wait_value;
}

gz_xd_credit_t gz_lv_credit(const gz_lv_t *lv, const gz_lv_facts_t *f)
{
    gz_xd_chan_t ch;
    gz_xd_in_t in;
    if (!lv || !f) return GZ_XD_CREDIT_ARGUMENT;
    if (f->factory_ended) return GZ_XD_CREDIT_CLOSED;                                  /* RULE-NODE:LV_FACTORY_ENDED_NO_CREDIT */
    lv_duty_in(lv, f, 1, &ch, &in);
    return gz_xd_credit(&ch, &in, f->armed ? 1 : 0);                                    /* RULE-NODE:LV_CREDIT_ASKS_DUTY */
}

unsigned gz_lv_hold(const gz_lv_t *lv, const gz_lv_facts_t *f, gz_xd_credit_t *why)
{
    gz_xd_credit_t r = gz_lv_credit(lv, f);
    unsigned h = 0;
    if (why) *why = r;
    if (gz_lv_frozen(lv)) h |= GZ_LV_HOLD_NEW;                                          /* RULE-NODE:LV_FROZEN_HOLDS_NEW */
    if (r != GZ_XD_CREDIT_YES) h |= GZ_LV_HOLD_NEW | GZ_LV_HOLD_RELEASE;                /* RULE-NODE:LV_NO_CREDIT_HOLDS */
    return h;
}

/* ---- the view ---- */

void gz_lv_view(const gz_lv_t *lv, const gz_lv_facts_t *f, gz_lv_view_t *v)
{
    gz_xq_consts_t k;
    gz_xq_view_t qv;
    gz_xd_chan_t ch;
    gz_xd_in_t in;
    uint32_t due;
    if (!v) return;
    memset(v, 0, sizeof *v);
    if (!lv || !f) return;
    lv_consts(f, &k);
    if (f->have_plan) v->end_height = f->end_height;
    (void)gz_lv_dates(f, NULL, &v->ask_by);
    /* S3-R3: what a person's request would be answered now, asked of the core on a copy (nothing changes) */
    {
        gz_lv_t probe = *lv;
        gz_lv_facts_t pf = *f;
        gz_lv_ask_t a;
        probe.freeze_on = 1;
        probe.freeze_ms = 0;
        pf.now_ms = (uint64_t)k.prefreeze_s * 1000u;         /* as if the wait were over */
        a = gz_lv_ask(&probe, &pf, GZ_XQ_PERSON);
        v->may_ask = (uint8_t)(a == GZ_LV_ASK_ACCEPT);
        v->ask_why = (uint8_t)a;
    }
    if (lv->q.ended && lv->q.saved) v->request = GZ_LV_REQ_ENDED;
    else if (lv->q.delivered) v->request = GZ_LV_REQ_SENT;
    else if (lv->q.saved) v->request = GZ_LV_REQ_SAVED;
    else if (lv->freeze_on) v->request = GZ_LV_REQ_FREEZING;
    v->ended_how = lv->q.ended ? lv->q.end : 0;
    if (lv->q.saved) v->t_req = lv->q.t_req;
    if (lv->q.delivered) v->t_sent = lv->q.t_sent;
    if (gz_xq_answer_due(&lv->q, &k, &due) == GZ_XQ_OK) v->answer_due = due;
    memset(&qv, 0, sizeof qv);
    qv.tip = f->tip;
    qv.end_height = f->have_plan ? f->end_height : 0;        /* no plan: waiting only */
    qv.n = f->n_missing;
    /* inside: no CONFIRMED spend of the channel output, no confirmed close or move (CH-21) */
    qv.inside = (uint8_t)((lv->sp == GZ_LV_SP_NONE || lv->sp_conf == 0) && !f->factory_ended);   /* RULE-NODE:LV_INSIDE */
    qv.balance = f->own_sat;
    qv.wait_value = f->wait_value;
    (void)gz_xq_unanswered(&lv->q, &k, &qv, &v->offer);
    lv_duty_in(lv, f, 0, &ch, &in);
    v->duty_known = (uint8_t)(gz_xd_duty(&ch, &in, &v->duty) == GZ_XD_OK);
    if (v->duty_known && f->factory_ended) v->duty.closed = 1;
}

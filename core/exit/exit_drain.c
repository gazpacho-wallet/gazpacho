/* The in-host drain: the drained state and the watch duty's end and return
 * (exit_drain.h; spec/exit.md 6.1, 6.4; docs/SLICE-3-PLAN.md S3-R6, piece
 * S3-5). Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/exit_drain.h"
#include <string.h>

#define PPM_DIV 1000000u

/* amt + floor(amt * ppm / 10^6), exactly, with ppm <= 10^6 (no overflow for any uint64 amt below 2^63) */
static uint64_t with_fee(uint64_t amt, uint32_t ppm)
{
    uint64_t prop = (amt / PPM_DIV) * ppm + ((amt % PPM_DIV) * ppm) / PPM_DIV;
    return amt + prop;
}

gz_xd_err_t gz_xd_drain_amount(uint64_t balance_msat, uint64_t fee_base_msat, uint32_t fee_ppm,
                               uint64_t *amt_out, uint64_t *fee_msat, uint64_t *residue_msat)
{
    if (!amt_out || !fee_msat || !residue_msat || fee_ppm > GZ_XD_MAX_PPM || balance_msat > (UINT64_MAX >> 2))
        return GZ_XD_ARGUMENT;
    *amt_out = 0; *fee_msat = 0; *residue_msat = 0;
    if (balance_msat <= fee_base_msat) return GZ_XD_NOTHING;                                 /* RULE:S3D_DRAIN_COVERS_BASE */
    uint64_t room = balance_msat - fee_base_msat;
    /* with_fee is increasing in amt: the largest amt with with_fee(amt) <= room, by bisection over [0, room] */
    uint64_t lo = 0, hi = room;
    while (lo < hi) {
        uint64_t mid = lo + (hi - lo + 1) / 2;
        if (with_fee(mid, fee_ppm) <= room) lo = mid;                                       /* RULE:S3D_DRAIN_LARGEST */
        else hi = mid - 1;
    }
    *amt_out = lo;
    *fee_msat = fee_base_msat + (with_fee(lo, fee_ppm) - lo);
    *residue_msat = balance_msat - lo - *fee_msat;
    return GZ_XD_OK;
}

int gz_xd_drained(const gz_xd_chan_t *ch)
{
    if (!ch || ch->restored) return 0;                                                      /* RULE:S3D_RESTORED_NEVER */
    if (ch->own_msat / 1000u != 0 || ch->host_msat / 1000u != 0) return 0;                  /* RULE:S3D_BOTH_ABSENT */
    if (ch->own_htlcs || ch->host_htlcs) return 0;                                          /* RULE:S3D_NOTHING_IN_FLIGHT */
    if (ch->pending) return 0;                                                              /* RULE:S3D_NO_UPDATE */
    return 1;
}

gz_xd_fate_t gz_xd_fate(const gz_xd_out_t *o, uint32_t bury)
{
    if (!o || !bury) return GZ_XD_FATE_UNKNOWN;
    int buried = o->depth >= bury;                                                          /* RULE:S3D_FATE_BURIED */
    switch (o->role) {
    case GZ_XD_ROLE_ANCHOR:
        return GZ_XD_FATE_DONE;                                                             /* RULE:S3D_FATE_ANCHOR */
    case GZ_XD_ROLE_TO_REMOTE:
        if (o->by == GZ_XD_BY_NONE || o->by == GZ_XD_BY_OUR_CLAIM) return GZ_XD_FATE_DONE; /* RULE:S3D_FATE_OURS */
        return GZ_XD_FATE_UNKNOWN;
    case GZ_XD_ROLE_PAYMENT:
        if (o->by == GZ_XD_BY_HOST_HTLC) return GZ_XD_FATE_CHILD;                          /* RULE:S3D_FATE_SECOND_STAGE */
        if (o->by == GZ_XD_BY_OUR_CLAIM) return buried ? GZ_XD_FATE_DONE : GZ_XD_FATE_WATCH; /* RULE:S3D_FATE_CLAIM */
        break;
    case GZ_XD_ROLE_TO_LOCAL:
    case GZ_XD_ROLE_SECOND_STAGE:
        if (o->by == GZ_XD_BY_HOST_DELAY) return buried ? GZ_XD_FATE_LOST : GZ_XD_FATE_LOSING; /* RULE:S3D_FATE_LOST */
        break;
    default:
        return GZ_XD_FATE_UNKNOWN;
    }
    if (o->by == GZ_XD_BY_NONE) return GZ_XD_FATE_WATCH;                                    /* RULE:S3D_FATE_UNSPENT */
    if (o->by == GZ_XD_BY_OUR_PENALTY) return buried ? GZ_XD_FATE_DONE : GZ_XD_FATE_WATCH;  /* RULE:S3D_FATE_PENALTY */
    return GZ_XD_FATE_UNKNOWN;                                                              /* RULE:S3D_FATE_UNKNOWN */
}

/* 1 when outs lists an output of this role and pay_index */
static int listed(const gz_xd_in_t *in, uint8_t role, uint32_t pay_index)
{
    for (size_t j = 0; j < in->n_outs; j++)
        if (in->outs[j].role == role && in->outs[j].pay_index == pay_index) return 1;      /* RULE:S3D_LISTED */
    return 0;
}

/* On a breach: d->owed, d->missing, d->escalate; 1 when resolved: the to_local and every payment output 0 to
 * n_pay - 1 listed, every output DONE or LOST, and every payment output the host's HTLC transaction spent has its
 * second-stage output listed (and so resolved too). An output not listed is missing: owed, never spent. */
static int breach_resolved(const gz_xd_in_t *in, gz_xd_duty_t *d)
{
    int to_local = 0;
    for (size_t i = 0; i < in->n_outs; i++) {
        const gz_xd_out_t *o = &in->outs[i];
        gz_xd_fate_t f = gz_xd_fate(o, in->bury);
        if (o->role == GZ_XD_ROLE_TO_LOCAL) to_local = 1;                                  /* RULE:S3D_BREACH_TO_LOCAL */
        if (f == GZ_XD_FATE_LOST || f == GZ_XD_FATE_UNKNOWN || f == GZ_XD_FATE_LOSING)
            d->escalate = 1;                                                                /* RULE:S3D_BREACH_ESCALATE */
        if (f == GZ_XD_FATE_CHILD) {
            /* owed on its second stage (the same pay_index): that entry carries the duty once listed */
            if (!listed(in, GZ_XD_ROLE_SECOND_STAGE, o->pay_index)) {                     /* RULE:S3D_CHILD_MATCH */
                d->owed++;                                                                  /* RULE:S3D_CHILD_OWED */
                d->missing++;
            }
        } else if (f == GZ_XD_FATE_WATCH || f == GZ_XD_FATE_UNKNOWN || f == GZ_XD_FATE_LOSING) {
            d->owed++;                                                                      /* RULE:S3D_BREACH_OWED */
        }
    }
    if (!to_local) {
        d->owed++;                                                                          /* RULE:S3D_BREACH_NO_TO_LOCAL */
        d->missing++;
    }
    for (uint32_t p = 0; p < in->n_pay; p++)
        if (!listed(in, GZ_XD_ROLE_PAYMENT, p)) {                                           /* RULE:S3D_PAY_LISTED */
            d->owed++;                                                                      /* RULE:S3D_PAY_MISSING */
            d->missing++;
        }
    return d->owed == 0;
}

static int input_ok(const gz_xd_chan_t *ch, const gz_xd_in_t *in)
{
    if (!ch || !in || !in->interval || !in->bury) return 0;
    if (in->n_towers > GZ_XD_MAX_TOWERS || (in->n_towers && !in->towers)) return 0;
    if (in->n_outs > GZ_XD_MAX_OUTS || (in->n_outs && !in->outs)) return 0;
    if (in->spend.kind > GZ_XD_SPEND_CLOSED || in->n_pay > GZ_XD_MAX_PAY) return 0;
    for (size_t i = 0; i < in->n_towers; i++)
        if (in->towers[i].acked > in->towers[i].blobs) return 0;                           /* RULE:S3D_INPUT_ACKED */
    for (size_t i = 0; i < in->n_outs; i++) {
        const gz_xd_out_t *o = &in->outs[i];
        if (o->role > GZ_XD_ROLE_ANCHOR || o->by > GZ_XD_BY_UNKNOWN) return 0;
        if ((o->role == GZ_XD_ROLE_PAYMENT || o->role == GZ_XD_ROLE_SECOND_STAGE) && o->pay_index >= in->n_pay)
            return 0;                                                                       /* RULE:S3D_INPUT_PAY_INDEX */
    }
    return 1;
}

gz_xd_err_t gz_xd_duty(const gz_xd_chan_t *ch, const gz_xd_in_t *in, gz_xd_duty_t *d)
{
    if (!d) return GZ_XD_ARGUMENT;
    memset(d, 0, sizeof *d);
    if (!input_ok(ch, in)) return GZ_XD_ARGUMENT;
    uint8_t kind = in->spend.kind;
    int buried = in->spend.depth >= in->bury;
    d->closed = (uint8_t)(kind != GZ_XD_SPEND_NONE);                                        /* RULE:S3D_CLOSED */
    if ((kind == GZ_XD_SPEND_PAYOUT || kind == GZ_XD_SPEND_CURRENT) && buried) return GZ_XD_OK; /* RULE:S3D_SPENT_ENDS_ALL */
    if (kind == GZ_XD_SPEND_CLOSED && buried) return GZ_XD_OK;                              /* RULE:S3D_CLOSED_ENDS_ALL */
    uint64_t by = (uint64_t)in->tip + in->interval;
    /* a breach (or an unexplained spend) confirmed at depth d, at tip - d + 1: its penalty is due by that height
     * plus the interval (watchtower.md 2.2's send_by_delta), before the host's delay leaf (W after it); in the
     * mempool (d = 0) the bound, tip + 1 + interval, is above tip + interval and changes nothing */
    if (kind == GZ_XD_SPEND_REVOKED || kind == GZ_XD_SPEND_UNEXPLAINED) {
        uint64_t end = (uint64_t)in->tip + 1u + in->interval;
        uint64_t lim = end > in->spend.depth ? end - in->spend.depth : 1u;                  /* RULE:S3D_BREACH_DATE */
        if (lim < by) by = lim;
    }
    if (by > UINT32_MAX) by = UINT32_MAX;
    /* watchtower.md 2.5: every counting tower that still holds a blob of the channel (acknowledged, retain_until not
     * past the tip) caps the date at its earliest retain_until less 144, working or not; it works (covers) only with
     * every blob acknowledged and that cap ahead of the tip */
    for (size_t i = 0; i < in->n_towers; i++) {
        const gz_xd_tower_t *t = &in->towers[i];
        if (!t->counts) continue;                                                           /* RULE:S3D_TOWER_COUNTS */
        if (!t->acked || t->retain_until < in->tip) continue;                               /* RULE:S3D_TOWER_HOLDS */
        /* a date already past, never 0 ("none"): RULE:S3D_TOWER_MARGIN */
        uint32_t cap = t->retain_until > GZ_XD_TOWER_MARGIN ? t->retain_until - GZ_XD_TOWER_MARGIN : 1u;
        if (cap < by) by = cap;                                                             /* RULE:S3D_TOWER_CAP */
        if (t->acked == t->blobs && cap > in->tip) d->towers_covering++;                    /* RULE:S3D_TOWER_WORKS */
    }
    d->drained = (uint8_t)gz_xd_drained(ch);
    d->payout_watch = 1;                                                                    /* RULE:S3D_PAYOUT_WATCH_STAYS */
    d->keep_copies = 1;                                                                     /* RULE:S3D_KEEP_COPIES */
    d->payout_at_e = in->payout_at_e;
    if (kind == GZ_XD_SPEND_REVOKED) {
        d->breach = (uint8_t)!breach_resolved(in, d);                                       /* RULE:S3D_BREACH_HOLDS */
        d->drained = 0;
        if (!d->breach) {                                                                   /* resolved: nothing left */
            uint8_t esc = d->escalate;
            memset(d, 0, sizeof *d);
            d->closed = 1;
            d->escalate = esc;
            return GZ_XD_OK;
        }
        /* the payouts at E spend the channel output: gone only once the revoked commitment is buried. In a
         * mempool or below B it can still leave the chain, and the payout at E is then the member's again
         * (audit fab-s3, #399 L2) */
        d->payout_watch = (uint8_t)(in->spend.depth < in->bury);                            /* RULE:S3D_BREACH_PAYOUT_WATCH */
        d->penalty_duty = 1;
    } else if (kind == GZ_XD_SPEND_UNEXPLAINED) {
        d->escalate = 1;                                                                    /* RULE:S3D_UNEXPLAINED */
        d->drained = 0;
        d->penalty_duty = 1;
    } else {
        d->not_owed = d->drained;                                                           /* RULE:S3D_NOT_OWED */
        d->penalty_duty = (uint8_t)!d->drained;                                             /* RULE:S3D_DUTY_ENDS */
    }
    if (!d->penalty_duty) return GZ_XD_OK;
    d->watch_by = (uint32_t)by;
    return GZ_XD_OK;
}

gz_xd_credit_t gz_xd_credit(const gz_xd_chan_t *ch, const gz_xd_in_t *in, int armed)
{
    gz_xd_duty_t d;
    if (gz_xd_duty(ch, in, &d) != GZ_XD_OK) return GZ_XD_CREDIT_ARGUMENT;
    if (in->spend.kind == GZ_XD_SPEND_REVOKED) return GZ_XD_CREDIT_BREACH;                 /* RULE:S3D_RETURN_BREACH */
    if (in->spend.kind == GZ_XD_SPEND_UNEXPLAINED) return GZ_XD_CREDIT_UNEXPLAINED;        /* RULE:S3D_RETURN_UNEXPLAINED */
    if (d.closed) return GZ_XD_CREDIT_CLOSED;                                               /* RULE:S3D_RETURN_CLOSED */
    /* a restored channel and one with a saved close request sign and release nothing: asked here too, so a
     * caller that asks only this gate is answered no (audit fab-s3, #399 L3) */
    if (ch->restored) return GZ_XD_CREDIT_RESTORED;                                         /* RULE:S3D_RETURN_RESTORED */
    if (ch->closing) return GZ_XD_CREDIT_CLOSING;                                           /* RULE:S3D_RETURN_CLOSING */
    if (!d.penalty_duty) return GZ_XD_CREDIT_NO_DUTY;                                       /* RULE:S3D_RETURN_DUTY */
    if (!armed) return GZ_XD_CREDIT_UNARMED;                                                /* RULE:S3D_RETURN_ARMED */
    if (in->n_towers && !d.towers_covering) return GZ_XD_CREDIT_NO_TOWER;                   /* RULE:S3D_RETURN_TOWER */
    if (d.watch_by <= in->tip) return GZ_XD_CREDIT_UNCOVERED;                               /* RULE:S3D_RETURN_COVERED */
    return GZ_XD_CREDIT_YES;
}

int gz_xd_may_credit(const gz_xd_chan_t *ch, const gz_xd_in_t *in, int armed)
{
    return gz_xd_credit(ch, in, armed) == GZ_XD_CREDIT_YES;
}

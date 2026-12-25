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
        if (o->by == GZ_XD_BY_HOST_DELAY) return GZ_XD_FATE_LOST;                          /* RULE:S3D_FATE_LOST */
        break;
    default:
        return GZ_XD_FATE_UNKNOWN;
    }
    if (o->by == GZ_XD_BY_NONE) return GZ_XD_FATE_WATCH;                                    /* RULE:S3D_FATE_UNSPENT */
    if (o->by == GZ_XD_BY_OUR_PENALTY) return buried ? GZ_XD_FATE_DONE : GZ_XD_FATE_WATCH;  /* RULE:S3D_FATE_PENALTY */
    return GZ_XD_FATE_UNKNOWN;                                                              /* RULE:S3D_FATE_UNKNOWN */
}

/* On a breach: d->owed, d->escalate; 1 when resolved: the to_local listed, every output DONE or LOST, and every
 * payment output the host's HTLC transaction spent has its second-stage output listed (and so resolved too). */
static int breach_resolved(const gz_xd_in_t *in, gz_xd_duty_t *d)
{
    int to_local = 0;
    for (size_t i = 0; i < in->n_outs; i++) {
        const gz_xd_out_t *o = &in->outs[i];
        gz_xd_fate_t f = gz_xd_fate(o, in->bury);
        if (o->role == GZ_XD_ROLE_TO_LOCAL) to_local = 1;                                  /* RULE:S3D_BREACH_TO_LOCAL */
        if (f == GZ_XD_FATE_LOST || f == GZ_XD_FATE_UNKNOWN) d->escalate = 1;              /* RULE:S3D_BREACH_ESCALATE */
        if (f == GZ_XD_FATE_CHILD) {
            /* owed on its second stage (the same pay_index): that entry carries the duty once listed */
            int listed = 0;
            for (size_t j = 0; j < in->n_outs; j++)
                if (in->outs[j].role == GZ_XD_ROLE_SECOND_STAGE && in->outs[j].pay_index == o->pay_index)
                    listed = 1;                                                             /* RULE:S3D_CHILD_MATCH */
            if (!listed) d->owed++;                                                         /* RULE:S3D_CHILD_OWED */
        } else if (f == GZ_XD_FATE_WATCH || f == GZ_XD_FATE_UNKNOWN) {
            d->owed++;                                                                      /* RULE:S3D_BREACH_OWED */
        }
    }
    if (!to_local) d->owed++;                                                               /* RULE:S3D_BREACH_NO_TO_LOCAL */
    return d->owed == 0;
}

static int input_ok(const gz_xd_chan_t *ch, const gz_xd_in_t *in)
{
    if (!ch || !in || !in->interval || !in->bury) return 0;
    if (in->n_towers > GZ_XD_MAX_TOWERS || (in->n_towers && !in->towers)) return 0;
    if (in->n_outs > GZ_XD_MAX_OUTS || (in->n_outs && !in->outs)) return 0;
    if (in->spend.kind > GZ_XD_SPEND_UNEXPLAINED) return 0;
    for (size_t i = 0; i < in->n_outs; i++)
        if (in->outs[i].role > GZ_XD_ROLE_ANCHOR || in->outs[i].by > GZ_XD_BY_UNKNOWN) return 0;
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
    /* the towers that cover: counting, acknowledged, retention less 144 ahead of the tip */
    uint64_t by = (uint64_t)in->tip + in->interval;
    if (by > UINT32_MAX) by = UINT32_MAX;
    for (size_t i = 0; i < in->n_towers; i++) {
        const gz_xd_tower_t *t = &in->towers[i];
        if (!t->counts || !t->acked) continue;                                              /* RULE:S3D_TOWER_COUNTS */
        if (t->retain_until <= GZ_XD_TOWER_MARGIN) continue;
        uint32_t cap = t->retain_until - GZ_XD_TOWER_MARGIN;
        if (cap <= in->tip) continue;                                                       /* RULE:S3D_TOWER_LAPSED */
        d->towers_covering++;
        if (cap < by) by = cap;                                                             /* RULE:S3D_TOWER_CAP */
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
        d->payout_watch = 0;               /* the payouts at E spend the channel output, now gone */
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

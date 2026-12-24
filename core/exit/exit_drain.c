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

gz_xd_err_t gz_xd_duty(const gz_xd_chan_t *ch, const gz_xd_in_t *in, gz_xd_duty_t *d)
{
    if (!d) return GZ_XD_ARGUMENT;
    memset(d, 0, sizeof *d);
    if (!ch || !in || !in->interval) return GZ_XD_ARGUMENT;
    if (in->output_spent) return GZ_XD_OK;                                                  /* RULE:S3D_SPENT_ENDS_ALL */
    d->drained = (uint8_t)gz_xd_drained(ch);
    d->payout_watch = 1;                                                                    /* RULE:S3D_PAYOUT_WATCH_STAYS */
    d->keep_copies = 1;                                                                     /* RULE:S3D_KEEP_COPIES */
    d->payout_at_e = in->payout_at_e;
    d->not_owed = d->drained;                                                               /* RULE:S3D_NOT_OWED */
    d->penalty_duty = (uint8_t)(!d->drained || in->breach);                                 /* RULE:S3D_DUTY_ENDS */
    if (!d->penalty_duty) return GZ_XD_OK;
    uint64_t by = (uint64_t)in->tip + in->interval;
    if (by > UINT32_MAX) by = UINT32_MAX;
    if (in->tower_cap && in->tower_cap < by) by = in->tower_cap;                            /* RULE:S3D_TOWER_CAP */
    d->watch_by = (uint32_t)by;
    return GZ_XD_OK;
}

int gz_xd_may_credit(const gz_xd_chan_t *ch, const gz_xd_in_t *in, int armed)
{
    gz_xd_duty_t d;
    if (gz_xd_duty(ch, in, &d) != GZ_XD_OK) return 0;
    if (!d.penalty_duty || !armed) return 0;                                                /* RULE:S3D_RETURN_ARMED */
    return d.watch_by > in->tip;                                                            /* RULE:S3D_RETURN_COVERED */
}

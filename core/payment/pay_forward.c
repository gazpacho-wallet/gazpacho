/* SL2-C3a, the host forwarding out (spec/payment.md PM-10, PM-11 steps 1
 * and 2, PM-12; P3): the onion read, the host's checks in PM-10's order
 * (the stop dates, the terms' payment limits, the incoming delta of S2-D9
 * plus one A), and the `forward` record saved before the outgoing
 * update_add_htlc. These rules protect the host's own money; no member
 * relies on them. Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. */
#include "pay_internal.h"

/* The forward whose outgoing add on `ch` has channel id `id`: one in ch_out's
 * log only (state OUT, not failed down). A forward that lost its add holds
 * no id (pay_fwd_lost): ids are handed out again after a reconnection
 * (BOLT 2), and a stale one would take another forward's fulfil (rule 12). */
gz_pay_fwd_t *pay_fwd_out(gz_pay_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        gz_pay_fwd_t *f = &p->p.fwd[i];
        if (!f->used || f->state == GZ_PAY_FWD_DONE || f->ch_out != ch || f->id_out != id) continue;
        if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID)) {
            gz_che_htlc_t io;
            if (f->state != GZ_PAY_FWD_OUT || f->down_failed || id == GZ_CHE_NONE) continue;
            if (!gz_che_htlc(p->cfg.ch[ch].e, GZ_CH_SIDE_HOST, id, &io) || memcmp(io.hash, f->hash, 32) != 0) continue;
        }
        return f;
    }
    return NULL;
}

/* `f` has no outgoing add on ch_out any more (forgotten, or never re-added):
 * it gives its channel id up. */
void pay_fwd_lost(gz_pay_fwd_t *f)
{
    if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID)) f->id_out = GZ_CHE_NONE;
}

static gz_pay_fwd_t *fwd_in(gz_pay_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        gz_pay_fwd_t *f = &p->p.fwd[i];
        if (f->used && f->ch_in == ch && f->id_in == id) return f;
    }
    return NULL;
}

/* The pending value the host offers on `ch`, in sat (PM-10 step 5): what it
 * forwards, and its own payments to that member (HP-4). */
uint64_t pay_offered(const gz_pay_t *p, uint32_t ch)
{
    uint64_t sum = pay_host_offered(p, ch);
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        const gz_pay_fwd_t *f = &p->p.fwd[i];
        if (f->used && f->state != GZ_PAY_FWD_DONE && f->ch_out == ch) sum += f->amt_out;
    }
    return sum;
}

/* PM-10 on the incoming payment `r`, irrevocably committed on its channel:
 * 0 and the hop (and *out_ch), or the code it is failed back with. `self`
 * is a forward already on record for it (a re-add), not counted twice. */
static uint16_t checks(gz_pay_t *p, const gz_pay_in_t *r, const gz_pay_fwd_t *self, gz_pay_hop_t *hop,
                       uint8_t next[GZ_PAY_ONION_LEN], uint32_t *out_ch)
{
    const gz_pay_chan_t *ci = &p->cfg.ch[r->ch], *co;
    uint64_t pend;
    uint32_t k, o = GZ_PAY_MAX_CH;
    uint16_t code;
    memset(hop, 0, sizeof *hop);
    /* 1: the onion, a hop-1 payload */
    code = p->cfg.onion.peel(p->cfg.onion.ctx, r->ch, r->onion, r->hash, hop, next);
    if (code) return code;
    if (hop->final || hop->amt_msat == 0) return GZ_PAY_F_INVALID_ONION_PAYLOAD;
    /* 2: the alias of a live member channel of this host */
    for (k = 0; k < p->cfg.n_ch; k++)
        if (k != r->ch && p->cfg.ch[k].alias == hop->scid) o = k;
    if (o == GZ_PAY_MAX_CH) return GZ_PAY_F_UNKNOWN_NEXT_PEER;
    co = &p->cfg.ch[o];
    *out_ch = o;
    /* HP-9: the host is paying this hash to that member itself: not a second one beside it */
    if (pay_host_pays(p, o, r->hash)) return GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    /* 3: a design-2 factory, the engine usable, the payee connected */
    if (!co->design2 || !co->e->cfg.gate_passed || co->e->p.failed || co->e->p.stopped || !co->connected)
        return GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    /* 4: the stop dates: (a) the payee's, (b) and (c) the payer's (PM-12, PM-D3) */
    if (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYEE) && p->tip >= co->host_stop_credit) return GZ_PAY_F_CHANNEL_DISABLED;
    if (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYER) && (p->tip >= ci->host_stop_credit || hop->cltv > ci->host_force_by))
        return GZ_PAY_F_CHANNEL_DISABLED;
    /* 5: the terms' limits on amt_out, msat; whole satoshis (the channel's unit) */
    if (hop->amt_msat < 1000u * co->payment_min_sat) return GZ_PAY_F_AMOUNT_BELOW_MINIMUM;
    if (hop->amt_msat > 1000u * co->payment_max_sat || hop->amt_msat % 1000u) return GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    pend = pay_offered(p, o) - (self ? self->amt_out : 0);
    if (pend + hop->amt_msat / 1000u > co->max_in_flight_sat) return GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    /* 5a: h_in ≤ tip + CLTV_MAX */
    if ((uint64_t)r->cltv > (uint64_t)p->tip + GZ_PAY_CLTV_MAX) return GZ_PAY_F_EXPIRY_TOO_FAR;
    /* 6: the fee (the hint's, which are the frozen terms of ch_out) */
    if (r->amount > UINT64_MAX / 1000u ||
        r->amount * 1000u < hop->amt_msat + gz_pay_fee_msat(hop->amt_msat, co->fee_base_msat, co->fee_ppm))
        return GZ_PAY_F_FEE_INSUFFICIENT;
    /* 7: the incoming delta (S2-D9 (a) plus one A, PM-D8) at the payer's
     * depth and the larger of M and M_host (PM-OP-5, fail closed), plus D
     * of the payee's channel (CE-1: the host's HTLC-timeout toward the
     * member waits D blocks after its commitment); the outgoing expiry at
     * the payee's L8a (I-2, fix round 1): the host's own H18 delta toward
     * the payee at M_host plus the release margin A, so whatever expiry the
     * payer writes, the host's date for ch_out (PM-13) is at least A blocks
     * after the offer, and the payee fails the payment back by that much
     * before it; never the payee's M, which only its own route needs */
    if (hop->cltv > r->cltv) return GZ_PAY_F_INCORRECT_CLTV_EXPIRY;
    if (GZ_PAY_RULE(GZ_PAY_RULE_IN_DELTA)) {
        uint32_t need = gz_pay_in_delta_member(ci->n, ci->A, ci->B, pay_m_in(ci), co->e->cfg.base.claim_delay);
        if (need == 0 || (uint64_t)r->cltv - hop->cltv < need) return GZ_PAY_F_INCORRECT_CLTV_EXPIRY;
    }
    if ((uint64_t)hop->cltv < (uint64_t)p->tip + gz_pay_accept_delta(co->n, co->A, co->B, co->M_host))
        return GZ_PAY_F_EXPIRY_TOO_SOON;
    return 0;
}

int pay_forward_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_fwd_t *f = pay_fwd_out(p, ch, id);
    gz_pay_in_t *r;
    gz_pay_hop_t hop;
    if (!f || !(r = pay_in_find(p, f->ch_in, f->id_in))) return 0;
    return p->cfg.onion.peel(p->cfg.onion.ctx, r->ch, r->onion, r->hash, &hop, onion) == 0;
}

/* The outgoing add of `f` on ch_out: the forward record (P3) saved before
 * it. 0 when the channel engine refuses it: its own limits, and the payee's
 * cap (channel.md 7.3 L5), which gz_che_add asks at each add, so of two
 * payments that arrive together the second counts the first. */
static int forward(gz_pay_t *p, gz_pay_fwd_t *f, gz_pay_out_t *out)
{
    gz_che_t *e = p->cfg.ch[f->ch_out].e;
    if (gz_che_add(e, f->amt_out, f->hash, f->h_out, &p->scratch) != GZ_CHE_OK || p->scratch.n != 1) {
        memset(&p->scratch, 0, sizeof p->scratch);
        return 0;
    }
    f->id_out = p->scratch.act[0].msg.id;
    f->state = GZ_PAY_FWD_OUT;
    f->out_committed = 0;
    pay_save(p, out, f->ch_out, GZ_PAY_REC_FORWARD);   /* P3 */
    pay_take(p, f->ch_out, 0, out);
    return 1;
}

void pay_forward_step(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i, k, o;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        gz_pay_in_t *r = &p->p.in[i];
        gz_pay_fwd_t *f = NULL;
        gz_pay_hop_t hop;
        uint8_t next[GZ_PAY_ONION_LEN];
        gz_che_htlc_t info;
        uint16_t code;
        if (!r->used || !pay_ch_known(p, r->ch)) continue;   /* D-heldpay-1 */
        if (r->state == GZ_PAY_IN_FAILING) {   /* failed back here, never forwarded */
            if (!gz_che_htlc(p->cfg.ch[r->ch].e, GZ_CH_SIDE_MEMBER, r->id, &info)) memset(r, 0, sizeof *r);
            else if (!info.removal) pay_fail_back(p, r->ch, r->id, r->fail_code, out);   /* forgotten: again */
            continue;
        }
        if (r->state != GZ_PAY_IN_NEW) continue;
        if (!gz_che_htlc(p->cfg.ch[r->ch].e, GZ_CH_SIDE_MEMBER, r->id, &info)) {
            memset(r, 0, sizeof *r);   /* forgotten before any commitment */
            continue;
        }
        if (!info.irrevocable || !pay_ch_live(p, r->ch)) continue;   /* nothing forwarded before (BOLT 2) */
        if (fwd_in(p, r->ch, r->id)) {   /* already linked (a record from before a restart) */
            r->state = GZ_PAY_IN_FORWARDED;
            continue;
        }
        o = GZ_PAY_MAX_CH;
        code = checks(p, r, NULL, &hop, next, &o);
        for (k = 0; !code && k < GZ_PAY_MAX_FWD && !f; k++)
            if (!p->p.fwd[k].used || p->p.fwd[k].state == GZ_PAY_FWD_DONE) f = &p->p.fwd[k];
        if (!code && !f) code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
        if (code) {
            pay_fail_back(p, r->ch, r->id, code, out);
            continue;
        }
        memset(f, 0, sizeof *f);
        f->used = 1;
        f->state = GZ_PAY_FWD_ADDING;
        f->ch_in = r->ch;
        f->id_in = r->id;
        f->ch_out = o;
        memcpy(f->hash, r->hash, 32);
        f->amt_in = r->amount;
        f->amt_out = hop.amt_msat / 1000u;
        f->h_in = r->cltv;
        f->h_out = hop.cltv;
        r->state = GZ_PAY_IN_FORWARDED;
    }
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        gz_pay_fwd_t *f = &p->p.fwd[i];
        gz_pay_in_t *r;
        gz_pay_hop_t hop;
        uint8_t next[GZ_PAY_ONION_LEN];
        uint16_t code;
        if (!f->used || f->state != GZ_PAY_FWD_ADDING) continue;
        if (!pay_ch_live(p, f->ch_in)) continue;
        r = pay_in_find(p, f->ch_in, f->id_in);
        o = GZ_PAY_MAX_CH;
        /* PM-10 again at the current tip (a re-add after a restart, 9) */
        code = r ? checks(p, r, f, &hop, next, &o) : GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
        if (!code && (o != f->ch_out || hop.amt_msat / 1000u != f->amt_out || hop.cltv != f->h_out))
            code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
        if (code) {
            f->down_failed = 1;
            f->state = GZ_PAY_FWD_OUT;   /* failed back by pay_back_step; never added */
            f->fail_code = code;
            pay_fwd_lost(f);
            continue;
        }
        if (!pay_ch_live(p, f->ch_out)) {
            if (p->cfg.ch[f->ch_out].e->p.reest) continue;   /* back once reconnected */
            f->down_failed = 1;
            f->state = GZ_PAY_FWD_OUT;
            f->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
            pay_fwd_lost(f);
            continue;
        }
        /* channel.md 7.4: a refusal is being closed on ch_out; the forward waits for it, PM-10's dates bounding the wait */
        if (gz_che_offer_waits(p->cfg.ch[f->ch_out].e)) continue;   /* RULE-PAY:FORWARD_WAITS */
        if (!forward(p, f, out)) {   /* PM-10 step 8: the channel's own limits */
            f->down_failed = 1;
            f->state = GZ_PAY_FWD_OUT;
            f->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
            pay_fwd_lost(f);
        }
    }
}

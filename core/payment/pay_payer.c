/* SL2-C2, the payer (spec/payment.md PM-4, PM-6, PM-8, PM-9; P2, P6): the
 * payer's checks, the payment record (idempotent by request_id) saved
 * before update_add_htlc, too_close_to_end, the routing-fee limit, and the
 * payment's end. Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. */
#include "pay_internal.h"
#include "gazpacho/payment_ext.h"

static gz_pay_outp_t *by_request(gz_pay_t *p, const uint8_t req[GZ_PAY_REQ_LEN])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->p.outp[i].used && memcmp(p->p.outp[i].request_id, req, GZ_PAY_REQ_LEN) == 0) return &p->p.outp[i];
    return NULL;
}

static int present(gz_pay_t *p, const gz_pay_outp_t *o, gz_che_htlc_t *info);

/* The pending payment whose add on `ch` has channel id `id` (rule 12: and
 * whose hash that add carries) */
static gz_pay_outp_t *by_id(gz_pay_t *p, uint32_t ch, uint64_t id)
{
    gz_che_htlc_t info;
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        if (!o->used || o->state != GZ_PAY_OUT_PENDING || o->ch != ch || o->id != id) continue;
        if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) && (id == GZ_CHE_NONE || !present(p, o, &info))) continue;
        return o;
    }
    return NULL;
}

/* The pending payment on `ch` paying hash `h` (rule 12: a fulfil is
 * matched by its hash; the one holding the id preferred). */
static gz_pay_outp_t *by_hash(gz_pay_t *p, uint32_t ch, uint64_t id, const uint8_t h[32])
{
    gz_pay_outp_t *best = NULL;
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        if (!o->used || o->state != GZ_PAY_OUT_PENDING || o->ch != ch || o->has_preimage || o->id == GZ_CHE_NONE)
            continue;
        if (memcmp(o->hash, h, 32) != 0) continue;
        if (!best || (o->id == id && best->id != id)) best = o;
    }
    return best;
}

/* Whether `o`'s add is in its channel's log: the add under o's id, for o's
 * hash (ids are handed out again after a reconnection, rule 12) */
static int present(gz_pay_t *p, const gz_pay_outp_t *o, gz_che_htlc_t *info)
{
    if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) && o->id == GZ_CHE_NONE) return 0;
    if (!gz_che_htlc(p->cfg.ch[o->ch].e, GZ_CH_SIDE_MEMBER, o->id, info)) return 0;
    return !GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) || memcmp(info->hash, o->hash, 32) == 0;
}

const gz_pay_outp_t *gz_pay_payment(const gz_pay_t *p, const uint8_t request_id[GZ_PAY_REQ_LEN])
{
    uint32_t i;
    if (!p || !request_id) return NULL;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->p.outp[i].used && memcmp(p->p.outp[i].request_id, request_id, GZ_PAY_REQ_LEN) == 0) return &p->p.outp[i];
    return NULL;
}

/* What the member can still send: its balance net of every pending payment
 * it offered. */
static uint64_t can_send(const gz_che_t *e)
{
    uint64_t minus = 0, plus = 0;
    uint32_t i, j;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        uint8_t rem = 0;
        if (u->kind != GZ_CHE_ADD || u->refused) continue;
        for (j = 0; j < e->p.n_upd; j++) {
            const gz_che_upd_t *x = &e->p.upd[j];
            if ((x->kind == GZ_CHE_FULFILL || x->kind == GZ_CHE_FAIL) && x->from != u->from && x->id == u->id) rem = x->kind;
        }
        if (u->from == GZ_CH_SIDE_MEMBER && rem != GZ_CHE_FAIL) minus += u->amount;
        if (u->from == GZ_CH_SIDE_HOST && rem == GZ_CHE_FULFILL) plus += u->amount;
    }
    return e->p.member_base + plus >= minus ? e->p.member_base + plus - minus : 0;
}

/* The onion of a payment: the two hops of PM-6. */
static int build_onion(gz_pay_t *p, const gz_pay_outp_t *o, uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_hop_t h1, h2;
    if (o->ext) return pay_ext_member_onion(p, o, onion);   /* Part 2: one hop to the host (PW-6) */
    memset(&h1, 0, sizeof h1);
    memset(&h2, 0, sizeof h2);
    h1.amt_msat = o->amt_out_msat;
    h1.cltv = o->h_out;
    h1.scid = o->scid;
    h2.amt_msat = o->amt_out_msat;
    h2.cltv = o->h_out;
    h2.final = 1;
    h2.has_secret = 1;
    memcpy(h2.secret, o->secret, 32);
    h2.total_msat = o->amt_out_msat;
    return p->cfg.onion.build(p->cfg.onion.ctx, o->host_id, &h1, o->payee_id, &h2, o->hash, onion) == 0;
}

int pay_payer_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_outp_t *o = by_id(p, ch, id);
    if (!o) return 0;
    memcpy(onion, o->onion, GZ_PAY_ONION_LEN);
    return 1;
}

/* PM-4's stop dates (PM-D4 (a)): the host would refuse (PM-12). */
static int too_close(const gz_pay_t *p, const gz_pay_chan_t *c, uint32_t h_out)
{
    return p->tip >= c->host_stop_credit || h_out > c->host_force_by;
}

/* update_add_htlc for `o` on its channel: the record (P2) saved first. 0
 * when the channel engine refuses (its code in *ce). */
static int add(gz_pay_t *p, gz_pay_outp_t *o, gz_pay_out_t *out, gz_che_err_t *ce)
{
    gz_che_t *e = p->cfg.ch[o->ch].e;
    *ce = gz_che_add(e, o->amt_in, o->hash, o->h_in, &p->scratch);
    if (*ce != GZ_CHE_OK || p->scratch.n != 1) {
        memset(&p->scratch, 0, sizeof p->scratch);
        return 0;
    }
    o->id = p->scratch.act[0].msg.id;
    o->committed = 0;
    pay_save(p, out, o->ch, GZ_PAY_REC_PAYMENT);   /* P2, before the add */
    pay_take(p, o->ch, 0, out);
    return 1;
}

uint64_t pay_can_send(const gz_che_t *e) { return can_send(e); }

uint64_t gz_pay_balance(const gz_che_t *e) { return e ? can_send(e) : 0; }

/* PM-4's checks of a decoded invoice on channel slot `ch`, in order: the
 * reason it cannot be paid, or GZ_PAY_WHY_NONE with its amount in and its
 * incoming delta. One code for gz_pay_send and gz_pay_check. */
static uint8_t checks(const gz_pay_t *p, const gz_pay_chan_t *c, const gz_pay_invoice_t *inv,
                      uint64_t routing_limit_msat, uint64_t *amt_in_out, uint32_t *in_delta_out)
{
    uint64_t fee, amt_in_msat, amt_in;
    uint32_t in_delta;
    uint8_t w = GZ_PAY_WHY_NONE;
    if (!c->design2 || !c->e->cfg.gate_passed) w = GZ_PAY_WHY_NO_CHANNEL;
    /* an amount, a payment_secret; whole satoshis (the channel's unit) */
    else if (!inv->has_secret || inv->amount_msat == 0 || inv->amount_msat % 1000u != 0) w = GZ_PAY_WHY_NOT_AN_INVOICE;
    else w = pay_once_why(p, inv->expires_at);   /* not expired; PM-4a */
    /* the route hint names the payer's own host (PM-OP-1: no_channel) */
    if (!w && memcmp(inv->host_id, c->host_id, 33) != 0) w = GZ_PAY_WHY_NO_CHANNEL;
    *amt_in_out = 0;
    *in_delta_out = 0;
    if (w) return w;
    fee = gz_pay_fee_msat(inv->amount_msat, inv->fee_base_msat, inv->fee_ppm);
    amt_in_msat = inv->amount_msat + fee;
    amt_in = amt_in_msat / 1000u + (amt_in_msat % 1000u ? 1u : 0u);   /* rounded up to the satoshi */
    /* as the host checks it (PM-OP-5), with D (CE-1) of its own channel. The payee's channel is in the same
     * factory, so its D is the same signed term (spec/terms.md 9); a host with another D refuses, fail closed */
    in_delta = gz_pay_in_delta_member(c->n, c->A, c->B, pay_m_in(c), c->e->cfg.base.claim_delay);
    if (in_delta == 0) return GZ_PAY_WHY_NO_CHANNEL;   /* a claim delay gz_ch_claim_delay refuses: fail closed */
    if (inv->cltv_expiry_delta > in_delta) in_delta = inv->cltv_expiry_delta;
    if (GZ_PAY_RULE(GZ_PAY_RULE_ROUTING) && fee > routing_limit_msat) w = GZ_PAY_WHY_OVER_ROUTING_LIMIT;
    else if (inv->amount_msat < 1000u * c->payment_min_sat) w = GZ_PAY_WHY_BELOW_PAYMENT_MIN;
    else if (inv->amount_msat > 1000u * c->payment_max_sat) w = GZ_PAY_WHY_ABOVE_PAYMENT_MAX;
    else if (amt_in > can_send(c->e)) w = GZ_PAY_WHY_NOT_ENOUGH_BALANCE;
    /* 7.5: 4 pending each way (the ladder profile, 10.3a); refused before
     * anything is saved, never by the channel engine after it */
    else if (gz_che_pending_way(c->e, GZ_CH_SIDE_MEMBER) >= GZ_CHE_MAX_EACH_WAY) w = GZ_PAY_WHY_TOO_MANY_PENDING;
    /* h_in ≤ tip + CLTV_MAX */
    else if ((uint64_t)in_delta + GZ_PAY_PAD >= GZ_PAY_CLTV_MAX || inv->c > GZ_PAY_CLTV_MAX - in_delta - GZ_PAY_PAD)
        w = GZ_PAY_WHY_NOT_AN_INVOICE;
    else if (too_close(p, c, p->tip + inv->c + GZ_PAY_PAD)) w = GZ_PAY_WHY_TOO_CLOSE_TO_END;
    *amt_in_out = amt_in;
    *in_delta_out = in_delta;
    return w;
}

gz_pay_err_t gz_pay_check(const gz_pay_t *p, uint32_t ch, const gz_pay_invoice_t *inv, uint64_t routing_limit_msat,
                          uint8_t *why, uint64_t *amt_in_sat)
{
    uint64_t amt_in = 0;
    uint32_t in_delta = 0, i;
    uint8_t w;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (amt_in_sat) *amt_in_sat = 0;
    if (!p || !inv || p->cfg.role != GZ_CH_SIDE_MEMBER || ch >= p->cfg.n_ch) return GZ_PAY_E_ARG;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *x = &p->p.outp[i];
        if (x->used && x->state != GZ_PAY_OUT_FAILED && memcmp(x->hash, inv->hash, 32) == 0) {
            if (why) *why = GZ_PAY_WHY_ALREADY_PAID;
            return GZ_PAY_E_REFUSED;
        }
    }
    w = checks(p, &p->cfg.ch[ch], inv, routing_limit_msat, &amt_in, &in_delta);
    if (!w && pay_once_place(p) < 0) w = GZ_PAY_WHY_RECORDS_FULL;
    if (why) *why = w;
    if (w) return GZ_PAY_E_REFUSED;
    if (amt_in_sat) *amt_in_sat = amt_in;
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN],
                         const gz_pay_invoice_t *inv, uint64_t routing_limit_msat, uint8_t *why, gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_outp_t *o, was;
    uint64_t amt_in = 0;
    uint32_t in_delta = 0, i;
    int at;
    gz_che_err_t ce;
    uint8_t w;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (!p || !request_id || !inv || !out || p->cfg.role != GZ_CH_SIDE_MEMBER || ch >= p->cfg.n_ch)
        return GZ_PAY_E_ARG;
    out->n = 0;
    c = &p->cfg.ch[ch];
    /* SL2-C2: a request_id on record returns its payment, sends nothing */
    if (GZ_PAY_RULE(GZ_PAY_RULE_REQUEST) && by_request(p, request_id)) return GZ_PAY_OK;
    /* PM-4: one invoice is not paid twice by two requests */
    for (i = 0; GZ_PAY_RULE(GZ_PAY_RULE_REQUEST) && i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *x = &p->p.outp[i];
        if (x->used && x->state != GZ_PAY_OUT_FAILED && memcmp(x->hash, inv->hash, 32) == 0) {
            if (why) *why = GZ_PAY_WHY_ALREADY_PAID;
            return GZ_PAY_OK;
        }
    }
    /* local-api.md 4.10 IL-5 step 1: no payment is offered while the lock is due */
    if (p->frozen && GZ_PAY_RULE(GZ_PAY_RULE_FREEZE)) {
        if (why) *why = GZ_PAY_WHY_LOCKING;
        return GZ_PAY_E_REFUSED;
    }
    w = checks(p, c, inv, routing_limit_msat, &amt_in, &in_delta);
    if (w) {
        if (why) *why = w;
        return GZ_PAY_E_REFUSED;
    }
    if ((at = pay_once_place(p)) < 0) {
        if (why) *why = GZ_PAY_WHY_RECORDS_FULL;   /* PM-4a: refused rather than a paid invoice forgotten */
        return GZ_PAY_E_FULL;
    }
    o = &p->p.outp[at];
    was = *o;   /* put back when the payment is not made: a refusal forgets nothing */
    memset(o, 0, sizeof *o);
    o->ch = ch;
    memcpy(o->request_id, request_id, GZ_PAY_REQ_LEN);
    memcpy(o->hash, inv->hash, 32);
    memcpy(o->secret, inv->secret, 32);
    memcpy(o->payee_id, inv->payee_id, 33);
    memcpy(o->host_id, inv->host_id, 33);
    o->scid = inv->scid;
    o->amt_in = amt_in;
    o->amt_out_msat = inv->amount_msat;
    o->h_out = p->tip + inv->c + GZ_PAY_PAD;   /* PM-6 */
    o->h_in = o->h_out + in_delta;
    pay_once_note(o, inv->expires_at, &was);
    if (!build_onion(p, o, o->onion)) {
        *o = was;
        return GZ_PAY_E_STATE;
    }
    o->used = 1;
    o->state = GZ_PAY_OUT_PENDING;
    if (!add(p, o, out, &ce)) {
        *o = was;
        if (why) *why = ce == GZ_CHE_E_STATE ? GZ_PAY_WHY_HOST_OFFLINE : GZ_PAY_WHY_NOT_ENOUGH_BALANCE;
        return ce == GZ_CHE_E_STATE ? GZ_PAY_E_STATE : GZ_PAY_E_REFUSED;
    }
    return GZ_PAY_OK;
}

void pay_payer_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_pay_outp_t *o;
    uint8_t h[32];
    gz_ch_sha256(w->m.preimage, 32, h);   /* the channel engine checked it too */
    o = GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) ? by_hash(p, ch, w->m.id, h) : by_id(p, ch, w->m.id);
    if (!o) return;
    if (memcmp(h, o->hash, 32) != 0) return;
    memcpy(o->preimage, w->m.preimage, 32);
    o->has_preimage = 1;
}

void pay_payer_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_pay_outp_t *o = by_id(p, ch, w->m.id);
    if (o) o->fail_code = w->fail_code ? w->fail_code : GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
}

/* PM-15: the payer's reason for a code */
static uint8_t reason(uint16_t code)
{
    switch (code) {
    case GZ_PAY_F_CHANNEL_DISABLED:
    case GZ_PAY_F_EXPIRY_TOO_SOON: return GZ_PAY_WHY_TOO_CLOSE_TO_END;
    case GZ_PAY_F_AMOUNT_BELOW_MINIMUM: return GZ_PAY_WHY_BELOW_PAYMENT_MIN;
    case GZ_PAY_F_UNKNOWN_NEXT_PEER: return GZ_PAY_WHY_NO_CHANNEL;
    default: return GZ_PAY_WHY_FAILED;
    }
}

void pay_payer_step(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    gz_che_htlc_t info;
    /* rule 12: every payment a reconnection forgot gives its id up first,
     * so that none takes a re-added one's id for its own */
    for (i = 0; GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) && i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        if (o->used && o->state == GZ_PAY_OUT_PENDING && pay_ch_known(p, o->ch) && !o->committed && !present(p, o, &info))
            o->id = GZ_CHE_NONE;
    }
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        gz_che_err_t ce = GZ_CHE_OK;
        uint8_t w;
        if (!o->used || o->state != GZ_PAY_OUT_PENDING || !pay_ch_known(p, o->ch)) continue;   /* D-fix462c-3 */
        if (present(p, o, &info)) {
            if (info.other_signed) o->committed = 1;
            continue;
        }
        if (o->committed) {
            /* removed, the removal irrevocably committed: done with the
             * preimage (P6), else failed */
            if (o->has_preimage) {
                o->state = GZ_PAY_OUT_DONE;
            } else {
                o->state = GZ_PAY_OUT_FAILED;
                o->why = reason(o->fail_code);
                if (o->ext) o->why = pay_ext_reason(p, o);   /* PW-22 */
            }
            pay_save(p, out, o->ch, GZ_PAY_REC_PAYMENT);
            continue;
        }
        /* in no commitment: forgotten at a reconnection, or never sent.
         * Re-added once with a fresh onion if the checks still pass
         * (payment.md 9), else failed */
        if (!pay_ch_live(p, o->ch)) continue;
        w = GZ_PAY_WHY_NONE;
        if (too_close(p, &p->cfg.ch[o->ch], o->h_out) || (uint64_t)o->h_in > (uint64_t)p->tip + GZ_PAY_CLTV_MAX)
            w = GZ_PAY_WHY_TOO_CLOSE_TO_END;
        else if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) && o->readded)
            w = GZ_PAY_WHY_FAILED;   /* forgotten twice: re-added once only */
        else if (o->ext && p->now + GZ_PW_MEMBER_MARGIN_S >= o->q.quote_expiry)
            w = GZ_PW_WHY_QUOTE_EXPIRED;   /* payment.md 25: a quote past its expiry is not re-added */
        else if (!build_onion(p, o, o->onion))
            w = GZ_PAY_WHY_FAILED;
        else if (!add(p, o, out, &ce))
            w = ce == GZ_CHE_E_STATE ? GZ_PAY_WHY_HOST_OFFLINE : GZ_PAY_WHY_NOT_ENOUGH_BALANCE;
        if (w) {
            o->state = GZ_PAY_OUT_FAILED;
            o->why = w;
            pay_save(p, out, o->ch, GZ_PAY_REC_PAYMENT);
        } else if (o->id != GZ_CHE_NONE) {
            o->readded = 1;
        }
    }
}

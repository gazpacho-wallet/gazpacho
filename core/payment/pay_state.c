/* Payment states (local-api.md 17; payment.md 10; SL2-C5), from the
 * records alone. Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. */
#include "pay_internal.h"

uint32_t gz_pay_go_on_chain_by(uint32_t h, uint32_t n, uint32_t A, uint32_t B, uint32_t M)
{
    uint64_t sub = (uint64_t)(B ? B - 1u : 0u) + (uint64_t)(n + 1u) * A + M;
    return (uint64_t)h > sub ? (uint32_t)(h - sub) : 0u;
}

int gz_pay_ended(uint32_t h, uint32_t tip, uint32_t over_at, uint32_t A, uint32_t B)
{
    return over_at && (uint64_t)tip >= (uint64_t)(over_at > h ? over_at : h) + A + B;
}

uint32_t gz_pay_claim_date(uint32_t h, uint32_t tip, uint32_t n, uint32_t A, uint32_t B, uint32_t M, int *own)
{
    uint32_t by = gz_pay_go_on_chain_by(h, n, A, B, M);
    /* open while L8b holds, h >= tip + (n + 1)A + (B - 1) + M, that is
     * tip <= by: started at the tip `by` the path still has its whole
     * budget; one block later it is a block short (fix round 2) */
    int open = by != 0 && tip <= by;
    if (own) *own = open;
    if (open) return by;
    return h > A ? h - A : 0u;
}

/* from `by` − A on, past its expected time */
static int late(const gz_pay_t *p, uint32_t by, uint32_t A)
{
    return by && (uint64_t)p->tip + A >= by;
}

gz_pay_err_t gz_pay_view_sent(const gz_pay_t *p, const uint8_t request_id[GZ_PAY_REQ_LEN], gz_pay_view_t *v)
{
    uint32_t i;
    if (!p || !request_id || !v) return GZ_PAY_E_ARG;
    memset(v, 0, sizeof *v);
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *o = &p->p.outp[i];
        if (!o->used || memcmp(o->request_id, request_id, GZ_PAY_REQ_LEN) != 0) continue;
        v->amount_msat = o->amt_out_msat;
        if (o->state == GZ_PAY_OUT_DONE) {
            v->state = GZ_PAY_ST_DONE;
        } else if (o->state == GZ_PAY_OUT_FAILED) {
            v->state = GZ_PAY_ST_FAILED;
            v->why = o->why;
            v->fail_code = o->fail_code;
        } else if (p->cfg.role == GZ_CH_SIDE_HOST) {
            /* the host's own payment (payment.md 15a, HP-10): it forces no exit for one, so no block brings it
             * back and no chain is needed; pending until the member answers or the channel ends */
            v->state = GZ_PAY_ST_PENDING;
        } else {
            v->back_by = o->h_in;
            v->state = o->ch < p->cfg.n_ch && late(p, o->h_in, p->cfg.ch[o->ch].A) ? GZ_PAY_ST_STUCK : GZ_PAY_ST_PENDING;
            v->may_need_chain = v->state == GZ_PAY_ST_STUCK;
        }
        return GZ_PAY_OK;
    }
    return GZ_PAY_E_STATE;
}

gz_pay_err_t gz_pay_view_received(const gz_pay_t *p, const uint8_t hash[32], gz_pay_view_t *v)
{
    uint32_t i;
    const gz_pay_inv_t *inv = NULL;
    const gz_pay_in_t *r = NULL;
    if (!p || !hash || !v) return GZ_PAY_E_ARG;
    memset(v, 0, sizeof *v);
    for (i = 0; i < GZ_PAY_MAX_INV && !inv; i++)
        if (p->p.inv[i].used && memcmp(p->p.inv[i].hash, hash, 32) == 0) inv = &p->p.inv[i];
    if (!inv) return GZ_PAY_E_STATE;
    v->amount_msat = inv->amount_msat;
    if (inv->state == GZ_PAY_INV_PAID) {   /* PM-17: credited, the removal irrevocably committed */
        v->state = GZ_PAY_ST_DONE;
        return GZ_PAY_OK;
    }
    /* the incoming payment committed (in the payee's own signed commitment,
     * so in the batch that saved its record): the one it is held by, else any */
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        const gz_pay_in_t *x = &p->p.in[i];
        gz_che_htlc_t info;
        if (!x->used || x->ch != inv->ch || x->ch >= p->cfg.n_ch || memcmp(x->hash, hash, 32) != 0 ||
            x->state == GZ_PAY_IN_FAILING)
            continue;
        if (!p->cfg.ch[x->ch].e) continue;
        /* on a channel with no engine in this run: as the record has it, still on its way (D-heldpay-1) */
        if (pay_ch_known(p, x->ch) &&
            (!gz_che_htlc(p->cfg.ch[x->ch].e, GZ_CH_SIDE_HOST, x->id, &info) || !info.own_signed))
            continue;
        if (!r || (inv->state == GZ_PAY_INV_HELD && x->id == inv->held_id)) r = x;
    }
    if (r) {
        const gz_pay_chan_t *c = r->ch < p->cfg.n_ch ? &p->cfg.ch[r->ch] : NULL;
        if (pay_in_ended(p, r)) {              /* D-heldpay-7: not done and not failed: only the chain knows how it ended */
            v->state = GZ_PAY_ST_STUCK;
            v->may_need_chain = 1;
            return GZ_PAY_OK;
        }
        if (r->state == GZ_PAY_IN_RELEASED && c) {
            if (!GZ_PAY_RULE(GZ_PAY_RULE_CREDIT)) {   /* rule 14 off: shown done at release */
                v->state = GZ_PAY_ST_DONE;
                return GZ_PAY_OK;
            }
            int own;
            /* I-2 (fix round 1): stuck, with may_need_chain, only while the
             * payee's own route is open and its date near; once that route
             * has closed (go_on_chain_by(h) passed or saturated, N-1) its own
             * move would lose the payment to the host's timeout, so the view
             * shows it pending, waiting for the host to go first
             * (CLAIM-SAFETY 1.4, 1.5), back_by h − A */
            v->back_by = gz_pay_claim_date(r->cltv, p->tip, c->n, c->A, c->B, c->M, &own);
            v->state = own && late(p, v->back_by, c->A) ? GZ_PAY_ST_STUCK : GZ_PAY_ST_PENDING;
            v->may_need_chain = v->state == GZ_PAY_ST_STUCK;
        } else {
            v->state = GZ_PAY_ST_PENDING;
        }
        return GZ_PAY_OK;
    }
    if (inv->fails) {
        v->state = GZ_PAY_ST_FAILED;
        v->fail_code = inv->last_fail;
        return GZ_PAY_OK;
    }
    return GZ_PAY_E_STATE;
}

void gz_pay_amounts(const gz_pay_t *p, uint32_t ch, uint64_t *can_send_sat, uint64_t *can_receive_sat)
{
    const gz_pay_chan_t *c;
    if (can_send_sat) *can_send_sat = 0;
    if (can_receive_sat) *can_receive_sat = 0;
    if (!p || ch >= p->cfg.n_ch || !p->cfg.ch[ch].e || p->cfg.role != GZ_CH_SIDE_MEMBER) return;
    c = &p->cfg.ch[ch];
    if (!c->design2 || !c->e->cfg.gate_passed) return;   /* L1: nothing to send or receive */
    if (can_send_sat) *can_send_sat = pay_can_send(c->e);
    if (can_receive_sat) *can_receive_sat = pay_can_receive(c);
}

/* ---- the lock's freeze and holds (local-api.md 4.10; B0-4, B0-13) ---- */

void gz_pay_freeze(gz_pay_t *p, int on)
{
    if (p) p->frozen = on ? 1u : 0u;
}

uint32_t gz_pay_holds(const gz_pay_t *p, gz_pay_hold_t *out, uint32_t cap)
{
    uint32_t i, n = 0;
    if (!p || p->cfg.role != GZ_CH_SIDE_MEMBER) return 0;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        const gz_pay_in_t *r = &p->p.in[i];
        const gz_pay_chan_t *c;
        if (!r->used || r->state != GZ_PAY_IN_RELEASED || r->ch >= p->cfg.n_ch) continue;
        c = &p->cfg.ch[r->ch];
        if (pay_in_ended(p, r)) continue;      /* D-heldpay-7 */
        if (out && n < cap) {
            gz_pay_hold_t *h = &out[n];
            memset(h, 0, sizeof *h);
            h->ch = r->ch;
            h->id = r->id;
            h->amount_sat = r->amount;
            h->h = r->cltv;
            h->go_on_chain_by = gz_pay_claim_date(r->cltv, p->tip, c->n, c->A, c->B, c->M, NULL);
            memcpy(h->hash, r->hash, 32);
        }
        n++;
    }
    return n;
}

uint32_t gz_pay_unreleased_in(const gz_pay_t *p)
{
    uint32_t i, n = 0;
    if (!p || p->cfg.role != GZ_CH_SIDE_MEMBER) return 0;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        const gz_pay_in_t *r = &p->p.in[i];
        if (r->used && r->state != GZ_PAY_IN_RELEASED && !pay_in_ended(p, r)) n++;
    }
    return n;
}

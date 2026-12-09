/* SL2-C3b, the host forwarding back (spec/payment.md PM-11 steps 3 to 5,
 * PM-13 first sentence; P4, P7): the learned preimage saved on receipt of
 * update_fulfill_htlc, before the host's record of any commitment holding
 * the fulfil's removal (S2-D4, PM-D11), the fulfil upstream, and the
 * failure carried back once the outgoing payment is removed. Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. */
#include "pay_internal.h"

void pay_back_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_pay_out_t *out)
{
    gz_pay_fwd_t *f = pay_fwd_out(p, ch, w->m.id);
    uint8_t h[32];
    uint32_t i;
    if (!f || f->has_preimage) return;
    gz_ch_sha256(w->m.preimage, 32, h);   /* the channel engine checked it too */
    if (memcmp(h, f->hash, 32) != 0) return;
    if (GZ_PAY_RULE(GZ_PAY_RULE_P4)) {
        /* P4: on receipt, anchored, before anything else on either channel */
        memcpy(f->preimage, w->m.preimage, 32);
        f->has_preimage = 1;
        pay_save(p, out, ch, GZ_PAY_REC_PREIMAGE);
        return;
    }
    /* rule 8 off: held in memory, on record only after ch_out's next S2 */
    i = (uint32_t)(f - p->p.fwd);
    p->late_pre[i] = 1;
    p->late_own_n[i] = p->cfg.ch[ch].e->p.own_n;
    memcpy(p->late_val[i], w->m.preimage, 32);
}

void pay_back_late(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        gz_pay_fwd_t *f = &p->p.fwd[i];
        if (p->late_pre[i] != 2) continue;
        p->late_pre[i] = 0;
        if (!f->used || f->has_preimage) continue;
        memcpy(f->preimage, p->late_val[i], 32);
        f->has_preimage = 1;
        pay_save(p, out, f->ch_out, GZ_PAY_REC_PREIMAGE);
    }
}

void pay_back_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_pay_fwd_t *f = pay_fwd_out(p, ch, w->m.id);
    if (f) f->fail_code = w->fail_code ? w->fail_code : GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
}

void pay_back_on_refused(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_pay_fwd_t *f = pay_fwd_out(p, ch, w->m.id);
    if (!f) return;
    /* payment.md 7: a payment the payee refused is failed back upstream
     * with temporary_channel_failure, once it has left the log */
    f->refused = 1;
    f->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
}

void pay_back_step(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        gz_pay_fwd_t *f = &p->p.fwd[i];
        gz_che_htlc_t io, ii;
        gz_che_t *eo, *ei;
        if (!f->used || f->state != GZ_PAY_FWD_OUT) continue;
        eo = p->cfg.ch[f->ch_out].e;
        ei = p->cfg.ch[f->ch_in].e;
        if (p->late_pre[i] == 1 && eo->p.own_n != p->late_own_n[i]) p->late_pre[i] = 2;
        if (!f->down_failed && !f->has_preimage) {
            if (gz_che_htlc(eo, GZ_CH_SIDE_HOST, f->id_out, &io)) {
                if (io.other_signed) f->out_committed = 1;
                continue;   /* pending on ch_out: nothing upstream yet */
            }
            if (f->out_committed || f->refused) {
                /* removed without the secret on record: failed (or refused)
                 * downstream, the removal irrevocably committed */
                f->down_failed = 1;
                if (!f->fail_code) f->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
            } else if (!f->readded) {
                /* in no commitment of ch_out: forgotten at a reconnection;
                 * re-added once, with the same link, if PM-10 still passes */
                f->readded = 1;
                f->state = GZ_PAY_FWD_ADDING;
                continue;
            } else {
                f->down_failed = 1;
                f->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
            }
        }
        /* upstream, on ch_in */
        if (!gz_che_htlc(ei, GZ_CH_SIDE_MEMBER, f->id_in, &ii)) {
            gz_pay_in_t *r = pay_in_find(p, f->ch_in, f->id_in);
            f->state = GZ_PAY_FWD_DONE;   /* P7: forward_resolved */
            f->fulfilled_up = f->has_preimage;
            if (r) memset(r, 0, sizeof *r);
            pay_save(p, out, f->ch_in, GZ_PAY_REC_RESOLVED);
            continue;
        }
        if (!pay_ch_live(p, f->ch_in) || ii.removal) continue;
        if (f->has_preimage) {
            /* PM-13: fulfilled upstream at once (and again after a
             * reconnection forgot it) */
            if (gz_che_fulfill(ei, f->id_in, f->preimage, &p->scratch) == GZ_CHE_OK) pay_take(p, f->ch_in, 0, out);
            else memset(&p->scratch, 0, sizeof p->scratch);
        } else if (f->down_failed) {
            pay_fail_back(p, f->ch_in, f->id_in, f->fail_code, out);
        }
    }
}

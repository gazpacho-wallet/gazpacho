/* SL2-C3b, the host forwarding back (spec/payment.md PM-11 steps 3 to 5,
 * PM-13 first sentence; P4, P7): the learned preimage saved on receipt of
 * update_fulfill_htlc, before the host's record of any commitment holding
 * the fulfil's removal (S2-D4, PM-D11), the fulfil upstream, and the
 * failure carried back once the outgoing payment is removed. Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. */
#include "pay_internal.h"

/* The forward on ch_out that a fulfil with preimage hash `h` settles
 * (rule 12): matched by the hash, never by the channel id alone. The
 * forward holding the id is preferred when two share the hash. */
static gz_pay_fwd_t *fwd_by_hash(gz_pay_t *p, uint32_t ch, uint64_t id, const uint8_t h[32])
{
    gz_pay_fwd_t *best = NULL;
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        gz_pay_fwd_t *f = &p->p.fwd[i];
        /* in ch_out's log only: a record waiting for its re-add (ADDING)
         * or never added (down_failed) is not paid by this fulfil */
        if (!f->used || f->state != GZ_PAY_FWD_OUT || f->down_failed || f->ch_out != ch || f->has_preimage)
            continue;
        if (memcmp(f->hash, h, 32) != 0) continue;
        if (!best || (f->id_out == id && best->id_out != id)) best = f;
    }
    return best;
}

void pay_back_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_pay_out_t *out)
{
    gz_pay_fwd_t *f;
    uint8_t h[32];
    uint32_t i;
    gz_ch_sha256(w->m.preimage, 32, h);   /* the channel engine checked it too */
    if (GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID)) {
        /* the preimage is kept on receipt by whichever forward pays that
         * hash on ch_out, whatever its record says about the id */
        f = fwd_by_hash(p, ch, w->m.id, h);
        if (!f) return;
    } else {
        f = pay_fwd_out(p, ch, w->m.id);
        if (!f || f->has_preimage) return;
        if (memcmp(h, f->hash, 32) != 0) return;
    }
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
            /* D-heldpay-1: what became of it there is not known */
            if (!pay_ch_known(p, f->ch_out)) continue;
            /* pending on ch_out: the add under f's id, for f's hash (an id
             * reused by another forward is not f's, rule 12) */
            if (gz_che_htlc(eo, GZ_CH_SIDE_HOST, f->id_out, &io) &&
                (!GZ_PAY_RULE(GZ_PAY_RULE_FWD_ID) || memcmp(io.hash, f->hash, 32) == 0)) {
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
                pay_fwd_lost(f);
                continue;
            } else {
                f->down_failed = 1;
                f->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
            }
            pay_fwd_lost(f);   /* no longer in ch_out's log */
        }
        /* upstream, on ch_in; not known while that channel has no engine (D-heldpay-1) */
        if (!pay_ch_known(p, f->ch_in)) continue;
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

/* exit.md 4.4: go_on_chain_by(h) = h − (B − 1) − (n + 1)·A − M_host, at the
 * depth of the member's channel `c` (0 if already passed at h) */
static uint64_t go_on_chain_by(const gz_pay_chan_t *c, uint32_t h)
{
    uint32_t d = gz_pay_final_delta(c->n, c->A, c->B, c->M_host);
    return h > d ? (uint64_t)h - d : 0u;
}

static void force(gz_pay_out_t *out, uint32_t ch)
{
    gz_pay_act_t *a;
    uint32_t i;
    for (i = 0; i < out->n; i++)
        if (out->act[i].kind == GZ_PAY_ACT_FORCE && out->act[i].ch == ch) return;
    if (out->n == GZ_PAY_MAX_ACT) return;
    a = &out->act[out->n++];
    memset(a, 0, sizeof *a);
    a->kind = GZ_PAY_ACT_FORCE;
    a->ch = ch;
}

/* PM-13 and PM-D10 (rule 13): the host's own deadlines, signalled.
 * - ch_out: a forward the payee has neither fulfilled nor failed (still in
 *   ch_out's log, committed by the payee, no secret on record), at
 *   go_on_chain_by(h_out) at the payee's depth and M_host;
 * - ch_in: a forward whose secret the host holds and that the payer has
 *   not removed, at go_on_chain_by(h_in) at the payer's depth and M_host.
 * A payment of a channel with no engine in this run is taken to be there still, whatever the record says of its
 * commitment (D-heldpay-2): the date is the same, and only the caller can do something about the channel.
 * A pending failure on ch_out does not stop the signal (fail closed: until
 * it is irrevocable the payee can still go on chain with the payment). */
void pay_back_deadlines(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    if (!GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE)) return;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        const gz_pay_fwd_t *f = &p->p.fwd[i];
        gz_che_htlc_t h;
        if (!f->used || f->state != GZ_PAY_FWD_OUT || f->ch_in >= p->cfg.n_ch || f->ch_out >= p->cfg.n_ch) continue;
        if (!f->down_failed && !f->has_preimage && p->tip >= go_on_chain_by(&p->cfg.ch[f->ch_out], f->h_out) &&
            (!pay_ch_known(p, f->ch_out) ||
             (f->out_committed && gz_che_htlc(p->cfg.ch[f->ch_out].e, GZ_CH_SIDE_HOST, f->id_out, &h) &&
              memcmp(h.hash, f->hash, 32) == 0)))
            force(out, f->ch_out);
        if (f->has_preimage && p->tip >= go_on_chain_by(&p->cfg.ch[f->ch_in], f->h_in) &&
            (!pay_ch_known(p, f->ch_in) || gz_che_htlc(p->cfg.ch[f->ch_in].e, GZ_CH_SIDE_MEMBER, f->id_in, &h)))
            force(out, f->ch_in);
    }
}

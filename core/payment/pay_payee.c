/* SL2-C1, the payee (spec/payment.md PM-2, PM-3, PM-14, PM-16, PM-17; P1,
 * P5): the invoice, its record before it is returned, the final-hop checks,
 * and the release record (the channel's S4) before update_fulfill_htlc.
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "pay_internal.h"

static uint64_t channel_sat(const gz_che_t *e) { return e->cfg.base.funding_amount - e->cfg.base.payout_reserve; }

/* The member's balance with every update applied, and its pending
 * payments, incoming and (for L5) its own, which come back if they fail (as the channel engine's sums, from the
 * public log). A payment of the host's that the member failed back counts as incoming until its removal leaves
 * the log, as in the engine's L2a and L5 sum (l5_total): it is still on a commitment until then, and an invoice
 * issued into that room would be refused by the member's own check (rev450a L4). */
static void receivable(const gz_che_t *e, uint64_t *bal, uint64_t *pin, uint64_t *pout)
{
    uint64_t plus = 0, minus = 0;
    uint32_t i, j;
    *pin = *pout = 0;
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
        if (u->from == GZ_CH_SIDE_HOST && rem != GZ_CHE_FULFILL) *pin += u->amount;      /* RULE-PAY:ROOM_FAILED_BACK */
        if (u->from == GZ_CH_SIDE_MEMBER && !rem) *pout += u->amount;
    }
    *bal = e->p.member_base + plus >= minus ? e->p.member_base + plus - minus : 0;
}

/* L2a's part: channel_sat less the reserve the member imposes on the host and, under one, the member's own pending
 * payments, which come back to it if they fail (channel.md 7.3). */
static uint64_t l2a_room(const gz_che_t *e, uint64_t room, uint64_t pout)
{
    if (!e->cfg.host_reserve) return room;
    if (e->cfg.host_reserve >= room) return 0;
    room -= e->cfg.host_reserve;
    return room > pout ? room - pout : 0;
}

/* L5's part of a room: until a counting copy UNPROTECTED_MAX, and always the signer's cap, less the member's own
 * pending payments. */
static uint64_t l5_room(const gz_che_t *e, uint64_t room, uint64_t pout)
{
    uint64_t umax = gz_che_unprotected_max(e), cap = gz_che_balance_cap(e);
    if (e->env.copy_any || cap < umax) umax = cap;
    umax = umax > pout ? umax - pout : 0;
    return room > umax ? umax : room;
}

/* PM-3's room: what the member can still receive on the channel (L2, L2a,
 * L5), as an invoice is checked against it. */
uint64_t pay_can_receive(const gz_pay_chan_t *c)
{
    uint64_t bal, pin, pout, room;
    receivable(c->e, &bal, &pin, &pout);
    room = channel_sat(c->e);
    room = l5_room(c->e, l2a_room(c->e, room, pout), pout);
    return room > bal + pin ? room - bal - pin : 0;
}

static void in_free(gz_pay_in_t *r) { memset(r, 0, sizeof *r); }

/* An invoice slot a new invoice may take (job invslots, #300's LP-2;
 * payment.md PM-3a): 0 a free slot; 1 an invoice that expired unpaid; 2 a
 * paid one (PM-17: credited, its fulfil's removal irrevocably committed);
 * -1 not to be taken. Never while any payment for its hash is on record: that
 * payment may still need the invoice (its secret for a fulfil sent again
 * after a reconnection, its checks, its failure's count, its state shown).
 * 3, the last, a held one whose payment is over on a channel this run does not
 * have (D-heldpay-7). Never another held one (its secret released or about to
 * be; CN-18's kept payment included), never an open one before its expiry. A later payment of a taken
 * invoice's hash finds no invoice and is failed back
 * incorrect_or_unknown_payment_details, as a paid or expired one is (PM-14
 * check 3): never credited, the secret never sent. */
static int inv_reuse_class(const gz_pay_t *p, const gz_pay_inv_t *v)
{
    uint32_t k;
    int cls, ended = 0;
    if (!v->used) return 0;
    if (v->state == GZ_PAY_INV_OPEN && p->now >= v->expires_at) cls = 1;
    else if (v->state == GZ_PAY_INV_PAID) cls = 2;
    else if (v->state == GZ_PAY_INV_HELD) cls = 3;
    else return -1;
    for (k = 0; k < GZ_PAY_MAX_IN; k++) {
        if (pay_in_ended(p, &p->p.in[k])) {    /* waits for nothing more (D-heldpay-7); a place not in use is never so */
            ended |= p->p.in[k].ch == v->ch && p->p.in[k].id == v->held_id;
            continue;
        }
        if (p->p.in[k].used && p->p.in[k].ch == v->ch && memcmp(p->p.in[k].hash, v->hash, 32) == 0) return -1;
    }
    if (cls == 3 && !ended) return -1;
    return cls;
}

/* 1 if invoice a was paid, or expired, before b (both of one class): a
 * paid one by its payment's channel id (BOLT 2 numbers a channel's payments
 * in order, so on one channel the oldest payment received), then its expiry */
static int inv_older(const gz_pay_inv_t *a, const gz_pay_inv_t *b, int cls)
{
    if (cls == 2 && a->ch == b->ch && a->held_id != b->held_id) return a->held_id < b->held_id;
    return a->expires_at < b->expires_at;
}

/* The slot for a new invoice: a free one, else an expired unpaid invoice's,
 * else a paid one's, the oldest first (inv_older), so the newest stay shown,
 * else one whose payment is over (class 3); NULL when every other is open or
 * held. The table stays GZ_PAY_MAX_INV;
 * what leaves it is in the journal's earlier batches until the journal is
 * compacted (journal.md 9.2). */
static gz_pay_inv_t *inv_slot(gz_pay_t *p)
{
    gz_pay_inv_t *best = NULL;
    int best_cls = 4;
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_INV; i++) {
        gz_pay_inv_t *v = &p->p.inv[i];
        int cls = inv_reuse_class(p, v);
        if (cls < 0) continue;
        if (cls < best_cls || (cls == best_cls && cls && inv_older(v, best, cls))) {
            best = v;
            best_cls = cls;
        }
    }
    return best;
}

gz_pay_err_t gz_pay_invoice(gz_pay_t *p, uint32_t ch, uint64_t amount_msat, uint64_t expires_in_s,
                            gz_pay_invoice_t *inv, uint8_t *why, gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_inv_t *r = NULL, n;
    uint64_t bal, pin, pout, amt, room;
    uint32_t i;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (!p || !inv || !out || p->cfg.role != GZ_CH_SIDE_MEMBER || ch >= p->cfg.n_ch || amount_msat == 0 ||
        amount_msat % 1000u != 0 || expires_in_s == 0)
        return GZ_PAY_E_ARG;
    out->n = 0;
    memset(inv, 0, sizeof *inv);
    c = &p->cfg.ch[ch];
    amt = amount_msat / 1000u;
    /* PM-3: L1 (a design-2 factory past the gate) */
    if (!c->design2 || !c->e->cfg.gate_passed) {
        if (why) *why = GZ_PAY_WHY_NO_CHANNEL;
        return GZ_PAY_E_REFUSED;
    }
    /* PM-2: only on a path whose transactions all carry nSequence 1 */
    if (!c->path_seq1) {
        if (why) *why = GZ_PAY_WHY_PATH_DELAY;
        return GZ_PAY_E_REFUSED;
    }
    /* PM-3: L2, L2a, L5 at the time of issue (above_receivable) */
    receivable(c->e, &bal, &pin, &pout);
    room = channel_sat(c->e);
    room = l5_room(c->e, l2a_room(c->e, room, pout), pout);
    if (bal + pin + amt > room) {
        if (why) *why = GZ_PAY_WHY_ABOVE_RECEIVABLE;
        return GZ_PAY_E_REFUSED;
    }
    r = inv_slot(p);
    if (!r) return GZ_PAY_E_FULL;
    /* built apart: a refusal below leaves the slot's invoice as it was */
    memset(&n, 0, sizeof n);
    /* PM-2: the preimage and payment_secret from the secret class */
    if (p->cfg.random.fill(p->cfg.random.ctx, n.preimage, 32) != 0 ||
        p->cfg.random.fill(p->cfg.random.ctx, n.secret, 32) != 0) {
        memset(&n, 0, sizeof n);
        return GZ_PAY_E_STATE;
    }
    pay_note(p, "preimage", n.preimage, 32);         /* the secret scan (diagnostics 8.3), test builds */
    pay_note(p, "payment_secret", n.secret, 32);
    gz_ch_sha256(n.preimage, 32, n.hash);
    n.used = 1;
    n.state = GZ_PAY_INV_OPEN;
    n.ch = ch;
    n.amount_msat = amount_msat;
    n.c = gz_pay_invoice_c(c->n, c->A, c->B, c->M_host);
    n.expires_at = p->now + expires_in_s;
    /* the encoder omits c = 18 and the decoder defaults to it (PM-1): c is
     * always above, and never below L8a plus FINAL_SLACK (I-2) */
    if (n.c <= 18u || n.c < gz_pay_accept_delta(c->n, c->A, c->B, c->M_host) + c->A) {
        memset(&n, 0, sizeof n);
        return GZ_PAY_E_STATE;
    }
    if (r->used)                                                   /* what was over goes with its invoice (D-heldpay-7) */
        for (i = 0; i < GZ_PAY_MAX_IN; i++)
            if (p->p.in[i].used && p->p.in[i].ch == r->ch && memcmp(p->p.in[i].hash, r->hash, 32) == 0) in_free(&p->p.in[i]);
    *r = n;
    memset(&n, 0, sizeof n);
    memcpy(inv->hash, r->hash, 32);
    memcpy(inv->secret, r->secret, 32);
    inv->has_secret = 1;
    inv->amount_msat = amount_msat;
    inv->c = r->c;
    inv->expires_at = r->expires_at;
    memcpy(inv->payee_id, c->node_id, 33);
    memcpy(inv->host_id, c->host_id, 33);
    inv->scid = c->alias;
    inv->fee_base_msat = c->fee_base_msat;
    inv->fee_ppm = c->fee_ppm;
    inv->cltv_expiry_delta = c->fwd_delta;
    /* P1: the record, anchored, before the invoice is returned. Rule 1 off:
     * returned first */
    if (GZ_PAY_RULE(GZ_PAY_RULE_P1)) pay_save(p, out, ch, GZ_PAY_REC_INVOICE);
    out->act[out->n].kind = GZ_PAY_ACT_RETURN;
    out->act[out->n].ch = ch;
    out->act[out->n].records = 0;
    out->n++;
    if (!GZ_PAY_RULE(GZ_PAY_RULE_P1)) pay_save(p, out, ch, GZ_PAY_REC_INVOICE);
    return GZ_PAY_OK;
}

static gz_pay_inv_t *inv_find(gz_pay_t *p, uint32_t ch, const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (p->p.inv[i].used && p->p.inv[i].ch == ch && memcmp(p->p.inv[i].hash, hash, 32) == 0) return &p->p.inv[i];
    return NULL;
}

/* PM-14 checks 2 to 6 on a payment irrevocably committed: 0, or the code
 * it is failed back with. */
static uint16_t final_checks(gz_pay_t *p, const gz_pay_in_t *r, gz_pay_inv_t **match, int frozen)
{
    const gz_pay_chan_t *c = &p->cfg.ch[r->ch];
    gz_pay_hop_t hop;
    uint8_t next[GZ_PAY_ONION_LEN];
    gz_pay_inv_t *inv;
    uint16_t code;
    *match = NULL;
    /* L1 at release, and PM-2's path rule: fail back. Frozen (CN-18), the
     * gate failed with the balance held: the payment owed is kept for the
     * claim on chain, so the gate is not asked again (D-cn18-1) */
    if (!c->design2 || (!frozen && !c->e->cfg.gate_passed) || !c->path_seq1) return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    /* 2: the onion, a final payload */
    memset(&hop, 0, sizeof hop);
    code = p->cfg.onion.peel(p->cfg.onion.ctx, r->ch, r->onion, r->hash, &hop, next);
    if (code) return code;
    if (!hop.final) return GZ_PAY_F_INVALID_ONION_PAYLOAD;
    /* 3: an invoice of this channel, not expired, not paid or held by
     * another payment */
    inv = inv_find(p, r->ch, r->hash);
    if (!inv || p->now >= inv->expires_at) return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    if (GZ_PAY_RULE(GZ_PAY_RULE_ONCE) && inv->state != GZ_PAY_INV_OPEN &&
        !(inv->state == GZ_PAY_INV_HELD && inv->held_id == r->id))
        return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    /* 4: payment_secret, in constant time */
    if (GZ_PAY_RULE(GZ_PAY_RULE_SECRET) && (!hop.has_secret || !pay_ct_eq(hop.secret, inv->secret, 32)))
        return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    /* 5: the amounts, msat (no basic_mpp: total = amt_to_forward) */
    if (hop.total_msat != hop.amt_msat) return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    if (GZ_PAY_RULE(GZ_PAY_RULE_FINAL_AMT) && hop.amt_msat < inv->amount_msat) return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    if (hop.amt_msat / 2u > inv->amount_msat || (hop.amt_msat / 2u == inv->amount_msat && hop.amt_msat % 2u))
        return GZ_PAY_F_INCORRECT_OR_UNKNOWN;   /* PM-D7: above twice */
    if (r->amount > UINT64_MAX / 1000u || r->amount * 1000u < hop.amt_msat) return GZ_PAY_F_FINAL_INCORRECT_AMOUNT;
    /* 6: the expiry, L8a at the payee's own constants (I-2: the host's H18
     * plus the release margin A; the own route's L8b is not asked, a payment
     * without it waits for the host to go first) */
    if (hop.cltv > r->cltv) return GZ_PAY_F_FINAL_INCORRECT_CLTV;
    if ((uint64_t)r->cltv > (uint64_t)p->tip + GZ_PAY_CLTV_MAX) return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    if (p->tip >= c->host_stop_credit ||
        (uint64_t)r->cltv < (uint64_t)p->tip + gz_pay_accept_delta(c->n, c->A, c->B, c->M_host))
        return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    *match = inv;
    return 0;
}

void pay_payee_step(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    /* J-1 (journal.md 9.2a): one release a claim ladder covers per call (one
     * buffer, p->ladder, which the node reads before the call returns);
     * another release waits for the next call */
    int laddered = 0;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        gz_pay_in_t *r = &p->p.in[i];
        gz_pay_inv_t *inv;
        gz_che_htlc_t info;
        gz_che_t *e;
        uint16_t code;
        gz_che_err_t ce;
        if (!r->used || !pay_ch_known(p, r->ch)) continue;   /* D-heldpay-1: kept, its invoice and secret with it */
        e = p->cfg.ch[r->ch].e;
        if (!gz_che_htlc(e, GZ_CH_SIDE_HOST, r->id, &info) || info.refused) {
            /* gone: forgotten before any commitment, or its removal is
             * irrevocably committed (PM-17: credited now) */
            inv = inv_find(p, r->ch, r->hash);
            if (inv && inv->state != GZ_PAY_INV_OPEN && inv->held_id == r->id) {
                if (r->state == GZ_PAY_IN_RELEASED && !info.present) inv->state = GZ_PAY_INV_PAID;
                else if (r->state != GZ_PAY_IN_RELEASED) inv->state = GZ_PAY_INV_OPEN;
            }
            /* SL2-C5: a payment failed back is on record with its invoice */
            if (inv && r->state == GZ_PAY_IN_FAILING) {
                if (inv->fails < 0xffu) inv->fails++;
                inv->last_fail = r->fail_code;
            }
            if (r->state == GZ_PAY_IN_RELEASED || r->state == GZ_PAY_IN_FAILING) pay_save(p, out, r->ch, GZ_PAY_REC_PAYMENT_IN);
            in_free(r);
            continue;
        }
        if (!pay_ch_live(p, r->ch) || !info.irrevocable) continue;
        if (r->state == GZ_PAY_IN_FAILING) {   /* a fail a reconnection forgot: sent again */
            if (!info.removal) pay_fail_back(p, r->ch, r->id, r->fail_code, out);
            continue;
        }
        if (gz_che_frozen(e)) {
            /* CN-18 (D-cn18-1): nothing failed back or sent; a payment to
             * one of our invoices is kept (S4, the invoice with it) for the
             * claim on chain. Any other is left to the host's timeout. */
            if (r->state != GZ_PAY_IN_NEW || final_checks(p, r, &inv, 1) != 0) continue;
            if (gz_che_fulfill(e, r->id, inv->preimage, &p->scratch) != GZ_CHE_OK) {
                memset(&p->scratch, 0, sizeof p->scratch);
                continue;
            }
            inv->state = GZ_PAY_INV_HELD;
            inv->held_id = r->id;
            r->state = GZ_PAY_IN_RELEASED;
            if (p->scratch.n && p->scratch.act[0].kind == GZ_CHE_ACT_SAVE)
                p->scratch.act[0].records |= GZ_PAY_REC_PAYMENT_IN;   /* RULE-PAY:CN18_KEEP */
            pay_take(p, r->ch, 0, out);
            continue;
        }
        if (r->state == GZ_PAY_IN_RELEASED) {
            /* a release on record whose fulfil a reconnection forgot: sent
             * again, S4 first as before (payment.md 9) */
            inv = inv_find(p, r->ch, r->hash);
            if (info.removal || !inv) continue;
            if (gz_che_fulfill(e, r->id, inv->preimage, &p->scratch) == GZ_CHE_OK) pay_take(p, r->ch, 0, out);
            else memset(&p->scratch, 0, sizeof p->scratch);
            continue;
        }
        /* local-api.md 4.10 IL-5 steps 1 and 3: while the lock is due, no new
         * secret is released; the payment is failed back at once (B0-4).
         * CN-18's keep above runs first: a member whose gate failed keeps a
         * payment owed for the claim on chain and never fails it back; the
         * kept payment then holds the lock (H3 a) (D-235-merge-1) */
        if (p->frozen && GZ_PAY_RULE(GZ_PAY_RULE_FREEZE)) {
            inv = inv_find(p, r->ch, r->hash);
            if (inv && inv->state == GZ_PAY_INV_HELD && inv->held_id == r->id) inv->state = GZ_PAY_INV_OPEN;
            pay_fail_back(p, r->ch, r->id, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE, out);
            continue;
        }
        code = final_checks(p, r, &inv, 0);
        if (!code) {
            if (laddered) continue;   /* RULE-J1:ONE_LADDER_A_CALL */
            p->scratch.j1 = &p->ladder;
            ce = gz_che_fulfill(e, r->id, inv->preimage, &p->scratch);
            if (ce == GZ_CHE_OK) {
                inv->state = GZ_PAY_INV_HELD;
                inv->held_id = r->id;
                r->state = GZ_PAY_IN_RELEASED;
                /* P5: the release record (S4) is the channel engine's first
                 * action, before update_fulfill_htlc; it carries the invoice */
                if (p->scratch.n && p->scratch.act[0].kind == GZ_CHE_ACT_SAVE)
                    p->scratch.act[0].records |= GZ_PAY_REC_PAYMENT_IN;
                if (p->scratch.n && p->scratch.act[0].kind == GZ_CHE_ACT_SAVE &&
                    (p->scratch.act[0].records & GZ_CHE_REC_J1))
                    laddered = 1;
                pay_take(p, r->ch, 0, out);
                continue;
            }
            memset(&p->scratch, 0, sizeof p->scratch);
            if (ce == GZ_CHE_E_WAIT) {   /* L9: the copy's acknowledgement; held meanwhile */
                inv->state = GZ_PAY_INV_HELD;
                inv->held_id = r->id;
                continue;
            }
            if (ce != GZ_CHE_E_REFUSED || !gz_che_must_fail_back(e, r->id)) continue;
            code = GZ_PAY_F_INCORRECT_OR_UNKNOWN;   /* L8, L1, L7 at release (7.4) */
            if (inv->state == GZ_PAY_INV_HELD && inv->held_id == r->id) inv->state = GZ_PAY_INV_OPEN;
        }
        pay_fail_back(p, r->ch, r->id, code, out);
    }
}

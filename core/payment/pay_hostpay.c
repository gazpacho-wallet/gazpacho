/* The host pays a member's invoice (spec/payment.md 15a, HP-1 to HP-10): a
 * payment that starts at the host, from the host's own side of one channel
 * to the member of that channel, for an invoice that member made for that
 * channel. No route, no fee, no upstream: the host is the payer. It is how a
 * member of a real factory gets its first balance (an opening balance is
 * refused by the signer's rule and stays refused).
 *
 * Only gz_pay_host_send starts one, and nothing a peer sends reaches it: the
 * caller is the host's own local command. The record is the payer's
 * (`payment_out`, P2), saved before update_add_htlc; the add is sent once,
 * and offered again once, under the same record, when a reconnection forgot
 * it. An invoice paid, or that may be paid, is never paid again: its record
 * is kept until the invoice can no longer be paid by any clock (HP-7), and
 * with no record free the host pays nothing; the member's own payer has the
 * same rule and the same code (pay_once_*). The member checks the payment as
 * it checks every other (PM-14), and the channel engine keeps the gate, the
 * cap, the host's floor and 7.4's waits as for every offer of the host. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#include "pay_internal.h"

static gz_pay_outp_t *by_request(gz_pay_t *p, const uint8_t req[GZ_PAY_REQ_LEN])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->p.outp[i].used && memcmp(p->p.outp[i].request_id, req, GZ_PAY_REQ_LEN) == 0) return &p->p.outp[i];
    return NULL;
}

/* Whether `o`'s add is in its channel's log: the add under o's id, for o's
 * hash (ids are handed out again after a reconnection). */
static int present(const gz_pay_t *p, const gz_pay_outp_t *o, gz_che_htlc_t *info)
{
    if (o->id == GZ_CHE_NONE) return 0;
    if (!gz_che_htlc(p->cfg.ch[o->ch].e, GZ_CH_SIDE_HOST, o->id, info)) return 0;
    return memcmp(info->hash, o->hash, 32) == 0;
}

/* ---- one invoice is paid once: the memory of either payer, the host (HP-7) or a member (PM-4a) ----
 *
 * Which records may be forgotten. A failed payment's at any time (nothing
 * was paid by it). A paid one's only once its invoice has expired by the
 * clock and its own expiry block has passed on the chain. A pending one's
 * never (it may be paid, and the channel needs it), also when its channel
 * has ended on chain: the payee's side can claim its output there until the
 * payer's own claim is buried, and nothing here is told of that yet
 * (D-fix463-2). But the host's pending one on a channel whose output is
 * spent and buried (gz_pay_chan_t.over) goes as a paid one does
 * (D-fix462b-2): that channel takes no part in any payment again, and a
 * host pays many members, so each one that closed would take a place for
 * good. Whether the member took the money is then told by the chain alone;
 * the mark holds all the same. A member's own goes so too where its channel
 * has no engine in this run, past h_in (D-heldpay-6). `over` is read by the record's slot: in a
 * journal from before channel_open's field 35 (test builds) that slot may
 * hold another channel than the one that was paid over, and a payment still
 * pending on a live channel may then lose its record early. Its invoice is
 * still refused, by the mark. What is forgotten leaves its invoice's expiry behind, the mark, kept in the
 * record that takes its place and in every later one there. No invoice that
 * expires at or before a mark is paid (pay_once_why): a forgotten paid
 * invoice expires at or before its mark, so it is never paid again, whatever
 * the clock says later. The mark is on record in the same batch as the
 * payment that takes the place. */
static uint64_t expiry_of(const gz_pay_outp_t *o) { return o->ext ? o->scid : o->q.quote_expiry; }   /* payment.h, gz_pay_outp_t */

static uint64_t mark_of(const gz_pay_outp_t *o)
{
    uint64_t m = o->q.route_fee_limit_msat;
    if (o->ext) memcpy(&m, o->secret, sizeof m);
    return m;
}

void pay_once_note(gz_pay_outp_t *o, uint64_t expires_at, const gz_pay_outp_t *was)
{
    uint64_t m = was->used ? mark_of(was) : 0;
    if (was->used && was->state != GZ_PAY_OUT_FAILED && expiry_of(was) > m) m = expiry_of(was);
    if (o->ext) {
        o->scid = expires_at;
        memcpy(o->secret, &m, sizeof m);
    } else {
        o->q.quote_expiry = expires_at;
        o->q.route_fee_limit_msat = m;
    }
}

static int forgotten(const gz_pay_t *p, uint64_t expires_at)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->p.outp[i].used && expires_at <= mark_of(&p->p.outp[i])) return 1;
    return 0;
}

uint8_t pay_once_why(const gz_pay_t *p, uint64_t expires_at)
{
    if (p->now >= expires_at) return GZ_PAY_WHY_EXPIRED;
    /* it may be the paid invoice that was forgotten here (the clock was set back since) */
    if (forgotten(p, expires_at)) return GZ_PAY_WHY_MAYBE_PAID;
    /* D-payonce-2: a record is kept until its invoice expires, so that is bounded */
    if (expires_at - p->now > GZ_PAY_EXPIRY_MAX_S) return GZ_PAY_WHY_EXPIRES_TOO_LATE;
    /* D-payonce-4, D-fix463-1: what was paid after the backup is on no record */
    if (p->restored_at && (expires_at <= p->restored_at ||
                           expires_at - p->restored_at <= GZ_PAY_EXPIRY_MAX_S + GZ_PAY_RESTORE_SLACK_S))
        return GZ_PAY_WHY_MAYBE_PAID;
    return GZ_PAY_WHY_NONE;
}

/* The tip above which record `o`, not failed, may be forgotten; 0: at no tip. */
static uint32_t kept_through(const gz_pay_t *p, const gz_pay_outp_t *o)
{
    if (expiry_of(o) == 0) return 0;   /* not known: an older build's record */
    if (o->state == GZ_PAY_OUT_PENDING && o->ch < p->cfg.n_ch && p->cfg.ch[o->ch].over) {
        /* D-heldpay-6: a member's, only on a channel with no engine in this run, and not before its own claim could be sent */
        if (p->cfg.role == GZ_CH_SIDE_MEMBER) return pay_ch_known(p, o->ch) ? 0 : o->h_in;
        return o->h_out;               /* D-fix462b-2 */
    }
    return o->state == GZ_PAY_OUT_DONE ? o->h_out : 0;
}

/* A place for a new record: an unused one, a failed payment's, then one
 * that may be forgotten. */
int pay_once_place(const gz_pay_t *p)
{
    int i;
    for (i = 0; i < (int)GZ_PAY_MAX_OUTP; i++)
        if (!p->p.outp[i].used) return i;
    for (i = 0; i < (int)GZ_PAY_MAX_OUTP; i++)   /* every record is used from here on */
        if (p->p.outp[i].state == GZ_PAY_OUT_FAILED) return i;
    for (i = 0; i < (int)GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *o = &p->p.outp[i];
        uint32_t h = kept_through(p, o);
        if (h && p->now >= expiry_of(o) && p->tip > h) return i;
    }
    return -1;
}

void gz_pay_records_wait(const gz_pay_t *p, gz_pay_wait_t *w)
{
    uint64_t best = 0;
    uint32_t i;
    if (!w) return;
    memset(w, 0, sizeof *w);
    if (!p) return;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *o = &p->p.outp[i];
        uint32_t h = o->used && o->state != GZ_PAY_OUT_FAILED ? kept_through(p, o) : 0;
        uint64_t at;
        if (o->used && o->state == GZ_PAY_OUT_PENDING && !h) w->pending++;
        if (!h) continue;
        /* the later of the two, a block taken as ten minutes: only to choose the record to name */
        at = p->now + (h >= p->tip ? (uint64_t)(h - p->tip + 1u) * 600u : 0);
        if (expiry_of(o) > at) at = expiry_of(o);
        if (best && at >= best) continue;
        best = at;
        w->expires_at = expiry_of(o);
        w->block = h + 1u;
    }
}

/* The pending payment of the host whose add on `ch` has channel id `id`. */
static gz_pay_outp_t *by_id(gz_pay_t *p, uint32_t ch, uint64_t id)
{
    gz_che_htlc_t info;
    uint32_t i;
    if (id == GZ_CHE_NONE) return NULL;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        if (o->used && o->state == GZ_PAY_OUT_PENDING && o->ch == ch && o->id == id && present(p, o, &info)) return o;
    }
    return NULL;
}

uint64_t pay_host_offered(const gz_pay_t *p, uint32_t ch)
{
    uint64_t sum = 0;
    uint32_t i;
    if (p->cfg.role != GZ_CH_SIDE_HOST) return 0;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *o = &p->p.outp[i];
        if (o->used && o->state == GZ_PAY_OUT_PENDING && o->ch == ch) sum += o->amt_in;
    }
    return sum;
}

/* HP-9: one payment per hash toward a member. The host is paying `hash`
 * over `ch` itself: it offers that member no other payment of the hash (a
 * forward, an external hold) until its own has ended. */
int pay_host_pays(const gz_pay_t *p, uint32_t ch, const uint8_t hash[32])
{
    uint32_t i;
    if (p->cfg.role != GZ_CH_SIDE_HOST || !GZ_PAY_RULE(GZ_PAY_RULE_HOST_ONE)) return 0;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *o = &p->p.outp[i];
        if (o->used && o->state == GZ_PAY_OUT_PENDING && o->ch == ch && memcmp(o->hash, hash, 32) == 0) return 1;
    }
    return 0;
}

/* HP-9, the other way: a payment of `hash` that is not the host's own is on
 * its way to the member of `ch`: a forward or an external hold on record
 * and not ended, or an offer of the host still in the channel's log or in a
 * commitment. */
static int offered_already(const gz_pay_t *p, uint32_t ch, const uint8_t hash[32])
{
    const gz_che_persist_t *l = &p->cfg.ch[ch].e->p;
    const gz_ch_state_t *st[2];
    uint32_t i, k;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
        const gz_pay_fwd_t *f = &p->p.fwd[i];
        if (f->used && f->state != GZ_PAY_FWD_DONE && f->ch_out == ch && memcmp(f->hash, hash, 32) == 0) return 1;
    }
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++) {
        const gz_pay_xhold_t *h = &p->p.xhold[i];
        if (h->used && h->state != GZ_PAY_XH_END && h->ch == ch && memcmp(h->hash, hash, 32) == 0) return 1;
    }
    for (i = 0; i < l->n_upd; i++) {
        const gz_che_upd_t *u = &l->upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == GZ_CH_SIDE_HOST && !u->refused && memcmp(u->hash, hash, 32) == 0) return 1;
    }
    st[0] = l->own_n != GZ_CHE_NONE ? &l->own_state : NULL;
    st[1] = l->other_n != GZ_CHE_NONE ? &l->other_state : NULL;
    for (k = 0; k < 2; k++)
        for (i = 0; st[k] && i < st[k]->n_htlcs && i < GZ_CH_MAX_HTLC; i++)
            if (st[k]->htlcs[i].offered_by_host && memcmp(st[k]->htlcs[i].payment_hash, hash, 32) == 0) return 1;
    return 0;
}

/* What the member holds or may come to hold on the channel, as channel.md
 * 7.3 L5 sums it (the channel engine's own sum, from the public log): its
 * balance, every payment the host offered that is still in the log (one
 * failed back counts until it has left it), and its own pending payments,
 * which come back if they fail. */
static uint64_t member_total(const gz_che_t *e)
{
    uint64_t in = e->p.member_base, paid = 0;
    uint32_t i, j;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind != GZ_CHE_ADD || u->refused) continue;
        if (u->from == GZ_CH_SIDE_HOST) {
            in += u->amount;
            continue;
        }
        for (j = 0; j < e->p.n_upd; j++) {
            const gz_che_upd_t *x = &e->p.upd[j];
            if (x->kind == GZ_CHE_FULFILL && x->from != u->from && x->id == u->id) {
                paid += u->amount;
                break;
            }
        }
    }
    return in >= paid ? in - paid : 0;
}

/* HP-4: the cap. With `amount` more, the member's sum stays at or below
 * UNPROTECTED_MAX, whatever cap the channel is configured with. */
static int under_cap(const gz_che_t *e, uint64_t amount)
{
    uint64_t umax = gz_che_unprotected_max(e), held = member_total(e);
    return held <= umax && amount <= umax - held;
}

/* The host's channel configuration names the member's node key (all zero: not known to this host). */
static int key_known(const uint8_t id[33])
{
    uint8_t any = 0;
    uint32_t i;
    for (i = 0; i < 33; i++) any |= id[i];
    return any != 0;
}

/* HP-6: the dates. The payee's stop date, the host's own date for this
 * member, and the payee's floor L8a at the host's tip (PM-10 steps 4 and 7,
 * as for a payment the host forwards). */
static int dates_ok(const gz_pay_t *p, const gz_pay_chan_t *c, uint32_t h_out)
{
    if (p->tip >= c->host_stop_credit || h_out > c->host_force_by) return 0;
    return (uint64_t)h_out >= (uint64_t)p->tip + gz_pay_accept_delta(c->n, c->A, c->B, c->M_host);
}

/* The onion the member gets: PM-6's two hops built as a payer builds them,
 * the host's own layer taken off, so the member reads the same final layer
 * as for a payment the host forwards. */
static int build_onion(gz_pay_t *p, const gz_pay_outp_t *o, uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_hop_t h1, h2, got;
    uint8_t two[GZ_PAY_ONION_LEN];
    int ok;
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
    ok = p->cfg.onion.build(p->cfg.onion.ctx, o->host_id, &h1, o->payee_id, &h2, o->hash, two) == 0 &&
         p->cfg.onion.peel(p->cfg.onion.ctx, o->ch, two, o->hash, &got, onion) == 0 && !got.final;
    memset(&h2, 0, sizeof h2);
    memset(two, 0, sizeof two);
    return ok;
}

int pay_host_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_outp_t *o;
    if (p->cfg.role != GZ_CH_SIDE_HOST || !(o = by_id(p, ch, id))) return 0;
    memcpy(onion, o->onion, GZ_PAY_ONION_LEN);
    return 1;
}

/* update_add_htlc for `o` on its channel: the record (HP-1, P2) saved
 * first. 0 when the channel engine does not take it (its code in *ce): the
 * zero-balance gate, L5, the count, the host's floor, or a version it took
 * back at a refusal (7.4: GZ_CHE_E_WAIT). */
static int add(gz_pay_t *p, gz_pay_outp_t *o, gz_pay_out_t *out, gz_che_err_t *ce)
{
    gz_che_t *e = p->cfg.ch[o->ch].e;
    *ce = gz_che_add(e, o->amt_in, o->hash, o->h_out, &p->scratch);
    if (*ce != GZ_CHE_OK || p->scratch.n != 1) {
        memset(&p->scratch, 0, sizeof p->scratch);
        if (*ce == GZ_CHE_OK) *ce = GZ_CHE_E_STATE;
        return 0;
    }
    o->id = p->scratch.act[0].msg.id;
    o->committed = 0;
    pay_save(p, out, o->ch, GZ_PAY_REC_PAYMENT);   /* HP-1: before the add */
    pay_take(p, o->ch, 0, out);
    return 1;
}

/* HP-2 to HP-7 and HP-9 on a decoded invoice for channel slot `ch`, in order: the
 * reason it is not paid, or GZ_PAY_WHY_NONE with the amount and the expiry. */
static uint8_t checks(const gz_pay_t *p, uint32_t ch, const gz_pay_invoice_t *inv, uint64_t *amt_out, uint32_t *h_out)
{
    const gz_pay_chan_t *c = &p->cfg.ch[ch];
    const gz_che_t *e = c->e;
    uint64_t amt;
    uint8_t why;
    *amt_out = 0;
    *h_out = 0;
    /* HP-2: a design-2 factory past the gate (L1), the channel usable, the member there */
    if (!c->design2 || !e->cfg.gate_passed || e->p.failed || e->p.stopped) return GZ_PAY_WHY_NO_CHANNEL;
    if (!c->connected || !pay_ch_live(p, ch)) return GZ_PAY_WHY_HOST_OFFLINE;
    /* an amount in whole satoshis (the channel's unit), a payment_secret; not expired */
    if (!inv->has_secret || inv->amount_msat == 0 || inv->amount_msat % 1000u != 0) return GZ_PAY_WHY_NOT_AN_INVOICE;
    if ((why = pay_once_why(p, inv->expires_at)) != GZ_PAY_WHY_NONE) return why;   /* HP-7 */
    /* HP-3: only the member of this channel, only its own invoice: the
     * route hint's one hop is this host over this channel's alias, and the
     * payee is this channel's node key where the host knows it (a host
     * that does not is bound by its own key and the alias; the onion is
     * built for the invoice's key, so another key's payment cannot be read
     * by this member, and fails) */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HOST_OWN) &&
        (memcmp(inv->host_id, c->host_id, 33) != 0 || inv->scid != c->alias ||
         (key_known(c->node_id) && memcmp(inv->payee_id, c->node_id, 33) != 0)))
        return GZ_PAY_WHY_NO_CHANNEL;
    /* HP-9: not beside another payment of this hash to this member */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HOST_ONE) && offered_already(p, ch, inv->hash)) return GZ_PAY_WHY_ALREADY_PAID;
    amt = inv->amount_msat / 1000u;
    /* the terms' limits (PM-10 step 5), the host's own offers counted */
    if (amt < c->payment_min_sat) return GZ_PAY_WHY_BELOW_PAYMENT_MIN;
    if (amt > c->payment_max_sat) return GZ_PAY_WHY_ABOVE_PAYMENT_MAX;
    if (amt > c->max_in_flight_sat || pay_offered(p, ch) > c->max_in_flight_sat - amt) return GZ_PAY_WHY_ABOVE_RECEIVABLE;
    /* HP-4: the cap, then what the channel engine asks of every offer */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HOST_CAP) && (!under_cap(e, amt) || !gz_che_offer_fits(e, amt)))
        return GZ_PAY_WHY_ABOVE_RECEIVABLE;
    if (gz_che_pending_way(e, GZ_CH_SIDE_HOST) >= GZ_CHE_MAX_EACH_WAY) return GZ_PAY_WHY_TOO_MANY_PENDING;
    /* HP-6: the expiry, h = tip + c + PAY_PAD as a payer writes it (PM-6) */
    if ((uint64_t)inv->c + GZ_PAY_PAD > GZ_PAY_CLTV_MAX) return GZ_PAY_WHY_NOT_AN_INVOICE;
    if ((uint64_t)p->tip + inv->c + GZ_PAY_PAD >= 500000000u) return GZ_PAY_WHY_NOT_AN_INVOICE;
    if (!dates_ok(p, c, p->tip + inv->c + GZ_PAY_PAD)) return GZ_PAY_WHY_TOO_CLOSE_TO_END;
    *amt_out = amt;
    *h_out = p->tip + inv->c + GZ_PAY_PAD;
    return GZ_PAY_WHY_NONE;
}

gz_pay_err_t gz_pay_host_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN],
                              const gz_pay_invoice_t *inv, uint8_t *why, gz_pay_out_t *out)
{
    gz_pay_outp_t *o, was;
    uint64_t amt = 0;
    uint32_t h_out = 0, i;
    int at;
    gz_che_err_t ce = GZ_CHE_E_STATE;
    uint8_t w;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (!p || !request_id || !inv || !out || p->cfg.role != GZ_CH_SIDE_HOST || ch >= p->cfg.n_ch) return GZ_PAY_E_ARG;
    out->n = 0;
    /* H22 (payment.md 11): a restored host not proved current pays nothing */
    if (p->p.h22_stale) return GZ_PAY_E_STATE;
    /* HP-7: a request_id on record returns its payment and sends nothing;
     * so does an invoice already paid or pending */
    if (GZ_PAY_RULE(GZ_PAY_RULE_REQUEST) && by_request(p, request_id)) return GZ_PAY_OK;
    for (i = 0; GZ_PAY_RULE(GZ_PAY_RULE_REQUEST) && i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *x = &p->p.outp[i];
        if (x->used && x->state != GZ_PAY_OUT_FAILED && memcmp(x->hash, inv->hash, 32) == 0) {
            if (why) *why = GZ_PAY_WHY_ALREADY_PAID;
            return GZ_PAY_OK;
        }
    }
    w = checks(p, ch, inv, &amt, &h_out);
    if (w) {
        if (why) *why = w;
        return GZ_PAY_E_REFUSED;
    }
    if ((at = pay_once_place(p)) < 0) {
        if (why) *why = GZ_PAY_WHY_RECORDS_FULL;   /* HP-7: refused rather than a paid invoice forgotten */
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
    o->amt_in = amt;                      /* no fee: what leaves the host's side is what the member receives */
    o->amt_out_msat = inv->amount_msat;
    o->h_out = h_out;
    o->h_in = h_out;                      /* no upstream: one expiry */
    pay_once_note(o, inv->expires_at, &was);   /* the invoice's expiry, asked again at a re-add (HP-8), and before it is forgotten (HP-7) */
    o->used = 1;
    o->state = GZ_PAY_OUT_PENDING;
    if (!build_onion(p, o, o->onion) || !add(p, o, out, &ce)) {
        *o = was;                         /* nothing saved, nothing sent, nothing forgotten */
        memset(&was, 0, sizeof was);
        if (ce != GZ_CHE_E_REFUSED) return GZ_PAY_E_STATE;   /* not now: 7.4's wait, a channel not ready */
        if (why) *why = GZ_PAY_WHY_CHANNEL_REFUSED;          /* the gate, or the host's floor (7.1) */
        return GZ_PAY_E_REFUSED;
    }
    memset(&was, 0, sizeof was);
    return GZ_PAY_OK;
}

int pay_host_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_pay_outp_t *o = by_id(p, ch, w->m.id);
    uint8_t h[32];
    if (!o) return 0;
    gz_ch_sha256(w->m.preimage, 32, h);   /* the channel engine checked it too */
    if (memcmp(h, o->hash, 32) != 0) return 0;
    /* HP-8: kept on receipt, so in the batch of any commitment that holds
     * the fulfil's removal, or an earlier one (every batch is the whole
     * state): a payment the member took is never on record as failed. The
     * last answer the channel took decides: an earlier one that no commitment
     * holds was forgotten at a reconnection */
    memcpy(o->preimage, w->m.preimage, 32);
    o->has_preimage = 1;
    o->fail_code = 0;
    return 1;
}

int pay_host_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_pay_outp_t *o = by_id(p, ch, w->m.id);
    if (!o) return 0;
    o->has_preimage = 0;   /* a fulfil before it was forgotten (HP-8): this payment is not on record as done */
    memset(o->preimage, 0, sizeof o->preimage);
    o->fail_code = w->fail_code ? w->fail_code : GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    return 1;
}

int pay_host_on_refused(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    uint32_t i;
    if (w->m.id == GZ_CHE_NONE) return 0;
    /* 7.4: the member refused the offer by its own state, and the channel
     * engine has dropped it from the log already: the record is found by
     * the id it still holds. It is never offered again under this record; the
     * failure is in this call's batch (pay_host_step ends it), so only a host
     * killed before that batch offers it once more, as if never answered */
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        if (!o->used || o->state != GZ_PAY_OUT_PENDING || o->ch != ch || o->id != w->m.id) continue;
        o->readded = 1;
        o->fail_code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
        return 1;
    }
    return 0;
}

static void end(gz_pay_t *p, gz_pay_outp_t *o, uint8_t state, uint8_t why, gz_pay_out_t *out)
{
    o->state = state;
    o->why = why;
    pay_save(p, out, o->ch, GZ_PAY_REC_PAYMENT);
}

/* HP-8: the host's own payments at each step. No deadline is signalled for
 * one (HP-10): the host has nothing upstream to claim, and a payment the
 * member neither takes nor fails only keeps its amount on the host's side
 * of a commitment until the channel ends. */
void pay_host_step(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    gz_che_htlc_t info;
    /* every payment a reconnection forgot gives its id up first, so that
     * none takes a re-added one's id for its own */
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        if (o->used && o->state == GZ_PAY_OUT_PENDING && pay_ch_known(p, o->ch) && !o->committed && !present(p, o, &info))
            o->id = GZ_CHE_NONE;
    }
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &p->p.outp[i];
        const gz_pay_chan_t *c;
        gz_che_err_t ce = GZ_CHE_OK;
        uint8_t w = GZ_PAY_WHY_NONE;
        if (!o->used || o->state != GZ_PAY_OUT_PENDING || !pay_ch_known(p, o->ch)) continue;   /* D-fix462c-3 */
        c = &p->cfg.ch[o->ch];
        if (present(p, o, &info)) {
            if (info.other_signed) o->committed = 1;
            continue;
        }
        if (o->committed) {
            /* removed, the removal irrevocably committed: done with the
             * preimage (the host's proof of payment), else failed */
            if (o->has_preimage) end(p, o, GZ_PAY_OUT_DONE, GZ_PAY_WHY_NONE, out);
            else end(p, o, GZ_PAY_OUT_FAILED, GZ_PAY_WHY_FAILED, out);
            continue;
        }
        /* in no commitment: forgotten at a reconnection, never sent, or
         * refused. Offered again once if every check still passes, else
         * failed; never a second add while the first is in a commitment */
        if (!pay_ch_live(p, o->ch) || !c->connected) continue;
        if (o->readded) w = GZ_PAY_WHY_FAILED;   /* forgotten twice, or refused: once only */
        else if (!c->design2 || !c->e->cfg.gate_passed) w = GZ_PAY_WHY_NO_CHANNEL;
        else if (p->now >= o->q.quote_expiry) w = GZ_PAY_WHY_EXPIRED;
        else if (!dates_ok(p, c, o->h_out)) w = GZ_PAY_WHY_TOO_CLOSE_TO_END;
        else if (GZ_PAY_RULE(GZ_PAY_RULE_HOST_CAP) && !under_cap(c->e, o->amt_in)) w = GZ_PAY_WHY_ABOVE_RECEIVABLE;
        else if (!build_onion(p, o, o->onion)) w = GZ_PAY_WHY_FAILED;
        else if (!add(p, o, out, &ce)) {
            if (ce == GZ_CHE_E_WAIT) continue;   /* 7.4: a version taken back; it waits */
            w = GZ_PAY_WHY_CHANNEL_REFUSED;
        }
        if (w) end(p, o, GZ_PAY_OUT_FAILED, w, out);
        else o->readded = 1;
    }
}

/* The payment engine's node: the channel calls, the actions, the formulas
 * (spec/payment.md; gazpacho/payment.h). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#include "pay_internal.h"

#define PAY_MAGIC 0x70617931u   /* "pay1" */

/* ---- formulas ---- */

uint32_t gz_pay_record_type(uint32_t f)
{
    if (f & GZ_PAY_REC_INVOICE) return 0x00060002u;
    if (f & GZ_PAY_REC_PAYMENT) return 0x00060004u;
    /* journal.md 9.3 (Slice 5 piece 3): anchored, so ahead of payment_in and resolved */
    if (f & GZ_PAY_REC_EXT_PAY) return 0x00060014u;
    if (f & GZ_PAY_REC_EXT_RESULT) return 0x00060016u;
    if (f & GZ_PAY_REC_EXT_HOLD) return 0x00060018u;
    if (f & GZ_PAY_REC_EXT_HOLD_ADD) return 0x0006001au;
    if (f & GZ_PAY_REC_EXT_HOLD_END) return 0x0006001cu;
    if (f & GZ_PAY_REC_PAYMENT_IN) return 0x00060006u;
    if (f & GZ_PAY_REC_FORWARD) return 0x00060008u;
    if (f & GZ_PAY_REC_PREIMAGE) return 0x0006000au;
    if (f & GZ_PAY_REC_RESOLVED) return 0x0006000cu;
    return 0x00060010u;
}

uint32_t gz_pay_final_delta(uint32_t n, uint32_t A, uint32_t B, uint32_t M)
{
    return (n + 1u) * A + (B ? B - 1u : 0u) + M;
}

uint32_t gz_pay_accept_delta(uint32_t n, uint32_t A, uint32_t B, uint32_t M_host)
{
    return gz_pay_final_delta(n, A, B, M_host) + A;   /* the release margin R = A (I-2, fix round 1) */
}

uint32_t gz_pay_invoice_c(uint32_t n, uint32_t A, uint32_t B, uint32_t M_host)
{
    return gz_pay_accept_delta(n, A, B, M_host) + A;   /* FINAL_SLACK = A (PM-D9); M_host + A, not M (I-2) */
}

uint32_t gz_pay_in_delta(uint32_t n_payer, uint32_t A, uint32_t B, uint32_t M_host)
{
    return (n_payer + 2u) * A + (B ? B - 1u : 0u) + M_host;
}

uint32_t gz_pay_fwd_delta_min(uint32_t d_max, uint32_t A, uint32_t B, uint32_t M_host, uint32_t claim_delay)
{
    uint32_t d = gz_ch_claim_delay(claim_delay);
    if (d == 0) return 0;
    return (d_max + 5u) * A + (B ? B - 1u : 0u) + M_host + d;   /* CE-1: plus D */
}

uint32_t gz_pay_in_delta_member(uint32_t n_payer, uint32_t A, uint32_t B, uint32_t M_host, uint32_t claim_delay)
{
    uint32_t d = gz_ch_claim_delay(claim_delay);
    if (d == 0) return 0;
    return gz_pay_in_delta(n_payer, A, B, M_host) + d;   /* CE-1: plus D */
}

uint64_t gz_pay_fee_msat(uint64_t amt_out_msat, uint32_t base_msat, uint32_t ppm)
{
    /* (amt / 1e6) * ppm stays below 2^64 only while ppm is at most about
     * 8.7e6 for amounts up to 2.1e18 msat (21e6 BTC, about 2^61): callers
     * whose amount comes from a peer bound ppm first (the hold request
     * refuses ppm above 1e6, a fee above the amount; review B of #285, L-b4) */
    return (uint64_t)base_msat + (amt_out_msat / 1000000u) * ppm + ((amt_out_msat % 1000000u) * ppm) / 1000000u;
}

/* ---- helpers ---- */

int pay_ct_eq(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    size_t i;
    for (i = 0; i < n; i++) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}

static void out_reset(gz_pay_out_t *out) { out->n = 0; }

void pay_save(gz_pay_t *p, gz_pay_out_t *out, uint32_t ch, uint32_t records)
{
    gz_pay_act_t *a;
    if (out->n == GZ_PAY_MAX_ACT) return;
    a = &out->act[out->n++];
    memset(a, 0, sizeof *a);
    a->kind = GZ_PAY_ACT_SAVE;
    a->ch = ch;
    a->records = records;
    p->p.seq++;
}

gz_pay_in_t *pay_in_find(gz_pay_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_IN; i++)
        if (p->p.in[i].used && p->p.in[i].ch == ch && p->p.in[i].id == id) return &p->p.in[i];
    return NULL;
}

int pay_ch_live(const gz_pay_t *p, uint32_t ch)
{
    const gz_che_t *e;
    if (ch >= p->cfg.n_ch) return 0;
    e = p->cfg.ch[ch].e;
    return e && !e->p.failed && !e->p.stopped && !e->p.reest && e->p.own_n != GZ_CHE_NONE;
}

/* Whether this run has the records of channel `ch`. A channel the signer did not bind again (a restored wallet's, or one it
 * had no room for) has an engine with no commitment in its place: that a payment is not there says nothing of it. */
int pay_ch_known(const gz_pay_t *p, uint32_t ch)
{
    return ch < p->cfg.n_ch && p->cfg.ch[ch].e && p->cfg.ch[ch].e->p.own_n != GZ_CHE_NONE;
}

int pay_in_ended(const gz_pay_t *p, const gz_pay_in_t *r)
{
    const gz_pay_chan_t *c;
    if (!r->used || p->cfg.role != GZ_CH_SIDE_MEMBER || r->ch >= p->cfg.n_ch || pay_ch_known(p, r->ch)) return 0;
    c = &p->cfg.ch[r->ch];
    return c->over && gz_pay_ended(r->cltv, p->tip, c->over_at, c->A, c->B);
}

/* The place of a record that is over, when no other is free: its invoice's goes with it, if that waits for it. */
static gz_pay_in_t *in_ended_place(gz_pay_t *p)
{
    uint32_t i, k;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        gz_pay_in_t *r = &p->p.in[i];
        if (!pay_in_ended(p, r)) continue;
        for (k = 0; k < GZ_PAY_MAX_INV; k++) {
            gz_pay_inv_t *v = &p->p.inv[k];
            if (v->used && v->state == GZ_PAY_INV_HELD && v->ch == r->ch && v->held_id == r->id) memset(v, 0, sizeof *v);
        }
        return r;
    }
    return NULL;
}

static int attach(gz_pay_t *p, uint32_t ch, gz_pay_wire_t *w)
{
    w->has_onion = 1;
    if (p->cfg.role == GZ_CH_SIDE_MEMBER) return pay_payer_onion(p, ch, w->m.id, w->onion);
    if (pay_host_onion(p, ch, w->m.id, w->onion)) return 1;       /* the host's own payment (HP-1) */
    if (pay_ext_hold_onion(p, ch, w->m.id, w->onion)) return 1;   /* Part 2: an offer of a held payment (PW-14) */
    return pay_forward_onion(p, ch, w->m.id, w->onion);
}

void pay_take(gz_pay_t *p, uint32_t ch, uint16_t fail_code, gz_pay_out_t *out)
{
    uint32_t i;
    for (i = 0; i < p->scratch.n && out->n < GZ_PAY_MAX_ACT; i++) {
        const gz_che_act_t *c = &p->scratch.act[i];
        gz_pay_act_t *a = &out->act[out->n++];
        memset(a, 0, sizeof *a);
        a->ch = ch;
        if (c->kind == GZ_CHE_ACT_SAVE) {
            /* the whole batch to the node before its action (SL2-E2a) */
            if (p->cfg.batch.batch) p->cfg.batch.batch(p->cfg.batch.ctx, ch, c->records, &p->scratch);
            a->kind = GZ_PAY_ACT_SAVE;
            a->records = c->records;
            p->p.seq++;
            continue;
        }
        a->kind = GZ_PAY_ACT_SEND;
        a->w.m = c->msg;
        if (c->msg.type == GZ_CHE_MSG_ADD && !attach(p, ch, &a->w)) {
            /* no onion for it: sent without one, the receiver fails it back */
            a->w.has_onion = 0;
            memset(a->w.onion, 0, sizeof a->w.onion);
        }
        if (c->msg.type == GZ_CHE_MSG_FAIL) {
            gz_pay_in_t *r = pay_in_find(p, ch, c->msg.id);
            a->w.fail_code = fail_code ? fail_code : (r && r->fail_code ? r->fail_code : GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE);
        }
    }
    memset(&p->scratch, 0, sizeof p->scratch);
}

int pay_fail_back(gz_pay_t *p, uint32_t ch, uint64_t id, uint16_t code, gz_pay_out_t *out)
{
    gz_pay_in_t *r;
    if (!pay_ch_live(p, ch)) return 0;
    if (gz_che_fail(p->cfg.ch[ch].e, id, &p->scratch) != GZ_CHE_OK) {
        memset(&p->scratch, 0, sizeof p->scratch);
        return 0;
    }
    r = pay_in_find(p, ch, id);
    if (r) {
        r->state = GZ_PAY_IN_FAILING;
        r->fail_code = code;
    }
    pay_take(p, ch, code, out);
    return 1;
}

/* ---- the node ---- */

static gz_pay_err_t init_cfg(gz_pay_t *p, const gz_pay_config_t *cfg)
{
    uint32_t i;
    if (!p || !cfg || (cfg->role != GZ_CH_SIDE_HOST && cfg->role != GZ_CH_SIDE_MEMBER) || cfg->n_ch == 0 ||
        cfg->n_ch > GZ_PAY_MAX_CH || !cfg->onion.build || !cfg->onion.peel || !cfg->random.fill)
        return GZ_PAY_E_ARG;
    for (i = 0; i < cfg->n_ch; i++) {
        const gz_pay_chan_t *c = &cfg->ch[i];
        if (!c->e || c->e->cfg.role != cfg->role || c->A == 0 || c->B == 0) return GZ_PAY_E_ARG;
    }
    memset(p, 0, sizeof *p);
    p->cfg = *cfg;
    p->p.magic = PAY_MAGIC;
    p->p.role = (uint8_t)cfg->role;
    return GZ_PAY_OK;
}

static int nonzero(const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    size_t i;
    for (i = 0; i < n; i++) d |= b[i];
    return d != 0;
}

static uint8_t h22_all(const gz_pay_t *p)
{
    uint8_t all = GZ_PAY_H22_RECORDS;
    uint32_t k;
    for (k = 0; k < p->cfg.n_ch; k++) all |= (uint8_t)(1u << k);
    return all;
}

/* H22: a host not proved current signs and revokes nothing (rev2nd202
 * R2-1). Its guard copy is frozen while it is blocked, so any commitment it
 * revoked meanwhile would be below the guard, and a later restore with that
 * guard would pass a revoked commitment as its latest. */
static int h22_blocked(const gz_pay_t *p)
{
    return p->cfg.role == GZ_CH_SIDE_HOST && p->p.h22_stale != 0;
}

/* A new host's instance, or none for a member: an engine with no records. */
static gz_pay_err_t init_fresh(gz_pay_t *p, const gz_pay_config_t *cfg)
{
    gz_pay_err_t r = init_cfg(p, cfg);
    if (r != GZ_PAY_OK) return r;
    /* the host's instance: what binds its guard to these records (H22) */
    if (cfg->role == GZ_CH_SIDE_HOST &&
        (cfg->random.fill(cfg->random.ctx, p->p.instance, sizeof p->p.instance) != 0 ||
         !nonzero(p->p.instance, sizeof p->p.instance))) {
        memset(p, 0, sizeof *p);
        return GZ_PAY_E_STATE;
    }
    return GZ_PAY_OK;
}

/* The secret scan (diagnostics 8.3), test builds: every preimage and
 * payment_secret the records just loaded hold */
static void note_restored(const gz_pay_t *p)
{
    uint32_t i;
    if (!p->cfg.note.told) return;
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (p->p.inv[i].used) {
            pay_note(p, "preimage_restored", p->p.inv[i].preimage, 32);
            pay_note(p, "payment_secret", p->p.inv[i].secret, 32);
        }
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->p.outp[i].used && p->p.outp[i].has_preimage)
            pay_note(p, "preimage_restored", p->p.outp[i].preimage, 32);
    for (i = 0; i < GZ_PAY_MAX_FWD; i++)
        if (p->p.fwd[i].used && p->p.fwd[i].has_preimage)
            pay_note(p, "preimage_restored", p->p.fwd[i].preimage, 32);
    for (i = 0; i < GZ_PAY_MAX_EXT; i++)
        if (p->p.ext[i].used && p->p.ext[i].state == GZ_PAY_EXT_DONE && p->p.ext[i].result == GZ_HN_PAY_SUCCEEDED)
            pay_note(p, "preimage_restored", p->p.ext[i].preimage, 32);
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++)
        if (p->p.xhold[i].used && p->p.xhold[i].has_preimage)
            pay_note(p, "preimage_restored", p->p.xhold[i].preimage, 32);
}

gz_pay_err_t gz_pay_init(gz_pay_t *p, const gz_pay_config_t *cfg)
{
    uint32_t k;
    gz_pay_err_t r = init_fresh(p, cfg);
    if (r != GZ_PAY_OK) return r;
    /* a host over channels that already hold a co-signed commitment of its
     * own has lost its payment records (or restored only its channels): its
     * new instance matches no guard, so it is blocked for good (R2-2) */
    if (cfg->role == GZ_CH_SIDE_HOST && GZ_PAY_RULE(GZ_PAY_RULE_H22))
        for (k = 0; k < cfg->n_ch; k++)
            if (cfg->ch[k].e->p.own_n != GZ_CHE_NONE) p->p.h22_stale = h22_all(p);
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_restore(gz_pay_t *p, const gz_pay_config_t *cfg, const gz_pay_persist_t *saved)
{
    gz_pay_err_t r;
    if (!saved || saved->magic != PAY_MAGIC || !cfg || saved->role != (uint8_t)cfg->role) return GZ_PAY_E_ARG;
    r = init_cfg(p, cfg);
    if (r != GZ_PAY_OK) return r;
    p->p = *saved;
    note_restored(p);
    /* H22 fails closed (rev2nd202 M-2): a restored host is blocked until
     * gz_pay_restored is shown its guard, whatever it was restored from */
    if (cfg->role == GZ_CH_SIDE_HOST && GZ_PAY_RULE(GZ_PAY_RULE_H22))
        p->p.h22_stale = (uint8_t)(h22_all(p) | p->p.h22_behind);
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_reload(gz_pay_t *p, const gz_pay_config_t *cfg, const gz_pay_persist_t *saved)
{
    gz_pay_err_t r;
    if (!cfg) return GZ_PAY_E_ARG;
    if (!saved) return init_fresh(p, cfg);   /* none saved yet: no record to be behind (no R2-2) */
    if (saved->magic != PAY_MAGIC || saved->role != (uint8_t)cfg->role || saved == &p->p) return GZ_PAY_E_ARG;
    r = init_cfg(p, cfg);
    if (r != GZ_PAY_OK) return r;
    /* the records as saved, H22's block and what a guard proved behind
     * included: nothing is re-armed and nothing lifted */
    p->p = *saved;
    note_restored(p);
    return GZ_PAY_OK;
}

void gz_pay_set_env(gz_pay_t *p, uint32_t tip, uint64_t now)
{
    if (!p) return;
    p->tip = tip;
    p->now = now;
}

void gz_pay_set_restored(gz_pay_t *p, uint64_t at)
{
    if (p) p->restored_at = p->cfg.role == GZ_CH_SIDE_MEMBER ? at : 0;   /* a restored host pays nothing (H22) */
}

/* An incoming payment irrevocably committed with no record (the table was
 * full when it arrived): failed back, never kept (PM-13). */
static void orphans(gz_pay_t *p, gz_pay_out_t *out)
{
    gz_ch_side_t them = p->cfg.role == GZ_CH_SIDE_HOST ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST;
    uint32_t k, i;
    for (k = 0; k < p->cfg.n_ch; k++) {
        const gz_che_t *e = p->cfg.ch[k].e;
        if (!pay_ch_live(p, k)) continue;
        for (i = 0; i < e->p.n_upd; i++) {
            const gz_che_upd_t *u = &e->p.upd[i];
            gz_che_htlc_t info;
            if (u->kind != GZ_CHE_ADD || u->from != (uint8_t)them || pay_in_find(p, k, u->id)) continue;
            if (!gz_che_htlc(e, them, u->id, &info) || !info.irrevocable || info.removal || info.refused) continue;
            pay_fail_back(p, k, u->id, GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE, out);
        }
    }
}

/* What the node does next, after any call: each role's rules (payment.md 9). */
static void step(gz_pay_t *p, gz_pay_out_t *out)
{
    /* H22: a restored host whose records are not proved current forwards,
     * fulfils and fails back nothing (payment.md 11): a link or a learned
     * secret newer than its backup may be missing */
    if (p->cfg.role == GZ_CH_SIDE_HOST && p->p.h22_stale) return;
    orphans(p, out);
    if (p->cfg.role == GZ_CH_SIDE_MEMBER) {
        pay_payee_step(p, out);
        pay_payer_step(p, out);
    } else {
        pay_ext_host_step(p, out);   /* Part 2: quoted payments out and held payments in, before the forwards */
        pay_back_late(p, out);
        pay_back_step(p, out);
        pay_forward_step(p, out);
        pay_back_step(p, out);
        pay_back_deadlines(p, out);
        pay_host_step(p, out);   /* the host's own payments, after every member's (HP-8) */
    }
}

/* An incoming update_add_htlc taken into the log: its onion kept with it
 * (payment_in, saved in the S2 batch that commits it at the latest). */
static void on_add(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    gz_che_htlc_t info;
    gz_pay_in_t *r = pay_in_find(p, ch, w->m.id);
    uint32_t i;
    if (!gz_che_htlc(p->cfg.ch[ch].e, p->cfg.role == GZ_CH_SIDE_HOST ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST, w->m.id,
                     &info) ||
        info.refused)
        return;
    for (i = 0; !r && i < GZ_PAY_MAX_IN; i++)
        if (!p->p.in[i].used) r = &p->p.in[i];
    if (!r) r = in_ended_place(p);                                 /* D-heldpay-7 */
    if (!r) return;   /* full: no record, so it is failed back (pay_*_step) */
    memset(r, 0, sizeof *r);
    r->used = 1;
    r->state = GZ_PAY_IN_NEW;
    r->ch = ch;
    r->id = w->m.id;
    memcpy(r->hash, w->m.hash, 32);
    r->amount = w->m.amount;
    r->cltv = w->m.cltv;
    if (w->has_onion) memcpy(r->onion, w->onion, GZ_PAY_ONION_LEN);
}

gz_pay_err_t gz_pay_recv(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_che_err_t *che, gz_pay_out_t *out)
{
    gz_che_err_t r;
    if (che) *che = GZ_CHE_OK;
    if (!p || !w || !out || ch >= p->cfg.n_ch) return GZ_PAY_E_ARG;
    out_reset(out);
    pay_ext_begin(p);
    if (h22_blocked(p)) return GZ_PAY_E_STATE;   /* H22: nothing signed or revoked (R2-1) */
    pay_back_late(p, out);
    r = gz_che_recv(p->cfg.ch[ch].e, &w->m, &p->scratch);
    if (r != GZ_CHE_OK) {
        if (che) *che = r;
        pay_take(p, ch, 0, out);
        step(p, out);
        return GZ_PAY_E_CHANNEL;
    }
    pay_take(p, ch, 0, out);
    switch (w->m.type) {
    case GZ_CHE_MSG_ADD: on_add(p, ch, w); break;
    case GZ_CHE_MSG_FULFILL:
        pay_note(p, "preimage_received", w->m.preimage, 32);   /* diagnostics 8.3, test builds */
        if (p->cfg.role == GZ_CH_SIDE_MEMBER) pay_payer_on_fulfill(p, ch, w);
        else if (pay_host_on_fulfill(p, ch, w)) break;   /* the host's own payment: never a forward's secret (HP-9) */
        else if (!pay_ext_on_fulfill(p, ch, w, out)) pay_back_on_fulfill(p, ch, w, out);   /* P12, or P4 */
        break;
    case GZ_CHE_MSG_FAIL:
        if (p->cfg.role == GZ_CH_SIDE_MEMBER) pay_payer_on_fail(p, ch, w);
        else if (!pay_host_on_fail(p, ch, w)) pay_back_on_fail(p, ch, w);
        break;
    case GZ_CHE_MSG_REFUSED:
        if (p->cfg.role == GZ_CH_SIDE_HOST && !pay_host_on_refused(p, ch, w)) pay_back_on_refused(p, ch, w);
        break;
    default: break;
    }
    step(p, out);
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_commit(gz_pay_t *p, uint32_t ch, gz_pay_out_t *out)
{
    gz_che_err_t r;
    if (!p || !out || ch >= p->cfg.n_ch) return GZ_PAY_E_ARG;
    out_reset(out);
    pay_ext_begin(p);
    if (h22_blocked(p)) return GZ_PAY_E_STATE;   /* H22: nothing signed or revoked (R2-1) */
    pay_back_late(p, out);
    r = gz_che_commit(p->cfg.ch[ch].e, &p->scratch);
    if (r != GZ_CHE_OK) {
        memset(&p->scratch, 0, sizeof p->scratch);
        return r == GZ_CHE_E_STATE ? GZ_PAY_E_STATE : GZ_PAY_E_CHANNEL;
    }
    pay_take(p, ch, 0, out);
    step(p, out);
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_reconnect(gz_pay_t *p, uint32_t ch, gz_pay_out_t *out)
{
    gz_che_err_t r;
    if (!p || !out || ch >= p->cfg.n_ch) return GZ_PAY_E_ARG;
    out_reset(out);
    /* allowed while blocked (H22): it sends channel_reestablish only,
     * signs and revokes nothing; the peer's answer is refused by
     * gz_pay_recv, so nothing is retransmitted */
    r = gz_che_reconnect(p->cfg.ch[ch].e, &p->scratch);
    if (r != GZ_CHE_OK) {
        memset(&p->scratch, 0, sizeof p->scratch);
        return GZ_PAY_E_CHANNEL;
    }
    pay_take(p, ch, 0, out);
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_tick(gz_pay_t *p, gz_pay_out_t *out)
{
    if (!p || !out) return GZ_PAY_E_ARG;
    out_reset(out);
    pay_ext_begin(p);
    pay_back_late(p, out);
    step(p, out);
    return GZ_PAY_OK;
}

/* ---- the host's restore guard (H22, SL2-C3c) ---- */

int gz_pay_guard(const gz_pay_t *p, gz_pay_guard_t *g)
{
    uint32_t k;
    if (!g) return 0;
    memset(g, 0, sizeof *g);
    /* a member's is never consulted; a host not proved current must not
     * vouch for its own records (rev2nd202 M-1, M-3) */
    if (!p || p->cfg.role != GZ_CH_SIDE_HOST || p->p.h22_stale) return 0;
    memcpy(g->instance, p->p.instance, sizeof g->instance);
    memcpy(g->host_id, p->cfg.ch[0].host_id, sizeof g->host_id);
    g->seq = p->p.seq;
    g->n_ch = p->cfg.n_ch;
    for (k = 0; k < GZ_PAY_MAX_CH; k++) {
        const gz_che_t *e = k < p->cfg.n_ch ? p->cfg.ch[k].e : NULL;
        g->own_n[k] = e ? e->p.own_n : GZ_CHE_NONE;
        if (e) {
            memcpy(g->funding_txid[k], e->cfg.base.funding_txid, 32);
            g->funding_vout[k] = e->cfg.base.funding_vout;
        }
    }
    return 1;
}

/* The guard names this host: its instance, its key, and its channels
 * (rev2nd202 M-1). */
static int guard_ours(const gz_pay_t *p, const gz_pay_guard_t *g)
{
    uint32_t k;
    if (!g || g->n_ch != p->cfg.n_ch || !nonzero(p->p.instance, sizeof p->p.instance) ||
        !pay_ct_eq(g->instance, p->p.instance, sizeof g->instance) ||
        memcmp(g->host_id, p->cfg.ch[0].host_id, sizeof g->host_id) != 0)
        return 0;
    for (k = 0; k < p->cfg.n_ch; k++) {
        const gz_che_t *e = p->cfg.ch[k].e;
        if (!e || memcmp(g->funding_txid[k], e->cfg.base.funding_txid, 32) != 0 ||
            g->funding_vout[k] != e->cfg.base.funding_vout)
            return 0;
    }
    return 1;
}

gz_pay_err_t gz_pay_restored(gz_pay_t *p, const gz_pay_guard_t *g, gz_pay_out_t *out)
{
    uint32_t k;
    uint8_t behind;
    int bumped = 0;
    if (!p || !out) return GZ_PAY_E_ARG;
    out->n = 0;
    if (p->cfg.role != GZ_CH_SIDE_HOST) return GZ_PAY_E_ARG;
    if (!GZ_PAY_RULE(GZ_PAY_RULE_H22)) {   /* rule 11 off: nothing is checked */
        p->p.h22_stale = 0;
        return GZ_PAY_OK;
    }
    if (!guard_ours(p, g)) {
        /* no guard, or not this host's: nothing proved, all blocked */
        p->p.h22_stale = (uint8_t)(h22_all(p) | p->p.h22_behind);
        return GZ_PAY_OK;
    }
    behind = p->p.h22_behind;
    if (g->seq > p->p.seq) behind |= GZ_PAY_H22_RECORDS;
    for (k = 0; k < p->cfg.n_ch; k++) {
        uint64_t have = p->cfg.ch[k].e->p.own_n;
        if (g->own_n[k] != GZ_CHE_NONE && (have == GZ_CHE_NONE || have < g->own_n[k])) behind |= (uint8_t)(1u << k);
    }
    /* the guard never goes back: later batches count on from it */
    if (g->seq > p->p.seq) {
        p->p.seq = g->seq;
        bumped = 1;
    }
    /* recomputed, not accumulated (rev2nd202 M-3): what this host's guard
     * does not show behind is lifted; what it shows behind stays */
    p->p.h22_stale = behind;
    if (bumped || behind != p->p.h22_behind) {
        p->p.h22_behind = behind;
        pay_save(p, out, 0, 0);
    }
    return GZ_PAY_OK;
}

int gz_pay_may_publish(const gz_pay_t *p, uint32_t ch)
{
    if (!p || ch >= p->cfg.n_ch || !p->cfg.ch[ch].e || !gz_che_may_close(p->cfg.ch[ch].e)) return 0;
    return !(p->cfg.role == GZ_CH_SIDE_HOST && (p->p.h22_stale & (1u << ch)));
}

int gz_pay_may_force(const gz_pay_t *p, uint32_t ch)
{
    /* H6: the host forces a member out with a commitment shown to be latest */
    return p && p->cfg.role == GZ_CH_SIDE_HOST && gz_pay_may_publish(p, ch);
}

uint32_t gz_pay_attention(const gz_pay_t *p)
{
    return p && p->cfg.role == GZ_CH_SIDE_HOST && p->p.h22_stale ? GZ_PAY_ATT_HOST_RESTORE_UNPROVEN : 0u;
}

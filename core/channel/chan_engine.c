/* The channel engine (spec/channel.md 7, 9, 10, 12; SL2-B4a1 to SL2-B6): see
 * gazpacho/channel_engine.h. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"

#include <string.h>

#define CHE_MAGIC 0x63686531u   /* "che1" */

static gz_ch_side_t me(const gz_che_t *e) { return e->cfg.role; }

static gz_ch_side_t them(const gz_che_t *e) { return e->cfg.role == GZ_CH_SIDE_HOST ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST; }

/* ---- the output list ---- */

static void out_reset(gz_che_out_t *out)
{
    gz_che_ladder_t *j1 = out->j1;   /* the caller's storage, kept (J-1) */
    const gz_ch_rung_sigs_t *cover = out->cover;   /* and CE-2's */
    memset(out, 0, sizeof *out);
    out->revoked_high = GZ_CHE_NONE;
    out->j1 = j1;
    out->cover = cover;
}

static void out_save(gz_che_out_t *out, uint32_t records)
{
    gz_che_act_t *a = &out->act[out->n++];
    a->kind = GZ_CHE_ACT_SAVE;
    a->records = records;
}

static gz_che_msg_t *out_send(gz_che_out_t *out, uint8_t type)
{
    gz_che_act_t *a = &out->act[out->n++];
    a->kind = GZ_CHE_ACT_SEND;
    a->msg.type = type;
    return &a->msg;
}

/* The saved state goes with the batch: what this call leaves. Rule 11
 * (SAVE_FIRST) off: the batch is written after the sends. */
static void out_done(gz_che_t *e, gz_che_out_t *out)
{
    out->snap = e->p;
    if (!GZ_CH_RULE(GZ_CH_RULE_SAVE_FIRST) && out->n > 1 && out->act[0].kind == GZ_CHE_ACT_SAVE) {
        gz_che_act_t save = out->act[0];
        uint32_t i;
        for (i = 1; i < out->n; i++) out->act[i - 1] = out->act[i];
        out->act[out->n - 1] = save;
    }
}

static void scratch_clear(gz_che_t *e)
{
    memset(&e->st, 0, sizeof e->st);
    memset(&e->commit, 0, sizeof e->commit);
    memset(e->htlc, 0, sizeof e->htlc);
}

/* ---- points by number ---- */

static gz_che_pt_t *pt_find(gz_che_pt_t *t, uint64_t n)
{
    size_t i;
    for (i = 0; i < 4; i++)
        if (t[i].used && t[i].n == n) return &t[i];
    return NULL;
}

/* Keep `n`'s entry, replacing the lowest number when full. */
static gz_che_pt_t *pt_put(gz_che_pt_t *t, uint64_t n)
{
    gz_che_pt_t *s = pt_find(t, n);
    size_t i;
    for (i = 0; i < 4 && !s; i++)
        if (!t[i].used) s = &t[i];
    if (!s) {
        s = &t[0];
        for (i = 1; i < 4; i++)
            if (t[i].n < s->n) s = &t[i];
    }
    memset(s, 0, sizeof *s);
    s->used = 1;
    s->n = n;
    return s;
}

/* The point of `side`'s commitment n. */
static int point_of(gz_che_t *e, gz_ch_side_t side, uint64_t n, uint8_t point[33])
{
    gz_che_pt_t *t;
    if (side == them(e)) {
        t = pt_find(e->p.their_pt, n);
        if (!t) return 0;
        memcpy(point, t->point, 33);
        return 1;
    }
    if (me(e) == GZ_CH_SIDE_MEMBER) return e->cfg.signer.point(e->cfg.signer.ctx, n, point) == 0;
    t = pt_find(e->p.my_pt, n);
    if (!t) return 0;
    memcpy(point, t->point, 33);
    return 1;
}

/* The host draws its random secret for n (CH-OP-3); journaled (local_secret)
 * in the batch before the message that carries its point. */
static int host_draw(gz_che_t *e, uint64_t n)
{
    gz_che_pt_t *t = pt_find(e->p.my_pt, n);
    if (t) return 1;
    t = pt_put(e->p.my_pt, n);
    if (e->cfg.signer.host_pcs(e->cfg.signer.ctx, t->secret, t->point) != 0) {
        memset(t, 0, sizeof *t);
        return 0;
    }
    return 1;
}

/* ---- the update log and BOLT 2's accounting (9.1) ---- */

/* Whether update `u` belongs in the next commitment of `side`: the
 * broadcaster's own updates once the other side has acknowledged them, the
 * other side's as soon as they are received (they precede the signature
 * that covers them). Seen from this side: in our next, theirs all and ours
 * acknowledged (o_ack); in theirs, ours all and theirs we acknowledged
 * (m_ack). */
static int refused(const gz_che_upd_t *u)
{
    /* rule 14 (REFUSE) off: a refused update counts as any other */
    return u->refused && GZ_CH_RULE(GZ_CH_RULE_REFUSE);
}

/* 7.4, qr197 H1: the member's commitment held_n that the host signed and
 * took back is valid for the member until it revokes held_n. */
static int held_live(const gz_che_t *e)
{
    return e->p.held_n != GZ_CHE_NONE && (e->p.other_revoked == GZ_CHE_NONE || e->p.other_revoked < e->p.held_n);
}

/* A refused payment in that commitment: in no new commitment, kept in the
 * log (not failed upstream) while the commitment is live. Rule 23 (HOLD)
 * off: removed at once. */
static int held(const gz_che_t *e, const gz_che_upd_t *u)
{
    return GZ_CH_RULE(GZ_CH_RULE_HOLD) && u->refused && u->held_var && held_live(e);
}

/* rev2nd197 H-1: a payment whose secret this side released is final. */
static int released(const gz_che_upd_t *a)
{
    return GZ_CH_RULE(GZ_CH_RULE_RELEASED) && a->released;
}

/* 7.4 (rule 38, REFUSE_OPEN): the member commitment the host took back can still be published, so the host offers
 * nothing new and signs on, with nothing new in it if need be, until the member has revoked that number. So every
 * version taken back while one is live is of the one number held_n: whatever the member can refuse was offered
 * before its first refusal arrived, at most GZ_CHE_MAX_EACH_WAY payments. */
static int closing_round(const gz_che_t *e)
{
    return GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN) && GZ_CH_RULE(GZ_CH_RULE_HOLD) && me(e) == GZ_CH_SIDE_HOST && held_live(e);
}

int gz_che_offer_waits(const gz_che_t *e) { return e && closing_round(e); }

static int incl(const gz_che_t *e, const gz_che_upd_t *u, gz_ch_side_t side)
{
    if (refused(u)) return 0;
    if (side == me(e)) return u->from != me(e) ? 1 : u->o_ack;
    return u->from == me(e) ? 1 : u->m_ack;
}

static gz_che_upd_t *find_add(gz_che_t *e, gz_ch_side_t from, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++)
        if (e->p.upd[i].kind == GZ_CHE_ADD && e->p.upd[i].from == from && e->p.upd[i].id == id) return &e->p.upd[i];
    return NULL;
}

static const gz_che_upd_t *find_removal(const gz_che_t *e, const gz_che_upd_t *add)
{
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if ((u->kind == GZ_CHE_FULFILL || u->kind == GZ_CHE_FAIL) && u->from != add->from && u->id == add->id) return u;
    }
    return NULL;
}

/* The state of `side`'s next commitment n from the log; 0 when it does not
 * hold (a balance below zero, too many payments, a point missing). */
static int build_state(gz_che_t *e, gz_ch_side_t side, uint64_t n, gz_ch_state_t *st)
{
    uint64_t plus = 0, minus = 0;
    uint32_t i, k, j;
    uint8_t pt[33];
    *st = e->cfg.base;
    st->n_htlcs = 0;
    memset(st->htlcs, 0, sizeof st->htlcs);
    st->commit_feerate = e->p.feerate;
    for (i = 0; i < e->p.n_upd; i++) {   /* update_fee: the latest one this commitment holds */
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_FEE && incl(e, u, side)) st->commit_feerate = u->amount;
    }
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i], *r;
        if (u->kind != GZ_CHE_ADD || !incl(e, u, side)) continue;
        r = find_removal(e, u);
        if (r && incl(e, r, side)) {   /* resolved: a fulfil moves the amount to the receiver, a fail back */
            if (r->kind == GZ_CHE_FAIL) continue;
            if (u->from == GZ_CH_SIDE_MEMBER) minus += u->amount;
            else plus += u->amount;
            continue;
        }
        if (u->from == GZ_CH_SIDE_MEMBER) minus += u->amount;
        if (st->n_htlcs == GZ_CH_MAX_HTLC) return 0;
        st->htlcs[st->n_htlcs].amount = u->amount;
        st->htlcs[st->n_htlcs].cltv_expiry = u->cltv;
        memcpy(st->htlcs[st->n_htlcs].payment_hash, u->hash, 32);
        st->htlcs[st->n_htlcs].offered_by_host = u->from == GZ_CH_SIDE_HOST;
        st->n_htlcs++;
    }
    /* a fixed order, the same on both sides: the host's offers first, by id */
    for (k = 1; k < st->n_htlcs; k++)
        for (j = k; j > 0; j--) {
            gz_ch_htlc_t *a = &st->htlcs[j - 1], *b = &st->htlcs[j], t;
            int swap = a->offered_by_host < b->offered_by_host ||
                       (a->offered_by_host == b->offered_by_host &&
                        (a->amount > b->amount || (a->amount == b->amount && memcmp(a->payment_hash, b->payment_hash, 32) > 0)));
            if (!swap) break;
            t = *a;
            *a = *b;
            *b = t;
        }
    if (e->p.member_base + plus < minus) return 0;
    st->member_balance = e->p.member_base + plus - minus;
    if (!point_of(e, side, n, pt)) return 0;
    memcpy(st->pcp_host, pt, 33);
    memcpy(st->pcp_member, pt, 33);
    return 1;
}

static int committed(const gz_che_upd_t *u) { return u->m_sig && u->m_ack && u->o_sig && u->o_ack; }

static uint32_t count_way(const gz_che_t *e, gz_ch_side_t from)
{
    uint32_t i, c = 0;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i], *r;
        /* every add not yet pruned: one whose removal is not committed
         * still has its output on both commitments (rev2nd197 L-2) */
        if (u->kind != GZ_CHE_ADD || u->from != from || refused(u)) continue;
        r = find_removal(e, u);
        if (r && committed(r)) continue;   /* RULE-CH:REFUSE_SLOT_FREE: on neither side's commitments; kept only by final() */
        c++;
    }
    return c;
}

/* The pending payments offered by `from`: not refused, not removed. */
static uint64_t pending_from(const gz_che_t *e, gz_ch_side_t from)
{
    uint64_t sum = 0;
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == from && !refused(u) && !find_removal(e, u)) sum += u->amount;
    }
    return sum;
}

static uint64_t channel_sat(const gz_che_t *e)
{
    return e->cfg.base.funding_amount - e->cfg.base.payout_reserve;
}

uint64_t gz_che_unprotected_max(const gz_che_t *e)
{
    uint64_t one = channel_sat(e) / 100;
    return one < 10000 ? one : 10000;
}

void gz_che_set_env(gz_che_t *e, const gz_che_env_t *env)
{
    if (e && env) {
        e->env = *env;
        e->env_set = 1;
    }
}

/* The payment fulfilled by update `u`, for the signer (signer-process.md P-5). */
static uint32_t put_paid(const gz_che_persist_t *p, const gz_che_upd_t *u, gz_ch_paid_t *out)
{
    uint32_t i;
    for (i = 0; i < p->n_upd; i++) {
        const gz_che_upd_t *a = &p->upd[i];
        if (a->kind != GZ_CHE_ADD || a->from == u->from || a->id != u->id) continue;
        memcpy(out->preimage, u->preimage, 32);
        out->amount = a->amount;
        out->cltv_expiry = a->cltv;
        return 1;
    }
    return 0;
}

/* The payments that go, fulfilled, with the next commitment of `side`. */
static uint32_t paid_next(const gz_che_t *e, gz_ch_side_t side, gz_ch_paid_t out[GZ_CHE_MAX_UPD])
{
    uint32_t i, k = 0;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_FULFILL && incl(e, u, side) && !(side == me(e) ? u->m_sig : u->o_sig))
            k += put_paid(&e->p, u, &out[k]);
    }
    return k;
}

uint32_t gz_che_paid_between(const gz_che_persist_t *p, int prev, gz_ch_paid_t out[GZ_CHE_MAX_UPD])
{
    uint32_t i, k = 0;
    for (i = 0; i < p->n_upd && i < GZ_CHE_MAX_UPD; i++) {
        const gz_che_upd_t *u = &p->upd[i];
        int theirs = u->o_sig && !(prev && u->o_sig_n == p->other_n);
        if (u->kind == GZ_CHE_FULFILL && !u->m_sig != !theirs) k += put_paid(p, u, &out[k]);
    }
    return k;
}

/* The member's balance with every update in the log applied, and its
 * pending incoming payments (L2, L5). */
static void tally(const gz_che_t *e, uint64_t *bal, uint64_t *pin)
{
    uint64_t plus = 0, minus = 0;
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i], *r;
        if (u->kind != GZ_CHE_ADD || refused(u)) continue;
        r = find_removal(e, u);
        if (u->from == GZ_CH_SIDE_MEMBER && !(r && r->kind == GZ_CHE_FAIL)) minus += u->amount;
        if (u->from == GZ_CH_SIDE_HOST && r && r->kind == GZ_CHE_FULFILL) plus += u->amount;
    }
    *bal = e->p.member_base + plus >= minus ? e->p.member_base + plus - minus : 0;
    *pin = pending_from(e, GZ_CH_SIDE_HOST);
}

/* L5's sum: the most any commitment still to be signed can hold for the
 * member, its balance and every pending payment of either side. Every payment
 * the host offered counts until its add leaves the log, as in L3: one failed
 * back is still on a commitment until the removal is committed on both. The
 * member's own payment counts (it comes back if it fails) until the host's
 * fulfil: the host's later updates never reach a commitment before it does. */
static uint64_t l5_total(const gz_che_t *e)
{
    uint64_t in = e->p.member_base, paid = 0;
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i], *r;
        if (u->kind != GZ_CHE_ADD || refused(u)) continue;
        if (u->from == GZ_CH_SIDE_HOST) in += u->amount;
        else if ((r = find_removal(e, u)) != NULL && r->kind == GZ_CHE_FULFILL) paid += u->amount;
    }
    return in >= paid ? in - paid : 0;
}

uint64_t gz_che_balance_cap(const gz_che_t *e)
{
    uint64_t cap = e->cfg.balance_cap ? e->cfg.balance_cap : gz_che_unprotected_max(e), sat = channel_sat(e);
    return cap < sat ? cap : sat;   /* CH-14, which both signers hold */
}

/* The most the member may hold under the reserve it imposes on the host (7.2; terms.md 4.2a), nothing under one of
 * the whole channel or more. */
static uint64_t reserve_room(const gz_che_t *e)
{
    uint64_t sat = channel_sat(e);
    return e->cfg.host_reserve < sat ? sat - e->cfg.host_reserve : 0;
}

int gz_che_offer_fits(const gz_che_t *e, uint64_t amount)
{
    uint64_t cap, held;
    if (!e || amount > GZ_CH_MAX_AMOUNT) return 0;
    cap = gz_che_balance_cap(e);
    if (cap > reserve_room(e)) cap = reserve_room(e);   /* RULE-CH:L2A_HOST_OFFER */
    held = l5_total(e);
    return held <= cap && amount <= cap - held;
}

/* CN-18 (14; safety-rule.md 12): the member's channel frozen as at
 * exit_started (13.2), and no payment offered or taken over it. */
static void freeze(gz_che_t *e)
{
    if (!GZ_CH_RULE(GZ_CH_RULE_GATE_FAILED)) return;   /* RULE-CH:CN18_FREEZE */
    e->frozen = 1;
    e->cfg.gate_passed = 0;
}

static int frozen(const gz_che_t *e) { return GZ_CH_RULE(GZ_CH_RULE_GATE_FAILED) && e->frozen; }

int gz_che_frozen(const gz_che_t *e) { return e && frozen(e); }

/* The zero-balance gate (14, CN-17) for a credit of `amount` to the member:
 * the open's answer, then the gate asked for this change, with what the
 * member holds (its balance and the payments pinned to it) before and
 * after. No callback, no credit (fail closed). 1 credit, 0 refuse; -1 the
 * member holds a balance and the factory fails the gate (CN-18): frozen,
 * never refused or failed back, so nothing it is owed is lowered. */
static int gate_credit(gz_che_t *e, uint64_t amount)
{
    uint64_t bal, pin, held;
    int a;
    if (!e->cfg.gate_passed || !e->cfg.gate) return 0;
    tally(e, &bal, &pin);
    held = bal + pin;
    if (held > GZ_CH_MAX_AMOUNT || amount > GZ_CH_MAX_AMOUNT) return 0;
    a = e->cfg.gate(e->cfg.gate_ctx, held, held + amount);
    if (a == GZ_CHE_GATE_FAILED && me(e) == GZ_CH_SIDE_MEMBER && held > 0) {   /* RULE-CH:CN18_GATE_ANSWER */
        freeze(e);
        if (frozen(e)) return -1;
    }
    return a == 1;
}

/* L7: whether an incoming payment's claim, needing the member's own
 * HTLC-success, is counted "not protected on chain" now. */
static int l7_counts(const gz_che_t *e)
{
    return (e->cfg.coinless && e->env.fee_high) || !e->env.pkg_ok;
}

static int on_state(const gz_ch_state_t *st, const uint8_t hash[32])
{
    uint32_t k;
    for (k = 0; k < st->n_htlcs && k < GZ_CH_MAX_HTLC; k++)
        if (st->htlcs[k].offered_by_host && memcmp(st->htlcs[k].payment_hash, hash, 32) == 0) return 1;
    return 0;
}

/* rev2nd203 M-5: a payment the member released (its fulfil sent) that is
 * still on a commitment the host can publish. The direct claim on the
 * host's commitment is not built yet (SL2-D3b's blank), so there it is
 * unprotected whatever coins the member holds; on the member's own latest
 * commitment it is P-1's released-but-unremoved value, unprotected under
 * L7 (exit.md 5.1, CH-25 (iv) (c)). */
static int released_exposed(const gz_che_t *e, const gz_che_upd_t *u)
{
    const gz_che_persist_t *p = &e->p;
    if (me(e) != GZ_CH_SIDE_MEMBER || u->from != GZ_CH_SIDE_HOST) return 0;
    if (p->other_n != GZ_CHE_NONE) {
        if (on_state(&p->other_state, u->hash)) return 1;
        if (p->other_n >= 1 && (p->other_revoked == GZ_CHE_NONE || p->other_revoked < p->other_n - 1) &&
            on_state(&p->prev_state, u->hash))
            return 1;
    }
    return p->own_n != GZ_CHE_NONE && l7_counts(e) && on_state(&p->own_state, u->hash);
}

/* L6: the one budget (CH-25 (iv)): pending payments below htlc_min, both
 * ways, L7's incoming payments, and released payments still exposed. Under
 * the Slice 2 profile htlc_safe = htlc_min, so no untrimmed payment is
 * unprotected by size. */
/* L6 (a) to (c): whether a pending (not yet removed) payment counts now. */
static int pending_counts(const gz_che_t *e, const gz_che_upd_t *u)
{
    return u->amount < gz_ch_htlc_min(e->cfg.base.penalty_rate) || (u->from == GZ_CH_SIDE_HOST && l7_counts(e));
}

static uint64_t unprotected(const gz_che_t *e)
{
    uint64_t sum = 0;
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i], *r;
        if (u->kind != GZ_CHE_ADD || refused(u)) continue;
        if ((r = find_removal(e, u)) != NULL) {
            if (r->kind == GZ_CHE_FULFILL && released_exposed(e, u)) sum += u->amount;
            continue;
        }
        if (pending_counts(e, u)) sum += u->amount;
    }
    return sum;
}

/* L8a (I-2, fix round 1): the acceptance floor, (n + 1)·A + (B − 1) +
 * M_host + A, the host's own forced-exit line toward the member plus the
 * release margin A (payment.md section 0); min_expiry_delta when none is set. */
static uint32_t accept_delta(const gz_che_t *e)
{
    return e->cfg.accept_delta ? e->cfg.accept_delta : e->cfg.min_expiry_delta;
}

/* The release check's budget (critic round of #354, LT-01 (e)): the total
 * as it stands once payment `a` is released, `a` itself included. Pending,
 * `a` is in unprotected() only when L6 counts it now; released, it is
 * counted while it stays exposed (released_exposed: on a host commitment,
 * whose direct claim, CE-4's ladder, is not wired yet). Counted once. */
static uint64_t unprotected_at_release(const gz_che_t *e, const gz_che_upd_t *a)
{
    uint64_t sum = unprotected(e);
    if (!pending_counts(e, a) && released_exposed(e, a)) sum += a->amount;
    return sum;
}

/* L8 (L8a since I-2): an incoming payment's expiry at least the acceptance
 * floor, the tip before host_stop_credit. Below the own route's window
 * (min_expiry_delta, L8b) it is still taken: L8b gates only the member's own
 * route (gz_chcl_released's go_on_chain_by), never the payment. Budget
 * counting is L7's, unchanged (D-claim2-3). */
static int expiry_ok(const gz_che_t *e, const gz_che_upd_t *u)
{
    if (!GZ_CH_RULE(GZ_CH_RULE_EXPIRY)) return 1;
    return e->env.tip < e->cfg.host_stop_credit && (uint64_t)u->cltv >= (uint64_t)e->env.tip + accept_delta(e);
}

/* Drop the updates the member refused once a commitment without them is
 * complete (7.4); the host's held ones once their commitment is revoked. */
static void drop_refused(gz_che_t *e)
{
    uint32_t i = 0;
    while (i < e->p.n_upd) {
        if (!refused(&e->p.upd[i]) || held(e, &e->p.upd[i])) {
            i++;
            continue;
        }
        memmove(&e->p.upd[i], &e->p.upd[i + 1], (e->p.n_upd - i - 1) * sizeof e->p.upd[0]);
        e->p.n_upd--;
        memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
    }
}

static int any_refused(const gz_che_t *e)
{
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++)
        if (refused(&e->p.upd[i])) return 1;
    return 0;
}

/* Irrevocable for what this side does on the strength of it: forwards a payment, gives its secret, forgets it. An
 * update first signed in the member's commitment held_n may be missing from a version of held_n the host took back,
 * which the member can publish until it revokes held_n (7.4): so not before then. The member's own check of it
 * (BOLT 2's) does not wait, and neither do the commitments (incl) or its fulfil or fail (recv_fulfill, recv_fail). */
static int final(const gz_che_t *e, const gz_che_upd_t *u)
{
    return committed(u) && !(closing_round(e) && u->o_sig_n >= e->p.held_n);   /* RULE-CH:REFUSE_FINAL */
}

int gz_che_irrevocable(const gz_che_t *e, gz_ch_side_t from, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == from && u->id == id) return final(e, u);
    }
    return 0;
}

/* Drop every payment whose removal is irrevocably committed, its effect
 * folded into the member's base balance. */
static void prune(gz_che_t *e)
{
    uint32_t i = 0, j;
    while (i < e->p.n_upd) {
        gz_che_upd_t *u = &e->p.upd[i];
        const gz_che_upd_t *r;
        if (u->kind == GZ_CHE_FEE && final(e, u)) {   /* the rate in force from now on */
            e->p.feerate = u->amount;
            memmove(&e->p.upd[i], &e->p.upd[i + 1], (e->p.n_upd - i - 1) * sizeof e->p.upd[0]);
            e->p.n_upd--;
            memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
            continue;
        }
        if (u->kind != GZ_CHE_ADD || (r = find_removal(e, u)) == NULL || !final(e, r)) {
            i++;
            continue;
        }
        if (r->kind == GZ_CHE_FULFILL) {
            if (u->from == GZ_CH_SIDE_HOST) e->p.member_base += u->amount;   /* fulfilled to the member */
            else e->p.member_base -= u->amount;                            /* fulfilled to the host */
        }
        for (j = 0; j < e->p.n_upd;) {   /* the removal, then the add */
            const gz_che_upd_t *x = &e->p.upd[j];
            if ((x->kind == GZ_CHE_FULFILL || x->kind == GZ_CHE_FAIL) && x->from != u->from && x->id == u->id) {
                memmove(&e->p.upd[j], &e->p.upd[j + 1], (e->p.n_upd - j - 1) * sizeof e->p.upd[0]);
                e->p.n_upd--;
                if (j < i) i--;
            } else {
                j++;
            }
        }
        memmove(&e->p.upd[i], &e->p.upd[i + 1], (e->p.n_upd - i - 1) * sizeof e->p.upd[0]);
        e->p.n_upd--;
        memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
    }
}

void gz_che_record(const gz_che_t *e, gz_che_record_t *rec)
{
    if (!rec) return;
    memset(rec, 0, sizeof *rec);
    if (!e) return;
    rec->chan_index = e->cfg.chan_index;
    rec->epoch = e->cfg.epoch;
    memcpy(rec->host_delayed, e->cfg.base.host.delayed, 33);
    memcpy(rec->host_payment, e->cfg.base.host.payment, 33);
    rec->to_self_delay = e->cfg.base.W;
    memcpy(rec->funding_txid, e->cfg.base.funding_txid, 32);
    rec->funding_vout = e->cfg.base.funding_vout;
    memcpy(rec->payout_script, e->cfg.payout_script, sizeof rec->payout_script);
    rec->payout_len = e->cfg.payout_len;
    rec->use_revocation_leaf = 1;
    rec->revoked_high = e->p.other_revoked;
}

int gz_che_record_complete(const uint64_t *entries, size_t count, uint64_t guard_high)
{
    size_t i;
    if (count > 0 && !entries) return 0;
    if (guard_high != GZ_CHE_NONE && count != guard_high + 1) return 0;
    for (i = 0; i < count; i++)
        if (entries[i] != (uint64_t)i) return 0;
    return 1;
}

int gz_che_htlc(const gz_che_t *e, gz_ch_side_t from, uint64_t id, gz_che_htlc_t *info)
{
    gz_che_upd_t *a;
    const gz_che_upd_t *r;
    if (!info) return 0;
    memset(info, 0, sizeof *info);
    if (!e) return 0;
    a = find_add((gz_che_t *)e, from, id);
    if (!a) return 0;
    info->present = 1;
    info->other_signed = a->o_sig;
    info->own_signed = a->m_sig;
    info->irrevocable = (uint8_t)final(e, a);
    r = find_removal(e, a);
    info->removal = r ? r->kind : 0;
    info->refused = a->refused;
    info->held = (uint8_t)held(e, a);
    info->fail_back = a->fail_back;
    info->amount = a->amount;
    info->cltv = a->cltv;
    memcpy(info->hash, a->hash, 32);
    return 1;
}

int gz_che_must_fail_back(const gz_che_t *e, uint64_t id)
{
    uint32_t i;
    if (!e) return 0;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == GZ_CH_SIDE_HOST && u->id == id) return u->fail_back && !released(u);
    }
    return 0;
}

int gz_che_held(const gz_che_t *e, uint64_t id)
{
    uint32_t i;
    if (!e) return 0;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == GZ_CH_SIDE_HOST && u->id == id) return held(e, u);
    }
    return 0;
}

int gz_che_released(const gz_che_t *e, uint64_t id)
{
    uint32_t i;
    if (!e) return 0;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == (uint8_t)them(e) && u->id == id) return released(u);
    }
    return 0;
}

int gz_che_pending(const gz_che_t *e)
{
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++)
        if (incl(e, &e->p.upd[i], them(e)) && !e->p.upd[i].o_sig) return 1;
    return closing_round(e);   /* RULE-CH:REFUSE_CLOSING_ROUND */
}

uint64_t gz_che_member_balance(const gz_che_t *e) { return e->p.own_state.member_balance; }

uint32_t gz_che_pending_way(const gz_che_t *e, gz_ch_side_t from) { return count_way(e, from); }

/* ---- the engine ---- */

static gz_che_err_t fail(gz_che_t *e, gz_che_out_t *out)
{
    e->p.failed = 1;
    scratch_clear(e);
    out_reset(out);
    out_done(e, out);
    return GZ_CHE_E_FAILED;
}

gz_che_err_t gz_che_init(gz_che_t *e, const gz_che_config_t *cfg)
{
    if (!e || !cfg || !cfg->ctx || (cfg->role != GZ_CH_SIDE_HOST && cfg->role != GZ_CH_SIDE_MEMBER) ||
        !cfg->signer.vnonce || !cfg->signer.sign_other || !cfg->signer.complete || !cfg->signer.check_secret ||
        (cfg->role == GZ_CH_SIDE_MEMBER && (!cfg->signer.point || !cfg->signer.member_secret || !cfg->signer.penalties)) ||
        (cfg->role == GZ_CH_SIDE_HOST && (!cfg->signer.host_pcs || !cfg->signer.rollback)) || cfg->tree_rate == 0 ||
        cfg->base.commit_feerate < cfg->tree_rate)
        return GZ_CHE_E_ARG;
    /* CN-1b (solo-3): the factory's leaf form, its member commitment's nSequence; no other form */
    if (gz_ch_seq_member(cfg->base.leaf_form) == 0) return GZ_CHE_E_ARG;
    /* CE-1: D, the host's HTLC-timeout's nSequence for a payment to the member; no other value */
    if (gz_ch_claim_delay(cfg->base.claim_delay) == 0) return GZ_CHE_E_ARG;
    /* rev447a N-2: a factory's channel names its D, the one of its signed terms (terms.md 9). 0, "the default", is
     * taken only where the zero-balance gate has not passed: a channel over no factory, which is credited nothing
     * and so carries no payment to the member. No constant of this build stands in for a factory's D. */
    if (cfg->gate_passed && cfg->base.claim_delay == 0) return GZ_CHE_E_ARG;
    /* CN-15: the member refuses above its own ceiling; none fails open
     * (rev2nd197 L-3) */
    if (cfg->role == GZ_CH_SIDE_MEMBER && GZ_CH_RULE(GZ_CH_RULE_FEE_BOUNDS) && cfg->fee_ceiling == 0)
        return GZ_CHE_E_ARG;
    /* L8's settings: zero would let every payment pass (qr197 M1) */
    if (cfg->role == GZ_CH_SIDE_MEMBER && GZ_CH_RULE(GZ_CH_RULE_EXPIRY) &&
        (cfg->min_expiry_delta == 0 || cfg->host_stop_credit == 0 || cfg->accept_delta > cfg->min_expiry_delta))
        return GZ_CHE_E_ARG;
    memset(e, 0, sizeof *e);
    e->cfg = *cfg;
    /* CE-1 (#354, rev354d-b M1): every state holds the D it is signed under, never 0 ("the default"): the
     * configuration's 0 is resolved once, here, so a later change of GZ_CH_CLAIM_DELAY_DEFAULT re-times no
     * saved state. The empty states carry it too, so every state this engine saves holds a D. */
    e->cfg.base.claim_delay = (uint16_t)gz_ch_claim_delay(cfg->base.claim_delay);
    e->p.own_state.claim_delay = e->p.other_state.claim_delay = e->cfg.base.claim_delay;
    e->p.prev_state.claim_delay = e->p.held_state.claim_delay = e->cfg.base.claim_delay;
    /* nothing known until the wallet sets the environment (qr197 M1): no
     * tip, the package check not passed, no copy */
    e->env.copy_through = GZ_CHE_NONE;
    e->p.held_n = GZ_CHE_NONE;
    e->p.magic = CHE_MAGIC;
    e->p.role = (uint8_t)cfg->role;
    e->p.own_n = e->p.other_n = e->p.other_revoked = GZ_CHE_NONE;
    e->p.feerate = cfg->base.commit_feerate;
    /* CN-18: the gate failed at the open or start with a balance held */
    if (cfg->gate_failed && cfg->role == GZ_CH_SIDE_MEMBER) freeze(e);   /* RULE-CH:CN18_START */
    return GZ_CHE_OK;
}

/* A saved state's claim_delay this build acts on: legacy (a state built before CE-1, carried forward) or a D.
 * Never 0: no state of the CE-1 layout is saved without its D (gz_che_init), and reading 0 as "the default"
 * would re-time the state whenever the default changes (rev354d-b M1). */
static int saved_d_ok(uint16_t d)
{
    return d == GZ_CH_CLAIM_DELAY_LEGACY || (d != 0 && gz_ch_claim_delay(d) != 0);
}

gz_che_err_t gz_che_restore(gz_che_t *e, const gz_che_config_t *cfg, const gz_che_persist_t *saved)
{
    gz_che_err_t r;
    if (!saved || saved->magic != CHE_MAGIC || saved->role != (uint8_t)(cfg ? cfg->role : 0)) return GZ_CHE_E_ARG;
    r = gz_che_init(e, cfg);
    if (r != GZ_CHE_OK) return r;
    e->p = *saved;
    /* CN-1b (solo-3): the leaf form is the factory's, from the configuration the node derived from its saved
     * record 54, never the saved bytes: a state saved before solo-3 holds there whatever its padding held */
    e->p.own_state.leaf_form = cfg->base.leaf_form;
    e->p.other_state.leaf_form = cfg->base.leaf_form;
    e->p.prev_state.leaf_form = cfg->base.leaf_form;
    e->p.held_state.leaf_form = cfg->base.leaf_form;
    /* the later versions of held_n: of a number, and never in the layout before CE-1, which had nowhere to keep one */
    if (e->p.n_held_more > GZ_CHE_MAX_HELD_MORE || (e->p.n_held_more && (cfg->saved_pre_ce1 || e->p.held_n == GZ_CHE_NONE)))
        return GZ_CHE_E_ARG;
    /* CE-1 (#354, rev354d-a H1, M3): D is what each state was signed under, never the configuration's. A
     * state saved before CE-1 had no D: its host HTLC-timeouts carry nSequence 1, and its bytes here were
     * padding. A state saved since keeps its own D; a value no transaction has, or 0, stops the restore. */
    if (cfg->saved_pre_ce1) {
        e->p.own_state.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
        e->p.other_state.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
        e->p.prev_state.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
        e->p.held_state.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
    } else if (!saved_d_ok(e->p.own_state.claim_delay) || !saved_d_ok(e->p.other_state.claim_delay) ||
               !saved_d_ok(e->p.prev_state.claim_delay) || !saved_d_ok(e->p.held_state.claim_delay)) {
        return GZ_CHE_E_ARG;
    }
    return GZ_CHE_OK;
}

/* The opening (messages.md 14.2; docs/notes/d2-open.md 5, SL2-B9 B9-5): the
 * host's open_channel (O1) carries its points 0 and 1 (it draws and journals
 * its secrets first) and its verification nonce for commitment 0. The member
 * takes no initiative: its accept_channel (O2) answers O1 (recv_open), so its
 * start sends nothing. */
gz_che_err_t gz_che_start(gz_che_t *e, gz_che_out_t *out)
{
    gz_che_msg_t *m;
    uint8_t vn[66];
    if (!e || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (frozen(e)) return GZ_CHE_E_FROZEN;   /* CN-18, 13.2 */
    if (e->p.failed || (e->p.open_flags & 1)) return GZ_CHE_E_STATE;
    if (me(e) == GZ_CH_SIDE_MEMBER) {   /* O2 answers O1 */
        out_done(e, out);
        return GZ_CHE_OK;
    }
    if (!host_draw(e, 0) || !host_draw(e, 1)) return GZ_CHE_E_SIGNER;
    out_save(out, GZ_CHE_REC_LOCAL);
    if (e->cfg.signer.vnonce(e->cfg.signer.ctx, 0, vn) != 0) return GZ_CHE_E_SIGNER;
    m = out_send(out, GZ_CHE_MSG_OPEN);
    if (!point_of(e, me(e), 0, m->point) || !point_of(e, me(e), 1, m->point1)) return GZ_CHE_E_SIGNER;
    memcpy(m->vnonce, vn, 66);
    e->p.open_flags |= 1;
    out_done(e, out);
    return GZ_CHE_OK;
}

/* This side refuses the opening (channel.md 8.3; messages.md 7.9 reason
 * 131): the channel fails (13.3), nothing more is signed or sent. */
gz_che_err_t gz_che_abort(gz_che_t *e, gz_che_out_t *out)
{
    if (!e || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (e->p.own_n != GZ_CHE_NONE) return GZ_CHE_E_STATE;   /* only an opening */
    return fail(e, out);
}

/* Sign the other side's next commitment (CN-10, CN-12, CN-13): S1, then the
 * message. Appends to `out`; the caller has placed nothing after it. */
static gz_che_err_t sign_theirs(gz_che_t *e, gz_che_out_t *out, uint32_t *records)
{
    gz_che_signed_t s;
    gz_che_msg_t *m;
    uint64_t n = e->p.other_n == GZ_CHE_NONE ? 0 : e->p.other_n + 1;
    uint32_t i, n_paid;
    int r;
    gz_ch_paid_t paid[GZ_CHE_MAX_UPD];
    if (!e->p.have_vnonce) return GZ_CHE_E_STATE;
    if (!build_state(e, them(e), n, &e->st)) return GZ_CHE_E_REFUSED;
    if (gz_ch_check_floor(e->cfg.ctx, &e->st) != GZ_CH_OK) return GZ_CHE_E_REFUSED;
    /* CN-15a: the commitment this side co-signs pays at least R, with its anchor */
    if (gz_ch_build_commitment(e->cfg.ctx, &e->st, them(e), &e->commit) != GZ_CH_OK ||
        gz_ch_check_rate(&e->commit, e->cfg.tree_rate) != GZ_CH_OK)
        return GZ_CHE_E_REFUSED;
    n_paid = paid_next(e, them(e), paid);
    r = e->cfg.signer.sign_other(e->cfg.signer.ctx, &e->st, n, paid, n_paid, e->p.their_vnonce, &s);
    if (r != 0) return r == GZ_CHE_SIGNER_LIMIT ? GZ_CHE_E_LIMIT : GZ_CHE_E_SIGNER;
    for (i = 0; i < e->p.n_upd; i++) {
        gz_che_upd_t *u = &e->p.upd[i];
        if (!incl(e, u, them(e)) || u->o_sig) continue;
        u->o_sig = 1;
        u->o_sig_n = n;
    }
    e->p.prev_state = e->p.other_state;
    memcpy(e->p.prev_txid, e->p.other_txid, 32);
    e->p.prev_n_htlc = e->p.other_n_htlc;
    memcpy(e->p.prev_htlc_txid, e->p.other_htlc_txid, sizeof e->p.prev_htlc_txid);
    e->p.other_state = e->st;
    memcpy(e->p.other_txid, s.txid, 32);
    e->p.other_n_htlc = s.n_htlc;
    memcpy(e->p.other_htlc_txid, s.htlc_txid, sizeof s.htlc_txid);
    e->p.other_n = n;
    e->p.have_vnonce = 0;
    if (n > 0) e->p.waiting_revoke = 1;
    *records |= GZ_CHE_REC_S1;
    e->p.commit_seq = ++e->p.seq;
    m = out_send(out, GZ_CHE_MSG_COMMIT);
    memcpy(m->psig, s.psig, GZ_CHE_PSIG_LEN);
    m->n_htlc = s.n_htlc;
    memcpy(m->htlc_sig, s.htlc_sig, sizeof s.htlc_sig);
    return GZ_CHE_OK;
}

gz_che_err_t gz_che_commit(gz_che_t *e, gz_che_out_t *out)
{
    uint32_t records = 0;
    gz_che_err_t r;
    if (!e || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (frozen(e)) return GZ_CHE_E_FROZEN;   /* CN-18, 13.2 */
    if (e->p.failed || e->p.stopped || e->p.reest || e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE ||
        e->p.waiting_revoke || !gz_che_pending(e))
        return GZ_CHE_E_STATE;
    out_save(out, 0);
    r = sign_theirs(e, out, &records);
    scratch_clear(e);
    if (r != GZ_CHE_OK) {
        out_reset(out);
        return r;
    }
    out->act[0].records = records;
    out_done(e, out);
    return GZ_CHE_OK;
}

/* The highest rate in force or pending: no commitment still to come has a higher one (7.1). */
static uint64_t highest_rate(const gz_che_t *e)
{
    uint64_t rate = e->p.feerate;   /* RULE-CH:AHEAD_IN_FORCE */
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_FEE && u->amount > rate) rate = u->amount;   /* RULE-CH:AHEAD_RATE */
    }
    return rate;
}

/* 7.1 (rule 39, FLOOR_AHEAD): the host's floor on every commitment still to come, before this side offers a payment
 * or raises the rate. The checks at the offer (gz_che_add, floor_holds) ask about the two next commitments as they
 * stand; but an update not yet acknowledged is in one side's commitments and not in the other's, and updates cross, so
 * a later commitment holds them together: a fee change with a payment of the member's it was never checked against.
 * Neither side then signs it, and an honest channel fails. So the worst of every commitment that the log allows: the
 * highest rate in force or pending, every payment in the log and none removed, and, at the host, one more payment with
 * an output for each of the member's slots that holds none with an output now, as many as its side can pay for. A slot
 * that holds a payment without an output counts as free: the host's own fulfil or fail empties it, unchecked, and the
 * member may fill it with one that has an output before the host sees it. The host's side is the least it can be: the
 * channel less the member's balance and every payment of the host's in the log. The member's output is there, and
 * raised to 330 sat at the host's cost (4.5): always at the host; at the member (rule 40), which knows what it has
 * sent, only when that could take its balance below 330 sat. */
static int floor_ahead(gz_che_t *e)
{
    gz_ch_state_t *st = &e->st;
    uint64_t most = e->p.member_base, own = 0, sum = 0, hmin = gz_ch_htlc_min(e->cfg.base.penalty_rate), k = 0, keep;
    uint32_t i, used = 0;
    int ok;
    if (!GZ_CH_RULE(GZ_CH_RULE_FLOOR_AHEAD)) return 1;
    if (me(e) == GZ_CH_SIDE_MEMBER && !GZ_CH_RULE(GZ_CH_RULE_FLOOR_AHEAD_MEMBER)) return 1;
    *st = e->cfg.base;
    st->n_htlcs = 0;
    memset(st->htlcs, 0, sizeof st->htlcs);
    st->commit_feerate = highest_rate(e);
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind != GZ_CHE_ADD) continue;
        if (refused(u)) continue;   /* RULE-CH:AHEAD_REFUSED: on no commitment still to come (7.4) */
        if (st->n_htlcs == GZ_CH_MAX_HTLC) return 0;
        if (u->from == GZ_CH_SIDE_HOST) most += u->amount;   /* RULE-CH:AHEAD_HOST_SIDE */
        else own += u->amount;
        if (u->from == GZ_CH_SIDE_MEMBER && u->amount >= hmin) used++;   /* RULE-CH:AHEAD_SLOT_USED */
        st->htlcs[st->n_htlcs].amount = u->amount;
        st->htlcs[st->n_htlcs].cltv_expiry = u->cltv;
        memcpy(st->htlcs[st->n_htlcs].payment_hash, u->hash, 32);
        st->htlcs[st->n_htlcs].offered_by_host = u->from == GZ_CH_SIDE_HOST;
        st->n_htlcs++;
        sum += u->amount;
    }
    if (most > e->cfg.base.funding_amount) return 0;
    /* 7.2 (D-fix450m-3): above the factory's own rate, the fee is not paid from the reserve the member required. The
     * host's own output, after every fee, keeps the larger of the two; at the factory's rate L2a's line alone stands.
     * Of a record 34 above half the channel, the most a join may declare, only that half counts here: else a member
     * could hold the host's rate at R for the channel's life (D-rev450d-1) */
    keep = e->cfg.host_reserve;
    if (keep > channel_sat(e) / 2) keep = channel_sat(e) / 2;   /* RULE-CH:AHEAD_RESERVE_CAP */
    if (me(e) == GZ_CH_SIDE_HOST && st->commit_feerate > e->cfg.tree_rate && keep > st->payout_reserve)
        st->payout_reserve = keep;   /* RULE-CH:AHEAD_RESERVE */
    if (me(e) == GZ_CH_SIDE_HOST && hmin) {   /* RULE-CH:AHEAD_FREE_SLOTS */
        k = used < GZ_CHE_MAX_EACH_WAY ? GZ_CHE_MAX_EACH_WAY - used : 0;
        if (k > most / hmin) k = most / hmin;
    }
    for (; k > 0; k--) {
        if (st->n_htlcs == GZ_CH_MAX_HTLC) return 0;
        st->htlcs[st->n_htlcs].amount = hmin;   /* the least with an output of its own (4.6) */
        st->htlcs[st->n_htlcs].cltv_expiry = 1;
        st->htlcs[st->n_htlcs].payment_hash[0] = (uint8_t)k;
        st->n_htlcs++;
        sum += hmin;
    }
    /* the member's output there and raised (the fee of an output and the top-up), whenever it can hold anything */
    st->member_balance = most ? 1 : 0;   /* RULE-CH:AHEAD_TOPUP */
    if (me(e) == GZ_CH_SIDE_MEMBER && e->p.member_base >= own + GZ_CH_DUST) st->member_balance = GZ_CH_DUST;   /* RULE-CH:AHEAD_OWN_LEAST */
    st->funding_amount = e->cfg.base.funding_amount - most + st->member_balance + sum;
    ok = point_of(e, me(e), e->p.own_n, st->pcp_host);
    memcpy(st->pcp_member, st->pcp_host, 33);
    ok = ok && gz_ch_check_floor(e->cfg.ctx, st) == GZ_CH_OK;
    scratch_clear(e);
    return ok;
}

gz_che_err_t gz_che_add(gz_che_t *e, uint64_t amount, const uint8_t hash[32], uint32_t cltv, gz_che_out_t *out)
{
    gz_che_upd_t *u;
    gz_che_msg_t *m;
    if (!e || !hash || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (frozen(e)) return GZ_CHE_E_FROZEN;   /* CN-18, 13.2 */
    if (e->p.failed || e->p.stopped || e->p.reest || e->p.own_n == GZ_CHE_NONE) return GZ_CHE_E_STATE;
    if (amount == 0 || amount > GZ_CH_MAX_AMOUNT || cltv == 0 || cltv >= 500000000u) return GZ_CHE_E_ARG;
    if (closing_round(e)) return GZ_CHE_E_WAIT;   /* RULE-CH:REFUSE_NO_NEW_OFFER */
    /* the zero-balance gate: the host offers a member nothing before it */
    if (me(e) == GZ_CH_SIDE_HOST && !gate_credit(e, amount)) return GZ_CHE_E_REFUSED;
    /* L5 at the host: it never offers what the member would refuse, or its signer (7.3, 7.4) */
    if (me(e) == GZ_CH_SIDE_HOST && !gz_che_offer_fits(e, amount)) return GZ_CHE_E_REFUSED;   /* RULE-CH:L5_HOST_OFFER */
    if (count_way(e, me(e)) >= GZ_CHE_MAX_EACH_WAY) return GZ_CHE_E_REFUSED;
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
    u = &e->p.upd[e->p.n_upd];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_ADD;
    u->from = (uint8_t)me(e);
    u->id = e->p.next_id;
    u->amount = amount;
    u->cltv = cltv;
    memcpy(u->hash, hash, 32);
    e->p.n_upd++;
    /* L6: the member sends no update_add_htlc that would exceed the budget */
    if (me(e) == GZ_CH_SIDE_MEMBER && GZ_CH_RULE(GZ_CH_RULE_BUDGET) && unprotected(e) > gz_che_unprotected_max(e)) {
        e->p.n_upd--;
        memset(u, 0, sizeof *u);
        return GZ_CHE_E_REFUSED;
    }
    /* what the other side's next commitment would be must hold: the
     * offerer's balance and the host's floor (7.1); its point does not
     * matter here, the latest one stands in */
    if (!build_state(e, them(e), e->p.other_n, &e->st) || gz_ch_check_floor(e->cfg.ctx, &e->st) != GZ_CH_OK) {
        e->p.n_upd--;
        memset(u, 0, sizeof *u);
        scratch_clear(e);
        return GZ_CHE_E_REFUSED;
    }
    scratch_clear(e);
    if (!floor_ahead(e)) {   /* 7.1: nor on a commitment still to come (rule 39) */
        e->p.n_upd--;
        memset(u, 0, sizeof *u);
        return GZ_CHE_E_REFUSED;
    }
    e->p.next_id++;
    m = out_send(out, GZ_CHE_MSG_ADD);
    m->id = u->id;
    m->amount = amount;
    m->cltv = cltv;
    memcpy(m->hash, hash, 32);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* O1 at the member (messages.md 14.2): the host's points and verification
 * nonce for its commitment 0; the answer, accept_channel (O2), carries the
 * member's points 0 and 1 and its verification nonce for its own commitment
 * 0. A host takes no open_channel; a second one fails the opening. */
static gz_che_err_t recv_open(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    gz_che_msg_t *a;
    uint8_t vn[66];
    if (me(e) != GZ_CH_SIDE_MEMBER || (e->p.open_flags & 2)) return fail(e, out);   /* RULE:CH_OPEN_ORDER */
    memcpy(pt_put(e->p.their_pt, 0)->point, m->point, 33);
    memcpy(pt_put(e->p.their_pt, 1)->point, m->point1, 33);
    memcpy(e->p.their_vnonce, m->vnonce, 66);
    e->p.have_vnonce = 1;
    e->p.open_flags |= 3;
    if (e->cfg.signer.vnonce(e->cfg.signer.ctx, 0, vn) != 0) return fail(e, out);
    a = out_send(out, GZ_CHE_MSG_ACCEPT);
    if (!point_of(e, me(e), 0, a->point) || !point_of(e, me(e), 1, a->point1)) return fail(e, out);
    memcpy(a->vnonce, vn, 66);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* O2 at the host: the member's points and nonce; then funding_created (O3),
 * the host's partial signature on the member's commitment 0, after S1. */
static gz_che_err_t recv_accept(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    uint32_t records = 0;
    gz_che_err_t r;
    if (me(e) != GZ_CH_SIDE_HOST || !(e->p.open_flags & 1) || (e->p.open_flags & 2))
        return fail(e, out);   /* RULE:CH_OPEN_ORDER */
    memcpy(pt_put(e->p.their_pt, 0)->point, m->point, 33);
    memcpy(pt_put(e->p.their_pt, 1)->point, m->point1, 33);
    memcpy(e->p.their_vnonce, m->vnonce, 66);
    e->p.have_vnonce = 1;
    e->p.open_flags |= 2;
    out_save(out, 0);
    r = sign_theirs(e, out, &records);   /* the member's commitment 0 */
    scratch_clear(e);
    if (r != GZ_CHE_OK) return fail(e, out);
    out->act[0].records = records;
    out->act[out->n - 1].msg.type = GZ_CHE_MSG_CREATED;
    out_done(e, out);
    return GZ_CHE_OK;
}

/* Build this side's commitment n from its own log, check it and the other
 * side's HTLC signatures, and complete it with the other side's partial
 * signature (CN-8, CN-14). 1 with e->st, sig and txid set; 0 if any check
 * or the signer refuses; OWN_LIMIT if the signer refuses at a limit. */
#define OWN_LIMIT (-1)
static int complete_own(gz_che_t *e, uint64_t n, const gz_che_msg_t *m, uint8_t sig[64], uint8_t txid[32])
{
    uint32_t nh = 0, n_paid;
    int r;
    gz_ch_paid_t paid[GZ_CHE_MAX_UPD];
    if (!build_state(e, me(e), n, &e->st) || gz_ch_check_floor(e->cfg.ctx, &e->st) != GZ_CH_OK ||
        gz_ch_build_commitment(e->cfg.ctx, &e->st, me(e), &e->commit) != GZ_CH_OK ||
        gz_ch_build_htlc_txs(e->cfg.ctx, &e->st, &e->commit, e->htlc, GZ_CH_MAX_HTLC, &nh) != GZ_CH_OK)
        return 0;
    if (gz_ch_check_rate(&e->commit, e->cfg.tree_rate) != GZ_CH_OK) return 0;   /* CN-15a */
    if (m->n_htlc != nh ||
        gz_ch_check_htlc_sigs(e->cfg.ctx, &e->commit, e->htlc, nh, (const uint8_t(*)[64])m->htlc_sig, m->n_htlc) !=
            GZ_CH_OK)
        return 0;
    n_paid = paid_next(e, me(e), paid);
    r = e->cfg.signer.complete(e->cfg.signer.ctx, &e->st, n, paid, n_paid, m->psig, sig, txid);
    return r == 0 ? 1 : r == GZ_CHE_SIGNER_LIMIT ? OWN_LIMIT : 0;
}

/* The member keeps in their_next_id a floor for the host's payment ids: one above the highest in a commitment it
 * completed. The host's side keeps the member's next id. */
static int id_floor(const gz_che_t *e)
{
    return GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN) && me(e) == GZ_CH_SIDE_MEMBER;
}

/* Commitment n, completed: it replaces n - 1 (e->st holds it). */
static void take_own(gz_che_t *e, uint64_t n, const gz_che_msg_t *m, const uint8_t sig[64], const uint8_t txid[32])
{
    uint32_t i;
    for (i = 0; i < e->p.n_upd; i++) {
        gz_che_upd_t *u = &e->p.upd[i];
        if (!incl(e, u, me(e))) continue;
        u->m_sig = 1;
        /* 12.1: the member's floor for the host's ids, saved with S2 */
        if (id_floor(e) && u->kind == GZ_CHE_ADD && u->from == GZ_CH_SIDE_HOST && u->id >= e->p.their_next_id)
            e->p.their_next_id = u->id + 1;   /* RULE-CH:REFUSE_FLOOR */
    }
    if (e->p.own_n != GZ_CHE_NONE) memcpy(e->p.own_revoked_txid, e->p.own_txid, 32);
    e->p.own_state = e->st;
    memcpy(e->p.own_sig, sig, 64);
    memcpy(e->p.own_txid, txid, 32);
    e->p.own_n_htlc = m->n_htlc;
    memcpy(e->p.own_htlc_sig, m->htlc_sig, sizeof m->htlc_sig);
    e->p.own_n = n;
    scratch_clear(e);
}

/* The nonce for commitment 1, after commitment 0 is complete (channel_ready). */
static int send_ready(gz_che_t *e, gz_che_out_t *out)
{
    gz_che_msg_t *rd;
    uint8_t vn[66];
    if (e->cfg.signer.vnonce(e->cfg.signer.ctx, 1, vn) != 0) return 0;
    rd = out_send(out, GZ_CHE_MSG_READY);
    memcpy(rd->vnonce, vn, 66);
    return point_of(e, me(e), 1, rd->point);
}

/* O3 at the member: its commitment 0 completed with the host's partial
 * signature, then the host's commitment 0 signed, both in one batch, S5
 * (channel.md 9.4; d2-open.md OF-8): saved before funding_signed (O4) is
 * sent, then channel_ready's nonce. */
static gz_che_err_t recv_created(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    uint8_t sig[64], txid[32];
    uint32_t records = 0;
    gz_che_err_t r;
    if (me(e) != GZ_CH_SIDE_MEMBER || !(e->p.open_flags & 2) || e->p.own_n != GZ_CHE_NONE ||
        e->p.other_n != GZ_CHE_NONE)
        return fail(e, out);   /* RULE:CH_OPEN_ORDER */
    if (complete_own(e, 0, m, sig, txid) != 1) return fail(e, out);
    take_own(e, 0, m, sig, txid);
    out_save(out, 0);
    r = sign_theirs(e, out, &records);   /* the host's commitment 0 */
    scratch_clear(e);
    if (r != GZ_CHE_OK) return fail(e, out);
    out->act[0].records = records | GZ_CHE_REC_COMMIT0;   /* RULE:CH_S5_BEFORE_SIGNED */
    out->act[out->n - 1].msg.type = GZ_CHE_MSG_SIGNED;
    if (!send_ready(e, out)) return fail(e, out);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* O4 at the host: its commitment 0 completed and saved, then channel_ready. */
static gz_che_err_t recv_signed(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    uint8_t sig[64], txid[32];
    if (me(e) != GZ_CH_SIDE_HOST || !(e->p.open_flags & 2) || e->p.own_n != GZ_CHE_NONE || e->p.other_n != 0)
        return fail(e, out);   /* RULE:CH_OPEN_ORDER */
    if (complete_own(e, 0, m, sig, txid) != 1) return fail(e, out);
    take_own(e, 0, m, sig, txid);
    out_save(out, GZ_CHE_REC_COMMIT0);
    if (!send_ready(e, out)) return fail(e, out);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* The member's checks on an incoming payment `u`, already in the log
 * (7.3; refuse, 7.4): 0 when it may be committed, else the reason. */
static uint64_t member_check(gz_che_t *e, gz_che_upd_t *u)
{
    uint64_t cap = e->cfg.max_in_flight ? e->cfg.max_in_flight : channel_sat(e), n, bal, pin;
    uint64_t umax = gz_che_unprotected_max(e), total = l5_total(e);   /* `u` is in the log: in the total */
    int ok;
    /* L8 and L7 (b) need the chain: nothing taken in before the wallet
     * says where it is (qr197 M1) */
    if (GZ_CH_RULE(GZ_CH_RULE_EXPIRY) && !e->env_set) return GZ_CHE_WHY_ENV;
    tally(e, &bal, &pin);
    if (GZ_CH_RULE(GZ_CH_RULE_CAPS)) {
        if (bal + pin > channel_sat(e)) return GZ_CHE_WHY_CAP;                          /* L2 */
        /* L2a, over L5's sum: the member's own pending payments too. The host decides when they fail, and a room
         * filled behind one would leave the balance above the reserve's line when it comes back (D-hostres-1) */
        if (e->cfg.host_reserve && total > reserve_room(e)) return GZ_CHE_WHY_RESERVE;   /* RULE-CH:L2A */
    }
    if (count_way(e, them(e)) > GZ_CHE_MAX_EACH_WAY) return GZ_CHE_WHY_COUNT;           /* L3 */
    if (GZ_CH_RULE(GZ_CH_RULE_CAPS)) {
        if (pin > cap) return GZ_CHE_WHY_IN_FLIGHT;                                     /* L4 */
        /* L5; and the cap the member's signer holds (signer-process.md C3), which no copy lifts: a payment that
         * would pass it is refused here (7.4), never found out at a signature, which would fail the channel */
        if (!e->env.copy_any && total > umax) return GZ_CHE_WHY_COPY;
        if (total > gz_che_balance_cap(e)) return GZ_CHE_WHY_COPY;   /* RULE-CH:L5_SIGNER_CAP */
    }
    if (GZ_CH_RULE(GZ_CH_RULE_BUDGET) && unprotected(e) > umax) return GZ_CHE_WHY_BUDGET;   /* L6, L7 */
    if (!expiry_ok(e, u)) u->fail_back = 1;                           /* L8: fail back */
    if (e->env.hold & (GZ_CHE_HOLD_NEW | GZ_CHE_HOLD_RELEASE)) u->fail_back = 1;   /* RULE-CH:HOLD_NEW_FAILS_BACK */
    /* L10: the host's floor on both commitments of the next state; the
     * latest point stands in (the floor does not depend on it) */
    n = e->p.own_n;
    ok = build_state(e, me(e), n, &e->st) && gz_ch_check_floor(e->cfg.ctx, &e->st) == GZ_CH_OK;
    scratch_clear(e);
    if (!ok) return GZ_CHE_WHY_FLOOR;
    return 0;
}

/* Whether the other side may offer a payment under `id` now. The host's ids rise, and none is below the floor, so no id
 * of a payment in a completed commitment comes again. They may leave gaps, the offers the host took back at a refusal
 * (7.4), and may go back to the floor at a new connection, also when either side restarted (12.1). The member's own ids
 * have no gap: nothing of the member's is ever refused. */
static int id_ok(const gz_che_t *e, uint64_t id)
{
    uint32_t i;
    if (!id_floor(e)) return id == e->p.their_next_id;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == GZ_CH_SIDE_HOST && id <= u->id) return 0;   /* RULE-CH:REFUSE_ID_RISES */
    }
    return id >= e->p.their_next_id && id <= GZ_CHE_MAX_ID;   /* RULE-CH:REFUSE_ID_GAP */
}

static void drop_upd(gz_che_t *e, uint32_t i)
{
    memmove(&e->p.upd[i], &e->p.upd[i + 1], (e->p.n_upd - i - 1) * sizeof e->p.upd[0]);
    e->p.n_upd--;
    memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
}

/* 7.4: the member refuses the host's payment at log index i. Counted: the host may have signed, and may still sign,
 * versions that hold it. No record of it stays. 1 when the entry left the log. */
static int refuse_add(gz_che_t *e, uint32_t i, uint64_t why, gz_che_out_t *out)
{
    gz_che_msg_t *r = out_send(out, GZ_CHE_MSG_REFUSED);
    r->id = e->p.upd[i].id;
    r->amount = why;
    e->p.upd[i].refused = 1;
    if (!GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN)) {
        e->p.crossed = 1;
        return 0;
    }
    if (e->p.crossed < UINT8_MAX) e->p.crossed++;   /* RULE-CH:REFUSE_COUNT */
    if (!refused(&e->p.upd[i])) return 0;           /* rule 14 off: it counts as any other */
    drop_upd(e, i);   /* RULE-CH:REFUSE_NOT_KEPT */
    return 1;
}

static gz_che_err_t recv_add(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    gz_che_upd_t *u;
    if (e->p.own_n == GZ_CHE_NONE) return GZ_CHE_E_STATE;
    if (!id_ok(e, m->id) || m->amount == 0 || m->amount > GZ_CH_MAX_AMOUNT || m->cltv == 0 ||
        m->cltv >= 500000000u)
        return fail(e, out);
    /* L1 and the zero-balance gate (14): before it the member accepts no
     * payment; the host's offer is a protocol breach, and fails the channel */
    if (me(e) == GZ_CH_SIDE_MEMBER) {
        int g = gate_credit(e, m->amount);
        if (g < 0) return GZ_CHE_E_FROZEN;   /* CN-18: frozen, the offer not taken */
        if (!g) return fail(e, out);
    }
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return fail(e, out);
    if (me(e) == GZ_CH_SIDE_HOST && count_way(e, them(e)) >= GZ_CHE_MAX_EACH_WAY) return fail(e, out);
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_ADD;
    u->from = (uint8_t)them(e);
    u->id = m->id;
    u->amount = m->amount;
    u->cltv = m->cltv;
    memcpy(u->hash, m->hash, 32);
    if (!id_floor(e)) e->p.their_next_id++;
    if (me(e) == GZ_CH_SIDE_MEMBER) {
        uint64_t why = member_check(e, u);
        if (why) (void)refuse_add(e, e->p.n_upd - 1, why, out);   /* 7.4: never in a commitment the member signs */
    }
    out_done(e, out);
    return GZ_CHE_OK;
}

/* 7.4: a commitment_signed sent before the host saw a refusal of the member's
 * holds the refused update and does not verify; it is ignored, with no nonce
 * used (CN-8), once for each refusal since the last completed commitment: the
 * host takes back at most one version at each. Any other that does not verify
 * fails the channel. */
static gz_che_err_t crossed_or_fail(gz_che_t *e, gz_che_out_t *out)
{
    if (e->p.crossed && (GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN) || any_refused(e))) {
        e->p.crossed--;   /* RULE-CH:REFUSE_COUNT_SPENT */
        scratch_clear(e);
        out_done(e, out);
        return GZ_CHE_OK;
    }
    return fail(e, out);
}

/* 7.4: the member's own signer refused the commitment at a limit (the cap or CH-14), so the payments of the host's
 * that are new in it are refused, as member_check refuses one it sees itself: the host takes its signature back and
 * signs the number again without them. The channel goes on. No nonce was used (CN-8). With the engine's cap the
 * signer's (cfg.balance_cap) member_check has refused such a payment before. 0 when no payment is new in it: then
 * nothing can have passed a limit. */
static int refuse_new(gz_che_t *e, gz_che_out_t *out)
{
    uint32_t i = 0, k = 0;
    if (me(e) != GZ_CH_SIDE_MEMBER) return 0;
    while (i < e->p.n_upd) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->kind != GZ_CHE_ADD || u->from != GZ_CH_SIDE_HOST || u->m_sig || u->refused) {
            i++;
            continue;
        }
        k++;
        if (!refuse_add(e, i, GZ_CHE_WHY_COPY, out)) i++;
    }
    if (!k) return 0;
    e->p.crossed--;   /* this commitment is one of those the refusals cross */
    scratch_clear(e);
    out_done(e, out);
    return 1;
}

/* A commitment_signed for our next commitment (CN-8, CN-14, 9.3 step 2):
 * build it, check the other side's HTLC signatures against our own HTLC
 * transactions, complete it in the signer, then one batch (S2, and S1 when
 * we sign the other side's next too) before revoke_and_ack and then, in
 * BOLT 2's order, our commitment_signed. */
static gz_che_err_t recv_commit(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    uint64_t n, prev = e->p.own_n;
    uint32_t i, records;
    uint8_t sig[64], txid[32];
    gz_che_msg_t *rv;
    gz_che_err_t r;
    int own;
    /* messages.md 14.2: commitment 0 is signed only in funding_created and funding_signed; a
     * commitment_signed that would complete it fails the opening */
    if (prev == GZ_CHE_NONE) return fail(e, out);   /* RULE:CH_NO_COMMIT_FOR_0 */
    n = prev + 1;
    own = complete_own(e, n, m, sig, txid);
    if (own == OWN_LIMIT && refuse_new(e, out)) return GZ_CHE_OK;   /* RULE-CH:LIMIT_REFUSES */
    if (own != 1) return crossed_or_fail(e, out);
    /* 7.4: the commitment without the refused updates is complete */
    e->p.crossed = 0;
    drop_refused(e);

    /* complete: our commitment n replaces n - 1 */
    take_own(e, n, m, sig, txid);

    /* revoke_and_ack for prev: its secret, the point and the verification
     * nonce for our next commitment n + 1 */
    records = GZ_CHE_REC_S2;
    out_save(out, 0);
    rv = out_send(out, GZ_CHE_MSG_REVOKE);
    e->p.rev_seq = ++e->p.seq;
    if (me(e) == GZ_CH_SIDE_HOST) {
        gz_che_pt_t *t = pt_find(e->p.my_pt, prev);
        if (!t || !host_draw(e, n + 1)) return fail(e, out);
        memcpy(rv->secret, t->secret, 32);
        records |= GZ_CHE_REC_LOCAL;
    } else if (e->cfg.signer.member_secret(e->cfg.signer.ctx, prev, rv->secret) != 0) {
        return fail(e, out);
    }
    if (!point_of(e, me(e), n + 1, rv->point) || e->cfg.signer.vnonce(e->cfg.signer.ctx, n + 1, rv->vnonce) != 0)
        return fail(e, out);
    for (i = 0; i < e->p.n_upd; i++)
        if (e->p.upd[i].m_sig) e->p.upd[i].m_ack = 1;

    /* 9.3 step 2: the other side's next commitment, with the updates just
     * acknowledged, signed in the same batch and sent after the revocation */
    if (e->p.have_vnonce && !e->p.waiting_revoke && gz_che_pending(e)) {
        r = sign_theirs(e, out, &records);
        scratch_clear(e);
        /* RULE-CH:LIMIT_WAITS: this signer signs no such commitment now: ours is complete and revoked all the same,
         * and theirs stays owed (gz_che_commit). A limit never fails the channel (7.4) */
        if (r != GZ_CHE_OK && r != GZ_CHE_E_LIMIT) return fail(e, out);
    }
    prune(e);
    out->act[0].records = records;
    out_done(e, out);
    return GZ_CHE_OK;
}

/* revoke_and_ack for the other side's previous commitment (9.3 steps 3
 * and 4, CH-23): its secret checked against the point it committed to,
 * then S3 (the penalty record's entry, CH-19) before anything that
 * depends on the revocation. The penalty ladders, the penalty-file entry,
 * the guard record and the tower blobs of S3 are SL2-B6's and SL2-B7's. */
static gz_che_err_t recv_revoke(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    uint64_t r;
    gz_che_pt_t *t;
    uint32_t i;
    if (!e->p.waiting_revoke || e->p.other_n == GZ_CHE_NONE || e->p.other_n == 0) return fail(e, out);
    r = e->p.other_n - 1;
    t = pt_find(e->p.their_pt, r);
    if (!t || e->cfg.signer.check_secret(e->cfg.signer.ctx, t->point, m->secret) != 0) return fail(e, out);
    /* 10.1: the member signs every penalty of the host's commitment r, the
     * state it co-signed (S1, kept as prev_state), before S3 is saved */
    if (me(e) == GZ_CH_SIDE_MEMBER) {
        if (memcmp(e->p.prev_state.pcp_host, t->point, 33) != 0 ||
            e->cfg.signer.penalties(e->cfg.signer.ctx, &e->p.prev_state, m->secret, out->pen, &out->n_pen) != 0 ||
            out->n_pen == 0)
            return fail(e, out);
    }
    for (i = 0; i < e->p.n_upd; i++)
        if (e->p.upd[i].o_sig) e->p.upd[i].o_ack = 1;
    memcpy(pt_put(e->p.their_pt, e->p.other_n + 1)->point, m->point, 33);
    memcpy(e->p.their_vnonce, m->vnonce, 66);
    e->p.have_vnonce = 1;
    e->p.waiting_revoke = 0;
    e->p.other_revoked = r;
    memcpy(e->p.their_last_secret, m->secret, 32);
    if (me(e) == GZ_CH_SIDE_HOST) drop_refused(e);   /* the held ones, once held_n is revoked */
    prune(e);
    out_save(out, GZ_CHE_REC_S3);
    out->s3_n = r;
    memcpy(out->s3_secret, m->secret, 32);
    /* R6: the guard's revoked_high goes with the entry (rule 21 off: not) */
    if (GZ_CH_RULE(GZ_CH_RULE_GUARD)) out->revoked_high = r;
    out_done(e, out);
    return GZ_CHE_OK;
}

static int hash_ok(const uint8_t preimage[32], const uint8_t hash[32])
{
    uint8_t h[32];
    gz_ch_sha256(preimage, 32, h);
    return memcmp(h, hash, 32) == 0;
}

/* CN-18 (D-cn18-1): a frozen member never fails back an irrevocably
 * committed payment to it, and never sends the secret either: it keeps the
 * fulfil in its own log (S4) for the claim on chain. gz_chcl_released then
 * lists it (still on the member's latest commitment) and gz_chcl_package
 * claims it with the secret before its deadline; the host, never told,
 * cannot take it back off chain. Nothing is sent and nothing signed. */
static gz_che_err_t keep_release(gz_che_t *e, uint64_t id, const uint8_t preimage[32], gz_che_out_t *out)
{
    gz_che_upd_t *a, *u;
    out_reset(out);
    if (me(e) != GZ_CH_SIDE_MEMBER) return GZ_CHE_E_FROZEN;
    a = find_add(e, them(e), id);
    if (a && released(a)) return GZ_CHE_E_FROZEN;   /* kept once */
    if (!a || find_removal(e, a) || !hash_ok(preimage, a->hash)) return GZ_CHE_E_ARG;
    /* CH-12 as for a release: irrevocably committed, and on our own latest
     * commitment, the one the claim spends */
    if (!committed(a) || e->p.waiting_revoke || !on_state(&e->p.own_state, a->hash)) return GZ_CHE_E_REFUSED;
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FULFILL;
    u->from = (uint8_t)me(e);
    u->id = id;
    memcpy(u->preimage, preimage, 32);
    a->released = 1;
    out_save(out, GZ_CHE_REC_S4 | GZ_CHE_REC_KEPT);   /* RULE-CH:CN18_KEEP */
    out->s4_id = id;
    memcpy(out->s4_preimage, preimage, 32);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* J-1 (CLAIM-SAFETY 6.1 step 3, 9.7; journal.md 9.2a): the claim ladder of
 * payment `a` on the host's latest commitment, signed at its release and
 * journaled in the release batch before the fulfil leaves. CH-12 has already
 * asked that no earlier host commitment be unrevoked, so other_n is the only
 * one that carries it. 0: no ladder applies (a state before CE-1, whose
 * HTLC-timeouts carry no D; the payment trimmed there, counted under
 * UNPROTECTED_MAX as before); 1: out->j1 holds it; -1: the signer refused,
 * or its answer is refused: the payment is not released. CE-2: for a
 * covered payment (cfg.covered), 2: no host rung signatures for n kept
 * (out->cover), it waits; -2: they do not verify against the member's own
 * rungs (refused, nothing signed); 1 with them in out->j1. */
static int release_ladder(gz_che_t *e, const gz_che_upd_t *a, const uint8_t preimage[32], gz_che_out_t *out)
{
    const gz_che_persist_t *p = &e->p;
    const gz_ch_state_t *st = &p->other_state;
    gz_che_ladder_t *l = out->j1;
    const gz_ch_rung_sigs_t *cov = NULL;
    uint8_t key[32];
    uint32_t k, i, n = 0;
    if (p->other_n == GZ_CHE_NONE) return -1;
    if (gz_ch_claim_delay(st->claim_delay) == 0) return 0;   /* RULE-J1:LEGACY_NONE */
    for (k = 0; k < st->n_htlcs && k < GZ_CH_MAX_HTLC; k++) {
        const gz_ch_htlc_t *h = &st->htlcs[k];
        if (h->offered_by_host && h->amount == a->amount && h->cltv_expiry == a->cltv &&
            memcmp(h->payment_hash, a->hash, 32) == 0)
            break;
    }
    if (k >= st->n_htlcs || k >= GZ_CH_MAX_HTLC) return -1;
    if (gz_ch_build_commitment(e->cfg.ctx, st, GZ_CH_SIDE_HOST, &e->commit) != GZ_CH_OK ||
        memcmp(e->commit.txid, p->other_txid, 32) != 0)
        return -1;
    if (e->commit.trimmed[k]) return 0;   /* RULE-J1:TRIMMED_NONE */
    if (!l) return -1;
    /* CE-2 (RG-11 step 2): a covered payment's host rung signatures for this n, checked against the member's
     * own rungs before anything is signed; none yet (or for another n): it waits */
    if (e->cfg.covered && e->cfg.covered(e->cfg.cover_ctx, a->id, a->amount, key) != 0) {
        const gz_ch_rung_sigs_t *m = out->cover;
        gz_ch_claim_rung_t r;
        if (!m || m->id != a->id || m->n != p->other_n || memcmp(m->txid, p->other_txid, 32) != 0)
            return 2;   /* RULE-CE2:COVER_WAIT */
        if (!gz_ch_rung_sigs_ok(e->cfg.ctx, st, &e->commit, k, e->cfg.payout_script, e->cfg.payout_len, key, m, &r))
            return -2;   /* RULE-CE2:COVER_CHECKED */
        cov = m;
    }
    if (!e->cfg.signer.claims || e->cfg.signer.claims(e->cfg.signer.ctx, st, p->other_n, k, preimage, l->rung, &n) != 0)
        return -1;
    if (n == 0 || n > GZ_CH_CLAIM_MAX_RUNGS) return -1;
    for (i = 0; i < n; i++)
        if (l->rung[i].len == 0 || l->rung[i].len > GZ_CHE_RUNG_RAW) return -1;
    l->n_host = 0;
    if (cov) {
        if (cov->count != n) return -1;   /* RULE-CE2:COVER_SAME_LADDER: the signer's ladder is the checked one */
        l->n_host = n;
        memcpy(l->host_key, key, 32);
        memcpy(l->host_sig, cov->sig, (size_t)n * 64u);
    }
    l->id = a->id;
    l->n = p->other_n;
    l->htlc = k;
    memcpy(l->hash, a->hash, 32);
    memcpy(l->txid, p->other_txid, 32);
    l->count = n;
    return 1;
}

gz_che_err_t gz_che_fulfill(gz_che_t *e, uint64_t id, const uint8_t preimage[32], gz_che_out_t *out)
{
    int j1 = 0;
    gz_che_upd_t *a, *u;
    gz_che_msg_t *m;
    int ok;
    if (!e || !preimage || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (frozen(e)) return keep_release(e, id, preimage, out);   /* CN-18: kept, never sent (D-cn18-1) */
    if (e->p.failed || e->p.stopped || e->p.reest) return GZ_CHE_E_STATE;   /* 13.3: nothing more released */
    a = find_add(e, them(e), id);
    if (!a || find_removal(e, a) || !hash_ok(preimage, a->hash)) return GZ_CHE_E_ARG;
    /* CH-12: irrevocably committed, and no earlier commitment of the other
     * side left unrevoked. Rule 12 off: as soon as it is in our own latest
     * commitment */
    ok = final(e, a) && !e->p.waiting_revoke;
    if (!GZ_CH_RULE(GZ_CH_RULE_RELEASE)) ok = a->m_sig;
    if (!ok) return GZ_CHE_E_REFUSED;
    if (me(e) == GZ_CH_SIDE_MEMBER && !released(a)) {   /* once released, only sent again */
        uint64_t bal, pin;
        int g;
        /* nothing released before the wallet sets the environment (qr197 M1) */
        if (GZ_CH_RULE(GZ_CH_RULE_EXPIRY) && !e->env_set) return GZ_CHE_E_WAIT;
        /* fail back (7.4): L1 (the gate refused after the commit), L8 (the
         * date), L7 (counted now, over the budget) */
        g = gate_credit(e, a->amount);
        if (g < 0) return keep_release(e, id, preimage, out);   /* CN-18: frozen here, never failed back (D-cn18-1) */
        if (!g || !expiry_ok(e, a) ||
            (GZ_CH_RULE(GZ_CH_RULE_BUDGET) && unprotected(e) > gz_che_unprotected_max(e)))
            a->fail_back = 1;
        if (e->env.hold & GZ_CHE_HOLD_RELEASE) a->fail_back = 1;                    /* RULE-CH:HOLD_RELEASE_FAILS_BACK */
        if (a->fail_back) return GZ_CHE_E_REFUSED;
        /* L9, CH-20 (b): above UNPROTECTED_MAX, every record entry up to
         * now acknowledged by a counting copy first. Both quantities hold
         * the payment being released (critic round of #354, LT-01 (e)):
         * the balance plus pending incoming after the release (`a` is still
         * pending here, so `pin` holds its amount, which moves to the
         * balance unchanged), and the L6 budget once `a` is released and
         * still exposed. Over either, it waits (D-354-7: no new refusal
         * until the release gates; the copy is the state record's, the
         * claim blob's acknowledgement is LT-01 (d)) */
        tally(e, &bal, &pin);
        if (GZ_CH_RULE(GZ_CH_RULE_COPY_WAIT) &&
            (bal + pin > gz_che_unprotected_max(e) || unprotected_at_release(e, a) > gz_che_unprotected_max(e)) &&
            (e->env.copy_through == GZ_CHE_NONE || e->p.other_revoked == GZ_CHE_NONE ||
             e->env.copy_through < e->p.other_revoked))
            return GZ_CHE_E_WAIT;
        if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
        /* J-1: the ladder signed before anything is saved or sent; none, no release */
        j1 = release_ladder(e, a, preimage, out);
        scratch_clear(e);
        if (j1 == 2 || j1 == -2) {   /* CE-2: no host rung signatures for n yet; or they do not verify */
            out_reset(out);
            return j1 == 2 ? GZ_CHE_E_WAIT : GZ_CHE_E_REFUSED;
        }
        if (j1 < 0) {
            out_reset(out);
            return GZ_CHE_E_SIGNER;   /* RULE-J1:NO_LADDER_NO_RELEASE */
        }
    }
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FULFILL;
    u->from = (uint8_t)me(e);
    u->id = id;
    memcpy(u->preimage, preimage, 32);
    a->released = 1;   /* with S4: final from here (rev2nd197 H-1) */
    /* the release record before the secret leaves (CH-10), with its ladder (J-1) */
    out_save(out, GZ_CHE_REC_S4 | (j1 > 0 ? GZ_CHE_REC_J1 : 0u));
    out->s4_id = id;
    memcpy(out->s4_preimage, preimage, 32);
    m = out_send(out, GZ_CHE_MSG_FULFILL);
    m->id = id;
    memcpy(m->preimage, preimage, 32);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* CE-2 (#376 messages.md 14.12, channel.md RG-11 step 2): the host's claim_rung_sigs, read by the member against
 * its own state; nothing in the engine changes (the caller keeps what is accepted). */
static int rs_same(const gz_ch_rung_sigs_t *a, const gz_ch_rung_sigs_t *b)
{
    return a->id == b->id && a->n == b->n && a->count == b->count && a->count <= GZ_CH_RUNG_SIGS_MAX &&
           memcmp(a->channel_id, b->channel_id, 32) == 0 && memcmp(a->txid, b->txid, 32) == 0 &&
           memcmp(a->sig, b->sig, (size_t)a->count * 64u) == 0;
}

gz_che_err_t gz_che_rung_sigs(const gz_che_t *e, const gz_ch_rung_sigs_t *m, gz_ch_rung_sigs_t *kept)
{
    const gz_che_persist_t *p;
    const gz_che_upd_t *a = NULL;
    const gz_ch_state_t *st;
    gz_ch_commit_t c;
    gz_ch_claim_rung_t r;
    uint8_t key[32];
    uint64_t next = UINT64_MAX;
    uint32_t i, k;
    if (!e || !m || !kept) return GZ_CHE_E_ARG;
    p = &e->p;
    if (me(e) != GZ_CH_SIDE_MEMBER) return GZ_CHE_E_REFUSED;   /* RULE-CE2:RS_DIRECTION: host -> member only */
    for (i = 0; i < p->n_upd && i < GZ_CHE_MAX_UPD; i++) {
        const gz_che_upd_t *u = &p->upd[i];
        if (u->kind != GZ_CHE_ADD || u->from != (uint8_t)GZ_CH_SIDE_HOST) continue;
        if (u->id == m->id) a = u;
        /* the next to release (D-gatespec-20): the lowest id pending, irrevocably committed and unreleased */
        if (!released(u) && !u->refused && !u->fail_back && committed(u) && !find_removal(e, u) && u->id < next)
            next = u->id;
    }
    /* a payment being failed back is no longer pending either (messages.md 14.12; audit L-409-3) */
    if (!a || released(a) || a->refused || a->fail_back || find_removal(e, a)) return GZ_CHE_E_REFUSED;   /* RULE-CE2:RS_PENDING */
    if (!e->cfg.covered || e->cfg.covered(e->cfg.cover_ctx, a->id, a->amount, key) == 0)
        return GZ_CHE_E_REFUSED;   /* RULE-CE2:RS_UNCOVERED */
    /* after the two above (audit L-409-3): a copy of a kept message for a payment no longer pending or not
     * covered is refused like any other, not ignored */
    if (kept->count && kept->id == m->id && kept->n == m->n)   /* RULE-CE2:RS_DUPLICATE: the first is kept */
        return rs_same(kept, m) ? GZ_CHE_E_WAIT : GZ_CHE_E_REFUSED;
    /* stale, not quiet, or not its turn: ignored, the host sends a fresh one when the turn comes */
    if (p->other_n == GZ_CHE_NONE || m->n != p->other_n) return GZ_CHE_E_WAIT;   /* RULE-CE2:RS_STALE */
    if (p->waiting_revoke || !committed(a) || a->id != next) return GZ_CHE_E_WAIT;   /* RULE-CE2:RS_TURN */
    if (memcmp(m->txid, p->other_txid, 32) != 0) return GZ_CHE_E_REFUSED;   /* RULE-CE2:RS_OUTPOINT */
    st = &p->other_state;
    for (k = 0; k < st->n_htlcs && k < GZ_CH_MAX_HTLC; k++) {
        const gz_ch_htlc_t *h = &st->htlcs[k];
        if (h->offered_by_host && h->amount == a->amount && h->cltv_expiry == a->cltv &&
            memcmp(h->payment_hash, a->hash, 32) == 0)
            break;
    }
    if (k >= st->n_htlcs || k >= GZ_CH_MAX_HTLC) return GZ_CHE_E_REFUSED;
    if (gz_ch_build_commitment(e->cfg.ctx, st, GZ_CH_SIDE_HOST, &c) != GZ_CH_OK || memcmp(c.txid, p->other_txid, 32) != 0)
        return GZ_CHE_E_REFUSED;
    if (c.trimmed[k]) return GZ_CHE_E_REFUSED;   /* RULE-CE2:RS_UNTRIMMED: a trimmed payment has no ladder */
    /* RULE-CE2:RS_EACH_RUNG: one signature per rung of the member's own ladder, each by the cover key */
    if (!gz_ch_rung_sigs_ok(e->cfg.ctx, st, &c, k, e->cfg.payout_script, e->cfg.payout_len, key, m, &r))
        return GZ_CHE_E_REFUSED;
    *kept = *m;
    return GZ_CHE_OK;
}

/* update_fulfill_htlc for our payment: the preimage must match, and the
 * payment must be irrevocably committed (BOLT 2). */
static gz_che_err_t recv_fulfill(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    gz_che_upd_t *a = find_add(e, me(e), m->id), *u;
    if (!a || find_removal(e, a) || !hash_ok(m->preimage, a->hash) || !committed(a) ||
        e->p.n_upd == GZ_CHE_MAX_UPD)
        return fail(e, out);
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FULFILL;
    u->from = (uint8_t)them(e);
    u->id = m->id;
    memcpy(u->preimage, m->preimage, 32);
    out_done(e, out);
    return GZ_CHE_OK;
}

/* The latest version of held_n, about to be taken back, written after the versions kept; the caller counts it
 * once the signer has taken it back. 0, and nothing written: no room, or the state the host signed does not
 * rebuild to the txid it signed. */
static int ver_keep(gz_che_t *e)
{
    gz_che_ver_t *v;
    uint32_t i;
    int ok;
    if (e->p.n_held_more >= GZ_CHE_MAX_HELD_MORE) return 0;
    v = &e->p.held_more[e->p.n_held_more];
    ok = gz_ch_build_commitment(e->cfg.ctx, &e->p.other_state, GZ_CH_SIDE_MEMBER, &e->commit) == GZ_CH_OK &&
         memcmp(e->commit.txid, e->p.other_txid, 32) == 0;
    if (ok) {
        memset(v, 0, sizeof *v);
        memcpy(v->txid, e->p.other_txid, 32);
        v->n_payments = e->commit.n_untrimmed;
        for (i = 0; i < e->commit.tx.n_out && e->commit.kind[i] != GZ_CH_OUT_TO_REMOTE; i++) { }
        v->vout = i < e->commit.tx.n_out ? i : GZ_CHE_VER_NO_OUTPUT;
        v->value = i < e->commit.tx.n_out ? e->commit.tx.out[i].value : 0;
    }
    scratch_clear(e);
    return ok;
}

/* The host takes back its latest signature, the member's commitment n not yet answered: in its signer, then in the log,
 * and n is signed again. The member may complete the version it holds, so what was in it is marked until n is revoked
 * (7.4), and the version itself stays known. 0: the signer refuses, or the versions kept are full. */
static int take_back(gz_che_t *e)
{
    uint64_t n = e->p.other_n;
    uint32_t i;
    int again = GZ_CH_RULE(GZ_CH_RULE_HOLD) && held_live(e);
    /* a later version is kept before anything is taken back. No room for one more, or one that is not what the
     * host signed: nothing is taken back, and the caller fails the channel with every version it signed still
     * known (fail closed) */
    if (again && !ver_keep(e)) return 0;   /* RULE-CH:HELD_VERSIONS_KEPT */
    if (e->cfg.signer.rollback(e->cfg.signer.ctx, n, e->p.prev_txid) != 0) {
        if (again) memset(&e->p.held_more[e->p.n_held_more], 0, sizeof e->p.held_more[0]);
        return 0;
    }
    /* every version stays known: the first by its state, each later one by its txid; their payments are, by their marks */
    if (GZ_CH_RULE(GZ_CH_RULE_HOLD) && !again) {
        e->p.held_n = n;
        e->p.held_state = e->p.other_state;
        memcpy(e->p.held_txid, e->p.other_txid, 32);
        e->p.n_held_more = 0;   /* those of the number held before: revoked long since */
        memset(e->p.held_more, 0, sizeof e->p.held_more);
    } else if (again) {
        e->p.n_held_more++;
    }
    for (i = 0; i < e->p.n_upd; i++) {
        if (!again) e->p.upd[i].held_var = 0;   /* RULE-CH:REFUSE_MARKS_KEPT */
        if (e->p.upd[i].o_sig && e->p.upd[i].o_sig_n == n) {
            e->p.upd[i].o_sig = 0;
            e->p.upd[i].o_sig_n = 0;
            e->p.upd[i].held_var = 1;
        }
    }
    e->p.other_state = e->p.prev_state;
    memcpy(e->p.other_txid, e->p.prev_txid, 32);
    e->p.other_n_htlc = e->p.prev_n_htlc;
    memcpy(e->p.other_htlc_txid, e->p.prev_htlc_txid, sizeof e->p.other_htlc_txid);
    e->p.other_n = n - 1;
    e->p.waiting_revoke = 0;
    e->p.have_vnonce = 1;   /* the member's verification nonce for n, unused */
    return 1;
}

/* update_refused (7.4), at the host: the member never signs a commitment
 * with the update. When the member's commitment n the host signed holds
 * it, the host takes that signature back in its signer and signs n again
 * without it. But the member holds the first version, valid until it
 * revokes n (qr197 H1): the host keeps every refused payment of it (S1), in
 * no new commitment, until n is revoked, and offers nothing new until then
 * (closing_round). Otherwise the update leaves the log at once. */
static gz_che_err_t recv_refused(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    gz_che_upd_t *a;
    uint32_t i;
    int rolled = 0;
    if (me(e) != GZ_CH_SIDE_HOST) return fail(e, out);
    a = find_add(e, me(e), m->id);
    if (!a || a->o_ack || a->refused || find_removal(e, a)) return fail(e, out);
    if (a->o_sig) {
        uint64_t n = a->o_sig_n;
        /* only the latest signature, not yet answered, can be taken back */
        if (!e->p.waiting_revoke || n != e->p.other_n || n == 0) return fail(e, out);
        /* another version of the number held is taken back like the first. One
         * of another number, before held_n is revoked, fails the channel with
         * everything kept (fail closed): this host offers nothing meanwhile,
         * so there is nothing the member may refuse in it */
        if (GZ_CH_RULE(GZ_CH_RULE_HOLD) && held_live(e) &&
            (n != e->p.held_n || !GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN)))
            return fail(e, out);   /* RULE-CH:REFUSE_ONE_NUMBER */
        if (!take_back(e)) return fail(e, out);
        rolled = 1;
    }
    if (GZ_CH_RULE(GZ_CH_RULE_HOLD) && a->held_var && held_live(e)) {
        a->refused = 1;   /* held: in no new commitment, kept in the log */
        out_save(out, GZ_CHE_REC_S1);
        out_done(e, out);
        return GZ_CHE_OK;
    }
    if (rolled) out_save(out, GZ_CHE_REC_S1);
    i = (uint32_t)(a - e->p.upd);
    memmove(&e->p.upd[i], &e->p.upd[i + 1], (e->p.n_upd - i - 1) * sizeof e->p.upd[0]);
    e->p.n_upd--;
    memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
    out_done(e, out);
    return GZ_CHE_OK;
}

gz_che_err_t gz_che_fail(gz_che_t *e, uint64_t id, gz_che_out_t *out)
{
    gz_che_upd_t *a, *u;
    gz_che_msg_t *m;
    if (!e || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (frozen(e)) return GZ_CHE_E_FROZEN;   /* CN-18, 13.2 */
    if (e->p.failed || e->p.stopped || e->p.reest) return GZ_CHE_E_STATE;
    a = find_add(e, them(e), id);
    if (!a || refused(a) || find_removal(e, a)) return GZ_CHE_E_ARG;
    if (released(a)) return GZ_CHE_E_REFUSED;     /* our secret is out: final (13.3) */
    if (!final(e, a)) return GZ_CHE_E_REFUSED;   /* BOLT 2: not before it is irrevocably committed */
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FAIL;
    u->from = (uint8_t)me(e);
    u->id = id;
    m = out_send(out, GZ_CHE_MSG_FAIL);
    m->id = id;
    out_done(e, out);
    return GZ_CHE_OK;
}

static gz_che_err_t recv_fail(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    gz_che_upd_t *a = find_add(e, me(e), m->id), *u;
    if (!a || find_removal(e, a) || !committed(a) || e->p.n_upd == GZ_CHE_MAX_UPD) return fail(e, out);
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FAIL;
    u->from = (uint8_t)them(e);
    u->id = m->id;
    out_done(e, out);
    return GZ_CHE_OK;
}

/* Whether both sides' next commitments, with every update in the log,
 * keep the host's floor (7.1, L10). */
static int floor_holds(gz_che_t *e)
{
    int ok = build_state(e, me(e), e->p.own_n, &e->st) && gz_ch_check_floor(e->cfg.ctx, &e->st) == GZ_CH_OK &&
             build_state(e, them(e), e->p.other_n, &e->st) && gz_ch_check_floor(e->cfg.ctx, &e->st) == GZ_CH_OK;
    scratch_clear(e);
    return ok;
}

static gz_che_upd_t *push_fee(gz_che_t *e, gz_ch_side_t from, uint64_t rate)
{
    gz_che_upd_t *u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FEE;
    u->from = (uint8_t)from;
    u->amount = rate;
    return u;
}

gz_che_err_t gz_che_update_fee(gz_che_t *e, uint64_t rate, gz_che_out_t *out)
{
    gz_che_msg_t *m;
    int raised;
    if (!e || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    if (frozen(e)) return GZ_CHE_E_FROZEN;   /* CN-18, 13.2 */
    if (e->p.failed || e->p.stopped || e->p.reest || e->p.own_n == GZ_CHE_NONE) return GZ_CHE_E_STATE;
    if (me(e) != GZ_CH_SIDE_HOST) return GZ_CHE_E_REFUSED;   /* BOLT 2: the opener's only */
    if (rate < e->cfg.tree_rate || rate > GZ_CH_FEERATE_MAX) return GZ_CHE_E_REFUSED;   /* CN-15 */
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
    /* a rate that is not above every rate in force or pending adds nothing to the worst commitment still to come: it is
     * never refused for that one, which can fail already in a state the rule did not make (a channel older than it) */
    raised = rate > highest_rate(e);   /* RULE-CH:AHEAD_RAISED */
    push_fee(e, me(e), rate);
    if (!floor_holds(e) || (raised && !floor_ahead(e))) {   /* 7.1: no update_fee that breaks the floor, now or later */
        e->p.n_upd--;
        memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
        return GZ_CHE_E_REFUSED;
    }
    m = out_send(out, GZ_CHE_MSG_FEE);
    m->amount = rate;
    out_done(e, out);
    return GZ_CHE_OK;
}

/* update_fee at the member (CN-15): below R, above its ceiling, or breaking
 * the host's floor on either commitment fails the channel (7.4, 13.3). */
static gz_che_err_t recv_fee(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    if (me(e) != GZ_CH_SIDE_MEMBER || e->p.own_n == GZ_CHE_NONE || e->p.n_upd == GZ_CHE_MAX_UPD) return fail(e, out);
    if (m->amount == 0 || m->amount > GZ_CH_FEERATE_MAX) return fail(e, out);
    if (GZ_CH_RULE(GZ_CH_RULE_FEE_BOUNDS) &&
        (m->amount < e->cfg.tree_rate || (e->cfg.fee_ceiling && m->amount > e->cfg.fee_ceiling)))
        return fail(e, out);
    push_fee(e, them(e), m->amount);
    if (GZ_CH_RULE(GZ_CH_RULE_FEE_BOUNDS) && !floor_holds(e)) {
        e->p.n_upd--;
        memset(&e->p.upd[e->p.n_upd], 0, sizeof e->p.upd[0]);
        return fail(e, out);
    }
    out_done(e, out);
    return GZ_CHE_OK;
}

/* ---- reconnection (12.1, 12.2; SL2-B4c) ---- */

gz_che_err_t gz_che_reconnect(gz_che_t *e, gz_che_out_t *out)
{
    gz_che_msg_t *m;
    uint64_t mine = GZ_CHE_NONE, theirs = GZ_CHE_NONE;
    uint32_t i = 0;
    if (!e || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    /* CN-18: allowed while frozen; it signs nothing, and the host's
     * revoke_and_ack it may bring back keeps old host commitments
     * punishable (M-2). recv_reestablish then sends nothing again. */
    if (e->p.failed || e->p.stopped || e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE ||
        !e->cfg.signer.drop_nonces)
        return GZ_CHE_E_STATE;
    /* CN-9: every secret nonce erased before anything else */
    if (e->cfg.signer.drop_nonces(e->cfg.signer.ctx) != 0) return GZ_CHE_E_SIGNER;
    /* BOLT 2: the updates no commitment_signed covered are forgotten, theirs
     * (none of our commitments holds them) and ours (none of theirs) */
    while (i < e->p.n_upd) {
        const gz_che_upd_t *u = &e->p.upd[i];
        int forget = u->from == (uint8_t)them(e) ? !u->m_sig : !u->o_sig;
        /* our own fulfil: its secret is out, so it is kept and sent again
         * after channel_reestablish (13.3; rev2nd197 H-1). Rule 24 off:
         * forgotten, as BOLT 2's other unsigned updates */
        if (forget && GZ_CH_RULE(GZ_CH_RULE_RELEASED) && u->from == (uint8_t)me(e) && u->kind == GZ_CHE_FULFILL)
            forget = 0;
        /* in the held version the member may publish: kept, as refused (H1) */
        if (forget && GZ_CH_RULE(GZ_CH_RULE_HOLD) && u->held_var && held_live(e)) {
            e->p.upd[i].refused = 1;
            forget = 0;
        }
        if (!forget) {
            i++;
            continue;
        }
        /* a payment the member refused is an update like any other (BOLT 2): the
         * refusal may be lost with the connection, and the host then offers or
         * sends the id again. Only a log saved before rule 38 still holds one;
         * after it the member's floor is never above an id in no commitment */
        if (u->kind == GZ_CHE_ADD &&
            (GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN) || !(u->from == (uint8_t)them(e) && u->refused))) {   /* RULE-CH:REFUSE_REWIND */
            uint64_t *lo = u->from == (uint8_t)me(e) ? &mine : &theirs;
            if (u->id < *lo) *lo = u->id;
        }
        drop_upd(e, i);
    }
    if (mine != GZ_CHE_NONE) e->p.next_id = mine;
    if (theirs < e->p.their_next_id) e->p.their_next_id = theirs;   /* never raised here: after a gap the floor is lower */
    e->p.crossed = 0;
    e->p.have_vnonce = 0;
    m = out_send(out, GZ_CHE_MSG_REESTABLISH);
    if (e->cfg.signer.vnonce(e->cfg.signer.ctx, e->p.own_n + 1, m->vnonce) != 0) {
        out_reset(out);
        return GZ_CHE_E_SIGNER;
    }
    memcpy(e->p.reest_vnonce, m->vnonce, 66);
    m->id = e->p.own_n + 1;
    m->amount = e->p.other_revoked == GZ_CHE_NONE ? 0 : e->p.other_revoked + 1;
    memcpy(m->secret, e->p.their_last_secret, 32);
    e->p.reest = GZ_CHE_REEST_SENT;
    out_done(e, out);
    return GZ_CHE_OK;
}

int gz_che_may_close(const gz_che_t *e)
{
    if (!e) return 0;
    return !e->p.behind || !GZ_CH_RULE(GZ_CH_RULE_BEHIND);
}

/* CH-21, S3-R2 (docs/SLICE-3-PLAN.md 7.2 rule 3): the member's own close
 * request is saved. As 12.2's stop, without its save and its message: the
 * caller's request record carries this state and the caller sends. */
/* The host's own stop (its recovery starts for this member): the mirror of gz_che_closing. */
gz_che_err_t gz_che_host_stop(gz_che_t *e)
{
    if (!e || me(e) != GZ_CH_SIDE_HOST) return GZ_CHE_E_STATE;                   /* RULE-CH:HOST_STOP_HOST_ONLY */
    if (e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE) return GZ_CHE_E_STATE;   /* not during the opening */
    e->p.stopped = 1;                                                            /* RULE-CH:HOST_STOP_STOPS */
    e->p.reest = 0;
    scratch_clear(e);
    return GZ_CHE_OK;
}

gz_che_err_t gz_che_closing(gz_che_t *e)
{
    if (!e || me(e) != GZ_CH_SIDE_MEMBER) return GZ_CHE_E_STATE;                 /* RULE-CH:CLOSING_MEMBER_ONLY */
    if (e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE) return GZ_CHE_E_STATE;   /* not during the opening */
    e->p.stopped = 1;                                                            /* RULE-CH:CLOSING_STOPS */
    e->p.reest = 0;
    scratch_clear(e);
    return GZ_CHE_OK;
}

/* Our own per-commitment secret n, if we can say it. */
static int own_secret(gz_che_t *e, uint64_t n, uint8_t secret[32])
{
    if (me(e) == GZ_CH_SIDE_MEMBER) return e->cfg.signer.member_secret(e->cfg.signer.ctx, n, secret) == 0;
    {
        gz_che_pt_t *t = pt_find(e->p.my_pt, n);
        if (!t) return 0;
        memcpy(secret, t->secret, 32);
        return 1;
    }
}

/* 12.2: stop, with close_request; saved first, so a restart stays stopped. */
static gz_che_err_t stop(gz_che_t *e, gz_che_out_t *out, int behind)
{
    out_reset(out);
    e->p.stopped = 1;
    e->p.reest = 0;
    if (behind) e->p.behind = 1;
    scratch_clear(e);
    out_save(out, 0);
    out_send(out, GZ_CHE_MSG_CLOSE);
    out_done(e, out);
    return GZ_CHE_OK;
}

static gz_che_err_t resend_revoke(gz_che_t *e, gz_che_out_t *out)
{
    gz_che_msg_t *rv = out_send(out, GZ_CHE_MSG_REVOKE);
    if (!own_secret(e, e->p.own_n - 1, rv->secret) || !point_of(e, me(e), e->p.own_n + 1, rv->point)) return GZ_CHE_E_SIGNER;
    memcpy(rv->vnonce, e->p.reest_vnonce, 66);
    return GZ_CHE_OK;
}

/* The commitment_signed they lack: the updates it first held, then the
 * same commitment (S1's txids, CN-13) signed under their new nonce. */
static gz_che_err_t resend_commit(gz_che_t *e, const uint8_t vnonce[66], gz_che_out_t *out)
{
    gz_che_signed_t sg;
    gz_che_msg_t *m;
    if (e->cfg.signer.sign_other(e->cfg.signer.ctx, &e->p.other_state, e->p.other_n, NULL, 0, vnonce, &sg) != 0)
        return GZ_CHE_E_SIGNER;
    if (memcmp(sg.txid, e->p.other_txid, 32) != 0) return GZ_CHE_E_SIGNER;   /* CN-13: the same commitment */
    m = out_send(out, GZ_CHE_MSG_COMMIT);
    memcpy(m->psig, sg.psig, GZ_CHE_PSIG_LEN);
    m->n_htlc = sg.n_htlc;
    memcpy(m->htlc_sig, sg.htlc_sig, sizeof sg.htlc_sig);
    return GZ_CHE_OK;
}

/* 12.1: a refusal the host never got. The member holds this host's latest revoke_and_ack, sent after a commitment_signed
 * it says it lacks: messages arrive in order, so it read that one and refused a payment in it. If the revocation
 * acknowledged an update of the member's, the member's commitment n now holds that update, and the version signed before
 * can never verify: the host takes it back, as at the refusal. At most once for each update of the member's: the next
 * version holds it. */
static int version_overtaken(const gz_che_t *e)
{
    uint32_t i;
    if (!GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN) || !GZ_CH_RULE(GZ_CH_RULE_HOLD) || me(e) != GZ_CH_SIDE_HOST ||
        e->p.rev_seq < e->p.commit_seq || (held_live(e) && e->p.held_n != e->p.other_n))
        return 0;
    for (i = 0; i < e->p.n_upd; i++) {
        const gz_che_upd_t *u = &e->p.upd[i];
        if (u->from == GZ_CH_SIDE_MEMBER && incl(e, u, GZ_CH_SIDE_MEMBER) && !u->o_sig) return 1;
    }
    return 0;
}

static gz_che_err_t recv_reestablish(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    uint64_t nc = m->id, nr = m->amount;
    int need_rev = 0, need_commit = 0, anew;
    const int ready = e->cfg.ready_at_reest && e->p.own_n == 0 && nc == 1;   /* both at commitment 0: RULE:CH_READY_AT_0 */
    gz_che_err_t r;
    if (e->p.reest != GZ_CHE_REEST_SENT) return GZ_CHE_E_STATE;
    /* their next revocation: of our own commitment */
    if (nr > e->p.own_n) {
        /* they hold our secret for nr - 1, above anything we revoked: if it
         * is ours, we are behind (12.2) */
        uint8_t pt[33];
        if (!point_of(e, me(e), nr - 1, pt) || e->cfg.signer.check_secret(e->cfg.signer.ctx, pt, m->secret) != 0)
            return fail(e, out);
        if (GZ_CH_RULE(GZ_CH_RULE_BEHIND)) return stop(e, out, 1);
        e->p.behind = 1;   /* rule off: noted, and ignored */
    } else if (nr == e->p.own_n) {
        if (nr > 0) {
            uint8_t sec[32];
            /* fail closed when our own secret is not at hand (rev2nd197 L-5) */
            if (!own_secret(e, nr - 1, sec) || memcmp(sec, m->secret, 32) != 0) return fail(e, out);
        }
    } else if (nr + 1 == e->p.own_n) {
        need_rev = 1;
    } else {
        return stop(e, out, 0);   /* they lack revocations they had: they are behind */
    }
    /* their next commitment: the one we signed */
    if (e->p.other_revoked != GZ_CHE_NONE && nc < e->p.other_revoked + 2) return stop(e, out, 0);
    if (nc == e->p.other_n + 1) {
        memcpy(e->p.their_vnonce, m->vnonce, 66);
        e->p.have_vnonce = !e->p.waiting_revoke;
        if (e->p.waiting_revoke && !need_rev) {
            /* our commitment_signed arrived and they revoked nothing yet:
             * their revoke_and_ack is on its way after their own resend */
        }
    } else if (nc == e->p.other_n && e->p.other_n > 0) {
        /* the nonce the resent commitment_signed uses below, and the only one
         * the other side holds for n now (CN-9): a refusal of a resent update
         * (7.4) rolls n back and signs it again under it, as without the
         * reconnection; the other side has completed nothing with it (CN-8)
         * (rev285b) */
        memcpy(e->p.their_vnonce, m->vnonce, 66);
        need_commit = 1;
    } else {
        return fail(e, out);
    }
    out_save(out, 0);
    if (frozen(e)) {   /* CN-18: checked, then nothing sent again, signed or released (RULE-CH:CN18_REEST) */
        e->p.reest = 0;
        out_reset(out);
        out_save(out, 0);
        out_done(e, out);
        return GZ_CHE_OK;
    }
    anew = need_commit && !need_rev && version_overtaken(e);   /* RULE-CH:REFUSE_OVERTAKEN */
    if (ready) {
        /* channel_ready, before anything resent: its nonce is the one just sent in channel_reestablish, the only one
         * held for commitment 1 (CN-9) */
        gz_che_msg_t *rd = out_send(out, GZ_CHE_MSG_READY);
        memcpy(rd->vnonce, e->p.reest_vnonce, 66);
        if (!point_of(e, me(e), 1, rd->point)) return fail(e, out);
    }
    if (need_rev && (!need_commit || e->p.rev_seq < e->p.commit_seq)) {
        r = resend_revoke(e, out);
        if (r != GZ_CHE_OK) return fail(e, out);
        need_rev = 0;
    }
    if (need_commit) {
        uint32_t i;
        for (i = 0; i < e->p.n_upd; i++) {   /* the updates it first held, in order */
            const gz_che_upd_t *u = &e->p.upd[i];
            gz_che_msg_t *x;
            if (u->from != (uint8_t)me(e) || !u->o_sig || u->o_sig_n != e->p.other_n) continue;
            if (anew && u->kind == GZ_CHE_FULFILL) continue;   /* below, with those in no commitment */
            if (out->n + 2 >= GZ_CHE_MAX_ACT) return fail(e, out);
            x = out_send(out, u->kind == GZ_CHE_ADD       ? GZ_CHE_MSG_ADD
                              : u->kind == GZ_CHE_FULFILL ? GZ_CHE_MSG_FULFILL
                              : u->kind == GZ_CHE_FAIL    ? GZ_CHE_MSG_FAIL
                                                          : GZ_CHE_MSG_FEE);
            x->id = u->id;
            x->amount = u->amount;
            x->cltv = u->cltv;
            memcpy(x->hash, u->hash, 32);
            memcpy(x->preimage, u->preimage, 32);
        }
        if (out->n + 2 >= GZ_CHE_MAX_ACT) return fail(e, out);
        if (anew) {   /* taken back: n is signed again as any pending update is (gz_che_pending) */
            if (!take_back(e)) return fail(e, out);
            out->act[0].records |= GZ_CHE_REC_S1;
        } else {
            r = resend_commit(e, m->vnonce, out);
            if (r != GZ_CHE_OK) return fail(e, out);
            e->p.have_vnonce = 0;
        }
    }
    if (need_rev) {
        r = resend_revoke(e, out);
        if (r != GZ_CHE_OK) return fail(e, out);
    }
    {
        /* our fulfils no commitment of theirs holds: the other side forgot
         * them, and the secret is out: sent again (rev2nd197 H-1) */
        uint32_t i;
        for (i = 0; i < e->p.n_upd; i++) {
            const gz_che_upd_t *u = &e->p.upd[i];
            gz_che_msg_t *x;
            if (u->from != (uint8_t)me(e) || u->kind != GZ_CHE_FULFILL || u->o_sig) continue;
            if (out->n + 1 >= GZ_CHE_MAX_ACT) return fail(e, out);
            x = out_send(out, GZ_CHE_MSG_FULFILL);
            x->id = u->id;
            memcpy(x->preimage, u->preimage, 32);
        }
    }
    e->p.reest = ready ? GZ_CHE_REEST_READY : 0;   /* RULE:CH_READY_AWAITED */
    if (out->n == 1) out_reset(out);   /* nothing to resend: no batch */
    out_done(e, out);
    return GZ_CHE_OK;
}

static gz_che_err_t recv_close(gz_che_t *e, gz_che_out_t *out)
{
    e->p.stopped = 1;
    e->p.reest = 0;   /* a stopped channel is not re-established (12.2) */
    out_save(out, 0);
    out_done(e, out);
    return GZ_CHE_OK;
}

static gz_che_err_t recv_ready(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    if (e->cfg.ready_at_reest) {
        /* one for each re-establishment, after it, with the nonce and the point it already gave: nothing new to take */
        uint8_t pt[33];
        if (e->p.reest != GZ_CHE_REEST_READY) return GZ_CHE_E_STATE;                         /* RULE:CH_READY_ONCE */
        if (memcmp(m->vnonce, e->p.their_vnonce, 66) != 0) return GZ_CHE_E_STATE;            /* RULE:CH_READY_NONCE */
        if (!point_of(e, them(e), 1, pt) || memcmp(m->point, pt, 33) != 0) return GZ_CHE_E_STATE;   /* RULE:CH_READY_POINT */
        e->p.reest = 0;
        out_done(e, out);
        return GZ_CHE_OK;
    }
    if (e->p.other_n != 0 || e->p.have_vnonce) return GZ_CHE_E_STATE;
    memcpy(e->p.their_vnonce, m->vnonce, 66);
    e->p.have_vnonce = 1;
    out_done(e, out);
    return GZ_CHE_OK;
}

gz_che_err_t gz_che_recv(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out)
{
    gz_che_err_t r;
    if (!e || !m || !out) return GZ_CHE_E_ARG;
    out_reset(out);
    /* CN-18, 13.2: frozen, only what protects the member: the host's
     * revoke_and_ack (its old commitments stay punishable), the
     * re-establishment, and the secret of a payment the member made */
    if (frozen(e) && m->type != GZ_CHE_MSG_REVOKE && m->type != GZ_CHE_MSG_REESTABLISH &&
        m->type != GZ_CHE_MSG_FULFILL)
        return GZ_CHE_E_FROZEN;
    if (e->p.stopped && !e->p.failed && m->type == GZ_CHE_MSG_CLOSE) {   /* both sides stopped: nothing more */
        out_done(e, out);
        return GZ_CHE_OK;
    }
    if (e->p.failed || e->p.stopped) return GZ_CHE_E_STATE;
    /* between our channel_reestablish and theirs, only theirs; and, for a HOST, close_request, which a wallet
     * that stopped the channel (its own request, CH-21; a restore, D12) sends with no channel_reestablish. A
     * member still waits for the host's re-establishment first (rev421b L-1). The host that takes it has NOT
     * compared its numbers with the member's: it stops, and before it publishes or forces on that request it
     * MUST pass gz_pay_may_publish / gz_pay_may_force (safety-rule.md H22; rev421a M-5) */
    if (e->p.reest && m->type != (e->p.reest == GZ_CHE_REEST_READY ? GZ_CHE_MSG_READY : GZ_CHE_MSG_REESTABLISH) &&
        !(m->type == GZ_CHE_MSG_CLOSE && me(e) == GZ_CH_SIDE_HOST)) return GZ_CHE_E_STATE;   /* RULE-CH:CLOSE_WITHOUT_REEST */
    switch (m->type) {
    case GZ_CHE_MSG_OPEN: r = recv_open(e, m, out); break;
    case GZ_CHE_MSG_READY: r = recv_ready(e, m, out); break;
    case GZ_CHE_MSG_ADD: r = recv_add(e, m, out); break;
    case GZ_CHE_MSG_COMMIT: r = recv_commit(e, m, out); break;
    case GZ_CHE_MSG_REVOKE: r = recv_revoke(e, m, out); break;
    case GZ_CHE_MSG_FULFILL: r = recv_fulfill(e, m, out); break;
    case GZ_CHE_MSG_FAIL: r = recv_fail(e, m, out); break;
    case GZ_CHE_MSG_FEE: r = recv_fee(e, m, out); break;
    case GZ_CHE_MSG_REFUSED: r = recv_refused(e, m, out); break;
    case GZ_CHE_MSG_REESTABLISH: r = recv_reestablish(e, m, out); break;
    case GZ_CHE_MSG_CLOSE: r = recv_close(e, out); break;
    case GZ_CHE_MSG_ACCEPT: r = recv_accept(e, m, out); break;
    case GZ_CHE_MSG_CREATED: r = recv_created(e, m, out); break;
    case GZ_CHE_MSG_SIGNED: r = recv_signed(e, m, out); break;
    default: r = GZ_CHE_E_ARG; break;
    }
    scratch_clear(e);
    return r;
}

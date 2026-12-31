/* The host's recovery in a design-2 solo tree, first part (exit_hostrec.h;
 * docs/design-2026-12/HOST-RECOVERY.md). Built on tentative owner decisions
 * (2026-12-07). */
#include "gazpacho/exit_hostrec.h"
#include "gazpacho/autospend.h"
#include "gazpacho/envelope.h"
#include "gazpacho/feecap.h"
#include <string.h>

static const uint8_t P2A[4] = { 0x51, 0x02, 0x4e, 0x73 };

/* ---- transactions --------------------------------------------------------- */

/* A one-input version-3 transaction without its witness, spending `op`, its
 * last output the 240-sat keyless anchor: its outputs' sum, or 0. */
static uint64_t shape(const uint8_t *bare, size_t len, const uint8_t op_txid[32], uint32_t op_vout, gz_tx_info_t *info)
{
    const uint8_t *op, *sc;
    size_t sl;
    uint32_t seq;
    uint64_t v = 0, sum = 0;
    if (!gz_tx_parse(bare, len, info) || info->version != GZ_TREE_TX_VERSION || info->n_in != 1 || info->n_out < 2 ||
        info->locktime != 0)
        return 0;
    if (!gz_tx_input(bare, len, info, 0, &op, &sl, &seq) || sl != 0 || memcmp(op, op_txid, 32) != 0) return 0;
    for (int i = 0; i < 4; i++)
        if (op[32 + i] != (uint8_t)(op_vout >> (8 * i))) return 0;
    for (size_t i = 0; i < info->n_out; i++) {
        if (!gz_tx_output(bare, len, info, i, &v, &sc, &sl) || v > UINT64_MAX - sum) return 0;
        sum += v;
    }
    return v == GZ_TREE_ANCHOR_SAT && sl == 4 && memcmp(sc, P2A, 4) == 0 ? sum : 0;
}

/* The size of a transaction with one 64-byte key-path signature. */
static uint32_t signed_vsize(size_t bare) { return (uint32_t)((4u * bare + 68u + 3u) / 4u); }

/* ---- the plan --------------------------------------------------------------- */

static gz_xhr_err_t plan_node(const gz_tree_t *t, uint16_t i, const uint8_t sig[64], gz_xhr_node_t *d)
{
    const gz_tree_node_t *s = &t->node[i];
    gz_tx_info_t info;
    uint8_t id[32];
    uint64_t sum;
    size_t ul = s->tx_len, at = 0;
    if (s->parent >= (int32_t)i || (s->parent < 0) != (i == 0) || ul < 10 || ul > GZ_TREE_MAX_TX) return GZ_XHR_E_TREE;
    if (i > 0 && (memcmp(t->node[s->parent].txid, s->spent_txid, 32) != 0 || s->spent_vout != s->parent_vout))
        return GZ_XHR_E_TREE;
    sum = shape(s->tx, ul, s->spent_txid, s->spent_vout, &info);
    gz_tx_txid(s->tx, ul, id);
    if (sum == 0 || sum > s->spent_amount || memcmp(id, s->txid, 32) != 0) return GZ_XHR_E_TREE;
    d->parent = s->parent;
    d->in_vout = s->spent_vout;
    memcpy(d->txid, id, 32);
    d->anchor_vout = (uint32_t)info.n_out - 1u;
    d->in_amount = s->spent_amount;
    d->fee = s->spent_amount - sum;
    d->vsize = signed_vsize(ul);
    memcpy(d->tx, s->tx, 4); at = 4;
    d->tx[at++] = 0; d->tx[at++] = 1;
    memcpy(d->tx + at, s->tx + 4, ul - 8); at += ul - 8;
    d->tx[at++] = 1; d->tx[at++] = 64;
    memcpy(d->tx + at, sig, 64); at += 64;
    memcpy(d->tx + at, s->tx + ul - 4, 4); at += 4;
    d->len = (uint16_t)at;
    return GZ_XHR_OK;
}

/* Every shared output's payout: one each, spending it, at one lock time. */
static int plan_payouts(const gz_payouts_t *ps, const uint8_t (*scripts)[34], uint8_t *buf, size_t cap, gz_xhr_plan_t *out)
{
    static const uint8_t none[32] = { 0 };
    uint8_t hash[32];
    size_t len;
    if (ps->n_members != out->n || ps->n != out->n_nodes + out->n) return 0;
    for (uint32_t i = 0; i < ps->n; i++) {
        const gz_payout_t *p = &ps->p[i];
        const uint8_t *spent = NULL;
        uint8_t *slot = NULL;
        if (p->kind == GZ_PAYOUT_DISTRIBUTION) {
            slot = out->node[0].payout; spent = p->spent_txid;
        } else if (p->kind == GZ_PAYOUT_CHANNEL && p->first < out->n) {
            const gz_xhr_seat_t *s = &out->seat[p->first];
            if (p->vout == s->vout) { slot = out->seat[p->first].payout; spent = out->node[s->node].txid; }
        } else if (p->kind == GZ_PAYOUT_TREE) {
            for (uint32_t j = 1; j < out->n_nodes; j++)
                if (out->node[j].parent == p->node && out->node[j].in_vout == p->vout) {
                    slot = out->node[j].payout; spent = out->node[p->node].txid;
                }
        }
        if (!slot || memcmp(slot, none, 32) != 0 || memcmp(spent, p->spent_txid, 32) != 0 ||
            gz_payout_tx(ps, p, scripts, buf, cap, &len, slot, hash) != GZ_PAYOUT_OK)
            return 0;
    }
    return 1;                                                      /* as many payouts as outputs, none twice */
}

static gz_xhr_err_t plan_fill(const uint8_t scope[32], const gz_tree_t *t, const uint8_t (*sigs)[64],
                              const gz_payouts_t *ps, const uint8_t (*scripts)[34], uint8_t *buf, size_t cap,
                              uint32_t wind_down, const gz_xf_consts_t *k,
                              int (*verify)(void *, const uint8_t *, size_t, uint64_t, const uint8_t[34]),
                              void *verify_ctx, gz_xhr_plan_t *out)
{
    uint32_t end_height = ps->end_height;
    if (t->leaf_form != GZ_TREE_LEAF_FORM_SOLO) return GZ_XHR_E_FORM;
    if (t->n_members == 0 || t->n_members > GZ_TREE_MAX_MEMBERS || t->n_nodes == 0 || t->n_nodes > GZ_TREE_MAX_NODES)
        return GZ_XHR_E_ARGUMENT;
    memcpy(out->scope, scope, 32);
    out->end_height = end_height;
    out->wind_down = wind_down;
    out->k = *k;
    out->k.S_spare = 0;
    out->n = t->n_members;
    out->n_nodes = t->n_nodes;
    for (uint16_t i = 0; i < t->n_nodes; i++) {
        gz_xhr_err_t e = plan_node(t, i, sigs[i], &out->node[i]);
        if (e != GZ_XHR_OK) return e;
        if (verify(verify_ctx, out->node[i].tx, out->node[i].len, t->node[i].spent_amount, t->node[i].spent_script) != 1)
            return GZ_XHR_E_SIGNATURE;
    }
    for (uint32_t m = 0; m < t->n_members; m++) {
        gz_xhr_seat_t *s = &out->seat[m];
        uint32_t na, sb, fb, sc;
        uint16_t at = t->leaf_state[m];
        if (at >= t->n_nodes || t->chan_vout[m] >= t->node[at].n_out || t->node[at].n_out > GZ_TREE_MAX_OUTPUTS ||
            t->node[at].out_kind[t->chan_vout[m]] != GZ_OUT_CHANNEL)
            return GZ_XHR_E_TREE;
        s->node = at;
        s->vout = t->chan_vout[m];
        s->capacity = t->node[at].out_amount[s->vout];
        for (uint32_t j = 0; j < m; j++)
            if (out->seat[j].node == s->node && out->seat[j].vout == s->vout) return GZ_XHR_E_TREE;
        for (int32_t i = at; i >= 0; i = out->node[i].parent)
            if (++s->depth > GZ_TREE_MAX_DEPTH) return GZ_XHR_E_TREE;
        if (gz_xf_dates(end_height, s->depth, &out->k, &na, &sb, &fb, &sc) != GZ_XF_OK || wind_down == 0 || wind_down > fb)
            return GZ_XHR_E_DATES;
    }
    return plan_payouts(ps, scripts, buf, cap, out) ? GZ_XHR_OK : GZ_XHR_E_PAYOUTS;
}

gz_xhr_err_t gz_xhr_plan(const uint8_t scope[32], const gz_tree_t *t, const uint8_t (*sigs)[64], const gz_payouts_t *ps,
                         const uint8_t (*scripts)[34], uint8_t *buf, size_t cap, uint32_t wind_down, const gz_xf_consts_t *k,
                         int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount,
                                       const uint8_t script[34]),
                         void *verify_ctx, gz_xhr_plan_t *out)
{
    gz_xhr_err_t e;
    if (!out) return GZ_XHR_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (!scope || !t || !sigs || !ps || !scripts || !buf || !k || !verify) return GZ_XHR_E_ARGUMENT;
    e = plan_fill(scope, t, sigs, ps, scripts, buf, cap, wind_down, k, verify, verify_ctx, out);
    if (e != GZ_XHR_OK) memset(out, 0, sizeof *out);
    return e;
}

/* ---- reading the view ------------------------------------------------------- */

static int view_ok(const gz_xhr_t *x, const gz_xhr_view_t *v)
{
    return x && x->p && x->p->n && v && v->in && v->out && v->chan;
}

/* The path of member m, root first; how many. */
static uint32_t path_of(const gz_xhr_plan_t *p, uint32_t m, uint16_t path[GZ_TREE_MAX_DEPTH])
{
    uint32_t n = p->seat[m].depth, i = n;
    for (int32_t at = p->seat[m].node; at >= 0 && i > 0; at = p->node[at].parent) path[--i] = (uint16_t)at;
    return n;
}

static int confirmed(const gz_xhr_t *x, const gz_xhr_view_t *v, uint16_t node)
{
    return v->in[node].height != 0 && memcmp(v->in[node].txid, x->p->node[node].txid, 32) == 0;
}

/* How many steps of m's path, from the root, the view shows confirmed. */
static uint32_t steps_done(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m)
{
    uint16_t path[GZ_TREE_MAX_DEPTH];
    uint32_t n = path_of(x->p, m, path), i = 0;
    while (i < n && confirmed(x, v, path[i])) i++;
    return i;
}

/* The source's own count, and only of a source that says it is at the tip. */
static int deep(const gz_xhr_view_t *v, const gz_xhr_spend_t *s)
{
    return v->synced && s->height != 0 && s->conf >= GZ_XHR_FINAL_DEPTH;
}

uint32_t gz_xhr_force_by(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m)
{
    uint32_t na, sb, fb, sc;
    if (!view_ok(x, v) || m >= x->p->n) return 0;
    if (gz_xf_dates(x->p->end_height, (uint8_t)(x->p->seat[m].depth - steps_done(x, v, m)), &x->p->k, &na, &sb, &fb, &sc)
        != GZ_XF_OK)
        return 0;
    return fb;
}

int gz_xhr_where(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m, gz_xhr_where_t *out)
{
    uint16_t path[GZ_TREE_MAX_DEPTH];
    const gz_xhr_chan_t *c;
    const gz_xhr_spend_t *s;
    uint32_t n, i;
    if (out) memset(out, 0, sizeof *out);
    if (!out || !view_ok(x, v) || m >= x->p->n) return 0;
    n = path_of(x->p, m, path);
    i = steps_done(x, v, m);
    s = i < n ? &v->in[path[i]] : &v->out[m];
    if (s->height == 0) return 1;                                  /* still in the tree */
    out->height = s->height;
    out->final = (uint8_t)deep(v, s);
    if (i == n) {
        c = &v->chan[m];
        int journal = c->present && memcmp(s->txid, c->own_txid, 32) == 0;
        if (journal || (x->m[m].chosen && memcmp(s->txid, x->m[m].chosen_txid, 32) == 0)) {
            out->place = GZ_XHR_AT_LOCAL;
            memcpy(out->txid, s->txid, 32);
            if (journal) {
                out->payments = c->n_payments;
                out->vout = c->local_vout;
                out->value = c->local_value;
                out->spend_from = s->height + c->local_delay;
            }
            return 1;
        }
        /* A member with no balance has the same commitment, byte for byte, at every number: known as the latest and as
         * a revoked one, it is the latest. */
        for (uint32_t k = 0; k < c->n_theirs && k < GZ_XHR_MAX_THEIRS; k++)
            if (memcmp(s->txid, c->theirs[k].txid, 32) == 0 && out->place != GZ_XHR_AT_REMOTE) {
                out->place = c->theirs[k].revoked ? GZ_XHR_AT_OLD : GZ_XHR_AT_REMOTE;
                memcpy(out->txid, s->txid, 32);
                out->vout = c->theirs[k].vout;
                out->value = c->theirs[k].value;
                out->payments = c->theirs[k].n_payments;
                out->spend_from = s->height + 1u;                  /* its script asks for one block */
            }
        if (out->place != GZ_XHR_AT_TREE) return 1;
    }
    out->place = memcmp(s->txid, i < n ? x->p->node[path[i]].payout : x->p->seat[m].payout, 32) == 0 ? GZ_XHR_AT_PAYOUT
                 : i == 0 ? GZ_XHR_AT_CLOSED : GZ_XHR_AT_UNKNOWN;
    return 1;
}

/* May the journal's commitment of member m be published? Asked again before
 * every send. `stopped` is not judged here. */
static gz_xhr_why_t judge(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m, uint64_t *fee, uint32_t *vsize,
                          uint32_t *anchor)
{
    const gz_xhr_chan_t *c = &v->chan[m];
    const gz_xhr_seat_t *s = &x->p->seat[m];
    const gz_xhr_member_t *st = &x->m[m];
    uint8_t bare[GZ_XHR_MAX_COMMIT], id[32];
    const uint8_t *sc;
    gz_tx_info_t info;
    size_t bl, sl;
    uint64_t sum, value;
    int wit;
    if (!c->present) return GZ_XHR_WHY_NO_COMMIT;
    if (c->behind || !c->may_publish) return GZ_XHR_WHY_BEHIND;
    if (c->own_n < c->secrets_below) return GZ_XHR_WHY_REVOKED;
    if (st->chosen && (c->own_n < st->chosen_n ||
                       (c->own_n == st->chosen_n && memcmp(c->own_txid, st->chosen_txid, 32) != 0)))
        return GZ_XHR_WHY_ROLLED_BACK;
    if (!c->tx || c->len > GZ_XHR_MAX_COMMIT || !gz_xe_strip_witness(c->tx, c->len, bare, sizeof bare, &bl, &wit) || !wit)
        return GZ_XHR_WHY_NO_COMMIT;
    sum = shape(bare, bl, x->p->node[s->node].txid, s->vout, &info);
    gz_tx_txid(bare, bl, id);
    if (sum == 0 || sum > s->capacity || memcmp(id, c->own_txid, 32) != 0) return GZ_XHR_WHY_NO_COMMIT;
    if (c->local_delay == 0 || c->local_delay > 0xffffu || c->balance > s->capacity ||
        c->local_vout >= info.n_out - 1u || !gz_tx_output(bare, bl, &info, c->local_vout, &value, &sc, &sl) ||
        value != c->local_value)
        return GZ_XHR_WHY_NO_COMMIT;
    *fee = s->capacity - sum;
    *vsize = signed_vsize(bl);
    *anchor = (uint32_t)info.n_out - 1u;
    return GZ_XHR_WHY_NONE;
}

static gz_xhr_why_t judged(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m)
{
    uint64_t fee;
    uint32_t vs, an;
    return judge(x, v, m, &fee, &vs, &an);
}

/* ---- deciding ----------------------------------------------------------------- */

/* The height the notice's lead counts from. */
static uint32_t lead_from(const gz_xhr_member_t *s) { return s->noticed_low ? s->noticed_low : s->noticed_at; }

/* T_dl fell below the notice's height: one of the two is wrong, and the next T_dl that differs tells which. Back at the
 * notice's height, the low one was: the lead counts from the notice still, and a low word shortens nothing. Between the
 * two, the notice's was too high: the lead counts from the lower one, and a high word costs no start. The member is told
 * the right dates again. Returns whether anything changed. */
static int settle_notice(gz_xhr_member_t *s, uint32_t now, uint8_t *told)
{
    if (!s->noticed_low ? now >= s->noticed_at : now == s->noticed_low) return 0;
    if (!s->noticed_low || now < s->noticed_low) {
        s->noticed_low = now;
        *told = 0;
    } else if (now < s->noticed_at) {
        s->noticed_at = s->noticed_low;
        s->noticed_low = 0;
    } else {
        s->noticed_low = 0;
        *told = 0;
    }
    return 1;
}

/* What the host stands to lose with member m, as the view shows it now (H20). */
static int losing(const gz_xhr_view_t *v, const gz_xhr_member_t *s, const gz_xhr_where_t *w, uint32_t by)
{
    return (!s->started_at && v->t_dl > by && w->place == GZ_XHR_AT_TREE) || (w->place == GZ_XHR_AT_PAYOUT && w->final);
}

/* The changes to the saved half that are due; each marks it dirty. Every date is judged by T_dl (exit.md 4.6), and
 * without it none is. A silent source delays no start; only a loss waits for one that is at the tip. */
static void decide(gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m)
{
    const gz_xhr_plan_t *p = x->p;
    const gz_xhr_chan_t *c = &v->chan[m];
    gz_xhr_member_t *s = &x->m[m];
    gz_xhr_where_t w;
    uint32_t lead = p->k.notice_lead + GZ_XHR_NOTICE_EARLY, by = gz_xhr_force_by(x, v, m);
    (void)gz_xhr_where(x, v, m, &w);
    if (v->t_dl != 0 && v->funding_height != 0) {
        if (!w.final && !s->started_at && v->t_dl <= by && (v->synced || w.place == GZ_XHR_AT_TREE)) {
            if (!s->noticed_at && (c->now || v->t_dl >= (p->wind_down > lead ? p->wind_down - lead : 0u))) {
                s->noticed_at = v->t_dl;
                x->dirty = 1;
            }
            /* saved, but never told (cut off between the two): the lead starts when the member is told */
            if (s->noticed_at && !s->told && !x->told[m] && v->t_dl != s->noticed_at) {
                s->noticed_at = v->t_dl;
                s->noticed_low = 0;
                x->dirty = 1;
            }
            if (s->noticed_at && settle_notice(s, v->t_dl, &x->told[m])) x->dirty = 1;
            if (s->noticed_at &&
                (c->now || (v->t_dl >= p->wind_down && v->t_dl - lead_from(s) >= p->k.notice_lead)) &&
                judged(x, v, m) == GZ_XHR_WHY_NONE) {
                s->started_at = v->t_dl;
                x->dirty = 1;
            }
        }
        /* a loss is taken back when the start was not missed after all (a height that was too far), or the host has its
         * part another way; while a payout is on chain it stands */
        if (v->synced && !s->loss_at && losing(v, s, &w, by)) {
            s->loss_at = v->t_dl;
            s->loss_void = 0;
            x->loss_told[m] = 0;
            x->dirty = 1;
        } else if (v->synced && s->loss_at && !losing(v, s, &w, by) && w.place != GZ_XHR_AT_PAYOUT &&
                   w.place != GZ_XHR_AT_UNKNOWN) {
            s->loss_at = 0;
            s->loss_void = 1;
            x->void_told[m] = 0;
            x->dirty = 1;
        }
    }
    /* the commitment's turn: every tree step confirmed, the channel stopped */
    if (s->started_at && !w.final && c->stopped && steps_done(x, v, m) == p->seat[m].depth &&
        (!s->chosen || c->own_n > s->chosen_n) && judged(x, v, m) == GZ_XHR_WHY_NONE) {
        s->chosen = 1;
        s->chosen_n = c->own_n;
        memcpy(s->chosen_txid, c->own_txid, 32);
        x->dirty = 1;
    }
}

/* ---- acting --------------------------------------------------------------------- */

/* A SEND: `since` is the height from which it could have been in a block. */
static void send_act(const gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m, int32_t node, const uint8_t *tx, size_t len,
                     const uint8_t txid[32], uint32_t anchor, uint64_t fee, uint32_t vsize, uint32_t since, int done,
                     gz_xhr_act_t *a)
{
    uint64_t want;
    if (since < x->m[m].started_at && x->m[m].started_at <= v->tip) since = x->m[m].started_at;
    a->kind = GZ_XHR_SEND;
    a->member = m;
    a->node = node;
    a->tx = tx;
    a->len = len;
    memcpy(a->txid, txid, 32);
    a->fee = fee;
    a->vsize = vsize;
    /* D-hostrec-7: the keyless child only when the step's own rate is not enough, or it is a block late */
    if (v->estimate > fee * 1000u / vsize || (!done && v->tip > since)) {
        gz_xe_anchor_child(txid, anchor, a->child);
        a->child_len = GZ_XE_CHILD_LEN;
        a->fee += GZ_TREE_ANCHOR_SAT;
        a->vsize += GZ_XE_CHILD_LEN;
    }
    want = v->estimate > UINT64_MAX / a->vsize ? UINT64_MAX : v->estimate * a->vsize / 1000u;
    a->short_sat = want > a->fee ? want - a->fee : 0;
    a->over_cap = gz_fc_judge_fixed(a->fee, gz_fc_cap(v->fee_cap)) != GZ_FC_WITHIN;
}

/* The next send for member m: its path from the root, every step until the
 * first the view shows unconfirmed (one level at a time, TRUC), then its
 * commitment. A step reported confirmed is sent again all the same. */
static int next_send(gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m, gz_xhr_act_t *a)
{
    GZ_AX_LABEL(TREE);
    GZ_AX_LABEL(HOST_COMMIT);
    const gz_xhr_plan_t *p = x->p;
    const gz_xhr_chan_t *c = &v->chan[m];
    uint16_t path[GZ_TREE_MAX_DEPTH];
    uint32_t n = path_of(p, m, path), done = steps_done(x, v, m), vsize, anchor;
    uint64_t fee;
    for (uint32_t i = 0; i < n && i <= done; i++) {
        const gz_xhr_node_t *d = &p->node[path[i]];
        if (x->node_sent[path[i]]) continue;
        x->node_sent[path[i]] = 1;
        send_act(x, v, m, path[i], d->tx, d->len, d->txid, d->anchor_vout, d->fee, d->vsize,
                 i ? v->in[path[i - 1u]].height : 0, i < done, a);
        return 1;
    }
    if (done < n || x->chan_sent[m] || !c->stopped || !x->m[m].chosen ||
        judge(x, v, m, &fee, &vsize, &anchor) != GZ_XHR_WHY_NONE || c->own_n != x->m[m].chosen_n)
        return 0;
    x->chan_sent[m] = 1;
    send_act(x, v, m, -1, c->tx, c->len, c->own_txid, anchor, fee, vsize, v->in[path[n - 1u]].height,
             v->out[m].height != 0, a);
    return 1;
}

static int next_for(gz_xhr_t *x, const gz_xhr_view_t *v, uint32_t m, gz_xhr_act_t *a)
{
    const gz_xhr_plan_t *p = x->p;
    const gz_xhr_chan_t *c = &v->chan[m];
    const gz_xhr_member_t *s = &x->m[m];
    gz_xhr_where_t w;
    gz_xhr_why_t why;
    (void)gz_xhr_where(x, v, m, &w);
    a->member = m;
    if (s->started_at && !w.final) {
        if (!c->stopped && !x->stop_asked[m]) {
            x->stop_asked[m] = 1;
            a->kind = GZ_XHR_STOP;
            return 1;
        }
        if (next_send(x, v, m, a)) return 1;
    }
    if (s->noticed_at && !x->told[m] && !w.final && v->t_dl != 0 &&
        (s->started_at ? c->now : v->t_dl <= gz_xhr_force_by(x, v, m))) {
        uint32_t by = gz_xhr_force_by(x, v, m), from = lead_from(s);
        x->told[m] = 1;
        if (!c->now) from = from + p->k.notice_lead > p->wind_down ? from + p->k.notice_lead : p->wind_down;
        a->kind = GZ_XHR_NOTICE;
        a->force_from = from < by ? from : by;
        a->force_by = by;
        a->why_notice = c->now ? GZ_XF_WHY_CHANNEL_FAILED : GZ_XF_WHY_END_OF_LIFE;
        return 1;
    }
    if (s->loss_at && !x->loss_told[m]) {
        x->loss_told[m] = 1;
        a->kind = GZ_XHR_LOSS;
        a->capacity = p->seat[m].capacity;
        a->balance = c->present && c->balance <= a->capacity ? c->balance : 0;
        a->height = s->loss_at;
        return 1;
    }
    if (s->loss_void && !x->void_told[m]) {
        x->void_told[m] = 1;
        a->kind = GZ_XHR_LOSS_VOID;
        return 1;
    }
    /* what a member published, or an unknown spend, is told at least once in every run, however deep it is */
    if (x->alerted[m] || (w.final && x->deep_told[m])) return 0;
    why = w.place == GZ_XHR_AT_OLD ? GZ_XHR_WHY_OLD_STATE :
          w.place == GZ_XHR_AT_UNKNOWN ? GZ_XHR_WHY_UNKNOWN_SPEND :
          w.place == GZ_XHR_AT_TREE && v->funding_height != 0 ? judged(x, v, m) : GZ_XHR_WHY_NONE;
    if (why == GZ_XHR_WHY_NONE && w.place == GZ_XHR_AT_TREE && v->t_dl == 0 && !s->started_at) why = GZ_XHR_WHY_NO_DATE;
    if (why == GZ_XHR_WHY_NONE) return 0;
    x->alerted[m] = 1;
    x->deep_told[m] = (uint8_t)(w.place != GZ_XHR_AT_TREE);
    a->kind = GZ_XHR_ALERT;
    a->why = why;
    return 1;
}

gz_xhr_err_t gz_xhr_init(gz_xhr_t *x, const gz_xhr_plan_t *p)
{
    if (!x) return GZ_XHR_E_ARGUMENT;
    memset(x, 0, sizeof *x);
    if (!p || p->n == 0 || p->n > GZ_TREE_MAX_MEMBERS) return GZ_XHR_E_ARGUMENT;
    x->p = p;
    x->dirty = 1;                                                  /* the record exists before anything is sent */
    return GZ_XHR_OK;
}

void gz_xhr_round(gz_xhr_t *x)
{
    if (!x) return;
    memset(x->node_sent, 0, sizeof x->node_sent);
    memset(x->chan_sent, 0, sizeof x->chan_sent);
    memset(x->stop_asked, 0, sizeof x->stop_asked);
    memset(x->alerted, 0, sizeof x->alerted);
}

void gz_xhr_saved(gz_xhr_t *x)
{
    if (x) x->dirty = 0;
}

gz_xhr_kind_t gz_xhr_next(gz_xhr_t *x, const gz_xhr_view_t *v, gz_xhr_act_t *act)
{
    if (act) memset(act, 0, sizeof *act);
    if (!act || !view_ok(x, v)) return GZ_XHR_NONE;
    if (!x->dirty)
        for (uint32_t m = 0; m < x->p->n; m++) decide(x, v, m);
    if (x->dirty) return act->kind = GZ_XHR_SAVE;                  /* saved before sent */
    for (uint32_t m = 0; m < x->p->n; m++)
        if (next_for(x, v, m, act)) return act->kind;
    /* what this round told is told: saved, so that a start may count on it */
    for (uint32_t m = 0; m < x->p->n; m++) {
        gz_xhr_member_t *s = &x->m[m];
        if (s->noticed_at && x->told[m] && !s->told) { s->told = 1; x->dirty = 1; }
        if (s->loss_void && x->void_told[m]) { s->loss_void = 0; x->dirty = 1; }
    }
    if (x->dirty) return act->kind = GZ_XHR_SAVE;
    return GZ_XHR_NONE;
}

/* ---- the record -------------------------------------------------------------- */

static int put(uint8_t *buf, size_t cap, size_t *at, uint64_t type, const uint8_t *v, size_t len)
{
    return gz_rec_put(buf, cap, at, type, v, len) == GZ_OK;
}

static void put_member(const gz_xhr_member_t *s, uint8_t q[GZ_XHR_MEMBER_LEN])
{
    gz_put_u32(q, s->noticed_at);
    gz_put_u32(q + 4, s->noticed_low);
    gz_put_u32(q + 8, s->started_at);
    gz_put_u32(q + 12, s->loss_at);
    q[16] = s->told;
    q[17] = s->loss_void;
    q[18] = s->chosen;
    gz_put_u64(q + 19, s->chosen_n);
    memcpy(q + 27, s->chosen_txid, 32);
}

size_t gz_xhr_encode(const gz_xhr_t *x, uint8_t *buf, size_t cap)
{
    uint8_t v[16], hdr[10];
    size_t at = 0, h = 1, len;
    if (!x || !x->p || !buf) return 0;
    if (!put(buf, cap, &at, 0, x->p->scope, 32)) return 0;
    gz_put_u32(v, x->p->end_height);
    if (!put(buf, cap, &at, 2, v, 4)) return 0;
    gz_put_u32(v, x->p->wind_down);
    if (!put(buf, cap, &at, 4, v, 4)) return 0;
    gz_put_u32(v, x->p->k.B); gz_put_u32(v + 4, x->p->k.A);
    gz_put_u32(v + 8, x->p->k.M_host); gz_put_u32(v + 12, x->p->k.notice_lead);
    if (!put(buf, cap, &at, 6, v, 16)) return 0;
    len = (size_t)x->p->n * GZ_XHR_MEMBER_LEN;
    hdr[0] = 8;
    h += gz_bigsize_put(len, hdr + 1);
    if (at > cap || cap - at < h + len) return 0;
    memcpy(buf + at, hdr, h);
    at += h;
    for (uint32_t m = 0; m < x->p->n; m++, at += GZ_XHR_MEMBER_LEN) put_member(&x->m[m], buf + at);
    return at;
}

/* The members of a record, each possible. */
static int get_members(gz_xhr_t *x, const uint8_t *q)
{
    static const uint8_t zero[32] = { 0 };
    for (uint32_t m = 0; m < x->p->n; m++, q += GZ_XHR_MEMBER_LEN) {
        gz_xhr_member_t *s = &x->m[m];
        s->noticed_at = gz_get_u32(q);
        s->noticed_low = gz_get_u32(q + 4);
        s->started_at = gz_get_u32(q + 8);
        s->loss_at = gz_get_u32(q + 12);
        s->told = q[16];
        s->loss_void = q[17];
        s->chosen = q[18];
        s->chosen_n = gz_get_u64(q + 19);
        memcpy(s->chosen_txid, q + 27, 32);
        if (s->chosen > 1 || s->told > 1 || s->loss_void > 1 || (s->loss_void && s->loss_at) ||
            (s->noticed_low && s->noticed_low >= s->noticed_at) || (s->told && !s->noticed_at) ||
            (s->started_at && (!s->noticed_at || lead_from(s) > s->started_at)) ||
            (s->chosen ? !s->started_at : s->chosen_n != 0 || memcmp(s->chosen_txid, zero, 32) != 0))
            return 0;
    }
    return 1;
}

gz_xhr_err_t gz_xhr_restore(gz_xhr_t *x, const gz_xhr_plan_t *p, const uint8_t *bytes, size_t len)
{
    /* everything but the members must be, byte for byte, what this plan writes */
    gz_xhr_err_t e = gz_xhr_init(x, p);
    uint8_t head[128], v[16], hdr[10];
    size_t at = 0, h = 1, body;
    if (e != GZ_XHR_OK) return e;
    memset(head, 0, sizeof head);
    body = (size_t)p->n * GZ_XHR_MEMBER_LEN;
    gz_put_u32(v, p->end_height);
    (void)put(head, sizeof head, &at, 0, p->scope, 32);
    (void)put(head, sizeof head, &at, 2, v, 4);
    gz_put_u32(v, p->wind_down);
    (void)put(head, sizeof head, &at, 4, v, 4);
    gz_put_u32(v, p->k.B); gz_put_u32(v + 4, p->k.A); gz_put_u32(v + 8, p->k.M_host); gz_put_u32(v + 12, p->k.notice_lead);
    (void)put(head, sizeof head, &at, 6, v, 16);
    hdr[0] = 8;
    h += gz_bigsize_put(body, hdr + 1);
    memcpy(head + at, hdr, h);
    at += h;
    if (!bytes || len != at + body || memcmp(bytes, head, at) != 0 || !get_members(x, bytes + at)) {
        memset(x, 0, sizeof *x);
        return GZ_XHR_E_RECORD;
    }
    x->dirty = 0;
    return GZ_XHR_OK;
}

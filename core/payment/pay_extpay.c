/* Slice 5 piece 3: the payment engine's payments to and from the wider
 * network (spec/payment.md Part 2, sections 18 to 25; spec/host-node.md;
 * gazpacho/payment_ext.h). The host pays out through its node on a member's
 * quoted payment (PW-8, PW-9, P8, P9) and takes public payments for a
 * member through a hold invoice (PW-12, PW-14, PW-16, P10 to P12); the
 * member pays with a signed quote (PW-4 to PW-7, P2) and asks for and checks
 * a hold invoice (PW-11, PW-13, P1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * The node is called only through gazpacho/host_node.h, and only once the
 * record that guards the call is saved: a record made in a call is acted on
 * at the next call (the caller runs every SAVE of a call before it calls
 * again). */
#include "pay_internal.h"
#include "gazpacho/payment_ext.h"

/* ---- helpers ---- */

static size_t str_len(const char *s, size_t cap)
{
    size_t n = 0;
    while (n < cap && s[n]) n++;
    return n;
}

static int net_eq(const char *a, const char *b)
{
    size_t i;
    for (i = 0; i < GZ_HN_NETWORK_LEN; i++) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

/* Δ_ext = A + (B − 1) + M_host + K_node (PW-14, PW-D5), plus D (CE-1,
 * CLAIM-SAFETY 1.4): the host's HTLC-timeout toward the member waits D
 * blocks after its commitment, so the member may claim that much later and
 * the host must still settle upstream before the node cancels. 0 for a claim
 * delay the channel refuses: the caller fails closed. */
static uint32_t delta_ext(const gz_pay_t *p, const gz_pay_chan_t *c)
{
    uint32_t d = c->e ? gz_ch_claim_delay(c->e->cfg.base.claim_delay) : 0;
    if (d == 0) return 0;
    return c->A + (c->B ? c->B - 1u : 0u) + c->M_host + p->cfg.K_node + d;
}

static int host_ready(const gz_pay_t *p)
{
    return p->cfg.role == GZ_CH_SIDE_HOST && p->cfg.node && !p->p.h22_stale;
}

/* A design-2 channel past the gate whose engine is usable (PW-8 step 1a,
 * PW-12 step 1) */
static int chan_ok(const gz_pay_chan_t *c)
{
    return c->e && c->design2 && c->e->cfg.gate_passed && !c->e->p.failed && !c->e->p.stopped && !gz_che_frozen(c->e);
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

static void act(gz_pay_out_t *out, uint8_t kind, uint32_t ch)
{
    gz_pay_act_t *a;
    if (out->n == GZ_PAY_MAX_ACT) return;
    a = &out->act[out->n++];
    memset(a, 0, sizeof *a);
    a->kind = kind;
    a->ch = ch;
}

/* go_on_chain_by(h) at the member's depth and M_host (PM-13) */
static uint64_t go_on_chain_by(const gz_pay_chan_t *c, uint32_t h)
{
    uint32_t d = gz_pay_final_delta(c->n, c->A, c->B, c->M_host);
    return h > d ? (uint64_t)h - d : 0u;
}

static gz_pay_ext_t *ext_by_hash(gz_pay_t *p, const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_EXT; i++)
        if (p->p.ext[i].used && memcmp(p->p.ext[i].q.payment_hash, hash, 32) == 0) return &p->p.ext[i];
    return NULL;
}

static gz_pay_ext_t *ext_by_in(gz_pay_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_EXT; i++)
        if (p->p.ext[i].used && !p->p.ext[i].resolved && p->p.ext[i].ch == ch && p->p.ext[i].id == id)
            return &p->p.ext[i];
    return NULL;
}

static int quote_used(const gz_pay_t *p, const uint8_t quote_id[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_EXT; i++)
        if (p->p.ext[i].used && memcmp(p->p.ext[i].q.quote_id, quote_id, 32) == 0) return 1;
    return 0;
}

static gz_pay_quote_t *quote_find(gz_pay_t *p, const uint8_t quote_id[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_QUOTE; i++)
        if (p->p.quote[i].used && pay_ct_eq(p->p.quote[i].q.quote_id, quote_id, 32)) return &p->p.quote[i];
    return NULL;
}

static gz_pay_xhold_t *xh_by_hash(gz_pay_t *p, const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++)
        if (p->p.xhold[i].used && memcmp(p->p.xhold[i].hash, hash, 32) == 0) return &p->p.xhold[i];
    return NULL;
}

const gz_pay_ext_t *gz_pay_ext_find(const gz_pay_t *p, const uint8_t hash[32])
{
    return p && hash ? ext_by_hash((gz_pay_t *)p, hash) : NULL;
}

const gz_pay_xhold_t *gz_pay_ext_hold_answer(const gz_pay_t *p, const uint8_t hash[32])
{
    return p && hash ? xh_by_hash((gz_pay_t *)p, hash) : NULL;
}

/* At the start of every call: the records of the last call are saved now. */
void pay_ext_begin(gz_pay_t *p)
{
    memset(p->ext_fresh, 0, sizeof p->ext_fresh);
    memset(p->xh_fresh, 0, sizeof p->xh_fresh);
}

/* ==== the host: quotes (PW-3) ==== */

gz_pay_err_t gz_pay_ext_quote(gz_pay_t *p, uint32_t ch, const char *invoice, const gz_pw_quote_ask_t *a,
                              gz_pw_quote_t *q, uint8_t *refusal, gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_quote_t *slot = NULL;
    gz_hn_decoded_t d;
    uint8_t qid[32], r;
    size_t n;
    uint32_t i;
    int drc;
    if (refusal) *refusal = 0;
    if (!p || !invoice || !a || !q || !refusal || !out || p->cfg.role != GZ_CH_SIDE_HOST || ch >= p->cfg.n_ch)
        return GZ_PAY_E_ARG;
    out->n = 0;
    pay_ext_begin(p);
    memset(q, 0, sizeof *q);
    c = &p->cfg.ch[ch];
    if (!host_ready(p) || !chan_ok(c) || gz_hn_ready(p->cfg.node, p->tip, NULL) != GZ_HN_OK) {
        *refusal = GZ_PW_REFUSE_PAUSED;
        return GZ_PAY_E_REFUSED;
    }
    n = str_len(invoice, GZ_PAY_INV_STR);
    if (n == 0 || n >= GZ_PAY_INV_STR) {
        *refusal = GZ_PW_REFUSE_INVOICE;
        return GZ_PAY_E_REFUSED;
    }
    /* the node's decode (HN-8) must name the hash, amount and c the quote is
     * made from, on the wallet's network, not expired */
    memset(&d, 0, sizeof d);
    drc = p->cfg.node->port->decode(p->cfg.node->port->ctx, invoice, &d);
    if (drc < 0) {
        *refusal = GZ_PW_REFUSE_PAUSED;
        return GZ_PAY_E_REFUSED;
    }
    if (drc > 0 || !net_eq(d.network, p->cfg.node->network) || memcmp(d.payment_hash, a->payment_hash, 32) != 0 ||
        d.amount_msat == 0 || d.amount_msat != a->amt_out_msat || d.c != a->c ||
        d.timestamp + d.expiry_s <= p->now || ext_by_hash(p, a->payment_hash)) {
        *refusal = GZ_PW_REFUSE_INVOICE;
        return GZ_PAY_E_REFUSED;
    }
    if (p->cfg.random.fill(p->cfg.random.ctx, qid, sizeof qid) != 0) return GZ_PAY_E_STATE;
    r = gz_pw_quote_make(c, c->channel_id, qid, p->cfg.node->node_id, p->now, a, q);
    if (r) {
        *refusal = r;
        return GZ_PAY_E_REFUSED;
    }
    /* D-s5build-3 (a): the member's add is whole satoshis; never rounded */
    if ((q->amt_out_msat + q->route_fee_limit_msat + q->host_fee_msat) % 1000u) {
        memset(q, 0, sizeof *q);
        *refusal = GZ_PW_REFUSE_AMOUNT;
        return GZ_PAY_E_REFUSED;
    }
    for (i = 0; i < GZ_PAY_MAX_QUOTE && !slot; i++)
        if (!p->p.quote[i].used || p->now > p->p.quote[i].q.quote_expiry + GZ_PW_HOST_GRACE_S) slot = &p->p.quote[i];
    if (!slot) {
        memset(q, 0, sizeof *q);
        return GZ_PAY_E_FULL;
    }
    memset(slot, 0, sizeof *slot);
    slot->used = 1;
    slot->ch = ch;
    slot->q = *q;
    slot->inv_c = a->c;
    slot->inv_expires_at = d.timestamp + d.expiry_s;
    memcpy(slot->inv, invoice, n);
    /* the host honours what it issued until quote_expiry (PW-3): on record
     * before it is sent */
    pay_save(p, out, ch, 0);
    act(out, GZ_PAY_ACT_RETURN, ch);
    return GZ_PAY_OK;
}

/* ==== the host: paying out (PW-8, PW-9; P8, P9) ==== */

/* PW-8 on the member's add `r` with the quote id in `hop`: 0 with the
 * node's limit and the tip it was counted from, or the code of PW-22. */
static uint16_t ext_checks(gz_pay_t *p, const gz_pay_in_t *r, const gz_pay_hop_t *hop, gz_pay_quote_t **qs,
                           uint32_t *limit, uint32_t *limit_tip)
{
    const gz_pay_chan_t *c = &p->cfg.ch[r->ch];
    gz_pay_quote_t *s;
    gz_pw_issued_t iss;
    gz_pw_add_t add;
    gz_hn_info_t info;
    uint16_t code;
    *qs = NULL;
    /* 1: the onion's final hop at the host, with the quote id */
    if (!hop->final || !hop->has_quote) return GZ_PAY_F_INVALID_ONION_PAYLOAD;
    /* 1a: the payer's channel is design-2 and its engine not frozen, failed or leaving */
    if (!chan_ok(c)) return GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    /* the node must match the wallet before its tip is used (HN-7a; D-s5build-4) */
    if (gz_hn_ready(p->cfg.node, p->tip, &info) != GZ_HN_OK) return GZ_PW_F_TEMPORARY_NODE_FAILURE;
    /* 2 to 6 (gazpacho/payment_ext.h); a hash with any ext_pay on record is
     * busy: never paid again (D-s5p2-8, as built) */
    s = quote_find(p, hop->quote_id);
    memset(&iss, 0, sizeof iss);
    if (s) {
        iss.q = s->q;
        iss.inv_c = s->inv_c;
    }
    memset(&add, 0, sizeof add);
    memcpy(add.channel_id, c->channel_id, 32);
    memcpy(add.payment_hash, r->hash, 32);
    if (r->amount > UINT64_MAX / 1000u) return GZ_PW_F_PERMANENT_NODE_FAILURE;
    add.amount_msat = r->amount * 1000u;
    add.cltv_expiry = r->cltv;
    add.amt_to_forward_msat = hop->amt_msat;
    code = gz_pw_host_check(c, s ? &iss : NULL, quote_used(p, hop->quote_id), ext_by_hash(p, r->hash) != NULL, &add,
                            p->cfg.K_out, p->tip, info.tip, p->now, limit);
    if (code) return code;
    *limit_tip = info.tip > p->tip ? info.tip : p->tip;
    *qs = s;
    return 0;
}

static void ext_node_call(gz_pay_t *p, uint32_t i, gz_pay_out_t *out);

/* Incoming adds whose onion names a quote: PW-8, then ext_pay (P8) saved;
 * the node is paid at the next call. Every other add is the forward's. */
static void ext_claim(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i, k;
    for (i = 0; i < GZ_PAY_MAX_IN; i++) {
        gz_pay_in_t *r = &p->p.in[i];
        gz_pay_quote_t *qs;
        gz_pay_ext_t *x = NULL;
        gz_pay_hop_t hop;
        gz_che_htlc_t info;
        uint8_t next[GZ_PAY_ONION_LEN];
        uint32_t limit = 0, limit_tip = 0;
        uint16_t code;
        if (!r->used || r->state != GZ_PAY_IN_NEW || r->ch >= p->cfg.n_ch) continue;
        if (!gz_che_htlc(p->cfg.ch[r->ch].e, GZ_CH_SIDE_MEMBER, r->id, &info)) continue;
        if (!info.irrevocable || !pay_ch_live(p, r->ch)) continue;   /* nothing paid before (BOLT 2) */
        memset(&hop, 0, sizeof hop);
        if (p->cfg.onion.peel(p->cfg.onion.ctx, r->ch, r->onion, r->hash, &hop, next) != 0 || !hop.has_quote) continue;
        r->state = GZ_PAY_IN_EXT;
        if (ext_by_in(p, r->ch, r->id)) continue;   /* its ext_pay is on record (a restart) */
        code = ext_checks(p, r, &hop, &qs, &limit, &limit_tip);
        for (k = 0; !code && k < GZ_PAY_MAX_EXT && !x; k++)
            if (!p->p.ext[k].used) x = &p->p.ext[k];
        for (k = 0; !code && k < GZ_PAY_MAX_EXT && !x; k++)   /* the first resolved slot (D-s5p2-8 holds while a hash keeps its slot) */
            if (p->p.ext[k].resolved) x = &p->p.ext[k];
        if (!code && !x) code = GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
        if (code) {
            pay_fail_back(p, r->ch, r->id, code, out);
            continue;
        }
        k = (uint32_t)(x - p->p.ext);
        memset(x, 0, sizeof *x);
        x->used = 1;
        x->state = GZ_PAY_EXT_PAYING;
        x->ch = r->ch;
        x->id = r->id;
        x->q = qs->q;
        x->inv_c = qs->inv_c;
        x->inv_expires_at = qs->inv_expires_at;
        memcpy(x->inv, qs->inv, sizeof x->inv);
        x->h_in = r->cltv;
        x->node_cltv_limit = limit;
        x->limit_tip = limit_tip;
        x->sent_at = p->now;
        x->sent_tip = p->tip;
        memset(qs, 0, sizeof *qs);   /* one payment per quote: its ext_pay names it from now on */
        p->ext_mine[k] = 1;
        p->ext_called[k] = 0;
        if (GZ_PAY_RULE(GZ_PAY_RULE_P8)) {
            pay_save(p, out, r->ch, GZ_PAY_REC_EXT_PAY);   /* P8, before the node is asked */
            p->ext_fresh[k] = 1;
        } else {
            /* rule 31 off: the node asked first, the record after */
            ext_node_call(p, k, out);
            pay_save(p, out, r->ch, GZ_PAY_REC_EXT_PAY);
        }
    }
}

/* The member's payment of ext_pay `x` once P9 is on record: fulfilled with
 * the preimage, or failed back with PW-22's code; and again after a
 * reconnection forgot it. Resolved when it has left the channel. */
static void ext_resolve(gz_pay_t *p, gz_pay_ext_t *x, gz_pay_out_t *out)
{
    gz_che_t *e = p->cfg.ch[x->ch].e;
    gz_che_htlc_t info;
    gz_pay_in_t *r = pay_in_find(p, x->ch, x->id);
    if (!pay_ch_known(p, x->ch)) return;   /* D-heldpay-1: the answer stays on record until the channel is back */
    if (!gz_che_htlc(e, GZ_CH_SIDE_MEMBER, x->id, &info) || memcmp(info.hash, x->q.payment_hash, 32) != 0) {
        x->resolved = 1;
        if (r && r->state == GZ_PAY_IN_EXT) memset(r, 0, sizeof *r);
        pay_save(p, out, x->ch, 0);
        return;
    }
    if (!pay_ch_live(p, x->ch) || info.removal) return;
    if (x->result == GZ_HN_PAY_SUCCEEDED) {
        if (gz_che_fulfill(e, x->id, x->preimage, &p->scratch) == GZ_CHE_OK) pay_take(p, x->ch, 0, out);
        else memset(&p->scratch, 0, sizeof p->scratch);
    } else {
        pay_fail_back(p, x->ch, x->id, x->fail_code, out);
    }
}

/* A final answer for ext_pay `x`: P9 saved, then the member's payment
 * resolved (PW-9 steps 3 and 4). */
static void ext_final(gz_pay_t *p, gz_pay_ext_t *x, const gz_hn_pay_res_t *res, gz_pay_out_t *out)
{
    x->state = GZ_PAY_EXT_DONE;
    x->result = res->state;
    if (res->state == GZ_HN_PAY_SUCCEEDED) {
        memcpy(x->preimage, res->preimage, 32);
        pay_note(p, "preimage_external", res->preimage, 32);   /* diagnostics 8.3, test builds */
        x->route_fee_msat = res->route_fee_msat;
        x->fee_over = res->fee_over_limit;
    } else {
        x->cls = res->cls;
        x->fail_code = gz_hn_fail_code(res->cls);
    }
    pay_save(p, out, x->ch, GZ_PAY_REC_EXT_RESULT);   /* P9, before any message about it */
    ext_resolve(p, x, out);
}

/* Ask the node about ext_pay i: the first call of the run that made the
 * record pays (HN-1); every later one, and every one after a restart, only
 * tracks (HN-2; D-s5p2-7). */
static void ext_node_call(gz_pay_t *p, uint32_t i, gz_pay_out_t *out)
{
    gz_pay_ext_t *x = &p->p.ext[i];
    gz_hn_pay_res_t res;
    memset(&res, 0, sizeof res);
    if (!GZ_PAY_RULE(GZ_PAY_RULE_EXT_ONCE) || (p->ext_mine[i] && !p->ext_called[i])) {
        /* rule 30 off: "unknown to the node: pay once more", at any time */
        p->ext_called[i] = 1;
        gz_hn_pay(p->cfg.node, p->tip, x->limit_tip, x->q.payment_hash, x->inv, x->q.amt_out_msat,
                  x->q.route_fee_limit_msat, x->node_cltv_limit, p->cfg.pay_timeout_s, &res);
    } else {
        gz_hn_track(p->cfg.node, x->q.payment_hash, &res);
    }
    switch (res.state) {
    case GZ_HN_PAY_SUCCEEDED:
    case GZ_HN_PAY_FAILED: ext_final(p, x, &res, out); break;
    case GZ_HN_PAY_IN_FLIGHT:
        /* PW-9 step 5: never failed back while in flight. Rule 32 off: failed
         * at the call's timeout */
        if (!GZ_PAY_RULE(GZ_PAY_RULE_EXT_IN_FLIGHT) && p->now >= x->sent_at + p->cfg.pay_timeout_s) {
            res.state = GZ_HN_PAY_FAILED;
            res.cls = GZ_HN_TIMEOUT;
            ext_final(p, x, &res, out);
        }
        break;
    case GZ_HN_PAY_UNKNOWN:
        /* the node has none: a request that got no answer may still reach it
         * until the invoice expired and the chain moved on (D-s5p2-7) */
        if (gz_hn_lost_pay_final(x->sent_at, x->sent_tip, p->cfg.pay_timeout_s, x->inv_expires_at, p->now, p->tip)) {
            res.state = GZ_HN_PAY_FAILED;
            res.cls = GZ_HN_TIMEOUT;
            ext_final(p, x, &res, out);
        }
        break;
    default: break;   /* no answer: asked again at the next call */
    }
}

static void ext_run(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_EXT; i++) {
        gz_pay_ext_t *x = &p->p.ext[i];
        gz_che_htlc_t info;
        if (!x->used || x->resolved || x->ch >= p->cfg.n_ch) continue;
        if (x->state == GZ_PAY_EXT_PAYING) {
            if (!p->ext_fresh[i]) ext_node_call(p, i, out);
        } else {
            ext_resolve(p, x, out);
        }
        /* PW-9 step 6, PM-13: the member's payment still on its channel at
         * go_on_chain_by(h_in), or its channel not known in this run
         * (D-heldpay-2): the host goes on chain (rule 13's signal) */
        if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE) && !x->resolved &&
            p->tip >= go_on_chain_by(&p->cfg.ch[x->ch], x->h_in) &&
            (!pay_ch_known(p, x->ch) || gz_che_htlc(p->cfg.ch[x->ch].e, GZ_CH_SIDE_MEMBER, x->id, &info)))
            force(out, x->ch);
    }
}

/* ==== the host: receiving (PW-12, PW-14, PW-16; P10 to P12) ==== */

gz_pay_err_t gz_pay_ext_hold_request(gz_pay_t *p, uint32_t ch, const gz_pw_hold_req_t *r, uint8_t *refusal,
                                     gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_xhold_t *h = NULL;
    uint64_t fee_in, recv;
    uint32_t i, c_ext;
    if (refusal) *refusal = 0;
    if (!p || !r || !refusal || !out || p->cfg.role != GZ_CH_SIDE_HOST || ch >= p->cfg.n_ch) return GZ_PAY_E_ARG;
    out->n = 0;
    pay_ext_begin(p);
    c = &p->cfg.ch[ch];
    h = xh_by_hash(p, r->payment_hash);
    if (h) {
        /* asked once only, whatever its end; on another channel: refused,
         * never the other member's hold (review A of #285, L-4) */
        if (h->ch == ch) return GZ_PAY_OK;
        *refusal = GZ_PW_REFUSE_INVOICE;
        return GZ_PAY_E_REFUSED;
    }
    /* PW-12 step 1: the channel (PM-10 steps 2 to 4), the node ready */
    if (!host_ready(p) || !chan_ok(c) || !pay_ch_live(p, ch) || p->tip >= c->host_stop_credit ||
        memcmp(r->channel_id, c->channel_id, 32) != 0 || gz_hn_ready(p->cfg.node, p->tip, NULL) != GZ_HN_OK) {
        *refusal = GZ_PW_REFUSE_PAUSED;
        return GZ_PAY_E_REFUSED;
    }
    /* amt_ext − fee_in toward the member (PM-10 step 8's terms), whole
     * satoshis; c_ext within C_EXT_MAX (PW-13 step 4). Terms above 1e6 ppm
     * (a fee above the amount, nothing could pass) are refused before the
     * fee, which could overflow for them (review B of #285, L-b4). */
    if (c->fee_ppm > 1000000u) {
        *refusal = GZ_PW_REFUSE_AMOUNT;
        return GZ_PAY_E_REFUSED;
    }
    fee_in = gz_pay_fee_msat(r->amt_ext_msat, c->fee_base_msat, c->fee_ppm);
    recv = r->amt_ext_msat > fee_in ? r->amt_ext_msat - fee_in : 0;
    c_ext = delta_ext(p, c);
    c_ext = c_ext ? r->c_m + c_ext : 0xFFFFFFFFu;   /* a refused D: past C_EXT_MAX, refused below */
    if (r->amt_ext_msat > 2100000000000000000ull || recv == 0 || recv % 1000u || recv < 1000u * c->payment_min_sat ||
        recv > 1000u * c->payment_max_sat || r->c_m == 0 || c_ext > GZ_PW_C_EXT_MAX || r->expiry_s == 0) {
        *refusal = GZ_PW_REFUSE_AMOUNT;
        return GZ_PAY_E_REFUSED;
    }
    for (i = 0; i < GZ_PAY_MAX_XHOLD && !h; i++)
        if (!p->p.xhold[i].used) h = &p->p.xhold[i];
    for (i = 0; i < GZ_PAY_MAX_XHOLD && !h; i++)   /* the oldest ended one's slot, nothing left at the node */
        if (p->p.xhold[i].state == GZ_PAY_XH_END && !p->p.xhold[i].cancel_due &&
            (!p->p.xhold[i].has_preimage || p->p.xhold[i].settled))
            h = &p->p.xhold[i];
    if (!h) return GZ_PAY_E_FULL;
    memset(h, 0, sizeof *h);
    h->used = 1;
    h->state = GZ_PAY_XH_ASKING;
    h->ch = ch;
    memcpy(h->hash, r->payment_hash, 32);
    memcpy(h->secret, r->payment_secret, 32);
    h->has_dh = r->has_dh ? 1 : 0;
    if (h->has_dh) memcpy(h->dh, r->dh, 32);
    h->amt_ext_msat = r->amt_ext_msat;
    h->fee_in_msat = fee_in;
    h->c_m = r->c_m;
    h->c_ext = c_ext;
    h->expiry_s = r->expiry_s;
    pay_save(p, out, ch, GZ_PAY_REC_EXT_HOLD);   /* P10, before the node is asked */
    p->xh_fresh[h - p->p.xhold] = 1;
    return GZ_PAY_OK;
}

/* The offer's one-hop onion to node_key(ch) (PW-14 step 3). */
static int xh_onion(gz_pay_t *p, gz_pay_xhold_t *h)
{
    gz_pay_hop_t hop;
    uint64_t amt = h->amt_ext_msat - h->fee_in_msat;
    if (!p->cfg.onion.build1) return 0;
    memset(&hop, 0, sizeof hop);
    hop.amt_msat = amt;
    hop.cltv = h->h_out;
    hop.final = 1;
    hop.has_secret = 1;
    memcpy(hop.secret, h->secret, 32);
    hop.total_msat = amt;
    return p->cfg.onion.build1(p->cfg.onion.ctx, p->cfg.ch[h->ch].node_id, &hop, h->hash, h->onion) == 0;
}

int pay_ext_hold_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++) {
        const gz_pay_xhold_t *h = &p->p.xhold[i];
        if (h->used && h->state == GZ_PAY_XH_OFFERED && h->ch == ch && h->id == id) {
            memcpy(onion, h->onion, GZ_PAY_ONION_LEN);
            return 1;
        }
    }
    return 0;
}

/* PW-14 step 1: the offer the member's L8 would take, on a channel that can
 * take it now. */
static int xh_offer_ok(const gz_pay_t *p, const gz_pay_xhold_t *h)
{
    const gz_pay_chan_t *c = &p->cfg.ch[h->ch];
    uint32_t dx = delta_ext(p, c);
    return dx != 0 && h->h_ext > dx && (uint64_t)h->h_ext - dx >= (uint64_t)p->tip + h->c_m && chan_ok(c) && c->connected &&
           !gz_che_offer_waits(c->e) &&   /* RULE-PAY:HOLD_WAITS (channel.md 7.4) */
           !pay_host_pays(p, h->ch, h->hash) &&   /* HP-9: not beside the host's own payment of this hash */
           pay_ch_live(p, h->ch) && p->tip < c->host_stop_credit;
}

static void xh_end(gz_pay_t *p, gz_pay_xhold_t *h, uint8_t why, int cancel, gz_pay_out_t *out)
{
    h->state = GZ_PAY_XH_END;
    h->end = why;
    h->cancel_due = cancel ? 1 : 0;
    pay_save(p, out, h->ch, GZ_PAY_REC_EXT_HOLD_END);   /* P12 with the reason, before HN-5 */
    p->xh_fresh[h - p->p.xhold] = 1;
}

/* P11, then the offer toward the member. 0 when the channel refuses it. */
static int xh_offer(gz_pay_t *p, gz_pay_xhold_t *h, gz_pay_out_t *out)
{
    gz_che_t *e = p->cfg.ch[h->ch].e;
    h->h_out = h->h_ext - delta_ext(p, &p->cfg.ch[h->ch]);
    if (!xh_onion(p, h)) return 0;
    if (gz_che_add(e, (h->amt_ext_msat - h->fee_in_msat) / 1000u, h->hash, h->h_out, &p->scratch) != GZ_CHE_OK ||
        p->scratch.n != 1) {
        memset(&p->scratch, 0, sizeof p->scratch);
        return 0;
    }
    h->id = p->scratch.act[0].msg.id;
    h->state = GZ_PAY_XH_OFFERED;
    h->out_committed = 0;
    pay_save(p, out, h->ch, GZ_PAY_REC_EXT_HOLD_ADD);   /* P11, before the add */
    pay_take(p, h->ch, 0, out);
    return 1;
}

/* The member's fulfil of an offer: P12 with the preimage on receipt (the
 * same trigger as P4); the node settles at the next call. 1 if it was one.
 * Matched by the offer's own HTLC id as well as the hash: a forward to the
 * same member with the hold's hash (two colluding members) is a forward,
 * its preimage kept by P4 (review B of #285, M-b1). */
int pay_ext_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_pay_out_t *out)
{
    uint8_t h32[32];
    uint32_t i;
    gz_ch_sha256(w->m.preimage, 32, h32);
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++) {
        gz_pay_xhold_t *h = &p->p.xhold[i];
        if (!h->used || h->state != GZ_PAY_XH_OFFERED || h->ch != ch || h->id != w->m.id || h->has_preimage ||
            memcmp(h->hash, h32, 32) != 0)
            continue;
        memcpy(h->preimage, w->m.preimage, 32);
        h->has_preimage = 1;
        pay_save(p, out, ch, GZ_PAY_REC_EXT_HOLD_END);   /* P12, anchored */
        p->xh_fresh[i] = 1;
        return 1;
    }
    return 0;
}

static void xh_run(gz_pay_t *p, gz_pay_out_t *out)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++) {
        gz_pay_xhold_t *h = &p->p.xhold[i];
        const gz_pay_chan_t *c;
        gz_hn_held_t st;
        gz_che_htlc_t io;
        char buf[GZ_PAY_INV_STR] = {0};  /* the whole of it goes into the record */
        uint8_t s;
        if (!h->used || h->ch >= p->cfg.n_ch || p->xh_fresh[i]) continue;
        c = &p->cfg.ch[h->ch];
        switch (h->state) {
        case GZ_PAY_XH_ASKING:
            s = gz_hn_hold_invoice(p->cfg.node, p->tip, p->now, h->hash, h->amt_ext_msat, h->expiry_s, h->c_ext,
                                   h->has_dh ? h->dh : NULL, buf, sizeof buf);
            h->ready = 1;
            if (s == GZ_HN_OK) {
                h->state = GZ_PAY_XH_OPEN;
                memcpy(h->inv, buf, sizeof h->inv);
                pay_save(p, out, h->ch, GZ_PAY_REC_EXT_HOLD);   /* the string in ext_hold */
            } else {
                h->state = GZ_PAY_XH_END;   /* refused: nothing open at the node (HN-3b, L-3) */
                h->end = GZ_PAY_XH_END_REFUSED;
                pay_save(p, out, h->ch, GZ_PAY_REC_EXT_HOLD_END);
            }
            act(out, GZ_PAY_ACT_EXT, h->ch);
            break;
        case GZ_PAY_XH_OPEN:
            if (gz_hn_held_status(p->cfg.node, h->hash, &st) != GZ_HN_OK) break;   /* no answer: again later */
            if (st.state == GZ_HN_HELD_OPEN) break;
            if (st.state != GZ_HN_HELD_ACCEPTED || st.amt_msat < h->amt_ext_msat) {
                xh_end(p, h, GZ_PAY_XH_END_CANCELLED, st.state != GZ_HN_HELD_CANCELLED, out);
                break;
            }
            if (!h->accepted_at) h->accepted_at = p->now;
            h->h_ext = st.h_ext;
            if (gz_hn_hold_due(h->accepted_at, p->now, p->cfg.hold_max_s, p->tip, h->h_ext, delta_ext(p, c), h->c_m)) {
                xh_end(p, h, GZ_PAY_XH_END_CANCELLED, 1, out);   /* PW-16: never held longer */
                break;
            }
            if (!xh_offer_ok(p, h)) {
                /* the member cannot take it now: kept until it can, or the hold is due;
                 * L8 can no longer pass: cancelled at once (PW-14 step 1) */
                if (h->h_ext <= delta_ext(p, c) || (uint64_t)h->h_ext - delta_ext(p, c) < (uint64_t)p->tip + h->c_m)
                    xh_end(p, h, GZ_PAY_XH_END_CANCELLED, 1, out);
                break;
            }
            if (!xh_offer(p, h, out)) xh_end(p, h, GZ_PAY_XH_END_CANCELLED, 1, out);
            break;
        case GZ_PAY_XH_OFFERED:
            if (h->has_preimage) {
                uint8_t r = gz_hn_settle(p->cfg.node, h->preimage);
                if (r == GZ_HN_OK || r == GZ_HN_CANCELLED) {
                    h->settled = r == GZ_HN_OK;
                    h->state = GZ_PAY_XH_END;
                    h->end = r == GZ_HN_OK ? GZ_PAY_XH_END_SETTLED : GZ_PAY_XH_END_LOSS;   /* HN-4a: the host's loss */
                    pay_save(p, out, h->ch, 0);
                }
                break;   /* no answer, or not proved current: settled again later */
            }
            if (!pay_ch_known(p, h->ch)) {
                /* D-heldpay-1: the member may have it, or have taken it: neither offered again nor cancelled */
                if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE) && p->tip >= go_on_chain_by(c, h->h_out)) force(out, h->ch);
                break;
            }
            if (gz_che_htlc(c->e, GZ_CH_SIDE_HOST, h->id, &io) && memcmp(io.hash, h->hash, 32) == 0) {
                if (io.other_signed) h->out_committed = 1;
                /* PW-16: the member neither fulfils nor fails: the host goes on chain by go_on_chain_by(h_out) */
                if (GZ_PAY_RULE(GZ_PAY_RULE_DEADLINE) && h->out_committed && p->tip >= go_on_chain_by(c, h->h_out))
                    force(out, h->ch);
                break;
            }
            if (h->out_committed) {   /* failed or refused by the member, the removal irrevocable */
                xh_end(p, h, GZ_PAY_XH_END_CANCELLED, 1, out);
                break;
            }
            /* in no commitment: forgotten at a reconnection; re-offered once if
             * the node still holds it and PW-14 step 1 passes (payment.md 25) */
            if (!pay_ch_live(p, h->ch)) break;
            if (h->readded || gz_hn_held_status(p->cfg.node, h->hash, &st) != GZ_HN_OK ||
                st.state != GZ_HN_HELD_ACCEPTED || !xh_offer_ok(p, h)) {
                xh_end(p, h, GZ_PAY_XH_END_CANCELLED, 1, out);
                break;
            }
            h->readded = 1;
            if (!xh_offer(p, h, out)) xh_end(p, h, GZ_PAY_XH_END_CANCELLED, 1, out);
            break;
        case GZ_PAY_XH_END:
            if (h->cancel_due && gz_hn_cancel(p->cfg.node, h->hash) == GZ_HN_OK) {
                h->cancel_due = 0;
                pay_save(p, out, h->ch, 0);
            }
            break;
        default: break;
        }
    }
}

static void quotes_expire(gz_pay_t *p)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_QUOTE; i++)
        if (p->p.quote[i].used && p->now > p->p.quote[i].q.quote_expiry + GZ_PW_HOST_GRACE_S)
            memset(&p->p.quote[i], 0, sizeof p->p.quote[i]);
}

/* The host's step, after H22 has cleared (gz_pay_t's step returns earlier
 * while it has not): every wider payment, before the forwards. */
void pay_ext_host_step(gz_pay_t *p, gz_pay_out_t *out)
{
    if (!p->cfg.node) return;
    gz_hn_records_current(p->cfg.node);
    ext_claim(p, out);
    ext_run(p, out);
    xh_run(p, out);
    quotes_expire(p);
}

/* ==== the member ==== */

/* The one-hop onion of a payment out (PW-6). */
int pay_ext_member_onion(gz_pay_t *p, const gz_pay_outp_t *o, uint8_t onion[GZ_PAY_ONION_LEN])
{
    gz_pay_hop_t hop;
    if (!p->cfg.onion.build1) return 0;
    memset(&hop, 0, sizeof hop);
    hop.amt_msat = o->q.amt_out_msat;
    hop.cltv = o->h_out;
    hop.final = 1;
    hop.has_quote = 1;
    memcpy(hop.quote_id, o->q.quote_id, 32);
    return p->cfg.onion.build1(p->cfg.onion.ctx, o->host_id, &hop, o->hash, onion) == 0;
}

/* PW-22: the member's reason for a code */
uint8_t pay_ext_reason(const gz_pay_t *p, const gz_pay_outp_t *o)
{
    switch (o->fail_code) {
    case GZ_PAY_F_CHANNEL_DISABLED: return GZ_PAY_WHY_TOO_CLOSE_TO_END;
    case GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE: return GZ_PW_WHY_NO_ROUTE_IN_QUOTE;
    case GZ_PAY_F_INCORRECT_OR_UNKNOWN: return GZ_PW_WHY_PAYEE_REFUSED;
    case GZ_PW_F_TEMPORARY_NODE_FAILURE:
        return p->now >= o->q.quote_expiry ? GZ_PW_WHY_QUOTE_EXPIRED : GZ_PAY_WHY_FAILED;
    default: return GZ_PAY_WHY_FAILED;
    }
}

gz_pay_err_t gz_pay_ext_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN],
                             const gz_pay_invoice_t *inv, const gz_pw_quote_t *q, uint64_t routing_limit_msat,
                             uint64_t confirmed_msat, uint8_t *why, gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_outp_t *o, was;
    gz_pw_pay_t pp;
    gz_che_t *e;
    uint32_t i;
    int at;
    uint8_t w;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (!p || !request_id || !inv || !q || !out || p->cfg.role != GZ_CH_SIDE_MEMBER || ch >= p->cfg.n_ch)
        return GZ_PAY_E_ARG;
    out->n = 0;
    c = &p->cfg.ch[ch];
    e = c->e;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        const gz_pay_outp_t *x = &p->p.outp[i];
        if (!x->used) continue;
        if (memcmp(x->request_id, request_id, GZ_PAY_REQ_LEN) == 0) return GZ_PAY_OK;   /* on record: sent once */
        if (x->state != GZ_PAY_OUT_FAILED && memcmp(x->hash, inv->hash, 32) == 0) {
            if (why) *why = GZ_PAY_WHY_ALREADY_PAID;
            return GZ_PAY_E_REFUSED;
        }
    }
    if (p->frozen && GZ_PAY_RULE(GZ_PAY_RULE_FREEZE)) w = GZ_PAY_WHY_LOCKING;
    else if (!chan_ok(c) || !p->cfg.onion.build1) w = GZ_PAY_WHY_NO_CHANNEL;
    /* PW-4 step 1: an amount, a payment_secret, not expired */
    else if (!inv->has_secret || inv->amount_msat == 0) w = GZ_PAY_WHY_NOT_AN_INVOICE;
    else if ((w = pay_once_why(p, inv->expires_at)) == GZ_PAY_WHY_NONE)   /* PM-4a */
        w = gz_pw_quote_check(e->cfg.ctx, c, c->channel_id, inv, q, routing_limit_msat,
                              pay_can_send(e) > UINT64_MAX / 1000u ? UINT64_MAX : pay_can_send(e) * 1000u,
                              confirmed_msat, p->tip, p->now, &pp);
    /* D-s5build-3 (a): the add is whole satoshis; a quote that is not is not one the host may issue */
    if (!w && pp.amt_in_msat % 1000u) w = GZ_PW_WHY_QUOTE_MISMATCH;
    if (w) {
        if (why) *why = w;
        return GZ_PAY_E_REFUSED;
    }
    if ((at = pay_once_place(p)) < 0) {
        if (why) *why = GZ_PAY_WHY_RECORDS_FULL;   /* PM-4a */
        return GZ_PAY_E_FULL;
    }
    o = &p->p.outp[at];
    was = *o;   /* put back when the payment is not made */
    memset(o, 0, sizeof *o);
    o->ch = ch;
    memcpy(o->request_id, request_id, GZ_PAY_REQ_LEN);
    memcpy(o->hash, inv->hash, 32);
    memcpy(o->payee_id, inv->payee_id, 33);
    memcpy(o->host_id, c->host_id, 33);
    o->amt_in = pp.amt_in_msat / 1000u;
    o->amt_out_msat = q->amt_out_msat;
    o->h_in = pp.h_in;
    o->h_out = pp.outgoing_cltv;
    o->ext = 1;
    o->q = *q;
    pay_once_note(o, inv->expires_at, &was);
    if (!pay_ext_member_onion(p, o, o->onion)) {
        *o = was;
        return GZ_PAY_E_STATE;
    }
    o->used = 1;
    o->state = GZ_PAY_OUT_PENDING;
    {
        gz_che_err_t ce = gz_che_add(e, o->amt_in, o->hash, o->h_in, &p->scratch);
        if (ce != GZ_CHE_OK || p->scratch.n != 1) {
            memset(&p->scratch, 0, sizeof p->scratch);
            *o = was;
            if (why) *why = ce == GZ_CHE_E_STATE ? GZ_PAY_WHY_HOST_OFFLINE : GZ_PAY_WHY_NOT_ENOUGH_BALANCE;
            return ce == GZ_CHE_E_STATE ? GZ_PAY_E_STATE : GZ_PAY_E_REFUSED;
        }
    }
    o->id = p->scratch.act[0].msg.id;
    o->committed = 0;
    pay_save(p, out, ch, GZ_PAY_REC_PAYMENT);   /* P2 with the quote, before the add */
    pay_take(p, ch, 0, out);
    return GZ_PAY_OK;
}

static gz_pay_inv_t *inv_by_hash(gz_pay_t *p, uint32_t ch, const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (p->p.inv[i].used && p->p.inv[i].ch == ch && memcmp(p->p.inv[i].hash, hash, 32) == 0) return &p->p.inv[i];
    return NULL;
}

gz_pay_err_t gz_pay_ext_invoice(gz_pay_t *p, uint32_t ch, uint64_t amt_ext_msat, uint64_t expires_in_s,
                                const uint8_t *dh, gz_pw_hold_req_t *req, uint8_t *why, gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_invoice_t inv;
    gz_pay_inv_t *r;
    uint64_t fee_in;
    gz_pay_err_t e;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (!p || !req || !out || p->cfg.role != GZ_CH_SIDE_MEMBER || ch >= p->cfg.n_ch || amt_ext_msat == 0 ||
        amt_ext_msat > 2100000000000000000ull)
        return GZ_PAY_E_ARG;
    out->n = 0;
    memset(req, 0, sizeof *req);
    c = &p->cfg.ch[ch];
    fee_in = gz_pay_fee_msat(amt_ext_msat, c->fee_base_msat, c->fee_ppm);   /* PW-D4: the frozen terms' */
    if (fee_in >= amt_ext_msat) {
        if (why) *why = GZ_PAY_WHY_BELOW_PAYMENT_MIN;
        return GZ_PAY_E_REFUSED;
    }
    if ((amt_ext_msat - fee_in) % 1000u) return GZ_PAY_E_ARG;   /* whole satoshis on the channel, never rounded */
    e = gz_pay_invoice(p, ch, amt_ext_msat - fee_in, expires_in_s, &inv, why, out);
    if (e != GZ_PAY_OK) return e;
    r = inv_by_hash(p, ch, inv.hash);
    if (!r) return GZ_PAY_E_STATE;
    /* the record saved by the SAVE above (it is run after this call) */
    r->kind = 1;
    r->amt_ext_msat = amt_ext_msat;
    r->fee_in_msat = fee_in;
    memcpy(req->channel_id, c->channel_id, 32);
    memcpy(req->payment_hash, r->hash, 32);
    req->amt_ext_msat = amt_ext_msat;
    req->expiry_s = expires_in_s;
    req->c_m = r->c;
    memcpy(req->payment_secret, r->secret, 32);
    if (dh) {
        req->has_dh = r->has_dh = 1;
        memcpy(req->dh, dh, 32);
        memcpy(r->dh, dh, 32);
    }
    return GZ_PAY_OK;
}

gz_pay_err_t gz_pay_ext_invoice_accept(gz_pay_t *p, uint32_t ch, const gz_pw_hold_inv_t *hi, const char *network,
                                       uint8_t *why, gz_pay_out_t *out)
{
    const gz_pay_chan_t *c;
    gz_pay_inv_t *r;
    size_t n;
    int ok;
    if (why) *why = GZ_PAY_WHY_NONE;
    if (!p || !hi || !hi->inv || !network || !out || p->cfg.role != GZ_CH_SIDE_MEMBER || ch >= p->cfg.n_ch)
        return GZ_PAY_E_ARG;
    out->n = 0;
    c = &p->cfg.ch[ch];
    r = inv_by_hash(p, ch, hi->d.payment_hash);
    n = str_len(hi->inv, GZ_PAY_INV_STR);
    /* PW-13, in order: 1 decoded, signed, the wallet's network; 2 the
     * member's hash, amount, description hash, expiry at most the one asked;
     * 3 invoice_sig under the host's long-term key, the payee ext_node_id;
     * 4 c_m < c_ext ≤ C_EXT_MAX, the string's c being c_ext; 5 fee_in the
     * frozen terms' */
    ok = r && r->kind == 1 && !r->ext_ok && r->state == GZ_PAY_INV_OPEN && n > 0 && n < GZ_PAY_INV_STR &&
         hi->decoded_ok && net_eq(hi->d.network, network);
    ok = ok && hi->d.amount_msat == r->amt_ext_msat && hi->d.has_description_hash == r->has_dh &&
         (!r->has_dh || memcmp(hi->d.description_hash, r->dh, 32) == 0) &&
         hi->d.timestamp + hi->d.expiry_s <= r->expires_at + GZ_HN_CLOCK_SLACK_S;
    ok = ok && gz_pw_invoice_sig_ok(c->e->cfg.ctx, c->host_id, c->channel_id, r->hash, r->amt_ext_msat,
                                    hi->fee_in_msat, (uint16_t)hi->c_ext, hi->ext_node_id, hi->inv,
                                    hi->invoice_sig) &&
         hi->c_ext <= 0xffffu && memcmp(hi->d.payee_id, hi->ext_node_id, 33) == 0;
    ok = ok && hi->c_ext > r->c && hi->c_ext <= GZ_PW_C_EXT_MAX && hi->d.c == hi->c_ext;
    ok = ok && hi->fee_in_msat == r->fee_in_msat;
    if (!ok) {
        if (why) *why = GZ_PW_WHY_BAD_HOST_INVOICE;
        return GZ_PAY_E_REFUSED;
    }
    r->ext_ok = 1;
    r->c_ext = hi->c_ext;
    memcpy(r->ext_node_id, hi->ext_node_id, 33);
    memset(r->ext_str, 0, sizeof r->ext_str);
    memcpy(r->ext_str, hi->inv, n);
    pay_save(p, out, ch, GZ_PAY_REC_INVOICE);   /* the checked string in the invoice record, then shown */
    act(out, GZ_PAY_ACT_RETURN, ch);
    return GZ_PAY_OK;
}

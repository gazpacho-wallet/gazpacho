/* The commitment transactions (spec/channel.md 4.1 to 4.6) and the member's
 * anchor-only child (4.4). Built on tentative owner decisions (2026-12-07);
 * to be compared with the owner's final answers. */
#include "gazpacho/autospend.h"
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"

#include <string.h>

uint64_t gz_ch_penalty_vsize(void)
{
    /* v3, one key-path input with a 64-byte signature, one P2TR output (the
     * payout_script, CH-OP-1): 94 bytes, 68 of witness, 111 vB. Computed from
     * the bytes, as tools/channel_ref.py does. */
    gz_ch_tx_t tx;
    uint64_t v = 0;
    memset(&tx, 0, sizeof tx);
    tx.version = 3;
    tx.n_in = 1;
    tx.in[0].sequence = 0xffffffffu;
    tx.in[0].n_wit = 1;
    tx.in[0].wit[0].len = 64;
    tx.n_out = 1;
    tx.out[0].len = 34;
    tx.out[0].script[0] = 0x51;
    tx.out[0].script[1] = 0x20;
    if (gz_ch_tx_vsize(&tx, &v) != GZ_CH_OK) return 0;
    return v;
}

static uint64_t fee_at(uint64_t rate, uint64_t vsize)
{
    return (rate * vsize + 999) / 1000;   /* rate <= GZ_CH_FEERATE_MAX and vsize < 10^5: no overflow */
}

uint64_t gz_ch_htlc_min(uint64_t penalty_rate)
{
    uint64_t f;
    if (penalty_rate < GZ_CH_PROTECT_RATE || penalty_rate > GZ_CH_FEERATE_MAX) return 0;
    f = fee_at(penalty_rate, gz_ch_penalty_vsize());
    return GZ_CH_DUST + f > 2 * f ? GZ_CH_DUST + f : 2 * f;
}

static void set_out(gz_ch_out_t *o, uint64_t value, const uint8_t *script, uint8_t len)
{
    o->value = value;
    o->len = len;
    memcpy(o->script, script, len);
}

static gz_ch_err_t tree2(const secp256k1_context *ctx, const uint8_t internal_x[32], const gz_ch_script_t *a,
                         const gz_ch_script_t *b, uint8_t spk[34])
{
    uint8_t la[32], lb[32], root[32];
    gz_ch_tapleaf(a->b, a->len, la);
    gz_ch_tapleaf(b->b, b->len, lb);
    gz_ch_tapbranch(la, lb, root);
    spk[0] = 0x51;
    spk[1] = 0x20;
    return gz_ch_taproot(ctx, internal_x, root, spk + 2, NULL);
}

/* One payment output before sorting. */
typedef struct {
    uint64_t value;
    uint8_t spk[34];
    uint32_t cltv;
    uint8_t idx;
} pay_t;

static int pay_less(const pay_t *a, const pay_t *b)
{
    int c;
    if (a->value != b->value) return a->value < b->value;
    c = memcmp(a->spk, b->spk, 34);
    if (c) return c < 0;
    if (a->cltv != b->cltv) return a->cltv < b->cltv;
    return a->idx < b->idx;   /* identical outputs: the state's order, so both sides agree */
}

static int state_ok(const gz_ch_state_t *st, uint64_t *sum_htlc)
{
    uint64_t s = 0;
    uint32_t i;
    if (st->n_htlcs > GZ_CH_MAX_HTLC || st->funding_amount > GZ_CH_MAX_AMOUNT ||
        st->member_balance > GZ_CH_MAX_AMOUNT || st->payout_reserve > GZ_CH_MAX_AMOUNT)
        return 0;
    if (st->commit_feerate == 0 || st->commit_feerate > GZ_CH_FEERATE_MAX) return 0;   /* CN-16: never zero */
    if (st->W == 0 || st->W > 0xffff || st->W_host == 0 || st->W_host > 0xffff) return 0;
    for (i = 0; i < st->n_htlcs; i++) {
        const gz_ch_htlc_t *h = &st->htlcs[i];
        if (h->amount == 0 || h->amount > GZ_CH_MAX_AMOUNT || h->cltv_expiry >= 500000000u ||
            h->offered_by_host > 1)
            return 0;
        s += h->amount;
    }
    *sum_htlc = s;
    return 1;
}

gz_ch_err_t gz_ch_build_commitment(const secp256k1_context *ctx, const gz_ch_state_t *st, gz_ch_side_t side,
                                   gz_ch_commit_t *c)
{
    GZ_AX_LABEL(HOST_COMMIT);   /* spec/safety-rule.md 3b: AX family HOST_COMMIT, created here (either side; the host's is AX-11) */
    const gz_ch_basepoints_t *X, *Y;
    const uint8_t *pcp;
    pay_t pay[GZ_CH_MAX_HTLC], t;
    gz_ch_script_t a, b;
    uint8_t to_local[34], to_remote[34], anchor_spk[34], rh_x[32];
    uint64_t sum_htlc = 0, bh, hmin, trimmed = 0, anchor, floor, need, bm;
    uint32_t i, j, np = 0, n = 0;
    uint8_t anchor_len;
    uint32_t seq_member;
    gz_ch_err_t e = GZ_CH_E_KEY;
    if (c) memset(c, 0, sizeof *c);
    if (!ctx || !st || !c || (side != GZ_CH_SIDE_HOST && side != GZ_CH_SIDE_MEMBER)) return GZ_CH_E_ARG;
    if (!state_ok(st, &sum_htlc)) return GZ_CH_E_ARG;
    seq_member = gz_ch_seq_member(st->leaf_form);   /* CN-1b: the factory's own, a form no factory has refused */
    if (seq_member == 0) return GZ_CH_E_ARG;
    hmin = gz_ch_htlc_min(st->penalty_rate);
    if (hmin == 0) return GZ_CH_E_PROFILE;   /* 10.3a, 8.3: one rung at htlc_protect_rate or above */
    bm = st->member_balance;
    if (bm + sum_htlc > st->funding_amount) return GZ_CH_E_BALANCE;
    bh = st->funding_amount - bm - sum_htlc;
    X = side == GZ_CH_SIDE_HOST ? &st->host : &st->member;
    Y = side == GZ_CH_SIDE_HOST ? &st->member : &st->host;
    pcp = side == GZ_CH_SIDE_HOST ? st->pcp_host : st->pcp_member;
    c->side = side;
    c->delay = side == GZ_CH_SIDE_HOST ? st->W : st->W_host;

    /* this commitment's keys (3.1): X's per-commitment point throughout */
    if (gz_ch_derive_pubkey(ctx, X->delayed, pcp, c->delayed) != GZ_CH_OK ||
        gz_ch_revocation_pubkey(ctx, Y->revocation, pcp, c->revocation) != GZ_CH_OK ||
        gz_ch_derive_pubkey(ctx, X->htlc, pcp, c->local_htlc) != GZ_CH_OK ||
        gz_ch_derive_pubkey(ctx, Y->htlc, pcp, c->remote_htlc) != GZ_CH_OK)
        goto fail;
    memcpy(rh_x, c->revocation + 1, 32);

    /* to_local (4.3): NUMS, delay and revoke leaves */
    if (!gz_ch_script_delay(c->delayed, c->delay, &a) || !gz_ch_script_revoke(c->delayed, c->revocation, &b) ||
        tree2(ctx, gz_ch_nums_x(), &a, &b, to_local) != GZ_CH_OK)
        goto fail;
    /* to_remote: the member's CH-16 key path on the host's commitment; the
     * host's static payment basepoint under NUMS with 1 CSV on the member's */
    if (side == GZ_CH_SIDE_HOST) {
        if (gz_ch_bip86_script(ctx, st->member_K, to_remote) != GZ_CH_OK) goto fail;
    } else {
        uint8_t leaf[32];
        if (!gz_ch_script_to_remote(st->host.payment, &a)) goto fail;
        gz_ch_tapleaf(a.b, a.len, leaf);
        to_remote[0] = 0x51;
        to_remote[1] = 0x20;
        if (gz_ch_taproot(ctx, gz_ch_nums_x(), leaf, to_remote + 2, NULL) != GZ_CH_OK) goto fail;
    }
    /* the anchor (4.4) */
    if (side == GZ_CH_SIDE_HOST) {
        memcpy(anchor_spk, gz_ch_p2a(), GZ_CH_P2A_LEN);
        anchor_len = GZ_CH_P2A_LEN;
        anchor = GZ_CH_ANCHOR_HOST;
    } else {
        if (gz_ch_bip86_script(ctx, st->member.anchor, anchor_spk) != GZ_CH_OK) goto fail;
        anchor_len = 34;
        anchor = GZ_CH_ANCHOR_MEMBER;
    }

    /* the payment outputs (4.3, 4.6): trimmed below htlc_min */
    for (i = 0; i < st->n_htlcs; i++) {
        const gz_ch_htlc_t *h = &st->htlcs[i];
        int offered_by_x = h->offered_by_host == (side == GZ_CH_SIDE_HOST);
        int trim = h->amount < hmin;
        if (!GZ_CH_RULE(GZ_CH_RULE_TRIM)) trim = h->amount < GZ_CH_DUST;   /* rule off: BOLT 3's dust only */
        if (trim) {
            c->trimmed[i] = 1;
            trimmed += h->amount;
            continue;
        }
        if (offered_by_x) {
            if (!gz_ch_script_offered_timeout(c->local_htlc, c->remote_htlc, &a) ||
                !gz_ch_script_offered_success(c->remote_htlc, h->payment_hash, &b))
                goto fail;
        } else {
            if (!gz_ch_script_received_success(c->local_htlc, c->remote_htlc, h->payment_hash, &a) ||
                !gz_ch_script_received_timeout(c->remote_htlc, h->cltv_expiry, &b))
                goto fail;
        }
        pay[np].value = h->amount + GZ_CH_HTLC_ANCHOR;
        pay[np].cltv = h->cltv_expiry;
        pay[np].idx = (uint8_t)i;
        if (tree2(ctx, rh_x, &a, &b, pay[np].spk) != GZ_CH_OK) goto fail;
        np++;
    }
    for (i = 1; i < np; i++)   /* insertion sort: amount, script, cltv_expiry (4.2) */
        for (j = i; j > 0 && pay_less(&pay[j], &pay[j - 1]); j--) {
            t = pay[j];
            pay[j] = pay[j - 1];
            pay[j - 1] = t;
        }
    c->n_untrimmed = np;

    /* the main outputs (4.5) */
    c->topup = (bm > 0 && bm < GZ_CH_DUST) ? GZ_CH_DUST - bm : 0;
    c->member_main = bm == 0 ? 0 : (bm < GZ_CH_DUST ? GZ_CH_DUST : bm);
    if (!GZ_CH_RULE(GZ_CH_RULE_TOPUP) && bm < GZ_CH_DUST) {   /* rule off: BOLT 3 trims it to the fee */
        c->topup = 0;
        c->member_main = 0;
        trimmed += bm;
    }

    c->tx.version = 3;
    c->tx.locktime = 0;
    c->tx.n_in = 1;
    memcpy(c->tx.in[0].txid, st->funding_txid, 32);
    c->tx.in[0].vout = st->funding_vout;
    c->tx.in[0].sequence = side == GZ_CH_SIDE_HOST ? GZ_CH_SEQ_HOST : seq_member;
    if (side == GZ_CH_SIDE_HOST && !GZ_CH_RULE(GZ_CH_RULE_HOST_SEQ)) c->tx.in[0].sequence = GZ_CH_SEQ_MEMBER_PAIR;
    /* outputs: to_local, to_remote, payments, anchor (4.2); values set below */
    if (side == GZ_CH_SIDE_HOST || c->member_main) {
        set_out(&c->tx.out[n], 0, to_local, 34);
        c->kind[n++] = GZ_CH_OUT_TO_LOCAL;
    }
    if (side == GZ_CH_SIDE_MEMBER || c->member_main) {
        set_out(&c->tx.out[n], 0, to_remote, 34);
        c->kind[n++] = GZ_CH_OUT_TO_REMOTE;
    }
    for (i = 0; i < np; i++) {
        set_out(&c->tx.out[n], pay[i].value, pay[i].spk, 34);
        c->kind[n] = GZ_CH_OUT_HTLC;
        c->htlc[n++] = pay[i].idx;
    }
    set_out(&c->tx.out[n], anchor, anchor_spk, anchor_len);
    c->kind[n++] = GZ_CH_OUT_ANCHOR;
    c->tx.n_out = (uint8_t)n;

    /* the fee, from the signed size (one 64-byte signature) */
    c->tx.in[0].n_wit = 1;
    c->tx.in[0].wit[0].len = 64;
    e = gz_ch_tx_vsize(&c->tx, &c->vsize);
    c->tx.in[0].n_wit = 0;
    c->tx.in[0].wit[0].len = 0;
    if (e != GZ_CH_OK) goto fail;
    e = GZ_CH_E_INTERNAL;
    c->fee_commit = fee_at(st->commit_feerate, c->vsize);
    c->fee = c->fee_commit + trimmed;

    /* the host's output and its floor (7.1, L10) */
    floor = st->payout_reserve > GZ_CH_DUST ? st->payout_reserve : GZ_CH_DUST;
    if (!GZ_CH_RULE(GZ_CH_RULE_FLOOR)) floor = 0;   /* rule off: only a non-negative output */
    need = c->fee_commit + anchor + (uint64_t)GZ_CH_HTLC_ANCHOR * np + c->topup;
    if (bh < need + floor) {
        e = GZ_CH_E_FLOOR;
        goto fail;
    }
    c->host_main = bh - need;
    for (i = 0; i < n; i++) {
        int mine = (c->kind[i] == GZ_CH_OUT_TO_LOCAL) == (side == GZ_CH_SIDE_HOST);
        if (c->kind[i] == GZ_CH_OUT_TO_LOCAL || c->kind[i] == GZ_CH_OUT_TO_REMOTE)
            c->tx.out[i].value = mine ? c->host_main : c->member_main;
    }
    /* self-check: the outputs and the fee are the funding amount (4.5) */
    {
        uint64_t s = c->fee;
        for (i = 0; i < n; i++) s += c->tx.out[i].value;
        if (s != st->funding_amount) goto fail;
    }
    if (gz_ch_tx_txid(&c->tx, c->txid) != GZ_CH_OK) goto fail;
    return GZ_CH_OK;
fail:
    memset(c, 0, sizeof *c);
    return e == GZ_CH_OK ? GZ_CH_E_INTERNAL : e;
}

gz_ch_err_t gz_ch_check_floor(const secp256k1_context *ctx, const gz_ch_state_t *st)
{
    static const gz_ch_side_t sides[2] = {GZ_CH_SIDE_HOST, GZ_CH_SIDE_MEMBER};
    gz_ch_commit_t c;
    gz_ch_err_t e = GZ_CH_OK;
    int i;
    for (i = 0; i < 2 && e == GZ_CH_OK; i++) e = gz_ch_build_commitment(ctx, st, sides[i], &c);
    memset(&c, 0, sizeof c);
    return e;
}

gz_ch_err_t gz_ch_check_rate(const gz_ch_commit_t *c, uint64_t tree_rate)
{
    uint64_t anchor;
    uint32_t last;
    if (!c || c->tx.n_out == 0 || tree_rate == 0 || tree_rate > GZ_CH_FEERATE_MAX || c->vsize == 0) return GZ_CH_E_ARG;
    if (!GZ_CH_RULE(GZ_CH_RULE_RATE)) return GZ_CH_OK;   /* rule off: any rate, any anchor */
    last = (uint32_t)c->tx.n_out - 1;
    anchor = c->side == GZ_CH_SIDE_HOST ? GZ_CH_ANCHOR_HOST : GZ_CH_ANCHOR_MEMBER;
    if (c->kind[last] != GZ_CH_OUT_ANCHOR || c->tx.out[last].value != anchor) return GZ_CH_E_RATE;
    if (c->fee_commit * 1000 < tree_rate * c->vsize) return GZ_CH_E_RATE;
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_anchor_child(const gz_ch_commit_t *c, gz_ch_tx_t *child, uint64_t *vsize)
{
    static const uint8_t ret[5] = {0x6a, 0x03, 0x00, 0x00, 0x00};
    gz_ch_err_t e;
    if (child) memset(child, 0, sizeof *child);
    if (vsize) *vsize = 0;
    if (!c || !child || !vsize || c->side != GZ_CH_SIDE_MEMBER || c->tx.n_out == 0 ||
        c->kind[c->tx.n_out - 1] != GZ_CH_OUT_ANCHOR)
        return GZ_CH_E_ARG;
    child->version = 3;
    child->n_in = 1;
    memcpy(child->in[0].txid, c->txid, 32);
    child->in[0].vout = (uint32_t)c->tx.n_out - 1;
    child->in[0].sequence = GZ_CH_SEQ_CHILD;
    child->n_out = 1;
    set_out(&child->out[0], 0, ret, sizeof ret);
    child->in[0].n_wit = 1;
    child->in[0].wit[0].len = 64;
    e = gz_ch_tx_vsize(child, vsize);
    child->in[0].n_wit = 0;
    child->in[0].wit[0].len = 0;
    if (e != GZ_CH_OK) {
        memset(child, 0, sizeof *child);
        *vsize = 0;
    }
    return e;
}

/* CN-1b (channel.md 2a; solo-3): record 54 absent, the leaf pair's 0xFFFFFFFE
 * (departure D3); 1 in a solo-tree factory; no nSequence for any other form. */
uint32_t gz_ch_seq_member(uint8_t leaf_form)
{
    if (leaf_form == GZ_CH_LEAF_FORM_PAIR) return GZ_CH_SEQ_MEMBER_PAIR;
    if (leaf_form == GZ_CH_LEAF_FORM_SOLO) return GZ_CH_SEQ_MEMBER_SOLO;
    return 0;
}

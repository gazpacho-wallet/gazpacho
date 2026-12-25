/* SPDX-License-Identifier: MIT */
/* wallet.call (spec/diagnostics.md B11). */
#include "diag_wallet.h"

#include <string.h>

#include "diag.h"
#include "diag_exec.h"
#include "diag_types.h"

static gz_wallet_port_t inner, traced;

enum { OP_PLAN, OP_SIGN_PLAN, OP_ADOPT, OP_RELEASE, OP_SPEND_BACK, OP_CAN_PLAN, OP_NOTE_TX, OP_ADOPT_PLAN, OP_FORGET };

typedef struct {
    int has_amount, has_feerate, has_txid, has_index, has_fee, has_must, has_inputs, has_have, has_coins;
    uint64_t amount, feerate, index, fee, inputs, have, coins;
    const uint8_t *txid;
    const gz_outpoint_t *must;
} call_t;

static void entry(int op, const call_t *c, int64_t outcome, uint64_t t0)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_WALLET_CALL, gzpd_current ? gzpd_current->step : (gzd_ref_t){0, 0}))
        return;
    uint64_t us = t0 ? gzpd_us() - t0 : 0; /* 0: the call began with the mode off */
    gzd_u64(&e, (uint64_t)op);
    if (c->has_amount) gzd_u64(&e, c->amount); else gzd_skip(&e);
    if (c->has_feerate) gzd_u64(&e, c->feerate); else gzd_skip(&e);
    if (c->has_txid && c->txid) gzd_hash(&e, c->txid); else gzd_skip(&e);
    if (c->has_index) gzd_u64(&e, c->index); else gzd_skip(&e);
    if (c->has_fee) gzd_u64(&e, c->fee); else gzd_skip(&e);
    if (c->has_must && c->must) gzd_outpoint(&e, c->must->txid, c->must->vout); else gzd_skip(&e);
    if (c->has_inputs) gzd_u64(&e, c->inputs); else gzd_skip(&e);
    gzd_i64(&e, outcome);
    if (c->has_have) gzd_u64(&e, c->have); else gzd_skip(&e);
    if (c->has_coins) gzd_u64(&e, c->coins); else gzd_skip(&e);
    gzd_u64(&e, us);
    gzd_end(&e);
}

static int w_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must_spend,
                  uint8_t *tx, size_t cap, size_t *tx_len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    int r;
    GZD_INNER(r = inner.plan(ctx, amount, script, feerate, must_spend, tx, cap, tx_len, prev, max_prev, n_prev));
    if (!gzd_on())
        return r;
    call_t c = {0};
    c.has_amount = c.has_feerate = 1;
    c.amount = amount;
    c.feerate = feerate;
    c.has_must = must_spend != NULL;
    c.must = must_spend;
    if (r == 1 && n_prev) {
        c.has_inputs = 1;
        c.inputs = *n_prev;
    }
    entry(OP_PLAN, &c, r, t0);
    return r;
}
static int w_sign_plan(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *out_len)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    int r;
    GZD_INNER(r = inner.sign_plan(ctx, txid, out, cap, out_len));
    if (!gzd_on())
        return r;
    call_t c = {0};
    c.has_txid = 1;
    c.txid = txid;
    entry(OP_SIGN_PLAN, &c, r, t0);
    return r;
}
static int w_adopt(void *ctx, const uint8_t *tx, size_t tx_len, const uint8_t script[34], uint64_t amount)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    int r;
    GZD_INNER(r = inner.adopt(ctx, tx, tx_len, script, amount));
    if (!gzd_on())
        return r;
    call_t c = {0};
    c.has_amount = 1;
    c.amount = amount;
    entry(OP_ADOPT, &c, r, t0);
    return r;
}
static void w_release(void *ctx, const uint8_t *tx, size_t tx_len)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    GZD_INNER(inner.release(ctx, tx, tx_len));
    if (!gzd_on())
        return;
    call_t c = {0};
    entry(OP_RELEASE, &c, 0, t0);
}
static int w_spend_back(void *ctx, const uint8_t txid[32], uint32_t index, uint64_t fee, uint8_t *out, size_t cap,
                        size_t *out_len)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    int r;
    GZD_INNER(r = inner.spend_back(ctx, txid, index, fee, out, cap, out_len));
    if (!gzd_on())
        return r;
    call_t c = {0};
    c.has_txid = c.has_index = c.has_fee = 1;
    c.txid = txid;
    c.index = index;
    c.fee = fee;
    entry(OP_SPEND_BACK, &c, r, t0);
    return r;
}
static int w_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    int r;
    GZD_INNER(r = inner.can_plan(ctx, amount, feerate, have_sat, n_coins));
    if (!gzd_on())
        return r;
    call_t c = {0};
    c.has_amount = c.has_feerate = 1;
    c.amount = amount;
    c.feerate = feerate;
    if (have_sat) {
        c.has_have = 1;
        c.have = *have_sat;
    }
    if (n_coins) {
        c.has_coins = 1;
        c.coins = *n_coins;
    }
    entry(OP_CAN_PLAN, &c, r, t0);
    return r;
}
static void w_note_tx(void *ctx, const uint8_t *tx, size_t tx_len)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    GZD_INNER(inner.note_tx(ctx, tx, tx_len));
    if (!gzd_on())
        return;
    call_t c = {0};
    entry(OP_NOTE_TX, &c, 0, t0);
}
static int w_adopt_plan(void *ctx, const uint8_t *tx, size_t tx_len, const gz_fund_prevout_t *prev, size_t n_prev,
                        const uint8_t script[34], uint64_t amount, uint64_t feerate)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    int r;
    GZD_INNER(r = inner.adopt_plan(ctx, tx, tx_len, prev, n_prev, script, amount, feerate));
    if (!gzd_on())
        return r;
    call_t c = {0};
    c.has_amount = c.has_feerate = c.has_inputs = 1;
    c.amount = amount;
    c.feerate = feerate;
    c.inputs = n_prev;
    entry(OP_ADOPT_PLAN, &c, r, t0);
    return r;
}
static void w_forget(void *ctx, const uint8_t *tx, size_t tx_len, const uint8_t *spent, size_t n_in)
{
    GZD_HOOK_SCOPE();
    uint64_t t0 = gzd_on() ? gzpd_us() : 0; /* no clock read with the mode off (DG-T6a) */
    GZD_INNER(inner.forget(ctx, tx, tx_len, spent, n_in));
    if (!gzd_on())
        return;
    call_t c = {0};
    c.has_inputs = 1;
    c.inputs = n_in;
    entry(OP_FORGET, &c, 0, t0);
}

const gz_wallet_port_t *gzpd_wallet_wrap(const gz_wallet_port_t *in)
{
    GZD_HOOK_OUT(in); /* compiled out: the program's port itself */
    if (!in || in == &traced)
        return in; /* never wrapped twice: a restart passes the program's port again */
    inner = *in;
    memset(&traced, 0, sizeof traced);
    traced.plan = in->plan ? w_plan : NULL;
    traced.sign_plan = in->sign_plan ? w_sign_plan : NULL;
    traced.adopt = in->adopt ? w_adopt : NULL;
    traced.release = in->release ? w_release : NULL;
    traced.spend_back = in->spend_back ? w_spend_back : NULL;
    traced.can_plan = in->can_plan ? w_can_plan : NULL;
    traced.note_tx = in->note_tx ? w_note_tx : NULL;
    traced.adopt_plan = in->adopt_plan ? w_adopt_plan : NULL;
    traced.forget = in->forget ? w_forget : NULL;
    traced.ctx = in->ctx;
    return &traced;
}

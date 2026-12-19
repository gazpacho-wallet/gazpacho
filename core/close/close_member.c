/* The member's side of the cooperative close after its checks: see
 * close_member.h. spec/close.md draft 3, sections 4, 6.1, 6.6, 7, 8.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/close_member.h"
#include "gazpacho/envelope.h"

#include <string.h>

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

void gz_cm_init(gz_cm_t *cm, const uint8_t scope[32], const uint8_t funding_txid[32], uint32_t funding_vout,
                uint32_t B, gz_cm_end_fn on_end, void *ctx)
{
    memset(cm, 0, sizeof *cm);
    memcpy(cm->scope, scope, 32);
    memcpy(cm->funding_txid, funding_txid, 32);
    cm->funding_vout = funding_vout;
    cm->B = B ? B : 1;
    cm->on_end = on_end;
    cm->ctx = ctx;
}

/* ---- the pause (6.1, 6.6, 7; R2) ---- */

/* A close held and not ended keeps the member paused, as a partial signature out does. */
static int holds_open(const gz_cm_t *cm)
{
    if (cm->ended) return 0;
    for (size_t i = 0; i < cm->n; i++)
        if (cm->c[i].state != GZ_CS_DEAD) return 1;   /* RULE-CLOSE:CM_HOLDS_OPEN */
    return 0;
}

void gz_cm_answer(gz_cm_t *cm, const gz_close_member_t *view, const gz_close_check_t *chk, uint64_t now_ms,
                  int partials_out, gz_close_answer_t *ans)
{
    uint8_t mine[36];
    uint16_t why;
    memset(ans, 0, sizeof *ans);
    if (!cm || !chk) { ans->reason = GZ_CLOSE_A_CHAIN; return; }
    memcpy(ans->check_id, chk->check_id, 32);
    gz_close_outpoint(cm->funding_txid, cm->funding_vout, mine);
    memcpy(ans->funding, mine, 36);
    if (!same(chk->funding, mine, 36) || cm->ended) { ans->reason = GZ_CLOSE_A_CHAIN; return; }   /* RULE-CLOSE:CM_FUNDING */
    /* A new check while a partial signature is out under another (6.1, 6.5): busy. The same check again
     * is answered afresh (R1). */
    if ((partials_out || holds_open(cm)) && cm->paused && !same(cm->check_id, chk->check_id, 32)) {   /* RULE-CLOSE:CM_ONE_CHECK */
        ans->reason = GZ_CLOSE_A_BUSY;
        return;
    }
    why = view ? gz_close_ready(view) : GZ_CLOSE_A_RESTORED;
    if (why) { ans->reason = why; return; }                                             /* nothing changes */
    if (!cm->paused || !same(cm->check_id, chk->check_id, 32)) cm->proposed = 0;
    cm->paused = 1;                                                                     /* RULE-CLOSE:CM_PAUSE */
    memcpy(cm->check_id, chk->check_id, 32);
    cm->pause_until_ms = now_ms + chk->pause_ms;
    ans->ready = 1;
    ans->balance_sat = view->b;
}

const uint8_t *gz_cm_answered(const gz_cm_t *cm) { return cm && cm->paused ? cm->check_id : NULL; }

void gz_cm_proposed(gz_cm_t *cm, const uint8_t check_id[32])
{
    if (cm && cm->paused && same(cm->check_id, check_id, 32)) cm->proposed = 1;
}

static int unpause(gz_cm_t *cm, int partials_out)
{
    if (partials_out || holds_open(cm)) return 1;                                       /* RULE-CLOSE:CM_R2 */
    cm->paused = 0;
    cm->proposed = 0;
    return 0;
}

int gz_cm_cancel(gz_cm_t *cm, const uint8_t check_id[32], int partials_out)
{
    if (!cm) return 0;
    if (cm->paused && !same(cm->check_id, check_id, 32)) return 1;                     /* another check's cancel */   /* RULE-CLOSE:CM_CANCEL_OWN */
    if (!cm->paused) return gz_cm_paused(cm, partials_out);
    return unpause(cm, partials_out);
}

int gz_cm_round_ended(gz_cm_t *cm, int partials_out)
{
    if (!cm) return 0;
    if (!cm->paused) return gz_cm_paused(cm, partials_out);
    return unpause(cm, partials_out);
}

int gz_cm_tick(gz_cm_t *cm, uint64_t now_ms, int partials_out)
{
    if (!cm) return 0;
    if (cm->paused && !cm->proposed && now_ms >= cm->pause_until_ms) return unpause(cm, partials_out);   /* RULE-CLOSE:CM_PAUSE_MS */
    return gz_cm_paused(cm, partials_out);
}

int gz_cm_paused(const gz_cm_t *cm, int partials_out)
{
    return cm && (cm->paused || partials_out || holds_open(cm));   /* RULE-CLOSE:CM_PAUSED */
}

/* ---- records ---- */

typedef struct { uint8_t *buf; size_t cap, at; gz_status_t st; } enc_t;
static void put(enc_t *e, uint64_t type, const void *v, size_t n)
{
    if (e->st == GZ_OK) e->st = gz_rec_put(e->buf, e->cap, &e->at, type, (const uint8_t *)v, n);
}
static void put_u8(enc_t *e, uint64_t t, uint8_t v) { put(e, t, &v, 1); }
static void put_u32(enc_t *e, uint64_t t, uint32_t v) { uint8_t b[4]; gz_put_u32(b, v); put(e, t, b, 4); }
static void put_u64(enc_t *e, uint64_t t, uint64_t v) { uint8_t b[8]; gz_put_u64(b, v); put(e, t, b, 8); }

/* close_status for close `c` in its current state. The bytes live in cm's work area until the list
 * copies them (gz_action_list_add, gz_action_list_save_append copy at once). */
static gz_status_t status_rec(gz_cm_t *cm, const gz_cm_close_t *c, gz_record_t *r)
{
    enc_t e = {cm->work, sizeof cm->work, 0, GZ_OK};
    uint8_t fund[36];
    gz_close_outpoint(cm->funding_txid, cm->funding_vout, fund);
    put(&e, GZ_CS_F_SCOPE, cm->scope, 32);
    put(&e, GZ_CS_F_FUNDING, fund, 36);
    put(&e, GZ_CS_F_TXID, c->txid, 32);
    put(&e, GZ_CS_F_ROUND, c->round_id, 32);
    put_u64(&e, GZ_CS_F_AMOUNT, c->amount);
    put_u8(&e, GZ_CS_F_STATE, c->state);
    put_u32(&e, GZ_CS_F_HEIGHT, c->height);
    put(&e, GZ_CS_F_BLOCK, c->block, 32);
    put(&e, GZ_CS_F_TX, c->tx, c->len);
    if (e.st != GZ_OK) return e.st;
    r->type = GZ_CLOSE_REC_STATUS;
    r->bytes.data = cm->work;
    r->bytes.len = e.at;
    return GZ_OK;
}

static gz_status_t save(gz_action_list_t *out, const gz_record_t *r, size_t n)
{
    gz_action_t a;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = r;
    a.u.save.n_records = n;
    return gz_action_list_add(out, &a);
}

static gz_status_t save_status(gz_cm_t *cm, gz_cm_close_t *c, uint8_t state, gz_action_list_t *out)
{
    gz_record_t r;
    gz_status_t st;
    c->state = state;
    if ((st = status_rec(cm, c, &r)) != GZ_OK) return st;
    return save(out, &r, 1);
}

gz_status_t gz_cm_approve(gz_cm_t *cm, uint8_t value, uint64_t now_ms, gz_action_list_t *out)
{
    uint8_t buf[64];
    enc_t e = {buf, sizeof buf, 0, GZ_OK};
    gz_record_t r;
    if (!cm || !out || value > GZ_CA_DECLINED) return GZ_ERR_ARGUMENT;
    put(&e, GZ_CA_F_SCOPE, cm->scope, 32);
    put_u8(&e, GZ_CA_F_VALUE, value);
    put_u64(&e, GZ_CA_F_TIME, now_ms);
    if (e.st != GZ_OK) return e.st;
    r.type = GZ_CLOSE_REC_APPROVAL;
    r.bytes.data = buf;
    r.bytes.len = e.at;
    gz_status_t st = save(out, &r, 1);
    if (st == GZ_OK) { cm->approval = value; cm->approval_ms = now_ms; }
    return st;
}

/* ---- the held close (6.4 step 6, 8) ---- */

static gz_status_t add(gz_action_list_t *out, const gz_action_t *a) { return gz_action_list_add(out, a); }

static gz_status_t broadcast(gz_action_list_t *out, const gz_cm_close_t *c)
{
    gz_action_t a;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_BROADCAST;
    a.u.broadcast.tx.data = c->tx;
    a.u.broadcast.tx.len = c->len;
    return add(out, &a);
}

static gz_status_t watch_tx(const gz_cm_t *cm, gz_action_list_t *out, const uint8_t txid[32])
{
    gz_action_t a;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_WATCH_TX;
    memcpy(a.u.watch_tx.txid, txid, 32);
    a.u.watch_tx.depth = cm->B;
    return add(out, &a);
}

static gz_status_t watch_funding(const gz_cm_t *cm, gz_action_list_t *out)
{
    gz_action_t a;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_WATCH_OUTPOINT;
    memcpy(a.u.watch_outpoint.outpoint.txid, cm->funding_txid, 32);
    a.u.watch_outpoint.outpoint.vout = cm->funding_vout;
    a.u.watch_outpoint.depth = cm->B;
    return add(out, &a);
}

static gz_status_t unwatch_all(gz_cm_t *cm, gz_action_list_t *out)
{
    gz_action_t a;
    gz_status_t st;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_UNWATCH;
    a.u.unwatch.is_tx = 0;
    memcpy(a.u.unwatch.what.txid, cm->funding_txid, 32);
    a.u.unwatch.what.vout = cm->funding_vout;
    if ((st = add(out, &a)) != GZ_OK) return st;
    for (size_t i = 0; i < cm->n; i++) {
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_UNWATCH;
        a.u.unwatch.is_tx = 1;
        memcpy(a.u.unwatch.what.txid, cm->c[i].txid, 32);
        if ((st = add(out, &a)) != GZ_OK) return st;
    }
    cm->watching = 0;
    return GZ_OK;
}

static gz_cm_close_t *find(gz_cm_t *cm, const uint8_t txid[32])
{
    for (size_t i = 0; i < cm->n; i++)
        if (same(cm->c[i].txid, txid, 32)) return &cm->c[i];
    return NULL;
}

static gz_status_t arm(gz_cm_t *cm, gz_action_list_t *out)
{
    gz_status_t st;
    if (cm->ended) return GZ_OK;
    if ((st = watch_funding(cm, out)) != GZ_OK) return st;
    for (size_t i = 0; i < cm->n; i++)
        if ((st = watch_tx(cm, out, cm->c[i].txid)) != GZ_OK) return st;
    cm->watching = 1;
    return GZ_OK;
}

gz_status_t gz_cm_held(gz_cm_t *cm, const uint8_t round_id[32], const uint8_t *signed_tx, size_t len,
                       const uint8_t txid[32], uint64_t amount, gz_action_list_t *out, size_t join_at)
{
    gz_record_t r;
    gz_status_t st;
    if (!cm || !round_id || !signed_tx || !txid || !out || !len || len > GZ_CM_MAX_SIGNED) return GZ_ERR_ARGUMENT;
    if (cm->ended || find(cm, txid)) return GZ_OK;                                     /* once per close */   /* RULE-CLOSE:CM_HELD_ONCE */
    if (cm->n == GZ_CM_MAX_ATTEMPTS) return GZ_ERR_NO_SPACE;
    gz_cm_close_t *c = &cm->c[cm->n];
    memset(c, 0, sizeof *c);
    memcpy(c->txid, txid, 32);
    memcpy(c->round_id, round_id, 32);
    c->amount = amount;
    c->len = len;
    memcpy(c->tx, signed_tx, len);
    c->state = GZ_CS_HELD;
    if ((st = status_rec(cm, c, &r)) != GZ_OK) return st;
    if (join_at < out->count) st = gz_action_list_save_append(out, join_at, &r, 1);  /* with round_signed (MJ3) */
    else st = save(out, &r, 1);
    if (st != GZ_OK) return st;
    cm->n++;
    /* MJ4: sent, saved before the first broadcast; then the broadcast and the watches (8) */
    if ((st = save_status(cm, c, GZ_CS_SENT, out)) != GZ_OK) return st;
    if ((st = arm(cm, out)) != GZ_OK) return st;
    return broadcast(out, c);                                                           /* RULE-CLOSE:CM_BROADCAST */
}

/* ---- the chain (8) ---- */

static gz_status_t end_with(gz_cm_t *cm, gz_cm_close_t *c, uint8_t state, uint32_t height, const uint8_t block[32],
                            gz_action_list_t *out)
{
    gz_status_t st;
    size_t at = out->count;
    c->height = height;
    if (block) memcpy(c->block, block, 32);
    if ((st = save_status(cm, c, state, out)) != GZ_OK) return st;
    if (cm->on_end && (st = cm->on_end(cm->ctx, cm->scope, state, state == GZ_CS_BURIED ? c->amount : 0, out, at)) != GZ_OK)
        return st;
    cm->ended = state;
    cm->paused = 0;
    return unwatch_all(cm, out);                                                        /* RULE-CLOSE:CM_UNWATCH_AT_BURIAL */
}

gz_status_t gz_cm_chain(gz_cm_t *cm, const gz_chain_event_t *ev, gz_action_list_t *out)
{
    gz_cm_close_t *c;
    gz_status_t st;
    if (!cm || !ev || !out) return GZ_ERR_ARGUMENT;
    if (cm->ended || !cm->n) return GZ_OK;
    switch (ev->kind) {
    case GZ_CHAIN_BROADCAST_RESULT:
        if (!(c = find(cm, ev->txid)) || ev->outcome != GZ_BROADCAST_ACCEPTED || c->state >= GZ_CS_SEEN) return GZ_OK;
        return save_status(cm, c, GZ_CS_SEEN, out);
    case GZ_CHAIN_TX_CONFIRMED:
        if (!(c = find(cm, ev->txid)) || ev->confirmations == 0) return GZ_OK;
        if (ev->confirmations >= cm->B)                                                 /* RULE-CLOSE:CM_BURIAL_DEPTH */
            return end_with(cm, c, GZ_CS_BURIED, ev->height, NULL, out);
        if (c->state == GZ_CS_CONFIRMED && c->height == ev->height) return GZ_OK;
        c->height = ev->height;
        return save_status(cm, c, GZ_CS_CONFIRMED, out);
    case GZ_CHAIN_TX_UNCONFIRMED:
        /* reorganised out: back to sent, broadcast again; every watch stays (R3) */
        if (!(c = find(cm, ev->txid)) || c->state < GZ_CS_CONFIRMED) return GZ_OK;   /* RULE-CLOSE:CM_REORG */
        c->height = 0;
        memset(c->block, 0, 32);
        if ((st = save_status(cm, c, GZ_CS_SENT, out)) != GZ_OK) return st;
        return broadcast(out, c);
    case GZ_CHAIN_OUTPOINT_SPENT:
        if (!same(ev->outpoint.txid, cm->funding_txid, 32) || ev->outpoint.vout != cm->funding_vout) return GZ_OK;
        if (find(cm, ev->txid)) return GZ_OK;                                           /* its own close: TX_CONFIRMED */   /* RULE-CLOSE:CM_OWN_SPEND */
        if (ev->confirmations < cm->B) return GZ_OK;                                    /* RULE-CLOSE:CM_DEAD_BURIED */
        /* something else spent the funding output, buried: every close held is Dead (7) */
        for (size_t i = 0; i + 1 < cm->n; i++) {
            cm->c[i].height = ev->height;
            if ((st = save_status(cm, &cm->c[i], GZ_CS_DEAD, out)) != GZ_OK) return st;
        }
        return end_with(cm, &cm->c[cm->n - 1], GZ_CS_DEAD, ev->height, NULL, out);
    case GZ_CHAIN_NEW_TIP:
        /* at every tip until confirmed: the same bytes again, never another close (8) */
        for (size_t i = 0; i < cm->n; i++)
            if (cm->c[i].state < GZ_CS_CONFIRMED && (st = broadcast(out, &cm->c[i])) != GZ_OK) return st;
        return GZ_OK;
    default:
        return GZ_OK;
    }
}

/* ---- replay ---- */

static int field(gz_bytes_t s, uint64_t t, size_t n, gz_bytes_t *v)
{
    return gz_rec_find(s, t, v) == 1 && (n == 0 || v->len == n);
}

gz_status_t gz_cm_load(gz_cm_t *cm, const gz_record_t *rec)
{
    gz_bytes_t v, s;
    if (!cm || !rec) return GZ_ERR_ARGUMENT;
    s = rec->bytes;
    if (!gz_rec_valid(s) || !field(s, 2, 32, &v) || !same(v.data, cm->scope, 32)) return GZ_ERR_CORRUPT;
    if (rec->type == GZ_CLOSE_REC_APPROVAL) {
        if (!field(s, GZ_CA_F_VALUE, 1, &v) || v.data[0] > GZ_CA_DECLINED) return GZ_ERR_CORRUPT;
        cm->approval = v.data[0];
        if (field(s, GZ_CA_F_TIME, 8, &v)) cm->approval_ms = gz_get_u64(v.data);
        return GZ_OK;
    }
    if (rec->type != GZ_CLOSE_REC_STATUS) return GZ_ERR_CORRUPT;
    gz_bytes_t txid, round, amount, state, height, block, tx, fund;
    uint8_t mine[36];
    gz_close_outpoint(cm->funding_txid, cm->funding_vout, mine);
    if (!field(s, GZ_CS_F_FUNDING, 36, &fund) || !same(fund.data, mine, 36) || !field(s, GZ_CS_F_TXID, 32, &txid) ||
        !field(s, GZ_CS_F_ROUND, 32, &round) || !field(s, GZ_CS_F_AMOUNT, 8, &amount) ||
        !field(s, GZ_CS_F_STATE, 1, &state) || state.data[0] < GZ_CS_HELD || state.data[0] > GZ_CS_DEAD ||
        !field(s, GZ_CS_F_HEIGHT, 4, &height) || !field(s, GZ_CS_F_TX, 0, &tx) || tx.len == 0 || tx.len > GZ_CM_MAX_SIGNED)
        return GZ_ERR_CORRUPT;
    gz_cm_close_t *c = find(cm, txid.data);
    if (!c) {
        if (cm->n == GZ_CM_MAX_ATTEMPTS) return GZ_ERR_CORRUPT;
        c = &cm->c[cm->n++];
        memset(c, 0, sizeof *c);
        memcpy(c->txid, txid.data, 32);
    }
    memcpy(c->round_id, round.data, 32);
    c->amount = gz_get_u64(amount.data);
    c->state = state.data[0];
    c->height = gz_get_u32(height.data);
    if (field(s, GZ_CS_F_BLOCK, 32, &block)) memcpy(c->block, block.data, 32);
    c->len = tx.len;
    memcpy(c->tx, tx.data, tx.len);
    if (c->state == GZ_CS_BURIED || c->state == GZ_CS_DEAD) cm->ended = c->state;
    return GZ_OK;
}

gz_status_t gz_cm_start(gz_cm_t *cm, gz_action_list_t *out)
{
    gz_status_t st;
    if (!cm || !out) return GZ_ERR_ARGUMENT;
    if (cm->ended || !cm->n) return GZ_OK;
    if ((st = arm(cm, out)) != GZ_OK) return st;
    for (size_t i = 0; i < cm->n; i++)
        if (cm->c[i].state < GZ_CS_CONFIRMED && (st = broadcast(out, &cm->c[i])) != GZ_OK) return st;
    return GZ_OK;
}

/* SPDX-License-Identifier: MIT */
/* The payment calls of the local API, test builds only: see api_pay.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <secp256k1.h>

#include "gazpacho/api_json.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/payment.h"
#include "gazpacho/view.h"
#include "superscalar/bolt11.h"
#include "api.h"
#include "api_pay.h"

#ifndef GZP_TEST_BUILD
#error "the payment calls are for test builds alone"
#endif

const char *gz_error_message(const char *code);   /* ports/api/util.c: the fixed sentence of a code */

#define REVIEWS 16
#define REVIEW_MS 600000u        /* 10 minutes (7.4) */
#define CALLS 16
#define CHANNELS 16              /* more than a node holds (core/node/internal.h GZ_NODE_MAX_CHANNELS) */
#define MADE 64                  /* the newest payments and invoices made: twice what the node keeps */
#define NOTE_MAX 640             /* bytes of an invoice's note shown (BOLT11_MAX_DESCRIPTION) */
/* The most a person pays for the way, until the setting of 20.1 is built (payment.md PW-D11, D-payapi-5): 1 % of the
 * amount, at least 10 sat, at most 5,000 sat. */
#define ROUTING_PPM 10000u
#define ROUTING_LEAST_SAT 10u
#define ROUTING_MOST_SAT 5000u

typedef struct {
    int used;
    char id[40];                 /* "rv_" and 32 hex */
    uint64_t made_ms;
    char invoice[GZ_PAY_INV_STR];
    uint64_t amount_sat, total_sat, limit_sat;
} review_t;

/* What an invoice says, read by this file for showing it alone: the node reads and checks the string itself. */
typedef struct {
    int read;                    /* a BOLT 11 invoice, its signature right */
    uint64_t amount_msat, expires_at, fee_msat;
    uint8_t hash[32];            /* the payment hash */
    uint32_t back_in;            /* blocks from now until an unanswered payment of it is back; 0 not known */
    uint8_t payee[33];
    char note[BOLT11_MAX_DESCRIPTION];
} shown_t;

enum { K_FREE = 0, K_DECODE, K_ASK, K_MADE, K_SEND, K_INVOICE };   /* K_MADE: a K_ASK answered with the payment in view */

typedef struct {                 /* a held call, by its request id */
    int kind;
    uint64_t at_ms;
    char rid[GZ_CMD_MAX_REQUEST_ID + 1];
    char invoice[GZ_PAY_INV_STR];
    shown_t shown;
    uint64_t limit_sat, amount_sat, total_sat;
    const char *or_code;         /* K_ASK: the answer when the request id is new */
    int or_status;
    int same;                    /* K_ASK: the view holds this request id's payment, of the same invoice and amount */
    char reason[64], params[700];   /* K_DECODE: why it cannot be paid */
} held_t;

struct gzp_pay {
    uint64_t review_ms;
    review_t rev[REVIEWS];
    held_t held[CALLS];
    struct { char id[GZ_LOCAL_ID_MAX + 1]; uint64_t at_s, n; } made[MADE];
    uint64_t made_n;
};

gzp_pay_t *gzp_pay_new(uint64_t review_ms)
{
    gzp_pay_t *p = calloc(1, sizeof *p);
    if (!p) abort();
    p->review_ms = review_ms ? review_ms : REVIEW_MS;
    return p;
}

void gzp_pay_free(gzp_pay_t *p)
{
    if (!p) return;
    OPENSSL_cleanse(p, sizeof *p);
    free(p);
}

static int fail(gz_api_error *err, int status, const char *code, const char *at)
{
    gz_api_err_set(err, code, at, NULL);
    return status;
}

static uint64_t now_s(void) { return gzp_wall_ms() / 1000u; }

/* ---- the view's fields ------------------------------------------------------------- */

static uint64_t num(const gzp_view_obj_t *o, uint64_t type, uint64_t dflt)
{
    gz_bytes_t all = {o->bytes, o->len}, v;
    if (gz_rec_find(all, type, &v) != 1) return dflt;
    switch (v.len) {
    case 1: return v.data[0];
    case 2: return gz_get_u16(v.data);
    case 4: return gz_get_u32(v.data);
    case 8: return gz_get_u64(v.data);
    default: return dflt;
    }
}

/* A text field of printable ASCII into out; 0 if absent, too long or not that. */
static int txt(const gzp_view_obj_t *o, uint64_t type, char *out, size_t cap)
{
    gz_bytes_t all = {o->bytes, o->len}, v;
    out[0] = 0;
    if (gz_rec_find(all, type, &v) != 1 || !v.len || v.len >= cap) return 0;
    for (size_t i = 0; i < v.len; i++)
        if (v.data[i] < 33 || v.data[i] > 126) return 0;
    memcpy(out, v.data, v.len);
    out[v.len] = 0;
    return 1;
}

/* A channel's state (GZ_VCH_STATE) by its name in the API (17.2). NULL: a state this table lacks, which the test of the
 * whole table refuses (tests/program/test_pay_states.c). */
static const char *channel_name(uint64_t st)
{
    static const char *const NAME[GZ_CST_END] = {
        [GZ_CST_LIVE] = "live", [GZ_CST_HOST_AWAY] = "host_offline", [GZ_CST_OPENING] = "opening",
        [GZ_CST_CHECKING] = "checking_chain", [GZ_CST_NOT_BOUND] = "not_running", [GZ_CST_HELD] = "held",
        [GZ_CST_FUNDING] = "funding_in_doubt", [GZ_CST_CLOSING] = "closing", [GZ_CST_STOPPED] = "stopped",
        [GZ_CST_RESTORED] = "restored", [GZ_CST_FROZEN] = "frozen", [GZ_CST_FAILED] = "failed",
        [GZ_CST_ON_CHAIN] = "on_chain", [GZ_CST_OVER] = "over"};
    return st < GZ_CST_END ? NAME[st] : NULL;
}

/* The same for an answer: a channel whose state is not said has "unknown", never no channel. */
static const char *channel_word(const gzp_view_obj_t *o)
{
    const char *n = channel_name(num(o, GZ_VCH_STATE, 0));
    return n ? n : "unknown";
}

/* It pays and receives now, or will as soon as its host is back. */
static int pays(const gzp_view_obj_t *o)
{
    uint64_t st = num(o, GZ_VCH_STATE, 0);
    return st == GZ_CST_LIVE || st == GZ_CST_HOST_AWAY;
}

/* The member's channels to show, the one that can pay first, then by how near each is to it; at most `cap`. A channel
 * whose factory never came to be held nothing and is left out. */
static size_t channels_of(const gzp_api_t *a, const gzp_view_obj_t **out, size_t cap)
{
    size_t n = 0;
    for (size_t i = 0; i < a->view.n; i++) {
        const gzp_view_obj_t *o = &a->view.obj[i];
        uint64_t st = num(o, GZ_VCH_STATE, 0);
        size_t j;
        if (o->kind != GZ_VIEW_CHANNEL || num(o, GZ_VCH_ROLE, 1) != 0 || st == GZ_CST_OVER) continue;
        if (!st) st = GZ_CST_END;
        for (j = 0; j < n && num(out[j], GZ_VCH_STATE, 0) && num(out[j], GZ_VCH_STATE, 0) <= st; j++) {}
        if (n == cap && j == n) continue;
        if (n < cap) n++;
        for (size_t k = n - 1; k > j; k--) out[k] = out[k - 1];
        out[j] = o;
    }
    return n;
}

/* The first of them. NULL: this wallet has no channel. */
static const gzp_view_obj_t *channel(const gzp_api_t *a)
{
    const gzp_view_obj_t *o[CHANNELS];
    return channels_of(a, o, CHANNELS) ? o[0] : NULL;
}

/* What is on its way over channel `ch` and not yet done or back: sent, with its fee, or coming in. */
static uint64_t on_the_way(const gzp_api_t *a, const char *ch, int sent)
{
    uint64_t sum = 0;
    char of[GZP_VIEW_ID_MAX + 1];
    for (size_t i = 0; i < a->view.n; i++) {
        const gzp_view_obj_t *o = &a->view.obj[i];
        uint64_t st;
        if (o->kind != (sent ? GZ_VIEW_PAYMENT : GZ_VIEW_INVOICE)) continue;
        st = num(o, sent ? GZ_VPY_STATE : GZ_VIN_STATE, 0);
        if (st != GZ_PAY_ST_PENDING && st != GZ_PAY_ST_STUCK) continue;
        if (!txt(o, sent ? GZ_VPY_CHANNEL : GZ_VIN_CHANNEL, of, sizeof of) || strcmp(of, ch) != 0) continue;
        sum += num(o, sent ? GZ_VPY_TAKEN : GZ_VIN_AMOUNT, 0);
    }
    return sum;
}

void gzp_pay_facts(gzp_api_t *a, gz_api_status_facts *f)
{
    const gzp_view_obj_t *o[CHANNELS];
    size_t n = channels_of(a, o, CHANNELS);
    int can = n && pays(o[0]);
    f->can_send_sat = can ? (int64_t)num(o[0], GZ_VCH_CAN_SEND, 0) : 0;
    f->can_receive_sat = can ? (int64_t)num(o[0], GZ_VCH_CAN_RECEIVE, 0) : 0;
}

/* ---- when a payment or an invoice was made -------------------------------------------- */

void gzp_pay_reset(gzp_api_t *a)
{
    if (a->pay) {   /* the reviews and the held calls end with the node they asked */
        uint64_t ms = a->pay->review_ms;
        OPENSSL_cleanse(a->pay, sizeof *a->pay);
        a->pay->review_ms = ms;
    }
}

void gzp_pay_record(gzp_api_t *a, const gz_record_t *r)
{
    gzp_pay_t *p = a->pay;
    gz_bytes_t id, at;
    size_t k;
    if (!p || r->type != GZ_RECORD_REQUEST_ID || gz_rec_find(r->bytes, 12, &id) != 1 || id.len < 5 ||
        id.len > GZ_LOCAL_ID_MAX || (memcmp(id.data, "pay_", 4) != 0 && memcmp(id.data, "inv_", 4) != 0) ||
        gz_rec_find(r->bytes, 14, &at) != 1 || at.len != 8)
        return;
    k = (size_t)(p->made_n % MADE);
    memset(&p->made[k], 0, sizeof p->made[k]);
    memcpy(p->made[k].id, id.data, id.len);
    p->made[k].at_s = gz_get_u64(at.data) / 1000u;
    p->made[k].n = ++p->made_n;
}

/* The second it was made (0 not known), and in *n its place in the order made (0 before every known one). */
static uint64_t made_at(const gzp_api_t *a, const char *id, uint64_t *n)
{
    *n = 0;
    for (size_t k = 0; k < MADE; k++)
        if (a->pay->made[k].n && strcmp(a->pay->made[k].id, id) == 0) {
            *n = a->pay->made[k].n;
            return a->pay->made[k].at_s;
        }
    return 0;
}

/* ---- dates (7.2) --------------------------------------------------------------------- */

static void date_by_block(const gzp_api_t *a, gz_jw *w, const char *k, uint32_t due)
{
    uint32_t tip = a->chain && a->chain->have_tip ? a->chain->tip.height : 0;
    gz_jw_key(w, k);
    if (!due) {
        gz_jw_null(w);
        return;
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", "payment_back_by");
    gz_jw_kint(w, "due_height", due);
    if (tip) {
        uint32_t left = due > tip ? due - tip : 0;
        gz_jw_kint(w, "blocks_left", left);
        gz_jw_kint(w, "due_at_estimate", (int64_t)now_s() + (int64_t)left * 600);
    } else {
        gz_jw_knull(w, "blocks_left");
        gz_jw_knull(w, "due_at_estimate");
    }
    gz_jw_kraw(w, "at_zero", "{\"code\":\"step_deadline_passes\",\"needs\":[\"app_running\"]}");
    gz_jw_kstr(w, "source", "worked_out");
    gz_jw_kraw(w, "provenance", "{\"code\":\"payment_deadline\",\"inputs\":{}}");
    gz_jw_kstr(w, "state", !tip ? "not_yet" : tip >= due ? "passed" : "ok");
    gz_jw_end_obj(w);
}

static void date_expires(gz_jw *w, uint64_t at)
{
    char p[96];
    gz_jw_key(w, "expires");
    gz_jw_obj(w);
    gz_jw_kstr(w, "kind", "invoice_expires");
    gz_jw_knull(w, "due_height");
    gz_jw_knull(w, "blocks_left");
    gz_jw_kint(w, "due_at_estimate", (int64_t)at);
    gz_jw_kraw(w, "at_zero", "{\"code\":\"invoice_unpayable\",\"needs\":[]}");
    gz_jw_kstr(w, "source", "worked_out");
    snprintf(p, sizeof p, "{\"code\":\"invoice_expiry\",\"inputs\":{\"expires_at\":%llu}}", (unsigned long long)at);
    gz_jw_kraw(w, "provenance", p);
    gz_jw_kstr(w, "state", now_s() >= at ? "passed" : "ok");
    gz_jw_end_obj(w);
}

/* ---- the objects ----------------------------------------------------------------------- */

static const char *state_name(uint64_t st)
{
    switch (st) {
    case GZ_PAY_ST_PENDING: return "pending";
    case GZ_PAY_ST_DONE: return "done";
    case GZ_PAY_ST_FAILED: return "failed";
    case GZ_PAY_ST_STUCK: return "stuck";
    default: return NULL;
    }
}

/* A payment's state in an answer, or NULL for an invoice nobody has paid. One that was under way when it was last
 * saved, and that nothing follows in this run, is "unknown": it may have arrived, and may have come back. */
static const char *pay_state(const gzp_view_obj_t *o)
{
    int sent = o->kind == GZ_VIEW_PAYMENT;
    uint64_t st = num(o, sent ? GZ_VPY_STATE : GZ_VIN_STATE, 0);
    if (!sent && !st) return NULL;
    if (num(o, sent ? GZ_VPY_AS_SAVED : GZ_VIN_AS_SAVED, 0) && st != GZ_PAY_ST_DONE && st != GZ_PAY_ST_FAILED) return "unknown";
    return state_name(st) ? state_name(st) : "unknown";
}

/* "channel_state": its channel's, null where the view has none. */
static void its_channel(const gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o)
{
    char id[GZP_VIEW_ID_MAX + 1];
    const gzp_view_obj_t *c = txt(o, o->kind == GZ_VIEW_PAYMENT ? GZ_VPY_CHANNEL : GZ_VIN_CHANNEL, id, sizeof id) ?
                              gzp_view_find(&a->view, GZ_VIEW_CHANNEL, id) : NULL;
    gz_jw_kstr(w, "channel_state", c ? channel_word(c) : NULL);
}

/* Why a payment made has failed, in section 17's words where one fits. */
static const char *failed_reason(uint64_t why)
{
    switch (why) {
    case GZ_PAY_WHY_EXPIRED: return "expired";
    case GZ_PAY_WHY_NOT_ENOUGH_BALANCE: return "not_enough_balance";
    case GZ_PAY_WHY_BELOW_PAYMENT_MIN: return "below_payment_min";
    case GZ_PAY_WHY_ABOVE_PAYMENT_MAX: return "above_payment_max";
    case GZ_PAY_WHY_OVER_ROUTING_LIMIT: return "over_routing_limit";
    case GZ_PAY_WHY_TOO_CLOSE_TO_END: return "too_close_to_end";
    case GZ_PAY_WHY_HOST_OFFLINE: return "host_offline";
    default: return "payment_failed";
    }
}

/* One payment: sent (kind 11), or received, which is its invoice's object (kind 12). */
static void payment_json(const gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, int replayed)
{
    int sent = o->kind == GZ_VIEW_PAYMENT;
    uint64_t st = num(o, sent ? GZ_VPY_STATE : GZ_VIN_STATE, 0), n, at = made_at(a, o->id, &n);
    uint64_t amount = num(o, sent ? GZ_VPY_AMOUNT : GZ_VIN_AMOUNT, 0), taken = sent ? num(o, GZ_VPY_TAKEN, amount) : 0;
    int failed = st == GZ_PAY_ST_FAILED;   /* nothing was paid: no fee and no total */
    const char *why = !failed ? NULL : sent ? failed_reason(num(o, GZ_VPY_WHY, 0)) : "payment_not_received";
    const char *name = pay_state(o);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", o->id);
    gz_jw_kstr(w, "direction", sent ? "sent" : "received");
    gz_jw_kstr(w, "state", name ? name : "unknown");
    gz_jw_kint(w, "amount_sat", (int64_t)amount);
    if (failed) {
        gz_jw_knull(w, "fee_sat");
        gz_jw_knull(w, "total_sat");
    } else if (sent) {
        gz_jw_kint(w, "fee_sat", taken > amount ? (int64_t)(taken - amount) : 0);
        gz_jw_kint(w, "total_sat", (int64_t)taken);
    } else {
        gz_jw_knull(w, "fee_sat");
        gz_jw_kint(w, "total_sat", (int64_t)amount);
    }
    if (at) gz_jw_kint(w, "at", (int64_t)at);
    else gz_jw_knull(w, "at");
    date_by_block(a, w, "back_by", (uint32_t)num(o, sent ? GZ_VPY_BACK_BY : GZ_VIN_BACK_BY, 0));
    gz_jw_kbool(w, "may_need_chain", num(o, sent ? GZ_VPY_MAY_NEED_CHAIN : GZ_VIN_MAY_NEED_CHAIN, 0) == 1);
    gz_jw_kstr(w, "reason", why);
    gz_jw_kstr(w, "message", why ? gz_error_message(why) : NULL);
    its_channel(a, w, o);
    if (replayed) gz_jw_kbool(w, "replayed", 1);
    gz_jw_end_obj(w);
}

/* Nobody has paid it, or the last try came to nothing and the engine takes another (pay_payee.c): in time, it is open. */
static int is_open(const gzp_view_obj_t *o)
{
    uint64_t st = num(o, GZ_VIN_STATE, 0);
    return (st == 0 || st == GZ_PAY_ST_FAILED) && num(o, GZ_VIN_EXPIRES, 0) > now_s();
}

static void invoice_json(const gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, int replayed)
{
    char s[GZ_PAY_INV_STR];
    uint64_t n, at = made_at(a, o->id, &n);
    int failed = num(o, GZ_VIN_STATE, 0) == GZ_PAY_ST_FAILED;
    const char *st = failed ? NULL : pay_state(o);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", o->id);
    gz_jw_kstr(w, "invoice", txt(o, GZ_VIN_INVOICE, s, sizeof s) ? s : NULL);
    gz_jw_kint(w, "amount_sat", (int64_t)num(o, GZ_VIN_AMOUNT, 0));
    gz_jw_kstr(w, "state", st ? st : is_open(o) ? "open" : "expired");
    if (at) gz_jw_kint(w, "at", (int64_t)at);
    else gz_jw_knull(w, "at");
    date_expires(w, num(o, GZ_VIN_EXPIRES, 0));
    gz_jw_kraw(w, "needs", "[\"app_running\"]");
    gz_jw_kbool(w, "last_try_failed", failed);
    its_channel(a, w, o);
    if (replayed) gz_jw_kbool(w, "replayed", 1);
    gz_jw_end_obj(w);
}

/* ---- the list (17, 9) -------------------------------------------------------------------- */

typedef struct { const gzp_view_obj_t *o; uint64_t at, n; } row_t;

/* 1 when x comes before y: the newest first, then by id, so that the order is the same at every call. */
static int before(const row_t *x, const row_t *y)
{
    if (x->at != y->at) return x->at > y->at;
    if (x->n != y->n) return x->n > y->n;
    return strcmp(x->o->id, y->o->id) < 0;
}

static size_t rows_of(const gzp_api_t *a, row_t *r, int invoices, const char *dir, const char *state)
{
    size_t n = 0;
    for (size_t i = 0; i < a->view.n; i++) {
        const gzp_view_obj_t *o = &a->view.obj[i];
        int sent = o->kind == GZ_VIEW_PAYMENT;
        const char *st;
        row_t x;
        size_t j;
        if (!sent && o->kind != GZ_VIEW_INVOICE) continue;
        if (invoices) {
            if (sent || !is_open(o)) continue;
        } else {
            if (!(st = pay_state(o))) continue;   /* an invoice nobody paid */
            if (dir && strcmp(dir, sent ? "sent" : "received") != 0) continue;
            if (state && strcmp(state, st) != 0) continue;
        }
        x.o = o;
        x.at = made_at(a, o->id, &x.n);
        for (j = n++; j > 0 && before(&x, &r[j - 1]); j--) r[j] = r[j - 1];
        r[j] = x;
    }
    return n;
}

static const char *query(const gz_api_call *c, const char *k)
{
    for (int i = 0; i < c->nquery; i++)
        if (strcmp(c->query_name[i], k) == 0) return c->query_value[i];
    return NULL;
}

/* An amount the node gives, else null: never a 0 in its place. */
static void amount_or_null(gz_jw *w, const char *k, const gzp_view_obj_t *o, uint64_t type, int shown)
{
    uint64_t v = num(o, type, UINT64_MAX);
    if (shown && v != UINT64_MAX) gz_jw_kint(w, k, (int64_t)v);
    else gz_jw_knull(w, k);
}

static void channel_json(const gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *ch)
{
    char fid[GZP_VIEW_ID_MAX + 1];
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", ch->id);
    gz_jw_kstr(w, "state", channel_word(ch));
    gz_jw_kstr(w, "factory_id", txt(ch, GZ_VCH_FACTORY_ID, fid, sizeof fid) ? fid : NULL);
    amount_or_null(w, "balance_sat", ch, GZ_VCH_CAN_SEND, 1);   /* no part is kept back: D-payapi-6 */
    amount_or_null(w, "can_send_sat", ch, GZ_VCH_CAN_SEND, pays(ch));   /* a channel that is shut sends nothing, whatever it holds */
    amount_or_null(w, "can_receive_sat", ch, GZ_VCH_CAN_RECEIVE, pays(ch));
    gz_jw_kint(w, "sending_sat", (int64_t)on_the_way(a, ch->id, 1));
    gz_jw_kint(w, "receiving_sat", (int64_t)on_the_way(a, ch->id, 0));
    gz_jw_kbool(w, "host_online", num(ch, GZ_VCH_PEER_ONLINE, 0) == 1);
    gz_jw_kbool(w, "live", pays(ch));
    gz_jw_end_obj(w);
}

static int list(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    static row_t r[GZP_VIEW_MAX];   /* the loop's one thread */
    const char *cursor = query(c, "cursor"), *lim = query(c, "limit");
    const gzp_view_obj_t *ch[CHANNELS];
    size_t nch = channels_of(a, ch, CHANNELS);
    size_t n = rows_of(a, r, 0, query(c, "direction"), query(c, "state")), from = 0, limit = lim ? strtoul(lim, NULL, 10) : 50, i;
    if (cursor) {                   /* the last item returned (9) */
        while (from < n && strcmp(r[from].o->id, cursor) != 0) from++;
        if (from == n) return fail(err, 400, "bad_value", "?cursor");
        from++;
    }
    gz_jw_obj(w);
    gz_jw_key(w, "channel");
    if (nch) channel_json(a, w, ch[0]);
    else gz_jw_null(w);
    gz_jw_key(w, "other_channels");
    gz_jw_arr(w);
    for (i = 1; i < nch; i++) channel_json(a, w, ch[i]);
    gz_jw_end_arr(w);
    gz_jw_key(w, "items");
    gz_jw_arr(w);
    for (i = from; i < n && i - from < limit; i++) payment_json(a, w, r[i].o, 0);
    gz_jw_end_arr(w);
    gz_jw_kstr(w, "next_cursor", i < n && i > from ? r[i - 1].o->id : NULL);
    gz_jw_key(w, "as_of");
    gz_jw_obj(w);
    gz_jw_kint(w, "height", a->chain && a->chain->have_tip ? (int64_t)a->chain->tip.height : 0);
    gz_jw_kint(w, "at", (int64_t)now_s());
    gz_jw_end_obj(w);
    n = rows_of(a, r, 1, NULL, NULL);
    gz_jw_key(w, "open_invoices");
    gz_jw_arr(w);
    for (i = 0; i < n; i++) invoice_json(a, w, r[i].o, 0);
    gz_jw_end_arr(w);
    gz_jw_end_obj(w);
    return 200;
}

/* ---- an invoice, for showing it ------------------------------------------------------------ */

/* The person's text as an invoice string: no blanks around it, no "lightning:" before it. 1 and the string in out;
 * 0 empty; -1 no invoice (too long, or a character no invoice has: none of it goes any further). */
static int tidy(const gz_json *v, char out[GZ_PAY_INV_STR])
{
    const char *s, *e;
    static const char SCHEME[] = "lightning:";
    size_t k;
    out[0] = 0;
    if (!v || v->type != GZ_JSON_STR) return -1;
    s = v->s;
    e = s + v->len;
    while (s < e && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')) s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    for (k = 0; s + k < e && SCHEME[k] && (s[k] | 0x20) == SCHEME[k]; k++) {}
    if (!SCHEME[k]) s += k;
    if (s == e) return 0;
    if ((size_t)(e - s) >= GZ_PAY_INV_STR) return -1;
    for (const char *q = s; q < e; q++)
        if (!((*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z'))) return -1;
    memcpy(out, s, (size_t)(e - s));
    out[e - s] = 0;
    return 1;
}

static void read_shown(const char *s, shown_t *x)
{
    bolt11_invoice_t *b = calloc(1, sizeof *b);
    memset(x, 0, sizeof *x);
    if (!b) return;
    if (bolt11_decode((secp256k1_context *)secp256k1_context_static, s, b) == 1) {
        x->read = 1;
        x->amount_msat = b->has_amount ? b->amount_msat : 0;
        x->expires_at = (uint64_t)b->timestamp + b->expiry;
        memcpy(x->payee, b->payee_pubkey, 33);
        memcpy(x->hash, b->payment_hash, 32);
        if (!b->has_description_hash) {
            memcpy(x->note, b->description, sizeof x->note);
            x->note[sizeof x->note - 1] = 0;
        }
        if (b->n_hints == 1 && b->hints[0].n_hops == 1 && b->min_final_cltv_expiry >= 0) {
            const bolt11_hop_hint_t *h = &b->hints[0].hops[0];
            x->fee_msat = gz_pay_fee_msat(x->amount_msat, h->fee_base_msat, h->fee_ppm);
            x->back_in = (uint32_t)b->min_final_cltv_expiry + h->cltv_expiry_delta + GZ_PAY_PAD;
        }
    }
    OPENSSL_cleanse(b, sizeof *b);
    free(b);
}

static uint64_t up_to_sat(uint64_t msat) { return msat / 1000u + (msat % 1000u ? 1u : 0u); }

static uint64_t limit_of(uint64_t amount_sat)
{
    uint64_t l = amount_sat / (1000000u / ROUTING_PPM);
    return l < ROUTING_LEAST_SAT ? ROUTING_LEAST_SAT : l > ROUTING_MOST_SAT ? ROUTING_MOST_SAT : l;
}

/* A refusal's numbers (8: both, the one asked for and the one there is), for a reason the node gives without them. */
static void numbers(gzp_api_t *a, const char *reason, uint64_t asked_sat, uint64_t fee_sat, uint64_t limit_sat, char params[700])
{
    const gzp_view_obj_t *ch = channel(a);
    if (!strcmp(reason, "not_enough_balance"))
        snprintf(params, 700, "{\"needed_sat\":%llu,\"can_send_sat\":%llu}", (unsigned long long)(asked_sat + fee_sat),
                 (unsigned long long)(ch ? num(ch, GZ_VCH_CAN_SEND, 0) : 0));
    else if (!strcmp(reason, "above_receivable"))
        snprintf(params, 700, "{\"amount_sat\":%llu,\"can_receive_sat\":%llu}", (unsigned long long)asked_sat,
                 (unsigned long long)(ch ? num(ch, GZ_VCH_CAN_RECEIVE, 0) : 0));
    else if (!strcmp(reason, "over_routing_limit"))
        snprintf(params, 700, "{\"fee_sat\":%llu,\"limit_sat\":%llu}", (unsigned long long)fee_sat, (unsigned long long)limit_sat);
    else if (!strcmp(reason, "not_live") && ch)   /* the channel's own state, or, where that is live, the invoice's host (D-payapi-8) */
        snprintf(params, 700, "{\"channel_state\":\"%s\"}", channel_word(ch));
    else if (!strcmp(reason, "too_many_pending"))
        snprintf(params, 700, "{\"most\":%u}", GZ_CHE_MAX_EACH_WAY);
    else if (!strcmp(reason, "records_full") && params[0] == '{') return;   /* the node's: pending, free_at, free_block */
    else snprintf(params, 700, "{}");
}

/* ---- reviews --------------------------------------------------------------------------------- */

static review_t *review_find(gzp_pay_t *p, const gz_json *id)
{
    if (!id || id->type != GZ_JSON_STR || id->len != 35) return NULL;
    for (int i = 0; i < REVIEWS; i++)
        if (p->rev[i].used && CRYPTO_memcmp(p->rev[i].id, id->s, 35) == 0)
            return gzp_mono_ms() - p->rev[i].made_ms < p->review_ms ? &p->rev[i] : NULL;
    return NULL;
}

/* A new review in the place of an unused or the oldest one; its id, or NULL. */
static const char *review_make(gzp_pay_t *p, const held_t *h)
{
    review_t *r = &p->rev[0];
    uint8_t rnd[16];
    for (int i = 0; i < REVIEWS; i++) {
        if (!p->rev[i].used) {
            r = &p->rev[i];
            break;
        }
        if (p->rev[i].made_ms < r->made_ms) r = &p->rev[i];
    }
    memset(r, 0, sizeof *r);
    if (RAND_bytes(rnd, sizeof rnd) != 1) return NULL;
    r->used = 1;
    r->made_ms = gzp_mono_ms();
    memcpy(r->id, "rv_", 3);
    for (int i = 0; i < 16; i++) snprintf(r->id + 3 + 2 * i, 3, "%02x", rnd[i]);
    memcpy(r->invoice, h->invoice, sizeof r->invoice);
    r->amount_sat = h->amount_sat;
    r->total_sat = h->total_sat;
    r->limit_sat = h->limit_sat;
    return r->id;
}

/* ---- commands -------------------------------------------------------------------------------- */

typedef struct { uint8_t b[GZ_PAY_INV_STR + 64]; size_t at; int bad; } args_t;

static void put(args_t *x, uint64_t type, const void *v, size_t n)
{
    if (gz_rec_put(x->b, sizeof x->b, &x->at, type, v, n) != GZ_OK) x->bad = 1;
}

static void put64(args_t *x, uint64_t type, uint64_t v)
{
    uint8_t b[8];
    gz_put_u64(b, v);
    put(x, type, b, 8);
}

static held_t *held_find(gzp_pay_t *p, const char *rid)
{
    for (int i = 0; rid && i < CALLS; i++)
        if (p->held[i].kind != K_FREE && strcmp(p->held[i].rid, rid) == 0) return &p->held[i];
    return NULL;
}

static void held_end(held_t *h)
{
    if (h) OPENSSL_cleanse(h, sizeof *h);
}

/* A place for a call about to be held. One older than any call may be held was dropped with its node. */
static held_t *held_new(gzp_pay_t *p, int kind, const char *rid)
{
    uint64_t now = gzp_mono_ms();
    for (int i = 0; i < CALLS; i++) {
        held_t *h = &p->held[i];
        if (h->kind != K_FREE && now - h->at_ms <= 2u * GZP_API_HELD_MS) continue;
        memset(h, 0, sizeof *h);
        h->kind = kind;
        h->at_ms = now;
        snprintf(h->rid, sizeof h->rid, "%s", rid);
        return h;
    }
    return NULL;
}

/* The command to the node. `h` is this call's own; it may be answered, and freed, before this returns. */
static int send(gzp_api_t *a, const gz_api_call *c, held_t *h, uint16_t code, const args_t *x, gz_api_error *err)
{
    int st;
    if (c->phase == GZ_API_PHASE_CHECK || x->bad) {   /* nothing reaches the node before the passphrase is checked */
        held_end(h);
        return fail(err, 500, "internal", NULL);
    }
    st = gzp_api_send_command(a, c, code, x->b, x->at, err);
    if (st != GZ_API_HELD) held_end(h);
    return st;
}

static int busy(gz_api_error *err)
{
    gz_api_err_set(err, "rate_limited", NULL, "{\"retry_after_s\":1}");
    return 429;
}

/* ---- POST /payments/decode -------------------------------------------------------------------- */

static void decode_json(gzp_api_t *a, held_t *h, gz_jw *w)
{
    const shown_t *s = &h->shown;
    const gzp_view_obj_t *ch = channel(a);
    const char *why = h->reason[0] ? h->reason : NULL, *id = why ? NULL : review_make(a->pay, h);
    int valid = s->read && !(why && (!strcmp(why, "wrong_network") || !strcmp(why, "not_an_invoice") || !strcmp(why, "empty")));
    uint32_t tip = a->chain && a->chain->have_tip ? a->chain->tip.height : 0;
    gz_jw_obj(w);
    gz_jw_kbool(w, "valid", valid);
    gz_jw_kbool(w, "can_pay", id != NULL);
    gz_jw_kstr(w, "reason", why);
    gz_jw_kstr(w, "message", why ? gz_error_message(why) : NULL);
    gz_jw_kraw(w, "params", why && h->params[0] == '{' ? h->params : "{}");
    if (valid && s->amount_msat) gz_jw_kint(w, "amount_sat", (int64_t)up_to_sat(s->amount_msat));
    else gz_jw_knull(w, "amount_sat");
    if (valid && s->note[0]) gz_jw_text(w, "note", s->note, "sender", NOTE_MAX);
    else gz_jw_knull(w, "note");
    if (valid) {
        char hex[67];
        for (int i = 0; i < 33; i++) snprintf(hex + 2 * i, 3, "%02x", s->payee[i]);
        gz_jw_kstr(w, "payee", hex);
    } else {
        gz_jw_knull(w, "payee");
    }
    gz_jw_key(w, "fee");
    if (id) {
        gz_jw_obj(w);
        gz_jw_kint(w, "host_fee_sat", (int64_t)(h->total_sat - h->amount_sat));
        gz_jw_kint(w, "route_fee_max_sat", 0);   /* inside the host: no way beyond it is paid for */
        gz_jw_kint(w, "total_max_sat", (int64_t)h->total_sat);
        gz_jw_kint(w, "routing_limit_ppm", ROUTING_PPM);
        gz_jw_end_obj(w);
    } else {
        gz_jw_null(w);
    }
    date_by_block(a, w, "back_by", id && tip && s->back_in ? tip + s->back_in : 0);
    if (valid) gz_jw_kint(w, "expires_at", (int64_t)s->expires_at);
    else gz_jw_knull(w, "expires_at");
    if (ch) amount_or_null(w, "can_send_sat", ch, GZ_VCH_CAN_SEND, pays(ch));
    else gz_jw_knull(w, "can_send_sat");
    gz_jw_kstr(w, "review_id", id);
    gz_jw_end_obj(w);
}

static int decode(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    char inv[GZ_PAY_INV_STR], rid[40];
    uint8_t rnd[12];
    int got = tidy(gz_json_get(c->body, "invoice"), inv);
    gz_api_call k = *c;
    args_t x;
    held_t *h;
    if (RAND_bytes(rnd, sizeof rnd) != 1) return fail(err, 500, "internal", NULL);
    memcpy(rid, "gzp-", 4);
    for (int i = 0; i < 12; i++) snprintf(rid + 4 + 2 * i, 3, "%02x", rnd[i]);
    if (!(h = held_new(a->pay, K_DECODE, rid))) return busy(err);
    if (got == 1) read_shown(inv, &h->shown);
    if (!h->shown.read) {   /* not worth the node's time, and nothing of it goes to the node */
        snprintf(h->reason, sizeof h->reason, "%s", got == 0 ? "empty" : "not_an_invoice");
        decode_json(a, h, w);
        held_end(h);
        return 200;
    }
    memcpy(h->invoice, inv, sizeof h->invoice);
    h->amount_sat = up_to_sat(h->shown.amount_msat);
    h->limit_sat = limit_of(h->amount_sat);
    memset(&x, 0, sizeof x);
    put64(&x, 14, h->limit_sat * 1000u);
    put(&x, 20, inv, strlen(inv));
    k.request_id = rid;
    k.digest = NULL;   /* not the client's: no id is kept */
    return send(a, &k, h, GZ_CMD_PAY_CHECK, &x, err);
}

/* ---- POST /payments ----------------------------------------------------------------------------- */

/* The view id of the payment a request id makes (gazpacho/view.h, kind 11). */
static void pay_id(const char *rid, char out[24])
{
    uint8_t d[32];
    SHA256((const uint8_t *)rid, strlen(rid), d);
    memcpy(out, "pay_", 4);
    for (int i = 0; i < 8; i++) snprintf(out + 4 + 2 * i, 3, "%02x", d[i]);
}

/* What the request lacks for a new payment: 0 nothing, and *rp its review; else the status, and *code and *at. */
static int lacks(gzp_pay_t *p, const gz_api_call *c, review_t **rp, const char **code, const char **at)
{
    const gz_json *am = gz_json_get(c->body, "confirm_amount_sat"), *to = gz_json_get(c->body, "confirm_total_max_sat");
    char inv[GZ_PAY_INV_STR];
    review_t *r = review_find(p, gz_json_get(c->body, "review_id"));
    *rp = r;
    *at = "/review_id";
    *code = "review_expired";
    if (!r || tidy(gz_json_get(c->body, "invoice"), inv) != 1 || strcmp(inv, r->invoice) != 0) return 409;
    *code = "confirm_mismatch";
    *at = "/confirm_amount_sat";
    if (!am || am->type != GZ_JSON_INT || am->i < 0 || (uint64_t)am->i != r->amount_sat) return 409;
    *at = "/confirm_total_max_sat";
    if (!to || to->type != GZ_JSON_INT || to->i < 0 || (uint64_t)to->i != r->total_sat) return 409;
    *code = "missing_field";
    *at = "/passphrase";
    if (!gz_json_get(c->body, "passphrase")) return 400;
    *code = NULL;
    *at = NULL;
    return 0;
}

/* 1 if the payment in view under this request id is of the request's own invoice and amount. */
static int same_payment(const gzp_view_obj_t *o, const gz_api_call *c)
{
    const gz_json *am = gz_json_get(c->body, "confirm_amount_sat");
    gz_bytes_t all = {o->bytes, o->len}, h;
    char inv[GZ_PAY_INV_STR];
    shown_t x;
    if (tidy(gz_json_get(c->body, "invoice"), inv) != 1 || !am || am->type != GZ_JSON_INT || am->i < 0) return 0;
    read_shown(inv, &x);
    return x.read && gz_rec_find(all, GZ_VPY_HASH, &h) == 1 && h.len == 32 && memcmp(h.data, x.hash, 32) == 0 &&
           (uint64_t)am->i == num(o, GZ_VPY_AMOUNT, UINT64_MAX);
}

static int pay(gzp_api_t *a, const gz_api_call *c, gz_api_error *err)
{
    const gzp_view_obj_t *o;
    gzp_pay_t *p = a->pay;
    review_t *r;
    const char *code, *at;
    char id[24];
    int st = lacks(p, c, &r, &code, &at), made;
    held_t *h;
    args_t x;
    pay_id(c->request_id, id);
    made = (o = gzp_view_find(&a->view, GZ_VIEW_PAYMENT, id)) != NULL;
    if (c->phase == GZ_API_PHASE_CHECK) {
        if (!st || made) return 0;
        gz_api_err_set(err, code, at, NULL);
        if (!strcmp(code, "confirm_mismatch"))
            snprintf(err->params, sizeof err->params, "{\"expected\":%llu,\"got\":%lld}",
                     (unsigned long long)(!strcmp(at, "/confirm_amount_sat") ? r->amount_sat : r->total_sat),
                     (long long)gz_json_get(c->body, at + 1)->i);
        return st;
    }
    memset(&x, 0, sizeof x);
    if (st || made) {
        /* A retry (7.4), or a request that pays nothing: the node's table of request ids says which, asked with a
         * command that cannot pay, and with no invoice in it. */
        if (!(h = held_new(p, K_ASK, c->request_id))) return busy(err);
        /* an id the node's table no longer has, whose payment is in view: that payment is the answer, or the id is
         * another request's. Never "look again, then pay": it was made. */
        h->same = made && same_payment(o, c);
        h->or_status = made ? 409 : st;
        h->or_code = made ? "request_id_reused" : code;
        put64(&x, 14, 0);
        put(&x, 20, "-", 1);
        return send(a, c, h, GZ_CMD_PAY_CHECK, &x, err);
    }
    if (!(h = held_new(p, K_SEND, c->request_id))) return busy(err);
    h->amount_sat = r->amount_sat;
    h->total_sat = r->total_sat;
    h->limit_sat = r->limit_sat;
    put64(&x, 14, r->limit_sat * 1000u);
    put64(&x, 16, r->amount_sat);
    put64(&x, 18, r->total_sat);
    put(&x, 20, r->invoice, strlen(r->invoice));
    OPENSSL_cleanse(r, sizeof *r);   /* spent, whatever the node answers */
    return send(a, c, h, GZ_CMD_PAY_SEND, &x, err);
}

/* ---- POST /invoices ------------------------------------------------------------------------------ */

static int invoice(gzp_api_t *a, const gz_api_call *c, gz_api_error *err)
{
    const gz_json *am = gz_json_get(c->body, "amount_sat"), *ex = gz_json_get(c->body, "expires_in_s"),
                  *nt = gz_json_get(c->body, "note");
    held_t *h;
    args_t x;
    if (nt && nt->type != GZ_JSON_NULL && !(nt->type == GZ_JSON_STR && nt->len == 0)) {
        if (nt->type != GZ_JSON_STR) return fail(err, 400, "bad_value", "/note");
        gz_api_err_set(err, "not_in_this_release", "/note", "{\"release\":\"1.0.0\"}");   /* D-payapi-3 */
        return 501;
    }
    if (!am || am->type != GZ_JSON_INT || am->i < 1) return fail(err, 400, "bad_amount", "/amount_sat");
    if (!ex || ex->type != GZ_JSON_INT || (ex->i != 3600 && ex->i != 86400 && ex->i != 604800))
        return fail(err, 400, "bad_value", "/expires_in_s");
    if (!(h = held_new(a->pay, K_INVOICE, c->request_id))) return busy(err);
    h->amount_sat = (uint64_t)am->i;
    memset(&x, 0, sizeof x);
    put64(&x, 12, (uint64_t)am->i);
    put64(&x, 14, (uint64_t)ex->i);
    return send(a, c, h, GZ_CMD_PAY_INVOICE, &x, err);
}

/* ---- the calls, and the node's answers -------------------------------------------------------------- */

int gzp_pay_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gzp_view_obj_t *o;
    if (c->id < GZ_API_C_PAY_DECODE || c->id > GZ_API_C_INVOICE || !a->pay) return -1;
    if (!a->node_running) {
        gz_api_err_set(err, "node_stopped", NULL, "{\"reason\":\"rebuilding\"}");
        return 503;
    }
    switch (c->id) {
    case GZ_API_C_PAY_DECODE: return decode(a, c, w, err);
    case GZ_API_C_PAY_SEND: return pay(a, c, err);
    case GZ_API_C_PAYMENTS: return list(a, c, w, err);
    case GZ_API_C_PAYMENT:
        o = gzp_view_find(&a->view, GZ_VIEW_PAYMENT, c->path_id ? c->path_id : "");
        if (!o) o = gzp_view_find(&a->view, GZ_VIEW_INVOICE, c->path_id ? c->path_id : "");
        if (!o || (o->kind == GZ_VIEW_INVOICE && !num(o, GZ_VIN_STATE, 0))) return fail(err, 404, "not_found", NULL);
        payment_json(a, w, o, 0);
        return 200;
    case GZ_API_C_INVOICE_MAKE: return invoice(a, c, err);
    default:
        o = gzp_view_find(&a->view, GZ_VIEW_INVOICE, c->path_id ? c->path_id : "");
        if (!o) return fail(err, 404, "not_found", NULL);
        invoice_json(a, w, o, 0);
        return 200;
    }
}

/* The reason in a refusal's params ({"reason":"..."}), letters and _ alone; 0: none. */
static int reason_of(const char *params, char out[64])
{
    const char *s = strstr(params, "\"reason\":\"");
    size_t n = 0;
    if (!s) return 0;
    for (s += 10; (*s >= 'a' && *s <= 'z') || *s == '_'; s++)
        if (n < 63) out[n++] = *s;
    out[n] = 0;
    return *s == '"' && n > 0 && n < 63;
}

void gzp_pay_result(gzp_api_t *a, int call, const char *rid, int *status, char *code, char *params)
{
    held_t *h;
    char why[64];
    int refused;
    if (call < GZ_API_C_PAY_DECODE || call > GZ_API_C_INVOICE || !a->pay || !(h = held_find(a->pay, rid))) return;
    refused = *status == 409 && !strcmp(code, "refused") && reason_of(params, why);
    if (h->kind == K_ASK) {
        int known = strstr(params, "\"replayed\":true") != NULL || !strcmp(code, "request_id_reused");
        if (!known && h->same) {
            h->kind = K_MADE;          /* gzp_pay_answer writes it */
            *status = 200;
            code[0] = 0;
            snprintf(params, 700, "{}");
            return;
        }
        if (!known) {
            *status = h->or_status;
            snprintf(code, 64, "%s", h->or_code);
            snprintf(params, 700, "{}");
        }
        held_end(h);
        return;
    }
    if (refused) {
        uint64_t fee = h->kind == K_DECODE ? up_to_sat(h->shown.amount_msat + h->shown.fee_msat) - h->amount_sat
                                           : h->total_sat > h->amount_sat ? h->total_sat - h->amount_sat : 0;
        if (!strcmp(why, "no_channel") && channel(a)) snprintf(why, sizeof why, "not_live");   /* it has one, not running */
        snprintf(code, 64, "%s", why);
        numbers(a, why, h->amount_sat, fee, h->limit_sat, params);
    }
    if (h->kind == K_DECODE) {
        const char *t = strstr(params, "\"total_sat\":");
        if (refused) {                 /* an answer, not an error: it says why */
            memcpy(h->reason, why, sizeof h->reason);
            snprintf(h->params, sizeof h->params, "%s", params);
            *status = 200;
            code[0] = 0;
            return;                    /* gzp_pay_answer writes it */
        }
        if (*status == 200 && t) {
            h->total_sat = strtoull(t + 12, NULL, 10);
            if (h->total_sat >= h->amount_sat) return;
        }
        if (*status == 200) *status = 500, snprintf(code, 64, "internal");
    }
    if (*status >= 400) held_end(h);
}

int gzp_pay_answer(gzp_api_t *a, int call, const char *rid, const char *object, int replayed, gz_jw *w)
{
    held_t *h;
    const gzp_view_obj_t *o;
    char made[24];
    if (call < GZ_API_C_PAY_DECODE || call > GZ_API_C_INVOICE || !a->pay) return 0;
    h = held_find(a->pay, rid);
    if (call == GZ_API_C_PAY_DECODE) {
        if (h) decode_json(a, h, w);
        held_end(h);
        return 1;
    }
    if (h && h->kind == K_MADE) {
        pay_id(rid, made);
        object = made;
        replayed = 1;
    }
    held_end(h);
    o = object ? gzp_view_find(&a->view, call == GZ_API_C_PAY_SEND ? GZ_VIEW_PAYMENT : GZ_VIEW_INVOICE, object) : NULL;
    if (o && call == GZ_API_C_PAY_SEND) payment_json(a, w, o, replayed);
    else if (o) invoice_json(a, w, o, replayed);
    return 1;
}

void gzp_pay_give_up(gzp_api_t *a, int call, const char *rid)
{
    if (call >= GZ_API_C_PAY_DECODE && call <= GZ_API_C_INVOICE && a->pay) held_end(held_find(a->pay, rid));
}

/* SPDX-License-Identifier: MIT */
/* TEST ONLY. The payment calls of the fake backend (spec/local-api.md 17; fake_backend.h): one channel, its payments
 * and invoices in memory, for the server's tests, the fuzz target and the interface's tests. It is not a wallet and
 * moves nothing. Served only with gz_api_config.payment_calls (gz-api-fake --payments).
 *
 * A story's lines (gz_fake_pay_cmd) put the channel and the newest payment in any state of 17.2, so that the page can be
 * read against the table of docs/ux/PAYMENT-STATES.md.
 *
 * An invoice here is "lntbs", an amount in satoshis, "n1fake" and letters or digits. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fake_backend.h"
#include "gazpacho/api_json.h"

const char *gz_error_message(const char *code);   /* ports/api/util.c */

#define NOW 1794434400
#define TIP 330437
#define LIMIT_PPM 10000

static int fail(gz_api_error *err, int status, const char *code, const char *at)
{
    gz_api_err_set(err, code, at, NULL);
    return status;
}

static int64_t amount_of(const char *s)
{
    char *end;
    long long v;
    if (strncmp(s, "lntbs", 5) != 0 || !isdigit((unsigned char)s[5])) return 0;
    v = strtoll(s + 5, &end, 10);
    return strncmp(end, "n1fake", 6) == 0 && v > 0 && v <= 1000000000 ? v : 0;
}

static void back_by(gz_jw *w, int pending)
{
    if (!pending) {
        gz_jw_knull(w, "back_by");
        return;
    }
    gz_jw_kraw(w, "back_by", "{\"kind\":\"payment_back_by\",\"due_height\":330581,\"blocks_left\":144,\"due_at_estimate\":1794520800,"
                             "\"at_zero\":{\"code\":\"step_deadline_passes\",\"needs\":[\"app_running\"]},\"source\":\"worked_out\","
                             "\"provenance\":{\"code\":\"payment_deadline\",\"inputs\":{}},\"state\":\"ok\"}");
}

/* It pays and receives, or will when its host is back (program/api_pay.c pays()). */
static int pays(const gz_fake *f) { return strcmp(f->pay_state, "live") == 0 || strcmp(f->pay_state, "host_offline") == 0; }

static int is_in(const gz_fake_pay *p, const char *a, const char *b) { return strcmp(p->state, a) == 0 || strcmp(p->state, b) == 0; }

/* Nobody has paid it, or the last try came to nothing: it can be paid. */
static int is_open(const gz_fake_pay *p) { return p->in && is_in(p, "open", "failed"); }

static void payment(const gz_fake *f, gz_jw *w, const gz_fake_pay *p)
{
    int failed = strcmp(p->state, "failed") == 0;
    const char *why = !failed ? NULL : p->in ? "payment_not_received" : p->reason[0] ? p->reason : "payment_failed";
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", p->id);
    gz_jw_kstr(w, "direction", p->in ? "received" : "sent");
    gz_jw_kstr(w, "state", p->state);
    gz_jw_kint(w, "amount_sat", p->amount);
    if (p->in || failed) gz_jw_knull(w, "fee_sat");
    else gz_jw_kint(w, "fee_sat", p->fee);
    if (failed) gz_jw_knull(w, "total_sat");
    else gz_jw_kint(w, "total_sat", p->amount + p->fee);
    gz_jw_kint(w, "at", p->at);
    back_by(w, strcmp(p->state, "pending") == 0 || strcmp(p->state, "stuck") == 0);
    gz_jw_kbool(w, "may_need_chain", strcmp(p->state, "stuck") == 0);
    gz_jw_kstr(w, "reason", why);
    gz_jw_kstr(w, "message", why ? gz_error_message(why) : NULL);
    gz_jw_kstr(w, "channel_state", f->pay_state);
    gz_jw_end_obj(w);
}

static void invoice(const gz_fake *f, gz_jw *w, const gz_fake_pay *p)
{
    char d[300];
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", p->id);
    gz_jw_kstr(w, "invoice", p->invoice);
    gz_jw_kint(w, "amount_sat", p->amount);
    gz_jw_kstr(w, "state", is_open(p) ? "open" : p->state);
    gz_jw_kint(w, "at", p->at);
    snprintf(d, sizeof d, "{\"kind\":\"invoice_expires\",\"due_height\":null,\"blocks_left\":null,\"due_at_estimate\":%lld,"
                          "\"at_zero\":{\"code\":\"invoice_unpayable\",\"needs\":[]},\"source\":\"worked_out\","
                          "\"provenance\":{\"code\":\"invoice_expiry\",\"inputs\":{}},\"state\":\"ok\"}", (long long)p->expires);
    gz_jw_kraw(w, "expires", d);
    gz_jw_kraw(w, "needs", "[\"app_running\"]");
    gz_jw_kbool(w, "last_try_failed", strcmp(p->state, "failed") == 0);
    gz_jw_kstr(w, "channel_state", f->pay_state);
    gz_jw_end_obj(w);
}

static gz_fake_pay *find(gz_fake *f, const char *id)
{
    for (int i = 0; id && i < f->pay_n; i++)
        if (strcmp(f->pays[i].id, id) == 0) return &f->pays[i];
    return NULL;
}

static gz_fake_pay *add(gz_fake *f, int in, int64_t amount, const char *state)
{
    gz_fake_pay *p;
    if (f->pay_n == GZ_FAKE_PAYS) return NULL;
    p = &f->pays[f->pay_n++];
    memset(p, 0, sizeof *p);
    snprintf(p->id, sizeof p->id, "%s_%016x", in ? "inv" : "pay", (unsigned)f->pay_n);
    p->in = in;
    p->amount = amount;
    p->at = NOW + f->pay_n;
    snprintf(p->state, sizeof p->state, "%s", state);
    return p;
}

static int64_t on_the_way(const gz_fake *f, int in)
{
    int64_t n = 0;
    for (int i = 0; i < f->pay_n; i++)
        if (f->pays[i].in == in && is_in(&f->pays[i], "pending", "stuck"))
            n += f->pays[i].amount + f->pays[i].fee;
    return n;
}

static void decode(gz_fake *f, const gz_api_call *c, gz_jw *w)
{
    const gz_json *v = gz_json_get(c->body, "invoice");
    const char *s = v && v->type == GZ_JSON_STR ? v->s : "", *why = NULL;
    int64_t amount = amount_of(s), fee = amount / 1000;
    char params[120] = "{}";
    if (!*s) why = "empty";
    else if (!amount || strlen(s) >= sizeof f->review_invoice) why = "not_an_invoice";
    else if (f->pay_reason[0]) why = f->pay_reason;
    else if (f->pay_none) why = "no_channel";
    else if (!pays(f)) why = "not_live";
    else if (amount + fee > f->pay_balance) {
        why = "not_enough_balance";
        snprintf(params, sizeof params, "{\"needed_sat\":%lld,\"can_send_sat\":%lld}", (long long)(amount + fee), (long long)f->pay_balance);
    }
    if (why && strcmp(why, "not_live") == 0) snprintf(params, sizeof params, "{\"channel_state\":\"%s\"}", f->pay_state);
    gz_jw_obj(w);
    gz_jw_kbool(w, "valid", amount > 0);
    gz_jw_kbool(w, "can_pay", !why);
    gz_jw_kstr(w, "reason", why);
    gz_jw_kstr(w, "message", why ? gz_error_message(why) : NULL);
    gz_jw_kraw(w, "params", params);
    if (amount) gz_jw_kint(w, "amount_sat", amount);
    else gz_jw_knull(w, "amount_sat");
    if (amount && !strstr(s, "nonote")) gz_jw_text(w, "note", "<img src=x onerror=alert(1)> Two coffees", "sender", 640);
    else gz_jw_knull(w, "note");
    if (amount) gz_jw_kstr(w, "payee", "02c7e1b2a4d6f8091a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f708192");
    else gz_jw_knull(w, "payee");
    gz_jw_key(w, "fee");
    if (why) {
        gz_jw_null(w);
    } else {
        gz_jw_obj(w);
        gz_jw_kint(w, "host_fee_sat", fee);
        gz_jw_kint(w, "route_fee_max_sat", 0);
        gz_jw_kint(w, "total_max_sat", amount + fee);
        gz_jw_kint(w, "routing_limit_ppm", LIMIT_PPM);
        gz_jw_end_obj(w);
    }
    back_by(w, !why);
    if (amount) gz_jw_kint(w, "expires_at", NOW + 3600);
    else gz_jw_knull(w, "expires_at");
    if (!f->pay_none && pays(f)) gz_jw_kint(w, "can_send_sat", f->pay_balance);
    else gz_jw_knull(w, "can_send_sat");
    if (why) {
        gz_jw_knull(w, "review_id");
    } else {
        snprintf(f->review, sizeof f->review, "rv_%032d", ++f->reviews);
        snprintf(f->review_invoice, sizeof f->review_invoice, "%s", s);
        gz_jw_kstr(w, "review_id", f->review);
    }
    gz_jw_end_obj(w);
}

static int pay(gz_fake *f, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gz_json *rv = gz_json_get(c->body, "review_id"), *iv = gz_json_get(c->body, "invoice"),
                  *am = gz_json_get(c->body, "confirm_amount_sat"), *to = gz_json_get(c->body, "confirm_total_max_sat");
    int64_t amount = amount_of(f->review_invoice), fee = amount / 1000;
    gz_fake_pay *p;
    if (!f->review[0] || !rv || strcmp(rv->s, f->review) != 0 || !iv || strcmp(iv->s, f->review_invoice) != 0)
        return fail(err, 409, "review_expired", "/review_id");
    if (!am || am->i != amount) return fail(err, 409, "confirm_mismatch", "/confirm_amount_sat");
    if (!to || to->i != amount + fee) return fail(err, 409, "confirm_mismatch", "/confirm_total_max_sat");
    if (!gz_json_get(c->body, "passphrase")) return fail(err, 400, "missing_field", "/passphrase");
    if (c->phase == GZ_API_PHASE_CHECK) return 0;
    f->review[0] = 0;
    if (f->pay_refuse[0]) return fail(err, 409, f->pay_refuse, NULL);
    if (!(p = add(f, 0, amount, "pending"))) return fail(err, 409, "records_full", NULL);
    p->fee = fee;
    f->pay_balance -= amount + fee;
    payment(f, w, p);
    return 202;
}

static int make(gz_fake *f, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gz_json *am = gz_json_get(c->body, "amount_sat"), *ex = gz_json_get(c->body, "expires_in_s");
    gz_fake_pay *p;
    if (gz_json_get(c->body, "note")) return fail(err, 501, "not_in_this_release", "/note");
    if (!am || am->i < 1) return fail(err, 400, "bad_amount", "/amount_sat");
    if (!ex || (ex->i != 3600 && ex->i != 86400 && ex->i != 604800)) return fail(err, 400, "bad_value", "/expires_in_s");
    if (f->pay_none) return fail(err, 409, "no_channel", NULL);
    if (!pays(f)) {
        gz_api_err_set(err, "not_live", NULL, "{\"channel_state\":\"%s\"}", f->pay_state);
        return 409;
    }
    if (am->i > f->pay_room) {
        gz_api_err_set(err, "above_receivable", NULL, "{\"amount_sat\":%lld,\"can_receive_sat\":%lld}", (long long)am->i, (long long)f->pay_room);
        return 409;
    }
    if (!(p = add(f, 1, am->i, "open"))) return fail(err, 409, "records_full", NULL);
    p->expires = NOW + ex->i;
    snprintf(p->invoice, sizeof p->invoice, "lntbs%lldn1fakequz%d", (long long)p->amount, f->pay_n);
    invoice(f, w, p);
    return 201;
}

static const char *query(const gz_api_call *c, const char *k)
{
    for (int i = 0; i < c->nquery; i++)
        if (strcmp(c->query_name[i], k) == 0) return c->query_value[i];
    return NULL;
}

static void amount(gz_jw *w, const char *k, int64_t v, int shown)
{
    if (shown) gz_jw_kint(w, k, v);
    else gz_jw_knull(w, k);
}

static void channel(const gz_fake *f, gz_jw *w, const char *id, const char *state, int64_t has, int first)
{
    int can = strcmp(state, "live") == 0 || strcmp(state, "host_offline") == 0, shown = !(first && f->pay_hidden);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "state", state);
    gz_jw_kstr(w, "factory_id", first && f->pay_factory[0] ? f->pay_factory : NULL);
    amount(w, "balance_sat", has, shown);
    amount(w, "can_send_sat", has, shown && can);
    amount(w, "can_receive_sat", f->pay_room, shown && can);
    gz_jw_kint(w, "sending_sat", first ? on_the_way(f, 0) : 0);
    gz_jw_kint(w, "receiving_sat", first ? on_the_way(f, 1) : 0);
    gz_jw_kbool(w, "host_online", strcmp(state, "host_offline") != 0);
    gz_jw_kbool(w, "live", can);
    gz_jw_end_obj(w);
}

static int list(gz_fake *f, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const char *dir = query(c, "direction"), *state = query(c, "state"), *lim = query(c, "limit"), *cur = query(c, "cursor");
    int limit = lim ? atoi(lim) : 50, n = 0, on = !cur, i;
    const char *last = NULL, *next = NULL;
    if (cur && !find(f, cur)) return fail(err, 400, "bad_value", "?cursor");
    gz_jw_obj(w);
    gz_jw_key(w, "channel");
    if (f->pay_none) {
        gz_jw_null(w);
    } else {
        channel(f, w, "chn_fake1", f->pay_state, f->pay_balance, 1);
    }
    gz_jw_key(w, "other_channels");
    gz_jw_arr(w);
    if (!f->pay_none && f->pay_other[0]) channel(f, w, "chn_fake2", f->pay_other, 7000, 0);
    gz_jw_end_arr(w);
    gz_jw_key(w, "items");
    gz_jw_arr(w);
    for (i = f->pay_n - 1; i >= 0; i--) {
        const gz_fake_pay *p = &f->pays[i];
        if (!on) {
            on = strcmp(p->id, cur) == 0;
            continue;
        }
        if (is_in(p, "open", "expired") || (dir && strcmp(dir, p->in ? "received" : "sent") != 0) ||
            (state && strcmp(state, p->state) != 0))
            continue;
        if (n == limit) {
            next = last;
            break;
        }
        payment(f, w, p);
        last = p->id;
        n++;
    }
    gz_jw_end_arr(w);
    gz_jw_kstr(w, "next_cursor", next);
    gz_jw_kraw(w, "as_of", "{\"height\":330437,\"at\":1794434400}");
    gz_jw_key(w, "open_invoices");
    gz_jw_arr(w);
    for (i = f->pay_n - 1; i >= 0; i--)
        if (is_open(&f->pays[i])) invoice(f, w, &f->pays[i]);
    gz_jw_end_arr(w);
    gz_jw_end_obj(w);
    return 200;
}

void gz_fake_pay_init(gz_fake *f)
{
    f->pay_balance = 50000;
    f->pay_room = 150000;
    snprintf(f->pay_state, sizeof f->pay_state, "live");
}

int gz_fake_pay_call(gz_fake *f, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    gz_fake_pay *p;
    int st;
    switch (c->id) {
    case GZ_API_C_PAY_DECODE:
        decode(f, c, w);
        return 200;
    case GZ_API_C_PAY_SEND:
        st = pay(f, c, w, err);
        break;
    case GZ_API_C_PAYMENTS: return list(f, c, w, err);
    case GZ_API_C_PAYMENT:
        p = find(f, c->path_id);
        if (!p || is_in(p, "open", "expired")) return fail(err, 404, "not_found", NULL);
        payment(f, w, p);
        return 200;
    case GZ_API_C_INVOICE_MAKE:
        st = make(f, c, w, err);
        break;
    case GZ_API_C_INVOICE:
        p = find(f, c->path_id);
        if (!p || !p->in) return fail(err, 404, "not_found", NULL);
        invoice(f, w, p);
        return 200;
    default: return -1;
    }
    if (st / 100 == 2 && f->srv) gz_api_notify(f->srv, "payments", NULL);
    return st;
}

/* The story's lines: -1 not one of these; else 1 when the payments changed. */
int gz_fake_pay_cmd(gz_fake *f, const char *line)
{
    int i;
    if (strncmp(line, "pay-reason ", 11) == 0) {          /* what the next reviews say; "-": nothing */
        snprintf(f->pay_reason, sizeof f->pay_reason, "%s", strcmp(line + 11, "-") == 0 ? "" : line + 11);
        return 0;
    }
    if (strncmp(line, "pay-refuse ", 11) == 0) {          /* what the next payments are refused with */
        snprintf(f->pay_refuse, sizeof f->pay_refuse, "%s", strcmp(line + 11, "-") == 0 ? "" : line + 11);
        return 0;
    }
    if (strcmp(line, "pay-none") == 0) {
        f->pay_none = 1;
        return 1;
    }
    if (strcmp(line, "pay-offline") == 0) line = "pay-channel host_offline";
    if (strncmp(line, "pay-channel ", 12) == 0) {         /* the channel's state; "STATE hidden": its amount not known */
        f->pay_hidden = strstr(line, " hidden") != NULL;
        snprintf(f->pay_state, sizeof f->pay_state, "%.*s", (int)strcspn(line + 12, " "), line + 12);
        return 1;
    }
    if (strncmp(line, "pay-other ", 10) == 0) {           /* a second channel, in this state */
        snprintf(f->pay_other, sizeof f->pay_other, "%s", line + 10);
        return 1;
    }
    if (strncmp(line, "pay-factory ", 12) == 0) {         /* the factory the channel is in; "-": not said */
        snprintf(f->pay_factory, sizeof f->pay_factory, "%s", strcmp(line + 12, "-") == 0 ? "" : line + 12);
        return 1;
    }
    if (strncmp(line, "pay-state ", 10) == 0 && f->pay_n) {   /* the newest payment or invoice; "failed REASON": why */
        gz_fake_pay *p = &f->pays[f->pay_n - 1];
        const char *why = strchr(line + 10, ' ');
        snprintf(p->state, sizeof p->state, "%.*s", (int)strcspn(line + 10, " "), line + 10);
        snprintf(p->reason, sizeof p->reason, "%s", why ? why + 1 : "");
        return 1;
    }
    for (i = f->pay_n - 1; i >= 0; i--) {
        gz_fake_pay *p = &f->pays[i];
        int out = !p->in && is_in(p, "pending", "stuck");
        if (strcmp(line, "pay-done") == 0 && out) {
            snprintf(p->state, sizeof p->state, "done");
            return 1;
        }
        if (strcmp(line, "pay-stuck") == 0 && out) {
            snprintf(p->state, sizeof p->state, "stuck");
            return 1;
        }
        if (strcmp(line, "pay-fail") == 0 && out) {
            snprintf(p->state, sizeof p->state, "failed");
            f->pay_balance += p->amount + p->fee;
            return 1;
        }
        if (strcmp(line, "pay-in") == 0 && is_open(p)) {
            snprintf(p->state, sizeof p->state, "done");
            f->pay_balance += p->amount;
            f->pay_room -= p->amount;
            return 1;
        }
    }
    return -1;
}

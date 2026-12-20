/* The idle lock in the program (spec/local-api.md 4.10; B0-4, B0-13): the
 * controller (core/lock) over the node (gazpacho/node_lock.h), on the
 * loop's one thread, which is also the node's serialisation.
 *
 *   - the timer runs on CLOCK_BOOTTIME (gzp_boot_ms) while the wallet is
 *     unlocked and the node runs; use is the API server's count
 *     (gz_api_use_seq: the person's marked requests and right passphrases);
 *   - the lock moment (IL-5) for both locks: the manual lock's call runs
 *     steps 1 and 2 and answers; the drop itself always happens in
 *     gzp_il_turn, in the same turn of the loop as the controller's final
 *     check, after the activity entry wallet_locked is saved;
 *   - the screen's reasons (IL-6) as JSON for GET /session and the status;
 *     the attention items idle_lock_waiting and lock_not_done (11.4).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "api.h"
#include "gzp.h"

#include "gazpacho/api.h"
#include "gazpacho/api_json.h"
#include "gazpacho/command.h"
#include "gazpacho/node_lock.h"
#include "gazpacho/view.h"
#include "gazpacho/envelope.h"

#include <stdio.h>
#include <string.h>

/* ---- the port: the node ---- */

static gz_node_t *node_of(gzp_api_t *a) { return a->node ? *a->node : NULL; }

static void p_freeze(void *ctx, int on)
{
    gzp_api_t *a = ctx;
    gz_node_t *n = node_of(a);
    if (!n) return;
    gz_node_il_freeze(n, on);
    gzp_log("idle-lock freeze=%d", on);
}

static void p_holds(void *ctx, gz_il_holds_t *h)
{
    gzp_api_t *a = ctx;
    gz_node_t *n = node_of(a);
    memset(h, 0, sizeof *h);
    if (n) gz_node_il_holds(n, h);
}

static uint32_t p_unreleased(void *ctx)
{
    gzp_api_t *a = ctx;
    gz_node_t *n = node_of(a);
    return n ? gz_node_il_unreleased(n) : 0;
}

/* A node command of the program's own (its result goes nowhere). */
static void own_command(gzp_api_t *a, const char *rid, uint16_t code, const uint8_t *args, size_t args_len)
{
    uint8_t buf[160], c2[2];
    size_t at = 0;
    if (!a->command || args_len > 96) return;
    gz_put_u16(c2, code);
    if (gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)rid, strlen(rid)) != GZ_OK ||
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_COMMAND, c2, 2) != GZ_OK ||
        (args_len && gz_rec_put(buf, sizeof buf, &at, 12, args, args_len) != GZ_OK))
        return;
    (void)a->command(a->command_ctx, buf, at);
}

/* IL-5 step 3: the payment engine's step at once. Inside an API call the
 * node is not entered again: the step runs at the start of the next turn. */
static void p_kick(void *ctx)
{
    gzp_api_t *a = ctx;
    if (a->il_in_call) {
        a->il_kick_due = 1;
        return;
    }
    own_command(a, "il-tick", GZ_CMD_CHAN_PAY_TICK, NULL, 0);
}

static gz_il_port_t port_of(gzp_api_t *a)
{
    gz_il_port_t p = {a, p_freeze, p_holds, p_unreleased, p_kick};
    return p;
}

/* ---- the screen's reasons (IL-6) ---- */

static const char *kind_name(uint8_t k)
{
    switch (k) {
    case GZ_IL_K_PAYMENT_CLAIM: return "payment_claim";
    case GZ_IL_K_EXIT_STEP: return "exit_step";
    case GZ_IL_K_FEE_SHORT: return "fee_short";
    case GZ_IL_K_CHAIN_IN_DOUBT: return "chain_in_doubt";
    default: return "unknown";
    }
}

static void hex8(char *out, const char *prefix, const uint8_t *b)
{
    static const char hx[] = "0123456789abcdef";
    size_t n = strlen(prefix), i;
    memcpy(out, prefix, n);
    for (i = 0; i < 8; i++) {
        out[n + 2 * i] = hx[b[i] >> 4];
        out[n + 2 * i + 1] = hx[b[i] & 15];
    }
    out[n + 16] = 0;
}

static uint32_t tip_of(gzp_api_t *a) { return a->chain && a->chain->have_tip ? a->chain->tip.height : 0; }

static void lobby_ids(gzp_api_t *a, gz_jw *w, const uint8_t (*scopes)[32], uint32_t n)
{
    gz_node_t *nd = node_of(a);
    uint32_t i;
    gz_jw_arr(w);
    for (i = 0; i < n && i < GZ_IL_MAX_LOBBIES; i++) {
        const char *id = nd ? gz_node_lobby_id(nd, scopes[i]) : NULL;
        if (id) gz_jw_str(w, id);
    }
    gz_jw_end_arr(w);
}

/* The items, in IL-6's order: the H3 items (the node gives them first),
 * then the round, then hosting. */
static void items_json(gzp_api_t *a, gz_jw *w, const gz_il_holds_t *h)
{
    uint32_t i, tip = tip_of(a);
    gz_jw_arr(w);
    for (i = 0; i < h->n_items && i < GZ_IL_MAX_ITEMS; i++) {
        const gz_il_item_t *it = &h->items[i];
        char id[24];
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", kind_name(it->kind));
        if (it->kind == GZ_IL_K_PAYMENT_CLAIM) {
            hex8(id, "inv_", it->hash);   /* D-lockbuild-3: the invoice's id names the payment */
            gz_jw_kstr(w, "payment_id", id);
        }
        gz_jw_knull(w, "factory_id");   /* D-lockbuild-11: the channel's factory is not named yet */
        if (it->kind == GZ_IL_K_CHAIN_IN_DOUBT) {
            gz_jw_knull(w, "since_at");
        } else {
            if (it->kind == GZ_IL_K_EXIT_STEP) gz_jw_knull(w, "step");   /* D-235-2: the step is not told */
            gz_jw_kint(w, "amount_sat", (int64_t)it->amount_sat);
            gz_jw_key(w, "deadline");
            if (!it->deadline) {   /* no date known (fail closed): it holds anyway */
                gz_jw_null(w);
            } else {
                gz_jw_obj(w);
                gz_jw_kstr(w, "kind", it->kind == GZ_IL_K_PAYMENT_CLAIM ? "claim_on_chain_by"
                                      : it->kind == GZ_IL_K_FEE_SHORT   ? "penalty_send_by"
                                                                        : "leave_step_due");
                gz_jw_kint(w, "due_height", it->deadline);
                gz_jw_kstr(w, "state", tip && tip >= it->deadline ? "past" : "upcoming");
                gz_jw_end_obj(w);
            }
            if (it->kind == GZ_IL_K_FEE_SHORT) {   /* D-235-3: the rungs are not compared */
                gz_jw_knull(w, "needed_rate_sat_per_kvb");
                gz_jw_knull(w, "held_rate_sat_per_kvb");
            }
        }
        gz_jw_end_obj(w);
    }
    if (h->n_round) {
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", "signing_round");
        gz_jw_key(w, "lobby_ids");
        lobby_ids(a, w, (const uint8_t(*)[32])h->round, h->n_round);
        gz_jw_end_obj(w);
    }
    if (h->n_host_open || h->n_host_duty) {
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", "hosting");
        gz_jw_key(w, "lobby_ids");
        lobby_ids(a, w, (const uint8_t(*)[32])h->host_open, h->n_host_open);
        gz_jw_kraw(w, "factory_ids", "[]");
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
}

/* items_digest: SHA-256 of the RFC 8785 form of `items` (IL-7), hex. */
static void items_digest(const char *items, char hex[65])
{
    gz_json_doc d;
    uint8_t dg[32];
    static const char hx[] = "0123456789abcdef";
    int i;
    hex[0] = 0;
    memset(&d, 0, sizeof d);
    if (gz_json_parse((const uint8_t *)items, strlen(items), &d) != 0) return;
    if (gz_json_jcs_digest(d.root, dg) == 0) {
        for (i = 0; i < 32; i++) {
            hex[2 * i] = hx[dg[i] >> 4];
            hex[2 * i + 1] = hx[dg[i] & 15];
        }
        hex[64] = 0;
    }
    gz_json_free(&d);
}

/* The refusal's params (IL-7): items, amount_sat, deadline_height, items_digest. */
static void refusal_params(gzp_api_t *a, const gz_il_holds_t *h, char *out, size_t cap)
{
    gz_jw w, it;
    char dg[65];
    gz_jw_init(&it);
    items_json(a, &it, h);
    gz_jw_init(&w);
    if (!it.err && it.buf) {
        char *items = it.buf;
        items[it.len] = 0;
        items_digest(items, dg);
        gz_jw_obj(&w);
        gz_jw_kraw(&w, "items", items);
        gz_jw_kint(&w, "amount_sat", (int64_t)gz_il_amount(h));
        if (gz_il_earliest(h))
            gz_jw_kint(&w, "deadline_height", gz_il_earliest(h));
        else
            gz_jw_knull(&w, "deadline_height");   /* revlbb L-a: every item undated (D-235-12) */
        gz_jw_kstr(&w, "items_digest", dg);
        gz_jw_end_obj(&w);
    }
    if (!w.err && w.buf && w.len < cap) {
        memcpy(out, w.buf, w.len);
        out[w.len] = 0;
    } else {
        snprintf(out, cap, "{}");
    }
    gz_jw_free(&w);
    gz_jw_free(&it);
}

#ifdef GZP_TEST_BUILD
/* The refusal's params over these holds, as the lock call would send them (test-il-params; revlbb L-a). */
void gzp_il_test_params(const gz_il_holds_t *h, char *out, size_t cap)
{
    static gzp_api_t none;   /* no chain, no node: no tip, no lobby names */
    refusal_params(&none, h, out, cap);
}
#endif

static void copy_jw(gz_jw *w, char *out, size_t cap)
{
    if (!w->err && w->buf && w->len < cap) {
        memcpy(out, w->buf, w->len);
        out[w->len] = 0;
    } else {
        snprintf(out, cap, "null");
    }
}

/* GET /session's and the unlocked status's idle_lock, and the kinds-only
 * form; the attention items. */
void gzp_il_facts(gzp_api_t *a, gz_api_status_facts *f)
{
    gz_jw w;
    const gz_il_t *il = &a->il;
    int waiting = a->il_on && il->state == GZ_IL_S_WAITING;
    if (!a->il_on) return;
    gz_jw_init(&w);
    gz_jw_obj(&w);
    if (il->after_s) gz_jw_kint(&w, "after_s", il->after_s);
    else gz_jw_knull(&w, "after_s");
    gz_jw_kstr(&w, "state", gz_il_state_name(il));
    if (il->after_s) {
        int64_t due = gz_il_due_ms(il), now = (int64_t)gzp_boot_ms();
        gz_jw_kint(&w, "due_at", ((int64_t)gzp_wall_ms() + (due - now)) / 1000);
    } else {
        gz_jw_knull(&w, "due_at");
    }
    gz_jw_key(&w, "waiting_for");
    if (waiting) items_json(a, &w, &il->last);
    else gz_jw_raw(&w, "[]");
    gz_jw_end_obj(&w);
    copy_jw(&w, a->il_json, sizeof a->il_json);
    gz_jw_reset(&w);
    if (waiting) {
        const gz_il_holds_t *h = &il->last;
        uint32_t i;
        gz_jw_obj(&w);
        gz_jw_kstr(&w, "state", "waiting");
        gz_jw_key(&w, "kinds");
        gz_jw_arr(&w);
        for (i = 0; i < h->n_items && i < GZ_IL_MAX_ITEMS; i++) gz_jw_str(&w, kind_name(h->items[i].kind));
        if (h->n_round) gz_jw_str(&w, "signing_round");
        if (h->n_host_open || h->n_host_duty) gz_jw_str(&w, "hosting");
        gz_jw_end_arr(&w);
        gz_jw_end_obj(&w);
        copy_jw(&w, a->il_kinds_json, sizeof a->il_kinds_json);
    } else {
        snprintf(a->il_kinds_json, sizeof a->il_kinds_json, "null");
    }
    gz_jw_free(&w);
    f->idle_lock_json = a->il_json;
    f->idle_lock_kinds_json = a->il_kinds_json;
    /* the manual lock waiting for its round (4.7): held_for_signing */
    if (il->manual && il->state == GZ_IL_S_WAITING && il->last.n_round) {
        gz_node_t *nd = node_of(a);
        f->lock_state = "held_for_signing";
        f->lock_lobby_id = nd ? gz_node_lobby_id(nd, il->last.round[0]) : NULL;
        f->lock_since_at = a->il_manual_at;
    }
    /* 11.4: idle_lock_waiting with the first item; act_now once the earliest
     * deadline is within WAKE_LEAD (36 blocks, proposed) or past */
    if (waiting && !il->manual && f->nattention < GZ_API_MAX_ATTENTION) {
        gz_api_attention *t = &f->attention[f->nattention++];
        uint32_t e = gz_il_earliest(&il->last), tip = tip_of(a);
        memset(t, 0, sizeof *t);
        t->id = "att_idle_lock";
        t->code = "idle_lock_waiting";
        t->at_risk_override = e && tip + GZP_IL_WAKE_LEAD >= e;
        t->params_json = a->il_json;
        t->due_json = "null";
    }
    if (a->il_not_done[0] && f->nattention < GZ_API_MAX_ATTENTION) {
        gz_api_attention *t = &f->attention[f->nattention++];
        memset(t, 0, sizeof *t);
        t->id = "att_lock_not_done";
        t->code = "lock_not_done";
        t->params_json = a->il_not_done;
        t->due_json = "null";
    }
}

/* ---- the loop ---- */

static int64_t now_ms(void) { return (int64_t)gzp_boot_ms(); }

static void start_if_due(gzp_api_t *a)
{
    gz_node_t *n = node_of(a);
    uint32_t div = 1;
    if (a->il_on || !n || !a->node_running || a->lock_pending || !a->srv) return;
#ifdef GZP_TEST_BUILD
    if (a->opt && a->opt->test_idle_lock_div > 0) div = (uint32_t)a->opt->test_idle_lock_div;
#endif
    gz_il_init(&a->il, gz_node_lock_after_s(n), div);
    gz_il_unlocked(&a->il, now_ms());
    a->il_use_seen = gz_api_use_seq(a->srv);
    a->il_on = 1;
    gzp_log("idle-lock start after_s=%u div=%u", (unsigned)a->il.after_s, (unsigned)div);
}

/* lock_not_done (11.4) with the items that stopped it. */
static void not_done(gzp_api_t *a, const gz_il_holds_t *h)
{
    refusal_params(a, h, a->il_not_done, sizeof a->il_not_done);
    a->il_manual_pending = 0;
    a->il_drop_due = 0;
    gzp_log("idle-lock lock-not-done items=%u hosting=%u", (unsigned)h->n_items,
            (unsigned)(h->n_host_open + h->n_host_duty));
    if (a->srv) gz_api_notify(a->srv, "status", NULL);
}

/* The drop (storage 8.1 through the program's lock): the guard once more,
 * then the activity entry (its batch saved, or no drop), then the keys
 * (revlba L-4). 1 when locked. */
static int drop(gzp_api_t *a, int manual)
{
    gz_il_holds_t h;
    gz_il_port_t port = port_of(a);
    size_t at = 0;
    int rc = -1;
    uint8_t who = manual ? GZ_WHO_YOU : GZ_WHO_THE_APP, rule = manual ? 0 : GZ_RULE_IDLE_LOCK;
    /* the guard: never a drop with a hold. A hold here is a fault: logged,
     * the drop is off (no loop: il_drop_due cleared), a manual lock is not
     * done and says so, the idle lock waits (revlbb L1) */
    port.holds(port.ctx, &h);
    if (gz_il_holds_any(&h)) {   /* RULE-IL:DROP_GUARD */
        gzp_log("idle-lock fault: a hold appeared before the drop; stays unlocked");
        a->il_drop_due = 0;
        if (gz_il_drop_fault(&a->il, manual, now_ms(), &port, &h) == GZ_IL_LOCK_NOT_DONE) not_done(a, &h);
        a->il_manual_pending = 0;
        return 0;
    }
#ifdef GZP_TEST_BUILD
    /* test builds only: when the idle drop starts, on the boot clock, before
     * the activity entry's durable save (not divided by the test divisor).
     * T-B0-5 item 1 bounds this lag behind N: the spec bounds the start
     * (IL-3), and this moment has no I/O behind it */
    if (!manual)
        gzp_log("idle-lock drop-start how=idle late_ms=%lld", (long long)(now_ms() - gz_il_due_ms(&a->il)));
#endif
    /* GZ_CMD_API_LOCK_NOTE's 12 and 14: who and rule (arguments after the
     * first by hand); saved before the keys drop, or nothing drops */
    {
        uint8_t buf[96], c2[2];
        gz_put_u16(c2, GZ_CMD_API_LOCK_NOTE);
        if (a->command && gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)"il-note", 7) == GZ_OK &&
            gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_COMMAND, c2, 2) == GZ_OK &&
            gz_rec_put(buf, sizeof buf, &at, 12, &who, 1) == GZ_OK && gz_rec_put(buf, sizeof buf, &at, 14, &rule, 1) == GZ_OK)
            rc = a->command(a->command_ctx, buf, at);
    }
    if (rc != 0) {   /* RULE-IL:NOTE_BEFORE_DROP */
        gzp_log("idle-lock fault: the activity entry was not saved; stays unlocked");
        a->il_drop_due = 0;
        if (gz_il_drop_fault(&a->il, manual, now_ms(), &port, &h) == GZ_IL_LOCK_NOT_DONE) not_done(a, &h);
        a->il_manual_pending = 0;
        return 0;
    }
    /* late_ms: the drop's lag behind N on the boot clock, after the entry's save */
    gzp_log("idle-lock dropped how=%s late_ms=%lld", manual ? "manual" : "idle",
            (long long)(now_ms() - gz_il_due_ms(&a->il)));
    a->unlock.lock(a->unlock.ctx);
    a->lock_pending = 1;
    a->lock_since = manual ? "lock" : "idle";
    a->locked_since_at = (int64_t)(gzp_wall_ms() / 1000u);
    gz_il_locked(&a->il);
    a->il_on = 0;
    a->il_drop_due = 0;
    a->il_not_done[0] = 0;
    if (a->srv) gz_api_locked_reason(a->srv, manual ? "locked" : "idle_lock");
    return 1;
}

int gzp_il_turn(gzp_api_t *a)
{
    gz_il_port_t port;
    gz_node_t *n;
    uint64_t seq;
    int r;
    start_if_due(a);
    if (!a->il_on) return 0;
    n = node_of(a);
    if (!n || !a->node_running) return 0;
    port = port_of(a);
    if (a->il_kick_due) {
        a->il_kick_due = 0;
        p_kick(a);
    }
    if (a->il_drop_due) return drop(a, 1);
    seq = gz_api_use_seq(a->srv);
    if (seq != a->il_use_seen) {
        a->il_use_seen = seq;
        gz_il_use(&a->il, now_ms(), &port);
        a->il_not_done[0] = 0;   /* seen */
    }
    if (gz_node_lock_after_s(n) != a->il.after_s) gz_il_set_after(&a->il, gz_node_lock_after_s(n));
    r = gz_il_check(&a->il, now_ms(), &port);
    switch (r) {
    case GZ_IL_END_SESSIONS:
        gzp_log("idle-lock waiting items=%u round=%u hosting=%u", (unsigned)a->il.last.n_items,
                (unsigned)a->il.last.n_round, (unsigned)(a->il.last.n_host_open + a->il.last.n_host_duty));
        if (a->srv) gz_api_end_sessions(a->srv, "idle_lock_waiting");
        return 0;
    case GZ_IL_DROP:
        return drop(a, a->il_manual_pending);
    case GZ_IL_LOCK_NOT_DONE:
        not_done(a, &a->il.last);
        return 0;
    default:
        return 0;
    }
}

int gzp_il_timeout(gzp_api_t *a)
{
    int64_t next, now;
    if (!a->il_on) return a->node_running && node_of(a) ? 100 : -1;   /* the start, soon */
    if (a->il_drop_due || a->il_kick_due) return 0;
    now = now_ms();
    next = gz_il_next_ms(&a->il, now);
    if (next == INT64_MAX) return 1000;   /* the setting may change */
    return next <= now ? 0 : next - now > 1000 ? 1000 : (int)(next - now);
}

/* POST /wallet/lock after its confirm (4.10 IL-5, IL-7 before Q11). */
int gzp_il_manual_lock(gzp_api_t *a, gz_api_error *err, gz_jw *w, int *effect)
{
    gz_il_port_t port = port_of(a);
    gz_il_holds_t h;
    int r;
    *effect = GZ_API_EFFECT_NONE;
    start_if_due(a);
    if (!a->il_on) {   /* no node running: nothing can hold it */
        a->il_drop_due = 0;
        a->unlock.lock(a->unlock.ctx);
        a->lock_pending = 1;
        a->lock_since = "lock";
        a->locked_since_at = (int64_t)(gzp_wall_ms() / 1000u);
        *effect = GZ_API_EFFECT_LOCKED;
        gz_jw_obj(w);
        gz_jw_kstr(w, "wallet", "locked");
        gz_jw_end_obj(w);
        return 202;
    }
    a->il_in_call = 1;
    r = gz_il_manual(&a->il, now_ms(), &port, &h);
    a->il_in_call = 0;
    gzp_log("idle-lock manual answer=%d", r);
    switch (r) {
    case GZ_IL_REFUSE_HOSTING: {
        gz_jw p;
        gz_jw_init(&p);
        gz_jw_obj(&p);
        gz_jw_key(&p, "lobby_ids");
        lobby_ids(a, &p, (const uint8_t(*)[32])h.host_open, h.n_host_open);
        gz_jw_end_obj(&p);
        copy_jw(&p, a->il_params, sizeof a->il_params);
        gz_jw_free(&p);
        gz_api_err_set(err, "hosting_lobby_open", NULL, "%s", a->il_params);
        return 409;
    }
    case GZ_IL_REFUSE_HOST_DUTY: {
        /* D-235-1: a host with a dated duty cannot lock by hand (revlba M-1) */
        gz_jw p;
        gz_jw_init(&p);
        gz_jw_obj(&p);
        gz_jw_kraw(&p, "factory_ids", "[]");   /* D-lockbuild-11: factories not named yet */
        gz_jw_kint(&p, "factories", h.n_host_duty);
        gz_jw_end_obj(&p);
        copy_jw(&p, a->il_params, sizeof a->il_params);
        gz_jw_free(&p);
        gz_api_err_set(err, "hosting_duty_pending", NULL, "%s", a->il_params);
        return 409;
    }
    case GZ_IL_REFUSE_DEADLINE:
        /* before Q11: refused, whatever it confirms (IL-7, IL-D14) */
        refusal_params(a, &h, a->il_params, sizeof a->il_params);
        gz_api_err_set(err, "deadline_pending_unwatched", NULL, "%s", a->il_params);
        return 409;
    case GZ_IL_HELD_FOR_SIGNING:
        a->il_manual_pending = 1;
        a->il_manual_at = (int64_t)(gzp_wall_ms() / 1000u);
        gz_jw_obj(w);
        gz_jw_key(w, "lock");
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", "held_for_signing");
        gz_jw_key(w, "lobby_ids");
        lobby_ids(a, w, (const uint8_t(*)[32])h.round, h.n_round);
        gz_jw_kint(w, "since_at", a->il_manual_at);
        gz_jw_end_obj(w);
        gz_jw_kraw(w, "host_recovery_pending", "[]");
        gz_jw_end_obj(w);
        return 202;
    case GZ_IL_DROP:
        /* the drop happens in this turn of the loop, after this answer
         * (gzp_il_turn): the activity entry is saved first */
        a->il_drop_due = 1;
        a->il_manual_pending = 1;
        gz_jw_obj(w);
        gz_jw_kstr(w, "wallet", "locked");
        gz_jw_kraw(w, "host_recovery_pending", "[]");
        gz_jw_end_obj(w);
        return 202;
    default:
        /* step 3's fail-back is under way (at most PREFREEZE_S): the lock
         * follows by itself (gzp_il_turn); D-lockbuild-4: answered as
         * lock.state "failing_back" */
        a->il_manual_pending = 1;
        a->il_manual_at = (int64_t)(gzp_wall_ms() / 1000u);
        gz_jw_obj(w);
        gz_jw_key(w, "lock");
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", "failing_back");
        gz_jw_kraw(w, "lobby_ids", "[]");
        gz_jw_kint(w, "since_at", a->il_manual_at);
        gz_jw_end_obj(w);
        gz_jw_kraw(w, "host_recovery_pending", "[]");
        gz_jw_end_obj(w);
        return 202;
    }
}

/* A member's name, by its length (a name may hold a NUL). */
static int key_is(const gz_json *m, const char *k)
{
    return m->key && m->key_len == strlen(k) && memcmp(m->key, k, m->key_len) == 0;
}

/* GET and PATCH /settings/application (4.10 IL-2): the one field. */
int gzp_il_settings(gzp_api_t *a, const gz_api_call *c, gz_api_error *err, gz_jw *w, uint32_t *save_s)
{
    gz_node_t *n = node_of(a);
    uint32_t cur = n ? gz_node_lock_after_s(n) : 900u;
    if (c->id == GZ_API_C_SETTINGS_APP_GET) {
        gz_jw_obj(w);
        if (cur) gz_jw_kint(w, "wallet_lock_after_idle_s", cur);
        else gz_jw_knull(w, "wallet_lock_after_idle_s");
        gz_jw_end_obj(w);
        return 200;
    }
    {
        const gz_json *body = c->body, *v, *e, *m;
        uint32_t s = 0, echo_s = 0;
        int echo_null = 0, have_echo = 0, test_net, rc;
        if (!body || body->type != GZ_JSON_OBJ) {
            gz_api_err_set(err, "bad_json", NULL, NULL);
            return 400;
        }
        /* any other field of 20.4: not in this release */
        for (m = body->child; m; m = m->next)
            if (!key_is(m, "wallet_lock_after_idle_s") && !key_is(m, "confirm_wallet_lock_after_idle_s") &&
                !key_is(m, "request_id")) {
                gz_api_err_set(err, "not_in_this_release", NULL, "{\"release\":\"1.0.0\"}");
                return 501;
            }
        v = gz_json_get(body, "wallet_lock_after_idle_s");
        if (!v) {
            gz_api_err_set(err, "missing_field", "/wallet_lock_after_idle_s", NULL);
            return 400;
        }
        if ((v->type != GZ_JSON_NULL && (v->type != GZ_JSON_INT || v->i < 0 || v->i > 0xffffffffLL))) {
            gz_api_err_set(err, "bad_value", "/wallet_lock_after_idle_s", NULL);
            return 400;
        }
        s = v->type == GZ_JSON_NULL ? 0u : (uint32_t)v->i;
        e = gz_json_get(body, "confirm_wallet_lock_after_idle_s");
        if (e && (e->type == GZ_JSON_NULL || e->type == GZ_JSON_INT)) {
            have_echo = 1;
            echo_null = e->type == GZ_JSON_NULL;
            echo_s = echo_null ? 0u : (uint32_t)e->i;
        }
        test_net = a->network && (!strcmp(a->network, "signet") || !strcmp(a->network, "testnet4") ||
                                  !strcmp(a->network, "testnet") || !strcmp(a->network, "regtest"));
        rc = gz_il_setting_check(s, cur, test_net, c->fresh, have_echo, echo_s, echo_null);
        if (rc == GZ_IL_SET_BAD_VALUE) {
            gz_api_err_set(err, "bad_value", "/wallet_lock_after_idle_s", NULL);
            return 400;
        }
        if (rc == GZ_IL_SET_FRESH) {
            gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL);
            return 403;
        }
        if (rc == GZ_IL_SET_MISMATCH) {
            char p[96];
            if (s) snprintf(p, sizeof p, "{\"expected\":%u}", (unsigned)s);
            else snprintf(p, sizeof p, "{\"expected\":null}");
            gz_api_err_set(err, "confirm_mismatch", "/confirm_wallet_lock_after_idle_s", "%s", p);
            return 409;
        }
        /* saved in the journal's settings record before the answer (7.5):
         * the caller sends GZ_CMD_API_SET_LOCK_AFTER with it */
        *save_s = s;
        return 0;
    }
}

/* The idle lock and the lock moment (spec/local-api.md 4.10 IL-2 to IL-5,
 * IL-7; B0-4, B0-13). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. See gazpacho/idle_lock.h. */
#include "gazpacho/idle_lock.h"

#include <string.h>

/* ---- the setting (IL-2) ---- */

static int allowed(uint32_t s) { return s == 300u || s == 900u || s == 3600u; }

int gz_il_setting_check(uint32_t after_s, uint32_t current_s, int test_network, int fresh, int have_echo,
                        uint32_t echo_s, int echo_null)
{
    int loosens;
    if (after_s == 0) {
        if (!test_network) return GZ_IL_SET_BAD_VALUE;   /* null only on signet, testnet and regtest */
    } else if (!allowed(after_s)) {
        return GZ_IL_SET_BAD_VALUE;
    }
    /* longer, or null where it was not, is kind B; null to null and the same
     * value loosen nothing */
    loosens = after_s == 0 ? current_s != 0 : current_s != 0 && after_s > current_s;
    if (!loosens) return GZ_IL_SET_OK;
    if (!fresh) return GZ_IL_SET_FRESH;
    if (!have_echo) return GZ_IL_SET_MISMATCH;
    if (after_s == 0 ? !echo_null : (echo_null || echo_s != after_s)) return GZ_IL_SET_MISMATCH;
    return GZ_IL_SET_OK;
}

/* ---- the holds (IL-4) ---- */

int gz_il_holds_h3(const gz_il_holds_t *h) { return h && h->n_items > 0; }
int gz_il_holds_h2(const gz_il_holds_t *h) { return h && (h->n_host_open > 0 || h->n_host_duty > 0); }
int gz_il_holds_any(const gz_il_holds_t *h) { return h && (h->n_items || h->n_round || gz_il_holds_h2(h)); }

uint32_t gz_il_earliest(const gz_il_holds_t *h)
{
    uint32_t i, e = 0;
    for (i = 0; h && i < h->n_items && i < GZ_IL_MAX_ITEMS; i++)
        if (h->items[i].deadline && (!e || h->items[i].deadline < e)) e = h->items[i].deadline;
    return e;
}

uint64_t gz_il_amount(const gz_il_holds_t *h)
{
    uint64_t s = 0;
    uint32_t i;
    for (i = 0; h && i < h->n_items && i < GZ_IL_MAX_ITEMS; i++) s += h->items[i].amount_sat;
    return s;
}

/* ---- the controller ---- */

void gz_il_init(gz_il_t *il, uint32_t after_s, uint32_t div)
{
    memset(il, 0, sizeof *il);
    il->after_s = after_s;
    il->div = div ? div : 1u;
    il->state = GZ_IL_S_OFF;
}

int64_t gz_il_scaled_ms(const gz_il_t *il, int64_t ms)
{
    int64_t d = il->div ? (int64_t)il->div : 1;
    int64_t v = ms / d;
    return v > 0 ? v : 1;
}

static void freeze(gz_il_t *il, const gz_il_port_t *port, int on, int64_t now_ms)
{
    if (il->frozen == on) return;
    if (port && port->freeze) port->freeze(port->ctx, on);
    il->frozen = on;
    if (on) il->frozen_at_ms = now_ms;
}

static void back_to_counting(gz_il_t *il)
{
    il->state = il->after_s ? GZ_IL_S_COUNTING : GZ_IL_S_OFF;
    il->sessions_ended = 0;
    il->host_wait = 0;
    il->manual = 0;
    memset(&il->last, 0, sizeof il->last);
}

void gz_il_unlocked(gz_il_t *il, int64_t now_ms)
{
    il->unlocked = 1;
    il->frozen = 0;   /* a new engine starts unfrozen */
    il->last_use_ms = now_ms;
    back_to_counting(il);
}

void gz_il_locked(gz_il_t *il)
{
    il->unlocked = 0;
    il->frozen = 0;
    back_to_counting(il);
    il->state = GZ_IL_S_OFF;
}

void gz_il_set_after(gz_il_t *il, uint32_t after_s)
{
    il->after_s = after_s;
    if (il->unlocked && il->state == GZ_IL_S_OFF && after_s) il->state = GZ_IL_S_COUNTING;
    if (il->unlocked && !after_s && il->state == GZ_IL_S_COUNTING) il->state = GZ_IL_S_OFF;
}

void gz_il_use(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port)
{
    il->last_use_ms = now_ms;   /* RULE-IL:USE_RESTARTS */
    if (!il->unlocked) return;
    /* a manual lock waiting for its round keeps its freeze: the person asked
     * for the lock, and the round's end decides it (IL-5) */
    if (il->manual) return;
    freeze(il, port, 0, now_ms);
    back_to_counting(il);
}

int64_t gz_il_due_ms(const gz_il_t *il)
{
    if (!il->after_s) return INT64_MAX;
    return il->last_use_ms + gz_il_scaled_ms(il, (int64_t)il->after_s * 1000);
}

int64_t gz_il_next_ms(const gz_il_t *il, int64_t now_ms)
{
    int64_t due = gz_il_due_ms(il), period = gz_il_scaled_ms(il, GZ_IL_CHECK_MS);
    if (!il->unlocked) return INT64_MAX;
    if (il->manual || il->state == GZ_IL_S_WAITING || il->state == GZ_IL_S_FAILING_BACK) return now_ms + period;
    if (due == INT64_MAX) return INT64_MAX;
    /* at least once a second, and at N itself */
    return due < now_ms + period ? (due > now_ms ? due : now_ms) : now_ms + period;
}

static void get_holds(const gz_il_port_t *port, gz_il_holds_t *h)
{
    memset(h, 0, sizeof *h);
    if (port && port->holds) port->holds(port->ctx, h);
}

/* Steps 2 to 5, with the freeze in force (step 1 done). */
static int run_frozen(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port)
{
    gz_il_holds_t h;
    uint32_t pending;
    /* step 2: the holds under the freeze */
    get_holds(port, &h);
    if (il->manual && (gz_il_holds_h3(&h) || gz_il_holds_h2(&h))) {
        /* an H3 item nobody confirmed appeared during the wait (before Q11
         * nobody can confirm one), or a host duty (the round made a hosted
         * factory live): not locked, the freeze lifts. A manual lock never
         * waits on H2: that wait has no end (D-235-1) */
        freeze(il, port, 0, now_ms);
        back_to_counting(il);
        il->last = h;
        return GZ_IL_LOCK_NOT_DONE;
    }
    /* step 3: fail back what is not released (the freeze's own rule in the
     * engine), now, whether or not anything holds */
    if (port && port->kick) port->kick(port->ctx);
    pending = port && port->unreleased ? port->unreleased(port->ctx) : 0;
    get_holds(port, &h);
    if (il->manual && (gz_il_holds_h3(&h) || gz_il_holds_h2(&h))) {
        freeze(il, port, 0, now_ms);
        back_to_counting(il);
        il->last = h;
        return GZ_IL_LOCK_NOT_DONE;
    }
    /* step 5: anything holds, wait, the freeze kept */
    if (gz_il_holds_any(&h)) {   /* RULE-IL:HOLDS_WAIT */
        il->state = GZ_IL_S_WAITING;
        il->last = h;
        if (!il->sessions_ended && !il->manual) {
            il->sessions_ended = 1;
            return GZ_IL_END_SESSIONS;
        }
        return GZ_IL_NONE;
    }
    if (il->state == GZ_IL_S_WAITING) il->hold_end_ms = now_ms;
    /* step 3's wait: at most PREFREEZE_S; a host that does not take the
     * fail-back does not stop the lock (IL-D16) */
    if (pending && now_ms < il->frozen_at_ms + gz_il_scaled_ms(il, GZ_IL_PREFREEZE_MS)) {
        il->state = GZ_IL_S_FAILING_BACK;
        memset(&il->last, 0, sizeof il->last);
        return GZ_IL_NONE;
    }
    /* step 4: the guard, in this same turn of the loop, which then stops the
     * engine. The freeze guarantees no change: a change is a fault, the
     * wallet stays unlocked and frozen, and the sequence runs again from
     * step 2 at the next check */
    get_holds(port, &h);
    if (gz_il_holds_any(&h)) {   /* RULE-IL:FINAL_CHECK */
        il->faults++;
        il->state = GZ_IL_S_WAITING;
        il->last = h;
        return GZ_IL_NONE;
    }
    memset(&il->last, 0, sizeof il->last);
    il->manual = 0;
    il->state = GZ_IL_S_COUNTING;
    return GZ_IL_DROP;
}

int gz_il_check(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port)
{
    gz_il_holds_t h;
    if (!il->unlocked) return GZ_IL_NONE;
    if (!il->manual && now_ms < gz_il_due_ms(il)) return GZ_IL_NONE;   /* RULE-IL:DUE */
    /* H2: the idle lock just waits, with no freeze, so a host keeps routing;
     * its browser sessions still end (IL-4, IL-5) */
    if (!il->manual) {
        get_holds(port, &h);
        if (gz_il_holds_h2(&h)) {
            freeze(il, port, 0, now_ms);
            il->host_wait = 1;
            il->state = GZ_IL_S_WAITING;
            il->last = h;
            if (!il->sessions_ended) {
                il->sessions_ended = 1;
                return GZ_IL_END_SESSIONS;
            }
            return GZ_IL_NONE;
        }
        if (il->host_wait) {   /* H2 ended: the sequence runs from step 1 */
            il->host_wait = 0;
            il->hold_end_ms = now_ms;
        }
    }
    /* step 1: the freeze */
    freeze(il, port, 1, now_ms);   /* RULE-IL:FREEZE */
    return run_frozen(il, now_ms, port);
}

int gz_il_manual(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port, gz_il_holds_t *out)
{
    gz_il_holds_t h;
    int r;
    if (out) memset(out, 0, sizeof *out);
    /* step 1 at the request */
    freeze(il, port, 1, now_ms);
    /* step 2: compare; every refusal lifts the freeze (revlockb L2-1) */
    get_holds(port, &h);
    if (out) *out = h;
    if (h.n_host_open) {
        freeze(il, port, 0, now_ms);   /* RULE-IL:REFUSAL_LIFTS */
        return GZ_IL_REFUSE_HOSTING;
    }
    /* [MILESTONE-ONLY] until Q11's notification exists (IL-7, IL-D14); it
     * comes before the round's hold, so a running round never turns it into
     * 202 held_for_signing (revlba M-2) */
    if (gz_il_holds_h3(&h)) {   /* RULE-IL:REFUSE_BEFORE_Q11 */
        freeze(il, port, 0, now_ms);   /* RULE-IL:REFUSAL_LIFTS */
        return GZ_IL_REFUSE_DEADLINE;
    }
    /* D-235-1 (revlba M-1): a host with a dated duty is refused by name,
     * the freeze lifted. 4.7 refuses only an Open lobby, but IL-4 makes the
     * duty a hold and a locked host cannot carry it out; waiting on it has
     * no end (the factory's life), so the safe answer is a refusal */
    if (h.n_host_duty) {   /* RULE-IL:REFUSE_HOST_DUTY */
        freeze(il, port, 0, now_ms);   /* RULE-IL:REFUSAL_LIFTS */
        return GZ_IL_REFUSE_HOST_DUTY;
    }
    il->manual = 1;
    il->sessions_ended = 0;
    if (h.n_round) {
        /* held_for_signing: the freeze stays, and step 3 applies to it */
        if (port && port->kick) port->kick(port->ctx);
        il->state = GZ_IL_S_WAITING;
        il->last = h;
        return GZ_IL_HELD_FOR_SIGNING;
    }
    r = run_frozen(il, now_ms, port);
    if (r == GZ_IL_LOCK_NOT_DONE) return GZ_IL_REFUSE_DEADLINE;   /* not reached: no H3 at step 2 */
    return r == GZ_IL_DROP ? GZ_IL_DROP : GZ_IL_NONE;
}

int gz_il_drop_fault(gz_il_t *il, int manual, int64_t now_ms, const gz_il_port_t *port, const gz_il_holds_t *h)
{
    il->faults++;
    if (manual) {
        freeze(il, port, 0, now_ms);   /* RULE-IL:FAULT_MANUAL_LIFTS */
        back_to_counting(il);
        if (h) il->last = *h;
        return GZ_IL_LOCK_NOT_DONE;
    }
    il->state = GZ_IL_S_WAITING;
    if (h) il->last = *h;
    return GZ_IL_NONE;
}

const char *gz_il_state_name(const gz_il_t *il)
{
    if (il->state == GZ_IL_S_WAITING) return "waiting";
    if (!il->after_s) return "off";
    return "counting";
}

/* The step explanation's side list (explain.h; docs/notes/diag-explain.md 4, 6.3).
 * No I/O, no state of its own: it writes only into memory the caller gave. */
#include "gazpacho/explain.h"
#include "gazpacho/action.h"
#include "gazpacho/rules.h"

#include <string.h>

void gz_explain_list_init(gz_explain_list_t *x, gz_explain_t *recs, size_t cap, gz_x_visit_t *visits,
                          size_t visit_cap)
{
    if (!x) return;
    x->recs = recs;
    x->cap = recs ? cap : 0;
    x->visits = visits;
    x->visit_cap = visits ? visit_cap : 0;
    gz_explain_list_reset(x);
}

void gz_explain_list_reset(gz_explain_list_t *x)
{
    if (!x) return;
    x->count = 0;
    x->dropped = 0;
    x->n_visits = 0;
    x->visits_dropped = 0;
    x->cur_area = 0;
    x->cur_scope_kind = 0;
    memset(x->cur_scope, 0, sizeof x->cur_scope);
    x->cur_item = 0;
}

void gz_x_record(gz_action_list_t *out, uint16_t rule, uint8_t verdict, uint16_t area, uint8_t scope_kind,
                 const uint8_t *scope, uint32_t item, uint8_t subject_kind, const gz_outpoint_t *subject,
                 uint8_t n_args, const uint64_t *args)
{
    gz_explain_list_t *x;
    gz_explain_t *r;
    if (!out || !(x = out->explain)) return;
    if (x->count >= x->cap) {
        x->dropped++;
        return;
    }
    r = &x->recs[x->count++];
    memset(r, 0, sizeof *r);
    r->rule = rule;
    r->verdict = verdict;
    r->area = area;
    r->at_area = x->cur_area;
    if (scope) {
        r->scope_kind = scope_kind;
        memcpy(r->scope, scope, 32);
        r->item = item;
    } else {
        r->scope_kind = x->cur_scope_kind;
        memcpy(r->scope, x->cur_scope, 32);
        r->item = x->cur_item;
    }
    if (subject && subject_kind) {
        r->subject_kind = subject_kind;
        r->subject = *subject;
        if (subject_kind == GZ_X_SUBJECT_TXID) r->subject.vout = 0;
    }
    if (n_args > 4) n_args = 4;
    r->n_args = n_args;
    for (uint8_t i = 0; i < n_args && args; i++) r->args[i] = args[i];
}

void gz_x_visit(gz_action_list_t *out, uint16_t area, uint8_t scope_kind, const uint8_t *scope, uint32_t item)
{
    gz_explain_list_t *x;
    if (!out || !(x = out->explain)) return;
    x->cur_area = area;
    x->cur_scope_kind = scope ? scope_kind : 0;
    if (scope) memcpy(x->cur_scope, scope, 32);
    else memset(x->cur_scope, 0, 32);
    x->cur_item = item;
    if (!x->visits) return;
    for (size_t i = 0; i < x->n_visits; i++) {
        const gz_x_visit_t *v = &x->visits[i];
        if (v->area == area && v->scope_kind == x->cur_scope_kind && v->item == item &&
            !memcmp(v->scope, x->cur_scope, 32))
            return; /* visited already this step */
    }
    if (x->n_visits >= x->visit_cap) {
        x->visits_dropped++;
        return;
    }
    gz_x_visit_t *v = &x->visits[x->n_visits++];
    v->area = area;
    v->scope_kind = x->cur_scope_kind;
    memcpy(v->scope, x->cur_scope, 32);
    v->item = item;
}

void gz_x_acted(gz_action_list_t *out, size_t index, uint16_t rule)
{
    gz_explain_list_t *x;
    if (!out || !(x = out->explain)) return;
    size_t before = x->count;
    gz_x_record(out, rule, GZ_V_ACTED, gz_rule_area(rule), 0, NULL, 0, 0, NULL, 0, NULL);
    if (x->count > before) x->recs[before].action = (uint16_t)(index + 1 > 0xffffu ? 0xffffu : index + 1);
}

void gz_x_moved(gz_action_list_t *out, size_t from, size_t to)
{
    gz_explain_list_t *x;
    if (!out || !(x = out->explain)) return;
    for (size_t i = 0; i < x->count; i++)
        if (x->recs[i].action == from + 1) x->recs[i].action = (uint16_t)(to + 1);
}

void gz_x_removed(gz_action_list_t *out, size_t index, uint16_t drop_rule)
{
    gz_explain_list_t *x;
    if (!out || !(x = out->explain)) return;
    for (size_t i = 0; i < x->count; i++) {
        gz_explain_t *r = &x->recs[i];
        if (r->action == index + 1) {
            r->action = 0;
            if (r->verdict == GZ_V_ACTED) r->verdict = GZ_V_DROPPED;
            if (drop_rule) {
                r->rule = drop_rule;
                r->area = gz_rule_area(drop_rule);
                r->n_args = 0;
                memset(r->args, 0, sizeof r->args);
            }
        } else if (r->action > index + 1) {
            r->action--;
        }
    }
}

static int explained(uint16_t area, const uint16_t *areas, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (areas[i] == area) return 1;
    return 0;
}

/* A gate's `passed` record ran every check registered for it: `ran` (its
 * first argument) equals the registered count, for a gate with profiles the
 * count of the profile its second argument names (an unknown or missing
 * profile has none registered, so it never passes). */
static int gate_ran_all(const gz_explain_t *r)
{
    uint8_t profile = 0;
    if (r->n_args < 1) return 0;
    if (gz_rule_gate_n_profiles(r->rule)) {
        if (r->n_args < 2 || r->args[1] == 0 || r->args[1] > 0xff) return 0;
        profile = (uint8_t)r->args[1];
        if (gz_rule_gate_registered(r->rule, profile) == 0) return 0;
    }
    return r->args[0] == gz_rule_gate_registered(r->rule, profile);
}

/* A `passed` record of `gate` with ran == registered, for this scope. */
static int gate_passed(const gz_explain_list_t *x, uint16_t gate, const gz_explain_t *at)
{
    for (size_t i = 0; i < x->count; i++) {
        const gz_explain_t *r = &x->recs[i];
        if (r->rule == gate && r->verdict == GZ_V_PASSED && r->scope_kind == at->scope_kind &&
            !memcmp(r->scope, at->scope, 32) && gate_ran_all(r))
            return 1;
    }
    return 0;
}

int gz_x_check(const gz_action_list_t *out, size_t from, const uint16_t *areas, size_t n_areas)
{
    const gz_explain_list_t *x;
    size_t i, j;
    if (!out || !(x = out->explain)) return 0; /* explanations off: nothing to check (6.3) */
    /* 5. No dropped explanation, and no visit lost. */
    if (x->dropped || x->visits_dropped) return 5;
    /* 2. Every action has its `acted` record (two after a merge of saves). */
    for (i = from; i < out->count; i++) {
        int found = 0;
        for (j = 0; j < x->count && !found; j++)
            found = x->recs[j].verdict == GZ_V_ACTED && x->recs[j].action == i + 1;
        if (!found) return 2;
    }
    for (j = 0; j < x->count; j++) {
        const gz_explain_t *r = &x->recs[j];
        int here = explained(r->area, areas, n_areas) || explained(r->at_area, areas, n_areas);
        /* 2. A label missing, legacy or unknown where the area is explained. */
        if (here && (r->rule == GZ_RULE_NONE || r->rule == GZ_RULE_NODE_UNEXPLAINED_LEGACY || !gz_rule_known(r->rule)))
            return 2;
        /* 4 and 6 hold in every area: a gate and what it guards are the
         * registry's, whether or not the engine's area is explained yet. */
        /* 4. Every gate ran every check. */
        if (r->verdict == GZ_V_PASSED && gz_rule_is_gate(r->rule) &&
            (gz_rule_gate_n_profiles(r->rule) || gz_rule_gate_registered(r->rule, 0)) && !gate_ran_all(r))
            return 4;
        /* 6. Every release is behind its gate. */
        if (r->verdict == GZ_V_ACTED && gz_rule_gate(r->rule) && !gate_passed(x, gz_rule_gate(r->rule), r))
            return 6;
    }
    /* 1. Every visited point of an explained area has a record with that
     * area, scope and item. */
    for (i = 0; i < x->n_visits; i++) {
        const gz_x_visit_t *v = &x->visits[i];
        int found = 0;
        if (!explained(v->area, areas, n_areas)) continue;
        for (j = 0; j < x->count && !found; j++) {
            const gz_explain_t *r = &x->recs[j];
            found = r->area == v->area && r->scope_kind == v->scope_kind && r->item == v->item &&
                    !memcmp(r->scope, v->scope, 32);
        }
        if (!found) return 1;
    }
    return 0;
}

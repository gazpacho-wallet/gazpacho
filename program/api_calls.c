/* SPDX-License-Identifier: MIT */
/* The local API's acting calls and reads for lobbies, hosting, discovery,
 * conditions, pause and the signing setting (W12): the command builders of
 * docs/notes/view-objects.md section 6, the answers from the view. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/rand.h>
#include <openssl/sha.h>

#include "gazpacho/api_json.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/lobby.h"
#include "gazpacho/node.h"
#include "gazpacho/terms.h"
#include "gazpacho/tree.h"
#include "gazpacho/view.h"
#include "activity.h"
#include "api.h"
#include "api_lobby.h"
#include "api_close.h"
#ifdef GZP_TEST_BUILD
#include "api_pay.h"
#endif
#include "api_recover.h"
#include "disc.h"

static const char *jstr(const gz_json *b, const char *k)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

static int64_t jint(const gz_json *b, const char *k, int64_t dflt)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_INT ? v->i : dflt;
}

static int jbool(const gz_json *b, const char *k, int dflt)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_BOOL ? (int)v->i : dflt;
}

static int not_found(gz_api_error *err)
{
    gz_api_err_set(err, "not_found", NULL, NULL);
    return 404;
}

/* ---- command arguments --------------------------------------------------------- */

typedef struct {
    uint8_t b[12000];
    size_t at;
    int bad;
} args_t;

static void put(args_t *a, uint64_t type, const void *v, size_t n)
{
    if (gz_rec_put(a->b, sizeof a->b, &a->at, type, (const uint8_t *)v, n) != GZ_OK) a->bad = 1;
}

static void put8(args_t *a, uint64_t type, uint8_t v) { put(a, type, &v, 1); }

static void put32(args_t *a, uint64_t type, uint32_t v)
{
    uint8_t b[4];
    gz_put_u32(b, v);
    put(a, type, b, 4);
}

static void put64(args_t *a, uint64_t type, uint64_t v)
{
    uint8_t b[8];
    gz_put_u64(b, v);
    put(a, type, b, 8);
}

/* A command for a held call. A call the interface sends with no request id
 * (pause, the signing setting, conditions, a query: 11.3, 13.2, 14.3) gets an
 * internal one; `digest` 1 marks it the API's own request (the core then
 * keeps the id and checks the authority a widening needs), with a digest of
 * that id, since no body was digested. */
static int send(gzp_api_t *a, const gz_api_call *c, uint16_t code, const args_t *x, int digest, gz_api_error *err)
{
    gz_api_call k = *c;
    char rid[40];
    uint8_t d[32];
    /* Kind A (4.8): nothing reaches the node before the server has checked the
     * passphrase. A call that gets here in its check phase is a bug: fail closed. */
    if (c->phase == GZ_API_PHASE_CHECK) {
        gz_api_err_set(err, "internal", NULL, NULL);
        return 500;
    }
    if (x->bad) {
        gz_api_err_set(err, "bad_value", NULL, NULL);
        return 400;
    }
    if (!k.request_id) {
        uint8_t r[12];
        static const char hx[] = "0123456789abcdef";
        RAND_bytes(r, sizeof r);
        memcpy(rid, "gzp-", 4);
        for (int i = 0; i < 12; i++) {
            rid[4 + 2 * i] = hx[r[i] >> 4];
            rid[5 + 2 * i] = hx[r[i] & 15];
        }
        rid[28] = 0;
        k.request_id = rid;
        k.digest = NULL;
        if (digest) {
            SHA256((const uint8_t *)rid, strlen(rid), d);
            k.digest = d;
        }
    }
    return gzp_api_send_command(a, &k, code, x->b, x->at, err);
}

/* ---- conditions (13; GZ_CMD_API_SET_CONDITIONS) ------------------------------------- */

/* LOBBY_JOIN's encoding of conditions (node.h; lobbyslot.c's COND_HEAD). */
static size_t cond_encode(const gz_lobby_conditions_t *c, uint8_t *b, size_t cap)
{
    size_t base = 27 + 9u * c->limits.n_max, n;
    int tail = c->limits.min_tree_feerate || c->limits.planning_feerate || c->limits.max_exit_cost;
    /* C463's tail, then the design-2 tail, each only when set (lobbyslot.c) */
    n = base + (c->max_channel_feerate ? 4u : 0u) + (tail ? 16u : 0u) + (c->require_host_reserve ? 1u : 0u);
    if (n > cap) return 0;
    if (c->require_host_reserve) b[n - 1] = 1;      /* the last byte, only when it is on (terms.md 4.2a) */
    if (c->max_channel_feerate) {
        gz_put_u32(b + base, c->max_channel_feerate);
        base += 4;
    }
    b[0] = c->current_only;
    gz_put_u16(b + 1, c->min_members);
    gz_put_u64(b + 3, c->limits.min_channel_sat);
    gz_put_u32(b + 11, c->limits.max_tree_feerate);
    gz_put_u32(b + 15, c->limits.min_lifetime);
    gz_put_u32(b + 19, c->limits.max_lifetime);
    gz_put_u16(b + 23, c->limits.min_members);
    b[25] = c->limits.profiles;
    b[26] = c->limits.n_max;
    for (uint8_t i = 0; i < c->limits.n_max; i++) {
        b[27 + 9 * i] = c->limits.max[i].type;
        gz_put_u64(b + 28 + 9 * i, c->limits.max[i].max);
    }
    if (tail) {
        gz_put_u32(b + base, c->limits.min_tree_feerate);
        gz_put_u32(b + base + 4, c->limits.planning_feerate);
        gz_put_u64(b + base + 8, c->limits.max_exit_cost);
    }
    return n;
}

static int cond_decode(const uint8_t *p, size_t n, gz_lobby_conditions_t *c)
{
    size_t base;
    memset(c, 0, sizeof *c);
    if (n == 0) return 1;
    if (n < 27 || p[26] > GZ_TERMS_MAX_ADJ) return 0;
    base = 27 + 9u * p[26];
    if (n > base && (n - base) % 4 == 1) {   /* as the node's decoder: require_host_reserve, never written off */
        if (p[n - 1] != 1) return 0;
        c->require_host_reserve = 1;
        n--;
    }
    if (n != base && n != base + 4 && n != base + 16 && n != base + 20) return 0;
    if (n == base + 4 || n == base + 20) {
        c->max_channel_feerate = gz_get_u32(p + base);
        if (c->max_channel_feerate == 0) return 0;
        base += 4;
    }
    if (n == base + 16) {
        c->limits.min_tree_feerate = gz_get_u32(p + base);
        c->limits.planning_feerate = gz_get_u32(p + base + 4);
        c->limits.max_exit_cost = gz_get_u64(p + base + 8);
        /* as the node's decoder: a tail of zeros is never written, so it is not canonical */
        if (!c->limits.min_tree_feerate && !c->limits.planning_feerate && !c->limits.max_exit_cost) return 0;
    }
    c->current_only = p[0];
    c->min_members = gz_get_u16(p + 1);
    c->limits.min_channel_sat = gz_get_u64(p + 3);
    c->limits.max_tree_feerate = gz_get_u32(p + 11);
    c->limits.min_lifetime = gz_get_u32(p + 15);
    c->limits.max_lifetime = gz_get_u32(p + 19);
    c->limits.min_members = gz_get_u16(p + 23);
    c->limits.profiles = p[25];
    c->limits.n_max = p[26];
    for (uint8_t i = 0; i < c->limits.n_max; i++) {
        c->limits.max[i].type = p[27 + 9 * i];
        c->limits.max[i].max = gz_get_u64(p + 28 + 9 * i);
    }
    return 1;
}

/* The saved conditions and their version, from the status object. */
static uint32_t saved_conditions(gzp_api_t *a, gz_lobby_conditions_t *c, char *preset, size_t cap)
{
    const gzp_view_obj_t *o = gzp_api_find(a, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    gz_bytes_t all, v;
    memset(c, 0, sizeof *c);
    if (preset) snprintf(preset, cap, "custom");
    if (!o) return 0;
    all.data = o->bytes;
    all.len = o->len;
    if (preset && gz_rec_find(all, GZ_VST_PRESET, &v) == 1 && v.len < cap) {
        memcpy(preset, v.data, v.len);
        preset[v.len] = 0;
    }
    if (gz_rec_find(all, GZ_VST_CONDITIONS, &v) != 1 || v.len < 4) return 0;
    cond_decode(v.data + 4, v.len - 4, c);
    return gz_get_u32(v.data);
}

/* The member's planning rate r (terms.md 9), sat/kvB: its saved conditions', else 10,000. */
uint32_t gzp_api_planning_feerate(gzp_api_t *a)
{
    gz_lobby_conditions_t c;
    (void)saved_conditions(a, &c, NULL, 0);
    return c.limits.planning_feerate ? c.limits.planning_feerate : GZ_EXIT_PLANNING_DEFAULT;
}

int gzp_api_require_host_reserve(gzp_api_t *a)
{
    gz_lobby_conditions_t c;
    (void)saved_conditions(a, &c, NULL, 0);
    return c.require_host_reserve;
}

static uint64_t adj_max(const gz_lobby_conditions_t *c, uint8_t type)
{
    for (uint8_t i = 0; i < c->limits.n_max; i++)
        if (c->limits.max[i].type == type) return c->limits.max[i].max;
    return 0;
}

static const struct { const char *name; uint8_t type; } ADJ[] = {
    {"max_joining_fee_sat", GZ_TT_JOINING_FEE}, {"max_fee_base_msat", GZ_TT_FEE_BASE}, {"max_fee_ppm", GZ_TT_FEE_PROP}};

static void conditions_json(gz_jw *w, const gz_lobby_conditions_t *c)
{
    gz_jw_obj(w);
    gz_jw_kraw(w, "profiles", "[\"standard\"]");
    gz_jw_kint(w, "min_members", c->limits.min_members ? c->limits.min_members : 2);
    gz_jw_kint(w, "min_channel_sat", (int64_t)c->limits.min_channel_sat);
    for (size_t i = 0; i < sizeof ADJ / sizeof ADJ[0]; i++) {
        uint64_t m = adj_max(c, ADJ[i].type);
        if (m) gz_jw_kint(w, ADJ[i].name, (int64_t)m);
        else gz_jw_knull(w, ADJ[i].name);
    }
    gz_jw_kint(w, "min_life_blocks", c->limits.min_lifetime);
    /* C463: the channel's update_fee ceiling; null: max_tree_feerate's, and none at all opens no channel */
    if (c->max_channel_feerate) gz_jw_kint(w, "max_channel_feerate", c->max_channel_feerate);
    else gz_jw_knull(w, "max_channel_feerate");
    if (c->limits.max_lifetime) gz_jw_kint(w, "max_life_blocks", c->limits.max_lifetime);
    else gz_jw_knull(w, "max_life_blocks");
    gz_jw_knull(w, "max_exit_blocks");       /* not compared by the core in Slice 1 */
    /* terms.md 9 (S3, 2026-12-08): the floor on R, the planning rate r and the exit-cost limit */
    gz_jw_kint(w, "min_tree_feerate", c->limits.min_tree_feerate);
    gz_jw_kint(w, "planning_feerate", c->limits.planning_feerate ? c->limits.planning_feerate : GZ_EXIT_PLANNING_DEFAULT);
    if (c->limits.max_exit_cost) gz_jw_kint(w, "max_exit_cost_sat", (int64_t)c->limits.max_exit_cost);
    else gz_jw_knull(w, "max_exit_cost_sat");
    gz_jw_kbool(w, "require_host_reserve", c->require_host_reserve);   /* terms.md 4.2a; off by default */
    gz_jw_knull(w, "min_confirmations");
    gz_jw_kstr(w, "compare_with", c->current_only ? "current_value" : "whole_range");
    gz_jw_end_obj(w);
}

/* The saved copy's conditions (activity.c), from their encoding; none saved: no limits. */
void gzp_api_conditions_bytes_json(gz_jw *w, const uint8_t *p, size_t n)
{
    gz_lobby_conditions_t c;
    if (!cond_decode(p, n, &c)) {
        gz_jw_null(w);
        return;
    }
    conditions_json(w, &c);
}

/* The JSON conditions into the core's; 0 and *field on a bad value. */
static int conditions_from(const gz_json *j, gz_lobby_conditions_t *c, const char **field)
{
    int64_t v;
    memset(c, 0, sizeof *c);
    *field = NULL;
    if (!j || j->type != GZ_JSON_OBJ) { *field = "/conditions"; return 0; }
    v = jint(j, "min_members", 0);
    if (v < 0 || v > 512) { *field = "/conditions/min_members"; return 0; }
    c->limits.min_members = (uint16_t)v;
    c->min_members = (uint16_t)v;     /* the ready hint: the fewest members it signs with */
    v = jint(j, "min_channel_sat", 0);
    if (v < 0) { *field = "/conditions/min_channel_sat"; return 0; }
    c->limits.min_channel_sat = (uint64_t)v;
    v = jint(j, "min_life_blocks", 0);
    if (v < 0 || v > 0xffffffffLL) { *field = "/conditions/min_life_blocks"; return 0; }
    c->limits.min_lifetime = (uint32_t)v;
    v = jint(j, "max_life_blocks", 0);
    if (v < 0 || v > 0xffffffffLL) { *field = "/conditions/max_life_blocks"; return 0; }
    c->limits.max_lifetime = (uint32_t)v;
    v = jint(j, "max_channel_feerate", 0);   /* null or absent: 0, max_tree_feerate's (C463) */
    if (v < 0 || (v > 0 && v < 100) || v > 1000000) { *field = "/conditions/max_channel_feerate"; return 0; }
    c->max_channel_feerate = (uint32_t)v;
    for (size_t i = 0; i < sizeof ADJ / sizeof ADJ[0]; i++) {
        v = jint(j, ADJ[i].name, 0);
        if (v < 0) { *field = "/conditions/max_joining_fee_sat"; return 0; }
        if (v > 0) {
            c->limits.max[c->limits.n_max].type = ADJ[i].type;
            c->limits.max[c->limits.n_max++].max = (uint64_t)v;
        }
    }
    /* terms.md 9 (S3): absent, the defaults: a floor of 100, r = 10,000, no cost limit. */
    v = jint(j, "min_tree_feerate", 100);
    if (v < 0 || v > 1000000) { *field = "/conditions/min_tree_feerate"; return 0; }
    c->limits.min_tree_feerate = (uint32_t)v;
    v = jint(j, "planning_feerate", GZ_EXIT_PLANNING_DEFAULT);
    if (v < 1 || v > (int64_t)GZ_EXIT_PLANNING_MAX) { *field = "/conditions/planning_feerate"; return 0; }
    c->limits.planning_feerate = (uint32_t)v;
    {
        const gz_json *mx = gz_json_get(j, "max_exit_cost_sat");
        if (mx && mx->type != GZ_JSON_NULL) {
            v = jint(j, "max_exit_cost_sat", -1);
            if (v < 1) { *field = "/conditions/max_exit_cost_sat"; return 0; }
            c->limits.max_exit_cost = (uint64_t)v;
        }
    }
    {
        const gz_json *rq = gz_json_get(j, "require_host_reserve");
        if (rq && rq->type != GZ_JSON_BOOL && rq->type != GZ_JSON_NULL) { *field = "/conditions/require_host_reserve"; return 0; }
        c->require_host_reserve = (uint8_t)jbool(j, "require_host_reserve", 0);
    }
    {
        const char *cw = jstr(j, "compare_with");
        c->current_only = cw && strcmp(cw, "current_value") == 0;
    }
    return 1;
}

/* The exit-cost limit loosened: raised or removed, or r lowered under a limit or a required host reserve (core
 * api.c). */
static int cost_looser(const gz_lobby_conditions_t *from, const gz_lobby_conditions_t *to)
{
    const gz_terms_limits_t *a = &from->limits, *b = &to->limits;
    uint32_t ra = a->planning_feerate ? a->planning_feerate : GZ_EXIT_PLANNING_DEFAULT;
    uint32_t rb = b->planning_feerate ? b->planning_feerate : GZ_EXIT_PLANNING_DEFAULT;
    if (from->require_host_reserve && to->require_host_reserve && rb < ra) return 1;
    if (!a->max_exit_cost) return 0;
    return !b->max_exit_cost || b->max_exit_cost > a->max_exit_cost || rb < ra;
}

/* What a change loosens, as the core decides it (api.c, loosens): codes, in
 * the core's order; and their names (13.2 `loosens`). */
static size_t loosens(const gz_lobby_conditions_t *from, const gz_lobby_conditions_t *to, uint8_t *l, const char **names)
{
    const gz_terms_limits_t *a = &from->limits, *b = &to->limits;
    size_t n = 0;
    if (!from->current_only && to->current_only) { names[n] = "compare_with"; l[n++] = GZ_COND_L_COMPARE; }
    if (to->min_members < from->min_members) { names[n] = "ready_hint"; l[n++] = GZ_COND_L_HINT; }
    {   /* as the core's (api.c): the ceiling in force, its own else max_tree_feerate (C463) */
        uint32_t fa = from->max_channel_feerate ? from->max_channel_feerate : a->max_tree_feerate;
        uint32_t fb = to->max_channel_feerate ? to->max_channel_feerate : b->max_tree_feerate;
        if (fa && (!fb || fb > fa)) { names[n] = "max_channel_feerate"; l[n++] = GZ_COND_L_CHANNEL_FEE; }
    }
    if (a->profiles && (!b->profiles || (b->profiles & (uint8_t)~a->profiles))) { names[n] = "profiles"; l[n++] = GZ_TT_PROFILE; }
    if (b->min_members < a->min_members) { names[n] = "min_members"; l[n++] = GZ_TT_MINIMUM; }
    if (b->min_lifetime < a->min_lifetime || (a->max_lifetime && (!b->max_lifetime || b->max_lifetime > a->max_lifetime))) {
        names[n] = "life_blocks";
        l[n++] = GZ_TT_LIFETIME;
    }
    if (b->min_channel_sat < a->min_channel_sat) { names[n] = "min_channel_sat"; l[n++] = GZ_TT_CHANNEL; }
    if (a->max_tree_feerate && (!b->max_tree_feerate || b->max_tree_feerate > a->max_tree_feerate)) {
        names[n] = "max_tree_feerate";
        l[n++] = GZ_TT_FEERATE;
    } else if (gz_terms_floor(b) < gz_terms_floor(a)) {
        names[n] = "min_tree_feerate";
        l[n++] = GZ_TT_FEERATE;
    }
    for (size_t i = 0; i < sizeof ADJ / sizeof ADJ[0]; i++) {
        uint64_t am = adj_max(from, ADJ[i].type), bm = adj_max(to, ADJ[i].type);
        if (am && (!bm || bm > am)) { names[n] = ADJ[i].name; l[n++] = ADJ[i].type; }
    }
    if (cost_looser(from, to)) { names[n] = a->max_exit_cost && (!b->max_exit_cost || b->max_exit_cost > a->max_exit_cost)
                                            ? "max_exit_cost_sat" : "planning_feerate";
                             l[n++] = GZ_TT_FIT_EXIT_COST; }
    if (from->require_host_reserve && !to->require_host_reserve) {
        names[n] = "require_host_reserve";
        l[n++] = GZ_TT_FIT_HOST_RESERVE;
    }
    return n;
}

static void name_list(gz_jw *w, const char *key, const char **names, size_t n)
{
    gz_jw_key(w, key);
    gz_jw_arr(w);
    for (size_t i = 0; i < n; i++) gz_jw_str(w, names[i]);
    gz_jw_end_arr(w);
}

/* The lobbies the view holds that a member could join or is in (kind 2), with
 * their class under `c`. */
static void fit_summary(gzp_api_t *a, gz_jw *w, const gz_lobby_conditions_t *c, int *would_leave_out)
{
    int listed = 0, fit = 0, now = 0;
    (void)would_leave_out;
    for (size_t i = 0; i < a->view.n; i++) {
        const gzp_view_obj_t *o = &a->view.obj[i];
        gz_bytes_t all = {o->bytes, o->len}, x, y;
        gz_terms_outer_t t;
        gz_terms_current_t v;
        uint8_t term;
        if (o->kind != GZ_VIEW_LOBBY || gz_rec_find(all, GZ_VLB_OUTER, &x) != 1 || gz_rec_find(all, GZ_VLB_CURRENT, &y) != 1)
            continue;
        if (gz_terms_decode_outer(x.data, x.len, gz_lobby_policy(), &t) != GZ_TERMS_OK ||
            gz_terms_decode_current(y.data, y.len, &t, &v) != GZ_TERMS_OK)
            continue;
        listed++;
        switch (gz_lobby_classify(&t, &v, c, &term)) {
        case GZ_FIT_YES: fit++; break;
        case GZ_FIT_NOW: now++; break;
        default: break;
        }
    }
    gz_jw_key(w, "fit_summary");
    gz_jw_obj(w);
    gz_jw_kint(w, "listed", listed);
    gz_jw_kint(w, "fit", fit);
    gz_jw_kint(w, "fits_only_now", now);
    gz_jw_knull(w, "excluded_most_by");
    gz_jw_end_obj(w);
}

static int conditions_get(gzp_api_t *a, gz_jw *w);

/* PUT /conditions' answer (13.2): the new GET answer, plus left_lobbies, the lobbies the change left, as
 * the core's answer names them (core api.c cmd_conditions: params {"version", "left_lobbies": [local ids]}).
 * An array of plain ids only; anything else in its place is answered as none. */
static void conditions_put_answer(gzp_api_t *a, gz_jw *w, const char *params)
{
    char left[2 + 32 * (GZ_LOCAL_ID_MAX + 3)];
    const char *at = params ? strstr(params, "\"left_lobbies\":[") : NULL, *end;
    size_t n = 0;
    int ok = 0;
    if (at) {
        at += strlen("\"left_lobbies\":");
        end = strchr(at, ']');
        n = end ? (size_t)(end - at) + 1 : 0;
        ok = n >= 2 && n < sizeof left;
        for (size_t i = 1; ok && i + 1 < n; i++)
            ok = (at[i] >= 'a' && at[i] <= 'z') || (at[i] >= 'A' && at[i] <= 'Z') || (at[i] >= '0' && at[i] <= '9') ||
                 at[i] == '_' || at[i] == '-' || at[i] == '"' || at[i] == ',';
    }
    if (ok) {
        memcpy(left, at, n);
        left[n] = 0;
    } else {
        memcpy(left, "[]", 3);
    }
    a->cond_left_raw = left;
    conditions_get(a, w);
    a->cond_left_raw = NULL;
}

static int conditions_get(gzp_api_t *a, gz_jw *w)
{
    gz_lobby_conditions_t c;
    char preset[24];
    uint32_t version = saved_conditions(a, &c, preset, sizeof preset);
    gz_jw_obj(w);
    gz_jw_kint(w, "version", version);
    gz_jw_kstr(w, "preset", preset);
    gz_jw_key(w, "conditions");
    conditions_json(w, &c);
    gz_jw_kraw(w, "limits", "{\"min_members\":[2,512]}");
    gz_jw_kraw(w, "presets", "[]");
    fit_summary(a, w, &c, NULL);
    gz_jw_kraw(w, "copied_into", "[]");
    gz_jw_kbool(w, "editable", 1);
    if (a->cond_left_raw) gz_jw_kraw(w, "left_lobbies", a->cond_left_raw);
    gz_jw_end_obj(w);
    return 200;
}

/* ---- the draft of a lobby (15.1) and the terms it becomes ------------------------------------- */

/* terms.md section 11's T1, the defaults a draft changes. */
static const char T1[] =
    "0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800"
    "0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e"
    "34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02"
    "00030e08000000006af501801001001204000075301404000927c016040000ea"
    "6018090004000300100104031a04000000901c04000000241e08000000000001"
    "86a02004000000642201004010000000000000000000000000000007d0421000"
    "0000000000000000000000000003e84410000000000000006400000000000009"
    "c4";

static size_t unhex_all(const char *s, uint8_t *out, size_t cap)
{
    size_t n = strlen(s) / 2;
    if (n > cap) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return 0;
        out[i] = (uint8_t)v;
    }
    return n;
}

static int range_of(const gz_json *d, const char *k, uint64_t *mn, uint64_t *now, uint64_t *mx)
{
    const gz_json *r = d ? gz_json_get(d, k) : NULL;
    if (!r || r->type != GZ_JSON_OBJ) return 0;
    *mn = (uint64_t)jint(r, "min", (int64_t)*mn);
    *now = (uint64_t)jint(r, "now", (int64_t)*now);
    *mx = (uint64_t)jint(r, "max", (int64_t)*mx);
    return 1;
}

/* A draft into outer rules and current values, for this host's key. 0 and
 * *why when it cannot be. */
static int draft_terms(gzp_api_t *a, const gz_json *d, gz_terms_outer_t *o, gz_terms_current_t *c, const char **why)
{
    uint8_t t1[512];
    size_t n = unhex_all(T1, t1, sizeof t1);
    const char *name = jstr(d, "name"), *desc = jstr(d, "description");
    char text[300];
    *why = NULL;
    if (!n || gz_terms_parse_outer(t1, n, o) != GZ_TERMS_OK) { *why = "internal"; return 0; }
    if (!a->host_key_set) { *why = "not_a_host"; return 0; }
    memcpy(o->host_key, a->host_key, 33);
    RAND_bytes(o->lobby_salt, sizeof o->lobby_salt);
    o->target = (uint16_t)jint(d, "target", o->target);
    o->minimum = (uint16_t)jint(d, "minimum", o->minimum);
    /* The deadline is the person's, and in the future (local-api.md 15.1's
     * deadline_missing and deadline_past): T1's own is a fixed example date,
     * and a lobby opened with a past deadline ends at once. */
    if (!d || !gz_json_get(d, "deadline_at")) { *why = "deadline_missing"; return 0; }
    o->deadline = (uint64_t)jint(d, "deadline_at", 0);
    if (o->deadline <= gzp_wall_ms() / 1000u) { *why = "deadline_past"; return 0; }
    o->ready_window_ms = (uint32_t)jint(d, "ready_window_ms", o->ready_window_ms);
    o->signing_budget_ms = (uint32_t)jint(d, "signing_budget_ms", o->signing_budget_ms);
    o->step_timeout_ms = (uint32_t)jint(d, "step_timeout_ms", o->step_timeout_ms);
    o->lifetime_blocks = (uint32_t)jint(d, "lifetime_blocks", o->lifetime_blocks);
    o->winddown_blocks = (uint32_t)jint(d, "winddown_blocks", o->winddown_blocks);
    o->channel_sat = (uint64_t)jint(d, "channel_sat", (int64_t)o->channel_sat);
    o->tree_feerate = (uint32_t)jint(d, "tree_feerate_sat_per_kvb", o->tree_feerate);
    /* A draft with a claim delay is a design-2 lobby's (terms.md 9). Only the test build opens one until switch S-A
     * is turned (docs/notes/d2-open.md 10, B9b); a release build refuses the draft, never opens another lobby than asked. */
    if (d && gz_json_get(d, "claim_delay_blocks")) {
#ifndef GZ_TEST_KINDS
        *why = "bad_terms";
        return 0;
#else
        int64_t cd = jint(d, "claim_delay_blocks", 0);
        if (cd < 1 || cd > UINT16_MAX) { *why = "bad_terms"; return 0; }
        o->tree_design = 2;
        o->claim_delay = (uint16_t)cd;
#endif
    }
    /* The name, then the description, as the host's text (terms.md type 5). */
    snprintf(text, sizeof text, "%s%s%s", name ? name : "", desc && desc[0] ? "\n" : "", desc ? desc : "");
    o->description_len = (uint16_t)strlen(text) < sizeof o->description ? (uint16_t)strlen(text) : (uint16_t)sizeof o->description;
    memcpy(o->description, text, o->description_len);
    memset(c, 0, sizeof *c);
    c->version = 1;
    for (uint8_t i = 0; i < o->n_adj; i++) {
        const char *k = o->adj[i].type == GZ_TT_JOINING_FEE ? "joining_fee_sat"
                      : o->adj[i].type == GZ_TT_FEE_BASE ? "fee_base_msat" : o->adj[i].type == GZ_TT_FEE_PROP ? "fee_ppm" : NULL;
        uint64_t mn = o->adj[i].min, mx = o->adj[i].max, now = o->adj[i].min;
        if (k) range_of(d, k, &mn, &now, &mx);
        o->adj[i].min = mn;
        o->adj[i].max = mx;
        c->val[c->n_values].type = o->adj[i].type;
        c->val[c->n_values++].value = now;
    }
    if (gz_terms_check_outer(o, gz_lobby_policy()) != GZ_TERMS_OK) { *why = "bad_terms"; return 0; }
    return 1;
}

/* The draft's digest (15.1: what the person saw is what is opened): SHA-256
 * of the outer rules with a zero salt, and the current values. */
static void draft_digest(const gz_terms_outer_t *o, const gz_terms_current_t *c, char out[65])
{
    gz_terms_outer_t z = *o;
    uint8_t b[GZ_TERMS_OUTER_MAX + GZ_TERMS_CURRENT_MAX], d[32];
    size_t n;
    gz_terms_current_t cz = *c;
    memset(z.lobby_salt, 0, sizeof z.lobby_salt);
    memset(cz.outer_digest, 0, 32);
    n = gz_terms_encode_outer(&z, b, GZ_TERMS_OUTER_MAX);
    n += gz_terms_encode_current(&cz, b + n, GZ_TERMS_CURRENT_MAX);
    SHA256(b, n, d);
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", d[i]);
}

static int host_preview(gzp_api_t *a, const gz_json *d, gz_jw *w, gz_api_error *err)
{
    gz_terms_outer_t o;
    gz_terms_current_t c;
    const char *why;
    char dg[65];
    if (!draft_terms(a, d, &o, &c, &why)) {
        int deadline = !strcmp(why, "deadline_missing") || !strcmp(why, "deadline_past");
        gz_jw_obj(w);
        gz_jw_knull(w, "draft_digest");
        gz_jw_knull(w, "as_members_see_it");        /* terms that cannot be made have no view */
        gz_jw_key(w, "problems");
        gz_jw_arr(w);
        if (deadline) {                              /* 15.1: a problem of the draft, by field */
            gz_jw_obj(w);
            gz_jw_kstr(w, "field", "/deadline_at");
            gz_jw_kstr(w, "code", why);
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
        gz_jw_kraw(w, "warnings", "[]");
        gz_jw_kbool(w, "can_open", 0);
        gz_jw_key(w, "cannot_open_because");
        gz_jw_arr(w);
        gz_jw_str(w, deadline ? "problems" : why);
        gz_jw_end_arr(w);
        gz_jw_end_obj(w);
        (void)err;
        return 200;
    }
    draft_digest(&o, &c, dg);
    gz_jw_obj(w);
    gz_jw_kstr(w, "draft_digest", dg);
    gz_jw_key(w, "as_members_see_it");               /* 15.1 */
    gzp_api_draft_json(w, &o, &c);
    gz_jw_kint(w, "funding_at_minimum_sat", 0);
    gz_jw_kint(w, "funding_at_target_sat", 0);
    gz_jw_kint(w, "chain_fee_estimate_sat", 0);
    gz_jw_kint(w, "wallet_free_sat", 0);
    gz_jw_kraw(w, "covers", "{\"minimum\":true,\"target\":true}");
    gz_jw_kraw(w, "dates", "[]");
    gz_jw_kraw(w, "host_deadlines", "[]");
    gz_jw_kraw(w, "problems", "[]");
    gz_jw_key(w, "warnings");                        /* 15.1: nothing here stops the opening */
    gz_jw_arr(w);
    if (!gz_join_rate_ok(o.chain, o.tree_feerate)) { /* terms.md 9: no member's app would join it */
        gz_jw_obj(w);
        gz_jw_kstr(w, "field", "/tree_feerate_sat_per_kvb");
        gz_jw_kstr(w, "code", "host_rate_too_low");
        gz_jw_kint(w, "minimum_sat_per_kvb", gz_join_min_rate(o.chain));
        gz_jw_kint(w, "offered_sat_per_kvb", o.tree_feerate);
        gz_jw_end_obj(w);
    }
    if (!gz_claim_delay_ok(&o)) {                    /* terms.md 9: nor one with this claim delay */
        gz_jw_obj(w);
        gz_jw_kstr(w, "field", "/claim_delay_blocks");
        gz_jw_kstr(w, "code", "claim_delay_out_of_bounds");
        gz_jw_kint(w, "bound_blocks", gz_claim_delay_bound(&o));
        gz_jw_kint(w, "offered_blocks", o.claim_delay);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_kbool(w, "can_open", 1);
    gz_jw_kraw(w, "cannot_open_because", "[]");
    gz_jw_end_obj(w);
    return 200;
}

/* ---- the calls ------------------------------------------------------------------------ */

static void list_page(gzp_api_t *a, gz_jw *w, uint32_t kind)
{
    gz_jw_obj(w);
    gz_jw_key(w, "items");
    gz_jw_arr(w);
    for (size_t i = 0; i < a->view.n; i++)
        if (a->view.obj[i].kind == kind) {
            if (kind == GZ_VIEW_LOBBY) gzp_api_lobby_json(a, w, &a->view.obj[i], 1);
            else gzp_api_host_lobby_json(a, w, &a->view.obj[i], 1);
        }
    if (kind == GZ_VIEW_LOBBY) gzp_disc_items(a->disc, w);   /* found by listing (disc.h; local-api.md 21) */
    gz_jw_end_arr(w);
    gz_jw_knull(w, "next_cursor");
    gz_jw_end_obj(w);
}

static int query_json(gzp_api_t *a, gz_jw *w, const char *id)
{
    const gzp_view_obj_t *o = gzp_api_find(a, GZ_VIEW_DISCOVERY, id);
    gz_bytes_t all, v;
    int st;
    if (!o) return 0;
    all.data = o->bytes;
    all.len = o->len;
    st = gz_rec_find(all, GZ_VDQ_STATE, &v) == 1 && v.len == 1 ? v.data[0] : 1;
    gz_jw_obj(w);
    gz_jw_kstr(w, "query_id", id);
    gz_jw_kstr(w, "state", st == 2 ? "answered" : st == 3 ? "failed" : "asking");
    gz_jw_key(w, "lobbies");
    gz_jw_arr(w);
    if (gz_rec_find(all, GZ_VDQ_LOBBIES, &v) == 1) {
        size_t s = 0;
        char id2[GZ_LOCAL_ID_MAX + 1];
        for (size_t k = 0; k <= v.len; k++)
            if (k == v.len || v.data[k] == ',') {
                if (k > s && k - s <= GZ_LOCAL_ID_MAX) {
                    memcpy(id2, v.data + s, k - s);
                    id2[k - s] = 0;
                    gz_jw_str(w, id2);
                }
                s = k + 1;
            }
    }
    gz_jw_end_arr(w);
    if (gz_rec_find(all, GZ_VDQ_FAILED, &v) == 1 && v.len < 32) {
        char why[32];
        memcpy(why, v.data, v.len);
        why[v.len] = 0;
        gz_jw_kstr(w, "failed_because", why);
    } else {
        gz_jw_knull(w, "failed_because");
    }
    if (a->answer_replayed) gz_jw_kbool(w, "replayed", 1);
    gz_jw_end_obj(w);
    return 1;
}

/* A held call's answer, once the core's result came (api.c): the object it
 * acted on, as it is now (7.4: a replay answers the current state). */
static void answer(gzp_api_t *a, int call, const char *object, const char *params, gz_jw *w)
{
    const gzp_view_obj_t *o;
    switch (call) {
    case GZ_API_C_DISCOVERY_QUERY:
        if (object && query_json(a, w, object)) return;
        break;
    case GZ_API_C_JOIN:
    case GZ_API_C_READY:
    case GZ_API_C_LEAVE:
        if (object && (o = gzp_api_find(a, GZ_VIEW_LOBBY, object)) != NULL) {
            gzp_api_lobby_json(a, w, o, 0);
            return;
        }
        break;
    case GZ_API_C_HOST_OPEN:
    case GZ_API_C_HOST_START:
    case GZ_API_C_HOST_CANCEL:
    case GZ_API_C_HOST_SEAT_REMOVE:
        if (object && (o = gzp_api_find(a, GZ_VIEW_HOST_LOBBY, object)) != NULL) {
            gzp_api_host_lobby_json(a, w, o, 0);
            return;
        }
        break;
    case GZ_API_C_CONDITIONS_PUT:
        conditions_put_answer(a, w, params);
        return;
    case GZ_API_C_SETTINGS_APP_PATCH:
        (void)gzp_il_settings(a, &(gz_api_call){.id = GZ_API_C_SETTINGS_APP_GET}, NULL, w, NULL);
        return;
    case GZ_API_C_RECOVER:
        gzp_recover_answer(a, a->answer_rid, w);
        return;
    case GZ_API_C_CLOSE_APPROVE:
    case GZ_API_C_CLOSE_DECLINE:
    case GZ_API_C_CLOSE:
        gzp_close_answer(a, a->answer_rid, w);
        return;
    default:
        break;
    }
    gz_jw_raw(w, params && params[0] == '{' ? params : "{}");
}

/* With "replayed": true added to the object when the core answered from
 * the first answer (7.4; review of #79, L1). */
void gzp_api_answer(gzp_api_t *a, int call, const char *object, const char *params, gz_jw *w)
{
    a->answer_replayed = params && strstr(params, "\"replayed\":true") != NULL;
#ifdef GZP_TEST_BUILD
    if (gzp_pay_answer(a, call, a->answer_rid, object, a->answer_replayed, w)) {
        a->answer_replayed = 0;
        return;
    }
#endif
    answer(a, call, object, params, w);
    a->answer_replayed = 0;
}

/* seen_current_digest: 64 hex when given; required when `need`. */
static int seen_digest(const char *seen, int need, uint8_t out[32], gz_api_error *err)
{
    memset(out, 0, 32);
    if (!seen && need) {
        gz_api_err_set(err, "missing_field", "/seen_current_digest", NULL);
        return 400;
    }
    if (seen && !gzp_api_unhex32(seen, out)) {
        gz_api_err_set(err, "bad_value", "/seen_current_digest", NULL);
        return 400;
    }
    return 0;
}

/* The condition a failing term is held to (13.1's names, 14.2's failures). */
static const char *fit_condition(uint8_t term, uint64_t yours, uint64_t offered)
{
    switch (term) {
    case GZ_TT_JOINING_FEE: return "max_joining_fee_sat";
    case GZ_TT_FEE_BASE: return "max_fee_base_msat";
    case GZ_TT_FEE_PROP: return "max_fee_ppm";
    case GZ_TT_CHANNEL: return "min_channel_sat";
    case GZ_TT_MINIMUM: return "min_members";
    case GZ_TT_LIFETIME: return offered > yours ? "max_life_blocks" : "min_life_blocks";
    case GZ_TT_FEERATE: return "min_tree_feerate";
    case GZ_TT_PROFILE: return "profiles";
    case GZ_TT_FIT_EXIT_COST: return "max_exit_cost_sat";
    case GZ_TT_FIT_HOST_RESERVE: return "require_host_reserve";
    default: return NULL;
    }
}

/* 14.2's join refusals from the lobby's fit (13.4; GZ_VLB_FIT, u8 class, u8 term,
 * u64 yours, u64 offered): does_not_fit is conditions_not_met with the failing
 * condition and both numbers; fits_only_now is refused as such (the looser
 * comparison, compare_with current_value, is the person's choice in their
 * conditions, and the core then classes the lobby as fitting). No fit field: the
 * core has not judged it, and the join goes on as before. */
static int join_fit(gz_bytes_t all, gz_api_error *err)
{
    gz_bytes_t v;
    const char *cond, *code;
    uint64_t yours, offered;
    if (gz_rec_find(all, GZ_VLB_FIT, &v) != 1 || v.len != 18) return 0;
    if (v.data[0] != GZ_VFIT_DOES_NOT_FIT && v.data[0] != GZ_VFIT_FITS_NOW_ONLY) return 0;
    code = v.data[0] == GZ_VFIT_DOES_NOT_FIT ? "conditions_not_met" : "fits_only_now";
    yours = gz_get_u64(v.data + 2);
    offered = gz_get_u64(v.data + 10);
    if (v.data[1] == GZ_TT_FIT_JOIN_RATE) {   /* the join rule, not one of the person's conditions: its own reason */
        gz_api_err_set(err, "host_rate_too_low", NULL, "{\"minimum_sat_per_kvb\":%llu,\"offered_sat_per_kvb\":%llu}",
                       (unsigned long long)yours, (unsigned long long)offered);
        return 409;
    }
    if (v.data[1] == GZ_TT_FIT_CLAIM_DELAY) {   /* the same: no condition of theirs */
        gz_api_err_set(err, "claim_delay_out_of_bounds", NULL, "{\"bound_blocks\":%llu,\"offered_blocks\":%llu}",
                       (unsigned long long)yours, (unsigned long long)offered);
        return 409;
    }
    cond = fit_condition(v.data[1], yours, offered);
    if (cond)
        gz_api_err_set(err, code, NULL, "{\"failures\":[{\"condition\":\"%s\",\"yours\":%llu,\"offered\":%llu}]}",
                       cond, (unsigned long long)yours, (unsigned long long)offered);
    else
        gz_api_err_set(err, code, NULL, "{\"failures\":[]}");
    return 409;
}

/* A ready under at_join without the passphrase: with a request id the core
 * looks the id up first and answers a replay (7.4, "MUST look the
 * request_id up before it checks the body"; review of #79, M3), and
 * refuses a new one (field 28); without one, missing_field here. */
static int passphrase_or_replay(const gz_api_call *c, int unlock, gz_api_error *err)
{
    if (!unlock || jstr(c->body, "passphrase") || c->request_id) return 0;
    gz_api_err_set(err, "missing_field", "/passphrase", NULL);
    return 400;
}

int gzp_api_lobby_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gzp_view_obj_t *o;
    uint8_t scope[32], key[33];
    char addr[80];
    args_t x;
    int st;
    memset(&x, 0, sizeof x);
    switch (c->id) {
    case GZ_API_C_LOBBIES:
        list_page(a, w, GZ_VIEW_LOBBY);
        return 200;
    case GZ_API_C_HOST_LOBBIES:
        list_page(a, w, GZ_VIEW_HOST_LOBBY);
        return 200;
    case GZ_API_C_LOBBY:
        if (!(o = gzp_api_find(a, GZ_VIEW_LOBBY, c->path_id)))
            return gzp_disc_item(a->disc, c->path_id, w) ? 200 : not_found(err);
        gzp_api_lobby_json(a, w, o, 0);
        return 200;
    case GZ_API_C_HOST_LOBBY:
        if (!(o = gzp_api_find(a, GZ_VIEW_HOST_LOBBY, c->path_id))) return not_found(err);
        gzp_api_host_lobby_json(a, w, o, 0);
        return 200;
    case GZ_API_C_DISCOVERY_QUERY_GET:
        return query_json(a, w, c->path_id) ? 200 : not_found(err);
    case GZ_API_C_DISCOVERY_QUERY:
        if (!gzp_api_parse_host(jstr(c->body, "host"), key, addr, sizeof addr)) {
            gz_api_err_set(err, "bad_host_address", "/host", NULL);
            return 400;
        }
        put(&x, 12, key, 33);
        put(&x, 14, addr, strlen(addr));
        if (c->phase != GZ_API_PHASE_CHECK && gzp_disc_add_host(a->disc, key, addr, 1, 0) == 0)
            gzp_disc_ask_now(a->disc, key);   /* polled, chosen, and asked now (disc.h) */
        return send(a, c, GZ_CMD_LOBBY_QUERY, &x, 0, err);
    case GZ_API_C_JOIN: {
        gz_bytes_t v, all;
        const char *seen = jstr(c->body, "seen_current_digest");
        int ready = jbool(c->body, "ready", 1), at_join = a->member_signing == GZ_MEMBER_SIGNING_AT_JOIN;
        int unlock = at_join && ready;
        uint8_t sd[32];
        if (!gzp_api_scope_of(a, c->path_id, 0, scope, &o)) return not_found(err);
        all.data = o->bytes;
        all.len = o->len;
        /* The gate is opened for exactly the values the person reviewed
         * (14.3 rule 2): required with a ready under at_join, and sent to the
         * core, which binds the gate to it (review of #79, M1). */
        if ((st = seen_digest(seen, unlock, sd, err)) != 0) return st;
        if (gz_rec_find(all, GZ_VLB_CURRENT, &v) == 1 && seen) {
            uint8_t d[32];
            gz_terms_current_digest(v.data, v.len, d);
            if (memcmp(sd, d, 32) != 0) {
                gz_api_err_set(err, "terms_changed", "/seen_current_digest", NULL);
                return 409;
            }
        }
        /* 14.2: a lobby that does not fit the person's conditions is refused here, with
         * both numbers, before the passphrase (the order of checks, review L4) and before
         * anything is sent to the host: the core's own fit of this lobby (GZ_VLB_FIT,
         * the one the list shows), as terms_changed above is. */
        if ((st = join_fit(all, err)) != 0) return st;
        /* 14.3 rule 2: under at_join a ready join gives the passphrase; kind
         * A checks it before this phase (the server's derivation). */
        if (c->phase == GZ_API_PHASE_CHECK) return 0;
        if ((st = passphrase_or_replay(c, unlock, err)) != 0) return st;
        put(&x, 12, scope, 32);
        if (gz_rec_find(all, GZ_VLB_HOST_KEY, &v) != 1 || v.len != 33) return not_found(err);
        put(&x, 14, v.data, 33);
        if (gz_rec_find(all, GZ_VLB_HOST_ADDRESS, &v) != 1) return not_found(err);
        put(&x, 16, v.data, v.len);
        put8(&x, 20, (uint8_t)(ready ? 1 : 0));
        if (unlock && jstr(c->body, "passphrase")) {
            put8(&x, 24, 1);                     /* the gate open from the join (the passphrase checked) */
            put(&x, 26, sd, 32);                 /* for these values only */
        } else if (unlock) {
            put8(&x, 28, 1);                     /* no passphrase: only a replay is answered (7.4) */
        }
        return send(a, c, GZ_CMD_LOBBY_JOIN, &x, 1, err);
    }
    case GZ_API_C_READY: {
        int ready = jbool(c->body, "ready", 1), at_join = a->member_signing == GZ_MEMBER_SIGNING_AT_JOIN;
        int unlock = at_join && ready;
        uint8_t sd[32];
        if (!gzp_api_scope_of(a, c->path_id, 0, scope, NULL)) return not_found(err);
        if ((st = seen_digest(jstr(c->body, "seen_current_digest"), unlock, sd, err)) != 0) return st;
        if (c->phase == GZ_API_PHASE_CHECK) return 0;
        if ((st = passphrase_or_replay(c, unlock, err)) != 0) return st;
        put(&x, 12, scope, 32);
        if (unlock && jstr(c->body, "passphrase")) {
            put8(&x, 14, 1);
            put(&x, 16, sd, 32);                 /* the gate bound to it (#52's field 16) */
        } else if (unlock) {
            put8(&x, 28, 1);
        }
        return send(a, c, ready ? GZ_CMD_LOBBY_READY : GZ_CMD_LOBBY_UNREADY, &x, 1, err);
    }
    case GZ_API_C_LEAVE:
        if (!gzp_api_scope_of(a, c->path_id, 0, scope, NULL)) return not_found(err);
        put(&x, 12, scope, 32);
        return send(a, c, GZ_CMD_LOBBY_LEAVE, &x, 1, err);
    case GZ_API_C_LEAVE_PREVIEW:
    case GZ_API_C_LEAVE_ALONE:
        /* Leaving alone (16.3; P4): the factory by the id of its lobby, or of its factory object. */
        if (!gzp_api_scope_of(a, c->path_id, 0, scope, NULL) && !gzp_api_factory_scope(a, c->path_id, scope))
            return not_found(err);
        if (c->id == GZ_API_C_LEAVE_ALONE) {
            const char *cf = jstr(c->body, "confirm");
            if (!cf || strcmp(cf, "leave_alone") != 0) {
                gz_api_err_set(err, "confirm_mismatch", "/confirm", NULL);
                return 422;
            }
            /* kind A (4.8): the server checks the passphrase between this
             * check phase and the act; nothing is sent before it has. */
            if (c->phase == GZ_API_PHASE_CHECK) return 0;
        }
        put(&x, 12, scope, 32);
        if (c->id == GZ_API_C_LEAVE_ALONE) {
            /* The preview echoed (16.3): its id, 32 hex, and its amount. The
             * core compares both with the plan it holds now: an id that is
             * not 32 hex names no preview and goes as none (410
             * preview_expired); a negative amount goes as none (422). */
            const char *pid = jstr(c->body, "preview_id");
            int64_t amt = jint(c->body, "confirm_amount_sat_estimate", -1);
            uint8_t id[16];
            if (pid && strlen(pid) == 32 && strspn(pid, "0123456789abcdef") == 32 && unhex_all(pid, id, sizeof id) == 16)
                put(&x, 14, id, 16);
            if (amt >= 0) put64(&x, 16, (uint64_t)amt);
            /* leaving alone while a signed close is held (close.md 8, A-L5): only when the person insists */
            if (jbool(c->body, "insist", 0)) {
                uint8_t one = 1;
                put(&x, 18, &one, 1);
            }
        }
        return send(a, c, c->id == GZ_API_C_LEAVE_ALONE ? GZ_CMD_LEAVE_ALONE : GZ_CMD_LEAVE_ALONE_PREVIEW, &x,
                    c->id == GZ_API_C_LEAVE_ALONE, err);
    case GZ_API_C_HOST_PREVIEW:
        return host_preview(a, c->body, w, err);
    case GZ_API_C_RECOVER_PREVIEW:
    case GZ_API_C_RECOVER:
    case GZ_API_C_RECOVER_GET:
        return gzp_recover_call(a, c, w, err);
    case GZ_API_C_CLOSE_GET:
    case GZ_API_C_CLOSE_APPROVE:
    case GZ_API_C_CLOSE_DECLINE:
    case GZ_API_C_CLOSE_PREVIEW:
    case GZ_API_C_CLOSE:
        return gzp_close_call(a, c, w, err);
    case GZ_API_C_HOST_OPEN: {
        gz_terms_outer_t ot;
        gz_terms_current_t ct;
        const gz_json *d = c->body ? gz_json_get(c->body, "draft") : NULL;
        const char *why, *given = jstr(c->body, "draft_digest");
        char dg[65];
        uint8_t ob[GZ_TERMS_OUTER_MAX], cb[GZ_TERMS_CURRENT_MAX];
        size_t on, cn;
        if (!draft_terms(a, d, &ot, &ct, &why)) {
            gz_api_err_set(err, why, "/draft", NULL);
            return 409;
        }
        draft_digest(&ot, &ct, dg);
        if (!given || strcmp(given, dg) != 0) {
            gz_api_err_set(err, "draft_changed", "/draft_digest", NULL);
            return 409;
        }
        if (c->phase == GZ_API_PHASE_CHECK) return 0;
        on = gz_terms_encode_outer(&ot, ob, sizeof ob);
        gz_terms_outer_digest(ob, on, ct.outer_digest);
        cn = gz_terms_encode_current(&ct, cb, sizeof cb);
        if (!on || !cn) {
            gz_api_err_set(err, "bad_terms", "/draft", NULL);
            return 409;
        }
        put(&x, 12, ob, on);
        put(&x, 14, cb, cn);
        put8(&x, 16, (uint8_t)jbool(d, "listed", 1));
        return send(a, c, GZ_CMD_LOBBY_OPEN, &x, 1, err);
    }
    case GZ_API_C_HOST_START:
        if (!gzp_api_scope_of(a, c->path_id, 1, scope, NULL)) return not_found(err);
        put(&x, 12, scope, 32);
        put64(&x, 14, (uint64_t)jint(c->body, "confirm_funding_max_sat", 0));
        return send(a, c, GZ_CMD_LOBBY_START, &x, 1, err);
    case GZ_API_C_HOST_CANCEL:
        if (!gzp_api_scope_of(a, c->path_id, 1, scope, NULL)) return not_found(err);
        put(&x, 12, scope, 32);
        return send(a, c, GZ_CMD_LOBBY_CANCEL, &x, 1, err);
    case GZ_API_C_HOST_SEAT_REMOVE: {
        gz_bytes_t all, v;
        if (!gzp_api_scope_of(a, c->path_id, 1, scope, &o)) return not_found(err);
        all.data = o->bytes;
        all.len = o->len;
        if (!c->path_id2 || gz_rec_find(all, GZ_VHL_SEATS, &v) != 1) return not_found(err);
        for (size_t k = 0; k + GZ_VHL_SEAT_LEN <= v.len; k += GZ_VHL_SEAT_LEN) {
            uint8_t dd[32];
            char sid[17];
            SHA256(v.data + k, 33, dd);
            for (int i = 0; i < 8; i++) snprintf(sid + 2 * i, 3, "%02x", dd[i]);
            if (strcmp(sid, c->path_id2) != 0) continue;
            put(&x, 12, scope, 32);
            put(&x, 14, v.data + k, 33);
            return send(a, c, GZ_CMD_LOBBY_REMOVE, &x, 1, err);
        }
        return not_found(err);
    }
    case GZ_API_C_PAUSE: {
        /* 11.3: no request id; the version, when the client read one. */
        int on = jbool(c->body, "on", 1);
        int64_t ver = jint(c->body, "based_on_version", -1);
        put8(&x, 12, (uint8_t)(on ? 1 : 0));
        if (ver >= 0) put32(&x, 14, (uint32_t)ver);
        return send(a, c, GZ_CMD_API_PAUSE, &x, 0, err);
    }
    case GZ_API_C_SIGNING_PUT: {
        /* 14.3: the server checked the fresh sign-in and the echo; the core
         * checks them again (an API request, field 16). */
        const char *ms = jstr(c->body, "member_signing"), *cf = jstr(c->body, "confirm_member_signing");
        int v = !ms ? -1 : !strcmp(ms, "at_join") ? 0 : !strcmp(ms, "auto") ? 1 : !strcmp(ms, "when_unlocked") ? 2 : -1;
        if (v < 0) {
            gz_api_err_set(err, "bad_value", "/member_signing", NULL);
            return 400;
        }
        put8(&x, 12, (uint8_t)v);
        put32(&x, 14, (uint32_t)jint(c->body, "based_on_version", 0));
        if (cf && !strcmp(cf, "auto")) put8(&x, 16, 1);
        return send(a, c, GZ_CMD_API_SET_SIGNING, &x, 1, err);
    }
    case GZ_API_C_SETTINGS_APP_GET:
        return gzp_il_settings(a, c, err, w, NULL);
    case GZ_API_C_SETTINGS_APP_PATCH: {
        /* 4.10 IL-2: the checks, then the settings record saved before the answer */
        uint32_t s = 0;
        int st = gzp_il_settings(a, c, err, w, &s);
        if (st) return st;
        put32(&x, 12, s);
        return send(a, c, GZ_CMD_API_SET_LOCK_AFTER, &x, 0, err);
    }
    case GZ_API_C_CONDITIONS_GET:
        return conditions_get(a, w);
    case GZ_API_C_CONDITIONS_PREVIEW:
    case GZ_API_C_CONDITIONS_PUT: {
        gz_lobby_conditions_t now, nc;
        const char *bad, *names[16];
        uint8_t l[16], cb[400];
        size_t nl, n;
        char preset[24];
        (void)saved_conditions(a, &now, preset, sizeof preset);
        if (!conditions_from(c->body ? gz_json_get(c->body, "conditions") : NULL, &nc, &bad)) {
            gz_api_err_set(err, "bad_value", bad, NULL);
            return 400;
        }
        nl = loosens(&now, &nc, l, names);
        if (c->id == GZ_API_C_CONDITIONS_PREVIEW) {
            gz_jw_obj(w);
            name_list(w, "loosens", names, nl);
            fit_summary(a, w, &nc, NULL);
            gz_jw_kraw(w, "would_leave", "[]");
            gz_jw_kraw(w, "problems", "[]");
            gz_jw_end_obj(w);
            return 200;
        }
        if (nl && !c->fresh) {                         /* 13.2: a loosening is kind B */
            gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL);
            return 403;
        }
        {
            /* The echo: exactly what the change loosens, by name. */
            const gz_json *cl = gz_json_get(c->body, "confirm_loosens"), *m;
            size_t k = 0, ok = 1;
            for (m = cl && cl->type == GZ_JSON_ARR ? cl->child : NULL; m; m = m->next, k++)
                if (m->type != GZ_JSON_STR || k >= nl || strcmp(m->s, names[k]) != 0) ok = 0;
            if (!ok || k != nl) {
                gz_jw w2;
                (void)w2;
                gz_api_err_set(err, "confirm_mismatch", "/confirm_loosens", NULL);
                return 409;
            }
        }
        n = cond_encode(&nc, cb, sizeof cb);
        put(&x, 12, cb, n);
        {
            /* No fallback to the current version: a PUT that names none would
             * overwrite another tab's change (7.4; review of #79, L4). */
            int64_t based = jint(c->body, "based_on_version", -1);
            if (based < 0 || based > 0xffffffffll) {
                gz_api_err_set(err, based < 0 && !gz_json_get(c->body, "based_on_version") ? "missing_field" : "bad_value",
                               "/based_on_version", NULL);
                return 400;
            }
            put32(&x, 14, (uint32_t)based);
        }
        if (nl) put(&x, 16, l, nl);
        if (jstr(c->body, "preset") && strlen(jstr(c->body, "preset")) <= 16 && strcmp(jstr(c->body, "preset"), "custom"))
            put(&x, 18, jstr(c->body, "preset"), strlen(jstr(c->body, "preset")));
        return send(a, c, GZ_CMD_API_SET_CONDITIONS, &x, nl > 0, err);
    }
    default:
        return -1;
    }
}

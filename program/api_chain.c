/* SPDX-License-Identifier: MIT */
/* The chain sources in the local API (api_chain.h; spec/local-api.md 20.3 and its D-chainwire-9 fields). No
 * answer here carries a secret: a source is shown by its address and its settings text, which names a cookie or
 * password file by its path, never what is in it. */
#include "api_chain.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api_lobby.h"
#include "csrc.h"
#include "gzp.h"

static const char *source_state(const gzp_src_status_t *s, int disagree)
{
    switch (s->state) {
    case GZP_SRC_OK: return disagree ? "disagrees" : "ok";
    case GZP_SRC_LAGGING: return "lagging";
    case GZP_SRC_CHECKING: return "catching_up";
    case GZP_SRC_UNREACHABLE: return "unreachable";
    default: return gzp_src_state_name(s->state);   /* key_unconfirmed, key_changed, wrong_network, refused */
    }
}

static const char *protocol(const gz_source_spec *s)
{
    switch (s->kind) {
    case GZ_SOURCE_ESPLORA: return strncmp(s->url, "https://", 8) == 0 ? "https" : "http";
    case GZ_SOURCE_ELECTRUM: return s->tls ? "electrum_tls" : "electrum_tcp";
    case GZ_SOURCE_OWN_NODE: return "bitcoin_rpc";
    default: return "none";
    }
}

/* One source. `you`: it came from the settings, whose every source has the operator `you` (20.3). */
static void source_json(gz_jw *w, const gzp_src_status_t *s, char prefix, size_t i, int disagree, int you)
{
    char id[24], addr[GZ_SOURCE_URL_MAX + 16], text[GZ_SOURCE_TEXT_MAX], hex[65];
    uint64_t mono = gzp_mono_ms();
    int64_t wall = (int64_t)(gzp_wall_ms() / 1000u);
    snprintf(id, sizeof id, "%c%zu", prefix, i + 1);
    gz_source_address(&s->spec, addr, sizeof addr);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "name", addr);
    gz_jw_kstr(w, "kind", gz_source_kind_name(s->spec.kind));
    gz_jw_kstr(w, "operator", you ? "you" : s->spec.operator_id[0] ? s->spec.operator_id : "unknown");
    gz_jw_kstr(w, "protocol", protocol(&s->spec));
    gz_jw_kstr(w, "state", source_state(s, disagree));
    if (s->have_tip) gz_jw_kint(w, "height", s->tip_height);
    else gz_jw_knull(w, "height");
    if (s->checked_ms && s->checked_ms <= mono) gz_jw_kint(w, "checked_at", wall - (int64_t)((mono - s->checked_ms) / 1000u));
    else gz_jw_knull(w, "checked_at");
    gz_jw_kint(w, "behind", s->behind);
    gz_jw_kstr(w, "last_error", s->error[0] ? s->error : NULL);
    if (s->spec.kind == GZ_SOURCE_ELECTRUM && s->spec.tls) {
        /* the key shown (D-chainwire-7): first contact names it; a changed one is refused until confirmed */
        if (s->key_known) gzp_hex(s->key, 32, hex);
        gz_jw_kstr(w, "key", s->key_known ? hex : NULL);
        gz_jw_kbool(w, "key_confirmed", s->spec.pinned && s->state != GZP_SRC_KEY_CHANGED);
    }
    gz_jw_kstr(w, "settings", gz_source_format(&s->spec, text, sizeof text) ? text : NULL);
    gz_jw_end_obj(w);
}

static void connections_get(gzp_api_t *a, gz_jw *w)
{
    gzp_csrc_view_t v;
    const char *mode = "public";
    int active = a->chain && a->chain->active;
    if (a->chain) gzp_csrc_view(a->chain, &v);
    else memset(&v, 0, sizeof v);
    for (size_t i = 0; i < v.n; i++) {
        if (v.src[i].spec.kind == GZ_SOURCE_OWN_NODE) mode = "own_node";
        else if (v.src[i].spec.kind == GZ_SOURCE_ELECTRUM && strcmp(mode, "own_node") != 0) mode = "own_server";
    }
    gz_jw_obj(w);
    gz_jw_kint(w, "version", v.version + 1);   /* 1 before any change saved (the S1 read's) */
    gz_jw_key(w, "chain");
    gz_jw_obj(w);
    gz_jw_kstr(w, "mode", mode);
    gz_jw_key(w, "servers");
    gz_jw_arr(w);
    for (size_t i = 0; active && i < v.n; i++) source_json(w, &v.src[i], 's', i, v.tips_disagree, v.from_settings);
    gz_jw_end_arr(w);
    gz_jw_knull(w, "own_server");
    gz_jw_knull(w, "own_node");
    /* D-chainwire-9 */
    gz_jw_kbool(w, "sources_disagree", active && v.tips_disagree);
    gz_jw_kbool(w, "compared", active && v.n >= 2);
    gz_jw_key(w, "one_source");
    gz_jw_obj(w);
    gz_jw_kbool(w, "on", active && v.n == 1);
    gz_jw_kbool(w, "accepted", v.accept_one);
    gz_jw_kstr(w, "limit", GZP_ONE_SOURCE_LIMIT);
    gz_jw_kstr(w, "rule", "docs/SLICES.md, Chain sources");
    gz_jw_end_obj(w);
    if (v.n_pend) {
        gz_jw_key(w, "pending");
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", v.pend == GZP_PEND_READY ? "ready" : v.pend == GZP_PEND_HELD ? "held" : "syncing");
        gz_jw_kstr(w, "why", v.pend_why[0] ? v.pend_why : NULL);
        gz_jw_key(w, "servers");
        gz_jw_arr(w);
        for (size_t i = 0; i < v.n_pend; i++) source_json(w, &v.pending[i], 'p', i, 0, 1);
        gz_jw_end_arr(w);
        gz_jw_end_obj(w);
    } else {
        gz_jw_knull(w, "pending");
    }
    gz_jw_kstr(w, "start_uses", a->opt && a->opt->n_chain_urls ? "command_line" : "settings");
    gz_jw_end_obj(w);
    gz_jw_kraw(w, "listings", "{\"nostr\":{\"on\":false},\"relays\":[]}");
    gz_jw_kraw(w, "hosts", "[]");
    gz_jw_kraw(w, "privacy", "{\"route\":\"direct\"}");
    gz_jw_end_obj(w);
}

static const char *jstr(const gz_json *o, const char *k)
{
    const gz_json *m = o ? gz_json_get(o, k) : NULL;
    return m && m->type == GZ_JSON_STR && strlen(m->s) == m->len ? m->s : NULL;
}

/* Saves the set, makes it the pending one, answers with the connections. */

/* The network the store is checked against when it is loaded (main.c: the program's own name, "regtest" in a
 * test build's local chain), not the name the API shows. */
static const char *store_network(const gzp_api_t *a)
{
    return a->opt && a->opt->network ? a->opt->network : a->network;
}

static int save_and_propose(gzp_api_t *a, const gz_source_spec *src, size_t n, int accept_one, gz_jw *w,
                            gz_api_error *err)
{
    gzp_csrc_view_t v;
    gzp_csrc_view(a->chain, &v);
    if (!a->data_dir || gzp_csrc_save(a->data_dir, store_network(a), src, n, accept_one, v.version + 1) != 0) {
        gzp_log("chain-sources-save failed");
        gz_api_err_set(err, "internal", NULL, "{\"ref\":\"chain-sources-save\"}");
        return 500;
    }
    gzp_csrc_set_meta(a->chain, v.version + 1, accept_one, v.from_settings);
    if (gzp_csrc_propose(a->chain, src, n) != 0) gzp_log("chain-sources saved; used at the next start");
    gzp_log("chain-sources-changed count=%zu version=%u", n, v.version + 1);
    connections_get(a, w);
    return 200;
}

/* An error's field is kept as a pointer until the reply is written, after this call returns: constant text */
static const char *const SOURCE_PTR[GZP_CHAIN_SERVERS] = {"/chain/sources/0", "/chain/sources/1",
                                                         "/chain/sources/2", "/chain/sources/3"};
_Static_assert(GZP_CHAIN_SERVERS == 4, "one pointer text for each source");

static int connections_patch(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gz_json *chain = gz_json_get(c->body, "chain"), *list, *m, *acc;
    gz_source_spec src[GZP_CHAIN_SERVERS];
    gzp_csrc_view_t v;
    size_t n = 0;
    int accept = 0;
    const char *ptr;
    if (gz_json_get(c->body, "listings") || gz_json_get(c->body, "hosts") || gz_json_get(c->body, "privacy")) {
        gz_api_err_set(err, "not_in_this_release", NULL, "{\"release\":\"1.0.0\"}");
        return 501;
    }
    if (!chain) {
        gz_api_err_set(err, "missing_field", "/chain", NULL);
        return 400;
    }
    if (!a->chain || !a->chain->active || !a->chain->cs) {
        /* --no-chain, or the chain stopped: nothing to change while running */
        gz_api_err_set(err, "not_in_this_release", "/chain", "{\"release\":\"later\"}");
        return 501;
    }
    gzp_csrc_view(a->chain, &v);
    if (gz_json_get(c->body, "based_on_version")->i != (int64_t)v.version + 1) {
        gz_api_err_set(err, "changed_elsewhere", "/based_on_version", "{\"version\":%u}", v.version + 1);
        return 409;
    }
    for (m = chain->child; m; m = m->next) {
        int known = (m->key_len == 7 && !memcmp(m->key, "sources", 7)) ||
                    (m->key_len == 17 && !memcmp(m->key, "accept_one_source", 17));
        if (!known) {
            gz_api_err_set(err, "unknown_field", "/chain", NULL);
            return 400;
        }
    }
    list = gz_json_get(chain, "sources");
    if (!list) {
        gz_api_err_set(err, "missing_field", "/chain/sources", NULL);
        return 400;
    }
    if (list->type != GZ_JSON_ARR || list->len == 0 || list->len > GZP_CHAIN_SERVERS) {
        gz_api_err_set(err, "bad_value", "/chain/sources", "{\"min\":1,\"max\":%d}", GZP_CHAIN_SERVERS);
        return 400;
    }
    acc = gz_json_get(chain, "accept_one_source");
    if (acc && acc->type != GZ_JSON_BOOL) {
        gz_api_err_set(err, "bad_value", "/chain/accept_one_source", NULL);
        return 400;
    }
    accept = acc && acc->i;
    for (m = list->child; m; m = m->next, n++) {
        const char *kind = jstr(m, "kind"), *text = jstr(m, "settings");
        gz_source_kind k;
        char why[160];
        ptr = SOURCE_PTR[n];
        if (m->type != GZ_JSON_OBJ || m->len != 2 || !kind || !text || !gz_source_kind_from_name(kind, &k)) {
            gz_api_err_set(err, "bad_value", ptr, "{\"reason\":\"a source is {kind, settings}; kind esplora, "
                                                  "electrum or own-node\"}");
            return 400;
        }
        if (!gz_source_parse(k, text, &src[n], why, sizeof why)) {
            /* the reason never repeats the text (it could hold what the person should not have typed) */
            gz_jw q;
            gz_jw_init(&q);
            gz_jw_obj(&q);
            gz_jw_kstr(&q, "reason", why);
            gz_jw_end_obj(&q);
            gz_api_err_set(err, "bad_value", ptr, "%s", q.err ? "{}" : q.buf);
            gz_jw_free(&q);
            return 400;
        }
        for (size_t j = 0; j < n; j++)
            if (gz_source_same_server(&src[j], &src[n])) {
                gz_api_err_set(err, "bad_value", ptr, "{\"reason\":\"the same source twice\"}");
                return 400;
            }
    }
    if (n == 1 && !accept) {
        /* D-chainwire-4: one source only with its limit accepted (the plan's words, docs/SLICES.md) */
        gz_api_err_set(err, "one_source_not_accepted", "/chain/accept_one_source",
                       "{\"limit\":\"%s\",\"rule\":\"docs/SLICES.md, Chain sources\"}", GZP_ONE_SOURCE_LIMIT);
        return 409;
    }
    return save_and_propose(a, src, n, n == 1, w, err);
}

static int key_confirm(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const char *addr = jstr(c->body, "address"), *key = jstr(c->body, "key"), *ck = jstr(c->body, "confirm_key");
    gz_source_spec src[GZP_CHAIN_SERVERS];
    uint8_t k[32];
    size_t n = 0;
    int rc;
    gzp_csrc_view_t v;
    if (!addr || !key || !ck) {
        gz_api_err_set(err, "bad_value", NULL, NULL);
        return 400;
    }
    if (strlen(key) != 64 || !gzp_api_unhex32(key, k)) {
        gz_api_err_set(err, "bad_value", "/key", NULL);
        return 400;
    }
    if (strcmp(key, ck) != 0) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm_key", NULL);
        return 409;
    }
    if (!a->chain || !a->chain->active || !a->chain->cs) {
        gz_api_err_set(err, "not_found", "/address", NULL);
        return 404;
    }
    rc = gzp_csrc_confirm_key(a->chain, addr, k, src, &n);
    if (rc == -1) {
        gz_api_err_set(err, "not_found", "/address", NULL);
        return 404;
    }
    if (rc == -2) {
        /* only the key the server showed, and the person was shown */
        gz_api_err_set(err, "key_not_shown", "/key", NULL);
        return 409;
    }
    gzp_csrc_view(a->chain, &v);
    gzp_log("chain-key-confirmed address=%s key=%s", addr, key);
    return save_and_propose(a, src, n, n == 1 ? 1 : v.accept_one, w, err);
}

int gzp_api_chain_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    switch (c->id) {
    case GZ_API_C_CONNECTIONS_GET: connections_get(a, w); return 200;
    case GZ_API_C_CONNECTIONS_PATCH: return connections_patch(a, c, w, err);
    case GZ_API_C_CHAIN_KEY_CONFIRM: return key_confirm(a, c, w, err);
    default: gz_api_err_set(err, "not_found", NULL, NULL); return 404;
    }
}

void gzp_api_chain_strip(gzp_api_t *a, int *state, int *servers, int *operators)
{
    gzp_csrc_view_t v;
    int answering = 0, ops = 0, you = 0;
    *servers = *operators = 0;
    if (!a->chain || !a->chain->active) {
        *state = GZ_API_CHAIN_UNREACHABLE;
        return;
    }
    if (!a->chain->have_tip) {
        *state = GZ_API_CHAIN_CATCHING_UP;
        return;
    }
    gzp_csrc_view(a->chain, &v);
    for (size_t i = 0; i < v.n; i++) {
        int dup = 0;
        if (v.src[i].state != GZP_SRC_OK && v.src[i].state != GZP_SRC_LAGGING) continue;
        answering++;
        if (v.from_settings) {
            you = 1;   /* every source the person set has the operator `you`, one for all (20.3) */
            continue;
        }
        for (size_t j = 0; j < i; j++)
            dup = dup || ((v.src[j].state == GZP_SRC_OK || v.src[j].state == GZP_SRC_LAGGING) &&
                          v.src[j].spec.operator_id[0] && !strcmp(v.src[j].spec.operator_id, v.src[i].spec.operator_id));
        ops += !dup;
    }
    *servers = answering;
    *operators = ops + you;
    if (answering == 0 && v.worker == GZ_CHAIN_OK) *servers = *operators = 1;   /* not read yet: the worker's tip */
    if (v.tips_disagree) *state = GZ_API_CHAIN_DISAGREE;
    else if (answering == 0 && (v.worker == GZ_CHAIN_UNREACHABLE || v.worker == GZ_CHAIN_NO_QUORUM))
        *state = GZ_API_CHAIN_UNREACHABLE;
    /* [CRITICAL] D-chainwire-8: `agree` needs a built-in server (11.2, 20.3) and the program has no built-in list:
     * sources compared are still one_source in the strip until the owner settles it */
    else *state = GZ_API_CHAIN_ONE_SOURCE;
}

void gzp_api_chain_turn(gzp_api_t *a)
{
    gzp_csrc_view_t v;
    if (!a->srv || !a->chain || !a->chain->cs) return;
    gzp_csrc_view(a->chain, &v);
    if (v.gen == a->chain_gen_seen) return;
    a->chain_gen_seen = v.gen;
    gz_api_notify(a->srv, "chain", NULL);
    gz_api_notify(a->srv, "status", NULL);
}

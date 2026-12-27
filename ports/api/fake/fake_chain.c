/* SPDX-License-Identifier: MIT */
/* TEST ONLY: the chain sources in the test backend (spec/local-api.md 20.3.1), for the interface's tests. Two
 * sources at the start: an own node, answering, and an Electrum server over TLS whose key is not confirmed yet.
 * A PATCH makes its sources the pending set ("syncing"); a source whose settings name "lies" makes the sources
 * disagree; one whose settings name "gone" is taken at once and is unreachable, so the sources are "waiting"
 * (D-chainwire-3) until accept-one-source. swap-now puts a pending set in use at once. Every change is kind A
 * (the route's passphrase) with the echo of every address (confirm_hosts). Called with the backend's mutex held. */
#include <stdio.h>
#include <string.h>

#include "fake_chain.h"

#define FC_MAX 4
#define FC_KEY "5a1e0f3c9b8d7e6f5a4b3c2d1e0f9a8b7c6d5e4f3a2b1c0d9e8f7a6b5c4d3e2f"

static struct {
    int init, version, n, pn, accept, key_ok, accept_now;
    char kind[FC_MAX][16], set[FC_MAX][260], pkind[FC_MAX][16], pset[FC_MAX][260];
} S;

static void init(void)
{
    if (S.init) return;
    S.init = 1;
    S.version = 1;
    S.n = 2;
    snprintf(S.kind[0], sizeof S.kind[0], "own-node");
    snprintf(S.set[0], sizeof S.set[0], "localhost:38332,cookie=/n/signet/.cookie,operator=me");
    snprintf(S.kind[1], sizeof S.kind[1], "electrum");
    snprintf(S.set[1], sizeof S.set[1], "electrum.example:50002,tls=on");
}

static int gone(void)
{
    for (int i = 0; i < S.n; i++)
        if (strstr(S.set[i], "gone")) return i + 1;
    return 0;
}

static int lies(void)
{
    for (int i = 0; i < S.n; i++)
        if (strstr(S.set[i], "lies")) return 1;
    return 0;
}

static void addr_of(const char *set, char *out, size_t cap)
{
    size_t n = strcspn(set, ",");
    snprintf(out, cap, "%.*s", (int)(n < cap ? n : cap - 1), set);
}

static void server(gz_jw *w, char prefix, int i, const char *kind, const char *set, int pending)
{
    char id[16], addr[260];
    int el = strcmp(kind, "electrum") == 0 && !strstr(set, "tls=off");
    addr_of(set, addr, sizeof addr);
    snprintf(id, sizeof id, "%c%d", prefix, i + 1);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "name", addr);
    gz_jw_kstr(w, "kind", kind);
    gz_jw_kstr(w, "operator", pending || strstr(set, "operator=you") ? "you" : strcmp(kind, "own-node") == 0 ? "me" : "electrum.example");
    gz_jw_kstr(w, "protocol", strcmp(kind, "own-node") == 0 ? "bitcoin_rpc" : el ? "electrum_tls" : strcmp(kind, "esplora") == 0 ? "https" : "electrum_tcp");
    if (pending) gz_jw_kstr(w, "state", "catching_up");
    else if (strstr(set, "gone")) gz_jw_kstr(w, "state", "unreachable");
    else if (el && !S.key_ok) gz_jw_kstr(w, "state", "key_unconfirmed");
    else gz_jw_kstr(w, "state", lies() ? "disagrees" : "ok");
    if (pending) gz_jw_knull(w, "height");
    else gz_jw_kint(w, "height", 330437);
    gz_jw_kint(w, "checked_at", 1794434280);
    gz_jw_kint(w, "behind", 0);
    if (el && !S.key_ok && !pending) gz_jw_kstr(w, "last_error", "its key is not confirmed yet");
    else gz_jw_knull(w, "last_error");
    if (el) {
        gz_jw_kstr(w, "key", FC_KEY);
        gz_jw_kbool(w, "key_confirmed", S.key_ok);
    }
    gz_jw_kstr(w, "settings", set);
    gz_jw_end_obj(w);
}

void gz_fake_connections_get(gz_jw *w, const char *hosts_json)
{
    init();
    gz_jw_obj(w);
    gz_jw_kint(w, "version", S.version);
    gz_jw_key(w, "chain");
    gz_jw_obj(w);
    gz_jw_kstr(w, "mode", "own_node");
    gz_jw_key(w, "servers");
    gz_jw_arr(w);
    for (int i = 0; i < S.n; i++) server(w, 's', i, S.kind[i], S.set[i], 0);
    gz_jw_end_arr(w);
    gz_jw_knull(w, "own_server");
    gz_jw_knull(w, "own_node");
    gz_jw_kbool(w, "sources_disagree", lies());
    gz_jw_kbool(w, "compared", S.n >= 2);
    gz_jw_key(w, "one_source");
    gz_jw_obj(w);
    gz_jw_kbool(w, "on", S.n == 1 || S.accept);   /* one operator */
    gz_jw_kbool(w, "accepted", S.accept);
    gz_jw_kstr(w, "limit", "One source: it can hide a transaction from you, or delay one, and the app cannot compare");
    gz_jw_kstr(w, "rule", "docs/SLICES.md, Chain sources");
    gz_jw_end_obj(w);
    gz_jw_key(w, "waiting");
    gz_jw_obj(w);
    gz_jw_kbool(w, "on", gone() != 0);
    if (gone()) {
        char a[260];
        addr_of(S.set[gone() - 1], a, sizeof a);
        gz_jw_kstr(w, "unreachable", a);
        gz_jw_kint(w, "since", 1794434000);
    } else {
        gz_jw_knull(w, "unreachable");
        gz_jw_knull(w, "since");
    }
    gz_jw_kbool(w, "accepted", gone() && S.accept_now);
    if (gone() && S.accept_now) gz_jw_kint(w, "accepted_at", 1794434060);
    else gz_jw_knull(w, "accepted_at");
    gz_jw_kstr(w, "limit", "One source: it can hide a transaction from you, or delay one, and the app cannot compare");
    gz_jw_end_obj(w);
    gz_jw_kint(w, "operators", S.accept ? 1 : S.n);   /* a set from the settings is one operator, `you` */
    if (S.pn) {
        gz_jw_key(w, "pending");
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", "syncing");
        gz_jw_kstr(w, "why", "catching up to block 330437");
        gz_jw_kbool(w, "confirmed", 0);
        gz_jw_key(w, "servers");
        gz_jw_arr(w);
        for (int i = 0; i < S.pn; i++) server(w, 'p', i, S.pkind[i], S.pset[i], 1);
        gz_jw_end_arr(w);
        gz_jw_end_obj(w);
    } else {
        gz_jw_knull(w, "pending");
    }
    gz_jw_kstr(w, "start_uses", "settings");
    gz_jw_end_obj(w);
    gz_jw_kraw(w, "listings", "{\"nostr\":{\"on\":false},\"relays\":[]}");
    gz_jw_kraw(w, "hosts", hosts_json);
    gz_jw_kraw(w, "privacy", "{\"route\":\"direct\"}");
    gz_jw_end_obj(w);
}

static const char *str(const gz_json *o, const char *k)
{
    const gz_json *v = o ? gz_json_get(o, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

/* The echo of every address shown, in order (local-api.md 20.3.1). */
static int hosts_echo(const gz_json *body, const gz_json *list, gz_api_error *err)
{
    const gz_json *e = gz_json_get(body, "confirm_hosts"), *m, *x;
    if (!e || e->type != GZ_JSON_ARR || e->len != list->len) goto bad;
    for (m = list->child, x = e->child; m && x; m = m->next, x = x->next) {
        char a[260];
        const char *s = str(m, "settings");
        addr_of(s ? s : "", a, sizeof a);
        if (x->type != GZ_JSON_STR || strcmp(x->s, a) != 0) goto bad;
    }
    return 0;
bad:
    gz_api_err_set(err, "confirm_mismatch", "/confirm_hosts", NULL);
    return 409;
}

int gz_fake_connections_patch(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check)
{
    const gz_json *ch = gz_json_get(body, "chain"), *list, *m, *acc, *ver = gz_json_get(body, "based_on_version");
    static const char *const PTR[FC_MAX] = {"/chain/sources/0", "/chain/sources/1", "/chain/sources/2",
                                            "/chain/sources/3"}; /* kept until the reply is written */
    const char *ptr;
    int n = 0;
    init();
    if (gz_json_get(body, "listings") || gz_json_get(body, "hosts") || gz_json_get(body, "privacy")) {
        gz_api_err_set(err, "not_in_this_release", NULL, "{\"release\":\"1.0.0\"}");
        return 501;
    }
    if (!ver || ver->i != S.version) {
        gz_api_err_set(err, "changed_elsewhere", "/based_on_version", "{\"version\":%d}", S.version);
        return 409;
    }
    list = ch ? gz_json_get(ch, "sources") : NULL;
    if (!list || list->type != GZ_JSON_ARR || list->len < 1 || list->len > FC_MAX) {
        gz_api_err_set(err, "bad_value", "/chain/sources", "{\"min\":1,\"max\":4}");
        return 400;
    }
    for (m = list->child; m; m = m->next, n++) {
        const char *k = str(m, "kind"), *s = str(m, "settings");
        ptr = PTR[n];
        if (!k || !s || (strcmp(k, "own-node") && strcmp(k, "electrum") && strcmp(k, "esplora")) || !*s ||
            strlen(s) >= sizeof S.pset[0]) {
            gz_api_err_set(err, "bad_value", ptr, "{\"reason\":\"a source is {kind, settings}\"}");
            return 400;
        }
        if (strstr(s, "password=")) {
            gz_api_err_set(err, "bad_value", ptr, "{\"reason\":\"a password is never given here: put it in a file "
                                                  "closed to others and give password-file=/PATH\"}");
            return 400;
        }
        if (strstr(s, "remote=yes")) {
            gz_api_err_set(err, "bad_value", ptr, "{\"reason\":\"a node on another machine is set on the command "
                                                  "line only\"}");
            return 400;
        }
    }
    {
        int st = hosts_echo(body, list, err);
        if (st) return st;
    }
    acc = gz_json_get(ch, "accept_one_source");
    /* every source set here has the operator `you`: one operator, whatever their number (20.3) */
    if (!(acc && acc->type == GZ_JSON_BOOL && acc->i)) {
        gz_api_err_set(err, "one_source_not_accepted", "/chain/accept_one_source",
                       "{\"limit\":\"One source: it can hide a transaction from you, or delay one, and the app cannot "
                       "compare\",\"rule\":\"docs/SLICES.md, Chain sources\"}");
        return 409;
    }
    if (check) return 0;
    n = 0;
    for (m = list->child; m; m = m->next, n++) {
        snprintf(S.pkind[n], sizeof S.pkind[n], "%s", str(m, "kind"));
        snprintf(S.pset[n], sizeof S.pset[n], "%s", str(m, "settings"));
    }
    S.pn = n;
    S.version++;
    /* a set that lies is taken over at once, so the interface's tests see the disagreement */
    for (int i = 0; i < n; i++)
        if (strstr(S.pset[i], "lies") || strstr(S.pset[i], "gone")) {
            S.n = n;
            memcpy(S.kind, S.pkind, sizeof S.kind);
            memcpy(S.set, S.pset, sizeof S.set);
            S.pn = 0;
            break;
        }
    S.accept = 1;
    S.accept_now = 0;
    gz_fake_connections_get(w, hosts_json);
    return 200;
}

int gz_fake_chain_key(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check)
{
    const char *a = str(body, "address"), *k = str(body, "key"), *ck = str(body, "confirm_key");
    init();
    if (!a || !k || !ck || strcmp(k, ck) != 0) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm_key", NULL);
        return 409;
    }
    if (strcmp(a, "electrum.example:50002") != 0) {
        gz_api_err_set(err, "not_found", "/address", NULL);
        return 404;
    }
    if (strcmp(k, FC_KEY) != 0) {
        gz_api_err_set(err, "key_not_shown", "/key", NULL);
        return 409;
    }
    if (check) return 0;
    S.key_ok = 1;
    S.version++;
    gz_fake_connections_get(w, hosts_json);
    return 200;
}

int gz_fake_chain_accept(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check)
{
    const char *cf = str(body, "confirm"), *cu = str(body, "confirm_unreachable");
    char a[260];
    init();
    if (!cf || strcmp(cf, "accept_one_source") != 0) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm", NULL);
        return 409;
    }
    if (!gone()) {
        gz_api_err_set(err, "not_waiting", NULL, NULL);
        return 409;
    }
    addr_of(S.set[gone() - 1], a, sizeof a);
    if (!cu || strcmp(cu, a) != 0) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm_unreachable", NULL);
        return 409;
    }
    if (check) return 0;
    S.accept_now = 1;
    gz_fake_connections_get(w, hosts_json);
    return 200;
}

int gz_fake_chain_swap_now(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check)
{
    const char *cf = str(body, "confirm");
    const gz_json *v = gz_json_get(body, "confirm_version");
    init();
    if (!cf || strcmp(cf, "swap_now") != 0) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm", NULL);
        return 409;
    }
    if (!S.pn) {
        gz_api_err_set(err, "nothing_pending", NULL, NULL);
        return 409;
    }
    if (!v || v->i != S.version) {
        gz_api_err_set(err, "changed_elsewhere", "/confirm_version", "{\"version\":%d}", S.version);
        return 409;
    }
    if (check) return 0;
    S.n = S.pn;
    memcpy(S.kind, S.pkind, sizeof S.kind);
    memcpy(S.set, S.pset, sizeof S.set);
    S.pn = 0;
    S.accept_now = 0;
    S.version++;
    gz_fake_connections_get(w, hosts_json);
    return 200;
}

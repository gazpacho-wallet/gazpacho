/* SPDX-License-Identifier: MIT */
/* The program's view: GET /api/v1/status's attention list (local-api.md 11.4)
 * from the core's kind 7 items (gzp_view_attention). Each code's name, the
 * lobby's role (the item's own record, else the lobby's view kind, else the
 * code), the params of host_funds_short and member_refused, the order, and the
 * items left out: an unknown code, a lobby with no role, a malformed record. */
#include <stdio.h>
#include <string.h>

#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/view.h"
#include "view.h"
#include "../../ports/api/internal.h"   /* gz_status_write: what GET /status answers (round 4 of #137) */
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static gzp_view_t V;

/* A kind 7 item: id, code, lobby, since, then role (0: none), need/have, count. */
static void item(const char *id, uint8_t code, const char *lobby, uint64_t since, uint8_t role, uint64_t need, uint64_t have,
                 uint16_t count)
{
    uint8_t b[256], v[8];
    size_t at = 0;
    char out[GZP_VIEW_ID_MAX + 1];
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)id, strlen(id));
    gz_rec_put(b, sizeof b, &at, GZ_VAT_CODE, &code, 1);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_LOBBY, (const uint8_t *)lobby, strlen(lobby));
    gz_put_u64(v, since);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_SINCE, v, 8);
    if (count) {
        gz_put_u16(v, count);
        gz_rec_put(b, sizeof b, &at, GZ_VAT_COUNT, v, 2);
    }
    if (need || have) {
        gz_put_u64(v, need);
        gz_rec_put(b, sizeof b, &at, GZ_VAT_NEED, v, 8);
        gz_put_u64(v, have);
        gz_rec_put(b, sizeof b, &at, GZ_VAT_HAVE, v, 8);
    }
    if (role) gz_rec_put(b, sizeof b, &at, GZ_VAT_ROLE, &role, 1);
    CHECK(gzp_view_apply(&V, GZ_VIEW_ATTENTION, b, at, out) == 1);
}

static void lobby_view(uint32_t kind, const char *id)
{
    uint8_t b[64];
    size_t at = 0;
    char out[GZP_VIEW_ID_MAX + 1];
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)id, strlen(id));
    CHECK(gzp_view_apply(&V, kind, b, at, out) == 1);
}

static const gz_api_attention *find(const gzp_attention_t *a, const char *id)
{
    for (int i = 0; i < a->n; i++)
        if (strcmp(a->item[i].id, id) == 0) return &a->item[i];
    return NULL;
}

/* ---- re-reviews of #137, round 4, ruling 3: the funding engine's and the watch budget's items in GET /status ---- */

static int st_facts(void *be, gz_api_status_facts *f);
static gz_api_status_facts SF;
static int st_facts(void *be, gz_api_status_facts *f)
{
    (void)be;
    *f = SF;
    return 0;
}
static int st_ws(void *be) { (void)be; return GZ_API_WALLET_UNLOCKED; }
static void st_pp(void *be, gz_api_pp_job *j) { (void)be; (void)j; }
static int st_call(void *be, const gz_api_call *c, gz_jw *w, gz_api_error *e, int *eff)
{
    (void)be; (void)c; (void)w; (void)e; (void)eff;
    return 500;
}
static const gz_api_backend ST_BE = {"t", "signet", st_ws, st_pp, NULL, st_facts, st_call, NULL, NULL, NULL, NULL};

/* An item as the node makes it (core/node/view.c gz_view_attention_item, the slot's attention()): id, version,
 * code, lobby (or none), since, role, host key, which; or `gone`. */
static void node_item(const char *id, uint64_t version, uint8_t code, const char *lobby, uint64_t since,
                      const uint8_t *hk, uint8_t which, int gone)
{
    uint8_t b[256], v[8], role = GZ_ROLE_JOINED;
    size_t at = 0;
    char out[GZP_VIEW_ID_MAX + 1];
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)id, strlen(id));
    if (gone) gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_GONE, NULL, 0);
    gz_put_u64(v, version);
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_VERSION, v, 8);
    if (!gone) {
        gz_rec_put(b, sizeof b, &at, GZ_VAT_CODE, &code, 1);
        if (lobby) gz_rec_put(b, sizeof b, &at, GZ_VAT_LOBBY, (const uint8_t *)lobby, strlen(lobby));
        gz_put_u64(v, since);
        gz_rec_put(b, sizeof b, &at, GZ_VAT_SINCE, v, 8);
        if (lobby) gz_rec_put(b, sizeof b, &at, GZ_VAT_ROLE, &role, 1);
        if (hk) gz_rec_put(b, sizeof b, &at, GZ_VAT_HOST_KEY, hk, 33);
        if (which) gz_rec_put(b, sizeof b, &at, GZ_VAT_WHICH, &which, 1);
    }
    CHECK(gzp_view_apply(&V, GZ_VIEW_ATTENTION, b, at, out) == 1);
}

/* GET /status's attention[] as the server writes it from the program's list; its items, parsed. */
static int status_attention(gz_json_doc *d, const gz_json **list)
{
    static gzp_attention_t a;
    gz_api_server *s = calloc(1, sizeof *s);
    gz_jw w;
    int r;
    if (!s) return -1;
    s->be = &ST_BE;
    s->peer_check_ok = 1;
    memset(&SF, 0, sizeof SF);
    SF.network = "signet";
    SF.test_coins = 1;
    SF.wallet = GZ_API_STW_READY;
    SF.chain_state = GZ_API_CHAIN_AGREE;
    SF.has_something_to_watch = 1;
    SF.pause_state = "off";
    gzp_view_attention(&V, &a);
    for (int i = 0; i < a.n; i++) SF.attention[i] = a.item[i];
    SF.nattention = a.n;
    gz_jw_init(&w);
    r = gz_status_write(s, &w, 0, 1);
    if (r == 0) r = gz_json_parse((const uint8_t *)w.buf, w.len, d);
    gz_jw_free(&w);
    free(s);
    *list = r == 0 ? gz_json_get(d->root, "attention") : NULL;
    return r;
}

static const gz_json *att_by_id(const gz_json *list, const char *id)
{
    for (const gz_json *x = list ? list->child : NULL; x; x = x->next) {
        const gz_json *v = gz_json_get(x, "id");
        if (v && v->type == GZ_JSON_STR && strcmp(v->s, id) == 0) return x;
    }
    return NULL;
}

static const char *jstr(const gz_json *o, const char *k)
{
    const gz_json *v = o ? gz_json_get(o, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

static int64_t jnum(const gz_json *o, const char *k)
{
    const gz_json *v = o ? gz_json_get(o, k) : NULL;
    return v && v->type == GZ_JSON_INT ? (int64_t)v->i : -1;
}

/* Re-reviews of #137, round 6, ruling 50: more items than the list holds (64 standing lobby_left_out, older) and a newer
 * funding_unwatched: the newer one is shown and the oldest of the same tier left out (list_full); the list stays by tier,
 * then oldest first. Before, the newest was cut. And watch_dropped's one item shows its count and its newest lobbies. */
static void test_attention_order(void)
{
    static gzp_attention_t a;
    static const char HX[] = "0123456789abcdef";
    char id[40], lob[40], hx[67], want[600];
    uint8_t b[512], v[8], code = GZ_ATT_WATCH_DROPPED, role = GZ_ROLE_JOINED, r[200], hk[33];
    size_t at = 0, rn = 0;
    char out[GZP_VIEW_ID_MAX + 1];
    const gz_api_attention *x;
    gzp_view_clear(&V);
    for (int i = 0; i < GZ_API_MAX_ATTENTION; i++) {
        snprintf(id, sizeof id, "att_%016x", (unsigned)(0x100 + i));
        snprintf(lob, sizeof lob, "lob_%016x", (unsigned)(0x100 + i));
        item(id, GZ_ATT_LOBBY_LEFT_OUT, lob, (uint64_t)(10 + i), GZ_ROLE_JOINED, 0, 0, 0);
    }
    node_item("att_fu_c6c6c6c6c6c6c6c6", 1, GZ_ATT_FUNDING_UNWATCHED, NULL, 5000, NULL, 0, 0);
    gzp_view_attention(&V, &a);
    CHECK(a.n == GZ_API_MAX_ATTENTION && a.skipped == 1 && strcmp(a.dropped[0], "att_0000000000000100 list_full") == 0);
    CHECK(find(&a, "att_fu_c6c6c6c6c6c6c6c6") != NULL && !find(&a, "att_0000000000000100"));
    CHECK(a.n == GZ_API_MAX_ATTENTION && strcmp(a.item[a.n - 1].id, "att_fu_c6c6c6c6c6c6c6c6") == 0 &&
          strcmp(a.item[0].id, "att_0000000000000101") == 0);                 /* oldest first */
    gzp_view_clear(&V);
    memset(hk, 0x5a, 33);
    hk[0] = 2;
    for (int i = 0; i < 33; i++) { hx[2 * i] = HX[hk[i] >> 4]; hx[2 * i + 1] = HX[hk[i] & 15]; }
    hx[66] = 0;
    r[rn++] = 20; memcpy(r + rn, "lob_00000000000000b9", 20); rn += 20; r[rn++] = 1; memcpy(r + rn, hk, 33); rn += 33;
    r[rn++] = 0; r[rn++] = 0;                                                  /* one with no lobby id kept, no host key */
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)"att_watch_dropped", 17);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_CODE, &code, 1);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_LOBBY, (const uint8_t *)"lob_00000000000000b9", 20);
    gz_put_u64(v, 77);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_SINCE, v, 8);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_ROLE, &role, 1);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_HOST_KEY, hk, 33);
    gz_put_u32(v, 42);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_DROPS, v, 4);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_RECENT, r, rn);
    CHECK(gzp_view_apply(&V, GZ_VIEW_ATTENTION, b, at, out) == 1);
    gzp_view_attention(&V, &a);
    x = find(&a, "att_watch_dropped");
    snprintf(want, sizeof want,
             "{\"lobby_id\":\"lob_00000000000000b9\",\"lobby_role\":\"joined\",\"host_key\":\"%s\",\"count\":42,"
             "\"recent\":[{\"lobby_id\":\"lob_00000000000000b9\",\"host_key\":\"%s\"},{}]}", hx, hx);
    CHECK(a.n == 1 && x && strcmp(x->code, "watch_dropped") == 0 && x->params_json && strcmp(x->params_json, want) == 0);
    gzp_view_clear(&V);
}

static void test_status_round4(void)
{
    static uint8_t hk[33];
    gz_json_doc d;
    const gz_json *list, *x;
    char hex[67];
    static const char HX[] = "0123456789abcdef";
    memset(hk, 0x02, 1);
    memset(hk + 1, 0x5a, 32);
    for (int i = 0; i < 33; i++) { hex[2 * i] = HX[hk[i] >> 4]; hex[2 * i + 1] = HX[hk[i] & 15]; }
    hex[66] = 0;
    gzp_view_clear(&V);
    lobby_view(GZ_VIEW_LOBBY, "lob_00000000000000a9");
    node_item("att_fu_e5e5e5e5e5e5e5e5", 1, GZ_ATT_FUNDING_UNWATCHED, "lob_00000000000000a9", 10, hk, 0, 0);
    node_item("att_fu_e6e6e6e6e6e6e6e6", 2, GZ_ATT_FUNDING_UNWATCHED, NULL, 11, NULL, 0, 0);   /* its lobby gone */
    node_item("att_wd_a6a6a6a6a6a6a6a6", 3, GZ_ATT_WATCH_DROPPED, "lob_00000000000000b9", 12, hk, 0, 0);
    node_item("att_00000000000000a9", 4, GZ_ATT_WATCH_BUDGET_FULL, "lob_00000000000000a9", 13, hk, GZ_WHICH_ABANDONED, 0);
    CHECK(status_attention(&d, &list) == 0 && list && list->len == 4);
    x = att_by_id(list, "att_fu_e5e5e5e5e5e5e5e5");
    CHECK(x && jstr(x, "code") && !strcmp(jstr(x, "code"), "funding_unwatched") && !strcmp(jstr(x, "tier"), "important") &&
          jstr(x, "lobby_id") && !strcmp(jstr(x, "lobby_id"), "lob_00000000000000a9") && !strcmp(jstr(x, "lobby_role"), "joined"));
    x = att_by_id(list, "att_fu_e6e6e6e6e6e6e6e6");
    CHECK(x && !strcmp(jstr(x, "code"), "funding_unwatched") && !strcmp(jstr(x, "tier"), "important"));
    CHECK(x && (!gz_json_get(x, "lobby_id") || gz_json_get(x, "lobby_id")->type == GZ_JSON_NULL));   /* no lobby named */
    x = att_by_id(list, "att_wd_a6a6a6a6a6a6a6a6");
    CHECK(x && !strcmp(jstr(x, "code"), "watch_dropped") && !strcmp(jstr(x, "tier"), "important") &&
          jstr(gz_json_get(x, "params"), "host_key") && !strcmp(jstr(gz_json_get(x, "params"), "host_key"), hex));
    x = att_by_id(list, "att_00000000000000a9");
    CHECK(x && !strcmp(jstr(x, "code"), "watch_budget_full") && !strcmp(jstr(x, "tier"), "important") &&
          jstr(gz_json_get(x, "params"), "which") && !strcmp(jstr(gz_json_get(x, "params"), "which"), "abandoned"));
    gz_json_free(&d);
    /* withdrawn: gone from the list */
    node_item("att_fu_e5e5e5e5e5e5e5e5", 5, 0, NULL, 0, NULL, 0, 1);
    CHECK(status_attention(&d, &list) == 0 && list && list->len == 3 && !att_by_id(list, "att_fu_e5e5e5e5e5e5e5e5"));
    gz_json_free(&d);
    gzp_view_clear(&V);
}

/* The two items of a Live factory's channel that carries no payment (11.4), as the node makes them (core/node/view.c
 * gz_view_attention_channel): no lobby, the factory's id, and channel_not_usable's reason; -1: without one. */
static void channel_item(const char *id, uint8_t code, int why, uint64_t since)
{
    uint8_t b[256], v[8], y = (uint8_t)why;
    size_t at = 0;
    char out[GZP_VIEW_ID_MAX + 1];
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)id, strlen(id));
    gz_rec_put(b, sizeof b, &at, GZ_VAT_CODE, &code, 1);
    gz_put_u64(v, since);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_SINCE, v, 8);
    if (why >= 0) gz_rec_put(b, sizeof b, &at, GZ_VAT_WHY, &y, 1);
    gz_rec_put(b, sizeof b, &at, GZ_VAT_FACTORY_ID, (const uint8_t *)"fac_00000000000000c1", 20);
    CHECK(gzp_view_apply(&V, GZ_VIEW_ATTENTION, b, at, out) == 1);
}

static void test_channel_items(void)
{
    /* local-api.md 11.4's words, by the core's numbers (gazpacho/view.h GZ_UNUSABLE_*) */
    static const struct { uint8_t why; const char *word; } W[] = {
        {GZ_UNUSABLE_RESTORED, "restored"}, {GZ_UNUSABLE_OTHER_SIDE, "other_side"}, {GZ_UNUSABLE_UNGUARDED, "unguarded"},
        {GZ_UNUSABLE_NO_ADDRESS, "no_address"}, {GZ_UNUSABLE_NOT_BOUND, "not_bound"}};
    static const int none[] = {-1, 0, 6};   /* no reason, and two that are none */
    static gzp_attention_t a;
    gz_json_doc d;
    const gz_json *list, *x, *p;
    char id[40];
    gzp_view_clear(&V);
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++) {
        snprintf(id, sizeof id, "att_cu_%016x", (unsigned)i);
        channel_item(id, GZ_ATT_CHANNEL_NOT_USABLE, W[i].why, 10 + i);
    }
    channel_item("att_rc_00000000000000c1", GZ_ATT_RESTORED_CHANNEL_AT_RISK, -1, 90);
    CHECK(status_attention(&d, &list) == 0 && list && list->len == 6);
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++) {
        snprintf(id, sizeof id, "att_cu_%016x", (unsigned)i);
        x = att_by_id(list, id);
        p = x ? gz_json_get(x, "params") : NULL;
        CHECK(x && jstr(x, "code") && !strcmp(jstr(x, "code"), "channel_not_usable") && jstr(x, "tier") && !strcmp(jstr(x, "tier"), "important"));
        CHECK(p && jstr(p, "why") && !strcmp(jstr(p, "why"), W[i].word));
        CHECK(p && jstr(p, "factory_id") && !strcmp(jstr(p, "factory_id"), "fac_00000000000000c1") && !gz_json_get(p, "lobby_id"));
    }
    x = att_by_id(list, "att_rc_00000000000000c1");
    p = x ? gz_json_get(x, "params") : NULL;
    CHECK(x && x == list->child);                                   /* at risk: first, though the newest */
    CHECK(x && jstr(x, "code") && !strcmp(jstr(x, "code"), "restored_channel_at_risk") && jstr(x, "tier") && !strcmp(jstr(x, "tier"), "at_risk"));
    CHECK(p && jstr(p, "factory_id") && !strcmp(jstr(p, "factory_id"), "fac_00000000000000c1") && !gz_json_get(p, "why"));
    gz_json_free(&d);
    /* without a reason it is left out, named for the log, never shown with a made-up one */
    for (size_t i = 0; i < sizeof none / sizeof none[0]; i++) {
        gzp_view_clear(&V);
        channel_item("att_cu_00000000000000c2", GZ_ATT_CHANNEL_NOT_USABLE, none[i], 1);
        gzp_view_attention(&V, &a);
        CHECK(a.n == 0 && a.skipped == 1 && !strcmp(a.dropped[0], "att_cu_00000000000000c2 no_reason"));
    }
    gzp_view_clear(&V);
}

/* forcing_announced (11.4; messages.md 15.1): the two blocks the host named and why, the factory's id, no due; an item
 * without one of them, or with a reason the message has not, is left out. */
static void test_forcing_item(void)
{
    static const char *const WHY[] = {"end_of_life", "channel_failed"};
    static gzp_attention_t a;
    gz_json_doc d;
    const gz_json *list, *x, *p;
    for (int miss = -1; miss < 7; miss++) {   /* -1: whole; 0 to 2: without that record; 3 to 5: it is a byte long or short; 6: why 2 */
        for (uint8_t why = 0; why < 2; why++) {
            uint8_t b[256], v[8], code = GZ_ATT_FORCING_ANNOUNCED, y[2] = {miss == 6 ? 2 : why, 0};
            size_t at = 0;
            char out[GZP_VIEW_ID_MAX + 1];
            gzp_view_clear(&V);
            gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)"att_fn_00000000000000c1", 23);
            gz_rec_put(b, sizeof b, &at, GZ_VAT_CODE, &code, 1);
            gz_put_u64(v, 7);
            gz_rec_put(b, sizeof b, &at, GZ_VAT_SINCE, v, 8);
            if (miss != 0) gz_rec_put(b, sizeof b, &at, GZ_VAT_WHY, y, miss == 3 ? 2 : 1);
            gz_rec_put(b, sizeof b, &at, GZ_VAT_FACTORY_ID, (const uint8_t *)"fac_00000000000000c1", 20);
            gz_put_u32(v, 330000);
            if (miss != 1) gz_rec_put(b, sizeof b, &at, GZ_VAT_FORCE_FROM, v, miss == 4 ? 3 : 4);
            gz_put_u32(v, 330144);
            if (miss != 2) gz_rec_put(b, sizeof b, &at, GZ_VAT_FORCE_BY, v, miss == 5 ? 3 : 4);
            CHECK(gzp_view_apply(&V, GZ_VIEW_ATTENTION, b, at, out) == 1);
            if (miss >= 0) {
                gzp_view_attention(&V, &a);
                CHECK(a.n == 0 && a.skipped == 1 && !strcmp(a.dropped[0], "att_fn_00000000000000c1 no_heights"));
                continue;
            }
            CHECK(status_attention(&d, &list) == 0 && list && list->len == 1);
            x = att_by_id(list, "att_fn_00000000000000c1");
            p = x ? gz_json_get(x, "params") : NULL;
            CHECK(x && jstr(x, "code") && !strcmp(jstr(x, "code"), "forcing_announced") && jstr(x, "tier") && !strcmp(jstr(x, "tier"), "important"));
            CHECK(x && (!gz_json_get(x, "due") || gz_json_get(x, "due")->type == GZ_JSON_NULL));
            CHECK(p && jstr(p, "why") && !strcmp(jstr(p, "why"), WHY[why]) && jstr(p, "factory_id") && !strcmp(jstr(p, "factory_id"), "fac_00000000000000c1"));
            CHECK(p && jnum(p, "host_says_from_height") == 330000 && jnum(p, "host_says_by_height") == 330144);
            gz_json_free(&d);
        }
    }
    gzp_view_clear(&V);
}

#include "api_lobby.h"

/* you.outcome (local-api.md 14.1), the whole object for each code (reviews of #139, A M5). */
static void outcome_is(uint8_t code, uint16_t reason, const char *want)
{
    gz_jw w;
    uint8_t o[3] = {code, (uint8_t)(reason >> 8), (uint8_t)reason};
    gz_jw_init(&w);
    gzp_api_outcome_json(&w, o);
    CHECK(!w.err && w.len == strlen(want) && memcmp(w.buf, want, w.len) == 0);
    if (w.err || w.len != strlen(want) || memcmp(w.buf, want, w.len) != 0)
        fprintf(stderr, "outcome %u/%u: %.*s, not %s\n", code, reason, (int)w.len, w.buf, want);
    gz_jw_free(&w);
}

static void test_outcome_json(void)
{
    outcome_is(1, 0, "{\"code\":\"refused_at_check\"}");
    outcome_is(3, 0, "{\"code\":\"refused_by_host\"}");
    outcome_is(5, 1, "{\"code\":\"left\",\"reason\":\"conditions_tightened\"}");
    outcome_is(5, 2, "{\"code\":\"left\",\"reason\":\"user\"}");
    outcome_is(5, 3, "{\"code\":\"left\",\"reason\":\"host_fault_seen\"}");
    outcome_is(5, 9, "{\"code\":\"left\"}");
    outcome_is(6, 1, "{\"code\":\"cancelled\",\"reason\":\"deadline_below_minimum\"}");
    outcome_is(6, 2, "{\"code\":\"cancelled\",\"reason\":\"host_choice\"}");
    outcome_is(6, 3, "{\"code\":\"cancelled\",\"reason\":\"signing_budget_spent\"}");
    outcome_is(6, 4, "{\"code\":\"cancelled\"}");
    outcome_is(6, 5, "{\"code\":\"cancelled\",\"reason\":\"host_could_not_fund\"}");
    outcome_is(8, 0, "{\"code\":\"not_chosen\"}");
    outcome_is(10, 0, "{\"code\":\"abandoned\",\"still_watched\":true}");
    outcome_is(11, 0, "{\"code\":\"dead\"}");
    outcome_is(12, 0, "{\"code\":\"started\"}");
    outcome_is(99, 0, "{\"code\":\"ended\"}");
}

int main(void)
{
    static gzp_attention_t a;
    const gz_api_attention *x;
    test_outcome_json();
    /* the item's own role wins over the lobby's view kind */
    lobby_view(GZ_VIEW_LOBBY, "lob_00000000000000a1");
    item("att_00000000000000a1", GZ_ATT_HOST_FUNDS_SHORT, "lob_00000000000000a1", 30, GZ_ROLE_HOSTED, 900, 400, 0);
    /* no role record: the lobby's view kind says it */
    lobby_view(GZ_VIEW_HOST_LOBBY, "lob_00000000000000b2");
    item("att_00000000000000b2", GZ_ATT_MEMBER_REFUSED, "lob_00000000000000b2", 10, 0, 0, 0, 2);
    /* a left-out lobby has no view: its role comes from the item */
    item("att_00000000000000c3", GZ_ATT_LOBBY_LEFT_OUT, "lob_00000000000000c3", 20, GZ_ROLE_JOINED, 0, 0, 0);
    /* no role anywhere, and a code that says none: left out */
    item("att_00000000000000d4", GZ_ATT_LOBBY_LEFT_OUT, "lob_00000000000000d4", 5, 0, 0, 0, 0);
    /* an unknown code: left out */
    item("att_00000000000000e5", 99, "lob_00000000000000e5", 5, GZ_ROLE_JOINED, 0, 0, 0);
    /* a member's locked seat with no role record and no view: the code says joined */
    item("att_00000000000000f6", GZ_ATT_UNLOCK_TO_TAKE_PART, "lob_00000000000000f6", 10, 0, 0, 0, 0);
    /* member_refused always has its count (review A of #107, L4): without it, left out */
    item("att_00000000000000a8", GZ_ATT_MEMBER_REFUSED, "lob_00000000000000a8", 40, GZ_ROLE_HOSTED, 0, 0, 0);
    gzp_view_attention(&V, &a);
    CHECK(a.n == 4 && a.skipped == 3);
    /* each item left out is named, with why, for the program's log (L3) */
    CHECK(strcmp(a.dropped[0], "att_00000000000000d4 no_role") == 0);
    CHECK(strcmp(a.dropped[1], "att_00000000000000e5 unknown_code") == 0);
    CHECK(strcmp(a.dropped[2], "att_00000000000000a8 no_count") == 0);
    /* oldest first, then by id */
    CHECK(a.n == 4 && strcmp(a.item[0].id, "att_00000000000000b2") == 0 && strcmp(a.item[1].id, "att_00000000000000f6") == 0 &&
          strcmp(a.item[2].id, "att_00000000000000c3") == 0 && strcmp(a.item[3].id, "att_00000000000000a1") == 0);
    x = find(&a, "att_00000000000000a1");
    CHECK(x && strcmp(x->code, "host_funds_short") == 0 && strcmp(x->lobby_id, "lob_00000000000000a1") == 0 &&
          strcmp(x->lobby_role, "hosted") == 0 &&
          strcmp(x->params_json, "{\"lobby_id\":\"lob_00000000000000a1\",\"lobby_role\":\"hosted\",\"need_sat\":900,\"have_sat\":400}") == 0);
    x = find(&a, "att_00000000000000b2");
    CHECK(x && strcmp(x->code, "member_refused") == 0 && strcmp(x->lobby_role, "hosted") == 0 &&
          strcmp(x->params_json, "{\"lobby_id\":\"lob_00000000000000b2\",\"lobby_role\":\"hosted\",\"count\":2}") == 0);
    x = find(&a, "att_00000000000000c3");
    CHECK(x && strcmp(x->code, "lobby_left_out") == 0 && strcmp(x->lobby_role, "joined") == 0 &&
          strcmp(x->params_json, "{\"lobby_id\":\"lob_00000000000000c3\",\"lobby_role\":\"joined\"}") == 0);
    x = find(&a, "att_00000000000000f6");
    CHECK(x && strcmp(x->code, "unlock_to_take_part") == 0 && strcmp(x->lobby_role, "joined") == 0);
    CHECK(!find(&a, "att_00000000000000d4") && !find(&a, "att_00000000000000e5"));
    /* host_funds_short without its amounts is left out, never shown with made-up numbers */
    gzp_view_clear(&V);
    item("att_00000000000000a7", GZ_ATT_HOST_FUNDS_SHORT, "lob_00000000000000a7", 1, GZ_ROLE_HOSTED, 0, 0, 0);
    gzp_view_attention(&V, &a);
    CHECK(a.n == 0 && a.skipped == 1 && strcmp(a.dropped[0], "att_00000000000000a7 no_amounts") == 0);
    gzp_view_clear(&V);
    test_attention_order();
    test_status_round4();
    test_channel_items();
    test_forcing_item();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    else printf("program_view: ok\n");
    return failures != 0;
}

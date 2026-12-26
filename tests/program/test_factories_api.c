/* SPDX-License-Identifier: MIT */
/* The factories where they reach the API, in the real program code (program/api.c) with no node and no chain
 * (both reviews of #426: no test without a browser read `factories_watched` or sent `?show=` through the
 * program, so the call that feeds the status, and the query's way to the list, could be deleted with every
 * gate green). The journal's records go in as the executor gives them (gzp_api_journal_record); out come the
 * status call's watching facts and GET /api/v1/factories with each query the router lets through. The router
 * itself is tests/api/test_server.c; the list's own rules are test_factories.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/api_json.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/funding.h"
#include "api.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static gzp_api_t A;

typedef struct { uint8_t b[512]; size_t n; uint32_t type; } rec_t;

static void put(rec_t *r, uint64_t t, const void *v, size_t n)
{
    CHECK(gz_rec_put(r->b, sizeof r->b, &r->n, t, (const uint8_t *)v, n) == GZ_OK);
}

static void scope_of(uint8_t i, uint8_t sc[32], uint8_t tx[32])
{
    memset(sc, 0x5a, 32);
    memset(tx, 0xc3, 32);
    sc[0] = tx[0] = i;
}

/* As the executor hands a record on: at a start (live 0) or from a batch just made durable (live 1). */
static void give(const rec_t *r, int live)
{
    gz_record_t g = {r->type, {r->b, r->n}};
    gzp_api_journal_record(&A, &g, live);
}

static void status(uint8_t i, uint8_t state, int first, int live)
{
    rec_t r = {0};
    uint8_t sc[32], tx[32], u32[4], u64[8];
    scope_of(i, sc, tx);
    r.type = GZ_FUND_REC_STATUS;
    put(&r, 2, sc, 32);
    put(&r, 4, tx, 32);
    put(&r, 6, &state, 1);
    if (first) {
        gz_put_u64(u64, 100000);
        put(&r, 16, u64, 8);
        gz_put_u32(u32, 500);
        put(&r, 20, u32, 4);
        gz_put_u32(u32, 1076);
        put(&r, 22, u32, 4);
    }
    give(&r, live);
}

static void ended(uint8_t i, uint8_t how, int live)
{
    rec_t r = {0};
    uint8_t sc[32], tx[32];
    scope_of(i, sc, tx);
    r.type = GZ_XE_REC_ENDED;
    put(&r, 0, sc, 32);
    put(&r, 2, &how, 1);
    give(&r, live);
}

static gz_json_doc DOC;

/* GET /api/v1/factories with one query (name NULL: none): the status, and the parsed answer in DOC. */
static int list(const char *name, const char *value, gz_api_error *err)
{
    gz_api_call c;
    gz_jw w;
    int st;
    memset(&c, 0, sizeof c);
    memset(err, 0, sizeof *err);
    c.id = GZ_API_C_FACTORIES;
    if (name) {
        c.query_name[0] = name;
        c.query_value[0] = value;
        c.nquery = 1;
    }
    gz_jw_init(&w);
    st = gzp_api_factories_call(&A, &c, &w, err);
    gz_json_free(&DOC);
    memset(&DOC, 0, sizeof DOC);
    if (st == 200) CHECK(!w.err && gz_json_parse((const uint8_t *)w.buf, w.len, &DOC) == 0);
    gz_jw_free(&w);
    return st;
}

static long rows(void)
{
    const gz_json *a = DOC.root ? gz_json_get(DOC.root, "items") : NULL;
    return a && a->type == GZ_JSON_ARR ? (long)a->len : -1;
}

static const char *row_state(void)
{
    const gz_json *a = DOC.root ? gz_json_get(DOC.root, "items") : NULL, *s;
    if (!a || a->type != GZ_JSON_ARR || !a->child) return "";
    s = gz_json_get(a->child, "state");
    return s && s->type == GZ_JSON_STR ? s->s : "";
}

static gz_api_status_facts facts(int wallet)
{
    gz_api_status_facts f;
    memset(&f, 0, sizeof f);
    gzp_api_watching_facts(&A, wallet, &f);
    return f;
}

int main(void)
{
    gz_api_error err;
    gz_api_status_facts f;
    memset(&A, 0, sizeof A);
    gzp_api_journal_reset(&A);
    /* nothing yet: both listings answer, empty; nothing is watched */
    CHECK(list(NULL, NULL, &err) == 200 && rows() == 0);
    CHECK(list("show", "watched", &err) == 200 && rows() == 0);
    CHECK(list("show", "all", &err) == 200 && rows() == 0);
    f = facts(GZ_API_WALLET_UNLOCKED);
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch && !f.factories_incomplete);
    /* a start's walk: a past factory, a live one, and one that went live and ended */
    status(1, GZ_FUND_ST_ACKED, 1, 0);
    status(1, GZ_FUND_ST_ABANDONED, 0, 0);
    status(1, GZ_FUND_ST_DROPPED, 0, 0);
    status(2, GZ_FUND_ST_ACKED, 1, 0);
    status(2, GZ_FUND_ST_LIVE, 0, 0);
    status(3, GZ_FUND_ST_ACKED, 1, 0);
    status(3, GZ_FUND_ST_LIVE, 0, 0);
    ended(3, GZ_XE_END_ALL_SIGNED_CLOSE, 0);
    /* the status call's facts: counted from the same records, an unlocked wallet's only */
    f = facts(GZ_API_WALLET_UNLOCKED);
    CHECK(f.factories_watched == 1 && f.has_something_to_watch == 1 && !f.factories_incomplete);
    f = facts(GZ_API_WALLET_LOCKED);
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch);      /* judged from the bundle, not from here */
    f = facts(GZ_API_WALLET_FILES_BEHIND);
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch);
    /* the listings: `show` reaches the list */
    CHECK(list(NULL, NULL, &err) == 200 && rows() == 3);
    CHECK(list("show", "all", &err) == 200 && rows() == 3);
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    CHECK(list("limit", "1", &err) == 200 && rows() == 1 && !strcmp(row_state(), "ended"));   /* newest first */
    CHECK(DOC.root && gz_json_get(DOC.root, "incomplete") == NULL);
    /* what the program refuses, each with its pointer */
    CHECK(list("show", "fits", &err) == 400 && err.code && !strcmp(err.code, "bad_value") && err.field && !strcmp(err.field, "?show"));
    CHECK(list("show", "", &err) == 400 && err.field && !strcmp(err.field, "?show"));
    CHECK(list("limit", "0", &err) == 400 && err.code && !strcmp(err.code, "bad_value") && err.field && !strcmp(err.field, "?limit"));
    CHECK(list("limit", "201", &err) == 400 && err.field && !strcmp(err.field, "?limit"));
    CHECK(list("cursor", "fac_nothere", &err) == 400 && err.code && !strcmp(err.code, "cursor_expired") && err.field &&
          !strcmp(err.field, "?cursor"));
    /* a batch made durable while running: the live one's watch ends, and the status follows at once */
    ended(2, GZ_XE_END_LEFT_ALONE, 1);
    f = facts(GZ_API_WALLET_UNLOCKED);
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch);
    CHECK(list("show", "watched", &err) == 200 && rows() == 0);
    CHECK(list("show", "all", &err) == 200 && rows() == 3);
    /* a factory's record that does not read: the status says the list may be short, and never "nothing" */
    {
        rec_t r = {0};
        uint8_t sc[32], tx[32];
        scope_of(9, sc, tx);
        r.type = GZ_FUND_REC_STATUS;
        put(&r, 2, sc, 32);
        give(&r, 1);
        f = facts(GZ_API_WALLET_UNLOCKED);
        CHECK(f.factories_watched == 0 && f.factories_incomplete == 1 && f.has_something_to_watch == 1);
        CHECK(list(NULL, NULL, &err) == 200 && DOC.root && gz_json_get(DOC.root, "incomplete") != NULL);
    }
    /* the next start's walk begins empty */
    gzp_api_journal_reset(&A);
    f = facts(GZ_API_WALLET_UNLOCKED);
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch && !f.factories_incomplete);
    CHECK(list(NULL, NULL, &err) == 200 && rows() == 0);
    gz_json_free(&DOC);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

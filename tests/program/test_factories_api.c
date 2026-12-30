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
#include "gazpacho/node_read.h"
#include "api.h"
#include "../exit/xe_ended_foreign.h"   /* the exit engine's own exit_ended for a foreign spender of the channel output */

/* ports/api/status.c: 11.2's `watching.state` from the facts, as GET /api/v1/status answers it */
const char *gz_watching_state(const gz_api_status_facts *f, int locked);
const char *gz_headline(const gz_api_status_facts *f, const char **tier);

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* THE NODE'S WORD. The program asks the node which factories it holds a watch duty for (gz_node_duties) before
 * anything reads the list. There is no node in this test: the linker hands these three calls of the program to
 * the functions below (--wrap), so the program's own code runs as built, and the test says what the node
 * answers. What the node really answers for a breach is tests/node/test_node_lobby.c (test_breach_kept). */
static gz_node_duty_t DUTY[GZ_NODE_DUTIES_MAX];
static uint32_t N_DUTY;
static int DUTY_UNKNOWN;
static unsigned DUTY_ASKED;
static char NODE_MEM[8];
static struct gz_node *NODE = (struct gz_node *)(void *)NODE_MEM;   /* never looked into */

uint32_t __wrap_gz_node_duties(const gz_node_t *node, gz_node_duty_t *out, uint32_t cap, int *unknown);
uint32_t __wrap_gz_node_duties(const gz_node_t *node, gz_node_duty_t *out, uint32_t cap, int *unknown)
{
    uint32_t n = N_DUTY < cap ? N_DUTY : cap;
    DUTY_ASKED++;
    if (node != NODE) failures++;
    memcpy(out, DUTY, n * sizeof DUTY[0]);
    *unknown = DUTY_UNKNOWN;
    return n;
}

int __wrap_gz_node_funding_read(const gz_node_t *node, const uint8_t scope[32], const uint8_t txid[32], gz_node_funding_t *out);
int __wrap_gz_node_funding_read(const gz_node_t *node, const uint8_t scope[32], const uint8_t txid[32], gz_node_funding_t *out)
{
    (void)node; (void)scope; (void)txid;
    memset(out, 0, sizeof *out);
    return 0;
}

const char *__wrap_gz_node_lobby_id(gz_node_t *node, const uint8_t scope[32]);
const char *__wrap_gz_node_lobby_id(gz_node_t *node, const uint8_t scope[32])
{
    (void)node; (void)scope;
    return NULL;
}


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

static void status_of(const uint8_t sc[32], const uint8_t tx[32], uint8_t state, int first, int live);

static void status(uint8_t i, uint8_t state, int first, int live)
{
    uint8_t sc[32], tx[32];
    scope_of(i, sc, tx);
    status_of(sc, tx, state, first, live);
}

static void status_of(const uint8_t sc[32], const uint8_t tx[32], uint8_t state, int first, int live)
{
    rec_t r = {0};
    uint8_t u32[4], u64[8];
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

/* 11.2's `watching.state` of the unlocked wallet, from the program's facts (one chain source, as a test has). */
static const char *word(void)
{
    gz_api_status_facts f = facts(GZ_API_WALLET_UNLOCKED);
    f.chain_state = GZ_API_CHAIN_ONE_SOURCE;
    return gz_watching_state(&f, 0);
}

/* The money direction through the program's own code (the re-checks of #426, High): GET /factories and the
 * status never say a factory needs no watching while the node holds a watch duty for it. */
static void duty_cases(void)
{
    static const uint8_t TX[32] = {0x44, 0x01};
    gz_api_error err;
    gz_api_status_facts f;
    rec_t e = {0};
    unsigned asked;
    gzp_api_journal_reset(&A);
    A.node = &NODE;
    A.node_running = 1;
    N_DUTY = 0;
    DUTY_UNKNOWN = 0;
    /* a live factory, the wallet's only one */
    status_of(XE_ENDED_FOREIGN_SCOPE, TX, GZ_FUND_ST_ACKED, 1, 1);
    status_of(XE_ENDED_FOREIGN_SCOPE, TX, GZ_FUND_ST_LIVE, 0, 1);
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 1 && !strcmp(word(), "nobody_chain_in_doubt"));
    /* (1) a revoked commitment took the channel output and is 3 deep: the exit engine's own record of that
     * (ended_how 15), while the channel's penalties still go out (the node names the factory). Watched; the
     * row says `live`; never "nothing_to_watch". */
    memcpy(DUTY[0].scope, XE_ENDED_FOREIGN_SCOPE, 32);
    DUTY[0].why = GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_PENALTY;
    N_DUTY = 1;
    e.type = GZ_XE_REC_ENDED;
    memcpy(e.b, XE_ENDED_FOREIGN, sizeof XE_ENDED_FOREIGN);
    e.n = sizeof XE_ENDED_FOREIGN;
    give(&e, 1);
    asked = DUTY_ASKED;
    f = facts(GZ_API_WALLET_UNLOCKED);
    /* Kills fact256-api-status-duty-unasked */
    CHECK(DUTY_ASKED == asked + 1);
    CHECK(f.factories_watched == 1 && f.has_something_to_watch == 1 && strcmp(word(), "nothing_to_watch") != 0);
    asked = DUTY_ASKED;
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    /* Kills fact256-api-list-duty-unasked */
    CHECK(DUTY_ASKED > asked);
    /* ... and with the record alone, the node saying nothing: still watched (the record ends no watch) */
    N_DUTY = 0;
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 1 && strcmp(word(), "nothing_to_watch") != 0);
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    /* (1b) the watch ends by the duty's own function (gz_xd_duty, which the node asks for each channel): the
     * node says it holds a duty on the channel (the spend is not buried): watched ... */
    N_DUTY = 1;
    DUTY[0].why = GZ_NODE_DUTY_CHANNEL;
    DUTY[0].ended = 0;
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 1 && strcmp(word(), "nothing_to_watch") != 0);
    /* ... a breach in the channel's table beside an "ended" (no node says both): the duty wins ... */
    DUTY[0].why = GZ_NODE_DUTY_BREACH;
    DUTY[0].ended = 1;
    /* Kills fact256-api-ended-over-duty */
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 1 && strcmp(word(), "nothing_to_watch") != 0);
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    /* ... and the duty ended for every channel of the factory, nothing else named: ended, in the status (the
     * first call after it) and in both listings, with the engine's own ended_how */
    DUTY[0].why = 0;
    DUTY[0].ended = 1;
    f = facts(GZ_API_WALLET_UNLOCKED);
    /* Kills fact256-api-ended-unhanded */
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch && !strcmp(word(), "nothing_to_watch"));
    CHECK(list("show", "watched", &err) == 200 && rows() == 0);
    CHECK(list("show", "all", &err) == 200 && rows() == 1 && !strcmp(row_state(), "ended"));
    /* an entry that names neither a duty nor an end says nothing: watched again. Kills fact256-api-ended-any */
    DUTY[0].ended = 0;
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 1 && strcmp(word(), "nothing_to_watch") != 0);
    /* the word no longer given (a reorganisation, a start): watched again, at the list call itself */
    DUTY[0].ended = 1;
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 0);
    N_DUTY = 0;
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    CHECK(strcmp(word(), "nothing_to_watch") != 0);
    DUTY[0].ended = 0;
    /* (2) whatever exit_ended says: the engines' record that everything was paid at the end date (10 ends a
     * watch by itself), and a breach in the node's table for a channel of the factory: watched */
    N_DUTY = 1;
    DUTY[0].why = GZ_NODE_DUTY_BREACH;
    e.b[XE_ENDED_FOREIGN_HOW_AT] = GZ_XE_END_PAID_AT_END_DATE;
    give(&e, 1);
    f = facts(GZ_API_WALLET_UNLOCKED);
    /* Kills fact256-api-duty-node-off */
    CHECK(f.factories_watched == 1 && f.has_something_to_watch == 1 && strcmp(word(), "nothing_to_watch") != 0);
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    /* (3) the member's own commitment on chain, its claims pending (the node's hold): watched */
    DUTY[0].why = GZ_NODE_DUTY_CLAIM;
    CHECK(facts(GZ_API_WALLET_UNLOCKED).factories_watched == 1 && strcmp(word(), "nothing_to_watch") != 0);
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    /* (4) everything final by the duty's own rule: the node names the factory no more. Ended, in the status
     * (the first call after it) and in both listings. */
    N_DUTY = 0;
    f = facts(GZ_API_WALLET_UNLOCKED);
    CHECK(f.factories_watched == 0 && !f.has_something_to_watch && !strcmp(word(), "nothing_to_watch"));
    CHECK(list("show", "watched", &err) == 200 && rows() == 0);
    CHECK(list("show", "all", &err) == 200 && rows() == 1 && !strcmp(row_state(), "ended"));
    /* ... and named again (a reorganisation brings the revoked commitment back): watched again, at the list
     * call itself */
    N_DUTY = 1;
    CHECK(list("show", "watched", &err) == 200 && rows() == 1 && !strcmp(row_state(), "live"));
    CHECK(strcmp(word(), "nothing_to_watch") != 0);
    /* (5) a node that cannot name every duty: never "nothing_to_watch" */
    N_DUTY = 0;
    DUTY_UNKNOWN = 1;
    f = facts(GZ_API_WALLET_UNLOCKED);
    /* Kills fact256-api-duty-unknown-unsaid */
    CHECK(f.factories_watched == 0 && f.has_something_to_watch == 1 && strcmp(word(), "nothing_to_watch") != 0);
    DUTY_UNKNOWN = 0;
    CHECK(!strcmp(word(), "nothing_to_watch"));
    /* a locked wallet is judged from the bundle: the node is not asked */
    asked = DUTY_ASKED;
    f = facts(GZ_API_WALLET_LOCKED);
    CHECK(DUTY_ASKED == asked && f.factories_watched == 0);
    /* no node running: none is asked, and what it last said stands */
    N_DUTY = 1;
    CHECK(strcmp(word(), "nothing_to_watch") != 0);
    A.node_running = 0;
    N_DUTY = 0;
    asked = DUTY_ASKED;
    CHECK(strcmp(word(), "nothing_to_watch") != 0 && DUTY_ASKED == asked);
    A.node = NULL;
    gzp_api_journal_reset(&A);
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
    CHECK(f.locked_flags == 0);
    {   /* a factory with no place in the bundle: the locked status asks for an unlock, though the watcher runs */
        const char *tier = NULL;
        A.lw_left_out = 1;
        f = facts(GZ_API_WALLET_LOCKED);
        f.watcher_runs = f.has_something_to_watch = 1;
        /* mutant slk-left-unsaid */
        CHECK(strcmp(gz_headline(&f, &tier), "unlock_before") == 0 && tier && strcmp(tier, "important") == 0);
        CHECK(facts(GZ_API_WALLET_UNLOCKED).locked_flags == 0);
        A.lw_left_out = 0;
    }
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
    ended(2, GZ_XE_END_PAID_AT_END_DATE, 1);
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
    duty_cases();
    gz_json_free(&DOC);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

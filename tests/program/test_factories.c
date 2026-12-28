/* SPDX-License-Identifier: MIT */
/* The factories as the program serves them (program/factories.h; local-api.md
 * 16.1, 16.2, 9): every factory comes from the journal's own records, the same
 * after a rebuild from them (a restart), newest first and paged; a member's and
 * a host's; states and funding as the records say; ids that never encode the
 * fingerprint; nothing secret in any answer. The tree's shape needs readable
 * terms and is checked end to end by program_slice1_life (and its arithmetic
 * by tree_member_place). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gazpacho/api_json.h"
#include "gazpacho/exit_drain.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/funding.h"
#include "gazpacho/lobby.h"
#include "gazpacho/view.h"
#include "factories.h"
#include "../exit/xe_ended_foreign.h"   /* the exit engine's own exit_ended for a foreign spender of the channel output */
#include <signal.h>
#include <unistd.h>

/* ports/api/status.c: 11.2's `watching.state` from the facts, as GET /api/v1/status answers it */
const char *gz_watching_state(const gz_api_status_facts *f, int locked);

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

typedef struct { uint8_t b[2048]; size_t n; uint32_t type; } rec_t;

static void put(rec_t *r, uint64_t t, const void *v, size_t n)
{
    CHECK(gz_rec_put(r->b, sizeof r->b, &r->n, t, (const uint8_t *)v, n) == GZ_OK);
}
static void put32(rec_t *r, uint64_t t, uint32_t v) { uint8_t x[4]; gz_put_u32(x, v); put(r, t, x, 4); }
static void put64(rec_t *r, uint64_t t, uint64_t v) { uint8_t x[8]; gz_put_u64(x, v); put(r, t, x, 8); }
static void put8(rec_t *r, uint64_t t, uint8_t v) { put(r, t, &v, 1); }

static int note(gzp_facs_t *l, const rec_t *r)
{
    gz_record_t g = {r->type, {r->b, r->n}};
    return gzp_facs_note(l, &g);
}

static uint8_t SC_M[32], SC_H[32], TX_M[32], TX_H[32];

/* the saved lobby ids (7.3), as the node's API engine keeps them */
static const char *lobby_id(void *ctx, const uint8_t scope[32])
{
    (void)ctx;
    if (!memcmp(scope, SC_M, 32)) return "lob_m7k2";
    if (!memcmp(scope, SC_H, 32)) return "lob_h9q1";
    return NULL;
}

/* The records a member's factory leaves, in journal order: its terms, the first funding status (acked), the
 * close basis and the live status. A host's: its lobby, the plan, the close basis at the check before funding,
 * funding_signed, broadcast. */
static rec_t M_TERMS, M_ACK, M_BASIS, M_LIVE, H_OPEN, H_PLAN, H_BASIS, H_SIGNED, H_BCAST, OTHER, BAD;

static void make(void)
{
    uint8_t parts[4 * 130];
    for (int i = 0; i < 32; i++) {
        SC_M[i] = (uint8_t)(0x11 + i);
        SC_H[i] = (uint8_t)(0x91 + i);
        TX_M[i] = (uint8_t)i;          /* internal order: shown reversed */
        TX_H[i] = (uint8_t)(0xa0 + i);
    }
    memset(parts, 0xab, sizeof parts);   /* the participants' keys: never shown */
    M_TERMS.type = GZ_REC_TERMS_RECEIVED;
    put(&M_TERMS, 2, SC_M, 32);
    put(&M_TERMS, 4, "outer-bytes", 11);
    put(&M_TERMS, 8, "current-bytes", 13);
    M_ACK.type = GZ_FUND_REC_STATUS;
    put(&M_ACK, 2, SC_M, 32);
    put(&M_ACK, 4, TX_M, 32);
    put8(&M_ACK, 6, GZ_FUND_ST_ACKED);
    put32(&M_ACK, 8, 500);
    put32(&M_ACK, 10, 530);
    put(&M_ACK, 12, "tx", 2);
    put32(&M_ACK, 14, 1);
    put64(&M_ACK, 16, 123456);
    put32(&M_ACK, 20, 500);
    put32(&M_ACK, 22, 1076);
    put8(&M_ACK, 24, 2);
    put32(&M_ACK, 30, 30);
    M_BASIS.type = GZP_FAC_REC_CLOSE_BASIS;
    put(&M_BASIS, 0, SC_M, 32);
    put8(&M_BASIS, 2, 0);
    {
        uint8_t op[36];
        memcpy(op, TX_M, 32);
        gz_put_u32(op + 32, 1);
        put(&M_BASIS, 4, op, 36);
    }
    put64(&M_BASIS, 6, 123456);
    put(&M_BASIS, 8, parts, 34);
    put(&M_BASIS, 10, parts, sizeof parts);
    put32(&M_BASIS, 12, 2);
    put32(&M_BASIS, 14, 1076);
    M_LIVE.type = GZ_FUND_REC_STATUS;
    put(&M_LIVE, 2, SC_M, 32);
    put(&M_LIVE, 4, TX_M, 32);
    put8(&M_LIVE, 6, GZ_FUND_ST_LIVE);
    put32(&M_LIVE, 8, 504);
    put32(&M_LIVE, 10, 530);

    H_OPEN.type = GZ_REC_LOBBY_OPENED;
    put(&H_OPEN, 2, SC_H, 32);
    put(&H_OPEN, 4, "outer-bytes", 11);
    put(&H_OPEN, 8, "current-bytes", 13);
    H_PLAN.type = GZ_FUND_REC_PLAN;
    put(&H_PLAN, 2, SC_H, 32);
    put32(&H_PLAN, 16, 0);
    H_BASIS.type = GZP_FAC_REC_CLOSE_BASIS;
    put(&H_BASIS, 0, SC_H, 32);
    put8(&H_BASIS, 2, 1);
    {
        uint8_t op[36];
        memcpy(op, TX_H, 32);
        gz_put_u32(op + 32, 0);
        put(&H_BASIS, 4, op, 36);
    }
    put64(&H_BASIS, 6, 654321);
    put(&H_BASIS, 10, parts, sizeof parts);
    put32(&H_BASIS, 12, 0);
    put32(&H_BASIS, 14, 2000);
    H_SIGNED.type = GZ_FUND_REC_SIGNED;
    put(&H_SIGNED, 2, SC_H, 32);
    put(&H_SIGNED, 4, TX_H, 32);
    put(&H_SIGNED, 6, "signed-tx", 9);
    H_BCAST.type = GZ_FUND_REC_STATUS;
    put(&H_BCAST, 2, SC_H, 32);
    put(&H_BCAST, 4, TX_H, 32);
    put8(&H_BCAST, 6, GZ_FUND_ST_BROADCAST);
    put32(&H_BCAST, 8, 600);
    put32(&H_BCAST, 10, 650);

    OTHER.type = GZ_RECORD_ACTIVITY;
    put64(&OTHER, 2, 1);
    BAD.type = GZ_FUND_REC_STATUS;
    put(&BAD, 2, SC_M, 31);            /* a scope of 31 bytes: does not read */
}

static gz_json_doc DOC;

static const gz_json *at(const gz_json *a, size_t i)
{
    const gz_json *c = a ? a->child : NULL;
    while (c && i--) c = c->next;
    return c;
}

static const gz_json *parse(gz_jw *w)
{
    gz_json_free(&DOC);
    memset(&DOC, 0, sizeof DOC);
    CHECK(!w->err);
    if (gz_json_parse((const uint8_t *)w->buf, w->len, &DOC) != 0) {
        CHECK(0);
        return NULL;
    }
    return DOC.root;
}

static const char *str(const gz_json *o, const char *k)
{
    const gz_json *v = o ? gz_json_get(o, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}
static int64_t num(const gz_json *o, const char *k)
{
    const gz_json *v = o ? gz_json_get(o, k) : NULL;
    return v && v->type == GZ_JSON_INT ? v->i : -1;
}
/* how many items an array field holds, -1 when it is no array */
static long len_of(const gz_json *o, const char *k)
{
    const gz_json *a = gz_json_get(o, k);
    return a && a->type == GZ_JSON_ARR ? (long)a->len : -1;
}

static int is_null(const gz_json *o, const char *k)
{
    const gz_json *v = o ? gz_json_get(o, k) : NULL;
    return v && v->type == GZ_JSON_NULL;
}

static gzp_fac_ctx_t ctx(void)
{
    gzp_fac_ctx_t x;
    memset(&x, 0, sizeof x);
    x.lobby_id = lobby_id;
    x.tip = 510;
    x.now_s = 1794434400;
    return x;
}

/* The whole journal, as the executor's walk gives it at a start. */
static void walk(gzp_facs_t *l)
{
    const rec_t *all[] = {&M_TERMS, &M_ACK, &OTHER, &M_BASIS, &M_LIVE, &H_OPEN, &H_PLAN, &H_BASIS, &H_SIGNED, &H_BCAST};
    gzp_facs_clear(l);
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) note(l, all[i]);
}

static void test_member(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_jw w;
    const gz_json *o, *fu, *d;
    char txm[65];
    for (int k = 0; k < 32; k++) snprintf(txm + 2 * k, 3, "%02x", TX_M[31 - k]);
    gz_jw_init(&w);
    gzp_facs_clear(&l);
    /* terms alone: a lobby, not a factory */
    /* Kills fact256-count-places */
    CHECK(note(&l, &M_TERMS) == -1 && gzp_facs_count(&l) == 0);
    CHECK(!gzp_facs_one(&l, &x, &w, "fac_m7k2"));
    /* acked: signed, awaiting the funding, with its deadline */
    CHECK(note(&l, &M_ACK) >= 0 && gzp_facs_count(&l) == 1);
    gz_jw_reset(&w);
    CHECK(gzp_facs_one(&l, &x, &w, "fac_m7k2"));
    o = parse(&w);
    CHECK(str(o, "id") && !strcmp(str(o, "id"), "fac_m7k2"));
    CHECK(str(o, "lobby_id") && !strcmp(str(o, "lobby_id"), "lob_m7k2"));
    CHECK(str(o, "role") && !strcmp(str(o, "role"), "member"));
    CHECK(str(o, "state") && !strcmp(str(o, "state"), "awaiting_funding"));
    CHECK(is_null(o, "members") && is_null(o, "tree") && is_null(o, "host_view") && is_null(o, "channel"));
    fu = gz_json_get(o, "funding");
    CHECK(str(fu, "txid") && !strcmp(str(fu, "txid"), txm));      /* display order */
    CHECK(num(fu, "vout") == 1 && num(fu, "amount_sat") == 123456);
    CHECK(str(fu, "state") && !strcmp(str(fu, "state"), "not_broadcast"));
    CHECK(is_null(fu, "confirmations") && is_null(fu, "height"));  /* no funding engine here: not known */
    d = gz_json_get(o, "dates");
    CHECK(d && d->type == GZ_JSON_ARR && d->len == 2);
    if (d && d->len == 2) {
        CHECK(!strcmp(str(at(d, 0), "kind"), "factory_ends") && num(at(d, 0), "due_height") == 1076);
        CHECK(num(at(d, 0), "blocks_left") == 566 && !strcmp(str(at(d, 0), "source"), "signed_term"));
        CHECK(!strcmp(str(at(d, 1), "kind"), "funding_deadline") && num(at(d, 1), "due_height") == 530);
        CHECK(!strcmp(str(gz_json_get(at(d, 1), "at_zero"), "code"), "round_abandoned"));
    }
    /* the close basis: three members; live: buried; the funding deadline is gone */
    /* Kills fact256-find-never, fact256-index-one-bucket, fact256-listed-twice */
    CHECK(note(&l, &M_BASIS) >= 0 && note(&l, &M_LIVE) >= 0 && gzp_facs_count(&l) == 1);
    gz_jw_reset(&w);
    CHECK(gzp_facs_one(&l, &x, &w, "lob_m7k2"));                   /* the lobby's id finds it too */
    o = parse(&w);
    CHECK(str(o, "state") && !strcmp(str(o, "state"), "live") && num(o, "members") == 3);
    CHECK(!strcmp(str(gz_json_get(o, "funding"), "state"), "buried"));
    d = gz_json_get(o, "dates");
    CHECK(d && d->len == 1);
    /* nothing secret: no participant's key, no signed or unsigned transaction */
    CHECK(!strstr(w.buf, "abab") && !strstr(w.buf, "outer-bytes"));
    gz_jw_reset(&w);
    CHECK(gzp_facs_dates(&l, &x, &w, "fac_m7k2"));
    o = parse(&w);
    CHECK(gz_json_get(o, "dates") && gz_json_get(o, "dates")->len == 1);
    /* records that are not a factory's, or do not read */
    CHECK(note(&l, &OTHER) == -1 && l.dropped == 0 && !gzp_facs_incomplete(&l));
    /* a funding_status that does not read is no longer only counted: it may be a factory's, and that is said
     * (fix round of #426; before, `dropped` alone, which nothing showed) */
    /* Kills fact256-unread-scope-as-dropped, fact256-why-unread-unsaid */
    CHECK(note(&l, &BAD) == -1 && l.dropped == 0 && l.unread == 1 && gzp_facs_incomplete(&l) == GZP_FAC_UNREAD_RECORD);
    gz_jw_free(&w);
    gzp_facs_clear(&l);
}

static void test_host_and_restart(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_jw w;
    const gz_json *o, *it, *hv;
    char first[2][80];
    const char *bad = NULL;
    gz_jw_init(&w);
    walk(&l);
    CHECK(gzp_facs_count(&l) == 2);
    gz_jw_reset(&w);
    CHECK(gzp_facs_one(&l, &x, &w, "fac_h9q1"));
    o = parse(&w);
    CHECK(!strcmp(str(o, "role"), "host") && !strcmp(str(o, "state"), "awaiting_funding") && num(o, "members") == 3);
    CHECK(!strcmp(str(gz_json_get(o, "funding"), "state"), "broadcast"));
    CHECK(num(gz_json_get(o, "funding"), "amount_sat") == 654321 && num(gz_json_get(o, "funding"), "vout") == 0);
    hv = gz_json_get(o, "host_view");
    CHECK(hv && hv->type == GZ_JSON_OBJ && num(hv, "funded_sat") == 654321);
    CHECK(is_null(o, "tree"));                                       /* a host's factory: no path of its own */
    CHECK(!strstr(w.buf, "abab") && !strstr(w.buf, "7369676e65642d7478"));  /* no key, no signed bytes ("signed-tx") */
    /* the list: newest first, both rows */
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, NULL, 0, NULL, &bad) == 200);
    o = parse(&w);
    it = gz_json_get(o, "items");
    CHECK(it && it->len == 2 && is_null(o, "next_cursor"));
    if (it && it->len == 2) {
        CHECK(!strcmp(str(at(it, 0), "id"), "fac_h9q1") && !strcmp(str(at(it, 1), "id"), "fac_m7k2"));
        snprintf(first[0], sizeof first[0], "%s", str(at(it, 0), "state"));
        snprintf(first[1], sizeof first[1], "%s", str(at(it, 1), "state"));
        CHECK(gz_json_get(at(it, 1), "next_date") != NULL);
    }
    /* a restart: the ledger rebuilt from the same journal shows the same factories, ids and order */
    walk(&l);
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, NULL, 1, NULL, &bad) == 200);
    o = parse(&w);
    it = gz_json_get(o, "items");
    /* Kills fact256-page-cursor-never */
    CHECK(it && it->len == 1 && str(o, "next_cursor") && !strcmp(str(o, "next_cursor"), "fac_h9q1"));
    if (it && it->len == 1) CHECK(!strcmp(str(at(it, 0), "state"), first[0]));
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, "fac_h9q1", 1, NULL, &bad) == 200);
    o = parse(&w);
    it = gz_json_get(o, "items");
    /* Kills fact256-page-cursor-always */
    CHECK(it && it->len == 1 && is_null(o, "next_cursor"));
    if (it && it->len == 1) CHECK(!strcmp(str(at(it, 0), "id"), "fac_m7k2") && !strcmp(str(at(it, 0), "state"), first[1]));
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, "fac_gone", 1, NULL, &bad) == 400 && bad && !strcmp(bad, "cursor"));
    CHECK(gzp_facs_page(&l, &x, &w, NULL, 201, NULL, &bad) == 400 && !strcmp(bad, "limit"));
    /* without a saved lobby id: an id that does not encode the fingerprint, the same each time */
    {
        gzp_fac_ctx_t y = ctx();
        char a[80], b[80], fp[65];
        y.lobby_id = NULL;
        gzp_fac_id(&y, gzp_facs_find(&l, SC_M), a, sizeof a);
        gzp_fac_id(&y, gzp_facs_find(&l, SC_M), b, sizeof b);
        for (int k = 0; k < 32; k++) snprintf(fp + 2 * k, 3, "%02x", SC_M[k]);
        CHECK(!strcmp(a, b) && !strncmp(a, "fac_", 4) && strlen(a) == 20 && !strstr(fp, a + 4));
    }
    gz_jw_free(&w);
    gzp_facs_clear(&l);
}

/* ---- more scopes than the old fixed list held (the review of #400, Medium; HH-23) ------------------------- */

/* A scope and funding txid of their own for factory number i. */
static void sc_of(uint32_t i, uint8_t sc[32], uint8_t tx[32])
{
    memset(sc, 0x5a, 32);
    memset(tx, 0xc3, 32);
    gz_put_u32(sc, i);
    gz_put_u32(tx, i);
    sc[4] = 0xfa;
}

static int note_terms(gzp_facs_t *l, uint32_t i)
{
    rec_t r = {0};
    uint8_t sc[32], tx[32];
    sc_of(i, sc, tx);
    r.type = GZ_REC_TERMS_RECEIVED;
    put(&r, 2, sc, 32);
    put(&r, 4, "outer-bytes", 11);
    put(&r, 8, "current-bytes", 13);
    return note(l, &r);
}

/* A member's funding_status of factory i: `first` carries the fields of its ack (docs/notes/funding.md 3). */
static int note_status(gzp_facs_t *l, uint32_t i, int state, int first)
{
    rec_t r = {0};
    uint8_t sc[32], tx[32];
    sc_of(i, sc, tx);
    r.type = GZ_FUND_REC_STATUS;
    put(&r, 2, sc, 32);
    put(&r, 4, tx, 32);
    put8(&r, 6, (uint8_t)state);
    put32(&r, 8, 500);
    put32(&r, 10, 530);
    if (first) {
        put32(&r, 14, 1);
        put64(&r, 16, 100000);
        put32(&r, 20, 500);
        put32(&r, 22, 1076);
        put8(&r, 24, 2);
        put32(&r, 30, 30);
    }
    return note(l, &r);
}

/* What a host that never funds leaves in a member's journal: the terms, the ack, abandoned at the deadline,
 * then dropped under the watch budget (safety-rule.md C7): a past factory, no longer watched. */
static void past_factory(gzp_facs_t *l, uint32_t i)
{
    note_terms(l, i);
    CHECK(note_status(l, i, GZ_FUND_ST_ACKED, 1) >= 0);
    CHECK(note_status(l, i, GZ_FUND_ST_ABANDONED, 0) >= 0);
    CHECK(note_status(l, i, GZ_FUND_ST_DROPPED, 0) >= 0);
}

/* Every page of a listing, walked by its cursors: how many rows, how many of them `id`. */
static size_t walk_pages(const gzp_facs_t *l, const gzp_fac_ctx_t *x, const char *show, const char *id, size_t *hits,
                         int *incomplete)
{
    char cur[GZ_LOCAL_ID_MAX + 8] = "";
    size_t rows = 0;
    *hits = 0;
    for (int guard = 0; guard < 100000; guard++) {
        gz_jw w;
        const gz_json *o, *items, *nc;
        const char *bad = NULL;
        gz_jw_init(&w);
        /* Kills fact256-page-show-all-refused */
        CHECK(gzp_facs_page(l, x, &w, cur[0] ? cur : NULL, 200, show, &bad) == 200);
        o = parse(&w);
        items = gz_json_get(o, "items");
        CHECK(items && items->type == GZ_JSON_ARR);
        for (const gz_json *it = items ? items->child : NULL; it; it = it->next, rows++)
            if (id && str(it, "id") && !strcmp(str(it, "id"), id)) (*hits)++;
        if (incomplete) {
            const gz_json *inc = gz_json_get(o, "incomplete");
            *incomplete = inc && inc->type == GZ_JSON_BOOL && inc->i == 1;
        }
        nc = gz_json_get(o, "next_cursor");
        if (!nc || nc->type != GZ_JSON_STR) {
            gz_jw_free(&w);
            break;
        }
        snprintf(cur, sizeof cur, "%s", nc->s);
        gz_jw_free(&w);
    }
    return rows;
}

static gz_api_status_facts status_of(const gzp_facs_t *l)
{
    gz_api_status_facts f;
    memset(&f, 0, sizeof f);
    gzp_facs_status(l, &f);
    return f;
}

/* HH-23. A host makes a member gather scopes: it opens lobby after lobby, signs each creation with the member
 * and never funds it. It costs the host no coin (nothing is broadcast), only the rounds. The old list held 256
 * scopes for the wallet's whole life, past ones too, so after 256 of these the member's next factory, a live
 * one, found no room: it was not listed, and the status said "nothing_to_watch". Now every factory is held. */
static void test_over_256(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits = 0;
    int inc = 1;
    gzp_facs_clear(&l);
    for (uint32_t i = 0; i < 300; i++) past_factory(&l, i);
    f = status_of(&l);
    /* Kills fact256-count-not-lowered, fact256-watched-not-live */
    CHECK(!f.has_something_to_watch && f.factories_watched == 0 && !f.factories_incomplete);   /* true: nothing */
    /* the member's real factory, past the old limit: acked, then live */
    for (const rec_t *const *r = (const rec_t *const[]){&M_TERMS, &M_ACK, &M_BASIS, &M_LIVE, NULL}; *r; r++) note(&l, *r);
    for (uint32_t i = 300; i < 340; i++) past_factory(&l, i);
    CHECK(gzp_facs_find(&l, SC_M) != NULL);
    /* Kills fact256-find-any-scope */
    CHECK(gzp_facs_count(&l) == 341);
    /* Kills fact256-count-not-raised, fact256-watched-default-none */
    CHECK(gzp_facs_watched(&l) == 1 && !gzp_facs_incomplete(&l) && l.missed == 0 && l.dropped == 0);
    f = status_of(&l);
    /* Kills fact256-status-count-not-watch, fact256-status-count-zero */
    CHECK(f.has_something_to_watch == 1 && f.factories_watched == 1 && !f.factories_incomplete);
    /* the list: every factory once, the live one among them; and alone in the watched ones */
    /* Kills fact256-cut-all-listing, fact256-listed-stays-lobby, fact256-page-incomplete-always */
    CHECK(walk_pages(&l, &x, NULL, "fac_m7k2", &hits, &inc) == 341 && hits == 1 && !inc);
    CHECK(walk_pages(&l, &x, "all", "fac_m7k2", &hits, NULL) == 341 && hits == 1);
    /* Kills fact256-listed-unwatched, fact256-page-watched-all */
    CHECK(walk_pages(&l, &x, "watched", "fac_m7k2", &hits, &inc) == 1 && hits == 1 && !inc);
    {
        gz_jw w;
        const gz_json *o;
        const char *bad = NULL;
        gz_jw_init(&w);
        CHECK(gzp_facs_one(&l, &x, &w, "fac_m7k2") == 1);
        o = parse(&w);
        CHECK(!strcmp(str(o, "state"), "live"));
        gz_jw_free(&w);
        gz_jw_init(&w);
        /* Kills fact256-page-show-any */
        CHECK(gzp_facs_page(&l, &x, &w, NULL, 0, "live", &bad) == 400 && bad && !strcmp(bad, "show"));
        gz_jw_free(&w);
        /* the watched page's cursor: with two watched factories and a page of one, the second page has the other */
        CHECK(note_status(&l, 7, GZ_FUND_ST_LIVE_LATE, 0) >= 0);   /* a dropped one funded after all */
        CHECK(gzp_facs_watched(&l) == 2);
        gz_jw_init(&w);
        CHECK(gzp_facs_page(&l, &x, &w, NULL, 1, "watched", &bad) == 200);
        o = parse(&w);
        /* Kills fact256-index-not-rebuilt */
        CHECK(len_of(o, "items") == 1 && str(at(gz_json_get(o, "items"), 0), "id") &&
              !strcmp(str(at(gz_json_get(o, "items"), 0), "id"), "fac_m7k2"));
        CHECK(str(o, "next_cursor") && !strcmp(str(o, "next_cursor"), "fac_m7k2"));
        gz_jw_free(&w);
        gz_jw_init(&w);
        CHECK(gzp_facs_page(&l, &x, &w, "fac_m7k2", 1, "watched", &bad) == 200);
        o = parse(&w);
        CHECK(len_of(o, "items") == 1 && is_null(o, "next_cursor"));
        CHECK(str(at(gz_json_get(o, "items"), 0), "state") && !strcmp(str(at(gz_json_get(o, "items"), 0), "state"), "live"));
        gz_jw_free(&w);
        CHECK(note_status(&l, 7, GZ_FUND_ST_DEAD, 0) >= 0);
        /* Kills fact256-watched-dead */
        CHECK(gzp_facs_watched(&l) == 1);
    }
    /* the live one ends dead: then, and only then, nothing is watched again */
    {
        rec_t dead = {0};
        dead.type = GZ_FUND_REC_STATUS;
        put(&dead, 2, SC_M, 32);
        put(&dead, 4, TX_M, 32);
        put8(&dead, 6, GZ_FUND_ST_DEAD);
        CHECK(note(&l, &dead) >= 0);
        f = status_of(&l);
        CHECK(!f.has_something_to_watch && f.factories_watched == 0);
        CHECK(walk_pages(&l, &x, "watched", NULL, &hits, NULL) == 0);
        CHECK(walk_pages(&l, &x, NULL, "fac_m7k2", &hits, NULL) == 341 && hits == 1);
    }
    gzp_facs_clear(&l);
    CHECK(l.n == 0 && l.f == NULL && l.order == NULL && l.wl == NULL && l.bucket == NULL && l.watched == 0);
}

/* The watch decision kept as the records come is 16.1's state, said another way: for every funding state and
 * role, gzp_fac_watched agrees with the state word and still_watched. */
static void test_watch_rule(void)
{
    gzp_fac_ctx_t x = ctx();
    for (int st = 0; st <= 12; st++)
        for (int role = -1; role <= 1; role++) {
            gzp_fac_t f;
            const char *w;
            int by_word;
            memset(&f, 0, sizeof f);
            f.used = 1;
            f.seq = 1;
            f.fs_state = st;
            f.role = role;
            w = gzp_fac_state(&x, &f);
            by_word = !strcmp(w, "awaiting_funding") || !strcmp(w, "live") || !strcmp(w, "funding_reorganised") ||
                      (!strcmp(w, "abandoned") && gzp_fac_still_watched(&f));
            /* Kills fact256-watched-abandoned-any, fact256-watched-abandoned-none */
            CHECK(gzp_fac_watched(&f) == by_word);
            /* its exit_ended saved: never watched, whatever the funding engine said last; never "still watched" */
            f.ended = GZ_XE_END_ALL_SIGNED_CLOSE;
            w = gzp_fac_state(&x, &f);
            /* Kills fact256-ended-still-watched, fact256-ended-still-watched-said */
            CHECK(!gzp_fac_watched(&f) && !gzp_fac_still_watched(&f));
            /* Kills fact256-ended-dead-called-ended, fact256-ended-state-not-said */
            CHECK(!strcmp(w, st == GZ_FUND_ST_DEAD ? "dead" : "ended"));
        }
}

/* ---- the end of a watch, the bound and the start (fix round of #426) ------------------------------------- */

static int note_ended(gzp_facs_t *l, const uint8_t sc[32], int how)
{
    rec_t r = {0};
    r.type = GZ_XE_REC_ENDED;
    put(&r, 0, sc, 32);
    if (how >= 0) put8(&r, 2, (uint8_t)how);
    put32(&r, 4, 900);
    return note(l, &r);
}

static int note_ended_i(gzp_facs_t *l, uint32_t i, int how)
{
    uint8_t sc[32], tx[32];
    sc_of(i, sc, tx);
    return note_ended(l, sc, how);
}

/* A member's factory i, acked and live, with its end date E and its funding deadline. */
static void live_factory(gzp_facs_t *l, uint32_t i, uint32_t deadline, uint32_t E, int live)
{
    rec_t r = {0};
    uint8_t sc[32], tx[32];
    sc_of(i, sc, tx);
    r.type = GZ_FUND_REC_STATUS;
    put(&r, 2, sc, 32);
    put(&r, 4, tx, 32);
    put8(&r, 6, GZ_FUND_ST_ACKED);
    put32(&r, 8, 500);
    if (deadline) put32(&r, 10, deadline);
    put32(&r, 14, 1);
    put64(&r, 16, 100000);
    put32(&r, 20, 500);
    if (E) put32(&r, 22, E);
    CHECK(note(l, &r) >= 0);
    if (live) CHECK(note_status(l, i, GZ_FUND_ST_LIVE, 0) >= 0);
}

static const gzp_fac_t *fac_i(const gzp_facs_t *l, uint32_t i)
{
    uint8_t sc[32], tx[32];
    sc_of(i, sc, tx);
    return gzp_facs_find(l, sc);
}

/* One page of a listing as parsed JSON (valid until the next parse). */
static const gz_json *page_of(const gzp_facs_t *l, const gzp_fac_ctx_t *x, const char *show, gz_jw *w)
{
    const char *bad = NULL;
    gz_jw_init(w);
    CHECK(gzp_facs_page(l, x, w, NULL, 200, show, &bad) == 200);
    return parse(w);
}

/* What each exit_ended value says of the watch, said here a second time on purpose (factories.h): 1 for the
 * eight written when nothing of the factory is left that a channel's duty could be about (the record ends the
 * watch); 2 for the six that say the channel output was taken (the watch ends by the channels' own duty,
 * gz_xd_duty, and not by the record); 0 for the rest. */
static int how_ends(uint32_t how)
{
    if (how == 1 || how == 2 || how == 4 || how == 5 || how == 6 || how == 10 || how == 11 || how == 14) return 1;
    if (how == 7 || how == 8 || how == 9 || how == 12 || how == 13 || how == 15) return 2;
    return 0;
}

/* When a factory stops being watched (factories.h): when its exit_ended is saved with a value that ends every
 * watch, and not before. Both reviews of #426 (Medium): nothing ever ended `live`, so every factory
 * that ever went live counted as watched for the wallet's whole life. The re-checks of the fix round (High):
 * exit_ended alone is no end; 9, 12 and 15 are written for a revoked commitment too. */
static void test_watch_end(void)
{
    static gzp_facs_t l, again;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    gz_jw w;
    const gz_json *o;
    gzp_facs_clear(&l);
    /* the ways the exit engine ends a factory that end its watch: the count goes down by one each time; the
     * others (3, and 7, 8, 9, 12, 13, 15) end nothing */
    for (uint32_t how = 1; how <= GZ_XE_END_MAX; how++) live_factory(&l, how, 530, 2000 + how, 1);
    CHECK(gzp_facs_watched(&l) == GZ_XE_END_MAX);
    for (uint32_t how = 1; how <= GZ_XE_END_MAX; how++) {
        size_t before = gzp_facs_watched(&l);
        int rc = note_ended_i(&l, how, (int)how);
        if (!how_ends(how)) {
            uint64_t d = l.dropped;
            /* a spend that is not explained ends no duty */
            /* Kills fact256-ended-unexplained-ends, fact256-ended-unread-uncounted */
            CHECK(rc == -1 && gzp_facs_watched(&l) == before && gzp_fac_watched(fac_i(&l, how)));
            CHECK(!strcmp(gzp_fac_state(&x, fac_i(&l, how)), "live") && fac_i(&l, how)->ended == 0);
            note_ended_i(&l, how, (int)how);            /* said again: still nothing */
            CHECK(l.dropped == d + 1 && gzp_facs_watched(&l) == before);
            continue;
        }
        if (how_ends(how) == 2) {
            uint8_t sc[1][32], tx[32];
            int changed[2] = {-1, -1};
            sc_of(how, sc[0], tx);
            /* the channel output was taken, says the record: a host commitment the engine cannot tell from a
             * revoked one (9, 12, 15), an end no engine writes yet (7, 8, 13). The record is kept and ends
             * nothing by itself ... */
            /* Kills fact256-ended-moved-ends, fact256-ended-left-alone-ends, fact256-ended-forced-ends,
             * fact256-ended-after-end-ends, fact256-ended-penalty-ends, fact256-ended-mixed-ends */
            CHECK(rc >= 0 && gzp_facs_watched(&l) == before && gzp_fac_watched(fac_i(&l, how)));
            CHECK(!strcmp(gzp_fac_state(&x, fac_i(&l, how)), "live") && fac_i(&l, how)->ended == how);
            /* ... the watch ends when gz_xd_duty has ended the duty of every channel (the node's word) ... */
            /* Kills fact256-chan-ended-not-set, fact256-chan-ended-ignored and, for each of the six,
             * fact256-ended-moved-never, fact256-ended-left-alone-never, fact256-ended-forced-never,
             * fact256-ended-after-end-never, fact256-ended-penalty-never, fact256-ended-mixed-never */
            CHECK(gzp_facs_chan_ended(&l, (const uint8_t (*)[32])sc, 1, changed, 2) == 1 && changed[0] == (int)(fac_i(&l, how) - l.f));
            CHECK(gzp_facs_watched(&l) == before - 1 && !gzp_fac_watched(fac_i(&l, how)));
            CHECK(!strcmp(gzp_fac_state(&x, fac_i(&l, how)), "ended"));
            /* ... and comes back when the word is no longer given (a reorganisation). Kills
             * fact256-chan-ended-never-lifted */
            CHECK(gzp_facs_chan_ended(&l, NULL, 0, changed, 2) == 1 && gzp_facs_watched(&l) == before);
            CHECK(gzp_fac_watched(fac_i(&l, how)) && !strcmp(gzp_fac_state(&x, fac_i(&l, how)), "live") && l.n_ended == 0);
            continue;
        }
        /* Kills fact256-ended-not-recounted, fact256-ended-record-ignored, and for each value that ends a watch:
         * fact256-ended-tree-path-not, fact256-ended-timeout-not, fact256-ended-recovered-not,
         * fact256-ended-funding-spent-not, fact256-ended-close-not, fact256-ended-paid-not,
         * fact256-ended-distribution-not, fact256-ended-void-not */
        CHECK(rc >= 0 && gzp_facs_watched(&l) == before - 1 && !gzp_fac_watched(fac_i(&l, how)));
        CHECK(fac_i(&l, how)->ended == how && !strcmp(gzp_fac_state(&x, fac_i(&l, how)), "ended"));
    }
    /* the seven that end nothing are watched, listed as watched, and the status never says "nothing" */
    CHECK(gzp_facs_watched(&l) == 7 && gzp_facs_count(&l) == GZ_XE_END_MAX);
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, NULL) == 7);
    f = status_of(&l);
    CHECK(f.has_something_to_watch == 1 && f.factories_watched == 7 && strcmp(gz_watching_state(&f, 0), "nothing_to_watch") != 0);
    /* a later exit_ended of the same factory with a value that ends the watch does end it (the engines' own
     * record of everything paid): the six, leaving the unexplained one for what follows */
    {
        static const uint8_t six[] = {GZ_XE_END_MOVED, GZ_XE_END_LEFT_ALONE, GZ_XE_END_FORCED_BY_HOST, GZ_XE_END_HOST_AFTER_END,
                                      GZ_XE_END_PENALTY_TAKEN, GZ_XE_END_MIXED};
        for (size_t k = 0; k < sizeof six; k++)
            CHECK(note_ended_i(&l, six[k], GZ_XE_END_PAID_AT_END_DATE) >= 0 && !gzp_fac_watched(fac_i(&l, six[k])));
    }
    CHECK(gzp_facs_watched(&l) == 1 && gzp_facs_count(&l) == GZ_XE_END_MAX);
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, NULL) == 1);
    CHECK(walk_pages(&l, &x, "all", NULL, &hits, NULL) == GZ_XE_END_MAX);    /* ended ones stay listed */
    /* the row and the object say `ended` and how */
    {
        char id[GZ_LOCAL_ID_MAX + 8];
        gzp_fac_id(&x, fac_i(&l, GZ_XE_END_ALL_SIGNED_CLOSE), id, sizeof id);
        gz_jw_init(&w);
        CHECK(gzp_facs_one(&l, &x, &w, id) == 1);
        o = parse(&w);
        CHECK(str(o, "state") && !strcmp(str(o, "state"), "ended"));
        /* Kills fact256-ended-how-not-said */
        CHECK(str(o, "ended_how") && !strcmp(str(o, "ended_how"), "all_signed_close"));
        CHECK(gz_json_get(o, "still_watched") == NULL && is_null(o, "exit_cost"));
        gz_jw_free(&w);
        gzp_fac_id(&x, fac_i(&l, GZ_XE_END_UNEXPLAINED), id, sizeof id);
        gz_jw_init(&w);
        CHECK(gzp_facs_one(&l, &x, &w, id) == 1);
        o = parse(&w);
        CHECK(str(o, "state") && !strcmp(str(o, "state"), "live") && gz_json_get(o, "ended_how") == NULL);
        gz_jw_free(&w);
    }
    /* what does not end a watch: a value this build does not know, no value, a record that does not read */
    {
        rec_t bad = {0};
        uint8_t sc[32], tx[32];
        uint64_t d = l.dropped;
        /* Kills fact256-ended-unknown-ends, fact256-ended-zero-ends */
        CHECK(note_ended_i(&l, GZ_XE_END_UNEXPLAINED, 0) == -1 && note_ended_i(&l, GZ_XE_END_UNEXPLAINED, GZ_XE_END_MAX + 1) == -1 &&
              note_ended_i(&l, GZ_XE_END_UNEXPLAINED, 255) == -1 && note_ended_i(&l, GZ_XE_END_UNEXPLAINED, -1) == -1);
        sc_of(GZ_XE_END_UNEXPLAINED, sc, tx);
        bad.type = GZ_XE_REC_ENDED;
        put(&bad, 0, sc, 31);                       /* a short scope */
        put8(&bad, 2, GZ_XE_END_PAID_AT_END_DATE);
        CHECK(note(&l, &bad) == -1);
        memset(&bad, 0, sizeof bad);
        bad.type = GZ_XE_REC_ENDED;
        put(&bad, 0, sc, 32);
        put32(&bad, 2, (uint32_t)GZ_XE_END_PAID_AT_END_DATE << 24);   /* ended_how of the wrong width: its first byte a good value */
        /* Kills fact256-ended-how-any-width */
        CHECK(note(&l, &bad) == -1);
        memset(&bad, 0, sizeof bad);
        bad.type = GZ_XE_REC_ENDED;
        memset(bad.b, 0xff, 40);                    /* not a record at all */
        bad.n = 40;
        CHECK(note(&l, &bad) == -1);
        CHECK(l.dropped == d + 7 && gzp_facs_watched(&l) == 1 && gzp_fac_watched(fac_i(&l, GZ_XE_END_UNEXPLAINED)));
        f = status_of(&l);
        CHECK(f.has_something_to_watch == 1 && f.factories_watched == 1 && !f.factories_incomplete);
        /* an exit_ended of a scope that is no factory here, or only a lobby: nothing, and no place is made */
        {
            size_t n = l.n;
            note_terms(&l, 777);
            /* Kills fact256-ended-lobby-ended */
            CHECK(note_ended_i(&l, 777, GZ_XE_END_PAID_AT_END_DATE) == -1 && note_ended_i(&l, 778, GZ_XE_END_PAID_AT_END_DATE) == -1);
            /* Kills fact256-find-lobby-as-factory */
            CHECK(l.n == n + 1 && gzp_facs_count(&l) == GZ_XE_END_MAX && fac_i(&l, 777) == NULL);
            /* the lobby signed afterwards is watched: the end named no factory */
            CHECK(note_status(&l, 777, GZ_FUND_ST_ACKED, 1) >= 0 && gzp_fac_watched(fac_i(&l, 777)));
            CHECK(note_status(&l, 777, GZ_FUND_ST_DEAD, 0) >= 0);
        }
    }
    /* an ended factory stays ended whatever the funding engine says of the SAME funding afterwards */
    CHECK(note_status(&l, GZ_XE_END_LEFT_ALONE, GZ_FUND_ST_LIVE, 0) >= 0 && note_status(&l, GZ_XE_END_LEFT_ALONE, GZ_FUND_ST_ACKED, 1) >= 0);
    /* Kills fact256-ended-same-funding-reopens */
    CHECK(!gzp_fac_watched(fac_i(&l, GZ_XE_END_LEFT_ALONE)) && gzp_facs_watched(&l) == 1);
    /* the last watch ends: nothing to watch, and the list still holds every factory */
    CHECK(note_ended_i(&l, GZ_XE_END_UNEXPLAINED, GZ_XE_END_PAID_AT_END_DATE) >= 0);
    f = status_of(&l);
    CHECK(gzp_facs_watched(&l) == 0 && !f.has_something_to_watch && f.factories_watched == 0 && !f.factories_incomplete);
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, NULL) == 0);
    /* a second exit_ended of an ended factory changes no count */
    CHECK(note_ended_i(&l, GZ_XE_END_LEFT_ALONE, GZ_XE_END_ALL_SIGNED_CLOSE) >= 0 && gzp_facs_watched(&l) == 0);
    /* a new attempt of an ended scope, ANOTHER funding txid: watched again (it errs toward watching) */
    {
        rec_t r = {0};
        uint8_t sc[32], tx[32];
        sc_of(GZ_XE_END_FUNDING_SPENT, sc, tx);
        tx[9] ^= 1;
        r.type = GZ_FUND_REC_STATUS;
        put(&r, 2, sc, 32);
        put(&r, 4, tx, 32);
        put8(&r, 6, GZ_FUND_ST_LIVE);
        /* Kills fact256-ended-new-attempt-stays */
        CHECK(note(&l, &r) >= 0 && gzp_fac_watched(fac_i(&l, GZ_XE_END_FUNDING_SPENT)) && gzp_facs_watched(&l) == 1);
        CHECK(fac_i(&l, GZ_XE_END_FUNDING_SPENT)->ended == 0 && !strcmp(gzp_fac_state(&x, fac_i(&l, GZ_XE_END_FUNDING_SPENT)), "live"));
        CHECK(note_ended(&l, sc, GZ_XE_END_HOST_RECOVERED) >= 0 && gzp_facs_watched(&l) == 0);
        /* the host's records of a new attempt: funding_signed, and the close basis, with another txid */
        memset(&r, 0, sizeof r);
        tx[9] ^= 2;
        r.type = GZ_FUND_REC_SIGNED;
        put(&r, 2, sc, 32);
        put(&r, 4, tx, 32);
        CHECK(note(&l, &r) >= 0 && gzp_facs_watched(&l) == 1);
        CHECK(note_ended(&l, sc, GZ_XE_END_HOST_RECOVERED) >= 0 && gzp_facs_watched(&l) == 0);
        memset(&r, 0, sizeof r);
        {
            uint8_t op[36] = {0};
            memcpy(op, tx, 32);
            r.type = GZP_FAC_REC_CLOSE_BASIS;
            put(&r, 0, sc, 32);
            put8(&r, 2, 1);
            put(&r, 4, op, 36);
            CHECK(note(&l, &r) >= 0 && gzp_facs_watched(&l) == 0);     /* the same txid: still ended */
            op[3] ^= 4;
            memset(&r, 0, sizeof r);
            r.type = GZP_FAC_REC_CLOSE_BASIS;
            put(&r, 0, sc, 32);
            put8(&r, 2, 1);
            put(&r, 4, op, 36);
            CHECK(note(&l, &r) >= 0 && gzp_facs_watched(&l) == 1);     /* another: watched again */
        }
        CHECK(note_ended(&l, sc, GZ_XE_END_HOST_RECOVERED) >= 0 && gzp_facs_watched(&l) == 0);
    }
    /* the watched lines hold exactly the watched factories, whatever the order of ends (the count's own truth) */
    gzp_facs_clear(&again);
    for (uint32_t i = 0; i < 40; i++) live_factory(&again, i, 530, 3000 + i, i % 2);
    for (uint32_t i = 0; i < 40; i += 3) CHECK(note_ended_i(&again, i, GZ_XE_END_PAID_AT_END_DATE) >= 0);
    for (uint32_t i = 1; i < 40; i += 7) note_status(&again, i, GZ_FUND_ST_DEAD, 0);
    {
        size_t n = 0;
        for (size_t i = 0; i < again.n; i++) n += again.f[i].seq && gzp_fac_watched(&again.f[i]);
        CHECK(n == gzp_facs_watched(&again) && n > 0 && n < 40);
        for (size_t k = 0; k < again.watched; k++) {
            const gzp_fac_t *g = &again.f[again.wl[k]];
            /* Kills fact256-count-line-not-moved */
            CHECK(gzp_fac_watched(g) && g->wpos == k + 1);
        }
        CHECK(walk_pages(&again, &x, "watched", NULL, &hits, NULL) == n);
    }
    gzp_facs_clear(&again);
    gzp_facs_clear(&l);
}

/* ---- the watch duty's end is the node's word (fix round 2 of #426) --------------------------------------- */

/* 11.2's `watching.state` as the status call answers it for an unlocked wallet with this list. */
static const char *word_of(const gzp_facs_t *l)
{
    gz_api_status_facts f;
    memset(&f, 0, sizeof f);
    f.chain_state = GZ_API_CHAIN_ONE_SOURCE;
    gzp_facs_status(l, &f);
    return gz_watching_state(&f, 0);
}

/* The factory's row in GET /factories?show=watched (NULL: not there) and its object by id; `state` of each. */
static int row_watched(const gzp_facs_t *l, const gzp_fac_ctx_t *x, const gzp_fac_t *g)
{
    char id[GZ_LOCAL_ID_MAX + 8];
    size_t hits = 0;
    gzp_fac_id(x, g, id, sizeof id);
    walk_pages(l, x, "watched", id, &hits, NULL);
    return (int)hits;
}

static const char *state_by_id(const gzp_facs_t *l, const gzp_fac_ctx_t *x, const gzp_fac_t *g, int *has_how)
{
    static char st[32];
    char id[GZ_LOCAL_ID_MAX + 8];
    gz_jw w;
    const gz_json *o;
    gzp_fac_id(x, g, id, sizeof id);
    gz_jw_init(&w);
    st[0] = 0;
    CHECK(gzp_facs_one(l, x, &w, id) == 1);
    o = parse(&w);
    if (str(o, "state")) snprintf(st, sizeof st, "%s", str(o, "state"));
    *has_how = gz_json_get(o, "ended_how") != NULL;
    gz_jw_free(&w);
    return st;
}

/* A member's live factory of scope `sc`. */
static void live_scope(gzp_facs_t *l, const uint8_t sc[32], uint32_t E)
{
    rec_t r = {0};
    uint8_t tx[32];
    memset(tx, 0x33, 32);
    r.type = GZ_FUND_REC_STATUS;
    put(&r, 2, sc, 32);
    put(&r, 4, tx, 32);
    put8(&r, 6, GZ_FUND_ST_ACKED);
    put32(&r, 8, 500);
    put32(&r, 10, 530);
    put32(&r, 14, 1);
    put64(&r, 16, 100000);
    put32(&r, 20, 500);
    put32(&r, 22, E);
    CHECK(note(l, &r) >= 0);
    memset(&r, 0, sizeof r);
    r.type = GZ_FUND_REC_STATUS;
    put(&r, 2, sc, 32);
    put(&r, 4, tx, 32);
    put8(&r, 6, GZ_FUND_ST_LIVE);
    put32(&r, 8, 504);
    CHECK(note(l, &r) >= 0);
}

/* The money direction (the re-checks of #426, High): a factory is never said to need no watching while a
 * watch duty for it exists. The cases are the reviewers': the exit engine's own record for a transaction that
 * took the channel output and is 3 deep (a REVOKED commitment gets the same record), while the channel still
 * answers the breach; the member's own claims pending; and the end, by the node's rule and no other. What is
 * asserted is what the API answers: the row in `?show=watched`, the object's `state`, 11.2's word. */
static void test_duty_rule(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    const gzp_fac_t *g;
    uint8_t duty[3][32], other[32];
    int changed[8], how;
    rec_t e = {0};
    memcpy(duty[0], XE_ENDED_FOREIGN_SCOPE, 32);
    memset(other, 0x77, 32);

    /* 1. A revoked commitment buried 3 deep, the penalties still going out. The exit engine has ended the
     * factory: its real record (tests/exit/test_exit_engine.c writes it and checks these bytes), ended_how 15.
     * With no word from the node at all the factory is still watched: the record alone ends nothing. */
    gzp_facs_clear(&l);
    live_scope(&l, XE_ENDED_FOREIGN_SCOPE, 290180);
    g = gzp_facs_find(&l, XE_ENDED_FOREIGN_SCOPE);
    CHECK(g && gzp_facs_watched(&l) == 1 && !strcmp(word_of(&l), "nobody_chain_in_doubt"));
    e.type = GZ_XE_REC_ENDED;
    memcpy(e.b, XE_ENDED_FOREIGN, sizeof XE_ENDED_FOREIGN);
    e.n = sizeof XE_ENDED_FOREIGN;
    {
        gz_bytes_t b = {e.b, e.n}, v;
        CHECK(gz_rec_valid(b) && gz_rec_find(b, 2, &v) == 1 && v.len == 1 && v.data[0] == GZ_XE_END_MIXED);
    }
    /* Kills fact256-ended-mixed-ends */
    CHECK(note(&l, &e) >= 0 && gzp_facs_watched(&l) == 1 && gzp_fac_watched(g));
    CHECK(row_watched(&l, &x, g) == 1 && !strcmp(state_by_id(&l, &x, g, &how), "live") && !how);
    f = status_of(&l);
    CHECK(f.factories_watched == 1 && f.has_something_to_watch == 1);
    CHECK(strcmp(word_of(&l), "nothing_to_watch") != 0 && !strcmp(word_of(&l), "nobody_chain_in_doubt"));
    /* ... the same with the two other values the engine writes there (no spare payout: 9 before E, 12 after) */
    for (int v = 0; v < 2; v++) {
        gzp_facs_clear(&l);
        live_scope(&l, XE_ENDED_FOREIGN_SCOPE, 290180);
        e.b[XE_ENDED_FOREIGN_HOW_AT] = v ? GZ_XE_END_HOST_AFTER_END : GZ_XE_END_FORCED_BY_HOST;
        g = gzp_facs_find(&l, XE_ENDED_FOREIGN_SCOPE);
        /* Kills fact256-ended-forced-ends, fact256-ended-after-end-ends */
        CHECK(note(&l, &e) >= 0 && gzp_facs_watched(&l) == 1 && row_watched(&l, &x, g) == 1);
        CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live") && strcmp(word_of(&l), "nothing_to_watch") != 0);
    }

    /* 2. The breach is in the node's table (gz_node_duties names the factory), and the engines' record says
     * everything was paid at the end date (10, a value that ends a watch by itself): the node's word wins,
     * whatever exit_ended says. */
    gzp_facs_clear(&l);
    live_scope(&l, XE_ENDED_FOREIGN_SCOPE, 290180);
    live_scope(&l, other, 290200);
    g = gzp_facs_find(&l, XE_ENDED_FOREIGN_SCOPE);
    CHECK(note_ended(&l, other, GZ_XE_END_PAID_AT_END_DATE) >= 0 && gzp_facs_watched(&l) == 1);
    CHECK(note_ended(&l, XE_ENDED_FOREIGN_SCOPE, GZ_XE_END_PAID_AT_END_DATE) >= 0);
    CHECK(gzp_facs_watched(&l) == 0 && !strcmp(word_of(&l), "nothing_to_watch") && !strcmp(state_by_id(&l, &x, g, &how), "ended") && how);
    /* Kills fact256-duty-not-watched, fact256-duty-not-set, fact256-duty-not-recounted */
    CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])duty, 1, 0, changed, 8) == 1 && changed[0] == (int)(g - l.f));
    CHECK(gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && row_watched(&l, &x, g) == 1);
    /* Kills fact256-duty-state-ended: never `ended` while the duty stands */
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live") && !how);
    f = status_of(&l);
    CHECK(f.factories_watched == 1 && f.has_something_to_watch == 1 && strcmp(word_of(&l), "nothing_to_watch") != 0);
    /* the other factory, ended and not named, is not watched: a duty is its own factory's */
    CHECK(!gzp_fac_watched(gzp_facs_find(&l, other)) && row_watched(&l, &x, gzp_facs_find(&l, other)) == 0);
    /* the same answer again changes nothing and is no event */
    CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])duty, 1, 0, changed, 8) == 0 && gzp_facs_watched(&l) == 1);
    /* a record of the factory while the duty stands (a funding status of the same funding, an exit_ended
     * again): still watched */
    CHECK(note_ended(&l, XE_ENDED_FOREIGN_SCOPE, GZ_XE_END_ALL_SIGNED_CLOSE) >= 0 && gzp_fac_watched(g) && gzp_facs_watched(&l) == 1);

    /* 3. Everything final by the duty's own rule (another spender of the channel output is final, so the
     * node's table is empty; no claim owed): the node names the factory no more, and it is `ended`. */
    /* Kills fact256-duty-never-cleared */
    CHECK(gzp_facs_duties(&l, NULL, 0, 0, changed, 8) == 1 && changed[0] == (int)(g - l.f));
    CHECK(!gzp_fac_watched(g) && gzp_facs_watched(&l) == 0 && row_watched(&l, &x, g) == 0);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "ended") && how && !strcmp(word_of(&l), "nothing_to_watch"));
    CHECK(l.n_duty == 0 && l.duty_unlisted == 0 && !l.duty_unknown);

    /* 4. The member's own commitment on chain with its claims pending (a released incoming payment: the
     * node's hold): watched from before any exit_ended, through it, until the node lets go. */
    gzp_facs_clear(&l);
    live_scope(&l, XE_ENDED_FOREIGN_SCOPE, 290180);
    g = gzp_facs_find(&l, XE_ENDED_FOREIGN_SCOPE);
    /* watched already: no change, no event. Kills fact256-duty-change-uncounted */
    CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])duty, 1, 0, changed, 8) == 0 && gzp_facs_watched(&l) == 1);
    CHECK(note_ended(&l, XE_ENDED_FOREIGN_SCOPE, GZ_XE_END_TREE_PATH_DONE) >= 0);
    CHECK(gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && row_watched(&l, &x, g) == 1 && strcmp(word_of(&l), "nothing_to_watch") != 0);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live"));
    CHECK(gzp_facs_duties(&l, NULL, 0, 0, NULL, 0) == 1 && gzp_facs_watched(&l) == 0 && !strcmp(state_by_id(&l, &x, g, &how), "ended"));
    CHECK(!strcmp(word_of(&l), "nothing_to_watch"));

    /* 5. What the list cannot place is never taken as "no duty". A duty for a scope that is no factory here
     * (a lobby only, or nothing): counted, and the status is not "nothing_to_watch" ... */
    gzp_facs_clear(&l);
    live_scope(&l, other, 290200);
    CHECK(note_ended(&l, other, GZ_XE_END_PAID_AT_END_DATE) >= 0 && !strcmp(word_of(&l), "nothing_to_watch"));
    /* Kills fact256-duty-unlisted-dropped, fact256-status-unlisted-nothing */
    CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])duty, 1, 0, changed, 8) == 0 && l.duty_unlisted == 1 && gzp_facs_watched(&l) == 0);
    f = status_of(&l);
    CHECK(f.has_something_to_watch == 1 && f.factories_watched == 0 && strcmp(word_of(&l), "nothing_to_watch") != 0);
    /* ... when its records come it is that factory's, at the next call */
    live_scope(&l, XE_ENDED_FOREIGN_SCOPE, 290180);
    CHECK(note_ended(&l, XE_ENDED_FOREIGN_SCOPE, GZ_XE_END_PAID_AT_END_DATE) >= 0 && gzp_facs_watched(&l) == 0);
    CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])duty, 1, 0, changed, 8) == 1 && l.duty_unlisted == 0 && gzp_facs_watched(&l) == 1);
    CHECK(gzp_facs_duties(&l, NULL, 0, 0, NULL, 0) == 1 && !strcmp(word_of(&l), "nothing_to_watch"));
    /* ... and a node that could not name every duty: no factory is counted for it, and nothing is "nothing" */
    /* Kills fact256-duty-unknown-dropped, fact256-status-unknown-nothing */
    CHECK(gzp_facs_duties(&l, NULL, 0, 1, NULL, 0) == 0 && l.duty_unknown && gzp_facs_watched(&l) == 0);
    CHECK(status_of(&l).has_something_to_watch == 1 && strcmp(word_of(&l), "nothing_to_watch") != 0);
    CHECK(gzp_facs_duties(&l, NULL, 0, 0, NULL, 0) == 0 && !l.duty_unknown && !strcmp(word_of(&l), "nothing_to_watch"));
    /* more duties than the list follows at once: those that fit are watched, the rest is "not named" */
    {
        static uint8_t many[GZP_FAC_DUTIES_MAX + 3][32];
        gzp_facs_clear(&l);
        for (uint32_t i = 0; i < GZP_FAC_DUTIES_MAX + 3; i++) {
            uint8_t tx[32];
            sc_of(900 + i, many[i], tx);
            live_factory(&l, 900 + i, 530, 3000 + i, 1);
            CHECK(note_ended_i(&l, 900 + i, GZ_XE_END_PAID_AT_END_DATE) >= 0);
        }
        CHECK(gzp_facs_watched(&l) == 0);
        /* Kills fact256-duty-over-max-unsaid */
        CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])many, GZP_FAC_DUTIES_MAX + 3, 0, NULL, 0) == GZP_FAC_DUTIES_MAX);
        CHECK(gzp_facs_watched(&l) == GZP_FAC_DUTIES_MAX && l.duty_unknown && l.n_duty == GZP_FAC_DUTIES_MAX);
        /* the next answer names two of them, in another order, and a new one: exactly those stay */
        memcpy(duty[0], many[5], 32);
        memcpy(duty[1], many[GZP_FAC_DUTIES_MAX + 2], 32);
        memcpy(duty[2], many[0], 32);
        /* Kills fact256-duty-clears-none-while-named */
        CHECK(gzp_facs_duties(&l, (const uint8_t (*)[32])duty, 3, 0, NULL, 0) == GZP_FAC_DUTIES_MAX - 2 + 1);
        CHECK(gzp_facs_watched(&l) == 3 && !l.duty_unknown && gzp_fac_watched(fac_i(&l, 905)) && gzp_fac_watched(fac_i(&l, 900)) &&
              gzp_fac_watched(fac_i(&l, 900 + GZP_FAC_DUTIES_MAX + 2)) && !gzp_fac_watched(fac_i(&l, 901)));
        /* the watched lines are exactly the watched factories */
        for (size_t k = 0; k < l.watched; k++) CHECK(gzp_fac_watched(&l.f[l.wl[k]]) && l.f[l.wl[k]].wpos == k + 1);
        /* a member's abandoned factory under a duty says it is still watched. Kills fact256-duty-abandoned-not-said */
        CHECK(note_status(&l, 905, GZ_FUND_ST_ABANDONED, 0) >= 0 && gzp_fac_still_watched(fac_i(&l, 905)) && gzp_fac_watched(fac_i(&l, 905)));
        /* a funding that died under a duty: still watched (the node's word), and the changed places are capped */
        CHECK(note_status(&l, 900, GZ_FUND_ST_DEAD, 0) >= 0 && gzp_fac_watched(fac_i(&l, 900)) && gzp_facs_watched(&l) == 3);
        changed[2] = -7;
        CHECK(gzp_facs_duties(&l, NULL, 0, 0, changed, 2) == 3 && gzp_facs_watched(&l) == 0 && changed[2] == -7);
    }
    gzp_facs_clear(&l);
}

/* ---- the watch ends by the duty's own function (gz_xd_duty, #399) ------------------------------------------ */

/* What the node says of a member's channel whose output is spent (core/node/chanpart.c gz_chp_slot_xd, said
 * here a second time on purpose): the exit core's gz_xd_duty is asked with what took the output and how deep,
 * and the channel holds a duty unless every duty it names has ended. Burial is the channel part's (6). */
#define XD_BURY 6u
static int xd_holds(uint8_t kind, uint32_t depth, const gz_xd_out_t *outs, size_t n_outs)
{
    gz_xd_chan_t ch;
    gz_xd_in_t in;
    gz_xd_duty_t d;
    memset(&ch, 0, sizeof ch);
    memset(&in, 0, sizeof in);
    ch.own_msat = ch.host_msat = 40000000;
    in.tip = 290000;
    in.interval = 121;
    in.bury = XD_BURY;
    in.spend.kind = kind;
    in.spend.depth = depth;
    in.outs = outs;
    in.n_outs = n_outs;
    if (gz_xd_duty(&ch, &in, &d) != GZ_XD_OK) return 1;
    return d.penalty_duty || d.payout_watch || d.breach || d.escalate || d.owed;
}

/* The node's answer for the factory's one channel, handed to the list as program/api.c hands it: named as a
 * duty when the channel's table holds a breach, a hold is owed, or gz_xd_duty holds a duty (`xd` 1); named as
 * ended when none of these and gz_xd_duty has ended it (`xd` 0); not named when its output is not reported
 * spent (`xd` -1). How many factories changed. */
static size_t node_says(gzp_facs_t *l, const uint8_t sc[32], int breach_in_table, int hold, int xd)
{
    int duty = breach_in_table || hold || xd == 1;
    size_t n = gzp_facs_duties(l, duty ? (const uint8_t (*)[32])sc : NULL, duty ? 1 : 0, 0, NULL, 0);
    return n + gzp_facs_chan_ended(l, !duty && xd == 0 ? (const uint8_t (*)[32])sc : NULL, !duty && xd == 0 ? 1 : 0, NULL, 0);
}

/* A member's live factory of scope `sc` whose funding is `txb` (32 times that byte). */
static void live_scope_tx(gzp_facs_t *l, const uint8_t sc[32], uint8_t txb)
{
    rec_t r = {0};
    uint8_t tx[32];
    memset(tx, txb, 32);
    r.type = GZ_FUND_REC_STATUS;
    put(&r, 2, sc, 32);
    put(&r, 4, tx, 32);
    put8(&r, 6, GZ_FUND_ST_LIVE);
    put32(&r, 8, 504);
    CHECK(note(l, &r) >= 0);
}

/* The money direction through the duty's own function, with the exit engine's real record (ended_how 15, the
 * one it saves for ANY transaction that took the channel output and is 3 deep; tests/exit/xe_ended_foreign.h).
 * A factory stops being watched only when gz_xd_duty says the duty has ended for every channel of it; a breach
 * in the channel's table always means watched. Asserted on what the API answers: the row in `?show=watched`,
 * the object's `state`, 11.2's word. What the node itself answers from a channel's records is
 * tests/node/test_node_lobby.c (test_breach_kept, part 6). */
static void test_duty_end(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    const gzp_fac_t *g;
    const uint8_t *sc = XE_ENDED_FOREIGN_SCOPE;
    gz_xd_out_t out[2];
    rec_t e = {0};
    int how;
    e.type = GZ_XE_REC_ENDED;
    memcpy(e.b, XE_ENDED_FOREIGN, sizeof XE_ENDED_FOREIGN);
    e.n = sizeof XE_ENDED_FOREIGN;
    memset(out, 0, sizeof out);

    /* 1. A REVOKED commitment took the channel output and is 3 deep; the penalties still go out. */
    gzp_facs_clear(&l);
    live_scope(&l, sc, 290180);
    g = gzp_facs_find(&l, sc);
    CHECK(note(&l, &e) >= 0 && g->ended == GZ_XE_END_MIXED);
    out[0].role = GZ_XD_ROLE_TO_LOCAL;          /* the host's main output, not yet spent */
    CHECK(xd_holds(GZ_XD_SPEND_REVOKED, 3, out, 1) == 1 && xd_holds(GZ_XD_SPEND_REVOKED, 3, NULL, 0) == 1);
    CHECK(node_says(&l, sc, 1, 1, xd_holds(GZ_XD_SPEND_REVOKED, 3, out, 1)) == 0);   /* watched before, watched now */
    CHECK(gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && row_watched(&l, &x, g) == 1);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live") && !how && strcmp(word_of(&l), "nothing_to_watch") != 0);
    /* the penalty has a confirmation, the commitment is 100 deep: still owed by the duty's rule */
    out[0].by = GZ_XD_BY_OUR_PENALTY;
    out[0].depth = 1;
    CHECK(xd_holds(GZ_XD_SPEND_REVOKED, 100, out, 1) == 1);
    CHECK(node_says(&l, sc, 1, 1, 1) == 0 && gzp_facs_watched(&l) == 1 && strcmp(word_of(&l), "nothing_to_watch") != 0);
    /* the penalty buried: gz_xd_duty has resolved the breach, and it is still in the channel's table (no other
     * spender of the channel output is final). A breach in the table always means watched. */
    out[0].depth = XD_BURY;
    CHECK(xd_holds(GZ_XD_SPEND_REVOKED, 100, out, 1) == 0);
    /* Kills fact256-duty-state-ended (never `ended` while a duty stands) */
    CHECK(node_says(&l, sc, 1, 0, 0) == 0 && gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && row_watched(&l, &x, g) == 1);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live") && strcmp(word_of(&l), "nothing_to_watch") != 0);
    /* the duty named and the word given at once (no node does): the duty wins */
    CHECK(gzp_facs_chan_ended(&l, (const uint8_t (*)[32])sc, 1, NULL, 0) == 0 && gzp_fac_watched(g) && gzp_facs_watched(&l) == 1);
    CHECK(strcmp(word_of(&l), "nothing_to_watch") != 0);

    /* 2. The member's OWN commitment took it; the same record. 3 deep (where the engine saved the record) it
     * is not buried: a duty. Buried, with a claim still pending (the node's hold): watched. */
    gzp_facs_clear(&l);
    live_scope(&l, sc, 290180);
    g = gzp_facs_find(&l, sc);
    CHECK(note(&l, &e) >= 0);
    CHECK(xd_holds(GZ_XD_SPEND_CURRENT, 3, NULL, 0) == 1 && xd_holds(GZ_XD_SPEND_CURRENT, XD_BURY - 1, NULL, 0) == 1);
    CHECK(node_says(&l, sc, 0, 1, xd_holds(GZ_XD_SPEND_CURRENT, 3, NULL, 0)) == 0 && gzp_facs_watched(&l) == 1);
    CHECK(xd_holds(GZ_XD_SPEND_CURRENT, XD_BURY, NULL, 0) == 0);
    CHECK(node_says(&l, sc, 0, 1, xd_holds(GZ_XD_SPEND_CURRENT, XD_BURY, NULL, 0)) == 0);
    CHECK(gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && row_watched(&l, &x, g) == 1 && strcmp(word_of(&l), "nothing_to_watch") != 0);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live") && !how);

    /* 3. Everything final by the duty's rule: the commitment buried, no claim owed, no breach. Ended, and the
     * row says how. */
    CHECK(node_says(&l, sc, 0, 0, xd_holds(GZ_XD_SPEND_CURRENT, XD_BURY, NULL, 0)) == 1);
    CHECK(!gzp_fac_watched(g) && gzp_facs_watched(&l) == 0 && row_watched(&l, &x, g) == 0);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "ended") && how && !strcmp(word_of(&l), "nothing_to_watch"));
    /* a reorganisation takes it back below the burial depth: every depth is read afresh, and the watch is back */
    CHECK(node_says(&l, sc, 0, 0, xd_holds(GZ_XD_SPEND_CURRENT, XD_BURY - 1, NULL, 0)) == 1);
    CHECK(gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && !strcmp(state_by_id(&l, &x, g, &how), "live"));
    CHECK(strcmp(word_of(&l), "nothing_to_watch") != 0);
    CHECK(node_says(&l, sc, 0, 0, xd_holds(GZ_XD_SPEND_CURRENT, XD_BURY, NULL, 0)) == 1 && gzp_facs_watched(&l) == 0);
    /* the node has not heard of the spend (a start, a channel it does not have): no word, watched */
    CHECK(node_says(&l, sc, 0, 0, -1) == 1 && gzp_fac_watched(g) && strcmp(word_of(&l), "nothing_to_watch") != 0);
    /* a spend nothing explains, however deep, holds every duty */
    CHECK(xd_holds(GZ_XD_SPEND_UNEXPLAINED, 1000, NULL, 0) == 1 && xd_holds(GZ_XD_SPEND_NONE, 0, NULL, 0) == 1);
    CHECK(node_says(&l, sc, 0, 0, 1) == 0 && gzp_facs_watched(&l) == 1);
    /* a new attempt of the scope (another funding): the old end is not its own. Kills fact256-ended-new-attempt-stays */
    CHECK(node_says(&l, sc, 0, 0, 0) == 1 && gzp_facs_watched(&l) == 0);
    live_scope_tx(&l, sc, 0x34);
    CHECK(g->ended == 0 && gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && !strcmp(state_by_id(&l, &x, g, &how), "live"));

    /* 4. The word ends nothing by itself. No exit_ended saved: live. The spend the engine could not explain
     * (3): watched for good. A value that needs no word (10): ended without it. */
    gzp_facs_clear(&l);
    live_scope(&l, sc, 290180);
    g = gzp_facs_find(&l, sc);
    /* Kills fact256-chan-ended-without-record */
    CHECK(node_says(&l, sc, 0, 0, 0) == 0 && gzp_fac_watched(g) && gzp_facs_watched(&l) == 1 && g->chan_ended == 1);
    CHECK(!strcmp(state_by_id(&l, &x, g, &how), "live") && !how && strcmp(word_of(&l), "nothing_to_watch") != 0);
    CHECK(note_ended(&l, sc, GZ_XE_END_UNEXPLAINED) == -1 && gzp_fac_watched(g) && gzp_facs_watched(&l) == 1);
    /* the record comes while the word stands: ended at that record */
    CHECK(note(&l, &e) >= 0 && !gzp_fac_watched(g) && gzp_facs_watched(&l) == 0 && !strcmp(state_by_id(&l, &x, g, &how), "ended"));
    CHECK(node_says(&l, sc, 0, 0, -1) == 1 && gzp_facs_watched(&l) == 1);
    CHECK(note_ended(&l, sc, GZ_XE_END_PAID_AT_END_DATE) >= 0 && !gzp_fac_watched(g) && gzp_facs_watched(&l) == 0);

    /* 5. More "ended" words than the list follows at once: those that fit end, the rest stay watched. */
    {
        static uint8_t many[GZP_FAC_DUTIES_MAX + 3][32];
        gzp_facs_clear(&l);
        for (uint32_t i = 0; i < GZP_FAC_DUTIES_MAX + 3; i++) {
            uint8_t tx[32];
            sc_of(700 + i, many[i], tx);
            live_factory(&l, 700 + i, 530, 3000 + i, 1);
            CHECK(note_ended_i(&l, 700 + i, GZ_XE_END_FORCED_BY_HOST) >= 0);
        }
        CHECK(gzp_facs_watched(&l) == GZP_FAC_DUTIES_MAX + 3);
        /* Kills fact256-chan-ended-over-max */
        CHECK(gzp_facs_chan_ended(&l, (const uint8_t (*)[32])many, GZP_FAC_DUTIES_MAX + 3, NULL, 0) == GZP_FAC_DUTIES_MAX);
        CHECK(gzp_facs_watched(&l) == 3 && l.n_ended == GZP_FAC_DUTIES_MAX && gzp_fac_watched(fac_i(&l, 700 + GZP_FAC_DUTIES_MAX)));
        for (size_t k = 0; k < l.watched; k++) CHECK(gzp_fac_watched(&l.f[l.wl[k]]) && l.f[l.wl[k]].wpos == k + 1);
        /* a scope that is no factory of the list takes no place and ends nothing */
        {
            uint8_t none[1][32];
            memset(none, 0x99, 32);
            CHECK(gzp_facs_chan_ended(&l, (const uint8_t (*)[32])none, 1, NULL, 0) == GZP_FAC_DUTIES_MAX);
            CHECK(l.n_ended == 0 && gzp_facs_watched(&l) == GZP_FAC_DUTIES_MAX + 3);
        }
    }
    gzp_facs_clear(&l);
}

/* ---- every walk of the index ends (the fourth review of #426, Medium) ----------------------------------- */

static void too_long(int sig)
{
    static const char msg[] = "test_index: not done within its time limit (a walk of the index that does not end)\n";
    (void)sig;
    if (write(2, msg, sizeof msg - 1) < 0) _exit(1);
    _exit(1);
}

/* An evicted lobby's place must leave its bucket's chain (index_del). When it does not, the place is linked
 * a second time when it is taken again: a chain then runs into another, or back into itself, and a walk for
 * a scope that is not there never returns. The mutant that skips index_del hung the list (3 runs of 3) and
 * was excused as equivalent. Here: lobbies' terms far past their bound, with factories between them, under
 * a time limit; after every stretch the index is whole (each place once, in its own chain, every chain
 * ending), it was never made again, every factory is found and is one factory, and finding stays cheap. */
static void test_index(void)
{
    static gzp_facs_t l;
    enum { ROUNDS = 40, LOBS = 1500, FACS = 50 };
    uint8_t sc[32], tx[32];
    signal(SIGALRM, too_long);
    alarm(60);
    gzp_facs_clear(&l);
    for (uint32_t r = 0; r < ROUNDS; r++) {
        uint64_t p0;
        for (uint32_t i = 0; i < FACS; i++) live_factory(&l, 2000000 + r * FACS + i, 530, 4000 + i, 1);
        p0 = l.probes;
        for (uint32_t i = 0; i < LOBS; i++) CHECK(note_terms(&l, 1000000 + r * LOBS + i) == -1);
        /* Kills fact256-index-del-skipped (the list's old survivor), fact256-index-del-unlinks-nothing */
        CHECK(gzp_facs_index_ok(&l));
        /* nothing ever had to be made again */
        CHECK(l.reindexed == 0);
        CHECK(l.probes - p0 < 4u * LOBS);            /* a scope or two compared for each record */
        CHECK(l.lobbies == GZP_FAC_LOBBIES_MAX && gzp_facs_count(&l) == (r + 1) * FACS);
        if (failures) break;
    }
    /* every factory is still found, and its next record lands on it: no second factory of a scope */
    for (uint32_t i = 0; i < ROUNDS * FACS && !failures; i++) {
        sc_of(2000000 + i, sc, tx);
        CHECK(gzp_facs_find(&l, sc) != NULL);
        CHECK(note_status(&l, 2000000 + i, GZ_FUND_ST_LIVE, 0) >= 0);
    }
    CHECK(gzp_facs_count(&l) == ROUNDS * FACS && gzp_facs_watched(&l) == ROUNDS * FACS);
    CHECK(gzp_facs_index_ok(&l) && l.reindexed == 0);
    /* A chain that does not end, made by hand (what the skipped delete made): every walk ends all the same.
     * A factory's place that has another factory behind it in its chain is linked to itself. */
    {
        uint64_t before = l.reindexed;
        uint32_t at = 0, behind = 0;
        for (uint32_t i = 0; i < l.n && !at; i++)
            if (l.f[i].seq && l.f[i].hnext && l.f[l.f[i].hnext - 1].seq) {
                at = i + 1;
                behind = l.f[i].hnext;
            }
        CHECK(at != 0);
        if (at) {
            l.f[at - 1].hnext = at;
            CHECK(!gzp_facs_index_ok(&l));
            /* the reading call ends for scopes that are not held (one of every 16 or so walks this chain) ... */
            for (uint32_t i = 0; i < 20000; i++) {
                sc_of(3000000 + i, sc, tx);
                CHECK(gzp_facs_find(&l, sc) == NULL);
            }
            /* ... and still finds the factory the broken link hides: it may not mend the list, so it looks
             * at every place. Kills fact256-find-open-not-searched; unbounded it hangs: the time limit */
            memcpy(sc, l.f[behind - 1].scope, 32);
            CHECK(gzp_facs_find(&l, sc) == &l.f[behind - 1] && l.reindexed == before);
            /* the writing call, with a record of that hidden factory (its walk meets the chain): it ends, makes
             * the index again once, the record lands on the factory, and nothing is lost */
            {
                rec_t r = {0};
                r.type = GZ_FUND_REC_STATUS;
                put(&r, 2, l.f[behind - 1].scope, 32);
                put(&r, 4, l.f[behind - 1].txid, 32);
                put8(&r, 6, GZ_FUND_ST_LIVE);
                CHECK(note(&l, &r) == (int)(behind - 1));
            }
            for (uint32_t i = 0; i < 2000; i++) CHECK(note_terms(&l, 3000000 + i) == -1);
            /* Kills fact256-find-walk-unbounded (it hangs: the time limit), fact256-find-open-not-mended,
             * fact256-reindex-adds-none */
            CHECK(l.reindexed == before + 1 && gzp_facs_index_ok(&l));
            CHECK(gzp_facs_count(&l) == ROUNDS * FACS && gzp_facs_watched(&l) == ROUNDS * FACS);
            for (uint32_t i = 0; i < ROUNDS * FACS; i++) {
                sc_of(2000000 + i, sc, tx);
                CHECK(gzp_facs_find(&l, sc) != NULL);
            }
        }
    }
    /* ... and the same met by the delete of a lobby's place (index_del): the chain of the next place to be
     * given up is made to run through another place that links to itself, never reaching it */
    {
        uint64_t before = l.reindexed;
        uint32_t me = l.lru_first, q = 0;
        size_t b = 0;
        int whole = gzp_facs_index_ok(&l);
        CHECK(me != 0 && whole);
        for (b = 0; b < l.n_bucket && whole; b++) {
            uint32_t i = l.bucket[b];
            while (i && i != me) i = l.f[i - 1].hnext;
            if (i) break;
        }
        for (uint32_t i = 0; i < l.n && !q; i++)
            if (l.f[i].seq && !l.f[i].hnext && i + 1 != me) q = i + 1;   /* a factory at the end of its own chain */
        CHECK(b < l.n_bucket && q != 0);
        if (b < l.n_bucket && q) {
            l.bucket[b] = q;
            l.f[q - 1].hnext = q;
            CHECK(!gzp_facs_index_ok(&l));
            /* the first new lobby gives up exactly that place: the delete itself must mend the index, at once.
             * (Asserted here and not after many more lobbies: a later walk that happens on the same bucket
             * mends it too, which let fact256-del-open-not-mended live in about one run of six.) */
            CHECK(note_terms(&l, 5000000) == -1);
            /* Kills fact256-del-walk-unbounded (the time limit), fact256-del-open-not-mended */
            CHECK(l.reindexed > before && gzp_facs_index_ok(&l) && l.lobbies == GZP_FAC_LOBBIES_MAX);
            for (uint32_t i = 1; i < 3 * GZP_FAC_LOBBIES_MAX; i++) CHECK(note_terms(&l, 5000000 + i) == -1);
            CHECK(l.reindexed > before && gzp_facs_index_ok(&l) && l.lobbies == GZP_FAC_LOBBIES_MAX);
            CHECK(gzp_facs_count(&l) == ROUNDS * FACS && gzp_facs_watched(&l) == ROUNDS * FACS);
            for (uint32_t i = 0; i < ROUNDS * FACS; i++) {
                sc_of(2000000 + i, sc, tx);
                CHECK(gzp_facs_find(&l, sc) != NULL);
            }
        }
    }
    alarm(0);
    gzp_facs_clear(&l);
}

/* The bound on the watched listing (factories.h; both reviews of #426, Medium). Before: 1,024 factories that
 * ever went live filled it for good, the NEWEST factory was the one refused, and a restart replayed to the
 * same place. Now: every factory is held and counted; a watch that ends gives its line back; above the bound
 * the listing leaves out the least urgent by the stated rule, says how many, and a start gives the same. */
static void test_bound(void)
{
    static gzp_facs_t l, again;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    int inc = 0;
    gz_jw w;
    const gz_json *o;
    gzp_fac_cut_t cut;
    const uint32_t W = GZP_FAC_WATCHED_MAX;
    char id[GZ_LOCAL_ID_MAX + 8];
    gzp_facs_clear(&l);
    /* the reviews' case: W factories go live and END (closed, buried); then one more is joined */
    for (uint32_t i = 0; i < W; i++) {
        live_factory(&l, i, 530, 5000, 1);
        CHECK(note_ended_i(&l, i, GZ_XE_END_ALL_SIGNED_CLOSE) >= 0);
    }
    CHECK(gzp_facs_watched(&l) == 0 && !gzp_facs_incomplete(&l));
    note_terms(&l, 500000);
    live_factory(&l, 500000, 530, 9000, 1);
    CHECK(fac_i(&l, 500000) != NULL && gzp_facs_watched(&l) == 1 && !gzp_facs_incomplete(&l) && l.missed == 0);
    gzp_fac_id(&x, fac_i(&l, 500000), id, sizeof id);
    CHECK(walk_pages(&l, &x, "watched", id, &hits, &inc) == 1 && hits == 1 && !inc);
    CHECK(note_ended_i(&l, 500000, GZ_XE_END_PAID_AT_END_DATE) >= 0);
    CHECK(!status_of(&l).has_something_to_watch);                 /* and it can say "nothing to watch" again */
    gzp_facs_clear(&l);

    /* exactly W watched: complete, all listed, nothing said */
    for (uint32_t i = 0; i < W; i++) live_factory(&l, i, 530, 10000 + i, 1);
    f = status_of(&l);
    CHECK(gzp_facs_watched(&l) == W && !gzp_facs_incomplete(&l) && gzp_facs_left_out(&l) == 0 && !f.factories_incomplete);
    gzp_facs_cut(&l, &cut);
    CHECK(!cut.on);
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, &inc) == W && !inc);
    o = page_of(&l, &x, "watched", &w);
    /* Kills fact256-page-left-out-always */
    CHECK(gz_json_get(o, "incomplete") == NULL && gz_json_get(o, "incomplete_cause") == NULL && gz_json_get(o, "left_out") == NULL);
    gz_jw_free(&w);
    /* five more, the NEWEST of all, each more urgent than any held: an end date that is nearer (9000 to 9004),
     * one awaiting its funding with a deadline nearer still (600), and one whose date is not known */
    live_factory(&l, 600000, 530, 9000, 1);
    live_factory(&l, 600001, 530, 9001, 1);
    live_factory(&l, 600002, 600, 9999999, 0);     /* awaiting its funding: the deadline is its date, not E */
    live_factory(&l, 600003, 0, 0, 1);             /* no date known: counted as the earliest */
    live_factory(&l, 600004, 530, 9004, 1);
    CHECK(gzp_facs_watched(&l) == W + 5 && gzp_facs_count(&l) == W + 5 && l.missed == 0);
    /* Kills fact256-due-always-end, fact256-due-live-deadline */
    CHECK(gzp_fac_due(fac_i(&l, 600002)) == 600 && gzp_fac_due(fac_i(&l, 600003)) == 0 && gzp_fac_due(fac_i(&l, 600000)) == 9000);
    /* Kills fact256-bound-count-off, fact256-why-bound-unsaid */
    CHECK(gzp_facs_incomplete(&l) == GZP_FAC_WATCHED_BOUND && gzp_facs_left_out(&l) == 5);
    f = status_of(&l);
    /* Kills fact256-status-incomplete-unsaid */
    CHECK(f.factories_watched == (int)W + 5 && f.factories_incomplete == 1 && f.has_something_to_watch == 1);
    /* the listing: W rows; the five newest are all in it; left out are the five with the LATEST dates */
    /* Kills fact256-bound-none-left-out, fact256-cut-not-worked-out, fact256-cut-one-early, fact256-cut-one-late,
     * fact256-page-incomplete-unsaid */
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, &inc) == W && inc == 1);
    gzp_facs_cut(&l, &cut);
    CHECK(cut.on);
    for (uint32_t i = 600000; i <= 600004; i++) {
        gzp_fac_id(&x, fac_i(&l, i), id, sizeof id);
        /* Kills fact256-urgent-latest-first */
        CHECK(gzp_fac_listed(fac_i(&l, i), &cut));
        /* Kills fact256-urgent-by-age-only */
        CHECK(walk_pages(&l, &x, "watched", id, &hits, NULL) == W && hits == 1);
    }
    for (uint32_t i = 0; i < W; i++) CHECK(gzp_fac_listed(fac_i(&l, i), &cut) == (i < W - 5));
    o = page_of(&l, &x, "watched", &w);
    /* Kills fact256-why-name-unread */
    CHECK(gz_json_get(o, "incomplete") && str(o, "incomplete_cause") && !strcmp(str(o, "incomplete_cause"), "watched_bound"));
    /* Kills fact256-page-left-out-unsaid */
    CHECK(num(o, "left_out") == 5 && num(o, "watched") == (int64_t)W + 5 && len_of(o, "items") == 200);
    gz_jw_free(&w);
    /* a factory left out is still held, counted, in the whole list and answered by its id */
    gzp_fac_id(&x, fac_i(&l, W - 1), id, sizeof id);
    CHECK(gzp_fac_watched(fac_i(&l, W - 1)));
    CHECK(walk_pages(&l, &x, "watched", id, &hits, NULL) == W && hits == 0);
    CHECK(walk_pages(&l, &x, "all", id, &hits, &inc) == W + 5 && hits == 1 && inc == 1);
    gz_jw_init(&w);
    CHECK(gzp_facs_one(&l, &x, &w, id) == 1);
    o = parse(&w);
    CHECK(str(o, "state") && !strcmp(str(o, "state"), "live"));
    gz_jw_free(&w);
    /* one date for two: the OLDER is left out first. Factory 3 takes the latest date of all, as W - 1 has */
    {
        rec_t r = {0};
        uint8_t sc[32], tx[32];
        sc_of(3, sc, tx);
        r.type = GZ_FUND_REC_STATUS;
        put(&r, 2, sc, 32);
        put(&r, 4, tx, 32);
        put8(&r, 6, GZ_FUND_ST_LIVE);
        put32(&r, 22, 10000 + W - 1);
        CHECK(note(&l, &r) >= 0 && gzp_fac_due(fac_i(&l, 3)) == 10000 + W - 1);
        gzp_facs_cut(&l, &cut);
        CHECK(!gzp_fac_listed(fac_i(&l, 3), &cut) && !gzp_fac_listed(fac_i(&l, W - 1), &cut));
        CHECK(gzp_fac_listed(fac_i(&l, W - 5), &cut) && !gzp_fac_listed(fac_i(&l, W - 4), &cut));   /* one line moved */
        CHECK(walk_pages(&l, &x, "watched", NULL, &hits, NULL) == W);
        /* with the bound one lower than the watched, of the two with that date the older (3) is the one out */
        for (uint32_t i = W - 4; i < W - 1; i++) CHECK(note_ended_i(&l, i, GZ_XE_END_PAID_AT_END_DATE) >= 0);
        CHECK(note_ended_i(&l, 600000, GZ_XE_END_PAID_AT_END_DATE) >= 0);
        /* Kills fact256-bound-plus-one */
        CHECK(gzp_facs_left_out(&l) == 1);
        gzp_facs_cut(&l, &cut);
        /* Kills fact256-urgent-newest-out */
        CHECK(!gzp_fac_listed(fac_i(&l, 3), &cut) && gzp_fac_listed(fac_i(&l, W - 1), &cut));
    }
    /* a start: the same records again give the same count, the same state and the same rows */
    gzp_facs_clear(&again);
    for (uint32_t i = 0; i < W; i++) live_factory(&again, i, 530, 10000 + i, 1);
    live_factory(&again, 600000, 530, 9000, 1);
    live_factory(&again, 600001, 530, 9001, 1);
    live_factory(&again, 600002, 600, 9999999, 0);
    live_factory(&again, 600003, 0, 0, 1);
    live_factory(&again, 600004, 530, 9004, 1);
    {
        rec_t r = {0};
        uint8_t sc[32], tx[32];
        sc_of(3, sc, tx);
        r.type = GZ_FUND_REC_STATUS;
        put(&r, 2, sc, 32);
        put(&r, 4, tx, 32);
        put8(&r, 6, GZ_FUND_ST_LIVE);
        put32(&r, 22, 10000 + W - 1);
        note(&again, &r);
    }
    for (uint32_t i = W - 4; i < W - 1; i++) note_ended_i(&again, i, GZ_XE_END_PAID_AT_END_DATE);
    note_ended_i(&again, 600000, GZ_XE_END_PAID_AT_END_DATE);
    CHECK(gzp_facs_watched(&again) == gzp_facs_watched(&l) && gzp_facs_incomplete(&again) == GZP_FAC_WATCHED_BOUND &&
          gzp_facs_left_out(&again) == 1);
    {
        gzp_fac_cut_t c2;
        gzp_facs_cut(&again, &c2);
        CHECK(c2.on && c2.due == cut.due && c2.seq == cut.seq);
        for (size_t k = 0; k < l.n_order; k++) {
            const gzp_fac_t *a = &l.f[l.order[k]], *b = &again.f[again.order[k]];
            CHECK(!memcmp(a->scope, b->scope, 32) && gzp_fac_listed(a, &cut) == gzp_fac_listed(b, &c2));
        }
    }
    /* the count goes DOWN when a watch ends: back at the bound the state clears by itself, in the list, in the
     * status, and after a start (it is worked out from what is held, never kept) */
    CHECK(note_ended_i(&l, 600001, GZ_XE_END_ALL_SIGNED_CLOSE) >= 0 && note_ended_i(&again, 600001, GZ_XE_END_ALL_SIGNED_CLOSE) >= 0);
    for (const gzp_facs_t *p = &l; p; p = p == &l ? &again : NULL) {
        f = status_of(p);
        CHECK(gzp_facs_watched(p) == W && !gzp_facs_incomplete(p) && gzp_facs_left_out(p) == 0 && !f.factories_incomplete);
        CHECK(walk_pages(p, &x, "watched", NULL, &hits, &inc) == W && !inc);
        CHECK(gzp_fac_watched(fac_i(p, 3)));
        gzp_fac_id(&x, fac_i(p, 3), id, sizeof id);
        CHECK(walk_pages(p, &x, "watched", id, &hits, NULL) == W && hits == 1);     /* the one left out is back */
        o = page_of(p, &x, "watched", &w);
        CHECK(gz_json_get(o, "incomplete") == NULL && gz_json_get(o, "left_out") == NULL && gz_json_get(o, "watched") == NULL);
        gz_jw_free(&w);
    }
    /* every watch ends: nothing to watch, however high the count once was */
    for (size_t k = 0; k < l.n_order; k++) note_ended(&l, l.f[l.order[k]].scope, GZ_XE_END_PAID_AT_END_DATE);
    f = status_of(&l);
    CHECK(gzp_facs_watched(&l) == 0 && !f.has_something_to_watch && !f.factories_incomplete && gzp_facs_count(&l) == W + 5);
    gzp_facs_clear(&again);
    gzp_facs_clear(&l);
}

/* The lobbies that are no factory yet: bounded, the least recently touched gives its place, none takes a
 * factory's; past factories are held without bound. */
static void test_lobbies(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    size_t hits;
    int inc = 0;
    uint8_t sc[32], tx[32];
    gzp_facs_clear(&l);
    /* a factory older than every lobby below: never the one let go */
    note_terms(&l, 400000);
    /* Kills fact256-lru-count-kept, fact256-lru-count-not-raised */
    CHECK(note_status(&l, 400000, GZ_FUND_ST_ACKED, 1) >= 0 && l.lobbies == 0);
    for (uint32_t i = 0; i < GZP_FAC_LOBBIES_MAX + 44; i++) CHECK(note_terms(&l, 100000 + i) == -1);
    /* Kills fact256-lobbies-bound-plus-one, fact256-lobbies-unbounded */
    CHECK(l.lobbies == GZP_FAC_LOBBIES_MAX && l.n == GZP_FAC_LOBBIES_MAX + 1 && gzp_facs_count(&l) == 1);
    /* Kills fact256-count-unlisted */
    CHECK(l.missed == 0 && l.unread == 0 && l.dropped == 0 && gzp_facs_watched(&l) == 1);
    sc_of(400000, sc, tx);
    CHECK(gzp_facs_find(&l, sc) && gzp_facs_find(&l, sc)->outer_len == 11);
    {
        gzp_fac_t lob;
        char id[GZ_LOCAL_ID_MAX + 8];
        gz_jw w;
        /* a lobby that is held is no factory: not found by its scope, nor by the id it would have */
        sc_of(100000 + GZP_FAC_LOBBIES_MAX + 43, sc, tx);
        CHECK(gzp_facs_find(&l, sc) == NULL);
        memset(&lob, 0, sizeof lob);
        memcpy(lob.scope, sc, 32);
        gzp_fac_id(&x, &lob, id, sizeof id);
        gz_jw_init(&w);
        CHECK(gzp_facs_one(&l, &x, &w, id) == 0);
        gz_jw_free(&w);
    }
    /* the first 44 gave their places, in the order they came; 44 is the oldest held now */
    /* Kills fact256-evict-newest */
    CHECK(l.lru_first && !memcmp(l.f[l.lru_first - 1].scope, (sc_of(100044, sc, tx), sc), 32));
    /* touching the oldest makes it the last to go: the next new lobby takes 45's place, not 44's */
    CHECK(note_terms(&l, 100044) == -1 && l.lobbies == GZP_FAC_LOBBIES_MAX);
    CHECK(note_terms(&l, 700000) == -1 && l.lobbies == GZP_FAC_LOBBIES_MAX && l.n == GZP_FAC_LOBBIES_MAX + 1);
    CHECK(note_status(&l, 100044, GZ_FUND_ST_ACKED, 1) >= 0);
    sc_of(100044, sc, tx);
    /* Kills fact256-touch-not-moved */
    CHECK(gzp_facs_find(&l, sc) && gzp_facs_find(&l, sc)->outer_len == 11 && l.lobbies == GZP_FAC_LOBBIES_MAX - 1);   /* kept its terms */
    CHECK(note_status(&l, 100045, GZ_FUND_ST_ACKED, 1) >= 0);
    sc_of(100045, sc, tx);
    CHECK(gzp_facs_find(&l, sc) && gzp_facs_find(&l, sc)->outer_len == 0);    /* let go: a factory without them */
    CHECK(gzp_facs_count(&l) == 3 && gzp_facs_watched(&l) == 3 && l.lobbies == GZP_FAC_LOBBIES_MAX - 1);
    /* a host's plan alone is a lobby too */
    {
        rec_t pl = {0};
        sc_of(300004, sc, tx);
        pl.type = GZ_FUND_REC_PLAN;
        put(&pl, 2, sc, 32);
        put32(&pl, 16, 0);
        CHECK(note(&l, &pl) == -1 && l.missed == 0 && l.lobbies == GZP_FAC_LOBBIES_MAX);
    }
    /* no lobby that is held answers to a factory's id */
    for (size_t i = 0; i < l.n; i++) {
        char id[GZ_LOCAL_ID_MAX + 8];
        gz_jw w;
        if (!l.f[i].used || l.f[i].seq) continue;
        gzp_fac_id(&x, &l.f[i], id, sizeof id);
        gz_jw_init(&w);
        CHECK(gzp_facs_one(&l, &x, &w, id) == 0);
        gz_jw_free(&w);
    }
    /* the lobbies' links hold exactly the lobbies, each once, oldest first to newest */
    {
        size_t n = 0;
        uint32_t prev = 0;
        for (uint32_t i = l.lru_first; i; prev = i, i = l.f[i - 1].lnext, n++)
            CHECK(l.f[i - 1].used && !l.f[i - 1].seq && l.f[i - 1].lprev == prev && n <= l.n);
        CHECK(n == l.lobbies && prev == l.lru_last);
    }
    /* past factories take no bounded place: thousands are held, and found */
    for (uint32_t i = 0; i < 2000; i++) CHECK(note_status(&l, 200000 + i, GZ_FUND_ST_DROPPED, 1) >= 0);
    CHECK(note_status(&l, 210000, GZ_FUND_ST_DEAD, 1) >= 0 && note_status(&l, 210001, GZ_FUND_ST_NOT_LIVE, 1) >= 0 &&
          note_status(&l, 210002, GZ_FUND_ST_FAILED, 1) >= 0);
    CHECK(gzp_facs_count(&l) == 2006 && gzp_facs_watched(&l) == 3 && !gzp_facs_incomplete(&l));
    CHECK(walk_pages(&l, &x, NULL, NULL, &hits, &inc) == 2006 && !inc);
    for (uint32_t i = 0; i < 2000; i += 97) CHECK(fac_i(&l, 200000 + i) != NULL);
    /* a past one that comes back (funded late) is watched again */
    CHECK(note_status(&l, 200000, GZ_FUND_ST_LIVE_LATE, 0) >= 0 && gzp_facs_watched(&l) == 4);
    gzp_facs_clear(&l);
}

/* A record of a factory-making type that does not read is never dropped in silence (both reviews, Low): the
 * list says it may lack a factory, with the cause, and the status never says "nothing to watch". */
static void test_unread(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    gz_jw w;
    const gz_json *o;
    uint8_t sc[32], tx[32];
    for (int k = 0; k < 6; k++) {
        rec_t r = {0};
        gzp_facs_clear(&l);
        sc_of(42, sc, tx);
        switch (k) {
        case 0:                                     /* a funding_status without its txid */
            r.type = GZ_FUND_REC_STATUS;
            put(&r, 2, sc, 32);
            put8(&r, 6, GZ_FUND_ST_LIVE);
            break;
        case 1:                                     /* a close basis with a role that is none */
            r.type = GZP_FAC_REC_CLOSE_BASIS;
            put(&r, 0, sc, 32);
            put8(&r, 2, 2);
            break;
        case 2:                                     /* a funding_status without its scope */
            r.type = GZ_FUND_REC_STATUS;
            put(&r, 4, tx, 32);
            put8(&r, 6, GZ_FUND_ST_LIVE);
            break;
        case 3:                                     /* a funding_signed that is no record */
            r.type = GZ_FUND_REC_SIGNED;
            memset(r.b, 0xff, 50);
            r.n = 50;
            break;
        case 4:                                     /* a close basis with a short scope */
            r.type = GZP_FAC_REC_CLOSE_BASIS;
            put(&r, 0, sc, 31);
            put8(&r, 2, 0);
            break;
        default:                                    /* a close basis without a role */
            r.type = GZP_FAC_REC_CLOSE_BASIS;
            put(&r, 0, sc, 32);
            break;
        }
        CHECK(note(&l, &r) == -1);
        /* Kills fact256-unread-basis-as-dropped, fact256-unread-status-as-dropped */
        CHECK(l.unread == 1 && l.missed == 0 && l.dropped == 0 && gzp_facs_incomplete(&l) == GZP_FAC_UNREAD_RECORD);
        f = status_of(&l);
        /* Kills fact256-status-incomplete-not-watch */
        CHECK(f.factories_watched == 0 && f.factories_incomplete == 1 && f.has_something_to_watch == 1);
        o = page_of(&l, &x, NULL, &w);
        CHECK(gz_json_get(o, "incomplete") && str(o, "incomplete_cause") && !strcmp(str(o, "incomplete_cause"), "unread_record"));
        CHECK(gz_json_get(o, "left_out") == NULL);
        gz_jw_free(&w);
    }
    /* gzp_facs_status only ever raises has_something_to_watch (the status call may know of other things) */
    gzp_facs_clear(&l);
    memset(&f, 0, sizeof f);
    f.has_something_to_watch = 1;
    gzp_facs_status(&l, &f);
    /* Kills fact256-status-lowers */
    CHECK(f.has_something_to_watch == 1 && f.factories_watched == 0 && !f.factories_incomplete);
    /* a lobby's terms or a host's plan that do not read make no factory: counted, nothing said */
    {
        rec_t r = {0};
        gzp_facs_clear(&l);
        r.type = GZ_REC_TERMS_RECEIVED;
        put(&r, 4, "outer-bytes", 11);
        CHECK(note(&l, &r) == -1);
        memset(&r, 0, sizeof r);
        r.type = GZ_FUND_REC_PLAN;
        put32(&r, 16, 0);
        CHECK(note(&l, &r) == -1);
        /* Kills fact256-makes-plan, fact256-unread-terms-said */
        CHECK(l.dropped == 2 && l.unread == 0 && !gzp_facs_incomplete(&l) && !status_of(&l).has_something_to_watch);
    }
    gzp_facs_clear(&l);
}

/* ---- no memory (both reviews, Low): the allocator made to fail at link time (--wrap) ---------------------- */

void *__real_realloc(void *p, size_t n);
void *__real_calloc(size_t a, size_t b);
static int fail_after = -1;        /* -1: never; n: the n-th call from now fails */
static int fail_once;              /* 1: that call alone; 0: and every one after it */

static int alloc_fails(void)
{
    if (fail_after < 0) return 0;
    if (fail_after > 0) {
        fail_after--;
        return 0;
    }
    if (fail_once) fail_after = -1;
    return 1;
}

void *__wrap_realloc(void *p, size_t n);
void *__wrap_realloc(void *p, size_t n) { return alloc_fails() ? NULL : __real_realloc(p, n); }
void *__wrap_calloc(size_t a, size_t b);
void *__wrap_calloc(size_t a, size_t b) { return alloc_fails() ? NULL : __real_calloc(a, b); }

/* ---- the salt through the program's own draw (diagnostics.md 6.3; the first CI run of #426) ----------------
 * The list read the system's randomness itself, and the clock when there was none: neither is this file's to
 * read. The draw is the program's (gzp_os_random, B20), stood in for here at link time (--wrap): the test
 * counts it and can give its bytes. tools/check-diag-io.sh (diag_check_io) holds the other half: the object
 * names no getrandom and no clock_gettime. */
void __real_gzp_os_random(uint8_t *out, size_t len);
static int draws;                  /* calls of the draw */
static size_t draw_bytes;          /* bytes asked in all */
static const uint8_t *draw_gives;  /* not NULL: the bytes the draw answers with */

void __wrap_gzp_os_random(uint8_t *out, size_t len);
void __wrap_gzp_os_random(uint8_t *out, size_t len)
{
    draws++;
    draw_bytes += len;
    if (draw_gives) memcpy(out, draw_gives, len);
    else __real_gzp_os_random(out, len);
}

static void test_salt(void)
{
    static gzp_facs_t l;
    static const uint8_t given[16] = {2, 0, 0, 0, 0, 0, 0, 0, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x99};
    static const uint8_t zero[16];
    uint64_t want[2];

    /* one draw of the salt's size when the index is first made, and what was drawn is the salt */
    draws = 0, draw_bytes = 0, draw_gives = given;
    past_factory(&l, 0);
    memcpy(want, given, sizeof want);
    /* Kills fact256-salt-not-drawn, fact256-salt-drawn-short */
    CHECK(draws == 1 && draw_bytes == sizeof l.salt);
    CHECK(l.salt[0] == (want[0] | 1) && l.salt[1] == want[1]);
    /* the index grows many times: never another draw, the salt stays */
    for (uint32_t i = 1; i < 3000; i++) past_factory(&l, i);
    /* Kills fact256-salt-drawn-again */
    CHECK(draws == 1 && l.salt[0] == (want[0] | 1) && l.salt[1] == want[1]);
    for (uint32_t i = 0; i < 3000; i += 97) CHECK(fac_i(&l, i) != NULL);
    CHECK(gzp_facs_count(&l) == 3000);
    /* a list made again draws again */
    gzp_facs_clear(&l);
    past_factory(&l, 0);
    CHECK(draws == 2 && draw_bytes == 2 * sizeof l.salt);
    gzp_facs_clear(&l);
    /* a draw of zeroes is still a salt, and is not asked for twice */
    draws = 0, draw_gives = zero;
    for (uint32_t i = 0; i < 600; i++) past_factory(&l, i);
    CHECK(draws == 1 && l.salt[0] == 1 && l.salt[1] == 0 && gzp_facs_count(&l) == 600 && fac_i(&l, 599) != NULL);
    gzp_facs_clear(&l);
    /* the real draw, when the test gives none: two lists, two salts */
    draw_gives = NULL;
    past_factory(&l, 0);
    want[0] = l.salt[0], want[1] = l.salt[1];
    gzp_facs_clear(&l);
    past_factory(&l, 0);
    CHECK(l.salt[0] != want[0] || l.salt[1] != want[1]);
    gzp_facs_clear(&l);
}

static void test_no_memory(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    int inc = 0;
    gz_jw w;
    const gz_json *o;
    /* each of the four allocations of a growth step failing in turn, at the 17th place (16 are held): with
     * every later one failing too, then that one alone (the others given) */
    for (int which = 0; which < 8; which++) {
        fail_once = which >= 4;
        gzp_facs_clear(&l);
        for (uint32_t i = 0; i < 16; i++) live_factory(&l, i, 530, 4000 + i, 1);
        CHECK(l.n == 16 && l.cap == 16 && gzp_facs_watched(&l) == 16);
        fail_after = which % 4;
        CHECK(note_terms(&l, 50) == -1);            /* a lobby's terms with no memory: no factory, nothing said */
        fail_after = -1;
        /* Kills fact256-grow-order-unchecked, fact256-grow-watched-unchecked, fact256-terms-missed */
        CHECK(l.dropped == 1 && l.missed == 0 && !gzp_facs_incomplete(&l));
        fail_after = which % 4;
        CHECK(note_status(&l, 99, GZ_FUND_ST_LIVE, 1) == -1);    /* a live factory with no memory: said */
        fail_after = -1;
        /* Kills fact256-missed-as-dropped, fact256-why-memory-unsaid */
        CHECK(l.missed == 1 && l.dropped == 1 && gzp_facs_incomplete(&l) == GZP_FAC_NO_MEMORY && fac_i(&l, 99) == NULL);
        f = status_of(&l);
        CHECK(f.factories_incomplete == 1 && f.has_something_to_watch == 1 && f.factories_watched == 16);
        /* what was held is whole: every factory found, listed and counted */
        CHECK(l.n == 16 && gzp_facs_count(&l) == 16 && gzp_facs_watched(&l) == 16);
        for (uint32_t i = 0; i < 16; i++) CHECK(fac_i(&l, i) != NULL && gzp_fac_watched(fac_i(&l, i)));
        CHECK(walk_pages(&l, &x, "watched", NULL, &hits, &inc) == 16 && inc == 1);
        o = page_of(&l, &x, NULL, &w);
        /* Kills fact256-why-name-memory */
        CHECK(str(o, "incomplete_cause") && !strcmp(str(o, "incomplete_cause"), "no_memory"));
        gz_jw_free(&w);
        /* with every held factory ended, still never "nothing to watch": the one not held may be live */
        for (uint32_t i = 0; i < 16; i++) CHECK(note_ended_i(&l, i, GZ_XE_END_PAID_AT_END_DATE) >= 0);
        f = status_of(&l);
        CHECK(f.factories_watched == 0 && f.factories_incomplete == 1 && f.has_something_to_watch == 1);
        /* memory back: the same factory's next record is held and watched; the miss stays said until a start */
        CHECK(note_status(&l, 99, GZ_FUND_ST_LIVE, 1) >= 0 && fac_i(&l, 99) != NULL && gzp_facs_watched(&l) == 1);
        CHECK(gzp_facs_incomplete(&l) == GZP_FAC_NO_MEMORY);
        for (uint32_t i = 100; i < 200; i++) live_factory(&l, i, 530, 4000 + i, 1);
        CHECK(gzp_facs_watched(&l) == 101 && gzp_facs_count(&l) == 117);
        for (uint32_t i = 100; i < 200; i++) CHECK(fac_i(&l, i) != NULL);
    }
    /* no memory for the line between listed and left out: every watched one is listed (more, never fewer) */
    gzp_facs_clear(&l);
    for (uint32_t i = 0; i < GZP_FAC_WATCHED_MAX + 3; i++) live_factory(&l, i, 530, 4000 + i, 1);
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, &inc) == GZP_FAC_WATCHED_MAX && inc == 1);
    {
        gzp_fac_cut_t cut;
        fail_after = 0;
        /* Kills fact256-cut-no-memory-unchecked */
        gzp_facs_cut(&l, &cut);
        fail_after = -1;
        CHECK(!cut.on);
        for (uint32_t i = 0; i < GZP_FAC_WATCHED_MAX + 3; i++) CHECK(gzp_fac_listed(fac_i(&l, i), &cut));
        CHECK(gzp_facs_incomplete(&l) == GZP_FAC_WATCHED_BOUND && gzp_facs_left_out(&l) == 3);   /* still said */
    }
    /* several causes at once: the first that holds is said, the most serious first */
    {
        rec_t r = {0};
        uint8_t sc[32], tx[32];
        sc_of(77, sc, tx);
        r.type = GZ_FUND_REC_STATUS;
        put(&r, 2, sc, 32);
        /* Kills fact256-why-order */
        CHECK(note(&l, &r) == -1 && gzp_facs_incomplete(&l) == GZP_FAC_UNREAD_RECORD);    /* over the bound, and unread */
        fail_once = 0;
        fail_after = 0;
        while (note_status(&l, 5000000 + (uint32_t)l.n, GZ_FUND_ST_LIVE, 1) >= 0 && l.n < 100000) {}
        fail_after = -1;
        CHECK(l.missed == 1 && gzp_facs_incomplete(&l) == GZP_FAC_NO_MEMORY);
        o = page_of(&l, &x, "watched", &w);
        CHECK(str(o, "incomplete_cause") && !strcmp(str(o, "incomplete_cause"), "no_memory") && num(o, "left_out") > 0);
        gz_jw_free(&w);
    }
    gzp_facs_clear(&l);
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

/* 5,000 past factories and 3 live ones: the status decision and the watched list do not walk or decode the
 * past. The times are printed, never asserted (a loaded machine, a checked build): what is asserted is the
 * work. */
static void test_many_past(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    double t0, t_build, t_status, t_watched, t_first;
    const int ROUNDS = 100;
    gzp_facs_clear(&l);
    t0 = now_ms();
    for (uint32_t i = 0; i < 5000; i++) {
        past_factory(&l, i);
        if (i == 10 || i == 2500 || i == 4990) {
            note_terms(&l, 900000 + i);
            CHECK(note_status(&l, 900000 + i, GZ_FUND_ST_ACKED, 1) >= 0);
            CHECK(note_status(&l, 900000 + i, GZ_FUND_ST_LIVE, 0) >= 0);
        }
    }
    t_build = now_ms() - t0;
    CHECK(gzp_facs_count(&l) == 5003 && gzp_facs_watched(&l) == 3);
    t0 = now_ms();
    for (int k = 0; k < ROUNDS; k++) {
        f = status_of(&l);
        CHECK(f.factories_watched == 3 && f.has_something_to_watch == 1);
    }
    t_status = (now_ms() - t0) / ROUNDS;
    t0 = now_ms();
    for (int k = 0; k < ROUNDS; k++) CHECK(walk_pages(&l, &x, "watched", NULL, &hits, NULL) == 3);
    t_watched = (now_ms() - t0) / ROUNDS;
    t0 = now_ms();
    for (int k = 0; k < ROUNDS; k++) {
        gz_jw w;
        const char *bad = NULL;
        gz_jw_init(&w);
        CHECK(gzp_facs_page(&l, &x, &w, NULL, 0, NULL, &bad) == 200);
        gz_jw_free(&w);
    }
    t_first = (now_ms() - t0) / ROUNDS;
    printf("5,000 past and 3 live factories: ledger built from 20,009 records in %.1f ms; the status decision "
           "%.5f ms a call; the watched list %.4f ms a call; the first page of all (50 rows) %.4f ms a call\n",
           t_build, t_status, t_watched, t_first);
    gzp_facs_clear(&l);
}

/* HH-23d. The slow start. A host makes a member gather past scopes so that the next start of its program is
 * slow: before the index, each new scope walked every scope held, and 100,000 past scopes took two minutes to
 * rebuild (the second review of #426). Now a record costs the same however long the past is: the scopes the
 * index compares are counted and bounded per record, with 256 lobbies standing (their eviction walked the
 * whole list too), and the live factory is found, watched and alone in the watched listing. `n` past scopes;
 * the time is printed. */
static void test_slow_start(uint32_t n)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    uint64_t records = 0;
    double t0, t_build;
    gzp_facs_clear(&l);
    t0 = now_ms();
    for (uint32_t i = 0; i < GZP_FAC_LOBBIES_MAX; i++) note_terms(&l, 3000000 + i), records++;
    for (uint32_t i = 0; i < n; i++) {
        past_factory(&l, i);
        records += 4;
        if (i % 1000 == 0) note_terms(&l, 4000000 + i), records++;     /* lobbies come and go meanwhile */
        if (l.probes > 3 * records + 1000) break;                      /* a walk of the past: seen at once */
        if (i == n / 2) {
            for (const rec_t *const *r = (const rec_t *const[]){&M_TERMS, &M_ACK, &M_BASIS, &M_LIVE, NULL}; *r; r++) note(&l, *r);
            records += 4;
        }
    }
    t_build = now_ms() - t0;
    printf("%u past scopes and one live factory, 256 lobbies standing: ledger built from %llu records in %.0f ms; "
           "%llu scopes compared (%.2f a record)\n", (unsigned)n, (unsigned long long)records, t_build,
           (unsigned long long)l.probes, (double)l.probes / (double)records);
    /* the work, not the clock: a walk of the past would compare n / 2 scopes a record */
    /* Kills fact256-index-unsalted-constant */
    CHECK(l.probes <= 3 * records);
    /* the lobbies stand at their bound, less the one the last past factory came from */
    CHECK(gzp_facs_count(&l) == (size_t)n + 1 && l.missed == 0 && l.unread == 0);
    CHECK(l.lobbies == GZP_FAC_LOBBIES_MAX - 1 && l.n >= (size_t)n + 1 && l.n <= (size_t)n + 1 + 2 * GZP_FAC_LOBBIES_MAX);
    CHECK(gzp_facs_find(&l, SC_M) != NULL && gzp_facs_watched(&l) == 1 && !gzp_facs_incomplete(&l));
    f = status_of(&l);
    CHECK(f.factories_watched == 1 && f.has_something_to_watch == 1 && !f.factories_incomplete);
    CHECK(walk_pages(&l, &x, "watched", "fac_m7k2", &hits, NULL) == 1 && hits == 1);
    for (uint32_t i = 0; i < n; i += n / 50 + 1) CHECK(fac_i(&l, i) != NULL && !gzp_fac_watched(fac_i(&l, i)));
    /* the index does not depend on its salt: another run's salt gives the same list */
    {
        uint64_t s0 = l.salt[0], s1 = l.salt[1];
        gzp_facs_clear(&l);
        for (uint32_t i = 0; i < 300; i++) past_factory(&l, i);
        CHECK(l.salt[0] != 0 && (l.salt[0] != s0 || l.salt[1] != s1));
        for (uint32_t i = 0; i < 300; i++) CHECK(fac_i(&l, i) != NULL);
        CHECK(fac_i(&l, 300) == NULL && gzp_facs_count(&l) == 300);
    }
    gzp_facs_clear(&l);
}

int main(int argc, char **argv)
{
    make();
    if (argc > 2 && !strcmp(argv[1], "slow-start")) {
        /* the measurement alone, any size: test_program_factories slow-start 100000 */
        test_slow_start((uint32_t)strtoul(argv[2], NULL, 10));
        printf(failures ? "FAILED\n" : "ok\n");
        return failures != 0;
    }
    test_member();
    test_host_and_restart();
    test_over_256();
    test_watch_rule();
    test_watch_end();
    test_duty_rule();
    test_duty_end();
    test_bound();
    test_lobbies();
    test_index();
    test_salt();
    test_unread();
    test_no_memory();
    test_many_past();
    test_slow_start(100000);
    gz_json_free(&DOC);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

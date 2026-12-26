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
#include "gazpacho/funding.h"
#include "gazpacho/lobby.h"
#include "gazpacho/view.h"
#include "factories.h"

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
    CHECK(note(&l, &OTHER) == -1 && note(&l, &BAD) == -1 && l.dropped == 1);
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
    CHECK(it && it->len == 1 && str(o, "next_cursor") && !strcmp(str(o, "next_cursor"), "fac_h9q1"));
    if (it && it->len == 1) CHECK(!strcmp(str(at(it, 0), "state"), first[0]));
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, "fac_h9q1", 1, NULL, &bad) == 200);
    o = parse(&w);
    it = gz_json_get(o, "items");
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
    CHECK(!f.has_something_to_watch && f.factories_watched == 0 && !f.factories_incomplete);   /* true: nothing */
    /* the member's real factory, past the old limit: acked, then live */
    for (const rec_t *const *r = (const rec_t *const[]){&M_TERMS, &M_ACK, &M_BASIS, &M_LIVE, NULL}; *r; r++) note(&l, *r);
    for (uint32_t i = 300; i < 340; i++) past_factory(&l, i);
    CHECK(gzp_facs_find(&l, SC_M) != NULL);
    CHECK(gzp_facs_count(&l) == 341);
    CHECK(gzp_facs_watched(&l) == 1 && !gzp_facs_incomplete(&l) && l.missed == 0 && l.dropped == 0);
    f = status_of(&l);
    CHECK(f.has_something_to_watch == 1 && f.factories_watched == 1 && !f.factories_incomplete);
    /* the list: every factory once, the live one among them; and alone in the watched ones */
    CHECK(walk_pages(&l, &x, NULL, "fac_m7k2", &hits, &inc) == 341 && hits == 1 && !inc);
    CHECK(walk_pages(&l, &x, "all", "fac_m7k2", &hits, NULL) == 341 && hits == 1);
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
        CHECK(gzp_facs_page(&l, &x, &w, NULL, 0, "live", &bad) == 400 && bad && !strcmp(bad, "show"));
        gz_jw_free(&w);
        /* the watched page's cursor: with two watched factories and a page of one, the second page has the other */
        CHECK(note_status(&l, 7, GZ_FUND_ST_LIVE_LATE, 0) >= 0);   /* a dropped one funded after all */
        CHECK(gzp_facs_watched(&l) == 2);
        gz_jw_init(&w);
        CHECK(gzp_facs_page(&l, &x, &w, NULL, 1, "watched", &bad) == 200);
        o = parse(&w);
        CHECK(gz_json_get(o, "items")->len == 1 && !strcmp(str(at(gz_json_get(o, "items"), 0), "id"), "fac_m7k2"));
        CHECK(str(o, "next_cursor") && !strcmp(str(o, "next_cursor"), "fac_m7k2"));
        gz_jw_free(&w);
        gz_jw_init(&w);
        CHECK(gzp_facs_page(&l, &x, &w, "fac_m7k2", 1, "watched", &bad) == 200);
        o = parse(&w);
        CHECK(gz_json_get(o, "items")->len == 1 && is_null(o, "next_cursor"));
        CHECK(!strcmp(str(at(gz_json_get(o, "items"), 0), "state"), "live"));
        gz_jw_free(&w);
        CHECK(note_status(&l, 7, GZ_FUND_ST_DEAD, 0) >= 0);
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
    CHECK(l.n == 0 && l.f == NULL && l.order == NULL && l.watched == 0);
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
            CHECK(gzp_fac_watched(&f) == by_word);
        }
}

/* The two bounds that remain (factories.h). Lobbies that never became a factory give their place when 256 of
 * them are held, and take no factory's. Watched factories are bounded far above real use; past ones never
 * count; one more than the bound is not held, and that is said until the ledger is rebuilt. */
static void test_bounds(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    int inc = 0;
    const uint32_t W = GZP_FAC_WATCHED_MAX;
    gzp_facs_clear(&l);
    /* a factory older than every lobby below: the least recently touched place of all, and never the one let go */
    note_terms(&l, 400000);
    CHECK(note_status(&l, 400000, GZ_FUND_ST_ACKED, 1) >= 0 && l.lobbies == 0);
    /* lobbies alone: bounded, never listed, never counted */
    for (uint32_t i = 0; i < GZP_FAC_LOBBIES_MAX + 44; i++) CHECK(note_terms(&l, 100000 + i) == -1);
    CHECK(l.lobbies == GZP_FAC_LOBBIES_MAX && l.n == GZP_FAC_LOBBIES_MAX + 1 && gzp_facs_count(&l) == 1);
    CHECK(l.missed == 0 && l.dropped == 0 && gzp_facs_watched(&l) == 1);
    {
        uint8_t sc[32], tx[32];
        gzp_fac_t lob;
        char id[GZ_LOCAL_ID_MAX + 8];
        gz_jw w;
        sc_of(400000, sc, tx);
        CHECK(gzp_facs_find(&l, sc) && gzp_facs_find(&l, sc)->outer_len == 11);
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
    CHECK(note_status(&l, 400000, GZ_FUND_ST_DEAD, 0) >= 0 && gzp_facs_watched(&l) == 0);
    CHECK(!status_of(&l).has_something_to_watch);
    /* the newest lobby becomes a factory with its terms; the oldest, let go, becomes one without them: both
     * are listed and watched */
    CHECK(note_status(&l, 100000 + GZP_FAC_LOBBIES_MAX + 43, GZ_FUND_ST_ACKED, 1) >= 0);
    CHECK(l.lobbies == GZP_FAC_LOBBIES_MAX - 1);
    CHECK(note_status(&l, 100000, GZ_FUND_ST_ACKED, 1) >= 0);
    CHECK(gzp_facs_count(&l) == 3 && gzp_facs_watched(&l) == 2 && l.lobbies == GZP_FAC_LOBBIES_MAX - 1);
    {
        uint8_t sc[32], tx[32];
        sc_of(100000 + GZP_FAC_LOBBIES_MAX + 43, sc, tx);
        CHECK(gzp_facs_find(&l, sc) && gzp_facs_find(&l, sc)->outer_len == 11);
        sc_of(100000, sc, tx);
        CHECK(gzp_facs_find(&l, sc) && gzp_facs_find(&l, sc)->outer_len == 0);
    }
    /* watched factories up to the bound: all held */
    for (uint32_t i = 2; i < W; i++) CHECK(note_status(&l, i, GZ_FUND_ST_ACKED, 1) >= 0);
    CHECK(gzp_facs_watched(&l) == W && gzp_facs_count(&l) == W + 1 && !gzp_facs_incomplete(&l));
    /* no lobby that is held answers to a factory's id, wherever its place is among the factories' */
    for (size_t i = 0; i < l.n; i++) {
        char id[GZ_LOCAL_ID_MAX + 8];
        gz_jw w;
        if (!l.f[i].used || l.f[i].seq) continue;
        gzp_fac_id(&x, &l.f[i], id, sizeof id);
        gz_jw_init(&w);
        CHECK(gzp_facs_one(&l, &x, &w, id) == 0);
        gz_jw_free(&w);
    }
    /* past factories take no watched place: thousands more are held at the bound */
    for (uint32_t i = 0; i < 2000; i++) CHECK(note_status(&l, 200000 + i, GZ_FUND_ST_DROPPED, 1) >= 0);
    CHECK(note_status(&l, 210000, GZ_FUND_ST_DEAD, 1) >= 0 && note_status(&l, 210001, GZ_FUND_ST_NOT_LIVE, 1) >= 0 &&
          note_status(&l, 210002, GZ_FUND_ST_FAILED, 1) >= 0);
    CHECK(gzp_facs_count(&l) == W + 2004 && gzp_facs_watched(&l) == W && !gzp_facs_incomplete(&l));
    CHECK(walk_pages(&l, &x, NULL, NULL, &hits, &inc) == W + 2004 && !inc);
    /* a record of a factory already held is always taken, at the bound too */
    CHECK(note_status(&l, 5, GZ_FUND_ST_LIVE, 0) >= 0 && gzp_facs_watched(&l) == W);
    /* one more watched factory: no room, and it is said, in the status and in the list */
    CHECK(note_status(&l, 300000, GZ_FUND_ST_ACKED, 1) == -1);
    CHECK(l.missed == 1 && gzp_facs_incomplete(&l) && gzp_facs_count(&l) == W + 2004);
    f = status_of(&l);
    CHECK(f.factories_incomplete == 1 && f.has_something_to_watch == 1 && f.factories_watched == (int)W);
    CHECK(walk_pages(&l, &x, "watched", NULL, &hits, &inc) == W && inc == 1);
    /* a close basis or a signed funding of a new scope asks for a watched place too */
    {
        rec_t b = {0}, s = {0};
        uint8_t sc[32], tx[32], op[36] = {0};
        sc_of(300001, sc, tx);
        b.type = GZP_FAC_REC_CLOSE_BASIS;
        put(&b, 0, sc, 32);
        put8(&b, 2, 0);
        put(&b, 4, op, 36);
        CHECK(note(&l, &b) == -1);
        s.type = GZ_FUND_REC_SIGNED;
        put(&s, 2, sc, 32);
        put(&s, 4, tx, 32);
        put8(&s, 6, GZ_FUND_ST_DEAD);   /* one byte that reads as "dead" in a funding_status: this is not one */
        CHECK(note(&l, &s) == -1);
        CHECK(l.missed == 3 && gzp_facs_find(&l, sc) == NULL);
    }
    /* its lobby's terms and a host's plan alone are no factory: taken as a lobby, nothing missed */
    {
        rec_t pl = {0};
        uint8_t sc[32], tx[32];
        CHECK(l.lobbies == GZP_FAC_LOBBIES_MAX - 1);
        CHECK(note_terms(&l, 300002) == -1 && l.missed == 3 && l.lobbies == GZP_FAC_LOBBIES_MAX);
        sc_of(300004, sc, tx);
        pl.type = GZ_FUND_REC_PLAN;
        put(&pl, 2, sc, 32);
        put32(&pl, 16, 0);
        CHECK(note(&l, &pl) == -1 && l.missed == 3 && l.lobbies == GZP_FAC_LOBBIES_MAX);   /* the oldest gave its place */
        /* the lobby that is held asks for a watched place like any other when it is signed: none, and said */
        CHECK(note_status(&l, 300002, GZ_FUND_ST_ACKED, 1) == -1 && l.missed == 4 && l.lobbies == GZP_FAC_LOBBIES_MAX);
        sc_of(300002, sc, tx);
        CHECK(gzp_facs_find(&l, sc) == NULL);
    }
    /* a watched one ends: there is room again, the next is held; what was missed stays said until a rebuild */
    CHECK(note_status(&l, 5, GZ_FUND_ST_DEAD, 0) >= 0 && gzp_facs_watched(&l) == W - 1);
    CHECK(note_status(&l, 300003, GZ_FUND_ST_ACKED, 1) >= 0 && gzp_facs_watched(&l) == W);
    CHECK(gzp_facs_incomplete(&l) && status_of(&l).factories_incomplete == 1);
    /* a past one that comes back (funded late) is counted again, above the bound if it must: it is held */
    CHECK(note_status(&l, 200000, GZ_FUND_ST_LIVE_LATE, 0) >= 0 && gzp_facs_watched(&l) == W + 1);
    /* with every watched one gone, an incomplete ledger still never says "nothing to watch" */
    for (uint32_t i = 0; i < W; i++) note_status(&l, i, GZ_FUND_ST_DEAD, 0);
    note_status(&l, 100000, GZ_FUND_ST_DEAD, 0);
    note_status(&l, 100000 + GZP_FAC_LOBBIES_MAX + 43, GZ_FUND_ST_DEAD, 0);
    note_status(&l, 300003, GZ_FUND_ST_DEAD, 0);
    note_status(&l, 200000, GZ_FUND_ST_DEAD, 0);
    f = status_of(&l);
    CHECK(gzp_facs_watched(&l) == 0 && f.factories_watched == 0 && f.factories_incomplete == 1 &&
          f.has_something_to_watch == 1);
    /* gzp_facs_status only ever raises has_something_to_watch */
    gzp_facs_clear(&l);
    CHECK(!gzp_facs_incomplete(&l));
    memset(&f, 0, sizeof f);
    f.has_something_to_watch = 1;
    gzp_facs_status(&l, &f);
    CHECK(f.has_something_to_watch == 1 && f.factories_watched == 0 && !f.factories_incomplete);
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

/* 5,000 past factories and 3 live ones: the status decision and the watched list do not walk or decode the
 * past. The times are printed; the bounds asserted are loose (a loaded machine, a checked build). */
static void test_many_past(void)
{
    static gzp_facs_t l;
    gzp_fac_ctx_t x = ctx();
    gz_api_status_facts f;
    size_t hits;
    double t0, t_build, t_status, t_watched, t_first;
    const int ROUNDS = 1000;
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
    /* Measured 2026-12-26, Release: 0.0002, 0.06 and 0.4 ms a call, 105 ms to build; under valgrind 0.011, 2.4
     * and 20 ms, 4.2 s. The limits leave room for a slow, checked build on a loaded machine. */
    CHECK(t_status < 1.0);       /* a count read, not a walk */
    CHECK(t_watched < 250.0);
    CHECK(t_first < 500.0);
    CHECK(t_build < 60000.0);
    gzp_facs_clear(&l);
}

int main(void)
{
    make();
    test_member();
    test_host_and_restart();
    test_over_256();
    test_watch_rule();
    test_bounds();
    test_many_past();
    gz_json_free(&DOC);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

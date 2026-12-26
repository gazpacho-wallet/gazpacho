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
    CHECK(gzp_facs_page(&l, &x, &w, NULL, 0, &bad) == 200);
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
    CHECK(gzp_facs_page(&l, &x, &w, NULL, 1, &bad) == 200);
    o = parse(&w);
    it = gz_json_get(o, "items");
    CHECK(it && it->len == 1 && str(o, "next_cursor") && !strcmp(str(o, "next_cursor"), "fac_h9q1"));
    if (it && it->len == 1) CHECK(!strcmp(str(at(it, 0), "state"), first[0]));
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, "fac_h9q1", 1, &bad) == 200);
    o = parse(&w);
    it = gz_json_get(o, "items");
    CHECK(it && it->len == 1 && is_null(o, "next_cursor"));
    if (it && it->len == 1) CHECK(!strcmp(str(at(it, 0), "id"), "fac_m7k2") && !strcmp(str(at(it, 0), "state"), first[1]));
    gz_jw_reset(&w);
    CHECK(gzp_facs_page(&l, &x, &w, "fac_gone", 1, &bad) == 400 && bad && !strcmp(bad, "cursor"));
    CHECK(gzp_facs_page(&l, &x, &w, NULL, 201, &bad) == 400 && !strcmp(bad, "limit"));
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

int main(void)
{
    make();
    test_member();
    test_host_and_restart();
    gz_json_free(&DOC);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

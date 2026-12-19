/* SPDX-License-Identifier: MIT */
/* The activity ledger as the program serves it (program/activity.c; local-api.md 19): entries noted from
 * records as the journal gives them, GET /activity's page (show, cursor, limit; newest first) and
 * GET /activity/{id} with its saved copy: the terms byte for byte as the entry holds them, the fit with both
 * numbers, the conditions, and a spend's txid, amount, fee and destination. A list rebuilt from the same
 * records is the same list; a record that does not read is counted and never shown; the same number twice is
 * one entry. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/envelope.h"
#include "gazpacho/node.h"
#include "gazpacho/terms.h"
#include "gazpacho/view.h"
#include "activity.h"
#include "../lobby/lobby_test.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static uint8_t REC[16][8192];
static size_t RLEN[16];

/* An entry record as the node writes it (core/node/activity.c), facts given already in order. */
static size_t entry(int slot, uint64_t num, uint64_t at_ms, uint8_t kind, uint8_t who, uint8_t rule, const char *lobby,
                    const uint8_t *facts, size_t nf, const uint8_t *outer, size_t on, const uint8_t *current, size_t cn,
                    const uint8_t *cond, size_t cl)
{
    uint8_t v[8], *b = REC[slot];
    size_t at = 0, cap = sizeof REC[0];
    gz_put_u64(v, num);
    gz_rec_put(b, cap, &at, GZ_ACTF_NUMBER, v, 8);
    gz_put_u64(v, at_ms);
    gz_rec_put(b, cap, &at, GZ_ACTF_AT, v, 8);
    gz_rec_put(b, cap, &at, GZ_ACTF_KIND, &kind, 1);
    gz_rec_put(b, cap, &at, GZ_ACTF_WHO, &who, 1);
    if (rule) gz_rec_put(b, cap, &at, GZ_ACTF_RULE, &rule, 1);
    if (lobby) gz_rec_put(b, cap, &at, GZ_ACTF_LOBBY, (const uint8_t *)lobby, strlen(lobby));
    gz_put_u64(v, num * 77);
    gz_rec_put(b, cap, &at, GZ_ACTF_KEY, v, 8);
    if (nf) gz_rec_put(b, cap, &at, GZ_ACTF_FACTS, facts, nf);
    if (on) gz_rec_put(b, cap, &at, GZ_ACTF_OUTER, outer, on);
    if (cn) gz_rec_put(b, cap, &at, GZ_ACTF_CURRENT, current, cn);
    if (cl) gz_rec_put(b, cap, &at, GZ_ACTF_CONDITIONS, cond, cl);
    RLEN[slot] = at;
    return at;
}

static int note(gzp_activity_t *l, int slot)
{
    gz_record_t r = {GZ_RECORD_ACTIVITY, {REC[slot], RLEN[slot]}};
    return gzp_activity_note(l, &r);
}

static gz_jw PW, OW;

static char *page(const gzp_activity_t *l, const char *show, const char *cursor, int64_t limit, int *code)
{
    const char *bad = NULL;
    gz_jw_free(&PW);
    gz_jw_init(&PW);
    *code = gzp_activity_page(l, &PW, show, cursor, limit, &bad);
    gz_jw_bytes(&PW, "", 1);
    return PW.buf ? PW.buf : (char *)"";
}

static char *one(const gzp_activity_t *l, const char *id, int *found)
{
    gz_jw_free(&OW);
    gz_jw_init(&OW);
    *found = gzp_activity_one(l, &OW, id);
    gz_jw_bytes(&OW, "", 1);
    return OW.buf ? OW.buf : (char *)"";
}

static int has(const char *s, const char *what) { return strstr(s, what) != NULL; }

/* 1 if `a` comes before `b` in s (both present). */
static int before(const char *s, const char *a, const char *b)
{
    const char *x = strstr(s, a), *y = strstr(s, b);
    return x && y && x < y;
}

int main(void)
{
    gzp_activity_t l;
    uint8_t outer[512], current[128], f[128], cond[27];
    size_t on = lt_unhex(LT_T1, outer, sizeof outer), cn = lt_unhex(LT_T2, current, sizeof current), nf;
    int code, found;
    char *s;
    memset(&l, 0, sizeof l);
    CHECK(on > 0 && cn > 0);
    /* 1: joined (you), its terms and conditions saved. */
    memset(cond, 0, sizeof cond);
    gz_put_u64(cond + 3, 200000);             /* min_channel_sat (LOBBY_JOIN's encoding) */
    cond[24] = 3;                             /* min_members 3 */
    nf = 0;
    {
        uint8_t v4[4] = {0, 0, 0, 7};
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_COND_VERSION, v4, 4);
    }
    entry(0, 1, 1794426000000ull, GZ_ACT_JOINED, GZ_WHO_YOU, 0, "lob_b19d", f, nf, outer, on, current, cn, cond, 27);
    /* 2: refused by the app under my conditions, both numbers. */
    {
        uint8_t fit[18] = {GZ_VFIT_DOES_NOT_FIT, GZ_TT_CHANNEL}, v4[4] = {0, 0, 0, 7};
        gz_put_u64(fit + 2, 200000);
        gz_put_u64(fit + 10, 100000);
        nf = 0;
        uint8_t none = 0;   /* nothing signed in this lobby, as the core computed it */
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_FIT, fit, 18);
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_COND_VERSION, v4, 4);
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_SIGNED_ANY, &none, 1);
    }
    entry(1, 2, 1794426060000ull, GZ_ACT_REFUSED, GZ_WHO_THE_APP, GZ_RULE_MY_CONDITIONS, "lob_b19d", f, nf, outer, on,
          current, cn, cond, 27);
    /* 3: the host's funding, by the app under automatic host funding: txid, amount, fee, rate. */
    {
        uint8_t txid[32], v8[8];
        for (int i = 0; i < 32; i++) txid[i] = (uint8_t)i;   /* shown reversed: 1f1e...00 */
        nf = 0;
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_TXID, txid, 32);
        gz_put_u64(v8, 802811);
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_AMOUNT, v8, 8);
        gz_put_u64(v8, 23);
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_FEE, v8, 8);
        gz_put_u64(v8, 100);
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_FEERATE, v8, 8);
    }
    entry(2, 3, 1794426120000ull, GZ_ACT_FUNDED, GZ_WHO_THE_APP, GZ_RULE_HOST_FUNDING_AUTO, "lob_h001", f, nf, NULL, 0,
          NULL, 0, NULL, 0);
    /* 4: paused, by you, no lobby. */
    entry(3, 4, 1794426180000ull, GZ_ACT_PAUSED, GZ_WHO_YOU, 0, NULL, NULL, 0, NULL, 0, NULL, 0, NULL, 0);
    /* Damaged: a kind out of range; and a who of 0. */
    entry(4, 5, 1794426190000ull, GZ_ACT_MAX + 1, GZ_WHO_YOU, 0, NULL, NULL, 0, NULL, 0, NULL, 0, NULL, 0);
    entry(5, 6, 1794426190000ull, GZ_ACT_LEFT, 0, 0, NULL, NULL, 0, NULL, 0, NULL, 0, NULL, 0);

    CHECK(note(&l, 0) == 1 && note(&l, 2) == 1 && note(&l, 1) == 1 && note(&l, 3) == 1);   /* out of order: kept in order */
    CHECK(note(&l, 4) == -1 && note(&l, 5) == -1 && l.dropped == 2 && l.n == 4);
    CHECK(note(&l, 1) == 0 && l.n == 4);                                              /* the same entry twice: one */
    {
        gz_record_t other = {GZ_RECORD_PAUSE, {REC[0], RLEN[0]}};
        CHECK(gzp_activity_note(&l, &other) == 0 && l.n == 4);
    }

    /* The page: newest first, every field of the list. */
    s = page(&l, NULL, NULL, 0, &code);
    CHECK(code == 200 && before(s, "\"act_4\"", "\"act_3\"") && before(s, "\"act_3\"", "\"act_2\"") &&
          before(s, "\"act_2\"", "\"act_1\"") && has(s, "\"next_cursor\":null"));
    CHECK(has(s, "{\"id\":\"act_2\",\"at\":1794426060,\"kind\":\"refused\",\"lobby_id\":\"lob_b19d\",\"factory_id\":null,"
                 "\"who_decided\":\"the_app\",\"rule\":{\"code\":\"my_conditions\",\"params\":{\"conditions_version\":7}},"
                 "\"params\":{\"failures\":[{\"condition\":\"min_channel_sat\",\"yours\":200000,\"offered\":100000}],"
                 "\"nothing_signed\":true},\"has_saved_copy\":true}"));
    CHECK(has(s, "\"kind\":\"funded\"") &&
          has(s, "\"txid\":\"1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100\",\"amount_sat\":802811,"
                 "\"fee_sat\":23,\"feerate_sat_per_kvb\":100"));
    CHECK(has(s, "{\"id\":\"act_4\",\"at\":1794426180,\"kind\":\"paused\",\"lobby_id\":null,\"factory_id\":null,"
                 "\"who_decided\":\"you\",\"rule\":null,\"params\":{},\"has_saved_copy\":false}"));
    /* Filters: by the app alone; refusals; payments (none before 1.0.0); a value not understood: 400. */
    s = page(&l, "by_app", NULL, 0, &code);
    CHECK(code == 200 && has(s, "\"act_3\"") && has(s, "\"act_2\"") && !has(s, "\"act_1\"") && !has(s, "\"act_4\""));
    s = page(&l, "refusals", NULL, 0, &code);
    CHECK(code == 200 && has(s, "\"act_2\"") && !has(s, "\"act_3\"") && !has(s, "\"act_1\""));
    s = page(&l, "payments", NULL, 0, &code);
    CHECK(code == 200 && has(s, "\"items\":[]"));
    (void)page(&l, "everything", NULL, 0, &code);
    CHECK(code == 400);
    (void)page(&l, NULL, "act_x", 0, &code);
    CHECK(code == 400);
    (void)page(&l, NULL, NULL, GZP_ACT_PAGE_MAX + 1, &code);
    CHECK(code == 400);
    /* Pages of two: the cursor goes on below the last id, to the end. */
    s = page(&l, NULL, NULL, 2, &code);
    CHECK(code == 200 && has(s, "\"act_4\"") && has(s, "\"act_3\"") && !has(s, "\"act_2\"") &&
          has(s, "\"next_cursor\":\"act_3\""));
    s = page(&l, NULL, "act_3", 2, &code);
    CHECK(code == 200 && has(s, "\"act_2\"") && has(s, "\"act_1\"") && !has(s, "\"act_3\"") && has(s, "\"next_cursor\":null"));

    /* One entry with its saved copy: the terms as joined, the conditions; never rebuilt from anything else. */
    s = one(&l, "act_1", &found);
    CHECK(found && has(s, "\"saved_copy\":{\"saved_at\":1794426000,\"terms\":{") && has(s, "\"conditions\":{") &&
          has(s, "\"min_members\":3"));
    s = one(&l, "act_2", &found);
    CHECK(found && has(s, "\"fit\":{\"class\":\"does_not_fit\"") && has(s, "\"yours\":200000"));
    s = one(&l, "act_3", &found);
    CHECK(found && has(s, "\"saved_copy\":{\"saved_at\":1794426120,\"spend\":{\"txid\":\"1f1e") &&
          has(s, "\"amount_sat\":802811,\"fee_sat\":23,\"feerate_sat_per_kvb\":100,\"destination\":\"factory\"}"));
    s = one(&l, "act_4", &found);
    CHECK(found && has(s, "\"saved_copy\":null"));
    (void)one(&l, "act_9", &found);
    CHECK(!found);
    (void)one(&l, "act_01", &found);
    CHECK(!found);
    (void)one(&l, "lob_b19d", &found);
    CHECK(!found);

    /* A page's cursor only when an older entry is shown on the next page (second review of #186, N2). */
    s = page(&l, "refusals", NULL, 1, &code);
    CHECK(code == 200 && has(s, "\"act_2\"") && has(s, "\"next_cursor\":null"));
    s = page(&l, "by_app", NULL, 1, &code);
    CHECK(code == 200 && has(s, "\"act_3\"") && !has(s, "\"act_2\"") && has(s, "\"next_cursor\":\"act_3\""));
    s = page(&l, "by_app", "act_3", 1, &code);
    CHECK(code == 200 && has(s, "\"act_2\"") && has(s, "\"next_cursor\":null"));
    /* nothing_signed as the core computed it: unknown is null, something signed is false (L1). */
    {
        gz_jw w;
        uint8_t one = 1;
        nf = 0;
        entry(7, 9, 1794426200000ull, GZ_ACT_REFUSED, GZ_WHO_THE_APP, GZ_RULE_MY_CONDITIONS, "lob_b19d", NULL, 0, NULL, 0,
              NULL, 0, NULL, 0);
        gz_jw_init(&w);
        CHECK(gzp_activity_json(&w, REC[7], RLEN[7], 0));
        gz_jw_bytes(&w, "", 1);
        CHECK(w.buf && has(w.buf, "\"nothing_signed\":null") && has(w.buf, "\"has_saved_copy\":false"));
        gz_jw_free(&w);
        gz_rec_put(f, sizeof f, &nf, GZ_ACTX_SIGNED_ANY, &one, 1);
        entry(7, 9, 1794426200000ull, GZ_ACT_REFUSED, GZ_WHO_THE_APP, GZ_RULE_MY_CONDITIONS, "lob_b19d", f, nf, NULL, 0,
              NULL, 0, NULL, 0);
        gz_jw_init(&w);
        CHECK(gzp_activity_json(&w, REC[7], RLEN[7], 0));
        gz_jw_bytes(&w, "", 1);
        CHECK(w.buf && has(w.buf, "\"nothing_signed\":false"));
        gz_jw_free(&w);
    }
    /* The log line: the entry, and a spend's own values. */
    {
        char line[400];
        gzp_activity_line(REC[2], RLEN[2], line, sizeof line);
        CHECK(!strcmp(line, "id=act_3 kind=funded who=the_app rule=host_funding_auto lobby=lob_h001 copy=1 "
                            "txid=1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100 amount=802811 fee=23 "
                            "replaces=-"));
        gzp_activity_line(REC[1], RLEN[1], line, sizeof line);
        CHECK(!strcmp(line, "id=act_2 kind=refused who=the_app rule=my_conditions lobby=lob_b19d copy=1"));
        gzp_activity_line(REC[4], RLEN[4], line, sizeof line);
        CHECK(!strcmp(line, "unreadable"));
    }
    /* B0-10 (local-api.md 19.2): a penalty sent over the cap to save more, and a sweep refused and asked:
     * kind, rule, the spend's txid, amount and fee, the cap and the verdict, in the API and in the log line. */
    {
        gz_jw w;
        char line[400];
        uint8_t g[200], txid[32], op[36], b8[8], vd;
        size_t ng = 0;
        for (int i = 0; i < 32; i++) txid[i] = (uint8_t)(0xa0 + i);
        memcpy(op, txid, 32);
        op[0] = 0x01;
        gz_put_u32(op + 32, 2);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_TXID, txid, 32);
        gz_put_u64(b8, 98765);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_AMOUNT, b8, 8);
        gz_put_u64(b8, 1234);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_FEE, b8, 8);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_SPENDS, op, 36);
        gz_put_u64(b8, 1000);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_FEE_CAP, b8, 8);
        vd = 1;
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_VERDICT, &vd, 1);
        gz_put_u64(b8, 99999);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_AT_RISK, b8, 8);
        entry(8, 40, 1794426300000ull, GZ_ACT_OLD_STATE_ANSWERED, GZ_WHO_THE_APP, GZ_RULE_FEE_CAP, NULL, g, ng, NULL, 0, NULL, 0,
              NULL, 0);
        gz_jw_init(&w);
        CHECK(gzp_activity_json(&w, REC[8], RLEN[8], 1));
        gz_jw_bytes(&w, "", 1);
        CHECK(w.buf && has(w.buf, "\"kind\":\"old_state_answered\"") && has(w.buf, "\"who_decided\":\"the_app\""));
        CHECK(w.buf && has(w.buf, "\"code\":\"fee_cap\",\"params\":{\"fee_cap_sat\":1000}"));
        CHECK(w.buf && has(w.buf, "\"amount_sat\":98765") && has(w.buf, "\"fee_sat\":1234") &&
              has(w.buf, "\"fee_cap_sat\":1000") && has(w.buf, "\"fee_cap_verdict\":\"over_cap_saves_more\"") &&
              has(w.buf, "\"at_risk_sat\":99999"));
        CHECK(w.buf && has(w.buf, "\"spends\":\"bfbebdbcbbbab9b8b7b6b5b4b3b2b1b0afaeadacabaaa9a8a7a6a5a4a3a2a101:2\""));
        CHECK(w.buf && has(w.buf, "\"destination\":\"own_wallet\"") && has(w.buf, "\"saved_copy\":{"));
        gz_jw_free(&w);
        gzp_activity_line(REC[8], RLEN[8], line, sizeof line);
        CHECK(!strcmp(line, "id=act_40 kind=old_state_answered who=the_app rule=fee_cap lobby=- copy=1 "
                            "txid=bfbebdbcbbbab9b8b7b6b5b4b3b2b1b0afaeadacabaaa9a8a7a6a5a4a3a2a1a0 amount=98765 fee=1234 "
                            "replaces=- cap=1000 verdict=over_cap_saves_more"));
        /* refused: spend_asked, naming the sweep it would have been, never sent */
        ng = 0;
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_TXID, txid, 32);
        gz_put_u64(b8, 5000);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_AMOUNT, b8, 8);
        gz_put_u64(b8, 200);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_FEE, b8, 8);
        gz_put_u64(b8, 199);
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_FEE_CAP, b8, 8);
        vd = 2;
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_VERDICT, &vd, 1);
        vd = GZ_ACT_HOST_RECOVERY_SWEPT;
        gz_rec_put(g, sizeof g, &ng, GZ_ACTX_SPEND_KIND, &vd, 1);
        entry(8, 41, 1794426300000ull, GZ_ACT_SPEND_ASKED, GZ_WHO_THE_APP, GZ_RULE_FEE_CAP, NULL, g, ng, NULL, 0, NULL, 0,
              NULL, 0);
        gz_jw_init(&w);
        CHECK(gzp_activity_json(&w, REC[8], RLEN[8], 1));
        gz_jw_bytes(&w, "", 1);
        CHECK(w.buf && has(w.buf, "\"kind\":\"spend_asked\"") && has(w.buf, "\"spend_kind\":\"host_recovery_swept\"") &&
              has(w.buf, "\"fee_cap_verdict\":\"asked\"") && has(w.buf, "\"destination\":\"not_sent\"") &&
              has(w.buf, "\"fee_sat\":200"));
        gz_jw_free(&w);
        gzp_activity_line(REC[8], RLEN[8], line, sizeof line);
        CHECK(!strcmp(line, "id=act_41 kind=spend_asked who=the_app rule=fee_cap lobby=- copy=1 "
                            "txid=bfbebdbcbbbab9b8b7b6b5b4b3b2b1b0afaeadacabaaa9a8a7a6a5a4a3a2a1a0 amount=5000 fee=200 "
                            "replaces=- cap=199 verdict=asked"));
    }
    /* Rebuilt from the same records (a start): the same answers. */
    {
        char first[8192];
        s = page(&l, NULL, NULL, 0, &code);
        snprintf(first, sizeof first, "%s", s);
        gzp_activity_clear(&l);
        CHECK(l.n == 0);
        CHECK(note(&l, 3) == 1 && note(&l, 2) == 1 && note(&l, 1) == 1 && note(&l, 0) == 1);
        s = page(&l, NULL, NULL, 0, &code);
        CHECK(code == 200 && !strcmp(s, first));
    }
    /* The newest GZP_ACT_KEEP are kept; the oldest go, counted. */
    {
        gzp_activity_t m;
        memset(&m, 0, sizeof m);
        for (uint64_t k = 1; k <= GZP_ACT_KEEP + 3; k++) {
            entry(6, k, 1794426000000ull + k, GZ_ACT_PAUSED, GZ_WHO_YOU, 0, NULL, NULL, 0, NULL, 0, NULL, 0, NULL, 0);
            (void)note(&m, 6);
        }
        CHECK(m.n == GZP_ACT_KEEP && m.e[0].number == 4 && m.dropped == 3);
        (void)one(&m, "act_3", &found);
        CHECK(!found);
        (void)one(&m, "act_4", &found);
        CHECK(found);
        gzp_activity_clear(&m);
    }
    gz_jw_free(&PW);
    gz_jw_free(&OW);
    gzp_activity_clear(&l);
    printf("%s\n", failures ? "RESULT: FAIL" : "RESULT: PASS");
    return failures ? 1 : 0;
}

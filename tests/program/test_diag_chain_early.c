/* SPDX-License-Identifier: MIT */
/* chain.http before the writer starts (spec/diagnostics.md B16): the chain is
 * opened before the data folder, so its requests are kept until the program
 * decides the mode. Kept requests are written, in order and with their own
 * fields, when the mode is on; dropped when it is off; at most GZPC_EARLY_CAP
 * are kept and the rest counted; after the decision requests are written as
 * they happen. */
#include "diag.h"
#include "diag_chain.h"
#include "diag_types.h"
#include "gz_storage_crypto.h"

#include "../check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];

/* The fake transport: each request takes `next_latency` ms on its clock and
 * answers `next_result`, `next_status`, `next_len`. */
static uint64_t clock_ms = 1000, next_latency;
static gz_http_result next_result;
static long next_status;
static size_t next_len;

static gz_http_result f_request(void *ctx, const gz_http_request *req, uint8_t *buf, size_t cap,
                                gz_http_response *resp)
{
    (void)ctx, (void)req, (void)buf, (void)cap;
    clock_ms += next_latency;
    resp->status = next_status;
    resp->len = next_len;
    return next_result;
}
static unsigned now_calls; /* the inner clock's reads */
static uint64_t f_now(void *ctx)
{
    (void)ctx;
    now_calls++;
    return clock_ms;
}
static void f_sleep(void *ctx, uint32_t ms)
{
    (void)ctx, (void)ms;
}

static gz_http_result ask(const gz_http *h, const char *url, int post, gz_http_result r, long status, size_t len,
                          uint64_t latency)
{
    uint8_t buf[16];
    gz_http_response resp = {0, 0};
    gz_http_request req;
    memset(&req, 0, sizeof req);
    req.url = url;
    req.post = post;
    req.timeout_ms = 1000;
    next_result = r;
    next_status = status;
    next_len = len;
    next_latency = latency;
    gz_http_result got = h->request(h->ctx, &req, buf, sizeof buf, &resp);
    return got == r && resp.status == status && resp.len == len ? got : (gz_http_result)99;
}

typedef struct {
    int n;
    char lines[48][GZD_ENTRY_MAX + 1];
} got_t;

static int collect(void *ctx, const gzd_entry_t *e)
{
    got_t *g = ctx;
    if (e->type != GZD_T_CHAIN_HTTP || g->n >= 48)
        return 0;
    size_t n = gzd_format(e, NULL, g->lines[g->n], GZD_ENTRY_MAX);
    g->lines[g->n][n] = 0;
    g->n++;
    return 0;
}

static int has(const char *line, const char *want)
{
    if (!strstr(line, want)) {
        printf("missing %s in %s\n", want, line);
        return 0;
    }
    return 1;
}

/* "key":val with no digit after it */
static int has_num(const char *line, const char *key, unsigned long long val)
{
    char want[64];
    int n = snprintf(want, sizeof want, "\"%s\":%llu", key, val);
    for (const char *p = strstr(line, want); p; p = strstr(p + 1, want))
        if (p[n] < '0' || p[n] > '9')
            return 1;
    printf("missing %s in %s\n", want, line);
    return 0;
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-diagearly-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32], seed[64] = {0};
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 5 + 3);
        CHAIN[i] = (uint8_t)(0x0f ^ i);
    }
    memset(VID, 0x22, 16);
    gz_sc_vault_t *v = NULL;
    if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK)
        return 1;
    DSK = gz_sc_salloc(32);
    if (gz_sc_diag_keypair(v, DSK, DPK) != GZ_SC_OK)
        return 1;
    gz_sc_vault_free(v);

    gz_http inner = {.ctx = NULL, .request = f_request, .now_ms = f_now, .sleep_ms = f_sleep}, h;
    static gzpc_http_t tr;
    gzpc_http_wrap(&tr, &inner, 0, &h);
    const char *U = "http://127.0.0.1:3002";
    char url[128];

    /* A. The mode decided off: what was kept is dropped, and nothing is kept after. */
    gzpc_test_early_reset();
    snprintf(url, sizeof url, "%s/fee-estimates", U);
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 7, 900) == GZ_HTTP_OK);
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 7, 901) == GZ_HTTP_OK);
    CHECK(gzpc_early_end() == 0);
    /* Decided off: forwarded with no clock read (DG-T6a), and nothing kept. */
    unsigned reads = now_calls;
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 7, 902) == GZ_HTTP_OK);
    CHECK(now_calls == reads);

    /* B. Before the writer: one more than the cap and one over, each told apart by its latency. */
    gzpc_test_early_reset();
    for (int i = 0; i < GZPC_EARLY_CAP + 2; i++) {
        if (i == 0) {
            snprintf(url, sizeof url, "%s/block-height/0", U);
            CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 9, (uint64_t)i) == GZ_HTTP_OK);
        } else if (i == 1) {
            snprintf(url, sizeof url, "%s/blocks/tip/height", U);
            CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 6, (uint64_t)i) == GZ_HTTP_OK);
        } else if (i == 2) {
            snprintf(url, sizeof url, "%s/block/00ab/header", U);
            CHECK(ask(&h, url, 0, GZ_HTTP_OK, 404, 15, (uint64_t)i) == GZ_HTTP_OK);
        } else if (i == 3) {
            snprintf(url, sizeof url, "%s/tx", U);
            CHECK(ask(&h, url, 1, GZ_HTTP_E_CONNECT, 0, 0, (uint64_t)i) == GZ_HTTP_E_CONNECT);
        } else {
            snprintf(url, sizeof url, "%s/blocks/tip/hash", U);
            CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 64, (uint64_t)i) == GZ_HTTP_OK);
        }
    }
    gzd_config_t c = {0};
    c.data_dir = ROOT;
    memcpy(c.chain, CHAIN, 32);
    c.flush_ms = 20;
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);
    /* A request made after the writer started but before the decision: written as it happens. */
    snprintf(url, sizeof url, "%s/tx/aa/status", U);
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 20, 500) == GZ_HTTP_OK);
    CHECK(gzpc_early_end() == 2); /* the two over the cap */
    CHECK(gzpc_early_end() == 0); /* once only */
    snprintf(url, sizeof url, "%s/tx/aa/outspend/1", U);
    CHECK(ask(&h, url, 0, GZ_HTTP_E_TIMEOUT, 0, 0, 501) == GZ_HTTP_E_TIMEOUT);

    /* C. The server by base, the call number, and what the request is about. */
    static const char *const bases[] = {"http://127.0.0.1:3002", "http://localhost:3003/api/"};
    gzpc_http_set_servers(&tr, bases, 2);
    const char *T = "8690387a65262437580d45b77f1cb0792faff46cecb72c5ee22390e5193a6c9a";
    snprintf(url, sizeof url, "http://localhost:3003/api/tx/%s/outspend/3", T);
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 30, 601) == GZ_HTTP_OK);
    snprintf(url, sizeof url, "http://127.0.0.1:3002/tx/%s/status", T);
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 30, 602) == GZ_HTTP_OK);
    snprintf(url, sizeof url, "http://127.0.0.1:3002/block-height/329438");
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 64, 603) == GZ_HTTP_OK);
    snprintf(url, sizeof url, "http://127.0.0.1:30021/tx/%s/status", T); /* not the first base: a longer port */
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 30, 604) == GZ_HTTP_OK);
    snprintf(url, sizeof url, "http://127.0.0.1:3002/tx/%.63sZ/status", T); /* not hex */
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 200, 30, 605) == GZ_HTTP_OK);
    snprintf(url, sizeof url, "http://127.0.0.1:3002/block-height/4294967296"); /* past a height */
    CHECK(ask(&h, url, 0, GZ_HTTP_OK, 404, 9, 606) == GZ_HTTP_OK);
    snprintf(url, sizeof url, "http://127.0.0.1:3002/tx");
    CHECK(ask(&h, url, 1, GZ_HTTP_OK, 200, 64, 607) == GZ_HTTP_OK); /* a post: no subject */
    gzd_stop();

    static got_t g;
    gzd_read_stats_t st;
    CHECK(gzd_read(ROOT, CHAIN, VID, DSK, collect, &g, &st) == 0);
    CHECK(g.n == GZPC_EARLY_CAP + 9);
    if (g.n == GZPC_EARLY_CAP + 9) {
        /* the one written as it happened comes first; then the kept ones in order; then the later one */
        CHECK(has(g.lines[0], "\"op\":\"tx_status\"") && has(g.lines[0], "\"http\":200") &&
              has_num(g.lines[0], "latency_ms", 500) && has(g.lines[0], "\"size\":20"));
        CHECK(has(g.lines[1], "\"op\":\"other\"") && has(g.lines[1], "\"result\":\"ok\"") &&
              has(g.lines[1], "\"http\":200") && has_num(g.lines[1], "latency_ms", 0) && has_num(g.lines[1], "size", 9));
        CHECK(has(g.lines[2], "\"op\":\"tip_height\"") && has_num(g.lines[2], "latency_ms", 1) &&
              has(g.lines[2], "\"size\":6"));
        CHECK(has(g.lines[3], "\"op\":\"block_header\"") && has(g.lines[3], "\"http\":404") &&
              has_num(g.lines[3], "latency_ms", 2));
        CHECK(has(g.lines[4], "\"op\":\"post_tx\"") && has(g.lines[4], "\"result\":\"connect\"") &&
              !strstr(g.lines[4], "\"http\"") && !strstr(g.lines[4], "\"size\"") &&
              has_num(g.lines[4], "latency_ms", 3));
        for (int i = 4; i < GZPC_EARLY_CAP; i++) {
            CHECK(has(g.lines[1 + i], "\"op\":\"tip_hash\"") && has_num(g.lines[1 + i], "latency_ms", (unsigned)i));
        }
        CHECK(has(g.lines[GZPC_EARLY_CAP + 1], "\"op\":\"outspend\"") &&
              has(g.lines[GZPC_EARLY_CAP + 1], "\"result\":\"timeout\"") &&
              has_num(g.lines[GZPC_EARLY_CAP + 1], "latency_ms", 501));
        const char *TI = "8690387a65262437580d45b77f1cb0792faff46cecb72c5ee22390e5193a6c9a";
        char want[128];
        int c0 = GZPC_EARLY_CAP + 2;
        snprintf(want, sizeof want, "\"subject_outpoint\":\"%s:3\"", TI);
        CHECK(has_num(g.lines[c0], "server", 1) && has(g.lines[c0], "\"op\":\"outspend\"") && has(g.lines[c0], want) &&
              !strstr(g.lines[c0], "subject_txid"));
        snprintf(want, sizeof want, "\"subject_txid\":\"%s\"", TI);
        CHECK(has_num(g.lines[c0 + 1], "server", 0) && has(g.lines[c0 + 1], want));
        CHECK(has_num(g.lines[c0 + 2], "server", 0) && has_num(g.lines[c0 + 2], "subject_height", 329438));
        CHECK(!strstr(g.lines[c0 + 3], "\"server\"") && !strstr(g.lines[c0 + 3], "subject_"));
        CHECK(has_num(g.lines[c0 + 4], "server", 0) && !strstr(g.lines[c0 + 4], "subject_"));
        CHECK(has_num(g.lines[c0 + 5], "server", 0) && !strstr(g.lines[c0 + 5], "subject_"));
        CHECK(has(g.lines[c0 + 6], "\"op\":\"post_tx\"") && !strstr(g.lines[c0 + 6], "subject_"));
        /* every request a call number of its own, in order: the kept ones first had theirs when made */
        for (int i = 0; i < 7; i++) {
            CHECK(has_num(g.lines[c0 + i], "call", (unsigned long long)(GZPC_EARLY_CAP + 2 + 3 + 1 + 1 + 1 + i)));
        }
        /* nothing of A, and no address */
        for (int i = 0; i < g.n; i++)
            CHECK(!strstr(g.lines[i], "fee_estimates") && !strstr(g.lines[i], "\"latency_ms\":90") &&
                  !strstr(g.lines[i], "127.0.0.1") && !strstr(g.lines[i], "3002"));
    }

    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}

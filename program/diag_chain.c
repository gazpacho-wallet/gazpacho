/* SPDX-License-Identifier: MIT */
/* chain.http, chain.watch, chain.broadcast, chain.report, api.request
 * (spec/diagnostics.md B16, B17, B19). */
#include "diag_chain.h"

#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

#include "diag_exec.h"
#include "diag_types.h"

/* ---- B16: the tracing gz_http ------------------------------------------- */

static int seg_is(const char *s, size_t n, const char *w)
{
    return strlen(w) == n && memcmp(s, w, n) == 0;
}

int gzpc_http_op(const char *url, int post)
{
    /* Path segments after the scheme and host; the base URL may carry a
     * prefix (".../api"), so the endpoint is matched from its known first
     * word on. */
    const char *p = url ? strstr(url, "://") : NULL;
    const char *seg[8];
    size_t len[8], n = 0, i;
    if (!p)
        return 12;
    p = strchr(p + 3, '/');
    while (p && *p && n < 8) {
        const char *s = p + 1, *e = s;
        while (*e && *e != '/' && *e != '?')
            e++;
        if (e > s) {
            seg[n] = s;
            len[n++] = (size_t)(e - s);
        }
        if (*e != '/')
            break;
        p = e;
    }
    for (i = 0; i < n; i++) {
        size_t r = n - i;
        if (seg_is(seg[i], len[i], "blocks") && r == 3 && seg_is(seg[i + 1], len[i + 1], "tip"))
            return seg_is(seg[i + 2], len[i + 2], "height") ? 0 : seg_is(seg[i + 2], len[i + 2], "hash") ? 1 : 12;
        if (seg_is(seg[i], len[i], "block") && r == 3)
            return seg_is(seg[i + 2], len[i + 2], "header") ? 2 : seg_is(seg[i + 2], len[i + 2], "txids") ? 3 : 12;
        if (seg_is(seg[i], len[i], "tx") && r == 1 && post)
            return 7;
        if (seg_is(seg[i], len[i], "tx") && r == 3)
            return seg_is(seg[i + 2], len[i + 2], "status") ? 4 : seg_is(seg[i + 2], len[i + 2], "hex") ? 5 : 12;
        if (seg_is(seg[i], len[i], "tx") && r == 4 && seg_is(seg[i + 2], len[i + 2], "outspend"))
            return 6;
        if (seg_is(seg[i], len[i], "txs") && r == 2 && seg_is(seg[i + 1], len[i + 1], "package"))
            return 8;
        if (seg_is(seg[i], len[i], "fee-estimates") && r == 1)
            return 9;
        if (seg_is(seg[i], len[i], "address") && r == 3 && seg_is(seg[i + 2], len[i + 2], "utxo"))
            return 10;
        if (seg_is(seg[i], len[i], "scripthash") && r == 3 && seg_is(seg[i + 2], len[i + 2], "txs"))
            return 11;
    }
    return 12;
}

/* One chain.http's fields. */
static uint64_t CALLS[2];   /* the call number last given, by kind of client (atomic) */

typedef struct {
    int client, op, result, have_status, have_size, have_server;
    uint64_t status, latency, size, server, call;
    int subject; /* 0 none, 1 txid, 2 outpoint, 3 height */
    uint8_t txid[32];
    uint64_t n; /* the outpoint's index, or the height */
} http_rec_t;

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* A decimal number of 1 to 10 digits ending at '/', '?' or the end, at most 2^32 - 1. */
static int dec32(const char *s, uint64_t *out)
{
    uint64_t v = 0;
    size_t i = 0;
    for (; s[i] && s[i] != '/' && s[i] != '?'; i++) {
        if (s[i] < '0' || s[i] > '9' || i >= 10)
            return 0;
        v = v * 10 + (uint64_t)(s[i] - '0');
    }
    if (i == 0 || v > 0xffffffffu)
        return 0;
    *out = v;
    return 1;
}

/* What a request is about, from its own path segments (B16): tx/T/... a txid,
 * tx/T/outspend/N an outpoint, block-height/N a height. A txid in a URL is in
 * display order; the trace keeps the internal one. Nothing else is kept. */
static void subject_of(const char *path, http_rec_t *h)
{
    const char *p = path;
    if (!strncmp(p, "tx/", 3)) {
        uint8_t t[32];
        p += 3;
        for (int i = 0; i < 64; i++)
            if (hexval(p[i]) < 0)
                return;
        if (p[64] != '/' && p[64] != 0)
            return;
        for (int i = 0; i < 32; i++)
            t[31 - i] = (uint8_t)(hexval(p[2 * i]) << 4 | hexval(p[2 * i + 1]));
        if (!strncmp(p + 64, "/outspend/", 10)) {
            uint64_t v;
            if (!dec32(p + 74, &v))
                return;
            memcpy(h->txid, t, 32);
            h->n = v;
            h->subject = 2;
            return;
        }
        memcpy(h->txid, t, 32);
        h->subject = 1;
        return;
    }
    if (!strncmp(p, "block-height/", 13) && dec32(p + 13, &h->n))
        h->subject = 3;
}

static void http_write(const http_rec_t *h)
{
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_CHAIN_HTTP, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, (uint64_t)h->client);
        gzd_u64(&e, (uint64_t)h->op);
        gzd_u64(&e, (uint64_t)h->result);
        if (h->have_status)
            gzd_u64(&e, h->status);
        else
            gzd_skip(&e);
        gzd_u64(&e, h->latency);
        if (h->have_size)
            gzd_u64(&e, h->size);
        else
            gzd_skip(&e);
        if (h->have_server)
            gzd_u64(&e, h->server);
        else
            gzd_skip(&e);
        gzd_u64(&e, h->call);
        if (h->subject == 1)
            gzd_hash(&e, h->txid);
        else
            gzd_skip(&e);
        if (h->subject == 2)
            gzd_outpoint(&e, h->txid, (uint32_t)h->n);
        else
            gzd_skip(&e);
        if (h->subject == 3)
            gzd_u64(&e, h->n);
        else
            gzd_skip(&e);
        gzd_end(&e);
    }
}

/* The chain is opened before the data folder, so before the writer can
 * start (review of PR 50, L1): the requests made until the program decides
 * the mode are kept here, a few plain records, and written or dropped then. */
static pthread_mutex_t early_mu = PTHREAD_MUTEX_INITIALIZER;
static http_rec_t early[GZPC_EARLY_CAP];
static size_t early_n;
static uint64_t early_lost;
static _Atomic int early_sealed; /* set under early_mu; read without it by t_request */

static gz_http_result t_request(void *ctx, const gz_http_request *req, uint8_t *buf, size_t cap, gz_http_response *resp)
{
    GZD_HOOK_SCOPE();
    gzpc_http_t *t = ctx;
    gz_http_result r;
    if (!gzd_on() && atomic_load_explicit(&early_sealed, memory_order_relaxed)) {
        /* The mode decided off: the request and its call number (every request has
         * one, in its kind of client's run-wide numbering below, so a later record's
         * stays right), no clock read, no record (DG-T6a). */
        GZD_INNER(r = t->inner.request(t->inner.ctx, req, buf, cap, resp));
        (void)__atomic_add_fetch(t->calls, 1, __ATOMIC_RELAXED);
        return r;
    }
    uint64_t t0, t1;
    GZD_INNER(t0 = t->inner.now_ms(t->inner.ctx); r = t->inner.request(t->inner.ctx, req, buf, cap, resp);
              t1 = t->inner.now_ms(t->inner.ctx));
    http_rec_t h;
    memset(&h, 0, sizeof h);
    h.client = t->client;
    h.op = gzpc_http_op(req->url, req->post);
    h.result = (unsigned)r <= 4 ? (int)r : 4;
    h.have_status = r == GZ_HTTP_OK && resp && resp->status >= 0;
    h.status = h.have_status ? (uint64_t)resp->status : 0;
    h.latency = t1 >= t0 ? t1 - t0 : 0;
    h.have_size = r == GZ_HTTP_OK && resp;
    h.size = h.have_size ? resp->len : 0;
    /* one numbering per kind of client for the whole run: the chain's clients are several (the worker's, the
     * loop's, the sources' status probes, and new ones after a change of sources, csrc.h), and no two requests
     * of one kind share a number */
    h.call = __atomic_add_fetch(t->calls, 1, __ATOMIC_RELAXED);
    for (size_t i = 0; req->url && i < t->n_bases; i++) {
        const char *b = t->bases[i];
        size_t bl = b ? strlen(b) : 0;
        if (!bl || strncmp(req->url, b, bl))
            continue;
        const char *rest = req->url + bl;
        if (b[bl - 1] != '/' && *rest != '/' && *rest != 0)
            continue;
        while (*rest == '/')
            rest++;
        h.have_server = 1;
        h.server = i;
        if (!req->post)
            subject_of(rest, &h);
        break;
    }
    pthread_mutex_lock(&early_mu);
    if (!early_sealed && !gzd_on()) {
        if (early_n < GZPC_EARLY_CAP)
            early[early_n++] = h;
        else
            early_lost++;
        pthread_mutex_unlock(&early_mu);
        return r;
    }
    pthread_mutex_unlock(&early_mu);
    http_write(&h);
    return r;
}

uint64_t gzpc_early_end(void)
{
    GZD_HOOK_SCOPE();
    pthread_mutex_lock(&early_mu);
    for (size_t i = 0; i < early_n; i++)
        http_write(&early[i]); /* nothing if the mode is off */
    uint64_t lost = early_lost;
    memset(early, 0, sizeof early);
    early_n = 0;
    early_lost = 0;
    atomic_store_explicit(&early_sealed, 1, memory_order_relaxed);
    pthread_mutex_unlock(&early_mu);
    return lost;
}

#ifdef GZP_TEST_BUILD
void gzpc_test_early_reset(void)
{
    pthread_mutex_lock(&early_mu);
    early_n = 0;
    early_lost = 0;
    atomic_store_explicit(&early_sealed, 0, memory_order_relaxed);
    pthread_mutex_unlock(&early_mu);
}
#endif

static uint64_t t_now(void *ctx)
{
    GZD_HOOK_SCOPE();
    gzpc_http_t *t = ctx;
    uint64_t now;
    GZD_INNER(now = t->inner.now_ms(t->inner.ctx));
    return now;
}
static void t_sleep(void *ctx, uint32_t ms)
{
    GZD_HOOK_SCOPE();
    gzpc_http_t *t = ctx;
    GZD_INNER(t->inner.sleep_ms(t->inner.ctx, ms));
}

void gzpc_http_set_servers(gzpc_http_t *t, const char *const *bases, size_t n)
{
    GZD_HOOK_SCOPE();
    t->bases = bases;
    t->n_bases = n;
}

void gzpc_http_wrap(gzpc_http_t *t, const gz_http *inner, int client, gz_http *out)
{
    GZD_HOOK_SCOPE();
    t->inner = *inner;
    t->client = client;
    t->bases = NULL;
    t->n_bases = 0;
    t->calls = &CALLS[client == GZPC_CLIENT_WALLET];
#ifdef GZP_DIAG_OUT
    *out = *inner; /* compiled out: the caller gets its own client */
    return;
#endif
    out->ctx = t;
    out->request = t_request;
    out->now_ms = t_now;
    out->sleep_ms = t_sleep;
}

/* ---- chain.tip, chain.reorg -------------------------------------------- */

int gzpc_state_index(gz_chain_result r)
{
    switch (r) {
    case GZ_CHAIN_OK: return 0;
    case GZ_CHAIN_NOT_FOUND: return 1;
    case GZ_CHAIN_REJECTED: return 2;
    case GZ_CHAIN_UNREACHABLE: return 3;
    case GZ_CHAIN_MALFORMED: return 4;
    case GZ_CHAIN_TOO_LARGE: return 5;
    case GZ_CHAIN_BAD_PROOF: return 6;
    case GZ_CHAIN_WRONG_NETWORK: return 7;
    case GZ_CHAIN_UNSUPPORTED: return 8;
    case GZ_CHAIN_DISAGREE: return 9;
    case GZ_CHAIN_NO_QUORUM: return 10;
    case GZ_CHAIN_LAG: return 11;
    case GZ_CHAIN_INVALID_ARG: return 12;
    case GZ_CHAIN_NO_MEMORY: return 13;
    /* after "unknown" (14), so the numbers already written keep their words (D-chainwire-1) */
    case GZ_CHAIN_NEEDS_OTHER_SOURCE: return 15;
    }
    return 14;
}

static int zero32h(const uint8_t *h)
{
    uint8_t z = 0;
    for (int i = 0; i < 32; i++)
        z |= h[i];
    return z == 0;
}

void gzpc_tip(uint32_t height, const uint8_t hash[32], gz_chain_result state)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_CHAIN_TIP, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, height);
        if (hash && !zero32h(hash))
            gzd_hash(&e, hash);
        else
            gzd_skip(&e);
        gzd_skip(&e); /* servers_agreeing: not told by the worker's events */
        gzd_skip(&e); /* operators: likewise */
        gzd_u64(&e, (uint64_t)gzpc_state_index(state));
        gzd_end(&e);
    }
}

void gzpc_reorg(uint32_t from_height, const uint8_t from_hash[32], uint32_t to_height, const uint8_t to_hash[32],
                uint32_t depth)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_CHAIN_REORG, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, from_height);
        gzd_hash(&e, from_hash);
        gzd_u64(&e, to_height);
        gzd_hash(&e, to_hash);
        gzd_u64(&e, depth);
        gzd_end(&e);
    }
}

/* ---- B17 ------------------------------------------------------------------- */

static gzd_ref_t carry(void) { return gzpd_current ? gzpd_current->carry : (gzd_ref_t){0, 0}; }

void gzpc_watch(int op, const uint8_t txid[32], int is_outpoint, uint32_t vout, int have_depth, uint32_t depth,
                uint32_t gen, int outcome)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_CHAIN_WATCH, carry()))
        return;
    gzd_u64(&e, (uint64_t)op);
    if (!is_outpoint) {
        gzd_hash(&e, txid);
        gzd_skip(&e);
    } else {
        gzd_skip(&e);
        gzd_outpoint(&e, txid, vout);
    }
    if (have_depth)
        gzd_u64(&e, depth);
    else
        gzd_skip(&e);
    if (gen)
        gzd_u64(&e, gen);
    else
        gzd_skip(&e);
    gzd_u64(&e, (uint64_t)outcome);
    gzd_end(&e);
}

static int rd_var(const uint8_t *t, size_t n, size_t *at, uint64_t *v)
{
    if (*at >= n)
        return 0;
    uint8_t f = t[(*at)++];
    unsigned w = f < 0xfd ? 0 : f == 0xfd ? 2 : f == 0xfe ? 4 : 8;
    if (!w) {
        *v = f;
        return 1;
    }
    if (n - *at < w)
        return 0;
    *v = 0;
    for (unsigned i = 0; i < w; i++)
        *v |= (uint64_t)t[*at + i] << (8 * i);
    *at += w;
    return 1;
}

/* Skips k bytes if they are there. */
static int skip(size_t n, size_t *at, uint64_t k)
{
    if (*at > n || k > n - *at)
        return 0;
    *at += (size_t)k;
    return 1;
}

uint64_t gzpc_vsize(const uint8_t *t, size_t n)
{
    /* chain.broadcast's vsize, computed by the caller for the hook: only
     * while entries are made (DG-T6a: a parse with the mode off is OFF work). */
    GZD_HOOK_OUT(((void)t, (void)n, 0));
    if (!gzd_on())
        return 0;
    return gzpc_tx_vsize(t, n);
}

uint64_t gzpc_tx_vsize(const uint8_t *t, size_t n)
{
    size_t at = 4, wstart = 0, wend = 0;
    uint64_t nin, nout, k;
    if (!t || n < 10)
        return 0;
    int seg = t[4] == 0 && t[5] == 1;
    if (seg)
        at += 2;
    if (!rd_var(t, n, &at, &nin) || nin > n)
        return 0;
    for (uint64_t i = 0; i < nin; i++)
        if (!skip(n, &at, 36) || !rd_var(t, n, &at, &k) || !skip(n, &at, k) || !skip(n, &at, 4))
            return 0;
    if (!rd_var(t, n, &at, &nout) || nout > n)
        return 0;
    for (uint64_t i = 0; i < nout; i++)
        if (!skip(n, &at, 8) || !rd_var(t, n, &at, &k) || !skip(n, &at, k))
            return 0;
    if (seg) {
        wstart = at;
        for (uint64_t i = 0; i < nin; i++) {
            uint64_t items;
            if (!rd_var(t, n, &at, &items) || items > n)
                return 0;
            for (uint64_t j = 0; j < items; j++)
                if (!rd_var(t, n, &at, &k) || !skip(n, &at, k))
                    return 0;
        }
        wend = at;
    }
    if (!skip(n, &at, 4) || at != n)
        return 0;
    uint64_t base = seg ? n - 2 - (wend - wstart) : n;
    return (base * 3 + n + 3) / 4;
}

void gzpc_broadcast(const uint8_t *txid, const uint8_t *child_txid, size_t size, uint64_t vsize, int outcome)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_CHAIN_BROADCAST, carry()))
        return;
    if (txid)
        gzd_hash(&e, txid);
    else
        gzd_skip(&e);
    if (child_txid)
        gzd_hash(&e, child_txid);
    else
        gzd_skip(&e);
    gzd_u64(&e, size);
    if (vsize)
        gzd_u64(&e, vsize);
    else
        gzd_skip(&e);
    gzd_u64(&e, (uint64_t)outcome);
    gzd_end(&e);
}

static int zero32(const uint8_t *b)
{
    for (int i = 0; i < 32; i++)
        if (b[i])
            return 0;
    return 1;
}

gzd_ref_t gzpc_report(const gz_chain_event_t *ev)
{
    GZD_HOOK_OUT((gzd_ref_t){0, 0});
    gzd_entry_t e;
    gzd_ref_t r = {0, 0};
    if (gzd_begin(&e, GZD_T_CHAIN_REPORT, (gzd_ref_t){0, 0})) {
        int k = (int)ev->kind;
        gzd_u64(&e, (uint64_t)k);
        int spent = k == GZ_CHAIN_OUTPOINT_SPENT || k == GZ_CHAIN_SPEND_ONE_SOURCE;
        int outpoint = spent ||
                       ((k == GZ_CHAIN_WATCH_SYNCED || k == GZ_CHAIN_WATCH_FAILED || k == GZ_CHAIN_WATCH_PENDING) &&
                        !ev->is_tx);
        /* an outpoint's spender is spent_by, never txid */
        if (k == GZ_CHAIN_NEW_TIP || k == GZ_CHAIN_TIP_SYNCED || spent || zero32(ev->txid))
            gzd_skip(&e);
        else
            gzd_hash(&e, ev->txid);
        if (outpoint)
            gzd_outpoint(&e, ev->outpoint.txid, ev->outpoint.vout);
        else
            gzd_skip(&e);
        if (k == GZ_CHAIN_TX_CONFIRMED || spent)
            gzd_u64(&e, ev->confirmations);
        else
            gzd_skip(&e);
        if (ev->height)
            gzd_u64(&e, ev->height);
        else
            gzd_skip(&e);
        if (zero32(ev->block_hash))
            gzd_skip(&e);
        else
            gzd_hash(&e, ev->block_hash);
        if (ev->gen)
            gzd_u64(&e, ev->gen);
        else
            gzd_skip(&e);
        if (k == GZ_CHAIN_BROADCAST_RESULT)
            gzd_u64(&e, (uint64_t)ev->outcome <= 3 ? (uint64_t)ev->outcome : 0);
        else
            gzd_skip(&e);
        if (spent && !zero32(ev->txid))
            gzd_hash(&e, ev->txid);
        else
            gzd_skip(&e);
        r = gzd_end(&e);
    }
    if (gzpd_current)
        gzpd_current->root = r;
    return r;
}

/* ---- B19 ------------------------------------------------------------------- */

static gzd_ref_t cmd_step;

void gzpc_note_command_step(gzd_ref_t step)
{
    GZD_HOOK_SCOPE();
    cmd_step = step;
}

gzd_ref_t gzpc_take_command_step(void)
{
    GZD_HOOK_OUT((gzd_ref_t){0, 0});
    gzd_ref_t r = cmd_step;
    cmd_step = (gzd_ref_t){0, 0};
    return r;
}

gzd_ref_t gzpc_peek_command_step(void)
{
    GZD_HOOK_SCOPE();
    return cmd_step;
}

/* The server writes a held call's answer later, in its own dispatch: the
 * step is kept by the call's handle until then (the loop thread only). */
#define GZPC_PENDING 64
static struct {
    uint64_t handle;
    gzd_ref_t step;
} pending[GZPC_PENDING];
static unsigned pending_next;

void gzpc_api_step(uint64_t handle, gzd_ref_t step)
{
    GZD_HOOK_OUT();
    if (!handle || !step.seq)
        return;
    pending[pending_next % GZPC_PENDING].handle = handle;
    pending[pending_next % GZPC_PENDING].step = step;
    pending_next++;
}

void gzpc_api_response(const gz_api_response_info *ri)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    gzd_ref_t step = {0, 0};
    for (unsigned i = 0; ri->call && i < GZPC_PENDING; i++)
        if (pending[i].handle == ri->call) {
            step = pending[i].step;
            pending[i].handle = 0;
            break;
        }
    /* Caused by the step its command brought, when it reached the node. */
    if (!gzd_begin(&e, GZD_T_API_REQUEST, step))
        return;
    const char *const *routes = gzd_route_names();
    int idx = 1; /* "-" */
    for (int i = 0; ri->route && routes[i]; i++)
        if (!strcmp(routes[i], ri->route)) {
            idx = i;
            break;
        }
    gzd_u64(&e, (uint64_t)(ri->method >= 0 && ri->method <= 7 ? ri->method : 0));
    gzd_u64(&e, (uint64_t)idx);
    gzd_u64(&e, (uint64_t)(ri->status > 0 ? ri->status : 0));
    gzd_u64(&e, (uint64_t)(ri->duration_ms > 0 ? ri->duration_ms : 0));
    if (ri->session)
        gzd_u64(&e, ri->session);
    else
        gzd_skip(&e);
    gzd_bool(&e, ri->fresh);
    gzd_u64(&e, ri->via_socket ? 1 : 0);
    gzd_u64(&e, (uint64_t)(ri->peer_check >= 0 && ri->peer_check <= 2 ? ri->peer_check : 0));
    if (step.seq)
        gzd_u64(&e, step.seq);
    else
        gzd_skip(&e);
    if (ri->code) {
        const char *const *codes = gzd_api_code_names();
        int c = 0; /* "other": a code not in the API's table is never written as text */
        for (int i = 1; codes[i]; i++)
            if (!strcmp(codes[i], ri->code)) {
                c = i;
                break;
            }
        gzd_u64(&e, (uint64_t)c);
    } else {
        gzd_skip(&e);
    }
    if (ri->have_id1)
        gzd_u64(&e, ri->id1);
    else
        gzd_skip(&e);
    if (ri->have_id2)
        gzd_u64(&e, ri->id2);
    else
        gzd_skip(&e);
    gzd_end(&e);
}

/* SPDX-License-Identifier: MIT */
/* chain.http, chain.watch, chain.broadcast, chain.report, api.request
 * (spec/diagnostics.md B16, B17, B19). */
#include "diag_chain.h"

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

static gz_http_result t_request(void *ctx, const gz_http_request *req, uint8_t *buf, size_t cap, gz_http_response *resp)
{
    gzpc_http_t *t = ctx;
    uint64_t t0 = t->inner.now_ms(t->inner.ctx);
    gz_http_result r = t->inner.request(t->inner.ctx, req, buf, cap, resp);
    uint64_t t1 = t->inner.now_ms(t->inner.ctx);
    gzd_entry_t e;
    if (gzd_begin(&e, GZD_T_CHAIN_HTTP, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, (uint64_t)t->client);
        gzd_u64(&e, (uint64_t)gzpc_http_op(req->url, req->post));
        gzd_u64(&e, (uint64_t)r <= 4 ? (uint64_t)r : 4);
        if (r == GZ_HTTP_OK && resp && resp->status >= 0)
            gzd_u64(&e, (uint64_t)resp->status);
        else
            gzd_skip(&e);
        gzd_u64(&e, t1 >= t0 ? t1 - t0 : 0);
        if (r == GZ_HTTP_OK && resp)
            gzd_u64(&e, resp->len);
        else
            gzd_skip(&e);
        gzd_end(&e);
    }
    return r;
}
static uint64_t t_now(void *ctx)
{
    gzpc_http_t *t = ctx;
    return t->inner.now_ms(t->inner.ctx);
}
static void t_sleep(void *ctx, uint32_t ms)
{
    gzpc_http_t *t = ctx;
    t->inner.sleep_ms(t->inner.ctx, ms);
}

void gzpc_http_wrap(gzpc_http_t *t, const gz_http *inner, int client, gz_http *out)
{
    t->inner = *inner;
    t->client = client;
    out->ctx = t;
    out->request = t_request;
    out->now_ms = t_now;
    out->sleep_ms = t_sleep;
}

/* ---- B17 ------------------------------------------------------------------- */

static gzd_ref_t carry(void) { return gzpd_current ? gzpd_current->carry : (gzd_ref_t){0, 0}; }

void gzpc_watch(int op, const uint8_t txid[32], int is_outpoint, uint32_t vout, int have_depth, uint32_t depth,
                uint32_t gen, int outcome)
{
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

void gzpc_broadcast(const uint8_t *txid, const uint8_t *child_txid, size_t size, int outcome)
{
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
    gzd_entry_t e;
    gzd_ref_t r = {0, 0};
    if (gzd_begin(&e, GZD_T_CHAIN_REPORT, (gzd_ref_t){0, 0})) {
        int k = (int)ev->kind;
        gzd_u64(&e, (uint64_t)k);
        int outpoint = k == GZ_CHAIN_OUTPOINT_SPENT ||
                       ((k == GZ_CHAIN_WATCH_SYNCED || k == GZ_CHAIN_WATCH_FAILED || k == GZ_CHAIN_WATCH_PENDING) &&
                        !ev->is_tx);
        if (k == GZ_CHAIN_NEW_TIP || k == GZ_CHAIN_TIP_SYNCED || zero32(ev->txid))
            gzd_skip(&e);
        else
            gzd_hash(&e, ev->txid);
        if (outpoint)
            gzd_outpoint(&e, ev->outpoint.txid, ev->outpoint.vout);
        else
            gzd_skip(&e);
        if (k == GZ_CHAIN_TX_CONFIRMED || k == GZ_CHAIN_OUTPOINT_SPENT)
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
        r = gzd_end(&e);
    }
    if (gzpd_current)
        gzpd_current->root = r;
    return r;
}

/* ---- B19 ------------------------------------------------------------------- */

static gzd_ref_t cmd_step;

void gzpc_note_command_step(gzd_ref_t step) { cmd_step = step; }

gzd_ref_t gzpc_take_command_step(void)
{
    gzd_ref_t r = cmd_step;
    cmd_step = (gzd_ref_t){0, 0};
    return r;
}

gzd_ref_t gzpc_peek_command_step(void) { return cmd_step; }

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
    if (!handle || !step.seq)
        return;
    pending[pending_next % GZPC_PENDING].handle = handle;
    pending[pending_next % GZPC_PENDING].step = step;
    pending_next++;
}

void gzpc_api_response(const gz_api_response_info *ri)
{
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
    gzd_u64(&e, ri->peer_check ? 1 : 0);
    if (step.seq)
        gzd_u64(&e, step.seq);
    else
        gzd_skip(&e);
    gzd_end(&e);
}

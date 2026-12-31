/* SPDX-License-Identifier: MIT */
/* The chain adapter. See pchain.h. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>

#ifdef GZP_HAVE_CURL
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_http.h"
#include "gazpacho/chain_multi.h"
#endif

#ifdef GZP_HAVE_CURL
#include "gazpacho/chain_electrum.h"
#endif
#include "gazpacho/node.h"
#include "csrc.h"
#include "diag_chain.h"
#include "gzp.h"
#include "pchain.h"
#include "spendver.h"

#ifdef GZP_HAVE_CURL
struct gzp_chain_net {
    gz_http http;
    gzpc_http_t trace;  /* chain.http (spec/diagnostics.md B16) over http */
    gz_http traced;     /* what the Esplora sources are given */
    gz_source_spec src[GZP_CHAIN_SERVERS];   /* the specs, kept for the client's life (the trace names the URLs) */
    const char *urls[GZP_CHAIN_SERVERS];
    size_t n;
    /* the program's acceptance callbacks, told this client's sources (fix round 2) */
    bool (*accepted)(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering, uint32_t absent);
    void (*answered)(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering);
    void *accept_ctx;
};
#endif

/* A watch the node holds (D-chainwire-6). */
struct gzp_chain_watch {
    int is_tx;
    int first;   /* a channel's funding output: the guards look at it */
    int guarded; /* they do; else they had no room yet */
    uint8_t txid[32];
    uint32_t vout, depth, gen;
};

#define GZP_PACERS 8
#define GZP_THROTTLE_WAITS 6u   /* the program waits out a server's 429 (B22, F22) */
#define GZP_PACE_PUBLIC_MS 2000u   /* a public server: at most one request every two seconds */
static struct {
    char url[GZ_ESPLORA_URL_MAX + 1];
    gz_esplora_pacer pacer;
} PACERS[GZP_PACERS];
static size_t N_PACERS;
static pthread_mutex_t PACERS_MU = PTHREAD_MUTEX_INITIALIZER;

gz_esplora_pacer *gzp_chain_pacer(const char *url, int local)
{
    gz_esplora_pacer *p = NULL;
    if (!url || strlen(url) > GZ_ESPLORA_URL_MAX) return NULL;
    /* the local test chain, or a server on this machine (the only plain-http one the chain port
     * takes): not a public server, nothing to throttle; each client keeps its own pace, as before */
    if (local || strncmp(url, "http://", 7) == 0) return NULL;
    pthread_mutex_lock(&PACERS_MU);
    for (size_t i = 0; i < N_PACERS && !p; i++)
        if (strcmp(PACERS[i].url, url) == 0) p = &PACERS[i].pacer;
    if (!p && N_PACERS < GZP_PACERS &&
        gz_esplora_pacer_init(&PACERS[N_PACERS].pacer, GZP_PACE_PUBLIC_MS)) {
        snprintf(PACERS[N_PACERS].url, sizeof PACERS[N_PACERS].url, "%s", url);
        p = &PACERS[N_PACERS++].pacer;
    }
    pthread_mutex_unlock(&PACERS_MU);
    return p;
}

/* The worker holds every watch the node can ask for at once; else a FULL
 * answer would come back at every start (review of PR 50, M2). */
_Static_assert(GZ_NODE_MAX_WATCHES <= GZP_MAX_WATCHES, "the chain worker holds fewer watches than the node asks for");
/* The last lane holds every penalty a tip sends again at once, so that none is left out of a backlog of the usual
 * size (review e of #427, Medium 1). And what a tip sends for the confirmed breaches is no more than the guards'
 * queues and the answers' lane were sized for (docs/notes/chain-port.md 18.1, "A full queue"). */
_Static_assert(GZ_NODE_MAX_RESENDS <= GZP_CHAIN_BACKLOG, "the last lane holds fewer penalties than a tip sends again");
_Static_assert(GZ_NODE_MAX_CONFIRMED_RESENDS <= GZ_CHAINW_COPIES_MAX && GZ_NODE_MAX_CONFIRMED_RESENDS <= (GZP_CHAIN_BACKLOG + 3) / 4,
               "the confirmed breaches' penalties are more than a guard, or the answers' lane, holds");

enum { REQ_WATCH_TX = 1, REQ_WATCH_OUTPOINT, REQ_BROADCAST, REQ_UNWATCH_TX, REQ_UNWATCH_OUTPOINT, REQ_PACKAGE };

struct gzp_chain_req {
    int kind;
    uint8_t txid[32];
    uint32_t vout, depth;
    uint32_t gen; /* REQ_WATCH_*: the action's generation, the watch's tag */
    int lane;     /* GZP_LANE_*, where it waits */
    int awaited;  /* REQ_BROADCAST: its id was asked for, a package's child waits for its result */
    uint64_t id;
    uint8_t *tx; /* REQ_BROADCAST: a copy; REQ_PACKAGE: the parent then the child */
    size_t len;
    size_t parent_len; /* REQ_PACKAGE */
};

void gzp_chain_none(gzp_chain_t *c, gz_network network)
{
    memset(c, 0, sizeof *c);
    c->network = network;
}

int gzp_chain_fd(const gzp_chain_t *c)
{
    return c->active && c->w ? gz_chainw_fd(c->w) : -1;
}

int gzp_chain_timeout(const gzp_chain_t *c, uint64_t now)
{
    (void)now;
    /* behind the one of the last lane that the worker holds nothing is asked: its result wakes the loop */
    if (c->active && c->n_backlog > (c->again_id ? c->n_lane[GZP_LANE_AGAIN] : 0)) return GZP_CHAIN_RETRY_MS;
    return c->active && (gzp_csrc_swap_waiting(c) || gzp_csrc_mempool_waiting(c)) ? GZP_CHAIN_SWAP_TURN_MS : -1;
}

static void req_free(gzp_chain_req_t *r)
{
    free(r->tx);
    r->tx = NULL;
}

static void pkgs_clear(gzp_chain_t *c)
{
    size_t i;
    for (i = 0; i < c->n_pkgs; i++) free(c->pkgs[i].txs);
    c->n_pkgs = 0;
    c->pend = 0;
}

/* The last lane's broadcast is no longer the worker's: its result is in, or the worker is reset or gone. */
static void again_clear(gzp_chain_t *c)
{
    c->again_id = 0;
    free(c->again_tx);
    c->again_tx = NULL;
    c->again_len = 0;
}

static void backlog_clear(gzp_chain_t *c)
{
    size_t i;
    for (i = 0; i < c->n_backlog; i++) req_free(&c->backlog[i]);
    c->n_backlog = 0;
    memset(c->n_lane, 0, sizeof c->n_lane);
}

/* One request to the worker. GZ_CHAINW_* */
static int ask(gzp_chain_t *c, const gzp_chain_req_t *r)
{
    switch (r->kind) {
    case REQ_WATCH_TX: return gz_chainw_watch_tx_tagged(c->w, r->txid, r->depth, 0, r->gen);
    case REQ_WATCH_OUTPOINT:
        return gz_chainw_watch_outpoint_tagged(c->w, r->txid, r->vout, r->depth, 0, r->gen);
    case REQ_UNWATCH_TX: return gz_chainw_unwatch_tx(c->w, r->txid);
    case REQ_UNWATCH_OUTPOINT: return gz_chainw_unwatch_outpoint(c->w, r->txid, r->vout);
    case REQ_PACKAGE:
        /* Its bytes are kept until its result: while the table is full it
         * waits in the backlog, as for a busy worker (L-b of #130). */
        if (c->n_pkgs == sizeof c->pkgs / sizeof c->pkgs[0]) return GZ_CHAINW_BUSY;
        return gz_chainw_broadcast_package(c->w, r->id, r->tx, r->parent_len, r->tx + r->parent_len,
                                           r->len - r->parent_len);
    default: return gz_chainw_broadcast(c->w, r->id, r->tx, r->len);
    }
}

/* One of the last lane at a time is with the worker (pchain.h, THE LAST LANE): the next is not asked before its result. */
static int again_waits(const gzp_chain_t *c, const gzp_chain_req_t *r)
{
    return r->lane == GZP_LANE_AGAIN && c->again_id != 0;
}

/* What a refusal means. 1: keep it and ask again; -1: fatal;
 * GZP_CHAIN_STOP: the watch set is full. */
static int refused(gzp_chain_t *c, const gzp_chain_req_t *r, int rc)
{
    if (rc == GZ_CHAINW_BUSY || (rc == GZ_CHAINW_FULL && (r->kind == REQ_BROADCAST || r->kind == REQ_PACKAGE))) {
        c->refusals++;
        return 1;
    }
    if (rc == GZ_CHAINW_FULL) {
        c->why = "chain-watch-set-full";
        gzp_log("chain-watch-set-full kind=%d watches=%u", r->kind, (unsigned)c->max_watches);
        return GZP_CHAIN_STOP;
    }
    c->why = "chain-request-refused";
    gzp_log("chain-request-refused kind=%d answer=%s", r->kind,
            rc == GZ_CHAINW_FULL ? "full" : rc == GZ_CHAINW_INVALID ? "invalid" : "other");
    return -1;
}

/* A request the worker took: a package's bytes are kept for its fallback, the
 * last lane's for a change of servers, anything else is freed. */
static void taken(gzp_chain_t *c, gzp_chain_req_t *r)
{
    if (r->kind == REQ_BROADCAST) c->inflight++;   /* until its final result (a swap waits for none) */
    if (r->lane == GZP_LANE_AGAIN) {
        c->again_id = r->id;
        c->again_tx = r->tx;
        c->again_len = r->len;
        r->tx = NULL;
        return;
    }
    if (r->kind == REQ_PACKAGE && c->n_pkgs < sizeof c->pkgs / sizeof c->pkgs[0]) {
        c->pkgs[c->n_pkgs].id = r->id;
        c->pkgs[c->n_pkgs].txs = r->tx;
        c->pkgs[c->n_pkgs].len = r->len;
        c->pkgs[c->n_pkgs].parent_len = r->parent_len;
        c->n_pkgs++;
        r->tx = NULL;
        return;
    }
    req_free(r);
}

/* What the guards did, for the log: when something changed that tells of a server or of a copy that did not go. */
static void guards_say(gzp_chain_t *c)
{
    gz_chainw_guard_stats s;
    gz_chainw_stats all;
    if (!c->n_guards) return;
    for (size_t i = 0; i < c->n_guards && gz_chainw_guard_stats_get(c->w, i, &s); i++) {
        const gz_chainw_guard_stats *o = &c->guard_seen[i];
        if (s.told == o->told && s.unverified == o->unverified && s.rejected == o->rejected && s.given_up == o->given_up &&
            s.evicted == o->evicted && s.refused == o->refused && s.wrong_network == o->wrong_network)
            continue;
        gzp_log("chain-guard server=%zu looks=%llu failed=%llu unverified=%llu told=%llu sent=%llu rejected=%llu "
                "given_up=%llu evicted=%llu refused=%llu waiting=%zu wrong_network=%d", i, (unsigned long long)s.looks,
                (unsigned long long)s.failed, (unsigned long long)s.unverified, (unsigned long long)s.told,
                (unsigned long long)s.sent, (unsigned long long)s.rejected, (unsigned long long)s.given_up,
                (unsigned long long)s.evicted, (unsigned long long)s.refused, s.waiting, s.wrong_network ? 1 : 0);
        c->guard_seen[i] = s;
    }
    gz_chainw_stats_get(c->w, &all);
    if (all.unguarded != c->unguarded_seen) gzp_log("chain-unguarded outputs=%llu", (unsigned long long)all.unguarded);
    c->unguarded_seen = all.unguarded;
}

/* Asks again for what was refused, lane by lane, oldest first; stops at the
 * first that is refused again, so the order of requests is kept. */
int gzp_chain_retry(gzp_chain_t *c)
{
    size_t done = 0;
    uint64_t mm = 0;
    int answered = 0;
    if (!c->active) return 0;
    if (gzp_csrc_mempool_take(c, &answered, &mm) && c->mempool_answer) c->mempool_answer(c->mempool_ctx, answered, mm);
    /* a swap of sources whose new sources have synced to the tip told: made now if nothing waits on the old
     * worker (csrc.h; D-chainwire-6) */
    gzp_csrc_turn(c);
    if (!c->active) return -1;
    guards_say(c);
    while (done < c->n_backlog && !again_waits(c, &c->backlog[done])) {
        int rc = ask(c, &c->backlog[done]);
        if (rc != GZ_CHAINW_OK) {
            int k = refused(c, &c->backlog[done], rc);
            if (k < 0) return k;
            break;
        }
        taken(c, &c->backlog[done]);
        c->n_lane[c->backlog[done].lane]--;
        done++;
    }
    if (done) {
        memmove(c->backlog, c->backlog + done, (c->n_backlog - done) * sizeof *c->backlog);
        c->n_backlog -= done;
        gzp_log("chain-backlog asked=%zu left=%zu", done, c->n_backlog);
    }
    return 0;
}

/* How many requests a lane holds: the answers' a quarter (four channels' penalties are 176 at most), the others' all. */
static size_t lane_room(const gzp_chain_t *c, int lane)
{
    return lane == GZP_LANE_ANSWER ? (c->backlog_cap + 3) / 4 : c->backlog_cap;
}

/* Takes the request at `i` out, not asked. */
static void backlog_drop(gzp_chain_t *c, size_t i, const char *why)
{
    gzp_log("chain-broadcast-dropped id=%llu why=%s", (unsigned long long)c->backlog[i].id, why);
    req_free(&c->backlog[i]);
    c->n_lane[c->backlog[i].lane]--;
    c->n_backlog--;
    memmove(&c->backlog[i], &c->backlog[i + 1], (c->n_backlog - i) * sizeof *c->backlog);
}

/* A request: asked now unless one of its lane or of a lane before it waits
 * (the order is kept), else kept. 0, or -1: fatal. Takes the copy in r->tx.
 * [DEVIATION] D-guard-4: with guards only a full lane of watches is fatal. A
 * full lane of answers lets its oldest go (what is newest pays most;
 * D-fix427r-3: a condition before larger balances, MILESTONE-PLAN.md 9), and of
 * what else is sent the newcomer is not kept: written, and for a guard's
 * server still sent by the guard. THE LAST LANE (pchain.h) is the same with
 * and without guards: full, the newcomer is left out, said, never fatal. */
static int submit(gzp_chain_t *c, gzp_chain_req_t *r)
{
    int rc = GZ_CHAINW_BUSY;
    size_t at = 0;
    if (!c->n_guards && r->lane != GZP_LANE_AGAIN) r->lane = GZP_LANE_WATCH;
    for (int l = 0; l <= r->lane; l++) at += c->n_lane[l];
    if (at == 0 && !again_waits(c, r)) {
        rc = ask(c, r);
        if (rc == GZ_CHAINW_OK) {
            taken(c, r);
            return 0;
        }
        int k = refused(c, r, rc);
        if (k < 0) {
            req_free(r);
            return k;
        }
    }
    if (c->n_lane[r->lane] >= lane_room(c, r->lane)) {
        if (r->lane == GZP_LANE_AGAIN) {   /* the node offers it again at the next tip */
            char hex[65];
            gz_hash_to_hex(r->txid, hex);
            gzp_log("chain-resend-left-out id=%llu txid=%s held=%zu", (unsigned long long)r->id, hex, c->n_lane[r->lane]);
            req_free(r);
            return 1;
        }
        if (r->lane == GZP_LANE_WATCH) {
            c->why = "chain-backlog-full";
            gzp_log("chain-backlog-full held=%zu", c->n_backlog);
            req_free(r);
            return -1;
        }
        if (r->lane == GZP_LANE_SEND) {
            gzp_log("chain-broadcast-dropped id=%llu why=backlog-full", (unsigned long long)r->id);
            req_free(r);
            return 1;
        }
        backlog_drop(c, c->n_lane[GZP_LANE_WATCH], "newer-answers");
        at--;
    }
    memmove(&c->backlog[at + 1], &c->backlog[at], (c->n_backlog - at) * sizeof *c->backlog);
    c->backlog[at] = *r;
    c->n_backlog++;
    c->n_lane[r->lane]++;
    gzp_log("chain-busy kind=%d held=%zu", r->kind, c->n_backlog);
    return 0;
}

static struct gzp_chain_watch *watch_find(const gzp_chain_t *c, int is_tx, const uint8_t txid[32], uint32_t vout)
{
    for (size_t i = 0; c->watches && i < c->n_watches; i++) {
        struct gzp_chain_watch *w = &c->watches[i];
        if (w->is_tx == is_tx && !memcmp(w->txid, txid, 32) && (is_tx || w->vout == vout)) return w;
    }
    return NULL;
}

/* A channel's output is the guards' in the call that watches it: no request, so nothing holds it up. 1: they have it. */
static int guard_set(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout)
{
    return gz_chainw_guard(c->w, txid, vout, false) == GZ_CHAINW_OK;
}

/* A place is free: for a channel's output that found none (a new channel watched before the old one is dropped). */
static void guard_rest(gzp_chain_t *c)
{
    for (size_t i = 0; i < c->n_watches; i++) {
        struct gzp_chain_watch *w = &c->watches[i];
        if (w->first && !w->guarded && !(w->guarded = guard_set(c, w->txid, w->vout))) return;
    }
}

/* The watch table: set (or set again, its depth and tag the newest), or dropped. */
static void watch_note(gzp_chain_t *c, int is_tx, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen,
                       int first, int guarded, int drop)
{
    struct gzp_chain_watch *w = watch_find(c, is_tx, txid, vout);
    if (!c->watches) return;
    if (drop) {
        if (w) *w = c->watches[--c->n_watches];
        return;
    }
    if (!w) {
        if (c->n_watches == GZP_MAX_WATCHES) return;   /* the worker refuses more anyway (FULL) */
        w = &c->watches[c->n_watches++];
    }
    w->first = first;
    w->guarded = guarded;
    w->is_tx = is_tx;
    memcpy(w->txid, txid, 32);
    w->vout = vout;
    w->depth = depth;
    w->gen = gen;
}

int gzp_chain_watch_tx(gzp_chain_t *c, const uint8_t txid[32], uint32_t depth, uint32_t gen)
{
    gzp_chain_req_t r;
    int rc;
    if (!c->active) {
        gzpc_watch(GZPC_WATCH_TX, txid, 0, 0, 1, depth, gen, GZPC_NO_CHAIN);
        return 0;
    }
    memset(&r, 0, sizeof r);
    r.kind = REQ_WATCH_TX;
    memcpy(r.txid, txid, 32);
    r.depth = depth;
    r.gen = gen;                 /* the watch's tag, in the same request (review A of #132, L1) */
    rc = submit(c, &r);
    if (rc == 0) watch_note(c, 1, txid, 0, depth, gen, 0, 0, 0);
    gzpc_watch(GZPC_WATCH_TX, txid, 0, 0, 1, depth, gen, rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
    return rc;
}

static int watch_outpoint(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen, int first)
{
    gzp_chain_req_t r;
    const struct gzp_chain_watch *had;
    int rc, guarded;
    if (!c->active) {
        gzpc_watch(GZPC_WATCH_OUTPOINT, txid, 1, vout, 1, depth, gen, GZPC_NO_CHAIN);
        return 0;
    }
    had = watch_find(c, 0, txid, vout);
    first = first || (had && had->first);   /* kept when set again without it */
    guarded = first && guard_set(c, txid, vout);
    memset(&r, 0, sizeof r);
    r.kind = REQ_WATCH_OUTPOINT;
    memcpy(r.txid, txid, 32);
    r.vout = vout;
    r.depth = depth;
    r.gen = gen;
    rc = submit(c, &r);
    if (rc == 0) watch_note(c, 0, txid, vout, depth, gen, first, guarded, 0);
    gzpc_watch(GZPC_WATCH_OUTPOINT, txid, 1, vout, 1, depth, gen, rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
    return rc;
}

int gzp_chain_watch_outpoint(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen)
{
    return watch_outpoint(c, txid, vout, depth, gen, 0);
}

int gzp_chain_watch_channel(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen)
{
    char hex[65];
    gzp_hex(txid, 32, hex);   /* internal order, as watch-outpoint */
    gzp_log("chain-watch-channel txid=%s vout=%u guards=%zu", hex, (unsigned)vout, c->n_guards);
    return watch_outpoint(c, txid, vout, depth, gen, 1);
}

int gzp_chain_unwatch(gzp_chain_t *c, int is_tx, const uint8_t txid[32], uint32_t vout)
{
    gzp_chain_req_t r;
    const struct gzp_chain_watch *had;
    int rc;
    if (!c->active) {
        gzpc_watch(GZPC_UNWATCH, txid, !is_tx, vout, 0, 0, 0, GZPC_NO_CHAIN);
        return 0;
    }
    memset(&r, 0, sizeof r);
    r.kind = is_tx ? REQ_UNWATCH_TX : REQ_UNWATCH_OUTPOINT;
    memcpy(r.txid, txid, 32);
    r.vout = vout;
    had = is_tx ? NULL : watch_find(c, 0, txid, vout);
    if (had && had->guarded && gz_chainw_unguard(c->w, txid, vout) != GZ_CHAINW_OK) gzp_log("chain-unguard-failed");
    rc = submit(c, &r);
    if (rc == 0) watch_note(c, is_tx, txid, vout, 0, 0, 0, 0, 1);
    guard_rest(c);
    gzpc_watch(GZPC_UNWATCH, txid, !is_tx, vout, 0, 0, 0, rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
    return rc;
}

/* A copy for each server's guard, now: neither the backlog nor the engine's slots, which another server can hold up,
 * are waited for. How many guards have it, and whether it answers a breach. */
static gz_chainw_copy_info guards_copy(gzp_chain_t *c, const uint8_t *tx, size_t len, const char *hex)
{
    gz_chainw_copy_info in;
    memset(&in, 0, sizeof in);
    if (!c->n_guards) return in;
    if (gz_chainw_copy(c->w, tx, len, &in) != GZ_CHAINW_OK) gzp_log("broadcast-copy-failed txid=%s", hex);
    if (in.evicted || in.refused)
        gzp_log("broadcast-copy-full txid=%s held=%zu evicted=%zu refused=%zu", hex, in.held, in.evicted, in.refused);
    return in;
}

/* A guard's telling comes every ten minutes, and with it every penalty again, however slowly the engine sends beside a
 * server that hangs. So with guards one that still waits in the backlog is not queued twice, and past three quarters of
 * its lane one that is no answer to a breach is left to the guards when every configured server has the copy: a guard
 * whose queue is full, or a source without one, leaves its server to the worker ([DEVIATION] D-guard-4). No result
 * follows either: it is advice (event.h). 1: it is not queued. */
static int backlog_spares(gzp_chain_t *c, const uint8_t *tx, size_t len, const gz_chainw_copy_info *in,
                          const char *hex)
{
    for (size_t i = 0; i < c->n_backlog; i++) {
        const gzp_chain_req_t *q = &c->backlog[i];
        if (q->kind == REQ_BROADCAST && q->len == len && memcmp(q->tx, tx, len) == 0) {
            if (in->answers && q->awaited) continue;   /* its id must have its result: the answer waits beside it */
            if (in->answers && q->lane == GZP_LANE_SEND) {   /* sent before any server showed the breach: it moves up */
                backlog_drop(c, i, "moves-up");
                return 0;
            }
            gzp_log("broadcast-waits-already id=%llu txid=%s", (unsigned long long)q->id, hex);
            return 1;
        }
    }
    if (in->answers || in->held < c->n_src || c->n_lane[GZP_LANE_SEND] < c->backlog_cap - c->backlog_cap / 4) return 0;
    gzp_log("broadcast-guards-only txid=%s held=%zu", hex, c->n_backlog);
    return 1;
}

/* THE LAST LANE (pchain.h): a penalty a tip sends again is not kept twice, wherever the one that waits is; and one
 * that waits in the last lane leaves it when the same bytes are sent by a report (its breach is confirmed now, or a
 * server shows it), to be queued where such a broadcast goes. With one server any other broadcast that waits in the one
 * line is not kept twice either (with guards: backlog_spares). 1: it is not queued. */
static int again_spares(gzp_chain_t *c, const uint8_t *tx, size_t len, int again, const char *hex)
{
    for (size_t i = 0; i < c->n_backlog; i++) {
        const gzp_chain_req_t *q = &c->backlog[i];
        if (q->kind != REQ_BROADCAST || q->len != len || memcmp(q->tx, tx, len) != 0) continue;
        if (again) {
            gzp_log("resend-waits-already id=%llu txid=%s", (unsigned long long)q->id, hex);
            return 1;
        }
        if (q->lane == GZP_LANE_AGAIN) {
            backlog_drop(c, i, "resend-moves-up");
            return 0;
        }
        if (!c->n_guards) {
            gzp_log("broadcast-waits-already id=%llu txid=%s", (unsigned long long)q->id, hex);
            return 1;
        }
    }
    return 0;
}

static int broadcast_in(gzp_chain_t *c, const uint8_t *tx, size_t len, int again, uint64_t *id)
{
    gzp_chain_req_t r;
    uint8_t txid[32];
    char hex[65];
    gz_chainw_copy_info copies;
    if (id) *id = 0;
    if (!c->active) {
        gzp_log("broadcast-dropped len=%zu why=no-chain", len);
        gzpc_broadcast(NULL, NULL, len, 0, GZPC_NO_CHAIN);
        return 0;
    }
    if (!gz_network_is_test(c->network)) { /* never reached: options.c refuses mainnet */
        gzp_log("broadcast-refused why=mainnet");
        return 0;
    }
    if (len > GZ_TX_MAX_BYTES || !gz_txid_from_raw(tx, len, txid)) {
        /* The node is told, as advice, that this was not sent. */
        if (c->n_refused == sizeof c->refused_txids / sizeof c->refused_txids[0]) {
            gzp_log("broadcast-refused-full");
            return -1;
        }
        memset(c->refused_txids[c->n_refused++], 0, 32);
        gzp_log("broadcast-refused len=%zu why=not-a-transaction", len);
        gzpc_broadcast(NULL, NULL, len, 0, GZPC_REFUSED);
        return 0;
    }
    gz_hash_to_hex(txid, hex);
    if (!id && again_spares(c, tx, len, again, hex)) {
        gzpc_broadcast(txid, NULL, len, gzpc_vsize(tx, len), GZPC_QUEUED);
        return 0;
    }
    /* no copy of a penalty sent again: the guards hold what answers a breach a server shows, sent at its report */
    memset(&copies, 0, sizeof copies);
    if (!again) copies = guards_copy(c, tx, len, hex);
    /* a package's parent (`id` asked for) is always queued: its child waits for its result */
    if (c->n_guards && !id && backlog_spares(c, tx, len, &copies, hex)) {
        gzpc_broadcast(txid, NULL, len, gzpc_vsize(tx, len), GZPC_QUEUED);
        return 0;
    }
    memset(&r, 0, sizeof r);
    r.kind = REQ_BROADCAST;
    r.awaited = id != NULL;
    r.lane = copies.answers && !id ? GZP_LANE_ANSWER : GZP_LANE_SEND;
    if (again) r.lane = GZP_LANE_AGAIN;
    memcpy(r.txid, txid, 32);
    r.id = ++c->next_id;
    if (!(r.tx = malloc(len))) return -1;
    memcpy(r.tx, tx, len);
    r.len = len;
    if (id) *id = r.id;
    gzp_log("broadcast-queued id=%llu txid=%s", (unsigned long long)r.id, hex);
    {
        int rc = submit(c, &r);
        if (rc > 0 && id) *id = 0;   /* not kept: no result will come */
        gzpc_broadcast(txid, NULL, len, gzpc_vsize(tx, len), rc == 0 || (rc > 0 && copies.held) ? GZPC_QUEUED : GZPC_FAILED);
        return rc < 0 ? rc : 0;
    }
}

int gzp_chain_broadcast(gzp_chain_t *c, const uint8_t *tx, size_t len, uint64_t *id)
{
    return broadcast_in(c, tx, len, 0, id);
}

int gzp_chain_broadcast_again(gzp_chain_t *c, const uint8_t *tx, size_t len)
{
    return broadcast_in(c, tx, len, 1, NULL);
}

int gzp_chain_broadcast_package(gzp_chain_t *c, const uint8_t *txs, size_t len, size_t parent_len)
{
    gzp_chain_req_t r;
    uint8_t ptxid[32], ctxid[32];
    char hex[65], hex2[65];
    if (!c->active) {
        gzp_log("package-dropped len=%zu why=no-chain", len);
        gzpc_broadcast(NULL, NULL, len, 0, GZPC_NO_CHAIN);
        return 0;
    }
    if (!gz_network_is_test(c->network)) { /* never reached: options.c refuses mainnet */
        gzp_log("package-refused why=mainnet");
        return 0;
    }
    if (parent_len == 0 || parent_len >= len || parent_len > GZ_TX_MAX_BYTES || len - parent_len > GZ_TX_MAX_BYTES ||
        !gz_txid_from_raw(txs, parent_len, ptxid) || !gz_txid_from_raw(txs + parent_len, len - parent_len, ctxid)) {
        /* As for a broadcast: the node is told, as advice, that neither was sent. */
        if (c->n_refused + 2 > sizeof c->refused_txids / sizeof c->refused_txids[0]) {
            gzp_log("broadcast-refused-full");
            return -1;
        }
        memset(c->refused_txids[c->n_refused++], 0, 32);
        memset(c->refused_txids[c->n_refused++], 0, 32);
        gzp_log("package-refused len=%zu why=not-a-transaction", len);
        gzpc_broadcast(NULL, NULL, len, 0, GZPC_REFUSED);
        return 0;
    }
    memset(&r, 0, sizeof r);
    r.kind = REQ_PACKAGE;
    r.lane = GZP_LANE_SEND;
    r.id = ++c->next_id;
    if (!(r.tx = malloc(len))) return -1;
    memcpy(r.tx, txs, len);
    r.len = len;
    r.parent_len = parent_len;
    gz_hash_to_hex(ptxid, hex);
    gz_hash_to_hex(ctxid, hex2);
    gzp_log("package-queued id=%llu parent=%s child=%s", (unsigned long long)r.id, hex, hex2);
    {
        int rc = submit(c, &r);
        gzpc_broadcast(ptxid, ctxid, len, gzpc_vsize(txs, parent_len) + gzpc_vsize(txs + parent_len, len - parent_len),
                       rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
        return rc < 0 ? rc : 0;
    }
}

/* The fallback (action.h, PACKAGES): no server has a package endpoint, so
 * the two go as two broadcasts, the parent first. */
static int package_fallback(gzp_chain_t *c, size_t k)
{
    int st;
    uint64_t pid = 0;
    gzp_log("package-fallback id=%llu why=no-package-relay", (unsigned long long)c->pkgs[k].id);
    st = gzp_chain_broadcast(c, c->pkgs[k].txs, c->pkgs[k].parent_len, &pid);
    if (st != 0 || pid == 0) {
        free(c->pkgs[k].txs);
        c->pkgs[k] = c->pkgs[--c->n_pkgs];
        return st;
    }
    /* The child waits here for the parent's final result. */
    c->pkgs[k].fallback = 1;
    c->pkgs[k].parent_id = pid;   /* L-2 of #130: the id the call assigned */
    return 0;
}

/* A broadcast's final result: if it was a fallback's parent, its child goes
 * now. 0, or -1: fatal. */
static int fallback_child(gzp_chain_t *c, uint64_t id, gz_broadcast_outcome_t parent)
{
    size_t k;
    uint8_t *txs;
    size_t len, pl;
    int st;
    for (k = 0; k < c->n_pkgs; k++)
        if (c->pkgs[k].fallback && c->pkgs[k].parent_id == id) break;
    if (k == c->n_pkgs) return 0;
    txs = c->pkgs[k].txs;
    len = c->pkgs[k].len;
    pl = c->pkgs[k].parent_len;
    c->pkgs[k] = c->pkgs[--c->n_pkgs];
    if (parent == GZ_BROADCAST_REFUSED) {
        /* Not sent: a child of a refused parent is refused too, and would
         * only count twice (L-1 of #130). Its result says so, after the
         * parent's (two results, action.h, PACKAGES). */
        c->pend = 1;
        gz_txid_from_raw(txs + pl, len - pl, c->pend_txid);
        c->pend_outcome = (int)GZ_BROADCAST_REFUSED;
        snprintf(c->pend_reason, sizeof c->pend_reason, "not sent: the parent was refused");
        c->pend_class = GZ_REFUSAL_OTHER;
        gzp_log("package-child-not-sent id=%llu why=parent-refused", (unsigned long long)id);
        free(txs);
        return 0;
    }
    st = gzp_chain_broadcast(c, txs + pl, len - pl, NULL);
    free(txs);
    return st;
}

static gz_broadcast_outcome_t outcome_of(gz_chainw_outcome o)
{
    switch (o) {
    case GZ_CHAINW_ACCEPTED:
    case GZ_CHAINW_ALREADY_KNOWN: return GZ_BROADCAST_ACCEPTED;
    case GZ_CHAINW_UNREACHABLE: return GZ_BROADCAST_UNREACHABLE;
    default: return GZ_BROADCAST_REFUSED;
    }
}

static const char *outcome_word(gz_broadcast_outcome_t o)
{
    return o == GZ_BROADCAST_ACCEPTED ? "accepted" : o == GZ_BROADCAST_UNREACHABLE ? "unreachable" : "refused";
}

/* 1 if `s` holds `w`, ASCII case ignored. */
static int has_word(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (; *s; s++) {
        size_t k = 0;
        while (k < n && s[k] && (s[k] | 0x20) == (w[k] | 0x20)) k++;
        if (k == n) return 1;
    }
    return 0;
}

uint8_t gzp_refusal_class(const char *why)
{
    /* "mempool full": accepted, then trimmed at once for its rate (fix round 3, revkp3b L5) */
    static const char *const fee[] = { "min relay fee not met", "mempool min fee not met", "insufficient fee",
                                       "insufficient feerate", "insufficient anti-dos fees", "fee-too-low",
                                       "fee too low", "feerate too low", "mempool full" };
    if (!why || !*why) return GZ_REFUSAL_OTHER;
    if (!strcmp(why, "fee")) return GZ_REFUSAL_FEE;
    if (!strcmp(why, "nonfinal") || has_word(why, "non-final") || has_word(why, "non-bip68-final"))
        return GZ_REFUSAL_NON_FINAL;
    /* before missing inputs: a package's words name the parent's fee refusal and then the child's missing
     * input (its parent was not taken) */
    for (size_t k = 0; k < sizeof fee / sizeof fee[0]; k++)
        if (has_word(why, fee[k])) return GZ_REFUSAL_FEE;
    if (!strcmp(why, "missing") || has_word(why, "missingorspent") || has_word(why, "missing-inputs")
        || has_word(why, "missing inputs"))
        return GZ_REFUSAL_MISSING_INPUTS;
    return GZ_REFUSAL_OTHER;
}

uint8_t gzp_package_class(const char *parent, const char *child, const char *msg)
{
    uint8_t k;
    if (parent && *parent && (k = gzp_refusal_class(parent)) != GZ_REFUSAL_OTHER) return k;
    if (child && *child && (k = gzp_refusal_class(child)) != GZ_REFUSAL_OTHER) return k;
    return gzp_refusal_class(msg);
}

/* The reason bytes and the class `cls` of a refused result. */
static void reason_class(gzp_chain_t *c, gz_event_t *ev, const char *why, uint8_t cls)
{
    size_t n = strlen(why);
    if (n > sizeof c->reason - 1) n = sizeof c->reason - 1;
    memcpy(c->reason, why, n);
    c->reason[n] = 0;
    ev->u.chain.reason.data = (const uint8_t *)c->reason;
    ev->u.chain.reason.len = n;
    ev->u.chain.refusal = cls;                          /* B0-1 fix round 2: the class, not 0 */
    gzp_log("chain-refusal-class class=%u", (unsigned)ev->u.chain.refusal);
}

static void reason_bytes(gzp_chain_t *c, gz_event_t *ev, const char *why)
{
    reason_class(c, ev, why, gzp_refusal_class(why));
}

/* 1 if broadcast `id` is a fallback's lone parent (its child waits for its result). */
static int fallback_parent(const gzp_chain_t *c, uint64_t id)
{
    for (size_t k = 0; k < c->n_pkgs; k++)
        if (c->pkgs[k].fallback && c->pkgs[k].parent_id == id) return 1;
    return 0;
}

int gzp_chain_coin(gzp_chain_t *c, uint64_t id, const uint8_t txid[32], uint32_t vout)
{
    if (!c || !c->active || !c->w) return -1;
    return gz_chainw_coin(c->w, id, txid, vout) == GZ_CHAINW_OK ? 0 : -1;
}

int gzp_chain_take(gzp_chain_t *c, gz_event_t *ev)
{
    gz_chainw_event w;
    char hex[65], hex2[65];
    if (!c->active) return 0;
    memset(ev, 0, sizeof *ev);
    ev->kind = GZ_EVENT_CHAIN;
    if (c->pend) {   /* a package's child result, after its parent's */
        c->pend = 0;
        ev->u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
        memcpy(ev->u.chain.txid, c->pend_txid, 32);
        ev->u.chain.outcome = (gz_broadcast_outcome_t)c->pend_outcome;
        if (ev->u.chain.outcome == GZ_BROADCAST_REFUSED) reason_class(c, ev, c->pend_reason, c->pend_class);
        gz_hash_to_hex(c->pend_txid, hex);
        gzp_log("chain-broadcast-result txid=%s outcome=%s reason=%s package=child", hex, outcome_word(ev->u.chain.outcome),
                ev->u.chain.outcome == GZ_BROADCAST_REFUSED ? c->reason : "-");
        return 1;
    }
    if (c->n_refused) {
        c->n_refused--;
        ev->u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
        memcpy(ev->u.chain.txid, c->refused_txids[c->n_refused], 32);
        ev->u.chain.outcome = GZ_BROADCAST_REFUSED;
        reason_bytes(c, ev, "not a transaction");
        gzp_log("chain-broadcast-result txid=%064d outcome=refused reason=%s", 0, c->reason);
        return 1;
    }
    while (gz_chainw_take(c->w, &w)) {
        gz_hash_to_hex(w.txid, hex);
        switch (w.kind) {
        case GZ_CHAINW_TIP:
            if (c->have_tip && w.height == c->tip.height && !memcmp(w.block_hash, c->tip.hash, 32)) continue;
            if (c->dg_reorg) {   /* the tip after a reorganisation: from the one held before */
                c->dg_reorg = 0;
                gzpc_reorg(c->dg_from_height, c->dg_from_hash, w.height, w.block_hash,
                           c->dg_from_height >= c->dg_low ? c->dg_from_height - c->dg_low + 1 : 0);
            }
            if (c->have_tip_mu) pthread_mutex_lock(&c->tip_mu);
            c->have_tip = 1;
            c->tip.height = w.height;
            memcpy(c->tip.hash, w.block_hash, 32);
            if (c->have_tip_mu) pthread_mutex_unlock(&c->tip_mu);
            gzpc_tip(w.height, w.block_hash, (gz_chain_result)c->dg_state);
            gzp_log("chain-tip height=%u", w.height);
            ev->u.chain.kind = GZ_CHAIN_NEW_TIP;
            ev->u.chain.height = w.height;
            memcpy(ev->u.chain.block_hash, w.block_hash, 32);
            ev->u.chain.block_time = w.block_time;
            return 1;
        case GZ_CHAINW_TX_CONFIRMED:
            gzp_log("chain-tx-confirmed txid=%s conf=%u height=%u%s", hex, w.confirmations, w.height,
                    w.reorg ? " reorg" : "");
            ev->u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
            memcpy(ev->u.chain.txid, w.txid, 32);
            ev->u.chain.confirmations = w.confirmations;
            ev->u.chain.height = w.height;
            return 1;
        case GZ_CHAINW_TX_UNCONFIRMED:
            gzp_log("chain-tx-unconfirmed txid=%s", hex);
            ev->u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
            memcpy(ev->u.chain.txid, w.txid, 32);
            return 1;
        case GZ_CHAINW_OUTPOINT_SPENT:
            gz_hash_to_hex(w.outpoint_txid, hex2);
            gzp_log("chain-spent outpoint=%s:%u by=%s vin=%u conf=%u%s", hex2, w.outpoint_vout, hex, w.vin,
                    w.confirmations, w.replaced ? " replaced" : "");
            ev->u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
            memcpy(ev->u.chain.outpoint.txid, w.outpoint_txid, 32);
            ev->u.chain.outpoint.vout = w.outpoint_vout;
            memcpy(ev->u.chain.txid, w.txid, 32);
            ev->u.chain.confirmations = w.confirmations;
            ev->u.chain.height = w.confirmations ? w.height : 0;
            return 1;
        case GZ_CHAINW_SPEND_ONE_SOURCE:
            /* one source's verified spend (fix round 3): its own core kind, never an OUTPOINT_SPENT, so that
             * only the breach answer takes it (event.h) */
            gz_hash_to_hex(w.outpoint_txid, hex2);
            gzp_log("chain-spend-one-source outpoint=%s:%u by=%s vin=%u verified=1", hex2, w.outpoint_vout, hex, w.vin);
            ev->u.chain.kind = GZ_CHAIN_SPEND_ONE_SOURCE;
            memcpy(ev->u.chain.outpoint.txid, w.outpoint_txid, 32);
            ev->u.chain.outpoint.vout = w.outpoint_vout;
            memcpy(ev->u.chain.txid, w.txid, 32);
            ev->u.chain.confirmations = 0;
            ev->u.chain.height = 0;
            return 1;
        case GZ_CHAINW_BROADCAST:
            gzp_log("chain-broadcast id=%llu outcome=%s final=%d tries=%u", (unsigned long long)w.broadcast.id,
                    gz_chainw_outcome_name(w.broadcast.outcome), w.broadcast.final ? 1 : 0, w.broadcast.attempts);
            if (!w.broadcast.final) continue;
            if (!w.broadcast.package && c->inflight) c->inflight--;
            if (w.broadcast.id == c->again_id) again_clear(c);
            if (w.broadcast.package) {
                size_t k;
                gz_chainw_outcome po = w.broadcast.parent_outcome ? w.broadcast.parent_outcome : w.broadcast.outcome;
                gz_chainw_outcome co = w.broadcast.child_outcome ? w.broadcast.child_outcome : w.broadcast.outcome;
                for (k = 0; k < c->n_pkgs && (c->pkgs[k].fallback || c->pkgs[k].id != w.broadcast.id); k++)
                    ;
                if (w.broadcast.outcome == GZ_CHAINW_NO_PACKAGE_RELAY && k < c->n_pkgs) {
                    if (package_fallback(c, k) < 0)
                        gzp_log("package-fallback-failed id=%llu", (unsigned long long)w.broadcast.id);
                    continue;
                }
                if (k < c->n_pkgs) {
                    free(c->pkgs[k].txs);
                    c->pkgs[k] = c->pkgs[--c->n_pkgs];
                }
                /* The parent's result now, the child's next (action.h, PACKAGES). Each refusal is classed
                 * from the transactions' own words, the parent's first, then the pair's message (fix
                 * round 3, revkp3a M1): Core's message is "transaction failed" for a fee refusal. */
                {
                    uint8_t cls = gzp_package_class(w.broadcast.parent_reason, w.broadcast.child_reason,
                                                    w.broadcast.reason);
                    const char *pw = w.broadcast.parent_reason[0] ? w.broadcast.parent_reason : w.broadcast.reason;
                    const char *cw = w.broadcast.child_reason[0] ? w.broadcast.child_reason : pw;
                    c->pend = 1;
                    memcpy(c->pend_txid, w.txid, 32);
                    c->pend_outcome = (int)outcome_of(co);
                    snprintf(c->pend_reason, sizeof c->pend_reason, "%s", cw);
                    c->pend_class = cls;
                    ev->u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
                    memcpy(ev->u.chain.txid, w.broadcast.parent_txid, 32);
                    ev->u.chain.outcome = outcome_of(po);
                    if (ev->u.chain.outcome == GZ_BROADCAST_REFUSED) reason_class(c, ev, pw, cls);
                }
                gz_hash_to_hex(w.broadcast.parent_txid, hex2);
                gzp_log("chain-broadcast-result txid=%s outcome=%s package=parent", hex2,
                        outcome_word(ev->u.chain.outcome));
                return 1;
            }
            ev->u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
            memcpy(ev->u.chain.txid, w.txid, 32);
            switch (w.broadcast.outcome) {
            case GZ_CHAINW_ACCEPTED:
            case GZ_CHAINW_ALREADY_KNOWN: ev->u.chain.outcome = GZ_BROADCAST_ACCEPTED; break;
            case GZ_CHAINW_UNREACHABLE: ev->u.chain.outcome = GZ_BROADCAST_UNREACHABLE; break;
            default:
                ev->u.chain.outcome = GZ_BROADCAST_REFUSED;
                /* A fallback's lone parent (no server takes packages): its own refusal, a fee one included,
                 * says nothing of its child's bid, which was never sent, and no child can cure it without a
                 * package: never a fee refusal to the node (fix round 3, revkp3b M3). */
                if (fallback_parent(c, w.broadcast.id)) {
                    reason_class(c, ev, w.broadcast.reason, GZ_REFUSAL_OTHER);
                    gzp_log("chain-refusal-fallback-parent id=%llu", (unsigned long long)w.broadcast.id);
                } else {
                    reason_bytes(c, ev, w.broadcast.reason);
                }
                break;
            }
            /* What the node is handed, so a test can read it. */
            gzp_log("chain-broadcast-result txid=%s outcome=%s reason=%s", hex,
                    ev->u.chain.outcome == GZ_BROADCAST_ACCEPTED      ? "accepted"
                    : ev->u.chain.outcome == GZ_BROADCAST_UNREACHABLE ? "unreachable"
                                                                      : "refused",
                    ev->u.chain.outcome == GZ_BROADCAST_REFUSED ? c->reason : "-");
            /* After the parent's result: a fallback's child (M-a). */
            if (fallback_child(c, w.broadcast.id, ev->u.chain.outcome) < 0)
                gzp_log("package-fallback-failed id=%llu", (unsigned long long)w.broadcast.id);
            return 1;
        case GZ_CHAINW_SOURCES:
            gzp_log("chain-sources %s", gz_chain_result_name(w.sources));
            if ((int)w.sources != c->dg_state) {
                c->dg_state = (int)w.sources;
                gzpc_tip(c->tip.height, c->have_tip ? c->tip.hash : NULL, w.sources);
                gzp_csrc_changed(c);   /* the sources' state is shown (local-api.md 20.3, "sources disagree") */
            }
            continue;
        case GZ_CHAINW_REORG:
            /* No core event yet (spec/exit.md 3.2 asks for one): logged. */
            gzp_log("chain-reorg from=%u gone=%u", w.height, w.disconnected);
            if (!c->dg_reorg) {
                c->dg_reorg = 1;
                c->dg_from_height = c->tip.height;
                memcpy(c->dg_from_hash, c->tip.hash, 32);
                c->dg_low = w.height;
            } else if (w.height < c->dg_low) {
                c->dg_low = w.height;
            }
            continue;
        case GZ_CHAINW_COIN:   /* discovery's lookup (gzp_chain_coin): to its hook, never to the node */
            gzp_log("chain-coin id=%llu known=%d result=%s", (unsigned long long)w.coin.id, w.coin.known ? 1 : 0,
                    gz_chain_result_name(w.coin.result));
            if (c->coin_answer) c->coin_answer(c->coin_ctx, &w);
            continue;
        case GZ_CHAINW_TX_MEMPOOL:
            gzp_log("chain-tx-mempool txid=%s", hex);
            continue;
        case GZ_CHAINW_TX_EVICTED:
            gzp_log("chain-tx-evicted txid=%s", hex);
            continue;
        case GZ_CHAINW_TIP_SYNCED:
            gzp_log("chain-tip-synced height=%u", w.height);
            ev->u.chain.kind = GZ_CHAIN_TIP_SYNCED;
            ev->u.chain.height = w.height;
            memcpy(ev->u.chain.block_hash, w.block_hash, 32);
            return 1;
        case GZ_CHAINW_WATCH_PENDING:
            ev->u.chain.kind = GZ_CHAIN_WATCH_PENDING;
            ev->u.chain.gen = w.tag;
            if (w.outpoint_watch) {
                gz_hash_to_hex(w.outpoint_txid, hex2);
                gzp_log("chain-watch-pending outpoint=%s:%u result=%s", hex2, w.outpoint_vout,
                        gz_chain_result_name(w.sources));
                memcpy(ev->u.chain.outpoint.txid, w.outpoint_txid, 32);
                ev->u.chain.outpoint.vout = w.outpoint_vout;
            } else {
                gzp_log("chain-watch-pending tx=%s result=%s", hex, gz_chain_result_name(w.sources));
                ev->u.chain.is_tx = 1;
                memcpy(ev->u.chain.txid, w.txid, 32);
            }
            return 1;
        case GZ_CHAINW_WATCH_FAILED:
            ev->u.chain.kind = GZ_CHAIN_WATCH_FAILED;
            ev->u.chain.gen = w.tag;
            if (w.outpoint_watch) {
                gz_hash_to_hex(w.outpoint_txid, hex2);
                gzp_log("chain-watch-failed outpoint=%s:%u result=%s", hex2, w.outpoint_vout,
                        gz_chain_result_name(w.sources));
                memcpy(ev->u.chain.outpoint.txid, w.outpoint_txid, 32);
                ev->u.chain.outpoint.vout = w.outpoint_vout;
            } else {
                gzp_log("chain-watch-failed tx=%s result=%s", hex, gz_chain_result_name(w.sources));
                ev->u.chain.is_tx = 1;
                memcpy(ev->u.chain.txid, w.txid, 32);
            }
            return 1;
        case GZ_CHAINW_SYNCED:
            ev->u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
            ev->u.chain.gen = w.tag;
            if (w.outpoint_watch) {
                gz_hash_to_hex(w.outpoint_txid, hex2);
                gzp_log("chain-synced outpoint=%s:%u", hex2, w.outpoint_vout);
                memcpy(ev->u.chain.outpoint.txid, w.outpoint_txid, 32);
                ev->u.chain.outpoint.vout = w.outpoint_vout;
            } else {
                gzp_log("chain-synced tx=%s", hex);
                ev->u.chain.is_tx = 1;
                memcpy(ev->u.chain.txid, w.txid, 32);
            }
            return 1;
        case GZ_CHAINW_OUTPOINT_UNSPENT:
            /* A spender told before has left the chain and the mempools: the core is told, so that no engine
             * keeps counting the confirmations of a block that is gone (review rev2nd191 F1). */
            gz_hash_to_hex(w.outpoint_txid, hex2);
            gzp_log("chain-unspent outpoint=%s:%u was=%s", hex2, w.outpoint_vout, hex);
            ev->u.chain.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
            memcpy(ev->u.chain.outpoint.txid, w.outpoint_txid, 32);
            ev->u.chain.outpoint.vout = w.outpoint_vout;
            memcpy(ev->u.chain.txid, w.txid, 32);
            return 1;
        }
    }
    return 0;
}

/* why[0..cap), or standard error when why is NULL (the start: the person reads it there). */
static void complain(char *why, size_t cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (why && cap) {
        vsnprintf(why, cap, fmt, ap);
    } else {
        fputs("gazpacho: ", stderr);
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
    }
    va_end(ap);
}

#ifdef GZP_HAVE_CURL
static void client_fix_view(gzp_chain_client_t *k)
{
    k->view = k->multi.ops ? &k->multi : k->n_servers ? &k->servers[0] : NULL;
}

/* An Electrum server over TLS, its network checked: its key must be the one the person confirmed (pin=). With no
 * pin, the key it showed is named and the source refused, whatever a certificate authority says: the person checks
 * it and confirms it (D-chainwire-7, the safer choice of D-electrum2-3). 0, or GZP_EXIT_CHAIN with why. */
static int electrum_key_rule(const gz_chain *server, const gz_source_spec *s, gz_chain_result r, char *why, size_t cap)
{
    gz_electrum_state st;
    char addr[GZ_HOST_MAX + 8], hex[65];
    if (s->kind != GZ_SOURCE_ELECTRUM || !s->tls || !gz_electrum_get_state(server, &st)) return 0;
    gz_source_address(s, addr, sizeof addr);
    gzp_hex(st.cert_seen, 32, hex);
    if (st.cert_refused && st.cert_seen_known && s->pinned) {
        complain(why, cap, "the Electrum server %s showed another key, %s: refused until you confirm it", addr, hex);
        return GZP_EXIT_CHAIN;
    }
    if (!s->pinned && st.cert_seen_known) {
        complain(why, cap, "the Electrum server %s showed the key %s: check it with its operator, then confirm it "
                           "(pin=%s)", addr, hex, hex);
        return GZP_EXIT_CHAIN;
    }
    if (!s->pinned && r == GZ_CHAIN_OK) {
        complain(why, cap, "the Electrum server %s showed no key to confirm: refused", addr);
        return GZP_EXIT_CHAIN;
    }
    return 0;
}
#endif

void gzp_chain_source_id(const gz_source_spec *s, char *out, size_t cap)
{
    char addr[GZ_SOURCE_URL_MAX + 16], pin[65] = "-";
    gz_source_address(s, addr, sizeof addr);
    if (s->pinned) gzp_hex(s->pin, 32, pin);
    snprintf(out, cap, "%s|%s|%s|%s", gz_source_kind_name(s->kind), addr, s->operator_id, pin);
}

/* Whether src[0..n) is the set the acceptance was given for, source by source. Under accept_mu. */
static int acc_same_set(const gzp_chain_t *c, const gz_source_spec *src, size_t n)
{
    char id[GZ_SOURCE_URL_MAX + 160];
    if (n != c->acc.n) return 0;
    for (size_t i = 0; i < n; i++) {
        gzp_chain_source_id(&src[i], id, sizeof id);
        if (strcmp(id, c->acc.id[i]) != 0) return 0;
    }
    return 1;
}

/* Under accept_mu. */
static int acc_end_locked(gzp_chain_t *c, const char *why)
{
    if (!__atomic_load_n(&c->accept_now, __ATOMIC_ACQUIRE)) return 0;
    __atomic_store_n(&c->accept_now, 0, __ATOMIC_RELEASE);
    snprintf(c->acc.ended, sizeof c->acc.ended, "%s", why);
    c->acc.ended_count++;
    gzp_log("chain-one-source-ended why=%s", why);
    return 1;
}

int gzp_chain_accept_init(gzp_chain_t *c)
{
    if (c->have_accept_mu) return 0;
    if (pthread_mutex_init(&c->accept_mu, NULL) != 0) return -1;
    c->have_accept_mu = 1;
    return 0;
}

int gzp_chain_accept_end(gzp_chain_t *c, const char *why)
{
    int r;
    if (!c->have_accept_mu) return 0;
    pthread_mutex_lock(&c->accept_mu);
    r = acc_end_locked(c, why);
    pthread_mutex_unlock(&c->accept_mu);
    return r;
}

void gzp_chain_accept_record(gzp_chain_t *c, const gz_source_spec *src, size_t n, uint32_t answering,
                             uint32_t absent, const int *key_known, const uint8_t (*key)[32])
{
    if (!c->have_accept_mu || n > GZP_CHAIN_SERVERS) return;
    pthread_mutex_lock(&c->accept_mu);
    memset(&c->acc.key_known, 0, sizeof c->acc.key_known);
    c->acc.n = n;
    for (size_t i = 0; i < n; i++) {
        gzp_chain_source_id(&src[i], c->acc.id[i], sizeof c->acc.id[i]);
        if (key_known && key && key_known[i]) {
            c->acc.key_known[i] = 1;
            memcpy(c->acc.key[i], key[i], 32);
        }
    }
    c->acc.answering = answering;
    c->acc.absent = absent;
    c->acc.ended[0] = 0;
    __atomic_store_n(&c->accept_now, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&c->accept_mu);
}

/* gz_multi_config.accepted (through the client's trampoline): a set of one operator stands on the person's
 * acceptance of one source (D-chainwire-4); a set of two or more only in the case the person accepted (High A, fix
 * round 2): the same set, only the accepted sources answering and every one of the absent partners absent. Any
 * other case of one source answering ends the acceptance (a new one needs the passphrase again). A client over
 * another set (a pending set's) is simply refused. Called on the worker's and the loop's threads. */
bool gzp_chain_accept_check(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering, uint32_t absent)
{
    gzp_chain_t *c = ctx;
    bool ok = false;
    if (gzp_chain_operators(src, n) <= 1) return __atomic_load_n(&c->accept_one, __ATOMIC_ACQUIRE) != 0;
    if (!c->have_accept_mu || !__atomic_load_n(&c->accept_now, __ATOMIC_ACQUIRE)) return false;
    pthread_mutex_lock(&c->accept_mu);
    if (__atomic_load_n(&c->accept_now, __ATOMIC_ACQUIRE) && acc_same_set(c, src, n)) {
        if (answering != 0 && (answering & ~c->acc.answering) == 0 && (c->acc.absent & ~absent) == 0)
            ok = true;
        else
            (void)acc_end_locked(c, "another_source_alone");
    }
    pthread_mutex_unlock(&c->accept_mu);
    return ok;
}

/* gz_multi_config.answered: an absent partner answering again ends the acceptance at once. */
void gzp_chain_accept_answered(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering)
{
    gzp_chain_t *c = ctx;
    if (!c->have_accept_mu || !__atomic_load_n(&c->accept_now, __ATOMIC_ACQUIRE)) return;
    pthread_mutex_lock(&c->accept_mu);
    if (acc_same_set(c, src, n) && (answering & c->acc.absent) != 0) (void)acc_end_locked(c, "back");
    pthread_mutex_unlock(&c->accept_mu);
}

#ifdef GZP_HAVE_CURL
/* The comparing backend's callbacks, told this client's sources. */
static bool net_accepted(void *ctx, uint32_t answering, uint32_t absent)
{
    gzp_chain_net_t *net = ctx;
    return net->accepted && net->accepted(net->accept_ctx, net->src, net->n, answering, absent);
}

static void net_answered(void *ctx, uint32_t answering)
{
    gzp_chain_net_t *net = ctx;
    if (net->answered) net->answered(net->accept_ctx, net->src, net->n, answering);
}
#endif

uint8_t gzp_chain_alone_for(gz_source_kind kind)
{
    return kind == GZ_SOURCE_OWN_NODE ? GZ_MULTI_ALONE_INCLUSION : GZ_MULTI_ALONE_NOTHING;
}

/* The operator of a source as the comparing backend counts it: its name, or else its host by the chain port's
 * rule (gz_operator_from_host: every name of this machine is one operator, a domain its last two labels). */
static void operator_of(const gz_source_spec *s, char *out, size_t cap)
{
    char host[GZ_HOST_MAX], op[GZ_OPERATOR_MAX];
    const char *h = s->host;
    if (s->operator_id[0]) {
        snprintf(out, cap, "op:%s", s->operator_id);
        return;
    }
    if (s->unix_path[0]) {
        snprintf(out, cap, "op:this-machine");
        return;
    }
    if (s->kind == GZ_SOURCE_ESPLORA) {
        const char *a = strstr(s->url, "://");
        size_t len;
        a = a ? a + 3 : s->url;
        len = a[0] == '[' ? strcspn(a, "]") + 1 : strcspn(a, ":/");
        if (len >= sizeof host) len = sizeof host - 1;
        memcpy(host, a, len);
        host[len] = 0;
        h = host;
    }
    if (gz_operator_from_host(h, op)) snprintf(out, cap, "op:%s", op);
    else snprintf(out, cap, "host:%s", h);
}

size_t gzp_chain_operators(const gz_source_spec *src, size_t n)
{
    char names[GZP_CHAIN_SERVERS][GZ_SOURCE_URL_MAX + 16];
    size_t ops = 0;
    for (size_t i = 0; i < n && i < GZP_CHAIN_SERVERS; i++) {
        int seen = 0;
        operator_of(&src[i], names[i], sizeof names[i]);
        for (size_t j = 0; j < i; j++) seen = seen || strcmp(names[i], names[j]) == 0;
        ops += !seen;
    }
    return ops;
}

int gzp_chain_client_open(gzp_chain_client_t *k, const gz_source_spec *src, size_t n, gz_network network, int check,
                          const gzp_chain_opts_t *opts, char *why, size_t cap)
{
#ifdef GZP_HAVE_CURL
    gz_esplora_config cfg;
    gz_http_curl_config hc;
    gz_source_options so;
    gz_chain_result r;
    size_t i, nu = 0, answered = 0;
    char addr[GZ_SOURCE_URL_MAX + 16];
    memset(k, 0, sizeof *k);
    if (n == 0 || n > GZP_CHAIN_SERVERS) {
        complain(why, cap, "from one to %d chain sources", GZP_CHAIN_SERVERS);
        return GZP_EXIT_USAGE;
    }
    if (!(k->net = calloc(1, sizeof *k->net))) return GZP_EXIT_FAILED;
    memset(&hc, 0, sizeof hc);
    if (!gz_http_curl_create(&k->net->http, &hc)) {
        free(k->net);
        k->net = NULL;
        complain(why, cap, "cannot set up HTTPS");
        return GZP_EXIT_CHAIN;
    }
    memcpy(k->net->src, src, n * sizeof *src);
    for (i = 0; i < n; i++)
        if (src[i].kind == GZ_SOURCE_ESPLORA) k->net->urls[nu++] = k->net->src[i].url;
    gzpc_http_wrap(&k->net->trace, &k->net->http, GZPC_CLIENT_CHAIN, &k->net->traced);
    gzpc_http_set_servers(&k->net->trace, k->net->urls, nu); /* kept with the client */
    memset(&so, 0, sizeof so);
    so.history_floor = opts ? opts->history_floor : 0;
    so.cred_roots = opts ? opts->cred_roots : NULL;
    so.n_cred_roots = opts ? opts->n_cred_roots : 0;
    for (i = 0; i < n; i++) {
        const gz_source_spec *sp = &k->net->src[i];
        gz_network seen = GZ_NET_INVALID;
        char w2[300];
        gz_source_address(sp, addr, sizeof addr);
        if (sp->kind == GZ_SOURCE_ESPLORA) {
            gz_esplora_config_default(&cfg);
            cfg.base_url = sp->url;
            /* one pace per server for all the program's clients of it (signet run 2) */
            cfg.pacer = gzp_chain_pacer(sp->url, network == GZ_NET_REGTEST);
            cfg.throttle_waits = GZP_THROTTLE_WAITS;   /* a 429 waited out (B22, F22) */
            /* Named by the user: two servers on one machine (or two names of one provider) can be told apart,
             * or put together. */
            if (sp->operator_id[0]) cfg.operator_id = sp->operator_id;
            r = gz_esplora_create(&cfg, &k->net->traced, &k->servers[i]);
            w2[0] = 0;
        } else {
            gz_source_spec use = *sp;
            /* An Electrum server over TLS whose key the person has not confirmed is opened with a pin no key has:
             * it answers nothing until confirmed (D-chainwire-7), and the key it shows is still read for the
             * person (the monitor's probe names it). */
            if (use.kind == GZ_SOURCE_ELECTRUM && use.tls && !use.pinned) {
                use.pinned = true;
                memset(use.pin, 0, sizeof use.pin);
            }
            r = gz_source_open(&use, network, &so, &k->links[i], &k->servers[i], w2, sizeof w2);
        }
        if (r != GZ_CHAIN_OK) {
            complain(why, cap, "chain source %s refused: %s%s%s", addr, gz_chain_result_name(r), w2[0] ? ": " : "",
                     w2);
            return GZP_EXIT_CHAIN;
        }
        k->n_servers = i + 1;
        if (!check) continue;
        r = gz_chain_identify_network(&k->servers[i], &seen);
        if (r == GZ_CHAIN_OK && seen != network) r = GZ_CHAIN_WRONG_NETWORK;
        if (r == GZ_CHAIN_WRONG_NETWORK) {
            complain(why, cap, "the chain source %s is on %s, not %s: refused", addr,
                     seen == GZ_NET_INVALID ? "an unknown network" : gz_network_name(seen), gz_network_name(network));
            return GZP_EXIT_CHAIN;
        }
        {
            /* A source that cannot be checked now (no answer, or an Electrum key not confirmed) does not stop the
             * start while another answers: it is left to the comparing backend, which checks its block 0 on first
             * use, and shown by the monitor; the start is "waiting" (rev415a M3). */
            char kw[300] = "";
            int key_bad = electrum_key_rule(&k->servers[i], sp, r, kw, sizeof kw) != 0;
            if (key_bad || r != GZ_CHAIN_OK) {
                gzp_log("chain-source-not-checked index=%zu address=%s why=%s", i, addr,
                        key_bad ? kw : gz_chain_result_name(r));
                if (!why) fprintf(stderr, "gazpacho: %s\n", key_bad ? kw : "a chain source did not answer");
            } else {
                answered++;
            }
        }
    }
    if (check && answered == 0) {
        complain(why, cap, "no chain source could be checked: none answered with its block 0 (and a key confirmed)");
        return GZP_EXIT_CHAIN;
    }
    if (n > 1) {
        gz_multi_config mc;
        gz_multi_config_default(&mc, network);
        mc.now_ms = k->net->http.now_ms;
        mc.clock_ctx = k->net->http.ctx;
        /* No automatic drop (D-chainwire-3, fix round 1): one operator's word stands only when the person accepted
         * it (an authenticated call), or for what the person's own node can stand behind. */
        for (i = 0; i < n; i++) mc.alone[i] = gzp_chain_alone_for(src[i].kind);
        k->net->n = n;
        if (opts) {
            k->net->accepted = opts->accepted;
            k->net->answered = opts->answered;
            k->net->accept_ctx = opts->accept_ctx;
        }
        mc.accepted = net_accepted;
        mc.answered = net_answered;
        mc.accept_ctx = k->net;
        /* a spend one source reports alone counts only with its signature verified (fix round 3) */
        mc.verify_spend = gzp_verify_spend;
        mc.verify_ctx = NULL;
        if ((r = gz_multi_create(&mc, k->servers, n, &k->multi)) != GZ_CHAIN_OK) {
            complain(why, cap, "the chain sources cannot be compared (%s): give sources on different hosts",
                     gz_chain_result_name(r));
            return GZP_EXIT_CHAIN;
        }
    }
    client_fix_view(k);
    return 0;
#else
    (void)k;
    (void)src;
    (void)n;
    (void)network;
    (void)check;
    (void)opts;
    complain(why, cap, "built without libcurl: only --no-chain is available");
    return GZP_EXIT_USAGE;
#endif
}

/* Frees one client: the backends, then the transports they use. */
void gzp_chain_client_close(gzp_chain_client_t *k)
{
    size_t i;
    if (k->multi.ops) gz_chain_destroy(&k->multi);
    for (i = 0; i < k->n_servers; i++)
        if (k->servers[i].ops) gz_chain_destroy(&k->servers[i]);
    k->n_servers = 0;
    k->view = NULL;
#ifdef GZP_HAVE_CURL
    for (i = 0; i < GZP_CHAIN_SERVERS; i++) gz_source_close(&k->links[i]);
    if (k->net) {
        gz_http_curl_destroy(&k->net->http);
        free(k->net);
    }
#endif
    k->net = NULL;
}
#define client_close gzp_chain_client_close

/* After the worker, whose guards use them, is gone. */
static void guards_close(gzp_chain_t *c)
{
    for (size_t i = 0; i < c->n_guards; i++) client_close(&c->guard_k[i]);
    free(c->guard_k);
    c->guard_k = NULL;
    c->n_guards = 0;
}

void gzp_chain_client_interrupt(gzp_chain_client_t *k, int on)
{
#ifdef GZP_HAVE_CURL
    if (k->net) gz_http_curl_interrupt(&k->net->http, on);
    for (size_t i = 0; i < GZP_CHAIN_SERVERS; i++) gz_source_interrupt(&k->links[i], on);
#else
    (void)k;
    (void)on;
#endif
}

#ifdef GZP_HAVE_CURL
/* The worker's interrupt: every transport of its client (HTTP, and each Electrum source's stream). */
static void client_interrupt(void *ctx, bool on)
{
    gzp_chain_client_interrupt(ctx, on);
}

/* The guards' clients, over c->src: how many. Nothing is sent. A source whose client cannot be opened has no guard,
 * and the worker watches as it always did ([OPTIONS] D-guard-6). */
static size_t guards_open(gzp_chain_t *c)
{
    memset(c->guard_seen, 0, sizeof c->guard_seen);
    c->unguarded_seen = 0;
    if (c->guard_k || c->n_src < 2) return c->n_guards;
    if (!(c->guard_k = calloc(c->n_src, sizeof *c->guard_k))) {
        gzp_log("chain-guards none why=memory");
        return 0;
    }
    for (size_t i = 0; i < c->n_src; i++) {
        gzp_chain_client_t *k = &c->guard_k[c->n_guards];
        char why[300] = "";
        if (gzp_chain_client_open(k, &c->src[i], 1, c->network, 0, &c->opts, why, sizeof why) != 0) {
            gzp_log("chain-guard-missing server=%zu why=%s", i, why[0] ? why : "failed");
            gzp_chain_client_close(k);
            continue;
        }
        client_fix_view(k);
        c->n_guards++;
    }
    gzp_log("chain-guards n=%zu servers=%zu", c->n_guards, c->n_src);
    return c->n_guards;
}

/* Starts a worker over `k` (the tip already told), with the program's sizes. */
static gz_chainw *worker_start(gzp_chain_t *c, gzp_chain_client_t *k)
{
    gz_chainw_config wc;
    gz_chainw_guard_source g[GZP_CHAIN_SERVERS];
    const gzp_chain_limits_t *lim = &c->lim;
    gz_chainw_config_default(&wc, k->view, c->network);
    wc.tip_poll_ms = c->poll_ms;
    wc.max_watches = GZP_MAX_WATCHES;
    if (wc.max_requests < wc.max_watches + GZ_CHAINW_MAX_BROADCASTS) wc.max_requests = wc.max_watches + GZ_CHAINW_MAX_BROADCASTS;
    if (lim->small) {
        wc.max_watches = 16;
        wc.max_requests = 16 + GZ_CHAINW_MAX_BROADCASTS;
    }
    if (lim->watches) {
        wc.max_watches = lim->watches;
        if (wc.max_requests < lim->watches + GZ_CHAINW_MAX_BROADCASTS)
            wc.max_requests = lim->watches + GZ_CHAINW_MAX_BROADCASTS;
    }
    c->max_watches = (uint32_t)wc.max_watches;
    wc.report_synced = true;   /* GZ_CHAIN_WATCH_SYNCED (action.h, WATCHES) */
    /* Links down to older confirmations, a few headers a pass: a deep one (a guarded funding read again after a
     * restart, spec/exit.md C-9) is told pending at once and holds back no other engine's synced tip, the exit
     * engine's among them (the recovery preview, local-api.md 15.6). At the servers' pace (esplora.c,
     * min_interval_ms) a pass of GZP_CHAIN_LINK_STEP headers takes a few seconds. */
    wc.link_step = GZP_CHAIN_LINK_STEP;
    /* one thread for each server, so that no other server holds up a breach answer (guard.h). None over a single
     * server: there is no other. */
    for (size_t i = 0, n = guards_open(c); i < n; i++) {
        g[i].chain = c->guard_k[i].view;
        g[i].interrupt = client_interrupt;
        g[i].interrupt_ctx = &c->guard_k[i];
    }
    wc.guards = g;
    wc.n_guards = c->n_guards;
    wc.verify_spend = gzp_verify_spend;
    wc.interrupt = client_interrupt;
    wc.interrupt_ctx = k;
    return gz_chainw_new(&wc);
}
#endif

int gzp_chain_open(gzp_chain_t *c, const char *const *urls, const char *const *operators, size_t n,
                   gz_network network, uint32_t poll_ms, const gzp_chain_limits_t *lim)
{
    gz_source_spec src[GZP_CHAIN_SERVERS];
    memset(src, 0, sizeof src);
    if (n == 0 || n > GZP_CHAIN_SERVERS) {
        gzp_chain_none(c, network);
        fprintf(stderr, "gazpacho: from one to %d chain servers\n", GZP_CHAIN_SERVERS);
        return GZP_EXIT_USAGE;
    }
    for (size_t i = 0; i < n; i++) {
        src[i].kind = GZ_SOURCE_ESPLORA;
        if (!urls[i] || strlen(urls[i]) > GZ_SOURCE_URL_MAX) {
            gzp_chain_none(c, network);
            fprintf(stderr, "gazpacho: a chain server address is at most %d characters\n", GZ_SOURCE_URL_MAX);
            return GZP_EXIT_USAGE;
        }
        snprintf(src[i].url, sizeof src[i].url, "%s", urls[i]);
        if (operators && operators[i]) {
            if (!gz_operator_name_valid(operators[i]) || strlen(operators[i]) >= sizeof src[i].operator_id) {
                gzp_chain_none(c, network);
                fprintf(stderr, "gazpacho: --chain-operator %s: lowercase letters, digits, '.' and '-'\n", operators[i]);
                return GZP_EXIT_USAGE;
            }
            snprintf(src[i].operator_id, sizeof src[i].operator_id, "%s", operators[i]);
        }
    }
    return gzp_chain_open_sources(c, src, n, network, poll_ms, lim, NULL);
}

int gzp_chain_open_sources(gzp_chain_t *c, const gz_source_spec *src, size_t n, gz_network network, uint32_t poll_ms,
                           const gzp_chain_limits_t *lim, const gzp_chain_opts_t *opts)
{
#ifdef GZP_HAVE_CURL
    gz_chain_result r;
    char hex[65];
    int rc;
    gzp_chain_none(c, network);
    /* Refuse mainnet whatever the caller asked: the program only ever runs
     * on a test network (options.c refuses --network mainnet already), and
     * the chain worker refuses it again. */
    if (!gz_network_is_test(network)) {
        fprintf(stderr, "gazpacho: refusing a chain view on %s\n", gz_network_name(network));
        return GZP_EXIT_USAGE;
    }
    if (n == 0 || n > GZP_CHAIN_SERVERS) {
        fprintf(stderr, "gazpacho: from one to %d chain sources\n", GZP_CHAIN_SERVERS);
        return GZP_EXIT_USAGE;
    }
    memcpy(c->src, src, n * sizeof *src);
    c->n_src = n;
    if (opts) c->opts = *opts;
    /* the comparing backend asks this chain whether one operator's word may stand (D-chainwire-3, fix round 1) */
    c->opts.accepted = gzp_chain_accept_check;
    c->opts.answered = gzp_chain_accept_answered;
    c->opts.accept_ctx = c;
    if (gzp_chain_accept_init(c) != 0) return GZP_EXIT_FAILED;
    __atomic_store_n(&c->accept_one, c->opts.accept_one ? 1 : 0, __ATOMIC_RELEASE);
    if (lim) c->lim = *lim;
    c->poll_ms = poll_ms;
    gzp_log("chain lookups-without-blocking=%d", gz_http_curl_async_dns() ? 1 : 0);
    /* Two clients, both made here, on this thread, before the worker starts:
     * the worker's, which only the worker calls once it runs, and the loop's
     * own for its lookups. One client shared by two threads corrupted the
     * heap (docs/notes/integration.md B11). */
    if ((rc = gzp_chain_client_open(&c->worker, c->src, n, network, 1, &c->opts, NULL, 0)) != 0 ||
        (rc = gzp_chain_client_open(&c->lookup, c->src, n, network, 0, &c->opts, NULL, 0)) != 0) {
        gzp_chain_close(c);
        return rc;
    }
    if ((r = gz_chain_tip_get(c->worker.view, &c->tip)) != GZ_CHAIN_OK && n > 1 &&
        gzp_chain_operators(c->src, n) < 2 && !c->opts.accept_one) {
        /* one operator's sources, its limit not accepted: no tip can ever stand, so this is the settings' fault,
         * not a source gone for now (two servers on this machine without names are one operator) */
        fprintf(stderr, "gazpacho: cannot read the chain tip: %s\n", gz_chain_result_name(r));
        gzp_chain_close(c);
        return GZP_EXIT_CHAIN;
    }
    if (r != GZ_CHAIN_OK && r != GZ_CHAIN_NO_QUORUM && r != GZ_CHAIN_UNREACHABLE && r != GZ_CHAIN_NEEDS_OTHER_SOURCE) {
        /* the sources answered and contradict each other (servers-disagree), or what they gave does not hold
         * (malformed, wrong network): not a source gone for now, so nothing starts on it (local-api.md 20.3.1) */
        fprintf(stderr, "gazpacho: cannot read the chain tip: %s\n", gz_chain_result_name(r));
        gzp_chain_close(c);
        return GZP_EXIT_CHAIN;
    }
    if (r != GZ_CHAIN_OK) {
        /* a source answered its block 0 but no tip stands (one source of two unreachable): the program starts
         * waiting, and the node is told a tip only once one stands (rev415a M3) */
        memset(&c->tip, 0, sizeof c->tip);
        c->have_tip = 0;
        gzp_log("chain-waiting why=%s", gz_chain_result_name(r));
    } else {
        c->have_tip = 1;
    }
    c->backlog_cap = c->lim.backlog ? c->lim.backlog : GZP_CHAIN_BACKLOG;
    /* one more than the lanes' room: a swap puts the one the worker held back into its lane (again_back) */
    if (!(c->backlog = calloc(GZP_LANES * c->backlog_cap + 1, sizeof *c->backlog)) ||
        !(c->watches = calloc(GZP_MAX_WATCHES, sizeof *c->watches))) {
        gzp_chain_close(c);
        return GZP_EXIT_FAILED;
    }
    if (pthread_mutex_init(&c->tip_mu, NULL) != 0) {
        gzp_chain_close(c);
        return GZP_EXIT_FAILED;
    }
    c->have_tip_mu = 1;
    if (!(c->w = worker_start(c, &c->worker))) {
        fprintf(stderr, "gazpacho: cannot start the chain worker\n");
        gzp_chain_close(c);
        return GZP_EXIT_FAILED;
    }
    c->active = 1;
    gz_hash_to_hex(c->tip.hash, hex);
    gzp_log("chain network=%s servers=%zu tip=%u hash=%s", gz_network_name(network), n, c->tip.height,
            c->have_tip ? hex : "-");
    for (size_t i = 0; i < n; i++) {
        char addr[GZ_SOURCE_URL_MAX + 16];
        gz_source_address(&c->src[i], addr, sizeof addr);
        gzp_log("chain-source index=%zu kind=%s address=%s", i, gz_source_kind_name(c->src[i].kind), addr);
    }
    /* the sources' status, and a later swap (csrc.h); a failure here leaves the chain working without it */
    if (gzp_csrc_start(c) != 0) gzp_log("chain-sources-status unavailable");
    return 0;
#else
    (void)src;
    (void)n;
    (void)poll_ms;
    (void)lim;
    (void)opts;
    gzp_chain_none(c, network);
    fprintf(stderr, "gazpacho: built without libcurl: only --no-chain is available\n");
    return GZP_EXIT_USAGE;
#endif
}

int gzp_chain_told_tip(gzp_chain_t *c, gz_chain_tip *out)
{
    int have;
    if (!c->have_tip_mu) return 0;
    pthread_mutex_lock(&c->tip_mu);
    have = c->have_tip;
    if (have) *out = c->tip;
    pthread_mutex_unlock(&c->tip_mu);
    return have;
}

#ifdef GZP_HAVE_CURL
/* A swap: the last lane's broadcast that the old worker held goes back to the front of its lane, for the new one: its
 * result will not come. Not if a tip asked for it again meanwhile: it is in the lane. It can go out once more than it
 * need: when the old worker had finished it and the result was not taken yet, or when a report asked for the same
 * bytes while the worker held it (again_spares compares with what waits only). The same transaction, which a server
 * refuses as known: harmless. */
static void again_back(gzp_chain_t *c)
{
    gzp_chain_req_t r;
    if (!c->again_id) return;
    memset(&r, 0, sizeof r);
    r.kind = REQ_BROADCAST;
    r.lane = GZP_LANE_AGAIN;
    r.id = c->again_id;
    r.len = c->again_len;
    r.tx = c->again_tx;
    c->again_tx = NULL;   /* the request's now */
    again_clear(c);
    c->inflight--;
    for (size_t i = 0; i < c->n_backlog; i++)
        if (c->backlog[i].len == r.len && memcmp(c->backlog[i].tx, r.tx, r.len) == 0) {
            req_free(&r);
            return;
        }
    (void)gz_txid_from_raw(r.tx, r.len, r.txid);
    memmove(&c->backlog[1], &c->backlog[0], c->n_backlog * sizeof *c->backlog);
    c->backlog[0] = r;
    c->n_backlog++;
    c->n_lane[GZP_LANE_AGAIN]++;
}
#endif

int gzp_chain_swap(gzp_chain_t *c, gzp_chain_client_t *worker, gzp_chain_client_t *lookup, const gz_source_spec *src,
                   size_t n)
{
#ifdef GZP_HAVE_CURL
    gz_chainw *nw;
    size_t i, set = 0;
    if (!c->active || !c->w) return -1;
    /* nothing may wait on the old worker: a broadcast without its final result, a package, a held request, a
     * result not yet taken. Except the last lane (pchain.h): under a flood it is never empty, and the person
     * changes servers because of the one that floods. It is kept for the new worker, nothing of it dropped. */
    if (c->inflight > (c->again_id != 0) || c->n_pkgs || c->n_backlog > c->n_lane[GZP_LANE_AGAIN] || c->pend || c->n_refused)
        return 0;
    /* the old worker is stopped first (joined: no event of it after this); the new one starts over the new client */
    gz_chainw_free(c->w);
    c->w = NULL;
    again_back(c);
    guards_close(c);
    client_close(&c->worker);
    client_close(&c->lookup);
    c->worker = *worker;
    c->lookup = *lookup;
    client_fix_view(&c->worker);
    client_fix_view(&c->lookup);
    memset(worker, 0, sizeof *worker);
    memset(lookup, 0, sizeof *lookup);
    memcpy(c->src, src, n * sizeof *src);
    c->n_src = n;
    if (!(nw = worker_start(c, &c->worker))) {
        /* cannot happen short of memory: the chain is off for this run, which stops the node's chain actions;
         * said once */
        c->active = 0;
        c->why = "chain-swap-failed";
        gzp_log("chain-swap-failed why=worker");
        return -1;
    }
    c->w = nw;
    /* the new worker starts with its sources taken as OK and tells only a change from that: the old set's state
     * (a disagreement, no quorum) is not the new set's, so it is reset here and shown */
    if (c->dg_state != GZ_CHAIN_OK) {
        c->dg_state = GZ_CHAIN_OK;
        gzp_log("chain-sources ok by=swap");
        gzpc_tip(c->tip.height, c->have_tip ? c->tip.hash : NULL, GZ_CHAIN_OK);
        gzp_csrc_changed(c);
    }
    /* every watch the node holds, with its tag, on the new worker (node.h rule 4's watches, without a restart) */
    for (i = 0; i < c->n_watches; i++) {
        struct gzp_chain_watch *wt = &c->watches[i];
        wt->guarded = wt->first && guard_set(c, wt->txid, wt->vout);
        int rc = wt->is_tx ? gz_chainw_watch_tx_tagged(c->w, wt->txid, wt->depth, 0, wt->gen)
                           : gz_chainw_watch_outpoint_tagged(c->w, wt->txid, wt->vout, wt->depth, 0, wt->gen);
        if (rc == GZ_CHAINW_OK) {
            set++;
        } else {
            gzp_chain_req_t r;
            memset(&r, 0, sizeof r);
            r.kind = wt->is_tx ? REQ_WATCH_TX : REQ_WATCH_OUTPOINT;
            memcpy(r.txid, wt->txid, 32);
            r.vout = wt->vout;
            r.depth = wt->depth;
            r.gen = wt->gen;
            size_t at = c->n_lane[GZP_LANE_WATCH];
            if (at < c->backlog_cap) {   /* asked again, in order, before the last lane */
                memmove(&c->backlog[at + 1], &c->backlog[at], (c->n_backlog - at) * sizeof *c->backlog);
                c->backlog[at] = r;
                c->n_backlog++;
                c->n_lane[GZP_LANE_WATCH]++;
            }
        }
    }
    gzp_log("chain-swap sources=%zu watches=%zu set=%zu held=%zu", n, c->n_watches, set, c->n_backlog);
    if (c->on_swap) c->on_swap(c->on_swap_ctx, c->src, c->n_src);   /* the wallet scan moves too (rev415b M-1) */
    return 1;
#else
    (void)c;
    (void)worker;
    (void)lookup;
    (void)src;
    (void)n;
    return -1;
#endif
}

int gzp_chain_show_outputs(gzp_chain_t *c, const uint8_t *script, size_t len)
{
    gz_chain_output outs[32];
    size_t n = 0, i;
    uint64_t total = 0;
    gz_chain_result r;
    /* the loop's own client: never the worker's, which the worker is using */
    if (!c->lookup.view) return -1;
    r = gz_chain_script_outputs(c->lookup.view, script, len, outs, 32, &n, NULL);
    if (r != GZ_CHAIN_OK) {
        gzp_log("wallet-outputs-failed why=%s", gz_chain_result_name(r));
        return -1;
    }
    for (i = 0; i < n; i++) total += outs[i].value;
    gzp_log("wallet-outputs count=%zu total_sat=%llu", n, (unsigned long long)total);
    return 0;
}

int gzp_chain_tip_known(void *ctx)
{
    const gzp_chain_t *c = ctx;
    return c && c->active && c->have_tip;
}

int gzp_chain_mempool_min(void *ctx, uint64_t *sat_per_kvb)
{
    gzp_chain_t *c = ctx;
    *sat_per_kvb = 0;
    if (!c || !c->active) return 0;
    return gzp_csrc_mempool_ask(c) == 0 ? GZP_WPORT_LATER : 0;
}

void gzp_chain_restart(gzp_chain_t *c)
{
    size_t i;
    /* Broadcasts still held are not sent and get no result: the new
     * incarnation sends again what it needs. Written, so a missing result
     * can be explained (review of PR 50, L3). */
    for (i = 0; i < c->n_backlog; i++)
        if (c->backlog[i].kind == REQ_BROADCAST || c->backlog[i].kind == REQ_PACKAGE)
            gzp_log("chain-broadcast-dropped id=%llu why=restart", (unsigned long long)c->backlog[i].id);
    backlog_clear(c);
    pkgs_clear(c);
    c->n_refused = 0;
    c->why = NULL;
    c->n_watches = 0;   /* the new incarnation sets its watches again (node.h rule 4) */
    c->inflight = 0;
    again_clear(c);
    if (c->active && c->w) {
        uint64_t g = gz_chainw_reset(c->w);
        gzp_log("chain-restart generation=%llu", (unsigned long long)g);
    }
}

void gzp_chain_close(gzp_chain_t *c)
{
    /* the sources' monitor first: it reads the tip and may hold clients of its own */
    gzp_csrc_stop(c);
    /* the worker next: it is the only user of its client's backends and transport */
    if (c->w) {
        guards_say(c);
        gz_chainw_free(c->w);
    }
    c->w = NULL;
    guards_close(c);
    if (c->backlog) backlog_clear(c);
    again_clear(c);
    pkgs_clear(c);
    free(c->backlog);
    c->backlog = NULL;
    client_close(&c->worker);
    client_close(&c->lookup);
    free(c->watches);
    c->watches = NULL;
    c->n_watches = 0;
    if (c->have_tip_mu) pthread_mutex_destroy(&c->tip_mu);
    c->have_tip_mu = 0;
    if (c->have_accept_mu) pthread_mutex_destroy(&c->accept_mu);
    c->have_accept_mu = 0;
    c->active = 0;
}

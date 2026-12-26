/* SPDX-License-Identifier: MIT */
/* The chain adapter. See pchain.h. */
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>

#ifdef GZP_HAVE_CURL
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_http.h"
#include "gazpacho/chain_multi.h"
#endif

#include "gazpacho/node.h"
#include "diag_chain.h"
#include "gzp.h"
#include "pchain.h"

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

enum { REQ_WATCH_TX = 1, REQ_WATCH_OUTPOINT, REQ_BROADCAST, REQ_UNWATCH_TX, REQ_UNWATCH_OUTPOINT, REQ_PACKAGE };

struct gzp_chain_req {
    int kind;
    uint8_t txid[32];
    uint32_t vout, depth;
    uint32_t gen; /* REQ_WATCH_*: the action's generation, the watch's tag */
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
    return c->active && c->n_backlog ? GZP_CHAIN_RETRY_MS : -1;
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

static void backlog_clear(gzp_chain_t *c)
{
    size_t i;
    for (i = 0; i < c->n_backlog; i++) req_free(&c->backlog[i]);
    c->n_backlog = 0;
}

/* One request to the worker. GZ_CHAINW_* */
static int ask(gzp_chain_t *c, const gzp_chain_req_t *r)
{
    switch (r->kind) {
    case REQ_WATCH_TX: return gz_chainw_watch_tx_tagged(c->w, r->txid, r->depth, 0, r->gen);
    case REQ_WATCH_OUTPOINT: return gz_chainw_watch_outpoint_tagged(c->w, r->txid, r->vout, r->depth, 0, r->gen);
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

/* A request the worker took: a package's bytes are kept for its fallback,
 * anything else is freed. */
static void taken(gzp_chain_t *c, gzp_chain_req_t *r)
{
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

/* Asks again for what was refused, oldest first; stops at the first that is
 * refused again, so the order of requests is kept. */
int gzp_chain_retry(gzp_chain_t *c)
{
    size_t done = 0;
    if (!c->active) return 0;
    while (done < c->n_backlog) {
        int rc = ask(c, &c->backlog[done]);
        if (rc != GZ_CHAINW_OK) {
            int k = refused(c, &c->backlog[done], rc);
            if (k < 0) return k;
            break;
        }
        taken(c, &c->backlog[done]);
        done++;
    }
    if (done) {
        memmove(c->backlog, c->backlog + done, (c->n_backlog - done) * sizeof *c->backlog);
        c->n_backlog -= done;
        gzp_log("chain-backlog asked=%zu left=%zu", done, c->n_backlog);
    }
    return 0;
}

/* A request: asked now unless older ones wait (the order is kept), else
 * kept. 0, or -1: fatal. Takes the copy in r->tx. */
static int submit(gzp_chain_t *c, gzp_chain_req_t *r)
{
    int rc = GZ_CHAINW_BUSY;
    if (c->n_backlog == 0) {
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
    if (c->n_backlog == c->backlog_cap) {
        c->why = "chain-backlog-full";
        gzp_log("chain-backlog-full held=%zu", c->n_backlog);
        req_free(r);
        return -1;
    }
    c->backlog[c->n_backlog++] = *r;
    gzp_log("chain-busy kind=%d held=%zu", r->kind, c->n_backlog);
    return 0;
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
    gzpc_watch(GZPC_WATCH_TX, txid, 0, 0, 1, depth, gen, rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
    return rc;
}

int gzp_chain_watch_outpoint(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen)
{
    gzp_chain_req_t r;
    int rc;
    if (!c->active) {
        gzpc_watch(GZPC_WATCH_OUTPOINT, txid, 1, vout, 1, depth, gen, GZPC_NO_CHAIN);
        return 0;
    }
    memset(&r, 0, sizeof r);
    r.kind = REQ_WATCH_OUTPOINT;
    memcpy(r.txid, txid, 32);
    r.vout = vout;
    r.depth = depth;
    r.gen = gen;
    rc = submit(c, &r);
    gzpc_watch(GZPC_WATCH_OUTPOINT, txid, 1, vout, 1, depth, gen, rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
    return rc;
}

int gzp_chain_unwatch(gzp_chain_t *c, int is_tx, const uint8_t txid[32], uint32_t vout)
{
    gzp_chain_req_t r;
    int rc;
    if (!c->active) {
        gzpc_watch(GZPC_UNWATCH, txid, !is_tx, vout, 0, 0, 0, GZPC_NO_CHAIN);
        return 0;
    }
    memset(&r, 0, sizeof r);
    r.kind = is_tx ? REQ_UNWATCH_TX : REQ_UNWATCH_OUTPOINT;
    memcpy(r.txid, txid, 32);
    r.vout = vout;
    rc = submit(c, &r);
    gzpc_watch(GZPC_UNWATCH, txid, !is_tx, vout, 0, 0, 0, rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
    return rc;
}

int gzp_chain_broadcast(gzp_chain_t *c, const uint8_t *tx, size_t len, uint64_t *id)
{
    gzp_chain_req_t r;
    uint8_t txid[32];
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
    memset(&r, 0, sizeof r);
    r.kind = REQ_BROADCAST;
    r.id = ++c->next_id;
    if (!(r.tx = malloc(len))) return -1;
    memcpy(r.tx, tx, len);
    r.len = len;
    if (id) *id = r.id;
    {
        char hex[65];
        gz_hash_to_hex(txid, hex);
        gzp_log("broadcast-queued id=%llu txid=%s", (unsigned long long)r.id, hex);
    }
    {
        int rc = submit(c, &r);
        gzpc_broadcast(txid, NULL, len, gzpc_vsize(tx, len), rc == 0 ? GZPC_QUEUED : GZPC_FAILED);
        return rc;
    }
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
        return rc;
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
            c->have_tip = 1;
            c->tip.height = w.height;
            memcpy(c->tip.hash, w.block_hash, 32);
            gzpc_tip(w.height, w.block_hash, (gz_chain_result)c->dg_state);
            gzp_log("chain-tip height=%u", w.height);
            ev->u.chain.kind = GZ_CHAIN_NEW_TIP;
            ev->u.chain.height = w.height;
            memcpy(ev->u.chain.block_hash, w.block_hash, 32);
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
        case GZ_CHAINW_BROADCAST:
            gzp_log("chain-broadcast id=%llu outcome=%s final=%d tries=%u", (unsigned long long)w.broadcast.id,
                    gz_chainw_outcome_name(w.broadcast.outcome), w.broadcast.final ? 1 : 0, w.broadcast.attempts);
            if (!w.broadcast.final) continue;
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

#ifdef GZP_HAVE_CURL
/* Makes one client: its transport, a backend per server, and the comparing
 * backend with two servers or more. check: ask each server for block 0 and
 * refuse one on another network (done once, for the worker's client; the
 * lookup client is made right after it for the same servers). Returns 0, or
 * a GZP_EXIT_* status after printing why; what was made is freed by
 * client_close. */
static int client_open(gzp_chain_client_t *k, const char *const *urls, const char *const *operators, size_t n,
                       gz_network network, int check)
{
    gz_esplora_config cfg;
    gz_http_curl_config hc;
    gz_chain_result r;
    size_t i;
    memset(&hc, 0, sizeof hc);
    if (!gz_http_curl_create(&k->http, &hc)) {
        fprintf(stderr, "gazpacho: cannot set up HTTPS\n");
        return GZP_EXIT_CHAIN;
    }
    k->have_http = 1;
    gzpc_http_wrap(&k->trace, &k->http, GZPC_CLIENT_CHAIN, &k->traced);
    gzpc_http_set_servers(&k->trace, urls, n); /* the urls are the options', kept for the run */
    for (i = 0; i < n; i++) {
        gz_network seen = GZ_NET_INVALID;
        gz_esplora_config_default(&cfg);
        cfg.base_url = urls[i];
        /* one pace per server for all the program's clients of it (signet run 2) */
        cfg.pacer = gzp_chain_pacer(urls[i], network == GZ_NET_REGTEST);
        cfg.throttle_waits = GZP_THROTTLE_WAITS;   /* a 429 waited out (B22, F22) */
        if (operators && operators[i]) {
            /* Named by the user: two servers on one machine (or two names
             * of one provider) can be told apart, or put together. */
            if (!gz_operator_name_valid(operators[i])) {
                fprintf(stderr, "gazpacho: --chain-operator %s: lowercase letters, digits, '.' and '-'\n",
                        operators[i]);
                return GZP_EXIT_USAGE;
            }
            cfg.operator_id = operators[i];
        }
        if ((r = gz_esplora_create(&cfg, &k->traced, &k->servers[i])) != GZ_CHAIN_OK) {
            fprintf(stderr, "gazpacho: chain server %s refused: %s\n", urls[i], gz_chain_result_name(r));
            return GZP_EXIT_CHAIN;
        }
        k->n_servers = i + 1;
        if (!check) continue;
        r = gz_chain_identify_network(&k->servers[i], &seen);
        if (r == GZ_CHAIN_OK && seen != network) r = GZ_CHAIN_WRONG_NETWORK;
        if (r != GZ_CHAIN_OK) {
            if (r == GZ_CHAIN_WRONG_NETWORK)
                fprintf(stderr, "gazpacho: the chain server %s is on %s, not %s: refused\n", urls[i],
                        seen == GZ_NET_INVALID ? "an unknown network" : gz_network_name(seen),
                        gz_network_name(network));
            else
                fprintf(stderr, "gazpacho: cannot check the chain server %s: %s\n", urls[i], gz_chain_result_name(r));
            return GZP_EXIT_CHAIN;
        }
    }
    k->view = &k->servers[0];
    if (n > 1) {
        gz_multi_config mc;
        gz_multi_config_default(&mc, network);
        mc.now_ms = k->http.now_ms;
        mc.clock_ctx = k->http.ctx;
        if ((r = gz_multi_create(&mc, k->servers, n, &k->multi)) != GZ_CHAIN_OK) {
            fprintf(stderr, "gazpacho: the chain servers cannot be compared (%s): give servers of different "
                            "operators\n", gz_chain_result_name(r));
            return GZP_EXIT_CHAIN;
        }
        k->view = &k->multi;
    }
    return 0;
}
#endif

/* Frees one client: the backends, then the transport they use. */
static void client_close(gzp_chain_client_t *k)
{
    size_t i;
    if (k->multi.ops) gz_chain_destroy(&k->multi);
    for (i = 0; i < k->n_servers; i++)
        if (k->servers[i].ops) gz_chain_destroy(&k->servers[i]);
    k->n_servers = 0;
    k->view = NULL;
#ifdef GZP_HAVE_CURL
    if (k->have_http) gz_http_curl_destroy(&k->http);
    k->have_http = 0;
#endif
}

int gzp_chain_open(gzp_chain_t *c, const char *const *urls, const char *const *operators, size_t n,
                   gz_network network, uint32_t poll_ms, const gzp_chain_limits_t *lim)
{
#ifdef GZP_HAVE_CURL
    gz_chainw_config wc;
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
        fprintf(stderr, "gazpacho: from one to %d chain servers\n", GZP_CHAIN_SERVERS);
        return GZP_EXIT_USAGE;
    }
    gzp_log("chain lookups-without-blocking=%d", gz_http_curl_async_dns() ? 1 : 0);
    /* Two clients, both made here, on this thread, before the worker starts:
     * the worker's, which only the worker calls once it runs, and the loop's
     * own for its lookups. One client shared by two threads corrupted the
     * heap (docs/notes/integration.md B11). */
    if ((rc = client_open(&c->worker, urls, operators, n, network, 1)) != 0 ||
        (rc = client_open(&c->lookup, urls, operators, n, network, 0)) != 0) {
        gzp_chain_close(c);
        return rc;
    }
    if ((r = gz_chain_tip_get(c->worker.view, &c->tip)) != GZ_CHAIN_OK) {
        fprintf(stderr, "gazpacho: cannot read the chain tip: %s\n", gz_chain_result_name(r));
        gzp_chain_close(c);
        return GZP_EXIT_CHAIN;
    }
    c->have_tip = 1;
    c->backlog_cap = lim && lim->backlog ? lim->backlog : GZP_CHAIN_BACKLOG;
    if (!(c->backlog = calloc(c->backlog_cap, sizeof *c->backlog))) {
        gzp_chain_close(c);
        return GZP_EXIT_FAILED;
    }
    gz_chainw_config_default(&wc, c->worker.view, network);
    wc.tip_poll_ms = poll_ms;
    wc.max_watches = GZP_MAX_WATCHES;
    if (wc.max_requests < wc.max_watches + GZ_CHAINW_MAX_BROADCASTS) wc.max_requests = wc.max_watches + GZ_CHAINW_MAX_BROADCASTS;
    if (lim && lim->small) {
        wc.max_watches = 16;
        wc.max_requests = 16 + GZ_CHAINW_MAX_BROADCASTS;
    }
    if (lim && lim->watches) {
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
    wc.interrupt = gz_http_curl_interrupt_hook;
    wc.interrupt_ctx = &c->worker.http;
    if (!(c->w = gz_chainw_new(&wc))) {
        fprintf(stderr, "gazpacho: cannot start the chain worker\n");
        gzp_chain_close(c);
        return GZP_EXIT_FAILED;
    }
    c->active = 1;
    gz_hash_to_hex(c->tip.hash, hex);
    gzp_log("chain network=%s servers=%zu tip=%u hash=%s", gz_network_name(network), n, c->tip.height, hex);
    return 0;
#else
    (void)urls;
    (void)operators;
    (void)n;
    (void)poll_ms;
    (void)lim;
    gzp_chain_none(c, network);
    fprintf(stderr, "gazpacho: built without libcurl: only --no-chain is available\n");
    return GZP_EXIT_USAGE;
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

int gzp_chain_mempool_min(void *ctx, uint64_t *sat_per_kvb)
{
    gzp_chain_t *c = ctx;
    int answered = 0;
    *sat_per_kvb = 0;
    if (!c || !c->active) return 0;
    /* the loop's own client, each server on its own: the higher answer counts */
    for (size_t i = 0; i < c->lookup.n_servers; i++) {
        uint64_t m = 0;
        gz_chain_result r = gz_chain_mempool_min(&c->lookup.servers[i], &m);
        gzp_log("chain-mempool-min server=%zu result=%s sat_per_kvb=%llu", i, gz_chain_result_name(r),
                (unsigned long long)m);
        if (r != GZ_CHAIN_OK) continue;
        answered++;
        if (m > *sat_per_kvb) *sat_per_kvb = m;
    }
    return answered;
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
    if (c->active && c->w) {
        uint64_t g = gz_chainw_reset(c->w);
        gzp_log("chain-restart generation=%llu", (unsigned long long)g);
    }
}

void gzp_chain_close(gzp_chain_t *c)
{
    /* the worker first: it is the only user of its client's backends and transport */
    if (c->w) gz_chainw_free(c->w);
    c->w = NULL;
    if (c->backlog) backlog_clear(c);
    pkgs_clear(c);
    free(c->backlog);
    c->backlog = NULL;
    client_close(&c->worker);
    client_close(&c->lookup);
    c->active = 0;
}

/* gazpacho-tower: the key-less watchtower program (docs/design-2026-12/
 * TOWER-BUILD.md TB-P1, TB-P2, TB-P4, and TB-P3's start rules; spec/
 * watchtower.md 4).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 *     gazpacho-tower --config FILE            run
 *     gazpacho-tower --config FILE --check    check the configuration and exit
 *
 * It follows a Bitcoin Core node it is configured for (cookie file only),
 * reads every transaction of every block and of the mempool, looks each txid
 * up by locator, arms the blobs that decrypt, and broadcasts the rungs the
 * scheduler lists, every block. Its state folder holds the store and the key
 * file (twstore.h). It refuses mainnet, a node on another network, and to run
 * as root.
 *
 * The member-facing listener (TB-P3, twserve.h): BOLT 8 on `listen`, the
 * tower's message type 47999 (watchtower.md 3.4), rate limits per connection
 * and per address. Its threads and the watch loop share the engine under one
 * lock. The test build (gazpacho-tower-test) also takes requests from a
 * spool folder: <state>/inbox/NAME.req, answered in NAME.rep. That path
 * exists only in the test build. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gazpacho/tower.h"
#include "twrpc.h"
#include "twserve.h"
#include "twstore.h"
#include <pthread.h>

/* ------------------------------------------------------------- config */

typedef struct config {
    char network[32];
    uint8_t net_id;
    char state_dir[4096];
    gz_twrpc rpc;
    unsigned poll_ms;
    uint32_t rescan_depth;
    uint32_t bury_depth;
    gz_tw_terms terms;
    int test_allow_root;
    char listen_host[64];     /* numeric; empty: no listener */
    uint16_t listen_port;
    gz_twsrv_limits lim;
} config;

static int parse_u64(const char *v, uint64_t *out)
{
    char *end;
    unsigned long long x;
    errno = 0;
    x = strtoull(v, &end, 10);
    if (errno || end == v || *end) return -1;
    *out = x;
    return 0;
}

static int load_config(const char *path, config *c, char *why, size_t whylen)
{
    FILE *f = fopen(path, "r");
    char line[4400];
    unsigned ln = 0;
    memset(c, 0, sizeof *c);
    strcpy(c->rpc.host, "localhost");
    c->rpc.timeout_s = 30;
    c->poll_ms = 1000;
    c->rescan_depth = 2016;
    c->bury_depth = 6;
    c->terms.max_blob = 131072;
    c->terms.max_blobs_per_session = 20000;
    c->terms.max_retention = 52560;
    c->terms.max_sessions_per_connection = 16;
    c->terms.storage_budget = 8ull << 30;
    c->terms.storage_reserve = 512ull << 20;
    c->terms.max_sessions_per_addr = 64;
    c->terms.max_sessions_per_prefix = 256;
    c->terms.empty_session_expiry = 144;
    gz_twsrv_default_limits(&c->lim);
    if (!f) {
        snprintf(why, whylen, "cannot read the configuration file");
        return -1;
    }
    while (fgets(line, sizeof line, f)) {
        char *k = line, *v, *e;
        uint64_t n = 0;
        ln++;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '#' || *k == '\n' || *k == 0) continue;
        v = strchr(k, '=');
        if (!v) goto bad;
        *v++ = 0;
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); e--) e[-1] = 0;
        for (e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) e[-1] = 0;
        while (*v == ' ') v++;
        if (!strcmp(k, "network")) snprintf(c->network, sizeof c->network, "%s", v);
        else if (!strcmp(k, "state_dir")) snprintf(c->state_dir, sizeof c->state_dir, "%s", v);
        else if (!strcmp(k, "rpc_host")) snprintf(c->rpc.host, sizeof c->rpc.host, "%s", v);
        else if (!strcmp(k, "rpc_cookie")) snprintf(c->rpc.cookie_path, sizeof c->rpc.cookie_path, "%s", v);
        else if (!strcmp(k, "listen")) {
            /* numeric HOST:PORT (names are not looked up); an IPv6 host in brackets */
            char *colon = strrchr(v, ':'), *end;
            unsigned long p;
            if (!colon || colon == v) goto bad;
            *colon = 0;
            p = strtoul(colon + 1, &end, 10);
            if (*end || p > 65535) goto bad;
            if (v[0] == '[' && colon[-1] == ']') {
                colon[-1] = 0;
                v++;
            }
            snprintf(c->listen_host, sizeof c->listen_host, "%s", v);
            c->listen_port = (uint16_t)p;
        }
        else if (!strcmp(k, "rpc_password") || !strcmp(k, "rpc_user")) {
            snprintf(why, whylen, "line %u: the node is reached by its cookie file only (rpc_cookie)", ln);
            fclose(f);
            return -1;
        } else if (parse_u64(v, &n)) goto bad;
        else if (!strcmp(k, "rpc_port") && n && n < 65536) c->rpc.port = (unsigned)n;
        else if (!strcmp(k, "poll_ms") && n >= 10) c->poll_ms = (unsigned)n;
        else if (!strcmp(k, "rescan_depth") && n <= 1000000) c->rescan_depth = (uint32_t)n;
        else if (!strcmp(k, "bury_depth") && n >= 1 && n <= 1000) c->bury_depth = (uint32_t)n;
        else if (!strcmp(k, "max_blob") && n >= 68608 + 16 && n <= 1048576) c->terms.max_blob = (uint32_t)n;
        else if (!strcmp(k, "max_blobs_per_session") && n && n <= 10000000) c->terms.max_blobs_per_session = (uint32_t)n;
        else if (!strcmp(k, "max_retention") && n && n <= 1000000) c->terms.max_retention = (uint32_t)n;
        else if (!strcmp(k, "storage_budget") && n) c->terms.storage_budget = n;
        else if (!strcmp(k, "storage_reserve")) c->terms.storage_reserve = n;
        else if (!strcmp(k, "max_sessions_per_addr") && n) c->terms.max_sessions_per_addr = (uint32_t)n;
        else if (!strcmp(k, "max_sessions_per_prefix") && n) c->terms.max_sessions_per_prefix = (uint32_t)n;
        else if (!strcmp(k, "max_sessions_per_connection") && n && n < 65536) c->terms.max_sessions_per_connection = (uint16_t)n;
        else if (!strcmp(k, "rate_per_minute") && n && n <= 100000) c->lim.per_addr_per_minute = (unsigned)n;
        else if (!strcmp(k, "requests_per_connection") && n) c->lim.per_conn_requests = (unsigned)n;
        else if (!strcmp(k, "max_connections") && n && n <= 4096) c->lim.max_conns = (unsigned)n;
        else if (!strcmp(k, "max_connections_per_addr") && n && n <= 4096) c->lim.max_conns_per_addr = (unsigned)n;
#ifdef GZ_TOWER_TEST_BUILD
        else if (!strcmp(k, "test_allow_root")) c->test_allow_root = n == 1;
#endif
        else goto bad;
    }
    fclose(f);
    if (!strcmp(c->network, "signet")) c->net_id = 1;
    else if (!strcmp(c->network, "testnet") || !strcmp(c->network, "testnet4")) c->net_id = 2;
    else if (!strcmp(c->network, "regtest")) c->net_id = 3;
    else {
        snprintf(why, whylen, "network must be signet, testnet4 or regtest; mainnet is refused");
        return -1;
    }
    c->terms.network = c->net_id;
    if (!c->state_dir[0] && getenv("STATE_DIRECTORY") && !strchr(getenv("STATE_DIRECTORY"), ':'))
        snprintf(c->state_dir, sizeof c->state_dir, "%s", getenv("STATE_DIRECTORY"));   /* systemd's StateDirectory */
    if (!c->state_dir[0] || c->state_dir[0] != '/') {
        snprintf(why, whylen, "state_dir must be an absolute path (or STATE_DIRECTORY set by the unit)");
        return -1;
    }
    if (!c->rpc.cookie_path[0] || !c->rpc.port) {
        snprintf(why, whylen, "rpc_cookie and rpc_port are required");
        return -1;
    }
    if (c->terms.max_retention < 52560 && c->net_id != 3) {
        snprintf(why, whylen, "max_retention below 52,560 blocks is for regtest only (watchtower.md 2.5)");
        return -1;
    }
    if (c->terms.storage_reserve >= c->terms.storage_budget) {
        snprintf(why, whylen, "storage_reserve must be below storage_budget");
        return -1;
    }
    return 0;
bad:
    snprintf(why, whylen, "line %u: unknown key or bad value", ln);
    fclose(f);
    return -1;
}

/* ---------------------------------------------------------------- log */

static pthread_mutex_t log_mu = PTHREAD_MUTEX_INITIALIZER;
static void logf_(const char *fmt, ...)
{
    va_list ap;
    struct timespec ts;
    pthread_mutex_lock(&log_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    printf("%lld.%03ld ", (long long)ts.tv_sec, ts.tv_nsec / 1000000);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
    pthread_mutex_unlock(&log_mu);
}

static void log_line(const char *line)
{
    logf_("%s", line);
}

/* ------------------------------------------------------- the chain view */

typedef struct seen {
    uint8_t txid[32];
    uint32_t height;
    uint8_t *raw;
    size_t len;
} seen;

typedef struct spend {
    uint8_t txid[32];
    uint32_t vout;
    uint8_t by[32];
    uint32_t height;
    uint8_t *raw;
    size_t len;
} spend;

typedef struct btx {
    const uint8_t *raw;
    size_t len;
    uint8_t *own;             /* fetched alone: freed with the list */
} btx;

typedef struct watch {
    config *cfg;
    gz_tw_engine *e;
    gz_tw_sched *s;
    uint32_t base;            /* height of hashes[0] */
    uint8_t (*hashes)[32];
    size_t nh, cap_h;
    uint32_t tip;
    seen *sn;
    size_t nsn, cap_sn;
    gz_tw_map sn_ix;          /* txid -> its index in sn */
    spend *sp;
    size_t nsp, cap_sp;
    gz_tw_map sp_ix;          /* outpoint -> its index in sp */
    uint8_t (*mp)[32];
    size_t nmp;
    /* what the scheduler watches, added to as it grows: a lookup per transaction is O(1) (review rev381a M4:
       one scanned every ladder ever armed, for every transaction and input of every block and mempool poll) */
    size_t watched_for;
    gz_tw_map w_tx;           /* the txids its ladders spend from */
    gz_tw_map w_op;           /* the outpoints they spend */
    uint64_t incr;
    int dirty;
    uint32_t start_tip;       /* the node's tip at start: the engine stays there during the rescan */
    int caught_up;
    uint32_t warned_block;    /* the last block whose trouble was logged, so it is logged once */
    /* every transaction of the window's blocks, as its locator and height, so that a state blob
       stored after its trigger was seen is armed at once (rev2nd196 F3) */
    struct winloc { uint8_t loc[16]; uint32_t height; } *wl;
    size_t nwl, cap_wl;
    gz_tw_map wl_ix;          /* locator -> the lowest height it has in wl (a late store looked up in O(1)) */
    /* state blobs acknowledged since the last pass, to look up among what was already seen */
    uint8_t (*late)[16];
    size_t nlate, cap_late;
} watch;

static volatile sig_atomic_t stop_flag;
static void on_signal(int sig)
{
    (void)sig;
    stop_flag = 1;
}

static void op_key(const uint8_t txid[32], uint32_t vout, uint8_t k[36])
{
    memcpy(k, txid, 32);
    memcpy(k + 32, &vout, 4);
}

static void put_ix(gz_tw_map *m, const uint8_t *k, size_t v)
{
    if (gz_tw_map_put(m, k, (int64_t)v)) abort();
}

/* The scheduler's records only grow: the new ones are added. */
static void rebuild_watched(watch *w)
{
    size_t i, n = gz_tw_sched_count(w->s);
    for (i = w->watched_for; i < n; i++) {
        gz_tw_ladder_state x;
        uint8_t k[36];
        gz_tw_sched_get(w->s, i, &x);
        if (x.stop == GZ_TW_STOP_BAD_RECORD && x.record == 0xffff) continue;
        put_ix(&w->w_tx, x.spent_txid, 1);
        op_key(x.spent_txid, x.spent_vout, k);
        put_ix(&w->w_op, k, 1);
    }
    w->watched_for = n;
}

static int watched_txid(const watch *w, const uint8_t txid[32])
{
    return gz_tw_map_get(&w->w_tx, txid) >= 0;
}

static int watched_outpoint(const watch *w, const uint8_t txid[32], uint32_t vout)
{
    uint8_t k[36];
    op_key(txid, vout, k);
    return gz_tw_map_get(&w->w_op, k) >= 0;
}

static int confirmed(uint32_t h)
{
    return h != GZ_TW_HEIGHT_NONE && h != GZ_TW_HEIGHT_MEMPOOL;
}

static uint8_t *dup_bytes(const uint8_t *b, size_t n)
{
    uint8_t *d = malloc(n ? n : 1);
    if (!d) abort();
    memcpy(d, b, n);
    return d;
}

static void note_seen(watch *w, const uint8_t txid[32], uint32_t h, const uint8_t *raw, size_t len)
{
    int64_t ix = gz_tw_map_get(&w->sn_ix, txid);
    if (ix >= 0) {
        size_t i = (size_t)ix;
        if (confirmed(w->sn[i].height) && !confirmed(h)) return;   /* a block's word stands over the mempool's */
        if (w->sn[i].height != h) w->dirty = 1;
        w->sn[i].height = h;
        return;
    }
    if (w->nsn == w->cap_sn) {
        w->cap_sn = w->cap_sn ? w->cap_sn * 2 : 32;
        w->sn = realloc(w->sn, w->cap_sn * sizeof *w->sn);
        if (!w->sn) abort();
    }
    memcpy(w->sn[w->nsn].txid, txid, 32);
    w->sn[w->nsn].height = h;
    w->sn[w->nsn].raw = dup_bytes(raw, len);
    w->sn[w->nsn].len = len;
    put_ix(&w->sn_ix, txid, w->nsn);
    w->nsn++;
    w->dirty = 1;
}

static void note_spend(watch *w, const uint8_t txid[32], uint32_t vout, const uint8_t by[32], uint32_t h,
                       const uint8_t *raw, size_t len)
{
    uint8_t k[36];
    int64_t ix;
    op_key(txid, vout, k);
    ix = gz_tw_map_get(&w->sp_ix, k);
    if (ix >= 0) {
        size_t i = (size_t)ix;
        if (confirmed(w->sp[i].height) && !confirmed(h)) return;
        if (memcmp(w->sp[i].by, by, 32) != 0) {
            free(w->sp[i].raw);
            w->sp[i].raw = dup_bytes(raw, len);
            w->sp[i].len = len;
            memcpy(w->sp[i].by, by, 32);
        }
        if (w->sp[i].height != h) w->dirty = 1;
        w->sp[i].height = h;
        return;
    }
    if (w->nsp == w->cap_sp) {
        w->cap_sp = w->cap_sp ? w->cap_sp * 2 : 32;
        w->sp = realloc(w->sp, w->cap_sp * sizeof *w->sp);
        if (!w->sp) abort();
    }
    memcpy(w->sp[w->nsp].txid, txid, 32);
    w->sp[w->nsp].vout = vout;
    memcpy(w->sp[w->nsp].by, by, 32);
    w->sp[w->nsp].height = h;
    w->sp[w->nsp].raw = dup_bytes(raw, len);
    w->sp[w->nsp].len = len;
    put_ix(&w->sp_ix, k, w->nsp);
    w->nsp++;
    w->dirty = 1;
}

/* Forget what a reorganisation or the mempool took back (E5). */
static void forget(watch *w, int (*gone)(const watch *, uint32_t h, const uint8_t txid[32]))
{
    size_t i, k = 0, n0 = w->nsn + w->nsp;
    for (i = 0; i < w->nsn; i++) {
        if (gone(w, w->sn[i].height, w->sn[i].txid)) {
            free(w->sn[i].raw);
            w->dirty = 1;
        } else {
            w->sn[k++] = w->sn[i];
        }
    }
    w->nsn = k;
    k = 0;
    for (i = 0; i < w->nsp; i++) {
        if (gone(w, w->sp[i].height, w->sp[i].by)) {
            free(w->sp[i].raw);
            w->dirty = 1;
        } else {
            w->sp[k++] = w->sp[i];
        }
    }
    w->nsp = k;
    if (w->nsn + w->nsp != n0) {
        /* their places moved: the indexes are made again, only when something was forgotten */
        gz_tw_map_clear(&w->sn_ix);
        gz_tw_map_clear(&w->sp_ix);
        for (i = 0; i < w->nsn; i++) put_ix(&w->sn_ix, w->sn[i].txid, i);
        for (i = 0; i < w->nsp; i++) {
            uint8_t key[36];
            op_key(w->sp[i].txid, w->sp[i].vout, key);
            put_ix(&w->sp_ix, key, i);
        }
    }
}

static uint32_t fork_height;
static int above_fork(const watch *w, uint32_t h, const uint8_t txid[32])
{
    (void)w;
    (void)txid;
    return confirmed(h) && h > fork_height;
}

static int cmp32(const void *a, const void *b)
{
    return memcmp(a, b, 32);
}

/* w->mp is kept sorted, so a lookup is a binary search (review rev2nd184 L4). */
static int in_mempool(const watch *w, const uint8_t txid[32])
{
    return w->nmp && bsearch(txid, w->mp, w->nmp, 32, cmp32) != NULL;
}

static int left_mempool(const watch *w, uint32_t h, const uint8_t txid[32])
{
    return h == GZ_TW_HEIGHT_MEMPOOL && !in_mempool(w, txid);
}

/* One transaction, in a block at h or in the mempool. */
static void arm_pass(watch *w, const uint8_t *raw, size_t len, const gz_tw_tx *tx)
{
    uint8_t loc[16];
    gz_tw_state_locator(tx->txid, loc);
    if (gz_tw_engine_has_locator(w->e, loc)) {
        size_t added = gz_tw_sched_arm(w->s, w->e, raw, len);
        char id[65];
        gz_tw_hex_rev(tx->txid, id);
        if (added) {
            logf_("armed trigger=%s ladders=%zu", id, added);
            w->dirty = 1;
        }
    }
}

static void note_winloc(watch *w, const uint8_t txid[32], uint32_t h)
{
    if (w->nwl == w->cap_wl) {
        w->cap_wl = w->cap_wl ? w->cap_wl * 2 : 4096;
        w->wl = realloc(w->wl, w->cap_wl * sizeof *w->wl);
        if (!w->wl) abort();
    }
    gz_tw_state_locator(txid, w->wl[w->nwl].loc);
    w->wl[w->nwl].height = h;
    {
        int64_t low = gz_tw_map_get(&w->wl_ix, w->wl[w->nwl].loc);
        if (low < 0 || (uint64_t)low > h) put_ix(&w->wl_ix, w->wl[w->nwl].loc, h);
    }
    w->nwl++;
}

/* Drops the window's locators above h (a reorganisation) or below the window. */
static void trim_winloc(watch *w, uint32_t above, uint32_t below)
{
    size_t i, k = 0;
    for (i = 0; i < w->nwl; i++)
        if (w->wl[i].height <= above && w->wl[i].height >= below) w->wl[k++] = w->wl[i];
    w->nwl = k;
    gz_tw_map_clear(&w->wl_ix);
    for (i = 0; i < w->nwl; i++) {
        int64_t low = gz_tw_map_get(&w->wl_ix, w->wl[i].loc);
        if (low < 0 || (uint64_t)low > w->wl[i].height) put_ix(&w->wl_ix, w->wl[i].loc, w->wl[i].height);
    }
}

/* The first mempool txid whose first 16 bytes (its state locator) are not below loc: w->mp is sorted. */
static size_t mp_lower(const watch *w, const uint8_t loc[16])
{
    size_t lo = 0, hi = w->nmp;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (memcmp(w->mp[mid], loc, 16) < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/* Called under the engine lock when a state blob is acknowledged (the listener, the test spool). */
static void queue_late(void *ctx, const uint8_t loc[16])
{
    watch *w = ctx;
    if (w->nlate == w->cap_late) {
        w->cap_late = w->cap_late ? w->cap_late * 2 : 64;
        w->late = realloc(w->late, w->cap_late * 16);
        if (!w->late) abort();
    }
    memcpy(w->late[w->nlate++], loc, 16);
}

static void watch_pass(watch *w, const uint8_t *raw, size_t len, const gz_tw_tx *tx, uint32_t h);
static int block_txs(watch *w, const uint8_t *blk, size_t len, uint32_t h, const uint8_t hash[32], btx **out,
                     size_t *nout);

/* Blocks from..tip again: what spent or confirmed the newly armed trigger is noted (pass 1 only). */
static void rewatch_from(watch *w, uint32_t from)
{
    uint32_t h;
    for (h = from; h <= w->tip && h >= w->base && h - w->base < w->nh; h++) {
        uint8_t *blk;
        size_t blen, n, i;
        btx *v;
        if (gz_twrpc_block(&w->cfg->rpc, w->hashes[h - w->base], &blk, &blen)) return;
        if (block_txs(w, blk, blen, h, w->hashes[h - w->base], &v, &n) == 0) {
            for (i = 0; i < n; i++) {
                gz_tw_tx tx;
                if (gz_tw_tx_parse(v[i].raw, v[i].len, &tx)) continue;
                watch_pass(w, v[i].raw, v[i].len, &tx, h);
                gz_tw_tx_free(&tx);
            }
            for (i = 0; i < n; i++) free(v[i].own);
            free(v);
        }
        free(blk);
    }
}

/* A state blob stored after its trigger was seen (in a block of the window or in the mempool) is
   armed now, as the start's rescan would arm it (rev2nd196 F3). */
static void arm_late(watch *w)
{
    size_t q, i;
    for (q = 0; q < w->nlate; q++) {
        const uint8_t *loc = w->late[q];
        uint32_t lowest = GZ_TW_HEIGHT_NONE;
        int64_t low;
        /* O(log) in the mempool and O(1) in the window, per late store (each was a scan of both) */
        for (i = mp_lower(w, loc); i < w->nmp && !memcmp(w->mp[i], loc, 16); i++) {
                uint8_t *raw;
                size_t len;
                gz_tw_tx tx;
                if (gz_twrpc_rawtx(&w->cfg->rpc, w->mp[i], &raw, &len)) continue;
                if (gz_tw_tx_parse(raw, len, &tx) == 0) {
                    arm_pass(w, raw, len, &tx);
                    watch_pass(w, raw, len, &tx, GZ_TW_HEIGHT_MEMPOOL);
                    gz_tw_tx_free(&tx);
                }
                free(raw);
            }
        low = gz_tw_map_get(&w->wl_ix, loc);
        /* the window is the last rescan_depth blocks, as a restart would read again (wl is trimmed only daily) */
        if (low >= 0 && (w->tip <= w->cfg->rescan_depth || (uint64_t)low + w->cfg->rescan_depth >= w->tip))
            lowest = (uint32_t)low;
        if (lowest != GZ_TW_HEIGHT_NONE && lowest >= w->base && lowest - w->base < w->nh) {
            uint8_t *blk;
            size_t blen, n;
            btx *v;
            if (gz_twrpc_block(&w->cfg->rpc, w->hashes[lowest - w->base], &blk, &blen)) continue;
            if (block_txs(w, blk, blen, lowest, w->hashes[lowest - w->base], &v, &n) == 0) {
                for (i = 0; i < n; i++) {
                    gz_tw_tx tx;
                    uint8_t l2[16];
                    if (gz_tw_tx_parse(v[i].raw, v[i].len, &tx)) continue;
                    gz_tw_state_locator(tx.txid, l2);
                    if (!memcmp(l2, loc, 16)) {
                        logf_("late store: its trigger is in block %u; armed now", lowest);
                        arm_pass(w, v[i].raw, v[i].len, &tx);
                    }
                    gz_tw_tx_free(&tx);
                }
                for (i = 0; i < n; i++) free(v[i].own);
                free(v);
            }
            free(blk);
            rewatch_from(w, lowest);
        }
    }
    w->nlate = 0;
}

static void watch_pass(watch *w, const uint8_t *raw, size_t len, const gz_tw_tx *tx, uint32_t h)
{
    size_t i;
    rebuild_watched(w);
    if (watched_txid(w, tx->txid)) note_seen(w, tx->txid, h, raw, len);
    for (i = 0; i < tx->n_in; i++)
        if (watched_outpoint(w, tx->in[i].prev_txid, tx->in[i].prev_vout))
            note_spend(w, tx->in[i].prev_txid, tx->in[i].prev_vout, tx->txid, h, raw, len);
}

static int rd_varint(const uint8_t *p, size_t len, size_t *off, uint64_t *v)
{
    if (*off >= len) return -1;
    if (p[*off] < 0xfd) {
        *v = p[(*off)++];
        return 0;
    }
    if (p[*off] == 0xfd && *off + 3 <= len) {
        *v = (uint64_t)p[*off + 1] | (uint64_t)p[*off + 2] << 8;
        *off += 3;
        return 0;
    }
    if (p[*off] == 0xfe && *off + 5 <= len) {
        *v = (uint64_t)p[*off + 1] | (uint64_t)p[*off + 2] << 8 | (uint64_t)p[*off + 3] << 16 |
             (uint64_t)p[*off + 4] << 24;
        *off += 5;
        return 0;
    }
    return -1;
}


/* The block's transactions. Split from its bytes, within consensus bounds;
 * when the bytes do not split (a node serving something odd), each is
 * fetched alone and one that does not parse is skipped, never the block
 * (review rev2nd184 H1). -1 only when the node cannot be asked: the block
 * is tried again, and the mempool and every ladder keep running meanwhile. */
static int block_txs(watch *w, const uint8_t *blk, size_t len, uint32_t h, const uint8_t hash[32], btx **out,
                     size_t *nout)
{
    size_t off = 80, i, k = 0;
    uint64_t n;
    uint8_t (*ids)[32];
    btx *v;
    *out = NULL;
    *nout = 0;
    if (len >= 81 && rd_varint(blk, len, &off, &n) == 0 && n > 0 && n <= len - off) {
        v = calloc((size_t)n, sizeof *v);
        if (!v) abort();
        for (i = 0; i < n; i++) {
            gz_tw_tx tx;
            size_t at = off;
            if (gz_tw_tx_parse_at(blk, len, &off, &tx)) break;
            gz_tw_tx_free(&tx);
            v[i].raw = blk + at;
            v[i].len = off - at;
        }
        if (i == n && off == len) {
            *out = v;
            *nout = (size_t)n;
            return 0;
        }
        free(v);
    }
    if (w->warned_block != h) logf_("block %u does not parse as a whole: reading its transactions one by one", h);
    w->warned_block = h;
    if (gz_twrpc_block_txids(&w->cfg->rpc, hash, &ids, &n)) return -1;
    v = calloc(n ? (size_t)n : 1, sizeof *v);
    if (!v) abort();
    for (i = 0; i < n; i++) {
        uint8_t *raw;
        size_t rl;
        gz_tw_tx tx;
        char id[65];
        if (gz_twrpc_rawtx_in(&w->cfg->rpc, ids[i], hash, &raw, &rl)) {
            for (; k > 0; k--) free(v[k - 1].own);
            free(v);
            free(ids);
            return -1;
        }
        if (gz_tw_tx_parse(raw, rl, &tx)) {
            gz_tw_hex_rev(ids[i], id);
            logf_("skipped: transaction %s of block %u does not parse", id, h);
            free(raw);
            continue;
        }
        gz_tw_tx_free(&tx);
        v[k].raw = raw;
        v[k].len = rl;
        v[k].own = raw;
        k++;
    }
    free(ids);
    *out = v;
    *nout = k;
    return 0;
}

static int process_block(watch *w, const uint8_t *blk, size_t len, uint32_t h, const uint8_t hash[32])
{
    btx *v;
    size_t n, i, pass;
    if (block_txs(w, blk, len, h, hash, &v, &n)) return -1;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < n; i++) {
            gz_tw_tx tx;
            if (gz_tw_tx_parse(v[i].raw, v[i].len, &tx)) continue;   /* parsed once already */
            if (pass == 0) {
                arm_pass(w, v[i].raw, v[i].len, &tx);
                note_winloc(w, tx.txid, h);
            }
            else watch_pass(w, v[i].raw, v[i].len, &tx, h);
            gz_tw_tx_free(&tx);
        }
    for (i = 0; i < n; i++) free(v[i].own);
    free(v);
    return 0;
}

/* The engine signs, stores and expires against the node's tip; during the
 * start's rescan of older blocks it stays at the tip it started from, so a
 * status is never signed behind it (review rev2nd184 L3). */
static void engine_tip(watch *w, uint32_t h, const uint8_t hash[32])
{
    if (!w->caught_up && h < w->start_tip) return;
    w->caught_up = 1;
    gz_tw_engine_set_tip(w->e, h, hash);
}

/* The node's chain no longer meets the window (a reorganisation deeper than
 * it, or a node behind its start): forget every confirmed sighting and read
 * again from the window's base, lowered to the node's height if needed
 * (review rev2nd184 L2). */
static void reset_window(watch *w, uint32_t height)
{
    logf_("reorg: the node's chain leaves the window at %u; reading again from %u", w->base,
          height < w->base ? height : w->base);
    fork_height = 0;
    forget(w, above_fork);
    w->nwl = 0;
    if (height < w->base) w->base = height;
    w->nh = 0;
    w->tip = w->base ? w->base - 1 : 0;
    free(w->mp);
    w->mp = NULL;
    w->nmp = 0;
    w->dirty = 1;
}

static void set_hash(watch *w, uint32_t h, const uint8_t hash[32])
{
    size_t i = h - w->base;
    while (w->nh <= i) {
        if (w->nh == w->cap_h) {
            w->cap_h = w->cap_h ? w->cap_h * 2 : 4096;
            w->hashes = realloc(w->hashes, w->cap_h * 32);
            if (!w->hashes) abort();
        }
        memset(w->hashes[w->nh++], 0, 32);
    }
    memcpy(w->hashes[i], hash, 32);
    w->nh = i + 1;
}

/* Follows the node from our tip to its tip, undoing a reorganisation first. */
static int follow(watch *w)
{
    char chain[32];
    uint32_t height, h;
    uint8_t best[32], hash[32];
    if (gz_twrpc_chain(&w->cfg->rpc, chain, &height, best)) return -1;
    if (gz_twrpc_network_id(chain) != w->cfg->net_id) {
        logf_("refused: the node is on %s, the configuration says %s", chain, w->cfg->network);
        return -2;
    }
    if (w->nh && w->tip == height && memcmp(w->hashes[w->tip - w->base], best, 32) == 0) return 0;
    /* the fork point: the highest height whose hash we hold and the node agrees with */
    h = w->nh ? w->tip : w->base;
    if (w->nh && height < w->base) {
        reset_window(w, height);
        h = w->base;
    } else if (w->nh) {
        int whole = 0;
        if (h > height) h = height;
        for (;;) {
            if (gz_twrpc_block_hash(&w->cfg->rpc, h, hash)) return -1;
            if (memcmp(hash, w->hashes[h - w->base], 32) == 0) break;
            if (h == w->base) {
                whole = 1;   /* the whole window was replaced */
                break;
            }
            h--;
        }
        if (whole) {
            reset_window(w, height);
            h = w->base;
        } else {
            if (h < w->tip) {
                logf_("reorg: back to height %u from %u", h, w->tip);
                fork_height = h;
                forget(w, above_fork);
                trim_winloc(w, h, 0);
                w->nh = h + 1 - w->base;
                w->tip = h;
                engine_tip(w, h, w->hashes[h - w->base]);
                /* what the reorg returned to the mempool is read again at the next poll */
                free(w->mp);
                w->mp = NULL;
                w->nmp = 0;
                w->dirty = 1;
            }
            h++;
        }
    }
    for (; h <= height && !stop_flag; h++) {
        uint8_t *blk;
        size_t blen;
        if (gz_twrpc_block_hash(&w->cfg->rpc, h, hash) || gz_twrpc_block(&w->cfg->rpc, hash, &blk, &blen)) return -1;
        if (process_block(w, blk, blen, h, hash)) {
            free(blk);
            return -1;   /* the node could not be asked; tried again at the next pass */
        }
        free(blk);
        set_hash(w, h, hash);
        w->tip = h;
        engine_tip(w, h, hash);
        gz_tw_engine_expire(w->e);
        w->dirty = 1;
    }
    /* the locators kept are the last rescan_depth blocks', as a restart would read again: trimmed once a
       day (144 blocks), arm_late reading only the window's, so the index is not made again every block */
    if (w->tip > w->cfg->rescan_depth && w->nwl && (uint64_t)w->wl[0].height + w->cfg->rescan_depth + 144 < w->tip)
        trim_winloc(w, UINT32_MAX, w->tip - w->cfg->rescan_depth);
    return 0;
}

static int poll_mempool(watch *w)
{
    uint8_t (*ids)[32];
    size_t n, i;
    if (gz_twrpc_mempool(&w->cfg->rpc, &ids, &n)) return -1;
    if (n > 1) qsort(ids, n, 32, cmp32);
    {
        uint8_t (*old)[32] = w->mp;
        size_t nold = w->nmp;
        w->mp = ids;
        w->nmp = n;
        for (i = 0; i < n; i++) {
            int known;
            uint8_t *raw;
            size_t len;
            gz_tw_tx tx;
            known = nold && bsearch(ids[i], old, nold, 32, cmp32) != NULL;
            if (known) continue;
            if (gz_twrpc_rawtx(&w->cfg->rpc, ids[i], &raw, &len)) continue;   /* left meanwhile */
            if (gz_tw_tx_parse(raw, len, &tx) == 0) {
                arm_pass(w, raw, len, &tx);
                watch_pass(w, raw, len, &tx, GZ_TW_HEIGHT_MEMPOOL);
                gz_tw_tx_free(&tx);
            }
            free(raw);
        }
        free(old);
    }
    forget(w, left_mempool);
    return 0;
}

/* --- the scheduler's view of the chain */

static uint32_t ops_tx(void *c, const uint8_t txid[32], const uint8_t **raw, size_t *len)
{
    watch *w = c;
    size_t i;
    for (i = 0; i < w->nsn; i++)
        if (memcmp(w->sn[i].txid, txid, 32) == 0) {
            *raw = w->sn[i].raw;
            *len = w->sn[i].len;
            return w->sn[i].height;
        }
    return GZ_TW_HEIGHT_NONE;
}

static uint32_t ops_spender(void *c, const uint8_t txid[32], uint32_t vout, uint8_t by[32], const uint8_t **raw,
                            size_t *len)
{
    watch *w = c;
    size_t i;
    for (i = 0; i < w->nsp; i++)
        if (w->sp[i].vout == vout && memcmp(w->sp[i].txid, txid, 32) == 0) {
            memcpy(by, w->sp[i].by, 32);
            *raw = w->sp[i].raw;
            *len = w->sp[i].len;
            return w->sp[i].height;
        }
    return GZ_TW_HEIGHT_NONE;
}

static const char *stop_name(uint8_t s)
{
    switch (s) {
    case GZ_TW_STOP_DONE: return "done";
    case GZ_TW_STOP_MEMBER: return "spent_by_member";
    case GZ_TW_STOP_SECOND_STAGE: return "second_stage";
    case GZ_TW_STOP_OTHER: return "spent_by_other";
    case GZ_TW_STOP_BAD_RECORD: return "bad_record";
    case GZ_TW_STOP_LAPSED: return "lapsed";
    default: return "running";
    }
}

static int sched_holds(void *ctx, uint64_t blob_id)
{
    return gz_tw_sched_holds(ctx, blob_id);
}

static void log_stop(void *ctx, size_t i)
{
    watch *w = ctx;
    gz_tw_ladder_state x;
    char sess[17];
    gz_tw_sched_get(w->s, i, &x);
    gz_tw_hex(x.session, 8, sess);
    logf_("ladder session=%s record=%u target=%u state=%s check=%u", sess, x.record, x.target, stop_name(x.stop),
          x.check);
}

static void tick(watch *w)
{
    static const gz_tw_chain_ops OPS = {ops_tx, ops_spender};
    const gz_tw_send *sends;
    uint64_t seed;
    size_t n, i;
    if (getrandom(&seed, sizeof seed, 0) != sizeof seed) seed = (uint64_t)time(NULL);
    n = gz_tw_sched_tick(w->s, w->tip, &OPS, w, seed, &sends);
    for (i = 0; i < n; i++) {
        gz_tw_tx tx;
        char id[65], sess[17];
        int ok = gz_twrpc_send(&w->cfg->rpc, sends[i].tx, sends[i].tx_len);
        if (gz_tw_tx_parse_rung(sends[i].tx, sends[i].tx_len, &tx)) continue;
        gz_tw_hex_rev(tx.txid, id);
        gz_tw_hex(sends[i].session, 8, sess);
        logf_("send session=%s record=%u target=%u rung=%u tip=%u txid=%s result=%s", sess, sends[i].record,
              sends[i].target, sends[i].rung, w->tip, id, ok == 0 ? "ok" : w->cfg->rpc.last_error);
        gz_tw_tx_free(&tx);
    }
    /* log each ladder's stop once: the ones that stopped since the last tick, never a scan of every ladder */
    gz_tw_sched_drain_stops(w->s, log_stop, w);
    /* an armed blob whose ladders all stopped may expire again (E5) */
    {
        size_t r = gz_tw_sched_release(w->s, w->e);
        gz_tw_sched_drain_stops(w->s, log_stop, w);   /* lapsed */
        if (r) logf_("released %zu armed blob(s): every ladder stopped or lapsed", r);
        /* the pin's bound for a blob armed before the start and not armed again since (4.3) */
        if (w->caught_up) {
            r = gz_tw_engine_unpin_unheld(w->e, w->start_tip, sched_holds, w->s);
            if (r) logf_("released %zu blob(s) armed before the start: not seen again within the bound", r);
        }
    }
}

/* ------------------------------------------------ the test build's spool */

#ifdef GZ_TOWER_TEST_BUILD
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static size_t put_ack(uint8_t *o, const gz_tw_ack *a)
{
    memcpy(o, a->locator, 16);
    o[16] = a->kind;
    put32(o + 17, a->retain_until);
    put32(o + 21, a->start_height);
    memcpy(o + 25, a->blob_hash, 32);
    memcpy(o + 57, a->sig, 64);
    return 121;
}

/* Requests (big-endian):
 *   1 open:   session 32, state_blob_size u32, sig 64, address 16
 *   2 store:  session 32, kind u8, locator 16, retain_until u32, sig 64, len u32, blob
 *   3 extend: session 32, locator 16, retain_until u32, sig 64
 *   4 check:  session 32, locator 16, challenge 32, sig 64
 * Answer: reason u16, then for store and extend the acknowledgement
 * (locator, kind, retain_until, start_height, blob hash, signature), for
 * check the answer and the tower's signature. */
static void serve_one(watch *w, const uint8_t *q, size_t n, uint8_t *rep, size_t *rlen)
{
    int r = GZ_TW_R_BAD_REQUEST;
    gz_tw_ack ack;
    size_t o = 2;
    if (n >= 1 + 32 + 4 + 64 + 16 && q[0] == 1) {
        uint8_t prefix[16];
        memcpy(prefix, q + 101, 16);
        memset(prefix + 15, 0, 1);
        r = gz_tw_session_open(w->e, q + 1, be32(q + 33), q + 37, q + 101, prefix);
    } else if (n >= 1 + 32 + 1 + 16 + 4 + 64 + 4 && q[0] == 2 && n == 1 + 32 + 1 + 16 + 4 + 64 + 4 + be32(q + 118)) {
        r = gz_tw_store(w->e, q + 1, q[33], q + 34, be32(q + 50), q + 122, be32(q + 118), q + 54, &ack);
        if (r == GZ_TW_OK) o += put_ack(rep + o, &ack);
        if (r == GZ_TW_OK && q[33] == GZ_TW_BLOB_STATE) queue_late(w, q + 34);
    } else if (n == 1 + 32 + 16 + 4 + 64 && q[0] == 3) {
        r = gz_tw_extend(w->e, q + 1, q + 33, be32(q + 49), q + 53, &ack);
        if (r == GZ_TW_OK) o += put_ack(rep + o, &ack);
    } else if (n == 1 + 32 + 16 + 32 + 64 && q[0] == 4) {
        r = gz_tw_check_blob(w->e, q + 1, q + 33, q + 49, q + 81, rep + 2, rep + 34);
        if (r == GZ_TW_OK) o += 96;
    }
    rep[0] = (uint8_t)(r >> 8);
    rep[1] = (uint8_t)r;
    *rlen = o;
}

static void serve_spool(watch *w)
{
    char dir[4200];
    DIR *d;
    struct dirent *de;
    snprintf(dir, sizeof dir, "%s/inbox", w->cfg->state_dir);
    d = opendir(dir);
    if (!d) return;
    while ((de = readdir(d))) {
        char p[8600], rp[8600], tp[8700];
        size_t nl = strlen(de->d_name), len = 0, rlen = 0;
        uint8_t *q = NULL, rep[256];
        FILE *f;
        if (nl < 5 || strcmp(de->d_name + nl - 4, ".req")) continue;
        snprintf(p, sizeof p, "%s/%s", dir, de->d_name);
        f = fopen(p, "rb");
        if (!f) continue;
        q = malloc(2 * 1024 * 1024);
        if (q) len = fread(q, 1, 2 * 1024 * 1024, f);
        fclose(f);
        if (!q) continue;
        serve_one(w, q, len, rep, &rlen);
        free(q);
        snprintf(rp, sizeof rp, "%s/%.*s.rep", dir, (int)(nl - 4), de->d_name);
        snprintf(tp, sizeof tp, "%s.tmp", rp);
        f = fopen(tp, "wb");
        if (f) {
            fwrite(rep, 1, rlen, f);
            fclose(f);
            rename(tp, rp);
        }
        unlink(p);
        logf_("spool %s reason=%u", de->d_name, (unsigned)(rep[0] << 8 | rep[1]));
    }
    closedir(d);
}
#endif

/* ---------------------------------------------------------------- main */

static int write_pub(const config *c, const gz_tw_engine *e)
{
    char p[4200], t[4300], hex[67];
    uint8_t pk[33];
    FILE *f;
    gz_tw_engine_tower_key(e, pk);
    gz_tw_hex(pk, 33, hex);
    snprintf(p, sizeof p, "%s/tower.pub", c->state_dir);
    snprintf(t, sizeof t, "%s.tmp", p);
    f = fopen(t, "w");
    if (!f) return -1;
    fprintf(f, "%s\n", hex);
    fclose(f);
    logf_("tower key %s", hex);
    return rename(t, p);
}

static int write_port(const config *c, uint16_t port)
{
    char p[4200], t[4300];
    FILE *f;
    snprintf(p, sizeof p, "%s/tower.port", c->state_dir);
    snprintf(t, sizeof t, "%s.tmp", p);
    f = fopen(t, "w");
    if (!f) return -1;
    fprintf(f, "%u\n", (unsigned)port);
    fclose(f);
    return rename(t, p);
}

int main(int argc, char **argv)
{
    config cfg;
    char why[256];
    const char *path = NULL;
    int check_only = 0, i, rc = 0;
    gz_tws *store = NULL;
    uint8_t secret[32];
    gz_sg_tw_key *tkey = NULL;
    size_t entries = 0;
    watch w;
    gz_twsrv *srv = NULL;
    static pthread_mutex_t elock = PTHREAD_MUTEX_INITIALIZER;
    char chain[32];
    uint32_t height;
    uint8_t best[32];
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--config") && i + 1 < argc) path = argv[++i];
        else if (!strcmp(argv[i], "--check")) check_only = 1;
        else {
            fprintf(stderr, "usage: gazpacho-tower --config FILE [--check]\n");
            return 2;
        }
    }
    if (!path) {
        fprintf(stderr, "usage: gazpacho-tower --config FILE [--check]\n");
        return 2;
    }
    if (load_config(path, &cfg, why, sizeof why)) {
        fprintf(stderr, "gazpacho-tower: refused: %s\n", why);
        return 2;
    }
    if (geteuid() == 0 && !cfg.test_allow_root) {
        fprintf(stderr, "gazpacho-tower: refused: it does not run as root; run it as its own user\n");
        return 2;
    }
    if (check_only) {
        printf("configuration ok: network %s\n", cfg.network);
        return 0;
    }
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    umask(077);
    /* the node first: a mainnet node, or another network, is refused before any state is touched */
    if (gz_twrpc_chain(&cfg.rpc, chain, &height, best)) {
        fprintf(stderr, "gazpacho-tower: cannot reach the node: %s\n", cfg.rpc.last_error);
        return 3;
    }
    if (gz_twrpc_network_id(chain) != cfg.net_id) {
        fprintf(stderr, "gazpacho-tower: refused: the node is on %s, not %s\n", chain, cfg.network);
        return 2;
    }
    mkdir(cfg.state_dir, 0700);
    {
        gz_tws_status st = gz_tws_open(&GZ_TWS_POSIX, cfg.state_dir, cfg.net_id, &store, secret);
        if (st != GZ_TWS_OK) {
            static const char *names[] = {"ok", "a system call failed", "the store exists but its key file is missing",
                                          "the key file is not the store's key",
                                          "the key file exists but the store is missing", "the store's header is bad",
                                          "the store is of another network"};
            fprintf(stderr, "gazpacho-tower: refused to start: %s\n", names[st]);
            return 2;
        }
    }
    memset(&w, 0, sizeof w);
    if (gz_tw_map_init(&w.sn_ix, 32) || gz_tw_map_init(&w.sp_ix, 36) || gz_tw_map_init(&w.w_tx, 32) ||
        gz_tw_map_init(&w.w_op, 36) || gz_tw_map_init(&w.wl_ix, 16))
        abort();
    w.cfg = &cfg;
    /* the key goes into signer/, which alone signs with it (WT-8). The
     * program's copy is kept only until the listener has its BOLT 8 static
     * key (3.4; signer.md 1's transport-key rule), then wiped below. */
    tkey = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, secret);
    w.e = tkey ? gz_tw_engine_new(tkey, &cfg.terms, gz_tws_persist, store) : NULL;
    if (!w.e) {
        gz_sg_tw_key_free(tkey);
        explicit_bzero(secret, sizeof secret);
        fprintf(stderr, "gazpacho-tower: refused: bad key or terms\n");
        return 2;
    }
    gz_tw_engine_set_tip(w.e, height, best);
    if (gz_tws_load(store, w.e, &entries) != GZ_TWS_OK) {
        explicit_bzero(secret, sizeof secret);
        fprintf(stderr, "gazpacho-tower: cannot read its store\n");
        return 3;
    }
    gz_tw_engine_expire(w.e);
    if (gz_tws_damaged(store)) {
        /* kept as found for the operator: the damaged entries were skipped, every checked entry was read */
        logf_("WARNING: the store had %zu damaged entr%s, skipped; the log is not compacted until it is looked at",
              gz_tws_damaged(store), gz_tws_damaged(store) == 1 ? "y" : "ies");
    } else if (gz_tws_compact(store, w.e) != GZ_TWS_OK) {
        logf_("compaction failed; the old log is kept");
    }
    if (gz_twrpc_incremental_fee(&cfg.rpc, &w.incr)) w.incr = 1000;
    w.s = gz_tw_sched_new(cfg.bury_depth, w.incr);
    write_pub(&cfg, w.e);
    /* the member-facing listener (TB-P3): its own threads, the engine only under elock */
    if (cfg.listen_host[0]) {
        srv = gz_twsrv_start(cfg.listen_host, cfg.listen_port, secret, cfg.net_id, w.e, &elock, &cfg.lim, log_line);
        if (!srv) {
            explicit_bzero(secret, sizeof secret);
            fprintf(stderr, "gazpacho-tower: cannot listen on %s port %u\n", cfg.listen_host, (unsigned)cfg.listen_port);
            return 3;
        }
        write_port(&cfg, gz_twsrv_port(srv));
        gz_twsrv_on_store(srv, queue_late, &w);   /* before the loop reads any block or the mempool */
    } else {
        logf_("no listen address: no member can reach this tower");
    }
    explicit_bzero(secret, sizeof secret);
#ifdef GZ_TOWER_TEST_BUILD
    {
        char inbox[4200];
        snprintf(inbox, sizeof inbox, "%s/inbox", cfg.state_dir);
        mkdir(inbox, 0700);
    }
#endif
    /* a restart continues from the chain: the last rescan_depth blocks are read again, and every
     * blob armed before the restart is still held (pinned in the store) to be armed again (TB-P4, E5) */
    w.base = height > cfg.rescan_depth ? height - cfg.rescan_depth : 0;
    w.start_tip = height;
    logf_("started network=%s tip=%u entries=%zu sessions=%zu blobs=%zu incrementalfee=%llu rescan_from=%u",
          cfg.network, height, entries, gz_tw_engine_sessions(w.e), gz_tw_engine_blobs(w.e),
          (unsigned long long)w.incr, w.base);
    while (!stop_flag) {
        int f;
        pthread_mutex_lock(&elock);
#ifdef GZ_TOWER_TEST_BUILD
        serve_spool(&w);
#endif
        f = follow(&w);
        if (f == -2) {
            pthread_mutex_unlock(&elock);
            rc = 2;
            break;
        }
        /* the mempool and the ladders run whatever happened to the blocks */
        poll_mempool(&w);
        if (w.nlate) arm_late(&w);
        if (w.dirty) {
            tick(&w);
            w.dirty = 0;
        }
        pthread_mutex_unlock(&elock);
        {
            struct timespec ts = {(time_t)(cfg.poll_ms / 1000), (long)(cfg.poll_ms % 1000) * 1000000L};
            nanosleep(&ts, NULL);
        }
    }
    logf_("stopping");
    if (srv) {
        unsigned long served = 0, limited = 0, refused = 0;
        gz_twsrv_counts(srv, &served, &limited, &refused);
        gz_twsrv_stop(srv);
        logf_("listener stopped served=%lu rate_limited=%lu refused_connections=%lu", served, limited, refused);
    }
    gz_tw_sched_free(w.s);
    gz_tw_engine_free(w.e);
    gz_tw_map_free(&w.sn_ix);
    gz_tw_map_free(&w.sp_ix);
    gz_tw_map_free(&w.w_tx);
    gz_tw_map_free(&w.w_op);
    gz_tw_map_free(&w.wl_ix);
    gz_sg_tw_key_free(tkey);
    gz_tws_close(store);
    return rc;
}

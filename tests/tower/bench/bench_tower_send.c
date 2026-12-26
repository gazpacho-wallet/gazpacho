/* bench_tower_send: what one SEND costs the tower, through its own node port
 * (program/tower/twrpc.c, Bitcoin Core JSON-RPC, a new connection per call,
 * as the tower program sends today), against a regtest node (T-7
 * measurements; docs/design-2026-12/TOWER-MEASUREMENTS.md).
 *
 *   bench_tower_send key                                 the x-only key the UTXOs pay
 *   bench_tower_send floor  PORT COOKIE N                RPC floor: connect only; getblockcount
 *   bench_tower_send tma    PORT COOKIE UTXOS N          testmempoolaccept per rung (not sent)
 *   bench_tower_send single PORT COOKIE UTXOS N THREADS  sendrawtransaction, one rung each
 *   bench_tower_send package PORT COOKIE UTXOS N THREADS submitpackage, 0-fee v3 parent + child
 *   bench_tower_send fanout PORT COOKIE UTXOS N_IN N_OUT  splits each UTXO (setup)
 *
 * UTXOS: lines "txid vout amount_sat", outputs paying `key`'s BIP 86 address.
 * Regtest only: the program refuses any other chain.
 *
 * Benchmark only: built with -DGZ_TOWER_BENCH=ON, never registered with
 * CTest. */
#define _GNU_SOURCE
#include "bench_common.h"
#include "twrpc.h"

#include <netdb.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

static bn_key KEY;
static uint8_t PAY_SPK[34];

typedef struct utxo {
    uint8_t txid[32];   /* internal order */
    uint32_t vout;
    uint64_t amount;
} utxo;

static size_t load_utxos(const char *path, utxo **out, size_t want)
{
    FILE *f = fopen(path, "r");
    char hex[80];
    unsigned vout;
    unsigned long long amt;
    size_t n = 0, cap = want ? want : 1024;
    utxo *u = malloc(cap * sizeof *u);
    if (!f || !u) return 0;
    while (n < want && fscanf(f, "%79s %u %llu", hex, &vout, &amt) == 3) {
        if (strlen(hex) != 64 || gz_tw_unhex_rev(hex, 64, u[n].txid)) break;
        u[n].vout = vout;
        u[n].amount = amt;
        n++;
    }
    fclose(f);
    *out = u;
    return n;
}

static gz_twrpc RPC0;
static void rpc_init(gz_twrpc *r, const char *port, const char *cookie)
{
    memset(r, 0, sizeof *r);
    snprintf(r->host, sizeof r->host, "localhost");
    r->port = (unsigned)atoi(port);
    snprintf(r->cookie_path, sizeof r->cookie_path, "%s", cookie);
    r->timeout_s = 60;
}

static int regtest_only(gz_twrpc *r)
{
    char chain[32];
    uint32_t h;
    uint8_t best[32];
    if (gz_twrpc_chain(r, chain, &h, best) || strcmp(chain, "regtest") != 0) {
        fprintf(stderr, "bench_tower_send: regtest only (%s)\n", r->last_error);
        return -1;
    }
    return 0;
}

/* one key-path rung (v2) or a v3 parent / child, signed by the bench key */
static size_t build(const utxo *u, uint32_t version, uint64_t fee, uint8_t *raw)
{
    return bn_rung(&KEY, u->txid, u->vout, u->amount, version, 0xfffffffdu, u->amount - fee, KEY.spk, raw);
}

static void txid_of(const uint8_t *raw, size_t len, uint8_t out[32])
{
    /* legacy serialization: drop marker, flag and the witness */
    uint8_t *buf = malloc(len);
    bn_view v;
    size_t o = 0, wit_len, i;
    if (!buf || bn_view_of(raw, len, &v)) abort();
    memcpy(buf, raw, 4);
    o = 4;
    wit_len = 1;
    for (i = 0; i < v.n_wit; i++) wit_len += 1 + v.wit_len[i];   /* items below 253 bytes */
    memcpy(buf + o, raw + 6, len - 6 - 4 - wit_len);
    o += len - 6 - 4 - wit_len;
    memcpy(buf + o, raw + len - 4, 4);
    o += 4;
    crypto_hash_sha256(out, buf, o);
    crypto_hash_sha256(out, out, 32);
    free(buf);
}

/* A fan-out: one input, n_out outputs of `each` to the bench key, key path,
 * about 2 sat/vB. raw holds 64 + 43 * n_out + 128 bytes. */
static size_t build_fanout(const utxo *u, size_t n_out, uint64_t each, uint8_t *raw)
{
    size_t o = 0, wit_at, i;
    bn_view v;
    uint8_t sh[32], sig[64];
    o += bn_put_le(raw + o, 2, 4);
    raw[o++] = 0;
    raw[o++] = 1;
    raw[o++] = 1;
    memcpy(raw + o, u->txid, 32);
    o += 32;
    o += bn_put_le(raw + o, u->vout, 4);
    raw[o++] = 0;
    o += bn_put_le(raw + o, 0xfffffffdu, 4);
    o += bn_put_cs(raw + o, n_out);
    for (i = 0; i < n_out; i++) {
        o += bn_put_le(raw + o, each, 8);
        raw[o++] = 34;
        memcpy(raw + o, KEY.spk, 34);
        o += 34;
    }
    wit_at = o;
    raw[o++] = 1;
    raw[o++] = 64;
    memset(raw + o, 0, 64);
    o += 64;
    o += bn_put_le(raw + o, 0, 4);
    if (bn_view_of(raw, o, &v)) return 0;
    bn_sighash(&v, u->amount, KEY.spk, 34, NULL, sh);
    if (bk_sign(KEY.sk, KEY.tweak, sh, sig)) return 0;
    memcpy(raw + wit_at + 2, sig, 64);
    return o;
}

/* Spends each UTXO of the file into n_out equal outputs, sends each fan-out,
 * and prints the new UTXOs ("txid vout amount") on stdout. */
static int run_fanout(const char *path, size_t n_in, size_t n_out)
{
    utxo *u = NULL;
    size_t got = load_utxos(path, &u, n_in), i, k;
    uint8_t *raw = malloc(64 + 43 * n_out + 128), id[32];
    char hex[65];
    if (got < n_in || !raw) return 1;
    for (i = 0; i < n_in; i++) {
        uint64_t fee = (uint64_t)(43 * n_out + 120) * 2, each = (u[i].amount - fee) / n_out;
        size_t len = build_fanout(&u[i], n_out, each, raw);
        if (!len || gz_twrpc_send(&RPC0, raw, len)) {
            fprintf(stderr, "bench_tower_send: fan-out refused: %s\n", RPC0.last_error);
            return 1;
        }
        txid_of(raw, len, id);
        gz_tw_hex_rev(id, hex);
        for (k = 0; k < n_out; k++) printf("%s %zu %llu\n", hex, k, (unsigned long long)each);
    }
    free(raw);
    free(u);
    return 0;
}

/* ------------------------------------------------------------ the runs */

typedef struct job {
    const char *port, *cookie;
    int mode;   /* 0 single, 1 package, 2 tma */
    uint8_t (*tx)[400];
    size_t *len;
    uint8_t (*child)[400];
    size_t *clen;
    size_t from, to;
    double *lat;
    size_t fails, unreadable;
    char last_err[512];
} job;

static void *run_job(void *va)
{
    job *j = va;
    gz_twrpc r;
    size_t i;
    char *params = malloc(4096), *res;
    rpc_init(&r, j->port, j->cookie);
    for (i = j->from; i < j->to; i++) {
        double t0 = bn_now();
        int ok;
        if (j->mode == 0) {
            ok = gz_twrpc_send(&r, j->tx[i], j->len[i]) == 0;
        } else {
            char *p = params;
            const char *m = j->mode == 1 ? "submitpackage" : "testmempoolaccept";
            p += sprintf(p, "[[\"");
            bn_hex(j->tx[i], j->len[i], p);
            p += 2 * j->len[i];
            if (j->mode == 1) {
                p += sprintf(p, "\",\"");
                bn_hex(j->child[i], j->clen[i], p);
                p += 2 * j->clen[i];
            }
            sprintf(p, "\"]]");
            ok = gz_twrpc_call(&r, m, params, &res) == 0;
            /* Core's submitpackage answer nests 7 levels deep; the tower's JSON reader
               (ports/chain/json.h) stops at 6. Counted apart; run.sh counts what the
               node accepted from its mempool. */
            if (!ok && j->mode == 1 && strstr(r.last_error, "not the expected JSON")) {
                j->unreadable++;
                ok = 1;
                res = NULL;
            }
            if (ok && res) {
                if (j->mode == 1 && !strstr(res, "\"success\"")) {
                    ok = 0;
                    snprintf(r.last_error, sizeof r.last_error, "%.500s", res);
                }
                if (j->mode == 2 && !strstr(res, "\"allowed\":true")) {
                    ok = 0;
                    snprintf(r.last_error, sizeof r.last_error, "%.500s", res);
                }
                free(res);
            }
        }
        j->lat[i] = (bn_now() - t0) * 1e6;
        if (!ok) {
            j->fails++;
            snprintf(j->last_err, sizeof j->last_err, "%s", r.last_error);
        }
    }
    free(params);
    return NULL;
}

/* this process's CPU time (user + system), seconds: the client's own work */
static double cpu_self(void)
{
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return (double)ru.ru_utime.tv_sec + (double)ru.ru_utime.tv_usec * 1e-6 + (double)ru.ru_stime.tv_sec +
           (double)ru.ru_stime.tv_usec * 1e-6;
}
static double CPU0;

static void report(const char *what, size_t n, int threads, size_t txs_per, double wall, double *lat, size_t fails,
                   const bn_cpu *a, const bn_cpu *b, double build_us)
{
    bn_stats s = bn_stats_of(lat, (int)n);
    double cpu = (cpu_self() - CPU0) * 1e6 / (double)n;
    printf("| %s | %zu | %d | %.2f | %.0f | %.0f | %.0f | %.0f | %.0f | %.0f | %.1f | %zu | %.1f | %.1f |\n", what, n,
           threads, wall, (double)n / wall, (double)(n * txs_per) / wall, s.median, s.p95, s.max, cpu, build_us, fails,
           bn_steal_pct(a, b), (double)(b->throttled_us - a->throttled_us) / 1000.0);
    fflush(stdout);
}

static int run_sends(const char *port, const char *cookie, const char *path, size_t n, int threads, int mode)
{
    utxo *u = NULL;
    size_t got = load_utxos(path, &u, n), i;
    uint8_t (*tx)[400] = malloc(n * sizeof *tx), (*child)[400] = NULL;
    size_t *len = malloc(n * sizeof *len), *clen = NULL;
    double *lat = malloc(n * sizeof *lat), t0, build_us, wall;
    pthread_t th[64];
    job jobs[64];
    bn_cpu a, b;
    size_t fails = 0;
    int t;
    if (got < n) {
        fprintf(stderr, "bench_tower_send: %zu UTXOs in %s, %zu wanted\n", got, path, n);
        return 1;
    }
    if (threads < 1 || threads > 64) threads = 1;
    if (mode == 1) {
        child = malloc(n * sizeof *child);
        clen = malloc(n * sizeof *clen);
    }
    /* build and sign first (the tower holds signed rungs; this is not its work) */
    t0 = bn_now();
    for (i = 0; i < n; i++) {
        if (mode == 1) {
            utxo cu;
            len[i] = build(&u[i], 3, 0, tx[i]);   /* a zero-fee TRUC parent */
            txid_of(tx[i], len[i], cu.txid);
            cu.vout = 0;
            cu.amount = u[i].amount;
            clen[i] = build(&cu, 3, 2 * 250, child[i]);   /* the child pays for both at about 2 sat/vB */
            if (!clen[i]) return 1;
        } else {
            len[i] = build(&u[i], 2, 2 * 111, tx[i]);   /* a rung: one input, one output, 2 sat/vB */
        }
        if (!len[i]) return 1;
    }
    build_us = (bn_now() - t0) * 1e6 / (double)n;
    bn_cpu_read(&a);
    CPU0 = cpu_self();
    t0 = bn_now();
    for (t = 0; t < threads; t++) {
        memset(&jobs[t], 0, sizeof jobs[t]);
        jobs[t].port = port;
        jobs[t].cookie = cookie;
        jobs[t].mode = mode;
        jobs[t].tx = tx;
        jobs[t].len = len;
        jobs[t].child = child;
        jobs[t].clen = clen;
        jobs[t].from = n * (size_t)t / (size_t)threads;
        jobs[t].to = n * (size_t)(t + 1) / (size_t)threads;
        jobs[t].lat = lat;
        pthread_create(&th[t], NULL, run_job, &jobs[t]);
    }
    for (t = 0; t < threads; t++) {
        pthread_join(th[t], NULL);
        fails += jobs[t].fails;
        if (jobs[t].unreadable)
            fprintf(stderr, "bench_tower_send: thread %d: %zu answers not readable by the tower's JSON reader\n", t,
                    jobs[t].unreadable);
        if (jobs[t].fails) fprintf(stderr, "bench_tower_send: thread %d: %zu refused, last: %s\n", t, jobs[t].fails,
                                   jobs[t].last_err);
    }
    wall = bn_now() - t0;
    bn_cpu_read(&b);
    report(mode == 0 ? "sendrawtransaction (one rung)" : mode == 1 ? "submitpackage (parent + child)"
                                                                   : "testmempoolaccept (one rung, not sent)",
           n, threads, mode == 1 ? 2 : 1, wall, lat, fails, &a, &b, build_us);
    free(u);
    free(tx);
    free(len);
    free(lat);
    free(child);
    free(clen);
    return fails ? 1 : 0;
}

static int run_floor(const char *port, size_t n)
{
    double *lat = malloc(n * sizeof *lat), t0, wall;
    size_t i;
    bn_cpu a, b;
    struct addrinfo hints, *ai;
    char *res;
    memset(&hints, 0, sizeof hints);
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo("localhost", port, &hints, &ai)) return 1;
    bn_cpu_read(&a);
    CPU0 = cpu_self();
    t0 = bn_now();
    for (i = 0; i < n; i++) {
        double t1 = bn_now();
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0 || connect(fd, ai->ai_addr, ai->ai_addrlen)) return 1;
        close(fd);
        lat[i] = (bn_now() - t1) * 1e6;
    }
    wall = bn_now() - t0;
    bn_cpu_read(&b);
    report("TCP connect and close only", n, 1, 1, wall, lat, 0, &a, &b, 0);
    freeaddrinfo(ai);
    bn_cpu_read(&a);
    CPU0 = cpu_self();
    t0 = bn_now();
    for (i = 0; i < n; i++) {
        double t1 = bn_now();
        if (gz_twrpc_call(&RPC0, "getblockcount", "[]", &res)) return 1;
        free(res);
        lat[i] = (bn_now() - t1) * 1e6;
    }
    wall = bn_now() - t0;
    bn_cpu_read(&b);
    report("getblockcount (the RPC round trip, no validation)", n, 1, 1, wall, lat, 0, &a, &b, 0);
    free(lat);
    return 0;
}

int main(int argc, char **argv)
{
    char hex[65];
    if (sodium_init() < 0) return 1;
    bn_tags_init();
    if (bn_key_init(&KEY, 21, 0)) return 1;
    memcpy(PAY_SPK, KEY.spk, 34);
    if (argc >= 2 && !strcmp(argv[1], "key")) {
        bn_hex(KEY.int_key, 32, hex);
        printf("%s\n", hex);
        return 0;
    }
    if (argc < 5) {
        fprintf(stderr, "usage: see the head of bench_tower_send.c\n");
        return 2;
    }
    rpc_init(&RPC0, argv[2], argv[3]);
    if (regtest_only(&RPC0)) return 1;
    if (!strcmp(argv[1], "floor")) return run_floor(argv[2], (size_t)atol(argv[4]));
    if (argc < 6) return 2;
    if (!strcmp(argv[1], "tma")) return run_sends(argv[2], argv[3], argv[4], (size_t)atol(argv[5]), 1, 2);
    if (argc < 7) return 2;
    if (!strcmp(argv[1], "fanout")) return run_fanout(argv[4], (size_t)atol(argv[5]), (size_t)atol(argv[6]));
    if (!strcmp(argv[1], "single"))
        return run_sends(argv[2], argv[3], argv[4], (size_t)atol(argv[5]), atoi(argv[6]), 0);
    if (!strcmp(argv[1], "package"))
        return run_sends(argv[2], argv[3], argv[4], (size_t)atol(argv[5]), atoi(argv[6]), 1);
    return 2;
}

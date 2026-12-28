/* SPDX-License-Identifier: MIT */
/* The program's own chain worker (gzp_chain_open: its thread, its HTTP, its verifier of a spend one source reports),
 * on the real clock, over an honest server and one or two others in this process: a made-up regtest chain, ten watched
 * outputs, the first four of them channels'. After a while the first is spent, by a transaction with a real signature,
 * and only the honest server is sure to show it.
 *
 *   test_program_chain_real                      the ctest: HH-31, a server that agrees and holds back the tip, and one
 *                                                that holds back the bytes; a few seconds each
 *   test_program_chain_real NAME SECONDS         one case for that long, its figures printed (NAME: tip, bytes, slow,
 *                                                two-slow, slow-liar); a block every 300 s, the breach after a third
 *
 * What the simulated clock of chain_fair leaves out (threads, sockets, the pace shared with the lookups) is in here. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "gazpacho/chain.h"
#include "pchain.h"

#define WATCHES 10
#define CHANNELS 4
#define AMOUNT 250000u
#define TIPS_MAX 512
#define SLOW_MS 13500u

enum { TIP = 0, BYTES, SLOW, TWO_SLOW, SLOW_LIAR, CASES };
static const char *const NAMES[CASES] = {"tip", "bytes", "slow", "two-slow", "slow-liar"};

static int failures, checks;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(c)) {                                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);       \
            failures++;                                                                  \
        }                                                                                \
    } while (0)

typedef struct {
    uint8_t b[256], id[32];
    size_t n;
} tx_t;

static pthread_mutex_t MU = PTHREAD_MUTEX_INITIALIZER; /* all of the following */
static struct {
    int scene, spent, answered;
    uint8_t hdr[TIPS_MAX][GZ_HEADER_LEN], id[TIPS_MAX][32];
    uint32_t top;
    tx_t prev[WATCHES], spender, answer;
    uint64_t spent_at, answered_at, last[WATCHES], gap, first_gap;
} S;

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}
static void wait_ms(uint32_t ms)
{
    struct timespec t = {(time_t)(ms / 1000), (long)(ms % 1000) * 1000000};
    nanosleep(&t, NULL);
}

/* ---- the chain ---- */

/* The key and the signature of tests/program/test_spendver.c: input 0 of S.spender, which spends S.prev[0]:0. */
static const uint8_t KEY[32] = {
    0xb9, 0xd4, 0x3a, 0x9c, 0xb2, 0x4f, 0x4a, 0x4b, 0x51, 0x59, 0x9a, 0x80, 0x5f, 0x24, 0x3c, 0x22,
    0x98, 0xd7, 0xfc, 0xb6, 0x8f, 0x41, 0xf7, 0x4f, 0x88, 0x58, 0x8c, 0xc0, 0x48, 0x7e, 0x5d, 0xa7,
};
static const uint8_t SIG[64] = {
    0x9c, 0xef, 0x7f, 0x27, 0x3a, 0x51, 0x34, 0xa1, 0x45, 0x3a, 0x7a, 0xa6, 0x0e, 0x85, 0x2a, 0x30,
    0x49, 0x3b, 0x24, 0xc7, 0xe1, 0x43, 0xc4, 0xb8, 0xa7, 0x19, 0x83, 0xc8, 0x05, 0x6c, 0x2c, 0x3f,
    0x65, 0x3b, 0x46, 0x84, 0x5e, 0x27, 0x6f, 0xff, 0xf4, 0x95, 0xdb, 0x03, 0x05, 0x17, 0x2a, 0x8c,
    0x97, 0x09, 0x84, 0xcd, 0x49, 0x2d, 0xc4, 0x43, 0x49, 0x91, 0x86, 0x6d, 0xb7, 0x21, 0xb8, 0x53,
};

static void put(tx_t *t, const void *p, size_t n)
{
    memcpy(t->b + t->n, p, n);
    t->n += n;
}
static void put_le(tx_t *t, uint64_t v, int n)
{
    for (int i = 0; i < n; i++) t->b[t->n++] = (uint8_t)(v >> (8 * i));
}
static void make(tx_t *t, const uint8_t from[32], uint64_t value, const uint8_t *spk, size_t len, const uint8_t *sig)
{
    t->n = 0;
    put_le(t, 2, 4);
    if (sig) put_le(t, 0x0100, 2);
    put_le(t, 1, 1);
    put(t, from, 32);
    put_le(t, 0, 5);
    put_le(t, 0xfffffffdu, 4);
    put_le(t, 1, 1);
    put_le(t, value, 8);
    put_le(t, len, 1);
    put(t, spk, len);
    if (sig) {
        put_le(t, 1, 1);
        put_le(t, 64, 1);
        put(t, sig, 64);
    }
    put_le(t, 0, 4);
    if (!gz_txid_from_raw(t->b, t->n, t->id)) abort();
}

static void mine(void) /* under MU, or before the threads */
{
    uint32_t h = S.top + 1;
    uint8_t *p = S.hdr[h];
    if (h >= TIPS_MAX) return;
    p[3] = 0x20;
    memcpy(p + 4, S.id[h - 1], 32);
    memcpy(p + 36, &h, 4);
    memcpy(p + 72, "\xff\xff\x7f\x20", 4);
    for (uint32_t n = 0;; n++) {
        memcpy(p + 76, &n, 4);
        if (gz_header_check_pow(p, GZ_NET_REGTEST) == GZ_POW_OK) break;
    }
    gz_header_hash(p, S.id[h]);
    S.top = h;
}

static void world(int scene)
{
    static const uint8_t end[] = {0xda, 0xe5, 0x49, 0x4d, 0xff, 0xff, 0x7f, 0x20, 2};
    static const uint8_t pay[22] = {0x00, 0x14, 0xab}, coin[32] = {0x42};
    uint8_t script[34] = {0x51, 0x20};
    memset(&S, 0, sizeof S);
    S.scene = scene;
    memcpy(script + 2, KEY, 32);
    S.hdr[0][0] = 1;
    if (!gz_hash_from_hex("4a5e1e4baab89f3a32518a88c31bc87f618f76673e2cc77ab2127b7afdeda33b", 64, S.hdr[0] + 36)) abort();
    memcpy(S.hdr[0] + 68, end, sizeof end);
    gz_header_hash(S.hdr[0], S.id[0]);
    for (int i = 0; i < 5; i++) mine();
    for (int i = 0; i < WATCHES; i++) {
        uint8_t from[32] = {0x42};
        from[1] = (uint8_t)i;
        make(&S.prev[i], i ? from : coin, AMOUNT, script, sizeof script, NULL);
    }
    make(&S.spender, S.prev[0].id, AMOUNT - 500, pay, sizeof pay, SIG);
    make(&S.answer, S.spender.id, AMOUNT - 1000, pay, sizeof pay, NULL);
}

/* ---- the servers ---- */

typedef struct {
    int ls, k; /* 0: the honest one */
} server_t;
typedef struct {
    int s, k;
} client_t;

static void hex(const uint8_t *b, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

/* The status, and the body in out. */
static int answer(int k, const char *path, const char *body, char *out)
{
    char h[65];
    uint8_t id[32], raw[256];
    size_t n = 0;
    int tip = !strncmp(path, "/blocks/tip/", 12), bytes = strstr(path, "/hex") != NULL;
    int lies = k && S.scene == SLOW_LIAR;
    out[0] = 0;
    if (k && ((S.scene == TIP && tip) || (S.scene == BYTES && bytes))) return 503;
    if (body) {
        if (!gz_hex_decode(body, strlen(body), raw, sizeof raw, &n) || !gz_txid_from_raw(raw, n, id)) return 400;
        if (!k && !memcmp(id, S.answer.id, 32) && !S.answered) {
            S.answered = 1;
            S.answered_at = now_ms();
        }
        gz_hash_to_hex(id, out);
        return 200;
    }
    if (!strcmp(path, "/blocks/tip/height")) return sprintf(out, "%u", S.top), 200;
    if (!strcmp(path, "/blocks/tip/hash")) return gz_hash_to_hex(S.id[S.top], out), 200;
    if (!strncmp(path, "/block-height/", 14)) {
        uint32_t at = (uint32_t)strtoul(path + 14, NULL, 10);
        if (at > S.top) return 404;
        return gz_hash_to_hex(S.id[at], out), 200;
    }
    if (!strncmp(path, "/block/", 7)) {
        for (uint32_t i = 0; i <= S.top; i++) {
            gz_hash_to_hex(S.id[i], h);
            if (!strncmp(path + 7, h, 64)) return hex(S.hdr[i], GZ_HEADER_LEN, out), 200;
        }
        return 404;
    }
    if (strncmp(path, "/tx/", 4) || strlen(path) < 68 || !gz_hash_from_hex(path + 4, 64, id)) return 404;
    for (int i = 0; i <= WATCHES; i++) {
        const tx_t *t = i < WATCHES ? &S.prev[i] : &S.spender;
        if (memcmp(t->id, id, 32) || (i == WATCHES && !S.spent)) continue;
        if (bytes) return hex(t->b, t->n, out), 200;
        if (i == WATCHES || !strstr(path, "/outspend/")) return 404;
        if (!k) {
            uint64_t now = now_ms(), gap = S.last[i] ? now - S.last[i] : 0;
            if (gap > S.gap) S.gap = gap;
            if (i < CHANNELS && gap > S.first_gap) S.first_gap = gap;
            S.last[i] = now;
        }
        if (i || !S.spent || lies) return sprintf(out, "{\"spent\":false}"), 200;
        gz_hash_to_hex(S.spender.id, h);
        return sprintf(out, "{\"spent\":true,\"txid\":\"%s\",\"vin\":0,\"status\":{\"confirmed\":false}}", h), 200;
    }
    return 404;
}

static void *talk(void *arg)
{
    client_t c = *(client_t *)arg;
    char q[4096], out[1024], a[1400], *body = NULL, *path, *sp;
    size_t n = 0, want = 0;
    ssize_t r;
    free(arg);
    while (n < sizeof q - 1 && (r = read(c.s, q + n, sizeof q - 1 - n)) > 0) {
        n += (size_t)r;
        q[n] = 0;
        if (!body && (body = strstr(q, "\r\n\r\n")) != NULL) {
            const char *l = strstr(q, "Content-Length: ");
            body += 4;
            want = l && l < body ? (size_t)strtoul(l + 16, NULL, 10) : 0;
        }
        if (body && (size_t)(q + n - body) >= want) break;
    }
    path = body ? strchr(q, ' ') : NULL;
    if (path && (sp = strchr(path + 1, ' ')) != NULL) {
        *sp = 0;
        int post = !strncmp(q, "POST", 4), zero = !strcmp(path + 1, "/block-height/0");
        if (c.k && S.scene >= SLOW && !zero) wait_ms(SLOW_MS);
        pthread_mutex_lock(&MU);
        int st = answer(c.k, path + 1, post ? body : NULL, out);
        pthread_mutex_unlock(&MU);
        int len = snprintf(a, sizeof a, "HTTP/1.1 %d x\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", st, strlen(out), out);
        r = send(c.s, a, (size_t)len, MSG_NOSIGNAL); /* the client may have left */
        (void)r;
    }
    close(c.s);
    return NULL;
}

static void *serve(void *arg)
{
    server_t *me = arg;
    for (;;) {
        pthread_t t;
        client_t *c;
        int s = accept(me->ls, NULL, NULL);
        if (s < 0) return NULL; /* shut down */
        if ((c = malloc(sizeof *c)) == NULL) abort();
        c->s = s;
        c->k = me->k;
        if (pthread_create(&t, NULL, talk, c) != 0) abort();
        pthread_detach(t);
    }
}

/* ---- a run ---- */

/* `ms`: how long; 0: until the answer is posted, or 120 s after the breach. */
static void run(int scene, uint64_t ms)
{
    static gzp_chain_t c;
    static const char *const ops[3] = {"a", "b", "c"};
    int n = scene == TWO_SLOW ? 3 : 2;
    server_t sv[3];
    pthread_t t[3];
    char url[3][64];
    const char *urls[3] = {url[0], url[1], url[2]};
    unsigned tips = 0, told = 0;
    uint64_t start, told_at = 0, block, breach;
    world(scene);
    for (int i = 0; i < n; i++) {
        /* three names of this machine: the program wants its sources on different hosts */
        static const char *const host[3] = {"127.0.0.1", "localhost", "[::1]"};
        int six = i == 2;
        struct sockaddr_in a4;
        struct sockaddr_in6 a6;
        struct sockaddr *sa = six ? (struct sockaddr *)&a6 : (struct sockaddr *)&a4;
        socklen_t len = six ? sizeof a6 : sizeof a4;
        memset(&a4, 0, sizeof a4);
        memset(&a6, 0, sizeof a6);
        a4.sin_family = AF_INET;
        a4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a6.sin6_family = AF_INET6;
        a6.sin6_addr = in6addr_loopback;
        sv[i].k = i;
        if ((sv[i].ls = socket(six ? AF_INET6 : AF_INET, SOCK_STREAM, 0)) < 0 || bind(sv[i].ls, sa, len) != 0 ||
            listen(sv[i].ls, 16) != 0 || getsockname(sv[i].ls, sa, &len) != 0 ||
            pthread_create(&t[i], NULL, serve, &sv[i]) != 0) {
            fprintf(stderr, "no local server\n");
            exit(1);
        }
        snprintf(url[i], sizeof url[i], "http://%s:%u", host[i], (unsigned)ntohs(six ? a6.sin6_port : a4.sin_port));
    }
    if (gzp_chain_open(&c, urls, ops, (size_t)n, GZ_NET_REGTEST, ms ? 60000 : 5000, NULL) != 0) {
        fprintf(stderr, "the chain did not open\n");
        exit(1);
    }
    for (int i = 0; i < WATCHES; i++)
        CHECK((i < CHANNELS ? gzp_chain_watch_channel : gzp_chain_watch_outpoint)(&c, S.prev[i].id, 0, 1, (uint32_t)i + 1) == 0);
    start = now_ms();
    block = start + 300000;
    breach = start + (ms ? ms / 3 : 5000);
    for (;;) {
        gz_event_t ev;
        struct pollfd p = {gzp_chain_fd(&c), POLLIN, 0};
        uint64_t now = now_ms();
        pthread_mutex_lock(&MU);
        if (now >= block) {
            mine();
            block += 300000;
        }
        /* right after the honest server said it was unspent */
        if (!S.spent && now >= breach && S.last[0] && now - S.last[0] < 1000) {
            S.spent = 1;
            S.spent_at = now;
        }
        int done = ms ? now >= start + ms : S.answered || now >= breach + 120000;
        pthread_mutex_unlock(&MU);
        if (done) break;
        (void)poll(&p, 1, 200);
        while (gzp_chain_take(&c, &ev) == 1) {
            if (ev.kind != GZ_EVENT_CHAIN) continue;
            if (ev.u.chain.kind == GZ_CHAIN_NEW_TIP) tips++;
            if ((ev.u.chain.kind == GZ_CHAIN_SPEND_ONE_SOURCE || ev.u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT) &&
                !memcmp(ev.u.chain.txid, S.spender.id, 32) && !told++) {
                told_at = now_ms();
                CHECK(gzp_chain_broadcast(&c, S.answer.b, S.answer.n, NULL) == 0);
            }
        }
        CHECK(gzp_chain_retry(&c) == 0);
    }
    gzp_chain_close(&c);
    pthread_mutex_lock(&MU);
    uint64_t end = now_ms();
    for (int i = 0; ms && i < WATCHES; i++) { /* not asked again by the end: at least this long */
        uint64_t gap = end - (S.last[i] ? S.last[i] : start);
        if (gap > S.gap) S.gap = gap;
        if (i < CHANNELS && gap > S.first_gap) S.first_gap = gap;
    }
    CHECK(S.spent && told && S.answered);
    printf("%s: %.0f s, %u blocks, %u tips told; the breach told after %.1f s and answered after %.1f s; "
           "unasked at most %.1f s, a channel's output %.1f s\n",
           NAMES[scene], (double)(end - start) / 1000, S.top - 5, tips, told ? (double)(told_at - S.spent_at) / 1000 : -1.0,
           S.answered ? (double)(S.answered_at - S.spent_at) / 1000 : -1.0, (double)S.gap / 1000, (double)S.first_gap / 1000);
    pthread_mutex_unlock(&MU);
    for (int i = 0; i < n; i++) {
        shutdown(sv[i].ls, SHUT_RDWR);
        pthread_join(t[i], NULL);
        close(sv[i].ls);
    }
}

int main(int argc, char **argv)
{
    gz_network_allow_regtest(true);
    if (argc == 3) {
        for (int i = 0; i < CASES; i++)
            if (!strcmp(argv[1], NAMES[i])) run(i, strtoull(argv[2], NULL, 10) * 1000);
    } else {
        run(TIP, 0);
        run(BYTES, 0);
    }
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

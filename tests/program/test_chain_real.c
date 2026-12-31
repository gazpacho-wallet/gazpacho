/* SPDX-License-Identifier: MIT */
/* The program's own chain worker and its guards (gzp_chain_open: their threads, their HTTP, the verifier of a spend one
 * source reports), on the real clock, over an honest server and one or two others in this process: a made-up regtest
 * chain, ten watched outputs, the first four of them channels'. The first is spent, right after the honest server's guard
 * was told that it is not, by a transaction with a real signature, and only the honest server is sure to show it.
 *
 *   test_program_chain_real SCENE    one scene: the answer must reach the honest server within BOUND_MS. SCENE: tip,
 *                                    bytes, hang, decoy (takes 14 s for each lie), early (names the spend before it is
 *                                    out), two-slow. About two minutes each, nearly all of it waiting.
 *   test_program_chain_real edges    a restart, a change of servers and an end while every request hangs, and the
 *                                    minimum fee asked while a server hangs: the loop never waits
 *
 *   test_program_chain_real backlog  more broadcasts than the worker and the backlog take while a server hangs: a watch
 *                                    and a penalty pass them, and none of it ends the program
 *   test_program_chain_real rows     the worker's queue is full of watches, and a fifth channel comes before the first is
 *                                    dropped: the guards look all the same
 *   test_program_chain_real resends  the real limits: a tip's 880 penalties sent again, twice, while a server hangs; then a
 *                                    confirmed breach's 44, a watch, a restart; and the same with one server (no guards):
 *                                    the last lane of the backlog (pchain.h), spec/channel.md 10.3b rule 9
 *   test_program_chain_real swap     a change of chain servers while a tip's penalties sent again wait at a server that
 *                                    takes none: made at once, by the rule (120) and by the person's "swap now" (880); they
 *                                    are asked of the new server in their order without another tip
 *   test_program_chain_real crowdN   0, 60 and 1,000 broadcasts wait, N servers of N + 1 hang and the honest one takes
 *                                    0.3 s for each transaction; then a channel that is already breached is watched, in a
 *                                    fresh program and after a restart: the penalty is out within CROWD_MS
 *
 * What the simulated clock of chain_guard leaves out (threads, sockets, the adapter) is in here. */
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
#include "csrc.h"
#include "pchain.h"
#include "wport.h"
#include "../../program/executor.c" /* execute_one: what the node's flag becomes at the worker */

#define WATCHES 10
#define CHANNELS 4
#define AMOUNT 250000u
#define TIPS_MAX 512
#define SLOW_MS 14000u
/* A look every 120 s, and then at most thirteen requests (docs/notes/chain-port.md), each a few ms here: a second of
 * these, and nine for a machine that is busy. */
#define BOUND_MS (GZ_CHAINW_LOOK_MS + 10000u)

/* A look, a telling and a penalty with nothing due before them: six requests (block 0, the spend, two transactions, one
 * broadcast in progress and the penalty), under a second here; the rest is for a machine that is busy. A queue in order
 * of coming would take 18 s for 60 broadcasts and 77 s for the 256 a guard holds. */
#define CROWD_MS 10000u
#define SERVERS 4

enum { TIP = 0, BYTES, HANG, DECOY, EARLY, TWO_SLOW, CASES, SWAP };
static const char *const NAMES[CASES] = {"tip", "bytes", "hang", "decoy", "early", "two-slow"};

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
    int scene, spent, answered, refused;
    int armed;      /* the chain is open: from now on they are slow or hang */
    int over;       /* the servers let go of what they hold */
    unsigned hung;  /* requests that hang now */
    unsigned posts; /* transactions sent to the honest one */
    uint32_t post_ms; /* what each takes there */
    int rec;          /* the server whose transactions POSTED has: the honest one, but in SWAP */
    uint8_t hdr[TIPS_MAX][GZ_HEADER_LEN], id[TIPS_MAX][32];
    uint32_t top;
    tx_t prev[WATCHES], spender, answer;
    uint64_t spent_at, answered_at, last[WATCHES];
} S;

static unsigned TALKS; /* connections being answered, under MU */
#define POSTED_MAX 4096
static uint8_t POSTED[POSTED_MAX][32]; /* what the honest server was sent, in order, under MU */
static unsigned N_POSTED;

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
    int early = k && S.scene == EARLY;
    out[0] = 0;
    if (k && ((S.scene == TIP && tip) || (S.scene == BYTES && bytes))) return 503;
    if (body) {
        if (!gz_hex_decode(body, strlen(body), raw, sizeof raw, &n) || !gz_txid_from_raw(raw, n, id)) return 400;
        if (!memcmp(id, S.answer.id, 32) && !S.spent) { /* what it spends is not there yet */
            S.refused += !k;
            return strcpy(out, "bad-txns-inputs-missingorspent"), 400;
        }
        S.posts += !k;
        if (k == S.rec && N_POSTED < POSTED_MAX) memcpy(POSTED[N_POSTED++], id, 32);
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
        if (memcmp(t->id, id, 32) || (i == WATCHES && !S.spent && !early)) continue;
        if (bytes) return hex(t->b, t->n, out), 200;
        if (i == WATCHES || !strstr(path, "/outspend/")) return 404;
        if (!k) S.last[i] = now_ms();
        if (k && S.scene == DECOY) { /* each output spent by a transaction that does not */
            gz_hash_to_hex(S.prev[(i + 1) % WATCHES].id, h);
            return sprintf(out, "{\"spent\":true,\"txid\":\"%s\",\"vin\":0,\"status\":{\"confirmed\":false}}", h), 200;
        }
        if (i || !(S.spent || early)) return sprintf(out, "{\"spent\":false}"), 200;
        gz_hash_to_hex(S.spender.id, h);
        return sprintf(out, "{\"spent\":true,\"txid\":\"%s\",\"vin\":0,\"status\":{\"confirmed\":false}}", h), 200;
    }
    return 404;
}

/* It takes `ms`, or until the servers are told to let go. */
static void hold(uint32_t ms)
{
    uint64_t end = now_ms() + ms;
    pthread_mutex_lock(&MU);
    S.hung++;
    while (S.armed && !S.over && now_ms() < end) {
        pthread_mutex_unlock(&MU);
        wait_ms(5);
        pthread_mutex_lock(&MU);
    }
    S.hung--;
    pthread_mutex_unlock(&MU);
}

static void *talk(void *arg)
{
    client_t c = *(client_t *)arg;
    pthread_mutex_lock(&MU);
    TALKS++;
    pthread_mutex_unlock(&MU);
    char q[4096], out[1024], a[1400], *body = NULL, *path, *sp;
    size_t n = 0, want = 0;
    ssize_t r;
    free(arg);
    if (c.k == 3) hold(UINT32_MAX);
    while (c.k != 3 && n < sizeof q - 1 && (r = read(c.s, q + n, sizeof q - 1 - n)) > 0) {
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
        if (c.k && !zero && (S.scene == DECOY || S.scene == TWO_SLOW)) hold(SLOW_MS);
        if (c.k && !zero && S.scene == HANG) hold(UINT32_MAX);
        if (!c.k && post && S.scene == SWAP) hold(UINT32_MAX);
        if (!c.k && post && S.post_ms) wait_ms(S.post_ms);
        pthread_mutex_lock(&MU);
        int st = answer(c.k, path + 1, post ? body : NULL, out);
        pthread_mutex_unlock(&MU);
        int len = snprintf(a, sizeof a, "HTTP/1.1 %d x\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", st, strlen(out), out);
        r = send(c.s, a, (size_t)len, MSG_NOSIGNAL); /* the client may have left */
        (void)r;
    }
    close(c.s);
    pthread_mutex_lock(&MU);
    TALKS--;
    pthread_mutex_unlock(&MU);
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

static server_t SV[SERVERS];
static pthread_t SV_T[SERVERS];
static char URL[SERVERS][64];

static void serve_all(int scene, int n)
{
    world(scene);
    for (int i = 0; i < n; i++) {
        /* four names of this machine: the program wants its sources on different hosts. The fourth is https, as every
         * other host must be; nothing here speaks it, so that server only ever hangs. */
        static const char *const host[SERVERS] = {
            "http://127.0.0.1", "http://localhost", "http://[::1]",
            "https://127.0.0.2"}; /* address-check: allow (loopback range, the fourth server's own host) */
        int six = i == 2;
        struct sockaddr_in a4;
        struct sockaddr_in6 a6;
        struct sockaddr *sa = six ? (struct sockaddr *)&a6 : (struct sockaddr *)&a4;
        socklen_t len = six ? sizeof a6 : sizeof a4;
        memset(&a4, 0, sizeof a4);
        memset(&a6, 0, sizeof a6);
        a4.sin_family = AF_INET;
        a4.sin_addr.s_addr = htonl(INADDR_LOOPBACK + (i == 3));
        a6.sin6_family = AF_INET6;
        a6.sin6_addr = in6addr_loopback;
        SV[i].k = i;
        if ((SV[i].ls = socket(six ? AF_INET6 : AF_INET, SOCK_STREAM, 0)) < 0 || bind(SV[i].ls, sa, len) != 0 ||
            listen(SV[i].ls, 32) != 0 || getsockname(SV[i].ls, sa, &len) != 0 ||
            pthread_create(&SV_T[i], NULL, serve, &SV[i]) != 0) {
            fprintf(stderr, "no local server\n");
            exit(1);
        }
        snprintf(URL[i], sizeof URL[i], "%s:%u", host[i], (unsigned)ntohs(six ? a6.sin6_port : a4.sin_port));
    }
}

static void serve_none(int n)
{
    unsigned left = 1;
    pthread_mutex_lock(&MU);
    S.over = 1;
    pthread_mutex_unlock(&MU);
    for (int i = 0; i < n; i++) {
        shutdown(SV[i].ls, SHUT_RDWR);
        pthread_join(SV_T[i], NULL);
        close(SV[i].ls);
    }
    while (left) { /* nobody still reads the world */
        wait_ms(5);
        pthread_mutex_lock(&MU);
        left = TALKS;
        pthread_mutex_unlock(&MU);
    }
}

static void open_chain(gzp_chain_t *c, int n, const gzp_chain_limits_t *lim)
{
    static const char *const ops[SERVERS] = {"a", "b", "c", "d"};
    const char *urls[SERVERS] = {URL[0], URL[1], URL[2], URL[3]};
    if (gzp_chain_open(c, urls, ops, (size_t)n, GZ_NET_REGTEST, 5000, lim) != 0) {
        fprintf(stderr, "the chain did not open\n");
        exit(1);
    }
    pthread_mutex_lock(&MU);
    S.armed = 1;
    pthread_mutex_unlock(&MU);
}

static int is_breach(const gz_event_t *ev)
{
    return ev->kind == GZ_EVENT_CHAIN &&
           (ev->u.chain.kind == GZ_CHAIN_SPEND_ONE_SOURCE || ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT) &&
           !memcmp(ev->u.chain.txid, S.spender.id, 32) && !memcmp(ev->u.chain.outpoint.txid, S.prev[0].id, 32);
}

static void scene(int which)
{
    static gzp_chain_t c;
    int n = which == TWO_SLOW ? 3 : 2;
    unsigned told = 0;
    uint64_t start;
    serve_all(which, n);
    open_chain(&c, n, NULL);
    CHECK(c.n_guards == (size_t)n);
    for (int i = 0; i < WATCHES; i++)
        CHECK((i < CHANNELS ? gzp_chain_watch_channel : gzp_chain_watch_outpoint)(&c, S.prev[i].id, 0, 1, (uint32_t)i + 1) == 0);
    start = now_ms();
    for (;;) {
        gz_event_t ev;
        gz_chainw_guard_stats st;
        struct pollfd p = {gzp_chain_fd(&c), POLLIN, 0};
        uint64_t now = now_ms();
        CHECK(gz_chainw_guard_stats_get(c.w, 0, &st));
        pthread_mutex_lock(&MU);
        /* the worst moment: right after the honest server's guard was told that all four are unspent; early: and after
         * the penalty of the spend named too soon was refused there twice, the guard's copy and the worker's */
        if (!S.spent && st.looks >= CHANNELS && S.last[0] && (which != EARLY || S.refused >= 2)) {
            S.spent = 1;
            S.spent_at = now;
        }
        int done = S.answered || now >= start + 2 * BOUND_MS;
        pthread_mutex_unlock(&MU);
        if (done) break;
        (void)poll(&p, 1, 20);
        while (gzp_chain_take(&c, &ev) == 1)
            if (is_breach(&ev)) {
                told++;
                CHECK(gzp_chain_broadcast(&c, S.answer.b, S.answer.n, NULL) == 0);
            }
        CHECK(gzp_chain_retry(&c) == 0);
    }
    /* The worker and its guards end at once, whatever still hangs. The rest of the program's end can wait for the
     * request its sources' monitor is making (csrc.c), which nothing interrupts: printed, no bound here. */
    uint64_t from = now_ms();
    gz_chainw_free(c.w);
    c.w = NULL;
    uint64_t closed = now_ms() - from;
    gzp_chain_close(&c);
    uint64_t whole = now_ms() - from;
    pthread_mutex_lock(&MU);
    CHECK(S.spent && told && S.answered);
    CHECK(S.answered && S.answered_at - S.spent_at <= BOUND_MS);
    CHECK(which != EARLY || (S.refused >= 2 && told >= 2));
    CHECK(closed < 3000);
    printf("%s: the breach answered after %.1f s (bound %.0f), told %u times, refused before it was out %d times; the worker and guards ended in %.2f s, the program's chain in %.2f\n",
           NAMES[which], S.answered ? (double)(S.answered_at - S.spent_at) / 1000 : -1.0, (double)BOUND_MS / 1000, told, S.refused,
           (double)closed / 1000, (double)whole / 1000);
    pthread_mutex_unlock(&MU);
    serve_none(n);
}

/* ---- the edges ---- */

static int mm_calls, mm_answered;
static void on_mempool(void *ctx, int answered, uint64_t value)
{
    (void)ctx;
    (void)value;
    mm_calls++;
    mm_answered = answered;
}

static void until_hung(unsigned n)
{
    for (int i = 0; i < 2000; i++) {
        pthread_mutex_lock(&MU);
        unsigned h = S.hung;
        pthread_mutex_unlock(&MU);
        if (h >= n) return;
        wait_ms(5);
    }
    CHECK(!"the requests hang");
}

/* The breach told within `ms`. */
static int breach_told(gzp_chain_t *c, uint32_t ms)
{
    uint64_t end = now_ms() + ms;
    int told = 0;
    while (!told && now_ms() < end) {
        gz_event_t ev;
        struct pollfd p = {gzp_chain_fd(c), POLLIN, 0};
        (void)poll(&p, 1, 20);
        while (gzp_chain_take(c, &ev) == 1) told = told || is_breach(&ev);
        CHECK(gzp_chain_retry(c) == 0);
    }
    return told;
}

static void edges(void)
{
    static gzp_chain_t c;
    static gzp_chain_client_t worker, lookup;
    gz_source_spec src[2];
    uint64_t from, v;
    serve_all(HANG, 2);
    pthread_mutex_lock(&MU);
    S.spent = 1;
    S.spent_at = now_ms();
    pthread_mutex_unlock(&MU);
    open_chain(&c, 2, NULL);
    c.mempool_answer = on_mempool;
    CHECK(c.n_guards == 2);
    /* the node's own action, through the executor: the flag reaches the guards, and only with it */
    static gzp_exec_t ex;
    gz_action_t a;
    ex.chain = &c;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_WATCH_OUTPOINT;
    a.u.watch_outpoint.depth = 1;
    a.u.watch_outpoint.gen = 1;
    memcpy(a.u.watch_outpoint.outpoint.txid, S.prev[1].id, 32);
    execute_one(&ex, &a);
    memcpy(a.u.watch_outpoint.outpoint.txid, S.prev[0].id, 32);
    a.u.watch_outpoint.first = 1;
    execute_one(&ex, &a);
    CHECK(!ex.fatal);
    /* the worker hangs at the other server; the honest one's guard tells it. Kills cg-executor-flag, cg-flag-lost. */
    CHECK(breach_told(&c, 5000));
    until_hung(2); /* the worker's request and a guard's */
    pthread_mutex_lock(&MU);
    CHECK(S.last[0] && !S.last[1]);
    pthread_mutex_unlock(&MU);

    /* the servers' minimum fee: the loop does not wait for the one that hangs */
    from = now_ms();
    CHECK(gzp_chain_mempool_min(&c, &v) == GZP_WPORT_LATER && v == 0);
    CHECK(now_ms() - from < 500);

    /* a restart: at once, and the new incarnation has its guards */
    from = now_ms();
    gzp_chain_restart(&c);
    CHECK(now_ms() - from < 500);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 2) == 0);
    CHECK(breach_told(&c, 5000));
    until_hung(2);

    /* a change of servers (the other order), with the watch as it was: its guards still look at it */
    src[0] = c.src[1];
    src[1] = c.src[0];
    CHECK(gzp_chain_client_open(&worker, src, 2, GZ_NET_REGTEST, 0, &c.opts, NULL, 0) == 0);
    CHECK(gzp_chain_client_open(&lookup, src, 2, GZ_NET_REGTEST, 0, &c.opts, NULL, 0) == 0);
    from = now_ms();
    CHECK(gzp_chain_swap(&c, &worker, &lookup, src, 2) == 1);
    CHECK(now_ms() - from < 3000); /* Kills cg-interrupt. */
    CHECK(c.n_guards == 2 && breach_told(&c, 5000)); /* Kills cg-swap-flag. */

    /* the minimum fee comes, from the one that answers, once the other's time is up (the test's servers let go) */
    pthread_mutex_lock(&MU);
    S.over = 1;
    pthread_mutex_unlock(&MU);
    from = now_ms();
    while (!mm_calls && now_ms() - from < 60000) {
        gz_event_t ev;
        wait_ms(20);
        while (gzp_chain_take(&c, &ev) == 1) {
        }
        CHECK(gzp_chain_retry(&c) == 0);
    }
    CHECK(mm_calls == 1);
    from = now_ms();
    gzp_chain_close(&c);
    CHECK(now_ms() - from < 3000);
    serve_none(2);

    /* one server: no guard, and a breach told as it always was */
    serve_all(TIP, 1);
    pthread_mutex_lock(&MU);
    S.spent = 1;
    pthread_mutex_unlock(&MU);
    open_chain(&c, 1, NULL);
    CHECK(c.n_guards == 0); /* Kills cg-one-server. */
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 1) == 0);
    CHECK(breach_told(&c, 10000));
    gzp_chain_close(&c);
    serve_none(1);
    printf("edges: done, minimum fee answers=%d\n", mm_answered);
}

/* A transaction that has nothing to do with a channel. */
static tx_t other(unsigned i)
{
    static const uint8_t pay[22] = {0x00, 0x14, 0xab};
    uint8_t in[32] = {0x77};
    tx_t t;
    in[1] = (uint8_t)i;
    in[2] = (uint8_t)(i >> 8);
    make(&t, in, AMOUNT, pay, sizeof pay, NULL);
    return t;
}
static int send_tx(gzp_chain_t *c, const tx_t *t) { return gzp_chain_broadcast(c, t->b, t->n, NULL); }

static int answered_within(uint32_t ms)
{
    uint64_t end = now_ms() + ms;
    for (int got = 0;; wait_ms(5)) {
        pthread_mutex_lock(&MU);
        got = S.answered;
        pthread_mutex_unlock(&MU);
        if (got || now_ms() > end) return got;
    }
}

/* The worker hangs with its sixteen broadcasts; a lane of the backlog has room for eight requests, the answers' for two. */
static void backlog(void)
{
    /* MORE: enough to fill the queue of the guard that hangs, never the honest one's */
    enum { SENT = 40, ROOM = 8, MORE = GZ_CHAINW_COPIES_MAX - SENT + 1 };
    static gzp_chain_t c;
    static const uint8_t pay[22] = {0x00, 0x14, 0xab};
    gzp_chain_limits_t lim;
    uint64_t id = 0, from;
    unsigned posts = 0;
    int more = 0;
    gz_chainw_guard_stats st;
    tx_t t[SENT], pen[2], kept, o;
    memset(&lim, 0, sizeof lim);
    lim.backlog = ROOM;
    serve_all(HANG, 2);
    open_chain(&c, 2, &lim);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 1) == 0);
    until_hung(2);
    for (int i = 0; i < SENT; i++) {
        t[i] = other((unsigned)i);
        CHECK(send_tx(&c, &t[i]) == 0);
        CHECK(i != GZ_CHAINW_MAX_BROADCASTS + 1 || c.n_backlog == 2);
        if (i == GZ_CHAINW_MAX_BROADCASTS + 1) {
            CHECK(send_tx(&c, &t[i]) == 0);
            CHECK(c.n_backlog == 2); /* one that waits there is not queued twice: Kills cg-waits-twice. */
            CHECK(send_tx(&c, &S.answer) == 0 && c.n_lane[GZP_LANE_SEND] == 3); /* no server has shown the breach yet */
        }
    }
    CHECK(c.n_backlog == ROOM - ROOM / 4); /* both guards have the rest: Kills cg-backlog-fills. */
    CHECK(gzp_chain_watch_tx(&c, t[0].id, 1, 2) == 0 && c.n_lane[GZP_LANE_WATCH] == 0); /* it passes them: Kills cg-watch-waits. */
    CHECK(gzp_chain_unwatch(&c, 1, t[0].id, 0) == 0 && c.n_lane[GZP_LANE_WATCH] == 0);
    make(&kept, S.spender.id, AMOUNT - 3000, pay, sizeof pay, NULL);
    CHECK(gzp_chain_broadcast(&c, kept.b, kept.n, &id) == 0 && id != 0 && c.n_backlog == ROOM - 1); /* Kills cg-result-waited. */
    for (from = now_ms(); posts <= SENT && now_ms() - from < 20000; wait_ms(20)) {
        pthread_mutex_lock(&MU);
        posts = S.posts;
        pthread_mutex_unlock(&MU);
    }
    CHECK(posts > SENT); /* Kills cg-copy-gone. */
    /* the queue of the guard that hangs is full too: its server has the next one from the worker or not at all */
    for (; more < MORE && c.n_lane[GZP_LANE_SEND] < ROOM; more++, wait_ms(2)) {
        o = other((unsigned)(SENT + more));
        CHECK(send_tx(&c, &o) == 0);
    }
    /* the honest server's guard has room still: one guard's copy is not every server's */
    CHECK(gz_chainw_guard_stats_get(c.w, 0, &st) && st.waiting < GZ_CHAINW_COPIES_MAX);
    CHECK(more < MORE && c.n_lane[GZP_LANE_SEND] == ROOM); /* Kills cg-spare-one. */
    /* and then the lane is: one more is not kept, and that does not end the program */
    o = other(9999);
    CHECK(send_tx(&c, &o) == 0 && c.n_lane[GZP_LANE_SEND] == ROOM); /* Kills cg-send-fatal. */
    CHECK(gzp_chain_broadcast(&c, t[1].b, t[1].n, &id) == 0 && id == 0); /* Kills cg-dropped-id. */
    /* a breach now: told, and every penalty goes, first at the worker too */
    pthread_mutex_lock(&MU);
    S.spent = 1;
    pthread_mutex_unlock(&MU);
    CHECK(gzp_chain_unwatch(&c, 0, S.prev[0].id, 0) == 0 && gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 3) == 0);
    CHECK(breach_told(&c, 5000));
    CHECK(send_tx(&c, &S.answer) == 0);
    CHECK(c.n_lane[GZP_LANE_ANSWER] == 1 && c.n_lane[GZP_LANE_SEND] == ROOM - 1); /* Kills cg-answer-lane, cg-moves-up. */
    CHECK(answered_within(5000));
    /* one whose result is waited for keeps its place and its id: the answer waits beside it */
    CHECK(send_tx(&c, &kept) == 0);
    CHECK(c.n_lane[GZP_LANE_ANSWER] == 2 && c.n_lane[GZP_LANE_SEND] == ROOM - 1); /* Kills cg-moves-awaited, ll-move-any. */
    for (int i = 0; i < 2; i++) { /* the oldest of three goes, for the newest */
        make(&pen[i], S.spender.id, AMOUNT - 2000 - (uint64_t)i, pay, sizeof pay, NULL);
        CHECK(send_tx(&c, &pen[i]) == 0 && c.n_lane[GZP_LANE_ANSWER] == 2); /* Kills cg-answers-grow. */
    }
    /* the servers let go: the answers leave the backlog before anything else does, the two newest have a result */
    pthread_mutex_lock(&MU);
    S.over = 1;
    pthread_mutex_unlock(&MU);
    int results[4] = {0, 0, 0, 0};
    for (from = now_ms(); now_ms() - from < 30000 && !(results[1] && results[2] && results[3] && c.n_backlog == 0);) {
        gz_event_t ev;
        struct pollfd p = {gzp_chain_fd(&c), POLLIN, 0};
        (void)poll(&p, 1, 20);
        while (gzp_chain_take(&c, &ev) == 1) {
            if (ev.kind != GZ_EVENT_CHAIN || ev.u.chain.kind != GZ_CHAIN_BROADCAST_RESULT) continue;
            results[0] += !memcmp(ev.u.chain.txid, S.answer.id, 32);
            results[3] += !memcmp(ev.u.chain.txid, kept.id, 32);
            for (int i = 0; i < 2; i++) results[i + 1] += !memcmp(ev.u.chain.txid, pen[i].id, 32);
        }
        CHECK(gzp_chain_retry(&c) == 0);
        CHECK(c.n_lane[GZP_LANE_ANSWER] == 0 || c.n_lane[GZP_LANE_SEND] == ROOM - 1);
    }
    CHECK(results[0] == 0 && results[1] == 1 && results[2] == 1 && results[3] == 1 && c.n_backlog == 0); /* Kills cg-newest-goes. */
    gzp_chain_close(&c);
    serve_none(2);
    printf("backlog: %u sent to the honest server, %d more before the lane was full\n", posts, more);
}

/* The worker hangs and its queue is full of watches set again and again: the guards do not wait for it. Four channels
 * are watched when a fifth comes, breached: it has the first place that is free. */
static void rows(void)
{
    enum { ROOM = 40 };
    static gzp_chain_t c;
    gzp_chain_limits_t lim;
    int n = 0;
    memset(&lim, 0, sizeof lim);
    lim.small = 1;
    lim.backlog = ROOM;
    serve_all(HANG, 2);
    pthread_mutex_lock(&MU);
    S.spent = 1;
    pthread_mutex_unlock(&MU);
    open_chain(&c, 2, &lim);
    CHECK(gzp_chain_watch_outpoint(&c, S.prev[9].id, 0, 1, 1) == 0);
    until_hung(1);
    while (n++ < 100 && c.n_lane[GZP_LANE_WATCH] == 0) CHECK(gzp_chain_watch_outpoint(&c, S.prev[9].id, 0, 1, 1) == 0);
    CHECK(c.n_lane[GZP_LANE_WATCH] == 1);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 2) == 0 && c.n_lane[GZP_LANE_WATCH] == 2);
    CHECK(breach_told(&c, 5000));
    CHECK(gzp_chain_watch_outpoint(&c, S.prev[0].id, 0, 1, 3) == 0); /* set again without the flag: still a channel's */
    CHECK(gzp_chain_unwatch(&c, 0, S.prev[0].id, 0) == 0);
    for (int i = 1; i < 5; i++) CHECK(gzp_chain_watch_channel(&c, S.prev[i].id, 0, 1, 4) == 0);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 5) == 0);
    CHECK(gzp_chain_watch_outpoint(&c, S.prev[0].id, 0, 1, 6) == 0);
    CHECK(!breach_told(&c, 1000)); /* all four places are taken */
    CHECK(gzp_chain_unwatch(&c, 0, S.prev[1].id, 0) == 0);
    CHECK(breach_told(&c, 5000)); /* Kills cg-place-lost, cg-place-kept, cg-flag-dropped. */
    CHECK(c.n_lane[GZP_LANE_WATCH] > 2);
    /* a full lane of watches is fatal, as a full backlog always was: the node starts again and sets them again */
    for (n = 0; n < ROOM && gzp_chain_watch_outpoint(&c, S.prev[9].id, 0, 1, 1) == 0; n++) {
    }
    CHECK(n < ROOM && c.n_lane[GZP_LANE_WATCH] == ROOM && c.why && !strcmp(c.why, "chain-backlog-full"));
    gzp_chain_restart(&c);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 1) == 0);
    CHECK(breach_told(&c, 5000));
    gzp_chain_close(&c);
    serve_none(2);
    printf("rows: done\n");
}

/* Where the honest server was first sent `id`, from `from` on; -1: not. */
static int posted_at(const uint8_t id[32], unsigned from)
{
    int at = -1;
    pthread_mutex_lock(&MU);
    for (unsigned i = from; i < N_POSTED && at < 0; i++)
        if (!memcmp(POSTED[i], id, 32)) at = (int)i;
    pthread_mutex_unlock(&MU);
    return at;
}
static unsigned posted(void)
{
    pthread_mutex_lock(&MU);
    unsigned n = N_POSTED;
    pthread_mutex_unlock(&MU);
    return n;
}
static unsigned posted_within(unsigned n, uint32_t ms)
{
    for (uint64_t end = now_ms() + ms; posted() < n && now_ms() < end;) wait_ms(5);
    return posted();
}
static int send_again(gzp_chain_t *c, const tx_t *t) { return gzp_chain_broadcast_again(c, t->b, t->n); }

/* Takes what the worker tells and asks again, until the backlog is empty or `ms` are over. Asserts at every turn that
 * the lanes leave in their order: no penalty sent again while an answer or anything else sent waits. */
static void run_dry(gzp_chain_t *c, uint32_t ms)
{
    size_t again0 = c->n_lane[GZP_LANE_AGAIN];
    for (uint64_t end = now_ms() + ms; c->n_backlog && now_ms() < end;) {
        gz_event_t ev;
        struct pollfd p = {gzp_chain_fd(c), POLLIN, 0};
        (void)poll(&p, 1, 20);
        while (gzp_chain_take(c, &ev) == 1) {
        }
        CHECK(gzp_chain_retry(c) == 0);
        CHECK(c->n_lane[GZP_LANE_ANSWER] + c->n_lane[GZP_LANE_SEND] + c->n_lane[GZP_LANE_WATCH] == 0 ||
              c->n_lane[GZP_LANE_AGAIN] == again0);
    }
    CHECK(c->n_backlog == 0);
}

/* THE REAL LIMITS (review e of #427, Medium 1; review f, finding 1; spec/channel.md 10.3b rule 9): the worker's 16
 * broadcasts, the backlog's 1,024 a lane, a guard's 256 copies, and a tip's 880 penalties sent again of four channels
 * with five revoked commitments each (GZ_NODE_MAX_RESENDS), 44 of them a confirmed breach's (GZ_CH_MAX_PENALTY). */
static void resends(void)
{
    enum { TIP = GZ_NODE_MAX_RESENDS, LEAD = 44, UP = 4, PART = 120 };
    static gzp_chain_t c;
    static gzp_exec_t ex;
    static gzp_options_t opt;
    static tx_t t[TIP], pen[LEAD];
    static const uint8_t pay[22] = {0x00, 0x14, 0xab};
    gz_chainw_guard_stats st;
    gz_action_t a;
    unsigned mark;
    int at, last;
    for (unsigned i = 0; i < TIP; i++) t[i] = other(i);

    /* ---- two servers, one hangs: guards ---- */
    serve_all(HANG, 2);
    open_chain(&c, 2, NULL);
    CHECK(c.n_guards == 2 && c.backlog_cap == GZP_CHAIN_BACKLOG);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 1) == 0);
    until_hung(2);
    /* a tip: the first five as the node's own actions, through the executor */
    ex.chain = &c;
    ex.opt = &opt;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_BROADCAST;
    a.u.broadcast.again = 1;
    for (unsigned i = 0; i < TIP; i++) {
        if (i < 5) {
            a.u.broadcast.tx.data = t[i].b;
            a.u.broadcast.tx.len = t[i].n;
            execute_one(&ex, &a);
            CHECK(!ex.fatal);
        } else {
            CHECK(send_again(&c, &t[i]) == 0);
        }
        /* one at a time is with the worker, the rest wait in the last lane. Kills ll-executor, ll-lane, ll-one-at-a-time. */
        CHECK(c.n_lane[GZP_LANE_AGAIN] == i && c.n_lane[GZP_LANE_SEND] == 0 && c.n_lane[GZP_LANE_ANSWER] == 0);
    }
    CHECK(c.again_id != 0 && c.n_backlog == TIP - 1 && !c.why);
    /* the next tips, the worker still hung: none that waits is kept twice (the one the worker holds is asked again), and
     * the lane never holds more than a tip's. Kills ll-twice. */
    for (int tip = 0; tip < 2; tip++) {
        for (unsigned i = 0; i < TIP; i++) CHECK(send_again(&c, &t[i]) == 0);
        CHECK(c.n_lane[GZP_LANE_AGAIN] == TIP && c.n_backlog == TIP && !c.why);
    }
    /* no guard has a copy of them, so the honest server has had none: its guard's queue is for what answers a breach.
     * Kills ll-copies. */
    wait_ms(500);
    for (size_t g = 0; g < 2; g++) CHECK(gz_chainw_guard_stats_get(c.w, g, &st) && st.waiting == 0 && st.sent == 0);
    CHECK(posted() == 0);
    /* a watch passes them all */
    CHECK(gzp_chain_watch_tx(&c, t[0].id, 1, 2) == 0 && c.n_lane[GZP_LANE_WATCH] == 0);
    /* THE CONFIRMED BREACH: its server shows it, and its 44 penalties are the next 44 transactions the honest server is
     * sent, while 880 wait and the worker hangs. */
    pthread_mutex_lock(&MU);
    S.spent = 1;
    pthread_mutex_unlock(&MU);
    CHECK(gzp_chain_unwatch(&c, 0, S.prev[0].id, 0) == 0 && gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 3) == 0);
    CHECK(breach_told(&c, 5000));
    pen[0] = S.answer;
    for (unsigned i = 1; i < LEAD; i++) make(&pen[i], S.spender.id, AMOUNT - 2000 - i, pay, sizeof pay, NULL);
    uint64_t from = now_ms();
    for (unsigned i = 0; i < LEAD; i++) CHECK(send_tx(&c, &pen[i]) == 0);
    /* the worker has room for fifteen beside the one it holds; the others wait as answers, before every resend */
    CHECK(c.n_lane[GZP_LANE_ANSWER] == LEAD - (GZ_CHAINW_MAX_BROADCASTS - 1) && c.n_lane[GZP_LANE_AGAIN] == TIP);
    CHECK(posted_within(LEAD, 2 * CROWD_MS) == LEAD);
    uint64_t took = now_ms() - from;
    for (unsigned i = 0; i < LEAD; i++) CHECK(posted_at(pen[i].id, 0) >= 0);
    wait_ms(300);
    CHECK(posted() == LEAD); /* and nothing else */
    /* a report sends four that wait as resends (their breach is confirmed now): they leave the last lane for the lane of
     * what is sent, and the guards have them. Kills ll-no-move-up. */
    for (unsigned i = TIP - UP; i < TIP; i++) CHECK(send_tx(&c, &t[i]) == 0);
    CHECK(c.n_lane[GZP_LANE_AGAIN] == TIP - UP && c.n_lane[GZP_LANE_SEND] == UP && !c.why);
    CHECK(posted_within(LEAD + UP, 2 * CROWD_MS) == LEAD + UP);
    for (unsigned i = TIP - UP; i < TIP; i++) CHECK(posted_at(t[i].id, 0) >= (int)LEAD);
    printf("resends: %d waiting, the worker hung: a confirmed breach's %d penalties were at the honest server %.2f s "
           "after they were asked for\n", TIP, LEAD, (double)took / 1000);
    /* a restart while the worker holds one: the next tip's first is taken again. Kills ll-restart-stuck. */
    gzp_chain_restart(&c);
    CHECK(c.n_backlog == 0 && c.again_id == 0);
    CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 4) == 0);
    for (unsigned i = 0; i < PART; i++) CHECK(send_again(&c, &t[i]) == 0);
    CHECK(c.n_lane[GZP_LANE_AGAIN] == PART - 1 && c.again_id != 0);
    for (unsigned i = 1; i <= 20; i++) CHECK(send_tx(&c, &pen[i]) == 0); /* five more than the worker has room for */
    CHECK(c.n_lane[GZP_LANE_ANSWER] + c.n_lane[GZP_LANE_SEND] == 5 && c.n_lane[GZP_LANE_AGAIN] == PART - 1);
    /* a tip names one of those that wait there: it is not queued again behind them */
    CHECK(send_again(&c, &pen[20]) == 0);
    CHECK(c.n_lane[GZP_LANE_ANSWER] + c.n_lane[GZP_LANE_SEND] == 5 && c.n_lane[GZP_LANE_AGAIN] == PART - 1);
    /* the servers let go: every lane before the last, then the resends in the order the node gave them, each once
     * (a part of a tip's, PART: one at a time, the whole 880 take minutes even here). Kills ll-again-stuck. */
    mark = posted();
    pthread_mutex_lock(&MU);
    S.over = 1;
    pthread_mutex_unlock(&MU);
    for (unsigned i = 0; i < PART; i++) CHECK(send_again(&c, &t[i]) == 0); /* a tip while they leave */
    run_dry(&c, 240000);
    last = -1;
    for (unsigned i = 1; i < PART; i++) {
        at = posted_at(t[i].id, mark);
        CHECK(at > last);
        last = at > last ? at : last;
    }
    CHECK(!c.why);
    gzp_chain_close(&c);
    serve_none(2);

    /* ---- one server: no guards. The one line of everything else is as it was; the last lane is behind it. ---- */
    for (int full = 0; full < 2; full++) {
        enum { FEW = 40, ROOM = 8 };
        gzp_chain_limits_t lim;
        memset(&lim, 0, sizeof lim);
        lim.backlog = full ? ROOM : 0;
        serve_all(HANG, 1);
        S.post_ms = 300;
        pthread_mutex_lock(&MU);
        N_POSTED = 0;
        pthread_mutex_unlock(&MU);
        open_chain(&c, 1, &lim);
        CHECK(c.n_guards == 0);
        for (unsigned i = 0; i < FEW; i++) CHECK(send_again(&c, &t[i]) == 0);
        for (unsigned i = 0; i < FEW; i++) CHECK(send_again(&c, &t[i]) == 0);
        /* full: the newcomer is left out, never fatal. Kills ll-full-fatal. */
        CHECK(c.n_lane[GZP_LANE_AGAIN] == (full ? ROOM : FEW) && c.n_lane[GZP_LANE_WATCH] == 0 && !c.why);
        /* a watch and another broadcast do not wait behind them. Kills ll-own-line. */
        CHECK(gzp_chain_watch_tx(&c, t[0].id, 1, 2) == 0 && c.n_lane[GZP_LANE_WATCH] == 0);
        CHECK(send_tx(&c, &pen[3]) == 0 && c.n_lane[GZP_LANE_WATCH] == 0);
        /* more of them than the worker has room for: three wait in the one line. A tip that names one of those does
         * not queue it again behind them. Kills ll-again-beside. */
        for (unsigned i = 4; i <= 20; i++) CHECK(send_tx(&c, &pen[i]) == 0);
        CHECK(c.n_lane[GZP_LANE_WATCH] == 3);
        CHECK(send_again(&c, &pen[20]) == 0);
        CHECK(c.n_lane[GZP_LANE_AGAIN] == (full ? ROOM : FEW) && c.n_lane[GZP_LANE_WATCH] == 3 && !c.why);
        run_dry(&c, 120000);
        /* the one the worker held, the lane's, and the eighteen that are no resends */
        CHECK(posted_within((full ? ROOM : FEW) + 19, 60000) == (full ? ROOM : FEW) + 19u);
        /* the ones kept are the first the node gave, the ones it put first; the newcomers were left out. Kills
         * ll-full-grows (the oldest leaving for the newest). */
        for (unsigned i = 0; i <= ROOM; i++) CHECK(posted_at(t[i].id, 0) >= 0);
        CHECK((posted_at(t[FEW - 1].id, 0) < 0) == (full != 0));
        at = posted_at(pen[3].id, 0);
        CHECK(at >= 0 && at <= 1); /* behind the one the worker held at most */
        CHECK(!c.why);
        gzp_chain_close(&c);
        serve_none(1);
    }
}

/* One turn of the program's loop: what the worker tells, then what waits, then a ready change of servers. */
static void swap_turn(gzp_chain_t *c)
{
    gz_event_t ev;
    struct pollfd p = {gzp_chain_fd(c), POLLIN, 0};
    (void)poll(&p, 1, 20);
    while (gzp_chain_take(c, &ev) == 1) {
    }
    CHECK(gzp_chain_retry(c) == 0);
}

/* A CHANGE OF CHAIN SERVERS UNDER THE FLOOD (reviews g and h of #427, Medium): the program runs on a server that answers
 * everything but takes no transaction, so the last lane never empties. */
static void swap(void)
{
    /* ALL: how many are followed to the new server, which takes one after the other in about 0.3 s. By the rule a part of
     * a tip's waits and every one is followed; confirmed by the person a whole tip's waits, and the first are. */
    enum { TIP = GZ_NODE_MAX_RESENDS, ALL = 120 };
    static tx_t t[TIP];
    static gzp_chain_client_t worker, lookup;
    static gzp_csrc_view_t v;
    for (unsigned i = 0; i < TIP; i++) t[i] = other(i);
    for (int forced = 0; forced < 2; forced++) {
        static gzp_chain_t c;
        gzp_chain_opts_t opts;
        gz_source_spec old, src;
        char why[200];
        uint64_t end, from;
        int last = -1;
        const unsigned flood = forced ? TIP : ALL, first = forced ? 1 : 0;
        serve_all(SWAP, 2);
        pthread_mutex_lock(&MU);
        S.rec = 1;
        N_POSTED = 0;
        pthread_mutex_unlock(&MU);
        CHECK(gz_source_parse(GZ_SOURCE_ESPLORA, URL[0], &old, why, sizeof why));
        CHECK(gz_source_parse(GZ_SOURCE_ESPLORA, URL[1], &src, why, sizeof why));
        memset(&opts, 0, sizeof opts);
        opts.monitor_ms = 200;
        opts.accept_one = 1;
        CHECK(gzp_chain_open_sources(&c, &old, 1, GZ_NET_REGTEST, 5000, NULL, &opts) == 0);
        pthread_mutex_lock(&MU);
        S.armed = 1;
        pthread_mutex_unlock(&MU);
        CHECK(gzp_chain_watch_outpoint(&c, S.prev[1].id, 0, 1, 1) == 0);
        /* anything else that waits on the old worker still holds a change back: a broadcast without its result */
        CHECK(gzp_chain_client_open(&worker, &src, 1, GZ_NET_REGTEST, 0, &c.opts, NULL, 0) == 0);
        CHECK(gzp_chain_client_open(&lookup, &src, 1, GZ_NET_REGTEST, 0, &c.opts, NULL, 0) == 0);
        CHECK(send_tx(&c, &S.spender) == 0 && c.inflight == 1);
        CHECK(gzp_chain_swap(&c, &worker, &lookup, &src, 1) == 0); /* Kills ll-swap-any-broadcast. */
        for (unsigned i = 1; i <= GZ_CHAINW_MAX_BROADCASTS; i++) {
            tx_t o = other(TIP + i);
            CHECK(send_tx(&c, &o) == 0);
        }
        /* with one server one that waits in the one line is not kept twice. Kills ll-line-twice. */
        tx_t o = other(TIP + GZ_CHAINW_MAX_BROADCASTS);
        CHECK(c.n_lane[GZP_LANE_WATCH] == 1 && send_tx(&c, &o) == 0 && c.n_lane[GZP_LANE_WATCH] == 1);
        CHECK(gzp_chain_swap(&c, &worker, &lookup, &src, 1) == 0);
        c.inflight = 0; /* the held request alone */
        CHECK(gzp_chain_swap(&c, &worker, &lookup, &src, 1) == 0); /* Kills ll-swap-any-request. */
        gzp_chain_restart(&c);
        gzp_chain_client_close(&worker);
        gzp_chain_client_close(&lookup);
        CHECK(gzp_chain_watch_outpoint(&c, S.prev[1].id, 0, 1, 1) == 0);

        /* the flood */
        for (unsigned i = 0; i < flood; i++) CHECK(send_again(&c, &t[i]) == 0);
        CHECK(c.again_id != 0 && c.n_backlog == flood - 1);
        /* nothing to ask before that one's result: the loop does not turn for it. Kills ll-idle-turns. */
        CHECK(gzp_chain_timeout(&c, 0) == -1);
        if (forced) {
            /* the server in use tells a tip of its own: only the person's "swap now" changes it. And a tip asked for the
             * one the worker holds again: it is in the lane, and is not put back a second time. Kills ll-swap-twice. */
            CHECK(send_again(&c, &t[0]) == 0 && c.n_lane[GZP_LANE_AGAIN] == TIP);
            until_hung(1); /* the worker tells no tip from here on */
            swap_turn(&c);
            pthread_mutex_lock(&c.tip_mu);
            c.tip.hash[0] ^= 1;
            pthread_mutex_unlock(&c.tip_mu);
        }
        CHECK(gzp_csrc_propose(&c, &src, 1) == 0);
        from = now_ms();
        end = from + 60000;
        if (forced) {
            do {
                swap_turn(&c);
                gzp_csrc_view(&c, &v);
            } while (now_ms() < end && gzp_csrc_swap_now(&c, v.version) != 0);
            CHECK(strcmp(c.src[0].url, old.url) == 0);
            from = now_ms();
            end = from + 10000;
        }
        /* made although the lane is full and one is at the server that takes none. Kills ll-swap-waits, ll-swap-waits-one. */
        do {
            swap_turn(&c);
            gzp_csrc_view(&c, &v);
        } while (now_ms() < end && v.n_pend);
        CHECK(v.n_pend == 0 && v.n == 1 && strcmp(v.src[0].spec.url, src.url) == 0);
        uint64_t took = now_ms() - from;
        CHECK(took <= 5000); /* 1.8 s and 0.5 s measured; the old worker's join waits for no server that hangs */
        /* nothing is lost: the lane's, and the one the old worker held. Kills ll-swap-drops. */
        CHECK(!c.why && c.active && c.n_lane[GZP_LANE_AGAIN] + (c.again_id != 0) + posted() >= flood);
        CHECK(c.n_lane[GZP_LANE_AGAIN] + (c.again_id != 0) <= flood && c.inflight == (c.again_id != 0));
        /* they are asked of the new server, each once and in the node's order, and no tip asked for any of them again.
         * Kills ll-swap-loses-one, ll-swap-last. */
        from = now_ms();
        for (end = from + 150000; (forced ? posted() < ALL : c.n_backlog || c.inflight) && now_ms() < end;) swap_turn(&c);
        CHECK(forced ? posted() >= ALL : c.n_backlog == 0 && c.inflight == 0 && c.again_id == 0 && posted() == ALL);
        for (unsigned i = 0; i < ALL; i++) {
            int at = posted_at(t[first + i].id, 0);
            CHECK(at == last + 1);
            last = at;
        }
        printf("swap: %s, %u waiting: made after %.2f s, %d of them at the new server %.1f s later\n",
               forced ? "confirmed by the person" : "by the same-tip rule", flood, (double)took / 1000, ALL,
               (double)(now_ms() - from) / 1000);
        fflush(stdout);
        pthread_mutex_lock(&MU);
        S.over = 1;
        pthread_mutex_unlock(&MU);
        gzp_chain_close(&c);
        serve_none(2);
    }
}

static void crowd(int hostile)
{
    static const unsigned ahead[3] = {0, 60, 1000};
    unsigned next = 0;
    for (int a = 0; a < 3 && !failures; a++) { /* a failure is said at once, not after five more */
        static gzp_chain_t c;
        serve_all(HANG, hostile + 1);
        S.post_ms = 300;
        S.spent = 1;
        open_chain(&c, hostile + 1, NULL);
        CHECK(c.n_guards == (size_t)hostile + 1);
        for (int again = 0; again < 2 && !failures; again++) {
            uint64_t from;
            if (again) gzp_chain_restart(&c);
            pthread_mutex_lock(&MU);
            S.answered = 0;
            pthread_mutex_unlock(&MU);
            for (unsigned i = 0; i < ahead[a]; i++) {
                tx_t o = other(next++);
                CHECK(send_tx(&c, &o) == 0);
            }
            CHECK((c.n_backlog > 0) == (ahead[a] > 0));
            from = now_ms();
            CHECK(gzp_chain_watch_channel(&c, S.prev[0].id, 0, 1, 1) == 0);
            CHECK(c.n_lane[GZP_LANE_WATCH] == 0);
            while (!answered_within(5) && now_ms() - from < BOUND_MS) {
                gz_event_t ev;
                while (gzp_chain_take(&c, &ev) == 1)
                    if (is_breach(&ev)) CHECK(send_tx(&c, &S.answer) == 0);
                CHECK(gzp_chain_retry(&c) == 0);
            }
            pthread_mutex_lock(&MU);
            CHECK(S.answered && S.answered_at - from <= CROWD_MS); /* Kills cg-guard-queued. */
            printf("crowd: %d of %d servers hang, %u broadcasts ahead%s: the penalty is out %.1f s after the watch (limit %.0f, bound %.0f)\n",
                   hostile, hostile + 1, ahead[a], again ? ", after a restart" : "",
                   S.answered ? (double)(S.answered_at - from) / 1000 : -1.0, (double)CROWD_MS / 1000, (double)BOUND_MS / 1000);
            fflush(stdout);
            pthread_mutex_unlock(&MU);
        }
        /* The end is not measured here: the sources' monitor (csrc.c) ends the question it is in, about 45 s for each
         * server that hangs. They let go first. */
        pthread_mutex_lock(&MU);
        S.over = 1;
        pthread_mutex_unlock(&MU);
        gzp_chain_close(&c);
        serve_none(hostile + 1);
    }
}

int main(int argc, char **argv)
{
    int found = 0;
    gz_network_allow_regtest(true);
    if (argc == 2 && !strcmp(argv[1], "edges")) edges(), found = 1;
    if (argc == 2 && !strcmp(argv[1], "backlog")) backlog(), found = 1;
    if (argc == 2 && !strcmp(argv[1], "rows")) rows(), found = 1;
    if (argc == 2 && !strcmp(argv[1], "resends")) resends(), found = 1;
    if (argc == 2 && !strcmp(argv[1], "swap")) swap(), found = 1;
    if (argc == 2 && !strncmp(argv[1], "crowd", 5) && argv[1][5] >= '1' && argv[1][5] < '0' + SERVERS && !argv[1][6])
        crowd(argv[1][5] - '0'), found = 1;
    for (int i = 0; argc == 2 && i < CASES; i++)
        if (!strcmp(argv[1], NAMES[i])) scene(i), found = 1;
    if (!found) return 2;
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

/* The tower's member-facing listener. See twserve.h. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <secp256k1.h>

#include "twlink.h"
#include "twserve.h"

void gz_twsrv_default_limits(gz_twsrv_limits *l)
{
    l->per_addr_per_minute = 60;
    l->per_conn_requests = 600;
    l->max_conns = 64;
    l->max_conns_per_addr = 4;
    l->idle_ms = 30000;
    l->handshake_ms = 10000;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* ------------------------------------------------------- the rate limiter */

#define RL_SLOTS 4096

typedef struct rl_slot {
    uint8_t addr[16];
    uint64_t window;    /* start of the current 60 s window */
    unsigned count;
    int used;
} rl_slot;

struct gz_twrl {
    unsigned per_minute;
    rl_slot s[RL_SLOTS];
};

gz_twrl *gz_twrl_new(unsigned per_minute)
{
    gz_twrl *r = calloc(1, sizeof *r);
    if (r) r->per_minute = per_minute;
    return r;
}

void gz_twrl_free(gz_twrl *r)
{
    free(r);
}

int gz_twrl_allow(gz_twrl *r, const uint8_t addr[16], uint64_t now)
{
    size_t i, oldest = 0;
    rl_slot *s = NULL;
    for (i = 0; i < RL_SLOTS; i++) {
        if (r->s[i].used && !memcmp(r->s[i].addr, addr, 16)) {
            s = &r->s[i];
            break;
        }
        if (!r->s[i].used || r->s[i].window < r->s[oldest].window) oldest = i;
    }
    if (!s) {
        /* a new address takes a free slot or the stalest one: a flood of addresses resets only stale counters */
        s = &r->s[oldest];
        memset(s, 0, sizeof *s);
        memcpy(s->addr, addr, 16);
        s->used = 1;
        s->window = now;
    }
    if (now - s->window >= 60000) {
        s->window = now;
        s->count = 0;
    }
    if (s->count >= r->per_minute) return 0;
    s->count++;
    return 1;
}

/* ---------------------------------------------------------------- server */

typedef struct conn_t {
    struct gz_twsrv *srv;
    gz_twl link;
    uint8_t addr[16], prefix[16];
    pthread_t th;
    int fd;            /* the accepted socket, the link's from the thread's start */
    uint8_t key[16];   /* what the caps and the rate limit count: the address, or an IPv6 /64 */
    int live;          /* the thread runs */
    int done;          /* the thread finished: may be joined */
} conn_t;

struct gz_twsrv {
    int lfd;
    uint16_t port;
    uint8_t *secret;   /* mlock'd */
    uint8_t network;
    gz_tw_engine *e;
    pthread_mutex_t *elock;
    gz_twsrv_limits lim;
    void (*log)(const char *line);
    secp256k1_context *secp;
    pthread_t acceptor;
    volatile int stop;
    pthread_mutex_t mu;            /* guards everything below */
    conn_t **c;
    size_t nc;
    gz_twrl *rl;
    unsigned long served, limited, refused;
    void (*on_store)(void *ctx, const uint8_t loc[16]);
    void *on_store_ctx;
};

static void srvlog(struct gz_twsrv *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void srvlog(struct gz_twsrv *s, const char *fmt, ...)
{
    char b[300];
    va_list ap;
    if (!s->log) return;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    s->log(b);
}

static void peer_of(int fd, uint8_t addr[16], uint8_t prefix[16], uint8_t key[16])
{
    struct sockaddr_storage ss;
    socklen_t sl = sizeof ss;
    memset(addr, 0, 16);
    memset(prefix, 0, 16);
    memset(key, 0, 16);
    if (getpeername(fd, (struct sockaddr *)&ss, &sl)) return;
    if (ss.ss_family == AF_INET) {
        const struct sockaddr_in *a = (const struct sockaddr_in *)&ss;
        addr[10] = addr[11] = 0xff;
        memcpy(addr + 12, &a->sin_addr, 4);
        memcpy(prefix, addr, 15);   /* the /24 */
        memcpy(key, addr, 16);
    } else if (ss.ss_family == AF_INET6) {
        const struct sockaddr_in6 *a = (const struct sockaddr_in6 *)&ss;
        memcpy(addr, &a->sin6_addr, 16);
        memcpy(prefix, addr, 6);    /* the /48 */
        /* one IPv6 holder has a whole /64: the caps count it as one address (rev2nd196 F1) */
        if (addr[0] == 0 && addr[1] == 0 && addr[2] == 0 && addr[3] == 0 && addr[4] == 0 && addr[5] == 0 &&
            addr[6] == 0 && addr[7] == 0 && addr[8] == 0 && addr[9] == 0 && addr[10] == 0xff && addr[11] == 0xff)
            memcpy(key, addr, 16);  /* an IPv4-mapped address: as IPv4 */
        else
            memcpy(key, addr, 8);
    }
}

static unsigned conns_from(struct gz_twsrv *s, const uint8_t key[16])
{
    size_t i;
    unsigned n = 0;
    for (i = 0; i < s->nc; i++)
        if (s->c[i]->live && !memcmp(s->c[i]->key, key, 16)) n++;
    return n;
}

static int any_member(const uint8_t key[33], void *ctx);
static void fill(void *ctx, uint8_t *out, size_t len);

static void *serve_conn(void *arg)
{
    conn_t *c = arg;
    struct gz_twsrv *s = c->srv;
    unsigned requests = 0, opens = 0;
    uint8_t *blobs = malloc(2 + GZ_TWW_BLOB_MAX);
    const gz_tw_terms *t = gz_tw_engine_terms(s->e);
    gz_net_random_t rnd = {fill, NULL};
    gz_conn_limits_t lim;
    gz_conn_default_limits(&lim);
    lim.handshake_ms = s->lim.handshake_ms;
    lim.recv_ms = s->lim.idle_ms;
    lim.send_ms = s->lim.idle_ms;
    /* the handshake runs here, in the connection's own thread: a silent socket holds only its own slot */
    if (gz_conn_accept_fd(&c->link.c, c->fd, s->secp, s->secret, rnd, &lim, any_member, NULL) != GZ_CONN_OK) {
        pthread_mutex_lock(&s->mu);
        c->fd = -1;   /* closed already: a stop must not shut down a descriptor reused since */
        pthread_mutex_unlock(&s->mu);
        goto out;
    }
    if (!blobs || gz_twl_hello(&c->link, s->network)) goto out;
    while (!s->stop) {
        gz_tww_msg q, a;
        int allowed, spent;
        if (gz_twl_recv(&c->link, &q)) break;
        requests += 1 + c->link.ignored;   /* pings and other types count against the connection (rev2nd196 F5) */
        c->link.ignored = 0;
        pthread_mutex_lock(&s->mu);
        allowed = gz_twrl_allow(s->rl, c->key, now_ms());
        pthread_mutex_unlock(&s->mu);
        /* past per_conn_requests the connection has had its share: refused, then closed (3.4) */
        spent = requests > s->lim.per_conn_requests;
        if (!allowed || spent || (q.kind == GZ_TWW_K_SESSION_OPEN && ++opens > t->max_sessions_per_connection)) {
            /* refused: nothing is stored, nothing acknowledged earlier is touched (11) */
            gz_tw_reject(q.kind, GZ_TW_R_RATE_LIMITED, &a);
            pthread_mutex_lock(&s->mu);
            s->limited++;
            pthread_mutex_unlock(&s->mu);
        } else {
            pthread_mutex_lock(s->elock);
            gz_tw_serve(s->e, &q, c->addr, c->prefix, &a, blobs, 2 + GZ_TWW_BLOB_MAX);
            if (q.kind == GZ_TWW_K_STORE && a.kind == GZ_TWW_K_STORED && q.blob_kind == GZ_TW_BLOB_STATE &&
                s->on_store)
                s->on_store(s->on_store_ctx, q.locator);   /* still under the engine lock */
            pthread_mutex_unlock(s->elock);
            pthread_mutex_lock(&s->mu);
            s->served++;
            pthread_mutex_unlock(&s->mu);
        }
        if (s->stop) gz_tw_reject(q.kind, GZ_TW_R_SHUTTING_DOWN, &a);
        if (gz_twl_send(&c->link, &a) || spent) break;
    }
out:
    free(blobs);
    pthread_mutex_lock(&s->mu);
    c->live = 0;   /* before the close: a stop never shuts down a descriptor already reused */
    pthread_mutex_unlock(&s->mu);
    gz_twl_close(&c->link);
    pthread_mutex_lock(&s->mu);
    c->done = 1;
    pthread_mutex_unlock(&s->mu);
    return NULL;
}

static int any_member(const uint8_t key[33], void *ctx)
{
    (void)key;
    (void)ctx;
    return 1;   /* anyone may connect: a session key, not the connection key, is the member's identity (3.1) */
}

static void fill(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    while (len) {
        ssize_t r = getrandom(out, len, 0);
        if (r <= 0) abort();
        out += r;
        len -= (size_t)r;
    }
}

/* joins finished connection threads (under s->mu) */
static void reap(struct gz_twsrv *s)
{
    size_t i = 0;
    while (i < s->nc) {
        if (s->c[i]->done) {
            pthread_join(s->c[i]->th, NULL);
            free(s->c[i]);
            s->c[i] = s->c[--s->nc];
        } else {
            i++;
        }
    }
}

static void *acceptor(void *arg)
{
    struct gz_twsrv *s = arg;
    while (!s->stop) {
        struct pollfd pf = {s->lfd, POLLIN, 0};
        conn_t *c;
        int fd, ok;
        if (poll(&pf, 1, 500) <= 0) {   /* wake to see a stop */
            pthread_mutex_lock(&s->mu);
            reap(s);
            pthread_mutex_unlock(&s->mu);
            continue;
        }
        fd = accept4(s->lfd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (fd < 0) continue;
        c = calloc(1, sizeof *c);
        if (!c || gz_twl_init(&c->link)) {
            free(c);
            close(fd);
            continue;
        }
        c->srv = s;
        c->fd = fd;
        peer_of(fd, c->addr, c->prefix, c->key);
        /* the caps apply to the raw socket, before any handshake (rev2nd196 F1) */
        pthread_mutex_lock(&s->mu);
        reap(s);
        ok = s->nc < s->lim.max_conns && conns_from(s, c->key) < s->lim.max_conns_per_addr;
        if (ok) {
            conn_t **n = realloc(s->c, (s->nc + 1) * sizeof *n);
            ok = n != NULL;
            if (ok) {
                s->c = n;
                c->live = 1;
                if (pthread_create(&c->th, NULL, serve_conn, c)) {
                    c->live = 0;
                    ok = 0;
                } else {
                    s->c[s->nc++] = c;
                }
            }
        }
        if (!ok) s->refused++;
        pthread_mutex_unlock(&s->mu);
        if (!ok) {
            close(fd);
            gz_twl_close(&c->link);
            free(c);
        }
    }
    return NULL;
}

gz_twsrv *gz_twsrv_start(const char *host, uint16_t port, const uint8_t secret[32], uint8_t network,
                         gz_tw_engine *e, pthread_mutex_t *engine_lock, const gz_twsrv_limits *lim,
                         void (*log)(const char *line))
{
    struct gz_twsrv *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->lfd = -1;
    s->secret = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (s->secret == MAP_FAILED) {
        free(s);
        return NULL;
    }
    mlock(s->secret, 4096);
    madvise(s->secret, 4096, MADV_DONTDUMP);
    memcpy(s->secret, secret, 32);
    s->network = network;
    s->e = e;
    s->elock = engine_lock;
    s->lim = *lim;
    s->log = log;
    s->secp = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    s->rl = gz_twrl_new(lim->per_addr_per_minute);
    pthread_mutex_init(&s->mu, NULL);
    if (!s->secp || !s->rl || gz_conn_listen(host, port, &s->lfd, &s->port) != GZ_CONN_OK ||
        pthread_create(&s->acceptor, NULL, acceptor, s)) {
        if (s->lfd >= 0) close(s->lfd);
        if (s->secp) secp256k1_context_destroy(s->secp);
        gz_twrl_free(s->rl);
        explicit_bzero(s->secret, 32);
        munmap(s->secret, 4096);
        pthread_mutex_destroy(&s->mu);
        free(s);
        return NULL;
    }
    srvlog(s, "listening on %s port %u", host, (unsigned)s->port);
    return s;
}

void gz_twsrv_on_store(gz_twsrv *s, void (*fn)(void *ctx, const uint8_t loc[16]), void *ctx)
{
    pthread_mutex_lock(s->elock);
    s->on_store = fn;
    s->on_store_ctx = ctx;
    pthread_mutex_unlock(s->elock);
}

uint16_t gz_twsrv_port(const gz_twsrv *s)
{
    return s->port;
}

void gz_twsrv_counts(gz_twsrv *s, unsigned long *served, unsigned long *limited, unsigned long *refused)
{
    pthread_mutex_lock(&s->mu);
    if (served) *served = s->served;
    if (limited) *limited = s->limited;
    if (refused) *refused = s->refused;
    pthread_mutex_unlock(&s->mu);
}

void gz_twsrv_stop(gz_twsrv *s)
{
    size_t i;
    if (!s) return;
    s->stop = 1;
    pthread_join(s->acceptor, NULL);
    pthread_mutex_lock(&s->mu);
    for (i = 0; i < s->nc; i++)
        if (s->c[i]->live && s->c[i]->fd >= 0) shutdown(s->c[i]->fd, SHUT_RDWR);   /* wakes the reader */
    pthread_mutex_unlock(&s->mu);
    for (;;) {
        int left;
        pthread_mutex_lock(&s->mu);
        reap(s);
        left = s->nc > 0;
        pthread_mutex_unlock(&s->mu);
        if (!left) break;
        usleep(10000);
    }
    free(s->c);
    close(s->lfd);
    secp256k1_context_destroy(s->secp);
    gz_twrl_free(s->rl);
    explicit_bzero(s->secret, 32);
    munlock(s->secret, 4096);
    munmap(s->secret, 4096);
    pthread_mutex_destroy(&s->mu);
    free(s);
}

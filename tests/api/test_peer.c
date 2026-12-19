/* SPDX-License-Identifier: MIT */
/* The same-user check (spec/local-api.md 3.4, test 23.2 items 31 and 45,
 * 23.6 T12) with a real second account: run as root, a child process drops
 * to the "nobody" account and connects. Its connection must get 403
 * other_user before it sends a byte, through netlink and through
 * /proc/net/tcp alike; the parent's own connection is served. Without root
 * those cases say so and pass (the override tests in test_server.c run
 * everywhere); the orphan cases from this account (own_orphan) run
 * everywhere too. */
#define _GNU_SOURCE
#include <dirent.h>
#include <grp.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>

#include "check.h"
#include "fake_backend.h"

static gz_api_server *g_srv;

static void *run(void *a)
{
    (void)a;
    gz_api_server_run(g_srv);
    return NULL;
}

/* 1 if the answer at accept is 403 other_user, 0 if served, -1 on error */
static int probe(int port, int send_first)
{
    struct sockaddr_in a;
    char buf[2048], req[400];
    ssize_t n, got = 0;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    if (send_first == 2) {
        /* review F1: a guess sent, then closed before the server accepts: the
         * orphan becomes a TIME-WAIT socket that Linux reports as uid 0 */
        static const char body[] = "{\"passphrase\":\"a guess from another account\"}";
        snprintf(req, sizeof req, "POST /api/v1/session HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nOrigin: http://127.0.0.1:%d\r\n"
                                  "Content-Type: application/json\r\nContent-Length: %zu\r\n\r\n%s",
                 port, port, sizeof body - 1, body);
        if (send(fd, req, strlen(req), MSG_NOSIGNAL) < 0) { }
        close(fd);
        return 0;
    }
    if (send_first) {
        snprintf(req, sizeof req, "GET /api/v1/version HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\n\r\n", port);
        if (send(fd, req, strlen(req), MSG_NOSIGNAL) < 0) { }
    }
    for (;;) {
        struct pollfd p = {fd, POLLIN, 0};
        if (poll(&p, 1, 3000) <= 0) break;
        n = recv(fd, buf + got, sizeof buf - 1 - (size_t)got, 0);
        if (n <= 0) break;
        got += n;
    }
    close(fd);
    buf[got] = 0;
    if (strstr(buf, "HTTP/1.1 403") && strstr(buf, "\"code\":\"other_user\"")) return 1;
    if (strstr(buf, "HTTP/1.1 200")) return 0;
    return -1;
}

/* The second account is a child forked before the server starts (so a
 * memory checker sees nothing of the server in it), dropped to "nobody",
 * which probes when told: {port, send_first} in, the result out. */
typedef struct { int port, send_first; } ask;
static int to_child[2], from_child[2];
static pid_t child;

static int nobody_start(void)
{
    if (pipe(to_child) != 0 || pipe(from_child) != 0) return -1;
    child = fork();
    if (child == 0) {
        ask q;
        close(to_child[1]);
        close(from_child[0]);
        if (setgroups(0, NULL) != 0 || setgid(65534) != 0 || setuid(65534) != 0) _exit(10);
        while (read(to_child[0], &q, sizeof q) == (ssize_t)sizeof q) {
            int r = probe(q.port, q.send_first);
            if (write(from_child[1], &r, sizeof r) != (ssize_t)sizeof r) _exit(11);
        }
        _exit(0);
    }
    close(to_child[0]);
    close(from_child[1]);
    return child > 0 ? 0 : -1;
}

/* 0 when the child's connection got 403 other_user at accept */
static int as_nobody(int port, int send_first)
{
    ask q = {port, send_first};
    int r = -1;
    if (write(to_child[1], &q, sizeof q) != (ssize_t)sizeof q) return -1;
    if (read(from_child[0], &r, sizeof r) != (ssize_t)sizeof r) return -1;
    return r == 1 ? 0 : 1;
}

static void nobody_stop(void)
{
    int st;
    close(to_child[1]);
    close(from_child[0]);
    waitpid(child, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

static void one_mode(int mode)
{
    gz_api_config cfg;
    gz_fake fake;
    pthread_t th;
    char dir[] = "/tmp/gzpeer-XXXXXX", rt[] = "/tmp/gzpeerrt-XXXXXX";
    const char *err = NULL;
    int port;
    if (!mkdtemp(dir) || !mkdtemp(rt)) { CHECK(0); return; }
    if (nobody_start() != 0) { CHECK(0); return; }
    gz_fake_init(&fake, GZ_FAKE_LOCKED);
    memset(&cfg, 0, sizeof cfg);
    cfg.data_dir = dir;
    cfg.runtime_dir = rt;
    cfg.no_ipv6 = 1;
    cfg.no_socket = 1;
    cfg.peer_mode = mode;
    cfg.backend = &gz_fake_backend;
    cfg.backend_ctx = &fake;
    g_srv = gz_api_server_new(&cfg, &err);
    CHECK(g_srv != NULL);
    if (!g_srv) { printf("  %s\n", err); return; }
    port = gz_api_server_port(g_srv);
    pthread_create(&th, NULL, run, NULL);
    CHECK(probe(port, 1) == 0);                          /* this account: served */
    CHECK(as_nobody(port, 0) == 0);                      /* another: 403 at accept, nothing sent */
    CHECK(as_nobody(port, 1) == 0);                      /* also when it sends first */
    nobody_stop();
    gz_api_server_stop(g_srv);
    pthread_join(th, NULL);
    gz_api_server_free(g_srv);
    gz_fake_free(&fake);
    rmdir(rt);
    {
        char p[200];
        snprintf(p, sizeof p, "%s/attempts.gza", dir);
        unlink(p);
        rmdir(dir);
    }
}

int gz_attempts_encode(const char *network, uint64_t counter, uint32_t wrong, uint64_t last, uint64_t until,
                       uint8_t out[85]);

/* Review F1: another account sends a guess and closes before the server
 * accepts (the loop is not running yet, as when it is busy). The orphaned
 * connection is not found, so it is refused: no derivation runs. A clean
 * attempts file makes a served guess derive at once, so the check is real. */
static void one_orphan(int mode)
{
    gz_api_config cfg;
    gz_fake fake;
    pthread_t th;
    char dir[] = "/tmp/gzorph-XXXXXX", rt[] = "/tmp/gzorphrt-XXXXXX", p[200];
    const char *err = NULL;
    uint8_t b[85];
    FILE *f;
    int port;
    if (!mkdtemp(dir) || !mkdtemp(rt)) { CHECK(0); return; }
    snprintf(p, sizeof p, "%s/attempts.gza", dir);
    CHECK(gz_attempts_encode("signet", 1, 0, 0, 0, b) == 0);
    f = fopen(p, "wb");
    if (f) { fwrite(b, 1, sizeof b, f); fclose(f); }
    if (nobody_start() != 0) { CHECK(0); return; }
    gz_fake_init(&fake, GZ_FAKE_LOCKED);
    memset(&cfg, 0, sizeof cfg);
    cfg.data_dir = dir;
    cfg.runtime_dir = rt;
    cfg.no_ipv6 = 1;
    cfg.no_socket = 1;
    cfg.peer_mode = mode;
    cfg.backend = &gz_fake_backend;
    cfg.backend_ctx = &fake;
    g_srv = gz_api_server_new(&cfg, &err);
    CHECK(g_srv != NULL);
    if (!g_srv) { printf("  %s\n", err); return; }
    port = gz_api_server_port(g_srv);
    CHECK(as_nobody(port, 2) == 1);                      /* sent and closed; nothing to read */
    {
        struct timespec ts = {0, 300 * 1000000L};
        nanosleep(&ts, NULL);                            /* the close lands before any accept */
    }
    pthread_create(&th, NULL, run, NULL);
    {
        struct timespec ts = {1, 0};
        nanosleep(&ts, NULL);
    }
    CHECK(fake.derivations == 0);                        /* the guess never reached the passphrase check */
    CHECK(probe(port, 1) == 0);                          /* this account is still served */
    nobody_stop();
    gz_api_server_stop(g_srv);
    pthread_join(th, NULL);
    gz_api_server_free(g_srv);
    gz_fake_free(&fake);
    unlink(p);
    rmdir(dir);
    rmdir(rt);
}

/* The orphan case again, without a second account, so it runs everywhere
 * (the mutation runners are not root). This account's connection sends a
 * guess and closes before the server accepts. Linux keeps the orphan as a
 * TIME-WAIT socket that it reports as uid 0 with no inode; the server's own
 * accepted socket is the reverse row, owned by this account. The peer is not
 * found, so it is refused whatever uid is expected:
 *   - this account expected, /proc only: the server's row must not be taken
 *     for the peer's (the needle's two ends must not be swapped);
 *   - uid 0 expected (the TIME-WAIT row's), netlink and /proc alike: a
 *     TIME-WAIT socket has no owner, and its uid 0 is not an answer.
 * own_served is the control: the same guess from this account on an open
 * connection derives, so derivations == 0 means the guess was refused. */
typedef struct {
    gz_api_server *srv;
    gz_fake fake;
    char dir[32], rt[32], att[200];
    int port;
} own_srv;

static int own_start(own_srv *o, int mode, int override_uid, int64_t expect_uid)
{
    gz_api_config cfg;
    const char *err = NULL;
    uint8_t b[85];
    FILE *f;
    snprintf(o->dir, sizeof o->dir, "/tmp/gzown-XXXXXX");
    snprintf(o->rt, sizeof o->rt, "/tmp/gzownrt-XXXXXX");
    if (!mkdtemp(o->dir) || !mkdtemp(o->rt)) return -1;
    snprintf(o->att, sizeof o->att, "%s/attempts.gza", o->dir);
    if (gz_attempts_encode("signet", 1, 0, 0, 0, b) != 0 || !(f = fopen(o->att, "wb"))) return -1;
    fwrite(b, 1, sizeof b, f);
    fclose(f);
    gz_fake_init(&o->fake, GZ_FAKE_LOCKED);
    memset(&cfg, 0, sizeof cfg);
    cfg.data_dir = o->dir;
    cfg.runtime_dir = o->rt;
    cfg.no_ipv6 = 1;
    cfg.no_socket = 1;
    cfg.peer_mode = mode;
    cfg.override_uid = override_uid;
    cfg.expect_uid = expect_uid;
    cfg.backend = &gz_fake_backend;
    cfg.backend_ctx = &o->fake;
    o->srv = g_srv = gz_api_server_new(&cfg, &err);
    if (!o->srv) { printf("  %s\n", err); return -1; }
    o->port = gz_api_server_port(o->srv);
    return 0;
}

static void own_stop(own_srv *o, pthread_t th)
{
    gz_api_server_stop(o->srv);
    pthread_join(th, NULL);
    gz_api_server_free(o->srv);
    gz_fake_free(&o->fake);
    unlink(o->att);
    rmdir(o->dir);
    rmdir(o->rt);
}

static int64_t derivations_after(gz_fake *fake, int ms)
{
    struct timespec ts = {0, 50 * 1000000L};
    int i;
    for (i = 0; i < ms / 50 && fake->derivations == 0; i++) nanosleep(&ts, NULL);
    return fake->derivations;
}

/* The control: a served guess derives at once. */
static void own_served(int mode)
{
    own_srv o;
    pthread_t th;
    struct sockaddr_in a;
    char req[400];
    static const char body[] = "{\"passphrase\":\"a guess from another account\"}"; /* probe's guess */
    int fd;
    if (own_start(&o, mode, 0, 0) != 0) { CHECK(0); return; }
    pthread_create(&th, NULL, run, NULL);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)o.port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(fd, (struct sockaddr *)&a, sizeof a) == 0);
    snprintf(req, sizeof req, "POST /api/v1/session HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nOrigin: http://127.0.0.1:%d\r\n"
                              "Content-Type: application/json\r\nContent-Length: %zu\r\n\r\n%s",
             o.port, o.port, sizeof body - 1, body);
    CHECK(send(fd, req, strlen(req), MSG_NOSIGNAL) == (ssize_t)strlen(req));
    CHECK(derivations_after(&o.fake, 5000) == 1);       /* served: the guess was checked */
    close(fd);
    own_stop(&o, th);
}

static void own_orphan(int mode, int override_uid, int64_t expect_uid)
{
    own_srv o;
    pthread_t th;
    struct timespec ts = {0, 300 * 1000000L};
    if (own_start(&o, mode, override_uid, expect_uid) != 0) { CHECK(0); return; }
    CHECK(probe(o.port, 2) == 0);                        /* sent and closed, before any accept */
    nanosleep(&ts, NULL);
    pthread_create(&th, NULL, run, NULL);
    CHECK(derivations_after(&o.fake, 1000) == 0);       /* the guess never reached the passphrase check */
    /* the server still answers: this account served if expected, else 403 other_user */
    CHECK(probe(o.port, 1) == ((int64_t)geteuid() == (override_uid ? expect_uid : (int64_t)geteuid()) ? 0 : 1));
    own_stop(&o, th);
}

int main(void)
{
    own_served(GZ_API_PEER_NETLINK_ONLY);
    own_served(GZ_API_PEER_PROC_ONLY);
    own_orphan(GZ_API_PEER_PROC_ONLY, 0, 0);             /* this account expected: the swapped needle */
    own_orphan(GZ_API_PEER_NETLINK_ONLY, 1, 0);          /* uid 0 expected: TIME-WAIT through netlink */
    own_orphan(GZ_API_PEER_PROC_ONLY, 1, 0);             /* uid 0 expected: TIME-WAIT through /proc */
    if (geteuid() != 0) {
        printf("SKIP: needs root to make a second account's connection (23.2 item 45); "
               "test_server.c covers the refusal with an expected-uid override\n");
        CHECK(1);
        return check_done();
    }
    one_mode(GZ_API_PEER_NETLINK_ONLY);
    one_mode(GZ_API_PEER_PROC_ONLY);
    one_mode(GZ_API_PEER_AUTO);
    one_orphan(GZ_API_PEER_NETLINK_ONLY);
    one_orphan(GZ_API_PEER_PROC_ONLY);
    return check_done();
}

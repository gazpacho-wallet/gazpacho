/* SPDX-License-Identifier: MIT */
/* The chain adapter's worker over two servers (program/pchain.c; chain_multi.h, "Fairness"): it keeps a back-off for
 * each of them, the loop's own lookups do not; and a channel's output is asked before a watch set earlier, also while
 * the worker waits after a pass that failed (GZ_CHAINW_FIRST). Two servers in this process that give their block 0 and
 * then only 503. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "gazpacho/chain_multi.h"
#include "pchain.h"

static int failures, checks;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(c)) {                                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);       \
            failures++;                                                                  \
        }                                                                                \
    } while (0)

static pthread_mutex_t MU = PTHREAD_MUTEX_INITIALIZER;
static char ASKED[64][2]; /* the outputs asked about, in order: the first hexadecimal digit of each */
static unsigned N_ASKED;

static void *serve(void *arg)
{
    static const char genesis[] = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6";
    int ls = *(int *)arg;
    for (;;) {
        char q[2048], a[512];
        size_t n = 0;
        ssize_t k;
        int s = accept(ls, NULL, NULL);
        if (s < 0) return NULL;
        while (n < sizeof q - 1 && (k = read(s, q + n, sizeof q - 1 - n)) > 0) {
            n += (size_t)k;
            q[n] = 0;
            if (strstr(q, "\r\n\r\n")) break;
        }
        q[n] = 0;
        int zero = strncmp(q, "GET /block-height/0 ", 20) == 0;
        pthread_mutex_lock(&MU);
        if (strncmp(q, "GET /tx/", 8) == 0 && strstr(q, "/outspend/") && N_ASKED < 64) ASKED[N_ASKED++][0] = q[8];
        pthread_mutex_unlock(&MU);
        int len = snprintf(a, sizeof a, "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s",
                           zero ? "200 OK" : "503 Service Unavailable", zero ? strlen(genesis) : (size_t)0, zero ? genesis : "");
        if (write(s, a, (size_t)len) != len) fprintf(stderr, "short answer\n");
        close(s);
    }
}

static int listen_on(int *fd, const char *host, char url[64])
{
    struct sockaddr_in sa;
    socklen_t n = sizeof sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if ((*fd = socket(AF_INET, SOCK_STREAM, 0)) < 0 || bind(*fd, (struct sockaddr *)&sa, n) != 0 ||
        listen(*fd, 16) != 0 || getsockname(*fd, (struct sockaddr *)&sa, &n) != 0)
        return -1;
    snprintf(url, 64, "http://%s:%u", host, (unsigned)ntohs(sa.sin_port));
    return 0;
}

/* Waits until *v is at least `want`: 1, or 0 after 30 s. */
static int reaches(const unsigned *v, unsigned want)
{
    for (int i = 0; i < 30000; i++) {
        struct timespec ms = {0, 1000000};
        pthread_mutex_lock(&MU);
        int ok = *v >= want;
        pthread_mutex_unlock(&MU);
        if (ok) return 1;
        nanosleep(&ms, NULL);
    }
    return 0;
}

int main(void)
{
    static gzp_chain_t c;
    static const char *const ops[2] = {"a", "b"};
    char url[2][64];
    const char *urls[2] = {url[0], url[1]};
    int fd[2];
    pthread_t t[2];
    uint8_t plain[32], channel[32];
    struct pollfd said;
    memset(plain, 0xaa, sizeof plain);
    memset(channel, 0xcc, sizeof channel);
    for (int i = 0; i < 2; i++)
        if (listen_on(&fd[i], i ? "localhost" : "127.0.0.1", url[i]) != 0 || pthread_create(&t[i], NULL, serve, &fd[i]) != 0) {
            fprintf(stderr, "no local server\n");
            return 1;
        }
    if (gzp_chain_open(&c, urls, ops, 2, GZ_NET_SIGNET, 60000, NULL) != 0) {
        fprintf(stderr, "the chain did not open\n");
        return 1;
    }
    said.fd = gzp_chain_fd(&c);
    said.events = POLLIN;
    CHECK(gz_multi_is_fair(c.worker.view));
    CHECK(!gz_multi_is_fair(c.lookup.view));
    /* the worker's first pass ends with no tip: it says so, and waits 5 s before the next one */
    CHECK(poll(&said, 1, 30000) == 1);
    CHECK(gzp_chain_watch_outpoint(&c, plain, 0, 1, 1) == 0);
    CHECK(gzp_chain_watch_channel(&c, channel, 0, 1, 2) == 0);
    CHECK(reaches(&N_ASKED, 1));
    pthread_mutex_lock(&MU);
    CHECK(ASKED[0][0] == 'c');
    pthread_mutex_unlock(&MU);
    gzp_chain_close(&c);
    for (int i = 0; i < 2; i++) { /* accept ends, and with it the thread */
        shutdown(fd[i], SHUT_RDWR);
        pthread_join(t[i], NULL);
        close(fd[i]);
    }
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

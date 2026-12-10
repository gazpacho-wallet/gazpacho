/* The member's side of the connection layer under faults the real system
 * does not produce on demand. Linked with
 * -Wl,--wrap=gz_noise_remote_static,--wrap=recv,--wrap=send.
 *
 * The pin guard (gz_conn_connect): after act two, the member compares the
 * host's key the state machine holds with the pinned key, and refuses with
 * GZ_CONN_ERR_PIN, sending nothing more. While the member is the initiator
 * the state machine's key IS the pin, so through the real state machine the
 * guard cannot fire (act two's MAC already binds the pin; the impostor case
 * below shows that refusal). The wrapper of gz_noise_remote_static plays the
 * later state machine the guard is kept against: it reports a host key other
 * than the pin, or fails. Each time the member must refuse with exactly
 * GZ_CONN_ERR_PIN, wiped and closed, and the host must never see act three
 * (its accept ends CLOSED, its member check never called).
 *
 * Interrupted reads and writes: Linux does not interrupt a non-blocking
 * recv or send, so the wrappers fail chosen calls with EINTR. Each must be
 * retried: the handshake completes and the message arrives intact.
 *
 * The parent is the member; a forked child is the host and reports what it
 * saw through its exit status. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../check.h"
#include "hex.h"
#include "conn.h"

/* --- the wrappers --------------------------------------------------------- */
gz_noise_err_t __real_gz_noise_remote_static(const gz_noise_t *st, uint8_t out[33]);
ssize_t __real_recv(int fd, void *buf, size_t n, int flags);
ssize_t __real_send(int fd, const void *buf, size_t n, int flags);

enum { RS_REAL, RS_OTHER_KEY, RS_LAST_BYTE, RS_FAIL };
static int rs_mode = RS_REAL, rs_calls, rs_real_was_pin;
static int recv_eintr, send_eintr; /* how many coming calls fail with EINTR */
static int recv_eintr_done, send_eintr_done;
static uint8_t HOST_PUB[33], MEMBER_PUB[33], OTHER_PUB[33];

gz_noise_err_t __wrap_gz_noise_remote_static(const gz_noise_t *st, uint8_t out[33])
{
    gz_noise_err_t e = __real_gz_noise_remote_static(st, out);
    rs_calls++;
    rs_real_was_pin = e == GZ_NOISE_OK && memcmp(out, HOST_PUB, 33) == 0;
    switch (rs_mode) {
    case RS_OTHER_KEY: memcpy(out, OTHER_PUB, 33); break;      /* a whole other host key */
    case RS_LAST_BYTE: out[32] ^= 1; break;                    /* the pin but its last byte */
    case RS_FAIL: memcpy(out, HOST_PUB, 33); return GZ_NOISE_ERR_STATE; /* only the error refuses */
    default: break;
    }
    return e;
}

ssize_t __wrap_recv(int fd, void *buf, size_t n, int flags)
{
    if (recv_eintr > 0) {
        recv_eintr--;
        recv_eintr_done++;
        errno = EINTR;
        return -1;
    }
    return __real_recv(fd, buf, n, flags);
}

ssize_t __wrap_send(int fd, const void *buf, size_t n, int flags)
{
    if (send_eintr > 0) {
        send_eintr--;
        send_eintr_done++;
        errno = EINTR;
        return -1;
    }
    return __real_send(fd, buf, n, flags);
}

/* --- set-up --------------------------------------------------------------- */
static secp256k1_context *secp;
static uint8_t HOST_KEY[32], MEMBER_KEY[32];
static gz_conn_t host, member;
static uint8_t msg[GZ_NOISE_MAX_MSG];
static int lfd;
static uint16_t port;

static void counter_fill(void *ctx, uint8_t *out, size_t len)
{
    static uint8_t n = 1;
    (void)ctx;
    memset(out, 0x40, len);
    out[len - 1] = n++;
}
static const gz_net_random_t RNG = {counter_fill, NULL};

static int member_calls;
static int count_member(const uint8_t key[33], void *ctx)
{
    (void)ctx;
    member_calls++;
    return memcmp(key, MEMBER_PUB, 33) == 0;
}

static gz_conn_limits_t limits(void)
{
    gz_conn_limits_t l;
    gz_conn_default_limits(&l);
    l.accept_ms = 5000;
    l.handshake_ms = 5000;
    l.recv_ms = 5000;
    l.send_ms = 5000;
    return l;
}

/* The honest host, in a child. Exit 0: the handshake completed, the member
 * check saw the member's key, "\x80\x01hello" arrived and "\x80\x01HELLO"
 * went back. Exit 1: the accept ended CLOSED with no state machine
 * refusal, before the member check (the member left after act two). Any
 * other status is a failure, numbered by where. */
typedef enum { HOST_TALKS, HOST_SEES_CLOSE } host_expect;

static pid_t spawn_host(host_expect want)
{
    pid_t p = fork();
    if (p == 0) {
        gz_conn_limits_t l = limits();
        gz_conn_err_t e;
        size_t len;
        signal(SIGPIPE, SIG_IGN);
        e = gz_conn_accept(&host, lfd, secp, HOST_KEY, RNG, &l, count_member, NULL);
        if (want == HOST_SEES_CLOSE)
            _exit(e == GZ_CONN_ERR_CLOSED && host.noise_err == GZ_NOISE_OK && member_calls == 0 ? 1 : 20 + (int)e);
        if (e != GZ_CONN_OK || member_calls != 1) _exit(30 + (int)e);
        if (gz_conn_recv(&host, msg, sizeof msg, &len) || len != 7 || memcmp(msg, "\x80\x01hello", 7)) _exit(40);
        if (gz_conn_send(&host, (const uint8_t *)"\x80\x01HELLO", 7)) _exit(41);
        if (gz_conn_recv(&host, msg, sizeof msg, &len) != GZ_CONN_ERR_CLOSED) _exit(42);
        _exit(0);
    }
    return p;
}

static int child_status(pid_t p)
{
    int st = 0;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 99;
}

/* The member's half of HOST_TALKS: one message each way, every byte checked. */
static int talk(void)
{
    size_t len;
    if (gz_conn_send(&member, (const uint8_t *)"\x80\x01hello", 7)) return 0;
    if (gz_conn_recv(&member, msg, sizeof msg, &len) || len != 7 || memcmp(msg, "\x80\x01HELLO", 7)) return 0;
    gz_conn_close(&member);
    return 1;
}

/* --- the pin guard -------------------------------------------------------- */
/* With the real key passed through, the guard lets the pinned host in: the
 * wrapper is transparent, and the state machine's key was the pin. */
static void test_pin_matches(void)
{
    gz_conn_limits_t l = limits();
    pid_t p = spawn_host(HOST_TALKS);
    rs_mode = RS_REAL;
    rs_calls = 0;
    CHECK(gz_conn_connect(&member, "127.0.0.1", port, secp, MEMBER_KEY, HOST_PUB, RNG, &l) == GZ_CONN_OK);
    CHECK(rs_calls == 1 && rs_real_was_pin);
    CHECK(talk());
    CHECK(child_status(p) == 0);
}

/* The state machine reports a host key other than the pin: refused with
 * GZ_CONN_ERR_PIN, the connection closed and wiped, act three never sent. */
static void refused_on_pin(int mode)
{
    gz_conn_limits_t l = limits();
    size_t len;
    pid_t p = spawn_host(HOST_SEES_CLOSE);
    rs_mode = mode;
    rs_calls = 0;
    CHECK(gz_conn_connect(&member, "127.0.0.1", port, secp, MEMBER_KEY, HOST_PUB, RNG, &l) == GZ_CONN_ERR_PIN);
    rs_mode = RS_REAL;
    CHECK(rs_calls == 1 && rs_real_was_pin);      /* the real key was the pin; only the report differed */
    CHECK(member.fd == -1 && all_zero(&member.noise, sizeof member.noise));
    CHECK(member.noise_err == GZ_NOISE_OK);       /* not a state machine refusal */
    CHECK(gz_conn_send(&member, (const uint8_t *)"\x80\x01hello", 7) == GZ_CONN_ERR_CLOSED);
    CHECK(gz_conn_recv(&member, msg, sizeof msg, &len) == GZ_CONN_ERR_CLOSED);
    CHECK(child_status(p) == 1);                  /* the host never got act three */
    /* The same gz_conn_t connects to the real host afterwards. */
    p = spawn_host(HOST_TALKS);
    CHECK(gz_conn_connect(&member, "127.0.0.1", port, secp, MEMBER_KEY, HOST_PUB, RNG, &l) == GZ_CONN_OK);
    CHECK(talk());
    CHECK(child_status(p) == 0);
}

static void test_pin_mismatch(void)
{
    refused_on_pin(RS_OTHER_KEY);
    refused_on_pin(RS_LAST_BYTE);
    refused_on_pin(RS_FAIL);
}

/* An impostor host (another key, so it cannot read act one) answers with an
 * act two of its own: a valid version and ephemeral key, a MAC it had to
 * guess. The member refuses at act two with the state machine's MAC error
 * and sends nothing more. */
static void test_impostor_host(void)
{
    gz_conn_limits_t l = limits();
    pid_t p = fork();
    if (p == 0) {
        uint8_t a[GZ_NOISE_ACT3_LEN];
        struct pollfd pl = {0, POLLIN, 0};
        ssize_t got = 0, r;
        int fd;
        pl.fd = lfd;                               /* the listener is non-blocking */
        if (poll(&pl, 1, 5000) != 1 || (fd = accept(lfd, NULL, NULL)) < 0) _exit(50);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
        while (got < GZ_NOISE_ACT1_LEN) {
            r = read(fd, a + got, GZ_NOISE_ACT1_LEN - (size_t)got);
            if (r <= 0) _exit(51);
            got += r;
        }
        memset(a, 0, GZ_NOISE_ACT2_LEN);
        memcpy(a + 1, OTHER_PUB, 33);              /* version 0, a valid point, a guessed MAC */
        if (write(fd, a, GZ_NOISE_ACT2_LEN) != GZ_NOISE_ACT2_LEN) _exit(52);
        r = read(fd, a, sizeof a);                 /* the member closes without act three */
        _exit(r == 0 ? 0 : 53);
    }
    rs_mode = RS_REAL;
    rs_calls = 0;
    CHECK(gz_conn_connect(&member, "127.0.0.1", port, secp, MEMBER_KEY, HOST_PUB, RNG, &l) == GZ_CONN_ERR_HANDSHAKE);
    CHECK(member.noise_err == GZ_NOISE_ERR_MAC && rs_calls == 0);
    CHECK(member.fd == -1 && all_zero(&member.noise, sizeof member.noise));
    CHECK(child_status(p) == 0);
}

/* --- interrupted reads and writes ----------------------------------------- */
static void test_interrupted_calls(void)
{
    gz_conn_limits_t l = limits();
    pid_t p = spawn_host(HOST_TALKS);
    rs_mode = RS_REAL;
    /* act one's send and act two's recv, each interrupted twice */
    send_eintr = 2;
    recv_eintr = 2;
    send_eintr_done = recv_eintr_done = 0;
    CHECK(gz_conn_connect(&member, "127.0.0.1", port, secp, MEMBER_KEY, HOST_PUB, RNG, &l) == GZ_CONN_OK);
    CHECK(send_eintr_done == 2 && recv_eintr_done == 2 && send_eintr == 0 && recv_eintr == 0);
    /* the message's send and the answer's recv */
    send_eintr = 1;
    recv_eintr = 3;
    CHECK(talk());
    CHECK(send_eintr_done == 3 && recv_eintr_done == 5);
    CHECK(child_status(p) == 0);
}

int main(void)
{
    secp = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    /* BOLT 8's two static keys (0x11... the initiator's, 0x21... the
     * responder's), and the key of 0x33... as the other host */
    memset(HOST_KEY, 0x21, 32);
    memset(MEMBER_KEY, 0x11, 32);
    CHECK(unhex("028d7500dd4c12685d1f568b4c2b5048e8534b873319f3a8daa612b469132ec7f7", HOST_PUB, 33) == 33);
    CHECK(unhex("034f355bdcb7cc0af728ef3cceb9615d90684bb5b2ca5f859ab0f0b704075871aa", MEMBER_PUB, 33) == 33);
    CHECK(unhex("023c72addb4fdf09af94f0c94d7fe92a386a7e70cf8a1d85916386bb2535c7b1b1", OTHER_PUB, 33) == 33);
    CHECK(gz_conn_listen("127.0.0.1", 0, &lfd, &port) == GZ_CONN_OK && port != 0);
    test_pin_matches();
    test_pin_mismatch();
    test_impostor_host();
    test_interrupted_calls();
    close(lfd);
    secp256k1_context_destroy(secp);
    return check_done();
}

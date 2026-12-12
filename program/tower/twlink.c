/* The tower's wire over BOLT 8. See twlink.h. */
#define _GNU_SOURCE
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <sys/random.h>

#include "lnmsg.h"
#include "twlink.h"
#include "gazpacho/signer_tower.h"

const uint8_t *gz_twl_chain(uint8_t network)
{
    switch (network) {
    case 1: return GZ_LN_CHAIN_SIGNET;
    case 2: return GZ_LN_CHAIN_TESTNET4;
    case 3: return GZ_LN_CHAIN_REGTEST;
    default: return NULL;   /* never the main chain */
    }
}

int gz_twl_init(gz_twl *l)
{
    memset(l, 0, sizeof *l);
    gz_tww_reasm_init(&l->r);
    l->in = malloc(GZ_TWW_LN_MAX);
    l->out = malloc(GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 64);
    if (!l->in || !l->out) {
        gz_twl_close(l);
        return -1;
    }
    return 0;
}

void gz_twl_close(gz_twl *l)
{
    gz_conn_close(&l->c);
    gz_tww_reasm_free(&l->r);
    free(l->in);
    free(l->out);
    l->in = l->out = NULL;
}

int gz_twl_hello(gz_twl *l, uint8_t network)
{
    const uint8_t *chain = gz_twl_chain(network);
    uint8_t m[64];
    size_t n, got;
    if (!chain || gz_ln_init_write(chain, m, sizeof m, &n) || gz_conn_send(&l->c, m, n) != GZ_CONN_OK) return -1;
    if (gz_conn_recv(&l->c, l->in, GZ_TWW_LN_MAX, &got) != GZ_CONN_OK) return -1;
    if (gz_ln_init_check(l->in, got, chain) != GZ_LN_OK) {
        gz_conn_close(&l->c);
        return -1;
    }
    return 0;
}

int gz_twl_send(gz_twl *l, const gz_tww_msg *m)
{
    size_t len, pl;
    unsigned n, i;
    uint8_t *part;
    if (gz_tww_encode(m, l->out, GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 64, &len) != GZ_TWW_OK) return -1;
    n = gz_tww_part_count(len);
    if (n == 0) return -1;
    if (n == 1) return gz_conn_send(&l->c, l->out, len) == GZ_CONN_OK ? 0 : -1;
    part = malloc(GZ_TWW_LN_MAX);
    if (!part) return -1;
    for (i = 0; i < n; i++) {
        if (gz_tww_part(l->out, len, i, part, GZ_TWW_LN_MAX, &pl) != GZ_TWW_OK ||
            gz_conn_send(&l->c, part, pl) != GZ_CONN_OK) {
            free(part);
            return -1;
        }
    }
    free(part);
    return 0;
}

static int64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int gz_twl_recv(gz_twl *l, gz_tww_msg *m)
{
    const int budget = l->c.limits.recv_ms;
    int64_t deadline = mono_ms() + budget;   /* moved once, to the first part's arrival */
    int started = 0;
    for (;;) {
        size_t got, wl;
        const uint8_t *whole;
        int r, ok;
        int64_t left = deadline - mono_ms();
        if (left <= 0) {
            gz_conn_close(&l->c);
            return -1;
        }
        l->c.limits.recv_ms = (int)left;
        ok = gz_conn_recv(&l->c, l->in, GZ_TWW_LN_MAX, &got) == GZ_CONN_OK;
        l->c.limits.recv_ms = budget;
        if (!ok || got < 2) return -1;
        if (((unsigned)l->in[0] << 8 | l->in[1]) != GZ_TWW_TYPE) l->ignored++;
        if (((unsigned)l->in[0] << 8 | l->in[1]) == GZ_LN_PING) {
            uint16_t want;
            uint8_t pong[8];
            size_t pn;
            if (gz_ln_ping_read(l->in, got, &want) == GZ_LN_OK && want < GZ_LN_PONG_IGNORE_FROM && want <= 4 &&
                !gz_ln_pong_write(want, pong, sizeof pong, &pn))
                gz_conn_send(&l->c, pong, pn);
            continue;
        }
        if (((unsigned)l->in[0] << 8 | l->in[1]) != GZ_TWW_TYPE) continue;   /* another type: ignored */
        r = gz_tww_reasm_add(&l->r, l->in, got, &whole, &wl);
        if (r < 0) {
            gz_conn_close(&l->c);
            return -1;
        }
        if (r == 0) {
            if (!started) deadline = mono_ms() + budget;   /* the whole message within budget of its first part */
            started = 1;
            continue;
        }
        r = gz_tww_decode(whole, wl, m);
        if (r == GZ_TWW_IGNORE) {
            l->ignored++;
            continue;
        }
        if (r != GZ_TWW_OK) {
            gz_conn_close(&l->c);
            return -1;
        }
        return 0;
    }
}

static void fill(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    while (len) {
        ssize_t r = getrandom(out, len, 0);
        if (r <= 0) abort();   /* the transport cannot run without randomness */
        out += r;
        len -= (size_t)r;
    }
}

int gz_twl_connect(gz_twl *l, const secp256k1_context *secp, const char *host, uint16_t port,
                   const uint8_t tower_key[33], uint8_t network, int timeout_ms)
{
    uint8_t sk[32];
    gz_conn_limits_t lim;
    gz_net_random_t rnd = {fill, NULL};
    int rc;
    do fill(NULL, sk, 32);
    while (!gz_sg_tw_secret_ok(sk));   /* a fresh BOLT 8 link key per connection: a transport key (signer.md 1) */
    gz_conn_default_limits(&lim);
    if (timeout_ms > 0) {
        lim.handshake_ms = timeout_ms;
        lim.recv_ms = timeout_ms;
        lim.send_ms = timeout_ms;
    }
    rc = gz_conn_connect(&l->c, host, port, secp, sk, tower_key, rnd, &lim);
    explicit_bzero(sk, sizeof sk);
    if (rc != GZ_CONN_OK) return -1;
    return gz_twl_hello(l, network);
}

int gz_twl_ask(gz_twl *l, const gz_tww_msg *q, gz_tww_msg *a)
{
    if (gz_twl_send(l, q)) {
        gz_conn_close(&l->c);
        return -1;
    }
    return gz_twl_recv(l, a);
}

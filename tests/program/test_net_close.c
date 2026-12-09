/* SPDX-License-Identifier: MIT */
/* B15 at a close (spec/diagnostics.md 5.6): a message the transport has read
 * but the program has not taken when the transport is closed is still one
 * net.recv, refused for closing, carrying the digests of its frames. Found by
 * program_diag_trace under load: a host stopped with a member's frames read
 * and queued, and they had no entry at all.
 *
 * A host and a member (program/net.c) on loopback with the trace on. The
 * member sends five messages; the host reads them (its transport's I/O only,
 * so the events stay queued) and is then closed three ways:
 *   free     gzp_net_free, the program's stop
 *   reset    gzp_net_reset, an incarnation's end
 *   queued   gzp_net_reset with the messages taken into the start queue
 * Every envelope frame the host's transport logged is one net.recv with
 * outcome refused and why closing, and no other net.recv is made. */
#include "diag.h"
#include "diag_net.h"
#include "gz_storage_crypto.h"
#include "gzp.h"
#include "lnmsg.h"
#include "net.h"

#include "../check.h"

#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];

#define SENT 5
#define ENV_TYPE 52791 /* GZ_ENV_TYPE: a factory message */

/* The host's frame log: every envelope frame its transport decrypted. */
static uint8_t logged[64][GZ_PEER_DIGEST_LEN];
static int n_logged;
static void on_wire(void *ctx, const gz_peer_frame_t *f)
{
    (void)ctx;
    if (f->dir == GZ_PEER_FRAME_IN && f->type == ENV_TYPE && n_logged < 64)
        memcpy(logged[n_logged++], f->digest, GZ_PEER_DIGEST_LEN);
}

static gz_link_t member_link;
static int member_up, host_up;
static void member_connected(void *ctx, const gz_link_t *l, int out, uint32_t e, uint32_t i, uint64_t c)
{
    (void)ctx, (void)out, (void)e, (void)i, (void)c;
    member_link = *l;
    member_up = 1;
}
static void host_connected(void *ctx, const gz_link_t *l, int out, uint32_t e, uint32_t i, uint64_t c)
{
    (void)ctx, (void)l, (void)out, (void)e, (void)i, (void)c;
    host_up = 1;
}
static int delivered;
static void host_message(void *ctx, const gz_link_t *l, uint16_t k, const uint8_t s[32], const uint8_t *r, size_t n)
{
    (void)ctx, (void)l, (void)k, (void)s, (void)r, (void)n;
    delivered++;
}

static void fill(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    for (size_t i = 0; i < len; i++)
        out[i] = (uint8_t)rand();
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

/* One turn of a gzp_net: its I/O and the events it takes. */
static void turn(gzp_net_t *n)
{
    struct pollfd fds[64];
    int wait = 10;
    size_t k = gzp_net_pollfds(n, fds, 64, &wait, now_ms());
    poll(fds, (nfds_t)k, wait > 10 || wait < 0 ? 10 : wait);
    gzp_net_dispatch(n, fds, k, now_ms());
}

/* One turn of the transport's I/O alone: what it reads stays queued. */
static void io_only(gzp_net_t *n)
{
    struct pollfd fds[64];
    int wait = 10;
    size_t k = gz_peers_pollfds(n->peers, fds, 64, &wait);
    poll(fds, (nfds_t)k, wait > 10 || wait < 0 ? 10 : wait);
    gz_peers_dispatch(n->peers, fds, k);
}

typedef struct {
    int recv_closing, recv_other;
    uint8_t dg[64][GZ_PEER_DIGEST_LEN];
    int n_dg;
} found_t;

static int scan(void *ctx, const gzd_entry_t *e)
{
    found_t *f = ctx;
    char line[GZD_ENTRY_MAX + 1];
    size_t n;
    const char *p;
    if (e->type != GZD_T_NET_RECV)
        return 0;
    n = gzd_format(e, NULL, line, sizeof line - 1);
    line[n] = 0;
    if (!strstr(line, "\"outcome\":\"refused\"") || !strstr(line, "\"why\":\"closing\"")) {
        f->recv_other++;
        return 0;
    }
    f->recv_closing++;
    p = strstr(line, "\"frame_digests\":[");
    if (!p)
        return 0;
    p += strlen("\"frame_digests\":[");
    while (*p == '"' && f->n_dg < 64) {
        for (int i = 0; i < GZ_PEER_DIGEST_LEN; i++) {
            unsigned b;
            sscanf(p + 1 + 2 * i, "%2x", &b);
            f->dg[f->n_dg][i] = (uint8_t)b;
        }
        f->n_dg++;
        p += 2 + 2 * GZ_PEER_DIGEST_LEN;
        if (*p == ',')
            p++;
    }
    return 0;
}

enum { CLOSE_FREE, CLOSE_RESET, CLOSE_QUEUED };

static void round_trip(int how, const char *name)
{
    static gzp_net_t host, member;
    secp256k1_context *secp = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    uint8_t hpriv[32], mpriv[32], scope[32] = {0}, chain[32];
    gz_net_random_t rnd = {fill, NULL};
    gzp_net_limits_t lim = {5000, 5000, 5000, 60000, 60000, -1, 0, 0};
    gzp_net_events_t hev = {host_connected, NULL, host_message, NULL}, mev = {member_connected, NULL, NULL, NULL};
    char dir[512], addr[64];
    gzd_config_t c = {0};
    found_t f = {0};
    gzd_read_stats_t st;

    n_logged = member_up = host_up = delivered = 0;
    snprintf(dir, sizeof dir, "%s/%s", ROOT, name);
    mkdir(dir, 0700);
    c.data_dir = dir;
    memcpy(c.chain, CHAIN, 32);
    c.flush_ms = 20;
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);

    memset(hpriv, 0x11, 32);
    memset(mpriv, 0x22, 32);
    memcpy(chain, GZ_LN_CHAIN_SIGNET, 32);
    CHECK(gzp_net_init(&host, secp, hpriv, rnd, chain, &lim, 100, &hev) == 0);
    CHECK(gzp_net_init(&member, secp, mpriv, rnd, chain, &lim, 100, &mev) == 0);
    host.single_key = member.single_key = 1;
    /* the host's transport again, with this test's frame log */
    gz_peers_free(host.peers);
    host.cfg.on_wire = on_wire;
    host.peers = gz_peers_new(&host.cfg);
    CHECK(host.peers != NULL);
    gzp_net_set_listen(&host, "127.0.0.1", 0);
    CHECK(gzp_net_open(&host) == 0 && host.bound_port != 0);
    snprintf(addr, sizeof addr, "127.0.0.1:%u", (unsigned)host.bound_port);
    CHECK(gzp_net_connect(&member, host.pub, (const uint8_t *)addr, strlen(addr), 0, 1) == 0); /* single_key: index 1 is the transport key */
    CHECK(gzp_net_open(&member) == 0);
    for (int i = 0; i < 500 && !(member_up && host_up); i++) {
        turn(&member);
        turn(&host);
    }
    CHECK(member_up && host_up);

    if (how == CLOSE_QUEUED)
        gzp_net_queue_begin(&host); /* a start: what the host takes is held in its queue */
    for (int i = 0; i < SENT; i++) {
        uint8_t rec[8] = {1, 6, 'b', 'o', 'd', 'y', '0', (uint8_t)('0' + i)};
        CHECK(gzp_net_send(&member, &member_link, 16, scope, rec, sizeof rec) == 0);
    }
    for (int i = 0; i < 500 && n_logged < SENT; i++) {
        turn(&member);
        if (how == CLOSE_QUEUED)
            turn(&host);
        else
            io_only(&host);
    }
    CHECK(n_logged == SENT);
    CHECK(delivered == 0); /* none reached the node */
    if (how == CLOSE_QUEUED)
        CHECK(host.nq > 0);

    if (how == CLOSE_FREE)
        gzp_net_free(&host);
    else
        CHECK(gzp_net_reset(&host) == 0);
    gzd_stop();
    CHECK(gzd_read(dir, CHAIN, VID, DSK, scan, &f, &st) == 0);
    /* one net.recv per message, refused for closing, with the logged digests */
    CHECK(f.recv_closing == SENT);
    CHECK(f.recv_other == 0);
    CHECK(f.n_dg == n_logged);
    for (int i = 0; i < n_logged; i++) {
        int hit = 0;
        for (int j = 0; j < f.n_dg; j++)
            hit |= !memcmp(logged[i], f.dg[j], GZ_PEER_DIGEST_LEN);
        CHECK(hit);
    }
    if (how != CLOSE_FREE)
        gzp_net_free(&host);
    gzp_net_free(&member);
    secp256k1_context_destroy(secp);
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-netclose-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32], seed[64] = {0};
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 7 + 1);
        CHAIN[i] = (uint8_t)(0xf0 ^ i);
    }
    memset(VID, 0x11, 16);
    gz_sc_vault_t *v = NULL;
    if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK)
        return 1;
    DSK = gz_sc_salloc(32);
    if (gz_sc_diag_keypair(v, DSK, DPK) != GZ_SC_OK)
        return 1;
    gz_sc_vault_free(v);

    round_trip(CLOSE_FREE, "free");
    round_trip(CLOSE_RESET, "reset");
    round_trip(CLOSE_QUEUED, "queued");

    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}

/* SPDX-License-Identifier: MIT */
/* The network adapter over ports/net/peers.h. See net.h. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#include "diag_net.h"
#include "envelope.h"
#include "frame.h"
#include "gzp.h"
#include "net.h"

#ifdef GZP_TEST_BUILD
/* The test build's transport frame log (spec/diagnostics.md 6.5), the ground truth DG-T1 (3) compares the
 * trace with: one line per plaintext message at the transport's queue and decrypt points, written for the
 * transport whatever the trace does (never one of its hooks, so the same in every variant), and only when a
 * test asks for it (--test-frame-log). */
static void net_frame_log(void *ctx, const gz_peer_frame_t *f)
{
    char hex[2 * GZ_PEER_DIGEST_LEN + 1];
    (void)ctx;
    gzp_hex(f->digest, GZ_PEER_DIGEST_LEN, hex);
    gzp_log("frame dir=%s peer=%016llx type=%u len=%zu digest=%s", f->dir == GZ_PEER_FRAME_IN ? "in" : "out",
            f->have_node_id ? (unsigned long long)gzp_peer_id(f->node_id) : 0ULL, (unsigned)f->type, f->size, hex);
}
#endif

uint64_t gzp_peer_id(const uint8_t key[33])
{
    uint8_t d[32];
    unsigned int n = 0;
    uint64_t v = 0;
    int i;
    if (!EVP_Digest(key, 33, d, &n, EVP_sha256(), NULL) || n != 32) abort();
    for (i = 0; i < 8; i++) v = v << 8 | d[i];
    return v;
}

int gzp_net_init(gzp_net_t *n, const secp256k1_context *secp, const uint8_t priv[32], gz_net_random_t random,
                 const uint8_t chain[32], const gzp_net_limits_t *lim, int reconnect_ms,
                 const gzp_net_events_t *ev)
{
    secp256k1_pubkey pk;
    size_t len = 33;
    memset(n, 0, sizeof *n);
    gz_peers_default_config(&n->cfg);
    n->cfg.secp = secp;
    n->secp = secp;
    memcpy(n->cfg.static_key, priv, 32);
    GZP_SECRET("transport_key", priv, 32);
    n->cfg.random = random;
    memcpy(n->cfg.chain, chain, 32);
    n->cfg.is_member = gz_conn_any_member; /* slice 1's host: transport.md rule 13 */
    n->cfg.handshake_ms = lim->handshake_ms;
    n->cfg.recv_ms = lim->recv_ms;
    n->cfg.send_ms = lim->send_ms;
    n->cfg.ping_ms = lim->ping_ms;
    n->cfg.pong_ms = lim->pong_ms;
    if (lim->max_per_address >= 0) n->cfg.max_per_address = (unsigned)lim->max_per_address;
    if (lim->max_queue) n->cfg.max_queue = lim->max_queue;
    if (lim->max_conns) n->cfg.max_conns = lim->max_conns;
    /* The transport holds no more connections than this table and the node
     * part (node.h: one number for the three). */
    if (n->cfg.max_conns > GZP_MAX_CONNS) n->cfg.max_conns = GZP_MAX_CONNS;
    /* The trace at the transport's own sites (B15b); the test build's frame
     * log at its queue and decrypt points, when a test asks for it. */
    n->cfg.on_own = gzpn_own;
#ifdef GZP_TEST_BUILD
    if (lim->frame_log) n->cfg.on_wire = net_frame_log;
#endif
    if (!secp256k1_ec_pubkey_create(secp, &pk, n->cfg.static_key) ||
        !secp256k1_ec_pubkey_serialize(secp, n->pub, &len, &pk, SECP256K1_EC_COMPRESSED))
        return -1;
    n->ev = *ev;
    n->first_backoff_ms = reconnect_ms;
    n->peers = gz_peers_new(&n->cfg);
    return n->peers ? 0 : -1;
}

void gzp_net_set_listen(gzp_net_t *n, const char *host, uint16_t port)
{
    n->want_listen = 1;
    snprintf(n->listen_host, sizeof n->listen_host, "%s", host);
    n->listen_port = port;
}

int gzp_net_open(gzp_net_t *n)
{
    int i;
    if (n->want_listen && !n->listening) {
        /* After a restart the same port again, also when 0 picked it. */
        uint16_t port = n->bound_port ? n->bound_port : n->listen_port, bound = 0;
        gz_peers_err_t e = gz_peers_listen(n->peers, n->listen_host, port, &bound);
        if (e) {
            fprintf(stderr, "gazpacho: cannot listen on %s:%u: %s\n", n->listen_host, (unsigned)port,
                    gz_peers_err_name(e));
            return -1;
        }
        n->bound_port = bound;
        n->listening = 1;
    }
    n->open = 1;
    for (i = 0; i < GZP_MAX_TARGETS; i++) n->targets[i].next_connect_ms = 0;
    return 0;
}

/* ---- connections ---------------------------------------------------------- */

static gzp_conn_t *by_conn(gzp_net_t *n, uint64_t conn)
{
    int i;
    for (i = 0; i < GZP_MAX_CONNS; i++)
        if (n->conns[i].used && n->conns[i].conn == conn) return &n->conns[i];
    return NULL;
}

/* The connection to a key: on both sides at most one live connection per
 * link, and every link's local key is ours. */
static gzp_conn_t *by_key(const gzp_net_t *n, const uint8_t key[33])
{
    int i;
    for (i = 0; i < GZP_MAX_CONNS; i++)
        if (n->conns[i].used && !memcmp(n->conns[i].key, key, 33)) return (gzp_conn_t *)&n->conns[i];
    return NULL;
}

int gzp_net_connected(const gzp_net_t *n, const uint8_t key[33])
{
    return by_key(n, key) != NULL;
}

static void link_of(const gzp_net_t *n, const gzp_conn_t *c, gz_link_t *l)
{
    (void)n;
    memcpy(l->local.key, c->local, 33);
    memcpy(l->remote.key, c->key, 33);
}

/* The connection of a link: a member in two lobbies of one host has two
 * connections to it, each with its own key. */
static gzp_conn_t *by_link(const gzp_net_t *n, const gz_link_t *link)
{
    int i;
    for (i = 0; i < GZP_MAX_CONNS; i++)
        if (n->conns[i].used && !memcmp(n->conns[i].key, link->remote.key, 33) &&
            !memcmp(n->conns[i].local, link->local.key, 33))
            return (gzp_conn_t *)&n->conns[i];
    return NULL;
}

/* 1 if `key` is one of ours: the listener's, or a CONNECT's. */
static int ours(const gzp_net_t *n, const uint8_t key[33])
{
    int i;
    if (!memcmp(key, n->pub, 33)) return 1;
    for (i = 0; i < GZP_MAX_TARGETS; i++)
        if (n->targets[i].used && !memcmp(n->targets[i].local, key, 33)) return 1;
    return 0;
}

int gzp_net_key(const gzp_net_t *n, uint32_t epoch, uint32_t index, uint8_t sec[32], uint8_t pub[33])
{
    uint8_t s[32];
    secp256k1_pubkey pk;
    size_t len = 33;
    int ok;
    if (sec) OPENSSL_cleanse(sec, 32);
    if (pub) memset(pub, 0, 33);
    if (n->single_key || index == GZP_NET_KEY_STATIC) {
        memcpy(s, n->cfg.static_key, 32);
    } else {
#ifdef GZP_TEST_BUILD
        /* Every key derived under an epoch, secret or public alone, for the signing hook, a signature or a
         * CONNECT (review A of #115, M3): a test sees whether anything was derived under an old epoch. */
        if (n->log_keys)
            gzp_log("key-secret epoch=%08x index=%u use=%s", (unsigned)epoch, (unsigned)index, sec ? "secret" : "pub");
#endif
        /* The key port derives it (keys.md 3: the current epoch only). */
        ok = n->key_fn && n->key_fn(n->key_ctx, epoch, index, s, NULL) == 1;
        if (!ok) {
            OPENSSL_cleanse(s, sizeof s);
            return 0;
        }
    }
    ok = secp256k1_ec_seckey_verify(n->secp, s) && secp256k1_ec_pubkey_create(n->secp, &pk, s);
    if (ok) GZP_SECRET("private_key", s, 32); /* every private key derived (8.3), test build */
    if (ok && pub) ok = secp256k1_ec_pubkey_serialize(n->secp, pub, &len, &pk, SECP256K1_EC_COMPRESSED) && len == 33;
    if (ok && sec) memcpy(sec, s, 32);
    if (!ok && pub) memset(pub, 0, 33);
    OPENSSL_cleanse(s, sizeof s);
    return ok;
}

int gzp_net_sign(const gzp_net_t *n, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64])
{
    uint8_t s[32];
    secp256k1_keypair kp;
    uint8_t aux[32];
    int ok;
    gzp_os_random(aux, sizeof aux);   /* K20: fresh aux randomness in every signature */
    ok = gzp_net_key(n, epoch, index, s, NULL) && secp256k1_keypair_create(n->secp, &kp, s) &&
         secp256k1_schnorrsig_sign32(n->secp, sig, msg, &kp, aux);
    OPENSSL_cleanse(s, sizeof s);
    OPENSSL_cleanse(&kp, sizeof kp);
    OPENSSL_cleanse(aux, sizeof aux);
    return ok;
}

int gzp_net_verify(const gzp_net_t *n, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(n->secp, &pk, pub, 33) && secp256k1_xonly_pubkey_from_pubkey(n->secp, &x, NULL, &pk) &&
           secp256k1_schnorrsig_verify(n->secp, sig, msg, 32, &x);
}

int gzp_net_point_ok(const gzp_net_t *n, const uint8_t pub[33])
{
    secp256k1_pubkey pk;
    return secp256k1_ec_pubkey_parse(n->secp, &pk, pub, 33);
}

int gzp_net_send(gzp_net_t *n, const gz_link_t *link, uint16_t kind, const uint8_t scope[32],
                 const uint8_t *records, size_t len)
{
    gzp_conn_t *c = by_link(n, link);
    gz_peers_err_t e;
    unsigned long long pid = (unsigned long long)gzp_peer_id(link->remote.key);
    uint8_t dg[GZ_PEER_DIGESTS_MAX][GZ_PEER_DIGEST_LEN];
    size_t nd;
    if (kind == GZ_SEND_KIND_RESERVED) {
        /* Never on the wire (action.h): whatever asked for it is a bug. */
        gzpn_send(link->remote.key, kind, len, GZPN_SEND_RESERVED_KIND, 0, NULL, 0);
        gzp_log("send-refused peer=%016llx why=reserved-kind", pid);
        return -2;
    }
    if (!ours(n, link->local.key)) {
        n->dropped_unconnected++;
        gzpn_send(link->remote.key, kind, len, GZPN_SEND_NO_LINK, 0, NULL, 0);
        gzp_log("send-dropped peer=%016llx why=not-our-key", pid);
        return 1;
    }
    if (!c || n->queueing) {
        /* No outbox (contract-v2.md section 1). During a start nothing of a
         * connection has been reported to the node, so nothing is sent on it. */
        n->dropped_unconnected++;
        gzpn_send(link->remote.key, kind, len, GZPN_SEND_NO_LINK, 0, NULL, 0);
        gzp_log("send-dropped peer=%016llx why=not-connected", pid);
        return 1;
    }
    e = gz_peers_send(n->peers, c->conn, kind, scope, records, len);
    nd = gz_peers_sent_digests(n->peers, dg, GZ_PEER_DIGESTS_MAX);
    gzpn_send(link->remote.key, kind, len,
              e == GZ_PEERS_OK ? GZPN_SEND_QUEUED : e == GZ_PEERS_ERR_TOO_BIG ? GZPN_SEND_TOO_LARGE : GZPN_SEND_FAILED,
              0, dg, nd);
    if (e == GZ_PEERS_OK) return 0;
    if (e == GZ_PEERS_ERR_TOO_BIG) return -1;
    /* FULL or ARGS closed the connection (SEND_REFUSED, an event follows);
     * NO_CONN and NOT_READY: it is going or not there. */
    gzp_log("send-refused peer=%016llx why=%s", pid, gz_peers_err_name(e));
    return 1;
}

static const char *word(const char *s);

/* A CONNECT, or an attempt to connect, that could not be carried out:
 * reported and counted, never an error (net.h). */
static int connect_failed(gzp_net_t *n, const uint8_t host_key[33], const char *why)
{
    n->connect_failed++;
    gzp_log("connect-failed why=%s host=%016llx count=%llu", word(why), (unsigned long long)gzp_peer_id(host_key),
            (unsigned long long)n->connect_failed);
    return 1;
}

int gzp_net_connect(gzp_net_t *n, const uint8_t host_key[33], const uint8_t *address, size_t address_len,
                    uint32_t key_epoch, uint32_t key_index)
{
    char buf[80], *colon, *end, *host = buf;
    const char *d;
    long port;
    int i, free_i = -1;
    gzp_target_t *t;
    /* A lobby key only: an index of 2^31 or more (GZP_NET_KEY_STATIC above all) is no lobby's. */
    if (key_index >= 0x80000000u) return connect_failed(n, host_key, "no-key");
    if (address_len == 0 || address_len >= sizeof buf) return connect_failed(n, host_key, "bad-address");
    memcpy(buf, address, address_len);
    buf[address_len] = 0;
    colon = strrchr(buf, ':');
    if (!colon || colon == buf || colon - buf >= 64) return connect_failed(n, host_key, "bad-address");
    *colon = 0;
    for (d = colon + 1; *d; d++)
        if (*d < '0' || *d > '9') return connect_failed(n, host_key, "bad-address");
    port = strtol(colon + 1, &end, 10);
    if (end == colon + 1 || *end || port <= 0 || port > 65535) return connect_failed(n, host_key, "bad-address");
    /* An IPv6 address comes in brackets (the address rule); the resolver takes it bare. */
    if (host[0] == '[' && colon - buf > 2 && colon[-1] == ']') {
        colon[-1] = 0;
        host++;
    }
    for (i = 0; i < GZP_MAX_TARGETS; i++) {
        if (n->targets[i].used && !memcmp(n->targets[i].key, host_key, 33) && n->targets[i].epoch == key_epoch &&
            n->targets[i].index == key_index)
            break;
        if (!n->targets[i].used && free_i < 0) free_i = i;
    }
    if (i == GZP_MAX_TARGETS) {
        if (free_i < 0) return connect_failed(n, host_key, "table-full");
        i = free_i;
        memset(&n->targets[i], 0, sizeof n->targets[i]);
        n->targets[i].backoff_ms = n->first_backoff_ms;
    }
    t = &n->targets[i];
    /* A second CONNECT with the same host and key replaces the address. */
    if (!gzp_net_key(n, key_epoch, key_index, t->sec, t->local)) {
        t->used = 0;
        return connect_failed(n, host_key, "no-key");
    }
    t->used = 1;
    memcpy(t->key, host_key, 33);
    snprintf(t->host, sizeof t->host, "%s", host);
    t->port = (uint16_t)port;
    t->epoch = key_epoch;
    t->index = key_index;
    gzpn_link(host_key, GZPN_LINK_CONNECT_ASKED, 1, 1, key_epoch, key_index, -1, 0);
    gzp_log("connect-kept host=%016llx address=%s:%ld", (unsigned long long)gzp_peer_id(host_key), host, port);
    return 0;
}

void gzp_net_disconnect(gzp_net_t *n, const gz_link_t *link, unsigned why)
{
    gzp_conn_t *c = by_link(n, link);
    int i;
    for (i = 0; i < GZP_MAX_TARGETS; i++)
        if (n->targets[i].used && !memcmp(n->targets[i].key, link->remote.key, 33) &&
            !memcmp(n->targets[i].local, link->local.key, 33)) {
            n->targets[i].used = 0; /* no longer kept */
            if (c && c->target == i) c->target = -1;
        }
    gzp_log("disconnect peer=%016llx why=%u connected=%d", (unsigned long long)gzp_peer_id(link->remote.key), why,
            c != NULL);
    if (!c) return;
    if (why == 1) gz_peers_refuse(n->peers, c->conn, "refused");
    else gz_peers_close_after_send(n->peers, c->conn);
    /* The transport reads nothing more; what it had read already is no
     * longer for the node (handle below). */
    c->closing = 1;
}

void gzp_net_set_seated(gzp_net_t *n, const uint8_t key[33], int seated)
{
    gzpn_link(key, seated ? GZPN_LINK_SEATED : GZPN_LINK_UNSEATED, -1, 0, 0, 0, -1, 0);
    gz_peers_set_seated_key(n->peers, key, seated);
}

#ifdef GZP_TEST_BUILD
#define MAX_TEST_FDS 64
int gzp_net_test_wire(gzp_net_t *n, void (*on_wire)(void *ctx, const gz_peer_frame_t *f))
{
    gz_peers_free(n->peers);
    n->cfg.on_wire = on_wire;
    n->peers = gz_peers_new(&n->cfg);
    return n->peers ? 0 : -1;
}

void gzp_net_test_io(gzp_net_t *n, int ms)
{
    struct pollfd fds[MAX_TEST_FDS];
    int wait = ms;
    size_t k = gz_peers_pollfds(n->peers, fds, MAX_TEST_FDS, &wait);
    if (wait < 0 || wait > ms) wait = ms;
    (void)poll(fds, (nfds_t)k, wait);
    gz_peers_dispatch(n->peers, fds, k);
}

void gzp_net_test_raw(gzp_net_t *n, uint16_t kind, int zero_scope)
{
    uint8_t scope[32], msg[64];
    size_t len = 0;
    int i;
    memset(scope, zero_scope ? 0 : 0x5a, sizeof scope);
    if (gz_env_write(kind, scope, NULL, 0, msg, sizeof msg, &len) != 0) return;
    for (i = 0; i < GZP_MAX_CONNS; i++)
        if (n->conns[i].used) {
            uint8_t dg[GZ_PEER_DIGESTS_MAX][GZ_PEER_DIGEST_LEN];
            gz_peers_err_t e = gz_peers_send_raw(n->peers, n->conns[i].conn, msg, len);
            size_t nd = gz_peers_sent_digests(n->peers, dg, GZ_PEER_DIGESTS_MAX);
            gzpn_send(n->conns[i].key, kind, len, e == GZ_PEERS_OK ? GZPN_SEND_QUEUED : GZPN_SEND_FAILED, 1, dg, nd);
            gzp_log("raw-sent kind=%u conn=%llu", (unsigned)kind, (unsigned long long)n->conns[i].conn);
        }
}

void gzp_net_test_bypass(gzp_net_t *n, uint16_t kind)
{
    uint8_t scope[32], msg[64];
    size_t len = 0;
    memset(scope, 0x5a, sizeof scope);
    if (gz_env_write(kind, scope, NULL, 0, msg, sizeof msg, &len) != 0) return;
    for (int i = 0; i < GZP_MAX_CONNS; i++)
        if (n->conns[i].used) {
            gz_peers_err_t e = gz_peers_send_raw(n->peers, n->conns[i].conn, msg, len);
            gzp_log("bypass-sent kind=%u ok=%d", (unsigned)kind, e == GZ_PEERS_OK);
        }
}
#endif

/* ---- discovery (net.h; program/disc.h) ------------------------------------ */

int gzp_net_disc_enable(gzp_net_t *n, const gzp_net_disc_t *hooks, const uint8_t *features, size_t flen)
{
    if (!hooks || flen > sizeof n->cfg.init_features || n->open || !n->peers) return -1;
    memcpy(n->cfg.init_features, features, flen);
    n->cfg.init_features_len = flen;
    n->cfg.disc_kinds = 1;
    gz_peers_free(n->peers); /* nothing is open yet: a transport with the new init */
    n->peers = gz_peers_new(&n->cfg);
    if (!n->peers) return -1;
    n->disc = *hooks;
    n->disc_on = 1;
    return 0;
}

static gzp_disc_conn_t *dconn_by_key(gzp_net_t *n, const uint8_t key[33])
{
    for (int i = 0; i < GZP_DISC_CONNS; i++)
        if (n->dconns[i].used && !memcmp(n->dconns[i].key, key, 33)) return &n->dconns[i];
    return NULL;
}

static gzp_disc_conn_t *dconn_by_conn(gzp_net_t *n, uint64_t conn)
{
    for (int i = 0; i < GZP_DISC_CONNS; i++)
        if (n->dconns[i].used && n->dconns[i].conn == conn) return &n->dconns[i];
    return NULL;
}

int gzp_net_disc_connect(gzp_net_t *n, const uint8_t key[33], const char *address)
{
    char buf[80], *colon, *end, *host = buf;
    uint8_t fresh[32];
    gzp_disc_conn_t *d = NULL;
    long port;
    gz_peers_err_t e;
    if (!n->disc_on || !n->peers || !address || strlen(address) >= sizeof buf || dconn_by_key(n, key)) return 1;
    for (int i = 0; i < GZP_DISC_CONNS && !d; i++)
        if (!n->dconns[i].used) d = &n->dconns[i];
    if (!d) return 1;
    snprintf(buf, sizeof buf, "%s", address);
    colon = strrchr(buf, ':');
    if (!colon || colon == buf) return 1;
    *colon = 0;
    port = strtol(colon + 1, &end, 10);
    if (end == colon + 1 || *end || port <= 0 || port > 65535) return 1;
    if (host[0] == '[' && colon - buf > 2 && colon[-1] == ']') {
        colon[-1] = 0;
        host++;
    }
    /* A fresh key for every asker's connection (messages.md 2), so no host
     * can tie two of them together; the transport checks it is a key. */
    n->cfg.random.fill(n->cfg.random.ctx, fresh, sizeof fresh);
    e = gz_peers_connect(n->peers, host, (uint16_t)port, key, fresh, &d->conn);
    OPENSSL_cleanse(fresh, sizeof fresh);
    if (e) return 1;
    d->used = 1;
    d->up = 0;
    memcpy(d->key, key, 33);
    return 0;
}

int gzp_net_disc_send(gzp_net_t *n, const uint8_t key[33], int outbound, uint16_t kind, const uint8_t *records,
                      size_t len)
{
    static const uint8_t zero[32];
    uint64_t conn;
    if (!n->disc_on || !n->peers) return 1;
    if (outbound) {
        gzp_disc_conn_t *d = dconn_by_key(n, key);
        if (!d || !d->up) return 1;
        conn = d->conn;
    } else {
        gzp_conn_t *c = by_key(n, key);
        if (!c || c->outbound || c->closing) return 1;
        conn = c->conn;
    }
    return gz_peers_send(n->peers, conn, kind, zero, records, len) == GZ_PEERS_OK ? 0 : 1;
}

void gzp_net_disc_close(gzp_net_t *n, const uint8_t key[33])
{
    gzp_disc_conn_t *d = dconn_by_key(n, key);
    if (d && n->peers) gz_peers_close_after_send(n->peers, d->conn);
}

/* A transport event on an asker's connection: 1 if it was one. */
static int disc_event(gzp_net_t *n, const gz_peer_event_t *ev)
{
    gzp_disc_conn_t *d = dconn_by_conn(n, ev->conn);
    uint8_t key[33];
    if (!d) return 0;
    switch (ev->type) {
    case GZ_PEER_EV_CONNECTED:
        d->up = 1;
        if (n->disc.up) n->disc.up(n->disc.ctx, d->key);
        break;
    case GZ_PEER_EV_MESSAGE:
        if (d->up && n->disc.message)
            n->disc.message(n->disc.ctx, d->key, 1, NULL, 0, ev->kind, ev->scope, ev->records, ev->records_len);
        break;
    case GZ_PEER_EV_CLOSED:
        memcpy(key, d->key, 33);
        memset(d, 0, sizeof *d);
        if (n->disc.down) n->disc.down(n->disc.ctx, key, 1);
        break;
    default:
        break;
    }
    return 1;
}

/* ---- events --------------------------------------------------------------- */

static void enqueue(gzp_net_t *n, int type, uint64_t conn, uint16_t kind, const uint8_t *scope,
                    const uint8_t *bytes, size_t len, const gz_peer_event_t *ev)
{
    gzp_qev_t *e;
    if (n->nq == n->capq) {
        size_t c = n->capq ? n->capq * 2 : 32;
        gzp_qev_t *nq = realloc(n->q, c * sizeof *nq);
        if (!nq) abort(); /* an input must not be lost silently */
        n->q = nq;
        n->capq = c;
    }
    e = &n->q[n->nq++];
    memset(e, 0, sizeof *e);
    e->type = type;
    e->conn = conn;
    e->kind = kind;
    if (scope) memcpy(e->scope, scope, 32);
    e->len = len;
    if (ev) {
        e->have_key = ev->have_node_id;
        if (ev->have_node_id) memcpy(e->key, ev->node_id, 33);
        e->n_digests = ev->n_digests;
        memcpy(e->digests, ev->digests, ev->n_digests * GZ_PEER_DIGEST_LEN);
    }
    n->queued_total += len + GZP_QUEUE_OVERHEAD;
    if (len) {
        e->bytes = malloc(len);
        if (!e->bytes) abort();
        memcpy(e->bytes, bytes, len);
    }
}

/* Forget everything queued for `conn` (its connected and its messages).
 * Returns the number of messages forgotten. */
static size_t unqueue_conn(gzp_net_t *n, uint64_t conn)
{
    size_t i, j = 0, msgs = 0;
    for (i = 0; i < n->nq; i++) {
        if (n->q[i].conn == conn) {
            if (n->q[i].type == GZ_PEER_EV_MESSAGE) {
                msgs++;
                gzp_conn_t *qc = by_conn(n, conn);
                gzpn_recv(qc ? qc->key : NULL, 1, n->q[i].kind, n->q[i].len, GZPN_RECV_REFUSED,
                          GZPN_WHY_CLOSED_DURING_START,
                          (const uint8_t(*)[GZ_PEER_DIGEST_LEN])n->q[i].digests, n->q[i].n_digests, 0);
            }
            n->queued_total -= n->q[i].len + GZP_QUEUE_OVERHEAD;
            free(n->q[i].bytes);
            continue;
        }
        n->q[j++] = n->q[i];
    }
    n->nq = j;
    return msgs;
}

/* A reason as one word for output lines. Valid until the next call. */
static const char *word(const char *s)
{
    static char buf[64];
    size_t i;
    for (i = 0; s[i] && i + 1 < sizeof buf; i++) buf[i] = s[i] == ' ' ? '-' : s[i];
    buf[i] = 0;
    return buf;
}

static void schedule_reconnect(gzp_net_t *n, int ti, uint64_t now)
{
    gzp_target_t *t = &n->targets[ti];
    t->conn = 0;
    t->next_connect_ms = now + (uint64_t)t->backoff_ms;
    t->backoff_ms = t->backoff_ms * 2 > GZP_BACKOFF_MAX_MS ? GZP_BACKOFF_MAX_MS : t->backoff_ms * 2;
}

static int target_of_conn(const gzp_net_t *n, uint64_t conn)
{
    int i;
    for (i = 0; i < GZP_MAX_TARGETS; i++)
        if (n->targets[i].used && n->targets[i].conn == conn) return i;
    return -1;
}

static void report_connected(gzp_net_t *n, const gzp_conn_t *c)
{
    gz_link_t l;
    uint32_t epoch = 0, index = 0;
    if (!n->ev.connected) return;
    link_of(n, c, &l);
    if (c->target >= 0) {
        epoch = n->targets[c->target].epoch;
        index = n->targets[c->target].index;
    }
    gzpn_link(c->key, GZPN_LINK_INIT_OK, c->outbound, c->target >= 0, epoch, index, -1, 1); /* the root */
    n->ev.connected(n->ev.ctx, &l, c->outbound, epoch, index, c->conn);
}

static void handle(gzp_net_t *n, const gz_peer_event_t *ev, uint64_t now)
{
    gzp_conn_t *c = by_conn(n, ev->conn);
    if (n->disc_on && disc_event(n, ev)) return;
    /* A discovery message on an accepted connection (the transport delivers
     * no other design-C kind, and none from a peer without bit 449): to the
     * host's discovery, never to the node. */
    if (n->disc_on && ev->type == GZ_PEER_EV_MESSAGE && ev->kind >= 129u && ev->kind <= 135u) {
        if (c && !c->outbound && !c->closing && n->disc.message)
            n->disc.message(n->disc.ctx, c->key, 0, ev->group, ev->group_len, ev->kind, ev->scope, ev->records,
                            ev->records_len);
        return;
    }
    if (n->disc_on && ev->type == GZ_PEER_EV_CLOSED && c && !c->outbound && n->disc.down)
        n->disc.down(n->disc.ctx, c->key, 0);
    switch (ev->type) {
    case GZ_PEER_EV_CONNECTED: {
        int i;
        if (!c) {
            for (i = 0; i < GZP_MAX_CONNS && n->conns[i].used; i++) {
            }
            if (i == GZP_MAX_CONNS) { /* cannot happen: max_conns is capped to the table */
                gz_peers_close(n->peers, ev->conn);
                return;
            }
            c = &n->conns[i];
        }
        memset(c, 0, sizeof *c);
        c->used = 1;
        c->conn = ev->conn;
        c->outbound = ev->outbound;
        memcpy(c->key, ev->node_id, 33);
        c->peer_id = gzp_peer_id(ev->node_id);
        c->target = ev->outbound ? target_of_conn(n, ev->conn) : -1;
        memcpy(c->local, c->target >= 0 ? n->targets[c->target].local : n->pub, 33);
        if (c->target >= 0) n->targets[c->target].backoff_ms = n->first_backoff_ms;
        if (n->queueing) enqueue(n, GZ_PEER_EV_CONNECTED, ev->conn, 0, NULL, NULL, 0, NULL);
        else report_connected(n, c);
        break;
    }
    case GZ_PEER_EV_MESSAGE: {
        gz_link_t l;
        if (!c) {
            /* A connection this table no longer holds: dropped, still one net.recv (B15). */
            gzpn_recv(ev->have_node_id ? ev->node_id : NULL, 1, ev->kind, ev->records_len, GZPN_RECV_REFUSED,
                      GZPN_WHY_CLOSING, (const uint8_t(*)[GZ_PEER_DIGEST_LEN])ev->digests, ev->n_digests, 0);
            break;
        }
        if (c->closing) {
            /* Read before the DISCONNECT of the node, handled after it:
             * dropped and counted. The node closed this connection; nothing
             * but its PEER_DISCONNECTED follows. */
            n->dropped_closing++;
            gzpn_recv(c->key, 1, ev->kind, ev->records_len, GZPN_RECV_REFUSED, GZPN_WHY_CLOSING,
                      (const uint8_t(*)[GZ_PEER_DIGEST_LEN])ev->digests, ev->n_digests, 0);
            if (c->dropped_closing++ == 0)
                gzp_log("message-dropped why=closing peer=%016llx conn=%llu", (unsigned long long)c->peer_id,
                        (unsigned long long)c->conn);
            break;
        }
        if (n->drop_kind && ev->kind == n->drop_kind) {
            n->test_drops++;
            gzpn_recv(c->key, 1, ev->kind, ev->records_len, GZPN_RECV_REFUSED, GZPN_WHY_TEST_DROP,
                      (const uint8_t(*)[GZ_PEER_DIGEST_LEN])ev->digests, ev->n_digests, 0);
            gzp_log("test-drop kind=%u peer=%016llx", (unsigned)ev->kind, (unsigned long long)c->peer_id);
            break;
        }
        if (n->queueing) {
            c->queued_bytes += ev->records_len + GZP_QUEUE_OVERHEAD;
            if (c->queued_bytes > GZP_QUEUE_PER_CONN ||
                n->queued_total + ev->records_len + GZP_QUEUE_OVERHEAD > GZP_QUEUE_TOTAL) {
                /* Past the start queue's limit, for this connection or for
                 * the queue as a whole (B5): close it; it was never
                 * reported. gz_peers_close gives no CLOSED event, so a
                 * member's own connection is rescheduled here. */
                int ti = target_of_conn(n, c->conn);
                gzp_log("start-queue closed conn=%llu why=%s peer=%016llx", (unsigned long long)c->conn,
                        c->queued_bytes > GZP_QUEUE_PER_CONN ? "over-1MiB" : "over-total",
                        (unsigned long long)c->peer_id);
                if (ti >= 0) schedule_reconnect(n, ti, now);
                gzpn_recv(c->key, 1, ev->kind, ev->records_len, GZPN_RECV_REFUSED, GZPN_WHY_START_QUEUE_FULL,
                          (const uint8_t(*)[GZ_PEER_DIGEST_LEN])ev->digests, ev->n_digests, 0);
                gz_peers_close(n->peers, c->conn);
                unqueue_conn(n, c->conn);
                n->closed_while_starting++;
                memset(c, 0, sizeof *c);
                break;
            }
            enqueue(n, GZ_PEER_EV_MESSAGE, ev->conn, ev->kind, ev->scope, ev->records, ev->records_len, ev);
        } else if (n->ev.message) {
            gzpn_recv(c->key, 1, ev->kind, ev->records_len, GZPN_RECV_DELIVERED, GZPN_WHY_NONE,
                      (const uint8_t(*)[GZ_PEER_DIGEST_LEN])ev->digests, ev->n_digests, 1); /* the root */
            link_of(n, c, &l);
            n->ev.message(n->ev.ctx, &l, ev->kind, ev->scope, ev->records, ev->records_len);
        }
        break;
    }
    case GZ_PEER_EV_CLOSED: {
        const char *why = word(gz_peer_why_name(ev->why));
        char hex[67];
        int ti = target_of_conn(n, ev->conn);
        gzp_hex(ev->node_id, 33, hex);
        gzp_log("closed conn=%llu why=%s was_connected=%d key=%s mono=%llu", (unsigned long long)ev->conn, why,
                ev->was_connected, ev->have_node_id ? hex : "-", (unsigned long long)gzp_mono_ms());
        if (ti >= 0) schedule_reconnect(n, ti, now);
        /* net.link closed: the root of the PEER_DISCONNECTED step it brings. */
        gzpn_link(ev->have_node_id ? ev->node_id : NULL, GZPN_LINK_CLOSED, ev->outbound, 0, 0, 0, (int)ev->why,
                  c && !n->queueing && ev->was_connected);
        if (c) {
            uint64_t id = c->peer_id;
            gz_link_t l;
            link_of(n, c, &l);
            if (c->dropped_closing)
                gzp_log("messages-dropped why=closing conn=%llu count=%u", (unsigned long long)ev->conn,
                        c->dropped_closing);
            if (n->queueing) {
                size_t k = unqueue_conn(n, ev->conn);
                gzp_log("start-queue dropped conn=%llu why=closed-during-start peer=%016llx messages=%zu",
                        (unsigned long long)ev->conn, (unsigned long long)id, k);
            }
            memset(c, 0, sizeof *c);
            if (!n->queueing && ev->was_connected && n->ev.disconnected) n->ev.disconnected(n->ev.ctx, &l, why);
        }
        break;
    }
    case GZ_PEER_EV_WARNING:
        gzp_log("warning conn=%llu text=%s", (unsigned long long)ev->conn, ev->text);
        break;
    }
}

void gzp_net_queue_begin(gzp_net_t *n)
{
    n->queueing = 1;
}

/* Hand the queue over: per connection still open, its connected, then its
 * messages in order. A connection closed during the start was unqueued when
 * its CLOSED arrived; the slot check below is a second guard only. */
void gzp_net_queue_end(gzp_net_t *n)
{
    size_t i, j;
    gzp_qev_t *q = n->q;
    size_t nq = n->nq;
    n->queueing = 0;
    n->q = NULL;
    n->nq = n->capq = 0;
    n->queued_total = 0;
    for (i = 0; i < nq; i++) {
        gzp_conn_t *c;
        gz_link_t l;
        if (q[i].type != GZ_PEER_EV_CONNECTED) continue;
        c = by_conn(n, q[i].conn);
        if (!c) {
            gzp_log("start-queue dropped conn=%llu why=closed-during-start", (unsigned long long)q[i].conn);
            continue;
        }
        c->queued_bytes = 0;
        report_connected(n, c);
        link_of(n, c, &l);
        /* Every queued message of the connection, in order. */
        for (j = i + 1; j < nq; j++) {
            if (q[j].conn != q[i].conn || q[j].type != GZ_PEER_EV_MESSAGE) continue;
            /* Closed by a refusal at a delivery, or its close asked for: the rest go with it. */
            if (!(c = by_conn(n, q[i].conn)) || c->closing) {
                /* Each message left behind is still one net.recv (B15). */
                for (; j < nq; j++)
                    if (q[j].conn == q[i].conn && q[j].type == GZ_PEER_EV_MESSAGE)
                        gzpn_recv(c ? c->key : NULL, 1, q[j].kind, q[j].len, GZPN_RECV_REFUSED, GZPN_WHY_CLOSING,
                                  (const uint8_t(*)[GZ_PEER_DIGEST_LEN])q[j].digests, q[j].n_digests, 0);
                break;
            }
            if (n->ev.message) {
                gzpn_recv(c->key, 1, q[j].kind, q[j].len, GZPN_RECV_DELIVERED, GZPN_WHY_NONE,
                          (const uint8_t(*)[GZ_PEER_DIGEST_LEN])q[j].digests, q[j].n_digests, 1); /* the root */
                n->ev.message(n->ev.ctx, &l, q[j].kind, q[j].scope, q[j].bytes, q[j].len);
            }
        }
    }
    for (i = 0; i < nq; i++) free(q[i].bytes);
    free(q);
}

/* ---- the loop ------------------------------------------------------------- */

size_t gzp_net_max_fds(const gzp_net_t *n)
{
    return gz_peers_max_fds(n->peers);
}

size_t gzp_net_pollfds(gzp_net_t *n, struct pollfd *fds, size_t cap, int *timeout_ms, uint64_t now)
{
    size_t k = gz_peers_pollfds(n->peers, fds, cap, timeout_ms);
    int i;
    if (!n->open) return k;
    for (i = 0; i < GZP_MAX_TARGETS; i++) {
        const gzp_target_t *t = &n->targets[i];
        int d;
        if (!t->used || t->conn) continue;
        d = t->next_connect_ms > now ? (int)(t->next_connect_ms - now) : 0;
        if (*timeout_ms < 0 || d < *timeout_ms) *timeout_ms = d;
    }
    return k;
}

void gzp_net_dispatch(gzp_net_t *n, const struct pollfd *fds, size_t count, uint64_t now)
{
    gz_peer_event_t ev;
    int k, i;
    gz_peers_dispatch(n->peers, fds, count);
    /* Bounded (M1): what is left is taken next turn. */
    for (k = 0; k < GZP_DRAIN_MAX && gz_peers_poll(n->peers, 0, &ev); k++) handle(n, &ev, now);
    if (!n->open) return;
    for (i = 0; i < GZP_MAX_TARGETS; i++) {
        gzp_target_t *t = &n->targets[i];
        uint64_t conn = 0;
        gz_peers_err_t e;
        if (!t->used || t->conn || now < t->next_connect_ms) continue;
        e = gz_peers_connect(n->peers, t->host, t->port, t->key, t->sec, &conn);
        if (e) {
            /* An address the resolver refuses, or no socket: a failed
             * attempt, tried again with the backoff. */
            connect_failed(n, t->key, gz_peers_err_name(e));
            schedule_reconnect(n, i, now);
        } else {
            t->conn = conn;
        }
    }
}

/* A close of the transport (a stop, an incarnation's end, a lock): every
 * message read and never delivered, in the start queue or still queued in the
 * transport, is one net.recv refused for closing (B15: every frame is one
 * entry). Nothing is delivered and no I/O is done. */
static void drain_closing(gzp_net_t *n)
{
    size_t i;
    gz_peer_event_t ev;
    for (i = 0; i < n->nq; i++)
        if (n->q[i].type == GZ_PEER_EV_MESSAGE)
            gzpn_recv(n->q[i].have_key ? n->q[i].key : NULL, 1, n->q[i].kind, n->q[i].len, GZPN_RECV_REFUSED,
                      GZPN_WHY_CLOSING, (const uint8_t(*)[GZ_PEER_DIGEST_LEN])n->q[i].digests, n->q[i].n_digests,
                      0);
    while (n->peers && gz_peers_take_queued(n->peers, &ev))
        if (ev.type == GZ_PEER_EV_MESSAGE)
            gzpn_recv(ev.have_node_id ? ev.node_id : NULL, 1, ev.kind, ev.records_len, GZPN_RECV_REFUSED,
                      GZPN_WHY_CLOSING, (const uint8_t(*)[GZ_PEER_DIGEST_LEN])ev.digests, ev.n_digests, 0);
}

int gzp_net_reset(gzp_net_t *n)
{
    size_t i;
    drain_closing(n);
    gz_peers_free(n->peers); /* every connection and the listener, no events */
    for (i = 0; i < n->nq; i++) free(n->q[i].bytes);
    free(n->q);
    n->q = NULL;
    n->nq = n->capq = 0;
    n->queueing = 0;
    memset(n->conns, 0, sizeof n->conns);
    memset(n->dconns, 0, sizeof n->dconns);
    OPENSSL_cleanse(n->targets, sizeof n->targets);
    n->listening = 0;
    n->open = 0;
    n->queued_total = 0;
    n->peers = gz_peers_new(&n->cfg);
    return n->peers ? 0 : -1;
}

void gzp_net_forget_key(gzp_net_t *n)
{
    drain_closing(n);
    gz_peers_free(n->peers); /* its copy of the configuration, the key in it, is wiped */
    n->peers = NULL;
    OPENSSL_cleanse(n->cfg.static_key, sizeof n->cfg.static_key);
}

int gzp_net_key_is_zero(const gzp_net_t *n)
{
    unsigned char acc = 0;
    for (size_t i = 0; i < sizeof n->cfg.static_key; i++) acc |= n->cfg.static_key[i];
    return acc == 0;
}

int gzp_net_rekey(gzp_net_t *n, const uint8_t priv[32])
{
    secp256k1_pubkey pk;
    uint8_t pub[33];
    size_t len = sizeof pub;
    if (!secp256k1_ec_pubkey_create(n->secp, &pk, priv) ||
        !secp256k1_ec_pubkey_serialize(n->secp, pub, &len, &pk, SECP256K1_EC_COMPRESSED) || memcmp(pub, n->pub, 33) != 0)
        return -1; /* another wallet's key: this transport's identity is n->pub */
    memcpy(n->cfg.static_key, priv, 32);
    if (!n->peers) n->peers = gz_peers_new(&n->cfg);
    return n->peers ? 0 : -1;
}

void gzp_net_free(gzp_net_t *n)
{
    size_t i;
    drain_closing(n);
    if (n->peers) gz_peers_free(n->peers);
    for (i = 0; i < n->nq; i++) free(n->q[i].bytes);
    free(n->q);
    OPENSSL_cleanse(n->cfg.static_key, sizeof n->cfg.static_key);
    OPENSSL_cleanse(n->targets, sizeof n->targets);
    memset(n, 0, sizeof *n);
}

/* SPDX-License-Identifier: MIT */
/* The network adapter: SEND, CONNECT, DISCONNECT and SET_SEATED out, received
 * messages and connection changes in, over the lobby transport
 * (ports/net/peers.h). The program never uses conn.h (contract-v2.md section
 * 6): every handshake and message is stepped through gz_peers_pollfds /
 * gz_peers_dispatch in the one poll loop.
 *
 * Links (contract-v2.md section 2). The core names a peer by its link: our
 * static key on the connection and the key the handshake proved. A host's
 * links all have its long-term key; a member's link has the contribution key
 * its CONNECT names by (epoch, index), derived through the key port
 * (program/keys.h; docs/notes/keys.md 4). A SEND whose local key is not ours
 * is dropped.
 * Output lines still name a peer by `peer=` and the first 8 bytes of SHA-256
 * of its key, for the tests.
 *
 * Messages (contract-v2.md section 7). SEND and MESSAGE_RECEIVED carry kind,
 * scope and records; the transport adds the protocol tag and type 52791,
 * splits a host's large message and puts parts back together. Kind 32767
 * (test traffic) exists only in the test build's transport (GZ_TEST_KINDS).
 *
 * Connections. A CONNECT keeps a connection to a host while it stands,
 * reconnecting with backoff (the first delay doubling to 60 s); a DISCONNECT
 * of its link stops keeping it. A CONNECT that cannot be carried out is
 * never an error of the node (contract-v2.md section 3): an address the
 * resolver refuses or a host that does not answer is a failed attempt,
 * reported ("connect-failed ... count=N"), counted, and tried again with the
 * same backoff; an address that is not "host:port" at all, or a seventeenth
 * target, is reported and counted and not kept (there is nothing to try
 * again). The core checks addresses before it saves them (action.h, the
 * address rule), so the second kind can only come from storage written
 * before that rule. DISCONNECT sends what is queued, then
 * closes (gz_peers_close_after_send), or for `refused` sends a warning and
 * closes (gz_peers_refuse). From the DISCONNECT on, nothing more of that
 * connection reaches the node but its PEER_DISCONNECTED: messages the
 * transport had already read are dropped and counted ("message-dropped
 * why=closing"). SET_SEATED marks a member's key (gz_peers_set_seated_key).
 *
 * One number (node.h, GZ_NODE_MAX_CONNS) sizes the node part's connection
 * table, this adapter's and the transport's `max_conns`.
 *
 * Losses (contract-v2.md section 1). There is no outbox: a SEND to a peer
 * with no live connection is dropped and counted. Any refusal of a send on a
 * live connection closes it in the transport (GZ_PEER_WHY_SEND_REFUSED), so
 * every loss coincides with a reconnect; a message too big is fatal for the
 * incarnation.
 *
 * Starts (contract-v2.md section 1). While the executor starts a node the
 * adapter queues what the transport reports, per connection, and hands it
 * over when the start is complete: a connection's messages only between its
 * own connected and disconnected, a connection that came and went during the
 * start not at all, at most 1 MiB per connection, counting 64 bytes of
 * overhead per message (past that the connection is closed). A connection
 * that closes during the start is forgotten at once, with what it queued, and
 * the queue as a whole holds at most 4 MiB. CONNECTs given during the start
 * are kept and acted on once the start is complete. */
#ifndef GZP_NET_H
#define GZP_NET_H

#include <poll.h>
#include <stddef.h>
#include <stdint.h>

#include <secp256k1.h>

#include "gazpacho/node.h"
#include "gazpacho/types.h"
#include "peers.h"

#define GZP_KIND_TEST 32767u
#define GZP_MAX_CONNS GZ_NODE_MAX_CONNS
/* CONNECT targets: one per slot (Open, or Closing with a round held), and in
 * the test build four per test engine. */
/* A member's Closing entries keep their CONNECTs standing (2.4), up to
 * GZ_NODE_MAX_TOMBSTONES of them beside the eight slots (review B of PR 44, L2). */
#define GZP_MAX_TARGETS (GZ_NODE_MAX_SLOTS + GZ_NODE_MAX_TOMBSTONES + 2 * 4)
_Static_assert(GZP_MAX_TARGETS >= GZ_NODE_MAX_SLOTS + GZ_NODE_MAX_TOMBSTONES + 2 * 4,
               "a CONNECT target for every slot, Closing entry and test-engine host");
#define GZP_QUEUE_PER_CONN (1u << 20)
#define GZP_QUEUE_OVERHEAD 64u     /* counted per queued message, so empty ones count too */
#define GZP_QUEUE_TOTAL (4u << 20) /* the whole start queue, every connection together */
/* Most transport events handled per loop turn (review of PR 27, M1). */
#define GZP_DRAIN_MAX 4
#define GZP_BACKOFF_MAX_MS 60000

typedef struct {
    void (*connected)(void *ctx, const gz_link_t *link, int outbound, uint32_t key_epoch, uint32_t key_index,
                      uint64_t conn);
    void (*disconnected)(void *ctx, const gz_link_t *link, const char *why);
    void (*message)(void *ctx, const gz_link_t *link, uint16_t kind, const uint8_t scope[32],
                    const uint8_t *records, size_t len);
    void *ctx;
} gzp_net_events_t;

typedef struct {
    int handshake_ms, recv_ms, send_ms, ping_ms, pong_ms;
    int max_per_address; /* -1: the transport's default */
    unsigned max_queue;  /* 0: the transport's default */
    unsigned max_conns;  /* tests: 0, or fewer than GZP_MAX_CONNS */
    int frame_log;       /* the test build's frame log (--test-frame-log; diagnostics 6.5); ignored otherwise */
} gzp_net_limits_t;

typedef struct {
    int used, outbound, target;   /* target: the CONNECT it serves, or -1 */
    int closing;                  /* the node asked for its close (DISCONNECT) */
    unsigned dropped_closing;     /* messages read before the close and dropped after it */
    uint64_t conn, peer_id;
    uint8_t key[33];
    uint8_t local[33];            /* our key on it: the listener's, or its CONNECT's */
    size_t queued_bytes;
} gzp_conn_t;

typedef struct {
    int used;
    uint8_t key[33];
    char host[80];
    uint16_t port;
    uint32_t epoch, index;
    uint8_t local[33], sec[32];   /* our key for this CONNECT: (epoch, index) of gzp_net_key */
    uint64_t conn, next_connect_ms;
    int backoff_ms;
} gzp_target_t;

typedef struct {
    int type; /* GZ_PEER_EV_CONNECTED, _MESSAGE */
    uint64_t conn;
    uint16_t kind;
    uint8_t scope[32];
    uint8_t *bytes;
    size_t len;
    int have_key;     /* the sender's key, for its net.recv if it is never delivered */
    uint8_t key[33];
    size_t n_digests; /* the msg_digests it came in (diag_net.h) */
    uint8_t digests[GZ_PEER_DIGESTS_MAX][GZ_PEER_DIGEST_LEN];
} gzp_qev_t;

/* Discovery (program/disc.h; spec/discovery.md 3, 6.3). With the hooks set
 * (gzp_net_disc_enable, before gzp_net_open) our init carries bit 449, and
 * the design-C kinds the transport delivers (129 and 133 on accepted
 * connections, 131 and 135 on ours, only from a peer whose init set the bit)
 * go to `message`, never to the node. An asker's own connections
 * (gzp_net_disc_connect) are kept apart from the node's: each has a fresh
 * random key, none is ever a link, and the node never hears of them. */
#define GZP_DISC_CONNS 4
typedef struct {
    void (*up)(void *ctx, const uint8_t key[33]);                  /* an asker's connection is ready */
    void (*down)(void *ctx, const uint8_t key[33], int outbound);  /* closed (outbound: an asker's) */
    void (*message)(void *ctx, const uint8_t key[33], int outbound, const uint8_t *group, size_t group_len,
                    uint16_t kind, const uint8_t scope[32], const uint8_t *records, size_t len);
    void *ctx;
} gzp_net_disc_t;

typedef struct {
    int used, up;
    uint64_t conn;
    uint8_t key[33];
} gzp_disc_conn_t;

typedef struct {
    gz_peers_config_t cfg;
    gz_peers_t *peers;
    uint8_t pub[33];
    const secp256k1_context *secp;
    int single_key;                 /* test builds with test engines: every index is the transport key */
    /* The per-lobby keys (keys.md 4): gzp_keys_net_fn over the program's
     * gzp_keys_t, which derives only under the current epoch. Without it
     * there is no per-lobby key (single_key aside). */
    int (*key_fn)(void *ctx, uint32_t epoch, uint32_t index, uint8_t sec[32], uint8_t pub[33]);
    void *key_ctx;
    gzp_net_events_t ev;
    /* host */
    int want_listen, listening;
    char listen_host[64];
    uint16_t listen_port, bound_port;
    /* member: what CONNECT asked for */
    int open;                       /* gzp_net_open has run: targets may connect */
    gzp_target_t targets[GZP_MAX_TARGETS];
    int first_backoff_ms;
    gzp_conn_t conns[GZP_MAX_CONNS];
    /* the start queue */
    int queueing;
    gzp_qev_t *q;
    size_t nq, capq;
    size_t queued_total; /* bytes plus GZP_QUEUE_OVERHEAD per entry */
    /* tests: a kind dropped on receipt (--test-drop-kind), 0 for none */
    unsigned drop_kind;
    /* tests: log every key derived under an epoch (--test-log-sends) */
    int log_keys;
    unsigned test_drops;           /* messages dropped by drop_kind (tests) */
    /* counters */
    uint64_t dropped_unconnected, closed_while_starting;
    uint64_t connect_failed;   /* CONNECTs and connection attempts that could not be carried out */
    uint64_t dropped_closing;  /* messages dropped after the node asked for their connection to close */
    /* discovery (above): its hooks, and an asker's own connections */
    gzp_net_disc_t disc;
    int disc_on;
    gzp_disc_conn_t dconns[GZP_DISC_CONNS];
} gzp_net_t;

uint64_t gzp_peer_id(const uint8_t key[33]);

/* `priv` is copied into the transport's configuration and wiped with it.
 * `chain` is init's chain hash (signet or testnet4; the transport refuses the
 * main network). 0, or -1 if the transport refuses the configuration. */
int gzp_net_init(gzp_net_t *n, const secp256k1_context *secp, const uint8_t priv[32], gz_net_random_t random,
                 const uint8_t chain[32], const gzp_net_limits_t *lim, int reconnect_ms,
                 const gzp_net_events_t *ev);
/* Host: where to listen. Nothing is opened until gzp_net_open (after the start). */
void gzp_net_set_listen(gzp_net_t *n, const char *host, uint16_t port);
/* Open the listener (host) and let the CONNECTs connect. 0, or -1 printed. */
int gzp_net_open(gzp_net_t *n);

/* Queue the transport's reports (a start), then hand them over. */
void gzp_net_queue_begin(gzp_net_t *n);
void gzp_net_queue_end(gzp_net_t *n);

/* The actions, from the executor (possibly inside the runner's callback;
 * none calls back into the events).
 * send: 0 handed to the transport, 1 dropped (not connected, a local key not
 * ours, or the connection was closed by the refusal), -1 too big (fatal), -2
 * the reserved kind 0xffff, which is never put on the wire (fatal: action.h).
 * connect: 0 kept, or 1 if it cannot be kept (`address` is not "host:port",
 * or the table is full): reported and counted, never fatal. */
int gzp_net_send(gzp_net_t *n, const gz_link_t *link, uint16_t kind, const uint8_t scope[32],
                 const uint8_t *records, size_t len);
int gzp_net_connect(gzp_net_t *n, const uint8_t host_key[33], const uint8_t *address, size_t address_len,
                    uint32_t key_epoch, uint32_t key_index);
void gzp_net_disconnect(gzp_net_t *n, const gz_link_t *link, unsigned why);
void gzp_net_set_seated(gzp_net_t *n, const uint8_t key[33], int seated);
int gzp_net_connected(const gzp_net_t *n, const uint8_t key[33]);

/* KEYS (docs/notes/keys.md): the per-lobby key at (epoch, index) through
 * key_fn, derived from the seed at m/254315617'/net'/0'/epoch'/index'
 * (contract-v2.md section 13), so that each lobby has its own contribution
 * key (its BOLT 8 key: one link per lobby) and its own factory key. `sec` is
 * the caller's to wipe; either output may be NULL. 1, or 0 if there is no
 * such key (none for another epoch than the current one). With `single_key`
 * (a test build run with test engines, whose CONNECTs and test pings name
 * the transport key under any index, as before P4.2) every index is the
 * transport key. The index GZP_NET_KEY_STATIC names the transport key itself (the
 * host's long-term key on a host). The signatures are BIP 340, for the
 * lobbies (node.h, gz_node_crypto_t). */
int gzp_net_key(const gzp_net_t *n, uint32_t epoch, uint32_t index, uint8_t sec[32], uint8_t pub[33]);
int gzp_net_sign(const gzp_net_t *n, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64]);
/* The transport's own static key, for gzp_net_key and gzp_net_sign: the host
 * key on a host. Above every lobby index (2^31), so no CONNECT can name it
 * (signer.md S2: no new signing function before the signer). */
#define GZP_NET_KEY_STATIC 0xffffffffu
int gzp_net_verify(const gzp_net_t *n, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64]);
int gzp_net_point_ok(const gzp_net_t *n, const uint8_t pub[33]);

/* Discovery (above). enable: before gzp_net_open; `features` is our init's
 * feature field (big-endian, at most GZ_LN_FEATURES_MAX bytes). 0, or -1.
 * connect: an asker's connection to `key` at "host:port", with a fresh
 * random key; 0, or 1 if it cannot be made (no room, a bad address, already
 * connecting to that key). send: a discovery message (scope zero) to `key`,
 * on an asker's connection (outbound) or on an accepted one; 0, or 1 if
 * dropped. close: an asker's connection, after what is queued. */
int gzp_net_disc_enable(gzp_net_t *n, const gzp_net_disc_t *hooks, const uint8_t *features, size_t flen);
int gzp_net_disc_connect(gzp_net_t *n, const uint8_t key[33], const char *address);
int gzp_net_disc_send(gzp_net_t *n, const uint8_t key[33], int outbound, uint16_t kind, const uint8_t *records,
                      size_t len);
void gzp_net_disc_close(gzp_net_t *n, const uint8_t key[33]);

/* The poll loop. */
size_t gzp_net_max_fds(const gzp_net_t *n);
size_t gzp_net_pollfds(gzp_net_t *n, struct pollfd *fds, size_t cap, int *timeout_ms, uint64_t now_ms);
void gzp_net_dispatch(gzp_net_t *n, const struct pollfd *fds, size_t count, uint64_t now_ms);

/* A restart from storage: close every connection and the listener without
 * events (gz_peers_free), forget the queue and every CONNECT, and make a
 * fresh transport; the next start issues its CONNECTs again. 0 or -1. */
int gzp_net_reset(gzp_net_t *n);
/* The lock (review A's confirmation of PR 54, M-1): every connection and the
 * listener close and the static key is wiped, here and in the transport's
 * copy (gz_peers_free wipes it). gzp_net_rekey gives the key back, after the
 * unlock derived it again: refused (-1) unless it is the same key. */
void gzp_net_forget_key(gzp_net_t *n);
int gzp_net_rekey(gzp_net_t *n, const uint8_t priv[32]);
int gzp_net_key_is_zero(const gzp_net_t *n);
void gzp_net_free(gzp_net_t *n);

#ifdef GZP_TEST_BUILD
/* Tests: send a raw factory message of any kind on every live connection
 * (unknown kinds, for the transport's refusals). */
void gzp_net_test_raw(gzp_net_t *n, uint16_t kind, int zero_scope);
/* Tests (DG-T1's planted bypass): the same message queued straight to the
 * transport with no net.send entry. */
void gzp_net_test_bypass(gzp_net_t *n, uint16_t kind);
/* Tests: the transport again with `on_wire` as its frame log (0, or -1). */
int gzp_net_test_wire(gzp_net_t *n, void (*on_wire)(void *ctx, const gz_peer_frame_t *f));
/* Tests: one turn of the transport's I/O alone, waiting at most `ms`: what it
 * reads stays queued, never taken (a close with messages read, B15). */
void gzp_net_test_io(gzp_net_t *n, int ms);
#endif

#endif

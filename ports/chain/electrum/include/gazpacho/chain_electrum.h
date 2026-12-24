/*
 * The Electrum-protocol backend: a gz_chain that asks one server speaking the
 * Electrum protocol (Fulcrum, ElectrumX, electrs) over a TCP or TLS line
 * connection. It implements the same interface as the Esplora backend
 * (chain.h) and can be either side of the comparing backend (chain_multi.h).
 *
 * Every answer is hostile input: each reply is one line of strict JSON, at
 * most the call's size cap long, read within the time limit, and every
 * header it uses is checked for proof of work. What is checked and what is
 * only believed is set out in ports/chain/electrum/README.md.
 */
#ifndef GAZPACHO_CHAIN_ELECTRUM_H
#define GAZPACHO_CHAIN_ELECTRUM_H

#include "gazpacho/chain.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the stream transport -------------------------------------------------- */

typedef enum gz_stream_result {
  GZ_STREAM_OK = 0,
  GZ_STREAM_E_CONNECT = 1, /* name lookup, connection, proxy or TLS failed */
  GZ_STREAM_E_TIMEOUT = 2, /* the time limit passed with nothing done */
  GZ_STREAM_E_CLOSED = 3,  /* the other side closed the connection */
  GZ_STREAM_E_FAILED = 4,  /* anything else */
  /* TLS: the server's certificate was refused, before anything was sent:
   * with a pin, its public key is not the pinned one; without, it is not
   * valid for the host name under the trust store. */
  GZ_STREAM_E_CERT = 5
} gz_stream_result;

/* Where a connection goes and how the server proves who it is. */
typedef struct gz_stream_target {
  const char *host; /* canonical form (gz_host_normalise) */
  uint16_t port;
  bool tls;
  /* With TLS: the SHA-256 of the server's public key (its certificate's
   * SubjectPublicKeyInfo, DER) that the person confirmed. When set, the key
   * must be exactly this one, and the certificate authority and the name are
   * not consulted (an Electrum server's certificate is usually its own);
   * a server showing any other key is refused, even with a certificate a
   * public authority signed. When not set, the certificate must be valid
   * for the host name under the trust store. */
  bool pinned;
  uint8_t pin[GZ_HASH_LEN];
} gz_stream_target;

/*
 * The byte stream the backend does all its outside effects through. Tests
 * replace it with a scripted fake server; programs use the libcurl one below.
 *
 * open: connects to the target within timeout_ms, with TLS if to->tls and
 *   the certificate rule of gz_stream_target. On GZ_STREAM_OK *conn is a
 *   handle for the other calls. On GZ_STREAM_E_CERT nothing was sent. On
 *   GZ_STREAM_OK with TLS, and on GZ_STREAM_E_CERT, if the server's public
 *   key could be read, its SHA-256 is in seen_key and *seen is true (to
 *   show the person, who may confirm it as the pin).
 * write: sends all `len` bytes within timeout_ms, or fails.
 * read: waits at most timeout_ms for bytes, then writes between 1 and `cap`
 *   of them to buf and sets *got. GZ_STREAM_E_TIMEOUT if none came,
 *   GZ_STREAM_E_CLOSED at the end of the stream.
 * close: ends the connection and frees the handle.
 * now_ms: a clock that never goes backwards. sleep_ms: waits.
 *
 * The struct is copied by the backend; `ctx` must outlive every backend that
 * uses it.
 */
typedef struct gz_stream {
  void *ctx;
  gz_stream_result (*open)(void *ctx, const gz_stream_target *to, uint32_t timeout_ms, void **conn,
                           uint8_t seen_key[GZ_HASH_LEN], bool *seen);
  gz_stream_result (*write)(void *ctx, void *conn, const uint8_t *data, size_t len,
                            uint32_t timeout_ms);
  gz_stream_result (*read)(void *ctx, void *conn, uint8_t *buf, size_t cap, size_t *got,
                           uint32_t timeout_ms);
  void (*close)(void *ctx, void *conn);
  uint64_t (*now_ms)(void *ctx);
  void (*sleep_ms)(void *ctx, uint32_t ms);
} gz_stream;

/* ---- the backend ------------------------------------------------------------ */

/* Longest reply line accepted at all (the size of the receive buffer). */
#define GZ_ELECTRUM_MAX_REPLY_BYTES (1u << 20)
/* Most entries read from one list (unspent outputs, history). */
#define GZ_ELECTRUM_MAX_ITEMS 1000u
/* Most history entries whose transactions are fetched to find a spender. */
#define GZ_ELECTRUM_MAX_SPEND_SCAN 200u
/* Most outputs of a transaction looked at to find its height. */
#define GZ_ELECTRUM_MAX_OUTPUTS_TRIED 8u
/* Most scripts kept subscribed (and resubscribed after a reconnection). */
#define GZ_ELECTRUM_MAX_SUBSCRIPTIONS 4096u
/* Most headers held in memory (from the checkpoint, up or down). About 36
 * bytes each. */
#define GZ_ELECTRUM_MAX_HELD_HEADERS 600000u
/* The fee targets asked for, in blocks (blockchain.estimatefee). */
#define GZ_ELECTRUM_FEE_TARGETS {1, 2, 3, 6, 12, 24, 144, 504, 1008}

typedef struct gz_electrum_config {
  /* The server's host name, put into canonical form by gz_host_normalise
   * and refused if it has none. Copied. */
  const char *host;
  uint16_t port; /* 1..65535 */
  /* TLS. Must be true unless the host is this machine (localhost,
   * 127.0.0.1, [::1]), the same rule as the Esplora backend's https: plain
   * TCP only when the person set it for a server of their own here. An
   * onion host is reached only through the stream's proxy, and with TLS. */
  bool tls;
  /* The server's certificate. cert_pinned: the SHA-256 of its public key
   * (SubjectPublicKeyInfo, DER) that the person confirmed; any other key is
   * refused, a changed certificate included, until the person confirms the
   * new one. Not pinned: the certificate must be valid for the host name
   * under the trust store. Either way a refused certificate ends the call
   * with GZ_CHAIN_BAD_PROOF before anything is sent, and
   * gz_electrum_get_state reports the key the server showed. */
  bool cert_pinned;
  uint8_t cert_pin[GZ_HASH_LEN];
  /* Optional, as gz_esplora_config.operator_id: who runs this server.
   * Canonical form only. NULL: derived from the host. Copied. */
  const char *operator_id;
  /* The network the server must be on. Required: every header the backend
   * uses is checked against this network's proof-of-work limit. On mainnet
   * the backend reads but refuses to broadcast (GZ_CHAIN_INVALID_ARG,
   * nothing sent). */
  gz_network network;
  /* Limit for each single request: the reply must be complete by then. */
  uint32_t timeout_ms;
  /* Tries per request, counting the first. Retries happen, on a new
   * connection, when the server could not be reached, closed the connection
   * or did not answer in time. A broadcast is never sent twice. */
  uint32_t max_attempts;
  /* Wait before the second try; doubles for each later try, up to 30 s. */
  uint32_t backoff_ms;
  /* Least time between the starts of two requests to this server. */
  uint32_t min_interval_ms;
  /* Longest reply line accepted, up to GZ_ELECTRUM_MAX_REPLY_BYTES. Most
   * calls use a much smaller cap of their own. A transaction too long for
   * this is fetched with a buffer of its own for that request only. */
  size_t max_response_bytes;
  /* Most scripts kept subscribed, 1..GZ_ELECTRUM_MAX_SUBSCRIPTIONS. Scripts
   * asked about beyond this are never subscribed: each ask polls them
   * (history and unspent outputs, every coin checked as for the others), and
   * no change hint ever names them, so how soon a change to one is seen is
   * the caller's polling interval. gz_electrum_get_state counts them. */
  size_t max_subscriptions;
  /* The block the held header chain starts from. Every header the backend
   * believes (the tip, a confirmation's block) must link to it through
   * headers that each meet their proof of work, and a server whose chain
   * leaves it below the checkpoint, or that offers a branch with no more
   * work than the one held, gets no answer believed (GZ_CHAIN_BAD_PROOF).
   * Not set: the network's genesis block. */
  bool has_checkpoint;
  uint32_t checkpoint_height;
  uint8_t checkpoint_hash[GZ_HASH_LEN]; /* the block hash, internal byte order */
} gz_electrum_config;

/* Fills the defaults: 15 s timeout, 3 attempts, 500 ms first backoff, 100 ms
 * between requests, 512 KiB reply cap, 1024 subscriptions, TLS on, no pin, no
 * checkpoint. host, port, operator_id and network are left empty. */
void gz_electrum_config_default(gz_electrum_config *cfg);

/*
 * Creates the backend. `net` is copied; its ctx must outlive the backend.
 * Returns GZ_CHAIN_INVALID_ARG for a bad configuration, GZ_CHAIN_NO_MEMORY,
 * or GZ_CHAIN_OK with *out ready. Free with gz_chain_destroy. Creating sends
 * nothing; the first call connects and negotiates the protocol version.
 */
gz_chain_result gz_electrum_create(const gz_electrum_config *cfg, const gz_stream *net,
                                   gz_chain *out);

/* What a backend made by gz_electrum_create knows about its server. */
typedef struct gz_electrum_state {
  bool connected;
  uint32_t connections;   /* connections opened so far */
  uint32_t protocol_minor; /* negotiated version 1.<minor>; 0 before the first */
  char server_software[64]; /* printable ASCII as the server named itself */
  bool package_relay;     /* the server offers blockchain.transaction.broadcast_package */
  size_t subscriptions;   /* scripts subscribed */
  /* scripts whose status changed (by notification or on resubscription)
   * since gz_electrum_take_changes was last called */
  size_t changed;
  uint32_t notified_height; /* last tip height the server announced; 0 if none */
  /* asks answered by polling because the subscription table was full */
  uint64_t polled;
  /* the held header chain: heights held_base..held_top */
  uint32_t held_base, held_top;
  /* cert_refused: the last connection attempt's certificate was refused.
   * cert_seen_known: cert_seen holds the SHA-256 of the public key the server
   * showed on that attempt (refused, or accepted over TLS), to show the
   * person and to pin on first use */
  bool cert_refused;
  bool cert_seen_known;
  uint8_t cert_seen[GZ_HASH_LEN];
} gz_electrum_state;

/* False if `c` is not an Electrum backend. */
bool gz_electrum_get_state(const gz_chain *c, gz_electrum_state *out);

/* Writes up to `cap` script hashes (SHA-256 of the scriptPubKey, the order
 * the hash produced) whose server status changed, clears their marks, and
 * returns how many were written. A hint to ask again sooner, never an answer:
 * the answers come from the calls in chain.h. */
size_t gz_electrum_take_changes(const gz_chain *c, uint8_t (*out)[GZ_HASH_LEN], size_t cap);

/* ---- the libcurl stream transport (stream_curl.c) ---------------------------- */

typedef struct gz_stream_curl_config {
  /* As gz_http_curl_config (chain_http.h): a certificate authority file
   * used INSTEAD of the system's, and a socks5h:// proxy. Copied. */
  const char *ca_file;
  const char *proxy;
} gz_stream_curl_config;

/*
 * The libcurl stream (built only when libcurl is found): libcurl connects
 * (through the proxy if one is set; the proxy environment variables are
 * never used), does the TLS handshake with the certificate and host name
 * verified or the pinned public key matched (gz_stream_target), and then
 * carries bytes (CURLOPT_CONNECT_ONLY). Plain TCP is refused for any host
 * but this machine's three names; an onion host is refused unless a proxy is
 * set (it is never looked up). POSIX only.
 * Returns false if libcurl could not be initialised or the proxy setting is
 * refused (gz_http_proxy_valid).
 */
bool gz_stream_curl_create(gz_stream *out, const gz_stream_curl_config *cfg);
/* From another thread: ends the wait in progress and makes every later
 * call fail at once until called again with `on` false. */
void gz_stream_curl_interrupt(gz_stream *s, bool on);
void gz_stream_curl_destroy(gz_stream *s);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_CHAIN_ELECTRUM_H */

/*
 * The own-node backend: a gz_chain that asks the person's own Bitcoin Core
 * node over its JSON-RPC interface, pruned nodes included. It implements the
 * same interface as the Esplora and Electrum backends (chain.h).
 *
 * The node validates every block itself, so this backend has no second
 * operator to compare with: it is used alone (docs/SLICES.md, "Chain
 * sources", row 2; README.md here, D-ownnode1-1). Its answers are still
 * treated as hostile input, because the address configured may not be the
 * node the person thinks it is: every reply is strict JSON within a size cap
 * and a time limit, every header is hashed and its proof of work checked,
 * and every block is read whole and held to its header's Merkle root before
 * anything in it is believed. What is checked and what is believed is set
 * out in ports/chain/ownnode/README.md.
 *
 * Nothing about the wallet leaves the machine through this backend: scripts
 * and transaction ids go to the node only, and broadcasts go out through the
 * node's own peers.
 */
#ifndef GAZPACHO_CHAIN_OWNNODE_H
#define GAZPACHO_CHAIN_OWNNODE_H

#include "gazpacho/chain.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the RPC transport ------------------------------------------------------ */

typedef enum gz_rpc_io_result {
  GZ_RPC_IO_OK = 0,        /* a complete HTTP answer was received (any status) */
  GZ_RPC_IO_CONNECT = 1,   /* the connection could not be made: nothing was sent */
  GZ_RPC_IO_TIMEOUT = 2,   /* the time limit passed: the request may have been acted on */
  GZ_RPC_IO_TOO_LARGE = 3, /* the body is longer than the caller's buffer */
  GZ_RPC_IO_FAILED = 4     /* anything else: the request may have been acted on */
} gz_rpc_io_result;

/* Where the node listens. Exactly one of `host` (with `port`) and
 * `unix_path` is set. */
typedef struct gz_rpc_target {
  const char *host;      /* canonical form (gz_host_normalise), or NULL */
  uint16_t port;         /* 1..65535 with `host` */
  bool tls;              /* https: a TLS front the person put before the node */
  const char *unix_path; /* a Unix socket that carries the node's HTTP, or NULL */
} gz_rpc_target;

/*
 * The transport the backend does all its outside effects through. Tests
 * replace it with a scripted fake node; programs use the libcurl one below.
 *
 * post: sends one HTTP POST of `body` (application/json) to the target with
 *   the header "Authorization: <authorization>", waits at most timeout_ms
 *   for the whole answer, and writes its body to buf (at most `cap` bytes:
 *   a longer body is GZ_RPC_IO_TOO_LARGE, never cut short) and its status to
 *   *status. Must not follow redirects, use any proxy, or write the
 *   authorization anywhere.
 * now_ms: a clock that never goes backwards. sleep_ms: waits.
 *
 * The struct is copied by the backend; `ctx` must outlive every backend that
 * uses it.
 */
typedef struct gz_rpc_transport {
  void *ctx;
  gz_rpc_io_result (*post)(void *ctx, const gz_rpc_target *target, const char *authorization,
                           const uint8_t *body, size_t body_len, uint8_t *buf, size_t cap,
                           size_t *got, long *status, uint32_t timeout_ms);
  uint64_t (*now_ms)(void *ctx);
  void (*sleep_ms)(void *ctx, uint32_t ms);
} gz_rpc_transport;

/* ---- the backend ------------------------------------------------------------- */

/* The oldest node version accepted: 28.0 (JSON-RPC 2.0 replies, and
 * submitpackage on every network). Older nodes are refused at connection
 * (GZ_CHAIN_UNSUPPORTED). */
#define GZ_OWNNODE_MIN_VERSION 280000
/* Longest reply accepted for anything but a whole block or a transaction. */
#define GZ_OWNNODE_MAX_REPLY_BYTES (1u << 20)
/* A whole block, as hex, with room for the reply's own few bytes. */
#define GZ_OWNNODE_BLOCK_REPLY_BYTES (2u * GZ_TX_CONSENSUS_MAX_BYTES + 256u)
/* Most unspent outputs read from one scan, and most mempool transactions
 * looked at for one script. */
#define GZ_OWNNODE_MAX_ITEMS 1000u
/* Most blocks one call may read when it must search the chain. */
#define GZ_OWNNODE_MAX_SCAN 1000000u
/* The fee targets asked for, in blocks (estimatesmartfee). */
#define GZ_OWNNODE_FEE_TARGETS {1, 2, 3, 6, 12, 24, 144, 504, 1008}
/* The words of the result a node gives when it has no package call. */
#define GZ_OWNNODE_NO_PACKAGE "package relay unavailable: the node does not offer submitpackage"

typedef struct gz_ownnode_config {
  /* Where the node listens: `host` and `port`, or `unix_path`.
   * The host is put into canonical form by gz_host_normalise. It must be
   * this machine (localhost, 127.0.0.1, [::1]) unless `allow_remote` is set.
   * NULL host and NULL unix_path: 127.0.0.1 and the network's default RPC
   * port (signet 38332, testnet3 18332, testnet4 48332, regtest 18443).
   * Copied. */
  const char *host;
  uint16_t port; /* 0: the network's default */
  const char *unix_path; /* at most 107 bytes; copied */
  /* A host other than this machine's three names is refused unless this is
   * set: the person must ask for a remote node explicitly. */
  bool allow_remote;
  /* https to a TLS front the person put before the node. Off by default
   * (Bitcoin Core itself speaks plain HTTP). */
  bool tls;
  /* The credential, never logged, echoed or written anywhere by the backend.
   * Either `cookie_path` (the node's .cookie file, read at connection and
   * again when the node refuses it, as the node writes a new one each time
   * it starts) or `rpc_user` with `rpc_password` (rpcauth). Copied; the copy
   * is wiped when the backend is destroyed. */
  const char *cookie_path;
  const char *rpc_user;
  const char *rpc_password;
  /* Optional, with cookie_path: reads the cookie under the caller's rules
   * (the program's: gz_source_read_credential, its folders included), at
   * connection and at every read again after a refusal; writes the line
   * (no line end) to out[0..cap) and its length to *len, false if refused.
   * The function and its context are kept: the context must outlive the
   * backend. NULL: the backend's own checked read (opened with O_NOFOLLOW
   * and O_CLOEXEC, a regular file of the user the program runs as, closed
   * to others, at most 512 bytes, read from the descriptor checked; one
   * printable line with a ':'). Never a read that follows a link. */
  bool (*read_cookie)(void *ctx, char *out, size_t cap, size_t *len);
  void *read_cookie_ctx;
  /* Optional: who runs the node, as gz_esplora_config.operator_id. NULL:
   * "this-machine" for a local node, else derived from the host. */
  const char *operator_id;
  /* The network the node must be on. Required. A node on the main network
   * is refused at connection (GZ_CHAIN_WRONG_NETWORK), whatever this says,
   * and so is a node whose chain is not this one. */
  gz_network network;
  /* The lowest height whose history the caller may ask about (the wallet's
   * birthday). A search for a transaction or a spend reads no block below it,
   * and a transaction not found at or above it is "unknown". When it is
   * below the node's prune height, an answer that needs a block the node no
   * longer has is GZ_CHAIN_NEEDS_OTHER_SOURCE. */
  uint32_t history_floor;
  /* Most blocks one search may read (1..GZ_OWNNODE_MAX_SCAN). A search
   * whose range from history_floor to the tip is longer than this answers
   * GZ_CHAIN_NEEDS_OTHER_SOURCE when it would otherwise say "not found";
   * a node with -txindex finds transactions without searching. */
  uint32_t max_scan_blocks;
  /* Whole blocks kept in memory, read and checked once (1..1024). */
  uint32_t block_cache;
  /* Most mempool transactions looked at for script_outputs and
   * script_history (0..GZ_OWNNODE_MAX_ITEMS); a larger mempool is
   * GZ_CHAIN_TOO_LARGE. 0: unconfirmed outputs are not looked for. */
  uint32_t max_mempool_txs;
  /* The highest fee rate a broadcast or a package may pay, in sat/kvB,
   * passed to the node as maxfeerate (1..GZ_FEE_MAX_SAT_PER_KVB). The port's
   * calls carry no ceiling of their own (D-ownnode1-5). */
  uint64_t max_fee_rate_sat_per_kvb;
  /* Limit for each request; scantxoutset gets scan_timeout_ms. */
  uint32_t timeout_ms;
  uint32_t scan_timeout_ms;
  /* Tries per request, counting the first. Retries only when the connection
   * could not be made (nothing was sent), or after a time-out for a request
   * that changes nothing; a broadcast is never sent twice. */
  uint32_t max_attempts;
  uint32_t backoff_ms; /* before the second try; doubles, up to 30 s */
} gz_ownnode_config;

/* Fills the defaults: 30 s timeout, 300 s for a UTXO scan, 3 attempts,
 * 500 ms backoff, history_floor 0, 4320 blocks a search (30 days), 32
 * blocks cached, 1000 mempool transactions, a fee ceiling of 1000 sat/vB.
 * Everything else empty. */
void gz_ownnode_config_default(gz_ownnode_config *cfg);

/*
 * Creates the backend. `rpc` is copied; its ctx must outlive the backend.
 * GZ_CHAIN_INVALID_ARG for a bad configuration (nothing is sent), else
 * GZ_CHAIN_NO_MEMORY or GZ_CHAIN_OK. Creating sends nothing; the first call
 * connects: it reads the credential, asks the node's version, its chain and
 * its block 0, and refuses a node on the main network or another chain.
 */
gz_chain_result gz_ownnode_create(const gz_ownnode_config *cfg, const gz_rpc_transport *rpc,
                                  gz_chain *out);

/* Why the last call did not answer, beyond its result code. */
typedef enum gz_ownnode_why {
  GZ_OWNNODE_WHY_NONE = 0,
  GZ_OWNNODE_WHY_PRUNED = 1,        /* the block needed is below the prune height */
  GZ_OWNNODE_WHY_SCAN_LIMIT = 2,    /* the search range is longer than max_scan_blocks */
  GZ_OWNNODE_WHY_NO_INDEX = 3,      /* the node keeps no index this call needs */
  GZ_OWNNODE_WHY_AUTH = 4,          /* the node refused the credential */
  GZ_OWNNODE_WHY_CREDENTIAL = 5,    /* the credential could not be read */
  GZ_OWNNODE_WHY_SYNCING = 6,       /* the node is still in its initial block download */
  GZ_OWNNODE_WHY_MAINNET = 7,       /* the node is on the main network */
  GZ_OWNNODE_WHY_CHAIN = 8,         /* the node is on another chain than the one configured */
  GZ_OWNNODE_WHY_OLD_NODE = 9,      /* the node is older than GZ_OWNNODE_MIN_VERSION */
  GZ_OWNNODE_WHY_NOT_ALLOWED = 10,  /* the node refused the method (rpcwhitelist) */
  GZ_OWNNODE_WHY_BUSY = 11,         /* another UTXO scan is running on the node */
  GZ_OWNNODE_WHY_MOVING = 12        /* the chain changed during every try of the call: ask again */
} gz_ownnode_why;

/* What a backend made by gz_ownnode_create knows about its node. */
typedef struct gz_ownnode_state {
  bool connected;
  uint32_t node_version;  /* e.g. 290200 */
  bool pruned;
  uint32_t prune_height;  /* the lowest height whose block the node still has */
  bool txindex;           /* at the last call: the node had -txindex, synced and holding every block up to
                           * that call's tip. Read again at each call (false while the index is built, on a
                           * node loaded from a UTXO snapshot, or after a miss the index did not answer). */
  uint32_t tip_height;    /* the tip seen last */
  uint32_t reorgs;        /* times the tip seen last was found off the active chain */
  uint32_t requests;      /* requests sent */
  uint32_t blocks_read;   /* whole blocks fetched and checked */
  gz_ownnode_why why;     /* for the last call */
  /* The node's own words for its last refusal, printable ASCII. Never
   * holds the credential. */
  char reason[GZ_REASON_MAX];
} gz_ownnode_state;

/* False if `c` is not an own-node backend. */
bool gz_ownnode_get_state(const gz_chain *c, gz_ownnode_state *out);

/* ---- the libcurl transport (rpc_curl.c) -------------------------------------- */

typedef struct gz_rpc_curl_config {
  /* Optional: a certificate authority file used INSTEAD of the system's,
   * for a TLS front with a private certificate. Copied. */
  const char *ca_file;
} gz_rpc_curl_config;

/*
 * The libcurl transport (built only when libcurl is found): HTTP to the
 * node, over TCP or a Unix socket; https with the certificate and host name
 * verified. No proxy is ever used (the node is the person's own; the proxy
 * environment variables are ignored), redirects are not followed, the body
 * is counted as it arrives. POSIX only. False if libcurl could not be
 * initialised.
 */
bool gz_rpc_curl_create(gz_rpc_transport *out, const gz_rpc_curl_config *cfg);
void gz_rpc_curl_destroy(gz_rpc_transport *t);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_CHAIN_OWNNODE_H */

/*
 * The chain worker and the watch loop (plan items P7 and S8).
 *
 * A gz_chain blocks: every call may wait on the network for the backend's
 * time limits and retries. The program's one loop must never wait on the
 * network. So one thread, the chain worker, owns the gz_chain and does all
 * chain I/O. The loop talks to it only through two bounded queues and one
 * descriptor:
 *
 *   loop  --requests-->  worker      set a watch, drop one, release one,
 *                                    broadcast
 *   loop  <--events----  worker      gz_chainw_take, when gz_chainw_fd is
 *                                    readable
 *
 * Nothing the loop calls here ever waits on the network, on the worker, or
 * on a full queue: a call that cannot be queued is refused and says so.
 *
 * What the worker does with a watch, which events it sends and in which
 * order, what a chain server can and cannot make it report, and what it
 * tells a server about the user: docs/notes/chain-port.md, sections 16 to 21.
 *
 * This header includes no core header. The program converts events to the
 * core's GZ_CHAIN_* events (docs/notes/chain-port.md section 22).
 */
#ifndef GAZPACHO_CHAIN_WATCH_H
#define GAZPACHO_CHAIN_WATCH_H

#include "gazpacho/chain.h"
#include "gazpacho/chain_multi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Most watches a worker can be configured to hold. */
#define GZ_CHAINW_WATCHES_LIMIT 1024
/* Most broadcasts waiting for their final result at one time. */
#define GZ_CHAINW_MAX_BROADCASTS 16
/* A verified spend from one source (GZ_CHAINW_SPEND_ONE_SOURCE) that is still reported and still not agreed is
 * told again this often (ten minutes: about one block, the pace at which an agreed breach's penalties are sent
 * again, at each tip), never more often. */
#define GZ_CHAINW_ONE_SOURCE_AGAIN_MS 600000u
/* Coin lookups (gz_chainw_coin) accepted and not yet answered, at most. */
#define GZ_CHAINW_MAX_COINS 8
/* The longest output script a coin answer carries (P2TR: 34 bytes). */
#define GZ_CHAINW_COIN_SCRIPT_MAX 34
/* Longest refusal text kept in an event, including the terminating zero. */
#define GZ_CHAINW_REASON_MAX 128
/* The deepest burial a watch can ask for (the most headers a confirmation
 * check follows). */
#define GZ_CHAINW_MAX_DEPTH GZ_CONFIRM_MAX_DEPTH

/* ---- events ------------------------------------------------------------- */

typedef enum gz_chainw_kind {
  /* The best block changed. `height`, `block_hash`, `block_time`. The first event about
   * the chain in a generation is the tip. A broadcast outcome or a SOURCES
   * event can come before it: a broadcast waits for nothing, and servers can
   * be down from the start. */
  GZ_CHAINW_TIP = 1,
  /* A watched transaction is in the best chain. `txid`, `height`,
   * `block_hash`, `confirmations` (1 or more), `buried` (confirmations have
   * reached the watch's depth), `reorg` (the count is lower than the one
   * reported before). Sent when the transaction is first seen confirmed,
   * then each time the count, cut at the watch's depth, changes. */
  GZ_CHAINW_TX_CONFIRMED = 2,
  /* A confirmation reported earlier was undone: the transaction's block left
   * the best chain. `txid`; `in_mempool` says whether servers still show the
   * transaction unconfirmed. */
  GZ_CHAINW_TX_UNCONFIRMED = 3,
  /* A watched outpoint is spent. `outpoint_txid`, `outpoint_vout`; `txid` is
   * the spending transaction and `vin` its input; `confirmations` is 0 while
   * the spender is unconfirmed, else as for TX_CONFIRMED with `height`,
   * `block_hash` and `buried`. `replaced`: a different spender from the one
   * reported before. `reorg`: the spender reported before was confirmed and
   * is no longer, or its count went down. Always a spend the sources agree
   * on (or an accepted or proving source's): a lone server's report is
   * GZ_CHAINW_SPEND_ONE_SOURCE, never this. */
  GZ_CHAINW_OUTPOINT_SPENT = 4,
  /* The outcome of a broadcast: `broadcast`. */
  GZ_CHAINW_BROADCAST = 5,
  /* What the chain servers are worth right now changed: `sources`.
   * GZ_CHAIN_OK: they answer and agree. Anything else: nothing is reported
   * from them until it is GZ_CHAIN_OK again (lag, disagreement, no quorum,
   * unreachable, wrong network, a failed proof, a malformed answer). */
  GZ_CHAINW_SOURCES = 6,
  /* A watched transaction was seen unconfirmed for the first time. `txid`. */
  GZ_CHAINW_TX_MEMPOOL = 7,
  /* A watched transaction reported in the mempool is no longer known to the
   * servers and is not confirmed. `txid`. */
  GZ_CHAINW_TX_EVICTED = 8,
  /* A spend reported earlier is gone and nothing else spends the outpoint:
   * `outpoint_txid`, `outpoint_vout`; `txid` is the spender that left;
   * `reorg` says it had been confirmed. */
  GZ_CHAINW_OUTPOINT_UNSPENT = 9,
  /* Blocks left the best chain. `height` is the lowest height whose block
   * changed, `disconnected` how many blocks were removed. Sent before the
   * new tip and before what the reorganisation did to each watch. */
  GZ_CHAINW_REORG = 10,
  /* Only with `report_synced`: a watch set (or set again) has had its first
   * answer, for the tip last reported, and what that answer found was told
   * just before. `outpoint_watch` says which watch: `txid`, or
   * `outpoint_txid` and `outpoint_vout`. Step P4.5. */
  GZ_CHAINW_SYNCED = 11,
  /* Only with `report_synced`: every watch held has had its answer for the
   * tip last reported (`height`), and what the answers found was told
   * before. Once per tip, after the first pass that answered all of them.
   * Step P4.5 (integration B12). */
  GZ_CHAINW_TIP_SYNCED = 12,
  /* Only with `report_synced`: a watch that no pass can answer (`sources`:
   * GZ_CHAIN_TOO_LARGE, a confirmation more than `max_link` below the tip).
   * Told once, as that watch's answer, which TIP_SYNCED then counts; the
   * watch is not asked about again until it is set again, so that it holds
   * back neither TIP_SYNCED nor the sources of every other watch.
   * `outpoint_watch` says which watch, as for SYNCED. Step P4.5 (review B of
   * PR 56, second confirmation, G-1). */
  GZ_CHAINW_WATCH_FAILED = 13,
  /* Only with `report_synced`: a watch whose answer has been put off for
   * GZ_CHAINW_DEFER_PASSES passes in a row (a confirmation still being
   * linked to the checked chain, a spender gone between two questions, or
   * an answer too large to fetch: `sources` GZ_CHAIN_TOO_LARGE, else OK).
   * Told once; TIP_SYNCED then no longer waits for it. The watch is still
   * asked at every pass, and its SYNCED follows its answer when it comes.
   * `outpoint_watch` says which watch, as for SYNCED. Step P4.5 (review B of
   * PR 56, third confirmation). */
  GZ_CHAINW_WATCH_PENDING = 14,
  /* The answer to one gz_chainw_coin: `coin` (review of #404: discovery's
   * coin checks, asked of the worker instead of on the loop). Exactly one
   * follows each accepted call, unless gz_chainw_reset or gz_chainw_free
   * comes first. */
  GZ_CHAINW_COIN = 15,
  /* ONE server reports a spend of a watched outpoint that the sources do not
   * settle (fix round 3, D-chainwire-17): `outpoint_txid`, `outpoint_vout`,
   * `txid` the spender and `vin` its input, `confirmations` always 0. The
   * comparing backend fetched the spender and the spent transaction from that
   * server and the configured verifier checked the spender's signature
   * against the watched output (gz_multi_config.verify_spend). It changes
   * nothing the watch has told: no OUTPOINT_SPENT, no depth, no "unspent",
   * and a spender the sources agree on later is told as ever. Each distinct
   * verified spender is told when first seen (several may come: double-spends
   * of each other, of which one at most can confirm) and, while it is still
   * reported and the sources still do not agree, again every
   * GZ_CHAINW_ONE_SOURCE_AGAIN_MS (so that its answer is sent again); one
   * that stops being reported is forgotten, and told again if it comes back.
   * Never stored. */
  GZ_CHAINW_SPEND_ONE_SOURCE = 16
} gz_chainw_kind;

/* Passes in a row with a watch's answer put off before it is told pending. */
#define GZ_CHAINW_DEFER_PASSES 2u

typedef enum gz_chainw_outcome {
  GZ_CHAINW_ACCEPTED = 1,      /* a server took it */
  GZ_CHAINW_ALREADY_KNOWN = 2, /* a server refused it as one it has, and was seen to have it */
  GZ_CHAINW_REJECTED = 3,      /* a server answered and refused it: `reason` */
  GZ_CHAINW_UNREACHABLE = 4,   /* no server gave a usable answer: `detail` says how */
  /* A package only: no configured server has a package endpoint, so the pair
   * was sent to nobody. Final. A parent that pays too little to relay alone
   * (a tree transaction at a zero or 0.1 sat/vB rate with its fee child)
   * cannot be published through these servers at all. */
  GZ_CHAINW_NO_PACKAGE_RELAY = 5
} gz_chainw_outcome;

typedef struct gz_chainw_broadcast_info {
  uint64_t id; /* the caller's own number for this broadcast */
  gz_chainw_outcome outcome;
  /* True: the worker is done with this broadcast. False (only with
   * GZ_CHAINW_UNREACHABLE): it will be tried again, and another event for
   * the same id follows. */
  bool final;
  uint32_t attempts; /* tries so far, counting this one */
  /* A parent and child sent together to a package endpoint. `txid` in the
   * event is the child's and `outcome` speaks for the pair: accepted only if
   * both are in. The two fields below say it for each transaction. */
  bool package;
  uint8_t parent_txid[GZ_HASH_LEN];
  gz_chainw_outcome parent_outcome;
  gz_chainw_outcome child_outcome;
  /* (ALREADY_KNOWN per transaction when the server lists it as already in
   * its mempool. All of this is advice, as for a single transaction.) */
  /* The chain view's own result code for the last try. */
  gz_chain_result detail;
  long server_status; /* HTTP status of the answer that decided, or 0 */
  /* The first refusing server's own words, printable ASCII, zero-terminated.
   * A package: its message about the pair (Bitcoin Core's package_msg). */
  char reason[GZ_CHAINW_REASON_MAX];
  /* A package only: each transaction's own words from the same answer
   * (Bitcoin Core's tx-results error), empty when it gave none. Core 28 to
   * 30 write the pair's message "transaction failed" whenever one of them
   * fails, so only these say why (B0-1 fix round 3, revkp3a M1). */
  char parent_reason[GZ_CHAINW_REASON_MAX];
  char child_reason[GZ_CHAINW_REASON_MAX];
  /* The comparing backend's per-server results, in the order the servers were
   * given to it; server_count is 0 for a single server. For the log only. */
  size_t server_count;
  struct {
    gz_chain_result result;
    bool already_known;
  } servers[GZ_MULTI_MAX_SERVERS];
} gz_chainw_broadcast_info;

/* What one coin lookup found (GZ_CHAINW_COIN). `known`: the output's
 * transaction is confirmed at `height`, the tip read with it is at or above
 * that height, the transaction parsed and has output `vout` with a script of
 * at most GZ_CHAINW_COIN_SCRIPT_MAX bytes, and the outspend answer did not
 * differ between servers; then `spent`, `confirmations` (tip - height + 1),
 * `value` and the script are set. Otherwise only `result` says why: the
 * first chain call that failed, or GZ_CHAIN_OK when the transaction is not
 * confirmed or its output does not qualify. */
typedef struct gz_chainw_coin_info {
  uint64_t id;
  bool known;
  bool spent;
  uint32_t confirmations;
  uint64_t value;
  uint8_t script[GZ_CHAINW_COIN_SCRIPT_MAX];
  size_t script_len;
  gz_chain_result result;
} gz_chainw_coin_info;

typedef struct gz_chainw_event {
  gz_chainw_kind kind;
  uint64_t generation; /* of the gz_chainw_reset this event belongs to */
  /* Every txid is in the byte order the chain hashes it (chain.h). */
  uint8_t txid[GZ_HASH_LEN];
  uint8_t outpoint_txid[GZ_HASH_LEN];
  uint32_t outpoint_vout;
  uint32_t vin;
  uint32_t confirmations;
  uint32_t height;
  uint8_t block_hash[GZ_HASH_LEN];
  uint32_t block_time; /* TIP: the time in that block's header, whose hash and proof of work were checked */
  uint32_t disconnected;
  bool buried;
  bool reorg;
  bool replaced;
  bool in_mempool;
  bool outpoint_watch; /* SYNCED: an outpoint watch, else a transaction watch */
  /* SYNCED, WATCH_FAILED, WATCH_PENDING: the tag of the watch's latest
   * setting (gz_chainw_watch_tx_tagged, gz_chainw_watch_outpoint_tagged), 0
   * if none */
  uint32_t tag;
  gz_chain_result sources;
  gz_chainw_broadcast_info broadcast;
  /* GZ_CHAINW_COIN: the answer; `txid` and `outpoint_vout` name the output */
  gz_chainw_coin_info coin;
} gz_chainw_event;

/* A fixed short name for an event kind or a broadcast outcome, for logs. */
const char *gz_chainw_kind_name(gz_chainw_kind k);
const char *gz_chainw_outcome_name(gz_chainw_outcome o);

/* ---- the worker --------------------------------------------------------- */

typedef struct gz_chainw gz_chainw;

/* Flag for a watch: the transaction named cannot have been broadcast yet, so
 * no chain server may be asked about it. The watch is kept and nothing is
 * sent to any server that names its txid until gz_chainw_release. This is
 * how a member keeps a factory's funding txid to itself until the host has
 * broadcast it (docs/notes/chain-port.md section 9). */
#define GZ_CHAINW_NOT_BEFORE 1u
/* Outputs the guards look at, at most (gz_chainw_guard). */
#define GZ_CHAINW_GUARDED_MAX 4u
/* Between two looks of a guard at one output (D-cwdesign-2). */
#define GZ_CHAINW_LOOK_MS 120000u
/* Copies waiting at one guard. Four outputs' penalties, at most 44 each, are
 * 176. */
#define GZ_CHAINW_COPIES_MAX 256u

/* One server of the guards': a backend of its own, over this server alone,
 * that nobody else calls. `interrupt` as in gz_chainw_config, for this
 * backend only. */
typedef struct gz_chainw_guard_source {
  const gz_chain *chain;
  void (*interrupt)(void *interrupt_ctx, bool on);
  void *interrupt_ctx;
} gz_chainw_guard_source;

typedef struct gz_chainw_config {
  /* Created by the loop thread before gz_chainw_new, used only by the
   * worker, destroyed by the loop thread after gz_chainw_free. The comparing
   * backend over two operators, or one server the user runs. */
  gz_chain *chain;
  /* signet, testnet3 or testnet4. Mainnet is refused. */
  gz_network network;
  /* Time between two looks at the tip and at every unconfirmed watch. */
  uint32_t tip_poll_ms;
  /* Wait after a pass that failed (servers unreachable, disagreeing, lagging),
   * doubled for each failure in a row up to retry_max_ms. */
  uint32_t retry_ms;
  uint32_t retry_max_ms;
  /* Depth of a watch set with depth 0. 1..GZ_CHAINW_MAX_DEPTH. */
  uint32_t burial_depth;
  /* Most watches held. 1..GZ_CHAINW_WATCHES_LIMIT. One more is refused. */
  size_t max_watches;
  /* Requests queued and not yet taken by the worker. One more is refused. */
  size_t max_requests;
  /* Events waiting for the loop. When full the worker waits; it never drops
   * one. At least 2. */
  size_t max_results;
  /* Tries per broadcast while no server can be reached, and the wait before
   * the second try, doubled for each later one up to broadcast_backoff_max_ms. */
  uint32_t broadcast_attempts;
  uint32_t broadcast_backoff_ms;
  uint32_t broadcast_backoff_max_ms;
  /* Block hashes kept below the tip in the normal course, each from a
   * header checked to link to the one before it. At least 4. */
  uint32_t header_window;
  /* Most headers fetched in one pass, forward toward a tip further ahead or
   * down toward an older confirmation; the rest follow in the next passes,
   * so that the checked chain never has a gap. 1..header_window. */
  uint32_t max_catchup;
  /* With `report_synced`: most headers fetched down in one pass to link
   * confirmations below the hashes held, shared by every watch of that pass
   * (0..max_catchup; 0: max_catchup per watch, as before). A watch put off
   * by such a link is told pending (GZ_CHAINW_WATCH_PENDING) in that same
   * pass, so that a deep confirmation, such as a guarded funding read again
   * after a restart, holds back TIP_SYNCED for no other watch: at the
   * servers' pace a link of a hundred headers takes about a minute. */
  uint32_t link_step;
  /* Most block hashes ever kept, which bounds how far below the tip a
   * confirmation can be linked to the checked chain before it counts:
   * header_window..10,000,000. A confirmation further down is not told, and
   * the sources say GZ_CHAIN_TOO_LARGE; with `report_synced`, the watch is
   * told failed instead (GZ_CHAINW_WATCH_FAILED). 32 bytes each, held only while a
   * confirmation that deep is being linked. */
  uint32_t max_link;
  /* Report GZ_CHAINW_SYNCED for each watch once its first answer since it
   * was set (or set again) has been told. Off by default. */
  bool report_synced;
  /* The clock for every wait above: milliseconds, never going backwards.
   * NULL: the system's monotonic clock. */
  uint64_t (*now_ms)(void *clock_ctx);
  void *clock_ctx;
  /* Optional. Called with true to make the chain's transfer or wait in
   * progress end at once and every later one fail at once, and with false to
   * allow them again. Called from the loop thread and from the worker. With
   * the libcurl transport: gz_http_curl_interrupt_hook (chain_http.h), with
   * the gz_http as its context. Without it, a reset or a
   * shutdown waits for the request in progress, up to the backend's limits. */
  void (*interrupt)(void *interrupt_ctx, bool on);
  void *interrupt_ctx;
  /* The guards: one more thread for each server of a set of two or more,
   * which looks at the outputs of gz_chainw_guard every GZ_CHAINW_LOOK_MS and
   * sends what gz_chainw_copy gives it, at its own server alone and whatever
   * the others do. A spend it verified with `verify_spend` (required with
   * guards) is told as GZ_CHAINW_SPEND_ONE_SOURCE: when its server first
   * names it, and then as often as that event's comment says, or, with no
   * tip read for as long, though the servers had agreed. It tells nothing
   * else. n_guards 0..GZ_MULTI_MAX_SERVERS; 0: none, and nothing changes. The
   * array is copied; the chains are used until gz_chainw_free returns.
   * docs/notes/chain-port.md, "The guards". */
  const gz_chainw_guard_source *guards;
  size_t n_guards;
  gz_multi_verify_spend_fn verify_spend;
  void *verify_ctx;
} gz_chainw_config;

/* tip_poll 60 s, retry 5 s to 5 min, burial depth 3, 256 watches, 1,024
 * requests, 4,096 events, 6 broadcast tries from 2 s to 60 s, 288 headers,
 * 144 per pass, links down to 52,560 blocks (a year), the monotonic clock,
 * no interrupt. */
void gz_chainw_config_default(gz_chainw_config *cfg, gz_chain *chain, gz_network network);

/* Starts the worker. NULL on a bad configuration (mainnet, no chain, a limit
 * out of range, max_requests below max_watches + GZ_CHAINW_MAX_BROADCASTS)
 * or if the thread, the queues or the descriptor cannot be made. Sends
 * nothing itself: the first pass of the worker does. */
gz_chainw *gz_chainw_new(const gz_chainw_config *cfg);

/* A descriptor that is readable exactly while events wait. Give it to
 * poll(); never read or write it. */
int gz_chainw_fd(const gz_chainw *w);

/*
 * Return values of the calls below. None of them ever blocks, so any of
 * them can refuse, and the refusal is a result the caller must look at: the
 * compiler warns when it is ignored (GZ_CHAINW_MUST_CHECK).
 *
 * GZ_CHAINW_BUSY on a watch, an unwatch or a release must be retried, from
 * a backlog the caller keeps, or treated as fatal for the incarnation (the
 * rule of contract v2). Some requests are made once only: a release refused
 * and forgotten keeps its watches held back for ever, and a watch refused
 * and forgotten never reports. Size max_requests for the worst burst: at
 * least max_watches + GZ_CHAINW_MAX_BROADCASTS (gz_chainw_new refuses less)
 * plus the releases that can come at once.
 */
#if defined(__GNUC__) || defined(__clang__)
#define GZ_CHAINW_MUST_CHECK __attribute__((warn_unused_result))
#else
#define GZ_CHAINW_MUST_CHECK
#endif
#define GZ_CHAINW_OK 0
/* Refused: the worker already holds max_watches watches, or
 * GZ_CHAINW_MAX_BROADCASTS broadcasts are waiting. Nothing was queued. */
#define GZ_CHAINW_FULL 1
/* Refused: max_requests requests are waiting for the worker. Nothing was
 * queued; ask again when the worker has caught up. */
#define GZ_CHAINW_BUSY 2
/* Refused: a NULL argument, a depth above GZ_CHAINW_MAX_DEPTH, something that
 * is not a transaction, or no memory for a copy. */
#define GZ_CHAINW_INVALID 3

/*
 * Watch a transaction to `depth` confirmations (0: the configured burial
 * depth). Events: GZ_CHAINW_TX_MEMPOOL, TX_EVICTED, TX_CONFIRMED,
 * TX_UNCONFIRMED. Setting a watch that is already set replaces its depth and
 * reports the state found again. `flags`: 0 or GZ_CHAINW_NOT_BEFORE.
 */
GZ_CHAINW_MUST_CHECK int gz_chainw_watch_tx(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t depth,
                       unsigned flags);
/*
 * Watch output `vout` of `txid` for a spend, and the spender to `depth`
 * confirmations. Events: GZ_CHAINW_OUTPOINT_SPENT, OUTPOINT_UNSPENT. With
 * GZ_CHAINW_NOT_BEFORE no server is asked about the outpoint until `txid` is
 * released.
 */
GZ_CHAINW_MUST_CHECK int gz_chainw_watch_outpoint(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                             uint32_t depth, unsigned flags);
/* The same, with a tag (L9 of the review of #104): the watch's SYNCED,
 * WATCH_FAILED and WATCH_PENDING events carry `tag` until it is set again.
 * One request, as for an untagged watch (review A of #132, L1: a tag sent as
 * a request of its own doubled every start's requests and filled small
 * queues). A tag of 0 is no tag. */
GZ_CHAINW_MUST_CHECK int gz_chainw_watch_tx_tagged(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t depth,
                                                   unsigned flags, uint32_t tag);
GZ_CHAINW_MUST_CHECK int gz_chainw_watch_outpoint_tagged(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN],
                                                         uint32_t vout, uint32_t depth, unsigned flags,
                                                         uint32_t tag);

/* Drop a watch. No event follows for it, except those already queued.
 * Dropping a watch that is not set is not an error. */
GZ_CHAINW_MUST_CHECK int gz_chainw_unwatch_tx(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN]);
GZ_CHAINW_MUST_CHECK int gz_chainw_unwatch_outpoint(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t vout);
/*
 * A channel's funding output, whose revoked spend must be answered in time:
 * from now on each guard (gz_chainw_config.guards) looks at it. Beside the
 * watch, not instead of it, and it takes effect in this call: it is no
 * request, so neither a full queue nor what the worker is waiting for holds
 * it up. Call it when the program decides to watch, however late the watch
 * itself is accepted. Again for the same output: a spend found is told
 * again. `held`: as GZ_CHAINW_NOT_BEFORE, for the guards. GZ_CHAINW_OK, also
 * without guards; GZ_CHAINW_FULL: GZ_CHAINW_GUARDED_MAX are looked at (also
 * counted, gz_chainw_stats.unguarded): ask again after a gz_chainw_unguard.
 */
GZ_CHAINW_MUST_CHECK int gz_chainw_guard(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t vout, bool held);
/* No guard looks at it any more, from this call on. */
GZ_CHAINW_MUST_CHECK int gz_chainw_unguard(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t vout);
/* `txid` can have been broadcast: after `delay_ms` more, every watch held
 * back for it (the transaction watch and the watches on its outputs) is
 * looked at like any other. */
GZ_CHAINW_MUST_CHECK int gz_chainw_release(gz_chainw *w, const uint8_t txid[GZ_HASH_LEN], uint32_t delay_ms);

/*
 * Broadcast a transaction (copied). `id` comes back in every
 * GZ_CHAINW_BROADCAST event for it. Exactly one final event follows each
 * accepted call, whatever happens, unless gz_chainw_reset or gz_chainw_free
 * comes first. While no server can be reached the worker tries again with
 * growing waits and says so once (an event that is not final). A refusal is
 * final at once: the worker does not argue with a server.
 */
GZ_CHAINW_MUST_CHECK int gz_chainw_broadcast(gz_chainw *w, uint64_t id, const uint8_t *raw, size_t len);
/* The same for a parent and its child, sent together as one package (the
 * only way a parent below the relay fee gets in). The pair goes to every
 * server that has a package endpoint. If none has one the final event says
 * GZ_CHAINW_NO_PACKAGE_RELAY: the worker never falls back to sending the two
 * one after the other, because a parent that needs its child would be
 * refused and the failure would look like something else. */
GZ_CHAINW_MUST_CHECK int gz_chainw_broadcast_package(gz_chainw *w, uint64_t id, const uint8_t *parent,
                                size_t parent_len, const uint8_t *child, size_t child_len);

/* What became of one gz_chainw_copy, over the guards. */
typedef struct gz_chainw_copy_info {
  size_t held;    /* guards that will send it */
  size_t evicted; /* guards whose full queue let another go for it */
  size_t refused; /* guards whose full queue kept the others */
  bool answers;   /* it spends a spender of a guarded output that a server showed: a penalty */
} gz_chainw_copy_info;

/*
 * Gives each guard a copy of a transaction that goes, or is to go, to
 * gz_chainw_broadcast: call it when the program decides to send, not when the
 * worker has room. Advice to nobody: no event follows, and the broadcast's
 * own result says what it always did. A guard sends it once, or up to
 * broadcast_attempts times with the same growing waits while its server gives
 * no usable answer; a refusal ends it. One already waiting there (the same
 * txid) is not queued twice, but has all its tries again.
 *
 * At GZ_CHAINW_COPIES_MAX waiting, what answers a breach wins: first a
 * transaction that spends the spender this guard's own server names for a
 * guarded output, then one that spends a spender any server showed, then the
 * rest. The newest of the least leaves, or the newcomer is refused. That
 * server then has it only from the worker, if the program handed it over
 * (gz_chainw_broadcast): keep it from the worker only when `held` counts
 * every configured server. A guard sends in the same order.
 *
 * GZ_CHAINW_OK (*out says the rest; without guards all 0), or
 * GZ_CHAINW_INVALID: no transaction, or no memory.
 */
GZ_CHAINW_MUST_CHECK int gz_chainw_copy(gz_chainw *w, const uint8_t *raw, size_t len, gz_chainw_copy_info *out);

/*
 * Look up output `vout` of `txid` once (review of #404): the worker asks its
 * chain for the transaction's status, the tip, the raw transaction and the
 * output's spend, in that order, and answers with one GZ_CHAINW_COIN event
 * carrying `id`. The loop never waits for it. Lookups run one at a time,
 * oldest first, one chain call per step: a step whenever the watch engine
 * has nothing due, and one after every engine pass even when it has (a
 * server slower than tip_poll_ms leaves the engine always due). So a lookup
 * holds back the watches by at most one chain call, and an always-busy
 * engine never starves a lookup. GZ_CHAINW_FULL: GZ_CHAINW_MAX_COINS lookups are
 * waiting for their answer; nothing was queued. Unlike a watch, a refused
 * lookup may simply be asked again later.
 */
GZ_CHAINW_MUST_CHECK int gz_chainw_coin(gz_chainw *w, uint64_t id, const uint8_t txid[GZ_HASH_LEN], uint32_t vout);

/* 1 and *out (an event of the current generation), or 0 when none waits.
 * Makes room for a worker that is waiting to add one. */
int gz_chainw_take(gz_chainw *w, gz_chainw_event *out);

/* Forgets every watch, queued request, waiting broadcast and waiting event,
 * and ends the request in progress (if the configuration has `interrupt`).
 * Events of earlier generations are never delivered. Returns the new
 * generation. The first event about the chain in the next generation is the
 * tip. */
uint64_t gz_chainw_reset(gz_chainw *w);

typedef struct gz_chainw_stats {
  uint64_t generation;
  uint64_t passes;      /* passes over the chain finished (any generation) */
  uint64_t events;      /* events queued */
  uint64_t waits;       /* times the worker waited for room in the event queue */
  /* requests the engine refused although the loop side had accepted them:
   * the two counts of watches and broadcasts never differ, so always 0 */
  uint64_t diverged;
  size_t watches;       /* watches set */
  size_t broadcasts;    /* broadcasts without a final event yet */
  size_t coins;         /* coin lookups without an answer yet */
  size_t queued_events; /* waiting for gz_chainw_take */
  size_t queued_requests;
  size_t guards;        /* threads beside the worker, one per server */
  uint64_t unguarded;   /* gz_chainw_guard calls that found no place */
} gz_chainw_stats;
void gz_chainw_stats_get(gz_chainw *w, gz_chainw_stats *out);

/* One guard's work since the worker started. */
typedef struct gz_chainw_guard_stats {
  uint64_t looks;      /* questions about an output */
  uint64_t failed;     /* of them without a usable answer */
  uint64_t unverified; /* spenders named that could not be verified */
  uint64_t told;       /* GZ_CHAINW_SPEND_ONE_SOURCE events */
  uint64_t sent;       /* copies its server took, or had */
  uint64_t rejected;   /* copies it refused */
  uint64_t given_up;   /* copies dropped after broadcast_attempts tries */
  uint64_t evicted;    /* copies that left a full queue for another */
  uint64_t refused;    /* copies a full queue did not take */
  size_t waiting;      /* copies waiting now */
  bool wrong_network;  /* its server is on another network: never asked again */
} gz_chainw_guard_stats;
/* False: there is no guard `i`. */
bool gz_chainw_guard_stats_get(gz_chainw *w, size_t i, gz_chainw_guard_stats *out);

/* Ends the requests in progress (with `interrupt`), stops and joins the
 * worker and the guards, and frees everything. Does not destroy the chain. With `interrupt`
 * this returns within about a second; without, within the backend's limits
 * for one request. `w` may be NULL. */
void gz_chainw_free(gz_chainw *w);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_CHAIN_WATCH_H */

/* SPDX-License-Identifier: MIT */
/* The chain adapter: BROADCAST and WATCH actions out, chain events in, over
 * the chain worker (ports/chain, chain_watch.h; docs/notes/chain-port.md
 * sections 16 to 23).
 *
 * At open, before the loop runs: check that each chain server's block 0 is
 * the configured network's (a mainnet server, or any other network's, is
 * refused) and read the tip, both blocking and bounded by the backends' time
 * limits. Then one worker thread owns every chain call on its client; the
 * loop's own lookups (gzp_chain_show_outputs) use a second client of their
 * own, so no backend or transport is ever called from two threads. The loop gives
 * gzp_chain_fd to poll(), and takes the worker's events with gzp_chain_take,
 * which turns them into the core's GZ_CHAIN_* events. Nothing the loop calls
 * here waits on the network.
 *
 * A refusal by the worker is never ignored (chain_watch.h, M4 of the review
 * of PR 43): BUSY on a watch, and BUSY or FULL on a broadcast, is kept in a
 * backlog and asked again at every turn, in order; a full backlog, a watch
 * set that is full, or a watch the worker calls invalid is fatal for the
 * incarnation (contract v2). With guards (two servers or more) the backlog
 * has three lanes, each in its own order and with its own room: watches,
 * then the answers to a breach, then everything else sent; only the first is
 * fatal when full, and a channel's output is the guards' at once, whatever
 * waits (docs/notes/chain-port.md 18.1, "The program's backlog"). With or
 * without guards, the penalties a tip sends again wait in a last lane behind
 * all of that (THE LAST LANE below). A broadcast of bytes that are not a transaction
 * is answered with a BROADCAST_RESULT REFUSED.
 *
 * A restart from storage calls gzp_chain_restart: the worker forgets every
 * watch, request and event of the old incarnation, and the new node sets its
 * watches again at its start (node.h rule 4). */
#ifndef GZP_PCHAIN_H
#define GZP_PCHAIN_H

#include <stddef.h>
#include <stdint.h>

#include <pthread.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_source.h"
#include "gazpacho/chain_watch.h"
#include "gazpacho/event.h"
#ifdef GZP_HAVE_CURL
#include "gazpacho/chain_http.h"
#include "diag_chain.h"
#endif

#define GZP_MAX_WATCHES 1024   /* GZ_NODE_MAX_WATCHES (1,020: the host's exit engines included, P5) at most; the chain
                                * port's GZ_CHAINW_WATCHES_LIMIT */
#define GZP_CHAIN_SERVERS 4
/* Requests the worker refused as BUSY (or FULL, for a broadcast), kept and
 * asked again. One more is fatal for the incarnation; with guards, one more
 * watch. */
#define GZP_CHAIN_BACKLOG 1024
/* The backlog's lanes, in the order they are asked. Without guards everything
 * but the last lane's is in the first.
 * THE LAST LANE (spec/channel.md 10.3b rule 9; reviews e and f of #427): the
 * penalties the node sends again at a tip for breaches not reported confirmed
 * (GZ_ACTION_BROADCAST with `again`), up to 880 a tip where all others are 176.
 * The node offers each again at every tip, so here, and only here:
 *  - they wait behind every watch, every answer to a breach and everything
 *    else sent, whenever those were asked, in the order the node gave them;
 *  - none is kept twice: one whose bytes wait anywhere in the backlog is not
 *    queued, and one that waits here leaves for its own lane when a report
 *    sends the same bytes (a server shows its breach, or it is confirmed);
 *  - one at a time is with the worker. The worker runs every broadcast it
 *    holds after each watch it asks about, so sixteen of them would put 32
 *    seconds between two watches at a public server's pace;
 *  - no guard has a copy: a guard's queue is for what answers a breach its
 *    server shows, which the node sends at that report, not at a tip;
 *  - full (it holds a whole tip's, pchain.c asserts it), the newcomer is left
 *    out, said (chain-resend-left-out, with its txid), never fatal;
 *  - a change of chain servers (gzp_chain_swap) does not wait for it: what
 *    waits here, and the one the old worker held, go to the new worker in the
 *    same order. Under a flood it is never empty. */
enum { GZP_LANE_WATCH = 0, GZP_LANE_ANSWER, GZP_LANE_SEND, GZP_LANE_AGAIN, GZP_LANES };
/* How soon the loop asks again while the backlog holds something. */
#define GZP_CHAIN_RETRY_MS 50

/* How soon the loop turns again while a swap of sources is ready and waits for the old worker to be idle, or while the
 * servers' minimum fee is awaited. */
#define GZP_CHAIN_SWAP_TURN_MS 200

/* Headers fetched down in one watcher pass to link older confirmations (gz_chainw_config.link_step). */
#define GZP_CHAIN_LINK_STEP 8u

typedef struct gzp_chain_req gzp_chain_req_t;

/* Sizes for tests (a test build's options); 0: the default. */
typedef struct {
    int small;          /* small queues: 16 watches, 32 requests */
    uint32_t watches;   /* the worker's watch set (fewer than the node may ask: FULL) */
    size_t backlog;     /* requests held after BUSY */
} gzp_chain_limits_t;

/* A client's HTTP transport, its trace and its sources' specs, on the heap, so that a client made on one thread
 * can be handed to another by copying it (a source swap, D-chainwire-6). */
typedef struct gzp_chain_net gzp_chain_net_t;
typedef struct gzp_csrc gzp_csrc_t;   /* the sources' status and a swap in progress (csrc.h) */

/* One chain client: the backends of every source and the comparing one,
 * over their transports. A client is used by one thread only: neither the
 * backends (their buffers, their pacing) nor the transports (libcurl
 * handles) may be called from two threads at once. Esplora sources share
 * the HTTP transport; an Electrum or own-node source has its own (links). */
typedef struct {
    gz_chain servers[GZP_CHAIN_SERVERS];
    gz_source_link links[GZP_CHAIN_SERVERS];
    size_t n_servers;
    gz_chain multi;     /* the comparing backend, with two sources or more */
    gz_chain *view;     /* what is asked: multi, or the one source */
    gzp_chain_net_t *net;
} gzp_chain_client_t;

/* The program's chain settings beyond the sources. */
typedef struct {
    /* The folders an own node's credential file may be in (gz_source_check_credentials): --bitcoind-datadir,
     * ~/.bitcoin, the wallet's chain-credentials folder (spec/local-api.md 20.3.1). */
    const char *const *cred_roots;
    size_t n_cred_roots;
    /* Set by gzp_chain_open_sources: the comparing backend asks it whether one source's word may stand
     * (gz_multi_config.accepted; D-chainwire-3, fix round 1). */
    bool (*accepted)(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering, uint32_t absent);
    /* Told the sources that answered on every call that met the full quorum (gz_multi_config.answered). */
    void (*answered)(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering);
    void *accept_ctx;
    /* The limit of one operator accepted for these sources (the store's, or one source on the command line),
     * in force from the first tip read (D-chainwire-4). */
    int accept_one;
    /* How often the sources' status is read (the monitor); 0: the default, 15000. */
    uint32_t monitor_ms;
    /* The own node's history floor (the wallet's birthday height); 0: from block 0. */
    uint32_t history_floor;
} gzp_chain_opts_t;

typedef struct {
    int active;
    gz_network network;
    /* The worker thread's client: from gzp_chain_open on, only the worker
     * calls it (the tip read at open comes before the worker starts). */
    gzp_chain_client_t worker;
    /* The loop thread's client, for its own lookups (gzp_chain_show_outputs):
     * the same servers, its own backends and transport, made at open before
     * the worker starts. Never handed to the worker. */
    gzp_chain_client_t lookup;
    /* One client for each guard of the worker's (gz_chainw_config.guards), over one server each, called by that
     * guard's thread alone. None over a single source. `guard_seen`: their figures as last logged. */
    gzp_chain_client_t *guard_k;
    size_t n_guards;
    gz_chainw_guard_stats guard_seen[GZP_CHAIN_SERVERS];
    uint64_t unguarded_seen;
    gz_chainw *w;
    int have_tip;       /* the last tip told to the node */
    gz_chain_tip tip;
    uint64_t next_id;   /* broadcast ids */
    gzp_chain_req_t *backlog;
    size_t n_backlog;         /* of all lanes: the first lane's requests first, each lane oldest first */
    size_t n_lane[GZP_LANES];
    uint32_t max_watches;     /* the worker's watch set */
    const char *why;          /* the last fatal answer's reason, for the output */
    size_t backlog_cap;       /* GZP_CHAIN_BACKLOG, or a test's */
    uint64_t refusals;  /* BUSY or FULL answers kept in the backlog, ever */
    /* BROADCAST_RESULT events made here (bytes that are not a transaction),
     * waiting for gzp_chain_take */
    uint8_t refused_txids[16][32];
    size_t n_refused;
    /* Packages the worker holds (BROADCAST_PACKAGE), kept for the fallback:
     * where no server has a package endpoint, the two go as two broadcasts. */
    struct {
        uint64_t id;
        uint8_t *txs;
        size_t len, parent_len;
        /* In the fallback: the parent's broadcast id. The child is handed to
         * the worker only once that broadcast's final result is in (review of
         * #130, M-a: the worker runs its jobs by slot, not by age). */
        int fallback;
        uint64_t parent_id;
    } pkgs[GZ_CHAINW_MAX_BROADCASTS];
    size_t n_pkgs;
    /* A package's second result (the child's), waiting for gzp_chain_take. */
    int pend;
    uint8_t pend_txid[32];
    int pend_outcome;
    char pend_reason[128];
    uint8_t pend_class;  /* a package child's refusal class, the pair's (gzp_package_class) */
    char reason[128];   /* the reason bytes of the event last taken */
    /* For chain.tip and chain.reorg: the servers' state last told, and a
     * reorganisation waiting for the tip that follows it (the tip held
     * before it, and the lowest height whose block changed). */
    int dg_state;
    int dg_reorg;
    uint32_t dg_from_height, dg_low;
    uint8_t dg_from_hash[32];
    /* The sources (D-chainwire-5), as opened; and the settings. */
    gz_source_spec src[GZP_CHAIN_SERVERS];
    size_t n_src;
    gzp_chain_opts_t opts;
    uint32_t poll_ms;
    gzp_chain_limits_t lim;
    /* Every watch the node holds, so that a swap of sources sets them again on the new worker with their tags
     * (D-chainwire-6). */
    struct gzp_chain_watch *watches;
    size_t n_watches;
    /* Broadcasts handed to the worker whose final result has not come: a swap waits for none. */
    uint32_t inflight;
    uint64_t again_id;  /* the last lane's broadcast that the worker holds, by its id; 0: none (THE LAST LANE) */
    uint8_t *again_tx;  /* and its bytes: a swap gives it to the new worker */
    size_t again_len;
    /* Guards `tip` and `have_tip` for the monitor thread (the loop writes them). */
    pthread_mutex_t tip_mu;
    int have_tip_mu;
    gzp_csrc_t *cs;     /* the sources' status, the settings store, a swap (csrc.c); NULL without a chain */
    /* D-chainwire-3, fix round 1: whether one operator's word may stand. Written by the loop and the monitor,
     * read by the worker (atomics). accept_one: the person accepted one source for a set of one operator
     * (D-chainwire-4, saved with the set); accept_now: the person accepted, while a source of a set of two
     * operators or more was unreachable, that the other answer alone until it is back (not saved). */
    int accept_one;
    int accept_now;
    /* Fix round 2 (High A): what the acceptance names, under accept_mu (the worker reads it in chain_accepted, the
     * monitor and the API write it). The set it was given for (each source's identity, gzp_chain_source_id), the
     * sources accepted to answer alone and the absent partner (bit i: source i), each source's key then (an
     * Electrum server over TLS), and why the last one ended. */
    pthread_mutex_t accept_mu;
    int have_accept_mu;
    struct {
        size_t n;
        char id[GZP_CHAIN_SERVERS][GZ_SOURCE_URL_MAX + 160];
        uint32_t answering, absent;
        int key_known[GZP_CHAIN_SERVERS];
        uint8_t key[GZP_CHAIN_SERVERS][32];
        char ended[48];
        uint32_t ended_count;
    } acc;
    /* After a swap of sources: the new set (main.c moves the wallet scan to it; rev415b M-1). */
    void (*on_swap)(void *ctx, const gz_source_spec *src, size_t n);
    void *on_swap_ctx;
    /* Discovery's coin answers (gzp_chain_coin): called from gzp_chain_take
     * on the loop's thread; NULL: dropped. */
    void (*coin_answer)(void *ctx, const gz_chainw_event *ev);
    void *coin_ctx;
    /* The answer to gzp_chain_mempool_min: called from gzp_chain_retry on the loop's thread; NULL: dropped. */
    void (*mempool_answer)(void *ctx, int answered, uint64_t sat_per_kvb);
    void *mempool_ctx;
} gzp_chain_t;

/* What a source of this kind may be believed for alone, the other operators absent (gz_multi_config.alone): the
 * person's own node, a full node that checks every block itself, for what it can stand behind (an inclusion);
 * an Esplora or an Electrum server for nothing (on signet and testnet a lone server can serve headers of its own
 * making, so an Electrum proof against them proves nothing; D-chainwire-13). */
uint8_t gzp_chain_alone_for(gz_source_kind kind);
/* The number of operators of a set, as the comparing backend counts them: each source's operator name, or else
 * its host by gz_operator_from_host (every name of this machine one operator); every source from the settings
 * has the operator `you` (20.3). */
size_t gzp_chain_operators(const gz_source_spec *src, size_t n);
/* A source's identity for an acceptance (fix round 2): its kind, address, operator and confirmed key. */
void gzp_chain_source_id(const gz_source_spec *s, char *out, size_t cap);
/* Records the person's acceptance (High A, fix round 2): over the set src[0..n), the sources `answering` answer
 * alone while exactly the sources `absent` are absent; key_known/key: each source's key now (NULL: none). Sets
 * accept_now. */
void gzp_chain_accept_record(gzp_chain_t *c, const gz_source_spec *src, size_t n, uint32_t answering,
                             uint32_t absent, const int *key_known, const uint8_t (*key)[32]);
/* Ends the acceptance in force, with a reason for the log and the status. 1 if one was in force. */
int gzp_chain_accept_end(gzp_chain_t *c, const char *why);
/* Its lock, made once (gzp_chain_open; a test). 0 or -1. */
int gzp_chain_accept_init(gzp_chain_t *c);
/* The comparing backend's callbacks for chain c (ctx), told the client's sources: whether the sources `answering`
 * may stand while `absent` are absent (the case recorded, or the one-operator limit); a mismatch in the recorded
 * set ends the acceptance (another_source_alone). gzp_chain_accept_answered: a full quorum; the absent partner
 * among `answering` ends it (back). */
bool gzp_chain_accept_check(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering, uint32_t absent);
void gzp_chain_accept_answered(void *ctx, const gz_source_spec *src, size_t n, uint32_t answering);

/* No chain (--no-chain): every action is written to the output and dropped. */
void gzp_chain_none(gzp_chain_t *c, gz_network network);

/* Connect to the Esplora servers at urls[0..n) (one, or two or more of
 * different operators, compared), check each one's block 0 against
 * `network`, read the tip, and start the worker. operators[i]: who runs
 * urls[i] (NULL, or operators NULL: from the host name). `lim`: NULL, or
 * test sizes. Returns 0, or a GZP_EXIT_* status after printing why. */
int gzp_chain_open(gzp_chain_t *c, const char *const *urls, const char *const *operators, size_t n,
                   gz_network network, uint32_t poll_ms, const gzp_chain_limits_t *lim);
/* The same for sources of any kind (D-chainwire-5): Esplora servers, Electrum-protocol servers, the person's own
 * node; one, or two or more compared (the comparing backend: never one operator's word alone unless the person
 * accepted it, or the person's own node for an inclusion, D-chainwire-3). Each source's block 0 is checked against
 * `network` and mainnet is refused for every kind. An Electrum server over TLS is used only with a confirmed key
 * (pin=, D-chainwire-7): without one it is refused, its key named for the person to check. A source that cannot
 * be reached or shows a key not confirmed does not stop the start while another one answers: the program starts
 * "waiting" (rev415a M3); a source on another network does, and so do sources that answer and contradict each other
 * at the first tip read ("cannot read the chain tip: servers-disagree"). Starts the sources' monitor (csrc.h). */
int gzp_chain_open_sources(gzp_chain_t *c, const gz_source_spec *src, size_t n, gz_network network, uint32_t poll_ms,
                           const gzp_chain_limits_t *lim, const gzp_chain_opts_t *opts);

/* For csrc.c. Makes one client for src[0..n): 0, or a GZP_EXIT_* status with why in why[0..cap) (or printed to
 * standard error when why is NULL). check: each source's network (and an Electrum server's key) is checked, which
 * asks each source; done for a worker's client. */
int gzp_chain_client_open(gzp_chain_client_t *k, const gz_source_spec *src, size_t n, gz_network network, int check,
                          const gzp_chain_opts_t *opts, char *why, size_t cap);
void gzp_chain_client_close(gzp_chain_client_t *k);
/* Interrupts (on) every transport of k, for a thread that waits on it to stop; off lets it ask again. */
void gzp_chain_client_interrupt(gzp_chain_client_t *k, int on);
/* From the loop thread: the worker and the lookup client are replaced by `worker` and `lookup` (made by
 * gzp_chain_client_open for src[0..n)), and every watch the node holds is set again on the new worker. Only when
 * nothing waits on the old one (no broadcast without its final result, no backlog; the last lane does not count, it
 * goes over to the new worker): 1 done, 0 not now (asked again at the next turn), -1 the new worker could not start (the old one keeps serving). */
int gzp_chain_swap(gzp_chain_t *c, gzp_chain_client_t *worker, gzp_chain_client_t *lookup, const gz_source_spec *src,
                   size_t n);
/* The tip told to the node last, for the monitor thread: 1 and *out, or 0 before the first. */
int gzp_chain_told_tip(gzp_chain_t *c, gz_chain_tip *out);

/* The descriptor that is readable while the worker has events; -1 without
 * a chain. */
int gzp_chain_fd(const gzp_chain_t *c);
/* -1 (no deadline), or how soon the loop should call gzp_chain_retry. */
int gzp_chain_timeout(const gzp_chain_t *c, uint64_t now_ms);

/* Actions. 0; -1: fatal for the incarnation (why in the output), a restart
 * from storage may clear it; GZP_CHAIN_STOP: the node asks for more watches
 * than the worker holds, which no restart can fix (the saved watches are set
 * again at every start): stop. */
#define GZP_CHAIN_STOP (-2)
/* `gen`: the action's generation (action.h, GENERATIONS), handed to the
 * worker as the watch's tag and named on its SYNCED, FAILED and PENDING. */
int gzp_chain_watch_tx(gzp_chain_t *c, const uint8_t txid[32], uint32_t depth, uint32_t gen);
int gzp_chain_watch_outpoint(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen);
/* The same for a channel's funding output: each server's guard looks at it too, from this call on (gz_chainw_guard,
 * chain_watch.h), whatever the watch itself waits for. */
int gzp_chain_watch_channel(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen);
/* Drop a watch (UNWATCH, action.h): its place in the worker is freed. BUSY is
 * held and asked again like a watch; 0, or -1: fatal. */
int gzp_chain_unwatch(gzp_chain_t *c, int is_tx, const uint8_t txid[32], uint32_t vout);
/* *id (may be NULL): the broadcast's id, 0 if it was not handed on (no chain,
 * mainnet, not a transaction). */
int gzp_chain_broadcast(gzp_chain_t *c, const uint8_t *tx, size_t len, uint64_t *id);
/* The same for a penalty a tip sends again (GZ_ACTION_BROADCAST with `again`):
 * THE LAST LANE above. 0 also when it waits already, or was left out. */
int gzp_chain_broadcast_again(gzp_chain_t *c, const uint8_t *tx, size_t len);
/* BROADCAST_PACKAGE (action.h, PACKAGES): txs[0..parent_len) the parent,
 * the rest its child. Sent as one package; where no server has a package
 * endpoint, as two broadcasts, the parent first, the child only after the
 * parent's result and only if the parent was not refused. Its results come
 * back as two BROADCAST_RESULT events, the parent's first. More packages
 * than the worker holds wait in the backlog. 0, or -1: fatal. */
int gzp_chain_broadcast_package(gzp_chain_t *c, const uint8_t *txs, size_t len, size_t parent_len);
/* Asks the worker again for what it refused. 0, -1 or GZP_CHAIN_STOP, as above. */
int gzp_chain_retry(gzp_chain_t *c);

/* One event for the node: 1 and *ev (its reason bytes valid until the next
 * call), 0 when none waits. Events the core has no kind for are written to
 * the output and skipped. */
int gzp_chain_take(gzp_chain_t *c, gz_event_t *ev);
/* The class of a refusal (event.h, gz_refusal_class_t) from a server's own
 * words (Bitcoin Core's reject reasons, as Esplora and its package endpoint
 * pass them on) or the test watcher's one word ("fee", "nonfinal",
 * "missing"): GZ_REFUSAL_FEE only for a reason that says the fee or rate
 * was too low (a relay or mempool floor, a replacement paying too little);
 * anything else, or nothing, GZ_REFUSAL_OTHER (B0-1 fix round 2, revkpa L1,
 * revkp2b M1: the exit engine climbs a bid on a fee refusal only). */
uint8_t gzp_refusal_class(const char *why);
/* The class of a package's refusal (B0-1 fix round 3, revkp3a M1): from the
 * parent's own words if they give a class, else the child's, else the
 * pair's message. Bitcoin Core 28 to 30 write the message "transaction
 * failed" whenever a transaction fails, the reason only in each one's own
 * error. Both of the package's results carry this class. */
uint8_t gzp_package_class(const char *parent, const char *child, const char *msg);

/* A one-shot coin lookup for discovery (review of #404): handed to the
 * worker (gz_chainw_coin), never asked on the loop. Its answer comes back
 * through gzp_chain_take, which passes it to c->coin_answer (and never to the
 * node). 0: asked; -1: not asked (no chain, or GZ_CHAINW_MAX_COINS lookups
 * waiting), ask again later. */
int gzp_chain_coin(gzp_chain_t *c, uint64_t id, const uint8_t txid[32], uint32_t vout);

/* Read-only: the unspent outputs paying `script`, written to the output
 * (--check-chain). Through the lookup client, so it may run while the worker
 * runs; call it from the loop's thread only. */
int gzp_chain_show_outputs(gzp_chain_t *c, const uint8_t *script, size_t len);
/* A minimum fee asked for (gzp_chain_mempool_min, the wallet port's `mempool_min`): its answer follows. */
#define GZP_WPORT_LATER (-1)
/* Asks for the servers' current minimum fee (gz_chain_mempool_min; Slice 1.5
 * P9). Never waits: the sources' monitor asks each server (csrc.h), and the
 * answer comes at a later turn of the loop (gzp_chain_retry) through
 * c->mempool_answer, with how many servers answered and the higher answer.
 * GZP_WPORT_LATER, or 0 when nobody will answer (no chain, no monitor):
 * *sat_per_kvb is 0. `ctx` is the gzp_chain_t, as the wallet port's hook
 * (wport.h, mempool_min) takes it. Loop thread only. */
int gzp_chain_mempool_min(void *ctx, uint64_t *sat_per_kvb);
/* 1 once a tip has been told to the node, 0 before (a start "waiting" for a source, above). `ctx` is the gzp_chain_t,
 * as the wallet port's hook (wport.h, tip_known) takes it. Loop thread only. */
int gzp_chain_tip_known(void *ctx);

/* A restart from storage: the worker forgets the old incarnation (its
 * watches, requests and events), and so does the backlog. */
void gzp_chain_restart(gzp_chain_t *c);
/* Stops and joins the worker, then frees the backends and the transport. */
void gzp_chain_close(gzp_chain_t *c);

/* The pace of the chain server at `url`, one for every client of the program that asks it
 * (the worker's, the loop's lookups, the wallet's scan): at most one request every two seconds
 * to a public server (mempool.space, measured: about 33 requests at four a second, or 38 at one
 * a second, and it answers nothing for minutes; 73 of 75 answered at one every two seconds). NULL, no shared pace (each client keeps its own, four a second), for the local
 * test chain (`local`: regtest) and a server on this machine (a plain http:// address, which
 * the chain port takes only for this machine); also for no URL or a full table. Made on first
 * use, kept until the program ends. */
gz_esplora_pacer *gzp_chain_pacer(const char *url, int local);

#endif

/* The funding engine's wallet port over wallet/tx (composite-node.md 14.1;
 * docs/notes/funding.md 7). Written on integration-slice1 (P4.6), for #56 to
 * fold in.
 *
 * The coins are the wallet's own BIP 86 outputs (account 0, receive and
 * change chains), read from the chain port by a thread of its own started
 * at the program's start (a slow server never holds the loop or a stop),
 * confirmed ones only (review A of PR 56, M5). A plan holds its coins until
 * it is released; the holds are in memory, kept across the in-process
 * restarts of one run. The master key is derived from the unlocked seed
 * (unlock.h) and wiped at close.
 *
 * The funds check's dry run (can_plan, funding.h) runs the wallet's own
 * selection over the coins plan would offer, with the same fee policy; a
 * coin's hold comes from the live plan that spends it, whatever list is current; coins in the mempool
 * are never offered, and change (the change chain: a funding's change, a
 * spend-back) only once it is `burial` deep (review of PR 80, N-1).
 *
 * Coins are read at the start, then again at each new block and when asked
 * (POST /wallet/refresh). A read is not started while a funding plan is live
 * (a request made then stays pending and is served once no plan is); a plan made
 * during a read keeps its coins held, since every publish re-holds them.
 *
 * What the wallet shows (gzp_wport_snapshot, the coin list's state) is whole
 * between two reads too: when a plan's coins are spent, `forget` puts what the
 * wallet got for them in their place at once (`waiting`: shown, never offered),
 * or says that the list is behind when that is not known.
 * STAND-INS (docs/notes/integration.md): `adopt` holds again only
 * a plan this run made (after a process restart, a journal's plan is
 * refused, so it is never signed); in the test build without a chain, one
 * invented coin paying the wallet's first address, so that the tests that
 * run without a chain still reach Funding through the real engine and the
 * real wallet code (nothing is ever broadcast: there is no chain). */
#ifndef GZP_WPORT_H
#define GZP_WPORT_H

#include <pthread.h>
#include <secp256k1.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/chain.h"
#include "gazpacho/funding.h"
#include "gazpacho/wallet_keys.h"
#include "gazpacho/wallet_tx.h"
#include "pchain.h"
#include "unlock.h"

#define GZP_WPORT_COINS 256
#define GZP_WPORT_PLANS ((int)GZ_FUND_MAX_FACTORIES)   /* one per factory the engine keeps (M-1, review B of PR 101) */
#define GZP_WPORT_BACKS (4 * GZP_WPORT_PLANS)          /* spend-backs kept: the last of each plan, and some it replaced */
#define GZP_WPORT_TIP_RETRY_MS 15000   /* a tip that could not be read is asked again */
#define GZP_WPORT_AGAIN_MS 1000        /* a read overtaken by a transaction of the wallet's own: no server failed */
#define GZP_WPORT_OVERTAKEN_QUIET 3    /* so many in a row are the wallet's own doing; more count as attempts (11.4) */
#define GZP_WPORT_RETRY_CAP_MS 600000  /* a wide read not settled is asked again at most this far apart */
#define GZP_WPORT_RETRY_CAP_PLAIN_MS 120000 /* a scan that published nothing, with no wide read pending */
#define GZP_WPORT_UNSETTLED_MAX 10     /* and this many times, then not until the next start */
#define GZP_WPORT_SLOW_RETRY_MS 3600000 /* (R2-3: then, for a cause that can clear, once an hour) */
#define GZP_WPORT_GAP_MAX 256          /* the most addresses of one chain a scan reads */
#define GZP_WPORT_CHANGE_WIDE 1000     /* a wide scan reads the change chain at least this far */
#define GZP_WPORT_CHANGE_MAX 4096      /* the most change addresses a scan reads */
#define GZP_WPORT_WIDE_GAP 200         /* past GZP_WPORT_CHANGE_WIDE a wide read goes this far past the highest used */
#define GZP_WPORT_INCREMENTAL_MAX 1000 /* sat/kvb: the engine's default incremental_high, the spend-back's top step */
#define GZP_WPORT_SB_VSIZE 120        /* a one-in, one-out key-path spend-back (111 vB), with room */
#define GZP_WPORT_SB_FLOOR (GZP_WPORT_CHANGE_WIDE + GZP_WPORT_WIDE_GAP / 2)   /* spend-backs while a wide read is pending */

/* The change mark (M-3, review of PR 91): the lowest change index never handed
 * out, kept where a restart finds it. load gives it (0 when none was saved)
 * and whether the scan must read the change chain wide: 0 no; 1 the mark is
 * missing, a wide read is pending, or the wallet was restored; 2 the file did
 * not open (read as missing, and told). save keeps a mark and the pending
 * flag durably, before the index below it is used. 0, or -1. */
typedef struct {
    int (*load)(void *ctx, uint32_t *mark, int *wide);
    int (*save)(void *ctx, uint32_t mark, int wide);
    void *ctx;
} gzp_wport_marks_t;

/* The receive mark (storage 10.5): the lowest receive index never handed out
 * by gzp_wport_new_address, kept where a restart finds it. load gives it and
 * `missing` (0 kept; 1 no file; 2 not opened); save keeps it durably before an
 * address below it is given. 0, or -1. */
typedef struct {
    int (*load)(void *ctx, uint32_t *mark, int *missing);
    int (*save)(void *ctx, uint32_t mark);
    void *ctx;
} gzp_wport_rmarks_t;
#define GZP_WPORT_RECEIVE_GAP 20       /* the receive addresses a scan reads past the mark */
#define GZP_WPORT_TIP_POLL_MS 15000    /* after the first list: a new block is looked for this often */
enum { GZP_ADDR_OK = 0, GZP_ADDR_NOT_KEPT = -1, GZP_ADDR_BUSY = -2, GZP_ADDR_FULL = -3, GZP_ADDR_NO_WALLET = -4,
       GZP_ADDR_UNPAID = -5 };
/* Receive index 0 is the program's own (its start-up address, the sweep's
 * default destination): POST /wallet/address never gives it. */
#define GZP_WPORT_RECEIVE_FIRST 1

/* The coin list's state (local-api.md 11.2, `coins`). */
enum { GZP_COINS_SCANNING = 0, GZP_COINS_COMPLETE, GZP_COINS_INCOMPLETE };
typedef struct {
    int state;                /* GZP_COINS_* */
    const char *reason;       /* NULL, tip, lookup, funding_plan_live, coin_spent, address_too_large, address_refused,
                               * too_many_coins */
    int chain, index;         /* the address, for lookup, address_too_large, address_refused; -1 otherwise */
    const char *error;        /* the chain port's answer for it (unreachable, malformed, ...), or NULL */
    unsigned attempts;        /* scans made so far */
    const char *change_mark;  /* kept, reading (a wide read pending) or not_opened; NULL: not shown */
    const char *refused;      /* why the last plan or spend-back was refused by the change chain, or NULL */
} gzp_wport_coins_t;

/* Owned and shown, never offered to a plan: change confirmed and not yet `burial` deep, and what a plan's end gave back
 * since the last read (w_forget). The sum holds all of it; the first GZP_WPORT_WAITING are listed one by one. */
#define GZP_WPORT_WAITING 32
typedef struct {
    gzt_coin coin[GZP_WPORT_WAITING];
    uint32_t height[GZP_WPORT_WAITING];   /* 0: in a block after the list's tip */
    size_t n;
    uint64_t sat;                 /* all of it, listed or not */
} gzp_wport_waiting_t;

typedef struct {
    const secp256k1_context *secp;
    /* No private key is kept (signer.md 2.1, keys.md 8): the account's public key gives the
     * addresses, and the seed source is asked again for each plan, signature and spend-back,
     * whose master key is wiped at once. While the wallet is locked the source refuses. */
    gzw_xpub account;             /* m/86'/coin'/0' */
    gzp_unlock_t unlock;          /* the seed source (unlock.h), a copy of the program's table */
    int have_master;              /* open: the account key was read */
    gzw_network wnet;
    gzt_network net;
    gzt_coin coins[GZP_WPORT_COINS];
    uint8_t held[GZP_WPORT_COINS];      /* plan index + 1; GZP_WPORT_PLANS + its index + 1 of a journal's plan not held; or 0 */
    size_t n_coins;
    gzt_funding plans[GZP_WPORT_PLANS];
    uint8_t used[GZP_WPORT_PLANS];
    uint64_t plan_feerate[GZP_WPORT_PLANS];   /* the engine's rate it was planned or adopted at */
    struct {                      /* plans from the journal not held: until they are, or their factory ends */
        int used;                 /* 1: waiting for the coin list (F2); 2: refused by it, and the engine may send it still:
                                   * its coins are for no other plan, and it is tried again at each list */
        size_t len, n_prev;
        uint8_t tx[GZ_FUND_MAX_TX];
        gz_fund_prevout_t prev[GZ_FUND_MAX_INPUTS];
        uint8_t script[34];
        uint64_t amount, feerate;
    } pend[GZP_WPORT_PLANS];
    uint32_t next_change;
    int published;                /* a coin list has been published (scan or invent) */
    uint64_t unconfirmed, unconfirmed_read;   /* the outputs not confirmed at the tip: with the list, and of the read not yet published */
    gzp_wport_waiting_t waiting, waiting_read;   /* the change not yet buried: the same two */
    struct {                      /* the spend-backs made for each coin: what the wallet owns once the last is buried */
        int used;
        int raised;               /* another was made for the same coin since: known, for a read that finds it */
        uint8_t in_txid[32];      /* the coin it spends */
        uint32_t in_vout;
        uint8_t txid[32];
        uint64_t amount;          /* its one output, the wallet's */
    } back[GZP_WPORT_BACKS];
    unsigned spends;              /* times a transaction of the wallet's own could begin to move, or ended: one signed,
                                   * handed back by the journal, or its plan's end with coins spent. A read that one of
                                   * these came during is not shown */
    unsigned overtaken;           /* the last reads not shown for that, in a row */
    uint32_t burial;              /* the funding engine's B: change counts once this deep */
    gz_wallet_port_t port;
    /* the scan thread (gzp_wport_scan_start) */
    pthread_mutex_t mu;           /* coins, n_coins, held and next_change, between the scan and the port */
    pthread_t th;
    int th_on;
    _Atomic int stop;             /* read by the scan without the mutex, set by close under it */
    const char *url;
    uint32_t gap;
    void *http_live;              /* the scan's HTTP client while it runs, to interrupt it */
    void *client_live;            /* or its chain client (an Electrum or own-node source) */
    gz_source_spec src;           /* the scan's source (gzp_wport_scan_start_source) */
    gz_network src_net;
    gzp_chain_opts_t src_opts;    /* the chain's settings for an own node's credentials (gzp_wport_set_source_opts) */
    gzp_wport_coins_t coin_list;  /* the coin list's state, under mu */
    gzp_wport_marks_t marks;      /* where the change mark is kept, or none */
    uint32_t mark;                /* the change mark as last loaded or saved */
    int wide;                     /* the next scan reads the change chain wide, then saves the mark */
    int wide_final;               /* the wide read cannot settle with this view: not asked again this run */
    uint32_t wide_reach;          /* how far the last wide read read the change chain (0: no read yet) */
    uint32_t slow_retry_ms;       /* after GZP_WPORT_UNSETTLED_MAX reads, a read that can clear is asked this far apart */
    int need_marks;               /* a host's port: no plan without a kept mark */
    uint8_t refusals[2][GZP_WPORT_CHANGE_MAX]; /* an address's refusals in a row, under the scan */
    uint8_t hist_refusals[GZP_WPORT_CHANGE_MAX]; /* the same for a change address's history */
    uint8_t (*chg)[32];           /* change keys derived so far (M-4), n_chg of them */
    uint32_t n_chg;
    gzp_wport_rmarks_t rmarks;    /* where the receive mark is kept, or none */
    uint32_t rmark;               /* the lowest receive index never handed out, as kept */
    int rmark_missing;            /* the mark was lost: no address before the coin list is read */
    uint32_t recv_used;           /* one past the highest receive index a published list had a coin at */
    uint32_t tip;                 /* the tip the current list was read at */
    uint32_t coin_height[GZP_WPORT_COINS];   /* each listed coin's block */
    _Atomic int rescan;           /* a read of the coins asked for (POST /wallet/refresh), pending until one runs */
    uint32_t payout_floor;        /* one past the highest payout index the journal or the guard records (exit.md 3.4) */
    int floor_wait;               /* rev286a M-1: no receive index until the node told the floor at load */
    uint32_t recv_base;           /* the published read reached this plus the gap (max of mark and floor then) */
    int recv_read;                /* a read of the receive chain by its gap has been published */
    int recv_left_out;            /* and it left a receive address out: the highest used is not known */
    int no_block_poll;            /* test build: no read at a new block, only when asked */
    /* Stuck fundings (owner decision 17c; Slice 1.5 P9). `speedup` is the host's setting
     * (gz_fund_speedup_t): whether a plan must carry a speed-up handle, its change; every plan
     * prefers change. After a plan with no handle, `mempool_min`, when set, gives the higher of
     * the chain servers' current minimum fees (sat/kvB; the number of servers that answered, 0
     * none), outside the mutex, for the warning (gz_fund_stuck_warning); or GZP_WPORT_LATER: the
     * warning then waits for gzp_wport_mempool_answer, and the plan does not. `deadline_blocks`: the
     * funding deadline the warning names (0: the funding engine's default). */
    int speedup;
    int (*mempool_min)(void *ctx, uint64_t *sat_per_kvb);
    void *mempool_ctx;
    /* Whether a chain tip stands (pchain.h, gzp_chain_tip_known); NULL: not asked. The coins are read from one
     * source, so their list can be whole while no tip stands (a start waiting for a source); a round begun then is
     * refused and its lobby cancelled, so can_plan answers "cannot tell" until one does. */
    int (*tip_known)(void *ctx);
    void *tip_ctx;
    uint32_t deadline_blocks;
    int last_handle;              /* the last plan's: 1 with a handle, 0 without */
    int last_warning;             /* and whether its warning was given */
    int warn_waits;               /* the last plan's warning waits for the servers' answer, at this rate */
    uint64_t warn_rate;
} gzp_wport_t;

/* The answer: how many servers gave their minimum fee, and the higher of them. The warning of the last plan, if it
 * waits. `ctx` is the gzp_wport_t. Loop thread only, as every plan. */
void gzp_wport_mempool_answer(void *ctx, int answered, uint64_t sat_per_kvb);

/* The master key from the unlocked seed. `burial` is the funding engine's B, as the node
 * is given it (gz_node_config_t.funding_burial; 0: the engine's default): change
 * is offered once that deep. 0, or -1. */
int gzp_wport_open(gzp_wport_t *w, const secp256k1_context *secp, const gzp_unlock_t *unlock, gzw_network wnet,
                   uint32_t burial);
/* The confirmed coins of the first `gap` receive addresses, and of the change addresses up to `gap`
 * unused in a row (a gap limit: change indexes are taken one after another from the lowest unused,
 * N-2) and at least to the kept change mark plus `gap` (M-3), or to GZP_WPORT_CHANGE_WIDE when
 * the mark's load said wide (no mark, or a restore), asked of the Esplora server
 * at `url` through a client of its own: the chain worker's, which runs in its own thread, is never
 * used from the loop's. Starts a thread for it and returns: 0, or -1. A plan made
 * before the scan has published finds no coin (outcome Failed, as with an empty wallet). */
int gzp_wport_scan_start(gzp_wport_t *w, const char *url, uint32_t gap);
/* The same through any chain source (chain_source.h): an Esplora one as above; an Electrum server or
 * the person's own node through a chain client of the scan's own (D-chainwire-2). 0, or -1. */
int gzp_wport_scan_start_source(gzp_wport_t *w, const gz_source_spec *src, gz_network net, uint32_t gap);
/* The chain's settings an Electrum or own-node scan source is opened with (the credential folders); before the
 * scan starts. */
void gzp_wport_set_source_opts(gzp_wport_t *w, const gzp_chain_opts_t *o);
/* After a swap of chain sources (rev415b M-1): the scan running on the old set's source stops (its lookup in
 * progress interrupted) and starts again on `src`, the new set's. Nothing when no scan was started. 0 or -1. */
int gzp_wport_scan_move(gzp_wport_t *w, const gz_source_spec *src, gz_network net);
/* Publishes a coin list (the scan's, or a test's), under the mutex: each
 * coin with the height of its block (0: in the mempool) and the tip it was
 * read at. The coin list `plan` and `can_plan` offer. 0, or -1. */
int gzp_wport_publish(gzp_wport_t *w, const gzt_coin *coins, const uint32_t *heights, size_t n, uint32_t tip);
/* One scan of the first `gap` receive and change addresses over `view`, published
 * through gzp_wport_publish with the tip, keeping the GZP_WPORT_COINS largest
 * confirmed coins of the scan. 1: published (complete, or incomplete
 * with the address left out: too many outputs even at the chain port's cap, or
 * refused 3 scans in a row; or more coins than the list holds); 0: the tip or
 * an address could not be asked (unreachable, a 5xx, a malformed answer), or a
 * refusal not yet repeated, or a transaction of the wallet's own moved while it
 * read (wport.c, own_t), nothing is published; -1: stopped. Each call is an
 * attempt of gzp_wport_coins. The scan thread's core, for tests too. */
int gzp_wport_scan_view(gzp_wport_t *w, const gz_chain *view);
/* gzp_wport_scan_view until it publishes, and while a wide read is pending
 * until that read is settled, or the port is stopped, `wait_ms` apart:
 * 1, or -1 when stopped. */
int gzp_wport_scan_until(gzp_wport_t *w, const gz_chain *view, uint32_t wait_ms);
/* How long after the n-th wide read in a row that did not settle (from 0)
 * the next is asked: `base` doubled n times, at most GZP_WPORT_RETRY_CAP_MS. */
uint32_t gzp_wport_retry_ms(uint32_t base, unsigned n);
/* After the n-th scan in a row that published nothing: the same doubling,
   capped lower when no wide read is pending (L-4, review B of PR 101). */
uint32_t gzp_wport_failed_retry_ms(uint32_t base, unsigned n, int wide);
/* The coin list's state, under the mutex. */
void gzp_wport_coins(gzp_wport_t *w, gzp_wport_coins_t *out);
/* It as the JSON of status.coins (local-api.md 11.2): the length written, or -1. */
int gzp_wport_coins_json(const gzp_wport_coins_t *c, char *buf, size_t cap);
/* 1 while status should carry the coins_incomplete attention item (11.4). */
int gzp_wport_coins_attention(const gzp_wport_coins_t *c);
/* The error code a host open or start answers for the funds check's result
 * (local-api.md 8.1, 15.2): NULL for OK. */
const char *gzp_wport_funds_error(gz_fund_funds_t r);
/* The coin list's `error` word for a failed lookup's result: every code named, GZ_CHAIN_NEEDS_OTHER_SOURCE as
 * "needs_other_source", never "not_found" (D-chainwire-2). */
const char *gzp_wport_result_name(gz_chain_result r);
/* 1 if the scan's attempt `n` is logged (the first, then every 10th). */
int gzp_wport_log_attempt(unsigned n);
/* Where the change mark is kept: loads it now (next_change goes past it, and
 * the scan reads the change chain to it plus `gap`); every change index
 * handed out afterwards saves the mark first. Before the scan starts. 0, or -1. */
int gzp_wport_set_marks(gzp_wport_t *w, const gzp_wport_marks_t *m);
/* adopt_plan takes the master key from the seed source for its check, as
 * every signing does (master_now). A resume runs only while the wallet is
 * unlocked; if the source refuses all the same, the plan is not held again
 * this run (logged) and the next resume tries again (L2, review A of PR 101). */
/* A host's port: plans and spend-backs are refused until marks are set. */
void gzp_wport_require_marks(gzp_wport_t *w);
/* Where the receive mark is kept: loads it now. Before the scan starts. 0, or -1. */
int gzp_wport_set_receive_marks(gzp_wport_t *w, const gzp_wport_rmarks_t *m);
/* A receive address never given before (local-api.md 18; storage 10.5). The
 * index is the highest of: the kept mark; one past the highest receive index the
 * last read found used (any output, in the mempool too, or any history); the
 * payout floor; and GZP_WPORT_RECEIVE_FIRST. The chain floor applies at every
 * load, so an older copy of the mark file cannot bring back a paid or payout
 * index. The mark is kept past it first. Writes the address into out.
 * GZP_ADDR_OK; GZP_ADDR_NOT_KEPT (nowhere to keep it, or not kept: nothing
 * given); GZP_ADDR_BUSY (the receive chain not read yet, or read with an
 * address left out); GZP_ADDR_UNPAID (GZP_WPORT_RECEIVE_GAP addresses past the
 * highest used are given and unpaid: a gap-limited read after a restore would
 * stop short of the next); GZP_ADDR_FULL (the end of what a scan reads);
 * GZP_ADDR_NO_WALLET. The index is logged, not the address. The save runs under
 * the port's mutex: plans wait for its folder sync (accepted: one per click). */
int gzp_wport_new_address(gzp_wport_t *w, char *out, size_t cap);
/* The same, for any caller that needs a receive index of its own (the host's
 * timeout sweep, exit.md 6.8): the index taken in *index, the address in `out`
 * when not NULL, the log line named `what`. The mark is kept before the index is
 * given; the same refusals. */
int gzp_wport_take_receive(gzp_wport_t *w, uint32_t *index, char *out, size_t cap, const char *what);
/* The index gzp_wport_take_receive would take now, its address and the mark,
 * WITHOUT taking it (a preview takes nothing: local-api.md 15.6). The same
 * refusals. */
int gzp_wport_peek_receive(gzp_wport_t *w, uint32_t *index, uint32_t *mark, char *out, size_t cap);
/* The address of receive index `index` (no rule, no mark): 1, or 0. */
int gzp_wport_receive_address(gzp_wport_t *w, uint32_t index, char *out, size_t cap);
/* The P2TR script of receive index `index` (no rule, no mark): 1, or 0. */
int gzp_wport_receive_script(gzp_wport_t *w, uint32_t index, uint8_t script[34]);
/* The BIP 86 internal key of receive index `index`, as the point with even y (no rule, no mark, no secret): 1, or 0. */
int gzp_wport_receive_key(gzp_wport_t *w, uint32_t index, uint8_t key[33]);
/* The receive mark now: the lowest index never handed out. */
uint32_t gzp_wport_receive_mark(gzp_wport_t *w);
/* Ask the scan thread to read the coins again (POST /wallet/refresh): 1 a read
 * starts now; -1 a funding plan is live, the request is kept and served once
 * none is; 0 no scan thread runs (no chain). */
int gzp_wport_request_rescan(gzp_wport_t *w);
/* The scan thread's decision after its first list: 1 read now (a pending
 * request, or a new block, and no plan live; the request is taken); 2 due but
 * a plan is live (a request stays pending; with a new block the list's state
 * says it is behind); 0 nothing to do. */
int gzp_wport_rescan_due(gzp_wport_t *w, int new_block);
/* The receive chain's floor from the payouts (exit.md 3.4): one past the highest
 * payout index recorded in the journal or as the guard's payout_high. No address
 * is given below it, and the scan reads at least the gap past it. */
void gzp_wport_set_payout_floor(gzp_wport_t *w, uint32_t floor);
/* rev286a M-1: from now on no receive index is given until gzp_wport_payout_floor_known, which the node's
 * payout_floor hook calls at every start with the journal's and the guard's floor. */
void gzp_wport_wait_payout_floor(gzp_wport_t *w);
void gzp_wport_payout_floor_known(gzp_wport_t *w, uint32_t floor);
/* The current list for GET /wallet: up to max coins with their block heights
 * and why each is not free (GZP_HELD_*), the change not yet buried after the others; the tip; 1 if a list was published;
 * the sums the same read found beside the coins a plan may use (NULL: not wanted). Returns the number of coins copied. */
enum { GZP_HELD_NOT = 0, GZP_HELD_PLAN, GZP_HELD_BURIAL };
typedef struct {
    uint64_t unconfirmed;         /* not confirmed at the tip */
    uint64_t waiting;             /* change confirmed and not yet buried, all of it */
} gzp_wport_sums_t;
size_t gzp_wport_snapshot(gzp_wport_t *w, gzt_coin *coins, uint32_t *heights, uint8_t *held, size_t max,
                          uint32_t *tip, int *published, gzp_wport_sums_t *sums);
/* Test build, no chain: one invented coin paying the first receive address. */
int gzp_wport_invent(gzp_wport_t *w);
/* Test build, no chain, a member's receive allocator only (B9-1): the receive chain counts as read, with
 * nothing used on it, so receive indexes may be taken from the kept mark. */
int gzp_wport_invent_receive(gzp_wport_t *w);
void gzp_wport_close(gzp_wport_t *w);

#endif

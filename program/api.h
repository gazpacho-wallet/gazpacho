/* SPDX-License-Identifier: MIT */
/* The local API server inside the program (P5; contract-v2.md 4 and 11;
 * docs/notes/program.md rows 4 and 11).
 *
 * One server per process, made after the data folder is locked and before
 * the first start; it outlives incarnations, as the transport does. The
 * executor's one poll() covers its descriptors (gzp_api_pollfds,
 * gzp_api_dispatch). The node's NOTIFYs feed it (gzp_api_notify): a view
 * object goes into the view table and becomes an event of its topic; a
 * command result answers the call it holds. The backend (api.c) answers the
 * API's calls from the view, the chain adapter and the passphrase layer
 * (unlock.h).
 *
 * What the node cannot serve yet is answered honestly: the lobby, host,
 * factory, conditions, pause and activity objects need the core's view
 * objects and its API engine (composite-node.md 10 step 9; contract-v2.md
 * 11; P6a). Until they come, a list is empty, an object is 404, and an
 * acting call is 501 not_in_this_release with params.needs. */
#ifndef GZP_API_H
#define GZP_API_H

#include <poll.h>
#include <stddef.h>
#include <stdint.h>

#include "gazpacho/api.h"
#include "gazpacho/command.h"
#include "gazpacho/view.h"
#include "gazpacho/api_backend.h"
#include "gazpacho/idle_lock.h"
#include "activity.h"
#include "factories.h"
#include "datadir.h"
#include "gzp.h"
#include "pchain.h"
#include "unlock.h"
#include "view.h"

#define GZP_API_HELD 64
#define GZP_API_HELD_MS 30000  /* the longest a call waits for the core's answer */

typedef struct gzp_api {
    gz_api_server *srv;               /* NULL: no interface (--no-interface, or the port refused) */
    const gzp_options_t *opt;
    int test_hold_done;               /* --test-hold-request: the one call it holds was held */
    gzp_chain_t *chain;
    gzp_unlock_t unlock;
    gzp_view_t view;
    gzp_attention_t attention;        /* GET /status's attention list, rebuilt from the view at each call */
    gzp_activity_t activity;          /* the activity ledger (activity.h): rebuilt from the journal at each start */
    gzp_facs_t facs;                  /* the factories (factories.h): rebuilt from the journal at each start */
    uint64_t words_checked_at;        /* 12.5: the newest words_checked record's seconds, 0 none (journal) */
    char attention_dropped_said[512]; /* the dropped items last logged: said again only when they change */
    int node_running;                 /* the node has finished its start (the view is rebuilt) */
    const char *stopped_reason;       /* why the node is stopped, when not rebuilding (version_mismatch), or NULL */
    int lock_pending;                 /* locked: the loop stops the node, then waits for an unlock */
    int lw_runs;                      /* the locked watcher runs (lwatch.h, SL2-D1) */
    const char *lw_reason;            /* its watching.reason (local-api.md 4.7), or NULL */
    int lw_watching;                  /* it watches at least one channel */
    uint32_t lw_unlock_by;            /* B10's earliest deadline (IL-8), 0 when none */
    int lw_payment_secret;            /* B10 names a released payment (kind 1): payment_secret_released (4.7, IL-8) */
    int lw_left_out;                  /* a factory found no place in the bundle: unlock by lw_unlock_by (bunset.h) */
    int lw_take_out;                  /* its bundle does not run as written: something to take out (rev207b M-4) */
    uint64_t views_received[8];       /* view NOTIFYs by kind (kinds 0-6, 7 = any other), said at close in the test build */
    int setup_done;                   /* finish-setup in this run, or a wallet that existed at start */
    const char *network;              /* "signet" or "testnet4" */
    void *wport;                      /* host: its wallet port (wport.h): shown, and the address and the refresh; NULL otherwise */
    void *payout_wport;               /* member: its payout wallet once open, shown and nothing else (local-api.md 18); NULL before */
    char coins_json[256];             /* status.coins, written at each status */
    struct {                          /* calls held until the node's command result (contract-v2.md 11) */
        int used;
        char request_id[GZ_CMD_MAX_REQUEST_ID + 1];
        uint64_t handle;
        int call;                     /* GZ_API_C_*: how its answer is written (api_calls.c) */
        /* The core's result came before the object it names reached the view
         * (the node emits a bracket's views after its result): the answer
         * waits for that object, or for the end of the node's batch. */
        int waiting, status;
        int hold;                     /* test build, --test-hold-request: its view wait starts at a retry's 409 */
        uint64_t waiting_since;       /* the monotonic clock, ms */
        uint64_t held_since;          /* ... when it was held: no held call outlives GZP_API_HELD_MS */
        uint64_t step_seq, step_corr; /* the trace's engine.step its command brought (B19); 0: none */
        int sending;                  /* its command is being delivered (answered within it, maybe) */
        char object[GZ_LOCAL_ID_MAX + 1], params[700];
    } held[GZP_API_HELD];
    /* What the program knows of the node for the calls (W12): the member
     * signing in force (gz_node_member_signing, from the executor), and a
     * host's long-term key, which a draft's terms name. */
    int member_signing;
    uint8_t host_key[33];
    int host_key_set;
    /* While a held call's answer is written: the core said it is a replay,
     * so the object carries "replayed": true (7.4; review of #79, L1). */
    int answer_replayed;
    struct gzp_disc *disc;           /* discovery (disc.h): GET /lobbies's found lobbies, a host's listing state */
    /* While PUT /conditions' answer is written: the core's left_lobbies array (13.2), or NULL. */
    const char *cond_left_raw;
    /* The executor's way to give the node a USER_COMMAND (its TLV stream);
     * 0 delivered, -1 the node is not running. */
    int (*command)(void *ctx, const uint8_t *tlv, size_t len);
    void *command_ctx;
    /* host: the recover calls' reads (api_recover.h; P5 step 6), or NULL */
    struct gzp_recover *recover;
    /* the cooperative close's calls (api_close.h): their previews, and the node they read; NULL: none */
    struct gzp_close *close;
    struct gz_node **node;
    const char *answer_rid;          /* while a held call's answer is written: its request id */
    /* the idle lock (idlelock.c; local-api.md 4.10) */
    gz_il_t il;
    int il_on;                       /* its timer runs: unlocked, the node running */
    uint64_t il_use_seen;            /* gz_api_use_seq at the last check */
    int il_in_call;                  /* inside an API call: the node is not entered again */
    int il_kick_due, il_drop_due;    /* the payment step, or the manual lock's drop, at the next turn */
    int il_manual_pending;           /* the lock being run is the person's */
    int64_t il_manual_at;            /* when the person asked (wall s) */
    const char *lock_since;          /* the locked status's lock.since: start, lock or idle */
    int64_t locked_since_at;
    char il_json[8192], il_kinds_json[1024], il_params[8192];
    char il_not_done[8192];          /* lock_not_done's params, "" while none */
    /* the chain sources (api_chain.c) */
    const char *data_dir;            /* where the settings store is written */
    uint32_t chain_gen_seen;         /* the sources' status generation last told */
} gzp_api_t;

#define GZP_IL_WAKE_LEAD 36u         /* blocks (proposed, local-api.md 4.10 IL-8, IL-D8) */

/* idlelock.c (local-api.md 4.10) */
void gzp_il_facts(gzp_api_t *a, gz_api_status_facts *f);
#ifdef GZP_TEST_BUILD
void gzp_il_test_params(const gz_il_holds_t *h, char *out, size_t cap);
#endif
int gzp_il_turn(gzp_api_t *a);       /* 1: locked now (lock_pending set) */
int gzp_il_timeout(gzp_api_t *a);    /* ms until the next check, -1 none */
int gzp_il_manual_lock(gzp_api_t *a, gz_api_error *err, gz_jw *w, int *effect);
int gzp_il_settings(gzp_api_t *a, const gz_api_call *c, gz_api_error *err, gz_jw *w, uint32_t *save_s);

/* 0, or a GZP_EXIT_* code. A refused port is not an error: the interface is
 * off and an output line says why (local-api.md 3.1). */
int gzp_api_open(gzp_api_t *a, const gzp_options_t *opt, gzp_datadir_t *dir, const char *network,
                 gzp_chain_t *chain);
void gzp_api_close(gzp_api_t *a);

size_t gzp_api_max_fds(const gzp_api_t *a);
size_t gzp_api_pollfds(gzp_api_t *a, struct pollfd *fds, size_t cap, int *timeout_ms);
void gzp_api_dispatch(gzp_api_t *a, const struct pollfd *fds, size_t n);

/* The NOTIFY sink (notify.h): the node's notices into the view and the event stream. */
void gzp_api_notify(void *ctx, uint32_t code, const uint8_t *bytes, size_t len);

/* The node starts from storage: the view is cleared and every held call is
 * answered 503 node_stopped (rebuilding); then the start's notices rebuild it. */
void gzp_api_node_starting(gzp_api_t *a);
/* The node stopped and will not start in this run (version_mismatch, spec/journal.md 5): status and every
 * call answer node_stopped with `reason`. */
void gzp_api_node_stopped(gzp_api_t *a, const char *reason);
/* The executor's side of a lock (unlock.h: the program stops the node). */
int gzp_api_lock_pending(const gzp_api_t *a);
/* While the node is stopped for a lock: unlocked again? (Clears the lock.) */
int gzp_api_unlocked(gzp_api_t *a);
void gzp_api_node_started(gzp_api_t *a);
/* The executor's walk at a start, and each batch once durable: every activity_entry record (activity.h). An
 * entry noted after the start is told on the event stream (topic "activity"). */
void gzp_api_activity_reset(gzp_api_t *a);
void gzp_api_activity_record(gzp_api_t *a, const gz_record_t *r, int live);
/* The factories (factories.h) and the words check (12.5, record words_checked) as the journal holds them: reset
 * before the start's walk; each record of the walk (live 0) or of a batch just made durable (live 1), which
 * sends the factory event (10.2) when a factory changed. */
void gzp_api_journal_reset(gzp_api_t *a);
void gzp_api_journal_record(gzp_api_t *a, const gz_record_t *r, int live);
/* After chain events reached the node: each factory whose state, confirmations or dates moved; its event (10.2). */
void gzp_api_factories_tip(gzp_api_t *a);
/* What a factory call reads beside the ledger (factories.h), read only. */
void gzp_api_fac_ctx(gzp_api_t *a, gzp_fac_ctx_t *x);
/* The two places the factories reach the API: 11.2's watching facts of the status call (an unlocked wallet's
 * only), and GET /api/v1/factories with its query (16.1). Apart, so a test reaches them without a node. */
void gzp_api_watching_facts(gzp_api_t *a, int wallet, gz_api_status_facts *f);
int gzp_api_factories_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
/* The wallet shown, a host's or a member's open one (api.c): its part of the status (11.2 coins, money; 11.4), and
 * GET /wallet (18), always 200. */
void gzp_api_wallet_facts(gzp_api_t *a, gz_api_status_facts *f);
int gzp_api_wallet_json(gzp_api_t *a, gz_jw *w);
/* POST /wallet/address and POST /wallet/refresh: a host's wallet (wport) alone, 501 for a member. */
int gzp_api_wallet_address(gzp_api_t *a, gz_jw *w, gz_api_error *err);
int gzp_api_wallet_refresh(gzp_api_t *a, gz_jw *w, gz_api_error *err);

/* Give the node a command for a held call: request_id, method, path, digest,
 * code, then the arguments (a TLV stream of records 12 and up). Returns
 * GZ_API_HELD and keeps the handle, or an error status with err filled. */
int gzp_api_send_command(gzp_api_t *a, const gz_api_call *c, uint16_t code, const uint8_t *args, size_t args_len,
                         gz_api_error *err);

/* api_calls.c: the lobby, hosting, discovery, conditions, pause and signing
 * calls (-1: not one of them), and the answer of a held one. */
int gzp_api_lobby_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err);
void gzp_api_answer(gzp_api_t *a, int call, const char *object, const char *params, gz_jw *w);

#endif

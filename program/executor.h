/* SPDX-License-Identifier: MIT */
/* The executor: the one poll loop that drives the node and its runner and
 * carries out every action. See docs/notes/program.md, "The executor loop".
 *
 * One incarnation: gzp_exec_incarnation opens storage (the fence, the start
 * counter and a new durable incarnation), makes a node and a runner, starts
 * the node from storage with every input queued, opens the network (the host
 * listens only now), hands over what was queued, then runs the loop until a
 * stop is asked for (GZP_RUN_STOP: storage is left open for main.c to close
 * after the connections, the shutdown order) or something fatal happens
 * (GZP_RUN_RESTART: storage is closed; main.c closes every connection and
 * starts again from storage). The network adapter outlives incarnations;
 * nothing of the node, the runner or the timers does. */
#ifndef GZP_EXECUTOR_H
#define GZP_EXECUTOR_H

#include <signal.h>

#include "gazpacho/node.h"
#include "gazpacho/runner.h"
#include "gazpacho/tree.h"

#include "api.h"
#include "datadir.h"
#include "exitport.h"
#include "rsigner.h"
#include "gzp.h"
#include "keys.h"
#include "lwatch.h"
#include "net.h"
#include "notify.h"
#include "pchain.h"
#include "store.h"
#include "testping.h"
#include "diag_exec.h"

#define GZP_RUN_STOP    0
#define GZP_RUN_RESTART 1
#define GZP_RUN_FAILED  2   /* storage cannot even be opened or begun: no restart */
#define GZP_RUN_POISONED 3  /* a failed append could not be undone (store.h): exit, never restart */
#define GZP_RUN_LIMIT   4   /* a fatal error no restart can fix (the chain worker's watch set): exit */
#define GZP_RUN_LOCKED  5   /* the wallet was locked: the node stops until it is unlocked (unlock.h) */
#define GZP_RUN_VERSION 6   /* the journal holds a record another version of Gazpacho wrote (version_mismatch,
                               spec/journal.md 5): no restart, nothing touched; the API answers until a stop */

/* The node fills at most one list of GZ_NODE_LIST_ACTIONS actions and
 * GZ_NODE_LIST_BYTES bytes per call (node.h, SIZING); the runner holds two
 * such lists, so a list is never refused for size. */
#define GZP_LIST_SLOTS GZ_NODE_LIST_ACTIONS
#define GZP_LIST_BYTES GZ_NODE_LIST_BYTES
#define GZP_RUNNER_SLOTS (2 * GZ_NODE_LIST_ACTIONS)
#define GZP_RUNNER_BYTES (2u * GZ_NODE_LIST_BYTES)
#define GZP_MAX_TIMERS GZ_NODE_MAX_TIMERS
#define GZP_STDIN_MAX (256u * 1024u)

typedef struct {
    int used;
    uint64_t id, due_ms;
} gzp_timer_t;

typedef struct {
    const gzp_options_t *opt;
    gzp_datadir_t *dir;
    gzp_net_t *net;
    gzp_keys_t *keys;              /* the key port's keys (keys.h): epoch, freeze, scoped secrets */
    const uint8_t *chain_hash;     /* the network's genesis hash (32 bytes): the node writes it in guard records */
    gzp_chain_t *chain;
    gzp_notify_sink_t notify;
    gzp_api_t *api;              /* the local API server (P5); outlives incarnations */
    gzp_testping_t *tp;
    int stop_fd;                 /* read end of the self-pipe the signal handler writes */
    volatile sig_atomic_t *stop;

    /* one incarnation */
    struct gzp_wallet *wallet;   /* the unlocked wallet: storage keys (store_unlock.h) */
    const void *wallet_port;     /* host: the funding engine's wallet port (wport.h), or NULL */
    gzp_wport_t *wport;          /* host: the wallet port itself (the exit port's receive index), or NULL */
    /* member, test builds only until B9b turns switch S-A on (d2-open.md 10; revb9a M-1): the wallet's receive
     * allocator for design-2 payout indexes, opened at the first take (NULL: none). Never set in a release build,
     * and never called for an INTERIM lobby, so neither opens a wallet port or a chain scan for it. */
    gzp_wport_t *(*payout_wport_get)(void *ctx);
    void *payout_wport_ctx;
    gzp_exitport_t exitport;     /* host: the exit port over the signer (exitport.h) */
    gzp_rsigner_t rsigner;       /* the round signer: a member's ready (rsigner.h) */
    uint32_t funding_burial;     /* B, for the node and the wallet port alike (0: the engine's default) */
    gzp_store_t store;
    int store_open;
    uint64_t incarnation;
    gz_node_t *node;             /* gz_node_size() bytes, made once per process */
    void *sign_mem;              /* gz_node_sign_size() bytes, the signing engine's, made once per process */
    void *chan;                  /* the channel port's signer (chanport.h), made once per process */
    void *exit_mem;              /* gz_node_exit_size() bytes, the exit engines' (P4, P5), made once per process */
    void *close_mem;             /* gz_node_close_size() bytes, the cooperative close's (closeslot.c), made once per process */
    int test_locked_once;        /* tests: --test-lock-after-drop has locked */
    gzp_pfile_t *pf;             /* the member's penalty file (pfile.h), or NULL: off */
    gzp_lwatch_t *lw;            /* the locked watcher, run while locked after a lock (lwatch.h) */
    gz_tree_crypto_t tree_crypto;  /* the signing engine's builders' provider (tree.h) */
    gz_runner_t runner;
    gz_runner_slot_t rslots[GZP_RUNNER_SLOTS];
    uint8_t rbytes[GZP_RUNNER_BYTES];
    gz_action_t lslots[GZP_LIST_SLOTS];
    uint8_t lbytes[GZP_LIST_BYTES];
    gz_action_list_t list;
    gzp_timer_t timers[GZP_MAX_TIMERS];
    int starting;            /* the node is starting: every input but storage is queued */
    unsigned resent;
    int fatal;               /* set anywhere; the loop returns GZP_RUN_RESTART */
    const char *fatal_why;
    int fatal_stop;          /* the fatal error is one no restart can fix: GZP_RUN_LIMIT */
    int version_stop;        /* the start met a record another version wrote: GZP_RUN_VERSION */
    int storage_broken;      /* an append failed inside the executor callback */
    uint64_t pings_saved;    /* ping records made durable (tests) */
    uint64_t delivered;      /* events given to the node (tests: --test-node-error-at) */
    int number;              /* 1 for the first incarnation of this process */
    uint64_t saves;          /* batches made durable this incarnation (tests: --test-crash-after-save) */
#ifdef GZP_TEST_BUILD
    uint64_t ov_steps, ov_step_ns, ov_saves, ov_save_ns; /* DG-T6: steps and appends, timed with their hooks */
#endif
    uint64_t confirms;       /* confirmations taken this incarnation (tests: --test-crash-before-confirm) */
    char in[GZP_STDIN_MAX];  /* tests: --test-commands, a partial line from standard input */
    size_t in_len;
    int in_eof;
    uint64_t next_request;
    /* The member_signing in force for this incarnation (gz_node_member_signing,
     * after the start's first call): the saved setting over --member-signing
     * (local-api.md 14.3). The key routing follows it (AT_JOIN: scoped only;
     * docs/notes/view-objects.md section 6). -1 before the walk. */
    int member_signing;
    gzpd_exec_t dg;          /* the diagnostic trace at this boundary (diag_exec.h) */
} gzp_exec_t;

int gzp_exec_incarnation(gzp_exec_t *ex, int number);
/* After GZP_RUN_LOCKED, with the connections closed: only the stop pipe and
 * the API server are served (no node, no peer, no timer) until the wallet is
 * unlocked (GZP_RUN_RESTART: start a new incarnation) or a stop is asked for
 * (GZP_RUN_STOP). */
int gzp_exec_wait_unlocked(gzp_exec_t *ex);
/* After GZP_RUN_VERSION, with the connections closed and the keys dropped:
 * the locked watcher runs (penalties and the bundle's exits, from the penalty
 * file and the bundle) and the API is served, the wallet reported
 * node_stopped with reason version_mismatch and no unlock taken (no node, no
 * peer), until a stop is asked for; with neither an API nor anything to
 * watch, at once. Returns GZP_RUN_STOP. */
int gzp_exec_wait_version(gzp_exec_t *ex);
/* After GZP_RUN_STOP, once the connections are closed. */
void gzp_exec_close_storage(gzp_exec_t *ex);
/* B1: the step's hook sites deliver() makes around gz_node_handle (executor.c); also DG-T6a's counted step
 * (tests/program/test_off_icount.c). */
struct gzpd_exec;
void gzp_exec_step_open(struct gzpd_exec *dg, const gz_event_t *ev);
void gzp_exec_step_close(struct gzpd_exec *dg, gz_node_t *node, gz_status_t st, const gz_action_list_t *list,
                         int gate);

/* Tests: 1 if the node's and the signing engine's memory read all zero. */
int gzp_exec_test_memory_zero(const gzp_exec_t *ex, int *node_zero, int *sign_zero);

#endif

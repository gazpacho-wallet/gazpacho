/* SPDX-License-Identifier: MIT */
/* The `gazpacho` program: shared definitions. See docs/notes/program.md.
 *
 * Everything under program/ is the surrounding program of the core: it is
 * the only code that touches storage, the network, the chain, the clock and
 * the user. The core (core/gazpacho) never calls it. */
#ifndef GZP_H
#define GZP_H

#include <stddef.h>
#include <stdint.h>



/* Exit statuses. */
#define GZP_EXIT_OK        0
#define GZP_EXIT_FAILED    1  /* a failure at run time: fatal errors past the restart limit */
#define GZP_EXIT_USAGE     2  /* bad arguments, or a refused configuration (mainnet) */
#define GZP_EXIT_LOCKED    3  /* another gazpacho holds this data folder */
#define GZP_EXIT_DATA      4  /* the data folder or a file in it is unusable */
#define GZP_EXIT_CHAIN     5  /* a chain server is on another network, or unreachable at start */
#define GZP_EXIT_STORAGE   6  /* a failed journal write could not be undone: not restarted (store.h) */
#define GZP_EXIT_LOCKED_OUT 8  /* gazpacho-test: the unlock from the passphrase file did not open the wallet */
#define GZP_EXIT_LIMIT     7  /* the node needs more than a part of the program holds (watches): no restart can fix it */
#define GZP_EXIT_VERSION   9  /* the journal was written by another version of Gazpacho: nothing changed (version_mismatch) */
#define GZP_EXIT_TEST      70 /* a --test-crash-* hook fired (tests only) */

#define GZP_ROLE_HOST   1
#define GZP_ROLE_MEMBER 2

#define GZP_MAX_CHAIN_URLS 4
#define GZP_ADDR_MAX 64

typedef struct {
    const char *data_dir;
    int role;                      /* GZP_ROLE_* */
    const char *network;           /* "signet" (default) or "testnet4" */
    /* host */
    char listen_host[GZP_ADDR_MAX];
    uint16_t listen_port;          /* 0: any free port (tests) */
    /* member: <host key, 66 hex>@<numeric address>:<port> (messages.md section 2) */
    int have_connect;
    uint8_t connect_key[33];
    char connect_host[GZP_ADDR_MAX];
    uint16_t connect_port;
    /* the local interface (local-api.md); served once PR 26 is merged */
    int no_interface;
    uint16_t interface_port;       /* 0: the default for the network */
    /* chain */
    int no_chain;
    /* the chain sources given on the command line, in order (D-chainwire-5): --chain-url (Esplora),
     * --chain-electrum, --chain-node; none: the settings store's (csrc.h) */
    const char *chain_urls[GZP_MAX_CHAIN_URLS];      /* each source's text (chain_source.h's form) */
    int chain_kinds[GZP_MAX_CHAIN_URLS];             /* gz_source_kind */
    const char *chain_operators[GZP_MAX_CHAIN_URLS]; /* --chain-operator, per source; NULL: from the host name */
    int n_chain_urls;
    uint32_t chain_poll_ms;
    /* --bitcoind-datadir: the Bitcoin Core data folder an own node's cookie or password file may be in (with
     * ~/.bitcoin and the wallet's chain-credentials folder; chain_source.h gz_source_check_credentials) */
    const char *bitcoind_datadir;
    /* discovery (disc.h): hosts a member polls, "<key>@<address>:<port>";
     * chosen: given with --disc-host (the person's), 0: the test build's
     * stand-in for the built-in list (--test-disc-builtin) */
    const char *disc_hosts[16];
    uint8_t disc_chosen[16];
    int n_disc_hosts;
    int check_chain;               /* --check-chain: the start-up chain check, read-only, then stop */
    /* transport (peers.h) */
    int handshake_ms, recv_ms, send_ms, ping_ms, pong_ms, reconnect_ms;
    int max_per_address;           /* -1: the transport's default */
    unsigned max_queue;            /* bytes queued per connection; 0: the transport's default (4 MiB) */
    const char *name;              /* label in output lines and test pings */
    /* tests only: accepted by gazpacho-test (GZP_TEST_BUILD), refused by gazpacho */
    int test_pings;                /* pings this program sends each peer, outside the node */
    int test_ping_ms;
    int test_crash_at_ping;        /* _exit after the batch holding the K-th ping record is durable */
    int test_storage_fail_at;      /* the K-th append of the first incarnation fails */
    int test_start_delay_ms;       /* keep the start open this long, the loop running (inputs queued) */
    int test_listen_during_start;  /* host: listen before the start, so its queue is exercised */
    const char *test_start_hold_file; /* keep the start open, the loop running, until this file exists */
    const char *test_entropy_hex;  /* a new wallet's entropy, fixed (64 hex digits) */
    const char *test_restore_from; /* put this journal in place as a restore (sets the marker) */
    int test_sync_fail_at;         /* the K-th batch is written, then its sync reports failure */
    int test_cut_fail;             /* ... and cutting it back fails too (the store is poisoned) */
    int test_crash_after_counter;  /* exit between the start counter and the incarnation entry */
    int test_timer_ms;             /* a test timer every MS, in the executor's table, logged when it fires */
    int test_burst_n, test_burst_bytes; /* at each connection, send N messages of BYTES (test kind) */
    int test_oversize_send;        /* pad every node SEND to this many bytes (too big: fatal) */
    int test_node_error_at;        /* the K-th event delivered is treated as a node error */
    int test_chain_watches;        /* the chain worker's watch set, if not 0 (FULL tests) */
    int test_chain_backlog;        /* the chain backlog, if not 0 (full-backlog tests) */
    int test_chain_small;          /* small chain worker queues (BUSY tests) */
    int test_chain_monitor_ms;     /* the chain sources' status is read every MS (csrc.h), if not 0 */
    int test_node_error_always;    /* ... in every incarnation (restart policy tests) */
    int test_node_error_on_command;/* a node error after the first incarnation handles this command code */
    int test_stop_at_restart;      /* SIGTERM to itself as an incarnation ends (a stop during a restart) */
    int test_engines;              /* test engines in the node, 0 to 2 (default 1) */
    int test_dump_journal;         /* print the journal and stop */
    int test_secrets_fd;           /* --test-secrets-out: every secret handled, to this pipe (regtest; diagnostics 8.3) */
    int test_diag_plant;           /* --test-diag-plant: the secret scan's planted controls (8.3) */
    const char *test_diag_leak;    /* --test-diag-leak KIND: the first secret of that kind noted is also printed,
                                    * a planted leak the scan must fail on (8.3; needs --test-secrets-out) */
    int test_diag_limit_ms;        /* a timed diagnostic mode's duration instead of 1 h or 24 h (tests) */
    int test_diag_dump;            /* print the diagnostic trace (decrypted, validated) and stop */
    int diagnostics;               /* --diagnostics=off|on|1h|24h (diag_prog.h); -1: not given */
    long test_sweep;               /* host: print the timeout sweep at this height and stop (sweep.h); 0: none */
    int test_sweep_force;          /* build the spends below their heights too (the node must refuse them) */
    int test_host_recovery;        /* host: the design-2 recovery's engine runs (node_rec.h); no program funds such a factory */
    int test_owed;                 /* the sweep counts this member (1-based, tree order) as owed */
    int test_close_member;         /* host: the cooperative close's records say this member (1-based) ... */
    long long test_close_amount;   /* ... is owed this many sat, and the close pays it nothing (S14e) */
    int test_close_force;          /* host: its close sent past its own refusals (recovering, too late; S14f(1)) */
    int test_close_refuse;         /* member: refuses every close proposal before its nonce (S14b(2)) */
    int test_close_answers;        /* host: 1 member M's answer left out of the proposal, 2 its signature spoiled, */
    int test_close_answer_member;  /*   3 its own records check of the answers skipped (S14e(2), CCL-14) */
    long long test_close_answer_balance;   /* member: its ready answers state this balance (S14e(2)) */
    const char *test_spend_coin;   /* host: TXID:VOUT:AMOUNT:SCRIPT, one wallet coin spent to the first address (sweep.h) */
    const char *test_sweep_to;     /* hex of the destination script (default: the first receive address) */
    int test_lock_after_command;   /* lock once after the N-th command answered 200, then unlock again */
    int test_lock_after_drop;      /* lock once after the first dropped message, then unlock again */
    int test_drop_kind;            /* drop received messages of this kind (0: none) */
    int test_log_sends;            /* log every send and every secret the key port gives (tests only) */
    int test_frame_log;            /* the transport's frame log (tests only; diagnostics 6.5) */
    int test_commands;             /* read test commands from standard input */
    int test_big_reply;            /* pad every test reply with this many bytes */
    int test_crash_after_save;     /* exit once the K-th batch is durable, before the rest of its list */
    int test_crash_before_confirm; /* exit just before the K-th confirmation reaches the runner */
    int test_exit_after_send;      /* exit once the first test ping has been handed to the transport */
    int test_idle_ms;              /* the local API's idle sign-out in ms (0: its own 15 minutes) */
    int test_idle_lock_div;        /* the idle lock: every duration of local-api.md 4.10 divided by it (IL-2) */
    int test_drop_view;            /* view objects of this kind never reach the API (0: none) */
    const char *test_hold_request; /* this request id's wait for its view runs only once a retry was told 409 */
    int test_max_conns;            /* the transport's max_conns (0: the default, GZ_NODE_MAX_CONNS) */
    const char *test_passphrase_file; /* unlock (or set up) from this file: the passphrase's bytes */
    int test_kdf_floor;            /* set-up at the storage library's test floor (1 pass, 8 KiB) */
    const char *test_key_store;    /* the key store stand-in folder: KB and the store record (pfile.h, SL2-D1) */
    int test_stay_locked;          /* stay locked (the passphrase file is not used): the locked watcher runs */
    int test_regtest;              /* --test-regtest: the local test chain (P4.6) */
    long test_clock_ahead;         /* the wall clock this many seconds ahead, + 1; 0 not given (runclock.h; regtest) */
    int test_standin_store;        /* the journal stand-in instead of the sealed journal (its files are read) */
    const char *test_append_batch; /* save this batch (hex: type, len, bytes ...) and stop */
    int test_kill_at;
    int test_review_ms;            /* how long a payment review lives (api_pay.h), in place of 10 minutes; 0 not given */
    int test_power_cut_at;         /* as --test-kill-at, the folder first put back to what a disk keeps */
    int test_plan_once;            /* host: one plan of this many sat, printed, then stop */
    int test_cut_after_mark;       /* a power cut once a change mark is kept */
    int test_no_block_poll;        /* the wallet's coins re-read only when asked, not at a new block */
    int test_start_as_restore;     /* files behind at the unlock: start as a restore with the passphrase */
    int test_cut_after_derive;     /* a power cut when the derivation says wrong (the attempt count) */
    int test_check_forged;         /* CHECK against a key file forged with this wallet's ids: statuses only */
    int test_delay_boundary;       /* two wrong CHECKs less than 1 s apart across a second boundary (12.3) */
    int test_manual_clock;         /* the delay-boundary checks on an injected clock the test moves */
    int test_seed_check;           /* seed() locked, unlocked and with a storage fault: results only */
    int test_reveal_check;         /* after the unlock: reveal and words check, statuses only */              /* SIGKILL before the K-th storage write, sync or rename (store.h) */
    unsigned test_crash_after_record; /* exit once a batch holding a record of this type is durable */
    int test_crash_record_nth;        /* ... the n-th such batch (default 1; S14d's journal points) */
    int test_sign_outcome;         /* the signing stand-in's outcome: 1 funding, 2 retry, 3 failed, 4 unfinished */
    int test_funds;                /* can_plan overridden: 0 the host's own wallet answers, 1 short, 2 cannot tell */
    int test_never_fund;           /* host: the funding and its spend-backs are never broadcast (faults.h) */
    int test_fund_after_blocks;    /* host: the funding sent N blocks after it was held; spend-backs held (faults.h) */
    int test_replace_funding;      /* host: right after the funding, a replacement at this sat/kvB (faults.h) */
    int test_funding_rate;         /* host: the funding planned at this sat/kvB, not the engine's (faults.h) */
    int test_funding_child;        /* host: the funding sent first with a child on its change, at this sat/kvB */
    int test_withhold_ack;         /* member: every round_ack it would send is dropped (faults.h) */
    int test_replay_propose;       /* host: each round_propose sent again to peers that connect later (faults.h) */
    int test_withhold_result;      /* host: 1 every round_tier_result and round_complete dropped, 2 round_complete
                                    * only (faults.h; the hostile-host suite, HH-3) */
    int test_abort_after_partials; /* host: the node cancels the round instead of taking its last partials;
                                    * 2: and the next attempt reuses the old outpoint (breaks H11) */
    int test_unfinished_ms;        /* member: an Unfinished round is Abandoned after this long (S9) */
    int test_pay_live;             /* every channel a design-2 factory's past the gate: payments run (rev206b M-2) */
    int test_watch_hand;           /* with it: a channel's funding watch is answered only by the test's chain lines */
    unsigned test_crash_before_record; /* exit when a batch holding a record of this type is about to be saved */
    int test_whole_snapshots;      /* snapshots written whole, as before journal step 1 (T1.2, T1.4) */
    int test_layout_skew;          /* GZ_TEST_SKEW_*: write and expect snapshots as another build would (T1.6) */
    int test_gate_failed;          /* every channel's factory fails the gate (CN-18): a member holding a balance freezes */

    int test_pay_refuse;           /* the payment engine's start refuses its record: a held engine (revlbb N1) */
    int test_final_cltv_short;     /* member: payments go out N - 1 blocks short of the payee's L8 (0: off; SL2-E4) */
    int test_kill_after_send_kind; /* exit once the M-th channel message of this kind has gone (0: off; SL2-E4) */
    int test_kill_after_send_m;
    int test_sign_delay_ms;        /* ... reported this long after the hand-off */
    int test_ready_cap;            /* a member's ready built in this many bytes (an over-limit ready: K1) */
    int test_sign_tick_ms;         /* the signing engine's tick (0: its own, 1 s) */
    int tip;                       /* --tip: the tip to start from until the chain reports one (0: none) */
    /* a setting, both builds */
    int member_signing;            /* 0 at-join (the default), 1 auto, 2 when-unlocked (composite-node.md 12.2) */
    /* --auto-fee-cap-sat: the absolute fee cap on automatic spends (register row 239, gazpacho/feecap.h);
     * 0: GZ_FC_DEFAULT_SAT */
    uint64_t auto_fee_cap_sat;
    /* host: "Speed-up output on fundings" (owner decision 17c), a gz_fund_speedup_t: 0 auto (the
     * default), 1 always, 2 never. Host only: not in the terms, never sent to members. */
    int speed_up_output;
} gzp_options_t;

/* Parses argv into `o` (defaults first). Returns 0, or GZP_EXIT_USAGE after
 * printing why to stderr. Refuses mainnet here, before anything is opened. */
int gzp_options_parse(gzp_options_t *o, int argc, char **argv);
void gzp_usage(void);

/* Output lines: one event per line on standard output, "<name> <what> k=v ...".
 * Tests parse them. Never a secret. */
void gzp_log(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
void gzp_log_set_name(const char *name);

/* Milliseconds: monotonic (timers) and wall clock (the core's clock port). */
uint64_t gzp_mono_ms(void);
uint64_t gzp_boot_ms(void);   /* CLOCK_BOOTTIME: counts sleep (the idle lock, local-api.md 4.10) */
uint64_t gzp_wall_ms(void);

/* The operating system's random source, read at each call. Aborts the program
 * if it cannot be read: the port cannot report failure, and weak keys are
 * worse than stopping. Keeps no state and never logs what it returns. */
void gzp_os_random(uint8_t *out, size_t len);

/* Lowercase hex of `n` bytes into out (2n+1 bytes). */
void gzp_hex(const uint8_t *p, size_t n, char *out);
/* Exactly 2n hex digits into out. 1 on success. */
int gzp_unhex(const char *s, size_t slen, uint8_t *out, size_t n);

/* The secret scan's recorder (diagnostics 8.3; secrets_test.c): every secret
 * handled, to the --test-secrets-out pipe. Test build only; nothing in the
 * release build. */
#ifdef GZP_TEST_BUILD
void gzp_secrets_open(int fd);
/* --test-diag-leak: a planted leak, regtest only (with the pipe) */
void gzp_secrets_leak(const char *kind);
void gzp_secret_note(const char *what, const void *p, size_t n);
void gzp_secret_note_str(const char *what, const char *s);
#define GZP_SECRET(what, p, n) gzp_secret_note((what), (p), (n))
#define GZP_SECRET_STR(what, s) gzp_secret_note_str((what), (s))
#else
#define GZP_SECRET(what, p, n) ((void)0)
#define GZP_SECRET_STR(what, s) ((void)0)
#endif

/* `gazpacho diag ...` (diagnostics 3.3; diag_cli.c): one call on the local socket. */
int gzp_diag_cli(int argc, char **argv);

#endif

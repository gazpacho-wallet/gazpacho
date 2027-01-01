/* SPDX-License-Identifier: MIT */
/* Command line, output lines, clocks, randomness and hex for the program. */
#if defined(__linux__)
#define _GNU_SOURCE
#include <sys/random.h>
#else
#define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gzp.h"
#ifdef GZP_TEST_BUILD
#include "runclock.h"
#endif
#include "gazpacho/funding.h"
#include "gazpacho/chain_source.h"

static const char *log_name = "gazpacho";

void gzp_log_set_name(const char *name)
{
    log_name = name ? name : "gazpacho";
}

void gzp_log(const char *fmt, ...)
{
    va_list ap;
    printf("%s ", log_name);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

uint64_t gzp_mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* The idle lock's clock (local-api.md 4.10 IL-3): it counts the time the
 * computer sleeps, so a computer that wakes after N locks at its first
 * check (IL-D9). Changes to the wall clock do not move it. */
uint64_t gzp_boot_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

uint64_t gzp_wall_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
#ifdef GZP_TEST_BUILD
    return gzp_run_clock_ms((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
#else
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}

void gzp_os_random(uint8_t *out, size_t len)
{
    size_t done = 0;
    while (done < len) {
#if defined(__linux__)
        ssize_t r = getrandom(out + done, len - done, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        done += (size_t)r;
#else
        size_t n = len - done > 256 ? 256 : len - done;
        if (getentropy(out + done, n) != 0) break;
        done += n;
#endif
    }
    if (done != len) {
        fprintf(stderr, "gazpacho: cannot read randomness from the system\n");
        abort();
    }
}

void gzp_hex(const uint8_t *p, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = d[p[i] >> 4];
        out[2 * i + 1] = d[p[i] & 15];
    }
    out[2 * n] = 0;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int gzp_unhex(const char *s, size_t slen, uint8_t *out, size_t n)
{
    size_t i;
    if (slen != 2 * n) return 0;
    for (i = 0; i < n; i++) {
        int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return 1;
}

void gzp_usage(void)
{
    fprintf(stderr,
        "usage: gazpacho --data-dir DIR --role host|member [options]\n"
        "  --network signet|testnet4     test networks only; mainnet is refused (default signet)\n"
        "  --listen ADDR:PORT            host: where members connect (default 127.0.0.1:9736)\n"
        "  --connect KEY@ADDR:PORT       member: the host's key (66 hex) and numeric address\n"
        "  --interface-port PORT         the local interface's port\n"
        "  --no-interface                no local interface\n"
        "  --chain-url URL               an Esplora chain server (https); --no-chain for none. Up to 4 chain\n"
        "                                sources of any kind, compared (sources of different operators)\n"
        "  --chain-electrum HOST:PORT[,tls=on|off][,pin=HEX]   an Electrum server (TLS: its key confirmed)\n"
        "  --chain-node HOST:PORT|unix:/PATH,cookie=/PATH|user=NAME,password-file=/PATH   your own node\n"
        "  --bitcoind-datadir /PATH      your node's data folder: its cookie or password file may be there (also\n"
        "                                ~/.bitcoin and DATA-DIR/chain-credentials)\n"
        "                                (never a password on the command line); no source given: the\n"
        "                                chain sources saved in the settings (DIR/chain-sources)\n"
        "  --chain-operator NAME         who runs the chain source just before (default: from its host name)\n"
        "  --chain-poll-ms MS            how often to ask for the chain tip (default 60000)\n"
        "  --disc-host KEY@ADDR:PORT     member: a host whose listed lobbies to find (discovery; up to 16)\n"
        "  --name LABEL                  label for output lines (default: the role)\n"
        "  --check-chain                 check the chain server (read-only) and stop\n"
        "  --handshake-ms, --recv-ms, --send-ms, --ping-ms, --pong-ms MS   transport timers\n"
        "  --reconnect-ms MS             member: first reconnect delay, doubling to 60 s (default 1000)\n"
        "  --max-per-address N           host: accepted connections per address (0: no cap)\n"
        "  --max-queue BYTES             bytes queued for sending per connection (default 4 MiB)\n"
        "  --member-signing at-join|auto|when-unlocked   member: when it may sign (default at-join)\n"
        "  --auto-fee-cap-sat N          most fee an automatic spend pays without asking, sat (default 10000)\n"
        "  --speed-up-output auto|always|never   host: a speed-up handle on fundings (default auto)\n"
        "  --tip N                    the chain tip to judge rounds from until the chain reports one\n");
#ifdef GZP_TEST_BUILD
    fprintf(stderr,
        "tests only (gazpacho-test):\n"
        "  --test-pings N --test-ping-ms MS   send N placeholder pings to each peer\n"
        "  --test-crash-at-ping K        exit once the batch with the K-th ping record is durable\n"
        "  --test-storage-fail-at K      make the K-th journal append fail (first incarnation)\n"
        "  --test-start-delay-ms MS      keep the start open (inputs queued) this long\n"
        "  --test-start-hold-file FILE   keep the start open (inputs queued) until FILE exists\n"
        "  --test-listen-during-start    host: listen before the start completes\n"
        "  --test-restore-from FILE      put FILE in place as the journal, as a restore\n"
        "  --test-entropy-hex HEX        a new wallet's 256 bits of entropy (64 hex digits)\n"
        "  --test-sync-fail-at K [--test-cut-fail]   the K-th batch's sync fails (and its undo)\n"
        "  --test-crash-after-counter    exit between the start counter and the incarnation entry\n"
        "  --test-timer-ms MS            a test timer in the executor's table\n"
        "  --test-burst NxBYTES          send N messages of BYTES at each connection\n"
        "  --test-oversize-send BYTES    pad every node send (too big is fatal)\n"
        "  --test-node-error-at K        treat the K-th delivered event as a node error\n"
        "  --test-node-error-always      ... in every incarnation, not only the first\n"
        "  --test-node-error-on-command C a node error once the node has handled command C (hex)\n"
        "  --test-chain-small            small chain worker queues (16 watches, 32 requests)\n"
        "  --test-chain-watches N        a chain worker that holds N watches (fewer than the node may ask)\n"
        "  --test-chain-backlog N        a chain backlog of N requests\n"
        "  --test-chain-monitor-ms MS    the chain sources' status read every MS (default 15000)\n"
        "  --test-stop-at-restart        a SIGTERM to itself as an incarnation ends\n"
        "  --test-engines N              test engines in the node, 0 to 2 (default 1)\n"
        "  --test-dump-journal           print the journal's batches and records, then stop\n"
        "  --test-whole-snapshots        write channel and payment snapshots whole, as before journal step 1\n"
        "  --test-layout-skew tag|smaller|larger|base|chantag  write and expect snapshots as another build would\n"
        "  --test-sweep HEIGHT           host: print the factory's timeout sweep at HEIGHT, then stop\n"
        "  --test-sweep-force            with --test-sweep: build the spends below their heights too\n"
        "  --test-host-recovery          host: run the recovery of a design-2 factory (two of the four exit places are its:\n"
        "                                a folder with three or more exits under way does not start with it)\n"
        "  --test-owed N                 member N (tree order) is owed: the sweep tool refuses and the host holds its outputs\n"
        "  --test-close-amount M=X       host: a close whose records say member M is owed X sat, paying it nothing\n"
        "  --test-close-force-propose    host: the close's check sent past its own refusals (recovering, too late)\n"
        "  --test-close-refuse           member: every close proposal refused before its nonce (round_abort)\n"
        "  --test-close-drop-answer M    host: member M's answer left out of the close's proposal\n"
        "  --test-close-bad-answer M     host: member M's answer in the proposal with its signature spoiled\n"
        "  --test-close-skip-h23         host: an answer's balance not checked against the host's records\n"
        "  --test-close-answer-balance X member: its ready close answers state X sat\n"
        "  --test-sweep-to HEX           with --test-sweep: the destination script (default: the first address)\n"
        "  --test-spend-coin T:V:A:S     host: one coin of this wallet spent to the first address, printed, then stop\n"
        "  --test-passphrase-file PATH   unlock with the passphrase in PATH (set up a wallet if none)\n"
        "  --test-kdf-floor              set up at the storage library's test floor (1 pass, 8 KiB)\n"
        "  --test-key-store DIR          the key store stand-in: KB and the store record (the penalty file)\n"
        "  --test-stay-locked            stay locked until stopped: the locked watcher runs\n"
        "  --test-standin-store          the journal stand-in instead of the sealed journal\n"
        "  --test-reveal-check           after the unlock: reveal and words check (statuses only)\n"
        "  --test-seed-check             seed() locked, unlocked and with a storage fault (results only)\n"
        "  --test-check-forged           CHECK against a key file forged with this wallet's ids\n"
        "  --test-delay-boundary         two wrong CHECKs under 1 s apart across a second boundary\n"
        "  --test-manual-clock           --test-delay-boundary on an injected clock it moves itself\n"
        "  --test-plan-once SAT          host: one plan of SAT to the first address, printed, then stop\n"
        "  --test-cut-after-mark         a power cut once a change mark is kept\n"
        "  --test-clock-ahead S          regtest: the wall clock S seconds ahead (then \"clock-ahead S\" with --test-commands)\n"
        "  --test-no-block-poll          the wallet's coins re-read only when asked\n"
        "  --test-start-as-restore       files behind at the unlock: start as a restore\n"
        "  --test-cut-after-derive       a power cut when the derivation says wrong\n"
        "  --test-kill-at K              SIGKILL before the K-th storage write, sync or rename\n"
        "  --test-review-ms MS           a payment review lives this long, not 10 minutes\n"
        "  --test-power-cut-at K         the same, what a power cut loses dropped first\n"
        "  --test-append-batch HEX       save one batch of records (type, length, bytes ...), then stop\n"
        "  --test-drop-kind K            drop every received message of kind K\n"
        "  --test-log-sends 1            log every message sent and every key derived under an epoch\n"
        "  --test-frame-log 1            the transport's frame log: a line per plaintext message in and out\n"
        "  --test-lock-after-drop        lock once after the first dropped message, then unlock again\n"
        "  --test-lock-after-command N   lock once after the N-th command answered 200, then unlock again\n"
        "  --test-commands               read test commands from standard input\n"
        "  --test-disc-builtin KEY@ADDR  a member polls this host as if on the built-in list (discovery)\n"
        "  --test-big-reply BYTES        pad every test reply with BYTES\n"
        "  --test-crash-after-save K     exit once the K-th batch is durable\n"
        "  --test-crash-after-record T[:N] exit once the N-th batch (default 1) with a record of type T (hex) is durable\n"
        "  --test-funds ok|short|unknown  the funds check answers short or cannot tell (else the host's own wallet)\n"
        "  --test-never-fund             host: never broadcast the funding nor its spend-backs;\n"
        "                                with --test-spend-coin, broadcast the spend too\n"
        "  --test-fund-after-blocks N    host: send the funding N blocks after the last ack (its spend-backs never)\n"
        "  --test-replace-funding SATKVB host: right after the funding, a spend of its input 0 back to the host\n"
        "                                at SATKVB sat/kvB (the spend-back builder), replacing it\n"
        "  --test-funding-rate SATKVB    host: plan the funding at SATKVB sat/kvB, below the term's floor too\n"
        "  --test-funding-child SATKVB   host: send the funding first as a package with a child on its change\n"
        "                                at SATKVB sat/kvB, then alone as usual\n"
        "  --test-withhold-ack           member: sign as usual, never send round_ack\n"
        "  --test-replay-propose         host: send each round_propose again, once, to a peer\n"
        "                                that connects later (its own, or all to a new peer)\n"
        "  --test-abort-after-partials   host: once per incarnation, every member has sent its partial signatures and the\n"
        "                                round is cancelled (round_abort) before the host combines them\n"
        "  --test-abort-reuse-outpoint   host: as --test-abort-after-partials, then the next attempt on the same\n"
        "                                funding outpoint (a host that breaks H11)\n"
        "  --test-withhold-result tier|complete   host: every round_tier_result and round_complete it would send\n"
        "                                is dropped (tier), or round_complete only (complete)\n"
        "  --test-unfinished-ms MS       member: an Unfinished round is Abandoned after MS, not an hour\n"
        "  --test-pay-live               every stand-in channel taken as a design-2 factory's past the gate (payments)\n"
        "  --test-watch-by-hand          with --test-pay-live: a channel's funding watch is answered only by the\n"
        "                                test's chain-watch lines (synced, pending, failed), never taken as answered\n"
        "  --test-crash-before-record T  exit when a batch holding a record of type T (hex) is about to be saved:\n"
        "                                nothing of it is durable\n"
        "  --test-gate-failed            every channel's factory fails the gate (CN-18: a held balance freezes)\n"

        "  --test-pay-refuse             the payment engine's start refuses its saved record (a held engine)\n"
        "  --test-final-cltv-short N     member: payments go out N blocks short of the least the host forwards (L8a)\n"
        "  --test-kill-after-send KIND:M exit at once after the M-th channel message of KIND has gone\n"
        "                                (add, fulfill, fail, commit, revoke or the kind's number), before any\n"
        "                                later storage write\n"
        "  --test-sign-outcome funding|retry|failed|unfinished   what the signing stand-in reports\n"
        "  --test-sign-delay-ms MS       ... this long after the hand-off\n"
        "  --test-ready-cap N            build a member's ready in N bytes (an over-limit ready is a node error)\n"
        "  --test-crash-before-confirm K exit just before the K-th confirmation\n"
        "  --test-exit-after-send        exit once the first test ping has left\n"
        "  --test-drop-view KIND         view objects of this kind never reach the API\n"
        "  --test-hold-request ID        the first call with this request id waits for its view (2 s)\n"
        "                                only once a retry with that id was told request_in_progress\n"
        "  --test-idle-ms MS             the local API signs the browser out after MS without input\n"
        "  --test-idle-lock-div D        divide every duration of the idle lock by D (local-api.md 4.10)\n");
#endif
}

static int num(const char *s, long min, long max, long *out)
{
    char *end;
    long v;
    if (!s || *s < '0' || *s > '9') return 0;
    errno = 0;
    v = strtol(s, &end, 10);
    if (errno || *end || v < min || v > max) return 0;
    *out = v;
    return 1;
}

#ifdef GZP_TEST_BUILD
/* --test-kill-after-send KIND:M (SL2-E4): KIND a channel message (messages.md
 * 14) by name or by its even kind 1024 to 1052; M from 1. */
static int kill_after_send(const char *s, gzp_options_t *o)
{
    static const struct { const char *name; int kind; } names[] = {
        {"add", 1034}, {"fulfill", 1036}, {"fail", 1038}, {"commit", 1044}, {"revoke", 1046}};
    char kind[16];
    const char *colon = s ? strchr(s, ':') : NULL;
    long v = 0, m = 0;
    size_t n, i;
    if (!colon || (n = (size_t)(colon - s)) == 0 || n >= sizeof kind || !num(colon + 1, 1, 1000000, &m)) return 0;
    memcpy(kind, s, n);
    kind[n] = 0;
    for (i = 0; i < sizeof names / sizeof names[0] && !v; i++)
        if (!strcmp(kind, names[i].name)) v = names[i].kind;
    if (!v && (!num(kind, 1024, 1052, &v) || v % 2 || v == 1040)) return 0;
    o->test_kill_after_send_kind = (int)v;
    o->test_kill_after_send_m = (int)m;
    return 1;
}
#endif

/* "ADDR:PORT" with a numeric address (IPv4 or a bracketed IPv6). */
static int addr_port(const char *s, char host[GZP_ADDR_MAX], uint16_t *port)
{
    const char *colon;
    size_t hl;
    long p;
    if (!s) return 0;
    if (s[0] == '[') {
        const char *close = strchr(s, ']');
        if (!close || close[1] != ':') return 0;
        hl = (size_t)(close - s - 1);
        if (hl == 0 || hl >= GZP_ADDR_MAX) return 0;
        memcpy(host, s + 1, hl);
        colon = close + 1;
    } else {
        colon = strrchr(s, ':');
        if (!colon) return 0;
        hl = (size_t)(colon - s);
        if (hl == 0 || hl >= GZP_ADDR_MAX) return 0;
        memcpy(host, s, hl);
    }
    host[hl] = 0;
    if (!num(colon + 1, 0, 65535, &p)) return 0;
    *port = (uint16_t)p;
    return 1;
}

int gzp_options_parse(gzp_options_t *o, int argc, char **argv)
{
    int i;
    long v = 0;
    memset(o, 0, sizeof *o);
    o->network = "signet";
    strcpy(o->listen_host, "127.0.0.1");
    o->listen_port = 9736;
    o->chain_poll_ms = 60000;
    o->handshake_ms = 10000;
    o->recv_ms = 30000;
    o->send_ms = 10000;
    o->ping_ms = 15000;
    o->pong_ms = 30000;
    o->reconnect_ms = 1000;
    o->max_per_address = -1;
    o->test_ping_ms = 100;
    o->test_engines = 1;
    o->diagnostics = -1;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *val = i + 1 < argc ? argv[i + 1] : NULL;
        int takes = 1, ok = 1;
#ifndef GZP_TEST_BUILD
        /* The release build has no test hooks (contract-v2.md, T12), and not
         * even their names (review B of PR 27, B4): any --test-* is refused
         * here, before it is looked at. */
        if (!strncmp(a, "--test-", 7)) {
            fprintf(stderr, "gazpacho: %s exists only in the test build (gazpacho-test)\n", a);
            return GZP_EXIT_USAGE;
        }
#endif
        if (!strncmp(a, "--diagnostics=", 14)) {
            /* spec/diagnostics.md 3.3: decides for this run, off included */
            const char *m = a + 14;
            takes = 0;
            o->diagnostics = !strcmp(m, "off") ? 0 : !strcmp(m, "on") ? 1 : !strcmp(m, "1h") ? 2 : !strcmp(m, "24h") ? 3 : -2;
            ok = o->diagnostics >= 0;
        }
        else if (!strcmp(a, "--no-interface")) { o->no_interface = 1; takes = 0; }
        else if (!strcmp(a, "--no-chain")) { o->no_chain = 1; takes = 0; }
        else if (!strcmp(a, "--check-chain")) { o->check_chain = 1; takes = 0; }
#ifdef GZP_TEST_BUILD
        else if (!strcmp(a, "--test-listen-during-start")) { o->test_listen_during_start = 1; takes = 0; }
        else if (!strcmp(a, "--test-cut-fail")) { o->test_cut_fail = 1; takes = 0; }
        else if (!strcmp(a, "--test-crash-after-counter")) { o->test_crash_after_counter = 1; takes = 0; }
        else if (!strcmp(a, "--test-node-error-always")) { o->test_node_error_always = 1; takes = 0; }
        else if (!strcmp(a, "--test-chain-small")) { o->test_chain_small = 1; takes = 0; }
        else if (!strcmp(a, "--test-chain-watches")) { ok = num(val, 1, 256, &v); o->test_chain_watches = (int)v; }
        else if (!strcmp(a, "--test-chain-backlog")) { ok = num(val, 1, 1024, &v); o->test_chain_backlog = (int)v; }
        else if (!strcmp(a, "--test-chain-monitor-ms")) { ok = num(val, 50, 3600000, &v); o->test_chain_monitor_ms = (int)v; }
        else if (!strcmp(a, "--test-stop-at-restart")) { o->test_stop_at_restart = 1; takes = 0; }
        else if (!strcmp(a, "--test-dump-journal")) { o->test_dump_journal = 1; takes = 0; }
        else if (!strcmp(a, "--test-diag-dump")) { o->test_diag_dump = 1; takes = 0; }
        else if (!strcmp(a, "--test-sweep-force")) { o->test_sweep_force = 1; takes = 0; }
        else if (!strcmp(a, "--test-close-force-propose")) { o->test_close_force = 1; takes = 0; }
        else if (!strcmp(a, "--test-close-refuse")) { o->test_close_refuse = 1; takes = 0; }
        else if (!strcmp(a, "--test-close-skip-h23")) { o->test_close_answers = 3; takes = 0; }
        else if (!strcmp(a, "--test-close-drop-answer") || !strcmp(a, "--test-close-bad-answer")) {
            ok = num(val, 1, 256, &v);
            o->test_close_answers = a[13] == 'd' ? 1 : 2;
            o->test_close_answer_member = (int)v;
        }
        else if (!strcmp(a, "--test-close-answer-balance")) {
            ok = num(val, 1, 2100000000000000LL, &v);
            o->test_close_answer_balance = (long long)v;
        }
        else if (!strcmp(a, "--test-kdf-floor")) { o->test_kdf_floor = 1; takes = 0; }
        else if (!strcmp(a, "--test-stay-locked")) { o->test_stay_locked = 1; takes = 0; }
        else if (!strcmp(a, "--test-disc-builtin")) {
            ok = o->n_disc_hosts < 16 && strchr(val, '@') != NULL;
            if (ok) o->disc_hosts[o->n_disc_hosts++] = val;
        }
        else if (!strcmp(a, "--test-regtest")) { o->test_regtest = 1; o->network = "regtest"; takes = 0; }
        else if (!strcmp(a, "--test-standin-store")) { o->test_standin_store = 1; takes = 0; }
        else if (!strcmp(a, "--test-reveal-check")) { o->test_reveal_check = 1; takes = 0; }
        else if (!strcmp(a, "--test-seed-check")) { o->test_seed_check = 1; takes = 0; }
        else if (!strcmp(a, "--test-check-forged")) { o->test_check_forged = 1; takes = 0; }
        else if (!strcmp(a, "--test-delay-boundary")) { o->test_delay_boundary = 1; takes = 0; }
        else if (!strcmp(a, "--test-manual-clock")) { o->test_manual_clock = 1; takes = 0; }
        else if (!strcmp(a, "--test-cut-after-mark")) { o->test_cut_after_mark = 1; takes = 0; }
        else if (!strcmp(a, "--test-no-block-poll")) { o->test_no_block_poll = 1; takes = 0; }
        else if (!strcmp(a, "--test-start-as-restore")) { o->test_start_as_restore = 1; takes = 0; }
        else if (!strcmp(a, "--test-cut-after-derive")) { o->test_cut_after_derive = 1; takes = 0; }
        else if (!strcmp(a, "--test-commands")) { o->test_commands = 1; takes = 0; }
        else if (!strcmp(a, "--test-exit-after-send")) { o->test_exit_after_send = 1; takes = 0; }
        else if (!strcmp(a, "--test-never-fund")) { o->test_never_fund = 1; takes = 0; }
        else if (!strcmp(a, "--test-withhold-ack")) { o->test_withhold_ack = 1; takes = 0; }
        else if (!strcmp(a, "--test-replay-propose")) { o->test_replay_propose = 1; takes = 0; }
        else if (!strcmp(a, "--test-abort-after-partials")) { o->test_abort_after_partials = 1; takes = 0; }
        else if (!strcmp(a, "--test-abort-reuse-outpoint")) { o->test_abort_after_partials = 2; takes = 0; }
#endif
        else if (!val) ok = 0;
        else if (!strcmp(a, "--data-dir")) o->data_dir = val;
        else if (!strcmp(a, "--role")) {
            if (!strcmp(val, "host")) o->role = GZP_ROLE_HOST;
            else if (!strcmp(val, "member")) o->role = GZP_ROLE_MEMBER;
            else ok = 0;
        }
        else if (!strcmp(a, "--network")) o->network = val;
        else if (!strcmp(a, "--listen")) ok = addr_port(val, o->listen_host, &o->listen_port);
        else if (!strcmp(a, "--connect")) {
            const char *at = strchr(val, '@');
            ok = at && gzp_unhex(val, (size_t)(at - val), o->connect_key, 33) &&
                 addr_port(at + 1, o->connect_host, &o->connect_port) && o->connect_port != 0;
            o->have_connect = ok;
        }
        else if (!strcmp(a, "--interface-port")) { ok = num(val, 1, 65535, &v); o->interface_port = (uint16_t)v; }
        else if (!strcmp(a, "--chain-url") || !strcmp(a, "--chain-electrum") || !strcmp(a, "--chain-node")) {
            /* checked when the program starts (main.c, chain_source.h's form) */
            ok = o->n_chain_urls < GZP_MAX_CHAIN_URLS;
            if (ok) {
                o->chain_kinds[o->n_chain_urls] = !strcmp(a, "--chain-url")        ? GZ_SOURCE_ESPLORA
                                                  : !strcmp(a, "--chain-electrum") ? GZ_SOURCE_ELECTRUM
                                                                                   : GZ_SOURCE_OWN_NODE;
                o->chain_urls[o->n_chain_urls++] = val;
            }
        }
        else if (!strcmp(a, "--chain-operator")) {
            /* Names who runs the chain source just before it, for the
             * comparing backend: servers of one operator count once. */
            ok = o->n_chain_urls > 0 && !o->chain_operators[o->n_chain_urls - 1];
            if (ok) o->chain_operators[o->n_chain_urls - 1] = val;
        }
        else if (!strcmp(a, "--bitcoind-datadir")) { ok = val[0] == '/'; o->bitcoind_datadir = val; }
        else if (!strcmp(a, "--disc-host")) {
            ok = o->n_disc_hosts < 16 && strchr(val, '@') != NULL;
            if (ok) {
                o->disc_chosen[o->n_disc_hosts] = 1;
                o->disc_hosts[o->n_disc_hosts++] = val;
            }
        }
        else if (!strcmp(a, "--chain-poll-ms")) { ok = num(val, 100, 86400000, &v); o->chain_poll_ms = (uint32_t)v; }
        else if (!strcmp(a, "--handshake-ms")) { ok = num(val, 10, 600000, &v); o->handshake_ms = (int)v; }
        else if (!strcmp(a, "--recv-ms")) { ok = num(val, 10, 600000, &v); o->recv_ms = (int)v; }
        else if (!strcmp(a, "--send-ms")) { ok = num(val, 10, 600000, &v); o->send_ms = (int)v; }
        else if (!strcmp(a, "--reconnect-ms")) { ok = num(val, 10, 600000, &v); o->reconnect_ms = (int)v; }
        else if (!strcmp(a, "--ping-ms")) { ok = num(val, 10, 600000, &v); o->ping_ms = (int)v; }
        else if (!strcmp(a, "--pong-ms")) { ok = num(val, 10, 600000, &v); o->pong_ms = (int)v; }
        else if (!strcmp(a, "--max-per-address")) { ok = num(val, 0, 1000, &v); o->max_per_address = (int)v; }
        else if (!strcmp(a, "--max-queue")) { ok = num(val, 4096, 64L << 20, &v); o->max_queue = (unsigned)v; }
        else if (!strcmp(a, "--name")) o->name = val;
        else if (!strcmp(a, "--auto-fee-cap-sat")) { ok = num(val, 1, 2100000000000000L, &v); o->auto_fee_cap_sat = (uint64_t)v; }
        else if (!strcmp(a, "--member-signing")) {
            if (!strcmp(val, "at-join")) o->member_signing = 0;
            else if (!strcmp(val, "auto")) o->member_signing = 1;
            else if (!strcmp(val, "when-unlocked")) o->member_signing = 2;
            else ok = 0;
        }
        else if (!strcmp(a, "--speed-up-output")) {
            int s = (int)gz_fund_speedup_parse(val);
            if (s < 0) ok = 0;
            else o->speed_up_output = s;
        }
        /* The tip to judge rounds from until the chain reports one (the builders' end height, may_ack). */
        else if (!strcmp(a, "--tip")) { ok = num(val, 1, 499999999, &v); o->tip = (int)v; }
#ifdef GZP_TEST_BUILD
        else if (!strcmp(a, "--test-sign-tick-ms")) { ok = num(val, 1, 60000, &v); o->test_sign_tick_ms = (int)v; }
        else if (!strcmp(a, "--test-plan-once")) { ok = num(val, 1, 100000000, &v); o->test_plan_once = (int)v; }
        else if (!strcmp(a, "--test-pings")) { ok = num(val, 0, 20000, &v); o->test_pings = (int)v; }
        else if (!strcmp(a, "--test-idle-ms")) { ok = num(val, 1000, 86400000, &v); o->test_idle_ms = (int)v; }
        else if (!strcmp(a, "--test-idle-lock-div")) { ok = num(val, 1, 100000, &v); o->test_idle_lock_div = (int)v; }
        else if (!strcmp(a, "--test-drop-view")) { ok = num(val, 1, 255, &v); o->test_drop_view = (int)v; }
        else if (!strcmp(a, "--test-secrets-out")) { ok = num(val, 3, 1023, &v); o->test_secrets_fd = (int)v; }
        else if (!strcmp(a, "--test-diag-plant")) { o->test_diag_plant = 1; takes = 0; }
        else if (!strcmp(a, "--test-diag-leak")) o->test_diag_leak = val;
        else if (!strcmp(a, "--test-diag-limit-ms")) { ok = num(val, 1, 86400000, &v); o->test_diag_limit_ms = (int)v; }
        else if (!strcmp(a, "--test-hold-request")) o->test_hold_request = val;
        else if (!strcmp(a, "--test-clock-ahead")) { ok = num(val, 0, GZP_RUN_CLOCK_MAX_S, &v); o->test_clock_ahead = v + 1; }
        else if (!strcmp(a, "--test-ping-ms")) { ok = num(val, 1, 600000, &v); o->test_ping_ms = (int)v; }
        else if (!strcmp(a, "--test-crash-at-ping")) { ok = num(val, 1, 1000000, &v); o->test_crash_at_ping = (int)v; }
        else if (!strcmp(a, "--test-storage-fail-at")) { ok = num(val, 1, 1000000, &v); o->test_storage_fail_at = (int)v; }
        else if (!strcmp(a, "--test-start-delay-ms")) { ok = num(val, 0, 600000, &v); o->test_start_delay_ms = (int)v; }
        else if (!strcmp(a, "--test-start-hold-file")) o->test_start_hold_file = val;
        else if (!strcmp(a, "--test-restore-from")) o->test_restore_from = val;
        else if (!strcmp(a, "--test-entropy-hex")) o->test_entropy_hex = val;
        else if (!strcmp(a, "--test-passphrase-file")) o->test_passphrase_file = val;
        else if (!strcmp(a, "--test-key-store")) o->test_key_store = val;
        else if (!strcmp(a, "--test-append-batch")) o->test_append_batch = val;
        else if (!strcmp(a, "--test-sweep")) { ok = num(val, 1, 100000000, &v); o->test_sweep = v; }
        else if (!strcmp(a, "--test-host-recovery")) { o->test_host_recovery = 1; takes = 0; }
        else if (!strcmp(a, "--test-owed")) { ok = num(val, 1, 256, &v); o->test_owed = (int)v; }
        else if (!strcmp(a, "--test-close-amount")) {
            char *end = NULL;
            long m = strtol(val, &end, 10);
            long long x = end && *end == '=' ? strtoll(end + 1, &end, 10) : -1;
            ok = m >= 1 && m <= 256 && x >= 1 && x <= 2100000000000000LL && end && !*end;
            o->test_close_member = (int)m;
            o->test_close_amount = x;
        }
        else if (!strcmp(a, "--test-sweep-to")) o->test_sweep_to = val;
        else if (!strcmp(a, "--test-spend-coin")) o->test_spend_coin = val;
        else if (!strcmp(a, "--test-kill-at")) { ok = num(val, 1, 100000000, &v); o->test_kill_at = (int)v; }
        else if (!strcmp(a, "--test-review-ms")) { ok = num(val, 1, 600000, &v); o->test_review_ms = (int)v; }
        else if (!strcmp(a, "--test-power-cut-at")) { ok = num(val, 1, 100000000, &v); o->test_power_cut_at = (int)v; }
        else if (!strcmp(a, "--test-sync-fail-at")) { ok = num(val, 1, 1000000, &v); o->test_sync_fail_at = (int)v; }
        else if (!strcmp(a, "--test-timer-ms")) { ok = num(val, 1, 600000, &v); o->test_timer_ms = (int)v; }
        else if (!strcmp(a, "--test-burst")) {
            const char *x = strchr(val, 'x');
            long nb = 0;
            ok = x && num(x + 1, 1, 65000, &v);
            if (ok) {
                char nbuf[16];
                size_t l = (size_t)(x - val);
                ok = l > 0 && l < sizeof nbuf;
                if (ok) { memcpy(nbuf, val, l); nbuf[l] = 0; ok = num(nbuf, 1, 20000, &nb); }
            }
            o->test_burst_n = (int)nb;
            o->test_burst_bytes = (int)v;
        }
        else if (!strcmp(a, "--test-oversize-send")) { ok = num(val, 1, 2000000, &v); o->test_oversize_send = (int)v; }
        else if (!strcmp(a, "--test-node-error-at")) { ok = num(val, 1, 1000000, &v); o->test_node_error_at = (int)v; }
        else if (!strcmp(a, "--test-node-error-on-command")) {
            char *end = NULL;
            unsigned long c = val ? strtoul(val, &end, 16) : 0;
            ok = val && end && !*end && c >= 1 && c <= 0xffff;
            o->test_node_error_on_command = (int)c;
        }
        else if (!strcmp(a, "--test-engines")) { ok = num(val, 0, 2, &v); o->test_engines = (int)v; }
        else if (!strcmp(a, "--test-max-conns")) { ok = num(val, 1, 64, &v); o->test_max_conns = (int)v; }
        else if (!strcmp(a, "--test-drop-kind")) { ok = num(val, 1, 65535, &v); o->test_drop_kind = (int)v; }
        else if (!strcmp(a, "--test-log-sends")) { ok = num(val, 0, 1, &v); o->test_log_sends = (int)v; }
        else if (!strcmp(a, "--test-frame-log")) { ok = num(val, 0, 1, &v); o->test_frame_log = (int)v; }
        else if (!strcmp(a, "--test-funds")) {
            if (!strcmp(val, "ok")) o->test_funds = 0;
            else if (!strcmp(val, "short")) o->test_funds = 1;
            else if (!strcmp(val, "unknown")) o->test_funds = 2;
            else ok = 0;
        }
        else if (!strcmp(a, "--test-lock-after-drop")) { o->test_lock_after_drop = 1; takes = 0; }
        else if (!strcmp(a, "--test-lock-after-command")) { ok = num(val, 1, 1000, &v); o->test_lock_after_command = (int)v; }
        else if (!strcmp(a, "--test-withhold-result")) {
            if (!strcmp(val, "tier")) o->test_withhold_result = 1;
            else if (!strcmp(val, "complete")) o->test_withhold_result = 2;
            else ok = 0;
        }
        else if (!strcmp(a, "--test-sign-outcome")) {
            if (!strcmp(val, "funding")) o->test_sign_outcome = 1;
            else if (!strcmp(val, "retry")) o->test_sign_outcome = 2;
            else if (!strcmp(val, "failed")) o->test_sign_outcome = 3;
            else if (!strcmp(val, "unfinished")) o->test_sign_outcome = 4;
            else ok = 0;
        }
        else if (!strcmp(a, "--test-crash-after-record")) {
            char *end = NULL;
            o->test_crash_after_record = (unsigned)strtoul(val, &end, 16);
            o->test_crash_record_nth = 1;
            if (end && *end == ':') {
                long n = strtol(end + 1, &end, 10);
                o->test_crash_record_nth = n >= 1 && n <= 1000 ? (int)n : 0;
            }
            ok = o->test_crash_after_record != 0 && o->test_crash_record_nth >= 1 && end && !*end;
        }
        else if (!strcmp(a, "--test-sign-delay-ms")) { ok = num(val, 0, 600000, &v); o->test_sign_delay_ms = (int)v; }
        else if (!strcmp(a, "--test-ready-cap")) { ok = num(val, 1, 100000, &v); o->test_ready_cap = (int)v; }
        else if (!strcmp(a, "--test-big-reply")) { ok = num(val, 1, 60000, &v); o->test_big_reply = (int)v; }
        else if (!strcmp(a, "--test-crash-after-save")) { ok = num(val, 1, 1000000, &v); o->test_crash_after_save = (int)v; }
        else if (!strcmp(a, "--test-fund-after-blocks")) { ok = num(val, 1, 100000, &v); o->test_fund_after_blocks = (int)v; }
        else if (!strcmp(a, "--test-replace-funding")) { ok = num(val, 1, 100000000, &v); o->test_replace_funding = (int)v; }
        else if (!strcmp(a, "--test-funding-rate")) { ok = num(val, 1, 100000000, &v); o->test_funding_rate = (int)v; }
        else if (!strcmp(a, "--test-funding-child")) { ok = num(val, 1, 100000000, &v); o->test_funding_child = (int)v; }
        else if (!strcmp(a, "--test-pay-live")) { o->test_pay_live = 1; takes = 0; }
        else if (!strcmp(a, "--test-watch-by-hand")) { o->test_watch_hand = 1; takes = 0; }
        else if (!strcmp(a, "--test-crash-before-record")) {
            char *end = NULL;
            o->test_crash_before_record = (unsigned)strtoul(val, &end, 16);
            ok = o->test_crash_before_record != 0 && end && !*end;
        }
        else if (!strcmp(a, "--test-whole-snapshots")) { o->test_whole_snapshots = 1; takes = 0; }
        else if (!strcmp(a, "--test-layout-skew")) {
            o->test_layout_skew = !val ? 0 : !strcmp(val, "tag") ? 1 : !strcmp(val, "smaller") ? 2
                                : !strcmp(val, "larger") ? 3 : !strcmp(val, "base") ? 4
                                : !strcmp(val, "chantag") ? 5 : !strcmp(val, "held") ? 6 : 0;
            ok = o->test_layout_skew != 0;
        }
        else if (!strcmp(a, "--test-gate-failed")) { o->test_gate_failed = 1; takes = 0; }

        else if (!strcmp(a, "--test-pay-refuse")) { o->test_pay_refuse = 1; takes = 0; }
        else if (!strcmp(a, "--test-final-cltv-short")) { ok = num(val, 0, 64, &v); o->test_final_cltv_short = (int)v + 1; }
        else if (!strcmp(a, "--test-kill-after-send")) ok = kill_after_send(val, o);
        else if (!strcmp(a, "--test-unfinished-ms")) { ok = num(val, 1000, 3600000, &v); o->test_unfinished_ms = (int)v; }
        else if (!strcmp(a, "--test-crash-before-confirm")) { ok = num(val, 1, 1000000, &v); o->test_crash_before_confirm = (int)v; }
#endif
        else ok = 0;
        if (!ok) {
            fprintf(stderr, "gazpacho: bad argument: %s%s%s\n", a, takes && val ? " " : "", takes && val ? val : "");
            gzp_usage();
            return GZP_EXIT_USAGE;
        }
        i += takes;
    }
    /* Mainnet first: whatever else is wrong, a request for mainnet is answered
     * with the refusal (SLICES.md rule 3; messages.md section 2, init). */
    if (!strcmp(o->network, "mainnet") || !strcmp(o->network, "bitcoin")) {
        fprintf(stderr, "gazpacho: refusing to run on mainnet: this build runs on test networks only\n");
        return GZP_EXIT_USAGE;
    }
    if (strcmp(o->network, "signet") && strcmp(o->network, "testnet4")
#ifdef GZP_TEST_BUILD
        && !(o->test_regtest && !strcmp(o->network, "regtest")) /* --test-regtest only (P4.6) */
#endif
    ) {
        fprintf(stderr, "gazpacho: unknown network %s (signet or testnet4)\n", o->network);
        return GZP_EXIT_USAGE;
    }
#ifdef GZP_TEST_BUILD
    /* The secret scan's descriptor (diagnostics 8.3, DG-T18): regtest only,
     * and a pipe only, checked here, before any key file is read, anything is
     * derived or the data folder is opened. */
    if (o->test_secrets_fd) {
        struct stat sst;
        if (!o->test_regtest || strcmp(o->network, "regtest") != 0) {
            fprintf(stderr, "gazpacho: --test-secrets-out is accepted on regtest only\n");
            return GZP_EXIT_USAGE;
        }
        if (fstat(o->test_secrets_fd, &sst) != 0 || !S_ISFIFO(sst.st_mode)) {
            fprintf(stderr, "gazpacho: --test-secrets-out takes a pipe only\n");
            return GZP_EXIT_USAGE;
        }
    }
    /* The run's clock (runclock.h): a clock ahead of the chain's would have the program believe any height. */
    if (o->test_clock_ahead) {
        if (strcmp(o->network, "regtest") != 0) {   /* which --test-regtest alone allows, above */
            fprintf(stderr, "gazpacho: --test-clock-ahead is accepted on regtest only\n");
            return GZP_EXIT_USAGE;
        }
        gzp_run_clock_open((uint64_t)o->test_clock_ahead - 1u);
    }
    if (o->test_diag_leak && !o->test_secrets_fd) {
        fprintf(stderr, "gazpacho: --test-diag-leak needs --test-secrets-out\n");
        return GZP_EXIT_USAGE;
    }
#endif
    if (!o->data_dir || !o->role) {
        fprintf(stderr, "gazpacho: --data-dir and --role are required\n");
        gzp_usage();
        return GZP_EXIT_USAGE;
    }
#ifdef GZP_TEST_BUILD
    /* Tests whose launcher passes no unlock option (review B's tests, copied
     * as written): the passphrase file's path from the environment. */
    if (!o->test_passphrase_file && getenv("GZP_TEST_PASSPHRASE_FILE") && *getenv("GZP_TEST_PASSPHRASE_FILE")) {
        o->test_passphrase_file = getenv("GZP_TEST_PASSPHRASE_FILE");
        if (getenv("GZP_TEST_KDF_FLOOR")) o->test_kdf_floor = 1;
    }
#endif
    if (o->role == GZP_ROLE_MEMBER && !o->have_connect && !o->test_dump_journal && !o->test_diag_dump &&
        !o->test_append_batch) {
        fprintf(stderr, "gazpacho: a member needs --connect KEY@ADDR:PORT\n");
        return GZP_EXIT_USAGE;
    }
    if (o->role == GZP_ROLE_HOST && o->have_connect) {
        fprintf(stderr, "gazpacho: --connect is for a member\n");
        return GZP_EXIT_USAGE;
    }
#ifdef GZP_TEST_BUILD
    /* Each S9 switch only in the role it acts in (review B of #123, N2): elsewhere it would do nothing. */
    if (o->role == GZP_ROLE_HOST && o->test_unfinished_ms) {
        fprintf(stderr, "gazpacho: --test-unfinished-ms is for a member\n");
        return GZP_EXIT_USAGE;
    }
    if (o->role == GZP_ROLE_MEMBER && o->test_abort_after_partials) {
        fprintf(stderr, "gazpacho: --test-abort-after-partials and --test-abort-reuse-outpoint are for a host\n");
        return GZP_EXIT_USAGE;
    }
    if (o->role == GZP_ROLE_HOST && o->test_final_cltv_short) {   /* SL2-E4: the payer's */
        fprintf(stderr, "gazpacho: --test-final-cltv-short is for a member\n");
        return GZP_EXIT_USAGE;
    }
#endif
    if (o->no_chain && o->n_chain_urls) {
        fprintf(stderr, "gazpacho: --no-chain and a chain source together\n");
        return GZP_EXIT_USAGE;
    }
    if (o->check_chain && o->no_chain) {
        fprintf(stderr, "gazpacho: --check-chain needs a chain source\n");
        return GZP_EXIT_USAGE;
    }
    if (!o->no_chain && o->n_chain_urls == 0) {
        /* no source and no --no-chain: the settings store's (csrc.h), read and checked at the start (main.c);
         * without one, refused here */
        char path[4200];
        struct stat sb;
        int k = o->data_dir ? snprintf(path, sizeof path, "%s/chain-sources", o->data_dir) : -1;
        if (k < 0 || (size_t)k >= sizeof path || lstat(path, &sb) != 0 || !S_ISREG(sb.st_mode)) {
            fprintf(stderr, "gazpacho: give a chain source (--chain-url, an Esplora server for %s; --chain-electrum; "
                            "--chain-node) or --no-chain; none is saved in the settings\n", o->network);
            return GZP_EXIT_USAGE;
        }
    }
    if (o->no_interface && o->interface_port) {
        fprintf(stderr, "gazpacho: --no-interface and --interface-port together\n");
        return GZP_EXIT_USAGE;
    }
    if (!o->name) o->name = o->role == GZP_ROLE_HOST ? "host" : "member";
    return 0;
}

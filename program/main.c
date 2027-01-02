/* SPDX-License-Identifier: MIT */
/* gazpacho: the Gazpacho wallet program (walking skeleton, stream S11).
 *
 *   gazpacho --data-dir DIR --role host|member [options]   (gazpacho --help)
 *
 * One program per data folder (a lock), signet or testnet4 only (mainnet is
 * refused before anything is opened), host and member roles in one
 * executable. gazpacho-test is the same program built with the transport's
 * test kind and the --test-* hooks. See docs/notes/program.md. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#include <openssl/crypto.h>
#include <secp256k1.h>

#include "gazpacho/envelope.h"
#ifdef GZ_SOLO_TEST_BUILD
#ifndef GZP_TEST_BUILD
#error "the solo tree's switch in the program people install"
#endif
#include "gazpacho/funding.h"
#include "gazpacho/signer.h"
#endif
#include "gazpacho/wallet_keys.h"
#include "lnmsg.h"

#include "datadir.h"
#include "api_close.h"
#include "api_recover.h"
#include "executor.h"
#include "diag_prog.h"
#include "diag_chain.h"
#include "gzp.h"
#include "sweep.h"
#include "keys.h"
#include "net.h"
#include "notify.h"
#include "api.h"
#include "pchain.h"
#include "csrc.h"
#include "store_unlock.h"
#include "api_lobby.h"
#include "disc.h"
#include "lwatch.h"
#include "pfile.h"
#include "testping.h"
#include "wport.h"
#ifdef GZP_TEST_BUILD
#include "gz_storage_crypto_test.h"
#endif

/* More than RESTART_LIMIT restarts from storage within RESTART_WINDOW_MS
 * stops the program (review of PR 27, M6): a fault that keeps coming back is
 * not retried for ever, and unrelated faults a month apart never add up. */
#define RESTART_LIMIT 5
#define RESTART_WINDOW_MS (10u * 60u * 1000u)
static uint64_t restart_at[RESTART_LIMIT + 1];

static volatile sig_atomic_t stop_flag;
static int stop_pipe[2] = {-1, -1};

/* The self-pipe: the one loop sees a stop as a readable descriptor
 * (contract-v2.md section 4), so it needs no fixed wake-up. */
static void on_signal(int sig)
{
    int saved = errno;
    (void)sig;
    stop_flag = 1;
    if (stop_pipe[1] >= 0 && write(stop_pipe[1], "x", 1) < 0) {
        /* full or closed: the flag is enough */
    }
    errno = saved;
}

static gzp_exec_t ex;          /* large: kept off the stack */
static gzp_net_t net;
static gzp_disc_t *disc; /* discovery (disc.h), both roles */
static gzp_chain_t chain;
/* The chain sources this run opens (D-chainwire-5): the command line's, or the settings store's. */
static gz_source_spec chain_src[GZP_CHAIN_SERVERS];
static size_t n_chain_src;
static uint32_t chain_src_version;
static int chain_src_accept_one;

/* The sources: each given one parsed (its kind's form, chain_source.h), with its --chain-operator; none given: the
 * settings store's (csrc.h), read only (the data folder is not locked yet: nothing is written). 0, or an exit
 * status after saying why. */
static int chain_sources(const gzp_options_t *o, gz_network network)
{
    char why[300];
    int rc;
    (void)network;
    n_chain_src = 0;
    if (o->n_chain_urls > GZP_CHAIN_SERVERS) {
        fprintf(stderr, "gazpacho: from one to %d chain sources\n", GZP_CHAIN_SERVERS);
        return GZP_EXIT_USAGE;
    }
    for (int i = 0; i < o->n_chain_urls; i++) {
        gz_source_spec *s = &chain_src[i];
        if (!gz_source_parse((gz_source_kind)o->chain_kinds[i], o->chain_urls[i], s, why, sizeof why)) {
            /* the text is not repeated: a mistyped option could hold what should never be printed */
            fprintf(stderr, "gazpacho: chain source %d (%s): %s\n", i + 1,
                    gz_source_kind_name((gz_source_kind)o->chain_kinds[i]), why);
            return GZP_EXIT_USAGE;
        }
        if (o->chain_operators[i]) {
            if (s->operator_id[0] || !gz_operator_name_valid(o->chain_operators[i]) ||
                strlen(o->chain_operators[i]) >= sizeof s->operator_id) {
                fprintf(stderr, "gazpacho: --chain-operator %s: lowercase letters, digits, '.' and '-', once\n",
                        o->chain_operators[i]);
                return GZP_EXIT_USAGE;
            }
            snprintf(s->operator_id, sizeof s->operator_id, "%s", o->chain_operators[i]);
        }
        n_chain_src++;
    }
    if (n_chain_src) {
        /* [DEVIATION] D-chainwire-4: one source on the command line stays allowed (tests, development); its limit
         * is logged at the start and shown in the status. Two or more of one operator are not taken as accepted:
         * they never reach a quorum and the start refuses them (tests/program/chain_watch.py 7) */
        chain_src_accept_one = n_chain_src == 1;
        return 0;
    }
    rc = gzp_csrc_load(o->data_dir, o->network, chain_src, &n_chain_src, &chain_src_accept_one, &chain_src_version,
                       why, sizeof why);
    if (rc == 1) {
        fprintf(stderr, "gazpacho: give a chain source (--chain-url, an Esplora server for %s; --chain-electrum; "
                        "--chain-node) or --no-chain; none is saved in the settings\n", o->network);
        return GZP_EXIT_USAGE;
    }
    if (rc != 0) {
        fprintf(stderr, "gazpacho: the saved chain sources: %s\n", why);
        return GZP_EXIT_DATA;
    }
    if (gzp_chain_operators(chain_src, n_chain_src) == 1 && !chain_src_accept_one) {
        /* every source from the settings has the operator `you` (20.3): one operator, its limit accepted or not used */
        fprintf(stderr, "gazpacho: the saved chain sources are one operator's and the limit of one source was not "
                        "accepted\n");
        return GZP_EXIT_DATA;
    }
    gzp_log("chain-sources from=settings count=%zu version=%u", n_chain_src, chain_src_version);
    return 0;
}

/* The wallet scan's source (csrc.h, gzp_csrc_scan_source) in the sources this run opened. */
static const gz_source_spec *scan_source(void)
{
    return gzp_csrc_scan_source(chain_src, n_chain_src);
}

/* The folders an own node's credential file may be in (H2): --bitcoind-datadir, ~/.bitcoin, the wallet's
 * chain-credentials folder. */
static char cred_home[GZP_PATH_MAX], cred_own[GZP_PATH_MAX];
static const char *cred_roots[3];
static size_t n_cred_roots;
static void credential_roots(const gzp_options_t *o)
{
    const char *home = getenv("HOME");
    n_cred_roots = 0;
    if (o->bitcoind_datadir) cred_roots[n_cred_roots++] = o->bitcoind_datadir;
    if (home && home[0] == '/' && (size_t)snprintf(cred_home, sizeof cred_home, "%s/.bitcoin", home) < sizeof cred_home)
        cred_roots[n_cred_roots++] = cred_home;
    if (o->data_dir && (size_t)snprintf(cred_own, sizeof cred_own, "%s/chain-credentials", o->data_dir) < sizeof cred_own)
        cred_roots[n_cred_roots++] = cred_own;
}

#ifdef GZP_TEST_BUILD
#define DUMPING (opt.test_dump_journal)
#else
#define DUMPING 0
#endif
static gzp_testping_t tp;
static gzp_datadir_t dir;
static gzp_api_t api;          /* the local API server (P5): one per process */
static gzp_wallet_t *wallet;

/* The wallet port's receive mark, kept sealed in the wallet's folder (storage 10.5). */
static int receive_mark_load(void *ctx, uint32_t *mark, int *missing)
{
    return gzp_wallet_receive_mark_read(ctx, mark, missing);
}
static int receive_mark_save(void *ctx, uint32_t mark) { return gzp_wallet_receive_mark_write(ctx, mark); }

static gzp_unlock_t unlock_tab; /* the unlocked storage's unlock.h table: the key port's seed source */
static gzp_wport_t wport;     /* host: the funding engine's wallet port (wport.h); a test member's payout port */

/* After a swap of chain sources: the wallet scan moves to the new set's source (rev415b M-1). */
static gz_network run_network;
static void scan_follows_swap(void *ctx, const gz_source_spec *src, size_t n)
{
    (void)ctx;
    (void)gzp_wport_scan_move(&wport, gzp_csrc_scan_source(src, n), run_network);
}

#ifdef GZP_TEST_BUILD
/* A member's payout wallet port (B9-1; exit.md 3.4, "one allocator"; d2-open.md 3.1 M-a), opened at its first
 * payout take, on the node's thread, never before: an INTERIM member and a release build open no wallet port and
 * start no chain scan for it (revb9a M-1). It reads only the receive chain's marks; no coin is planned or spent
 * through it. A failure is final for the run (logged once): no design-2 ready, never an index twice. */
static struct {
    const secp256k1_context *secp;
    gzw_network wnet;
    uint32_t burial;
    const gz_source_spec *src;   /* the chain source the scan reads; NULL with no chain (the receive chain invented) */
    gz_network net;
    int state;         /* 0 not opened yet, 1 open, -1 refused */
} pw;
static gzp_wport_t *payout_wport_get(void *ctx)
{
    (void)ctx;
    if (pw.state == 0) {
        gzp_wport_rmarks_t rmarks = {receive_mark_load, receive_mark_save, wallet};
        pw.state = -1;
        if (gzp_wport_open(&wport, pw.secp, &unlock_tab, pw.wnet, pw.burial) != 0) {
            gzp_log("member-payout-wallet unavailable why=open");
            return NULL;
        }
        if (gzp_wport_set_receive_marks(&wport, &rmarks) != 0) {
            gzp_log("member-payout-wallet unavailable why=receive-mark");
            return NULL;
        }
        gzp_wport_set_source_opts(&wport, &chain.opts);
        if (pw.src) gzp_wport_scan_start_source(&wport, pw.src, pw.net, 20);
        else gzp_wport_invent_receive(&wport);
        gzp_log("member-payout-wallet opened");
        pw.state = 1;
        api.payout_wport = &wport;   /* GET /wallet and the status show it from here on (local-api.md 18); never api.wport */
    }
    return pw.state == 1 ? &wport : NULL;
}
#endif

/* The wallet port's change mark, kept sealed in the wallet's folder (M-3). */
static int change_mark_load(void *ctx, uint32_t *mark, int *wide) { return gzp_wallet_change_mark_read(ctx, mark, wide); }
#ifdef GZP_TEST_BUILD
static int test_cut_after_mark; /* --test-cut-after-mark */
#endif
static int change_mark_save(void *ctx, uint32_t mark, int wide)
{
    int r = gzp_wallet_change_mark_write(ctx, mark, wide);
#ifdef GZP_TEST_BUILD
    /* a power cut once the mark is kept, before its index is used (follow-up
     * of the review of PR 91): what a disk keeps is put back, then SIGKILL */
    if (r == 0 && test_cut_after_mark) {
        printf("test-cut after=change-mark mark=%u\n", (unsigned)mark);
        fflush(stdout);
        gzp_pc_cut();
        kill(getpid(), SIGKILL);
    }
#endif
    return r;
}
static gzp_keys_t keys;        /* the key port's keys (keys.h) */
static gzp_pfile_t pfile;     /* member: the penalty file and the watcher's log (pfile.h, SL2-D1) */
static gzp_lwatch_t lwatch;   /* member: the locked watcher (lwatch.h) */
static const uint8_t *chain_genesis;

/* The key store: the test build's stand-in folder; no other build has one
 * yet (pfile.h), so it writes no penalty file and nobody watches while
 * locked (reason no_key_store). The host keeps no penalty file. */
static const char *key_store(const gzp_options_t *o)
{
    if (o->role == GZP_ROLE_HOST) return NULL;
#ifdef GZP_TEST_BUILD
    return o->test_key_store;
#else
    return NULL;
#endif
}

/* The locked watcher from the penalty file alone (SL2-D1), while locked. */
static void locked_watch_begin(const gzp_options_t *o)
{
    gzp_pfile_close(&pfile);
    if (gzp_pfile_open(&pfile, dir.dir, key_store(o), chain_genesis, 0) != 0) {
        gzp_log("lwatch penalty file unreadable");
        gzp_pfile_close(&pfile);
    }
    (void)gzp_lwatch_start(&lwatch, &pfile, &chain, o->test_commands);
    gzp_lwatch_to_api(&lwatch, &api);
}

static void locked_watch_end(void)
{
    gzp_lwatch_stop(&lwatch);
    gzp_pfile_close(&pfile);
    api.lw_runs = 0;
    api.lw_reason = NULL;
    api.lw_watching = 0;
    api.lw_take_out = 0;
    api.lw_unlock_by = 0;
    api.lw_payment_secret = 0;
    api.lw_left_out = 0;
}

/* Unlocked: the node's penalty file, made when missing (pfile.h). */
static int unlocked_pfile_open(const gzp_options_t *o)
{
    gzp_pfile_close(&pfile);
    if (gzp_pfile_open(&pfile, dir.dir, key_store(o), chain_genesis, 1) != 0) {
        fprintf(stderr, "gazpacho: cannot open the penalty file or its key store\n");
        return GZP_EXIT_DATA;
    }
    gzp_log("pfile open state=%s count=%llu", gzp_pfile_state_name(pfile.state), (unsigned long long)pfile.count);
    return 0;
}

#ifdef GZP_TEST_BUILD
/* --test-dump-journal: every batch and record of the journal, read only (the
 * stand-in's scan may cut a torn tail, as at any start). */
static int dump_journal(gzp_datadir_t *d, const gzp_options_t *o)
{
    gzp_store_t st;
    gzp_batch_t b;
    char err[200] = "";
    size_t i;
    if (!o->test_standin_store) {
        /* The sealed journal, read only, under the unlocked wallet's keys. */
        if (gzp_journal_dump(d->dir, wallet, err, sizeof err) != 0) {
            fprintf(stderr, "gazpacho: %s\n", err);
            return GZP_EXIT_DATA;
        }
        return 0;
    }
    if (gzp_standin_open(&st, d->dir, err, sizeof err) != 0) {
        fprintf(stderr, "gazpacho: %s\n", err);
        return GZP_EXIT_DATA;
    }
    st.ops->rewind(st.ctx);
    while (st.ops->next(st.ctx, &b)) {
        printf("journal-batch inc=%llu seq=%llu records=%zu\n", (unsigned long long)b.id.incarnation,
               (unsigned long long)b.id.sequence, b.n_records);
        for (i = 0; i < b.n_records; i++)
            printf("journal-record inc=%llu seq=%llu type=0x%08x len=%zu\n", (unsigned long long)b.id.incarnation,
                   (unsigned long long)b.id.sequence, (unsigned)b.records[i].type, b.records[i].bytes.len);
    }
    st.ops->close(st.ctx);
    fflush(stdout);
    return 0;
}
#endif

#ifdef GZP_TEST_BUILD
/* --test-append-batch: one batch through the store the unlock opened, under
 * its new incarnation, sequence 1. */
static int append_batch(const char *hex)
{
    size_t n = strlen(hex) / 2, at = 0, k = 0;
    uint8_t *b = malloc(n ? n : 1);
    gz_record_t recs[64];
    gzp_store_t st;
    gz_batch_id_t id;
    gz_batch_id_t done;
    int rc = GZP_EXIT_DATA;
    if (!b || !gzp_unhex(hex, n * 2, b, n) || gzp_wallet_take_store(wallet, &st) != 0) {
        free(b);
        return GZP_EXIT_USAGE;
    }
    while (at + 8 <= n && k < 64) {
        uint32_t t = gz_get_u32(b + at), l = gz_get_u32(b + at + 4);
        if (l > n - at - 8) break;
        recs[k].type = t;
        recs[k].bytes.data = b + at + 8;
        recs[k].bytes.len = l;
        k++;
        at += 8 + (size_t)l;
    }
    id.incarnation = gzp_journal_store_incarnation(&st);
    id.sequence = 1;
    if (at == n && st.ops->append(st.ctx, id, recs, k) == 0 && st.ops->complete(st.ctx, &done) == 1) rc = 0;
    st.ops->close(st.ctx);
    gzp_log("test-append-batch records=%zu status=%d", k, rc);
    free(b);
    return rc;
}
#endif
static void on_illegal(const char *msg, void *data)
{
    (void)data;
    gzp_log("secp-illegal-argument %s", msg ? msg : "");
}

/* The transport's own random type (noise.h): the system's source at each call. */
static void net_random(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    gzp_os_random(out, len);
}

/* The wallet's keys (docs/notes/keys.md): the key port over the unlocked
 * wallet's seed, taken through unlock.h's seed() (keys.md 9), and the first
 * receive address (BIP 86, account 0), derived from the seed privately and
 * publicly and checked against the payout script of receive index 0, which
 * comes from the account's public key alone. */
static int keys_open(const secp256k1_context *secp, gzw_network wnet, gzw_bip86_output *first)
{
    gzp_seed_source_t src;
    gzp_keys_err_t e;
    uint8_t spk[34];
    /* The seed is the unlocked storage layer's (storage 9.1), through
     * unlock.h: P8's merge blocker 1, done where #54 and #53 meet. */
    unlock_tab = gzp_wallet_unlock_api(wallet);
    src = gzp_keys_seed_from_unlock(&unlock_tab);
    if (!gzp_keys_init(&keys, secp, wnet, &src, &e)) {
        fprintf(stderr, e.why == GZP_KEYS_UNUSABLE ? "gazpacho: these words cannot be used with Gazpacho: make a new wallet\n"
                                                   : "gazpacho: cannot derive the wallet's keys\n");
        return GZP_EXIT_DATA;
    }
    if (!gzp_keys_wallet_output(&keys, 0, 0, first, &e) || !gzp_keys_payout_script(&keys, 0, spk, &e) ||
        memcmp(spk, first->script_pubkey, sizeof spk) != 0) {
        fprintf(stderr, "gazpacho: cannot derive the wallet's keys\n");
        return GZP_EXIT_DATA;
    }
    return 0;
}

/* The transport's static key (keys.md 4), from one source at the start and
 * at every re-key after a lock, so the unlock gives back the same key
 * (gzp_net_rekey): the host's long-term key on a host; on a member, its
 * process key, never used on the wire (every CONNECT brings its own
 * contribution key); in a test build with test engines, whose CONNECTs and
 * test pings name one key under any index, the lobby key at (0, 1). */
static int transport_key(const gzp_options_t *o, uint8_t priv[32])
{
    gzp_keys_err_t e;
    if (o->role == GZP_ROLE_HOST) {
        if (gzp_keys_host(&keys, priv, NULL, NULL, &e)) return 0;
#ifdef GZP_TEST_BUILD
    } else if (o->test_engines > 0) {
        if (gzp_keys_lobby_raw(&keys, 0, 1, priv, NULL, &e)) return 0;
#endif
    } else {
        if (gzp_keys_member_process(&keys, priv, NULL, &e)) return 0;
    }
    fprintf(stderr, "gazpacho: cannot derive the transport's key\n");
    return GZP_EXIT_DATA;
}

#ifdef GZP_TEST_BUILD
/* The wall clock the test steps read: the wallet's injected one under
 * --test-manual-clock, otherwise the real one. */
static int64_t wall_ms(void)
{
    struct timespec ts;
    if (wallet && gzp_wallet_test_clock(wallet) > 0) return gzp_wallet_test_clock(wallet);
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
#endif

#ifdef GZP_TEST_BUILD
/* Until the attempts gate takes a try, as a client obeying retry_after_s
 * would: one attempt a second, and a delay's end is rounded up to a whole
 * second (12.3), so up to 2 s after an answer. */
static void wait_gate(void)
{
    for (int i = 0; i < 30; i++) {
        gzp_unlock_result_t g;
        memset(&g, 0, sizeof g);
        gzp_wallet_attempts(wallet, wall_ms(), &g);
        if (g.status != GZP_UNLOCK_BUSY) return;
        if (gzp_wallet_test_clock(wallet) > 0) { /* the injected clock: moved, not waited for */
            gzp_wallet_test_clock_set(wallet, gzp_wallet_test_clock(wallet) + (int64_t)g.retry_after_s * 1000 + 50);
            continue;
        }
        struct timespec d = {(time_t)g.retry_after_s, 50000000L};
        nanosleep(&d, NULL);
    }
}

/* One job through the table, as the API's derivation thread and loop would. */
static int run_job(gzp_unlock_job_t *job)
{
    struct timespec d = {1, 100000000L}; /* one attempt a second */
    nanosleep(&d, NULL);
    wait_gate();
    gzp_wallet_begin(wallet, job);
    gzp_wallet_finish(wallet, job, wall_ms());
    return job->result.status;
}

/* --test-reveal-check: statuses only; every word is wiped here. */
static void reveal_check(const gzp_options_t *o)
{
    static gzp_unlock_job_t job, chk;
    uint8_t *pw = gz_sc_salloc(GZ_SC_PASS_IN_MAX + 1);
    static const int pos[3] = {1, 12, 24};
    int fd = pw ? open(o->test_passphrase_file, O_RDONLY | O_CLOEXEC) : -1;
    ssize_t r = fd >= 0 ? read(fd, pw, GZ_SC_PASS_IN_MAX + 1) : -1;
    size_t n;
    if (fd >= 0) close(fd);
    if (r < 0) {
        gz_sc_sfree(pw);
        return;
    }
    n = (size_t)r;
    if (n && pw[n - 1] == 10) n--;
    GZP_SECRET("passphrase", pw, n);
    memset(&job, 0, sizeof job);
    job.op = GZP_UNLOCK_OP_REVEAL;
    job.passphrase = pw;
    job.passphrase_len = n;
    int st = run_job(&job);
    int full = 1;
    for (int i = 0; i < GZP_UNLOCK_WORDS; i++) full &= job.words[i][0] != 0;
    gzp_log("test-reveal status=%s words=%d", gzp_unlock_status_name(st), full ? GZP_UNLOCK_WORDS : 0);
    memset(&chk, 0, sizeof chk);
    chk.op = GZP_UNLOCK_OP_WORDS_CHECK;
    chk.passphrase = pw;
    chk.passphrase_len = n;
    for (int i = 0; i < 3; i++) {
        chk.positions[i] = pos[i];
        memcpy(chk.words[i], job.words[pos[i] - 1], GZP_UNLOCK_WORD_MAX);
    }
    gzp_log("test-words-check right status=%s", gzp_unlock_status_name(run_job(&chk)));
    chk.result.status = 0;
    memcpy(chk.words[1], job.words[pos[0] - 1], GZP_UNLOCK_WORD_MAX); /* position 12 given word 1 */
    if (!strcmp(job.words[pos[0] - 1], job.words[pos[1] - 1])) snprintf(chk.words[1], GZP_UNLOCK_WORD_MAX, "zoo");
    gzp_log("test-words-check changed status=%s", gzp_unlock_status_name(run_job(&chk)));
    OPENSSL_cleanse(&job, sizeof job);
    OPENSSL_cleanse(&chk, sizeof chk);
    memset(&job, 0, sizeof job);
    job.op = GZP_UNLOCK_OP_REVEAL;
    job.passphrase = (const uint8_t *)"not this wallet's passphrase at all";
    job.passphrase_len = strlen("not this wallet's passphrase at all");
    st = run_job(&job);
    full = job.words[0][0] != 0;
    gzp_log("test-reveal wrong status=%s words=%d", gzp_unlock_status_name(st), full ? 1 : 0);
    OPENSSL_cleanse(&job, sizeof job);
    gz_sc_sfree(pw);
}
#endif

#ifdef GZP_TEST_BUILD
/* --test-check-forged (review B of PR 54, M1): a wrong CHECK, then keys.gzk
 * forged with this wallet's ids over another passphrase and a CHECK with
 * that passphrase. Statuses and the count only. */
static void check_forged(const gzp_options_t *o)
{
    static gzp_unlock_job_t job;
    static const char wrong[] = "not this wallet's passphrase at all";
    static const char forged[] = "the passphrase of a forged key file";
    gzp_unlock_result_t a;
    int st;
    memset(&job, 0, sizeof job);
    job.op = GZP_UNLOCK_OP_CHECK;
    job.passphrase = (const uint8_t *)wrong;
    job.passphrase_len = sizeof wrong - 1;
    gzp_log("test-check wrong status=%s", gzp_unlock_status_name(run_job(&job)));
    {
        uint8_t *pw = gz_sc_salloc(GZ_SC_PASS_IN_MAX + 1);
        int fd = pw ? open(o->test_passphrase_file, O_RDONLY | O_CLOEXEC) : -1;
        ssize_t r = fd >= 0 ? read(fd, pw, GZ_SC_PASS_IN_MAX + 1) : -1;
        size_t n = r > 0 ? (size_t)r : 0;
        if (fd >= 0) close(fd);
        if (n && pw[n - 1] == 10) n--;
        GZP_SECRET("passphrase", pw, n);
        memset(&job, 0, sizeof job);
        job.op = GZP_UNLOCK_OP_CHECK;
        job.passphrase = pw;
        job.passphrase_len = n;
        st = pw && r > 0 ? run_job(&job) : GZP_UNLOCK_NOT_CHECKED;
        memset(&a, 0, sizeof a);
        gzp_wallet_attempts(wallet, wall_ms(), &a);
        gzp_log("test-check right status=%s wrong_in_row=%u", gzp_unlock_status_name(st), a.wrong_in_row);
        if (pw) gz_sc_sfree(pw);
        memset(&job, 0, sizeof job);
        job.op = GZP_UNLOCK_OP_CHECK;
        job.passphrase = (const uint8_t *)wrong;
        job.passphrase_len = sizeof wrong - 1;
        (void)run_job(&job);
    }
    if (gzp_wallet_test_forge_keyfile(wallet, (const uint8_t *)forged, sizeof forged - 1) != 0) {
        gzp_log("test-check forged status=not-made wrong_in_row=0");
        return;
    }
    memset(&job, 0, sizeof job);
    job.op = GZP_UNLOCK_OP_CHECK;
    job.passphrase = (const uint8_t *)forged;
    job.passphrase_len = sizeof forged - 1;
    st = run_job(&job);
    /* The count as the answer gives it, from the attempts file: attempts() reports
     * the count only while the delay runs, and on a loaded server the delay can
     * be over before it is asked. */
    gzp_log("test-check forged status=%s wrong_in_row=%u", gzp_unlock_status_name(st), job.result.wrong_in_row);
    OPENSSL_cleanse(&job, sizeof job);
}
#endif

#ifdef GZP_TEST_BUILD
/* n ms later: on the injected clock (--test-manual-clock) it is moved by n,
 * so a round's timing is exactly the one asked for, however loaded the
 * server; otherwise a real sleep. */
static void sleep_ms(int64_t n)
{
    struct timespec d = {(time_t)(n / 1000), (long)(n % 1000) * 1000000L};
    if (n <= 0) return;
    if (gzp_wallet_test_clock(wallet) > 0) gzp_wallet_test_clock_set(wallet, gzp_wallet_test_clock(wallet) + n);
    else nanosleep(&d, NULL);
}

/* --test-delay-boundary (storage 12.3, found in PR 262): a wrong CHECK begun
 * late in a second (900 ms in, or earlier where the derivation is slow, such
 * as in a sanitizer build: by twice the last answer's time) and answered
 * within it, then a second wrong CHECK 5 ms into the next second, under 1 s
 * after the first began (so under 1 s after its answer). The attempts gate
 * and begin both refuse the second, and it is not counted. With the delay's
 * end rounded down the second was taken and counted. A round whose timing a
 * loaded server spoils (the answer past its second, or the second try 1 s or
 * more after the first began) is tried again, at most 20 times. Statuses,
 * counts and times only. */
static void delay_boundary(void)
{
    static gzp_unlock_job_t j;
    static const char bw[] = "not this wallet's passphrase, at the second's edge";
    int64_t at = 900; /* ms into the second the first CHECK begins */
    for (int round = 1; round <= 20; round++) {
        gzp_unlock_result_t gate;
        int64_t t0, t1, t2, t3;
        int st1, st2;
        unsigned n1, n2;
        wait_gate(); /* any delay before this round over */
        t0 = wall_ms();
        sleep_ms((1000 + at - t0 % 1000) % 1000);
        t0 = wall_ms();
        memset(&j, 0, sizeof j);
        j.op = GZP_UNLOCK_OP_CHECK;
        j.passphrase = (const uint8_t *)bw;
        j.passphrase_len = sizeof bw - 1;
        gzp_wallet_begin(wallet, &j);
        gzp_wallet_finish(wallet, &j, wall_ms());
        t1 = wall_ms();
        st1 = j.result.status;
        n1 = j.result.wrong_in_row;
        if (t1 / 1000 != t0 / 1000 || t0 % 1000 < at) {
            at = 980 - 2 * (t1 - t0);
            if (at < 0) at = 0;
            gzp_log("test-delay-boundary round=%d retry first_ms=%lld answer_ms=%lld", round, (long long)(t0 % 1000),
                    (long long)(t1 - t0));
            continue;
        }
        sleep_ms(1000 - t1 % 1000 + 5);
        t2 = wall_ms();
        memset(&gate, 0, sizeof gate);
        gzp_wallet_attempts(wallet, t2, &gate);
        memset(&j, 0, sizeof j);
        j.op = GZP_UNLOCK_OP_CHECK;
        j.passphrase = (const uint8_t *)bw;
        j.passphrase_len = sizeof bw - 1;
        gzp_wallet_begin(wallet, &j);
        gzp_wallet_finish(wallet, &j, wall_ms());
        t3 = wall_ms();
        st2 = j.result.status;
        memset(&j.result, 0, sizeof j.result);
        n2 = 0;
        {
            gzp_unlock_result_t after;
            memset(&after, 0, sizeof after);
            gzp_wallet_attempts(wallet, wall_ms(), &after);
            n2 = after.wrong_in_row;
        }
        if (t3 - t0 >= 1000 || t2 / 1000 == t1 / 1000) {
            gzp_log("test-delay-boundary round=%d retry first_ms=%lld second_after_ms=%lld", round,
                    (long long)(t0 % 1000), (long long)(t3 - t0));
            continue;
        }
        gzp_log("test-delay-boundary first=%s n=%u gate=%s begin=%s after=%u apart_ms=%lld crossed=%d",
                gzp_unlock_status_name(st1), n1, gzp_unlock_status_name(gate.status), gzp_unlock_status_name(st2),
                n2, (long long)(t3 - t0), t2 / 1000 != t1 / 1000);
        OPENSSL_cleanse(&j, sizeof j);
        return;
    }
    gzp_log("test-delay-boundary untimed");
}

/* The rearm (storage 12.3, review of PR 271, M-2): an attempt is counted
 * before its check, with a delay from its begin; when the check says wrong
 * the delay runs again from the answer, the later end kept. Here the
 * derivation is held 1.6 s, so a wrong CHECK begun 50 ms into second X is
 * answered in second X+1: its delay from the begin ends at X+2, the one from
 * the answer at X+3. A second wrong CHECK at X+2.400, under 1 s after the
 * answer, must be refused by the gate and by begin and not counted: it is
 * taken if the answer's moment reaches the rearm in whole seconds, rounded
 * down. Rounds a loaded server spoils are tried again, at most 10 times. */
static void delay_rearm(void)
{
    static gzp_unlock_job_t j;
    static const char bw[] = "not this wallet's passphrase, answered late";
    for (int round = 1; round <= 10; round++) {
        gzp_unlock_result_t gate, after;
        int64_t t0, t1, t2, t3;
        int st1, st2;
        unsigned n1;
        wait_gate();
        t0 = wall_ms();
        sleep_ms((1050 - t0 % 1000) % 1000);
        t0 = wall_ms();
        gzp_wallet_test_derive_delay(wallet, 1600);
        memset(&j, 0, sizeof j);
        j.op = GZP_UNLOCK_OP_CHECK;
        j.passphrase = (const uint8_t *)bw;
        j.passphrase_len = sizeof bw - 1;
        gzp_wallet_begin(wallet, &j);
        gzp_wallet_finish(wallet, &j, wall_ms());
        gzp_wallet_test_derive_delay(wallet, 0);
        t1 = wall_ms();
        st1 = j.result.status;
        n1 = j.result.wrong_in_row;
        /* the begin early in X (its delay ends at X+2), the answer (at least
         * t0 + 1.6 s, at most t1) in X+1 */
        if (t0 % 1000 >= 400 || t1 / 1000 != t0 / 1000 + 1) {
            gzp_log("test-delay-rearm round=%d retry begin_ms=%lld answer_ms=%lld", round, (long long)(t0 % 1000),
                    (long long)(t1 - t0));
            continue;
        }
        sleep_ms((t0 / 1000 + 2) * 1000 + 400 - wall_ms());
        t2 = wall_ms();
        memset(&gate, 0, sizeof gate);
        gzp_wallet_attempts(wallet, t2, &gate);
        memset(&j, 0, sizeof j);
        j.op = GZP_UNLOCK_OP_CHECK;
        j.passphrase = (const uint8_t *)bw;
        j.passphrase_len = sizeof bw - 1;
        gzp_wallet_begin(wallet, &j);
        gzp_wallet_finish(wallet, &j, wall_ms());
        t3 = wall_ms();
        st2 = j.result.status;
        memset(&after, 0, sizeof after);
        gzp_wallet_attempts(wallet, wall_ms(), &after);
        /* under 1 s after the answer's earliest moment, and past the begin's delay */
        if (t3 >= t0 + 1600 + 1000 || t2 < (t0 / 1000 + 2) * 1000) {
            gzp_log("test-delay-rearm round=%d retry since_begin_ms=%lld", round, (long long)(t3 - t0));
            continue;
        }
        gzp_log("test-delay-rearm first=%s n=%u answer_second=%lld gate=%s begin=%s after=%u since_begin_ms=%lld",
                gzp_unlock_status_name(st1), n1, (long long)(t1 / 1000 - t0 / 1000), gzp_unlock_status_name(gate.status),
                gzp_unlock_status_name(st2), after.wrong_in_row, (long long)(t2 - t0));
        OPENSSL_cleanse(&j, sizeof j);
        return;
    }
    gzp_log("test-delay-rearm untimed");
}
#endif

static const char *state_name(gzp_wallet_state_t s)
{
    return s == GZP_WALLET_NONE ? "none" : s == GZP_WALLET_LOCKED ? "locked" : "unlocked";
}

/* Come up locked and wait for the unlock (program.md 2, "Start order once
 * storage is encrypted"). The unlock path is the local interface (P5/P6,
 * program/unlock.h); gazpacho-test may unlock from --test-passphrase-file.
 * 0 once unlocked (storage open), -1 on a stop, or an exit status.
 * The passphrase is never logged: the output line gives the result only. */
#ifdef GZP_TEST_BUILD
/* --test-seed-check: seed() through the unlock.h table; results only, never
 * a byte of the seed. */
static void seed_check(int unlocked)
{
    gzp_unlock_t t = gzp_wallet_unlock_api(wallet);
    uint8_t s[64];
    int r, all_aa = 1, all_zero = 1;
    memset(s, 0xaa, sizeof s);
    r = t.seed(t.ctx, s);
    for (size_t i = 0; i < sizeof s; i++) {
        all_aa &= s[i] == 0xaa;
        all_zero &= s[i] == 0;
    }
    if (!unlocked) {
        gzp_log("test-seed locked rc=%d untouched=%d", r, all_aa);
        return;
    }
    gzp_log("test-seed unlocked rc=%d filled=%d", r, !all_aa && !all_zero);
    gzp_wallet_test_seed_fault(wallet, 1);
    memset(s, 0xaa, sizeof s);
    r = t.seed(t.ctx, s);
    all_zero = 1;
    for (size_t i = 0; i < sizeof s; i++) all_zero &= s[i] == 0;
    gzp_wallet_test_seed_fault(wallet, 0);
    gzp_log("test-seed fault rc=%d wiped=%d", r, all_zero);
    OPENSSL_cleanse(s, sizeof s);
}
#endif


/* The diagnostic mode's time limit while the wallet waits locked: checked
 * now, and again within 60 s while a timed on runs (diagnostics 3.1). */
static void locked_diag_tick(int *timeout)
{
    uint64_t now = gzp_mono_ms();
    gzpd_program_tick(now, gzp_wall_ms());
    if (gzpd_program_timed()) {
        int w = gzpd_program_timed_wait(now);
        if (*timeout < 0 || w < *timeout) *timeout = w;
    }
}

static int wait_unlocked(const gzp_options_t *o)
{
    gzp_log("wallet state=%s", state_name(gzp_wallet_state(wallet)));
#ifdef GZP_TEST_BUILD
    if (o->test_seed_check) seed_check(0);
#endif
    locked_watch_begin(o);
#ifdef GZP_TEST_BUILD
    if (o->test_passphrase_file && !o->test_stay_locked) {
        gzp_unlock_job_t job;
        gzp_unlock_result_t pre;
        uint8_t *pw = gz_sc_salloc(GZ_SC_PASS_IN_MAX + 1); /* guarded, wiped when freed (8.4) */
        size_t n = 0;
        int fd = pw ? open(o->test_passphrase_file, O_RDONLY | O_CLOEXEC) : -1;
        ssize_t r = fd >= 0 ? read(fd, pw, GZ_SC_PASS_IN_MAX + 1) : -1;
        if (fd >= 0) close(fd);
        if (r < 0 || (size_t)r > GZ_SC_PASS_IN_MAX) {
            gz_sc_sfree(pw);
            fprintf(stderr, "gazpacho: cannot read the passphrase file\n");
            return GZP_EXIT_DATA;
        }
        n = (size_t)r;
        if (n && pw[n - 1] == 10) n--;
        GZP_SECRET("passphrase", pw, n);
        memset(&job, 0, sizeof job);
        job.op = gzp_wallet_state(wallet) == GZP_WALLET_NONE ? GZP_UNLOCK_OP_CREATE : GZP_UNLOCK_OP_UNLOCK;
        job.passphrase = pw;
        job.passphrase_len = n;
        gzp_wallet_attempts(wallet, wall_ms(), &pre);
        /* One attempt a second, right or wrong (local-api.md 4.3): a test
         * restarting at once waits that second out, as a client would; a
         * delay after wrong passphrases is reported, not waited for. */
        /* Within the five free tries the only wait is that second (an attempt
         * a killed start counted before its check, 12.3, included). */
        if (pre.status == GZP_UNLOCK_BUSY && pre.wrong_in_row < 5 && pre.retry_after_s <= 2) {
            struct timespec d = {(time_t)pre.retry_after_s, 100000000L};
            nanosleep(&d, NULL);
            gzp_wallet_attempts(wallet, wall_ms(), &pre);
        }
        if (pre.status != GZP_UNLOCK_OK) {
            job.result = pre;
        } else {
            gzp_wallet_begin(wallet, &job);
            gzp_wallet_finish(wallet, &job, wall_ms());
        }
        if (o->test_start_as_restore && job.op == GZP_UNLOCK_OP_UNLOCK &&
            job.result.status == GZP_UNLOCK_FILES_BEHIND) {
            /* --test-start-as-restore: files behind, then the start as a
             * restore with the same passphrase (storage 6.3 step 4), as the
             * local interface's start-as-restore asks. */
            gzp_log("unlock op=unlock status=%s wrong_in_row=%u attempts_left=%u retry_after_s=%u reason=%s",
                    gzp_unlock_status_name(job.result.status), job.result.wrong_in_row, job.result.attempts_left,
                    job.result.retry_after_s, job.result.reason ? job.result.reason : "-");
            memset(&job.result, 0, sizeof job.result);
            job.op = GZP_UNLOCK_OP_START_AS_RESTORE;
            (void)run_job(&job);
        }
        gz_sc_sfree(pw);
#ifdef GZP_TEST_BUILD
        if (job.words[0][0]) { /* the words of a set-up: one line, space-separated (8.3) */
            char all[GZP_UNLOCK_WORDS * (GZP_UNLOCK_WORD_MAX + 1) + 1];
            size_t at = 0;
            for (int i = 0; i < GZP_UNLOCK_WORDS && job.words[i][0]; i++)
                at += (size_t)snprintf(all + at, sizeof all - at, "%s%s", i ? " " : "", job.words[i]);
            GZP_SECRET_STR("words", all);
            OPENSSL_cleanse(all, sizeof all);
        }
#endif
        OPENSSL_cleanse(job.words, sizeof job.words);
        gzp_log("unlock op=%s status=%s wrong_in_row=%u attempts_left=%u retry_after_s=%u reason=%s",
                job.op == GZP_UNLOCK_OP_CREATE              ? "create"
                : job.op == GZP_UNLOCK_OP_START_AS_RESTORE ? "start_as_restore"
                                                           : "unlock",
                gzp_unlock_status_name(job.result.status),
                job.result.wrong_in_row, job.result.attempts_left, job.result.retry_after_s,
                job.result.reason ? job.result.reason : "-");
        locked_watch_end();
        if (job.result.status != GZP_UNLOCK_OK) return GZP_EXIT_LOCKED_OUT;
        gzp_log("wallet state=%s", state_name(gzp_wallet_state(wallet)));
        if (api.srv) gz_api_unlocked(api.srv); /* the socket token, as at any unlock (storage 12.2) */
        if (o->test_reveal_check) reveal_check(o);
        if (o->test_seed_check) seed_check(1);
        if (o->test_delay_boundary) {
            /* --test-manual-clock: both run on the injected clock, started at
             * the real one (the attempts file holds real seconds) and moved
             * only by them, so no round is spoilt by a loaded server. */
            if (o->test_manual_clock) gzp_wallet_test_clock_set(wallet, wall_ms());
            delay_boundary();
            delay_rearm();
            gzp_wallet_test_clock_set(wallet, 0);
        }
        if (o->test_check_forged) {
            /* review A's L3: right after check_forged's last wrong CHECK, begin
             * at once, inside that answer's delay */
            static gzp_unlock_job_t bj;
            gzp_unlock_result_t b0, b1;
            static const char bw[] = "not this wallet's passphrase, in the delay";
            {
                /* A finish taken late (the API's loop takes the job when it next
                 * runs): the wrong answer's delay runs from the answer, so a try
                 * after it is checked, whenever the finish ran. */
                struct timespec d1 = {1, 200000000L}, d2 = {2, 200000000L};
                uint8_t *pw = gz_sc_salloc(GZ_SC_PASS_IN_MAX + 1);
                int fd = pw ? open(o->test_passphrase_file, O_RDONLY | O_CLOEXEC) : -1;
                ssize_t r = fd >= 0 ? read(fd, pw, GZ_SC_PASS_IN_MAX + 1) : -1;
                size_t n = r > 0 ? (size_t)r : 0;
                if (fd >= 0) close(fd);
                if (n && pw[n - 1] == 10) n--;
                GZP_SECRET("passphrase", pw, n);
                nanosleep(&d1, NULL);
                wait_gate();
                memset(&bj, 0, sizeof bj);
                bj.op = GZP_UNLOCK_OP_CHECK;
                bj.passphrase = (const uint8_t *)bw;
                bj.passphrase_len = sizeof bw - 1;
                gzp_wallet_begin(wallet, &bj);
                nanosleep(&d2, NULL);
                gzp_wallet_finish(wallet, &bj, wall_ms());
                memset(&bj, 0, sizeof bj);
                bj.op = GZP_UNLOCK_OP_CHECK;
                bj.passphrase = pw;
                bj.passphrase_len = n;
                if (pw && r > 0) {
                    gzp_wallet_begin(wallet, &bj);
                    gzp_wallet_finish(wallet, &bj, wall_ms());
                }
                gzp_log("test-deferred-finish right status=%s", gzp_unlock_status_name(bj.result.status));
                if (pw) gz_sc_sfree(pw);
                OPENSSL_cleanse(&bj, sizeof bj);
            }
            check_forged(o);
            /* The delay's end is kept in whole seconds, rounded up (12.3): it
             * lasts 1 to 2 s from the wrong answer. A begin "at once" is inside
             * it unless a slow moment between (a loaded server) eats that time,
             * and a begin past the delay is counted. So: begin with at least
             * 300 ms of the delay left; otherwise wait it out (run_job's second),
             * arm it again with another wrong CHECK and look again. */
            for (int tries = 0;; tries++) {
                int64_t now = wall_ms();
                memset(&b0, 0, sizeof b0);
                gzp_wallet_attempts(wallet, now, &b0);
                int64_t left = b0.status == GZP_UNLOCK_BUSY ? (now / 1000 + (int64_t)b0.retry_after_s) * 1000 - now : 0;
                if (left >= 300 || tries == 10) break;
                memset(&bj, 0, sizeof bj);
                bj.op = GZP_UNLOCK_OP_CHECK;
                bj.passphrase = (const uint8_t *)bw;
                bj.passphrase_len = sizeof bw - 1;
                (void)run_job(&bj);
            }
            memset(&bj, 0, sizeof bj);
            bj.op = GZP_UNLOCK_OP_CHECK;
            bj.passphrase = (const uint8_t *)bw;
            bj.passphrase_len = sizeof bw - 1;
            gzp_wallet_begin(wallet, &bj);
            gzp_wallet_finish(wallet, &bj, wall_ms());
            memset(&b1, 0, sizeof b1);
            gzp_wallet_attempts(wallet, wall_ms(), &b1);
            gzp_log("test-begin-in-delay status=%s before=%u after=%u", gzp_unlock_status_name(bj.result.status),
                    b0.wrong_in_row, b1.wrong_in_row);
        }
        return 0;
    }
#else
    (void)o;
#endif
    /* Locked until the local interface's sign-in or set-up opens storage
     * (unlock.h): nothing of the journal is read and no peer is listened for
     * or connected to meanwhile. Without the interface, until a stop. */
    gzp_log("locked: waiting for the local interface");
    if (!o->no_interface) {
        size_t cap = 1 + 2 + gzp_api_max_fds(&api), n, m;
        struct pollfd *fds = calloc(cap, sizeof *fds);
        int t = -1, rc = -1;
        if (!fds) return GZP_EXIT_FAILED;
        gzp_api_node_starting(&api); /* no node: the API's held calls are answered */
        while (!stop_flag) {
            if (gzp_wallet_state(wallet) == GZP_WALLET_UNLOCKED) {
                gzp_log("wallet state=unlocked");
                rc = 0;
                break;
            }
            fds[0].fd = stop_pipe[0];
            fds[0].events = POLLIN;
            fds[0].revents = 0;
            n = gzp_api_pollfds(&api, fds + 1, cap - 1 - 2, &t);
            m = gzp_lwatch_pollfds(&lwatch, fds + 1 + n, 2, &t);
            locked_diag_tick(&t); /* the time limit holds while locked too (diagnostics 3.1) */
            if (poll(fds, (nfds_t)(1 + n + m), t) < 0 && errno != EINTR) break;
            if (fds[0].revents) break;
            gzp_api_dispatch(&api, fds + 1, n);
            gzp_lwatch_dispatch(&lwatch, fds + 1 + n, m);
        }
        free(fds);
        locked_watch_end();
        return rc;
    }
    while (!stop_flag) {
        struct pollfd pf[3];
        int t = -1;
        size_t m;
        pf[0].fd = stop_pipe[0];
        pf[0].events = POLLIN;
        pf[0].revents = 0;
        m = gzp_lwatch_pollfds(&lwatch, pf + 1, 2, &t);
        locked_diag_tick(&t); /* the time limit holds while locked too (diagnostics 3.1) */
        if (poll(pf, (nfds_t)(1 + m), t) < 0 && errno != EINTR) break;
        if (pf[0].revents) break;
        gzp_lwatch_dispatch(&lwatch, pf + 1, m);
    }
    locked_watch_end();
    return -1; /* stopped while locked */
}

/* Storage 8.3 (review A of PR 54, M2): no core dumps and no same-user
 * ptrace, before any file is read; locked pages up to the hard limit. The
 * main process holds MSK, the seed and keys derived from them. */
static void no_dumps(void)
{
    struct rlimit rl = {0, 0};
    (void)setrlimit(RLIMIT_CORE, &rl);
#ifdef __linux__
    (void)prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
#endif
    if (getrlimit(RLIMIT_MEMLOCK, &rl) == 0 && rl.rlim_cur < rl.rlim_max) {
        rl.rlim_cur = rl.rlim_max;
        (void)setrlimit(RLIMIT_MEMLOCK, &rl);
    }
}

int main(int argc, char **argv)
{
    gzp_options_t opt;
    secp256k1_context *secp = NULL;
    uint8_t priv[32], rseed[32];
    gzp_net_limits_t lim;
    gz_net_random_t rnd;
    gzp_net_events_t nev;
    gz_network network;
    gzw_network wnet;
    gzw_bip86_output first;
    struct sigaction sa;
    char hex[67];
    const uint8_t *chain_hash;
    int rc, i, restarts = 0, have_net = 0, have_dir = 0, stopped = 0, have_api = 0, chain_open = 1;

    no_dumps();

#ifdef GZ_SOLO_TEST_BUILD
    /* gazpacho-test-solo alone (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7): this program means the test
     * builds' own copies of the signer and of the funding library, and with them of core/tree. Each copy's mark
     * is in no library people install, so this program links against none of those. */
    if (gz_sg_solo_copy() != 3u || gz_fund_solo_copy() != 3u) {
        fprintf(stderr, "gazpacho-test-solo: not the test copies of the libraries\n");
        return 2;
    }
#endif

    /* The KDF helper (storage 8.4): this program, started by itself with a
     * socket on its standard input; it derives one key and exits. */
    if (argc == 2 && !strcmp(argv[1], "--gz-kdf-helper")) {
#ifdef GZP_TEST_BUILD
        /* gazpacho-test's helper takes its parent's test floor (--test-kdf-floor). */
        if (getenv("GZP_TEST_KDF_FLOOR")) gz_sc_test_set_floor(1, 8);
#endif
        return gz_sc_helper_main(0);
    }
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        gzp_usage();
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "diag"))
        return gzp_diag_cli(argc, argv); /* the command line of diagnostics 3.3: a client of the local socket */
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        /* diagnostics.md 3.2: the build default is said here; never on
         * mainnet whatever it is (gzp_diag_default_on). */
        printf("gazpacho 0.1.0 diagnostics_default=%s\n", gzp_diag_build_default() ? "on" : "off");
        return 0;
    }
    if ((rc = gzp_options_parse(&opt, argc, argv)) != 0) return rc;
#ifdef GZP_TEST_BUILD
    gzp_secrets_open(opt.test_secrets_fd); /* checked a pipe on regtest by the parse (8.3) */
    gzp_secrets_leak(opt.test_diag_leak);  /* only with the pipe, so regtest only (8.3's planted leak) */
#endif
    gzp_log_set_name(opt.name);
#ifdef GZP_TEST_BUILD
    {
        struct rlimit cl;
        int d = -1;
#ifdef __linux__
        d = prctl(PR_GET_DUMPABLE, 0, 0, 0, 0);
#endif
        if (getrlimit(RLIMIT_CORE, &cl) != 0) cl.rlim_cur = (rlim_t)-1;
        gzp_log("process dumpable=%d core=%llu", d, (unsigned long long)cl.rlim_cur);
    }
#endif
#ifdef GZP_TEST_BUILD
    if (opt.test_regtest) gz_network_allow_regtest(true); /* the local test chain (P4.6) */
#endif
    if (!gz_network_from_name(opt.network, &network) || !gz_network_is_test(network) ||
        !gzw_network_from_name(opt.network, &wnet) || wnet == GZW_NET_MAINNET) {
        fprintf(stderr, "gazpacho: refusing network %s\n", opt.network);
        return GZP_EXIT_USAGE;
    }
    chain_hash = network == GZ_NET_SIGNET ? GZ_LN_CHAIN_SIGNET
               : network == GZ_NET_TESTNET4 ? GZ_LN_CHAIN_TESTNET4 : NULL;
#ifdef GZP_TEST_BUILD
    if (network == GZ_NET_REGTEST) chain_hash = GZ_LN_CHAIN_REGTEST; /* the local test chain (P4.6) */
#endif
    if (!chain_hash) {
        fprintf(stderr, "gazpacho: refusing network %s (signet or testnet4)\n", opt.network);
        return GZP_EXIT_USAGE;
    }

    if (pipe(stop_pipe) != 0 || fcntl(stop_pipe[0], F_SETFL, O_NONBLOCK) != 0 ||
        fcntl(stop_pipe[1], F_SETFL, O_NONBLOCK) != 0 || fcntl(stop_pipe[0], F_SETFD, FD_CLOEXEC) != 0 ||
        fcntl(stop_pipe[1], F_SETFD, FD_CLOEXEC) != 0) {
        fprintf(stderr, "gazpacho: cannot make the stop pipe\n");
        return GZP_EXIT_FAILED;
    }
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    /* Output lines go to whatever reads standard output; if it goes away the
     * program carries on (review of PR 27, M4). Sockets use MSG_NOSIGNAL. */
    signal(SIGPIPE, SIG_IGN);

    /* The chain first: a server on another network, or one that cannot be
     * reached, stops the start before anything is written to the data folder
     * (review of PR 50, L1). Not for --test-dump-journal, which reads only. */
    if (opt.no_chain || DUMPING) {
        gzp_chain_none(&chain, network);
        gzp_log("chain off");
    } else {
        gzp_chain_limits_t lim;
        memset(&lim, 0, sizeof lim);
#ifdef GZP_TEST_BUILD
        lim.small = opt.test_chain_small;
        lim.watches = (uint32_t)opt.test_chain_watches;
        lim.backlog = (size_t)opt.test_chain_backlog;
#endif
        gzp_chain_opts_t copts;
        memset(&copts, 0, sizeof copts);
#ifdef GZP_TEST_BUILD
        copts.monitor_ms = (uint32_t)opt.test_chain_monitor_ms;
#endif
        credential_roots(&opt);
        copts.cred_roots = cred_roots;
        copts.n_cred_roots = n_cred_roots;
        if ((rc = chain_sources(&opt, network)) != 0) return rc;
        copts.accept_one = chain_src_accept_one;
        if ((rc = gzp_chain_open_sources(&chain, chain_src, n_chain_src, network, opt.chain_poll_ms, &lim,
                                         &copts)) != 0)
            return rc;
        gzp_csrc_set_meta(&chain, chain_src_version, chain_src_accept_one, opt.n_chain_urls == 0);
        chain.on_swap = scan_follows_swap;
        run_network = network;
        if (gzp_chain_operators(chain_src, n_chain_src) == 1)
            gzp_log("chain-one-source accepted=%d limit=\"%s\"", chain_src_accept_one, GZP_ONE_SOURCE_LIMIT);
    }

#ifdef GZP_TEST_BUILD
    if (opt.test_dump_journal)
        rc = gzp_datadir_open_readonly(&dir, opt.data_dir, opt.role == GZP_ROLE_HOST ? "host" : "member", opt.network);
    else
#endif
    rc = gzp_datadir_open(&dir, opt.data_dir, opt.role == GZP_ROLE_HOST ? "host" : "member", opt.network);
    if (rc) {
        gzp_chain_close(&chain);
        return rc;
    }
    have_dir = 1;
    /* The diagnostic trace (spec/diagnostics.md 3): its mode is decided now,
     * the writer started if on; it never stops the program. Not for the
     * read-only dumps. */
#ifdef GZP_TEST_BUILD
    if (opt.test_diag_limit_ms) gzpd_test_limit_ms((uint64_t)opt.test_diag_limit_ms);
#endif
    if (!opt.test_dump_journal && !opt.test_diag_dump)
        (void)gzpd_program_start(opt.diagnostics, opt.network, dir.dir, chain_hash, opt.role, gzp_wall_ms(),
                                 gzp_mono_ms());
    {
        /* The chain open's requests, made before the writer could start. */
        uint64_t lost = gzpc_early_end();
        if (lost) gzp_log("diag chain-open requests-not-kept=%llu", (unsigned long long)lost);
        /* The tip the chain open read, the first chain.tip. */
        if (chain.active && chain.have_tip) gzpc_tip(chain.tip.height, chain.tip.hash, GZ_CHAIN_OK);
        /* The export manifest's settings summary (12.3): counts and modes only. */
        gzpd_program_settings(chain.active ? n_chain_src : 0, !opt.no_interface);
    }
#ifdef GZP_TEST_BUILD
    if (opt.test_diag_plant && !opt.test_dump_journal && !opt.test_diag_dump) gzpd_test_plant();
#endif

    /* The folder lock is held; come up locked (storage 8.1). Nothing of the
     * journal is read, and nothing listens or connects, before the unlock. */
    {
        char self[GZP_PATH_MAX];
        ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
        if (sl <= 0) {
            fprintf(stderr, "gazpacho: cannot find this program for the KDF helper\n");
            rc = GZP_EXIT_FAILED;
            goto out;
        }
        self[sl] = 0;
        if ((rc = gzp_wallet_open(&wallet, dir.dir, chain_hash, self)) != 0) goto out;
    }
#ifdef GZP_TEST_BUILD
    if (opt.test_kdf_floor) gzp_wallet_test_kdf_floor(wallet);
    if (opt.test_dump_journal) gzp_wallet_test_keys_only(wallet);
    if (opt.test_kill_at) gzp_store_test_kill_at((unsigned)opt.test_kill_at);
    if (opt.test_cut_after_mark) {
        gzp_store_test_power_cut();
        test_cut_after_mark = 1;
    }
    if (opt.test_cut_after_derive && wallet) {
        gzp_store_test_power_cut();
        gzp_wallet_test_cut_after_derive(wallet);
    }
    if (opt.test_power_cut_at) {
        gzp_store_test_power_cut();
        gzp_store_test_kill_at((unsigned)opt.test_power_cut_at);
    }
    if (opt.test_restore_from && !opt.test_standin_store) gzp_wallet_test_restore_from(wallet, opt.test_restore_from);
    if (opt.test_entropy_hex && gzp_wallet_test_entropy(wallet, opt.test_entropy_hex) != 0) {
        fprintf(stderr, "gazpacho: --test-entropy-hex takes 64 hex digits\n");
        rc = GZP_EXIT_USAGE;
        goto out;
    }
#endif
    /* The local interface (P5) opens now, with the folder lock held and the
     * wallet locked: its sign-in and set-up drive the wallet (unlock.h over
     * store_unlock.c), and the locked wait serves it. It outlives every
     * incarnation, as the transport does (B3). */
    if ((rc = gzp_api_open(&api, &opt, &dir, network == GZ_NET_TESTNET4 ? "testnet4" : "signet", &chain)) != 0) goto out;
    have_api = 1;
    chain_genesis = chain_hash;
    rc = wait_unlocked(&opt);
    if (rc == -1) {
        rc = 0;
        stopped = 1;
        goto out;
    }
    if (rc) goto out;
#ifdef GZP_TEST_BUILD
    if (opt.test_dump_journal) {
        rc = dump_journal(&dir, &opt);
        goto out;
    }
    if (opt.test_diag_dump) {
        gz_sc_unlocked_t *u = gzp_wallet_sc_unlocked(wallet);
        rc = u && gzpd_test_dump(u->vault, dir.dir) == 0 ? 0 : GZP_EXIT_DATA;
        goto out;
    }
    if (opt.test_append_batch) {
        rc = append_batch(opt.test_append_batch);
        goto out;
    }
#endif

    secp = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gzp_os_random(rseed, sizeof rseed);
    /* The signing engine validates every value before the library sees it:
     * an illegal argument is reported, never an abort (signing.h). */
    if (secp) secp256k1_context_set_illegal_callback(secp, on_illegal, NULL);
    if (!secp || !secp256k1_context_randomize(secp, rseed)) {
        fprintf(stderr, "gazpacho: cannot set up secp256k1\n");
        rc = GZP_EXIT_FAILED;
        goto out;
    }
    OPENSSL_cleanse(rseed, sizeof rseed);
    /* The key port over the unlocked seed (keys.md 9), then the transport's
     * key from it (keys.md 4). A host's own pairs on 2' (keys.md K2). AT_JOIN
     * (gzp.h, 0): a member's round secrets only from the scoped table; a host
     * derives its own pairs for every round it proposes (integration F4). */
    if ((rc = keys_open(secp, wnet, &first)) != 0) goto out;
    gzp_keys_set_role(&keys, opt.role == GZP_ROLE_HOST, opt.member_signing == 0);
    if ((rc = transport_key(&opt, priv)) != 0) goto out;
    gzp_log("wallet network=%s first-address=%s", opt.network, first.address);

#ifdef GZP_TEST_BUILD
    if (opt.test_sweep || opt.test_spend_coin) {
        uint8_t to[64];
        size_t to_len = sizeof first.script_pubkey;
        memcpy(to, first.script_pubkey, to_len);
        if (opt.test_sweep_to) {
            size_t hl = strlen(opt.test_sweep_to);
            to_len = hl / 2;
            if (hl % 2 || to_len < 4 || to_len > sizeof to) to_len = 0;
            for (size_t k = 0; k < to_len; k++) {
                unsigned v;
                if (sscanf(opt.test_sweep_to + 2 * k, "%2x", &v) != 1) to_len = 0;
                else to[k] = (uint8_t)v;
            }
        }
        OPENSSL_cleanse(priv, sizeof priv);
        if (opt.role != GZP_ROLE_HOST || !to_len) {
            fprintf(stderr, "gazpacho: --test-sweep: a host, and a destination script\n");
            rc = GZP_EXIT_USAGE;
            goto out;
        }
        if (opt.test_spend_coin) {
            gzp_spend_in_t sp = {&unlock_tab, secp, wnet, opt.test_spend_coin, to, to_len, 100,
                                 opt.test_never_fund ? &chain : NULL};
            rc = gzp_spend_coin(&sp);
            goto out;
        }
        gzp_sweep_in_t sw = {dir.dir, wallet, &keys, secp, (uint32_t)opt.test_sweep, opt.test_sweep_force,
                             opt.test_owed, to, to_len, 100};
        rc = gzp_sweep_run(&sw);
        goto out;
    }
#endif
    if (opt.check_chain) {
        OPENSSL_cleanse(priv, sizeof priv);
        if (chain.active) gzp_chain_show_outputs(&chain, first.script_pubkey, sizeof first.script_pubkey);
        rc = 0;
        goto out;
    }

    /* The host's coins, for the funding engine (wport.h; P4.6): read once, at the start. */
    if (opt.role == GZP_ROLE_HOST) {
        if (gzp_wport_open(&wport, secp, &unlock_tab, wnet, ex.funding_burial) != 0) {
            OPENSSL_cleanse(priv, sizeof priv);
            fprintf(stderr, "gazpacho: cannot open the wallet's coins\n");
            rc = GZP_EXIT_DATA;
            goto out;
        }
        if (wallet) {
            gzp_wport_marks_t marks = {change_mark_load, change_mark_save, wallet};
            if (gzp_wport_set_marks(&wport, &marks) != 0) {
                OPENSSL_cleanse(priv, sizeof priv);
                fprintf(stderr, "gazpacho: cannot read the wallet's change mark\n");
                rc = GZP_EXIT_DATA;
                goto out;
            }
            /* The payout floor (exit.md 3.4; rev286a M-1): one past the highest payout index in the
             * journal or the guard's payout_high. The node tells it at its resume (node.h payout_floor,
             * executor.c port_payout_floor); until then no receive index is given, so an import or a
             * restore that lost receive.gzm never hands out an index promised as a payout script. */
            gzp_wport_wait_payout_floor(&wport);
#ifdef GZP_TEST_BUILD
            wport.no_block_poll = opt.test_no_block_poll;
#endif
            gzp_wport_rmarks_t rmarks = {receive_mark_load, receive_mark_save, wallet};
            if (gzp_wport_set_receive_marks(&wport, &rmarks) != 0) {
                OPENSSL_cleanse(priv, sizeof priv);
                fprintf(stderr, "gazpacho: cannot read the wallet's receive mark\n");
                rc = GZP_EXIT_DATA;
                goto out;
            }
        }
        gzp_wport_require_marks(&wport);
        wport.speedup = opt.speed_up_output;   /* host only (owner decision 17c) */
        if (chain.active) {
            wport.mempool_min = gzp_chain_mempool_min;
            wport.mempool_ctx = &chain;
            chain.mempool_answer = gzp_wport_mempool_answer;
            chain.mempool_ctx = &wport;
            wport.tip_known = gzp_chain_tip_known;
            wport.tip_ctx = &chain;
        }
        gzp_wport_set_source_opts(&wport, &chain.opts);
        if (chain.active) gzp_wport_scan_start_source(&wport, scan_source(), network, 20);
#ifdef GZP_TEST_BUILD
        else gzp_wport_invent(&wport);
#endif
        ex.wallet_port = &wport.port;
        ex.wport = &wport;
    }
#ifdef GZP_TEST_BUILD
    /* A member's receive allocator for design-2 payout indexes (B9-1): opened at the first take only (an
     * INTERIM lobby never takes one), in test builds only until B9b turns switch S-A on (revb9a M-1). */
    if (opt.role == GZP_ROLE_MEMBER && wallet) {
        pw.secp = secp;
        pw.wnet = wnet;
        pw.burial = ex.funding_burial;
        pw.src = chain.active ? scan_source() : NULL;
        pw.net = network;
        ex.payout_wport_get = payout_wport_get;
        ex.payout_wport_ctx = &pw;
    }
#endif
#ifdef GZP_TEST_BUILD
    /* --test-plan-once SAT: one plan paying the first address, its change
     * index and the mark printed, the plan released unsigned, then stop */
    if (opt.test_plan_once && opt.role == GZP_ROLE_HOST) {
        static uint8_t ptx[GZ_FUND_MAX_TX];
        gz_fund_prevout_t pv[GZ_FUND_MAX_INPUTS];
        size_t pl = 0, np = 0;
        int ok = wport.port.plan(wport.port.ctx, (uint64_t)opt.test_plan_once, first.script_pubkey, 100, NULL, ptx,
                                 sizeof ptx, &pl, pv, GZ_FUND_MAX_INPUTS, &np);
        printf("test-plan ok=%d change=%u mark=%u\n", ok, ok ? (unsigned)wport.plans[0].info.change_index : 0u,
               (unsigned)wport.mark);
        if (ok) wport.port.release(wport.port.ctx, ptx, pl);
        fflush(stdout);
        OPENSSL_cleanse(priv, sizeof priv);
        rc = 0;
        goto out;
    }
#endif

    /* The transport (peers.h). Nothing listens or connects until the start. */
    lim.handshake_ms = opt.handshake_ms;
    lim.recv_ms = opt.recv_ms;
    lim.send_ms = opt.send_ms;
    lim.ping_ms = opt.ping_ms;
    lim.pong_ms = opt.pong_ms;
    lim.max_per_address = opt.max_per_address;
    lim.max_queue = opt.max_queue;
    lim.max_conns = (unsigned)opt.test_max_conns;
#ifdef GZP_TEST_BUILD
    lim.frame_log = opt.test_frame_log;
#endif
    rnd.fill = net_random;
    rnd.ctx = NULL;
    memset(&nev, 0, sizeof nev); /* the executor sets the events */
    i = gzp_net_init(&net, secp, priv, rnd, chain_hash, &lim, opt.reconnect_ms, &nev);
    OPENSSL_cleanse(priv, sizeof priv);
    if (i != 0) {
        fprintf(stderr, "gazpacho: the transport refused its configuration\n");
        rc = GZP_EXIT_DATA;
        goto out;
    }
    have_net = 1;
    net.key_fn = gzp_keys_net_fn;
    net.key_ctx = &keys;
    gzp_hex(net.pub, 33, hex);
    if (opt.role == GZP_ROLE_HOST) {
        gzp_net_set_listen(&net, opt.listen_host, opt.listen_port);
        gzp_log("host key=%s", hex);
    } else {
#ifdef GZP_TEST_BUILD
        if (opt.test_engines > 0) /* the test engines' single key is the one on the wire */
            gzp_log("member key=%s host-peer=%016llx", hex, (unsigned long long)gzp_peer_id(opt.connect_key));
        else
#endif
            /* A member's process key is never on the wire: not shown (crypto review of #53, L1). */
            gzp_log("member transport-key=process host-peer=%016llx", (unsigned long long)gzp_peer_id(opt.connect_key));
    }

    /* Discovery (disc.h): bit 449 in our init and kinds 129 to 135, both
     * roles; the hosts a member polls. */
    disc = gzp_disc_new(opt.role == GZP_ROLE_HOST, &net, chain.active ? &chain : NULL, net.pub);
    if (!disc) {
        fprintf(stderr, "gazpacho: discovery could not start\n");
        rc = GZP_EXIT_DATA;
        goto out;
    }
    for (i = 0; i < opt.n_disc_hosts; i++) {
        uint8_t dk[33];
        char da[80];
        if (!gzp_api_parse_host(opt.disc_hosts[i], dk, da, sizeof da) ||
            gzp_disc_add_host(disc, dk, da, opt.disc_chosen[i], 1) != 0) {
            fprintf(stderr, "gazpacho: --disc-host %s: not a host key and address\n", opt.disc_hosts[i]);
            rc = GZP_EXIT_USAGE;
            goto out;
        }
    }
    ex.disc = disc;
    api.disc = disc;

    if (opt.role == GZP_ROLE_HOST) api.wport = &wport;   /* status.coins (local-api.md 11.2); the API is open from before the unlock (#54, B3) */

#ifdef GZP_TEST_BUILD
    gzp_testping_init(&tp, opt.test_pings, opt.test_ping_ms, opt.name, opt.test_engines);
    gzp_testping_burst(&tp, opt.test_burst_n, opt.test_burst_bytes);
    tp.exit_after_send = opt.test_exit_after_send;
    net.drop_kind = (unsigned)opt.test_drop_kind;
    net.log_keys = opt.test_log_sends;
    net.single_key = opt.test_engines > 0;
    if (opt.test_commands) fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
#endif
    /* NOTIFY goes to the view and the event stream; no output line blocks the
     * loop any more (program.md, review A N1). The test build also shows them. */
    ex.notify.emit = gzp_api_notify;
    ex.notify.ctx = &api;
    ex.api = &api;
    {   /* both roles: the cooperative close's calls (api_close.h) */
        static gzp_close_t close_calls;
        api.close = &close_calls;
        api.node = &ex.node;
    }
    if (ex.wport) {   /* host: the recover calls (api_recover.h) */
        static gzp_recover_t recover;
        recover.node = &ex.node;
        recover.ep = &ex.exitport;
        recover.wport = ex.wport;
        api.recover = &recover;
    }
    ex.opt = &opt;
    ex.dir = &dir;
    ex.wallet = wallet;
    ex.net = &net;
    ex.keys = &keys;
    ex.chain_hash = chain_hash;
    ex.chain = &chain;
    if ((rc = unlocked_pfile_open(&opt)) != 0) goto out;
    ex.pf = &pfile;
    ex.lw = &lwatch;
    ex.tp = &tp;
    ex.stop = &stop_flag;
    ex.stop_fd = stop_pipe[0];

    for (i = 1;; i++) {
        int r = gzp_exec_incarnation(&ex, i);
#ifdef GZP_TEST_BUILD
        {
            int nz, sz;
            gzp_exec_test_memory_zero(&ex, &nz, &sz);
            gzp_log("incarnation-end rc=%d node-zero=%d sign-zero=%d", r, nz, sz);
        }
#endif
        uint64_t now;
        if (r == GZP_RUN_STOP) {
            rc = 0;
            stopped = 1;
            break;
        }
        if (r == GZP_RUN_FAILED) {
            rc = GZP_EXIT_DATA;
            break;
        }
        if (r == GZP_RUN_LIMIT) {
            rc = GZP_EXIT_LIMIT;
            break;
        }
        if (r == GZP_RUN_VERSION) {
            /* spec/journal.md 5 (version_mismatch): no restart and no restore; every connection closes, the keys
             * drop as at a lock (the transport key, MSK and the seed: review A of #315, M3), the locked watcher
             * runs from the penalty file and the bundle, or with no key store from the journal's penalties read
             * before the keys dropped (penalties only), the API answers why, until a stop; the program exits
             * with its own code. The journal gains nothing more. */
            if (gzp_net_reset(&net) != 0) {
                rc = GZP_EXIT_FAILED;
                break;
            }
            gzp_net_forget_key(&net);
            gzp_wallet_lock(wallet);
            gzp_log("version-mismatch keys-dropped wallet-unlocked=%d transport-key-zero=%d",
                    gzp_wallet_state(wallet) == GZP_WALLET_UNLOCKED, gzp_net_key_is_zero(&net));
            (void)gzp_exec_wait_version(&ex);
            rc = GZP_EXIT_VERSION;
            break;
        }
        if (r == GZP_RUN_LOCKED) {
            /* unlock.h: the node stops on lock and starts again on unlock, in a new
             * incarnation. A locked program answers no host (4.7): every
             * connection and the listener close meanwhile. Not a restart. */
            if (gzp_net_reset(&net) != 0) {
                rc = GZP_EXIT_FAILED;
                break;
            }
            /* The transport's static key comes from the seed: it goes with the
             * lock, as MSK and the seed do (review A's confirmation of PR 54, M-1). */
            gzp_net_forget_key(&net);
            gzp_log("transport-key wiped zero=%d peers=%d", gzp_net_key_is_zero(&net), net.peers != NULL);
#ifdef GZP_TEST_BUILD
            if (opt.test_lock_after_drop || opt.test_lock_after_command) {
                int nz, sz;
                gzp_wallet_lock(wallet);
                gzp_exec_test_memory_zero(&ex, &nz, &sz);
                gzp_log("locked-memory node-zero=%d sign-zero=%d", nz, sz);
                net.drop_kind = 0;
                if (wait_unlocked(&opt) != 0 || unlocked_pfile_open(&opt) != 0) {
                    rc = GZP_EXIT_LOCKED_OUT;
                    break;
                }
            } else
#endif
            if (gzp_exec_wait_unlocked(&ex) == GZP_RUN_STOP) {
                rc = 0;
                stopped = 1;
                break;
            }
            /* Derived again from the unlocked seed, from the same source as at the
             * start (transport_key); the same wallet's, or no start. */
            if (transport_key(&opt, priv) != 0 || gzp_net_rekey(&net, priv) != 0) {
                OPENSSL_cleanse(priv, sizeof priv);
                fprintf(stderr, "gazpacho: the unlocked wallet does not give this transport's key\n");
                rc = GZP_EXIT_DATA;
                break;
            }
            OPENSSL_cleanse(priv, sizeof priv);
            gzp_hex(net.pub, 33, hex);
#ifdef GZP_TEST_BUILD
            if (opt.role != GZP_ROLE_HOST && opt.test_engines == 0)
#else
            if (opt.role != GZP_ROLE_HOST)
#endif
                gzp_log("transport-key restored member-process same=1"); /* gzp_net_rekey checked it (L1) */
            else
                gzp_log("transport-key restored key=%s", hex);
            continue;
        }
        if (r == GZP_RUN_POISONED) {
            /* Never start again in this process: it would read back what the
             * failed sync left in the page cache (store.h). */
            rc = GZP_EXIT_STORAGE;
            break;
        }
        /* Fatal: start again from storage, under a new incarnation. Every
         * connection and the listener close (peers see the loss and repair it
         * through their reconnect step); the next start opens them again. */
        /* The last RESTART_LIMIT + 1 restarts, in a ring: stop when the oldest
         * of them is within the window. */
#ifdef GZP_TEST_BUILD
        /* --test-stop-at-restart: a stop that arrives while the incarnation
         * ends, before the next start (M6; the window is too short to hit
         * from outside reliably). */
        if (opt.test_stop_at_restart) raise(SIGTERM);
#endif
        now = gzp_mono_ms();
        restart_at[restarts % (RESTART_LIMIT + 1)] = now;
        restarts++;
        if (restarts > RESTART_LIMIT && now - restart_at[restarts % (RESTART_LIMIT + 1)] <= RESTART_WINDOW_MS) {
            gzp_log("stopping after %d restarts within %u minutes", RESTART_LIMIT + 1, RESTART_WINDOW_MS / 60000u);
            rc = GZP_EXIT_FAILED;
            break;
        }
        /* mono: this machine's monotonic clock, so tests can compare lines of two processes. */
        gzp_log("restart-from-storage after=%s mono=%llu", ex.fatal_why ? ex.fatal_why : "-",
                (unsigned long long)gzp_mono_ms());
        if (gzp_net_reset(&net) != 0) {
            rc = GZP_EXIT_FAILED;
            break;
        }
        /* A stop asked for meanwhile is honoured before a new start (M6). */
        if (stop_flag) {
            gzp_log("stop during restart: no new start");
            rc = 0;
            stopped = 1;
            break;
        }
    }

out:
    gzp_pfile_close(&pfile);
    /* The shutdown order (contract-v2.md section 4): the node is stopped (its
     * runner and every held action are gone with the incarnation); the API
     * server and the chain worker come here with P5 to P7; then every
     * connection closes without events; then storage; then the lock. */
    /* Each line reports the state of the other resources at that moment, read
     * from them, so a reordering shows (review of PR 27, M5). */
    if (stopped) gzp_log("shutdown node-stopped transport=%d storage=%d lock=%d", net.peers != NULL, ex.store_open,
                         dir.lock_fd >= 0);
    /* The API server goes first (contract-v2.md 4): its listeners close and its
     * derivation thread is joined, so nothing reads the chain worker after. */
    if (have_api) {
        gzp_api_close(&api);
        have_api = 0;
    }
    if (stopped) gzp_log("shutdown api-closed api=%d chain=%d", have_api, chain_open);
    gzp_chain_close(&chain); /* the worker joined: no event after this */
    chain_open = 0;
    if (stopped) gzp_log("shutdown chain-closed api=%d chain=%d", have_api, chain_open);
    gzp_disc_free(disc);
    disc = NULL;
    if (have_net) gzp_net_free(&net);
    if (stopped) gzp_log("shutdown connections-closed transport=%d storage=%d lock=%d", net.peers != NULL,
                         ex.store_open, dir.lock_fd >= 0);
    gzp_exec_close_storage(&ex);
    gzp_keys_free(&keys);
    gzp_wallet_free(wallet); /* every key wiped (storage 8.3) */
    wallet = NULL;
    if (stopped) gzp_log("shutdown storage-closed transport=%d storage=%d lock=%d", net.peers != NULL,
                         ex.store_open, dir.lock_fd >= 0);
    gzp_wport_close(&wport);
    if (secp) secp256k1_context_destroy(secp);
    gzpd_program_stop(rc == GZP_EXIT_STORAGE ? 2 : rc ? 1 : 0, gzp_mono_ms());
    if (have_dir) gzp_datadir_close(&dir);
    if (stopped) gzp_log("shutdown lock-released transport=%d storage=%d lock=%d", net.peers != NULL,
                         ex.store_open, dir.lock_fd >= 0);
    if (rc == GZP_EXIT_STORAGE)
        fprintf(stderr, "gazpacho: a write to the journal failed and could not be undone; not restarted. "
                        "Check the disk, then remove %s/storage.failed\n", opt.data_dir);
    gzp_log("stopped status=%d", rc);
    return rc;
}

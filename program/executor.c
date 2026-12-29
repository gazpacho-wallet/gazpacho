/* SPDX-License-Identifier: MIT */
/* The executor loop. See executor.h and docs/notes/program.md.
 *
 * The rules it keeps (core/gazpacho/include/gazpacho/runner.h, node.h,
 * docs/notes/contract-v2.md sections 1, 4 and 8):
 *   - every step's list goes to the runner; only the runner's callback
 *     (execute below) carries out actions, and it never calls the runner or
 *     the node back (the one exception, storage failure, see below);
 *   - a SAVE is appended to storage; its confirmation is taken from storage
 *     (complete()) after the runner call returns, oldest first, once each,
 *     given to gz_runner_confirm, and only if that returns GZ_OK given to the
 *     node as GZ_EVENT_STORAGE_CONFIRMED;
 *   - the incarnation (1 + max(journal, start counter)) is durable before
 *     the runner exists;
 *   - while the node starts, nothing but its storage confirmations reaches
 *     it: peer events are queued per connection in the network adapter, due
 *     timers stay pending, chain results are not taken; the host listens and
 *     the member connects only after the start;
 *   - a refused list, a failed runner, a storage failure, a node error or a
 *     message too big for the transport is fatal: the loop returns
 *     GZP_RUN_RESTART, and main.c closes every connection and starts again
 *     from storage under a new incarnation. */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE   /* MAP_ANONYMOUS (zero_block) */
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <openssl/crypto.h>

#include <fcntl.h>
#include <sys/mman.h>

#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/funding.h"
#include "gazpacho/tree_import.h"
#include "executor.h"
#include "diag_chain.h"
#include "diag_exec.h"
#include "executor_step.h"
#include "diag_file.h"
#include "diag_wallet.h"
#include "test_work.h"
#include "diag_prog.h"
#include "gazpacho/exit_bundle.h"
#include "gazpacho/node_lock.h"
#ifdef GZP_TEST_BUILD
static unsigned test_ok_results; /* commands answered 200 (--test-lock-after-command) */
#endif
#include "store_unlock.h"
#ifdef GZP_TEST_BUILD
#include "gazpacho/test_engine.h"
#include "chan_signer.h"
#include "faults.h"
#endif
#include "chanport.h"
#include "disc.h"


/* ---- ports -------------------------------------------------------------- */

/* Both purposes read the operating system at the call and keep nothing
 * (ports.h, GZ_RANDOM_SECRET): there is no seeded source in this program. */
static void port_random(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx;
    gzp_os_random(out, len);
    gzpd_random(gzpd_current, purpose == GZ_RANDOM_SECRET, len); /* B5: never the bytes */
    if (purpose == GZ_RANDOM_SECRET) GZP_SECRET("random_secret", out, len); /* the secret scan (8.3), test build */
}

#ifdef GZP_TEST_BUILD
/* The node's and its payment engine's note (gz_node_config_t test_secret):
 * preimages, payment_secrets, onion session keys, to the secret scan (8.3) */
static void port_secret_note(void *ctx, const char *what, const uint8_t *v, size_t n)
{
    (void)ctx;
    GZP_SECRET(what, v, n);
}
#endif

static uint64_t port_clock(void *ctx)
{
    (void)ctx;
    uint64_t t = gzp_wall_ms();
    gzpd_exec_t *d = gzpd_current; /* B6: counted per step (5.5) */
    if (d) {
        if (!d->now_calls++) d->now_first = t;
        d->now_last = t;
    }
    return t;
}

/* The monotonic clock (ports.h): the intervals the node measures never
 * follow a wall clock that is stepped. */
static uint64_t port_mono(void *ctx)
{
    (void)ctx;
    uint64_t t = gzp_mono_ms();
    gzpd_exec_t *d = gzpd_current;
    if (d) {
        if (!d->mono_calls++) d->mono_first = t;
        d->mono_last = t;
    }
    return t;
}

/* A member's payout index for a design-2 seat (B9-1; exit.md 3.4, "one allocator"; node.h payout_take): the
 * receive allocator's next index above `floor`, its mark kept before it is given (gzp_wport_take_receive), and
 * the BIP 86 script at it. The index is logged, never the address. */
static int port_payout_take(void *ctx, uint32_t floor, uint32_t *index, uint8_t script[34])
{
    gzp_exec_t *ex = ctx;
    gzp_wport_t *w = ex->payout_wport_get(ex->payout_wport_ctx);   /* opened here, at the first take */
    if (!w) return 0;
    gzp_wport_set_payout_floor(w, floor);
    if (gzp_wport_take_receive(w, index, NULL, 0, "payout-index-take") != GZP_ADDR_OK) return 0;
    return gzp_wport_receive_script(w, *index, script);
}

/* K of a member's first channel (B9b; node.h payout_key): the internal key at an index port_payout_take gave. */
static int port_payout_key(void *ctx, uint32_t index, uint8_t key[33])
{
    gzp_exec_t *ex = ctx;
    gzp_wport_t *w = ex->payout_wport_get(ex->payout_wport_ctx);
    return w ? gzp_wport_receive_key(w, index, key) : 0;
}

/* The payout floor told at the node's resume (rev286a M-1; node.h payout_floor): one past every payout index the
 * journal records and the guard's payout_high. The host's wallet port gives no receive index until it is told, and
 * reads the receive chain to it plus the gap, so an index promised as a payout script before a lost receive mark
 * (an import, a restore on a new device) is never given again. A member passes it at each take (port_payout_take). */
static void port_payout_floor(void *ctx, uint32_t next)
{
    gzp_exec_t *ex = ctx;
    gzp_log("payout-floor-told next=%u", (unsigned)next);
    if (ex->wport) gzp_wport_payout_floor_known(ex->wport, next);
}

/* The key port (ports.h; docs/notes/keys.md): per-lobby keys derived from
 * the seed under the current epoch only (keys.h's policy, through
 * gzp_net_key), the host key the transport's own. */
static int port_pub(void *ctx, uint32_t epoch, uint32_t index, uint8_t pub33[33])
{
    gzp_exec_t *ex = ctx;
    /* A lobby index only (L2), as gzp_net_connect: never GZP_NET_KEY_STATIC.
     * A second line: the core refuses a slot naming 0xffffffff, and a slot
     * naming any other index of 2^31 or more gets no key from the key port's
     * policy anyway (T13 step 10). */
    int ok = 0;
    if (index >= 0x80000000u)
        memset(pub33, 0, 33);
    else
        ok = gzp_net_key(ex->net, epoch, index, NULL, pub33);
    gzpd_key(&ex->dg, GZD_KEY_PUB, 1, epoch, index, ok); /* B7: never the key */
    return ok;
}

/* Signatures for the lobbies (node.h, gz_node_crypto_t), over the same keys. */
static int port_verify(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    gzp_exec_t *ex = ctx;
    int ok = gzp_net_verify(ex->net, pub, msg, sig);
    /* B8: counted per step; every failure its own entry (5.5). */
    if (ok) ex->dg.verify_ok++;
    else {
        ex->dg.verify_failed++;
        gzpd_crypto(&ex->dg, 2, -1, 0, 0, 0);
    }
    return ok;
}

static int port_point_ok(void *ctx, const uint8_t pub[33])
{
    gzp_exec_t *ex = ctx;
    int ok = gzp_net_point_ok(ex->net, pub);
    if (ok) ex->dg.point_ok++;
    else {
        ex->dg.point_bad++;
        gzpd_crypto(&ex->dg, 3, -1, 0, 0, 0);
    }
    return ok;
}

static int port_sign(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64])
{
    gzp_exec_t *ex = ctx;
    /* A lobby index only: never GZP_NET_KEY_STATIC or anything at or above 2^31
     * (review of PR 53's boundary, L2; as gzp_net_connect). */
    int ok;
    if (!host && index >= 0x80000000u) ok = 0;
    else if (host) ok = ex->opt->role == GZP_ROLE_HOST ? gzp_net_sign(ex->net, 0, GZP_NET_KEY_STATIC, msg, sig) : 0;
    else ok = gzp_net_sign(ex->net, epoch, index, msg, sig);
    if (ok) GZP_SECRET("signature", sig, 64);
    gzpd_crypto(&ex->dg, 0, host ? 0 : 1, epoch, index, ok); /* B8: never the signature */
    return ok;
}

/* A lobby envelope given whole (node.h, sign_env): a member's ready (kind 22) is the round signer's, which
 * decodes and records it (signer-process.md 5.10 P-2, C8a; rsigner.h); every other kind -1, port_sign signs
 * its hash. */
static int port_sign_env(void *ctx, int host, uint32_t epoch, uint32_t index, uint16_t kind, const uint8_t scope[32],
                         const uint8_t *records, size_t len, uint8_t sig[64])
{
    gzp_exec_t *ex = ctx;
    int ok;
    if (host || kind != 22u) return -1;   /* not given here: port_sign signs its hash, and traces it */
    if (index >= 0x80000000u) ok = 0;     /* a lobby index only (L2) */
    else ok = gzp_rsigner_ready(&ex->rsigner, epoch, index, scope, records, len, sig);
    if (ok == 1) GZP_SECRET("signature", sig, 64);
    gzpd_crypto(&ex->dg, 0, 1, epoch, index, ok == 1); /* B8, as port_sign: never the signature */
    return ok;
}

#ifdef GZP_TEST_BUILD
/* --test-funds short|unknown (test build): the funds check's answer
 * overridden, for the tests of a short or an unsure wallet. The port is
 * otherwise the program's own (wport.h): its plan, signing and spend-backs
 * stay the real ones and only can_plan answers as the test asks. Without
 * the option the node asks the host's own wallet (P4.6). */
static gz_wallet_port_t TEST_WALLET;
static gzp_exec_t *TEST_WALLET_EX;

static int port_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins)
{
    (void)ctx;
    (void)feerate;
    if (TEST_WALLET_EX->opt->test_funds == 2) return -1;
    *n_coins = 1;
    *have_sat = amount / 2;
    return 0;
}

/* --test-owed N on a running host (test build; Slice 1.5 S4): the owed hook
 * of the host's exit engines answers that member N (1-based, tree order, as
 * the --test-sweep tool counts) is owed and every other member is not. The
 * snapshot is taken at the plan (exit.md 6.8) and kept with it, so the
 * outputs above that member are held (H15) for the plan's whole life. */
static int TEST_OWED;

static int port_test_owed(void *ctx, uint32_t member)
{
    (void)ctx;
    return (int)member + 1 == TEST_OWED ? 1 : 0;   /* GZ_XE_OWED_YES : GZ_XE_OWED_NO */
}
#endif

/* A lobby's signing gate closed (AT_JOIN): its scoped secrets are wiped
 * (keys.md 7); the line shows the moment. */
static void port_forget(void *ctx, const uint8_t scope[32])
{
    gzp_exec_t *ex = ctx;
    gzpd_crypto(&ex->dg, 1, -1, 0, 0, 1);
    gzp_keys_forget(ex->keys, scope);
    gzp_keys_drop_grant(ex->keys, scope);
    gzp_log("key-forget scope=%02x%02x%02x%02x held=%zu", scope[0], scope[1], scope[2], scope[3],
            gzp_keys_scopes_held(ex->keys));
}

/* A secret for the node (the key hook, P4.3), by position. Under AT_JOIN the
 * factory key comes only from a scope the person's ready or join opened for
 * that one command, and the contribution key of a known member slot is
 * derived, as composite-node.md 12.2 says (keys.md 7, audit M2). Otherwise
 * derived now, under the current epoch only. */
static int port_secret_inner(gzp_exec_t *ex, uint32_t epoch, uint32_t index, uint8_t sec32[32]);
static int port_secret(void *ctx, uint32_t epoch, uint32_t index, uint8_t sec32[32])
{
    gzp_exec_t *ex = ctx;
    int ok = port_secret_inner(ex, epoch, index, sec32);
    if (ok) GZP_SECRET("lobby_key", sec32, 32);
    gzpd_key(&ex->dg, GZD_KEY_SECRET, 1, epoch, index, ok); /* B7: never the key */
    return ok;
}

static int port_secret_inner(gzp_exec_t *ex, uint32_t epoch, uint32_t index, uint8_t sec32[32])
{
#ifdef GZP_TEST_BUILD
    gzpd_test_key_secret_count(); /* DG-T1 (6): the port's own count, below the trace call */
#endif
    if (index >= 0x80000000u) { /* a lobby index only (L2) */
        memset(sec32, 0, 32);
        return 0;
    }
    if (ex->keys->scoped_only) {
        size_t grants = gzp_keys_grants_held(ex->keys);
        int ok;
#ifdef GZP_TEST_BUILD
        /* Every secret the key port gives, as on the derived path in net.c (review A of #115, M3): a test sees
         * whether anything was asked for under an old epoch. */
        if (ex->opt->test_log_sends)
            gzp_log("key-secret epoch=%08x index=%u use=secret", (unsigned)epoch, (unsigned)index);
#endif
        ok = gzp_keys_at_join_secret(ex->keys, epoch, index, sec32);
        if (gzp_keys_grants_held(ex->keys) < grants) /* a join ready's grant answered (B25) */
            gzp_log("key-join-grant-used ok=%d held=%zu", ok, gzp_keys_grants_held(ex->keys));
        return ok;
    }
    return gzp_net_key(ex->net, epoch, index, sec32, NULL); /* logged there in tests (--test-log-sends) */
}

static int port_host_pub(void *ctx, uint8_t pub33[33])
{
    gzp_exec_t *ex = ctx;
    int ok = ex->opt->role == GZP_ROLE_HOST;
    if (ok) memcpy(pub33, ex->net->pub, 33);
    gzpd_key(&ex->dg, GZD_KEY_HOST_PUB, 0, 0, 0, ok);
    return ok;
}

/* The host's long-term secret (keys.md 4): the host key that the transport
 * and port_sign use, m/254315617'/net'/1'/k' (gzp_keys_host), never the
 * lobby path at (0, 0), which P8's policy derives only under the current
 * epoch and which is not the key the terms name (audit M2). */
static int port_host_secret(void *ctx, uint8_t sec32[32])
{
    gzp_exec_t *ex = ctx;
    gzp_keys_err_t e;
    int ok = ex->opt->role == GZP_ROLE_HOST ? gzp_keys_host(ex->keys, sec32, NULL, NULL, &e) : 0;
    if (ok) GZP_SECRET("host_key", sec32, 32);
    gzpd_key(&ex->dg, GZD_KEY_HOST_SECRET, 0, 0, 0, ok);
    return ok;
}

/* The imported builder, for a member's checks (tree_import.h). */
static int port_tree_import(void *ctx, const void *in, void *out)
{
    int ok = gz_tree_import_build((secp256k1_context *)ctx, (const gz_tree_build_in_t *)in, (gz_tree_import_t *)out) ==
             GZ_TREE_I_OK;
    if (gzpd_current) gzpd_tree_import(gzpd_current, ok); /* B10 */
    return ok;
}

static int port_tree_import_dist(void *ctx, const void *in, const uint8_t (*scripts)[34], uint32_t E, uint8_t *tx,
                                 size_t cap, size_t *len, uint8_t sighash[32])
{
    return gz_tree_import_distribution((secp256k1_context *)ctx, (const gz_tree_build_in_t *)in, scripts, E, tx, cap,
                                       len, sighash) == GZ_TREE_I_OK;
}

/* ---- helpers ------------------------------------------------------------ */

static const char *status_name(gz_status_t st)
{
    switch (st) {
    case GZ_OK: return "ok";
    case GZ_ERR_ARGUMENT: return "argument";
    case GZ_ERR_NO_SPACE: return "no-space";
    case GZ_ERR_REFUSED: return "refused";
    case GZ_ERR_FAILED: return "failed";
    case GZ_ERR_REENTRANT: return "reentrant";
    case GZ_ERR_STALE_BATCH: return "stale-batch";
    case GZ_ERR_UNKNOWN_BATCH: return "unknown-batch";
    case GZ_ERR_OUT_OF_ORDER: return "out-of-order";
    case GZ_ERR_CORRUPT: return "corrupt";
    case GZ_WAITING: return "waiting";
    case GZ_ERR_BUG: return "bug";
    case GZ_ERR_VERSION: return "version";
    }
    return "unknown";
}

static void fail(gzp_exec_t *ex, const char *why)
{
    if (!ex->fatal) {
        ex->fatal = 1;
        ex->fatal_why = why;
        /* issued: the last batch this incarnation handed to storage; nothing
         * of it may be saved after this line (tests check the journal). */
        gzp_log("fatal why=%s incarnation=%llu issued=%llu", why, (unsigned long long)ex->incarnation,
                (unsigned long long)ex->runner.issued);
    }
}

static void version_penalties(gzp_exec_t *ex);

/* The start met a record another version of Gazpacho wrote (spec/journal.md
 * 5 step 7, 9.5; JOURNAL-STEP1 D-jstep1-5): not corruption, so no restore is
 * offered or started, and no restart: nothing more is written (the start
 * counter and the incarnation entry, step 5, are already), the node stops and
 * the API says why (version_mismatch). The version that wrote the journal
 * still opens it. The tags are shown so support can tell which release wrote
 * it (each release's notes list its tags; D-jstep1-8). */
static void version_stop(gzp_exec_t *ex)
{
    uint32_t type = 0;
    uint64_t fd = 0, ft = 0, fs = 0, wt = 0, ws = 0;
    (void)gz_node_version_mismatch(ex->node, &type, &fd, &ft, &fs, &wt, &ws);
    gzp_log("start-version-mismatch record=0x%08x field=%llu found-layout=%016llx found-size=%llu "
            "this-layout=%016llx this-size=%llu", (unsigned)type, (unsigned long long)fd, (unsigned long long)ft,
            (unsigned long long)fs, (unsigned long long)wt, (unsigned long long)ws);
    /* What still watches, said once it is known (reviews A and B of #319, L1 and N2): not "nothing is lost":
     * while it is stopped, this version runs no channel, no exit of the node and no payment (#315, M3) */
    version_penalties(ex);
    {
        uint32_t ch = 0;
        uint64_t entries = 0, missed = 0;
        char what[400];
        int journal = gzp_lwatch_journal_held(&ch, &entries, &missed);
        if (ex->opt->role == GZP_ROLE_HOST)
            snprintf(what, sizeof what, "A host has no locked watcher: nothing is watched, and no penalty is sent "
                                        "against a member.");
        else if (!journal)
            snprintf(what, sizeof what, "Only the locked watcher runs, from the penalty file and the watch bundle: "
                                        "it sends a penalty if the host publishes an old state, and runs the "
                                        "bundle's exits and deadlines.");
        else if (entries)
            snprintf(what, sizeof what, "Only the locked watcher runs, from the %llu penalties of the journal this "
                     "version can read%s: it sends one if the host publishes an old state, while a chain server "
                     "answers. It publishes no exit, and this version does not know the unlock_by deadline.",
                     (unsigned long long)entries, missed ? " (some it cannot: answers are missing)" : "");
        else
            snprintf(what, sizeof what, "Nothing is watched: this version holds no penalty it can send%s, publishes "
                     "no exit and does not know the unlock_by deadline.",
                     missed ? " (the journal's could not be read)" : "");
        /* journal.md 9.2a rule 5 (audit M-409-1): the cause and the remedy that costs no funds, said by name.
         * This build never opens such a journal, also once the payment has settled (nothing is compacted yet) */
        if (gz_node_version_older(ex->node)) {
            gzp_log("start-version-older-build cause=release-without-ladder record=0x%08x", (unsigned)type);
            fprintf(stderr, "gazpacho: this wallet's journal was written by an older build of Gazpacho: it holds a "
                    "received payment released with no claim ladder journaled beside it (record 0x%08x), which "
                    "builds from before that record write. It is not damaged. This build changed nothing in it, "
                    "will not open it, also after that payment settles, and does not restore: do NOT restore "
                    "this wallet, a restore would cost its channels. While it is stopped it runs no channel, "
                    "payment or exit for this wallet. %s Open this wallet with the build that wrote it, now, "
                    "before any unlock_by deadline: every coin is where that build left it. To move to this "
                    "build, first close the channels or leave the factory with that build, then start this "
                    "build with a new wallet.\n", (unsigned)type, what);
        } else {
            fprintf(stderr, "gazpacho: this wallet's journal was written by another version of Gazpacho (layout "
                    "%016llx of %llu bytes, field %llu; this version reads layout %016llx of %llu bytes). This "
                    "version changed nothing in it and does not restore. While it is stopped it runs no channel, "
                    "payment or exit for this wallet. %s Go back to the version used before now, before any "
                    "unlock_by deadline.\n",
                    (unsigned long long)ft, (unsigned long long)fs, (unsigned long long)fd, (unsigned long long)wt,
                    (unsigned long long)ws, what);
        }
    }
    fail(ex, "start-version-mismatch");
    ex->version_stop = 1;
}

/* A fatal error that no restart from storage can fix: the incarnation ends
 * and the program stops (GZP_RUN_LIMIT), instead of restarting into it. */
static void fail_stop(gzp_exec_t *ex, const char *why)
{
    fail(ex, why);
    ex->fatal_stop = 1;
}

/* What the chain adapter answered a request (pchain.h): -1 is fatal for the
 * incarnation; GZP_CHAIN_STOP (the worker holds fewer watches than the node
 * asks for, and the saved watches come back at every start) stops. */
static void chain_answer(gzp_exec_t *ex, int rc, const char *why)
{
    /* The adapter's own reason, when it gave one, belongs to this answer
     * only: it is cleared here, so an older reason is never printed. */
    const char *own = ex->chain->why;
    ex->chain->why = NULL;
    if (rc == GZP_CHAIN_STOP) fail_stop(ex, "chain-watch-set-full");
    else if (rc < 0) fail(ex, own ? own : why);
}

#ifdef GZP_TEST_BUILD
/* A timer of the test build's own (--test-timer-ms), kept in the same table
 * as the node's and fired by the same code, but logged instead of given to
 * the node: it shows that a timer due during a start fires after it, and that
 * a restart's old timers never fire. Test build only (review B of PR 27, B4):
 * in the release build every timer id is the node's. */
#define GZP_TEST_TIMER_BASE UINT64_C(0xffffffffffff0000) /* | the incarnation's low 16 bits */
#define GZP_IS_TEST_TIMER(id) (((id) & UINT64_C(0xffffffffffff0000)) == GZP_TEST_TIMER_BASE)
#endif

/* ---- timers ------------------------------------------------------------- */

static void timer_set(gzp_exec_t *ex, uint64_t id, uint64_t delay_ms)
{
    int i, free_i = -1;
    uint64_t due = gzp_mono_ms() + delay_ms;
    for (i = 0; i < GZP_MAX_TIMERS; i++) {
        if (ex->timers[i].used && ex->timers[i].id == id) {
            ex->timers[i].due_ms = due; /* setting a set timer replaces it */
            gzpd_timer(&ex->dg, 0, id, delay_ms, due, 0, 1);
            return;
        }
        if (!ex->timers[i].used && free_i < 0) free_i = i;
    }
    if (free_i < 0) {
        /* A timer cannot be dropped silently: the node would wait forever. */
        fail(ex, "timer-table-full");
        return;
    }
    ex->timers[free_i].used = 1;
    ex->timers[free_i].id = id;
    ex->timers[free_i].due_ms = due;
    gzpd_timer(&ex->dg, 0, id, delay_ms, due, 0, 0);
}

static void timer_cancel(gzp_exec_t *ex, uint64_t id)
{
    int i;
    gzpd_timer(&ex->dg, 1, id, 0, 0, 0, 0);
    for (i = 0; i < GZP_MAX_TIMERS; i++)
        if (ex->timers[i].used && ex->timers[i].id == id) ex->timers[i].used = 0;
}

static int timer_timeout(const gzp_exec_t *ex, uint64_t now)
{
    int i, t = -1;
    for (i = 0; i < GZP_MAX_TIMERS; i++) {
        int d;
        if (!ex->timers[i].used) continue;
        d = ex->timers[i].due_ms > now ? (int)(ex->timers[i].due_ms - now) : 0;
        if (t < 0 || d < t) t = d;
    }
    return t;
}

/* ---- the runner's executor callback ------------------------------------- */

/* Output lines never carry message bytes in the release build (review B of
 * PR 27, B6): from P4 on these would be engine messages. The test build
 * prints the placeholder's payload, which its tests read. */
#ifdef GZP_TEST_BUILD
static void log_hex_payload(const char *what, uint64_t peer, const uint8_t *p, size_t n)
{
    char hex[2 * 64 + 1];
    if (n > 64) n = 64;
    gzp_hex(p, n, hex);
    gzp_log("%s peer=%016llx payload=%s", what, (unsigned long long)peer, hex);
}
#endif

/* A test engine's ping record (test_engine.h): area 0x7e57 or 0x7e58, kind 1,
 * clock 8, link 66 (the remote key at 41), serial 8, payload. */
#define PING_HEADER 82u
static int is_ping_record(const gz_record_t *r)
{
    return (r->type == 0x7e570001u || r->type == 0x7e580001u) && r->bytes.len >= PING_HEADER;
}

/* The key port's member slots (keys.md 7), from the records the node saves
 * or reads back; and a line for each key_index saved, for the tests (T13). */
static void keys_note_record(gzp_exec_t *ex, const gz_record_t *r, int saved)
{
    gz_bytes_t v, scope, role, ep, ix;
    if (r->type == GZ_RECORD_SLOT_OPENED && gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 4 &&
        gz_rec_find(r->bytes, 4, &scope) == 1 && scope.len == 32 && gz_rec_find(r->bytes, 6, &role) == 1 &&
        role.len == 1 && role.data[0] == 0 && gz_rec_find(r->bytes, 12, &ep) == 1 && ep.len == 4 &&
        gz_rec_find(r->bytes, 14, &ix) == 1 && ix.len == 4) {
        if (!gzp_keys_note_slot(ex->keys, gz_get_u32(v.data), scope.data, gz_get_u32(ep.data), gz_get_u32(ix.data)))
            gzp_log("key-slots full");
    } else if (r->type == GZ_RECORD_SLOT_CLOSED && gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 4) {
        /* the round signer's slot of the same lobby goes with it (rsigner.h) */
        for (size_t i = 0; i < GZP_KEYS_MAX_SLOTS; i++)
            if (ex->keys->slots[i].used && ex->keys->slots[i].serial == gz_get_u32(v.data))
                gzp_rsigner_drop(&ex->rsigner, ex->keys->slots[i].scope);
        gzp_keys_drop_slot(ex->keys, gz_get_u32(v.data));
    } else if (r->type == GZ_RECORD_KEY_INDEX && gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 4) {
        gzp_keys_note_index(ex->keys, gz_get_u32(v.data));
        if (saved) gzp_log("key-index value=%u", (unsigned)gz_get_u32(v.data));
    }
}

static int pf_on_save(gzp_exec_t *ex, const gz_action_t *a);

/* An activity entry, read in the start's walk (live 0) or durable in a batch just saved (live 1): into the
 * API's list, and a line for the log (local-api.md 19; activity.h). */
static void activity_note(gzp_exec_t *ex, const gz_record_t *r, uint64_t seq, int live)
{
    char line[400];
    if (ex->api) gzp_api_activity_record(ex->api, r, live);
    gzp_activity_line(r->bytes.data, r->bytes.len, line, sizeof line);
    gzp_log("activity %s seq=%llu %s", live ? "saved" : "read", (unsigned long long)seq, line);
}

static void do_save(gzp_exec_t *ex, const gz_action_t *a)
{
    size_t i;
    int restored = 0;
    uint64_t t0;
    if (ex->storage_broken) { /* nothing more may be appended */
        gzpd_drop(&ex->dg, a, GZD_DROP_STORAGE_BROKEN);
        return;
    }
    t0 = gzpd_us();
#ifdef GZP_TEST_BUILD
    uint64_t ov_t0 = gzp_test_ns(); /* DG-T6: the append with its syncs and hooks */
    /* Tests: stop before a batch that holds a record of one type is written: the step that made it was seen,
     * nothing of it is durable and nothing of it was sent (S3-4, fix round 1: seen, not journaled). */
    if (ex->number == 1 && ex->opt->test_crash_before_record) {
        for (i = 0; i < a->u.save.n_records; i++)
            if (a->u.save.records[i].type == ex->opt->test_crash_before_record) break;
        if (i < a->u.save.n_records) {
            gzp_log("test-crash before-record type=%08x", (unsigned)ex->opt->test_crash_before_record);
            fflush(stdout);
            _exit(GZP_EXIT_TEST);
        }
    }
#endif
    gzpf_summary_begin(); /* the append's file calls: one file.summary (B18) */
    if (ex->store.ops->append(ex->store.ctx, a->u.save.batch, a->u.save.records, a->u.save.n_records) != 0) {
        gzpf_summary_end(GZPF_WITHIN_BATCH, gzpd_batch(&ex->dg, a, 0, gzpd_us() - t0));
        ex->storage_broken = 1;
#ifndef GZP_TEST_BUILD
        gzp_log("save-failed seq=%llu records=%zu", (unsigned long long)a->u.save.batch.sequence,
                a->u.save.n_records);
#else
        /* Tests: the line for every failed batch, then one per ping record in it. */
        gzp_log("save-failed seq=%llu records=%zu", (unsigned long long)a->u.save.batch.sequence,
                a->u.save.n_records);
        for (i = 0; i < a->u.save.n_records; i++) {
            const gz_record_t *r = &a->u.save.records[i];
            char hex[2 * 64 + 1];
            size_t pl;
            if (!is_ping_record(r)) continue;
            pl = r->bytes.len - PING_HEADER;
            gzp_hex(r->bytes.data + PING_HEADER, pl > 64 ? 64 : pl, hex);
            gzp_log("save-failed seq=%llu ping-payload=%s", (unsigned long long)a->u.save.batch.sequence, hex);
        }
#endif
        /* Allowed from inside the executor: nothing more of this list is
         * handed over (runner.h). */
        gz_runner_storage_failed(&ex->runner);
        return;
    }
    gzpf_summary_end(GZPF_WITHIN_BATCH, gzpd_batch(&ex->dg, a, 1, gzpd_us() - t0)); /* B14 */
#ifdef GZP_TEST_BUILD
    {
        uint64_t dt = gzp_test_ns() - ov_t0;
        ex->ov_saves++;
        ex->ov_save_ns += dt;
        gzp_test_dur_add(GZP_TD_SAVE, dt);
    }
#endif
    ex->saves++;
    /* The member's penalty file (SL2-D1, storage 8.7.4 rule 1): each S3
     * entry appended and synced, and the store record's count raised,
     * before the batch is confirmed and before anything that depends on it
     * is sent. A failure is a storage failure: nothing of the batch goes on. */
    if (ex->pf && ex->pf->state != GZP_PF_OFF && pf_on_save(ex, a) != 0) {
        ex->storage_broken = 1;
        gzp_log("save-failed seq=%llu penalty-file", (unsigned long long)a->u.save.batch.sequence);
        gz_runner_storage_failed(&ex->runner);
        return;
    }
    for (i = 0; i < a->u.save.n_records; i++)
        if (a->u.save.records[i].type == GZ_RECORD_RESTORED) restored = 1;
    for (i = 0; i < a->u.save.n_records; i++) {
        const gz_record_t *r = &a->u.save.records[i];
        if (r->type == GZ_RECORD_KEY_EPOCH) {
            gz_bytes_t v;
            if (gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 4) {
                gzp_log("%s seq=%llu epoch=%02x%02x%02x%02x", restored ? "restore-batch" : "key-epoch",
                        (unsigned long long)a->u.save.batch.sequence, v.data[0], v.data[1], v.data[2], v.data[3]);
                /* Durable: the key port derives under it from now on, and a
                 * restore batch ends the restore start's freeze (keys.md 3). */
                gzp_keys_set_epoch(ex->keys, gz_get_u32(v.data));
                if (restored) gzp_keys_freeze(ex->keys, 0);
            }
            continue;
        }
        keys_note_record(ex, r, 1);
        if (ex->api) gzp_api_journal_record(ex->api, r, 1);   /* factories and the words check (factories.h) */
        if (r->type == GZ_RECORD_ACTIVITY) {   /* durable with its act: listed from now (activity.h) */
            activity_note(ex, r, a->u.save.batch.sequence, 1);
            continue;
        }
        if (!is_ping_record(r)) continue;
        ex->pings_saved++;
#ifdef GZP_TEST_BUILD
        /* Tests: stop dead once the K-th ping record is durable, before its
         * batch is confirmed, so its reply has not left. */
        if (ex->opt->test_crash_at_ping && ex->pings_saved == (uint64_t)ex->opt->test_crash_at_ping) {
            log_hex_payload("test-crash ping-durable", gzp_peer_id(r->bytes.data + 41), r->bytes.data + PING_HEADER,
                            r->bytes.len - PING_HEADER);
            fflush(stdout);
            _exit(GZP_EXIT_TEST);
        }
#endif
    }
    /* The restore batch's guard record: the chain the node was given opens it
     * (journal.md 8.3). Shown, so a node given no chain is noticed. */
    for (i = 0; restored && i < a->u.save.n_records; i++) {
        const gz_record_t *r = &a->u.save.records[i];
        if (r->type == GZ_RECORD_GUARD && r->bytes.len >= 48) {
            char hex[17];
            gzp_hex(r->bytes.data + 8, 8, hex);
            gzp_log("restore-guard chain=%s counter=%llu", hex, (unsigned long long)gz_get_u64(r->bytes.data + 40));
        }
    }
    if (gzp_store_take_restore_answered(&ex->store)) gzp_log("restore answered: the restore marker is gone");
#ifdef GZP_TEST_BUILD
    /* Tests: stop once the K-th batch is durable, before the rest of its list
     * (its sends, timers, notices) is carried out. */
    if (ex->number == 1 && ex->opt->test_crash_after_save && ex->saves == (uint64_t)ex->opt->test_crash_after_save) {
        gzp_log("test-crash after-save seq=%llu", (unsigned long long)a->u.save.batch.sequence);
        fflush(stdout);
        _exit(GZP_EXIT_TEST);
    }
    /* Tests: the same, at the batch that holds a record of one type: a crash
     * after a save and before its sends, picked by what was saved. */
    if (ex->number == 1 && ex->opt->test_crash_after_record) {
        static int seen;   /* batches holding the type, this run */
        for (i = 0; i < a->u.save.n_records; i++)
            if (a->u.save.records[i].type == ex->opt->test_crash_after_record) break;
        if (i < a->u.save.n_records && ++seen >= (ex->opt->test_crash_record_nth ? ex->opt->test_crash_record_nth : 1)) {
            gzp_log("test-crash after-record type=%08x seq=%llu", (unsigned)ex->opt->test_crash_after_record,
                    (unsigned long long)a->u.save.batch.sequence);
            fflush(stdout);
            _exit(GZP_EXIT_TEST);
        }
    }
#endif
}

#ifdef GZP_TEST_BUILD
/* Tests: a NOTIFY as an output line. The core's log notices and command
 * results are ASCII it wrote itself; a view object is shown by kind, id and
 * version only. */
static void show_notify(uint32_t code, gz_bytes_t b)
{
    gz_bytes_t v, w;
    char text[1000];   /* the channel part's lines: keys and txids (SL2-E1a, E1b) */
    size_t i, n;
    if (code == GZ_NOTIFY_LOG && gz_rec_find(b, 0, &v) == 1) {
        n = v.len < sizeof text - 1 ? v.len : sizeof text - 1;
        for (i = 0; i < n; i++) text[i] = v.data[i] >= 32 && v.data[i] < 127 ? (char)v.data[i] : '?';
        text[n] = 0;
        gzp_log("node-log %s", text);
    } else if (code == GZ_NOTIFY_COMMAND_RESULT && gz_rec_find(b, GZ_RESULT_REC_STATUS, &v) == 1 && v.len == 2) {
        char id[70] = "-", err[70] = "-", prm[161];
        if (gz_rec_find(b, GZ_RESULT_REC_REQUEST_ID, &w) == 1 && w.len < sizeof id) {
            for (i = 0; i < w.len; i++) id[i] = w.data[i] > 32 && w.data[i] < 127 ? (char)w.data[i] : '?';
            id[w.len] = 0;
        }
        if (gz_rec_find(b, GZ_RESULT_REC_ERROR, &w) == 1 && w.len < sizeof err) {
            for (i = 0; i < w.len; i++) err[i] = w.data[i] > 32 && w.data[i] < 127 ? (char)w.data[i] : '?';
            err[w.len] = 0;
        }
        if (gz_rec_find(b, GZ_RESULT_REC_PARAMS, &w) == 1 && w.len > 0 && w.len < sizeof prm) {
            /* The answer's params: ids and amounts (a preview's id, 16.3), never a secret. */
            for (i = 0; i < w.len; i++) prm[i] = w.data[i] > 32 && w.data[i] < 127 ? (char)w.data[i] : '?';
            prm[w.len] = 0;
            gzp_log("command-result id=%s status=%u error=%s params=%s", id, (unsigned)gz_get_u16(v.data), err, prm);
        } else
            gzp_log("command-result id=%s status=%u error=%s", id, (unsigned)gz_get_u16(v.data), err);
#ifdef GZP_TEST_BUILD
        if (gz_get_u16(v.data) == 200) test_ok_results++;
#endif
    } else if ((code >> 16) == 1 && gz_rec_find(b, GZ_VIEW_REC_ID, &v) == 1 && v.len < 65) {
        char id[70];
        for (i = 0; i < v.len; i++) id[i] = v.data[i] > 32 && v.data[i] < 127 ? (char)v.data[i] : '?';
        id[v.len] = 0;
        unsigned long long ver = gz_rec_find(b, GZ_VIEW_REC_VERSION, &w) == 1 && w.len == 8 ? gz_get_u64(w.data) : 0;
        /* gone=1 last, on a withdrawn object only (an invoice whose slot was taken, an attention item ended) */
        gzp_log("view kind=%u id=%s version=%llu%s", (unsigned)(code & 0xffffu), id, ver,
                gz_rec_find(b, GZ_VIEW_REC_GONE, &w) == 1 ? " gone=1" : "");
    } else if ((code & 0xffffff00u) == 0x4c00u) {
        /* A lobby's notice (lobby.h, GZ_NOTE_*): its code and first bytes. */
        gzp_log("lobby-note code=0x%04x a=%u b=%u c=%u", (unsigned)code, b.len > 0 ? b.data[0] : 0u,
                b.len > 1 ? b.data[1] : 0u, b.len > 2 ? b.data[2] : 0u);
    }
}
#endif

#ifdef GZP_TEST_BUILD
/* --test-kill-after-send KIND:M (SL2-E4; SLICE-2-PLAN 4.2 "after a send"):
 * once the M-th channel message of KIND has been handed to the transport,
 * this process carries out nothing more (no save, no send, no timer); the
 * connection is closed after what it holds is written, and the process exits
 * GZP_EXIT_TEST once it is closed (at most KILL_FLUSH_MS later). Counted per
 * process, across in-process restarts. */
#define KILL_FLUSH_MS 2000u
static struct {
    int sent;                 /* messages of KIND handed over so far */
    int halted;               /* the kill point is passed */
    uint64_t exit_ms;
    uint8_t key[33];          /* the peer the message went to */
} kas;

static void kill_after_send(gzp_exec_t *ex, const gz_action_t *a)
{
    if (!ex->opt->test_kill_after_send_kind || a->u.send.kind != (uint16_t)ex->opt->test_kill_after_send_kind ||
        ++kas.sent != ex->opt->test_kill_after_send_m)
        return;
    kas.halted = 1;
    kas.exit_ms = gzp_mono_ms() + KILL_FLUSH_MS;
    memcpy(kas.key, a->u.send.link.remote.key, 33);
    gzp_log("test-kill after-send kind=%u m=%d peer=%016llx", (unsigned)a->u.send.kind, kas.sent,
            (unsigned long long)gzp_peer_id(kas.key));
    gzp_net_disconnect(ex->net, &a->u.send.link, 0);   /* closed after its bytes are written */
}

/* In each turn: the exit, once the connection is closed or the time is up. */
static int kill_after_send_turn(const gzp_exec_t *ex, uint64_t now)
{
    if (!kas.halted) return -1;
    if (now >= kas.exit_ms || !gzp_net_connected(ex->net, kas.key)) {
        gzp_log("test-kill exit kind=%u m=%d", (unsigned)ex->opt->test_kill_after_send_kind, kas.sent);
        fflush(stdout);
        _exit(GZP_EXIT_TEST);
    }
    return 20;   /* ms: look again soon */
}
#endif

static void execute_one(void *ctx, const gz_action_t *a)
{
    gzp_exec_t *ex = ctx;
    gzpd_carry(&ex->dg, &ex->list, a); /* B13: every action handed over */
#ifdef GZP_TEST_BUILD
    if (kas.halted) { /* --test-kill-after-send: nothing after the kill point */
        gzpd_drop(&ex->dg, a, GZD_DROP_TEST_FAULT);
        return;
    }
#endif
    switch (a->kind) {
    case GZ_ACTION_SAVE:
        do_save(ex, a);
        break;
    case GZ_ACTION_SEND: {
        const uint8_t *data = a->u.send.records.data;
        size_t len = a->u.send.records.len;
        uint8_t *padded = NULL;
        int r;
#ifdef GZP_TEST_BUILD
        /* The fault switches (faults.h): a message they take is not sent. */
        if (gzp_fault_send(ex->opt, &a->u.send.link, a->u.send.kind, a->u.send.scope,
                           a->u.send.records.data, a->u.send.records.len)) {
            gzpd_drop(&ex->dg, a, GZD_DROP_TEST_FAULT);
            break;
        }
#endif
        if (ex->starting) {
            /* The start resends nothing since contract v2 (rule 6): counted. */
            ex->resent++;
            gzp_log("start-resend peer=%016llx kind=%u len=%zu",
                    (unsigned long long)gzp_peer_id(a->u.send.link.remote.key), (unsigned)a->u.send.kind, len);
        }
#ifdef GZP_TEST_BUILD
        if (ex->opt->test_log_sends)
            gzp_log("test-send kind=%u scope=%02x%02x%02x%02x", (unsigned)a->u.send.kind, a->u.send.scope[0],
                    a->u.send.scope[1], a->u.send.scope[2], a->u.send.scope[3]);
        if (ex->opt->test_oversize_send && (size_t)ex->opt->test_oversize_send > len) {
            /* --test-oversize-send: the same send, padded past the transport's limit. */
            padded = calloc(1, (size_t)ex->opt->test_oversize_send);
            if (!padded) abort();
            if (len) memcpy(padded, data, len);
            data = padded;
            len = (size_t)ex->opt->test_oversize_send;
        }
#endif
        r = gzp_net_send(ex->net, &a->u.send.link, a->u.send.kind, a->u.send.scope, data, len);
        free(padded);
#ifdef GZP_TEST_BUILD
        if (r == 0) kill_after_send(ex, a);
#endif
        if (r == -2) fail(ex, "send-reserved-kind"); /* an engine bug (action.h): never on the wire */
        else if (r < 0) fail(ex, "message-too-big"); /* an engine bug (contract-v2.md section 1) */
        break;
    }
    case GZ_ACTION_CONNECT:
        /* A CONNECT the adapter cannot carry out is never fatal: a bad
         * address is an unreachable host, not a bug, and the target is saved
         * and comes again at every start. The adapter reports and counts it
         * ("connect-failed"), and retries what can be retried. */
        (void)gzp_net_connect(ex->net, a->u.connect.host.key, a->u.connect.address.data, a->u.connect.address.len,
                              a->u.connect.key_epoch, a->u.connect.key_index);
        break;
    case GZ_ACTION_DISCONNECT:
        gzp_net_disconnect(ex->net, &a->u.disconnect.link, a->u.disconnect.why);
        break;
    case GZ_ACTION_SET_SEATED:
        gzp_net_set_seated(ex->net, a->u.set_seated.member.key, a->u.set_seated.seated);
        gzp_log("seated key=%016llx seated=%d", (unsigned long long)gzp_peer_id(a->u.set_seated.member.key),
                a->u.set_seated.seated);
        break;
    case GZ_ACTION_BROADCAST:
#ifdef GZP_TEST_BUILD
        {
            /* Tests read what a broadcast pays and to whom (the channel part's penalties, SL2-E1b). */
            size_t n = a->u.broadcast.tx.len;
            char *hex = malloc(2 * n + 1);
            if (!hex) abort();
            gzp_hex(a->u.broadcast.tx.data, n, hex);
            gzp_log("test-broadcast-raw len=%zu hex=%s", n, hex);
            free(hex);
        }
        /* The host's funding fault switches (faults.h): a broadcast they hold is not sent. */
        if (gzp_fault_broadcast(ex->chain, ex->opt, a->u.broadcast.tx.data, a->u.broadcast.tx.len)) {
            gzpd_drop(&ex->dg, a, GZD_DROP_TEST_FAULT);
            break;
        }
#endif
        chain_answer(ex, gzp_chain_broadcast(ex->chain, a->u.broadcast.tx.data, a->u.broadcast.tx.len, NULL),
                     "chain-backlog-full");
#ifdef GZP_TEST_BUILD
        if (!ex->fatal) gzp_fault_after_broadcast(ex->chain, ex->opt, a->u.broadcast.tx.data, a->u.broadcast.tx.len);
#endif
        break;
    case GZ_ACTION_BROADCAST_PACKAGE:
        chain_answer(ex, gzp_chain_broadcast_package(ex->chain, a->u.broadcast_package.txs.data,
                                                     a->u.broadcast_package.txs.len,
                                                     a->u.broadcast_package.parent_len),
                     "chain-backlog-full");
        break;
    case GZ_ACTION_WATCH_TX: {
        char hex[65];
        gzp_hex(a->u.watch_tx.txid, 32, hex);
        gzp_log("watch-tx txid=%s depth=%u", hex, (unsigned)a->u.watch_tx.depth);
        /* BUSY is held and asked again (gzp_chain_retry); -1 is a refusal
         * that cannot be retried, or a full backlog: fatal, never ignored. */
        chain_answer(ex, gzp_chain_watch_tx(ex->chain, a->u.watch_tx.txid, a->u.watch_tx.depth, a->u.watch_tx.gen),
                     "chain-watch-refused");
        break;
    }
    case GZ_ACTION_WATCH_OUTPOINT: {
        char hex[65];
        gzp_hex(a->u.watch_outpoint.outpoint.txid, 32, hex);
        gzp_log("watch-outpoint txid=%s vout=%u depth=%u", hex,
                (unsigned)a->u.watch_outpoint.outpoint.vout, (unsigned)a->u.watch_outpoint.depth);
        chain_answer(ex, gzp_chain_watch_outpoint(ex->chain, a->u.watch_outpoint.outpoint.txid,
                                                  a->u.watch_outpoint.outpoint.vout, a->u.watch_outpoint.depth,
                                                  a->u.watch_outpoint.gen),
                     "chain-watch-refused");
        break;
    }
    case GZ_ACTION_UNWATCH: {
        char hex[65];
        gzp_hex(a->u.unwatch.what.txid, 32, hex);
        gzp_log("unwatch txid=%s vout=%u tx=%d", hex, (unsigned)a->u.unwatch.what.vout, a->u.unwatch.is_tx);
        chain_answer(ex, gzp_chain_unwatch(ex->chain, a->u.unwatch.is_tx, a->u.unwatch.what.txid,
                                           a->u.unwatch.what.vout),
                     "chain-watch-refused");
        break;
    }
    case GZ_ACTION_SET_TIMER:
        timer_set(ex, a->u.set_timer.timer_id, a->u.set_timer.delay_ms);
        break;
    case GZ_ACTION_CANCEL_TIMER:
        timer_cancel(ex, a->u.cancel_timer.timer_id);
        break;
    case GZ_ACTION_NOTIFY:
#ifdef GZP_TEST_BUILD
        if (ex->opt->test_drop_view && (a->u.notify.code >> 16) == 1 &&
            (a->u.notify.code & 0xffffu) == (uint32_t)ex->opt->test_drop_view) {
            gzpd_drop(&ex->dg, a, GZD_DROP_TEST_DROP_VIEW);
            break;                                    /* --test-drop-view: as if never emitted */
        }
#endif
        ex->notify.emit(ex->notify.ctx, a->u.notify.code, a->u.notify.bytes.data, a->u.notify.bytes.len);
#ifdef GZP_TEST_BUILD
        show_notify(a->u.notify.code, a->u.notify.bytes);
#endif
        break;
    default:
        gzpd_drop(&ex->dg, a, GZD_DROP_UNKNOWN_ACTION);
        fail(ex, "unknown-action");
        break;
    }
}

/* The runner's execute: one action handed over. Its runner.carry causes the
 * adapters' entries only while it is carried out (net.send, B13); a send made
 * outside (the test build's traffic) has no carry as its cause. */
static void execute(void *ctx, const gz_action_t *a)
{
    gzp_exec_t *ex = ctx;
    execute_one(ctx, a);
    ex->dg.carry = (gzd_ref_t){0, 0};
}

/* ---- steps -------------------------------------------------------------- */

static void submit(gzp_exec_t *ex)
{
    gz_status_t st;
    gzpd_submit_begin(&ex->dg);
    st = gz_runner_submit(&ex->runner, &ex->list);
    gzpd_submit_end(&ex->dg, &ex->list, st, ex->storage_broken); /* B3 */
    if (ex->storage_broken) fail(ex, "storage-failed");
    else if (st != GZ_OK) fail(ex, st == GZ_ERR_REFUSED ? "runner-refused-list" : status_name(st));
}

/* LOBBY_JOIN's unlock record (#79: given with the passphrase under AT_JOIN,
 * the gate is open from the join; local-api.md 14.3). */
#define GZP_JOIN_REC_UNLOCK 24

/* A ready (record 14 = 1) or a join (record 24 = 1, #79) given with the
 * passphrase, on a member under AT_JOIN. The passphrase was checked before
 * the command came here (the local API checks it), so the key port opens
 * that lobby's scope now, before the node gets the command (node.h,
 * LOBBY_READY; keys.md 7, integration W4): for a ready, the slot's pair; for
 * a join, whose pair the node allocates inside the command, the join is
 * armed for one fresh factory key (gzp_keys_arm_join). Either way the scope
 * lives for that one command only: the node keeps the gate's secret itself
 * (gate_secret), so afterwards the key port holds no factory key. It runs in deliver() for every
 * USER_COMMAND, the local API's and the test command line's alike (review of
 * PR 53, H1). Returns 1 (ready) or 2 (join) with the scope, or 0. Without it the node's gate would
 * open on the flag alone with no key behind it (audit M4): it fails safe,
 * signing nothing. */
static int keys_command_gate(gzp_exec_t *ex, const uint8_t *tlv, size_t len, uint8_t sc[32])
{
    gz_bytes_t all, scope, flag, cv;
    uint16_t code;
    gzp_keys_err_t e;
    unsigned field;
    int ok;
    all.data = tlv;
    all.len = len;
    /* The command's own records (command.h: 0 to 8) come first; its arguments from 12. */
    if (gz_rec_find(all, GZ_CMD_REC_COMMAND, &cv) != 1 || cv.len != 2) return 0;
    code = gz_get_u16(cv.data);
    field = code == GZ_CMD_LOBBY_READY ? 14u : code == GZ_CMD_LOBBY_JOIN ? GZP_JOIN_REC_UNLOCK : 0u;
    if (!field || !ex->keys->scoped_only || gz_rec_find(all, 12, &scope) != 1 || scope.len != 32 ||
        gz_rec_find(all, field, &flag) != 1 || flag.len != 1 || flag.data[0] != 1)
        return 0;
    memcpy(sc, scope.data, 32);
    if (code == GZ_CMD_LOBBY_JOIN) {
        gzp_keys_arm_join(ex->keys, sc);
        gzp_log("key-join-armed scope=%02x%02x%02x%02x", sc[0], sc[1], sc[2], sc[3]);
        return 2;
    }
    ok = gzp_keys_open_ready(ex->keys, sc, &e);
    gzp_log("key-scope-open scope=%02x%02x%02x%02x ok=%d held=%zu", sc[0], sc[1], sc[2], sc[3], ok,
            gzp_keys_scopes_held(ex->keys));
    return ok;
}

/* The scope a command opened lives for that command only: disarm and forget
 * once the node has handled it and its actions have been carried out, on
 * every path out, a node error included. A join the node took (ok), whose
 * factory key it did not ask for inside the command, leaves its own slot a
 * grant for that one key, asked once the terms are here (B25): no secret. */
static void keys_command_done(gzp_exec_t *ex, int gate, const uint8_t sc[32], int ok)
{
    int used;
    if (!gate) return;
    if (gate == 2 && ok && gzp_keys_grant_join(ex->keys)) {
        size_t i;
        for (i = 0; i < GZP_KEYS_MAX_SLOTS; i++)
            if (ex->keys->slots[i].used && ex->keys->slots[i].join_ready && !memcmp(ex->keys->slots[i].scope, sc, 32))
                gzp_log("key-join-granted scope=%02x%02x%02x%02x index=%u held=%zu", sc[0], sc[1], sc[2], sc[3],
                        (unsigned)ex->keys->slots[i].index, gzp_keys_grants_held(ex->keys));
    }
    used = gate == 2 ? gzp_keys_disarm_join(ex->keys) : 1;
    gzp_keys_forget(ex->keys, sc);
    gzp_log("key-scope-closed scope=%02x%02x%02x%02x %s used=%d held=%zu", sc[0], sc[1], sc[2], sc[3],
            gate == 2 ? "join" : "ready", used, gzp_keys_scopes_held(ex->keys));
}

static void deliver(gzp_exec_t *ex, const gz_event_t *ev)
{
    gz_status_t st;
    uint8_t gscope[32] = {0};
    int gate = 0;
    if (ex->fatal) return; /* nothing reaches a node after its incarnation's fatal error */
    if (ev->kind == GZ_EVENT_USER_COMMAND)
        gate = keys_command_gate(ex, ev->u.user.bytes.data, ev->u.user.bytes.len, gscope);
    gz_action_list_reset(&ex->list);
#ifdef GZP_TEST_BUILD
    uint64_t ov_t0 = gzp_test_ns(); /* DG-T6: the step with its hooks */
#endif
    gzp_exec_step_open(&ex->dg, ev); /* B1: the one caller of gz_node_handle */
    st = gz_node_handle(ex->node, ev, &ex->list);
    ex->delivered++;
#ifdef GZP_TEST_BUILD
    if ((ex->number == 1 || ex->opt->test_node_error_always) && ex->opt->test_node_error_at &&
        ex->delivered == (uint64_t)ex->opt->test_node_error_at) {
        gz_action_list_reset(&ex->list);
        st = GZ_ERR_NO_SPACE; /* as if the node had refused the event */
    }
    /* Tests: a node error right after the node has handled one command (and
     * taken its key), so the incarnation restarts from storage with that
     * command's scope still open until keys_command_done (review of PR 53). */
    if (ex->number == 1 && ex->opt->test_node_error_on_command && ev->kind == GZ_EVENT_USER_COMMAND) {
        gz_bytes_t all, cv;
        all = ev->u.user.bytes;
        if (gz_rec_find(all, GZ_CMD_REC_COMMAND, &cv) == 1 && cv.len == 2 &&
            gz_get_u16(cv.data) == (uint16_t)ex->opt->test_node_error_on_command) {
            gz_action_list_reset(&ex->list);
            st = GZ_ERR_NO_SPACE;
        }
    }
#endif
    gzp_exec_step_close(&ex->dg, ex->node, st, &ex->list, gate);
#ifdef GZP_TEST_BUILD
    {
        uint64_t dt = gzp_test_ns() - ov_t0;
        ex->ov_steps++;
        ex->ov_step_ns += dt;
        gzp_test_dur_add(GZP_TD_STEP, dt);
    }
#endif
    ex->dg.root = (gzd_ref_t){0, 0};
    if (ev->kind == GZ_EVENT_USER_COMMAND) gzpc_note_command_step(ex->dg.step); /* B19: its api.request's cause */
    if (st != GZ_OK) {
        /* Fatal for the whole node (node.h, ERRORS): the list is as it was,
         * the node is poisoned and never called again; start from storage. */
        gzp_log("node-error engine=0x%04x status=%s", (unsigned)gz_node_error_area(ex->node), status_name(st));
        fail(ex, "node-error");
        keys_command_done(ex, gate, gscope, 0);
        return;
    }
    submit(ex);
    keys_command_done(ex, gate, gscope, !ex->fatal);
}

/* Confirm the oldest durable batch not yet confirmed. 1 if there was one. */
static int confirm_one(gzp_exec_t *ex)
{
    gz_batch_id_t id;
    gz_status_t st;
    gz_event_t ev;
    if (ex->fatal || !ex->store.ops->complete(ex->store.ctx, &id)) return 0;
    ex->confirms++;
#ifdef GZP_TEST_BUILD
    if (ex->number == 1 && ex->opt->test_crash_before_confirm &&
        ex->confirms == (uint64_t)ex->opt->test_crash_before_confirm) {
        gzp_log("test-crash before-confirm seq=%llu", (unsigned long long)id.sequence);
        fflush(stdout);
        _exit(GZP_EXIT_TEST);
    }
#endif
    gzpd_confirm(&ex->dg, id, gz_runner_held(&ex->runner)); /* B4 */
    st = gz_runner_confirm(&ex->runner, id);
    if (ex->storage_broken) {
        fail(ex, "storage-failed");
        return 1;
    }
    if (st != GZ_OK) {
        /* Storage reports each batch once, in order, under this incarnation:
         * anything but GZ_OK means the contract is broken somewhere. */
        fail(ex, status_name(st));
        return 1;
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_STORAGE_CONFIRMED;
    ev.u.storage.batch = id;
    deliver(ex, &ev);
    return 1;
}

static void drain(gzp_exec_t *ex)
{
    while (confirm_one(ex)) {
    }
}

/* ---- network events (never during a start: the adapter queues them) ---- */

#ifdef GZP_TEST_BUILD
/* Tests: the node's view of who is connected, as the events gave it, so that
 * a message delivered before its connection's connected (or after its
 * disconnected) shows in the output (review B of PR 27, B42). */
static struct {
    uint64_t peer;
    int n;
} seen[2 * GZP_MAX_CONNS];

static int *seen_count(uint64_t peer, int make)
{
    size_t i, free_i = sizeof seen / sizeof seen[0];
    for (i = 0; i < sizeof seen / sizeof seen[0]; i++) {
        if (seen[i].n > 0 && seen[i].peer == peer) return &seen[i].n;
        if (seen[i].n <= 0 && free_i == sizeof seen / sizeof seen[0]) free_i = i;
    }
    if (!make || free_i == sizeof seen / sizeof seen[0]) return NULL;
    seen[free_i].peer = peer;
    seen[free_i].n = 0;
    return &seen[free_i].n;
}
#endif

static void on_connected(void *ctx, const gz_link_t *link, int outbound, uint32_t key_epoch, uint32_t key_index,
                         uint64_t conn)
{
    gzp_exec_t *ex = ctx;
    gz_event_t ev;
    char hex[67];
    uint64_t peer_id = gzp_peer_id(link->remote.key);
    gzp_hex(link->remote.key, 33, hex);
    gzp_log("connected peer=%016llx key=%s outbound=%d conn=%llu", (unsigned long long)peer_id, hex, outbound,
            (unsigned long long)conn);
#ifdef GZP_TEST_BUILD
    {
        int *n = seen_count(peer_id, 1);
        if (n) (*n)++;
    }
#endif
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_PEER_CONNECTED;
    ev.u.peer.link = *link;
    ev.u.peer.outbound = outbound;
    ev.u.peer.key_epoch = key_epoch;
    ev.u.peer.key_index = key_index;
    deliver(ex, &ev);
    drain(ex);
#ifdef GZP_TEST_BUILD
    /* The test traffic's own reconnect step: send again what is unanswered. */
    gzp_testping_connected(ex->tp, ex->net, link->remote.key);
    if (!ex->fatal) gzp_fault_connected(ex->net, ex->opt, link);   /* --test-replay-propose (faults.h) */
#endif
}

static void on_disconnected(void *ctx, const gz_link_t *link, const char *why)
{
    gzp_exec_t *ex = ctx;
    gz_event_t ev;
    uint64_t peer_id = gzp_peer_id(link->remote.key);
    gzp_log("disconnected peer=%016llx why=%s", (unsigned long long)peer_id, why ? why : "-");
#ifdef GZP_TEST_BUILD
    {
        int *n = seen_count(peer_id, 0);
        if (n) (*n)--;
    }
#endif
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_PEER_DISCONNECTED;
    ev.u.peer.link = *link;
    deliver(ex, &ev);
    drain(ex);
}

static void on_message(void *ctx, const gz_link_t *link, uint16_t kind, const uint8_t scope[32],
                       const uint8_t *records, size_t len)
{
    gzp_exec_t *ex = ctx;
    gz_event_t ev;
#ifdef GZP_TEST_BUILD
    if (!seen_count(gzp_peer_id(link->remote.key), 0))
        gzp_log("test-order message-from-unreported-peer peer=%016llx",
                (unsigned long long)gzp_peer_id(link->remote.key));
    gzp_testping_message(ex->tp, link->remote.key, kind, records, len);
    gzp_fault_message(ex->opt, link, kind, records, len);
#endif
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    ev.u.message.link = *link;
    ev.u.message.kind = kind;
    memcpy(ev.u.message.scope, scope, 32);
    ev.u.message.records.data = records;
    ev.u.message.records.len = len;
    deliver(ex, &ev);
    drain(ex);
}

/* A command for a call the API holds (contract-v2.md 11): given to the node
 * as a USER_COMMAND, at once; its outcome comes back as a command-result
 * NOTIFY. -1 while the node starts or after a fatal error. */
static int api_command(void *ctx, const uint8_t *tlv, size_t len)
{
    gzp_exec_t *ex = ctx;
    gz_event_t ev;
    if (ex->starting || ex->fatal || !ex->node) return -1;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes.data = tlv;
    ev.u.user.bytes.len = len;
    deliver(ex, &ev);
    drain(ex);
    return 0;
}

/* ---- user commands ------------------------------------------------------ */

#ifdef GZP_TEST_BUILD

/* A USER_COMMAND: request_id, command code, then the arguments (already a
 * TLV stream of records 10 and up). With `api_rid`, it is shaped as the API
 * server sends a request (local-api.md 7.4): that id, a method, a path and a
 * digest (here 32 bytes derived from the arguments, not RFC 8785's). The key
 * port's command gate runs on every USER_COMMAND as it is delivered (#53, H1). */
static void deliver_command(gzp_exec_t *ex, uint16_t code, const uint8_t *args, size_t args_len, const char *api_rid)
{
    uint8_t *buf = malloc(args_len + 192), c2[2], dig[32];
    char rid[72];
    size_t at = 0, cap = args_len + 192;
    gz_event_t ev;
    if (!buf) abort();
    if (api_rid) snprintf(rid, sizeof rid, "%s", api_rid);
    else snprintf(rid, sizeof rid, "p-%llu-%llu", (unsigned long long)ex->incarnation,
                  (unsigned long long)++ex->next_request);
    gz_put_u16(c2, code);
    memset(dig, 0x5a, sizeof dig);
    for (size_t i = 0; i < args_len; i++) dig[i % 32] ^= args[i];
    if (gz_rec_put(buf, cap, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)rid, strlen(rid)) != GZ_OK ||
        (api_rid && (gz_rec_put(buf, cap, &at, GZ_CMD_REC_METHOD, (const uint8_t *)"PUT", 3) != GZ_OK ||
                     gz_rec_put(buf, cap, &at, GZ_CMD_REC_PATH, (const uint8_t *)"/api/v1/test", 12) != GZ_OK ||
                     gz_rec_put(buf, cap, &at, GZ_CMD_REC_DIGEST, dig, 32) != GZ_OK)) ||
        gz_rec_put(buf, cap, &at, GZ_CMD_REC_COMMAND, c2, 2) != GZ_OK) {
        free(buf);
        return;
    }
    if (args_len) memcpy(buf + at, args, args_len);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes.data = buf;
    ev.u.user.bytes.len = at + args_len;
    gzp_log("command id=%s code=0x%04x", rid, (unsigned)code);
    deliver(ex, &ev);
    drain(ex);
    free(buf);
}

/* Test commands from standard input (--test-commands), one per line:
 *   cmd CODE [ARGS-HEX]   a USER_COMMAND (CODE hex, ARGS a TLV stream of records 10 and up)
 *   api CODE RID [ARGS-HEX]       the same as an API request with id RID (method, path, digest)
 *   chain-tx TXID-HEX CONF [H]    a GZ_CHAIN_TX_CONFIRMED report (in the block at height H when given)
 *   chain-unconf TXID-HEX         a GZ_CHAIN_TX_UNCONFIRMED report (reorganised out)
 *   tip HEIGHT                    a GZ_CHAIN_NEW_TIP
 *   chain-broadcast TX-HEX        bytes straight to the chain adapter's broadcast (pchain.c), as a
 *                                 BROADCAST action would; the result comes back as an event
 *   chain-package TXS-HEX PLEN    the same for a package: TXS the parent's PLEN bytes, then the child's
 *   raw-kind KIND [zero]          a raw factory message of KIND on every connection
 *   sync-fail-ping                the next batch that holds a ping record is written and its sync fails
 * During a start a command is answered 503 node_stopped (contract-v2.md 1),
 * and the other lines wait. */
/* il-holds (test build): the node's holds as the idle lock reads them
 * (gz_node_il_holds), and the manual lock's answer over the node itself
 * (core/lock with the node's freeze and holds), so a program test reaches
 * the holds' source with no interface (revlbb M3: mutant 1 at its source). */
static void tl_freeze(void *c, int on) { gz_node_il_freeze(((gzp_exec_t *)c)->node, on); }
static void tl_holds(void *c, gz_il_holds_t *h) { gz_node_il_holds(((gzp_exec_t *)c)->node, h); }
static uint32_t tl_unreleased(void *c) { return gz_node_il_unreleased(((gzp_exec_t *)c)->node); }

static void test_il_holds(gzp_exec_t *ex)
{
    gz_il_holds_t h, out;
    gz_il_t il;
    gz_il_port_t port = {ex, tl_freeze, tl_holds, tl_unreleased, NULL};
    int r;
    if (!ex->node || ex->starting) {
        gzp_log("test-il-holds none");
        return;
    }
    gz_node_il_holds(ex->node, &h);
    for (uint32_t i = 0; i < h.n_items && i < GZ_IL_MAX_ITEMS; i++)
        gzp_log("test-il-item i=%u kind=%u amount=%llu by=%u h=%u", (unsigned)i, (unsigned)h.items[i].kind,
                (unsigned long long)h.items[i].amount_sat, (unsigned)h.items[i].deadline, (unsigned)h.items[i].h);
    gzp_log("test-il-holds items=%u round=%u open=%u duty=%u amount=%llu earliest=%u", (unsigned)h.n_items,
            (unsigned)h.n_round, (unsigned)h.n_host_open, (unsigned)h.n_host_duty, (unsigned long long)gz_il_amount(&h),
            (unsigned)gz_il_earliest(&h));
    {
        static char pj[8192];
        gzp_il_test_params(&h, pj, sizeof pj);
        gzp_log("test-il-params %s", pj);
    }
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    r = gz_il_manual(&il, 1, &port, &out);
    gzp_log("test-il-manual answer=%d frozen=%d items=%u amount=%llu earliest=%u", r, gz_node_il_frozen(ex->node),
            (unsigned)out.n_items, (unsigned long long)gz_il_amount(&out), (unsigned)gz_il_earliest(&out));
    if (gz_node_il_frozen(ex->node)) gz_node_il_freeze(ex->node, 0);   /* a test probe never leaves it frozen */
}

static void test_line(gzp_exec_t *ex, char *line)
{
    char *w = strtok(line, " "), *a1 = strtok(NULL, " "), *a2 = strtok(NULL, " "), *a3, *api = NULL;
    gz_event_t ev;
    if (!w) return;
    if (!strcmp(w, "api") && a1 && a2) {
        api = a2;
        a2 = strtok(NULL, " ");
    }
    if ((api || !strcmp(w, "cmd")) && a1) {
        unsigned long code = strtoul(a1, NULL, 16);
        size_t n = a2 ? strlen(a2) / 2 : 0;
        uint8_t *args = malloc(n + 1);
        if (!args) abort();
        if (ex->starting) {
            gzp_log("command-answer status=503 code=node_stopped reason=rebuilding");
        } else if (code <= 0xffff && (!a2 || gzp_unhex(a2, strlen(a2), args, n))) {
            deliver_command(ex, (uint16_t)code, args, n, api);
        } else {
            gzp_log("test-command bad line");
        }
        free(args);
        return;
    }
    a3 = strtok(NULL, " ");
    if (!strncmp(w, "disc-", 5)) {   /* discovery's test hook (disc.h) */
        gzp_disc_test_line(ex->disc, w, a1, a2);
        return;
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    if (!strcmp(w, "chain-tx") && a1 && a2 && strlen(a1) == 64 && gzp_unhex(a1, 64, ev.u.chain.txid, 32)) {
        ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
        ev.u.chain.confirmations = (uint32_t)strtoul(a2, NULL, 10);
        if (a3) ev.u.chain.height = (uint32_t)strtoul(a3, NULL, 10);   /* its block's height, when given */
        gzp_log("test-chain-report confirmations=%u", ev.u.chain.confirmations);
        gzpc_report(&ev.u.chain);
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "chain-unconf") && a1 && strlen(a1) == 64 && gzp_unhex(a1, 64, ev.u.chain.txid, 32)) {
        /* chain-unconf TXID: a watched transaction no longer confirmed (reorganised out; spec/exit.md C-9) */
        ev.u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
        gzp_log("test-chain-unconfirmed");
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "chain-spend") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
               gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        /* chain-spend OUTPOINT_TXID VOUT SPENDER_TXID [CONFIRMATIONS]: a watched outpoint spent (SL2-E1b) */
        char *a4 = strtok(NULL, " ");
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        ev.u.chain.confirmations = a4 ? (uint32_t)strtoul(a4, NULL, 10) : 1;
        gzp_log("test-chain-spend vout=%u confirmations=%u", ev.u.chain.outpoint.vout, ev.u.chain.confirmations);
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "chain-unspend") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
               gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        /* chain-unspend OUTPOINT_TXID VOUT SPENDER_TXID: the spender reported has left the chain and the
         * mempools; the outpoint is unspent again (a reorganisation; S3-4) */
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        gzp_log("test-chain-unspend vout=%u", ev.u.chain.outpoint.vout);
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "chain-watch") && a1 && a2 && a3 && strlen(a2) == 64 &&
               gzp_unhex(a2, 64, ev.u.chain.outpoint.txid, 32) &&
               (!strcmp(a1, "synced") || !strcmp(a1, "pending") || !strcmp(a1, "failed"))) {
        /* chain-watch synced|pending|failed OUTPOINT_TXID VOUT: the chain view's word on an outpoint watch
         * (action.h, WATCHES): its first answer for this tip, an answer put off, or one it cannot give (S3-4) */
        ev.u.chain.kind = !strcmp(a1, "synced") ? GZ_CHAIN_WATCH_SYNCED
                        : !strcmp(a1, "pending") ? GZ_CHAIN_WATCH_PENDING : GZ_CHAIN_WATCH_FAILED;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a3, NULL, 10);
        ev.u.chain.is_tx = 0;
        gzp_log("test-chain-watch %s vout=%u", a1, ev.u.chain.outpoint.vout);
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "chain-spend-one") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
               gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        /* chain-spend-one OUTPOINT_TXID VOUT SPENDER_TXID: one chain source's verified spend (event.h
         * GZ_CHAIN_SPEND_ONE_SOURCE; fix round 3), as pchain.c gives it */
        ev.u.chain.kind = GZ_CHAIN_SPEND_ONE_SOURCE;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        gzp_log("test-chain-spend-one vout=%u", ev.u.chain.outpoint.vout);
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "tip") && a1) {
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = (uint32_t)strtoul(a1, NULL, 10);
        gzpc_report(&ev.u.chain);
        deliver(ex, &ev);
        drain(ex);
    } else if (!strcmp(w, "chain-broadcast") && a1 && strlen(a1) % 2 == 0) {
        size_t n = strlen(a1) / 2;
        uint8_t *tx = malloc(n + 1);
        if (!tx) abort();
        if (gzp_unhex(a1, strlen(a1), tx, n)) {
            gzp_log("test-chain-broadcast len=%zu", n);
            chain_answer(ex, gzp_chain_broadcast(ex->chain, tx, n, NULL), "chain-backlog-full");
        } else {
            gzp_log("test-command bad line");
        }
        free(tx);
    } else if (!strcmp(w, "chain-package") && a1 && a2 && strlen(a1) % 2 == 0) {
        size_t n = strlen(a1) / 2, plen = (size_t)strtoul(a2, NULL, 10);
        uint8_t *tx = malloc(n + 1);
        if (!tx) abort();
        if (gzp_unhex(a1, strlen(a1), tx, n)) {
            gzp_log("test-chain-package len=%zu parent=%zu", n, plen);
            if (gzp_chain_broadcast_package(ex->chain, tx, n, plen) < 0) gzp_log("chain-backlog-full");
        } else {
            gzp_log("test-command bad line");
        }
        free(tx);
    } else if (!strcmp(w, "bypass-send") && a1) {
        /* DG-T1's planted bypass: a message queued below gzp_net_send, with no net.send */
        gzp_net_test_bypass(ex->net, (uint16_t)strtoul(a1, NULL, 10));
    } else if (!strcmp(w, "bypass-save")) {
        /* DG-T1's planted bypass: one batch appended without do_save, so with no journal.batch.
         * It takes the runner's next sequence (issued moved on with it, so that the store's
         * confirmation names a batch the runner knows); a test-only record type, never replayed
         * because the plant is made at the end of a run. */
        static const uint8_t b4[4] = {0x0b, 0x1a, 0x55, 0x00};
        gz_record_t r = {.type = 0x7e57fffeu, .bytes = {b4, sizeof b4}};
        gz_batch_id_t id = {ex->runner.incarnation, ex->runner.issued + 1};
        int rc = ex->store.ops->append(ex->store.ctx, id, &r, 1);
        if (rc == 0) ex->runner.issued = id.sequence;
        gzp_log("bypass-saved incarnation=%llu sequence=%llu rc=%d", (unsigned long long)id.incarnation,
                (unsigned long long)id.sequence, rc);
    } else if (!strcmp(w, "raw-kind") && a1) {
        gzp_net_test_raw(ex->net, (uint16_t)strtoul(a1, NULL, 10), a2 && !strcmp(a2, "zero"));
    } else if (!strcmp(w, "key-secret") && a1 && a2) {
        uint8_t sk[32];
        int ok = port_secret(ex, (uint32_t)strtoul(a1, NULL, 10), (uint32_t)strtoul(a2, NULL, 10), sk);
        gzw_wipe(sk, sizeof sk);
        gzp_log("test-key-secret epoch=%s index=%s ok=%d", a1, a2, ok);
    } else if (!strcmp(w, "il-holds")) {
        test_il_holds(ex);
    } else if (!strcmp(w, "sync-fail-ping")) {
        if (ex->store.ops->test_fail_next_ping) ex->store.ops->test_fail_next_ping(ex->store.ctx);
        gzp_log("test-sync-fail armed for the next ping record");
    } else {
        gzp_log("test-command bad line");
    }
}

/* Read what standard input has and act on each whole line. During a start
 * only commands are taken (and refused); other lines stay for later. */
static void read_commands(gzp_exec_t *ex)
{
    for (;;) {
        char *nl;
        ssize_t r;
        if (ex->in_len < sizeof ex->in - 1 && !ex->in_eof) {
            r = read(0, ex->in + ex->in_len, sizeof ex->in - 1 - ex->in_len);
            if (r > 0) ex->in_len += (size_t)r;
            else if (r == 0) ex->in_eof = 1;
        }
        ex->in[ex->in_len] = 0;
        nl = memchr(ex->in, '\n', ex->in_len);
        if (!nl) {
            if (ex->in_len == sizeof ex->in - 1) ex->in_len = 0; /* an overlong line: dropped */
            return;
        }
        if (ex->starting && strncmp(ex->in, "cmd ", 4) != 0) return;
        *nl = 0;
        {
            size_t n = (size_t)(nl - ex->in) + 1;
            test_line(ex, ex->in); /* in place: nothing reads the buffer meanwhile */
            memmove(ex->in, ex->in + n, ex->in_len - n);
            ex->in_len -= n;
        }
        if (ex->fatal) return;
    }
}
#endif

/* ---- the start ---------------------------------------------------------- */

static int rd_next(void *ctx, gz_stored_batch_t *b)
{
    gzp_exec_t *ex = ctx;
    gzp_batch_t sb;
    if (!ex->store.ops->next(ex->store.ctx, &sb)) {
        gzpd_replay(&ex->dg, 2, ex->dg.replay_pass, NULL, ex->dg.replay_batches); /* B12 */
        return 0;
    }
    b->id = sb.id;
    b->records = sb.records;
    b->n_records = sb.n_records;
    ex->dg.replay_batches++;
    gzpd_replay(&ex->dg, 1, ex->dg.replay_pass, b, 0);
    return 1;
}

static void rd_rewind(void *ctx)
{
    gzp_exec_t *ex = ctx;
    ex->store.ops->rewind(ex->store.ctx);
    ex->dg.replay_pass++;
    ex->dg.replay_batches = 0;
    gzpd_replay(&ex->dg, 0, ex->dg.replay_pass, NULL, 0);
}

/* The key port's epoch at a start (keys.md 3): that of the newest key_epoch
 * record in storage, 0 if there is none; with the restore marker, nothing
 * at all until the restore batch's new epoch is saved (do_save), so the
 * backup's slots load without their old keys (safety-rule.md C12, R3).
 * Every scoped secret is gone at a start (composite-node.md 12.2). */
static void keys_from_storage(gzp_exec_t *ex, int restored)
{
    gzp_batch_t sb;
    uint32_t epoch = 0;
    size_t i;
    memset(ex->keys->slots, 0, sizeof ex->keys->slots);
    gzp_keys_set_epoch(ex->keys, 0);
    ex->keys->highest_index = 0;
    ex->store.ops->rewind(ex->store.ctx);
    /* The activity list is rebuilt from the journal, as the node rebuilds its keys (activity.h). */
    if (ex->api) gzp_api_activity_reset(ex->api);
    if (ex->api) gzp_api_journal_reset(ex->api);
    while (ex->store.ops->next(ex->store.ctx, &sb))
        for (i = 0; i < sb.n_records; i++) {
            gz_bytes_t v;
            if (sb.records[i].type == GZ_RECORD_ACTIVITY) activity_note(ex, &sb.records[i], sb.id.sequence, 0);
            if (ex->api) gzp_api_journal_record(ex->api, &sb.records[i], 0);
            keys_note_record(ex, &sb.records[i], 0);
            if (sb.records[i].type == GZ_RECORD_KEY_EPOCH && gz_rec_find(sb.records[i].bytes, 2, &v) == 1 &&
                v.len == 4) {
                epoch = gz_get_u32(v.data);
                gzp_keys_set_epoch(ex->keys, epoch); /* key_index records after it are this epoch's */
            }
        }
    ex->store.ops->rewind(ex->store.ctx);
    gzp_keys_forget_all(ex->keys);
    gzp_keys_set_epoch(ex->keys, epoch);
    gzp_keys_freeze(ex->keys, restored);
    gzp_log("keys epoch=%08x frozen=%d held=%zu", (unsigned)ex->keys->epoch, ex->keys->frozen,
            gzp_keys_scopes_held(ex->keys));
}

/* ---- the member's penalty file (pfile.h, SL2-D1) ------------------------- */

static gz_chpf_entry_t pf_entry; /* large: one at a time, on the loop's thread */
static void pf_position(gzp_exec_t *ex, gz_chpf_entry_t *e, gz_batch_id_t id);

/* ---- the bundle, watch.gzw (design 2 W3; exit_bundle.h) -------------------
 * Each factory's exit_plan and payouts_held records as the journal holds
 * them, by scope and funding outpoint, while its exit has not ended: a lobby
 * may have several acked attempts, any of which can still be the one funded
 * (docs/notes/d2-open.md 6.4), so each has its own entry until its channel's
 * index is retired (its funding is Dead). The bundle is written whole
 * from them, at every unlocked start (exit.md W4: rebuilt from the journal)
 * and in the save of a batch that changes them, before that save is
 * confirmed. The member's exit_plan is saved in its ack's batch (signslot.c,
 * rev207b M-1), so the plan is in the bundle before round_ack; payouts_held
 * joins it in the round-outcome batch once G2 is wired (exit.md 3.3, 6.6).
 *
 * Only a live member's design-2 factory goes in: one with both records
 * whose entry loads (a host plan and a design-1 plan never have payouts
 * held; an ended exit's scope is dropped at its exit_ended). The set has no
 * bound of its own: a wallet holds many factories over its life (quick read
 * of #207, H1). Past GZ_XB_MAX_FACTORIES live entries (more than the node's
 * live plans, so never from a journal the node took) the most urgent, the
 * earliest E, are kept and the rest said; a bundle never stops a start, a
 * penalty or an exit. */
static struct bun {
    uint8_t scope[32];
    uint8_t funding[36];         /* txid, output index as the records have it */
    uint8_t leaf[32];            /* with `held`: the channel's id */
    uint8_t *plan, *held;
    size_t plan_len, held_len;
} *BUN;
static size_t BUN_N, BUN_CAP;
static gz_xe_t *BUN_CHECK;   /* the load check's engine (large), made once */

static void bun_free_at(size_t i)
{
    free(BUN[i].plan);
    free(BUN[i].held);
    BUN[i] = BUN[--BUN_N];
}

/* The channel of a payouts_held record, by the output its channel payout spends. 0: not a held set. */
static int bun_leaf(gz_bytes_t held, uint8_t leaf[32])
{
    static gz_xe_held_t *h;      /* large: made once */
    if (!h && !(h = malloc(sizeof *h))) abort();
    if (!gz_xe_held_decode(held.data, held.len, h)) return 0;
    for (size_t j = 0; j < h->n; j++)
        if (h->p[j].kind == GZ_PAYOUT_CHANNEL) return memcpy(leaf, h->p[j].spent.txid, 32), 1;
    return 0;
}

/* channel_index, state 3: that attempt's channel can never exist, so its entry goes. 1 when one did. */
static int bun_retired(const gz_record_t *r)
{
    gz_bytes_t id, st;
    int n = 0;
    if (gz_rec_find(r->bytes, 2, &id) != 1 || id.len != 32 || gz_rec_find(r->bytes, 18, &st) != 1 || st.len != 1 ||
        st.data[0] != 3)
        return 0;
    for (size_t i = BUN_N; i-- > 0;)
        if (BUN[i].held && memcmp(BUN[i].leaf, id.data, 32) == 0) bun_free_at(i), n = 1;
    return n;
}

/* The entry of this scope and funding; for a plan, else the scope's plan that has no payouts yet, which it replaces (a
 * design-1 or a host's plan never has any). BUN_N: none. */
static size_t bun_find(const uint8_t scope[32], const uint8_t funding[36], int plan)
{
    size_t bare = BUN_N;
    for (size_t i = 0; i < BUN_N; i++) {
        if (memcmp(BUN[i].scope, scope, 32) != 0) continue;
        if (memcmp(BUN[i].funding, funding, 36) == 0) return i;
        if (plan && !BUN[i].held) bare = i;
    }
    return bare;
}

/* 1 when the record changed what the bundle holds, else 0. */
static int bun_note(const gz_record_t *r)
{
    gz_bytes_t v, fo = {NULL, 0};
    uint8_t leaf[32] = {0};
    size_t i;
    uint8_t **dst;
    size_t *dl;
    if (r->type == 0x0005001cu /* channel_index */) return bun_retired(r);
    if (r->type != GZ_XE_REC_PLAN && r->type != GZ_XE_REC_PAYOUTS_HELD && r->type != GZ_XE_REC_ENDED) return 0;
    if (gz_rec_find(r->bytes, 0, &v) != 1 || v.len != 32) return 0;   /* the engine's to refuse */
    if (r->type == GZ_XE_REC_ENDED) {                                  /* the exit is over: out of the bundle */
        int n = 0;
        for (i = BUN_N; i-- > 0;)
            if (memcmp(BUN[i].scope, v.data, 32) == 0) bun_free_at(i), n = 1;
        return n;
    }
    /* the funding outpoint: exit_plan field 4, payouts_held field 2 */
    if (gz_rec_find(r->bytes, r->type == GZ_XE_REC_PLAN ? 4 : 2, &fo) != 1 || fo.len != 36) return 0;
    if (r->type == GZ_XE_REC_PAYOUTS_HELD && !bun_leaf(r->bytes, leaf)) return 0;
    i = bun_find(v.data, fo.data, r->type == GZ_XE_REC_PLAN);
    if (i == BUN_N) {
        if (BUN_N == BUN_CAP) {
            BUN_CAP = BUN_CAP ? 2 * BUN_CAP : 16;
            BUN = realloc(BUN, BUN_CAP * sizeof *BUN);
            if (!BUN) abort();
        }
        memset(&BUN[i], 0, sizeof BUN[i]);
        memcpy(BUN[i].scope, v.data, 32);
        BUN_N++;
    }
    memcpy(BUN[i].funding, fo.data, 36);
    if (r->type == GZ_XE_REC_PAYOUTS_HELD) memcpy(BUN[i].leaf, leaf, 32);
    dst = r->type == GZ_XE_REC_PLAN ? &BUN[i].plan : &BUN[i].held;
    dl = r->type == GZ_XE_REC_PLAN ? &BUN[i].plan_len : &BUN[i].held_len;
    if (*dst && *dl == r->bytes.len && memcmp(*dst, r->bytes.data, *dl) == 0) return 0;
    free(*dst);
    *dst = malloc(r->bytes.len ? r->bytes.len : 1);
    if (!*dst) abort();
    memcpy(*dst, r->bytes.data, r->bytes.len);
    *dl = r->bytes.len;
    return 1;
}

static void bun_clear(void)
{
    while (BUN_N) bun_free_at(BUN_N - 1);
}

/* B10, the deadline list (storage-encryption.md 8.7.2; local-api.md 4.10
 * IL-8; B0-13): one entry per released, unremoved incoming payment, with
 * the channel's slot, the payment's id, h and go_on_chain_by(h); heights
 * and local numbers only. It is the payment engine's state after the step
 * whose batch is being saved, so an entry is written in the batch of its
 * release and removed in the batch that ends it, before that batch is
 * confirmed (8.7.4 rule 1). At an unlocked start the list of the bundle on
 * disk is kept until the node has started and gives its own (a crash right
 * after a release restarts with the entry; IL-8's restart variant). Exit
 * steps that need the key (kind 2) have no source yet: blank to fill with
 * the exit engine's key-needing steps. */
static gz_xb_deadline_t BDL[GZ_XB_MAX_DEADLINES];
static size_t BDL_N;

/* 1 when the list changed. D-lockbuild-1: from the engine's state at the
 * save hook, not by parsing the payment records. */
static size_t bdl_items(const gz_il_holds_t *h, gz_xb_deadline_t *d, size_t cap)
{
    size_t n = 0;
    for (uint32_t i = 0; i < h->n_items && i < GZ_IL_MAX_ITEMS && n < cap; i++) {
        const gz_il_item_t *it = &h->items[i];
        if (it->kind != GZ_IL_K_PAYMENT_CLAIM || !it->deadline) continue;
        memset(&d[n], 0, sizeof d[n]);
        d[n].kind = GZ_XB_DL_PAYMENT;
        d[n].a = (uint32_t)it->id;
        d[n].b = it->ch;
        d[n].h = it->h;
        d[n].deadline = it->deadline;
        n++;
    }
    return n;
}

/* B10 (IL-8), at a save (`a`) or at the end of a start (NULL). Entries are
 * added from the node's holds now: before the batch that releases is
 * confirmed (8.7.4 rule 1), and fail closed. An entry is removed only in a
 * batch whose own payment record shows the payment no longer released, and
 * the node no longer reports it (revlba L-3): never from an engine that is
 * held or not set up (it writes no payment record), never at a start, and
 * never at a batch before the one that records the end (revlbb M2). Kind 2
 * has no dated source (D-235-2). 1 when the list changed. */
static int bdl_refresh(gzp_exec_t *ex, const gz_action_t *a)
{
    gz_il_holds_t h, r;
    gz_xb_deadline_t cur[GZ_XB_MAX_DEADLINES], snap[GZ_XB_MAX_DEADLINES], d[GZ_XB_MAX_DEADLINES];
    size_t nc, ns = 0, n = 0;
    int have_rec = 0;
    if (!ex->node) return 0;
    gz_node_il_holds(ex->node, &h);
    nc = bdl_items(&h, cur, GZ_XB_MAX_DEADLINES);
    for (size_t i = 0; a && i < a->u.save.n_records; i++)
        if (gz_node_il_claims_rec(ex->node, &a->u.save.records[i], &r) >= 0) {   /* the batch's last one counts */
            have_rec = 1;
            ns = bdl_items(&r, snap, GZ_XB_MAX_DEADLINES);
        }
    n = gz_xb_dl_merge(BDL, BDL_N, cur, nc, snap, ns, have_rec, d, GZ_XB_MAX_DEADLINES);   /* RULE-IL:B10_MERGE */
    if (n == BDL_N) {
        size_t k;
        for (k = 0; k < n; k++)
            if (d[k].kind != BDL[k].kind || d[k].a != BDL[k].a || d[k].b != BDL[k].b || d[k].h != BDL[k].h ||
                d[k].deadline != BDL[k].deadline)
                break;
        if (k == n) return 0;
    }
    memcpy(BDL, d, n * sizeof d[0]);
    BDL_N = n;
    gzp_log("bundle-deadlines n=%zu unlock_by=%u", n, (unsigned)gz_xb_unlock_by(BDL, BDL_N));
    for (size_t k = 0; k < n; k++)
        gzp_log("bundle-deadline kind=%u payment=%u channel=%u h=%u by=%u", (unsigned)BDL[k].kind, (unsigned)BDL[k].a,
                (unsigned)BDL[k].b, (unsigned)BDL[k].h, (unsigned)BDL[k].deadline);
    return 1;
}

/* At an unlocked start: the list the bundle on disk holds, kept until the
 * node gives its own (D-lockbuild-2). */
static void bdl_from_disk(gzp_exec_t *ex)
{
    const char *why = NULL;
    size_t len = 0, n = 0;
    uint8_t *c = gzp_bundle_read(ex->pf, &len, &why);
    BDL_N = 0;
    if (!c) return;
    if (gz_xb_deadlines_get((gz_bytes_t){ c, len }, BDL, GZ_XB_MAX_DEADLINES, &n) == 1) BDL_N = n;
    memset(c, 0, len);
    free(c);
}

struct bun_pick {
    uint8_t *bytes;
    size_t len;
    uint32_t end_height;
};

static int bun_by_e(const void *a, const void *b)
{
    const struct bun_pick *x = a, *y = b;
    return (x->end_height > y->end_height) - (x->end_height < y->end_height);
}

/* The bundle from what BUN holds: every live member factory with both
 * records whose entry loads as the locked watcher will load it, the earliest
 * E first when more than the bundle holds. When none is left and a bundle
 * exists, it is written again empty (a new counter), so a locked watcher
 * never runs an exit that has ended. 0, or -1 when the file could not be
 * written. */
static int bun_write(gzp_exec_t *ex)
{
    struct bun_pick *pk = NULL;
    gz_bytes_t e[GZ_XB_MAX_FACTORIES];
    uint8_t *c = NULL;
    size_t n = 0, live = 0, total = 64, cl = 0;
    int r = -1;
    if (BUN_N && !(pk = calloc(BUN_N, sizeof *pk))) abort();
    for (size_t i = 0; i < BUN_N; i++) {
        size_t cap, len = 0;
        gz_xb_err_t lr;
        uint8_t *ent;
        if (!BUN[i].plan || !BUN[i].held) continue;   /* a host or design-1 plan: no payouts held */
        cap = BUN[i].plan_len + BUN[i].held_len + 64;
        if (!(ent = malloc(cap))) abort();
        if (gz_xb_entry(BUN[i].scope, (gz_bytes_t){ BUN[i].plan, BUN[i].plan_len },
                        (gz_bytes_t){ BUN[i].held, BUN[i].held_len }, ent, cap, &len) != GZ_XB_OK) {
            gzp_log("bundle-entry-refused why=entry");
            free(ent);
            continue;
        }
        if (!BUN_CHECK && !(BUN_CHECK = malloc(sizeof *BUN_CHECK))) abort();
        if ((lr = gz_xb_load(BUN_CHECK, NULL, (gz_bytes_t){ ent, len })) != GZ_XB_OK) {
            /* what the journal's engine took, the watcher refuses: said, and the others still go in */
            gzp_log("bundle-entry-refused why=%u", (unsigned)lr);
            free(ent);
            continue;
        }
        pk[live].bytes = ent;
        pk[live].len = len;
        pk[live].end_height = BUN_CHECK->plan.end_height;
        live++;
    }
    if (live > GZ_XB_MAX_FACTORIES) {
        qsort(pk, live, sizeof *pk, bun_by_e);
        gzp_log("bundle-over-cap live=%zu kept=%u dropped=%zu", live, GZ_XB_MAX_FACTORIES,
                live - GZ_XB_MAX_FACTORIES);
    }
    n = live < GZ_XB_MAX_FACTORIES ? live : GZ_XB_MAX_FACTORIES;
    for (size_t k = 0; k < n; k++) {
        e[k].data = pk[k].bytes;
        e[k].len = pk[k].len;
        total += pk[k].len + 16;
    }
    if (n == 0 && BDL_N == 0 && access(ex->pf->bundle_path, F_OK) != 0) {
        r = 0;   /* nothing to hold, and no bundle to empty */
        goto out;
    }
    total += BDL_N * GZ_XB_DL_LEN + 16;
    if (!(c = malloc(total))) abort();
    if (gz_xb_contents_dl(e, n, BDL, BDL_N, c, total, &cl) == GZ_XB_OK && gzp_bundle_write(ex->pf, c, cl) == 0) {
        gzp_log("bundle-written factories=%zu counter=%llu bytes=%zu deadlines=%zu", n,
                (unsigned long long)ex->pf->bundle_counter, cl, BDL_N);
        r = 0;
    }
out:
    for (size_t k = 0; k < live; k++) free(pk[k].bytes);
    free(pk);
    free(c);
    if (r != 0) gzp_log("bundle-write-failed");
    return r;
}

static int pf_on_save(gzp_exec_t *ex, const gz_action_t *a)
{
    size_t i;
    int changed = 0;
    for (i = 0; i < a->u.save.n_records; i++) changed |= bun_note(&a->u.save.records[i]);
    changed |= bdl_refresh(ex, a);   /* B10 in the same batch (IL-8) */
    if (changed && bun_write(ex) != 0) return -1;
    for (i = 0; i < a->u.save.n_records; i++) {
        int r = gzp_lwatch_entry_of(&a->u.save.records[i], &pf_entry);
        if (r < 0) return -1;
        if (r == 0) continue;
        pf_position(ex, &pf_entry, a->u.save.batch);
        if (gzp_pfile_append(ex->pf, &pf_entry) != 0) return -1;
        gzp_log("pfile-append n=%llu count=%llu record_count=%llu", (unsigned long long)pf_entry.n,
                (unsigned long long)ex->pf->count, (unsigned long long)ex->pf->rec_count);
    }
    return 0;
}

/* At every unlocked start (storage 8.7.4 rules 4 and 7; rev2nd203 H-1):
 * the file must hold every entry the journal holds, and it never loses
 * one. The journal's missing entries are appended to it (the union). A file
 * holding an entry the journal lacks is NEWER than the journal: rollback
 * evidence, never rewritten from the older journal. A copy is kept as
 * watch.gzp.newer, the merge keeps its entries, the store record's count is
 * never lowered, and the journal is reported behind. */
static struct pf_key {
    uint8_t txid[32];
    uint64_t n;
    int in_journal;
} *pf_keys;
static uint32_t pf_n_keys, pf_cap_keys;

static void pf_key(void *ctx, const gz_chpf_entry_t *e)
{
    (void)ctx;
    if (pf_n_keys == pf_cap_keys) {
        uint32_t cap = pf_cap_keys ? 2 * pf_cap_keys : 256;
        struct pf_key *k = realloc(pf_keys, cap * sizeof *k);
        if (!k) abort();
        pf_keys = k;
        pf_cap_keys = cap;
    }
    memcpy(pf_keys[pf_n_keys].txid, e->funding_txid, 32);
    pf_keys[pf_n_keys].n = e->n;
    pf_keys[pf_n_keys].in_journal = 0;
    pf_n_keys++;
}

/* Marks every file entry of the same (channel, n); 1 if there was one. */
static int pf_held(const gz_chpf_entry_t *e)
{
    int found = 0;
    for (uint32_t i = 0; i < pf_n_keys; i++)
        if (pf_keys[i].n == e->n && memcmp(pf_keys[i].txid, e->funding_txid, 32) == 0) {
            pf_keys[i].in_journal = 1;
            found = 1;
        }
    return found;
}

/* The journal position of a batch (8.7.6 types 2 and 4): the journal's
 * file_id, and the batch's (incarnation, sequence), which orders batches
 * within that file as the sync-mark offset would. */
static void pf_position(gzp_exec_t *ex, gz_chpf_entry_t *e, gz_batch_id_t id)
{
    if (!gzp_journal_store_file_id(&ex->store, e->journal_file_id)) memset(e->journal_file_id, 0, 16);
    e->journal_offset = (uint64_t)id.incarnation << 32 | (id.sequence & 0xFFFFFFFFu);
}

static int pf_from_journal(gzp_exec_t *ex)
{
    gzp_batch_t sb;
    size_t i;
    uint64_t journal = 0, added = 0, file_only = 0;
    uint64_t was_count;
    if (!ex->pf || ex->pf->state == GZP_PF_OFF) return 0;
    pf_n_keys = 0;
    (void)gzp_pfile_each(ex->pf, pf_key, NULL);
    was_count = ex->pf->count;
    bun_clear();
    bdl_from_disk(ex);
    /* first pass: which of the file's entries the journal holds; the bundle's records noted */
    ex->store.ops->rewind(ex->store.ctx);
    while (ex->store.ops->next(ex->store.ctx, &sb))
        for (i = 0; i < sb.n_records; i++) {
            int r = gzp_lwatch_entry_of(&sb.records[i], &pf_entry);
            (void)bun_note(&sb.records[i]);
            if (r < 0) return -1;
            if (r == 0) continue;
            journal++;
            (void)pf_held(&pf_entry);
        }
    for (uint32_t k = 0; k < pf_n_keys; k++)
        if (!pf_keys[k].in_journal) file_only++;
    if (file_only) {
        /* rule 4: kept before anything is added to it */
        if (gzp_pfile_keep_newer(ex->pf) != 0) return -1;
        gzp_log("pfile-newer-than-journal file_only=%llu file=%llu journal=%llu kept=watch.gzp.newer",
                (unsigned long long)file_only, (unsigned long long)was_count, (unsigned long long)journal);
    }
    /* second pass: the journal's entries the file lacks, appended */
    ex->store.ops->rewind(ex->store.ctx);
    while (ex->store.ops->next(ex->store.ctx, &sb))
        for (i = 0; i < sb.n_records; i++) {
            int r = gzp_lwatch_entry_of(&sb.records[i], &pf_entry);
            if (r < 0) return -1;
            if (r == 0 || pf_held(&pf_entry)) continue;
            pf_position(ex, &pf_entry, sb.id);
            if (gzp_pfile_append(ex->pf, &pf_entry) != 0) return -1;
            pf_key(NULL, &pf_entry);
            pf_keys[pf_n_keys - 1].in_journal = 1;
            added++;
        }
    ex->store.ops->rewind(ex->store.ctx);
    if (gzp_pfile_settle(ex->pf) != 0) return -1;
    if (added || file_only)
        gzp_log("pfile-merged from=journal added=%llu kept_file_only=%llu count=%llu was=%llu", (unsigned long long)added,
                (unsigned long long)file_only, (unsigned long long)ex->pf->count, (unsigned long long)was_count);
    gzp_log("pfile state=%s count=%llu record_count=%llu journal=%llu%s", gzp_pfile_state_name(ex->pf->state),
            (unsigned long long)ex->pf->count, (unsigned long long)ex->pf->rec_count, (unsigned long long)journal,
            ex->pf->newer_kept ? " journal_behind=1" : "");
    /* the bundle again from the journal, at every unlocked start (W4); a
     * bundle that cannot be written is said, never a stop: the unlocked node
     * runs every penalty and exit itself (quick read of #207, H1) */
    (void)bun_write(ex);
    /* the claims of the last locked run: given to the node once it runs (lwatch_claims_give) */
    (void)gzp_lwatch_claims_load(ex->pf);
    return 0;
}

/* A member's version_mismatch stop with no penalty file (no key store: every release build today; reviews A and
 * B of #315, re-check 1, D-rev315a-3 and L-R2): the journal's penalties for the locked watcher, read while the
 * journal is still open and before the keys drop. Fields 2, 8 and 10 of each S3 record (gzp_lwatch_entry_of), never
 * the snapshot; an S3 with an even field this build does not know, or a penalty that fails the penalty file's own
 * checks, is refused and counted missed (gzp_lwatch_journal_record; reviews A and B of #319, M1). Nothing is
 * written (lwatch.h). */
static void version_penalties(gzp_exec_t *ex)
{
    gzp_batch_t sb;
    size_t i;
    uint32_t ch = 0;
    uint64_t entries = 0, missed = 0;
    if (ex->opt->role == GZP_ROLE_HOST || !ex->lw || !ex->pf || ex->pf->state != GZP_PF_OFF) return;
    gzp_lwatch_journal_begin();
    ex->store.ops->rewind(ex->store.ctx);
    while (ex->store.ops->next(ex->store.ctx, &sb))
        for (i = 0; i < sb.n_records; i++) gzp_lwatch_journal_record(&sb.records[i]);
    ex->store.ops->rewind(ex->store.ctx);
    (void)gzp_lwatch_journal_held(&ch, &entries, &missed);
    gzp_log("version-penalties source=journal channels=%u entries=%llu missed=%llu", (unsigned)ch,
            (unsigned long long)entries, (unsigned long long)missed);
}

/* The claims gzp_lwatch_claims_load read, as one GZ_CMD_CHAN_LOCKED_CLAIMS. */
static void lwatch_claims_give(gzp_exec_t *ex)
{
    uint32_t n = gzp_lwatch_claims_n(), i;
    uint8_t *buf, c2[2];
    size_t at = 0, cap;
    gz_event_t ev;
    uint64_t issued;
    if (!n || !ex->pf || ex->fatal) return;
    cap = 160 + (size_t)n * GZ_CHPF_CLAIM_LEN;
    buf = malloc(cap);
    if (!buf) abort();
    gz_put_u16(c2, GZ_CMD_CHAN_LOCKED_CLAIMS);
    {
        uint8_t *all = malloc((size_t)n * GZ_CHPF_CLAIM_LEN);
        if (!all) abort();
        for (i = 0; i < n; i++) gz_chpf_claim_encode(gzp_lwatch_claim(i), all + (size_t)i * GZ_CHPF_CLAIM_LEN);
        if (gz_rec_put(buf, cap, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)"lwatch-claims", 13) != GZ_OK ||
            gz_rec_put(buf, cap, &at, GZ_CMD_REC_COMMAND, c2, 2) != GZ_OK ||
            gz_rec_put(buf, cap, &at, 12, all, (size_t)n * GZ_CHPF_CLAIM_LEN) != GZ_OK) {
            free(all);
            free(buf);
            gzp_log("lwatch-claims-given n=%u ok=0", (unsigned)n);
            return;
        }
        free(all);
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes.data = buf;
    ev.u.user.bytes.len = at;
    issued = ex->runner.issued;
    deliver(ex, &ev);
    drain(ex);
    free(buf);
    /* the store's append is durable when it returns (store.h); a fatal
     * error leaves the log for the next start (the node ignores a claim it
     * already holds) */
    if (ex->fatal) return;
    /* a journal behind the penalty file (H-1) cannot know a newer penalty:
     * the log is kept for a start on the journal that does */
    gzp_log("lwatch-claims-given n=%u batches=%llu log_reset=%d", (unsigned)n,
            (unsigned long long)(ex->runner.issued - issued),
            ex->pf->newer_kept ? 0 : gzp_pfile_log_reset(ex->pf) == 0);
}

/* node.h's stepped start. Between steps, storage confirmations (and only
 * those) are given to the node; GZ_WAITING waits for the next one. */
static void start_node(gzp_exec_t *ex)
{
    gz_storage_reader_t rd;
    int more = 1;
    unsigned steps = 0;
    memset(&rd, 0, sizeof rd);
    rd.next = rd_next;
    rd.rewind = rd_rewind;
    rd.ctx = ex;
    rd.incarnation = ex->incarnation;
    rd.restored = ex->store.ops->restored(ex->store.ctx);
    rd.guard.data = NULL;
    rd.guard.len = 0;
    if (rd.restored && ex->store.ops->guard &&
        ex->store.ops->guard(ex->store.ctx, &rd.guard.data, &rd.guard.len) == 1)
        gzp_log("restore-guard-file counter=%llu", (unsigned long long)(rd.guard.len >= 48 ? gz_get_u64(rd.guard.data + 40) : 0));
    /* A record another version wrote is found before anything the journal feeds is written: the penalty file,
     * its store record and the watch bundle stay as that version left them (spec/journal.md 5 step 7; reviews
     * A and B of #315, M1) */
    if (gz_node_version_scan(ex->node, &rd) == GZ_ERR_VERSION) {
        gzp_log("version-scan status=%s", status_name(GZ_ERR_VERSION));
        version_stop(ex);
        return;
    }
    keys_from_storage(ex, rd.restored);
    if (pf_from_journal(ex) != 0) {
        fail(ex, "penalty-file-failed");
        return;
    }
    ex->store.ops->rewind(ex->store.ctx);
    while (more && !ex->fatal) {
        gz_status_t st;
        gz_action_list_reset(&ex->list);
        gzpd_step_begin(&ex->dg, NULL); /* B2: the one caller of gz_node_start */
        st = gz_node_start(ex->node, &rd, &ex->list, &more);
        gzpd_step_end(&ex->dg, st == GZ_WAITING ? GZ_OK : st, st == GZ_WAITING ? NULL : &ex->list, 0,
                      (unsigned)(st != GZ_OK && st != GZ_WAITING ? gz_node_error_area(ex->node) : 0));
        steps++;
        if (steps == 1 && (st == GZ_OK || st == GZ_WAITING)) {
            /* The walk is done: the signing setting in force is known before
             * the first list goes to the runner and before any key secret is
             * asked for. The key routing is set from it, never from the
             * option alone (review A of PR 55, H3). */
            static const char *const name[] = {"at-join", "auto", "when-unlocked"};
            int was = ex->opt->member_signing, now = (int)gz_node_member_signing(ex->node);
            ex->member_signing = now;
            if (ex->api) {                     /* the calls under at_join ask for the passphrase (W12) */
                ex->api->member_signing = now;
                if (ex->opt->role == GZP_ROLE_HOST) {
                    memcpy(ex->api->host_key, ex->net->pub, 33);
                    ex->api->host_key_set = 1;
                }
            }
            gzp_log("member-signing in-force=%s option=%s%s", name[now % 3], name[was % 3],
                    now != was ? " source=saved" : "");
            /* The key routing from the value in force (view-objects.md 6, H3): AT_JOIN takes round secrets
             * from the scoped table only; a host derives its own (gzp_keys_set_role, #53). */
            gzp_keys_set_role(ex->keys, ex->opt->role == GZP_ROLE_HOST, ex->member_signing == GZ_MEMBER_SIGNING_AT_JOIN);
        }
        if (st == GZ_WAITING) {
            more = 1;
            /* A synchronous store has already reported every durable batch
             * (drain below), so waiting with nothing to confirm would wait
             * forever: a contract mismatch. */
            if (!confirm_one(ex)) fail(ex, "start-waits-with-nothing-to-confirm");
            continue;
        }
        if (st != GZ_OK) {
            gzp_log("node-error engine=0x%04x status=%s", (unsigned)gz_node_error_area(ex->node), status_name(st));
            if (st == GZ_ERR_VERSION) {
                version_stop(ex);
                break;
            }
            fail(ex, st == GZ_ERR_CORRUPT ? "start-storage-corrupt" : "start-failed");
            break;
        }
        submit(ex);
        drain(ex);
    }
    if (!ex->fatal) gzp_log("start steps=%u restored=%d", steps, rd.restored);
    /* B10 from the started node's own state (IL-8) */
    if (!ex->fatal && ex->pf && ex->pf->state != GZP_PF_OFF && bdl_refresh(ex, NULL)) (void)bun_write(ex);
}

/* ---- the loop ----------------------------------------------------------- */

static int min_timeout(int a, int b)
{
    if (a < 0) return b;
    if (b < 0) return a;
    return a < b ? a : b;
}

/* One poll and what follows it. During a start (until_ms != 0) only the
 * network is stepped, and the adapter queues what it reports; timers, chain
 * results and test traffic wait. Returns GZP_RUN_* or -1 to go on. */
static int turn_inner(gzp_exec_t *ex, struct pollfd *fds, size_t cap, uint64_t until_ms)
{
    uint64_t now = gzp_mono_ms();
    size_t nfds, n_net, n_api, api_at;
    int timeout = -1, t, i;
    gzpd_program_tick(now, gzp_wall_ms()); /* the trace's time limit (diagnostics 3.1) */
    if (*ex->stop) return GZP_RUN_STOP;
    if (ex->fatal) return GZP_RUN_RESTART;
    /* Back-pressure. With the synchronous store every batch is confirmed by
     * the drain, so a batch still unconfirmed here is a contract breach (and
     * an asynchronous journal must instead give the loop a descriptor to wait
     * on: store.h, M2 of the review of PR 27). */
    drain(ex);
    if (gz_runner_unconfirmed(&ex->runner) > 0) {
        fail(ex, "unconfirmed-batch-after-drain");
        return GZP_RUN_RESTART;
    }
    fds[0].fd = ex->stop_fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    /* Standard input, for test commands (test build, --test-commands). */
    fds[1].fd = -1;
    fds[1].events = POLLIN;
    fds[1].revents = 0;
#ifdef GZP_TEST_BUILD
    if (ex->opt->test_commands && !ex->in_eof) fds[1].fd = 0;
#endif
    n_net = gzp_net_pollfds(ex->net, fds + 2, cap - 3, &t, now);
    nfds = 2 + n_net;
    /* The chain worker's wake fd: readable when it has events. Not while
     * waiting for a batch to be stored (until_ms): events wait in its queue. */
    if (!until_ms && gzp_chain_fd(ex->chain) >= 0) {
        fds[nfds].fd = gzp_chain_fd(ex->chain);
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        nfds++;
    }
    timeout = min_timeout(timeout, t);
    /* The local API server's descriptors and deadline (contract-v2.md 4; P5). */
    api_at = nfds;
    n_api = ex->api ? gzp_api_pollfds(ex->api, fds + api_at, cap - api_at, &t) : 0;
    if (n_api || t >= 0) timeout = min_timeout(timeout, t);
    nfds += n_api;
    if (ex->api) timeout = min_timeout(timeout, gzp_il_timeout(ex->api));
    if (ex->disc) timeout = min_timeout(timeout, gzp_disc_timeout(ex->disc));
    if (until_ms) {
        timeout = min_timeout(timeout, until_ms > now ? (int)(until_ms - now) : 0);
    } else {
        timeout = min_timeout(timeout, timer_timeout(ex, now));
#ifdef GZP_TEST_BUILD
        timeout = min_timeout(timeout, gzp_testping_timeout(ex->tp, now));
#endif
        timeout = min_timeout(timeout, gzp_chain_timeout(ex->chain, now));
    }
    if (gzpd_program_timed()) /* the time limit is checked at least every 60 s (3.1) */
        timeout = min_timeout(timeout, gzpd_program_timed_wait(now));
    if (poll(fds, (nfds_t)nfds, timeout) < 0 && errno != EINTR) {
        gzp_log("poll-failed errno=%d", errno);
        return GZP_RUN_RESTART;
    }
    if (fds[0].revents || *ex->stop) return GZP_RUN_STOP;
    now = gzp_mono_ms();
    gzp_net_dispatch(ex->net, fds + 2, n_net, now);
    if (ex->api) gzp_api_dispatch(ex->api, fds + api_at, n_api);
    if (ex->disc && !until_ms) {   /* discovery (disc.h): the tip, then its turn */
        if (ex->chain->active && ex->chain->have_tip) gzp_disc_tip(ex->disc, ex->chain->tip.height);
        gzp_disc_turn(ex->disc, ex->api ? &ex->api->view : NULL, gzp_disc_api_changed, ex->api);
    }
    /* A lock stops the node (unlock.h; local-api.md 4.7): this incarnation ends. */
    if (ex->api && gzp_api_lock_pending(ex->api)) return GZP_RUN_LOCKED;
    /* The idle lock (local-api.md 4.10): its check, in this turn, with no
     * event given to the node between the check and the stop (IL-5) */
    if (ex->api && !ex->fatal && !until_ms && gzp_il_turn(ex->api)) return GZP_RUN_LOCKED;
#ifdef GZP_TEST_BUILD
    if (((ex->opt->test_lock_after_drop && ex->net->test_drops > 0) ||
         (ex->opt->test_lock_after_command && test_ok_results >= (unsigned)ex->opt->test_lock_after_command)) &&
        !ex->test_locked_once) {
        ex->test_locked_once = 1;
        gzp_log("test-lock after-drop");
        return GZP_RUN_LOCKED;
    }
#endif
#ifdef GZP_TEST_BUILD
    if (fds[1].revents && !ex->fatal) read_commands(ex);
#endif
    if (until_ms) return ex->fatal ? GZP_RUN_RESTART : -1;
    /* Due timers, earliest first, each fired once. */
    for (;;) {
        int best = -1;
        gz_event_t ev;
        for (i = 0; i < GZP_MAX_TIMERS; i++)
            if (ex->timers[i].used && ex->timers[i].due_ms <= now &&
                (best < 0 || ex->timers[i].due_ms < ex->timers[best].due_ms))
                best = i;
        if (best < 0 || ex->fatal) break;
#ifdef GZP_TEST_BUILD
        if (GZP_IS_TEST_TIMER(ex->timers[best].id)) {
            /* The incarnation that set it is in its id: an old incarnation's
             * timer firing after a restart shows as such. */
            uint64_t id = ex->timers[best].id;
            ex->timers[best].used = 0;
            gzp_log("test-timer fired incarnation=%llu", (unsigned long long)(id & 0xffffu));
            timer_set(ex, id, (uint64_t)ex->opt->test_timer_ms);
            continue;
        }
#endif
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_TIMER_FIRED;
        ev.u.timer.timer_id = ex->timers[best].id;
        ex->timers[best].used = 0;
        {
            uint64_t now = gzp_mono_ms(), due = ex->timers[best].due_ms;
            gzpd_timer(&ex->dg, 2, ev.u.timer.timer_id, 0, due, now > due ? now - due : 0, 0); /* a root */
        }
        deliver(ex, &ev);
        drain(ex);
    }
#ifdef GZP_TEST_BUILD
    gzp_testping_tick(ex->tp, ex->net, now);
#endif
    /* Requests the worker answered BUSY: asked again, in order. */
    if (!ex->fatal) chain_answer(ex, gzp_chain_retry(ex->chain), "chain-request-refused");
    /* What the worker found, a bounded number per turn. */
    for (i = 0; i < 64 && !ex->fatal; i++) {
        gz_event_t ev;
        if (!gzp_chain_take(ex->chain, &ev)) break;
        if (ev.kind == GZ_EVENT_CHAIN) gzpc_report(&ev.u.chain); /* B17: a root, the step's cause */
        deliver(ex, &ev);
        drain(ex);
#ifdef GZP_TEST_BUILD
        if (!ex->fatal) gzp_fault_chain(ex->chain, ex->opt, &ev);   /* a new tip may send a held funding */
#endif
    }
    /* What the chain told the node may move a factory's confirmations: its event, when it changed (10.2) */
    if (i && !ex->fatal && ex->api) gzp_api_factories_tip(ex->api);
    return ex->fatal ? GZP_RUN_RESTART : -1;
}

#ifdef GZP_TEST_BUILD
/* Past the kill point (--test-kill-after-send): only the network is stepped,
 * so the closing connection's bytes are written; nothing is given to the
 * storage, no restart is made (it would write), and the process exits as
 * soon as the connection is closed or KILL_FLUSH_MS have passed. */
static int kill_flush_turn(gzp_exec_t *ex, struct pollfd *fds, size_t cap)
{
    uint64_t now = gzp_mono_ms();
    int t = -1;
    size_t n;
    (void)kill_after_send_turn(ex, now);
    fds[0].fd = ex->stop_fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    n = gzp_net_pollfds(ex->net, fds + 1, cap - 1, &t, now);
    if (poll(fds, (nfds_t)(1 + n), min_timeout(t, 20)) < 0 && errno != EINTR)
        (void)kill_after_send_turn(ex, now + KILL_FLUSH_MS);
    now = gzp_mono_ms();
    gzp_net_dispatch(ex->net, fds + 1, n, now);
    (void)kill_after_send_turn(ex, now);
    return -1;
}
#endif

/* One turn (turn_inner); in a test build past --test-kill-after-send's kill
 * point, the flush and the exit instead, whatever the turn asked for. */
static int turn(gzp_exec_t *ex, struct pollfd *fds, size_t cap, uint64_t until_ms)
{
#ifdef GZP_TEST_BUILD
    int rc;
    if (kas.halted) return kill_flush_turn(ex, fds, cap);
    rc = turn_inner(ex, fds, cap, until_ms);
    return kas.halted ? -1 : rc;
#else
    return turn_inner(ex, fds, cap, until_ms);
#endif
}

/* ---- one incarnation ---------------------------------------------------- */

static const char *counter_name(int s)
{
    return s == GZP_COUNTER_FOUND             ? "found"
         : s == GZP_COUNTER_CREATED           ? "created"
         : s == GZP_COUNTER_SETUP_INTERRUPTED ? "setup_interrupted"
                                              : "missing";
}

/* After the start: what the options ask of the node. A member's --connect
 * is the test engine's "connect" command, given after each start (the
 * same target again changes nothing); the test engine saves the target
 * with a key index pair and issues CONNECT again at every start (contract-v2.md section 3). Then the
 * test commands waiting on standard input. */
static void after_start(gzp_exec_t *ex)
{
#ifdef GZP_TEST_BUILD
    uint8_t args[200];
    char addr[80];
    size_t at = 0;
    int a;
    if (ex->opt->have_connect && ex->opt->test_engines > 0) {
        snprintf(addr, sizeof addr, "%s:%u", ex->opt->connect_host, (unsigned)ex->opt->connect_port);
        if (gz_rec_put(args, sizeof args, &at, 12, ex->opt->connect_key, 33) == GZ_OK &&
            gz_rec_put(args, sizeof args, &at, 14, (const uint8_t *)addr, strlen(addr)) == GZ_OK)
            deliver_command(ex, GZ_TE_CMD_CONNECT, args, at, NULL);
    }
    for (a = 0; ex->opt->test_big_reply && a < ex->opt->test_engines && !ex->fatal; a++) {
        uint8_t ar[2], v[4];
        at = 0;
        gz_put_u16(ar, (uint16_t)(GZ_AREA_TEST + (unsigned)a));
        gz_put_u32(v, (uint32_t)ex->opt->test_big_reply);
        if (gz_rec_put(args, sizeof args, &at, 10, ar, 2) == GZ_OK && gz_rec_put(args, sizeof args, &at, 12, v, 4) == GZ_OK)
            deliver_command(ex, GZ_TE_CMD_BIG_REPLY, args, at, NULL);
    }
    if (ex->opt->test_commands && !ex->fatal) read_commands(ex);
#else
    if (ex->number == 1 && ex->opt->have_connect)
        gzp_log("connect: no engine in this build makes the connection yet (the lobby, P4.2)");
#endif
}

int gzp_exec_wait_unlocked(gzp_exec_t *ex)
{
    size_t cap = 1 + 2 + (ex->api ? gzp_api_max_fds(ex->api) : 0), n;
    struct pollfd *fds = calloc(cap, sizeof *fds);
    int t, rc = GZP_RUN_STOP;
    if (!fds) abort();
    if (ex->api) gzp_api_node_starting(ex->api);   /* no node: held calls answered, the view emptied */
    gzp_log("node-stopped-locked incarnation=%llu", (unsigned long long)ex->incarnation);
    /* The locked watcher (SL2-D1): from the penalty file alone. The node's
     * watches go with its incarnation; the watcher sets its own. */
    if (ex->lw) {
        gzp_chain_restart(ex->chain);
        (void)gzp_lwatch_start(ex->lw, ex->pf, ex->chain, ex->opt->test_commands);
        if (ex->api) {
            ex->api->lw_runs = ex->lw->status_runs;
            ex->api->lw_reason = ex->lw->status_reason;
            ex->api->lw_watching = ex->lw->n_ch > 0;
            ex->api->lw_take_out = ex->lw->status_take_out;
            ex->api->lw_unlock_by = ex->lw->unlock_by;
            ex->api->lw_payment_secret = ex->lw->n_payment_deadlines > 0;
        }
    }
    for (;;) {
        size_t m = 0;
        if (*ex->stop) break;
        if (!ex->api || gzp_api_unlocked(ex->api)) { rc = ex->api ? GZP_RUN_RESTART : GZP_RUN_STOP; break; }
        fds[0].fd = ex->stop_fd;
        fds[0].events = POLLIN;
        fds[0].revents = 0;
        n = gzp_api_pollfds(ex->api, fds + 1, cap - 1 - 2, &t);
        if (ex->lw) m = gzp_lwatch_pollfds(ex->lw, fds + 1 + n, 2, &t);
        if (poll(fds, (nfds_t)(1 + n + m), t) < 0 && errno != EINTR) {
            gzp_log("poll-failed errno=%d", errno);
            break;
        }
        if (fds[0].revents) break;
        gzp_api_dispatch(ex->api, fds + 1, n);
        if (ex->lw) gzp_lwatch_dispatch(ex->lw, fds + 1 + n, m);
    }
    if (ex->lw) {
        gzp_lwatch_stop(ex->lw);
        if (ex->api) ex->api->lw_runs = 0, ex->api->lw_reason = NULL, ex->api->lw_watching = 0, ex->api->lw_take_out = 0,
                       ex->api->lw_unlock_by = 0, ex->api->lw_payment_secret = 0;
    }
    free(fds);
    if (rc == GZP_RUN_RESTART) gzp_log("node-starting-unlocked");
    return rc;
}

int gzp_exec_wait_version(gzp_exec_t *ex)
{
    size_t cap = 1 + 2 + (ex->api ? gzp_api_max_fds(ex->api) : 0), n = 0;
    struct pollfd *fds = calloc(cap, sizeof *fds);
    int t;
    if (!fds) abort();
    if (ex->api) gzp_api_node_stopped(ex->api, "version_mismatch");
    gzp_log("node-stopped-version incarnation=%llu", (unsigned long long)ex->incarnation);
    /* The locked watcher (SL2-D1), as at a lock: from the penalty file and the watch bundle alone, which no
     * snapshot layout touches. It sends penalties and the bundle's exits, nothing to a peer (reviews A and B
     * of #315, M3; D-jstep1-11). With no penalty file (no key store: every release build), from the journal's
     * penalties version_penalties read before the keys dropped: penalties only (lwatch.h). */
    if (ex->lw) {
        gzp_chain_restart(ex->chain);
        (void)gzp_lwatch_start_journal(ex->lw, ex->pf, ex->chain, ex->opt->test_commands);
        if (ex->api) {
            ex->api->lw_runs = ex->lw->status_runs;
            ex->api->lw_reason = ex->lw->status_reason;
            ex->api->lw_watching = ex->lw->n_ch > 0;
            ex->api->lw_take_out = ex->lw->status_take_out;
            ex->api->lw_unlock_by = ex->lw->unlock_by;
            ex->api->lw_payment_secret = ex->lw->n_payment_deadlines > 0;
        }
    }
    for (;;) {
        size_t m = 0;
        /* something to watch: a channel's penalties, or the bundle's exits or deadlines (review A of #315, L8;
         * review B, L-R1) */
        int serve = ex->api && ex->api->srv,
            watch = ex->lw && ex->lw->running && (ex->lw->n_ch > 0 || ex->lw->n_exits > 0 || ex->lw->n_deadlines > 0);
        if (*ex->stop) break;
        if (!serve && !watch) break;   /* nothing to answer and nothing to watch: the exit says why */
        /* no unlock is taken in this state (api.c pp_op); a wallet unlocked anyway is locked again */
        if (ex->api && gzp_api_unlocked(ex->api)) {
            ex->api->unlock.lock(ex->api->unlock.ctx);
            gzp_log("version-mismatch relocked");
        }
        fds[0].fd = ex->stop_fd;
        fds[0].events = POLLIN;
        fds[0].revents = 0;
        n = serve ? gzp_api_pollfds(ex->api, fds + 1, cap - 1 - 2, &t) : 0;
        if (!serve) t = -1;
        if (ex->lw) m = gzp_lwatch_pollfds(ex->lw, fds + 1 + n, 2, &t);
        if (poll(fds, (nfds_t)(1 + n + m), t) < 0 && errno != EINTR) {
            gzp_log("poll-failed errno=%d", errno);
            break;
        }
        if (fds[0].revents) break;
        if (serve) gzp_api_dispatch(ex->api, fds + 1, n);
        if (ex->lw) gzp_lwatch_dispatch(ex->lw, fds + 1 + n, m);
    }
    if (ex->lw) gzp_lwatch_stop(ex->lw);
    free(fds);
    return GZP_RUN_STOP;
}

int gzp_exec_test_memory_zero(const gzp_exec_t *ex, int *node_zero, int *sign_zero)
{
#ifdef GZP_TEST_BUILD
    (void)test_ok_results;
#endif
    const unsigned char *p;
    unsigned char acc = 0;
    size_t i;
    *node_zero = *sign_zero = 1;
    if (ex->node) {
        p = (const unsigned char *)ex->node;
        for (i = 0, acc = 0; i < gz_node_size(); i++) acc |= p[i];
        *node_zero = acc == 0;
    }
    if (ex->sign_mem) {
        p = (const unsigned char *)ex->sign_mem;
        for (i = 0, acc = 0; i < gz_node_sign_size(); i++) acc |= p[i];
        *sign_zero = acc == 0;
    }
    return 0;
}

/* The engines' blocks (signing, exit, close), each made once per process and kept for its whole run: zeroed
 * pages that take memory only where the node writes them (Linux maps them on first write). Zeroing a block
 * in full at the first start made every page resident whether used or not: 20 MB of exit table in every
 * process of a factory, its own exits or none (program_big_factory's per-process bound, rev306a L3). A later
 * start zeroes a block it is given again, as before; the wipe at each incarnation's end is unchanged. */
static void *zero_block(size_t n)
{
#if defined(MAP_ANONYMOUS)
    void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) abort();
#elif defined(__linux__)
#error "zero_block needs MAP_ANONYMOUS on Linux"
#else
    void *p = calloc(1, n);
    if (!p) abort();
#endif
    return p;
}

void gzp_exec_close_storage(gzp_exec_t *ex)
{
#ifdef GZP_TEST_BUILD
    /* DG-T6a (compiled out against the mode off) and DG-T6b (off against on)
     * read these: the steps with their hooks, the journal appends with their
     * syncs and hooks, and the journal's syncs alone. */
    uint64_t syncs, sync_us;
    gzp_store_test_sync_time(&syncs, &sync_us);
    gzp_log("diag-overhead steps=%llu step_us=%llu saves=%llu save_us=%llu syncs=%llu sync_us=%llu entries=%llu",
            (unsigned long long)ex->ov_steps, (unsigned long long)(ex->ov_step_ns / 1000),
            (unsigned long long)ex->ov_saves, (unsigned long long)(ex->ov_save_ns / 1000), (unsigned long long)syncs,
            (unsigned long long)sync_us, (unsigned long long)gzd_test_made());
    /* DG-T6a: per-process quantiles (ns) of each duration, robust to the
     * scheduler's preemptions, and the deterministic guard's counts: hook
     * scopes entered, and the work counted inside them with the mode off. */
    {
        /* The steps' total cost a rare expensive step cannot hide from: the
         * mean of every step under 40 times the median (a step preempted for
         * a scheduler slice, milliseconds, is left out; a step a hook made
         * twenty times dearer counts in full), and the process's CPU time
         * (user and system, every thread) from its first step. */
        uint64_t q50 = gzp_test_dur_quantile(GZP_TD_STEP, 0.5), over = 0;
        uint64_t cm = gzp_test_dur_mean_below(GZP_TD_STEP, 40 * q50, &over);
        gzp_log("diag-quantiles step_n=%llu step_q50=%llu step_cm40=%llu step_over40=%llu cpu_us=%llu save_n=%llu "
                "save_q50=%llu sync_n=%llu sync_q50=%llu",
                (unsigned long long)gzp_test_dur_count(GZP_TD_STEP), (unsigned long long)q50, (unsigned long long)cm,
                (unsigned long long)over, (unsigned long long)(gzp_test_cpu_ns() / 1000),
                (unsigned long long)gzp_test_dur_count(GZP_TD_SAVE),
                (unsigned long long)gzp_test_dur_quantile(GZP_TD_SAVE, 0.5),
                (unsigned long long)gzp_test_dur_count(GZP_TD_SYNC),
                (unsigned long long)gzp_test_dur_quantile(GZP_TD_SYNC, 0.5));
        /* DG-T6a times nothing under a sanitizer or valgrind: the build says
         * which it is (compile-time macros, and valgrind's client request). */
        gzp_log("diag-build checker=%s", gzp_test_checker());
        /* DG-T6a's code placements: where the code both builds share sits
         * in its page (the node's entry point; the load address is page
         * aligned), so the test can check that the offset between the two
         * builds' shared code moves from placement to placement. */
        gzp_log("diag-layout node=%llu", (unsigned long long)((uintptr_t)&gz_node_handle % 4096u));
    }
    gzp_log("diag-off-work scopes=%llu log=%llu hash=%llu alloc=%llu syscall=%llu both_log=%llu both_hash=%llu "
            "both_alloc=%llu both_syscall=%llu first=%s first_both=%s",
            (unsigned long long)gzp_test_scopes(), (unsigned long long)gzp_test_off_work(GZP_TW_LOG),
            (unsigned long long)gzp_test_off_work(GZP_TW_HASH), (unsigned long long)gzp_test_off_work(GZP_TW_ALLOC),
            (unsigned long long)gzp_test_off_work(GZP_TW_SYSCALL), (unsigned long long)gzp_test_both_work(GZP_TW_LOG),
            (unsigned long long)gzp_test_both_work(GZP_TW_HASH), (unsigned long long)gzp_test_both_work(GZP_TW_ALLOC),
            (unsigned long long)gzp_test_both_work(GZP_TW_SYSCALL), gzp_test_off_first(), gzp_test_both_first());
#endif
    if (ex->store_open) ex->store.ops->close(ex->store.ctx);
    ex->store_open = 0;
}


int gzp_exec_incarnation(gzp_exec_t *ex, int number)
{
    char err[200] = "";
    gz_ports_t ports;
    gz_node_config_t cfg;
    gzp_net_events_t nev;
    struct pollfd *fds;
    size_t cap;
    uint64_t counter = 0;
    int rc = -1, cstate, restored, begun;

    ex->number = number;
    ex->incarnation = 0;
    ex->fatal = 0;
    ex->fatal_stop = 0;
    ex->version_stop = 0;
    ex->fatal_why = NULL;
    ex->storage_broken = 0;
    ex->starting = 0;
    ex->resent = 0;
    memset(ex->timers, 0, sizeof ex->timers); /* the old incarnation's timers never fire */
    gzp_chain_restart(ex->chain);             /* the start sets watches again */
#ifdef GZP_TEST_BUILD
    memset(seen, 0, sizeof seen); /* the new node has seen no connection */
#endif

    nev.connected = on_connected;
    nev.disconnected = on_disconnected;
    nev.message = on_message;
    nev.ctx = ex;
    ex->net->ev = nev;
    gzp_net_queue_begin(ex->net); /* nothing reaches a starting node */

    /* Storage (program.md 2, steps 2 and 3): the store the unlock opened
     * for this incarnation, or a new one over the unlocked wallet. The
     * stand-in only for the tests that read its files. */
#ifdef GZP_TEST_BUILD
    if (ex->opt->test_standin_store) {
        if (number == 1 && ex->opt->test_restore_from &&
            gzp_standin_put_restore(ex->dir->dir, ex->opt->test_restore_from, err, sizeof err) != 0) {
            fprintf(stderr, "gazpacho: %s\n", err);
            return GZP_RUN_FAILED;
        }
        if (gzp_standin_open(&ex->store, ex->dir->dir, err, sizeof err) != 0) {
            fprintf(stderr, "gazpacho: cannot open storage: %s\n", err);
            return GZP_RUN_FAILED;
        }
        begun = 0;
    } else
#endif
    if (gzp_wallet_take_store(ex->wallet, &ex->store) == 0) {
        begun = 1; /* the unlock opened it: fence, start rule, incarnation */
    } else if (gzp_wallet_open_store(ex->wallet, &ex->store, err, sizeof err) != 0) {
        fprintf(stderr, "gazpacho: cannot open storage: %s\n", err);
        return GZP_RUN_FAILED;
    } else {
        begun = 0;
    }
    ex->store_open = 1;
#ifdef GZP_TEST_BUILD
    if (number == 1 && ex->opt->test_storage_fail_at && ex->store.ops->test_fail_at)
        ex->store.ops->test_fail_at(ex->store.ctx, (unsigned)ex->opt->test_storage_fail_at);
    if (ex->store.ops->test_hooks)
        ex->store.ops->test_hooks(ex->store.ctx, number == 1 ? (unsigned)ex->opt->test_sync_fail_at : 0u,
                                  ex->opt->test_cut_fail, number == 1 && ex->opt->test_crash_after_counter,
                                  ex->opt->name);
#endif
    /* The incarnation is durable before the runner exists (runner.h), and
     * above every number this folder has used (the start counter). */
    if (!begun) {
        int br = ex->store.ops->begin(ex->store.ctx, &ex->incarnation, err, sizeof err);
        if (br == GZP_STORE_BEHIND) {
            /* Files behind (storage 6.3) found at a restart from storage: the
             * keys stay, the node does not start; a person decides. */
            gzp_log("start-refused why=files-behind");
            gzp_exec_close_storage(ex);
            return GZP_RUN_FAILED;
        }
        if (br != 0) {
            fprintf(stderr, "gazpacho: cannot start storage: %s\n", err);
            gzp_log("start-refused why=storage");
            gzp_exec_close_storage(ex);
            return GZP_RUN_FAILED;
        }
    } else {
        ex->incarnation = gzp_journal_store_incarnation(&ex->store); /* the unlock's open wrote it */
    }
    if (gzp_datadir_sync(ex->dir) != 0) {
        fprintf(stderr, "gazpacho: cannot sync the data folder\n");
        gzp_log("start-refused why=storage");
        gzp_exec_close_storage(ex);
        return GZP_RUN_FAILED;
    }
    if (gzp_store_cut_bytes(&ex->store))
        gzp_log("journal-cut torn_bytes=%llu", (unsigned long long)gzp_store_cut_bytes(&ex->store));
    restored = ex->store.ops->restored(ex->store.ctx);
    cstate = gzp_store_counter_state(&ex->store, &counter);
    gzp_log("start-counter state=%s incarnation=%llu restored=%d", counter_name(cstate),
            (unsigned long long)ex->incarnation, restored);
    gzpd_journal_start(&ex->dg, ex->incarnation, gzp_store_cut_bytes(&ex->store), restored,
                       cstate == GZP_COUNTER_FOUND             ? 0
                       : cstate == GZP_COUNTER_CREATED         ? 1
                       : cstate == GZP_COUNTER_SETUP_INTERRUPTED ? 2
                                                               : 3); /* B14 */
    /* Beside the set-up marker the words are softer, but the person is still
     * told: the marker is not authenticated, so a planted one could hide a
     * real removal of a used wallet's records. */
    if (cstate == GZP_COUNTER_SETUP_INTERRUPTED)
        gzp_log("start-counter was not found; set-up may have been interrupted: a restore with a new epoch; "
                "the person is told");
    if (cstate == GZP_COUNTER_MISSING) {
        if (restored)
            gzp_log("restore counter_found=0: the person is told (the restore rests on the epoch's random draw)");
        else
            gzp_log("start-counter was missing: rewritten from the journal; the person is told once");
    }

    memset(&ports, 0, sizeof ports);
    ports.random.fill = port_random;
    ports.clock.now_ms = port_clock;
    ports.clock.mono_ms = port_mono;
    memset(&cfg, 0, sizeof cfg);
    cfg.host = ex->opt->role == GZP_ROLE_HOST;
    if (ex->chain_hash) memcpy(cfg.chain, ex->chain_hash, 32);
    cfg.keys.pub = port_pub;
    cfg.keys.epoch_ok = NULL; /* every epoch of the stand-in key file is (P8 sets it) */
    cfg.keys.secret = port_secret;
    cfg.keys.host_pub = port_host_pub;
    cfg.keys.host_secret = port_host_secret;
    cfg.keys.ctx = ex;
    /* The signing engine: the transport's secp256k1 context (its illegal-argument callback reports, never
     * aborts: main.c), the tree library's crypto provider over it, and the imported builder. */
    {
        gz_tree_crypto_t inner;
        gz_tree_secp_crypto((secp256k1_context *)ex->net->secp, &inner);
        gzpd_tree_wrap(&ex->dg, &inner, &ex->tree_crypto); /* B9 */
    }
    cfg.secp = ex->net->secp;
    cfg.tree_crypto = &ex->tree_crypto;
    cfg.tree_import = port_tree_import;
    cfg.tree_import_dist = port_tree_import_dist;   /* B9-2: a member's design-2 check */
    cfg.tree_import_ctx = (void *)ex->net->secp;
    /* The engine's memory, the program's for its whole run (node.h): one block, kept across in-process
     * restarts like the node itself. */
    if (!ex->sign_mem) ex->sign_mem = zero_block(gz_node_sign_size());
    cfg.sign_mem = ex->sign_mem;
    cfg.sign_mem_size = gz_node_sign_size();
    /* The exit engines' memory (P4: leaving alone; P5: the host's recovery), the same way; zeroed at each
     * start, which rebuilds every exit from the journal. */
    if (!ex->exit_mem) ex->exit_mem = zero_block(gz_node_exit_size());
    else memset(ex->exit_mem, 0, gz_node_exit_size());
    cfg.exit_mem = ex->exit_mem;
    cfg.exit_mem_size = gz_node_exit_size();
    /* The cooperative close's memory (closeslot.c), the same way. */
    if (!ex->close_mem) ex->close_mem = zero_block(gz_node_close_size());
    else memset(ex->close_mem, 0, gz_node_close_size());
    cfg.close_mem = ex->close_mem;
    cfg.close_mem_size = gz_node_close_size();
    cfg.tip = (uint32_t)ex->opt->tip;
    cfg.host_funding = GZ_HOST_FUNDING_AUTO;
    cfg.wallet = ex->wallet_port; /* the host's coins (wport.h; P4.6) */
    /* A member's payout indexes (B9-1; exit.md 3.4): from the wallet's one receive allocator. */
    if (!cfg.host && ex->payout_wport_get) {
        cfg.payout_take = port_payout_take;
        cfg.payout_key = port_payout_key;
        cfg.payout_ctx = ex;
    }
    /* The payout floor at every start (rev286a M-1): the host's receive allocator waits for it. */
    cfg.payout_floor = port_payout_floor;
    cfg.payout_floor_ctx = ex;
    /* The host's role of the same exit table (spec/exit.md 6.8; P5 step 4): a host that funds plans each
     * factory's recovery before it signs the funding (D33), so every funding host has it. */
    if (cfg.host && ex->wallet_port) {
        cfg.exit_slots = GZ_NODE_EXIT_SLOTS;
        /* The exit port (P5 step 5): the signer holds each live factory's tree again at every start, from the
         * journal's exit_hold, and signs the sweeps; the wallet gives the destination (exitport.h). */
        gzp_exitport_start(&ex->exitport, ex->net->secp, ex->keys, ex->wport);
        cfg.exit_port = &ex->exitport.port;
    }
    {
        /* The channel part's signer, the production port (SL2-E1a; SL2-B9 B9-4): no channel opens in a release
         * program until the opening runs inside the creation round (B9-5); the test builds open stand-in
         * channels through their command, over the stand-ins installed here. */
        gzp_chan_cfg_t cc;
        memset(&cc, 0, sizeof cc);
        cc.secp = ex->net->secp;
        cc.host = ex->opt->role == GZP_ROLE_HOST;
        cc.keys = ex->keys;
        cc.random.fill = port_random;
        cc.incarnation = ex->incarnation;
        if (!ex->chan && !(ex->chan = gzp_chan_new())) abort();
        cfg.chan = gzp_chan_start((gzp_chan_t *)ex->chan, &cc);
#ifdef GZP_TEST_BUILD
        gzp_chan_set_standin((gzp_chan_t *)ex->chan, gzp_chan_standins());
#endif
    }
    cfg.funding_burial = ex->funding_burial; /* the wallet port was opened with the same B */
    cfg.member_signing = (gz_member_signing_t)ex->opt->member_signing; /* until the load: gz_node_member_signing */
    cfg.auto_fee_cap_sat = ex->opt->auto_fee_cap_sat;                  /* B0-10, row 239: 0 the default */
    ex->member_signing = -1;
    cfg.crypto.verify = port_verify;
    cfg.crypto.point_ok = port_point_ok;
    cfg.crypto.sign = port_sign;
    cfg.crypto.sign_env = port_sign_env;   /* a member's ready: the round signer's (S1-A A1a part 2, piece 3) */
    cfg.crypto.forget = port_forget;
    gzp_rsigner_start(&ex->rsigner, ex->net->secp, ex->keys, cfg.host, &ports.clock);
    cfg.crypto.ctx = ex;
    /* Creation rounds sign through the round signer (node.h; S1-A A1a part 2, step 2); the cooperative close
     * stays on the key hook (cfg.keys) until A1b: INTERIM (D-s1a1b-13). */
    gzp_rsigner_port(&ex->rsigner, &cfg.round_signer);
#ifdef GZP_TEST_BUILD
    cfg.test_sign_outcome = (uint32_t)ex->opt->test_sign_outcome;
    cfg.test_sign_delay_ms = (uint32_t)ex->opt->test_sign_delay_ms;
    cfg.test_ready_cap = (uint32_t)ex->opt->test_ready_cap;
    cfg.test_abort_after_partials = (uint32_t)ex->opt->test_abort_after_partials;   /* P6e */
    cfg.test_unfinished_ms = (uint32_t)ex->opt->test_unfinished_ms;
    cfg.test_pay_live = (uint32_t)ex->opt->test_pay_live;   /* rev206b M-2 */
    cfg.test_watch_hand = (uint32_t)ex->opt->test_watch_hand;   /* S3-4, fix round 1 */
    cfg.test_secret = port_secret_note;                      /* the secret scan (8.3) */
    cfg.test_whole_snapshots = (uint32_t)ex->opt->test_whole_snapshots;   /* journal step 1, T1.2 and T1.4 */
    cfg.test_layout_skew = (uint32_t)ex->opt->test_layout_skew;           /* journal step 1, T1.6 */
    cfg.test_gate_failed = (uint32_t)ex->opt->test_gate_failed;   /* CN-18 */

    cfg.test_pay_refuse = (uint32_t)ex->opt->test_pay_refuse;   /* revlbb N1 */
    cfg.test_final_cltv_short = (uint32_t)ex->opt->test_final_cltv_short;   /* SL2-E4 */
    cfg.sign_tick_ms = (uint32_t)ex->opt->test_sign_tick_ms;
    cfg.test_engines = (uint32_t)ex->opt->test_engines;
    cfg.test_close_member = (uint32_t)ex->opt->test_close_member;   /* S14e (close.md 12.2) */
    cfg.test_close_amount = (uint64_t)ex->opt->test_close_amount;
    cfg.test_close_force = (uint32_t)ex->opt->test_close_force;     /* S14f(1) */
    cfg.test_close_refuse = (uint32_t)ex->opt->test_close_refuse;   /* S14b(2) */
    cfg.test_close_answers = (uint32_t)ex->opt->test_close_answers;   /* S14e(2) */
    cfg.test_close_answer_member = (uint32_t)ex->opt->test_close_answer_member;
    cfg.test_close_answer_balance = (uint64_t)ex->opt->test_close_answer_balance;
    if (ex->opt->test_owed && cfg.exit_mem) {   /* --test-owed N: member N owed (S4's H15 run) */
        TEST_OWED = ex->opt->test_owed;
        cfg.exit_owed = port_test_owed;
    }
    /* The fault switches that must know the fundings (faults.h) see what sign_plan returns. */
    if (ex->wallet_port) cfg.wallet = gzp_fault_port(ex->opt, (const gz_wallet_port_t *)ex->wallet_port);
    if (ex->opt->test_funds && ex->wallet_port) {   /* --test-funds short|unknown */
        TEST_WALLET = *(const gz_wallet_port_t *)cfg.wallet;
        TEST_WALLET.can_plan = port_can_plan;
        TEST_WALLET_EX = ex;
        cfg.wallet = &TEST_WALLET;
    }
#endif
    cfg.wallet = gzpd_wallet_wrap(cfg.wallet); /* B11: the outermost port, every build */
    if (!ex->node && !(ex->node = malloc(gz_node_size()))) abort();
    if (gz_node_init(ex->node, &ports, &cfg, ex->incarnation) != GZ_OK ||
        gz_runner_init(&ex->runner, ex->rslots, GZP_RUNNER_SLOTS, ex->rbytes, GZP_RUNNER_BYTES,
                       ex->incarnation, execute, ex) != GZ_OK) {
        gzp_exec_close_storage(ex);
        rc = GZP_RUN_FAILED;
        goto wipe;
    }
    gz_action_list_init(&ex->list, ex->lslots, GZP_LIST_SLOTS, ex->lbytes, GZP_LIST_BYTES);
    gzpd_reset(&ex->dg);

    /* the stop pipe, standard input, the chain worker's wake fd, the network, the API server */
    cap = 3 + gzp_net_max_fds(ex->net) + (ex->api ? gzp_api_max_fds(ex->api) : 0);
    fds = calloc(cap, sizeof *fds);
    if (!fds) abort();
    gzp_log("poll-set cap=%zu net=%zu api=%zu", cap, gzp_net_max_fds(ex->net), ex->api ? gzp_api_max_fds(ex->api) : 0);

    ex->starting = 1;
    ex->delivered = 0;
    if (ex->api) {
        /* The view is rebuilt by this start's notices (node rule 7); held calls are answered 503 rebuilding. */
        gzp_api_node_starting(ex->api);
        ex->api->command = api_command;
        ex->api->command_ctx = ex;
    }
#ifdef GZP_TEST_BUILD
    /* Set before the start, so that with a held start it comes due during it. */
    if (ex->opt->test_timer_ms)
        timer_set(ex, GZP_TEST_TIMER_BASE | (ex->incarnation & 0xffffu), (uint64_t)ex->opt->test_timer_ms);
    if (ex->opt->test_listen_during_start && gzp_net_open(ex->net) != 0) fail(ex, "listen");
#endif
#ifdef GZP_TEST_BUILD
    /* Tests: hold the start open with the loop running, before the node's
     * start calls, so that what connects meanwhile waits in the queue while
     * the start resends (and those resends must still be dropped). */
    if (!ex->fatal && ex->opt->test_start_delay_ms) {
        uint64_t until = gzp_mono_ms() + (uint64_t)ex->opt->test_start_delay_ms;
        gzp_log("start-delay ms=%d", ex->opt->test_start_delay_ms);
        while (rc < 0 && gzp_mono_ms() < until) rc = turn(ex, fds, cap, until);
    }
    /* ... or until the test lets it end (the file it names exists): what the test needs
     * to happen during the start does, however slow the machine. */
    if (!ex->fatal && ex->opt->test_start_hold_file) {
        gzp_log("start-delay hold-file");
        while (rc < 0 && access(ex->opt->test_start_hold_file, F_OK) != 0) rc = turn(ex, fds, cap, gzp_mono_ms() + 50);
    }
#endif
    if (rc < 0) start_node(ex);
    ex->starting = 0;
    if (ex->api) gzp_api_node_started(ex->api);
    if (ex->fatal && gzp_store_poisoned(&ex->store)) rc = GZP_RUN_RESTART; /* turned into POISONED below */
    if (rc < 0 && !ex->fatal) {
        gzp_log("ready incarnation=%llu resent=%u", (unsigned long long)ex->incarnation, ex->resent);
        /* storage 8.7.4 rule 6 (rev2nd203 M-6): the locked watcher's claims go
         * to the node, which records them in the journal, before any peer is
         * contacted; once that batch is durable the log starts again. */
        lwatch_claims_give(ex);
        /* Only now does the host listen and the member connect. */
        if (gzp_net_open(ex->net) != 0) {
            free(fds);
            gzp_exec_close_storage(ex);
            rc = GZP_RUN_FAILED;
            goto wipe; /* the node ran: its memory is wiped as at every end */
        }
        if (ex->net->listening) gzp_log("listening address=%s:%u", ex->net->listen_host, (unsigned)ex->net->bound_port);
        /* The node learns the tip at every start (review of PR 27, L4). */
        if (ex->chain->active && ex->chain->have_tip) {
            gz_event_t ev;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_CHAIN;
            ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
            ev.u.chain.height = ex->chain->tip.height;
            /* with its hash: the tip-synced that follows names it, and an engine that compares the two (the
             * exit engine) would drop the sync and wait for the next block (P5 step 6) */
            memcpy(ev.u.chain.block_hash, ex->chain->tip.hash, 32);
            gzp_log("chain-tip told height=%u", ex->chain->tip.height);
            gzpc_report(&ev.u.chain); /* B17: a root, the step's cause, as every chain result */
            deliver(ex, &ev);
            drain(ex);
        }
        gzp_net_queue_end(ex->net);
        after_start(ex);
    }
    while (rc < 0) rc = turn(ex, fds, cap, 0);
    free(fds);
    /* a stop asked for while the incarnation ends on a mismatch is still that outcome: the keys drop, and the
     * program exits with its own code, never 0 (journal.md 5 step 7) */
    if ((rc == GZP_RUN_RESTART || rc == GZP_RUN_STOP) && ex->version_stop && !gzp_store_poisoned(&ex->store)) {
        gzp_log("stopping why=%s: the version that wrote this journal opens it; this one changed nothing in it",
                ex->fatal_why);
        rc = GZP_RUN_VERSION;
    }
    if (rc == GZP_RUN_RESTART && ex->fatal_stop && !gzp_store_poisoned(&ex->store)) {
        gzp_log("stopping why=%s: a restart from storage cannot fix it", ex->fatal_why);
        rc = GZP_RUN_LIMIT;
    }
    if (rc != GZP_RUN_STOP && gzp_store_poisoned(&ex->store)) {
        gzp_log("storage poisoned: a failed write could not be undone; not restarting (storage.failed)");
        rc = GZP_RUN_POISONED;
    }
    if (rc != GZP_RUN_STOP) gzp_exec_close_storage(ex);
    /* The node's memory holds AT_JOIN gate secrets (from the seed) and the
     * signing engine's any round's secret nonces and keypairs: wiped when the
     * incarnation ends, on a lock, a restart or a stop (review A of PR 54,
     * M-2). The next start rebuilds both from the journal. */
wipe:
    if (ex->node) OPENSSL_cleanse(ex->node, gz_node_size());
    if (ex->sign_mem) OPENSSL_cleanse(ex->sign_mem, gz_node_sign_size());
    gzp_chan_wipe((gzp_chan_t *)ex->chan);
    if (ex->exit_mem) OPENSSL_cleanse(ex->exit_mem, gz_node_exit_size());
    if (ex->close_mem) OPENSSL_cleanse(ex->close_mem, gz_node_close_size());
    gzp_exitport_end(&ex->exitport);
    gzp_rsigner_end(&ex->rsigner);
    return rc;
}

/* SPDX-License-Identifier: MIT */
/* DG-T6a's deterministic guard (program/test_work.h), its negative test
 * (ENGINEERING-CHECKLIST 6): wrong hooks that live here, each doing one kind
 * of counted work with the mode off (a log line, a hash, an allocation, a
 * system call, as PR 208's frame log did all of), must each be counted, in
 * its own kind; a hook that only checks the mode, work outside any hook, and
 * work with the mode on must not be. Built twice: against the test build
 * (program_off_work) and against the compiled-out build
 * (program_off_work_diagout), where every hook returns at its first
 * statement and nothing is counted whatever the hook's body. Linked with the
 * counting wrappers (tests/program/test_wrap.c), as the two executables
 * DG-T6a runs are. */
#include "diag.h"
#include "gzp.h"
#include "test_work.h"

#include "../check.h"

#include <openssl/sha.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void hook_clean(void)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_DIAG_MODE, (gzd_ref_t){0, 0}))
        return;
    gzd_end(&e); /* not reached in this test: the trace is never started */
}

static void hook_logs(void)
{
    GZD_HOOK_OUT();
    gzp_log("frame dir=in peer=%016llx", 0x1122334455667788ULL);
}

static unsigned char sink[32];
static void hook_hashes(void)
{
    GZD_HOOK_OUT();
    static const unsigned char key[33] = {2};
    SHA256(key, sizeof key, sink);
}

static void *volatile kept;
static void hook_allocates(void)
{
    GZD_HOOK_OUT();
    kept = malloc(64);
    free(kept);
}

static void hook_syscalls(void)
{
    GZD_HOOK_OUT();
    (void)close(-1); /* fails (EBADF), but it is a system call made */
}

static void hook_nested(void)
{
    GZD_HOOK_OUT();
    hook_clean();
    hook_clean();
}

static gzd_ref_t hook_valued(void)
{
    GZD_HOOK_OUT((gzd_ref_t){0, 0});
    gzp_log("valued hook");
    return (gzd_ref_t){1, 1};
}

/* A hook the compiled-out build runs too (GZD_HOOK_SCOPE): its work is
 * counted apart, in both builds alike. */
static void hook_both(void)
{
    GZD_HOOK_SCOPE();
    kept = malloc(16);
    free(kept);
}

/* A forwarder: the port it wraps does its own work (GZD_INNER), not counted;
 * what the forwarder itself does is. */
static void port_call(void)
{
    kept = malloc(32);
    free(kept);
    (void)close(-1);
}
static void forwarder_clean(void)
{
    GZD_HOOK_SCOPE();
    GZD_INNER(port_call());
}
static void forwarder_logs(void)
{
    GZD_HOOK_SCOPE();
    GZD_INNER(port_call());
    gzp_log("forwarder work");
}

static uint64_t work(int kind) { return gzp_test_off_work(kind); }

static void test_both(void)
{
    uint64_t off[GZP_TW__N], both[GZP_TW__N];
    int k;
    for (k = 0; k < GZP_TW__N; k++) {
        off[k] = work(k);
        both[k] = gzp_test_both_work(k);
    }
    hook_both(); /* both builds: one allocation, counted apart */
    CHECK(gzp_test_both_work(GZP_TW_ALLOC) == both[GZP_TW_ALLOC] + 1);
    CHECK(strncmp(gzp_test_both_first(), "hook_both:", 10) == 0);
    forwarder_clean(); /* the port's allocation and system call: not the hook's */
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == off[k]);
    CHECK(gzp_test_both_work(GZP_TW_ALLOC) == both[GZP_TW_ALLOC] + 1);
    CHECK(gzp_test_both_work(GZP_TW_SYSCALL) == both[GZP_TW_SYSCALL]);
    forwarder_logs(); /* the forwarder's own log line: counted */
    CHECK(gzp_test_both_work(GZP_TW_LOG) > both[GZP_TW_LOG]);
    CHECK(gzp_test_both_work(GZP_TW_SYSCALL) == both[GZP_TW_SYSCALL] + 0);
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == off[k]);
}

static void test_counted(void)
{
    uint64_t base[GZP_TW__N], scopes = gzp_test_scopes();
    int k;
#ifdef GZP_DIAG_OUT
    const uint64_t want = 0; /* compiled out: the hook returns before its body */
#else
    const uint64_t want = 1;
#endif
    for (k = 0; k < GZP_TW__N; k++) base[k] = work(k);
    CHECK(!gzd_on());

    /* Work outside any hook is not the OFF path's. */
    gzp_log("outside any hook");
    kept = malloc(8);
    free(kept);
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == base[k]);

    /* A hook that only asks whether the trace is on: nothing. */
    hook_clean();
    hook_nested();
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == base[k]);
    /* The scopes are live in both builds; compiled out, hook_nested returns
     * before it calls hook_clean twice. */
    CHECK(gzp_test_scopes() == scopes + (want ? 4 : 2));

    /* Each wrong hook: its own kind, and no other. gzp_log is a format and a
     * flush, so at least one; the others exactly one. */
    hook_logs();
    CHECK(want ? work(GZP_TW_LOG) > base[GZP_TW_LOG] : work(GZP_TW_LOG) == base[GZP_TW_LOG]);
    CHECK(work(GZP_TW_HASH) == base[GZP_TW_HASH] && work(GZP_TW_ALLOC) == base[GZP_TW_ALLOC]);
    base[GZP_TW_LOG] = work(GZP_TW_LOG);
    /* The failure names the first hook and the call it counted. */
    CHECK(want ? strncmp(gzp_test_off_first(), "hook_logs:", 10) == 0 && strlen(gzp_test_off_first()) > 10
               : strcmp(gzp_test_off_first(), "-") == 0);

    hook_hashes();
    CHECK(work(GZP_TW_HASH) == base[GZP_TW_HASH] + want);
    hook_allocates();
    CHECK(work(GZP_TW_ALLOC) == base[GZP_TW_ALLOC] + want);
    hook_syscalls();
    CHECK(work(GZP_TW_SYSCALL) == base[GZP_TW_SYSCALL] + want);
    CHECK(work(GZP_TW_LOG) == base[GZP_TW_LOG]);

    /* A hook with a value: the same scope. */
    gzd_ref_t r = hook_valued();
    CHECK(want ? work(GZP_TW_LOG) > base[GZP_TW_LOG] : work(GZP_TW_LOG) == base[GZP_TW_LOG]);
    CHECK(r.seq == want);
}

/* A signal handler's work is not the hook it interrupts (main.c's SIGTERM
 * handler writes to the stop pipe; the signal may land inside a hook). */
static volatile sig_atomic_t handled;
static void on_usr1(int sig)
{
    (void)sig;
    (void)close(-1);
    handled++;
}
static void on_usr1_info(int sig, siginfo_t *info, void *uc)
{
    (void)info;
    (void)uc;
    on_usr1(sig);
}
/* The thread's raw counts, read one by one (as test_work.h does): gcc 15.2
 * with -fsanitize=undefined miscompiled memcpy from the thread-local array
 * after a CHECK, its null check reusing the CHECK's flags. */
static void snap_counts(uint64_t *at)
{
    for (int i = 0; i < GZP_TW__N; i++) at[i] = gzp_test_work[i];
}
static int same_counts(const uint64_t *at)
{
    for (int i = 0; i < GZP_TW__N; i++)
        if (at[i] != gzp_test_work[i]) return 0;
    return 1;
}
static void hook_interrupted(void)
{
    GZD_HOOK_OUT();
    raise(SIGUSR1);
}
static void test_signal_not_counted(void)
{
    uint64_t base[GZP_TW__N];
    struct sigaction sa, old;
    int k;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_usr1;
    sigemptyset(&sa.sa_mask);
    CHECK(sigaction(SIGUSR1, &sa, NULL) == 0);
    for (k = 0; k < GZP_TW__N; k++) base[k] = work(k);
    hook_interrupted();
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == base[k]);
#ifdef GZP_DIAG_OUT
    CHECK(handled == 0);
#else
    CHECK(handled == 1);
#endif
    /* The handler as given is what the caller reads back. */
    CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_handler == on_usr1);
    CHECK(signal(SIGUSR1, SIG_DFL) == on_usr1);
    CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_handler == SIG_DFL);

    /* Through signal(), and what signal() hands back put back again (the
     * save-and-restore a caller does): the handler in place is still the
     * caller's behind the trampoline, so it runs exactly once and its system
     * call is taken back off the thread's counts. A trampoline handed back,
     * or a sanitizer runtime's own handler, would recurse or not run it. */
    void (*saved)(int);
    uint64_t now[GZP_TW__N];
    sig_atomic_t before;
    CHECK(signal(SIGUSR1, on_usr1) == SIG_DFL);
    saved = signal(SIGUSR1, SIG_IGN);
    CHECK(saved == on_usr1);
    CHECK(signal(SIGUSR1, saved) == SIG_IGN);
    before = handled;
    snap_counts(now);
    CHECK(raise(SIGUSR1) == 0);
    CHECK(handled == before + 1);
    CHECK(same_counts(now));
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == base[k]);
    CHECK(signal(SIGUSR1, SIG_DFL) == on_usr1);

    /* An SA_SIGINFO action: run the same way, and what signal() replacing it
     * hands back is the action (the union read as a handler), never the
     * trampoline. */
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_usr1_info;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    CHECK(sigaction(SIGUSR1, &sa, NULL) == 0);
    before = handled;
    snap_counts(now);
    CHECK(raise(SIGUSR1) == 0);
    CHECK(handled == before + 1);
    CHECK(same_counts(now));
    CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && (old.sa_flags & SA_SIGINFO) && old.sa_sigaction == on_usr1_info);
    CHECK(signal(SIGUSR1, SIG_DFL) == sa.sa_handler);
}

#ifndef GZP_DIAG_OUT
/* With the mode on a hook's work is the trace's, not the OFF path's. */
static void test_mode_on_not_counted(void)
{
    uint64_t base[GZP_TW__N];
    int k;
    for (k = 0; k < GZP_TW__N; k++) base[k] = work(k);
    atomic_store(&gzd_live, 1);
    hook_logs();
    hook_hashes();
    hook_allocates();
    hook_syscalls();
    atomic_store(&gzd_live, 0);
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == base[k]);
    hook_hashes(); /* off again: counted again */
    CHECK(work(GZP_TW_HASH) == base[GZP_TW_HASH] + 1);
}
#endif

int main(void)
{
    gzp_log_set_name("off-work");
    RUN_COUNTED(test_counted);
    RUN_COUNTED(test_signal_not_counted);
    RUN_COUNTED(test_both);
#ifndef GZP_DIAG_OUT
    RUN_COUNTED(test_mode_on_not_counted);
#endif
    return check_done();
}

/* SPDX-License-Identifier: MIT */
/* DG-T6a's measurements (spec/diagnostics.md 10.4 rule 1, 16), test builds
 * only (GZP_TEST_BUILD; never in the release program).
 *
 * 1. Durations, each kept, for robust per-process quantiles: the engine step
 *    with its hooks (B1), the journal append with its syncs and hooks (B14),
 *    and the journal table's syncs. A step preempted by the scheduler takes
 *    milliseconds instead of microseconds; one such step moves a mean by
 *    tens of per cent and a median not at all.
 *
 * 2. The OFF path's work, counted, not timed (the deterministic guard): every
 *    trace hook opens a counting scope at its first statement (GZD_HOOK_OUT,
 *    diag.h), in the compiled-out build too, where the hook returns at once.
 *    The test executables count, per thread, the log and format calls, the
 *    hashes, the heap allocations and the system calls the program's own
 *    code makes (link-time wrappers, tests/program/test_wrap.c). Whatever a
 *    hook's scope counted while the mode is off is OFF-path work the
 *    compiled-out build does not do; DG-T6a requires exactly none. */
#ifndef GZP_TEST_WORK_H
#define GZP_TEST_WORK_H

#include <stdint.h>

#ifdef GZP_TEST_BUILD

/* ---- durations ---------------------------------------------------------------- */
enum { GZP_TD_STEP, GZP_TD_SAVE, GZP_TD_SYNC, GZP_TD__N };
uint64_t gzp_test_ns(void); /* CLOCK_MONOTONIC, nanoseconds */
/* One duration (ns). Kept up to a fixed number per kind; the rest counted. */
void gzp_test_dur_add(int kind, uint64_t ns);
/* The q-quantile (0 < q < 1, nearest rank) of the durations kept so far, ns;
 * 0 if none. */
uint64_t gzp_test_dur_quantile(int kind, double q);
uint64_t gzp_test_dur_count(int kind);
/* The mean of the durations kept below cap_ns (ns), and how many were at or
 * above it (*over); 0 if none below. */
uint64_t gzp_test_dur_mean_below(int kind, uint64_t cap_ns, uint64_t *over);
/* The process's CPU time (user + system, every thread), ns, since the first
 * step (gzp_test_dur_add of a GZP_TD_STEP); 0 before it. */
uint64_t gzp_test_cpu_ns(void);
/* What runs this build's code under a checker that makes timing meaningless:
 * "asan", "msan", "tsan" (the compilers' macros), "sanitizer" (CMake saw
 * -fsanitize: GZP_TEST_SANITIZED; UBSan has no macro), "valgrind" (at run
 * time, its client request, where valgrind's header is installed), or "none". */
const char *gzp_test_checker(void);

/* ---- work counted (the deterministic guard) ---------------------------------- */
enum { GZP_TW_LOG, GZP_TW_HASH, GZP_TW_ALLOC, GZP_TW_SYSCALL, GZP_TW__N };
/* Per thread, everything counted so far (the wrappers raise it). */
extern _Thread_local uint64_t gzp_test_work[GZP_TW__N];
/* Per thread, the name of the last call counted of each kind (the wrappers
 * set it), so a failure names the call as well as the hook. */
extern _Thread_local const char *gzp_test_last[GZP_TW__N];
typedef struct {
    uint64_t at[GZP_TW__N];
    const char *hook; /* the hook's name (__func__) */
    int both;         /* GZD_HOOK_SCOPE: run the same in the compiled-out build */
} gzp_test_scope_t;
/* The counts are read exactly where the scope opens and the port's call
 * begins and ends: compilers take malloc and free to touch no memory the
 * program sees (clang moved a GZD_INNER's first read past the port's malloc,
 * charging it to the forwarder; a hook's own allocation could as well be
 * moved out of its scope). A compiler barrier keeps each read in place. */
#define GZP_TEST_BARRIER_() __asm__ __volatile__("" ::: "memory")
static inline gzp_test_scope_t gzp_test_scope_enter(const char *hook, int both)
{
    gzp_test_scope_t s;
    GZP_TEST_BARRIER_();
    for (int i = 0; i < GZP_TW__N; i++) s.at[i] = gzp_test_work[i];
    GZP_TEST_BARRIER_();
    s.hook = hook;
    s.both = both;
    return s;
}
/* A forwarder's call to the port it wraps (GZD_INNER, diag.h): what the port
 * itself counts is taken out of the hook's scope. */
typedef struct {
    uint64_t at[GZP_TW__N];
} gzp_test_inner_t;
static inline gzp_test_inner_t gzp_test_inner_begin(void)
{
    gzp_test_inner_t t;
    GZP_TEST_BARRIER_();
    for (int i = 0; i < GZP_TW__N; i++) t.at[i] = gzp_test_work[i];
    GZP_TEST_BARRIER_();
    return t;
}
static inline void gzp_test_inner_end(gzp_test_scope_t *s, const gzp_test_inner_t *t)
{
    GZP_TEST_BARRIER_();
    for (int i = 0; i < GZP_TW__N; i++) s->at[i] += gzp_test_work[i] - t->at[i];
    GZP_TEST_BARRIER_();
}
/* The scope's end (the hook returns): what it counted is added to the OFF
 * path's work if the trace is not making entries. */
void gzp_test_scope_exit(gzp_test_scope_t *s);
/* Hook scopes entered so far, and the work counted in them with the mode off:
 * in the hooks compiled out (GZD_HOOK_OUT), and apart, in the hooks the
 * compiled-out build runs too (GZD_HOOK_SCOPE). */
uint64_t gzp_test_scopes(void);
uint64_t gzp_test_off_work(int kind);
uint64_t gzp_test_both_work(int kind);
/* The first hook that counted work with the mode off and the last call it
 * counted ("hook:call"), or "-" if none. */
const char *gzp_test_off_first(void);
const char *gzp_test_both_first(void); /* the same for the GZD_HOOK_SCOPE hooks */
/* Raised by the wrappers (test_wrap.c), and by tests that inject work. */
static inline void gzp_test_count_at(int kind, const char *call)
{
    gzp_test_work[kind]++;
    gzp_test_last[kind] = call;
}
static inline void gzp_test_count(int kind) { gzp_test_count_at(kind, "?"); }

#ifdef GZP_TEST_INJECT
/* DG-T6a's catch table only (CMake GZ_DIAG_OFF_COST_INJECT, never in CI):
 * a CPU loop of GZP_INJECT=ITERS on one call in PERIOD ("PERIOD:ITERS"). */
void gzp_test_inject(void);
#endif
#endif
#endif

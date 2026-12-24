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

/* ---- work counted (the deterministic guard) ---------------------------------- */
enum { GZP_TW_LOG, GZP_TW_HASH, GZP_TW_ALLOC, GZP_TW_SYSCALL, GZP_TW__N };
/* Per thread, everything counted so far (the wrappers raise it). */
extern _Thread_local uint64_t gzp_test_work[GZP_TW__N];
typedef struct {
    uint64_t at[GZP_TW__N];
} gzp_test_scope_t;
static inline gzp_test_scope_t gzp_test_scope_enter(void)
{
    gzp_test_scope_t s;
    for (int i = 0; i < GZP_TW__N; i++) s.at[i] = gzp_test_work[i];
    return s;
}
/* The scope's end (the hook returns): what it counted is added to the OFF
 * path's work if the trace is not making entries. */
void gzp_test_scope_exit(gzp_test_scope_t *s);
/* Hook scopes entered so far, and the work counted in them with the mode off. */
uint64_t gzp_test_scopes(void);
uint64_t gzp_test_off_work(int kind);
/* Raised by the wrappers (test_wrap.c), and by tests that inject work. */
static inline void gzp_test_count(int kind) { gzp_test_work[kind]++; }

#endif
#endif

/* SPDX-License-Identifier: MIT */
/* DG-T6a's measurements, test builds only (test_work.h). */
#include "test_work.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "diag.h"

#ifdef GZP_TEST_BUILD

/* ---- durations ---------------------------------------------------------------- */
#define DUR_KEEP 65536 /* per kind; the ping workload makes about 1,000 steps a process */
static uint32_t dur[GZP_TD__N][DUR_KEEP];
static uint64_t dur_n[GZP_TD__N];

uint64_t gzp_test_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static uint64_t cpu0;
static uint64_t cpu_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
uint64_t gzp_test_cpu_ns(void) { return cpu0 ? cpu_now() - cpu0 : 0; }

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define GZP_CHECKER_ "asan"
#elif __has_feature(memory_sanitizer)
#define GZP_CHECKER_ "msan"
#elif __has_feature(thread_sanitizer)
#define GZP_CHECKER_ "tsan"
#endif
#endif
#if !defined(GZP_CHECKER_) && defined(__SANITIZE_ADDRESS__)
#define GZP_CHECKER_ "asan"
#elif !defined(GZP_CHECKER_) && defined(__SANITIZE_THREAD__)
#define GZP_CHECKER_ "tsan"
#elif !defined(GZP_CHECKER_) && defined(GZP_TEST_SANITIZED)
#define GZP_CHECKER_ "sanitizer" /* UBSan, or another: CMake saw -fsanitize (UBSan has no macro) */
#endif
#if defined(__has_include)
#if __has_include(<valgrind/valgrind.h>)
#include <valgrind/valgrind.h>
#define GZP_HAVE_VALGRIND_H_ 1
#endif
#endif
const char *gzp_test_checker(void)
{
#ifdef GZP_CHECKER_
    return GZP_CHECKER_;
#else
#ifdef GZP_HAVE_VALGRIND_H_
    if (RUNNING_ON_VALGRIND) return "valgrind";
#endif
    return "none";
#endif
}

/* DG-T6a's rare-step quantity: per step, the CPU time the stepping thread
 * used since the previous step ended (the step and what ran between), read
 * after the step's end stamp, so outside its timed window and the same in
 * both builds. A step the scheduler preempted is long in wall time with
 * little CPU; a step a hook made dearer is long with its CPU. At the
 * process's end it prints, for the steps of 40 medians and more, how many
 * used CPU for at least half their wall time, their time, and each one's. */
static uint32_t step_cpu[DUR_KEEP];
static _Thread_local uint64_t step_cpu_last;
static uint64_t thread_cpu_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
static void rare_print(void)
{
    uint64_t q50 = gzp_test_dur_quantile(GZP_TD_STEP, 0.5), n = dur_n[GZP_TD_STEP], kept, longs = 0, heavy = 0;
    uint64_t heavy_ns = 0;
    kept = n < DUR_KEEP ? n : DUR_KEEP;
    for (uint64_t i = 0; q50 && i < kept; i++) {
        uint64_t d = dur[GZP_TD_STEP][i];
        if (d < 40 * q50) continue;
        longs++;
        if (2 * (uint64_t)step_cpu[i] >= d) {
            heavy++;
            heavy_ns += d;
        }
    }
    printf("diag-rare step_n=%llu step_long40=%llu step_heavy40=%llu step_heavy40_us=%llu\n", (unsigned long long)n,
           (unsigned long long)longs, (unsigned long long)heavy, (unsigned long long)(heavy_ns / 1000));
    /* Each such step's time (us), for the test's exact permutation bound. */
    printf("diag-rare-steps us=");
    for (uint64_t i = 0, k = 0; q50 && i < kept; i++) {
        uint64_t d = dur[GZP_TD_STEP][i];
        if (d >= 40 * q50 && 2 * (uint64_t)step_cpu[i] >= d)
            printf("%s%llu", k++ ? "," : "", (unsigned long long)(d / 1000));
    }
    printf("\n");
    fflush(stdout);
}

void gzp_test_dur_add(int kind, uint64_t ns)
{
    if (kind < 0 || kind >= GZP_TD__N) return;
    if (kind == GZP_TD_STEP) {
        uint64_t c = thread_cpu_now();
        if (!cpu0) {
            cpu0 = cpu_now();
            atexit(rare_print);
        }
        if (dur_n[kind] < DUR_KEEP) {
            uint64_t d = step_cpu_last ? c - step_cpu_last : 0;
            step_cpu[dur_n[kind]] = d > UINT32_MAX ? UINT32_MAX : (uint32_t)d;
        }
        step_cpu_last = c;
    }
    if (dur_n[kind] < DUR_KEEP) dur[kind][dur_n[kind]] = ns > UINT32_MAX ? UINT32_MAX : (uint32_t)ns;
    dur_n[kind]++;
}

uint64_t gzp_test_dur_count(int kind) { return kind >= 0 && kind < GZP_TD__N ? dur_n[kind] : 0; }

uint64_t gzp_test_dur_mean_below(int kind, uint64_t cap_ns, uint64_t *over)
{
    uint64_t sum = 0, n = 0, hi = 0, kept;
    if (kind < 0 || kind >= GZP_TD__N) return 0;
    kept = dur_n[kind] < DUR_KEEP ? dur_n[kind] : DUR_KEEP;
    for (uint64_t i = 0; i < kept; i++)
        if (dur[kind][i] < cap_ns) {
            sum += dur[kind][i];
            n++;
        } else {
            hi++;
        }
    if (over) *over = hi;
    return n ? sum / n : 0;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

uint64_t gzp_test_dur_quantile(int kind, double q)
{
    static uint32_t tmp[DUR_KEEP];
    size_t n, r;
    if (kind < 0 || kind >= GZP_TD__N || !(q > 0 && q < 1)) return 0;
    n = dur_n[kind] < DUR_KEEP ? (size_t)dur_n[kind] : DUR_KEEP;
    if (!n) return 0;
    memcpy(tmp, dur[kind], n * sizeof tmp[0]);
    qsort(tmp, n, sizeof tmp[0], cmp_u32);
    r = (size_t)(q * (double)n); /* nearest rank, 0-based */
    return tmp[r < n ? r : n - 1];
}

#ifdef GZP_TEST_INJECT
void gzp_test_inject(void)
{
    static long period = -1, iters;
    static unsigned long calls;
    static volatile uint64_t sink;
    if (period < 0) {
        const char *e = getenv("GZP_INJECT");
        period = 0;
        if (e && sscanf(e, "%ld:%ld", &period, &iters) != 2) period = 0;
        /* A random phase per process: a run makes a few hundred calls, so a
         * count from 0 would never reach a period of 1,000; each call is
         * the one in PERIOD alike. */
        if (period > 0) {
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            calls = (unsigned long)((uint64_t)t.tv_nsec * 2654435761u ^ (uint64_t)getpid()) % (unsigned long)period;
        }
    }
    if (period <= 0 || ++calls % (unsigned long)period) return;
    uint64_t x = sink;
    for (long i = 0; i < iters; i++) x = x * 6364136223846793005u + 1442695040888963407u;
    sink = x;
}
#endif

/* ---- work counted --------------------------------------------------------------- */
_Thread_local uint64_t gzp_test_work[GZP_TW__N];
_Thread_local const char *gzp_test_last[GZP_TW__N];
static _Atomic uint64_t scopes;
static char off_first[160] = "-", both_first[160] = "-";
static atomic_flag off_first_set = ATOMIC_FLAG_INIT, both_first_set = ATOMIC_FLAG_INIT;

/* The first hook that counted work and the call it counted, kept once; no
 * formatting here, that would be counted work itself. */
static void name_first(char *out, size_t cap, atomic_flag *set, const char *hook, const char *call)
{
    if (atomic_flag_test_and_set(set)) return;
    const char *parts[3] = {hook ? hook : "?", ":", call ? call : "?"};
    size_t at = 0;
    for (int k = 0; k < 3; k++)
        for (const char *c = parts[k]; *c && at + 1 < cap; c++) out[at++] = *c;
    out[at] = 0;
}
static _Atomic uint64_t off_work[GZP_TW__N], both_work[GZP_TW__N];

void gzp_test_scope_exit(gzp_test_scope_t *s)
{
    GZP_TEST_BARRIER_(); /* test_work.h: the counts read where the hook ends */
    /* A load and a store, not a locked add: the count only shows the scopes
     * are live; a lost update between threads does not matter. */
    atomic_store_explicit(&scopes, atomic_load_explicit(&scopes, memory_order_relaxed) + 1, memory_order_relaxed);
    if (gzd_on()) return;
    for (int i = 0; i < GZP_TW__N; i++)
        if (gzp_test_work[i] == s->at[i]) {
            continue;
        } else if (s->both) {
            atomic_fetch_add_explicit(&both_work[i], gzp_test_work[i] - s->at[i], memory_order_relaxed);
            name_first(both_first, sizeof both_first, &both_first_set, s->hook, gzp_test_last[i]);
        } else {
            atomic_fetch_add_explicit(&off_work[i], gzp_test_work[i] - s->at[i], memory_order_relaxed);
            name_first(off_first, sizeof off_first, &off_first_set, s->hook, gzp_test_last[i]);
        }
}

const char *gzp_test_off_first(void) { return off_first; }
const char *gzp_test_both_first(void) { return both_first; }

uint64_t gzp_test_scopes(void) { return atomic_load_explicit(&scopes, memory_order_relaxed); }
uint64_t gzp_test_off_work(int kind)
{
    return kind >= 0 && kind < GZP_TW__N ? atomic_load_explicit(&off_work[kind], memory_order_relaxed) : 0;
}
uint64_t gzp_test_both_work(int kind)
{
    return kind >= 0 && kind < GZP_TW__N ? atomic_load_explicit(&both_work[kind], memory_order_relaxed) : 0;
}

#endif

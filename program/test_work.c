/* SPDX-License-Identifier: MIT */
/* DG-T6a's measurements, test builds only (test_work.h). */
#include "test_work.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

void gzp_test_dur_add(int kind, uint64_t ns)
{
    if (kind < 0 || kind >= GZP_TD__N) return;
    if (dur_n[kind] < DUR_KEEP) dur[kind][dur_n[kind]] = ns > UINT32_MAX ? UINT32_MAX : (uint32_t)ns;
    dur_n[kind]++;
}

uint64_t gzp_test_dur_count(int kind) { return kind >= 0 && kind < GZP_TD__N ? dur_n[kind] : 0; }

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

/* ---- work counted --------------------------------------------------------------- */
_Thread_local uint64_t gzp_test_work[GZP_TW__N];
_Thread_local const char *gzp_test_last[GZP_TW__N];
static _Atomic uint64_t scopes;
static char off_first[160] = "-";
static atomic_flag off_first_set = ATOMIC_FLAG_INIT;
static _Atomic uint64_t off_work[GZP_TW__N];

void gzp_test_scope_exit(gzp_test_scope_t *s)
{
    /* A load and a store, not a locked add: the count only shows the scopes
     * are live; a lost update between threads does not matter. */
    atomic_store_explicit(&scopes, atomic_load_explicit(&scopes, memory_order_relaxed) + 1, memory_order_relaxed);
    if (gzd_on()) return;
    for (int i = 0; i < GZP_TW__N; i++)
        if (gzp_test_work[i] != s->at[i]) {
            atomic_fetch_add_explicit(&off_work[i], gzp_test_work[i] - s->at[i], memory_order_relaxed);
            if (!atomic_flag_test_and_set(&off_first_set)) {
                /* No formatting here: that would be counted work itself. */
                const char *parts[3] = {s->hook ? s->hook : "?", ":", gzp_test_last[i] ? gzp_test_last[i] : "?"};
                size_t at = 0;
                for (int k = 0; k < 3; k++)
                    for (const char *c = parts[k]; *c && at + 1 < sizeof off_first; c++) off_first[at++] = *c;
                off_first[at] = 0;
            }
        }
}

const char *gzp_test_off_first(void) { return off_first; }

uint64_t gzp_test_scopes(void) { return atomic_load_explicit(&scopes, memory_order_relaxed); }
uint64_t gzp_test_off_work(int kind)
{
    return kind >= 0 && kind < GZP_TW__N ? atomic_load_explicit(&off_work[kind], memory_order_relaxed) : 0;
}

#endif

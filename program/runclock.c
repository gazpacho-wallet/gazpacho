/* SPDX-License-Identifier: MIT */
/* The run's clock (runclock.h). Test builds only: no release library lists this file. */
#include "runclock.h"

#include <stdlib.h>

#ifndef GZP_TEST_BUILD
#error "the run's clock is for test builds only"
#endif

static int opened;
static uint64_t ahead;   /* seconds; written by the loop's thread, read by any */

void gzp_run_clock_open(uint64_t ahead_s)
{
    opened = 1;
    __atomic_store_n(&ahead, ahead_s, __ATOMIC_RELEASE);
}

int gzp_run_clock_set(uint64_t ahead_s)
{
    if (!opened) return 0;
    if (ahead_s < __atomic_load_n(&ahead, __ATOMIC_ACQUIRE)) return 0;
    if (ahead_s > GZP_RUN_CLOCK_MAX_S) return 0;
    __atomic_store_n(&ahead, ahead_s, __ATOMIC_RELEASE);
    return 1;
}

int gzp_run_clock_word(const char *s)
{
    char *end;
    unsigned long long v = strtoull(s, &end, 10);
    return *s >= '0' && *s <= '9' && !*end && gzp_run_clock_set(v);
}

uint64_t gzp_run_clock_ms(uint64_t real_ms)
{
    return real_ms + __atomic_load_n(&ahead, __ATOMIC_ACQUIRE) * 1000u;
}

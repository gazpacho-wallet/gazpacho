/* SPDX-License-Identifier: MIT */
/* DG-T6a's instruction-count controls `cost` and `helper` (diag_off_icount.py --control): the step's hooks
 * are inlined into program/executor.c's step sites (gzp_exec_step_open and gzp_exec_step_close, the ones
 * deliver() calls and the counted driver calls), so the work is planted there: executor.c compiled again
 * with GZPD_TEST_STEP_END_WORK (cost: a loop of $GZP_ICOUNT_PLANT iterations in the step hook's OFF path)
 * or GZPD_TEST_STEP_BEGIN_WORK (helper: a call before the step hook's test of the mode, one step in 64).
 * Linked into the counted driver ahead of the program library, it stands in for the library's executor.o
 * (every symbol of that object is defined here, so the archive member is never pulled in). */
#ifdef OFFICOUNT_PLANT_COST
extern unsigned off_icount_plant;
#define GZPD_TEST_STEP_END_WORK                                                                                   \
    do {                                                                                                          \
        for (unsigned i_ = 0; i_ < off_icount_plant; i_++) __asm__ volatile("" ::: "memory");                     \
    } while (0)
#endif
#ifdef OFFICOUNT_PLANT_HELPER
/* On one step in 64: a function compiled out never runs is caught however rarely it runs, and the
 * control fails on that, not on the step's 1 %. */
extern unsigned off_icount_helper_n;
void off_icount_planted_helper(void *d);
#define GZPD_TEST_STEP_BEGIN_WORK                                                                                 \
    do {                                                                                                          \
        if ((++off_icount_helper_n & 63) == 0) off_icount_planted_helper(d);                                      \
    } while (0)
#endif
#include "executor.c"

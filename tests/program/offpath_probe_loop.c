/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check, its negative test (program_diag_offpath_neg): the
 * reviewer's case (review of PR 407), a CPU loop on one step in 64 placed in
 * the inline step hook gzpd_step_end, which raised the mean step time by
 * about 25 % and which the median-only timing check let through. The check
 * must name gzpd_step_end (a loop on its OFF path). */
#include <stdint.h>
volatile uint64_t gzp_offpath_neg_sink;
unsigned gzp_offpath_neg_steps;
#define GZPD_TEST_STEP_END_WORK                                                                                    \
    do {                                                                                                           \
        if ((++gzp_offpath_neg_steps & 63) == 0)                                                                   \
            for (int i_ = 0; i_ < 85000; i_++)                                                                     \
                gzp_offpath_neg_sink = gzp_offpath_neg_sink * 6364136223846793005u + 1442695040888963407u;           \
    } while (0)
#include "offpath_probe.c"

/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check, its negative test (program_diag_offpath_neg): pure
 * computation with no loop on every step, placed in the inline step hook
 * gzpd_step_end: about 2 % of a step (some 100 ns), below what the timing
 * check resolves on a shared runner. The check must name gzpd_step_end (more
 * instructions than its bound). */
#include <stdint.h>
volatile uint64_t gzp_offpath_neg_sink;
#define GZPD_NEG_8_ gzp_offpath_neg_sink = gzp_offpath_neg_sink * 6364136223846793005u + 1u;                       \
    gzp_offpath_neg_sink ^= gzp_offpath_neg_sink >> 7;
#define GZPD_NEG_64_ GZPD_NEG_8_ GZPD_NEG_8_ GZPD_NEG_8_ GZPD_NEG_8_ GZPD_NEG_8_ GZPD_NEG_8_ GZPD_NEG_8_ GZPD_NEG_8_
#define GZPD_TEST_STEP_END_WORK                                                                                    \
    do {                                                                                                           \
        GZPD_NEG_64_                                                                                               \
    } while (0)
#include "offpath_probe.c"

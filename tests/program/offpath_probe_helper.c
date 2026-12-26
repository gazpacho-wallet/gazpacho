/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check, its negative test (program_diag_offpath_neg): a
 * CPU loop in an out-of-line function that the inline step hook
 * gzpd_step_end calls on every step. The hook's own code has no loop; the
 * check follows the call and charges the callee's loop to the hook. */
#include <stdint.h>
volatile uint64_t gzp_offpath_neg_sink;
__attribute__((noinline)) void gzp_offpath_neg_helper(void);
__attribute__((noinline)) void gzp_offpath_neg_helper(void)
{
    for (int i_ = 0; i_ < 4096; i_++)
        gzp_offpath_neg_sink = gzp_offpath_neg_sink * 6364136223846793005u + 1442695040888963407u;
}
#define GZPD_TEST_STEP_END_WORK                                                                                    \
    do {                                                                                                           \
        gzp_offpath_neg_helper();                                                                                  \
    } while (0)
#include "offpath_probe.c"

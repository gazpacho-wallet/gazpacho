/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check, its negative test (program_diag_offpath_neg): a
 * clock read on every step, placed in the inline step hook gzpd_step_end
 * (the trace's clock, gzpd_us, called with the mode off: what gzpf_us did
 * before fix round 1, D-offcost-5). Neither the guard (a vDSO read is no
 * system call) nor the timing check (some 20 ns) sees it; the check must
 * name gzpd_step_end (a call to the clock on its OFF path). */
#include <stdint.h>
volatile uint64_t gzp_offpath_neg_sink;
uint64_t gzpd_us(void); /* diag_exec.h declares it after the step hooks */
#define GZPD_TEST_STEP_END_WORK                                                                                    \
    do {                                                                                                           \
        gzp_offpath_neg_sink += gzpd_us();                                                                         \
    } while (0)
#include "offpath_probe.c"

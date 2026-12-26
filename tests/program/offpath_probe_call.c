/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check, its negative test (program_diag_offpath_neg): a
 * call to a function the check does not list (getpid: a system call through
 * libc) placed in the inline step hook gzpd_step_end. A callee the check
 * cannot read and no list names must fail it (closed), naming the call. */
#include <unistd.h>
volatile long gzp_offpath_neg_sink;
#define GZPD_TEST_STEP_END_WORK                                                                                    \
    do {                                                                                                           \
        gzp_offpath_neg_sink += (long)getpid();                                                                    \
    } while (0)
#include "offpath_probe.c"

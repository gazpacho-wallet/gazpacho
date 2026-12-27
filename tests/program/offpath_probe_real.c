/* SPDX-License-Identifier: MIT */
/* DG-T6a's OFF-path check (tests/program/diag_offpath.py): the real gzd_on()
 * (diag.h, the inline mode check every hook's OFF path begins with) made a
 * function of its own, compiled as every build compiles it (no
 * GZP_DIAG_OFFPATH), into an object that is never linked, beside diag.c's
 * real gzd_begin. The check reads both bodies. */
#include "diag.h"

int gzp_offpath_real_on(void);
int gzp_offpath_real_on(void) { return gzd_on(); }

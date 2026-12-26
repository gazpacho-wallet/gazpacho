/* SPDX-License-Identifier: MIT */
/* DG-T6a's instruction-count control `submit` (diag_off_icount.py --control=submit): program/diag_exec.c
 * with gzpd_submit_begin clearing passed[] with the mode off, as it did before D-offm1-1, through a helper
 * of its own. Linked into the counted driver ahead of the program library, it stands in for the library's
 * diag_exec.o (every symbol of that object is defined here, so the archive member is never pulled in).
 * The gate must fail on it twice: the submit hooks' ceiling, and a function the hooks around the step run
 * that compiled out never runs (off_icount_submit_clear). */
#include <string.h>

struct gzpd_exec;
void off_icount_submit_clear(struct gzpd_exec *d);
#define GZPD_TEST_SUBMIT_BEGIN_WORK off_icount_submit_clear(d)
#include "diag_exec.c"

__attribute__((noinline)) void off_icount_submit_clear(struct gzpd_exec *d)
{
    memset(d->passed, 0, sizeof d->passed);
}

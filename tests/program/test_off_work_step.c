/* SPDX-License-Identifier: MIT */
/* DG-T6a's deterministic guard on the inline step hooks (review of PR 407,
 * the reviewer's case): a log call and a system call placed in gzpd_step_end,
 * the hook the engine calls after every step, must be counted, each in its
 * own kind, and the failure must name gzpd_step_end. The work is placed in
 * the real hook through its test seam (GZPD_TEST_STEP_END_WORK, diag_exec.h),
 * defined here before the header: this file's copy of the inline hook is the
 * header's own body with the work in it. The other inline step hooks, called
 * clean, count nothing and their scopes are live. Built twice: against the
 * test build and against the compiled-out build, where gzpd_step_end returns
 * at its first statement and nothing is counted. Linked with the counting
 * wrappers (tests/program/test_wrap.c), as DG-T6a's executables are. */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gzp.h"
#include "test_work.h"

#define GZPD_TEST_STEP_END_WORK                                                                                    \
    do {                                                                                                           \
        gzp_log("step-end work with the mode off");                                                                \
        (void)close(-1); /* fails (EBADF), but it is a system call made */                                         \
    } while (0)
#include "diag_exec.h"

#include "../check.h"

static uint64_t work(int kind) { return gzp_test_off_work(kind); }

static void test_step_hooks(void)
{
    gzpd_exec_t *d = calloc(1, sizeof *d);
    uint64_t base[GZP_TW__N], scopes;
    int k;
#ifdef GZP_DIAG_OUT
    const int want = 0;
#else
    const int want = 1;
#endif
    CHECK(d != NULL);
    if (!d) return;
    CHECK(!gzd_on());
    for (k = 0; k < GZP_TW__N; k++) base[k] = work(k);
    scopes = gzp_test_scopes();

    /* The clean inline hooks: live scopes, nothing counted. */
    gzpd_step_begin(d, NULL);
    gzpd_random(d, 0, 32);
    gzpd_key(d, 0, 0, 0, 0, 0);
    gzpd_crypto(d, 0, 0, 0, 0, 1);
    CHECK(gzp_test_scopes() == scopes + 4);
    for (k = 0; k < GZP_TW__N; k++) CHECK(work(k) == base[k]);
    CHECK(strcmp(gzp_test_off_first(), "-") == 0);

    /* The reviewer's case: counted, in both kinds, and named. */
    gzpd_step_end(d, GZ_OK, NULL, 0, 0);
    CHECK(gzp_test_scopes() == scopes + 5);
    CHECK(want ? work(GZP_TW_LOG) > base[GZP_TW_LOG] : work(GZP_TW_LOG) == base[GZP_TW_LOG]);
    CHECK(work(GZP_TW_SYSCALL) == base[GZP_TW_SYSCALL] + (uint64_t)want);
    CHECK(work(GZP_TW_HASH) == base[GZP_TW_HASH] && work(GZP_TW_ALLOC) == base[GZP_TW_ALLOC]);
    if (want) {
        printf("named: %s\n", gzp_test_off_first());
        CHECK(strncmp(gzp_test_off_first(), "gzpd_step_end:", 14) == 0);
    } else {
        CHECK(strcmp(gzp_test_off_first(), "-") == 0);
    }
    free(d);
}

int main(void)
{
    gzp_log_set_name("off-work-step");
    RUN_COUNTED(test_step_hooks);
    return check_done();
}

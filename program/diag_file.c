/* SPDX-License-Identifier: MIT */
/* The storage tables' trace (spec/diagnostics.md B18): file.op, file.summary. */
#include "diag_file.h"

#include <errno.h>
#include <stdatomic.h>
#include <string.h>

#include "diag_exec.h"
#include "diag_types.h"

uint64_t gzpf_us(void)
{
    GZD_HOOK_OUT(0); /* the forwarders' t0: no clock read when compiled out */
    if (!gzd_on())
        return 0; /* nor with the mode off (DG-T6a); gzpf_op reports 0 for a call begun off */
    return gzpd_us(); /* the trace's one clock (diag_exec.c) */
}

/* ---- classes ------------------------------------------------------------ */

static const struct {
    const char *name;
    int cls;
} NAMES[] = {
    {"keys.gzk", GZPF_KEY_FILE},
    {"journal.gzj", GZPF_JOURNAL},
    {"journal.gzj.tmp", GZPF_JOURNAL_TMP},
    {"journal.gzj.import", GZPF_BACKUP_STAGED},
    {"journal.lock", GZPF_JOURNAL_LOCK},
    {"mark.gzm", GZPF_MARK},
    {"guard.gzg", GZPF_GUARD},
    {"starts.gzs", GZPF_STARTS},
    {"attempts.gza", GZPF_ATTEMPTS},
    {"setup.gzp", GZPF_SETUP_MARKER},
    {"change.gzm", GZPF_CHANGE_MARK},
    {"receive.gzm", GZPF_RECEIVE_MARK},
    {"restore.gzr", GZPF_RESTORE_MARKER},
    {"run.key", GZPF_DIAG_KEY},
    {"run", GZPF_DIAG_RUN},
    {"program.lock", GZPF_FOLDER_LOCK},
};

static _Thread_local int next_open = -1;

void gzpf_next_open_class(int cls)
{
    GZD_HOOK_SCOPE();
    next_open = cls;
}

int gzpf_class_of(const char *path)
{
    GZD_HOOK_SCOPE();
    const char *base, *s;
    size_t n;
    if (!path) return GZPF_OTHER;
    if (strncmp(path, "/dev/", 5) == 0) return GZPF_DEVICE;
    base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!*base) return GZPF_FOLDER;
    n = strlen(base);
    for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
        if (strcmp(base, NAMES[i].name) == 0) return NAMES[i].cls;
    /* "<name>.tmp", a replacement being written: the class of <name>. */
    if (n > 4 && strcmp(base + n - 4, ".tmp") == 0)
        for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
            if (strlen(NAMES[i].name) == n - 4 && memcmp(base, NAMES[i].name, n - 4) == 0) return NAMES[i].cls;
    /* A folder of the data folder is opened to be synced: no dot in its name. */
    for (s = base; *s; s++)
        if (*s == '.') return GZPF_OTHER;
    return GZPF_FOLDER;
}

int gzpf_open_class(const char *path)
{
    GZD_HOOK_OUT(((void)path, GZPF_OTHER));
    int c = next_open;
    next_open = -1;
    return c >= 0 ? c : gzpf_class_of(path);
}

#define FD_MAX 4096
static _Atomic uint8_t fd_class[FD_MAX]; /* class + 1; 0 unknown */

void gzpf_fd_set(int fd, int cls)
{
    GZD_HOOK_OUT();
    if (fd >= 0 && fd < FD_MAX) atomic_store_explicit(&fd_class[fd], (uint8_t)(cls + 1), memory_order_relaxed);
}
int gzpf_fd_class(int fd)
{
    GZD_HOOK_SCOPE();
    int v = fd >= 0 && fd < FD_MAX ? atomic_load_explicit(&fd_class[fd], memory_order_relaxed) : 0;
    return v ? v - 1 : GZPF_OTHER;
}
void gzpf_fd_clear(int fd)
{
    GZD_HOOK_OUT();
    if (fd >= 0 && fd < FD_MAX) atomic_store_explicit(&fd_class[fd], 0, memory_order_relaxed);
}

/* ---- entries ------------------------------------------------------------- */

static uint64_t errno_index(int err)
{
    switch (err) {
    case EIO: return 0;
    case ENOSPC: return 1;
    case ENOENT: return 2;
    case EEXIST: return 3;
    case EACCES: return 4;
    case EPERM: return 5;
    case EAGAIN: return 6;
    case EINTR: return 7;
    case EBADF: return 8;
    case EROFS: return 9;
    case EDQUOT: return 10;
    case EINVAL: return 11;
    case ENOTEMPTY: return 12;
    default: return 13;
    }
}

static _Thread_local gzd_ref_t cause_now;
void gzpf_set_cause(gzd_ref_t cause) { cause_now = cause; }

/* on: 0 no summary open; 1 open, counting (cleared when it began, or at its
 * first call made with the mode on); 2 open, begun with the mode off and not
 * cleared since (what it holds is stale: gzpf_op clears it at the first call
 * it counts, and its end writes nothing). With the mode off an append opens
 * and closes its summary with a few stores, never a clear of the summary
 * (D-offm1-1). */
typedef struct {
    int on;
    uint32_t count[GZPF__CALLS];
    uint64_t us[GZPF__CALLS];
    uint64_t bytes;
} summary_t;
static _Thread_local summary_t sum;

__attribute__((noinline)) static void one_op(int table, int call, int cls, long long bytes, int ok, int err,
                                                 uint64_t us)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_FILE_OP, sum.on ? (gzd_ref_t){0, 0} : cause_now))
        return;
    gzd_u64(&e, (uint64_t)table);
    gzd_u64(&e, (uint64_t)call);
    gzd_u64(&e, (uint64_t)cls);
    if (bytes >= 0)
        gzd_u64(&e, (uint64_t)bytes);
    else
        gzd_skip(&e);
    gzd_u64(&e, ok ? 0 : 1);
    if (ok)
        gzd_skip(&e);
    else
        gzd_u64(&e, errno_index(err));
    gzd_u64(&e, us);
    gzd_end(&e);
}

void gzpf_op(int table, int call, int cls, long long bytes, int ok, int err, uint64_t t0)
{
    GZD_HOOK_OUT();
    uint64_t us;
    if (!gzd_on()) return;
    us = t0 ? gzpf_us() - t0 : 0; /* 0: the call began with the mode off */
    if (sum.on == 2) { /* the summary began with the mode off: cleared now, as gzpf_summary_begin would have */
        memset(&sum, 0, sizeof sum);
        sum.on = 1;
    }
    if (sum.on && ok && table == GZPF_TABLE_JOURNAL && call >= 0 && call < GZPF__CALLS) {
        sum.count[call]++;
        sum.us[call] += us;
        if (bytes > 0) sum.bytes += (uint64_t)bytes;
        return;
    }
    one_op(table, call, cls, bytes, ok, err, us);
}

/* A start's scan, held until its journal.start is made (one at a time). */
static summary_t held;
static int held_within, have_held;

__attribute__((noinline)) static void emit(const summary_t *s, int within, gzd_ref_t cause)
{
    gzd_entry_t e;
    uint32_t calls[GZPF__CALLS], counts[GZPF__CALLS], us[GZPF__CALLS];
    size_t n = 0;
    for (int c = 0; c < GZPF__CALLS; c++) {
        if (!s->count[c]) continue;
        calls[n] = (uint32_t)c;
        counts[n] = s->count[c];
        us[n] = s->us[c] > UINT32_MAX ? UINT32_MAX : (uint32_t)s->us[c];
        n++;
    }
    if (!n || !gzd_begin(&e, GZD_T_FILE_SUMMARY, cause))
        return;
    gzd_u64(&e, (uint64_t)within);
    gzd_u64(&e, cause.seq);
    gzd_list_u32(&e, calls, n);
    gzd_list_u32(&e, counts, n);
    gzd_list_u32(&e, us, n);
    gzd_u64(&e, s->bytes);
    gzd_end(&e);
}

void gzpf_summary_begin(void)
{
    GZD_HOOK_OUT();
    if (!gzd_on()) {
        have_held = 0; /* a held one never released: written as it is, which with the mode off is nothing */
        sum.on = 2;    /* open, not cleared: gzpf_op clears it if the mode is turned on before its end */
        return;
    }
    gzpf_summary_release((gzd_ref_t){0, 0}); /* a held one never released: written as it is */
    memset(&sum, 0, sizeof sum);
    sum.on = 1;
}

void gzpf_summary_end(int within, gzd_ref_t cause)
{
    GZD_HOOK_OUT();
    int counted = sum.on == 1; /* 2: begun with the mode off and nothing counted since: nothing to write */
    sum.on = 0;
    if (counted && gzd_on())
        emit(&sum, within, cause);
}

void gzpf_summary_hold(int within)
{
    GZD_HOOK_OUT();
    int counted = sum.on == 1;
    sum.on = 0;
    gzpf_summary_release((gzd_ref_t){0, 0});
    if (!counted)
        return; /* nothing counted: as a held summary of no calls, which writes nothing */
    held = sum;
    held_within = within;
    have_held = 1;
}

void gzpf_summary_release(gzd_ref_t cause)
{
    GZD_HOOK_OUT();
    if (!have_held)
        return;
    have_held = 0;
    if (gzd_on())
        emit(&held, held_within, cause);
}

#ifdef GZP_TEST_BUILD
#include <stdio.h>

#include "gz_storage_files.h"
#include "journal.h"

static uint64_t base_j[GZ_JOURNAL_OS_CALLS], base_s[GZ_SC_OS_CALLS];

void gzpf_test_posix_base(void)
{
    for (int i = 0; i < GZ_JOURNAL_OS_CALLS; i++) base_j[i] = gz_journal_os_posix_calls(i);
    for (int i = 0; i < GZ_SC_OS_CALLS; i++) base_s[i] = gz_sc_os_posix_calls(i);
}

void gzpf_test_posix_print(void)
{
    printf("diag-posix journal=");
    for (int i = 0; i < GZ_JOURNAL_OS_CALLS; i++)
        printf("%s%llu", i ? "," : "", (unsigned long long)(gz_journal_os_posix_calls(i) - base_j[i]));
    printf(" storage=");
    for (int i = 0; i < GZ_SC_OS_CALLS; i++)
        printf("%s%llu", i ? "," : "", (unsigned long long)(gz_sc_os_posix_calls(i) - base_s[i]));
    printf("\n");
    fflush(stdout);
}
#endif

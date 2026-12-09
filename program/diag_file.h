/* SPDX-License-Identifier: MIT */
/* The diagnostic trace of the two storage tables (spec/diagnostics.md B18,
 * file.op and file.summary). The tracing functions of store_journal.c's
 * os_table() and store_unlock.c's storage table call gzpf_op() after each
 * call they forward. Never a path: a name maps to a class from a closed list,
 * and a descriptor keeps the class it was opened with. */
#ifndef GZP_DIAG_FILE_H
#define GZP_DIAG_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "diag.h"

enum { GZPF_TABLE_JOURNAL, GZPF_TABLE_STORAGE };

/* The call names, in GZD_E_FILE_CALL's order. */
enum {
    GZPF_OPEN, GZPF_CLOSE, GZPF_READ, GZPF_PREAD, GZPF_WRITE, GZPF_PWRITE, GZPF_SYNC, GZPF_FSYNC, GZPF_SYNC_DIR,
    GZPF_TRUNCATE, GZPF_FTRUNCATE, GZPF_SIZE, GZPF_LOCK, GZPF_LINK, GZPF_RENAME, GZPF_UNLINK, GZPF_PREAD_DEVICE,
    GZPF_RANDOM, GZPF__CALLS
};

/* The file classes, in GZD_E_FILE_CLASS's order. */
enum {
    GZPF_KEY_FILE, GZPF_JOURNAL, GZPF_JOURNAL_TMP, GZPF_JOURNAL_LOCK, GZPF_MARK, GZPF_GUARD, GZPF_STARTS,
    GZPF_ATTEMPTS, GZPF_SETUP_MARKER, GZPF_CHANGE_MARK, GZPF_RECEIVE_MARK, GZPF_WATCH_BUNDLE, GZPF_WATCH_PENALTIES,
    GZPF_WATCH_LOG, GZPF_SOCKET_TOKEN, GZPF_FOLDER_LOCK, GZPF_FOLDER, GZPF_DEVICE, GZPF_BACKUP, GZPF_BACKUP_STAGED,
    GZPF_RESTORE_MARKER, GZPF_DIAG_KEY, GZPF_DIAG_RUN, GZPF_OTHER, GZPF__CLASSES
};

enum { GZPF_WITHIN_BATCH, GZPF_WITHIN_START };

/* The class of a path, from its last name only. */
int gzpf_class_of(const char *path);
/* The class the next open of this thread takes instead of its name's (the
 * backup a person names, whose name is theirs); -1 for none. */
void gzpf_next_open_class(int cls);
/* A descriptor's class: set at open, read by the other calls. */
int gzpf_open_class(const char *path);
void gzpf_fd_set(int fd, int cls);
int gzpf_fd_class(int fd);
void gzpf_fd_clear(int fd);

/* One forwarded call: bytes < 0 for none; ok = the call succeeded; err = errno
 * when it did not; t0 = gzpd_us() before the call. Outside a summary it is
 * one file.op caused by the current cause; inside one it is counted, and a
 * failure is still its own file.op. */
void gzpf_op(int table, int call, int cls, long long bytes, int ok, int err, uint64_t t0);

/* The cause of the file.op entries outside a summary (the api.request or
 * program.* entry that started a restore); {0,0} for none. */
void gzpf_set_cause(gzd_ref_t cause);

/* The journal table's calls inside one journal append or one start's scan:
 * counted, then one file.summary caused by cause (journal.batch). Same
 * thread only. Storage-table calls made meanwhile stay file.op entries. */
void gzpf_summary_begin(void);
void gzpf_summary_end(int within, gzd_ref_t cause);
/* A start's scan comes before the start is decided: its summary is held
 * (counting ended) and written by gzpf_summary_release with its cause, the
 * journal.start; a held summary never released is written with no cause at
 * the next gzpf_summary_begin, hold or the stop. */
void gzpf_summary_hold(int within);
void gzpf_summary_release(gzd_ref_t cause);

uint64_t gzpf_us(void);

#ifdef GZP_TEST_BUILD
/* DG-T22: the posix tables' counts are taken when the trace starts, and the
 * calls since then printed at its stop ("diag-posix journal=.. storage=.."). */
void gzpf_test_posix_base(void);
void gzpf_test_posix_print(void);
#endif

#endif

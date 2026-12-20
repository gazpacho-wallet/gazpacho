/* SPDX-License-Identifier: MIT */
/* The diagnostic trace in the program (spec/diagnostics.md 3, 5.9). */
#ifndef GZP_DIAG_PROG_H
#define GZP_DIAG_PROG_H

#include <stdint.h>

#include "gz_storage_crypto.h"
#include "diag.h"

/* --diagnostics=off|on|1h|24h (3.3); -1: not given. */
enum { GZPD_FLAG_OFF = 0, GZPD_FLAG_ON = 1, GZPD_FLAG_1H = 2, GZPD_FLAG_24H = 3 };

/* 3.1's one rule: 1 if the mode is on at start. */
int gzpd_mode_resolve(int flag, const char *network);
/* What the manifest says of the settings (12.3): the chain servers' count and
 * whether the interface listens; set by the program after the chain open. */
void gzpd_program_settings(size_t n_chain_servers, int interface);
/* The manifest's commit, build, network, role and settings summary, as JSON
 * members (no braces); the length, or -1 if it does not fit. */
int gzpd_manifest_common(char *out, size_t cap);
/* At start, after the data folder is open: decides the mode and, if on,
 * starts the writer and makes program.start. 0, or -1 (tracing off, the
 * program goes on). */
int gzpd_program_start(int flag, const char *network, const char *data_dir, const uint8_t chain[32], int role,
                       uint64_t now_wall, uint64_t now_mono);
#ifdef GZP_TEST_BUILD
/* DG-T1 (6): the key port's own count of secrets given out (called in the
 * port's body, below its trace call), printed at the stop as "diag-keyport". */
void gzpd_test_key_secret_count(void);
#endif
/* Each unlock (and each failed one): the key from this unlock (9.4). */
void gzpd_program_unlocked(const gz_sc_vault_t *v, int ok);
/* Each lock: program.lock, and the segment closed. */
void gzpd_program_locked(void);
/* Called at least every 60 s: 1 if the time limit ended tracing now. */
int gzpd_program_tick(uint64_t now_mono, uint64_t now_wall);
/* For GET /api/v1/status's diagnostics field (3.4): 1 if there is something
 * to show (on, or the writer failed this run); source and state are names,
 * until_wall 0 for "until restart". */
/* 1 while a timed on runs; the ms to wait at most before the next check. */
int gzpd_program_timed(void);
int gzpd_program_timed_wait(uint64_t now_mono);
/* 20.5's PATCH mode, now. 0 on success. */
enum { GZPD_SET_OFF, GZPD_SET_RESTART, GZPD_SET_1H, GZPD_SET_24H };
int gzpd_program_set(int mode, uint64_t now_wall, uint64_t now_mono);
/* The diag_mode record (journal 0x000d0027; diag-explain 10.2) for what
 * stands now: 1 and the times of a person's timed on, or 0 (cleared). */
int gzpd_mode_record(uint64_t *set_at, uint64_t *until, uint64_t *duration);
/* diag-explain 10.3 at the first node start of the run (after the unlock):
 * the last diag_mode record (have 0: none, or malformed) against this start's
 * incarnation. Applies 3.1 rule 2 and answers GZPD_JOURNAL_*. */
enum { GZPD_JOURNAL_NONE, GZPD_JOURNAL_ON, GZPD_JOURNAL_IGNORED, GZPD_JOURNAL_OFF };
int gzpd_program_journal(int have, int state, uint64_t set_at, uint64_t until, uint64_t duration, uint64_t rec_inc,
                         uint64_t incarnation, uint64_t now_wall, uint64_t now_mono);
/* 20.5's GET. */
typedef struct {
    int on, build_default;
    const char *source;   /* NULL when off */
    const char *state;    /* off, writing, holding_until_unlock, failed */
    uint64_t until_wall;  /* ms; 0 for until restart, or off */
    uint64_t used_bytes, dropped;
} gzpd_settings_t;
void gzpd_settings(gzpd_settings_t *o);
/* 20.5's GET /diagnostics/entries: the newest entries first, after skipping
 * `skip`, at most `limit`, as JSON lines (full, or redacted with a fresh
 * export key per call), filtered by component and type names (NULL: any).
 * v: the unlocked vault (dsk derived and wiped here). *lines is malloc'd,
 * each line too; *more is 1 when older entries match beyond them. 0 or -1. */
typedef struct {
    const char *component, *type; /* names; NULL: any */
    int64_t factory, lobby, channel; /* the trace's local numbers; -1: any */
    uint64_t from_ms, to_ms;      /* wall time, inclusive; 0: open */
} gzpd_filter_t;
void gzpd_filter_any(gzpd_filter_t *f);
int gzpd_read_lines(const gz_sc_vault_t *v, int full, const gzpd_filter_t *f, size_t skip, size_t limit,
                    char ***lines, size_t *n, int *more, gzd_read_stats_t *st);
void gzpd_free_lines(char **lines, size_t n);
/* 20.5's erase: every segment deleted, the open one too; a new one starts
 * if the mode is on. 0 or -1; the counts of what went. */
int gzpd_erase(uint64_t *segments_deleted, uint64_t *bytes_freed);
/* The data folder the trace was started for (NULL before the start). */
const char *gzpd_data_dir(void);

/* ---- exports and the chain lookup (12, local-api 20.5; diag_export.c) ---- */
enum { GZPD_EXPORT_OK, GZPD_EXPORT_BUSY, GZPD_EXPORT_TOO_LARGE, GZPD_EXPORT_EMPTY, GZPD_EXPORT_FAILED };
#define GZPD_EXPORT_CAP (64u * 1024u * 1024u) /* bytes of the file, at most (12.4) */
#define GZPD_EXPORT_KEEP_MS (10u * 60u * 1000u)
/* Builds an export in memory now, of the entries flt lets through (NULL:
 * all; as for gzpd_read_lines but the type). id_out gets its id ("exp_" and
 * 16 hex). Returns GZPD_EXPORT_*. */
int gzpd_export_make(const gz_sc_vault_t *v, int full, const gzpd_filter_t *flt,
                     uint64_t now_mono, char id_out[24]);
/* 0 and the facts of a kept export, or -1 (none, or expired and wiped). */
int gzpd_export_info(const char *id, uint64_t now_mono, int *full, uint64_t *entries, uint64_t *bytes);
/* Hands the file to emit once, then wipes and frees it (downloaded once). */
int gzpd_export_take(const char *id, uint64_t now_mono,
                     void (*emit)(void *ctx, const uint8_t *data, size_t len, const char *name), void *ctx);
void gzpd_export_wipe_all(void);
/* The entries of one correlation in seq order, of `run` (32 hex) or, with
 * run NULL, of the newest run that has it; at most max, *truncated when more. */
int gzpd_read_chain(const gz_sc_vault_t *v, uint64_t corr, const char *run, int full, size_t max, char ***lines,
                    size_t *n, int *truncated, char run_out[33]);
int gzpd_status(int *on, const char **source, uint64_t *until_wall, const char **state);
#ifdef GZP_TEST_BUILD
/* Tests: a timed on's duration in ms instead of 1 h or 24 h (DG-T5). */
void gzpd_test_limit_ms(uint64_t ms);
/* Tests: the export cap of 12.4 lowered, before work (by the segments' size)
 * and while building (by the file's size); 0 restores 64 MiB. */
void gzpd_test_export_cap(uint64_t estimate, uint64_t build);
#endif
/* At stop: program.stop (why: GZD stop reasons), then the writer stops. */
void gzpd_program_stop(int why, uint64_t now_mono);
int gzpd_program_on(void);
#ifdef GZP_TEST_BUILD
/* --test-diag-dump: every entry, as "diag-entry <json>" lines. */
void gzpd_test_plant(void);
int gzpd_test_dump(const gz_sc_vault_t *v, const char *data_dir);
#endif

#endif

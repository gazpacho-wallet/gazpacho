/* SPDX-License-Identifier: MIT */
/* The diagnostic trace in the program (spec/diagnostics.md 3, 5.9). */
#ifndef GZP_DIAG_PROG_H
#define GZP_DIAG_PROG_H

#include <stdint.h>

#include "gz_storage_crypto.h"

/* --diagnostics=off|on|1h|24h (3.3); -1: not given. */
enum { GZPD_FLAG_OFF = 0, GZPD_FLAG_ON = 1, GZPD_FLAG_1H = 2, GZPD_FLAG_24H = 3 };

/* 3.1's one rule: 1 if the mode is on at start. */
int gzpd_mode_resolve(int flag, const char *network);
/* At start, after the data folder is open: decides the mode and, if on,
 * starts the writer and makes program.start. 0, or -1 (tracing off, the
 * program goes on). */
int gzpd_program_start(int flag, const char *network, const char *data_dir, const uint8_t chain[32], int role,
                       uint64_t now_wall, uint64_t now_mono);
/* Each unlock (and each failed one): the key from this unlock (9.4). */
void gzpd_program_unlocked(const gz_sc_vault_t *v, int ok);
/* Each lock: program.lock, and the segment closed. */
void gzpd_program_locked(void);
/* Called at least every 60 s: 1 if the time limit ended tracing now. */
int gzpd_program_tick(uint64_t now_mono);
/* At stop: program.stop (why: GZD stop reasons), then the writer stops. */
void gzpd_program_stop(int why, uint64_t now_mono);
int gzpd_program_on(void);
#ifdef GZP_TEST_BUILD
/* --test-diag-dump: every entry, as "diag-entry <json>" lines. */
int gzpd_test_dump(const gz_sc_vault_t *v, const char *data_dir);
#endif

#endif

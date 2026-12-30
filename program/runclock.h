/* SPDX-License-Identifier: MIT */
/* The run's clock (test builds on regtest only): how far this program's wall clock is ahead of the computer's.
 *
 * On regtest 200 blocks are mined in seconds, and the host's date check (core/exit/exit_tdl.c) then doubts the tip:
 * a chain does not go that much faster than the clock. The check is right and stays as it is; the test moves the clock
 * with its blocks (tests/program/regtest_kit.py, RunClock): --test-clock-ahead S at the start, "clock-ahead S" on
 * standard input (--test-commands) while it runs. Only the wall clock (gzp_wall_ms) moves: the monotonic clocks, the
 * unlock delays and the local API's sign-ins keep the computer's time.
 *
 * The release program is built without this file: a call to it there does not link (program_release_build looks for
 * its names too). */
#ifndef GZP_RUNCLOCK_H
#define GZP_RUNCLOCK_H

#include <stdint.h>

#define GZP_RUN_CLOCK_MAX_S 315360000   /* ten years */

/* Lets this process's clock be moved, and puts it `ahead_s` seconds ahead. Called once, by the command line, after it
 * has seen that the network is regtest: without it gzp_run_clock_set refuses. */
void gzp_run_clock_open(uint64_t ahead_s);
/* `ahead_s` seconds ahead from now on. 0, and nothing changed: never opened, less than now (the clock never goes back),
 * or more than the bound. */
int gzp_run_clock_set(uint64_t ahead_s);
/* The computer's wall clock, moved. Any thread. */
uint64_t gzp_run_clock_ms(uint64_t real_ms);

#endif

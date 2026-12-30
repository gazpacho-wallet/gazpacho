/* SPDX-License-Identifier: MIT */
/* The run's clock (test builds on regtest only): how far this program's wall clock is ahead of the computer's.
 *
 * On regtest 200 blocks are mined in seconds, and the host's date check (core/exit/exit_tdl.c) then doubts the tip:
 * a chain does not go that much faster than the clock. The check is right and stays as it is; the test moves the clock
 * with its blocks (tests/program/regtest_kit.py, RunClock): --test-clock-ahead S at the start, "clock-ahead S" on
 * standard input (--test-commands) while it runs, locked or not. Only the wall clock (gzp_wall_ms) moves. What keeps
 * the computer's time: the monotonic clocks, the unlock delays, the local API's sign-ins, the clock of the test steps
 * at the start (main.c, wall_ms), and the time stamps of journal entries and trace lines.
 *
 * Nothing of it is saved: a program started again without the option is back on the computer's clock, and a clock that
 * went back ends some waits early (core/node/leave.c: a member's wait before its close request counts as over). So the
 * helper gives the option again at every start.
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
/* The same from a command's word; also 0 when it is not a plain decimal number. */
int gzp_run_clock_word(const char *s);
/* The computer's wall clock, moved. Any thread. */
uint64_t gzp_run_clock_ms(uint64_t real_ms);

#endif

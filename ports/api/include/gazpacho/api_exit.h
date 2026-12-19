/* SPDX-License-Identifier: MIT */
/* The exit engine's values as spec/local-api.md 16.3 names them: one list for
 * the program's exit_progress (program/api_lobby.c), the test backend
 * (gz-api-fake) and the interface's words (tests/web/check_static.py reads
 * exit_names.c). Each index is the engine's own number: the program asserts
 * at compile time that GZ_VFA_KIND_*, GZ_XE_ST_* and GZ_XE_END_* still agree
 * with the GZ_API_X* numbers here, so the lists cannot drift apart. */
#ifndef GAZPACHO_API_EXIT_H
#define GAZPACHO_API_EXIT_H

/* a step's kind (GZ_VFA_KIND_*; 0 is not used) */
enum { GZ_API_XK_TREE = 1, GZ_API_XK_LEAF_KICKOFF, GZ_API_XK_LEAF, GZ_API_XK_CHANNEL, GZ_API_XK_SWEEP, GZ_API_XK_N };
/* a step's state (GZ_XE_ST_*; 0 is not used) */
enum { GZ_API_XS_PENDING = 1, GZ_API_XS_WAITING, GZ_API_XS_DUE, GZ_API_XS_SENT, GZ_API_XS_CONFIRMED, GZ_API_XS_BURIED,
       GZ_API_XS_N };
/* how an exit ended (GZ_XE_END_*; 0 is "unknown") */
enum { GZ_API_XE_TREE_PATH_DONE = 1, GZ_API_XE_HOST_TIMEOUT, GZ_API_XE_UNEXPLAINED, GZ_API_XE_HOST_RECOVERED,
       GZ_API_XE_FUNDING_SPENT,
       /* design 2 (spec/exit.md 6.8; local-api.md 16.1's names) */
       GZ_API_XE_ALL_SIGNED_CLOSE, GZ_API_XE_MOVED, GZ_API_XE_LEFT_ALONE, GZ_API_XE_FORCED_BY_HOST,
       GZ_API_XE_PAID_AT_END_DATE, GZ_API_XE_DISTRIBUTION, GZ_API_XE_HOST_AFTER_END, GZ_API_XE_PENALTY_TAKEN,
       GZ_API_XE_VOID_FUNDING, GZ_API_XE_MIXED, GZ_API_XE_N };

extern const char *const gz_api_exit_kind[GZ_API_XK_N];
extern const char *const gz_api_exit_state[GZ_API_XS_N];
extern const char *const gz_api_exit_ended[GZ_API_XE_N];

/* The name of value v in table t of n names; dflt when v is out of range. */
const char *gz_api_exit_name(const char *const *t, int n, int v, const char *dflt);

#endif

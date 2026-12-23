/* SPDX-License-Identifier: MIT */
/* tools/pchain-tsan.sh only: what the chain adapter's ThreadSanitizer build
 * links in place of the trace writer (program/diag.c), the executor's hook
 * state (program/diag_exec.c) and the API's tables (ports/api). Those need
 * libsodium, the storage port and the whole API server, which that build
 * does not compile. The chain adapter (program/pchain.c) and its trace hooks
 * (program/diag_chain.c, program/diag_types.c) are the real ones.
 *
 * The trace is in mode OFF, as in a shipped wallet that has not turned it on:
 * gzd_live is 0 and gzd_begin answers 0, as diag.c's does while its ring is
 * off, so no hook makes an entry. A call that only a made entry reaches
 * aborts: the test fails rather than pass without the code it means to run.
 * The API's tables are empty (the trace's route and code names are read only
 * when an entry is made). Never linked into a program or another test. */
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>

#include "diag.h"
#include "diag_exec.h"

_Atomic int gzd_live;   /* 0: the mode is off */
gzpd_exec_t *gzpd_current; /* no executor step in this test */

int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)
{
    (void)e;
    (void)type;
    (void)cause;
    return 0;
}

/* Reached only after gzd_begin answered 1. */
void gzd_skip(gzd_entry_t *e) { (void)e; abort(); }
void gzd_u64(gzd_entry_t *e, uint64_t v) { (void)e; (void)v; abort(); }
void gzd_bool(gzd_entry_t *e, int v) { (void)e; (void)v; abort(); }
void gzd_hash(gzd_entry_t *e, const uint8_t internal[32]) { (void)e; (void)internal; abort(); }
void gzd_outpoint(gzd_entry_t *e, const uint8_t txid_internal[32], uint32_t index)
{
    (void)e;
    (void)txid_internal;
    (void)index;
    abort();
}
gzd_ref_t gzd_end(gzd_entry_t *e)
{
    (void)e;
    abort();
}

/* The API's tables, empty (diag_types.c reads them at load). */
int gz_api_route_count(void);
int gz_api_route_info(int i, int *method, const char **pattern, const char **release);
int gz_api_error_count(void);
const char *gz_api_error_code(int i);
int gz_api_route_count(void) { return 0; }
int gz_api_route_info(int i, int *method, const char **pattern, const char **release)
{
    (void)i;
    (void)method;
    (void)pattern;
    (void)release;
    return -1;
}
int gz_api_error_count(void) { return 0; }
const char *gz_api_error_code(int i)
{
    (void)i;
    return NULL;
}

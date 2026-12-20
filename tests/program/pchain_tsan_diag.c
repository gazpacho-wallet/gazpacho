/* SPDX-License-Identifier: MIT */
/* The diagnostic trace's writer for test_pchain_threads (tools/pchain-tsan.sh),
 * which builds the chain adapter on its own, without the program's storage
 * and API libraries that program/diag.c and program/diag_types.c need. The
 * mode is on, so the adapter's real trace (program/diag_chain.c: the
 * transport's call numbers, the requests kept before the mode is known, the
 * tip) runs in both threads under ThreadSanitizer; every record is built and
 * then dropped here. No command runs (gzpd_current stays NULL), and the API's
 * trace is not reached: its name tables abort if asked. */
#include <stdatomic.h>
#include <stdlib.h>

#include "diag.h"
#include "diag_exec.h"
#include "diag_types.h"

gzpd_exec_t *gzpd_current;

static atomic_uint_fast64_t seq;

int gzd_on(void) { return 1; }

int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)
{
    (void)type;
    (void)cause;
    e->ns = 0;
    e->bad = 0;
    return 1;
}

static void put(gzd_entry_t *e, uint64_t v)
{
    if (e->ns < GZD_SLOTS)
        e->v[e->ns++] = v;
    else
        e->bad = 1;
}

void gzd_skip(gzd_entry_t *e) { put(e, 0); }
void gzd_u64(gzd_entry_t *e, uint64_t v) { put(e, v); }
void gzd_bool(gzd_entry_t *e, int v) { put(e, v != 0); }

void gzd_hash(gzd_entry_t *e, const uint8_t internal[32])
{
    put(e, internal ? internal[0] : 0);
}

void gzd_outpoint(gzd_entry_t *e, const uint8_t txid_internal[32], uint32_t index)
{
    put(e, txid_internal ? txid_internal[0] : 0);
    put(e, index);
}

gzd_ref_t gzd_end(gzd_entry_t *e)
{
    if (e->bad) return (gzd_ref_t){0, 0};
    uint64_t s = atomic_fetch_add(&seq, 1) + 1;
    return (gzd_ref_t){s, s};
}

const char *const *gzd_route_names(void) { abort(); }
const char *const *gzd_api_code_names(void) { abort(); }

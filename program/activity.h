/* SPDX-License-Identifier: MIT */
/* The activity ledger as the program serves it (spec/local-api.md 19).
 *
 * The node writes every entry (record 0x000d0012, core/node/activity.c) into
 * the batch of the act it describes; the program only reads them. The list
 * is REBUILT FROM THE JOURNAL at every start (the executor's walk) and grows
 * with each batch once it is durable (do_save after the append), so an entry
 * is never shown before its act is saved, and a start shows exactly what the
 * journal holds. The newest GZP_ACT_KEEP are kept in memory, newest first. */
#ifndef GZP_ACTIVITY_H
#define GZP_ACTIVITY_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/action.h"
#include "gazpacho/api_json.h"

#define GZP_ACT_KEEP 4096
#define GZP_ACT_PAGE 50      /* the page size when no limit is asked (local-api.md 9) */
#define GZP_ACT_PAGE_MAX 200

typedef struct {
    uint64_t number;
    uint8_t *bytes;
    size_t len;
} gzp_act_entry_t;

typedef struct {
    gzp_act_entry_t *e;      /* oldest first, by number */
    size_t n, cap;
    uint64_t dropped;        /* the oldest let go past GZP_ACT_KEEP, and records that did not read */
} gzp_activity_t;

void gzp_activity_clear(gzp_activity_t *l);
/* Keep a copy of an activity_entry record (others are ignored). 1 if kept, 0 if not one (or a number already
 * held: the same entry read twice), -1 if it did not read or memory ran out (counted in `dropped`). */
int gzp_activity_note(gzp_activity_t *l, const gz_record_t *r);
/* An entry's one-line description for the program's log: "id=act_N kind=K who=W rule=R lobby=L". */
void gzp_activity_line(const uint8_t *b, size_t len, char *out, size_t cap);

/* GET /api/v1/activity: show (all, payments, by_app, refusals; NULL all), cursor (an entry id, NULL first page),
 * limit (0: the default). 400 with *bad naming the field when a value is not understood, else 200. */
int gzp_activity_page(const gzp_activity_t *l, gz_jw *w, const char *show, const char *cursor, int64_t limit,
                      const char **bad);
/* GET /api/v1/activity/{id}: 1 and the entry with its saved copy, 0 if none has this id. */
int gzp_activity_one(const gzp_activity_t *l, gz_jw *w, const char *id);
/* One entry's JSON (with its saved copy when `full`). 0 if it does not read. */
int gzp_activity_json(gz_jw *w, const uint8_t *b, size_t len, int full);

/* api_lobby.c and api_calls.c, for the saved copy: the terms from their two records, the fit from its 18
 * bytes (GZ_ACTX_FIT), the conditions from their encoding (LOBBY_JOIN's). */
void gzp_api_terms_bytes_json(gz_jw *w, const uint8_t *outer, size_t outer_len, const uint8_t *current,
                              size_t current_len);
void gzp_api_fit18_json(gz_jw *w, const uint8_t f[18], const uint8_t *outer, size_t outer_len);
void gzp_api_conditions_bytes_json(gz_jw *w, const uint8_t *p, size_t n);

#endif

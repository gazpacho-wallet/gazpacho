/* SPDX-License-Identifier: MIT */
/* The factories as the program serves them (spec/local-api.md 16.1, 16.2).
 *
 * Read only. The engines write every record named here; the program only
 * reads them, as it reads the activity ledger (activity.h): the list is
 * REBUILT FROM THE JOURNAL at every start (the executor's walk) and grows
 * with each batch once it is durable, so a factory is never shown before its
 * records are saved, and a start shows exactly what the journal holds.
 *
 * What a factory is made of, per scope (the lobby's outer digest):
 *   - the terms: lobby_opened and terms_version (host), terms_received
 *     (member), docs/notes/lobby.md 1;
 *   - the funding engine's records: funding_plan and funding_signed (host),
 *     funding_status (both; docs/notes/funding.md 3);
 *   - close_basis (both; journal.md 9.1, the node's own): the role, the
 *     funding outpoint and amount, every participant, this party's index, E.
 * A scope is a factory once it has a funding record or a close basis: it was
 * signed. Its chain facts (confirmations, the guard's word) are the funding
 * engine's memory, read at each call (gazpacho/node_read.h), never kept here.
 * Nothing here is secret: no key, no nonce, no signature, no other member's
 * private data (the participants' keys are counted, never copied). */
#ifndef GZP_FACTORIES_H
#define GZP_FACTORIES_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/action.h"
#include "gazpacho/api_json.h"
#include "gazpacho/node.h"

#define GZP_FAC_MAX 256            /* scopes held: every lobby with terms, and every factory */
#define GZP_FAC_PAGE 50
#define GZP_FAC_PAGE_MAX 200
#define GZP_FAC_REC_CLOSE_BASIS 0x0007002au   /* journal.md 9.1 close_basis (core/node's GZ_CL_REC_BASIS) */

typedef struct {
    int used;
    uint64_t seq;                  /* when this scope was first a factory (the list's order), 0 while not one */
    uint64_t touched;              /* the newest record's order: the oldest non-factory goes first when full */
    uint8_t scope[32];
    int role;                      /* 0 member, 1 host, -1 not known yet */
    uint8_t *outer, *current;      /* the terms as signed: the outer record, the newest current values */
    size_t outer_len, current_len;
    /* funding_status, the newest (0: none) */
    int fs_state;
    uint32_t fs_tip, fs_deadline;
    int have_txid;
    uint8_t txid[32];              /* internal order */
    int have_vout;
    uint32_t vout;
    uint64_t amount;
    uint32_t end_height;           /* E, 0 unknown */
    uint32_t ack_tip, deadline_blocks;
    uint8_t own_depth;             /* the member's leaf depth as acked (funding_status 24), 0 unknown */
    /* close_basis */
    int have_basis;
    uint32_t n_parts, me;
} gzp_fac_t;

typedef struct {
    gzp_fac_t f[GZP_FAC_MAX];
    uint64_t seq, touch;
    uint64_t dropped;              /* records that did not read, or found no room */
} gzp_facs_t;

void gzp_facs_clear(gzp_facs_t *l);
/* Note one durable record. The index of the factory it changed (so the caller can send its event), -1 when it
 * changed no factory (another type, a lobby's terms alone, or a record that did not read: counted). */
int gzp_facs_note(gzp_facs_t *l, const gz_record_t *r);
/* The factory of a scope, or NULL (a scope that is not a factory yet). */
const gzp_fac_t *gzp_facs_find(const gzp_facs_t *l, const uint8_t scope[32]);
size_t gzp_facs_count(const gzp_facs_t *l);

/* What a call reads beside the ledger, all of it read only. */
typedef struct {
    const gz_node_t *node;         /* the funding engine's facts (node_read.h); NULL: none (all unknown) */
    /* The lobby's local id for a scope (7.3, saved by the node's API engine), or NULL. */
    const char *(*lobby_id)(void *ctx, const uint8_t scope[32]);
    void *lobby_ctx;
    uint32_t tip;                  /* the chain view's tip, 0 unknown (a fallback for the engine's) */
    int64_t now_s;
    uint32_t planning_feerate;     /* exit_cost's r (gzp_api_planning_feerate) */
} gzp_fac_ctx_t;

/* The factory's local id (7.3): "fac_" and the saved lobby id's own part (one lobby makes at most one
 * factory, and that id is random and saved), else "fac_" and 16 hex of a hash of the scope under a fixed
 * label (never the fingerprint itself). `out` holds GZ_LOCAL_ID_MAX + 1. */
void gzp_fac_id(const gzp_fac_ctx_t *x, const gzp_fac_t *f, char *out, size_t cap);
/* The factory of a local id: its own (fac_), or the id of the lobby it came from (lob_), which the exit and
 * close calls have used so far. NULL when none. */
const gzp_fac_t *gzp_facs_by_id(const gzp_facs_t *l, const gzp_fac_ctx_t *x, const char *id);

/* GET /api/v1/factories: 200, or 400 with *bad naming the query field (cursor, limit). */
int gzp_facs_page(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *cursor, int64_t limit,
                  const char **bad);
/* GET /api/v1/factories/{id} (16.1) and GET /api/v1/factories/{id}/dates (16.2): 1 and the object, 0 if no
 * factory has this id. */
int gzp_facs_one(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *id);
int gzp_facs_dates(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *id);

/* 16.1 `still_watched` of an abandoned factory: a member's, while its funding engine still follows it. */
int gzp_fac_still_watched(const gzp_fac_t *f);
/* 16.1's `state` now, as a word. */
const char *gzp_fac_state(const gzp_fac_ctx_t *x, const gzp_fac_t *f);
/* A digest of what the chain moves in the factory's object (state, confirmations, the tip): a change means its
 * event (10.2). */
uint64_t gzp_fac_chain_sig(const gzp_fac_ctx_t *x, const gzp_fac_t *f);

#endif

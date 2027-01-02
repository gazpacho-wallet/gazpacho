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
#include "gazpacho/api_backend.h"
#include "gazpacho/api_json.h"
#include "gazpacho/node.h"

/* What the ledger holds. Every factory the journal knows is held, live and past, for as long as memory gives:
 * the list grows with them (D-fact256-1), and a scope is found through an index, so a start costs the same for
 * each record however long the past is.
 *
 * WHEN A FACTORY STOPS BEING WATCHED: only when the watch duty really ends, and the node, not this list, says
 * when that is. Two things must both hold (the two re-checks of #426's fix round):
 *   (1) NO DUTY OF THE NODE. While the node holds a duty for the factory it is watched, whatever its records
 *       say: a breach recorded in a channel's table of breaches (channel.md 10.3b: penalties are sent until
 *       another spender of the channel output is final, or go on over the revoked outputs), a released incoming
 *       payment whose claim is still owed, an exit under way. These are the node's own answers
 *       (gz_node_duties, node_read.h: the holds of gz_node_il_holds and the channels' tables), handed here at
 *       every call that reads the list (gzp_facs_duties); nothing of them is worked out a second time here.
 *       It also names a channel whose output is spent while the exit core's own rule holds a duty on it
 *       (gz_xd_duty, exit_drain.h: a spend not buried, a revoked commitment, a spend not explained).
 *   (2) ITS `exit_ended` IS SAVED (journal.md 9.1; exit.md 6.8), AND:
 *       - with a value written when nothing of the factory is left that a channel's duty could be about, the
 *         record is enough: the close every signer signed, buried (6 `all_signed_close`); the funding void
 *         (14); the end date with every payout buried (10 `paid_at_end_date`, 11 `distribution_paid`); the
 *         member's path done or the host's timeout (1, 2); the host's own ends (4, 5);
 *       - with a value that says the CHANNEL OUTPUT WAS TAKEN (9 `forced_by_host`,
 *         12 `host_commitment_after_end`, 15 `mixed`, 13 `penalty_taken`, 7 `moved`, 8 `left_alone`), the
 *         record is NOT enough: the exit engine writes 9, 12 and 15 for ANY transaction that took the channel
 *         output and is B deep (3); it is told a txid, so a REVOKED commitment ends the factory there too.
 *         The watch then ends ONLY when the watch duty's own function, gz_xd_duty (#399), says the duty has
 *         ended for EVERY channel of the factory: the node asks it for each of the member's channels, with
 *         what the member's own penalty file and commitments say took the output and how deep, and hands the
 *         answer here (gzp_facs_chan_ended). Without that word (no channel, no node, the chain not yet heard
 *         this run) the factory stays watched;
 *       - 3 `unexplained_spend` and a value this build does not know never end a watch.
 * A breach recorded in a channel's table always means watched, its own penalties final or not: it leaves the
 * table only when another spender of the channel output is final (D-fact256-11).
 * Before any `exit_ended`, the funding engine's newest `funding_status` decides, as before (dead, failed,
 * dropped, funded not live, a host's abandoned: past). A later funding record of the same scope with ANOTHER
 * funding txid (a new attempt) is watched again.
 *
 * Two bounds remain, and neither lets a factory go unseen:
 *   - GZP_FAC_LOBBIES_MAX: the lobbies that are not factories yet (their terms alone, or a host's plan). When
 *     these are full the least recently touched one gives its place; it was never listed.
 *   - GZP_FAC_WATCHED_MAX: the watched factories that `?show=watched` lists and the pass at each new block
 *     follows. It bounds work, never what is held or counted: every factory keeps its place, and
 *     `factories_watched` counts them all. Above the bound the ones left out of that listing are the LEAST
 *     URGENT, by one rule (gzp_fac_due): a factory's next date is its funding deadline while it awaits its
 *     funding, else its end E; the latest dates are left out first, and of two with one date the OLDER; a date
 *     not known counts as the earliest. They stay in `?show=all` and by id. The count goes down when a watch
 *     ends, so the state clears by itself, and a start works it out again from the journal.
 * The ledger is INCOMPLETE, and says why (gzp_facs_incomplete), while: memory gave no place to a factory's
 * record (until the next start); a factory's record does not read (while the journal holds it); or more are
 * watched than the bound. Then the list and the status say so, and for the first two the status never answers
 * "nothing_to_watch" (local-api.md 11.2, 16.1; HH-23). */
#define GZP_FAC_LOBBIES_MAX 256
#define GZP_FAC_WATCHED_MAX 1024
#define GZP_FAC_DUTIES_MAX 64      /* the node's duties followed at once (it names at most GZ_NODE_DUTIES_MAX) */
#define GZP_FAC_PAGE 50
#define GZP_FAC_PAGE_MAX 200
#define GZP_FAC_REC_CLOSE_BASIS 0x0007002au   /* journal.md 9.1 close_basis (core/node's GZ_CL_REC_BASIS) */

typedef struct {
    int used;
    uint64_t seq;                  /* when this scope was first a factory (the list's order), 0 while not one */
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
    uint8_t ended;                 /* exit_ended's ended_how, one a watch can end by (0: none saved) */
    uint8_t duty;                  /* the node holds a duty for it now (gzp_facs_duties): watched whatever else */
    uint8_t chan_ended;            /* gz_xd_duty has ended the duty of every channel of it (gzp_facs_chan_ended) */
    /* the ledger's own links, each a place plus one (0: none) */
    uint32_t hnext;                /* the next place of this scope's bucket */
    uint32_t lprev, lnext;         /* a lobby's neighbours, least recently touched first */
    uint32_t wpos;                 /* its line among the watched ones */
    uint64_t shown_sig;            /* the program's: what its last factory event showed (gzp_api_factories_tip) */
} gzp_fac_t;

typedef struct {
    gzp_fac_t *f;                  /* the scopes, [0, n): a place is kept for good once it holds a factory */
    size_t n, cap;
    uint32_t *order;               /* the factories' places in the order each became one, [0, n_order) */
    size_t n_order;
    uint32_t *wl;                  /* the places of the watched factories, [0, watched), in no order */
    size_t watched;                /* factories the watch decision counts now (gzp_fac_watched) */
    uint32_t *bucket;              /* the index by scope: each a place plus one, chained by hnext */
    size_t n_bucket;               /* a power of two, 0 before the first place */
    uint64_t salt[2];              /* this run's own: a host chooses scopes, and must not choose buckets */
    uint32_t lru_first, lru_last;  /* the lobbies that are no factory yet, least recently touched first */
    size_t lobbies;                /* how many of them (at most GZP_FAC_LOBBIES_MAX) */
    uint64_t seq;
    uint64_t probes;               /* scopes compared by the index, in all: what finding costs, read by the test */
    uint64_t reindexed;            /* times a chain of the index did not end and the index was made again: 0 */
    uint32_t duty_at[GZP_FAC_DUTIES_MAX];   /* the places of the factories the node holds a duty for */
    size_t n_duty;
    uint32_t ended_at[GZP_FAC_DUTIES_MAX];  /* the places of those whose channels' duty has ended (gz_xd_duty) */
    size_t n_ended;
    size_t duty_unlisted;          /* duties the node named for a scope that is no factory of this list */
    int duty_unknown;              /* the node could not name every duty: none may be taken as ended */
    uint64_t dropped;              /* records that did not read and could make no factory */
    uint64_t unread;               /* records of a factory-making type that did not read: incomplete */
    uint64_t missed;               /* records of a factory that found no memory: incomplete until a start */
} gzp_facs_t;

/* Why the ledger is incomplete: the first that holds. */
typedef enum {
    GZP_FAC_COMPLETE = 0,
    GZP_FAC_NO_MEMORY,             /* "no_memory" */
    GZP_FAC_UNREAD_RECORD,         /* "unread_record" */
    GZP_FAC_WATCHED_BOUND          /* "watched_bound": more watched than `?show=watched` lists */
} gzp_fac_why_t;

void gzp_facs_clear(gzp_facs_t *l);
/* Note one durable record. The index of the factory it changed (so the caller can send its event), -1 when it
 * changed no factory (another type, a lobby's terms alone, or a record that did not read: counted). */
int gzp_facs_note(gzp_facs_t *l, const gz_record_t *r);
/* The factory of a scope, or NULL (a scope that is not a factory yet). */
const gzp_fac_t *gzp_facs_find(const gzp_facs_t *l, const uint8_t scope[32]);
size_t gzp_facs_count(const gzp_facs_t *l);
/* 1 when every place is in the chain of its own scope's bucket exactly once and every chain ends (the tests). */
int gzp_facs_index_ok(const gzp_facs_t *l);
/* The node's duties now, by scope (gz_node_duties): each factory named is watched from this call until a call
 * that no longer names it; `unknown` when the node could not name them all. A scope that is no factory here is
 * counted (duty_unlisted). Returns how many factories this call made watched or no longer watched; `changed`
 * (may be NULL) takes their places, the first `cap` of them. The caller makes this call before it reads the
 * list (program/api.c). */
size_t gzp_facs_duties(gzp_facs_t *l, const uint8_t (*scopes)[32], size_t n, int unknown, int *changed, size_t cap);
/* The factories for which the node says gz_xd_duty has ended the watch duty of every channel (gz_node_duties'
 * `ended`), by scope: the word holds from this call until a call that no longer gives it. It ends the watch
 * only of a factory whose exit_ended says the channel output was taken and for which no duty is named. Returns
 * and fills `changed` as gzp_facs_duties does. */
size_t gzp_facs_chan_ended(gzp_facs_t *l, const uint8_t (*scopes)[32], size_t n, int *changed, size_t cap);
/* 11.2's watch decision for one factory: watched while the node holds a duty for it; else not watched once its
 * exit_ended is saved and, where it says the channel output was taken, gz_xd_duty has ended the duty of every
 * channel (above); before that, from
 * its newest funding_status: every factory not dead and not given up is watched, a member's abandoned one while
 * its funding engine still follows it. The same rule as 16.1's `state` (awaiting_funding, live,
 * funding_reorganised, abandoned with still_watched; never ended or dead). */
int gzp_fac_watched(const gzp_fac_t *f);
/* How many factories are watched now. Kept as the records come, so the status call does not walk the past. */
size_t gzp_facs_watched(const gzp_facs_t *l);
/* Why the ledger is incomplete now (gzp_fac_why_t), 0 when it is not. Worked out from what is held at each
 * call: nothing of it is saved, so a start gives it again from the journal. */
int gzp_facs_incomplete(const gzp_facs_t *l);
const char *gzp_fac_why_name(int why);
/* The watched factories the watched listing leaves out: the count above GZP_FAC_WATCHED_MAX, else 0. */
size_t gzp_facs_left_out(const gzp_facs_t *l);
/* The urgency rule. A factory's next date from its records alone: the funding deadline while it awaits its
 * funding, else E; 0 when not known. */
uint32_t gzp_fac_due(const gzp_fac_t *f);
/* The line between the watched factories listed and those left out: `on` 0 when none is left out (or no
 * memory to work it out: then all are listed, which shows more, never less). */
typedef struct { int on; uint32_t due; uint64_t seq; } gzp_fac_cut_t;
void gzp_facs_cut(const gzp_facs_t *l, gzp_fac_cut_t *c);
/* 1 when f is watched and on the listed side of the line. */
int gzp_fac_listed(const gzp_fac_t *f, const gzp_fac_cut_t *c);
/* 11.2's watching facts of an unlocked wallet, as the status call gives them: the count (every watched factory,
 * those left out of the listing too), whether the ledger is incomplete, and has_something_to_watch raised
 * (never lowered) when either says so, or when the node holds a duty this list has no factory for. */
void gzp_facs_status(const gzp_facs_t *l, gz_api_status_facts *f);

/* What a call reads beside the ledger, all of it read only. */
typedef struct {
    const gz_node_t *node;         /* the funding engine's facts (node_read.h); NULL: none (all unknown) */
    /* The lobby's local id for a scope (7.3, saved by the node's API engine), or NULL. */
    const char *(*lobby_id)(void *ctx, const uint8_t scope[32]);
    int64_t (*reserve)(void *ctx, const uint8_t scope[32]);   /* gzp_api_lobby_reserve, with lobby_ctx */
#ifdef GZ_SOLO_TEST_BUILD
#ifndef GZ_SOLO_COPY_NOT_A_RELEASE
#error "the solo tree's switch outside the test builds' own copies"
#endif
    /* gazpacho-test-solo alone (SOLO-SWITCHES.md row 45): the form of a factory's own tree as the node saved it
     * (gz_node_factory_form, with lobby_ctx), 0 when it is not known */
    uint8_t (*form)(void *ctx, const uint8_t scope[32], const uint8_t txid[32]);
#endif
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

/* GET /api/v1/factories: 200, or 400 with *bad naming the query field (cursor, limit, show). `show`: NULL or
 * "all" (every factory), "watched" (those gzp_fac_watched counts; above the bound the GZP_FAC_WATCHED_MAX most urgent, the page then
 * carrying `left_out`). An incomplete ledger: `incomplete` true and `incomplete_cause`. */
int gzp_facs_page(const gzp_facs_t *l, const gzp_fac_ctx_t *x, gz_jw *w, const char *cursor, int64_t limit,
                  const char *show, const char **bad);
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

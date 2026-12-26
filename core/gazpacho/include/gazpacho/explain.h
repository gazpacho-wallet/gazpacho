/* The core's step explanation (docs/notes/diag-explain.md, DG-2; spec/rules.md).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Each engine names, for every decision it makes in a step, the rule behind
 * it: why an action is in the list (`acted`), why an input was refused,
 * dropped or ignored, why it waits, which gate it passed and how a state
 * moved. The records are plain numbers in a SIDE LIST beside the action list
 * (gz_action_list_t.explain), set by the program only while the diagnostic
 * mode is on and NULL while it is off. Nothing here is ever an input: no
 * engine reads a record, and no helper returns a verdict (rules.h).
 *
 * THE RULE OF THE SIDE LIST (DG-R1, DG-R7). An explanation never changes a
 * decision and never fails a step:
 *   - with `explain` NULL every function below does nothing and returns;
 *   - a full side list counts `dropped` and returns;
 *   - the side list is separate from the action arena, so a record never
 *     takes the room an action needs.
 *
 * NEVER A SECRET (DG-R3, DG-R4). A record holds a rule number, a verdict, an
 * area, a scope the program maps to a local id and never writes, at most one
 * txid or outpoint, an item number and at most four numbers whose kinds
 * spec/rules.md declares per rule. There is no byte-string field.
 *
 * VISITS (diag-explain.md 6.3 item 1). An engine calls gz_x_visit wherever it
 * evaluates one scope or one item. It sets the side list's current scope and
 * item, which the records made after it (an action's `acted` included) take
 * unless they name their own; in a test build (`visits` set) it also appends
 * the point to the visit list, and gz_x_check then requires at least one
 * record for every visited point of an explained area. */
#ifndef GAZPACHO_EXPLAIN_H
#define GAZPACHO_EXPLAIN_H

#include "gazpacho/types.h"

#include <stddef.h>
#include <stdint.h>

/* Verdicts (diag-explain.md 3.2). The numbers are the trace's enumeration
 * (program/diag_rules.c names them) and are never reused. */
typedef enum {
    GZ_V_ACTED = 1,    /* this rule is why action `action` is in the list */
    GZ_V_REFUSED = 2,  /* an input turned away */
    GZ_V_DROPPED = 3,  /* an input counted and dropped */
    GZ_V_IGNORED = 4,  /* an input that changes nothing by design */
    GZ_V_WAITED = 5,   /* not yet */
    GZ_V_PASSED = 6,   /* a gate ran its checks and all passed; args[0] = how many ran */
    GZ_V_STATE = 7     /* a scope's state moved; args[0] before, args[1] after */
} gz_verdict_t;
#define GZ_V_MAX 7

/* scope_kind */
#define GZ_X_SCOPE_NONE    0u
#define GZ_X_SCOPE_LOBBY   1u
#define GZ_X_SCOPE_FACTORY 2u   /* a factory or creation round (fingerprint, round scope) */
#define GZ_X_SCOPE_CHANNEL 3u
/* subject_kind */
#define GZ_X_SUBJECT_NONE     0u
#define GZ_X_SUBJECT_TXID     1u
#define GZ_X_SUBJECT_OUTPOINT 2u

/* One explanation. Plain numbers; no pointer, no byte string. */
typedef struct {
    uint16_t rule;          /* gz_rule_t; GZ_RULE_NONE only for a label missing in a release build */
    uint8_t verdict;        /* gz_verdict_t */
    uint8_t n_args;         /* as the rule declares, 0..4 */
    uint16_t area;          /* the deciding engine's journal area (rules.h, per rule) */
    uint16_t action;        /* 1 + the action's index in the list, or 0 */
    uint8_t scope_kind;     /* GZ_X_SCOPE_* */
    uint8_t subject_kind;   /* GZ_X_SUBJECT_* */
    uint8_t scope[32];      /* mapped by the program to a local id; never written */
    uint16_t at_area;       /* the decision point's area when it was made (6.3 item 2); in the
                               layout's padding, so the record stays 120 bytes */
    gz_outpoint_t subject; /* txid in hashing order; vout unused for a txid */
    uint32_t item;          /* the item within the scope (an exit step, an output, a seat); 0 none */
    uint64_t args[4];
} gz_explain_t;
/* 120 bytes on LP64 (diag-explain.md 3.1, 7): 512 records are 60 KiB. */
_Static_assert(sizeof(gz_explain_t) <= 120, "gz_explain_t grew");

/* One visited decision point (test builds). */
typedef struct {
    uint16_t area;
    uint8_t scope_kind;
    uint8_t scope[32];
    uint32_t item;
} gz_x_visit_t;

/* The side list: caller-provided records, like the action list's slots. */
typedef struct gz_explain_list {
    gz_explain_t *recs;
    size_t cap;
    size_t count;
    uint64_t dropped;       /* records that did not fit (6.6): never fails the step */
    /* The current decision point (set by gz_x_visit). */
    uint16_t cur_area;
    uint8_t cur_scope_kind;
    uint8_t cur_scope[32];
    uint32_t cur_item;
    /* Test builds: the visit list (NULL in a release build). */
    gz_x_visit_t *visits;
    size_t visit_cap;
    size_t n_visits;
    uint64_t visits_dropped;
} gz_explain_list_t;

/* Make `x` an empty side list over recs[0..cap) and, in a test build,
 * visits[0..visit_cap) (NULL and 0 otherwise). */
void gz_explain_list_init(gz_explain_list_t *x, gz_explain_t *recs, size_t cap, gz_x_visit_t *visits,
                          size_t visit_cap);
/* Empty it (gz_action_list_reset does this for the list's side list). */
void gz_explain_list_reset(gz_explain_list_t *x);

struct gz_action_list;

/* Record one decision. `scope` may be NULL (then the current visit's scope
 * and item are taken, `item` ignored); `subject` may be NULL. `n_args` values
 * from `args`. Does nothing with `out` or its side list NULL. Never fails. */
void gz_x_record(struct gz_action_list *out, uint16_t rule, uint8_t verdict, uint16_t area, uint8_t scope_kind,
                 const uint8_t *scope, uint32_t item, uint8_t subject_kind, const gz_outpoint_t *subject,
                 uint8_t n_args, const uint64_t *args);

/* The decision point the next records are about. Release builds keep only the
 * current point; test builds also append it to the visit list. */
void gz_x_visit(struct gz_action_list *out, uint16_t area, uint8_t scope_kind, const uint8_t *scope, uint32_t item);

/* Called by gz_action_list_add after an action was added at index `index`:
 * the `acted` record (6.1), with the current decision point. */
void gz_x_acted(struct gz_action_list *out, size_t index, uint16_t rule);

/* Actions moved. gz_x_moved: every record naming action index `from`
 * (0-based) now names `to` (gz_action_list_merge_saves). gz_x_removed: the
 * action at `index` left the list and every later one moved down by one (the
 * composite's drops): its `acted` record becomes `dropped`, with `drop_rule`
 * when that is not 0, and names no action. */
void gz_x_moved(struct gz_action_list *out, size_t from, size_t to);
void gz_x_removed(struct gz_action_list *out, size_t index, uint16_t drop_rule);

/* The test-build invariants of diag-explain.md 6.3 over one step's records,
 * for the areas in `explained` (n_explained of them) and the actions
 * [from, count) of `out`. Returns 0 if they hold (or the side list is not
 * set), else the number of the first invariant that failed:
 *   5 a record or a visit dropped;
 *   1 a visited point of an explained area with no record of its own;
 *   2 an action with no `acted` record, or one added at a decision point of
 *     an explained area with GZ_RULE_NONE, the legacy label or an unknown rule;
 *   4 a gate's `passed` with `ran` not its registered count (any area);
 *   6 an `acted` row behind a gate with no `passed` of that gate (ran equal
 *     to registered) in the same step and scope (any area).
 * Invariant 3 (state changes against the view) is the composite's. */
int gz_x_check(const struct gz_action_list *out, size_t from, const uint16_t *explained, size_t n_explained);

#endif

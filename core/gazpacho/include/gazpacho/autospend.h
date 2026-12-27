/* Automatic pre-signed spends: the register of labelled exceptions
 * (spec/safety-rule.md 3b; owner ruling 9 of 2026-12-21/22, DECIDED: automatic
 * pre-signed spends are a labelled exception to owner decision 3, each family
 * registered; docs/design-2026-12/PRESIGN-MAP.md 1.2a lists the families).
 *
 * This header is the one source of truth in code. ctest ax_register reads
 * GZ_AX_FAMILIES below, the table of safety-rule.md 3b and the map's automatic
 * set, and fails when any two differ (tools/check-ax-register.py).
 *
 * An automatic pre-signed spend is a pre-signed transaction, or a series of
 * them at rising fees, that a tower, the locked watcher, the wallet or a
 * counterparty can broadcast without the person's action at that moment
 * (safety-rule.md 3b). Every one belongs to exactly one family. A family is
 *   GZ_AX_ST_IN_CODE   signed (or, for the anchor-only child, prebuilt) by
 *                      code on main today, behind the locks that hold today;
 *   GZ_AX_ST_PLANNED   registered so that its label is known, with no code
 *                      path: it is refused like an unknown label.
 *
 * Two checks, both fail-closed:
 *   - GZ_AX_LABEL(NAME), at every place that creates, signs or journals a
 *     family: a compile-time assertion that NAME is a family of the register
 *     with GZ_AX_ST_IN_CODE. An unknown name does not compile; a planned one
 *     fails the assertion. ax_register also checks that each family in code
 *     carries its label in the files 3b names.
 *   - gz_ax_admit(label), at every entry point where a label arrives as data
 *     or a family is signed or handed on (the signer, the channel watch
 *     engine, the journal's replay): GZ_AX_OK only for a registered family in
 *     code; GZ_AX_E_UNREGISTERED for a label the register does not hold;
 *     GZ_AX_E_PLANNED for one it holds with no code path.
 *     At a signing site the family is a constant of the code and this table is
 *     compiled in, so in a product build no admit there can refuse: it is not a
 *     run-time policy. Which families have an admit before their signature
 *     (AX-1, AX-2, AX-9, AX-17, AX-21), which have none and are always allowed
 *     by construction (AX-11, and AX-8 and AX-5 at the round), and the content
 *     checks that in fact stand before each signature, are the table of
 *     safety-rule.md 3b.2 (specification text with a test per family; no
 *     tool checks its order).
 *     Whether these should become run-time policy is the owner's (D-axfix-3).
 *
 * Built on tentative owner decisions (2026-12-07) and ruling 9; to be
 * compared with the owner's final answers. Pure data and lookups: no state,
 * no I/O, freestanding C11 like the rest of core/gazpacho. */
#ifndef GAZPACHO_AUTOSPEND_H
#define GAZPACHO_AUTOSPEND_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_AX_ST_IN_CODE 1
#define GZ_AX_ST_PLANNED 2

/* X(label, NAME, state, map rows): one row per family of safety-rule.md 3b,
 * in its order. The label is the family's number AX-<label>, carried in the
 * journal (the S3 record's field 11, spec/journal.md 9.2) and never reused;
 * 0 is no label.
 * Labels 1 to 7 are the ids the release-gates spec pass (#376, draft) gave
 * the same families. "map rows" are the rows of PRESIGN-MAP.md 1.1. */
#define GZ_AX_FAMILIES(X)                                                    \
    X(1, PENALTY, GZ_AX_ST_IN_CODE, "12")                                    \
    X(2, CLAIM, GZ_AX_ST_IN_CODE, "14")                                      \
    X(3, BACKED, GZ_AX_ST_PLANNED, "15")                                     \
    X(4, COIN, GZ_AX_ST_PLANNED, "16")                                       \
    X(5, PAYOUT, GZ_AX_ST_IN_CODE, "3 5")                                    \
    X(6, COVER, GZ_AX_ST_PLANNED, "18")                                      \
    X(7, LATE, GZ_AX_ST_PLANNED, "20")                                       \
    X(8, TREE, GZ_AX_ST_IN_CODE, "1")                                        \
    X(9, DISTRIBUTION, GZ_AX_ST_IN_CODE, "2")                                \
    X(10, ANCHOR_CHILD, GZ_AX_ST_IN_CODE, "6")                               \
    X(11, HOST_COMMIT, GZ_AX_ST_IN_CODE, "7")                                \
    X(12, HOOKED_TWIN, GZ_AX_ST_PLANNED, "17")                               \
    X(13, TOWER_CHILD, GZ_AX_ST_PLANNED, "23")                               \
    X(14, SALE_STEP, GZ_AX_ST_PLANNED, "27")                                 \
    X(15, POISON, GZ_AX_ST_PLANNED, "28")                                    \
    X(16, HOST_SWEEP, GZ_AX_ST_PLANNED, "30")                                \
    X(17, HOST_HTLC, GZ_AX_ST_IN_CODE, "9 10")                               \
    X(18, TIMED_VERSION, GZ_AX_ST_PLANNED, "4")                              \
    X(19, RENEWAL, GZ_AX_ST_PLANNED, "21")                                   \
    X(20, DESTROY_TIMEOUT, GZ_AX_ST_PLANNED, "22")                           \
    X(21, HELD_CLOSE, GZ_AX_ST_IN_CODE, "29")

#define GZ_AX_ENUM_(n, NAME, st, rows) GZ_AX_##NAME = n,
enum { GZ_AX_NONE = 0, GZ_AX_FAMILIES(GZ_AX_ENUM_) GZ_AX_END_ };
#undef GZ_AX_ENUM_

#define GZ_AX_IN_CODE_(n, NAME, st, rows) GZ_AX_IN_CODE_##NAME = ((st) == GZ_AX_ST_IN_CODE),
enum { GZ_AX_FAMILIES(GZ_AX_IN_CODE_) GZ_AX_IN_CODE_END_ };
#undef GZ_AX_IN_CODE_

/* The label at a place that creates, signs or journals family NAME. */
#define GZ_AX_LABEL(NAME)                                                    \
    _Static_assert(GZ_AX_IN_CODE_##NAME,                                     \
                   "GZ_AX_" #NAME ": not an automatic family in code (spec/safety-rule.md 3b)")

typedef enum {
    GZ_AX_OK = 0,
    GZ_AX_E_UNREGISTERED, /* a label the register does not hold (0 included) */
    GZ_AX_E_PLANNED       /* a registered family with no code path: refused until it is in code */
} gz_ax_err_t;

typedef struct {
    uint16_t label;       /* AX-<label> */
    const char *name;     /* "PENALTY", ... */
    int state;            /* GZ_AX_ST_* */
    const char *map_rows; /* rows of PRESIGN-MAP.md 1.1, space-separated */
} gz_ax_family_t;

/* The register, in label order; *n receives its length. */
const gz_ax_family_t *gz_ax_families(size_t *n);

/* The family with `label`, or NULL when the register does not hold it. */
const gz_ax_family_t *gz_ax_family(uint32_t label);

/* Whether family `label` may be created, signed, journaled or acted on. */
gz_ax_err_t gz_ax_admit(uint32_t label);

#ifdef __cplusplus
}
#endif

#endif

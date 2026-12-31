/* T_dl, the height the host's recovery judges its dates by (spec/exit.md 4.6; docs/design-2026-12/HOST-RECOVERY.md
 * 4.1), from the counted tip and the clock:
 *
 *     T_dl = max(T_view, T_a + floor((now - t_a) / BLOCK_FAST_S))
 *
 * WHAT GOES IN. The tip the program's chain view counts (two operators agree, or the host's own node; its header's hash
 * and proof of work checked), the time in that header, and the wall clock. Never one server's word, and never a tip a
 * member sent.
 *
 * WHAT COMES OUT. 0 (not known: nothing is decided), or a height with three properties the engine relies on
 * (exit_hostrec.h, t_dl):
 *   1. IT IS NOT LOW. The highest counted tip and when it was seen are SAVED (gz_tdl_encode) and do not go back over a
 *      restart. After a start or a wake it is 0 until the view has reached that tip again, or GRACE_S has passed; then
 *      the clock speaks, early and never late. A view that is still catching up (its newest header is old) is not taken
 *      for the tip.
 *   2. IT DOES NOT SWING. A tip lower than the saved one moves nothing until it has stood for a day; one ahead of
 *      the clock's own pace (and 12 blocks) moves nothing until it has stood for GRACE_S. A source that says a high and a
 *      true height in turn gains no more than the clock alone would give.
 *   3. ONE WRONG WORD IS NOT KEPT FOR EVER. What stood and was wrong is replaced in the same way, after a day.
 *
 * A wrong clock: one set back adds nothing (T_dl is the view); one set forward makes T_dl too high until a day of blocks
 * has shown every header the same time behind it (`skew`). The clock alone never says a last start has passed:
 * gz_tdl_cap.
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. */
#ifndef GAZPACHO_EXIT_TDL_H
#define GAZPACHO_EXIT_TDL_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t block_fast_s;   /* BLOCK_FAST_S (exit.md 4.1): the clock's blocks */
    uint32_t grace_s;        /* GRACE_S: after a start or a wake the clock alone moves nothing for so long */
    uint32_t wake_s;         /* not asked for so long: the machine slept */
    uint32_t stale_s;        /* a tip whose header is older is not the chain's tip */
    uint32_t stand_s;        /* a lower tip, or old headers, believed after so long */
    uint32_t leap_s;         /* a tip further ahead than one block per leap_s, */
    uint32_t leap_blocks;    /* ... and this many more, is doubted (for grace_s); leap_s 0: never (regtest) */
} gz_tdl_rules_t;

typedef struct {
    /* saved */
    uint32_t tip;            /* T_a, the highest counted tip; 0: none yet */
    uint64_t seen;           /* t_a, seconds */
    uint64_t skew;           /* how far behind the clock headers are known to be: a clock set forward */
    /* this run */
    uint8_t dirty;           /* the saved part changed */
    uint8_t reached;         /* the view has reached the saved tip since the start or the wake */
    uint8_t doubt;           /* a tip not believed yet: gz_tdl_doubt_t */
    uint32_t d_tip, d_time;
    uint32_t ahead;          /* of leap_blocks, how many are left */
    uint64_t at;             /* when `tip` was believed: a leap's time counts from it, not from a header's word */
    uint64_t d_since, run, last;
} gz_tdl_t;

typedef enum { GZ_TDL_SURE = 0, GZ_TDL_AHEAD, GZ_TDL_BELOW, GZ_TDL_OLD } gz_tdl_doubt_t;

void gz_tdl_rules(gz_tdl_rules_t *r);        /* signet's and testnet's */
void gz_tdl_init(gz_tdl_t *t, uint64_t now);

/* The view's counted tip, and the time in its header (0: not given, taken as old). */
void gz_tdl_tip(gz_tdl_t *t, const gz_tdl_rules_t *r, uint32_t tip, uint32_t header_time, uint64_t now);

/* T_dl now, or 0. To be asked at every tip and at least every r->wake_s / 2. */
uint32_t gz_tdl_now(gz_tdl_t *t, const gz_tdl_rules_t *r, uint64_t now);

/* The highest tip counted and believed: what the clock added is not in it. */
uint32_t gz_tdl_view(const gz_tdl_t *t);

/* `t_dl`, held at `last` (the earliest last start of a member not started) while only the clock is past it: then what
 * can start starts now, early, and no start is called missed. last 0: nothing to hold. */
uint32_t gz_tdl_cap(const gz_tdl_t *t, uint32_t t_dl, uint32_t last);

/* The saved part: 20 bytes. Decoding begins a new run at `now`; 0 for another length, or for one that says nothing. */
#define GZ_TDL_LEN 20u
void gz_tdl_encode(const gz_tdl_t *t, uint8_t out[GZ_TDL_LEN]);
int gz_tdl_decode(gz_tdl_t *t, const uint8_t *b, size_t len, uint64_t now);

#endif

/* The idle lock and the lock moment (spec/local-api.md 4.10, B0-4 and
 * B0-13; IL-1 to IL-9). Built on tentative owner decisions (2026-12-07); to
 * be compared with the owner's final answers.
 *
 * One controller per program. It owns the timer (IL-2, IL-3), the due state
 * and the fixed sequence of IL-5 for both locks: freeze, check the holds,
 * fail back what is not released, then drop or wait. It holds no key and
 * does no I/O: the clock is given to every call (the program reads a clock
 * that counts sleep, CLOCK_BOOTTIME, IL-3), and the freeze, the holds and
 * the engine's next step are a port. Every call runs on the program's one
 * loop thread, which is also the channel engine's serialisation, so a call
 * that answers GZ_IL_DROP has checked the holds in the same turn of the loop
 * in which the program then stops the node: nothing can release a secret
 * between that check and the drop (IL-5, IL-D10).
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_IDLE_LOCK_H
#define GAZPACHO_IDLE_LOCK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* IL-9 */
#define GZ_IL_DEFAULT_S 900u          /* N's default, OD-30's fallback (IL-D1) */
#define GZ_IL_PREFREEZE_MS 60000      /* PREFREEZE_S (exit.md 6.3 step 1) */
#define GZ_IL_FIRE_MS 5000            /* IL-5 starts within 5 s of N or of the last hold's end */
#define GZ_IL_CHECK_MS 1000           /* the program checks at least once a second */
#define GZ_IL_MAX_ITEMS 32u          /* every incoming payment (24), chain_in_doubt, exits, breaches; B10's cap */
#define GZ_IL_MAX_LOBBIES 8u

/* ---- the setting (IL-2) ---- */

enum {
    GZ_IL_SET_OK = 0,
    GZ_IL_SET_BAD_VALUE,              /* 400 bad_value: not 300, 900, 3600, or null off a test network */
    GZ_IL_SET_FRESH,                  /* 403 fresh_sign_in_needed: longer, or null, without a fresh sign-in */
    GZ_IL_SET_MISMATCH                /* 409 confirm_mismatch: the echo is missing or not the new value */
};

/* `after_s` 0 is null (never). Longer than `current_s`, or null, is kind B
 * (4.8): a fresh sign-in and the echo `confirm_wallet_lock_after_idle_s`
 * equal to the new value (`echo_null` for null). Shorter needs nothing. */
int gz_il_setting_check(uint32_t after_s, uint32_t current_s, int test_network, int fresh, int have_echo,
                        uint32_t echo_s, int echo_null);

/* ---- what holds it (IL-4) ---- */

enum {                                /* IL-6's order of waiting_for */
    GZ_IL_K_PAYMENT_CLAIM = 1,        /* H3 (a) */
    GZ_IL_K_EXIT_STEP,                /* H3 (b) */
    GZ_IL_K_FEE_SHORT,                /* H3 (c) */
    GZ_IL_K_CHAIN_IN_DOUBT,           /* fail closed (IL-D12) */
    GZ_IL_K_SIGNING_ROUND,            /* H1 */
    GZ_IL_K_HOSTING                   /* H2 */
};

typedef struct {
    uint8_t kind;                     /* GZ_IL_K_* (H3 kinds and chain_in_doubt) */
    uint32_t ch;                      /* the channel slot (payment_claim) */
    uint64_t id;                      /* the channel payment id (payment_claim) */
    uint64_t amount_sat;
    uint32_t deadline;                /* the deadline height; 0 none */
    uint32_t h;                       /* payment_claim: the payment's expiry (B10) */
    uint8_t hash[32];                 /* payment_claim: the payment hash (names it; never shown locked) */
} gz_il_item_t;

typedef struct {
    uint32_t n_items;                 /* H3 items and chain_in_doubt, in IL-6's order */
    gz_il_item_t items[GZ_IL_MAX_ITEMS];
    uint32_t n_round;                 /* H1: lobbies whose round holds it */
    uint8_t round[GZ_IL_MAX_LOBBIES][32];
    uint32_t n_host_open;             /* H2: Open hosted lobbies */
    uint8_t host_open[GZ_IL_MAX_LOBBIES][32];
    uint32_t n_host_duty;             /* H2: hosted factories with a dated duty */
} gz_il_holds_t;

int gz_il_holds_any(const gz_il_holds_t *h);
/* The H3 items (and chain_in_doubt) only. */
int gz_il_holds_h3(const gz_il_holds_t *h);
int gz_il_holds_h2(const gz_il_holds_t *h);
/* The earliest deadline of the H3 items, 0 none; their amounts' sum. */
uint32_t gz_il_earliest(const gz_il_holds_t *h);
uint64_t gz_il_amount(const gz_il_holds_t *h);

/* ---- the port ---- */

typedef struct {
    void *ctx;
    /* IL-5 step 1: the freeze on (1) or off (0), under the engine's
     * serialisation: no new release, no new outgoing payment, no new
     * ready-check answer, and every incoming payment whose secret is not
     * released failed back once committed (step 3) */
    void (*freeze)(void *ctx, int on);
    /* IL-4: the holds now, from the confirmed state */
    void (*holds)(void *ctx, gz_il_holds_t *out);
    /* IL-5 step 3: the incoming payments whose secret is not released and
     * whose fail-back the host has not taken yet */
    uint32_t (*unreleased)(void *ctx);
    /* run the engine's own step once, so that the freeze's fail-backs go
     * out now (a tick); may be NULL */
    void (*kick)(void *ctx);
} gz_il_port_t;

/* ---- the controller ---- */

enum {
    GZ_IL_S_OFF = 0,                  /* N is null: no timer (or the wallet is locked) */
    GZ_IL_S_COUNTING,
    GZ_IL_S_FAILING_BACK,             /* due, frozen, step 3's wait (at most PREFREEZE_S) */
    GZ_IL_S_WAITING                   /* due and held (IL-6 `waiting`) */
};

typedef struct {
    uint32_t after_s;                 /* N, s; 0 null */
    uint32_t div;                     /* --test-idle-lock-div: every duration divided (IL-2); 1 otherwise */
    int unlocked;                     /* the timer runs only while unlocked */
    int state;                        /* GZ_IL_S_* */
    int64_t last_use_ms;              /* the clock of the calls (counts sleep) */
    int frozen;
    int64_t frozen_at_ms;
    int sessions_ended;               /* the browser sessions ended for this wait (IL-5 step 5) */
    int manual;                       /* a manual lock waits for its round (IL-5, "The manual lock") */
    int faults;                       /* step 4's guard found a change (logged; never a drop) */
    int host_wait;                    /* H2's wait: no freeze */
    int64_t hold_end_ms;              /* when the last hold ended (the 5 s bound) */
    gz_il_holds_t last;               /* the holds at the last check */
} gz_il_t;

/* What the program does after a call. */
enum {
    GZ_IL_NONE = 0,
    GZ_IL_END_SESSIONS,               /* the wait began: end every browser session, reason idle_lock_waiting */
    GZ_IL_DROP,                       /* lock now (the drop of storage 8.1): nothing holds, checked this turn */
    GZ_IL_LOCK_NOT_DONE,              /* a manual lock found an H3 item nobody confirmed after its wait */
    GZ_IL_REFUSE_HOSTING,             /* manual: 409 hosting_lobby_open, the freeze lifted */
    GZ_IL_REFUSE_DEADLINE,            /* manual: 409 deadline_pending_unwatched, the freeze lifted (IL-7, IL-D14) */
    GZ_IL_HELD_FOR_SIGNING,           /* manual: 202 held_for_signing, frozen, waiting for the round */
    GZ_IL_REFUSE_HOST_DUTY            /* manual: 409 hosting_duty_pending, the freeze lifted (D-235-1) */
};

void gz_il_init(gz_il_t *il, uint32_t after_s, uint32_t div);
/* The wallet was unlocked at `now` (a right passphrase: use, IL-3), or
 * locked (the timer stops; nothing is frozen any more: the engine stopped). */
void gz_il_unlocked(gz_il_t *il, int64_t now_ms);
void gz_il_locked(gz_il_t *il);
/* N changed (IL-2): the due time is the last use plus the new N. */
void gz_il_set_after(gz_il_t *il, uint32_t after_s);
/* Use (IL-3): the timer restarts from `now`, the due state ends and the
 * freeze lifts. The end of a hold is not use. */
void gz_il_use(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port);
/* The time from which the lock is due (IL-6 `due_at`, on the calls' clock);
 * INT64_MAX while off. */
int64_t gz_il_due_ms(const gz_il_t *il);
/* N and the other durations of this section after the test divisor (ms). */
int64_t gz_il_scaled_ms(const gz_il_t *il, int64_t ms);
/* The time of the next check the program owes (for its poll timeout). */
int64_t gz_il_next_ms(const gz_il_t *il, int64_t now_ms);
/* The idle lock's check, at least once a second and after every event that
 * may end a hold. Runs IL-5 when the lock is due. */
int gz_il_check(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port);
/* The manual lock (IL-5 "The manual lock", IL-7, before Q11): step 1 at the
 * request, then step 2; a refusal lifts the freeze. `out` (may be NULL) gets
 * the holds the answer names. GZ_IL_DROP, GZ_IL_HELD_FOR_SIGNING,
 * GZ_IL_REFUSE_HOSTING or GZ_IL_REFUSE_DEADLINE. A GZ_IL_NONE means step 3's
 * fail-back is under way: gz_il_check then answers GZ_IL_DROP (or
 * GZ_IL_LOCK_NOT_DONE). */
int gz_il_manual(gz_il_t *il, int64_t now_ms, const gz_il_port_t *port, gz_il_holds_t *out);
/* The program's last guard before the drop found a hold (a fault, revlbb
 * L1): a manual lock is not done (its freeze lifts, back to counting, `h`
 * kept as the reason); the idle lock waits, frozen, and runs again from
 * step 2. Returns GZ_IL_LOCK_NOT_DONE for a manual lock, GZ_IL_NONE
 * otherwise. */
int gz_il_drop_fault(gz_il_t *il, int manual, int64_t now_ms, const gz_il_port_t *port, const gz_il_holds_t *h);

/* IL-6 `state`: "off", "counting" or "waiting" (step 3's wait is shown as
 * waiting only once something holds; before, counting) */
const char *gz_il_state_name(const gz_il_t *il);

#ifdef __cplusplus
}
#endif

#endif

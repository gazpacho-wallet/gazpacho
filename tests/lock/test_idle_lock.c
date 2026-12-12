/* The idle lock's controller (spec/local-api.md 4.10; B0-4, B0-13) with a
 * scripted port: the setting's check (IL-2, T-B0-5 item 5's unit part), the
 * timer and what restarts it (IL-3), sleep (T-B0-5 item 6), each hold alone
 * (IL-4), the lock moment's order and its guard (IL-5), and the manual
 * lock's refusals (IL-7). Outcomes asserted: whether the keys drop, when,
 * the freeze's state, and the items and amounts reported. The payment race
 * with the real engines is tests/payment/test_payment_lock.c. Built on
 * tentative owner decisions (2026-12-07). */
#include "gazpacho/idle_lock.h"
#include "../check.h"

#include <string.h>

typedef struct {
    int frozen, freezes, thaws, kicks;
    gz_il_holds_t h;          /* what holds() answers */
    uint32_t unreleased;
    int holds_calls;
    int inject_at;            /* holds() call number from which `late` is answered (a fault) */
    gz_il_holds_t late;
} fake_t;

static void f_freeze(void *c, int on)
{
    fake_t *f = c;
    f->frozen = on;
    if (on) f->freezes++;
    else f->thaws++;
}
static void f_holds(void *c, gz_il_holds_t *out)
{
    fake_t *f = c;
    f->holds_calls++;
    *out = f->inject_at && f->holds_calls >= f->inject_at ? f->late : f->h;
}
static uint32_t f_unreleased(void *c) { return ((fake_t *)c)->unreleased; }
static void f_kick(void *c) { ((fake_t *)c)->kicks++; }

static fake_t F;
static gz_il_port_t P = {&F, f_freeze, f_holds, f_unreleased, f_kick};

static void reset(void) { memset(&F, 0, sizeof F); }

static void claim(gz_il_holds_t *h, uint64_t amount, uint32_t deadline)
{
    gz_il_item_t *it = &h->items[h->n_items++];
    memset(it, 0, sizeof *it);
    it->kind = GZ_IL_K_PAYMENT_CLAIM;
    it->amount_sat = amount;
    it->deadline = deadline;
}

/* ---- IL-2: the setting ---- */
static void setting(void)
{
    /* the values */
    CHECK(gz_il_setting_check(300, 900, 1, 0, 0, 0, 0) == GZ_IL_SET_OK);    /* shorter: nothing needed */
    CHECK(gz_il_setting_check(900, 900, 1, 0, 0, 0, 0) == GZ_IL_SET_OK);
    CHECK(gz_il_setting_check(600, 900, 1, 1, 1, 600, 0) == GZ_IL_SET_BAD_VALUE);
    CHECK(gz_il_setting_check(7200, 900, 1, 1, 1, 7200, 0) == GZ_IL_SET_BAD_VALUE);
    CHECK(gz_il_setting_check(1800, 900, 1, 1, 1, 1800, 0) == GZ_IL_SET_BAD_VALUE);   /* only the three values */
    CHECK(gz_il_setting_check(3600, 900, 1, 1, 1, 3600, 0) == GZ_IL_SET_OK);
    /* null: only on a test network, and it loosens */
    CHECK(gz_il_setting_check(0, 900, 0, 1, 1, 0, 1) == GZ_IL_SET_BAD_VALUE);
    CHECK(gz_il_setting_check(0, 900, 1, 0, 1, 0, 1) == GZ_IL_SET_FRESH);
    CHECK(gz_il_setting_check(0, 900, 1, 1, 1, 900, 0) == GZ_IL_SET_MISMATCH);
    CHECK(gz_il_setting_check(0, 900, 1, 1, 1, 0, 1) == GZ_IL_SET_OK);
    /* longer: kind B with the echo of the new value */
    CHECK(gz_il_setting_check(3600, 900, 1, 0, 1, 3600, 0) == GZ_IL_SET_FRESH);
    CHECK(gz_il_setting_check(3600, 900, 1, 1, 0, 0, 0) == GZ_IL_SET_MISMATCH);
    /* no echo sent: a mismatch, whatever the caller left in echo_s */
    CHECK(gz_il_setting_check(3600, 900, 1, 1, 0, 3600, 0) == GZ_IL_SET_MISMATCH);
    CHECK(gz_il_setting_check(3600, 900, 1, 1, 1, 900, 0) == GZ_IL_SET_MISMATCH);
    CHECK(gz_il_setting_check(3600, 900, 1, 1, 1, 3600, 0) == GZ_IL_SET_OK);
    /* from null, any value is shorter */
    CHECK(gz_il_setting_check(3600, 0, 1, 0, 0, 0, 0) == GZ_IL_SET_OK);
}

/* ---- IL-3: the timer; T-B0-5 items 1 and 2 at the controller ---- */
static void timer(void)
{
    gz_il_t il;
    reset();
    gz_il_init(&il, 900, 300);   /* N = 3 s, as the program test runs it */
    gz_il_unlocked(&il, 10000);
    CHECK(gz_il_due_ms(&il) == 13000);
    CHECK(gz_il_check(&il, 12900, &P) == GZ_IL_NONE && !F.frozen && F.freezes == 0);   /* not at N - 100 ms */
    /* a use at N - 500 ms restarts it; the end of nothing else does */
    gz_il_use(&il, 12500, &P);
    CHECK(gz_il_check(&il, 13500, &P) == GZ_IL_NONE && F.freezes == 0);
    CHECK(gz_il_due_ms(&il) == 15500);
    CHECK(gz_il_check(&il, 15500, &P) == GZ_IL_DROP);
    CHECK(F.freezes == 1 && F.frozen == 1 && F.kicks == 1);
    /* the bound: the program checks at least every 1000 / 300 ms */
    CHECK(gz_il_next_ms(&il, 15400) == 15403);
    /* off: no timer */
    gz_il_init(&il, 0, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_due_ms(&il) == INT64_MAX && gz_il_check(&il, 1000000000, &P) == GZ_IL_NONE);
    CHECK(strcmp(gz_il_state_name(&il), "off") == 0);
    /* a locked program runs no timer */
    gz_il_init(&il, 300, 1);
    CHECK(gz_il_check(&il, 1000000, &P) == GZ_IL_NONE);
    /* N made shorter: the due time is the last use plus the new N */
    gz_il_init(&il, 3600, 300);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_due_ms(&il) == 12000);
    gz_il_set_after(&il, 300);
    CHECK(gz_il_due_ms(&il) == 1000);
}

/* ---- T-B0-5 item 6: sleep counts ---- */
static void sleep_counts(void)
{
    /* The program gives the controller CLOCK_BOOTTIME (gzp_boot_ms). A
     * laptop asleep for an hour: the boot clock jumped past N while the
     * monotonic clock (which stops in sleep) did not. The first check after
     * the wake runs IL-5, on the boot clock alone. */
    gz_il_t il;
    int64_t boot0 = 5000, mono_after = 5000 + 2000, boot_after = 5000 + 3600000;
    reset();
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, boot0);
    CHECK(gz_il_check(&il, mono_after, &P) == GZ_IL_NONE);    /* what a monotonic clock would say */
    CHECK(gz_il_check(&il, boot_after, &P) == GZ_IL_DROP);
    CHECK(F.freezes == 1);
}

/* ---- IL-4: each hold alone holds a due lock, with its item ---- */
static void each_hold(void)
{
    gz_il_t il;
    int r;
    /* H3 (a): waits, frozen, sessions end once; the item's amount and deadline */
    reset();
    claim(&F.h, 12000, 330512);
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 300000, &P) == GZ_IL_END_SESSIONS);
    CHECK(il.state == GZ_IL_S_WAITING && F.frozen && strcmp(gz_il_state_name(&il), "waiting") == 0);
    CHECK(il.last.n_items == 1 && il.last.items[0].amount_sat == 12000 && il.last.items[0].deadline == 330512);
    CHECK(gz_il_amount(&il.last) == 12000 && gz_il_earliest(&il.last) == 330512);
    CHECK(gz_il_check(&il, 301000, &P) == GZ_IL_NONE && il.state == GZ_IL_S_WAITING);   /* once */
    /* still held past its date: the date does not end it (IL-4) */
    CHECK(gz_il_check(&il, 999999999, &P) == GZ_IL_NONE && F.frozen);
    /* the hold ends (removed): the lock fires at the next check, and the
     * end of the hold did not restart the timer */
    F.h.n_items = 0;
    CHECK(gz_il_check(&il, 1000000000, &P) == GZ_IL_DROP);
    /* H1: a round */
    reset();
    F.h.n_round = 1;
    F.h.round[0][0] = 7;
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 300000, &P) == GZ_IL_END_SESSIONS && F.frozen && il.last.n_round == 1);
    F.h.n_round = 0;
    CHECK(gz_il_check(&il, 301000, &P) == GZ_IL_DROP);
    /* H2: hosting waits with no freeze; ends: from step 1 */
    reset();
    F.h.n_host_duty = 1;
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    r = gz_il_check(&il, 300000, &P);
    CHECK(r == GZ_IL_END_SESSIONS && !F.frozen && F.freezes == 0 && il.state == GZ_IL_S_WAITING);
    CHECK(gz_il_check(&il, 400000, &P) == GZ_IL_NONE && F.freezes == 0);
    F.h.n_host_duty = 0;
    CHECK(gz_il_check(&il, 401000, &P) == GZ_IL_DROP && F.freezes == 1);
    /* H2 by an Open hosted lobby alone: the idle lock waits too, unfrozen */
    reset();
    F.h.n_host_open = 1;
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 300000, &P) == GZ_IL_END_SESSIONS && !F.frozen && F.freezes == 0 &&
          il.state == GZ_IL_S_WAITING && il.last.n_host_open == 1);
    /* H2 appearing while frozen (the fail-back's wait): the freeze lifts, so a host keeps routing */
    reset();
    F.unreleased = 1;
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 300000, &P) == GZ_IL_NONE && F.frozen && il.state == GZ_IL_S_FAILING_BACK);
    F.h.n_host_duty = 1;
    CHECK(gz_il_check(&il, 301000, &P) == GZ_IL_END_SESSIONS && !F.frozen && F.thaws == 1);
    /* the amount is the sum, the deadline the earliest, whatever the order */
    reset();
    claim(&F.h, 5000, 900);
    claim(&F.h, 7000, 400);
    claim(&F.h, 1, 650);
    CHECK(gz_il_amount(&F.h) == 12001 && gz_il_earliest(&F.h) == 400);
    /* chain_in_doubt is an item like the others (fail closed) */
    reset();
    F.h.items[0].kind = GZ_IL_K_CHAIN_IN_DOUBT;
    F.h.n_items = 1;
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 300000, &P) == GZ_IL_END_SESSIONS && il.last.items[0].kind == GZ_IL_K_CHAIN_IN_DOUBT);
    /* use ends the due state and lifts the freeze; the timer restarts */
    gz_il_use(&il, 310000, &P);
    CHECK(!F.frozen && F.thaws == 1 && il.state == GZ_IL_S_COUNTING && gz_il_due_ms(&il) == 610000);
}

/* ---- IL-5 step 3: the fail-back's wait, bounded (IL-D16) ---- */
static void failback_wait(void)
{
    gz_il_t il;
    reset();
    F.unreleased = 1;
    gz_il_init(&il, 900, 300);   /* PREFREEZE_S = 200 ms */
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 3000, &P) == GZ_IL_NONE && il.state == GZ_IL_S_FAILING_BACK && F.frozen);
    CHECK(gz_il_check(&il, 3100, &P) == GZ_IL_NONE);
    /* the host took the fail-back */
    F.unreleased = 0;
    CHECK(gz_il_check(&il, 3150, &P) == GZ_IL_DROP);
    /* a host that never takes it does not stop the lock */
    reset();
    F.unreleased = 1;
    gz_il_init(&il, 900, 300);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 3000, &P) == GZ_IL_NONE);
    CHECK(gz_il_check(&il, 3199, &P) == GZ_IL_NONE);
    CHECK(gz_il_check(&il, 3200, &P) == GZ_IL_DROP);
}

/* ---- IL-5 step 4: the guard (revlockb L3-1): a release that bypassed
 * the freeze between step 3 and step 4 never drops the keys ---- */
static void final_guard(void)
{
    gz_il_t il;
    reset();
    gz_il_init(&il, 300, 1);
    gz_il_unlocked(&il, 0);
    /* holds() is asked for H2, at step 2, after step 3, then at step 4:
     * the fourth call sees the injected release */
    F.inject_at = 4;
    claim(&F.late, 777, 500);
    CHECK(gz_il_check(&il, 300000, &P) == GZ_IL_NONE);
    CHECK(il.faults == 1 && F.frozen && il.state == GZ_IL_S_WAITING);
    CHECK(il.last.n_items == 1 && il.last.items[0].amount_sat == 777);
    /* and from step 2 again at the next check: still held */
    CHECK(gz_il_check(&il, 301000, &P) == GZ_IL_END_SESSIONS);
}

/* ---- IL-5, IL-7: the manual lock ---- */
static void manual(void)
{
    gz_il_t il;
    gz_il_holds_t out;
    /* an H3 item: refused before Q11, the freeze lifted at once */
    reset();
    claim(&F.h, 5000, 400);
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_REFUSE_DEADLINE);
    CHECK(!F.frozen && F.freezes == 1 && F.thaws == 1 && out.n_items == 1 && gz_il_amount(&out) == 5000);
    CHECK(il.state == GZ_IL_S_COUNTING && !il.manual);
    /* an Open hosted lobby: refused, lifted */
    reset();
    F.h.n_host_open = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_REFUSE_HOSTING && !F.frozen && out.n_host_open == 1);
    /* nothing holds: drops at once */
    reset();
    gz_il_init(&il, 0, 1);   /* N null does not matter to a manual lock */
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_DROP && F.frozen);
    /* a round: held_for_signing, frozen; the round ends: drops */
    reset();
    F.h.n_round = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_HELD_FOR_SIGNING && F.frozen && il.manual);
    CHECK(gz_il_check(&il, 20, &P) == GZ_IL_NONE && F.frozen);   /* sessions stay for a manual lock */
    gz_il_use(&il, 30, &P);                                       /* use does not undo the person's lock */
    CHECK(F.frozen && il.manual);
    F.h.n_round = 0;
    CHECK(gz_il_check(&il, 40, &P) == GZ_IL_DROP);
    /* a round, then an H3 item nobody confirmed: lock_not_done, lifted */
    reset();
    F.h.n_round = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_HELD_FOR_SIGNING);
    F.h.n_round = 0;
    claim(&F.h, 4242, 600);
    {
        int kicks = F.kicks;
        CHECK(gz_il_check(&il, 40, &P) == GZ_IL_LOCK_NOT_DONE);
        CHECK(!F.frozen && !il.manual && il.last.n_items == 1 && il.last.items[0].amount_sat == 4242);
        /* abandoned at step 2: no fail-back of the person's payments is started */
        CHECK(F.kicks == kicks);
    }
    /* a round, then an H3 item that appears during step 3 (after the
     * fail-back's kick): lock_not_done there too, the freeze lifted */
    reset();
    F.h.n_round = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_HELD_FOR_SIGNING);
    F.h.n_round = 0;
    F.inject_at = F.holds_calls + 2;   /* step 2 sees nothing; after the kick, the item */
    claim(&F.late, 3131, 700);
    CHECK(gz_il_check(&il, 40, &P) == GZ_IL_LOCK_NOT_DONE);
    CHECK(!F.frozen && !il.manual && il.last.n_items == 1 && il.last.items[0].amount_sat == 3131 && F.kicks >= 2);

    /* revlba M-2, revlbb M3: an H3 item and a running round at once. Before
     * Q11 the refusal wins (IL-7, IL-D14): 409 deadline_pending_unwatched,
     * the freeze lifted at once, no fail-back of the person's payments
     * started, and the answer names the item and its amount. Never 202
     * held_for_signing. */
    reset();
    F.h.n_round = 1;
    claim(&F.h, 5151, 650);
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_REFUSE_DEADLINE);
    CHECK(!F.frozen && F.kicks == 0 && !il.manual && il.state == GZ_IL_S_COUNTING);
    CHECK(out.n_items == 1 && out.items[0].amount_sat == 5151 && gz_il_earliest(&out) == 650);
    CHECK(gz_il_check(&il, 20, &P) == GZ_IL_NONE && !F.frozen);   /* nothing follows: not due */

    /* revlba M-1: a host with a live factory (a dated duty, no Open lobby)
     * locks by hand. The lock is refused by name and the freeze lifts: never
     * a 202 followed by a wait with no end, frozen, the keys in memory
     * (D-235-1). */
    reset();
    F.h.n_host_duty = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_REFUSE_HOST_DUTY);
    CHECK(!F.frozen && F.thaws == 1 && F.kicks == 0 && !il.manual && il.state == GZ_IL_S_COUNTING);
    CHECK(out.n_host_duty == 1);
    /* a later use and check change nothing: no wait was started */
    gz_il_use(&il, 30, &P);
    CHECK(gz_il_check(&il, 40, &P) == GZ_IL_NONE && !F.frozen && !il.manual);

    /* an H3 item and host duty at once: the deadline's refusal names the item */
    reset();
    F.h.n_host_duty = 1;
    claim(&F.h, 777, 640);
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_REFUSE_DEADLINE && !F.frozen && out.items[0].amount_sat == 777);

    /* a round whose end brings a host duty (the round made a hosted factory
     * live): after the wait the manual lock is not done, the freeze lifts,
     * and nothing waits on for the factory's life */
    reset();
    F.h.n_round = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_HELD_FOR_SIGNING && F.frozen);
    F.h.n_round = 0;
    F.h.n_host_duty = 1;
    {
        int kicks = F.kicks;
        CHECK(gz_il_check(&il, 40, &P) == GZ_IL_LOCK_NOT_DONE);
        CHECK(!F.frozen && !il.manual && il.last.n_host_duty == 1 && il.state == GZ_IL_S_COUNTING);
        CHECK(F.kicks == kicks);   /* abandoned at step 2: no fail-back of the person's payments started */
    }
    {
        int r = gz_il_check(&il, 100, &P);   /* not due: nothing follows */
        CHECK(r == GZ_IL_NONE && !F.frozen);
    }
    /* the duty appears during step 3 (after the fail-back's kick): not done there too */
    reset();
    F.h.n_round = 1;
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, &out) == GZ_IL_HELD_FOR_SIGNING);
    F.h.n_round = 0;
    F.inject_at = F.holds_calls + 2;
    F.late.n_host_duty = 1;
    CHECK(gz_il_check(&il, 40, &P) == GZ_IL_LOCK_NOT_DONE);
    CHECK(!F.frozen && !il.manual && il.last.n_host_duty == 1 && F.kicks >= 2);
}

/* ---- revlbb L1: the program's last guard finds a hold ---- */
static void drop_fault(void)
{
    gz_il_t il;
    gz_il_holds_t h;
    memset(&h, 0, sizeof h);
    claim(&h, 999, 610);
    /* manual: not done, the freeze lifted, the item kept as the reason */
    reset();
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_manual(&il, 10, &P, NULL) == GZ_IL_DROP && F.frozen);
    CHECK(gz_il_drop_fault(&il, 1, 11, &P, &h) == GZ_IL_LOCK_NOT_DONE);
    CHECK(!F.frozen && !il.manual && il.state == GZ_IL_S_COUNTING && il.faults == 1);
    CHECK(il.last.n_items == 1 && il.last.items[0].amount_sat == 999);
    /* idle: waits, frozen; the next check runs from step 2 and waits on the item */
    reset();
    gz_il_init(&il, 900, 1);
    gz_il_unlocked(&il, 0);
    CHECK(gz_il_check(&il, 900000, &P) == GZ_IL_DROP && F.frozen);
    CHECK(gz_il_drop_fault(&il, 0, 900001, &P, &h) == GZ_IL_NONE);
    CHECK(F.frozen && il.state == GZ_IL_S_WAITING && il.faults == 1);
    F.h = h;
    {
        int r = gz_il_check(&il, 900002, &P);
        CHECK((r == GZ_IL_END_SESSIONS || r == GZ_IL_NONE) && F.frozen && il.state == GZ_IL_S_WAITING);
    }
}

/* ---- the item cap: every incoming payment fits (revlbb nit) ---- */
static void item_cap(void)
{
    CHECK(GZ_IL_MAX_ITEMS >= 24u + 2u);   /* GZ_PAY_MAX_IN, a chain_in_doubt, an exit or a breach */
}

int main(void)
{
    RUN_COUNTED(setting);
    RUN_COUNTED(timer);
    RUN_COUNTED(sleep_counts);
    RUN_COUNTED(each_hold);
    RUN_COUNTED(failback_wait);
    RUN_COUNTED(final_guard);
    RUN_COUNTED(manual);
    RUN_COUNTED(drop_fault);
    RUN_COUNTED(item_cap);
    return check_done();
}

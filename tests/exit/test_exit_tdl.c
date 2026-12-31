/* T_dl (core/exit/exit_tdl.c; exit.md 4.6): each promise of exit_tdl.h by hand, then random worlds with a chain of
 * their own, where the servers lie, lag and fall silent, the clock is wrong and the host restarts and sleeps. The model
 * knows the true height; it never asks the module what it believes. */
#include "gazpacho/exit_tdl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static unsigned long long checks;
#define CHECK(c) do { checks++; if (!(c)) { if (failures++ < 20) printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { unsigned long long a_ = (unsigned long long)(a), b_ = (unsigned long long)(b); checks++; \
        if (a_ != b_ && failures++ < 20) printf("%s:%d: %s is %llu, not %llu\n", __FILE__, __LINE__, #a, a_, b_); } while (0)

#define T0 1800000000u
#define H0 300000u
#define DAY 86400u
static gz_tdl_rules_t R;

/* A run that has reached H0 at T0 and is past its grace: asked every five minutes. */
static uint64_t steady(gz_tdl_t *t)
{
    uint64_t now = T0;
    gz_tdl_init(t, now);
    gz_tdl_tip(t, &R, H0, T0 - 60u, now);
    CHECK_EQ(gz_tdl_now(t, &R, now), H0);
    for (uint32_t i = 0; i < 6; i++) { now += 300u; (void)gz_tdl_now(t, &R, now); }
    return now;                                            /* T0 + 1800 */
}
/* Ask until `to`, a call every five minutes, the same tip told each time (0: silence). The last answer. */
static uint32_t pass(gz_tdl_t *t, uint64_t *now, uint64_t to, uint32_t tip, uint32_t age)
{
    uint32_t h = 0;
    while (*now < to) {
        *now += 300u;
        if (tip) gz_tdl_tip(t, &R, tip, (uint32_t)(*now - age), *now);
        h = gz_tdl_now(t, &R, *now);
    }
    return h;
}

/* at `h`, or one more by the clock since the tip was told */
static int at(uint32_t x, uint32_t h) { return x == h || x == h + 1u; }

static void test_clock(void)
{
    gz_tdl_t t;
    uint64_t now = steady(&t);
    /* silent servers: a block per 300 s from when the tip's header says (T0 - 60), early and never late */
    CHECK_EQ(gz_tdl_now(&t, &R, now), H0 + 6u);            /* Kills tdl-no-clock, tdl-seen-late. */
    CHECK_EQ(pass(&t, &now, T0 + 14400u, 0, 0), H0 + 48u);
    CHECK_EQ(gz_tdl_now(&t, &R, now + 239u), H0 + 48u);
    CHECK_EQ(gz_tdl_now(&t, &R, now + 240u), H0 + 49u);
    /* the next counted tip is the view again */
    now += 300u;
    gz_tdl_tip(&t, &R, H0 + 24u, (uint32_t)now, now);
    CHECK_EQ(gz_tdl_now(&t, &R, now), H0 + 24u);
    CHECK_EQ(gz_tdl_view(&t), H0 + 24u);
    gz_tdl_init(&t, T0);
    CHECK_EQ(gz_tdl_now(&t, &R, T0 + 800u), 0);            /* no tip ever: not known */
    now = T0; CHECK_EQ(pass(&t, &now, T0 + DAY, 0, 0), 0);  /* Kills tdl-no-tip. */
    gz_tdl_tip(&t, &R, 0, T0, now); CHECK_EQ(t.tip, 0);
}

/* The pace of the regtests' own clock (tests/program/regtest_kit.py, RunClock.BLOCK_S), moved before each block: at
 * 300 s the date is at most the height of the block about to be mined, at 600 s it is one past it, every time. */
static void test_pace(void)
{
    for (uint32_t step = 300u; step <= 600u; step += 300u) {
        gz_tdl_t t;
        uint64_t now = T0;
        uint32_t early = 0;
        gz_tdl_init(&t, now);
        gz_tdl_tip(&t, &R, H0, (uint32_t)now, now);
        for (uint32_t h = H0 + 1u; h <= H0 + 200u; h++) {
            now += step;
            if (gz_tdl_now(&t, &R, now) > h) early++;
            gz_tdl_tip(&t, &R, h, (uint32_t)now, now);
            CHECK_EQ(gz_tdl_now(&t, &R, now), h);          /* an honest tip at this pace is believed */
        }
        CHECK_EQ(early, step == 300u ? 0u : 200u);
    }
}

static void test_restart(void)
{
    gz_tdl_t t, u;
    uint8_t b[GZ_TDL_LEN];
    uint64_t now = steady(&t);
    gz_tdl_encode(&t, b);
    /* rev443c: the saved height does not go back over a restart, and nothing is known until the view is there again */
    now += 1000u;
    CHECK(gz_tdl_decode(&u, b, sizeof b, now));
    CHECK_EQ(gz_tdl_now(&u, &R, now), 0);                  /* Kills tdl-start-knows. */
    gz_tdl_tip(&u, &R, H0 - 200u, (uint32_t)now, now);
    CHECK_EQ(gz_tdl_now(&u, &R, now), 0);                  /* a low word first: not taken. Kills tdl-below-taken. */
    gz_tdl_tip(&u, &R, H0 + 3u, (uint32_t)now, now);
    CHECK_EQ(gz_tdl_now(&u, &R, now), H0 + 3u);
    CHECK_EQ(gz_tdl_now(&u, &R, now + 890u), H0 + 5u);     /* once the view is there the clock goes on, in the grace too */
    /* rev449a L-1: two days away, the view catching up a pass at a time. A pass that ends within two hours of the
     * tip is believed, and its header is 4,800 s old: 16 blocks at the clock's pace are not left out. */
    {
        uint64_t back = now + 2u * DAY;
        CHECK(gz_tdl_decode(&u, b, sizeof b, back));
        gz_tdl_tip(&u, &R, H0 + 144u, (uint32_t)(back - 90000u), back);
        CHECK_EQ(gz_tdl_now(&u, &R, back), 0);             /* a day behind: not the tip */
        gz_tdl_tip(&u, &R, H0 + 280u, (uint32_t)(back - 4800u), back + 5u);
        CHECK_EQ(gz_tdl_now(&u, &R, back + 5u), H0 + 280u + 16u);   /* Kills tdl-grace-view. */
        CHECK_EQ(gz_tdl_now(&u, &R, back + 605u), H0 + 280u + 18u);
        gz_tdl_tip(&u, &R, H0 + 290u, (uint32_t)(back + 600u), back + 610u);
        CHECK_EQ(gz_tdl_now(&u, &R, back + 610u), H0 + 290u);       /* the tip itself: the view again */
    }
    /* the saved height itself, five hours old: a source that lags */
    CHECK(gz_tdl_decode(&u, b, sizeof b, now));
    gz_tdl_tip(&u, &R, H0, (uint32_t)now - 18000u, now);
    CHECK_EQ(gz_tdl_now(&u, &R, now), 0);                  /* Kills tdl-same-old. */
    /* the view never comes: when the grace is over the clock speaks from the saved time */
    CHECK(gz_tdl_decode(&u, b, sizeof b, now));
    CHECK_EQ(pass(&u, &now, T0 + 2800u + 1500u, 0, 0), 0);
    CHECK_EQ(pass(&u, &now, T0 + 2800u + 1800u, 0, 0), H0 + 15u);   /* (4600 + 60) / 300. Kills tdl-grace-end. */
    /* a node of its own that catches up after ten days away: old headers are not the tip */
    now = T0 + 10u * DAY;
    CHECK(gz_tdl_decode(&u, b, sizeof b, now));
    for (uint32_t i = 1; i <= 5; i++) {
        gz_tdl_tip(&u, &R, H0 + 100u * i, T0 + 60000u * i, now + i);
        CHECK_EQ(gz_tdl_now(&u, &R, now + i), 0);          /* Kills tdl-old-taken. */
        CHECK_EQ(gz_tdl_view(&u), H0);
    }
    gz_tdl_tip(&u, &R, H0 + 1440u, (uint32_t)now, now + 9u);
    CHECK_EQ(gz_tdl_now(&u, &R, now + 9u), H0 + 1440u);
    /* asleep: the same as a start */
    now += 9u + 901u;
    CHECK_EQ(gz_tdl_now(&u, &R, now), 0);                  /* Kills tdl-wake. */
    /* a record whose time is ahead of the clock (the clock was set back while the program was off): no time has
     * passed since, not a negative one; the clock counts from the start */
    {
        uint64_t early = T0 - 1000u;
        CHECK(gz_tdl_decode(&u, b, sizeof b, early));
        CHECK_EQ(pass(&u, &early, T0 - 1000u + 1800u, 0, 0), H0 + 6u);   /* 1800 / 300, not (800 + 60) / 300. Kills tdl-record-future. */
    }
    /* the record */
    CHECK(!gz_tdl_decode(&u, b, sizeof b - 1u, now));   /* Kills tdl-record-len. */
    CHECK(!gz_tdl_decode(&u, NULL, sizeof b, now));
    memset(b, 0, 4);
    CHECK(!gz_tdl_decode(&u, b, sizeof b, now));           /* Kills tdl-record-empty. */
    CHECK_EQ(u.tip, 0);
}

static void test_lies(void)
{
    gz_tdl_t t;
    uint64_t now = steady(&t);
    uint32_t h = H0;
    /* rev443c: too high in every second block, a week long: it never moves the date */
    for (uint32_t i = 0; i < 1000; i++) {
        now += 600u;
        gz_tdl_tip(&t, &R, h + 1000u, (uint32_t)now, now);
        CHECK(gz_tdl_now(&t, &R, now) <= h + 8u);          /* Kills tdl-ahead-taken, tdl-doubt-kept. */
        gz_tdl_tip(&t, &R, ++h, (uint32_t)now, now);
        CHECK_EQ(gz_tdl_now(&t, &R, now), h);
        now += 1u;
        CHECK_EQ(gz_tdl_now(&t, &R, now), h);
    }
    /* small steps ahead, a true word between them, do not add up */
    for (uint32_t i = 1; i <= 100; i++) {
        now += 60u;
        gz_tdl_tip(&t, &R, h + 11u * i, (uint32_t)now - 7000u * (i % 2u), now);   /* nor with headers that say time has
                                                                                   * passed. Kills tdl-leap-header. */
        gz_tdl_tip(&t, &R, h + 11u * i + 40u, (uint32_t)now, now);
        gz_tdl_tip(&t, &R, h, (uint32_t)now, now);
        CHECK(gz_tdl_view(&t) <= h + 14u + i / 5u);        /* no faster than the clock. Kills tdl-ladder, tdl-doubt-each. */
    }
    /* a high word that stands for GRACE_S is believed, and one that was wrong is given up after a day of the truth */
    now = steady(&t);
    CHECK(pass(&t, &now, now + 1500u, H0 + 5000u, 0) < H0 + 20u);
    CHECK_EQ(pass(&t, &now, now + 600u, H0 + 5000u, 0), H0 + 5000u);   /* Kills tdl-ahead-never. */
    CHECK(pass(&t, &now, now + DAY, H0 + 10u, 0) >= H0 + 5000u);       /* Kills tdl-below-soon. */
    CHECK(at(pass(&t, &now, now + 600u, H0 + 10u, 0), H0 + 10u));       /* Kills tdl-below-never. */
    /* lagging servers: a tip some blocks back moves nothing down */
    now = steady(&t);
    CHECK(pass(&t, &now, now + 6000u, H0 - 5u, 3000) >= H0 + 6u);
    /* a reorganisation: one lower, then higher */
    now = steady(&t);
    gz_tdl_tip(&t, &R, H0 - 1u, (uint32_t)now, now);
    CHECK_EQ(gz_tdl_now(&t, &R, now), H0 + 6u);
    gz_tdl_tip(&t, &R, H0 + 2u, (uint32_t)now, now);
    CHECK_EQ(gz_tdl_now(&t, &R, now), H0 + 2u);
    /* regtest: no pace */
    { gz_tdl_rules_t q = R; q.leap_s = 0; gz_tdl_tip(&t, &q, H0 + 900u, (uint32_t)now, now); CHECK_EQ(gz_tdl_now(&t, &q, now), H0 + 900u); }
}

static void test_wrong_clock(void)
{
    gz_tdl_t t, u;
    uint8_t b[GZ_TDL_LEN];
    uint64_t now = steady(&t), on = 30u * DAY;
    uint32_t h = H0;
    /* set forward by a month: nothing for the grace, then early; every block shows the same age, and after a day the
     * view is believed again, with no clock put right */
    now += on;
    gz_tdl_tip(&t, &R, ++h, (uint32_t)(now - on), now);
    CHECK_EQ(gz_tdl_now(&t, &R, now), 0);
    for (uint32_t i = 0; i < 143; i++) { h++; CHECK(!at(pass(&t, &now, now + 600u, h, (uint32_t)on), h) || i < 4); }
        h++;
    CHECK(at(pass(&t, &now, now + 600u, h, (uint32_t)on), h));          /* Kills tdl-skew. */
    for (uint32_t i = 0; i < 20; i++) { h++; CHECK(at(pass(&t, &now, now + 600u, h, (uint32_t)on), h)); }
    /* saved with the height: a restart does not begin the day again */
    gz_tdl_encode(&t, b);
    CHECK(gz_tdl_decode(&u, b, sizeof b, now));
    h++;
    CHECK(at(pass(&u, &now, now + 600u, h, (uint32_t)on), h));   /* Kills tdl-skew-saved. */
    /* put right: at once */
    now -= on;
    gz_tdl_tip(&u, &R, ++h, (uint32_t)now, now);
    CHECK_EQ(gz_tdl_now(&u, &R, now), h);
    CHECK_EQ(u.skew, 0);                                   /* Kills tdl-skew-kept. */
    /* set back by a month: no time has passed, T_dl is the view */
    now = steady(&t) - on;
    CHECK_EQ(gz_tdl_now(&t, &R, now), 0);
    CHECK_EQ(pass(&t, &now, now + 3000u, 0, 0), H0 + 10u); /* Kills tdl-seen-future. */
}

static void test_cap(void)
{
    gz_tdl_t t;
    (void)steady(&t);
    CHECK_EQ(gz_tdl_cap(&t, H0 + 90u, H0 + 100u), H0 + 90u);
    CHECK_EQ(gz_tdl_cap(&t, H0 + 101u, H0 + 100u), H0 + 100u);   /* only the clock is past it. Kills tdl-cap. */
    CHECK_EQ(gz_tdl_cap(&t, H0 + 101u, 0), H0 + 101u);
    CHECK_EQ(gz_tdl_cap(&t, H0 + 101u, H0), H0);
    CHECK_EQ(gz_tdl_cap(&t, H0 + 101u, H0 - 1u), H0 + 101u);     /* the chain is past it. Kills tdl-cap-view. */
    CHECK_EQ(gz_tdl_cap(&t, 0, H0), 0);
}

/* ---- random worlds ---- */
static uint64_t RNG;
static uint32_t rnd(uint32_t n) { RNG ^= RNG << 13; RNG ^= RNG >> 7; RNG ^= RNG << 17; return (uint32_t)((RNG >> 11) % n); }

static void world(uint32_t seed, unsigned long long *known, unsigned long long *unknown)
{
    static uint32_t when[4000];                            /* the true time of each block */
    gz_tdl_t t;
    uint8_t saved[GZ_TDL_LEN];
    uint32_t h = 0, told = 0;
    uint64_t now = T0, next;
    int have = 0;
    double most = 0;                                       /* above H0: the clock's pace since no lie stood */
    uint64_t lie_at = 0, lies_from = 0;                    /* lies_from: the first of the lies no other word came between */
    int liars = seed % 2 == 0;
    RNG = 0x9e3779b97f4a7c15ull * (seed + 1u);
    memset(when, 0, sizeof when);
    when[0] = T0;
    next = now + 600u;
    gz_tdl_init(&t, now);
    for (uint32_t step = 0; step < 6000; step++) {
        uint32_t mode = rnd(10), out;
        uint64_t was = now;
        now += 60u + rnd(500);
        if (rnd(400) == 0) now += rnd(3u * DAY);           /* off, or asleep */
        most += (double)(now - was) / 300.0;
        while (next <= now && h + 1u < 4000u) {            /* the chain: a block in 600 s on average */
            when[++h] = (uint32_t)next;
            next += 1u + rnd(300) + rnd(900);
        }
        if (h + 1u >= 4000u) break;
        if (rnd(200) == 0 && have) { CHECK(gz_tdl_decode(&t, saved, sizeof saved, now)); most += 12 + 24; }   /* a restart; 24: a header two hours old */
        if (mode < 8) lies_from = 0;
        if (mode < 6) { told = h; gz_tdl_tip(&t, &R, H0 + h, when[h], now); }
        else if (mode < 8) {                               /* a lagging view, its header as old as it is */
            uint32_t back = rnd(40) < h ? rnd(40) : 0;
            if (back > h) back = h;
            told = h - back;
            gz_tdl_tip(&t, &R, H0 + told, when[told], now);
        } else if (mode == 8 && liars) {                   /* two colluding operators, now and then */
            uint32_t said = h + 1u + rnd(3000);
            lie_at = now;
            if (!lies_from) lies_from = now;
            if ((now - lies_from >= 1800u || !t.tip) && said + 12.0 > most) most = said + 12.0;   /* undisputed, or the first word of all */
            gz_tdl_tip(&t, &R, H0 + said, (uint32_t)(now - rnd(3000)), now);
        }                                                  /* else: silence */
        out = gz_tdl_now(&t, &R, now);
        if (t.dirty) { gz_tdl_encode(&t, saved); t.dirty = 0; have = 1; }   /* saved before it is used */
        if (out == 0) { (*unknown)++; continue; }
        (*known)++;
        /* never low by more than what a header two hours old can hide, whatever the servers did */
        CHECK(out + 30u >= H0 + h);
        /* and never far ahead: the clock's own blocks since the view was last at the tip, and a lie's one leap */
        if (gz_tdl_view(&t) <= H0 + h) most = h + 12.0;    /* no lie stands */
        CHECK(gz_tdl_view(&t) <= H0 + (lie_at ? most + 13.0 : h));
        CHECK(out <= gz_tdl_view(&t) + (now - t.seen) / 300u);
    }
}

int main(void)
{
    unsigned long long known = 0, unknown = 0;
    gz_tdl_rules(&R);
    test_clock();
    test_pace();
    test_restart();
    test_lies();
    test_wrong_clock();
    test_cap();
    for (uint32_t i = 0; i < 400; i++) world(i, &known, &unknown);
    CHECK(known > 100000u && unknown > 100u);
    printf("worlds 400: known %llu, not known %llu\n%s: %d failures, %llu checks\n", known, unknown,
           failures ? "FAIL" : "PASS", failures, checks);
    return failures != 0;
}

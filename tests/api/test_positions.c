/* SPDX-License-Identifier: MIT */
/* The words check's positions (spec/local-api.md 12.3, test 23.2 item 35):
 * gz_check_positions always returns three distinct rising positions in 1 to
 * 24, always returns (an alarm fails the run if it does not), and gives
 * every set of three the same weight. The first two cases are byte strings
 * on which the earlier retry loop never ended. */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "internal.h"

static void on_alarm(int sig)
{
    static const char m[] = "FAIL gz_check_positions did not return\nRESULT: FAIL\n";
    (void)sig;
    if (write(1, m, sizeof m - 1) < 0) { }
    _exit(1);
}

static int valid(const int p[3])
{
    return 1 <= p[0] && p[0] < p[1] && p[1] < p[2] && p[2] <= 24;
}

static void put32(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
}

/* The wrong version (the loop this replaces), with a step bound added so it
 * can be run here: returns the position it was stuck on (0 to 2), or -1. */
static int old_loop_stuck_at(const uint8_t *rb)
{
    int pos[3] = {0, 0, 0}, i, k, steps;
    for (i = 0; i < 3; i++) {
        int p;
        uint32_t x = rb[2 * i] | ((uint32_t)rb[2 * i + 1] << 8);
        for (steps = 0;; steps++) {
            p = (int)(x % 24) + 1;
            for (k = 0; k < i; k++)
                if (pos[k] == p) break;
            if (k == i) break;
            if (steps == 1000) return i;
            x = x / 24 + 7 + (uint32_t)i;
        }
        pos[i] = p;
    }
    return -1;
}

/* Bytes that hung the loop this replaces: 08 00 08 00 (its second position
 * stuck on 9), and 08 00 09 00 08 00 (its third stuck on 10). */
static void test_former_hangs(void)
{
    static const uint8_t h1[12] = {0x08, 0x00, 0x08, 0x00};
    static const uint8_t h2[12] = {0x08, 0x00, 0x09, 0x00, 0x08, 0x00};
    uint8_t z[12], f[12];
    int p[3] = {0, 0, 0};
    CHECK(old_loop_stuck_at(h1) == 1);          /* the cases do catch the wrong version */
    CHECK(old_loop_stuck_at(h2) == 2);
    gz_check_positions(h1, p);
    CHECK(valid(p));
    gz_check_positions(h2, p);
    CHECK(valid(p));
    memset(z, 0, sizeof z);
    gz_check_positions(z, p);
    CHECK(p[0] == 1 && p[1] == 2 && p[2] == 3);
    memset(f, 0xff, sizeof f);                  /* 2^32 - 1 is 15, 11 and 3 modulo 24, 23 and 22 */
    gz_check_positions(f, p);
    CHECK(p[0] == 4 && p[1] == 12 && p[2] == 16);
}

/* Every choice (r0, r1, r2) with r_i < 24 - i, as the low values of the
 * three words and again offset by a multiple of 24 - i: each of the 2024
 * sets of three is reached exactly 6 times (its orderings), so no set is
 * favoured beyond the modulo bias of a 32-bit value. */
static void test_every_set_equally(void)
{
    static int seen[25][25][25];
    uint8_t b[12];
    int r0, r1, r2, pass, bad = 0, sets = 0, a, c, d;
    for (pass = 0; pass < 2; pass++) {
        memset(seen, 0, sizeof seen);
        for (r0 = 0; r0 < 24; r0++)
            for (r1 = 0; r1 < 23; r1++)
                for (r2 = 0; r2 < 22; r2++) {
                    int p[3] = {0, 0, 0};
                    put32(b, (uint32_t)r0 + (pass ? 24u * 100000000u : 0));
                    put32(b + 4, (uint32_t)r1 + (pass ? 23u * 150000000u : 0));
                    put32(b + 8, (uint32_t)r2 + (pass ? 22u * 190000000u : 0));
                    gz_check_positions(b, p);
                    if (!valid(p)) bad++;
                    else seen[p[0]][p[1]][p[2]]++;
                }
        CHECK(bad == 0);
        sets = 0;
        for (a = 1; a <= 24; a++)
            for (c = a + 1; c <= 24; c++)
                for (d = c + 1; d <= 24; d++) {
                    sets++;
                    if (seen[a][c][d] != 6) bad++;
                }
        CHECK(sets == 2024 && bad == 0);
    }
}

/* Many pseudo-random byte strings (a fixed xorshift, so the run is the same
 * every time): every answer is valid. */
static void test_many(void)
{
    uint64_t s = 0x9e3779b97f4a7c15ull;
    uint8_t b[12];
    int i, j, bad = 0;
    for (i = 0; i < 1000000; i++) {
        int p[3] = {0, 0, 0};
        for (j = 0; j < 12; j++) {
            s ^= s << 13;
            s ^= s >> 7;
            s ^= s << 17;
            b[j] = (uint8_t)(s >> 32);
        }
        gz_check_positions(b, p);
        if (!valid(p)) bad++;
    }
    CHECK(bad == 0);
}

int main(void)
{
    signal(SIGALRM, on_alarm);
    alarm(120);
    test_former_hangs();
    test_every_set_equally();
    test_many();
    return check_done();
}

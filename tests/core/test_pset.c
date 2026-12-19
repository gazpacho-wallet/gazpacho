/* E-SETS (docs/design-2026-12/SIGNING-64.md 7.1, 7.6, 8.1): the participant set at
 * its edges, bits 0, 31, 32, 63, 64 and 255, and past its end (256); the
 * journal's two forms of round_ended field 8 (gz_pset_put, gz_pset_get). */
#include "gazpacho/pset.h"
#include "../check.h"
#include <string.h>

static const unsigned EDGES[] = {0, 1, 7, 8, 31, 32, 33, 63, 64, 65, 127, 128, 254, 255};
#define N_EDGES (sizeof EDGES / sizeof EDGES[0])

static void test_one_bit(void)
{
    for (size_t k = 0; k < N_EDGES; k++) {
        unsigned j = EDGES[k];
        gz_pset_t s = gz_pset_one(j), e;
        gz_pset_clear(&e);
        CHECK(gz_pset_has(&s, j) && gz_pset_count(&s) == 1 && !gz_pset_empty(&s) && gz_pset_lowest(&s) == (int)j);
        for (unsigned q = 0; q < GZ_PSET_BITS; q++) CHECK(gz_pset_has(&s, q) == (q == j));
        CHECK(s.b[j / 8] == (uint8_t)(1u << (j % 8)));                       /* the layout of exit_plan's owed bitmap */
        CHECK(!gz_pset_eq(&s, &e));
        gz_pset_del(&s, j);
        CHECK(gz_pset_empty(&s) && gz_pset_eq(&s, &e) && gz_pset_lowest(&s) == -1);
    }
    /* past the end: never a member, nothing changes, not even the byte after the set */
    struct { gz_pset_t s; uint8_t guard[8]; } g;
    memset(&g, 0, sizeof g);
    CHECK(sizeof g.s == GZ_PSET_BYTES && (const uint8_t *)&g.guard == (const uint8_t *)&g.s + GZ_PSET_BYTES);
    for (unsigned j = 256; j < 272; j++) gz_pset_add(&g.s, j);
    memset(g.guard, 0x5a, sizeof g.guard);
    for (unsigned j = 256; j < 272; j++) gz_pset_del(&g.s, j);
    CHECK(gz_pset_empty(&g.s) && g.guard[0] == 0x5a && g.guard[1] == 0x5a);
    memset(g.guard, 0, sizeof g.guard);
    for (unsigned j = 256; j < 272; j++) gz_pset_add(&g.s, j);
    CHECK(gz_pset_empty(&g.s) && g.guard[0] == 0 && g.guard[1] == 0);
    gz_pset_t s = gz_pset_one(256), all = gz_pset_first(1000);
    CHECK(gz_pset_empty(&s) && !gz_pset_has(&s, 256) && !gz_pset_has(&s, 100000));
    gz_pset_add(&all, 256); gz_pset_del(&all, 300);
    CHECK(gz_pset_count(&all) == 256 && gz_pset_has(&all, 255) && !gz_pset_has(&all, 256));
}

static void test_first(void)
{
    for (unsigned n = 0; n <= 257; n++) {
        gz_pset_t s = gz_pset_first(n);
        unsigned want = n < GZ_PSET_BITS ? n : GZ_PSET_BITS;
        CHECK(gz_pset_count(&s) == want);
        if (n && n <= GZ_PSET_BITS) CHECK(gz_pset_has(&s, n - 1));
        CHECK(!gz_pset_has(&s, n));
        CHECK(gz_pset_lowest(&s) == (n ? 0 : -1));
    }
}

static void test_andnot_eq(void)
{
    gz_pset_t a = gz_pset_first(66), b = gz_pset_one(0), d;
    gz_pset_add(&b, 32); gz_pset_add(&b, 64); gz_pset_add(&b, 200);
    d = gz_pset_andnot(&a, &b);
    CHECK(gz_pset_count(&d) == 63 && !gz_pset_has(&d, 0) && !gz_pset_has(&d, 32) && !gz_pset_has(&d, 64) &&
          gz_pset_has(&d, 1) && gz_pset_has(&d, 31) && gz_pset_has(&d, 33) && gz_pset_has(&d, 63) && gz_pset_has(&d, 65) &&
          !gz_pset_has(&d, 200) && gz_pset_lowest(&d) == 1);
    /* sets differing at one high bit only are not equal */
    gz_pset_t x = gz_pset_first(32), y = gz_pset_first(32);
    CHECK(gz_pset_eq(&x, &y));
    gz_pset_add(&y, 64);
    CHECK(!gz_pset_eq(&x, &y) && gz_pset_low32(&x) == gz_pset_low32(&y));
    gz_pset_t z = gz_pset_andnot(&y, &x);
    CHECK(gz_pset_count(&z) == 1 && gz_pset_lowest(&z) == 64);
}

static void test_u32(void)
{
    static const uint32_t v[] = {0, 1, 2, 0xe, 0x80000000u, 0xffffffffu, 0x80000001u};
    for (size_t k = 0; k < sizeof v / sizeof v[0]; k++) {
        gz_pset_t s = gz_pset_of_u32(v[k]);
        CHECK(gz_pset_low32(&s) == v[k]);
        for (unsigned j = 0; j < 32; j++) CHECK(gz_pset_has(&s, j) == (int)(v[k] >> j & 1u));
        for (unsigned j = 32; j < GZ_PSET_BITS; j++) CHECK(!gz_pset_has(&s, j));
    }
    gz_pset_t s = gz_pset_first(GZ_PSET_BITS);
    CHECK(gz_pset_low32(&s) == 0xffffffffu);
}

/* round_ended field 8: the pre-2b u32 while no member is at or above 32, byte for byte; else 32 bytes. */
static void test_journal_form(void)
{
    uint8_t out[GZ_PSET_BYTES], want4[4] = {0x80, 0, 0, 0x06};
    gz_pset_t s, r;
    gz_pset_clear(&s);
    CHECK(gz_pset_put(&s, out) == 4 && memcmp(out, "\0\0\0\0", 4) == 0);
    gz_pset_add(&s, 1); gz_pset_add(&s, 2); gz_pset_add(&s, 31);
    CHECK(gz_pset_put(&s, out) == 4 && memcmp(out, want4, 4) == 0);
    CHECK(gz_pset_get(&r, out, 4) && gz_pset_eq(&r, &s));
    for (size_t k = 0; k < N_EDGES; k++) {
        gz_pset_t t = gz_pset_one(EDGES[k]);
        size_t n = gz_pset_put(&t, out);
        CHECK(n == (EDGES[k] < 32 ? 4u : GZ_PSET_BYTES));
        memset(&r, 0xa5, sizeof r);
        CHECK(gz_pset_get(&r, out, n) && gz_pset_eq(&r, &t));
    }
    /* members 2, 64 and 255: 32 bytes, read back the same */
    gz_pset_clear(&s);
    gz_pset_add(&s, 2); gz_pset_add(&s, 64); gz_pset_add(&s, 255);
    CHECK(gz_pset_put(&s, out) == GZ_PSET_BYTES && out[0] == 4 && out[8] == 1 && out[31] == 0x80);
    CHECK(gz_pset_get(&r, out, GZ_PSET_BYTES) && gz_pset_eq(&r, &s) && gz_pset_count(&r) == 3);
    /* refused: every other length, and a 32-byte form with nothing at or above 32 (never written) */
    for (size_t len = 0; len <= 40; len++)
        if (len != 4 && len != GZ_PSET_BYTES) CHECK(!gz_pset_get(&r, out, len));
    memset(out, 0, sizeof out);
    out[0] = 0xff; out[3] = 0xff;
    CHECK(!gz_pset_get(&r, out, GZ_PSET_BYTES));
    out[4] = 1;                                                                /* participant 32 */
    CHECK(gz_pset_get(&r, out, GZ_PSET_BYTES) && gz_pset_has(&r, 32) && gz_pset_count(&r) == 17);
}

int main(void)
{
    test_one_bit();
    test_first();
    test_andnot_eq();
    test_u32();
    test_journal_form();
    return check_done();
}

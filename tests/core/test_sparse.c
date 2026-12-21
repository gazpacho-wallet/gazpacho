/* SPDX-License-Identifier: MIT */
/* Sparse snapshots (gazpacho/sparse.h; spec/journal.md 9.5;
 * docs/design-2026-12/JOURNAL-STEP1.md 5): T1.1, the codec's round trips and
 * every malformed input refused GZ_ERR_CORRUPT, and T1.6's codec part,
 * another struct's encoding refused GZ_ERR_VERSION with the output untouched.
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/sparse.h"
#include "gazpacho/envelope.h"
#include "gazpacho/layout_tags.h"
#include "../check.h"
#include <stdlib.h>
#include <string.h>

#define TAG UINT64_C(0x0123456789abcdef)
#define BIG (sizeof(gz_pay_persist_t))

static uint8_t in[BIG], enc[GZ_SPARSE_MAX(BIG)], out[BIG + 16], ref[BIG + 16];
static uint64_t rng = 0x9e3779b97f4a7c15u;

static uint64_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

/* in[0..n) encoded and decoded into a buffer full of 0xaa: the same bytes.
 * Kills sparse-decode-not-zeroed (the skipped bytes left 0xaa), sparse-decode-copy-shifted
 * (a run copied one byte off) and sparse-encode-last-run-dropped (the last run missing). */
static int round_trip(size_t n)
{
    size_t len = 0;
    if (gz_sparse_encode(TAG, in, n, enc, sizeof enc, &len) != GZ_OK) return 0;
    if (len > GZ_SPARSE_MAX(n)) return 0;
    memset(out, 0xaa, sizeof out);
    if (gz_sparse_decode((gz_bytes_t){enc, len}, TAG, out, n, NULL, NULL) != GZ_OK) return 0;
    if (memcmp(out, in, n) != 0) return 0;
    return out[n] == 0xaa;   /* not a byte past the struct */
}

static void test_round_trips(void)
{
    size_t len = 0;
    /* all zero: no runs, the tail the whole size */
    memset(in, 0, sizeof in);
    CHECK(round_trip(BIG));
    CHECK(gz_sparse_encode(TAG, in, BIG, enc, sizeof enc, &len) == GZ_OK && len == 8 + 5 + 1 + 5);
    CHECK(round_trip(0));
    CHECK(round_trip(1));
    /* all nonzero: one run, tail 0 */
    memset(in, 0x5c, sizeof in);
    CHECK(round_trip(BIG));
    CHECK(round_trip(1));
    CHECK(round_trip(300));
    /* random buffers, dense and sparse, every length near the BigSize edges */
    for (int r = 0; r < 200; r++) {
        size_t n = (size_t)(next() % 70000u);
        unsigned density = (unsigned)(next() % 100u);
        if (r < 8) n = (size_t[]){252, 253, 254, 65535, 65536, 65537, 3, 4}[r];
        for (size_t i = 0; i < n; i++) in[i] = (next() % 100u) < density ? (uint8_t)(next() | 1u) : 0;
        CHECK(round_trip(n));
    }
    /* the gaps the encoder merges and splits, and the worst cases for its bound */
    for (unsigned gap = 1; gap < 8; gap++)
        for (unsigned run = 1; run < 300; run += (run < 10 ? 1 : 61)) {
            size_t n = 20000;
            memset(in, 0, n);
            for (size_t i = 0; i < n; i++) in[i] = (i % (gap + run)) < run ? 0x11 : 0;
            CHECK(round_trip(n));
            in[0] = 0;   /* a leading skip */
            CHECK(round_trip(n));
        }
}

/* The two real structs, filled as an engine leaves them: a few fields set,
 * most slots empty (and one slot freed with stale bytes left in it). */
static void test_real_structs(void)
{
    static gz_che_persist_t ch;
    static gz_pay_persist_t pay;
    size_t len = 0;
    memset(&ch, 0, sizeof ch);
    ch.magic = 0x43484531u;
    ch.role = 2;
    ch.member_base = 150000;
    ch.own_n = 41;
    ch.other_n = 40;
    ch.n_upd = 2;
    memset(ch.their_last_secret, 0x77, 32);
    memset(ch.own_sig, 0x31, 64);
    ch.upd[0].amount = 1000;
    memset(ch.upd[1].hash, 0x42, 32);
    memcpy(in, &ch, sizeof ch);
    CHECK(round_trip(sizeof ch));
    CHECK(gz_sparse_encode(GZ_LAYOUT_CHE, (const uint8_t *)&ch, sizeof ch, enc, sizeof enc, &len) == GZ_OK);
    CHECK(len < sizeof ch / 20);
    memset(&pay, 0, sizeof pay);
    pay.magic = 0x50415931u;
    pay.role = 1;
    pay.seq = 1234;
    memset(pay.instance, 0x99, 32);
    pay.inv[3].used = 1;
    memset(&pay.outp[5], 0x3c, 64);   /* a freed slot's stale bytes: kept byte for byte */
    memcpy(in, &pay, sizeof pay);
    CHECK(round_trip(sizeof pay));
    CHECK(gz_sparse_encode(GZ_LAYOUT_PAY, (const uint8_t *)&pay, sizeof pay, enc, sizeof enc, &len) == GZ_OK);
    {
        static gz_pay_persist_t back;
        memset(&back, 0xee, sizeof back);
        CHECK(gz_sparse_decode((gz_bytes_t){enc, len}, GZ_LAYOUT_PAY, (uint8_t *)&back, sizeof back, NULL, NULL) ==
              GZ_OK);
        CHECK(memcmp(&back, &pay, sizeof pay) == 0);
    }
}

/* A hand-made encoding: tag, size, then the given bytes. */
static size_t make(uint8_t *b, uint64_t tag, uint64_t size, const uint8_t *rest, size_t n)
{
    size_t at = 8;
    gz_put_u64(b, tag);
    at += gz_bigsize_put(size, b + at);
    memcpy(b + at, rest, n);
    return at + n;
}

/* Refused with `want`, the output not touched. */
static int refused(const uint8_t *b, size_t n, size_t size, gz_status_t want)
{
    memset(out, 0xaa, sizeof out);
    memcpy(ref, out, sizeof out);
    return gz_sparse_decode((gz_bytes_t){b, n}, TAG, out, size, NULL, NULL) == want &&
           memcmp(out, ref, sizeof out) == 0;
}

static void test_malformed(void)
{
    uint8_t b[64];
    size_t n;
    /* the good one these are made from: 10 bytes, a run of 2 at 3, tail 5 */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1, 0xa2, 5}, 6);
    memset(out, 0xaa, sizeof out);
    CHECK(gz_sparse_decode((gz_bytes_t){b, n}, TAG, out, 10, NULL, NULL) == GZ_OK);
    CHECK(out[3] == 0xa1 && out[4] == 0xa2 && out[0] == 0 && out[9] == 0 && out[10] == 0xaa);
    /* a run past the end */
    n = make(b, TAG, 10, (const uint8_t[]){1, 9, 2, 0xa1, 0xa2, 0}, 6);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    n = make(b, TAG, 10, (const uint8_t[]){1, 11, 1, 0xa1, 0}, 5);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* a run one byte past the end, its tail what the wrapped count would need. Kills sparse-run-past-end. */
    n = make(b, TAG, 10, (const uint8_t[]){1, 9, 2, 0xa1, 0xa2, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
             14);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* a len of 0, its tail counted with the skip and without. Kills sparse-len-zero. */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 0, 7}, 4);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 0, 10}, 4);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* bytes left after the tail. Kills sparse-trailing-taken. */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1, 0xa2, 5, 0}, 7);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* a short fill: runs and tail end before the size. Kills sparse-tail-unchecked. */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1, 0xa2, 4}, 6);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    n = make(b, TAG, 10, (const uint8_t[]){0, 9}, 2);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* ... and a tail past it */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1, 0xa2, 6}, 6);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* the tail missing; the literal bytes cut short; the run count above what follows */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1, 0xa2}, 5);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1}, 4);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    n = make(b, TAG, 10, (const uint8_t[]){2, 3, 2, 0xa1, 0xa2, 5}, 6);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    /* a BigSize not minimally encoded: the tail as 0xfd 0x00 0x05, the size as 0xfd 0x00 0x0a */
    n = make(b, TAG, 10, (const uint8_t[]){1, 3, 2, 0xa1, 0xa2, 0xfd, 0, 5}, 8);
    CHECK(refused(b, n, 10, GZ_ERR_CORRUPT));
    gz_put_u64(b, TAG);
    memcpy(b + 8, (const uint8_t[]){0xfd, 0, 10, 0, 10}, 5);
    CHECK(refused(b, 13, 10, GZ_ERR_CORRUPT));
    /* shorter than its header */
    CHECK(refused(b, 7, 10, GZ_ERR_CORRUPT));
    CHECK(refused(b, 8, 10, GZ_ERR_CORRUPT));
    CHECK(refused(b, 0, 10, GZ_ERR_CORRUPT));
    /* a NULL argument */
    CHECK(gz_sparse_decode((gz_bytes_t){b, n}, TAG, NULL, 10, NULL, NULL) == GZ_ERR_ARGUMENT);
    CHECK(gz_sparse_encode(TAG, NULL, 10, b, sizeof b, &n) == GZ_ERR_ARGUMENT);
    /* the encoder never writes past its room */
    {
        size_t len = 0, at;
        memset(in, 0x5c, 100);
        CHECK(gz_sparse_encode(TAG, in, 100, enc, sizeof enc, &len) == GZ_OK);
        for (at = 0; at < len; at++) {
            size_t l2 = 7;
            memset(enc, 0xcd, sizeof enc);
            CHECK(gz_sparse_encode(TAG, in, 100, enc, at, &l2) == GZ_ERR_NO_SPACE && l2 == 7 && enc[at] == 0xcd);
        }
    }
}

/* T1.6, codec: another struct's encoding. */
static void test_version(void)
{
    size_t len = 0, n = 4096;
    uint64_t found = 0, fsize = 0;
    for (size_t i = 0; i < n; i++) in[i] = (uint8_t)(i % 7 == 0 ? i : 0);
    /* a smaller struct (sizeof - 8) and a larger one (sizeof + 8), each a valid encoding, refused version and
     * not corrupt, the output untouched. Kills sparse-size-unchecked and sparse-size-as-corrupt. */
    CHECK(gz_sparse_encode(TAG, in, n - 8, enc, sizeof enc, &len) == GZ_OK);
    CHECK(refused(enc, len, n, GZ_ERR_VERSION));
    CHECK(gz_sparse_decode((gz_bytes_t){enc, len}, TAG, out, n, &found, &fsize) == GZ_ERR_VERSION);
    CHECK(found == TAG && fsize == n - 8);
    CHECK(gz_sparse_encode(TAG, in, n + 8, enc, sizeof enc, &len) == GZ_OK);
    CHECK(refused(enc, len, n, GZ_ERR_VERSION));
    /* the right size, the tag with one bit flipped: every bit, refused version and not corrupt. Kills
     * sparse-layout-unchecked and sparse-layout-as-corrupt. */
    CHECK(gz_sparse_encode(TAG, in, n, enc, sizeof enc, &len) == GZ_OK);
    CHECK(gz_sparse_decode((gz_bytes_t){enc, len}, TAG, out, n, NULL, NULL) == GZ_OK);   /* the good one decodes */
    for (int bit = 0; bit < 64; bit++) {
        enc[7 - bit / 8] ^= (uint8_t)(1u << (bit % 8));
        CHECK(refused(enc, len, n, GZ_ERR_VERSION));
        CHECK(gz_sparse_decode((gz_bytes_t){enc, len}, TAG, out, n, &found, NULL) == GZ_ERR_VERSION &&
              found == (TAG ^ ((uint64_t)1 << bit)));
        enc[7 - bit / 8] ^= (uint8_t)(1u << (bit % 8));
    }
    /* a malformed run is still corruption */
    {
        uint8_t b[32];
        size_t m = make(b, TAG, 10, (const uint8_t[]){1, 3, 0, 7}, 4);
        CHECK(refused(b, m, 10, GZ_ERR_CORRUPT));
    }
    /* the generated tags are distinct and are their structs' sizes */
    CHECK(GZ_LAYOUT_CHE != GZ_LAYOUT_PAY);
    CHECK(GZ_LAYOUT_CHE_SIZE == sizeof(gz_che_persist_t) && GZ_LAYOUT_PAY_SIZE == sizeof(gz_pay_persist_t));
}

/* The writer's self-check (gz_sparse_check) and the header reader: an
 * encoding of the snapshot passes; any other snapshot fails, at a byte of a
 * run, inside a skipped gap or in the tail. */
static void test_check(void)
{
    size_t len = 0, n = 3000;
    uint64_t tag = 0, sz = 0;
    for (size_t i = 0; i < n; i++) in[i] = (uint8_t)((i / 50) % 3 == 0 ? (i | 1) : 0);
    CHECK(gz_sparse_encode(TAG, in, n, enc, sizeof enc, &len) == GZ_OK);
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG, in, n) == GZ_OK);
    CHECK(gz_sparse_header((gz_bytes_t){enc, len}, &tag, &sz) == GZ_OK && tag == TAG && sz == n);
    CHECK(gz_sparse_header((gz_bytes_t){enc, 7}, &tag, &sz) == GZ_ERR_CORRUPT);
    in[0] ^= 0x40;   /* a byte of a run. Kills sparse-check-literals-unchecked. */
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG, in, n) == GZ_ERR_CORRUPT);
    in[0] ^= 0x40;
    in[75] = 1;      /* inside a skipped gap. Kills sparse-check-gap-unchecked. */
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG, in, n) == GZ_ERR_CORRUPT);
    in[75] = 0;
    in[n - 1] = 1;   /* in the tail. Kills sparse-check-tail-unchecked. */
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG, in, n) == GZ_ERR_CORRUPT);
    in[n - 1] = 0;
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG, in, n) == GZ_OK);
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG ^ 1u, in, n) == GZ_ERR_VERSION);
    CHECK(gz_sparse_check((gz_bytes_t){enc, len}, TAG, in, n - 8) == GZ_ERR_VERSION);
    CHECK(gz_sparse_check((gz_bytes_t){enc, len - 1}, TAG, in, n) == GZ_ERR_CORRUPT);
}

int main(void)
{
    RUN_COUNTED(test_round_trips);
    RUN_COUNTED(test_real_structs);
    RUN_COUNTED(test_malformed);
    RUN_COUNTED(test_version);
    RUN_COUNTED(test_check);
    return check_done();
}

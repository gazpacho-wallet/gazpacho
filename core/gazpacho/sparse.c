/* Sparse snapshots: gazpacho/sparse.h. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/sparse.h"
#include "gazpacho/envelope.h"
#include <string.h>

/* A zero gap shorter than this is kept inside the run around it: a new run
 * costs a skip and a len (2 bytes at least). */
#define SPARSE_GAP 3u

static int put_bs(uint8_t *out, size_t cap, size_t *at, uint64_t v)
{
    uint8_t b[9];
    size_t n = gz_bigsize_put(v, b);
    if (*at > cap || n > cap - *at) return 0;
    memcpy(out + *at, b, n);
    *at += n;
    return 1;
}

/* The run starting at or after `from`: its first nonzero byte and its end
 * (exclusive), zero gaps shorter than SPARSE_GAP inside it. 0 if none. */
static int next_run(const uint8_t *in, size_t size, size_t from, size_t *start, size_t *end)
{
    size_t i = from, e;
    while (i < size && in[i] == 0) i++;
    if (i == size) return 0;
    e = i;
    for (;;) {
        size_t z;
        while (e < size && in[e] != 0) e++;
        z = e;
        while (z < size && in[z] == 0 && z - e < SPARSE_GAP) z++;
        /* a short gap followed by another nonzero byte joins the run */
        if (z < size && z - e < SPARSE_GAP && in[z] != 0) {
            e = z;
            continue;
        }
        break;
    }
    *start = i;
    *end = e;
    return 1;
}

gz_status_t gz_sparse_encode(uint64_t layout, const uint8_t *in, size_t size, uint8_t *out, size_t cap,
                             size_t *len)
{
    size_t at = 0, pos, s, e, runs = 0;
    if (!out || !len || (size && !in)) return GZ_ERR_ARGUMENT;
    for (pos = 0; next_run(in, size, pos, &s, &e); pos = e) runs++;
    if (cap < 8) return GZ_ERR_NO_SPACE;
    gz_put_u64(out, layout);
    at = 8;
    if (!put_bs(out, cap, &at, size) || !put_bs(out, cap, &at, runs)) return GZ_ERR_NO_SPACE;
    for (pos = 0; next_run(in, size, pos, &s, &e); pos = e) {
        if (!put_bs(out, cap, &at, s - pos) || !put_bs(out, cap, &at, e - s)) return GZ_ERR_NO_SPACE;
        if (e - s > cap - at) return GZ_ERR_NO_SPACE;
        memcpy(out + at, in + s, e - s);
        at += e - s;
    }
    if (!put_bs(out, cap, &at, size - pos)) return GZ_ERR_NO_SPACE;
    *len = at;
    return GZ_OK;
}

static int get_bs(gz_bytes_t enc, size_t *at, uint64_t *v)
{
    size_t n = gz_bigsize_get(enc.data + *at, enc.len - *at, v);
    if (!n) return 0;
    *at += n;
    return 1;
}

static int zero(const uint8_t *p, uint64_t n)
{
    for (uint64_t i = 0; i < n; i++)
        if (p[i]) return 0;
    return 1;
}

/* Walk the runs from enc[at]: 1 if they and the tail end exactly at `size`
 * with nothing after; with `out`, the literal bytes are copied there; with
 * `ref`, 1 only if the struct they describe is ref[0..size). */
static int walk(gz_bytes_t enc, size_t at, uint64_t runs, size_t size, uint8_t *out, const uint8_t *ref)
{
    uint64_t pos = 0, skip, n, tail;
    for (uint64_t r = 0; r < runs; r++) {
        if (!get_bs(enc, &at, &skip) || !get_bs(enc, &at, &n)) return 0;
        if (n == 0) return 0;                                   /* RULE-SPARSE:LEN_NONZERO */
        if (skip > size - pos || n > size - pos - skip) return 0; /* RULE-SPARSE:RUN_INSIDE */
        if (n > enc.len - at) return 0;
        if (ref && !zero(ref + pos, skip)) return 0;
        pos += skip;
        /* the compare and the copy at one position, so the writer's self-check also checks the reader's
         * arithmetic (review B of #315, L3) */
        if (ref && memcmp(ref + pos, enc.data + at, (size_t)n) != 0) return 0;
        if (out) memcpy(out + pos, enc.data + at, (size_t)n);
        pos += n;
        at += (size_t)n;
    }
    if (!get_bs(enc, &at, &tail)) return 0;
    if (tail != size - pos) return 0;                           /* RULE-SPARSE:TAIL_ENDS */
    if (ref && !zero(ref + pos, tail)) return 0;
    return at == enc.len;                                        /* RULE-SPARSE:NOTHING_AFTER */
}

gz_status_t gz_sparse_header(gz_bytes_t enc, uint64_t *layout, uint64_t *size)
{
    size_t at = 8;
    if (!layout || !size || (enc.len && !enc.data)) return GZ_ERR_ARGUMENT;
    if (enc.len < 8) return GZ_ERR_CORRUPT;
    if (!get_bs(enc, &at, size)) return GZ_ERR_CORRUPT;
    *layout = gz_get_u64(enc.data);
    return GZ_OK;
}

/* The header checked against what the caller expects; *at after `runs`. */
static gz_status_t head(gz_bytes_t enc, uint64_t layout, size_t size, uint64_t *found, uint64_t *found_size,
                        uint64_t *runs, size_t *at)
{
    uint64_t tag, sz;
    if (gz_sparse_header(enc, &tag, &sz) != GZ_OK) return GZ_ERR_CORRUPT;
    if (found) *found = tag;
    if (found_size) *found_size = sz;
    /* Another struct's record: refused before a byte is read into the
     * caller's struct (RULE-SPARSE:LAYOUT, RULE-SPARSE:SIZE) */
    if (tag != layout) return GZ_ERR_VERSION;
    if (sz != (uint64_t)size) return GZ_ERR_VERSION;
    *at = 8 + gz_bigsize_get(enc.data + 8, enc.len - 8, &sz);
    if (!get_bs(enc, at, runs)) return GZ_ERR_CORRUPT;
    return GZ_OK;
}

gz_status_t gz_sparse_decode(gz_bytes_t enc, uint64_t layout, uint8_t *out, size_t size, uint64_t *found,
                             uint64_t *found_size)
{
    size_t at = 0;
    uint64_t runs = 0;
    gz_status_t st;
    if (!out || (enc.len && !enc.data)) return GZ_ERR_ARGUMENT;
    if ((st = head(enc, layout, size, found, found_size, &runs, &at)) != GZ_OK) return st;
    if (!walk(enc, at, runs, size, NULL, NULL)) return GZ_ERR_CORRUPT;
    memset(out, 0, size);                                        /* RULE-SPARSE:ZEROED */
    (void)walk(enc, at, runs, size, out, NULL);
    return GZ_OK;
}

gz_status_t gz_sparse_check(gz_bytes_t enc, uint64_t layout, const uint8_t *ref, size_t size)
{
    size_t at = 0;
    uint64_t runs = 0;
    gz_status_t st;
    if ((size && !ref) || (enc.len && !enc.data)) return GZ_ERR_ARGUMENT;
    if ((st = head(enc, layout, size, NULL, NULL, &runs, &at)) != GZ_OK) return st;
    return walk(enc, at, runs, size, NULL, ref) ? GZ_OK : GZ_ERR_CORRUPT;
}

/* Sparse snapshots (spec/journal.md 9.4; docs/design-2026-12/JOURNAL-STEP1.md
 * 3): a struct saved as bytes, its zero bytes skipped. Pure: no allocation,
 * no state.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * An encoding is, in this order, with nothing implied:
 *   layout  8 bytes, big-endian: the layout tag of the struct it holds
 *           (gazpacho/layout_tags.h);
 *   size    BigSize: the struct's length in bytes;
 *   runs    BigSize: the number of runs that follow;
 *   runs times: skip (BigSize, zero bytes), len (BigSize, at least 1), then
 *           len literal bytes;
 *   tail    BigSize: the zero bytes after the last run (0 when the last run
 *           ends the struct).
 * Every BigSize is minimally encoded. The encoder never writes a skip of 0
 * between runs, a zero byte in a run where a gap of 3 or more would do, or a
 * gap shorter than that; the decoder accepts them, as they still describe
 * every byte exactly (nothing truncated or misplaced; review B of #315, N2). */
#ifndef GAZPACHO_SPARSE_H
#define GAZPACHO_SPARSE_H

#include "gazpacho/types.h"

/* The longest encoding of a struct of `size` bytes: the 8-byte tag, three
 * BigSizes of the header and tail, and at most one byte more than the struct
 * for every 64 of it (a run's len costs 1 byte below 253 and is paid for by a
 * skip of at least 3 zero bytes; gz_sparse_encode merges shorter gaps). */
#define GZ_SPARSE_MAX(size) ((size_t)(size) + (size_t)(size) / 64u + 64u)

/* Encode in[0..size) with tag `layout` to out[0..cap). GZ_OK and the length in
 * *len; GZ_ERR_ARGUMENT for a NULL argument; GZ_ERR_NO_SPACE if it does not
 * fit (out's contents then unspecified, *len untouched). */
gz_status_t gz_sparse_encode(uint64_t layout, const uint8_t *in, size_t size, uint8_t *out, size_t cap,
                             size_t *len);

/* Decode `enc` into out[0..size), a struct of tag `layout`. The whole encoding
 * is checked before a byte of out is written; out is then zeroed and filled.
 *   GZ_OK;
 *   GZ_ERR_VERSION: written by another version: a tag other than `layout`, or
 *     a size other than `size` (smaller or larger). *found (if not NULL) is
 *     the tag found, *found_size the size found;
 *   GZ_ERR_CORRUPT: malformed: shorter than its header, a BigSize not
 *     minimal, a len of 0, a run or the tail past the size, runs and tail not
 *     ending exactly at the size, a byte left after the tail;
 *   GZ_ERR_ARGUMENT for a NULL argument.
 * On anything but GZ_OK, out is untouched. */
gz_status_t gz_sparse_decode(gz_bytes_t enc, uint64_t layout, uint8_t *out, size_t size, uint64_t *found,
                             uint64_t *found_size);

/* The header of `enc`: its tag and size. GZ_OK; GZ_ERR_CORRUPT if it is
 * shorter than its tag or its size is not a minimal BigSize. */
gz_status_t gz_sparse_header(gz_bytes_t enc, uint64_t *layout, uint64_t *size);

/* The writer's self-check (spec/journal.md 9.4): GZ_OK if `enc` is a valid
 * encoding of tag `layout` and length `size` that decodes to exactly
 * ref[0..size); otherwise what gz_sparse_decode returns for it, or
 * GZ_ERR_CORRUPT if it decodes to other bytes. Writes nothing. */
gz_status_t gz_sparse_check(gz_bytes_t enc, uint64_t layout, const uint8_t *ref, size_t size);

#endif

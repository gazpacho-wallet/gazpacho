#ifndef GAZPACHO_PSET_H
#define GAZPACHO_PSET_H

/* A participant set: 256 bits, participant j at byte j / 8, bit j % 8 (the
 * layout of exit_plan's owed bitmap; GZ_TREE_MAX_MEMBERS is 256 too). It
 * replaces the uint32_t participant masks of the signing engine and the node
 * (docs/design-2026-12/SIGNING-64.md 7.1, D-s2bspec-1), so that a round may
 * hold more than 32 participants. A plain value: copy it, compare it with
 * gz_pset_eq. An index at or above GZ_PSET_BITS is never a member: adding it
 * changes nothing, asking for it says no. The bytes are also the journal's
 * 32-byte form (round_ended field 8, gz_pset_put). */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define GZ_PSET_BITS  256u
#define GZ_PSET_BYTES (GZ_PSET_BITS / 8u)

typedef struct { uint8_t b[GZ_PSET_BYTES]; } gz_pset_t;

/* memset, not a loop: gcc 15 reads the inlined loop as a write past b (a -Wstringop-overflow false
 * positive, review A of #268, B-1). */
static inline void gz_pset_clear(gz_pset_t *s)
{
    memset(s->b, 0, sizeof s->b);
}

static inline void gz_pset_add(gz_pset_t *s, unsigned j)
{
    if (j < GZ_PSET_BITS) s->b[j / 8u] = (uint8_t)(s->b[j / 8u] | 1u << (j % 8u));
}

static inline void gz_pset_del(gz_pset_t *s, unsigned j)
{
    if (j < GZ_PSET_BITS) s->b[j / 8u] = (uint8_t)(s->b[j / 8u] & ~(1u << (j % 8u)));
}

static inline int gz_pset_has(const gz_pset_t *s, unsigned j)
{
    return j < GZ_PSET_BITS && (s->b[j / 8u] >> (j % 8u) & 1u);
}

/* The set of one participant. */
static inline gz_pset_t gz_pset_one(unsigned j)
{
    gz_pset_t s;
    gz_pset_clear(&s);
    gz_pset_add(&s, j);
    return s;
}

/* Participants 0 .. n - 1 (all GZ_PSET_BITS for n at or above it). */
static inline gz_pset_t gz_pset_first(unsigned n)
{
    gz_pset_t s;
    gz_pset_clear(&s);
    for (unsigned j = 0; j < n && j < GZ_PSET_BITS; j++) gz_pset_add(&s, j);
    return s;
}

static inline unsigned gz_pset_count(const gz_pset_t *s)
{
    unsigned n = 0;
    for (unsigned j = 0; j < GZ_PSET_BITS; j++) n += (unsigned)gz_pset_has(s, j);
    return n;
}

static inline int gz_pset_empty(const gz_pset_t *s)
{
    uint8_t any = 0;
    for (unsigned k = 0; k < GZ_PSET_BYTES; k++) any = (uint8_t)(any | s->b[k]);
    return any == 0;
}

static inline int gz_pset_eq(const gz_pset_t *a, const gz_pset_t *b)
{
    uint8_t d = 0;
    for (unsigned k = 0; k < GZ_PSET_BYTES; k++) d = (uint8_t)(d | (a->b[k] ^ b->b[k]));
    return d == 0;
}

/* a with every member of b taken out. */
static inline gz_pset_t gz_pset_andnot(const gz_pset_t *a, const gz_pset_t *b)
{
    gz_pset_t s;
    for (unsigned k = 0; k < GZ_PSET_BYTES; k++) s.b[k] = (uint8_t)(a->b[k] & ~b->b[k]);
    return s;
}

/* The lowest member, or -1 for the empty set. */
static inline int gz_pset_lowest(const gz_pset_t *s)
{
    for (unsigned j = 0; j < GZ_PSET_BITS; j++)
        if (gz_pset_has(s, j)) return (int)j;
    return -1;
}

/* Participants 0 .. 31 as the pre-2b uint32_t mask (bit j = participant j). */
static inline uint32_t gz_pset_low32(const gz_pset_t *s)
{
    uint32_t v = 0;
    for (unsigned j = 0; j < 32u; j++) v |= (uint32_t)gz_pset_has(s, j) << j;
    return v;
}

/* The set of a pre-2b uint32_t mask. */
static inline gz_pset_t gz_pset_of_u32(uint32_t v)
{
    gz_pset_t s;
    gz_pset_clear(&s);
    for (unsigned j = 0; j < 32u; j++)
        if (v >> j & 1u) gz_pset_add(&s, j);
    return s;
}

/* The journal's form of a set (round_ended field 8, journal.md 9): the pre-2b
 * u32 (big-endian, bit j = participant j) when no member is at or above 32, so
 * a journal of 32 participants or fewer keeps its bytes; else the 32 bytes of
 * the set. Writes the form into out (GZ_PSET_BYTES) and returns its length. */
static inline size_t gz_pset_put(const gz_pset_t *s, uint8_t out[GZ_PSET_BYTES])
{
    uint8_t high = 0;
    for (unsigned k = 4; k < GZ_PSET_BYTES; k++) high = (uint8_t)(high | s->b[k]);
    if (high) {
        for (unsigned k = 0; k < GZ_PSET_BYTES; k++) out[k] = s->b[k];
        return GZ_PSET_BYTES;
    }
    uint32_t v = gz_pset_low32(s);
    out[0] = (uint8_t)(v >> 24); out[1] = (uint8_t)(v >> 16); out[2] = (uint8_t)(v >> 8); out[3] = (uint8_t)v;
    return 4;
}

/* Reads either form gz_pset_put writes: 4 bytes (the pre-2b u32, read as
 * participants 0 .. 31) or 32. Any other length: 0 (refused). The 32-byte
 * form with no member at or above 32 is refused as well: the writer never
 * makes it, so it is not the engine's. 1 when read. */
static inline int gz_pset_get(gz_pset_t *s, const uint8_t *v, size_t len)
{
    if (len == 4) {
        *s = gz_pset_of_u32((uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3]);
        return 1;
    }
    if (len != GZ_PSET_BYTES) return 0;
    uint8_t high = 0;
    for (unsigned k = 4; k < GZ_PSET_BYTES; k++) high = (uint8_t)(high | v[k]);
    if (!high) return 0;
    for (unsigned k = 0; k < GZ_PSET_BYTES; k++) s->b[k] = v[k];
    return 1;
}

#endif

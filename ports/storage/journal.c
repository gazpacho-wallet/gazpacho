/* The storage journal. See journal.h and spec/journal.md (draft 3's crash
 * logic; the salted clear format, a stand-in that will not ship). */
#if defined(__linux__)
#define _GNU_SOURCE /* O_DIRECT */
#endif
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "journal.h"

#include <errno.h>
#include <stdatomic.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

const uint8_t gz_journal_chain_signet[32] = {
    0xf6, 0x1e, 0xee, 0x3b, 0x63, 0xa3, 0x80, 0xa4, 0x77, 0xa0, 0x63, 0xaf, 0x32, 0xb2, 0xbb, 0xc9,
    0x7c, 0x9f, 0xf9, 0xf0, 0x1f, 0x2c, 0x42, 0x25, 0xe9, 0x73, 0x98, 0x81, 0x08, 0x00, 0x00, 0x00};
const uint8_t gz_journal_chain_mainnet[32] = {
    0x6f, 0xe2, 0x8c, 0x0a, 0xb6, 0xf1, 0xb3, 0x72, 0xc1, 0xa6, 0xa2, 0x46, 0xae, 0x63, 0xf7, 0x4f,
    0x93, 0x1e, 0x83, 0x65, 0xe1, 0x5a, 0x08, 0x9c, 0x68, 0xd6, 0x19, 0x00, 0x00, 0x00, 0x00, 0x00};

static const uint8_t MAGIC[8] = {'G', 'Z', 'J', 'O', 'U', 'R', 'N', 'S'}; /* S: salted */
static const uint8_t GUARD_MAGIC[8] = {'G', 'Z', 'G', 'U', 'A', 'R', 'D', '1'};

const char *gz_journal_status_name(gz_journal_status_t s)
{
    static const char *const names[] = {
        "ok", "argument", "io", "locked", "header", "network", "corrupt", "order",
        "unknown_record", "full", "too_large", "sequence", "guard", "no_memory", "failed", "marker",
        "incarnation", "behind", "possibly_old", "not_this_wallet"};
    return (unsigned)s < sizeof names / sizeof names[0] ? names[s] : "?";
}

/* --- bytes ---------------------------------------------------------------- */

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) << 32 | get32(p + 4); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)(v >> 32)); put32(p + 4, (uint32_t)v); }

/* --- the entry codec ------------------------------------------------------
 * Everything that knows how the header and an entry are framed and protected
 * is in this section, and nothing outside it reads or writes a frame's own
 * bytes: the scan, the writer and the reader call frame_seal, frame_open,
 * frame_mark_candidate, header_seal and header_open. This is the clear
 * format (spec/journal.md 2.1 and 3): a clear payload, and a 16-byte check
 * SHA-256(salt || u64 offset || frame) truncated, where `salt` is 32 random
 * bytes written once in the header and `offset` the frame's own position in
 * the file. The salt and the offset bind every entry to this file and this
 * place, so bytes a peer chose (inside a record) cannot form a valid entry or
 * sync mark that the scan would accept (review of PR 29, H1). The encrypted
 * format of spec/storage-encryption.md (5.3, 5.4) is meant to replace this
 * section alone; the crash logic around it does not change. */

#define FRAME_HEAD 21u    /* length, kind, incarnation, sequence */
#define FRAME_TAIL GZ_JOURNAL_CHECK_LEN
#define SMALL_PAYLOAD 8u  /* incarnation entry and sync mark */
#define SMALL_LENGTH (FRAME_HEAD - 4 + SMALL_PAYLOAD) /* their `length`: 25 */
#define SMALL_MAX 128u    /* room for one in any format (a sealed table's mark_size is checked) */
#define HEADER_BODY (8u + 32u + GZ_JOURNAL_SALT_LEN)  /* magic, chain, salt */

/* SHA-256 (FIPS 180-4), incremental, on the stack: the journal's checks
 * must not allocate. A check that could fail for want of memory would let a
 * save write an entry its own reader refuses, or make an open call a good
 * journal corrupt (re-confirmation review of PR 29, N1); the one-shot SHA-256
 * of the imported library goes through OpenSSL's EVP, which allocates. The
 * vectors of spec section 11 and the independent Python reader check it, and
 * tests/journal/test_journal_sha.c directly (the NIST vectors, split updates). */
typedef struct {
    uint32_t h[8];
    uint8_t buf[64];
    size_t used;
    uint64_t total;
} sha_t;

static uint32_t ror32(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

static void sha_block(uint32_t h[8], const uint8_t p[64])
{
    static const uint32_t K[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
    uint32_t w[64], a, b, c, d, e, f, g, k;
    for (unsigned i = 0; i < 16; i++) w[i] = get32(p + 4 * i);
    for (unsigned i = 16; i < 64; i++) {
        uint32_t s0 = ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; k = h[7];
    for (unsigned i = 0; i < 64; i++) {
        uint32_t t1 = k + (ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        k = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
}

static void sha_init(sha_t *s)
{
    static const uint32_t iv[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                   0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    memcpy(s->h, iv, sizeof iv);
    s->used = 0;
    s->total = 0;
}

static void sha_update(sha_t *s, const uint8_t *d, size_t len)
{
    if (!len) return; /* nothing to add; `d` may be null, which memcpy must never be given */
    s->total += len;
    if (s->used) {
        size_t take = 64 - s->used < len ? 64 - s->used : len;
        memcpy(s->buf + s->used, d, take);
        s->used += take;
        d += take;
        len -= take;
        if (s->used < 64) return;
        sha_block(s->h, s->buf);
        s->used = 0;
    }
    for (; len >= 64; d += 64, len -= 64) sha_block(s->h, d);
    if (len) memcpy(s->buf, d, len);
    s->used = len;
}

static void sha_final(sha_t *s, uint8_t out[32])
{
    uint8_t pad[72] = {0x80};
    uint64_t bits = s->total * 8;
    size_t n = (s->used < 56 ? 56 : 120) - s->used;
    put64(pad + n, bits);
    sha_update(s, pad, n + 8);
    for (int i = 0; i < 8; i++) put32(out + 4 * i, s->h[i]);
}

static void sha256_of(const uint8_t *d, size_t len, uint8_t out[32])
{
    sha_t s;
    sha_init(&s);
    sha_update(&s, d, len);
    sha_final(&s, out);
}

/* The check of a frame: SHA-256(salt || u64 offset || frame[0..len)), the
 * first GZ_JOURNAL_CHECK_LEN bytes. Hashed in place: no copy, no allocation,
 * so it cannot fail. */
void gz_journal_entry_check(const uint8_t salt[GZ_JOURNAL_SALT_LEN], uint64_t offset, const uint8_t *frame,
                            size_t len, uint8_t out[GZ_JOURNAL_CHECK_LEN])
{
    uint8_t off[8], h[32];
    sha_t s;
    put64(off, offset);
    sha_init(&s);
    sha_update(&s, salt, GZ_JOURNAL_SALT_LEN);
    sha_update(&s, off, sizeof off);
    if (len) sha_update(&s, frame, len);
    sha_final(&s, h);
    memcpy(out, h, GZ_JOURNAL_CHECK_LEN);
}

static int check_ok(const uint8_t *salt, uint64_t offset, const uint8_t *frame, size_t len, const uint8_t *check)
{
    uint8_t c[GZ_JOURNAL_CHECK_LEN];
    gz_journal_entry_check(salt, offset, frame, len, c);
    return memcmp(c, check, GZ_JOURNAL_CHECK_LEN) == 0;
}

/* The 8-byte check of the side files (guard, restore marker): their own
 * formats, not journal entries. */
static void check8(const uint8_t *data, size_t len, uint8_t out[8])
{
    uint8_t h[32];
    sha256_of(data, len, h);
    memcpy(out, h, 8);
}
static int check8_ok(const uint8_t *data, size_t len, const uint8_t *check)
{
    uint8_t c[8];
    check8(data, len, c);
    return memcmp(c, check, 8) == 0;
}

/* Where the caller writes the payload before frame_seal. */
static uint8_t *frame_payload(uint8_t *out) { return out + FRAME_HEAD; }

/* Complete the frame whose payload is already at frame_payload(out), to sit
 * at file offset `offset`; returns its size in the file. */
static size_t frame_seal(uint8_t *out, const uint8_t *salt, uint8_t kind, uint64_t incarnation,
                         uint64_t sequence, size_t payload_len, uint64_t offset)
{
    put32(out, (uint32_t)(FRAME_HEAD - 4 + payload_len));
    out[4] = kind;
    put64(out + 5, incarnation);
    put64(out + 13, sequence);
    gz_journal_entry_check(salt, offset, out, FRAME_HEAD + payload_len, out + FRAME_HEAD + payload_len);
    return FRAME_HEAD + payload_len + FRAME_TAIL;
}

typedef struct {
    uint8_t kind;
    uint64_t incarnation, sequence, value;
    const uint8_t *payload;
    size_t payload_len;
    uint64_t size;   /* bytes in the file */
} entry_t;

/* Which format a scan or a writer uses. Clear: `salt` (the file's). Sealed:
 * `seal`, and `buf[0..cap)` to open one payload into (an entry's payload
 * then points there, valid until the next frame is opened). */
typedef struct {
    const gz_journal_seal_t *seal;
    const uint8_t *salt;
    uint8_t *buf;
    size_t cap;
} codec_t;

/* 1 if `q[0..avail)`, at file offset `offset`, starts with an intact frame:
 * length in bounds and right for its kind, enough bytes, known kind, check
 * correct for this file's salt and this offset. Fills `*e`, the payload
 * pointing into `q`. `e->size` is set as soon as the length is known, even
 * when the frame then proves invalid. Sealed: the table opens it, the
 * payload into the codec's buffer. */
static int frame_open(const uint8_t *q, uint64_t avail, uint64_t offset, const codec_t *c, entry_t *e)
{
    if (c->seal) {
        gz_journal_frame_t f;
        memset(&f, 0, sizeof f);
        if (!c->seal->frame_open(c->seal->ctx, q, avail, offset, &f, c->buf, c->cap)) return 0;
        if (f.kind < GZ_JOURNAL_KIND_INCARNATION || f.kind > GZ_JOURNAL_KIND_MARK || f.size > avail ||
            f.payload_len > c->cap || (f.kind != GZ_JOURNAL_KIND_BATCH && f.payload_len != SMALL_PAYLOAD) ||
            f.payload_len < 4)
            return 0;
        e->size = f.size;
        e->kind = f.kind;
        e->incarnation = f.incarnation;
        e->sequence = f.sequence;
        e->payload = c->buf;
        e->payload_len = f.payload_len;
        return 1;
    }
    const uint8_t *salt = c->salt;
    if (avail < 4) return 0;
    uint32_t length = get32(q);
    if (length < GZ_JOURNAL_ENTRY_MIN || length > GZ_JOURNAL_ENTRY_MAX) return 0;
    if (avail - 4 < (uint64_t)length + FRAME_TAIL) return 0;
    e->size = 4 + (uint64_t)length + FRAME_TAIL;
    e->kind = q[4];
    if (e->kind < GZ_JOURNAL_KIND_INCARNATION || e->kind > GZ_JOURNAL_KIND_MARK) return 0;
    if (e->kind != GZ_JOURNAL_KIND_BATCH && length != SMALL_LENGTH) return 0;
    if (!check_ok(salt, offset, q, 4 + (size_t)length, q + 4 + length)) return 0;
    e->incarnation = get64(q + 5);
    e->sequence = get64(q + 13);
    e->payload = q + FRAME_HEAD;
    e->payload_len = length - (FRAME_HEAD - 4);
    return 1;
}

/* A cheap test before frame_open when searching for a sync mark: 1 if a
 * mark-sized frame of kind 3 could start at `q`. */
static int frame_mark_candidate(const uint8_t *q, uint64_t avail, const codec_t *c)
{
    if (c->seal)
        return avail >= c->seal->mark_size && get32(q) == c->seal->mark_length && q[4] == GZ_JOURNAL_KIND_MARK;
    return avail >= GZ_JOURNAL_MARK_LEN && get32(q) == SMALL_LENGTH && q[4] == GZ_JOURNAL_KIND_MARK;
}

/* Bytes of an incarnation entry or a sync mark in this format. */
static uint64_t codec_mark_size(const codec_t *c) { return c->seal ? c->seal->mark_size : GZ_JOURNAL_MARK_LEN; }

/* The size in the file of a batch whose clear encoding has `clear_size`
 * bytes (gz_journal_batch_size). */
static uint64_t codec_batch_size(const codec_t *c, uint64_t clear_size)
{
    if (!c->seal || clear_size == 0) return clear_size;
    return clear_size - (FRAME_HEAD + FRAME_TAIL) + c->seal->overhead;
}

static size_t header_seal(uint8_t out[GZ_JOURNAL_HEADER_LEN], const uint8_t chain[32], const uint8_t *salt)
{
    uint8_t h[32];
    memcpy(out, MAGIC, 8);
    memcpy(out + 8, chain, 32);
    memcpy(out + 40, salt, GZ_JOURNAL_SALT_LEN);
    sha256_of(out, HEADER_BODY, h);
    memcpy(out + HEADER_BODY, h, GZ_JOURNAL_CHECK_LEN);
    return GZ_JOURNAL_HEADER_LEN;
}

/* GZ_JOURNAL_OK, ERR_HEADER (short, magic, check) or ERR_NETWORK. On OK,
 * *salt points at the file's salt. */
static gz_journal_status_t header_open(const uint8_t *d, size_t len, const uint8_t chain[32], const uint8_t **salt)
{
    uint8_t h[32];
    if (len < GZ_JOURNAL_HEADER_LEN || memcmp(d, MAGIC, 8) != 0) return GZ_JOURNAL_ERR_HEADER;
    sha256_of(d, HEADER_BODY, h);
    if (memcmp(h, d + HEADER_BODY, GZ_JOURNAL_CHECK_LEN) != 0) return GZ_JOURNAL_ERR_HEADER;
    if (memcmp(d + 8, chain, 32) != 0) return GZ_JOURNAL_ERR_NETWORK;
    *salt = d + 40;
    return GZ_JOURNAL_OK;
}

/* --- encoders, on top of the codec ---------------------------------------- */

static size_t encode_small_at(uint8_t *out, const uint8_t *salt, uint8_t kind, uint64_t incarnation,
                              uint64_t value, uint64_t offset)
{
    put64(frame_payload(out), value);
    return frame_seal(out, salt, kind, incarnation, 0, SMALL_PAYLOAD, offset);
}

/* A batch's payload (spec 3.2) into pl; returns its length. */
static size_t encode_payload(uint8_t *pl, const gz_record_t *records, size_t n)
{
    size_t p = 4;
    put32(pl, (uint32_t)n);
    for (size_t i = 0; i < n; i++) {
        put32(pl + p, records[i].type);
        put32(pl + p + 4, (uint32_t)records[i].bytes.len);
        p += 8;
        if (records[i].bytes.len) memcpy(pl + p, records[i].bytes.data, records[i].bytes.len);
        p += records[i].bytes.len;
    }
    return p;
}

static size_t encode_batch_at(uint8_t *out, const uint8_t *salt, gz_batch_id_t id, const gz_record_t *records,
                              size_t n, uint64_t offset)
{
    size_t p = encode_payload(frame_payload(out), records, n);
    return frame_seal(out, salt, GZ_JOURNAL_KIND_BATCH, id.incarnation, id.sequence, p, offset);
}

/* A wipe the compiler keeps: a sealed batch's clear payload. */
static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

/* An incarnation entry or a sync mark for `offset`, in the codec's format,
 * into out (codec_mark_size bytes). Returns its size, 0 if sealing failed
 * (the table's random source: a storage failure, storage 7 rule 5). */
static size_t codec_small(const codec_t *c, uint8_t *out, uint8_t kind, uint64_t incarnation, uint64_t value,
                          uint64_t offset)
{
    if (!c->seal) return encode_small_at(out, c->salt, kind, incarnation, value, offset);
    uint8_t pl[SMALL_PAYLOAD];
    put64(pl, value);
    if (c->seal->frame_seal(c->seal->ctx, offset, kind, incarnation, 0, pl, SMALL_PAYLOAD, out) != 0) return 0;
    return c->seal->mark_size;
}

/* A batch entry for `offset` into out (codec_batch_size bytes). Returns its
 * size, 0 on a failure (memory, the random source). */
static size_t codec_batch(const codec_t *c, uint8_t *out, gz_batch_id_t id, const gz_record_t *records, size_t n,
                          uint64_t offset, uint64_t clear_size)
{
    if (!c->seal) return encode_batch_at(out, c->salt, id, records, n, offset);
    size_t plen = (size_t)(clear_size - FRAME_HEAD - FRAME_TAIL);
    uint8_t *pl = malloc(plen);
    if (!pl) return 0;
    encode_payload(pl, records, n);
    int ok = c->seal->frame_seal(c->seal->ctx, offset, GZ_JOURNAL_KIND_BATCH, id.incarnation, id.sequence, pl, plen,
                                 out) == 0;
    wipe(pl, plen);
    free(pl);
    return ok ? plen + c->seal->overhead : 0;
}

size_t gz_journal_encode_header(uint8_t out[GZ_JOURNAL_HEADER_LEN], const uint8_t chain[32],
                                const uint8_t salt[GZ_JOURNAL_SALT_LEN])
{
    return header_seal(out, chain, salt);
}

size_t gz_journal_encode_small(uint8_t out[GZ_JOURNAL_MARK_LEN], const uint8_t salt[GZ_JOURNAL_SALT_LEN],
                               uint64_t offset, uint8_t kind, uint64_t incarnation, uint64_t value)
{
    return encode_small_at(out, salt, kind, incarnation, value, offset);
}

uint64_t gz_journal_batch_size(const gz_record_t *records, size_t n)
{
    uint64_t payload = 4;
    for (size_t i = 0; i < n; i++) {
        if (records[i].bytes.len > GZ_JOURNAL_ENTRY_MAX) return 0;
        payload += 8 + (uint64_t)records[i].bytes.len;
        if (FRAME_HEAD - 4 + payload > GZ_JOURNAL_ENTRY_MAX) return 0;
    }
    return FRAME_HEAD + payload + FRAME_TAIL;
}

size_t gz_journal_encode_batch(uint8_t *out, const uint8_t salt[GZ_JOURNAL_SALT_LEN], uint64_t offset,
                               gz_batch_id_t id, const gz_record_t *records, size_t n)
{
    return encode_batch_at(out, salt, id, records, n, offset);
}

/* --- reading -------------------------------------------------------------- */

int gz_journal_type_known(uint32_t type)
{
    static const uint32_t known[] = {
        0x00040002, 0x00040004, 0x00040006, 0x0004000a, 0x0004000c, 0x0004000e,
        0x00040012, /* restore_dated (journal.md 9; payment.md PM-4a): when a member's restore was */
        0x00010018, 0x0001001c,   /* lobby_state; seat_key (K1, journal.md 9.1) */
        0x00010002, 0x00010004, 0x00010006, 0x00010008, 0x0001000a, 0x0001000c, 0x0001000e,
        0x00010010, 0x00010012, 0x00010014, 0x00010016,
        0x0001001c, /* seat_key (K1, #95): the member's seat factory key, before its first ready */
        0x0001001e, /* payout_index (journal.md 9.1; exit.md 3.4; B9-1): a design-2 seat's payout index, before its ready */
        0x00010020, /* watch_dropped (journal.md 9.1; re-reviews of #137, round 4): the watch budget's leave */
        0x00020002, 0x00020004, 0x00020006, 0x00020008, 0x0002000a, 0x0002000c, 0x0002000e,
        0x00020010, /* exposure_archived (journal.md 9): a watch-budget drop's archive, in the drop's batch */
        0x00030002, 0x00030004, 0x00030006,
        0x00030008, /* tree_profile (journal.md 9, 9.4): which tree a member's factory is, in the batch that makes it live */
        0x0003000a, /* funding_guard (spec/exit.md C-9; register row 232): the live-funding guard's entries */
        /* Channel (journal.md 9.2, area 0x0005; SL2-E1a): channel_open, penalty_record, commit0 (S5),
         * signed_other (S1), own_commitment (S2), revocation_in (S3), release (S4), local_secret,
         * refused, channel_status; locked_claim (rev2nd203 M-6). */
        0x00050002, 0x00050004, 0x00050006, 0x00050008, 0x0005000a, 0x0005000c, 0x0005000e, 0x00050010,
        0x00050012, 0x00050014,
        0x00050016, /* chan_spend (row 234, SL2-E2b): an automatic spend, recorded before it is made */
        0x00050018, /* locked_claim (rev2nd203 M-6) */
        0x0005001c, /* channel_index (journal.md 9.2; docs/notes/d2-open.md 4.1; B9-4): c reserved before any key of it */
        0x00050020, /* release_ladder (journal.md 9.2a; CLAIM-SAFETY 9.7 J-1): the ladder, in the release's batch */
        0x00050022, /* channel_terms (journal.md 9.2; SL2-B9 B9c): its factory's terms, with the channel_open */
        0x00050024, /* channel_reserve (journal.md 9.2; terms.md 4.2a): a record 34 that was not the join's record 10 */
        0x00050026, /* channel_live (journal.md 9.2; d2-open.md 3.2 R9): its factory went Live, and its payment address */
        /* Payment (journal.md 9.2, area 0x0006; SL2-E2b): invoice (P1), payment_out (P2), payment_in, forward
         * (P3), forward_preimage (P4), forward_resolved (P7), payment_result (P6), and payment_state (a
         * payment-engine batch with none of these) */
        0x00060002, 0x00060004, 0x00060006, 0x00060008, 0x0006000a, 0x0006000c, 0x0006000e, 0x00060010,
        /* journal.md 9.3 (Slice 5 piece 3): ext_pay (P8), ext_pay_result (P9), ext_hold (P10), ext_hold_add
         * (P11), ext_hold_end (P12); 0x00060012 stays unknown (test_journal_edges.c's sentinel) */
        0x00060014, 0x00060016, 0x00060018, 0x0006001a, 0x0006001c,
        /* Exit and Watch (journal.md 9.1; spec/exit.md 6.8): the exit engines (core/exit and
         * core/node/exitslot.c; member exits P4, the host's recovery P5): exit_plan, exit_started, exit_step,
         * exit_ended, exit_sweep, exit_sweep_done, exit_release and spend_seen, the types core/exit writes; the
         * composite's exit_destination and exit_hold (host) and exit_live (member). The others of those areas
         * (coin_reserved, fee_child, bundle_written, exit_dest_returned, response_sent) stay unknown until
         * something writes them. */
        0x00070002, 0x00070004, 0x00070006, 0x0007000c, 0x00070010, 0x00070012, 0x00070014, 0x00070016, 0x00070020,
        0x00070024, 0x00080002,
        0x0007002c, /* exit_spend (B0-10, rows 234 and 239): an exit engine's automatic spend, judged by the fee cap */
        0x0007002e, /* payout_hold (solo-4; exit.md 6.4a step 3): a solo-tree payout's contest history, Z, H and the
                       person's highest choice (core/exit/exit_solo.c) */
        /* design 2 (journal.md 9.1, S4): the member's payouts_held (W1), which the bundle is written from (W3) */
        0x0007001a,
        /* the host's design-2 recovery (HOST-RECOVERY.md part 2; core/node/recslot.c, test builds; a release node
         * reads them and refuses to start): end_loss, recovery_inputs, host_recovery, recovery_tip,
         * end_loss_withdrawn */
        0x0007001e, 0x00070032, 0x00070034, 0x00070036, 0x00070038,
        /* The cooperative close (spec/close.md; core/node/closeslot.c): close_plan (host), close_status (both),
         * close_basis (the composite's) and close_approval (member, local API area). */
        0x00070026, 0x00070028, 0x0007002a, 0x000d0028,
        /* Local API (journal.md 9, area 0x000d): the Slice 1 rows (#55 writes local_ids, pause and the
         * signing setting; #51's API the rest). */
        0x000d0002, 0x000d0004, 0x000d0006, 0x000d0008, 0x000d000a, 0x000d000c, 0x000d000e, 0x000d0010,
        0x000d0012, 0x000d0014, 0x000d0016, 0x000d0024,
        /* settings (journal.md 9.1): the idle lock's N (local-api.md 4.10 IL-2, 2026-12-12) */
        0x000d001a};
    /* The test builds' areas (node.h, journal.md 6): the test engines
     * (0x7e57, 0x7e58), a test slot (0x7e59), the signing stand-in (0x7e5a). */
    if ((type >> 16) >= 0x7e57 && (type >> 16) <= 0x7e5a) return 1;
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
        if (known[i] == type) return 1;
    return 0;
}

int gz_journal_type_anchored(uint32_t type)
{
    return type == GZ_RECORD_GUARD || type == 0x00020006u /* exposure */ ||
           type == 0x00020008u /* round_signed */ || type == 0x00030004u /* funding_signed */ ||
           type == 0x00010014u /* start_sent */ ||
           /* design 2 (J1): a batch that changes the bundle is anchored (storage-encryption.md D3), so a
            * cut of the unanchored tail never loses the payouts a member acked with */
           type == 0x0007001au /* payouts_held */ || type == 0x0007000eu /* bundle_written */ ||
           /* an entry added (exit_plan) or dropped (exit_ended): 8.7.4 rule 1 (rev207b L-1) */
           type == 0x00070002u /* exit_plan */ || type == 0x0007000cu /* exit_ended */ ||
           /* journal.md 9.2: channel_open, penalty_record and S5, S1, S2, S3, S4 (SL2-E1a) */
           (type >= 0x00050002u && type <= 0x0005000eu && (type & 1u) == 0) ||
           /* chan_spend (row 234): before the broadcast it records */
           type == 0x00050016u ||
           /* journal.md 9.2: P1, P2, P3, P4 */
           type == 0x00060002u || type == 0x00060004u || type == 0x00060008u || type == 0x0006000au ||
           /* journal.md 9.3: P8 to P12 (P9 and P12 anchored for their preimage; a failure or a cancel
            * anchored too, which only costs a sync) */
           (type >= 0x00060014u && type <= 0x0006001cu && (type & 1u) == 0) ||
           type == 0x00050018u /* locked_claim: the log is reset once it is durable */ ||
           type == 0x0005001cu /* channel_index (journal.md 9.2, B9-4): c reserved before any key of it */ ||
           type == 0x00050020u /* release_ladder (journal.md 9.2a, J-1): with the release's S4 */ ||
           type == 0x00050022u /* channel_terms (journal.md 9.2, B9c): with its channel_open */ ||
           type == 0x00050026u /* channel_live (journal.md 9.2): the address the other side was told */;
}

long gz_journal_parse_batch(const uint8_t *payload, size_t len, gz_record_t *records, size_t cap,
                            size_t *kept)
{
    size_t k = 0;
    if (len < 4) return -1;
    uint32_t n = get32(payload);
    size_t p = 4;
    for (uint32_t i = 0; i < n; i++) {
        if (len - p < 8) return -1;
        uint32_t type = get32(payload + p), rlen = get32(payload + p + 4);
        p += 8;
        if (len - p < rlen) return -1;
        if (records && (gz_journal_type_known(type) || !(type & 1))) {
            if (k < cap) {
                records[k].type = type;
                records[k].bytes.data = rlen ? payload + p : NULL;
                records[k].bytes.len = rlen;
            }
            k++;
        }
        p += rlen;
    }
    if (p != len) return -1;
    if (kept) *kept = k;
    return (long)n;
}

/* 1 if `q[0..avail)` starts with a valid entry, found at file offset `pos`
 * (spec section 5, step 3): an intact frame whose payload is right for its
 * kind. */
static int entry_at(const uint8_t *q, uint64_t avail, uint64_t pos, const codec_t *c, entry_t *e)
{
    if (!frame_open(q, avail, pos, c, e)) return 0;
    e->value = e->kind == GZ_JOURNAL_KIND_BATCH ? 0 : get64(e->payload);
    if (e->kind == GZ_JOURNAL_KIND_MARK && e->value != pos) return 0;
    if (e->kind == GZ_JOURNAL_KIND_BATCH &&
        gz_journal_parse_batch(e->payload, e->payload_len, NULL, 0, NULL) < 0)
        return 0;
    return 1;
}

static int mark_at(const uint8_t *d, uint64_t len, uint64_t p, const codec_t *c)
{
    entry_t e;
    if (!frame_mark_candidate(d + p, len - p, c)) return 0;
    return entry_at(d + p, len - p, p, c, &e);
}

static gz_journal_status_t refuse(gz_journal_scan_t *o, gz_journal_status_t s, uint64_t at)
{
    o->verdict = GZ_JOURNAL_REFUSED;
    o->status = s;
    o->error_at = at;
    return s;
}

/* An order refusal still records the highest incarnation of the valid
 * prefix, before the offending entry (an import takes its floor from it:
 * review B, B2). Never what the rejected entry names: the scan has refused it
 * (confirmation review of PR 29). */
static gz_journal_status_t refuse_order(gz_journal_scan_t *o, uint64_t at, uint64_t inc)
{
    o->highest_incarnation = inc;
    return refuse(o, GZ_JOURNAL_ERR_ORDER, at);
}

/* The scan in either format. Sealed: `c->buf` must hold the largest payload
 * the file can have (scan_sealed sets it up). */
static gz_journal_status_t scan_codec(const uint8_t *d, size_t len, const uint8_t chain[32], codec_t *c,
                                      gz_journal_scan_t *o, gz_journal_batch_fn on_batch, void *ctx)
{
    memset(o, 0, sizeof *o);
    o->file_end = len;
    uint64_t p;
    if (c->seal) {
        gz_journal_status_t hs = c->seal->header_open(c->seal->ctx, d, len, chain);
        if (hs != GZ_JOURNAL_OK) return refuse(o, hs, 0);
        p = c->seal->header_len;
    } else {
        const uint8_t *salt = NULL;
        gz_journal_status_t hs = header_open(d, len, chain, &salt);
        if (hs != GZ_JOURNAL_OK) return refuse(o, hs, 0);
        c->salt = salt;
        p = GZ_JOURNAL_HEADER_LEN;
    }
    uint64_t inc = 0, seq = 0, msize = codec_mark_size(c);
    int bad_type = 0;
    entry_t e;
    while (p < len && entry_at(d + p, len - p, p, c, &e)) {
        /* Order rules, spec section 3.4. */
        if (e.kind == GZ_JOURNAL_KIND_INCARNATION) {
            if (e.incarnation <= inc || e.sequence != 0) return refuse_order(o, p, inc);
            inc = e.incarnation;
            seq = 0;
            o->n_incarnations++;
        } else {
            if (inc == 0 || e.incarnation != inc) return refuse_order(o, p, inc);
            if (e.kind == GZ_JOURNAL_KIND_MARK) {
                if (e.sequence != 0) return refuse_order(o, p, inc);
                o->n_marks++;
            } else {
                if (e.sequence != seq + 1) return refuse_order(o, p, inc);
                seq = e.sequence;
                o->n_batches++;
                uint32_t n = get32(e.payload);
                size_t q = 4;
                for (uint32_t i = 0; i < n; i++) {
                    uint32_t type = get32(e.payload + q);
                    if (!bad_type && !(type & 1) && !gz_journal_type_known(type)) {
                        bad_type = 1;
                        o->bad_type = type;
                        o->error_at = p;
                    }
                    q += 8 + get32(e.payload + q + 4);
                }
                o->n_records += n;
                if (on_batch) {
                    gz_batch_id_t id = {e.incarnation, e.sequence};
                    on_batch(ctx, p, (uint32_t)e.size, id, e.payload, e.payload_len);
                }
            }
        }
        p += e.size;
    }
    o->valid_end = p;
    o->highest_incarnation = inc;
    if (p < len) {
        /* Corruption if a valid mark follows; `mark_at` is the first. The
         * search goes on to the end so that `highest_incarnation` covers the
         * newest mark too: each proves its incarnation was used, and an
         * import takes its floor from it (review B, B2). */
        for (uint64_t m = p + 1; m + msize <= len; m++) {
            if (mark_at(d, len, m, c)) {
                if (!o->mark_at) o->mark_at = m;
                uint64_t mi = get64(d + m + 5);
                if (mi > o->highest_incarnation) o->highest_incarnation = mi;
            }
        }
        if (o->mark_at) return refuse(o, GZ_JOURNAL_ERR_CORRUPT, p);
        o->verdict = GZ_JOURNAL_TORN;
    }
    if (bad_type) {
        uint64_t at = o->error_at;
        return refuse(o, GZ_JOURNAL_ERR_UNKNOWN_RECORD, at);
    }
    return GZ_JOURNAL_OK;
}

/* --- the POSIX table ------------------------------------------------------ */

static int px_open(void *ctx, const char *path, int how)
{
    (void)ctx;
    int flags = how == GZ_JOURNAL_OPEN_READ          ? O_RDONLY
                : how == GZ_JOURNAL_OPEN_RW          ? O_RDWR
                : how == GZ_JOURNAL_OPEN_CREATE_EXCL ? O_RDWR | O_CREAT | O_EXCL
                : how == GZ_JOURNAL_OPEN_CREATE      ? O_RDWR | O_CREAT
                                                     : O_RDWR | O_CREAT | O_TRUNC;
    int fd = open(path, flags | O_CLOEXEC, 0600);
    if (fd >= 0 && (flags & O_CREAT) && fchmod(fd, 0600) != 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    return fd;
}
static int px_close(void *ctx, int fd) { (void)ctx; return close(fd); }
static long px_pread(void *ctx, int fd, void *buf, size_t len, uint64_t off)
{
    (void)ctx;
    return (long)pread(fd, buf, len, (off_t)off);
}
static long px_pwrite(void *ctx, int fd, const void *buf, size_t len, uint64_t off)
{
    (void)ctx;
    return (long)pwrite(fd, buf, len, (off_t)off);
}
static int px_sync(void *ctx, int fd)
{
    (void)ctx;
#ifdef F_FULLFSYNC
    return fcntl(fd, F_FULLFSYNC);
#else
    return fsync(fd);
#endif
}
static int px_sync_dir(void *ctx, const char *dir)
{
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    int r = px_sync(ctx, fd);
    int saved = errno;
    close(fd);
    errno = saved;
    return r;
}
static int px_truncate(void *ctx, int fd, uint64_t len) { (void)ctx; return ftruncate(fd, (off_t)len); }
static int px_size(void *ctx, int fd, uint64_t *out)
{
    struct stat st;
    (void)ctx;
    if (fstat(fd, &st) != 0) return -1;
    *out = (uint64_t)st.st_size;
    return 0;
}
static int px_lock(void *ctx, int fd) { (void)ctx; return flock(fd, LOCK_EX | LOCK_NB); }
static int px_link(void *ctx, const char *a, const char *b) { (void)ctx; return link(a, b); }
static int px_rename(void *ctx, const char *a, const char *b) { (void)ctx; return rename(a, b); }
static int px_unlink(void *ctx, const char *p) { (void)ctx; return unlink(p); }

/* Reading what the device holds (journal.h, pread_device; spec section 4).
 *
 * After a failed writeback, ext4 and XFS clear the pages' dirty bit and keep
 * them, with the bytes that never reached the disk, in the page cache; a
 * later read returns them and a later fsync does not write them again
 * (PostgreSQL's "fsyncgate", 2018; Rebello et al., "Can Applications Recover
 * from fsync Failures?", USENIX ATC 2020). Two mechanisms, both used:
 *
 * - posix_fadvise(POSIX_FADV_DONTNEED) after the sync. On Linux it calls
 *   invalidate_mapping_pages(), which drops clean, unlocked, unmapped pages
 *   that are not under writeback, which is what the failed pages are. It is
 *   advisory: it returns 0 even when it drops nothing (a page mapped by
 *   another process, posix_fadvise(2)), so it cannot be relied on alone.
 * - O_DIRECT reads. A direct read on Linux first writes back dirty pages in
 *   its range and then reads the device; it never returns a clean cached
 *   page, so where the file system honours it, it is the reliable one.
 *   ext4 honours it in its default data=ordered mode and XFS always; ext4
 *   with data=journal (and for inline-data files) quietly falls back to
 *   buffered reads (Documentation/filesystems/ext4.rst), which is why the
 *   fadvise comes first. A file system that refuses O_DIRECT (EINVAL: tmpfs
 *   before Linux 6.6, some FUSE mounts) gets the fadvise and an ordinary read.
 *   Alignment: 4096 bytes for offset, length and buffer, which covers 512-
 *   and 4096-byte logical blocks; a device needing more answers EINVAL and
 *   takes the fallback.
 *
 * macOS: F_NOCACHE for the read (and F_FULLFSYNC for the sync, above). */
#if defined(__linux__) && defined(O_DIRECT)
#define DIRECT_ALIGN 4096u
#define DIRECT_CHUNK (1u << 20)
static long direct_read(int fd, uint8_t *buf, size_t len, uint64_t off)
{
    uint64_t start = off & ~(uint64_t)(DIRECT_ALIGN - 1);
    size_t lead = (size_t)(off - start), want = len + lead;
    if (want > DIRECT_CHUNK) want = DIRECT_CHUNK;
    want = (want + DIRECT_ALIGN - 1) & ~(size_t)(DIRECT_ALIGN - 1);
    void *b = NULL;
    if (posix_memalign(&b, DIRECT_ALIGN, want) != 0) { errno = ENOMEM; return -1; }
    ssize_t r = pread(fd, b, want, (off_t)start);
    long out = -1;
    if (r >= 0) {
        size_t n = (size_t)r > lead ? (size_t)r - lead : 0;
        if (n > len) n = len;
        if (n) memcpy(buf, (uint8_t *)b + lead, n);
        out = (long)n;
    }
    int saved = errno;
    free(b);
    errno = saved;
    return out;
}
#endif
/* Tests only (journal.h): the direct read reports EINVAL, as on a file
 * system that refuses O_DIRECT, so the fallback runs. */
static int test_direct_einval;
void gz_journal_posix_test_direct_einval(int on) { test_direct_einval = on; }

static long px_pread_device(void *ctx, int fd, void *buf, size_t len, uint64_t off)
{
    (void)ctx;
#if defined(__linux__) && defined(O_DIRECT)
    (void)posix_fadvise(fd, (off_t)off, (off_t)len, POSIX_FADV_DONTNEED);
    int fl = fcntl(fd, F_GETFL);
    if (fl >= 0 && fcntl(fd, F_SETFL, fl | O_DIRECT) == 0) {
        long r = direct_read(fd, buf, len, off);
        if (test_direct_einval) {
            r = -1;
            errno = EINVAL;
        }
        int saved = errno;
        (void)fcntl(fd, F_SETFL, fl);
        if (r >= 0) return r;
        if (saved != EINVAL) { errno = saved; return -1; }
    }
    return (long)pread(fd, buf, len, (off_t)off);
#elif defined(F_NOCACHE)
    (void)fcntl(fd, F_NOCACHE, 1);
    long r = (long)pread(fd, buf, len, (off_t)off);
    int saved = errno;
    (void)fcntl(fd, F_NOCACHE, 0);
    errno = saved;
    return r;
#else
    return (long)pread(fd, buf, len, (off_t)off);
#endif
}

/* Random bytes for a new file's salt: /dev/urandom, which every POSIX system
 * the program targets has. */
static int px_random(void *ctx, uint8_t *buf, size_t len)
{
    (void)ctx;
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t got = 0;
    while (got < len) {
        ssize_t r = read(fd, buf + got, len - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    return got == len ? 0 : -1;
}

/* Every call the posix table receives is counted, below any table built on
 * it (diagnostics.md DG-T22: the trace's file entries are checked against
 * these counts). Relaxed atomic adds, kept in every build. */
static _Atomic uint64_t px_calls[GZ_JOURNAL_OS_CALLS];
#define PXC(i) atomic_fetch_add_explicit(&px_calls[i], 1, memory_order_relaxed)
static int c_open(void *x, const char *p, int how) { PXC(0); return px_open(x, p, how); }
static int c_close(void *x, int fd) { PXC(1); return px_close(x, fd); }
static long c_pread(void *x, int fd, void *b, size_t n, uint64_t o) { PXC(2); return px_pread(x, fd, b, n, o); }
static long c_pwrite(void *x, int fd, const void *b, size_t n, uint64_t o) { PXC(3); return px_pwrite(x, fd, b, n, o); }
static int c_sync(void *x, int fd) { PXC(4); return px_sync(x, fd); }
static int c_sync_dir(void *x, const char *d) { PXC(5); return px_sync_dir(x, d); }
static int c_truncate(void *x, int fd, uint64_t l) { PXC(6); return px_truncate(x, fd, l); }
static int c_size(void *x, int fd, uint64_t *o) { PXC(7); return px_size(x, fd, o); }
static int c_lock(void *x, int fd) { PXC(8); return px_lock(x, fd); }
static int c_link(void *x, const char *a, const char *b) { PXC(9); return px_link(x, a, b); }
static int c_rename(void *x, const char *a, const char *b) { PXC(10); return px_rename(x, a, b); }
static int c_unlink(void *x, const char *p) { PXC(11); return px_unlink(x, p); }
static long c_pread_device(void *x, int fd, void *b, size_t n, uint64_t o)
{
    PXC(12);
    return px_pread_device(x, fd, b, n, o);
}
static int c_random(void *x, uint8_t *b, size_t n) { PXC(13); return px_random(x, b, n); }

static const gz_journal_os_t POSIX_OS = {c_open, c_close, c_pread, c_pwrite, c_sync,
                                         c_sync_dir, c_truncate, c_size, c_lock, c_link,
                                         c_rename, c_unlink, c_pread_device, c_random, NULL};

const gz_journal_os_t *gz_journal_os_posix(void) { return &POSIX_OS; }

uint64_t gz_journal_os_posix_calls(int call)
{
    return call >= 0 && call < GZ_JOURNAL_OS_CALLS ? atomic_load_explicit(&px_calls[call], memory_order_relaxed) : 0;
}

/* --- the writer ----------------------------------------------------------- */

typedef struct {
    gz_batch_id_t id;
    uint64_t offset;
    uint32_t size;
    int anchored;   /* holds a record of an anchored family (storage 6.2) */
} pending_t;

struct gz_journal {
    gz_journal_os_t os;
    /* The format: clear (codec.salt is `salt`) or sealed (codec.seal). */
    codec_t codec;
    uint64_t mark_size;    /* an incarnation entry's or a sync mark's bytes */
    uint64_t last_mark_at; /* offset of the newest sync mark written */
    char *dir, *path, *tmp_path, *guard_path, *guard_tmp, *lock_path;
    int fd, lock_fd;
    uint8_t chain[32];
    uint8_t salt[GZ_JOURNAL_SALT_LEN]; /* this file's, from its header */
    uint64_t soft_limit, hard_limit, unsynced_max;
    uint64_t end;          /* bytes written */
    uint64_t durable_end;  /* bytes covered by the last synced sync mark */
    uint64_t incarnation, last_sequence;
    int failed;
    /* Durable batch entries, oldest first, for the reader. */
    uint64_t *idx_off;
    uint32_t *idx_size;
    size_t n_idx, cap_idx;
    /* Appended, not yet confirmed, oldest first; the first n_durable are durable. */
    pending_t pend[GZ_RUNNER_MAX_UNCONFIRMED];
    size_t n_pend, n_durable;
    /* The newest guard record handed over and not yet written to the guard file. */
    uint8_t *guard;
    size_t guard_len;
    int guard_due;
    /* On a restored start: the guard file as it was at the open, without its
     * check, for the node (the reader's `guard`, ports.h). */
    uint8_t *file_guard;
    size_t file_guard_len;
    gz_runner_t *runner;
    gz_journal_confirmed_fn on_confirmed;
    void *confirmed_ctx;
    int attached;        /* gz_journal_attach was called (a NULL runner: nobody confirms) */
    int in_flush, flush_again; /* a flush is confirming; one was asked for meanwhile */
    /* Pull mode (config.pull): durable batches waiting for gz_journal_complete. */
    int pull;
    gz_batch_id_t comp[GZ_RUNNER_MAX_UNCONFIRMED];
    size_t comp_head, n_comp;
    /* The restore marker: 1 while restore.gzr says a restore is unanswered. */
    int restored;
    char *marker_path;
    /* Reader state. */
    size_t cursor;
    uint8_t *rbuf;
    size_t rbuf_cap;
    gz_record_t *recs;
    size_t recs_cap;
};

static char *join(const char *dir, const char *name)
{
    size_t a = strlen(dir), b = strlen(name);
    char *s = malloc(a + b + 2);
    if (!s) return NULL;
    memcpy(s, dir, a);
    s[a] = '/';
    memcpy(s + a + 1, name, b + 1);
    return s;
}

static void free_journal(gz_journal_t *j)
{
    if (!j) return;
    free(j->dir); free(j->path); free(j->tmp_path); free(j->guard_path); free(j->guard_tmp);
    free(j->marker_path); free(j->lock_path);
    free(j->idx_off); free(j->idx_size); free(j->guard); free(j->file_guard); free(j->rbuf); free(j->recs);
    if (j->codec.buf) {
        wipe(j->codec.buf, j->codec.cap);
        free(j->codec.buf);
    }
    free(j);
}

static gz_journal_status_t fail(gz_journal_t *j, gz_journal_status_t s)
{
    j->failed = 1;
    if (j->runner) gz_runner_storage_failed(j->runner);
    return s;
}

gz_journal_status_t gz_journal_scan(const uint8_t *d, size_t len, const uint8_t chain[32],
                                    gz_journal_scan_t *o, gz_journal_batch_fn on_batch, void *ctx)
{
    codec_t c = {NULL, NULL, NULL, 0};
    return scan_codec(d, len, chain, &c, o, on_batch, ctx);
}

/* A payload buffer for a sealed scan of a file of `len` bytes: no payload
 * is larger than the file or than an entry may be. NULL for want of memory. */
static uint8_t *scan_buffer(size_t len, size_t *cap)
{
    *cap = len < GZ_JOURNAL_ENTRY_MAX ? (len ? len : 1) : GZ_JOURNAL_ENTRY_MAX;
    return malloc(*cap);
}

gz_journal_status_t gz_journal_scan_sealed(const uint8_t *d, size_t len, const uint8_t chain[32],
                                           const gz_journal_seal_t *seal, gz_journal_scan_t *o,
                                           gz_journal_batch_fn on_batch, void *ctx)
{
    if (!seal) return gz_journal_scan(d, len, chain, o, on_batch, ctx);
    codec_t c = {seal, NULL, NULL, 0};
    c.buf = scan_buffer(len, &c.cap);
    if (!c.buf) {
        memset(o, 0, sizeof *o);
        return refuse(o, GZ_JOURNAL_ERR_NO_MEMORY, 0);
    }
    gz_journal_status_t st = scan_codec(d, len, chain, &c, o, on_batch, ctx);
    wipe(c.buf, c.cap);
    free(c.buf);
    return st;
}

static int os_write_all(const gz_journal_os_t *os, int fd, const uint8_t *buf, size_t len, uint64_t off)
{
    long r = os->pwrite(os->ctx, fd, buf, len, off);
    return r >= 0 && (size_t)r == len; /* a short write is a failure, never retried */
}

static int write_all(gz_journal_t *j, int fd, const uint8_t *buf, size_t len, uint64_t off)
{
    return os_write_all(&j->os, fd, buf, len, off);
}

/* Replace `path` with a[0..alen) then b[0..blen): write `tmp`, sync it,
 * rename it over `path`, sync the folder. 1 on success. */
static int replace_file(const gz_journal_os_t *os, const char *dir, const char *tmp, const char *path,
                        const uint8_t *a, size_t alen, const uint8_t *b, size_t blen)
{
    int fd = os->open(os->ctx, tmp, GZ_JOURNAL_OPEN_CREATE_TRUNC);
    if (fd < 0) return 0;
    int ok = os_write_all(os, fd, a, alen, 0) && os_write_all(os, fd, b, blen, alen) &&
             os->sync(os->ctx, fd) == 0;
    ok = os->close(os->ctx, fd) == 0 && ok;
    ok = ok && os->rename(os->ctx, tmp, path) == 0;
    ok = ok && os->sync_dir(os->ctx, dir) == 0;
    return ok;
}

/* Read a whole file into buf[0..cap). 1 with *len its size, 0 absent, -1 an
 * error. A file larger than `cap` is not read: 1, with *len its size (so a
 * length check refuses it). */
static int read_small(const gz_journal_os_t *os, const char *path, uint8_t *buf, size_t cap, size_t *len)
{
    int fd = os->open(os->ctx, path, GZ_JOURNAL_OPEN_READ);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    uint64_t size;
    int ok = os->size(os->ctx, fd, &size) == 0;
    if (ok && size > cap) {
        os->close(os->ctx, fd);
        *len = size > SIZE_MAX ? SIZE_MAX : (size_t)size;
        return 1;
    }
    for (uint64_t got = 0; ok && got < size;) {
        long r = os->pread(os->ctx, fd, buf + got, (size_t)(size - got), got);
        if (r <= 0) ok = 0;
        else got += (uint64_t)r;
    }
    os->close(os->ctx, fd);
    if (!ok) return -1;
    *len = (size_t)size;
    return 1;
}

/* Read exactly `len` bytes at `off`; a read may return fewer, so loop. 0 on
 * an error or an end of file before `len`. */
static int read_all(gz_journal_t *j, uint8_t *buf, uint64_t len, uint64_t off)
{
    for (uint64_t got = 0; got < len;) {
        long r = j->os.pread(j->os.ctx, j->fd, buf + got, (size_t)(len - got), off + got);
        if (r <= 0) return 0;
        got += (uint64_t)r;
    }
    return 1;
}

/* Take the folder's lock (journal.h): `dir`/journal.lock, created if
 * missing and never replaced, so a replaced journal.gzj cannot let a second
 * writer in. GZ_JOURNAL_OK with *fd held, ERR_LOCKED or ERR_IO. */
static gz_journal_status_t take_lock(const gz_journal_os_t *os, const char *lock_path, int *fd)
{
    *fd = os->open(os->ctx, lock_path, GZ_JOURNAL_OPEN_CREATE);
    if (*fd < 0) return GZ_JOURNAL_ERR_IO;
    if (os->lock(os->ctx, *fd) != 0) {
        gz_journal_status_t st =
            (errno == EWOULDBLOCK || errno == EAGAIN) ? GZ_JOURNAL_ERR_LOCKED : GZ_JOURNAL_ERR_IO;
        os->close(os->ctx, *fd);
        *fd = -1;
        return st;
    }
    return GZ_JOURNAL_OK;
}

/* Sync `fd`, then read the whole file as the storage device holds it (spec
 * section 4, failures: after a failed writeback the page cache may hold
 * bytes the disk does not). A file larger than `limit` is not read
 * (ERR_FULL). On success *data (malloc'd, the caller frees) and *size. */
static gz_journal_status_t read_device(const gz_journal_os_t *os, int fd, uint64_t limit,
                                       uint8_t **data, uint64_t *size)
{
    *data = NULL;
    if (os->sync(os->ctx, fd) != 0 || os->size(os->ctx, fd, size) != 0) return GZ_JOURNAL_ERR_IO;
    if (*size > limit) return GZ_JOURNAL_ERR_FULL;
    uint8_t *d = malloc(*size ? (size_t)*size : 1);
    if (!d) return GZ_JOURNAL_ERR_NO_MEMORY;
    for (uint64_t got = 0; got < *size;) {
        long r = os->pread_device(os->ctx, fd, d + got, (size_t)(*size - got), got);
        if (r <= 0) { free(d); return GZ_JOURNAL_ERR_IO; }
        got += (uint64_t)r;
    }
    *data = d;
    return GZ_JOURNAL_OK;
}

static int index_add(gz_journal_t *j, uint64_t off, uint32_t size)
{
    if (j->n_idx == j->cap_idx) {
        size_t cap = j->cap_idx ? 2 * j->cap_idx : 64;
        uint64_t *o = realloc(j->idx_off, cap * sizeof *o);
        if (!o) return 0;
        j->idx_off = o;
        uint32_t *s = realloc(j->idx_size, cap * sizeof *s);
        if (!s) return 0;
        j->idx_size = s;
        j->cap_idx = cap;
    }
    j->idx_off[j->n_idx] = off;
    j->idx_size[j->n_idx] = size;
    j->n_idx++;
    return 1;
}

/* --- the restore marker (ports.h; journal.md 8.2) --------------------------
 * restore.gzr, beside the journal. gz_journal_mark_restored writes it once a
 * backup has been imported as journal.gzj; it is removed once the restored
 * node's answer, the batch with sequence 1 of an incarnation started after
 * the import, is durable, and before that batch is confirmed. Contents:
 *   magic "GZRESTO1" (8), chain (32),
 *   base  (u64): the highest incarnation in the imported journal; any higher
 *                one was started after the import,
 *   floor (u64): the highest incarnation the replaced journal had used, so
 *                that a restored start never repeats one (runner.h),
 *   check (8):   the first 8 bytes of SHA-256 over the 56 bytes before it. */
#define MARKER_LEN 64u
static const uint8_t MARKER_MAGIC[8] = {'G', 'Z', 'R', 'E', 'S', 'T', 'O', '1'};

static void marker_encode(uint8_t out[MARKER_LEN], const uint8_t chain[32], uint64_t base, uint64_t floor)
{
    memcpy(out, MARKER_MAGIC, 8);
    memcpy(out + 8, chain, 32);
    put64(out + 40, base);
    put64(out + 48, floor);
    check8(out, 56, out + 56);
}

static int marker_decode(const uint8_t *d, size_t len, const uint8_t chain[32], uint64_t *base,
                         uint64_t *floor)
{
    if (len != MARKER_LEN || memcmp(d, MARKER_MAGIC, 8) != 0 || memcmp(d + 8, chain, 32) != 0 ||
        !check8_ok(d, 56, d + 56))
        return 0;
    *base = get64(d + 40);
    *floor = get64(d + 48);
    return 1;
}

static int clear_marker(gz_journal_t *j);

typedef struct {
    gz_journal_t *j;
    int oom;
    int marker;          /* a marker was found; `base` is valid */
    uint64_t base;
    int answered;        /* a kept batch has sequence 1 under an incarnation above `base` */
    const uint8_t *guard; /* the newest kept guard record's bytes: into the scanned data
                           * (clear), or a malloc'd copy (sealed: a sealed scan opens
                           * each payload into one reused buffer) */
    size_t guard_len;
} collect_t;

static void collect(void *ctx, uint64_t off, uint32_t size, gz_batch_id_t id, const uint8_t *payload,
                    size_t len)
{
    collect_t *c = ctx;
    if (c->marker && id.incarnation > c->base && id.sequence == 1) c->answered = 1;
    if (!index_add(c->j, off, size)) c->oom = 1;
    /* The scan has checked that the records fill the payload exactly. */
    uint32_t n = get32(payload);
    size_t p = 4;
    for (uint32_t i = 0; i < n && len - p >= 8; i++) {
        uint32_t type = get32(payload + p), rlen = get32(payload + p + 4);
        if (type == GZ_RECORD_GUARD && !c->j->codec.seal) {
            c->guard = payload + p + 8;
            c->guard_len = rlen;
        } else if (type == GZ_RECORD_GUARD) {
            uint8_t *g = malloc(rlen ? rlen : 1);
            if (!g) {
                c->oom = 1;
            } else {
                if (rlen) memcpy(g, payload + p + 8, rlen);
                free((void *)c->guard);
                c->guard = g;
                c->guard_len = rlen;
            }
        }
        p += 8 + (size_t)rlen;
    }
}

/* The start rule's view of the scanned file (sealed opens only). */
typedef struct {
    const uint8_t *data;
    uint64_t kept_end;   /* V: only what the scan keeps counts */
    gz_journal_t *j;
} view_ctx_t;

static int view_has_mark(void *ctx, uint64_t incarnation, uint64_t offset)
{
    view_ctx_t *v = ctx;
    entry_t e;
    uint64_t ms = v->j->mark_size;
    if (offset < v->j->codec.seal->header_len || offset > v->kept_end || v->kept_end - offset < ms) return 0;
    if (!frame_mark_candidate(v->data + offset, v->kept_end - offset, &v->j->codec)) return 0;
    if (!entry_at(v->data + offset, v->kept_end - offset, offset, &v->j->codec, &e)) return 0;
    return e.kind == GZ_JOURNAL_KIND_MARK && e.incarnation == incarnation;
}

/* Sync, append a sync mark, sync again (spec section 4, steps 2 and 3). */
static int make_durable(gz_journal_t *j)
{
    uint8_t mark[SMALL_MAX];
    if (j->os.sync(j->os.ctx, j->fd) != 0) return 0;
    size_t ms = codec_small(&j->codec, mark, GZ_JOURNAL_KIND_MARK, j->incarnation, j->end, j->end);
    if (ms == 0 || !write_all(j, j->fd, mark, ms, j->end)) return 0;
    j->last_mark_at = j->end;
    j->end += ms;
    if (j->os.sync(j->os.ctx, j->fd) != 0) return 0;
    j->durable_end = j->end;
    return 1;
}

/* 1 for the errors of a link on a file system without hard links. */
static int no_hard_links(int e)
{
    if (e == EPERM || e == ENOTSUP || e == ENOSYS || e == EMLINK) return 1;
#if defined(EOPNOTSUPP) && EOPNOTSUPP != ENOTSUP
    if (e == EOPNOTSUPP) return 1;
#endif
    return 0;
}

static gz_journal_status_t create_file(gz_journal_t *j)
{
    uint8_t hdr[GZ_JOURNAL_HEADER_LEN];
    /* A sealed journal is made by set-up or the unlock (storage 7.4, 6.3
     * step 0), never here: a missing one is not a new one. */
    if (j->codec.seal) return GZ_JOURNAL_ERR_HEADER;
    /* A fresh random salt for this file (spec 2.1), before anything is made. */
    if (j->os.random(j->os.ctx, j->salt, GZ_JOURNAL_SALT_LEN) != 0) return GZ_JOURNAL_ERR_IO;
    int fd = j->os.open(j->os.ctx, j->tmp_path, GZ_JOURNAL_OPEN_CREATE_EXCL);
    if (fd < 0 && errno == EEXIST) { /* left by a creation that crashed */
        if (j->os.unlink(j->os.ctx, j->tmp_path) != 0) return GZ_JOURNAL_ERR_IO;
        fd = j->os.open(j->os.ctx, j->tmp_path, GZ_JOURNAL_OPEN_CREATE_EXCL);
    }
    if (fd < 0) return GZ_JOURNAL_ERR_IO;
    header_seal(hdr, j->chain, j->salt);
    int ok = write_all(j, fd, hdr, sizeof hdr, 0) && j->os.sync(j->os.ctx, fd) == 0;
    ok = j->os.close(j->os.ctx, fd) == 0 && ok;
    /* The folder's lock is held, so no other writer can create journal.gzj
     * meanwhile. link, which never replaces, guards against anything else
     * that might (a person's copy); where the file system has no hard links
     * (FAT, exFAT, some FUSE and SMB mounts: EPERM, ENOTSUP, ENOSYS, EMLINK),
     * rename the temporary file instead, which the lock makes safe. */
    int moved = 0;
    if (ok && j->os.link(j->os.ctx, j->tmp_path, j->path) != 0 && errno != EEXIST) {
        if (no_hard_links(errno)) moved = ok = j->os.rename(j->os.ctx, j->tmp_path, j->path) == 0;
        else ok = 0;
    }
    if (!moved && j->os.unlink(j->os.ctx, j->tmp_path) != 0) ok = 0;
    if (ok && j->os.sync_dir(j->os.ctx, j->dir) != 0) ok = 0;
    return ok ? GZ_JOURNAL_OK : GZ_JOURNAL_ERR_IO;
}

static int guard_valid(const gz_journal_t *j, const gz_record_t *r);
static int write_guard(gz_journal_t *j);

/* On a restored start (spec 8.3): read guard.gzg for the node. The file is
 * outside the backup set and may be newer than the backup, listing epochs
 * used since; the node's restore batch must write back no less (ports.h).
 * A file that is missing, damaged or for another chain gives nothing: the
 * start rule (storage 6.3) judges it. GZ_JOURNAL_OK, ERR_NO_MEMORY or
 * ERR_IO. */
static gz_journal_status_t load_file_guard(gz_journal_t *j)
{
    if (j->codec.seal) {
        /* The sealed guard file, opened under the seed's key (storage 10.1). */
        uint8_t *rec = NULL;
        size_t rlen = 0;
        int r = j->codec.seal->guard_read ? j->codec.seal->guard_read(j->codec.seal->ctx, &rec, &rlen) : 0;
        if (r < 0) return GZ_JOURNAL_ERR_IO;
        gz_record_t gr = {GZ_RECORD_GUARD, {rec, rlen}};
        if (r > 0 && rec && guard_valid(j, &gr)) {
            free(j->file_guard);
            j->file_guard = rec;
            j->file_guard_len = rlen;
        } else {
            free(rec);
        }
        return GZ_JOURNAL_OK;
    }
    size_t cap = GZ_GUARD_MIN_LEN + 8u * 65535u + 8u, flen = 0;
    uint8_t *buf = malloc(cap);
    if (!buf) return GZ_JOURNAL_ERR_NO_MEMORY;
    int fr = read_small(&j->os, j->guard_path, buf, cap, &flen);
    if (fr < 0) {
        free(buf);
        return GZ_JOURNAL_ERR_IO;
    }
    gz_record_t r = {GZ_RECORD_GUARD, {buf, flen >= 8 ? flen - 8 : 0}};
    if (fr > 0 && flen <= cap && flen >= GZ_GUARD_MIN_LEN + 8 && guard_valid(j, &r) &&
        check8_ok(buf, flen - 8, buf + flen - 8)) {
        free(j->file_guard);
        j->file_guard = buf;
        j->file_guard_len = flen - 8;
        return GZ_JOURNAL_OK;
    }
    free(buf);
    return GZ_JOURNAL_OK;
}

/* At open: if the newest kept guard record `rec` is newer than guard.gzg (a
 * higher counter), or the file is missing, replace the file with it. A
 * damaged file is left for the start rule (storage 6.3) to judge.
 * GZ_JOURNAL_OK (including nothing to do), ERR_NO_MEMORY or ERR_IO. */
static gz_journal_status_t settle_guard(gz_journal_t *j, const uint8_t *rec, size_t len)
{
    gz_record_t r = {GZ_RECORD_GUARD, {rec, len}};
    if (!rec || !guard_valid(j, &r)) return GZ_JOURNAL_OK;
    if (j->codec.seal) {
        /* Sealed: the start rule has passed, so a guard file that opens is not
         * ahead of the journal; replace it when the record is newer, or when
         * none opens. */
        uint8_t *fg = NULL;
        size_t fl = 0;
        int fr = j->codec.seal->guard_read ? j->codec.seal->guard_read(j->codec.seal->ctx, &fg, &fl) : 0;
        if (fr < 0) return GZ_JOURNAL_ERR_IO;
        int newer = fr == 0 || !fg || fl < GZ_GUARD_MIN_LEN || get64(fg + 40) < get64(rec + 40);
        free(fg);
        if (!newer) return GZ_JOURNAL_OK;
        uint8_t *g = malloc(len);
        if (!g) return GZ_JOURNAL_ERR_NO_MEMORY;
        memcpy(g, rec, len);
        free(j->guard);
        j->guard = g;
        j->guard_len = len;
        return write_guard(j) ? GZ_JOURNAL_OK : GZ_JOURNAL_ERR_IO;
    }
    size_t cap = len + 16, flen = 0;
    uint8_t *buf = malloc(cap);
    if (!buf) return GZ_JOURNAL_ERR_NO_MEMORY;
    int fr = read_small(&j->os, j->guard_path, buf, cap, &flen);
    int replace = fr == 0;
    if (fr > 0 && flen <= cap && flen >= GZ_GUARD_MIN_LEN + 8 && memcmp(buf, GUARD_MAGIC, 8) == 0 &&
        memcmp(buf + 8, j->chain, 32) == 0 && check8_ok(buf, flen - 8, buf + flen - 8))
        replace = get64(buf + 40) < get64(rec + 40);
    free(buf);
    if (fr < 0) return GZ_JOURNAL_ERR_IO;
    if (!replace) return GZ_JOURNAL_OK;
    uint8_t *g = malloc(len);
    if (!g) return GZ_JOURNAL_ERR_NO_MEMORY;
    memcpy(g, rec, len);
    free(j->guard);
    j->guard = g;
    j->guard_len = len;
    return write_guard(j) ? GZ_JOURNAL_OK : GZ_JOURNAL_ERR_IO;
}

gz_journal_status_t gz_journal_open(gz_journal_t **out, const gz_journal_config_t *cfg,
                                    gz_journal_open_info_t *info)
{
    return gz_journal_open_sealed(out, cfg, NULL, info);
}

gz_journal_status_t gz_journal_open_sealed(gz_journal_t **out, const gz_journal_config_t *cfg,
                                           const gz_journal_seal_t *seal, gz_journal_open_info_t *info)
{
    gz_journal_open_info_t scratch;
    gz_journal_status_t st = GZ_JOURNAL_OK;
    uint8_t *data = NULL;
    collect_t c = {NULL, 0, 0, 0, 0, NULL, 0};
    if (!info) info = &scratch;
    memset(info, 0, sizeof *info);
    if (!out) return GZ_JOURNAL_ERR_ARGUMENT;
    *out = NULL;
    /* No default table (diagnostics.md B18, R3-M1): every caller names the
     * table its file calls go through, so none bypass the program's tracing. */
    if (!cfg || !cfg->dir || !cfg->chain || !cfg->os) return GZ_JOURNAL_ERR_ARGUMENT;

    gz_journal_t *j = calloc(1, sizeof *j);
    if (!j) return GZ_JOURNAL_ERR_NO_MEMORY;
    j->fd = -1;
    j->os = *cfg->os;
    memcpy(j->chain, cfg->chain, 32);
    j->soft_limit = cfg->soft_limit ? cfg->soft_limit : GZ_JOURNAL_SOFT_LIMIT;
    j->hard_limit = cfg->hard_limit ? cfg->hard_limit : GZ_JOURNAL_HARD_LIMIT;
    j->unsynced_max = cfg->unsynced_max ? cfg->unsynced_max : GZ_JOURNAL_UNSYNCED_MAX;
    j->dir = join(cfg->dir, "");
    j->path = join(cfg->dir, GZ_JOURNAL_FILE);
    j->tmp_path = join(cfg->dir, GZ_JOURNAL_FILE ".tmp");
    j->guard_path = join(cfg->dir, GZ_JOURNAL_GUARD_FILE);
    j->guard_tmp = join(cfg->dir, GZ_JOURNAL_GUARD_FILE ".tmp");
    j->marker_path = join(cfg->dir, GZ_JOURNAL_MARKER_FILE);
    j->lock_path = join(cfg->dir, GZ_JOURNAL_LOCK_FILE);
    j->lock_fd = -1;
    j->pull = cfg->pull;
    j->codec.seal = seal;
    j->codec.salt = j->salt;
    j->mark_size = codec_mark_size(&j->codec);
    if (seal && (!seal->header_open || !seal->frame_seal || !seal->frame_open ||
                      seal->mark_size > SMALL_MAX || seal->mark_size != seal->overhead + SMALL_PAYLOAD ||
                      seal->header_len == 0)) {
        st = GZ_JOURNAL_ERR_ARGUMENT;
        goto out;
    }
    if (!j->dir || !j->path || !j->tmp_path || !j->guard_path || !j->guard_tmp || !j->marker_path ||
        !j->lock_path) {
        st = GZ_JOURNAL_ERR_NO_MEMORY;
        goto out;
    }
    j->dir[strlen(cfg->dir)] = '\0';

    /* 1. Lock the folder, before anything is created; then open or create.
     * The journal's own file is locked too. */
    st = take_lock(&j->os, j->lock_path, &j->lock_fd);
    if (st != GZ_JOURNAL_OK) goto out;
    j->fd = j->os.open(j->os.ctx, j->path, GZ_JOURNAL_OPEN_RW);
    if (j->fd < 0 && errno == ENOENT) {
        st = create_file(j);
        if (st != GZ_JOURNAL_OK) goto out;
        info->created = 1;
        j->fd = j->os.open(j->os.ctx, j->path, GZ_JOURNAL_OPEN_RW);
    }
    if (j->fd < 0) { st = GZ_JOURNAL_ERR_IO; goto out; }
    if (j->os.lock(j->os.ctx, j->fd) != 0) {
        st = (errno == EWOULDBLOCK || errno == EAGAIN) ? GZ_JOURNAL_ERR_LOCKED : GZ_JOURNAL_ERR_IO;
        goto out;
    }
    /* The name journal.gzj durable before anything rests on it: the open
     * that created it may have failed or been killed before its folder sync
     * (spec 2.1; review B, B3). Creation has just synced the folder. */
    if (!info->created && j->os.sync_dir(j->os.ctx, j->dir) != 0) { st = GZ_JOURNAL_ERR_IO; goto out; }

    /* 2 to 4. Sync, read what the device holds (an earlier program's failed
     * writeback may have left bytes in the page cache that are not on the
     * disk: spec section 4), check the header, scan, judge the tail. The
     * writer never passes the hard limit, so a larger file is not read. */
    uint64_t size;
    st = read_device(&j->os, j->fd, j->hard_limit, &data, &size);
    if (st != GZ_JOURNAL_OK) goto out;
    c.j = j;
    uint64_t floor = 0;
    uint8_t mk[MARKER_LEN + 16]; /* room to see a marker that is too long */
    size_t mk_len = 0;
    int mr = read_small(&j->os, j->marker_path, mk, sizeof mk, &mk_len);
    if (mr < 0) { st = GZ_JOURNAL_ERR_IO; goto out; }
    if (mr > 0) {
        if (!marker_decode(mk, mk_len, j->chain, &c.base, &floor)) { st = GZ_JOURNAL_ERR_MARKER; goto out; }
        c.marker = 1;
    }
    if (j->codec.seal) {
        j->codec.buf = scan_buffer((size_t)size, &j->codec.cap);
        if (!j->codec.buf) { st = GZ_JOURNAL_ERR_NO_MEMORY; goto out; }
        st = scan_codec(data, (size_t)size, j->chain, &j->codec, &info->scan, collect, &c);
    } else {
        st = gz_journal_scan(data, (size_t)size, j->chain, &info->scan, collect, &c);
    }
    if (st != GZ_JOURNAL_OK) goto out;
    if (!j->codec.seal) memcpy(j->salt, data + 40, GZ_JOURNAL_SALT_LEN); /* the header passed the scan */
    j->codec.salt = j->salt;
    if (c.oom) { st = GZ_JOURNAL_ERR_NO_MEMORY; goto out; }
    j->end = info->scan.valid_end;
    /* The restore marker: answered if the kept journal holds the answer (a
     * crash came between it becoming durable and the marker's removal). */
    /* The start rule (storage 6.3), sealed only, on what the scan kept and
     * before anything is written. In the sealed format restore.gzr is not
     * trusted (review A of PR 54, M1: it is not authenticated): the start is
     * a restore only where the rule says so, where the sealed mark file's
     * newest entry is the restore marker, which the import and the start as
     * a restore write first. Only then does restore.gzr give its floor; an
     * unanswered restore.gzr otherwise changes nothing. */
    int sealed_rule = j->codec.seal && j->codec.seal->start_rule;
    j->restored = !sealed_rule && c.marker && !c.answered;
    if (sealed_rule) {
        gz_journal_start_t rule = GZ_JOURNAL_START_OK;
        view_ctx_t vc = {data, info->scan.valid_end, j};
        gz_journal_view_t view;
        view.highest_incarnation = info->scan.highest_incarnation;
        view.newest_guard_counter = c.guard && c.guard_len >= GZ_GUARD_MIN_LEN ? get64(c.guard + 40) : 0;
        view.has_sync_mark = view_has_mark;
        view.ctx = &vc;
        st = j->codec.seal->start_rule(j->codec.seal->ctx, &view, &rule);
        if (st != GZ_JOURNAL_OK) goto out;
        if (rule == GZ_JOURNAL_START_BEHIND) { st = GZ_JOURNAL_ERR_BEHIND; goto out; }
        if (rule == GZ_JOURNAL_START_POSSIBLY_OLD) { st = GZ_JOURNAL_ERR_POSSIBLY_OLD; goto out; }
        if (rule == GZ_JOURNAL_START_RESTORE) j->restored = 1;
    }

    /* restore.gzr's floor is not authenticated: never used in the sealed
     * format, where the start counter gives it (confirmation review of PR 54,
     * N3; review B, L1). */
    if (sealed_rule) floor = 0;

    /* 5, decided before anything is written, so that a refusal leaves the
     * file untouched. The new incarnation is above the journal's highest,
     * the start counter, and the floor while restored (contract-v2 section
     * 8), and below 2^63; there must be room for its entry and mark. */
    uint64_t highest = info->scan.highest_incarnation;
    if (cfg->start_counter > highest) highest = cfg->start_counter;
    if (j->restored && floor > highest) highest = floor;
    if (highest >= GZ_JOURNAL_INCARNATION_LIMIT - 1) { st = GZ_JOURNAL_ERR_INCARNATION; goto out; }
    if (j->end + 2 * j->mark_size > j->hard_limit) { st = GZ_JOURNAL_ERR_FULL; goto out; }

    /* 4. Cut the torn tail. */
    if (info->scan.verdict == GZ_JOURNAL_TORN) {
        if (j->os.truncate(j->os.ctx, j->fd, info->scan.valid_end) != 0 ||
            j->os.sync(j->os.ctx, j->fd) != 0) {
            st = GZ_JOURNAL_ERR_IO;
            goto out;
        }
        info->cut_bytes = size - info->scan.valid_end;
    }
    /* An answered marker goes; in the sealed format so does an unanswered one
     * the rule did not take (forged or stale, N3). */
    if (c.marker && (c.answered || (sealed_rule && !j->restored)) && !clear_marker(j)) {
        st = GZ_JOURNAL_ERR_IO;
        goto out;
    }
    /* A sealed restore marked by restore.gzr: the mark file starts again with
     * the restore marker (storage 6.3 step 4, 10.2), so the start stays a
     * restore until the restore's first batch is anchored. */
    if (j->codec.seal && !sealed_rule && c.marker && !c.answered &&
        (!j->codec.seal->mark_restart || j->codec.seal->mark_restart(j->codec.seal->ctx) != 0)) {
        st = GZ_JOURNAL_ERR_IO;
        goto out;
    }

    /* The guard file follows the newest kept guard record (spec 8.3): an
     * earlier program may have kept such a batch without its flush (killed
     * between the append and the flush), so the file is brought up to it
     * before the runner exists. Not on a restored start: there the guard
     * file is newer than the backup, and is the stale-backup evidence of
     * storage 6.3; the node's restore batch writes it. */
    if (!j->restored) {
        st = settle_guard(j, c.guard, c.guard_len);
        if (st != GZ_JOURNAL_OK) goto out;
    } else {
        /* Given to the node, which writes back the union (spec 8.3). */
        st = load_file_guard(j);
        if (st != GZ_JOURNAL_OK) goto out;
    }

    /* 5. A new incarnation, durable before the runner exists. */
    j->incarnation = highest + 1;
    /* The start counter is written first, so a restored journal, whose
     * counter is older, cannot reuse a number used since its backup. */
    if (cfg->write_counter && cfg->write_counter(cfg->counter_ctx, j->incarnation) != 0) {
        st = GZ_JOURNAL_ERR_IO;
        goto out;
    }
    uint8_t ent[SMALL_MAX];
    size_t es = codec_small(&j->codec, ent, GZ_JOURNAL_KIND_INCARNATION, j->incarnation, cfg->clock_ms, j->end);
    if (es == 0 || !write_all(j, j->fd, ent, es, j->end)) { st = GZ_JOURNAL_ERR_IO; goto out; }
    j->end += es;
    if (!make_durable(j)) { st = GZ_JOURNAL_ERR_IO; goto out; }
    info->incarnation = j->incarnation;
    info->soft_full = j->end >= j->soft_limit;
    info->restored = j->restored;

out:
    free(data);
    if (seal) free((void *)c.guard); /* clear: it points into data */
    if (st != GZ_JOURNAL_OK) {
        if (j->fd >= 0) j->os.close(j->os.ctx, j->fd);
        if (j->lock_fd >= 0) j->os.close(j->os.ctx, j->lock_fd);
        free_journal(j);
        return st;
    }
    *out = j;
    return GZ_JOURNAL_OK;
}

void gz_journal_attach(gz_journal_t *j, gz_runner_t *runner, gz_journal_confirmed_fn fn, void *ctx)
{
    j->runner = runner;
    j->on_confirmed = fn;
    j->confirmed_ctx = ctx;
    j->attached = 1;
}

uint64_t gz_journal_incarnation(const gz_journal_t *j) { return j->incarnation; }
size_t gz_journal_pending(const gz_journal_t *j) { return j->n_pend; }
int gz_journal_failed(const gz_journal_t *j) { return j->failed; }
int gz_journal_soft_full(const gz_journal_t *j) { return j->end >= j->soft_limit; }
uint64_t gz_journal_size(const gz_journal_t *j) { return j->end; }

/* A guard record holds the guard file's contents without the check (spec 8.3), format 1 or 2. */
static int guard_valid(const gz_journal_t *j, const gz_record_t *r)
{
    const uint8_t *b = r->bytes.data;
    size_t len = r->bytes.len;
    if (len < GZ_GUARD_MIN_LEN || memcmp(b, GUARD_MAGIC, 8) != 0 || memcmp(b + 8, j->chain, 32) != 0)
        return 0;
    uint16_t n = (uint16_t)(b[48] << 8 | b[49]);
    /* format 1, or format 2 with payout_high (u32) after rounds_started (B9b; journal.md 8.3) */
    return len == GZ_GUARD_MIN_LEN + 8 * (size_t)n || len == GZ_GUARD_MIN_LEN + 8 * (size_t)n + 4;
}

/* Replace the guard file: temporary name, sync, rename, sync the folder. */
static int write_guard(gz_journal_t *j)
{
    if (j->codec.seal)
        return j->codec.seal->guard_write &&
               j->codec.seal->guard_write(j->codec.seal->ctx, j->guard, j->guard_len) == 0;
    uint8_t check[8];
    check8(j->guard, j->guard_len, check);
    return replace_file(&j->os, j->dir, j->guard_tmp, j->guard_path, j->guard, j->guard_len, check, 8);
}

/* The restore is answered: the marker goes, durably. 1 on success. The
 * caller ends the restored state: at an open, a marker found answered must
 * not undo a restore the start rule found (the mark file's marker). */
static int clear_marker(gz_journal_t *j)
{
    if (j->os.unlink(j->os.ctx, j->marker_path) != 0 && errno != ENOENT) return 0;
    if (j->os.sync_dir(j->os.ctx, j->dir) != 0) return 0;
    return 1;
}

/* Everything appended is now durable: make it visible to the reader. */
static int mark_pending_durable(gz_journal_t *j)
{
    for (; j->n_durable < j->n_pend; j->n_durable++)
        if (!index_add(j, j->pend[j->n_durable].offset, j->pend[j->n_durable].size)) return 0;
    return 1;
}

gz_journal_status_t gz_journal_save(gz_journal_t *j, const gz_action_t *a)
{
    if (!j || !a || a->kind != GZ_ACTION_SAVE) return j ? fail(j, GZ_JOURNAL_ERR_ARGUMENT) : GZ_JOURNAL_ERR_ARGUMENT;
    if (j->failed) return fail(j, GZ_JOURNAL_ERR_FAILED);
    const gz_record_t *recs = a->u.save.records;
    size_t n = a->u.save.n_records;
    gz_batch_id_t id = a->u.save.batch;
    /* Order rules 3 and 4, checked before writing (spec 3.4). */
    if (id.incarnation != j->incarnation || id.sequence != j->last_sequence + 1 ||
        j->n_pend + j->n_comp >= GZ_RUNNER_MAX_UNCONFIRMED || (n && !recs))
        return fail(j, GZ_JOURNAL_ERR_SEQUENCE);
    uint64_t clear_size = gz_journal_batch_size(recs, n);
    if (clear_size == 0 || n > UINT32_MAX) return fail(j, GZ_JOURNAL_ERR_TOO_LARGE);
    uint64_t size = codec_batch_size(&j->codec, clear_size);
    const gz_record_t *guard = NULL;
    int anchored = 0;
    for (size_t i = 0; i < n; i++) {
        if (recs[i].bytes.len && !recs[i].bytes.data) return fail(j, GZ_JOURNAL_ERR_ARGUMENT);
        if (recs[i].type == GZ_RECORD_GUARD) {
            if (!guard_valid(j, &recs[i])) return fail(j, GZ_JOURNAL_ERR_GUARD);
            guard = &recs[i];
        }
        if (gz_journal_type_anchored(recs[i].type)) anchored = 1;
    }
    /* Keep what a crash can lose under the bound (spec section 4): a sync,
     * and its mark, before this entry. */
    int sync_first = j->end > j->durable_end && j->end - j->durable_end + size > j->unsynced_max;
    /* Room for the entry and the sync mark that must follow it, and for the
     * mark the bound's sync writes before it (spec section 7). */
    if (j->end + (sync_first ? j->mark_size : 0) + size + j->mark_size > j->hard_limit)
        return fail(j, GZ_JOURNAL_ERR_FULL);
    if (sync_first && !(make_durable(j) && mark_pending_durable(j))) return fail(j, GZ_JOURNAL_ERR_IO);
    uint8_t *buf = malloc((size_t)size);
    if (!buf) return fail(j, GZ_JOURNAL_ERR_NO_MEMORY);
    if (guard) {
        uint8_t *g = malloc(guard->bytes.len);
        if (!g) { free(buf); return fail(j, GZ_JOURNAL_ERR_NO_MEMORY); }
        memcpy(g, guard->bytes.data, guard->bytes.len);
        free(j->guard);
        j->guard = g;
        j->guard_len = guard->bytes.len;
        j->guard_due = 1;
    }
    if (codec_batch(&j->codec, buf, id, recs, n, j->end, clear_size) != size) {
        free(buf);
        return fail(j, GZ_JOURNAL_ERR_IO); /* sealing failed: a storage failure (storage 7 rule 5) */
    }
    int ok = write_all(j, j->fd, buf, (size_t)size, j->end);
    free(buf);
    if (!ok) return fail(j, GZ_JOURNAL_ERR_IO);
    j->pend[j->n_pend].id = id;
    j->pend[j->n_pend].offset = j->end;
    j->pend[j->n_pend].size = (uint32_t)size;
    j->pend[j->n_pend].anchored = anchored;
    j->n_pend++;
    j->end += size;
    j->last_sequence = id.sequence;
    return GZ_JOURNAL_OK;
}

static gz_journal_status_t flush_once(gz_journal_t *j);

gz_journal_status_t gz_journal_flush(gz_journal_t *j)
{
    if (!j) return GZ_JOURNAL_ERR_ARGUMENT;
    /* From on_confirmed, inside a flush: the running flush takes the new
     * batches after confirming its own, so confirmations stay in order. */
    if (j->in_flush) {
        j->flush_again = 1;
        return GZ_JOURNAL_OK;
    }
    if (j->failed) return GZ_JOURNAL_ERR_FAILED;
    if (j->n_pend == 0) return GZ_JOURNAL_OK;
    /* Nobody to confirm to: refuse rather than drop the confirmations. */
    if (!j->pull && !j->attached) return GZ_JOURNAL_ERR_ARGUMENT;
    j->in_flush = 1;
    gz_journal_status_t st;
    do {
        j->flush_again = 0;
        st = flush_once(j);
    } while (st == GZ_JOURNAL_OK && j->flush_again);
    j->in_flush = j->flush_again = 0;
    return st;
}

static gz_journal_status_t flush_once(gz_journal_t *j)
{
    if (j->failed) return GZ_JOURNAL_ERR_FAILED;
    if (j->n_pend == 0) return GZ_JOURNAL_OK;
    if (j->end > j->durable_end && !make_durable(j)) return fail(j, GZ_JOURNAL_ERR_IO);
    if (!mark_pending_durable(j)) return fail(j, GZ_JOURNAL_ERR_NO_MEMORY);
    /* Sealed: an anchored batch's mark-file entry, naming the newest sync
     * mark (which covers every batch here), after that mark's sync and
     * before anything is confirmed (spec 4 step 4; storage 7 step 2). One
     * entry covers the group. */
    if (j->codec.seal) {
        int anchored = 0;
        for (size_t i = 0; i < j->n_pend; i++) anchored |= j->pend[i].anchored;
        if (anchored && (!j->codec.seal->anchor ||
                         j->codec.seal->anchor(j->codec.seal->ctx, j->incarnation, j->last_mark_at) != 0))
            return fail(j, GZ_JOURNAL_ERR_IO);
    }
    /* The guard file is replaced before any batch is confirmed (spec 8.3). */
    if (j->guard_due) {
        if (!write_guard(j)) return fail(j, GZ_JOURNAL_ERR_IO);
        j->guard_due = 0;
    }
    /* The answer to a restore is durable: the marker goes before the answer
     * is confirmed (ports.h, the restore marker). Sequence 1 is always the
     * first batch of an incarnation, so it is pend[0] when present. */
    if (j->restored && j->pend[0].id.sequence == 1) {
        if (!clear_marker(j)) return fail(j, GZ_JOURNAL_ERR_IO);
        j->restored = 0;
    }
    /* Confirming can lead to new saves through the node and the runner, so
     * take the list first. */
    pending_t done[GZ_RUNNER_MAX_UNCONFIRMED];
    size_t n = j->n_pend;
    memcpy(done, j->pend, n * sizeof done[0]);
    j->n_pend = j->n_durable = 0;
    if (j->pull) { /* the caller confirms, from gz_journal_complete */
        for (size_t i = 0; i < n; i++)
            j->comp[(j->comp_head + j->n_comp++) % GZ_RUNNER_MAX_UNCONFIRMED] = done[i].id;
        return GZ_JOURNAL_OK;
    }
    for (size_t i = 0; i < n; i++) {
        if (!j->runner) continue;
        if (gz_runner_confirm(j->runner, done[i].id) != GZ_OK) {
            j->failed = 1; /* the runner has already failed or the contract broke */
            return GZ_JOURNAL_ERR_FAILED;
        }
        if (j->on_confirmed) j->on_confirmed(j->confirmed_ctx, done[i].id);
    }
    return GZ_JOURNAL_OK;
}

/* --- the reader ----------------------------------------------------------- */

static int reader_next(void *ctx, gz_stored_batch_t *batch)
{
    gz_journal_t *j = ctx;
    if (j->failed || j->cursor >= j->n_idx) return 0;
    uint64_t off = j->idx_off[j->cursor];
    uint32_t size = j->idx_size[j->cursor];
    if (size > j->rbuf_cap) {
        uint8_t *b = realloc(j->rbuf, size);
        if (!b) { fail(j, GZ_JOURNAL_ERR_NO_MEMORY); return 0; }
        j->rbuf = b;
        j->rbuf_cap = size;
    }
    if (j->codec.seal && size > j->codec.cap) {
        uint8_t *b = malloc(size);
        if (!b) { fail(j, GZ_JOURNAL_ERR_NO_MEMORY); return 0; }
        if (j->codec.buf) {
            wipe(j->codec.buf, j->codec.cap);
            free(j->codec.buf);
        }
        j->codec.buf = b;
        j->codec.cap = size;
    }
    entry_t e;
    /* Read back and checked again: what was durable must still be there. */
    if (!read_all(j, j->rbuf, size, off) || !entry_at(j->rbuf, size, off, &j->codec, &e) ||
        e.kind != GZ_JOURNAL_KIND_BATCH || e.size != size) {
        fail(j, GZ_JOURNAL_ERR_IO);
        return 0;
    }
    size_t kept = 0;
    long n = gz_journal_parse_batch(e.payload, e.payload_len, NULL, 0, NULL);
    if ((size_t)n > j->recs_cap) {
        gz_record_t *rs = realloc(j->recs, (size_t)n * sizeof *rs);
        if (!rs) { fail(j, GZ_JOURNAL_ERR_NO_MEMORY); return 0; }
        j->recs = rs;
        j->recs_cap = (size_t)n;
    }
    gz_journal_parse_batch(e.payload, e.payload_len, j->recs, j->recs_cap, &kept);
    batch->id.incarnation = e.incarnation;
    batch->id.sequence = e.sequence;
    batch->records = kept ? j->recs : NULL;
    batch->n_records = kept;
    j->cursor++;
    return 1;
}

static void reader_rewind(void *ctx) { ((gz_journal_t *)ctx)->cursor = 0; }

gz_storage_reader_t gz_journal_reader(gz_journal_t *j)
{
    gz_storage_reader_t r;
    r.next = reader_next;
    r.rewind = reader_rewind;
    r.ctx = j;
    r.incarnation = j->incarnation;
    r.restored = j->restored;
    r.guard.data = j->restored ? j->file_guard : NULL;
    r.guard.len = j->restored && j->file_guard ? j->file_guard_len : 0;
    j->cursor = 0;
    return r;
}

int gz_journal_restored(const gz_journal_t *j) { return j->restored; }

int gz_journal_complete(gz_journal_t *j, gz_batch_id_t *id)
{
    if (!j || !id || !j->pull || j->failed) return 0;
    if (j->n_comp == 0 && j->n_pend > 0 && gz_journal_flush(j) != GZ_JOURNAL_OK) return 0;
    if (j->n_comp == 0) return 0;
    *id = j->comp[j->comp_head];
    j->comp_head = (j->comp_head + 1) % GZ_RUNNER_MAX_UNCONFIRMED;
    j->n_comp--;
    return 1;
}

/* Read (after a sync, from the device) and scan the journal file at `path`.
 * *missing 1 and GZ_JOURNAL_OK if there is no such file. */
static gz_journal_status_t load_scan(const gz_journal_os_t *os, const char *path, const uint8_t chain[32],
                                     const gz_journal_seal_t *seal, gz_journal_scan_t *sc, int *missing,
                                     int *scanned)
{
    *missing = 0;
    *scanned = 0;
    memset(sc, 0, sizeof *sc);
    int fd = os->open(os->ctx, path, GZ_JOURNAL_OPEN_READ);
    if (fd < 0) {
        if (errno != ENOENT) return GZ_JOURNAL_ERR_IO;
        *missing = 1;
        return GZ_JOURNAL_OK;
    }
    uint8_t *data = NULL;
    uint64_t size = 0;
    gz_journal_status_t st = read_device(os, fd, GZ_JOURNAL_HARD_LIMIT, &data, &size);
    os->close(os->ctx, fd);
    if (st == GZ_JOURNAL_OK) {
        *scanned = 1;
        st = gz_journal_scan_sealed(data, (size_t)size, chain, seal, sc, NULL, NULL);
    }
    free(data);
    return st;
}

typedef struct {
    char *jpath, *mpath, *mtmp, *lock;
    int lock_fd, journal_fd;
} folder_t;

static void folder_close(const gz_journal_os_t *os, folder_t *f)
{
    if (f->journal_fd >= 0) os->close(os->ctx, f->journal_fd);
    if (f->lock_fd >= 0) os->close(os->ctx, f->lock_fd);
    free(f->jpath); free(f->mpath); free(f->mtmp); free(f->lock);
}

/* The paths, and the folder's lock taken. */
static gz_journal_status_t folder_open(const gz_journal_os_t *os, const char *dir, folder_t *f)
{
    f->jpath = join(dir, GZ_JOURNAL_FILE);
    f->mpath = join(dir, GZ_JOURNAL_MARKER_FILE);
    f->mtmp = join(dir, GZ_JOURNAL_MARKER_FILE ".tmp");
    f->lock = join(dir, GZ_JOURNAL_LOCK_FILE);
    f->lock_fd = f->journal_fd = -1;
    if (!f->jpath || !f->mpath || !f->mtmp || !f->lock) return GZ_JOURNAL_ERR_NO_MEMORY;
    gz_journal_status_t st = take_lock(os, f->lock, &f->lock_fd);
    if (st != GZ_JOURNAL_OK) return st;
    /* The journal itself too, as the open does: journal.lock may have been
     * removed or replaced by hand while a program runs, and then only the
     * journal's own lock keeps an import from replacing it under that
     * program (review B, B1). Held until the import's rename is done. */
    f->journal_fd = os->open(os->ctx, f->jpath, GZ_JOURNAL_OPEN_RW);
    if (f->journal_fd < 0) return errno == ENOENT ? GZ_JOURNAL_OK : GZ_JOURNAL_ERR_IO;
    if (os->lock(os->ctx, f->journal_fd) != 0)
        return (errno == EWOULDBLOCK || errno == EAGAIN) ? GZ_JOURNAL_ERR_LOCKED : GZ_JOURNAL_ERR_IO;
    return GZ_JOURNAL_OK;
}

/* Write the marker (base, floor), durably; a marker already there (a second
 * import before the first was answered) keeps the higher floor. */
static gz_journal_status_t write_marker(const gz_journal_os_t *os, const char *dir, const folder_t *f,
                                        const uint8_t chain[32], uint64_t base, uint64_t floor)
{
    uint8_t mk[MARKER_LEN + 16]; /* room to see a marker that is too long */
    size_t mk_len = 0;
    uint64_t old_base, old_floor;
    int mr = read_small(os, f->mpath, mk, sizeof mk, &mk_len);
    if (mr < 0) return GZ_JOURNAL_ERR_IO;
    if (mr > 0) {
        if (!marker_decode(mk, mk_len, chain, &old_base, &old_floor)) return GZ_JOURNAL_ERR_MARKER;
        if (old_floor > floor) floor = old_floor;
    }
    marker_encode(mk, chain, base, floor);
    return replace_file(os, dir, f->mtmp, f->mpath, mk, 56, mk + 56, 8) ? GZ_JOURNAL_OK : GZ_JOURNAL_ERR_IO;
}

gz_journal_status_t gz_journal_mark_restored(const char *dir, const uint8_t chain[32],
                                             const gz_journal_os_t *os, uint64_t floor)
{
    return gz_journal_mark_restored_sealed(dir, chain, os, NULL, floor);
}

gz_journal_status_t gz_journal_import(const char *dir, const uint8_t chain[32], const gz_journal_os_t *os,
                                      const char *staged, uint64_t floor)
{
    return gz_journal_import_sealed(dir, chain, os, NULL, staged, floor);
}

gz_journal_status_t gz_journal_mark_restored_sealed(const char *dir, const uint8_t chain[32],
                                                    const gz_journal_os_t *os, const gz_journal_seal_t *seal,
                                                    uint64_t floor)
{
    if (!dir || !chain || !os) return GZ_JOURNAL_ERR_ARGUMENT; /* no default table (R3-M1) */
    folder_t f;
    gz_journal_status_t st = folder_open(os, dir, &f);
    if (st == GZ_JOURNAL_OK) {
        /* The journal's highest incarnation (the open that follows judges the
         * file as usual); with no journal yet, 0. */
        gz_journal_scan_t sc;
        int missing, scanned;
        st = load_scan(os, f.jpath, chain, seal, &sc, &missing, &scanned);
        if (st == GZ_JOURNAL_OK && seal && seal->mark_restart && seal->mark_restart(seal->ctx) != 0)
            st = GZ_JOURNAL_ERR_IO; /* the sealed restore marker, after the journal was read (N1) */
        if (st == GZ_JOURNAL_OK) st = write_marker(os, dir, &f, chain, missing ? 0 : sc.highest_incarnation, floor);
    }
    folder_close(os, &f);
    return st;
}

gz_journal_status_t gz_journal_import_sealed(const char *dir, const uint8_t chain[32], const gz_journal_os_t *os,
                                             const gz_journal_seal_t *seal, const char *staged, uint64_t floor)
{
    if (!dir || !chain || !staged || !os) return GZ_JOURNAL_ERR_ARGUMENT; /* no default table (R3-M1) */
    folder_t f;
    gz_journal_status_t st = folder_open(os, dir, &f);
    gz_journal_scan_t sb, sj;
    int missing, scanned;
    /* The backup, synced and read: refused as the scan refuses it. */
    if (st == GZ_JOURNAL_OK) {
        st = load_scan(os, staged, chain, seal, &sb, &missing, &scanned);
        if (st == GZ_JOURNAL_OK && missing) st = GZ_JOURNAL_ERR_IO;
    }
    /* The journal it replaces: its highest incarnation raises the floor, also
     * when the scan refuses it (the highest it saw). One that cannot be read
     * at all (an I/O error, no memory, over the hard limit) refuses the
     * import: its floor is unknown, and a retry may read it (review B, B2). */
    if (st == GZ_JOURNAL_OK) {
        gz_journal_status_t js = load_scan(os, f.jpath, chain, seal, &sj, &missing, &scanned);
        if (js != GZ_JOURNAL_OK && !scanned) st = js;
        else if (!missing && sj.highest_incarnation > floor) floor = sj.highest_incarnation;
    }
    /* The sealed restore marker (the mark file), only now that the backup and
     * the journal it replaces have been read (confirmation review of PR 54,
     * N1): a refused import leaves the mark file as it was. */
    if (st == GZ_JOURNAL_OK && seal && seal->mark_restart && seal->mark_restart(seal->ctx) != 0)
        st = GZ_JOURNAL_ERR_IO;
    /* The marker first, then the file (review A, R2). */
    if (st == GZ_JOURNAL_OK) st = write_marker(os, dir, &f, chain, sb.highest_incarnation, floor);
    if (st == GZ_JOURNAL_OK &&
        (os->rename(os->ctx, staged, f.jpath) != 0 || os->sync_dir(os->ctx, dir) != 0))
        st = GZ_JOURNAL_ERR_IO;
    folder_close(os, &f);
    return st;
}

void gz_journal_close(gz_journal_t *j)
{
    if (!j) return;
    if (j->fd >= 0) j->os.close(j->os.ctx, j->fd);
    if (j->lock_fd >= 0) j->os.close(j->os.ctx, j->lock_fd);
    free_journal(j);
}

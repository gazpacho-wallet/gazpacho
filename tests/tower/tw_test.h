/* Helpers for the tower's unit tests: checks, hex, and transaction bytes. */
#ifndef GZ_TW_TEST_H
#define GZ_TW_TEST_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/tower.h"
#include "tw_sg.h"

static int tw_failures;
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            tw_failures++;                                                      \
        }                                                                       \
    } while (0)
#define CHECK_EQ(a, b)                                                                              \
    do {                                                                                            \
        unsigned long long va_ = (unsigned long long)(a), vb_ = (unsigned long long)(b);            \
        if (va_ != vb_) {                                                                           \
            fprintf(stderr, "%s:%d: %s == %s failed: %llu != %llu\n", __FILE__, __LINE__, #a, #b, va_, vb_); \
            tw_failures++;                                                                          \
        }                                                                                           \
    } while (0)

static inline int tw_done(const char *name)
{
    if (tw_failures) {
        fprintf(stderr, "%s: %d failure(s)\n", name, tw_failures);
        return 1;
    }
    printf("%s: ok\n", name);
    return 0;
}

static inline void tw_unhex(const char *h, uint8_t *out)
{
    size_t i, n = strlen(h) / 2;
    for (i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1) abort();
        out[i] = (uint8_t)v;
    }
}

static inline int tw_hexeq(const uint8_t *b, size_t n, const char *h)
{
    uint8_t t[256];
    if (strlen(h) != 2 * n || n > sizeof t) return 0;
    tw_unhex(h, t);
    return memcmp(b, t, n) == 0;
}

typedef struct tw_buf {
    uint8_t b[4096];
    size_t n;
} tw_buf;

static inline void tw_put(tw_buf *w, const void *p, size_t n)
{
    if (w->n + n > sizeof w->b) abort();
    memcpy(w->b + w->n, p, n);
    w->n += n;
}
static inline void tw_u8(tw_buf *w, uint8_t v) { tw_put(w, &v, 1); }
static inline void tw_u32(tw_buf *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    tw_put(w, b, 4);
}
static inline void tw_u64(tw_buf *w, uint64_t v)
{
    tw_u32(w, (uint32_t)v);
    tw_u32(w, (uint32_t)(v >> 32));
}

/* A segwit transaction: inputs (txid, vout, sequence), outputs (value, a
 * 34-byte P2WSH-shaped script whose last byte is spk_tag), one witness item
 * per input. */
typedef struct tw_in {
    uint8_t txid[32];
    uint32_t vout, seq;
} tw_in;

static inline size_t tw_tx(uint32_t version, const tw_in *in, size_t n_in, const uint64_t *values, size_t n_out,
                           uint8_t spk_tag, uint8_t *out)
{
    tw_buf w;
    size_t i;
    w.n = 0;
    tw_u32(&w, version);
    tw_u8(&w, 0);
    tw_u8(&w, 1);
    tw_u8(&w, (uint8_t)n_in);
    for (i = 0; i < n_in; i++) {
        tw_put(&w, in[i].txid, 32);
        tw_u32(&w, in[i].vout);
        tw_u8(&w, 0);
        tw_u32(&w, in[i].seq);
    }
    tw_u8(&w, (uint8_t)n_out);
    for (i = 0; i < n_out; i++) {
        uint8_t spk[34];
        memset(spk, 0xab, sizeof spk);
        spk[0] = 0;
        spk[1] = 32;
        spk[33] = spk_tag;
        tw_u64(&w, values[i]);
        tw_u8(&w, 34);
        tw_put(&w, spk, 34);
    }
    for (i = 0; i < n_in; i++) {
        tw_u8(&w, 1);
        tw_u8(&w, 1);
        tw_u8(&w, 0x51);
    }
    tw_u32(&w, 0);
    memcpy(out, w.b, w.n);
    return w.n;
}

/* One rung: spends txid:vout with sequence seq, pays value to the payout script (tag 0x77). */
static inline size_t tw_rung(const uint8_t txid[32], uint32_t vout, uint32_t seq, uint64_t value, uint8_t *out)
{
    tw_in in;
    memcpy(in.txid, txid, 32);
    in.vout = vout;
    in.seq = seq;
    return tw_tx(3, &in, 1, &value, 1, 0x77, out);
}

static inline void tw_txid(const uint8_t *raw, size_t len, uint8_t txid[32])
{
    gz_tw_tx t;
    if (gz_tw_tx_parse(raw, len, &t)) abort();
    memcpy(txid, t.txid, 32);
    gz_tw_tx_free(&t);
}

#endif

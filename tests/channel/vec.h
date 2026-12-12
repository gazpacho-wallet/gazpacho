/* The channel vectors file (tests/channel/vectors.txt, written by
 * tools/channel-vectors.py): reading it, and the test channel it describes.
 * Shared by the channel's C tests; every helper is static inline so a test
 * that does not use one is not warned about it. */
#ifndef GZ_TEST_CHANNEL_VEC_H
#define GZ_TEST_CHANNEL_VEC_H

#include "gazpacho/channel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VEC_MAXL 2000
#define VEC_LINE 8192
#define VEC_WORDS 24

static char *vec_lines[VEC_MAXL];
static size_t vec_n;

static inline void vec_load(const char *path)
{
    static char buf[1 << 20];
    FILE *f = fopen(path, "r");
    size_t n;
    char *p;
    if (!f) {
        printf("cannot open %s\n", path);
        exit(2);
    }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    if (n == sizeof buf - 1) {
        printf("%s: too large\n", path);
        exit(2);
    }
    buf[n] = 0;
    for (p = strtok(buf, "\n"); p; p = strtok(NULL, "\n")) {
        if (*p == '#') continue;
        if (vec_n == VEC_MAXL || strlen(p) >= VEC_LINE) {
            printf("%s: too many lines or a line too long\n", path);
            exit(2);
        }
        vec_lines[vec_n++] = p;
    }
}

/* One line split into words, in the caller's own buffer. */
typedef struct {
    char buf[VEC_LINE];
    char *w[VEC_WORDS];
    int n;
} vec_words_t;

static inline int vec_split(const char *line, vec_words_t *o)
{
    char *p, *save = NULL;
    o->n = 0;
    snprintf(o->buf, sizeof o->buf, "%s", line);
    for (p = strtok_r(o->buf, " ", &save); p && o->n < VEC_WORDS; p = strtok_r(NULL, " ", &save)) o->w[o->n++] = p;
    return o->n;
}

/* 1 if the line has `n` words, the first `a` (and the second `b`, if not NULL). */
static inline int vec_is(size_t i, vec_words_t *o, int n, const char *a, const char *b)
{
    return vec_split(vec_lines[i], o) == n && strcmp(o->w[0], a) == 0 && (!b || strcmp(o->w[1], b) == 0);
}

static inline int vec_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static inline size_t vec_unhex(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0;
    while (s[0] && s[1] && s[0] != ' ' && n < cap) {
        out[n++] = (uint8_t)(vec_hexval(s[0]) << 4 | vec_hexval(s[1]));
        s += 2;
    }
    return n;
}

static inline void vec_tohex(const uint8_t *b, size_t n, char *out)
{
    static const char *d = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 15];
    }
    out[2 * n] = 0;
}

/* The serialisation (with witness when `witness`) of `tx` equals `hex`. */
static inline int vec_tx_is(const gz_ch_tx_t *tx, int witness, const char *hex)
{
    static uint8_t b[GZ_CH_MAX_TX_BYTES];
    static char h[2 * GZ_CH_MAX_TX_BYTES + 1];
    size_t len;
    if (gz_ch_tx_serialize(tx, witness, b, sizeof b, &len) != GZ_CH_OK) return 0;
    vec_tohex(b, len, h);
    if (strcmp(h, hex) != 0) printf("tx differs\n  got  %s\n  want %s\n", h, hex);
    return strcmp(h, hex) == 0;
}

/* A txid in internal order equals `hex`, which is in display order. */
static inline int vec_txid_is(const uint8_t txid[32], const char *hex)
{
    uint8_t r[32];
    char h[65];
    int i;
    for (i = 0; i < 32; i++) r[i] = txid[31 - i];
    vec_tohex(r, 32, h);
    return strcmp(h, hex) == 0;
}

/* The third word of the line whose first two are `a` `b`, in a static buffer. */
static inline const char *vec_find2(const char *a, const char *b)
{
    static vec_words_t o;
    size_t i;
    for (i = 0; i < vec_n; i++)
        if (vec_split(vec_lines[i], &o) >= 3 && strcmp(o.w[0], a) == 0 && strcmp(o.w[1], b) == 0) return o.w[2];
    printf("no vector %s %s\n", a, b);
    exit(2);
}

static inline void vec_key(const char *name, uint8_t out[33])
{
    if (vec_unhex(vec_find2("key", name), out, 33) != 33) exit(2);
}

/* The test channel of the vectors, with no balance and no payment. */
static inline void vec_base_state(gz_ch_state_t *st)
{
    memset(st, 0, sizeof *st);
    vec_unhex(vec_find2("chan", "funding_txid"), st->funding_txid, 32);
    st->funding_amount = strtoull(vec_find2("chan", "funding_amount"), NULL, 10);
    st->payout_reserve = strtoull(vec_find2("chan", "payout_reserve"), NULL, 10);
    st->W = (uint32_t)strtoul(vec_find2("chan", "W"), NULL, 10);
    st->W_host = (uint32_t)strtoul(vec_find2("chan", "W_host"), NULL, 10);
    vec_unhex(vec_find2("chan", "pcp_host"), st->pcp_host, 33);
    vec_unhex(vec_find2("chan", "pcp_member"), st->pcp_member, 33);
    vec_key("host.revocation", st->host.revocation);
    vec_key("host.payment", st->host.payment);
    vec_key("host.delayed", st->host.delayed);
    vec_key("host.htlc", st->host.htlc);
    vec_key("host.anchor", st->host.anchor);
    vec_key("member.revocation", st->member.revocation);
    vec_key("member.delayed", st->member.delayed);
    vec_key("member.htlc", st->member.htlc);
    vec_key("member.anchor", st->member.anchor);
    vec_key("member.K", st->member_K);
    st->commit_feerate = 100;
    st->penalty_rate = GZ_CH_PROTECT_RATE;
}

static inline void vec_add_htlc(gz_ch_state_t *st, uint64_t amount, uint32_t cltv, int by_host, uint8_t pre)
{
    uint8_t p[32];
    gz_ch_htlc_t *h = &st->htlcs[st->n_htlcs++];
    memset(p, pre, 32);
    h->amount = amount;
    h->cltv_expiry = cltv;
    h->offered_by_host = (uint8_t)by_host;
    gz_ch_sha256(p, 32, h->payment_hash);
}

/* "amount:cltv:H|M:preimage byte,..." or "-" */
static inline void vec_parse_htlcs(gz_ch_state_t *st, const char *spec)
{
    char buf[VEC_LINE], *item, *save = NULL;
    if (strcmp(spec, "-") == 0) return;
    snprintf(buf, sizeof buf, "%s", spec);
    for (item = strtok_r(buf, ",", &save); item; item = strtok_r(NULL, ",", &save)) {
        unsigned long long amt;
        unsigned cltv, pre;
        char who;
        if (sscanf(item, "%llu:%u:%c:%u", &amt, &cltv, &who, &pre) != 4 || st->n_htlcs >= GZ_CH_MAX_HTLC) exit(2);
        vec_add_htlc(st, amt, cltv, who == 'H', (uint8_t)pre);
    }
}

static inline gz_ch_side_t vec_side(const char *s)
{
    return strcmp(s, "host") == 0 ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER;
}

/* The state of the `case` (or `refuse`) line: name side bm rate prate htlcs. */
static inline void vec_case_state(vec_words_t *o, gz_ch_state_t *st)
{
    vec_base_state(st);
    st->member_balance = strtoull(o->w[3], NULL, 10);
    st->commit_feerate = strtoull(o->w[4], NULL, 10);
    st->penalty_rate = strtoull(o->w[5], NULL, 10);
    vec_parse_htlcs(st, o->w[6]);
}

/* The state of case `name`, from its line for `side`; 0 if there is none. */
static inline int vec_case(const char *name, const char *side, gz_ch_state_t *st)
{
    static vec_words_t o;
    size_t i;
    for (i = 0; i < vec_n; i++)
        if (vec_is(i, &o, 15, "case", name) && strcmp(o.w[2], side) == 0) {
            vec_case_state(&o, st);
            return 1;
        }
    return 0;
}

#endif

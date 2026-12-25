/* Discovery, piece 1: the listing, the withdrawal and the coin anchor as
 * records (spec/discovery.md 5.1 to 5.3, 9.1, 9.2 A1). See
 * gazpacho/listing.h. Built from 07-discovery.md 13's design C row. */
#include "gazpacho/listing.h"
#include <string.h>
#include "../tree/internal.h"   /* core/tree's SHA-256: one copy in the core */
#include "disc_internal.h"

/* ------------------------------------------------------------ TLV */

typedef struct {
    const uint8_t *b;
    size_t n, at;
} rd_t;

/* A BigSize (messages.md 1, canonical as terms.md 2). */
static gz_disc_err_t bigsize(rd_t *r, uint64_t *v)
{
    uint8_t f;
    size_t w, i;
    uint64_t x = 0;
    if (r->at >= r->n) return GZ_DISC_E_TRUNCATED;
    f = r->b[r->at];
    if (f < 0xfd) {
        r->at++;
        *v = f;
        return GZ_DISC_OK;
    }
    w = f == 0xfd ? 2 : f == 0xfe ? 4 : 8;
    if (r->n - r->at - 1 < w) return GZ_DISC_E_TRUNCATED;
    for (i = 0; i < w; i++) x = (x << 8) | r->b[r->at + 1 + i];
    if ((w == 2 && x < 0xfd) || (w == 4 && x <= 0xffff) || (w == 8 && x <= 0xffffffffu))
        return GZ_DISC_E_NOT_MINIMAL;
    r->at += 1 + w;
    *v = x;
    return GZ_DISC_OK;
}

/* One record: its type, where its type starts, its value. */
typedef struct {
    uint64_t type;
    size_t start;
    const uint8_t *v;
    size_t len;
} rec_t;

static gz_disc_err_t next_rec(rd_t *r, rec_t *rec)
{
    uint64_t len;
    gz_disc_err_t e;
    rec->start = r->at;
    if ((e = bigsize(r, &rec->type)) != GZ_DISC_OK) return e;
    if ((e = bigsize(r, &len)) != GZ_DISC_OK) return e;
    if (len > r->n - r->at) return GZ_DISC_E_TRUNCATED;
    rec->v = r->b + r->at;
    rec->len = (size_t)len;
    r->at += (size_t)len;
    return GZ_DISC_OK;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

/* Writes a record whose type is below 253 and whose length fits a BigSize of
 * at most 3 bytes. Returns the new length, or 0 if it does not fit. */
static size_t put_rec(uint8_t *out, size_t at, size_t cap, uint8_t type, const uint8_t *v, size_t len)
{
    size_t hl = len < 0xfd ? 2 : 4;
    if (len > 0xffff || cap < at || cap - at < hl + len) return 0;
    out[at++] = type;
    if (len < 0xfd) {
        out[at++] = (uint8_t)len;
    } else {
        out[at++] = 0xfd;
        out[at++] = (uint8_t)(len >> 8);
        out[at++] = (uint8_t)len;
    }
    if (len) memcpy(out + at, v, len);
    return at + len;
}

static void tagged(const char *tag, const uint8_t *b, size_t n, uint8_t out[32])
{
    tr_sha256_t s;
    tr_tagged_init(&s, tag);
    tr_sha256_write(&s, b, n);
    tr_sha256_done(&s, out);
}

/* The same TLV reader and writer for piece 2 (disc_internal.h). */
gz_disc_err_t gz_disc_tlv_next(const uint8_t *b, size_t n, size_t *at, uint64_t *type, size_t *start,
                               const uint8_t **v, size_t *len)
{
    rd_t r;
    rec_t rec;
    gz_disc_err_t e;
    r.b = b; r.n = n; r.at = *at;
    if ((e = next_rec(&r, &rec)) != GZ_DISC_OK) return e;
    *at = r.at; *type = rec.type; *start = rec.start; *v = rec.v; *len = rec.len;
    return GZ_DISC_OK;
}

size_t gz_disc_tlv_put(uint8_t *out, size_t at, size_t cap, uint8_t type, const uint8_t *v, size_t len)
{
    return put_rec(out, at, cap, type, v, len);
}

void gz_disc_th(const char *tag, const uint8_t *b, size_t n, uint8_t out[32])
{
    tagged(tag, b, n, out);
}

int gz_disc_verify(const gz_tree_crypto_t *c, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    return c && c->verify && c->verify(c->ctx, msg, pub, sig) == 1;
}

int gz_disc_point_ok(const gz_tree_crypto_t *c, const uint8_t pub[33])
{
    return c && c->point_valid && c->point_valid(c->ctx, pub) == 1;
}

/* ------------------------------------------------------------ parsing */

gz_disc_err_t gz_disc_anchor_parse(const uint8_t *b, size_t n, gz_disc_anchor_t *out)
{
    rd_t r;
    rec_t rec;
    uint64_t last = 0;
    int first = 1;
    unsigned seen = 0;   /* bit k: record 2k present */
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n == 0) return GZ_DISC_E_LENGTH;
    if (n > GZ_DISC_ANCHOR_MAX) return GZ_DISC_E_TOO_LONG;
    r.b = b; r.n = n; r.at = 0;
    while (r.at < r.n) {
        if ((e = next_rec(&r, &rec)) != GZ_DISC_OK) return e;
        if (!first && rec.type <= last) return GZ_DISC_E_ORDER;
        first = 0;
        last = rec.type;
        switch (rec.type) {
        case GZ_DA_CHANNEL:
            if (rec.len < 1) return GZ_DISC_E_LENGTH;
            out->channel = rec.v; out->channel_len = rec.len; seen |= 1u << 1;
            break;
        case GZ_DA_OUTPOINT:
            if (rec.len != 36) return GZ_DISC_E_LENGTH;
            memcpy(out->outpoint, rec.v, 36); seen |= 1u << 2;
            break;
        case GZ_DA_VALID_UNTIL:
            if (rec.len != 4) return GZ_DISC_E_LENGTH;
            out->valid_until = be32(rec.v); seen |= 1u << 3;
            break;
        case GZ_DA_COIN_SIG:
            if (rec.len != 64) return GZ_DISC_E_LENGTH;
            memcpy(out->coin_sig, rec.v, 64); seen |= 1u << 4;
            break;
        default:
            if (rec.type % 2 == 0) return GZ_DISC_E_UNKNOWN_EVEN;
        }
    }
    /* Exactly one kind: a coin has 4, 6 and 8; a channel 2 alone. */
    if (seen == ((1u << 2) | (1u << 3) | (1u << 4))) out->kind = GZ_DISC_ANCHOR_COIN;
    else if (seen == (1u << 1)) out->kind = GZ_DISC_ANCHOR_CHANNEL;
    else return GZ_DISC_E_ANCHOR;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_listing_parse(const uint8_t *b, size_t n, gz_disc_listing_t *out)
{
    rd_t r;
    rec_t rec;
    uint64_t last = 0;
    int first = 1;
    size_t sig_at = 0;
    unsigned seen = 0;
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n > GZ_DISC_LISTING_MAX) return GZ_DISC_E_TOO_LONG;
    r.b = b; r.n = n; r.at = 0;
    while (r.at < r.n) {
        if ((e = next_rec(&r, &rec)) != GZ_DISC_OK) return e;
        if (!first && rec.type <= last) return GZ_DISC_E_ORDER;
        if (seen & (1u << 7)) return GZ_DISC_E_AFTER_SIG;   /* 240 must be the last record */
        first = 0;
        last = rec.type;
        switch (rec.type) {
        case GZ_DL_HOST_KEY:
            if (rec.len != 33) return GZ_DISC_E_LENGTH;
            memcpy(out->host_key, rec.v, 33); seen |= 1u << 1;
            break;
        case GZ_DL_OUTER:
            if (rec.len < 1 || rec.len > GZ_TERMS_OUTER_MAX) return GZ_DISC_E_LENGTH;
            out->outer = rec.v; out->outer_len = rec.len; seen |= 1u << 2;
            break;
        case GZ_DL_START:
            if (rec.len != 4) return GZ_DISC_E_LENGTH;
            out->start_height = be32(rec.v); seen |= 1u << 3;
            break;
        case GZ_DL_EXPIRY:
            if (rec.len != 4) return GZ_DISC_E_LENGTH;
            out->expiry_height = be32(rec.v); seen |= 1u << 4;
            break;
        case GZ_DL_ANCHOR:
            if (rec.len < 1 || rec.len > GZ_DISC_ANCHOR_MAX) return GZ_DISC_E_LENGTH;
            if ((e = gz_disc_anchor_parse(rec.v, rec.len, &out->anchor)) != GZ_DISC_OK) return e;
            seen |= 1u << 5;
            break;
        case GZ_DL_SIG:
            if (rec.len != 64) return GZ_DISC_E_LENGTH;
            memcpy(out->sig, rec.v, 64); sig_at = rec.start; seen |= 1u << 7;
            break;
        default:
            if (rec.type % 2 == 0) return GZ_DISC_E_UNKNOWN_EVEN;
            out->n_unknown_odd++;
        }
    }
    if ((seen & 0x9eu) != 0x9eu) return GZ_DISC_E_MISSING;   /* 2, 4, 6, 8 and 240 */
    tagged("gazpacho/listing", b, sig_at, out->listing_digest);
    gz_terms_outer_digest(out->outer, out->outer_len, out->listing_id);
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_withdrawal_parse(const uint8_t *b, size_t n, gz_disc_withdrawal_t *out)
{
    rd_t r;
    rec_t rec;
    uint64_t last = 0;
    int first = 1;
    size_t sig_at = 0;
    unsigned seen = 0;
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n > GZ_DISC_WITHDRAWAL_MAX) return GZ_DISC_E_TOO_LONG;
    r.b = b; r.n = n; r.at = 0;
    while (r.at < r.n) {
        if ((e = next_rec(&r, &rec)) != GZ_DISC_OK) return e;
        if (!first && rec.type <= last) return GZ_DISC_E_ORDER;
        if (seen & (1u << 7)) return GZ_DISC_E_AFTER_SIG;
        first = 0;
        last = rec.type;
        switch (rec.type) {
        case GZ_DW_HOST_KEY:
            if (rec.len != 33) return GZ_DISC_E_LENGTH;
            memcpy(out->host_key, rec.v, 33); seen |= 1u << 1;
            break;
        case GZ_DW_LISTING_ID:
            if (rec.len != 32) return GZ_DISC_E_LENGTH;
            memcpy(out->listing_id, rec.v, 32); seen |= 1u << 2;
            break;
        case GZ_DW_HEIGHT:
            if (rec.len != 4) return GZ_DISC_E_LENGTH;
            out->withdrawn_height = be32(rec.v); seen |= 1u << 3;
            break;
        case GZ_DW_SIG:
            if (rec.len != 64) return GZ_DISC_E_LENGTH;
            memcpy(out->sig, rec.v, 64); sig_at = rec.start; seen |= 1u << 7;
            break;
        default:
            if (rec.type % 2 == 0) return GZ_DISC_E_UNKNOWN_EVEN;
            out->n_unknown_odd++;
        }
    }
    if ((seen & 0x8eu) != 0x8eu) return GZ_DISC_E_MISSING;   /* 2, 4, 6 and 240 */
    tagged("gazpacho/withdrawal", b, sig_at, out->digest);
    return GZ_DISC_OK;
}

gz_disc_rec_t gz_disc_classify(const uint8_t *b, size_t n)
{
    gz_disc_withdrawal_t w;
    gz_disc_listing_t l;
    if (gz_disc_withdrawal_parse(b, n, &w) == GZ_DISC_OK) return GZ_DISC_REC_WITHDRAWAL;
    /* A withdrawal never has record 8, and record 4 of a listing is the outer
     * record, always longer than 32 bytes (its chain alone takes 34). */
    if (gz_disc_listing_parse(b, n, &l) == GZ_DISC_OK && l.outer_len > 32) return GZ_DISC_REC_LISTING;
    return GZ_DISC_REC_NONE;
}

void gz_disc_anchor_digest(const uint8_t chain[32], const uint8_t host_key[33], const uint8_t outpoint[36],
                           uint32_t valid_until, uint8_t out[32])
{
    tr_sha256_t s;
    uint8_t h[4];
    put32(h, valid_until);
    tr_tagged_init(&s, "gazpacho/anchor");
    tr_sha256_write(&s, chain, 32);
    tr_sha256_write(&s, host_key, 33);
    tr_sha256_write(&s, outpoint, 36);
    tr_sha256_write(&s, h, 4);
    tr_sha256_done(&s, out);
}

uint32_t gz_disc_allowance(uint64_t value, uint64_t unit)
{
    uint64_t k;
    if (unit == 0 || value < unit / 4) return 0;
    k = value / unit;
    if (k < 1) k = 1;
    return k > GZ_DISC_HOST_CAP ? GZ_DISC_HOST_CAP : (uint32_t)k;
}

/* ------------------------------------------------------------ checks */

static int verify(const gz_tree_crypto_t *c, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    return c && c->verify && c->verify(c->ctx, msg, pub, sig) == 1;
}

static int point_ok(const gz_tree_crypto_t *c, const uint8_t pub[33])
{
    return c && c->point_valid && c->point_valid(c->ctx, pub) == 1;
}

gz_disc_err_t gz_disc_coin_check(const gz_disc_ctx_t *ctx, const uint8_t host_key[33], const gz_disc_anchor_t *a,
                                 uint32_t expiry, uint32_t tip, uint64_t *value)
{
    gz_disc_coin_t coin;
    uint8_t dg[32], q[33];
    if (!ctx || !host_key || !a || a->kind != GZ_DISC_ANCHOR_COIN) return GZ_DISC_E_ARGUMENT;
    if (a->valid_until < expiry || a->valid_until <= tip) return GZ_DISC_E_ANCHOR_UNTIL;
    memset(&coin, 0, sizeof coin);
    if (!ctx->chain_view || !ctx->chain_view->coin || ctx->chain_view->coin(ctx->chain_view->ctx, a->outpoint, &coin) != 1)
        return GZ_DISC_E_ANCHOR_UNKNOWN;
    /* P2TR key path only: OP_1 OP_PUSHBYTES_32 Q (9.1). */
    if (coin.script_len != 34 || coin.script[0] != 0x51 || coin.script[1] != 0x20) return GZ_DISC_E_ANCHOR_SCRIPT;
    q[0] = 0x02;
    memcpy(q + 1, coin.script + 2, 32);
    gz_disc_anchor_digest(ctx->chain, host_key, a->outpoint, a->valid_until, dg);
    if (!verify(ctx->crypto, dg, q, a->coin_sig)) return GZ_DISC_E_ANCHOR_SIG;
    if (coin.spent) return GZ_DISC_E_ANCHOR_SPENT;
    if (coin.confirmations < GZ_DISC_MIN_CONF) return GZ_DISC_E_ANCHOR_CONF;
    if (value) *value = coin.value_sat;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_listing_check(const uint8_t *b, size_t n, const gz_disc_ctx_t *ctx, gz_disc_carrier_t carrier,
                                    uint32_t tip, uint64_t now, gz_disc_checked_t *out)
{
    gz_terms_outer_t o;
    gz_disc_err_t e;
    gz_disc_listing_t *l;
    if (!b || !ctx || !out || !ctx->crypto) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    l = &out->l;
    /* L1 */
    if ((e = gz_disc_listing_parse(b, n, l)) != GZ_DISC_OK) return e;
    /* L2: terms.md 2, then 7 steps 4 and 5 (the bounds, and the host key a point). */
    if (gz_terms_decode_outer(l->outer, l->outer_len, &ctx->policy, &o) != GZ_TERMS_OK) return GZ_DISC_E_OUTER;
    if (memcmp(o.chain, ctx->chain, 32) != 0) return GZ_DISC_E_CHAIN;
    if (!point_ok(ctx->crypto, o.host_key)) return GZ_DISC_E_OUTER;
    if (o.profile == 4) return GZ_DISC_E_CIRCLE;
    /* L3 */
    if (memcmp(l->host_key, o.host_key, 33) != 0) return GZ_DISC_E_HOST_KEY;
    if (!verify(ctx->crypto, l->listing_digest, l->host_key, l->sig)) return GZ_DISC_E_SIG;
    /* L4 */
    if (l->start_height > (uint64_t)tip + GZ_DISC_AHEAD) return GZ_DISC_E_AHEAD;
    if (l->expiry_height < l->start_height || l->expiry_height > (uint64_t)l->start_height + GZ_DISC_LIFETIME_MAX)
        return GZ_DISC_E_HEIGHTS;
    if (tip >= l->expiry_height) return GZ_DISC_E_EXPIRED;
    if (now >= o.deadline) return GZ_DISC_E_DEADLINE;
    /* L5 (9.3; 14.1: coin anchors only where an anchor is needed) */
    if (l->anchor.kind == GZ_DISC_ANCHOR_NONE) {
        if (carrier == GZ_DISC_NOSTR) return GZ_DISC_E_ANCHOR_MISSING;
    } else if (l->anchor.kind == GZ_DISC_ANCHOR_CHANNEL) {
        /* 14.1: shown only from a direct query to a host the user chose, where
         * no anchor is needed; never counted as a checked anchor. */
        if (carrier != GZ_DISC_DIRECT) return GZ_DISC_E_ANCHOR_KIND;
    } else {
        e = gz_disc_coin_check(ctx, l->host_key, &l->anchor, l->expiry_height, tip, &out->anchor_value);
        if (e != GZ_DISC_OK) return e;
    }
    out->profile = o.profile;
    out->deadline = o.deadline;
    out->channel_sat = o.channel_sat;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_withdrawal_check(const uint8_t *b, size_t n, const gz_disc_ctx_t *ctx, uint32_t tip,
                                       gz_disc_withdrawal_t *out)
{
    gz_disc_err_t e;
    if (!b || !ctx || !out || !ctx->crypto) return GZ_DISC_E_ARGUMENT;
    if ((e = gz_disc_withdrawal_parse(b, n, out)) != GZ_DISC_OK) return e;
    if (!point_ok(ctx->crypto, out->host_key)) return GZ_DISC_E_HOST_KEY;
    if (!verify(ctx->crypto, out->digest, out->host_key, out->sig)) return GZ_DISC_E_SIG;
    if (out->withdrawn_height > (uint64_t)tip + GZ_DISC_AHEAD) return GZ_DISC_E_AHEAD;
    return GZ_DISC_OK;
}

/* ------------------------------------------------------------ building */

/* Nothing here signs: a builder writes what is to be signed, and a seal
 * checks the signature it is handed before writing it (see listing.h). */

gz_disc_err_t gz_disc_listing_prepare(const gz_disc_listing_in_t *in, uint8_t *out, size_t cap, size_t *body_len,
                                      uint8_t digest[32])
{
    gz_terms_outer_t o;
    gz_disc_anchor_t a;
    uint8_t h[4];
    size_t at = 0;
    if (!in || !in->outer || !out || !body_len || !digest) return GZ_DISC_E_ARGUMENT;
    *body_len = 0;
    if (in->outer_len < 1 || in->outer_len > GZ_TERMS_OUTER_MAX) return GZ_DISC_E_ARGUMENT;
    if (gz_terms_parse_outer(in->outer, in->outer_len, &o) != GZ_TERMS_OK || o.profile == 4) return GZ_DISC_E_ARGUMENT;
    if (in->expiry_height < in->start_height ||
        in->expiry_height > (uint64_t)in->start_height + GZ_DISC_LIFETIME_MAX)
        return GZ_DISC_E_ARGUMENT;
    if (in->anchor && (in->anchor_len > GZ_DISC_ANCHOR_MAX || gz_disc_anchor_parse(in->anchor, in->anchor_len, &a) != GZ_DISC_OK))
        return GZ_DISC_E_ARGUMENT;
    at = put_rec(out, at, cap, GZ_DL_HOST_KEY, o.host_key, 33);
    if (at) at = put_rec(out, at, cap, GZ_DL_OUTER, in->outer, in->outer_len);
    put32(h, in->start_height);
    if (at) at = put_rec(out, at, cap, GZ_DL_START, h, 4);
    put32(h, in->expiry_height);
    if (at) at = put_rec(out, at, cap, GZ_DL_EXPIRY, h, 4);
    if (at && in->anchor) at = put_rec(out, at, cap, GZ_DL_ANCHOR, in->anchor, in->anchor_len);
    /* room for record 240 (66 bytes), within the cap and 4,817 bytes */
    if (!at || cap - at < 66 || at + 66 > GZ_DISC_LISTING_MAX) return GZ_DISC_E_ARGUMENT;
    tagged("gazpacho/listing", out, at, digest);
    *body_len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_listing_seal(uint8_t *buf, size_t cap, size_t body_len, const uint8_t sig[64],
                                   const gz_tree_crypto_t *crypto, size_t *len)
{
    gz_disc_listing_t l;
    size_t at;
    if (!buf || !sig || !crypto || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    at = put_rec(buf, body_len, cap, GZ_DL_SIG, sig, 64);
    /* What leaves decodes as it will be read, and its signature is the host's. */
    if (!at || gz_disc_listing_parse(buf, at, &l) != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
    if (!verify(crypto, l.listing_digest, l.host_key, sig)) return GZ_DISC_E_SIG_IN;
    *len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_withdrawal_prepare(const uint8_t host_key[33], const uint8_t listing_id[32], uint32_t height,
                                         const gz_tree_crypto_t *crypto, uint8_t *out, size_t cap, size_t *body_len,
                                         uint8_t digest[32])
{
    uint8_t h[4];
    size_t at = 0;
    if (!host_key || !listing_id || !out || !body_len || !digest || !crypto) return GZ_DISC_E_ARGUMENT;
    *body_len = 0;
    if (!point_ok(crypto, host_key)) return GZ_DISC_E_ARGUMENT;
    at = put_rec(out, at, cap, GZ_DW_HOST_KEY, host_key, 33);
    if (at) at = put_rec(out, at, cap, GZ_DW_LISTING_ID, listing_id, 32);
    put32(h, height);
    if (at) at = put_rec(out, at, cap, GZ_DW_HEIGHT, h, 4);
    if (!at || cap - at < 66) return GZ_DISC_E_ARGUMENT;
    tagged("gazpacho/withdrawal", out, at, digest);
    *body_len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_withdrawal_seal(uint8_t *buf, size_t cap, size_t body_len, const uint8_t sig[64],
                                      const gz_tree_crypto_t *crypto, size_t *len)
{
    gz_disc_withdrawal_t w;
    size_t at;
    if (!buf || !sig || !crypto || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    at = put_rec(buf, body_len, cap, GZ_DW_SIG, sig, 64);
    if (!at || gz_disc_withdrawal_parse(buf, at, &w) != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
    if (!verify(crypto, w.digest, w.host_key, sig)) return GZ_DISC_E_SIG_IN;
    *len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_coin_anchor_build(const uint8_t chain[32], const uint8_t host_key[33],
                                        const uint8_t outpoint[36], uint32_t valid_until, const uint8_t q[32],
                                        const uint8_t coin_sig[64], const gz_tree_crypto_t *crypto,
                                        uint8_t *out, size_t cap, size_t *len)
{
    uint8_t h[4], dg[32], key[33];
    size_t at = 0;
    if (!chain || !host_key || !outpoint || !q || !coin_sig || !out || !len || !crypto) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    key[0] = 0x02;
    memcpy(key + 1, q, 32);
    gz_disc_anchor_digest(chain, host_key, outpoint, valid_until, dg);
    if (!verify(crypto, dg, key, coin_sig)) return GZ_DISC_E_SIG_IN;
    at = put_rec(out, at, cap, GZ_DA_OUTPOINT, outpoint, 36);
    put32(h, valid_until);
    if (at) at = put_rec(out, at, cap, GZ_DA_VALID_UNTIL, h, 4);
    if (at) at = put_rec(out, at, cap, GZ_DA_COIN_SIG, coin_sig, 64);
    if (!at) return GZ_DISC_E_ARGUMENT;
    *len = at;
    return GZ_DISC_OK;
}

const char *gz_disc_err_name(gz_disc_err_t e)
{
    switch (e) {
    case GZ_DISC_OK: return "ok";
    case GZ_DISC_E_TOO_LONG: return "too_long";
    case GZ_DISC_E_TRUNCATED: return "truncated";
    case GZ_DISC_E_NOT_MINIMAL: return "not_minimal";
    case GZ_DISC_E_ORDER: return "order";
    case GZ_DISC_E_UNKNOWN_EVEN: return "unknown_even";
    case GZ_DISC_E_AFTER_SIG: return "after_sig";
    case GZ_DISC_E_LENGTH: return "length";
    case GZ_DISC_E_MISSING: return "missing";
    case GZ_DISC_E_OUTER: return "outer";
    case GZ_DISC_E_CIRCLE: return "circle";
    case GZ_DISC_E_CHAIN: return "chain";
    case GZ_DISC_E_HOST_KEY: return "host_key";
    case GZ_DISC_E_SIG: return "sig";
    case GZ_DISC_E_AHEAD: return "ahead";
    case GZ_DISC_E_HEIGHTS: return "heights";
    case GZ_DISC_E_EXPIRED: return "expired";
    case GZ_DISC_E_DEADLINE: return "deadline";
    case GZ_DISC_E_ANCHOR: return "anchor";
    case GZ_DISC_E_ANCHOR_MISSING: return "anchor_missing";
    case GZ_DISC_E_ANCHOR_KIND: return "anchor_kind";
    case GZ_DISC_E_ANCHOR_UNKNOWN: return "anchor_unknown";
    case GZ_DISC_E_ANCHOR_SCRIPT: return "anchor_script";
    case GZ_DISC_E_ANCHOR_SIG: return "anchor_sig";
    case GZ_DISC_E_ANCHOR_SPENT: return "anchor_spent";
    case GZ_DISC_E_ANCHOR_CONF: return "anchor_conf";
    case GZ_DISC_E_ANCHOR_UNTIL: return "anchor_until";
    case GZ_DISC_E_WITHDRAWN: return "withdrawn";
    case GZ_DISC_E_SUPERSEDED: return "superseded";
    case GZ_DISC_E_FULL: return "full";
    case GZ_DISC_E_OVER_CAP: return "over_cap";
    case GZ_DISC_E_KIND: return "kind";
    case GZ_DISC_E_DIRECTION: return "direction";
    case GZ_DISC_E_SCOPE: return "scope";
    case GZ_DISC_E_RESERVED: return "reserved";
    case GZ_DISC_E_ENTRIES: return "entries";
    case GZ_DISC_E_AS_OF: return "as_of";
    case GZ_DISC_E_UNASKED: return "unasked";
    case GZ_DISC_E_LATE: return "late";
    case GZ_DISC_E_WRONG_HOST: return "wrong_host";
    case GZ_DISC_E_NOT_ASKED: return "not_asked";
    case GZ_DISC_E_BUDGET: return "budget";
    case GZ_DISC_E_RATE: return "rate";
    case GZ_DISC_E_NONE: return "none";
    case GZ_DISC_E_ONE_OF: return "one_of";
    case GZ_DISC_E_SIG_IN: return "sig_in";
    case GZ_DISC_E_ARGUMENT: return "argument";
    }
    return "?";
}

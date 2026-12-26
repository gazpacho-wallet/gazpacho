/* The rung verifier (tower piece T-1; gazpacho/tower_verify.h;
 * spec/watchtower.md 4.4). Pure: no input or output, no allocation, no
 * global state written. Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/tower_verify.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>
#include <string.h>

/* ------------------------------------------------------------ the classes */

/* simple taproot channels' NUMS point, x-only (spec/channel.md 4.3) */
static const uint8_t NUMS[32] = {0xdc, 0xa0, 0x94, 0x75, 0x11, 0x09, 0xd0, 0xbd, 0x05, 0x5d, 0x03,
                                 0x56, 0x58, 0x74, 0xe8, 0x27, 0x6d, 0xd5, 0x3e, 0x92, 0x6b, 0x44,
                                 0xe3, 0xbd, 0x1b, 0xb6, 0xbf, 0x4b, 0xc1, 0x30, 0xa2, 0x79};

#define LEAF_REVOKE_LEN 68u   /* 20 <delayed> 75 20 <revocation> ac */
#define LEAF_SUCCESS_LEN 63u  /* 82 01 20 88 a9 14 <h160> 88 20 <htlc key> ad 51 b2 */
#define CONTROL_LEN 65u       /* (0xc0 | parity) || internal key || one sibling: a two-leaf tree */
#define LEAF_VERSION 0xc0u

typedef struct cls_rule {
    uint8_t implemented;
    uint8_t path;            /* the one path the class takes */
    uint8_t n_wit;           /* witness items of input 0 */
    uint16_t wit_len[4];     /* each item's exact length */
    uint32_t max_weight;     /* with a 34-byte output script */
    uint32_t max_bytes;
} cls_rule;

/* Each class: version 3, one input, one output, lock time 0 (checked in
 * stage 1 for every implemented class). Weights: the non-witness part is
 * 94 bytes with a 34-byte output (version 4, counts 2, input 41, output 43,
 * lock time 4), 376 weight units; the witness adds marker and flag (2), its
 * item count (1) and each item with its one-byte length. */
static const cls_rule RULES[GZ_TWV_N_CLASSES] = {
    /* PEN_TO_LOCAL: sig, revoke leaf, control block: 376 + 2 + 1 + 65 + 69 + 66 = 579 */
    {1, GZ_TWV_PATH_REVOKE_LEAF, 3, {64, LEAF_REVOKE_LEN, CONTROL_LEN, 0}, 579, 297},
    /* PEN_PAYMENT and PEN_SECOND: one key-path signature: 376 + 2 + 1 + 65 = 444 */
    {1, GZ_TWV_PATH_KEY, 1, {64, 0, 0, 0}, 444, 162},
    {1, GZ_TWV_PATH_KEY, 1, {64, 0, 0, 0}, 444, 162},
    /* CLAIM: sig, secret, success leaf, control block: 376 + 2 + 1 + 65 + 33 + 64 + 66 = 607 */
    {1, GZ_TWV_PATH_OFFERED_SUCCESS, 4, {64, 32, LEAF_SUCCESS_LEN, CONTROL_LEN}, 607, 325},
    {0, 0, 0, {0, 0, 0, 0}, 0, 0},
    {0, 0, 0, {0, 0, 0, 0}, 0, 0},
    {0, 0, 0, {0, 0, 0, 0}, 0, 0},
};

uint32_t gz_twv_class_max_weight(uint8_t cls)
{
    return cls < GZ_TWV_N_CLASSES ? RULES[cls].max_weight : 0;
}

uint32_t gz_twv_class_max_bytes(uint8_t cls)
{
    return cls < GZ_TWV_N_CLASSES ? RULES[cls].max_bytes : 0;
}

const char *gz_twv_verdict_name(int v)
{
    static const char *const N[GZ_TWV_N_VERDICTS] = {
        "valid",         "valid_below_floor", "r_arg",      "r_class_unknown", "r_class_unsupported",
        "r_prevout",     "r_size",            "r_parse",    "r_version",       "r_shape",
        "r_outpoint",    "r_scriptsig",       "r_sequence", "r_locktime",      "r_output_script",
        "r_witness",         "r_leaf",     "r_control",       "r_delay",
        "r_hashlock",    "r_commitment",      "r_amount",   "r_dust",          "r_signature"};
    return v >= 0 && v < GZ_TWV_N_VERDICTS ? N[v] : "?";
}

/* ---------------------------------------------------------- hashing, counted */

static void sha_init(crypto_hash_sha256_state *s, gz_twv_work *w)
{
    crypto_hash_sha256_init(s);
    w->hash_calls++;
}

static void sha_put(crypto_hash_sha256_state *s, gz_twv_work *w, const uint8_t *p, size_t n)
{
    crypto_hash_sha256_update(s, p, (unsigned long long)n);
    w->hashed += (uint32_t)n;
}

static void sha(gz_twv_work *w, const uint8_t *p, size_t n, uint8_t out[32])
{
    crypto_hash_sha256_state s;
    sha_init(&s, w);
    sha_put(&s, w, p, n);
    crypto_hash_sha256_final(&s, out);
}

/* BIP 340's tagged hash, started: SHA256(SHA256(tag) || SHA256(tag) || ...). */
static void tagged_init(crypto_hash_sha256_state *s, gz_twv_work *w, const char *tag)
{
    uint8_t th[32];
    sha(w, (const uint8_t *)tag, strlen(tag), th);
    sha_init(s, w);
    sha_put(s, w, th, 32);
    sha_put(s, w, th, 32);
}

/* RIPEMD-160 of a 32-byte message (OP_HASH160's second half, over a SHA-256
 * digest): one padded 64-byte block. */
static uint32_t rol(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32u - n));
}

static uint32_t rmd_f(unsigned j, uint32_t x, uint32_t y, uint32_t z)
{
    if (j < 16) return x ^ y ^ z;
    if (j < 32) return (x & y) | (~x & z);
    if (j < 48) return (x | ~y) ^ z;
    if (j < 64) return (x & z) | (y & ~z);
    return x ^ (y | ~z);
}

static void ripemd160_32(gz_twv_work *w, const uint8_t m[32], uint8_t out[20])
{
    static const uint8_t R1[80] = {0, 1, 2,  3,  4,  5,  6,  7,  8, 9, 10, 11, 12, 13, 14, 15, 7,  4,  13, 1,
                                   10, 6, 15, 3,  12, 0,  9,  5,  2, 14, 11, 8,  3,  10, 14, 4,  9,  15, 8,  1,
                                   2, 7, 0,  6,  13, 11, 5,  12, 1, 9,  11, 10, 0,  8,  12, 4,  13, 3,  7,  15,
                                   14, 5, 6,  2,  4,  0,  5,  9,  7, 12, 2,  10, 14, 1,  3,  8,  11, 6,  15, 13};
    static const uint8_t R2[80] = {5,  14, 7,  0, 9, 2,  11, 4,  13, 6,  15, 8,  1,  10, 3,  12, 6,  11, 3,  7,
                                   0,  13, 5,  10, 14, 15, 8,  12, 4,  9,  1,  2,  15, 5,  1,  3,  7,  14, 6,  9,
                                   11, 8,  12, 2, 10, 0,  4,  13, 8,  6,  4,  1,  3,  11, 15, 0,  5,  12, 2,  13,
                                   9,  7,  10, 14, 12, 15, 10, 4,  1,  5,  8,  7,  6,  2,  13, 14, 0,  3,  9,  11};
    static const uint8_t S1[80] = {11, 14, 15, 12, 5,  8,  7,  9,  11, 13, 14, 15, 6,  7,  9,  8,  7,  6,  8,  13,
                                   11, 9,  7,  15, 7,  12, 15, 9,  11, 7,  13, 12, 11, 13, 6,  7,  14, 9,  13, 15,
                                   14, 8,  13, 6,  5,  12, 7,  5,  11, 12, 14, 15, 14, 15, 9,  8,  9,  14, 5,  6,
                                   8,  6,  5,  12, 9,  15, 5,  11, 6,  8,  13, 12, 5,  12, 13, 14, 11, 8,  5,  6};
    static const uint8_t S2[80] = {8,  9,  9,  11, 13, 15, 15, 5,  7,  7,  8,  11, 14, 14, 12, 6,  9,  13, 15, 7,
                                   12, 8,  9,  11, 7,  7,  12, 7,  6,  15, 13, 11, 9,  7,  15, 11, 8,  6,  6,  14,
                                   12, 13, 5,  14, 13, 13, 7,  5,  15, 5,  8,  11, 14, 14, 6,  14, 6,  9,  12, 9,
                                   12, 5,  15, 8,  8,  5,  12, 9,  12, 5,  14, 6,  8,  13, 6,  5,  15, 13, 11, 11};
    static const uint32_t K1[5] = {0x00000000u, 0x5a827999u, 0x6ed9eba1u, 0x8f1bbcdcu, 0xa953fd4eu};
    static const uint32_t K2[5] = {0x50a28be6u, 0x5c4dd124u, 0x6d703ef3u, 0x7a6d76e9u, 0x00000000u};
    uint32_t X[16], h[5] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u};
    uint32_t al, bl, cl, dl, el, ar, br, cr, dr, er, t;
    unsigned j;
    w->hash_calls++;
    w->hashed += 32;
    for (j = 0; j < 8; j++)
        X[j] = (uint32_t)m[4 * j] | (uint32_t)m[4 * j + 1] << 8 | (uint32_t)m[4 * j + 2] << 16 |
               (uint32_t)m[4 * j + 3] << 24;
    X[8] = 0x80u;   /* the padding bit after 32 bytes */
    for (j = 9; j < 14; j++) X[j] = 0;
    X[14] = 256u;   /* the length in bits, little-endian */
    X[15] = 0;
    al = ar = h[0];
    bl = br = h[1];
    cl = cr = h[2];
    dl = dr = h[3];
    el = er = h[4];
    for (j = 0; j < 80; j++) {
        t = rol(al + rmd_f(j, bl, cl, dl) + X[R1[j]] + K1[j / 16], S1[j]) + el;
        al = el;
        el = dl;
        dl = rol(cl, 10);
        cl = bl;
        bl = t;
        t = rol(ar + rmd_f(79 - j, br, cr, dr) + X[R2[j]] + K2[j / 16], S2[j]) + er;
        ar = er;
        er = dr;
        dr = rol(cr, 10);
        cr = br;
        br = t;
    }
    t = h[1] + cl + dr;
    h[1] = h[2] + dl + er;
    h[2] = h[3] + el + ar;
    h[3] = h[4] + al + br;
    h[4] = h[0] + bl + cr;
    h[0] = t;
    for (j = 0; j < 5; j++) {
        out[4 * j] = (uint8_t)h[j];
        out[4 * j + 1] = (uint8_t)(h[j] >> 8);
        out[4 * j + 2] = (uint8_t)(h[j] >> 16);
        out[4 * j + 3] = (uint8_t)(h[j] >> 24);
    }
}

/* -------------------------------------------------- the parser: no allocation */

#define V_MAX_IN 2u    /* more than any class allows: anything above is refused while parsing */
#define V_MAX_OUT 2u
#define V_MAX_WIT 4u

typedef struct vin {
    const uint8_t *prev;   /* 32-byte txid, then vout */
    uint32_t vout, seq;
    uint64_t ss_len;
    size_t n_wit;
    const uint8_t *wit[V_MAX_WIT];
    size_t wit_len[V_MAX_WIT];
} vin;

typedef struct vout {
    uint64_t value;
    const uint8_t *spk;
    size_t spk_len;
} vout;

typedef struct vtx {
    uint32_t version, locktime;
    size_t n_in, n_out;
    vin in[V_MAX_IN];
    vout out[V_MAX_OUT];
    int segwit;
    size_t io_start, io_end, lock_off;   /* the ranges the txid hashes */
    uint64_t weight;
} vtx;

typedef struct rd {
    const uint8_t *p;
    size_t len, off;
} rd;

static int need(const rd *r, uint64_t n)
{
    return r->len - r->off >= n;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int get32(rd *r, uint32_t *v)
{
    if (!need(r, 4)) return -1;
    *v = le32(r->p + r->off);
    r->off += 4;
    return 0;
}

/* CompactSize, minimally encoded. The rung is at most GZ_TWV_MAX_RUNG bytes,
 * so a count above 0xfc can only be a length that runs past the end: both
 * longer forms are read and then refused by the bounds that follow. */
static int varint(rd *r, uint64_t *v)
{
    uint8_t b;
    if (!need(r, 1)) return -1;
    b = r->p[r->off++];
    if (b < 0xfd) {
        *v = b;
        return 0;
    }
    if (b == 0xfd) {
        if (!need(r, 2)) return -1;
        *v = (uint64_t)r->p[r->off] | (uint64_t)r->p[r->off + 1] << 8;
        r->off += 2;
        return *v < 0xfd ? -1 : 0;
    }
    if (b == 0xfe) {
        uint32_t x;
        if (get32(r, &x)) return -1;
        *v = x;
        return *v <= 0xffffu ? -1 : 0;
    }
    {
        uint32_t lo, hi;
        if (get32(r, &lo) || get32(r, &hi)) return -1;
        *v = (uint64_t)hi << 32 | lo;
        return *v <= 0xffffffffu ? -1 : 0;
    }
}

static int skip(rd *r, uint64_t n)
{
    if (!need(r, n)) return -1;
    r->off += (size_t)n;
    return 0;
}

/* Exactly one transaction in raw[0..len). Returns 0, or the refusal:
 * R_PARSE for anything malformed, R_SHAPE for more inputs or outputs than
 * any class has, R_WITNESS for more witness items than any class has. */
static gz_twv_verdict parse(const uint8_t *raw, size_t len, vtx *t)
{
    rd r;
    uint64_t n, i;
    size_t wit_start = 0;
    memset(t, 0, sizeof *t);
    r.p = raw;
    r.len = len;
    r.off = 0;
    if (get32(&r, &t->version)) return GZ_TWV_R_PARSE;
    if (need(&r, 2) && raw[r.off] == 0x00) {
        if (raw[r.off + 1] != 0x01) return GZ_TWV_R_PARSE;
        t->segwit = 1;
        r.off += 2;
    }
    t->io_start = r.off;
    if (varint(&r, &n) || n == 0) return GZ_TWV_R_PARSE;
    if (n > V_MAX_IN) return GZ_TWV_R_SHAPE;
    t->n_in = (size_t)n;
    for (i = 0; i < n; i++) {
        vin *in = &t->in[i];
        if (!need(&r, 36)) return GZ_TWV_R_PARSE;
        in->prev = raw + r.off;
        in->vout = le32(raw + r.off + 32);
        r.off += 36;
        if (varint(&r, &in->ss_len) || skip(&r, in->ss_len)) return GZ_TWV_R_PARSE;
        if (get32(&r, &in->seq)) return GZ_TWV_R_PARSE;
    }
    if (varint(&r, &n) || n == 0) return GZ_TWV_R_PARSE;
    if (n > V_MAX_OUT) return GZ_TWV_R_SHAPE;
    t->n_out = (size_t)n;
    for (i = 0; i < n; i++) {
        vout *o = &t->out[i];
        uint32_t lo, hi;
        uint64_t sl;
        if (get32(&r, &lo) || get32(&r, &hi)) return GZ_TWV_R_PARSE;
        o->value = (uint64_t)hi << 32 | lo;
        if (varint(&r, &sl) || !need(&r, sl)) return GZ_TWV_R_PARSE;
        o->spk = raw + r.off;
        o->spk_len = (size_t)sl;
        r.off += (size_t)sl;
    }
    t->io_end = r.off;
    if (t->segwit) {
        int any = 0;
        wit_start = r.off;
        for (i = 0; i < t->n_in; i++) {
            vin *in = &t->in[i];
            uint64_t k;
            if (varint(&r, &n)) return GZ_TWV_R_PARSE;
            if (n > V_MAX_WIT) return GZ_TWV_R_WITNESS;
            in->n_wit = (size_t)n;
            if (n) any = 1;
            for (k = 0; k < n; k++) {
                uint64_t il;
                if (varint(&r, &il) || !need(&r, il)) return GZ_TWV_R_PARSE;
                in->wit[k] = raw + r.off;
                in->wit_len[k] = (size_t)il;
                r.off += (size_t)il;
            }
        }
        if (!any) return GZ_TWV_R_PARSE;   /* a segwit serialization with no witness is not canonical */
    }
    t->lock_off = r.off;
    if (get32(&r, &t->locktime)) return GZ_TWV_R_PARSE;
    if (r.off != len) return GZ_TWV_R_PARSE;
    {
        uint64_t wit_bytes = t->segwit ? 2u + (t->lock_off - wit_start) : 0u;
        t->weight = ((uint64_t)len - wit_bytes) * 4u + wit_bytes;
    }
    return GZ_TWV_VALID;
}

/* --------------------------------------------------------------- the rules */

/* Bitcoin Core's standard output scripts a rung may pay, and their dust
 * thresholds at the default dustrelayfee (3,000 sat/kvB). 0: not allowed. */
static uint64_t dust_of(const uint8_t *s, size_t n)
{
    if (n == 34 && s[0] == 0x51 && s[1] == 0x20) return 330;                    /* P2TR */
    if (n == 34 && s[0] == 0x00 && s[1] == 0x20) return 330;                    /* P2WSH */
    if (n == 22 && s[0] == 0x00 && s[1] == 0x14) return 294;                    /* P2WPKH */
    if (n == 25 && s[0] == 0x76 && s[1] == 0xa9 && s[2] == 0x14 && s[23] == 0x88 && s[24] == 0xac) return 546; /* P2PKH */
    if (n == 23 && s[0] == 0xa9 && s[1] == 0x14 && s[22] == 0x87) return 540;   /* P2SH */
    return 0;
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_le64(uint8_t *p, uint64_t v)
{
    put_le32(p, (uint32_t)v);
    put_le32(p + 4, (uint32_t)(v >> 32));
}

/* BIP 341's signature hash, SIGHASH_DEFAULT, of the one input of t spending
 * (amount, spk), key path (leaf NULL) or script path (leaf hash, key
 * version 0, no code separator); no annex (stage 1 refused any). */
static void sighash(gz_twv_work *w, const vtx *t, const gz_twv_input *in, const uint8_t *leaf, uint8_t out[32])
{
    crypto_hash_sha256_state s, a;
    uint8_t h[32], b[8], z = 0, spend_type = leaf ? 2 : 0;
    size_t i;
    tagged_init(&s, w, "TapSighash");
    sha_put(&s, w, &z, 1);                     /* epoch */
    sha_put(&s, w, &z, 1);                     /* hash type 0x00 */
    put_le32(b, t->version);
    sha_put(&s, w, b, 4);
    put_le32(b, t->locktime);
    sha_put(&s, w, b, 4);
    sha(w, t->in[0].prev, 36, h);              /* sha_prevouts: txid || vout */
    sha_put(&s, w, h, 32);
    put_le64(b, in->prev_amount);
    sha(w, b, 8, h);                           /* sha_amounts */
    sha_put(&s, w, h, 32);
    sha_init(&a, w);                           /* sha_scriptpubkeys: 34 is one byte of length */
    b[0] = (uint8_t)in->prev_spk_len;
    sha_put(&a, w, b, 1);
    sha_put(&a, w, in->prev_spk, in->prev_spk_len);
    crypto_hash_sha256_final(&a, h);
    sha_put(&s, w, h, 32);
    put_le32(b, t->in[0].seq);
    sha(w, b, 4, h);                           /* sha_sequences */
    sha_put(&s, w, h, 32);
    sha_init(&a, w);                           /* sha_outputs: value || script with its length (< 0xfd) */
    for (i = 0; i < t->n_out; i++) {
        put_le64(b, t->out[i].value);
        sha_put(&a, w, b, 8);
        b[0] = (uint8_t)t->out[i].spk_len;
        sha_put(&a, w, b, 1);
        sha_put(&a, w, t->out[i].spk, t->out[i].spk_len);
    }
    crypto_hash_sha256_final(&a, h);
    sha_put(&s, w, h, 32);
    sha_put(&s, w, &spend_type, 1);
    put_le32(b, 0);                            /* input index */
    sha_put(&s, w, b, 4);
    if (leaf) {
        uint8_t ext[5] = {0x00, 0xff, 0xff, 0xff, 0xff};   /* key version 0, codesep position none */
        sha_put(&s, w, leaf, 32);
        sha_put(&s, w, ext, 5);
    }
    crypto_hash_sha256_final(&s, out);
}

/* txid (the serialization without marker, flag and witness) and wtxid. */
static void ids(gz_twv_work *w, const uint8_t *raw, size_t len, const vtx *t, uint8_t txid[32], uint8_t wtxid[32])
{
    crypto_hash_sha256_state s;
    uint8_t h[32];
    sha_init(&s, w);
    sha_put(&s, w, raw, 4);
    sha_put(&s, w, raw + t->io_start, t->io_end - t->io_start);
    sha_put(&s, w, raw + t->lock_off, 4);
    crypto_hash_sha256_final(&s, h);
    sha(w, h, 32, txid);
    sha(w, raw, len, h);
    sha(w, h, 32, wtxid);
}

static int leaf_revoke_ok(const uint8_t *l)
{
    return l[0] == 0x20 && l[33] == 0x75 && l[34] == 0x20 && l[67] == 0xac;
}

static int leaf_success_ok(const uint8_t *l)
{
    static const uint8_t head[6] = {0x82, 0x01, 0x20, 0x88, 0xa9, 0x14};
    static const uint8_t tail[3] = {0xad, 0x51, 0xb2};
    return memcmp(l, head, 6) == 0 && l[26] == 0x88 && l[27] == 0x20 && memcmp(l + 60, tail, 3) == 0;
}

static gz_twv_verdict verify(const secp256k1_context *ctx, const gz_twv_input *in, gz_twv_facts *f, gz_twv_work *w)
{
    const cls_rule *rule;
    vtx t;
    const vin *i0;
    gz_twv_verdict v;
    uint64_t floor_rate, total = 0, min_fee;
    size_t k;
    int below = 0;
    const uint8_t *sig_key = NULL;   /* the key the signature is checked against (x-only bytes) */

    if (!ctx || !in || (!in->rung && in->rung_len) || (!in->prev_spk && in->prev_spk_len)) return GZ_TWV_R_ARG;
    if (in->cls >= GZ_TWV_N_CLASSES) return GZ_TWV_R_CLASS_UNKNOWN;
    rule = &RULES[in->cls];
    f->cls = in->cls;
    if (!rule->implemented) return GZ_TWV_R_CLASS_UNSUPPORTED;
    /* D-towersched-7: the outpoint is a 34-byte P2TR, and its amount a real one */
    if (in->prev_spk_len != 34 || in->prev_spk[0] != 0x51 || in->prev_spk[1] != 0x20 ||
        in->prev_amount > GZ_TWV_MAX_MONEY)
        return GZ_TWV_R_PREVOUT;

    /* ---- stage 1: structure, before any hashing ---- */
    if (in->rung_len < GZ_TWV_MIN_RUNG || in->rung_len > rule->max_bytes) return GZ_TWV_R_SIZE;
    v = parse(in->rung, in->rung_len, &t);
    if (v != GZ_TWV_VALID) return v;
    i0 = &t.in[0];
    f->sequence = i0->seq;
    f->lock_time = t.locktime;
    f->weight = t.weight;
    f->vsize = (t.weight + 3u) / 4u;
    if (t.version != 3) return GZ_TWV_R_VERSION;
    if (t.n_in != 1 || t.n_out != 1) return GZ_TWV_R_SHAPE;   /* no class here takes an anchor or fee input */
    if (memcmp(i0->prev, in->prev_txid, 32) != 0 || i0->vout != in->prev_vout) return GZ_TWV_R_OUTPOINT;
    if (i0->ss_len != 0) return GZ_TWV_R_SCRIPTSIG;
    /* no relative lock (0xFFFFFFFF) or a block lock of 16 bits: no flags, no time-based lock */
    if (i0->seq != 0xFFFFFFFFu && i0->seq > 0xFFFFu) return GZ_TWV_R_SEQUENCE;
    f->delay = i0->seq == 0xFFFFFFFFu ? 0u : i0->seq;
    if (t.locktime != 0) return GZ_TWV_R_LOCKTIME;
    f->abs_final = 1;   /* lock time 0: final in any block */
    for (k = 0; k < t.n_out; k++)
        if (!dust_of(t.out[k].spk, t.out[k].spk_len)) return GZ_TWV_R_OUTPUT_SCRIPT;
    if (i0->n_wit != rule->n_wit) return GZ_TWV_R_WITNESS;
    for (k = 0; k < rule->n_wit; k++)
        if (i0->wit_len[k] != rule->wit_len[k]) return GZ_TWV_R_WITNESS;

    /* ---- stage 2: the spending path, against the outpoint's key, no signature ---- */
    f->path = rule->path;
    if (rule->path == GZ_TWV_PATH_KEY) {
        f->leaf_csv = 0;
        sig_key = in->prev_spk + 2;
    } else {
        const uint8_t *leaf = i0->wit[rule->n_wit - 2], *cb = i0->wit[rule->n_wit - 1];
        size_t leaf_len = i0->wit_len[rule->n_wit - 2];
        secp256k1_xonly_pubkey internal;
        crypto_hash_sha256_state s;
        uint8_t lh[32], br[32], tw[32], lv = LEAF_VERSION, ll = (uint8_t)leaf_len;
        if (rule->path == GZ_TWV_PATH_REVOKE_LEAF) {
            if (!leaf_revoke_ok(leaf)) return GZ_TWV_R_LEAF;
            f->leaf_csv = 0;          /* the revoke leaf has no CSV */
            sig_key = leaf + 35;      /* <revocation_pubkey> OP_CHECKSIG */
        } else {
            if (!leaf_success_ok(leaf)) return GZ_TWV_R_LEAF;
            f->leaf_csv = 1;          /* 1 OP_CHECKSEQUENCEVERIFY */
            sig_key = leaf + 28;      /* <remote_htlcpubkey> OP_CHECKSIGVERIFY */
        }
        if ((cb[0] & 0xfeu) != LEAF_VERSION) return GZ_TWV_R_CONTROL;
        /* to_local's internal key is NUMS (channel.md 4.3): nobody holds its key path */
        if (rule->path == GZ_TWV_PATH_REVOKE_LEAF && memcmp(cb + 1, NUMS, 32) != 0) return GZ_TWV_R_CONTROL;
        /* BIP 68 / BIP 112: the leaf's CSV needs a block lock at least its value, read from the bytes */
        if (f->delay < f->leaf_csv) return GZ_TWV_R_DELAY;   /* d0 is 0 when the lock is disabled */
        if (rule->path == GZ_TWV_PATH_OFFERED_SUCCESS) {
            uint8_t h1[32], h2[20];
            sha(w, i0->wit[1], 32, h1);
            ripemd160_32(w, h1, h2);
            if (memcmp(h2, leaf + 6, 20) != 0) return GZ_TWV_R_HASHLOCK;
        }
        w->ec++;
        if (!secp256k1_xonly_pubkey_parse(ctx, &internal, cb + 1)) return GZ_TWV_R_CONTROL;
        /* the leaf's hash, the two-leaf root, the tweak (BIP 341) */
        tagged_init(&s, w, "TapLeaf");
        sha_put(&s, w, &lv, 1);
        sha_put(&s, w, &ll, 1);
        sha_put(&s, w, leaf, leaf_len);
        crypto_hash_sha256_final(&s, lh);
        memcpy(f->leaf_hash, lh, 32);
        tagged_init(&s, w, "TapBranch");
        if (memcmp(lh, cb + 33, 32) < 0) {
            sha_put(&s, w, lh, 32);
            sha_put(&s, w, cb + 33, 32);
        } else {
            sha_put(&s, w, cb + 33, 32);
            sha_put(&s, w, lh, 32);
        }
        crypto_hash_sha256_final(&s, br);
        tagged_init(&s, w, "TapTweak");
        sha_put(&s, w, cb + 1, 32);
        sha_put(&s, w, br, 32);
        crypto_hash_sha256_final(&s, tw);
        w->ec++;
        if (!secp256k1_xonly_pubkey_tweak_add_check(ctx, in->prev_spk + 2, cb[0] & 1, &internal, tw))
            return GZ_TWV_R_COMMITMENT;
    }

    /* ---- stage 3: amounts ---- */
    f->in_amount = in->prev_amount;
    /* One output (stage 1) and an amount of at most 21e6 BTC (the call's
     * check): an output above it, or above the amount, is refused here, and
     * the total cannot overflow. */
    for (k = 0; k < t.n_out; k++) total += t.out[k].value;
    f->out_total = total;
    if (total > in->prev_amount) return GZ_TWV_R_AMOUNT;
    f->fee = in->prev_amount - total;
    f->feerate = f->fee * 1000u / f->vsize;   /* fee <= 21e14, so fee x 1000 < 2^64 */
    for (k = 0; k < t.n_out; k++)
        if (t.out[k].value < dust_of(t.out[k].spk, t.out[k].spk_len)) return GZ_TWV_R_DUST;
    floor_rate = in->relay_floor ? in->relay_floor : GZ_TWV_RELAY_FLOOR;
    /* Bitcoin Core rounds the floor's fee up: ceil(rate x vsize / 1000) */
    min_fee = floor_rate > (UINT64_MAX - 999u) / f->vsize ? UINT64_MAX : (floor_rate * f->vsize + 999u) / 1000u;
    below = f->fee < min_fee;
    f->below_floor = (uint8_t)below;

    /* ---- stage 4: the signature ---- */
    {
        secp256k1_xonly_pubkey pk;
        uint8_t msg[32];
        w->ec++;
        if (!secp256k1_xonly_pubkey_parse(ctx, &pk, sig_key)) return GZ_TWV_R_SIGNATURE;
        sighash(w, &t, in, rule->path == GZ_TWV_PATH_KEY ? NULL : f->leaf_hash, msg);
        w->ec++;
        if (!secp256k1_schnorrsig_verify(ctx, i0->wit[0], msg, 32, &pk)) return GZ_TWV_R_SIGNATURE;
    }
    ids(w, in->rung, in->rung_len, &t, f->txid, f->wtxid);
    return below ? GZ_TWV_VALID_BELOW_FLOOR : GZ_TWV_VALID;
}

gz_twv_verdict gz_twv_verify(const secp256k1_context *ctx, const gz_twv_input *in, gz_twv_facts *facts,
                             gz_twv_work *work)
{
    gz_twv_facts f;
    gz_twv_work w;
    gz_twv_verdict v;
    memset(&f, 0, sizeof f);
    memset(&w, 0, sizeof w);
    v = verify(ctx, in, &f, &w);
    if (facts) *facts = f;
    if (work) *work = w;
    return v;
}

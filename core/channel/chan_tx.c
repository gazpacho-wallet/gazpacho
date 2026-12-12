/* The channel's transactions: serialisation, txid, size, BIP 341 signature
 * hashes; SHA-256 (core/signing's) and RIPEMD-160 (here, for the HTLC
 * scripts' HASH160). Public data only. */
#include "gazpacho/channel.h"
#include "gazpacho/signing.h"

#include <string.h>

void gz_ch_sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, data, len);
    gz_sign_sha256_done(&s, out);
}

/* ---- RIPEMD-160 ---- */

#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static uint32_t rmd_f(int j, uint32_t x, uint32_t y, uint32_t z)
{
    if (j < 16) return x ^ y ^ z;
    if (j < 32) return (x & y) | (~x & z);
    if (j < 48) return (x | ~y) ^ z;
    if (j < 64) return (x & z) | (y & ~z);
    return x ^ (y | ~z);
}

static const uint8_t RMD_R[80] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 7, 4, 13, 1, 10, 6, 15,
    3, 12, 0, 9, 5, 2, 14, 11, 8, 3, 10, 14, 4, 9, 15, 8, 1, 2, 7, 0, 6, 13, 11, 5, 12, 1, 9, 11, 10, 0, 8, 12,
    4, 13, 3, 7, 15, 14, 5, 6, 2, 4, 0, 5, 9, 7, 12, 2, 10, 14, 1, 3, 8, 11, 6, 15, 13};
static const uint8_t RMD_RR[80] = {5, 14, 7, 0, 9, 2, 11, 4, 13, 6, 15, 8, 1, 10, 3, 12, 6, 11, 3, 7, 0, 13, 5,
    10, 14, 15, 8, 12, 4, 9, 1, 2, 15, 5, 1, 3, 7, 14, 6, 9, 11, 8, 12, 2, 10, 0, 4, 13, 8, 6, 4, 1, 3, 11, 15,
    0, 5, 12, 2, 13, 9, 7, 10, 14, 12, 15, 10, 4, 1, 5, 8, 7, 6, 2, 13, 14, 0, 3, 9, 11};
static const uint8_t RMD_S[80] = {11, 14, 15, 12, 5, 8, 7, 9, 11, 13, 14, 15, 6, 7, 9, 8, 7, 6, 8, 13, 11, 9, 7,
    15, 7, 12, 15, 9, 11, 7, 13, 12, 11, 13, 6, 7, 14, 9, 13, 15, 14, 8, 13, 6, 5, 12, 7, 5, 11, 12, 14, 15, 14,
    15, 9, 8, 9, 14, 5, 6, 8, 6, 5, 12, 9, 15, 5, 11, 6, 8, 13, 12, 5, 12, 13, 14, 11, 8, 5, 6};
static const uint8_t RMD_SS[80] = {8, 9, 9, 11, 13, 15, 15, 5, 7, 7, 8, 11, 14, 14, 12, 6, 9, 13, 15, 7, 12, 8, 9,
    11, 7, 7, 12, 7, 6, 15, 13, 11, 9, 7, 15, 11, 8, 6, 6, 14, 12, 13, 5, 14, 13, 13, 7, 5, 15, 5, 8, 11, 14, 14,
    6, 14, 6, 9, 12, 9, 12, 5, 15, 8, 8, 5, 12, 9, 12, 5, 14, 6, 8, 13, 6, 5, 15, 13, 11, 11};
static const uint32_t RMD_K[5] = {0x00000000u, 0x5A827999u, 0x6ED9EBA1u, 0x8F1BBCDCu, 0xA953FD4Eu};
static const uint32_t RMD_KK[5] = {0x50A28BE6u, 0x5C4DD124u, 0x6D703EF3u, 0x7A6D76E9u, 0x00000000u};

static void rmd_block(uint32_t h[5], const uint8_t *p)
{
    uint32_t X[16], al, bl, cl, dl, el, ar, br, cr, dr, er, t;
    int j;
    for (j = 0; j < 16; j++)
        X[j] = (uint32_t)p[4 * j] | (uint32_t)p[4 * j + 1] << 8 | (uint32_t)p[4 * j + 2] << 16 |
               (uint32_t)p[4 * j + 3] << 24;
    al = ar = h[0]; bl = br = h[1]; cl = cr = h[2]; dl = dr = h[3]; el = er = h[4];
    for (j = 0; j < 80; j++) {
        t = ROL(al + rmd_f(j, bl, cl, dl) + X[RMD_R[j]] + RMD_K[j / 16], RMD_S[j]) + el;
        al = el; el = dl; dl = ROL(cl, 10); cl = bl; bl = t;
        t = ROL(ar + rmd_f(79 - j, br, cr, dr) + X[RMD_RR[j]] + RMD_KK[j / 16], RMD_SS[j]) + er;
        ar = er; er = dr; dr = ROL(cr, 10); cr = br; br = t;
    }
    t = h[1] + cl + dr;
    h[1] = h[2] + dl + er;
    h[2] = h[3] + el + ar;
    h[3] = h[4] + al + br;
    h[4] = h[0] + bl + cr;
    h[0] = t;
}

void gz_ch_ripemd160(const uint8_t *data, size_t len, uint8_t out[20])
{
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    uint8_t blk[64];
    uint64_t bits = (uint64_t)len * 8;
    size_t i, rem;
    for (i = 0; i + 64 <= len; i += 64) rmd_block(h, data + i);
    rem = len - i;
    memset(blk, 0, sizeof blk);
    if (rem) memcpy(blk, data + i, rem);
    blk[rem] = 0x80;
    if (rem >= 56) {
        rmd_block(h, blk);
        memset(blk, 0, sizeof blk);
    }
    for (i = 0; i < 8; i++) blk[56 + i] = (uint8_t)(bits >> (8 * i));
    rmd_block(h, blk);
    for (i = 0; i < 5; i++) {
        out[4 * i] = (uint8_t)h[i];
        out[4 * i + 1] = (uint8_t)(h[i] >> 8);
        out[4 * i + 2] = (uint8_t)(h[i] >> 16);
        out[4 * i + 3] = (uint8_t)(h[i] >> 24);
    }
}

/* ---- serialisation ---- */

typedef struct {
    uint8_t *p;
    size_t cap, n;
    int over;
} wbuf_t;

static void put(wbuf_t *w, const void *src, size_t len)
{
    if (w->over || len > w->cap - w->n) {
        w->over = 1;
        return;
    }
    if (len) memcpy(w->p + w->n, src, len);
    w->n += len;
}

static void put_le(wbuf_t *w, uint64_t v, int bytes)
{
    uint8_t b[8];
    int i;
    for (i = 0; i < bytes; i++) b[i] = (uint8_t)(v >> (8 * i));
    put(w, b, (size_t)bytes);
}

static void put_compact(wbuf_t *w, uint64_t v)
{
    uint8_t c;
    if (v < 0xfd) {
        c = (uint8_t)v;
        put(w, &c, 1);
    } else if (v <= 0xffff) {
        c = 0xfd;
        put(w, &c, 1);
        put_le(w, v, 2);
    } else {   /* nothing here is that long */
        w->over = 1;
    }
}

static int tx_ok(const gz_ch_tx_t *tx)
{
    uint32_t i, k;
    if (!tx || tx->n_in == 0 || tx->n_in > GZ_CH_MAX_IN || tx->n_out == 0 || tx->n_out > GZ_CH_MAX_OUT) return 0;
    for (i = 0; i < tx->n_in; i++) {
        if (tx->in[i].n_wit > GZ_CH_MAX_WIT) return 0;
        for (k = 0; k < tx->in[i].n_wit; k++)
            if (tx->in[i].wit[k].len > GZ_CH_MAX_ITEM) return 0;
    }
    for (i = 0; i < tx->n_out; i++)
        if (tx->out[i].len > GZ_CH_MAX_SCRIPT || tx->out[i].value > GZ_CH_MAX_AMOUNT) return 0;
    return 1;
}

static void ser(wbuf_t *w, const gz_ch_tx_t *tx, int witness)
{
    uint32_t i, k;
    int has = 0;
    uint8_t zero = 0, mf[2] = {0x00, 0x01};
    for (i = 0; i < tx->n_in; i++)
        if (tx->in[i].n_wit) has = 1;
    has = has && witness;
    put_le(w, tx->version, 4);
    if (has) put(w, mf, 2);
    put_compact(w, tx->n_in);
    for (i = 0; i < tx->n_in; i++) {
        put(w, tx->in[i].txid, 32);
        put_le(w, tx->in[i].vout, 4);
        put(w, &zero, 1);
        put_le(w, tx->in[i].sequence, 4);
    }
    put_compact(w, tx->n_out);
    for (i = 0; i < tx->n_out; i++) {
        put_le(w, tx->out[i].value, 8);
        put_compact(w, tx->out[i].len);
        put(w, tx->out[i].script, tx->out[i].len);
    }
    if (has)
        for (i = 0; i < tx->n_in; i++) {
            put_compact(w, tx->in[i].n_wit);
            for (k = 0; k < tx->in[i].n_wit; k++) {
                put_compact(w, tx->in[i].wit[k].len);
                put(w, tx->in[i].wit[k].b, tx->in[i].wit[k].len);
            }
        }
    put_le(w, tx->locktime, 4);
}

gz_ch_err_t gz_ch_tx_serialize(const gz_ch_tx_t *tx, int witness, uint8_t *out, size_t cap, size_t *len)
{
    wbuf_t w;
    if (len) *len = 0;
    if (!out || !len || !tx_ok(tx)) return GZ_CH_E_ARG;
    w.p = out;
    w.cap = cap;
    w.n = 0;
    w.over = 0;
    ser(&w, tx, witness);
    if (w.over) {
        memset(out, 0, cap);
        return GZ_CH_E_ARG;
    }
    *len = w.n;
    return GZ_CH_OK;
}

static void dsha(const uint8_t *p, size_t n, uint8_t out[32])
{
    uint8_t h[32];
    gz_ch_sha256(p, n, h);
    gz_ch_sha256(h, 32, out);
}

gz_ch_err_t gz_ch_tx_txid(const gz_ch_tx_t *tx, uint8_t txid[32])
{
    uint8_t buf[GZ_CH_MAX_TX_BYTES];
    size_t n;
    if (!txid) return GZ_CH_E_ARG;
    memset(txid, 0, 32);
    if (gz_ch_tx_serialize(tx, 0, buf, sizeof buf, &n) != GZ_CH_OK) return GZ_CH_E_ARG;
    dsha(buf, n, txid);
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_tx_vsize(const gz_ch_tx_t *tx, uint64_t *vsize)
{
    uint8_t buf[GZ_CH_MAX_TX_BYTES];
    size_t base, full;
    if (!vsize) return GZ_CH_E_ARG;
    *vsize = 0;
    if (gz_ch_tx_serialize(tx, 0, buf, sizeof buf, &base) != GZ_CH_OK ||
        gz_ch_tx_serialize(tx, 1, buf, sizeof buf, &full) != GZ_CH_OK)
        return GZ_CH_E_ARG;
    *vsize = ((uint64_t)base * 3 + full + 3) / 4;
    return GZ_CH_OK;
}

/* ---- BIP 341 signature hash ---- */

static void sha_out(gz_sign_sha256_t *s, const gz_ch_out_t *o)
{
    uint8_t b[8 + 1 + GZ_CH_MAX_SCRIPT];
    size_t i;
    for (i = 0; i < 8; i++) b[i] = (uint8_t)(o->value >> (8 * i));
    b[8] = o->len;
    memcpy(b + 9, o->script, o->len);
    gz_sign_sha256_write(s, b, 9 + (size_t)o->len);
}

static void le4(uint8_t b[4], uint32_t v)
{
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
}

static void le8(uint8_t b[8], uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i));
}

gz_ch_err_t gz_ch_sighash(const gz_ch_tx_t *tx, const gz_ch_out_t *spent, uint32_t in, uint8_t ht,
                          const uint8_t *leaf_hash, uint8_t out[32])
{
    gz_sign_sha256_t s, a;
    uint8_t h[32], b[8], zero = 0, spend_type;
    uint32_t i, outt = ht & 3u;
    int acp = (ht & 0x80) != 0;
    if (out) memset(out, 0, 32);
    if (!out || !spent || !tx_ok(tx) || in >= tx->n_in) return GZ_CH_E_ARG;
    if (!(ht == 0x00 || ht == 0x01 || ht == 0x02 || ht == 0x03 || ht == 0x81 || ht == 0x82 || ht == 0x83))
        return GZ_CH_E_ARG;
    if (outt == 3 && in >= tx->n_out) return GZ_CH_E_ARG;
    for (i = 0; i < tx->n_in; i++)
        if (spent[i].len > GZ_CH_MAX_SCRIPT) return GZ_CH_E_ARG;
    gz_sign_tagged_init(&s, "TapSighash");
    gz_sign_sha256_write(&s, &zero, 1);           /* epoch */
    gz_sign_sha256_write(&s, &ht, 1);
    le4(b, tx->version);
    gz_sign_sha256_write(&s, b, 4);
    le4(b, tx->locktime);
    gz_sign_sha256_write(&s, b, 4);
    if (!acp) {
        gz_sign_sha256_init(&a);
        for (i = 0; i < tx->n_in; i++) {
            gz_sign_sha256_write(&a, tx->in[i].txid, 32);
            le4(b, tx->in[i].vout);
            gz_sign_sha256_write(&a, b, 4);
        }
        gz_sign_sha256_done(&a, h);
        gz_sign_sha256_write(&s, h, 32);
        gz_sign_sha256_init(&a);
        for (i = 0; i < tx->n_in; i++) {
            le8(b, spent[i].value);
            gz_sign_sha256_write(&a, b, 8);
        }
        gz_sign_sha256_done(&a, h);
        gz_sign_sha256_write(&s, h, 32);
        gz_sign_sha256_init(&a);
        for (i = 0; i < tx->n_in; i++) {
            gz_sign_sha256_write(&a, &spent[i].len, 1);
            gz_sign_sha256_write(&a, spent[i].script, spent[i].len);
        }
        gz_sign_sha256_done(&a, h);
        gz_sign_sha256_write(&s, h, 32);
        gz_sign_sha256_init(&a);
        for (i = 0; i < tx->n_in; i++) {
            le4(b, tx->in[i].sequence);
            gz_sign_sha256_write(&a, b, 4);
        }
        gz_sign_sha256_done(&a, h);
        gz_sign_sha256_write(&s, h, 32);
    }
    if (outt != 2 && outt != 3) {
        gz_sign_sha256_init(&a);
        for (i = 0; i < tx->n_out; i++) sha_out(&a, &tx->out[i]);
        gz_sign_sha256_done(&a, h);
        gz_sign_sha256_write(&s, h, 32);
    }
    spend_type = leaf_hash ? 2 : 0;
    gz_sign_sha256_write(&s, &spend_type, 1);
    if (acp) {
        gz_sign_sha256_write(&s, tx->in[in].txid, 32);
        le4(b, tx->in[in].vout);
        gz_sign_sha256_write(&s, b, 4);
        le8(b, spent[in].value);
        gz_sign_sha256_write(&s, b, 8);
        gz_sign_sha256_write(&s, &spent[in].len, 1);
        gz_sign_sha256_write(&s, spent[in].script, spent[in].len);
        le4(b, tx->in[in].sequence);
        gz_sign_sha256_write(&s, b, 4);
    } else {
        le4(b, in);
        gz_sign_sha256_write(&s, b, 4);
    }
    if (outt == 3) {
        gz_sign_sha256_init(&a);
        sha_out(&a, &tx->out[in]);
        gz_sign_sha256_done(&a, h);
        gz_sign_sha256_write(&s, h, 32);
    }
    if (leaf_hash) {
        uint8_t ext[5] = {0x00, 0xff, 0xff, 0xff, 0xff};   /* key_version 0, codesep_pos 0xffffffff */
        gz_sign_sha256_write(&s, leaf_hash, 32);
        gz_sign_sha256_write(&s, ext, 5);
    }
    gz_sign_sha256_done(&s, out);
    return GZ_CH_OK;
}

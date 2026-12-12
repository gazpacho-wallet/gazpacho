/* The BOLT 4 onion (gazpacho/onion.h). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/onion.h"
#include "gazpacho/onion_rules.h"
#include "gazpacho/signing.h"

#include <secp256k1_ecdh.h>
#include <string.h>

/* ---- wiping ---- */

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--) *v++ = 0;
}

/* ---- ChaCha20 (RFC 8439 2.3, 2.4) ---- */

static uint32_t rd32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

#define ROTL(v, c) (((v) << (c)) | ((v) >> (32 - (c))))
#define QR(a, b, c, d)                                                                                                 \
    do {                                                                                                               \
        a += b; d ^= a; d = ROTL(d, 16);                                                                               \
        c += d; b ^= c; b = ROTL(b, 12);                                                                               \
        a += b; d ^= a; d = ROTL(d, 8);                                                                                \
        c += d; b ^= c; b = ROTL(b, 7);                                                                                \
    } while (0)

static void chacha_block(const uint32_t in[16], uint8_t out[64])
{
    uint32_t x[16];
    int i;
    memcpy(x, in, sizeof x);
    for (i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]);
        QR(x[1], x[5], x[9], x[13]);
        QR(x[2], x[6], x[10], x[14]);
        QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]);
        QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8], x[13]);
        QR(x[3], x[4], x[9], x[14]);
    }
    for (i = 0; i < 16; i++) {
        uint32_t v = x[i] + in[i];
        out[4 * i] = (uint8_t)v;
        out[4 * i + 1] = (uint8_t)(v >> 8);
        out[4 * i + 2] = (uint8_t)(v >> 16);
        out[4 * i + 3] = (uint8_t)(v >> 24);
    }
    wipe(x, sizeof x);
}

void gz_onion_chacha20(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12], uint8_t *buf, size_t len)
{
    uint32_t st[16];
    uint8_t ks[64];
    size_t off = 0, i;
    st[0] = 0x61707865u;
    st[1] = 0x3320646eu;
    st[2] = 0x79622d32u;
    st[3] = 0x6b206574u;
    for (i = 0; i < 8; i++) st[4 + i] = rd32(key + 4 * i);
    st[12] = counter;
    for (i = 0; i < 3; i++) st[13 + i] = rd32(nonce + 4 * i);
    while (off < len) {
        size_t n = len - off < 64 ? len - off : 64;
        chacha_block(st, ks);
        for (i = 0; i < n; i++) buf[off + i] ^= ks[i];
        off += n;
        st[12]++;
    }
    wipe(st, sizeof st);
    wipe(ks, sizeof ks);
}

/* BOLT 4 "Pseudo Random Byte Stream": ChaCha20, a zero nonce, counter 0. */
static void stream_xor(const uint8_t key[32], uint8_t *buf, size_t len)
{
    static const uint8_t zero_nonce[12] = {0};
    gz_onion_chacha20(key, 0, zero_nonce, buf, len);
}

/* ---- HMAC-SHA256 (RFC 2104) ---- */

void gz_onion_hmac(const uint8_t *key, size_t key_len, const uint8_t *m1, size_t n1, const uint8_t *m2, size_t n2,
                   uint8_t out[32])
{
    uint8_t k[64], pad[64], inner[32];
    gz_sign_sha256_t s;
    size_t i;
    memset(k, 0, sizeof k);
    if (key_len > 64) {
        gz_sign_sha256_init(&s);
        gz_sign_sha256_write(&s, key, key_len);
        gz_sign_sha256_done(&s, k);
    } else if (key_len) {
        memcpy(k, key, key_len);
    }
    for (i = 0; i < 64; i++) pad[i] = (uint8_t)(k[i] ^ 0x36);
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, pad, 64);
    if (n1) gz_sign_sha256_write(&s, m1, n1);
    if (n2) gz_sign_sha256_write(&s, m2, n2);
    gz_sign_sha256_done(&s, inner);
    for (i = 0; i < 64; i++) pad[i] = (uint8_t)(k[i] ^ 0x5c);
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, pad, 64);
    gz_sign_sha256_write(&s, inner, 32);
    gz_sign_sha256_done(&s, out);
    wipe(k, sizeof k);
    wipe(pad, sizeof pad);
    wipe(inner, sizeof inner);
    wipe(&s, sizeof s);
}

/* BOLT 4 "Key Generation": HMAC256(key type, ss), the type without a zero */
#define gen_key(type, ss, out) gz_onion_hmac((const uint8_t *)(type), sizeof(type) - 1u, (ss), 32, NULL, 0, (out))

static int ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    size_t i;
    for (i = 0; i < n; i++) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}

/* ---- BigSize (BOLT 1) ---- */

static size_t bigsize_len(uint64_t v)
{
    return v < 0xfd ? 1u : v <= 0xffffu ? 3u : v <= 0xffffffffu ? 5u : 9u;
}

static size_t bigsize_put(uint8_t *b, uint64_t v)
{
    size_t n = bigsize_len(v), i;
    if (n == 1) {
        b[0] = (uint8_t)v;
        return 1;
    }
    b[0] = n == 3 ? 0xfd : n == 5 ? 0xfe : 0xff;
    for (i = 1; i < n; i++) b[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
    return n;
}

/* 0 when malformed or not minimal (BOLT 1) */
static size_t bigsize_get(const uint8_t *b, size_t len, uint64_t *v)
{
    size_t n, i;
    if (len < 1) return 0;
    if (b[0] < 0xfd) {
        *v = b[0];
        return 1;
    }
    n = b[0] == 0xfd ? 3u : b[0] == 0xfe ? 5u : 9u;
    if (len < n) return 0;
    *v = 0;
    for (i = 1; i < n; i++) *v = (*v << 8) | b[i];
    if (*v < (n == 3 ? 0xfdu : n == 5 ? 0x10000u : 0x100000000ull)) return 0;
    return n;
}

/* ---- the packet ---- */

static size_t shift_of(size_t len)
{
    return bigsize_len(len) + len + 32u;
}

/* The filler (BOLT 4 "Filler Generation"): what hops 0..n-2 append, each
 * the 1,300 zero bytes it pads with, obfuscated by its rho stream, cut to
 * what reaches the last hop. Returns its length. */
static size_t filler(const uint8_t (*ss)[32], const size_t *shift, size_t n, uint8_t f[GZ_ONION_HOPS_LEN])
{
    uint8_t rho[32], st[2 * GZ_ONION_HOPS_LEN];
    size_t l = 0, i, k;
    memset(f, 0, GZ_ONION_HOPS_LEN);
    for (i = 0; i + 1 < n; i++) {
        /* hop i's view: the last l bytes of its 1,300, then its padding */
        gen_key("rho", ss[i], rho);
        memset(st, 0, sizeof st);
        stream_xor(rho, st, sizeof st);
        for (k = 0; k < l + shift[i]; k++) f[k] ^= st[GZ_ONION_HOPS_LEN - l + k];
        l += shift[i];
    }
    wipe(rho, sizeof rho);
    wipe(st, sizeof st);   /* a hop's raw rho stream (rev2nd202 L-1) */
    return l;
}

gz_onion_err_t gz_onion_build(const secp256k1_context *ctx, const uint8_t session_key[32], const gz_onion_hop_t *hops,
                              size_t n, const uint8_t *ad, size_t ad_len, uint8_t out[GZ_ONION_LEN])
{
    uint8_t ek[32], ss[GZ_ONION_MAX_HOPS][32], epk[GZ_ONION_MAX_HOPS][33];
    uint8_t mix[GZ_ONION_HOPS_LEN], fill[GZ_ONION_HOPS_LEN], key[32], hmac[32], buf[65];
    gz_sign_sha256_t h;
    size_t shift[GZ_ONION_MAX_HOPS], total = 0, i, fl, len;
    gz_onion_err_t r = GZ_ONION_E_ARG;
    if (!ctx || !session_key || !hops || !out || n == 0 || n > GZ_ONION_MAX_HOPS || (ad_len && !ad))
        return GZ_ONION_E_ARG;
    for (i = 0; i < n; i++) {
        if (!hops[i].payload || hops[i].len < 2) return GZ_ONION_E_ARG;
        shift[i] = shift_of(hops[i].len);
        total += shift[i];
        if (total > GZ_ONION_HOPS_LEN) return GZ_ONION_E_ARG;
    }
    memcpy(ek, session_key, 32);
    /* the shared secrets and the blinded ephemeral keys */
    for (i = 0; i < n; i++) {
        secp256k1_pubkey pk;
        size_t pl = 33;
        if (!secp256k1_ec_pubkey_create(ctx, &pk, ek)) goto done;
        secp256k1_ec_pubkey_serialize(ctx, epk[i], &pl, &pk, SECP256K1_EC_COMPRESSED);
        if (!secp256k1_ec_pubkey_parse(ctx, &pk, hops[i].pubkey, 33)) goto done;
        if (!secp256k1_ecdh(ctx, ss[i], &pk, ek, NULL, NULL)) goto done;
        memcpy(buf, epk[i], 33);
        memcpy(buf + 33, ss[i], 32);
        gz_sign_sha256_init(&h);
        gz_sign_sha256_write(&h, buf, 65);
        gz_sign_sha256_done(&h, key);
        if (i + 1 < n && !secp256k1_ec_seckey_tweak_mul(ctx, ek, key)) goto done;
    }
    /* the starting bytes, from the pad key (BOLT 4 "Packet Construction") */
    gen_key("pad", session_key, key);
    memset(mix, 0, sizeof mix);
    stream_xor(key, mix, sizeof mix);
    fl = filler((const uint8_t(*)[32])ss, shift, n, fill);
    memset(hmac, 0, sizeof hmac);
    for (i = n; i-- > 0;) {
        memmove(mix + shift[i], mix, GZ_ONION_HOPS_LEN - shift[i]);
        len = bigsize_put(mix, hops[i].len);
        memcpy(mix + len, hops[i].payload, hops[i].len);
        memcpy(mix + len + hops[i].len, hmac, 32);
        gen_key("rho", ss[i], key);
        stream_xor(key, mix, sizeof mix);
        if (i == n - 1 && fl) memcpy(mix + GZ_ONION_HOPS_LEN - fl, fill, fl);
        gen_key("mu", ss[i], key);
        gz_onion_hmac(key, 32, mix, sizeof mix, GZ_ONION_RULE(GZ_ONION_RULE_AD) ? ad : NULL,
                      GZ_ONION_RULE(GZ_ONION_RULE_AD) ? ad_len : 0, hmac);
    }
    out[0] = 0;
    memcpy(out + 1, epk[0], 33);
    memcpy(out + 34, mix, GZ_ONION_HOPS_LEN);
    memcpy(out + 34 + GZ_ONION_HOPS_LEN, hmac, 32);
    r = GZ_ONION_OK;
done:
    wipe(ek, sizeof ek);
    wipe(ss, sizeof ss);
    wipe(key, sizeof key);
    wipe(buf, sizeof buf);
    wipe(&h, sizeof h);   /* absorbed ss (rev2nd202 L-1) */
    wipe(fill, sizeof fill);
    return r;
}

gz_onion_err_t gz_onion_peel(const secp256k1_context *ctx, const gz_onion_ecdh_t *ecdh, uint32_t ch,
                             const uint8_t in[GZ_ONION_LEN], const uint8_t *ad, size_t ad_len, gz_onion_peeled_t *out)
{
    uint8_t ss[32], key[32], hmac[32], buf[2 * GZ_ONION_HOPS_LEN], zero[32], bf[65];
    const uint8_t *point = in + 1, *hops = in + 34, *mac = in + 34 + GZ_ONION_HOPS_LEN;
    secp256k1_pubkey pk;
    uint64_t plen = 0;
    size_t hdr, pl = 33;
    gz_sign_sha256_t h;
    uint8_t next_pt[33];
    gz_onion_err_t r;
    if (!ctx || !ecdh || !ecdh->ecdh || !in || !out || (ad_len && !ad)) return GZ_ONION_E_ARG;
    memset(out, 0, sizeof *out);
    if (in[0] != 0) return GZ_ONION_E_VERSION;
    if (!secp256k1_ec_pubkey_parse(ctx, &pk, point, 33)) return GZ_ONION_E_KEY;
    if (ecdh->ecdh(ecdh->ctx, ch, point, ss) != 0) {
        wipe(ss, sizeof ss);
        return GZ_ONION_E_ECDH;
    }
    /* the HMAC first, in constant time (rule 1) */
    gen_key("mu", ss, key);
    gz_onion_hmac(key, 32, hops, GZ_ONION_HOPS_LEN, GZ_ONION_RULE(GZ_ONION_RULE_AD) ? ad : NULL,
                  GZ_ONION_RULE(GZ_ONION_RULE_AD) ? ad_len : 0, hmac);
    if (GZ_ONION_RULE(GZ_ONION_RULE_HMAC) && !ct_equal(hmac, mac, 32)) {
        r = GZ_ONION_E_HMAC;
        goto done;
    }
    /* hop_payloads ‖ 1,300 zeros, under a 2,600-byte stream */
    memcpy(buf, hops, GZ_ONION_HOPS_LEN);
    memset(buf + GZ_ONION_HOPS_LEN, 0, GZ_ONION_HOPS_LEN);
    gen_key("rho", ss, key);
    stream_xor(key, buf, sizeof buf);
    r = GZ_ONION_E_PAYLOAD;
    hdr = bigsize_get(buf, GZ_ONION_HOPS_LEN, &plen);
    if (hdr == 0 || plen < 2 || plen > GZ_ONION_HOPS_LEN || hdr + (size_t)plen + 32u > GZ_ONION_HOPS_LEN) goto done;
    memcpy(out->payload, buf + hdr, (size_t)plen);
    out->len = (size_t)plen;
    memset(zero, 0, sizeof zero);
    if (GZ_ONION_RULE(GZ_ONION_RULE_FINAL)) {
        out->final = (uint8_t)ct_equal(buf + hdr + plen, zero, 32);
    } else {   /* rule 3 off: upstream's way, final when payment_data is present */
        gz_onion_payload_t t;
        out->final = (uint8_t)(gz_onion_payload_read(buf + hdr, (size_t)plen, 1, &t) == GZ_ONION_OK && t.has_payment_data);
    }
    if (!out->final) {
        memcpy(bf, point, 33);
        memcpy(bf + 33, ss, 32);
        gz_sign_sha256_init(&h);
        gz_sign_sha256_write(&h, bf, 65);
        gz_sign_sha256_done(&h, key);
        r = GZ_ONION_E_KEY;
        if (!secp256k1_ec_pubkey_tweak_mul(ctx, &pk, key)) goto done;
        secp256k1_ec_pubkey_serialize(ctx, next_pt, &pl, &pk, SECP256K1_EC_COMPRESSED);
        out->next[0] = 0;
        memcpy(out->next + 1, next_pt, 33);
        memcpy(out->next + 34, buf + hdr + plen + 32, GZ_ONION_HOPS_LEN);
        memcpy(out->next + 34 + GZ_ONION_HOPS_LEN, buf + hdr + plen, 32);
    }
    r = GZ_ONION_OK;
done:
    wipe(ss, sizeof ss);
    wipe(key, sizeof key);
    wipe(bf, sizeof bf);
    wipe(&h, sizeof h);       /* absorbed ss (rev2nd202 L-1) */
    wipe(buf, sizeof buf);    /* the decrypted hop_payloads and their stream */
    wipe(hmac, sizeof hmac);
    if (r != GZ_ONION_OK) memset(out, 0, sizeof *out);
    return r;
}

/* ---- the hop payload ---- */

static size_t tu_len(uint64_t v)
{
    size_t n = 0;
    while (v) {
        n++;
        v >>= 8;
    }
    return n;
}

static size_t put_be(uint8_t *b, uint64_t v, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) b[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
    return n;
}

static size_t put_tu(uint8_t *b, uint64_t type, uint64_t v)
{
    size_t n = tu_len(v), o = 0;
    o += bigsize_put(b + o, type);
    o += bigsize_put(b + o, n);
    o += put_be(b + o, v, n);
    return o;
}

gz_onion_err_t gz_onion_payload_write(const gz_onion_payload_t *p, uint8_t out[GZ_ONION_PAYLOAD_MAX], size_t *len)
{
    size_t o = 0;
    if (!p || !out || !len || (p->has_scid && p->has_payment_data)) return GZ_ONION_E_ARG;
    o += put_tu(out + o, 2, p->amt_msat);
    o += put_tu(out + o, 4, p->cltv);
    if (p->has_scid) {
        out[o++] = 6;
        out[o++] = 8;
        o += put_be(out + o, p->scid, 8);
    }
    if (p->has_payment_data) {
        size_t n = tu_len(p->total_msat);
        out[o++] = 8;
        out[o++] = (uint8_t)(32 + n);
        memcpy(out + o, p->secret, 32);
        o += 32;
        o += put_be(out + o, p->total_msat, n);
    }
    *len = o;
    return GZ_ONION_OK;
}

/* a minimal truncated integer of at most `max` bytes */
static int get_tu(const uint8_t *b, uint64_t n, size_t max, uint64_t *v)
{
    uint64_t i;
    if (n > max || (n > 0 && b[0] == 0)) return 0;
    *v = 0;
    for (i = 0; i < n; i++) *v = (*v << 8) | b[i];
    return 1;
}

gz_onion_err_t gz_onion_payload_read(const uint8_t *in, size_t len, int final, gz_onion_payload_t *p)
{
    size_t o = 0, k;
    uint64_t prev = 0, type, l, v;
    int any = 0, has_amt = 0, has_cltv = 0;
    if (!in || !p) return GZ_ONION_E_ARG;
    memset(p, 0, sizeof *p);
    while (o < len) {
        if ((k = bigsize_get(in + o, len - o, &type)) == 0) goto bad;
        o += k;
        if (any && type <= prev) goto bad;   /* strictly increasing (BOLT 1) */
        any = 1;
        prev = type;
        if ((k = bigsize_get(in + o, len - o, &l)) == 0) goto bad;
        o += k;
        if (l > len - o) goto bad;
        switch (type) {
        case 2:
            if (!get_tu(in + o, l, 8, &p->amt_msat)) goto bad;
            has_amt = 1;
            break;
        case 4:
            if (!get_tu(in + o, l, 4, &v)) goto bad;
            p->cltv = (uint32_t)v;
            has_cltv = 1;
            break;
        case 6:
            if (l != 8) goto bad;
            for (p->scid = 0, k = 0; k < 8; k++)   /* a fixed 8 bytes */ p->scid = (p->scid << 8) | in[o + k];
            p->has_scid = 1;
            break;
        case 8:
            if (l < 32 || !get_tu(in + o + 32, l - 32, 8, &p->total_msat)) goto bad;
            memcpy(p->secret, in + o, 32);
            p->has_payment_data = 1;
            break;
        default:
            if (GZ_ONION_RULE(GZ_ONION_RULE_TLV) && (type & 1u) == 0) goto bad;   /* unknown even: refused */
            break;
        }
        o += (size_t)l;
    }
    if (!has_amt || !has_cltv) goto bad;
    if (!final && (!p->has_scid || p->has_payment_data)) goto bad;
    if (final && p->has_scid) goto bad;
    return GZ_ONION_OK;
bad:
    memset(p, 0, sizeof *p);
    return GZ_ONION_E_PAYLOAD;
}

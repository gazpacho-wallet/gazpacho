/* The channel's public keys and scripts (spec/channel.md 2, 3.1, 4.3, 5.1):
 * BOLT 3's per-commitment public keys, BIP 341 trees and output keys, the
 * leaves of simple taproot channels, the funding script (CN-2). */
#include "gazpacho/channel.h"
#include "gazpacho/signing.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <string.h>

static const uint8_t NUMS_X[32] = {0xdc, 0xa0, 0x94, 0x75, 0x11, 0x09, 0xd0, 0xbd, 0x05, 0x5d, 0x03, 0x56, 0x58,
                                  0x74, 0xe8, 0x27, 0x6d, 0xd5, 0x3e, 0x92, 0x6b, 0x44, 0xe3, 0xbd, 0x1b, 0xb6,
                                  0xbf, 0x4b, 0xc1, 0x30, 0xa2, 0x79};
static const uint8_t P2A[GZ_CH_P2A_LEN] = {0x51, 0x02, 0x4e, 0x73};

const uint8_t *gz_ch_nums_x(void) { return NUMS_X; }
const uint8_t *gz_ch_p2a(void) { return P2A; }

static int parse33(const secp256k1_context *ctx, secp256k1_pubkey *p, const uint8_t k[33])
{
    return k && (k[0] == 2 || k[0] == 3) && secp256k1_ec_pubkey_parse(ctx, p, k, 33);
}

static int ser33(const secp256k1_context *ctx, const secp256k1_pubkey *p, uint8_t out[33])
{
    size_t n = 33;
    return secp256k1_ec_pubkey_serialize(ctx, out, &n, p, SECP256K1_EC_COMPRESSED) && n == 33;
}

static void sha2(const uint8_t *a, size_t na, const uint8_t *b, size_t nb, uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, a, na);
    gz_sign_sha256_write(&s, b, nb);
    gz_sign_sha256_done(&s, out);
}

gz_ch_err_t gz_ch_derive_pubkey(const secp256k1_context *ctx, const uint8_t base[33], const uint8_t pcp[33],
                                uint8_t out[33])
{
    secp256k1_pubkey p, c;
    uint8_t t[32];
    if (out) memset(out, 0, 33);
    if (!ctx || !out || !parse33(ctx, &p, base) || !parse33(ctx, &c, pcp)) return GZ_CH_E_KEY;
    sha2(pcp, 33, base, 33, t);
    if (!secp256k1_ec_pubkey_tweak_add(ctx, &p, t) || !ser33(ctx, &p, out)) {
        memset(out, 0, 33);
        return GZ_CH_E_KEY;
    }
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_revocation_pubkey(const secp256k1_context *ctx, const uint8_t rb[33], const uint8_t pcp[33],
                                    uint8_t out[33])
{
    secp256k1_pubkey a, b, sum;
    const secp256k1_pubkey *both[2];
    uint8_t ta[32], tb[32];
    if (out) memset(out, 0, 33);
    if (!ctx || !out || !parse33(ctx, &a, rb) || !parse33(ctx, &b, pcp)) return GZ_CH_E_KEY;
    sha2(rb, 33, pcp, 33, ta);
    sha2(pcp, 33, rb, 33, tb);
    both[0] = &a;
    both[1] = &b;
    if (!secp256k1_ec_pubkey_tweak_mul(ctx, &a, ta) || !secp256k1_ec_pubkey_tweak_mul(ctx, &b, tb) ||
        !secp256k1_ec_pubkey_combine(ctx, &sum, both, 2) || !ser33(ctx, &sum, out)) {
        memset(out, 0, 33);
        return GZ_CH_E_KEY;
    }
    return GZ_CH_OK;
}

void gz_ch_tapleaf(const uint8_t *script, size_t len, uint8_t out[32])
{
    gz_sign_sha256_t s;
    uint8_t v = 0xc0, l = (uint8_t)len;   /* every leaf here is below 0xfd bytes */
    gz_sign_tagged_init(&s, "TapLeaf");
    gz_sign_sha256_write(&s, &v, 1);
    gz_sign_sha256_write(&s, &l, 1);
    gz_sign_sha256_write(&s, script, len);
    gz_sign_sha256_done(&s, out);
}

void gz_ch_tapbranch(const uint8_t a[32], const uint8_t b[32], uint8_t out[32])
{
    gz_sign_sha256_t s;
    int lo = memcmp(a, b, 32) <= 0;
    gz_sign_tagged_init(&s, "TapBranch");
    gz_sign_sha256_write(&s, lo ? a : b, 32);
    gz_sign_sha256_write(&s, lo ? b : a, 32);
    gz_sign_sha256_done(&s, out);
}

gz_ch_err_t gz_ch_taproot(const secp256k1_context *ctx, const uint8_t internal_x[32], const uint8_t *root,
                          uint8_t out_x[32], int *parity)
{
    secp256k1_xonly_pubkey in, q;
    secp256k1_pubkey full;
    gz_sign_sha256_t s;
    uint8_t t[32];
    int par = 0;
    if (out_x) memset(out_x, 0, 32);
    if (parity) *parity = 0;
    if (!ctx || !internal_x || !out_x || !secp256k1_xonly_pubkey_parse(ctx, &in, internal_x)) return GZ_CH_E_KEY;
    gz_sign_tagged_init(&s, "TapTweak");
    gz_sign_sha256_write(&s, internal_x, 32);
    if (root) gz_sign_sha256_write(&s, root, 32);
    gz_sign_sha256_done(&s, t);
    if (!secp256k1_xonly_pubkey_tweak_add(ctx, &full, &in, t) ||
        !secp256k1_xonly_pubkey_from_pubkey(ctx, &q, &par, &full) ||
        !secp256k1_xonly_pubkey_serialize(ctx, out_x, &q)) {
        memset(out_x, 0, 32);
        return GZ_CH_E_KEY;
    }
    if (parity) *parity = par;
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_bip86_script(const secp256k1_context *ctx, const uint8_t key[33], uint8_t spk[34])
{
    secp256k1_pubkey p;
    gz_ch_err_t e;
    if (spk) memset(spk, 0, 34);
    if (!ctx || !spk || !parse33(ctx, &p, key)) return GZ_CH_E_KEY;
    spk[0] = 0x51;
    spk[1] = 0x20;
    e = gz_ch_taproot(ctx, key + 1, NULL, spk + 2, NULL);
    if (e != GZ_CH_OK) memset(spk, 0, 34);
    return e;
}

gz_ch_err_t gz_ch_funding_script(const secp256k1_context *ctx, const uint8_t first[33], const uint8_t second[33],
                                 uint8_t spk[34])
{
    secp256k1_pubkey a, b;
    const secp256k1_pubkey *keys[2];
    secp256k1_xonly_pubkey agg;
    uint8_t x[32];
    gz_ch_err_t e;
    if (spk) memset(spk, 0, 34);
    if (!ctx || !spk || !parse33(ctx, &a, first) || !parse33(ctx, &b, second)) return GZ_CH_E_KEY;
    keys[0] = &a;   /* the tree's signer order: no KeySort (CN-2, D1) */
    keys[1] = &b;
    if (!secp256k1_musig_pubkey_agg(ctx, NULL, &agg, NULL, keys, 2) || !secp256k1_xonly_pubkey_serialize(ctx, x, &agg))
        return GZ_CH_E_KEY;
    spk[0] = 0x51;
    spk[1] = 0x20;
    e = gz_ch_taproot(ctx, x, NULL, spk + 2, NULL);
    if (e != GZ_CH_OK) memset(spk, 0, 34);
    return e;
}

/* ---- leaves ---- */

#define OP_1 0x51
#define OP_VERIFY 0x69
#define OP_DROP 0x75
#define OP_SIZE 0x82
#define OP_EQUALVERIFY 0x88
#define OP_HASH160 0xa9
#define OP_CHECKSIG 0xac
#define OP_CHECKSIGVERIFY 0xad
#define OP_CLTV 0xb1
#define OP_CSV 0xb2

static void op(gz_ch_script_t *s, uint8_t o)
{
    if (s->len < GZ_CH_MAX_LEAF) s->b[s->len] = o;
    s->len++;
}

static void pushx(gz_ch_script_t *s, const uint8_t k[33])   /* the x-only key of a compressed one */
{
    int i;
    op(s, 32);
    for (i = 1; i < 33; i++) op(s, k[i]);
}

/* A minimal CScriptNum push of 0 <= n < 2^31. */
static void num(gz_ch_script_t *s, uint32_t n)
{
    uint8_t v[5];
    int k = 0, i;
    if (n == 0) {
        op(s, 0x00);
        return;
    }
    if (n <= 16) {
        op(s, (uint8_t)(0x50 + n));
        return;
    }
    while (n) {
        v[k++] = (uint8_t)(n & 0xff);
        n >>= 8;
    }
    if (v[k - 1] & 0x80) v[k++] = 0;
    op(s, (uint8_t)k);
    for (i = 0; i < k; i++) op(s, v[i]);
}

static int start(gz_ch_script_t *s, const uint8_t *k1, const uint8_t *k2)
{
    if (!s) return 0;
    memset(s, 0, sizeof *s);
    if ((k1 && k1[0] != 2 && k1[0] != 3) || (k2 && k2[0] != 2 && k2[0] != 3)) return 0;
    return 1;
}

static int done(gz_ch_script_t *s)
{
    if (s->len > GZ_CH_MAX_LEAF) {
        memset(s, 0, sizeof *s);
        return 0;
    }
    return 1;
}

static void hashlock(gz_ch_script_t *s, const uint8_t ph[32])
{
    uint8_t r[20];
    int i;
    gz_ch_ripemd160(ph, 32, r);
    op(s, OP_SIZE);
    num(s, 32);
    op(s, OP_EQUALVERIFY);
    op(s, OP_HASH160);
    op(s, 20);
    for (i = 0; i < 20; i++) op(s, r[i]);
    op(s, OP_EQUALVERIFY);
}

int gz_ch_script_delay(const uint8_t delayed[33], uint32_t delay, gz_ch_script_t *s)
{
    if (!start(s, delayed, NULL) || !delayed || delay == 0 || delay > 0xffff) return 0;
    pushx(s, delayed);
    op(s, OP_CHECKSIGVERIFY);
    num(s, delay);
    op(s, OP_CSV);
    return done(s);
}

int gz_ch_script_revoke(const uint8_t delayed[33], const uint8_t revocation[33], gz_ch_script_t *s)
{
    if (!start(s, delayed, revocation) || !delayed || !revocation) return 0;
    pushx(s, delayed);
    op(s, OP_DROP);
    pushx(s, revocation);
    op(s, OP_CHECKSIG);
    return done(s);
}

int gz_ch_script_to_remote(const uint8_t key[33], gz_ch_script_t *s)
{
    if (!start(s, key, NULL) || !key) return 0;
    pushx(s, key);
    op(s, OP_CHECKSIGVERIFY);
    op(s, OP_1);
    op(s, OP_CSV);
    return done(s);
}

int gz_ch_script_offered_timeout(const uint8_t lh[33], const uint8_t rh[33], gz_ch_script_t *s)
{
    if (!start(s, lh, rh) || !lh || !rh) return 0;
    pushx(s, lh);
    op(s, OP_CHECKSIGVERIFY);
    pushx(s, rh);
    op(s, OP_CHECKSIG);
    return done(s);
}

int gz_ch_script_offered_success(const uint8_t rh[33], const uint8_t ph[32], gz_ch_script_t *s)
{
    if (!start(s, rh, NULL) || !rh || !ph) return 0;
    hashlock(s, ph);
    pushx(s, rh);
    op(s, OP_CHECKSIGVERIFY);
    op(s, OP_1);
    op(s, OP_CSV);
    return done(s);
}

int gz_ch_script_received_success(const uint8_t lh[33], const uint8_t rh[33], const uint8_t ph[32],
                                  gz_ch_script_t *s)
{
    if (!start(s, lh, rh) || !lh || !rh || !ph) return 0;
    hashlock(s, ph);
    pushx(s, lh);
    op(s, OP_CHECKSIGVERIFY);
    pushx(s, rh);
    op(s, OP_CHECKSIG);
    return done(s);
}

int gz_ch_script_received_timeout(const uint8_t rh[33], uint32_t cltv, gz_ch_script_t *s)
{
    if (!start(s, rh, NULL) || !rh || cltv >= 500000000u) return 0;
    pushx(s, rh);
    op(s, OP_CHECKSIGVERIFY);
    op(s, OP_1);
    op(s, OP_CSV);
    op(s, OP_VERIFY);
    num(s, cltv);
    op(s, OP_CLTV);
    return done(s);
}

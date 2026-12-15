/* The signer's channel keys and secrets (SL2-B2): see
 * gazpacho/signer_channel.h, spec/channel.md 3.1 to 3.3 and
 * docs/notes/keys.md 12. Only public keys and points leave, and the host's
 * random per-commitment secret, which its journal keeps (CH-OP-3). */
#include "internal.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/signer_channel.h"

#include <string.h>

#ifndef GZ_SG_DECLASSIFY
#define GZ_SG_DECLASSIFY(p, n) ((void)(p), (void)(n))
#endif

#define H GZW_HARDENED
#define SG_PURPOSE 254315617u
/* keys.md 12.1: the channel families under m/254315617'/net' */
#define SG_CH_MEMBER 4u
#define SG_CH_MEMBER_REV 5u
#define SG_CH_HOST 6u
#define SG_CH_HOST_REV 7u
#define SG_CH_PCS_BASE 3u                /* the member's per-commitment base, under 4'/epoch'/c' */
#define SG_CH_INDEX_LIMIT 0x80000000u
#define SG_CH_SHACHAIN_TOP 0xFFFFFFFFFFFFull
#define SG_CH_SECRET_DRAWS 16

/* m/254315617'/net'/tail..., every step hardened; `key` is the one result. */
static gz_sg_err_t ch_walk(const gz_signer_t *sg, const uint32_t *tail, size_t n, uint8_t key[32])
{
    uint32_t path[6];
    gzw_reason r = GZW_REASON_OK;
    gzw_xprv m, x;
    gz_sg_err_t e;
    size_t i;
    if (n > 4) return GZ_SG_E_INTERNAL;
    path[0] = SG_PURPOSE | H;
    path[1] = sg->net_level | H;
    for (i = 0; i < n; i++) path[2 + i] = tail[i] | H;
    e = sg_master(sg, &m);
    if (e != GZ_SG_OK) return e;
    if (gzw_bip32_derive_priv(sg->cfg.secp, &m, path, 2 + n, &x, &r) != 1) e = GZ_SG_E_INTERNAL;
    if (e == GZ_SG_OK) memcpy(key, x.key, 32);
    gzw_wipe(&m, sizeof m);
    gzw_wipe(&x, sizeof x);
    return e;
}

/* The compressed public key of a secret key. */
static gz_sg_err_t ch_point(const gz_signer_t *sg, const uint8_t key[32], uint8_t pub[33])
{
    secp256k1_pubkey p;
    size_t len = 33;
    int ok = secp256k1_ec_pubkey_create(sg->cfg.secp, &p, key);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    GZ_SG_DECLASSIFY(&p, sizeof p);
    if (ok) ok = secp256k1_ec_pubkey_serialize(sg->cfg.secp, pub, &len, &p, SECP256K1_EC_COMPRESSED) && len == 33;
    if (!ok) {
        memset(pub, 0, 33);
        return GZ_SG_E_INTERNAL;
    }
    return GZ_SG_OK;
}

/* The checks every channel operation shares: a live signer of `role`, the
 * current epoch not frozen, a hardened channel index recorded for the
 * caller's scope. */
static gz_sg_err_t ch_gate(const gz_signer_t *sg, int role, const uint8_t *scope, uint32_t c)
{
    if (!sg_live(sg) || !scope) return GZ_SG_E_ARG;
    if (c == 0 || c >= SG_CH_INDEX_LIMIT) return GZ_SG_E_ARG;
    if (role && (int)sg->cfg.role != role) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (sg->cfg.epoch >= SG_CH_INDEX_LIMIT) return GZ_SG_E_INTERNAL;   /* init refused it */
    /* B9-4 (d2-open.md 4.1): no key of a c not recorded for the caller's scope */
    if (!sg_ch_recorded(sg, scope, c)) return GZ_SG_E_INDEX;   /* RULE-SG:CH_INDEX_CALLER_SCOPE */
    return GZ_SG_OK;
}

int sg_ch_recorded(const gz_signer_t *sg, const uint8_t *scope, uint32_t c)
{
    size_t i;
    for (i = 0; i < GZ_SG_CH_INDEX_MAX; i++) {
        const sg_ch_index_t *x = &sg->ch_index[i];
        if (x->used && x->c == c) return !scope || memcmp(x->scope, scope, 32) == 0;   /* one scope per c */
    }
    return 0;
}

gz_sg_err_t gz_sg_ch_index(gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t c)
{
    sg_slot_t *held;
    sg_ch_index_t *free_one = NULL;
    size_t i;
    if (!sg_live(sg) || !slot) return GZ_SG_E_ARG;
    if (c == 0 || c >= SG_CH_INDEX_LIMIT) return GZ_SG_E_ARG;
    if (sg->cfg.frozen || slot->epoch != sg->cfg.epoch) return GZ_SG_E_EPOCH;
    held = sg_find(sg, slot->scope);
    if (!held || memcmp(&held->slot, slot, sizeof *slot) != 0) return GZ_SG_E_SLOT;
    for (i = 0; i < GZ_SG_CH_INDEX_MAX; i++) {
        sg_ch_index_t *x = &sg->ch_index[i];
        if (!x->used) {
            if (!free_one) free_one = x;
            continue;
        }
        if (x->c != c) continue;
        /* RULE-SG:CH_INDEX_ONE_SCOPE (d2-open.md 4.1): one c, one scope */
        return memcmp(x->scope, slot->scope, 32) == 0 ? GZ_SG_OK : GZ_SG_E_INDEX;
    }
    if (!free_one) return GZ_SG_E_SLOT;
    free_one->used = 1;
    free_one->c = c;
    memcpy(free_one->scope, slot->scope, 32);
    return GZ_SG_OK;
}

gz_sg_err_t gz_sg_ch_basepoints(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, gz_ch_basepoints_t *out)
{
    uint8_t key[32];
    uint32_t tail[4];
    uint32_t fam, rev, k;
    uint8_t *dst[4];
    gz_sg_err_t e;
    if (out) memset(out, 0, sizeof *out);
    if (!out) return GZ_SG_E_ARG;
    e = ch_gate(sg, 0, scope, c);
    if (e != GZ_SG_OK) return e;
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER) {
        fam = SG_CH_MEMBER;
        rev = SG_CH_MEMBER_REV;
    } else {
        fam = SG_CH_HOST;
        rev = SG_CH_HOST_REV;
    }
    /* the revocation basepoint: its own family (CH-18), rev'/epoch'/c' */
    tail[0] = rev;
    tail[1] = sg->cfg.epoch;
    tail[2] = c;
    e = ch_walk(sg, tail, 3, key);
    if (e == GZ_SG_OK) e = ch_point(sg, key, out->revocation);
    gzw_wipe(key, sizeof key);
    /* fam'/epoch'/c'/k': delayed 0', htlc 1', anchor 2', the host's payment 3' */
    dst[0] = out->delayed;
    dst[1] = out->htlc;
    dst[2] = out->anchor;
    dst[3] = out->payment;
    tail[0] = fam;
    for (k = 0; e == GZ_SG_OK && k < (sg->cfg.role == GZ_SG_ROLE_HOST ? 4u : 3u); k++) {
        tail[3] = k;
        e = ch_walk(sg, tail, 4, key);
        if (e == GZ_SG_OK) e = ch_point(sg, key, dst[k]);
        gzw_wipe(key, sizeof key);
    }
    if (e != GZ_SG_OK) memset(out, 0, sizeof *out);
    return e;
}

/* keys.md 12.3: TH("gazpacho/chan-pcs", s3 || funding_txid || u32le(vout)).
 * Rule 7 (PCS_SEED) binds the seed to the funding outpoint: without it, two
 * channels under one index (a channel refunded into a new leaf, CH-18) would
 * share one secret chain, and a secret revealed on one would revoke the other. */
static void ch_pcs_seed(const uint8_t s3[32], const uint8_t txid[32], uint32_t vout, uint8_t out[32])
{
    static const char tag[] = "gazpacho/chan-pcs";
    uint8_t buf[64 + 32 + 32 + 4];
    size_t len = 0;
    gz_ch_sha256((const uint8_t *)tag, sizeof tag - 1, buf);
    memcpy(buf + 32, buf, 32);
    len = 64;
    memcpy(buf + len, s3, 32);
    len += 32;
    if (GZ_CH_RULE(GZ_CH_RULE_PCS_SEED)) {
        memcpy(buf + len, txid, 32);
        len += 32;
        buf[len++] = (uint8_t)vout;
        buf[len++] = (uint8_t)(vout >> 8);
        buf[len++] = (uint8_t)(vout >> 16);
        buf[len++] = (uint8_t)(vout >> 24);
    }
    gz_ch_sha256(buf, len, out);
    gzw_wipe(buf, sizeof buf);
}

void sg_ch_shachain(const uint8_t seed[32], uint64_t index, uint8_t out[32])
{
    int b;
    memcpy(out, seed, 32);
    for (b = 47; b >= 0; b--) {
        if ((index >> b) & 1u) {
            out[b / 8] ^= (uint8_t)(1u << (b % 8));
            gz_ch_sha256(out, 32, out);
        }
    }
}

gz_sg_err_t gz_sg_ch_member_point(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, const uint8_t funding_txid[32],
                                  uint32_t vout, uint64_t n, uint8_t point[33])
{
    uint8_t s3[32], seed[32], secret[32];
    uint32_t tail[4];
    gz_sg_err_t e;
    if (point) memset(point, 0, 33);
    if (!point || !funding_txid || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    e = ch_gate(sg, GZ_SG_ROLE_MEMBER, scope, c);
    if (e != GZ_SG_OK) return e;
    tail[0] = SG_CH_MEMBER;
    tail[1] = sg->cfg.epoch;
    tail[2] = c;
    tail[3] = SG_CH_PCS_BASE;
    e = ch_walk(sg, tail, 4, s3);
    if (e == GZ_SG_OK) {
        ch_pcs_seed(s3, funding_txid, vout, seed);
        sg_ch_shachain(seed, SG_CH_SHACHAIN_TOP - n, secret);
        e = ch_point(sg, secret, point);
    }
    gzw_wipe(s3, sizeof s3);
    gzw_wipe(seed, sizeof seed);
    gzw_wipe(secret, sizeof secret);
    return e;
}

/* internal.h: this signer's channel secret key `k` (0 delayed, 1 htlc, 2
 * anchor, 3 the host's payment or the member's pcs base; SG_CH_KEY_REV the
 * revocation basepoint) of channel c, current epoch. No gate here: the
 * caller checked it. */
gz_sg_err_t sg_ch_secret(const gz_signer_t *sg, uint32_t c, uint32_t k, uint8_t key[32])
{
    uint32_t tail[4];
    int member = sg->cfg.role == GZ_SG_ROLE_MEMBER;
    if (k == SG_CH_KEY_REV) {
        tail[0] = member ? SG_CH_MEMBER_REV : SG_CH_HOST_REV;
        tail[1] = sg->cfg.epoch;
        tail[2] = c;
        return ch_walk(sg, tail, 3, key);
    }
    tail[0] = member ? SG_CH_MEMBER : SG_CH_HOST;
    tail[1] = sg->cfg.epoch;
    tail[2] = c;
    tail[3] = k;
    return ch_walk(sg, tail, 4, key);
}

/* internal.h: the member's per-commitment secret n (keys.md 12.3). */
gz_sg_err_t sg_ch_member_pcs(const gz_signer_t *sg, uint32_t c, const uint8_t txid[32], uint32_t vout, uint64_t n,
                             uint8_t secret[32])
{
    uint8_t s3[32], seed[32];
    gz_sg_err_t e;
    if (n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    e = sg_ch_secret(sg, c, SG_CH_PCS_BASE, s3);
    if (e == GZ_SG_OK) {
        ch_pcs_seed(s3, txid, vout, seed);
        sg_ch_shachain(seed, SG_CH_SHACHAIN_TOP - n, secret);
    }
    gzw_wipe(s3, sizeof s3);
    gzw_wipe(seed, sizeof seed);
    return e;
}

/* internal.h: the compressed point of a secret key. */
gz_sg_err_t sg_ch_point_of(const gz_signer_t *sg, const uint8_t key[32], uint8_t pub[33]) { return ch_point(sg, key, pub); }

gz_sg_err_t gz_sg_ch_host_secret(gz_signer_t *sg, uint8_t secret[32], uint8_t point[33])
{
    int i, ok = 0;
    if (secret) memset(secret, 0, 32);
    if (point) memset(point, 0, 33);
    if (!secret || !point || !sg_live(sg)) return GZ_SG_E_ARG;
    if (sg->cfg.role != GZ_SG_ROLE_HOST) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    /* a draw outside [1, N) is redrawn, never reduced; a port that keeps
     * giving one is broken, and the call fails closed */
    for (i = 0; i < SG_CH_SECRET_DRAWS && !ok; i++) {
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, secret, 32);
        ok = secp256k1_ec_seckey_verify(sg->cfg.secp, secret);
        GZ_SG_DECLASSIFY(&ok, sizeof ok);
    }
    if (!ok || ch_point(sg, secret, point) != GZ_SG_OK) {
        gzw_wipe(secret, 32);
        memset(point, 0, 33);
        return GZ_SG_E_INTERNAL;
    }
    return GZ_SG_OK;
}

gz_sg_err_t gz_sg_ch_check_secret(gz_signer_t *sg, const uint8_t point[33], const uint8_t secret[32])
{
    uint8_t got[33];
    int ok;
    if (!point || !secret || !sg_live(sg)) return GZ_SG_E_ARG;
    if (!GZ_CH_RULE(GZ_CH_RULE_SECRET)) return GZ_SG_OK;
    ok = secp256k1_ec_seckey_verify(sg->cfg.secp, secret);
    if (ok) ok = ch_point(sg, secret, got) == GZ_SG_OK && memcmp(got, point, 33) == 0;
    return ok ? GZ_SG_OK : GZ_SG_E_SECRET;
}

/* BOLT 3: secret = basepoint_secret + SHA256(per_commitment_point || basepoint). */
int sg_ch_derive_priv(const secp256k1_context *ctx, const uint8_t base_secret[32], const uint8_t pcp[33],
                      uint8_t out[32])
{
    secp256k1_pubkey p;
    uint8_t buf[66], t[32];
    size_t len = 33;
    int ok = secp256k1_ec_pubkey_create(ctx, &p, base_secret);
    if (ok) ok = secp256k1_ec_pubkey_serialize(ctx, buf + 33, &len, &p, SECP256K1_EC_COMPRESSED) && len == 33;
    memcpy(buf, pcp, 33);
    gz_ch_sha256(buf, sizeof buf, t);
    memcpy(out, base_secret, 32);
    if (ok) ok = secp256k1_ec_seckey_tweak_add(ctx, out, t);
    if (!ok) gzw_wipe(out, 32);
    return ok;
}

/* BOLT 3: revocationprivkey = rb_secret * SHA256(R || P) + pc_secret * SHA256(P || R). */
int sg_ch_revocation_priv(const secp256k1_context *ctx, const uint8_t rb_secret[32], const uint8_t pc_secret[32],
                          uint8_t out[32])
{
    secp256k1_pubkey p;
    uint8_t rp[66], pr[66], t1[32], t2[32], a[32];
    size_t len = 33;
    int ok = secp256k1_ec_pubkey_create(ctx, &p, rb_secret);
    if (ok) ok = secp256k1_ec_pubkey_serialize(ctx, rp, &len, &p, SECP256K1_EC_COMPRESSED) && len == 33;
    len = 33;
    if (ok) ok = secp256k1_ec_pubkey_create(ctx, &p, pc_secret);
    if (ok) ok = secp256k1_ec_pubkey_serialize(ctx, rp + 33, &len, &p, SECP256K1_EC_COMPRESSED) && len == 33;
    if (ok) {
        memcpy(pr, rp + 33, 33);
        memcpy(pr + 33, rp, 33);
        gz_ch_sha256(rp, sizeof rp, t1);
        gz_ch_sha256(pr, sizeof pr, t2);
        memcpy(a, rb_secret, 32);
        memcpy(out, pc_secret, 32);
        ok = secp256k1_ec_seckey_tweak_mul(ctx, a, t1) && secp256k1_ec_seckey_tweak_mul(ctx, out, t2);
    }
    if (ok) {
        /* a + out, as a tweak: out += a */
        ok = secp256k1_ec_seckey_tweak_add(ctx, out, a);
    }
    gzw_wipe(a, sizeof a);
    if (!ok) gzw_wipe(out, 32);
    return ok;
}

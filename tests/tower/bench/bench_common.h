/* Shared pieces of the tower's benchmarks (T-7 measurements; see
 * docs/design-2026-12/TOWER-MEASUREMENTS.md): timing, statistics, the
 * machine's steal time and the container's CPU throttling, a BIP 341
 * signature hash for one-input spends, and a builder of taproot rungs.
 * Benchmark code only: built with -DGZ_TOWER_BENCH=ON, never registered with
 * CTest, never linked into a product. */
#ifndef GZ_TOWER_BENCH_COMMON_H
#define GZ_TOWER_BENCH_COMMON_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <openssl/evp.h>
#include <sodium.h>

#include "bench_keys.h"

/* ------------------------------------------------------------- timing */

static double bn_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* Machine-wide CPU counters (/proc/stat, first line), for steal time. */
typedef struct bn_cpu {
    unsigned long long total, steal;
    unsigned long long throttled_us, usage_us;   /* the container's cgroup (cpu.stat) */
} bn_cpu;

static void bn_cpu_read(bn_cpu *c)
{
    FILE *f = fopen("/proc/stat", "r");
    unsigned long long v[10] = {0};
    int i;
    memset(c, 0, sizeof *c);
    if (f) {
        if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4],
                   &v[5], &v[6], &v[7], &v[8], &v[9]) >= 8)
            for (i = 0; i < 8; i++) c->total += v[i];
        c->steal = v[7];
        fclose(f);
    }
    f = fopen("/sys/fs/cgroup/cpu.stat", "r");
    if (f) {
        char k[64];
        unsigned long long x;
        while (fscanf(f, "%63s %llu", k, &x) == 2) {
            if (!strcmp(k, "throttled_usec")) c->throttled_us = x;
            if (!strcmp(k, "usage_usec")) c->usage_us = x;
        }
        fclose(f);
    }
}

/* steal % of all CPU time between a and b (machine-wide). */
static double bn_steal_pct(const bn_cpu *a, const bn_cpu *b)
{
    unsigned long long dt = b->total - a->total;
    return dt ? 100.0 * (double)(b->steal - a->steal) / (double)dt : 0.0;
}

/* ------------------------------------------------------------- statistics */

typedef struct bn_stats {
    double median, p95, min, max;
    int n;
} bn_stats;

static int bn_cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static bn_stats bn_stats_of(double *v, int n)
{
    bn_stats s;
    int i95;
    qsort(v, (size_t)n, sizeof *v, bn_cmp);
    s.n = n;
    s.median = n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
    i95 = (int)((95 * n + 99) / 100) - 1;   /* nearest rank */
    if (i95 < 0) i95 = 0;
    s.p95 = v[i95];
    s.min = v[0];
    s.max = v[n - 1];
    return s;
}

/* ------------------------------------------------------------- hashing */

/* Two SHA-256 backends: libsodium's (what core/tower uses today, portable C)
 * and OpenSSL's (SHA-NI where the CPU has it). */
typedef struct bn_tag {   /* a BIP 340 tagged hash's midstate, both backends */
    crypto_hash_sha256_state so;
    EVP_MD_CTX *os;
} bn_tag;

static __thread EVP_MD_CTX *bn_evp;   /* one working context per thread */
static EVP_MD_CTX *bn_evp_ctx(void)
{
    if (!bn_evp) bn_evp = EVP_MD_CTX_new();
    return bn_evp;
}

static void bn_tag_init(bn_tag *t, const char *tag)
{
    uint8_t th[32];
    crypto_hash_sha256(th, (const unsigned char *)tag, strlen(tag));
    crypto_hash_sha256_init(&t->so);
    crypto_hash_sha256_update(&t->so, th, 32);
    crypto_hash_sha256_update(&t->so, th, 32);
    t->os = EVP_MD_CTX_new();
    if (!t->os || !EVP_DigestInit_ex(t->os, EVP_sha256(), NULL) || !EVP_DigestUpdate(t->os, th, 32) ||
        !EVP_DigestUpdate(t->os, th, 32))
        abort();
}

static int bn_backend;   /* 0 libsodium, 1 OpenSSL */

static void bn_sha256(const uint8_t *in, size_t len, uint8_t out[32])
{
    if (bn_backend) {
        EVP_MD_CTX *c = bn_evp_ctx();
        if (!EVP_DigestInit_ex(c, EVP_sha256(), NULL) || !EVP_DigestUpdate(c, in, len) ||
            !EVP_DigestFinal_ex(c, out, NULL))
            abort();
    } else {
        crypto_hash_sha256(out, in, len);
    }
}

static void bn_tagged(const bn_tag *t, const uint8_t *in, size_t len, uint8_t out[32])
{
    if (bn_backend) {
        EVP_MD_CTX *c = bn_evp_ctx();
        if (!EVP_MD_CTX_copy_ex(c, t->os) || !EVP_DigestUpdate(c, in, len) || !EVP_DigestFinal_ex(c, out, NULL))
            abort();
    } else {
        crypto_hash_sha256_state s = t->so;
        crypto_hash_sha256_update(&s, in, len);
        crypto_hash_sha256_final(&s, out);
    }
}

static bn_tag BN_TAPSIGHASH, BN_TAPLEAF, BN_TAPTWEAK;

static void bn_tags_init(void)
{
    bn_tag_init(&BN_TAPSIGHASH, "TapSighash");
    bn_tag_init(&BN_TAPLEAF, "TapLeaf");
    bn_tag_init(&BN_TAPTWEAK, "TapTweak");
}

/* ------------------------------------------------------------- bytes */

static size_t bn_put_le(uint8_t *p, uint64_t v, int n)
{
    int i;
    for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i));
    return (size_t)n;
}

static uint64_t bn_get_le(const uint8_t *p, int n)
{
    uint64_t v = 0;
    int i;
    for (i = n - 1; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

static size_t bn_put_cs(uint8_t *p, uint64_t v)
{
    if (v < 0xfd) {
        p[0] = (uint8_t)v;
        return 1;
    }
    p[0] = 0xfd;
    bn_put_le(p + 1, v, 2);
    return 3;   /* scripts and stacks here stay below 65,536 */
}

/* compact size at p[*o], bounded by len; -1 on overrun */
static int bn_get_cs(const uint8_t *p, size_t len, size_t *o, uint64_t *v)
{
    if (*o >= len) return -1;
    if (p[*o] < 0xfd) {
        *v = p[(*o)++];
        return 0;
    }
    {
        int n = p[*o] == 0xfd ? 2 : p[*o] == 0xfe ? 4 : 8;
        if (*o + 1 + (size_t)n > len) return -1;
        *v = bn_get_le(p + *o + 1, n);
        *o += 1 + (size_t)n;
    }
    return 0;
}

/* ------------------------------------------------------------- a rung */

/* What a one-input, one-output taproot spend holds, as the verifier sees it
 * after locating the witness. */
typedef struct bn_view {
    uint32_t version, locktime, sequence;
    const uint8_t *prevout;   /* 36 bytes: txid || vout */
    const uint8_t *out;       /* the serialized outputs (value || spk), n_out of them */
    size_t out_len;
    size_t n_wit;
    const uint8_t *wit[4];
    size_t wit_len[4];
} bn_view;

/* Locates the fields BIP 341 needs and the first input's witness in a segwit
 * transaction with exactly one input. 0, or -1 when malformed. */
static int bn_view_of(const uint8_t *p, size_t len, bn_view *v)
{
    size_t o = 0, i, o_out;
    uint64_t n, k, sl;
    memset(v, 0, sizeof *v);
    if (len < 10) return -1;
    v->version = (uint32_t)bn_get_le(p, 4);
    o = 4;
    if (p[o] != 0 || p[o + 1] != 1) return -1;   /* a rung carries a witness */
    o += 2;
    if (bn_get_cs(p, len, &o, &n) || n != 1) return -1;
    if (o + 36 > len) return -1;
    v->prevout = p + o;
    o += 36;
    if (bn_get_cs(p, len, &o, &sl) || sl > len - o) return -1;
    o += sl;
    if (o + 4 > len) return -1;
    v->sequence = (uint32_t)bn_get_le(p + o, 4);
    o += 4;
    if (bn_get_cs(p, len, &o, &n) || n == 0 || n > 4096) return -1;
    o_out = o;
    for (i = 0; i < n; i++) {
        if (o + 8 > len) return -1;
        o += 8;
        if (bn_get_cs(p, len, &o, &sl) || sl > len - o) return -1;
        o += sl;
    }
    v->out = p + o_out;
    v->out_len = o - o_out;
    if (bn_get_cs(p, len, &o, &k) || k == 0 || k > 4) return -1;
    v->n_wit = (size_t)k;
    for (i = 0; i < k; i++) {
        if (bn_get_cs(p, len, &o, &sl) || sl > len - o) return -1;
        v->wit[i] = p + o;
        v->wit_len[i] = (size_t)sl;
        o += sl;
    }
    if (o + 4 != len) return -1;
    v->locktime = (uint32_t)bn_get_le(p + o, 4);
    return 0;
}

/* hash_TapLeaf(0xc0 || compact(len) || script) */
static void bn_leaf_hash(const uint8_t *script, size_t len, uint8_t out[32])
{
    uint8_t buf[600];
    size_t o = 0;
    buf[o++] = 0xc0;
    o += bn_put_cs(buf + o, len);
    memcpy(buf + o, script, len);
    bn_tagged(&BN_TAPLEAF, buf, o + len, out);
}

/* BIP 341 signature hash, SIGHASH_DEFAULT, input 0 of a one-input spend of
 * an output (amount, spk). leaf: NULL for a key-path spend, else the tapleaf
 * hash (script path, ext_flag 1, no code separator). */
static void bn_sighash(const bn_view *v, uint64_t amount, const uint8_t *spk, size_t spk_len, const uint8_t *leaf,
                       uint8_t out[32])
{
    uint8_t m[256], buf[64];
    size_t o = 0, b;
    m[o++] = 0x00;   /* epoch */
    m[o++] = 0x00;   /* hash_type */
    o += bn_put_le(m + o, v->version, 4);
    o += bn_put_le(m + o, v->locktime, 4);
    bn_sha256(v->prevout, 36, m + o);   /* sha_prevouts */
    o += 32;
    bn_put_le(buf, amount, 8);
    bn_sha256(buf, 8, m + o);   /* sha_amounts */
    o += 32;
    b = bn_put_cs(buf, spk_len);
    memcpy(buf + b, spk, spk_len);
    bn_sha256(buf, b + spk_len, m + o);   /* sha_scriptpubkeys */
    o += 32;
    bn_put_le(buf, v->sequence, 4);
    bn_sha256(buf, 4, m + o);   /* sha_sequences */
    o += 32;
    bn_sha256(v->out, v->out_len, m + o);   /* sha_outputs */
    o += 32;
    m[o++] = leaf ? 2 : 0;   /* spend_type: ext_flag * 2, no annex */
    o += bn_put_le(m + o, 0, 4);   /* input_index */
    if (leaf) {
        memcpy(m + o, leaf, 32);
        o += 32;
        m[o++] = 0x00;   /* key_version */
        o += bn_put_le(m + o, 0xffffffffu, 4);   /* codesep_pos */
    }
    bn_tagged(&BN_TAPSIGHASH, m, o, out);
}

/* One rung: version 2, one input (prevout, sequence), one P2TR output
 * (value), locktime 0, witness: key path [sig], or script path
 * [sig, <leafkey> OP_CHECKSIG, control]. The spent output's key is built from
 * test secret sk (key path: BIP 86 output key of sk; script path: internal
 * key of sk_int, one leaf "<xonly(sk)> CHECKSIG"). Writes raw (at most 400
 * bytes) and returns its length; spk gets the spent output's script (34). */
typedef struct bn_key {
    uint8_t sk[32], sk_int[32];
    int script_path;
    /* derived */
    uint8_t leaf_script[34], leaf_hash[32], tweak[32], out_key[32], int_key[32];
    int parity;
    uint8_t spk[34];
} bn_key;

static int bn_key_init(bn_key *k, uint8_t seed, int script_path)
{
    uint8_t buf[64];
    memset(k, 0, sizeof *k);
    memset(k->sk, seed, 32);
    k->sk[0] = 0x01;
    memset(k->sk_int, (uint8_t)(seed ^ 0x5a), 32);
    k->sk_int[0] = 0x02;
    k->script_path = script_path;
    if (script_path) {
        uint8_t leafkey[32];
        if (bk_xonly(k->sk, NULL, leafkey, NULL)) return -1;
        k->leaf_script[0] = 0x20;
        memcpy(k->leaf_script + 1, leafkey, 32);
        k->leaf_script[33] = 0xac;   /* OP_CHECKSIG */
        bn_leaf_hash(k->leaf_script, 34, k->leaf_hash);
        if (bk_xonly(k->sk_int, NULL, k->int_key, NULL)) return -1;
        memcpy(buf, k->int_key, 32);
        memcpy(buf + 32, k->leaf_hash, 32);
        bn_tagged(&BN_TAPTWEAK, buf, 64, k->tweak);
        if (bk_xonly(k->sk_int, k->tweak, k->out_key, &k->parity)) return -1;
    } else {
        if (bk_xonly(k->sk, NULL, k->int_key, NULL)) return -1;
        bn_tagged(&BN_TAPTWEAK, k->int_key, 32, k->tweak);
        if (bk_xonly(k->sk, k->tweak, k->out_key, &k->parity)) return -1;
    }
    k->spk[0] = 0x51;
    k->spk[1] = 0x20;
    memcpy(k->spk + 2, k->out_key, 32);
    return 0;
}

static int bn_nosign;

static size_t bn_rung(const bn_key *k, const uint8_t prev_txid[32], uint32_t vout, uint64_t amount, uint32_t version,
                      uint32_t sequence, uint64_t out_value, const uint8_t out_spk[34], uint8_t *raw)
{
    size_t o = 0, wit_at;
    bn_view v;
    uint8_t sh[32], sig[64];
    o += bn_put_le(raw + o, version, 4);
    raw[o++] = 0;
    raw[o++] = 1;
    raw[o++] = 1;
    memcpy(raw + o, prev_txid, 32);
    o += 32;
    o += bn_put_le(raw + o, vout, 4);
    raw[o++] = 0;   /* empty scriptSig */
    o += bn_put_le(raw + o, sequence, 4);
    raw[o++] = 1;
    o += bn_put_le(raw + o, out_value, 8);
    raw[o++] = 34;
    memcpy(raw + o, out_spk, 34);
    o += 34;
    wit_at = o;
    /* a placeholder witness of the right shape, so the view parses */
    if (k->script_path) {
        raw[o++] = 3;
        raw[o++] = 64;
        memset(raw + o, 0, 64);
        o += 64;
        raw[o++] = 34;
        memcpy(raw + o, k->leaf_script, 34);
        o += 34;
        raw[o++] = 33;
        raw[o++] = (uint8_t)(0xc0 | (k->parity & 1));
        memcpy(raw + o, k->int_key, 32);
        o += 32;
    } else {
        raw[o++] = 1;
        raw[o++] = 64;
        memset(raw + o, 0, 64);
        o += 64;
    }
    o += bn_put_le(raw + o, 0, 4);
    if (bn_view_of(raw, o, &v)) return 0;
    bn_sighash(&v, amount, k->spk, 34, k->script_path ? k->leaf_hash : NULL, sh);
    if (bn_nosign) return o;   /* structure only: the signature stays zero */
    if (bk_sign(k->sk, k->script_path ? NULL : k->tweak, sh, sig)) return 0;
    memcpy(raw + wit_at + 2, sig, 64);
    return o;
}

static inline void bn_hex(const uint8_t *b, size_t n, char *out)
{
    static const char *h = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = h[b[i] >> 4];
        out[2 * i + 1] = h[b[i] & 15];
    }
    out[2 * n] = 0;
}

#endif

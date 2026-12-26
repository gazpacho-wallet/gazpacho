/* SPDX-License-Identifier: MIT */
/* program_spendver (fix round 3, the High; D-chainwire-17, -18): the program's verifier of a spend one chain
 * source reports alone (spendver.h), with a real key and real signatures, alone and behind the comparing backend's
 * checks (gz_multi_spender_checks) as the program wires it. Nothing is signed here (signing lives in signer/
 * only, tools/check-signer-boundary.sh): the output key and the two signatures are fixed vectors, made once with
 * libsecp256k1 (BIP 340, auxiliary bytes 09 00 .. 00) over the transaction this test builds; the first check
 * proves they are valid for it.
 *
 *   - a valid BIP 340 key-path signature over BIP 341's default hash, by the output key, with the output's amount:
 *     accepted;
 *   - the reviewers' probe: 64 random bytes as the "signature": refused;
 *   - a valid shape with an invalid signature: another key's, another transaction's (reused), another amount's;
 *     the signature with one bit changed: refused;
 *   - every form the wallet's own spenders never have: a 65-byte signature (an explicit hash type), an annex, a
 *     script-path spend (two items), no witness, two inputs, another input index, a P2WPKH, a P2WSH or a short
 *     script: refused;
 *   - behind the checks: the spent transaction withheld (NULL) refused even with a valid signature; the real one
 *     accepted; the probe refused. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_multi.h"
#include "spendver.h"

static int failures;
#define CHECK(c)                                                                   \
    do {                                                                           \
        if (!(c)) {                                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                            \
        }                                                                          \
    } while (0)

#define AMOUNT 250000u

typedef struct {
    uint8_t b[600];
    size_t n;
} buf;

static void put(buf *x, const void *p, size_t n)
{
    memcpy(x->b + x->n, p, n);
    x->n += n;
}
static void put8(buf *x, uint8_t v) { x->b[x->n++] = v; }
static void put32(buf *x, uint32_t v)
{
    for (int i = 0; i < 4; i++) put8(x, (uint8_t)(v >> (8 * i)));
}
static void put64(buf *x, uint64_t v)
{
    for (int i = 0; i < 8; i++) put8(x, (uint8_t)(v >> (8 * i)));
}

/* `n_in` inputs prev:0, prev:1, ...; one output of `value` to `spk`; witness `items` (each `len[i]` bytes) on input
 * 0 and, with two inputs, one 64-byte item on input 1; no witness at all when n_items is 0. */
static void tx(buf *x, const uint8_t prev[32], unsigned n_in, uint64_t value, const uint8_t *spk, size_t spk_len,
               const uint8_t *const *items, const size_t *len, unsigned n_items)
{
    x->n = 0;
    put32(x, 2);
    if (n_items) {
        put8(x, 0);
        put8(x, 1);
    }
    put8(x, (uint8_t)n_in);
    for (unsigned i = 0; i < n_in; i++) {
        put(x, prev, 32);
        put32(x, i);
        put8(x, 0);
        put32(x, 0xfffffffdu);
    }
    put8(x, 1);
    put64(x, value);
    put8(x, (uint8_t)spk_len);
    put(x, spk, spk_len);
    if (n_items) {
        put8(x, (uint8_t)n_items);
        for (unsigned i = 0; i < n_items; i++) {
            put8(x, (uint8_t)len[i]);
            put(x, items[i], len[i]);
        }
        for (unsigned i = 1; i < n_in; i++) {
            static const uint8_t other[64] = {1};
            put8(x, 1);
            put8(x, 64);
            put(x, other, 64);
        }
    }
    put32(x, 0);
}

/* The watched output's key (x-only), and BIP 340 signatures of input 0 of the spender below for (AMOUNT, the P2TR
 * script of that key): SIG by the key itself, SIG_OTHER by another key. */
static const uint8_t KEY[32] = {
    0xb9, 0xd4, 0x3a, 0x9c, 0xb2, 0x4f, 0x4a, 0x4b, 0x51, 0x59, 0x9a, 0x80, 0x5f, 0x24, 0x3c, 0x22,
    0x98, 0xd7, 0xfc, 0xb6, 0x8f, 0x41, 0xf7, 0x4f, 0x88, 0x58, 0x8c, 0xc0, 0x48, 0x7e, 0x5d, 0xa7,
};
static const uint8_t SIG[64] = {
    0x9c, 0xef, 0x7f, 0x27, 0x3a, 0x51, 0x34, 0xa1, 0x45, 0x3a, 0x7a, 0xa6, 0x0e, 0x85, 0x2a, 0x30,
    0x49, 0x3b, 0x24, 0xc7, 0xe1, 0x43, 0xc4, 0xb8, 0xa7, 0x19, 0x83, 0xc8, 0x05, 0x6c, 0x2c, 0x3f,
    0x65, 0x3b, 0x46, 0x84, 0x5e, 0x27, 0x6f, 0xff, 0xf4, 0x95, 0xdb, 0x03, 0x05, 0x17, 0x2a, 0x8c,
    0x97, 0x09, 0x84, 0xcd, 0x49, 0x2d, 0xc4, 0x43, 0x49, 0x91, 0x86, 0x6d, 0xb7, 0x21, 0xb8, 0x53,
};
static const uint8_t SIG_OTHER[64] = {
    0xf8, 0x45, 0xbb, 0x9d, 0xa5, 0xee, 0x8b, 0x38, 0xc7, 0x9b, 0x8f, 0x3d, 0x25, 0xaa, 0xef, 0x61,
    0x30, 0xb7, 0xa0, 0xa8, 0x7a, 0x67, 0x73, 0x0a, 0x5c, 0x01, 0xa5, 0xd5, 0x66, 0x58, 0x5c, 0x1b,
    0xf7, 0x93, 0x91, 0xee, 0x9b, 0xc5, 0xa5, 0x31, 0x89, 0x03, 0x7a, 0xf2, 0x84, 0x35, 0xb1, 0xc4,
    0x93, 0x6b, 0x7d, 0x31, 0x3c, 0x01, 0x3f, 0xf2, 0x32, 0xd7, 0xa8, 0x3b, 0xcc, 0x7e, 0xb2, 0xc2,
};

static bool v(const buf *x, uint64_t amount, const uint8_t *script, size_t script_len)
{
    return gzp_verify_spend(NULL, x->b, x->n, 0, amount, script, script_len);
}

int main(void)
{
    static const uint8_t pay[22] = {0x00, 0x14, 0xab};
    static const uint8_t coin[32] = {0x42};
    uint8_t script[34] = {0x51, 0x20}, sig[64], fid[32], sid[32];
    buf fund, uns, sgn, t2;
    memcpy(script + 2, KEY, 32);
    memcpy(sig, SIG, 64);

    /* the watched output: fund:0, AMOUNT to the P2TR key; its spender pays elsewhere */
    tx(&fund, coin, 1, AMOUNT, script, sizeof script, NULL, NULL, 0);
    if (!gz_txid_from_raw(fund.b, fund.n, fid)) return 2;
    tx(&uns, fid, 1, AMOUNT - 500, pay, sizeof pay, NULL, NULL, 0);
    tx(&sgn, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){sig}, (size_t[]){64}, 1);
    if (!gz_txid_from_raw(sgn.b, sgn.n, sid)) return 2;

    /* valid: accepted */
    CHECK(v(&sgn, AMOUNT, script, sizeof script));
    /* behind the checks, as the program wires them: accepted with the spent transaction, refused without */
    CHECK(gz_multi_spender_checks(sgn.b, sgn.n, sid, 0, fid, 0, fund.b, fund.n, gzp_verify_spend, NULL));
    CHECK(!gz_multi_spender_checks(sgn.b, sgn.n, sid, 0, fid, 0, NULL, 0, gzp_verify_spend, NULL));

    /* the reviewers' probe: 64 random bytes */
    {
        uint8_t junk[64];
        srand(415);
        for (int i = 0; i < 64; i++) junk[i] = (uint8_t)(rand() & 0xff);
        tx(&t2, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){junk}, (size_t[]){64}, 1);
        CHECK(!v(&t2, AMOUNT, script, sizeof script));
        uint8_t id[32];
        CHECK(gz_txid_from_raw(t2.b, t2.n, id) && memcmp(id, sid, 32) == 0); /* the same txid as the real one */
        CHECK(!gz_multi_spender_checks(t2.b, t2.n, id, 0, fid, 0, fund.b, fund.n, gzp_verify_spend, NULL));
        CHECK(!gz_multi_spender_checks(t2.b, t2.n, id, 0, fid, 0, NULL, 0, gzp_verify_spend, NULL));
    }
    /* a valid shape, an invalid signature */
    {
        uint8_t bad[64];
        memcpy(bad, SIG_OTHER, 64); /* another key's */
        tx(&t2, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){bad}, (size_t[]){64}, 1);
        CHECK(!v(&t2, AMOUNT, script, sizeof script));
        memcpy(bad, sig, 64); /* one bit changed */
        bad[17] ^= 0x04;
        tx(&t2, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){bad}, (size_t[]){64}, 1);
        CHECK(!v(&t2, AMOUNT, script, sizeof script));
        /* the real signature on another transaction (another output amount): reused, refused */
        tx(&t2, fid, 1, AMOUNT - 600, pay, sizeof pay, (const uint8_t *const[]){sig}, (size_t[]){64}, 1);
        CHECK(!v(&t2, AMOUNT, script, sizeof script));
        /* the real transaction judged with another amount (BIP 341 commits to it) */
        CHECK(!v(&sgn, AMOUNT + 1, script, sizeof script));
        /* ... or another output key */
        uint8_t s2[34];
        memcpy(s2, script, 34);
        s2[33] ^= 1;
        CHECK(!v(&sgn, AMOUNT, s2, sizeof s2));
    }
    /* forms the wallet's own spenders never have */
    {
        uint8_t sig65[65], annex[3] = {0x50, 1, 2}, cb[33] = {0xc0};
        memcpy(sig65, sig, 64);
        sig65[64] = 0x01; /* SIGHASH_ALL, explicit */
        tx(&t2, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){sig65}, (size_t[]){65}, 1);
        CHECK(!v(&t2, AMOUNT, script, sizeof script));
        tx(&t2, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){sig, annex}, (size_t[]){64, 3}, 2);
        CHECK(!v(&t2, AMOUNT, script, sizeof script)); /* an annex */
        tx(&t2, fid, 1, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){sig, cb}, (size_t[]){64, 33}, 2);
        CHECK(!v(&t2, AMOUNT, script, sizeof script)); /* a script path: a leaf would have to be run */
        CHECK(!v(&uns, AMOUNT, script, sizeof script)); /* no witness */
        tx(&t2, fid, 2, AMOUNT - 500, pay, sizeof pay, (const uint8_t *const[]){sig}, (size_t[]){64}, 1);
        CHECK(!v(&t2, AMOUNT, script, sizeof script)); /* two inputs: the other's spent output is not known */
        CHECK(!gzp_verify_spend(NULL, sgn.b, sgn.n, 1, AMOUNT, script, sizeof script)); /* input 1 */
        CHECK(!v(&sgn, AMOUNT, pay, sizeof pay)); /* a P2WPKH output */
        uint8_t wsh[34] = {0x00, 0x20};
        memcpy(wsh + 2, script + 2, 32);
        CHECK(!v(&sgn, AMOUNT, wsh, sizeof wsh)); /* a P2WSH output */
        CHECK(!v(&sgn, AMOUNT, script, 33));       /* not a whole P2TR script */
        CHECK(!gzp_verify_spend(NULL, NULL, 0, 0, AMOUNT, script, sizeof script));
    }
    if (failures) {
        fprintf(stderr, "program_spendver: %d failed\n", failures);
        return 1;
    }
    printf("program_spendver: all passed\n");
    return 0;
}

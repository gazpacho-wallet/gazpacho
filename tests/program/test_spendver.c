/* SPDX-License-Identifier: MIT */
/* program_spendver (fix round 3, the High; D-chainwire-17, -18): the program's verifier of a spend one chain
 * source reports alone (spendver.h), with real keys and signatures, alone and behind the comparing backend's
 * checks (gz_multi_spender_checks) as the program wires it.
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

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_multi.h"
#include "gazpacho/signing.h"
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

/* Signs input 0 of the one-input `unsigned_tx` for (amount, script) with `kp`: the 64-byte signature. */
static void sign(const secp256k1_context *ctx, const buf *unsigned_tx, uint64_t amount, const uint8_t script[34],
                 const secp256k1_keypair *kp, uint8_t sig[64])
{
    gz_sign_tx_t t;
    uint8_t digest[32], aux[32] = {9};
    if (!gz_sign_tx_parse(unsigned_tx->b, unsigned_tx->n, &t)) abort();
    gz_sign_tx_sighash(&t, amount, script, digest);
    if (!secp256k1_schnorrsig_sign32(ctx, sig, digest, kp, aux)) abort();
}

static bool v(const buf *x, uint64_t amount, const uint8_t *script, size_t script_len)
{
    return gzp_verify_spend(NULL, x->b, x->n, 0, amount, script, script_len);
}

int main(void)
{
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    secp256k1_keypair kp, other;
    secp256k1_xonly_pubkey xk;
    static const uint8_t sk[32] = {0x11, 0x22, 0x33, 0x44, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                   17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};
    static const uint8_t sk2[32] = {0x77, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
                                    16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
    static const uint8_t pay[22] = {0x00, 0x14, 0xab};
    static const uint8_t coin[32] = {0x42};
    uint8_t script[34] = {0x51, 0x20}, sig[64], fid[32], sid[32];
    buf fund, uns, sgn, t2;
    if (!ctx || !secp256k1_keypair_create(ctx, &kp, sk) || !secp256k1_keypair_create(ctx, &other, sk2) ||
        !secp256k1_keypair_xonly_pub(ctx, &xk, NULL, &kp) || !secp256k1_xonly_pubkey_serialize(ctx, script + 2, &xk))
        return 2;

    /* the watched output: fund:0, AMOUNT to the P2TR key; its spender pays elsewhere */
    tx(&fund, coin, 1, AMOUNT, script, sizeof script, NULL, NULL, 0);
    if (!gz_txid_from_raw(fund.b, fund.n, fid)) return 2;
    tx(&uns, fid, 1, AMOUNT - 500, pay, sizeof pay, NULL, NULL, 0);
    sign(ctx, &uns, AMOUNT, script, &kp, sig);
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
        sign(ctx, &uns, AMOUNT, script, &other, bad); /* another key's */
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
    secp256k1_context_destroy(ctx);
    if (failures) {
        fprintf(stderr, "program_spendver: %d failed\n", failures);
        return 1;
    }
    printf("program_spendver: all passed\n");
    return 0;
}

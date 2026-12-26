/* Fuzz target for the rung verifier (tower piece T-1; gazpacho/tower_verify.h).
 *
 * Input: byte 0 the class (any value, so unknown and reserved classes are
 * reached), bytes 1..8 the node's amount (little-endian), byte 9 flags,
 * bytes 10..13 the height, bytes 14..21 the relay floor, then:
 *   flags & 0x20: an honest rung (fuzz_tower_verify_seeds.h, picked by byte
 *     0) with its own outpoint, changed at up to 8 places by the rest of the
 *     input read as (position, xor) pairs (at most byte 1 mod 9 of them, or
 *     8); flags & 0x40 keeps the input's amount instead of the rung's,
 *     flags & 0x80 keeps the input's class;
 *   otherwise, flags & 0x10: the outpoint's 34-byte script, then the rung;
 *     else a fixed P2TR script, then the rung. The outpoint is read from
 *     where a one-input segwit rung names it unless flags & 0x01.
 *   flags & 0x02 changes one bit of the outpoint's key (perhaps to no
 *   point); flags & 0x0c == 0x0c makes the script not P2TR.
 * The seeds (fuzz/corpus/tower_verify) are the four honest rungs in the
 * 0x10 form, each valid.
 *
 * Properties on every input: no crash, no out-of-bounds read (run under the
 * memory-error checkers); the verdict is in the closed list; the same call
 * twice gives the same verdict, facts and work; the work is inside the
 * constant bounds; a valid verdict has consistent facts (the fee is the
 * amount less the outputs, the feerate computed from them, the weight within
 * the class's maximum, the vsize the weight's, the delay at least the leaf's
 * CSV); a refusal before stage 3 reports no amounts, and one before stage 2
 * has hashed nothing and touched no curve. An honest rung changed at no
 * place is valid.
 *
 * With -DGZ_LIBFUZZER=ON this file alone is linked with libFuzzer
 * (-fsanitize=fuzzer; tools/run-fuzz.sh). Otherwise tests/net/fuzz_main.c
 * is the plain driver CTest runs. */
#include <stdlib.h>
#include <string.h>

#include "gazpacho/tower_verify.h"
#include "fuzz_tower_verify_seeds.h"

static secp256k1_context *ctx;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static const uint8_t spk_tr[34] = {0x51, 0x20, 0x79, 0xbe, 0x66, 0x7e, 0xf9, 0xdc, 0xbb, 0xac, 0x55, 0xa0,
                                       0x62, 0x95, 0xce, 0x87, 0x0b, 0x07, 0x02, 0x9b, 0xfc, 0xdb, 0x2d, 0xce,
                                       0x28, 0xd9, 0x59, 0xf2, 0x81, 0x5b, 0x16, 0xf8, 0x17, 0x98};
    uint8_t spk[34], rung[GZ_TWV_MAX_RUNG];
    gz_twv_input in;
    gz_twv_facts f1, f2;
    gz_twv_work w1, w2;
    gz_twv_verdict v1, v2;
    size_t i, changes = 0, max_changes;
    uint8_t flags;
    if (!ctx) ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (n < 22) return 0;
    flags = d[9];
    max_changes = (flags & 0x40) ? 8u : (size_t)(d[1] % 9u);   /* byte 1 is the amount only under 0x40 */
    memset(&in, 0, sizeof in);
    in.cls = d[0];
    for (i = 0; i < 8; i++) in.prev_amount |= (uint64_t)d[1 + i] << (8 * i);
    in.prev_amount %= GZ_TWV_MAX_MONEY + 2;   /* mostly real amounts, sometimes one above the bound */
    in.height = (uint32_t)d[10] | (uint32_t)d[11] << 8 | (uint32_t)d[12] << 16 | (uint32_t)d[13] << 24;
    for (i = 0; i < 8; i++) in.relay_floor |= (uint64_t)d[14 + i] << (8 * i);
    if (d[14] & 1) in.relay_floor = 0;
    memcpy(spk, spk_tr, 34);
    d += 22;
    n -= 22;
    if (flags & 0x20) {
        const twv_seed *s = &TWV_SEEDS[in.cls % TWV_N_SEEDS];
        memcpy(rung, s->raw, s->len);
        for (i = 0; i + 1 < n && changes < max_changes; i += 2, changes++) rung[d[i] % s->len] ^= d[i + 1];
        if (!(flags & 0x80)) in.cls = s->cls;
        if (!(flags & 0x40)) in.prev_amount = s->amount;
        memcpy(in.prev_txid, s->txid, 32);
        in.prev_vout = s->vout;
        memcpy(spk, s->spk, 34);
        in.rung = rung;
        in.rung_len = s->len;
        if (changes == 0 && !(flags & 0x80)) in.relay_floor = 0;
    } else {
        if (flags & 0x10) {
            if (n < 34) return 0;
            memcpy(spk, d, 34);
            d += 34;
            n -= 34;
        }
        in.rung = d;
        in.rung_len = n;
        /* the outpoint the rung names, where a one-input segwit rung puts it */
        if (!(flags & 1) && n >= 6 + 1 + 36) {
            memcpy(in.prev_txid, d + 7, 32);
            in.prev_vout = (uint32_t)d[39] | (uint32_t)d[40] << 8 | (uint32_t)d[41] << 16 | (uint32_t)d[42] << 24;
        }
    }
    if (flags & 2) spk[2 + (flags >> 3) % 32] ^= (uint8_t)(1u << (flags & 7));   /* another key, maybe no point */
    if ((flags & 0x0c) == 0x0c) spk[0] = 0x00;                                 /* sometimes not P2TR */
    in.prev_spk = spk;
    in.prev_spk_len = 34;
    v1 = gz_twv_verify(ctx, &in, &f1, &w1);
    v2 = gz_twv_verify(ctx, &in, &f2, &w2);
    if (v1 != v2 || memcmp(&f1, &f2, sizeof f1) != 0 || memcmp(&w1, &w2, sizeof w1) != 0) abort();
    if ((int)v1 < 0 || v1 >= GZ_TWV_N_VERDICTS) abort();
    if (w1.hash_calls > GZ_TWV_MAX_HASH_CALLS || w1.hashed > GZ_TWV_MAX_HASHED || w1.ec > GZ_TWV_MAX_EC) abort();
    if (v1 == GZ_TWV_VALID || v1 == GZ_TWV_VALID_BELOW_FLOOR) {
        if (f1.out_total > f1.in_amount || f1.fee != f1.in_amount - f1.out_total) abort();
        if (f1.vsize == 0 || f1.vsize != (f1.weight + 3) / 4 || f1.feerate != f1.fee * 1000u / f1.vsize) abort();
        if (f1.weight > gz_twv_class_max_weight(in.cls) || f1.cls != in.cls) abort();
        if ((v1 == GZ_TWV_VALID_BELOW_FLOOR) != (f1.below_floor == 1)) abort();
        if (f1.delay < f1.leaf_csv || f1.lock_time != 0) abort();
    } else if (v1 < GZ_TWV_R_AMOUNT) {
        if (f1.in_amount || f1.out_total || f1.fee || f1.feerate || f1.below_floor) abort();
    }
    if (v1 >= GZ_TWV_R_ARG && v1 <= GZ_TWV_R_WITNESS && (w1.hash_calls || w1.ec)) abort();
    /* an honest rung, unchanged, with its own amount, class and key */
    if ((flags & 0xe2) == 0x20 && (flags & 0x0c) != 0x0c && changes == 0 && v1 != GZ_TWV_VALID) abort();
    return 0;
}

/* The member's claim ladder on the host's commitment (CLAIM-SAFETY.md 5.1,
 * piece CE-4; channel.md 5.5; gazpacho/channel.h). Pure: built from public
 * data only, no key and no signature here (the signer signs: SG-2). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. */
#include "gazpacho/autospend.h"
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* ceil(rate x vsize / 1000), rate in sat/kvB; both bounded by the callers
 * (a rate below 2^54 and a size below 2^10), so the product fits. */
static uint64_t fee_at(uint64_t rate, uint64_t vsize)
{
    return (rate * vsize + 999u) / 1000u;
}

uint32_t gz_ch_claim_lock(uint32_t j, uint32_t n_rungs, uint32_t claim_delay)
{
    uint32_t d = gz_ch_claim_delay(claim_delay), half;
    if (d == 0 || n_rungs == 0 || j >= n_rungs) return 0;
    if (!GZ_CH_RULE(GZ_CH_RULE_CLAIM_LOCKS)) return 1;   /* rule off: every rung valid at once */
    half = d / 2u;
    if (n_rungs == 1 || 1u + 2u * (n_rungs - 1u) <= half) return 1u + 2u * j;
    /* a ladder too long for a rung every 2 blocks: the top still matures by D / 2 (D-claim1-6) */
    return 1u + (uint32_t)(((uint64_t)j * (half - 1u)) / (n_rungs - 1u));
}

/* ceil(0.11 x 1.5^j x V) sat exactly (CLAIM-SAFETY 5.1): A = 110 x V x 3^j
 * held in two 64-bit halves, divided by 2^j, then by 1000 and rounded up.
 * *a_hi, *a_lo carry A from rung to rung (j rising by one each call after
 * the first). 0 when A would pass 128 bits or the quotient 63: far beyond
 * any payment a channel carries (V = 152 reaches it near 5 x 10^13 sat), and
 * the caller then stops the ladder there. */
static uint64_t fee_exact(uint64_t *a_hi, uint64_t *a_lo, uint32_t j)
{
    uint64_t hi = *a_hi, lo = *a_lo, q;
    int frac;
    if (j > 0) {
        uint64_t t0 = (lo & 0xFFFFFFFFu) * 3u, t1 = (lo >> 32) * 3u, nlo, carry;
        nlo = (t1 << 32) + t0;
        carry = (t1 >> 32) + (nlo < t0 ? 1u : 0u);
        if (hi > (UINT64_MAX - carry) / 3u) return 0;
        hi = hi * 3u + carry;
        lo = nlo;
        *a_hi = hi;
        *a_lo = lo;
    }
    if (j == 0) {
        if (hi != 0) return 0;
        q = lo;
        frac = 0;
    } else if (j < 64) {
        if ((hi >> j) != 0) return 0;
        q = (lo >> j) | (hi << (64u - j));
        frac = (lo & ((UINT64_C(1) << j) - 1u)) != 0;
    } else if (j < 128) {
        q = j == 64 ? hi : hi >> (j - 64u);
        frac = lo != 0 || (j > 64 && (hi & ((UINT64_C(1) << (j - 64u)) - 1u)) != 0);
    } else {
        return 0;
    }
    if (q >> 63) return 0;
    return q / 1000u + ((q % 1000u != 0 || frac) ? 1u : 0u);
}

/* The fee schedule (channel.h): rung j's fee into fee[j]; the count, top
 * included; 0 when even the top cannot pay the relay floor or the ladder
 * would pass `cap`. */
static uint32_t schedule(uint64_t top, uint64_t vsize, uint64_t *fee, uint32_t cap)
{
    uint64_t step = fee_at(GZ_CH_RELAY_RATE, vsize), f = 0, a_hi = 0, a_lo = GZ_CH_CLAIM_START_RATE * vsize;
    uint32_t k = 0;
    if (top < step || cap == 0) return 0;
    for (;;) {
        uint64_t want = fee_exact(&a_hi, &a_lo, k);
        if (want == 0) break;                          /* past any amount: the top follows */
        if (k > 0 && want < f + step) want = f + step;
        if (want > top || top - want < step) break;   /* within the step of the top: left out */
        if (k + 1u >= cap) return 0;                   /* no room for it and the top */
        fee[k] = f = want;
        k++;
    }
    fee[k] = top;
    return k + 1u;
}

gz_ch_err_t gz_ch_claim_ladder(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c,
                               uint32_t htlc, const uint8_t *payout, size_t payout_len, gz_ch_claim_rung_t *out,
                               uint32_t cap, uint32_t *n)
{
    GZ_AX_LABEL(CLAIM);   /* spec/safety-rule.md 3b: AX family CLAIM, created here */
    static const uint8_t zero64[64], zero32[32];
    gz_ch_script_t other;
    gz_ch_claim_rung_t proto;
    uint8_t other_hash[32], root[32], q[32], rx[32];
    uint64_t fee[GZ_CH_CLAIM_MAX_RUNGS], vsize = 0, top;
    uint32_t i, vout = 0, L, d;
    int parity, found = 0;
    const gz_ch_htlc_t *p;
    gz_ch_err_t e = GZ_CH_E_ARG;
    if (n) *n = 0;
    if (out && cap) memset(out, 0, sizeof *out * cap);
    if (!ctx || !st || !c || !payout || !out || !n || payout_len < 4 || payout_len > GZ_CH_MAX_SCRIPT) return e;
    if (c->side != GZ_CH_SIDE_HOST || htlc >= st->n_htlcs || htlc >= GZ_CH_MAX_HTLC) return e;
    p = &st->htlcs[htlc];
    d = gz_ch_claim_delay(st->claim_delay);
    if (!p->offered_by_host || d == 0 || p->amount <= GZ_CH_CLAIM_KEEP) return e;
    for (i = 0; i < c->tx.n_out; i++)
        if (c->kind[i] == GZ_CH_OUT_HTLC && c->htlc[i] == htlc) {
            vout = i;
            found = 1;
            break;
        }
    if (!found || c->tx.out[vout].value != p->amount + GZ_CH_HTLC_ANCHOR) return e;   /* trimmed, or not this state */
    memset(&proto, 0, sizeof proto);
    proto.htlc = (uint8_t)htlc;
    proto.vout = vout;
    proto.spent = c->tx.out[vout];
    /* the offered-success leaf (the member is Y on the host's commitment: c->remote_htlc) and its sibling */
    if (!gz_ch_script_offered_success(c->remote_htlc, p->payment_hash, &proto.leaf) ||
        !gz_ch_script_offered_timeout(c->local_htlc, c->remote_htlc, &other))
        return e;
    gz_ch_tapleaf(proto.leaf.b, proto.leaf.len, proto.leaf_hash);
    gz_ch_tapleaf(other.b, other.len, other_hash);
    gz_ch_tapbranch(proto.leaf_hash, other_hash, root);
    memcpy(rx, c->revocation + 1, 32);
    if (gz_ch_taproot(ctx, rx, root, q, &parity) != GZ_CH_OK) return GZ_CH_E_KEY;
    if (memcmp(q, proto.spent.script + 2, 32) != 0) return GZ_CH_E_INTERNAL;   /* the output is this tree's */
    proto.control[0] = (uint8_t)(0xc0 | parity);
    memcpy(proto.control + 1, rx, 32);
    memcpy(proto.control + 33, other_hash, 32);
    proto.tx.version = 3;   /* TRUC (D-wayout-14, D-claim1-3) */
    proto.tx.locktime = 0;
    proto.tx.n_in = 1;
    memcpy(proto.tx.in[0].txid, c->txid, 32);
    proto.tx.in[0].vout = vout;
    proto.tx.in[0].sequence = 1;
    proto.tx.n_out = 1;
    proto.tx.out[0].len = (uint8_t)payout_len;
    memcpy(proto.tx.out[0].script, payout, payout_len);
    proto.tx.out[0].value = proto.spent.value;
    /* the signed size: <sig> <secret> <leaf> <control block> */
    proto.tx.in[0].n_wit = 4;
    proto.tx.in[0].wit[0].len = 64;
    memcpy(proto.tx.in[0].wit[0].b, zero64, 64);
    proto.tx.in[0].wit[1].len = 32;
    memcpy(proto.tx.in[0].wit[1].b, zero32, 32);
    proto.tx.in[0].wit[2].len = proto.leaf.len;
    memcpy(proto.tx.in[0].wit[2].b, proto.leaf.b, proto.leaf.len);
    proto.tx.in[0].wit[3].len = 65;
    memcpy(proto.tx.in[0].wit[3].b, proto.control, 65);
    if (gz_ch_tx_vsize(&proto.tx, &vsize) != GZ_CH_OK) return GZ_CH_E_INTERNAL;
    memset(proto.tx.in[0].wit, 0, sizeof proto.tx.in[0].wit);
    proto.tx.in[0].n_wit = 0;
    top = p->amount - GZ_CH_CLAIM_KEEP;
    L = schedule(top, vsize, fee, cap < GZ_CH_CLAIM_MAX_RUNGS ? cap : GZ_CH_CLAIM_MAX_RUNGS);
    if (L == 0) return GZ_CH_E_ARG;
    for (i = 0; i < L; i++) {
        gz_ch_claim_rung_t *r = &out[i];
        *r = proto;
        r->rung = (uint8_t)i;
        r->n_rungs = (uint8_t)L;
        r->lock = gz_ch_claim_lock(i, L, d);
        r->rate = fee[i] * 1000u / vsize;
        r->fee = fee[i];
        r->vsize = vsize;
        r->tx.in[0].sequence = r->lock;
        r->tx.out[0].value = proto.spent.value - fee[i];
        if (gz_ch_tx_txid(&r->tx, r->txid) != GZ_CH_OK ||
            gz_ch_sighash(&r->tx, &r->spent, 0, 0x00, r->leaf_hash, r->sighash) != GZ_CH_OK) {
            e = GZ_CH_E_INTERNAL;
            goto fail;
        }
    }
    *n = L;
    return GZ_CH_OK;
fail:
    memset(out, 0, sizeof *out * cap);
    return e;
}

/* The offered-success leaf's length: OP_SIZE <32> OP_EQUALVERIFY OP_HASH160
 * <20> OP_EQUALVERIFY 0x20 <key> OP_CHECKSIGVERIFY OP_1 OP_CSV. */
#define CLAIM_LEAF_LEN 63u

int gz_ch_claim_ladder_ok(const gz_ch_claim_rung_t *r, uint32_t n, const uint8_t txid[32], uint32_t vout,
                          uint64_t amount, uint32_t claim_delay, const uint8_t *payout, size_t payout_len)
{
    gz_ch_tx_t sized;
    uint64_t in_value, vsize = 0, fee[GZ_CH_CLAIM_MAX_RUNGS];
    uint32_t j;
    if (!r || !txid || !payout || n == 0 || n > GZ_CH_CLAIM_MAX_RUNGS || payout_len < 4 ||
        payout_len > GZ_CH_MAX_SCRIPT || amount <= GZ_CH_CLAIM_KEEP || gz_ch_claim_delay(claim_delay) == 0)
        return 0;
    /* the spent output is the payment and the host's HTLC anchor: never a
     * value the ladder itself states (fix round 1 of #354, review A L-1) */
    in_value = r[0].spent.value;
    if (in_value != amount + GZ_CH_HTLC_ANCHOR) return 0;
    for (j = 0; j < n; j++) {
        const gz_ch_claim_rung_t *x = &r[j];
        if (x->rung != j || x->n_rungs != n || x->tx.version != 3 || x->tx.locktime != 0 || x->tx.n_in != 1 ||
            x->tx.n_out != 1 || x->spent.value != in_value || memcmp(x->tx.in[0].txid, txid, 32) != 0 ||
            x->tx.in[0].vout != vout)
            return 0;
        /* SG-2, exact (critic round, LT-03): each nSequence its schedule,
         * a block count, the top at or before D / 2 (gz_ch_claim_lock) */
        if (x->tx.in[0].sequence != gz_ch_claim_lock(j, n, claim_delay) || x->lock != x->tx.in[0].sequence)
            return 0;
        /* SG-2: only to the member's own payout script */
        if (x->tx.out[0].len != payout_len || memcmp(x->tx.out[0].script, payout, payout_len) != 0) return 0;
    }
    /* the signed size from the transaction itself, never the size a rung
     * states (LT-03): rung 0 with the witness it will carry, <sig> <secret>
     * <leaf> <control block>. Every rung is the same transaction but for its
     * nSequence and output value (checked above), so of the same size. */
    sized = r[0].tx;
    sized.in[0].n_wit = 4;
    sized.in[0].wit[0].len = 64;
    sized.in[0].wit[1].len = 32;
    sized.in[0].wit[2].len = CLAIM_LEAF_LEN;
    sized.in[0].wit[3].len = 65;
    if (gz_ch_tx_vsize(&sized, &vsize) != GZ_CH_OK) return 0;
    /* the fee schedule at that size: the ladder must be it, rung for rung
     * (LT-03), so each fee is f_j, each a replacement of the one below, and
     * the top exactly p - 330 */
    if (schedule(amount - GZ_CH_CLAIM_KEEP, vsize, fee, GZ_CH_CLAIM_MAX_RUNGS) != n) return 0;
    for (j = 0; j < n; j++) {
        const gz_ch_claim_rung_t *x = &r[j];
        /* fee[j] <= p - 330 < in_value: no wrap */
        if (x->tx.out[0].value != in_value - fee[j] || x->fee != fee[j] || x->vsize != vsize) return 0;
    }
    return 1;
}

gz_ch_err_t gz_ch_claim_finalize(const secp256k1_context *ctx, gz_ch_claim_rung_t *r, const uint8_t sig[64],
                                 const uint8_t secret[32])
{
    uint8_t h[32], h160[20];
    secp256k1_xonly_pubkey x;
    gz_ch_in_t *in;
    /* the leaf: OP_SIZE <32> OP_EQUALVERIFY OP_HASH160 <20> OP_EQUALVERIFY (bytes 0 to 26), then 0x20 <key> */
    if (!ctx || !r || !sig || !secret || r->leaf.len < 60) return GZ_CH_E_ARG;
    gz_ch_sha256(secret, 32, h);
    gz_ch_ripemd160(h, 32, h160);
    if (memcmp(r->leaf.b + 6, h160, 20) != 0) return GZ_CH_E_ARG;   /* the leaf's hash lock */
    if (r->leaf.b[27] != 0x20 || !secp256k1_xonly_pubkey_parse(ctx, &x, r->leaf.b + 28) ||
        !secp256k1_schnorrsig_verify(ctx, sig, r->sighash, 32, &x))
        return GZ_CH_E_SIG;
    in = &r->tx.in[0];
    in->n_wit = 4;
    in->wit[0].len = 64;
    memcpy(in->wit[0].b, sig, 64);
    in->wit[1].len = 32;
    memcpy(in->wit[1].b, secret, 32);
    in->wit[2].len = r->leaf.len;
    memcpy(in->wit[2].b, r->leaf.b, r->leaf.len);
    in->wit[3].len = 65;
    memcpy(in->wit[3].b, r->control, 65);
    return GZ_CH_OK;
}

/* J-1 (spec/journal.md 9.2a): rung `j` alone of the ladder gz_ch_claim_ladder
 * builds from the same arguments, the same bytes, and the ladder's length in
 * `n`: for a holder that checks a journaled ladder rung by rung without room
 * for all of them (the node's replay: one rung's 3 KB, not 80 rungs' 240 KB).
 * Refused (GZ_CH_E_ARG) as gz_ch_claim_ladder refuses, and for `j` at or past
 * the length; `out` is zeroed on a refusal. The same construction as
 * gz_ch_claim_ladder's, step for step (test_channel_j1 compares every rung of
 * both); the two become one builder once the labelled-exceptions change to
 * gz_ch_claim_ladder (#382) has merged. */
gz_ch_err_t gz_ch_claim_rung(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c,
                             uint32_t htlc, const uint8_t *payout, size_t payout_len, uint32_t j,
                             gz_ch_claim_rung_t *out, uint32_t *n)
{
    static const uint8_t zero64[64], zero32[32];
    gz_ch_script_t other;
    gz_ch_claim_rung_t proto;
    uint8_t other_hash[32], root[32], q[32], rx[32];
    uint64_t fee[GZ_CH_CLAIM_MAX_RUNGS], vsize = 0, top;
    uint32_t i, vout = 0, L, d;
    int parity, found = 0;
    const gz_ch_htlc_t *p;
    gz_ch_err_t e = GZ_CH_E_ARG;
    if (n) *n = 0;
    if (out) memset(out, 0, sizeof *out);
    if (!ctx || !st || !c || !payout || !out || !n || payout_len < 4 || payout_len > GZ_CH_MAX_SCRIPT) return e;
    if (c->side != GZ_CH_SIDE_HOST || htlc >= st->n_htlcs || htlc >= GZ_CH_MAX_HTLC) return e;
    p = &st->htlcs[htlc];
    d = gz_ch_claim_delay(st->claim_delay);
    if (d == 0 || !p->offered_by_host || p->amount <= GZ_CH_CLAIM_KEEP) return e;
    for (i = 0; i < c->tx.n_out; i++)
        if (c->kind[i] == GZ_CH_OUT_HTLC && c->htlc[i] == htlc) {
            vout = i;
            found = 1;
            break;
        }
    if (!found || c->tx.out[vout].value != GZ_CH_HTLC_ANCHOR + p->amount) return e;   /* trimmed, or not this state */
    memset(&proto, 0, sizeof proto);
    proto.htlc = (uint8_t)htlc;
    proto.vout = vout;
    proto.spent = c->tx.out[vout];
    /* the offered-success leaf (the member is Y on the host's commitment: c->remote_htlc) and its sibling */
    if (!gz_ch_script_offered_success(c->remote_htlc, p->payment_hash, &proto.leaf) ||
        !gz_ch_script_offered_timeout(c->local_htlc, c->remote_htlc, &other))
        return e;
    gz_ch_tapleaf(proto.leaf.b, proto.leaf.len, proto.leaf_hash);
    gz_ch_tapleaf(other.b, other.len, other_hash);
    gz_ch_tapbranch(proto.leaf_hash, other_hash, root);
    memcpy(rx, c->revocation + 1, 32);
    if (gz_ch_taproot(ctx, rx, root, q, &parity) != GZ_CH_OK) return GZ_CH_E_KEY;
    if (memcmp(q, proto.spent.script + 2, 32) != 0) return GZ_CH_E_INTERNAL;   /* the output is this tree's */
    proto.control[0] = (uint8_t)(0xc0 | parity);
    memcpy(proto.control + 1, rx, 32);
    memcpy(proto.control + 33, other_hash, 32);
    proto.tx.version = 3u;   /* TRUC (D-wayout-14, D-claim1-3) */
    proto.tx.locktime = 0;
    proto.tx.n_in = 1;
    memcpy(proto.tx.in[0].txid, c->txid, 32);
    proto.tx.in[0].vout = vout;
    proto.tx.in[0].sequence = 1;
    proto.tx.n_out = 1;
    proto.tx.out[0].len = (uint8_t)payout_len;
    memcpy(proto.tx.out[0].script, payout, payout_len);
    proto.tx.out[0].value = proto.spent.value;
    /* the signed size: <sig> <secret> <leaf> <control block> */
    proto.tx.in[0].n_wit = 4;
    proto.tx.in[0].wit[0].len = 64;
    memcpy(proto.tx.in[0].wit[0].b, zero64, 64);
    proto.tx.in[0].wit[1].len = 32;
    memcpy(proto.tx.in[0].wit[1].b, zero32, 32);
    proto.tx.in[0].wit[2].len = proto.leaf.len;
    memcpy(proto.tx.in[0].wit[2].b, proto.leaf.b, proto.leaf.len);
    proto.tx.in[0].wit[3].len = 65;
    memcpy(proto.tx.in[0].wit[3].b, proto.control, 65);
    if (gz_ch_tx_vsize(&proto.tx, &vsize) != GZ_CH_OK) return GZ_CH_E_INTERNAL;
    memset(proto.tx.in[0].wit, 0, sizeof proto.tx.in[0].wit);
    proto.tx.in[0].n_wit = 0;
    top = p->amount - (uint64_t)GZ_CH_CLAIM_KEEP;
    L = schedule(top, vsize, fee, GZ_CH_CLAIM_MAX_RUNGS);
    if (L == 0 || j >= L) return GZ_CH_E_ARG;
    i = j;
    {
        gz_ch_claim_rung_t *r = out;
        *r = proto;
        r->rung = (uint8_t)i;
        r->n_rungs = (uint8_t)L;
        r->lock = gz_ch_claim_lock(i, L, d);
        r->rate = fee[i] * 1000u / vsize;
        r->fee = fee[i];
        r->vsize = vsize;
        r->tx.in[0].sequence = r->lock;
        r->tx.out[0].value = proto.spent.value - fee[i];
        if (gz_ch_tx_txid(&r->tx, r->txid) != GZ_CH_OK ||
            gz_ch_sighash(&r->tx, &r->spent, 0, 0x00, r->leaf_hash, r->sighash) != GZ_CH_OK) {
            e = GZ_CH_E_INTERNAL;
            goto fail;
        }
    }
    *n = L;
    return GZ_CH_OK;
fail:
    memset(out, 0, sizeof *out);
    return e;
}

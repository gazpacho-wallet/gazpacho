/* The member's penalties against a revoked host commitment (spec/channel.md
 * 10.3, 10.3a; SL2-B6b, SL2-B6c): the ladder profile, four rungs on the
 * to_local and second-stage penalties and one on each payment output's,
 * built from public data only; the signer signs them
 * (gz_sg_ch_penalties). Built on tentative owner decisions (2026-12-07);
 * to be compared with the owner's final answers. */
#include "gazpacho/autospend.h"
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

static uint64_t fee_at(uint64_t rate, uint64_t vsize)
{
    return (rate * vsize + 999) / 1000;
}

uint32_t gz_ch_ladder_L(uint32_t W)
{
    uint32_t L;
    if (W <= GZ_CH_LADDER_BAM + GZ_CH_LADDER_RUSH) return 0;
    L = W - GZ_CH_LADDER_BAM - GZ_CH_LADDER_RUSH;
    /* every lock after rung 0 at least 1 and rising; BIP 68 holds 16 bits */
    if (L < GZ_CH_LADDER_RUNGS - 1u || L > 0xFFFFu) return 0;
    return L;
}

/* Rung `k` of a ladder of `kept` rungs, the template `p` (target, spent
 * output, leaf) filled in: its input, its lock, its output script and the
 * size it has signed (a 64-byte signature, and for the script path the leaf
 * and the control block). The caller sets the fee and the value. */
static gz_ch_err_t rung(gz_ch_penalty_t *p, const uint8_t prev_txid[32], uint32_t vout, const uint8_t *payout,
                        size_t payout_len, uint32_t k, uint32_t kept, uint32_t L, int to_local)
{
    gz_ch_err_t e;
    p->tx.version = 3;
    p->tx.locktime = 0;
    p->tx.n_in = 1;
    memcpy(p->tx.in[0].txid, prev_txid, 32);
    p->tx.in[0].vout = vout;
    p->rung = (uint8_t)k;
    p->n_rungs = (uint8_t)kept;
    /* exit.md 5.4: rung 0 has no relative lock; rung k waits floor(k L / (R' - 1)) blocks */
    p->lock = k == 0 ? 0u : (uint32_t)((uint64_t)k * L / (kept - 1u));
    p->tx.in[0].sequence = k == 0 ? 0xFFFFFFFFu : p->lock;
    p->tx.n_out = 1;
    p->tx.out[0].len = (uint8_t)payout_len;
    memcpy(p->tx.out[0].script, payout, payout_len);
    p->tx.in[0].n_wit = to_local ? 3 : 1;
    p->tx.in[0].wit[0].len = 64;
    if (to_local) {
        p->tx.in[0].wit[1].len = p->leaf.len;
        p->tx.in[0].wit[2].len = 65;
    }
    e = gz_ch_tx_vsize(&p->tx, &p->vsize);
    memset(p->tx.in[0].wit, 0, sizeof p->tx.in[0].wit);
    p->tx.in[0].n_wit = 0;
    return e;
}

/* The ladder against one output: the rates of the profile (rung 0 at
 * `rate0`), up to `max_rungs` of them. A rung whose fee would exceed half
 * the swept value or leave less than 330 sat is dropped, with every rung
 * above it (each costs more); the locks are spread over the rungs kept
 * (4.6). The to_local's rung 0 is never dropped (10.3a): it pays at most
 * half its value and leaves at least 330 sat. Writes *n rungs at out. */
static gz_ch_err_t ladder(const gz_ch_penalty_t *tmpl, const uint8_t prev_txid[32], uint32_t vout,
                          const uint8_t *payout, size_t payout_len, uint64_t rate0, uint32_t max_rungs, uint32_t L,
                          int to_local, gz_ch_penalty_t *out, uint32_t *n)
{
    static const uint64_t rates[GZ_CH_LADDER_RUNGS] = GZ_CH_LADDER_RATES_INIT;
    uint64_t v = tmpl->spent.value, half = tmpl->spent.value / 2u, fee[GZ_CH_LADDER_RUNGS];
    uint32_t k, kept = 0;
    gz_ch_err_t e;
    *n = 0;
    if (v < GZ_CH_DUST) return GZ_CH_E_ARG;
    for (k = 0; k < max_rungs; k++) {
        out[k] = *tmpl;
        /* the size does not depend on the lock or the fee: size it once per rung */
        e = rung(&out[k], prev_txid, vout, payout, payout_len, 0, 1, L, to_local);
        if (e != GZ_CH_OK) return e;
        fee[k] = fee_at(k == 0 ? rate0 : rates[k], out[k].vsize);
        if (fee[k] > half || v - fee[k] < GZ_CH_DUST) break;   /* CH-25 (ii): never above half the value */
        kept++;
    }
    if (kept == 0) {
        /* a payment output never gets here (htlc_min = 2F at least, 10.3a);
         * the to_local's rung 0 pays what it may: half, leaving 330 */
        if (!to_local) return GZ_CH_E_ARG;
        fee[0] = half < v - GZ_CH_DUST ? half : v - GZ_CH_DUST;
        /* below the relay floor it could never be sent; no state that passes
         * the host's floor on both commitments (7.1, L10) gets here */
        if (fee[0] < fee_at(GZ_CH_RELAY_RATE, out[0].vsize)) return GZ_CH_E_ARG;
        kept = 1;
    }
    for (k = 0; k < kept; k++) {
        gz_ch_penalty_t *p = &out[k];
        e = rung(p, prev_txid, vout, payout, payout_len, k, kept, L, to_local);
        if (e != GZ_CH_OK) return e;
        p->rate = k == 0 ? rate0 : rates[k];
        p->fee = fee[k];
        p->tx.out[0].value = v - fee[k];
        if (gz_ch_tx_txid(&p->tx, p->txid) != GZ_CH_OK) return GZ_CH_E_INTERNAL;
        e = gz_ch_sighash(&p->tx, &p->spent, 0, 0x00, to_local ? p->leaf_hash : NULL, p->sighash);
        if (e != GZ_CH_OK) return e;
    }
    for (k = kept; k < max_rungs; k++) memset(&out[k], 0, sizeof out[k]);
    *n = kept;
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_penalties(const secp256k1_context *ctx, const gz_ch_state_t *st, const uint8_t *payout,
                            size_t payout_len, gz_ch_penalty_t *out, uint32_t cap, uint32_t *n,
                            gz_ch_penalty_scratch_t *sc)
{
    GZ_AX_LABEL(PENALTY);   /* spec/safety-rule.md 3b: AX family PENALTY, created here */
    gz_ch_script_t delay;
    gz_ch_penalty_t t;
    uint8_t delay_hash[32];
    uint64_t rate;
    uint32_t i, k = 0, nh = 0, got, L, n_local = 0;
    gz_ch_err_t e = GZ_CH_E_ARG;
    if (n) *n = 0;
    if (out && cap) memset(out, 0, sizeof *out * cap);
    if (!ctx || !st || !payout || !out || !n || !sc || payout_len < 4 || payout_len > GZ_CH_MAX_SCRIPT) return GZ_CH_E_ARG;
    if (cap < GZ_CH_MAX_PENALTY) return GZ_CH_E_ARG;
    /* 10.3a: rung 0 at penalty_rate, the profile's htlc_protect_rate (the
     * opening's terms, 8.3). Rule 22 off: rung 0 at r_min, 0.1 sat/vB */
    e = GZ_CH_E_PROFILE;
    if (GZ_CH_RULE(GZ_CH_RULE_PENALTY_RATE) && st->penalty_rate != GZ_CH_PROTECT_RATE) goto fail;
    rate = GZ_CH_RULE(GZ_CH_RULE_PENALTY_RATE) ? st->penalty_rate : GZ_CH_RELAY_RATE;
    if ((L = gz_ch_ladder_L(st->W)) == 0) goto fail;
    e = gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &sc->c);
    if (e != GZ_CH_OK) goto fail;
    e = gz_ch_build_htlc_txs(ctx, st, &sc->c, sc->h, GZ_CH_MAX_HTLC, &nh);
    if (e != GZ_CH_OK) goto fail;
    e = GZ_CH_E_PROFILE;
    if (nh > GZ_CH_MAX_PENDING) goto fail;   /* 7.5: 4 each way; the blob's size counts no more (11.2) */
    /* target 0: to_local by its revoke leaf */
    for (i = 0; i < sc->c.tx.n_out; i++) {
        uint8_t q[32];
        int parity;
        if (sc->c.kind[i] != GZ_CH_OUT_TO_LOCAL) continue;
        e = GZ_CH_E_INTERNAL;
        if (n_local++) goto fail;
        memset(&t, 0, sizeof t);
        t.target = 0;
        t.spent = sc->c.tx.out[i];
        if (!gz_ch_script_delay(sc->c.delayed, sc->c.delay, &delay) ||
            !gz_ch_script_revoke(sc->c.delayed, sc->c.revocation, &t.leaf))
            goto fail;
        gz_ch_tapleaf(delay.b, delay.len, delay_hash);
        gz_ch_tapleaf(t.leaf.b, t.leaf.len, t.leaf_hash);
        gz_ch_tapbranch(delay_hash, t.leaf_hash, t.root);
        e = gz_ch_taproot(ctx, gz_ch_nums_x(), t.root, q, &parity);
        if (e != GZ_CH_OK) goto fail;
        e = GZ_CH_E_INTERNAL;
        if (memcmp(q, sc->c.tx.out[i].script + 2, 32) != 0) goto fail;
        t.control[0] = (uint8_t)(0xc0 | parity);
        memcpy(t.control + 1, gz_ch_nums_x(), 32);
        memcpy(t.control + 33, delay_hash, 32);
        e = ladder(&t, sc->c.txid, i, payout, payout_len, rate, GZ_CH_LADDER_RUNGS, L, 1, &out[k], &got);
        if (e != GZ_CH_OK) goto fail;
        k += got;
    }
    e = GZ_CH_E_INTERNAL;
    if (n_local != 1) goto fail;   /* the host's commitment always has its to_local (7.1) */
    /* target 1: each payment output, key path under the revocation key
     * tweaked by its two-leaf tree, one rung (best effort, exit.md P5);
     * target 2: output 0 of its HTLC transaction (txid fixed, CH-OP-2
     * option C), tweaked by the delay leaf, the full ladder (the guarantee) */
    if (!gz_ch_script_delay(sc->c.delayed, sc->c.delay, &delay)) goto fail;
    gz_ch_tapleaf(delay.b, delay.len, delay_hash);
    for (i = 0; i < nh; i++) {
        memset(&t, 0, sizeof t);
        t.target = 1;
        t.htlc = sc->h[i].htlc;
        t.has_root = 1;
        t.spent = sc->h[i].spent;
        gz_ch_tapbranch(sc->h[i].leaf_hash, sc->h[i].control + 33, t.root);   /* sorted, as BIP 341 */
        e = ladder(&t, sc->c.txid, sc->h[i].vout, payout, payout_len, rate, GZ_CH_LADDER_T1_RUNGS, L, 0, &out[k], &got);
        if (e != GZ_CH_OK) goto fail;
        k += got;
        memset(&t, 0, sizeof t);
        t.target = 2;
        t.htlc = sc->h[i].htlc;
        t.has_root = 1;
        t.spent = sc->h[i].tx.out[0];
        memcpy(t.root, delay_hash, 32);
        e = ladder(&t, sc->h[i].txid, 0, payout, payout_len, rate, GZ_CH_LADDER_RUNGS, L, 0, &out[k], &got);
        if (e != GZ_CH_OK) goto fail;
        k += got;
    }
    for (i = 0; i < k; i++) memcpy(out[i].revocation, sc->c.revocation, 33);
    *n = k;
    memset(&sc->c, 0, sizeof sc->c);
    memset(sc->h, 0, sizeof sc->h);
    return GZ_CH_OK;
fail:
    memset(&sc->c, 0, sizeof sc->c);
    memset(sc->h, 0, sizeof sc->h);
    memset(out, 0, sizeof *out * cap);
    return e == GZ_CH_OK ? GZ_CH_E_INTERNAL : e;
}

/* The largest signed size of a rung: target 0 by the script path (the
 * 68-byte revoke leaf, the 65-byte control block), a key-path rung for
 * targets 1 and 2; one 34-byte output (GZ_CH_MAX_SCRIPT), a lock. */
static uint32_t rung_bytes(int to_local)
{
    gz_ch_tx_t tx;
    size_t len = 0;
    uint8_t buf[GZ_CH_PENALTY_RAW];
    memset(&tx, 0, sizeof tx);
    tx.version = 3;
    tx.n_in = 1;
    tx.in[0].sequence = 1;
    tx.in[0].n_wit = to_local ? 3 : 1;
    tx.in[0].wit[0].len = 64;
    if (to_local) {
        tx.in[0].wit[1].len = 68;
        tx.in[0].wit[2].len = 65;
    }
    tx.n_out = 1;
    tx.out[0].value = 1;
    tx.out[0].len = GZ_CH_MAX_SCRIPT;
    if (gz_ch_tx_serialize(&tx, 1, buf, sizeof buf, &len) != GZ_CH_OK) return 0;
    return (uint32_t)len;
}

uint32_t gz_ch_state_blob_size(void)
{
    /* watchtower.md 2.2: 5 bytes of kind and length per record, a 7-byte
     * header body, 38 bytes of ladder body before its rungs, 4 per rung */
    uint64_t v0 = rung_bytes(1), v1 = rung_bytes(0), raw;
    if (v0 == 0 || v1 == 0) return 0;
    raw = 12u + (43u + GZ_CH_LADDER_RUNGS * (4u + v0)) +
          (uint64_t)GZ_CH_MAX_PENDING * ((43u + GZ_CH_LADDER_T1_RUNGS * (4u + v1)) + (43u + GZ_CH_LADDER_RUNGS * (4u + v1)));
    return (uint32_t)((raw + 1023u) / 1024u * 1024u);
}

/* The input's nSequence of a one-input segwit transaction (version 4,
 * marker and flag 2, one input 1, outpoint 36, empty scriptSig 1). */
static int seq_of(const gz_ch_penalty_signed_t *p, uint32_t *seq)
{
    const uint8_t *b = p->raw;
    if (p->len < 48 || p->len > GZ_CH_PENALTY_RAW || b[4] != 0 || b[5] != 1 || b[6] != 1 || b[43] != 0) return 0;
    *seq = (uint32_t)b[44] | (uint32_t)b[45] << 8 | (uint32_t)b[46] << 16 | (uint32_t)b[47] << 24;
    return 1;
}

int gz_ch_ladders_ok(const gz_ch_penalty_signed_t *pen, uint32_t count)
{
    uint32_t i = 0, n_pay = 0;
    uint8_t seen[256];
    if (!pen || count == 0 || count > GZ_CH_MAX_PENALTY || pen[0].target != 0) return 0;
    memset(seen, 0, sizeof seen);
    while (i < count) {
        const gz_ch_penalty_signed_t *a = &pen[i];
        uint32_t j, max = a->target == 1 ? GZ_CH_LADDER_T1_RUNGS : GZ_CH_LADDER_RUNGS, prev_lock = 0;
        /* the order: target 0 once, then 1 and 2 by payment */
        if (a->target > 2 || (i > 0 && a->target == 0)) return 0;
        if (a->target == 1) {
            if (seen[a->htlc] || ++n_pay > GZ_CH_MAX_PENDING) return 0;
            seen[a->htlc] = 1;
        }
        if (a->target == 2 && (i == 0 || pen[i - 1].target != 1 || pen[i - 1].htlc != a->htlc)) return 0;
        if (a->target != 2 && memcmp(a->prev_txid, pen[0].prev_txid, 32) != 0) return 0;
        for (j = 0; i + j < count && j <= max; j++) {
            const gz_ch_penalty_signed_t *p = &pen[i + j];
            uint32_t seq;
            if (p->target != a->target || p->htlc != a->htlc) break;
            if (j == max) return 0;   /* more rungs than the profile */
            if (p->prev_vout != a->prev_vout || memcmp(p->prev_txid, a->prev_txid, 32) != 0 ||
                p->in_value != a->in_value || p->in_value != p->out_value + p->fee || !seq_of(p, &seq))
                return 0;
            if (j == 0 && seq != 0xFFFFFFFFu) return 0;
            if (j > 0) {
                const gz_ch_penalty_signed_t *q = &pen[i + j - 1];
                /* a block lock above the rung below's; a higher fee at a higher rate */
                if (seq > 0xFFFFu || seq <= prev_lock) return 0;
                if (p->fee <= q->fee || p->fee * q->vsize <= q->fee * p->vsize) return 0;
                prev_lock = seq;
            }
            /* CH-25 (ii): never above half the value; the to_local's rung 0 leaves 330 */
            if (p->fee > p->in_value / 2u || p->out_value < GZ_CH_DUST) return 0;
            /* and never below the relay floor: such a rung could not be sent */
            if (p->fee < fee_at(GZ_CH_RELAY_RATE, p->vsize)) return 0;
        }
        i += j;
    }
    return 1;
}

gz_ch_err_t gz_ch_penalty_finalize(gz_ch_penalty_t *p, const uint8_t sig[64])
{
    gz_ch_in_t *in;
    if (!p || !sig) return GZ_CH_E_ARG;
    in = &p->tx.in[0];
    memset(in->wit, 0, sizeof in->wit);
    in->n_wit = 1;
    in->wit[0].len = 64;
    memcpy(in->wit[0].b, sig, 64);
    if (p->target == 0) {
        in->n_wit = 3;
        in->wit[1].len = p->leaf.len;
        memcpy(in->wit[1].b, p->leaf.b, p->leaf.len);
        in->wit[2].len = 65;
        memcpy(in->wit[2].b, p->control, 65);
    }
    return GZ_CH_OK;
}

/* A signed penalty spends its output: the key path's signature verifies
 * under the spent output's key; the script path's control block commits
 * the leaf to the spent output's key and the signature verifies under the
 * leaf's key (the revocation key). */
gz_ch_err_t gz_ch_penalty_verify(const secp256k1_context *ctx, const gz_ch_penalty_t *p)
{
    secp256k1_xonly_pubkey q;
    const gz_ch_in_t *in;
    if (!ctx || !p) return GZ_CH_E_ARG;
    in = &p->tx.in[0];
    if (p->spent.len != 34 || p->spent.script[0] != 0x51 || p->spent.script[1] != 0x20) return GZ_CH_E_SIG;
    if (p->target == 0) {
        uint8_t leaf_hash[32], other[32], root[32], out_x[32];
        int parity;
        if (in->n_wit != 3 || in->wit[0].len != 64 || in->wit[2].len != 65 || in->wit[1].len < 34) return GZ_CH_E_SIG;
        gz_ch_tapleaf(in->wit[1].b, in->wit[1].len, leaf_hash);
        memcpy(other, in->wit[2].b + 33, 32);
        gz_ch_tapbranch(leaf_hash, other, root);
        if (gz_ch_taproot(ctx, in->wit[2].b + 1, root, out_x, &parity) != GZ_CH_OK ||
            memcmp(out_x, p->spent.script + 2, 32) != 0 || (in->wit[2].b[0] & 1) != parity)
            return GZ_CH_E_SIG;
        /* the revoke leaf: <delayed> OP_DROP <revocation> OP_CHECKSIG */
        if (in->wit[1].len != 68 || in->wit[1].b[0] != 0x20 || in->wit[1].b[33] != 0x75 || in->wit[1].b[34] != 0x20 ||
            in->wit[1].b[67] != 0xac)
            return GZ_CH_E_SIG;
        if (!secp256k1_xonly_pubkey_parse(ctx, &q, in->wit[1].b + 35)) return GZ_CH_E_SIG;
    } else {
        if (in->n_wit != 1 || in->wit[0].len != 64) return GZ_CH_E_SIG;
        if (!secp256k1_xonly_pubkey_parse(ctx, &q, p->spent.script + 2)) return GZ_CH_E_SIG;
    }
    {
        uint8_t h[32];
        if (gz_ch_sighash(&p->tx, &p->spent, 0, 0x00, p->target == 0 ? p->leaf_hash : NULL, h) != GZ_CH_OK)
            return GZ_CH_E_SIG;
        if (!secp256k1_schnorrsig_verify(ctx, in->wit[0].b, h, 32, &q)) return GZ_CH_E_SIG;
    }
    return GZ_CH_OK;
}

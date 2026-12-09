/* The member's penalties against a revoked host commitment (spec/channel.md
 * 10.3, 10.3a; SL2-B6b): the Slice 2 profile, one rung per penalty at
 * penalty_rate, built from public data only; the signer signs them
 * (gz_sg_ch_penalties). Built on tentative owner decisions (2026-12-07);
 * to be compared with the owner's final answers. */
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

static uint64_t fee_at(uint64_t rate, uint64_t vsize)
{
    return (rate * vsize + 999) / 1000;
}

/* One input, one output to the payout script; the witness sized as signed
 * (a 64-byte signature, and for the script path the leaf and the control
 * block), the fee from that size. */
static gz_ch_err_t one(gz_ch_penalty_t *p, const uint8_t prev_txid[32], uint32_t vout, const gz_ch_out_t *spent,
                       const uint8_t *payout, size_t payout_len, uint64_t rate, int to_local)
{
    gz_ch_err_t e;
    uint64_t fee;
    p->spent = *spent;
    p->tx.version = 3;
    p->tx.locktime = 0;
    p->tx.n_in = 1;
    memcpy(p->tx.in[0].txid, prev_txid, 32);
    p->tx.in[0].vout = vout;
    p->tx.in[0].sequence = 0xFFFFFFFFu;   /* a one-rung ladder has no relative lock (exit.md 5.4) */
    p->tx.n_out = 1;
    p->tx.out[0].len = (uint8_t)payout_len;
    memcpy(p->tx.out[0].script, payout, payout_len);
    /* size it signed */
    p->tx.in[0].n_wit = to_local ? 3 : 1;
    p->tx.in[0].wit[0].len = 64;
    if (to_local) {
        p->tx.in[0].wit[1].len = p->leaf.len;
        p->tx.in[0].wit[2].len = 65;
    }
    e = gz_ch_tx_vsize(&p->tx, &p->vsize);
    memset(p->tx.in[0].wit, 0, sizeof p->tx.in[0].wit);
    p->tx.in[0].n_wit = 0;
    if (e != GZ_CH_OK) return e;
    fee = fee_at(rate, p->vsize);
    if (spent->value < fee + GZ_CH_DUST) {
        /* 10.3a: the target-0 rung is never dropped; below F + 330 it pays
         * all but 330 sat as its fee. A payment output never gets here
         * (htlc_min, 10.3a) */
        if (!to_local || spent->value < GZ_CH_DUST) return GZ_CH_E_ARG;
        fee = spent->value - GZ_CH_DUST;
    }
    p->fee = fee;
    p->tx.out[0].value = spent->value - fee;
    if (gz_ch_tx_txid(&p->tx, p->txid) != GZ_CH_OK) return GZ_CH_E_INTERNAL;
    return gz_ch_sighash(&p->tx, &p->spent, 0, 0x00, to_local ? p->leaf_hash : NULL, p->sighash);
}

gz_ch_err_t gz_ch_penalties(const secp256k1_context *ctx, const gz_ch_state_t *st, const uint8_t *payout,
                            size_t payout_len, gz_ch_penalty_t *out, uint32_t cap, uint32_t *n,
                            gz_ch_penalty_scratch_t *sc)
{
    gz_ch_script_t delay;
    uint8_t delay_hash[32];
    uint64_t rate;
    uint32_t i, k = 0, nh = 0;
    gz_ch_err_t e = GZ_CH_E_ARG;
    if (n) *n = 0;
    if (out && cap) memset(out, 0, sizeof *out * cap);
    if (!ctx || !st || !payout || !out || !n || !sc || payout_len < 4 || payout_len > GZ_CH_MAX_SCRIPT) return GZ_CH_E_ARG;
    /* 10.3a: one rung at penalty_rate, never below htlc_protect_rate (the
     * commitment builder refuses a profile outside it). Rule 22 off: the
     * rung at r_min, 0.1 sat/vB */
    rate = GZ_CH_RULE(GZ_CH_RULE_PENALTY_RATE) ? st->penalty_rate : 100;
    e = gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &sc->c);
    if (e != GZ_CH_OK) goto fail;
    e = gz_ch_build_htlc_txs(ctx, st, &sc->c, sc->h, GZ_CH_MAX_HTLC, &nh);
    if (e != GZ_CH_OK) goto fail;
    e = GZ_CH_E_ARG;
    if (cap < 1 + 2 * nh) goto fail;
    /* target 0: to_local by its revoke leaf */
    for (i = 0; i < sc->c.tx.n_out; i++) {
        gz_ch_penalty_t *p;
        uint8_t q[32];
        int parity;
        if (sc->c.kind[i] != GZ_CH_OUT_TO_LOCAL) continue;
        p = &out[k];
        p->target = 0;
        if (!gz_ch_script_delay(sc->c.delayed, sc->c.delay, &delay) ||
            !gz_ch_script_revoke(sc->c.delayed, sc->c.revocation, &p->leaf))
            goto fail;
        gz_ch_tapleaf(delay.b, delay.len, delay_hash);
        gz_ch_tapleaf(p->leaf.b, p->leaf.len, p->leaf_hash);
        gz_ch_tapbranch(delay_hash, p->leaf_hash, p->root);
        e = gz_ch_taproot(ctx, gz_ch_nums_x(), p->root, q, &parity);
        if (e != GZ_CH_OK) goto fail;
        e = GZ_CH_E_INTERNAL;
        if (memcmp(q, sc->c.tx.out[i].script + 2, 32) != 0) goto fail;
        p->control[0] = (uint8_t)(0xc0 | parity);
        memcpy(p->control + 1, gz_ch_nums_x(), 32);
        memcpy(p->control + 33, delay_hash, 32);
        e = one(p, sc->c.txid, i, &sc->c.tx.out[i], payout, payout_len, rate, 1);
        if (e != GZ_CH_OK) goto fail;
        k++;
    }
    e = GZ_CH_E_INTERNAL;
    if (k != 1) goto fail;   /* the host's commitment always has its to_local (7.1) */
    /* target 1: each payment output, key path under the revocation key
     * tweaked by its two-leaf tree; target 2: output 0 of its HTLC
     * transaction (txid fixed, CH-OP-2 option C), tweaked by the delay leaf */
    if (!gz_ch_script_delay(sc->c.delayed, sc->c.delay, &delay)) goto fail;
    gz_ch_tapleaf(delay.b, delay.len, delay_hash);
    for (i = 0; i < nh; i++) {
        gz_ch_penalty_t *p1 = &out[k], *p2 = &out[k + 1];
        p1->target = 1;
        p1->htlc = sc->h[i].htlc;
        p1->has_root = 1;
        gz_ch_tapbranch(sc->h[i].leaf_hash, sc->h[i].control + 33, p1->root);   /* sorted, as BIP 341 */
        e = one(p1, sc->c.txid, sc->h[i].vout, &sc->h[i].spent, payout, payout_len, rate, 0);
        if (e != GZ_CH_OK) goto fail;
        p2->target = 2;
        p2->htlc = sc->h[i].htlc;
        p2->has_root = 1;
        memcpy(p2->root, delay_hash, 32);
        e = one(p2, sc->h[i].txid, 0, &sc->h[i].tx.out[0], payout, payout_len, rate, 0);
        if (e != GZ_CH_OK) goto fail;
        k += 2;
    }
    memcpy(out[0].revocation, sc->c.revocation, 33);
    for (i = 1; i < k; i++) memcpy(out[i].revocation, sc->c.revocation, 33);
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

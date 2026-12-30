/* The HTLC transactions (spec/channel.md 5; SL2-B1b): one per payment output
 * per commitment number, both sides' signatures under SIGHASH_ALL, zero fee,
 * a 330-sat anchor keyed to the broadcaster. Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/autospend.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

#define SIGHASH_ALL 0x01u

uint32_t gz_ch_claim_delay(uint32_t claim_delay)
{
    if (claim_delay == 0) return GZ_CH_CLAIM_DELAY_DEFAULT;
    if (claim_delay < GZ_CH_CLAIM_DELAY_MIN || claim_delay > GZ_CH_CLAIM_DELAY_MAX) return 0;
    return claim_delay;
}

gz_ch_err_t gz_ch_build_htlc_txs(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c,
                                 gz_ch_htlc_tx_t *out, uint32_t cap, uint32_t *n)
{
    /* spec/safety-rule.md 3b.1: on the host's commitment these are AX-17's, the host's copies the member signs
     * (gz_sg_ch_sign_other admits the family); on the member's own, only the member holds them (not automatic) */
    GZ_AX_LABEL(HOST_HTLC);
    const gz_ch_basepoints_t *X;
    gz_ch_script_t delay, other;
    uint8_t second[34], anchor[34], leaf[32], other_hash[32], root[32], rx[32];
    uint32_t i, k = 0;
    int parity;
    gz_ch_err_t e = GZ_CH_E_KEY;
    if (n) *n = 0;
    if (out && cap) memset(out, 0, sizeof *out * cap);
    if (!ctx || !st || !c || !out || !n || c->tx.n_out == 0 || c->n_untrimmed > cap) return GZ_CH_E_ARG;
    if (c->side != GZ_CH_SIDE_HOST && c->side != GZ_CH_SIDE_MEMBER) return GZ_CH_E_ARG;
    X = c->side == GZ_CH_SIDE_HOST ? &st->host : &st->member;
    memcpy(rx, c->revocation + 1, 32);
    /* the second-stage output (5.1): revocation key inside, one delay leaf */
    if (!gz_ch_script_delay(c->delayed, c->delay, &delay)) goto fail;
    gz_ch_tapleaf(delay.b, delay.len, leaf);
    second[0] = 0x51;
    second[1] = 0x20;
    if (gz_ch_taproot(ctx, rx, leaf, second + 2, NULL) != GZ_CH_OK) goto fail;
    /* the broadcaster's anchor (5.3): A_m on the member's, A_h on the host's */
    if (gz_ch_bip86_script(ctx, X->anchor, anchor) != GZ_CH_OK) goto fail;
    for (i = 0; i < c->tx.n_out; i++) {
        gz_ch_htlc_tx_t *h;
        const gz_ch_htlc_t *p;
        int offered_by_x;
        if (c->kind[i] != GZ_CH_OUT_HTLC) continue;
        if (c->htlc[i] >= st->n_htlcs || k >= c->n_untrimmed) {
            e = GZ_CH_E_ARG;
            goto fail;
        }
        h = &out[k];
        p = &st->htlcs[c->htlc[i]];
        if (c->tx.out[i].value != p->amount + GZ_CH_HTLC_ANCHOR) {   /* `c` is not this state's */
            e = GZ_CH_E_ARG;
            goto fail;
        }
        offered_by_x = p->offered_by_host == (c->side == GZ_CH_SIDE_HOST);
        h->vout = i;
        h->htlc = c->htlc[i];
        h->is_success = (uint8_t)!offered_by_x;
        h->spent = c->tx.out[i];
        if (offered_by_x) {
            if (!gz_ch_script_offered_timeout(c->local_htlc, c->remote_htlc, &h->leaf) ||
                !gz_ch_script_offered_success(c->remote_htlc, p->payment_hash, &other))
                goto fail;
        } else {
            if (!gz_ch_script_received_success(c->local_htlc, c->remote_htlc, p->payment_hash, &h->leaf) ||
                !gz_ch_script_received_timeout(c->remote_htlc, p->cltv_expiry, &other))
                goto fail;
        }
        gz_ch_tapleaf(h->leaf.b, h->leaf.len, h->leaf_hash);
        gz_ch_tapleaf(other.b, other.len, other_hash);
        gz_ch_tapbranch(h->leaf_hash, other_hash, root);
        {
            uint8_t q[32];
            if (gz_ch_taproot(ctx, rx, root, q, &parity) != GZ_CH_OK) goto fail;
            if (memcmp(q, h->spent.script + 2, 32) != 0) {   /* the commitment's output is this tree's */
                e = GZ_CH_E_INTERNAL;
                goto fail;
            }
        }
        h->control[0] = (uint8_t)(0xc0 | parity);
        memcpy(h->control + 1, rx, 32);
        memcpy(h->control + 33, other_hash, 32);
        h->tx.version = 3;
        h->tx.locktime = offered_by_x ? p->cltv_expiry : 0;
        h->tx.n_in = 1;
        memcpy(h->tx.in[0].txid, c->txid, 32);
        h->tx.in[0].vout = i;
        h->tx.in[0].sequence = GZ_CH_SEQ_HTLC;
        /* CE-1 (CLAIM-SAFETY 1.4): the host goes first. Its HTLC-timeout of
         * a payment to the member waits D blocks after its commitment. A
         * state built before CE-1 keeps the nSequence it was signed with. */
        if (offered_by_x && c->side == GZ_CH_SIDE_HOST && st->claim_delay != GZ_CH_CLAIM_DELAY_LEGACY &&
            GZ_CH_RULE(GZ_CH_RULE_CLAIM_DELAY)) {
            uint32_t d = gz_ch_claim_delay(st->claim_delay);
            if (d == 0) {
                e = GZ_CH_E_ARG;
                goto fail;
            }
            h->tx.in[0].sequence = d;
        }
        h->tx.n_out = 2;
        h->tx.out[0].value = p->amount;
        h->tx.out[0].len = 34;
        memcpy(h->tx.out[0].script, second, 34);
        h->tx.out[1].value = GZ_CH_HTLC_ANCHOR;
        h->tx.out[1].len = 34;
        memcpy(h->tx.out[1].script, anchor, 34);
        if (gz_ch_tx_txid(&h->tx, h->txid) != GZ_CH_OK ||
            gz_ch_sighash(&h->tx, &h->spent, 0, SIGHASH_ALL, h->leaf_hash, h->sighash) != GZ_CH_OK) {
            e = GZ_CH_E_INTERNAL;
            goto fail;
        }
        k++;
    }
    if (k != c->n_untrimmed) {
        e = GZ_CH_E_ARG;
        goto fail;
    }
    *n = k;
    return GZ_CH_OK;
fail:
    memset(out, 0, sizeof *out * cap);
    *n = 0;
    return e;
}

static int verify(const secp256k1_context *ctx, const uint8_t msg[32], const uint8_t pubkey[33], const uint8_t *sig)
{
    secp256k1_pubkey p;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(ctx, &p, pubkey, 33) && secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &p) &&
           secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &x);
}

gz_ch_err_t gz_ch_htlc_sig_check(const secp256k1_context *ctx, const gz_ch_htlc_tx_t *h, const uint8_t pubkey[33],
                                 const uint8_t *sig, size_t len)
{
    if (!ctx || !h || !pubkey || !sig || (len != 64 && len != 65)) return GZ_CH_E_ARG;
    if (!GZ_CH_RULE(GZ_CH_RULE_SIGHASH)) {
        /* rule off: whatever type the signature claims, and SIGHASH_DEFAULT
         * for a bare 64 bytes, as BIP 341 alone would allow */
        uint8_t m[32];
        uint8_t t = len == 65 ? sig[64] : 0x00;
        if (len == 64 && verify(ctx, h->sighash, pubkey, sig)) return GZ_CH_OK;
        if (gz_ch_sighash(&h->tx, &h->spent, 0, t, h->leaf_hash, m) != GZ_CH_OK) return GZ_CH_E_SIG;
        return verify(ctx, m, pubkey, sig) ? GZ_CH_OK : GZ_CH_E_SIG;
    }
    if (len == 65 && sig[64] != SIGHASH_ALL) return GZ_CH_E_SIG;   /* CN-12: 0x01 only */
    return verify(ctx, h->sighash, pubkey, sig) ? GZ_CH_OK : GZ_CH_E_SIG;
}

gz_ch_err_t gz_ch_check_htlc_sigs(const secp256k1_context *ctx, const gz_ch_commit_t *c, const gz_ch_htlc_tx_t *h,
                                  uint32_t n, const uint8_t (*sigs)[64], uint32_t n_sigs)
{
    uint32_t i;
    if (!ctx || !c || (n && (!h || !sigs)) || n != c->n_untrimmed || n_sigs != n) return GZ_CH_E_ARG;
    for (i = 0; i < n; i++)
        if (gz_ch_htlc_sig_check(ctx, &h[i], c->remote_htlc, sigs[i], 64) != GZ_CH_OK) return GZ_CH_E_SIG;
    return GZ_CH_OK;
}

static void item(gz_ch_in_t *in, const uint8_t *b, size_t len)
{
    gz_ch_item_t *it = &in->wit[in->n_wit++];
    it->len = (uint16_t)len;
    memcpy(it->b, b, len);
}

gz_ch_err_t gz_ch_htlc_finalize(const secp256k1_context *ctx, const gz_ch_commit_t *c, const gz_ch_htlc_tx_t *h,
                                const uint8_t remote_sig[64], const uint8_t local_sig[64], const uint8_t *preimage,
                                gz_ch_tx_t *out)
{
    uint8_t s[65], ph[32];
    gz_ch_err_t e;
    if (out) memset(out, 0, sizeof *out);
    if (!ctx || !c || !h || !remote_sig || !local_sig || !out || (h->is_success != 0 && h->is_success != 1))
        return GZ_CH_E_ARG;
    if (h->is_success != (preimage != NULL)) return GZ_CH_E_ARG;
    if (preimage) {   /* the leaf's hash lock: SIZE 32, HASH160 of the preimage */
        uint8_t r[20];
        gz_ch_sha256(preimage, 32, ph);
        gz_ch_ripemd160(ph, 32, r);
        if (h->leaf.len < 26 || memcmp(h->leaf.b + 6, r, 20) != 0) return GZ_CH_E_ARG;
    }
    if ((e = gz_ch_htlc_sig_check(ctx, h, c->remote_htlc, remote_sig, 64)) != GZ_CH_OK ||
        (e = gz_ch_htlc_sig_check(ctx, h, c->local_htlc, local_sig, 64)) != GZ_CH_OK)
        return e;
    *out = h->tx;
    s[64] = SIGHASH_ALL;
    memcpy(s, remote_sig, 64);
    item(&out->in[0], s, 65);
    memcpy(s, local_sig, 64);
    item(&out->in[0], s, 65);
    if (preimage) item(&out->in[0], preimage, 32);
    item(&out->in[0], h->leaf.b, h->leaf.len);
    item(&out->in[0], h->control, 65);
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_htlc_anchor_child(const gz_ch_htlc_tx_t *h, gz_ch_tx_t *child, uint64_t *vsize)
{
    static const uint8_t ret[5] = {0x6a, 0x03, 0x00, 0x00, 0x00};
    gz_ch_err_t e;
    if (child) memset(child, 0, sizeof *child);
    if (vsize) *vsize = 0;
    if (!h || !child || !vsize || h->tx.n_out != 2) return GZ_CH_E_ARG;
    child->version = 3;
    child->n_in = 1;
    memcpy(child->in[0].txid, h->txid, 32);
    child->in[0].vout = 1;
    child->in[0].sequence = GZ_CH_SEQ_CHILD;
    child->n_out = 1;
    child->out[0].len = sizeof ret;
    memcpy(child->out[0].script, ret, sizeof ret);
    child->in[0].n_wit = 1;
    child->in[0].wit[0].len = 64;
    e = gz_ch_tx_vsize(child, vsize);
    child->in[0].n_wit = 0;
    child->in[0].wit[0].len = 0;
    if (e != GZ_CH_OK) {
        memset(child, 0, sizeof *child);
        *vsize = 0;
    }
    return e;
}

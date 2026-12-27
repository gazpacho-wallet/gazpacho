/* The channel half of leaving alone, and the member's payment claims
 * (gazpacho/channel_claim.h; SL2-D3a, SL2-D3b). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/channel_claim.h"
#include "gazpacho/channel_rules.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

uint32_t gz_chcl_released(const gz_che_t *e, uint32_t tip, gz_chcl_due_t *out, uint32_t cap, int *due)
{
    const gz_che_persist_t *p;
    uint32_t n = 0, i, k, earliest = 0xFFFFFFFFu;
    uint8_t used[GZ_CH_MAX_HTLC];
    if (due) *due = 0;
    if (!e || !out || !due || e->cfg.role != GZ_CH_SIDE_MEMBER) return 0;
    p = &e->p;
    if (p->own_n == GZ_CHE_NONE) return 0;
    memset(used, 0, sizeof used);
    for (i = 0; i < p->n_upd; i++) {
        const gz_che_upd_t *u = &p->upd[i];
        uint8_t h[32];
        if (u->kind != GZ_CHE_FULFILL || u->from != (uint8_t)GZ_CH_SIDE_MEMBER) continue;
        gz_ch_sha256(u->preimage, 32, h);
        /* still on the member's latest commitment: the host has not removed it */
        for (k = 0; k < p->own_state.n_htlcs && k < GZ_CH_MAX_HTLC; k++) {
            const gz_ch_htlc_t *x = &p->own_state.htlcs[k];
            uint32_t by;
            if (used[k] || !x->offered_by_host || memcmp(x->payment_hash, h, 32) != 0) continue;
            used[k] = 1;
            by = x->cltv_expiry > e->cfg.min_expiry_delta ? x->cltv_expiry - e->cfg.min_expiry_delta : 0;
            if (!GZ_CH_RULE(GZ_CH_RULE_ON_CHAIN_BY)) by = x->cltv_expiry;   /* rule off: at h, too late */
            if (by < earliest) earliest = by;
            if (n < cap) {
                gz_chcl_due_t *d = &out[n];
                d->htlc = (uint8_t)k;
                d->amount = x->amount;
                d->cltv_expiry = x->cltv_expiry;
                d->go_on_chain_by = by;
                memcpy(d->preimage, u->preimage, 32);
            }
            n++;
            break;
        }
    }
    if (n && tip >= earliest) *due = 1;
    return n < cap ? n : cap;
}

/* A key-path signature over `msg` by the x-only key of a P2TR script. */
static int verify_p2tr(const secp256k1_context *ctx, const gz_ch_out_t *o, const uint8_t msg[32],
                       const uint8_t sig[64])
{
    secp256k1_xonly_pubkey x;
    if (o->len != 34 || o->script[0] != 0x51 || o->script[1] != 0x20) return 0;
    return secp256k1_xonly_pubkey_parse(ctx, &x, o->script + 2) && secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &x);
}

/* The child `child` of the anchor `spent` signed with `sig`. */
static int sign_child(const secp256k1_context *ctx, gz_ch_tx_t *child, const gz_ch_out_t *spent, const uint8_t sig[64])
{
    uint8_t msg[32];
    if (gz_ch_sighash(child, spent, 0, 0x00, NULL, msg) != GZ_CH_OK || !verify_p2tr(ctx, spent, msg, sig)) return 0;
    child->in[0].n_wit = 1;
    child->in[0].wit[0].len = 64;
    memcpy(child->in[0].wit[0].b, sig, 64);
    return 1;
}

gz_chcl_err_t gz_chcl_package(const gz_che_t *e, int path_buried, const gz_chcl_sigs_t *sigs, gz_chcl_pkg_t *out,
                              gz_chcl_scratch_t *sc)
{
    const gz_che_persist_t *p;
    const secp256k1_context *ctx;
    gz_chcl_due_t rel[GZ_CH_MAX_HTLC];
    uint32_t nh = 0, nr, i, k, last;
    int due;
    gz_chcl_err_t r = GZ_CHCL_E_ARG;
    if (out) memset(out, 0, sizeof *out);
    if (!e || !sigs || !out || !sc || e->cfg.role != GZ_CH_SIDE_MEMBER || e->p.own_n == GZ_CHE_NONE) return r;
    p = &e->p;
    ctx = e->cfg.ctx;
    if (!path_buried) return GZ_CHCL_E_PATH;
    if (!gz_che_may_close(e)) return GZ_CHCL_E_BEHIND;
    memset(sc, 0, sizeof *sc);
    r = GZ_CHCL_E_STATE;
    if (gz_ch_build_commitment(ctx, &p->own_state, GZ_CH_SIDE_MEMBER, &sc->c) != GZ_CH_OK ||
        memcmp(sc->c.txid, p->own_txid, 32) != 0 ||
        gz_ch_build_htlc_txs(ctx, &p->own_state, &sc->c, sc->h, GZ_CH_MAX_HTLC, &nh) != GZ_CH_OK ||
        nh != p->own_n_htlc)
        goto fail;
    /* the commitment: the funding output's key path, the aggregated signature
     * the engine completed and verified (S2) */
    out->commitment = sc->c.tx;
    out->commitment.in[0].n_wit = 1;
    out->commitment.in[0].wit[0].len = 64;
    memcpy(out->commitment.in[0].wit[0].b, p->own_sig, 64);
    memcpy(out->txid, sc->c.txid, 32);
    out->to_local = sc->c.member_main;
    last = (uint32_t)sc->c.tx.n_out - 1;
    r = GZ_CHCL_E_SIG;
    if (gz_ch_anchor_child(&sc->c, &out->child, &out->child_vsize) != GZ_CH_OK ||
        !sign_child(ctx, &out->child, &sc->c.tx.out[last], sigs->child_sig))
        goto fail;
    /* SL2-D3b: each released payment still on it, by its HTLC-success */
    nr = gz_chcl_released(e, 0, rel, GZ_CH_MAX_HTLC, &due);
    if (sigs->n_htlc != nh) goto fail;   /* signed for another commitment */
    for (i = 0; i < nh; i++) {
        const gz_ch_htlc_tx_t *h = &sc->h[i];
        gz_chcl_claim_t *cl;
        if (!h->is_success) continue;
        for (k = 0; k < nr; k++)
            if (rel[k].htlc == h->htlc) break;
        if (k == nr) continue;   /* no secret released for it: nothing to claim */
        /* rev2nd203 M-4: a released payment on this commitment is claimed or
         * the package is refused; never OK without it (the host would take it
         * by its timeout at h). A trimmed one has no output and no HTLC
         * transaction, so it never reaches here. */
        if (!sigs->has_sig[i]) goto fail;
        cl = &out->claim[out->n_claim];
        if (gz_ch_htlc_finalize(ctx, &sc->c, h, p->own_htlc_sig[i], sigs->htlc_sig[i], rel[k].preimage, &cl->tx) !=
                GZ_CH_OK ||
            gz_ch_htlc_anchor_child(h, &cl->child, &cl->child_vsize) != GZ_CH_OK ||
            !sign_child(ctx, &cl->child, &h->tx.out[1], sigs->htlc_child_sig[i]))
            goto fail;
        memcpy(cl->txid, h->txid, 32);
        cl->amount = h->tx.out[0].value;
        out->n_claim++;
    }
    memset(sc, 0, sizeof *sc);
    return GZ_CHCL_OK;
fail:
    memset(sc, 0, sizeof *sc);
    memset(out, 0, sizeof *out);
    return r;
}

/* J-1 (journal.md 9.2a): a signed rung against the rung built from public
 * data. The rung serialised twice with every byte but its signature as it
 * must be (the signature all 0x00, then all 0xff) gives where the signature
 * sits; every other byte of `raw` must be those, and the signature must
 * verify (gz_ch_claim_finalize checks it and the hash lock). */
static void claim_witness(gz_ch_claim_rung_t *x, const uint8_t sig[64], const uint8_t secret[32])
{
    gz_ch_in_t *in = &x->tx.in[0];
    in->n_wit = 4;
    in->wit[0].len = 64;
    memcpy(in->wit[0].b, sig, 64);
    in->wit[1].len = 32;
    memcpy(in->wit[1].b, secret, 32);
    in->wit[2].len = x->leaf.len;
    memcpy(in->wit[2].b, x->leaf.b, x->leaf.len);
    in->wit[3].len = 65;
    memcpy(in->wit[3].b, x->control, 65);
}

int gz_ch_claim_raw_ok(const secp256k1_context *ctx, const gz_ch_claim_rung_t *r, const uint8_t secret[32],
                       const uint8_t *raw, size_t len)
{
    uint8_t lo[64], hi[64];
    gz_ch_claim_rung_t x;
    uint8_t a[GZ_CH_MAX_TX_BYTES], b[GZ_CH_MAX_TX_BYTES];
    size_t la = 0, lb = 0, off;
    int ok = 0;
    if (!ctx || !r || !secret || !raw || len == 0 || len > GZ_CH_MAX_TX_BYTES || r->leaf.len > GZ_CH_MAX_ITEM) return 0;
    memset(lo, 0, sizeof lo);
    memset(hi, 0xff, sizeof hi);
    x = *r;
    claim_witness(&x, lo, secret);
    if (gz_ch_tx_serialize(&x.tx, 1, a, sizeof a, &la) != GZ_CH_OK) goto done;
    claim_witness(&x, hi, secret);
    if (gz_ch_tx_serialize(&x.tx, 1, b, sizeof b, &lb) != GZ_CH_OK || la != lb || la != len) goto done;
    for (off = 0; off < la && a[off] == b[off]; off++) {}
    if (off + 64 > la || memcmp(raw, a, off) != 0 || memcmp(raw + off + 64, a + off + 64, la - off - 64) != 0)
        goto done;
    x = *r;
    if (gz_ch_claim_finalize(ctx, &x, raw + off, secret) != GZ_CH_OK ||
        gz_ch_tx_serialize(&x.tx, 1, a, sizeof a, &la) != GZ_CH_OK || la != len || memcmp(a, raw, len) != 0)
        goto done;
    ok = 1;
done:
    memset(&x, 0, sizeof x);
    return ok;
}

/* CE-2 (COVER-1.0.md 0W.6; #376 messages.md 14.12): the host's rung signatures against the member's own rungs,
 * built from public data one at a time (gz_ch_claim_rung). */
int gz_ch_rung_sigs_ok(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c, uint32_t htlc,
                       const uint8_t *payout, size_t payout_len, const uint8_t key[32], const gz_ch_rung_sigs_t *m,
                       gz_ch_claim_rung_t *scratch)
{
    secp256k1_xonly_pubkey x;
    uint32_t j, n = 0;
    if (!ctx || !st || !c || !payout || !key || !m || !scratch) return 0;
    if (c->side != GZ_CH_SIDE_HOST || memcmp(c->txid, m->txid, 32) != 0) return 0;   /* RULE-CE2:RS_OUTPOINT */
    if (m->count == 0 || m->count > GZ_CH_RUNG_SIGS_MAX) return 0;
    if (!secp256k1_xonly_pubkey_parse(ctx, &x, key)) return 0;
    for (j = 0; j < m->count; j++) {
        if (gz_ch_claim_rung(ctx, st, c, htlc, payout, payout_len, j, scratch, &n) != GZ_CH_OK) return 0;
        if (n != m->count) return 0;   /* RULE-CE2:RS_ONE_PER_RUNG */
        if (!secp256k1_schnorrsig_verify(ctx, m->sig[j], scratch->sighash, 32, &x)) return 0;   /* RULE-CE2:RS_SIG */
    }
    return 1;
}

/* The host's own latest commitment, ready to publish
 * (gazpacho/channel_hostpub.h). Built on tentative owner decisions
 * (2026-12-07). */
#include "gazpacho/channel_hostpub.h"
#include "gazpacho/autospend.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* One of the member's commitments, listed if it rebuilds to its recorded txid. */
static void theirs(const gz_che_t *e, const gz_ch_state_t *st, const uint8_t txid[32], int revoked, gz_chhp_t *out,
                   gz_chhp_scratch_t *sc)
{
    gz_chhp_theirs_t *t = &out->theirs[out->n_theirs];
    if (gz_ch_build_commitment(e->cfg.ctx, st, GZ_CH_SIDE_MEMBER, &sc->c) != GZ_CH_OK || memcmp(sc->c.txid, txid, 32) != 0)
        return;
    for (uint32_t i = 0; i < sc->c.tx.n_out; i++)
        if (sc->c.kind[i] == GZ_CH_OUT_TO_REMOTE) {
            memcpy(t->txid, txid, 32);
            t->revoked = (uint8_t)revoked;
            t->vout = i;
            t->value = sc->c.tx.out[i].value;
            t->n_payments = sc->c.n_untrimmed;
            out->n_theirs++;
            return;
        }
}

static gz_chhp_err_t own(const gz_che_t *e, const uint8_t script[34], uint64_t guard_n, gz_chhp_t *out, gz_chhp_scratch_t *sc)
{
    GZ_AX_LABEL(HOST_COMMIT);   /* spec/safety-rule.md 3b: AX-11, handed on here with the signature saved with it */
    const gz_che_persist_t *p = &e->p;
    gz_ch_out_t spent;
    secp256k1_xonly_pubkey key;
    uint8_t msg[32];
    uint32_t i;
    if (p->own_n == GZ_CHE_NONE) return GZ_CHHP_E_NONE;
    if (gz_ch_build_commitment(e->cfg.ctx, &p->own_state, GZ_CH_SIDE_HOST, &sc->c) != GZ_CH_OK ||
        memcmp(sc->c.txid, p->own_txid, 32) != 0 || memcmp(p->own_txid, p->own_revoked_txid, 32) == 0)
        return GZ_CHHP_E_STATE;
    memset(&spent, 0, sizeof spent);
    spent.value = p->own_state.funding_amount;
    spent.len = 34;
    memcpy(spent.script, script, 34);
    if (script[0] != 0x51 || script[1] != 0x20 || !secp256k1_xonly_pubkey_parse(e->cfg.ctx, &key, script + 2) ||
        gz_ch_sighash(&sc->c.tx, &spent, 0, 0x00, NULL, msg) != GZ_CH_OK ||
        !secp256k1_schnorrsig_verify(e->cfg.ctx, p->own_sig, msg, 32, &key))
        return GZ_CHHP_E_SIG;
    sc->tx = sc->c.tx;
    sc->tx.in[0].n_wit = 1;
    sc->tx.in[0].wit[0].len = 64;
    memcpy(sc->tx.in[0].wit[0].b, p->own_sig, 64);
    if (gz_ch_tx_serialize(&sc->tx, 1, out->tx, sizeof out->tx, &out->len) != GZ_CH_OK) return GZ_CHHP_E_STATE;
    for (i = 0; i < sc->c.tx.n_out && sc->c.kind[i] != GZ_CH_OUT_TO_LOCAL; i++) { }
    if (i == sc->c.tx.n_out) return GZ_CHHP_E_STATE;
    out->local_vout = i;
    out->local_delay = sc->c.delay;
    out->local_value = sc->c.tx.out[i].value;
    out->balance = p->own_state.member_balance;
    out->n_payments = sc->c.n_untrimmed;
    memcpy(out->own_txid, p->own_txid, 32);
    out->own_n = p->own_n;
    /* completing own_n gave every number below it away; the guard may know of more */
    out->secrets_below = guard_n != GZ_CHE_NONE && guard_n > p->own_n ? guard_n : p->own_n;
    out->stopped = p->stopped;
    out->behind = p->behind;
    out->present = 1;
    return GZ_CHHP_OK;
}

gz_chhp_err_t gz_chhp_read(const gz_che_t *e, const uint8_t script[34], uint64_t guard_n, gz_chhp_t *out,
                           gz_chhp_scratch_t *sc)
{
    const gz_che_persist_t *p;
    gz_chhp_err_t r;
    if (out) memset(out, 0, sizeof *out);
    if (!e || !script || !out || !sc || !e->cfg.ctx || e->cfg.role != GZ_CH_SIDE_HOST) return GZ_CHHP_E_ARG;
    p = &e->p;
    r = own(e, script, guard_n, out, sc);
    if (r != GZ_CHHP_OK) memset(out, 0, sizeof *out);
    /* the member's: the latest the host signed, the one before it (revoked once its secret came), and every
     * version of the one the host signed and took back, still the member's to publish until it is revoked
     * (channel.md 7.4) */
    if (p->other_n != GZ_CHE_NONE) {
        theirs(e, &p->other_state, p->other_txid, 0, out, sc);
        if (p->other_n > 0)
            theirs(e, &p->prev_state, p->prev_txid, p->other_revoked != GZ_CHE_NONE && p->other_revoked >= p->other_n - 1u, out, sc);
        if (p->held_n != GZ_CHE_NONE) {
            const int old = p->other_revoked != GZ_CHE_NONE && p->other_revoked >= p->held_n;
            theirs(e, &p->held_state, p->held_txid, old, out, sc);
            /* and every later version of that number it took back: the member holds a signature for each. Its
             * state was rebuilt to this txid when it was kept (the channel engine's take_back) */
            for (uint32_t i = 0; i < p->n_held_more && i < GZ_CHE_MAX_HELD_MORE; i++) {
                const gz_che_ver_t *v = &p->held_more[i];
                gz_chhp_theirs_t *t = &out->theirs[out->n_theirs];
                if (v->vout == GZ_CHE_VER_NO_OUTPUT) continue;   /* as theirs(): nothing of the host's on it */
                memcpy(t->txid, v->txid, 32);
                t->revoked = (uint8_t)old;
                t->vout = v->vout;
                t->value = v->value;
                t->n_payments = v->n_payments;
                out->n_theirs++;
            }
        }
    }
    memset(sc, 0, sizeof *sc);
    return r;
}

/* Signer purpose 0x0612: the member's sweep of its own delayed outputs after
 * it left a channel alone on its own commitment (spec/exit.md 6.3 step 7;
 * docs/notes/signer-process.md 5.8). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * THE PURPOSE IS OFF. The owner has not allowed it (D-sweeps-1, [OPTIONS]
 * [CRITICAL]): the shipped library's entry, gz_sg_ch_sweep, refuses every
 * request with GZ_SG_E_KIND before it reads one, and the operation below is
 * not compiled into the shipped library at all. It is compiled only with
 * GZ_SWEEP_TEST_HOOK, which only the test library
 * gazpacho_signer_sweep_test_hook and the white-box tests test_signer_msweep
 * and test_signer_hold_solo define (signer/CMakeLists.txt), under the name gzst_sg_ch_sweep; ctest
 * signer_msweep_off checks the shipped library for both facts. Allowing the
 * purpose is the owner's decision alone, and is then a change of this file
 * reviewed by itself.
 *
 * What the operation signs, and nothing wider. Every value a check reads is
 * the signer's own; the request names a channel, a commitment number, the
 * unsigned sweep and a receive index:
 *   1. OWN EXIT, THIS CHANNEL. `handle` is a channel bound in this signer;
 *      `n` is the own commitment it completed last (own_done), whose state
 *      it recorded itself when it completed it (own_st, chan_balance.c). A
 *      member signer only. Once a sweep of the channel was signed, only that
 *      commitment's sweeps are (one exit a channel).
 *   2. OWN OUTPUTS, OWN DELAY. The signer rebuilds that commitment and its
 *      HTLC transactions from own_st and derives each output it would sweep:
 *      the delayed to_local, and output 0 of each HTLC transaction (a
 *      payment's own delayed output). Every input must be one of them, each
 *      once, with nSequence exactly the delay the signer computes from its
 *      own record (W_host of own_st, fixed since the channel's first state:
 *      chan_balance.c fixed_same); the delay leaf is rebuilt here and must
 *      be the leaf of the key this signer derives.
 *   3. THE SHAPE. Version 2, lock time 0, empty scriptSigs, exactly one
 *      output of at least 330 sat.
 *   4. OWN DESTINATION, BOUNDED BY THE SIGNER'S OWN RECORD. The output pays
 *      the BIP 86 script of m/86'/coin'/0'/0/index, derived here from the
 *      seed. The index is below GZ_SG_MSWEEP_INDEX_MAX (1,000, compiled
 *      in), below the signer's own index cap (cfg.sweep_index_cap, which can
 *      only lower that), below the signer's OWN receive mark + 20, and
 *      equal to the channel's pin once one sweep of it was signed. The mark
 *      is one past the highest receive index this signer pinned itself: the
 *      payout index of each slot's first round (round.c, P-4) and the pin of
 *      each channel swept. Nothing the program reports moves it.
 *   5. THE FEE, BY THE SIGNER'S OWN LIMITS. Above 0, at most
 *      ceil(cfg.msweep_ceiling x vsize / 1000) and at most
 *      cfg.msweep_fee_max sat, the absolute limit; both are settings fixed
 *      when the signer starts, each under a bound compiled in. And, compiled
 *      into the check itself (gzs_check; exit_sweep.h, THE FEE LIMITS
 *      COMPILED IN), whatever the settings: at most 7,000 sat for each input
 *      and at most a quarter of the value swept. Each output is spent once
 *      and a channel has at most 9, so all the sweeps of one channel
 *      together pay at most 63,000 sat (GZ_XSW_FEE_CHANNEL_MAX), however
 *      many are asked and across any restart: this limit needs no record.
 *   6. THE RECORD. After the last signature verifies, the signer's own
 *      record of the channel's sweeps (sg_msweep_t, by funding outpoint,
 *      kept until the signer ends, through an unbind, a slot drop and a
 *      later bind) holds the pin, the commitment swept, the number of
 *      sweeps signed and the highest fee signed. With no room for a new
 *      record nothing is signed.
 * A refusal signs nothing and changes nothing.
 *
 * WHAT IT REFUSES TODAY THAT IS HONEST (reviews of #410; D-sweeps3-2). The
 * mark counts only what this signer pinned, and the wallet also gives out
 * ordinary receive addresses the signer never sees; in today's program the
 * rounds' payout pins are in another signer than the channels'. So a wallet
 * that has given out 20 addresses or more is REFUSED its sweep here
 * (GZ_SG_E_SWEEP_DEST), at every try and after every restart; so is a
 * restored (frozen) signer (GZ_SG_E_EPOCH). The window is not widened to let
 * them through: the cure is the signer's own index supply (A2) and its
 * sealed mark and pins (A4), and for a restore purpose 0x0617. Until then
 * the refusal is the answer, the coins stay the member's alone, and the
 * engine tells the member (exit_sweep.h, A REFUSED SIGNATURE).
 *
 * [MILESTONE-ONLY] MT-85, The signer takes a channel's last states from the
 * program's journal at a restart. Here: the pin, the commitment swept and
 * the signer's receive mark are in memory, so a restart of the signer
 * forgets them. After one, the mark is 0 until a slot's round pins a payout
 * index again, so only an index below 20 is signed for, and a second index
 * of the wallet's own receive chain can be signed for a channel swept
 * before; own_done and own_st come back from the journal as gz_sg_ch_bind
 * proves them (signer_channel.h). Real 1.0: piece A4 seals the pins, the
 * mark and the channel records in signer.gzs (signer-process.md 11.1), and
 * the payout indexes are allocated by the signer (A2). */
#include "internal.h"

#include <string.h>

#ifndef GZ_SWEEP_TEST_HOOK

/* The shipped entry: the purpose is not allowed. */
gz_sg_err_t gz_sg_ch_sweep(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t *raw, size_t len,
                           uint32_t wallet_index, gz_sg_ch_sweep_t *out)
{
    (void)sg;
    (void)handle;
    (void)n;
    (void)raw;
    (void)len;
    (void)wallet_index;
    if (out) memset(out, 0, sizeof *out);
    return GZ_SG_E_KIND;                                                       /* RULE-SG:MSWEEP_OFF */
}

#else /* GZ_SWEEP_TEST_HOOK: test builds only, never shipped */

#include "gazpacho/wallet_sweep.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

_Static_assert(GZ_SG_CH_SWEEP_MAX_IN == GZ_XSW_MAX_ITEMS, "a sweep's inputs are the engine's items");

/* As signer.c: a constant-time test declares here what is public once computed. */
#ifndef GZ_SG_DECLASSIFY
#define GZ_SG_DECLASSIFY(p, n) ((void)(p), (void)(n))
#endif

/* The signer's own receive mark: one past the highest receive index it pinned itself. */
uint32_t gzst_sg_recv_mark(const gz_signer_t *sg)
{
    uint32_t i, m = 0;
    if (!sg_live(sg)) return 0;
    for (i = 0; i < GZ_SG_MAX_SLOTS; i++)
        if (sg->slots[i].used && sg->slots[i].have_pin && sg->slots[i].pin_index >= m)
            m = sg->slots[i].pin_index + 1u;                                   /* RULE-SG:MSWEEP_MARK_PAYOUT_PINS */
    for (i = 0; i < SG_MSWEEP_MAX; i++)
        if (sg->msweep[i].used && sg->msweep[i].pin >= m) m = sg->msweep[i].pin + 1u; /* RULE-SG:MSWEEP_MARK_SWEEP_PINS */
    return m;
}

/* The signer's record of the channel's sweeps, or NULL; *room a free entry, or NULL. */
static sg_msweep_t *record_of(gz_signer_t *sg, const sg_ch_t *ch, sg_msweep_t **room)
{
    uint32_t i;
    *room = NULL;
    for (i = 0; i < SG_MSWEEP_MAX; i++) {
        sg_msweep_t *r = &sg->msweep[i];
        if (!r->used) {
            if (!*room) *room = r;
            continue;
        }
        if (r->funding_vout == ch->funding_vout && memcmp(r->funding_txid, ch->funding_txid, 32) == 0) return r;
    }
    return NULL;
}

static gz_sg_err_t refused(gzs_why_t w)
{
    switch (w) {
    case GZS_WHY_LOCKTIME: return GZ_SG_E_SWEEP_LOCK;
    case GZS_WHY_INPUT:
    case GZS_WHY_TWICE: return GZ_SG_E_OUTPOINT;
    case GZS_WHY_SEQUENCE: return GZ_SG_E_SWEEP_SEQ;
    case GZS_WHY_DEST: return GZ_SG_E_SWEEP_DEST;
    case GZS_WHY_FEE:
    case GZS_WHY_FEE_INPUT:
    case GZS_WHY_FEE_SHARE:
    case GZS_WHY_FEE_ABS: return GZ_SG_E_FEE;
    case GZS_WHY_OUTPUTS: return GZ_SG_E_LIMIT;
    default: return GZ_SG_E_ARG;
    }
}

gz_sg_err_t gzst_sg_ch_sweep(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t *raw, size_t len,
                             uint32_t wallet_index, gz_sg_ch_sweep_t *out, int *why)
{
    const secp256k1_context *ctx;
    gzs_item_t matched[GZ_XSW_MAX_ITEMS];
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    gzs_policy_t pol;
    gzs_why_t w = GZS_WHY_NONE;
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey x;
    sg_ch_t *ch;
    sg_msweep_t *rec, *room;
    gzt_tx *tx;
    uint8_t base[32], sk[32], dx[32], dest[34], sh[32], aux[32];
    uint64_t sum = 0, fee;
    uint32_t j;
    gz_sg_err_t e;
    int ok;
    if (why) *why = GZS_WHY_NONE;
    if (out) memset(out, 0, sizeof *out);
    if (!sg_live(sg) || !raw || len == 0 || !out) return GZ_SG_E_ARG;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;                 /* RULE-SG:MSWEEP_MEMBER_ONLY */
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (handle == 0 || handle > GZ_SG_CH_MAX || !sg->chans[handle - 1].used) {
        if (why) *why = GZS_WHY_CHANNEL;
        return GZ_SG_E_SLOT;                                                    /* RULE-SG:MSWEEP_BOUND_CHANNEL */
    }
    ch = &sg->chans[handle - 1];
    rec = record_of(sg, ch, &room);
    if (!rec && !room) return GZ_SG_E_SLOT;                                     /* RULE-SG:MSWEEP_RECORD_ROOM */
    /* 1. the signer's own record of its own completed commitment, and one exit a channel */
    if (ch->own_done == GZ_SG_CH_NONE || n != ch->own_done ||                   /* RULE-SG:MSWEEP_OWN_RECORD */
        (rec && rec->n != n)) {                                                 /* RULE-SG:MSWEEP_ONE_EXIT */
        if (why) *why = GZS_WHY_CHANNEL;
        return GZ_SG_E_NUMBER;
    }
    /* 4. the destination index: the signer's cap, its own mark, the channel's pin */
    if (wallet_index >= GZ_SG_MSWEEP_INDEX_MAX ||                               /* RULE-SG:MSWEEP_INDEX_MAX */
        wallet_index >= sg->cfg.sweep_index_cap ||                              /* RULE-SG:MSWEEP_INDEX_CAP */
        (uint64_t)wallet_index >= (uint64_t)gzst_sg_recv_mark(sg) + GZ_SG_SWEEP_GAP || /* RULE-SG:MSWEEP_INDEX_OWN_MARK */
        (rec && rec->pin != wallet_index)) {                                    /* RULE-SG:MSWEEP_PIN */
        if (why) *why = GZS_WHY_INDEX;
        return GZ_SG_E_SWEEP_DEST;
    }
    e = sg_receive_script(sg, wallet_index, dest);
    if (e != GZ_SG_OK) return e;
    ctx = sg->cfg.secp;
    tx = &sg->ch_tx[0];   /* the signer's scratch, zero between calls */
    memset(&kp, 0, sizeof kp);
    memset(base, 0, sizeof base);
    memset(sk, 0, sizeof sk);
    memset(aux, 0, sizeof aux);
    e = GZ_SG_E_ARG;
    if (gzt_tx_parse(raw, len, tx) != GZT_OK) goto done;
    /* 2, 3, 5: against the outputs rebuilt from the signer's own recorded state, its own script and limits */
    pol.max_feerate = sg->cfg.msweep_ceiling;
    pol.max_fee = sg->cfg.msweep_fee_max;
    switch (gzs_check(ctx, &ch->own_st, tx, dest, &pol, matched, &w)) {
    case GZS_OK: break;
    case GZS_E_REFUSED:
        if (why) *why = (int)w;
        e = refused(w);
        goto done;
    default: goto done;
    }
    /* the member's delayed key at the commitment's own point (BOLT 3), from the seed */
    e = sg_ch_secret(sg, ch->c, 0, base);
    if (e != GZ_SG_OK) goto done;
    e = GZ_SG_E_INTERNAL;
    ok = sg_ch_derive_priv(ctx, base, ch->own_st.pcp_member, sk) && secp256k1_keypair_create(ctx, &kp, sk) &&
         secp256k1_keypair_xonly_pub(ctx, &x, NULL, &kp) && secp256k1_xonly_pubkey_serialize(ctx, dx, &x);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    if (!ok) goto done;
    GZ_SG_DECLASSIFY(dx, sizeof dx);
    for (j = 0; j < tx->n_in; j++) {
        spent[j].amount = matched[j].core.value;
        spent[j].script_len = 34;
        memcpy(spent[j].script, matched[j].spk, 34);
        sum += matched[j].core.value;
    }
    fee = sum - tx->out[0].value;
    for (j = 0; j < tx->n_in; j++) {
        /* the leaf is the delay leaf of this very key (its bytes 1 to 32) */
        if (matched[j].leaf.len < 33 || memcmp(matched[j].leaf.b + 1, dx, 32) != 0 ||   /* RULE-SG:MSWEEP_OWN_KEY_LEAF */
            gzs_sighash(tx, spent, j, matched[j].leaf_hash, sh) != GZS_OK)
            goto done;
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
        if (!secp256k1_schnorrsig_sign32(ctx, out->sig[j], sh, &kp, aux) ||
            !secp256k1_schnorrsig_verify(ctx, out->sig[j], sh, 32, &x))
            goto done;
    }
    if (gzt_tx_txid(tx, out->txid) != GZT_OK) goto done;
    out->n = tx->n_in;
    out->fee = fee;
    /* 6. the record, only now */
    if (!rec) {
        rec = room;
        memset(rec, 0, sizeof *rec);
        rec->used = 1;                                                          /* RULE-SG:MSWEEP_PIN_FIRST */
        memcpy(rec->funding_txid, ch->funding_txid, 32);
        rec->funding_vout = ch->funding_vout;
        rec->pin = wallet_index;
        rec->n = n;
    }
    if (rec->count != UINT32_MAX) rec->count++;
    if (fee > rec->fee) rec->fee = fee;
    e = GZ_SG_OK;
done:
    gzw_wipe(&kp, sizeof kp);
    gzw_wipe(base, sizeof base);
    gzw_wipe(sk, sizeof sk);
    gzw_wipe(aux, sizeof aux);
    memset(tx, 0, sizeof *tx);
    if (e != GZ_SG_OK) memset(out, 0, sizeof *out);
    return e;
}

#endif

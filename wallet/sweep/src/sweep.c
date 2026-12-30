/* The member's sweep transactions (gazpacho/wallet_sweep.h; spec/exit.md 6.3
 * step 7; UPSTREAM-COMPARE.md X-9, X-10). Built on tentative owner decisions
 * (2026-12-07). No secret key is held or used here. */
#include "gazpacho/wallet_sweep.h"
#include "gazpacho/signing.h"
#include <string.h>

#define MAX_MONEY UINT64_C(2100000000000000)

uint32_t gzs_input_weight(uint8_t leaf_len, uint8_t control_len)
{
    /* outpoint 36, scriptSig length 1, nSequence 4, times 4; witness: item count, a 64-byte signature, the
     * leaf, the control block, each with a one-byte length */
    return 4u * (36u + 1u + 4u) + 1u + (1u + 64u) + (1u + leaf_len) + (1u + control_len);
}

static gzs_err_t finish_item(gzs_item_t *it, const secp256k1_context *ctx, const uint8_t internal_x[32],
                             const uint8_t *root, const uint8_t *sibling)
{
    uint8_t q[32];
    int parity = 0;
    if (gz_ch_taproot(ctx, internal_x, root, q, &parity) != GZ_CH_OK) return GZS_E_KEY;
    if (memcmp(q, it->spk + 2, 32) != 0 || it->spk[0] != 0x51 || it->spk[1] != 0x20) return GZS_E_MISMATCH;
    it->control[0] = (uint8_t)(0xc0 | (parity & 1));
    memcpy(it->control + 1, internal_x, 32);
    it->control_len = GZS_SECOND_CONTROL;
    if (sibling) {
        memcpy(it->control + 33, sibling, 32);
        it->control_len = GZS_TO_LOCAL_CONTROL;
    }
    it->core.weight = gzs_input_weight(it->leaf.len, it->control_len);
    return GZS_OK;
}

gzs_err_t gzs_items(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *own,
                    const gz_ch_htlc_tx_t *htlc, uint32_t n_htlc, gzs_item_t *out, uint32_t cap, uint32_t *n)
{
    uint32_t i, k = 0;
    gzs_err_t e;
    if (n) *n = 0;
    if (!ctx || !st || !own || !out || !n || (n_htlc && !htlc) || own->side != GZ_CH_SIDE_MEMBER) return GZS_E_ARG;
    if (own->delay == 0 || own->delay > 0xffffu || own->delay != st->W_host) return GZS_E_ARG;
    for (i = 0; i < own->tx.n_out; i++) {
        gz_ch_script_t rev;
        uint8_t rev_hash[32], root[32];
        gzs_item_t *it;
        if (own->kind[i] != GZ_CH_OUT_TO_LOCAL) continue;
        if (k >= cap) return GZS_E_ARG;
        it = &out[k];
        memset(it, 0, sizeof *it);
        it->core.kind = GZ_XSW_TO_LOCAL;
        memcpy(it->core.txid, own->txid, 32);
        it->core.vout = i;
        it->core.value = own->tx.out[i].value;
        it->core.csv = own->delay;
        if (own->tx.out[i].len != 34) return GZS_E_MISMATCH;
        memcpy(it->spk, own->tx.out[i].script, 34);
        /* channel.md 4.3: NUMS inside, the delay and revoke leaves */
        if (!gz_ch_script_delay(own->delayed, own->delay, &it->leaf) ||
            !gz_ch_script_revoke(own->delayed, own->revocation, &rev))
            return GZS_E_KEY;
        gz_ch_tapleaf(it->leaf.b, it->leaf.len, it->leaf_hash);
        gz_ch_tapleaf(rev.b, rev.len, rev_hash);
        gz_ch_tapbranch(it->leaf_hash, rev_hash, root);
        e = finish_item(it, ctx, gz_ch_nums_x(), root, rev_hash);
        if (e != GZS_OK) return e;
        k++;
    }
    for (i = 0; i < n_htlc; i++) {
        const gz_ch_htlc_tx_t *h = &htlc[i];
        gzs_item_t *it;
        if (k >= cap) return GZS_E_ARG;
        /* the HTLC transaction must spend this commitment, and pay its second stage as output 0 */
        if (h->tx.n_in != 1 || memcmp(h->tx.in[0].txid, own->txid, 32) != 0 || h->tx.n_out < 1 ||
            h->tx.out[0].len != 34)
            return GZS_E_ARG;
        it = &out[k];
        memset(it, 0, sizeof *it);
        it->core.kind = h->is_success ? GZ_XSW_SECOND_SUCCESS : GZ_XSW_SECOND_TIMEOUT;
        memcpy(it->core.txid, h->txid, 32);
        it->core.vout = 0;
        it->core.value = h->tx.out[0].value;
        it->core.csv = own->delay;
        memcpy(it->spk, h->tx.out[0].script, 34);
        /* channel.md 5.1: the revocation key inside, one delay leaf */
        if (!gz_ch_script_delay(own->delayed, own->delay, &it->leaf)) return GZS_E_KEY;
        gz_ch_tapleaf(it->leaf.b, it->leaf.len, it->leaf_hash);
        e = finish_item(it, ctx, own->revocation + 1, it->leaf_hash, NULL);
        if (e != GZS_OK) return e;
        k++;
    }
    *n = k;
    return GZS_OK;
}

static void tagged(const char *tag, const uint8_t *msg, size_t len, uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, tag);
    gz_sign_sha256_write(&s, msg, len);
    gz_sign_sha256_done(&s, out);
}

gzs_err_t gzs_sighash(const gzt_tx *tx, const gzt_spent_output *spent, uint32_t in, const uint8_t leaf_hash[32],
                      uint8_t out[32])
{
    uint8_t msg[1 + GZT_SIGMSG_MAX + 37];
    size_t len = 0;
    if (!tx || !spent || !leaf_hash || !out) return GZS_E_ARG;
    msg[0] = 0x00;   /* epoch */
    if (gzt_sigmsg(tx, spent, in, GZT_SIGHASH_DEFAULT, msg + 1, &len) != GZT_OK || len < 5) return GZS_E_ARG;
    /* BIP 341: SIGHASH_DEFAULT ends with spend_type and the input index; spend_type = ext_flag 1 times 2, no
     * annex. Then BIP 342's extension: the leaf hash, key version 0, codesep_pos 0xffffffff. */
    msg[1 + len - 5] = 0x02;
    memcpy(msg + 1 + len, leaf_hash, 32);
    msg[1 + len + 32] = 0x00;
    memset(msg + 1 + len + 33, 0xff, 4);
    tagged("TapSighash", msg, 1 + len + 37, out);
    return GZS_OK;
}

gzs_err_t gzs_build(const gzs_item_t *items, uint32_t n_items, uint32_t mask, const uint8_t dest[34], uint64_t fee,
                    gzt_tx *tx, gzt_spent_output *spent, uint8_t (*sighash)[32])
{
    uint32_t i, k = 0;
    uint64_t sum = 0;
    if (!items || !dest || !tx || !spent || !sighash || n_items == 0 || n_items > GZ_XSW_MAX_ITEMS || mask == 0 ||
        (n_items < 32 && (mask >> n_items) != 0) || fee == 0 || dest[0] != 0x51 || dest[1] != 0x20)
        return GZS_E_ARG;
    memset(tx, 0, sizeof *tx);
    tx->version = GZS_SWEEP_VERSION;
    tx->locktime = 0;
    for (i = 0; i < n_items; i++) {
        const gzs_item_t *it = &items[i];
        gzt_txin *in;
        if (!(mask & (1u << i))) continue;
        if (it->core.value == 0 || it->core.value > MAX_MONEY || it->leaf.len == 0 ||
            it->leaf.len > GZT_MAX_WITNESS_ITEM || it->control_len > GZT_MAX_WITNESS_ITEM)
            return GZS_E_ARG;
        in = &tx->in[k];
        memcpy(in->prev_txid, it->core.txid, 32);
        in->prev_vout = it->core.vout;
        in->sequence = it->core.csv;           /* BIP 68: the delay, in blocks */
        in->witness_count = 3;
        in->witness[0].len = 64;               /* the signature, put in by gzs_attach */
        in->witness[1].len = it->leaf.len;
        memcpy(in->witness[1].data, it->leaf.b, it->leaf.len);
        in->witness[2].len = it->control_len;
        memcpy(in->witness[2].data, it->control, it->control_len);
        spent[k].amount = it->core.value;
        spent[k].script_len = 34;
        memcpy(spent[k].script, it->spk, 34);
        sum += it->core.value;
        k++;
    }
    if (sum < fee || sum - fee < GZ_XSW_DUST) return GZS_E_ARG;
    tx->n_in = k;
    tx->n_out = 1;
    tx->out[0].value = sum - fee;
    tx->out[0].script_len = 34;
    memcpy(tx->out[0].script, dest, 34);
    for (i = 0, k = 0; i < n_items; i++) {
        if (!(mask & (1u << i))) continue;
        if (gzs_sighash(tx, spent, k, items[i].leaf_hash, sighash[k]) != GZS_OK) return GZS_E_ARG;
        k++;
    }
    return GZS_OK;
}

gzs_err_t gzs_attach(gzt_tx *tx, uint32_t in, const uint8_t sig[64])
{
    if (!tx || !sig || in >= tx->n_in || tx->in[in].witness_count != 3) return GZS_E_ARG;
    tx->in[in].witness[0].len = 64;
    memcpy(tx->in[in].witness[0].data, sig, 64);
    return GZS_OK;
}

/* ---- the proposed purpose 0x0612 (D-sweeps-1) ---- */

static gzs_err_t refuse(gzs_why_t *why, gzs_why_t w)
{
    if (why) *why = w;
    return GZS_E_REFUSED;
}

gzs_err_t gzs_check(const secp256k1_context *ctx, const gz_ch_state_t *st, const gzt_tx *tx, const uint8_t dest[34],
                    const gzs_policy_t *pol, gzs_item_t *matched, gzs_why_t *why)
{
    gz_ch_commit_t own;
    gz_ch_htlc_tx_t htlc[GZ_CH_MAX_HTLC];
    gzs_item_t items[GZ_XSW_MAX_ITEMS];
    uint32_t n_htlc = 0, n_items = 0, i, j, used = 0;
    uint64_t sum = 0, weight = GZ_XSW_BASE_WEIGHT, vsize, fee, most;
    if (why) *why = GZS_WHY_NONE;
    if (!ctx || !st || !tx || !dest || !pol || !matched || pol->max_feerate == 0 ||
        pol->max_feerate > GZT_FEERATE_MAX_SAT_PER_KVB || pol->max_fee == 0 || pol->max_fee > MAX_MONEY)
        return GZS_E_ARG;
    if (tx->n_in == 0 || tx->n_in > GZ_XSW_MAX_ITEMS || tx->n_out != 1) return refuse(why, GZS_WHY_SHAPE);   /* RULE:SWP_SHAPE */
    if (tx->version != GZS_SWEEP_VERSION) return refuse(why, GZS_WHY_VERSION);                             /* RULE:SWP_VERSION */
    if (tx->locktime != 0) return refuse(why, GZS_WHY_LOCKTIME);                                          /* RULE:SWP_LOCKTIME */
    /* the outputs the signer would allow, recomputed from its own recorded state: never the caller's scripts */
    if (gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, &own) != GZ_CH_OK) return GZS_E_ARG;
    if (own.n_untrimmed && gz_ch_build_htlc_txs(ctx, st, &own, htlc, GZ_CH_MAX_HTLC, &n_htlc) != GZ_CH_OK)
        return GZS_E_ARG;
    if (gzs_items(ctx, st, &own, htlc, n_htlc, items, GZ_XSW_MAX_ITEMS, &n_items) != GZS_OK) return GZS_E_ARG;
    if (n_items > GZ_XSW_CHANNEL_OUTPUTS) return refuse(why, GZS_WHY_OUTPUTS);                             /* RULE:SWP_CHANNEL_OUTPUTS */
    for (j = 0; j < tx->n_in; j++) {
        const gzt_txin *in = &tx->in[j];
        uint32_t hit = n_items;
        if (in->script_sig_len != 0) return refuse(why, GZS_WHY_SCRIPTSIG);                                 /* RULE:SWP_SCRIPTSIG */
        for (i = 0; i < n_items; i++)
            if (items[i].core.vout == in->prev_vout && memcmp(items[i].core.txid, in->prev_txid, 32) == 0) hit = i;
        if (hit == n_items) return refuse(why, GZS_WHY_INPUT);                                              /* RULE:SWP_OWN_OUTPUT_ONLY */
        if (used & (1u << hit)) return refuse(why, GZS_WHY_TWICE);                                          /* RULE:SWP_NOT_TWICE */
        used |= 1u << hit;
        if (in->sequence != items[hit].core.csv) return refuse(why, GZS_WHY_SEQUENCE);                      /* RULE:SWP_SEQUENCE_IS_DELAY */
        matched[j] = items[hit];
        sum += items[hit].core.value;
        weight += items[hit].core.weight;
    }
    if (tx->out[0].script_len != 34 || memcmp(tx->out[0].script, dest, 34) != 0)
        return refuse(why, GZS_WHY_DEST);                                                                 /* RULE:SWP_OWN_DEST */
    if (tx->out[0].value < GZ_XSW_DUST) return refuse(why, GZS_WHY_DUST);                                 /* RULE:SWP_DUST */
    if (tx->out[0].value >= sum) return refuse(why, GZS_WHY_FEE);                                         /* RULE:SWP_FEE_POSITIVE */
    fee = sum - tx->out[0].value;
    vsize = (weight + 3u) / 4u;
    most = (pol->max_feerate * vsize + 999u) / 1000u;
    if (fee > most) return refuse(why, GZS_WHY_FEE);                                                      /* RULE:SWP_FEE_BOUNDED */
    if (fee > pol->max_fee) return refuse(why, GZS_WHY_FEE_ABS);                                          /* RULE:SWP_FEE_ABSOLUTE */
    /* compiled in, whatever the policy: so much an input, and a share of the value (exit_sweep.h) */
    if (fee > (uint64_t)tx->n_in * GZ_XSW_FEE_INPUT_MAX) return refuse(why, GZS_WHY_FEE_INPUT);          /* RULE:SWP_FEE_PER_INPUT */
    if (fee > sum / GZ_XSW_FEE_VALUE_PART) return refuse(why, GZS_WHY_FEE_SHARE);                         /* RULE:SWP_FEE_SHARE */
    return GZS_OK;
}

int gzs_pays_own(const gzt_tx *spender, const uint8_t (*own)[34], uint32_t n_own)
{
    uint32_t o, i;
    if (!spender || !own || n_own == 0 || spender->n_out == 0 || spender->n_out > GZT_MAX_OUTPUTS) return 0;
    for (o = 0; o < spender->n_out; o++) {
        int hit = 0;
        for (i = 0; i < n_own; i++)
            if (spender->out[o].script_len == 34 && memcmp(spender->out[o].script, own[i], 34) == 0) hit = 1;
        if (!hit) return 0;                                                     /* RULE:SWP_OURS_EVERY_OUTPUT */
    }
    return 1;
}

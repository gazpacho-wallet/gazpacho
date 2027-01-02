/* The signer's own rebuild of a creation round, shared by the tree hold
 * (hold.c, gz_sg_tree_hold) and round_open (round.c): docs/notes/
 * signer-process.md 5.10 P-1a steps 1, 2, 4 and 6, and 5.11 C1 ("rebuilt,
 * not received"). S1-A piece A1a, part 1.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Nothing here takes a tree, an amount, a script or a key from the caller:
 * the scope is the outer digest of the terms bytes, the host key is read
 * from those terms, the tree and its payouts are built by core/tree's rules
 * from the host-signed proposal, and the round's items are made from that
 * build in the order and form of the node's builder (core/node/signslot.c
 * sg_def), so that the program's definition can be compared with them byte
 * for byte. */
#include "internal.h"
#include "gazpacho/lobby.h"
#include "gazpacho/autospend.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* BIP 340 under the x-only form of a compressed key. */
static int verify_by(const gz_signer_t *sg, const uint8_t key33[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(sg->cfg.secp, &pk, key33, 33) &&
           secp256k1_xonly_pubkey_from_pubkey(sg->cfg.secp, &x, NULL, &pk) &&
           secp256k1_schnorrsig_verify(sg->cfg.secp, sig, msg, 32, &x);
}

gz_sg_err_t sg_read_inputs(gz_signer_t *sg, const uint8_t scope[32], const uint8_t *outer, size_t outer_len,
                           const uint8_t *outer_sig, const uint8_t *current, size_t current_len,
                           const uint8_t *current_sig, const uint8_t *propose, size_t propose_len, sg_inputs_t *r,
                           gz_sg_err_t bad)
{
    sg_crypto_ctx_t cc;
    gz_tree_crypto_t cr;
    const uint8_t *mscope = NULL, *recs = NULL;
    size_t rlen = 0;
    uint16_t kind = 0;
    uint8_t mh[32];
    /* TH-1, step 1: the scope is the signer's own computation, the outer digest of the terms bytes */
    gz_terms_outer_digest(outer, outer_len, r->od);
    if (memcmp(r->od, scope, 32) != 0) return bad;
    /* step 2: the host key from those terms, never from the caller; both terms signatures under it (terms.md 7) */
    if (gz_terms_parse_outer(outer, outer_len, &r->o) != GZ_TERMS_OK) return bad;
    sg_tree_crypto(sg, &cc, &cr);
    if (gz_terms_receive(outer, outer_len, outer_sig, current, current_len, current_sig, r->od, r->o.host_key,
                         gz_lobby_policy(), &cr, &r->o, r->od, &r->c, r->cd) != GZ_TERMS_OK)
        return bad;
    /* the proposal: a round_propose of this scope, signed by that host key (record 240) */
    if (gz_rmsg_open(propose, propose_len, &kind, &mscope, &recs, &rlen) != GZ_RMSG_OK ||
        kind != GZ_KIND_ROUND_PROPOSE || memcmp(mscope, r->od, 32) != 0)
        return bad;
    memset(&r->m, 0, sizeof r->m);
    if (gz_rmsg_propose_decode(recs, rlen, &r->m) != GZ_RMSG_OK || !r->m.sig || !r->m.round_id || !r->m.host_random)
        return bad;
    gz_rmsg_hash(kind, r->od, recs, r->m.signed_len, mh);
    if (!verify_by(sg, r->o.host_key, mh, r->m.sig)) return bad;
    return GZ_SG_OK;
}

int sg_funding_ok(const gz_tree_proposal_t *p)
{
    gz_tx_info_t info;
    uint8_t txid[32];
    uint64_t amount;
    const uint8_t *script;
    size_t script_len;
    /* 5.11 C1 on both roles: the funding transaction the proposal carries is the one its txid names, and its
     * output is the proposal's amount and script (that script is the participants' aggregate: sg_def_items).
     * The C10 record's input 0 is read from these bytes. */
    if (!p->funding_tx || !gz_tx_parse(p->funding_tx, p->funding_tx_len, &info)) return 0;
    gz_tx_txid(p->funding_tx, p->funding_tx_len, txid);
    if (memcmp(txid, p->funding_txid, 32) != 0 || p->funding_vout >= info.n_out ||
        !gz_tx_output(p->funding_tx, p->funding_tx_len, &info, p->funding_vout, &amount, &script, &script_len))
        return 0;
    return amount == p->funding_amount && p->funding_script_len == 34 && script_len == 34 &&
           memcmp(script, p->funding_script, 34) == 0;
}

int sg_rebuild(gz_signer_t *sg, const sg_inputs_t *r, uint8_t profile)
{
    const gz_tree_proposal_t *p = &r->m.p;
    sg_crypto_ctx_t cc;
    gz_tree_crypto_t cr;
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t rule = 0, keys[SG_HOLD_MAX_MEMBERS][33];
    int32_t at = -1;
    uint32_t n, i;
    int d2 = profile == GZ_TREE_PROFILE_D2;
    if (p->n_participants < 2 || p->n_participants - 1u > SG_HOLD_MAX_MEMBERS || !p->participants) return 0;
    n = (uint32_t)p->n_participants - 1u;
    if (d2 && (!p->payout_scripts || p->n_payout_scripts != n)) return 0;   /* record 64 */
#ifdef GZ_SOLO_TEST_BUILD
    /* The test builds' own copy alone (SOLO-SWITCHES.md row 10): the host's rebuild of a solo tree is the hold's,
     * with its three equalities against the frozen terms (signer/hold.c). RULE-SG:SOLO_HOST_REBUILD */
    if (d2 && (p->has_leaf_form || p->has_slot_kinds)) return sg_rebuild_solo(sg, &r->o, p, n);
#endif
    /* B0-3: the spare rule from the proposal's record 52 (absent: rule 0, a factory saved before rule 1) */
    if (!gz_tree_proposal_rule(p, profile, &rule) || gz_tree_params_rule(&r->o, n, profile, rule, &prm) != GZ_TREE_P_OK)
        return 0;
    for (i = 0; i < n; i++) memcpy(keys[i], p->participants[i + 1].factory_key, 33);
    memset(&bi, 0, sizeof bi);
    bi.profile = profile;
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = p->fixed_levels;
    bi.n_members = n;
    bi.host_key = p->participants[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = p->end_height;   /* under D2 E enters only the payouts (core/tree/model.c) */
    bi.tree_feerate = p->tree_feerate;
    bi.lstock_csv = p->lstock_delay;
    memcpy(bi.funding_txid, p->funding_txid, 32);
    bi.funding_vout = p->funding_vout;
    bi.funding_amount = p->funding_amount;
    memcpy(bi.funding_script, p->funding_script, 34);
    bi.spare_rule = prm.spare_rule;
    bi.capacity = prm.capacity;
    sg_tree_crypto(sg, &cc, &cr);
    if (gz_tree_build(&bi, &cr, &sg->work) != GZ_TREE_B_OK) return 0;
    if (!d2) return 1;
    return gz_tree_d2_tree_check(&sg->work, &bi, &cr, &at) == GZ_CHK_OK &&
           gz_tree_payouts(&sg->work, p->end_height, p->tree_feerate, &sg->hold_pay) == GZ_PAYOUT_OK;
}

int sg_def_build(gz_signer_t *sg, const sg_inputs_t *r, int d2)
{
    GZ_AX_LABEL(DISTRIBUTION);   /* spec/safety-rule.md 3b.1: AX-9, an item of every design-2 round (round_open admits it) */
    const gz_tree_proposal_t *p = &r->m.p;
    const gz_tree_t *t = &sg->work;
    const gz_payouts_t *ps = d2 ? &sg->hold_pay : NULL;
    gz_sign_def_t *d = &sg->round_def;
    size_t n_pay = ps ? ps->n : 0, k;
    uint16_t i;
    if (p->n_participants < 2 || p->n_participants > GZ_SIGN_MAX_PARTICIPANTS) return 0;
    if (t->n_nodes < 1 || (size_t)t->n_nodes + n_pay > GZ_SIGN_MAX_ITEMS) return 0;
    if (d2 && (!p->has_distribution || !p->payout_scripts)) return 0;
    memset(d, 0, sizeof *d);
    /* what the engine fills from the proposal (core/signing def_from_proposal) */
    d->purpose = p->purpose;
    d->n_participants = (uint8_t)p->n_participants;
    for (k = 0; k < p->n_participants; k++) d->participants[k] = p->participants[k];
    memcpy(d->terms_digest, p->terms_digest, 32);
    memcpy(d->funding_txid, p->funding_txid, 32);
    d->funding_vout = p->funding_vout;
    d->funding_amount = p->funding_amount;
    memcpy(d->funding_script, p->funding_script, 34);
    d->end_height = p->end_height;
    d->design2 = p->has_distribution ? 1 : 0;
    /* what the builder fills: the terms' chain and host key, the scope, one tier */
    memcpy(d->chain, r->o.chain, 32);
    memcpy(d->host_key, r->o.host_key, 33);
    memcpy(d->outer_digest, r->od, 32);
    d->n_tiers = 1;
    d->n_items = (uint16_t)(t->n_nodes + n_pay);
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        gz_sign_item_t *it = &d->items[i];
        if (1u + nd->count > GZ_SIGN_MAX_SIGNERS || nd->tx_len > GZ_SIGN_MAX_TX) return 0;
        it->tier = 0;
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = nd->has_merkle ? 1 : 0;
        if (nd->has_merkle) memcpy(it->merkle_root, nd->merkle, 32);
        it->n_signers = (uint8_t)(1u + nd->count);
        it->signers[0] = 0;
        for (k = 0; k < nd->count; k++) it->signers[1 + k] = (uint8_t)(1u + nd->first + k);
        it->spent_amount = nd->spent_amount;
        memcpy(it->spent_script, nd->spent_script, 34);
        if (!gz_sign_item_set_tx(d, i, nd->tx, nd->tx_len)) return 0;
    }
    for (k = 0; k < n_pay; k++) {
        const gz_payout_t *q = &ps->p[k];
        gz_sign_item_t *it = &d->items[t->n_nodes + k];
        uint8_t txid[32], sh[32];
        size_t len = 0, m;
        if (q->count < 1 || 1u + q->count > GZ_SIGN_MAX_SIGNERS || (uint32_t)q->first + q->count > t->n_members) return 0;
        if (gz_payout_tx(ps, q, p->payout_scripts, sg->hold_buf, sizeof sg->hold_buf, &len, txid, sh) != GZ_PAYOUT_OK ||
            len > GZ_SIGN_MAX_TX)
            return 0;
        it->tier = 0;
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = q->has_merkle ? 1 : 0;
        if (q->has_merkle) memcpy(it->merkle_root, q->merkle, 32);
        it->n_signers = (uint8_t)(1u + q->count);
        it->signers[0] = 0;
        for (m = 0; m < q->count; m++) it->signers[1 + m] = (uint8_t)(1u + q->first + m);
        it->spent_amount = q->spent_amount;
        memcpy(it->spent_script, q->spent_script, 34);
        if (!gz_sign_item_set_tx(d, (uint16_t)(t->n_nodes + k), sg->hold_buf, len)) return 0;
    }
    memset(sg->hold_buf, 0, sizeof sg->hold_buf);
    return d->tx_used <= GZ_SIGN_MAX_TX_BYTES;
}

/* Step 6: every field of the program's definition that the engine or the builder fills, against the
 * signer's own. The computed tree digest is the signer's (sg_def_items), never the program's. */
int sg_def_same(const gz_signer_t *sg, const gz_sign_def_t *d)
{
    const gz_sign_def_t *o = &sg->round_def;
    uint16_t i;
    int k;
    if (d->purpose != o->purpose || d->n_participants != o->n_participants || d->n_participants > GZ_SIGN_MAX_PARTICIPANTS)
        return 0;
    for (k = 0; k < o->n_participants; k++)
        if (memcmp(d->participants[k].factory_key, o->participants[k].factory_key, 33) != 0 ||
            memcmp(d->participants[k].contribution_key, o->participants[k].contribution_key, 33) != 0)
            return 0;
    if (memcmp(d->terms_digest, o->terms_digest, 32) != 0 || memcmp(d->funding_txid, o->funding_txid, 32) != 0 ||
        d->funding_vout != o->funding_vout || d->funding_amount != o->funding_amount ||
        memcmp(d->funding_script, o->funding_script, 34) != 0 || d->end_height != o->end_height ||
        d->design2 != o->design2 || memcmp(d->chain, o->chain, 32) != 0 || memcmp(d->host_key, o->host_key, 33) != 0 ||
        memcmp(d->outer_digest, o->outer_digest, 32) != 0 || d->n_tiers != o->n_tiers || d->n_items != o->n_items ||
        d->tx_used > GZ_SIGN_MAX_TX_BYTES)
        return 0;
    for (i = 0; i < o->n_items; i++) {
        const gz_sign_item_t *a = &d->items[i], *b = &o->items[i];
        if (a->tier != b->tier || a->mode != b->mode || a->has_merkle_root != b->has_merkle_root ||
            (b->has_merkle_root && memcmp(a->merkle_root, b->merkle_root, 32) != 0) || a->n_signers != b->n_signers ||
            memcmp(a->signers, b->signers, b->n_signers) != 0 || a->spent_amount != b->spent_amount ||
            memcmp(a->spent_script, b->spent_script, 34) != 0 || a->tx_len != b->tx_len)
            return 0;
        /* the program's bytes lie inside its pool, wherever its builder placed them */
        if (a->tx_off > d->tx_used || a->tx_len > d->tx_used - a->tx_off) return 0;
        if (memcmp(gz_sign_item_tx(d, i), gz_sign_item_tx(o, i), b->tx_len) != 0) return 0;
    }
    return 1;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int sg_def_items(gz_signer_t *sg)
{
    const secp256k1_context *ctx = sg->cfg.secp;
    const gz_sign_def_t *d = &sg->round_def;
    secp256k1_pubkey pks[GZ_SIGN_MAX_SIGNERS], out_pk;
    const secp256k1_pubkey *ptrs[GZ_SIGN_MAX_SIGNERS];
    secp256k1_xonly_pubkey agg, out_x;
    secp256k1_musig_keyagg_cache cache;
    gz_sign_tx_t tx, ptx;
    uint8_t ser[32], spent[36], ptxid[32];
    uint64_t amount;
    const uint8_t *script;
    size_t slen;
    uint16_t i, j;
    int s;
    for (i = 0; i < d->n_items; i++) {
        const gz_sign_item_t *it = &d->items[i];
        int found = 0;
        if (it->n_signers < 2 || it->n_signers > GZ_SIGN_MAX_SIGNERS) return 0;
        for (s = 0; s < it->n_signers; s++) {
            if (it->signers[s] >= d->n_participants ||
                !secp256k1_ec_pubkey_parse(ctx, &pks[s], d->participants[it->signers[s]].factory_key, 33))
                return 0;
            ptrs[s] = &pks[s];
        }
        if (!gz_sign_tx_parse(gz_sign_item_tx(d, i), it->tx_len, &tx) || tx.witness_item) return 0;
        if (!secp256k1_musig_pubkey_agg(ctx, NULL, &agg, &cache, ptrs, it->n_signers) ||
            !secp256k1_xonly_pubkey_serialize(ctx, ser, &agg))
            return 0;
        gz_sign_taptweak(ser, it->has_merkle_root ? it->merkle_root : NULL, sg->round_tweak[i]);
        if (!secp256k1_musig_pubkey_xonly_tweak_add(ctx, &out_pk, &cache, sg->round_tweak[i]) ||
            !secp256k1_xonly_pubkey_from_pubkey(ctx, &out_x, NULL, &out_pk) ||
            !secp256k1_xonly_pubkey_serialize(ctx, ser, &out_x))
            return 0;
        if (it->spent_script[0] != 0x51 || it->spent_script[1] != 0x20 || memcmp(it->spent_script + 2, ser, 32) != 0)
            return 0;
        /* what it spends exists, with exactly that amount and script: the funding output, or an earlier item's */
        memcpy(spent, tx.outpoint, 36);   /* txid, then the index as serialised (little endian) */
        if (memcmp(spent, d->funding_txid, 32) == 0 && rd32(spent + 32) == d->funding_vout) {
            if (it->spent_amount != d->funding_amount || memcmp(it->spent_script, d->funding_script, 34) != 0 ||
                it->n_signers != d->n_participants)
                return 0;
            found = 1;
        }
        for (j = 0; j < d->n_items && !found; j++) {
            if (j == i || !gz_sign_tx_parse(gz_sign_item_tx(d, j), d->items[j].tx_len, &ptx)) continue;
            gz_sign_txid(gz_sign_item_tx(d, j), d->items[j].tx_len, ptxid);
            if (memcmp(ptxid, spent, 32) != 0) continue;
            if (!gz_sign_tx_output(&ptx, rd32(spent + 32), &amount, &script, &slen) || amount != it->spent_amount ||
                slen != 34 || memcmp(script, it->spent_script, 34) != 0)
                return 0;
            found = 1;
        }
        if (!found) return 0;
        gz_sign_tx_sighash(&tx, it->spent_amount, it->spent_script, sg->round_digest[i]);
    }
    return 1;
}

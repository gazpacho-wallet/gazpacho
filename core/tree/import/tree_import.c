/* The tree through the imported SuperScalar builder (tree_import.h). */
#include "gazpacho/tree_import.h"

#include "superscalar/factory.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <secp256k1_schnorrsig.h>
#include <stdlib.h>
#include <string.h>

/* ----------------------------------------------------- crypto provider */

static int parse_point(const secp256k1_context *ctx, const uint8_t pub[33], secp256k1_pubkey *pk)
{
    if (pub[0] != 2 && pub[0] != 3) return 0;
    return secp256k1_ec_pubkey_parse(ctx, pk, pub, 33);
}

static int c_point_valid(void *ctx, const uint8_t pub[33])
{
    secp256k1_pubkey pk;
    return parse_point(ctx, pub, &pk);
}

static int c_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    if (!parse_point(ctx, pub, &pk) || !secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &pk)) return 0;
    return secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &x);
}

static int c_agg_tweak(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest,
                       const uint8_t *merkle, uint8_t internal[32], uint8_t output[32])
{
    secp256k1_context *c = ctx;
    size_t n = n_rest + 1, i;
    secp256k1_pubkey *pks;
    const secp256k1_pubkey **ptrs;
    secp256k1_xonly_pubkey agg, outx;
    secp256k1_pubkey tweaked;
    uint8_t buf[64], tweak[32];
    int ok = 0;
    if (n_rest > GZ_TREE_MAX_MEMBERS || (n_rest && !rest)) return 0;
    pks = malloc(n * sizeof *pks);
    ptrs = malloc(n * sizeof *ptrs);
    if (!pks || !ptrs) goto done;
    if (!parse_point(c, first, &pks[0])) goto done;
    for (i = 0; i < n_rest; i++)
        if (!parse_point(c, rest[i], &pks[i + 1])) goto done;
    for (i = 0; i < n; i++) ptrs[i] = &pks[i];
    /* KeyAgg in the given order: no key sorting (BIP 327 leaves it to the caller). */
    /* The pinned secp256k1-zkp takes a scratch space first (NULL: none). */
    if (!secp256k1_musig_pubkey_agg(c, NULL, &agg, NULL, ptrs, n)) goto done;
    if (!secp256k1_xonly_pubkey_serialize(c, internal, &agg)) goto done;
    memcpy(buf, internal, 32);
    if (merkle) memcpy(buf + 32, merkle, 32);
    if (!secp256k1_tagged_sha256(c, tweak, (const unsigned char *)"TapTweak", 8, buf, merkle ? 64 : 32)) goto done;
    if (!secp256k1_xonly_pubkey_tweak_add(c, &tweaked, &agg, tweak)) goto done;
    if (!secp256k1_xonly_pubkey_from_pubkey(c, &outx, NULL, &tweaked)) goto done;
    if (!secp256k1_xonly_pubkey_serialize(c, output, &outx)) goto done;
    ok = 1;
done:
    free(pks);
    free((void *)ptrs);
    return ok;
}

void gz_tree_secp_crypto(secp256k1_context *ctx, gz_tree_crypto_t *out)
{
    out->ctx = ctx;
    out->point_valid = c_point_valid;
    out->verify = c_verify;
    out->agg_tweak = c_agg_tweak;
}

/* ------------------------------------------------------------- the build */

/* Capacity mode. Spare rule 1: every member's capacity in->capacity, the
 * leaf stock S_min(R). The solo tree's prefix check (signing-round.md 13a,
 * solo-2): every capacity c' = c - 546 - fee(1) - fee(2) - 480, every leaf
 * stock 546, so that the import's output into each one-member leaf pair is
 * exactly the solo tree's channel of c (E1). 1 if the import took both. */
static int set_capacities(factory_t *f, const gz_tree_build_in_t *in)
{
    int solo = in->leaf_form == GZ_TREE_LEAF_FORM_SOLO;
    uint64_t *caps, stock = solo ? GZ_TREE_DUST_SAT : gz_tree_spare_min(in->tree_feerate);
    uint64_t cap = solo ? gz_tree_solo_import_capacity(in->capacity, in->tree_feerate) : in->capacity;
    int ok;
    if (stock == GZ_TREE_FEE_INVALID || cap == 0) return 0;
    caps = calloc(in->n_members, sizeof *caps);
    if (!caps) return 0;
    for (uint32_t i = 0; i < in->n_members; i++) caps[i] = cap;
    ok = factory_set_member_capacities(f, caps, in->n_members) && factory_set_leaf_stock(f, stock);
    free(caps);
    return ok;
}

/* The imported builder on `in`, in signing-round.md section 13's order, up to
 * and including its own fee audit. On GZ_TREE_I_OK *fp holds the built
 * factory (free it with free_factory). */
static gz_tree_i_err_t build_factory(secp256k1_context *ctx, const gz_tree_build_in_t *in, factory_t **fp)
{
    size_t n, i;
    secp256k1_pubkey *pks = NULL;
    factory_t *f = NULL;
    gz_tree_i_err_t err = GZ_TREE_I_ARGUMENT;
    *fp = NULL;
    if (!ctx || !in || !in->levels || !in->host_key || !in->member_keys || in->n_levels < 1
        || in->n_levels > GZ_TREE_MAX_LEVELS || in->n_members < 1 || in->n_members > GZ_TREE_MAX_MEMBERS
        || (in->profile != 0 && in->profile != GZ_TREE_PROFILE_INTERIM && in->profile != GZ_TREE_PROFILE_D2)
        || (in->spare_rule != GZ_TREE_SPARE_RULE_0
            && (in->spare_rule != GZ_TREE_SPARE_RULE_1 || in->profile != GZ_TREE_PROFILE_D2))
        || (in->leaf_form != GZ_TREE_LEAF_FORM_PAIR
            && (in->leaf_form != GZ_TREE_LEAF_FORM_SOLO || in->profile != GZ_TREE_PROFILE_D2
                || in->spare_rule != GZ_TREE_SPARE_RULE_0)))
        return GZ_TREE_I_ARGUMENT;
    n = (size_t)in->n_members + 1;
    pks = calloc(n, sizeof *pks);
    f = calloc(1, sizeof *f);
    if (!pks || !f) { err = GZ_TREE_I_NO_MEMORY; goto done; }
    if (!parse_point(ctx, in->host_key, &pks[0])) goto done;
    for (i = 1; i < n; i++)
        if (!parse_point(ctx, in->member_keys[i - 1], &pks[i])) goto done;

    /* signing-round.md section 13, in this order. */
    factory_init_from_pubkeys(f, ctx, pks, n, GZ_TREE_SLICE1_STEP, GZ_TREE_SLICE1_STATES);
    /* It returns nothing: check each of the nine arrays it allocates. */
    if (!f->keypairs || !f->pubkeys || !f->profiles || !f->dist_partial_sigs || !f->leaf_layers
        || !f->leaf_node_indices || !f->nodes || !f->node_l_stock_hashes || !f->node_l_stock_hash_valid) {
        err = GZ_TREE_I_NO_MEMORY;
        goto done;
    }
    /* Never empty: n_levels >= 1. It refuses a list it cannot hold. */
    if (!factory_set_level_arity(f, in->levels, in->n_levels)) { err = GZ_TREE_I_REFUSED; goto done; }
    factory_set_static_near_root(f, in->fixed_levels);
    factory_set_ps_subfactory_arity(f, 1);
    factory_set_l_stock_csv(f, in->lstock_csv);
    if (!factory_set_placement_mode(f, PLACEMENT_SEQUENTIAL)) { err = GZ_TREE_I_REFUSED; goto done; }
    f->use_tree_anchor = 1;
    f->use_hashlock_poison = 0;
    f->tree_fee_rate = in->tree_feerate;
    f->build_quiet = 1;                                            /* no printing; changes no byte */
    /* Design 2 (DESIGN-2-BUILD.md 2.3, D2B-2): the builder's end height 0,
     * so the pin adds no timeout leaf to any tree output (factory.c:266) or
     * to the channel (:709, :1541, :1889); the spare liquidity's CSV leaf
     * does not depend on it (:1638). E never reaches the builder. */
    f->cltv_timeout = in->profile == GZ_TREE_PROFILE_D2 ? 0 : in->end_height;
    /* Spare rule 1 (terms.md 4.2a, B0-3): the import's capacity mode (#495):
     * every member's capacity c, every leaf's stock S_min(R); the tree is then
     * sized bottom-up and factory_build_tree refuses a funding output other
     * than the root's need. Both setters refuse a value out of range. */
    /* The solo tree's prefix check: the same capacity mode with c' and stock 546 (signing-round.md 13a). */
    if ((in->spare_rule == GZ_TREE_SPARE_RULE_1 || in->leaf_form == GZ_TREE_LEAF_FORM_SOLO) && !set_capacities(f, in)) {
        err = GZ_TREE_I_REFUSED;
        goto done;
    }
    /* A script that is not a 34-byte P2TR is refused here, and one that is
     * not the root's aggregate by factory_build_tree. */
    if (!factory_set_funding(f, in->funding_txid, in->funding_vout, in->funding_amount, in->funding_script, 34)) {
        err = GZ_TREE_I_REFUSED;
        goto done;
    }
    if (!factory_build_tree(f)) { err = GZ_TREE_I_REFUSED; goto done; }
    /* The import's own audit, from the bytes: version 3, one anchor, last,
     * and exactly the agreed rate for each transaction's signed size. */
    if (!factory_check_tree_fees(f, NULL, 0)) { err = GZ_TREE_I_REFUSED; goto done; }
    err = GZ_TREE_I_OK;
done:
    free(pks);                       /* factory_init_from_pubkeys copied the keys */
    if (err != GZ_TREE_I_OK && f) {
        factory_free(f);             /* frees whatever was allocated */
        free(f);
        f = NULL;
    }
    *fp = f;
    return err;
}

static void free_factory(factory_t *f)
{
    if (f) {
        factory_free(f);
        free(f);
    }
}

gz_tree_i_err_t gz_tree_import_capacity_funding(secp256k1_context *ctx, const gz_tree_build_in_t *in, uint64_t *out)
{
    size_t n, i;
    secp256k1_pubkey *pks = NULL;
    factory_t *f = NULL;
    gz_tree_i_err_t err = GZ_TREE_I_ARGUMENT;
    if (!out) return GZ_TREE_I_ARGUMENT;
    *out = 0;
    if (!ctx || !in || !in->levels || !in->host_key || !in->member_keys || in->n_levels < 1
        || in->n_levels > GZ_TREE_MAX_LEVELS || in->n_members < 1 || in->n_members > GZ_TREE_MAX_MEMBERS
        || in->profile != GZ_TREE_PROFILE_D2 || in->spare_rule != GZ_TREE_SPARE_RULE_1
        || in->leaf_form != GZ_TREE_LEAF_FORM_PAIR)
        return GZ_TREE_I_ARGUMENT;
    n = (size_t)in->n_members + 1;
    pks = calloc(n, sizeof *pks);
    f = calloc(1, sizeof *f);
    if (!pks || !f) { err = GZ_TREE_I_NO_MEMORY; goto done; }
    if (!parse_point(ctx, in->host_key, &pks[0])) goto done;
    for (i = 1; i < n; i++)
        if (!parse_point(ctx, in->member_keys[i - 1], &pks[i])) goto done;
    /* build_factory's setup, in the same order, up to the capacities. */
    factory_init_from_pubkeys(f, ctx, pks, n, GZ_TREE_SLICE1_STEP, GZ_TREE_SLICE1_STATES);
    if (!f->keypairs || !f->pubkeys || !f->profiles || !f->dist_partial_sigs || !f->leaf_layers
        || !f->leaf_node_indices || !f->nodes || !f->node_l_stock_hashes || !f->node_l_stock_hash_valid) {
        err = GZ_TREE_I_NO_MEMORY;
        goto done;
    }
    err = GZ_TREE_I_REFUSED;
    if (!factory_set_level_arity(f, in->levels, in->n_levels)) goto done;
    factory_set_static_near_root(f, in->fixed_levels);
    factory_set_ps_subfactory_arity(f, 1);
    factory_set_l_stock_csv(f, in->lstock_csv);
    if (!factory_set_placement_mode(f, PLACEMENT_SEQUENTIAL)) goto done;
    f->use_tree_anchor = 1;
    f->use_hashlock_poison = 0;
    f->tree_fee_rate = in->tree_feerate;
    f->build_quiet = 1;
    f->cltv_timeout = 0;
    if (!set_capacities(f, in) || !factory_capacity_funding_amount(f, out)) { *out = 0; goto done; }
    err = GZ_TREE_I_OK;
done:
    free(pks);
    free_factory(f);
    return err;
}

gz_tree_i_err_t gz_tree_import_build(secp256k1_context *ctx, const gz_tree_build_in_t *in, gz_tree_import_t *out)
{
    size_t i;
    factory_t *f = NULL;
    gz_tree_i_err_t err;
    if (!out) return GZ_TREE_I_ARGUMENT;
    memset(out, 0, sizeof *out);
    if ((err = build_factory(ctx, in, &f)) != GZ_TREE_I_OK) goto done;
    err = GZ_TREE_I_ARGUMENT;
    if (f->n_nodes > GZ_TREE_MAX_NODES) { err = GZ_TREE_I_TOO_BIG; goto done; }
    out->n_nodes = (uint16_t)f->n_nodes;
    for (i = 0; i < f->n_nodes; i++) {
        const factory_node_t *nd = &f->nodes[i];
        size_t k;
        if (nd->unsigned_tx.len > GZ_TREE_MAX_TX || nd->parent_vout > 255) { err = GZ_TREE_I_TOO_BIG; goto done; }
        if (nd->spending_spk_len != 34) { err = GZ_TREE_I_REFUSED; goto done; }
        /* Signers: the host, then members in tree order, consecutive. */
        if (nd->n_signers < 2 || nd->signer_indices[0] != 0) { err = GZ_TREE_I_SIGNERS; goto done; }
        for (k = 2; k < nd->n_signers; k++)
            if (nd->signer_indices[k] != nd->signer_indices[k - 1] + 1) { err = GZ_TREE_I_SIGNERS; goto done; }
        out->node[i].kind = nd->type == NODE_STATE ? GZ_NODE_LEAF_STATE
                          : nd->type == NODE_KICKOFF && nd->is_static_only ? GZ_NODE_FIXED
                          : nd->type == NODE_KICKOFF ? GZ_NODE_LEAF_KICKOFF : 0;
        out->node[i].is_ps_leaf = nd->is_ps_leaf ? 1 : 0;
        out->node[i].n_signers = (uint16_t)nd->n_signers;
        out->node[i].parent = (int16_t)nd->parent_index;
        out->node[i].parent_vout = (uint8_t)nd->parent_vout;
        out->node[i].tx_len = (uint16_t)nd->unsigned_tx.len;
        memcpy(out->node[i].tx, nd->unsigned_tx.data, nd->unsigned_tx.len);
        out->node[i].spent_amount = nd->input_amount;
        memcpy(out->node[i].spent_script, nd->spending_spk, 34);
    }
    err = GZ_TREE_I_OK;
done:
    if (err != GZ_TREE_I_OK) out->n_nodes = 0;
    free_factory(f);
    return err;
}

gz_tree_i_err_t gz_tree_import_distribution(secp256k1_context *ctx, const gz_tree_build_in_t *in,
                                            const uint8_t (*scripts)[34], uint32_t E, uint8_t *tx, size_t cap,
                                            size_t *len, uint8_t sighash[32])
{
    factory_t *f = NULL;
    tx_output_t *outs = NULL;
    gz_tree_i_err_t err;
    size_t n, i;
    if (!scripts || !tx || !len || !sighash || !in || in->profile != GZ_TREE_PROFILE_D2) return GZ_TREE_I_ARGUMENT;
    *len = 0;
    if ((err = build_factory(ctx, in, &f)) != GZ_TREE_I_OK) return err;
    err = GZ_TREE_I_REFUSED;
    n = in->n_members;
    outs = calloc(n, sizeof *outs);
    if (!outs) { err = GZ_TREE_I_NO_MEMORY; goto done; }
    /* The amounts. Spare rule 0: no member capacities are set
     * (f->member_capacity NULL) and no client amounts are given, so the import
     * reads each member's capacity from its leaf (dist_client_capacity: the
     * channel output) and takes the client-amounts branch of
     * factory_compute_distribution_outputs_balanced: each capacity + an equal
     * share of the rest, the remainder and the anchor on output 0
     * (factory.c:5368-5389, 5540-5602; safety-rule.md SR-7, rev158b L1).
     * Spare rule 1 (capacity mode): distribution_outputs_capacity, each
     * capacity c + its leaf's whole stock (K = 1) + an equal share of the
     * rest, the remainder and the anchor on output 0. Every leaf's stock is
     * the same S_min(R), so that is the rules' split (payout.c: each channel
     * output + an equal share), compared byte for byte below.
     * The solo tree (solo-2): the same capacity branch, each c' + 546 + an
     * equal share. c' + 546 is c less the same constant for every member, so
     * the shares and the remainder are the solo tree's c + an equal share
     * (exit.md 3.1a), compared byte for byte likewise (E1). */
    if ((f->member_capacity != NULL)
        != (in->spare_rule == GZ_TREE_SPARE_RULE_1 || in->leaf_form == GZ_TREE_LEAF_FORM_SOLO))
        goto done;
    if (factory_compute_distribution_outputs_balanced(f, outs, n, factory_distribution_fee(f, n), NULL, 0) != n)
        goto done;
    /* The member's payout script in place of the import's factory-key script. */
    for (i = 0; i < n; i++) {
        if (scripts[i][0] != 0x51 || scripts[i][1] != 0x20) { err = GZ_TREE_I_ARGUMENT; goto done; }
        memcpy(outs[i].script_pubkey, scripts[i], 34);
        outs[i].script_pubkey_len = 34;
    }
    /* Lock time E, nSequence 0xFFFFFFFE, the anchor taken from output 0 and
     * appended last when output 0 exceeds it (factory.c:5224-5262). */
    if (!factory_build_distribution_tx_unsigned(f, outs, n, E)) goto done;
    if (f->dist_unsigned_tx.len > cap) { err = GZ_TREE_I_TOO_BIG; goto done; }
    memcpy(tx, f->dist_unsigned_tx.data, f->dist_unsigned_tx.len);
    *len = f->dist_unsigned_tx.len;
    memcpy(sighash, f->dist_sighash, 32);
    err = GZ_TREE_I_OK;
done:
    free(outs);
    free_factory(f);
    return err;
}

static int import_cb(void *ctx, const gz_tree_build_in_t *in, gz_tree_import_t *out)
{
    return gz_tree_import_build(ctx, in, out) == GZ_TREE_I_OK;
}

static int distribution_cb(void *ctx, const gz_tree_build_in_t *in, const uint8_t (*scripts)[34], uint32_t E,
                           uint8_t *tx, size_t cap, size_t *len, uint8_t sighash[32])
{
    return gz_tree_import_distribution(ctx, in, scripts, E, tx, cap, len, sighash) == GZ_TREE_I_OK;
}

void gz_tree_import_member_check(secp256k1_context *ctx, gz_tree_member_in_t *in, const gz_tree_proposal_t *p,
                                 gz_tree_t *t, gz_tree_import_t *scratch, gz_tree_verdict_t *v)
{
    if (in) {
        in->import_build = import_cb;
        in->import_distribution = distribution_cb;
        in->import_ctx = ctx;
        in->import_out = scratch;
        in->flags = 0;   /* the program's path always runs the import (GZ_TREE_CHECK_NO_IMPORT is the signer's) */
    }
    gz_tree_member_check(in, p, t, v);
}

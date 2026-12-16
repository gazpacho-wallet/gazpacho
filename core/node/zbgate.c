/* The zero-balance gate on the composite's path (spec/safety-rule.md 12;
 * core/tree's gz_tree_profile and gz_tree_zb_decide).
 *
 * Every change to what a member is owed in a factory (the channel's opening
 * split, an HTLC added, a fee credit, a rotation, a splice or swap-in, a
 * close paying more than 0) MUST be put to gz_c_zb_credit first, and is
 * made only on GZ_ZB_OK. The channel part (chanpart.c, C513) calls this at
 * the open and at every start, and through the engine's gate at every update
 * that would credit the member; its INTERIM test, channel_interim_zero_balance,
 * is required by tools/check-zero-balance-gate.py.
 *
 * THE PROFILE IS DERIVED EACH TIME from the tree the member holds: the
 * signing engine's items for the factory's round (the unsigned bytes it
 * signed, with their signers), which a start or a restore rebuilds from the
 * saved round_propose. No flag, slice, saved profile or word of the host is
 * read, so after a restore the profile is derived again from what is held.
 * A round not held (left memory, another state, the work space busy) gives
 * UNKNOWN, which the gate refuses: it fails closed.
 *
 * Design 2 needs the held payouts and their verifier: the verifier is core
 * /tree's gz_tree_held_d2_payouts (piece C4), but the node does not hold
 * design-2 rounds yet (no member payout script in the lobby; pieces H1 and
 * G2), so it passes no payouts, no factory here is design 2, and every
 * credit is refused. The tree_profile the funding engine saves at Live is
 * therefore 1 (INTERIM) or none until then. */
#include "internal.h"
#include <string.h>

/* The round that holds factory `funding` of lobby `scope` for this member,
 * signed by it: Complete (acked) or Live. Two such rounds (one funding
 * output, two trees) give none: which tree is the factory's is not for the
 * slot order to say, so the gate refuses. */
static const gz_sign_round_t *zb_round(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    const gz_sign_round_t *found = NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_LIVE) continue;
        if (memcmp(r->def.outer_digest, scope, 32) != 0) continue;
        if (memcmp(r->def.funding_txid, funding->txid, 32) != 0 || r->def.funding_vout != funding->vout) continue;
        if (found) return NULL;
        found = r;
    }
    return found;
}

/* The held tree as core/tree reads it: per item its bytes, their txid and
 * its signers, which must be the host then a run of members (core/tree finds
 * each node's parent from the bytes, and refuses a run outside the members).
 * 0 if the items cannot be such a tree. */
static int zb_held_tree(const gz_sign_def_t *d, gz_tree_t *t)
{
    memset(t, 0, sizeof *t);
    if (d->n_items > GZ_NODE_MAX_TREE || d->n_participants > GZ_SIGN_MAX_PARTICIPANTS) return 0;
    t->n_members = (uint32_t)d->n_participants - 1u;
    t->n_nodes = d->n_items;
    for (uint16_t i = 0; i < d->n_items; i++) {
        const gz_sign_item_t *it = &d->items[i];
        gz_tree_node_t *n = &t->node[i];
        if (it->tx_len > GZ_TREE_MAX_TX || it->n_signers > GZ_SIGN_MAX_SIGNERS || it->signers[0] != 0) return 0;
        for (uint8_t k = 2; k < it->n_signers; k++)
            if (it->signers[k] != it->signers[1] + k - 1u) return 0;
        n->first = (uint16_t)(it->signers[1] - 1u);
        n->count = (uint16_t)(it->n_signers - 1u);
        n->tx_len = it->tx_len;
        memcpy(n->tx, gz_sign_item_tx(d, i), it->tx_len);
        gz_tx_txid(n->tx, n->tx_len, n->txid);
    }
    return 1;
}

gz_zb_t gz_c_zb_credit(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint64_t owed_held,
                       uint64_t owed_new, gz_tree_profile_t *profile)
{
    gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
    const gz_sign_round_t *r;
    gz_tree_profile_in_t in;
    /* sign_on: the engine and its work space are set (signslot.c) */
    if (c && scope && funding && !c->cfg.host && c->sign_on && c->cfg.tree_crypto &&
        !c->busy[ENG_SIGN] && (r = zb_round(c, scope, funding)) != NULL && zb_held_tree(&r->def, c->sg_tree)) {
        memset(&in, 0, sizeof in);
        in.t = c->sg_tree;
        in.participants = r->def.participants;
        in.n_participants = r->def.n_participants;
        in.funding_txid = r->def.funding_txid;
        in.funding_vout = r->def.funding_vout;
        in.end_height = r->def.end_height;
        in.lstock_csv = GZ_TREE_LSTOCK_DEFAULT;   /* Slice 1's, both sides (signslot.c sg_conditions) */
        in.crypto = (const gz_tree_crypto_t *)c->cfg.tree_crypto;
        /* no design-2 rounds held before H1/G2: no payouts, never design 2 here */
        p = gz_tree_profile(&in);
    }
    if (profile) *profile = p;
    return gz_tree_zb_decide(p, owed_held, owed_new);
}

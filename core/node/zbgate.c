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
 * Design 2 (B9-2; docs/notes/d2-open.md 3.2; M-6): a held design-2 round's
 * items are split by the tree's size by the rules (gz_sg_d2_held): items 0
 * to n_nodes - 1 are the tree, the rest its payouts (G1), which go to core
 * /tree's verifier gz_tree_held_d2_payouts with the member's own payout
 * script. A design-2 round whose items cannot be split so answers UNKNOWN.
 * The B0-3 gate condition (safety-rule.md 12, "The gate in code"; terms.md
 * D-b03spec-8) is kept as a separate check on the answer: DESIGN2 stands
 * only while the member holds, fully signed, the kickoff payout of its own
 * leaf (#215; exit.md 3.1). It is asked of every design-2 factory, whatever
 * its spare rule (record 52; rule 1 since B0-3, rule 0 for a factory saved
 * before it): the stricter reading credits no factory without the payout.
 *
 * The solo tree (P4; safety-rule.md 3a, "The zero-balance gate (12) for a solo-tree factory"): THE GATE IS NOT
 * LIFTED FOR IT, it is taught it. A held round whose saved proposal carries record 54 is read as the solo tree
 * (gz_sg_d2_held answers GZ_SG_HELD_SOLO; its verifier is gz_tree_held_solo_payouts). It may be credited only
 * when the byte profile is SOLO, as the records say (revssb M5), the member's whole path is held fully signed
 * and every signature verifies again on this call (gz_tree_solo_path_signed: its tree transactions, the
 * distribution, every tree payout of the path, its channel payout), and the round is Live (C11): the attempt
 * whose funding is buried, never one only acked. The fee rate, fixed levels and funding amount of the saved
 * proposal must be the frozen terms' (GZ_ZBW_TERMS), its key at the member's seat the member's own for the lobby,
 * and its end height the round's (gz_sg_d2_held). There is no kickoff-payout condition. Every refusal names its
 * reason (gz_c_zb_credit_why). No solo round can be held today: proposing, joining, loading and binding one
 * are all still refused (SOLO-TREE.md 6), so only tests reach these lines.
 *
 * The host's side (gz_c_zb_credit_host; test builds only, D-payon-2): a host offers a member nothing that its own
 * saved factory does not let that member hold. The same questions of the host's own round, for the member at the
 * seat the channel is on, whose payout script is the one the signed proposal names (record 64). A host's round has
 * no Live state, so its caller says whether its own chain view found that very funding buried (channel_live). The last
 * question, the exit engine's walk, is the member's alone (D-fix462b-1, [OPTIONS], SOLO-SWITCHES.md): what the host's engine holds is its own
 * recovery, which pays no member, and no message tells it what a member's engine holds. The host's answer protects the
 * member twice, never instead: the member's own gate is asked on the member's own factory. */
#include "internal.h"
#include <string.h>

/* The round that holds factory `funding` of lobby `scope` for this member,
 * signed by it: Complete (acked) or Live; at the host, Complete or Done (every ack in). Two such rounds (one funding
 * output, two trees) give none: which tree is the factory's is not for the
 * slot order to say, so the gate refuses. */
static const gz_sign_round_t *zb_round(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    const gz_sign_round_t *found = NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (c->cfg.host) {
            if (r->state != GZ_SIGN_ROUND_DONE && r->state != GZ_SIGN_ROUND_COMPLETE) continue;   /* RULE-NODE:ZB_HOST_SIGNED */
        } else if (r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_LIVE) continue;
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
static int zb_held_tree(const gz_sign_def_t *d, size_t n_nodes, gz_tree_t *t)
{
    memset(t, 0, sizeof *t);
    if (d->n_items > GZ_NODE_MAX_TREE || n_nodes > d->n_items ||
        d->n_participants > GZ_SIGN_MAX_PARTICIPANTS)
        return 0;
    t->n_members = (uint32_t)d->n_participants - 1u;
    t->n_nodes = (uint16_t)n_nodes;
    for (uint16_t i = 0; i < n_nodes; i++) {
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

/* The B0-3 gate condition (safety-rule.md 12): after the held set passed (c->sg_d2's rebuild, t2 and ps2),
 * the member's own leaf's kickoff payout is among the payouts and its final signature is held. 1 if so. */
static int zb_kickoff_held(const gz_node_t *c, const gz_sign_round_t *r, size_t n_nodes)
{
    const sg_d2_t *d = c->sg_d2;
    uint32_t own = (uint32_t)r->me - 1u;
    for (uint16_t l = 0; l < d->t2.n_nodes; l++) {
        const gz_tree_node_t *leaf = &d->t2.node[l];
        if (leaf->kind != GZ_NODE_LEAF_STATE || leaf->first != own || leaf->count != 1 || leaf->parent < 0) continue;
        for (uint16_t j = 0; j < d->ps2.n; j++) {
            const gz_payout_t *q = &d->ps2.p[j];
            if (q->kind != GZ_PAYOUT_TREE || q->node != leaf->parent || q->vout != leaf->parent_vout) continue;
            return q->first == own && q->count == 1 && n_nodes + j < r->def.n_items && r->have_final[n_nodes + j];
        }
        return 0;
    }
    return 0;
}

/* P4: the node's own check of one held item with its final signature (gz_tree_solo_path_signed's verifier). */
static int zb_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    return gz_sign_tx_verify((const secp256k1_context *)ctx, tx, len, amount, script);
}

/* P4 (safety-rule.md 3a): after the held solo set passed (c->sg_d2's rebuild, t2 and ps2), the member's whole
 * path is held with its final signatures, each verified against the output it spends. 1 if so. */
static int zb_solo_signed(gz_node_t *c, const gz_sign_round_t *r, gz_zb_reason_t *why)
{
    sg_d2_t *d = c->sg_d2;
    gz_tree_solo_signed_t g;
    memset(&g, 0, sizeof g);
    g.held = &d->held;
    g.final_sig = (const uint8_t(*)[64])r->final_sig;
    g.have_final = r->have_final;
    g.verify = zb_verify;
    g.verify_ctx = (void *)(uintptr_t)c->cfg.secp;
    /* The work space is the host proposal's record-44 buffer: it is in use only inside sign-begin, between
     * the proposal's build and its encoding, and no credit is decided there. A buffer of the gate's own would
     * be paid once per node process (tests/node/test_node_sizing.c's bounds). */
    _Static_assert(sizeof d->rec44 >= GZ_PAYOUT_TX_MAX + 68, "one held item with its signature fits");
    g.work = d->rec44;
    g.work_cap = sizeof d->rec44;
    return c->cfg.secp && gz_tree_solo_path_signed(&g, why);
}

gz_zb_t gz_c_zb_credit(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint64_t owed_held,
                       uint64_t owed_new, gz_tree_profile_t *profile)
{
    return gz_c_zb_credit_why(c, scope, funding, owed_held, owed_new, profile, NULL);
}

/* The answer for the member at `seat` of the held round r (NULL: none is held), whose funding is Live or not. `walk`:
 * whether this node's exit engine holds the member's end-date walk over `funding` is asked too. Only a member has one. */
static gz_zb_t zb_answer(gz_node_t *c, const gz_sign_round_t *r, uint32_t seat, int live, int walk,
                         const uint8_t scope[32], const gz_outpoint_t *funding, uint64_t owed_held, uint64_t owed_new,
                         gz_tree_profile_t *profile, gz_zb_reason_t *why)
{
    gz_zb_reason_t w = {GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1};
    int solo_live = 0;
    gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
    gz_tree_profile_in_t in;
    size_t n_nodes = 0;
    int d2 = 0;
    if (r != NULL &&
        (!r->def.design2 || (d2 = gz_sg_d2_held(c, r, seat, &n_nodes, &w.why)) != 0) &&       /* RULE-NODE:ZB_D2_SPLIT */
        zb_held_tree(&r->def, d2 ? n_nodes : r->def.n_items, c->sg_tree)) {
        memset(&in, 0, sizeof in);
        in.t = c->sg_tree;
        in.participants = r->def.participants;
        in.n_participants = r->def.n_participants;
        in.funding_txid = r->def.funding_txid;
        in.funding_vout = r->def.funding_vout;
        in.end_height = r->def.end_height;
        in.lstock_csv = GZ_TREE_LSTOCK_DEFAULT;   /* Slice 1's, both sides (signslot.c sg_conditions) */
        in.crypto = (const gz_tree_crypto_t *)c->cfg.tree_crypto;
        if (d2) {   /* the payouts after the tree's items, to the held set's verifier */
            in.n_payouts = r->def.n_items - n_nodes;
            in.design2_payouts = gz_tree_held_d2_payouts;
            if (d2 == GZ_SG_HELD_SOLO) in.design2_payouts = gz_tree_held_solo_payouts;   /* RULE-NODE:ZB_SOLO_VERIFIER */
            in.design2_ctx = &c->sg_d2->held;
        }
        p = gz_tree_profile(&in);
        w.why = p == GZ_PROFILE_DESIGN2 ? GZ_ZBW_OK : GZ_ZBW_NOT_DESIGN2;
        if (p == GZ_PROFILE_DESIGN2 && (!d2 || !zb_kickoff_held(c, r, n_nodes))) p = GZ_PROFILE_UNKNOWN;   /* RULE-NODE:ZB_B03_KICKOFF */
        if (w.why == GZ_ZBW_OK && p != GZ_PROFILE_DESIGN2) w.why = GZ_ZBW_KICKOFF;
        if (d2 == GZ_SG_HELD_SOLO) {
            /* P4 (safety-rule.md 3a): the records name the solo tree, so the bytes must (revssb M5); then the
             * whole path signed and verified; then Live; then the exit engine's plan and payouts of this funding */
            if (p != GZ_PROFILE_SOLO) {                                                 /* RULE-NODE:ZB_SOLO_FORM_AGREES */
                p = GZ_PROFILE_UNKNOWN;
                if (gz_tree_held_solo_check(&c->sg_d2->held, &w)) w.why = GZ_ZBW_PROFILE;   /* the reason, named */
            } else if (!zb_solo_signed(c, r, &w)) {                                     /* RULE-NODE:ZB_SOLO_PATH_SIGNED */
                p = GZ_PROFILE_UNKNOWN;
            } else if (!live) {                                                         /* RULE-NODE:ZB_SOLO_LIVE */
                w.why = GZ_ZBW_NOT_LIVE;
            } else if (walk && !gz_xs_solo_walk_held(c, scope, funding)) {              /* RULE-NODE:ZB_SOLO_WALK_HELD */
                w.why = GZ_ZBW_NO_WALK;      /* the exit engine holds no plan or no payouts of it: nothing pays at E */
            } else {
                solo_live = 1;
            }
        } else if (p == GZ_PROFILE_SOLO) {                                              /* RULE-NODE:ZB_SOLO_ONLY_BY_54 */
            p = GZ_PROFILE_UNKNOWN;          /* solo bytes under records that name another tree: no tree at all */
            w.why = GZ_ZBW_PROFILE;
        }
    }
    if (profile) *profile = p;
    if (why) *why = w;
    if (p == GZ_PROFILE_SOLO) return gz_tree_zb_decide_solo(p, solo_live, owed_held, owed_new);
    return gz_tree_zb_decide(p, owed_held, owed_new);
}

gz_zb_t gz_c_zb_credit_why(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint64_t owed_held,
                           uint64_t owed_new, gz_tree_profile_t *profile, gz_zb_reason_t *why)
{
    const gz_sign_round_t *r = NULL;
    /* sign_on: the engine and its work space are set (signslot.c) */
    if (c && scope && funding && !c->cfg.host && c->sign_on && c->cfg.tree_crypto && !c->busy[ENG_SIGN] &&
        (r = zb_round(c, scope, funding)) != NULL)
        return zb_answer(c, r, r->me, r->state == GZ_SIGN_ROUND_LIVE, 1, scope, funding, owed_held, owed_new, profile, why);
    return zb_answer(c, NULL, 0, 0, 1, scope, funding, owed_held, owed_new, profile, why);
}

#ifdef GZ_TEST_KINDS
gz_zb_t gz_c_zb_credit_host(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, uint32_t seat,
                            int live, uint64_t owed_held, uint64_t owed_new, gz_tree_profile_t *profile,
                            gz_zb_reason_t *why)
{
    const gz_sign_round_t *r = NULL;
    if (c->cfg.host && c->cfg.tree_crypto && c->sign_on && !c->busy[ENG_SIGN]) r = zb_round(c, scope, funding);
    if (r && !r->def.design2) r = NULL;   /* a factory of the first design holds no balance, whoever asks */
    return zb_answer(c, r, seat, live, 0, scope, funding, owed_held, owed_new, profile, why);   /* RULE-NODE:ZB_HOST_NO_WALK */
}
#endif

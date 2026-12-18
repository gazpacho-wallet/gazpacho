/* The signer's tree hold for both roles: gz_sg_tree_hold and the bind's
 * check of it (docs/notes/d2-open.md 7, TH-1 to TH-6; C569 (b), register
 * row 591; spec/safety-rule.md C1, "sign only what you built"). SL2-B9
 * piece B9-3.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The node hands the signer a creation round's inputs, never a tree: the
 * saved round_propose, the scope's outer and frozen terms records with the
 * host's signatures on them, and the round_id its party signed. The signer
 * recomputes the scope from the terms bytes, takes the host key from those
 * terms, verifies both terms signatures and the host's record-240 signature
 * on the proposal under that key, and builds the tree and its payouts itself
 * with core/tree's rules (profile D2), as gz_sg_sweep_hold builds its tree.
 * A channel bind is checked against this hold only (gz_sg_ch_bind, TH-4):
 * with no hold there is no bind. */
#include "internal.h"
#include "gazpacho/lobby.h"
#include "gazpacho/round_msg.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

static sg_hold_t *hold_of(gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < SG_HOLD_MAX; i++)   /* a scope is public: memcmp is fine */
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, scope, 32) == 0) return &sg->holds[i];
    return NULL;
}

void sg_hold_forget(gz_signer_t *sg, const uint8_t scope[32])
{
    sg_hold_t *h = hold_of(sg, scope);
    if (h) gzw_wipe(h, sizeof *h);
}

/* 1 if a channel of the scope is bound. */
static int scope_bound(const gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < GZ_SG_CH_MAX; i++)
        if (sg->chans[i].used && memcmp(sg->chans[i].slot.scope, scope, 32) == 0) return 1;
    return 0;
}

/* What the hold keeps, read from the signer's own build (sg->work and
 * sg->hold_pay): every tree txid, every payout txid (with the proposal's
 * record-64 scripts), each member's factory key and kickoff -> leaf pair. */
static gz_sg_err_t read_hold(gz_signer_t *sg, const gz_tree_proposal_t *p, uint32_t n, sg_hold_t *t)
{
    const gz_tree_t *w = &sg->work;
    const gz_payouts_t *ps = &sg->hold_pay;
    uint8_t sh[32];
    size_t len;
    uint32_t i;
    /* one creation tier holds every tree transaction and every payout (G1) */
    if (w->n_members != n || w->n_nodes == 0 || (uint32_t)w->n_nodes + ps->n > GZ_SIGN_MAX_ITEMS) return GZ_SG_E_HOLD;
    for (i = 0; i < w->n_nodes; i++) memcpy(t->tree_txid[i], w->node[i].txid, 32);
    for (i = 0; i < ps->n; i++)
        if (gz_payout_tx(ps, &ps->p[i], p->payout_scripts, sg->hold_buf, sizeof sg->hold_buf, &len, t->payout_txid[i], sh) !=
            GZ_PAYOUT_OK)
            return GZ_SG_E_HOLD;
    for (i = 0; i < n; i++) {
        uint16_t s = w->leaf_state[i];
        int16_t k;
        if (s >= w->n_nodes || w->node[s].kind != GZ_NODE_LEAF_STATE) return GZ_SG_E_HOLD;
        k = w->node[s].parent;
        if (k < 0 || (uint32_t)k >= w->n_nodes || w->node[k].kind != GZ_NODE_LEAF_KICKOFF) return GZ_SG_E_HOLD;
        memcpy(t->kickoff[i], w->node[k].txid, 32);
        memcpy(t->leaf[i], w->node[s].txid, 32);
        memcpy(t->member_f[i], p->participants[i + 1].factory_key, 33);
    }
    memcpy(t->host_f, p->participants[0].factory_key, 33);
    t->n_members = n;
    t->n_nodes = w->n_nodes;
    t->n_payouts = ps->n;
    return GZ_SG_OK;
}

/* TH-3: a hold of the scope that fails to build leaves no hold. While a
 * channel of the scope is bound, only which attempt the hold was is kept, so
 * that nothing binds through it (sg_hold_names finds no member) and another
 * attempt still cannot take the scope; the bound channels themselves are
 * unchanged. */
static void hold_refused(gz_signer_t *sg, const uint8_t scope[32])
{
    sg_hold_t *h = hold_of(sg, scope);
    gz_sg_slot_t sl;
    uint8_t rid[32];
    if (!h) return;
    sl = h->slot;
    memcpy(rid, h->round_id, 32);
    gzw_wipe(h, sizeof *h);
    if (scope_bound(sg, scope)) {   /* keep the attempt only, for the replacement rule */
        h->used = 1;
        h->slot = sl;
        memcpy(h->round_id, rid, 32);
    }
    gzw_wipe(rid, sizeof rid);
}

/* gz_sg_tree_hold's checks and build, for the held slot `s`: the hold in
 * `t` (all but used and slot) and the scope it computed in `scope`. The
 * inputs' check and the rebuild are rebuild.c's, shared with round_open
 * (docs/notes/signer-process.md 5.10 P-1a: "made one function that both
 * gz_sg_tree_hold and round_open call"). */
static gz_sg_err_t hold_build(gz_signer_t *sg, const sg_slot_t *s, const gz_sg_slot_t *slot, const gz_sg_hold_in_t *in,
                              uint8_t scope[32], sg_hold_t *t)
{
    sg_inputs_t *r = &sg->hold_in;
    const gz_tree_proposal_t *p = &r->m.p;
    secp256k1_keypair kp;
    uint8_t own[33], ox[32], rid[32], pscript[34];
    size_t i;
    uint32_t n, found = 0;
    int32_t at = -1;
    gz_sg_err_t e;

    /* TH-1: the scope from the terms bytes, the slot's; the host key from those terms; both terms signatures and
     * the proposal's record 240 under it (rebuild.c) */
    e = sg_read_inputs(sg, s->slot.scope, in->outer, in->outer_len, in->outer_sig, in->current, in->current_len,
                       in->current_sig, in->propose, in->propose_len, r, GZ_SG_E_HOLD);
    if (e != GZ_SG_OK) return e;
    memcpy(scope, r->od, 32);
    /* a design-2 hold needs tree_design = 2 in the terms it was given */
    if (r->o.tree_design != 2) return GZ_SG_E_HOLD;
    /* a host holds only its own lobbies: the terms name its long-term key */
    if (sg->cfg.role == GZ_SG_ROLE_HOST && (!sg->have_host || memcmp(sg->host_pub, r->o.host_key, 33) != 0))
        return GZ_SG_E_HOLD;
    /* TH-6: creation trees only, on the frozen terms record it was given */
    if (p->purpose != 1 || memcmp(p->terms_digest, r->cd, 32) != 0) return GZ_SG_E_HOLD;
    /* TH-1: only the attempt whose round_id this party signed.
     * [MILESTONE-ONLY] MT-69 (D-b93-1): until S1-9b the signer makes no
     * creation-round partial signature, so `signed_round_id` is the node's
     * journal word and this check holds only against it; S1-9b records the
     * round_id in gz_sg_partial, keeps it durably, and removes the field
     * (docs/notes/d2-open.md 7). The proposal's own round_id is recomputed
     * below from the signer's build, so record 2 cannot name another tree.
     * From S1-A piece A1a the signer's own record holds as well, within one
     * signer life: a hold of another attempt on an outpoint this signer
     * partially signed is refused (SP-10c); piece A4 makes it durable and
     * removes the field. */
    if (memcmp(r->m.round_id, in->signed_round_id, 32) != 0) return GZ_SG_E_ROUND;
    if (sg_rec_other(sg, p->funding_txid, p->funding_vout, r->m.round_id)) return GZ_SG_E_ROUND;

    /* the participants: the host's factory key first; this signer's own factory key exactly once */
    if (p->n_participants < 2 || p->n_participants - 1u > SG_HOLD_MAX_MEMBERS || !p->participants) return GZ_SG_E_HOLD;
    n = (uint32_t)p->n_participants - 1u;
    if (!p->payout_scripts || p->n_payout_scripts != n) return GZ_SG_E_HOLD;   /* record 64 */
    memset(&kp, 0, sizeof kp);
    e = sg_own_factory(sg, slot, &kp, own, ox);
    gzw_wipe(&kp, sizeof kp);
    if (e != GZ_SG_OK) return e;
    if (sg->cfg.role == GZ_SG_ROLE_HOST) {
        if (memcmp(p->participants[0].factory_key, own, 33) != 0) return GZ_SG_E_HOLD;
    } else {
        for (i = 1; i <= n; i++)
            if (memcmp(p->participants[i].factory_key, own, 33) == 0) {
                t->own = (uint32_t)i;
                found++;
            }
        if (found != 1) return GZ_SG_E_HOLD;   /* its own leaf, and only one */
    }
    /* record 64 (C2, rev259b L-2): one key-path script per member, pairwise distinct; a member's own is
     * its wallet's receive script at the node's payout index, derived here, so no payout of its path
     * pays anyone else. The host has no script in record 64. */
    if (sg->cfg.role == GZ_SG_ROLE_HOST)
        memcpy(pscript, p->payout_scripts[0], 34);
    else if (sg_receive_script(sg, in->payout_index, pscript) != GZ_SG_OK)
        return GZ_SG_E_HOLD;
    if (gz_tree_d2_scripts(p->payout_scripts, p->n_payout_scripts, n, sg->cfg.role == GZ_SG_ROLE_HOST ? 0 : t->own - 1,
                           pscript, &at) != GZ_CHK_OK)
        return GZ_SG_E_HOLD;

    /* the tree and its payouts, built here by core/tree's rules (profile D2; B0-3: the spare rule from the
     * proposal's record 52, absent: rule 0, a factory saved before rule 1) */
    e = GZ_SG_E_HOLD;
    if (sg_rebuild(sg, r, GZ_TREE_PROFILE_D2)) e = read_hold(sg, p, n, t);
    /* TH-1, TH-2 (rev259b M-1): the proposal's round_id is the one its own tree gives (signing-round.md 3),
     * recomputed from this build, so no other attempt can carry the round_id of the attempt signed */
    if (e == GZ_SG_OK &&
        (!gz_tree_d2_round_id(&sg->work, &sg->hold_pay, p->payout_scripts, r->o.chain, r->o.host_key, r->od, r->cd,
                              p->funding_txid, p->funding_vout, p->funding_amount, p->participants, p->n_participants,
                              r->m.host_random, sg->hold_buf, sizeof sg->hold_buf, rid) ||
         memcmp(rid, r->m.round_id, 32) != 0))
        e = GZ_SG_E_HOLD;
    memset(&sg->work, 0, sizeof sg->work);
    memset(&sg->hold_pay, 0, sizeof sg->hold_pay);
    memset(sg->hold_buf, 0, sizeof sg->hold_buf);
    if (e == GZ_SG_OK) memcpy(t->round_id, r->m.round_id, 32);
    return e;
}

gz_sg_err_t gz_sg_tree_hold(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_hold_in_t *in)
{
    static const sg_hold_t zero_hold;
    sg_slot_t *s;
    sg_hold_t t = zero_hold, *h;
    uint8_t scope[32];
    size_t i;
    gz_sg_err_t e;
    if (!sg_live(sg) || !slot || !in || !in->propose || !in->outer || !in->outer_sig || !in->current ||
        !in->current_sig || !in->signed_round_id)
        return GZ_SG_E_ARG;
    if (sg->cfg.frozen || slot->epoch != sg->cfg.epoch) return GZ_SG_E_EPOCH;
    s = sg_find(sg, slot->scope);
    if (!s || memcmp(&s->slot, slot, sizeof *slot) != 0) return GZ_SG_E_SLOT;
    e = hold_build(sg, s, slot, in, scope, &t);
    memset(&sg->hold_in, 0, sizeof sg->hold_in);
    if (e != GZ_SG_OK) {
        gzw_wipe(&t, sizeof t);
        hold_refused(sg, s->slot.scope);
        return e;
    }

    /* one hold per scope: another attempt's replaces it only while no channel of the scope is bound */
    h = hold_of(sg, scope);
    if (h && memcmp(h->round_id, t.round_id, 32) != 0 && scope_bound(sg, scope)) {
        gzw_wipe(&t, sizeof t);
        return GZ_SG_E_SLOT;
    }
    for (i = 0; i < SG_HOLD_MAX && !h; i++)
        if (!sg->holds[i].used) h = &sg->holds[i];
    if (!h) {
        gzw_wipe(&t, sizeof t);
        return GZ_SG_E_SLOT;
    }
    t.used = 1;
    t.slot = s->slot;
    *h = t;
    gzw_wipe(&t, sizeof t);
    return GZ_SG_OK;
}

/* TH-4: may this signer bind, under `slot`, the channel whose kickoff and
 * leaf have these txids and whose other side's factory key is `other`?
 * Only through a hold for the scope; the member's own leaf (its position in
 * the hold), the host's the member it names; the two txids a kickoff ->
 * leaf pair of that hold; `other` the factory key the hold has for the
 * other side. */
int sg_hold_names(const gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t member, const uint8_t other[33],
                  const uint8_t kickoff[32], const uint8_t leaf[32])
{
    const sg_hold_t *h = NULL;
    uint32_t pos;
    size_t i;
    for (i = 0; i < SG_HOLD_MAX && !h; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, slot->scope, 32) == 0) h = &sg->holds[i];
    /* no hold, no bind */
    if (!h) return 0;
    /* the member's own leaf; the host's named member */
    pos = sg->cfg.role == GZ_SG_ROLE_MEMBER ? h->own : member;
    if (pos == 0 || pos > h->n_members) return 0;
    if (memcmp(h->kickoff[pos - 1], kickoff, 32) != 0 || memcmp(h->leaf[pos - 1], leaf, 32) != 0) return 0;
    return memcmp(sg->cfg.role == GZ_SG_ROLE_MEMBER ? h->host_f : h->member_f[pos - 1], other, 33) == 0;
}

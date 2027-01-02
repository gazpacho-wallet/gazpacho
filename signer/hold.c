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

/* The order rule (docs/design-2026-12/SOLO-TREE.md 6; solo-3): no build
 * before the solo tree's exit piece (solo-4, which raises
 * GZ_TREE_BUILDER_VERSION_MAX to 3) loads a solo-tree factory, so until then
 * the signer holds none: the hold is refused (GZ_SG_E_HOLD) and nothing
 * binds through it. The test build test_signer_hold_solo defines it to 1 to
 * run RS-6 against the code below; the product never does. */
#ifndef GZ_SG_SOLO_HOLD
#define GZ_SG_SOLO_HOLD (GZ_TREE_BUILDER_VERSION_MAX >= 3u)
#endif

/* The solo tree and its payouts (terms.md 4.2b; exit.md 3.1a), built here
 * from the proposal and the terms alone into sg->work and sg->hold_pay: the
 * records of 4.2b step 1 (54 = 1, no 52, no 56, the default delay, no
 * hashes), the solo builder under c and R_S(root), step 4 on the bytes and
 * step 5 on the payouts against record 44. 1 on success. The contract of
 * the leaf-pair rebuild beside it (and of #316's sg_rebuild), so that the
 * creation round's rebuild can call it at the switch (solo-6). */
static int rebuild_solo(gz_signer_t *sg, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, uint32_t n,
                        const gz_tree_crypto_t *cr)
{
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t keys[SG_HOLD_MAX_MEMBERS][33];
    int32_t at = -1;
    uint32_t i;
    if (gz_tree_solo_records(p) != GZ_CHK_OK || gz_tree_params_solo(o, n, &prm) != GZ_TREE_P_OK) return 0;
    /* C8, as core/tree/checks.c makes it for a new round: the fixed levels, the tree fee rate and the funding
     * amount are the frozen terms' (prm), never the saved proposal's own. Without the rate a proposal built whole
     * at another rate, with its own R_S(root), would be held, and a channel of a tree below its terms bound. */
    if (p->fixed_levels != prm.D || p->tree_feerate != prm.tree_feerate || p->funding_amount != prm.funding_amount)
        return 0;
    for (i = 0; i < n; i++) memcpy(keys[i], p->participants[i + 1].factory_key, 33);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = p->fixed_levels;
    bi.n_members = n;
    bi.host_key = p->participants[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = 0;   /* as under D2: E enters only the payouts */
    bi.tree_feerate = p->tree_feerate;
    bi.lstock_csv = p->lstock_delay;
    memcpy(bi.funding_txid, p->funding_txid, 32);
    bi.funding_vout = p->funding_vout;
    bi.funding_amount = p->funding_amount;
    memcpy(bi.funding_script, p->funding_script, 34);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.capacity = prm.capacity;
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    return gz_tree_build(&bi, cr, &sg->work) == GZ_TREE_B_OK &&
           gz_tree_solo_tree_check(&sg->work, &bi, cr, &at) == GZ_CHK_OK &&
           gz_tree_payouts(&sg->work, p->end_height, p->tree_feerate, &sg->hold_pay) == GZ_PAYOUT_OK &&
           gz_tree_solo_payout_check(&sg->work, &sg->hold_pay, p->payout_scripts, p->distribution, p->distribution_len,
                                     sg->hold_buf, sizeof sg->hold_buf, &at) == GZ_CHK_OK;
}

#ifdef GZ_SOLO_TEST_BUILD
/* The creation round's rebuild of a solo tree (rebuild.c's sg_rebuild), in the test builds' own copy of the
 * signer alone: the hold's rebuild above, under the signer's own tree crypto. */
int sg_rebuild_solo(gz_signer_t *sg, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, uint32_t n)
{
    sg_crypto_ctx_t cc;
    gz_tree_crypto_t cr;
    sg_tree_crypto(sg, &cc, &cr);
    return rebuild_solo(sg, o, p, n, &cr);
}

/* The mark of this copy: a target that means to link it names this function, and it names the tree copy's own
 * mark, so neither links against a library of the programs people install (tests/isolation/check_solo_copies.py). */
uint32_t gz_sg_solo_copy(void) { return gz_tree_solo_copy(); }
#endif

/* What the hold keeps, read from the signer's own build (sg->work and
 * sg->hold_pay): every tree txid, every payout txid (with the proposal's
 * record-64 scripts), each member's factory key and kickoff -> leaf pair,
 * or in a solo tree its channel's outpoint and amount (CN-1a). */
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
    t->leaf_form = w->leaf_form;
    t->reserve = gz_tree_payout_reserve(p->tree_feerate);
    for (i = 0; i < n; i++) {
        uint16_t s = w->leaf_state[i];
        int16_t k;
        if (w->leaf_form == GZ_TREE_LEAF_FORM_SOLO) {
            /* CN-1a: member i's channel is an output of its last tree transaction; there is no kickoff */
            if (!gz_tree_solo_channel(w, i, t->leaf[i], &t->chan_vout[i], &t->chan_amount[i])) return GZ_SG_E_HOLD;
            memcpy(t->member_f[i], p->participants[i + 1].factory_key, 33);
            continue;
        }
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

/* The bounds of D the hold itself keeps (rev447a L-1; terms.md 9). They are this file's own constants and never
 * follow gz_claim_delay_ok: the floor is the LOWEST any release shipped for the network and the cap the HIGHEST, so a
 * floor raised later, or a ceiling lowered, takes no factory already signed away from its signer (D-cdelay-6). A
 * floor lowered, or a ceiling raised, must be carried here too: the assertion fails the build until it is. Signet:
 * 144 to 1,008 since the term; a factory saved before the term has 144. Every other network: no floor was ever
 * shipped, 0. */
#define SG_HOLD_CLAIM_FLOOR_SIGNET 144u
#define SG_HOLD_CLAIM_CAP 1008u
_Static_assert(SG_HOLD_CLAIM_FLOOR_SIGNET <= GZ_CLAIM_DELAY_FLOOR_SIGNET && SG_HOLD_CLAIM_CAP >= GZ_CLAIM_DELAY_CAP &&
               SG_HOLD_CLAIM_FLOOR_SIGNET <= GZ_CLAIM_DELAY_BEFORE_TERM && GZ_CLAIM_DELAY_BEFORE_TERM <= SG_HOLD_CLAIM_CAP,
               "the hold's bounds of D take in everything a release signs");

static uint32_t hold_claim_floor(const uint8_t chain[32])
{
    return memcmp(chain, gz_terms_signet(), 32) == 0 ? SG_HOLD_CLAIM_FLOOR_SIGNET : 0;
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
    sg_crypto_ctx_t cc;
    gz_tree_crypto_t cr;
    uint8_t form = GZ_TREE_FORM_NONE;
    uint32_t version = 0;
    secp256k1_keypair kp;
    uint8_t own[33], ox[32], rid[32], pscript[34];
    size_t i;
    uint32_t n, found = 0, least;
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
    /* CE-1's D (channel.md 5.1, CN-14a): term 44, or what every build before the term signed. Not judged by today's
     * floor (gz_claim_delay_ok): round_open did, before the factory was signed, and a floor raised since must not
     * take a live channel's claims away. */
    t->claim_delay = r->o.claim_delay ? r->o.claim_delay : GZ_CLAIM_DELAY_BEFORE_TERM;
    /* rev447a L-1: the hold is the signer's own word on D, whatever the program says of the round (MT-69), so it
     * refuses what no release ever signed on the network the terms name: under the lowest floor shipped there, or
     * over the highest ceiling (the marker 1 and all that no build can sign lie under the floor). A network with no
     * shipped floor has no design-2 factory: none is held (D-fix447-1). RULE-SG:CLAIM_DELAY_HOLD */
    least = hold_claim_floor(r->o.chain);
    if (least == 0 || t->claim_delay < least || t->claim_delay > SG_HOLD_CLAIM_CAP) return GZ_SG_E_HOLD;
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
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER) memcpy(t->payout_spk, pscript, 34);   /* CH-16: what its member_K must pay */

    /* the tree and its payouts, built here by core/tree's rules (profile D2).
     * solo-3: which tree the saved records name (SOLO-TREE.md 2; a mix that is no tree refused, D-solospec-8);
     * a solo tree only once this build loads one (the order rule above). The leaf-pair tree as rebuild.c
     * builds it (B0-3: the spare rule from the proposal's record 52, absent: rule 0, a factory saved before
     * rule 1) */
    if (!gz_tree_saved_form(p, GZ_TREE_PROFILE_D2, &form, &version)) return GZ_SG_E_HOLD;
    e = GZ_SG_E_HOLD;
    if (form == GZ_TREE_FORM_SOLO) {
        sg_tree_crypto(sg, &cc, &cr);
        if (GZ_SG_SOLO_HOLD && rebuild_solo(sg, &r->o, p, n, &cr)) e = read_hold(sg, p, n, t);
    } else if (sg_rebuild(sg, r, GZ_TREE_PROFILE_D2))
        e = read_hold(sg, p, n, t);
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
    /* no hold, no bind; a solo factory's channels bind by sg_hold_solo only */
    if (!h || h->leaf_form != GZ_TREE_LEAF_FORM_PAIR) return 0;
    /* the member's own leaf; the host's named member */
    pos = sg->cfg.role == GZ_SG_ROLE_MEMBER ? h->own : member;
    if (pos == 0 || pos > h->n_members) return 0;
    if (memcmp(h->kickoff[pos - 1], kickoff, 32) != 0 || memcmp(h->leaf[pos - 1], leaf, 32) != 0) return 0;
    return memcmp(sg->cfg.role == GZ_SG_ROLE_MEMBER ? h->host_f : h->member_f[pos - 1], other, 33) == 0;
}

uint64_t sg_hold_reserve(const gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < SG_HOLD_MAX; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, scope, 32) == 0) return sg->holds[i].reserve;
    return 0;
}

uint32_t sg_hold_claim_delay(const gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < SG_HOLD_MAX; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, scope, 32) == 0) return sg->holds[i].claim_delay;
    return 0;
}

int sg_hold_payout(const gz_signer_t *sg, const uint8_t scope[32], uint8_t spk[34])
{
    size_t i;
    for (i = 0; i < SG_HOLD_MAX; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, scope, 32) == 0) {
            memcpy(spk, sg->holds[i].payout_spk, 34);
            return spk[0] == 0x51;   /* a member's hold always has one; a host's has none */
        }
    return 0;
}

/* 1 if the scope's hold is a solo factory's. */
int sg_hold_is_solo(const gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < SG_HOLD_MAX; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, scope, 32) == 0)
            return sg->holds[i].leaf_form == GZ_TREE_LEAF_FORM_SOLO;
    return 0;
}

/* TH-4 for a solo factory (channel.md CN-1a; solo-3): may this signer bind,
 * under `slot`, the channel on the last tree transaction with this txid,
 * the other side's factory key `other`? Only through a solo hold for the
 * scope: the member's own channel (its position), the host's the member it
 * names; `txid` that member's last tree transaction in the hold; `other`
 * the hold's key for the other side. Then *vout and *amount are the hold's,
 * never the caller's. */
int sg_hold_solo(const gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t member, const uint8_t other[33],
                 const uint8_t txid[32], uint32_t *vout, uint64_t *amount)
{
    const sg_hold_t *h = NULL;
    uint32_t pos;
    size_t i;
    for (i = 0; i < SG_HOLD_MAX && !h; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, slot->scope, 32) == 0) h = &sg->holds[i];
    if (!h || h->leaf_form != GZ_TREE_LEAF_FORM_SOLO) return 0;
    pos = sg->cfg.role == GZ_SG_ROLE_MEMBER ? h->own : member;
    if (pos == 0 || pos > h->n_members) return 0;
    if (memcmp(h->leaf[pos - 1], txid, 32) != 0) return 0;
    if (memcmp(sg->cfg.role == GZ_SG_ROLE_MEMBER ? h->host_f : h->member_f[pos - 1], other, 33) != 0) return 0;
    *vout = h->chan_vout[pos - 1];
    *amount = h->chan_amount[pos - 1];
    return 1;
}

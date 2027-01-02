/* Design 2: the host's proposal (tree.h, "design 2: the host's proposal").
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. docs/design-2026-12/DESIGN-2-BUILD.md 4.1 piece H1;
 * terms.md 4.4 (P(R) on every channel) and 4.5 (E's placement); exit.md 3.3
 * (the payouts in the creation tier) and 5.9 (the writer's duties).
 * Pure like the rest of the core: no allocation, no I/O. */
#include "gazpacho/tree.h"

#include <string.h>

uint32_t gz_tree_d2_place_end(uint32_t tip, uint32_t F, const gz_terms_outer_t *o, uint8_t D, uint32_t S,
                              const gz_exit_consts_t *c)
{
    uint64_t E;
    if (!o || !c || tip == 0 || c->B == 0) return 0;
    if (S == 0) S = GZ_TREE_LSTOCK_DEFAULT;
    /* E_wd: the latest end of the wind-down after a funding within F. */
    E = (uint64_t)tip + F + o->lifetime_blocks + o->winddown_blocks;
    /* + the host's forcing of its deepest member and the spare sweep. */
    E += (uint64_t)(c->B - 1) + S + ((uint64_t)D + 3) * c->A + c->M_host;
    if (E >= 500000000u) return 0;
    return (uint32_t)E;
}

#ifdef GZ_SOLO_TEST_BUILD
/* The switch (SOLO-SWITCHES.md row 3; terms.md 4.2b; exit.md 4.4a), in the test builds' copy of this library alone:
 * E for a solo tree, E_wd + (B - 1) + (D + 1) A + M_host, the least placement. There is no spare to sweep, so no S.
 * The host's recovery counts its start back from E by the same distance (core/node/recslot.c, D-planfirst-2 (a)),
 * so a larger E here would move its start with it. 0 as gz_tree_d2_place_end. */
uint32_t gz_tree_solo_place_end(uint32_t tip, uint32_t F, const gz_terms_outer_t *o, uint8_t D, const gz_exit_consts_t *c)
{
    uint64_t end;   /* E; this function's own name for it (the leaf pair's placement above has its lines otherwise) */
    if (!o || !c || tip == 0 || c->B == 0) return 0;
    end = (uint64_t)F + tip + o->lifetime_blocks + o->winddown_blocks;
    end += (uint64_t)(c->B - 1) + ((uint64_t)D + 1) * c->A + c->M_host;
    if (end >= 500000000u) return 0;
    return (uint32_t)end;
}

/* The solo tree's proposal (terms.md 4.2b), as gz_tree_d2_propose makes the leaf pair's: record 54 = 1, no record
 * 52, no record 56, the spare delay the default and no hashes; every channel exactly c, the funding R_S(root),
 * 4.2b's floor for this member count. The host's own fail-closed check is what every member's check runs on these
 * bytes: step 4 (gz_tree_solo_tree_check) and step 5 with record 44 (gz_tree_solo_payout_check). */
gz_d2h_err_t gz_tree_solo_propose(const gz_tree_d2_host_in_t *in, gz_tree_proposal_t *p)
{
    const gz_terms_outer_t *to;
    gz_tree_params_t sp;
    gz_tree_build_in_t sb;
    uint8_t mk[GZ_TREE_MAX_MEMBERS][33];
    size_t dl;
    uint32_t nm, k, end;
    int32_t where;
    uint8_t dt[32], ds[32];
    const gz_tree_d2_host_in_t *hi = in;   /* this function's own names: the leaf pair's builder above has lines that
                                            * would read the same, and each of its mutants names one place */
    gz_tree_proposal_t *pp = p;
    if (!hi || !pp || !hi->outer || !hi->payout_scripts || !hi->crypto || !hi->tree || !hi->payouts || !hi->rec44
        || !hi->buf || !pp->participants || !pp->funding_tx)
        return GZ_D2H_ARGUMENT;
    if (pp->n_participants < 4 || pp->n_participants > (size_t)GZ_TREE_MAX_MEMBERS + 1) return GZ_D2H_ARGUMENT;
    if (hi->buf_cap < GZ_PAYOUT_TX_MAX) return GZ_D2H_BUFFER;
    to = hi->outer;
    nm = (uint32_t)pp->n_participants - 1;
    if (to->tree_feerate < 100) return GZ_D2H_FEERATE;
    if (hi->lstock_delay != 0 && hi->lstock_delay != GZ_TREE_LSTOCK_DEFAULT) return GZ_D2H_ARGUMENT;   /* record 32 is 144 */
    if (gz_tree_params_solo(to, nm, &sp) != GZ_TREE_P_OK) return GZ_D2H_TERMS;
    /* 4.2b's floor: below it every member's prefix build refuses, after the join */
    if (!gz_tree_solo_floor_ok(sp.levels, sp.n_levels, nm, to->channel_sat, to->tree_feerate)) return GZ_D2H_TERMS;   /* RULE:SOLO_HOST_FLOOR */
    if (pp->funding_amount != sp.funding_amount) return GZ_D2H_FUNDING;                  /* RULE:SOLO_HOST_FUNDING */
    if (gz_tree_d2_scripts(hi->payout_scripts, nm, nm, 0, hi->payout_scripts[0], &where) != GZ_CHK_OK) return GZ_D2H_SCRIPTS;
    end = gz_tree_solo_place_end(hi->tip, hi->funding_deadline_blocks, to, sp.D, &hi->consts);
    if (end == 0) return GZ_D2H_END;
    pp->lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    pp->end_height = end;
    pp->tree_anchors = 1;
    pp->tree_feerate = to->tree_feerate;
    pp->fixed_levels = sp.D;
    pp->k = 1;
    pp->layer_step = GZ_TREE_SLICE1_STEP;
    pp->layer_states = GZ_TREE_SLICE1_STATES;
    pp->n_lstock_hashes = 0;
    pp->placement = 0;
    pp->payout_scripts = hi->payout_scripts;
    pp->n_payout_scripts = nm;
    pp->has_spare_rule = 0;                     /* record 52: absent */
    pp->spare_rule = GZ_TREE_SPARE_RULE_0;
    pp->has_slot_kinds = 0;                     /* record 56: absent ([MILESTONE-ONLY] MT-79: shared slots in the real
                                                * 1.0, docs/design-2026-12/SOLO-TREE.md 3) */
    pp->has_leaf_form = 1;                      /* record 54 = 1 (messages.md 7.2) */
    pp->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    if (gz_tree_solo_records(pp) != GZ_CHK_OK) return GZ_D2H_SELF_CHECK;

    memset(&sb, 0, sizeof sb);
    for (k = 0; k < nm; k++) memcpy(mk[k], pp->participants[1 + k].factory_key, 33);
    sb.profile = GZ_TREE_PROFILE_D2;
    sb.levels = sp.levels; sb.n_levels = sp.n_levels; sb.fixed_levels = sp.D; sb.n_members = nm;
    sb.host_key = pp->participants[0].factory_key;
    sb.member_keys = (const uint8_t (*)[33])mk;
    sb.end_height = 0;                         /* as under design 2: E enters only the payouts */
    sb.tree_feerate = pp->tree_feerate;
    sb.lstock_csv = pp->lstock_delay;
    memcpy(sb.funding_txid, pp->funding_txid, 32);
    sb.funding_vout = pp->funding_vout;
    sb.funding_amount = pp->funding_amount;
    memcpy(sb.funding_script, pp->funding_script, 34);
    sb.spare_rule = GZ_TREE_SPARE_RULE_0;
    sb.capacity = sp.capacity;
    sb.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    if (gz_tree_build(&sb, hi->crypto, hi->tree) != GZ_TREE_B_OK) return GZ_D2H_TREE;
    if (gz_tree_payouts(hi->tree, end, pp->tree_feerate, hi->payouts) != GZ_PAYOUT_OK) return GZ_D2H_PAYOUTS;

    /* record 44: the distribution transaction's lock time and outputs. */
    if (hi->payouts->n < 1 || hi->payouts->p[0].kind != GZ_PAYOUT_DISTRIBUTION
        || gz_payout_tx(hi->payouts, &hi->payouts->p[0], hi->payout_scripts, hi->buf, hi->buf_cap, &dl, dt, ds)
               != GZ_PAYOUT_OK)
        return GZ_D2H_PAYOUTS;
    pp->distribution_len = gz_tree_record44(hi->buf, dl, hi->rec44, hi->rec44_cap);
    if (pp->distribution_len == 0) return GZ_D2H_BUFFER;
    pp->distribution = hi->rec44;
    pp->has_distribution = 1;

    /* The host's own fail-closed check: steps 4 and 5 of every member's, on the bytes. */
    if (gz_tree_solo_tree_check(hi->tree, &sb, hi->crypto, &where) != GZ_CHK_OK                /* RULE:SOLO_HOST_SELF_CHECK */
        || gz_tree_solo_payout_check(hi->tree, hi->payouts, hi->payout_scripts, pp->distribution, pp->distribution_len,
                                     hi->buf, hi->buf_cap, &where) != GZ_CHK_OK)
        return GZ_D2H_SELF_CHECK;

    /* C6 and G1: one tier, every tree transaction then every payout. */
    pp->n_tiers = 1;
    memset(pp->tier_sizes, 0, sizeof pp->tier_sizes);
    pp->tier_sizes[0] = (uint32_t)hi->tree->n_nodes + hi->payouts->n;
    return GZ_D2H_OK;
}
#endif

gz_d2h_err_t gz_tree_d2_propose(const gz_tree_d2_host_in_t *in, gz_tree_proposal_t *p)
{
    const gz_terms_outer_t *o;
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    size_t len;
    uint32_t n, m, E;
    int32_t at;
    uint8_t txid[32], sh[32];
    if (!in || !p || !in->outer || !in->payout_scripts || !in->crypto || !in->tree || !in->payouts || !in->rec44
        || !in->buf || !p->participants || !p->funding_tx)
        return GZ_D2H_ARGUMENT;
    if (p->n_participants < 4 || p->n_participants > (size_t)GZ_TREE_MAX_MEMBERS + 1) return GZ_D2H_ARGUMENT;
    if (in->buf_cap < GZ_PAYOUT_TX_MAX) return GZ_D2H_BUFFER;
    o = in->outer;
    n = (uint32_t)p->n_participants - 1;
    /* R: the terms' rate, never below the relay floor every design-2 member requires. */
    if (o->tree_feerate < 100) return GZ_D2H_FEERATE;
    /* B0-3 (terms.md 4.2a): every new design-2 tree is spare rule 1, the
     * funding R1(root): every channel exactly c = channel_sat + P(R), every
     * spare exactly S_min(R), sized bottom-up. */
    if (gz_tree_params_rule(o, n, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &prm) != GZ_TREE_P_OK) return GZ_D2H_TERMS;
    if (p->funding_amount != prm.funding_amount) return GZ_D2H_FUNDING;
    /* record 64: one P2TR script per member, pairwise distinct (C2). */
    if (gz_tree_d2_scripts(in->payout_scripts, n, n, 0, in->payout_scripts[0], &at) != GZ_CHK_OK) return GZ_D2H_SCRIPTS;
    p->lstock_delay = in->lstock_delay ? in->lstock_delay : GZ_TREE_LSTOCK_DEFAULT;
    if (p->lstock_delay > 0xffff) return GZ_D2H_ARGUMENT;
    E = gz_tree_d2_place_end(in->tip, in->funding_deadline_blocks, o, prm.D, p->lstock_delay, &in->consts);
    if (E == 0) return GZ_D2H_END;
    p->end_height = E;
    p->tree_anchors = 1;
    p->tree_feerate = o->tree_feerate;
    p->fixed_levels = prm.D;
    p->k = 1;
    p->layer_step = GZ_TREE_SLICE1_STEP;
    p->layer_states = GZ_TREE_SLICE1_STATES;
    p->n_lstock_hashes = 0;
    p->placement = 0;
    p->payout_scripts = in->payout_scripts;
    p->n_payout_scripts = n;
    p->has_spare_rule = 1;                     /* record 52 (messages.md 7.2) */
    p->spare_rule = GZ_TREE_SPARE_RULE_1;

    /* The tree by the rules, as every member rebuilds it. */
    memset(&bi, 0, sizeof bi);
    for (m = 0; m < n; m++) memcpy(keys[m], p->participants[1 + m].factory_key, 33);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm.levels; bi.n_levels = prm.n_levels; bi.fixed_levels = prm.D; bi.n_members = n;
    bi.host_key = p->participants[0].factory_key;
    bi.member_keys = (const uint8_t (*)[33])keys;
    bi.end_height = E;
    bi.tree_feerate = p->tree_feerate;
    bi.lstock_csv = p->lstock_delay;
    memcpy(bi.funding_txid, p->funding_txid, 32);
    bi.funding_vout = p->funding_vout;
    bi.funding_amount = p->funding_amount;
    memcpy(bi.funding_script, p->funding_script, 34);
    bi.spare_rule = prm.spare_rule;
    bi.capacity = prm.capacity;
    if (gz_tree_build(&bi, in->crypto, in->tree) != GZ_TREE_B_OK) return GZ_D2H_TREE;
    if (gz_tree_payouts(in->tree, E, p->tree_feerate, in->payouts) != GZ_PAYOUT_OK) return GZ_D2H_PAYOUTS;

    /* The host's own fail-closed check: what every member checks on its path. */
    if (gz_tree_d2_tree_check(in->tree, &bi, in->crypto, &at) != GZ_CHK_OK
        || gz_tree_r1_amounts(in->tree, prm.capacity, p->tree_feerate, p->funding_amount, &at) != GZ_CHK_OK
        || gz_tree_r1_spare_payouts(in->tree, in->payouts, p->tree_feerate, &at) != GZ_CHK_OK)
        return GZ_D2H_SELF_CHECK;
    for (m = 0; m < n; m++) {
        if (gz_tree_d2_amounts(in->tree, o->channel_sat, 0, m, p->tree_feerate, &at) != GZ_CHK_OK
            || gz_tree_d2_payout_check(in->tree, in->payouts, in->payout_scripts, m, in->buf, in->buf_cap, &at)
                   != GZ_CHK_OK)
            return GZ_D2H_SELF_CHECK;
    }

    /* record 44: the distribution transaction's lock time and outputs. */
    if (in->payouts->n < 1 || in->payouts->p[0].kind != GZ_PAYOUT_DISTRIBUTION
        || gz_payout_tx(in->payouts, &in->payouts->p[0], in->payout_scripts, in->buf, in->buf_cap, &len, txid, sh)
               != GZ_PAYOUT_OK)
        return GZ_D2H_PAYOUTS;
    p->distribution_len = gz_tree_record44(in->buf, len, in->rec44, in->rec44_cap);
    if (p->distribution_len == 0) return GZ_D2H_BUFFER;
    p->distribution = in->rec44;
    p->has_distribution = 1;

    /* C6 and G1: one tier, every tree transaction then every payout. */
    p->n_tiers = 1;
    memset(p->tier_sizes, 0, sizeof p->tier_sizes);
    p->tier_sizes[0] = (uint32_t)in->tree->n_nodes + in->payouts->n;
    return GZ_D2H_OK;
}

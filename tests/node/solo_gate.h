/* The zero-balance gate on a member's held solo round, in the node (piece P4; spec/safety-rule.md 3a, "The
 * zero-balance gate (12) for a solo-tree factory"; core/node/zbgate.c), part of test_node_lobby.c. HH-42.
 *
 * No program can hold a solo round yet: a member refuses record 54 on receipt (RULE:SOLO_NOT_YET), the signer
 * refuses the round, and nothing proposes one. So the round is put into the member's signing engine by hand, as
 * zd_gate_at puts a leaf-pair one: the member readies in a term-40 lobby with its own payout script; the
 * proposal is the solo tree's (record 54 = 1, no 52, no 56), built by the product builder from the lobby's
 * terms; its items are the tree's then the payouts'; every final signature is the real MuSig2 one of its
 * signers (signer/tests/d2_sign.h). The gate then reads the saved proposal, rebuilds, compares every byte,
 * verifies every signature of the member's path again, and asks whether the round is Live.
 *
 * Two builds run it (as chan_solo.h's): test_node_solo, whose library loads a solo tree, gives the credit where every
 * condition holds, the last of them that the exit engine has the plan and the payouts of this funding (sgn_walk).
 * test_node_lobby links the library every program links: no plan of a solo tree is ever made there, so where the other
 * build credits this one says NO_WALK, and nothing is credited.
 *
 * Three members: member 1's channel is on the root (depth 1), members 2 and 3 one node down (depth 2). The
 * deeper trees are core/tree's (tests/tree/solo_gate.h). */
#ifndef GZ_TESTS_NODE_SOLO_GATE_H
#define GZ_TESTS_NODE_SOLO_GATE_H

#define SGN_E 300000u

static gz_sign_round_t SGN_OTHER;          /* another attempt's round: its items and their signatures */
static gz_tree_t SGN_T;
static gz_payouts_t SGN_PS;
static uint8_t SGN_REC44[4 + 255 * 43], SGN_FTX[96];

/* The solo proposal of the lobby's terms for the keys `parts` and `scripts`, funded by an output named by
 * `fund`; the tree and payouts into ZD_T and ZD_PS (zd_items and zd_sign read them). `with52` adds record 52
 * beside 54 (no tree at all); `no54` leaves record 54 out (the records then name a leaf-pair tree). */
static void sgn_proposal(const gz_terms_outer_t *o, const gz_tree_crypto_t *cr, gz_tree_participant_t *parts,
                         const uint8_t (*scripts)[34], uint8_t fund, int with52, int no54, gz_tree_proposal_t *pr)
{
    gz_tree_params_t prm;
    gz_tree_build_in_t bi;
    uint8_t keys[3][33], internal[32], q[32], txid[32], sh[32];
    size_t len = 0;
    CHECK(gz_tree_params_solo(o, 3, &prm) == GZ_TREE_P_OK);
    for (uint32_t k = 0; k < 3; k++) memcpy(keys[k], parts[k + 1].factory_key, 33);
    CHECK(cr->agg_tweak(cr->ctx, parts[0].factory_key, (const uint8_t(*)[33])keys, 3, NULL, internal, q));
    memset(pr, 0, sizeof *pr);
    pr->purpose = 1;
    pr->participants = parts;
    pr->n_participants = 4;
    for (size_t k = 0; k < sizeof SGN_FTX; k++) SGN_FTX[k] = (uint8_t)k;
    pr->funding_tx = SGN_FTX; pr->funding_tx_len = sizeof SGN_FTX;
    memset(pr->funding_txid, fund, 32);
    pr->funding_vout = 0;
    pr->funding_amount = prm.funding_amount;
    pr->funding_script[0] = 0x51; pr->funding_script[1] = 0x20;
    memcpy(pr->funding_script + 2, q, 32);
    pr->funding_script_len = 34;
    pr->nonces_due_ms = pr->sigs_due_ms = 60000;
    pr->lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    pr->end_height = SGN_E;
    pr->tree_anchors = 1;
    pr->tree_feerate = o->tree_feerate;
    pr->fixed_levels = prm.D;
    pr->k = 1;
    pr->layer_step = GZ_TREE_SLICE1_STEP;
    pr->layer_states = GZ_TREE_SLICE1_STATES;
    pr->payout_scripts = scripts;
    pr->n_payout_scripts = 3;
    pr->has_leaf_form = 1;
    pr->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_solo_records(pr) == GZ_CHK_OK);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm.levels;
    bi.n_levels = prm.n_levels;
    bi.fixed_levels = pr->fixed_levels;
    bi.n_members = 3;
    bi.host_key = parts[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.tree_feerate = pr->tree_feerate;
    bi.lstock_csv = pr->lstock_delay;
    memcpy(bi.funding_txid, pr->funding_txid, 32);
    bi.funding_amount = pr->funding_amount;
    memcpy(bi.funding_script, pr->funding_script, 34);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.capacity = prm.capacity;
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_build(&bi, cr, &ZD_T) == GZ_TREE_B_OK && ZD_T.leaf_form == GZ_TREE_LEAF_FORM_SOLO);
    CHECK(gz_tree_payouts(&ZD_T, SGN_E, pr->tree_feerate, &ZD_PS) == GZ_PAYOUT_OK);
    CHECK(gz_payout_tx(&ZD_PS, &ZD_PS.p[0], scripts, ZD_BUF, sizeof ZD_BUF, &len, txid, sh) == GZ_PAYOUT_OK);
    pr->distribution_len = gz_tree_record44(ZD_BUF, len, SGN_REC44, sizeof SGN_REC44);
    CHECK(pr->distribution_len > 0);
    pr->distribution = SGN_REC44;
    pr->has_distribution = 1;
    pr->n_tiers = 1;
    pr->tier_sizes[0] = (uint32_t)ZD_T.n_nodes + ZD_PS.n;
    if (with52) { pr->has_spare_rule = 1; pr->spare_rule = GZ_TREE_SPARE_RULE_1; }
    if (no54) pr->has_leaf_form = 0;
}

/* The saved proposal of round r: `pr` as round_propose, with a signature record after it. */
static void sgn_save(gz_sign_round_t *r, const uint8_t scope[32], gz_tree_proposal_t *pr)
{
    gz_rmsg_propose_in_t in;
    gz_rmsg_wr_t w;
    uint8_t id[32], check[32], rnd[32], sig[64];
    size_t n = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, scope), k;
    memset(id, 0x11, 32); memset(check, 0x12, 32); memset(rnd, 0x13, 32); memset(sig, 0x14, 64);
    memset(&in, 0, sizeof in);
    in.round_id = id; in.check_id = check; in.host_random = rnd; in.p = pr;
    in.distribution = pr->distribution; in.distribution_len = pr->distribution_len;
    k = n ? gz_rmsg_propose_encode(&in, r->proposal + n, sizeof r->proposal - n) : 0;
    CHECK(k > 0);
    gz_rmsg_wr_init(&w, r->proposal + n + k, sizeof r->proposal - n - k);
    gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
    CHECK(gz_rmsg_wr_ok(&w));
    r->proposal_len = (uint32_t)(n + k + w.n);
}

/* Round r as the member at `seat` holds it once acked: the solo proposal saved, its items, every item signed by
 * its signers, the finals of the member's own items held. */
static void sgn_round(gz_sign_round_t *r, const uint8_t scope[32], const gz_terms_outer_t *o, const gz_tree_crypto_t *cr,
                      gz_tree_participant_t *parts, const uint8_t (*scripts)[34], uint32_t seat, uint8_t fund, uint8_t id)
{
    gz_tree_proposal_t pr;
    sgn_proposal(o, cr, parts, scripts, fund, 0, 0, &pr);
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    r->me = (uint8_t)seat;
    r->id[0] = id;
    memcpy(r->def.outer_digest, scope, 32);
    r->def.purpose = 1;
    r->def.n_participants = 4;
    memcpy(r->def.participants, parts, 4 * sizeof parts[0]);
    memcpy(r->def.funding_txid, pr.funding_txid, 32);
    r->def.funding_vout = 0;
    r->def.funding_amount = pr.funding_amount;
    r->def.end_height = pr.end_height;
    r->def.design2 = 1;
    r->def.n_tiers = 1;
    r->def.n_items = (uint16_t)zd_items(r, scripts);
    CHECK(r->def.n_items == ZD_T.n_nodes + ZD_PS.n && r->def.n_items == 7);   /* 2 tree transactions, 5 payouts */
    sgn_save(r, scope, &pr);
    zd_sign(r, scripts);
    for (uint16_t i = 0; i < r->def.n_items; i++)
        for (uint8_t k = 1; k < r->def.items[i].n_signers; k++)
            if (r->def.items[i].signers[k] == r->me) r->have_final[i] = 1;
}

/* The gate's whole answer for a credit of 1 sat on a factory that owes nothing. */
static int sgn_is(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *fo, gz_zb_t zb, gz_tree_profile_t profile,
                  gz_zb_why_t why, int what, int item)
{
    gz_tree_profile_t p = GZ_PROFILE_DESIGN2;
    gz_zb_reason_t w = {GZ_ZBW_OK, 99, 99};
    gz_zb_t got = gz_c_zb_credit_why(c, scope, fo, 0, 1, &p, &w);
    int ok = got == zb && p == profile && w.why == why && (what < 0 || w.what == what) && (item < -1 || w.item == item);
    /* the old call gives the same answer and profile */
    gz_tree_profile_t p2 = GZ_PROFILE_DESIGN2;
    ok = ok && gz_c_zb_credit(c, scope, fo, 0, 1, &p2) == got && p2 == p;
    if (!ok)
        printf("  solo gate (node): zb %d profile %d why %d what %d item %d; wanted zb %d profile %d why %d what %d item %d\n",
               (int)got, (int)p, (int)w.why, (int)w.what, (int)w.item, (int)zb, (int)profile, (int)why, what, item);
    return ok;
}
#define SGN_ANY (-2)
#define SGN_NO_WALK(c, scope, fo) sgn_is(c, scope, fo, GZ_ZB_REFUSED, GZ_PROFILE_SOLO, GZ_ZBW_NO_WALK, GZ_ZB_ITEM_NONE, -1)
#if defined(GZ_CT_SOLO) && GZ_CT_SOLO
#define SGN_LOADS 1
#define SGN_CREDIT(c, scope, fo) sgn_is(c, scope, fo, GZ_ZB_OK, GZ_PROFILE_SOLO, GZ_ZBW_OK, GZ_ZB_ITEM_NONE, -1)
#else
#define SGN_LOADS 0
#define SGN_CREDIT(c, scope, fo) SGN_NO_WALK(c, scope, fo)
#endif
#define SGN_NO(c, scope, fo, why, what, item) sgn_is(c, scope, fo, GZ_ZB_REFUSED, GZ_PROFILE_UNKNOWN, why, what, item)

static uint8_t sgn_what(uint16_t i)
{
    if (i < ZD_T.n_nodes) return GZ_ZB_ITEM_TREE_TX;
    switch (ZD_PS.p[i - ZD_T.n_nodes].kind) {
    case GZ_PAYOUT_DISTRIBUTION: return GZ_ZB_ITEM_DISTRIBUTION;
    case GZ_PAYOUT_CHANNEL: return GZ_ZB_ITEM_CHANNEL_PAYOUT;
    default: return GZ_ZB_ITEM_TREE_PAYOUT;
    }
}

/* ---- the exit engine's plan and payouts (exit.md 6.4a), the gate's last question ---------------------------------- */

static char SGN_LINES[2048];

/* The ack of round r as the node makes it: the payouts by the held hook, then the plan in the same batch. 1 when both
 * are there. What was said is in SGN_LINES. */
static int sgn_ack(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r)
{
    gz_record_t recs[4];
    gz_action_list_t al;
    size_t n = 0;
    const gz_xe_t *x;
    memset(recs, 0, sizeof recs);
    memset(c->xs_pend, 0, sizeof c->xs_pend);
    if (zd_held(c, r, recs) != 1) return 0;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    CHECK(gz_xs_plan_at_ack(c, scope, &al) == GZ_OK);
    SGN_LINES[0] = 0;
    for (size_t k = 0; k < al.count; k++) {
        char t[200];
        if (al.slots[k].kind != GZ_ACTION_NOTIFY || al.slots[k].u.notify.code != GZ_NOTIFY_LOG) continue;
        h_text(al.slots[k].u.notify.bytes, 0, t, sizeof t);
        n += (size_t)snprintf(SGN_LINES + n, sizeof SGN_LINES - n, "%s\n", t);
        if (n >= sizeof SGN_LINES) break;
    }
    x = gz_xs_find(c, scope);
    return x && x->have_plan;
}

/* The exit engine of member 1's node, empty. */
static void sgn_exit_new(gz_node_t *c)
{
    if (!N[1].cfg.exit_mem) {
        N[1].cfg.exit_mem = c->cfg.exit_mem = calloc(1, gz_node_exit_size());
        if (!N[1].cfg.exit_mem) abort();
        N[1].cfg.exit_mem_size = c->cfg.exit_mem_size = gz_node_exit_size();
    }
    memset(c->xs_mem ? c->xs_mem : c->cfg.exit_mem, 0, gz_node_exit_size());
    CHECK(gz_xs_init(c) == GZ_OK);
    c->xs_att_cap = GZ_NODE_MAX_CHANNELS;
    memset(c->xs_used, 0, sizeof c->xs_used);
    memset(c->xs_live, 0, sizeof c->xs_live);
    memset(c->xs_mark, 0, sizeof c->xs_mark);
}
static void sgn_exit_end(gz_node_t *c)
{
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = c->cfg.exit_mem = c->xs_mem = NULL;
    N[1].cfg.exit_mem_size = c->cfg.exit_mem_size = 0;
    c->xs_cap = c->xs_att_cap = 0;
    memset(c->xs_used, 0, sizeof c->xs_used);
    memset(c->xs_live, 0, sizeof c->xs_live);
}

/* Round r is Live, whole and signed; everything the gate asked before this piece holds. Without the exit engine's plan
 * and payouts of THIS funding: no credit, by name, whatever kept them away. At the end the engine holds both. */
static void sgn_walk(gz_node_t *c, slot_t *s, const uint8_t scope[32], gz_sign_round_t *r, const gz_outpoint_t *fo,
                     const gz_outpoint_t *fo_other)
{
    gz_action_list_t al;
    gz_xe_t *x;
    static gz_sign_round_t keep;
    char want[16];
    /* no exit engine at all. Kills zb-solo-walk-unasked. */
    CHECK(SGN_NO_WALK(c, scope, fo));
    /* acked by nobody yet: an engine, no plan */
    sgn_exit_new(c);
    CHECK(SGN_NO_WALK(c, scope, fo));
    CHECK(gz_c_zb_credit(c, scope, fo, 0, 0, NULL) == GZ_ZB_OK);
    CHECK(gz_c_zb_credit(c, scope, fo, 100000, 100000, NULL) == GZ_ZB_GATE_FAILED);     /* a balance held fails closed */
    if (!SGN_LOADS) return;      /* the library every program links: no solo plan is ever made; every credit below is NO_WALK */
    /* every place of the exit table taken by another factory: the payouts are held and acked, the plan is not made */
    for (size_t k = 0; k < c->xs_cap; k++) {
        uint8_t other[32];
        memset(other, 0xc0, 32);
        other[31] = (uint8_t)k;
        CHECK(gz_xe_init((gz_xe_t *)(void *)((uint8_t *)c->xs_mem + k * c->xs_stride), other, NULL) == GZ_OK);
        c->xs_used[k] = 1;
    }
    CHECK(c->xs_cap == GZ_NODE_EXIT_PLANS);
    CHECK(!sgn_ack(c, scope, r) && strstr(SGN_LINES, "exit-table-full"));
    CHECK(SGN_NO_WALK(c, scope, fo));
    /* each reason the member's exit input can have (GZ_SG_EXIT_*), true at the ack and gone when the gate is asked.
     * TOO_DEEP is not here: no tree the signer signs is that deep, and the next cause of the same line stands for it. */
    for (int e = GZ_SG_EXIT_NO_ROUND; e <= GZ_SG_EXIT_TERMS; e++) {
        gz_record_t recs[4];
        gz_tree_t *tree = c->sg_tree;
        uint16_t own = 0;
        if (e == GZ_SG_EXIT_TOO_DEEP) continue;
        sgn_exit_new(c);
        memset(recs, 0, sizeof recs);
        memset(c->xs_pend, 0, sizeof c->xs_pend);
        CHECK(zd_held(c, r, recs) == 1);                                /* the payouts are held: the ack may go */
        while (!r->have_final[own]) own++;
        CHECK(own < ZD_T.n_nodes);
        gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        keep = *r;
        if (e == GZ_SG_EXIT_NO_ROUND) r->state = GZ_SIGN_ROUND_ACTIVE;
        if (e == GZ_SG_EXIT_NO_LOBBY) s->lobby.m.seat_key_saved = 0;
        if (e == GZ_SG_EXIT_PROPOSAL) r->proposal_len -= 70u;
        if (e == GZ_SG_EXIT_NOT_OURS) s->lobby.m.factory_key[9] ^= 1;
        if (e == GZ_SG_EXIT_TREE) c->sg_tree = NULL;
        if (e == GZ_SG_EXIT_FINALS) r->have_final[own] = 0;
        if (e == GZ_SG_EXIT_TERMS) s->lobby.m.terms.channel_sat++;
        if (e == GZ_SG_EXIT_OTHER_FUNDING) CHECK(gz_c_exit_live_scope(c, scope, fo_other, &al) == GZ_OK);
        else CHECK(gz_xs_plan_at_ack(c, scope, &al) == GZ_OK);
        *r = keep;
        if (e == GZ_SG_EXIT_NO_LOBBY) s->lobby.m.seat_key_saved = 1;
        if (e == GZ_SG_EXIT_NOT_OURS) s->lobby.m.factory_key[9] ^= 1;
        if (e == GZ_SG_EXIT_TREE) c->sg_tree = tree;
        if (e == GZ_SG_EXIT_TERMS) s->lobby.m.terms.channel_sat--;
        snprintf(want, sizeof want, "why=%d", e);
        {
            int said = 0;
            for (size_t k = 0; k < al.count; k++) {
                char t[200];
                if (al.slots[k].kind != GZ_ACTION_NOTIFY || al.slots[k].u.notify.code != GZ_NOTIFY_LOG) continue;
                h_text(al.slots[k].u.notify.bytes, 0, t, sizeof t);
                said += strstr(t, want) != NULL && strstr(t, "exit-") != NULL;
            }
            CHECK(said == 1);
        }
        CHECK(SGN_NO_WALK(c, scope, fo));
    }
    /* the plan and payouts of another attempt of the same lobby, on another funding output. Kills zb-walk-any-funding. */
    sgn_exit_new(c);
    keep = *r;
    *r = SGN_OTHER;
    CHECK(sgn_ack(c, scope, r));
    *r = keep;
    CHECK((x = gz_xs_find(c, scope)) != NULL && x->have_plan && x->have_held);
    CHECK(SGN_NO_WALK(c, scope, fo));
    /* this one's: its plan with its payouts, and the credit. Another factory has the first place of the table, so this
     * one's is found by its scope. Kills zb-walk-any-place. */
    sgn_exit_new(c);
    {
        uint8_t other[32];
        memset(other, 0xc0, 32);
        CHECK(gz_xe_init((gz_xe_t *)c->xs_mem, other, NULL) == GZ_OK);
        c->xs_used[0] = 1;
    }
    CHECK(sgn_ack(c, scope, r));
    CHECK((x = gz_xs_find(c, scope)) != NULL);
    if (!x) return;
    CHECK(SGN_CREDIT(c, scope, fo));
    /* the plan without its payouts in use, and the payouts without a plan. Kills zb-walk-no-payouts, zb-walk-no-plan. */
    x->have_held = 0;
    CHECK(SGN_NO_WALK(c, scope, fo));
    x->have_held = 1;
    x->have_plan = 0;
    CHECK(SGN_NO_WALK(c, scope, fo));
    x->have_plan = 1;
    /* a walk that runs is one that pays; one that has ended pays nothing more. Kills zb-walk-ended. */
    x->started = 1;
    CHECK(SGN_CREDIT(c, scope, fo));
    x->ended = 1;
    CHECK(SGN_NO_WALK(c, scope, fo));
    x->started = x->ended = 0;
    CHECK(SGN_CREDIT(c, scope, fo));
    /* known as over, whatever stands in the table. Kills zb-walk-over. */
    CHECK(c->xs_ended_next == 0);
    memcpy(c->xs_ended[c->xs_ended_next++], scope, 32);
    CHECK(SGN_NO_WALK(c, scope, fo));
    /* its place given to another factory (xs_retire_ended), and then, as at the next start, a plan asked for again with the
     * round still held: none is made, and the gate still says no. Kills zb-plan-ended. */
    for (size_t k = 0; k < c->xs_cap; k++)
        if ((gz_xe_t *)(void *)((uint8_t *)c->xs_mem + k * c->xs_stride) == x) c->xs_used[k] = 0;
    CHECK(gz_xs_find(c, scope) == NULL);
    memset(c->xs_pend, 0, sizeof c->xs_pend);
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    CHECK(gz_xs_plan_at_ack(c, scope, &al) == GZ_OK && al.count == 0);
    CHECK(gz_xs_find(c, scope) == NULL);
    CHECK(SGN_NO_WALK(c, scope, fo));
    /* nor does a hand-off left waiting from before it ended: its row is gone, or every tip would ask again. Kills
     * zb-own-pend-kept. */
    c->xs_pend[0].used = 1;
    memcpy(c->xs_pend[0].scope, scope, 32);
    gz_action_list_reset(&al);
    CHECK(gz_xs_plan_at_ack(c, scope, &al) == GZ_OK && al.count == 0 && !c->xs_pend[0].used);
    /* and as before for the cases that follow */
    memset(c->xs_ended, 0, sizeof c->xs_ended);
    c->xs_ended_next = 0;
    sgn_exit_new(c);
    CHECK(sgn_ack(c, scope, r));
    CHECK(SGN_CREDIT(c, scope, fo));
}

static void sgn_gate_at(uint32_t seat)
{
    terms_t t, t2;
    gz_tree_crypto_t cr;
    gz_tree_proposal_t pr;
    gz_tree_participant_t parts[4];
    uint8_t scripts[3][34];
    gz_outpoint_t fo, fo_other, fo_none;
    unsigned path = 0;
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    PAYN[1] = 3;
    W_PAYOUT = 1;
    FC_ON[1] = 2;
    ZD_IDX_REFUSE = 0;
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 2; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_PAYOUT = 0;
    FC_ON[1] = 0;
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    W_TREE_DESIGN = 2;
    make_terms(&t, 3, 3, 4700 + seat);
    make_terms(&t2, 3, 3, 4800 + seat);        /* another lobby, never opened */
    W_TREE_DESIGN = 0;
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    gz_node_t *c = N[1].n;
    slot_t *s = slot(1, &t);
    CHECK(s && c->sign_on && c->sg_d2 && s->lobby.m.have_terms && s->lobby.m.payout_records == 1);
    if (!s || !c->sign_on || !c->sg_d2) abort();
    gz_tree_secp_crypto(TCTX, &cr);
    c->cfg.tree_crypto = &cr;
    memset(parts, 0, sizeof parts);
    for (uint32_t i = 0; i < 4; i++) CHECK(d2s_pub(TCTX, i, parts[i].factory_key));
    /* the member's own factory key of this lobby is the one at its seat, as after a real round (the test's signer
     * needs keys whose secrets it has) */
    memcpy(s->lobby.m.factory_key, parts[seat].factory_key, 33);
    for (uint32_t m = 0; m < 3; m++) {
        if (m == seat - 1) { memcpy(scripts[m], s->lobby.m.payout_script, 34); continue; }
        scripts[m][0] = 0x51; scripts[m][1] = 0x20;
        memcpy(scripts[m] + 2, parts[m + 1].factory_key + 1, 32);
    }
    memset(fo.txid, 0x3d, 32); fo.vout = 0;
    memset(fo_other.txid, 0x4e, 32); fo_other.vout = 0;
    memset(fo_none.txid, 0x5f, 32); fo_none.vout = 0;

    /* another attempt of the same lobby and members, on another funding output: its items and signatures kept */
    sgn_round(&SGN_OTHER, t.scope, &s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, seat, 0x4e, 0x3e);
    /* the attempt this member holds */
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    sgn_round(r, t.scope, &s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, seat, 0x3d, 0x2d);
    SGN_T = ZD_T;
    SGN_PS = ZD_PS;

    /* ---- held and acked, not Live: nothing credited, the profile SOLO, the reason said (C11). Owed zero stays
     * zero. Kills zb-solo-live-any, zb-solo-live-complete, zb-solo-decide-forced. */
    CHECK(sgn_is(c, t.scope, &fo, GZ_ZB_REFUSED, GZ_PROFILE_SOLO, GZ_ZBW_NOT_LIVE, GZ_ZB_ITEM_NONE, -1));
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 0, NULL) == GZ_ZB_OK);
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 100000, 100000, NULL) == GZ_ZB_GATE_FAILED);
    {
        static const uint8_t st[] = {GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_DEAD,
                                     GZ_SIGN_ROUND_NOT_LIVE};
        for (size_t k = 0; k < sizeof st; k++) {
            r->state = st[k];
            CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
        }
    }
    /* ---- Live, the whole path held: a credit may be made. Kills zb-solo-verifier, zb-solo-never-signed-live,
     * zb-solo-decide-plain, zb-held-never-solo, zb-held-solo-as-pair, zb-solo-in-form, zb-solo-in-rule,
     * zb-solo-in-capacity, zb-solo-why-null. */
    r->state = GZ_SIGN_ROUND_LIVE;
    sgn_walk(c, s, t.scope, r, &fo, &fo_other);
    CHECK(SGN_CREDIT(c, t.scope, &fo));
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 100000, 100500, NULL) == (SGN_LOADS ? GZ_ZB_OK : GZ_ZB_GATE_FAILED));
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 100500, 100000, NULL) == (SGN_LOADS ? GZ_ZB_OK : GZ_ZB_GATE_FAILED));

    /* ---- each held item of the path removed in turn, then damaged in turn: no credit, the reason names it; a
     * factory that holds a balance fails closed. An item that is not of the path is not held and not needed. */
    for (uint16_t i = 0; i < r->def.n_items; i++) {
        uint8_t what = sgn_what(i);
        if (!r->have_final[i]) {
            r->have_final[i] = 1;                                      /* a flag alone adds nothing */
            CHECK(SGN_CREDIT(c, t.scope, &fo));
            r->have_final[i] = 0;
            continue;
        }
        path++;
        r->have_final[i] = 0;
        /* Kills zb-solo-signed-ignored. */
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_UNSIGNED, what, i));
        CHECK(gz_c_zb_credit(c, t.scope, &fo, 100000, 100000, NULL) == GZ_ZB_GATE_FAILED);
        CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 0, NULL) == GZ_ZB_OK);
        r->have_final[i] = 1;
        r->final_sig[i][7] ^= 1;
        /* Kills zb-solo-verify-nothing. */
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_SIGNATURE, what, i));
        r->final_sig[i][7] ^= 1;
        /* the same item's signature of the other attempt: a good signature, of other bytes */
        memcpy(r->final_sig[i], SGN_OTHER.final_sig[i], 64);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_SIGNATURE, what, i));
        zd_sign(r, (const uint8_t(*)[34])scripts);
        CHECK(SGN_CREDIT(c, t.scope, &fo));
    }
    CHECK(path == (seat == 1 ? 3u : 5u));          /* depth 1: 2 x 1 + 1 items; depth 2: 2 x 2 + 1 */
    /* a byte of each item in turn. Kills zb-solo-form-agrees (the reason is the held set's, not the signatures'). */
    for (uint16_t i = 0; i < r->def.n_items; i++) {
        gz_sign_item_txw(&r->def, i)[r->def.items[i].tx_len - 5u] ^= 1;
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_BYTES, sgn_what(i), i));
        gz_sign_item_txw(&r->def, i)[r->def.items[i].tx_len - 5u] ^= 1;
    }
    CHECK(SGN_CREDIT(c, t.scope, &fo));

    /* ---- the amounts the path's items spend are the rebuild's, not the round's word: an item that says it
     * spends another amount or script changes nothing (the signature is checked against the rules' output) */
    r->def.items[0].spent_amount++;
    r->def.items[r->def.n_items - 1].spent_script[5] ^= 1;
    CHECK(SGN_CREDIT(c, t.scope, &fo));
    r->def.items[0].spent_amount--;
    r->def.items[r->def.n_items - 1].spent_script[5] ^= 1;

    /* ---- the set is not the rules': a payout missing at the end, the tree's items alone */
    r->def.n_items--;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_COUNT, GZ_ZB_ITEM_NONE, -1));
    r->def.n_items = ZD_T.n_nodes;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_COUNT, GZ_ZB_ITEM_NONE, -1));         /* Kills zb-why-count. */
    r->def.n_items = (uint16_t)(ZD_T.n_nodes + ZD_PS.n);
    /* the member's own payout script not the one the payouts pay it */
    s->lobby.m.payout_script[10] ^= 1;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_OWN_SCRIPT, GZ_ZB_ITEM_DISTRIBUTION, ZD_T.n_nodes));
    s->lobby.m.payout_script[10] ^= 1;
    /* another member: the round names another seat as this node. Its key is not that member's. */
    r->me = (uint8_t)(seat % 3 + 1);
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_OWN_KEY, GZ_ZB_ITEM_NONE, -1));
    r->me = (uint8_t)seat;
    /* the key at the member's seat is not the one it holds for this lobby (C2): every signature is good and the
     * payouts pay its script, but the channel output would be somebody else's. Kills zb-solo-own-key. */
    s->lobby.m.factory_key[9] ^= 1;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_OWN_KEY, GZ_ZB_ITEM_NONE, -1));
    s->lobby.m.factory_key[9] ^= 1;
    CHECK(SGN_CREDIT(c, t.scope, &fo));
    /* the round has another number of participants than its saved proposal. Kills zb-solo-participants. */
    r->def.n_participants++;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
    r->def.n_participants--;
    /* the round not marked design 2: its items read as a tree alone, neither INTERIM nor design 2 */
    r->def.design2 = 0;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_NOT_DESIGN2, SGN_ANY, SGN_ANY));
    r->def.design2 = 1;
    CHECK(SGN_CREDIT(c, t.scope, &fo));

    /* ---- the saved records decide which tree (SOLO-TREE.md 2), never the bytes alone */
    {
        static uint8_t keep[sizeof r->proposal];
        uint32_t keep_len = r->proposal_len;
        memcpy(keep, r->proposal, keep_len);
        /* record 52 beside 54: no tree at all. Kills zb-why-records-solo. */
        sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 1, 0, &pr);
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
        /* no record 54: the records name a leaf-pair tree (rule 0), which has more transactions than are held here;
         * the bytes are a solo tree's, and are not asked. Kills b92-d2held-nodes. */
        sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 1, &pr);
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_COUNT, GZ_ZB_ITEM_NONE, -1));
        /* the same records, and terms that give no tree: the rules rebuild nothing. Kills zb-why-rebuild. */
        {
            uint8_t shapes = s->lobby.m.terms.n_shapes;
            s->lobby.m.terms.n_shapes = 0;
            CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
            s->lobby.m.terms.n_shapes = shapes;
        }
        /* no record 54, and a record 52 that names no rule: no tree at all. Kills zb-why-records-pair. */
        pr.has_spare_rule = 1;
        pr.spare_rule = 2;
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
        /* record 32 not 144 (safety-rule.md 3a C8, the spare records): the tree's bytes would be the same, the
         * records are not the solo tree's. Kills zb-solo-records. */
        sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 0, &pr);
        pr.lstock_delay = GZ_TREE_LSTOCK_DEFAULT + 1u;
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
        /* no record 44 at all: not a design-2 proposal, whatever record 54 says. Kills zb-solo-record-44. */
        sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 0, &pr);
        pr.has_distribution = 0;
        pr.distribution = NULL;
        pr.distribution_len = 0;
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
        /* a funding output that is not locked to the participants' aggregate key: every signature of the path would
         * be worthless on it. Kills zb-solo-funding-script (without it a credit). */
        sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 0, &pr);
        pr.funding_script[7] ^= 1;
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
        /* another participant's key that is no point: the rules build no tree. Kills zb-why-build. */
        {
            gz_tree_participant_t bad[4];
            memcpy(bad, parts, sizeof bad);
            sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 0, &pr);
            memset(bad[seat % 3 + 1].factory_key + 1, 0xff, 32);
            pr.participants = bad;
            sgn_save(r, t.scope, &pr);
            CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
        }
        /* record 24's end height is not the round's: the held payouts are locked to another E than the saved
         * proposal says. Kills zb-solo-end-height (without it a credit). */
        sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 0, &pr);
        pr.end_height = SGN_E + 1u;
        sgn_save(r, t.scope, &pr);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));
        /* one figure of the saved proposal not the frozen terms' (C8): the rate, the fixed levels, the funding
         * amount, each by itself, one more (0 to 2) and one less (3 to 5; rev453d: a lower one is what pays the member
         * less). Kills zb-solo-terms-rate, zb-solo-terms-levels, zb-solo-terms-funding. */
        for (int f = 0; f < 6; f++) {
            sgn_proposal(&s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, 0x3d, 0, 0, &pr);
            if (f == 0) pr.tree_feerate++;
            if (f == 1) pr.fixed_levels++;
            if (f == 2) pr.funding_amount++;
            if (f == 3) pr.tree_feerate--;
            if (f == 4) pr.fixed_levels--;
            if (f == 5) pr.funding_amount--;
            sgn_save(r, t.scope, &pr);
            CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_TERMS, GZ_ZB_ITEM_NONE, -1));
        }
        /* the saved proposal of the other attempt (another funding output): the rebuild is not what is held */
        memcpy(r->proposal, SGN_OTHER.proposal, SGN_OTHER.proposal_len);
        r->proposal_len = SGN_OTHER.proposal_len;
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_BYTES, GZ_ZB_ITEM_TREE_TX, 0));
        /* a proposal that cannot be read */
        memcpy(r->proposal, keep, keep_len);
        r->proposal_len = keep_len - 70u;
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_RECORDS, GZ_ZB_ITEM_NONE, -1));      /* Kills zb-why-unreadable. */
        r->proposal_len = keep_len;
        CHECK(SGN_CREDIT(c, t.scope, &fo));
        /* the lobby's terms give no tree for this member count: the rules rebuild nothing. Kills zb-why-params. */
        {
            uint8_t shapes = s->lobby.m.terms.n_shapes;
            s->lobby.m.terms.n_shapes = 0;
            CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_REBUILD, GZ_ZB_ITEM_NONE, -1));
            s->lobby.m.terms.n_shapes = shapes;
        }
        CHECK(SGN_CREDIT(c, t.scope, &fo));
    }

    /* ---- OUTCOME: a whole factory at another fee rate than the frozen terms': proposal, funding, tree, payouts
     * and every signature agree with each other, at 20 times the rate, and it is Live. The member's channel payout
     * would pay it less than the terms say (rev453a M1): no credit, and the reason says the terms.
     * Kills zb-solo-terms-none. */
    {
        static gz_terms_outer_t dear;
        gz_tree_params_t at_terms, at_dear;
        dear = s->lobby.m.terms;
        dear.tree_feerate *= 20u;
        /* c the frozen terms' all the same: c holds the rate's reserve, so the channel amount gives way */
        CHECK(gz_tree_params_solo(&s->lobby.m.terms, 3, &at_terms) == GZ_TREE_P_OK);
        CHECK(gz_tree_params_solo(&dear, 3, &at_dear) == GZ_TREE_P_OK && at_dear.capacity > at_terms.capacity);
        dear.channel_sat -= at_dear.capacity - at_terms.capacity;
        sgn_round(r, t.scope, &dear, &cr, parts, (const uint8_t(*)[34])scripts, seat, 0x3d, 0x2d);
        r->state = GZ_SIGN_ROUND_LIVE;
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_TERMS, GZ_ZB_ITEM_NONE, -1));
        CHECK(gz_c_zb_credit(c, t.scope, &fo, 100000, 100000, NULL) == GZ_ZB_GATE_FAILED);
        CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 0, NULL) == GZ_ZB_OK);
        /* the same factory under terms that do say that rate is credited: nothing else in it is wrong */
        {
            static gz_terms_outer_t frozen;
            frozen = s->lobby.m.terms;
            s->lobby.m.terms = dear;
            CHECK(SGN_CREDIT(c, t.scope, &fo));
            s->lobby.m.terms = frozen;
        }
        sgn_round(r, t.scope, &s->lobby.m.terms, &cr, parts, (const uint8_t(*)[34])scripts, seat, 0x3d, 0x2d);
        r->state = GZ_SIGN_ROUND_LIVE;
        CHECK(SGN_CREDIT(c, t.scope, &fo));
    }

    /* ---- another attempt, another lobby */
    {
        gz_sign_round_t *r2 = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 2];
        static gz_sign_round_t was;
        was = *r2;
        *r2 = SGN_OTHER;                           /* acked, never funded: beside the Live one */
        /* the Live attempt is credited; the other, asked by its own funding output, is not. Kills
         * zb-solo-live-any again with two attempts held. */
        CHECK(SGN_CREDIT(c, t.scope, &fo));
        CHECK(sgn_is(c, t.scope, &fo_other, GZ_ZB_REFUSED, GZ_PROFILE_SOLO, GZ_ZBW_NOT_LIVE, GZ_ZB_ITEM_NONE, -1));
        /* the other attempt's whole set of signatures on the Live attempt's items */
        for (uint16_t i = 0; i < r->def.n_items; i++) memcpy(r->final_sig[i], SGN_OTHER.final_sig[i], 64);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_SIGNATURE, GZ_ZB_ITEM_TREE_TX, 0));
        ZD_T = SGN_T; ZD_PS = SGN_PS;
        zd_sign(r, (const uint8_t(*)[34])scripts);
        CHECK(SGN_CREDIT(c, t.scope, &fo));
        /* a funding output no attempt has; another lobby; a second round on the same funding output */
        CHECK(SGN_NO(c, t.scope, &fo_none, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
        CHECK(SGN_NO(c, t2.scope, &fo, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
        memcpy(r2->def.funding_txid, fo.txid, 32);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
        /* the round held under another lobby's scope: that lobby is not this node's */
        *r2 = was;
        memcpy(r->def.outer_digest, t2.scope, 32);
        CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
        CHECK(SGN_NO(c, t2.scope, &fo, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
        memcpy(r->def.outer_digest, t.scope, 32);
        CHECK(SGN_CREDIT(c, t.scope, &fo));
    }

    /* ---- after a restart the answer is the same: a start gives the engine its rounds again from the journal
     * (the saved proposal, the items, the finals, each verified as it is read) and empty work space; nothing of
     * the gate is saved. The credit, and a refusal, from work space wiped between the calls. */
    for (int pass = 0; pass < 2; pass++) {
        uint16_t own_item = 0;
        while (own_item < r->def.n_items && !r->have_final[own_item]) own_item++;
        if (pass) r->have_final[own_item] = 0;
        for (int again = 0; again < 2; again++) {
            memset(c->sg_d2, again ? 0xa5 : 0, sizeof *c->sg_d2);
            memset(c->sg_tree, again ? 0x5a : 0, sizeof *c->sg_tree);
            CHECK(pass ? SGN_NO(c, t.scope, &fo, GZ_ZBW_UNSIGNED, sgn_what(own_item), own_item) : SGN_CREDIT(c, t.scope, &fo));
        }
        if (pass) r->have_final[own_item] = 1;
    }
    CHECK(SGN_CREDIT(c, t.scope, &fo));
    /* the host's node has no member's gate; no engine, no answer */
    c->cfg.host = 1;
    CHECK(SGN_NO(c, t.scope, &fo, GZ_ZBW_NOT_HELD, GZ_ZB_ITEM_NONE, -1));
    c->cfg.host = 0;
    sgn_exit_end(c);
    memset(r, 0, sizeof *r);
    w_free(3);
}

/* The ctest hostile_solo_gate (HH-42) and a part of node_lobby, over the library every program links; the ctest
 * node_solo_gate_walk over the one that loads a solo tree. */
static void test_solo_gate(void)
{
    for (uint32_t seat = 1; seat <= 3; seat++) sgn_gate_at(seat);
}

#endif

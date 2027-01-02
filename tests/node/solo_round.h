/* One whole creation round of a new design-2 factory, a host and its three members, each a whole node with its own
 * signing engine, real keys and real MuSig2, the real tree and the import's check, to the members' partial signatures
 * (docs/design-2026-12/SOLO-SWITCHES.md rows 3, 7 and 9; THREAT-MODEL-2 HH-49; review B of #472, M1). Included by
 * test_node_lobby.c, for its mode "solo-switch". The host's funding transaction is the test's (ru_plan), the channel
 * signers are chan_terms.h's stand-ins.
 *
 * In the test builds' node (ctest hostile_solo_switch) the round is the solo tree's, by what the host sent and what each
 * member saved, never by asking the node's own functions: the funding R_S(root) to the satoshi, record 54 = 1 and no
 * record 52 or 56, and each member's reserved channel the output of the tree that is its own. With three members, member
 * 1's channel is output 0 of the root and members 2 and 3 share the one transaction below it, as its outputs 0 and 1: a
 * reservation by the transaction alone would be the neighbour's too.
 *
 * Over the library every program people install links (ctest node_solo_switch_locked) the same lobby makes the leaf pair's
 * round: R1(root), record 52 = 1, no record 54, and three leaves of three transactions. */

static int sr_import_dist(void *ctx, const void *in, const uint8_t (*scripts)[34], uint32_t E, uint8_t *tx, size_t cap,
                          size_t *len, uint8_t sighash[32])
{
    return gz_tree_import_distribution((secp256k1_context *)ctx, (const gz_tree_build_in_t *)in, scripts, E, tx, cap, len,
                                       sighash) == GZ_TREE_I_OK;
}

/* Node n's one round of this lobby, or NULL. */
static const gz_sign_round_t *sr_round(int n, const terms_t *t)
{
    const gz_sign_round_t *r = NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *x = &N[n].n->sign->rounds[i];
        if (x->state == GZ_SIGN_ROUND_FREE || memcmp(x->def.outer_digest, t->scope, 32) != 0) continue;
        if (r) return NULL;
        r = x;
    }
    return r;
}

static void test_solo_round(void)
{
#ifdef GZ_SOLO_TEST_BUILD
    const int on = 1;
#else
    const int on = 0;
#endif
    static gz_tree_crypto_t cr;
    static const gz_node_exit_port_t port = {ru_hold, ru_take, x_sweep, NULL, NULL, NULL, NULL, NULL};
    static gz_sign_msg_t msg;
    static gz_rmsg_propose_t pm;
    void *xm = calloc(1, gz_node_exit_size());
    terms_t t;
    gz_terms_outer_t o;
    gz_tree_params_t solo, pair;
    uint8_t got[4][32], txid[32], want[32];
    int seats = 0;
    CHECK(xm != NULL);
    if (!xm) return;
    if (!TCTX) TCTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(TCTX, &cr);
    NK.secp = TCTX; NK.host_index = 900; NK.is_host = ru_is_host;
    W_HOST_NK = 1;
    RU_LEN = 0;
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    memset(CT_SG, 0, sizeof CT_SG);
    memset(CT_NOW, 0, sizeof CT_NOW);
    memset(got, 0, sizeof got);
    W_PAYOUT = 1;
    for (int n = 0; n <= 3; n++) {
        FC_ON[n] = 3;
        w_node_engine(n, n, GZ_MEMBER_SIGNING_AUTO, 0);
        FC_ON[n] = 0;
        N[n].cfg.tree_crypto = &cr;
        N[n].cfg.tree_import = ru_import;
        N[n].cfg.tree_import_dist = sr_import_dist;
        N[n].cfg.tree_import_ctx = TCTX;
        if (n == 0) {
            nk_install(&N[0].cfg, &N[0]);   /* a real host: it signs its own proposals and messages */
            WWALLET[0].plan = ru_plan; WWALLET[0].sign_plan = ru_sign_plan; WWALLET[0].adopt = x_adopt;
            WWALLET[0].release = x_release; WWALLET[0].spend_back = x_sb;
            N[0].cfg.exit_mem = xm; N[0].cfg.exit_mem_size = gz_node_exit_size();
            N[0].cfg.exit_slots = 1; N[0].cfg.exit_port = &port;
        }
        h_new_node(&N[n]);
        CHECK(w_start(n) == GZ_OK);
        w_tip(n, 1001);
    }
    W_PAYOUT = 0;
    W_TREE_DESIGN = 2;
    make_terms(&t, 3, 3, 4340);
    W_TREE_DESIGN = 0;
    CHECK(lt_outer(t.outer, t.on, &o) && gz_tree_params_solo(&o, 3, &solo) == GZ_TREE_P_OK);
    CHECK(gz_tree_params_rule(&o, 3, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &pair) == GZ_TREE_P_OK);
    CHECK(solo.funding_amount < pair.funding_amount);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    for (int k = 0; k < 800 && !(zd_reserved(N[1].n, t.scope) && zd_reserved(N[2].n, t.scope) && zd_reserved(N[3].n, t.scope)) &&
                    !said(0, 0, "outcome="); k++)
        w_run(250, 250);
    /* what the host proposed. A host that plans the other form's amount, or proposes the other form, begins no round
     * here or none a member takes: kills solo-host-funds-pair, solo-host-proposes-pair. */
    CHECK(said(0, 0, "sign-begin scope=") == 1 && said(0, 0, "sign-begin-refused") == 0);
    for (int n = 0; n <= 3; n++) {
        const gz_sign_round_t *r = sr_round(n, &t);
        CHECK(r != NULL);
        if (!r) continue;
        CHECK(gz_sign_decode(r->proposal, r->proposal_len, &msg) &&
              gz_rmsg_propose_decode(msg.records, msg.records_len, &pm) == GZ_RMSG_OK && pm.p.has_distribution);
        CHECK(pm.p.funding_amount == (on ? solo.funding_amount : pair.funding_amount) &&
              r->def.funding_amount == pm.p.funding_amount);
        CHECK(pm.p.has_leaf_form == on && (!on || pm.p.leaf_form == GZ_TREE_LEAF_FORM_SOLO));
        CHECK(pm.p.has_spare_rule == !on && !pm.p.has_slot_kinds);
    }
    /* what each member reserved before its first partial signature. A member that cannot rebuild the solo tree, or finds
     * no transaction of its own in it, reserves nothing: kills solo-build-54-unread, solo-reserve-no-last. */
    for (int n = 1; n <= 3; n++) {
        const gz_sign_round_t *r = sr_round(n, &t);
        const chp_idx_t *x = zd_reserved(N[n].n, t.scope);
        CHECK(said(n, 0, "sign-refused") == 0);
        CHECK(r && x && r->me >= 1 && r->me <= 3 && !(seats & (1 << r->me)));
        if (!r || !x || r->me < 1 || r->me > 3) continue;
        seats |= 1 << r->me;
        memcpy(got[r->me], x->channel_id, 32);
        CHECK(x->state >= 1 && x->role == 2 && !memcmp(x->round_id, r->id, 32));
        if (!on) continue;
        /* by hand: the seat's transaction among the round's items, and the seat's output of it (BOLT 2's id). The
         * transaction's id alone is right at outputs 0 only: kills solo-reserve-txid-alone. */
        const int item = r->me == 1 ? 0 : 1;
        gz_tx_txid(gz_sign_item_tx(&r->def, (uint16_t)item), r->def.items[item].tx_len, txid);
        sc_id(txid, r->me == 3 ? 1 : 0, want);
        CHECK(!memcmp(x->channel_id, want, 32));
    }
    CHECK(seats == 0xe);
    CHECK(memcmp(got[1], got[2], 32) && memcmp(got[1], got[3], 32) && memcmp(got[2], got[3], 32));
    if (on) CHECK(!memcmp(got[2], got[3], 31) && (got[2][31] ^ got[3][31]) == 1);   /* one transaction, two outputs */
    no_errors(3);
    w_free(3);
    memset(&WWALLET[0], 0, sizeof WWALLET[0]);
    W_HOST_NK = 0;
    free(xm);
}

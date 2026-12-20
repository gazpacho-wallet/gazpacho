/* The solo tree, piece solo-2 (spec/terms.md 4.2b; docs/design-2026-12/SOLO-TREE.md 4 and 6).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 *   SOLO-X   T1-4's three tree transactions, its distribution, the payout of
 *            the root's output 0 and m1's channel payout: txids from the
 *            product builder and payout builder (E = 300,000, the funding
 *            outpoint (sha256("gazpacho test solo funding"), 0), test keys)
 *   SOLO-A   the fundings at 4, 23 and 64 members; c' = 99,197
 *   SOLO-P   the distribution 100,380 / 100,379 x 3; the root output's
 *            payout 100,253 each; the channel payout 100,000; the signing
 *            items 10, 63 and 170; the payout invariant
 *   SOLO-RT  T1-4 at R = 100, 1,000 and 10,000 sat/kvB
 *   SOLO-F   E1's twelve floors, refused one sat below; the T1 lobby
 *            vectors; 1,000,000 sat/kvB refused; the highest accepted rate
 *            at 4 and 64 members and the gap below each
 *   prefix   the import in capacity mode (c', stock 546), cut and compared;
 *            the cut's assertions each refuse a tampered import
 *   RS-5     a channel 1 sat short or over, a spare output, a leaf kickoff,
 *            a script path on a channel, a missing channel payout, a payout
 *            paying the host, record 52 present, record 56 present: each
 *            refused with its reason
 *   profile  gz_tree_profile gives SOLO for SOLO-X's tree, and a profile
 *            that disagrees with the records' row is refused
 *   bytes    the byte profile (printed: every transaction's size)
 *
 * Until the switch (solo-6) the member's check refuses record 54 before any
 * of this (test_tree_checks.c solo_records_refused); these are the checks
 * solo-6 calls. THE KEYS ARE TEST KEYS (terms.md section 11). */
#include "tree_test.h"
#include "gazpacho/tree_import.h"

#define E_SOLO 300000u

static gz_tree_crypto_t CR;
static uint8_t HOST[33], MEM[GZ_TREE_MAX_MEMBERS][33], PAYS[GZ_TREE_MAX_MEMBERS][34];
static gz_tree_participant_t PARTS[GZ_TREE_MAX_MEMBERS + 1];
static gz_tree_t TREE, T2;
static gz_tree_import_t IMPORT, IM2;
static gz_payouts_t PAY, P2;
static uint8_t BUF[GZ_PAYOUT_TX_MAX], REC44[GZ_PAYOUT_TX_MAX];
static gz_tree_params_t PRM;

static void xonly_of(const char *label, uint8_t out[32])
{
    uint8_t pub[33];
    test_pub(label, pub);
    memcpy(out, pub + 1, 32);
}

static void keys(uint32_t n)
{
    char label[64];
    test_pub("host", HOST);
    memcpy(PARTS[0].factory_key, HOST, 33);
    for (uint32_t i = 0; i < n; i++) {
        snprintf(label, sizeof label, "solo member %u factory", i + 1);
        test_pub(label, MEM[i]);
        memcpy(PARTS[i + 1].factory_key, MEM[i], 33);
        snprintf(label, sizeof label, "solo member %u payout", i + 1);
        PAYS[i][0] = 0x51; PAYS[i][1] = 0x20;
        xonly_of(label, PAYS[i] + 2);
    }
}

/* T1's solo build inputs for n members at `rate`, levels overridden when given. */
static void inputs(uint32_t n, uint64_t rate, const uint8_t *lv, size_t nlv, gz_tree_build_in_t *in)
{
    gz_terms_outer_t t;
    uint8_t internal[32], key[32];
    t1_terms(&t);
    t.tree_feerate = rate;
    if (lv) {
        t.target = n;
        t.n_shapes = 1;
        t.shapes[0].max_members = (uint16_t)(n < 4 ? 4 : n);
        t.shapes[0].n_interior = (uint8_t)(nlv - 1);
        for (size_t i = 0; i + 1 < nlv; i++) t.shapes[0].interior[i] = lv[i];
        t.shapes[0].leaf_kind = 3;
    }
    keys(n);
    if (gz_tree_params_solo(&t, n, &PRM) != GZ_TREE_P_OK) { printf("params_solo refused n %u\n", n); abort(); }
    memset(in, 0, sizeof *in);
    in->profile = GZ_TREE_PROFILE_D2;
    in->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in->spare_rule = GZ_TREE_SPARE_RULE_0;
    in->capacity = PRM.capacity;
    in->levels = PRM.levels;
    in->n_levels = PRM.n_levels;
    in->fixed_levels = PRM.D;
    in->n_members = n;
    in->host_key = HOST;
    in->member_keys = (const uint8_t(*)[33])MEM;
    in->end_height = E_SOLO;
    in->tree_feerate = rate;
    in->lstock_csv = 144;
    tr_sha256((const uint8_t *)"gazpacho test solo funding", 26, in->funding_txid);
    in->funding_vout = 0;
    in->funding_amount = PRM.funding_amount;
    if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEM, n, NULL, internal, key)) abort();
    in->funding_script[0] = 0x51; in->funding_script[1] = 0x20;
    memcpy(in->funding_script + 2, key, 32);
}

/* A txid in internal order against its display hex. */
static int txid_is(const uint8_t internal[32], const char *display)
{
    uint8_t rev[32];
    for (int i = 0; i < 32; i++) rev[i] = internal[31 - i];
    return eqhex(rev, 32, display);
}

static const gz_payout_t *payout_on(const gz_payouts_t *ps, uint8_t kind, int node, uint32_t vout)
{
    for (uint32_t k = 0; k < ps->n; k++)
        if (ps->p[k].kind == kind && ps->p[k].node == node && (node < 0 || ps->p[k].vout == vout)) return &ps->p[k];
    return NULL;
}

/* Output j of node i: its offset in the bytes. */
static size_t out_at(const gz_tree_node_t *n, size_t j)
{
    gz_tx_info_t info;
    size_t at;
    if (!gz_tx_parse(n->tx, n->tx_len, &info)) abort();
    at = info.out_at;
    for (size_t k = 0; k < j; k++) at += 8 + 1 + n->tx[at + 8];
    return at;
}

static void set_amount(gz_tree_t *t, int i, size_t j, uint64_t amount)
{
    gz_tree_node_t *n = &t->node[i];
    size_t at = out_at(n, j);
    for (int b = 0; b < 8; b++) n->tx[at + b] = (uint8_t)(amount >> (8 * b));
    n->out_amount[j] = amount;
    gz_tx_txid(n->tx, n->tx_len, n->txid);
}

static void set_script(gz_tree_t *t, int i, size_t j, const uint8_t script[34])
{
    gz_tree_node_t *n = &t->node[i];
    size_t at = out_at(n, j);
    if (n->tx[at + 8] != 34) abort();
    memcpy(n->tx + at + 9, script, 34);
    memcpy(n->out_script[j], script, 34);
    gz_tx_txid(n->tx, n->tx_len, n->txid);
}

/* KeyAgg(host, member m) tweaked with `merkle` (NULL: BIP 86), as a script. */
static void member_script(uint32_t m, const uint8_t *merkle, uint8_t script[34])
{
    uint8_t internal[32];
    script[0] = 0x51; script[1] = 0x20;
    if (!CR.agg_tweak(CR.ctx, HOST, (const uint8_t(*)[33])MEM + m, 1, merkle, internal, script + 2)) abort();
}

/* The distribution's record 44 (from the payout builder's bytes). */
static size_t rec44_of(const gz_payouts_t *ps, uint8_t *out)
{
    size_t len;
    uint8_t txid[32], sig[32];
    if (gz_payout_tx(ps, &ps->p[0], (const uint8_t(*)[34])PAYS, BUF, sizeof BUF, &len, txid, sig) != GZ_PAYOUT_OK) abort();
    return gz_tree_record44(BUF, len, out, GZ_PAYOUT_TX_MAX);
}

/* ------------------------------------------------------------- SOLO-X */

static void solo_x(void)
{
    gz_tree_build_in_t bi;
    const gz_payout_t *p;
    uint8_t txid[32], sig[32], script[34];
    size_t len;
    inputs(4, 100, NULL, 0, &bi);
    CHECK(PRM.capacity == 100253 && PRM.funding_amount == 401783 && PRM.leaf_form == GZ_TREE_LEAF_FORM_SOLO);
    CHECK(gz_tree_node_count(&PRM) == 3);
    CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(TREE.leaf_form == GZ_TREE_LEAF_FORM_SOLO && TREE.n_nodes == 3);
    CHECK(txid_is(TREE.node[0].txid, "24488400285fe01ef5d0c6d2c9ce37bb3e90e48d309070e316e8e416e3da67e6"));
    CHECK(txid_is(TREE.node[1].txid, "453e91d51887dbfcc0a4313aaf143c1e42a883941dba55ee234f17b52b9f5dfd"));
    CHECK(txid_is(TREE.node[2].txid, "930464f4657642fb05d6b1e3858fb791a18f7dbf7f16954c0d3c9c9d8587ea9c"));
    /* who can spend: the channels are CN-2's KeyAgg(host, member) at (N.0, 0), (N.0, 1), (N.1, 0), (N.1, 1) */
    for (uint32_t m = 0; m < 4; m++) {
        int node = 1 + (int)(m / 2);
        member_script(m, NULL, script);
        CHECK(TREE.leaf_state[m] == node && TREE.chan_vout[m] == m % 2);
        CHECK(TREE.node[node].out_kind[m % 2] == GZ_OUT_CHANNEL && TREE.node[node].out_amount[m % 2] == 100253);
        CHECK(memcmp(TREE.node[node].out_script[m % 2], script, 34) == 0);
    }
    CHECK(TREE.node[0].out_amount[0] == 200763 && TREE.node[0].out_amount[1] == 200763);   /* 2c + fee(2) + 240 */
    for (uint32_t i = 0; i < 3; i++) CHECK(TREE.node[i].tx_len == 64 + 43 * 2 && TREE.node[i].nsequence == 1);
    CHECK(gz_tree_payouts(&TREE, E_SOLO, 100, &PAY) == GZ_PAYOUT_OK);
    CHECK(PAY.n == 7);                                 /* the distribution, 2 tree payouts, 4 channel payouts */
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])PAYS, BUF, sizeof BUF, &len, txid, sig) == GZ_PAYOUT_OK);
    CHECK(txid_is(txid, "37bdb22e0a649781179af81f4f46db8ce451e82cbff91616b5efee8cb5164a05"));
    printf("bytes: distribution %zu\n", len);
    p = payout_on(&PAY, GZ_PAYOUT_TREE, 0, 0);
    CHECK(p != NULL);
    if (p) {
        CHECK(gz_payout_tx(&PAY, p, (const uint8_t(*)[34])PAYS, BUF, sizeof BUF, &len, txid, sig) == GZ_PAYOUT_OK);
        CHECK(txid_is(txid, "30f72bdcc137a474d0256462200b3537dc393c89900ef057f1bb0b1d716decbb"));
        printf("bytes: tree payout (2 members) %zu\n", len);
    }
    p = payout_on(&PAY, GZ_PAYOUT_CHANNEL, 1, 0);
    CHECK(p != NULL);
    if (p) {
        CHECK(gz_payout_tx(&PAY, p, (const uint8_t(*)[34])PAYS, BUF, sizeof BUF, &len, txid, sig) == GZ_PAYOUT_OK);
        CHECK(txid_is(txid, "f092fcbd9c9ba0fc412b47658e8019fb9ebd1dd01079ce864213e412744f53b4"));
        CHECK(p->first == 0 && p->count == 1 && p->has_merkle == 0);
        CHECK(memcmp(p->internal, TREE.chan_internal[0], 32) == 0);
        printf("bytes: channel payout %zu\n", len);
    }
    printf("bytes: tree transactions %u, %u, %u (64 + 43k; 81 + 43k vB signed)\n", TREE.node[0].tx_len,
           TREE.node[1].tx_len, TREE.node[2].tx_len);
    /* no kickoff or spare payout */
    CHECK(payout_on(&PAY, GZ_PAYOUT_SPARE, 1, 2) == NULL);
    for (uint32_t k = 0; k < PAY.n; k++) CHECK(PAY.p[k].kind != GZ_PAYOUT_SPARE);
    /* the funding must be exactly R_S(root) */
    bi.funding_amount = 401782;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_SOLO_FUNDING);
    bi.funding_amount = 401784;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_SOLO_FUNDING);
    /* ... checked before any node is built (rev320a L1; the root's own budget check would refuse later with the
     * same code, after building the root) */
    T2 = TREE;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_SOLO_FUNDING && T2.n_nodes == 0);
    bi.funding_amount = 401782;
    T2 = TREE;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_SOLO_FUNDING && T2.n_nodes == 0);
    bi.funding_amount = 401783;
    /* a solo tree only under design 2 and spare rule 0 */
    bi.spare_rule = GZ_TREE_SPARE_RULE_1;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_ARGUMENT);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.profile = GZ_TREE_PROFILE_INTERIM;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_ARGUMENT);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.leaf_form = 2;
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_ARGUMENT);
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_solo_tree_check(&TREE, &bi, &CR, NULL) == GZ_CHK_OK);
    /* the import's solo mode only under design 2 and spare rule 0 */
    bi.spare_rule = GZ_TREE_SPARE_RULE_1;
    CHECK(gz_tree_import_build(test_ctx(), &bi, &IMPORT) == GZ_TREE_I_ARGUMENT);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.profile = GZ_TREE_PROFILE_INTERIM;
    CHECK(gz_tree_import_build(test_ctx(), &bi, &IMPORT) == GZ_TREE_I_ARGUMENT);
    bi.profile = GZ_TREE_PROFILE_D2;
    /* a channel payout below 546 has none: a channel of 798 pays 545 (fee(1) 13, anchor 240), 799 pays 546. The
     * builder never makes such a tree (the import's minimum funding binds far above it: c = 798 is refused), so the
     * payout builder is given the struct directly */
    {
        uint64_t f;
        bi.capacity = 798;
        CHECK(gz_tree_requirement_solo(bi.levels, bi.n_levels, 4, 798, 100, &f));
        bi.funding_amount = f;
        CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_IMPORT_MINIMUM);
        bi.capacity = PRM.capacity;
        bi.funding_amount = PRM.funding_amount;
    }
    for (uint64_t c = 798; c <= 799; c++) {
        T2 = TREE;
        T2.node[1].out_amount[0] = c;
        CHECK(gz_tree_payouts(&T2, E_SOLO, 100, &P2) == (c == 798 ? GZ_PAYOUT_DUST : GZ_PAYOUT_OK));
        if (c == 799) {
            const gz_payout_t *cp = payout_on(&P2, GZ_PAYOUT_CHANNEL, 1, 0);
            CHECK(cp != NULL && gz_payout_amount(&P2, cp, 0) == 546);
        }
    }
}

/* ---------------------------------------------------- SOLO-A, SOLO-P, SOLO-RT */

static void amounts(void)
{
    static const uint8_t L43[2] = {4, 3}, L443[3] = {4, 4, 3}, L3[1] = {3};
    gz_tree_params_t p;
    uint64_t f;
    CHECK(gz_tree_requirement_solo(L3, 1, 4, 100253, 100, &f) && f == 401783);
    CHECK(gz_tree_requirement_solo(L43, 2, 23, 100253, 100, &f) && f == 2310968);
    CHECK(gz_tree_requirement_solo(L443, 3, 64, 100253, 100, &f) && f == 6429858);
    CHECK(gz_tree_solo_import_capacity(100253, 100) == 99197);
    /* the bounds */
    CHECK(!gz_tree_requirement_solo(L3, 1, 1, 100253, 100, &f));            /* a channel needs a parent */
    CHECK(!gz_tree_requirement_solo(L3, 1, 4, GZ_TREE_CAPACITY_MAX + 1, 100, &f));
    CHECK(!gz_tree_requirement_solo(L3, 1, 4, GZ_TREE_CAPACITY_MAX / 2, 100, &f));
    /* two members: the channels' sum within 2.1e15 but R_S = 2c + 257 above it, refused; one sat less fits */
    CHECK(!gz_tree_requirement_solo(L3, 1, 2, GZ_TREE_CAPACITY_MAX / 2, 100, &f));
    CHECK(gz_tree_requirement_solo(L3, 1, 2, (GZ_TREE_CAPACITY_MAX - 258) / 2, 100, &f) && f == GZ_TREE_CAPACITY_MAX - 1);
    CHECK(gz_tree_solo_import_capacity(546 + 480 + 13 + 17 + 545, 100) == 0);
    CHECK(gz_tree_solo_import_capacity(546 + 480 + 13 + 17 + 546, 100) == 546);
    /* the signing items: 10, 63, 170; and 53 tree transactions at 64 */
    memset(&p, 0, sizeof p);
    p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    p.n_members = 4; p.n_levels = 1; p.levels[0] = 3;
    CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 10);
    p.n_members = 23; p.n_levels = 2; p.levels[0] = 4; p.levels[1] = 3;
    CHECK(gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 63);
    p.n_members = 64; p.n_levels = 3; p.levels[0] = 4; p.levels[1] = 4; p.levels[2] = 3;
    CHECK(gz_tree_node_count(&p) == 53 && gz_tree_item_count(&p, GZ_TREE_PROFILE_D2) == 170);
    p.leaf_form = GZ_TREE_LEAF_FORM_PAIR;                                  /* the leaf-pair count unchanged */
    CHECK(gz_tree_node_count(&p) == 53 + 2 * 64);

    /* SOLO-RT at 100, 1,000 and 10,000 sat/kvB: c, funding, the root output's payout, the channel payout */
    {
        static const uint64_t R[3] = {100, 1000, 10000}, C[3] = {100253, 100365, 101490},
                              F[3] = {401783, 402681, 411690}, CH[3] = {100000, 100001, 100010};
        for (int r = 0; r < 3; r++) {
            gz_tree_build_in_t bi;
            const gz_payout_t *d, *tp;
            inputs(4, R[r], NULL, 0, &bi);
            CHECK(PRM.capacity == C[r] && PRM.funding_amount == F[r]);
            CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_OK);
            CHECK(gz_tree_payouts(&T2, E_SOLO, R[r], &P2) == GZ_PAYOUT_OK);
            d = &P2.p[0];
            tp = payout_on(&P2, GZ_PAYOUT_TREE, 0, 0);
            CHECK(tp != NULL);
            if (!tp) continue;
            for (uint32_t m = 0; m < 4; m++) {
                const gz_payout_t *mine = payout_on(&P2, GZ_PAYOUT_CHANNEL, 1 + (int)(m / 2), m % 2);
                uint64_t a_d = gz_payout_amount(&P2, d, m), a_c;
                CHECK(mine != NULL);
                if (!mine) continue;
                a_c = gz_payout_amount(&P2, mine, m);
                CHECK(a_c == CH[r]);
                CHECK(P2.capacity[m] == C[r]);
                /* the payout invariant: distribution >= tree payout >= channel payout >= channel_sat */
                if (m < 2) {
                    CHECK(gz_payout_amount(&P2, tp, m) == C[r]);
                    CHECK(a_d >= gz_payout_amount(&P2, tp, m) && gz_payout_amount(&P2, tp, m) >= a_c);
                }
                CHECK(a_d >= a_c && a_c >= 100000);
            }
            if (r == 0) {
                CHECK(gz_payout_amount(&P2, d, 0) == 100380 && gz_payout_amount(&P2, d, 1) == 100379
                      && gz_payout_amount(&P2, d, 2) == 100379 && gz_payout_amount(&P2, d, 3) == 100379);
                CHECK(gz_payout_amount(&P2, tp, 0) == 100253 && gz_payout_amount(&P2, tp, 1) == 100253);
            }
            CHECK(gz_tree_solo_payout_check(&T2, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, NULL)
                  == GZ_CHK_OK);
        }
    }
}

/* ------------------------------------------------------------- SOLO-F */

static void floors(void)
{
    static const struct { uint32_t n; uint8_t lv[3]; size_t nl; uint64_t f[3]; } FL[4] = {
        {2, {3}, 1, {1470, 1616, 3087}}, {4, {3}, 1, {1532, 1696, 3350}},
        {23, {4, 3}, 2, {1606, 1794, 3696}}, {64, {4, 4, 3}, 3, {1630, 1828, 3827}}};
    static const uint64_t R[3] = {100, 1000, 10000};
    gz_terms_outer_t t;
    for (int i = 0; i < 4; i++)
        for (int r = 0; r < 3; r++) {
            CHECK(gz_tree_solo_floor_ok(FL[i].lv, FL[i].nl, FL[i].n, FL[i].f[r], R[r]));
            CHECK(!gz_tree_solo_floor_ok(FL[i].lv, FL[i].nl, FL[i].n, FL[i].f[r] - 1, R[r]));
        }
    /* the T1 lobby, target 4: every count from 3 */
    t1_terms(&t);
    t.target = 4;
    t.channel_sat = 1532;
    CHECK(gz_terms_solo_floor_ok(&t));
    t.channel_sat = 1531;
    CHECK(!gz_terms_solo_floor_ok(&t));
    t.tree_feerate = 10000;
    t.channel_sat = 3350;
    CHECK(gz_terms_solo_floor_ok(&t));
    t.channel_sat = 3349;
    CHECK(!gz_terms_solo_floor_ok(&t));
    t.tree_feerate = 1000000;
    t.channel_sat = 100000;
    CHECK(!gz_terms_solo_floor_ok(&t));
    t1_terms(&t);
    t.target = 16;
    CHECK(gz_terms_solo_floor_ok(&t));                                    /* T1 itself */
    t.target = 2;
    CHECK(!gz_terms_solo_floor_ok(&t));
    /* [4,4,3] at 64 */
    {
        static const uint8_t L443[3] = {4, 4, 3}, L3[1] = {3};
        CHECK(gz_tree_solo_floor_ok(L443, 3, 64, 1630, 100) && !gz_tree_solo_floor_ok(L443, 3, 64, 1629, 100));
        /* the highest accepted rate and the gap below it: acceptance is not monotone in the rate */
        CHECK(gz_tree_solo_floor_ok(L3, 1, 4, 100000, 535983) && !gz_tree_solo_floor_ok(L3, 1, 4, 100000, 535984));
        CHECK(!gz_tree_solo_floor_ok(L3, 1, 4, 100000, 535976) && gz_tree_solo_floor_ok(L3, 1, 4, 100000, 535975)
              && gz_tree_solo_floor_ok(L3, 1, 4, 100000, 535977));
        CHECK(gz_tree_solo_floor_ok(L443, 3, 64, 100000, 442991) && !gz_tree_solo_floor_ok(L443, 3, 64, 100000, 442992));
        CHECK(!gz_tree_solo_floor_ok(L443, 3, 64, 100000, 442984) && gz_tree_solo_floor_ok(L443, 3, 64, 100000, 442983)
              && gz_tree_solo_floor_ok(L443, 3, 64, 100000, 442985));
        {
            uint32_t refused = 0;
            for (uint64_t r = 535983 - 20000; r <= 535983; r++) refused += !gz_tree_solo_floor_ok(L3, 1, 4, 100000, r);
            CHECK(refused == 1);
            refused = 0;
            for (uint64_t r = 442991 - 20000; r <= 442991; r++) refused += !gz_tree_solo_floor_ok(L443, 3, 64, 100000, r);
            CHECK(refused == 1);
        }
        CHECK(!gz_tree_solo_floor_ok(L3, 1, 1, 100000, 100));
        CHECK(!gz_tree_solo_floor_ok(L3, 1, 4, GZ_TREE_CAPACITY_MAX, 100));
        /* channel_sat at the top of the range: c = channel_sat + 253 would wrap */
        CHECK(!gz_tree_solo_floor_ok(L3, 1, 4, UINT64_MAX, 100) && !gz_tree_solo_floor_ok(L3, 1, 4, UINT64_MAX - 252u, 100));
        /* every channel_sat whose c would wrap, at 100,000 sat/kvB (P = 12,740; rev320b L2): a wrapped c is below
         * P(R), and P(R) < fee(1) + fee(2) + 1,572 at every rate, so c' refuses each even without the bound */
        {
            uint64_t P = gz_tree_payout_reserve(100000), k;
            uint32_t accepted = 0;
            CHECK(P == 12740);
            for (k = 0; k < P; k++) accepted += gz_tree_solo_floor_ok(L3, 1, 2, UINT64_MAX - k, 100000);
            CHECK(accepted == 0);
            CHECK(!gz_tree_solo_floor_ok(L3, 1, 2, GZ_TREE_CAPACITY_MAX + 1, 100000));
        }
        /* where c' >= 546 binds before the import's minimum: above about 60,000 sat/kvB. At 100,000 and two
         * members c = channel_sat + 12,740, and c' = c - 546 - 12,400 - 16,700 - 480 */
        CHECK(gz_tree_solo_import_capacity(30672, 100000) == 546 && gz_tree_solo_import_capacity(30671, 100000) == 0);
        CHECK(gz_tree_solo_floor_ok(L3, 1, 2, 17932, 100000) && !gz_tree_solo_floor_ok(L3, 1, 2, 17931, 100000));
    }
    /* a lobby of target 3 is judged at 3 members: 1,511 accepted, 1,510 refused at 0.1 sat/vB */
    t1_terms(&t);
    t.target = 3;
    t.channel_sat = 1511;
    CHECK(gz_terms_solo_floor_ok(&t));
    t.channel_sat = 1510;
    CHECK(!gz_terms_solo_floor_ok(&t));
}

/* ------------------------------------------------- the prefix check and its cut */

static int kickoff_of(const gz_tree_import_t *im, uint32_t nth)
{
    for (uint32_t i = 0; i < im->n_nodes; i++)
        if (im->node[i].kind == GZ_NODE_LEAF_KICKOFF && nth-- == 0) return (int)i;
    return -1;
}

static void prefix(void)
{
    static const struct { uint32_t n; uint8_t lv[3]; size_t nl; uint64_t r; } CF[] = {
        {4, {3}, 1, 100}, {4, {3}, 1, 10000}, {3, {3}, 1, 100}, {5, {4, 3}, 2, 100}, {23, {4, 3}, 2, 1000},
        {64, {4, 4, 3}, 3, 100}};
    gz_tree_build_in_t bi;
    int32_t at;
    for (size_t c = 0; c < sizeof CF / sizeof *CF; c++) {
        inputs(CF[c].n, CF[c].r, CF[c].lv, CF[c].nl, &bi);
        CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
        CHECK(gz_tree_import_build(test_ctx(), &bi, &IMPORT) == GZ_TREE_I_OK);
        CHECK(IMPORT.n_nodes == TREE.n_nodes + 2 * CF[c].n);
        CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IMPORT, &at) == GZ_CHK_OK && at == -1);
        CHECK(gz_tree_solo_tree_check(&TREE, &bi, &CR, &at) == GZ_CHK_OK);
        /* the byte profile: every tree transaction 64 + 43k bytes unsigned, 81 + 43k vB once signed */
        {
            uint32_t bytes = 0, outs = 0;
            for (uint32_t i = 0; i < TREE.n_nodes; i++) {
                CHECK(TREE.node[i].tx_len == 64 + 43 * (TREE.node[i].n_out - 1u));
                bytes += TREE.node[i].tx_len;
                outs += TREE.node[i].n_out - 1u;
            }
            CHECK(outs == TREE.n_nodes - 1u + CF[c].n);
            printf("bytes: n %u R %llu: %u tree transactions, %u bytes unsigned, %u vB signed, funding %llu\n", CF[c].n,
                   (unsigned long long)CF[c].r, TREE.n_nodes, bytes, bytes + 17u * TREE.n_nodes,
                   (unsigned long long)bi.funding_amount);
        }
        /* the import's distribution in capacity mode is the solo distribution, byte for byte */
        {
            uint8_t sig[32], txid[32];
            size_t len, mine;
            CHECK(gz_tree_payouts(&TREE, E_SOLO, CF[c].r, &PAY) == GZ_PAYOUT_OK);
            CHECK(gz_tree_import_distribution(test_ctx(), &bi, (const uint8_t(*)[34])PAYS, E_SOLO, IMPORT.dist_tx,
                                              sizeof IMPORT.dist_tx, &len, sig) == GZ_TREE_I_OK);
            CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])PAYS, BUF, sizeof BUF, &mine, txid, sig)
                  == GZ_PAYOUT_OK);
            CHECK(len == mine && memcmp(IMPORT.dist_tx, BUF, len) == 0);
            CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, NULL)
                  == GZ_CHK_OK);
        }
    }
    /* T1-4: each of the cut's assertions refuses a tampered import */
    inputs(4, 100, NULL, 0, &bi);
    CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(gz_tree_import_build(test_ctx(), &bi, &IMPORT) == GZ_TREE_I_OK);
    {
        int k0 = kickoff_of(&IMPORT, 0), k1 = kickoff_of(&IMPORT, 1);
        CHECK(k0 > 0 && k1 > k0);
        if (k0 > 0 && k1 > k0) {
            /* the cut alone, untampered */
            IM2 = IMPORT;
            CHECK(gz_tree_solo_cut(&TREE, &IM2, &at) == GZ_CHK_OK && IM2.n_nodes == 3);
            /* one fewer dropped: a leaf kickoff labelled fixed */
            IM2 = IMPORT; IM2.node[k0].kind = GZ_NODE_FIXED;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS);
            /* one more dropped: a fixed node labelled a leaf kickoff */
            IM2 = IMPORT; IM2.node[1].kind = GZ_NODE_LEAF_KICKOFF;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS);
            /* the label: a leaf kickoff marked as a leaf, or a leaf state not marked */
            IM2 = IMPORT; IM2.node[k0].is_ps_leaf = 1;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            IM2 = IMPORT; IM2.node[k0 + 1].is_ps_leaf = 0;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0 + 1);
            IM2 = IMPORT; IM2.node[k0].n_signers = 3;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            /* the slot: the same channel twice */
            IM2 = IMPORT; IM2.node[k1] = IMPORT.node[k0];
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k1);
            /* the script and the amount it spends */
            IM2 = IMPORT; IM2.node[k0].spent_script[5] ^= 1;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            IM2 = IMPORT; IM2.node[k0].spent_amount += 1;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            /* the outpoint: another output of the same parent, or another txid */
            IM2 = IMPORT; IM2.node[k0].tx[37] ^= 1;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            IM2 = IMPORT; IM2.node[k0].tx[5] ^= 1;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            /* the parent's own output, as its bytes pay it */
            IM2 = IMPORT;
            {
                size_t o = 0;
                gz_tx_info_t info;
                int par = IM2.node[k0].parent;
                CHECK(gz_tx_parse(IM2.node[par].tx, IM2.node[par].tx_len, &info));
                o = info.out_at;
                IM2.node[par].tx[o] ^= 1;
            }
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS);
            /* an import consistent with itself (the parent's bytes pay what the kickoff says it spends, and the
             * kickoff's outpoint names those bytes) but not the solo tree: the script, then the amount, refused
             * by the cut at the kickoff; and the parent's bytes alone differing, refused there too */
            for (int what = 0; what < 3; what++) {
                int par;
                size_t o;
                gz_tx_info_t info;
                IM2 = IMPORT;
                par = IM2.node[k0].parent;
                CHECK(gz_tx_parse(IM2.node[par].tx, IM2.node[par].tx_len, &info));
                o = info.out_at;
                for (uint32_t v = 0; v < IM2.node[k0].parent_vout; v++) o += 8 + 1 + IM2.node[par].tx[o + 8];
                if (what == 0) {                                        /* another script, both sides */
                    IM2.node[par].tx[o + 9 + 5] ^= 1;
                    IM2.node[k0].spent_script[5] ^= 1;
                } else if (what == 1) {                                 /* one sat more, both sides */
                    IM2.node[par].tx[o] ^= 1;
                    IM2.node[k0].spent_amount ^= 1;
                } else {                                                /* the parent's bytes alone */
                    IM2.node[par].tx[o] ^= 1;
                }
                {
                    uint8_t ptxid[32];
                    gz_tx_txid(IM2.node[par].tx, IM2.node[par].tx_len, ptxid);
                    memcpy(IM2.node[k0].tx + 5, ptxid, 32);
                }
                CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            }
            /* a leaf pair missing from the import (the last): one kickoff fewer than members */
            IM2 = IMPORT; IM2.n_nodes = (uint16_t)(IM2.n_nodes - 2);
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == -1);
            /* one kept node more than the solo tree has: the cut alone refuses it */
            IM2 = IMPORT; IM2.node[IM2.n_nodes] = IMPORT.node[1]; IM2.n_nodes++;
            CHECK(gz_tree_solo_cut(&TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == -1);
            /* the remap: a kept node's parent names a dropped one */
            {
                int last = -1;
                for (int i = 0; i < IMPORT.n_nodes; i++)
                    if (IMPORT.node[i].kind == GZ_NODE_FIXED) last = i;
                CHECK(last > k0);
                IM2 = IMPORT; IM2.node[last].parent = (int16_t)k0;
                CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == last);
            }
            /* a kept node's bytes changed in the import: its dropped child's outpoint no longer names it */
            IM2 = IMPORT; IM2.node[1].tx[IM2.node[1].tx_len - 5] ^= 1;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == k0);
            /* after the cut, every byte: the rules' kept node one byte off */
            T2 = TREE; T2.node[1].tx[T2.node[1].tx_len - 5] ^= 1;
            IM2 = IMPORT;
            CHECK(gz_tree_solo_prefix_check(&bi, &T2, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS && at == 1);
            /* a leaf-pair tree is not cut */
            T2 = TREE; T2.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
            IM2 = IMPORT;
            CHECK(gz_tree_solo_cut(&T2, &IM2, &at) == GZ_CHK_C1_IMPORT_DIFFERS);
            bi.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
            IM2 = IMPORT;
            CHECK(gz_tree_solo_prefix_check(&bi, &TREE, &IM2, &at) == GZ_CHK_ARGUMENT);
            bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
        }
    }
}

/* ---------------------------------------------------------------- RS-5 */

static void rs5(void)
{
    gz_tree_build_in_t bi;
    gz_tree_proposal_t pr;
    uint8_t script[34], leaf[32], txid[32], sig[32];
    size_t n44, len;
    int32_t at;
    inputs(4, 100, NULL, 0, &bi);
    CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(gz_tree_payouts(&TREE, E_SOLO, 100, &PAY) == GZ_PAYOUT_OK);
    n44 = rec44_of(&PAY, REC44);
    CHECK(n44 > 0);
    CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
          == GZ_CHK_OK);
    /* a channel output 1 sat short or over, and one sat moved between two channels */
    T2 = TREE; set_amount(&T2, 1, 0, 100252);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SOLO_AMOUNT && at == 1);
    CHECK(gz_tree_reason(GZ_CHK_C8_SOLO_AMOUNT) == GZ_REASON_CONDITIONS);
    T2 = TREE; set_amount(&T2, 1, 0, 100254);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SOLO_AMOUNT && at == 1);
    T2 = TREE; set_amount(&T2, 2, 1, 100252); set_amount(&T2, 2, 0, 100254);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SOLO_AMOUNT && at == 2);
    /* the fee: an anchor of 239 */
    T2 = TREE; set_amount(&T2, 2, 2, 239);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == 2);
    /* a node output 1 sat over (its child then names another txid: the amount is caught first) */
    T2 = TREE; set_amount(&T2, 0, 1, 200747);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SOLO_AMOUNT && at == 0);
    /* a spare output in a channel's place: the spare's CSV leaf */
    gz_tree_csv_leaf(144, HOST, leaf);
    member_script(0, leaf, script);
    T2 = TREE; set_script(&T2, 1, 0, script);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_LEAF_KIND && at == 1);
    /* any other script path on a channel: the timeout leaf */
    gz_tree_timeout_leaf(E_SOLO, HOST, leaf);
    member_script(1, leaf, script);
    T2 = TREE; set_script(&T2, 1, 1, script);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == 1);
    CHECK(gz_tree_reason(GZ_CHK_C8_SCRIPT_PATH) == GZ_REASON_CONDITIONS);
    /* a channel paid to the wrong member's key */
    member_script(1, NULL, script);
    T2 = TREE; set_script(&T2, 1, 0, script);
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == 1);
    /* another nSequence (the import's own), or another output of the parent spent */
    T2 = TREE; T2.node[1].tx[42] = 0xfe; T2.node[1].tx[43] = 0xff; T2.node[1].tx[44] = 0xff; T2.node[1].tx[45] = 0xff;
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == 1);
    T2 = TREE; T2.node[1].tx[37] = 1;
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == 1);
    /* a leaf kickoff: a fourth transaction spending m1's channel */
    T2 = TREE;
    T2.node[3] = T2.node[1];
    memcpy(T2.node[3].tx + 5, T2.node[1].txid, 32);
    T2.node[3].tx[37] = 0; T2.node[3].tx[38] = 0; T2.node[3].tx[39] = 0; T2.node[3].tx[40] = 0;
    gz_tx_txid(T2.node[3].tx, T2.node[3].tx_len, T2.node[3].txid);
    T2.n_nodes = 4;
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_LEAF_KIND && at == 3);
    CHECK(gz_tree_reason(GZ_CHK_C8_LEAF_KIND) == GZ_REASON_CONDITIONS);
    /* a missing node */
    T2 = TREE; T2.n_nodes = 2;
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH);
    /* the wrong funding */
    bi.funding_amount++;
    CHECK(gz_tree_solo_tree_check(&TREE, &bi, &CR, &at) == GZ_CHK_C8_SOLO_AMOUNT);
    bi.funding_amount--;
    /* a timeout or script path on what a node spends */
    T2 = TREE; T2.node[1].has_merkle = 1;
    CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == 1);
    /* the records: a leaf-pair build input */
    bi.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
    CHECK(gz_tree_solo_tree_check(&TREE, &bi, &CR, &at) == GZ_CHK_C8_TREE_FORM);
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;

    /* a missing channel payout (the last); one out of order; one more */
    P2 = PAY; P2.n--;
    CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_PAYOUT_PATH);
    CHECK(gz_tree_reason(GZ_CHK_C2_PAYOUT_PATH) == GZ_REASON_UNSAFE);
    P2 = PAY; { gz_payout_t x = P2.p[3]; P2.p[3] = P2.p[4]; P2.p[4] = x; }
    CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_PAYOUT_PATH && at == 3);
    P2 = PAY; P2.p[P2.n] = P2.p[P2.n - 1]; P2.n++;
    CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_PAYOUT_DIFFERS);
    /* each payout bound to the members under its output (RS-5; rev320a H1): every member's c is the same, so
     * only the members and the key tell these apart from the rebuild */
    {
        const gz_payout_t *t0 = payout_on(&PAY, GZ_PAYOUT_TREE, 0, 0), *c1 = payout_on(&PAY, GZ_PAYOUT_CHANNEL, 1, 0),
                          *c2 = payout_on(&PAY, GZ_PAYOUT_CHANNEL, 1, 1);
        int32_t it0, ic1, ic2;
        CHECK(t0 && c1 && c2 && t0->first == 0 && t0->count == 2 && c1->first == 0 && c2->first == 1);
        if (!t0 || !c1 || !c2) abort();
        it0 = (int32_t)(t0 - PAY.p); ic1 = (int32_t)(c1 - PAY.p); ic2 = (int32_t)(c2 - PAY.p);
        /* m1's and m2's channel payouts with their members swapped */
        P2 = PAY; P2.p[ic1].first = 1; P2.p[ic2].first = 0;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == ic1);
        /* ... and with their keys swapped too */
        memcpy(P2.p[ic1].internal, TREE.chan_internal[1], 32); memcpy(P2.p[ic2].internal, TREE.chan_internal[0], 32);
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == ic1);
        /* m1's channel payout paying m3 (m1 and the host would sign it; at E m1's c goes to m3) */
        P2 = PAY; P2.p[ic1].first = 2;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == ic1);
        /* m1's channel payout under m3's channel key, or paying m1 and m2 */
        P2 = PAY; memcpy(P2.p[ic1].internal, TREE.chan_internal[2], 32);
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == ic1);
        P2 = PAY; P2.p[ic1].count = 2;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == ic1);
        /* N:0's tree payout paying m3 and m4 instead of m1 and m2 */
        P2 = PAY; P2.p[it0].first = 2;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == it0);
        /* ... paying m1 only, under N.1's key, or with a script path */
        P2 = PAY; P2.p[it0].count = 1;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == it0);
        P2 = PAY; memcpy(P2.p[it0].internal, TREE.node[2].internal, 32);
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == it0);
        P2 = PAY; P2.p[it0].has_merkle = 1;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == it0);
        /* the distribution under another key */
        P2 = PAY; memcpy(P2.p[0].internal, TREE.node[1].internal, 32);
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH);
        /* m1's channel payout paying m3 under m3's own channel key (rev320a RM1): m3's channel is also output 0, of
         * N:2, so only the node the channel sits on tells it apart */
        CHECK(TREE.chan_vout[2] == c1->vout && TREE.leaf_state[2] != (uint16_t)c1->node);
        P2 = PAY; P2.p[ic1].first = 2; memcpy(P2.p[ic1].internal, TREE.chan_internal[2], 32);
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_PATH && at == ic1);
    }
    /* a tree that is not the rebuild (rev320a L2): m4's channel output marked an anchor and its payout left out;
     * the payouts then cover every other output, but one member has no channel payout */
    T2 = TREE; T2.node[2].out_kind[1] = GZ_OUT_ANCHOR;
    P2 = PAY; P2.n--;
    CHECK(P2.p[P2.n].kind == GZ_PAYOUT_CHANNEL && P2.p[P2.n].first == 3);
    CHECK(gz_tree_solo_payout_check(&T2, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_PAYOUT_PATH);
    /* a channel payout a sat short; a tree payout taking a sat from its fee */
    P2 = PAY;
    {
        gz_payout_t *cp = (gz_payout_t *)payout_on(&P2, GZ_PAYOUT_CHANNEL, 1, 0);
        CHECK(cp != NULL);
        if (cp) cp->share -= 1;
    }
    CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, REC44, n44, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_CAPACITY);
    /* a skewed distribution (rev320a RM2): exit.md 3.1a gives each member c plus the equal share, the remainder to
     * the first (SOLO-P: 100,380, 100,379 x 3). A share of 0 sends the whole surplus to m0 (100,758, the others
     * 100,253), refused with or without a record 44 rebuilt from the same bytes; so is one sat less of share */
    P2 = PAY;
    CHECK(gz_payout_amount(&P2, &P2.p[0], 0) == 100380 && gz_payout_amount(&P2, &P2.p[0], 1) == 100379
          && gz_payout_amount(&P2, &P2.p[0], 3) == 100379);
    P2.p[0].share = 0;
    CHECK(gz_payout_amount(&P2, &P2.p[0], 0) == 100758 && gz_payout_amount(&P2, &P2.p[0], 1) == 100253
          && gz_payout_amount(&P2, &P2.p[0], 3) == 100253);
    CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_PAYOUT_DIFFERS && at == 0);
    {
        static uint8_t r44[GZ_PAYOUT_TX_MAX];
        size_t nk = rec44_of(&P2, r44);
        CHECK(nk > 0);
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, r44, nk, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_DIFFERS && at == 0);
    }
    P2 = PAY; P2.p[0].share -= 1;
    CHECK(gz_payout_amount(&P2, &P2.p[0], 0) == 100383 && gz_payout_amount(&P2, &P2.p[0], 1) == 100378);
    CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, &at)
          == GZ_CHK_C2_PAYOUT_DIFFERS && at == 0);
    /* amounts whose sum wraps 2^64 back to the spent amount less the fee: the distribution on a funding one sat
     * short of the capacities, fee and anchor (its share then wraps too), and N:0's tree payout with 2^63 more share */
    P2 = PAY;
    {
        uint64_t caps = 0, f4 = gz_tree_fee(P2.tree_feerate, 4);
        gz_payout_t *tp;
        uint32_t m;
        for (m = 0; m < 4; m++) caps += P2.capacity[m];
        P2.p[0].spent_amount = caps + f4 + GZ_TREE_ANCHOR_SAT - 1;
        /* with the rebuild's share, m0's wrapped remainder pays it less than c: refused as a short funding first */
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_DIFFERS && at == 0);
        P2.p[0].share = UINT64_MAX / 4;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_DIFFERS && at == 0);
        P2 = PAY;
        tp = (gz_payout_t *)payout_on(&P2, GZ_PAYOUT_TREE, 0, 0);
        CHECK(tp != NULL && tp->count == 2);
        if (!tp) abort();
        tp->share += 1ull << 63;
        CHECK(gz_tree_solo_payout_check(&TREE, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, &at)
              == GZ_CHK_C2_PAYOUT_DIFFERS && at == (int32_t)(tp - P2.p));
    }
    /* a payout paying the host: record 44 with the host's key in member 2's place, or one more output */
    {
        uint8_t host_spk[34], internal[32];
        size_t o2 = 4 + (9 + 34);                       /* member 2's output */
        host_spk[0] = 0x51; host_spk[1] = 0x20;
        if (!CR.agg_tweak(CR.ctx, HOST, NULL, 0, NULL, internal, host_spk + 2)) abort();
        memcpy(BUF, REC44, n44);
        memcpy(BUF + o2 + 9, host_spk, 34);
        CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, BUF, n44, REC44 + 0, 0, &at)
              == GZ_CHK_ARGUMENT);                       /* the work buffer too small */
        {
            static uint8_t r44[GZ_PAYOUT_TX_MAX];
            memcpy(r44, BUF, n44);
            CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, r44, n44, BUF, sizeof BUF, &at)
                  == GZ_CHK_C2_HOST_OUTPUT);
            /* one more output after the anchor */
            memcpy(r44, REC44, n44);
            memcpy(r44 + n44, REC44 + 4, 9 + 34);
            r44[n44 + 8] = 34;
            memcpy(r44 + n44 + 9, host_spk, 34);
            CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, r44, n44 + 43, BUF, sizeof BUF,
                                            &at) == GZ_CHK_C2_HOST_OUTPUT);
            /* the amounts moved between members */
            memcpy(r44, REC44, n44);
            r44[4 + 7] ^= 1;
            CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, r44, n44, BUF, sizeof BUF, &at)
                  == GZ_CHK_C2_PAYOUT_DIFFERS);
            /* another lock time */
            memcpy(r44, REC44, n44);
            r44[3] ^= 1;
            CHECK(gz_tree_solo_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PAYS, r44, n44, BUF, sizeof BUF, &at)
                  == GZ_CHK_C2_PAYOUT_DIFFERS);
        }
        CHECK(gz_tree_reason(GZ_CHK_C2_HOST_OUTPUT) == GZ_REASON_UNSAFE);
    }
    /* each payout's bytes still match the tree's outputs */
    CHECK(gz_payout_tx(&PAY, &PAY.p[1], (const uint8_t(*)[34])PAYS, BUF, sizeof BUF, &len, txid, sig) == GZ_PAYOUT_OK);

    /* the records: 54 = 1, no 52, no 56, the lstock delay 144, no hashes */
    memset(&pr, 0, sizeof pr);
    pr.has_leaf_form = 1; pr.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    pr.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_OK);
    pr.has_spare_rule = 1; pr.spare_rule = 0;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_TREE_FORM);
    pr.spare_rule = 1;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_TREE_FORM);
    pr.has_spare_rule = 0;
    {
        static const uint8_t kinds[2] = {0, 0};
        pr.has_slot_kinds = 1; pr.slot_kinds = kinds; pr.n_slot_kinds = 2;
        CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_TREE_FORM);
        pr.has_slot_kinds = 0; pr.slot_kinds = NULL; pr.n_slot_kinds = 0;
    }
    CHECK(gz_tree_reason(GZ_CHK_C8_TREE_FORM) == GZ_REASON_CONDITIONS);
    pr.leaf_form = 0;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_TREE_FORM);
    pr.leaf_form = 2;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_TREE_FORM);
    pr.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    pr.has_leaf_form = 0;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_TREE_FORM);
    pr.has_leaf_form = 1;
    pr.lstock_delay = 145;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_LSTOCK_DELAY);
    pr.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    pr.n_lstock_hashes = 1;
    CHECK(gz_tree_solo_records(&pr) == GZ_CHK_C8_HASHES);
    CHECK(gz_tree_solo_records(NULL) == GZ_CHK_ARGUMENT);
}

/* ---------------------------------------------------------- end height */

/* safety-rule.md 3a's solo end-height row: record 24's solo bounds (messages.md 7.2), with SOLO-D's lower bound
 * X = 28 / 34 / 40 / 46 at depth 1 to 4 (signet constants B 3, A 6, M 14), the upper bound with no spare delay,
 * and the host's placement of exit.md 4.4a accepted (rev320b M1) */
static void end_height(void)
{
    static const int64_t XS[4] = {28, 34, 40, 46};
    const uint32_t T = 250000, F = 36;
    gz_terms_outer_t o;
    gz_tree_conditions_t c;
    uint8_t D;
    memset(&o, 0, sizeof o);
    memset(&c, 0, sizeof c);
    o.lifetime_blocks = 144; o.winddown_blocks = 36;
    c.exit.B = 3; c.exit.A = 6; c.exit.M = 14; c.exit.M_host = 8;
    c.funding_deadline_blocks = F;
    for (D = 1; D <= 4; D++) {
        uint32_t X = (uint32_t)XS[D - 1], lo = T + X + 6, hi = T + F + 144 + 36 + X + 6;
        uint32_t wd = T + F + 144 + 36, place = wd + (3 - 1) + (D + 1u) * 6 + 8;
        CHECK(gz_tree_solo_end_height(lo, T, D, &o, &c) == GZ_CHK_C8_END_LOW);
        CHECK(gz_tree_solo_end_height(lo + 1, T, D, &o, &c) == GZ_CHK_OK);
        CHECK(gz_tree_solo_end_height(hi, T, D, &o, &c) == GZ_CHK_OK);
        CHECK(gz_tree_solo_end_height(hi + 1, T, D, &o, &c) == GZ_CHK_C8_END_HIGH);
        /* the host's placement (SOLO-D: E - E_wd >= (B - 1) + (D + 1) A + M_host), with the member's tip up to
         * M - M_host + 6 = 12 blocks behind the host's */
        CHECK(gz_tree_solo_end_height(place, T, D, &o, &c) == GZ_CHK_OK);
        CHECK(gz_tree_solo_end_height(place, T - 12, D, &o, &c) == GZ_CHK_OK);
        CHECK(gz_tree_solo_end_height(place, T - 13, D, &o, &c) == GZ_CHK_C8_END_HIGH);
        /* the leaf-pair bound differs at both ends: (D + 3) A and the spare delay are not the solo tree's */
        CHECK(gz_tree_d2_end_height(lo + 1, T, D, 144, &o, &c) == GZ_CHK_C8_END_LOW);
        CHECK(gz_tree_d2_end_height(hi + 1, T, D, 144, &o, &c) == GZ_CHK_OK);
    }
    /* the bound moves with the member's F; no counted tip is refused; no conditions */
    c.funding_deadline_blocks = F + 1;
    CHECK(gz_tree_solo_end_height(T + F + 180 + 34 + 7, T, 2, &o, &c) == GZ_CHK_OK);
    c.funding_deadline_blocks = F;
    CHECK(gz_tree_solo_end_height(T + 100, 0, 2, &o, &c) == GZ_CHK_C8_END_LOW);
    CHECK(gz_tree_solo_end_height(T + 100, T, 2, NULL, &c) == GZ_CHK_ARGUMENT);
    CHECK(gz_tree_solo_end_height(T + 100, T, 2, &o, NULL) == GZ_CHK_ARGUMENT);
    CHECK(gz_tree_reason(GZ_CHK_C8_END_LOW) == GZ_REASON_CONDITIONS && gz_tree_reason(GZ_CHK_C8_END_HIGH) == GZ_REASON_CONDITIONS);
}

/* ------------------------------------------------------------- profile */

static int solo_payouts_ok(void *ctx, const gz_tree_t *t)
{
    (void)ctx;
    if (gz_tree_payouts(t, E_SOLO, 100, &P2) != GZ_PAYOUT_OK) return 0;
    return gz_tree_solo_payout_check(t, &P2, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, NULL) == GZ_CHK_OK;
}

static int always_ok(void *ctx, const gz_tree_t *t) { (void)ctx; (void)t; return 1; }

/* `to` as `from` with only its first output and its anchor (107 bytes), spending (prev, vout) when prev is
 * given; first and count as given; its txid from the bytes. */
static void one_channel(const gz_tree_node_t *from, gz_tree_node_t *to, const uint8_t *prev, uint32_t vout, uint16_t first,
                        uint16_t count)
{
    gz_tree_node_t n = *from;
    size_t anchor_at = 47 + 43u * (from->n_out - 1u);
    if (from->tx[46] != from->n_out || from->tx_len != anchor_at + 13 + 4) abort();
    memcpy(n.tx, from->tx, 47 + 43);
    n.tx[46] = 2;
    memcpy(n.tx + 47 + 43, from->tx + anchor_at, 13);
    memset(n.tx + 47 + 43 + 13, 0, 4);
    n.tx_len = 47 + 43 + 13 + 4;
    if (prev) {
        memcpy(n.tx + 5, prev, 32);
        for (int b = 0; b < 4; b++) n.tx[37 + b] = (uint8_t)(vout >> (8 * b));
    }
    n.first = first;
    n.count = count;
    n.n_out = 2;
    gz_tx_txid(n.tx, n.tx_len, n.txid);
    *to = n;
}

/* Output j of node i's bytes swapped with output k (both 43 bytes); the txid again. */
static void swap_outputs(gz_tree_node_t *n, size_t j, size_t k)
{
    uint8_t tmp[43];
    memcpy(tmp, n->tx + 47 + 43 * j, 43);
    memcpy(n->tx + 47 + 43 * j, n->tx + 47 + 43 * k, 43);
    memcpy(n->tx + 47 + 43 * k, tmp, 43);
    gz_tx_txid(n->tx, n->tx_len, n->txid);
}

static void respend(gz_tree_node_t *n, const uint8_t prev[32], uint32_t vout)
{
    memcpy(n->tx + 5, prev, 32);
    for (int b = 0; b < 4; b++) n->tx[37 + b] = (uint8_t)(vout >> (8 * b));
    gz_tx_txid(n->tx, n->tx_len, n->txid);
}

static void profile(void)
{
    gz_tree_build_in_t bi;
    gz_tree_profile_in_t in;
    gz_tree_profile_t got;
    uint8_t script[34], leaf[32];
    inputs(4, 100, NULL, 0, &bi);
    CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
    memset(&in, 0, sizeof in);
    in.t = &TREE;
    in.participants = PARTS;
    in.n_participants = 5;
    in.funding_txid = bi.funding_txid;
    in.funding_vout = 0;
    in.end_height = E_SOLO;
    in.lstock_csv = 144;
    in.crypto = &CR;
    in.n_payouts = 7;
    in.design2_payouts = solo_payouts_ok;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_SOLO);
    /* SOLO credits nothing before the exit piece (solo-4) */
    CHECK(gz_tree_zb_decide(GZ_PROFILE_SOLO, 0, 1) == GZ_ZB_REFUSED);
    CHECK(gz_tree_zb_decide(GZ_PROFILE_SOLO, 1, 1) == GZ_ZB_GATE_FAILED);
    CHECK(gz_tree_zb_decide(GZ_PROFILE_SOLO, 0, 0) == GZ_ZB_OK);
    /* no payouts held or a verifier that fails: UNKNOWN */
    in.n_payouts = 0;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    in.n_payouts = 7;
    in.design2_payouts = NULL;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    in.design2_payouts = solo_payouts_ok;
    /* a channel with the spare's leaf, or the wrong member's key, or out of member order: UNKNOWN */
    gz_tree_csv_leaf(144, HOST, leaf);
    member_script(0, leaf, script);
    T2 = TREE; set_script(&T2, 1, 0, script);
    in.t = &T2;
    in.design2_payouts = always_ok;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    {
        uint8_t s0[34], s1[34];
        member_script(0, NULL, s0);
        member_script(1, NULL, s1);
        T2 = TREE; set_script(&T2, 1, 0, s1); set_script(&T2, 1, 1, s0);
        CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
        member_script(2, NULL, s0);
        T2 = TREE; set_script(&T2, 1, 0, s0);
        CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    }
    /* a one-member transaction under m1's channel (a leaf kickoff paying m1's key again): no solo tree */
    T2 = TREE;
    one_channel(&TREE.node[1], &T2.node[3], TREE.node[1].txid, 0, 0, 1);
    T2.n_nodes = 4;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    /* a node missing one of its members' channels (N.0 paying m1 only) */
    T2 = TREE;
    one_channel(&TREE.node[1], &T2.node[1], NULL, 0, 0, 2);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    /* the members out of order: the root's two outputs swapped, so (m3, m4) take output 0 and (m1, m2) output 1 */
    T2 = TREE;
    swap_outputs(&T2.node[0], 0, 1);
    respend(&T2.node[1], T2.node[0].txid, 1);
    respend(&T2.node[2], T2.node[0].txid, 0);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    /* the same swap undone is SOLO again (the edits themselves keep a valid tree) */
    swap_outputs(&T2.node[0], 0, 1);
    respend(&T2.node[1], T2.node[0].txid, 0);
    respend(&T2.node[2], T2.node[0].txid, 1);
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_SOLO);
    /* the root alone: a node with no tree under it is no solo tree */
    T2 = TREE; T2.n_nodes = 1;
    CHECK(gz_tree_profile(&in) == GZ_PROFILE_UNKNOWN);
    in.t = &TREE;
    in.design2_payouts = solo_payouts_ok;
    /* the profile against the records' row */
    got = gz_tree_profile(&in);
    CHECK(gz_tree_profile_form_agree(got, GZ_TREE_FORM_SOLO));
    CHECK(!gz_tree_profile_form_agree(got, GZ_TREE_FORM_D2_RULE1));
    CHECK(!gz_tree_profile_form_agree(got, GZ_TREE_FORM_D2_RULE0));
    CHECK(!gz_tree_profile_form_agree(got, GZ_TREE_FORM_INTERIM));
    CHECK(!gz_tree_profile_form_agree(got, GZ_TREE_FORM_NONE));
    CHECK(!gz_tree_profile_form_agree(GZ_PROFILE_DESIGN2, GZ_TREE_FORM_SOLO));
    CHECK(gz_tree_profile_form_agree(GZ_PROFILE_DESIGN2, GZ_TREE_FORM_D2_RULE1));
    CHECK(gz_tree_profile_form_agree(GZ_PROFILE_DESIGN2, GZ_TREE_FORM_D2_RULE0));
    CHECK(gz_tree_profile_form_agree(GZ_PROFILE_INTERIM, GZ_TREE_FORM_INTERIM));
    CHECK(!gz_tree_profile_form_agree(GZ_PROFILE_UNKNOWN, GZ_TREE_FORM_INTERIM));
    CHECK(!gz_tree_profile_form_agree(GZ_PROFILE_INTERIM, GZ_TREE_FORM_SOLO));
    /* a rule-1 tree of the same members is DESIGN2, never SOLO: its records cannot claim SOLO */
    {
        gz_terms_outer_t t;
        gz_tree_params_t p;
        gz_tree_build_in_t b1 = bi;
        t1_terms(&t);
        CHECK(gz_tree_params_rule(&t, 4, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &p) == GZ_TREE_P_OK);
        b1.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
        b1.spare_rule = GZ_TREE_SPARE_RULE_1;
        b1.capacity = p.capacity;
        b1.funding_amount = p.funding_amount;
        CHECK(gz_tree_build(&b1, &CR, &T2) == GZ_TREE_B_OK);
        in.t = &T2;
        in.design2_payouts = always_ok;
        got = gz_tree_profile(&in);
        CHECK(got == GZ_PROFILE_DESIGN2);
        CHECK(!gz_tree_profile_form_agree(got, GZ_TREE_FORM_SOLO));
        /* and the solo checks refuse it */
        CHECK(gz_tree_solo_tree_check(&T2, &bi, &CR, NULL) != GZ_CHK_OK);
        CHECK(gz_tree_solo_payout_check(&T2, &PAY, (const uint8_t(*)[34])PAYS, NULL, 0, BUF, sizeof BUF, NULL)
              == GZ_CHK_ARGUMENT);
    }
}

/* ------------------------------------------- CN-1a (solo-3; channel.md 2a) */

/* gz_tree_solo_channel refused: 0, and every output zeroed. */
static int channel_refused(const gz_tree_t *t, uint32_t m)
{
    uint8_t txid[32], zero[32];
    uint32_t vout = 7;
    uint64_t amount = 7;
    memset(txid, 0xaa, 32);
    memset(zero, 0, 32);
    return gz_tree_solo_channel(t, m, txid, &vout, &amount) == 0 && memcmp(txid, zero, 32) == 0 && vout == 0 &&
           amount == 0;
}

/* The channel's funding outpoint is (txid of the member's last tree
 * transaction, its channel output's index), its amount exactly c, read from
 * the held tree; and the funding script there is CN-2's KeyAgg(host, member). */
static void cn1a(void)
{
    gz_tree_build_in_t bi;
    uint8_t txid[32], script[34];
    uint32_t vout;
    uint64_t amount;
    /* T1-4 (SOLO-X): m1 (N.0, 0), m2 (N.0, 1), m3 (N.1, 0), m4 (N.1, 1) */
    inputs(4, 100, NULL, 0, &bi);
    CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
    for (uint32_t m = 0; m < 4; m++) {
        CHECK(gz_tree_solo_channel(&TREE, m, txid, &vout, &amount) == 1);
        CHECK(memcmp(txid, TREE.node[1 + m / 2].txid, 32) == 0 && vout == m % 2 && amount == 100253);
        member_script(m, NULL, script);
        CHECK(memcmp(TREE.node[1 + m / 2].out_script[vout], script, 34) == 0);
    }
    CHECK(txid_is(TREE.node[1].txid, "453e91d51887dbfcc0a4313aaf143c1e42a883941dba55ee234f17b52b9f5dfd"));
    CHECK(channel_refused(&TREE, 4));                       /* no fifth member */
    T2 = TREE;
    T2.n_members = 2;                                       /* m3's slots still filled, but past the tree's members */
    CHECK(channel_refused(&T2, 2) && gz_tree_solo_channel(&T2, 1, txid, &vout, &amount) == 1);
    CHECK(channel_refused(NULL, 0));
    CHECK(gz_tree_solo_channel(&TREE, 0, NULL, &vout, &amount) == 0);
    CHECK(gz_tree_solo_channel(&TREE, 0, txid, NULL, &amount) == 0);
    CHECK(gz_tree_solo_channel(&TREE, 0, txid, &vout, NULL) == 0);
    /* a leaf-pair tree has no channel output on a tree transaction */
    T2 = TREE;
    T2.leaf_form = GZ_TREE_LEAF_FORM_PAIR;
    CHECK(channel_refused(&T2, 0));
    /* a held tree whose recorded slot is not a channel output of its node, or is out of its range */
    T2 = TREE;
    T2.node[1].out_kind[1] = GZ_OUT_CHILD;
    CHECK(channel_refused(&T2, 1) && gz_tree_solo_channel(&T2, 0, txid, &vout, &amount) == 1);
    T2 = TREE;
    T2.chan_vout[3] = T2.node[2].n_out;
    CHECK(channel_refused(&T2, 3));
    T2 = TREE;
    T2.leaf_state[2] = T2.n_nodes;
    CHECK(channel_refused(&T2, 2));
    T2 = TREE;
    T2.leaf_state[2] = 1;                                   /* m3's channel named on N.0, which m3 does not sign */
    T2.chan_vout[2] = 0;
    CHECK(channel_refused(&T2, 2));
    T2 = TREE;
    T2.leaf_state[0] = 2;                                   /* m1's named on N.1, whose first member is m3 */
    T2.chan_vout[0] = 0;
    CHECK(channel_refused(&T2, 0));
    /* 3 members: member 1's channel is output 0 of the root itself */
    inputs(3, 100, NULL, 0, &bi);
    CHECK(gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK);
    CHECK(gz_tree_solo_channel(&TREE, 0, txid, &vout, &amount) == 1);
    CHECK(memcmp(txid, TREE.node[0].txid, 32) == 0 && vout == 0 && amount == PRM.capacity && amount == 100253);
    for (uint32_t m = 1; m < 3; m++) {
        CHECK(gz_tree_solo_channel(&TREE, m, txid, &vout, &amount) == 1);
        CHECK(memcmp(txid, TREE.node[TREE.leaf_state[m]].txid, 32) == 0 && TREE.leaf_state[m] != 0 && amount == 100253);
    }
}

int main(void)
{
    gz_tree_secp_crypto(test_ctx(), &CR);
    solo_x();
    amounts();
    floors();
    prefix();
    rs5();
    end_height();
    profile();
    cn1a();
    return check_done();
}

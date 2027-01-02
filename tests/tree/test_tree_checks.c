/* safety-rule.md C1 to C11 and H1, each refused at its exact boundary (one
 * below, at, one above wherever the rule is numeric), with the precise check
 * and the messages.md 7.9 reason. The scenario is a T1 lobby whose proposal
 * passes every check; each test changes one thing. */
#include "tree_test.h"
#include "gazpacho/tree_import.h"
#include "gazpacho/rules_ids.h"
#include "../../core/tree/internal.h"

#define GZ_V_REFUSED_BIT 2 /* explain.h GZ_V_REFUSED */
#define TIP 290000u
static const gz_exit_consts_t SIG = GZ_EXIT_SIGNET_INIT;
static const gz_terms_policy_t SLICE1 = {1};
#define MAXP 300
#define PIN_TREE_DIGEST "3c5302b30ce340eb97edd0029aa56e07bacc81b9c4f28a26ec163736e3397cbd"
#define PIN_ROUND_ID "56816d059a569223e59a859c9281c1bc9fbdb91d5d0cf3efda45a9799cebd9b1"

typedef struct {
    gz_terms_outer_t outer;
    uint8_t od[32];
    gz_terms_current_t cur;
    uint8_t cd[32];
    /* the same terms as stored bytes, signed by the host's key */
    uint8_t ob[GZ_TERMS_OUTER_MAX], cb[GZ_TERMS_CURRENT_MAX], osig[64], csig[64], pinned[33];
    size_t on, cn;
    int fund_second;            /* the funding output is the transaction's output 1 */
    gz_tree_participant_t parts[MAXP];
    uint8_t ftx[200];
    size_t ftx_len;
    uint64_t change;
    uint8_t change_script[34];
    gz_tree_proposal_t p;
    gz_tree_conditions_t cond;
    gz_tree_member_in_t in;
    uint8_t own_f[33], own_c[33];
    gz_tree_params_t prm;
    uint32_t n, me;
} scen_t;

static gz_tree_t TREE;
static gz_tree_import_t IMPORT;
static gz_tree_crypto_t CR;
static scen_t S;

static void key(const char *fmt, uint32_t i, uint8_t out[33])
{
    char label[64];
    snprintf(label, sizeof label, fmt, i);
    test_pub(label, out);
}

static void sign_label(const char *fmt, uint32_t i, const uint8_t msg[32], uint8_t sig[64])
{
    char label[64];
    snprintf(label, sizeof label, fmt, i);
    test_sign(label, msg, sig);
}

static void bind(scen_t *s, uint32_t i, const char *ff, const char *cf)
{
    uint8_t h[32];
    tr_sha256_t t;
    tr_tagged_init(&t, "gazpacho/bind");
    tr_sha256_write(&t, s->od, 32);
    tr_sha256_write(&t, s->parts[i].factory_key, 33);
    tr_sha256_write(&t, s->parts[i].contribution_key, 33);
    tr_sha256_done(&t, h);
    (void)ff;                                  /* K1: the factory key signs no binding */
    sign_label(cf, i, h, s->parts[i].bind_by_contribution);
}

/* The host's funding transaction: one segwit input, the funding output, change. */
static void set_funding(scen_t *s, uint64_t amount_in_tx, const uint8_t script_in_tx[34])
{
    uint8_t *p = s->ftx, prev[32];
    size_t i = 0;
    tr_sha256((const uint8_t *)"gazpacho test funding input", 27, prev);
    tr_le32(p, 2); i = 4;
    p[i++] = 1;
    memcpy(p + i, prev, 32); i += 32;
    tr_le32(p + i, 0); i += 4;
    p[i++] = 0;
    tr_le32(p + i, 0xfffffffdu); i += 4;
    p[i++] = 2;
    if (s->fund_second) { tr_le64(p + i, s->change); i += 8; p[i++] = 34; memcpy(p + i, s->change_script, 34); i += 34; }
    tr_le64(p + i, amount_in_tx); i += 8;
    p[i++] = 34; memcpy(p + i, script_in_tx, 34); i += 34;
    if (!s->fund_second) { tr_le64(p + i, s->change); i += 8; p[i++] = 34; memcpy(p + i, s->change_script, 34); i += 34; }
    tr_le32(p + i, 0); i += 4;
    s->ftx_len = i;
    tr_sha256d(s->ftx, i, s->p.funding_txid);
    s->p.funding_tx = s->ftx;
    s->p.funding_tx_len = i;
}

static void aggregate_script(scen_t *s, uint8_t script[34])
{
    uint8_t keys[GZ_TREE_MAX_MEMBERS][33], internal[32], q[32];
    uint32_t i;
    for (i = 0; i < s->n; i++) memcpy(keys[i], s->parts[i + 1].factory_key, 33);
    if (!CR.agg_tweak(CR.ctx, s->parts[0].factory_key, (const uint8_t(*)[33])keys, s->n, NULL, internal, q)) abort();
    script[0] = 0x51; script[1] = 0x20; memcpy(script + 2, q, 32);
}

/* The stored records from the structs: encoded, digested, signed by the host. */
static void seal_terms(scen_t *s)
{
    s->on = gz_terms_encode_outer(&s->outer, s->ob, sizeof s->ob);
    if (!s->on) abort();
    gz_terms_outer_digest(s->ob, s->on, s->od);
    memcpy(s->cur.outer_digest, s->od, 32);
    s->cn = gz_terms_encode_current(&s->cur, s->cb, sizeof s->cb);
    if (!s->cn) abort();
    gz_terms_current_digest(s->cb, s->cn, s->cd);
    test_sign("host", s->od, s->osig);
    test_sign("host", s->cd, s->csig);
}

/* After a test changed S.outer or S.cur: new records, digests and signatures,
 * the proposal's terms digest and every binding (they name the outer digest). */
static void reseal(void)
{
    uint32_t i;
    seal_terms(&S);
    S.in.outer_rec_len = S.on; S.in.frozen_rec_len = S.cn;   /* a new table can change the length */
    memcpy(S.p.terms_digest, S.cd, 32);
    bind(&S, 0, "host factory", "host");
    for (i = 1; i <= S.n; i++) bind(&S, i, "member %u factory", "member %u contribution");
}

/* A proposal for n members in which this member is member `me` (1-based). */
static void scenario(uint32_t n, uint32_t me)
{
    scen_t *s = &S;
    uint32_t i;
    memset(s, 0, sizeof *s);
    s->n = n; s->me = me;
    t1_terms(&s->outer);
    t1_current(s->od, 1, 500, 1000, 1000, &s->cur);
    seal_terms(s);
    test_pub("host", s->pinned);
    key("host factory", 0, s->parts[0].factory_key);
    test_pub("host", s->parts[0].contribution_key);
    bind(s, 0, "host factory", "host");
    for (i = 1; i <= n; i++) {
        key("member %u factory", i, s->parts[i].factory_key);
        key("member %u contribution", i, s->parts[i].contribution_key);
        bind(s, i, "member %u factory", "member %u contribution");
    }
    memcpy(s->own_f, s->parts[me].factory_key, 33);
    memcpy(s->own_c, s->parts[me].contribution_key, 33);
    if (n >= 3 && n <= 16 && gz_tree_params(&s->outer, n, &s->prm) != GZ_TREE_P_OK) abort();
    s->change = 5000;
    key("change %u", 0, s->change_script);   /* any 34 bytes: a P2TR-like script */
    s->change_script[0] = 0x51; s->change_script[1] = 0x20;
    s->p.purpose = 1;
    s->p.terms_version = 1;
    memcpy(s->p.terms_digest, s->cd, 32);
    s->p.funding_vout = 0;
    s->p.funding_amount = s->prm.funding_amount;
    aggregate_script(s, s->p.funding_script);
    s->p.funding_script_len = 34;
    set_funding(s, s->p.funding_amount, s->p.funding_script);
    s->p.participants = s->parts;
    s->p.n_participants = n + 1;
    s->p.n_tiers = 1;
    s->p.end_height = TIP + 180;
    s->p.tree_anchors = 1;
    s->p.tree_feerate = s->prm.tree_feerate;
    s->p.lstock_delay = 144;
    s->p.fixed_levels = s->prm.D;
    s->p.k = 1;
    s->p.layer_step = 144;
    s->p.layer_states = 4;
    s->p.nonces_due_ms = 30000;
    s->p.sigs_due_ms = 30000;
    s->cond.min_own_channel_sat = 100000;
    s->cond.max_tree_feerate = 1000;
    s->cond.min_lstock_delay = 1;
    s->cond.max_lstock_delay = 1000;
    s->cond.min_members = 3;
    s->cond.max_members = 16;
    s->cond.exit = gz_exit_signet();
    s->cond.funding_deadline_blocks = 36;
    s->cond.end_window = 6;
    s->in.outer = &s->outer;
    s->in.outer_digest = s->od;
    s->in.frozen = &s->cur;
    s->in.frozen_digest = s->cd;
    s->in.outer_rec = s->ob; s->in.outer_rec_len = s->on; s->in.outer_sig = s->osig;
    s->in.frozen_rec = s->cb; s->in.frozen_rec_len = s->cn; s->in.frozen_sig = s->csig;
    s->in.host_pinned_key = s->pinned;
    s->in.policy = &SLICE1;
    s->in.ready_outer_digest = s->od;
    s->in.ready_version = 1;
    s->in.ready_current_digest = s->cd;
    s->in.own_factory_key = s->own_f;
    s->in.own_contribution_key = s->own_c;
    s->in.cond = &s->cond;
    s->in.tip = TIP;
    s->in.crypto = &CR;
    /* the tier: every node of the tree */
    {
        gz_tree_build_in_t bi;
        uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
        memset(&bi, 0, sizeof bi);
        for (i = 0; i < n; i++) memcpy(keys[i], s->parts[i + 1].factory_key, 33);
        bi.levels = s->prm.levels; bi.n_levels = s->prm.n_levels; bi.fixed_levels = s->prm.D; bi.n_members = n;
        bi.host_key = s->parts[0].factory_key; bi.member_keys = (const uint8_t(*)[33])keys;
        bi.end_height = s->p.end_height; bi.tree_feerate = s->p.tree_feerate; bi.lstock_csv = 144;
        bi.funding_amount = s->p.funding_amount;
        if (n >= 3 && n <= 16 && gz_tree_build(&bi, &CR, &TREE) == GZ_TREE_B_OK) s->p.tier_sizes[0] = TREE.n_nodes;
    }
}

static gz_tree_verdict_t run(void)
{
    gz_tree_verdict_t v;
    gz_tree_import_member_check(test_ctx(), &S.in, &S.p, &TREE, &IMPORT, &v);
    return v;
}

/* DG-2 (X1, row 474): the rule `r` of the tree range is recorded as run. */
static int ran_has(const gz_tree_verdict_t *v, uint16_t r)
{
    unsigned b;
    if (r < GZ_RULES_TREE_FIRST || r > GZ_RULES_TREE_LAST) return 0;
    b = (unsigned)(r - GZ_RULES_TREE_FIRST);
    return (v->ran_rules[b / 8] >> (b % 8)) & 1u;
}

/* The checks that ran are exactly the ones the registry registers for the
 * gate tree.checks under `profile`, rule by rule, and `ran` is their count. */
static int ran_exactly(const gz_tree_verdict_t *v, uint8_t profile)
{
    unsigned r;
    int all = 1;
    for (r = GZ_RULES_TREE_FIRST; r <= GZ_RULES_TREE_LAST; r++)
        if (ran_has(v, (uint16_t)r) != (gz_rule_gate_has(GZ_RULE_TREE_CHECKS, profile, (uint16_t)r) != 0)) {
            printf("rule %u: ran %d, registered for profile %u %d\n", r, ran_has(v, (uint16_t)r), profile,
                   gz_rule_gate_has(GZ_RULE_TREE_CHECKS, profile, (uint16_t)r));
            all = 0;                                                  /* every one named, not the first alone */
        }
    return all && v->ran_profile == profile && v->ran == gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, profile) && v->ran > 0;
}

/* The test builds' copy, a solo proposal signed (solo_switch): the checks that ran are the ones registered for design
 * 2 but the three rows about the spare, which a solo tree does not have (its dust, rule 1's amount, its payout), and
 * `ran` is their count. Each is named here: a row dropped from the solo check, or one of the three asked, fails. */
static int EXPECT_SOLO_RAN;
static int ran_solo(const gz_tree_verdict_t *v)
{
    unsigned r, n = 0;
    int all = 1;
    for (r = GZ_RULES_TREE_FIRST; r <= GZ_RULES_TREE_LAST; r++) {
        int spare = r == gz_rule_of_chk(GZ_CHK_C8_SPARE_DUST) || r == gz_rule_of_chk(GZ_CHK_C8_RULE1_AMOUNT)
                    || r == gz_rule_of_chk(GZ_CHK_C2_SPARE_PAYOUT);
        int reg = gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_TREE_PROFILE_D2, (uint16_t)r) != 0;
        /* a check the registry does not list for design 2 (the solo amount's own row) may run: it is not counted */
        if (reg && ran_has(v, (uint16_t)r) != !spare) {
            printf("solo: rule %u ran %d, a spare row %d\n", r, ran_has(v, (uint16_t)r), spare);
            all = 0;
        }
        n += reg && !spare;
    }
    return all && v->ran_profile == GZ_TREE_PROFILE_D2 && v->ran == n && n + 3 == gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, GZ_TREE_PROFILE_D2);
}

static int expect_at(gz_chk_t want, uint16_t reason, int line)
{
    gz_tree_verdict_t v = run();
    /* Kills dg2r-reason-ok (a pass's reason must be none). */
    int ok = v.check == want && v.reason == reason && gz_tree_reason(want) == reason;
    /* DG-2 (X1): the refusal names its own registry row, whose wire reason is
     * the one sent, and that check is recorded as run (but the two failures,
     * which are no checks); a pass names the gate, with exactly the checks
     * registered for the member's profile run (row 474). */
    if (want != GZ_CHK_OK) {
        uint16_t r = gz_rule_of_chk(v.check);
        ok = ok && r == gz_rule_of_chk(want) && r >= GZ_RULES_TREE_FIRST && r <= GZ_RULES_TREE_LAST && gz_rule_known(r)
             && gz_rule_wire_reason(r) == reason && (gz_rule_verdicts(r) & (1u << GZ_V_REFUSED_BIT)) != 0;
        if (want != GZ_CHK_CRYPTO && want != GZ_CHK_ARGUMENT) ok = ok && ran_has(&v, r);
        /* `ran` counts the profile's registered checks marked so far, and
         * only those: at most a pass's, and none before the profile is known
         * (an argument refused first). */
        if (v.ran_profile) {
            unsigned q, marked = 0;
            for (q = GZ_RULES_TREE_FIRST; q <= GZ_RULES_TREE_LAST; q++)
                marked += ran_has(&v, (uint16_t)q) && gz_rule_gate_has(GZ_RULE_TREE_CHECKS, v.ran_profile, (uint16_t)q);
            ok = ok && v.ran == marked && v.ran <= gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, v.ran_profile);
        } else
            ok = ok && v.ran == 0;
    } else
        ok = ok && (EXPECT_SOLO_RAN ? ran_solo(&v)
                                    : ran_exactly(&v, S.in.profile == GZ_TREE_PROFILE_D2 ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM));
    check_count++;
    if (!ok) {
        printf("FAIL line %d: want %s (%u), got %s (%u) at %d\n", line, gz_chk_name(want), reason, gz_chk_name(v.check),
               v.reason, (int)v.at);
        check_failures++;
    }
    return ok;
}
#define EXPECT(c, r) expect_at((c), (r), __LINE__)
#define OK() expect_at(GZ_CHK_OK, GZ_REASON_NONE, __LINE__)

static void refund(void) { set_funding(&S, S.p.funding_amount, S.p.funding_script); }

static void honest(void)
{
    uint32_t n, me;
    for (n = 3; n <= 8; n++)
        for (me = 1; me <= n; me++) {
            gz_tree_verdict_t v;
            scenario(n, me);
            v = run();
            CHECK(v.check == GZ_CHK_OK);
            /* the gate tree.checks: every one of its 59 INTERIM rows ran, and no other (DG-2, 5.1; row 474).
             * Kills dg2r-ran-bit, dg2r-count-short, dg2r-profile-flip, dg2r-ran-count-gone, dg2r-no-fee-floor,
             * dg2r-no-zb, dg2r-no-tree-form, dg2r-no-spare-rule, dg2r-payout-members-always, dg2r-no-end-window,
             * dg2r-no-c6 and dg2r-no-other-tree. */
            CHECK(v.ran == 59u && ran_exactly(&v, GZ_TREE_PROFILE_INTERIM));
            CHECK(v.own_member == me - 1 && v.own_depth == S.prm.depth[me - 1]);
            CHECK(v.leave_by == gz_exit_leave_by(TIP + 180, v.own_depth, v.own_depth + 3u, &SIG));
        }
}

static void c8a(void)
{
    scenario(4, 2);
    OK();
    S.p.purpose = 0; EXPECT(GZ_CHK_C8A_PURPOSE, 9);
    {   /* refused at the first check: two registered checks marked (C8a purpose and version).
         * Kills dg2r-count-any and dg2r-fail-no-count. */
        gz_tree_verdict_t v = run();
        CHECK(v.ran == 2u && v.ran_profile == GZ_TREE_PROFILE_INTERIM);
    }
    S.p.purpose = 2; EXPECT(GZ_CHK_C8A_PURPOSE, 9); S.p.purpose = 1;
    S.p.terms_version = 0; EXPECT(GZ_CHK_C8A_VERSION, 9); S.p.terms_version = 2; EXPECT(GZ_CHK_C8A_VERSION, 9); S.p.terms_version = 1;
    S.in.ready_version = 2; EXPECT(GZ_CHK_C8A_VERSION, 9); S.in.ready_version = 1;
    S.p.terms_digest[31] ^= 1; EXPECT(GZ_CHK_C8A_DIGEST, 9); S.p.terms_digest[31] ^= 1;
    {
        uint8_t other[32];
        memcpy(other, S.cd, 32); other[0] ^= 1;
        S.in.ready_current_digest = other; EXPECT(GZ_CHK_C8A_DIGEST, 9); S.in.ready_current_digest = S.cd;
        memcpy(other, S.od, 32); other[0] ^= 1;
        S.in.ready_outer_digest = other; EXPECT(GZ_CHK_C8A_READY_OUTER, 9); S.in.ready_outer_digest = S.od;
    }
    S.cur.outer_digest[5] ^= 1; EXPECT(GZ_CHK_C8A_READY_OUTER, 9); S.cur.outer_digest[5] ^= 1;
    OK();
}

static void c1_participants(void)
{
    scenario(4, 2);
    S.p.n_participants = 1; EXPECT(GZ_CHK_C1_PARTICIPANTS, 1);
    S.p.n_participants = GZ_TREE_MAX_MEMBERS + 2; EXPECT(GZ_CHK_C1_PARTICIPANTS, 1);
    S.p.n_participants = 5;
    S.parts[3].factory_key[0] = 4; EXPECT(GZ_CHK_C1_BAD_KEY, 1); S.parts[3].factory_key[0] ^= 4 ^ 2;
    if (!CR.point_valid(CR.ctx, S.parts[3].factory_key)) S.parts[3].factory_key[0] = 3;
    scenario(4, 2);
    memset(S.parts[4].contribution_key + 1, 0xff, 32); EXPECT(GZ_CHK_C1_BAD_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[3].factory_key, S.parts[1].factory_key, 33); EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[3].contribution_key, S.parts[1].contribution_key, 33); EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[3].contribution_key, S.parts[1].factory_key, 33); EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[1].contribution_key, S.parts[1].factory_key, 33); EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    /* P and -P are one BIP 340 key (review A, S1): another member's key with the other parity. */
    scenario(4, 2);
    memcpy(S.parts[3].factory_key, S.parts[1].factory_key, 33); S.parts[3].factory_key[0] ^= 1;
    CHECK(CR.point_valid(CR.ctx, S.parts[3].factory_key)); EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[3].contribution_key, S.parts[2].factory_key, 33); S.parts[3].contribution_key[0] ^= 1;
    EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[2].contribution_key, S.parts[2].factory_key, 33); S.parts[2].contribution_key[0] ^= 1;
    EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    scenario(4, 2);
    memcpy(S.parts[3].factory_key, S.parts[0].contribution_key, 33); EXPECT(GZ_CHK_C1_DUPLICATE_KEY, 1);
    /* the host's contribution key is its long-term key (signing-round.md 2) */
    scenario(4, 2);
    key("someone %u", 0, S.parts[0].contribution_key); EXPECT(GZ_CHK_C1_HOST_KEY, 1);
    /* bindings (messages.md 6.3): reason 5 */
    scenario(4, 2);
    S.parts[3].bind_by_contribution[10] ^= 1; EXPECT(GZ_CHK_BINDING, 5);
    scenario(4, 2);
    S.parts[0].bind_by_contribution[63] ^= 1; EXPECT(GZ_CHK_BINDING, 5);
    scenario(4, 2);
    memcpy(S.parts[2].bind_by_contribution, S.parts[1].bind_by_contribution, 64); EXPECT(GZ_CHK_BINDING, 5);
}

static void c7_c10(void)
{
    gz_tree_outpoint_t u[2];
    gz_tree_exposure_t x[2];
    gz_tree_verdict_t v;
    /* C7 fresh key (reason 12). */
    scenario(4, 2);
    S.in.own_factory_key = NULL; EXPECT(GZ_CHK_C7_NOT_MY_KEY, 12); S.in.own_factory_key = S.own_f;
    S.in.own_contribution_key = NULL; EXPECT(GZ_CHK_C7_NOT_MY_KEY, 12); S.in.own_contribution_key = S.own_c;
    key("member %u contribution", 3, S.own_c); EXPECT(GZ_CHK_C7_NOT_MY_KEY, 12);   /* my factory key, another's contribution */
    key("member %u contribution", 9, S.own_c); EXPECT(GZ_CHK_C7_NOT_MY_KEY, 12);   /* a key from another epoch */
    key("member %u contribution", 2, S.own_c); OK();
    key("host factory", 0, S.own_f); test_pub("host", S.own_c); EXPECT(GZ_CHK_C7_NOT_MY_KEY, 12);   /* never as the host */
    /* C10 (reason 6): the same outpoint is busy; another index of the same transaction is not. */
    scenario(4, 2);
    memcpy(u[0].txid, S.p.funding_txid, 32); u[0].vout = 1;
    S.in.unresolved = u; S.in.n_unresolved = 1; OK();
    u[0].vout = 0; EXPECT(GZ_CHK_C10_BUSY, 6);
    u[1] = u[0]; u[0].txid[0] ^= 1; S.in.n_unresolved = 2; EXPECT(GZ_CHK_C10_BUSY, 6);
    S.in.n_unresolved = 1; OK();
    S.in.n_unresolved = 0;
    /* C7, one tree per funding output (reason 11). */
    v = run();
    CHECK(v.check == GZ_CHK_OK);
    memcpy(x[0].funding.txid, S.p.funding_txid, 32); x[0].funding.vout = 0;
    memcpy(x[0].tree_digest, v.tree_digest, 32);
    S.in.exposures = x; S.in.n_exposures = 1; OK();               /* the same tree: allowed */
    x[0].tree_digest[3] ^= 1; EXPECT(GZ_CHK_C7_OTHER_TREE, 11);   /* another tree on this outpoint */
    x[0].funding.vout = 1; OK();                                   /* another outpoint */
    x[0].funding.vout = 0; x[1] = x[0]; memcpy(x[1].tree_digest, v.tree_digest, 32); x[0].funding.txid[0] ^= 1;
    S.in.n_exposures = 2; OK();
    x[0].funding.txid[0] ^= 1; EXPECT(GZ_CHK_C7_OTHER_TREE, 11);
}

static void c8_fixed(void)
{
    scenario(4, 2);
    S.p.placement = 1; EXPECT(GZ_CHK_C8_PLACEMENT, 9); S.p.placement = 0;
    S.p.tree_anchors = 0; EXPECT(GZ_CHK_C8_ANCHORS, 9); S.p.tree_anchors = 2; EXPECT(GZ_CHK_C8_ANCHORS, 9); S.p.tree_anchors = 1;
    S.p.k = 0; EXPECT(GZ_CHK_C8_K, 9); S.p.k = 2; EXPECT(GZ_CHK_C8_K, 9); S.p.k = 1;
    S.p.layer_step = 143; EXPECT(GZ_CHK_C8_LAYER_STEP, 9); S.p.layer_step = 145; EXPECT(GZ_CHK_C8_LAYER_STEP, 9); S.p.layer_step = 144;
    S.p.layer_states = 3; EXPECT(GZ_CHK_C8_LAYER_STATES, 9); S.p.layer_states = 5; EXPECT(GZ_CHK_C8_LAYER_STATES, 9); S.p.layer_states = 4;
    S.p.n_lstock_hashes = 1; EXPECT(GZ_CHK_C8_HASHES, 9); S.p.n_lstock_hashes = 0;
    S.p.has_distribution = 1; EXPECT(GZ_CHK_C8_DISTRIBUTION, 9); S.p.has_distribution = 0;
    /* messages.md 7.2 records 48 and 50: at most the terms' step timeout (60,000 in T1). */
    S.p.nonces_due_ms = 60000; OK();
    S.p.nonces_due_ms = 60001; EXPECT(GZ_CHK_C8_DEADLINES, 9); S.p.nonces_due_ms = 59999; OK();
    S.p.sigs_due_ms = 60000; OK();
    S.p.sigs_due_ms = 60001; EXPECT(GZ_CHK_C8_DEADLINES, 9); S.p.sigs_due_ms = 30000;
    OK();
}

static void c8_members(void)
{
    /* The terms: minimum 3, target 8. */
    scenario(2, 1); S.p.tier_sizes[0] = 0; EXPECT(GZ_CHK_C8_MEMBERS_TERMS, 9);
    scenario(3, 1); OK();
    scenario(8, 8); OK();
    scenario(9, 1); EXPECT(GZ_CHK_C8_MEMBERS_TERMS, 9);
    /* The member's own range. */
    scenario(3, 1); S.cond.min_members = 4; EXPECT(GZ_CHK_C8_MEMBERS_OWN, 9); S.cond.min_members = 3; OK();
    scenario(8, 1); S.cond.max_members = 7; EXPECT(GZ_CHK_C8_MEMBERS_OWN, 9); S.cond.max_members = 8; OK();
}

static void c8_lstock(void)
{
    scenario(4, 2);
    S.p.lstock_delay = 0; EXPECT(GZ_CHK_C8_LSTOCK_DELAY, 9);
    S.cond.min_lstock_delay = 0; EXPECT(GZ_CHK_C8_LSTOCK_DELAY, 9);   /* 0 even when the member allows it */
    S.cond.min_lstock_delay = 2; S.p.lstock_delay = 1; EXPECT(GZ_CHK_C8_LSTOCK_DELAY, 9);
    S.p.lstock_delay = 2; OK();
    S.p.lstock_delay = 1000; OK();
    S.p.lstock_delay = 1001; EXPECT(GZ_CHK_C8_LSTOCK_DELAY, 9);
    S.cond.max_lstock_delay = 70000;
    S.p.lstock_delay = 65535; OK();
    S.p.lstock_delay = 65536; EXPECT(GZ_CHK_C8_LSTOCK_DELAY, 9);
}

static void c8_shape_fee_funding(void)
{
    gz_tree_verdict_t v;
    scenario(4, 2);
    S.p.fixed_levels = S.prm.D - 1; EXPECT(GZ_CHK_C8_FIXED_LEVELS, 9);
    S.p.fixed_levels = S.prm.D + 1; EXPECT(GZ_CHK_C8_FIXED_LEVELS, 9);
    S.p.fixed_levels = S.prm.D; OK();
    CHECK(S.prm.tree_feerate == 100);
    S.p.tree_feerate = S.prm.tree_feerate - 1; EXPECT(GZ_CHK_C8_FEE_RULE, 9);
    S.p.tree_feerate = S.prm.tree_feerate + 1; EXPECT(GZ_CHK_C8_FEE_RULE, 9);
    S.p.tree_feerate = 0; EXPECT(GZ_CHK_C8_FEE_RULE, 9);
    S.p.tree_feerate = 1250; EXPECT(GZ_CHK_C8_FEE_RULE, 9);      /* no rate but the terms' own */
    S.p.tree_feerate = S.prm.tree_feerate;
    S.cond.max_tree_feerate = S.prm.tree_feerate - 1; EXPECT(GZ_CHK_C8_FEE_CEILING, 9);
    S.cond.max_tree_feerate = 1; EXPECT(GZ_CHK_C8_FEE_CEILING, 9);
    S.cond.max_tree_feerate = 0; OK();                              /* 0: no ceiling of the member's own */
    S.cond.max_tree_feerate = S.prm.tree_feerate; OK();
    S.p.funding_amount = S.prm.funding_amount - 1; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
    S.p.funding_amount = S.prm.funding_amount + 1; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
    S.p.funding_amount = S.prm.funding_amount; refund(); OK();
    /* No shape for n, and a shape whose split makes a multi-member leaf:
     * outer rules that would not have decoded are refused by the member's
     * re-check of the terms before anything is built from them (review B,
     * B1), with or without stored bytes that match them. */
    scenario(5, 2);
    S.outer.n_shapes = 1;
    v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.reason == 9 && v.at == GZ_TERMS_E_SHAPE_TARGET);
    reseal();
    v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.at == GZ_TERMS_E_SHAPE_TARGET);
    scenario(3, 2);
    S.outer.n_shapes = 1; S.outer.shapes[0].max_members = 16; S.outer.shapes[0].n_interior = 1;
    S.outer.shapes[0].interior[0] = 4;
    v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.at == GZ_TERMS_E_SHAPE_SPLIT);
    /* The member's own channel: at its minimum, and one above. */
    scenario(3, 1);
    v = run();
    CHECK(v.check == GZ_CHK_OK);
    S.cond.min_own_channel_sat = TREE.node[TREE.leaf_state[0]].out_amount[0];
    CHECK(S.cond.min_own_channel_sat == 200383);
    OK();
    S.cond.min_own_channel_sat++; EXPECT(GZ_CHK_C8_CHANNEL_OWN, 9);
    /* The import's minimum funding, from the terms (a lobby of exactly 4, at
     * T1's rate): channel_sat 638 builds (R = 7,915 against the import's
     * 7,910), 637 does not (R = 7,907). Terms that cannot be funded are
     * refused on receipt (review A, S3), and so by the member's re-check of
     * the terms before the build's own mirror of the import's minimum. */
    scenario(4, 2);
    S.outer.minimum = 4; S.outer.target = 4;
    S.outer.channel_sat = 638; S.cond.min_own_channel_sat = 546;
    reseal();
    CHECK(gz_tree_params(&S.outer, 4, &S.prm) == GZ_TREE_P_OK && S.prm.funding_amount == 7915);
    S.p.funding_amount = S.prm.funding_amount; refund();
    OK();
    S.outer.channel_sat = 637;
    reseal();
    CHECK(gz_tree_params(&S.outer, 4, &S.prm) == GZ_TREE_P_OK && S.prm.funding_amount == 7907);
    S.p.funding_amount = S.prm.funding_amount; refund();
    v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.reason == 9 && v.at == GZ_TERMS_E_UNFUNDABLE);
}

static void c8_heights(void)
{
    /* End height: tip + lifetime + wind-down = TIP + 180, within 6. */
    scenario(3, 1);
    S.p.end_height = 0; EXPECT(GZ_CHK_C8_END_ZERO, 9);
    S.p.end_height = TIP + 180 - 7; EXPECT(GZ_CHK_C8_END_WINDOW, 9);
    S.p.end_height = TIP + 180 - 6; OK();
    S.p.end_height = TIP + 180 + 6; OK();
    S.p.end_height = TIP + 180 + 7; EXPECT(GZ_CHK_C8_END_WINDOW, 9);
    S.p.end_height = TIP + 180;
    /* Exit time: member 1 of 3 is at depth 1, leave_by = TIP + 130, so the
     * latest funding deadline is TIP + 126 (exit.md 4.4's signing-time check). */
    S.cond.funding_deadline_blocks = 126; OK();
    S.cond.funding_deadline_blocks = 127; EXPECT(GZ_CHK_C8_EXIT_TIME, 9);
    S.cond.funding_deadline_blocks = 125; OK();
    /* member 2 of 3 is at depth 2: leave_by = TIP + 114, latest deadline TIP + 110. */
    scenario(3, 2);
    S.cond.funding_deadline_blocks = 110; OK();
    S.cond.funding_deadline_blocks = 111; EXPECT(GZ_CHK_C8_EXIT_TIME, 9);
    /* Heights only: E below 500,000,000 (review A, S2). expect = tip + 180. */
    scenario(3, 1);
    S.in.tip = 499999819u; S.p.end_height = 499999999u; OK();
    S.p.end_height = 500000000u; EXPECT(GZ_CHK_C8_END_LOCKTIME, 9);
    S.p.end_height = 500000005u; EXPECT(GZ_CHK_C8_END_LOCKTIME, 9);
    /* The same with a shorter life: E moves with the tip. */
    scenario(3, 2);
    S.outer.lifetime_blocks = 144 - 74; S.outer.winddown_blocks = 36;
    reseal();
    S.p.end_height = TIP + 106;      /* leave_by = TIP + 40 */
    S.cond.funding_deadline_blocks = 36; OK();
    S.p.end_height = TIP + 105;
    EXPECT(GZ_CHK_C8_EXIT_TIME, 9);
}

static void c1_funding(void)
{
    uint8_t other[34];
    scenario(4, 2);
    S.p.funding_tx_len -= 1; EXPECT(GZ_CHK_C1_FUNDING_TX, 1); S.p.funding_tx_len += 1;
    S.p.funding_tx = NULL; EXPECT(GZ_CHK_C1_FUNDING_TX, 1); S.p.funding_tx = S.ftx;
    S.ftx[S.ftx_len] = 0; S.p.funding_tx_len += 1; EXPECT(GZ_CHK_C1_FUNDING_TX, 1); S.p.funding_tx_len -= 1;   /* a byte left over */
    {   /* a count written in three bytes (fd 01 00): not canonical */
        static uint8_t nc[220];
        memcpy(nc, S.ftx, 4); nc[4] = 0xfd; nc[5] = 1; nc[6] = 0; memcpy(nc + 7, S.ftx + 5, S.ftx_len - 5);
        S.p.funding_tx = nc; S.p.funding_tx_len = S.ftx_len + 2; EXPECT(GZ_CHK_C1_FUNDING_TX, 1);
        S.p.funding_tx = S.ftx; S.p.funding_tx_len = S.ftx_len;
    }
    S.p.funding_txid[0] ^= 1; EXPECT(GZ_CHK_C1_FUNDING_TXID, 1); S.p.funding_txid[0] ^= 1;
    S.p.funding_vout = 2; EXPECT(GZ_CHK_C1_FUNDING_VOUT, 1);
    S.p.funding_vout = 1; EXPECT(GZ_CHK_C1_FUNDING_AMOUNT, 1);   /* the change output */
    S.p.funding_vout = 0; OK();
    set_funding(&S, S.p.funding_amount + 1, S.p.funding_script); EXPECT(GZ_CHK_C1_FUNDING_AMOUNT, 1);
    set_funding(&S, S.p.funding_amount - 1, S.p.funding_script); EXPECT(GZ_CHK_C1_FUNDING_AMOUNT, 1);
    refund(); OK();
    S.p.funding_script_len = 33; EXPECT(GZ_CHK_C1_FUNDING_SCRIPT_LEN, 1);
    S.p.funding_script_len = 35; EXPECT(GZ_CHK_C1_FUNDING_SCRIPT_LEN, 1);
    S.p.funding_script_len = 34;
    memcpy(other, S.p.funding_script, 34); other[33] ^= 1;
    set_funding(&S, S.p.funding_amount, other); EXPECT(GZ_CHK_C1_FUNDING_SCRIPT, 1);
    /* The right key under another prefix (review A, M09): a P2WSH 00 20 || Q, and 51 21 || Q. */
    scenario(4, 2);
    S.p.funding_script[0] = 0x00; refund(); EXPECT(GZ_CHK_C1_NOT_AGGREGATE, 1);
    scenario(4, 2);
    S.p.funding_script[1] = 0x21; refund(); EXPECT(GZ_CHK_C1_NOT_AGGREGATE, 1);
    scenario(4, 2);
    memcpy(other, S.p.funding_script, 34); other[33] ^= 1;
    /* Both the proposal and the transaction name a script that is not the aggregate. */
    memcpy(S.p.funding_script, other, 34); refund(); EXPECT(GZ_CHK_C1_NOT_AGGREGATE, 1);
    /* The aggregate in another order is another key. */
    scenario(4, 2);
    {
        gz_tree_participant_t t = S.parts[1];
        S.parts[1] = S.parts[2]; S.parts[2] = t;
        aggregate_script(&S, other);
        S.parts[2] = S.parts[1]; S.parts[1] = t;
        memcpy(S.p.funding_script, other, 34); refund(); EXPECT(GZ_CHK_C1_NOT_AGGREGATE, 1);
    }
    /* The funding output at index 1, through the real import (review B, B7):
     * the glue must hand the index on, or the import's root spends output 0
     * and the comparison refuses every such round. */
    scenario(4, 2);
    S.fund_second = 1; refund();
    S.p.funding_vout = 1; OK();
    S.p.funding_vout = 0; EXPECT(GZ_CHK_C1_FUNDING_AMOUNT, 1);   /* the change output */
    S.p.funding_vout = 2; EXPECT(GZ_CHK_C1_FUNDING_VOUT, 1);
    S.fund_second = 0;
    /* A scriptSig length past the end of the funding transaction (review B,
     * B7): 2^64 - 4, which read without its bound wraps the offset back over
     * the length's own last 4 bytes (read as the sequence) and parses the
     * rest as one output, the funding output. */
    {
        static uint8_t w[200];
        gz_tx_info_t info;
        size_t i;
        scenario(4, 2);
        tr_le32(w, 2); i = 4; w[i++] = 1;
        memcpy(w + i, S.ftx + 5, 36); i += 36;
        w[i++] = 0xff; tr_le64(w + i, 0xfffffffffffffffcull); i += 8;
        w[i++] = 1; tr_le64(w + i, S.p.funding_amount); i += 8;
        w[i++] = 34; memcpy(w + i, S.p.funding_script, 34); i += 34;
        tr_le32(w + i, 0); i += 4;
        CHECK(i == 98 && !gz_tx_parse(w, i, &info));
        tr_sha256d(w, i, S.p.funding_txid);
        S.p.funding_tx = w; S.p.funding_tx_len = i;
        EXPECT(GZ_CHK_C1_FUNDING_TX, 1);
        /* a length one byte past the end, in the shortest form */
        w[41] = 98 - 46 - 4 + 1; memmove(w + 42, w + 50, 48); i = 90;
        CHECK(!gz_tx_parse(w, i, &info));
        w[41] = 98 - 46 - 4 - 8; CHECK(!gz_tx_parse(w, i, &info));   /* and short of it: what follows is not an output list */
    }
}

/* An import that misbehaves on demand, and counts its calls. */
static int tamper, import_calls;
static int tampering_import(void *ctx, const gz_tree_build_in_t *in, gz_tree_import_t *out)
{
    uint32_t i;
    int ok = gz_tree_import_build(ctx, in, out) == GZ_TREE_I_OK;
    import_calls++;
    switch (tamper) {
    case 1: out->node[3].tx[10] ^= 1; break;
    case 2: out->n_nodes--; break;
    case 3: out->node[2].n_signers++; break;
    case 4: out->node[2].parent = 0; break;
    case 5: return 0;
    case 6: for (i = 0; i < out->n_nodes; i++) if (out->node[i].is_ps_leaf) { out->node[i].is_ps_leaf = 0; break; } break;
    case 7: out->node[0].is_ps_leaf = 1; break;
    case 8: out->node[1].parent_vout ^= 1; break;
    case 9: out->node[0].kind = GZ_NODE_LEAF_KICKOFF; break;
    case 10: out->node[0].tx[10] ^= 1; break;   /* the root: in the solo tree's prefix too */
    }
    return ok;
}

static gz_tree_verdict_t run_tampered(int how)
{
    gz_tree_verdict_t v;
    tamper = how;
    S.in.import_build = tampering_import;
    S.in.import_ctx = test_ctx();
    S.in.import_out = &IMPORT;
    gz_tree_member_check(&S.in, &S.p, &TREE, &v);
    tamper = 0;
    return v;
}

static void c1_import_leaves_tiers(void)
{
    gz_tree_verdict_t v;
    uint32_t first_leaf = 0;
    scenario(4, 2);
    OK();
    while (!IMPORT.node[first_leaf].is_ps_leaf) first_leaf++;
    v = run_tampered(0); CHECK(v.check == GZ_CHK_OK);
    /* The import's bytes, or what it says about a node, other than the rules': refused. */
    v = run_tampered(1); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.reason == 1 && v.at == 3);
    v = run_tampered(2); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.at == -1);
    v = run_tampered(3); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.at == 2);
    v = run_tampered(4); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.at == 2);
    v = run_tampered(8); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.at == 1);
    v = run_tampered(9); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.at == 0);
    v = run_tampered(5); CHECK(v.check == GZ_CHK_C1_IMPORT_FAILED && v.reason == 1);
    /* C8 leaf kind on the import's own labels. */
    v = run_tampered(6); CHECK(v.check == GZ_CHK_C8_LEAF_KIND && v.reason == 9 && v.at == (int32_t)first_leaf);
    v = run_tampered(7); CHECK(v.check == GZ_CHK_C8_LEAF_KIND && v.at == 0);
    /* The import never runs on a proposal the rules refuse: here a shape
     * whose split puts 3 members under a width of 4, which the pinned import
     * would build reading layers[-1] (signing-round.md 12; upstream #486).
     * The re-check of the terms refuses it first (review B, B1). */
    scenario(3, 2);
    S.outer.n_shapes = 1; S.outer.shapes[0].max_members = 16; S.outer.shapes[0].n_interior = 1;
    S.outer.shapes[0].interior[0] = 4;
    reseal();
    import_calls = 0;
    v = run_tampered(0); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.at == GZ_TERMS_E_SHAPE_SPLIT && import_calls == 0);
    scenario(4, 2);
    S.p.fixed_levels = 1;
    import_calls = 0;
    v = run_tampered(0); CHECK(v.check == GZ_CHK_C8_FIXED_LEVELS && import_calls == 0);
    scenario(4, 2);
    import_calls = 0;
    v = run_tampered(0); CHECK(v.check == GZ_CHK_OK && import_calls == 1);
    /* A missing import is an argument error, not a pass. */
    S.in.import_build = NULL;
    gz_tree_member_check(&S.in, &S.p, &TREE, &v); CHECK(v.check == GZ_CHK_ARGUMENT);
    S.in.import_build = tampering_import; S.in.import_out = NULL;
    gz_tree_member_check(&S.in, &S.p, &TREE, &v); CHECK(v.check == GZ_CHK_ARGUMENT);
    /* C6: one tier holding every tree transaction. */
    scenario(4, 2);
    S.p.n_tiers = 0; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.n_tiers = 2; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.n_tiers = 1;
    S.p.tier_sizes[0]--; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.tier_sizes[0] += 2; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.tier_sizes[0]--; OK();
}

/* A provider that fails on demand. */
static int fail_agg_after = -1, fail_valid;
static int f_point_valid(void *ctx, const uint8_t pub[33]) { return !fail_valid && CR.point_valid(ctx, pub); }
static int f_verify(void *ctx, const uint8_t m[32], const uint8_t pub[33], const uint8_t sig[64]) { return CR.verify(ctx, m, pub, sig); }
static int f_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n, const uint8_t *merkle, uint8_t in[32], uint8_t out[32])
{
    if (fail_agg_after == 0) return 0;
    if (fail_agg_after > 0) fail_agg_after--;
    return CR.agg_tweak(ctx, first, rest, n, merkle, in, out);
}

static void crypto_and_arguments(void)
{
    gz_tree_crypto_t bad = {0};
    gz_tree_verdict_t v;
    bad.ctx = CR.ctx; bad.point_valid = f_point_valid; bad.verify = f_verify; bad.agg_tweak = f_agg;
    scenario(4, 2);
    S.in.crypto = &bad;
    fail_agg_after = 0; EXPECT(GZ_CHK_CRYPTO, 1);      /* the funding aggregate */
    fail_agg_after = 1; EXPECT(GZ_CHK_CRYPTO, 1);      /* inside the rebuild */
    fail_agg_after = 5; EXPECT(GZ_CHK_CRYPTO, 1);
    fail_agg_after = -1; OK();
    /* A provider that refuses every point refuses the host key of the stored
     * terms first (terms.md 7 step 3, run again by the member check). */
    fail_valid = 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_HOST_KEY); fail_valid = 0;
    S.in.crypto = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.crypto = &CR;
    gz_tree_member_check(NULL, &S.p, &TREE, &v); CHECK(v.check == GZ_CHK_ARGUMENT);
    gz_tree_member_check(&S.in, NULL, &TREE, &v); CHECK(v.check == GZ_CHK_ARGUMENT);
    gz_tree_member_check(&S.in, &S.p, NULL, &v); CHECK(v.check == GZ_CHK_ARGUMENT);
    S.in.n_exposures = 1; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.n_exposures = 0;
    S.in.n_unresolved = 1; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.n_unresolved = 0;
    OK();
    /* Every check has a reason and a name. */
    {
        int c;
        for (c = GZ_CHK_OK; c <= GZ_CHK_ARGUMENT; c++) {
            uint16_t r = gz_tree_reason((gz_chk_t)c);
            CHECK(c == GZ_CHK_OK ? r == 0 : (r == 1 || r == 5 || r == 6 || r == 9 || r == 11 || r == 12 || r == 128 || r == 130));
            CHECK(strcmp(gz_chk_name((gz_chk_t)c), "unknown") != 0);
        }
    }
}

static void scenario_d2(uint32_t n, uint32_t me);

/* G43: the member check asks for its own computation of the payouts and obeys
 * it. The honest round again, one aggregation at a time given back wrong, or
 * not at all: in the cross-check's own the builder's payouts stay what they
 * were, so only that check can refuse, with its own rule and reason, and a
 * key it cannot aggregate is refused as such. Those are 15 calls in a row (4
 * members: the root, 2 halves, 4 members, 2 scripts of each leaf pair).
 * Every difference it can find: tests/tree/test_tree_crosscheck.c. */
static int agg_calls, wrong_agg_at = -1, dead_agg_at = -1;
static int w_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n, const uint8_t *merkle, uint8_t in[32], uint8_t out[32])
{
    int me = agg_calls++;
    if (me == dead_agg_at || !CR.agg_tweak(ctx, first, rest, n, merkle, in, out)) return 0;
    if (me == wrong_agg_at) out[31] ^= 1;
    return 1;
}

static void payout_cross_check(void)
{
    gz_tree_crypto_t lies = CR;
    gz_tree_verdict_t v;
    int total, k, first, refused;
    CHECK(gz_rule_of_chk(GZ_CHK_C2_PAYOUT_CROSS_CHECK) == GZ_RULE_TREE_C2_PAYOUT_CROSS_CHECK);
    lies.agg_tweak = w_agg;
    for (uint32_t me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        S.in.crypto = &lies;
        agg_calls = 0; OK();
        total = agg_calls;
        for (k = 0, first = -1, refused = 0; k < total; k++) {
            agg_calls = 0; wrong_agg_at = k;
            v = run();
            wrong_agg_at = -1;
            if (v.check != GZ_CHK_C2_PAYOUT_CROSS_CHECK) continue;
            if (first < 0) first = k;
            CHECK(k == first + refused);
            refused++;
            CHECK(v.reason == GZ_REASON_UNSAFE && v.at >= 0);
            agg_calls = 0; dead_agg_at = k; EXPECT(GZ_CHK_CRYPTO, 1); dead_agg_at = -1;
        }
        /* Kills xc-hook-gone, xc-hook-ignored, xc-hook-verdict. */
        CHECK(refused == 15);
        S.in.crypto = &CR; OK();
    }
}

/* The identity of a tree (messages.md 7.12) and of a round (7.1). */
static void identities(void)
{
    gz_tree_verdict_t v;
    uint8_t d1[32], d2[32], r1[32], r2[32], hr[32] = {7};
    scenario(4, 2);
    v = run();
    CHECK(v.check == GZ_CHK_OK);
    gz_tree_digest(&TREE, S.outer.chain, S.p.funding_txid, 0, S.p.funding_amount, S.parts, 5, d1);
    CHECK(memcmp(d1, v.tree_digest, 32) == 0);
    gz_tree_round_id(&TREE, S.outer.chain, S.outer.host_key, S.od, S.cd, S.p.funding_txid, 0, S.p.funding_amount, S.parts, 5, hr, r1);
    /* Pinned: the tree digest and round identifier of this 4-member T1
     * proposal (host_random = 07 then zeros). messages.md 7.1 and 7.12 have
     * no vectors yet; these are offered for them. */
    {
        char hx[65];
        tohex(d1, 32, hx); printf("tree digest (T1, 4 members) = %s\n", hx);
        CHECK(eqhex(d1, 32, PIN_TREE_DIGEST));
        tohex(r1, 32, hx); printf("round id    (T1, 4 members) = %s\n", hx);
        CHECK(eqhex(r1, 32, PIN_ROUND_ID));
    }
    hr[0] = 8;
    gz_tree_round_id(&TREE, S.outer.chain, S.outer.host_key, S.od, S.cd, S.p.funding_txid, 0, S.p.funding_amount, S.parts, 5, hr, r2);
    CHECK(memcmp(r1, r2, 32) != 0);                          /* a new attempt, a new identifier */
    /* Contribution keys are in the round identifier but not in the tree digest. */
    key("member %u contribution", 7, S.parts[3].contribution_key);
    gz_tree_digest(&TREE, S.outer.chain, S.p.funding_txid, 0, S.p.funding_amount, S.parts, 5, d2);
    CHECK(memcmp(d1, d2, 32) == 0);
    gz_tree_round_id(&TREE, S.outer.chain, S.outer.host_key, S.od, S.cd, S.p.funding_txid, 0, S.p.funding_amount, S.parts, 5, hr, r1);
    CHECK(memcmp(r1, r2, 32) != 0);
    /* Another member order is another tree. */
    scenario(4, 3);
    {
        gz_tree_participant_t t = S.parts[1];
        S.parts[1] = S.parts[2]; S.parts[2] = t;
        aggregate_script(&S, S.p.funding_script); refund();
        memcpy(S.own_f, S.parts[3].factory_key, 33); memcpy(S.own_c, S.parts[3].contribution_key, 33);
        /* bindings stay valid: they name the lobby and the pair, not the position */
        v = run();
        CHECK(v.check == GZ_CHK_OK);
        CHECK(memcmp(v.tree_digest, d1, 32) != 0);
    }
}

static void c4d_c10_c11_h1(void)
{
    gz_tree_c11_in_t c;
    gz_tree_conditions_t cond;
    uint8_t script[34], other[34], txid[32], op[36];
    uint8_t acked[4] = {1, 1, 1, 1}, signed_ok[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    const uint8_t *prev[1];
    size_t prev_len[1], at;
    gz_tree_h1_in_t h;
    static const uint8_t P2WPKH[22] = {0x00, 0x14, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
    static const uint8_t P2PKH[25] = {0x76, 0xa9, 0x14, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 0x88, 0xac};
    uint8_t v0_21[23], p2tr[34], p2a[4] = {0x51, 0x02, 0x4e, 0x73};

    scenario(4, 2);
    /* C4(d): an input of the funding transaction spent by another transaction. */
    memcpy(op, S.ftx + 5, 36);
    tr_sha256d(S.ftx, S.ftx_len, txid);
    {
        uint8_t spender[32] = {9};
        CHECK(gz_tree_c4d_dead(S.ftx, S.ftx_len, op, spender) == 1);
        CHECK(gz_tree_c4d_dead(S.ftx, S.ftx_len, op, txid) == 0);      /* the funding itself */
        op[35] ^= 1;
        CHECK(gz_tree_c4d_dead(S.ftx, S.ftx_len, op, spender) == 0);   /* not one of its inputs */
    }
    {   /* C4(d) with the spent input not the first (review B, B7). */
        static uint8_t t2[200];
        uint8_t spender[32] = {9}, op2[36];
        size_t i;
        memset(op2, 0x42, 32); tr_le32(op2 + 32, 7);
        tr_le32(t2, 2); i = 4; t2[i++] = 2;
        memcpy(t2 + i, S.ftx + 5, 36); i += 36; t2[i++] = 0; tr_le32(t2 + i, 0xfffffffdu); i += 4;
        memcpy(t2 + i, op2, 36); i += 36; t2[i++] = 0; tr_le32(t2 + i, 0xfffffffdu); i += 4;
        t2[i++] = 1; tr_le64(t2 + i, 1000); i += 8; t2[i++] = 34; memcpy(t2 + i, S.p.funding_script, 34); i += 34;
        tr_le32(t2 + i, 0); i += 4;
        CHECK(gz_tree_c4d_dead(t2, i, op2, spender) == 1);
        CHECK(gz_tree_c4d_dead(t2, i, S.ftx + 5, spender) == 1);
        op2[0] ^= 1;
        CHECK(gz_tree_c4d_dead(t2, i, op2, spender) == 0);
    }
    /* C11. */
    memset(&cond, 0, sizeof cond);
    cond.exit = gz_exit_signet();
    cond.funding_deadline_blocks = 36;
    memcpy(script, S.p.funding_script, 34);
    memcpy(other, script, 34); other[20] ^= 1;
    memset(&c, 0, sizeof c);
    c.cond = &cond; c.ack_tip = TIP; c.tip = TIP + 1; c.funding_amount = 802827; c.funding_script = script;
    c.end_height = TIP + 180; c.own_depth = 2; c.holds_whole_tree = 1;
    CHECK(gz_tree_c11(&c) == GZ_C11_WAIT);
    c.tip = TIP + 36; CHECK(gz_tree_c11(&c) == GZ_C11_WAIT);          /* at the deadline: still waiting */
    c.tip = TIP + 37; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);     /* one past it */
    c.seen = 1; c.seen_amount = 802827; c.seen_script = script; c.seen_script_len = 34;
    c.tip = TIP + 30; c.confirmations = 2; CHECK(gz_tree_c11(&c) == GZ_C11_WAIT);   /* B - 1 */
    c.confirmations = 3; c.buried_at = TIP + 30; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.buried_at = TIP + 36; c.tip = TIP + 36; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);          /* buried at the deadline */
    c.seen_amount = 802826; CHECK(gz_tree_c11(&c) == GZ_C11_MISMATCH);
    c.seen_amount = 802828; CHECK(gz_tree_c11(&c) == GZ_C11_MISMATCH);
    c.seen_amount = 802827; c.seen_script = other; CHECK(gz_tree_c11(&c) == GZ_C11_MISMATCH);
    c.seen_script = script; c.seen_script_len = 33; CHECK(gz_tree_c11(&c) == GZ_C11_MISMATCH);
    c.seen_script_len = 34;
    /* On time and live: still live with the tip long past leave_by (TIP + 114);
     * leaving is the exit engine's call from then on (review B, B3). */
    c.buried_at = TIP + 30; c.tip = TIP + 500; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    /* Buried late: live only with the whole tree and leave_by >= buried_at + 1,
     * judged at the burial, not at the tip (review B, B2). leave_by(d = 2) =
     * TIP + 114. Review B's T1 case: buried at TIP + 37, live at TIP + 113
     * and still live at TIP + 114 and later, for the same chain facts. */
    c.buried_at = TIP + 37; c.tip = TIP + 113; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.tip = TIP + 114; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.tip = TIP + 1000; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    /* The late branch's edge is at the burial: one block of being live left. */
    c.buried_at = TIP + 113; c.tip = TIP + 113; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.tip = TIP + 400; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.buried_at = TIP + 114; c.tip = TIP + 114; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    c.tip = TIP + 400; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    c.buried_at = TIP + 37; c.tip = TIP + 113; c.holds_whole_tree = 0; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    /* The on-time branch alone (M31): buried at the deadline without the late
     * branch's help is live; one block later it is not. */
    c.holds_whole_tree = 0; c.buried_at = TIP + 36; c.tip = TIP + 36; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.buried_at = TIP + 37; c.tip = TIP + 37; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    c.holds_whole_tree = 1;
    /* Review A's probe P1 (R1): leave_by(d = 2) = TIP + 114. The ack came at
     * TIP + 100, so the deadline is TIP + 136; funding buried at TIP + 130 is
     * on time, yet leave_by has passed: never live. The same check at the ack
     * (gz_tree_may_ack) refuses to ack. Its boundary: ack at TIP + 74 gives
     * deadline TIP + 110 and 114 >= 110 + 3 + 1. */
    c.ack_tip = TIP + 100; c.buried_at = TIP + 130; c.tip = TIP + 130; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    c.ack_tip = TIP + 74; c.buried_at = TIP + 100; c.tip = TIP + 100; CHECK(gz_tree_c11(&c) == GZ_C11_LIVE);
    c.ack_tip = TIP + 75; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    CHECK(gz_tree_may_ack(TIP + 180, 2, TIP + 74, &cond) == 1);
    CHECK(gz_tree_may_ack(TIP + 180, 2, TIP + 75, &cond) == 0);
    CHECK(gz_tree_may_ack(TIP + 180, 2, TIP + 100, &cond) == 0);
    CHECK(gz_tree_may_ack(TIP + 180, 1, TIP + 90, &cond) == 1);   /* d = 1: leave_by TIP + 130 */
    CHECK(gz_tree_may_ack(TIP + 180, 1, TIP + 91, &cond) == 0);
    CHECK(gz_tree_may_ack(TIP + 180, 1, TIP + 90, NULL) == 0);
    c.ack_tip = TIP;
    /* Not seen, with a stale confirmation count (M36): never live. */
    c.seen = 0; c.confirmations = 5; c.buried_at = TIP + 10; c.tip = TIP + 20; CHECK(gz_tree_c11(&c) == GZ_C11_WAIT);
    c.tip = TIP + 37; CHECK(gz_tree_c11(&c) == GZ_C11_ABANDONED);
    c.seen = 1;
    /* H1. */
    memset(v0_21, 0, sizeof v0_21); v0_21[1] = 21;
    memcpy(p2tr, script, 34);
    prev[0] = P2WPKH; prev_len[0] = 22;
    memset(&h, 0, sizeof h);
    h.n_members = 4; h.acked = acked; h.n_nodes = 8; h.signed_ok = signed_ok;
    h.proposed_tx = S.ftx; h.proposed_len = S.ftx_len; h.to_sign_tx = S.ftx; h.to_sign_len = S.ftx_len;
    h.prev_scripts = prev; h.prev_script_lens = prev_len; h.n_prev = 1;
    CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
    /* Nothing to fund is not "may fund" (review A, R2), and one spent script per input. */
    h.n_members = 0; CHECK(gz_tree_h1(&h, &at) == GZ_H1_EMPTY); h.n_members = 4;
    h.n_nodes = 0; CHECK(gz_tree_h1(&h, &at) == GZ_H1_EMPTY); h.n_nodes = 8;
    h.n_prev = 0; CHECK(gz_tree_h1(&h, &at) == GZ_H1_PREV_COUNT);
    h.n_prev = 2; CHECK(gz_tree_h1(&h, &at) == GZ_H1_PREV_COUNT);
    h.n_prev = 1; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
    acked[3] = 0; CHECK(gz_tree_h1(&h, &at) == GZ_H1_ACK_MISSING && at == 3); acked[3] = 1;
    acked[0] = 0; CHECK(gz_tree_h1(&h, &at) == GZ_H1_ACK_MISSING && at == 0); acked[0] = 1;
    signed_ok[7] = 0; CHECK(gz_tree_h1(&h, &at) == GZ_H1_UNSIGNED && at == 7); signed_ok[7] = 1;
    {
        static uint8_t other_tx[200];
        memcpy(other_tx, S.ftx, S.ftx_len);
        other_tx[S.ftx_len - 5] ^= 1;
        h.to_sign_tx = other_tx; CHECK(gz_tree_h1(&h, &at) == GZ_H1_TX_DIFFERS);
        h.to_sign_len = S.ftx_len - 1; h.to_sign_tx = S.ftx; CHECK(gz_tree_h1(&h, &at) == GZ_H1_TX_DIFFERS);
        h.to_sign_len = S.ftx_len;
        /* a scriptSig makes the txid malleable */
        memcpy(other_tx, S.ftx, S.ftx_len);
        memmove(other_tx + 42, other_tx + 41, S.ftx_len - 41);
        other_tx[41] = 1; other_tx[42] = 0x51;
        h.proposed_tx = other_tx; h.to_sign_tx = other_tx; h.proposed_len = h.to_sign_len = S.ftx_len + 1;
        CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
        h.proposed_tx = h.to_sign_tx = S.ftx; h.proposed_len = h.to_sign_len = S.ftx_len;
    }
    prev[0] = P2PKH; prev_len[0] = 25; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT && at == 0);
    prev[0] = v0_21; prev_len[0] = 23; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
    {
        uint8_t nop[34];
        memcpy(nop, p2tr, 34); nop[0] = 0x61;   /* OP_NOP is no witness version */
        prev[0] = nop; prev_len[0] = 34; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
        nop[0] = 0x60; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);   /* OP_16: version 16 */
        nop[0] = 0x50; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
    }
    {   /* The witness program's one push (review B, B7): a push byte other than
         * the program's length, both ways; programs of 2 to 40 bytes only. */
        uint8_t w[44];
        memset(w, 7, sizeof w);
        prev[0] = w;
        w[0] = 0x00; w[1] = 0x21; prev_len[0] = 22; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
        w[1] = 0x14; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
        w[0] = 0x51; w[1] = 0xff; prev_len[0] = 34; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
        w[1] = 0x1f; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
        w[1] = 0x20; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
        w[1] = 40; prev_len[0] = 42; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
        w[1] = 41; prev_len[0] = 43; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
        w[1] = 1; prev_len[0] = 3; CHECK(gz_tree_h1(&h, &at) == GZ_H1_NOT_SEGWIT);
    }
    prev[0] = p2tr; prev_len[0] = 34; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
    prev[0] = p2a; prev_len[0] = 4; CHECK(gz_tree_h1(&h, &at) == GZ_H1_OK);
    h.proposed_tx = h.to_sign_tx = (const uint8_t *)"x"; h.proposed_len = h.to_sign_len = 1;
    CHECK(gz_tree_h1(&h, &at) == GZ_H1_TX_INVALID);
    CHECK(gz_tree_h1(NULL, &at) == GZ_H1_ARGUMENT);
    /* C10 alone. */
    {
        gz_tree_outpoint_t f, u;
        memset(&f, 0, sizeof f); memset(&u, 0, sizeof u);
        CHECK(gz_tree_c10_busy(&f, &u, 1) == 1);
        u.vout = 1; CHECK(gz_tree_c10_busy(&f, &u, 1) == 0);
        CHECK(gz_tree_c10_busy(&f, NULL, 0) == 0);
    }
}

/* Review B, B1: the member check alone refuses terms that were only parsed,
 * never received. Each record is out of bounds in one way, encoded, signed by
 * the host and stored exactly as a member would store it, so only the
 * re-check of the bounds can refuse it; it is refused before any key is
 * parsed or any tree built. Then the stored bytes must give exactly the
 * structs and digests the rest of the check uses. */
static void terms_rechecked(void)
{
    static const struct { int which; gz_terms_err_t want; const char *what; } CASES[] = {
        {0, GZ_TERMS_E_CHAIN, "mainnet chain"},
        {1, GZ_TERMS_E_FEERATE, "tree_feerate 0"},
        {2, GZ_TERMS_E_LIFETIME, "lifetime 0"},
        {3, GZ_TERMS_E_WINDDOWN, "wind-down 60,000"},
        {4, GZ_TERMS_E_STEP_TIMEOUT, "step timeout 2^32 - 1 ms"},
        {5, GZ_TERMS_E_PROFILE, "profile 9, switches 0xff"},
        {6, GZ_TERMS_E_CHANNEL, "channel 10^16 sat"},
        {7, GZ_TERMS_E_RANGE, "a range of [9,000, 10]"},
    };
    gz_tree_verdict_t v;
    size_t k;
    for (k = 0; k < sizeof CASES / sizeof CASES[0]; k++) {
        gz_terms_outer_t parsed;
        scenario(4, 2);
        switch (CASES[k].which) {
        case 0: unhex("6fe28c0ab6f1b372c1a6a246ae63f74f931e8365e15a089c68d6190000000000", S.outer.chain, 32); break;
        case 1: S.outer.tree_feerate = 0; break;
        case 2: S.outer.lifetime_blocks = 0; S.outer.winddown_blocks = 180; break;
        case 3: S.outer.winddown_blocks = 60000; break;
        case 4: S.outer.step_timeout_ms = 0xffffffffu; S.outer.signing_budget_ms = 0xffffffffu; break;
        case 5: S.outer.profile = 9; S.outer.switches = 0xff; break;
        case 6: S.outer.channel_sat = 10000000000000000ull; break;
        case 7: S.outer.adj[2].min = 9000; S.outer.adj[2].max = 10; break;
        }
        reseal();
        /* what the member stored is exactly what parsing its bytes gives */
        CHECK(gz_terms_parse_outer(S.ob, S.on, &parsed) == GZ_TERMS_OK && gz_terms_outer_equal(&parsed, &S.outer));
        CHECK(gz_terms_check_outer(&parsed, &SLICE1) == CASES[k].want);
        v = run();
        CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.reason == 9 && v.at == (int32_t)CASES[k].want);
        if (v.check != GZ_CHK_C8A_TERMS_BOUNDS || v.at != (int32_t)CASES[k].want)
            printf("  %s: %s at %d\n", CASES[k].what, gz_chk_name(v.check), (int)v.at);
    }
    /* The frozen values (section 5): one out of its range, at its edge; a
     * missing value; a type the outer lacks; types out of order; version 0. */
    scenario(4, 2);
    S.cur.val[2].value = 99; reseal(); v = run();
    CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.reason == 9 && v.at == GZ_TERMS_E_ADJ_VALUE);
    S.cur.val[2].value = 100; reseal(); OK();
    S.cur.val[2].value = 2500; reseal(); OK();
    S.cur.val[2].value = 2501; reseal(); v = run(); CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.at == GZ_TERMS_E_ADJ_VALUE);
    scenario(4, 2);
    S.cur.n_values = 2; reseal(); v = run(); CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.at == GZ_TERMS_E_ADJ_SET);
    scenario(4, 2);
    S.cur.val[1].type = 65; reseal(); v = run(); CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.at == GZ_TERMS_E_ADJ_SET);
    scenario(4, 2);
    S.cur.val[0] = S.cur.val[1]; S.cur.val[1].type = 64; S.cur.val[1].value = 500;   /* 66 then 64 */
    v = run(); CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.at == GZ_TERMS_E_ADJ_SET);
    scenario(4, 2);
    S.cur.version = 0; S.p.terms_version = 0; S.in.ready_version = 0; reseal(); v = run();
    CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.at == GZ_TERMS_E_VERSION);
    scenario(4, 2);
    S.cur.version = 2; S.p.terms_version = 2; S.in.ready_version = 2; reseal(); OK();
    /* other valid terms with a record of another length (an alias): signed */
    scenario(4, 2);
    S.outer.alias_len = 4; memcpy(S.outer.alias, "T1 a", 4); reseal(); OK();
    /* A struct that is not what its stored bytes (and so its digest) decode
     * to: valid terms either way, but not the ones the bindings and the
     * member's ready named. */
    scenario(4, 2);
    S.outer.channel_sat = 100001; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_DIFFER && v.reason == 1);
    scenario(4, 2);
    S.outer.lobby_salt[0] ^= 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_DIFFER);
    scenario(4, 2);
    S.outer.n_unknown_odd = 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_DIFFER);
    scenario(4, 2);
    S.cur.val[0].value = 501; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_DIFFER);
    scenario(4, 2);
    {   /* stored bytes of another record (another salt), validly signed: not
         * the outer digest the bindings and the member's ready name. */
        static gz_terms_outer_t o2;
        static uint8_t b2[GZ_TERMS_OUTER_MAX];
        uint8_t d2[32], s2[64];
        size_t n2;
        o2 = S.outer; o2.lobby_salt[0] ^= 1;
        n2 = gz_terms_encode_outer(&o2, b2, sizeof b2);
        gz_terms_outer_digest(b2, n2, d2); test_sign("host", d2, s2);
        S.in.outer_rec = b2; S.in.outer_rec_len = n2; S.in.outer_sig = s2;
        v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.reason == 1 && v.at == GZ_TERMS_E_SCOPE);
        S.in.outer_rec = S.ob; S.in.outer_rec_len = S.on; S.in.outer_sig = S.osig;
        OK();
    }
    /* The stored records themselves: steps 1 to 6 again. */
    scenario(4, 2);
    S.osig[5] ^= 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_OUTER_SIG); S.osig[5] ^= 1;
    S.csig[5] ^= 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_CURRENT_SIG); S.csig[5] ^= 1;
    key("someone %u", 1, S.pinned); v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_PINNED_KEY);
    test_pub("host", S.pinned); OK();
    S.in.outer_rec_len--; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_TRUNCATED); S.in.outer_rec_len++;
    S.ob[S.on - 1] ^= 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_SCOPE); S.ob[S.on - 1] ^= 1;
    S.cb[S.cn - 1] ^= 1; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == GZ_TERMS_E_CURRENT_SIG); S.cb[S.cn - 1] ^= 1;
    {   /* another frozen record, validly signed, than the digest C8a checked */
        gz_terms_current_t c2 = S.cur;
        uint8_t b2[GZ_TERMS_CURRENT_MAX], d2[32], s2[64];
        size_t n2;
        c2.val[0].value = 501;
        n2 = gz_terms_encode_current(&c2, b2, sizeof b2);
        gz_terms_current_digest(b2, n2, d2); test_sign("host", d2, s2);
        S.in.frozen_rec = b2; S.in.frozen_rec_len = n2; S.in.frozen_sig = s2;
        v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_RECORD && v.at == -1);
        S.in.frozen_rec = S.cb; S.in.frozen_rec_len = S.cn; S.in.frozen_sig = S.csig;
    }
    OK();
    /* Missing records, signatures, key or policy: an argument error. */
    S.in.outer_rec = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.outer_rec = S.ob;
    S.in.frozen_sig = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.frozen_sig = S.csig;
    S.in.host_pinned_key = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.host_pinned_key = S.pinned;
    S.in.policy = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.policy = &SLICE1;
    OK();
    /* A struct counting past its arrays is refused, not read. */
    scenario(4, 2);
    S.outer.n_adj = 200; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.at == GZ_TERMS_E_RANGE);
    scenario(4, 2);
    S.outer.n_shapes = 251; v = run(); CHECK(v.check == GZ_CHK_C8A_TERMS_BOUNDS && v.at == GZ_TERMS_E_SHAPE_ENCODING);
    scenario(4, 2);
    S.cur.n_values = 200; v = run(); CHECK(v.check == GZ_CHK_C8A_FROZEN_VALUES && v.at == GZ_TERMS_E_ADJ_SET);
}

/* ------------------------------------------------ design 2 (C1 to C3) */

/* Built on tentative owner decisions (2026-12-07). DESIGN-2-BUILD.md 4.1
 * pieces C1 to C3: the same T1 lobby, signed by a member whose own profile
 * is D2. Its proposal carries a payout script per member (record 64) and
 * E placed as exit.md 4.4 does for the host (H6): the latest end of the
 * wind-down after a funding within F, + (B - 1) + S + (D + 3) A + M_host. */
static gz_payouts_t PAY;
static uint8_t PSCR[MAXP][34], OWN_SCRIPT[34];
static uint8_t TX[GZ_PAYOUT_TX_MAX];

static uint32_t d2_x(uint8_t D) { return (SIG.B - 1) + (D + 3u) * SIG.A + SIG.M; }
/* record 24's upper bound at the member's own constants (F = 36) */
static uint32_t d2_upper(uint8_t D)
{
    return TIP + 36 + S.outer.lifetime_blocks + S.outer.winddown_blocks + d2_x(D) + S.p.lstock_delay + 6;
}

static void payout_script(uint32_t i, uint8_t out[34])
{
    uint8_t pub[33];
    key("member %u payout", i, pub);
    out[0] = 0x51; out[1] = 0x20; memcpy(out + 2, pub + 1, 32);
}

static void scenario_d2(uint32_t n, uint32_t me)
{
    uint32_t i;
    scenario(n, me);
    if (n > 8) {   /* a larger lobby: binary to 256 members */
        S.outer.target = 256;
        S.outer.shapes[1].max_members = 256; S.outer.shapes[1].n_interior = 0;
        S.cond.max_members = 256;
        reseal();
    }
    /* B0-3: every new design-2 proposal is spare rule 1, record 52 = 1 (terms.md 4.2a) */
    if (gz_tree_params_rule(&S.outer, n, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &S.prm) != GZ_TREE_P_OK) abort();
    S.p.has_spare_rule = 1;
    S.p.spare_rule = GZ_TREE_SPARE_RULE_1;
    S.p.funding_amount = S.prm.funding_amount;
    S.p.fixed_levels = S.prm.D;
    S.p.tree_feerate = S.prm.tree_feerate;
    refund();
    for (i = 0; i < n; i++) payout_script(i + 1, PSCR[i]);
    S.p.payout_scripts = (const uint8_t(*)[34])PSCR;
    S.p.n_payout_scripts = n;
    S.p.end_height = d2_upper(S.prm.D) - (SIG.M - SIG.M_host) - 6;   /* the host's placement */
    S.in.profile = GZ_TREE_PROFILE_D2;
    memcpy(OWN_SCRIPT, PSCR[me - 1], 34);      /* the member's own copy, from its ready */
    S.in.own_payout_script = OWN_SCRIPT;
    S.in.payouts_out = &PAY;
    {   /* the tier: every node of the D2 tree */
        gz_tree_build_in_t bi;
        static uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
        static gz_tree_t T;
        if (n > GZ_TREE_MAX_MEMBERS) return;
        memset(&bi, 0, sizeof bi);
        for (i = 0; i < n; i++) memcpy(keys[i], S.parts[i + 1].factory_key, 33);
        bi.profile = GZ_TREE_PROFILE_D2;
        bi.levels = S.prm.levels; bi.n_levels = S.prm.n_levels; bi.fixed_levels = S.prm.D; bi.n_members = n;
        bi.host_key = S.parts[0].factory_key; bi.member_keys = (const uint8_t(*)[33])keys;
        bi.tree_feerate = S.p.tree_feerate; bi.lstock_csv = 144; bi.funding_amount = S.p.funding_amount;
        bi.spare_rule = S.prm.spare_rule; bi.capacity = S.prm.capacity;
        if (gz_tree_build(&bi, &CR, &T) == GZ_TREE_B_OK) {
            S.p.tier_sizes[0] = T.n_nodes;
            /* G1: and every payout, signed with the tree in the one tier */
            if (gz_tree_payouts(&T, S.p.end_height, S.p.tree_feerate, &PAY) == GZ_PAYOUT_OK) S.p.tier_sizes[0] += PAY.n;
        }
    }
}

/* The rebuild's inputs, as the member check sets them. */
static void d2_bi(gz_tree_build_in_t *bi, uint8_t keys[][33], uint8_t profile)
{
    uint32_t i;
    memset(bi, 0, sizeof *bi);
    for (i = 0; i < S.n; i++) memcpy(keys[i], S.parts[i + 1].factory_key, 33);
    bi->profile = profile;
    bi->levels = S.prm.levels; bi->n_levels = S.prm.n_levels; bi->fixed_levels = S.prm.D; bi->n_members = S.n;
    bi->host_key = S.parts[0].factory_key; bi->member_keys = (const uint8_t(*)[33])keys;
    bi->end_height = S.p.end_height; bi->tree_feerate = S.p.tree_feerate; bi->lstock_csv = S.p.lstock_delay;
    memcpy(bi->funding_txid, S.p.funding_txid, 32);
    bi->funding_vout = S.p.funding_vout;
    bi->funding_amount = S.p.funding_amount;
    /* the member's own reading of record 52: rule 1 under D2 (B0-3) */
    bi->spare_rule = profile == GZ_TREE_PROFILE_D2 ? S.prm.spare_rule : GZ_TREE_SPARE_RULE_0;
    bi->capacity = S.prm.capacity;
}

static const gz_payout_t *pay_on(uint8_t kind, int node, uint32_t vout)
{
    uint32_t k;
    for (k = 0; k < PAY.n; k++)
        if (PAY.p[k].kind == kind && PAY.p[k].node == node && (node < 0 || PAY.p[k].vout == vout)) return &PAY.p[k];
    return NULL;
}

/* What the member's payouts pay it, on its path, by kind. */
typedef struct { uint64_t dist, tree[GZ_TREE_MAX_DEPTH], channel, spare; uint32_t n_tree; } own_pay_t;
static own_pay_t own_pays(uint32_t own)
{
    own_pay_t r;
    int idx = TREE.leaf_state[own], up;
    memset(&r, 0, sizeof r);
    r.dist = gz_payout_amount(&PAY, pay_on(GZ_PAYOUT_DISTRIBUTION, -1, 0), own);
    r.channel = gz_payout_amount(&PAY, pay_on(GZ_PAYOUT_CHANNEL, idx, 0), own);
    r.spare = gz_payout_amount(&PAY, pay_on(GZ_PAYOUT_SPARE, idx, 1), own);
    {
        /* the leaf kickoff: the kickoff payout on its output into the leaf (B0-1),
         * that output less its fee and anchor, to the member alone */
        int st = idx, lk = TREE.node[idx].parent;
        const gz_payout_t *kp = pay_on(GZ_PAYOUT_TREE, lk, TREE.node[st].parent_vout);
        CHECK(kp && kp->count == 1 && kp->first == own &&
              gz_payout_amount(&PAY, kp, own) == TREE.node[lk].out_amount[TREE.node[st].parent_vout]
                                                 - gz_tree_fee(PAY.tree_feerate, 1) - gz_tree_anchor(PAY.tree_feerate));
        idx = lk;
    }
    for (up = TREE.node[idx].parent; up >= 0; idx = up, up = TREE.node[up].parent)
        r.tree[r.n_tree++] = gz_payout_amount(&PAY, pay_on(GZ_PAYOUT_TREE, up, TREE.node[idx].parent_vout), own);
    return r;
}

/* C1: the D2 branch of the path check (DESIGN-2-BUILD.md 4.1 C1; exit.md 3.3). */
static void d2_c1(void)
{
    gz_tree_build_in_t bi;
    static uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    static gz_tree_t T2;
    gz_tree_verdict_t v;
    uint32_t n, me, i, st, ko;
    int32_t at;
    uint8_t leaf[32];
    /* Every T1 lobby size, every position: accepted under D2, its tree has
     * no timeout anywhere and nSequence 1 on every input. */
    for (n = 3; n <= 8; n++)
        for (me = 1; me <= n; me++) {
            scenario_d2(n, me);
            v = run();
            CHECK(v.check == GZ_CHK_OK && v.own_member == me - 1);
            /* the gate tree.checks: every one of its 74 D2 rows ran, and no other (DG-2, 5.1; row 474).
             * Kills dg2r-distribution-always, dg2r-no-payouts-missing, dg2r-no-own-script, dg2r-no-end-low,
             * dg2r-no-close-answer, dg2r-no-reserve, dg2r-no-d2-c5, dg2r-no-script-path, dg2r-no-host-output,
             * dg2r-no-rule1 and dg2r-no-spare-payout. */
            CHECK(v.ran == 74u && ran_exactly(&v, GZ_TREE_PROFILE_D2));
            for (i = 0; i < TREE.n_nodes; i++)
                CHECK(TREE.node[i].cltv == 0 && !TREE.node[i].has_merkle && tr_rd_le32(TREE.node[i].tx + 42) == 1);
        }
    scenario_d2(4, 2);
    OK();
    d2_bi(&bi, keys, GZ_TREE_PROFILE_D2);
    CHECK(gz_tree_d2_tree_check(&TREE, &bi, &CR, &at) == GZ_CHK_OK && at == -1);
    st = TREE.leaf_state[1];
    ko = (uint32_t)TREE.node[st].parent;
    /* A tree with the INTERIM timeout leaf under D2: refused, reason 9, at
     * the first node whose spent output carries it (the root's child). The
     * rule switched off: the INTERIM tree is what an INTERIM member signs,
     * and there the leaf kickoff's output into the leaf transaction is the
     * host's alone from its timeout (its one leaf is the host's CLTV leaf). */
    d2_bi(&bi, keys, GZ_TREE_PROFILE_INTERIM);
    CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_OK);
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == 1);
    CHECK(gz_tree_reason(GZ_CHK_C8_SCRIPT_PATH) == 9);
    gz_tree_timeout_leaf(T2.node[st].cltv, bi.host_key, leaf);
    CHECK(T2.node[st].has_merkle && T2.node[st].cltv > 0 && tr_eq(T2.node[st].merkle, leaf, 32));
    d2_bi(&bi, keys, GZ_TREE_PROFILE_D2);
    /* Each row, one change at a time on the accepted tree. */
    T2 = TREE; T2.node[ko].cltv = 1;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == (int32_t)ko);
    T2 = TREE; T2.node[0].has_merkle = 1;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == 0);
    /* D2-13R: the leaf kickoff's output into the leaf transaction with a
     * script path (the host's CSV leaf as its tree), both ends consistent. */
    {
        uint8_t internal[32], q[32];
        gz_tree_csv_leaf(10, bi.host_key, leaf);
        CHECK(CR.agg_tweak(CR.ctx, bi.host_key, bi.member_keys + 1, 1, leaf, internal, q));
        T2 = TREE;
        memcpy(T2.node[st].spent_script + 2, q, 32);
        memcpy(T2.node[ko].out_script[0] + 2, q, 32);
        CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == (int32_t)st);
    }
    /* The spent output under another key (here member 3's leaf for member 2). */
    T2 = TREE; memcpy(T2.node[st].spent_script, TREE.node[TREE.leaf_state[2]].spent_script, 34);
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C8_SCRIPT_PATH && at == (int32_t)st);
    /* nSequence other than 1 in the bytes: reason 1 (an input the module does not know). */
    T2 = TREE; tr_le32(T2.node[st].tx + 42, 0xfffffffeu);
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == (int32_t)st);
    CHECK(gz_tree_reason(GZ_CHK_C5_UNKNOWN_PATH) == 1);
    T2 = TREE; tr_le32(T2.node[0].tx + 42, 0);
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == 0);
    /* The channel output not the leaf transaction's own script. */
    T2 = TREE; T2.node[st].out_script[0][33] ^= 1;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == (int32_t)st);
    /* The spare not exactly its CSV leaf: another delay, another key. */
    bi.lstock_csv = 145;
    CHECK(gz_tree_d2_tree_check(&TREE, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == (int32_t)TREE.leaf_state[0]);
    bi.lstock_csv = S.p.lstock_delay;
    T2 = TREE; T2.node[st].out_script[1][2] ^= 1;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == (int32_t)st);
    /* A child output that is not its spender's script; an unknown kind; a 241-sat anchor. */
    T2 = TREE; T2.node[0].out_script[0][5] ^= 1;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == 0);
    T2 = TREE; T2.node[st].out_kind[1] = GZ_OUT_KINDS;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == (int32_t)st);
    T2 = TREE; T2.node[ko].out_amount[1] = 241;
    CHECK(gz_tree_d2_tree_check(&T2, &bi, &CR, &at) == GZ_CHK_C5_UNKNOWN_PATH && at == (int32_t)ko);
    /* The member's own profile decides, never the proposal: an INTERIM
     * member refuses the D2 proposal's payouts (reason 9). */
    S.in.profile = GZ_TREE_PROFILE_INTERIM; EXPECT(GZ_CHK_C8_DISTRIBUTION, 9);
    S.in.profile = 3; EXPECT(GZ_CHK_ARGUMENT, 1);
    S.in.profile = GZ_TREE_PROFILE_D2; OK();
    S.in.payouts_out = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.payouts_out = &PAY;
    S.in.own_payout_script = NULL; EXPECT(GZ_CHK_ARGUMENT, 1); S.in.own_payout_script = OWN_SCRIPT;
    OK();
}

/* The import's distribution, misbehaving on demand. */
static int dist_tamper;
static int tampering_distribution(void *ctx, const gz_tree_build_in_t *in, const uint8_t (*scripts)[34], uint32_t E,
                                  uint8_t *tx, size_t cap, size_t *len, uint8_t sighash[32])
{
    int ok = gz_tree_import_distribution(ctx, in, scripts, E, tx, cap, len, sighash) == GZ_TREE_I_OK;
    switch (dist_tamper) {
    case 1: tx[*len - 1] ^= 1; break;           /* the lock time */
    case 2: sighash[0] ^= 1; break;
    case 3: (*len)--; break;
    case 4: return 0;
    }
    return ok;
}

static gz_tree_verdict_t run_dist_tampered(int how)
{
    gz_tree_verdict_t v;
    dist_tamper = how;
    S.in.import_build = tampering_import;
    S.in.import_distribution = tampering_distribution;
    S.in.import_ctx = test_ctx();
    S.in.import_out = &IMPORT;
    gz_tree_member_check(&S.in, &S.p, &TREE, &v);
    dist_tamper = 0;
    return v;
}

/* C2: the payouts (DESIGN-2-BUILD.md 4.1 C2; exit.md 3.3; messages.md 7.2
 * records 44 and 64). */
static void d2_c2(void)
{
    static uint8_t rec[GZ_PAYOUT_TX_MAX], keep[34];
    static gz_payouts_t P0;
    gz_tree_verdict_t v;
    own_pay_t r;
    uint32_t me, k, i;
    int32_t at;
    size_t len, rl;
    uint8_t txid[32], sh[32];
    /* T1-4 accepted under spare rule 1, its payouts to the satoshi
     * (terms.md T8; rule 0's DESIGN-2-BUILD.md 1.4 figures are the builder's,
     * test_tree_d2): funding 407,019, every channel 100,253 and spare 799;
     * the distribution 101,689 to member 1 and 101,688 to the others (fee
     * 26); the root's outputs' payouts 101,562 each; the depth-1 outputs'
     * 101,309; every channel payout exactly 100,000 and spare payout 546.
     * Nothing to the host anywhere. */
    for (me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        CHECK(S.p.funding_amount == 407019);
        v = run();
        CHECK(v.check == GZ_CHK_OK && v.own_member == me - 1);
        r = own_pays(me - 1);
        CHECK(r.dist == (me == 1 ? 101689u : 101688u));
        CHECK(r.n_tree == 2 && r.tree[0] == 101309 && r.tree[1] == 101562);
        CHECK(r.channel == 100000 && r.spare == 546);
        CHECK(TREE.node[TREE.leaf_state[me - 1]].out_amount[0] == 100253);
        CHECK(TREE.node[TREE.leaf_state[me - 1]].out_amount[1] == 799);
        CHECK(PAY.p[0].fee == 26);
        for (k = 0; k < PAY.n; k++) {     /* every satoshi: members, fee, anchor */
            uint64_t sum = PAY.p[k].fee + PAY.p[k].anchor;
            uint32_t m;
            for (m = PAY.p[k].first; m < (uint32_t)PAY.p[k].first + PAY.p[k].count; m++) sum += gz_payout_amount(&PAY, &PAY.p[k], m);
            CHECK(sum == PAY.p[k].spent_amount && PAY.p[k].anchor == 240);
        }
    }
    /* Record 64 (reasons 1, 128 and 130). */
    scenario_d2(4, 2);
    S.p.payout_scripts = NULL; EXPECT(GZ_CHK_C2_PAYOUTS_MISSING, 1);
    S.p.payout_scripts = (const uint8_t(*)[34])PSCR; S.p.n_payout_scripts = 0; EXPECT(GZ_CHK_C2_PAYOUTS_MISSING, 1);
    S.p.n_payout_scripts = 3; EXPECT(GZ_CHK_C2_PAYOUT_SCRIPT, 128);
    S.p.n_payout_scripts = 5; EXPECT(GZ_CHK_C2_PAYOUT_SCRIPT, 128);
    S.p.n_payout_scripts = 4; OK();
    PSCR[3][0] = 0x00; EXPECT(GZ_CHK_C2_PAYOUT_SCRIPT, 128); PSCR[3][0] = 0x51;      /* a v0 program */
    PSCR[3][1] = 0x14; EXPECT(GZ_CHK_C2_PAYOUT_SCRIPT, 128); PSCR[3][1] = 0x20;
    /* The member's own C2 row, apart from the payout builder's check: 0x51 then a wrong
     * push length is no v1 witness program, and the row names that script's index. */
    {
        static const uint8_t wrong_len[] = {0x00, 0x14, 0x1f, 0x21, 0x51, 0xff};
        size_t w;
        for (w = 0; w < sizeof wrong_len; w++) {
            PSCR[3][1] = wrong_len[w];
            at = 99;
            CHECK(gz_tree_d2_scripts((const uint8_t(*)[34])PSCR, 4, 4, 1, PSCR[1], &at) == GZ_CHK_C2_PAYOUT_SCRIPT && at == 3);
            PSCR[3][1] = 0x20;
            PSCR[0][1] = wrong_len[w];
            at = 99;
            CHECK(gz_tree_d2_scripts((const uint8_t(*)[34])PSCR, 4, 4, 1, PSCR[1], &at) == GZ_CHK_C2_PAYOUT_SCRIPT && at == 0);
            PSCR[0][1] = 0x20;
        }
        at = 99;
        CHECK(gz_tree_d2_scripts((const uint8_t(*)[34])PSCR, 4, 4, 1, PSCR[1], &at) == GZ_CHK_OK && at == -1);
    }
    PSCR[1][33] ^= 1; EXPECT(GZ_CHK_C2_OWN_SCRIPT, 128); PSCR[1][33] ^= 1;         /* its own, changed */
    OWN_SCRIPT[33] ^= 1; EXPECT(GZ_CHK_C2_OWN_SCRIPT, 128); OWN_SCRIPT[33] ^= 1;     /* or another index readied */
    memcpy(keep, PSCR[3], 34);
    memcpy(PSCR[3], PSCR[0], 34); EXPECT(GZ_CHK_C2_DUPLICATE_SCRIPT, 130);           /* two others equal */
    memcpy(PSCR[3], PSCR[1], 34); EXPECT(GZ_CHK_C2_DUPLICATE_SCRIPT, 130);           /* another equal to its own */
    memcpy(PSCR[3], keep, 34); OK();
    CHECK(gz_tree_d2_scripts((const uint8_t(*)[34])PSCR, 4, 4, 1, PSCR[1], &at) == GZ_CHK_OK && at == -1);
    memcpy(PSCR[2], PSCR[0], 34);
    CHECK(gz_tree_d2_scripts((const uint8_t(*)[34])PSCR, 4, 4, 1, PSCR[1], &at) == GZ_CHK_C2_DUPLICATE_SCRIPT && at == 2);
    payout_script(3, PSCR[2]);
    /* The rule switched off: with two equal scripts, member 1's
     * distribution output pays the other member's script too: two outputs
     * to one key, and the member whose script was taken is paid nothing. */
    OK();
    memcpy(PSCR[3], PSCR[0], 34);
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])PSCR, TX, sizeof TX, &len, txid, sh) == GZ_PAYOUT_OK);
    CHECK(memcmp(TX + 48, TX + 48 + 3 * 43, 34) == 0);
    memcpy(PSCR[3], keep, 34);
    /* Record 44 (messages.md 7.2): a host that still sends it must send the rebuild, byte for byte. */
    scenario_d2(4, 2);
    OK();
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])PSCR, TX, sizeof TX, &len, txid, sh) == GZ_PAYOUT_OK);
    rl = gz_tree_record44(TX, len, rec, sizeof rec);
    CHECK(rl == 4 + 4 * 43 + 13);
    S.p.has_distribution = 1; S.p.distribution = rec; S.p.distribution_len = rl; OK();
    rec[3] ^= 1; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1); rec[3] ^= 1;                  /* the lock time */
    rec[11] ^= 1; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1); rec[11] ^= 1;                /* an amount */
    S.p.distribution_len = rl - 13; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1);            /* the anchor left out */
    S.p.distribution_len = rl; OK();
    S.p.distribution = NULL; EXPECT(GZ_CHK_ARGUMENT, 1);
    S.p.has_distribution = 0; OK();
    /* The import's distribution against the rules': every byte and the sighash. */
    v = run_dist_tampered(0); CHECK(v.check == GZ_CHK_OK);
    v = run_dist_tampered(1); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.reason == 1 && v.at == -1);
    v = run_dist_tampered(2); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS);
    v = run_dist_tampered(3); CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS);
    v = run_dist_tampered(4); CHECK(v.check == GZ_CHK_C1_IMPORT_FAILED && v.reason == 1);
    S.in.import_distribution = NULL;
    gz_tree_member_check(&S.in, &S.p, &TREE, &v); CHECK(v.check == GZ_CHK_ARGUMENT);
    /* The member's payout path, on the rules' payouts (member 2 of T1-4). */
    scenario_d2(4, 2);
    OK();
    P0 = PAY;
    CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PSCR, 1, TX, sizeof TX, &at) == GZ_CHK_OK);
    {
        int st = TREE.leaf_state[1], ko = TREE.node[st].parent, mid = TREE.node[ko].parent;
        gz_payout_t *dist = &PAY.p[0], *mid_p = (gz_payout_t *)pay_on(GZ_PAYOUT_TREE, mid, TREE.node[ko].parent_vout);
        gz_payout_t *root_p = (gz_payout_t *)pay_on(GZ_PAYOUT_TREE, 0, TREE.node[mid].parent_vout);
        gz_payout_t *ch = (gz_payout_t *)pay_on(GZ_PAYOUT_CHANNEL, st, 0), *sp = (gz_payout_t *)pay_on(GZ_PAYOUT_SPARE, st, 1);
#define PC(want) do { gz_chk_t got_ = gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PSCR, 1, TX, sizeof TX, &at); \
        if (got_ != (want)) printf("payout check line %d: got %s at %d\n", __LINE__, gz_chk_name(got_), (int)at); \
        CHECK(got_ == (want)); PAY = P0; } while (0)
        /* Capacity floor: the distribution, a tree payout and the channel
         * payout one satoshi below; exactly at it accepted (the channel
         * payout pays exactly the channel output less P(R), 100,000). */
        CHECK(gz_payout_amount(&PAY, ch, 1) == TREE.node[st].out_amount[0] - gz_tree_payout_reserve(100));
        PAY.capacity[1] -= dist->share + 1; PC(GZ_CHK_C2_CAPACITY);
        mid_p->share = 0; PC(GZ_CHK_C2_PAYOUT_DIFFERS);     /* exactly at the floor: past it, the rest unpaid */
        ch->share -= 1; PC(GZ_CHK_C2_CAPACITY);
        /* The rule switched off: those payouts pay the member below its capacity. */
        PAY.capacity[1] -= dist->share + 1;
        CHECK(gz_payout_amount(&PAY, dist, 1) == TREE.node[st].out_amount[0] - 1);
        PAY = P0;
        /* A payout missing, or twice, on the path. */
        ch->kind = GZ_PAYOUT_SPARE; PC(GZ_CHK_C2_PAYOUT_PATH);
        sp->kind = 0; PC(GZ_CHK_C2_PAYOUT_PATH);
        mid_p->node = 0; PC(GZ_CHK_C2_PAYOUT_PATH);
        root_p->vout ^= 1; PC(GZ_CHK_C2_PAYOUT_PATH);
        dist->kind = GZ_PAYOUT_TREE; PC(GZ_CHK_C2_PAYOUT_PATH);
        PAY.p[PAY.n] = *ch; PAY.n++; PC(GZ_CHK_C2_PAYOUT_PATH);
        /* No host output: a P2A that is more than the anchor. */
        root_p->anchor += 1; PC(GZ_CHK_C2_HOST_OUTPUT);
        /* The members under the output, the spent output, every satoshi. */
        root_p->count = 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);
        mid_p->first ^= 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);
        root_p->spent_amount += 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);
        root_p->spent_txid[0] ^= 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);
        root_p->share += 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);    /* a satoshi short of the fee, per member */
        sp->share -= 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);       /* a satoshi more to the miners */
        root_p->share -= 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);   /* one per member more: past the remainder */
        PAY.end_height = 0; PC(GZ_CHK_ARGUMENT);
        /* B0-1: the kickoff payout on the leaf kickoff's output 0 (KP, RD2-15e
         * at the member's check): 101,056 to member 2 (rule 1); missing, 1 sat short or
         * over, on the anchor, on the channel outpoint, a second one on the
         * anchor, a P2A above the anchor: each refused. */
        {
            gz_payout_t *kp = (gz_payout_t *)pay_on(GZ_PAYOUT_TREE, ko, 0);
            CHECK(kp && kp->first == 1 && kp->count == 1 && kp->spent_amount == 101309);
            if (kp) {
                CHECK(gz_payout_amount(&PAY, kp, 1) == 101056 && kp->fee == 13);
                kp->kind = 0; PC(GZ_CHK_C2_PAYOUT_PATH);                       /* missing */
                kp->kind = GZ_PAYOUT_CHANNEL; PC(GZ_CHK_C2_PAYOUT_PATH);       /* not a tree payout */
                kp->share += 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);                  /* 101,057, fee 12 */
                kp->share -= 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);                  /* 101,055, fee 14 */
                kp->vout = 1; PC(GZ_CHK_C2_PAYOUT_PATH);                       /* the leaf kickoff's anchor */
                kp->node = (int16_t)st; PC(GZ_CHK_C2_PAYOUT_PATH);             /* the channel outpoint (same script) */
                PAY.p[PAY.n] = *kp; PAY.p[PAY.n].vout = 1; PAY.n++; PC(GZ_CHK_C2_PAYOUT_DIFFERS);   /* and on the anchor */
                kp->anchor += 1; PC(GZ_CHK_C2_HOST_OUTPUT);
                kp->spent_amount += 1; PC(GZ_CHK_C2_PAYOUT_DIFFERS);
                kp->first = 0; PC(GZ_CHK_C2_PAYOUT_DIFFERS);
                /* No payout when the child's lock is above 1: the same payout
                 * set with the leaf transaction's nSequence 2 is refused (a
                 * kickoff payout where none may be); without it, accepted. */
                TREE.node[st].nsequence = 2;
                PC(GZ_CHK_C2_PAYOUT_DIFFERS);
                CHECK(at == ko);
                kp->kind = 0; PC(GZ_CHK_OK);
                TREE.node[st].nsequence = GZ_TREE_D2_NSEQUENCE;
                PC(GZ_CHK_OK);
            }
        }
        PC(GZ_CHK_OK);
#undef PC
    }
    PSCR[0][1] = 0; CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PSCR, 1, TX, sizeof TX, &at) == GZ_CHK_C2_PAYOUT_SCRIPT);
    PSCR[0][1] = 0x20;
    /* Every member of every T1 size: its whole payout path accepted. */
    for (k = 3; k <= 8; k++)
        for (me = 1; me <= k; me++) {
            scenario_d2(k, me);
            v = run();
            CHECK(v.check == GZ_CHK_OK);
            r = own_pays(me - 1);
            CHECK(r.channel >= S.outer.channel_sat && r.dist >= TREE.node[TREE.leaf_state[me - 1]].out_amount[0]);
            CHECK(r.n_tree >= 1);
            for (i = 0; i < r.n_tree; i++) CHECK(r.tree[i] >= TREE.node[TREE.leaf_state[me - 1]].out_amount[0]);
        }
    /* The floor on a tree payout alone (second review of #180, M1): member 2
     * of T1-4 gets one satoshi below its channel output from the first tree
     * payout on its path, while the distribution and the other payouts still
     * pay it at least that and the capacities' sum is unchanged. A tree
     * payout pays capacity + share and the share (100,510) is above the
     * channel output (100,253), so only a capacity that wraps (a builder
     * bug; amounts are uint64 arithmetic, every sum the same mod 2^64) puts
     * it below: the floor is the one check that catches it first. */
    scenario_d2(4, 2);
    CHECK(run().check == GZ_CHK_OK);
    {
        int st = TREE.leaf_state[1], ko = TREE.node[st].parent, mid = TREE.node[ko].parent;
        const gz_payout_t *mid_p = pay_on(GZ_PAYOUT_TREE, mid, TREE.node[ko].parent_vout);
        uint64_t chan = TREE.node[st].out_amount[0], delta;
        P0 = PAY;
        CHECK(mid_p != NULL && mid_p->first <= 1 && mid_p->first + mid_p->count > 1);
        if (!mid_p) return;
        delta = gz_payout_amount(&PAY, mid_p, 1) - chan + 1;
        CHECK(delta == mid_p->share + PAY.capacity[1] - chan + 1);
        PAY.capacity[1] -= delta;
        PAY.capacity[0] += delta;
        CHECK(gz_payout_amount(&PAY, &PAY.p[0], 1) >= chan);            /* the distribution still above */
        CHECK(gz_payout_amount(&PAY, mid_p, 1) == chan - 1);            /* the tree payout one below */
        at = -1;
        CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PSCR, 1, TX, sizeof TX, &at) == GZ_CHK_C2_CAPACITY);
        PAY.capacity[0] -= delta;                                        /* restored: accepted */
        PAY.capacity[1] += delta;
        CHECK(gz_tree_d2_payout_check(&TREE, &PAY, (const uint8_t(*)[34])PSCR, 1, TX, sizeof TX, &at) == GZ_CHK_OK);
        PAY = P0;
    }
}

/* C3: the C8 rows (DESIGN-2-BUILD.md 4.1 C3; terms.md 4.4; record 24). */
static void d2_c3(void)
{
    gz_tree_verdict_t v;
    gz_tree_build_in_t bi;
    static uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
    static gz_tree_t T2;
    uint32_t lo, hi, st;
    uint64_t ch, P = gz_tree_payout_reserve(100);
    int32_t at;
    CHECK(P == 253);
    /* R's floor: one sat/kvB below refused, at the floor accepted; the rule off (0) accepted. */
    scenario_d2(4, 2);
    S.cond.min_tree_feerate = 101; EXPECT(GZ_CHK_C8_FEE_FLOOR, 9);
    S.cond.min_tree_feerate = 100; OK();
    S.cond.min_tree_feerate = 0; OK();
    S.cond.max_tree_feerate = 0; OK();
    scenario(4, 2);                                     /* the INTERIM member has the same own floor */
    S.cond.min_tree_feerate = 101; EXPECT(GZ_CHK_C8_FEE_FLOOR, 9);
    S.cond.min_tree_feerate = 100; OK();
    /* exit.md 4.3 (Slice 3, S3-R1): CLOSE_ANSWER_BLOCKS (144) at least (D + 3)A + M_host for the deepest leaf
     * D: exactly at the floor accepted, one block over it refused (reason 9). Reached here only through a
     * changed constant (M_host, which nothing else in C8 reads); signet's 8 leaves 106 blocks to spare at D = 2 */
    scenario_d2(4, 2);
    {
        uint32_t D = 0;
        for (uint32_t k = 0; k < 4; k++) if (S.prm.depth[k] > D) D = S.prm.depth[k];
        CHECK(D == 2 && S.cond.exit.A == 6 && S.cond.exit.M_host == 8);
        CHECK(GZ_EXIT_CLOSE_ANSWER_BLOCKS - (D + 3) * S.cond.exit.A - S.cond.exit.M_host == 106);
        S.cond.exit.M_host = GZ_EXIT_CLOSE_ANSWER_BLOCKS - (D + 3) * S.cond.exit.A; OK();
        S.cond.exit.M_host++; EXPECT(GZ_CHK_C8_CLOSE_ANSWER, 9);
        CHECK(gz_tree_reason(GZ_CHK_C8_CLOSE_ANSWER) == 9);
        S.cond.exit.M_host = 8; OK();
    }
    /* rev266a L-5: the floor is the factory's deepest leaf, not member 0's and not the checking member's own.
     * A tree of uneven depths whose deepest leaf is neither: M_host at the deepest leaf's floor accepted, one
     * over refused, although member 0's and the checker's own floors would still pass */
    {
        uint32_t found = 0;
        for (uint32_t n = 3; n <= 40 && !found; n++) {
            scenario_d2(n, 1);
            uint32_t D = 0, at = 0, lo = 0;
            for (uint32_t k = 0; k < n; k++) if (S.prm.depth[k] > D) { D = S.prm.depth[k]; at = k; }
            if (at == 0 || S.prm.depth[0] >= D) continue;
            for (lo = 1; lo < n && (lo == at || S.prm.depth[lo] >= D); lo++) {}
            if (lo == n) continue;
            scenario_d2(n, lo + 1);                         /* the checking member: shallower, not member 0 */
            found = n;
            CHECK(S.prm.depth[0] < D && S.prm.depth[lo] < D && at != lo);
            S.cond.exit.M_host = GZ_EXIT_CLOSE_ANSWER_BLOCKS - (D + 3) * S.cond.exit.A; OK();
            S.cond.exit.M_host++; EXPECT(GZ_CHK_C8_CLOSE_ANSWER, 9);
            CHECK(gz_exit_close_answer_ok(S.prm.depth[0], &S.cond.exit, GZ_EXIT_CLOSE_ANSWER_BLOCKS));
            CHECK(gz_exit_close_answer_ok(S.prm.depth[lo], &S.cond.exit, GZ_EXIT_CLOSE_ANSWER_BLOCKS));
            S.cond.exit.M_host = 8; OK();
        }
        CHECK(found != 0);
    }
    /* The relay floor of 100 (terms.md 4.4): terms at 99 sat/kvB, which the
     * terms code accepts today, refused by a D2 member with no floor of its
     * own; the rule off (an INTERIM member) accepts them. */
    scenario_d2(4, 2);
    S.outer.tree_feerate = 99; reseal();
    if (gz_tree_params_rule(&S.outer, 4, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &S.prm) != GZ_TREE_P_OK) abort();
    S.p.tree_feerate = 99; S.p.funding_amount = S.prm.funding_amount; refund();
    S.cond.min_tree_feerate = 0; EXPECT(GZ_CHK_C8_FEE_FLOOR, 9);
    scenario(4, 2);
    S.outer.tree_feerate = 99; reseal();
    if (gz_tree_params(&S.outer, 4, &S.prm) != GZ_TREE_P_OK) abort();
    S.p.tree_feerate = 99; S.p.funding_amount = S.prm.funding_amount; refund();
    S.cond.min_tree_feerate = 0; OK();
    /* The funding rule with P(R) on every channel: R1(root) = 407,019 for
     * T1-4 (rule 1). The INTERIM funding (channels of 100,000) is refused
     * under D2; the rule switched off (rule 0's split of that funding), its
     * channel payout pays 253 below channel_sat. */
    scenario_d2(4, 2);
    {
        gz_tree_params_t ip;
        /* T7's INTERIM funding (802,811), now above rule 1's 407,019 */
        CHECK(gz_tree_params(&S.outer, 4, &ip) == GZ_TREE_P_OK && ip.funding_amount == 802811 && S.p.funding_amount == 407019);
        S.p.funding_amount = ip.funding_amount; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
        S.p.funding_amount = S.prm.funding_amount; refund(); OK();
        d2_bi(&bi, keys, GZ_TREE_PROFILE_D2);
        bi.funding_amount = ip.funding_amount;
        CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_RULE1_FUNDING);   /* rule 1 refuses it outright */
        bi.spare_rule = GZ_TREE_SPARE_RULE_0;
        CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_OK);
        CHECK(gz_tree_d2_amounts(&T2, S.outer.channel_sat, 0, 1, 100, &at) == GZ_CHK_C8_CHANNEL_RESERVE && at == 0);
        CHECK(gz_tree_payouts(&T2, S.p.end_height, 100, &PAY) == GZ_PAYOUT_OK);
        CHECK(gz_payout_amount(&PAY, pay_on(GZ_PAYOUT_CHANNEL, T2.leaf_state[1], 0), 1) == S.outer.channel_sat - 253);
    }
    /* Every channel at least channel_sat + P(R): at the boundary and one above. */
    scenario_d2(4, 2);
    OK();
    st = TREE.leaf_state[1];
    ch = TREE.node[st].out_amount[0];
    CHECK(ch == 100253);
    CHECK(gz_tree_d2_amounts(&TREE, ch - P, 0, 1, 100, &at) == GZ_CHK_OK && at == -1);
    CHECK(gz_tree_d2_amounts(&TREE, ch - P + 1, 0, 1, 100, &at) == GZ_CHK_C8_CHANNEL_RESERVE && at == 0);
    /* The member's own: max(channel_sat, its minimum) + P(R). */
    CHECK(gz_tree_d2_amounts(&TREE, 0, ch - P, 1, 100, &at) == GZ_CHK_OK);
    CHECK(gz_tree_d2_amounts(&TREE, 0, ch - P + 1, 1, 100, &at) == GZ_CHK_C8_CHANNEL_OWN && at == 1);
    S.cond.min_own_channel_sat = ch - P; OK();
    S.cond.min_own_channel_sat = ch - P + 1; EXPECT(GZ_CHK_C8_CHANNEL_OWN, 9);
    /* The rule switched off (an INTERIM member, which adds no P(R)): that
     * minimum passes, and the channel payout would pay below it. */
    CHECK(ch >= S.cond.min_own_channel_sat && ch - P < S.cond.min_own_channel_sat);
    S.cond.min_own_channel_sat = 100000;
    /* Every spare at least 546. */
    T2 = TREE; T2.node[TREE.leaf_state[3]].out_amount[1] = 546;
    CHECK(gz_tree_d2_amounts(&T2, 0, 0, 1, 100, &at) == GZ_CHK_OK);
    T2.node[TREE.leaf_state[3]].out_amount[1] = 545;
    CHECK(gz_tree_d2_amounts(&T2, 0, 0, 1, 100, &at) == GZ_CHK_C8_SPARE_DUST && at == 3);
    CHECK(gz_tree_reason(GZ_CHK_C8_SPARE_DUST) == 9 && gz_tree_reason(GZ_CHK_C8_CHANNEL_RESERVE) == 9);
    /* E: record 24's design-2 bounds, one block outside each refused. */
    scenario_d2(4, 2);
    lo = TIP + d2_x(S.prm.D) + 6;
    hi = d2_upper(S.prm.D);
    CHECK(S.prm.D == 2 && lo == TIP + 6 + 2 + 30 + 14 && hi == TIP + 36 + 180 + 46 + 144 + 6);
    S.p.end_height = lo; EXPECT(GZ_CHK_C8_END_LOW, 9);
    S.p.end_height = lo + 1; OK();
    S.p.end_height = hi; OK();
    S.p.end_height = hi + 1; EXPECT(GZ_CHK_C8_END_HIGH, 9);
    S.p.end_height = 0; EXPECT(GZ_CHK_C8_END_ZERO, 9);
    S.p.end_height = 500000000u; EXPECT(GZ_CHK_C8_END_LOCKTIME, 9);
    /* The upper bound moves with the member's F and the proposal's S. */
    S.p.end_height = hi + 1; S.cond.funding_deadline_blocks = 37; OK(); S.cond.funding_deadline_blocks = 36;
    S.p.lstock_delay = 145; OK(); S.p.lstock_delay = 144;
    /* No counted tip: refused. */
    S.p.end_height = hi; S.in.tip = 0; EXPECT(GZ_CHK_C8_END_LOW, 9); S.in.tip = TIP;
    /* The rule switched off: the INTERIM window would refuse the D2 placement
     * and accept an E with no time to leave before the payouts. */
    CHECK(gz_tree_d2_end_height(TIP + 180, TIP, 2, 144, &S.outer, &S.cond) == GZ_CHK_OK);
    CHECK(gz_tree_d2_end_height(lo, TIP, 2, 144, &S.outer, &S.cond) == GZ_CHK_C8_END_LOW);
    {
        gz_tree_conditions_t off = S.cond;
        off.exit.A = off.exit.M = 0; off.exit.B = 1;
        CHECK(gz_tree_d2_end_height(lo, TIP, 2, 144, &S.outer, &off) == GZ_CHK_OK);
    }
    /* At most 230 members under one payout (the distribution, one TRUC
     * transaction of at most 10,000 vB): a lobby of 231 refused, of 230
     * accepted, its distribution paying all 230 and nothing to the host.
     * The rule switched off: 231 outputs and the P2A are 10,047 vB. */
    scenario_d2(231, 7); EXPECT(GZ_CHK_C8_PAYOUT_MEMBERS, 9);
    v = run(); CHECK(v.at == 231);                     /* the row, before any payout is built */
    CHECK(gz_tree_reason(GZ_CHK_C8_PAYOUT_MEMBERS) == 9);
    CHECK(gz_tree_vsize(231) > 10000 && gz_tree_vsize(230) <= 10000);
    scenario_d2(230, 7);
    v = run();
    if (v.check != GZ_CHK_OK) printf("230 members: %s at %d\n", gz_chk_name(v.check), (int)v.at);
    CHECK(v.check == GZ_CHK_OK && v.own_member == 6);
    CHECK(PAY.p[0].kind == GZ_PAYOUT_DISTRIBUTION && PAY.p[0].count == 230);
    CHECK(own_pays(6).dist >= TREE.node[TREE.leaf_state[6]].out_amount[0]);
}

/* Every check's name, against its enum value (the names are a list in enum order). */
/* DG-2 (X1; row 474): every check is its own registry row, in the Round
 * area; rows 101 to 157 keep the numbers they were given as 100 + the value,
 * later checks take 158 onward. A check is a member of the gate tree.checks
 * under the profiles that run it (the two failures, and the solo tree's amount
 * check before solo-6, of none); the per-profile registered counts are 59
 * (INTERIM) and 74 (D2). The registry's wire reasons are exactly the
 * messages.md 7.9 reasons the hand-written table gave before (kept here,
 * independently of the registry). */
static void rules(void)
{
    static const struct { gz_chk_t c; uint16_t rule, reason; uint8_t interim, d2; } T[] = {
        {GZ_CHK_C8A_PURPOSE, 101, 9, 1, 1}, {GZ_CHK_C8A_VERSION, 102, 9, 1, 1}, {GZ_CHK_C8A_DIGEST, 103, 9, 1, 1},
        {GZ_CHK_C8A_READY_OUTER, 104, 9, 1, 1}, {GZ_CHK_C8A_TERMS_BOUNDS, 105, 9, 1, 1},
        {GZ_CHK_C8A_FROZEN_VALUES, 106, 9, 1, 1}, {GZ_CHK_C8A_TERMS_RECORD, 107, 1, 1, 1},
        {GZ_CHK_C8A_TERMS_DIFFER, 108, 1, 1, 1}, {GZ_CHK_C1_PARTICIPANTS, 109, 1, 1, 1},
        {GZ_CHK_C1_DUPLICATE_KEY, 110, 1, 1, 1}, {GZ_CHK_C1_BAD_KEY, 111, 1, 1, 1}, {GZ_CHK_C1_HOST_KEY, 112, 1, 1, 1},
        {GZ_CHK_C1_FUNDING_TX, 113, 1, 1, 1}, {GZ_CHK_C1_FUNDING_TXID, 114, 1, 1, 1},
        {GZ_CHK_C1_FUNDING_VOUT, 115, 1, 1, 1}, {GZ_CHK_C1_FUNDING_AMOUNT, 116, 1, 1, 1},
        {GZ_CHK_C1_FUNDING_SCRIPT_LEN, 117, 1, 1, 1}, {GZ_CHK_C1_FUNDING_SCRIPT, 118, 1, 1, 1},
        {GZ_CHK_C1_NOT_AGGREGATE, 119, 1, 1, 1}, {GZ_CHK_C1_IMPORT_DIFFERS, 120, 1, 1, 1},
        {GZ_CHK_C1_IMPORT_FAILED, 121, 1, 1, 1}, {GZ_CHK_BINDING, 122, 5, 1, 1}, {GZ_CHK_C7_NOT_MY_KEY, 123, 12, 1, 1},
        {GZ_CHK_C10_BUSY, 124, 6, 1, 1}, {GZ_CHK_C7_OTHER_TREE, 125, 11, 1, 1}, {GZ_CHK_C8_PLACEMENT, 126, 9, 1, 1},
        {GZ_CHK_C8_ANCHORS, 127, 9, 1, 1}, {GZ_CHK_C8_K, 128, 9, 1, 1}, {GZ_CHK_C8_LAYER_STEP, 129, 9, 1, 1},
        {GZ_CHK_C8_LAYER_STATES, 130, 9, 1, 1}, {GZ_CHK_C8_HASHES, 131, 9, 1, 1},
        {GZ_CHK_C8_DISTRIBUTION, 132, 9, 1, 0}, {GZ_CHK_C8_DEADLINES, 133, 9, 1, 1},
        {GZ_CHK_C8_MEMBERS_TERMS, 134, 9, 1, 1}, {GZ_CHK_C8_MEMBERS_OWN, 135, 9, 1, 1},
        {GZ_CHK_C8_NO_SHAPE, 136, 9, 1, 1}, {GZ_CHK_C8_SHAPE, 137, 9, 1, 1}, {GZ_CHK_C8_FIXED_LEVELS, 138, 9, 1, 1},
        {GZ_CHK_C8_FEE_RULE, 139, 9, 1, 1}, {GZ_CHK_C8_FEE_CEILING, 140, 9, 1, 1},
        {GZ_CHK_C8_FUNDING_RULE, 141, 9, 1, 1}, {GZ_CHK_C8_LSTOCK_DELAY, 142, 9, 1, 1},
        {GZ_CHK_C8_END_ZERO, 143, 9, 1, 1}, {GZ_CHK_C8_END_WINDOW, 144, 9, 1, 0},
        {GZ_CHK_C8_END_LOCKTIME, 145, 9, 1, 1}, {GZ_CHK_C8_EXIT_TIME, 146, 9, 1, 0},
        {GZ_CHK_C8_UNDERFUNDED, 147, 9, 1, 1}, {GZ_CHK_C8_DUST, 148, 9, 1, 1},
        {GZ_CHK_C8_IMPORT_MINIMUM, 149, 9, 1, 1}, {GZ_CHK_C8_LEAF_KIND, 150, 9, 1, 1},
        {GZ_CHK_C8_OWN_LEAF, 151, 9, 1, 1}, {GZ_CHK_C8_CHANNEL_TERMS, 152, 9, 1, 1},
        {GZ_CHK_C8_CHANNEL_OWN, 153, 9, 1, 1}, {GZ_CHK_C6_TIERS, 154, 9, 1, 1},
        {GZ_CHK_C5_UNKNOWN_PATH, 155, 1, 1, 1}, {GZ_CHK_CRYPTO, 156, 1, 0, 0}, {GZ_CHK_ARGUMENT, 157, 1, 0, 0},
        {GZ_CHK_C8_FEE_FLOOR, 158, 9, 1, 1}, {GZ_CHK_C8_PAYOUT_MEMBERS, 159, 9, 0, 1},
        {GZ_CHK_C8_END_LOW, 160, 9, 0, 1}, {GZ_CHK_C8_END_HIGH, 161, 9, 0, 1},
        {GZ_CHK_C8_CHANNEL_RESERVE, 162, 9, 0, 1}, {GZ_CHK_C8_SPARE_DUST, 163, 9, 0, 1},
        {GZ_CHK_C8_SCRIPT_PATH, 164, 9, 0, 1}, {GZ_CHK_C8_CLOSE_ANSWER, 165, 9, 0, 1},
        {GZ_CHK_C2_PAYOUTS_MISSING, 166, 1, 0, 1}, {GZ_CHK_C2_PAYOUT_SCRIPT, 167, 128, 0, 1},
        {GZ_CHK_C2_OWN_SCRIPT, 168, 128, 0, 1}, {GZ_CHK_C2_DUPLICATE_SCRIPT, 169, 130, 0, 1},
        {GZ_CHK_C2_PAYOUT_PATH, 170, 1, 0, 1}, {GZ_CHK_C2_PAYOUT_DIFFERS, 171, 1, 0, 1},
        {GZ_CHK_C2_HOST_OUTPUT, 172, 1, 0, 1}, {GZ_CHK_C2_CAPACITY, 173, 1, 0, 1},
        {GZ_CHK_C8_SPARE_RULE, 174, 9, 1, 1}, {GZ_CHK_C8_RULE1_AMOUNT, 175, 9, 0, 1},
        {GZ_CHK_C2_SPARE_PAYOUT, 176, 1, 0, 1}, {GZ_CHK_ZB_BALANCE, 177, 1, 1, 1},
        {GZ_CHK_C8_TREE_FORM, 178, 9, 1, 1}, {GZ_CHK_C8_SOLO_AMOUNT, 179, 9, 0, 0},
        {GZ_CHK_C2_PAYOUT_CROSS_CHECK, 180, 1, 0, 1},
    };
    unsigned i, c, seen[GZ_CHK_C2_PAYOUT_CROSS_CHECK + 1] = {0}, interim = 0, d2 = 0;
    CHECK(sizeof T / sizeof T[0] == (size_t)GZ_CHK_C2_PAYOUT_CROSS_CHECK);
    /* Kills dg2r-rule-of-ok. */
    CHECK(gz_rule_of_chk(GZ_CHK_OK) == GZ_RULE_TREE_CHECKS && gz_rule_wire_reason(GZ_RULE_TREE_CHECKS) == 0);
    CHECK(gz_rule_n_args(GZ_RULE_TREE_CHECKS) == 2 && gz_rule_gate_n_profiles(GZ_RULE_TREE_CHECKS) == 2);
    for (i = 0; i < sizeof T / sizeof T[0]; i++) {
        uint16_t r = gz_rule_of_chk(T[i].c);
        c = (unsigned)T[i].c;
        CHECK(c >= 1 && c <= (unsigned)GZ_CHK_C2_PAYOUT_CROSS_CHECK && !seen[c]);
        if (c <= (unsigned)GZ_CHK_C2_PAYOUT_CROSS_CHECK) seen[c] = 1;
        CHECK(r == T[i].rule && gz_rule_known(r));
        CHECK(gz_tree_reason(T[i].c) == T[i].reason && gz_rule_wire_reason(r) == T[i].reason);
        CHECK(gz_rule_area(r) == 0x0002u && gz_rule_n_args(r) == 0);
        CHECK(gz_rule_gate(r) == ((T[i].interim || T[i].d2) ? GZ_RULE_TREE_CHECKS : 0));
        CHECK(!!gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_TREE_PROFILE_INTERIM, r) == T[i].interim);
        CHECK(!!gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_TREE_PROFILE_D2, r) == T[i].d2);
        interim += T[i].interim;
        d2 += T[i].d2;
    }
    CHECK(interim == 59u && gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, GZ_TREE_PROFILE_INTERIM) == interim);
    CHECK(d2 == 74u && gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, GZ_TREE_PROFILE_D2) == d2);
    /* A profile the gate does not have registers nothing. */
    CHECK(gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, 0) == 0 && gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, 3) == 0);
    /* An out-of-range value is never a pass. Kills dg2r-rule-default. */
    CHECK(gz_rule_of_chk((gz_chk_t)200) == GZ_RULE_TREE_ARGUMENT && gz_tree_reason((gz_chk_t)200) == 1);
}

/* The zero-balance gate at signing (safety-rule.md 12): the tree every
 * proposal builds today is INTERIM, so an opening split that credits the
 * member anything is refused (reason 1), for every member of every size;
 * with nothing credited the same proposal passes. */
static void zero_balance_at_signing(void)
{
    uint32_t n, me;
    gz_tree_verdict_t v;
    scenario(4, 2);
    v = run();
    CHECK(v.check == GZ_CHK_OK && v.profile == GZ_PROFILE_INTERIM);
    S.in.opening_credit_sat = 1;
    EXPECT(GZ_CHK_ZB_BALANCE, 1);
    v = run();
    CHECK(v.at == 1 && v.profile == GZ_PROFILE_INTERIM && v.leave_by == 0);
    S.in.opening_credit_sat = 100000;
    EXPECT(GZ_CHK_ZB_BALANCE, 1);
    S.in.opening_credit_sat = UINT64_MAX;
    EXPECT(GZ_CHK_ZB_BALANCE, 1);
    S.in.opening_credit_sat = 0;
    OK();
    for (n = 3; n <= 8; n++)
        for (me = 1; me <= n; me++) {
            scenario(n, me);
            S.in.opening_credit_sat = 546;
            v = run();
            CHECK(v.check == GZ_CHK_ZB_BALANCE && v.reason == GZ_REASON_UNSAFE && v.at == (int32_t)(me - 1) &&
                  v.profile == GZ_PROFILE_INTERIM);
        }
}

static void names(void)
{
    static const struct { gz_chk_t c; const char *n; } NAMES[] = {
        {GZ_CHK_OK, "ok"},
        {GZ_CHK_C8A_PURPOSE, "c8a_purpose"},
        {GZ_CHK_C8A_VERSION, "c8a_version"},
        {GZ_CHK_C8A_DIGEST, "c8a_digest"},
        {GZ_CHK_C8A_READY_OUTER, "c8a_ready_outer"},
        {GZ_CHK_C8A_TERMS_BOUNDS, "c8a_terms_bounds"},
        {GZ_CHK_C8A_FROZEN_VALUES, "c8a_frozen_values"},
        {GZ_CHK_C8A_TERMS_RECORD, "c8a_terms_record"},
        {GZ_CHK_C8A_TERMS_DIFFER, "c8a_terms_differ"},
        {GZ_CHK_C1_PARTICIPANTS, "c1_participants"},
        {GZ_CHK_C1_DUPLICATE_KEY, "c1_duplicate_key"},
        {GZ_CHK_C1_BAD_KEY, "c1_bad_key"},
        {GZ_CHK_C1_HOST_KEY, "c1_host_key"},
        {GZ_CHK_C1_FUNDING_TX, "c1_funding_tx"},
        {GZ_CHK_C1_FUNDING_TXID, "c1_funding_txid"},
        {GZ_CHK_C1_FUNDING_VOUT, "c1_funding_vout"},
        {GZ_CHK_C1_FUNDING_AMOUNT, "c1_funding_amount"},
        {GZ_CHK_C1_FUNDING_SCRIPT_LEN, "c1_funding_script_len"},
        {GZ_CHK_C1_FUNDING_SCRIPT, "c1_funding_script"},
        {GZ_CHK_C1_NOT_AGGREGATE, "c1_not_aggregate"},
        {GZ_CHK_C1_IMPORT_DIFFERS, "c1_import_differs"},
        {GZ_CHK_C1_IMPORT_FAILED, "c1_import_failed"},
        {GZ_CHK_BINDING, "binding"},
        {GZ_CHK_C7_NOT_MY_KEY, "c7_not_my_key"},
        {GZ_CHK_C10_BUSY, "c10_busy"},
        {GZ_CHK_C7_OTHER_TREE, "c7_other_tree"},
        {GZ_CHK_C8_PLACEMENT, "c8_placement"},
        {GZ_CHK_C8_ANCHORS, "c8_anchors"},
        {GZ_CHK_C8_K, "c8_k"},
        {GZ_CHK_C8_LAYER_STEP, "c8_layer_step"},
        {GZ_CHK_C8_LAYER_STATES, "c8_layer_states"},
        {GZ_CHK_C8_HASHES, "c8_hashes"},
        {GZ_CHK_C8_DISTRIBUTION, "c8_distribution"},
        {GZ_CHK_C8_DEADLINES, "c8_deadlines"},
        {GZ_CHK_C8_MEMBERS_TERMS, "c8_members_terms"},
        {GZ_CHK_C8_MEMBERS_OWN, "c8_members_own"},
        {GZ_CHK_C8_NO_SHAPE, "c8_no_shape"},
        {GZ_CHK_C8_SHAPE, "c8_shape"},
        {GZ_CHK_C8_FIXED_LEVELS, "c8_fixed_levels"},
        {GZ_CHK_C8_FEE_RULE, "c8_fee_rule"},
        {GZ_CHK_C8_FEE_CEILING, "c8_fee_ceiling"},
        {GZ_CHK_C8_FUNDING_RULE, "c8_funding_rule"},
        {GZ_CHK_C8_LSTOCK_DELAY, "c8_lstock_delay"},
        {GZ_CHK_C8_END_ZERO, "c8_end_zero"},
        {GZ_CHK_C8_END_WINDOW, "c8_end_window"},
        {GZ_CHK_C8_END_LOCKTIME, "c8_end_locktime"},
        {GZ_CHK_C8_EXIT_TIME, "c8_exit_time"},
        {GZ_CHK_C8_UNDERFUNDED, "c8_underfunded"},
        {GZ_CHK_C8_DUST, "c8_dust"},
        {GZ_CHK_C8_IMPORT_MINIMUM, "c8_import_minimum"},
        {GZ_CHK_C8_LEAF_KIND, "c8_leaf_kind"},
        {GZ_CHK_C8_OWN_LEAF, "c8_own_leaf"},
        {GZ_CHK_C8_CHANNEL_TERMS, "c8_channel_terms"},
        {GZ_CHK_C8_CHANNEL_OWN, "c8_channel_own"},
        {GZ_CHK_C6_TIERS, "c6_tiers"},
        {GZ_CHK_C8_FEE_FLOOR, "c8_fee_floor"},
        {GZ_CHK_C8_PAYOUT_MEMBERS, "c8_payout_members"},
        {GZ_CHK_C8_END_LOW, "c8_end_low"},
        {GZ_CHK_C8_END_HIGH, "c8_end_high"},
        {GZ_CHK_C8_CHANNEL_RESERVE, "c8_channel_reserve"},
        {GZ_CHK_C8_SPARE_DUST, "c8_spare_dust"},
        {GZ_CHK_C8_SCRIPT_PATH, "c8_script_path"},
        {GZ_CHK_C8_CLOSE_ANSWER, "c8_close_answer"},
        {GZ_CHK_C2_PAYOUTS_MISSING, "c2_payouts_missing"},
        {GZ_CHK_C2_PAYOUT_SCRIPT, "c2_payout_script"},
        {GZ_CHK_C2_OWN_SCRIPT, "c2_own_script"},
        {GZ_CHK_C2_DUPLICATE_SCRIPT, "c2_duplicate_script"},
        {GZ_CHK_C2_PAYOUT_PATH, "c2_payout_path"},
        {GZ_CHK_C2_PAYOUT_DIFFERS, "c2_payout_differs"},
        {GZ_CHK_C2_HOST_OUTPUT, "c2_host_output"},
        {GZ_CHK_C2_CAPACITY, "c2_capacity"},
        {GZ_CHK_C8_SPARE_RULE, "c8_spare_rule"},
        {GZ_CHK_C8_RULE1_AMOUNT, "c8_rule1_amount"},
        {GZ_CHK_C2_SPARE_PAYOUT, "c2_spare_payout"},
        {GZ_CHK_C5_UNKNOWN_PATH, "c5_unknown_path"},
        {GZ_CHK_ZB_BALANCE, "zb_balance"},
        {GZ_CHK_CRYPTO, "crypto"},
        {GZ_CHK_ARGUMENT, "argument"},
        {GZ_CHK_C8_TREE_FORM, "c8_tree_form"},
        {GZ_CHK_C8_SOLO_AMOUNT, "c8_solo_amount"},
        {GZ_CHK_C2_PAYOUT_CROSS_CHECK, "c2_payout_cross_check"},
    };
    size_t i;
    for (i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++) CHECK(strcmp(gz_chk_name(NAMES[i].c), NAMES[i].n) == 0);
    rules();
}

/* messages.md 7.12 written out here, apart from the library: the tree digest
 * of a creation round whose items are the nodes of TREE, then the payouts of
 * PAY, as the signing engine hashes its definition's items. */
static void ref_item(tr_sha256_t *h, uint32_t index, const uint8_t txid[32], uint32_t vout, const uint8_t sighash[32],
                     const uint8_t tweak[32], uint32_t first, uint32_t count)
{
    uint8_t b[8];
    tr_be32(b, index); tr_sha256_write(h, b, 4);
    tr_sha256_write(h, txid, 32);
    tr_be32(b, vout); tr_sha256_write(h, b, 4);
    tr_sha256_write(h, sighash, 32);
    b[0] = 0; tr_sha256_write(h, b, 1);                 /* key path */
    tr_sha256_write(h, tweak, 32);
    tr_be16(b, 1 + count); tr_sha256_write(h, b, 2);
    tr_be16(b, 0); tr_sha256_write(h, b, 2);              /* the host */
    for (uint32_t k = 0; k < count; k++) { tr_be16(b, 1 + first + k); tr_sha256_write(h, b, 2); }
}

static void ref_d2_digest(uint8_t out[32])
{
    static uint8_t buf[GZ_PAYOUT_TX_MAX];
    uint8_t b[8], txid[32], sh[32];
    size_t len;
    tr_sha256_t h;
    tr_tagged_init(&h, "gazpacho/tree");
    tr_sha256_write(&h, S.outer.chain, 32);
    tr_sha256_write(&h, S.p.funding_txid, 32);
    tr_be32(b, S.p.funding_vout); tr_sha256_write(&h, b, 4);
    tr_be64(b, S.p.funding_amount); tr_sha256_write(&h, b, 8);
    tr_be16(b, (uint32_t)S.p.n_participants); tr_sha256_write(&h, b, 2);
    for (size_t i = 0; i < S.p.n_participants; i++) tr_sha256_write(&h, S.parts[i].factory_key, 33);
    tr_be32(b, (uint32_t)TREE.n_nodes + PAY.n); tr_sha256_write(&h, b, 4);
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        ref_item(&h, i, TREE.node[i].spent_txid, TREE.node[i].spent_vout, TREE.node[i].sighash, TREE.node[i].tweak,
                 TREE.node[i].first, TREE.node[i].count);
    for (uint32_t j = 0; j < PAY.n; j++) {
        if (gz_payout_tx(&PAY, &PAY.p[j], (const uint8_t(*)[34])PSCR, buf, sizeof buf, &len, txid, sh) != GZ_PAYOUT_OK) abort();
        ref_item(&h, TREE.n_nodes + j, PAY.p[j].spent_txid, PAY.p[j].spent_vout, sh, PAY.p[j].tweak, PAY.p[j].first,
                 PAY.p[j].count);
    }
    tr_sha256_done(&h, out);
}

/* H1 (DESIGN-2-BUILD.md 4.1): the host's design-2 proposal, built by
 * gz_tree_d2_propose from the scenario's participants and funding and
 * checked by the member's own full check (the import included). */
/* terms.md 12 test 23 and messages.md test 65 at the member's check: record
 * 52 (B0-3). Each refusal is reason 9 before any nonce (the verdict). */
static void d2_spare_rule(void)
{
    gz_tree_verdict_t v;
    /* rule 1, 407,019: signed */
    scenario_d2(4, 2);
    v = run();
    CHECK(v.check == GZ_CHK_OK && S.p.funding_amount == 407019);
    /* without record 52, or with 0 or 2: refused */
    S.p.has_spare_rule = 0; EXPECT(GZ_CHK_C8_SPARE_RULE, 9);
    S.p.has_spare_rule = 1; S.p.spare_rule = 0; EXPECT(GZ_CHK_C8_SPARE_RULE, 9);
    S.p.spare_rule = 2; EXPECT(GZ_CHK_C8_SPARE_RULE, 9);
    S.p.spare_rule = 1; OK();
    /* record 52 = 1 with rule 0's amounts (804,835, spares 100,253): refused */
    S.p.funding_amount = 804835; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
    S.p.funding_amount = 407019; refund(); OK();
    /* an INTERIM proposal carrying record 52: refused; without it, signed */
    scenario(4, 2);
    OK();
    S.p.has_spare_rule = 1; S.p.spare_rule = 1; EXPECT(GZ_CHK_C8_SPARE_RULE, 9);
    S.p.spare_rule = 0; EXPECT(GZ_CHK_C8_SPARE_RULE, 9);
    S.p.has_spare_rule = 0; OK();
}

/* The signer's mode (GZ_TREE_CHECK_NO_IMPORT; signer-process.md 5.11, S1-A A1a): no import builder, the
 * rules' own tree for the leaf kind, record 44 required and compared byte for byte. */
static gz_tree_verdict_t run_signer_mode(unsigned flags, int with_out)
{
    gz_tree_member_in_t in = S.in;
    gz_tree_verdict_t v;
    in.flags = flags;
    in.import_build = NULL;
    in.import_distribution = NULL;
    in.import_ctx = NULL;
    in.import_out = with_out ? &IMPORT : NULL;
    gz_tree_member_check(&in, &S.p, &TREE, &v);
    return v;
}

static void signer_mode(void)
{
    static uint8_t rec[GZ_PAYOUT_TX_MAX];
    gz_tree_verdict_t v, w;
    uint8_t txid[32], sh[32];
    size_t len, rl;
    uint32_t me;
    for (me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        w = run();   /* the program's mode, with the import */
        CHECK(w.check == GZ_CHK_OK);
        CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])PSCR, TX, sizeof TX, &len, txid, sh) == GZ_PAYOUT_OK);
        rl = gz_tree_record44(TX, len, rec, sizeof rec);
        S.p.has_distribution = 1; S.p.distribution = rec; S.p.distribution_len = rl;
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
        CHECK(v.check == GZ_CHK_OK && v.own_member == w.own_member && v.own_depth == w.own_depth && v.leave_by == w.leave_by);
        /* record 44 is all the signer compares the rebuild with: absent, or one byte off, refused */
        rec[11] ^= 1;
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1); CHECK(v.check == GZ_CHK_C2_PAYOUT_DIFFERS);
        rec[11] ^= 1;
        S.p.has_distribution = 0;
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1); CHECK(v.check == GZ_CHK_C2_PAYOUT_DIFFERS);
        S.p.has_distribution = 1;
        /* the arguments: an unknown flag, no work space, no import builder without the flag */
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT | 2u, 1); CHECK(v.check == GZ_CHK_ARGUMENT);
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 0); CHECK(v.check == GZ_CHK_ARGUMENT);
        v = run_signer_mode(0, 1); CHECK(v.check == GZ_CHK_ARGUMENT);
        /* every other check still runs: record 52 = 0 in a new design-2 proposal */
        S.p.spare_rule = 0;
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1); CHECK(v.check == GZ_CHK_C8_SPARE_RULE);
        S.p.spare_rule = 1;
        /* the program's path always runs the import, whatever flags its caller left (fix round 1 of #316):
         * without record 44 the signer's mode refuses, the import's accepts */
        S.p.has_distribution = 0;
        S.in.flags = GZ_TREE_CHECK_NO_IMPORT;
        v = run();
        CHECK(v.check == GZ_CHK_OK && S.in.flags == 0);
        S.p.has_distribution = 1;
    }
    /* an INTERIM round in the signer's mode */
    scenario(4, 2);
    w = run();
    v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
    CHECK(w.check == GZ_CHK_OK && v.check == GZ_CHK_OK && v.own_member == w.own_member && v.leave_by == w.leave_by);
}

/* G43, rule 180 in the signer's mode: the signer process runs the same check with no import to compare with,
 * so a payout that is not the member's own computation is refused there too, by that rule and reason. As in
 * payout_cross_check: one aggregation at a time given back wrong, 15 in a row that only this check uses. */
static void payout_cross_check_signer_mode(void)
{
    static uint8_t rec[GZ_PAYOUT_TX_MAX];
    gz_tree_crypto_t lies = CR;
    gz_tree_verdict_t v;
    uint8_t txid[32], sh[32];
    size_t len;
    int total, k, first, refused;
    lies.agg_tweak = w_agg;
    scenario_d2(4, 2);
    CHECK(gz_payout_tx(&PAY, &PAY.p[0], (const uint8_t(*)[34])PSCR, TX, sizeof TX, &len, txid, sh) == GZ_PAYOUT_OK);
    S.p.has_distribution = 1; S.p.distribution = rec; S.p.distribution_len = gz_tree_record44(TX, len, rec, sizeof rec);
    S.in.crypto = &lies;
    agg_calls = 0;
    v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
    /* Kills xc-hook-not-counted. */
    CHECK(v.check == GZ_CHK_OK && ran_has(&v, GZ_RULE_TREE_C2_PAYOUT_CROSS_CHECK));
    total = agg_calls;
    for (k = 0, first = -1, refused = 0; k < total; k++) {
        agg_calls = 0; wrong_agg_at = k;
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
        wrong_agg_at = -1;
        if (v.check != GZ_CHK_C2_PAYOUT_CROSS_CHECK) continue;
        if (first < 0) first = k;
        CHECK(k == first + refused);
        refused++;
        CHECK(v.reason == GZ_REASON_UNSAFE && v.at >= 0);
    }
    /* Kills xc-hook-not-in-signer. */
    CHECK(refused == 15);
    S.in.crypto = &CR;
}

/* solo-1 (docs/design-2026-12/SOLO-TREE.md 6; messages.md 7.2 records 54 and 56): until the switch (solo-6)
 * no member accepts record 54, and record 56 is refused in every proposal (MT-79), each reason 9 before any
 * nonce; a new design-2 proposal still needs record 52 = 1 (today's rule). */
static void solo_records_refused(void)
{
    static const uint8_t zeros[4] = {0, 0, 0, 0}, ones[4] = {1, 1, 0, 0};
    gz_tree_verdict_t v;
    /* design 2: rule 1, signed; with record 54 = 1 beside it, or 54 alone (the solo tree's own form), refused */
    scenario_d2(4, 2);
    v = run();
    CHECK(v.check == GZ_CHK_OK && S.p.funding_amount == 407019);
#ifdef GZ_SOLO_TEST_BUILD
    /* the test builds' own copy: record 54 sends the proposal to the solo tree's checks, which refuse record 52
     * beside it (C8, the tree form) and then this leaf-pair proposal's funding, which is not R_S(root). Every
     * case of the lock below is still refused, none signed: solo_switch() has the proposals that pass. */
    S.p.has_leaf_form = 1; S.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_spare_rule = 0; EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
#else
    S.p.has_leaf_form = 1; S.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_spare_rule = 0; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
#endif
    S.p.leaf_form = 0; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.leaf_form = 2; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    /* record 56, all zeros (every member solo) or not, with or without 54: refused */
    S.p.has_leaf_form = 0; S.p.leaf_form = 0; S.p.has_spare_rule = 1; S.p.spare_rule = 1;
    S.p.has_slot_kinds = 1; S.p.slot_kinds = zeros; S.p.n_slot_kinds = 4; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.slot_kinds = ones; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_leaf_form = 1; S.p.leaf_form = 1; S.p.has_spare_rule = 0; S.p.slot_kinds = zeros; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    /* neither: today's rule decides (record 52 = 1 required) */
    S.p.has_leaf_form = 0; S.p.leaf_form = 0; S.p.has_slot_kinds = 0; S.p.slot_kinds = NULL; S.p.n_slot_kinds = 0;
    EXPECT(GZ_CHK_C8_SPARE_RULE, 9);
    S.p.has_spare_rule = 1; OK();
    /* INTERIM: record 54 refused, and record 56 */
    scenario(4, 2);
    OK();
    S.p.has_leaf_form = 1; S.p.leaf_form = 1; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_leaf_form = 0; S.p.has_slot_kinds = 1; S.p.slot_kinds = zeros; S.p.n_slot_kinds = 4; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_slot_kinds = 0; S.p.slot_kinds = NULL; S.p.n_slot_kinds = 0; OK();
    /* a later purpose (2 to 4) carrying record 54: refused whatever else it holds */
    S.p.purpose = 2; S.p.has_leaf_form = 1; S.p.leaf_form = 1;
    v = run();
    CHECK(v.check != GZ_CHK_OK && v.reason == 9);
    S.p.purpose = 1; S.p.has_leaf_form = 0; S.p.leaf_form = 0; OK();
}

/* solo-1: the saved form (SOLO-TREE.md 2's table; journal.md 9.4): which tree a saved proposal is, and its
 * builder version, from its records alone; records that match no row are refused (fail closed). */
static void solo_saved_form(void)
{
    static const uint8_t zeros[4] = {0, 0, 0, 0};
    gz_tree_proposal_t p;
    uint8_t form, rule;
    uint32_t ver;
    memset(&p, 0, sizeof p);
    /* the four rows */
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_INTERIM, &form, &ver) == 1 && form == GZ_TREE_FORM_INTERIM && ver == 1);
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 1 && form == GZ_TREE_FORM_D2_RULE0 && ver == 1);
    p.has_spare_rule = 1; p.spare_rule = 1;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 1 && form == GZ_TREE_FORM_D2_RULE1 && ver == 2);
    p.spare_rule = 0;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 1 && form == GZ_TREE_FORM_D2_RULE0 && ver == 1);
    p.has_spare_rule = 0; p.spare_rule = 0; p.has_leaf_form = 1; p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 1 && form == GZ_TREE_FORM_SOLO && ver == 3);
    /* no row: 52 and 54; 54 with 56; 54 of another value; 54 or 56 under INTERIM; 56 alone; 52 = 2 */
    form = 9; ver = 9;
    p.has_spare_rule = 1; p.spare_rule = 1;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 0 && form == GZ_TREE_FORM_NONE && ver == 0);
    p.has_spare_rule = 0; p.spare_rule = 0; p.has_slot_kinds = 1; p.slot_kinds = zeros; p.n_slot_kinds = 4;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 0);
    p.has_slot_kinds = 0; p.slot_kinds = NULL; p.n_slot_kinds = 0; p.leaf_form = 2;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 0);
    p.leaf_form = 0;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 0);
    p.leaf_form = 1;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_INTERIM, &form, &ver) == 0);
    p.has_leaf_form = 0; p.leaf_form = 0; p.has_slot_kinds = 1; p.slot_kinds = zeros; p.n_slot_kinds = 4;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_INTERIM, &form, &ver) == 0);
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 0);
    p.has_slot_kinds = 0; p.slot_kinds = NULL; p.n_slot_kinds = 0; p.has_spare_rule = 1; p.spare_rule = 2;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_D2, &form, &ver) == 0);
    /* record 52 under INTERIM, of either value: no row */
    p.spare_rule = 0;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_INTERIM, &form, &ver) == 0 && form == GZ_TREE_FORM_NONE && ver == 0);
    p.spare_rule = 1;
    CHECK(gz_tree_saved_form(&p, GZ_TREE_PROFILE_INTERIM, &form, &ver) == 0 && form == GZ_TREE_FORM_NONE && ver == 0);
    p.spare_rule = 2;
    CHECK(gz_tree_saved_form(NULL, GZ_TREE_PROFILE_D2, &form, &ver) == 0 && gz_tree_saved_form(&p, 0, NULL, &ver) == 0);
    /* until solo-4 a saved factory whose proposal carries record 54 does not load: the rebuild's rule refuses
     * it (the node's sg_build_in and the signer's hold both start there), and nothing is built */
    memset(&p, 0, sizeof p);
    p.has_leaf_form = 1; p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_proposal_rule(&p, GZ_TREE_PROFILE_D2, &rule) == 0);
    p.has_leaf_form = 0; p.has_slot_kinds = 1; p.slot_kinds = zeros; p.n_slot_kinds = 4;
    CHECK(gz_tree_proposal_rule(&p, GZ_TREE_PROFILE_D2, &rule) == 0);
    p.has_slot_kinds = 0; p.slot_kinds = NULL; p.n_slot_kinds = 0;
    CHECK(gz_tree_proposal_rule(&p, GZ_TREE_PROFILE_D2, &rule) == 1 && rule == GZ_TREE_SPARE_RULE_0);
    /* the builder version a start compares (journal.md 9.4): above this software's own (2 until solo-4) is
     * "needs newer software", 3 included; a version that disagrees with the saved records is a mismatch */
#ifdef GZ_SOLO_TEST_BUILD
    /* the test builds' own copy: version 3, its mark; 4 is newer software's */
    CHECK(GZ_TREE_BUILDER_VERSION_MAX == 3 && gz_tree_solo_copy() == 3);
    CHECK(gz_tree_builder_version_check(1, 1) == GZ_TREE_V_OK && gz_tree_builder_version_check(2, 2) == GZ_TREE_V_OK);
    CHECK(gz_tree_builder_version_check(3, 3) == GZ_TREE_V_OK && gz_tree_builder_version_check(4, 4) == GZ_TREE_V_NEWER);
    CHECK(gz_tree_builder_version_check(3, 1) == GZ_TREE_V_MISMATCH && gz_tree_builder_version_check(1, 3) == GZ_TREE_V_MISMATCH);
    CHECK(gz_tree_builder_version_check(4, 3) == GZ_TREE_V_NEWER && gz_tree_builder_version_check(3, 4) == GZ_TREE_V_NEWER);
#else
    CHECK(GZ_TREE_BUILDER_VERSION_MAX == 2);
    CHECK(gz_tree_builder_version_check(1, 1) == GZ_TREE_V_OK && gz_tree_builder_version_check(2, 2) == GZ_TREE_V_OK);
    CHECK(gz_tree_builder_version_check(3, 3) == GZ_TREE_V_NEWER && gz_tree_builder_version_check(4, 4) == GZ_TREE_V_NEWER);
    CHECK(gz_tree_builder_version_check(3, 1) == GZ_TREE_V_NEWER && gz_tree_builder_version_check(1, 3) == GZ_TREE_V_NEWER);
#endif
    CHECK(gz_tree_builder_version_check(1, 2) == GZ_TREE_V_MISMATCH && gz_tree_builder_version_check(2, 1) == GZ_TREE_V_MISMATCH);
    CHECK(gz_tree_builder_version_check(0, 1) == GZ_TREE_V_MISMATCH && gz_tree_builder_version_check(1, 0) == GZ_TREE_V_MISMATCH);
    /* no saved version and records that name no row: never a match */
    CHECK(gz_tree_builder_version_check(0, 0) == GZ_TREE_V_MISMATCH);
}

static gz_tree_t HT;
static gz_payouts_t HPAY;
static uint8_t HREC44[GZ_PAYOUT_TX_MAX], HBUF[GZ_PAYOUT_TX_MAX];

static gz_tree_d2_host_in_t h1_in(void)
{
    gz_tree_d2_host_in_t h;
    memset(&h, 0, sizeof h);
    h.outer = &S.outer; h.tip = TIP; h.consts = SIG; h.funding_deadline_blocks = 36; h.lstock_delay = 0;
    h.payout_scripts = (const uint8_t(*)[34])PSCR; h.crypto = &CR;
    h.tree = &HT; h.payouts = &HPAY;
    h.rec44 = HREC44; h.rec44_cap = sizeof HREC44; h.buf = HBUF; h.buf_cap = sizeof HBUF;
    return h;
}

/* scenario_d2's proposal with every design-2 field the host sets wiped, then
 * the host's builder. */
static gz_d2h_err_t h1_propose(void)
{
    gz_tree_d2_host_in_t h = h1_in();
    S.p.end_height = 0; S.p.fixed_levels = 0; S.p.tree_feerate = 0; S.p.lstock_delay = 0;
    S.p.payout_scripts = NULL; S.p.n_payout_scripts = 0; S.p.has_distribution = 0; S.p.distribution = NULL;
    S.p.distribution_len = 0; S.p.n_tiers = 0; S.p.tier_sizes[0] = 0;
    S.p.has_spare_rule = 0; S.p.spare_rule = 0;   /* record 52: the host's to set (B0-3) */
    return gz_tree_d2_propose(&h, &S.p);
}

/* Each output of payout `py`'s bytes: every one a member's payout script in
 * member order, then the 240-sat P2A; nothing else (no host output). Returns
 * what member `m` is paid (0: not among them) and adds every output to *sum. */
static uint64_t h1_paid(const gz_payout_t *py, uint32_t m, uint64_t *sum, uint64_t *fee)
{
    size_t len, i, sl;
    gz_tx_info_t ti;
    uint64_t amt, got = 0, out = 0;
    const uint8_t *sc;
    uint8_t txid[32], sh[32];
    static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};
    if (!py || gz_payout_tx(&HPAY, py, (const uint8_t(*)[34])PSCR, TX, sizeof TX, &len, txid, sh) != GZ_PAYOUT_OK
        || !gz_tx_parse(TX, len, &ti) || ti.n_out != (size_t)py->count + 1 || ti.locktime != S.p.end_height) {
        CHECK(0);
        return 0;
    }
    for (i = 0; i < ti.n_out; i++) {
        CHECK(gz_tx_output(TX, len, &ti, i, &amt, &sc, &sl));
        out += amt;
        if (i == py->count) { CHECK(sl == 4 && memcmp(sc, P2A, 4) == 0 && amt == 240); continue; }
        CHECK(sl == 34 && memcmp(sc, PSCR[py->first + i], 34) == 0);
        if (py->first + i == m) got = amt;
    }
    *sum += out;
    *fee = py->spent_amount - out;
    return got;
}

static const gz_payout_t *h1_on(uint8_t kind, int node, uint32_t vout)
{
    uint32_t k;
    for (k = 0; k < HPAY.n; k++)
        if (HPAY.p[k].kind == kind && HPAY.p[k].node == node && (node < 0 || HPAY.p[k].vout == vout)) return &HPAY.p[k];
    return NULL;
}

static void d2_h1(void)
{
    gz_tree_verdict_t v;
    gz_tree_d2_host_in_t h;
    uint32_t me, n, k;
    uint64_t sum, fee, got;
    uint8_t rec44[GZ_PAYOUT_TX_MAX];
    size_t rec44_len;
    static gz_tree_t T2;
    static gz_payouts_t P2;
    /* T1-4 at R = 100: every member accepts the host's proposal, and every
     * amount is DESIGN-2-BUILD.md 1.4's to the satoshi. */
    for (me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        CHECK(h1_propose() == GZ_D2H_OK);
        v = run();
        if (v.check != GZ_CHK_OK) printf("H1 T1-4 member %u: %s at %d\n", me, gz_chk_name(v.check), (int)v.at);
        CHECK(v.check == GZ_CHK_OK && v.own_member == me - 1);
    }
    CHECK(S.p.funding_amount == 407019 && S.p.has_spare_rule == 1 && S.p.spare_rule == GZ_TREE_SPARE_RULE_1);
    /* E: tip + F + lifetime + wind-down + 184 at D = 2 (terms.md 4.5). */
    CHECK(S.p.fixed_levels == 2 && S.p.end_height == TIP + 36 + 144 + 36 + 184);
    CHECK(S.p.lstock_delay == 144 && S.p.tree_feerate == 100 && S.p.n_payout_scripts == 4 && S.p.has_distribution);
    CHECK(S.p.n_tiers == 1 && S.p.tier_sizes[0] == (uint32_t)HT.n_nodes + HPAY.n && HT.n_nodes == 11);
    /* 1 distribution + 2 root-output payouts + 4 depth-1 payouts + 4 kickoff payouts (B0-1) + 4 channel + 4 spare */
    CHECK(HPAY.n == 19);
    /* The distribution (rule 1, terms.md T8): 101,689 to the first member,
     * 101,688 to each other, fee 26 and the 240-sat anchor; the host 0. */
    sum = 0;
    CHECK(h1_paid(h1_on(GZ_PAYOUT_DISTRIBUTION, -1, 0), 0, &sum, &fee) == 101689 && fee == 26);
    for (k = 1; k < 4; k++) { uint64_t s2 = 0; CHECK(h1_paid(h1_on(GZ_PAYOUT_DISTRIBUTION, -1, 0), k, &s2, &fee) == 101688); }
    CHECK(sum == 407019 - 26);                          /* 406,753 to the members + the anchor */
    /* The root's outputs: each a two-member payout of 203,381, 101,562 each, fee 17. */
    for (k = 0; k < 2; k++) {
        const gz_payout_t *py = h1_on(GZ_PAYOUT_TREE, 0, k);
        sum = 0;
        CHECK(py && py->count == 2 && py->spent_amount == 203381);
        CHECK(h1_paid(py, py->first, &sum, &fee) == 101562 && h1_paid(py, py->first + 1, &sum, &fee) == 101562);
        CHECK(fee == 17);
    }
    /* Each depth-1 kickoff's output into a leaf kickoff: 101,562, fee 13. */
    for (k = 0; k < 4; k++) {
        int st = HT.leaf_state[k], lk = HT.node[st].parent, up = HT.node[lk].parent;
        const gz_payout_t *py = h1_on(GZ_PAYOUT_TREE, up, HT.node[lk].parent_vout);
        sum = 0;
        /* the kickoff payout (B0-1): 101,309 less fee 13 and the anchor, 101,056, to member k alone */
        {
            const gz_payout_t *kp = h1_on(GZ_PAYOUT_TREE, lk, 0);
            uint64_t s3 = 0;
            CHECK(kp && kp->count == 1 && kp->spent_amount == 101309 && h1_paid(kp, k, &s3, &fee) == 101056 && fee == 13);
            CHECK(h1_on(GZ_PAYOUT_TREE, lk, 1) == NULL);                       /* none on its anchor */
        }
        CHECK(py && py->count == 1 && py->spent_amount == 101562 && h1_paid(py, k, &sum, &fee) == 101309 && fee == 13);
        /* channel 100,253 and spare 799 (S_min): the channel payout 100,000 = channel_sat, the spare's 546, fee 13 */
        CHECK(HT.node[st].out_amount[0] == 100253 && HT.node[st].out_amount[1] == 799);
        CHECK(h1_paid(h1_on(GZ_PAYOUT_CHANNEL, st, 0), k, &sum, &fee) == 100000 && fee == 13);
        CHECK(h1_paid(h1_on(GZ_PAYOUT_SPARE, st, 1), k, &sum, &fee) == 546 && fee == 13);
    }
    /* Record 44 is the distribution's lock time and outputs. */
    {
        size_t len;
        uint8_t txid[32], sh[32];
        CHECK(gz_payout_tx(&HPAY, &HPAY.p[0], (const uint8_t(*)[34])PSCR, TX, sizeof TX, &len, txid, sh) == GZ_PAYOUT_OK);
        rec44_len = gz_tree_record44(TX, len, rec44, sizeof rec44);
        CHECK(rec44_len && S.p.distribution_len == rec44_len && memcmp(S.p.distribution, rec44, rec44_len) == 0);
        CHECK(tr_rd_be32(rec44) == S.p.end_height);
    }

    /* Every T1 shape from 3 to 16 members, the first and the last member. */
    for (n = 3; n <= 16; n++) {
        uint32_t who[2] = {1, n};
        for (k = 0; k < 2; k++) {
            scenario_d2(n, who[k]);
            CHECK(h1_propose() == GZ_D2H_OK);
            v = run();
            if (v.check != GZ_CHK_OK) printf("H1 n=%u me=%u: %s at %d\n", n, who[k], gz_chk_name(v.check), (int)v.at);
            CHECK(v.check == GZ_CHK_OK);
        }
    }
    /* R = 1,000 and 10,000 sat/kvB: P(R) 365 and 1,490, the channel payout still channel_sat. */
    {
        static const uint32_t RATES[2] = {1000, 10000};
        static const uint64_t RES[2] = {365, 1490};
        for (k = 0; k < 2; k++) {
            scenario_d2(4, 3);
            S.outer.tree_feerate = RATES[k]; reseal();
            S.cond.max_tree_feerate = 0;
            if (gz_tree_params_rule(&S.outer, 4, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &S.prm) != GZ_TREE_P_OK) abort();
            S.p.funding_amount = S.prm.funding_amount; refund();
            CHECK(h1_propose() == GZ_D2H_OK);
            v = run();
            CHECK(v.check == GZ_CHK_OK);
            CHECK(gz_tree_payout_reserve(RATES[k]) == RES[k] && HT.node[HT.leaf_state[2]].out_amount[0] == 100000 + RES[k]);
            sum = 0;
            got = h1_paid(h1_on(GZ_PAYOUT_CHANNEL, HT.leaf_state[2], 0), 2, &sum, &fee);
            /* channel_sat + the rounding between P(R)'s 125 vB and the payout's 124 (rev2nd175 N2) */
            CHECK(got == 100000 + (RATES[k] * 125 + 999) / 1000 - (RATES[k] * 124 + 999) / 1000);
            CHECK(got == (k == 0 ? 100001u : 100010u));
        }
    }

    /* Each rule switched off shows the loss. */
    /* P(R) off: the host funds the INTERIM amount. The builder refuses it;
     * sent anyway, the member refuses (C8 funding rule), and that tree's
     * channel payout would pay 253 sat below channel_sat. */
    scenario_d2(4, 2);
    {
        gz_tree_params_t ip;
        gz_tree_build_in_t bi;
        static uint8_t keys[GZ_TREE_MAX_MEMBERS][33];
        CHECK(gz_tree_params(&S.outer, 4, &ip) == GZ_TREE_P_OK && ip.funding_amount == 804835 - 4 * 2 * 253);
        S.p.funding_amount = ip.funding_amount; refund();
        CHECK(h1_propose() == GZ_D2H_FUNDING);
        S.p.funding_amount = S.prm.funding_amount; refund();
        CHECK(h1_propose() == GZ_D2H_OK);
        S.p.funding_amount = ip.funding_amount; refund();
        EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
        d2_bi(&bi, keys, GZ_TREE_PROFILE_D2);
        bi.funding_amount = ip.funding_amount;
        bi.spare_rule = GZ_TREE_SPARE_RULE_0;          /* rule 0's split of that funding: the loss shown */
        CHECK(gz_tree_build(&bi, &CR, &T2) == GZ_TREE_B_OK && gz_tree_payouts(&T2, S.p.end_height, 100, &P2) == GZ_PAYOUT_OK);
        for (k = 0; k < P2.n; k++)
            if (P2.p[k].kind == GZ_PAYOUT_CHANNEL && P2.p[k].first == 1)
                CHECK(gz_payout_amount(&P2, &P2.p[k], 1) == 100000 - 253);
    }
    /* E's placement (terms.md 4.5): 178, 184 and 190 blocks after the end of
     * the wind-down at D = 1, 2, 3. Off (the INTERIM rule, E = tip + lifetime
     * + wind-down), a silent member the host forces at the end of the
     * wind-down still has its spare unswept when its 100,000-sat spare
     * payout becomes valid at E: the host loses it. */
    {
        uint32_t wd = TIP + 36 + 144 + 36;
        CHECK(gz_tree_d2_place_end(TIP, 36, &S.outer, 1, 144, &SIG) == wd + 178);
        CHECK(gz_tree_d2_place_end(TIP, 36, &S.outer, 2, 144, &SIG) == wd + 184);
        CHECK(gz_tree_d2_place_end(TIP, 36, &S.outer, 3, 144, &SIG) == wd + 190);
        CHECK(gz_tree_d2_place_end(TIP, 36, &S.outer, 2, 0, &SIG) == wd + 184);    /* S 0: 144 */
        /* the host's last forced member: its path and commitment confirmed
         * by wd + (B - 1) + (D + 3) A + M_host, its spare swept S blocks
         * later; the payouts are valid from E */
        CHECK(wd + (SIG.B - 1) + 5 * SIG.A + SIG.M_host + 144 == gz_tree_d2_place_end(TIP, 36, &S.outer, 2, 144, &SIG));
        CHECK(TIP + 144 + 36 < wd);                     /* the INTERIM E: before the wind-down even ends */
        CHECK(gz_tree_d2_place_end(0, 36, &S.outer, 2, 144, &SIG) == 0);
        CHECK(gz_tree_d2_place_end(500000000u - 400, 36, &S.outer, 2, 144, &SIG) == 0);   /* E would be 500,000,000 */
        CHECK(gz_tree_d2_place_end(500000000u - 401, 36, &S.outer, 2, 144, &SIG) == 499999999u);
        /* and the member's record-24 bounds accept the placement, with the
         * member's tip up to 12 blocks behind the host's */
        CHECK(gz_tree_d2_end_height(wd + 184, TIP, 2, 144, &S.outer, &S.cond) == GZ_CHK_OK);
        CHECK(gz_tree_d2_end_height(wd + 184, TIP - 12, 2, 144, &S.outer, &S.cond) == GZ_CHK_OK);
        CHECK(gz_tree_d2_end_height(wd + 184, TIP - 13, 2, 144, &S.outer, &S.cond) == GZ_CHK_C8_END_HIGH);
    }
    /* The payouts left out of the tier (the INTERIM tier): refused (C6). */
    scenario_d2(4, 2);
    CHECK(h1_propose() == GZ_D2H_OK);
    S.p.tier_sizes[0] = HT.n_nodes; EXPECT(GZ_CHK_C6_TIERS, 9);
    /* Record 44 not the distribution: refused. */
    scenario_d2(4, 2);
    CHECK(h1_propose() == GZ_D2H_OK);
    HREC44[S.p.distribution_len - 1] ^= 1; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1);
    /* Record 64 off: the member refuses a proposal without the scripts. */
    scenario_d2(4, 2);
    CHECK(h1_propose() == GZ_D2H_OK);
    S.p.payout_scripts = NULL; S.p.n_payout_scripts = 0; EXPECT(GZ_CHK_C2_PAYOUTS_MISSING, 1);
    /* The host refuses scripts no member signs: not P2TR (a P2WPKH-sized
     * script), two equal. */
    scenario_d2(4, 2);
    PSCR[1][0] = 0x00; CHECK(h1_propose() == GZ_D2H_SCRIPTS);
    scenario_d2(4, 2);
    memcpy(PSCR[3], PSCR[2], 34); CHECK(h1_propose() == GZ_D2H_SCRIPTS);
    /* R below the relay floor; no tip; no terms tree; arguments. */
    scenario_d2(4, 2);
    S.outer.tree_feerate = 99; CHECK(h1_propose() == GZ_D2H_FEERATE); S.outer.tree_feerate = 100;
    h = h1_in(); h.tip = 0; CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_END);
    h = h1_in(); h.buf_cap = GZ_PAYOUT_TX_MAX - 1; CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_BUFFER);
    h = h1_in(); h.rec44_cap = 4; CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_BUFFER);
    h = h1_in(); h.payout_scripts = NULL; CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_ARGUMENT);
    h = h1_in(); CHECK(gz_tree_d2_propose(&h, NULL) == GZ_D2H_ARGUMENT);
    S.p.n_participants = 3; h = h1_in(); CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_ARGUMENT);
    S.p.n_participants = 5;
    h = h1_in(); h.lstock_delay = 0x10000; CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_ARGUMENT);
    S.outer.shapes[0].max_members = 3; S.outer.n_shapes = 1;
    h = h1_in(); CHECK(gz_tree_d2_propose(&h, &S.p) == GZ_D2H_TERMS);
}

/* G1 (signing-round.md 5): under design 2 the one tier holds every node and
 * then every payout, and the C7 digest covers the payouts, so that it is the
 * digest the engine records for the items it signs. */
static void d2_g1(void)
{
    static gz_tree_exposure_t x[1];
    static gz_payouts_t P2;
    static uint8_t buf[GZ_PAYOUT_TX_MAX];
    uint8_t nodes_only[32], d2[32], other[32], txid[32], sh[32];
    uint32_t kinds[5] = {0}, k, me;
    size_t len;
    gz_tree_verdict_t v;
    for (me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        v = run();
        CHECK(v.check == GZ_CHK_OK);
        /* the tier: the 7 nodes of T1-4, then its payouts: 1 distribution, 2 + 4 tree, 4 channel, 4 spare */
        memset(kinds, 0, sizeof kinds);
        for (k = 0; k < PAY.n; k++) kinds[PAY.p[k].kind]++;
        CHECK(PAY.p[0].kind == GZ_PAYOUT_DISTRIBUTION && kinds[GZ_PAYOUT_DISTRIBUTION] == 1 && kinds[GZ_PAYOUT_CHANNEL] == 4 &&
              kinds[GZ_PAYOUT_SPARE] == 4 && kinds[GZ_PAYOUT_TREE] == PAY.n - 9u && PAY.n > 9);
        CHECK(S.p.tier_sizes[0] == (uint32_t)TREE.n_nodes + PAY.n);
        /* the digest: nodes and payouts, not the nodes alone */
        CHECK(gz_tree_d2_digest(&TREE, &PAY, (const uint8_t(*)[34])PSCR, S.outer.chain, S.p.funding_txid, S.p.funding_vout,
                                S.p.funding_amount, S.parts, S.p.n_participants, buf, sizeof buf, d2));
        gz_tree_digest(&TREE, S.outer.chain, S.p.funding_txid, S.p.funding_vout, S.p.funding_amount, S.parts,
                       S.p.n_participants, nodes_only);
        CHECK(memcmp(v.tree_digest, d2, 32) == 0 && memcmp(v.tree_digest, nodes_only, 32) != 0);
        ref_d2_digest(d2);                                 /* and 7.12 as written, apart from the library */
        CHECK(memcmp(v.tree_digest, d2, 32) == 0);
    }
    /* C6 (reason 9): the tier must count the payouts; switched off (the nodes only) it is refused. */
    scenario_d2(4, 2);
    S.p.tier_sizes[0] = TREE.n_nodes; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.tier_sizes[0] = (uint32_t)TREE.n_nodes + PAY.n - 1; EXPECT(GZ_CHK_C6_TIERS, 9);   /* one payout fewer */
    S.p.tier_sizes[0] += 2; EXPECT(GZ_CHK_C6_TIERS, 9);                                    /* one more */
    S.p.tier_sizes[0]--; OK();
    /* C7 (reason 11): an exposure of the nodes-only digest on this outpoint is another tree. */
    v = run();
    gz_tree_digest(&TREE, S.outer.chain, S.p.funding_txid, S.p.funding_vout, S.p.funding_amount, S.parts,
                   S.p.n_participants, nodes_only);
    memcpy(x[0].funding.txid, S.p.funding_txid, 32); x[0].funding.vout = S.p.funding_vout;
    memcpy(x[0].tree_digest, v.tree_digest, 32);
    S.in.exposures = x; S.in.n_exposures = 1; OK();
    memcpy(x[0].tree_digest, nodes_only, 32); EXPECT(GZ_CHK_C7_OTHER_TREE, 11);
    /* Another member's payout script changes no row of this member's checks but changes the
     * digest: the same tree with other payouts is another tree on this outpoint. */
    memcpy(x[0].tree_digest, v.tree_digest, 32);
    payout_script(40, PSCR[3]); EXPECT(GZ_CHK_C7_OTHER_TREE, 11);
    S.in.n_exposures = 0; OK();
    payout_script(4, PSCR[3]); S.in.n_exposures = 1; OK();
    S.in.n_exposures = 0;
    /* Every payout counts, not only those on the member's path: member 4's channel payout,
     * which member 2 does not sign, with another tweak, gives another digest. */
    P2 = PAY;
    for (k = 0; k < P2.n; k++)
        if (P2.p[k].kind == GZ_PAYOUT_CHANNEL && P2.p[k].first == 3) P2.p[k].tweak[0] ^= 1;
    CHECK(gz_tree_d2_digest(&TREE, &P2, (const uint8_t(*)[34])PSCR, S.outer.chain, S.p.funding_txid, S.p.funding_vout,
                            S.p.funding_amount, S.parts, S.p.n_participants, buf, sizeof buf, other));
    CHECK(memcmp(other, v.tree_digest, 32) != 0);
    /* A payout set built for another member count is not this tree's: refused whether it
     * counts more members (every payout still builds) or fewer, and no digest is written. */
    P2 = PAY;
    CHECK(P2.n_members == TREE.n_members);
    P2.n_members = TREE.n_members + 1;
    memset(other, 0xa5, sizeof other);
    CHECK(!gz_tree_d2_digest(&TREE, &P2, (const uint8_t(*)[34])PSCR, S.outer.chain, S.p.funding_txid, S.p.funding_vout,
                             S.p.funding_amount, S.parts, S.p.n_participants, buf, sizeof buf, other));
    for (k = 0; k < 32; k++) CHECK(other[k] == 0xa5);
    for (k = 0; k < P2.n; k++)                        /* the refusal is the digest's own: each payout builds */
        CHECK(gz_payout_tx(&P2, &P2.p[k], (const uint8_t(*)[34])PSCR, buf, sizeof buf, &len, txid, sh) == GZ_PAYOUT_OK);
    P2.n_members = TREE.n_members - 1;
    CHECK(!gz_tree_d2_digest(&TREE, &P2, (const uint8_t(*)[34])PSCR, S.outer.chain, S.p.funding_txid, S.p.funding_vout,
                             S.p.funding_amount, S.parts, S.p.n_participants, buf, sizeof buf, other));
    /* Fail closed: a buffer too small for a payout's bytes, or no payouts. */
    CHECK(!gz_tree_d2_digest(&TREE, &PAY, (const uint8_t(*)[34])PSCR, S.outer.chain, S.p.funding_txid, S.p.funding_vout,
                             S.p.funding_amount, S.parts, S.p.n_participants, buf, 100, other));
    CHECK(!gz_tree_d2_digest(&TREE, NULL, (const uint8_t(*)[34])PSCR, S.outer.chain, S.p.funding_txid, S.p.funding_vout,
                             S.p.funding_amount, S.parts, S.p.n_participants, buf, sizeof buf, other));
    /* INTERIM is unchanged: the nodes alone, in the tier and in the digest. */
    scenario(4, 2);
    v = run();
    CHECK(v.check == GZ_CHK_OK && S.p.tier_sizes[0] == TREE.n_nodes);
    gz_tree_digest(&TREE, S.outer.chain, S.p.funding_txid, S.p.funding_vout, S.p.funding_amount, S.parts,
                   S.p.n_participants, nodes_only);
    CHECK(memcmp(v.tree_digest, nodes_only, 32) == 0);
}

/* C4 (DESIGN-2-BUILD.md 4.1; safety-rule.md 12): at signing, a design-2
 * tree whose payouts C2 rebuilt is derived design 2, and the opening split
 * may credit the member; the same lobby signed by an INTERIM member never
 * may. The verdict's profile is what C11 writes (tree_profile). */
static void d2_c4_signing(void)
{
    gz_tree_verdict_t v;
    uint32_t me;
    for (me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        v = run();
        CHECK(v.check == GZ_CHK_OK && v.profile == GZ_PROFILE_DESIGN2);
        S.in.opening_credit_sat = 50000;
        v = run();
        CHECK(v.check == GZ_CHK_OK && v.profile == GZ_PROFILE_DESIGN2);
        S.in.opening_credit_sat = 0;
    }
    /* INTERIM: profile 1, and any opening credit refused (zb_balance, reason 1) */
    scenario(4, 2);
    v = run();
    CHECK(v.check == GZ_CHK_OK && v.profile == GZ_PROFILE_INTERIM);
    S.in.opening_credit_sat = 1;
    v = run();
    CHECK(v.check == GZ_CHK_ZB_BALANCE && v.reason == GZ_REASON_UNSAFE && v.profile == GZ_PROFILE_INTERIM);
    S.in.opening_credit_sat = 0;
}

#ifdef GZ_SOLO_TEST_BUILD
/* ---- the switch, in the test builds' own copy of core/tree alone (SOLO-SWITCHES.md 7, step 7: rows 3, 4 and 5) ---- */

/* scenario_d2's lobby with the funding the solo tree asks, R_S(root), and every field the host sets wiped; then the
 * host's solo builder. */
static gz_d2h_err_t solo_propose(void)
{
    gz_tree_d2_host_in_t h = h1_in();
    if (gz_tree_params_solo(&S.outer, S.n, &S.prm) != GZ_TREE_P_OK) return GZ_D2H_TERMS;
    S.p.funding_amount = S.prm.funding_amount;
    refund();
    S.p.end_height = 0; S.p.fixed_levels = 0; S.p.tree_feerate = 0; S.p.lstock_delay = 0;
    S.p.payout_scripts = NULL; S.p.n_payout_scripts = 0; S.p.has_distribution = 0; S.p.distribution = NULL;
    S.p.distribution_len = 0; S.p.n_tiers = 0; S.p.tier_sizes[0] = 0;
    S.p.has_spare_rule = 1; S.p.spare_rule = 1;   /* the host's to take away */
    S.p.has_leaf_form = 0; S.p.leaf_form = 0;     /* and to set */
    return gz_tree_solo_propose(&h, &S.p);
}

/* Every satoshi of the funding, by the payouts the host built: what the distribution pays member m. */
static uint64_t solo_share(uint32_t m, uint64_t *fee)
{
    uint64_t sum = 0;
    return h1_paid(h1_on(GZ_PAYOUT_DISTRIBUTION, -1, 0), m, &sum, fee);
}

static void solo_switch(void)
{
    static const uint8_t zeros[4] = {0, 0, 0, 0};
    static gz_tree_t T2;
    static uint8_t rec[GZ_PAYOUT_TX_MAX];
    gz_tree_verdict_t v;
    gz_tree_d2_host_in_t h;
    gz_tree_params_t pair;
    uint32_t me, k, E;
    uint64_t fee = 0, c, paid;
    uint8_t swap[34];
    /* Honest, T1 at 4 members: the host proposes the solo tree and every member signs it. 10 items: 3 tree
     * transactions, the distribution, 2 tree payouts and 4 channel payouts. Kills solo-propose-52-left,
     * solo-propose-no-54, solo-member-not-reached and solo-cross-form-pair. */
    EXPECT_SOLO_RAN = 1;
    for (me = 1; me <= 4; me++) {
        scenario_d2(4, me);
        CHECK(solo_propose() == GZ_D2H_OK);
        v = run();
        if (v.check != GZ_CHK_OK) printf("solo T1-4 member %u: %s at %d\n", me, gz_chk_name(v.check), (int)v.at);
        CHECK(v.check == GZ_CHK_OK && v.own_member == me - 1 && v.profile == GZ_PROFILE_SOLO);
        CHECK(ran_solo(&v));                                   /* kills solo-member-ran-dropped */
        CHECK(v.own_depth == S.prm.depth[me - 1] && v.leave_by == gz_exit_leave_by(S.p.end_height, v.own_depth, v.own_depth + 3u, &SIG));
    }
    CHECK(S.p.has_leaf_form == 1 && S.p.leaf_form == GZ_TREE_LEAF_FORM_SOLO && !S.p.has_spare_rule && !S.p.has_slot_kinds);
    CHECK(S.p.lstock_delay == 144 && S.p.tree_feerate == 100 && S.p.fixed_levels == S.prm.D && S.p.n_payout_scripts == 4);
    CHECK(HT.leaf_form == GZ_TREE_LEAF_FORM_SOLO && HT.n_nodes == 3 && HPAY.n == 7 && S.p.n_tiers == 1 && S.p.tier_sizes[0] == 10);
    /* the funding is R_S(root), below the leaf pair's R1(root) for the same terms; every channel exactly c */
    c = S.outer.channel_sat + gz_tree_payout_reserve(S.p.tree_feerate);
    CHECK(gz_tree_params_rule(&S.outer, 4, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &pair) == GZ_TREE_P_OK);
    CHECK(S.p.funding_amount == S.prm.funding_amount && S.prm.capacity == c && S.p.funding_amount < pair.funding_amount);
    for (k = 0; k < 4; k++) {
        uint8_t txid[32];
        uint32_t vout = 9;
        uint64_t amount = 0;
        CHECK(gz_tree_solo_channel(&HT, k, txid, &vout, &amount) && amount == c);
    }
    /* E: the least placement, tip + F + lifetime + wind-down + (B - 1) + (D + 1) A + M_host (exit.md 4.4a). Kills
     * solo-place-end-d3 and solo-place-end-m. */
    E = TIP + 36 + S.outer.lifetime_blocks + S.outer.winddown_blocks + (SIG.B - 1) + (S.prm.D + 1u) * SIG.A + SIG.M_host;
    CHECK(S.p.end_height == E && gz_tree_solo_place_end(TIP, 36, &S.outer, S.prm.D, &SIG) == E);   /* kills solo-place-end-b and solo-place-end-no-f */
    CHECK(gz_tree_solo_place_end(0, 36, &S.outer, S.prm.D, &SIG) == 0);                             /* kills solo-place-end-tip0 */
    /* never a unix time: the last height below 500,000,000 is placed, the next is not. Kills solo-place-end-unix. */
    CHECK(gz_tree_solo_place_end(500000000u - (E - TIP), 36, &S.outer, S.prm.D, &SIG) == 0);
    CHECK(gz_tree_solo_place_end(500000000u - (E - TIP) - 1u, 36, &S.outer, S.prm.D, &SIG) == 499999999u);
    /* the distribution pays the members the whole funding but its fee and the anchor; the host 0 */
    paid = 0;
    for (k = 0; k < 4; k++) paid += solo_share(k, &fee);
    CHECK(paid + fee + 240 == S.p.funding_amount && solo_share(0, &fee) >= solo_share(1, &fee) && solo_share(3, &fee) >= c - 240);

    /* Honest, a large lobby: 23 members, 67 items (22 tree transactions; the distribution, a tree payout on each
     * of the 21 outputs into a node below the root's, and 23 channel payouts), the first, a middle and the last
     * member. */
    for (me = 1; me <= 23; me += 11) {
        scenario_d2(23, me);
        CHECK(solo_propose() == GZ_D2H_OK);
        v = run();
        if (v.check != GZ_CHK_OK) printf("solo 23 members, member %u: %s at %d\n", me, gz_chk_name(v.check), (int)v.at);
        CHECK(v.check == GZ_CHK_OK && v.own_member == me - 1 && v.profile == GZ_PROFILE_SOLO);
    }
    CHECK(HT.n_nodes == 22 && HPAY.n == 45 && S.p.tier_sizes[0] == 67);

    /* ---- the host's own refusals (row 3) ---- */
    scenario_d2(4, 2);
    CHECK(solo_propose() == GZ_D2H_OK);
    h = h1_in();
    /* the leaf pair's funding amount under the solo proposal: refused, nothing proposed. Kills solo-host-funding-any. */
    S.p.funding_amount = pair.funding_amount; refund();
    CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_FUNDING);
    S.p.funding_amount = S.prm.funding_amount + 1; refund();
    CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_FUNDING);
    S.p.funding_amount = S.prm.funding_amount; refund();
    CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_OK);
    /* another spare delay than the default; a rate below 100; three members' lobby of two */
    h.lstock_delay = 143; CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_ARGUMENT);   /* kills solo-host-lstock-any */
    h.lstock_delay = 144; CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_OK);
    h.lstock_delay = 0;
    S.outer.tree_feerate = 99; CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_FEERATE);   /* kills solo-host-rate-any */
    S.outer.tree_feerate = 100;
    S.p.n_participants = 3; CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_ARGUMENT);
    S.p.n_participants = 5;
    memcpy(swap, PSCR[1], 34); memcpy(PSCR[1], PSCR[0], 34);
    CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_SCRIPTS);             /* two equal payout scripts */
    memcpy(PSCR[1], swap, 34);
    CHECK(gz_tree_solo_propose(NULL, &S.p) == GZ_D2H_ARGUMENT && gz_tree_solo_propose(&h, NULL) == GZ_D2H_ARGUMENT);
    CHECK(gz_tree_solo_propose(&h, &S.p) == GZ_D2H_OK);
    OK();

    /* ---- a hostile host against the member's check (rows 4 and 5): each change alone, then put back ---- */
    /* record 52 beside record 54, of either value; record 56; record 54 of another value. Kills solo-records-skipped. */
    S.p.has_spare_rule = 1; S.p.spare_rule = 1; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.spare_rule = 0; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_spare_rule = 0;
    S.p.has_slot_kinds = 1; S.p.slot_kinds = zeros; S.p.n_slot_kinds = 4; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.has_slot_kinds = 0; S.p.slot_kinds = NULL; S.p.n_slot_kinds = 0;
    S.p.leaf_form = 2; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.leaf_form = 0; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    S.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO; OK();
    /* the spare delay is not the default (a solo tree has none to delay) */
    S.p.lstock_delay = 143; EXPECT(GZ_CHK_C8_LSTOCK_DELAY, 9);
    S.p.lstock_delay = 144; OK();
    /* the funding amount, the rate and the fixed levels are the frozen terms', never the proposal's own: one
     * satoshi more or less, the leaf pair's amount, a rate a step above. Kills solo-member-funding-any,
     * solo-member-rate-any and solo-member-levels-any. */
    S.p.funding_amount += 1; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
    S.p.funding_amount -= 2; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
    S.p.funding_amount = pair.funding_amount; refund(); EXPECT(GZ_CHK_C8_FUNDING_RULE, 9);
    S.p.funding_amount = S.prm.funding_amount; refund(); OK();
    S.p.tree_feerate = 101; EXPECT(GZ_CHK_C8_FEE_RULE, 9);
    S.p.tree_feerate = 100; OK();
    S.p.fixed_levels++; EXPECT(GZ_CHK_C8_FIXED_LEVELS, 9);
    S.p.fixed_levels--; OK();
    /* E: none, a time, one too low and one too high for the member (the bounds themselves, to the block, are
     * gz_tree_solo_end_height's own cases in test_tree_solo.c). Kills solo-member-end-skipped. */
    S.p.end_height = 0; EXPECT(GZ_CHK_C8_END_ZERO, 9);
    S.p.end_height = 500000000u; EXPECT(GZ_CHK_C8_END_LOCKTIME, 9);
    S.p.end_height = TIP; EXPECT(GZ_CHK_C8_END_LOW, 9);
    S.p.end_height = E + 100000; EXPECT(GZ_CHK_C8_END_HIGH, 9);
    S.p.end_height = E;
    /* the proposal's own E again, but record 44 and the tier still name the old payouts: they are E's */
    OK();
    /* record 44: another lock time, other amounts, another script, a shorter record. Kills
     * solo-member-payouts-skipped. */
    CHECK(S.p.distribution_len > 12 && S.p.distribution_len <= sizeof rec);
    memcpy(rec, S.p.distribution, S.p.distribution_len);
    S.p.distribution = rec;
    rec[3] ^= 1; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1);                               /* the lock time */
    rec[3] ^= 1; OK();
    rec[11] ^= 1; rec[11 + 43] ^= 1; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1);           /* two members' amounts */
    rec[11] ^= 1; rec[11 + 43] ^= 1; OK();
    rec[4 + 9] ^= 1; EXPECT(GZ_CHK_C2_HOST_OUTPUT, 1);                              /* the first output's script */
    rec[4 + 9] ^= 1; OK();
    rec[S.p.distribution_len - 1] ^= 1; EXPECT(GZ_CHK_C2_HOST_OUTPUT, 1);           /* the anchor's script */
    rec[S.p.distribution_len - 1] ^= 1; OK();
    S.p.distribution_len -= 13; EXPECT(GZ_CHK_C2_PAYOUT_DIFFERS, 1);                /* the anchor left out */
    S.p.distribution_len += 13; OK();
    /* the member's own payout script is not the one its seat has in record 64; two seats' scripts exchanged */
    memcpy(swap, PSCR[1], 34); memcpy(PSCR[1], PSCR[2], 34); memcpy(PSCR[2], swap, 34);
    EXPECT(GZ_CHK_C2_OWN_SCRIPT, 128);
    memcpy(PSCR[2], PSCR[1], 34); memcpy(PSCR[1], swap, 34); OK();
    /* one tier of every item: one more, one fewer, two tiers. Kills solo-member-tier-any. */
    S.p.tier_sizes[0]++; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.tier_sizes[0] -= 2; EXPECT(GZ_CHK_C6_TIERS, 9);
    S.p.tier_sizes[0]++; S.p.n_tiers = 2; EXPECT(GZ_CHK_C6_TIERS, 9);   /* kills solo-member-tier-count */
    S.p.n_tiers = 1; OK();
    /* a member whose own minimum is above the terms' channel: it does not fit (4.2b, compared exactly). Kills
     * solo-member-own-minimum. */
    S.cond.min_own_channel_sat = S.outer.channel_sat + 1; EXPECT(GZ_CHK_C8_CHANNEL_OWN, 9);
    S.cond.min_own_channel_sat = S.outer.channel_sat; OK();
    /* the member's own fee ceiling and floor */
    S.cond.max_tree_feerate = 99; EXPECT(GZ_CHK_C8_FEE_CEILING, 9);                          /* kills solo-member-fee-ceiling */
    S.cond.max_tree_feerate = 1000; S.cond.min_tree_feerate = 101; EXPECT(GZ_CHK_C8_FEE_FLOOR, 9);   /* kills solo-member-fee-floor */
    S.cond.min_tree_feerate = 0; OK();
    /* another tree already signed on this funding output (C7) */
    {
        gz_tree_exposure_t x;
        memset(&x, 0, sizeof x);
        v = run();
        memcpy(x.funding.txid, S.p.funding_txid, 32); x.funding.vout = S.p.funding_vout;
        memcpy(x.tree_digest, v.tree_digest, 32);
        S.in.exposures = &x; S.in.n_exposures = 1; OK();
        x.tree_digest[5] ^= 1; EXPECT(GZ_CHK_C7_OTHER_TREE, 11);
        S.in.exposures = NULL; S.in.n_exposures = 0; OK();
    }
    /* the import's prefix build differs from the rules' (terms.md 4.2b step 3). Kills solo-member-prefix-skipped. */
    v = run_tampered(10);
    CHECK(v.check == GZ_CHK_C1_IMPORT_DIFFERS && v.reason == gz_tree_reason(GZ_CHK_C1_IMPORT_DIFFERS));
    v = run_tampered(5);
    CHECK(v.check == GZ_CHK_C1_IMPORT_FAILED);
    OK();
    /* the signer's mode (no import): the same proposal passes, and the same refusals stand */
    v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
    CHECK(v.check == GZ_CHK_OK && v.profile == GZ_PROFILE_SOLO);
    S.p.funding_amount += 1; refund();
    v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
    CHECK(v.check == GZ_CHK_C8_FUNDING_RULE);
    S.p.funding_amount -= 1; refund();
    /* 4.2b's receipt floor for this member count (terms.md 4.2b; D-switch7-4): at the least channel that has it the
     * host proposes and the member signs; one satoshi below, the host proposes nothing and the member refuses the
     * proposal made at the floor, its funding the lower terms'. Kills solo-host-floor-skipped; the member's row
     * is asked again by its rebuild with the same name (tests/tree/mutants.d/solo-switch.txt). */
    {
        uint64_t f;
        scenario_d2(4, 2);
        CHECK(gz_tree_params_solo(&S.outer, 4, &S.prm) == GZ_TREE_P_OK);
        for (f = 547; f < 100000 && !gz_tree_solo_floor_ok(S.prm.levels, S.prm.n_levels, 4, f, S.outer.tree_feerate); f++) {}
        CHECK(f > 547 && f < 100000);
        S.outer.channel_sat = f; S.cond.min_own_channel_sat = 546;
        reseal();
        CHECK(solo_propose() == GZ_D2H_OK);
        OK();
        S.outer.channel_sat = f - 1;
        reseal();
        CHECK(solo_propose() == GZ_D2H_TERMS);
        S.outer.channel_sat = f;
        reseal();
        CHECK(solo_propose() == GZ_D2H_OK);
        S.outer.channel_sat = f - 1;
        reseal();
        CHECK(gz_tree_params_solo(&S.outer, 4, &S.prm) == GZ_TREE_P_OK);
        S.p.funding_amount = S.prm.funding_amount; refund();
        EXPECT(GZ_CHK_C8_IMPORT_MINIMUM, 9);
        v = run_signer_mode(GZ_TREE_CHECK_NO_IMPORT, 1);
        CHECK(v.check == GZ_CHK_C8_IMPORT_MINIMUM);
    }
    /* an INTERIM lobby's member is never sent to the solo checks: record 54 is refused there as before. Kills
     * solo-member-interim-reached. */
    EXPECT_SOLO_RAN = 0;
    scenario(4, 2);
    OK();
    S.p.has_leaf_form = 1; S.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO; EXPECT(GZ_CHK_C8_TREE_FORM, 9);
    /* the member's rebuild is the solo tree byte for byte with the host's, from the proposal alone */
    EXPECT_SOLO_RAN = 1;
    scenario_d2(4, 3);
    CHECK(solo_propose() == GZ_D2H_OK);
    memcpy(&T2, &HT, sizeof T2);
    OK();
    EXPECT_SOLO_RAN = 0;
    CHECK(TREE.n_nodes == T2.n_nodes && TREE.leaf_form == GZ_TREE_LEAF_FORM_SOLO);
    for (k = 0; k < T2.n_nodes; k++)
        CHECK(TREE.node[k].tx_len == T2.node[k].tx_len && memcmp(TREE.node[k].tx, T2.node[k].tx, T2.node[k].tx_len) == 0);
}
#endif

int main(void)
{
    gz_tree_secp_crypto(test_ctx(), &CR);
    honest();
    c8a();
    terms_rechecked();
    c1_participants();
    c7_c10();
    c8_fixed();
    c8_members();
    c8_lstock();
    c8_shape_fee_funding();
    c8_heights();
    c1_funding();
    c1_import_leaves_tiers();
    crypto_and_arguments();
    identities();
    c4d_c10_c11_h1();
    d2_c1();
    d2_c2();
    d2_c3();
    d2_g1();
    d2_h1();
    d2_c4_signing();
    d2_spare_rule();
    RUN_COUNTED(payout_cross_check);
    RUN_COUNTED(signer_mode);
    RUN_COUNTED(payout_cross_check_signer_mode);
    solo_records_refused();
    solo_saved_form();
    RUN_COUNTED(zero_balance_at_signing);
    names();
#ifdef GZ_SOLO_TEST_BUILD
    RUN_COUNTED(solo_switch);
#endif
    return check_done();
}

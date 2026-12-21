/* The solo tree's end-date payout procedure (core/exit/exit_solo.c; solo-4;
 * spec/exit.md 6.4a as amended 2026-12-20; SOLO-TREE.md 6). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. Every number below is [TENTATIVE, owner to confirm] and
 * comes from gz_xso_params_default(); the figures are T1-4's at R = 100
 * sat/kvB (SOLO-TREE.md 5a, vector SOLO-RT):
 *   the channel payout: 124 vB, prepaid 13 sat, the member's output 100,000;
 *   a tree payout:      167 vB, prepaid 17 sat, the member's output 100,253;
 *   the distribution:   253 vB, prepaid 26 sat, the member's output 100,380.
 *
 * Outcomes asserted, each to the satoshi:
 *   - each preset's limits (Off, Low, Normal, High) and the advanced limits
 *     clamped to 25%; R's default 2 sat/vB and its 2 to 5 sat/vB range;
 *   - RS-1: a coinless member at 10 sat/vB signs one own-output child of
 *     exactly 2,337 and nets 97,663, no wallet input;
 *   - RS-3: with no contest the child takes exactly o(r); at 200 sat/vB under
 *     High exactly 25,000 (25%), under Normal 10,000, nothing more is spent
 *     and the payout waits (the highest child pushed again, never cheaper);
 *     a raise only after the preset's stuck blocks; Off one try then ask;
 *   - RS-3d: an occupant below r is a hold; a sibling's adequate child is no
 *     contest until two servers report it unmined for 2 blocks;
 *   - RS-3e: H is never undercut; across rises, drops and re-pins the most
 *     any child takes is H, equal to payout_hold field 10;
 *   - RS-3g: the person's preview and confirm (Y from the live conflict, the
 *     second highest of the agreeing servers; refusals spend nothing; a
 *     raised pin alerts again and the wallet does not climb; a second
 *     confirm replaces the first; a restart neither asks nor spends twice);
 *   - RS-3h: r is the second highest answer; one answer or none sends the
 *     anchor alone and leaves H unchanged; the fee cap asks;
 *   - RS-3i: a rule-1 (leaf-pair) factory never runs this procedure, so it
 *     never writes payout_hold;
 *   - RS-4 (the walk): the distribution while the funding is unspent, then
 *     the first output not spent by a confirmed path transaction, the
 *     channel payout last; another confirmed spender ends the walk;
 *   - a hold gives exactly one log entry and one alert event, and its end
 *     one resolved event; a lying single server spends nothing; the host's
 *     commitment that pays b is not bid against.
 * The real chain is tests/regtest/solo_payout_regtest.py. */
#include "../check.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/exit_solo.h"
#include "gazpacho/feecap.h"
#include "gazpacho/tree.h"
#include <string.h>

static gz_xso_params_t P;

static const gz_xso_payout_t CP = { GZ_PAYOUT_CHANNEL, { 0xc1 }, 100000, 124, 13 };
static const gz_xso_payout_t TP = { GZ_PAYOUT_TREE, { 0x71 }, 100253, 167, 17 };
static const gz_xso_payout_t DP = { GZ_PAYOUT_DISTRIBUTION, { 0xd1 }, 100380, 253, 26 };

static gz_xso_limits_t lim_of(uint8_t preset)
{
    gz_xso_setting_t s;
    gz_xso_limits_t l;
    memset(&s, 0, sizeof s);
    s.preset = preset;
    gz_xso_limits_of(&P, &s, &l);
    return l;
}

/* Three servers answering `rate`, no conflict, the wallet unlocked. */
static void obs_calm(gz_xso_obs_t *o, uint32_t tip, uint32_t rate)
{
    memset(o, 0, sizeof *o);
    o->tip = tip;
    o->n_servers = 3;
    for (int i = 0; i < 3; i++) { o->srv[i].answered = 1; o->srv[i].estimate = rate; }
    o->can_sign = 1;
}

static void conflict(gz_xso_obs_t *o, int s, uint8_t kind, uint8_t tag, uint64_t fee, uint32_t vsize)
{
    o->srv[s].conflict = kind;
    memset(o->srv[s].txid, tag, 32);
    o->srv[s].pkg_fee = fee;
    o->srv[s].pkg_vsize = vsize;
}

static int n_ev(const gz_xso_decision_t *d, uint8_t kind)
{
    int n = 0;
    for (int i = 0; i < d->n_ev; i++) n += d->ev[i].kind == kind;
    return n;
}

static int n_alerts(const gz_xso_decision_t *d)
{
    int n = 0;
    for (int i = 0; i < d->n_ev; i++) n += d->ev[i].alert;
    return n;
}

static int n_logs(const gz_xso_decision_t *d)
{
    int n = 0;
    for (int i = 0; i < d->n_ev; i++) n += d->ev[i].log;
    return n;
}

static void fresh(gz_xso_state_t *st, const gz_xso_payout_t *po)
{
    CHECK(gz_xso_init(st, GZ_TREE_LEAF_FORM_SOLO, po) == GZ_XSO_OK);
}

/* Run a tip and, for a CHILD, sign it (the txid tagged by the fee). */
static void step(const gz_xso_limits_t *l, gz_xso_state_t *st, const gz_xso_obs_t *o, gz_xso_decision_t *d)
{
    CHECK(gz_xso_tip(&P, l, st, o, d) == GZ_XSO_OK);
    if (d->action == GZ_XSO_ACT_CHILD) {
        uint8_t txid[32];
        memset(txid, 0, sizeof txid);
        memcpy(txid, &d->fee, sizeof d->fee);
        txid[31] = 0xee;
        gz_xso_child_signed(st, txid, d->fee);
    }
}

/* ---- the parameters ---------------------------------------------------------- */

static void test_params(void)
{
    gz_xso_limits_t l;
    gz_xso_setting_t s;
    CHECK(P.default_preset == GZ_XSO_NORMAL);
    CHECK(P.abs_max_share_bp == 2500);
    CHECK(P.hold_servers == 2 && P.stuck_conflict_blocks == 2);
    CHECK(P.incr_relay_sat_kvb == 1000 && P.child_vsize == 111 && P.anchor_child_vsize == 65 && P.anchor_sat == 240);
    CHECK(P.alert_unconfirmed == 0);
    /* Off: one try at the ordinary fee within 25%, then ask after 3 blocks */
    l = lim_of(GZ_XSO_OFF);
    /* Kills xso-preset-ignored */
    CHECK(l.share_bp == 2500 && l.max_sat == 0 && l.ceiling_sat_kvb == 0 && l.stuck_blocks == 3 && l.max_tries == 1);
    l = lim_of(GZ_XSO_LOW);
    CHECK(l.share_bp == 500 && l.max_sat == 5000 && l.ceiling_sat_kvb == 20000 && l.stuck_blocks == 6 && l.max_tries == 0);
    l = lim_of(GZ_XSO_NORMAL);
    CHECK(l.share_bp == 1000 && l.max_sat == 12000 && l.ceiling_sat_kvb == 50000 && l.stuck_blocks == 3 && l.max_tries == 0);
    l = lim_of(GZ_XSO_HIGH);
    CHECK(l.share_bp == 2500 && l.max_sat == 50000 && l.ceiling_sat_kvb == 200000 && l.stuck_blocks == 2 && l.max_tries == 0);
    /* an unknown preset: the default's */
    l = lim_of(9);
    CHECK(l.share_bp == 1000 && l.max_sat == 12000);
    /* advanced limits clamp to 25% */
    memset(&s, 0, sizeof s);
    s.preset = GZ_XSO_ADVANCED;
    s.advanced.share_bp = 4000;
    s.advanced.max_sat = 70000;
    s.advanced.ceiling_sat_kvb = 0;
    s.advanced.stuck_blocks = 1;
    gz_xso_limits_of(&P, &s, &l);
    /* Kills xso-advanced-ignored xso-share-unclamped */
    CHECK(l.share_bp == 2500 && l.max_sat == 70000 && l.ceiling_sat_kvb == 0 && l.stuck_blocks == 1);
    s.advanced.share_bp = 2501;
    gz_xso_limits_of(&P, &s, &l);
    CHECK(l.share_bp == 2500);
    s.advanced.share_bp = 2499;
    gz_xso_limits_of(&P, &s, &l);
    CHECK(l.share_bp == 2499);
    /* the clamp holds whatever the table says: a preset above 25% is clamped too */
    {
        gz_xso_params_t q = P;
        q.preset[GZ_XSO_HIGH].share_bp = 9000;
        memset(&s, 0, sizeof s);
        s.preset = GZ_XSO_HIGH;
        gz_xso_limits_of(&q, &s, &l);
        CHECK(l.share_bp == 2500);
    }
    /* L under the advanced limits: never above 25% of the output, at any rate */
    memset(&s, 0, sizeof s);
    s.preset = GZ_XSO_ADVANCED;
    s.advanced.share_bp = 10000;
    gz_xso_limits_of(&P, &s, &l);
    /* Kills xso-share-ignored */
    CHECK(gz_xso_auto_limit(&P, &l, &CP, 10000000) == 25000);
    /* R: default 2 sat/vB, a term in 2 to 5 */
    CHECK(P.r_default_sat_kvb == 2000 && P.r_min_sat_kvb == 2000 && P.r_max_sat_kvb == 5000);
    /* Kills xso-r-default-zero */
    CHECK(gz_xso_r_term(&P, 0) == 2000);
    CHECK(gz_xso_r_term(&P, 2000) == 2000 && gz_xso_r_term(&P, 5000) == 5000 && gz_xso_r_term(&P, 3500) == 3500);
    /* Kills xso-r-any */
    CHECK(gz_xso_r_term(&P, 1999) == 0 && gz_xso_r_term(&P, 5001) == 0 && gz_xso_r_term(&P, 100) == 0);
    /* only the solo tree */
    CHECK(gz_xso_applies(GZ_TREE_LEAF_FORM_SOLO) == 1);
    /* Kills xso-applies-any */
    CHECK(gz_xso_applies(GZ_TREE_LEAF_FORM_PAIR) == 0);
}

/* ---- fees: o(r), L, the estimate (RS-3h) ------------------------------------- */

static void test_fees(void)
{
    uint32_t r = 0;
    /* o(r) at T1-4's channel payout: the anchor-only package (189 vB, 253 sat) reaches 1,338 sat/kvB */
    /* Kills xso-anchor-enough-never */
    CHECK(gz_xso_ordinary_fee(&P, &CP, 1338) == 0);
    /* Kills xso-ceil-floor xso-ordinary-no-child xso-ordinary-prepaid-kept */
    CHECK(gz_xso_ordinary_fee(&P, &CP, 1339) == 302);
    CHECK(gz_xso_ordinary_fee(&P, &CP, 2000) == 457);       /* SOLO-TREE.md 5 */
    CHECK(gz_xso_ordinary_fee(&P, &CP, 10000) == 2337);     /* exit.md 5.10a */
    CHECK(gz_xso_ordinary_fee(&P, &CP, 20000) == 4687);
    CHECK(gz_xso_ordinary_fee(&P, &CP, 50000) == 11737);
    CHECK(gz_xso_ordinary_fee(&P, &CP, 200000) == 46987);
    CHECK(gz_xso_ordinary_fee(&P, &TP, 10000) == 2763);     /* 278 vB at 10 sat/vB less 17 */
    CHECK(gz_xso_ordinary_fee(&P, &DP, 10000) == 3614);     /* 364 vB less 26 */
    CHECK(gz_xso_ordinary_fee(&P, &CP, 0) == 0);
    /* L per preset, channel payout */
    gz_xso_limits_t lo = lim_of(GZ_XSO_LOW), no = lim_of(GZ_XSO_NORMAL), hi = lim_of(GZ_XSO_HIGH), off = lim_of(GZ_XSO_OFF);
    CHECK(gz_xso_auto_limit(&P, &lo, &CP, 10000) == 2337);
    /* Kills xso-ceiling-ignored */
    CHECK(gz_xso_auto_limit(&P, &lo, &CP, 200000) == 4687);  /* the 20 sat/vB ceiling binds */
    CHECK(gz_xso_auto_limit(&P, &no, &CP, 10000) == 2337);
    CHECK(gz_xso_auto_limit(&P, &no, &CP, 200000) == 10000); /* 10% binds */
    CHECK(gz_xso_auto_limit(&P, &hi, &CP, 200000) == 25000); /* 25% binds, below o = 46,987 */
    CHECK(gz_xso_auto_limit(&P, &hi, &CP, 300000) == 25000);
    CHECK(gz_xso_auto_limit(&P, &off, &CP, 10000) == 2337);
    CHECK(gz_xso_auto_limit(&P, &off, &CP, 200000) == 25000);
    CHECK(gz_xso_auto_limit(&P, &no, &CP, 1000) == 0);       /* the anchor alone reaches it */
    /* a tree payout: Normal's 10% of 100,253 */
    CHECK(gz_xso_auto_limit(&P, &no, &TP, 50000) == 10025);
    /* a large payout: each sat limit binds */
    {
        gz_xso_payout_t big = TP;
        big.own_amount = 1000000;
        /* Kills xso-max-sat-ignored */
        CHECK(gz_xso_auto_limit(&P, &lo, &big, 1000000) == 5000);    /* o(20 sat/vB) 5,543 > 5,000 */
        CHECK(gz_xso_auto_limit(&P, &no, &big, 1000000) == 12000);   /* o(50) 13,883 > 12,000 */
        CHECK(gz_xso_auto_limit(&P, &hi, &big, 1000000) == 50000);   /* o(200) 55,583 > 50,000 */
        /* Kills xso-person-limit-share */
        CHECK(gz_xso_person_limit(&P, &big) == 250000);
    }
    CHECK(gz_xso_person_limit(&P, &CP) == 25000);
    CHECK(gz_xso_person_limit(&P, &TP) == 25063);
    /* the estimate: the second highest answer */
    {
        uint32_t a[3] = { 5000, 1000, 2000 };
        CHECK(gz_xso_estimate(a, 3, &r) == 1 && r == 2000);
        uint32_t inflated[3] = { 2000, 2000, 900000 };
        CHECK(gz_xso_estimate(inflated, 3, &r) == 1 && r == 2000);
        uint32_t deflated[3] = { 2000, 2000, 1 };
        CHECK(gz_xso_estimate(deflated, 3, &r) == 1 && r == 2000);
        uint32_t two[2] = { 900000, 2000 };
        CHECK(gz_xso_estimate(two, 2, &r) == 1 && r == 2000);
        uint32_t one[3] = { 900000, 0, 0 };
        r = 7;
        /* Kills xso-estimate-highest */
        CHECK(gz_xso_estimate(one, 3, &r) == 0 && r == 0);
        CHECK(gz_xso_estimate(one, 0, &r) == 0);
        uint32_t ties[4] = { 3000, 3000, 3000, 100 };
        CHECK(gz_xso_estimate(ties, 4, &r) == 1 && r == 3000);
    }
}

/* ---- RS-1, RS-3: no contest ---------------------------------------------------- */

static void test_rs1(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t l = lim_of(GZ_XSO_NORMAL);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&l, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2337 && d.automatic == 1 && d.save == 1);
    CHECK(d.verdict == GZ_FC_WITHIN && d.estimate == 10000 && d.n_ev == 0);
    /* Kills xso-h-not-raised */
    CHECK(st.h == 2337 && CP.own_amount - d.fee == 97663);   /* the member nets exactly 97,663 */
    /* the next tip: the same child again, nothing new signed */
    o.tip++;
    step(&l, &st, &o, &d);
    /* Kills xso-child-fee-unkept */
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 2337 && d.save == 0);
    /* confirmed: nothing more */
    o.tip++;
    o.confirmed = 1;
    step(&l, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_NONE && st.done && st.h == 2337);
    /* locked: the anchor-only child, H unchanged, nothing signed */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    o.can_sign = 0;
    step(&l, &st, &o, &d);
    /* Kills xso-sign-locked */
    CHECK(d.action == GZ_XSO_ACT_SEND && st.h == 0 && d.save == 0);
    /* a calm market the anchor reaches: the anchor-only child */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 1000);
    step(&l, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && st.h == 0);
}

static void test_rs3(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t hi = lim_of(GZ_XSO_HIGH), no = lim_of(GZ_XSO_NORMAL);
    /* 200 sat/vB under High: exactly 25,000 (25%), with a cap that allows it */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 200000);
    o.fee_cap = 100000;
    step(&hi, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 25000 && st.h == 25000);
    /* it waits: nothing more is spent, at any later tip, in any market */
    for (uint32_t k = 1; k <= 6; k++) {
        o.tip++;
        step(&hi, &st, &o, &d);
        /* Kills xso-equal-h-again */
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 25000 && st.h == 25000);
    }
    /* the market falls: never a cheaper child (H) */
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 50000;
    o.tip += 3;
    step(&hi, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 25000 && st.h == 25000);
    /* under Normal, the default: 10,000 at 200 sat/vB; its package (10,013) is over the default
     * absolute cap (10,000), so with the default cap it is asked and never sent (D-solo4-9) */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 200000);
    step(&no, &st, &o, &d);
    /* Kills xso-cap-ignored */
    CHECK(d.action == GZ_XSO_ACT_SEND && d.verdict == GZ_FC_ASK && st.h == 0 && n_ev(&d, GZ_XSO_EV_ASK) == 1);
    fresh(&st, &CP);
    o.fee_cap = 20000;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 10000 && st.h == 10000 && d.verdict == GZ_FC_WITHIN);
}

/* A raise only after the preset's stuck blocks; never cheaper. */
static void test_raise(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL), lo = lim_of(GZ_XSO_LOW);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 2000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 457);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 20000;
    o.tip = 300002;
    step(&no, &st, &o, &d);
    /* Kills xso-raise-at-once */
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 457);    /* 1 block stuck */
    o.tip = 300003;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 457);    /* 2 */
    o.tip = 300004;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 4687 && st.h == 4687 && st.tries == 2);   /* 3: raised */
    /* falls back to 2 sat/vB: the 4,687 child again, never the 457 one */
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 2000;
    o.tip = 300010;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 4687 && st.h == 4687);
    /* Low waits 6 blocks */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 2000);
    step(&lo, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 457);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 20000;
    for (uint32_t t = 300002; t < 300007; t++) {
        o.tip = t;
        step(&lo, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 457);
    }
    o.tip = 300007;
    step(&lo, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 4687);
    /* the first child with nothing signed before goes at once, even if the anchor went first */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 1000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 10000;
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND);                    /* stuck 1 block since the first send */
    o.tip = 300004;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2337);  /* 3 blocks: the first child */
}

/* Off: one try at the ordinary fee, then ask, once. */
static void test_off(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t off = lim_of(GZ_XSO_OFF);
    int asks = 0;
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&off, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2337 && st.tries == 1);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 20000;
    for (uint32_t t = 300002; t <= 300010; t++) {
        o.tip = t;
        step(&off, &st, &o, &d);
        /* Kills xso-off-unlimited */
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);   /* never a second try */
        asks += n_ev(&d, GZ_XSO_EV_ASK);
        /* Kills xso-off-ask-at-once */
        if (t == 300004) CHECK(n_ev(&d, GZ_XSO_EV_ASK) == 1 && n_alerts(&d) == 1 && n_logs(&d) == 1);
    }
    /* Kills xso-off-ask-every-tip */
    CHECK(asks == 1 && st.h == 2337 && st.asked);
}

/* ---- RS-3h: one answer or none; the fee cap -------------------------------------- */

static void test_rs3h(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL), hi = lim_of(GZ_XSO_HIGH);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 900000);
    o.srv[1].answered = o.srv[2].answered = 0;      /* one answer, however high */
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && d.estimate == 0 && st.h == 0 && d.save == 0);
    o.srv[0].answered = 0;                          /* none */
    o.tip++;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && st.h == 0);
    /* with a child already signed, one answer pushes it again and H stays */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.fee == 2337);
    o.srv[1].answered = o.srv[2].answered = 0;
    o.srv[0].estimate = 900000;
    o.tip += 5;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 2337 && st.h == 2337);
    /* the fee cap: over it asked once, never sent, H unchanged; within a raised cap, sent */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 200000);                   /* High: 25,000 + 13 over the default 10,000 */
    step(&hi, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && d.verdict == GZ_FC_ASK && st.h == 0 && n_ev(&d, GZ_XSO_EV_ASK) == 1);
    CHECK(d.ev[0].fee == 25000);
    o.tip++;
    step(&hi, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && n_ev(&d, GZ_XSO_EV_ASK) == 0 && st.h == 0);   /* asked once */
    o.tip++;
    o.fee_cap = 25013;                              /* at the cap: sent */
    step(&hi, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 25000 && d.verdict == GZ_FC_WITHIN);
    /* one sat over: asked */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 200000);
    o.fee_cap = 25012;
    step(&hi, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && d.verdict == GZ_FC_ASK);
}

/* ---- holds: detection, one log and one alert, resolved ------------------------- */

static void test_hold_competitor(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    int holds = 0, alerts = 0, logs = 0, resolved = 0;
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
    conflict(&o, 2, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1600, 1167);
    for (uint32_t t = 300001; t <= 300005; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        holds += n_ev(&d, GZ_XSO_EV_HOLD);
        alerts += n_alerts(&d);
        logs += n_logs(&d);
        /* Kills xso-raise-while-held */
        CHECK(d.action == GZ_XSO_ACT_SEND && st.h == 0);   /* no automatic child while held */
        if (t == 300001) {
            CHECK(d.n_ev == 1 && d.ev[0].kind == GZ_XSO_EV_HOLD && d.ev[0].log && d.ev[0].alert && d.save == 1);
            CHECK(d.ev[0].tip == 300001 && d.ev[0].contest == GZ_XSO_CONTEST_COMPETITOR && d.ev[0].servers == 0x05);
            CHECK(d.ev[0].z == 1371 && d.ev[0].action == GZ_XSO_ACT_SEND);   /* 1,600 x 1000 / 1,167, the higher */
            CHECK(memcmp(d.ev[0].payout_txid, TP.txid, 32) == 0);
            /* Kills xso-first-contest-never */
            CHECK(st.recorded && st.first_contest == GZ_XSO_CONTEST_COMPETITOR && st.first_tip == 300001 && st.z == 1371);
        }
    }
    /* Kills xso-hold-every-tip */
    CHECK(holds == 1 && alerts == 1 && logs == 1 && st.live);
    /* the servers that agree change; the same txid: still one hold */
    memset(&o.srv[0], 0, sizeof o.srv[0]);
    o.srv[0].answered = 1;
    o.srv[0].estimate = 10000;
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
    o.tip = 300006;
    step(&no, &st, &o, &d);
    CHECK(d.n_ev == 0 && st.live && st.live_servers == 0x06);
    /* the conflict is gone: one resolved event, and the procedure resumes at L */
    memset(o.srv, 0, sizeof o.srv);
    for (int i = 0; i < 3; i++) { o.srv[i].answered = 1; o.srv[i].estimate = 10000; }
    o.tip = 300007;
    step(&no, &st, &o, &d);
    resolved += n_ev(&d, GZ_XSO_EV_RESOLVED);
    /* Kills xso-hold-end-silent */
    CHECK(resolved == 1 && !st.live && n_alerts(&d) == 1);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2763);
    o.tip = 300008;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RESOLVED) == 0 && n_ev(&d, GZ_XSO_EV_HOLD) == 0);
    /* the history stays: first contest and Z, never a live hold */
    CHECK(st.first_contest == GZ_XSO_CONTEST_COMPETITOR && st.z == 1371);
    /* a payout confirmed during a hold resolves it */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    o.tip++;
    o.confirmed = 1;
    step(&no, &st, &o, &d);
    /* Kills xso-resolved-silent */
    CHECK(n_ev(&d, GZ_XSO_EV_RESOLVED) == 1 && d.action == GZ_XSO_ACT_NONE && st.done);
    o.tip++;
    step(&no, &st, &o, &d);
    CHECK(d.n_ev == 0 && d.action == GZ_XSO_ACT_NONE);
    /* a hold that started after a child: the child is pushed again, never raised */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2763);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 9000, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 9000, 1167);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 50000;
    for (uint32_t t = 300002; t < 300012; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 2763 && st.h == 2763);
    }
}

/* A conflict one server alone reports: logged once, never alerted, and the
 * wallet spends exactly what it would without it. A lying server spends nothing. */
static void test_single_server(void)
{
    gz_xso_state_t st, ref;
    gz_xso_obs_t o, honest;
    gz_xso_decision_t d, dref;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    int logs = 0;
    fresh(&st, &CP);
    fresh(&ref, &CP);
    obs_calm(&honest, 300001, 2000);
    o = honest;
    o.srv[2].estimate = 900000;                    /* the liar inflates its estimate */
    conflict(&o, 2, GZ_XSO_CONTEST_COMPETITOR, 0x66, 99999, 1167);   /* and fakes a pin */
    for (uint32_t t = 300001; t <= 300008; t++) {
        o.tip = honest.tip = t;
        step(&no, &st, &o, &d);
        step(&no, &ref, &honest, &dref);
        /* Kills xso-one-server-hold */
        CHECK(d.action == dref.action && d.fee == dref.fee);
        /* Kills xso-unconfirmed-alerted */
        CHECK(n_alerts(&d) == 0 && n_ev(&d, GZ_XSO_EV_HOLD) == 0);
        logs += n_ev(&d, GZ_XSO_EV_UNCONFIRMED);
        if (t == 300001) CHECK(n_ev(&d, GZ_XSO_EV_UNCONFIRMED) == 1 && d.ev[0].log == 1 && d.ev[0].alert == 0);
    }
    /* Kills xso-unconfirmed-every-tip */
    CHECK(logs == 1 && st.h == ref.h && st.h == 457 && !st.live && st.recorded == ref.recorded && st.first_contest == 0);
    /* Kills xso-preview-no-conflict */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_NOT_HELD);
    /* the liar alone answers: the anchor alone, nothing spent */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 2000);
    o.srv[0].answered = o.srv[1].answered = 0;
    o.srv[2].estimate = 900000;
    conflict(&o, 2, GZ_XSO_CONTEST_OCCUPANT, 0x66, 99999, 1167);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_SEND && st.h == 0 && n_alerts(&d) == 0);
    /* two servers reporting different txids: neither is a hold */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 2000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x61, 5000, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x62, 5000, 1167);
    step(&no, &st, &o, &d);
    CHECK(!st.live && n_alerts(&d) == 0 && n_ev(&d, GZ_XSO_EV_UNCONFIRMED) == 1);
    /* our own child reported by two servers is no conflict */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.fee == 2337);
    {
        uint8_t mine[32];
        memset(mine, 0, sizeof mine);
        memcpy(mine, &d.fee, sizeof d.fee);
        mine[31] = 0xee;
        for (int s = 0; s < 2; s++) {
            o.srv[s].conflict = GZ_XSO_CONTEST_OCCUPANT;
            memcpy(o.srv[s].txid, mine, 32);
            o.srv[s].pkg_fee = 2350;
            o.srv[s].pkg_vsize = 235;
        }
    }
    for (uint32_t t = 300002; t < 300008; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        /* Kills xso-ours-counted xso-ring-unkept */
        CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND);
    }
}

/* RS-3d: occupants. */
static void test_occupant(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    int holds = 0;
    /* an occupant below r (a stranger's 1,000-vB child at 0.1 sat/vB on the tree payout) is a hold */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    step(&no, &st, &o, &d);
    /* Kills xso-occupant-never-hold */
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && d.ev[0].contest == GZ_XSO_CONTEST_OCCUPANT && st.h == 0);
    CHECK(st.first_contest == GZ_XSO_CONTEST_OCCUPANT && d.action == GZ_XSO_ACT_SEND);
    /* a sibling's child at or above r: no contest, nothing signed, nothing raised */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);   /* 10,071 sat/kvB >= r */
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    o.tip = 300001;
    step(&no, &st, &o, &d);
    /* Kills xso-adequate-bid xso-occupant-always-hold */
    CHECK(d.action == GZ_XSO_ACT_NONE && d.n_ev == 0 && !st.live && st.h == 0 && !st.recorded);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    /* Kills xso-stuck-at-once */
    CHECK(d.action == GZ_XSO_ACT_NONE && d.n_ev == 0 && !st.live);
    /* unmined for 2 blocks, reported alike by two servers: a hold the person can end, L unchanged */
    o.tip = 300003;
    step(&no, &st, &o, &d);
    holds += n_ev(&d, GZ_XSO_EV_HOLD);
    /* Kills xso-stuck-never */
    CHECK(holds == 1 && st.live && st.h == 0 && d.action == GZ_XSO_ACT_SEND);
    CHECK(gz_xso_auto_limit(&P, &no, &TP, 10000) == 2763);
    o.tip = 300004;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 0 && st.live);
    /* one server alone does not start the clock */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    for (uint32_t t = 300001; t < 300006; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        CHECK(!st.live && n_alerts(&d) == 0);
    }
}

/* The host's commitment that pays b is not bid against (6.4a, revssb N-L4). */
static void test_host_commitment(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    int yields = 0;
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xcc, 700, 541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xcc, 700, 541);
    o.srv[0].host_commitment = o.srv[1].host_commitment = 1;
    o.owed_known = 1;
    o.owed_sat = 97663;                            /* b = output - o(r) exactly: not bid against */
    for (uint32_t t = 300001; t < 300006; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_NONE && st.h == 0 && n_alerts(&d) == 0 && !st.live);
        yields += n_ev(&d, GZ_XSO_EV_YIELD);
    }
    /* Kills xso-yield-every-tip */
    CHECK(yields == 1);
    /* one sat less: a hold (alerted), and no automatic child either */
    fresh(&st, &CP);
    o.owed_sat = 97662;
    o.tip = 300001;
    step(&no, &st, &o, &d);
    /* Kills xso-yield-any-b */
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && st.h == 0 && d.action == GZ_XSO_ACT_SEND);
    /* b not told: a hold */
    fresh(&st, &CP);
    o.owed_known = 0;
    o.owed_sat = 100000;
    step(&no, &st, &o, &d);
    /* Kills xso-yield-untold */
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && st.h == 0);
    /* a tree payout's competitor is never "the host's commitment" */
    fresh(&st, &TP);
    o.owed_known = 1;
    o.owed_sat = 100253;
    step(&no, &st, &o, &d);
    /* Kills xso-yield-any-kind */
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_ev(&d, GZ_XSO_EV_YIELD) == 0);
}

/* ---- RS-3e: H is never undercut, under re-pins and drops ----------------------- */

static void test_rs3e(void)
{
    static const uint64_t bs[3] = { 0, 50000, 100000 };
    for (int bi = 0; bi < 3; bi++) {
        gz_xso_state_t st;
        gz_xso_obs_t o;
        gz_xso_decision_t d;
        gz_xso_limits_t hi = lim_of(GZ_XSO_HIGH);
        uint64_t most = 0, signed_min = UINT64_MAX;
        /* a market: rise 2 -> 20 -> 40 sat/vB, then down to 2 */
        static const uint32_t m[] = { 2000, 2000, 20000, 20000, 20000, 40000, 40000, 40000, 20000, 5000, 2000, 2000 };
        fresh(&st, &CP);
        for (size_t k = 0; k < sizeof m / sizeof m[0]; k++) {
            obs_calm(&o, 300001 + (uint32_t)k, m[k]);
            o.fee_cap = 100000;
            o.owed_known = 1;
            o.owed_sat = bs[bi];
            /* the host re-pins after every eviction from tip 4 to 8, a new txid each time */
            if (k >= 4 && k <= 8) {
                conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, (uint8_t)(0x30 + k), 300 + 50 * k, 1167);
                conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, (uint8_t)(0x30 + k), 300 + 50 * k, 1167);
                o.srv[0].host_commitment = o.srv[1].host_commitment = 1;
            }
            step(&hi, &st, &o, &d);
            if (d.action == GZ_XSO_ACT_CHILD) {
                CHECK(d.fee >= st.h || d.fee == st.h);
                if (d.fee < signed_min) signed_min = d.fee;
                CHECK(d.fee <= gz_xso_person_limit(&P, &CP));
            }
            if (st.child_fee > most) most = st.child_fee;
        }
        /* the children signed: 457 at 2 sat/vB, then 4,687 at 20 after 2 stuck blocks; none during the re-pins */
        CHECK(st.h == 4687 && most == st.h && signed_min == 457);
        /* the host rebroadcasts the member's highest evicted child after fees fall: it takes at most H */
        CHECK(CP.own_amount - st.h == 95313);
    }
}

/* ---- RS-3g: the person's choice --------------------------------------------- */

static void test_rs3g(void)
{
    gz_xso_state_t st, back;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv, pv2;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t rid[16], rid2[16], scope[32], scope2[32], rec[256];
    size_t n;
    memset(rid, 0x11, sizeof rid);
    memset(rid2, 0x22, sizeof rid2);
    memset(scope, 0x5c, sizeof scope);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    /* no hold: not_held, nothing spent */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_NOT_HELD);
    /* the host's commitment pinned with a 1,000-vB child: two servers, different package fees */
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 6000, 1541);
    step(&no, &st, &o, &d);
    CHECK(st.live && st.h == 0);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK);
    /* Y per server: fee + 235 (the incremental fee on 235 vB) - 13: 5,222 and 6,222; Y the second highest */
    /* Kills xso-y-highest xso-y-no-incr */
    CHECK(pv.has_y && pv.y == 5222 && pv.ordinary == 2337 && pv.limit == 25000 && pv.possible);
    CHECK(pv.z == 3893 && pv.estimate == 10000 && pv.servers == 0x03 && pv.contest == GZ_XSO_CONTEST_COMPETITOR);
    CHECK(pv.tip == 300001);
    /* nothing above L is spent without a confirm */
    o.tip = 300001;
    /* refusals spend nothing */
    {
        gz_xso_state_t keep = st;
        /* Kills xso-confirm-other-amount */
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 5221, rid, &d) == GZ_XSO_MISMATCH);
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 25001, rid, &d) == GZ_XSO_MISMATCH);
        gz_xso_obs_t later = o;
        later.tip = 300002;
        /* Kills xso-confirm-stale */
        CHECK(gz_xso_confirm(&P, &st, &later, &pv, 5222, rid, &d) == GZ_XSO_EXPIRED);
        gz_xso_obs_t gone = o;
        memset(&gone.srv[0], 0, sizeof gone.srv[0]);
        /* Kills xso-confirm-unheld */
        CHECK(gz_xso_confirm(&P, &st, &gone, &pv, 5222, rid, &d) == GZ_XSO_NOT_HELD);
        gz_xso_obs_t locked = o;
        locked.can_sign = 0;
        /* Kills xso-confirm-locked */
        CHECK(gz_xso_confirm(&P, &st, &locked, &pv, 5222, rid, &d) == GZ_XSO_NO_SIGN);
        CHECK(memcmp(&keep, &st, sizeof st) == 0);
    }
    /* the confirm: exactly Y, the person's (not automatic), field 12 raised and saved */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 5222, rid, &d) == GZ_XSO_OK);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 5222 && d.automatic == 0 && d.save == 1);
    CHECK(st.chosen == 5222 && st.h == 0 && memcmp(st.request_id, rid, 16) == 0);
    {
        uint8_t txid[32];
        memset(txid, 0x99, sizeof txid);
        gz_xso_child_signed(&st, txid, 5222);
    }
    /* the next tip: the chosen child again, nothing climbed */
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 5222 && d.n_ev == 0);
    /* a restart after the confirm: neither asked again nor spent twice */
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    CHECK(n > 0);
    fresh(&back, &CP);
    CHECK(gz_xso_hold_decode(rec, n, scope2, &back) == 1 && memcmp(scope, scope2, 32) == 0);
    /* Kills xso-encode-no-contest */
    CHECK(back.chosen == 5222 && back.h == 0 && back.first_contest == GZ_XSO_CONTEST_COMPETITOR && back.z == st.z);
    step(&no, &back, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 5222 && n_ev(&d, GZ_XSO_EV_HOLD) == 1);   /* the hold alerted again once, nothing signed */
    o.tip = 300003;
    step(&no, &back, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 5222 && d.n_ev == 0);
    /* the pin raised above the chosen amount: the alert returns, the wallet does not climb */
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 8000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 8000, 1541);
    o.tip = 300004;
    step(&no, &st, &o, &d);
    /* Kills xso-raised-never */
    CHECK(n_ev(&d, GZ_XSO_EV_RAISED) == 1 && n_alerts(&d) == 1 && d.action == GZ_XSO_ACT_RESEND && d.fee == 5222);
    o.tip = 300005;
    step(&no, &st, &o, &d);
    /* Kills xso-raised-every-tip */
    CHECK(d.n_ev == 0 && d.fee == 5222);
    /* a second confirm replaces the first and field 12 holds the higher */
    CHECK(gz_xso_preview(&P, &st, &o, &pv2) == GZ_XSO_OK && pv2.y == 8222);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv2, 8222, rid2, &d) == GZ_XSO_OK && d.fee == 8222 && st.chosen == 8222);
    CHECK(memcmp(st.request_id, rid2, 16) == 0);
    /* Y above 25%: possible false, not_possible */
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 40000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 40000, 1541);
    o.tip = 300006;
    step(&no, &st, &o, &d);
    /* Kills xso-preview-possible */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && !pv.possible && pv.y == 40222);
    /* Kills xso-confirm-over-limit */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 40222, rid, &d) == GZ_XSO_NOT_POSSIBLE);
    /* fewer than two fee answers: no Y; any amount 1..25% the person enters */
    o.srv[0].answered = 0;
    o.srv[1].answered = 0;
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && !pv.has_y && pv.possible && pv.estimate == 0);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 0, rid, &d) == GZ_XSO_MISMATCH);
    /* Kills xso-confirm-free-unbounded */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 25001, rid, &d) == GZ_XSO_MISMATCH);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 9000, rid, &d) == GZ_XSO_OK && d.fee == 9000 && st.chosen == 9000);
    /* a lower confirm never lowers field 12 */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK);
    /* Kills xso-chosen-lowered */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 100, rid, &d) == GZ_XSO_OK && d.fee == 100 && st.chosen == 9000);
    /* a stuck adequate child (RL-1): two servers, 2 blocks: the preview offers Y; no automatic child above L */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 2000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 700, 278);   /* 2,518 sat/kvB >= r = 2,000 */
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 700, 278);
    for (uint32_t t = 300001; t <= 300003; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
    }
    CHECK(st.live && st.h == 0);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.has_y && pv.y == 961);   /* 700 + 278 - 17 */
}

/* ---- the record (journal.md 9.1, payout_hold) --------------------------------- */

static void test_record(void)
{
    gz_xso_state_t st, back;
    uint8_t scope[32], sc[32], rec[256];
    size_t n;
    memset(scope, 0x42, sizeof scope);
    fresh(&st, &TP);
    st.recorded = 1;
    st.first_contest = GZ_XSO_CONTEST_OCCUPANT;
    st.first_tip = 300009;
    st.z = 1234;
    st.h = 2763;
    st.chosen = 5000;
    memset(st.request_id, 0x77, 16);
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    CHECK(n > 0 && gz_xso_hold_encode(scope, &st, rec, n - 1) == 0);
    fresh(&back, &TP);
    CHECK(gz_xso_hold_decode(rec, n, sc, &back) == 1);
    CHECK(back.recorded && back.first_contest == GZ_XSO_CONTEST_OCCUPANT && back.first_tip == 300009 && back.z == 1234);
    /* Kills xso-decode-no-try */
    CHECK(back.h == 2763 && back.chosen == 5000 && back.tries == 1 && back.child_fee == 5000);
    CHECK(memcmp(back.request_id, st.request_id, 16) == 0 && memcmp(sc, scope, 32) == 0);
    /* never lowered by a record read later */
    back.h = 9000;
    back.z = 5000;
    /* Kills xso-decode-h-lowered xso-decode-z-lowered */
    CHECK(gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.h == 9000 && back.z == 5000 && back.chosen == 5000);
    /* another payout's record: refused */
    fresh(&back, &CP);
    /* Kills xso-decode-other-payout */
    CHECK(gz_xso_hold_decode(rec, n, sc, &back) == 0);
    /* corrupt: truncated, an unknown even field, a contest out of range */
    fresh(&back, &TP);
    CHECK(gz_xso_hold_decode(rec, n - 1, sc, &back) == 0);
    {
        uint8_t ext[300];
        memcpy(ext, rec, n);
        ext[n] = 16;            /* an unknown even field: refused */
        ext[n + 1] = 1;
        ext[n + 2] = 0;
        /* Kills xso-decode-even-unknown */
        CHECK(gz_xso_hold_decode(ext, n + 3, sc, &back) == 0);
        ext[n] = 17;            /* odd: skipped */
        fresh(&back, &TP);
        CHECK(gz_xso_hold_decode(ext, n + 3, sc, &back) == 1 && back.h == 2763);
    }
    st.first_contest = 3;
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &TP);
    /* Kills xso-decode-bad-contest */
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 0);
    /* kept while the factory lives, like every exit record (journal.md 9.1) */
    CHECK(GZ_XSO_REC_HOLD == 0x0007002eu && gz_xe_keep_record(GZ_XSO_REC_HOLD, 0) == 1 && gz_xe_keep_record(GZ_XSO_REC_HOLD, 1) == 0);
    /* a rule-1 factory never gets a state, so never a record (RS-3i) */
    CHECK(gz_xso_init(&back, GZ_TREE_LEAF_FORM_PAIR, &CP) == GZ_XSO_ARGUMENT);
    CHECK(gz_xso_init(&back, 0, &CP) == GZ_XSO_ARGUMENT);
    {
        gz_xso_payout_t spare = CP;
        spare.kind = GZ_PAYOUT_SPARE;
        CHECK(gz_xso_init(&back, GZ_TREE_LEAF_FORM_SOLO, &spare) == GZ_XSO_ARGUMENT);
        spare = CP;
        spare.own_amount = 0;
        CHECK(gz_xso_init(&back, GZ_TREE_LEAF_FORM_SOLO, &spare) == GZ_XSO_ARGUMENT);
    }
}

static void test_log_text(void)
{
    gz_xso_event_t ev;
    char buf[256];
    size_t n;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_XSO_EV_HOLD;
    ev.tip = 300001;
    memset(ev.payout_txid, 0xab, 32);
    ev.payout_txid[0] = 0x01;
    ev.contest = GZ_XSO_CONTEST_COMPETITOR;
    ev.z = 1371;
    ev.servers = 0x05;
    ev.action = GZ_XSO_ACT_SEND;
    n = gz_xso_log_text(&ev, buf, sizeof buf);
    CHECK(n > 0 && n < sizeof buf && buf[n] == 0);
    CHECK(strcmp(buf, "exit_payout_held tip=300001 payout="
                      "ababababababababababababababababababababababababababababababab01"
                      " contest=competitor z=1371 servers=0x05 action=send fee=0") == 0);
    /* Kills xso-log-truncated-ok */
    CHECK(gz_xso_log_text(&ev, buf, 20) == 0);
    ev.kind = GZ_XSO_EV_RESOLVED;
    ev.contest = GZ_XSO_CONTEST_OCCUPANT;
    ev.action = GZ_XSO_ACT_CHILD;
    ev.fee = 2763;
    n = gz_xso_log_text(&ev, buf, sizeof buf);
    CHECK(n > 0 && strncmp(buf, "exit_payout_hold_resolved ", 26) == 0 && strstr(buf, " contest=occupant ") && strstr(buf, " action=child fee=2763"));
    for (size_t i = 0; i < n; i++) CHECK(buf[i] >= 32 && buf[i] < 127);
}

/* ---- RS-4: the walk ---------------------------------------------------------- */

static void test_walk(void)
{
    size_t at = 99;
    /* T1-4: the funding output, the root's output into N.0, m1's channel output */
    uint8_t s[3] = { GZ_XSO_OUT_UNSPENT, GZ_XSO_OUT_UNSPENT, GZ_XSO_OUT_UNSPENT };
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_DUE && at == 0);      /* the distribution */
    s[0] = GZ_XSO_OUT_PATH;
    /* Kills xso-walk-path-paid */
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_DUE && at == 1);      /* the root output's payout */
    s[1] = GZ_XSO_OUT_PATH;
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_DUE && at == 2);      /* the channel payout (a sibling's exit) */
    s[2] = GZ_XSO_OUT_PAID;
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_PAID && at == 2);     /* paid exactly 100,000 */
    s[2] = GZ_XSO_OUT_ELSEWHERE;
    /* Kills xso-walk-elsewhere-due */
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_ENDED && at == 2);    /* the host's forcing paid b */
    s[0] = GZ_XSO_OUT_PAID;
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_PAID && at == 0);     /* the distribution paid */
    s[0] = GZ_XSO_OUT_PATH;
    s[1] = GZ_XSO_OUT_ELSEWHERE;
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_ENDED && at == 1);
    /* the last output spent by a "path" transaction: no such thing */
    s[1] = GZ_XSO_OUT_PATH;
    s[2] = GZ_XSO_OUT_PATH;
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_BAD);
    s[2] = 9;
    CHECK(gz_xso_walk(s, 3, &at) == GZ_XSO_WALK_BAD);
    CHECK(gz_xso_walk(s, 0, &at) == GZ_XSO_WALK_BAD);
    CHECK(gz_xso_walk(NULL, 3, &at) == GZ_XSO_WALK_BAD);
}

static void test_arguments(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    CHECK(gz_xso_tip(NULL, &no, &st, &o, &d) == GZ_XSO_ARGUMENT);
    CHECK(gz_xso_tip(&P, NULL, &st, &o, &d) == GZ_XSO_ARGUMENT);
    CHECK(gz_xso_tip(&P, &no, NULL, &o, &d) == GZ_XSO_ARGUMENT);
    CHECK(gz_xso_tip(&P, &no, &st, NULL, &d) == GZ_XSO_ARGUMENT);
    CHECK(gz_xso_tip(&P, &no, &st, &o, NULL) == GZ_XSO_ARGUMENT);
    o.n_servers = GZ_XSO_MAX_SERVERS + 1;
    CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_ARGUMENT);
}

/* ---- the edges each mutant of exit_solo.c needs ------------------------------- */

static void test_edges(void)
{
    gz_xso_state_t st, back;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t scope[32], sc[32], rec[256];
    size_t n;
    {   /* r, the second highest, whatever the order. Kills xso-estimate-one */
        const uint32_t up[2] = { 1000, 3000 }, mid[3] = { 2000, 3000, 1000 };
        uint32_t r = 0;
        CHECK(gz_xso_estimate(up, 2, &r) == 1 && r == 1000);
        CHECK(gz_xso_estimate(mid, 3, &r) == 1 && r == 2000);
    }
    /* Two servers naming one txid as different contests agree on nothing: no
     * hold, the child at o(r). Kills xso-kind-not-matched */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x99, 20000, 189);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x99, 253, 189);
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 0 && !st.live && d.action == GZ_XSO_ACT_CHILD && d.fee == 2337);
    /* The host's commitment only one of the agreeing servers recognises is a
     * competitor like any other: a hold, not a yield. Kills xso-hc-any */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x55, 2000, 300);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x55, 2000, 300);
    o.srv[0].host_commitment = 1;
    o.owed_known = 1;
    o.owed_sat = 99000;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_ev(&d, GZ_XSO_EV_YIELD) == 0 && st.live && !st.yielded);
    /* Y when the conflict's package rate binds (a competitor at 105 sat/vB):
     * floor(20,000 x 235 / 189) + 1 - 13 = 24,855, within the person's 25,000.
     * Kills xso-y-no-rate */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 2000);
    for (int i = 0; i < 3; i++) conflict(&o, i, GZ_XSO_CONTEST_COMPETITOR, 0x66, 20000, 189);
    step(&no, &st, &o, &d);
    /* Kills xso-competitor-not-hold */
    CHECK(st.live && gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK);
    CHECK(pv.has_y && pv.y == 24855 && pv.possible && pv.limit == 25000);
    /* A live occupant hold goes on while the occupant stands, even once r falls
     * below it, and Z is never lowered. Kills xso-live-ends xso-z-lowered */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    for (int i = 0; i < 3; i++) conflict(&o, i, GZ_XSO_CONTEST_OCCUPANT, 0x67, 253, 189);
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && st.live && st.z == 1338);
    obs_calm(&o, 300002, 1000);
    for (int i = 0; i < 3; i++) conflict(&o, i, GZ_XSO_CONTEST_OCCUPANT, 0x67, 200, 189);
    step(&no, &st, &o, &d);
    CHECK(d.n_ev == 0 && st.live && st.z == 1338);
    /* ... and a preview after the payout confirmed finds nothing held.
     * Kills xso-preview-after-confirmed */
    o.confirmed = 1;
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_NOT_HELD);
    /* payout_hold's contest: written once; a later occupant never overwrites
     * the competitor, a steady hold saves nothing. Kills xso-first-contest-overwritten */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    for (int i = 0; i < 3; i++) conflict(&o, i, GZ_XSO_CONTEST_COMPETITOR, 0x61, 3000, 300);
    step(&no, &st, &o, &d);
    CHECK(d.save && st.first_contest == GZ_XSO_CONTEST_COMPETITOR && st.first_tip == 300001);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(!d.save && d.n_ev == 0);
    obs_calm(&o, 300003, 10000);
    for (int i = 0; i < 3; i++) conflict(&o, i, GZ_XSO_CONTEST_OCCUPANT, 0x62, 253, 189);
    step(&no, &st, &o, &d);
    CHECK(st.live && st.first_contest == GZ_XSO_CONTEST_COMPETITOR && st.first_tip == 300001);
    /* A start after a child (H read back from payout_hold) is no first try:
     * the held child goes again and a raise waits its stuck blocks.
     * Kills xso-restart-first */
    fresh(&st, &CP);
    st.h = 457;
    memset(scope, 0x42, sizeof scope);
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.child_fee == 457 && back.tries == 1);
    obs_calm(&o, 300010, 20000);
    step(&no, &back, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 457 && back.h == 457);
    o.tip = 300013;
    step(&no, &back, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 4687);
    /* A child decided but not yet signed still sets H: the same fee is never
     * decided twice. Kills xso-cheaper-than-h */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 2000);
    CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_OK && d.action == GZ_XSO_ACT_CHILD && d.fee == 457);
    o.tip = 300004;
    CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_OK && d.action != GZ_XSO_ACT_CHILD && st.h == 457);
    /* The fee cap's ask: one event per refused fee, not one per tip.
     * Kills xso-cap-ask-every-tip */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 200000);
    o.fee_cap = GZ_FC_DEFAULT_SAT;
    step(&no, &st, &o, &d);
    CHECK(d.verdict == GZ_FC_ASK && n_ev(&d, GZ_XSO_EV_ASK) == 1 && d.action == GZ_XSO_ACT_SEND);
    o.tip = 300004;
    step(&no, &st, &o, &d);
    CHECK(d.verdict == GZ_FC_ASK && d.n_ev == 0 && d.action == GZ_XSO_ACT_SEND);
    {   /* payout_hold with a first tip but no contest: refused.
         * Kills xso-decode-half-contest */
        uint8_t b4[4], b8[8];
        size_t at = 0;
        fresh(&back, &CP);
        gz_put_u32(b4, 300001);
        gz_put_u64(b8, 0);
        CHECK(gz_rec_put(rec, sizeof rec, &at, 0, scope, 32) == GZ_OK);
        CHECK(gz_rec_put(rec, sizeof rec, &at, 2, back.po.txid, 32) == GZ_OK);
        CHECK(gz_rec_put(rec, sizeof rec, &at, 6, b4, 4) == GZ_OK);
        CHECK(gz_rec_put(rec, sizeof rec, &at, 10, b8, 8) == GZ_OK);
        CHECK(gz_rec_put(rec, sizeof rec, &at, 12, b8, 8) == GZ_OK);
        CHECK(gz_xso_hold_decode(rec, at, sc, &back) == 0 && !back.recorded);
    }
    /* Read back: the chosen amount never lowered; H alone gives the held
     * child. Kills xso-decode-chosen-lowered xso-decode-no-child */
    fresh(&st, &TP);
    st.h = 2763;
    st.chosen = 5000;
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &TP);
    back.chosen = 9000;
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.chosen == 9000 && back.child_fee == 9000);
    st.chosen = 0;
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &TP);
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.child_fee == 2763 && back.chosen == 0);
}

int main(void)
{
    gz_xso_params_default(&P);
    test_params();
    test_fees();
    test_rs1();
    test_rs3();
    test_raise();
    test_off();
    test_rs3h();
    test_hold_competitor();
    test_single_server();
    test_occupant();
    test_host_commitment();
    test_rs3e();
    test_rs3g();
    test_record();
    test_log_text();
    test_walk();
    test_arguments();
    test_edges();
    return check_done();
}

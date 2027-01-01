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
        gz_xso_child_signed(&P, st, txid, d->fee);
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
    /* Kills xso-normal-sat-old xso-normal-sat-none (owner 2026-12-21: Normal's sats 10,000, the cap's default) */
    CHECK(l.share_bp == 1000 && l.max_sat == 10000 && l.ceiling_sat_kvb == 50000 && l.stuck_blocks == 3 && l.max_tries == 0);
    l = lim_of(GZ_XSO_HIGH);
    CHECK(l.share_bp == 2500 && l.max_sat == 50000 && l.ceiling_sat_kvb == 200000 && l.stuck_blocks == 2 && l.max_tries == 0);
    /* an unknown preset: the default's */
    l = lim_of(9);
    CHECK(l.share_bp == 1000 && l.max_sat == 10000);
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
    CHECK(gz_xso_auto_limit(&P, &no, &CP, 200000) == 10000); /* 10% and the 10,000 sats agree */
    CHECK(gz_xso_auto_limit(&P, &hi, &CP, 200000) == 25000); /* 25% binds, below o = 46,987 */
    CHECK(gz_xso_auto_limit(&P, &hi, &CP, 300000) == 25000);
    CHECK(gz_xso_auto_limit(&P, &off, &CP, 10000) == 2337);
    CHECK(gz_xso_auto_limit(&P, &off, &CP, 200000) == 25000);
    CHECK(gz_xso_auto_limit(&P, &no, &CP, 1000) == 0);       /* the anchor alone reaches it */
    /* a tree payout: Normal's sats (10,000, owner 2026-12-21) below its 10% of 100,253 (10,025) and o(50) 13,883 */
    CHECK(gz_xso_auto_limit(&P, &no, &TP, 50000) == 10000);
    /* Normal's 10% binds below its sats: a 90,000-sat output, o(50) 11,737 */
    {
        gz_xso_payout_t small = CP;
        small.own_amount = 90000;
        CHECK(gz_xso_auto_limit(&P, &no, &small, 200000) == 9000);
    }
    /* a large payout: each sat limit binds */
    {
        gz_xso_payout_t big = TP;
        big.own_amount = 1000000;
        /* Kills xso-max-sat-ignored */
        CHECK(gz_xso_auto_limit(&P, &lo, &big, 1000000) == 5000);    /* o(20 sat/vB) 5,543 > 5,000 */
        CHECK(gz_xso_auto_limit(&P, &no, &big, 1000000) == 10000);   /* o(50) 13,883 > 10,000 */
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
            /* Z the second highest of the agreeing servers' rates: 1,500 x 1000 / 1,167 (review B M3) */
            CHECK(d.ev[0].z == 1285 && d.ev[0].action == GZ_XSO_ACT_SEND);
            CHECK(memcmp(d.ev[0].payout_txid, TP.txid, 32) == 0);
            /* Kills xso-first-contest-never */
            CHECK(st.recorded && st.first_contest == GZ_XSO_CONTEST_COMPETITOR && st.first_tip == 300001 && st.z == 1285);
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
    /* ... once the output has been clear at every tip for 2 blocks (fix round 1, review A M3) */
    for (uint32_t t = 300007; t <= 300008; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        CHECK(st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_SEND);
    }
    o.tip = 300009;
    step(&no, &st, &o, &d);
    resolved += n_ev(&d, GZ_XSO_EV_RESOLVED);
    /* Kills xso-hold-end-silent */
    CHECK(resolved == 1 && !st.live && n_alerts(&d) == 1 && d.save == 1);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2763);
    o.tip = 300010;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RESOLVED) == 0 && n_ev(&d, GZ_XSO_EV_HOLD) == 0);
    /* the history stays: first contest and Z, never a live hold */
    CHECK(st.first_contest == GZ_XSO_CONTEST_COMPETITOR && st.z == 1285);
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
    CHECK(pv.z == 3244 && pv.estimate == 10000 && pv.servers == 0x03 && pv.contest == GZ_XSO_CONTEST_COMPETITOR);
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
        gz_xso_child_signed(&P, &st, txid, 5222);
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
    /* the live hold read back (field 18): not alerted a second time, nothing signed (review B M1) */
    CHECK(back.live && back.live_contest == GZ_XSO_CONTEST_COMPETITOR && back.live_since == 300001);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 5222 && d.n_ev == 0);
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
    /* fix round 3: a later confirm must replace the chosen 9,000 (its relay
     * increment, 235): the least is 9,235, below it refused, nothing changes.
     * Kills xso3-held-no-chosen xso3-judge-below-held xso3-judge-least-boundary */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.held == 9000 && pv.least == 9235 && pv.possible);
    {
        gz_xso_state_t keep = st;
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 6000, rid, &d) == GZ_XSO_BELOW_HELD);
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 100, rid, &d) == GZ_XSO_BELOW_HELD);
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 9234, rid, &d) == GZ_XSO_BELOW_HELD);
        CHECK(memcmp(&keep, &st, sizeof st) == 0);
    }
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 9235, rid, &d) == GZ_XSO_OK && d.fee == 9235 && st.chosen == 9235);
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
        ext[n] = 20;            /* an unknown even field (18 the last known): refused */
        ext[n + 1] = 1;
        ext[n + 2] = 0;
        /* Kills xso-decode-even-unknown */
        CHECK(gz_xso_hold_decode(ext, n + 3, sc, &back) == 0);
        ext[n] = 21;            /* odd: skipped */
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

/* ---- fix round 1 (reviews A and B of #350) ------------------------------------ */

static void tag_txid(uint8_t txid[32], uint64_t fee)
{
    memset(txid, 0, 32);
    memcpy(txid, &fee, sizeof fee);
    txid[31] = 0xee;
}

static int ours_of(const gz_xso_state_t *st, const uint8_t txid[32])
{
    for (uint32_t i = 0; i < st->n_own; i++)
        if (memcmp(st->own[i], txid, 32) == 0) return 1;
    return 0;
}

/* A competitor hold on the channel payout at r = 10 sat/vB: Y = 5,222. */
static void hold_cp(gz_xso_state_t *st, gz_xso_obs_t *o)
{
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    fresh(st, &CP);
    obs_calm(o, 300001, 10000);
    conflict(o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
    conflict(o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 6000, 1541);
    step(&no, st, o, &d);
    CHECK(st->live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
}

/* review A M1, review B H1: the confirm recomputes every figure from the live
 * state; a forged or stale preview never signs above the core's own limits. */
static void test_confirm_core(void)
{
    gz_xso_state_t st, keep;
    gz_xso_obs_t o, o2, o3;
    gz_xso_decision_t d;
    gz_xso_preview_t pv, pv2, forged;
    uint8_t rid[16];
    memset(rid, 0x33, sizeof rid);
    hold_cp(&st, &o);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.has_y && pv.y == 5222 && !pv.over_cap);
    keep = st;
    /* review A's probe: the real preview with has_y cleared and the limit raised */
    forged = pv;
    forged.has_y = 0;
    forged.limit = 99000;
    forged.possible = 1;
    /* Kills xso-confirm-pv-no-y */
    CHECK(gz_xso_confirm(&P, &st, &o, &forged, 90000, rid, &d) == GZ_XSO_MISMATCH);
    CHECK(gz_xso_confirm(&P, &st, &o, &forged, 5222, rid, &d) == GZ_XSO_MISMATCH);
    /* a forged Y */
    forged = pv;
    forged.y = 90000;
    forged.limit = 99000;
    CHECK(gz_xso_confirm(&P, &st, &o, &forged, 90000, rid, &d) == GZ_XSO_MISMATCH);
    /* a preview whose Y is not the live one, with the live amount: refused */
    forged = pv;
    forged.y = 5221;
    /* Kills xso-confirm-pv-y-trusted */
    CHECK(gz_xso_confirm(&P, &st, &o, &forged, 5222, rid, &d) == GZ_XSO_MISMATCH);
    /* Y changed within the same tip (6,222 now): the old preview is refused either way */
    o2 = o;
    conflict(&o2, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 6000, 1541);
    conflict(&o2, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 7000, 1541);
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv, 5222, rid, &d) == GZ_XSO_MISMATCH);
    /* Kills xso-confirm-amount-pv */
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv, 6222, rid, &d) == GZ_XSO_MISMATCH);
    CHECK(memcmp(&keep, &st, sizeof st) == 0);
    /* the live Y above 25% under a preview that says possible, limit 99,000 */
    o2 = o;
    conflict(&o2, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 40000, 1541);
    conflict(&o2, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 40000, 1541);
    CHECK(gz_xso_preview(&P, &st, &o2, &pv2) == GZ_XSO_OK && pv2.y == 40222 && !pv2.possible);
    forged = pv2;
    forged.possible = 1;
    forged.limit = 99000;
    /* Kills xso-confirm-y-unbounded */
    CHECK(gz_xso_confirm(&P, &st, &o2, &forged, 40222, rid, &d) == GZ_XSO_NOT_POSSIBLE);
    /* no live Y (one fee answer): review B's probe, a preview limit of 90,000 and 80,000 confirmed */
    o2 = o;
    o2.srv[0].answered = o2.srv[1].answered = 0;
    /* none held: any amount from 1. Kills xso3-least-none-held */
    CHECK(gz_xso_preview(&P, &st, &o2, &pv2) == GZ_XSO_OK && !pv2.has_y && pv2.limit == 25000 && pv2.least == 1 && pv2.possible);
    forged = pv2;
    forged.limit = 90000;
    /* Kills xso-confirm-free-pv-limit */
    CHECK(gz_xso_confirm(&P, &st, &o2, &forged, 80000, rid, &d) == GZ_XSO_MISMATCH);
    CHECK(gz_xso_confirm(&P, &st, &o2, &forged, 25001, rid, &d) == GZ_XSO_MISMATCH);
    /* a preview with a Y where the live state has none. Kills xso-confirm-free-pv-y */
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv, 5222, rid, &d) == GZ_XSO_MISMATCH);
    /* a preview of another, larger payout (limit 250,000) */
    {
        gz_xso_state_t big;
        gz_xso_payout_t bp = CP;
        gz_xso_preview_t pv3;
        bp.own_amount = 1000000;
        fresh(&big, &bp);
        CHECK(gz_xso_preview(&P, &big, &o2, &pv3) == GZ_XSO_OK && pv3.limit == 250000);
        CHECK(gz_xso_confirm(&P, &st, &o2, &pv3, 200000, rid, &d) == GZ_XSO_MISMATCH);
    }
    /* parameters cannot lift the 25%: abs_max_share_bp 10,000 still gives 25,000 */
    {
        gz_xso_params_t q = P;
        q.abs_max_share_bp = 10000;
        forged = pv2;
        forged.limit = 100000;
        CHECK(gz_xso_person_limit(&q, &CP) == 25000);
        CHECK(gz_xso_confirm(&q, &st, &o2, &forged, 80000, rid, &d) == GZ_XSO_MISMATCH);
    }
    CHECK(memcmp(&keep, &st, sizeof st) == 0);
    /* the absolute fee cap judges the person's child too: 25,000 + 13 over the default 10,000 */
    /* Kills xso-confirm-cap-ignored */
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv2, 25000, rid, &d) == GZ_XSO_OVER_CAP);
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv2, 9988, rid, &d) == GZ_XSO_OVER_CAP);   /* 10,001 */
    CHECK(memcmp(&keep, &st, sizeof st) == 0);
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv2, 9987, rid, &d) == GZ_XSO_OK && d.fee == 9987 && d.verdict == GZ_FC_WITHIN);
    o3 = o2;
    o3.fee_cap = 30000;
    CHECK(gz_xso_confirm(&P, &st, &o3, &pv2, 25000, rid, &d) == GZ_XSO_OK && d.fee == 25000 && st.chosen == 25000);
    /* fix round 3: the person chose 25,000; a new child must take 25,235, above
     * 25%: the preview says not possible and the confirm refuses alike */
    o2 = o;
    conflict(&o2, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 15000, 1541);
    conflict(&o2, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 15000, 1541);
    CHECK(gz_xso_preview(&P, &st, &o2, &pv2) == GZ_XSO_OK && pv2.y == 25235 && pv2.covered && !pv2.possible);
    CHECK(gz_xso_confirm(&P, &st, &o2, &pv2, 25235, rid, &d) == GZ_XSO_NOT_POSSIBLE);
    /* the preview says when Y is over the cap. Kills xso-preview-cap-unsaid */
    hold_cp(&st, &o);
    o2 = o;
    conflict(&o2, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 15000, 1541);
    conflict(&o2, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 15000, 1541);
    CHECK(gz_xso_preview(&P, &st, &o2, &pv2) == GZ_XSO_OK && pv2.y == 15222 && pv2.possible && pv2.over_cap);
    /* H: a confirm never signs cheaper than an automatic child decided and not yet signed */
    {
        gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
        fresh(&st, &CP);
        obs_calm(&o, 300001, 10000);
        CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_OK && d.action == GZ_XSO_ACT_CHILD && st.h == 2337 && st.child_fee == 0);
        conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x4c, 100, 1000);
        conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x4c, 100, 1000);
        o.tip = 300002;
        CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_OK && st.live);
        /* fix round 3 (review A RM3): Y is 2,337, which the held child already
         * pays: the preview says so and offers 2,572, the least that replaces
         * it; the confirm takes exactly that. Kills xso-cheaper-than-h xso3-preview-y-raw */
        CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.y == 2572 && pv.held == 2337 && pv.least == 2572);
        CHECK(pv.covered && pv.possible && !pv.over_cap);
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 2337, rid, &d) == GZ_XSO_MISMATCH);
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, 2572, rid, &d) == GZ_XSO_OK && d.fee == 2572);
    }
    /* fix round 2 (review A RM1, review B M-b): the 25% boundary on the live Y,
     * exactly. 24,779 sat / 1,541 vB gives Y = 25,001 against a limit of 25,000 */
    hold_cp(&st, &o);
    o.fee_cap = 30000;                                  /* the fee cap out of the way: the 25% refuses */
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 24779, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 24779, 1541);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.has_y && pv.y == 25001 && pv.limit == 25000);
    CHECK(!pv.possible && !pv.over_cap);
    keep = st;
    /* Kills rb-confirm-limit-plus1 */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 25001, rid, &d) == GZ_XSO_NOT_POSSIBLE);
    CHECK(memcmp(&keep, &st, sizeof st) == 0 && st.chosen == 0);
    /* one sat less: Y = 25,000, exactly 25%, is allowed */
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 24778, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 24778, 1541);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.y == 25000 && pv.possible && !pv.over_cap);
    /* Kills xr2-confirm-y-at-limit */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 25000, rid, &d) == GZ_XSO_OK && d.fee == 25000 && st.chosen == 25000);
}

/* fix round 2 (review A RM1, review B M-b): a hold ended by the person's own
 * child, which the servers then report on the output, gives exactly one
 * resolved event, after stuck_conflict_blocks, and the hold is no longer live. */
static void test_own_child_resolves(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t rid[16], mine[32];
    int resolved = 0;
    memset(rid, 0x34, sizeof rid);
    hold_cp(&st, &o);                                   /* tip 300001, Y = 5,222 */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.y == 5222);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 5222, rid, &d) == GZ_XSO_OK && d.action == GZ_XSO_ACT_CHILD);
    tag_txid(mine, 5222);
    CHECK(gz_xso_child_signed(&P, &st, mine, 5222) == 1);
    /* the person's child replaced the competitor: every server now reports it */
    for (uint32_t tp = 300002; tp <= 300006; tp++) {
        obs_calm(&o, tp, 10000);
        for (int s = 0; s < 3; s++) {
            o.srv[s].conflict = GZ_XSO_CONTEST_OCCUPANT;
            memcpy(o.srv[s].txid, mine, 32);
            o.srv[s].pkg_fee = 5235;
            o.srv[s].pkg_vsize = 235;
        }
        CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_OK);
        CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 0 && n_ev(&d, GZ_XSO_EV_UNCONFIRMED) == 0);
        resolved += n_ev(&d, GZ_XSO_EV_RESOLVED);
        if (tp < 300004) CHECK(st.live && resolved == 0);   /* clear since 300002: 2 blocks to go */
        if (tp == 300004) {
            /* Kills xr2-clear-ours-not-clear rb-clear-own-not-clear */
            CHECK(!st.live && resolved == 1 && d.save == 1);
        }
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 5222);
        CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_NOT_HELD);
    }
    CHECK(resolved == 1 && !st.live);
}

/* Report `txid` as an occupant at `fee` on 235 vB from servers 0 .. n-1. */
static void report_own(gz_xso_obs_t *o, int n, const uint8_t txid[32], uint64_t fee)
{
    for (int s = 0; s < n; s++) {
        o->srv[s].conflict = GZ_XSO_CONTEST_OCCUPANT;
        memcpy(o->srv[s].txid, txid, 32);
        o->srv[s].pkg_fee = fee;
        o->srv[s].pkg_vsize = 235;
    }
}

/* fix round 3 (review B M-c, review A RL2; D-350-9): an own child that can
 * still be mined is never forgotten. No second txid at the same fee is ever
 * recorded (the held child's bytes are pushed again), so the probes' "fresh
 * same-fee child, forgotten, then reported" cannot arise; reported later, the
 * first child is still the wallet's own: no hold, no alert, the raises go on. */
static void test_own_bounded(void)
{
    gz_xso_state_t st, keep;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t first[32], t[32];
    uint32_t k, tp;
    int raises = 0;
    /* (a) review B's probe: 300 blocks, a fresh txid at the same fee offered each block */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2337 && st.n_own == 1);
    tag_txid(first, 2337);
    for (k = 0; k < 300; k++) {
        obs_calm(&o, 300002 + k, 10000);
        report_own(&o, 2, first, 2350);
        step(&no, &st, &o, &d);
        CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);
        memset(t, 0x61, sizeof t);
        memcpy(t, &k, sizeof k);
        keep = st;
        /* never recorded, never to be broadcast. Kills xso3-signed-same-fee */
        CHECK(gz_xso_child_signed(&P, &st, t, 2337) == 0 && memcmp(&keep, &st, sizeof st) == 0);
    }
    CHECK(st.n_own == 1 && memcmp(st.own[0], first, 32) == 0);
    /* three servers report the first child while r rises from 10 to 150 sat/vB:
     * never a hold; Normal raises to 7,037 and then 10,000 (review B's control) */
    for (tp = 300400; tp < 300420; tp++) {
        uint32_t rate = 10000 + (tp - 300400) * 7000;
        obs_calm(&o, tp, rate > 150000 ? 150000 : rate);
        o.fee_cap = 20000;                              /* the fee cap out of the way */
        report_own(&o, 3, first, 2350);
        step(&no, &st, &o, &d);
        CHECK(!st.live && n_alerts(&d) == 0 && n_ev(&d, GZ_XSO_EV_HOLD) == 0);
        CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_NOT_HELD);
        if (d.action == GZ_XSO_ACT_CHILD) raises++;
    }
    CHECK(raises == 3 && st.h == 10000 && st.n_own == 4);
    /* (b) review A's probe E1: 256 tips the servers answer and none reports the
     * child (no fresh txid is made); then two report it at 30 sat/vB: still ours */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    for (tp = 300002; tp < 300002 + 256; tp++) {
        obs_calm(&o, tp, 10000);
        step(&no, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 2337 && st.n_own == 1);
    }
    obs_calm(&o, tp, 30000);
    report_own(&o, 2, first, 2350);
    step(&no, &st, &o, &d);                             /* long stuck: the raise to o(30) = 7,037 at once */
    CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_CHILD && d.fee == 7037);
    /* (c) more levels than the list holds (each a relay increment above the
     * last): the first, the cheapest, is dropped. Reported again, the held child
     * replaces it: no hold, no alert, the held child pushed (D-350-10).
     * Kills xso2-own-evict-newest xso2-own-full-refuses xso3-outbid-never
     * xso3-outbid-falls-to-none xso3-outbid-hold-anyway */
    {
        gz_xso_payout_t big = CP;
        uint8_t oldest[32];
        uint64_t fee = 0;
        uint8_t rid[16];
        big.own_amount = 1000000;
        fresh(&st, &big);
        for (k = 0; k < 300; k++) {
            fee = 100 + 235u * k;
            tag_txid(t, fee);
            if (k == 0) memcpy(oldest, t, 32);
            CHECK(gz_xso_child_signed(&P, &st, t, fee) == 1 && st.child_fee == fee);
        }
        CHECK(st.n_own == GZ_XSO_MAX_OWN && !ours_of(&st, oldest));
        tag_txid(t, 100 + 235u * 44);
        CHECK(memcmp(st.own[0], t, 32) == 0);
        obs_calm(&o, 300001, 100000);                   /* r = 100 sat/vB: the old child far below it */
        report_own(&o, 3, oldest, 113);
        step(&no, &st, &o, &d);
        CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == fee);
        /* a competitor hold now: the preview offers the least that replaces the
         * held child, and the confirm signs it; nothing refused for room */
        obs_calm(&o, 300002, 10000);
        conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
        conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 6000, 1541);
        o.fee_cap = 200000;
        step(&no, &st, &o, &d);
        CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
        CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.covered && pv.y == fee + 235 && pv.possible);
        memset(rid, 0x36, sizeof rid);
        CHECK(gz_xso_confirm(&P, &st, &o, &pv, fee + 235, rid, &d) == GZ_XSO_OK && d.fee == fee + 235);
        tag_txid(t, fee + 235);
        CHECK(gz_xso_child_signed(&P, &st, t, fee + 235) == 1 && memcmp(st.own[GZ_XSO_MAX_OWN - 1], t, 32) == 0);
    }
}

/* fix round 3 (review A RM3, review B L-c): the wallet already holds a child
 * above Y. The preview says so and offers the least that replaces the held
 * child; the confirm of the preview's own amount is never refused for a reason
 * the preview did not show. */
static void test_held_offer(void)
{
    gz_xso_state_t st, keep;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t rid[16];
    memset(rid, 0x37, sizeof rid);
    /* review A's probe: Normal signs its 10,000 at r = 60 sat/vB; later a pin at 2 sat/vB */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 60000);
    o.fee_cap = 20000;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 10000 && st.h == 10000);
    obs_calm(&o, 300002, 2000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    /* Y = 5,222 is below the held 10,000: covered; the offer is 10,235. Kills xso3-covered-never */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.has_y && pv.covered && pv.held == 10000);
    CHECK(pv.least == 10235 && pv.y == 10235 && pv.possible && pv.over_cap);
    keep = st;
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 5222, rid, &d) == GZ_XSO_MISMATCH);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 10235, rid, &d) == GZ_XSO_OVER_CAP);   /* as over_cap said */
    CHECK(memcmp(&keep, &st, sizeof st) == 0);
    o.fee_cap = 20000;
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.possible && !pv.over_cap);
    /* Kills xso3-chosen-unkept */
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 10235, rid, &d) == GZ_XSO_OK && d.fee == 10235 && st.chosen == 10235);
    /* Y exactly the held child: covered. Kills xso3-covered-strict */
    {
        gz_xso_state_t s2;
        gz_xso_preview_t p2;
        hold_cp(&s2, &o);                               /* Y = 5,222 */
        s2.h = 5222;
        CHECK(gz_xso_preview(&P, &s2, &o, &p2) == GZ_XSO_OK && p2.covered && p2.y == 5457);
        s2.h = 5221;
        CHECK(gz_xso_preview(&P, &s2, &o, &p2) == GZ_XSO_OK && !p2.covered && p2.y == 5456);
    }
    /* no Y (one fee answer) and the least above 25%: not possible, and the confirm refuses alike.
     * Kills xso3-judge-shared xso3-overcap-least */
    hold_cp(&st, &o);
    st.chosen = 24900;
    o.srv[0].answered = o.srv[1].answered = 0;
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && !pv.has_y && pv.least == 25135 && !pv.possible && pv.over_cap);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 25135, rid, &d) == GZ_XSO_MISMATCH);
    st.chosen = 9000;                                   /* least 9,235: within the cap and 25% */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.possible && !pv.over_cap);
    st.chosen = 9766;                                   /* least 10,001: 10,014 over the cap */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.possible && pv.over_cap);
    /* the property: across held children and pins, a possible preview within
     * the cap is always signed at its own y, and an impossible one never */
    for (uint64_t held = 0; held <= 30000; held += 1500) {
        for (uint64_t pin = 0; pin <= 40000; pin += 2500) {
            gz_xso_preview_t p3;
            int code;
            hold_cp(&st, &o);
            o.fee_cap = 100000;
            st.h = held > 25000 ? 25000 : held;
            st.chosen = held;
            conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, pin, 1541);
            conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, pin, 1541);
            CHECK(gz_xso_preview(&P, &st, &o, &p3) == GZ_XSO_OK && !p3.over_cap);
            code = gz_xso_confirm(&P, &st, &o, &p3, p3.y, rid, &d);
            CHECK(p3.possible ? code == GZ_XSO_OK : code == GZ_XSO_NOT_POSSIBLE);
            CHECK(p3.y >= p3.least && (held == 0 || p3.y > held));
        }
    }
}

/* fix round 3 (D-350-9, D-350-10): an automatic raise is at least the relay
 * increment above the held child, and an occupant the held child replaces is
 * no hold (it is evicted by the push), unless it stays: the stuck rule. */
static void test_step_and_outbid(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t other[32];
    /* held 2,337; o(r) 2,549 at 10.9 sat/vB is short of 2,572: no raise. Kills xso3-least-no-step */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.fee == 2337);
    obs_calm(&o, 300010, 10900);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 2337 && st.h == 2337);
    /* exactly 2,572 at 11 sat/vB: the raise goes. Kills xso3-raise-least-boundary */
    obs_calm(&o, 300011, 11000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2572 && st.h == 2572);
    /* an occupant whose replacement needs exactly the held 2,572 (2,350 on 235 vB,
     * below r): outbid, no hold, the held child pushed. Kills xso3-outbid-strict */
    obs_calm(&o, 300012, 11000);
    memset(other, 0x7c, sizeof other);
    report_own(&o, 2, other, 2350);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == 2572);
    /* one more sat: the held child no longer replaces it: a hold, alerted */
    obs_calm(&o, 300013, 11000);
    report_own(&o, 2, other, 2351);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_alerts(&d) == 1);
    /* an outbid occupant that stays 2 blocks is a hold all the same (the stuck rule) */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    for (uint32_t tp = 300002; tp <= 300004; tp++) {
        obs_calm(&o, tp, 10000);
        report_own(&o, 2, other, 1000);
        step(&no, &st, &o, &d);
        CHECK(tp < 300004 ? !st.live : (st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1));
    }
    /* none held: an occupant below r is a hold even when its figures replace
     * for nothing (a payout prepaid 500). Kills xso3-outbid-no-held */
    {
        gz_xso_payout_t rich = CP;
        rich.fee = 500;
        fresh(&st, &rich);
        obs_calm(&o, 300001, 10000);
        o.can_sign = 0;
        report_own(&o, 2, other, 0);
        step(&no, &st, &o, &d);
        CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    }
}

/* fix round 4 (review A M1 and L1, review B M-e and L-f): an occupant cannot
 * hide. Agreed on the output (any txid), excused only when EVERY agreeing
 * server's figures (package and the child's own rate) are replaced by the
 * signed held child, never a reason to raise by itself, and the stuck clock
 * runs on the output, so a rotating occupant is one continuing conflict. */
static void occ(gz_xso_obs_t *o, int s, uint8_t tag, uint64_t fee, uint32_t vsize)
{
    conflict(o, s, GZ_XSO_CONTEST_OCCUPANT, tag, fee, vsize);
}

static void test_occupant_cannot_hide(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    int holds, alerts, children, resolved;
    uint32_t k, tp;
    /* (a) review A's probe P4: held 2,337; at r = 30 a real pin of 4,000 on
     * 235 vB (Y 4,222). Server 1 lies (100 sat); the txid alternates, and on
     * some tips the two servers name different txids. A hold at the first tip,
     * exactly one alert, never a child in 28 tips.
     * Kills xso4-outbid-second */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 2337);
    holds = alerts = children = 0;
    for (k = 0; k < 28; k++) {
        obs_calm(&o, 300002 + k, 30000);
        o.fee_cap = 20000;
        occ(&o, 0, (uint8_t)(0x40 + (k & 1)), 4000, 235);
        occ(&o, 1, (uint8_t)((k & 2) ? 0x50 : 0x40 + (k & 1)), 100, 235);
        step(&no, &st, &o, &d);
        if (k == 0) CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_alerts(&d) == 1);
        holds += n_ev(&d, GZ_XSO_EV_HOLD);
        alerts += n_alerts(&d);
        children += d.action == GZ_XSO_ACT_CHILD;
        CHECK(st.live && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);
    }
    CHECK(holds == 1 && alerts == 1 && children == 0 && st.h == 2337);
    /* the same with server 0 the liar */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    obs_calm(&o, 300002, 30000);
    occ(&o, 0, 0x40, 100, 235);
    occ(&o, 1, 0x40, 4000, 235);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && d.action == GZ_XSO_ACT_RESEND);

    /* (b) review B M-e 1: a 65-vB child on the anchor at 25 sat/vB of its own
     * (1,625), its package 1,638 on 189 vB (8.7 sat/vB, below r = 10). Its
     * package figures ask only 2,024, below the held 2,337, but the held child
     * (21.05 sat/vB of its own) cannot evict it: a hold at once, and the
     * person's Y is 2,776, the least child whose own rate beats 25 sat/vB.
     * Kills xso4-own-rate-ignored xso4-own-rate-equal xso4-own-rate-gross */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    obs_calm(&o, 300002, 10000);
    occ(&o, 0, 0x51, 1638, 189);
    occ(&o, 1, 0x51, 1638, 189);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_alerts(&d) == 1);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.has_y && !pv.covered && pv.y == 2776);
    /* control: the same child at 20 sat/vB of its own (1,300): the held child
     * evicts it; no hold at once, nothing new, the held child pushed */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    obs_calm(&o, 300002, 10000);
    occ(&o, 0, 0x52, 1313, 189);
    occ(&o, 1, 0x52, 1313, 189);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);

    /* (c) review B's 33-block probe: Normal holds 10,000 (90.1 sat/vB of its
     * own); at r = 50 an occupant child on the anchor climbs 91 to 123 sat/vB
     * of its own, a new txid each block, its package below r. One hold at the
     * first block, one alert, no child. */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 60000);
    o.fee_cap = 20000;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 10000);
    holds = alerts = children = 0;
    for (k = 0; k < 33; k++) {
        uint64_t own = (91u + k) * 65u;
        obs_calm(&o, 300002 + k, 50000);
        o.fee_cap = 20000;
        occ(&o, 0, (uint8_t)(0x80 + k), own + 13, 189);
        occ(&o, 1, (uint8_t)(0x80 + k), own + 13, 189);
        step(&no, &st, &o, &d);
        if (k == 0) CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
        holds += n_ev(&d, GZ_XSO_EV_HOLD);
        alerts += n_alerts(&d);
        children += d.action == GZ_XSO_ACT_CHILD;
    }
    CHECK(st.live && holds == 1 && alerts == 1 && children == 0 && st.h == 10000);

    /* (d) review B's probe E: an occupant the held child does replace (1,000 on
     * 235 vB), a new txid every block. The clock runs on the output: a hold
     * two blocks on, never a child; its end only once the output is clear for
     * two blocks. Kills xso4-stuck-restarts xso3-outbid-falls-to-none */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    holds = alerts = children = resolved = 0;
    for (tp = 300002; tp <= 300040; tp++) {
        obs_calm(&o, tp, tp < 300020 ? 10000 : 30000);
        o.fee_cap = 20000;
        occ(&o, 0, (uint8_t)tp, 1000, 235);
        occ(&o, 1, (uint8_t)tp, 1000, 235);
        step(&no, &st, &o, &d);
        if (tp < 300004) CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);
        if (tp == 300004) CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_alerts(&d) == 1);
        holds += n_ev(&d, GZ_XSO_EV_HOLD);
        alerts += n_alerts(&d);
        children += d.action == GZ_XSO_ACT_CHILD;
    }
    CHECK(st.live && holds == 1 && alerts == 1 && children == 0);
    for (tp = 300041; tp <= 300043; tp++) {
        obs_calm(&o, tp, 30000);
        o.fee_cap = 20000;
        step(&no, &st, &o, &d);
        resolved += n_ev(&d, GZ_XSO_EV_RESOLVED);
        CHECK(tp < 300043 ? (st.live && d.action == GZ_XSO_ACT_RESEND) : (!st.live && resolved == 1));
    }
    /* gone and back: one continuing conflict, a hold at the second block (no
     * unconfirmed entry for an agreed server: kills xso4-single-agreed) */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    obs_calm(&o, 300002, 10000);
    occ(&o, 0, 0x91, 1000, 235);
    occ(&o, 1, 0x91, 1000, 235);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.n_ev == 0);
    obs_calm(&o, 300003, 10000);                        /* clear one block only */
    step(&no, &st, &o, &d);
    CHECK(!st.live);
    obs_calm(&o, 300004, 10000);
    occ(&o, 0, 0x92, 1000, 235);
    occ(&o, 1, 0x93, 1000, 235);                        /* and the two servers name different txids. Kills xso4-occ-agree-never */
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && n_alerts(&d) == 1);

    /* (e) review A L1, review B L-f: an outbid occupant while o(r) is above the
     * held child. Held 2,337; nine blocks on at r = 20 (o(r) 4,687, a raise
     * due) an occupant of 1,000 on 235 vB (Y without o(r) 1,222): not a hold
     * at once, and no raise beside it: the held child pushed.
     * Kills ra3-outbid-with-or revb3-outbid-with-or xso4-outbid-raises */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    obs_calm(&o, 300010, 20000);
    occ(&o, 0, 0x71, 1000, 235);
    occ(&o, 1, 0x71, 1000, 235);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337 && st.h == 2337);
    obs_calm(&o, 300011, 20000);                        /* still there one block on: still no raise */
    occ(&o, 0, 0x72, 1000, 235);
    occ(&o, 1, 0x72, 1000, 235);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);
    obs_calm(&o, 300012, 20000);                        /* two blocks: the stuck rule's hold */
    occ(&o, 0, 0x73, 1000, 235);
    occ(&o, 1, 0x73, 1000, 235);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && d.action == GZ_XSO_ACT_RESEND);
    /* a report whose package is no larger than the payout cannot be split into
     * the child's own figures: never outbid. Kills xso4-outbid-unsized */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    obs_calm(&o, 300002, 20000);
    occ(&o, 0, 0x74, 1000, 120);
    occ(&o, 1, 0x74, 1000, 120);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    /* review B's nit: a child decided (H raised) but not yet signed evicts
     * nothing: the same occupant is a hold at once */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    CHECK(gz_xso_tip(&P, &no, &st, &o, &d) == GZ_XSO_OK && d.action == GZ_XSO_ACT_CHILD && st.h == 2337 && st.child_fee == 0);
    obs_calm(&o, 300002, 10000);
    occ(&o, 0, 0x75, 1000, 235);
    occ(&o, 1, 0x75, 1000, 235);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);

    /* (f) Z for occupants agreed on the output: the second highest rate, so a
     * server can cause a hold but never hide one. Three servers at 10, 30 and
     * 25 sat/vB with r = 20: Z 25, an adequate bid, no contest. Two at 30 and
     * 10: Z 10, a hold. Kills xso4-occ-z-order xso4-occ-z-highest */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 20000);
    o.can_sign = 0;
    occ(&o, 0, 0xa1, 2350, 235);
    occ(&o, 1, 0xa2, 7050, 235);
    occ(&o, 2, 0xa3, 5875, 235);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_NONE);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 20000);
    o.can_sign = 0;
    occ(&o, 0, 0xa2, 7050, 235);
    occ(&o, 1, 0xa1, 2350, 235);
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    /* a competitor agreed beside an agreed adequate occupant: the competitor's
     * hold. Kills xso4-occ-not-first */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 20000);
    o.n_servers = 4;
    o.srv[3].answered = 1;
    o.srv[3].estimate = 20000;
    o.can_sign = 0;
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 50000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 50000, 1541);
    occ(&o, 2, 0xa5, 9400, 235);
    occ(&o, 3, 0xa5, 9400, 235);
    step(&no, &st, &o, &d);
    CHECK(st.live && st.live_contest == GZ_XSO_CONTEST_COMPETITOR && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    /* one server's occupant, the others clear: logged once, never a hold (D-solo4-3).
     * Kills xso4-occ-agree-one */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 20000);
    o.can_sign = 0;
    occ(&o, 0, 0xa4, 2350, 235);
    step(&no, &st, &o, &d);
    CHECK(!st.live && n_ev(&d, GZ_XSO_EV_UNCONFIRMED) == 1 && n_alerts(&d) == 0);
}

/* review B M4, review A L3: 25% and two servers are compile-time bounds. */
static void test_hard_bounds(void)
{
    gz_xso_params_t q;
    gz_xso_setting_t s;
    gz_xso_limits_t l;
    gz_xso_state_t st, back;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    uint8_t scope[32], sc[32], rec[256];
    size_t n;
    CHECK(GZ_XSO_ABS_MAX_SHARE_BP == 2500 && GZ_XSO_MIN_HOLD_SERVERS == 2);
    /* review B's probe: abs_max_share_bp 10,000 and advanced 90%: the child is 25,000, not 90,000 */
    q = P;
    q.abs_max_share_bp = 10000;
    memset(&s, 0, sizeof s);
    s.preset = GZ_XSO_ADVANCED;
    s.advanced.share_bp = 9000;
    gz_xso_limits_of(&q, &s, &l);
    /* Kills xso-share-param-ceiling */
    CHECK(l.share_bp == 2500);
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000000);
    o.fee_cap = 1000000;
    CHECK(gz_xso_tip(&q, &l, &st, &o, &d) == GZ_XSO_OK && d.action == GZ_XSO_ACT_CHILD && d.fee == 25000);
    l.share_bp = 9000;                                  /* limits handed in unclamped: clamped again */
    CHECK(gz_xso_auto_limit(&q, &l, &CP, 10000000) == 25000);
    q.abs_max_share_bp = 5000;
    CHECK(gz_xso_person_limit(&q, &CP) == 25000);
    q.preset[GZ_XSO_HIGH].share_bp = 9000;
    s.preset = GZ_XSO_HIGH;
    gz_xso_limits_of(&q, &s, &l);
    CHECK(l.share_bp == 2500);
    /* a lower absolute maximum is allowed */
    q.abs_max_share_bp = 2000;
    CHECK(gz_xso_person_limit(&q, &CP) == 20000);
    gz_xso_limits_of(&q, &s, &l);
    CHECK(l.share_bp == 2000);
    /* hold_servers below two: still two; one server never makes a hold */
    for (uint8_t hs = 0; hs < 2; hs++) {
        gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
        q = P;
        q.hold_servers = hs;
        fresh(&st, &CP);
        obs_calm(&o, 300001, 10000);
        conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x77, 5000, 1541);
        CHECK(gz_xso_tip(&q, &no, &st, &o, &d) == GZ_XSO_OK);
        /* Kills xso-hold-servers-one */
        CHECK(!st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 0 && d.action == GZ_XSO_ACT_CHILD);
    }
    /* a record with H or a choice above 25% of the output is refused */
    memset(scope, 0x42, sizeof scope);
    fresh(&st, &CP);
    st.h = 25000;
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.h == 25000);
    st.h = 25001;
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    /* Kills xso-decode-h-unbounded */
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 0 && back.h == 0);
    st.h = 0;
    st.chosen = 25001;
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    /* Kills xso-decode-chosen-unbounded */
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 0 && back.chosen == 0);
}

/* review A M2, review B M2: every own child is remembered, across a restart
 * and beyond 8 pushes, and is never a hold. */
static void test_own_children(void)
{
    static uint8_t big[GZ_XSO_MAX_OWN * 32 + 512];
    gz_xso_state_t st, back;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t mine[32], scope[32], sc[32], t[32];
    size_t n;
    memset(scope, 0x42, sizeof scope);
    /* (a) a restart: review B's probe, the own 2,337 child reported by two servers at r = 20 sat/vB */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    CHECK(d.fee == 2337 && st.n_own == 1);
    tag_txid(mine, 2337);
    n = gz_xso_hold_encode(scope, &st, big, sizeof big);
    fresh(&back, &CP);
    /* Kills xso-encode-own-dropped xso-decode-own-ignored */
    CHECK(n > 0 && gz_xso_hold_decode(big, n, sc, &back) == 1 && back.n_own == 1 && memcmp(back.own[0], mine, 32) == 0);
    obs_calm(&o, 300002, 20000);
    for (int s = 0; s < 2; s++) {
        o.srv[s].conflict = GZ_XSO_CONTEST_OCCUPANT;
        memcpy(o.srv[s].txid, mine, 32);
        o.srv[s].pkg_fee = 2350;
        o.srv[s].pkg_vsize = 235;
    }
    for (uint32_t tp = 300002; tp < 300005; tp++) {
        o.tip = tp;
        step(&no, &back, &o, &d);
        CHECK(!back.live && n_alerts(&d) == 0 && d.action == GZ_XSO_ACT_RESEND && d.fee == 2337);
        CHECK(gz_xso_preview(&P, &back, &o, &pv) == GZ_XSO_NOT_HELD);
    }
    o.tip = 300005;                                     /* 3 blocks stuck: the raise goes on */
    step(&no, &back, &o, &d);
    CHECK(!back.live && d.action == GZ_XSO_ACT_CHILD && d.fee == 4687);
    /* (b) review A's probe: more than 8 pushes at the same fee, then the oldest reported */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    step(&no, &st, &o, &d);
    for (int k = 0; k < 20; k++) {                      /* fix round 3: none recorded (D-350-9) */
        memset(t, 0x40 + k, sizeof t);
        CHECK(gz_xso_child_signed(&P, &st, t, 2337) == 0);
    }
    CHECK(st.n_own == 1);
    /* the relay increment exactly (235 on 124 + 111 vB): one sat less refused.
     * Kills xso3-signed-step-1 xso3-step-no-child */
    memset(t, 0x3f, sizeof t);
    CHECK(gz_xso_child_signed(&P, &st, t, 2337 + 234) == 0 && st.n_own == 1);
    CHECK(gz_xso_child_signed(&P, &st, t, 2337 + 235) == 1 && st.n_own == 2 && st.child_fee == 2572);
    CHECK(gz_xso_child_signed(NULL, &st, t, 9999) == 0);
    obs_calm(&o, 300002, 20000);
    for (int s = 0; s < 2; s++) {
        o.srv[s].conflict = GZ_XSO_CONTEST_OCCUPANT;
        memcpy(o.srv[s].txid, mine, 32);
        o.srv[s].pkg_fee = 2350;
        o.srv[s].pkg_vsize = 235;
    }
    for (uint32_t tp = 300002; tp < 300005; tp++) {
        o.tip = tp;
        step(&no, &st, &o, &d);
        CHECK(!st.live && d.n_ev == 0);
    }
    /* a txid already known is not added again, and is no refusal (the same
     * bytes pushed again). Kills xso-own-dup xso3-signed-known-refused */
    n = st.n_own;
    CHECK(gz_xso_child_signed(&P, &st, mine, 2337) == 1 && st.n_own == n && st.child_fee == 4687);
    /* full: a new level is taken, the first (the cheapest) dropped; the automatic child still goes */
    gz_xso_payout_t bigp = CP;
    {
        gz_xso_limits_t adv = no;
        bigp.own_amount = 1000000;
        adv.share_bp = 2500;
        adv.max_sat = 0;
        adv.ceiling_sat_kvb = 0;
        fresh(&st, &bigp);
        for (uint32_t i = 0; i < GZ_XSO_MAX_OWN; i++) {
            tag_txid(t, 100 + 235u * i);
            CHECK(gz_xso_child_signed(&P, &st, t, 100 + 235u * i) == 1);
        }
        tag_txid(t, 100 + 235u);                        /* the second, now first in line */
        tag_txid(mine, 100 + 235u * GZ_XSO_MAX_OWN);
        CHECK(gz_xso_child_signed(&P, &st, mine, 100 + 235u * GZ_XSO_MAX_OWN) == 1 && st.n_own == GZ_XSO_MAX_OWN);
        CHECK(memcmp(st.own[0], t, 32) == 0 && memcmp(st.own[GZ_XSO_MAX_OWN - 1], mine, 32) == 0);
        fresh(&st, &bigp);
        for (uint32_t i = 0; i < GZ_XSO_MAX_OWN; i++) {
            tag_txid(t, 100 + 235u * i);
            CHECK(gz_xso_child_signed(&P, &st, t, 100 + 235u * i) == 1);
        }
        obs_calm(&o, 300001, 300000);                   /* o(300 sat/vB) = 70,487, above the held 60,025 */
        o.fee_cap = 100000;
        step(&adv, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 60025);
        o.tip = 300009;                                 /* stuck: the raise goes, the list full */
        step(&adv, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 70487 && st.n_own == GZ_XSO_MAX_OWN);
    }
    /* all of them read back */
    n = gz_xso_hold_encode(scope, &st, big, sizeof big);
    fresh(&back, &bigp);
    CHECK(n > 0 && gz_xso_hold_decode(big, n, sc, &back) == 1 && back.n_own == GZ_XSO_MAX_OWN);
    CHECK(memcmp(back.own, st.own, sizeof st.own) == 0);
    /* field 16 corrupt: not a whole number of txids, empty, or too many */
    {
        uint8_t b8[8], junk[GZ_XSO_MAX_OWN * 32 + 32];
        size_t at, lens[3] = { 31, 0, sizeof junk };
        memset(junk, 0x0f, sizeof junk);
        gz_put_u64(b8, 0);
        for (int k = 0; k < 3; k++) {
            at = 0;
            fresh(&back, &CP);
            CHECK(gz_rec_put(big, sizeof big, &at, 0, scope, 32) == GZ_OK);
            CHECK(gz_rec_put(big, sizeof big, &at, 2, back.po.txid, 32) == GZ_OK);
            CHECK(gz_rec_put(big, sizeof big, &at, 10, b8, 8) == GZ_OK);
            CHECK(gz_rec_put(big, sizeof big, &at, 12, b8, 8) == GZ_OK);
            CHECK(gz_rec_put(big, sizeof big, &at, 16, junk, lens[k]) == GZ_OK);
            /* Kills xso-decode-own-any-length */
            CHECK(gz_xso_hold_decode(big, at, sc, &back) == 0 && back.n_own == 0);
        }
    }
}

/* review B M1, review A L1 and M4: a hold's alert and its resolved event
 * across a restart; the resolved event on a yield; the raised alert's reset. */
static void test_hold_restart(void)
{
    gz_xso_state_t st, back, back2;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    uint8_t scope[32], sc[32], rec[512], rid[16];
    size_t n;
    int alerts = 0;
    memset(scope, 0x42, sizeof scope);
    memset(rid, 0x44, sizeof rid);
    /* the hold ends while the wallet is stopped: the resolved event comes after the restart */
    hold_cp(&st, &o);
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    /* Kills xso-encode-live-dropped xso-decode-live-ignored */
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.live && back.live_contest == GZ_XSO_CONTEST_COMPETITOR);
    CHECK(back.live_since == 300001 && !back.live_raised);
    obs_calm(&o, 300002, 10000);
    for (uint32_t t = 300002; t <= 300003; t++) {
        o.tip = t;
        step(&no, &back, &o, &d);
        CHECK(back.live && d.n_ev == 0 && d.action == GZ_XSO_ACT_SEND);
    }
    o.tip = 300004;
    step(&no, &back, &o, &d);
    /* Kills xso-hold-end-unsaved */
    CHECK(n_ev(&d, GZ_XSO_EV_RESOLVED) == 1 && n_alerts(&d) == 1 && d.save == 1 && !back.live);
    CHECK(d.ev[0].contest == GZ_XSO_CONTEST_COMPETITOR && d.action == GZ_XSO_ACT_SEND);
    /* the record written at the end no longer says live: a later restart alerts nothing */
    n = gz_xso_hold_encode(scope, &back, rec, sizeof rec);
    fresh(&back2, &CP);
    CHECK(n > 0 && gz_xso_hold_decode(rec, n, sc, &back2) == 1 && !back2.live);
    o.tip = 300005;
    step(&no, &back2, &o, &d);
    CHECK(d.n_ev == 0);
    /* a second hold on the same payout (contest and Z already recorded) still saves field 18.
     * Kills xso-hold-start-unsaved */
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 5000, 1541);
    o.tip = 300006;
    step(&no, &back2, &o, &d);
    CHECK(back2.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && d.save == 1 && d.action == GZ_XSO_ACT_RESEND);
    /* the payout confirms while stopped: resolved at the first tip */
    hold_cp(&st, &o);
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    CHECK(gz_xso_hold_decode(rec, n, sc, &back) == 1);
    o.tip = 300002;
    o.confirmed = 1;
    step(&no, &back, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RESOLVED) == 1 && n_alerts(&d) == 1 && back.done && d.save == 1);
    /* the hold goes on after the restart: never a second alert */
    hold_cp(&st, &o);
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    CHECK(gz_xso_hold_decode(rec, n, sc, &back) == 1);
    for (uint32_t t = 300002; t < 300008; t++) {
        o.tip = t;
        step(&no, &back, &o, &d);
        alerts += n_alerts(&d);
        CHECK(back.live && d.action == GZ_XSO_ACT_SEND);
    }
    CHECK(alerts == 0);
    /* the raised alert is kept across a restart, and returns after a second confirm */
    hold_cp(&st, &o);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.y == 5222);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 5222, rid, &d) == GZ_XSO_OK);
    {
        uint8_t c5[32];
        tag_txid(c5, 5222);
        CHECK(gz_xso_child_signed(&P, &st, c5, 5222) == 1);
    }
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 8000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 8000, 1541);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RAISED) == 1 && st.live_raised && d.save == 1);
    n = gz_xso_hold_encode(scope, &st, rec, sizeof rec);
    fresh(&back, &CP);
    /* Kills xso-live-raised-unsaved */
    CHECK(gz_xso_hold_decode(rec, n, sc, &back) == 1 && back.live_raised == 1 && back.chosen == 5222);
    o.tip = 300003;
    step(&no, &back, &o, &d);
    CHECK(d.n_ev == 0);
    /* a second confirm, then a higher pin: alerted again. Kills xr-raised-not-reset */
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.y == 8222);
    CHECK(gz_xso_confirm(&P, &st, &o, &pv, 8222, rid, &d) == GZ_XSO_OK && !st.live_raised);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 9000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 9000, 1541);
    o.tip = 300004;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RAISED) == 1 && n_alerts(&d) == 1);
    /* a hold that starts with Y already above the choice (a choice read back): its one alert
     * covers it, no raised alert the next tip. Kills xr-confirm-chosen-raised-live */
    fresh(&st, &CP);
    st.chosen = 5222;
    st.child_fee = 5222;
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 8000, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 8000, 1541);
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && st.live_raised);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(d.n_ev == 0);
    /* ... and one that starts with Y below the choice alerts when the pin passes it.
     * Kills xr-confirm-chosen-raised-always */
    fresh(&st, &CP);
    st.chosen = 9000;
    st.child_fee = 9000;
    hold_cp(&back, &o);                                 /* the same observation */
    o.tip = 300001;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_HOLD) == 1 && !st.live_raised);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 9500, 1541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 9500, 1541);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RAISED) == 1);
    /* a live hold that becomes a yield: its resolved event, alerted. Kills xr-yield-no-resolve */
    fresh(&st, &CP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xcc, 700, 541);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xcc, 700, 541);
    o.srv[0].host_commitment = o.srv[1].host_commitment = 1;
    step(&no, &st, &o, &d);                             /* b not told: a hold */
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    o.tip = 300002;
    o.owed_known = 1;
    o.owed_sat = 97663;
    step(&no, &st, &o, &d);
    CHECK(n_ev(&d, GZ_XSO_EV_RESOLVED) == 1 && n_ev(&d, GZ_XSO_EV_YIELD) == 1 && n_alerts(&d) == 1);
    CHECK(!st.live && d.save == 1 && d.action == GZ_XSO_ACT_NONE);
    /* an occupant hold that turns into a competitor: the resolved event names the competitor.
     * Kills xr-live-contest-stays */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    step(&no, &st, &o, &d);
    CHECK(st.live && st.live_contest == GZ_XSO_CONTEST_OCCUPANT);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x5c, 1500, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x5c, 1500, 1167);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(d.n_ev == 0 && st.live && st.live_contest == GZ_XSO_CONTEST_COMPETITOR && d.save == 1);
    obs_calm(&o, 300003, 10000);
    for (uint32_t t = 300003; t <= 300005; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
    }
    CHECK(!st.live && n_ev(&d, GZ_XSO_EV_RESOLVED) == 1 && d.ev[0].contest == GZ_XSO_CONTEST_COMPETITOR);
    /* field 18 corrupt: refused */
    {
        uint8_t b8[8], lv[6];
        size_t at;
        static const uint8_t bad[3][6] = { { 3, 0, 0, 0, 1, 0 }, { 1, 0, 0, 0, 1, 2 }, { 0, 0, 0, 0, 1, 0 } };
        gz_put_u64(b8, 0);
        for (int k = 0; k < 4; k++) {
            at = 0;
            fresh(&back, &CP);
            if (k < 3) memcpy(lv, bad[k], 6);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 0, scope, 32) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 2, back.po.txid, 32) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 10, b8, 8) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 12, b8, 8) == GZ_OK);
            CHECK(gz_rec_put(rec, sizeof rec, &at, 18, lv, k < 3 ? 6 : 5) == GZ_OK);
            /* Kills xso-decode-live-unchecked */
            CHECK(gz_xso_hold_decode(rec, at, sc, &back) == 0 && !back.live);
        }
    }
}

/* review A M3, review B M3 and L2: one server can neither end a hold, nor
 * delay one, nor write Z; Z is the second highest agreeing rate. */
static void test_two_servers(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_preview_t pv;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    int holds = 0, resolved = 0, children = 0;
    /* review A's probe: two servers see a competitor, one of them only on alternate tips */
    fresh(&st, &TP);
    for (uint32_t t = 300001; t <= 300010; t++) {
        obs_calm(&o, t, 10000);
        conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
        if (t % 2) conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
        step(&no, &st, &o, &d);
        holds += n_ev(&d, GZ_XSO_EV_HOLD);
        resolved += n_ev(&d, GZ_XSO_EV_RESOLVED);
        children += d.action == GZ_XSO_ACT_CHILD;
    }
    /* Kills xso-end-at-once */
    CHECK(holds == 1 && resolved == 0 && children == 0 && st.live);
    /* with two servers, one alone cannot end it, however long */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    o.n_servers = 2;
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0xab, 1500, 1167);
    step(&no, &st, &o, &d);
    CHECK(st.live);
    memset(&o.srv[1], 0, sizeof o.srv[1]);
    o.srv[1].answered = 1;
    o.srv[1].estimate = 10000;
    for (uint32_t t = 300002; t < 300012; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        /* Kills xso-end-one-clear (the lone report is logged once, never alerted) */
        CHECK(st.live && n_alerts(&d) == 0 && n_ev(&d, GZ_XSO_EV_RESOLVED) == 0 && d.action == GZ_XSO_ACT_SEND);
    }
    /* a server that gives no answer does not count as clear */
    memset(&o.srv[0], 0, sizeof o.srv[0]);
    for (uint32_t t = 300012; t < 300016; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        /* Kills xso-clear-unanswered */
        CHECK(st.live && d.n_ev == 0);
    }
    o.srv[0].answered = 1;
    o.srv[0].estimate = 10000;
    for (uint32_t t = 300016; t < 300018; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        CHECK(st.live && d.n_ev == 0);
    }
    o.tip = 300018;                                     /* both clear for 2 blocks: ended */
    step(&no, &st, &o, &d);
    CHECK(!st.live && n_ev(&d, GZ_XSO_EV_RESOLVED) == 1);
    /* a reorganisation below the clear start does not end it early. Kills xso-clear-reorg-wrap */
    hold_cp(&st, &o);
    obs_calm(&o, 300010, 10000);
    step(&no, &st, &o, &d);
    o.tip = 300009;
    step(&no, &st, &o, &d);
    CHECK(st.live && d.n_ev == 0);
    /* review B's probe: a third server agreeing on the occupant but claiming a high rate
     * neither delays the hold nor raises Z */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    conflict(&o, 2, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 99999, 1167);
    step(&no, &st, &o, &d);
    /* Kills xso-z-highest */
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1 && d.ev[0].z == 100 && st.z == 100);
    CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK && pv.z == 100);
    /* the occupant test is "below r": at exactly r no hold. Kills xr-occupant-le */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5d, 2780, 278);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5d, 2780, 278);
    step(&no, &st, &o, &d);
    CHECK(!st.live && d.action == GZ_XSO_ACT_NONE);
    fresh(&st, &TP);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5d, 2779, 278);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5d, 2779, 278);
    step(&no, &st, &o, &d);
    CHECK(st.live);
    /* an absurd package fee (2^63) or no size is no report: it neither overflows Z nor counts */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5a, 117, 1167);
    conflict(&o, 2, GZ_XSO_CONTEST_OCCUPANT, 0x5a, (uint64_t)1 << 63, 1167);
    step(&no, &st, &o, &d);
    /* Kills xso-fee-unbounded */
    CHECK(st.live && st.z == 100 && d.ev[0].servers == 0x03);
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x5e, 1500, 1167);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x5e, GZ_XSO_MAX_MONEY + 1, 1167);
    step(&no, &st, &o, &d);
    CHECK(!st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 0);
    conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x5e, 1500, 0);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    /* Kills xso-vsize-zero-counted */
    CHECK(!st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 0);
    /* Y saturates instead of wrapping (a payout of 4,000,000,000 vB, a conflict of all the money) */
    {
        gz_xso_payout_t huge = CP;
        huge.vsize = 4000000000u;
        fresh(&st, &huge);
        obs_calm(&o, 300001, 10000);
        conflict(&o, 0, GZ_XSO_CONTEST_COMPETITOR, 0x5f, GZ_XSO_MAX_MONEY, 1);
        conflict(&o, 1, GZ_XSO_CONTEST_COMPETITOR, 0x5f, GZ_XSO_MAX_MONEY, 1);
        CHECK(gz_xso_preview(&P, &st, &o, &pv) == GZ_XSO_OK);
        /* Kills xso-y-wraps */
        CHECK(pv.y == UINT64_MAX - huge.fee && !pv.possible);
    }
    /* the stuck clock: one server's omission for a tip neither resets nor delays it */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    step(&no, &st, &o, &d);
    memset(&o.srv[1].conflict, 0, 1);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    CHECK(!st.live);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    o.tip = 300003;
    step(&no, &st, &o, &d);
    /* Kills xso-cand-reset-at-once */
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
    /* ... but the output clear for 2 blocks restarts it. Kills xr-cand-kept */
    fresh(&st, &TP);
    obs_calm(&o, 300001, 10000);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    step(&no, &st, &o, &d);
    o.tip = 300002;
    step(&no, &st, &o, &d);
    obs_calm(&o, 300003, 10000);
    for (uint32_t t = 300003; t <= 300005; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
    }
    CHECK(!st.cand_set);
    conflict(&o, 0, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    conflict(&o, 1, GZ_XSO_CONTEST_OCCUPANT, 0x5b, 2800, 278);
    for (uint32_t t = 300006; t <= 300007; t++) {
        o.tip = t;
        step(&no, &st, &o, &d);
        CHECK(!st.live && d.n_ev == 0);
    }
    o.tip = 300008;
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);
}

/* review A L2, review B L1: a reorganisation never skips a wait. */
static void test_reorg_wait(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL), off = lim_of(GZ_XSO_OFF);
    fresh(&st, &CP);
    obs_calm(&o, 300010, 2000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 457);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 20000;
    o.tip = 300009;
    step(&no, &st, &o, &d);
    /* Kills xso-raise-reorg-wrap */
    CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 457);
    o.tip = 300013;
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 4687);
    fresh(&st, &CP);
    obs_calm(&o, 300010, 10000);
    step(&off, &st, &o, &d);
    o.tip = 300009;
    step(&off, &st, &o, &d);
    /* Kills xso-raise-reorg-wrap (Off's wait) */
    CHECK(n_ev(&d, GZ_XSO_EV_ASK) == 0 && !st.asked);
}

/* rev444a: a source that said a height far above the chain's. What was counted from that height is counted from the
 * first true block: a raise, a hold and the end of a hold each wait their own blocks, not until the chain is there. */
static void test_false_tip(void)
{
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    /* a raise: the first child signed at the false height */
    fresh(&st, &CP);
    obs_calm(&o, 900000, 2000);
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 457 && st.sign_tip == 900000);
    for (int i = 0; i < 3; i++) o.srv[i].estimate = 20000;
    for (o.tip = 300001; o.tip < 300004; o.tip++) {
        step(&no, &st, &o, &d);
        CHECK(d.action == GZ_XSO_ACT_RESEND && d.fee == 457);          /* never sooner than the preset's blocks */
    }
    step(&no, &st, &o, &d);
    CHECK(d.action == GZ_XSO_ACT_CHILD && d.fee == 4687);              /* Kills xso-false-tip-raise */
    /* a hold: someone's child at the ordinary rate, first seen at the false height, two blocks unmined */
    fresh(&st, &CP);
    obs_calm(&o, 900000, 10000);
    for (int i = 0; i < 3; i++) conflict(&o, i, GZ_XSO_CONTEST_OCCUPANT, 0x44, 50000, 1000);
    step(&no, &st, &o, &d);
    CHECK(!st.live && st.cand_set && st.cand_since == 900000);
    o.tip = 300001;
    step(&no, &st, &o, &d);
    CHECK(!st.live);
    o.tip = 300003;
    step(&no, &st, &o, &d);
    CHECK(st.live && n_ev(&d, GZ_XSO_EV_HOLD) == 1);                   /* Kills xso-false-tip-hold */
    /* its end: the output clear, first at the false height */
    obs_calm(&o, 900000, 10000);
    step(&no, &st, &o, &d);
    CHECK(st.live && st.clear_set);
    o.tip = 300004;
    step(&no, &st, &o, &d);
    CHECK(st.live);
    o.tip = 300006;
    step(&no, &st, &o, &d);
    CHECK(!st.live && n_ev(&d, GZ_XSO_EV_RESOLVED) == 1);              /* Kills xso-false-tip-clear */
}

/* Every server reports the wallet's own tree step on the output, in this package. */
static void own_step(gz_xso_obs_t *o, uint64_t fee, uint32_t vsize)
{
    for (int i = 0; i < 3; i++) { conflict(o, i, GZ_XSO_CONTEST_COMPETITOR, 0xab, fee, vsize); o->srv[i].own_step = 1; }
}

/* D-solo4c-5: the wallet's own tree step is no hold while the package pushed at this block replaces it by every agreeing
 * server's figures, and is one, at once, by a satoshi less. The distribution at 12 sat/vB: a child of 4,342 on 364 vB. */
static void test_own_step(void)
{
    gz_xso_limits_t no = lim_of(GZ_XSO_NORMAL);
    gz_xso_payout_t rich = DP;
    static const struct { uint64_t fee; uint32_t vsize; int held; } at[] = {
        { 4004, 1000, 0 }, { 4005, 1000, 1 },              /* the whole fee and the relay increment; kills xso-own-no-increment */
        { 3600, 301, 0 }, { 3600, 300, 1 },                /* a higher rate; kills xso-own-rate-equal, xso-own-rate-off */
        { 9599, 1167, 1 },                                 /* a low-rate pin (review A of #448, M1) */
    };
    gz_xso_state_t st;
    gz_xso_obs_t o;
    gz_xso_decision_t d;
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) {
        fresh(&st, &DP);
        obs_calm(&o, 300000, 12000);
        own_step(&o, at[i].fee, at[i].vsize);
        step(&no, &st, &o, &d);
        /* kills xso-own-never-judged, xso-own-no-bid */
        CHECK(st.live == at[i].held && n_ev(&d, GZ_XSO_EV_HOLD) == at[i].held && n_alerts(&d) == at[i].held);
        CHECK(at[i].held ? d.action == GZ_XSO_ACT_SEND : d.action == GZ_XSO_ACT_CHILD && d.fee == 4342);
        /* kills xso-own-half-undone: of the bid that was not made nothing stands */
        CHECK(st.h == (at[i].held ? 0u : 4342u) && st.tries == (at[i].held ? 0u : 1u) && st.sent_tip == 300000);
    }
    /* by EVERY agreeing server: one dearer figure, or one for which it is no step of this wallet's; kills xso-own-one-server */
    for (int k = 0; k < 2; k++) {
        fresh(&st, &DP);
        obs_calm(&o, 300000, 12000);
        own_step(&o, 1000, 1000);
        if (k) o.srv[2].own_step = 0;
        else o.srv[2].pkg_fee = 4005;
        step(&no, &st, &o, &d);
        CHECK(st.live == 1 && d.action == GZ_XSO_ACT_SEND);
    }
    /* a locked wallet has the anchor-only child alone, 65 vB: judged by that package; kills xso-own-anchor-as-child */
    rich.fee = 2000;                                        /* 2,240 over 318 vB */
    for (int k = 0; k < 2; k++) {
        fresh(&st, &rich);
        obs_calm(&o, 300000, 12000);
        o.can_sign = 0;
        own_step(&o, 1922u + (unsigned)k, 1000);
        step(&no, &st, &o, &d);
        CHECK(st.live == k && d.action == GZ_XSO_ACT_SEND);
    }
    /* outbid by the figures and there all the same: a hold by the stuck rule, two blocks on, never hidden for longer;
     * kills xso-own-never-stuck */
    fresh(&st, &DP);
    obs_calm(&o, 300000, 12000);
    own_step(&o, 1000, 1000);
    for (uint32_t t = 0; t < 4; t++) {
        o.tip = 300000 + t;
        step(&no, &st, &o, &d);
        CHECK(st.live == (t >= 2) && n_ev(&d, GZ_XSO_EV_HOLD) == (t == 2) && st.h == 4342);
    }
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
    test_confirm_core();
    test_own_child_resolves();
    test_own_bounded();
    test_held_offer();
    test_step_and_outbid();
    test_occupant_cannot_hide();
    test_hard_bounds();
    test_own_children();
    test_hold_restart();
    test_two_servers();
    test_reorg_wait();
    test_false_tip();
    test_own_step();
    return check_done();
}

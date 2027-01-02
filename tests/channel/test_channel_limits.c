/* The member's limits (spec/channel.md 7.3, 6.2 CN-15a; SL2-B5) in the
 * two-party simulator (sim_channel.h): SIM-CH-9 (each cap one sat over:
 * refused or failed back, nothing credited; at the cap: accepted), the
 * proposed CH-2 host reserve (L2a), SIM-CH-8 (L9's wait for a counting
 * copy above UNPROTECTED_MAX), SIM-CH-15 (CH-25's one budget at htlc_min),
 * SIM-CH-18 (CN-15a), SIM-CH-21's fee-rate refusal at opening, and the
 * stand-in L8 settings of a channel whose factory the node does not know yet
 * (channel_standin.h, decision C463). Built on
 * tentative owner decisions (2026-12-07).
 *
 * Built again as test_channel_limits_offN with rule N off
 * (gazpacho/channel_rules.h: 16 CAPS, 17 BUDGET, 18 EXPIRY, 19 COPY_WAIT,
 * 20 RATE), where it runs that rule's scenario only and asserts the loss.
 *
 * The simulator opens the gate (a design-2 factory that passed it) to run
 * payments; nothing in the program opens it. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/channel_standin.h"
#include "gazpacho/node.h"
#include "../check.h"
static unsigned int LIM_FUNDING = 1000500;   /* the channel output: channel_sat + P(r) 500 (ch_world.h) */
#define CHW_FUNDING LIM_FUNDING
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static int seq;

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = (uint8_t)(k >> 8);
    pre[2] = 0x8d;
    gz_ch_sha256(pre, 32, h);
}

/* A channel with the member's environment: a copy has acknowledged, the
 * package check holds, tip 600, L8's delta 40, host_stop_credit 10,000. */
static void start(uint64_t max_in_flight, uint64_t host_reserve)
{
    gz_che_env_t env;
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.cfg.max_in_flight = max_in_flight;
    S.member.cfg.host_reserve = host_reserve;
    S.member.cfg.min_expiry_delta = 40;
    S.member.cfg.host_stop_credit = 10000;
    /* only the limits change: a copy of the whole configuration would put back the unresolved
     * claim_delay 0 that gz_che_init resolved, and every state would then be saved without its D */
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight;
    S.member.e->cfg.host_reserve = S.member.cfg.host_reserve;
    S.member.e->cfg.min_expiry_delta = S.member.cfg.min_expiry_delta;
    S.member.e->cfg.host_stop_credit = S.member.cfg.host_stop_credit;
    S.auto_ack = 0;   /* L5 and L9 set here */
    memset(&env, 0, sizeof env);
    env.tip = 600;
    env.pkg_ok = 1;
    env.copy_any = 1;
    env.copy_through = GZ_CHE_NONE;
    gz_che_set_env(S.member.e, &env);
    CHECK(sim_open(&S));
}

static gz_che_env_t *env(void) { return &S.member.e->env; }

/* A host that keeps no rule of its own before it offers (neither the reserve it was told nor rule 39): the payment
 * goes into its log and to the member as gz_che_add would put it there, and its next signature covers it. The host of
 * HH-41: since rule 39 an honest host stops a few satoshis short of the line these tests are about (rev450c M1). */
static int rogue_host;
static int rogue_add(uint64_t amount, const uint8_t hash[32], uint32_t cltv)
{
    gz_che_t *e = S.host.e;
    gz_che_upd_t *u;
    gz_che_msg_t m;
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return GZ_CHE_E_FULL;
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_ADD;
    u->from = GZ_CH_SIDE_HOST;
    u->id = e->p.next_id++;
    u->amount = amount;
    u->cltv = cltv;
    memcpy(u->hash, hash, 32);
    memset(&m, 0, sizeof m);
    m.type = GZ_CHE_MSG_ADD;
    m.id = u->id;
    m.amount = amount;
    m.cltv = cltv;
    memcpy(m.hash, hash, 32);
    S.member.in.m[S.member.in.tail++ % SIM_QUEUE] = m;
    return GZ_CHE_OK;
}

static int host_add(uint64_t amount, const uint8_t hash[32], uint32_t cltv)
{
    return rogue_host ? rogue_add(amount, hash, cltv) : sim_call_add(&S, &S.host, amount, hash, cltv);
}

/* The host offers `amount` and signs; the member's answer: 0 committed, a
 * GZ_CHE_WHY_* refusal otherwise. The commitment then completes either
 * way (without the refused payment). */
static uint64_t offer(uint64_t amount, uint32_t cltv, uint64_t *id)
{
    uint8_t pre[32], hs[32];
    uint64_t why = 0;
    uint32_t i, sent = S.member.n_sent;
    hash_of(pre, hs, ++seq);
    *id = S.host.e->p.next_id;
    CHECK(host_add(amount, hs, cltv) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    for (i = sent; i < S.member.n_sent; i++)
        if (S.member.sent[i].type == GZ_CHE_MSG_REFUSED && S.member.sent[i].id == *id) why = S.member.sent[i].amount;
    return why;
}

static int has_payment(const gz_ch_state_t *st, uint64_t amount)
{
    uint32_t i;
    for (i = 0; i < st->n_htlcs; i++)
        if (st->htlcs[i].amount == amount && st->htlcs[i].offered_by_host) return 1;
    return 0;
}

/* Pay the member `amount` in full (offer, commit, release). */
static void pay(uint64_t amount)
{
    uint8_t pre[32], hs[32];
    uint64_t id;
    hash_of(pre, hs, ++seq);
    id = S.host.e->p.next_id;
    CHECK(host_add(amount, hs, 900) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
}

#if GZ_CH_RULE_OFF == 0
/* ---- UNPROTECTED_MAX's own number (exit.md 4.6): 1 % of this channel is 30,000, and the cap is 10,000 ---- */
static void cap_number(void)
{
    uint64_t id;
    LIM_FUNDING = 3000500;
    for (int copy = 0; copy < 2; copy++) {                         /* no copy acknowledged (L5); one that is lifts nothing (C3) */
        start(0, 0);
        env()->copy_any = (uint8_t)copy;
        S.host.e->cfg.balance_cap = S.member.e->cfg.balance_cap = 0;   /* as shipped: the signers' cap is this number too */
        CHECK(S.member.e->cfg.base.funding_amount - S.member.e->cfg.base.payout_reserve == 3000000);
        CHECK(gz_che_unprotected_max(S.member.e) == 10000 && gz_che_unprotected_max(S.host.e) == 10000);
        /* the host's side, asked before it offers */
        CHECK(gz_che_offer_fits(S.host.e, 10000) && !gz_che_offer_fits(S.host.e, 10001));   /* kills ch-cap-number-low, ch-cap-number-high */
        /* the member's, asked of what a host offers all the same */
        S.host.e->cfg.balance_cap = UINT64_MAX;
        CHECK(offer(10001, 900, &id) == GZ_CHE_WHY_COPY && S.member.e->p.own_state.n_htlcs == 0);
        CHECK(offer(10000, 900, &id) == 0 && has_payment(&S.member.e->p.own_state, 10000));
        CHECK(offer(1, 900, &id) == GZ_CHE_WHY_COPY);
        S.host.e->cfg.balance_cap = 0;
        CHECK(!gz_che_offer_fits(S.host.e, 1));
        sim_free(&S);
        /* the same held as a balance: 9,999 and one more pass, a second more does not */
        start(0, 0);
        env()->copy_any = (uint8_t)copy;
        S.member.e->cfg.balance_cap = 0;
        pay(9999);
        CHECK(offer(2, 900, &id) == GZ_CHE_WHY_COPY && offer(1, 900, &id) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 9999);
        sim_free(&S);
    }
    LIM_FUNDING = 1000500;
}
#endif

/* The opt-in host reserve (terms.md 4.2a; tests 35 and 36), against a host that ignores it: 2,337 sat, C_leaf at
 * 10 sat/vB. HH-41 by amounts: in every commitment the member signed, what the host stands to lose is at least that,
 * whichever payments then succeed or fail. */
static uint64_t host_keeps(void)   /* the host's own part of the newest commitment the member signed for it */
{
    const gz_ch_state_t *st = &S.member.e->p.other_state;
    uint64_t left = 1000000 - st->member_balance;
    for (uint32_t i = 0; i < st->n_htlcs; i++) left -= st->htlcs[i].amount;
    return left;
}

/* The most the host's own engine offers now (every rule of its own), and the highest rate it sets, on a copy. */
static uint64_t host_most(int fee)
{
    static gz_che_t probe;
    static gz_che_out_t out;
    uint64_t lo = 0, hi = fee ? 1000000 : 1000000 - 1;
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, 60000);
    while (lo < hi) {
        const uint64_t mid = (lo + hi + 1) / 2;
        probe = *S.host.e;
        if ((fee ? gz_che_update_fee(&probe, mid, &out) : gz_che_add(&probe, mid, hs, 900, &out)) == GZ_CHE_OK) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

/* The host's own output, after every fee, on both newest commitments: the smaller. */
static uint64_t host_output(void)
{
    gz_ch_commit_t a, b;
    CHECK(gz_ch_build_commitment(ctx, &S.member.e->p.own_state, GZ_CH_SIDE_MEMBER, &a) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(ctx, &S.member.e->p.other_state, GZ_CH_SIDE_HOST, &b) == GZ_CH_OK);
    return a.host_main < b.host_main ? a.host_main : b.host_main;
}

/* A fee change the reserve does not cover (D-fix450m-3; D-fix456-4 is the owner's): an honest host told a reserve sets
 * no rate that would be paid from it, and offers nothing at a raised rate that would. The same host told of none does.
 * The member's own check of an update_fee is what it was: nothing here fails a channel. */
static void reserve_and_fees(void)
{
    static const uint64_t told[] = {2337, 11737, 50000}, over[] = {500000, 500001, 600000, 1000000, UINT64_MAX};
    uint64_t at_half = 0;
    for (size_t i = 0; i < sizeof told / sizeof told[0]; i++) {
        uint8_t pre[32], hs[32];
        uint64_t top, free_top, most;
        start(0, told[i]);
        pay(900000);
        free_top = host_most(1);                                            /* told of none: down to P(r) or dust */
        S.host.e->cfg.host_reserve = told[i];
        top = host_most(1);
        CHECK(top > 100 && top < free_top);                                 /* Kills hostres-fee-ahead */
        /* at that rate the member fills its four places with payments that have an output: the worst it can do */
        CHECK(sim_call_fee(&S, &S.host, top + 1) == GZ_CHE_E_REFUSED && S.host.e->p.n_upd == 0);
        CHECK(sim_call_fee(&S, &S.host, top) == GZ_CHE_OK);
        for (int k = 0; k < (int)GZ_CHE_MAX_EACH_WAY; k++) {
            hash_of(pre, hs, ++seq);
            CHECK(sim_call_add(&S, &S.member, gz_ch_htlc_min(S.host.e->cfg.base.penalty_rate), hs, 900) == GZ_CHE_OK);
        }
        CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.commit_feerate == top &&
              S.member.e->p.own_state.n_htlcs == GZ_CHE_MAX_EACH_WAY);
        CHECK(host_output() >= told[i]);                                    /* the whole reserve, after every fee */
        CHECK(host_output() < told[i] + 1500);                              /* and no more kept than the rule asks */
        /* lower is never refused, down to the factory's own rate; the line there is L2a's again */
        CHECK(sim_call_fee(&S, &S.host, 100) == GZ_CHE_OK && sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.commit_feerate == 100 && !S.member.e->p.failed && !S.host.e->p.failed);
        sim_free(&S);

        /* a raised rate first, then the most the host pays in at it */
        start(0, told[i]);
        S.host.e->cfg.host_reserve = told[i];
        pay(800000);
        CHECK(sim_call_fee(&S, &S.host, 5000) == GZ_CHE_OK && sim_sync(&S) == 0);
        most = host_most(0);
        CHECK(most > 100000 && most < 200000 - told[i]);
        pay(most);
        CHECK(host_output() >= told[i]);                                    /* Kills hostres-fee-offer */
        sim_free(&S);
    }
    /* Told more by record 34 than a join may declare (half the channel, terms.md 4.2a): the fee goes by that half, so no
     * member holds the rate at the factory's for good (D-rev450d-1). Offers still go by what was told. */
    for (size_t i = 0; i < sizeof over / sizeof over[0]; i++) {
        uint8_t pre[32], hs[32];
        uint64_t top;
        start(0, 0);
        pay(480000);                                                        /* the host has 520,000: 20,000 over the half */
        S.host.e->cfg.host_reserve = over[i];
        top = host_most(1);
        if (i == 0) at_half = top;
        CHECK(top > 40000 && top < 60000 && top == at_half);   /* Kills hostres-fee-cap, hostres-fee-cap-none, hostres-fee-cap-funding */
        CHECK(sim_call_fee(&S, &S.host, top) == GZ_CHE_OK && sim_sync(&S) == 0);
        CHECK(host_output() >= 500000 && host_output() < 520000 && !S.member.e->p.failed && !S.host.e->p.failed);
        CHECK(sim_call_fee(&S, &S.host, 100) == GZ_CHE_OK && sim_sync(&S) == 0);
        hash_of(pre, hs, ++seq);
        CHECK((sim_call_add(&S, &S.host, 20000, hs, 900) == GZ_CHE_OK) == (i == 0));   /* at the factory's rate: to the half, not past it */
        sim_free(&S);
    }
}

static void host_reserve(void)
{
    uint8_t pre[32], hs[32];
    uint64_t id, mine, rule39;
    const uint64_t most = 1000000 - 2337;
    rogue_host = 1;
    /* to the line, exactly; one sat above it is never on a commitment */
    start(0, 2337);
    CHECK(S.host.e->cfg.host_reserve == 0);
    pay(900000);
    CHECK(offer(most - 900000 + 1, 900, &id) == GZ_CHE_WHY_RESERVE && host_keeps() == 100000);   /* Kills hostres-l2a */
    pay(most - 900000);
    CHECK(S.member.e->p.own_state.member_balance == most && host_keeps() == 2337);
    CHECK(offer(1, 900, &id) == GZ_CHE_WHY_RESERVE && host_keeps() == 2337);
    sim_free(&S);
    /* behind the member's own payment: 97,664 in would leave 947,664 held now, but 997,664 once the host fails the
     * 50,000 on their way out, a sat past the line. Counted from the start */
    start(0, 2337);
    pay(900000);
    hash_of(pre, hs, ++seq);
    mine = S.member.e->p.next_id;
    CHECK(sim_call_add(&S, &S.member, 50000, hs, 900) == GZ_CHE_OK && sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 850000);
    CHECK(offer(97664, 900, &id) == GZ_CHE_WHY_RESERVE);                    /* Kills hostres-l2a-own-pending */
    pay(97663);
    CHECK(sim_call_fail(&S, &S.host, mine) == GZ_CHE_OK && sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == most && host_keeps() == 2337);
    sim_free(&S);
    rogue_host = 0;
    /* the honest host keeps both rules and stops at the tighter of the two. 2,337: rule 39's margin for payments still
     * to come is a little more at this rate, told of the reserve or not; 11,737: the reserve, to the satoshi. What it
     * offers is committed: the member's line is never met */
    start(0, 2337);
    pay(900000);
    rule39 = host_most(0);
    CHECK(rule39 < most - 900000);
    S.host.e->cfg.host_reserve = 2337;
    CHECK(host_most(0) == rule39);
    S.host.e->cfg.host_reserve = 11737;
    CHECK(host_most(0) == 1000000 - 11737 - 900000);                         /* Kills hostres-host-offer, hostres-fee-at-r */
    CHECK(offer(host_most(0), 900, &id) == 0 && host_keeps() == 11737);
    sim_free(&S);
    /* the honest host, told the same value, offers to the line and no further */
    start(0, 2337);
    S.host.e->cfg.host_reserve = 2337;
    pay(900000);
    CHECK(gz_che_offer_fits(S.host.e, most - 900000) == 1);
    CHECK(gz_che_offer_fits(S.host.e, most - 900000 + 1) == 0);              /* Kills hostres-host-offer */
    hash_of(pre, hs, ++seq);
    CHECK(sim_call_add(&S, &S.host, most - 900000 + 1, hs, 900) == GZ_CHE_E_REFUSED);
    /* told more than the channel holds: nothing at all, and no wrap */
    S.host.e->cfg.host_reserve = 1000000;
    CHECK(gz_che_offer_fits(S.host.e, 1) == 0);
    S.host.e->cfg.host_reserve = UINT64_MAX;
    CHECK(gz_che_offer_fits(S.host.e, 1) == 0 && gz_che_offer_fits(S.host.e, GZ_CH_MAX_AMOUNT) == 0);   /* Kills hostres-room-wrap */
    sim_free(&S);
}

/* ---- SIM-CH-9 and CH-2: L2, L2a, L4, L5 (rule 16, CAPS) ---- */
static void caps(void)
{
    uint64_t id, why;
    /* L4: 60,000 in flight accepted, 60,001 refused */
    start(60000, 0);
    CHECK(offer(60000, 900, &id) == 0 && has_payment(&S.member.e->p.own_state, 60000));
    why = offer(1, 900, &id);
    if (GZ_CH_RULE(GZ_CH_RULE_CAPS)) {
        CHECK(why == GZ_CHE_WHY_IN_FLIGHT && S.member.e->p.own_state.n_htlcs == 1);
    } else {
        /* the loss: 60,001 in flight against the member's limit */
        CHECK(why == 0 && S.member.e->p.own_state.n_htlcs == 2);
        sim_free(&S);
        return;
    }
    CHECK(S.member.e->p.own_state.member_balance == 0);   /* nothing credited */
    sim_free(&S);
    /* L5: before any copy acknowledged, at most UNPROTECTED_MAX (10,000) */
    start(0, 0);
    env()->copy_any = 0;
    CHECK(gz_che_unprotected_max(S.member.e) == 10000);
    CHECK(offer(10000, 900, &id) == 0);
    CHECK(offer(2220, 900, &id) == GZ_CHE_WHY_COPY && S.member.e->p.own_state.n_htlcs == 1);
    sim_free(&S);
    /* ... the member's own pending payment counted, which comes back if it fails: the signer's cap, exactly
     * (signer-process.md A5, C3). 9,000 held, 3,000 of it on the way out */
    start(0, 0);
    env()->copy_any = 0;
    pay(9000);
    {
        uint8_t pre[32], hs[32];
        hash_of(pre, hs, ++seq);
        CHECK(sim_call_add(&S, &S.member, 3000, hs, 900) == GZ_CHE_OK && sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 6000);
        CHECK(offer(1001, 900, &id) == GZ_CHE_WHY_COPY);   /* Kills sg-a5-l5-own */
        CHECK(offer(1000, 900, &id) == 0);
    }
    sim_free(&S);
    /* L2a (CH-2, proposed): balance + pending at channel_sat - host_reserve
     * accepted, one sat more refused */
    start(0, 5100);
    pay(900000);
    CHECK(S.member.e->p.own_state.member_balance == 900000);
    CHECK(offer(1000000 - 5100 - 900000 + 1, 900, &id) == GZ_CHE_WHY_RESERVE);
    CHECK(offer(1000000 - 5100 - 900000, 900, &id) == 0 && has_payment(&S.member.e->p.own_state, 94900));
    CHECK(S.member.e->p.own_state.member_balance == 900000);
    sim_free(&S);
    /* L2 (CH-14): above channel_sat refused, before the floor is asked; an
     * honest host's own floor never lets it offer that, so a host that
     * does is played here */
    start(0, 0);
    pay(900000);
    {
        gz_che_msg_t m;
        uint8_t pre[32], hs[32];
        hash_of(pre, hs, 500);
        memset(&m, 0, sizeof m);
        m.type = GZ_CHE_MSG_ADD;
        m.id = S.member.e->p.their_next_id;
        m.amount = 100001;
        m.cltv = 900;
        memcpy(m.hash, hs, 32);
        CHECK(gz_che_recv(S.member.e, &m, &S.out) == GZ_CHE_OK);
        CHECK(S.out.n == 1 && S.out.act[0].msg.type == GZ_CHE_MSG_REFUSED && S.out.act[0].msg.amount == GZ_CHE_WHY_CAP);
    }
    CHECK(S.member.e->p.own_state.member_balance == 900000 && S.member.e->p.own_state.n_htlcs == 0);
    sim_free(&S);
}

/* ---- SIM-CH-9 (L6, L7) and SIM-CH-15: one budget (rule 17, BUDGET) ---- */
static void budget(void)
{
    uint64_t id, hmin = gz_ch_htlc_min(10000), why;
    CHECK(hmin == 2220);
    /* SIM-CH-15: trimmed payments fill the budget to one sat short of
     * htlc_min - 1's room; htlc_min - 1 overflows, htlc_min does not count */
    start(0, 0);
    pay(20000);
    /* 7.5 under the ladder profile: 4 each way, so the budget is filled from
     * both sides: two trimmed payments of the member's, two of the host's */
    {
        uint8_t pre[32], hs[32];
        hash_of(pre, hs, 990);
        CHECK(sim_call_add(&S, &S.member, 2219, hs, 900) == GZ_CHE_OK);
        hash_of(pre, hs, 991);
        CHECK(sim_call_add(&S, &S.member, 2219, hs, 900) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
    }
    CHECK(offer(2219, 900, &id) == 0);
    CHECK(offer(1125, 900, &id) == 0);   /* 7,782: room for 2,218, one sat short of 2,219 */
    CHECK(S.member.e->p.own_state.n_htlcs == 4);
    why = offer(hmin - 1, 900, &id);
    if (GZ_CH_RULE(GZ_CH_RULE_BUDGET)) {
        CHECK(why == GZ_CHE_WHY_BUDGET);
    } else {
        /* the loss: 10,000 sat unprotected, above UNPROTECTED_MAX's budget */
        CHECK(why == 0 && S.member.e->p.own_state.n_htlcs == 5);
        sim_free(&S);
        return;
    }
    CHECK(offer(hmin, 900, &id) == 0);   /* untrimmed, protected: not counted */
    CHECK(S.member.e->p.own_state.n_htlcs == 5 && S.member.e->p.own_state.member_balance == 20000 - 2 * 2219);
    /* the member's own offer that would overflow it: not sent; one inside it is */
    {
        uint8_t pre[32], hs[32];
        hash_of(pre, hs, 999);
        CHECK(sim_call_add(&S, &S.member, 2219, hs, 900) == GZ_CHE_E_REFUSED);
        CHECK(sim_call_add(&S, &S.member, 2218, hs, 900) == GZ_CHE_OK);
    }
    sim_free(&S);
    /* L7 (b): no counted server took a package lately: an incoming payment
     * needing the member's HTLC-success counts */
    start(0, 0);
    env()->pkg_ok = 0;
    CHECK(offer(9000, 900, &id) == 0);
    CHECK(offer(1001, 900, &id) == GZ_CHE_WHY_BUDGET);
    env()->pkg_ok = 1;
    CHECK(offer(1001, 900, &id) == 0);
    sim_free(&S);
    /* L7 (a) and P-1: a coinless member while fees are high; at release the
     * budget is checked again, and a payment over it is failed back */
    start(0, 0);
    S.member.e->cfg.coinless = 1;
    CHECK(offer(9000, 900, &id) == 0);
    {
        uint64_t id2;
        uint8_t pre[32], hs[32];
        CHECK(offer(9000, 900, &id2) == 0);   /* calm fees: committed */
        env()->fee_high = 1;                  /* then fees rise: 18,000 unprotected */
        hash_of(pre, hs, seq);
        CHECK(sim_call_fulfill(&S, &S.member, id2, pre) == GZ_CHE_E_REFUSED);
        CHECK(gz_che_must_fail_back(S.member.e, id2));
        CHECK(sim_call_fail(&S, &S.member, id2) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 0 && S.member.e->p.own_state.n_htlcs == 1);
    }
    sim_free(&S);
    /* rev2nd203 M-5: a released payment still on the host's commitment.
     * The direct claim on the host's commitment is not built (SL2-D3b's
     * blank), so if the host publishes that commitment the member cannot
     * take the 9,000 it released: it counts in the budget until the host
     * removes it, whatever coins the member holds. */
    start(0, 0);
    CHECK(offer(9000, 900, &id) == 0);   /* untrimmed, protected: not counted */
    {
        uint8_t pre[32], hs[32], pre2[32], hs2[32];
        hash_of(pre, hs, seq);
        env()->copy_through = S.member.e->p.other_revoked;
        CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);   /* sent, not yet delivered */
        CHECK(has_payment(&S.member.e->p.other_state, 9000));             /* still on the host's latest */
        hash_of(pre2, hs2, 998);
        /* 9,000 released and exposed + 2,219 trimmed = 11,219 > 10,000 */
        CHECK(sim_call_add(&S, &S.member, 2219, hs2, 900) == GZ_CHE_E_REFUSED);
        CHECK(sim_sync(&S) == 0);   /* the host removes it: it is the member's balance */
        CHECK(!has_payment(&S.member.e->p.other_state, 9000) && S.member.e->p.own_state.member_balance == 9000);
        CHECK(sim_call_add(&S, &S.member, 2219, hs2, 900) == GZ_CHE_OK);   /* nothing exposed now */
    }
    sim_free(&S);
}

/* ---- SIM-CH-9 (L8): one block short is failed back (rule 18, EXPIRY) ---- */
static void expiry(void)
{
    uint64_t id;
    uint8_t pre[32], hs[32];
    int r;
    start(0, 0);
    CHECK(offer(30000, 640, &id) == 0);   /* tip 600 + 40: at the limit */
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 30000);
    CHECK(offer(30000, 639, &id) == 0);   /* committed as BOLT 2 requires ... */
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    r = sim_call_fulfill(&S, &S.member, id, pre);
    if (GZ_CH_RULE(GZ_CH_RULE_EXPIRY)) {
        /* ... then failed back, never fulfilled: nothing credited */
        CHECK(r == GZ_CHE_E_REFUSED && gz_che_must_fail_back(S.member.e, id));
        CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 30000 && S.member.e->p.own_state.n_htlcs == 0);
    } else {
        /* the loss: the secret released for a payment the member cannot
         * claim on chain before its expiry; the host's timeout path takes it */
        CHECK(r == GZ_CHE_OK && S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_FULFILL);
        sim_free(&S);
        return;
    }
    /* the tip at host_stop_credit: no payment kept */
    env()->tip = 10000;
    CHECK(offer(30000, 20000, &id) == 0 && gz_che_must_fail_back(S.member.e, id));
    sim_free(&S);
}

/* ---- I-2 (CLAIM-SAFETY 9.7; payment.md section 0): L8a, the acceptance
 * floor, is what commit and release ask; L8b, the own route's window, gates
 * no payment. Engine-level numbers: floor 30, own route 40, tip 600 (rule
 * 18, EXPIRY); the floor's formula is standin()'s ---- */
static void i2_floor(void)
{
    gz_che_config_t cfg;
    gz_che_t *e = calloc(1, sizeof *e);
    uint64_t id, why;
    uint8_t pre[32], hs[32];
    int r;
    start(0, 0);
    S.member.cfg.accept_delta = 30;
    S.member.e->cfg.accept_delta = 30;
    /* a floor above the own route's window is refused at init (fail closed) */
    cfg = S.member.cfg;
    cfg.accept_delta = cfg.min_expiry_delta + 1u;
    CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_E_ARG);   /* Kills ch-i2-init. */
    cfg.accept_delta = cfg.min_expiry_delta;
    CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_OK);
    free(e);
    /* at the floor, 10 blocks inside the own route's window: committed,
     * released, credited to the satoshi (failed back before I-2) */
    CHECK(offer(7000, 630, &id) == 0 && has_payment(&S.member.e->p.own_state, 7000));
    CHECK(!gz_che_must_fail_back(S.member.e, id));
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);   /* Kills ch-i2-floor. */
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 7000 && S.member.e->p.own_state.n_htlcs == 0);
    /* one block under the floor: committed as BOLT 2 requires, failed back,
     * nothing credited */
    why = offer(7000, 629, &id);
    CHECK(why == 0 && gz_che_must_fail_back(S.member.e, id));
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    r = sim_call_fulfill(&S, &S.member, id, pre);
    CHECK(r == GZ_CHE_E_REFUSED && S.member.sent[S.member.n_sent - 1].type != GZ_CHE_MSG_FULFILL);
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 7000 && S.member.e->p.own_state.n_htlcs == 0);
    /* committed at the floor, released only after two blocks: at release the
     * floor is asked again (PM-16), so it is failed back */
    CHECK(offer(7000, 631, &id) == 0 && !gz_che_must_fail_back(S.member.e, id));
    env()->tip = 602;
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_REFUSED && gz_che_must_fail_back(S.member.e, id));
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 7000);
    /* no floor set (0): the own route's window is the floor, as before I-2 */
    S.member.e->cfg.accept_delta = 0;
    CHECK(offer(7000, 602 + 39, &id) == 0 && gz_che_must_fail_back(S.member.e, id));   /* Kills ch-i2-fallback. */
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 7000 && S.member.e->p.own_state.n_htlcs == 0);
    sim_free(&S);
}

/* ---- qr197 M1: until the wallet sets the chain environment the member
 * takes no payment in and releases none, and zero settings for L8 are
 * refused (rule 18, EXPIRY) ---- */
static void no_env(void)
{
    gz_che_config_t cfg;
    gz_che_t *e = calloc(1, sizeof *e);
    gz_che_env_t real;
    uint8_t pre[32], hs[32], pre2[32], hs2[32];
    uint64_t id, id2, why;
    int r;
    start(0, 0);   /* the chain's tip is 600, L8's delta 40 */
    /* within UNPROTECTED_MAX: L5, L7 and L9 do not apply, L8 alone */
    CHECK(gz_che_unprotected_max(S.member.e) >= 7000);
    real = *env();
    if (GZ_CH_RULE(GZ_CH_RULE_EXPIRY)) {
        cfg = S.member.cfg;
        cfg.min_expiry_delta = 0;
        CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_E_ARG);
        cfg = S.member.cfg;
        cfg.host_stop_credit = 0;
        CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_E_ARG);
    }
    free(e);
    /* a payment committed while the tip was known (expiry 700) */
    CHECK(offer(4000, 700, &id) == 0);
    hash_of(pre, hs, seq);
    /* the program restarts the member and never sets the environment */
    S.member.forget_env = 1;
    CHECK(sim_restart(&S, &S.member));
    CHECK(sim_reconnect(&S) == 0);
    /* an expired payment: 639 < 600 + 40 */
    why = offer(3000, 639, &id2);
    hash_of(pre2, hs2, seq);
    r = sim_call_fulfill(&S, &S.member, id2, pre2);
    if (!GZ_CH_RULE(GZ_CH_RULE_EXPIRY)) {
        /* the loss: taken in on tip 0, and its secret released for a payment
         * the member cannot claim before its expiry */
        CHECK(why == 0 && has_payment(&S.member.e->p.own_state, 3000));
        CHECK(r == GZ_CHE_OK && S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_FULFILL &&
              S.member.sent[S.member.n_sent - 1].id == id2);
        sim_free(&S);
        return;
    }
    CHECK(why == GZ_CHE_WHY_ENV && r != GZ_CHE_OK);
    CHECK(S.member.e->p.own_state.n_htlcs == 1 && S.member.e->p.own_state.htlcs[0].cltv_expiry == 700);
    /* nor is the good one released: it waits */
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_WAIT);
    CHECK(S.member.sent[S.member.n_sent - 1].type != GZ_CHE_MSG_FULFILL);
    CHECK(S.member.e->p.own_state.member_balance == 0);
    /* the wallet sets it: released, credited */
    gz_che_set_env(S.member.e, &real);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 4000 && S.member.e->p.own_state.n_htlcs == 0);
    sim_free(&S);
}

/* ---- C463: the stand-in L8 settings the channel part gives a member before
 * SL2-B9 (channel_standin.h), in the engine: the delta for the deepest tree
 * is never short of a depth-3 member's own requirement, and with no factory
 * end height no payment is kept (rule 18, EXPIRY) ---- */
static void standin(void)
{
    uint32_t delta = gz_ch_standin_delta(GZ_NODE_EXIT_MAX_DEPTH), d;
    uint64_t id, why;
    uint8_t pre[32], hs[32];
    int r;
    /* the arithmetic: (n + 1)·A + (B − 1) + M with n = d + 3, signet's A 6, B 3, M 14 */
    CHECK(gz_ch_final_delta(2, 6, 3, 14) == 52);   /* pay-api's fixed n = 5: the depth-2 value */
    CHECK(gz_ch_final_delta(3, 6, 3, 14) == 58);   /* a depth-3 member's own requirement */
    CHECK(GZ_NODE_EXIT_MAX_DEPTH == 8u && delta == 88);
    /* I-2's floor (fix round 1): the window + M_host + A, 88 at depth 8; at
     * signet's constants (M = M_host + A = 14) it is the delta itself, and
     * at the real factory's M (152) 138 below it */
    CHECK(gz_ch_standin_accept_delta(GZ_NODE_EXIT_MAX_DEPTH) == 88u && gz_ch_accept_delta(2, 6, 3, 8) == 52u);
    for (d = 0; d <= GZ_NODE_EXIT_MAX_DEPTH; d++) {
        CHECK(gz_ch_accept_delta(d, 6, 3, 8) == gz_ch_final_delta(d, 6, 3, 14));
        CHECK(gz_ch_accept_delta(d, 6, 3, 8) + 138u == gz_ch_final_delta(d, 6, 3, 152));
    }
    for (d = 0; d <= GZ_NODE_EXIT_MAX_DEPTH; d++) CHECK(delta >= gz_ch_final_delta(d, 6, 3, 14));
    /* in the engine, at tip 600: a payment that meets the depth-3 requirement but
     * not the stand-in delta is failed back; at the stand-in delta it is kept */
    start(0, 0);
    S.member.cfg.min_expiry_delta = delta;
    S.member.e->cfg.min_expiry_delta = delta;
    CHECK(offer(4000, 600 + delta, &id) == 0);
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 4000);
    why = offer(4000, 600 + gz_ch_final_delta(3, 6, 3, 14), &id);
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    r = sim_call_fulfill(&S, &S.member, id, pre);
    if (!GZ_CH_RULE(GZ_CH_RULE_EXPIRY)) {
        /* the loss: a secret released for a payment that expires before a
         * member deeper than depth 3 could claim it on chain */
        CHECK(why == 0 && r == GZ_CHE_OK && S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_FULFILL);
        sim_free(&S);
        return;
    }
    CHECK(why == 0 && r == GZ_CHE_E_REFUSED && gz_che_must_fail_back(S.member.e, id));
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 4000 && S.member.e->p.own_state.n_htlcs == 0);
    /* no factory end height: the stand-in stop, reached by every known tip, so
     * even a payment far from its expiry is failed back and nothing is credited */
    S.member.e->cfg.host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;
    CHECK(env()->tip >= GZ_CH_STANDIN_STOP_UNKNOWN);
    why = offer(4000, 600 + 10 * delta, &id);
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(why == 0 && gz_che_must_fail_back(S.member.e, id));
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_REFUSED);
    CHECK(S.member.sent[S.member.n_sent - 1].type != GZ_CHE_MSG_FULFILL);
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 4000 && S.member.e->p.own_state.n_htlcs == 0);
    sim_free(&S);
}

/* ---- SIM-CH-8 (L9): above UNPROTECTED_MAX, no release until a counting
 * copy holds the record (rule 19, COPY_WAIT) ---- */
static void sim_ch_8(void)
{
    uint64_t id;
    uint8_t pre[32], hs[32];
    int r;
    start(0, 0);
    /* below the cap: no wait */
    CHECK(offer(5000, 900, &id) == 0);
    hash_of(pre, hs, seq);
    CHECK(env()->copy_through == GZ_CHE_NONE);
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    /* above it: the tower is slow */
    CHECK(offer(50000, 900, &id) == 0);
    hash_of(pre, hs, seq);
    r = sim_call_fulfill(&S, &S.member, id, pre);
    if (GZ_CH_RULE(GZ_CH_RULE_COPY_WAIT)) {
        CHECK(r == GZ_CHE_E_WAIT && S.member.sent[S.member.n_sent - 1].type != GZ_CHE_MSG_FULFILL);
        env()->copy_through = S.member.e->p.other_revoked - 1;   /* one entry short */
        CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_WAIT);
        env()->copy_through = S.member.e->p.other_revoked;
        CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 55000);
    } else {
        /* the loss: released while no copy holds the record of the host's
         * revoked states (CH-20 (b)) */
        CHECK(r == GZ_CHE_OK);
    }
    sim_free(&S);
}

/* ---- Critic round of #354, LT-01 (e): the release check counts the
 * payment being released, in both of L9's quantities. A payment that takes
 * the member past UNPROTECTED_MAX is held until a counting copy has
 * acknowledged; one that does not is released at once (rule 19, COPY_WAIT;
 * D-354-7: held; in the program (no copy) failed back at L8) ---- */
static void release_counts(void)
{
    uint64_t id;
    uint8_t pre[32], hs[32];
    int k;
    /* balance + pending incoming: 7,000 settled + 3,000 = 10,000, the cap:
     * released with no copy (a small payment) */
    start(0, 0);
    pay(7000);
    CHECK(offer(3000, 900, &id) == 0);
    hash_of(pre, hs, seq);
    CHECK(env()->copy_through < S.member.e->p.other_revoked);   /* no copy of the latest */
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 10000);
    sim_free(&S);
    /* 7,000 + 3,001 = 10,001: the counted value includes the payment, so it
     * is held (without it, 7,000 would pass); released once the copy holds
     * the record. Kills ce-l9-pin */
    start(0, 0);
    pay(7000);
    CHECK(offer(3001, 900, &id) == 0);
    hash_of(pre, hs, seq);
    k = sim_call_fulfill(&S, &S.member, id, pre);
    if (GZ_CH_RULE(GZ_CH_RULE_COPY_WAIT)) {
        CHECK(k == GZ_CHE_E_WAIT && S.member.sent[S.member.n_sent - 1].type != GZ_CHE_MSG_FULFILL);
        CHECK(!gz_che_must_fail_back(S.member.e, id));   /* held, not refused */
        env()->copy_through = S.member.e->p.other_revoked;
        CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 10001);
    } else {
        CHECK(k == GZ_CHE_OK);   /* the loss: 10,001 released with no copy (CH-20 (b)) */
    }
    sim_free(&S);
    /* the L6 budget after the release: 9,000 settled, then four trimmed
     * payments of the member's (8,000, counted) leave a balance of 1,000;
     * the host's 3,000 (untrimmed, protected while pending: not counted)
     * gives balance + pending 4,000, inside the cap, but once released it
     * stays on the host's commitment, whose claim is not wired (CE-4), and
     * the budget is 8,000 + 3,000 = 11,000. Held until the copy; without
     * the payment counted, 8,000 would pass. Kills ce-release-candidate, ce-l9-budget */
    start(0, 0);
    pay(9000);
    for (k = 0; k < 4; k++) {
        hash_of(pre, hs, 900 + k);
        CHECK(sim_call_add(&S, &S.member, 2000, hs, 900) == GZ_CHE_OK);
    }
    CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 1000);
    CHECK(offer(3000, 900, &id) == 0 && has_payment(&S.member.e->p.own_state, 3000));
    hash_of(pre, hs, seq);
    k = sim_call_fulfill(&S, &S.member, id, pre);
    if (GZ_CH_RULE(GZ_CH_RULE_COPY_WAIT)) {
        CHECK(k == GZ_CHE_E_WAIT && !gz_che_must_fail_back(S.member.e, id));
        env()->copy_through = S.member.e->p.other_revoked;
        CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 4000);
    } else {
        CHECK(k == GZ_CHE_OK);   /* the loss: 11,000 unprotected once released, with no copy */
    }
    sim_free(&S);
    /* the same with the host's payment at 2,000, trimmed, so counted while
     * pending: the budget after the release is 8,000 + 2,000 = 10,000, the
     * payment counted once, never twice: released at once. Kills ce-release-once */
    start(0, 0);
    pay(9000);
    for (k = 0; k < 4; k++) {
        hash_of(pre, hs, 910 + k);
        CHECK(sim_call_add(&S, &S.member, 2000, hs, 900) == GZ_CHE_OK);
    }
    CHECK(sim_sync(&S) == 0);
    CHECK(offer(2000, 900, &id) == 0);
    hash_of(pre, hs, seq);
    CHECK(env()->copy_through < S.member.e->p.other_revoked);
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 3000);
    sim_free(&S);
}

/* ---- SIM-CH-18 and SIM-CH-21: CN-15a (rule 20, RATE) ---- */
static void sim_ch_18(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    int side;
    CHECK(chw_init(&S.w, ctx));
    for (side = 0; side < 2; side++) {
        chw_state(&S.w, &st, 0);
        memcpy(st.pcp_host, S.w.member_K, 33);
        memcpy(st.pcp_member, S.w.member_K, 33);
        st.commit_feerate = 100;   /* R */
        CHECK(gz_ch_build_commitment(ctx, &st, (gz_ch_side_t)side, &c) == GZ_CH_OK);
        CHECK(gz_ch_check_rate(&c, 100) == GZ_CH_OK);
        CHECK(c.fee_commit == (100 * c.vsize + 999) / 1000);
        /* its own rate R - 1 sat/kvB: the fee over its own size */
        c.fee_commit = 99 * c.vsize / 1000;
        if (GZ_CH_RULE(GZ_CH_RULE_RATE)) {
            CHECK(gz_ch_check_rate(&c, 100) == GZ_CH_E_RATE);
        } else {
            CHECK(gz_ch_check_rate(&c, 100) == GZ_CH_OK);   /* the loss: co-signed below R */
            continue;
        }
        c.fee_commit = (100 * c.vsize + 999) / 1000;
        c.tx.n_out--;   /* without its anchor */
        CHECK(gz_ch_check_rate(&c, 100) == GZ_CH_E_RATE);
    }
    chw_free(&S.w);
#if GZ_CH_RULE_OFF == 0
    /* SIM-CH-21: an opening at commit_feerate below R does not start */
    CHECK(sim_init(&S, ctx, 1, 1));
    {
        gz_che_t *e = calloc(1, sizeof *e);
        gz_che_config_t cfg = S.member.cfg;
        cfg.base.commit_feerate = 99;
        CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_E_ARG);
        free(e);
    }
    sim_free(&S);
#endif
}

/* ---- Slice 3, piece S3-4 (docs/SLICE-3-PLAN.md 7.2 rule 3, 7.3 rule 3; exit.md
 * 6.1, 6.4): what the member's wallet holds back (the environment's hold), and
 * the channel stopped by its own close request (gz_che_closing). */
static void hold(void)
{
    uint64_t id;
    uint8_t pre[32], hs[32];
    start(0, 0);
    pay(30000);   /* nothing held back: paid */
    CHECK(S.member.e->p.own_state.member_balance == 30000);
    /* the pre-freeze: a new incoming payment is committed and failed back, never credited */
    env()->hold = GZ_CHE_HOLD_NEW;
    CHECK(offer(30000, 900, &id) == 0 && gz_che_must_fail_back(S.member.e, id));   /* Kills ch-hold-new-off. */
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_REFUSED);
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 30000 && S.member.e->p.own_state.n_htlcs == 0);
    /* ... while one in flight before it still settles */
    env()->hold = 0;
    CHECK(offer(20000, 900, &id) == 0 && !gz_che_must_fail_back(S.member.e, id));
    env()->hold = GZ_CHE_HOLD_NEW;
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);                  /* Kills ch-hold-new-blocks-release. */
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000);
    /* the watch is not back: one in flight is not released, it fails back; nothing is credited */
    env()->hold = 0;
    CHECK(offer(10000, 900, &id) == 0 && !gz_che_must_fail_back(S.member.e, id));
    env()->hold = GZ_CHE_HOLD_RELEASE;
    hash_of(pre, hs, seq);
    env()->copy_through = S.member.e->p.other_revoked;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_REFUSED && gz_che_must_fail_back(S.member.e, id));   /* Kills ch-hold-release-off. */
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.member.e->p.own_state.n_htlcs == 0);
    /* ... and none is taken in */
    CHECK(offer(10000, 900, &id) == 0 && gz_che_must_fail_back(S.member.e, id));   /* Kills ch-hold-release-new. */
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    /* its own close request: the member's channel only, stopped for good */
    env()->hold = 0;
    CHECK(gz_che_closing(NULL) == GZ_CHE_E_STATE);
    CHECK(gz_che_closing(S.host.e) == GZ_CHE_E_STATE && !S.host.e->p.stopped);     /* Kills ch-closing-host. */
    CHECK(gz_che_closing(S.member.e) == GZ_CHE_OK && S.member.e->p.stopped == 1);  /* Kills ch-closing-not-stopped. */
    CHECK(gz_che_closing(S.member.e) == GZ_CHE_OK && S.member.e->p.stopped == 1);
    hash_of(pre, hs, ++seq);
    CHECK(sim_call_add(&S, &S.member, 1000, hs, 900) == GZ_CHE_E_STATE);          /* nothing more is added ... */
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_STATE);             /* ... or released */
    CHECK(S.member.e->p.own_state.member_balance == 50000);
    sim_free(&S);
    /* the host's own stop (its recovery): the host's channel only, and nothing of it moves again */
    start(0, 0);
    pay(30000);
    CHECK(gz_che_host_stop(NULL) == GZ_CHE_E_STATE);
    CHECK(gz_che_host_stop(S.member.e) == GZ_CHE_E_STATE && !S.member.e->p.stopped);   /* Kills ch-host-stop-member. */
    CHECK(gz_che_host_stop(S.host.e) == GZ_CHE_OK && S.host.e->p.stopped == 1);        /* Kills ch-host-stop-not-stopped. */
    CHECK(gz_che_host_stop(S.host.e) == GZ_CHE_OK && S.host.e->p.stopped == 1);
    {
        const uint64_t own = S.host.e->p.own_n, other = S.host.e->p.other_n;
        hash_of(pre, hs, ++seq);
        CHECK(sim_call_add(&S, &S.host, 1000, hs, 900) == GZ_CHE_E_STATE);
        (void)sim_call_add(&S, &S.member, 1000, hs, 900);                              /* the member goes on: unheard */
        (void)sim_sync(&S);
        CHECK(S.host.e->p.own_n == own && S.host.e->p.other_n == other && !S.host.e->p.failed);
        CHECK(S.host.e->p.own_state.member_balance == 30000 && S.host.e->p.own_state.n_htlcs == 0);
    }
    sim_free(&S);
    /* not during the opening */
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(gz_che_host_stop(S.host.e) == GZ_CHE_E_STATE && !S.host.e->p.stopped);       /* Kills ch-host-stop-opening. */
    CHECK(gz_che_closing(S.member.e) == GZ_CHE_E_STATE && !S.member.e->p.stopped);   /* Kills ch-closing-opening. */
    sim_free(&S);
    /* the member's close_request comes on a new connection with no channel_reestablish (it stopped the
     * channel: CH-21, D12): the host, waiting for one, takes it and stops */
    {
        gz_che_out_t *o = malloc(sizeof *o);
        gz_che_msg_t *m = calloc(1, sizeof *m);
        CHECK(o && m);
        start(0, 0);
        if (o && m) {
            CHECK(gz_che_reconnect(S.host.e, o) == GZ_CHE_OK && S.host.e->p.reest == 1);
            m->type = GZ_CHE_MSG_ADD;
            CHECK(gz_che_recv(S.host.e, m, o) == GZ_CHE_E_STATE && !S.host.e->p.stopped);
            m->type = GZ_CHE_MSG_CLOSE;
            CHECK(gz_che_recv(S.host.e, m, o) == GZ_CHE_OK);                       /* Kills ch-close-waits-reest. */
            CHECK(S.host.e->p.stopped == 1 && S.host.e->p.reest == 0 && o->n >= 1 && o->act[0].kind == GZ_CHE_ACT_SAVE);
            /* a member waiting for the host's channel_reestablish does not take the host's close_request ahead
             * of it: the numbers are compared first (rev421b L-1). Kills ch-close-reest-member. */
            sim_free(&S);
            start(0, 0);
            CHECK(gz_che_reconnect(S.member.e, o) == GZ_CHE_OK && S.member.e->p.reest == 1);
            m->type = GZ_CHE_MSG_CLOSE;
            CHECK(gz_che_recv(S.member.e, m, o) == GZ_CHE_E_STATE && !S.member.e->p.stopped && S.member.e->p.reest == 1);
        }
        free(o);
        free(m);
        sim_free(&S);
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    cap_number();
    caps();
    host_reserve();
    reserve_and_fees();
    budget();
    expiry();
    no_env();
    standin();
    i2_floor();
    sim_ch_8();
    release_counts();
    sim_ch_18();
    hold();
#else
    (void)i2_floor;
    (void)host_reserve;
    (void)reserve_and_fees;
    (void)hold;
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_CAPS: caps(); break;
    case GZ_CH_RULE_BUDGET: budget(); break;
    case GZ_CH_RULE_EXPIRY:
        expiry();
        no_env();
        standin();
        break;
    case GZ_CH_RULE_COPY_WAIT:
        sim_ch_8();
        release_counts();
        break;
    case GZ_CH_RULE_RATE: sim_ch_18(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

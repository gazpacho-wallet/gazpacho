/* A host's fee change, or a payment it offers, never fails an honest channel (spec/channel.md 7.1; rule 39,
 * FLOOR_AHEAD), in the two-party simulator (sim_channel.h).
 *
 * The fault. Each side checked the host's floor on the two next commitments as they stood. An update not yet
 * acknowledged is in one side's commitments and not in the other's, and updates cross, so a later commitment held a fee
 * change (or a payment of the host's) together with a payment of the member's that it was never checked against. With
 * the host near its floor neither honest side could sign that commitment: the member failed the channel at the host's
 * commitment_signed, or the host's own signature was refused for good.
 *
 *   shortest   the four shortest histories that failed, in each order of signing
 *   exact      the most the host may set or offer, with the worst the member can still do crossing it: it holds, and
 *              one more would not; with a rate in force above the first one, and with a refused payment in the log
 *   slots      a member's slot that holds a payment without an output is emptied by the host and holds one with an
 *              output next, with no check of the host's between: the host's bound counts it as free
 *   lowered    a rate at or below the highest in force or pending is never refused for the commitments still to come
 *   window     no height of the host's side over its floor at which neither side may write
 *   histories  random histories of two honest sides (balances at both ends, fee changes, payments in flight, crossing
 *              updates, one message at a time, connections lost, programs stopped at any action and started again from
 *              their journals): none fails or stops, and each offer is taken or refused as the rule, worked out here by
 *              arithmetic from the specification, says
 *   stopped    the host's recovery stops its channel (HOST-RECOVERY.md part 2) at every point of a fee change: nothing
 *              more is proposed or signed, and the commitment it publishes is its last fully signed one
 *   hostile    HH-43: a host that uses fee changes to push a member out (docs/design-2026-12/THREAT-MODEL-2.md 5.2)
 *
 * Built again as test_channel_feechange_off39 with the rule off: the same histories then show the loss. And as
 * test_channel_feechange_off40 with the member's own check off: between honest sides nothing is lost, so the host's
 * check covers every commitment by itself; only a host that breaks the rule (hostile) then gets the member out.
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_hostpub.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RULE_ON GZ_CH_RULE(GZ_CH_RULE_FLOOR_AHEAD)
#define MEMBER_ON (RULE_ON && GZ_CH_RULE(GZ_CH_RULE_FLOOR_AHEAD_MEMBER))   /* the member checks its own offers too */
#define HMIN 2220u     /* htlc_min at the penalty rate of 10 sat/vB: twice the fee of a 111-vB penalty (4.6) */
#define SLOTS 4u       /* payments each way (7.5) */

static secp256k1_context *ctx;
static sim_t S;
static int seq;

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = (uint8_t)(k >> 8);
    pre[2] = (uint8_t)(k >> 16);
    pre[3] = 0x6d;
    gz_ch_sha256(pre, 32, h);
}

static void start(void)
{
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
}

/* A channel that stands with `balance` on the member's side from its opening (as the node's test builds open one,
 * CHP_CMD_OPEN's field 30): a state an honest host no longer pays its way into once the rule holds. */
static void start_with(uint64_t balance)
{
    CHECK(sim_init(&S, ctx, 1, 1));
    S.host.e->p.member_base = S.member.e->p.member_base = balance;
    CHECK(sim_open(&S));
    CHECK(S.host.e->p.own_state.member_balance == balance && S.member.e->p.own_state.member_balance == balance);
}

/* The member holding `amount` more, after a payment of the host's that it took. */
static void fund(uint64_t amount)
{
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, ++seq);
    CHECK(sim_call_add(&S, &S.host, amount, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, S.host.e->p.next_id - 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
}

static int due(const sim_node_t *nd)
{
    return gz_che_pending(nd->e) && !nd->e->p.waiting_revoke && nd->e->p.have_vnonce && !nd->e->p.failed &&
           !nd->e->p.reest;
}

/* Two honest programs to the end: every message delivered, and a side signs when the other's commitment lacks an
 * update. `order` 0: both sign at once; 1: the host first, the member answering; 2: the member first. 0 at the end, or
 * the engine's answer that stopped it: GZ_CHE_E_FAILED, the channel failed; GZ_CHE_E_REFUSED, a signature that is due
 * and that the engine will never give (the updates stay unsigned for good). */
static int run(int order)
{
    int guard, r;
    for (guard = 0; guard < 400; guard++) {
        int moved = 0;
        if ((r = sim_settle(&S)) != 0) return r;
        if (order != 2 && due(&S.host)) {
            if ((r = sim_call_commit(&S, &S.host)) != 0) return r;
            moved = 1;
        }
        if ((order == 0 || !moved) && due(&S.member)) {
            if ((r = sim_call_commit(&S, &S.member)) != 0) return r;
            moved = 1;
        }
        if (order == 2 && !moved && due(&S.host)) {
            if ((r = sim_call_commit(&S, &S.host)) != 0) return r;
            moved = 1;
        }
        if (!moved && S.host.in.head == S.host.in.tail && S.member.in.head == S.member.in.tail) return 0;
    }
    return -2;
}

static int same_state(const gz_ch_state_t *a, const gz_ch_state_t *b)
{
    return a->member_balance == b->member_balance && a->n_htlcs == b->n_htlcs && a->commit_feerate == b->commit_feerate;
}

/* Neither side failed, nothing waits, and each side's commitment is the one the other signed. */
static int healthy(void)
{
    const gz_che_persist_t *h = &S.host.e->p, *m = &S.member.e->p;
    return !h->failed && !m->failed && !gz_che_pending(S.host.e) && !gz_che_pending(S.member.e) &&
           same_state(&h->own_state, &m->other_state) && same_state(&m->own_state, &h->other_state) &&
           same_state(&h->own_state, &m->own_state);
}

/* A side's latest complete commitment, from its journal, spends the channel output. */
static int can_close(const sim_node_t *nd)
{
    const gz_che_persist_t *p = sim_last(nd);
    if (!p || p->own_n == GZ_CHE_NONE) return 1;
    return chw_spends(&S.w, &p->own_state, (gz_ch_side_t)p->role, p->own_sig, CHW_FUNDING);
}

/* The member's output on a commitment of `st` built for `side`. */
static uint64_t member_out(const gz_ch_state_t *st, gz_ch_side_t side)
{
    static gz_ch_commit_t c;
    if (gz_ch_build_commitment(ctx, st, side, &c) != GZ_CH_OK) return ~0ull;
    return c.member_main;
}

/* ---- what an engine would answer, asked of a copy: nothing is sent or kept ---- */

static gz_che_t PROBE;
static gz_che_out_t PROBE_OUT;

static int may_fee(uint64_t rate)
{
    PROBE = *S.host.e;
    return gz_che_update_fee(&PROBE, rate, &PROBE_OUT) == GZ_CHE_OK;
}

static int may_add_at(const sim_node_t *nd, uint64_t amount)
{
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, 0xffffff);
    PROBE = *nd->e;
    return gz_che_add(&PROBE, amount, hs, 700, &PROBE_OUT) == GZ_CHE_OK;
}

static int may_add(uint64_t amount) { return may_add_at(&S.host, amount); }
static int member_may_add(uint64_t amount) { return may_add_at(&S.member, amount); }

/* The highest rate up to `hi` the host's engine would set now; 0 when none. */
#define CEILING 1000000u   /* the member's ceiling in the simulator (CN-15) */
static uint64_t most_rate(uint64_t hi)
{
    uint64_t lo = 99;
    while (lo < hi) {
        uint64_t mid = (lo + hi + 1) / 2;
        if (may_fee(mid)) lo = mid;
        else hi = mid - 1;
    }
    return lo == 99 ? 0 : lo;
}

/* The largest payment the host's engine would offer now; 0 when none. */
static uint64_t most_add(void)
{
    uint64_t lo = 0, hi = CHW_FUNDING;
    while (lo < hi) {
        uint64_t mid = (lo + hi + 1) / 2;
        if (may_add(mid)) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

/* The most the member can hold with the host's floor kept on a state at `rate` with no payment (the code's own
 * check, used only to set a history up). */
static uint64_t most_held(uint64_t rate)
{
    gz_ch_state_t st;
    uint64_t lo = 0, hi = CHW_FUNDING;
    while (lo < hi) {
        uint64_t mid = (lo + hi + 1) / 2;
        chw_state(&S.w, &st, mid);
        st.commit_feerate = rate;
        memcpy(st.pcp_host, S.w.host.bp.payment, 33);
        memcpy(st.pcp_member, S.w.host.bp.payment, 33);
        if (gz_ch_check_floor(ctx, &st) == GZ_CH_OK) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

/* ---- shortest: the four shortest histories that failed ----
 *
 * The member holds all that the host's floor allows once the host's update is in (a rate of 20 sat/vB, or a payment
 * of 1,000 sat without an output of its own). The member offers a payment of 5,000 sat. The host makes its update:
 * after the member's payment reached it and before any signature, or with the two crossing. Each update holds alone;
 * the commitment that holds both would leave the host's side under its floor. */
static void shortest(void)
{
    int fee, cross, order;
    for (fee = 0; fee <= 1; fee++)
        for (cross = 0; cross <= 1; cross++)
            for (order = 0; order <= 2; order++) {
                uint8_t pre[32], hs[32];
                int r, end;
                CHECK(sim_init(&S, ctx, 1, 1));
                {
                    uint64_t at = fee ? most_held(20000) : most_held(100) - 1000;
                    sim_free(&S);
                    start_with(at);
                }
                hash_of(pre, hs, ++seq);
                CHECK(sim_call_add(&S, &S.member, 5000, hs, 700) == GZ_CHE_OK);
                if (!cross) CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
                hash_of(pre, hs, ++seq);
                r = fee ? sim_call_fee(&S, &S.host, 20000) : sim_call_add(&S, &S.host, 1000, hs, 700);
                end = run(order);
                if (RULE_ON) {
                    /* the host does not make the update; the member's payment is committed and the channel goes on */
                    CHECK(r == GZ_CHE_E_REFUSED);   /* Kills ffa-off, ffa-fee-unchecked, ffa-add-unchecked, ffa-member-only, ffa-rate-ignored. */
                    CHECK(end == 0 && healthy());
                    CHECK(S.host.e->p.own_state.n_htlcs == 1 && S.host.e->p.own_state.commit_feerate == 100);
                    CHECK(can_close(&S.host) && can_close(&S.member));
                } else {
                    /* the loss: the update is made, and no honest side can sign the commitment with both. The member
                     * fails the channel when it should sign the host's (13.3); where the host is to sign first its
                     * own engine refuses, now and at every later try, and both updates stay unsigned for good */
                    CHECK(r == GZ_CHE_OK);
                    CHECK(end == GZ_CHE_E_FAILED || end == GZ_CHE_E_REFUSED);
                    CHECK((end == GZ_CHE_E_FAILED) == (S.member.e->p.failed || S.host.e->p.failed));
                    if (end == GZ_CHE_E_REFUSED) CHECK(run(order) == GZ_CHE_E_REFUSED && !healthy());
                }
                if (end != 0)
                    printf("  shortest: %s, %s, order %d: %s\n", fee ? "update_fee 20000" : "host payment 1000",
                           cross ? "crossing" : "after the member's payment arrived", order,
                           end == GZ_CHE_E_FAILED ? "the channel FAILED" : "a due signature refused for good");
                sim_free(&S);
            }
}

/* ---- exact: the most the host may set or offer holds against the worst the member can still do, and no more ----
 *
 * The member's worst, crossing the host's update: all four of its slots used by payments with an output of their own,
 * and its balance down to 1 sat (raised to 330 at the host's cost, 4.5). */
static void member_worst(void)
{
    uint8_t pre[32], hs[32];
    uint64_t bal = S.member.e->p.own_state.member_balance;
    uint32_t i;
    for (i = 0; i < SLOTS; i++) {
        hash_of(pre, hs, ++seq);
        CHECK(sim_call_add(&S, &S.member, i + 1 < SLOTS ? HMIN : bal - (SLOTS - 1) * HMIN - 1, hs, 700) == GZ_CHE_OK);
    }
}

static uint64_t model_most(uint8_t kind);

static void exact(void)
{
    int fee, order;
    for (fee = 0; fee <= 1; fee++)
        for (order = 0; order <= 2; order++) {
            uint8_t pre[32], hs[32];
            gz_ch_state_t st;
            uint64_t top;
            start();
            fund(850000);
            top = fee ? most_rate(CEILING) : most_add();
            CHECK(top > (fee ? 100u : HMIN) && (!fee || top < CEILING));
            CHECK(fee ? !may_fee(top + 1) : !may_add(top + 1));
            member_worst();   /* sent, not delivered */
            hash_of(pre, hs, ++seq);
            CHECK((fee ? sim_call_fee(&S, &S.host, top) : sim_call_add(&S, &S.host, top, hs, 700)) == GZ_CHE_OK);
            /* the host's side is spoken for: its own payment still on its way leaves no room for a higher rate */
            if (!fee) CHECK(!may_fee(200));
            CHECK(run(order) == 0 && healthy());   /* Kills ffa-no-slots, ffa-one-slot-less, ffa-no-topup, ffa-host-side-less, ffa-host-least-known. */
            st = S.host.e->p.own_state;
            CHECK(st.n_htlcs == SLOTS + (fee ? 0u : 1u) && st.member_balance == 1);
            CHECK(st.commit_feerate == (fee ? top : 100u));
            CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_OK);
            /* no slack: the same commitment with one unit more for the host's update breaks the floor */
            if (fee) {
                st.commit_feerate = top + 1;
            } else {
                uint32_t i;
                for (i = 0; i < st.n_htlcs; i++)
                    if (st.htlcs[i].offered_by_host) st.htlcs[i].amount++;
            }
            CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_E_FLOOR);   /* Kills ffa-slot-more. */
            CHECK(can_close(&S.host) && can_close(&S.member));
            sim_free(&S);
        }
    /* a member that can hold nothing (an INTERIM factory's channel, CN-3) can offer nothing: the rule asks no more
     * than the next commitments do, and update_fee goes as far as the floor */
    {
        uint64_t top;
        gz_ch_state_t st;
        start();
        S.member.e->cfg.fee_ceiling = S.member.cfg.fee_ceiling = GZ_CH_FEERATE_MAX;
        top = most_rate(GZ_CH_FEERATE_MAX);
        chw_state(&S.w, &st, 0);
        st.commit_feerate = top;
        memcpy(st.pcp_host, S.w.host.bp.payment, 33);
        memcpy(st.pcp_member, S.w.host.bp.payment, 33);
        CHECK(top > CEILING && top < GZ_CH_FEERATE_MAX && gz_ch_check_floor(ctx, &st) == GZ_CH_OK);
        st.commit_feerate = top + 1;
        CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_E_FLOOR);   /* Kills ffa-empty-member, ffa-slots-all. */
        CHECK(sim_call_fee(&S, &S.host, top) == GZ_CHE_OK && run(0) == 0 && healthy());
        sim_free(&S);
    }
    /* the rate in force is a rate still to come: committed on both sides, in no log any more, it bounds the next offer,
     * and the most the host may offer then holds against the member's worst */
    {
        uint8_t pre[32], hs[32];
        uint64_t most;
        start();
        fund(850000);
        CHECK(sim_call_fee(&S, &S.host, 20000) == GZ_CHE_OK && run(0) == 0 && healthy());
        CHECK(S.host.e->p.n_upd == 0 && S.host.e->p.own_state.commit_feerate == 20000);
        most = most_add();
        CHECK(most > HMIN && most == model_most(GZ_CHE_ADD));   /* Kills ffa-rate-in-force. */
        member_worst();
        hash_of(pre, hs, ++seq);
        CHECK(sim_call_add(&S, &S.host, most, hs, 700) == GZ_CHE_OK);
        CHECK(run(0) == 0 && healthy() && S.host.e->p.own_state.n_htlcs == SLOTS + 1);
        sim_free(&S);
    }
    /* a payment the member refused, still in the host's log while the member can publish the commitment it was signed
     * in (7.4): on no commitment still to come, it takes nothing from the host's room */
    {
        uint8_t pre[32], hs[32];
        gz_che_htlc_t info;
        uint64_t id, top;
        start_with(650000);
        hash_of(pre, hs, ++seq);
        id = S.host.e->p.next_id;
        S.member.e->cfg.max_in_flight = 200000;   /* the member's own limit (L4) */
        CHECK(sim_call_add(&S, &S.host, 300000, hs, 700) == GZ_CHE_OK);
        CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
        CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && sim_deliver(&S, &S.host) == GZ_CHE_OK);
        CHECK(gz_che_htlc(S.host.e, GZ_CH_SIDE_HOST, id, &info) && info.refused && gz_che_offer_waits(S.host.e));
        top = most_rate(CEILING);
        CHECK(top < CEILING && top == model_most(GZ_CHE_FEE));   /* Kills ffa-refused-counted. */
        CHECK(run(0) == 0 && healthy() && S.host.e->p.n_upd == 0);
        sim_free(&S);
    }
    /* a rate lowered and not yet acknowledged frees nothing: a commitment may still come at the higher one. Once
     * both sides hold the lower rate for good, the host may offer what the difference pays for */
    {
        uint64_t top, before, after;
        start();
        fund(850000);
        top = most_rate(CEILING);
        CHECK(sim_call_fee(&S, &S.host, top) == GZ_CHE_OK);
        CHECK(most_add() == 0);
        CHECK(sim_call_fee(&S, &S.host, 100) == GZ_CHE_OK);
        before = most_add();
        CHECK(before == 0 && before == model_most(GZ_CHE_ADD));   /* Kills ffa-rate-latest. */
        CHECK(run(0) == 0 && healthy() && S.host.e->p.own_state.commit_feerate == 100);
        after = most_add();
        CHECK(after > 50000 && after == model_most(GZ_CHE_ADD));
        sim_free(&S);
    }
}

/* ---- the rule by arithmetic (spec/channel.md 7.1, 4.2 to 4.6), from the log's entries alone ----
 *
 * A commitment is 68 vB without its outputs (a v3 transaction, one input, one 64-byte signature); a P2TR output is
 * 43 vB and the host's P2A anchor 13. The host pays the fee, the anchor (240 sat on its own commitment, 330 on the
 * member's), 330 sat for each payment with an output, and what raises a member balance below 330 sat to 330. */
static uint64_t model_need(uint64_t rate, uint64_t outputs, uint64_t payments, uint64_t topup, int host_side)
{
    uint64_t vsize = 68 + 43 * outputs + (host_side ? 13 : 43), p = CHW_RESERVE > 330 ? CHW_RESERVE : 330;
    return p + (rate * vsize + 999) / 1000 + (host_side ? 240 : 330) + 330 * payments + topup;
}

/* What one side's log says (7.1): the highest rate in force or pending, the most the member's side can ever hold (its
 * balance and every payment offered to it), what the member has offered, and the payments with an output of their own.
 * A payment the member refused is on no commitment (7.4). */
typedef struct {
    uint64_t rate, most, offered;
    uint32_t host_outputs, member_outputs;
} log_t;

static log_t read_log(const gz_che_persist_t *p)
{
    log_t l;
    uint32_t i;
    memset(&l, 0, sizeof l);
    l.rate = p->feerate;
    l.most = p->member_base;
    for (i = 0; i < p->n_upd; i++) {
        const gz_che_upd_t *u = &p->upd[i];
        uint32_t output = u->amount >= HMIN;
        if (u->refused) continue;
        if (u->kind == GZ_CHE_FEE && u->amount > l.rate) l.rate = u->amount;
        if (u->kind != GZ_CHE_ADD) continue;
        if (u->from == GZ_CH_SIDE_HOST) {
            l.most += u->amount;
            l.host_outputs += output;
        } else {
            l.offered += u->amount;
            l.member_outputs += output;
        }
    }
    return l;
}

/* The host's side pays for a commitment of either side with these outputs, the member's side holding `most`. */
static int model_pays(uint64_t rate, uint64_t most, uint64_t payments, int raised)
{
    uint64_t outputs = (most ? 2 : 1) + payments, topup = raised ? 329 : 0;
    return most <= CHW_FUNDING && CHW_FUNDING - most >= model_need(rate, outputs, payments, topup, 0) &&
           CHW_FUNDING - most >= model_need(rate, outputs, payments, topup, 1);
}

/* 7.1: whether the host's floor holds on every commitment still to come from this side's log. What a slot of the
 * member's can come to hold does not depend on what it holds now, unless that is a payment with an output already
 * counted: the host itself empties a slot, and nothing is checked when it does. */
static int model_ahead(const gz_che_t *e)
{
    const log_t l = read_log(&e->p);
    if (e->p.role == GZ_CH_SIDE_HOST) {
        uint64_t open = l.member_outputs < SLOTS ? SLOTS - l.member_outputs : 0, money = l.most / HMIN;
        return model_pays(l.rate, l.most, l.host_outputs + l.member_outputs + (open < money ? open : money), l.most > 0);
    }
    /* the member knows what it has sent: raised only when that can take its own balance below 330 sat */
    return model_pays(l.rate, l.most, l.host_outputs + l.member_outputs,
                      l.most > 0 && e->p.member_base < l.offered + 330);
}

/* A second look, at both logs together and at no slot that is empty: the payments, the rates and the balances that the
 * two sides have written so far can meet on one commitment, and the host pays for that one. The host's log says what
 * the host wrote, the member's what the member did. Asked after every step: whatever was written was safe. */
static int joint_holds(void)
{
    const log_t h = read_log(&S.host.e->p), m = read_log(&S.member.e->p);
    uint64_t mine = m.member_outputs, money = h.most / HMIN;
    return model_pays(h.rate, h.most, h.host_outputs + (mine < money ? mine : money),
                      h.most > 0 && S.member.e->p.member_base < m.offered + 330);
}

/* The rule's answer for `nd` with one more update of its own in a copy of its log: a fee change, or a payment. A rate
 * that is not above every rate in force or pending adds nothing to the worst commitment and is not asked about it. */
static int model_with_at(const sim_node_t *nd, uint8_t kind, uint64_t amount)
{
    gz_che_upd_t *u;
    PROBE = *nd->e;
    if (PROBE.p.n_upd == GZ_CHE_MAX_UPD) return 0;
    if (kind == GZ_CHE_FEE && amount <= read_log(&PROBE.p).rate) return 1;
    u = &PROBE.p.upd[PROBE.p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = kind;
    u->from = (uint8_t)PROBE.p.role;
    u->amount = amount;
    return model_ahead(&PROBE);
}
static int model_with(uint8_t kind, uint64_t amount) { return model_with_at(&S.host, kind, amount); }

/* The most the rule allows the host now: the highest rate up to the member's ceiling, the largest payment. */
static uint64_t model_most(uint8_t kind)
{
    uint64_t lo = kind == GZ_CHE_FEE ? 99 : 0, hi = kind == GZ_CHE_FEE ? CEILING : CHW_FUNDING;
    while (lo < hi) {
        uint64_t mid = (lo + hi + 1) / 2;
        if (model_with(kind, mid)) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

/* The arithmetic's sizes are the builder's. */
static void model_sizes(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint32_t n;
    start();
    CHECK(gz_ch_htlc_min(10000) == HMIN);
    for (n = 0; n <= 2 * SLOTS; n++) {
        uint32_t i;
        int side;
        chw_state(&S.w, &st, 5000);
        memcpy(st.pcp_host, S.w.host.bp.payment, 33);
        memcpy(st.pcp_member, S.w.host.bp.payment, 33);
        st.commit_feerate = 20000;
        for (i = 0; i < n; i++) {
            st.htlcs[i].amount = HMIN + i;
            st.htlcs[i].cltv_expiry = 700;
            st.htlcs[i].payment_hash[0] = (uint8_t)i;
            st.htlcs[i].offered_by_host = i & 1;
        }
        st.n_htlcs = n;
        for (side = 0; side <= 1; side++) {
            CHECK(gz_ch_build_commitment(ctx, &st, side ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
            CHECK(c.vsize == 68 + 43 * (2 + n) + (side ? 13u : 43u));
            CHECK(CHW_FUNDING - 5000 - (uint64_t)n * HMIN - n * (n - 1) / 2 - c.host_main + CHW_RESERVE ==
                  model_need(20000, 2 + n, n, 0, side));
        }
    }
    sim_free(&S);
}

/* ---- a host that breaks the rule, and a state the rule did not make ----
 *
 * The host's engine here sets a rate without asking the rule: the update goes into its log and to the member as
 * update_fee does it. */
static int rogue_fee(uint64_t rate)
{
    gz_che_t *e = S.host.e;
    gz_che_upd_t *u;
    gz_che_msg_t m;
    if (e->p.n_upd == GZ_CHE_MAX_UPD) return 0;
    u = &e->p.upd[e->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_FEE;
    u->from = GZ_CH_SIDE_HOST;
    u->amount = rate;
    memset(&m, 0, sizeof m);
    m.type = GZ_CHE_MSG_FEE;
    m.amount = rate;
    S.member.in.m[S.member.in.tail++ % SIM_QUEUE] = m;
    return 1;
}

/* The highest rate at which the floor holds on the host's present commitment: all its side can pay for now. */
static uint64_t brink(void)
{
    gz_ch_state_t st = S.host.e->p.own_state;
    uint64_t lo = 100, hi = 100000000;
    while (lo < hi) {
        uint64_t mid = (lo + hi + 1) / 2;
        st.commit_feerate = mid;
        if (gz_ch_check_floor(ctx, &st) == GZ_CH_OK) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

/* ---- slots: a member's slot that holds a payment without an output (review rev456a, M-1) ----
 *
 * The host empties such a slot itself, by its fulfil or fail, and checks nothing when it does; the member may then fill
 * it with a payment that has an output, which the host pays 330 sat and 43 vB for. So the slot counts as free. */
static uint8_t SM_PRE[SLOTS][32];
static uint64_t SM_ID;

/* The member holding `held`, less four payments of 1,000 sat of its own, committed on both sides. */
static void four_small(uint64_t held)
{
    uint8_t hs[32];
    uint32_t i;
    start_with(held);
    SM_ID = S.member.e->p.next_id;
    for (i = 0; i < SLOTS; i++) {
        hash_of(SM_PRE[i], hs, ++seq);
        CHECK(sim_call_add(&S, &S.member, 1000, hs, 700) == GZ_CHE_OK);
    }
    CHECK(run(0) == 0 && healthy() && S.host.e->p.own_state.n_htlcs == SLOTS);
}

static void host_takes_four(void)
{
    uint32_t i;
    for (i = 0; i < SLOTS; i++) CHECK(sim_call_fulfill(&S, &S.host, SM_ID + i, SM_PRE[i]) == GZ_CHE_OK);
}

static void slots(void)
{
    int fee, order;
    /* (a) the host takes the four, and while that is being committed sets the highest rate its rule allows, or offers
     * the largest payment. The member reads it all: its slots are free, the host's update is in no commitment yet. It
     * fills the slots with payments with an output. Nothing the host checked came between; both sides are honest, and
     * the channel holds, by the host's check alone (the build off40 has no other). */
    for (fee = 0; fee <= 1; fee++)
        for (order = 0; order <= 2; order++) {
            uint8_t pre[32], hs[32];
            uint64_t top;
            uint32_t i;
            four_small(850000);
            host_takes_four();
            CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
            CHECK(gz_che_pending_way(S.host.e, GZ_CH_SIDE_MEMBER) == SLOTS);
            top = fee ? most_rate(CEILING) : most_add();
            CHECK(top == model_most(fee ? GZ_CHE_FEE : GZ_CHE_ADD));   /* Kills ffa-small-slot-used. */
            hash_of(pre, hs, ++seq);
            CHECK((fee ? sim_call_fee(&S, &S.host, top) : sim_call_add(&S, &S.host, top, hs, 700)) == GZ_CHE_OK);
            /* one message at a time, to the host's revoke_and_ack: the slots are free, and the host's signature over its
             * update is still on its way */
            for (i = 0; i < 32 && gz_che_pending_way(S.member.e, GZ_CH_SIDE_MEMBER) != 0; i++)
                CHECK(sim_deliver(&S, S.host.in.head != S.host.in.tail ? &S.host : &S.member) == GZ_CHE_OK);
            CHECK(gz_che_pending_way(S.member.e, GZ_CH_SIDE_MEMBER) == 0 && S.member.e->p.own_state.commit_feerate == 100);
            for (i = 0; i < SLOTS; i++) {
                hash_of(pre, hs, ++seq);
                CHECK(sim_call_add(&S, &S.member, HMIN, hs, 700) == GZ_CHE_OK);
            }
            CHECK(joint_holds());
            CHECK(run(order) == 0 && healthy());
            CHECK(S.host.e->p.own_state.n_htlcs == SLOTS + (fee ? 0u : 1u));
            CHECK(S.host.e->p.own_state.commit_feerate == (fee ? top : 100u));
            CHECK(can_close(&S.host) && can_close(&S.member));
            sim_free(&S);
        }
    /* (b) the four committed, the host sets the highest rate it may, and takes them. At rest, with nothing in either
     * log, the host's check holds for what it has already: it may write, and so may the member, with an output. */
    {
        uint8_t pre[32], hs[32];
        uint64_t top;
        uint32_t i;
        four_small(850000);
        top = most_rate(CEILING);
        CHECK(top > 100 && top < CEILING && sim_call_fee(&S, &S.host, top) == GZ_CHE_OK && run(0) == 0 && healthy());
        host_takes_four();
        CHECK(run(0) == 0 && healthy() && S.host.e->p.n_upd == 0 && S.member.e->p.n_upd == 0);
        CHECK(model_ahead(S.host.e));
        CHECK(may_fee(top) && may_fee(top - 1) && may_fee(100) && member_may_add(HMIN));
        for (i = 0; i < SLOTS; i++) {
            hash_of(pre, hs, ++seq);
            CHECK(sim_call_add(&S, &S.member, HMIN, hs, 700) == GZ_CHE_OK);
        }
        CHECK(run(0) == 0 && healthy() && S.host.e->p.own_state.n_htlcs == SLOTS);
        CHECK(sim_call_fee(&S, &S.host, 100) == GZ_CHE_OK && run(0) == 0 && healthy());
        CHECK(may_add(HMIN));
        sim_free(&S);
    }
    /* a payment with an output does hold its slot: counted once, not twice */
    {
        uint8_t pre[32], hs[32];
        uint64_t top;
        start_with(850000);
        hash_of(pre, hs, ++seq);
        CHECK(sim_call_add(&S, &S.member, HMIN, hs, 700) == GZ_CHE_OK && run(0) == 0 && healthy());
        top = most_rate(CEILING);
        CHECK(top == model_most(GZ_CHE_FEE));   /* Kills ffa-output-slot-free. */
        sim_free(&S);
    }
}

/* ---- lowered: a rate at or below the highest in force or pending adds nothing to the worst commitment ----
 *
 * A host whose side stands at the brink (a channel older than the rule, or a changed program) fails the check whatever
 * it asks. Lowering the rate is its way out, and is never refused for the commitments still to come. */
static void lowered(void)
{
    uint8_t pre[32], hs[32];
    uint64_t top;
    start();
    fund(850000);
    top = brink();
    CHECK(rogue_fee(top) && run(0) == 0 && healthy());
    CHECK(!model_ahead(S.host.e));
    CHECK(!may_fee(top + 1) && may_fee(top) && may_fee(top - 1) && may_fee(100));   /* Kills ffa-lower-refused, ffa-same-refused. */
    CHECK(!may_fee(99));   /* R stays the least (CN-15) */
    CHECK(sim_call_fee(&S, &S.host, 100) == GZ_CHE_OK && run(0) == 0 && healthy());
    CHECK(S.member.e->p.own_state.commit_feerate == 100 && model_ahead(S.host.e) && may_add(HMIN));
    hash_of(pre, hs, ++seq);
    CHECK(sim_call_add(&S, &S.member, 5000, hs, 700) == GZ_CHE_OK && run(0) == 0 && healthy());
    sim_free(&S);
    /* pending, not yet in force */
    start();
    fund(850000);
    top = brink();
    CHECK(rogue_fee(top) && may_fee(top - 1) && !may_fee(top + 1));   /* Kills ffa-raised-over-force. */
    CHECK(sim_call_fee(&S, &S.host, 20000) == GZ_CHE_OK && run(0) == 0 && healthy());
    CHECK(S.member.e->p.own_state.commit_feerate == 20000);
    sim_free(&S);
}

/* ---- window: somebody may always write ----
 *
 * The host's side 0 to 400 sat over the least its floor allows, at R, so no rate can be lowered: no payment of the
 * host's fits. The member's balance is far above 330 sat and no payment of its own takes it below, so nothing is
 * charged for raising it: it may pay, and what it pays is the host's room. */
static void window(void)
{
    uint8_t pre[32], hs[32];
    uint64_t most, over;
    start();
    most = most_held(100);
    sim_free(&S);
    for (over = 0; over <= 400; over += 20) {
        start_with(most - over);
        CHECK(!may_add(1) && !may_fee(101));
        CHECK(member_may_add(1) && member_may_add(HMIN - 1));   /* Kills ffa-member-raised. */
        if (over % 200 == 0) {
            uint64_t id = S.member.e->p.next_id;
            hash_of(pre, hs, ++seq);
            CHECK(sim_call_add(&S, &S.member, HMIN - 1, hs, 700) == GZ_CHE_OK && run((int)(over / 200)) == 0 && healthy());
            CHECK(sim_call_fulfill(&S, &S.host, id, pre) == GZ_CHE_OK && run(0) == 0 && healthy());
            CHECK(may_add(1) && may_fee(101));   /* the host's turn again */
        }
        sim_free(&S);
    }
    /* the raise is charged when the member's own payment can bring it about: a host at the brink (a rate the member has
     * read, in no commitment yet), a member that holds 1,000 sat. It may go down to 330 sat, and not to 329: the host's
     * side has no sat to raise it with */
    for (over = 0; over <= 1; over++) {
        const uint64_t amount = 670 + over;
        int r, end;
        start_with(1000);
        S.member.e->cfg.fee_ceiling = S.member.cfg.fee_ceiling = GZ_CH_FEERATE_MAX;
        CHECK(rogue_fee(brink()) && sim_deliver(&S, &S.member) == GZ_CHE_OK);
        hash_of(pre, hs, ++seq);
        r = sim_call_add(&S, &S.member, amount, hs, 700);
        end = run(0);
        if (!over || MEMBER_ON) {
            CHECK(r == (over ? GZ_CHE_E_REFUSED : GZ_CHE_OK));   /* Kills ffa-member-never-raised, ffa-member-raise-late, ffa-member-raise-early. */
            CHECK(end == 0 && healthy());
        } else {
            CHECK(r == GZ_CHE_OK && end != 0);   /* the loss, with the member's own check off */
        }
        sim_free(&S);
    }
    /* the member's answers are the rule's, about a pending rate at and just under the brink, for a payment without an
     * output, with one, and with one that leaves the member 331, 330, 329, 1 and 0 sat */
    if (MEMBER_ON) {
        static const uint64_t amounts[] = {1, 1000, HMIN - 1, HMIN, 4669, 4670, 4671, 4999, 5000};
        long yes = 0, no = 0;
        for (over = 0; over <= 12; over++) {
            uint64_t rate;
            uint32_t i;
            start_with(5000);
            S.member.e->cfg.fee_ceiling = S.member.cfg.fee_ceiling = GZ_CH_FEERATE_MAX;
            rate = brink() / 100 * (100 - 2 * over);
            CHECK(rogue_fee(rate) && sim_deliver(&S, &S.member) == GZ_CHE_OK);
            for (i = 0; i < sizeof amounts / sizeof amounts[0]; i++) {
                const int may = member_may_add(amounts[i]);
                CHECK(may == model_with_at(&S.member, GZ_CHE_ADD, amounts[i]));
                yes += may;
                no += !may;
            }
            sim_free(&S);
        }
        CHECK(yes > 20 && no > 20);
    }
}

/* ---- histories: two honest sides ---- */

static uint64_t rng;
static unsigned rnd(unsigned n)
{
    rng = rng * 6364136223846793005ull + 1442695040888963407ull;
    return (unsigned)((rng >> 33) % n);
}

static struct {
    uint8_t pre[32], hash[32];
} pm[8192];
static int npm;

static struct {
    long steps, fee_set, fee_refused, fee_crossing, add_set, add_refused, add_at_most, member_set, member_refused,
        lost_failed, lost_stuck, model_differs, joint_broken, member_refusals, reconnections, restarts, crashes, quiet,
        frozen, small_filled, member_judged;
} T;

/* The secret and the id of one payment offered to `nd` that it holds for good and has neither taken nor failed, from a
 * random start; 0 when there is none. Read from its log: a reconnection forgets updates, on both sides. */
static int pick_pm(const sim_node_t *nd, uint64_t *id, uint8_t pre[32])
{
    const gz_che_persist_t *p = &nd->e->p;
    const gz_ch_side_t from = p->role == GZ_CH_SIDE_HOST ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST;
    uint32_t i, at = p->n_upd ? rnd(p->n_upd) : 0;
    int k;
    for (i = 0; i < p->n_upd; i++) {
        const gz_che_upd_t *u = &p->upd[(at + i) % p->n_upd];
        gz_che_htlc_t info;
        if (u->kind != GZ_CHE_ADD || u->from != from || !gz_che_htlc(nd->e, from, u->id, &info) || !info.irrevocable ||
            info.removal || info.refused)
            continue;
        for (k = npm - 1; k >= 0; k--)
            if (!memcmp(pm[k].hash, u->hash, 32)) {
                *id = u->id;
                memcpy(pre, pm[k].pre, 32);
                return 1;
            }
    }
    return 0;
}

static const uint8_t *new_pm(void)
{
    hash_of(pm[npm].pre, pm[npm].hash, ++seq);
    return pm[npm++].hash;
}

/* The member's payments it has sent that the host's commitments do not hold yet. */
static int member_in_flight(void)
{
    const gz_che_persist_t *p = &S.member.e->p;
    uint32_t i;
    for (i = 0; i < p->n_upd; i++)
        if (p->upd[i].kind == GZ_CHE_ADD && p->upd[i].from == GZ_CH_SIDE_MEMBER && !p->upd[i].o_ack) return 1;
    return 0;
}

static uint32_t pending_of(const gz_che_t *e, gz_ch_side_t from) { return gz_che_pending_way(e, from); }

/* The journal's older batches dropped: a restart reads the last one only. */
static void compact(sim_node_t *nd)
{
    if (nd->n_saves < SIM_MAX_SAVES - 100) return;
    nd->saves[0] = nd->saves[nd->n_saves - 1];
    nd->n_saves = 1;
}

static int released_in(const gz_che_persist_t *p)
{
    uint32_t i;
    for (i = 0; i < p->n_upd; i++)
        if (p->upd[i].kind == GZ_CHE_FULFILL && p->upd[i].from == GZ_CH_SIDE_MEMBER) return 1;
    return 0;
}

/* The member offers `amount`; its engine's answer against the rule's. */
static void member_offers(uint64_t amount)
{
    const gz_che_persist_t *p = &S.member.e->p;
    const log_t l = read_log(p);
    /* no other reason of the member's engine to refuse: L6's budget (an output of its own, and no released payment
     * still exposed), the money at hand whatever becomes of its other payments, a slot */
    const int open = amount >= HMIN && !released_in(p) && p->member_base >= l.offered + amount &&
                     pending_of(S.member.e, GZ_CH_SIDE_MEMBER) < SLOTS && p->n_upd < GZ_CHE_MAX_UPD && !p->reest;
    const int model = model_with_at(&S.member, GZ_CHE_ADD, amount);
    T.member_judged += open;
    if (sim_call_add(&S, &S.member, amount, new_pm(), 700) == GZ_CHE_OK) {
        T.member_set++;
        if (MEMBER_ON && !model) T.model_differs++;
    } else {
        T.member_refused++;
        if (MEMBER_ON && open && model) T.model_differs++;
    }
}

/* Nothing in either log: the host's own check holds as things stand (no state an honest host reaches is one that
 * refuses it everything), it may set the rate in force again, and somebody may write. */
static void at_rest(void)
{
    const gz_che_persist_t *h = &S.host.e->p, *m = &S.member.e->p;
    if (h->n_upd || m->n_upd || h->reest || m->reest) return;
    T.quiet++;
    if (!RULE_ON) return;
    if (!model_ahead(S.host.e) || !may_fee(h->feerate)) T.frozen++;
    if (!may_add(1) && !(h->feerate > 100 && may_fee(100)) && !(m->member_base > 0 && member_may_add(1))) T.frozen++;
}

/* One history; 1 when the channel failed or stopped. */
static int history(uint64_t seed, int steps)
{
    int step, lost = 0, r, end;
    rng = seed * 2654435761u + 977;
    npm = 0;
    switch (seed % 4) {   /* the member's balance at the opening; at the most, all that the host's check leaves it */
    case 0: start(); break;
    case 1: start_with(850000); break;
    case 2: start_with(rnd(997900)); break;
    default: start_with(997900); break;
    }
    CHECK(model_ahead(S.host.e));
    if (seed % 3 == 0) S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 200000;   /* it refuses some (L4, 7.4) */
    for (step = 0; step < steps && !lost; step++) {
        int op = (int)rnd(30);
        uint64_t id;
        uint8_t pre[32];
        if (npm + (int)SLOTS >= (int)(sizeof pm / sizeof pm[0])) break;
        compact(&S.host);
        compact(&S.member);
        T.steps++;
        r = end = 0;
        switch (op) {
        case 0: case 1: case 2: {   /* the host offers: often the most it may */
            uint64_t top = model_most(GZ_CHE_ADD), amount;
            int fits, model;
            switch (rnd(6)) {
            case 0: case 1: amount = top; break;
            case 2: amount = top + 1 + rnd(400); break;
            case 3: amount = top > 700 ? top - rnd(700) : 1 + rnd(700); break;
            case 4: amount = 1 + rnd(HMIN * 2); break;
            default: amount = 1 + rnd(300000); break;
            }
            if (amount == 0) amount = 1;
            /* the other reasons the host's engine has to refuse an offer */
            fits = gz_che_offer_fits(S.host.e, amount) && pending_of(S.host.e, GZ_CH_SIDE_HOST) < SLOTS &&
                   !gz_che_offer_waits(S.host.e) && S.host.e->p.n_upd < GZ_CHE_MAX_UPD;
            model = model_with(GZ_CHE_ADD, amount);
            r = sim_call_add(&S, &S.host, amount, new_pm(), 700);
            if (r == GZ_CHE_OK) {
                T.add_set++;
                if (amount == top) T.add_at_most++;
                if (RULE_ON && !model) T.model_differs++;
            } else {
                T.add_refused++;
                /* refused for the floor alone: the rule says so too */
                if (r == GZ_CHE_E_REFUSED && fits && RULE_ON && model) T.model_differs++;
            }
            r = 0;
            break;
        }
        case 3: case 4: {   /* the member pays out: often nearly all it holds */
            uint64_t bal = S.member.e->p.own_state.member_balance, amount;
            switch (rnd(5)) {
            case 0: amount = bal > 1 ? bal - 1 : 1; break;
            case 1: amount = bal > 400 ? bal - rnd(400) : 1; break;
            case 2: amount = HMIN + rnd(3); break;
            case 3: amount = 1 + rnd(HMIN); break;
            default: amount = 1 + rnd(200000); break;
            }
            member_offers(amount);
            break;
        }
        case 5: {   /* the member fills every slot it has: with outputs, or without */
            const int with_output = rnd(2);
            uint32_t i;
            for (i = 0; i < SLOTS; i++) member_offers(with_output ? HMIN : 1 + rnd(HMIN - 1));
            if (!with_output) T.small_filled++;
            break;
        }
        case 6: case 7: case 8:   /* the member takes one of the host's */
            if (pick_pm(&S.member, &id, pre)) (void)sim_call_fulfill(&S, &S.member, id, pre);
            break;
        case 9:   /* the member fails one of the host's back */
            if (pick_pm(&S.member, &id, pre)) (void)sim_call_fail(&S, &S.member, id);
            break;
        case 10: case 11: {   /* the host takes one of the member's, or all */
            uint32_t n = rnd(2) ? SLOTS : 1;
            while (n-- && pick_pm(&S.host, &id, pre)) (void)sim_call_fulfill(&S, &S.host, id, pre);
            break;
        }
        case 12:   /* the host fails one of the member's: it comes back */
            if (pick_pm(&S.host, &id, pre)) (void)sim_call_fail(&S, &S.host, id);
            break;
        case 13: case 14: case 15: {   /* a fee change: often the highest the host may set */
            uint64_t top = model_most(GZ_CHE_FEE), rate;
            int model;
            switch (rnd(5)) {
            case 0: case 1: rate = top; break;
            case 2: rate = top + 1 + rnd(300); break;
            case 3: rate = 100 + rnd(400); break;
            default: rate = 100 + rnd(30000); break;
            }
            if (rate > CEILING) rate = CEILING;
            if (S.host.e->p.n_upd == GZ_CHE_MAX_UPD || S.host.e->p.reest) break;
            model = model_with(GZ_CHE_FEE, rate);   /* the rule's answer, with the change in a copy's log */
            r = sim_call_fee(&S, &S.host, rate);
            if (r == GZ_CHE_OK) {
                T.fee_set++;
                if (member_in_flight()) T.fee_crossing++;
            } else {
                T.fee_refused++;
            }
            /* taken exactly when the rule allows it */
            if (RULE_ON && (r == GZ_CHE_OK) != model) T.model_differs++;
            r = 0;
            break;
        }
        case 16: case 17: case 18: case 19: case 20: case 21: {   /* one message at a time, either way: updates cross */
            unsigned n = 1 + rnd(4);
            while (n-- && r <= 0) r = sim_deliver(&S, rnd(2) ? &S.host : &S.member);
            break;
        }
        case 22: case 23: case 24: {   /* one side signs, when a signature is due */
            sim_node_t *nd = rnd(2) ? &S.host : &S.member;
            r = due(nd) ? sim_call_commit(&S, nd) : 0;
            break;
        }
        case 25:   /* the connection is lost, with every message in flight */
            if (rnd(2)) break;
            r = sim_reconnect_send(&S);
            T.reconnections++;
            break;
        case 26: {   /* one side stops at some action of a call, and starts again from its journal */
            sim_node_t *nd = rnd(2) ? &S.host : &S.member;
            if (rnd(2)) break;
            nd->crash_at = nd->acts + (long)rnd(3);
            r = due(nd) && rnd(2) ? sim_call_commit(&S, nd) : sim_deliver(&S, nd);
            if (r > 0) break;
            T.crashes += nd->crashed;
            nd->crash_at = -1;
            CHECK(sim_restart(&S, nd));
            r = sim_reconnect_send(&S);
            T.restarts++;
            break;
        }
        default:
            end = run((int)rnd(3));
            if (end == 0) at_rest();
            break;
        }
        if (r > 0 || end != 0 || S.host.e->p.failed || S.member.e->p.failed) lost = 1;
        else if (RULE_ON && !joint_holds()) T.joint_broken++;
    }
    if (!lost && (run((int)rnd(3)) != 0 || !healthy())) lost = 1;
    if (lost) {
        if (S.host.e->p.failed || S.member.e->p.failed) T.lost_failed++;
        else T.lost_stuck++;
    } else {
        at_rest();
        CHECK(can_close(&S.host) && can_close(&S.member));
    }
    {
        uint32_t i;
        for (i = 0; i < S.member.n_sent; i++) T.member_refusals += S.member.sent[i].type == GZ_CHE_MSG_REFUSED;
    }
    sim_free(&S);
    return lost;
}

static void histories(int runs, int base, int steps)
{
    int k, lost = 0;
    memset(&T, 0, sizeof T);
    for (k = 0; k < runs; k++)
        if (history((uint64_t)(base + k) + 1, steps)) {
            if (RULE_ON || lost < 3) printf("  histories: seed %d: the channel failed or stopped\n", base + k + 1);
            lost++;
        }
    printf("histories: %d runs, %ld steps; update_fee set %ld (with a payment of the member's in flight %ld), refused "
           "%ld; the host's payments offered %ld (the most it may %ld), refused %ld, by the member %ld; the member's "
           "offered %ld, refused %ld, every slot with small ones %ld; reconnections %ld, restarts %ld (%ld inside a "
           "call); at rest %ld; channels failed %ld, stopped %ld; answers that differ from the rule %ld; written and "
           "not safe %ld; at rest and frozen %ld\n",
           runs, T.steps, T.fee_set, T.fee_crossing, T.fee_refused, T.add_set, T.add_at_most, T.add_refused,
           T.member_refusals, T.member_set, T.member_refused, T.small_filled, T.reconnections, T.restarts, T.crashes,
           T.quiet, T.lost_failed, T.lost_stuck, T.model_differs, T.joint_broken, T.frozen);
    if (RULE_ON) {
        /* the histories do what they are for: fee changes set and refused, with payments of the member's in flight,
         * the host at the most it may offer, connections lost, programs stopped inside a call */
        CHECK(T.fee_set > runs && T.fee_refused > runs / 4 && T.fee_crossing > runs / 4);
        CHECK(T.add_set > runs && T.add_at_most > runs / 2 && T.member_set > runs);
        CHECK(T.reconnections > runs && T.restarts > runs && T.crashes > runs / 4 && T.quiet > runs);
        CHECK(T.member_judged > runs);
        CHECK(T.member_refusals > 0 && T.small_filled > runs / 4);
        CHECK(lost == 0);   /* Kills ffa-off, ffa-fee-unchecked, ffa-add-unchecked, ffa-no-slots. */
        CHECK(T.model_differs == 0);   /* also seen here: ffa-slot-more, ffa-one-slot-less, ffa-small-slot-used, ffa-rate-in-force */
        CHECK(T.joint_broken == 0);
        CHECK(T.frozen == 0);
    } else {
        CHECK(T.lost_failed > 0 && T.lost_stuck > 0);   /* the loss: honest channels fail, and stop */
    }
}

/* ---- hostile: HH-43, a host that uses fee changes to push a member out (rogue_fee, brink above) ---- */

static void hostile(void)
{
    uint8_t pre[32], hs[32];
    uint64_t top, held = 850000;
    int order, r;

    /* HH-43a: the squeeze. The host sets the highest rate its side can pay for as the commitments stand, in bounds
     * for the member (CN-15). The member has read the update_fee and no commitment holds it yet, and it wants to
     * pay: the commitment with both would be under the floor, and the member's own engine would fail the channel at
     * the host's next signature. The member does not offer the payment: nothing is sent, nothing fails, and its
     * balance is where it was, on both commitments. */
    for (order = 0; order <= 2; order++) {
        int end;
        start();
        fund(held);
        top = brink();
        CHECK(top < CEILING && (RULE_ON ? !may_fee(top) : may_fee(top)));
        CHECK(rogue_fee(top) && sim_deliver(&S, &S.member) == GZ_CHE_OK);
        hash_of(pre, hs, ++seq);
        r = sim_call_add(&S, &S.member, 5000, hs, 700);
        end = run(order);
        if (MEMBER_ON) {
            CHECK(r == GZ_CHE_E_REFUSED);   /* Kills ffa-host-only, ffa-add-unchecked. */
            CHECK(end == 0 && healthy() && S.member.e->p.n_upd == 0);
            CHECK(S.member.e->p.own_state.commit_feerate == top);
            CHECK(member_out(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) == held);
            CHECK(member_out(&S.host.e->p.own_state, GZ_CH_SIDE_HOST) == held);
            CHECK(can_close(&S.member));
            /* a payment without an output asks nothing of the host's side: the squeeze does not stop it */
            CHECK(sim_call_add(&S, &S.member, HMIN - 1, hs, 700) == GZ_CHE_OK && run(order) == 0 && healthy());
        } else {
            /* the loss: the payment is offered, and the member is out of its channel, by its own engine's doing */
            CHECK(r == GZ_CHE_OK && end != 0 && !healthy());
        }
        sim_free(&S);
    }

    /* HH-43b: the squeeze, crossing a payment the member already sent. No rule of the member's can see it coming.
     * The member signs no host commitment under the floor: it fails the channel (13.3), and what it holds is its
     * latest complete commitment, which pays its whole balance and spends the channel output. Nothing of the fee
     * ever comes out of its side. */
    for (order = 0; order <= 2; order++) {
        start();
        fund(held);
        top = brink();
        hash_of(pre, hs, ++seq);
        CHECK(sim_call_add(&S, &S.member, 5000, hs, 700) == GZ_CHE_OK);
        CHECK(rogue_fee(top));
        r = run(order);
        CHECK(r == GZ_CHE_E_FAILED || r == GZ_CHE_E_REFUSED);
        {
            const gz_che_persist_t *p = sim_last(&S.member);
            CHECK(p && can_close(&S.member));
            CHECK(p && p->own_state.n_htlcs == 0 && member_out(&p->own_state, GZ_CH_SIDE_MEMBER) == held);
            /* every host commitment the member signed keeps the floor */
            CHECK(gz_ch_check_floor(ctx, &S.member.e->p.other_state) == GZ_CH_OK);
        }
        sim_free(&S);
    }

    /* HH-43b with payments in flight: the bound of what the member can lose with the channel. It has released four
     * payments of the host's without an output, and the host read the secrets; no commitment pays the member for them
     * yet, and the channel fails before one does. What it is short of is those payments, and never more than L6's one
     * budget (UNPROTECTED_MAX, 7.3), as with any host that stops answering here; of its balance, nothing. */
    for (order = 0; order <= 2; order++) {
        uint8_t four[SLOTS][32];
        uint64_t first, owed, pays;
        uint32_t i;
        start();
        fund(held);
        first = S.host.e->p.next_id;
        for (i = 0; i < SLOTS; i++) {
            hash_of(four[i], hs, ++seq);
            CHECK(sim_call_add(&S, &S.host, HMIN - 1, hs, 700) == GZ_CHE_OK);
        }
        CHECK(run(0) == 0 && healthy() && S.member.e->p.own_state.n_htlcs == SLOTS);
        top = brink();
        for (i = 0; i < SLOTS; i++) CHECK(sim_call_fulfill(&S, &S.member, first + i, four[i]) == GZ_CHE_OK);
        CHECK(sim_settle(&S) == 0);   /* the host has the secrets */
        hash_of(pre, hs, ++seq);
        r = sim_call_add(&S, &S.member, 5000, hs, 700);
        CHECK(r == GZ_CHE_OK && rogue_fee(top));
        r = run(order);
        CHECK(r == GZ_CHE_E_FAILED || r == GZ_CHE_E_REFUSED);
        owed = held + SLOTS * (HMIN - 1);
        {
            const gz_che_persist_t *p = sim_last(&S.member);
            CHECK(p && can_close(&S.member));
            pays = p ? member_out(&p->own_state, GZ_CH_SIDE_MEMBER) : 0;
            for (i = 0; p && i < p->own_state.n_htlcs; i++)   /* its own payment, still its own there */
                if (!p->own_state.htlcs[i].offered_by_host) pays += p->own_state.htlcs[i].amount;
        }
        CHECK(pays >= held && owed - pays <= gz_che_unprotected_max(S.member.e));
        if (order == 0) CHECK(owed - pays == 4 * (HMIN - 1));   /* 8,876 sat, of at most 10,000 */
        sim_free(&S);
    }

    /* HH-43c: the ratchet. Rate after rate up to all the host's side can pay: each is the host's own money, and the
     * member's output is the same on both commitments at every rate. One step more is out of bounds: the member
     * fails the channel at the update_fee, before any signature, and its commitment stands. */
    start();
    fund(held);
    top = brink();
    {
        uint64_t rate;
        for (rate = 1000; rate < top; rate += (top - 1000) / 5 + 1) {
            CHECK(rogue_fee(rate) && run(0) == 0 && healthy());
            CHECK(S.member.e->p.own_state.commit_feerate == rate);
            CHECK(member_out(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) == held);
            CHECK(member_out(&S.member.e->p.other_state, GZ_CH_SIDE_HOST) == held);
        }
        CHECK(rogue_fee(top) && run(0) == 0 && healthy());
        CHECK(rogue_fee(top + 1));
        CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED && S.member.e->p.failed);
        CHECK(S.member.e->p.own_state.commit_feerate == top);
        CHECK(member_out(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) == held && can_close(&S.member));
    }
    sim_free(&S);

    /* HH-43d: the squeeze taken back. The host lowers the rate again: the member pays as before. */
    start();
    fund(held);
    top = brink();
    CHECK(rogue_fee(top) && run(0) == 0 && healthy());
    CHECK(rogue_fee(100) && run(0) == 0 && healthy());
    hash_of(pre, hs, ++seq);
    CHECK(sim_call_add(&S, &S.member, 5000, hs, 700) == GZ_CHE_OK);
    CHECK(run(0) == 0 && healthy() && S.host.e->p.own_state.n_htlcs == 1);
    sim_free(&S);
}

/* ---- the host's recovery with a fee change on its way (HOST-RECOVERY.md part 2; gz_che_host_stop) ---- */

/* One step of two honest sides, always in the same order: a message at the host, one at the member, else a signature
 * that is due. 0: nothing is left to do. */
static int one_step(void)
{
    if (S.host.in.head != S.host.in.tail) return sim_deliver(&S, &S.host) == GZ_CHE_OK;
    if (S.member.in.head != S.member.in.tail) return sim_deliver(&S, &S.member) == GZ_CHE_OK;
    if (due(&S.host)) return sim_call_commit(&S, &S.host) == GZ_CHE_OK;
    if (due(&S.member)) return sim_call_commit(&S, &S.member) == GZ_CHE_OK;
    return 0;
}

/* The commitment the recovery publishes, as it reads it from the host's channel. */
static int published(gz_chhp_t *h)
{
    static gz_chhp_scratch_t w;
    return gz_chhp_read(S.host.e, S.w.spk, GZ_CHE_NONE, h, &w) == GZ_CHHP_OK && h->present;
}

/* The host refuses every new rate and every signature. */
static void host_is_still(uint64_t rate)
{
    CHECK(sim_call_fee(&S, &S.host, rate + 1000) == GZ_CHE_E_STATE);   /* no fee change, up ... */
    CHECK(sim_call_fee(&S, &S.host, 100) == GZ_CHE_E_STATE);           /* ... or down */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_E_STATE);             /* and none on its way is signed */
}

/* The host sets a rate with a payment of its own in flight (its HTLC-timeout carries the claim delay D), alone or
 * crossing a payment of the member's, and its recovery stops the channel after 0, 1, 2, ... steps, up to the end. */
static void stopped(void)
{
    static gz_chhp_t pub, again;
    static gz_che_persist_t was;
    const uint64_t rate = 5000;
    int crossing, cut, at_old = 0, at_new = 0, half = 0;
    for (crossing = 0; crossing <= 1; crossing++) {
        int ended = 0;
        for (cut = 0; !ended && cut < 64; cut++) {
            const gz_che_persist_t *h, *m;
            uint8_t pre[32], hs[32];
            uint64_t before;
            uint32_t t, told = 0;
            int i;
            start();
            fund(400000);
            hash_of(pre, hs, ++seq);
            CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK && run(0) == 0 && healthy());
            h = &S.host.e->p;
            m = &S.member.e->p;
            before = h->own_state.commit_feerate;
            hash_of(pre, hs, ++seq);
            if (crossing) CHECK(sim_call_add(&S, &S.member, 5000, hs, 700) == GZ_CHE_OK);
            CHECK(before != rate && sim_call_fee(&S, &S.host, rate) == GZ_CHE_OK);
            for (i = 0; i < cut && one_step(); i++) { }
            ended = i < cut;
            CHECK(!h->failed && !m->failed);

            /* the stop, saved as the node saves it (gz_chp_rec_stop) */
            CHECK(gz_che_host_stop(S.host.e) == GZ_CHE_OK && S.host.n_saves < SIM_MAX_SAVES);
            memset(&S.host.saves[S.host.n_saves], 0, sizeof S.host.saves[0]);
            memcpy(&S.host.saves[S.host.n_saves++].snap, h, sizeof *h);
            memcpy(&was, h, sizeof was);

            /* what is published: the last state both signed, at the rate it was signed with, never a revoked one */
            CHECK(published(&pub) && can_close(&S.host));
            CHECK(pub.own_n == was.own_n && memcmp(pub.own_txid, was.own_txid, 32) == 0);
            CHECK(m->other_revoked == GZ_CHE_NONE || m->other_revoked < pub.own_n);
            CHECK(h->own_state.commit_feerate == before || h->own_state.commit_feerate == rate);
            CHECK(h->own_state.claim_delay == 144 && pub.n_payments >= 1);
            if (h->own_state.commit_feerate == before) at_old++;
            else at_new++;
            half += h->own_state.commit_feerate != h->other_state.commit_feerate;

            /* the host is still, whatever the member goes on to send */
            host_is_still(rate);
            CHECK(gz_che_reconnect(S.host.e, &S.out) == GZ_CHE_E_STATE);
            for (i = 0; i < 64; i++) {
                if (S.host.in.head != S.host.in.tail) CHECK(sim_deliver(&S, &S.host) == GZ_CHE_E_STATE);
                else if (S.member.in.head != S.member.in.tail) CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
                else if (due(&S.member)) CHECK(sim_call_commit(&S, &S.member) == GZ_CHE_OK);
                else break;
            }
            CHECK(i < 64 && !m->failed && can_close(&S.member));
            CHECK(memcmp(h, &was, sizeof was) == 0);
            CHECK(published(&again) && again.len == pub.len && memcmp(again.tx, pub.tx, pub.len) == 0);
            /* the member's own latest commitment, with the new rate or without, is one the recovery knows as live */
            for (t = 0; t < again.n_theirs; t++)
                told += memcmp(again.theirs[t].txid, m->own_txid, 32) == 0 && !again.theirs[t].revoked;
            CHECK(told == 1);

            /* and after a start from the journal */
            CHECK(sim_restart(&S, &S.host) && S.host.e->p.stopped);
            CHECK(published(&again) && again.len == pub.len && memcmp(again.tx, pub.tx, pub.len) == 0);
            host_is_still(rate);
            sim_free(&S);
        }
        CHECK(ended);
    }
    /* the stop fell before the host's commitment had the new rate, after, and while only one side's had it */
    CHECK(at_old > 0 && at_new > 0 && half > 0);
}

/* Everything but the random histories. */
static void fixed(void)
{
    RUN_COUNTED(shortest);
    RUN_COUNTED(model_sizes);
    if (RULE_ON) {
        RUN_COUNTED(exact);
        RUN_COUNTED(slots);
        RUN_COUNTED(lowered);
        RUN_COUNTED(window);
    }
    RUN_COUNTED(stopped);
    RUN_COUNTED(hostile);
}

/* No argument: the fixed parts. histories [RUNS [FIRST [STEPS]]]: that many random histories from that seed on.
 * hostile, shortest, slots, stopped: that part alone. */
int main(int argc, char **argv)
{
    const char *part = argc > 1 ? argv[1] : "";
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!strcmp(part, "hostile")) {
        RUN_COUNTED(hostile);
    } else if (!strcmp(part, "histories")) {
        histories(argc > 2 ? atoi(argv[2]) : 40, argc > 3 ? atoi(argv[3]) : 0, argc > 4 ? atoi(argv[4]) : 300);
    } else if (!strcmp(part, "shortest")) {
        RUN_COUNTED(shortest);
    } else if (!strcmp(part, "slots")) {
        RUN_COUNTED(slots);
    } else if (!strcmp(part, "stopped")) {
        RUN_COUNTED(stopped);
    } else {
        CHECK(!*part);   /* no other part: a wrong name runs nothing by mistake */
        fixed();
    }
    secp256k1_context_destroy(ctx);
    return check_done();
}

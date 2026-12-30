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
 *              one more would not
 *   histories  random histories of two honest sides (balances at both ends, fee changes, payments in flight, crossing
 *              updates): none fails or stops, and each of the host's offers is taken or refused exactly as the rule,
 *              worked out here by arithmetic from the specification, says
 *   hostile    HH-43: a host that uses fee changes to push a member out (docs/design-2026-12/THREAT-MODEL-2.md 5.2)
 *
 * Built again as test_channel_feechange_off39 with the rule off: the same histories then show the loss.
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RULE_ON GZ_CH_RULE(GZ_CH_RULE_FLOOR_AHEAD)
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
    return gz_che_pending(nd->e) && !nd->e->p.waiting_revoke && nd->e->p.have_vnonce && !nd->e->p.failed;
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

/* ---- what the host's engine would answer, asked of a copy: nothing is sent or kept ---- */

static gz_che_t PROBE;
static gz_che_out_t PROBE_OUT;

static int may_fee(uint64_t rate)
{
    PROBE = *S.host.e;
    return gz_che_update_fee(&PROBE, rate, &PROBE_OUT) == GZ_CHE_OK;
}

static int may_add(uint64_t amount)
{
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, 0xffffff);
    PROBE = *S.host.e;
    return gz_che_add(&PROBE, amount, hs, 700, &PROBE_OUT) == GZ_CHE_OK;
}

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
            CHECK(run(order) == 0 && healthy());   /* Kills ffa-no-slots, ffa-one-slot-less, ffa-no-topup, ffa-host-side-less. */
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

static int model_removed(const gz_che_persist_t *p, const gz_che_upd_t *add)
{
    uint32_t i;
    for (i = 0; i < p->n_upd; i++) {
        const gz_che_upd_t *x = &p->upd[i];
        if ((x->kind == GZ_CHE_FULFILL || x->kind == GZ_CHE_FAIL) && x->from != add->from && x->id == add->id)
            return x->m_sig && x->m_ack && x->o_sig && x->o_ack;
    }
    return 0;
}

/* Whether the host's floor holds on every commitment still to come from this side's log (7.1). */
static int model_ahead(const gz_che_t *e)
{
    const gz_che_persist_t *p = &e->p;
    uint64_t most = p->member_base, rate = p->feerate, with_output = 0, pending = 0, free_slots, mains, topup;
    uint32_t i;
    int side;
    for (i = 0; i < p->n_upd; i++) {
        const gz_che_upd_t *u = &p->upd[i];
        if (u->refused) continue;
        if (u->kind == GZ_CHE_FEE && u->amount > rate) rate = u->amount;
        if (u->kind != GZ_CHE_ADD) continue;
        if (u->from == GZ_CH_SIDE_HOST) most += u->amount;
        else if (!model_removed(p, u)) pending++;
        if (u->amount >= HMIN) with_output++;
    }
    if (most > CHW_FUNDING) return 0;
    if (p->role == GZ_CH_SIDE_HOST) {
        free_slots = pending < SLOTS ? SLOTS - pending : 0;
        if (free_slots > most / HMIN) free_slots = most / HMIN;
        with_output += free_slots;
    }
    mains = most ? 2 : 1;
    topup = most ? 329 : 0;
    for (side = 0; side <= 1; side++)
        if (CHW_FUNDING - most < model_need(rate, mains + with_output, with_output, topup, side)) return 0;
    return 1;
}

/* The rule's answer for the host with one more update in a copy of its log: a fee change, or a payment. */
static int model_with(uint8_t kind, uint64_t amount)
{
    gz_che_upd_t *u;
    PROBE = *S.host.e;
    if (PROBE.p.n_upd == GZ_CHE_MAX_UPD) return 0;
    u = &PROBE.p.upd[PROBE.p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = kind;
    u->from = GZ_CH_SIDE_HOST;
    u->amount = amount;
    return model_ahead(&PROBE);
}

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

/* ---- histories: two honest sides ---- */

static uint64_t rng;
static unsigned rnd(unsigned n)
{
    rng = rng * 6364136223846793005ull + 1442695040888963407ull;
    return (unsigned)((rng >> 33) % n);
}

typedef struct {
    uint64_t id, amount;
    uint8_t pre[32], hash[32];
    int from_host, done;
} pm_t;
static pm_t pm[512];
static int npm;

static struct {
    long steps, fee_set, fee_refused, fee_crossing, add_set, add_refused, add_at_most, member_set, member_refused,
        lost_failed, lost_stuck, model_differs;
} T;

/* One of `from_host`'s payments not yet taken or failed, from a random start; NULL when none. */
static pm_t *pick_pm(int from_host)
{
    int i, at = npm ? (int)rnd((unsigned)npm) : 0;
    for (i = 0; i < npm; i++) {
        pm_t *q = &pm[(at + i) % npm];
        if (q->from_host == from_host && !q->done) return q;
    }
    return NULL;
}

static pm_t *new_pm(int from_host, uint64_t amount)
{
    pm_t *q = &pm[npm];
    memset(q, 0, sizeof *q);
    hash_of(q->pre, q->hash, ++seq);
    q->from_host = from_host;
    q->amount = amount;
    q->id = from_host ? S.host.e->p.next_id : S.member.e->p.next_id;
    return q;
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

/* One history; 1 when the channel failed or stopped. */
static int history(uint64_t seed, int steps)
{
    int step, lost = 0, r, end;
    rng = seed * 2654435761u + 977;
    npm = 0;
    start();
    for (step = 0; step < steps && !lost; step++) {
        int op = (int)rnd(20);
        pm_t *q;
        if (npm >= 500 || S.member.n_saves > SIM_MAX_SAVES - 40 || S.host.n_saves > SIM_MAX_SAVES - 40) break;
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
            q = new_pm(1, amount);
            /* the other reasons the host's engine has to refuse an offer */
            fits = gz_che_offer_fits(S.host.e, amount) && pending_of(S.host.e, GZ_CH_SIDE_HOST) < SLOTS &&
                   !gz_che_offer_waits(S.host.e) && S.host.e->p.n_upd < GZ_CHE_MAX_UPD;
            r = sim_call_add(&S, &S.host, amount, q->hash, 700);
            if (r == GZ_CHE_OK) {
                npm++;
                T.add_set++;
                if (amount == top) T.add_at_most++;
                model = model_ahead(S.host.e);          /* with the offer in the log */
                if (RULE_ON && !model) T.model_differs++;
            } else {
                T.add_refused++;
                /* refused for the floor alone: the rule, with the offer in a copy's log, says so too */
                if (r == GZ_CHE_E_REFUSED && fits && RULE_ON && model_with(GZ_CHE_ADD, amount)) T.model_differs++;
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
            q = new_pm(0, amount);
            r = sim_call_add(&S, &S.member, amount, q->hash, 700);
            if (r == GZ_CHE_OK) {
                npm++;
                T.member_set++;
                if (RULE_ON && !model_ahead(S.member.e)) T.model_differs++;
            } else {
                T.member_refused++;
            }
            r = 0;
            break;
        }
        case 5: case 6: case 7:   /* the member takes one of the host's */
            if ((q = pick_pm(1)) != NULL && sim_call_fulfill(&S, &S.member, q->id, q->pre) == GZ_CHE_OK) q->done = 1;
            break;
        case 8:   /* the member fails one of the host's back */
            if ((q = pick_pm(1)) != NULL && sim_call_fail(&S, &S.member, q->id) == GZ_CHE_OK) q->done = 1;
            break;
        case 9: case 10:   /* the host takes one of the member's */
            if ((q = pick_pm(0)) != NULL && sim_call_fulfill(&S, &S.host, q->id, q->pre) == GZ_CHE_OK) q->done = 1;
            break;
        case 11:   /* the host fails one of the member's: it comes back */
            if ((q = pick_pm(0)) != NULL && sim_call_fail(&S, &S.host, q->id) == GZ_CHE_OK) q->done = 1;
            break;
        case 12: case 13: case 14: {   /* a fee change: often the highest the host may set */
            uint64_t top = model_most(GZ_CHE_FEE), rate;
            int model;
            switch (rnd(5)) {
            case 0: case 1: rate = top > 99 ? top : 100; break;
            case 2: rate = top + 1 + rnd(300); break;
            case 3: rate = 100 + rnd(400); break;
            default: rate = 100 + rnd(30000); break;
            }
            if (rate > CEILING) rate = CEILING;
            if (S.host.e->p.n_upd == GZ_CHE_MAX_UPD) break;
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
        case 15: case 16:   /* one message only, either way: updates cross */
            r = sim_deliver(&S, rnd(2) ? &S.host : &S.member);
            break;
        case 17: {   /* one side signs, when a signature is due */
            sim_node_t *nd = rnd(2) ? &S.host : &S.member;
            r = due(nd) ? sim_call_commit(&S, nd) : 0;
            break;
        }
        default:
            end = run((int)rnd(3));
            break;
        }
        if (r > 0 || end != 0 || S.host.e->p.failed || S.member.e->p.failed) lost = 1;
    }
    if (!lost && (run((int)rnd(3)) != 0 || !healthy())) lost = 1;
    if (lost) {
        if (S.host.e->p.failed || S.member.e->p.failed) T.lost_failed++;
        else T.lost_stuck++;
    } else {
        CHECK(can_close(&S.host) && can_close(&S.member));
    }
    sim_free(&S);
    return lost;
}

static void histories(int runs, int base)
{
    int k, lost = 0;
    memset(&T, 0, sizeof T);
    for (k = 0; k < runs; k++)
        if (history((uint64_t)(base + k) + 1, 110)) {
            if (RULE_ON || lost < 3) printf("  histories: seed %d: the channel failed or stopped\n", base + k + 1);
            lost++;
        }
    printf("histories: %d runs, %ld steps; update_fee set %ld (with a payment of the member's in flight %ld), refused "
           "%ld; the host's payments offered %ld (the most it may %ld), refused %ld; the member's offered %ld, refused "
           "%ld; channels failed %ld, stopped %ld; answers that differ from the rule %ld\n",
           runs, T.steps, T.fee_set, T.fee_crossing, T.fee_refused, T.add_set, T.add_at_most, T.add_refused,
           T.member_set, T.member_refused, T.lost_failed, T.lost_stuck, T.model_differs);
    /* the histories do what they are for: fee changes set and refused, with payments of the member's in flight, the
     * host at the most it may offer */
    CHECK(T.fee_set > runs && T.fee_refused > runs / 4 && T.fee_crossing > runs / 4);
    CHECK(T.add_set > runs && T.add_at_most > runs / 2 && T.member_set > runs);
    if (RULE_ON) {
        CHECK(lost == 0);   /* Kills ffa-off, ffa-fee-unchecked, ffa-add-unchecked, ffa-no-slots. */
        CHECK(T.model_differs == 0);   /* Kills ffa-slots-all, ffa-slot-more, ffa-one-slot-less, ffa-empty-member. */
    } else {
        CHECK(T.lost_failed > 0 && T.lost_stuck > 0);   /* the loss: honest channels fail, and stop */
    }
}

/* ---- hostile: HH-43, a host that uses fee changes to push a member out ----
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
        if (RULE_ON) {
            CHECK(r == GZ_CHE_E_REFUSED);   /* Kills ffa-host-only, ffa-add-unchecked. */
            CHECK(end == 0 && healthy() && S.member.e->p.n_upd == 0);
            CHECK(S.member.e->p.own_state.commit_feerate == top);
            CHECK(member_out(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) == held);
            CHECK(member_out(&S.host.e->p.own_state, GZ_CH_SIDE_HOST) == held);
            CHECK(can_close(&S.member));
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

int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (argc > 1 && !strcmp(argv[1], "hostile")) {
        RUN_COUNTED(hostile);
    } else if (argc > 1 && !strcmp(argv[1], "histories")) {
        histories(argc > 2 ? atoi(argv[2]) : 400, argc > 3 ? atoi(argv[3]) : 0);
    } else if (argc > 1 && !strcmp(argv[1], "shortest")) {
        RUN_COUNTED(shortest);
    } else if (argc > 1 && !strcmp(argv[1], "fixed")) {   /* everything but the random histories */
        RUN_COUNTED(shortest);
        RUN_COUNTED(model_sizes);
        if (RULE_ON) RUN_COUNTED(exact);
        RUN_COUNTED(hostile);
    } else {
        RUN_COUNTED(shortest);
        RUN_COUNTED(model_sizes);
        if (RULE_ON) RUN_COUNTED(exact);
        histories(40, 0);
        RUN_COUNTED(hostile);
    }
    secp256k1_context_destroy(ctx);
    return check_done();
}

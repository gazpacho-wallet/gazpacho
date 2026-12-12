/* channel_interim_zero_balance (tools/check-zero-balance-gate.py; safety-rule.md 12; channel.md 14, CN-17 and
 * CN-18; coordinator ruling C513): an INTERIM factory's channel holds no member balance on every path the engine
 * can credit. The engine's gate is the node's (core/node/chanpart.c chp_gate); here it is core/tree's own
 * decision, gz_tree_zb_decide, on a profile the test sets, asked with the amounts the engine gives.
 *
 * The engine's credit paths: the opening split (commitment 0 pays the member nothing), an HTLC the host adds
 * (refused by the host), an HTLC the member takes in (a breach the member fails the channel on), and the
 * member's release of a payment already committed. update_fee is taken: it moves only the host's side.
 *
 * CN-18 (safety-rule.md 12): when the gate fails while the member holds a balance (at a release, at a new offer, or
 * at the start), the member's channel freezes as at exit_started (13.2): nothing is released, failed back, signed
 * or revoked, so what it is owed stays in its latest commitment, to the sat, for the exit by the held path. Built
 * again with rule 34 off (channel_interim_off34), the same flow fails the payment back and the member's owed amount
 * falls: the loss the rule prevents. The engine has no fee credit, rotation, splice, swap-in
 * or close of its own: a close is a commitment, so the member's commitments are checked to pay it nothing.
 * A design-2 factory, the same flows, is credited: the gate tells them apart.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/tree.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;

/* One side's gate: core/tree's decision on `profile`, each question kept. */
typedef struct {
    gz_tree_profile_t profile;
    uint32_t calls;
    uint64_t held, owed;      /* the last question */
    gz_zb_t answer;           /* the last answer */
} gate_t;
static gate_t GH, GM;

static int gate_cb(void *c, uint64_t owed_held, uint64_t owed_new)
{
    gate_t *g = c;
    g->calls++;
    g->held = owed_held;
    g->owed = owed_new;
    g->answer = gz_tree_zb_decide(g->profile, owed_held, owed_new);
    /* as the node's chp_gate: a failed gate with a balance held answers GZ_CHE_GATE_FAILED */
    return g->answer == GZ_ZB_OK ? 1 : g->answer == GZ_ZB_GATE_FAILED ? GZ_CHE_GATE_FAILED : 0;
}

/* What the member is owed in its latest own commitment: its balance and the payments the host offered it. */
static uint64_t member_owed(void)
{
    const gz_ch_state_t *m = &S.member.e->p.own_state;
    uint64_t o = m->member_balance;
    for (uint32_t i = 0; i < m->n_htlcs; i++)
        if (m->htlcs[i].offered_by_host) o += m->htlcs[i].amount;
    return o;
}

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x1e;
    gz_ch_sha256(pre, 32, h);
}

/* The open's answer as chanpart.c asks it: may this factory's channel hold any member balance (the capacity). */
static int open_answer(gz_tree_profile_t p)
{
    return gz_tree_zb_decide(p, 0, CHW_FUNDING) == GZ_ZB_OK;
}

/* Both sides with their gates; the open's answers from the profiles (the host's own profile is the factory's). */
static int start(gz_tree_profile_t host, gz_tree_profile_t member, int member_open)
{
    memset(&GH, 0, sizeof GH);
    memset(&GM, 0, sizeof GM);
    GH.profile = host;
    GM.profile = member;
    if (!sim_init(&S, ctx, 0, 0)) return 0;
    S.host.cfg.gate_passed = S.host.e->cfg.gate_passed = open_answer(host);
    S.member.cfg.gate_passed = S.member.e->cfg.gate_passed = member_open;
    S.host.cfg.gate = S.host.e->cfg.gate = gate_cb;
    S.host.cfg.gate_ctx = S.host.e->cfg.gate_ctx = &GH;
    S.member.cfg.gate = S.member.e->cfg.gate = gate_cb;
    S.member.cfg.gate_ctx = S.member.e->cfg.gate_ctx = &GM;
    return sim_open(&S) == 1;
}

/* The member's latest own commitment and the host's pay the member nothing: no balance, no payment to it. */
static int pays_member_nothing(void)
{
    const gz_ch_state_t *m = &S.member.e->p.own_state, *h = &S.host.e->p.own_state;
    uint32_t i;
    if (m->member_balance != 0 || h->member_balance != 0) return 0;
    for (i = 0; i < m->n_htlcs; i++)
        if (m->htlcs[i].offered_by_host) return 0;
    for (i = 0; i < h->n_htlcs; i++)
        if (h->htlcs[i].offered_by_host) return 0;
    return 1;
}

/* ---- the opening split: commitment 0 on both sides, nothing to the member ---- */
static void interim_open(void)
{
    CHECK(open_answer(GZ_PROFILE_INTERIM) == 0 && open_answer(GZ_PROFILE_UNKNOWN) == 0);
    CHECK(open_answer(GZ_PROFILE_DESIGN2) == 1);
    CHECK(start(GZ_PROFILE_INTERIM, GZ_PROFILE_INTERIM, open_answer(GZ_PROFILE_INTERIM)));
    CHECK(S.member.e->p.own_n == 0 && S.host.e->p.own_n == 0);
    CHECK(S.member.e->cfg.gate_passed == 0 && S.host.e->cfg.gate_passed == 0);
    CHECK(pays_member_nothing());
    CHECK(gz_che_member_balance(S.member.e) == 0 && gz_che_member_balance(S.host.e) == 0);
    sim_free(&S);
}

/* ---- an HTLC the host adds: refused by the host, nothing sent ---- */
static void interim_host_add(void)
{
    uint8_t pre[32], h[32];
    hash_of(pre, h, 1);
    CHECK(start(GZ_PROFILE_INTERIM, GZ_PROFILE_INTERIM, 0));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_E_REFUSED);
    CHECK(S.out.n == 0);                                  /* no update_add_htlc leaves */
    CHECK(S.host.e->p.n_upd == 0);
    /* the host whose open passed (a design-2 answer then) still asks the gate for this credit, now INTERIM */
    S.host.e->cfg.gate_passed = 1;
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_E_REFUSED);
    CHECK(GH.calls == 1 && GH.held == 0 && GH.owed == 50000 && GH.answer == GZ_ZB_REFUSED);
    CHECK(S.host.e->p.n_upd == 0 && pays_member_nothing());
    sim_free(&S);
}

/* ---- an HTLC the member takes in: the host offering anyway fails the channel ---- */
static void interim_member_in(void)
{
    uint8_t pre[32], h[32];
    hash_of(pre, h, 2);
    /* the member's open passed, but the gate asked for this payment is INTERIM's: refused */
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_INTERIM, 1));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);   /* the add: a breach of the gate */
    CHECK(GM.calls == 1 && GM.held == 0 && GM.owed == 50000 && GM.answer == GZ_ZB_REFUSED);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_STATE);   /* failed: the host's signature is not taken */
    CHECK(S.member.e->p.failed && S.member.e->p.own_n == 0);
    CHECK(S.member.e->p.own_state.member_balance == 0 && S.member.e->p.own_state.n_htlcs == 0);
    CHECK(sim_last(&S.member)->own_n == 0);
    sim_free(&S);
    /* the member whose open did not pass asks nothing and fails the channel the same way */
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_INTERIM, 0));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);
    CHECK(GM.calls == 0 && S.member.e->p.own_state.member_balance == 0);
    sim_free(&S);
}

/* A design-2 channel where the member holds 30,000 sat (a payment released and settled) and a second payment of
 * 50,000 is irrevocably committed to it: owed 80,000. */
static void held_80000(uint8_t pre[32])
{
    uint8_t p0[32], h0[32], h[32];
    hash_of(p0, h0, 6);
    hash_of(pre, h, 3);
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, 1));
    CHECK(sim_call_add(&S, &S.host, 30000, h0, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, p0) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(gz_che_irrevocable(S.member.e, GZ_CH_SIDE_HOST, 1));
    CHECK(S.member.e->p.own_state.member_balance == 30000 && member_owed() == 80000);
}

/* ---- CN-18 at a release: the gate fails after the commit with 80,000 owed; frozen, nothing given up ---- */
static void gate_failed_release(void)
{
    uint8_t pre[32], own_txid[32], host_txid[32];
    uint64_t own_n, host_own_n;
    uint32_t saves, sent;
    held_80000(pre);
    memcpy(own_txid, S.member.e->p.own_txid, 32);
    memcpy(host_txid, S.host.e->p.own_txid, 32);
    own_n = S.member.e->p.own_n;
    host_own_n = S.host.e->p.own_n;
    saves = S.member.n_saves;
    sent = S.member.n_sent;
    /* the factory is no longer design 2 (a restore, a builder change): the gate fails with a balance held */
    GM.profile = GZ_PROFILE_INTERIM;
    GM.calls = 0;
#if GZ_CH_RULE_OFF == 34
    /* rule 34 off: the old answer, a refusal; the payment is failed back and the member's owed amount falls */
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_E_REFUSED);
    CHECK(GM.answer == GZ_ZB_GATE_FAILED && !gz_che_frozen(S.member.e));
    CHECK(gz_che_must_fail_back(S.member.e, 1) == 1);
    CHECK(sim_call_fail(&S, &S.member, 1) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && S.member.e->p.own_state.member_balance == 30000);
    CHECK(member_owed() == 30000);   /* the loss: 50,000 of the 80,000 owed given back to the host */
    (void)own_txid; (void)host_txid; (void)own_n; (void)host_own_n; (void)saves; (void)sent;
#else
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_E_FROZEN);
    CHECK(GM.calls == 1 && GM.held == 80000 && GM.owed == 130000 && GM.answer == GZ_ZB_GATE_FAILED);
    CHECK(gz_che_frozen(S.member.e) && S.member.e->cfg.gate_passed == 0);   /* payments stop (L1) */
    CHECK(S.out.n == 0 && S.member.n_sent == sent);                        /* no secret left */
    CHECK(gz_che_must_fail_back(S.member.e, 1) == 0);                      /* never failed back */
    CHECK(sim_call_fail(&S, &S.member, 1) == GZ_CHE_E_FROZEN);
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_E_FROZEN);
    /* the member offers, signs and reconnects nothing more */
    {
        uint8_t p2[32], h2[32];
        hash_of(p2, h2, 7);
        CHECK(sim_call_add(&S, &S.member, 1000, h2, 700) == GZ_CHE_E_FROZEN);
    }
    CHECK(sim_call_commit(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(gz_che_reconnect(S.member.e, &S.out) == GZ_CHE_E_FROZEN);
    /* the host's update_fee and its signature: not taken, no revocation leaves */
    CHECK(sim_call_fee(&S, &S.host, 150) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(S.member.n_sent == sent && S.member.n_saves == saves);
    /* what the exit by the held path takes: the member's latest commitment, unchanged to the byte (its txid),
     * paying its 30,000 and the 50,000 payment, its secret still the member's alone; the host's commitment the
     * same, its number unchanged */
    CHECK(S.member.e->p.own_n == own_n && memcmp(S.member.e->p.own_txid, own_txid, 32) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 30000 && member_owed() == 80000);
    CHECK(S.member.e->p.own_state.n_htlcs == 1 && S.member.e->p.own_state.htlcs[0].amount == 50000 &&
          S.member.e->p.own_state.htlcs[0].offered_by_host);
    CHECK(S.host.e->p.own_n == host_own_n && memcmp(S.host.e->p.own_txid, host_txid, 32) == 0);
    CHECK(S.host.e->p.own_state.member_balance == 30000);
    /* a start derives the freeze again from the gate (cfg.gate_failed), never from a saved flag */
    S.member.cfg.gate_failed = 1;
    S.member.cfg.gate_passed = 0;
    CHECK(sim_restart(&S, &S.member));
    CHECK(gz_che_frozen(S.member.e) && S.member.e->cfg.gate_passed == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_E_FROZEN);
    CHECK(S.member.e->p.own_n == own_n && memcmp(S.member.e->p.own_txid, own_txid, 32) == 0 && member_owed() == 80000);
#endif
    sim_free(&S);
}

/* ---- CN-18 at a new offer: the member owed 80,000, the gate fails at the host's next payment; frozen, not failed ---- */
static void gate_failed_new_offer(void)
{
    uint8_t pre[32], p2[32], h2[32], own_txid[32];
    uint32_t sent;
    uint64_t their;
    held_80000(pre);
    memcpy(own_txid, S.member.e->p.own_txid, 32);
    sent = S.member.n_sent;
    their = S.member.e->p.their_next_id;
    hash_of(p2, h2, 8);
    GM.profile = GZ_PROFILE_INTERIM;
    GM.calls = 0;
    CHECK(sim_call_add(&S, &S.host, 20000, h2, 700) == GZ_CHE_OK);   /* the host's own gate still says design 2 */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
#if GZ_CH_RULE_OFF == 34
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);   /* rule 34 off: the old answer, the channel fails */
    CHECK(S.member.e->p.failed && !gz_che_frozen(S.member.e));
    (void)own_txid; (void)sent; (void)their;
#else
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(GM.calls == 1 && GM.held == 80000 && GM.owed == 100000 && GM.answer == GZ_ZB_GATE_FAILED);
    CHECK(gz_che_frozen(S.member.e) && !S.member.e->p.failed && S.member.e->cfg.gate_passed == 0);
    CHECK(S.member.e->p.their_next_id == their && S.host.e->p.next_id == their + 1);   /* not in the member's log */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);   /* the host's signature: not taken */
    CHECK(S.member.n_sent == sent);                         /* no update_refused, no revocation */
    CHECK(memcmp(S.member.e->p.own_txid, own_txid, 32) == 0 && member_owed() == 80000);
    CHECK(S.member.e->p.own_state.member_balance == 30000);
#endif
    sim_free(&S);
}

/* ---- CN-18 at the start: a member whose start found the gate failed with a balance held starts frozen; the
 * host's side is not frozen by it (the rule is the member's) ---- */
static void gate_failed_at_start(void)
{
    gz_che_config_t cfg;
    CHECK(sim_init(&S, ctx, 0, 0));
    cfg = S.member.cfg;
    cfg.gate_failed = 1;
    cfg.gate_passed = 1;
    CHECK(gz_che_init(S.member.e, &cfg) == GZ_CHE_OK);
#if GZ_CH_RULE_OFF == 34
    CHECK(!gz_che_frozen(S.member.e) && S.member.e->cfg.gate_passed == 1);
#else
    CHECK(gz_che_frozen(S.member.e) && S.member.e->cfg.gate_passed == 0);
    CHECK(sim_call_start(&S, &S.member) == GZ_CHE_E_FROZEN && S.out.n == 0);
#endif
    cfg = S.host.cfg;
    cfg.gate_failed = 1;
    CHECK(gz_che_init(S.host.e, &cfg) == GZ_CHE_OK);
    CHECK(!gz_che_frozen(S.host.e));
    CHECK(sim_call_start(&S, &S.host) == GZ_CHE_OK);
    sim_free(&S);
}

/* ---- update_fee: taken, the host's side only ---- */
static void interim_fee(void)
{
    CHECK(start(GZ_PROFILE_INTERIM, GZ_PROFILE_INTERIM, 0));
    CHECK(sim_call_fee(&S, &S.host, 150) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_n == 1 && S.host.e->p.own_n == 1);
    CHECK(S.member.e->p.own_state.commit_feerate == 150);
    CHECK(GH.calls == 0 && GM.calls == 0);   /* nothing credited, nothing asked */
    CHECK(pays_member_nothing());
    sim_free(&S);
}

/* ---- no gate to ask (C538): a design-2 factory whose open passed still credits nothing ---- */
static void no_gate_credits_nothing(void)
{
    uint8_t pre[32], h[32];
    hash_of(pre, h, 5);
    /* the host without a gate offers nothing */
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, 1));
    S.host.cfg.gate = S.host.e->cfg.gate = NULL;
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_E_REFUSED);
    CHECK(S.out.n == 0 && S.host.e->p.n_upd == 0 && GH.calls == 0);
    sim_free(&S);
    /* the member without a gate fails the host's offer */
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, 1));
    S.member.cfg.gate = S.member.e->cfg.gate = NULL;
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);
    CHECK(GM.calls == 0 && S.member.e->p.failed && S.member.e->p.own_n == 0);
    CHECK(S.member.e->p.own_state.member_balance == 0 && S.member.e->p.own_state.n_htlcs == 0);
    sim_free(&S);
    /* a payment committed with the gate, then the gate gone: the member releases nothing */
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, 1));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    S.member.cfg.gate = S.member.e->cfg.gate = NULL;
    GM.calls = 0;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_REFUSED);
    CHECK(GM.calls == 0 && S.member.e->p.own_state.member_balance == 0);
    CHECK(sim_call_fail(&S, &S.member, 0) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(pays_member_nothing());
    sim_free(&S);
}

/* ---- the control: a design-2 factory, the same payment, credited to the sat ---- */
static void design2_credited(void)
{
    uint8_t pre[32], h[32];
    hash_of(pre, h, 4);
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, open_answer(GZ_PROFILE_DESIGN2)));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(GH.calls == 1 && GH.held == 0 && GH.owed == 50000 && GH.answer == GZ_ZB_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(GM.calls == 1 && GM.held == 0 && GM.owed == 50000 && GM.answer == GZ_ZB_OK);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(GM.calls == 2 && GM.held == 50000 && GM.owed == 100000 && GM.answer == GZ_ZB_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    interim_open();
    interim_host_add();
    interim_member_in();
    gate_failed_release();
    gate_failed_new_offer();
    gate_failed_at_start();
    interim_fee();
    no_gate_credits_nothing();
    design2_credited();
    secp256k1_context_destroy(ctx);
    return check_done();
}

/* channel_interim_zero_balance (tools/check-zero-balance-gate.py; safety-rule.md 12; channel.md 14, CN-17 and
 * CN-18; coordinator ruling C513): an INTERIM factory's channel holds no member balance on every path the engine
 * can credit. The engine's gate is the node's (core/node/chanpart.c chp_gate); here it is core/tree's own
 * decision, gz_tree_zb_decide, on a profile the test sets, asked with the amounts the engine gives.
 *
 * The engine's credit paths: the opening split (commitment 0 pays the member nothing), an HTLC the host adds
 * (refused by the host), an HTLC the member takes in (a breach the member fails the channel on), and the
 * member's release of a payment already committed (failed back when the gate fails after the commit, CN-18).
 * update_fee is taken: it moves only the host's side. The engine has no fee credit, rotation, splice, swap-in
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
    return g->answer == GZ_ZB_OK;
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

/* ---- the release of a payment already committed, when the gate fails after the commit (CN-18) ---- */
static void interim_release(void)
{
    uint8_t pre[32], h[32];
    hash_of(pre, h, 3);
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, 1));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(gz_che_irrevocable(S.member.e, GZ_CH_SIDE_HOST, 0));
    /* the factory is no longer design 2 (a restore, a builder change): the gate fails with 50,000 pending */
    GM.profile = GZ_PROFILE_INTERIM;
    GM.calls = 0;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_REFUSED);
    CHECK(GM.calls == 1 && GM.held == 50000 && GM.owed == 100000 && GM.answer == GZ_ZB_GATE_FAILED);
    /* failed back: the payment goes back to the host and the member is owed nothing */
    CHECK(sim_call_fail(&S, &S.member, 0) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && S.host.e->p.own_state.n_htlcs == 0);
    CHECK(pays_member_nothing());
    CHECK(S.out.n == 0 || S.out.act[S.out.n - 1].msg.type != GZ_CHE_MSG_FULFILL);   /* no secret left */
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
    interim_release();
    interim_fee();
    no_gate_credits_nothing();
    design2_credited();
    secp256k1_context_destroy(ctx);
    return check_done();
}

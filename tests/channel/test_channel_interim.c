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
 * at the start), the member's channel freezes as at exit_started (13.2): nothing is failed back, signed or revoked
 * and no secret is sent, so what it is owed stays in its latest commitment, to the sat, for the exit by the held
 * path. A payment owed it and irrevocably committed is kept (its secret in S4), and the member's claim package
 * takes it on chain (revcnb M-1); the host's revocations are still taken, so its replaced commitments stay
 * punishable (revcnb M-2). Built again with rule 34 off (channel_interim_off34), the same flow fails the payment
 * back and the member's owed amount falls: the loss the rule prevents. The engine has no fee credit, rotation, splice, swap-in
 * or close of its own: a close is a commitment, so the member's commitments are checked to pay it nothing.
 * A design-2 factory, the same flows, is credited: the gate tells them apart.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/channel_claim.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/signer_channel.h"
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

#if GZ_CH_RULE_OFF != 34
/* The member's claim of what it kept, as SL2-D3's leave alone builds it: its latest commitment signed, and an
 * HTLC-success for each released payment still on it, with the secret. Returns n_claim, or -1. */
static int claim_package(const uint8_t pre[32], gz_chcl_pkg_t *pkg, gz_ch_commit_t *c)
{
    static gz_chcl_scratch_t sc;
    gz_sg_ch_own_t own;
    gz_chcl_sigs_t sg;
    const gz_che_persist_t *p = &S.member.e->p;
    if (gz_sg_ch_sign_own(S.member.party->sg, S.member.party->h, &p->own_state, p->own_n, (const uint8_t(*)[32])pre,
                          1, &own) != GZ_SG_OK)
        return -1;
    memset(&sg, 0, sizeof sg);
    memcpy(sg.child_sig, own.child_sig, 64);
    sg.n_htlc = own.n_htlc;
    memcpy(sg.has_sig, own.has_sig, sizeof sg.has_sig);
    memcpy(sg.htlc_sig, own.htlc_sig, sizeof sg.htlc_sig);
    memcpy(sg.htlc_child_sig, own.htlc_child_sig, sizeof sg.htlc_child_sig);
    if (gz_chcl_package(S.member.e, 1, &sg, pkg, &sc) != GZ_CHCL_OK) return -1;
    if (gz_ch_build_commitment(ctx, &p->own_state, GZ_CH_SIDE_MEMBER, c) != GZ_CH_OK) return -1;
    return (int)pkg->n_claim;
}
#endif

/* ---- CN-18 at a release: the gate fails after the commit with 80,000 owed; frozen, nothing given up ---- */
static void gate_failed_release(void)
{
    uint8_t pre[32], own_txid[32], host_txid[32];
    uint64_t own_n, host_own_n;
    uint32_t saves, sent;
    gz_chcl_due_t d[4];
    int due = 0;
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
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 0);   /* and nothing left to claim on chain */
    (void)own_txid; (void)host_txid; (void)own_n; (void)host_own_n; (void)saves; (void)sent;
#else
    /* the release: frozen at the gate's answer; the secret kept (S4), never sent, the payment never failed back */
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_OK);
    CHECK(GM.calls == 1 && GM.held == 80000 && GM.owed == 130000 && GM.answer == GZ_ZB_GATE_FAILED);
    CHECK(gz_che_frozen(S.member.e) && S.member.e->cfg.gate_passed == 0);   /* payments stop (L1) */
    CHECK(S.member.n_sent == sent && S.host.in.head == S.host.in.tail);    /* no secret left */
    CHECK(S.member.n_saves == saves + 1 && (S.member.saves[saves].records & GZ_CHE_REC_S4) &&
          S.member.saves[saves].s4_id == 1 && memcmp(S.member.saves[saves].s4_preimage, pre, 32) == 0);
    /* M-1 (journal.md 9.2a rule 5): a keep is told from a release by its own bit: no ladder covers it */
    CHECK(S.member.saves[saves].records == (GZ_CHE_REC_S4 | GZ_CHE_REC_KEPT));   /* Kills j1-m1-kept-flag */
    CHECK(gz_che_must_fail_back(S.member.e, 1) == 0);                      /* never failed back */
    CHECK(sim_call_fail(&S, &S.member, 1) == GZ_CHE_E_FROZEN);
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_E_FROZEN);      /* kept once */
    CHECK(S.member.n_saves == saves + 1);
    /* the member offers and signs nothing more */
    {
        uint8_t p2[32], h2[32];
        hash_of(p2, h2, 7);
        CHECK(sim_call_add(&S, &S.member, 1000, h2, 700) == GZ_CHE_E_FROZEN);
    }
    CHECK(sim_call_commit(&S, &S.member) == GZ_CHE_E_FROZEN);
    /* the host's update_fee and its signature: not taken, no revocation leaves */
    CHECK(sim_call_fee(&S, &S.host, 150) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(S.member.n_sent == sent && S.member.n_saves == saves + 1);
    /* what the exit by the held path takes: the member's latest commitment, unchanged to the byte (its txid),
     * paying its 30,000 and the 50,000 payment; the host's commitment the same, its number unchanged */
    CHECK(S.member.e->p.own_n == own_n && memcmp(S.member.e->p.own_txid, own_txid, 32) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 30000 && member_owed() == 80000);
    CHECK(S.member.e->p.own_state.n_htlcs == 1 && S.member.e->p.own_state.htlcs[0].amount == 50000 &&
          S.member.e->p.own_state.htlcs[0].offered_by_host);
    CHECK(S.host.e->p.own_n == host_own_n && memcmp(S.host.e->p.own_txid, host_txid, 32) == 0);
    CHECK(S.host.e->p.own_state.member_balance == 30000);
    /* revcnb M-1: the 50,000 is the member's on chain. The claim list holds it with its secret, due by
     * h - min_expiry_delta = 700 - 40 = 660, before the host's timeout at 700 */
    CHECK(gz_chcl_released(S.member.e, 659, d, 4, &due) == 1 && due == 0);
    CHECK(d[0].amount == 50000 && d[0].cltv_expiry == 700 && d[0].go_on_chain_by == 660 &&
          memcmp(d[0].preimage, pre, 32) == 0);
    CHECK(gz_chcl_released(S.member.e, 660, d, 4, &due) == 1 && due == 1);
    {
        static gz_chcl_pkg_t pkg;
        static gz_ch_commit_t c;
        uint32_t i, pay_vout = 0, local_vout = 0;
        CHECK(claim_package(pre, &pkg, &c) == 1);
        /* the member's latest commitment, the one it kept: 30,000 to the member's to_local */
        CHECK(memcmp(pkg.txid, own_txid, 32) == 0);
        for (i = 0; i < c.tx.n_out; i++) {
            if (c.kind[i] == GZ_CH_OUT_HTLC && c.tx.out[i].value == 50000 + GZ_CH_HTLC_ANCHOR) pay_vout = i;
            if (c.kind[i] == GZ_CH_OUT_TO_LOCAL) local_vout = i;
        }
        CHECK(pay_vout != 0 && c.kind[local_vout] == GZ_CH_OUT_TO_LOCAL);
        CHECK(pkg.to_local == 30000 && c.tx.out[local_vout].value == 30000);
        /* its HTLC-success: spends the 50,000 payment's output with the secret, and pays the 50,000 to the
         * member: the second-stage output (5.1), the member's delayed key after its delay in the one leaf, the
         * host only through the revocation key of this commitment, which the member never gave */
        CHECK(memcmp(pkg.claim[0].tx.in[0].txid, pkg.txid, 32) == 0 && pkg.claim[0].tx.in[0].vout == pay_vout);
        CHECK(pkg.claim[0].amount == 50000 && pkg.claim[0].tx.out[0].value == 50000);
        CHECK(pkg.claim[0].tx.in[0].n_wit == 5 && memcmp(pkg.claim[0].tx.in[0].wit[2].b, pre, 32) == 0);
        {
            gz_ch_script_t dl;
            uint8_t leaf[32], spk[34] = {0x51, 0x20};
            CHECK(gz_ch_script_delay(c.delayed, c.delay, &dl));
            gz_ch_tapleaf(dl.b, dl.len, leaf);
            CHECK(gz_ch_taproot(ctx, c.revocation + 1, leaf, spk + 2, NULL) == GZ_CH_OK);
            CHECK(c.delay == S.member.e->p.own_state.W_host && pkg.claim[0].tx.out[0].len == 34 &&
                  memcmp(pkg.claim[0].tx.out[0].script, spk, 34) == 0);
        }
        CHECK(memcmp(pkg.claim[0].child.in[0].txid, pkg.claim[0].txid, 32) == 0 && pkg.claim[0].child.in[0].n_wit == 1);
        /* in all, the member's outputs on chain: 30,000 + 50,000, the 80,000 it was owed */
        CHECK(pkg.to_local + pkg.claim[0].tx.out[0].value == 80000);
    }
    /* a start derives the freeze again from the gate (cfg.gate_failed), never from a saved flag; the kept
     * secret is in the journal (S4) */
    S.member.cfg.gate_failed = 1;
    S.member.cfg.gate_passed = 0;
    CHECK(sim_restart(&S, &S.member));
    CHECK(gz_che_frozen(S.member.e) && S.member.e->cfg.gate_passed == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_E_FROZEN);
    CHECK(S.member.e->p.own_n == own_n && memcmp(S.member.e->p.own_txid, own_txid, 32) == 0 && member_owed() == 80000);
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 1 && d[0].amount == 50000 && memcmp(d[0].preimage, pre, 32) == 0);
    printf("CN-18: frozen at the release; 50,000 kept and claimed on the member's commitment, 80,000 in all\n");
#endif
    sim_free(&S);
}

/* ---- CN-18 started frozen with the payment owed not yet released: the payee's release keeps it, the same ---- */
static void gate_failed_keep_at_start(void)
{
    uint8_t pre[32], wrong[32];
    uint32_t sent;
    gz_chcl_due_t d[4];
    int due = 0;
    held_80000(pre);
    sent = S.member.n_sent;
    S.member.cfg.gate_failed = 1;
    S.member.cfg.gate_passed = 0;
    CHECK(sim_restart(&S, &S.member));
#if GZ_CH_RULE_OFF == 34
    CHECK(!gz_che_frozen(S.member.e));
    (void)wrong; (void)sent; (void)d; (void)due;
#else
    CHECK(gz_che_frozen(S.member.e));
    memcpy(wrong, pre, 32);
    wrong[31] ^= 1;
    CHECK(sim_call_fulfill(&S, &S.member, 1, wrong) == GZ_CHE_E_ARG);   /* not the payment's secret */
    CHECK(sim_call_fulfill(&S, &S.member, 9, pre) == GZ_CHE_E_ARG);     /* no such payment */
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_ARG);     /* another payment, settled already */
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_OK);
    CHECK(S.member.n_sent == sent && S.host.in.head == S.host.in.tail);
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 1 && d[0].amount == 50000 && d[0].go_on_chain_by == 660);
    CHECK(member_owed() == 80000);
    /* a reconnection: the kept secret never leaves. The member sends its channel_reestablish and nothing again
     * (no update_fulfill_htlc, which an unfrozen member re-sends for a fulfil no commitment of the host's holds) */
    CHECK(sim_reconnect_send(&S) == 0);
    CHECK(S.member.n_sent == sent + 1 && S.member.sent[sent].type == GZ_CHE_MSG_REESTABLISH);
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
    while (sim_deliver(&S, &S.member) != -1) {
    }
    CHECK(S.member.n_sent == sent + 1);
    for (uint32_t i = S.host.in.head; i != S.host.in.tail; i++)
        CHECK(S.host.in.m[i % SIM_QUEUE].type != GZ_CHE_MSG_FULFILL);
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 1 && member_owed() == 80000 && gz_che_frozen(S.member.e));
#endif
    sim_free(&S);
}

/* ---- CN-18: a frozen member keeps a payment only once it is irrevocably committed (CH-12), as a release ---- */
static void gate_failed_keep_waits(void)
{
    uint8_t pre[32], p2[32], h2[32];
    gz_chcl_due_t d[4];
    int due = 0;
    held_80000(pre);
    hash_of(p2, h2, 11);
    /* the host offers 20,000 and signs; the member takes it, revokes, and signs back: the host has not revoked yet */
    CHECK(sim_call_add(&S, &S.host, 20000, h2, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(S.member.e->p.waiting_revoke == 1);   /* its revocation and its signature sent, at the host's commit */
    S.member.cfg.gate_failed = 1;
    S.member.cfg.gate_passed = 0;
    CHECK(sim_restart(&S, &S.member));
#if GZ_CH_RULE_OFF == 34
    CHECK(!gz_che_frozen(S.member.e));
    (void)d; (void)due;
#else
    CHECK(gz_che_frozen(S.member.e));
    CHECK(sim_call_fulfill(&S, &S.member, 2, p2) == GZ_CHE_E_REFUSED);   /* the host could still publish without it */
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 0);
    /* the host revokes (its revocation, taken while frozen): now irrevocable, and kept */
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK && sim_deliver(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && S.member.e->p.waiting_revoke == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 2, p2) == GZ_CHE_OK);
    CHECK(gz_chcl_released(S.member.e, 0, d, 4, &due) == 1 && d[0].amount == 20000 && memcmp(d[0].preimage, p2, 32) == 0);
    CHECK(member_owed() == 100000);
#endif
    sim_free(&S);
}

/* ---- revcnb M-2: frozen, the host's revoke_and_ack is still taken, so its replaced commitment is punishable ---- */
static void gate_failed_revoke(int lost)
{
    uint8_t pre[32], host_old[32];
    uint64_t r, own_n, saves;
    uint32_t pf, sent;
    int got_revoke = 0, res;
    held_80000(pre);
    /* the member releases the 50,000 (the gate passes) and signs the host's next commitment; the host takes it,
     * revokes its commitment and signs back, but nothing of that has reached the member yet */
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.member) == GZ_CHE_OK);
    CHECK(S.member.e->p.waiting_revoke == 1);
    memcpy(host_old, S.host.e->p.own_txid, 32);
    r = S.host.e->p.own_n;
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK && sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* fulfil, commit */
    CHECK(S.host.e->p.own_n == r + 1 && memcmp(S.host.e->p.own_txid, host_old, 32) != 0);
    /* now the member's start finds the gate failed with the balance held */
    S.member.cfg.gate_failed = 1;
    S.member.cfg.gate_passed = 0;
    CHECK(sim_restart(&S, &S.member));
    own_n = S.member.e->p.own_n;
    pf = S.member.n_pf;
    sent = S.member.n_sent;
    saves = S.member.n_saves;
#if GZ_CH_RULE_OFF == 34
    (void)lost; (void)got_revoke; (void)res; (void)own_n; (void)pf; (void)sent; (void)saves;
    CHECK(!gz_che_frozen(S.member.e));
#else
    CHECK(gz_che_frozen(S.member.e) && S.member.e->p.waiting_revoke == 1 && S.member.e->p.other_revoked != r);
    if (lost) {
        /* the revocation is lost with the connection: both re-establish; the frozen member checks the host's and
         * sends nothing again (no revocation, no signature, no fulfil); the host sends its revocation again */
        CHECK(sim_reconnect_send(&S) == 0);
        CHECK(S.member.n_sent == sent + 1 && S.member.sent[sent].type == GZ_CHE_MSG_REESTABLISH);
        CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
        sent = S.member.n_sent;
    }
    while ((res = sim_deliver(&S, &S.member)) != -1) {
        const gz_che_msg_t *m = &S.member.in.m[(S.member.in.head - 1) % SIM_QUEUE];
        if (m->type == GZ_CHE_MSG_REVOKE) {
            CHECK(res == GZ_CHE_OK);
            got_revoke = 1;
        } else if (m->type == GZ_CHE_MSG_REESTABLISH) {
            CHECK(res == GZ_CHE_OK);
        } else {
            CHECK(res == GZ_CHE_E_FROZEN);   /* the host's new signature: not taken */
        }
    }
    CHECK(got_revoke && S.member.e->p.waiting_revoke == 0 && S.member.e->p.other_revoked == r);
    /* the penalty file holds the host's replaced commitment r, its txid, with signed penalties: if the host
     * publishes it, the member takes everything (10.1) */
    CHECK(S.member.n_pf == pf + 1 && S.member.pf[pf].n == r && memcmp(S.member.pf[pf].txid, host_old, 32) == 0 &&
          S.member.pf[pf].count > 0);
    CHECK(S.member.guard == r);
    /* and still frozen: nothing sent but the re-establishment, its own commitment kept */
    CHECK(S.member.n_sent == sent && S.member.e->p.own_n == own_n && gz_che_frozen(S.member.e));
    CHECK(S.member.n_saves > saves);
    printf("CN-18: frozen, the host's revocation of %llu taken%s; its old commitment punishable\n",
           (unsigned long long)r, lost ? " after a reconnection" : "");
#endif
    sim_free(&S);
}

/* ---- revcnb L-4: a frozen payer still takes the secret of its payment (its proof of payment), and signs nothing ---- */
static void gate_failed_payer(void)
{
    uint8_t p0[32], h0[32], pre[32], h[32];
    uint32_t sent, i, found = 0;
    hash_of(p0, h0, 9);
    hash_of(pre, h, 10);
    CHECK(start(GZ_PROFILE_DESIGN2, GZ_PROFILE_DESIGN2, 1));
    CHECK(sim_call_add(&S, &S.host, 100000, h0, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, p0) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    /* the member pays 20,000 through the host, irrevocably committed */
    CHECK(sim_call_add(&S, &S.member, 20000, h, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(gz_che_irrevocable(S.member.e, GZ_CH_SIDE_MEMBER, 0));
    S.member.cfg.gate_failed = 1;
    S.member.cfg.gate_passed = 0;
    CHECK(sim_restart(&S, &S.member));
    sent = S.member.n_sent;
    CHECK(sim_call_fulfill(&S, &S.host, 0, pre) == GZ_CHE_OK);   /* the payee was paid: the host releases */
#if GZ_CH_RULE_OFF == 34
    CHECK(!gz_che_frozen(S.member.e) && sim_deliver(&S, &S.member) == GZ_CHE_OK);
    (void)sent; (void)i; (void)found;
#else
    CHECK(gz_che_frozen(S.member.e));
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
    for (i = 0; i < S.member.e->p.n_upd; i++) {
        const gz_che_upd_t *u = &S.member.e->p.upd[i];
        if (u->kind == GZ_CHE_FULFILL && u->from == GZ_CH_SIDE_HOST && u->id == 0 && memcmp(u->preimage, pre, 32) == 0)
            found++;
    }
    CHECK(found == 1);   /* the secret is the payer's: the payment layer records it (pay_payer_on_fulfill) */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);   /* the host's signature: not taken */
    CHECK(S.member.n_sent == sent);                         /* nothing sent: no revocation, no signature */
#endif
    sim_free(&S);
}

/* ---- CN-18 at a new offer: the member owed 80,000, the gate fails at the host's next payment; frozen, not failed ---- */
static void gate_failed_new_offer(void)
{
    uint8_t pre[32], p2[32], h2[32], own_txid[32];
    uint32_t sent, n_upd;
    uint64_t their;
    held_80000(pre);
    memcpy(own_txid, S.member.e->p.own_txid, 32);
    sent = S.member.n_sent;
    their = S.host.e->p.next_id;
    n_upd = S.member.e->p.n_upd;
    hash_of(p2, h2, 8);
    GM.profile = GZ_PROFILE_INTERIM;
    GM.calls = 0;
    CHECK(sim_call_add(&S, &S.host, 20000, h2, 700) == GZ_CHE_OK);   /* the host's own gate still says design 2 */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
#if GZ_CH_RULE_OFF == 34
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);   /* rule 34 off: the old answer, the channel fails */
    CHECK(S.member.e->p.failed && !gz_che_frozen(S.member.e));
    (void)own_txid; (void)sent; (void)their; (void)n_upd;
#else
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FROZEN);
    CHECK(GM.calls == 1 && GM.held == 80000 && GM.owed == 100000 && GM.answer == GZ_ZB_GATE_FAILED);
    CHECK(gz_che_frozen(S.member.e) && !S.member.e->p.failed && S.member.e->cfg.gate_passed == 0);
    CHECK(S.member.e->p.n_upd == n_upd && S.host.e->p.next_id == their + 1);   /* not in the member's log */
    CHECK(S.member.e->p.their_next_id <= their);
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
    gate_failed_keep_at_start();
    gate_failed_keep_waits();
    gate_failed_revoke(0);
    gate_failed_revoke(1);
    gate_failed_payer();
    gate_failed_new_offer();
    gate_failed_at_start();
    interim_fee();
    no_gate_credits_nothing();
    design2_credited();
    secp256k1_context_destroy(ctx);
    return check_done();
}

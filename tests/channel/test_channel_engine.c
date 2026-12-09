/* The channel engine's update protocol (spec/channel.md 9; SL2-B4a1 and
 * SL2-B4a2) in the two-party simulator (sim_channel.h): the opening's
 * commitments 0, the zero-balance gate, a payment to the member step by step
 * (9.3) with BOLT 2's order, and SIM-CH-4: a crash at every journal point,
 * then a restart from the journal. Built on tentative owner decisions
 * (2026-12-07).
 *
 * Built again as test_channel_engine_offN with rule N off
 * (gazpacho/channel_rules.h: 11 SAVE_FIRST), where it runs that rule's
 * scenario only and asserts the loss.
 *
 * The simulator opens the gate (a design-2 factory that passed it) to run
 * payments; nothing in the program opens it. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;

static inline void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x5a;
    gz_ch_sha256(pre, 32, h);
}

/* A side's latest complete commitment, from its journal, spends the channel
 * output: it can close on it. */
static int can_close(const sim_node_t *nd)
{
    const gz_che_persist_t *p = sim_last(nd);
    if (!p || p->own_n == GZ_CHE_NONE) return 1;   /* nothing to close on before commitment 0: nothing at stake */
    return chw_spends(&S.w, &p->own_state, (gz_ch_side_t)p->role, p->own_sig, CHW_FUNDING);
}

/* The host's output on a complete commitment, by 4.5's formula. */
static inline uint64_t host_main_by_formula(const gz_ch_state_t *st, gz_ch_side_t side)
{
    static gz_ch_commit_t c;
    uint64_t pending = 0, bh, anchor = side == GZ_CH_SIDE_HOST ? 240u : 330u, topup;
    uint32_t i;
    if (gz_ch_build_commitment(ctx, st, side, &c) != GZ_CH_OK) return 0;
    for (i = 0; i < st->n_htlcs; i++) pending += st->htlcs[i].amount;
    bh = st->funding_amount - st->member_balance - pending;
    topup = st->member_balance > 0 && st->member_balance < 330 ? 330 - st->member_balance : 0;
    return bh - c.fee_commit - anchor - 330u * c.n_untrimmed - topup;
}

static inline uint64_t host_main(const gz_ch_state_t *st, gz_ch_side_t side)
{
    static gz_ch_commit_t c;
    if (gz_ch_build_commitment(ctx, st, side, &c) != GZ_CH_OK) return 0;
    return c.host_main;
}

#if GZ_CH_RULE_OFF == 0
/* ---- the opening ---- */
static void open_both(void)
{
    const gz_che_persist_t *h, *m;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    h = sim_last(&S.host);
    m = sim_last(&S.member);
    CHECK(h && m && h->own_n == 0 && m->own_n == 0 && h->other_n == 0 && m->other_n == 0);
    CHECK(can_close(&S.host) && can_close(&S.member));
    CHECK(m->own_state.member_balance == 0 && h->own_state.member_balance == 0);
    /* the host journals its secrets before its point leaves (local_secret) */
    CHECK(S.host.n_saves >= 1 && (S.host.saves[0].records & GZ_CHE_REC_LOCAL));
    /* commitment 0 saved complete (S5) on both sides */
    CHECK((S.host.saves[S.host.n_saves - 1].records & GZ_CHE_REC_COMMIT0) &&
          (S.member.saves[S.member.n_saves - 1].records & GZ_CHE_REC_COMMIT0));
    sim_free(&S);
}

/* ---- the zero-balance gate (14): nothing credited before it ---- */
static void gate(void)
{
    uint8_t pre[32], h[32];
    hash_of(pre, h, 1);
    CHECK(sim_init(&S, ctx, 0, 0));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_E_REFUSED);
    sim_free(&S);
    /* a host that offers anyway: the member fails the channel and completes
     * nothing past commitment 0 */
    CHECK(sim_init(&S, ctx, 1, 0));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_STATE);   /* failed: the host's signature is not taken */
    CHECK(S.member.e->p.own_n == 0 && S.member.e->p.own_state.member_balance == 0);
    CHECK(sim_last(&S.member)->own_n == 0);
    sim_free(&S);
}

/* ---- 9.3: a payment to the member, steps 1 and 2 ---- */
static void payment_round(void)
{
    const gz_che_persist_t *m;
    uint8_t pre[32], hs[32];
    uint32_t saves;
    hash_of(pre, hs, 2);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    /* 1. the host: update_add_htlc, then commitment_signed for the member's 1 */
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    saves = S.host.n_saves;
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(S.out.n == 2 && S.out.act[0].kind == GZ_CHE_ACT_SAVE && (S.out.act[0].records & GZ_CHE_REC_S1) &&
          S.out.act[1].kind == GZ_CHE_ACT_SEND && S.out.act[1].msg.type == GZ_CHE_MSG_COMMIT);   /* S1 first */
    CHECK(S.host.n_saves == saves + 1);
    /* 2. the member: completes 1, then one batch, revoke_and_ack for 0, and
     * commitment_signed for the host's 1 with the payment, in that order */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the add */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the commitment */
    CHECK(S.out.n == 3 && S.out.act[0].kind == GZ_CHE_ACT_SAVE &&
          (S.out.act[0].records & (GZ_CHE_REC_S1 | GZ_CHE_REC_S2)) == (GZ_CHE_REC_S1 | GZ_CHE_REC_S2) &&
          S.out.act[1].msg.type == GZ_CHE_MSG_REVOKE && S.out.act[2].msg.type == GZ_CHE_MSG_COMMIT);
    m = sim_last(&S.member);
    CHECK(m->own_n == 1 && m->other_n == 1);
    CHECK(m->own_state.n_htlcs == 1 && m->own_state.htlcs[0].amount == 50000 && m->own_state.htlcs[0].offered_by_host);
    CHECK(m->other_state.n_htlcs == 1);   /* the host's 1 includes the host's add (9.3, 9.1) */
    CHECK(m->own_state.member_balance == 0);   /* nothing credited: the payment is pending */
    CHECK(can_close(&S.member));
    CHECK(host_main(&m->own_state, GZ_CH_SIDE_MEMBER) == host_main_by_formula(&m->own_state, GZ_CH_SIDE_MEMBER));
    sim_free(&S);
}

#endif

/* ---- SIM-CH-4 (S1, S2, S5): a crash at every action of the opening and of
 * the first update, on either side ---- */

/* What must hold of a side after its crash and restart; returns the number
 * of revocations sent of the commitment the journal holds as the latest (a
 * side that would then close on a revoked commitment). */
static int revoked_latest;
static void after_crash(sim_node_t *nd)
{
    const gz_che_persist_t *p = sim_last(nd);
    uint32_t i, commits = 0;
    uint8_t pt[33];
    CHECK(can_close(nd));
    for (i = 0; i < nd->n_sent; i++) {
        const gz_che_msg_t *msg = &nd->sent[i];
        if (msg->type == GZ_CHE_MSG_COMMIT) commits++;
        /* S2 before revoke_and_ack: no secret sent of the latest journaled commitment */
        if (msg->type == GZ_CHE_MSG_REVOKE && p && p->own_n != GZ_CHE_NONE) {
            if (nd == &S.member) {
                CHECK(gz_sg_ch_point(nd->party->sg, nd->party->h, p->own_n, pt) == GZ_SG_OK);
            } else {
                const gz_che_pt_t *t = NULL;
                int k;
                for (k = 0; k < 4; k++)
                    if (p->my_pt[k].used && p->my_pt[k].n == p->own_n) t = &p->my_pt[k];
                CHECK(t != NULL);
                if (t) memcpy(pt, t->point, 33);
            }
            if (gz_sg_ch_check_secret(nd->party->sg, pt, msg->secret) != GZ_SG_E_SECRET) revoked_latest++;
        }
    }
    /* S1 before commitment_signed: every commitment sent is journaled */
    if (commits && GZ_CH_RULE(GZ_CH_RULE_SAVE_FIRST)) CHECK(p && p->other_n != GZ_CHE_NONE && p->other_n + 1 >= commits);
    /* after the restart the signer holds the journal's line (CN-13) */
    if (p && p->other_n != GZ_CHE_NONE && p->other_n > 0) {
        gz_ch_state_t var = p->other_state;
        static gz_sg_ch_signed_t sg;
        uint8_t vn[66];
        memset(vn, 2, sizeof vn);   /* never parsed: the number check comes first */
        var.commit_feerate += 100;
        CHECK(gz_sg_ch_sign_other(nd->party->sg, nd->party->h, &var, p->other_n, vn, &sg) == GZ_SG_E_NUMBER);
    }
}

static int scenario(void)
{
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, 3);
    if (sim_call_start(&S, &S.host) || S.host.crashed) return 0;
    if (sim_call_start(&S, &S.member) || S.member.crashed) return 0;
    if (sim_settle(&S) || S.host.crashed || S.member.crashed) return 0;
    if (sim_call_add(&S, &S.host, 60000, hs, 700) || S.host.crashed) return 0;
    if (sim_call_commit(&S, &S.host) || S.host.crashed) return 0;
    while (S.member.in.head != S.member.in.tail && !S.member.crashed) sim_deliver(&S, &S.member);
    if (S.member.crashed) return 0;
    return !S.host.crashed;
}

static void sim_ch_4_s12(void)
{
    long k;
    int side, points = 0;
    for (side = 0; side < 2; side++) {
        for (k = 0;; k++) {
            sim_node_t *nd;
            int finished;
            CHECK(sim_init(&S, ctx, 1, 1));
            nd = side == 0 ? &S.member : &S.host;
            nd->crash_at = k;
            finished = scenario();
            if (finished && !nd->crashed) {
                sim_free(&S);
                break;
            }
            CHECK(nd->crashed);
            CHECK(sim_restart(&S, nd));
            after_crash(nd);
            after_crash(nd->peer);
            points++;
            sim_free(&S);
        }
    }
    CHECK(points >= 10);
    if (GZ_CH_RULE(GZ_CH_RULE_SAVE_FIRST)) {
        CHECK(revoked_latest == 0);
    } else {
        /* the loss: a side restarted whose journaled latest commitment it had
         * already revoked; closing on it hands the other side its balance */
        CHECK(revoked_latest > 0);
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    open_both();
    gate();
    payment_round();
#endif
    sim_ch_4_s12();
    secp256k1_context_destroy(ctx);
    return check_done();
}

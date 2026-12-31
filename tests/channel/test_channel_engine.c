/* The channel engine's update protocol (spec/channel.md 9; SL2-B4a1 and
 * SL2-B4a2) in the two-party simulator (sim_channel.h): the opening's
 * commitments 0, the zero-balance gate, a payment to the member step by step
 * (9.3) with BOLT 2's order, and SIM-CH-4: a crash at every journal point,
 * then a restart from the journal. Built on tentative owner decisions
 * (2026-12-07).
 *
 * Built again as test_channel_engine_offN with rule N off
 * (gazpacho/channel_rules.h: 11 SAVE_FIRST, 12 RELEASE), where it runs that rule's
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

#if GZ_CH_RULE_OFF == 0 /* the helpers below are used only by the checks inside this block */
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

/* ---- the opening's order (messages.md 14.2; docs/notes/d2-open.md 5; SL2-B9 B9-5) ---- */

/* The next message queued for `nd`, without taking it. */
static gz_che_msg_t *peek(sim_node_t *nd)
{
    return nd->in.head == nd->in.tail ? NULL : &nd->in.m[nd->in.head % SIM_QUEUE];
}

/* Start both sides and deliver until `nd` holds a message of `type` (not taken). */
static gz_che_msg_t *open_until(sim_node_t *nd, uint8_t type)
{
    int guard = 0;
    if (sim_call_start(&S, &S.host) != GZ_CHE_OK || sim_call_start(&S, &S.member) != GZ_CHE_OK) return NULL;
    while (guard++ < 8) {
        gz_che_msg_t *m = peek(nd);
        if (m && m->type == type) return m;
        if (peek(&S.host)) CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
        else if (peek(&S.member)) CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
        else return NULL;
    }
    return NULL;
}

static void open_order(void)
{
    gz_che_msg_t *m, bad;
    const gz_che_persist_t *h, *mm;
    uint32_t i, types[8];
    gz_che_err_t r;
    /* the transcript: the host O1, the member O2, the host O3, the member O4 and its ready, the host's ready;
     * the member sends nothing at its start */
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_call_start(&S, &S.member) == GZ_CHE_OK && S.member.n_sent == 0 && S.member.n_saves == 0);
    CHECK(sim_call_start(&S, &S.host) == GZ_CHE_OK && sim_settle(&S) == 0);
    CHECK(S.host.n_sent == 3 && S.member.n_sent == 3);
    if (S.host.n_sent == 3 && S.member.n_sent == 3) {
        CHECK(S.host.sent[0].type == GZ_CHE_MSG_OPEN && S.host.sent[1].type == GZ_CHE_MSG_CREATED &&
              S.host.sent[2].type == GZ_CHE_MSG_READY);
        CHECK(S.member.sent[0].type == GZ_CHE_MSG_ACCEPT && S.member.sent[1].type == GZ_CHE_MSG_SIGNED &&
              S.member.sent[2].type == GZ_CHE_MSG_READY);
        CHECK(S.host.sent[1].n_htlc == 0 && S.member.sent[1].n_htlc == 0);
    }
    /* both commitments 0 complete, the same transactions on both sides; the host's balance the whole */
    h = sim_last(&S.host);
    mm = sim_last(&S.member);
    CHECK(h && mm && h->own_n == 0 && mm->own_n == 0 && h->other_n == 0 && mm->other_n == 0);
    if (h && mm) {
        CHECK(memcmp(h->own_txid, mm->other_txid, 32) == 0 && memcmp(mm->own_txid, h->other_txid, 32) == 0);
        CHECK(memcmp(h->own_txid, mm->own_txid, 32) != 0);
        CHECK(h->own_state.member_balance == 0 && mm->own_state.member_balance == 0);
    }
    /* the member's saves: exactly one, S5 with S1 (its commitment 0 complete, the host's signed); the host's:
     * its secrets, S1 at O2, S5 at O4 */
    CHECK(S.member.n_saves == 1 && S.member.saves[0].records == (GZ_CHE_REC_COMMIT0 | GZ_CHE_REC_S1));
    CHECK(S.host.n_saves == 3 && S.host.saves[0].records == GZ_CHE_REC_LOCAL &&
          S.host.saves[1].records == GZ_CHE_REC_S1 && S.host.saves[2].records == GZ_CHE_REC_COMMIT0);
    sim_free(&S);

    /* S5 before funding_signed (OF-8): at O3 the member's call saves first, then sends O4, then ready */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.member, GZ_CHE_MSG_CREATED);
    CHECK(m != NULL);
    if (m) {
        bad = *m;
        r = gz_che_recv(S.member.e, &bad, &S.out);
        CHECK(r == GZ_CHE_OK && S.out.n == 3);
        for (i = 0; i < S.out.n && i < 8; i++) types[i] = S.out.act[i].kind == GZ_CHE_ACT_SAVE ? 0u : S.out.act[i].msg.type;
        CHECK(S.out.n == 3 && S.out.act[0].kind == GZ_CHE_ACT_SAVE &&
              S.out.act[0].records == (GZ_CHE_REC_COMMIT0 | GZ_CHE_REC_S1) && types[1] == GZ_CHE_MSG_SIGNED &&
              types[2] == GZ_CHE_MSG_READY);
        CHECK(S.out.snap.own_n == 0 && S.out.snap.other_n == 0);
    }
    sim_free(&S);

    /* rev280b L-3: S5 before the host's channel_ready (CN-8): at O4 the host's call saves its commitment 0
     * first, then sends ready; nothing outward before that save */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.host, GZ_CHE_MSG_SIGNED);
    CHECK(m != NULL);
    if (m) {
        bad = *m;
        r = gz_che_recv(S.host.e, &bad, &S.out);
        CHECK(r == GZ_CHE_OK && S.out.n == 2);
        CHECK(S.out.n == 2 && S.out.act[0].kind == GZ_CHE_ACT_SAVE && S.out.act[0].records == GZ_CHE_REC_COMMIT0 &&
              S.out.act[1].kind != GZ_CHE_ACT_SAVE && S.out.act[1].msg.type == GZ_CHE_MSG_READY);
        CHECK(S.out.snap.own_n == 0 && S.out.snap.other_n == 0);
    }
    sim_free(&S);

    /* a commitment_signed that would complete commitment 0 (the old stand-in) fails the opening: nothing
     * completed, nothing signed, nothing saved */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.member, GZ_CHE_MSG_CREATED);
    CHECK(m != NULL);
    if (m) {
        bad = *m;
        bad.type = GZ_CHE_MSG_COMMIT;
        CHECK(gz_che_recv(S.member.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0);
        CHECK(S.member.e->p.failed && S.member.e->p.own_n == GZ_CHE_NONE && S.member.e->p.other_n == GZ_CHE_NONE);
        /* failed: the real O3 is not taken either */
        CHECK(gz_che_recv(S.member.e, m, &S.out) == GZ_CHE_E_STATE && S.member.e->p.own_n == GZ_CHE_NONE);
    }
    sim_free(&S);

    /* a second open_channel (even the same) fails the member's opening */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.member, GZ_CHE_MSG_OPEN);
    CHECK(m != NULL);
    if (m) {
        bad = *m;
        CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && S.member.n_sent == 1);
        CHECK(gz_che_recv(S.member.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0 && S.member.e->p.failed);
    }
    sim_free(&S);

    /* out of order, each fails the opening with nothing signed: the member given funding_created before
     * open_channel; the host given funding_signed before accept_channel, an open_channel, or a second
     * accept_channel */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.member, GZ_CHE_MSG_OPEN);
    CHECK(m != NULL);
    if (m) {
        bad = *m;
        bad.type = GZ_CHE_MSG_CREATED;
        CHECK(gz_che_recv(S.member.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.member.e->p.own_n == GZ_CHE_NONE);
    }
    sim_free(&S);
    for (i = 0; i < 3; i++) {
        CHECK(sim_init(&S, ctx, 1, 1));
        m = open_until(&S.host, GZ_CHE_MSG_ACCEPT);
        CHECK(m != NULL);
        if (m) {
            bad = *m;
            if (i == 0) bad.type = GZ_CHE_MSG_SIGNED;
            if (i == 1) bad.type = GZ_CHE_MSG_OPEN;
            if (i == 2) CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* the real one first */
            CHECK(gz_che_recv(S.host.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0 && S.host.e->p.failed);
            CHECK(S.host.e->p.own_n == GZ_CHE_NONE);
        }
        sim_free(&S);
    }

    /* the node's refusal of the opening's terms (gz_che_abort): the channel fails before commitment 0; once
     * commitment 0 is complete there is no opening left to abort */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.member, GZ_CHE_MSG_OPEN);
    CHECK(m != NULL);
    CHECK(gz_che_abort(S.member.e, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0 && S.member.e->p.failed);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_STATE && S.member.n_sent == 0);   /* O1 not answered */
    sim_free(&S);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(gz_che_abort(S.member.e, &S.out) == GZ_CHE_E_STATE && !S.member.e->p.failed);
    CHECK(gz_che_abort(S.host.e, &S.out) == GZ_CHE_E_STATE && !S.host.e->p.failed);
    sim_free(&S);

    /* rev280a M-1 (A, B): a wrong partial signature in funding_created (at the member) or funding_signed (at
     * the host) fails the opening: commitment 0 not completed, nothing saved, no funding_signed or ready */
    for (i = 0; i < 2; i++) {
        sim_node_t *nd;
        uint32_t saves;
        CHECK(sim_init(&S, ctx, 1, 1));
        nd = i == 0 ? &S.member : &S.host;
        m = open_until(nd, i == 0 ? GZ_CHE_MSG_CREATED : GZ_CHE_MSG_SIGNED);
        CHECK(m != NULL);
        if (m) {
            saves = nd->n_saves;
            bad = *m;
            bad.psig[7] ^= 0x01;
            CHECK(gz_che_recv(nd->e, &bad, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0);
            CHECK(nd->e->p.failed && nd->e->p.own_n == GZ_CHE_NONE && nd->n_saves == saves);
            /* the real one afterwards is not taken either */
            CHECK(gz_che_recv(nd->e, m, &S.out) == GZ_CHE_E_STATE && nd->e->p.own_n == GZ_CHE_NONE);
        }
        sim_free(&S);
    }

    /* rev280a L-3 (OF-5): an opening interrupted by a restart is aborted, never resumed. The member restarted
     * between O2 and O3 (nothing of the opening saved) fails O3; the host restarted between O1 and O4 (its
     * commitment-0 nonce lost) fails O4 and sends no second open_channel */
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.member, GZ_CHE_MSG_CREATED);
    CHECK(m != NULL && S.member.n_saves == 0);
    if (m) {
        bad = *m;
        CHECK(sim_restart(&S, &S.member));
        CHECK(gz_che_recv(S.member.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0);
        CHECK(S.member.e->p.own_n == GZ_CHE_NONE && S.member.n_saves == 0);
    }
    sim_free(&S);
    CHECK(sim_init(&S, ctx, 1, 1));
    m = open_until(&S.host, GZ_CHE_MSG_SIGNED);
    CHECK(m != NULL);
    if (m) {
        uint32_t sent, saves;
        bad = *m;
        CHECK(sim_restart(&S, &S.host));
        sent = S.host.n_sent;
        saves = S.host.n_saves;
        CHECK(gz_che_start(S.host.e, &S.out) == GZ_CHE_E_STATE && S.out.n == 0);   /* no O1 again */
        CHECK(gz_che_recv(S.host.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.out.n == 0);
        CHECK(S.host.e->p.own_n == GZ_CHE_NONE && S.host.n_sent == sent && S.host.n_saves == saves);
    }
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
    /* the open passed, but no gate to ask (CN-17, fail closed): the host
     * offers nothing, and a member without one takes nothing offered */
    CHECK(sim_init(&S, ctx, 1, 1));
    S.host.cfg.gate = S.host.e->cfg.gate = NULL;
    S.member.cfg.gate = S.member.e->cfg.gate = NULL;
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_E_REFUSED);
    CHECK(S.host.e->p.n_upd == 0);
    S.host.cfg.gate = S.host.e->cfg.gate = sim_gate;
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_E_FAILED);
    CHECK(S.member.e->p.own_n == 0 && S.member.e->p.own_state.member_balance == 0 &&
          S.member.e->p.own_state.n_htlcs == 0);
    sim_free(&S);
    /* the open passed, the gate asked at the update says no: refused */
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    S.host.gate_answer = 0;
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_E_REFUSED);
    CHECK(S.host.e->p.n_upd == 0);
    S.host.gate_answer = 1;
    CHECK(sim_call_add(&S, &S.host, 50000, h, 700) == GZ_CHE_OK);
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

/* ---- SIM-CH-4 (S1 to S5): a crash at every action of the opening and of a
 * payment each way, fulfilled, on either side ---- */

/* The point of `nd`'s commitment n, from what it sent: its opening gave 0
 * and 1, its k-th revocation the point for k + 1. */
static int other_point(const sim_node_t *nd, uint64_t n, uint8_t pt[33])
{
    uint32_t i;
    uint64_t k = 0;
    for (i = 0; i < nd->n_sent; i++) {
        const gz_che_msg_t *m = &nd->sent[i];
        if ((m->type == GZ_CHE_MSG_OPEN || m->type == GZ_CHE_MSG_ACCEPT) && n < 2) {
            memcpy(pt, n == 0 ? m->point : m->point1, 33);
            return 1;
        }
        if (m->type == GZ_CHE_MSG_REVOKE && ++k + 1 == n) {
            memcpy(pt, m->point, 33);
            return 1;
        }
    }
    return 0;
}

static int has_s3(const sim_node_t *nd, uint64_t n)
{
    uint32_t i;
    for (i = 0; i < nd->n_saves; i++)
        if ((nd->saves[i].records & GZ_CHE_REC_S3) && nd->saves[i].s3_n == n) return 1;
    return 0;
}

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
        if (msg->type == GZ_CHE_MSG_COMMIT || msg->type == GZ_CHE_MSG_CREATED || msg->type == GZ_CHE_MSG_SIGNED) commits++;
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
    /* S3: every revocation journaled holds the secret of the other side's
     * commitment it names, so that commitment can be answered (CH-19, CH-23) */
    for (i = 0; i < nd->n_saves; i++) {
        const sim_save_t *sv = &nd->saves[i];
        uint8_t opt[33];
        if (!(sv->records & GZ_CHE_REC_S3)) continue;
        CHECK(other_point(nd->peer, sv->s3_n, opt));
        CHECK(gz_sg_ch_check_secret(nd->party->sg, opt, sv->s3_secret) == GZ_SG_OK);
    }
    /* S4 before update_fulfill_htlc; and at the release every earlier
     * commitment of the other side was revoked on record (CH-12) */
    for (i = 0; i < nd->n_sent; i++) {
        const gz_che_msg_t *msg = &nd->sent[i];
        uint32_t k;
        int found = 0;
        if (msg->type != GZ_CHE_MSG_FULFILL || !GZ_CH_RULE(GZ_CH_RULE_SAVE_FIRST)) continue;
        for (k = 0; k < nd->n_saves && !found; k++) {
            const sim_save_t *sv = &nd->saves[k];
            uint64_t r;
            if (!(sv->records & GZ_CHE_REC_S4) || sv->s4_id != msg->id) continue;
            found = 1;
            CHECK(sv->snap.other_revoked != GZ_CHE_NONE && sv->snap.other_revoked + 1 == sv->snap.other_n);
            for (r = 0; r <= sv->snap.other_revoked; r++) CHECK(has_s3(nd, r));
        }
        CHECK(found);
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
        CHECK(gz_sg_ch_sign_other(nd->party->sg, nd->party->h, &var, p->other_n, NULL, 0, vn, &sg) == GZ_SG_E_NUMBER);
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
    if (sim_sync(&S) || S.host.crashed || S.member.crashed) return 0;
    if (sim_call_fulfill(&S, &S.member, 0, pre) || S.member.crashed) return 0;
    if (sim_sync(&S) || S.host.crashed || S.member.crashed) return 0;
    hash_of(pre, hs, 4);
    if (sim_call_add(&S, &S.member, 10000, hs, 710) || S.member.crashed) return 0;
    if (sim_sync(&S) || S.host.crashed || S.member.crashed) return 0;
    if (sim_call_fulfill(&S, &S.host, 0, pre) || S.host.crashed) return 0;
    if (sim_sync(&S) || S.host.crashed || S.member.crashed) return 0;
    /* the cycle ran: the member holds 50,000 on both sides' latest */
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    return 1;
}

static void sim_ch_4(void)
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
            if (!nd->crashed) {
                /* The scenario ran past its last action, so no later k crashes either: the end of this side. Cut
                 * short instead (a call refused, a balance wrong), it is a failure, and going on would never end. */
                if (!finished) printf("sim_ch_4: side %d: the scenario neither finished nor crashed at action %ld\n", side, k);
                CHECK(finished);
                sim_free(&S);
                break;
            }
            CHECK(sim_restart(&S, nd));
            after_crash(nd);
            after_crash(nd->peer);
            points++;
            sim_free(&S);
        }
    }
    CHECK(points >= 30);
    if (GZ_CH_RULE(GZ_CH_RULE_SAVE_FIRST)) {
        CHECK(revoked_latest == 0);
    } else {
        /* the loss: a side restarted whose journaled latest commitment it had
         * already revoked; closing on it hands the other side its balance */
        CHECK(revoked_latest > 0);
    }
}

#if GZ_CH_RULE_OFF == 0
/* ---- CN-1b (solo-3): the factory's leaf form in the engine ----
 * The leaf form is the configuration's (the node's, read from the factory's
 * saved record 54), never the saved state's: a state saved before solo-3
 * holds whatever its padding held there. A form no factory has is refused. */
static void cn_1b_engine(void)
{
    gz_che_t *e = calloc(1, sizeof *e);
    gz_che_persist_t *saved = calloc(1, sizeof *saved);
    gz_che_config_t cfg;
    CHECK(e && saved);
    if (!e || !saved) return;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));   /* commitments 0 both ways, on a leaf-pair factory as before */
    CHECK(S.member.cfg.base.leaf_form == GZ_CH_LEAF_FORM_PAIR && sim_last(&S.member) != NULL);
    *saved = *sim_last(&S.member);
    CHECK(saved->own_n == 0 && saved->own_state.leaf_form == GZ_CH_LEAF_FORM_PAIR);
    cfg = S.member.cfg;
    cfg.base.leaf_form = 2;
    CHECK(gz_che_init(e, &cfg) == GZ_CHE_E_ARG);
    CHECK(gz_che_restore(e, &cfg, saved) == GZ_CHE_E_ARG);
    saved->own_state.leaf_form = saved->other_state.leaf_form = 0x5a;
    saved->prev_state.leaf_form = saved->held_state.leaf_form = 0x5a;
    cfg = S.member.cfg;
    CHECK(gz_che_restore(e, &cfg, saved) == GZ_CHE_OK);
    CHECK(e->p.own_state.leaf_form == GZ_CH_LEAF_FORM_PAIR && e->p.other_state.leaf_form == GZ_CH_LEAF_FORM_PAIR &&
          e->p.prev_state.leaf_form == GZ_CH_LEAF_FORM_PAIR && e->p.held_state.leaf_form == GZ_CH_LEAF_FORM_PAIR);
    CHECK(chw_spends(&S.w, &e->p.own_state, GZ_CH_SIDE_MEMBER, e->p.own_sig, CHW_FUNDING));   /* it can still close */
    cfg.base.leaf_form = GZ_CH_LEAF_FORM_SOLO;
    CHECK(gz_che_restore(e, &cfg, saved) == GZ_CHE_OK);
    CHECK(e->p.own_state.leaf_form == GZ_CH_LEAF_FORM_SOLO && e->p.other_state.leaf_form == GZ_CH_LEAF_FORM_SOLO &&
          e->p.prev_state.leaf_form == GZ_CH_LEAF_FORM_SOLO && e->p.held_state.leaf_form == GZ_CH_LEAF_FORM_SOLO);
    /* the commitment it would close on now has nSequence 1: another transaction, which that signature does not spend */
    CHECK(!chw_spends(&S.w, &e->p.own_state, GZ_CH_SIDE_MEMBER, e->p.own_sig, CHW_FUNDING));
    /* the engine configured solo on a channel the signer bound on a leaf pair: the signer, which derived the form
     * itself from its hold, refuses the next commitment (CN-1b) and signs nothing */
    {
        gz_ch_state_t st = S.member.cfg.base;
        gz_sg_ch_signed_t s;
        uint8_t vn[66];
        st.leaf_form = GZ_CH_LEAF_FORM_SOLO;
        CHECK(gz_sg_ch_point(S.w.member.sg, S.w.member.h, 1, st.pcp_member) == GZ_SG_OK);
        CHECK(gz_sg_ch_vnonce(S.w.member.sg, S.w.member.h, 1, vn) == GZ_SG_OK);
        CHECK(gz_sg_ch_sign_other(S.w.host.sg, S.w.host.h, &st, 1, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT);
    }
    sim_free(&S);
    free(e);
    free(saved);
}
#endif

#if GZ_CH_RULE_OFF == 0
/* ---- CE-1 at the restore (#354, rev354d-a H1, M3): D is what each state was signed under ----
 * A state saved in the layout before CE-1 had no D: its host HTLC-timeouts
 * were co-signed with nSequence 1, and its bytes where claim_delay now is
 * were padding. The restore marks every such state legacy and the host's
 * HTLC-timeout is rebuilt as it was signed; a state saved since keeps its
 * own D, never the configuration's, and a value no transaction has stops
 * the restore. */
static void ce1_restore(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_che_t *e = calloc(1, sizeof *e);
    gz_che_persist_t *saved = calloc(1, sizeof *saved);
    gz_che_config_t cfg;
    uint8_t pre[32], hs[32];
    uint32_t n = 0, j, timeouts = 0;
    CHECK(e && saved);
    if (!e || !saved) return;
    hash_of(pre, hs, 9);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);   /* a payment to the member, pending */
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_last(&S.host) != NULL);
    *saved = *sim_last(&S.host);
    CHECK(saved->own_n == 1 && saved->own_state.n_htlcs == 1 && saved->own_state.htlcs[0].offered_by_host);
    /* the layout before CE-1: what its padding held is never read, every state is legacy */
    saved->own_state.claim_delay = saved->other_state.claim_delay = 0xA5A5;
    saved->prev_state.claim_delay = saved->held_state.claim_delay = 0xA5A5;
    cfg = S.host.cfg;
    cfg.saved_pre_ce1 = 1;
    CHECK(gz_che_restore(e, &cfg, saved) == GZ_CHE_OK);   /* Kills ce1-restore-legacy */
    CHECK(e->p.own_state.claim_delay == GZ_CH_CLAIM_DELAY_LEGACY &&
          e->p.other_state.claim_delay == GZ_CH_CLAIM_DELAY_LEGACY &&
          e->p.prev_state.claim_delay == GZ_CH_CLAIM_DELAY_LEGACY &&
          e->p.held_state.claim_delay == GZ_CH_CLAIM_DELAY_LEGACY);
    /* the host's HTLC-timeout of that payment is the one signed before CE-1: nSequence 1, not the default D */
    CHECK(gz_ch_build_commitment(ctx, &e->p.own_state, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &e->p.own_state, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK && n == 1);
    for (j = 0; j < n; j++) {
        if (h[j].is_success) continue;
        timeouts++;
        CHECK(h[j].tx.in[0].sequence == GZ_CH_SEQ_HTLC);
    }
    CHECK(timeouts == 1);
    /* the claim ladder treats no legacy state as claim-safe (gz_ch_claim_delay refuses it) */
    CHECK(gz_ch_claim_delay(GZ_CH_CLAIM_DELAY_LEGACY) == 0);
    /* a state saved since CE-1 keeps its own D, never the configuration's */
    *saved = *sim_last(&S.host);
    saved->own_state.claim_delay = saved->other_state.claim_delay = 288;
    saved->prev_state.claim_delay = 0xA5A5;   /* a D too (42405) */
    saved->held_state.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;   /* a legacy state carried forward */
    cfg = S.host.cfg;
    CHECK(cfg.base.claim_delay == 144 && cfg.saved_pre_ce1 == 0);
    CHECK(gz_che_restore(e, &cfg, saved) == GZ_CHE_OK);   /* Kills ce1-restore-legacy-refused */
    CHECK(e->p.own_state.claim_delay == 288 && e->p.other_state.claim_delay == 288 &&
          e->p.prev_state.claim_delay == 0xA5A5 && e->p.held_state.claim_delay == GZ_CH_CLAIM_DELAY_LEGACY);
    n = 0;
    CHECK(gz_ch_build_commitment(ctx, &e->p.own_state, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &e->p.own_state, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK && n == 1);
    CHECK(h[0].is_success || h[0].tx.in[0].sequence == 288);
    /* a saved value no transaction has: refused, in any of the four states (fail closed) */
    {
        static const uint16_t bad[] = {2, 5, GZ_CH_CLAIM_DELAY_MIN - 1};
        gz_ch_state_t *which[4];
        which[0] = &saved->own_state;
        which[1] = &saved->other_state;
        which[2] = &saved->prev_state;
        which[3] = &saved->held_state;
        for (j = 0; j < 4 * (uint32_t)(sizeof bad / sizeof bad[0]); j++) {
            *saved = *sim_last(&S.host);
            which[j % 4]->claim_delay = bad[j / 4];
            CHECK(gz_che_restore(e, &cfg, saved) == GZ_CHE_E_ARG);   /* Kills ce1-restore-unchecked */
        }
    }
    sim_free(&S);
    free(e);
    free(saved);
}
#endif

#if GZ_CH_RULE_OFF == 0
/* ---- CE-1, the default D changed after a save (#354, rev354d-b M1) ----
 * A state is saved with the D it was signed under, never 0 ("the default"),
 * so a build whose default D differs (144 to 288, D-claim1-1) restores it
 * unchanged and rebuilds the very transactions that were signed. The engine
 * reads the default only through its configuration (gz_che_init resolves a
 * configured 0), so restoring under a configured 288 is a later build whose
 * default is 288. A saved 0 is refused. */
static int same_tx(const gz_ch_tx_t *a, const gz_ch_tx_t *b)
{
    static uint8_t x[65536], y[65536];
    size_t lx = 0, ly = 0;
    return gz_ch_tx_serialize(a, 0, x, sizeof x, &lx) == GZ_CH_OK &&
           gz_ch_tx_serialize(b, 0, y, sizeof y, &ly) == GZ_CH_OK && lx > 0 && lx == ly && memcmp(x, y, lx) == 0;
}

static void ce1_default_change(void)
{
    static gz_ch_commit_t c0, c1;
    static gz_ch_htlc_tx_t h0[GZ_CH_MAX_HTLC], h1[GZ_CH_MAX_HTLC];
    static gz_ch_state_t moved;
    gz_che_t *e = calloc(1, sizeof *e);
    gz_che_persist_t *hsv = calloc(1, sizeof *hsv), *msv = calloc(1, sizeof *msv), *bad = calloc(1, sizeof *bad);
    gz_che_config_t cfg;
    uint8_t pre[32], hs[32];
    uint32_t n0 = 0, n1 = 0, j, timeouts = 0;
    CHECK(e && hsv && msv && bad);
    if (!e || !hsv || !msv || !bad) return;
    hash_of(pre, hs, 10);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(S.host.cfg.base.claim_delay == 144 && S.member.cfg.base.claim_delay == 144);   /* named, as a factory's is */
    CHECK(S.host.e->cfg.base.claim_delay == 144);
    /* rev447a N-2: a factory's channel (the gate passed) that names no D is no channel; over no factory (the gate
     * not passed, nothing credited) 0 is the default, resolved once, at the init, into every state */
    cfg = S.host.cfg;
    cfg.base.claim_delay = 0;
    CHECK(cfg.gate_passed == 1 && gz_che_init(e, &cfg) == GZ_CHE_E_ARG);   /* Kills ce1-init-factory-zero */
    cfg.gate_passed = 0;
    CHECK(gz_che_init(e, &cfg) == GZ_CHE_OK && e->cfg.base.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);
    CHECK(e->p.own_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.other_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.prev_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.held_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);   /* Kills ce1-init-resolved */
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);   /* a payment to the member, pending */
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_last(&S.host) != NULL && sim_last(&S.member) != NULL);
    if (!sim_last(&S.host) || !sim_last(&S.member)) goto out;
    *hsv = *sim_last(&S.host);
    *msv = *sim_last(&S.member);
    CHECK(hsv->own_n == 1 && hsv->own_state.n_htlcs == 1 && hsv->own_state.htlcs[0].offered_by_host);
    CHECK(msv->other_n == 1 && msv->other_n_htlc == 1);
    /* every saved state holds the D it was signed under, never 0, the empty ones too */
    CHECK(hsv->own_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          hsv->other_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          hsv->prev_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          hsv->held_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);
    CHECK(msv->own_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          msv->other_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          msv->prev_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          msv->held_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);
    /* what was signed: the host's commitment 1 and its HTLC transactions, from the state as saved */
    CHECK(gz_ch_build_commitment(ctx, &hsv->own_state, GZ_CH_SIDE_HOST, &c0) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &hsv->own_state, &c0, h0, GZ_CH_MAX_HTLC, &n0) == GZ_CH_OK && n0 == 1);
    CHECK(memcmp(c0.txid, hsv->own_txid, 32) == 0);

    /* a D gz_ch_claim_delay refuses, the pre-CE-1 marker among them: no channel (CE-1; critic round of
     * #354, LT-05). Kills ce1-init-refused */
    cfg = S.host.cfg;
    cfg.base.claim_delay = GZ_CH_CLAIM_DELAY_MIN - 1;
    CHECK(gz_che_init(e, &cfg) == GZ_CHE_E_ARG);
    cfg.base.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
    CHECK(gz_che_init(e, &cfg) == GZ_CHE_E_ARG);

    /* the host, restored by a build whose default D is 288 */
    cfg = S.host.cfg;
    cfg.base.claim_delay = 288;
    CHECK(gz_che_restore(e, &cfg, hsv) == GZ_CHE_OK);   /* Kills ce1-init-empty */
    CHECK(e->cfg.base.claim_delay == 288);   /* states built from now on take the new D */
    CHECK(e->p.own_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.other_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.prev_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.held_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);
    CHECK(gz_ch_build_commitment(ctx, &e->p.own_state, GZ_CH_SIDE_HOST, &c1) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &e->p.own_state, &c1, h1, GZ_CH_MAX_HTLC, &n1) == GZ_CH_OK && n1 == n0);
    CHECK(same_tx(&c1.tx, &c0.tx) && memcmp(c1.txid, hsv->own_txid, 32) == 0);
    for (j = 0; j < n1 && j < n0; j++) {
        CHECK(same_tx(&h1[j].tx, &h0[j].tx) && memcmp(h1[j].txid, h0[j].txid, 32) == 0);
        if (h1[j].is_success) continue;
        timeouts++;
        CHECK(h1[j].tx.in[0].sequence == GZ_CH_CLAIM_DELAY_DEFAULT);
    }
    CHECK(timeouts == 1);
    /* the member's own signatures on them still verify: these are the transactions it signed */
    CHECK(hsv->own_n_htlc == n1 && gz_ch_check_htlc_sigs(ctx, &c1, h1, n1, (const uint8_t(*)[64])hsv->own_htlc_sig,
                                                          hsv->own_n_htlc) == GZ_CH_OK);
    /* and they would not at the new D: re-timing a saved state builds transactions nobody signed */
    moved = e->p.own_state;
    moved.claim_delay = 288;
    n1 = 0;
    CHECK(gz_ch_build_commitment(ctx, &moved, GZ_CH_SIDE_HOST, &c1) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &moved, &c1, h1, GZ_CH_MAX_HTLC, &n1) == GZ_CH_OK && n1 == 1);
    CHECK(gz_ch_check_htlc_sigs(ctx, &c1, h1, n1, (const uint8_t(*)[64])hsv->own_htlc_sig, hsv->own_n_htlc) !=
          GZ_CH_OK);

    /* the member, restored by that build: the host's commitment and timeouts it signed, rebuilt the same
     * (its penalties are built from these states, prev_state included) */
    cfg = S.member.cfg;
    cfg.base.claim_delay = 288;
    CHECK(gz_che_restore(e, &cfg, msv) == GZ_CHE_OK);
    CHECK(e->p.other_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT &&
          e->p.prev_state.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);
    n1 = 0;
    CHECK(gz_ch_build_commitment(ctx, &e->p.other_state, GZ_CH_SIDE_HOST, &c1) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &e->p.other_state, &c1, h1, GZ_CH_MAX_HTLC, &n1) == GZ_CH_OK &&
          n1 == msv->other_n_htlc);
    CHECK(memcmp(c1.txid, msv->other_txid, 32) == 0 && same_tx(&c1.tx, &c0.tx));
    for (j = 0; j < n1 && j < n0; j++)
        CHECK(memcmp(h1[j].txid, msv->other_htlc_txid[j], 32) == 0 && same_tx(&h1[j].tx, &h0[j].tx));

    /* a saved 0 ("the default") in a record of this layout: refused in any of the four states, both roles */
    for (j = 0; j < 8; j++) {
        gz_ch_state_t *which[4];
        *bad = j < 4 ? *hsv : *msv;
        which[0] = &bad->own_state;
        which[1] = &bad->other_state;
        which[2] = &bad->prev_state;
        which[3] = &bad->held_state;
        which[j % 4]->claim_delay = 0;
        cfg = j < 4 ? S.host.cfg : S.member.cfg;
        CHECK(gz_che_restore(e, &cfg, bad) == GZ_CHE_E_ARG);   /* Kills ce1-restore-zero */
    }
out:
    sim_free(&S);
    free(e);
    free(hsv);
    free(msv);
    free(bad);
}
#endif

#if GZ_CH_RULE_OFF == 0
/* ---- 9.3 steps 3 to 5 and the removal ---- */
static void payment_full(void)
{
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, 5);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    /* both latest commitments hold it, both earlier ones revoked */
    CHECK(S.member.e->p.own_n == 1 && S.host.e->p.own_n == 1 && S.member.e->p.other_revoked == 0 &&
          S.host.e->p.other_revoked == 0);
    CHECK(gz_che_irrevocable(S.member.e, GZ_CH_SIDE_HOST, 0) && gz_che_irrevocable(S.host.e, GZ_CH_SIDE_HOST, 0));
    CHECK(memcmp(S.member.e->p.other_txid, S.host.e->p.own_txid, 32) == 0);
    /* 5. the release, S4 first, then the removal round */
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(S.out.n == 2 && S.out.act[0].kind == GZ_CHE_ACT_SAVE && (S.out.act[0].records & GZ_CHE_REC_S4) &&
          S.out.act[1].msg.type == GZ_CHE_MSG_FULFILL);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && S.host.e->p.own_state.n_htlcs == 0);
    CHECK(S.member.e->p.n_upd == 0 && S.host.e->p.n_upd == 0);   /* settled and pruned */
    CHECK(can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}

/* ---- SIM-CH-1: payments both ways, many rounds ---- */
static void sim_ch_1(void)
{
    uint64_t expect = 0, amounts[6] = {120000, 2219, 45000, 2220, 7777, 300000};
    uint8_t pre[8][32], hs[8][32];
    int round, k, pairs_ok = 1, formula_ok = 1;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    for (round = 0; round < 12; round++) {
        int to_member = round % 3 != 2 || expect < 50000;
        sim_node_t *payer = to_member ? &S.host : &S.member, *payee = to_member ? &S.member : &S.host;
        int n = 1 + round % 3;   /* 1 to 3 payments at once */
        uint64_t sum = 0;
        uint64_t first = payer->e->p.next_id;
        for (k = 0; k < n; k++) {
            uint64_t a = amounts[(round + k) % 6];
            if (!to_member && a > expect / 4) a = expect / 4 > 0 ? expect / 4 : 1;
            hash_of(pre[k], hs[k], 16 * round + k);
            CHECK(sim_call_add(&S, payer, a, hs[k], 800 + (uint32_t)round) == GZ_CHE_OK);
            sum += a;
        }
        CHECK(sim_sync(&S) == 0);
        /* every commitment pair verifies; each side's latest is the one the
         * other signed; the host's output is 4.5's */
        pairs_ok &= can_close(&S.member) && can_close(&S.host) &&
                    memcmp(S.member.e->p.other_txid, S.host.e->p.own_txid, 32) == 0 &&
                    memcmp(S.host.e->p.other_txid, S.member.e->p.own_txid, 32) == 0;
        formula_ok &= host_main(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) ==
                          host_main_by_formula(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) &&
                      host_main(&S.host.e->p.own_state, GZ_CH_SIDE_HOST) ==
                          host_main_by_formula(&S.host.e->p.own_state, GZ_CH_SIDE_HOST);
        for (k = 0; k < n; k++) CHECK(sim_call_fulfill(&S, payee, first + (uint64_t)k, pre[k]) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        expect = to_member ? expect + sum : expect - sum;
        CHECK(S.member.e->p.own_state.member_balance == expect && S.host.e->p.own_state.member_balance == expect);
        pairs_ok &= can_close(&S.member) && can_close(&S.host);
        formula_ok &= host_main(&S.host.e->p.own_state, GZ_CH_SIDE_HOST) ==
                      host_main_by_formula(&S.host.e->p.own_state, GZ_CH_SIDE_HOST);
    }
    CHECK(pairs_ok && formula_ok);
    CHECK(S.member.e->p.own_n >= 24 && S.host.e->p.own_n >= 24);
    CHECK(gz_che_member_balance(S.member.e) == expect && expect > 0);
    sim_free(&S);
}
#endif

/* ---- SIM-CH-25: early release (rule 12, RELEASE) ---- */
static void sim_ch_25(void)
{
    uint8_t pre[32], hs[32];
    gz_che_msg_t cs;
    uint32_t i;
    int released;
    /* 9,000: within UNPROTECTED_MAX, so L9 (rule 19, COPY_WAIT) does not
     * hold the release and rule 12 alone stands between */
    hash_of(pre, hs, 9);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(gz_che_unprotected_max(S.member.e) >= 9000);
    CHECK(sim_call_add(&S, &S.host, 9000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* step 2 */
    /* (a) the member's code is driven to release now, before the host's
     * revocation of its 0 */
    released = sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK;
    if (GZ_CH_RULE(GZ_CH_RULE_RELEASE)) {
        CHECK(!released);
        for (i = 0; i < S.member.n_saves; i++) CHECK(!(S.member.saves[i].records & GZ_CHE_REC_S4));
        for (i = 0; i < S.member.n_sent; i++) CHECK(S.member.sent[i].type != GZ_CHE_MSG_FULFILL);
        /* the host's latest valid commitment is its 0: closing on it leaves
         * the member's balance unchanged (0), and the host never had the secret */
        CHECK(S.host.e->p.own_n == 0 && S.host.e->p.own_state.member_balance == 0 &&
              S.host.e->p.own_state.n_htlcs == 0);
    } else {
        /* the loss: the secret is out; the host closes on its 0, which lacks
         * the payment, and claims 9,000 upstream with the secret */
        CHECK(released);
        CHECK(S.member.n_sent > 0 && S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_FULFILL &&
              memcmp(S.member.sent[S.member.n_sent - 1].preimage, pre, 32) == 0);
        CHECK(S.host.e->p.own_n == 0 && S.host.e->p.own_state.member_balance == 0 &&
              S.host.e->p.own_state.n_htlcs == 0);
        sim_free(&S);
        return;
    }
    /* (b) a host commitment 1 without the payment cannot be completed with
     * the member's signature: the member built 1 with it */
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* the member's revocation of 0 */
    cs = S.host.in.m[S.host.in.head % SIM_QUEUE];
    CHECK(cs.type == GZ_CHE_MSG_COMMIT);
    {
        gz_ch_state_t lacking = S.member.e->p.other_state;
        uint8_t sig[64], txid[32];
        CHECK(S.member.e->p.other_state.n_htlcs == 1);
        lacking.n_htlcs = 0;
        memset(lacking.htlcs, 0, sizeof lacking.htlcs);
        CHECK(gz_sg_ch_complete(S.w.host.sg, S.w.host.h, &lacking, 1, NULL, 0, cs.psig, sig, txid) == GZ_SG_E_PSIG);
    }
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* the host completes its 1, with the payment */
    CHECK(S.host.e->p.own_n == 1 && S.host.e->p.own_state.n_htlcs == 1);
    /* still no release until the host's revocation of 0 is on record */
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_REFUSED);
    /* (c) after step 4: released; the host's latest commitment holds the
     * member's 9,000 output, claimable with the secret by the member's key */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the host's revocation of 0: S3 */
    CHECK(has_s3(&S.member, 0));
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    {
        static gz_ch_commit_t c;
        uint8_t key[33], h[32];
        uint32_t o, found = 0;
        const gz_ch_state_t *hst = &S.host.e->p.own_state;
        CHECK(gz_ch_build_commitment(ctx, hst, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        for (o = 0; o < c.tx.n_out; o++)
            if (c.kind[o] == GZ_CH_OUT_HTLC && c.tx.out[o].value == 9000 + 330) found++;
        CHECK(found == 1);
        CHECK(gz_ch_derive_pubkey(ctx, S.w.member.bp.htlc, hst->pcp_host, key) == GZ_CH_OK &&
              memcmp(key, c.remote_htlc, 33) == 0);   /* the success path's key is the member's */
        gz_ch_sha256(pre, 32, h);
        CHECK(memcmp(h, hst->htlcs[0].payment_hash, 32) == 0 && hst->htlcs[0].offered_by_host);
        /* and the host's revoked 0 can be answered: its secret is on record */
        CHECK(other_point(&S.host, 0, key));
        for (o = 0; o < S.member.n_saves; o++)
            if ((S.member.saves[o].records & GZ_CHE_REC_S3) && S.member.saves[o].s3_n == 0)
                CHECK(gz_sg_ch_check_secret(S.w.member.sg, key, S.member.saves[o].s3_secret) == GZ_SG_OK);
    }
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    open_both();
    open_order();
    gate();
    payment_round();
    payment_full();
    sim_ch_1();
    sim_ch_4();
    sim_ch_25();
    cn_1b_engine();
    ce1_restore();
    ce1_default_change();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_SAVE_FIRST: sim_ch_4(); break;
    case GZ_CH_RULE_RELEASE: sim_ch_25(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

/* Reconnection and retransmission (spec/channel.md 12.1, 12.2; SL2-B4c) in
 * the two-party simulator (sim_channel.h): a connection dropped at every
 * point of a payment each way, then channel_reestablish and BOLT 2's
 * retransmission; SIM-CH-7 (c), a reconnection while a commitment is
 * pending; SIM-CH-16, the host behind and the member behind. Built on
 * tentative owner decisions (2026-12-07).
 *
 * A released secret is final across a reconnection (rev2nd197 H-1).
 *
 * A refusal (7.4) of an update resent after a reconnection, with or without
 * a restart: the host signs the member's commitment again under the nonce
 * of the member's channel_reestablish, and the channel goes on (rev285b).
 *
 * Built again as test_channel_reconnect_offN with rule N off (15 BEHIND:
 * SIM-CH-16's member-behind case; 24 RELEASED: the released fulfil), where
 * it runs that scenario and asserts the loss.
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

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x7c;
    gz_ch_sha256(pre, 32, h);
}

static inline int can_close(const sim_node_t *nd)
{
    const gz_che_persist_t *p = sim_last(nd);
    if (!p || p->own_n == GZ_CHE_NONE) return 1;
    return chw_spends(&S.w, &p->own_state, (gz_ch_side_t)p->role, p->own_sig, CHW_FUNDING);
}

/* Both sides agree: each one's latest is the commitment the other signed,
 * and the balances match. */
static inline int agree(void)
{
    return memcmp(S.member.e->p.other_txid, S.host.e->p.own_txid, 32) == 0 &&
           memcmp(S.host.e->p.other_txid, S.member.e->p.own_txid, 32) == 0 &&
           S.member.e->p.own_state.member_balance == S.host.e->p.own_state.member_balance &&
           S.member.e->p.own_n == S.host.e->p.other_n && S.host.e->p.own_n == S.member.e->p.other_n;
}

#if GZ_CH_RULE_OFF == 0 /* the helpers below are used only by the checks inside this block */
/* Deliver up to `k` messages, alternating sides, as the protocol would. */
static inline int step(int k)
{
    int i, moved = 0;
    for (i = 0; i < k; i++) {
        int r = -1;
        if (S.member.in.head != S.member.in.tail) r = sim_deliver(&S, &S.member);
        else if (S.host.in.head != S.host.in.tail) r = sim_deliver(&S, &S.host);
        else if (gz_che_pending(S.host.e) && !S.host.e->p.waiting_revoke && S.host.e->p.have_vnonce)
            r = sim_call_commit(&S, &S.host);
        else if (gz_che_pending(S.member.e) && !S.member.e->p.waiting_revoke && S.member.e->p.have_vnonce)
            r = sim_call_commit(&S, &S.member);
        if (r < 0) break;
        if (r > 0) return -r;
        moved++;
    }
    return moved;
}

/* ---- 12.1: the connection dropped at every point of a payment cycle ---- */
static void drop_anywhere(void)
{
    int k, points = 0;
    for (k = 0; k < 40; k++) {
        uint8_t pre[32], hs[32], pre2[32], hs2[32];
        int moved;
        hash_of(pre, hs, 1);
        hash_of(pre2, hs2, 2);
        CHECK(sim_init(&S, ctx, 1, 1));
        CHECK(sim_open(&S));
        CHECK(sim_call_add(&S, &S.host, 70000, hs, 700) == GZ_CHE_OK);
        moved = step(k);
        CHECK(moved >= 0);
        if (moved < k) {   /* the cycle ended before the drop: every point is covered */
            sim_free(&S);
            break;
        }
        points++;
        CHECK(sim_reconnect(&S) == 0);
        CHECK(sim_sync(&S) == 0);
        CHECK(!S.host.e->p.failed && !S.member.e->p.failed && !S.member.e->p.stopped);
        CHECK(agree());
        /* the payment may have been forgotten (an add no signature covered):
         * the host offers it again; then the member is paid */
        if (S.member.e->p.own_state.n_htlcs == 0) {
            CHECK(sim_call_add(&S, &S.host, 70000, hs, 700) == GZ_CHE_OK);
            CHECK(sim_sync(&S) == 0);
        }
        CHECK(sim_call_fulfill(&S, &S.member, S.host.e->p.next_id - 1, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 70000 && agree());
        /* and a payment back, with a drop in its middle */
        CHECK(sim_call_add(&S, &S.member, 20000, hs2, 710) == GZ_CHE_OK);
        CHECK(step(k % 7) >= 0);
        CHECK(sim_reconnect(&S) == 0);
        CHECK(sim_sync(&S) == 0);
        if (S.host.e->p.own_state.n_htlcs == 0 && S.member.e->p.own_state.member_balance == 70000) {
            CHECK(sim_call_add(&S, &S.member, 20000, hs2, 710) == GZ_CHE_OK);
            CHECK(sim_sync(&S) == 0);
        }
        CHECK(sim_call_fulfill(&S, &S.host, S.member.e->p.next_id - 1, pre2) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 50000 && agree());
        CHECK(can_close(&S.member) && can_close(&S.host));
        sim_free(&S);
    }
    CHECK(points >= 5 && k < 40);   /* every point of the cycle, to its end */
}

/* ---- SIM-CH-7 (c): a reconnection without a restart while the member's
 * commitment n is pending ---- */
static void sim_ch_7c(void)
{
    uint8_t pre[32], hs[32], old_vn[66], sig[64], txid[32];
    gz_che_msg_t lost;
    gz_ch_state_t st;
    uint64_t n;
    uint32_t i;
    hash_of(pre, hs, 7);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    n = S.member.e->p.own_n + 1;
    /* the verification nonce the member sent for n (its READY) */
    for (i = 0; i < S.member.n_sent; i++)
        if (S.member.sent[i].type == GZ_CHE_MSG_READY) memcpy(old_vn, S.member.sent[i].vnonce, 66);
    CHECK(sim_call_add(&S, &S.host, 40000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    lost = S.host.sent[S.host.n_sent - 1];
    st = S.host.e->p.other_state;
    CHECK(lost.type == GZ_CHE_MSG_COMMIT);
    CHECK(sim_reconnect_send(&S) == 0);   /* both channel_reestablish out, the queues dropped first */
    /* a new verification nonce for n; the old secret nonce is gone: the lost
     * signature completes nothing */
    CHECK(S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_REESTABLISH &&
          memcmp(S.member.sent[S.member.n_sent - 1].vnonce, old_vn, 66) != 0);
    CHECK(gz_sg_ch_complete(S.w.member.sg, S.w.member.h, &st, n, lost.psig, sig, txid) == GZ_SG_E_PSIG);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_n == n && S.member.e->p.own_state.n_htlcs == 1 && agree());
    CHECK(can_close(&S.member));
    sim_free(&S);
}

/* ---- the member's revoke_and_ack and commitment_signed both lost: resent
 * in BOLT 2's order ---- */
static void resend_order(void)
{
    uint8_t pre[32], hs[32];
    uint32_t first;
    hash_of(pre, hs, 8);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 40000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(S.member.e->p.waiting_revoke);   /* it sent revoke_and_ack, then commitment_signed */
    first = S.member.n_sent;
    CHECK(sim_reconnect_send(&S) == 0);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the host's channel_reestablish */
    /* resent: revoke_and_ack first, then commitment_signed for the same txid */
    CHECK(S.member.n_sent >= first + 3 && S.member.sent[first].type == GZ_CHE_MSG_REESTABLISH &&
          S.member.sent[first + 1].type == GZ_CHE_MSG_REVOKE && S.member.sent[first + 2].type == GZ_CHE_MSG_COMMIT);
    CHECK(sim_sync(&S) == 0);
    CHECK(agree() && S.host.e->p.own_state.n_htlcs == 1 && S.host.e->p.other_revoked == S.member.e->p.own_n - 1);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 40000 && agree());
    sim_free(&S);
}

/* ---- SIM-CH-16, the host behind: the member stops with its record ready ---- */
static void host_behind(void)
{
    uint8_t pre[32], hs[32];
    uint32_t keep, i;
    uint64_t host_latest, s3 = 0;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    hash_of(pre, hs, 11);
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    keep = S.host.n_saves;   /* the host's journal as of here */
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    hash_of(pre, hs, 12);
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    /* the host comes back from the older journal */
    CHECK(sim_rollback(&S, &S.host, keep));
    host_latest = S.host.e->p.own_n;
    CHECK(host_latest <= S.member.e->p.other_revoked);   /* a commitment the member holds the secret of */
    CHECK(sim_reconnect(&S) == 0);
    CHECK(S.member.e->p.stopped && !S.member.e->p.behind && gz_che_may_close(S.member.e));
    CHECK(S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_CLOSE);
    /* the member's record answers the host's commitment: its secret is saved */
    for (i = 0; i < S.member.n_saves; i++)
        if ((S.member.saves[i].records & GZ_CHE_REC_S3) && S.member.saves[i].s3_n == host_latest) s3++;
    CHECK(s3 == 1);
    CHECK(can_close(&S.member));
    /* and nothing more is signed */
    CHECK(sim_call_add(&S, &S.member, 1000, hs, 700) == GZ_CHE_E_STATE);
    sim_free(&S);
}
#endif

/* ---- SIM-CH-16, the member behind (rule 15, BEHIND) ---- */
static void member_behind(void)
{
    uint8_t pre[32], hs[32];
    uint32_t keep, i;
    uint64_t latest;
    int revoked = 0;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    hash_of(pre, hs, 13);
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    keep = S.member.n_saves;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    /* the member's journal rolled back (no restore): it holds a commitment
     * it has since revoked */
    CHECK(sim_rollback(&S, &S.member, keep));
    latest = S.member.e->p.own_n;
    for (i = 0; i < S.host.n_saves; i++) {
        uint8_t pt[33];
        if (!(S.host.saves[i].records & GZ_CHE_REC_S3) || S.host.saves[i].s3_n != latest) continue;
        CHECK(gz_sg_ch_point(S.w.member.sg, S.w.member.h, latest, pt) == GZ_SG_OK);
        revoked = gz_sg_ch_check_secret(S.w.member.sg, pt, S.host.saves[i].s3_secret) == GZ_SG_OK;
    }
    CHECK(revoked);   /* the host holds its secret: broadcasting it would lose the member's balance */
    (void)sim_reconnect(&S);   /* the member stops, or (rule off) goes on */
    if (GZ_CH_RULE(GZ_CH_RULE_BEHIND)) {
        CHECK(S.member.e->p.stopped && S.member.e->p.behind && !gz_che_may_close(S.member.e));
        CHECK(S.member.sent[S.member.n_sent - 1].type == GZ_CHE_MSG_CLOSE);
        /* it completes nothing more */
        CHECK(S.member.e->p.own_n == latest);
    } else {
        /* the loss: the member would broadcast its revoked commitment */
        CHECK(gz_che_may_close(S.member.e) && S.member.e->p.own_n == latest);
    }
    sim_free(&S);
}

/* ---- rev2nd197 H-1: a released secret is final (rule 24, RELEASED) ----
 * The host offers at the least expiry L8 allows, takes the member's
 * update_fulfill_htlc, drops the connection before signing, waits a block
 * and reconnects. The member's fulfil is kept and sent again: the payment
 * is credited, never failed back. Off: the fulfil is forgotten, the retry
 * fails L8, the engine says to fail it back and lets the member do it, and
 * the host keeps the preimage and the money. */
static void released_kept(void)
{
    uint8_t pre[32], hs[32];
    uint64_t id;
    gz_che_env_t env;
    int r, host_has_preimage = 0;
    uint32_t i, sent;
    hash_of(pre, hs, 40);
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.cfg.min_expiry_delta = 40;
    S.member.cfg.host_stop_credit = 10000;
    S.member.e->cfg = S.member.cfg;
    memset(&env, 0, sizeof env);
    env.tip = 600;
    env.pkg_ok = 1;
    env.copy_any = 1;
    env.copy_through = GZ_CHE_NONE;
    gz_che_set_env(S.member.e, &env);
    CHECK(sim_open(&S));
    id = S.host.e->p.next_id;
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 640) == GZ_CHE_OK);   /* tip + delta */
    CHECK(sim_sync(&S) == 0);
    CHECK(gz_che_irrevocable(S.member.e, GZ_CH_SIDE_HOST, id));
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_RELEASED)) CHECK(gz_che_released(S.member.e, id));
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* the host holds the preimage */
    for (i = 0; i < S.host.e->p.n_upd; i++)
        if (S.host.e->p.upd[i].kind == GZ_CHE_FULFILL && memcmp(S.host.e->p.upd[i].preimage, pre, 32) == 0)
            host_has_preimage = 1;
    CHECK(host_has_preimage);
    /* one block; the host reconnects (nothing in flight survives) */
    S.member.e->env.tip = 601;
    S.host.in.head = S.host.in.tail;
    S.member.in.head = S.member.in.tail;
    sent = S.member.n_sent;
    CHECK(sim_reconnect(&S) == 0);
    CHECK(sim_sync(&S) == 0);
    if (!GZ_CH_RULE(GZ_CH_RULE_RELEASED)) {
        /* the loss */
        r = sim_call_fulfill(&S, &S.member, id, pre);
        CHECK(r == GZ_CHE_E_REFUSED && gz_che_must_fail_back(S.member.e, id));
        CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 0 && S.member.e->p.own_state.n_htlcs == 0);
        sim_free(&S);
        return;
    }
    /* the fulfil went again after channel_reestablish, by itself */
    {
        int again = 0;
        for (i = sent; i < S.member.n_sent; i++)
            again += S.member.sent[i].type == GZ_CHE_MSG_FULFILL && S.member.sent[i].id == id &&
                     memcmp(S.member.sent[i].preimage, pre, 32) == 0;
        CHECK(again == 1);
    }
    CHECK(!gz_che_must_fail_back(S.member.e, id));
    CHECK(gz_che_fail(S.member.e, id, &S.out) != GZ_CHE_OK);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && S.host.e->p.own_state.n_htlcs == 0);
    CHECK(agree() && can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}

#if GZ_CH_RULE_OFF == 0
/* rev2nd197 L-5: a side that cannot produce its own secret for the
 * revocation the other side holds fails the channel instead of skipping
 * the check. */
static void own_secret_missing(void)
{
    uint8_t pre[32], hs[32];
    uint64_t n;
    uint32_t i;
    hash_of(pre, hs, 42);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.host.e->p.own_n;
    CHECK(n > 0);
    for (i = 0; i < sizeof S.host.e->p.my_pt / sizeof S.host.e->p.my_pt[0]; i++)
        if (S.host.e->p.my_pt[i].used && S.host.e->p.my_pt[i].n == n - 1)
            memset(&S.host.e->p.my_pt[i], 0, sizeof S.host.e->p.my_pt[i]);
    CHECK(sim_reconnect(&S) != 0 || S.host.e->p.failed);
    CHECK(S.host.e->p.failed);
    sim_free(&S);
}

/* Released, then the channel fails before the fulfil is committed: the
 * payment stays released (claimed on chain by go_on_chain_by, 13.3), never
 * failed back. */
static void released_then_failed(void)
{
    uint8_t pre[32], hs[32];
    uint64_t id;
    gz_che_msg_t bad;
    hash_of(pre, hs, 41);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    id = S.host.e->p.next_id;
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    memset(&bad, 0, sizeof bad);
    bad.type = GZ_CHE_MSG_COMMIT;   /* a commitment_signed that does not verify */
    CHECK(gz_che_recv(S.member.e, &bad, &S.out) == GZ_CHE_E_FAILED && S.member.e->p.failed);
    CHECK(gz_che_released(S.member.e, id) && !gz_che_must_fail_back(S.member.e, id));
    CHECK(gz_che_fail(S.member.e, id, &S.out) != GZ_CHE_OK);
    sim_free(&S);
}

/* ---- 12.1 with 7.4 (rev285b): the host's update_add_htlc and its
 * commitment_signed for the member's n are lost; a reconnection (`who`: 0
 * none restarts, 1 the member, 2 the host). The host resends both, signed
 * under the verification nonce of the member's channel_reestablish; the
 * member refuses the add (L4) and ignores that commitment_signed (CN-8: no
 * nonce used). The host rolls back and signs n again: under the same
 * channel_reestablish nonce, the only one the member holds since the
 * reconnection (CN-9). Before the fix it signed under the member's nonce
 * from before the reconnection, which the member no longer holds: the
 * commitment did not verify and the member failed its channel. ---- */
static void refused_after_resend(int who)
{
    uint8_t pre[32], hs[32], pre2[32], hs2[32], pre3[32], hs3[32], refused_txid[32], sig[64], txid[32];
    gz_che_msg_t lost;
    gz_ch_state_t variant;
    const gz_che_msg_t *resent = NULL, *second = NULL;
    uint64_t n, id2;
    uint32_t i, first_h, first_m, refusals = 0, s2_for_n = 0;
    hash_of(pre, hs, 50);
    hash_of(pre2, hs2, 51);
    hash_of(pre3, hs3, 52);
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;   /* L4 */
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.member.e->p.own_n + 1;
    id2 = S.host.e->p.next_id;
    CHECK(sim_call_add(&S, &S.host, 20000, hs2, 700) == GZ_CHE_OK);   /* 70,000 in flight: L4 refuses it */
    CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);    /* 55,000: taken */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    lost = S.host.sent[S.host.n_sent - 1];
    variant = S.host.e->p.other_state;
    memcpy(refused_txid, S.host.e->p.other_txid, 32);
    CHECK(lost.type == GZ_CHE_MSG_COMMIT && lost.n_htlc == 3 && S.host.e->p.other_n == n);
    if (who == 1) CHECK(sim_restart(&S, &S.member));
    if (who == 2) CHECK(sim_restart(&S, &S.host));
    first_h = S.host.n_sent;
    first_m = S.member.n_sent;
    CHECK(sim_reconnect_send(&S) == 0);   /* the add and commitment_signed dropped with the queues */
    CHECK(sim_sync(&S) == 0);
    /* the channel stays open on both sides, n completed without the refused payment */
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && !S.host.e->p.stopped && !S.member.e->p.stopped);
    for (i = first_m; i < S.member.n_sent; i++)
        refusals += S.member.sent[i].type == GZ_CHE_MSG_REFUSED && S.member.sent[i].id == id2 &&
                    S.member.sent[i].amount == GZ_CHE_WHY_IN_FLIGHT;
    CHECK(refusals == 1);
    CHECK(S.member.e->p.own_n == n && S.member.e->p.own_state.n_htlcs == 2 &&
          S.member.e->p.own_state.htlcs[0].amount == 5000 && S.member.e->p.own_state.htlcs[1].amount == 50000 &&
          memcmp(S.member.e->p.own_txid, refused_txid, 32) != 0);
    CHECK(agree());
    /* the host's two signatures for n after the reconnection: the resent one
     * (the refused version, CN-13's same txid) and the new one without it,
     * each under its own signing nonce */
    for (i = first_h; i < S.host.n_sent; i++) {
        if (S.host.sent[i].type != GZ_CHE_MSG_COMMIT) continue;
        if (!resent) resent = &S.host.sent[i];
        else if (!second) second = &S.host.sent[i];
        else CHECK(0);
    }
    CHECK(resent && second);
    if (!resent || !second) {
        sim_free(&S);
        return;
    }
    CHECK(resent->n_htlc == 3 && second->n_htlc == 2);
    CHECK(memcmp(resent->psig + 32, second->psig + 32, 66) != 0 && memcmp(resent->psig + 32, lost.psig + 32, 66) != 0);
    /* CN-8: the member completed n once; its secret nonce is gone: neither
     * the refused version nor the lost signature completes now */
    for (i = 0; i < S.member.n_saves; i++)
        if ((S.member.saves[i].records & GZ_CHE_REC_S2) && S.member.saves[i].snap.own_n == n) s2_for_n++;
    CHECK(s2_for_n == 1);
    CHECK(gz_sg_ch_complete(S.w.member.sg, S.w.member.h, &variant, n, resent->psig, sig, txid) != GZ_SG_OK);
    CHECK(gz_sg_ch_complete(S.w.member.sg, S.w.member.h, &variant, n, lost.psig, sig, txid) != GZ_SG_OK);
    CHECK(can_close(&S.member) && can_close(&S.host));
    /* qr197 H1: the host holds the refused payment until n is revoked; the
     * channel goes on and the member is paid the 50,000 and the 5,000 */
    CHECK(gz_che_held(S.host.e, id2));
    CHECK(sim_call_fulfill(&S, &S.member, id2 - 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);   /* committed first: the 50,000 released, then L7's budget has room */
    CHECK(sim_call_fulfill(&S, &S.member, id2 + 1, pre3) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000 && S.host.e->p.own_state.member_balance == 55000 && agree());
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && !gz_che_held(S.host.e, id2));
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}

/* Refused host adds the member still keeps in its log. */
static uint32_t kept_refused(const sim_node_t *nd)
{
    uint32_t i, c = 0;
    for (i = 0; i < nd->e->p.n_upd; i++)
        c += nd->e->p.upd[i].kind == GZ_CHE_ADD && nd->e->p.upd[i].from == GZ_CH_SIDE_HOST && nd->e->p.upd[i].refused;
    return c;
}

/* update_refused messages for `id` the member sent from index `from` on. */
static uint32_t refusals_of(uint32_t from, uint64_t id)
{
    uint32_t i, c = 0;
    for (i = from; i < S.member.n_sent; i++)
        c += S.member.sent[i].type == GZ_CHE_MSG_REFUSED && S.member.sent[i].id == id &&
             S.member.sent[i].amount == GZ_CHE_WHY_IN_FLIGHT;
    return c;
}

/* ---- 7.4 with 12.1 (rev287a M-1): the member's update_refused is lost
 * with the connection (`mode`: 0 as is, 1 the host restarts, 2 the member
 * restarts, 3 lost twice, the second time with the member's answers to the
 * host's resend, 4 the refused add offered after the taken one, so the
 * member forgets the taken one and expects the refused id next, 5 as 4 with
 * the member's limit raised meanwhile: a refused id stays refused). The host, never told, resends the add with the same id
 * and its commitment_signed; the member refuses it again, and sends its
 * refusal again after channel_reestablish, instead of failing the channel
 * on an id it had counted as used. The host rolls back once, a refusal it
 * already acted on changes nothing, and n is signed again under the
 * member's channel_reestablish nonce and completed once. ---- */
static void refusal_lost(int mode)
{
    uint8_t pre[32], hs[32], pre2[32], hs2[32], pre3[32], hs3[32], refused_txid[32], sig[64], txid[32];
    gz_che_msg_t lost;
    gz_ch_state_t variant;
    uint64_t n, id2, id5;
    uint32_t i, j, first_h, first_m, s2_for_n = 0;
    hash_of(pre, hs, 60);
    hash_of(pre2, hs2, 61);
    hash_of(pre3, hs3, 62);
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;   /* L4 */
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.member.e->p.own_n + 1;
    first_h = S.host.n_sent;
    if (mode >= 4) {
        id5 = S.host.e->p.next_id;
        id2 = id5 + 1;
        CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);    /* 55,000: taken */
        CHECK(sim_call_add(&S, &S.host, 20000, hs2, 700) == GZ_CHE_OK);   /* 75,000: L4 refuses it */
    } else {
        id2 = S.host.e->p.next_id;
        id5 = id2 + 1;
        CHECK(sim_call_add(&S, &S.host, 20000, hs2, 700) == GZ_CHE_OK);   /* 70,000 in flight: L4 refuses it */
        CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);    /* 55,000: taken */
    }
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    lost = S.host.sent[S.host.n_sent - 1];
    variant = S.host.e->p.other_state;
    memcpy(refused_txid, S.host.e->p.other_txid, 32);
    first_m = S.member.n_sent;
    /* the member takes all three: refuses the 20,000, ignores the commitment */
    while (S.member.in.head != S.member.in.tail) CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(refusals_of(first_m, id2) == 1 && !S.member.e->p.failed && S.member.e->p.own_n == n - 1);
    if (mode == 5) S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 100000;
    /* ... and its refusal is lost with the connection */
    if (mode == 1) CHECK(sim_restart(&S, &S.host));
    if (mode == 2) CHECK(sim_restart(&S, &S.member));
    if (mode == 3) {
        /* the host resends; the member answers; all of it lost again */
        CHECK(sim_reconnect_send(&S) == 0);
        CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* the member's channel_reestablish: the resend */
        while (S.member.in.head != S.member.in.tail) CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
        CHECK(!S.member.e->p.failed && S.member.e->p.own_n == n - 1);
    }
    first_m = S.member.n_sent;
    CHECK(sim_reconnect_send(&S) == 0);
    CHECK(sim_sync(&S) == 0);
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && !S.host.e->p.stopped && !S.member.e->p.stopped);
    if (mode != 2) CHECK(refusals_of(first_m, id2) >= 1);
    /* n completed once, without the refused payment; both sides agree */
    CHECK(S.member.e->p.own_n == n && S.member.e->p.own_state.n_htlcs == 2 &&
          S.member.e->p.own_state.htlcs[0].amount == 5000 && S.member.e->p.own_state.htlcs[1].amount == 50000 &&
          memcmp(S.member.e->p.own_txid, refused_txid, 32) != 0);
    CHECK(agree());
    /* the member's record of its refusal: gone once n holds a later host add (modes 0 to 3), kept otherwise */
    CHECK(kept_refused(&S.member) == (mode >= 4 ? 1u : 0u));
    for (i = 0; i < S.member.n_saves; i++)
        if ((S.member.saves[i].records & GZ_CHE_REC_S2) && S.member.saves[i].snap.own_n == n) s2_for_n++;
    CHECK(s2_for_n == 1);
    CHECK(gz_sg_ch_complete(S.w.member.sg, S.w.member.h, &variant, n, lost.psig, sig, txid) != GZ_SG_OK);
    /* every host signature since the offer under its own signing nonce */
    for (i = first_h; i < S.host.n_sent; i++)
        for (j = i + 1; j < S.host.n_sent; j++)
            if (S.host.sent[i].type == GZ_CHE_MSG_COMMIT && S.host.sent[j].type == GZ_CHE_MSG_COMMIT)
                CHECK(memcmp(S.host.sent[i].psig + 32, S.host.sent[j].psig + 32, 66) != 0);
    CHECK(can_close(&S.member) && can_close(&S.host));
    /* the host holds the refused payment until n is revoked, never offered again; the member is paid */
    CHECK(gz_che_held(S.host.e, id2));
    CHECK(sim_call_fulfill(&S, &S.member, id5 - (mode >= 4 ? 1 : 2), pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, id5, pre3) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000 && S.host.e->p.own_state.member_balance == 55000 && agree());
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && !gz_che_held(S.host.e, id2));
    /* the next payment takes the next id on both sides */
    hash_of(pre, hs, 63);
    CHECK(sim_call_add(&S, &S.host, 4000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, S.host.e->p.next_id - 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 59000 && agree() && kept_refused(&S.member) == 0);
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}

/* ---- refusals the host never caused: for an id it has not used yet
 * (beyond the next), or for a payment the member already acknowledged:
 * the channel fails, nothing signed. One for an id it has already passed
 * and holds nothing for (a refusal sent again) changes nothing. ---- */
static void refusal_bogus(int which)
{
    uint8_t pre[32], hs[32];
    gz_che_msg_t m;
    uint32_t sent;
    int r;
    hash_of(pre, hs, 80);
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    memset(&m, 0, sizeof m);
    m.type = GZ_CHE_MSG_REFUSED;
    m.amount = GZ_CHE_WHY_IN_FLIGHT;
    m.id = which == 0 ? S.host.e->p.next_id + 1 : which == 1 ? S.host.e->p.next_id - 1 : S.host.e->p.next_id - 1;
    if (which == 1) {   /* the payment released and settled: nothing held for its id */
        CHECK(sim_call_fulfill(&S, &S.member, m.id, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.host.e->p.own_state.n_htlcs == 0 && S.host.e->p.own_state.member_balance == 30000);
    }
    sent = S.host.n_sent;
    r = gz_che_recv(S.host.e, &m, &S.out);
    if (r == GZ_CHE_OK) sim_run(&S, &S.host);
    if (which == 1) {
        CHECK(r == GZ_CHE_OK && !S.host.e->p.failed && S.host.n_sent == sent && S.host.e->p.next_id == m.id + 1);
        CHECK(S.host.e->p.own_state.member_balance == 30000);
    } else {
        CHECK(r == GZ_CHE_E_FAILED && S.host.e->p.failed && S.host.n_sent == sent);   /* nothing signed or sent */
    }
    sim_free(&S);
}

/* ---- the same, for an add no commitment_signed covered yet (`mode`): 0
 * the refusal lost: the host forgets the add at the reconnection (BOLT 2)
 * and would use its id again; the member's refusal, sent again after
 * channel_reestablish, retires the id at the host, so the next payment
 * takes the next id and is paid. 1 the refusal arrived: the one sent again
 * changes nothing. 2 the one sent again is lost too, and the member
 * completes a commitment before the host offers the id again: the member
 * still holds its record and refuses it again; the next id is then the same
 * on both sides. ---- */
static void refusal_lost_unsigned(int mode)
{
    uint8_t pre[32], hs[32], pre2[32], hs2[32], pre3[32], hs3[32];
    uint64_t id2;
    uint32_t first_m;
    hash_of(pre, hs, 70);
    hash_of(pre2, hs2, 71);
    hash_of(pre3, hs3, 72);
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;   /* L4 */
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    id2 = S.host.e->p.next_id;
    first_m = S.member.n_sent;
    CHECK(sim_call_add(&S, &S.host, 20000, hs2, 700) == GZ_CHE_OK);   /* not signed yet */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(refusals_of(first_m, id2) == 1);
    if (mode == 1) CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);   /* the refusal arrives: the add leaves */
    first_m = S.member.n_sent;
    if (mode == 2) {
        CHECK(sim_reconnect_send(&S) == 0);   /* the refusal lost */
        CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the host's channel_reestablish: sent again */
        CHECK(refusals_of(first_m, id2) == 1);
        CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);     /* the member's channel_reestablish */
        S.host.in.head = S.host.in.tail;                  /* ... and the refusal sent again, lost */
        CHECK(S.host.e->p.next_id == id2);                /* the host would offer id2 again */
        /* the member's 50,000 released and committed: commitments without id2 completed */
        CHECK(sim_call_fulfill(&S, &S.member, id2 - 1, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 50000 && kept_refused(&S.member) == 1);
        /* the host offers id2 again, a new payment: refused again, nothing fails */
        first_m = S.member.n_sent;
        CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);
        CHECK(S.host.sent[S.host.n_sent - 1].id == id2);
        CHECK(sim_sync(&S) == 0);
        CHECK(!S.host.e->p.failed && !S.member.e->p.failed && refusals_of(first_m, id2) == 1);
        CHECK(S.host.e->p.next_id == id2 + 1 && S.member.e->p.their_next_id == id2 + 1 && agree());
        CHECK(S.member.e->p.own_state.n_htlcs == 0 && S.member.e->p.own_state.member_balance == 50000);
        /* the next payment takes id2 + 1 on both sides and is paid */
        CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(sim_call_fulfill(&S, &S.member, id2 + 1, pre3) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 55000 && S.host.e->p.own_state.member_balance == 55000);
        CHECK(agree() && kept_refused(&S.member) == 0);
        CHECK(!S.host.e->p.failed && !S.member.e->p.failed && can_close(&S.member) && can_close(&S.host));
        sim_free(&S);
        return;
    }
    CHECK(sim_reconnect_send(&S) == 0);   /* mode 0: the refusal lost */
    CHECK(sim_sync(&S) == 0);
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && refusals_of(first_m, id2) == 1);
    CHECK(S.host.e->p.next_id == id2 + 1 && S.member.e->p.their_next_id == id2 + 1);   /* retired on both sides */
    /* the next payment: a new id, taken and paid */
    CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && S.member.e->p.own_state.n_htlcs == 2 && agree());
    CHECK(sim_call_fulfill(&S, &S.member, id2 - 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, id2 + 1, pre3) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000 && S.host.e->p.own_state.member_balance == 55000 && agree());
    CHECK(kept_refused(&S.member) == 0 && S.member.e->p.own_state.n_htlcs == 0);
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed && can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}
#endif

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    drop_anywhere();
    sim_ch_7c();
    resend_order();
    host_behind();
    member_behind();
    released_kept();
    released_then_failed();
    own_secret_missing();
    refused_after_resend(0);
    refused_after_resend(1);
    refused_after_resend(2);
    refusal_lost(0);
    refusal_lost(1);
    refusal_lost(2);
    refusal_lost(3);
    refusal_lost(4);
    refusal_lost(5);
    refusal_bogus(0);
    refusal_bogus(1);
    refusal_bogus(2);
    refusal_lost_unsigned(0);
    refusal_lost_unsigned(1);
    refusal_lost_unsigned(2);
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_BEHIND: member_behind(); break;
    case GZ_CH_RULE_RELEASED: released_kept(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

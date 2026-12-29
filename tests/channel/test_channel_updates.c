/* The channel engine's removals, fee updates and refusals (spec/channel.md
 * 6.2, 7.4, 9; SL2-B4b) in the two-party simulator (sim_channel.h):
 * update_fail_htlc both ways, update_fee (the host's only, CN-15) with
 * SIM-CH-10's out-of-bounds updates, SIM-CH-20's refuse, roll back and
 * re-sign, and the host's hold of a refused payment it signed (qr197 H1).
 * Built on tentative owner decisions (2026-12-07).
 *
 * Built again as test_channel_updates_offN with rule N off
 * (gazpacho/channel_rules.h: 13 FEE_BOUNDS, 14 REFUSE, 23 HOLD), where it
 * runs that rule's scenario only and asserts the loss.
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
    pre[1] = 0x6b;
    gz_ch_sha256(pre, 32, h);
}

/* A side's latest complete commitment, from its journal, spends the channel
 * output. */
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

/* Hand `nd` a message as if from its peer; run what it says to do. */
static int inject(sim_node_t *nd, const gz_che_msg_t *m)
{
    gz_che_err_t r = gz_che_recv(nd->e, m, &S.out);
    if (r == GZ_CHE_OK) sim_run(&S, nd);
    return (int)r;
}

/* The member holding `amount` after a paid payment from the host. */
static void fund_member(uint64_t amount, int k)
{
    uint8_t pre[32], hs[32];
    hash_of(pre, hs, k);
    CHECK(sim_call_add(&S, &S.host, amount, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, S.host.e->p.next_id - 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
}

#if GZ_CH_RULE_OFF == 0
/* ---- update_fail_htlc, both ways: the amount returns to the offerer ---- */
static void fail_both_ways(void)
{
    uint8_t pre[32], hs[32];
    uint32_t i;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    fund_member(80000, 1);
    CHECK(S.member.e->p.own_state.member_balance == 80000);
    /* the host's payment to the member, failed back by the member */
    hash_of(pre, hs, 2);
    CHECK(sim_call_add(&S, &S.host, 30000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_call_fail(&S, &S.member, 1) == GZ_CHE_E_ARG);   /* nothing yet to fail */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK && sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(sim_call_fail(&S, &S.member, 1) == GZ_CHE_E_REFUSED);   /* not before it is irrevocably committed */
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fail(&S, &S.member, 1) == GZ_CHE_OK);
    CHECK(S.out.n == 1 && S.out.act[0].kind == GZ_CHE_ACT_SEND && S.out.act[0].msg.type == GZ_CHE_MSG_FAIL);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 80000 && S.host.e->p.own_state.member_balance == 80000);
    CHECK(S.member.e->p.own_state.n_htlcs == 0 && S.host.e->p.own_state.n_htlcs == 0 && S.member.e->p.n_upd == 0);
    /* the member's payment to the host, failed back by the host */
    hash_of(pre, hs, 3);
    CHECK(sim_call_add(&S, &S.member, 25000, hs, 710) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000 && S.member.e->p.own_state.n_htlcs == 1);
    CHECK(sim_call_fail(&S, &S.host, 0) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 80000 && S.host.e->p.own_state.member_balance == 80000);
    CHECK(S.host.e->p.n_upd == 0 && S.member.e->p.n_upd == 0);
    /* a fail releases no secret: nothing on record (S4), no fulfil sent */
    for (i = 0; i < S.member.n_saves; i++)
        if (S.member.saves[i].records & GZ_CHE_REC_S4) CHECK(S.member.saves[i].s4_id == 0);
    CHECK(can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}

/* ---- update_fee (CN-15): the host's, within bounds; the member's output
 * never pays it ---- */
static void fee_update(void)
{
    gz_che_msg_t m;
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.cfg.fee_ceiling = 50000;   /* 50 sat/vB */
    S.member.e->cfg.fee_ceiling = 50000;
    CHECK(sim_open(&S));
    fund_member(120000, 4);
    CHECK(sim_call_fee(&S, &S.member, 200) == GZ_CHE_E_REFUSED);   /* the member never sends one */
    CHECK(sim_call_fee(&S, &S.host, 99) == GZ_CHE_E_REFUSED);      /* below R: the host does not either */
    CHECK(sim_call_fee(&S, &S.host, 2000) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.commit_feerate == 2000 && S.host.e->p.own_state.commit_feerate == 2000);
    CHECK(S.member.e->p.other_state.commit_feerate == 2000 && S.member.e->p.feerate == 2000);
    CHECK(S.member.e->p.n_upd == 0 && S.host.e->p.n_upd == 0);
    CHECK(member_out(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) == 120000 &&
          member_out(&S.host.e->p.own_state, GZ_CH_SIDE_HOST) == 120000);
    CHECK(can_close(&S.member) && can_close(&S.host));
    /* a member's update_fee at the host fails the channel */
    memset(&m, 0, sizeof m);
    m.type = GZ_CHE_MSG_FEE;
    m.amount = 3000;
    CHECK(inject(&S.host, &m) == GZ_CHE_E_FAILED);
    sim_free(&S);
}
#endif

/* ---- SIM-CH-10: update_fee below R, above the ceiling, breaking the floor
 * (rule 13, FEE_BOUNDS) ---- */
static void sim_ch_10(void)
{
    static const uint64_t bad[3] = {99, 60000, 6000000};
    int k;
    if (GZ_CH_RULE(GZ_CH_RULE_FEE_BOUNDS)) {
        /* rev2nd197 L-3: a member without a ceiling is refused at init */
        gz_che_t *e = calloc(1, sizeof *e);
        gz_che_config_t cfg;
        CHECK(sim_init(&S, ctx, 1, 1));
        cfg = S.member.cfg;
        cfg.fee_ceiling = 0;
        CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_E_ARG);
        cfg.fee_ceiling = 50000;
        CHECK(e && gz_che_init(e, &cfg) == GZ_CHE_OK);
        free(e);
        sim_free(&S);
    }
    for (k = 0; k < 3; k++) {
        gz_che_msg_t m;
        int r;
        uint32_t i, found = 0;
        CHECK(sim_init(&S, ctx, 1, 1));
        /* k = 2: a ceiling above the rate; the floor catches it */
        S.member.e->cfg.fee_ceiling = S.member.cfg.fee_ceiling = k == 2 ? 10000000 : 50000;
        CHECK(sim_open(&S));
        fund_member(120000, 10 + k);
        memset(&m, 0, sizeof m);
        m.type = GZ_CHE_MSG_FEE;
        m.amount = bad[k];
        r = inject(&S.member, &m);
        for (i = 0; i < S.member.e->p.n_upd; i++)
            if (S.member.e->p.upd[i].kind == GZ_CHE_FEE && S.member.e->p.upd[i].amount == bad[k]) found++;
        if (GZ_CH_RULE(GZ_CH_RULE_FEE_BOUNDS)) {
            CHECK(r == GZ_CHE_E_FAILED && S.member.e->p.failed && found == 0);
            /* the member's output unchanged: its latest commitment stands */
            CHECK(S.member.e->p.own_state.commit_feerate == 100 &&
                  member_out(&S.member.e->p.own_state, GZ_CH_SIDE_MEMBER) == 120000);
            CHECK(can_close(&S.member));
        } else {
            /* the loss: the member takes the rate into its next commitments */
            CHECK(r == GZ_CHE_OK && !S.member.e->p.failed && found == 1);
        }
        sim_free(&S);
    }
}

/* The host's payment `id` in its log, or NULL. */
static const gz_che_upd_t *host_add(uint64_t id)
{
    uint32_t i;
    for (i = 0; i < S.host.e->p.n_upd; i++) {
        const gz_che_upd_t *u = &S.host.e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == GZ_CH_SIDE_HOST && u->id == id) return u;
    }
    return NULL;
}

/* SIM-CH-20's start: 50,000 committed, then 20,000 (refused, L4 at 60,000)
 * offered and signed in the member's commitment n; the member refuses it,
 * ignores the crossing commitment_signed, and the host rolls back. */
static uint64_t refuse_signed(gz_ch_state_t *variant, gz_che_msg_t *first_cs, uint8_t refused_txid[32],
                              uint8_t pre2[32])
{
    uint8_t pre[32], hs[32], hs2[32];
    uint64_t n;
    hash_of(pre, hs, 30);
    hash_of(pre2, hs2, 31);
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.member.e->p.own_n + 1;
    CHECK(sim_call_add(&S, &S.host, 20000, hs2, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    *first_cs = S.host.sent[S.host.n_sent - 1];
    CHECK(first_cs->type == GZ_CHE_MSG_COMMIT && first_cs->n_htlc == 2);
    memcpy(refused_txid, S.host.e->p.other_txid, 32);
    *variant = S.host.e->p.other_state;
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* refused */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the crossing commitment_signed, ignored */
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);     /* update_refused: the rollback */
    CHECK(S.host.e->p.other_n == n - 1 && !S.host.e->p.failed);
    return n;
}

/* ---- qr197 H1: refused after the host signed (rule 23, HOLD) ----
 * A payee member refuses the payment after the host's commitment_signed,
 * completes that version anyway and can publish it, claiming the payment
 * with its preimage and the host's HTLC signature. The host keeps the
 * payment (nothing to fail upstream) and the version's txid and state, so
 * it can recognise it and claim or punish, until the member revokes n. */
static void sim_ch_20b(void)
{
    gz_ch_state_t variant;
    gz_che_msg_t first_cs;
    uint8_t refused_txid[32], pre2[32], sig[64], txid[32];
    uint32_t i, found = 0;
    uint64_t n = refuse_signed(&variant, &first_cs, refused_txid, pre2);
    /* the version is valid: the member's signer completes it */
    CHECK(gz_sg_ch_complete(S.w.member.sg, S.w.member.h, &variant, n, NULL, 0, first_cs.psig, sig, txid) == GZ_SG_OK);
    CHECK(memcmp(txid, refused_txid, 32) == 0 && chw_spends(&S.w, &variant, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));
    for (i = 0; i < variant.n_htlcs; i++) found += variant.htlcs[i].amount == 20000 && variant.htlcs[i].offered_by_host;
    CHECK(found == 1);
    if (!GZ_CH_RULE(GZ_CH_RULE_HOLD)) {
        /* the loss: the host forgot the payment (failed upstream), while the
         * member holds a valid commitment that pays it 20,000 on chain */
        CHECK(host_add(1) == NULL && !gz_che_held(S.host.e, 1));
        sim_free(&S);
        return;
    }
    CHECK(host_add(1) != NULL && gz_che_held(S.host.e, 1));
    CHECK(gz_che_fail(S.host.e, 1, &S.out) != GZ_CHE_OK);
    /* the version, kept with the rollback's S1 */
    CHECK(S.host.e->p.held_n == n && memcmp(S.host.e->p.held_txid, refused_txid, 32) == 0 &&
          memcmp(&S.host.e->p.held_state, &variant, sizeof variant) == 0);
    {
        const sim_save_t *sv = &S.host.saves[S.host.n_saves - 1];
        CHECK((sv->records & GZ_CHE_REC_S1) && sv->snap.held_n == n &&
              memcmp(sv->snap.held_txid, refused_txid, 32) == 0);
    }
    sim_free(&S);
}

#if GZ_CH_RULE_OFF == 0
/* With nothing else pending the host signs n without the refused payment,
 * then n + 1, so that the member revokes n and the payment leaves; a second
 * refused payment goes the same way, and the channel stays open (rule 38;
 * several versions of one n: test_channel_refusals). */
static void sim_ch_20c(void)
{
    gz_ch_state_t variant;
    gz_che_msg_t first_cs;
    uint8_t refused_txid[32], pre2[32], pre3[32], hs3[32];
    uint64_t n = refuse_signed(&variant, &first_cs, refused_txid, pre2), id3;
    CHECK(sim_sync_to(&S, n) == 0 && gz_che_held(S.host.e, 1) && S.host.e->p.other_n == n);
    CHECK(S.host.e->p.other_state.n_htlcs == 1 && S.member.e->p.own_state.n_htlcs == 1);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_n == n + 1 && S.host.e->p.other_n == n + 1 && host_add(1) == NULL);
    hash_of(pre3, hs3, 32);
    id3 = S.host.e->p.next_id;
    CHECK(sim_call_add(&S, &S.host, 25000, hs3, 700) == GZ_CHE_OK);   /* 75,000 in flight: refused */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
    CHECK(gz_che_held(S.host.e, id3) && S.host.e->p.held_n == n + 2 && S.host.e->p.other_n == n + 1);
    CHECK(memcmp(S.host.e->p.held_txid, refused_txid, 32) != 0);
    CHECK(sim_sync(&S) == 0 && !S.host.e->p.failed && !S.member.e->p.failed && host_add(id3) == NULL);
    CHECK(S.member.e->p.own_n == n + 3 && can_close(&S.member) && can_close(&S.host));
    sim_free(&S);
}

/* A reconnection before n is signed again: the held payment is kept, the
 * channel goes on, and it leaves once n is revoked. */
static void sim_ch_20d(void)
{
    gz_ch_state_t variant;
    gz_che_msg_t first_cs;
    uint8_t refused_txid[32], pre2[32], pre[32], hs[32];
    uint64_t n = refuse_signed(&variant, &first_cs, refused_txid, pre2);
    S.host.in.head = S.host.in.tail;
    S.member.in.head = S.member.in.tail;
    CHECK(sim_reconnect(&S) == 0);
    CHECK(sim_sync_to(&S, n) == 0);
    CHECK(!S.host.e->p.failed && !S.member.e->p.failed);
    CHECK(host_add(1) != NULL && gz_che_held(S.host.e, 1) && S.member.e->p.own_state.n_htlcs == 1);
    hash_of(pre, hs, 30);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(S.host.e->p.other_n == n && gz_che_held(S.host.e, 1));
    CHECK(sim_sync(&S) == 0);
    CHECK(S.host.e->p.other_revoked >= n && host_add(1) == NULL && !gz_che_held(S.host.e, 1));
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    sim_free(&S);
}
#endif

/* ---- SIM-CH-20: refuse, roll back, re-sign (rule 14, REFUSE) ---- */
static void sim_ch_20(void)
{
    uint8_t pre[32], hs[32], pre2[32], hs2[32], pre3[32], hs3[32], refused_txid[32];
    gz_che_msg_t first_cs;
    uint64_t n;
    uint32_t i, s2_for_n = 0;
    hash_of(pre, hs, 20);
    hash_of(pre2, hs2, 21);
    hash_of(pre3, hs3, 22);
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;   /* L4 */
    CHECK(sim_open(&S));
    CHECK(sim_call_add(&S, &S.host, 50000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.member.e->p.own_n + 1;
    /* the host offers 20,000 (70,000 in flight) and 5,000 more, and signs
     * at once */
    CHECK(sim_call_add(&S, &S.host, 20000, hs2, 700) == GZ_CHE_OK);
    CHECK(sim_call_add(&S, &S.host, 5000, hs3, 700) == GZ_CHE_OK);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    first_cs = S.host.sent[S.host.n_sent - 1];
    CHECK(first_cs.type == GZ_CHE_MSG_COMMIT && first_cs.n_htlc == 3);
    memcpy(refused_txid, S.host.e->p.other_txid, 32);
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the 20,000: refused */
    if (GZ_CH_RULE(GZ_CH_RULE_REFUSE)) {
        CHECK(S.out.n == 1 && S.out.act[0].msg.type == GZ_CHE_MSG_REFUSED && S.out.act[0].msg.id == 1 &&
              S.out.act[0].msg.amount == GZ_CHE_WHY_IN_FLIGHT);
    }
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the 5,000: 55,000 in flight, accepted */
    CHECK(sim_deliver(&S, &S.member) == GZ_CHE_OK);   /* the crossing commitment_signed */
    if (!GZ_CH_RULE(GZ_CH_RULE_REFUSE)) {
        /* the loss: the member completed a commitment with the refused
         * payment, 75,000 in flight against its limit of 60,000 */
        CHECK(S.member.e->p.own_n == n && S.member.e->p.own_state.n_htlcs == 3);
        CHECK(memcmp(S.member.e->p.own_txid, refused_txid, 32) == 0);
        sim_free(&S);
        return;
    }
    CHECK(S.out.n == 0 && S.member.e->p.own_n == n - 1);   /* ignored: nothing completed, nothing sent */
    /* the host rolls back (S1 again), then signs n without it, new nonce */
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_OK);
    CHECK(S.out.n == 1 && (S.out.act[0].records & GZ_CHE_REC_S1) && S.host.e->p.other_n == n - 1);
    CHECK(sim_sync_to(&S, n) == 0);
    /* qr197 H1: the host holds the refused payment, in none of its
     * commitments, until the member revokes n */
    CHECK(gz_che_held(S.host.e, 1) && host_add(1) != NULL && S.host.e->p.other_state.n_htlcs == 2);
    CHECK(S.member.e->p.own_n == n && S.member.e->p.own_state.n_htlcs == 2 &&
          S.member.e->p.own_state.htlcs[0].amount == 5000 && S.member.e->p.own_state.htlcs[1].amount == 50000);
    CHECK(memcmp(S.member.e->p.own_txid, refused_txid, 32) != 0);
    /* two host signatures for n, under different nonces; one completion */
    {
        uint32_t cs = 0;
        const gz_che_msg_t *second = NULL;
        for (i = 0; i < S.host.n_sent; i++)
            if (S.host.sent[i].type == GZ_CHE_MSG_COMMIT && memcmp(&S.host.sent[i], &first_cs, sizeof first_cs) != 0 &&
                S.host.sent[i].n_htlc == 2 && !second && i > 0)
                second = &S.host.sent[i];
        for (i = 0; i < S.host.n_sent; i++) cs += S.host.sent[i].type == GZ_CHE_MSG_COMMIT;
        CHECK(second != NULL && memcmp(second->psig + 32, first_cs.psig + 32, 66) != 0);
        CHECK(cs >= 3);
    }
    for (i = 0; i < S.member.n_saves; i++)
        if ((S.member.saves[i].records & GZ_CHE_REC_S2) && S.member.saves[i].snap.own_n == n) s2_for_n++;
    CHECK(s2_for_n == 1);
    CHECK(can_close(&S.member) && can_close(&S.host));
    /* the channel goes on: the payment is fulfilled, the member holds it */
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    /* n revoked: the refused payment leaves the host's log (now it may be
     * failed upstream) */
    CHECK(S.host.e->p.other_revoked != GZ_CHE_NONE && S.host.e->p.other_revoked >= n);
    CHECK(!gz_che_held(S.host.e, 1) && host_add(1) == NULL);
    /* a host that sends the refused version again: the channel fails */
    CHECK(inject(&S.member, &first_cs) == GZ_CHE_E_FAILED);
    sim_free(&S);
}

#if GZ_CH_RULE_OFF == 0
/* ---- SIM-CH-22 (L3; 7.5 under the ladder profile): a 5th payment toward the member is refused ---- */
static void sim_ch_22(void)
{
    uint8_t pre[32], hs[32];
    gz_che_msg_t m;
    int k;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    CHECK(GZ_CHE_MAX_EACH_WAY == 4);
    for (k = 0; k < 4; k++) {
        hash_of(pre, hs, 40 + k);
        CHECK(sim_call_add(&S, &S.host, 5000, hs, 700) == GZ_CHE_OK);
    }
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.n_htlcs == 4);
    hash_of(pre, hs, 60);
    CHECK(sim_call_add(&S, &S.host, 5000, hs, 700) == GZ_CHE_E_REFUSED);   /* the host keeps to it */
    memset(&m, 0, sizeof m);   /* a host that does not */
    m.type = GZ_CHE_MSG_ADD;
    m.id = S.member.e->p.their_next_id;
    m.amount = 5000;
    m.cltv = 700;
    memcpy(m.hash, hs, 32);
    CHECK(inject(&S.member, &m) == GZ_CHE_OK);
    CHECK(S.out.n == 1 && S.out.act[0].msg.type == GZ_CHE_MSG_REFUSED && S.out.act[0].msg.amount == GZ_CHE_WHY_COUNT);
    CHECK(S.member.e->p.own_state.n_htlcs == 4);
    /* rev2nd197 L-2: a payment whose fulfil is not committed yet still has
     * its output on both commitments: it counts */
    hash_of(pre, hs, 40);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);   /* sent, not delivered */
    hash_of(pre, hs, 61);
    m.id = S.member.e->p.their_next_id;
    memcpy(m.hash, hs, 32);
    CHECK(inject(&S.member, &m) == GZ_CHE_OK);
    CHECK(S.out.n == 1 && S.out.act[0].msg.type == GZ_CHE_MSG_REFUSED && S.out.act[0].msg.amount == GZ_CHE_WHY_COUNT);
    sim_free(&S);
}
#endif

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    fail_both_ways();
    fee_update();
    sim_ch_10();
    sim_ch_20();
    sim_ch_20b();
    sim_ch_20c();
    sim_ch_20d();
    sim_ch_22();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_FEE_BOUNDS: sim_ch_10(); break;
    case GZ_CH_RULE_REFUSE: sim_ch_20(); break;
    case GZ_CH_RULE_HOLD: sim_ch_20b(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

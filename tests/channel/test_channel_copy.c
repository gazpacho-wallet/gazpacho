/* The counting copy (gazpacho/channel_copy.h; docs/SLICE-2-PLAN.md SL2-D2)
 * against the engine's L5 and L9, in the two-party simulator
 * (sim_channel.h). Built on tentative owner decisions (2026-12-07).
 *
 * A design-2 channel: the wallet holds d2:JR-1's payouts_held (here its
 * hash) and the leaf transaction (the simulator's funding txid). The copy
 * as read back after its write and sync gives the engine its inputs
 * (gz_chc_ack), and each case asserts who ends with which sats.
 *
 *   CC-1  L9 waits for the sync: a payment of 50,000 above UNPROTECTED_MAX
 *         (1% of the channel) is not released while the copy is not
 *         synced, is on the device's own disk, lacks the payouts, holds
 *         stale payouts, lacks the leaf transaction, or holds the record
 *         one entry short. The member's balance stays at 5,000 (at the
 *         cap) on every commitment; the secret never leaves. With a whole
 *         copy it is released: 55,000.
 *   CC-2  A folder that fails: the next offer above the cap is refused
 *         (L5), the balance stays where it was.
 *
 * Built again as test_channel_copy_off30 with rule 30 (COPY_FULL) off: a
 * copy without the payouts counts, the secret is released above the cap
 * with no copy that could restore the member's payouts (the loss). */
#include "gazpacho/channel_copy.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static int seq;
static gz_chc_need_t need;
static uint64_t rec_n[64], pen_n[64];

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[2] = 0xc0;
    gz_ch_sha256(pre, 32, h);
}

static void start(void)
{
    gz_che_env_t env;
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.cfg.min_expiry_delta = 40;
    S.member.cfg.host_stop_credit = 10000;
    /* only the limits change: a copy of the whole configuration would put back the unresolved
     * claim_delay 0 that gz_che_init resolved, and every state would then be saved without its D */
    S.member.e->cfg.min_expiry_delta = S.member.cfg.min_expiry_delta;
    S.member.e->cfg.host_stop_credit = S.member.cfg.host_stop_credit;
    S.auto_ack = 0;   /* L5 and L9 from the copy, below */
    memset(&env, 0, sizeof env);
    env.tip = 600;
    env.pkg_ok = 1;
    env.copy_any = 1;   /* the opening: a copy of nothing yet */
    env.copy_through = GZ_CHE_NONE;
    gz_che_set_env(S.member.e, &env);
    CHECK(sim_open(&S));
    memset(&need, 0, sizeof need);
    need.design2 = 1;
    gz_ch_sha256((const uint8_t *)"payouts_held of this member", 27, need.payouts_hash);
    memcpy(need.leaf_txid, S.w.funding_txid, 32);
}

/* A copy written now: every record entry and penalty-file entry the member
 * holds (0 .. other_revoked), the payouts and the leaf transaction. */
static gz_chc_copy_t whole(void)
{
    gz_chc_copy_t c;
    uint64_t i, top = S.member.e->p.other_revoked;
    memset(&c, 0, sizeof c);
    c.off_device = 1;
    c.synced = 1;
    c.has_payouts = 1;
    memcpy(c.payouts_hash, need.payouts_hash, 32);
    c.has_leaf = 1;
    memcpy(c.leaf_txid, need.leaf_txid, 32);
    for (i = 0; top != GZ_CHE_NONE && i <= top && i < 64; i++) rec_n[i] = pen_n[i] = i;
    c.record_n = rec_n;
    c.penalty_n = pen_n;
    c.n_record = c.n_penalty = top == GZ_CHE_NONE ? 0 : (uint32_t)(top + 1);
    return c;
}

/* The copy's acknowledgement into the engine (what the program does after
 * each write). Returns gz_chc_ack's answer. */
static gz_chc_why_t apply(const gz_chc_copy_t *c)
{
    gz_che_env_t env = S.member.e->env;
    int any;
    uint64_t through;
    gz_chc_why_t w = gz_chc_ack(&need, c, &any, &through);
    env.copy_any = any;
    env.copy_through = through;
    gz_che_set_env(S.member.e, &env);
    return w;
}

static uint64_t offer(uint64_t amount, uint64_t *id, uint8_t pre[32])
{
    uint8_t hs[32];
    uint64_t why = 0;
    uint32_t i, sent = S.member.n_sent;
    hash_of(pre, hs, ++seq);
    *id = S.host.e->p.next_id;
    CHECK(sim_call_add(&S, &S.host, amount, hs, 900) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    for (i = sent; i < S.member.n_sent; i++)
        if (S.member.sent[i].type == GZ_CHE_MSG_REFUSED && S.member.sent[i].id == *id) why = S.member.sent[i].amount;
    return why;
}

static int fulfil_sent(uint32_t from)
{
    uint32_t i;
    for (i = from; i < S.member.n_sent; i++)
        if (S.member.sent[i].type == GZ_CHE_MSG_FULFILL) return 1;
    return 0;
}

/* The member at 5,000 with a payment of 50,000 pending above the cap
 * (UNPROTECTED_MAX is 1% of the channel). Returns its id; pre its secret. */
static uint64_t at_cap_with_pending(uint8_t pre[32])
{
    uint64_t id;
    gz_chc_copy_t c;
    CHECK(gz_che_unprotected_max(S.member.e) >= 5000 && gz_che_unprotected_max(S.member.e) < 55000);
    CHECK(offer(5000, &id, pre) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 5000);
    c = whole();
    CHECK(apply(&c) == GZ_CHC_COUNTS);   /* a whole copy so far: the offer is taken (L5) */
    CHECK(offer(50000, &id, pre) == 0);
    return id;
}

#if GZ_CH_RULE_OFF == 0
static void cc1_waits_for_a_whole_copy(void)
{
    uint8_t pre[32];
    uint64_t id;
    uint32_t sent;
    gz_chc_copy_t c;
    static const struct {
        int what;
        gz_chc_why_t why;
        const char *name;
    } bad[] = {
        {0, GZ_CHC_NOT_SYNCED, "not synced"},       {1, GZ_CHC_ON_DEVICE, "on the device's own disk"},
        {2, GZ_CHC_NO_PAYOUTS, "without the payouts"}, {3, GZ_CHC_NO_PAYOUTS, "with stale payouts"},
        {4, GZ_CHC_NO_LEAF, "without the leaf transaction"}, {5, GZ_CHC_COUNTS, "one record entry short"},
        {6, GZ_CHC_FAILED, "its last write failed"},
    };
    start();
    id = at_cap_with_pending(pre);
    for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
        c = whole();
        switch (bad[k].what) {
        case 0: c.synced = 0; break;
        case 1: c.off_device = 0; break;
        case 2: c.has_payouts = 0; break;
        case 3: c.payouts_hash[0] ^= 1; break;
        case 4: c.has_leaf = 0; break;
        case 5: c.n_record--; break;
        default: c.failed = 1; break;
        }
        CHECK(apply(&c) == bad[k].why);
        sent = S.member.n_sent;
        CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_E_WAIT);
        CHECK(!fulfil_sent(sent));
        CHECK(sim_sync(&S) == 0);
        /* who holds what: the member at the cap, the 50,000 still pending */
        CHECK(S.member.e->p.own_state.member_balance == 5000 && S.host.e->p.own_state.member_balance == 5000);
        printf("CC-1: a copy %s: no release, the member holds 5,000\n", bad[k].name);
    }
    c = whole();
    CHECK(apply(&c) == GZ_CHC_COUNTS);
    sent = S.member.n_sent;
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(fulfil_sent(sent));
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000 && S.host.e->p.own_state.member_balance == 55000);
    printf("CC-1: a whole copy: released, the member holds 55,000\n");
    sim_free(&S);
}

static void cc2_failing_folder(void)
{
    uint8_t pre[32];
    uint64_t id, why;
    gz_chc_copy_t c;
    start();
    id = at_cap_with_pending(pre);
    c = whole();
    CHECK(apply(&c) == GZ_CHC_COUNTS);
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000);
    /* the folder fails: nothing more above the cap is taken in (L5) */
    c = whole();
    c.failed = 1;
    CHECK(apply(&c) == GZ_CHC_FAILED);
    why = offer(3000, &id, pre);
    CHECK(why == GZ_CHE_WHY_COPY);
    CHECK(S.member.e->p.own_state.member_balance == 55000 && S.member.e->p.own_state.n_htlcs == 0);
    /* repaired: taken again */
    c = whole();
    CHECK(apply(&c) == GZ_CHC_COUNTS);
    CHECK(offer(3000, &id, pre) == 0);
    /* bad arguments count for nothing */
    {
        int any = 1;
        uint64_t t = 0;
        CHECK(gz_chc_ack(NULL, &c, &any, &t) == GZ_CHC_ARG && any == 0 && t == GZ_CHE_NONE);
        c.record_n = NULL;
        CHECK(gz_chc_ack(&need, &c, &any, &t) == GZ_CHC_ARG);
    }
    sim_free(&S);
}
#else
static void off_copy_full(void)
{
    uint8_t pre[32];
    uint64_t id;
    uint32_t sent;
    gz_chc_copy_t c;
    start();
    id = at_cap_with_pending(pre);
    c = whole();
    c.has_payouts = 0;
    c.has_leaf = 0;
    CHECK(apply(&c) == GZ_CHC_COUNTS);
    sent = S.member.n_sent;
    /* the loss: the secret leaves and 55,000 is credited while the only copy
     * holds neither the payouts nor the leaf transaction */
    CHECK(sim_call_fulfill(&S, &S.member, id, pre) == GZ_CHE_OK);
    CHECK(fulfil_sent(sent));
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 55000);
    printf("rule 30 off: released above the cap with a copy that cannot restore the payouts\n");
    sim_free(&S);
}
#endif

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    cc1_waits_for_a_whole_copy();
    cc2_failing_folder();
#elif GZ_CH_RULE_OFF == 30
    off_copy_full();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

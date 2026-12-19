/* Revocation (spec/channel.md 10.1, 10.2; SL2-B6a) in the two-party
 * simulator (sim_channel.h): the penalty record (CH-19), one entry per
 * revocation, checked first (CH-23), appended in order; its fixed part;
 * and the guard's revoked_high (safety-rule.md R6), against which a
 * restore judges a copy (V-CH-7's record part). Built on tentative owner
 * decisions (2026-12-07).
 *
 * Built again as test_channel_record_off21 with rule 21 (GUARD) off, where
 * it runs the guard's scenario only and asserts the loss.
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
    pre[1] = 0x9e;
    gz_ch_sha256(pre, 32, h);
}

/* A channel where the member holds 400,000, then two payments pending in
 * the host's commitment n (one each way), and then n revoked. Returns n. */
static uint64_t two_payments_revoked(void)
{
    uint8_t pre[32], hs[32], pre2[32], hs2[32];
    uint64_t n;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    hash_of(pre, hs, 1);
    CHECK(sim_call_add(&S, &S.host, 400000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    hash_of(pre, hs, 2);
    hash_of(pre2, hs2, 3);
    CHECK(sim_call_add(&S, &S.host, 60000, hs, 720) == GZ_CHE_OK);
    CHECK(sim_call_add(&S, &S.member, 45000, hs2, 730) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.host.e->p.own_n;
    CHECK(S.host.e->p.own_state.n_htlcs == 2);
    /* one more update: n is revoked */
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.other_revoked >= n);
    return n;
}

#if GZ_CH_RULE_OFF == 0
/* ---- 10.2, V-CH-7 (record part): one entry per revocation, in order,
 * each checked against the point the host committed to ---- */
static void record(void)
{
    uint64_t ns[64], k = 0;
    uint32_t i;
    gz_che_record_t rec;
    two_payments_revoked();
    for (i = 0; i < S.member.n_saves; i++) {
        const sim_save_t *sv = &S.member.saves[i];
        if (!(sv->records & GZ_CHE_REC_S3)) continue;
        CHECK(sv->s3_n == k);
        ns[k++] = sv->s3_n;
    }
    CHECK(k >= 4 && k - 1 == S.member.e->p.other_revoked);
    CHECK(S.member.guard == S.member.e->p.other_revoked);
    gz_che_record(S.member.e, &rec);
    CHECK(rec.use_revocation_leaf == 1 && rec.to_self_delay == 144 && rec.funding_vout == 0 &&
          memcmp(rec.funding_txid, S.w.funding_txid, 32) == 0 &&
          memcmp(rec.host_delayed, S.w.host.bp.delayed, 33) == 0 &&
          memcmp(rec.host_payment, S.w.host.bp.payment, 33) == 0 && rec.revoked_high == k - 1 &&
          rec.payout_len == 34 && memcmp(rec.payout_script, S.w.payout, 34) == 0);
    CHECK(gz_che_record_complete(ns, k, S.member.guard));
    CHECK(!gz_che_record_complete(ns, k - 1, S.member.guard));   /* a stale copy: at risk */
    ns[1] = 5;
    CHECK(!gz_che_record_complete(ns, k, S.member.guard));
    CHECK(gz_che_record_complete(NULL, 0, GZ_CHE_NONE));
    CHECK(!gz_che_record_complete(ns, k, GZ_CHE_NONE));   /* not in order: incomplete under any guard */
    sim_free(&S);
}

#endif

/* ---- the guard (rule 21, GUARD): a stale copy is judged against it ---- */
static void guard(void)
{
    uint64_t ns[64], k = 0;
    uint32_t i;
    two_payments_revoked();
    for (i = 0; i < S.member.n_saves; i++)
        if (S.member.saves[i].records & GZ_CHE_REC_S3) ns[k++] = S.member.saves[i].s3_n;
    /* a restore finds a copy made two revocations ago */
    if (GZ_CH_RULE(GZ_CH_RULE_GUARD)) {
        CHECK(S.member.guard == k - 1);
        CHECK(!gz_che_record_complete(ns, k - 2, S.member.guard));   /* at risk, shown so */
    } else {
        /* the loss: the guard says nothing, the stale copy is taken as
         * complete, and the host's two later revoked states go unanswered */
        CHECK(S.member.guard == GZ_CHE_NONE);
        CHECK(gz_che_record_complete(ns, k - 2, S.member.guard));
    }
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    record();
    guard();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_GUARD: guard(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

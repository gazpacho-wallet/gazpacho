/* Penalties (spec/channel.md 10.1, 10.3, 10.3a; SL2-B6b, SL2-B6c) in the
 * two-party simulator (sim_channel.h): SIM-CH-5, a revoked host commitment
 * with two payments answered output by output, from the penalty file
 * alone; SIM-CH-5a (a), (b) and (d), the ladder profile's edges (the
 * profile's own outcome tests are test_channel_ladder.c). Built on tentative owner decisions (2026-12-07).
 *
 * The chain is modelled by the transactions themselves: a penalty spends
 * its output when its signature verifies under the key the spent output
 * commits to (gz_ch_penalty_verify, BIP 341), and it confirms before the
 * host's delay ends when its own fee rate is at least the market's.
 *
 * Built again as test_channel_penalty_offN with rule N off
 * (gazpacho/channel_rules.h: 22 PENALTY_RATE), where it runs that rule's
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
static gz_ch_penalty_scratch_t pen_sc;   /* gz_ch_penalties' work space */

#if GZ_CH_RULE_OFF == 0 /* used only by two_payments_revoked below */
static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x9e;
    gz_ch_sha256(pre, 32, h);
}
#endif

/* Parse a signed penalty back for the checks: its one output's value and
 * script, its input, and (rebuilt from the revoked state) its validity. */
static uint64_t fee_at(uint64_t rate, uint64_t vsize) { return (rate * vsize + 999) / 1000; }

#if GZ_CH_RULE_OFF == 0 /* the helpers below are used only by the checks inside this block */
/* A channel where the member holds 400,000, then two payments pending in
 * the host's commitment n (one each way), and then n revoked. Returns n. */
static inline uint64_t two_payments_revoked(void)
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

static inline const sim_pf_t *pf_of(const sim_node_t *nd, uint64_t n)
{
    uint32_t i;
    for (i = 0; i < nd->n_pf; i++)
        if (nd->pf[i].n == n) return &nd->pf[i];
    return NULL;
}

/* ---- SIM-CH-5: the host publishes revoked n with two payments; only the
 * penalty file answers, output by output ---- */
static void sim_ch_5(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    static gz_ch_penalty_t rebuilt[GZ_CH_MAX_PENALTY];
    const sim_pf_t *pf;
    gz_ch_state_t st;
    uint64_t n, swept = 0, at_payout = 0;
    uint32_t nh = 0, np = 0, i, j, t0 = 0, t1 = 0, t2 = 0;
    n = two_payments_revoked();
    pf = pf_of(&S.member, n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    /* what the host publishes: its commitment n, as the member signed it (S1) */
    st = pf->state;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 2);
    CHECK(memcmp(c.txid, pf->txid, 32) == 0);   /* the S1 txid */
    {
        /* rev2nd197 L-4: and the commitment the host itself holds as n */
        uint32_t k, seen = 0;
        for (k = 0; k < S.host.n_saves; k++)
            if (S.host.saves[k].snap.own_n == n) {
                seen++;
                CHECK(memcmp(S.host.saves[k].snap.own_txid, c.txid, 32) == 0);
            }
        CHECK(seen > 0);
    }
    /* the ladder profile (10.3a): the to_local's 4 rungs, then per payment
     * (60,000 and 45,000, both above 44,400) 1 + 4 */
    CHECK(pf->count == 14);
    for (i = 0; i < pf->count; i++) {
        static const uint64_t rates[4] = {10000, 20000, 50000, 200000};
        const gz_ch_penalty_signed_t *p = &pf->pen[i];
        uint32_t k = 0;
        while (k < i && pf->pen[i - k - 1].target == p->target && pf->pen[i - k - 1].htlc == p->htlc) k++;
        CHECK(p->len > 0 && p->len <= GZ_CH_PENALTY_RAW);
        /* its output: the payout_script only, the swept value less
         * ceil(rate of its rung x its size) */
        CHECK(p->out_value + p->fee == p->in_value && p->fee == fee_at(rates[k], p->vsize));
        CHECK(k > 0 || p->fee * 1000 >= 5000 * p->vsize);   /* rung 0 confirms at a market of 5 sat/vB */
        if (k > 0) continue;   /* each later rung replaces rung 0: one of a ladder confirms */
        swept += p->in_value;
        at_payout += p->out_value;
        if (p->target == 0) {
            t0++;
            CHECK(memcmp(p->prev_txid, c.txid, 32) == 0 && p->in_value == c.host_main);
        } else if (p->target == 1) {
            t1++;
            CHECK(memcmp(p->prev_txid, c.txid, 32) == 0 && c.kind[p->prev_vout] == GZ_CH_OUT_HTLC &&
                  p->in_value == c.tx.out[p->prev_vout].value);
        } else {
            /* the host's HTLC transaction won the race: its output 0, by the
             * txid the member journaled in S1 */
            int found = 0;
            t2++;
            for (j = 0; j < nh; j++)
                if (memcmp(p->prev_txid, h[j].txid, 32) == 0 && p->in_value == h[j].tx.out[0].value) found = 1;
            CHECK(found && p->prev_vout == 0);
            found = 0;
            for (j = 0; j < pf->n_htlc_txid; j++)
                if (memcmp(p->prev_txid, pf->htlc_txid[j], 32) == 0) found = 1;
            CHECK(found);
        }
    }
    CHECK(t0 == 1 && t1 == 2 && t2 == 2);   /* rung 0 of each ladder */
    /* each one spends its output: the signed bytes verify, rebuilt here from
     * public data with the signature from the file */
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, rebuilt, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK && np == 14);
    for (i = 0; i < np; i++) {
        const gz_ch_penalty_signed_t *p = &pf->pen[i];
        const uint8_t *sig;
        size_t off;
        CHECK(memcmp(rebuilt[i].txid, p->txid, 32) == 0);
        /* the witness's first item follows the outputs: find the 64-byte
         * signature as the bytes the signer wrote (marker 0x00 0x01, then
         * after the body the witness count and 0x40) */
        off = (size_t)p->len - (rebuilt[i].target == 0 ? 1u + 1u + 64u + 1u + 68u + 1u + 65u + 4u : 1u + 1u + 64u + 4u);
        sig = p->raw + off + 2;
        CHECK(p->raw[off] == (rebuilt[i].target == 0 ? 3 : 1) && p->raw[off + 1] == 64);
        CHECK(gz_ch_penalty_finalize(&rebuilt[i], sig) == GZ_CH_OK);
        CHECK(gz_ch_penalty_verify(ctx, &rebuilt[i]) == GZ_CH_OK);
        /* a different signature does not spend it */
        {
            gz_ch_penalty_t bad = rebuilt[i];
            bad.tx.in[0].wit[0].b[5] ^= 1;
            CHECK(gz_ch_penalty_verify(ctx, &bad) == GZ_CH_E_SIG);
        }
        CHECK(rebuilt[i].tx.n_out == 1 && rebuilt[i].tx.out[0].len == 34 &&
              memcmp(rebuilt[i].tx.out[0].script, S.w.payout, 34) == 0);
    }
    /* rung 0 of each: the to_local (0), target 1 and 2 of each payment (4, 5; 9, 10) */
    CHECK(at_payout < swept && swept - at_payout == pf->pen[0].fee + pf->pen[4].fee + pf->pen[5].fee + pf->pen[9].fee +
                                                         pf->pen[10].fee);
    sim_free(&S);
}

/* ---- signer refusals ---- */
static void refusals(void)
{
    static gz_ch_penalty_signed_t out[GZ_CH_MAX_PENALTY];
    const sim_pf_t *pf;
    gz_ch_state_t st;
    uint8_t secret[32];
    uint32_t n = 0, i;
    uint64_t r = two_payments_revoked();
    pf = pf_of(&S.member, r);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    st = pf->state;
    for (i = 0; i < S.member.n_saves; i++)
        if ((S.member.saves[i].records & GZ_CHE_REC_S3) && S.member.saves[i].s3_n == r)
            memcpy(secret, S.member.saves[i].s3_secret, 32);
    CHECK(gz_sg_ch_penalties(S.w.member.sg, S.w.member.h, &st, secret, out, &n) == GZ_SG_OK && n == 14);
    secret[3] ^= 1;
    CHECK(gz_sg_ch_penalties(S.w.member.sg, S.w.member.h, &st, secret, out, &n) == GZ_SG_E_SECRET && n == 0);
    secret[3] ^= 1;
    CHECK(gz_sg_ch_penalties(S.w.host.sg, S.w.host.h, &st, secret, out, &n) == GZ_SG_E_KIND);
    st.funding_txid[0] ^= 1;
    CHECK(gz_sg_ch_penalties(S.w.member.sg, S.w.member.h, &st, secret, out, &n) == GZ_SG_E_OUTPOINT);
    st = pf->state;
    st.penalty_rate = 9999;   /* below htlc_protect_rate: outside the profile */
    CHECK(gz_sg_ch_penalties(S.w.member.sg, S.w.member.h, &st, secret, out, &n) != GZ_SG_OK);
    st.penalty_rate = 20000;  /* above it: outside the profile too (its rates are fixed, 10.3a) */
    CHECK(gz_sg_ch_penalties(S.w.member.sg, S.w.member.h, &st, secret, out, &n) != GZ_SG_OK && n == 0);
    st = pf->state;
    st.W = 28;                /* too short for the locks (exit.md 5.4) */
    CHECK(gz_sg_ch_penalties(S.w.member.sg, S.w.member.h, &st, secret, out, &n) != GZ_SG_OK && n == 0);
    sim_free(&S);
}
#endif

/* ---- SIM-CH-5a: the profile's edges (rule 22, PENALTY_RATE) ---- */
static void sim_ch_5a(void)
{
    static gz_ch_penalty_t pen[GZ_CH_MAX_PENALTY];
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint8_t secret[32], point[33];
    uint64_t base, to_local[2] = {2800, 1000};
    uint32_t np = 0, k;
    CHECK(chw_init(&S.w, ctx));
    CHECK(gz_sg_ch_host_secret(S.w.host.sg, secret, point) == GZ_SG_OK);
    /* (a), (b): one rung at penalty_rate; the market at 5 and at 20 sat/vB */
    chw_state(&S.w, &st, 300000);
    memcpy(st.pcp_host, point, 33);
    memcpy(st.pcp_member, point, 33);
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK && np == 4);
    if (!GZ_CH_RULE(GZ_CH_RULE_PENALTY_RATE)) {
        /* (a) the rung at r_min: at a market of 5 sat/vB for all of W it is
         * never mined, and the host's delayed path takes the to_local */
        CHECK(pen[0].fee * 1000 < 5000 * pen[0].vsize);
        chw_free(&S.w);
        return;
    }
    CHECK(pen[0].fee == fee_at(10000, pen[0].vsize));
    CHECK(pen[0].fee * 1000 >= 5000 * pen[0].vsize);    /* (a) at 5 sat/vB: rung 0 mined */
    CHECK(pen[0].fee * 1000 < 20000 * pen[0].vsize);    /* (b) at 20 sat/vB rung 0 is late ... */
    CHECK(pen[1].fee * 1000 >= 20000 * pen[1].vsize && pen[1].lock == 39);   /* ... and rung 1 takes it from block 39 */
    CHECK(pen[3].fee * 1000 < 250000 * pen[3].vsize);   /* above 200 sat/vB all of W: late, the stated residual */
    /* (d) a small revoked to_local: rung 0 is never dropped, and pays at
     * most half the value (owner, 2026-12-17) */
    chw_state(&S.w, &st, 1000);
    memcpy(st.pcp_host, point, 33);
    memcpy(st.pcp_member, point, 33);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    base = c.host_main;
    for (k = 0; k < 2; k++) {
        chw_state(&S.w, &st, 1000 + base - to_local[k]);
        memcpy(st.pcp_host, point, 33);
        memcpy(st.pcp_member, point, 33);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK && c.host_main == to_local[k]);
        CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK && np == 1);
        CHECK(pen[0].target == 0 && pen[0].spent.value == to_local[k]);
        if (k == 0) {
            /* 1,450 would be above half of 2,800: half, about 9.7 sat/vB */
            CHECK(pen[0].fee == 1400 && pen[0].tx.out[0].value == 1400);
            CHECK(pen[0].fee * 1000 >= 9000 * pen[0].vsize);
        } else {
            CHECK(pen[0].fee == 500 && pen[0].tx.out[0].value == 500);   /* half (10.3a) */
            CHECK(pen[0].fee * 1000 >= 3000 * pen[0].vsize);   /* about 3.4 sat/vB: mined at a market of 3 */
        }
    }
    chw_free(&S.w);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    sim_ch_5();
    refusals();
    sim_ch_5a();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_PENALTY_RATE: sim_ch_5a(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

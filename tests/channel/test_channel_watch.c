/* The member's penalty file (gazpacho/channel_watch.h; docs/SLICE-2-PLAN.md
 * SL2-E1a) loaded from the two-party simulator's S3 batches (sim_channel.h).
 * Built on tentative owner decisions (2026-12-07).
 *
 * The simulator opens the gate (a design-2 factory that passed it) to run
 * payments; nothing in the program opens it. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_watch.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static gz_chw_file_t F;

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x77;
    gz_ch_sha256(pre, 32, h);
}

static void load_file(void)
{
    uint32_t i;
    gz_chw_init(&F, S.w.funding_txid, 0);
    for (i = 0; i < S.member.n_pf; i++)
        CHECK(gz_chw_add(&F, S.member.pf[i].n, S.member.pf[i].pen, S.member.pf[i].count) == GZ_CHW_OK);
    CHECK(F.n_entries == S.member.n_pf);
}

static const sim_pf_t *pf_of(uint64_t n)
{
    uint32_t i;
    for (i = 0; i < S.member.n_pf; i++)
        if (S.member.pf[i].n == n) return &S.member.pf[i];
    return NULL;
}

/* The member holds 400,000; then two payments pending in the host's
 * commitment n (one each way); then n revoked. Returns n. */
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
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.other_revoked >= n);
    return n;
}

static void w2_file(void)
{
    static gz_ch_penalty_signed_t p[GZ_CH_MAX_PENALTY];
    const sim_pf_t *pf;
    uint32_t n0, i;
    uint64_t n;
    n = two_payments_revoked();
    pf = pf_of(n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    load_file();
    n0 = F.n_pen;
    for (i = 0; i < S.member.n_pf; i++)
        CHECK(gz_chw_add(&F, S.member.pf[i].n, S.member.pf[i].pen, S.member.pf[i].count) == GZ_CHW_OK);
    CHECK(F.n_pen == n0 && F.n_entries == S.member.n_pf);
    memcpy(p, pf->pen, sizeof p);
    p[0].raw[10] ^= 1;
    CHECK(gz_chw_add(&F, n, p, pf->count) == GZ_CHW_E_CONFLICT);
    p[0].raw[10] ^= 1;
    CHECK(gz_chw_add(&F, n + 100, p, pf->count) == GZ_CHW_E_CONFLICT);   /* same commitment, other n */
    CHECK(gz_chw_add(&F, n + 100, p + 1, pf->count - 1) == GZ_CHW_E_ARG); /* no to_local first */
    p[1].target = 0;
    CHECK(gz_chw_add(&F, n + 100, p, pf->count) == GZ_CHW_E_ARG);         /* two to_locals */
    CHECK(F.n_pen == n0);
    /* fill: the room check says no before an add could fail */
    gz_chw_init(&F, S.w.funding_txid, 0);
    for (i = 0; gz_chw_room(&F, 1); i++) {
        uint32_t k;
        for (k = 0; k < GZ_CH_MAX_PENALTY; k++) {
            p[k] = pf->pen[k < pf->count ? k : 1];
            memset(p[k].prev_txid, 0, 32);
            p[k].prev_txid[0] = (uint8_t)i;
            p[k].prev_txid[1] = (uint8_t)(i >> 8);
            p[k].target = k == 0 ? 0 : 1;
        }
        CHECK(gz_chw_add(&F, i, p, GZ_CH_MAX_PENALTY) == GZ_CHW_OK);
    }
    CHECK(i == GZ_CHW_MAX_PEN / GZ_CH_MAX_PENALTY);
    CHECK(!gz_chw_room(&F, 1));
    /* an add past the room is refused, never written over */
    for (uint32_t k = 0; k < GZ_CH_MAX_PENALTY; k++) {
        p[k].prev_txid[0] = (uint8_t)i;
        p[k].prev_txid[1] = (uint8_t)(i >> 8);
    }
    CHECK(gz_chw_add(&F, i, p, GZ_CH_MAX_PENALTY) == GZ_CHW_E_FULL && F.n_entries == i);
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    w2_file();
    secp256k1_context_destroy(ctx);
    return check_done();
}

/* The host's own latest commitment, read back ready to publish (gazpacho/channel_hostpub.h; HOST-RECOVERY.md), in the
 * two-party simulator with the real signer. Each mutant of tests/node/mutants.d/host-recovery.txt is named beside the assertion
 * that kills it. */
#include "gazpacho/channel_hostpub.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <secp256k1_schnorrsig.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static gz_chhp_t R;
static gz_chhp_scratch_t SC;

static int nonzero(const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n--) if (*b++) return 1;
    return 0;
}

static gz_chhp_err_t rd(uint64_t guard) { return gz_chhp_read(S.host.e, S.w.spk, guard, &R, &SC); }

static void pay(uint64_t amount, uint8_t k, uint32_t cltv, int settle)
{
    uint8_t pre[32] = { 0 }, h[32];
    pre[0] = k; pre[3] = 0x4d;
    gz_ch_sha256(pre, 32, h);
    CHECK(sim_call_add(&S, &S.host, amount, h, cltv) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    if (!settle) return;
    CHECK(sim_call_fulfill(&S, &S.member, S.host.e->p.next_id - 1u, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
}

/* What came back is the host's true latest commitment, byte for byte, and valid on chain. */
static void check_own(void)
{
    static gz_ch_commit_t c;
    static uint8_t bare[GZ_CHHP_MAX_TX];
    const gz_che_persist_t *p = &S.host.e->p;
    size_t bl;
    CHECK(gz_ch_build_commitment(ctx, &p->own_state, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(R.present && R.own_n == p->own_n && R.secrets_below == p->own_n);
    CHECK(memcmp(R.own_txid, c.txid, 32) == 0);
    CHECK(gz_ch_tx_serialize(&c.tx, 0, bare, sizeof bare, &bl) == GZ_CH_OK);
    CHECK(R.len == bl + 68u && memcmp(R.tx, bare, 4) == 0 && R.tx[4] == 0 && R.tx[5] == 1 &&
          memcmp(R.tx + 6, bare + 4, bl - 8u) == 0 && memcmp(R.tx + R.len - 4, bare + bl - 4, 4) == 0);
    CHECK(R.tx[R.len - 70] == 1 && R.tx[R.len - 69] == 64);
    CHECK(chw_spends(&S.w, &p->own_state, GZ_CH_SIDE_HOST, R.tx + R.len - 68, CHW_FUNDING));
    CHECK(c.kind[R.local_vout] == GZ_CH_OUT_TO_LOCAL && R.local_value == c.host_main && R.local_value != 0);
    CHECK(R.local_delay == p->own_state.W);                /* W, not W_host. Kills chhp-delay. */
    CHECK(R.balance == p->own_state.member_balance && R.n_payments == c.n_untrimmed);
}

static void test_latest(void)
{
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_E_NONE && !nonzero(&R, sizeof R));
    CHECK(sim_open(&S));
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK);
    CHECK(R.own_n == 0 && R.n_payments == 0);
    check_own();
    CHECK(R.n_theirs == 1 && !R.theirs[0].revoked);
    pay(400000, 1, 700, 1);
    pay(60000, 2, 720, 0);
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK);
    CHECK(R.own_n >= 2 && R.balance == 400000 && R.n_payments == 1);
    check_own();
    /* the member's: the latest, and the one before it, revoked */
    CHECK(R.n_theirs == 2 && !R.theirs[0].revoked && R.theirs[1].revoked);   /* Kills chhp-prev-unrevoked. */
    CHECK(memcmp(R.theirs[0].txid, S.member.e->p.own_txid, 32) == 0);
    CHECK(memcmp(R.theirs[1].txid, S.member.e->p.own_revoked_txid, 32) == 0);
    {
        static gz_ch_commit_t m;
        CHECK(gz_ch_build_commitment(ctx, &S.member.e->p.own_state, GZ_CH_SIDE_MEMBER, &m) == GZ_CH_OK);
        CHECK(m.kind[R.theirs[0].vout] == GZ_CH_OUT_TO_REMOTE);
        CHECK(R.theirs[0].value == m.host_main);           /* the host's part. Kills chhp-theirs-output. */
        CHECK(m.n_untrimmed == 1 && R.theirs[0].n_payments == 1);   /* not in it: the payment. Kills chhp-theirs-payments. */
    }
    CHECK(!R.stopped && !R.behind);
    S.host.e->p.stopped = 1;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.stopped && !R.behind);
    S.host.e->p.stopped = 0;
    S.host.e->p.behind = 1;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.behind && !R.stopped);
    S.host.e->p.behind = 0;
}

static void test_refused(void)
{
    gz_che_persist_t *p = &S.host.e->p;
    uint8_t spk[34];
    uint64_t n = p->own_n;
    /* the guard knows a later one: this one's secret may be out (H22) */
    CHECK(rd(n + 1) == GZ_CHHP_OK && R.own_n == n && R.secrets_below == n + 1);   /* Kills chhp-guard. */
    CHECK(rd(n) == GZ_CHHP_OK && R.secrets_below == n);
    CHECK(rd(n - 1) == GZ_CHHP_OK && R.secrets_below == n);
    /* a signature that is not this commitment's; the member's are still told */
    p->own_sig[7] ^= 1;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_E_SIG && !R.present && R.len == 0 && !nonzero(R.tx, sizeof R.tx));   /* Kills chhp-sig. */
    CHECK(R.n_theirs == 2);
    p->own_sig[7] ^= 1;
    /* another output's key */
    memcpy(spk, S.w.payout, 34);
    CHECK(gz_chhp_read(S.host.e, spk, GZ_CHE_NONE, &R, &SC) == GZ_CHHP_E_SIG);
    memcpy(spk, S.w.spk, 34);
    spk[1] = 0x21;
    CHECK(gz_chhp_read(S.host.e, spk, GZ_CHE_NONE, &R, &SC) == GZ_CHHP_E_SIG);
    /* a state other than the recorded one */
    p->own_txid[0] ^= 1;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_E_STATE);             /* Kills chhp-txid. */
    p->own_txid[0] ^= 1;
    p->own_state.member_balance--;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_E_STATE);
    p->own_state.member_balance++;
    /* recorded as the revoked one too */
    {
        uint8_t was[32];
        memcpy(was, p->own_revoked_txid, 32);
        memcpy(p->own_revoked_txid, p->own_txid, 32);
        CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_E_STATE);         /* Kills chhp-revoked-txid. */
        memcpy(p->own_revoked_txid, was, 32);
    }
    /* a member's commitment that does not rebuild is not listed */
    p->prev_txid[0] ^= 1;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 1);   /* Kills chhp-theirs-txid. */
    p->prev_txid[0] ^= 1;
    /* before the member's secret arrives, the one before is still the member's to publish */
    p->other_revoked--;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 2 && !R.theirs[1].revoked);   /* Kills chhp-prev-revoked. */
    p->other_revoked++;
    /* one signed and taken back */
    p->held_n = p->other_n; p->held_state = p->other_state; memcpy(p->held_txid, p->other_txid, 32);
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 3 && !R.theirs[2].revoked);   /* Kills chhp-held. */
    p->held_n = p->other_revoked;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 3 && R.theirs[2].revoked);
    p->held_n = GZ_CHE_NONE;
    /* the member's engine is not the host's */
    CHECK(gz_chhp_read(S.member.e, S.w.spk, GZ_CHE_NONE, &R, &SC) == GZ_CHHP_E_ARG);   /* Kills chhp-role. */
    CHECK(gz_chhp_read(S.host.e, NULL, GZ_CHE_NONE, &R, &SC) == GZ_CHHP_E_ARG);
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK);
    check_own();
    CHECK(!nonzero(&SC, sizeof SC));
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!ctx) return 1;
    test_latest();
    test_refused();
    secp256k1_context_destroy(ctx);
    return check_done();
}

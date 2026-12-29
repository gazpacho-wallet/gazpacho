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

/* One version of the member's commitment as the host signed it, and the host's part on it. */
typedef struct {
    gz_ch_state_t st;
    uint8_t txid[32];
    uint32_t vout, n_payments;
    uint64_t value;
} ver_t;

static void ver_take(ver_t *v)
{
    static gz_ch_commit_t m;
    const gz_che_persist_t *p = &S.host.e->p;
    uint32_t i;
    memset(v, 0, sizeof *v);
    v->st = p->other_state;
    memcpy(v->txid, p->other_txid, 32);
    CHECK(gz_ch_build_commitment(ctx, &v->st, GZ_CH_SIDE_MEMBER, &m) == GZ_CH_OK && memcmp(m.txid, v->txid, 32) == 0);
    for (i = 0; i < m.tx.n_out && m.kind[i] != GZ_CH_OUT_TO_REMOTE; i++) { }
    CHECK(i < m.tx.n_out);
    v->vout = i;
    v->value = m.tx.out[i].value;
    v->n_payments = m.n_untrimmed;
}

/* Where the list has it: its place, or GZ_CHHP_MAX_THEIRS; told with the host's own output and value on it. */
static uint32_t ver_at(const ver_t *v)
{
    uint32_t i, at = GZ_CHHP_MAX_THEIRS, n = 0;
    for (i = 0; i < R.n_theirs; i++)
        if (memcmp(R.theirs[i].txid, v->txid, 32) == 0) {
            at = i;
            n++;
            CHECK(R.theirs[i].vout == v->vout && R.theirs[i].value == v->value && R.theirs[i].n_payments == v->n_payments);
        }
    CHECK(n <= 1);
    return at;
}

static void offer(uint64_t amount, uint8_t k)
{
    uint8_t pre[32] = { 0 }, h[32];
    pre[0] = k; pre[3] = 0x4e;
    gz_ch_sha256(pre, 32, h);
    CHECK(sim_call_add(&S, &S.host, amount, h, 700) == GZ_CHE_OK);
}

/* HH-35c (rev443g M-1): every version of a member commitment the host signed and took back is known to it, whole.
 * rev443g's own honest history, "two refused in one signed batch, the refusals apart" (test_channel_refusals'
 * RARcmmmmhchc): v1 holds three payments, v2 two, v3 one; the member holds the host's signature for each and may
 * publish any of them until it revokes that number. The middle one, v2, was saved nowhere. */
static void test_versions(void)
{
    static ver_t v[3];
    const gz_che_persist_t *p;
    uint64_t n;
    uint32_t i;
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;   /* L4: it refuses a payment above it */
    CHECK(sim_open(&S));
    pay(50000, 1, 700, 1);
    p = &S.host.e->p;
    n = p->other_n + 1;
    offer(70000, 11);
    offer(5000, 12);
    offer(70000, 13);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    ver_take(&v[0]);
    for (i = 0; i < 4; i++) CHECK(sim_deliver(&S, &S.member) == 0);
    CHECK(sim_deliver(&S, &S.host) == 0 && p->held_n == n && p->other_n == n - 1 && p->n_held_more == 0);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    ver_take(&v[1]);
    CHECK(sim_deliver(&S, &S.host) == 0 && p->held_n == n && p->other_n == n - 1);
    CHECK(p->n_held_more == 1 && memcmp(p->held_more[0].txid, v[1].txid, 32) == 0);   /* Kills chhp-ver-unkept, chhp-ver-uncounted. */
    /* with the host's own output on it, as the state the host signed has it. Kills chhp-ver-output, chhp-ver-payments. */
    CHECK(p->held_more[0].vout == v[1].vout && p->held_more[0].value == v[1].value && p->held_more[0].n_payments == 2);
    CHECK(memcmp(p->held_txid, v[0].txid, 32) == 0);                        /* the first stays the first */
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    ver_take(&v[2]);
    CHECK(v[0].n_payments == 3 && v[1].n_payments == 2 && v[2].n_payments == 1 && v[1].value != v[0].value &&
          v[1].value != v[2].value);
    /* all three are told, each with the host's part on it, none revoked: the member may publish any */
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 4);
    CHECK(ver_at(&v[2]) == 0 && ver_at(&v[0]) == 2);
    CHECK(ver_at(&v[1]) == 3);                                              /* Kills chhp-ver-unlisted. */
    CHECK(!R.theirs[2].revoked && !R.theirs[3].revoked);                    /* Kills chhp-ver-old-early. */
    /* a version with nothing of the host's on it is not listed, as the others are not */
    S.host.e->p.held_more[0].vout = GZ_CHE_VER_NO_OUTPUT;
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 3 && ver_at(&v[1]) == GZ_CHHP_MAX_THEIRS);   /* Kills chhp-ver-no-output. */
    S.host.e->p.held_more[0].vout = v[1].vout;
    /* across a restart of the host, from what it saved */
    CHECK(sim_restart(&S, &S.host));
    p = &S.host.e->p;
    CHECK(p->n_held_more == 1 && rd(GZ_CHE_NONE) == GZ_CHHP_OK && R.n_theirs == 4 && ver_at(&v[1]) == 3 &&
          !R.theirs[3].revoked);
    CHECK(sim_reconnect(&S) == 0 && sim_sync(&S) == 0 && !p->failed && !S.member.e->p.failed);
    /* the member revokes the number: every version of it is an old state from then on, and still known */
    pay(5000, 14, 700, 1);
    CHECK(p->other_revoked != GZ_CHE_NONE && p->other_revoked >= n && p->held_n == n && p->n_held_more == 1);
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK);
    CHECK(ver_at(&v[0]) < R.n_theirs && R.theirs[ver_at(&v[0])].revoked);
    CHECK(ver_at(&v[1]) < R.n_theirs && R.theirs[ver_at(&v[1])].revoked);   /* Kills chhp-ver-old-never. */
    CHECK(sim_restart(&S, &S.host));
    CHECK(rd(GZ_CHE_NONE) == GZ_CHHP_OK && ver_at(&v[1]) < R.n_theirs && R.theirs[ver_at(&v[1])].revoked);
    check_own();
    sim_free(&S);
}

/* The versions kept are bounded, and the bound is a rule: with no room for one more, nothing is taken back, the
 * signer is not asked and the channel fails with every version still known (D-449-1). A first take-back of another
 * number begins the list again. */
static void test_versions_full(void)
{
    static gz_che_persist_t was;
    gz_che_persist_t *p;
    uint64_t n;
    uint32_t i;
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;
    CHECK(sim_open(&S));
    pay(50000, 1, 700, 1);
    p = &S.host.e->p;
    n = p->other_n + 1;
    offer(70000, 21);
    offer(70000, 22);
    offer(70000, 23);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    for (i = 0; i < 4; i++) CHECK(sim_deliver(&S, &S.member) == 0);
    CHECK(sim_deliver(&S, &S.host) == 0 && p->held_n == n && p->n_held_more == 0);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    /* one place left: the second refusal's version takes it */
    p->n_held_more = GZ_CHE_MAX_HELD_MORE - 1u;
    CHECK(sim_deliver(&S, &S.host) == 0 && !p->failed && p->n_held_more == GZ_CHE_MAX_HELD_MORE);   /* Kills chhp-ver-bound-low. */
    CHECK(memcmp(p->held_more[GZ_CHE_MAX_HELD_MORE - 1u].txid, p->held_txid, 32) != 0 &&
          nonzero(p->held_more[GZ_CHE_MAX_HELD_MORE - 1u].txid, 32));
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    /* none left: the third refusal fails the channel, the latest version still the one signed */
    was = *p;
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_E_FAILED && p->failed);        /* Kills chhp-ver-unbounded. */
    CHECK(p->n_held_more == GZ_CHE_MAX_HELD_MORE && p->other_n == n && memcmp(p->other_txid, was.other_txid, 32) == 0);
    CHECK(memcmp(p->held_more, was.held_more, sizeof was.held_more) == 0);
    sim_free(&S);

    /* a version whose state does not rebuild to the txid the host signed is not what the member holds: it is
     * not taken back, and the channel fails */
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;
    CHECK(sim_open(&S));
    pay(50000, 1, 700, 1);
    p = &S.host.e->p;
    offer(70000, 24);
    offer(70000, 25);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    for (i = 0; i < 3; i++) CHECK(sim_deliver(&S, &S.member) == 0);
    CHECK(sim_deliver(&S, &S.host) == 0 && sim_call_commit(&S, &S.host) == GZ_CHE_OK && p->n_held_more == 0);
    p->other_txid[0] ^= 1;
    CHECK(sim_deliver(&S, &S.host) == GZ_CHE_E_FAILED && p->failed && p->n_held_more == 0);   /* Kills chhp-ver-unchecked. */
    CHECK(!nonzero(p->held_more, sizeof p->held_more));
    sim_free(&S);

    /* a number taken back for the first time: the versions of the one before are gone, as its first is */
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;
    CHECK(sim_open(&S));
    pay(50000, 1, 700, 1);
    p = &S.host.e->p;
    offer(70000, 31);
    offer(70000, 32);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    for (i = 0; i < 3; i++) CHECK(sim_deliver(&S, &S.member) == 0);
    CHECK(sim_deliver(&S, &S.host) == 0 && sim_call_commit(&S, &S.host) == GZ_CHE_OK);
    CHECK(sim_deliver(&S, &S.host) == 0 && sim_sync(&S) == 0 && !p->failed);
    CHECK(p->n_held_more == 1 && nonzero(p->held_more, sizeof p->held_more));
    pay(5000, 33, 700, 1);
    n = p->held_n;
    CHECK(p->other_revoked >= n && p->n_held_more == 1);
    offer(70000, 34);
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK && sim_sync(&S) == 0 && !p->failed);
    CHECK(p->held_n != GZ_CHE_NONE && p->held_n > n && p->n_held_more == 0);   /* Kills chhp-ver-not-begun. */
    CHECK(!nonzero(p->held_more, sizeof p->held_more));                     /* Kills chhp-ver-not-wiped. */
    /* a saved count past the bound is no state of this build; a full list is one */
    was = *p;
    was.n_held_more = GZ_CHE_MAX_HELD_MORE + 1u;
    {
        gz_che_t *e = calloc(1, sizeof *e);
        gz_che_config_t cfg = S.host.cfg;
        CHECK(e != NULL);
        if (e) {
            CHECK(gz_che_restore(e, &cfg, &was) == GZ_CHE_E_ARG);
            was.n_held_more = GZ_CHE_MAX_HELD_MORE;
            CHECK(gz_che_restore(e, &cfg, &was) == GZ_CHE_OK);              /* Kills chhp-ver-count-low. */
            /* the layout before CE-1 had no version to keep: one in it is no record of that layout */
            cfg.saved_pre_ce1 = 1;
            CHECK(gz_che_restore(e, &cfg, &was) == GZ_CHE_E_ARG);           /* Kills chhp-ver-pre-ce1. */
            cfg.saved_pre_ce1 = 0;
            /* nor is there a later version of no number */
            was.held_n = GZ_CHE_NONE;
            CHECK(gz_che_restore(e, &cfg, &was) == GZ_CHE_E_ARG);           /* Kills chhp-ver-no-number. */
            was.n_held_more = 0;
            CHECK(gz_che_restore(e, &cfg, &was) == GZ_CHE_OK);
            free(e);
        }
    }
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!ctx) return 1;
    test_latest();
    test_refused();
    test_versions();
    test_versions_full();
    secp256k1_context_destroy(ctx);
    return check_done();
}

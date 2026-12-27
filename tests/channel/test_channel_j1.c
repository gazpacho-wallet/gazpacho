/* J-1, the release journaled (CLAIM-SAFETY 9.7, spec/journal.md 9.2a), in the
 * channel engine and the two-party simulator (sim_channel.h): the member's
 * release saves the claim ladder for the host's latest commitment, signed,
 * in the S4 batch (GZ_CHE_REC_J1) before update_fulfill_htlc leaves; a
 * signer that refuses, or answers what cannot be a ladder, gives
 * GZ_CHE_E_SIGNER with nothing saved or sent (the payment is not released);
 * a crash at each action of the release leaves either no release or the
 * saved ladder. A state before CE-1 and a trimmed payment carry none. The
 * rungs are checked byte for byte by gz_ch_claim_raw_ok. */
#include "gazpacho/channel_engine.h"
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

/* An open channel with one payment to the member, committed both ways. */
static int pending(uint64_t amount, uint8_t pre[32], int k)
{
    uint8_t hs[32];
    hash_of(pre, hs, k);
    return sim_init(&S, ctx, 1, 1) && sim_open(&S) && sim_call_add(&S, &S.host, amount, hs, 700) == GZ_CHE_OK &&
           sim_sync(&S) == 0;
}

/* The ladder in `l` is the one gz_ch_claim_ladder builds for the payment on
 * the host's commitment `l->n` (`st`), every rung signed and opened by
 * `pre`. */
static int ladder_is(const gz_che_ladder_t *l, const gz_ch_state_t *st, const uint8_t pre[32])
{
    static gz_ch_commit_t c;
    static gz_ch_claim_rung_t r[GZ_CH_CLAIM_MAX_RUNGS];
    uint32_t n = 0, j;
    if (gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &c) != GZ_CH_OK || memcmp(c.txid, l->txid, 32) != 0)
        return 0;
    if (gz_ch_claim_ladder(ctx, st, &c, l->htlc, S.w.payout, 34, r, GZ_CH_CLAIM_MAX_RUNGS, &n) != GZ_CH_OK ||
        n != l->count || n == 0)
        return 0;
    for (j = 0; j < n; j++)
        if (!gz_ch_claim_raw_ok(ctx, &r[j], pre, l->rung[j].raw, l->rung[j].len)) return 0;
    return 1;
}

/* ---- the release saves the ladder first ---- */
static void j1_release(void)
{
    uint8_t pre[32];
    gz_ch_state_t st;
    uint64_t other_n;
    uint32_t saves, sent;
    CHECK(pending(50000, pre, 1));
    st = S.member.e->p.other_state;
    other_n = S.member.e->p.other_n;
    saves = S.member.n_saves;
    sent = S.member.n_sent;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    /* one batch, S4 and the ladder together, then the fulfil */
    CHECK(S.out.n == 2 && S.out.act[0].kind == GZ_CHE_ACT_SAVE &&
          (S.out.act[0].records & (GZ_CHE_REC_S4 | GZ_CHE_REC_J1)) == (GZ_CHE_REC_S4 | GZ_CHE_REC_J1) &&
          S.out.act[1].kind == GZ_CHE_ACT_SEND && S.out.act[1].msg.type == GZ_CHE_MSG_FULFILL);   /* Kills j1-no-flag */
    CHECK(S.member.n_saves == saves + 1 && S.member.n_sent == sent + 1);   /* Kills j1-ladder-own-state */
    CHECK(S.out.j1->id == 0 && S.out.j1->n == other_n && S.out.j1->htlc < st.n_htlcs);
    CHECK(memcmp(S.out.j1->hash, st.htlcs[S.out.j1->htlc].payment_hash, 32) == 0);
    CHECK(memcmp(S.out.j1->txid, S.member.e->p.other_txid, 32) == 0);   /* Kills j1-ladder-own-txid */
    CHECK(ladder_is(S.out.j1, &st, pre));   /* Kills j1-ladder-wrong-n */
    /* the round completes as before */
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
    /* the host releases nothing to a member: no ladder on its saves */
    CHECK((S.host.saves[S.host.n_saves - 1].records & GZ_CHE_REC_J1) == 0);
    sim_free(&S);
}

/* ---- gz_ch_claim_rung: each rung alone, the same bytes as the ladder's,
 * for amounts whose ladders run from one rung to many ---- */
static void j1_rung_builder(void)
{
    static gz_ch_commit_t c;
    static gz_ch_claim_rung_t r[GZ_CH_CLAIM_MAX_RUNGS], one;
    static const uint64_t amounts[] = {3000, 50000, 300000, 900000};
    uint8_t pre[32];
    uint32_t a, j, n, m, same = 0, total = 0, longest = 0;
    for (a = 0; a < sizeof amounts / sizeof amounts[0]; a++) {
        gz_ch_state_t st;
        CHECK(pending(amounts[a], pre, 20 + (int)a));
        st = S.member.e->p.other_state;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        n = 0;
        CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, S.w.payout, 34, r, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK && n >= 1);
        for (j = 0; j < n; j++) {
            m = 0;
            total++;
            same += gz_ch_claim_rung(ctx, &st, &c, 0, S.w.payout, 34, j, &one, &m) == GZ_CH_OK && m == n &&
                    memcmp(&one, &r[j], sizeof one) == 0;   /* Kills j1-rung-version, j1-rung-keep */
        }
        if (n > longest) longest = n;
        /* past the top: refused, zeroed */
        m = 7;
        CHECK(gz_ch_claim_rung(ctx, &st, &c, 0, S.w.payout, 34, n, &one, &m) == GZ_CH_E_ARG && m == 0 && one.n_rungs == 0);
        /* refused as the ladder is: a member commitment */
        CHECK(gz_ch_build_commitment(ctx, &S.member.e->p.own_state, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
        CHECK(gz_ch_claim_rung(ctx, &S.member.e->p.own_state, &c, 0, S.w.payout, 34, 0, &one, &m) == GZ_CH_E_ARG);
        sim_free(&S);
    }
    CHECK(total > 0 && same == total && longest >= 2);
}

/* ---- gz_ch_claim_raw_ok refuses anything but the signed rung ---- */
static void j1_raw_tamper(void)
{
    static gz_ch_commit_t c;
    static gz_ch_claim_rung_t r[GZ_CH_CLAIM_MAX_RUNGS];
    static gz_che_ladder_t l;
    uint8_t pre[32], bad[32], raw[GZ_CHE_RUNG_RAW + 1];
    gz_ch_state_t st;
    uint32_t n = 0, i, len, refused = 0;
    CHECK(pending(50000, pre, 2));
    st = S.member.e->p.other_state;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    l = *S.out.j1;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, l.htlc, S.w.payout, 34, r, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
    CHECK(n == l.count && n >= 2);
    len = l.rung[0].len;
    CHECK(gz_ch_claim_raw_ok(ctx, &r[0], pre, l.rung[0].raw, len));
    /* every single byte flipped: refused */
    for (i = 0; i < len; i++) {
        memcpy(raw, l.rung[0].raw, len);
        raw[i] ^= 0x01;
        refused += !gz_ch_claim_raw_ok(ctx, &r[0], pre, raw, len);
    }
    CHECK(refused == len);   /* Kills j1-raw-sig-unchecked */
    memcpy(raw, l.rung[0].raw, len);
    CHECK(!gz_ch_claim_raw_ok(ctx, &r[0], pre, raw, len - 1));   /* short */
    raw[len] = 0;
    CHECK(!gz_ch_claim_raw_ok(ctx, &r[0], pre, raw, len + 1));   /* long */
    memcpy(bad, pre, 32);
    bad[31] ^= 0x80;
    CHECK(!gz_ch_claim_raw_ok(ctx, &r[0], bad, l.rung[0].raw, len));   /* another secret */
    CHECK(!gz_ch_claim_raw_ok(ctx, &r[1], pre, l.rung[0].raw, len));   /* another rung */
    CHECK(!gz_ch_claim_raw_ok(ctx, &r[0], pre, NULL, len));
    sim_free(&S);
}

/* ---- the signer refuses, or answers what is no ladder: not released ---- */
static int bad_mode;
static int claims_bad(void *c, const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t secret[32],
                      gz_che_rung_t *out, uint32_t *count)
{
    int r;
    if (bad_mode == 0) return -1;   /* refused */
    r = simp_claims(c, st, n, htlc, secret, out, count);
    if (r) return r;
    switch (bad_mode) {
    case 1: *count = 0; break;
    case 2: *count = GZ_CH_CLAIM_MAX_RUNGS + 1; break;
    case 3: out[*count - 1].len = 0; break;
    case 4: out[0].len = GZ_CHE_RUNG_RAW + 1; break;
    default: break;
    }
    return 0;
}

static void j1_signer_refuses(void)
{
    uint8_t pre[32];
    uint32_t saves, sent;
    int mode;
    CHECK(pending(50000, pre, 3));
    saves = S.member.n_saves;
    sent = S.member.n_sent;
    S.member.e->cfg.signer.claims = claims_bad;
    for (mode = 0; mode <= 4; mode++) {
        bad_mode = mode;
        CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_SIGNER);   /* Kills j1-release-anyway */
        /* modes 1 and 3 kill j1-count-zero and j1-len-zero */
        CHECK(S.out.n == 0 && S.member.n_saves == saves && S.member.n_sent == sent);
        CHECK(S.member.e->p.own_state.member_balance == 0);
    }
    /* no storage for the ladder (out->j1 NULL): the same */
    S.member.e->cfg.signer.claims = simp_claims;
    S.out.j1 = NULL;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_SIGNER);   /* Kills j1-no-storage */
    CHECK(S.out.n == 0 && S.member.n_saves == saves && S.member.n_sent == sent && S.out.j1 == NULL);
    S.out.j1 = &S.j1;
    /* no port at all: the same */
    S.member.e->cfg.signer.claims = NULL;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_SIGNER);
    CHECK(S.out.n == 0 && S.member.n_saves == saves && S.member.n_sent == sent);
    /* the payment waits; a signer that signs releases it, ladder first */
    S.member.e->cfg.signer.claims = simp_claims;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(S.out.n == 2 && (S.out.act[0].records & GZ_CHE_REC_J1) && S.out.act[1].msg.type == GZ_CHE_MSG_FULFILL);
    CHECK(sim_sync(&S) == 0 && S.member.e->p.own_state.member_balance == 50000);
    sim_free(&S);
}

/* ... and past the release deadline (L8) it is failed back, as before J-1
 * (7.4): the cannot-release path, with no ladder and no secret sent. The
 * engine refuses the release and marks the payment to fail back; its
 * caller (the payment engine) sends the fail. */
static void j1_refused_then_l8(void)
{
    uint8_t pre[32];
    uint32_t i, saves, sent;
    int failed = 0;
    CHECK(pending(50000, pre, 4));
    S.member.e->cfg.signer.claims = claims_bad;
    bad_mode = 0;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_SIGNER);
    CHECK(!gz_che_must_fail_back(S.member.e, 0));   /* before L8: it waits */
    S.member.e->env.tip = S.member.e->cfg.host_stop_credit;   /* L8 reached */
    saves = S.member.n_saves;
    sent = S.member.n_sent;
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_E_REFUSED);
    CHECK(S.out.n == 0 && S.member.n_saves == saves && S.member.n_sent == sent);
    CHECK(gz_che_must_fail_back(S.member.e, 0));
    CHECK(sim_call_fail(&S, &S.member, 0) == GZ_CHE_OK);
    for (i = 0; i < S.out.n; i++) {
        CHECK(S.out.act[i].kind != GZ_CHE_ACT_SAVE || (S.out.act[i].records & GZ_CHE_REC_J1) == 0);
        CHECK(S.out.act[i].kind != GZ_CHE_ACT_SEND || S.out.act[i].msg.type != GZ_CHE_MSG_FULFILL);
        failed |= S.out.act[i].kind == GZ_CHE_ACT_SEND && S.out.act[i].msg.type == GZ_CHE_MSG_FAIL;
    }
    CHECK(failed);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_state.member_balance == 0 && S.host.e->p.own_state.member_balance == 0);
    sim_free(&S);
}

/* ---- no ladder applies: a trimmed payment, a state before CE-1 ---- */
static void j1_none(void)
{
    static gz_ch_commit_t c;
    gz_che_persist_t *saved = calloc(1, sizeof *saved);
    gz_che_config_t cfg;
    uint8_t pre[32];
    uint32_t k;
    CHECK(saved != NULL);
    if (!saved) return;
    /* trimmed on the host's commitment: S4 alone, as before (UNPROTECTED_MAX counts it) */
    CHECK(pending(1000, pre, 5));
    CHECK(gz_ch_build_commitment(ctx, &S.member.e->p.other_state, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    for (k = 0; k < S.member.e->p.other_state.n_htlcs; k++) CHECK(c.trimmed[k]);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(S.out.n == 2 && S.out.act[0].records == GZ_CHE_REC_S4 && S.out.act[1].msg.type == GZ_CHE_MSG_FULFILL);
    /* Kills j1-trimmed-signed (above: refused, never released) */
    sim_free(&S);
    /* a state saved before CE-1 (legacy, no D): S4 alone */
    CHECK(pending(50000, pre, 6));
    *saved = *sim_last(&S.member);
    saved->own_state.claim_delay = saved->other_state.claim_delay = 0xA5A5;
    saved->prev_state.claim_delay = saved->held_state.claim_delay = 0xA5A5;
    cfg = S.member.cfg;
    cfg.saved_pre_ce1 = 1;
    {
        gz_che_env_t env = S.member.e->env;   /* the wallet's knowledge outlives the engine (sim_restart) */
        CHECK(gz_che_restore(S.member.e, &cfg, saved) == GZ_CHE_OK);
        gz_che_set_env(S.member.e, &env);
    }
    CHECK(S.member.e->p.other_state.claim_delay == GZ_CH_CLAIM_DELAY_LEGACY);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);   /* Kills j1-legacy-signed */
    CHECK(S.out.n == 2 && S.out.act[0].records == GZ_CHE_REC_S4);
    sim_free(&S);
    free(saved);
}

/* ---- a crash at each action of the release, then a restart from the
 * journal: before the save nothing is released (and a new call journals
 * the ladder again); after it, the saved batch holds the ladder and the
 * fulfil is sent again on reconnection ---- */
static void j1_crash(void)
{
    uint8_t pre[32];
    long at;
    for (at = 0; at <= 2; at++) {
        uint32_t saves;
        CHECK(pending(50000, pre, 7 + (int)at));
        saves = S.member.n_saves;
        S.member.crash_at = S.member.acts + at;
        CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
        if (at < 2) CHECK(S.member.crashed);
        S.member.crash_at = -1;   /* at 2: past the release's two actions, no crash (the control) */
        if (at == 0) {
            /* before the save: no batch, no fulfil */
            CHECK(S.member.n_saves == saves && S.host.in.head == S.host.in.tail);
        } else {
            /* the batch is saved with the ladder, whatever was sent */
            CHECK(S.member.n_saves == saves + 1);
            CHECK((S.member.saves[saves].records & (GZ_CHE_REC_S4 | GZ_CHE_REC_J1)) ==
                  (GZ_CHE_REC_S4 | GZ_CHE_REC_J1));   /* Kills j1-no-flag */
        }
        if (S.member.crashed) {
            CHECK(sim_restart(&S, &S.member));
            CHECK(sim_reconnect(&S) == 0);
        }
        if (at == 0) {
            CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
            CHECK((S.member.saves[S.member.n_saves - 1].records & GZ_CHE_REC_J1) != 0);
        }
        CHECK(sim_sync(&S) == 0);
        CHECK(S.member.e->p.own_state.member_balance == 50000 && S.host.e->p.own_state.member_balance == 50000);
        sim_free(&S);
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    j1_release();
    j1_rung_builder();
    j1_raw_tamper();
    j1_signer_refuses();
    j1_refused_then_l8();
    j1_none();
    j1_crash();
    secp256k1_context_destroy(ctx);
    return check_done();
}

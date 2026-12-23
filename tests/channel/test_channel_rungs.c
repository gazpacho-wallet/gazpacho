/* The member's claim ladder on the host's commitment (CLAIM-SAFETY.md 5.1,
 * piece CE-4; spec/channel.md 5.5): vector V-CH-15 from
 * tests/channel/vectors.txt (tools/channel-vectors.py, the Python reference
 * signs: no C code outside signer/ signs), the schedule's numbers, SG-2's
 * whole-ladder check against each way a ladder can be wrong, and CS-15's
 * unit check. Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers.
 *
 * Built twice: test_channel_rungs, every check; test_channel_off36, the
 * library compiled with CE-4's lock rule off (GZ_CH_RULE_CLAIM_LOCKS), which
 * asserts the loss: every rung valid at once, so whoever holds the ladder can
 * broadcast the top rung first and burn the payment. */
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "vec.h"

static secp256k1_context *ctx;
static uint8_t payout[GZ_CH_MAX_SCRIPT];
static size_t payout_len;
static gz_ch_claim_rung_t R[GZ_CH_CLAIM_MAX_RUNGS];

/* The host commitment of case `name` and its state. */
static int host_commit(const char *name, gz_ch_state_t *st, gz_ch_commit_t *c)
{
    return vec_case(name, "host", st) && gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, c) == GZ_CH_OK;
}

#if GZ_CH_RULE_OFF == 0

static gz_ch_claim_rung_t R2[GZ_CH_CLAIM_MAX_RUNGS];

/* The preimage of payment `i` of case `name` (its byte, repeated). */
static void preimage(const char *name, uint32_t i, uint8_t pre[32])
{
    static vec_words_t o;
    char buf[VEC_LINE], *item, *save = NULL;
    size_t l;
    uint32_t k = 0;
    memset(pre, 0, 32);
    for (l = 0; l < vec_n; l++)
        if (vec_is(l, &o, 15, "case", name) && strcmp(o.w[2], "host") == 0) break;
    if (l == vec_n) exit(2);
    snprintf(buf, sizeof buf, "%s", o.w[6]);
    for (item = strtok_r(buf, ",", &save); item; item = strtok_r(NULL, ",", &save), k++) {
        unsigned long long amt;
        unsigned cltv, p;
        char who;
        if (sscanf(item, "%llu:%u:%c:%u", &amt, &cltv, &who, &p) != 4) exit(2);
        if (k == i) {
            memset(pre, (int)p, 32);
            return;
        }
    }
    exit(2);
}

static uint64_t step152(void)
{
    return (GZ_CH_RELAY_RATE * 152u + 999u) / 1000u;   /* ceil(0.1 x 152) = 16 */
}

/* ---- V-CH-15: every rung of every payment the host offered in h1, h2 and
 * h24, byte for byte; the member's signature (made by the reference) put in
 * by gz_ch_claim_finalize gives the reference's signed form ---- */
static void v_ch_15(void)
{
    static vec_words_t o, s;
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    char last[16] = "";
    uint32_t last_i = 0xFFFFFFFFu, n = 0, lines = 0;
    size_t l, m;
    for (l = 0; l < vec_n; l++) {
        uint32_t i, j, nn;
        uint8_t sig[64], pre[32], sh[32];
        gz_ch_claim_rung_t r;
        if (!vec_is(l, &o, 13, "claim", NULL)) continue;
        lines++;
        i = (uint32_t)strtoul(o.w[2], NULL, 10);
        j = (uint32_t)strtoul(o.w[3], NULL, 10);
        nn = (uint32_t)strtoul(o.w[4], NULL, 10);
        if (strcmp(last, o.w[1]) != 0 || i != last_i) {
            snprintf(last, sizeof last, "%s", o.w[1]);
            last_i = i;
            CHECK(host_commit(o.w[1], &st, &c));
            CHECK(gz_ch_claim_ladder(ctx, &st, &c, i, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
            CHECK(n == nn);
            CHECK(gz_ch_claim_ladder_ok(R, n, c.txid, R[0].vout, st.htlcs[i].amount, st.claim_delay, payout,
                                        payout_len));
        }
        if (j >= n) {
            CHECK(0);
            continue;
        }
        r = R[j];
        CHECK(r.rung == j && r.n_rungs == nn && r.htlc == i);
        CHECK(r.vout == strtoul(o.w[5], NULL, 10));
        CHECK(r.lock == strtoul(o.w[6], NULL, 10) && r.tx.in[0].sequence == r.lock);
        CHECK(r.fee == strtoull(o.w[7], NULL, 10));
        CHECK(r.vsize == strtoull(o.w[8], NULL, 10));
        CHECK(vec_tx_is(&r.tx, 0, o.w[9]));
        CHECK(vec_txid_is(r.txid, o.w[10]));
        CHECK(vec_unhex(o.w[11], sh, 32) == 32 && memcmp(sh, r.sighash, 32) == 0);
        CHECK(vec_unhex(o.w[12], sig, 64) == 64);
        preimage(o.w[1], i, pre);
        CHECK(gz_ch_claim_finalize(ctx, &r, sig, pre) == GZ_CH_OK);
        for (m = 0; m < vec_n; m++)
            if (vec_is(m, &s, 5, "claimsigned", o.w[1]) && strtoul(s.w[2], NULL, 10) == i &&
                strtoul(s.w[3], NULL, 10) == j)
                break;
        CHECK(m < vec_n && vec_tx_is(&r.tx, 1, s.w[4]));
        /* the signed size is the size the fee was set from */
        {
            uint64_t vs = 0;
            CHECK(gz_ch_tx_vsize(&r.tx, &vs) == GZ_CH_OK && vs == r.vsize);
        }
        /* one rung's signature does not finalize another (each its own sighash) */
        if (j + 1 < n) {
            gz_ch_claim_rung_t r2 = R[j + 1];
            CHECK(gz_ch_claim_finalize(ctx, &r2, sig, pre) == GZ_CH_E_SIG && r2.tx.in[0].n_wit == 0);
        }
        /* a wrong secret: refused before the signature, nothing written */
        {
            gz_ch_claim_rung_t r3 = R[j];
            pre[5] ^= 1;
            CHECK(gz_ch_claim_finalize(ctx, &r3, sig, pre) == GZ_CH_E_ARG && r3.tx.in[0].n_wit == 0);   /* Kills ce4-fin-hash */
            pre[5] ^= 1;
            sig[10] ^= 1;
            CHECK(gz_ch_claim_finalize(ctx, &r3, sig, pre) == GZ_CH_E_SIG && r3.tx.in[0].n_wit == 0);
        }
    }
    /* h1 (1), h2 (1) and h24 (12): 14 ladders */
    CHECK(lines > 14 * 10);
}

/* ---- the schedule (CLAIM-SAFETY 5.1, 9.1 item 4): V = 152 at a P2TR payout;
 * fees 17, 33, 49, 65, 85, 127, then x1.5; each at least the one below plus
 * ceil(0.1 x V); none within that step of the top; the top p - 330; locks
 * 1 + 2j; rung counts 17, 29 and 34 for 10,000, 1,000,000 and 10,000,000
 * sat; every rung TRUC and within TRUC's 1,000-vB child limit ---- */
static void ce4_schedule(void)
{
    static gz_ch_commit_t c;
    static const uint64_t first[] = {17, 33, 49, 65, 85, 127, 191, 286};
    static const struct {
        uint64_t p;
        uint32_t n;
    } counts[] = {{10000, 17}, {1000000, 29}, {10000000, 34}};
    gz_ch_state_t st;
    uint32_t n, j, k;
    CHECK(GZ_CH_CLAIM_START_RATE == 110 && GZ_CH_CLAIM_KEEP == 330);
    CHECK(host_commit("h2", &st, &c) && st.htlcs[0].offered_by_host && st.htlcs[0].amount == 50000);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
    CHECK(n == 21 && R[0].vsize == 152);
    for (j = 0; j < 8; j++) CHECK(R[j].fee == first[j]);   /* Kills ce4-step */
    for (j = 0; j < n; j++) {
        const gz_ch_claim_rung_t *r = &R[j];
        CHECK(r->tx.version == 3 && r->tx.locktime == 0 && r->vsize <= 1000);   /* Kills ce4-version */
        CHECK(r->tx.n_in == 1 && memcmp(r->tx.in[0].txid, c.txid, 32) == 0 && r->tx.in[0].vout == r->vout);
        CHECK(c.kind[r->vout] == GZ_CH_OUT_HTLC && c.htlc[r->vout] == 0);
        CHECK(r->spent.value == 50000 + GZ_CH_HTLC_ANCHOR && r->spent.value == c.tx.out[r->vout].value);
        CHECK(r->tx.in[0].sequence == 1 + 2 * j && r->lock == 1 + 2 * j);   /* Kills ce4-lock */
        /* CS-15: every rung pays the member's payout script, the spent value less its fee */
        CHECK(r->tx.n_out == 1 && r->tx.out[0].len == payout_len &&
              memcmp(r->tx.out[0].script, payout, payout_len) == 0);
        CHECK(r->tx.out[0].value == r->spent.value - r->fee);
        CHECK(r->fee <= 50000 - 330);
        if (j > 0) CHECK(r->fee >= R[j - 1].fee + step152());
        if (j + 1 < n) CHECK(50000 - 330 - r->fee >= step152());
        CHECK(r->rate == r->fee * 1000u / 152u);
    }
    /* CS-15: the top rung's fee is p - 330 exactly; the member keeps 330 plus the host's 330 anchor */
    CHECK(R[n - 1].fee == 50000 - 330 && R[n - 1].tx.out[0].value == 660);   /* Kills ce4-keep */
    CHECK(R[n - 1].lock == 41 && R[n - 1].lock <= GZ_CH_CLAIM_DELAY_DEFAULT / 2);
    /* the rung counts: the payment's amount changed, the channel's funding with it */
    for (k = 0; k < sizeof counts / sizeof counts[0]; k++) {
        gz_ch_state_t s2 = st;
        s2.funding_amount += counts[k].p - s2.htlcs[0].amount;
        s2.htlcs[0].amount = counts[k].p;
        CHECK(gz_ch_build_commitment(ctx, &s2, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
        CHECK(n == counts[k].n && R[n - 1].fee == counts[k].p - 330);   /* Kills ce4-exact (10,000,000 sat: 34) */
        CHECK(R[n - 1].lock == 1 + 2 * (n - 1) && R[n - 1].lock <= 72);
        for (j = 0; j < 8; j++) CHECK(R[j].fee == first[j]);
        CHECK(gz_ch_claim_ladder_ok(R, n, c.txid, R[0].vout, counts[k].p, 0, payout, payout_len));
        /* cap: one short refused, nothing left behind */
        CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R2, n - 1, &j) == GZ_CH_E_ARG && j == 0);
        CHECK(R2[0].tx.n_in == 0);
        /* D = 36 (the least): 34 rungs do not fit 2 blocks apart; compressed, the top by D / 2 */
        if (counts[k].n == 34) {
            s2.claim_delay = GZ_CH_CLAIM_DELAY_MIN;
            CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R2, GZ_CH_CLAIM_MAX_RUNGS, &j) ==
                  GZ_CH_OK);
            CHECK(j == 34 && R2[0].lock == 1 && R2[33].lock == GZ_CH_CLAIM_DELAY_MIN / 2);
            for (j = 1; j < 34; j++) CHECK(R2[j].lock >= R2[j - 1].lock);
            CHECK(gz_ch_claim_ladder_ok(R2, 34, c.txid, R2[0].vout, counts[k].p, GZ_CH_CLAIM_DELAY_MIN, payout,
                                        payout_len));
            /* the same ladder judged at the default D: its locks fall short of 1 + 2j */
            CHECK(!gz_ch_claim_ladder_ok(R2, 34, c.txid, R2[0].vout, counts[k].p, 0, payout, payout_len));
        }
    }
    /* the largest amount still builds, within the rung room */
    {
        gz_ch_state_t s2 = st;
        s2.funding_amount = GZ_CH_MAX_AMOUNT;
        s2.htlcs[0].amount = GZ_CH_MAX_AMOUNT - 2000000;
        if (gz_ch_build_commitment(ctx, &s2, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK) {
            CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
            CHECK(n > 34 && n <= GZ_CH_CLAIM_MAX_RUNGS && R[n - 1].fee == s2.htlcs[0].amount - 330);
            for (j = 1; j < n; j++) CHECK(R[j].fee >= R[j - 1].fee + step152());
        }
    }
    /* gz_ch_claim_lock's edges */
    CHECK(gz_ch_claim_lock(0, 0, 0) == 0 && gz_ch_claim_lock(3, 3, 0) == 0 && gz_ch_claim_lock(0, 3, 1) == 0);
    /* 36 rungs fit 2 blocks apart under D = 144 (the top at 71 <= 72); 37 do not, and are compressed */
    CHECK(gz_ch_claim_lock(0, 1, 0) == 1 && gz_ch_claim_lock(35, 36, 0) == 71);
    CHECK(gz_ch_claim_lock(36, 37, 0) == 72);   /* the top at D / 2 exactly; Kills ce4-lock-fit, ce4-lock-compress */
    CHECK(gz_ch_claim_lock(18, 37, 0) == 1 + 18 * 71 / 36 && gz_ch_claim_lock(36, 37, 288) == 73);
}

/* CLAIM-SAFETY 9.7 CE-4: a rung within one step (ceil(0.1 x 152) = 16 sat)
 * of the top is left out, or the top would not replace it. The schedule's
 * rung 15 is 7,322 sat: at p = 7,662 the top is 7,332, 10 sat above it, so
 * 16 rungs (0 to 14, then the top); at p = 7,668 the top is 7,338, exactly
 * one step above, so 17. Both counts from tools/channel_ref.py's
 * claim_schedule (fix round 1 of #354, review B L-1). */
static void ce4_left_out(void)
{
    static const struct {
        uint64_t p;
        uint32_t n;
        uint64_t below_top;
    } cases[] = {{7661, 16, 4882}, {7662, 16, 4882}, {7667, 16, 4882}, {7668, 17, 7322}, {7669, 17, 7322}};
    gz_ch_commit_t c;
    gz_ch_state_t st;
    uint32_t n, k;
    CHECK(step152() == 16);
    CHECK(host_commit("h2", &st, &c) && st.htlcs[0].offered_by_host);
    for (k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        gz_ch_state_t s2 = st;
        s2.funding_amount += cases[k].p - s2.htlcs[0].amount;
        s2.htlcs[0].amount = cases[k].p;
        CHECK(gz_ch_build_commitment(ctx, &s2, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
        CHECK(n == cases[k].n);   /* Kills ce4-leftout */
        CHECK(R[n - 1].fee == cases[k].p - 330 && R[n - 2].fee == cases[k].below_top);
        CHECK(R[n - 1].fee - R[n - 2].fee >= step152());
        CHECK(gz_ch_claim_ladder_ok(R, n, c.txid, R[0].vout, cases[k].p, 0, payout, payout_len));
    }
}

/* ---- what gz_ch_claim_ladder refuses ---- */
static void ce4_refusals(void)
{
    static gz_ch_commit_t c, cm;
    gz_ch_state_t st, s2;
    uint32_t n = 7;
    CHECK(host_commit("h2", &st, &c));
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    /* the member's own commitment: no ladder there */
    CHECK(gz_ch_claim_ladder(ctx, &st, &cm, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG &&
          n == 0);
    /* a payment the member offered */
    CHECK(!st.htlcs[1].offered_by_host);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 1, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 2, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    /* a payout script out of 4 to 34 bytes */
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, 3, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, GZ_CH_MAX_SCRIPT + 1, R, GZ_CH_CLAIM_MAX_RUNGS, &n) ==
          GZ_CH_E_ARG);
    /* a claim delay the channel refuses: a state built before CE-1 (GZ_CH_CLAIM_DELAY_LEGACY, its host
     * HTLC-timeouts at nSequence 1) is not claim-safe, so it gets no ladder (#354, rev354d-a H1) */
    s2 = st;
    s2.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
    CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    /* another state than the commitment's: the output does not carry this amount */
    s2 = st;
    s2.htlcs[0].amount -= 1;
    CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);   /* Kills ce4-value */
    /* another payment hash: the output is not this leaf's tree */
    s2 = st;
    s2.htlcs[0].payment_hash[0] ^= 1;
    CHECK(gz_ch_claim_ladder(ctx, &s2, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) != GZ_CH_OK);
    CHECK(n == 0 && R[0].tx.n_in == 0);
    /* a trimmed payment: no output, no ladder */
    CHECK(host_commit("trim", &st, &c) && st.htlcs[0].offered_by_host);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    /* no arguments */
    CHECK(gz_ch_claim_ladder(NULL, &st, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, NULL, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_E_ARG);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, payout_len, R, 0, &n) == GZ_CH_E_ARG);
}

/* ---- SG-2's whole-ladder check (what the signer, a tower and the watcher
 * run before they sign or accept): each way a ladder can be wrong ---- */
static void sg2_ladder_ok(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint32_t n, j;
    uint64_t p;
    uint8_t txid[32];
    uint32_t vout;
    CHECK(host_commit("h2", &st, &c));
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
    p = st.htlcs[0].amount;
    memcpy(txid, c.txid, 32);
    vout = R[0].vout;
    CHECK(gz_ch_claim_ladder_ok(R, n, txid, vout, p, 0, payout, payout_len));
    CHECK(gz_ch_claim_ladder_ok(R, n, txid, vout, p, 144, payout, payout_len));
#define BAD(stmt)                                                                    \
    do {                                                                             \
        memcpy(R2, R, sizeof R2);                                                    \
        stmt;                                                                        \
        CHECK(!gz_ch_claim_ladder_ok(R2, n, txid, vout, p, 0, payout, payout_len)); \
    } while (0)
    j = 4;
    BAD(R2[j].tx.version = 2);                                  /* not TRUC; Kills ce4-ok-version */
    BAD(R2[j].tx.locktime = 1);
    BAD(R2[j].tx.in[0].sequence = R[j].lock - 1);               /* earlier than its schedule (CS-13); Kills ce4-ok-lock */
    BAD(R2[n - 1].tx.in[0].sequence = 1);                       /* the top valid at once */
    BAD(R2[j].tx.in[0].sequence = 0x80000000u | R[j].lock);     /* BIP 68 disabled */
    BAD(R2[j].tx.in[0].sequence = 0x00400000u | R[j].lock);     /* a time lock */
    BAD(R2[j].tx.out[0].script[10] ^= 1);                       /* another payout (CS-15); Kills ce4-ok-payout */
    BAD(R2[j].tx.out[0].len = (uint8_t)(payout_len - 1));
    BAD(R2[j].tx.n_out = 2);
    BAD(R2[j].tx.n_in = 2);
    BAD(R2[j].tx.in[0].vout = vout + 1);
    BAD(R2[j].tx.in[0].txid[0] ^= 1);
    BAD(R2[j].spent.value += 1);
    /* every rung's spent value and output understated alike (by 100 sat: the
     * top's output is 660): the stated fees look right, the real ones are
     * 100 sat more, the top's above p - 330 (review A L-1); Kills ce4-ok-in */
    CHECK(R[n - 1].tx.out[0].value == 660);
    BAD(for (unsigned u = 0; u < n; u++) {
        R2[u].spent.value -= 100;
        R2[u].tx.out[0].value -= 100;
    });
    BAD(R2[j].tx.out[0].value = R2[j].spent.value - (p - 330) - 1);   /* a fee above p - 330 (CS-15) */
    BAD(R2[j].tx.out[0].value = R2[j].spent.value + 1);               /* more out than in */
    BAD(R2[n - 1].tx.out[0].value += 1);                              /* the top short of p - 330 */
    BAD(R2[j].tx.out[0].value = R2[j].spent.value - (R[j - 1].fee + step152() - 1));   /* not a replacement */
    BAD(R2[0].tx.out[0].value = R2[0].spent.value - (step152() - 1));  /* below the relay floor */
    BAD(R2[j].vsize = 151);
    BAD(R2[0].vsize = 0);
    BAD(R2[j].rung = (uint8_t)(j + 1));
    BAD(R2[j].n_rungs = (uint8_t)(n + 1));
    BAD({
        gz_ch_claim_rung_t t = R2[3];
        R2[3] = R2[4];
        R2[4] = t;
    });
    /* critic round of #354 (LT-03): exact, not "at least". A later lock
     * than the schedule: the top past D / 2, or past D, would mature after
     * the host's timeout; Kills ce4-ok-lock */
    BAD(R2[j].tx.in[0].sequence = R2[j].lock = R[j].lock + 1);
    BAD(R2[n - 1].tx.in[0].sequence = R2[n - 1].lock = GZ_CH_CLAIM_DELAY_DEFAULT / 2 + 1);
    BAD(R2[n - 1].tx.in[0].sequence = R2[n - 1].lock = GZ_CH_CLAIM_DELAY_DEFAULT + 1);
    BAD(R2[j].tx.in[0].sequence = R[j].lock + 1);                     /* the nSequence alone */
    BAD(R2[j].lock += 2);                                             /* the stated lock not the nSequence; Kills ce4-ok-lockfield */
    /* each fee exactly f_j: one sat more on a middle rung still clears both
     * steps around it, but is not the schedule; Kills ce4-ok-fee */
    CHECK(R[j].fee + 1 >= R[j - 1].fee + step152() && R[j + 1].fee >= R[j].fee + 1 + step152());
    BAD(R2[j].tx.out[0].value -= 1);
    BAD(R2[j].tx.out[0].value += 1);
    BAD(R2[j].fee += 1);                                              /* the stated fee not the real one; Kills ce4-ok-feefield */
    BAD(R2[j].vsize += 1);                                            /* the stated size not the real one; Kills ce4-ok-vsizefield */
    /* a truncated ladder, consistent in itself (n_rungs n - 1, the locks of
     * n - 1 rungs): no top at p - 330; Kills ce4-ok-count */
    {
        uint32_t u;
        memcpy(R2, R, sizeof R2);
        for (u = 0; u < n - 1; u++) R2[u].n_rungs = (uint8_t)(n - 1);
        CHECK(gz_ch_claim_lock(n - 2, n - 1, 0) == R[n - 2].lock);   /* the same locks */
        CHECK(!gz_ch_claim_ladder_ok(R2, n - 1, txid, vout, p, 0, payout, payout_len));
    }
#undef BAD
    /* the size computed from the transaction, never the size a rung states
     * (LT-03): a ladder built for a 22-byte payout (a smaller size, so lower
     * fees), its outputs then pointed at the 34-byte payout with every stated
     * field kept. Each rung's stated fee and size agree with each other; the
     * real size is 152, so the fees are short of the schedule; Kills
     * ce4-ok-size */
    {
        uint32_t n2, u;
        CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, 22, R2, GZ_CH_CLAIM_MAX_RUNGS, &n2) == GZ_CH_OK);
        CHECK(R2[0].vsize < 152 && R2[0].fee < R[0].fee);
        CHECK(gz_ch_claim_ladder_ok(R2, n2, txid, vout, p, 0, payout, 22));
        for (u = 0; u < n2; u++) {
            R2[u].tx.out[0].len = (uint8_t)payout_len;
            memcpy(R2[u].tx.out[0].script, payout, payout_len);
        }
        CHECK(!gz_ch_claim_ladder_ok(R2, n2, txid, vout, p, 0, payout, payout_len));
    }
    /* the arguments: another outpoint, amount, payout, D, count */
    CHECK(!gz_ch_claim_ladder_ok(R, n, txid, vout + 1, p, 0, payout, payout_len));
    txid[1] ^= 1;
    CHECK(!gz_ch_claim_ladder_ok(R, n, txid, vout, p, 0, payout, payout_len));
    txid[1] ^= 1;
    CHECK(!gz_ch_claim_ladder_ok(R, n, txid, vout, p + 1, 0, payout, payout_len));
    CHECK(!gz_ch_claim_ladder_ok(R, n, txid, vout, 330, 0, payout, payout_len));
    CHECK(!gz_ch_claim_ladder_ok(R, n, txid, vout, p, 1, payout, payout_len));
    CHECK(!gz_ch_claim_ladder_ok(R, n, txid, vout, p, 0, payout, 3));
    CHECK(!gz_ch_claim_ladder_ok(R, n - 1, txid, vout, p, 0, payout, payout_len));
    CHECK(!gz_ch_claim_ladder_ok(R, 0, txid, vout, p, 0, payout, payout_len));
    CHECK(!gz_ch_claim_ladder_ok(R, GZ_CH_CLAIM_MAX_RUNGS + 1, txid, vout, p, 0, payout, payout_len));
    CHECK(!gz_ch_claim_ladder_ok(NULL, n, txid, vout, p, 0, payout, payout_len));
    /* D = 288: the same ladder (34 rungs or fewer fit 2 blocks apart under both) */
    CHECK(gz_ch_claim_ladder_ok(R, n, txid, vout, p, 288, payout, payout_len));
}

#endif

/* GZ_CH_RULE_CLAIM_LOCKS (CE-4): each rung above the first held back by its
 * own lock. Off, every rung is valid one block after the host's commitment,
 * so the first holder to act may broadcast the top: the member pays p - 330
 * where the lowest rung's 17 sat would have confirmed. */
static void rule_claim_locks(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint32_t n, j, valid_at_once = 0;
    CHECK(host_commit("h2", &st, &c));
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, payout, payout_len, R, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
    CHECK(n == 21);
    for (j = 0; j < n; j++)
        if (R[j].tx.in[0].sequence == 1) valid_at_once++;
    if (GZ_CH_RULE(GZ_CH_RULE_CLAIM_LOCKS)) {
        CHECK(valid_at_once == 1 && R[n - 1].tx.in[0].sequence == 41);
    } else {
        /* the loss, to the satoshi: the top at once instead of rung 0 */
        CHECK(valid_at_once == n);
        CHECK(R[n - 1].fee - R[0].fee == 50000 - 330 - 17);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("usage: %s vectors.txt\n", argv[0]);
        return 2;
    }
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    vec_load(argv[1]);
    payout_len = vec_unhex(vec_find2("chan", "claim_payout"), payout, sizeof payout);
    CHECK(payout_len == 34);
#if GZ_CH_RULE_OFF == 0
    v_ch_15();
    ce4_schedule();
    ce4_left_out();
    ce4_refusals();
    sg2_ladder_ok();
    rule_claim_locks();
#else
    if (GZ_CH_RULE_OFF == GZ_CH_RULE_CLAIM_LOCKS) rule_claim_locks();
    else CHECK(0);
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

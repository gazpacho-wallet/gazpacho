/* The HTLC transactions (spec/channel.md 5; SL2-B1b): vector V-CH-5 from
 * tests/channel/vectors.txt (tools/channel-vectors.py), and SIM-CH-19 at the
 * signature check (CN-12, CN-14). Built on tentative owner decisions
 * (2026-12-07).
 *
 * The signatures under other types are made by the Python reference: no
 * C code outside signer/ signs (tools/check-signer-boundary.sh).
 *
 * Built twice: test_channel_htlc, every check; test_channel_off5, the
 * library compiled with CN-12's rule off (GZ_CH_RULE_SIGHASH), which runs
 * the rule's scenario and asserts the loss. */
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "vec.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

static secp256k1_context *ctx;

/* The member's side of receiving a commitment_signed (9.3 step 2), as far
 * as this piece goes: it rebuilds its commitment and the HTLC transactions
 * and checks every host signature (CN-14); only then is commitment n
 * "completed". The update protocol (SL2-B4a1) replaces this. */
typedef struct {
    int completed;                   /* the highest completed number, -1 none */
    uint8_t txid[32];                /* the completed commitment's */
    uint8_t htlc_txid[GZ_CH_MAX_HTLC][32];
} member_t;

static gz_ch_err_t receive(member_t *m, int n, const gz_ch_state_t *st, const uint8_t (*sigs)[64], uint32_t n_sigs)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    uint32_t k, i;
    gz_ch_err_t e = gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, &c);
    if (e == GZ_CH_OK) e = gz_ch_build_htlc_txs(ctx, st, &c, h, GZ_CH_MAX_HTLC, &k);
    if (e == GZ_CH_OK) e = gz_ch_check_htlc_sigs(ctx, &c, h, k, sigs, n_sigs);
    if (e != GZ_CH_OK) return e;   /* nothing changes */
    m->completed = n;
    memcpy(m->txid, c.txid, 32);
    for (i = 0; i < k; i++) memcpy(m->htlc_txid[i], h[i].txid, 32);
    return GZ_CH_OK;
}

/* The case's commitment of `side` and its HTLC transactions. */
static int build(const char *name, const char *side, gz_ch_state_t *st, gz_ch_commit_t *c, gz_ch_htlc_tx_t *h,
                 uint32_t *n)
{
    return vec_case(name, side, st) && gz_ch_build_commitment(ctx, st, vec_side(side), c) == GZ_CH_OK &&
           gz_ch_build_htlc_txs(ctx, st, c, h, GZ_CH_MAX_HTLC, n) == GZ_CH_OK;
}

static int xverify(const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    secp256k1_pubkey p;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(ctx, &p, pub, 33) && secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &p) &&
           secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &x);
}

/* The host's signature on the member's first HTLC transaction of h2 under
 * `type` (hex), from the vectors. */
static int badsig(const char *type, uint8_t sig[64])
{
    static vec_words_t o;
    size_t i;
    for (i = 0; i < vec_n; i++)
        if (vec_is(i, &o, 6, "badsig", "h2") && strcmp(o.w[4], type) == 0) return vec_unhex(o.w[5], sig, 64) == 64;
    return 0;
}

#if GZ_CH_RULE_OFF == 0

/* ---- V-CH-5 ---- */
static void v_ch_5(void)
{
    static vec_words_t o, p;
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    size_t i, k;
    uint32_t n;
    int seen = 0, signed_seen = 0, children = 0;
    for (i = 0; i < vec_n; i++) {
        uint8_t sh[32], ys[64], xs[64];
        unsigned j;
        if (!vec_is(i, &o, 10, "htlc", NULL)) continue;
        j = (unsigned)strtoul(o.w[3], NULL, 10);
        CHECK(build(o.w[1], o.w[2], &st, &c, h, &n));
        CHECK(j < n);
        if (j >= n) continue;
        CHECK(h[j].vout == strtoul(o.w[4], NULL, 10));
        CHECK(vec_tx_is(&h[j].tx, 0, o.w[5]));
        CHECK(vec_txid_is(h[j].txid, o.w[6]));
        CHECK(vec_unhex(o.w[7], sh, 32) == 32 && memcmp(sh, h[j].sighash, 32) == 0);
        vec_unhex(o.w[8], ys, 64);
        vec_unhex(o.w[9], xs, 64);
        /* both signatures under SIGHASH_ALL: Y's by its per-commitment HTLC key, X's by its own */
        CHECK(gz_ch_htlc_sig_check(ctx, &h[j], c.remote_htlc, ys, 64) == GZ_CH_OK);
        CHECK(gz_ch_htlc_sig_check(ctx, &h[j], c.local_htlc, xs, 64) == GZ_CH_OK);
        CHECK(gz_ch_htlc_sig_check(ctx, &h[j], c.local_htlc, ys, 64) == GZ_CH_E_SIG);   /* the wrong key */
        /* 5.1's shape: v3, nSequence 1 (D on the host's HTLC-timeout, CE-1), lock time by kind, zero fee,
         * the broadcaster's 330-sat anchor */
        {
            const gz_ch_htlc_t *pay = &st.htlcs[h[j].htlc];
            const uint8_t *anchor_key = vec_side(o.w[2]) == GZ_CH_SIDE_HOST ? st.host.anchor : st.member.anchor;
            uint8_t spk[34];
            uint32_t want = (!h[j].is_success && vec_side(o.w[2]) == GZ_CH_SIDE_HOST) ? GZ_CH_CLAIM_DELAY_DEFAULT : 1;
            CHECK(h[j].tx.version == 3 && h[j].tx.n_in == 1 && h[j].tx.in[0].sequence == want && h[j].tx.n_out == 2);
            CHECK(h[j].tx.locktime == (h[j].is_success ? 0 : pay->cltv_expiry));
            CHECK(h[j].is_success == (pay->offered_by_host != (vec_side(o.w[2]) == GZ_CH_SIDE_HOST)));
            CHECK(h[j].tx.out[0].value == pay->amount && h[j].tx.out[1].value == 330);
            CHECK(h[j].spent.value == h[j].tx.out[0].value + h[j].tx.out[1].value);   /* fee 0 */
            CHECK(gz_ch_bip86_script(ctx, anchor_key, spk) == GZ_CH_OK && memcmp(h[j].tx.out[1].script, spk, 34) == 0);
            CHECK(memcmp(h[j].tx.in[0].txid, c.txid, 32) == 0 && h[j].tx.in[0].vout == h[j].vout);
        }
        seen++;
        /* the signed form */
        for (k = 0; k < vec_n; k++)
            if (vec_is(k, &p, 6, "htlcsigned", o.w[1]) && strcmp(p.w[2], o.w[2]) == 0 && strcmp(p.w[3], o.w[3]) == 0) {
                gz_ch_tx_t s;
                uint8_t pre[32];
                uint64_t vs;
                memset(pre, 0, 32);
                {   /* the preimage: 32 bytes of the byte in the case's payment spec */
                    gz_ch_state_t t;
                    uint8_t ph[32];
                    unsigned b;
                    vec_case(o.w[1], o.w[2], &t);
                    for (b = 0; b < 256; b++) {
                        memset(pre, (int)b, 32);
                        gz_ch_sha256(pre, 32, ph);
                        if (memcmp(ph, st.htlcs[h[j].htlc].payment_hash, 32) == 0) break;
                    }
                    CHECK(b < 256);
                }
                CHECK(gz_ch_htlc_finalize(ctx, &c, &h[j], ys, xs, h[j].is_success ? pre : NULL, &s) == GZ_CH_OK);
                CHECK(vec_tx_is(&s, 1, p.w[4]));
                CHECK(gz_ch_tx_vsize(&s, &vs) == GZ_CH_OK && vs == strtoull(p.w[5], NULL, 10));
                /* the witness's signatures carry 0x01 (CN-12) */
                CHECK(s.in[0].wit[0].len == 65 && s.in[0].wit[0].b[64] == 0x01 && s.in[0].wit[1].len == 65 &&
                      s.in[0].wit[1].b[64] == 0x01);
                /* the signatures swapped: Y's where X's goes */
                CHECK(gz_ch_htlc_finalize(ctx, &c, &h[j], xs, ys, h[j].is_success ? pre : NULL, &s) == GZ_CH_E_SIG);
                /* a success needs the right preimage; a timeout takes none */
                if (h[j].is_success) {
                    pre[0] ^= 1;
                    CHECK(gz_ch_htlc_finalize(ctx, &c, &h[j], ys, xs, pre, &s) == GZ_CH_E_ARG);
                    CHECK(gz_ch_htlc_finalize(ctx, &c, &h[j], ys, xs, NULL, &s) == GZ_CH_E_ARG);
                } else {
                    CHECK(gz_ch_htlc_finalize(ctx, &c, &h[j], ys, xs, pre, &s) == GZ_CH_E_ARG);
                }
                signed_seen++;
            }
        for (k = 0; k < vec_n; k++)
            if (vec_is(k, &p, 6, "htlcchild", o.w[1]) && strcmp(p.w[2], o.w[2]) == 0 && strcmp(p.w[3], o.w[3]) == 0) {
                gz_ch_tx_t ch;
                uint64_t vs;
                CHECK(gz_ch_htlc_anchor_child(&h[j], &ch, &vs) == GZ_CH_OK);
                CHECK(vec_tx_is(&ch, 1, p.w[4]) && vs == strtoull(p.w[5], NULL, 10) && vs == 82);
                CHECK(memcmp(ch.in[0].txid, h[j].txid, 32) == 0 && ch.in[0].vout == 1);
                children++;
            }
    }
    /* h1 2, h2 4, h24 48, trim 2, h2r1 4, h2r10 4, floor 4 (host and member), floor1 host 2 */
    CHECK(seen == 70 && signed_seen == 70 && children == 70);
}

/* Exactly one HTLC transaction per untrimmed payment output (CH-24); none
 * for a trimmed one; the count is checked. */
static void one_per_output(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    uint32_t n;
    uint8_t sigs[GZ_CH_MAX_HTLC][64];
    CHECK(build("trim", "member", &st, &c, h, &n));
    CHECK(c.n_untrimmed == 1 && n == 1 && h[0].htlc == 1);   /* the payment at htlc_min - 1 has none */
    CHECK(build("h24", "host", &st, &c, h, &n) && n == 24);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, 23, &n) == GZ_CH_E_ARG && n == 0);
    memset(sigs, 0, sizeof sigs);
    CHECK(gz_ch_check_htlc_sigs(ctx, &c, h, 24, (const uint8_t(*)[64])sigs, 23) == GZ_CH_E_ARG);
    /* a commitment of another state is refused */
    CHECK(build("h2", "member", &st, &c, h, &n));
    st.htlcs[0].amount += 1;
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_E_ARG);
}

/* ---- SIM-CH-19: HTLC signatures under 0x00, 0x03, 0x83, and one that fails ---- */
static void sim_ch_19(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    static const char *types[4] = {"00", "03", "83", "01"};
    static vec_words_t o;
    gz_ch_state_t st;
    member_t m;
    uint32_t n, t;
    uint8_t good[2][64], s[65];
    size_t i;
    CHECK(build("h2", "member", &st, &c, h, &n) && n == 2);
    for (i = 0; i < vec_n; i++)   /* the host's good signatures, from V-CH-5 */
        if (vec_is(i, &o, 10, "htlc", "h2") && strcmp(o.w[2], "member") == 0)
            vec_unhex(o.w[8], good[strtoul(o.w[3], NULL, 10)], 64);
    memset(&m, 0, sizeof m);
    m.completed = 0;
    CHECK(receive(&m, 1, &st, (const uint8_t(*)[64])good, 2) == GZ_CH_OK && m.completed == 1);
    CHECK(memcmp(m.txid, c.txid, 32) == 0 && memcmp(m.htlc_txid[0], h[0].txid, 32) == 0);
    /* under 0x01, both forms are accepted */
    memcpy(s, good[0], 64);
    s[64] = 0x01;
    CHECK(gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, s, 65) == GZ_CH_OK);
    for (t = 0; t < 4; t++) {
        uint8_t sig[64], two[2][64];
        member_t before;
        CHECK(badsig(types[t], sig));
        /* refused in its wire form and with its own type byte */
        CHECK(gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, sig, 64) == GZ_CH_E_SIG);
        memcpy(s, sig, 64);
        s[64] = (uint8_t)strtoul(types[t], NULL, 16);
        CHECK(gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, s, 65) == GZ_CH_E_SIG);
        /* the commitment it came with is not completed; the member's state is unchanged */
        memcpy(two[0], sig, 64);
        memcpy(two[1], good[1], 64);
        before = m;
        CHECK(receive(&m, 2, &st, (const uint8_t(*)[64])two, 2) == GZ_CH_E_SIG);
        CHECK(m.completed == 1 && memcmp(&m, &before, sizeof m) == 0);
        /* the finalized transaction cannot be made with it */
        {
            gz_ch_tx_t out;
            CHECK(gz_ch_htlc_finalize(ctx, &c, &h[0], sig, good[0], NULL, &out) != GZ_CH_OK);
        }
    }
    /* 0x01 as the 65th byte of a good signature, any other type byte refused */
    memcpy(s, good[0], 64);
    for (t = 0; t < 256; t++) {
        s[64] = (uint8_t)t;
        if (t != 1) CHECK(gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, s, 65) == GZ_CH_E_SIG);
    }
    CHECK(gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, s, 63) == GZ_CH_E_ARG);
}


/* BIP 68 for a version-2-or-later transaction's input: the blocks after its
 * parent's confirmation before it may enter a block; 0 for no relative lock. */
static uint32_t bip68_blocks(uint32_t seq)
{
    if (seq & 0x80000000u) return 0;   /* disable flag */
    if (seq & 0x00400000u) return 0xFFFFFFFFu;   /* a time lock: not used by the channel */
    return seq & 0xFFFFu;
}

/* V-CH-5 at other claim delays (terms.md 9): the C builder's HTLC-timeout is the reference's, byte for byte, at every
 * D its vectors hold, and the member's signature for one D is none for another. */
static void v_ch_5_delay(void)
{
    static vec_words_t o;
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    uint32_t n, seen = 0;
    CHECK(build("h2", "host", &st, &c, h, &n) && n == 2);
    for (size_t i = 0; i < vec_n; i++) {
        uint8_t sh[32], ys[64];
        uint32_t j;
        if (!vec_is(i, &o, 7, "htlcdelay", "h2")) continue;
        st.claim_delay = (uint16_t)strtoul(o.w[2], NULL, 10);
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK && n == 2);
        for (j = 0; j < n && h[j].is_success; j++) {}
        CHECK(j < n);
        if (j >= n) continue;
        CHECK(h[j].tx.in[0].sequence == st.claim_delay && vec_tx_is(&h[j].tx, 0, o.w[3]) && vec_txid_is(h[j].txid, o.w[4]));
        CHECK(vec_unhex(o.w[5], sh, 32) == 32 && memcmp(sh, h[j].sighash, 32) == 0 && vec_unhex(o.w[6], ys, 64) == 64);
        CHECK(gz_ch_htlc_sig_check(ctx, &h[j], c.remote_htlc, ys, 64) == GZ_CH_OK);
        st.claim_delay++;
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK);
        CHECK(gz_ch_htlc_sig_check(ctx, &h[j], c.remote_htlc, ys, 64) == GZ_CH_E_SIG);
        seen++;
    }
    CHECK(seen == 3);
}

/* ---- CE-1 (CLAIM-SAFETY 1.4, 9.7): the host goes first ---- */
static void ce1_claim_delay(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    uint32_t n, j, timeouts = 0;
    static const uint32_t bad[] = {1, 2, GZ_CH_CLAIM_DELAY_MIN - 1, GZ_CH_CLAIM_DELAY_MAX + 1, 0x00400090u,
                                   0x80000090u};
    /* the parameter: 0 the default, MIN to MAX itself, anything else nothing */
    CHECK(gz_ch_claim_delay(0) == GZ_CH_CLAIM_DELAY_DEFAULT && GZ_CH_CLAIM_DELAY_DEFAULT == 144);
    CHECK(gz_ch_claim_delay(GZ_CH_CLAIM_DELAY_MIN) == GZ_CH_CLAIM_DELAY_MIN);
    CHECK(gz_ch_claim_delay(288) == 288 && gz_ch_claim_delay(GZ_CH_CLAIM_DELAY_MAX) == GZ_CH_CLAIM_DELAY_MAX);
    for (j = 0; j < sizeof bad / sizeof bad[0]; j++) CHECK(gz_ch_claim_delay(bad[j]) == 0);   /* Kills ce1-range */
    /* the field sits in padding: the saved state's size and member_balance's offset are as before */
    CHECK(offsetof(gz_ch_state_t, claim_delay) == offsetof(gz_ch_state_t, leaf_form) + 1);
    CHECK(offsetof(gz_ch_state_t, member_balance) == offsetof(gz_ch_state_t, claim_delay) + 2);
    /* h24 on the host's commitment: 12 payments to the member (timeouts, D), 12 from it (success, 1) */
    CHECK(build("h24", "host", &st, &c, h, &n) && n == 24);
    for (j = 0; j < n; j++) {
        if (h[j].is_success) {
            CHECK(h[j].tx.in[0].sequence == 1);
            continue;
        }
        timeouts++;
        CHECK(st.htlcs[h[j].htlc].offered_by_host);
        /* valid only D blocks after the host's commitment, whatever h: CS-11a's arithmetic */
        CHECK(h[j].tx.in[0].sequence == 144 && bip68_blocks(h[j].tx.in[0].sequence) == 144);   /* Kills ce1-seq */
        CHECK(h[j].tx.locktime == st.htlcs[h[j].htlc].cltv_expiry);
    }
    CHECK(timeouts == 12);
    /* D = 288: another txid, the same everything else; the success transactions unchanged */
    {
        static gz_ch_htlc_tx_t h2[GZ_CH_MAX_HTLC];
        uint32_t n2;
        st.claim_delay = 288;
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h2, GZ_CH_MAX_HTLC, &n2) == GZ_CH_OK && n2 == n);
        for (j = 0; j < n; j++) {
            if (h[j].is_success) {
                CHECK(memcmp(h[j].txid, h2[j].txid, 32) == 0);
                continue;
            }
            CHECK(h2[j].tx.in[0].sequence == 288 && memcmp(h[j].txid, h2[j].txid, 32) != 0);
        }
        /* an explicit 144 is the default's bytes */
        st.claim_delay = 144;
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h2, GZ_CH_MAX_HTLC, &n2) == GZ_CH_OK);
        for (j = 0; j < n; j++) CHECK(memcmp(h[j].txid, h2[j].txid, 32) == 0);
        /* out of range: refused, nothing built (never nSequence 1 for a value that is no D) */
        st.claim_delay = GZ_CH_CLAIM_DELAY_MIN - 1;   /* Kills ce1-refuse */
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h2, GZ_CH_MAX_HTLC, &n2) == GZ_CH_E_ARG && n2 == 0);
        CHECK(h2[0].tx.n_in == 0);
        st.claim_delay = 2;
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h2, GZ_CH_MAX_HTLC, &n2) == GZ_CH_E_ARG && n2 == 0);
        CHECK(h2[0].tx.n_in == 0);
        /* a state built before CE-1 (GZ_CH_CLAIM_DELAY_LEGACY, set only by gz_che_restore; #354, rev354d-a H1):
         * its host HTLC-timeouts rebuilt as they were co-signed, nSequence 1, every other byte as with D. The
         * member's signer signs no such state (SG-1, test_signer_chan_sign) and the ladder builder refuses it
         * (test_channel_rungs). */
        st.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;
        CHECK(GZ_CH_CLAIM_DELAY_LEGACY == 1 && gz_ch_claim_delay(GZ_CH_CLAIM_DELAY_LEGACY) == 0);
        CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h2, GZ_CH_MAX_HTLC, &n2) == GZ_CH_OK && n2 == n);   /* Kills ce1-legacy-kept */
        for (j = 0; j < n; j++) {
            CHECK(h2[j].tx.in[0].sequence == GZ_CH_SEQ_HTLC);
            if (h[j].is_success) CHECK(memcmp(h[j].txid, h2[j].txid, 32) == 0);
            else CHECK(memcmp(h[j].txid, h2[j].txid, 32) != 0 && h2[j].tx.locktime == h[j].tx.locktime);
        }
    }
    /* the member's commitment: its HTLC-timeouts (payments it offered) and successes keep nSequence 1,
     * and an out-of-range D does not touch them */
    CHECK(build("h24", "member", &st, &c, h, &n) && n == 24);
    st.claim_delay = 1;
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK);
    for (j = 0; j < n; j++) CHECK(h[j].tx.in[0].sequence == 1);
    /* and under a real D: D is the host's wait on its own commitment only (critic round of #354, LT-05).
     * Kills ce1-host-side */
    st.claim_delay = 144;
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &n) == GZ_CH_OK && n == 24);
    for (j = 0; j < n; j++) CHECK(h[j].tx.in[0].sequence == 1);
}

#endif

/* GZ_CH_RULE_CLAIM_DELAY (CE-1): the host's HTLC-timeout of a payment to the
 * member. */
static void rule_claim_delay(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    uint32_t n;
    CHECK(build("h1", "host", &st, &c, h, &n) && n == 1 && !h[0].is_success);
    if (GZ_CH_RULE(GZ_CH_RULE_CLAIM_DELAY)) {
        CHECK(h[0].tx.in[0].sequence == GZ_CH_CLAIM_DELAY_DEFAULT);
    } else {
        /* the loss (CLAIM-SAFETY 1.3 item 5, CS-11 "fails today"): nSequence 1, so a
         * host that withholds its revocation and publishes its commitment after h
         * times the payment out one block later, before a sleeping member's
         * claim; the transaction is no longer V-CH-5's */
        static vec_words_t o;
        size_t i;
        int seen = 0;
        CHECK(h[0].tx.in[0].sequence == 1 && h[0].tx.locktime == st.htlcs[0].cltv_expiry);
        for (i = 0; i < vec_n; i++)
            if (vec_is(i, &o, 10, "htlc", "h1") && strcmp(o.w[2], "host") == 0) {
                CHECK(!vec_txid_is(h[0].txid, o.w[6]));
                seen++;
            }
        CHECK(seen == 1);
    }
}

/* GZ_CH_RULE_SIGHASH: the host signs the member's HTLC transaction under
 * SIGHASH_SINGLE|ANYONECANPAY (as the extension does) or SIGHASH_DEFAULT. */
static void rule_sighash(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    uint32_t n;
    uint8_t s83[65], s00[64];
    gz_ch_err_t e83, e00;
    CHECK(build("h2", "member", &st, &c, h, &n) && n == 2);
    CHECK(badsig("83", s83) && badsig("00", s00));
    s83[64] = 0x83;
    e83 = gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, s83, 65);
    e00 = gz_ch_htlc_sig_check(ctx, &h[0], c.remote_htlc, s00, 64);
    if (GZ_CH_RULE(GZ_CH_RULE_SIGHASH)) {
        CHECK(e83 == GZ_CH_E_SIG && e00 == GZ_CH_E_SIG);
    } else {
        /* the loss, 0x83: the signature also signs another transaction, an
         * input and an output added; its txid is not the one journaled (S1,
         * CN-13), so the penalty and the anchor child pre-signed against it
         * miss it */
        static vec_words_t o;
        gz_ch_tx_t v = h[0].tx;
        gz_ch_out_t spent[2];
        uint8_t m[32], id[32];
        size_t i;
        CHECK(e83 == GZ_CH_OK);
        v.n_in = 2;
        memset(&v.in[1], 0, sizeof v.in[1]);
        memset(v.in[1].txid, 0x11, 32);
        v.in[1].sequence = 0xFFFFFFFFu;
        v.n_out = 3;
        v.out[2].value = 1000;
        v.out[2].len = 34;
        v.out[2].script[0] = 0x51;
        v.out[2].script[1] = 0x20;
        memset(v.out[2].script + 2, 0x22, 32);
        spent[0] = h[0].spent;
        spent[1] = h[0].spent;
        CHECK(gz_ch_sighash(&v, spent, 0, 0x83, h[0].leaf_hash, m) == GZ_CH_OK && xverify(m, c.remote_htlc, s83));
        CHECK(gz_ch_tx_txid(&v, id) == GZ_CH_OK && memcmp(id, h[0].txid, 32) != 0);
        for (i = 0; i < vec_n; i++)
            if (vec_is(i, &o, 5, "variant", "h2")) CHECK(vec_txid_is(id, o.w[4]));
        /* the loss, 0x00: accepted in its 64-byte form, but the witness
         * carries 0x01 (5.1), under which it does not verify: the member's
         * HTLC transaction is invalid, and the host's timeout takes the payment */
        CHECK(e00 == GZ_CH_OK && !xverify(h[0].sighash, c.remote_htlc, s00));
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
#if GZ_CH_RULE_OFF == 0
    v_ch_5();
    v_ch_5_delay();
    one_per_output();
    sim_ch_19();
    ce1_claim_delay();
    rule_sighash();
    rule_claim_delay();
#else
    if (GZ_CH_RULE_OFF == GZ_CH_RULE_SIGHASH) rule_sighash();
    else if (GZ_CH_RULE_OFF == GZ_CH_RULE_CLAIM_DELAY) rule_claim_delay();
    else CHECK(0);
    (void)receive;
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

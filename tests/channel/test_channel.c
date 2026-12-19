/* The channel's commitments (spec/channel.md 4; SL2-B1a): the vectors of
 * tests/channel/vectors.txt (tools/channel-vectors.py, an independent
 * Python reference) and the simulator outcome tests of 19. Built on
 * tentative owner decisions (2026-12-07).
 *
 * Built twice over: as test_channel, against the library, every check; and
 * as test_channel_offN, with the library's sources compiled with rule N
 * switched off (gazpacho/channel_rules.h), where it runs that rule's
 * scenario only and asserts the loss the rule prevents. */
#include "gazpacho/channel.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"
#include "vec.h"

#include <secp256k1.h>
#include <stddef.h>
#include <string.h>

static secp256k1_context *ctx;

#if GZ_CH_RULE_OFF == 0

/* ---- V-CH-1 ---- */
static void v_ch_1(void)
{
    size_t i;
    vec_words_t o;
    int seen = 0;
    for (i = 0; i < vec_n; i++) {
        uint8_t a[33], b[33], want[34], got[34];
        if (!vec_is(i, &o, 5, "v1", NULL)) continue;
        vec_unhex(o.w[2], a, 33);
        vec_unhex(o.w[3], b, 33);
        vec_unhex(o.w[4], want, 34);
        CHECK(gz_ch_funding_script(ctx, a, b, got) == GZ_CH_OK && memcmp(got, want, 34) == 0);
        seen++;
    }
    CHECK(seen == 2);
    /* the order matters: the tree's signer order, not KeySort (CN-2, D1) */
    {
        uint8_t h[33], m[33], s1[34], s2[34];
        vec_key("host.factory", h);
        vec_key("member.factory", m);
        CHECK(gz_ch_funding_script(ctx, h, m, s1) == GZ_CH_OK && gz_ch_funding_script(ctx, m, h, s2) == GZ_CH_OK &&
              memcmp(s1, s2, 34) != 0);
        h[0] = 4;
        CHECK(gz_ch_funding_script(ctx, h, m, s1) == GZ_CH_E_KEY);
    }
}

/* ---- V-CH-9 thresholds ---- */
static void v_ch_9(void)
{
    size_t i;
    vec_words_t o;
    int seen = 0;
    CHECK(gz_ch_penalty_vsize() == strtoull(vec_find2("v9", "penalty_vsize"), NULL, 10));
    for (i = 0; i < vec_n; i++) {
        if (vec_is(i, &o, 4, "v9", "htlc_min")) {
            CHECK(gz_ch_htlc_min(strtoull(o.w[2], NULL, 10)) == strtoull(o.w[3], NULL, 10));
            seen++;
        }
    }
    CHECK(seen == 2);
    /* the profile (10.3a, 8.3): nothing below htlc_protect_rate */
    CHECK(gz_ch_htlc_min(GZ_CH_PROTECT_RATE - 1) == 0);
    CHECK(gz_ch_htlc_min(0) == 0);
    CHECK(gz_ch_htlc_min(GZ_CH_FEERATE_MAX + 1) == 0);
}

/* The floor line for (name, side): max(P, 330) + fee + anchor + 330·|H| + topup. */
static int floor_of(const char *name, const char *side, uint64_t *v)
{
    size_t i;
    static vec_words_t o;
    for (i = 0; i < vec_n; i++)
        if (vec_is(i, &o, 5, "v9", "floor") && strcmp(o.w[2], name) == 0 && strcmp(o.w[3], side) == 0) {
            *v = strtoull(o.w[4], NULL, 10);
            return 1;
        }
    return 0;
}

/* ---- V-CH-4 and V-CH-6 ---- */
static void v_ch_4_6(void)
{
    static vec_words_t o;
    size_t i;
    int cases = 0, refusals = 0, children = 0;
    for (i = 0; i < vec_n; i++) {
        gz_ch_state_t st;
        gz_ch_commit_t c;
        if (vec_is(i, &o, 15, "case", NULL)) {
            uint64_t fl;
            gz_ch_side_t side = vec_side(o.w[2]);
            vec_case_state(&o, &st);
            CHECK(gz_ch_build_commitment(ctx, &st, side, &c) == GZ_CH_OK);
            CHECK(vec_tx_is(&c.tx, 1, o.w[7]));
            CHECK(vec_txid_is(c.txid, o.w[8]));
            CHECK(c.vsize == strtoull(o.w[9], NULL, 10));
            CHECK(c.fee == strtoull(o.w[10], NULL, 10));
            CHECK(c.fee_commit == strtoull(o.w[11], NULL, 10));
            CHECK(c.topup == strtoull(o.w[12], NULL, 10));
            CHECK(c.host_main == strtoull(o.w[13], NULL, 10));
            CHECK(c.member_main == strtoull(o.w[14], NULL, 10));
            /* 4.1: version 3, lock time 0, the input's nSequence by side */
            CHECK(c.tx.version == 3 && c.tx.locktime == 0 && c.tx.n_in == 1 && c.tx.in[0].vout == 0);
            CHECK(c.tx.in[0].sequence == (side == GZ_CH_SIDE_HOST ? 1u : 0xFFFFFFFEu));
            /* V-CH-9: the host's floor on this commitment */
            CHECK(floor_of(o.w[1], o.w[2], &fl) &&
                  fl == (st.payout_reserve > 330 ? st.payout_reserve : 330) + c.fee_commit +
                            (side == GZ_CH_SIDE_HOST ? 240u : 330u) + 330u * c.n_untrimmed + c.topup);
            cases++;
        } else if (vec_is(i, &o, 8, "refuse", NULL)) {
            vec_case_state(&o, &st);
            CHECK(strcmp(o.w[7], "floor") == 0);
            CHECK(gz_ch_build_commitment(ctx, &st, vec_side(o.w[2]), &c) == GZ_CH_E_FLOOR);
            CHECK(c.tx.n_out == 0 && c.host_main == 0);   /* zeroed on a refusal */
            refusals++;
        } else if (vec_is(i, &o, 6, "child", NULL)) {
            /* the member commitment of the same name, then its child */
            gz_ch_tx_t ch;
            uint64_t vs;
            uint8_t b[GZ_CH_MAX_TX_BYTES];
            size_t len;
            CHECK(vec_case(o.w[1], "member", &st));
            CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
            CHECK(gz_ch_anchor_child(&c, &ch, &vs) == GZ_CH_OK);
            CHECK(vec_tx_is(&ch, 1, o.w[2]));
            CHECK(gz_ch_tx_serialize(&ch, 1, b, sizeof b, &len) == GZ_CH_OK && len == 65);   /* 4.4: Core's minimum */
            CHECK(vs == strtoull(o.w[4], NULL, 10) && vs == 82);
            CHECK(GZ_CH_ANCHOR_MEMBER * 1000 / (c.vsize + vs) == strtoull(o.w[5], NULL, 10));
            CHECK(ch.in[0].vout == (uint32_t)c.tx.n_out - 1 && memcmp(ch.in[0].txid, c.txid, 32) == 0 &&
                  ch.in[0].sequence == 0xFFFFFFFDu && ch.out[0].value == 0);
            {
                uint8_t id[32];
                CHECK(gz_ch_tx_txid(&ch, id) == GZ_CH_OK && vec_txid_is(id, o.w[3]));
            }
            children++;
        }
    }
    CHECK(cases == 25 && refusals == 1 && children == 12);
}

/* ---- every output's script, independently of the vectors ---- */
static void scripts_by_rule(void)
{
    gz_ch_state_t st;
    gz_ch_commit_t h, m;
    uint8_t spk[34];
    vec_base_state(&st);
    st.member_balance = 400000;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &m) == GZ_CH_OK);
    /* the host's commitment: to_local, the member's CH-16 key path, the P2A */
    CHECK(h.tx.n_out == 3 && h.kind[0] == GZ_CH_OUT_TO_LOCAL && h.kind[1] == GZ_CH_OUT_TO_REMOTE &&
          h.kind[2] == GZ_CH_OUT_ANCHOR);
    CHECK(gz_ch_bip86_script(ctx, st.member_K, spk) == GZ_CH_OK && h.tx.out[1].len == 34 &&
          memcmp(h.tx.out[1].script, spk, 34) == 0 && h.tx.out[1].value == 400000);
    CHECK(h.tx.out[2].len == 4 && memcmp(h.tx.out[2].script, gz_ch_p2a(), 4) == 0 && h.tx.out[2].value == 240);
    /* the member's commitment: its keyed anchor, the BIP 86 output of A_m */
    CHECK(m.tx.n_out == 3 && m.kind[2] == GZ_CH_OUT_ANCHOR);
    CHECK(gz_ch_bip86_script(ctx, st.member.anchor, spk) == GZ_CH_OK && memcmp(m.tx.out[2].script, spk, 34) == 0 &&
          m.tx.out[2].value == 330);
    /* the member's own output is never reduced by any fee (4.5) */
    CHECK(m.tx.out[0].value == 400000 && m.member_main == 400000);
    /* the member's to_local is NUMS with the delay and revoke leaves (4.3) */
    {
        gz_ch_script_t d, r;
        uint8_t ld[32], lr[32], root[32];
        CHECK(gz_ch_script_delay(m.delayed, st.W_host, &d) && gz_ch_script_revoke(m.delayed, m.revocation, &r));
        gz_ch_tapleaf(d.b, d.len, ld);
        gz_ch_tapleaf(r.b, r.len, lr);
        gz_ch_tapbranch(ld, lr, root);
        spk[0] = 0x51;
        spk[1] = 0x20;
        CHECK(gz_ch_taproot(ctx, gz_ch_nums_x(), root, spk + 2, NULL) == GZ_CH_OK &&
              memcmp(m.tx.out[0].script, spk, 34) == 0);
    }
    /* refusals: outside the profile, too many payments, more than the channel */
    st.penalty_rate = GZ_CH_PROTECT_RATE - 1;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_E_PROFILE);
    st.penalty_rate = GZ_CH_PROTECT_RATE;
    st.commit_feerate = 0;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_E_ARG);   /* CN-16 */
    st.commit_feerate = 100;
    st.member_balance = st.funding_amount + 1;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_E_BALANCE);
    st.member_balance = 0;
    st.n_htlcs = GZ_CH_MAX_HTLC + 1;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_E_ARG);
    st.n_htlcs = 0;
    CHECK(gz_ch_build_commitment(ctx, &st, (gz_ch_side_t)2, &h) == GZ_CH_E_ARG);
    CHECK(gz_ch_anchor_child(&h, NULL, NULL) == GZ_CH_E_ARG);
    {
        gz_ch_tx_t ch;
        uint64_t vs;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_OK);
        CHECK(gz_ch_anchor_child(&h, &ch, &vs) == GZ_CH_E_ARG);   /* the host's commitment has a P2A, no keyed anchor */
    }
}

/* ---- SIM-CH-24: a member balance of 1 and 329 sat; the host at its floor ---- */
static void sim_ch_24(void)
{
    static const uint64_t small[2] = {1, 329};
    gz_ch_state_t st;
    gz_ch_commit_t h, m, h330;
    int i;
    vec_base_state(&st);
    st.member_balance = 330;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h330) == GZ_CH_OK);
    for (i = 0; i < 2; i++) {
        uint64_t bm = small[i];
        st.member_balance = bm;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_OK);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &m) == GZ_CH_OK);
        /* the member's output is 330 sat on both commitments, at its scripts */
        CHECK(h.kind[1] == GZ_CH_OUT_TO_REMOTE && h.tx.out[1].value == 330);
        CHECK(m.kind[0] == GZ_CH_OUT_TO_LOCAL && m.tx.out[0].value == 330);
        /* the host's output carries the topup: it pays 330 - bm, the member nothing */
        CHECK(h.topup == 330 - bm && m.topup == 330 - bm);
        CHECK(h.host_main == st.funding_amount - bm - h.fee_commit - 240 - (330 - bm));
        CHECK(m.host_main == st.funding_amount - bm - m.fee_commit - 330 - (330 - bm));
        /* the same outputs as a balance of 330: the member's balance is whole on chain */
        CHECK(h.host_main == h330.host_main && memcmp(h.txid, h330.txid, 32) == 0);
    }
    /* the host exactly at its floor on the member's commitment: accepted on
     * both; one sat more to the member (one less for the host) refused */
    {
        gz_ch_commit_t mm;
        vec_base_state(&st);
        vec_add_htlc(&st, 50000, 501, 1, 1);
        vec_add_htlc(&st, 30000, 502, 0, 2);
        st.member_balance = 400000;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &mm) == GZ_CH_OK);
        st.member_balance += mm.host_main - 500;   /* the host's output exactly max(P(r), 330) = 500 */
        CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_OK);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &mm) == GZ_CH_OK && mm.host_main == 500);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &mm) == GZ_CH_OK && mm.host_main > 500);
        st.member_balance += 1;
        CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_E_FLOOR);
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &mm) == GZ_CH_E_FLOOR);
    }
}

#endif

/* ---- each rule's scenario: no loss with the rule, the loss without it ---- */

/* GZ_CH_RULE_TOPUP: a member balance of 329 sat. */
static void rule_topup(void)
{
    gz_ch_state_t st;
    gz_ch_commit_t h, m;
    vec_base_state(&st);
    st.member_balance = 329;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &m) == GZ_CH_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_TOPUP)) {
        CHECK(h.member_main == 330 && m.member_main == 330);
    } else {   /* the loss: no output of the member's on either commitment, its 329 sat burned as fee */
        CHECK(h.member_main == 0 && m.member_main == 0 && h.tx.n_out == 2 && m.tx.n_out == 2);
        CHECK(h.fee == h.fee_commit + 329 && m.fee == m.fee_commit + 329);
    }
}

/* GZ_CH_RULE_FLOOR: the member's balance one sat past the host's floor. */
static void rule_floor(void)
{
    gz_ch_state_t st;
    gz_ch_commit_t m;
    gz_ch_err_t e;
    vec_base_state(&st);
    vec_add_htlc(&st, 50000, 501, 1, 1);
    vec_add_htlc(&st, 30000, 502, 0, 2);
    st.member_balance = 400000;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &m) == GZ_CH_OK);
    st.member_balance += m.host_main - 499;   /* host's output 499 < max(P(r) = 500, 330) */
    e = gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &m);
    if (GZ_CH_RULE(GZ_CH_RULE_FLOOR)) {
        CHECK(e == GZ_CH_E_FLOOR);
    } else {   /* the loss: the host's side no longer holds P(r), the payout's reserve at E */
        CHECK(e == GZ_CH_OK && m.host_main == 499 && m.host_main < st.payout_reserve);
    }
}

#if GZ_CH_RULE_OFF == 0
/* ---- CN-1b (solo-3): the member's commitment's input by the factory's leaf form ---- */
static void cn_1b(void)
{
    static gz_ch_commit_t pm, sm, ph, sh, x;
    gz_ch_state_t st;
    uint8_t a[GZ_CH_MAX_TX_BYTES], b[GZ_CH_MAX_TX_BYTES];
    size_t la, lb;
    CHECK(GZ_CH_LEAF_FORM_PAIR == 0 && GZ_CH_LEAF_FORM_SOLO == 1);   /* record 54's values (tree.h GZ_TREE_LEAF_FORM_*) */
    CHECK(gz_ch_seq_member(GZ_CH_LEAF_FORM_PAIR) == 0xFFFFFFFEu && GZ_CH_SEQ_MEMBER_PAIR == 0xFFFFFFFEu);
    CHECK(gz_ch_seq_member(GZ_CH_LEAF_FORM_SOLO) == 1u && GZ_CH_SEQ_MEMBER_SOLO == 1u);
    CHECK(gz_ch_seq_member(2) == 0 && gz_ch_seq_member(255) == 0);
    vec_base_state(&st);
    st.member_balance = 400000;
    vec_add_htlc(&st, 50000, 501, 1, 1);
    CHECK(st.leaf_form == GZ_CH_LEAF_FORM_PAIR);   /* every state built as before is a leaf-pair factory's */
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &pm) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &ph) == GZ_CH_OK);
    st.leaf_form = GZ_CH_LEAF_FORM_SOLO;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &sm) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &sh) == GZ_CH_OK);
    /* the member's: 0xFFFFFFFE in a leaf-pair factory, 1 (a BIP 68 lock of one block) in a solo one */
    CHECK(pm.tx.in[0].sequence == 0xFFFFFFFEu && sm.tx.in[0].sequence == 1u);
    CHECK(!(sm.tx.in[0].sequence & 0x80000000u) && !(sm.tx.in[0].sequence & 0x00400000u));
    CHECK(memcmp(pm.txid, sm.txid, 32) != 0);
    /* nothing else moves: the same bytes but the nSequence, the same size, fee and outputs */
    CHECK(pm.vsize == sm.vsize && pm.fee == sm.fee && pm.host_main == sm.host_main && pm.member_main == sm.member_main &&
          pm.n_untrimmed == sm.n_untrimmed && pm.n_untrimmed == 1);
    sm.tx.in[0].sequence = pm.tx.in[0].sequence;
    CHECK(gz_ch_tx_serialize(&pm.tx, 0, a, sizeof a, &la) == GZ_CH_OK && gz_ch_tx_serialize(&sm.tx, 0, b, sizeof b, &lb) == GZ_CH_OK &&
          la == lb && memcmp(a, b, la) == 0);
    /* the host's: 1 on both */
    CHECK(ph.tx.in[0].sequence == 1u && sh.tx.in[0].sequence == 1u && memcmp(ph.txid, sh.txid, 32) == 0);
    /* a form no factory has: refused, nothing built */
    st.leaf_form = 2;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &x) == GZ_CH_E_ARG && x.tx.n_out == 0 && x.tx.n_in == 0);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &x) == GZ_CH_E_ARG && x.tx.n_out == 0);
    /* the field sits in the state's padding after pcp_member: the engine's saved state (gz_che_persist_t, kept as
     * bytes by the node and checked by its size) keeps its size and every other offset */
    CHECK(offsetof(gz_ch_state_t, leaf_form) == offsetof(gz_ch_state_t, pcp_member) + 33);
    CHECK(offsetof(gz_ch_state_t, member_balance) ==
          ((offsetof(gz_ch_state_t, pcp_member) + 33 + _Alignof(uint64_t) - 1) / _Alignof(uint64_t)) * _Alignof(uint64_t));
#if defined(__x86_64__) || defined(__aarch64__)
    CHECK(sizeof(gz_ch_state_t) == 1680 && offsetof(gz_ch_state_t, member_balance) == 496);
#endif
}
#endif

/* GZ_CH_RULE_HOST_SEQ: the host's commitment's input. */
static void rule_host_seq(void)
{
    gz_ch_state_t st;
    gz_ch_commit_t h;
    uint32_t s;
    vec_base_state(&st);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_OK);
    s = h.tx.in[0].sequence;
    if (GZ_CH_RULE(GZ_CH_RULE_HOST_SEQ)) {
        /* a BIP 68 lock of one block: never a child of an unconfirmed leaf transaction (C8) */
        CHECK(s == 1 && !(s & 0x80000000u) && !(s & 0x00400000u) && (s & 0xffffu) == 1);
    } else {   /* the loss: no relative lock, so it can sit unconfirmed on an unconfirmed leaf transaction */
        CHECK((s & 0x80000000u) != 0);
    }
}

/* GZ_CH_RULE_TRIM: a payment of htlc_min - 1 to the member. */
static void rule_trim(void)
{
    gz_ch_state_t st;
    gz_ch_commit_t h;
    uint64_t hmin = gz_ch_htlc_min(GZ_CH_PROTECT_RATE);
    uint64_t f = (GZ_CH_PROTECT_RATE * gz_ch_penalty_vsize() + 999) / 1000;
    uint32_t i;
    vec_base_state(&st);
    st.member_balance = 400000;
    vec_add_htlc(&st, hmin - 1, 501, 1, 1);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &h) == GZ_CH_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_TRIM)) {
        /* trimmed: no output, its amount in the fee, counted by L6 (a) */
        CHECK(h.trimmed[0] == 1 && h.n_untrimmed == 0 && h.fee == h.fee_commit + hmin - 1);
    } else {
        /* the loss: an output whose second-stage penalty at penalty_rate
         * keeps no rung (fee above half its value, 4.6), uncounted by L6 (a) */
        CHECK(h.trimmed[0] == 0 && h.n_untrimmed == 1);
        for (i = 0; i < h.tx.n_out; i++)
            if (h.kind[i] == GZ_CH_OUT_HTLC) CHECK(2 * f > h.tx.out[i].value - GZ_CH_HTLC_ANCHOR);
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
    v_ch_1();
    v_ch_9();
    v_ch_4_6();
    scripts_by_rule();
    sim_ch_24();
    rule_topup();
    rule_floor();
    rule_host_seq();
    rule_trim();
    cn_1b();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_TOPUP: rule_topup(); break;
    case GZ_CH_RULE_FLOOR: rule_floor(); break;
    case GZ_CH_RULE_HOST_SEQ: rule_host_seq(); break;
    case GZ_CH_RULE_TRIM: rule_trim(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}

/* The commitments' MuSig2 signatures in the signer (SL2-B3; spec/channel.md
 * 3.4, CN-7 to CN-10, CN-13, CH-1): commitment 0 both ways, completion once,
 * a failed check using no nonce, one commitment per number, the outpoint
 * check against the leaf kickoff's output, V-CH-10's transcript, SIM-CH-7
 * (a), (b), (c), the HTLC signatures, the member's secret release. White
 * box: the signer's sources are compiled in. Built on tentative owner
 * decisions (2026-12-07).
 *
 * Built again as test_signer_chan_sign_offN with rule N off
 * (gazpacho/channel_rules.h: 8 CH1, 9 NONCE_ONCE, 10 REVEAL, 35 CLAIM_DELAY,
 * the last with the channel's sources compiled in too), where it runs
 * that rule's scenario only and asserts the loss the rule prevents. */
#include "internal.h"
#include "gazpacho/autospend.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/channel_watch.h"
#include "check.h"
#include "ch_world.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static chw_t W;

/* the per-commitment points of a state: the member's n and the host's
 * (random, from its signer) */
static uint8_t host_secret[8][32], host_point[8][33];

static void points(gz_ch_state_t *st, uint64_t nm, uint64_t nh)
{
    CHECK(gz_sg_ch_point(W.member.sg, W.member.h, nm, st->pcp_member) == GZ_SG_OK);
    memcpy(st->pcp_host, host_point[nh], 33);
}

static void fresh_world(void)
{
    int i;
    chw_free(&W);
    if (!chw_init(&W, ctx)) {
        printf("world init failed\n");
        exit(2);
    }
    for (i = 0; i < 8; i++) CHECK(gz_sg_ch_host_secret(W.host.sg, host_secret[i], host_point[i]) == GZ_SG_OK);
}

/* A member commitment n completed: the member's verification nonce, the
 * host's signature, the member's completion. */
static gz_sg_err_t member_commit(const gz_ch_state_t *st, uint64_t n, uint8_t sig[64], uint8_t vn[66])
{
    gz_sg_ch_signed_t s;
    uint8_t txid[32];
    gz_sg_err_t e = gz_sg_ch_vnonce(W.member.sg, W.member.h, n, vn);
    if (e != GZ_SG_OK) return e;
    e = gz_sg_ch_sign_other(W.host.sg, W.host.h, st, n, NULL, 0, vn, &s);
    if (e != GZ_SG_OK) return e;
    return gz_sg_ch_complete(W.member.sg, W.member.h, st, n, NULL, 0, s.psig, sig, txid);
}

#if GZ_CH_RULE_OFF == 0

/* ---- commitment 0 both ways; completion once; who can spend ---- */
static void commit_zero(void)
{
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], sig[64], txid[32], zero[64];
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    memset(zero, 0, 64);
    /* the member's commitment 0 */
    CHECK(member_commit(&st, 0, sig, vn) == GZ_SG_OK);
    CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));       /* a valid spend of the channel output */
    CHECK(!chw_spends(&W, &st, GZ_CH_SIDE_HOST, sig, CHW_FUNDING));        /* of that commitment only */
    /* the host's commitment 0 */
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.host.sg, W.host.h, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
    CHECK(chw_spends(&W, &st, GZ_CH_SIDE_HOST, sig, CHW_FUNDING));
    CHECK(memcmp(txid, s.txid, 32) == 0);
    /* CN-8: once. A second completion of 0, or a nonce for 0, is refused */
    CHECK(gz_sg_ch_complete(W.host.sg, W.host.h, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_E_NUMBER &&
          memcmp(sig, zero, 64) == 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_E_NUMBER);
    /* no nonce held for 1 */
    CHECK(gz_sg_ch_complete(W.host.sg, W.host.h, &st, 1, NULL, 0, s.psig, sig, txid) == GZ_SG_E_NONCE);
}

/* ---- CN-8: a failed check uses no nonce ---- */
static void failed_check(void)
{
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], sig[64], txid[32], bad[GZ_SG_CH_PSIG_LEN];
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    memcpy(bad, s.psig, sizeof bad);
    bad[5] ^= 1;
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, bad, sig, txid) == GZ_SG_E_PSIG);
    /* a commitment the member did not build: another balance */
    {
        gz_ch_state_t other = st;
        other.member_balance = 1000;
        CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &other, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_E_PSIG);
    }
    /* the nonce is still there: the right one completes */
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
    CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));
}

/* ---- CN-13: one commitment per number of the other side ---- */
static void one_per_number(void)
{
    gz_ch_state_t st, var, own;
    gz_sg_ch_signed_t a, b;
    uint8_t vn[66], own_sig[64];
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    own = st;
    CHECK(member_commit(&own, 0, own_sig, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &a) == GZ_SG_OK);
    points(&st, 0, 1);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 1, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 1, NULL, 0, vn, &a) == GZ_SG_OK);
    /* a resend of the same commitment: a new signature, the same txid */
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 1, NULL, 0, vn, &b) == GZ_SG_OK);
    CHECK(memcmp(a.txid, b.txid, 32) == 0 && memcmp(a.psig, b.psig, GZ_SG_CH_PSIG_LEN) != 0);
    /* a variant for the same number, and a lower number: refused, nothing signed */
    var = st;
    var.commit_feerate = 200;
    memset(&b, 0xAA, sizeof b);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &var, 1, NULL, 0, vn, &b) == GZ_SG_E_NUMBER);
    {
        static const gz_sg_ch_signed_t zero;
        CHECK(memcmp(&b, &zero, sizeof b) == 0);
    }
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &b) == GZ_SG_E_NUMBER);
    /* the next number is free */
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &var, 2, NULL, 0, vn, &b) == GZ_SG_OK);
    /* after a restart, S1's record holds the line (bound with it) */
    gz_sg_ch_unbind(W.member.sg, W.member.h);
    {
        gz_sg_ch_bind_t last;
        memset(&last, 0, sizeof last);
        last.own_completed = 0;
        last.own_state = &own;
        last.own_sig = own_sig;
        last.other_signed = 2;
        last.other_state = &var;
        memcpy(last.other_txid, b.txid, 32);
        CHECK(chw_bind_from(&W, &W.member, &last) == GZ_SG_OK);
    }
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 2, NULL, 0, vn, &a) == GZ_SG_E_NUMBER);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &var, 2, NULL, 0, vn, &a) == GZ_SG_OK);
}

/* ---- binding: the outpoint comes from the held leaf ---- */
static void bind_refusals(void)
{
    uint8_t other[34];
    gz_sg_ch_t h;
    fresh_world();
    /* bound once only */
    h = W.member.h;
    CHECK(chw_bind(&W, &W.member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_E_SLOT && W.member.h == 0);
    /* ... also on a fresh, unused c: the same funding outpoint (the same
     * kickoff and leaf) is refused by the duplicate-funding check alone, not
     * by G35's channel-index check; nothing bound (mutant bind-dup-funding) */
    {
        gz_sg_ch_bind_t b;
        gz_sg_ch_t h2 = 0;
        uint8_t txid[32], zero[32] = {0};
        uint64_t amount = 0;
        int n_before = 0, n_after = 0;
        for (size_t i = 0; i < GZ_SG_CH_MAX; i++) n_before += W.member.sg->chans[i].used != 0;
        memset(&b, 0, sizeof b);
        b.c = CHW_C + 5;
        memcpy(b.other_factory, W.host.factory, 33);
        b.kickoff = W.kickoff;
        b.kickoff_len = W.klen;
        b.leaf = W.leaf;
        b.leaf_len = W.llen;
        b.incarnation = W.incarnation;
        b.own_completed = b.other_signed = GZ_SG_CH_NONE;
        b.payout_script = W.payout;
        b.payout_len = 34;
        memset(txid, 0xff, sizeof txid);
        CHECK(gz_sg_ch_index(W.member.sg, &W.member.slot, b.c) == GZ_SG_OK);   /* B9-4: recorded, so the refusal is the funding's */
        CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h2, txid, &amount) == GZ_SG_E_SLOT);
        CHECK(h2 == 0 && amount == 0 && memcmp(txid, zero, 32) == 0);
        for (size_t i = 0; i < GZ_SG_CH_MAX; i++) n_after += W.member.sg->chans[i].used != 0;
        CHECK(n_after == n_before);
        /* the outpoint's own channel is still the one bound, on CHW_C */
        for (size_t i = 0; i < GZ_SG_CH_MAX; i++)
            if (W.member.sg->chans[i].used) CHECK(W.member.sg->chans[i].c == CHW_C);
    }
    gz_sg_ch_unbind(W.member.sg, h);
    /* a leaf whose output 0 is not the 2-of-2 BIP 86 key (an INTERIM leaf's
     * carries the host's timeout leaf): refused */
    memcpy(other, W.spk, 34);
    other[10] ^= 1;
    CHECK(chw_path(&W, W.spk, other));
    CHECK(chw_bind(&W, &W.member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_E_OUTPOINT);
    /* a leaf spending a kickoff output of another key */
    CHECK(chw_path(&W, other, W.spk));
    CHECK(chw_bind(&W, &W.member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_E_OUTPOINT);
    /* the kickoff named as the leaf: it spends no output of the key */
    CHECK(chw_path(&W, W.spk, W.spk));
    {
        gz_sg_ch_bind_t b;
        memset(&b, 0, sizeof b);
        b.c = CHW_C;
        memcpy(b.other_factory, W.host.factory, 33);
        b.kickoff = W.kickoff;
        b.kickoff_len = W.klen;
        b.leaf = W.kickoff;
        b.leaf_len = W.klen;
        b.own_completed = b.other_signed = GZ_SG_CH_NONE;
        CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_OUTPOINT && h == 0);
        /* an unheld slot */
        {
            gz_sg_slot_t s = W.member.slot;
            s.scope[0] ^= 1;
            b.leaf = W.leaf;
            b.leaf_len = W.llen;
            CHECK(gz_sg_ch_bind(W.member.sg, &s, &b, &h, NULL, NULL) == GZ_SG_E_SLOT);
            b.c = 0;
            CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_ARG);
        }
    }
    CHECK(chw_bind(&W, &W.member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_OK);
}

/* ---- TH-4 (C569 (b), docs/notes/d2-open.md 7): a bind goes through the
 * tree hold of its scope only, a kickoff -> leaf pair of it, on the host the
 * pair of the member it names; with no hold, or a pair the hold does not
 * have, nothing is bound (the hold itself: test_signer_hold) ---- */
static int bound_channels(const gz_signer_t *sg)
{
    int n = 0;
    for (size_t i = 0; i < GZ_SG_CH_MAX; i++) n += sg->chans[i].used != 0;
    return n;
}

/* The host's hold for its scope, one pair at member position 1. */
static void hold_pair(const uint8_t *kick, const uint8_t *leaf)
{
    sg_hold_t *h;
    sg_hold_forget(W.host.sg, W.host.slot.scope);
    h = &W.host.sg->holds[0];
    memset(h, 0, sizeof *h);
    h->used = 1;
    h->slot = W.host.slot;
    h->n_members = 1;
    memcpy(h->host_f, W.host.factory, 33);
    memcpy(h->member_f[0], W.member.factory, 33);
    memcpy(h->kickoff[0], kick, 32);
    memcpy(h->leaf[0], leaf, 32);
}

/* The host binds the world's channel naming member `member`, with no stand-in hold. */
static gz_sg_err_t host_bind(uint32_t member)
{
    gz_sg_ch_bind_t b;
    memset(&b, 0, sizeof b);
    b.c = CHW_C;
    memcpy(b.other_factory, W.member.factory, 33);
    b.kickoff = W.kickoff;
    b.kickoff_len = W.klen;
    b.leaf = W.leaf;
    b.leaf_len = W.llen;
    b.incarnation = W.incarnation;
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    b.member = member;
    return gz_sg_ch_bind(W.host.sg, &W.host.slot, &b, &W.host.h, NULL, NULL);
}

static void held_tree_bind(void)
{
    uint8_t foreign[32], pub[66];
    gz_sg_ch_t old;
    int before;
    memset(foreign, 0x5a, sizeof foreign);
    fresh_world();
    old = W.host.h;
    gz_sg_ch_unbind(W.host.sg, W.host.h);
    W.host.h = 0;
    before = bound_channels(W.host.sg);
    /* a hold with the channel's kickoff -> leaf pair: bound, the outpoint and amount the leaf's */
    hold_pair(W.kick_txid, W.funding_txid);
    CHECK(host_bind(1) == GZ_SG_OK && W.host.h != 0);
    CHECK(bound_channels(W.host.sg) == before + 1);
    gz_sg_ch_unbind(W.host.sg, W.host.h);
    W.host.h = 0;
    /* no hold at all: refused (C569 (c), "no hold binds unchecked", is gone), nothing to sign with */
    sg_hold_forget(W.host.sg, W.host.slot.scope);
    CHECK(host_bind(1) == GZ_SG_E_HOLD && W.host.h == 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, pub) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_vnonce(W.host.sg, old, 0, pub) == GZ_SG_E_ARG);
    /* the hold has the kickoff but another leaf: refused */
    hold_pair(W.kick_txid, foreign);
    CHECK(host_bind(1) == GZ_SG_E_HOLD && W.host.h == 0);
    /* ... the leaf but another kickoff: refused */
    hold_pair(foreign, W.funding_txid);
    CHECK(host_bind(1) == GZ_SG_E_HOLD && W.host.h == 0);
    /* a tree of another factory (neither): refused */
    {
        uint8_t f2[32];
        memset(f2, 0xa5, sizeof f2);
        hold_pair(f2, f2);
        CHECK(host_bind(1) == GZ_SG_E_HOLD && W.host.h == 0);
    }
    /* a hold for another scope does not answer for this one: refused (no hold for it) */
    hold_pair(W.kick_txid, W.funding_txid);
    W.host.sg->holds[0].slot.scope[0] ^= 1;
    CHECK(host_bind(1) == GZ_SG_E_HOLD && W.host.h == 0);
    /* the host naming no member, or one the hold does not have: refused */
    hold_pair(W.kick_txid, W.funding_txid);
    CHECK(host_bind(0) == GZ_SG_E_HOLD && W.host.h == 0);
    CHECK(host_bind(2) == GZ_SG_E_HOLD && W.host.h == 0);
    CHECK(bound_channels(W.host.sg) == before);
    /* each refusal was the hold's: the same call binds */
    CHECK(host_bind(1) == GZ_SG_OK && W.host.h != 0);
    fresh_world();
}

/* ---- the bind's other refusals, each with its own answer, nothing bound
 * (the signer's mutation run: the bind-* entries of signer/tests/mutants.txt) ---- */

/* The world's leaf rebuilt: `n_in` inputs (the first the kickoff's key
 * output) and output 0 worth `value`. */
static int leaf_with(uint8_t *out, size_t cap, size_t *len, int n_in, uint64_t value)
{
    gz_ch_tx_t l;
    memset(&l, 0, sizeof l);
    l.version = 3;
    l.n_in = (uint32_t)n_in;
    memcpy(l.in[0].txid, W.kick_txid, 32);
    l.in[0].sequence = 0xFFFFFFFFu;
    if (n_in > 1) {
        chw_label("another-input", l.in[1].txid);
        l.in[1].sequence = 0xFFFFFFFFu;
    }
    l.n_out = 2;
    chw_out(&l.out[0], value, W.spk, 34);
    chw_out(&l.out[1], 240, gz_ch_p2a(), GZ_CH_P2A_LEN);
    return gz_ch_tx_serialize(&l, 0, out, cap, len) == GZ_CH_OK;
}

static void bind_refusals_each(void)
{
    gz_sg_ch_bind_t b;
    gz_sg_slot_t s;
    gz_sg_ch_t h;
    uint8_t leaf2[1024], payout[3] = {0x51, 0x01, 0x01};
    size_t len2 = 0;
    int before;
    fresh_world();
    gz_sg_ch_unbind(W.member.sg, W.member.h);
    W.member.h = 0;
    before = bound_channels(W.member.sg);
    memset(&b, 0, sizeof b);
    b.c = CHW_C;
    memcpy(b.other_factory, W.host.factory, 33);
    b.kickoff = W.kickoff;
    b.kickoff_len = W.klen;
    b.leaf = W.leaf;
    b.leaf_len = W.llen;
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    /* the channel index must be hardened-capable: 2^31 refused */
    b.c = 0x80000000u;
    CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_ARG && h == 0);
    b.c = CHW_C;
    /* a frozen signer binds nothing (restore freeze) */
    W.member.sg->cfg.frozen = 1;
    CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_EPOCH && h == 0);
    W.member.sg->cfg.frozen = 0;
    /* a slot of another epoch: the epoch answer, before the slot is looked up */
    s = W.member.slot;
    s.epoch++;
    CHECK(gz_sg_ch_bind(W.member.sg, &s, &b, &h, NULL, NULL) == GZ_SG_E_EPOCH && h == 0);
    /* the held scope with another key index: not the held slot */
    s = W.member.slot;
    s.key_index++;
    CHECK(gz_sg_ch_bind(W.member.sg, &s, &b, &h, NULL, NULL) == GZ_SG_E_SLOT && h == 0);
    /* the other side's factory key equal to its own: refused as an argument */
    memcpy(b.other_factory, W.member.factory, 33);
    CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_ARG && h == 0);
    memcpy(b.other_factory, W.host.factory, 33);
    /* a payout script under 4 bytes */
    b.payout_script = payout;
    b.payout_len = sizeof payout;
    CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_ARG && h == 0);
    b.payout_script = NULL;
    b.payout_len = 0;
    /* a leaf with a second input: not the factory's leaf */
    CHECK(leaf_with(leaf2, sizeof leaf2, &len2, 2, CHW_FUNDING));
    b.leaf = leaf2;
    b.leaf_len = len2;
    CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_OUTPOINT && h == 0);
    /* a leaf whose channel output is worth nothing */
    CHECK(leaf_with(leaf2, sizeof leaf2, &len2, 1, 0));
    b.leaf_len = len2;
    CHECK(gz_sg_ch_bind(W.member.sg, &W.member.slot, &b, &h, NULL, NULL) == GZ_SG_E_OUTPOINT && h == 0);
    CHECK(bound_channels(W.member.sg) == before);
    /* the same call with the world's own leaf binds: each refusal was its check's */
    CHECK(leaf_with(leaf2, sizeof leaf2, &len2, 1, CHW_FUNDING) && len2 == W.llen && memcmp(leaf2, W.leaf, len2) == 0);
    CHECK(chw_bind(&W, &W.member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_OK && W.member.h != 0);
    CHECK(bound_channels(W.member.sg) == before + 1);
}

/* ---- G35 (B0-5): one channel index per channel, in one lobby and across
 * lobbies. A second channel of the same lobby on the bound c is refused. Both
 * parties hold a second lobby (its own scope and pair); its channel on the
 * first lobby's c is refused on both sides, nothing bound; on a fresh c it
 * binds, with its own outpoint, basepoints and node key unlike the first
 * channel's. ---- */
static void bind_c_once(gz_sg_role_t role)
{
    chw_party_t *p = role == GZ_SG_ROLE_HOST ? &W.host : &W.member, *o = role == GZ_SG_ROLE_HOST ? &W.member : &W.host;
    gz_sg_slot_t s2 = p->slot, o2 = o->slot;
    gz_sg_ch_bind_t b;
    gz_ch_basepoints_t bp1, bp2, bp3;
    gz_sg_ch_t h = 0;
    uint8_t pc[33], pf[33], oc[33], of[33], spk2[34], payout2[34], txid1[32], txid2[32], id1[33], id2[33], id3[33];
    uint8_t zero[32] = {0};
    uint64_t amount = 0;
    int before;
    fresh_world();
    memcpy(txid1, W.funding_txid, 32);
    /* revlkb Low 4: a second channel of the SAME lobby (another leaf, so
     * another outpoint) on the bound c is refused too; on a fresh c it binds */
    {
        uint8_t leaf3[1024];
        size_t len3 = 0;
        CHECK(leaf_with(leaf3, sizeof leaf3, &len3, 1, CHW_FUNDING - 1));
        memset(&b, 0, sizeof b);
        memcpy(b.other_factory, o->factory, 33);
        b.kickoff = W.kickoff;
        b.kickoff_len = W.klen;
        b.leaf = leaf3;
        b.leaf_len = len3;
        b.incarnation = W.incarnation;
        b.own_completed = b.other_signed = GZ_SG_CH_NONE;
        if (role == GZ_SG_ROLE_MEMBER) {
            b.payout_script = W.payout;
            b.payout_len = 34;
        }
        CHECK(gz_sg_test_hold_standin(p->sg, &p->slot, b.other_factory, b.kickoff, b.kickoff_len, b.leaf, b.leaf_len,
                                      role == GZ_SG_ROLE_MEMBER ? W.member_K : NULL, &b.member) == GZ_SG_OK);
        if (role == GZ_SG_ROLE_MEMBER) b.member = 0;
        before = bound_channels(p->sg);
        b.c = CHW_C;
        CHECK(gz_sg_ch_bind(p->sg, &p->slot, &b, &h, txid2, &amount) == GZ_SG_E_SLOT && h == 0 && amount == 0);
        CHECK(memcmp(txid2, zero, 32) == 0 && bound_channels(p->sg) == before);
        b.c = CHW_C + 1;
        CHECK(gz_sg_ch_index(p->sg, &p->slot, b.c) == GZ_SG_OK);   /* B9-4: the node's record of the fresh c */
        CHECK(gz_sg_ch_bind(p->sg, &p->slot, &b, &h, txid2, &amount) == GZ_SG_OK && h != 0 &&
              amount == CHW_FUNDING - 1 && memcmp(txid2, txid1, 32) != 0);
        CHECK(bound_channels(p->sg) == before + 1);
        gz_sg_ch_unbind(p->sg, h);
        h = 0;
        amount = 0;
    }
    chw_label("scope-2", s2.scope);
    memcpy(o2.scope, s2.scope, 32);
    s2.key_index = o2.key_index = 10;
    CHECK(gz_sg_slot_add(p->sg, &s2, pc, pf) == GZ_SG_OK);
    CHECK(gz_sg_slot_add(o->sg, &o2, oc, of) == GZ_SG_OK);
    CHECK(memcmp(pf, p->factory, 33) != 0);   /* the second lobby's factory key is its own */
    CHECK(gz_ch_funding_script(ctx, role == GZ_SG_ROLE_HOST ? pf : of, role == GZ_SG_ROLE_HOST ? of : pf, spk2) ==
          GZ_CH_OK);
    CHECK(gz_ch_bip86_script(ctx, role == GZ_SG_ROLE_HOST ? of : pf, payout2) == GZ_CH_OK);
    CHECK(chw_path(&W, spk2, spk2));
    memset(&b, 0, sizeof b);
    memcpy(b.other_factory, of, 33);
    b.kickoff = W.kickoff;
    b.kickoff_len = W.klen;
    b.leaf = W.leaf;
    b.leaf_len = W.llen;
    b.incarnation = W.incarnation;
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    if (role == GZ_SG_ROLE_MEMBER) {
        b.payout_script = payout2;
        b.payout_len = 34;
    }
    CHECK(gz_sg_test_hold_standin(p->sg, &s2, b.other_factory, b.kickoff, b.kickoff_len, b.leaf, b.leaf_len,
                                  role == GZ_SG_ROLE_MEMBER ? W.member_K : NULL, &b.member) == GZ_SG_OK);
    if (role == GZ_SG_ROLE_MEMBER) b.member = 0;
    before = bound_channels(p->sg);
    /* the first lobby's c: refused, nothing bound, nothing to sign with. Since B9-4 the channel-index
     * register refuses it first (one c, one scope: d2-open.md 4.1), and cannot record it for this lobby */
    b.c = CHW_C;
    CHECK(gz_sg_ch_index(p->sg, &s2, b.c) == GZ_SG_E_INDEX);
    CHECK(gz_sg_ch_bind(p->sg, &s2, &b, &h, txid2, &amount) == GZ_SG_E_INDEX && h == 0 && amount == 0);
    CHECK(memcmp(txid2, zero, 32) == 0);
    CHECK(bound_channels(p->sg) == before);
    /* a fresh c recorded for this lobby: the same call binds, so the refusal was the index's */
    b.c = CHW_C + 2;
    CHECK(gz_sg_ch_index(p->sg, &s2, b.c) == GZ_SG_OK);
    CHECK(gz_sg_ch_bind(p->sg, &s2, &b, &h, txid2, &amount) == GZ_SG_OK && h != 0 && amount == CHW_FUNDING);
    CHECK(memcmp(txid2, W.funding_txid, 32) == 0 && memcmp(txid2, txid1, 32) != 0);
    CHECK(bound_channels(p->sg) == before + 1);
    /* ... with keys the first channel does not have */
    CHECK(gz_sg_ch_basepoints(p->sg, p->slot.scope, CHW_C, &bp1) == GZ_SG_OK &&
          gz_sg_ch_basepoints(p->sg, s2.scope, CHW_C + 2, &bp2) == GZ_SG_OK);
    /* each c answers only its own lobby (d2-open.md 4.1, rev270a M-1) */
    CHECK(gz_sg_ch_basepoints(p->sg, s2.scope, CHW_C, &bp3) == GZ_SG_E_INDEX &&
          gz_sg_ch_basepoints(p->sg, p->slot.scope, CHW_C + 2, &bp3) == GZ_SG_E_INDEX);
    CHECK(memcmp(&bp1, &bp2, sizeof bp1) != 0);
    CHECK(memcmp(bp1.revocation, bp2.revocation, 33) != 0 && memcmp(bp1.delayed, bp2.delayed, 33) != 0 &&
          memcmp(bp1.htlc, bp2.htlc, 33) != 0 && memcmp(bp1.anchor, bp2.anchor, 33) != 0);
    /* the host's static payment basepoint too; a member has none (its output is K) */
    if (role == GZ_SG_ROLE_HOST) CHECK(memcmp(bp1.payment, bp2.payment, 33) != 0);
    else CHECK(memcmp(bp1.payment, zero, 32) == 0 && memcmp(bp2.payment, zero, 32) == 0);
    if (role == GZ_SG_ROLE_MEMBER) {
        CHECK(gz_sg_ch_node_id(p->sg, p->slot.scope, CHW_C, id1) == GZ_SG_OK &&
              gz_sg_ch_node_id(p->sg, s2.scope, CHW_C + 2, id2) == GZ_SG_OK);
        CHECK(gz_sg_ch_node_id(p->sg, s2.scope, CHW_C, id3) == GZ_SG_E_INDEX && memcmp(id3, zero, 32) == 0);
        CHECK(memcmp(id1, id2, 33) != 0);
    }
    /* the first lobby's channel unbound frees its c (a restart binds it again) */
    gz_sg_ch_unbind(p->sg, p->h);
    p->h = 0;
    CHECK(chw_path(&W, W.spk, W.spk));
    CHECK(chw_bind(&W, p, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_OK && p->h != 0);
    fresh_world();
}

/* ---- V-CH-10: no member nonce twice, over many states ---- */
static uint8_t seen[256][66];
static int n_seen;
static int fresh(const uint8_t n[66])
{
    int i;
    for (i = 0; i < n_seen; i++)
        if (memcmp(seen[i], n, 66) == 0) return 0;
    if (n_seen < 256) memcpy(seen[n_seen++], n, 66);
    return 1;
}

static void v_ch_10(void)
{
    gz_ch_state_t st;
    uint64_t n, bal = 330;
    int distinct = 1;
    gz_ch_paid_t paid;
    memset(&paid, 0, sizeof paid);
    memset(paid.preimage, 5, 32);
    paid.cltv_expiry = 500;
    fresh_world();
    n_seen = 0;
    for (n = 0; n < 24; n++) {
        uint8_t vn[66], sig[64], txid[32];
        gz_sg_ch_signed_t s, hs;
        uint32_t np = n % 3 == 2;
        if (n % 3 == 1) bal -= 100;                       /* its own payment, out while pending */
        if (n % 3 == 2) bal += 100 + paid.amount;         /* its own failed, the host's fulfilled */
        chw_state(&W, &st, bal);
        if (n % 3 == 1) {   /* payments both ways, some trimmed */
            st.n_htlcs = 2;
            st.htlcs[0].amount = paid.amount = 5000 + n;
            st.htlcs[0].cltv_expiry = paid.cltv_expiry = 500 + (uint32_t)n;
            st.htlcs[0].offered_by_host = 1;
            gz_ch_sha256(paid.preimage, 32, st.htlcs[0].payment_hash);
            st.htlcs[1].amount = 100;
            st.htlcs[1].cltv_expiry = 600;
        }
        points(&st, n, n % 8);
        /* member: verification nonce for its n, completion */
        CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, n, vn) == GZ_SG_OK);
        distinct &= fresh(vn);
        CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, n, &paid, np, vn, &hs) == GZ_SG_OK);
        CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, n, &paid, np, hs.psig, sig, txid) == GZ_SG_OK);
        CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));
        /* member: signing nonce on the host's n */
        CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, n, vn) == GZ_SG_OK);
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, n, &paid, np, vn, &s) == GZ_SG_OK);
        distinct &= fresh(s.psig + 32);
        /* a resend of the host's n: another fresh nonce */
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, n, &paid, np, vn, &s) == GZ_SG_OK);
        distinct &= fresh(s.psig + 32);
        CHECK(gz_sg_ch_complete(W.host.sg, W.host.h, &st, n, &paid, np, s.psig, sig, txid) == GZ_SG_OK);
        CHECK(chw_spends(&W, &st, GZ_CH_SIDE_HOST, sig, CHW_FUNDING));
    }
    CHECK(distinct && n_seen == 72);
    /* every draw went through the port's secret tag */
    CHECK(W.member.rnd.secret_draws >= 72);
}

/* ---- SIM-CH-7 ---- */
static void sim_ch_7(void)
{
    gz_ch_state_t st, st0;
    gz_sg_ch_bind_t last;
    gz_sg_ch_signed_t s1, s2;
    uint8_t vn[66], vn2[66], sig[64], sig0[64], txid[32], zero[64], other0[32];
    chw_rnd_t before;
    memset(zero, 0, 64);
    fresh_world();
    n_seen = 0;
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(member_commit(&st, 0, sig0, vn) == GZ_SG_OK);
    fresh(vn);
    st0 = st;
    /* ... and the host's 0, as every member that completed its own has (its batch S5 holds both) */
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st0, 0, NULL, 0, vn, &s1) == GZ_SG_OK);
    memcpy(other0, s1.txid, 32);
    points(&st, 1, 1);
    /* (a) n = 1 completed; the host re-sends it under a new signing nonce:
     * ignored, no partial signature produced */
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 1, vn) == GZ_SG_OK);
    fresh(vn);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 1, NULL, 0, vn, &s1) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 1, NULL, 0, s1.psig, sig, txid) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 1, NULL, 0, vn, &s2) == GZ_SG_OK);
    CHECK(memcmp(s1.psig + 32, s2.psig + 32, 66) != 0);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 1, NULL, 0, s2.psig, sig, txid) == GZ_SG_E_NUMBER &&
          memcmp(sig, zero, 64) == 0);

    /* (b) the member's journal rolled back to before 1's completion, with no
     * restore: a restarted signer (memory lost) bound with own_completed = 0,
     * its random generator restored to the same state as before. No nonce
     * survives, so 1 cannot be completed under the old one; a fresh one is
     * drawn (a new incarnation: the same port bytes give another nonce) */
    before = W.member.rnd;
    gz_signer_wipe(W.member.sg);
    {
        gz_sg_config_t c;
        memset(&c, 0, sizeof c);
        c.secp = ctx;
        c.role = GZ_SG_ROLE_MEMBER;
        c.network = GZW_NET_REGTEST;
        c.max_feerate = 1000;
        c.seed.seed = chw_seed_fn;
        c.seed.ctx = &W.member.seed;
        c.random.fill = chw_fill;
        c.random.ctx = &W.member.rnd;
        CHECK(gz_signer_init(W.member.sg, gz_signer_size(), &c) == GZ_SG_OK);
        CHECK(gz_sg_slot_add(W.member.sg, &W.member.slot, W.member.contribution, W.member.factory) == GZ_SG_OK);
        CHECK(gz_sg_ch_index(W.member.sg, &W.member.slot, CHW_C) == GZ_SG_OK);   /* B9-4: recorded again at the start */
    }
    W.incarnation = 2;
    memset(&last, 0, sizeof last);
    last.own_completed = 0;
    last.own_state = &st0;
    last.own_sig = sig0;
    last.other_signed = 0;
    last.other_state = &st0;
    memcpy(last.other_txid, other0, 32);
    CHECK(chw_bind_from(&W, &W.member, &last) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 1, NULL, 0, s2.psig, sig, txid) == GZ_SG_E_NONCE);
    W.member.rnd = before;   /* the generator replays */
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 1, vn2) == GZ_SG_OK);
    CHECK(fresh(vn2));       /* never the nonce drawn before the rollback */
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 1, NULL, 0, vn2, &s2) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 1, NULL, 0, s2.psig, sig, txid) == GZ_SG_OK);
    CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));

    /* (c) a reconnection without a restart while 2 is pending: every secret
     * nonce erased, a fresh verification nonce; the host's signature under
     * the old one no longer completes, the one under the new one does */
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(member_commit(&st, 0, sig, vn) == GZ_SG_OK);
    points(&st, 1, 1);
    CHECK(member_commit(&st, 1, sig, vn) == GZ_SG_OK);
    points(&st, 2, 2);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 2, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 2, NULL, 0, vn, &s1) == GZ_SG_OK);
    CHECK(gz_sg_ch_drop_nonces(W.member.sg, W.member.h) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 2, NULL, 0, s1.psig, sig, txid) == GZ_SG_E_NONCE);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 2, vn2) == GZ_SG_OK && memcmp(vn, vn2, 66) != 0);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 2, NULL, 0, s1.psig, sig, txid) == GZ_SG_E_PSIG);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 2, NULL, 0, vn2, &s2) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 2, NULL, 0, s2.psig, sig, txid) == GZ_SG_OK);
}

/* ---- the HTLC signatures, checked by the receiver (CN-12, CN-14) ---- */
static void htlc_sigs(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66];
    uint32_t nh = 0;
    fresh_world();
    chw_state(&W, &st, 200000);
    st.n_htlcs = 3;
    st.htlcs[0].amount = 50000;
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    st.htlcs[0].payment_hash[0] = 1;
    st.htlcs[1].amount = 30000;
    st.htlcs[1].cltv_expiry = 900;
    st.htlcs[1].payment_hash[0] = 2;
    st.htlcs[2].amount = 1000;   /* trimmed */
    st.htlcs[2].cltv_expiry = 900;
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK);
    CHECK(s.n_htlc == 2 && nh == 2);
    CHECK(gz_ch_check_htlc_sigs(ctx, &c, ht, nh, (const uint8_t(*)[64])s.htlc_sig, s.n_htlc) == GZ_CH_OK);
    CHECK(memcmp(s.htlc_txid[0], ht[0].txid, 32) == 0 && memcmp(s.htlc_txid[1], ht[1].txid, 32) == 0);
    CHECK(memcmp(s.txid, c.txid, 32) == 0);
}

/* ---- SG-1 (CLAIM-SAFETY 1.4, 9.7): the member signs the host's HTLC-timeout
 * of a payment to it only with nSequence D, its own ---- */
static void sg1_claim_delay(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    gz_ch_state_t st, var;
    gz_sg_ch_signed_t s, zero;
    uint8_t vn[66];
    uint32_t nh = 0, i, timeouts = 0;
    /* GZ_CH_CLAIM_DELAY_LEGACY (1) first: a state built before CE-1, restored from an old journal (#354,
     * rev354d-a H1): the member signs nothing new for it */
    static const uint32_t bad[] = {GZ_CH_CLAIM_DELAY_LEGACY, 2, GZ_CH_CLAIM_DELAY_MIN - 1, 143, 145, 288};
    fresh_world();
    CHECK(W.member.sg->cfg.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);   /* the configuration's 0: the default */
    chw_state(&W, &st, 200000);
    st.n_htlcs = 2;
    st.htlcs[0].amount = 50000;   /* to the member: the host's HTLC-timeout on its commitment */
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    st.htlcs[0].payment_hash[0] = 1;
    st.htlcs[1].amount = 30000;   /* from the member: the host's HTLC-success */
    st.htlcs[1].cltv_expiry = 900;
    st.htlcs[1].payment_hash[0] = 2;
    points(&st, 0, 0);
    memset(&zero, 0, sizeof zero);
    /* another D in the state: refused before anything is signed, nothing used up (CN-13: n is still free) */
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        var = st;
        var.claim_delay = (uint16_t)bad[i];
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &var, 0, NULL, 0, vn, &s) == GZ_SG_E_CLAIM);   /* Kills sg1-state */
        CHECK(memcmp(&s, &zero, sizeof s) == 0);
    }
    /* the default: signed, and the signatures are over the transactions with nSequence D */
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 2 && s.n_htlc == 2);
    CHECK(gz_ch_check_htlc_sigs(ctx, &c, ht, nh, (const uint8_t(*)[64])s.htlc_sig, s.n_htlc) == GZ_CH_OK);
    for (i = 0; i < nh; i++) {
        CHECK(memcmp(s.htlc_txid[i], ht[i].txid, 32) == 0);
        if (ht[i].is_success) {
            CHECK(ht[i].tx.in[0].sequence == 1);
            continue;
        }
        timeouts++;
        CHECK(ht[i].tx.in[0].sequence == GZ_CH_CLAIM_DELAY_DEFAULT);
    }
    CHECK(timeouts == 1);
    /* the member's signature on the timeout does not sign the same transaction at nSequence 1 */
    {
        static gz_ch_htlc_tx_t one[1];
        for (i = 0; i < nh && ht[i].is_success; i++) {}
        CHECK(i < nh);
        one[0] = ht[i];
        one[0].tx.in[0].sequence = 1;
        CHECK(gz_ch_sighash(&one[0].tx, &one[0].spent, 0, 0x01, one[0].leaf_hash, one[0].sighash) == GZ_CH_OK);
        CHECK(gz_ch_htlc_sig_check(ctx, &one[0], c.remote_htlc, s.htlc_sig[i], 64) == GZ_CH_E_SIG);
    }
    /* the host's signer signing the member's commitment is not concerned: D is the member's check */
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    var = st;
    var.claim_delay = 288;
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &var, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    /* a member signer configured with D = 288 signs only 288 */
    fresh_world();
    W.member.sg->cfg.claim_delay = 288;
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_CLAIM);   /* 0: the default, 144 */
    var = st;
    var.claim_delay = 288;
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &var, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    /* the configuration: 0 the default, MIN to MAX, nothing else; never from a caller */
    {
        gz_signer_t *x = malloc(gz_signer_size());
        gz_sg_config_t cf;
        CHECK(x != NULL);
        if (!x) return;
        memset(&cf, 0, sizeof cf);
        cf.secp = ctx;
        cf.role = GZ_SG_ROLE_MEMBER;
        cf.network = GZW_NET_REGTEST;
        cf.max_feerate = 1000;
        cf.seed.seed = chw_seed_fn;
        cf.seed.ctx = &W.member.seed;
        cf.random.fill = chw_fill;
        cf.random.ctx = &W.member.rnd;
        cf.claim_delay = GZ_CH_CLAIM_DELAY_MIN - 1;
        CHECK(gz_signer_init(x, gz_signer_size(), &cf) == GZ_SG_E_ARG);   /* Kills sg1-config */
        cf.claim_delay = GZ_CH_CLAIM_DELAY_MAX + 1;
        CHECK(gz_signer_init(x, gz_signer_size(), &cf) == GZ_SG_E_ARG);
        cf.claim_delay = GZ_CH_CLAIM_DELAY_MIN;
        CHECK(gz_signer_init(x, gz_signer_size(), &cf) == GZ_SG_OK && x->cfg.claim_delay == GZ_CH_CLAIM_DELAY_MIN);
        gz_signer_wipe(x);
        cf.claim_delay = 0;
        CHECK(gz_signer_init(x, gz_signer_size(), &cf) == GZ_SG_OK && x->cfg.claim_delay == GZ_CH_CLAIM_DELAY_DEFAULT);
        gz_signer_wipe(x);
        free(x);
    }
}

/* ---- CE-4, SG-2 (CLAIM-SAFETY 5.1, 9.7; RULE-SG:CLAIM_LADDER): the member's
 * claim ladder on the host commitment it last signed, built, judged and
 * signed in the signer; every refusal signs nothing ---- */
static gz_sg_ch_claim_t claims[GZ_CH_CLAIM_MAX_RUNGS];
static gz_ch_claim_rung_t rungs[GZ_CH_CLAIM_MAX_RUNGS];

static int claims_zero(void)
{
    static const gz_sg_ch_claim_t z;
    uint32_t i;
    for (i = 0; i < GZ_CH_CLAIM_MAX_RUNGS; i++)
        if (memcmp(&claims[i], &z, sizeof z) != 0) return 0;
    return 1;
}

/* A refused claim request: GZ_SG_E_CLAIM (or `want`), no rung, nothing written. */
static int claim_refused(const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t pre[32], gz_sg_err_t want)
{
    uint32_t k = 99;
    gz_sg_err_t e = gz_sg_ch_claims(W.member.sg, W.member.h, st, n, htlc, pre, claims, &k);
    return e == want && k == 0 && claims_zero();
}

static void sg2_claims(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st, var;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], pre[32], pre1[32], pre2[32];
    uint32_t k = 0, n = 0, i;
    memset(pre, 7, 32);
    memset(pre1, 8, 32);
    memset(pre2, 9, 32);
    fresh_world();
    chw_state(&W, &st, 200000);
    st.n_htlcs = 3;
    st.htlcs[0].amount = 50000;   /* to the member: the ladder's payment */
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    gz_ch_sha256(pre, 32, st.htlcs[0].payment_hash);
    st.htlcs[1].amount = 30000;   /* from the member */
    st.htlcs[1].cltv_expiry = 900;
    gz_ch_sha256(pre1, 32, st.htlcs[1].payment_hash);
    st.htlcs[2].amount = 1000;    /* to the member, trimmed: no output, no ladder */
    st.htlcs[2].cltv_expiry = 900;
    st.htlcs[2].offered_by_host = 1;
    gz_ch_sha256(pre2, 32, st.htlcs[2].payment_hash);
    points(&st, 0, 0);
    /* nothing signed of the host's yet: no ladder */
    CHECK(claim_refused(&st, 0, 0, pre, GZ_SG_E_CLAIM));
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    /* the ladder: as the channel builds it, each rung signed by the member's HTLC key at pcp_host */
    CHECK(gz_sg_ch_claims(W.member.sg, W.member.h, &st, 0, 0, pre, claims, &k) == GZ_SG_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK && memcmp(c.txid, s.txid, 32) == 0);
    CHECK(gz_ch_claim_ladder(ctx, &st, &c, 0, W.payout, 34, rungs, GZ_CH_CLAIM_MAX_RUNGS, &n) == GZ_CH_OK);
    CHECK(k == 21 && n == k);
    for (i = 0; i < k && i < n; i++) {
        static uint8_t raw[GZ_SG_CH_CLAIM_RAW];
        gz_ch_claim_rung_t r = rungs[i];
        size_t len = 0;
        /* the signature, the witness's first item: after version, marker, flag, the input, the output */
        const size_t at = 4 + 2 + 1 + 32 + 4 + 1 + 4 + 1 + 8 + 1 + 34 + 1 + 1;
        CHECK(claims[i].rung == i && claims[i].n_rungs == k && claims[i].lock == r.lock && claims[i].lock == 1 + 2 * i);
        CHECK(claims[i].fee == r.fee && claims[i].vsize == r.vsize && memcmp(claims[i].txid, r.txid, 32) == 0);
        CHECK(claims[i].len > at + 64 && claims[i].raw[at - 1] == 64);
        /* it finalizes the channel's own rung (gz_ch_claim_finalize verifies under the leaf's key) */
        CHECK(gz_ch_claim_finalize(ctx, &r, claims[i].raw + at, pre) == GZ_CH_OK);
        CHECK(gz_ch_tx_serialize(&r.tx, 1, raw, sizeof raw, &len) == GZ_CH_OK);
        CHECK(len == claims[i].len && memcmp(raw, claims[i].raw, len) == 0);
        /* CS-15: the member's payout script, and the top's fee p - 330 */
        CHECK(r.tx.out[0].len == 34 && memcmp(r.tx.out[0].script, W.payout, 34) == 0);
    }
    CHECK(k > 0 && claims[k - 1].fee == 50000 - 330);
    /* SG-2's refusals, each signing nothing */
    {
        uint8_t bad[32];
        memcpy(bad, pre, 32);
        bad[31] ^= 1;
        CHECK(claim_refused(&st, 0, 0, bad, GZ_SG_E_CLAIM));     /* Kills sg2-secret */
        CHECK(claim_refused(&st, 0, 1, pre1, GZ_SG_E_CLAIM));    /* the member's own payment */
        CHECK(claim_refused(&st, 0, 2, pre2, GZ_SG_E_CLAIM));    /* trimmed */
        CHECK(claim_refused(&st, 0, 3, pre, GZ_SG_E_CLAIM));     /* no such payment */
        CHECK(claim_refused(&st, 1, 0, pre, GZ_SG_E_CLAIM));     /* a number not signed; Kills sg2-number */
        var = st;
        var.claim_delay = 288;                                  /* SG-1: another D */
        CHECK(claim_refused(&var, 0, 0, pre, GZ_SG_E_CLAIM));   /* Kills sg2-delay */
        var = st;
        var.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;             /* a state built before CE-1: not claim-safe */
        CHECK(claim_refused(&var, 0, 0, pre, GZ_SG_E_CLAIM));
        var = st;
        var.member_balance -= 1000;                             /* not the commitment signed at 0 */
        CHECK(claim_refused(&var, 0, 0, pre, GZ_SG_E_CLAIM));   /* Kills sg2-txid */
        CHECK(gz_sg_ch_claims(W.host.sg, W.host.h, &st, 0, 0, pre, claims, &k) == GZ_SG_E_KIND && k == 0);   /* Kills sg2-role */
        CHECK(claim_refused(NULL, 0, 0, pre, GZ_SG_E_ARG));
        CHECK(claim_refused(&st, 0, 0, NULL, GZ_SG_E_ARG));
    }
    /* once the member has signed the host's next commitment, the older one gets no ladder */
    var = st;
    var.htlcs[0].cltv_expiry = 801;
    memcpy(var.pcp_host, host_point[1], 33);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 1, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &var, 1, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(claim_refused(&st, 0, 0, pre, GZ_SG_E_CLAIM));
    CHECK(gz_sg_ch_claims(W.member.sg, W.member.h, &var, 1, 0, pre, claims, &k) == GZ_SG_OK && k == 21);
    /* the signer's scratch is left zero */
    {
        static const gz_ch_claim_rung_t z;
        CHECK(memcmp(&W.member.sg->ch_claim[0], &z, sizeof z) == 0);
    }
}

/* ---- spec/safety-rule.md 3b (AX-R1, AX-R4; owner ruling 9): the register of automatic families ---- */
static gz_ch_penalty_signed_t ax_pen[GZ_CH_MAX_PENALTY];

static int ax_pen_zero(void)
{
    static const gz_ch_penalty_signed_t z;
    uint32_t i;
    for (i = 0; i < GZ_CH_MAX_PENALTY; i++)
        if (memcmp(&ax_pen[i], &z, sizeof z) != 0) return 0;
    return 1;
}

/* A state with one payment to the member (the claim's) and the host's commitment 0 signed by the member, so both
 * automatic ladders of the signer, AX-1's penalties (with the host's secret 0) and AX-2's claims, can be asked for. */
static void ax_state(gz_ch_state_t *st, uint8_t pre[32])
{
    gz_sg_ch_signed_t s;
    uint8_t vn[66];
    memset(pre, 7, 32);
    fresh_world();
    chw_state(&W, st, 200000);
    st->n_htlcs = 1;
    st->htlcs[0].amount = 50000;
    st->htlcs[0].cltv_expiry = 800;
    st->htlcs[0].offered_by_host = 1;
    gz_ch_sha256(pre, 32, st->htlcs[0].payment_hash);
    points(st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
}

#ifndef GZ_AX_TEST_DROP
/* RULE-SG:AX_REGISTERED: every family signed today admitted; an unknown label, 0, and every planned family
 * (backed, coin, cover, late, ...) refused, as a peer, a tower or a restored journal would name them. The signer's
 * two ladders of registered families sign exactly as before (no behaviour change for a registered family). */
static void ax_register(void)
{
    static const uint32_t in_code[] = {GZ_AX_PENALTY, GZ_AX_CLAIM, GZ_AX_PAYOUT, GZ_AX_TREE, GZ_AX_DISTRIBUTION,
                                       GZ_AX_ANCHOR_CHILD, GZ_AX_HOST_COMMIT, GZ_AX_HOST_HTLC, GZ_AX_HELD_CLOSE};
    static const uint32_t refused[] = {GZ_AX_NONE, GZ_AX_BACKED, GZ_AX_COIN, GZ_AX_COVER, GZ_AX_LATE,
                                       GZ_AX_HOOKED_TWIN, GZ_AX_TOWER_CHILD, GZ_AX_SALE_STEP, GZ_AX_POISON,
                                       GZ_AX_HOST_SWEEP, GZ_AX_TIMED_VERSION, GZ_AX_RENEWAL, GZ_AX_DESTROY_TIMEOUT,
                                       GZ_AX_END_, 0x7e57u, 0xffffu, 0x10001u};
    gz_ch_state_t st;
    uint8_t pre[32];
    uint32_t i, np = 99, k = 99;
    size_t nf = 0;
    static gz_chw_file_t wf;
    /* Kills ax-gate-admit-any, ax-reg-planned, ax-reg-unknown and ax-reg-match. */
    for (i = 0; i < sizeof in_code / sizeof in_code[0]; i++) CHECK(gz_sg_ax_admit(in_code[i]) == GZ_SG_OK);
    for (i = 0; i < sizeof refused / sizeof refused[0]; i++) CHECK(gz_sg_ax_admit(refused[i]) == GZ_SG_E_AX_FAMILY);
    /* every family of the table, labels 1 to 21, one row each. Kills ax-reg-count. */
    CHECK(gz_ax_families(&nf) != NULL && nf == (size_t)(GZ_AX_END_ - 1));
    ax_state(&st, pre);
    CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, &st, host_secret[0], ax_pen, &np) == GZ_SG_OK && np > 0);
    CHECK(gz_sg_ch_claims(W.member.sg, W.member.h, &st, 0, 0, pre, claims, &k) == GZ_SG_OK && k == 21);
    /* the watch engine holds the penalties under AX-1 only: under AX-2's label (a family the register admits, but
     * not the penalties'), a planned one or an unknown one, nothing is held. Kills ax-watch-label. */
    gz_chw_init(&wf, W.funding_txid, 0);
    CHECK(gz_chw_add_family(&wf, GZ_AX_CLAIM, 0, ax_pen, np) == GZ_CHW_E_FAMILY && wf.n_entries == 0);
    CHECK(gz_chw_add_family(&wf, GZ_AX_LATE, 0, ax_pen, np) == GZ_CHW_E_FAMILY && wf.n_entries == 0);
    CHECK(gz_chw_add_family(&wf, 0x7e57u, 0, ax_pen, np) == GZ_CHW_E_FAMILY && wf.n_entries == 0);
    CHECK(gz_chw_add_family(&wf, GZ_AX_PENALTY, 0, ax_pen, np) == GZ_CHW_OK && wf.n_entries == 1);
    /* the check comes first: a malformed request is still refused as before, by its own error */
    CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, NULL, host_secret[0], ax_pen, &np) == GZ_SG_E_ARG && np == 0 &&
          ax_pen_zero());
    CHECK(gz_sg_ch_claims(W.member.sg, W.member.h, NULL, 0, 0, pre, claims, &k) == GZ_SG_E_ARG && k == 0);
    /* no signer at all: refused as malformed, the signer's memory never reached (under UBSan, a member access
     * through the null signer before the check failed here) */
    {
        static const uint8_t vn0[66];
        gz_sg_ch_signed_t so;
        CHECK(gz_sg_ch_penalties(NULL, W.member.h, &st, host_secret[0], ax_pen, &np) == GZ_SG_E_ARG && np == 0);
        CHECK(gz_sg_ch_claims(NULL, W.member.h, &st, 0, 0, pre, claims, &k) == GZ_SG_E_ARG && k == 0);
        CHECK(gz_sg_ch_sign_other(NULL, W.member.h, &st, 0, NULL, 0, vn0, &so) == GZ_SG_E_ARG);
        /* the same for the member's own commitment (review b L-3): refused before the signer's memory is reached */
        {
            static const uint8_t psig0[GZ_SG_CH_PSIG_LEN];
            static gz_sg_ch_own_t own;
            uint8_t sig[64], txid[32];
            CHECK(gz_sg_ch_complete(NULL, W.member.h, &st, 0, NULL, 0, psig0, sig, txid) == GZ_SG_E_ARG);
            CHECK(gz_sg_ch_sign_own(NULL, W.member.h, &st, 0, NULL, 0, &own) == GZ_SG_E_ARG);
        }
    }
}

/* ---- spec/safety-rule.md 3b.2 (audit of #382, M-2): what stands before each automatic signature of the signer's
 * channel operations. The register's run-time admit is a constant in a product build, so for each family this
 * shows the content checks 3b.2 names: a request that fails one of them is refused with its own error, its output
 * zeroed, no signing nonce made and no number taken; the same request without the fault is signed. No tool
 * checks the order of those checks in the source: these tests are what holds it. ---- */
static const sg_ch_t *axc_chan(void)
{
    for (size_t i = 0; i < GZ_SG_CH_MAX; i++)
        if (W.member.sg->chans[i].used && W.member.sg->chans[i].c == CHW_C) return &W.member.sg->chans[i];
    return NULL;
}

/* The member's signature on the host's commitment 0 of `bad`, refused: the error, the output zeroed, no signing
 * nonce made (the signer's nonce counter) and no number taken. */
static void axc_other_refused(const gz_ch_state_t *bad, const uint8_t vn[66], gz_sg_err_t want, int line)
{
    static const gz_sg_ch_signed_t zero;
    gz_sg_ch_signed_t s;
    const sg_ch_t *ch = axc_chan();
    uint64_t counter = W.member.sg->ch_counter, other_n = ch ? ch->other_n : 0;
    gz_sg_err_t e;
    memset(&s, 0xAA, sizeof s);
    e = gz_sg_ch_sign_other(W.member.sg, W.member.h, bad, 0, NULL, 0, vn, &s);
    if (e != want) printf("  axc_other_refused at line %d: got %d want %d\n", line, (int)e, (int)want);
    CHECK(e == want && memcmp(&s, &zero, sizeof s) == 0);
    CHECK(ch && W.member.sg->ch_counter == counter && ch->other_n == other_n);
}
#define AXC_OTHER_REFUSED(bad, vn, want) axc_other_refused((bad), (vn), (want), __LINE__)

/* The faults of the state's binding to the bound channel (ch_state_ok), common to the four operations. */
static void axc_bind_fault(const gz_ch_state_t *st, int which, gz_ch_state_t *bad, gz_sg_err_t *want)
{
    *bad = *st;
    *want = which < 3 ? GZ_SG_E_OUTPOINT : GZ_SG_E_KIND;
    if (which == 0) bad->funding_txid[0] ^= 1;                              /* another outpoint */
    if (which == 1) bad->funding_vout ^= 1;
    if (which == 2) bad->funding_amount += 1;                               /* another amount */
    if (which == 3) memcpy(bad->member.delayed, st->host.delayed, 33);      /* a key that is not this signer's */
    if (which == 4) memcpy(bad->member.revocation, st->host.revocation, 33);
    if (which == 5) memcpy(bad->member.htlc, st->host.htlc, 33);
}
#define AXC_BIND_FAULTS 6

/* AX-11, the host's commitment: no run-time admit; the state's binding, the claim delay and the signer's own build
 * of the commitment stand before the nonce and the partial signature. */
static void axc_host_commit(void)
{
    gz_ch_state_t st, bad;
    gz_sg_ch_signed_t s;
    gz_sg_err_t want;
    uint8_t vn[66];
    uint64_t counter;
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    for (int f = 0; f < AXC_BIND_FAULTS; f++) {
        axc_bind_fault(&st, f, &bad, &want);
        AXC_OTHER_REFUSED(&bad, vn, want);
    }
    bad = st;
    bad.claim_delay = GZ_CH_CLAIM_DELAY_LEGACY;         /* SG-1: not this signer's D */
    AXC_OTHER_REFUSED(&bad, vn, GZ_SG_E_CLAIM);
    bad = st;
    memset(bad.pcp_host, 0, 33);                        /* no commitment can be built of it */
    AXC_OTHER_REFUSED(&bad, vn, GZ_SG_E_ARG);
    /* the same state without a fault: one nonce, one signature, the number taken */
    counter = W.member.sg->ch_counter;
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 0);
    CHECK(W.member.sg->ch_counter == counter + 1 && axc_chan() && axc_chan()->other_n == 0);
}

/* AX-17, the host's HTLC second stages: the run-time admit (a constant; ax_drop_signer_17 shows its refusal), and
 * the same content checks as AX-11 before the first signature, with the built timeouts' nSequence D. */
static void axc_host_htlc(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    gz_ch_state_t st, bad;
    gz_sg_ch_signed_t s;
    gz_sg_err_t want;
    uint8_t vn[66];
    uint32_t nh = 0;
    fresh_world();
    chw_state(&W, &st, 200000);
    st.n_htlcs = 2;
    st.htlcs[0].amount = 50000;   /* to the member: the host's HTLC-timeout */
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    st.htlcs[0].payment_hash[0] = 1;
    st.htlcs[1].amount = 30000;   /* from the member: the host's HTLC-success */
    st.htlcs[1].cltv_expiry = 900;
    st.htlcs[1].payment_hash[0] = 2;
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    for (int f = 0; f < AXC_BIND_FAULTS; f++) {
        axc_bind_fault(&st, f, &bad, &want);
        AXC_OTHER_REFUSED(&bad, vn, want);
    }
    bad = st;
    bad.claim_delay = (uint16_t)(GZ_CH_CLAIM_DELAY_MIN - 1);
    AXC_OTHER_REFUSED(&bad, vn, GZ_SG_E_CLAIM);
    bad = st;
    bad.n_htlcs = GZ_CH_MAX_HTLC + 1;                   /* more payments than a commitment holds: nothing built */
    AXC_OTHER_REFUSED(&bad, vn, GZ_SG_E_ARG);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 2);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 2);
    CHECK(gz_ch_check_htlc_sigs(ctx, &c, ht, nh, (const uint8_t(*)[64])s.htlc_sig, s.n_htlc) == GZ_CH_OK);
}

/* AX-1, the penalty ladders: the run-time admit first (a constant; ax_drop_signer_1), then the state's binding,
 * the revoked commitment's secret and the signer's own build of the penalties, before the first signature. */
static void axc_penalty(void)
{
    gz_ch_state_t st, bad;
    gz_sg_err_t want;
    uint8_t pre[32];
    uint32_t np = 99;
    ax_state(&st, pre);
    for (int f = 0; f < AXC_BIND_FAULTS; f++) {
        axc_bind_fault(&st, f, &bad, &want);
        np = 99;
        CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, &bad, host_secret[0], ax_pen, &np) == want && np == 0 &&
              ax_pen_zero());
    }
    np = 99;                                            /* CH-23: another commitment's secret */
    CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, &st, host_secret[1], ax_pen, &np) == GZ_SG_E_SECRET && np == 0 &&
          ax_pen_zero());
    np = 99;                                            /* the host's signer signs no penalty of the member's */
    CHECK(gz_sg_ch_penalties(W.host.sg, W.host.h, &st, host_secret[0], ax_pen, &np) == GZ_SG_E_KIND && np == 0 &&
          ax_pen_zero());
    CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, &st, host_secret[0], ax_pen, &np) == GZ_SG_OK && np > 0);
}

/* AX-2, the claim ladder: the run-time admit first (a constant; ax_drop_signer_2), then the state's binding, the
 * signer's own D, the payment's secret, the host commitment this signer last signed, and the ladder judged whole,
 * before the first signature. */
static void axc_claim(void)
{
    gz_ch_state_t st, bad;
    gz_sg_err_t want;
    uint8_t pre[32], other[32];
    uint32_t k = 99;
    ax_state(&st, pre);
    memset(other, 8, 32);
    for (int f = 0; f < AXC_BIND_FAULTS; f++) {
        axc_bind_fault(&st, f, &bad, &want);
        CHECK(claim_refused(&bad, 0, 0, pre, want));
    }
    bad = st;
    bad.claim_delay = (uint16_t)(GZ_CH_CLAIM_DELAY_MIN - 1);   /* SG-1: not this signer's D */
    CHECK(claim_refused(&bad, 0, 0, pre, GZ_SG_E_CLAIM));
    CHECK(claim_refused(&st, 0, 0, other, GZ_SG_E_CLAIM));    /* not the payment's secret */
    CHECK(claim_refused(&st, 0, 1, pre, GZ_SG_E_CLAIM));      /* no such payment */
    CHECK(claim_refused(&st, 1, 0, pre, GZ_SG_E_CLAIM));      /* a commitment this signer has not signed */
    bad = st;
    bad.commit_feerate = 200;                                  /* another commitment for the number it signed */
    CHECK(claim_refused(&bad, 0, 0, pre, GZ_SG_E_CLAIM));
    bad = st;
    bad.htlcs[0].offered_by_host = 0;                          /* a payment from the member: nothing to claim */
    CHECK(claim_refused(&bad, 0, 0, pre, GZ_SG_E_CLAIM));
    CHECK(gz_sg_ch_claims(W.member.sg, W.member.h, &st, 0, 0, pre, claims, &k) == GZ_SG_OK && k == 21);
}

/* ---- spec/channel.md 10.3c, the proposal that the signer derive this script (audit of #382, M-4; decision
 * D-axfix-5): TODAY'S BEHAVIOUR, written down so that the change the proposal asks for must change this test
 * knowingly. The signer takes the script its penalties and claims pay to from the caller at bind
 * (gz_sg_ch_bind_t.payout_script) and derives nothing: a channel bound with a script of a key that is not the
 * wallet's (here the host's factory key) is accepted, and both ladders are signed paying that script. When the
 * signer derives the script from the wallet's own keys, this bind is refused and this test turns into that
 * refusal. ---- */
static int axc_holds(const uint8_t *raw, size_t len, const uint8_t script[34])
{
    for (size_t at = 0; at + 34 <= len; at++)
        if (memcmp(raw + at, script, 34) == 0) return 1;
    return 0;
}

static void payout_script_as_bound_today(void)
{
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], pre[32], own[34], foreign[34];
    uint32_t np = 0, k = 0, i;
    memset(pre, 7, 32);
    fresh_world();
    memcpy(own, W.payout, 34);
    CHECK(gz_ch_bip86_script(ctx, W.host.factory, foreign) == GZ_CH_OK && memcmp(foreign, own, 34) != 0);
    /* the member's channel bound again, the caller naming the host's key as the member's payout script */
    gz_sg_ch_unbind(W.member.sg, W.member.h);
    memcpy(W.payout, foreign, 34);
    CHECK(chw_bind(&W, &W.member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) == GZ_SG_OK);   /* accepted today */
    chw_state(&W, &st, 200000);
    st.n_htlcs = 1;
    st.htlcs[0].amount = 50000;
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    gz_ch_sha256(pre, 32, st.htlcs[0].payment_hash);
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, &st, host_secret[0], ax_pen, &np) == GZ_SG_OK && np > 0);
    for (i = 0; i < np; i++)
        CHECK(axc_holds(ax_pen[i].raw, ax_pen[i].len, foreign) && !axc_holds(ax_pen[i].raw, ax_pen[i].len, own));
    CHECK(gz_sg_ch_claims(W.member.sg, W.member.h, &st, 0, 0, pre, claims, &k) == GZ_SG_OK && k > 0);
    for (i = 0; i < k; i++)
        CHECK(axc_holds(claims[i].raw, claims[i].len, foreign) && !axc_holds(claims[i].raw, claims[i].len, own));
    memcpy(W.payout, own, 34);
}
#else
/* The register compiled without one family (GZ_AX_TEST_DROP, ctests ax_drop_signer_1 and _2): the signer refuses
 * that family's ladder first, on a request it signs in the full build, with nothing signed and its outputs zeroed;
 * the other family still signs. The watch engine refuses the penalties when AX-1 is the family dropped. Kills
 * ax-gate-penalties, ax-gate-claims, ax-watch-family, ax-watch-label (drop 2: AX-2's label), ax-watch-add-label
 * (drop 2: the penalties held under AX-1) and ax-watch-admit
 * (drop 1) (signer/tests/mutants.d/lblexc.txt). */
#ifdef GZ_AX_TEST_DROP
/* The register compiled without AX-17, the host's HTLC second stages (ctest ax_drop_signer_17; reviews a M1, b M-1):
 * the member's signature on the host's commitment with a payment on it is refused first, for the family, nothing
 * signed and its output zeroed; the same commitment without a payment, which carries no HTLC transaction, is
 * signed (AX-11 is registered); the host's signer signs the member's copies, the host's own. */
static void ax_drop17(void)
{
    gz_ch_state_t st, none;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], pre[32];
    CHECK(gz_sg_ax_admit(GZ_AX_HOST_HTLC) == GZ_SG_E_AX_FAMILY);
    CHECK(gz_sg_ax_admit(GZ_AX_HOST_COMMIT) == GZ_SG_OK);
    memset(pre, 7, 32);
    fresh_world();
    chw_state(&W, &st, 200000);
    st.n_htlcs = 1;
    st.htlcs[0].amount = 50000;
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    gz_ch_sha256(pre, 32, st.htlcs[0].payment_hash);
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    memset(&s, 0xaa, sizeof s);
    /* the host's commitment with one payment refused for AX-17. Kills ax-gate-host-htlc, ax-gate-host-htlc-side
     * and ax-gate-host-htlc-none (signer/tests/mutants.d/lblexc.txt). */
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_AX_FAMILY);
    {
        static const gz_sg_ch_signed_t zero;
        CHECK(memcmp(&s, &zero, sizeof s) == 0);
    }
    none = st;
    none.n_htlcs = 0;
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &none, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 0);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 1);
}
#endif

static void ax_drop(void)
{
    static gz_chw_file_t f;
    gz_ch_state_t st;
    uint8_t pre[32];
    uint32_t np = 99, k = 99;
    gz_sg_err_t ep, ec;
    if (GZ_AX_TEST_DROP == GZ_AX_HOST_HTLC) {
        ax_drop17();
        return;
    }
    CHECK(gz_sg_ax_admit(GZ_AX_TEST_DROP) == GZ_SG_E_AX_FAMILY);
    /* the dropped row is left with label 0, which names no family. Kills ax-reg-none. */
    CHECK(gz_sg_ax_admit(GZ_AX_NONE) == GZ_SG_E_AX_FAMILY);
    ax_state(&st, pre);
    memset(ax_pen, 0xaa, sizeof ax_pen);
    memset(claims, 0xaa, sizeof claims);
    ep = gz_sg_ch_penalties(W.member.sg, W.member.h, &st, host_secret[0], ax_pen, &np);
    ec = gz_sg_ch_claims(W.member.sg, W.member.h, &st, 0, 0, pre, claims, &k);
    gz_chw_init(&f, W.funding_txid, 0);
#if GZ_AX_TEST_DROP == 1
    CHECK(ep == GZ_SG_E_AX_FAMILY && np == 0 && ax_pen_zero());
    CHECK(ec == GZ_SG_OK && k == 21);
    /* a malformed request: the family's refusal comes before every other check */
    CHECK(gz_sg_ch_penalties(NULL, 0, NULL, NULL, ax_pen, &np) == GZ_SG_E_AX_FAMILY);
    CHECK(gz_chw_add(&f, 0, ax_pen, 1) == GZ_CHW_E_FAMILY && f.n_entries == 0);
#else
    CHECK(ec == GZ_SG_E_AX_FAMILY && k == 0 && claims_zero());
    CHECK(ep == GZ_SG_OK && np > 0 && !ax_pen_zero());
    CHECK(gz_sg_ch_claims(NULL, 0, NULL, 0, 0, NULL, claims, &k) == GZ_SG_E_AX_FAMILY);
    /* the watch engine holds the penalties AX-1 signed, and nothing under another family's label */
    CHECK(gz_chw_add_family(&f, GZ_AX_CLAIM, 0, ax_pen, np) == GZ_CHW_E_FAMILY && f.n_entries == 0);
    CHECK(gz_chw_add(&f, 0, ax_pen, np) == GZ_CHW_OK && f.n_entries == 1);
#endif
}
#endif

/* ---- refusals: frozen, wrong role, foreign basepoints ---- */
static void refusals(void)
{
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], sec[32];
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    /* the state carries another key as the host's own basepoint */
    {
        gz_ch_state_t bad = st;
        bad.host.htlc[5] ^= 1;
        bad.host.htlc[0] = st.member.htlc[0];
        memcpy(bad.host.htlc, st.member.htlc, 33);
        CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &bad, 0, NULL, 0, vn, &s) == GZ_SG_E_KIND);
    }
    CHECK(gz_sg_ch_member_secret(W.host.sg, W.host.h, 0, sec) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_point(W.host.sg, W.host.h, 0, vn) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_vnonce(W.member.sg, 0, 0, vn) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_vnonce(W.member.sg, GZ_SG_CH_MAX + 1, 0, vn) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, GZ_SG_CH_MAX_N + 1, vn) == GZ_SG_E_ARG);
    /* dropping the slot unbinds the channel */
    gz_sg_slot_drop(W.member.sg, W.member.slot.scope);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_E_ARG);
}

#endif

/* CN-1b (solo-3; RS-6's leaf-pair half): a channel bound on a leaf-pair
 * factory's leaf signs only states of that leaf form, whose member
 * commitment carries 0xFFFFFFFE. A state naming the solo form (nSequence 1)
 * or a form no factory has is refused by every signing operation, with no
 * signature, no nonce used and no number taken. Not part of rule 8 (CH-1):
 * built and run in the CH1-off build as well. */
#if GZ_CH_RULE_OFF == 0 || GZ_CH_RULE_OFF == 35 /* GZ_CH_RULE_CLAIM_DELAY */
/* RULE-SG:CLAIM_DELAY_TX (SG-1): every host HTLC-timeout as built carries
 * the signer's D before the member signs it. With rule 35 off the channel
 * builder leaves the host's timeout at nSequence 1 while the state names the
 * signer's own D: only this check stands between the member and a timeout
 * the host may confirm at once, and it refuses with nothing signed and the
 * number still free. Built on (rule 0), the same state is signed with D on
 * the timeout. (Fix round 1 of #354: review A L-2, review B L-2.) */
static void sg1_claim_delay_tx(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    gz_ch_state_t st, none;
    gz_sg_ch_signed_t s, zero;
    uint8_t vn[66];
    uint32_t nh = 0, i, timeouts = 0;
    fresh_world();
    chw_state(&W, &st, 200000);
    none = st;
    st.n_htlcs = 2;
    st.htlcs[0].amount = 50000;   /* to the member: the host's HTLC-timeout */
    st.htlcs[0].cltv_expiry = 800;
    st.htlcs[0].offered_by_host = 1;
    st.htlcs[0].payment_hash[0] = 1;
    st.htlcs[1].amount = 30000;   /* from the member: the host's HTLC-success */
    st.htlcs[1].cltv_expiry = 900;
    st.htlcs[1].payment_hash[0] = 2;
    points(&st, 0, 0);
    points(&none, 0, 0);
    memset(&zero, 0, sizeof zero);
    CHECK(gz_ch_claim_delay(st.claim_delay) == W.member.sg->cfg.claim_delay);   /* RULE-SG:CLAIM_DELAY passes */
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 2);
    for (i = 0; i < nh; i++) {
        if (ht[i].is_success) continue;
        timeouts++;
        CHECK(ht[i].tx.in[0].sequence == (GZ_CH_RULE(GZ_CH_RULE_CLAIM_DELAY) ? GZ_CH_CLAIM_DELAY_DEFAULT : 1u));
    }
    CHECK(timeouts == 1);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_CLAIM_DELAY)) {
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK && s.n_htlc == 2);
        return;
    }
    /* rule off: the timeout at nSequence 1 is refused, nothing signed; Kills sg1-tx */
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_CLAIM);
    CHECK(memcmp(&s, &zero, sizeof s) == 0);
    /* the refusal is that transaction's: the same number without the payment
     * to the member (no timeout) is still free and signed */
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &none, 0, NULL, 0, vn, &s) == GZ_SG_OK);
}
#endif

#if GZ_CH_RULE_OFF == 0 || GZ_CH_RULE_OFF == 8 /* GZ_CH_RULE_CH1 */
static void cn_1b_pair(void)
{
    static const gz_sg_ch_signed_t zs;
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    gz_sg_ch_own_t own;
    static gz_ch_penalty_signed_t pen[GZ_CH_MAX_PENALTY];
    uint8_t vn[66], hvn[66], sig[64], txid[32], zero[64];
    uint32_t np = 9;
    fresh_world();
    memset(zero, 0, sizeof zero);
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(st.leaf_form == GZ_CH_LEAF_FORM_PAIR);   /* a state built as before: a leaf-pair factory's */
    CHECK(W.member.sg->chans[W.member.h - 1].member_seq == GZ_CH_SEQ_MEMBER_PAIR &&
          W.host.sg->chans[W.host.h - 1].member_seq == GZ_CH_SEQ_MEMBER_PAIR);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, hvn) == GZ_SG_OK);
    for (uint8_t form = GZ_CH_LEAF_FORM_SOLO; form != 0; form = form == GZ_CH_LEAF_FORM_SOLO ? 2 : 0) {
        st.leaf_form = form;
        CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT &&
              memcmp(&s, &zs, sizeof s) == 0);
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, hvn, &s) == GZ_SG_E_OUTPOINT);
        CHECK(W.host.sg->chans[W.host.h - 1].other_n == GZ_SG_CH_NONE &&
              W.member.sg->chans[W.member.h - 1].other_n == GZ_SG_CH_NONE);
    }
    /* the leaf-pair form signs, and the member's completion is refused with the solo form, its nonce kept */
    st.leaf_form = GZ_CH_LEAF_FORM_PAIR;
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    st.leaf_form = GZ_CH_LEAF_FORM_SOLO;
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_E_OUTPOINT &&
          memcmp(sig, zero, 64) == 0);
    st.leaf_form = GZ_CH_LEAF_FORM_PAIR;
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
    CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));
    {
        static gz_ch_commit_t c;
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK && c.tx.in[0].sequence == 0xFFFFFFFEu &&
              memcmp(c.txid, txid, 32) == 0);
    }
    /* the member's own children and its penalties: refused with the solo form too */
    st.leaf_form = GZ_CH_LEAF_FORM_SOLO;
    CHECK(gz_sg_ch_sign_own(W.member.sg, W.member.h, &st, 0, NULL, 0, &own) == GZ_SG_E_OUTPOINT);
    CHECK(gz_sg_ch_penalties(W.member.sg, W.member.h, &st, host_secret[0], pen, &np) == GZ_SG_E_OUTPOINT && np == 0);
    st.leaf_form = GZ_CH_LEAF_FORM_PAIR;
    CHECK(gz_sg_ch_sign_own(W.member.sg, W.member.h, &st, 0, NULL, 0, &own) == GZ_SG_OK);
}
#endif

/* Rule 8, CH1 (CN-3a, D2B-18): the leaf kickoff's output into the leaf
 * carries the same key as the channel output. A commitment spending it is
 * refused by both signers, with no partial signature. Off: both sign, and
 * the result is a valid spend of the kickoff's output, so the leaf
 * transaction can never confirm: the member's channel and its exit path are
 * gone. */
static void rule_ch1(void)
{
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], sig[64], txid[32];
    gz_sg_err_t e1, e2;
    fresh_world();
    chw_state(&W, &st, 0);
    memcpy(st.funding_txid, W.kick_txid, 32);
    st.funding_amount = CHW_KICK;
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    e1 = gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s);
    e2 = gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s.psig, sig, txid);
    if (GZ_CH_RULE(GZ_CH_RULE_CH1)) {
        static const gz_sg_ch_signed_t zero;
        CHECK(e1 == GZ_SG_E_OUTPOINT && memcmp(&s, &zero, sizeof s) == 0);
        CHECK(e2 == GZ_SG_E_OUTPOINT);
        /* the member signs no host commitment spending it either */
        CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT);
        /* nor another output of the leaf */
        chw_state(&W, &st, 0);
        st.funding_vout = 1;
        points(&st, 0, 0);
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_E_OUTPOINT);
    } else {
        CHECK(e1 == GZ_SG_OK && e2 == GZ_SG_OK);
        CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_KICK));   /* the loss: the leaf's input is spent */
    }
}

/* Rule 9, NONCE_ONCE (CN-8): a secret nonce completes one commitment once and
 * is erased. Off: the host re-sends n under a second signing nonce and the
 * member completes again with the same secret nonce: one secret nonce under
 * two aggregate nonces, which reveals the member's factory key (BIP 327). */
static void rule_nonce_once(void)
{
    gz_ch_state_t st;
    gz_sg_ch_signed_t s1, s2;
    uint8_t vn[66], sig1[64], sig2[64], txid[32];
    gz_sg_err_t e;
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0, 0);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s1) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s2) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s1.psig, sig1, txid) == GZ_SG_OK);
    e = gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s2.psig, sig2, txid);
    if (GZ_CH_RULE(GZ_CH_RULE_NONCE_ONCE)) {
        CHECK(e == GZ_SG_E_NUMBER);
    } else {
        /* the loss: two signatures of one message, the member's same
         * verification nonce, two different aggregate nonces (R) */
        CHECK(e == GZ_SG_OK);
        CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig1, CHW_FUNDING) &&
              chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig2, CHW_FUNDING));
        CHECK(memcmp(sig1, sig2, 32) != 0);
    }
}

/* Rule 10, REVEAL (9.3, 9.4): the member releases its per-commitment secret
 * n only once n + 1 is completed. Off: it releases the secret of its latest
 * commitment, and the host, with its own revocation basepoint's secret,
 * holds the revocation key of that commitment: it can take the member's
 * to_local by the revoke leaf the moment the member broadcasts. */
static void rule_reveal(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint8_t vn[66], sig[64], sec[32], rb[32], rev[32], pub[33];
    gz_sg_err_t e;
    fresh_world();
    chw_state(&W, &st, 300000);
    points(&st, 0, 0);
    CHECK(member_commit(&st, 0, sig, vn) == GZ_SG_OK);
    e = gz_sg_ch_member_secret(W.member.sg, W.member.h, 0, sec);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
    CHECK(sg_ch_secret(W.host.sg, CHW_C, SG_CH_KEY_REV, rb) == GZ_SG_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_REVEAL)) {
        CHECK(e == GZ_SG_E_NUMBER);
        /* after commitment 1 completes, secret 0 is released, and it is 0's */
        points(&st, 1, 1);
        CHECK(member_commit(&st, 1, sig, vn) == GZ_SG_OK);
        CHECK(gz_sg_ch_member_secret(W.member.sg, W.member.h, 0, sec) == GZ_SG_OK);
        CHECK(gz_sg_ch_member_secret(W.member.sg, W.member.h, 1, sec) == GZ_SG_E_NUMBER);
        CHECK(gz_sg_ch_member_secret(W.member.sg, W.member.h, 0, sec) == GZ_SG_OK);
        CHECK(sg_ch_revocation_priv(ctx, rb, sec, rev) && sg_ch_point_of(W.host.sg, rev, pub) == GZ_SG_OK &&
              memcmp(pub, c.revocation, 33) == 0);   /* it revokes 0, the superseded one */
    } else {
        CHECK(e == GZ_SG_OK);
        CHECK(sg_ch_revocation_priv(ctx, rb, sec, rev) && sg_ch_point_of(W.host.sg, rev, pub) == GZ_SG_OK);
        CHECK(memcmp(pub, c.revocation, 33) == 0);   /* the loss: the latest commitment is revocable */
    }
}

/* Rule 10, REVEAL, its binding (rev2nd192 M-1): the member completes its
 * own commitment n only on its own point for n, so that a secret it
 * releases never revokes its latest commitment, whatever state the program
 * passes. Off: commitment 1 is completed on point 0, then secret 0 is
 * released, and it revokes commitment 1, the latest: the host can take the
 * member's to_local by the revoke leaf. */
static void rule_reveal_point(void)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], sig[64], sec[32], rb[32], rev[32], pub[33], txid[32];
    gz_sg_err_t e;
    fresh_world();
    chw_state(&W, &st, 300000);
    points(&st, 0, 0);
    CHECK(member_commit(&st, 0, sig, vn) == GZ_SG_OK);
    /* commitment 1 on the member's point 0 (the host's point 1) */
    points(&st, 0, 1);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 1, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 1, NULL, 0, vn, &s) == GZ_SG_OK);
    e = gz_sg_ch_complete(W.member.sg, W.member.h, &st, 1, NULL, 0, s.psig, sig, txid);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
    CHECK(sg_ch_secret(W.host.sg, CHW_C, SG_CH_KEY_REV, rb) == GZ_SG_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_REVEAL)) {
        CHECK(e == GZ_SG_E_SECRET);
        CHECK(!chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));   /* no signature came out */
        /* nothing completed and no nonce used: the same call is refused the
         * same way (not GZ_SG_E_NONCE), and secret 0 stays */
        CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 1, NULL, 0, s.psig, sig, txid) == GZ_SG_E_SECRET);
        CHECK(gz_sg_ch_member_secret(W.member.sg, W.member.h, 0, sec) == GZ_SG_E_NUMBER);
    } else {
        CHECK(e == GZ_SG_OK);
        CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));   /* commitment 1, valid */
        CHECK(gz_sg_ch_member_secret(W.member.sg, W.member.h, 0, sec) == GZ_SG_OK);
        CHECK(sg_ch_revocation_priv(ctx, rb, sec, rev) && sg_ch_point_of(W.host.sg, rev, pub) == GZ_SG_OK);
        CHECK(memcmp(pub, c.revocation, 33) == 0);   /* the loss: the latest commitment is revocable */
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#ifdef GZ_AX_TEST_DROP
    ax_drop();
    chw_free(&W);
    secp256k1_context_destroy(ctx);
    return check_done();
#endif
#if GZ_CH_RULE_OFF == 0
#ifndef GZ_AX_TEST_DROP
    ax_register();
    axc_host_commit();
    axc_host_htlc();
    axc_penalty();
    axc_claim();
    payout_script_as_bound_today();
#endif
    commit_zero();
    failed_check();
    one_per_number();
    bind_refusals();
    held_tree_bind();
    bind_refusals_each();
    bind_c_once(GZ_SG_ROLE_MEMBER);
    bind_c_once(GZ_SG_ROLE_HOST);
    v_ch_10();
    sim_ch_7();
    htlc_sigs();
    sg1_claim_delay();
    sg1_claim_delay_tx();
    sg2_claims();
    refusals();
    rule_ch1();
    rule_nonce_once();
    rule_reveal();
    rule_reveal_point();
    cn_1b_pair();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_CH1:
        rule_ch1();
#if GZ_CH_RULE_OFF == 8
        cn_1b_pair();
#endif
        break;
    case GZ_CH_RULE_NONCE_ONCE: rule_nonce_once(); break;
#if GZ_CH_RULE_OFF == 35
    case GZ_CH_RULE_CLAIM_DELAY: sg1_claim_delay_tx(); break;
#endif
    case GZ_CH_RULE_REVEAL:
        rule_reveal();
        rule_reveal_point();
        break;
    default: CHECK(0);
    }
#endif
    chw_free(&W);
    secp256k1_context_destroy(ctx);
    return check_done();
}

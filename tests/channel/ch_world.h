/* A channel's two parties for the tests of SL2-B3 and SL2-B4: a host signer
 * and a member signer (each its own seed and seeded random port), one slot
 * each, and the end of a design-2 tree as the held tree would give it: a
 * leaf kickoff whose output 0 and the leaf transaction's output 0 both carry
 * BIP 86 of KeyAgg(host factory key, member factory key) (channel.md CN-3a).
 * Until design 2's tree is built (DESIGN-2-BUILD d2:B2) the two transactions
 * are made here. Every helper is static inline. */
#ifndef GZ_TEST_CHANNEL_CH_WORLD_H
#define GZ_TEST_CHANNEL_CH_WORLD_H

#include "gazpacho/channel.h"
#include "gazpacho/signer.h"
#include "gazpacho/signer_channel.h"
#include "standin_hold.h"   /* signer/tests: the stand-in hold, [MILESTONE-ONLY] MT-54 */

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CHW_FUNDING   /* a test of another channel size says its own (test_channel_limits.c) */
#define CHW_FUNDING 1000500u          /* the channel output: channel_sat 1,000,000 + P(r) 500 */
#endif
#define CHW_RESERVE 500u
#define CHW_KICK (CHW_FUNDING + 240u) /* the kickoff's output into the leaf */
#define CHW_C 3u                      /* the channel index */

typedef struct {
    uint8_t seed[64];
    int locked;
} chw_seed_t;

typedef struct {
    uint64_t state;
    int repeat;          /* a restored generator: replays from `mark` */
    uint64_t mark;
    uint32_t secret_draws;
} chw_rnd_t;

static inline int chw_seed_fn(void *c, uint8_t out[64])
{
    chw_seed_t *s = c;
    if (s->locked) return 0;
    memcpy(out, s->seed, 64);
    return 1;
}

static inline void chw_fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    chw_rnd_t *r = c;
    size_t i;
    if (purpose == GZ_RANDOM_SECRET) r->secret_draws++;
    for (i = 0; i < len; i++) {   /* xorshift64*, seeded per party */
        r->state ^= r->state >> 12;
        r->state ^= r->state << 25;
        r->state ^= r->state >> 27;
        out[i] = (uint8_t)((r->state * 2685821657736338717ull) >> 56);
    }
}

typedef struct {
    gz_signer_t *sg;
    chw_seed_t seed;
    chw_rnd_t rnd;
    gz_sg_slot_t slot;
    uint8_t contribution[33], factory[33];
    gz_sg_ch_t h;
    gz_ch_basepoints_t bp;
    gz_sg_role_t role;
} chw_party_t;

typedef struct {
    const secp256k1_context *ctx;
    chw_party_t host, member;
    uint8_t spk[34];
    uint8_t kickoff[512], leaf[512];
    size_t klen, llen;
    uint8_t kick_txid[32], funding_txid[32];
    uint8_t member_K[33];
    uint8_t payout[34];               /* the member's payout_script: BIP 86 of its factory key, a stand-in */
    uint64_t incarnation;
    /* A5: the balance cap of both signers (0: the shipped UNPROTECTED_MAX), and whether commitment 0 must open at 0 */
    uint64_t cap;
    int shipped_opening;
} chw_t;

static inline void chw_label(const char *label, uint8_t out[32])
{
    char buf[128];
    snprintf(buf, sizeof buf, "gazpacho/ch-test/%s", label);
    gz_ch_sha256((const uint8_t *)buf, strlen(buf), out);
}

static inline int chw_signer(chw_t *w, chw_party_t *p, gz_sg_role_t role, const char *label)
{
    gz_sg_config_t c;
    uint8_t h[32];
    memset(&c, 0, sizeof c);
    p->role = role;
    chw_label(label, h);
    memcpy(p->seed.seed, h, 32);
    memcpy(p->seed.seed + 32, h, 32);
    memcpy(&p->rnd.state, h, 8);
    p->rnd.state |= 1;
    c.secp = w->ctx;
    c.role = role;
    c.network = GZW_NET_REGTEST;
    c.epoch = 0;
    c.max_feerate = 1000;
    c.seed.seed = chw_seed_fn;
    c.seed.ctx = &p->seed;
    c.random.fill = chw_fill;
    c.random.ctx = &p->rnd;
    p->sg = malloc(gz_signer_size());
    if (!p->sg || gz_signer_init(p->sg, gz_signer_size(), &c) != GZ_SG_OK) return 0;
    chw_label("scope", p->slot.scope);
    p->slot.epoch = 0;
    p->slot.key_index = 4;
    /* B9-4 (d2-open.md 4.1): the channel index, and the K stand-in's c + 100, recorded for the scope */
    return gz_sg_slot_add(p->sg, &p->slot, p->contribution, p->factory) == GZ_SG_OK &&
           gz_sg_ch_index(p->sg, &p->slot, CHW_C) == GZ_SG_OK && gz_sg_ch_index(p->sg, &p->slot, CHW_C + 100u) == GZ_SG_OK;
}

static inline void chw_out(gz_ch_out_t *o, uint64_t v, const uint8_t *spk, size_t len)
{
    o->value = v;
    o->len = (uint8_t)len;
    memcpy(o->script, spk, len);
}

/* The kickoff and leaf, unsigned, with output 0 of each `spk_kick` and
 * `spk_leaf` (normally both the 2-of-2 key). */
static inline int chw_path(chw_t *w, const uint8_t spk_kick[34], const uint8_t spk_leaf[34])
{
    gz_ch_tx_t k, l;
    memset(&k, 0, sizeof k);
    memset(&l, 0, sizeof l);
    k.version = 3;
    k.n_in = 1;
    chw_label("kickoff-parent", k.in[0].txid);
    k.in[0].sequence = 0xFFFFFFFFu;
    k.n_out = 2;
    chw_out(&k.out[0], CHW_KICK, spk_kick, 34);
    chw_out(&k.out[1], 240, gz_ch_p2a(), GZ_CH_P2A_LEN);
    if (gz_ch_tx_serialize(&k, 0, w->kickoff, sizeof w->kickoff, &w->klen) != GZ_CH_OK ||
        gz_ch_tx_txid(&k, w->kick_txid) != GZ_CH_OK)
        return 0;
    l.version = 3;
    l.n_in = 1;
    memcpy(l.in[0].txid, w->kick_txid, 32);
    l.in[0].sequence = 0xFFFFFFFFu;
    l.n_out = 2;
    chw_out(&l.out[0], CHW_FUNDING, spk_leaf, 34);
    chw_out(&l.out[1], 240, gz_ch_p2a(), GZ_CH_P2A_LEN);
    return gz_ch_tx_serialize(&l, 0, w->leaf, sizeof w->leaf, &w->llen) == GZ_CH_OK &&
           gz_ch_tx_txid(&l, w->funding_txid) == GZ_CH_OK;
}

/* A new signer process for `p`: its memory lost, the random generator going on, the slot and the channel indexes
 * recorded again; nothing bound yet. */
static inline int chw_new_life(chw_t *w, chw_party_t *p)
{
    gz_sg_config_t c;
    memset(&c, 0, sizeof c);
    gz_signer_wipe(p->sg);
    c.secp = w->ctx;
    c.role = p->role;
    c.network = GZW_NET_REGTEST;
    c.max_feerate = 1000;
    c.seed.seed = chw_seed_fn;
    c.seed.ctx = &p->seed;
    c.random.fill = chw_fill;
    c.random.ctx = &p->rnd;
    p->h = 0;
    return gz_signer_init(p->sg, gz_signer_size(), &c) == GZ_SG_OK &&
           gz_sg_slot_add(p->sg, &p->slot, p->contribution, p->factory) == GZ_SG_OK &&
           gz_sg_ch_index(p->sg, &p->slot, CHW_C) == GZ_SG_OK && gz_sg_ch_index(p->sg, &p->slot, CHW_C + 100u) == GZ_SG_OK;
}

/* `from`: the journal's part of the bind (the numbers, and A5's states, secrets and signature); the rest is set here */
static inline gz_sg_err_t chw_bind_from(chw_t *w, chw_party_t *p, const gz_sg_ch_bind_t *from)
{
    gz_sg_ch_bind_t b = *from;
    uint8_t txid[32];
    uint64_t amount = 0;
    gz_sg_err_t e;
    b.c = CHW_C;
    memcpy(b.other_factory, p == &w->host ? w->member.factory : w->host.factory, 33);
    b.kickoff = w->kickoff;
    b.kickoff_len = w->klen;
    b.leaf = w->leaf;
    b.leaf_len = w->llen;
    b.incarnation = w->incarnation;
    if (p == &w->member) {
        b.payout_script = w->payout;
        b.payout_len = 34;
    }
    /* the stand-in leaf's pair, held for TH-4 (no proposal names it; [MILESTONE-ONLY] MT-54) */
    gz_sg_test_balance(p->sg, w->cap, !w->shipped_opening);
    if (gz_sg_test_hold_standin(p->sg, &p->slot, b.other_factory, w->kickoff, w->klen, w->leaf, w->llen,
                                p == &w->member ? w->member_K : NULL, &b.member) !=
        GZ_SG_OK)
        return GZ_SG_E_INTERNAL;
    if (p == &w->member) b.member = 0;
    e = gz_sg_ch_bind(p->sg, &p->slot, &b, &p->h, txid, &amount);
    if (e == GZ_SG_OK && (memcmp(txid, w->funding_txid, 32) != 0 || amount != CHW_FUNDING)) e = GZ_SG_E_INTERNAL;
    return e;
}

static inline gz_sg_err_t chw_bind(chw_t *w, chw_party_t *p, uint64_t own_done, uint64_t other_n,
                                   const uint8_t *other_txid)
{
    gz_sg_ch_bind_t b;
    memset(&b, 0, sizeof b);
    b.own_completed = own_done;
    b.other_signed = other_n;
    if (other_txid) memcpy(b.other_txid, other_txid, 32);
    return chw_bind_from(w, p, &b);
}

static inline int chw_init(chw_t *w, const secp256k1_context *ctx)
{
    memset(w, 0, sizeof *w);
    w->ctx = ctx;
    w->incarnation = 1;
    w->cap = UINT64_MAX;   /* these channels open funded; the cap's own tests set 0 (A5) */
    if (!chw_signer(w, &w->host, GZ_SG_ROLE_HOST, "host-signer") ||
        !chw_signer(w, &w->member, GZ_SG_ROLE_MEMBER, "member-signer"))
        return 0;
    if (gz_ch_funding_script(ctx, w->host.factory, w->member.factory, w->spk) != GZ_CH_OK) return 0;
    if (gz_ch_bip86_script(ctx, w->member.factory, w->payout) != GZ_CH_OK) return 0;
    if (!chw_path(w, w->spk, w->spk)) return 0;
    /* the member's CH-16 receive key: only its public key matters here, so
     * another channel index's key of the member's seed stands in */
    {
        gz_ch_basepoints_t other;
        if (gz_sg_ch_basepoints(w->member.sg, w->member.slot.scope, CHW_C + 100u, &other) != GZ_SG_OK) return 0;
        memcpy(w->member_K, other.delayed, 33);
    }
    if (chw_bind(w, &w->host, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) != GZ_SG_OK ||
        chw_bind(w, &w->member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) != GZ_SG_OK)
        return 0;
    if (gz_sg_ch_basepoints(w->host.sg, w->host.slot.scope, CHW_C, &w->host.bp) != GZ_SG_OK ||
        gz_sg_ch_basepoints(w->member.sg, w->member.slot.scope, CHW_C, &w->member.bp) != GZ_SG_OK)
        return 0;
    return 1;
}

static inline void chw_free(chw_t *w)
{
    if (w->host.sg) gz_signer_wipe(w->host.sg);
    if (w->member.sg) gz_signer_wipe(w->member.sg);
    free(w->host.sg);
    free(w->member.sg);
    w->host.sg = w->member.sg = NULL;
}

/* The channel state both sides build from: the member's balance, no
 * payments; the per-commitment points set by the caller. */
static inline void chw_state(const chw_t *w, gz_ch_state_t *st, uint64_t member_balance)
{
    memset(st, 0, sizeof *st);
    memcpy(st->funding_txid, w->funding_txid, 32);
    st->funding_vout = 0;
    st->funding_amount = CHW_FUNDING;
    st->payout_reserve = CHW_RESERVE;
    st->W = 144;
    st->W_host = 144;
    st->host = w->host.bp;
    st->member = w->member.bp;
    memcpy(st->member_K, w->member_K, 33);
    st->member_balance = member_balance;
    st->commit_feerate = 100;     /* 0.1 sat/vB */
    st->penalty_rate = 10000;     /* 10 sat/vB, the Slice 2 profile */
}

/* Verify a completed commitment: `sig` over side's commitment of `st`, by
 * the funding key, as a key-path spend of the leaf's output 0 (or of the
 * given spent output). */
static inline int chw_spends(const chw_t *w, const gz_ch_state_t *st, gz_ch_side_t side, const uint8_t sig[64],
                             uint64_t spent_value)
{
    static gz_ch_commit_t c;
    gz_ch_out_t spent;
    secp256k1_xonly_pubkey q;
    uint8_t msg[32];
    if (gz_ch_build_commitment(w->ctx, st, side, &c) != GZ_CH_OK) return 0;
    memset(&spent, 0, sizeof spent);
    chw_out(&spent, spent_value, w->spk, 34);
    return gz_ch_sighash(&c.tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK &&
           secp256k1_xonly_pubkey_parse(w->ctx, &q, w->spk + 2) && secp256k1_schnorrsig_verify(w->ctx, sig, msg, 32, &q);
}

#endif

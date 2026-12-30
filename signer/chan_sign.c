/* The commitments' MuSig2 signatures in the signer (SL2-B3): channel.md 3.4,
 * CN-7 to CN-10, CN-13, and CH-1 (CN-3a, D2B-18). See
 * gazpacho/signer_channel.h. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * Every secret nonce lives in this file's channel table, in memory only:
 * drawn from the random port (secret tag), used for one partial signature,
 * erased. Nothing here derives a nonce from the seed, stores one, or returns
 * one. */
#include "internal.h"
#include "gazpacho/autospend.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/signing.h"

#include <secp256k1_schnorrsig.h>
#include <string.h>

#ifndef GZ_SG_DECLASSIFY
#define GZ_SG_DECLASSIFY(p, n) ((void)(p), (void)(n))
#endif

#define SG_CH_SIDE_HOST 0u
#define SG_CH_SIDE_MEMBER 1u

static void put64be(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 7; i >= 0; i--) {
        p[i] = (uint8_t)v;
        v >>= 8;
    }
}

static sg_ch_t *ch_get(gz_signer_t *sg, gz_sg_ch_t h)
{
    sg_ch_t *ch;
    if (!sg_live(sg) || h == 0 || h > GZ_SG_CH_MAX) return NULL;
    ch = &sg->chans[h - 1];
    return ch->used ? ch : NULL;
}

static int parse33(const secp256k1_context *ctx, secp256k1_pubkey *p, const uint8_t k[33])
{
    return secp256k1_ec_pubkey_parse(ctx, p, k, 33);
}

/* KeyAgg(host, member) in signer order (CN-2, no KeySort), with the BIP 86
 * tweak applied to the cache; the script OP_1 <Q>, cross-checked against
 * core/channel's own funding script (V-CH-1). */
static gz_sg_err_t ch_keyagg(const gz_signer_t *sg, const uint8_t host_f[33], const uint8_t member_f[33],
                             secp256k1_musig_keyagg_cache *cache, uint8_t spk[34])
{
    const secp256k1_context *ctx = sg->cfg.secp;
    secp256k1_pubkey pk[2], out;
    const secp256k1_pubkey *pks[2];
    secp256k1_xonly_pubkey agg, q;
    gz_sign_sha256_t s;
    uint8_t ax[32], t[32], want[34];
    if (!parse33(ctx, &pk[0], host_f) || !parse33(ctx, &pk[1], member_f)) return GZ_SG_E_ARG;
    pks[0] = &pk[0];
    pks[1] = &pk[1];
    if (!secp256k1_musig_pubkey_agg(ctx, NULL, &agg, cache, pks, 2) ||
        !secp256k1_xonly_pubkey_serialize(ctx, ax, &agg))
        return GZ_SG_E_INTERNAL;
    gz_sign_tagged_init(&s, "TapTweak");
    gz_sign_sha256_write(&s, ax, 32);
    gz_sign_sha256_done(&s, t);
    if (!secp256k1_musig_pubkey_xonly_tweak_add(ctx, &out, cache, t) ||
        !secp256k1_xonly_pubkey_from_pubkey(ctx, &q, NULL, &out))
        return GZ_SG_E_INTERNAL;
    spk[0] = 0x51;
    spk[1] = 0x20;
    if (!secp256k1_xonly_pubkey_serialize(ctx, spk + 2, &q)) return GZ_SG_E_INTERNAL;
    if (gz_ch_funding_script(ctx, host_f, member_f, want) != GZ_CH_OK || memcmp(want, spk, 34) != 0)
        return GZ_SG_E_INTERNAL;
    return GZ_SG_OK;
}

static int is_spk(const gzt_txout *o, const uint8_t spk[34])
{
    return o->script_len == 34 && memcmp(o->script, spk, 34) == 0;
}

gz_sg_err_t gz_sg_ch_bind(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_ch_bind_t *b, gz_sg_ch_t *handle,
                          uint8_t funding_txid[32], uint64_t *amount)
{
    sg_slot_t *held;
    sg_ch_t t, *free_ch = NULL;
    secp256k1_keypair kp;
    secp256k1_pubkey other;
    uint8_t own[33], oxo[32], ktxid[32];
    gzt_tx *K, *L;
    gz_sg_err_t e;
    size_t i;
    int solo;
    if (handle) *handle = 0;
    if (funding_txid) memset(funding_txid, 0, 32);
    if (amount) *amount = 0;
    if (!sg_live(sg) || !slot || !b || !handle || !b->leaf) return GZ_SG_E_ARG;
    /* a leaf pair's bind names its kickoff; a solo factory's channel has none (CN-1a) */
    solo = sg_hold_is_solo(sg, slot->scope);
    if (solo ? b->kickoff != NULL : b->kickoff == NULL) return GZ_SG_E_ARG;
    if (b->c == 0 || b->c >= 0x80000000u) return GZ_SG_E_ARG;
    if (sg->cfg.frozen || slot->epoch != sg->cfg.epoch) return GZ_SG_E_EPOCH;
    held = sg_find(sg, slot->scope);
    if (!held || memcmp(&held->slot, slot, sizeof *slot) != 0) return GZ_SG_E_SLOT;
    /* B9-4 (d2-open.md 4.1): c recorded for this bind's own scope */
    if (!sg_ch_recorded(sg, slot->scope, b->c)) return GZ_SG_E_INDEX;   /* RULE-SG:CH_INDEX_BIND_SCOPE */
    /* G35 (B0-5; keys.md 12.2): one channel index per channel. A c already
     * bound to a live channel, of this lobby or of another, would give two
     * channels the same basepoints and node key: refused before anything is
     * derived. */
    for (i = 0; i < GZ_SG_CH_MAX; i++)
        if (sg->chans[i].used && sg->chans[i].c == b->c) return GZ_SG_E_SLOT;
    if (!parse33(sg->cfg.secp, &other, b->other_factory)) return GZ_SG_E_ARG;

    memset(&t, 0, sizeof t);
    t.slot = *slot;
    t.c = b->c;
    t.incarnation = b->incarnation;
    t.own_done = b->own_completed;
    t.other_n = b->other_signed;
    memcpy(t.other_txid, b->other_txid, 32);
    if (b->payout_script) {
        if (b->payout_len < 4 || b->payout_len > sizeof t.payout) return GZ_SG_E_ARG;
        memcpy(t.payout, b->payout_script, b->payout_len);
        t.payout_len = (uint8_t)b->payout_len;
    }
    e = sg_own_factory(sg, slot, &kp, own, oxo);
    memset(&kp, 0, sizeof kp);
    if (e != GZ_SG_OK) return e;
    if (memcmp(own, b->other_factory, 33) == 0) return GZ_SG_E_ARG;
    if (sg->cfg.role == GZ_SG_ROLE_HOST) {
        memcpy(t.host_f, own, 33);
        memcpy(t.member_f, b->other_factory, 33);
    } else {
        memcpy(t.host_f, b->other_factory, 33);
        memcpy(t.member_f, own, 33);
    }
    e = ch_keyagg(sg, t.host_f, t.member_f, &t.cache, t.spk);
    if (e != GZ_SG_OK) return e;

    if (solo) {
        /* CN-1a (solo-3): the funding outpoint is the member's channel output on its last tree transaction, at
         * the index and of the amount the hold has; the bytes handed must be that transaction (TH-4), paying
         * the 2-of-2 key built here there. CN-1b: its commitments' nSequence from the hold's record 54. */
        L = &sg->ch_tx[1];
        e = GZ_SG_E_OUTPOINT;
        if (gzt_tx_parse(b->leaf, b->leaf_len, L) == GZT_OK && gzt_tx_txid(L, t.funding_txid) == GZT_OK) {
            if (!sg_hold_solo(sg, slot, b->member, b->other_factory, t.funding_txid, &t.funding_vout, &t.amount))
                e = GZ_SG_E_HOLD;
            else if (t.funding_vout < L->n_out && is_spk(&L->out[t.funding_vout], t.spk) && t.amount > 0 &&
                     L->out[t.funding_vout].value == t.amount)
                e = GZ_SG_OK;
        }
        t.member_seq = GZ_CH_SEQ_MEMBER_SOLO;
        memset(L, 0, sizeof *L);
        if (e != GZ_SG_OK) return e;
        goto bound;
    }
    t.member_seq = GZ_CH_SEQ_MEMBER_PAIR;   /* CN-1b: a factory without record 54 (D3) */
    /* CN-1, CN-3a, CH-1: the funding outpoint is the leaf's output 0, the
     * leaf spending the kickoff's output of the same key */
    K = &sg->ch_tx[0];
    L = &sg->ch_tx[1];
    e = GZ_SG_E_OUTPOINT;
    if (gzt_tx_parse(b->kickoff, b->kickoff_len, K) == GZT_OK && gzt_tx_parse(b->leaf, b->leaf_len, L) == GZT_OK &&
        gzt_tx_txid(K, ktxid) == GZT_OK && L->n_in == 1 && memcmp(L->in[0].prev_txid, ktxid, 32) == 0 &&
        L->in[0].prev_vout < K->n_out && is_spk(&K->out[L->in[0].prev_vout], t.spk) && L->n_out >= 1 &&
        is_spk(&L->out[0], t.spk) && L->out[0].value > 0 && gzt_tx_txid(L, t.funding_txid) == GZT_OK) {
        t.amount = L->out[0].value;
        e = GZ_SG_OK;
    }
    /* TH-4 (C569 (b), docs/notes/d2-open.md 7): only through the tree held for
     * the scope, its kickoff -> leaf pair of the caller's own leaf (member) or
     * of the member it names (host); with no hold, no bind */
    if (e == GZ_SG_OK && !sg_hold_names(sg, slot, b->member, b->other_factory, ktxid, t.funding_txid)) e = GZ_SG_E_HOLD;
    memset(K, 0, sizeof *K);
    memset(L, 0, sizeof *L);
    if (e != GZ_SG_OK) return e;

bound:
    /* A5 (CH-14): the capacity from the hold; then the last states, as far as the journal proves them */
    {
        uint64_t reserve = sg_hold_reserve(sg, slot->scope);
        if (reserve >= t.amount) return GZ_SG_E_HOLD;
        t.capacity = t.amount - reserve;
    }
    /* SG-1 (D-354-9): D from the held terms. The scope is their digest, so one funding outpoint has one D for ever.
     * RULE-SG:CLAIM_DELAY_TERM */
    t.claim_delay = sg_hold_claim_delay(sg, slot->scope);
    if (t.claim_delay == 0) return GZ_SG_E_HOLD;
    /* CH-16: the member's receive key K is its payout script's, which this signer derived for the hold: no other
     * state is signed (ch_state_ok), from commitment 0 on. RULE-SG:CH_K */
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER && !sg_hold_payout(sg, slot->scope, t.k_spk)) return GZ_SG_E_HOLD;
    e = sg_bal_bind(sg, &t, b);
    if (e != GZ_SG_OK) return e;
    /* one channel per funding outpoint: in a solo tree two members' channels share a transaction */
    for (i = 0; i < GZ_SG_CH_MAX; i++) {
        if (sg->chans[i].used && memcmp(sg->chans[i].funding_txid, t.funding_txid, 32) == 0 &&
            sg->chans[i].funding_vout == t.funding_vout)
            return GZ_SG_E_SLOT;
        if (!sg->chans[i].used && !free_ch) free_ch = &sg->chans[i];
    }
    if (!free_ch) return GZ_SG_E_SLOT;
    if (GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) {   /* RULE-SG:BALANCE_LIFE */
        e = sg_life_find(sg, &t);
        if (e != GZ_SG_OK) return e;
    }
    t.used = 1;
    *free_ch = t;
    sg_life_keep(sg, free_ch);
    *handle = (gz_sg_ch_t)(free_ch - sg->chans) + 1u;
    if (funding_txid) memcpy(funding_txid, t.funding_txid, 32);
    if (amount) *amount = t.amount;
    return GZ_SG_OK;
}

void gz_sg_ch_unbind(gz_signer_t *sg, gz_sg_ch_t handle)
{
    sg_ch_t *ch = ch_get(sg, handle);
    if (!ch) return;
    sg_life_keep(sg, ch);
    gzw_wipe(ch, sizeof *ch);
}

void sg_ch_forget(gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < GZ_SG_CH_MAX; i++)
        if (sg->chans[i].used && memcmp(sg->chans[i].slot.scope, scope, 32) == 0) {
            sg_life_keep(sg, &sg->chans[i]);
            gzw_wipe(&sg->chans[i], sizeof sg->chans[i]);
        }
}

gz_sg_err_t gz_sg_ch_drop_nonces(gz_signer_t *sg, gz_sg_ch_t handle)
{
    sg_ch_t *ch = ch_get(sg, handle);
    if (!ch) return GZ_SG_E_ARG;
    gzw_wipe(ch->vn, sizeof ch->vn);
    return GZ_SG_OK;
}

/* A secret nonce, as signing-round.md 8 and CN-7 form it. `msg` may be NULL
 * (a verification nonce: the commitment is not known yet). */
static gz_sg_err_t ch_nonce(gz_signer_t *sg, sg_ch_t *ch, uint64_t n, uint8_t side, const uint8_t *msg,
                            secp256k1_musig_secnonce *sec, secp256k1_musig_pubnonce *pub)
{
    secp256k1_keypair kp;
    secp256k1_pubkey pk;
    gz_sign_sha256_t s;
    uint8_t pre[48], sid[32], extra[41], x[32], own[33], sk[32];
    gz_sg_err_t e;
    int ok;
    e = sg_own_factory(sg, &ch->slot, &kp, own, x);
    if (e != GZ_SG_OK) return e;
    memset(pre, 0, sizeof pre);
    sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, pre, 32);
    put64be(pre + 32, ch->incarnation);
    put64be(pre + 40, sg->ch_counter++);
    gz_sign_tagged_init(&s, "gazpacho/session-id");
    gz_sign_sha256_write(&s, pre, sizeof pre);
    gz_sign_sha256_done(&s, sid);
    memcpy(extra, ch->funding_txid, 32);
    put64be(extra + 32, n);
    extra[40] = side;
    gz_sign_tagged_init(&s, "gazpacho/chan-nonce");
    gz_sign_sha256_write(&s, extra, sizeof extra);
    gz_sign_sha256_done(&s, x);
    ok = secp256k1_keypair_sec(sg->cfg.secp, sk, &kp) && parse33(sg->cfg.secp, &pk, own) &&
         secp256k1_musig_nonce_gen(sg->cfg.secp, sec, pub, sid, sk, &pk, msg, &ch->cache, x);
    gzw_wipe(&kp, sizeof kp);
    gzw_wipe(sk, sizeof sk);
    gzw_wipe(pre, sizeof pre);
    gzw_wipe(sid, sizeof sid);
    if (!ok) {
        gzw_wipe(sec, sizeof *sec);
        return GZ_SG_E_INTERNAL;
    }
    return GZ_SG_OK;
}

static uint8_t own_side(const gz_signer_t *sg)
{
    return sg->cfg.role == GZ_SG_ROLE_HOST ? SG_CH_SIDE_HOST : SG_CH_SIDE_MEMBER;
}

gz_sg_err_t gz_sg_ch_vnonce(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, uint8_t pubnonce[66])
{
    sg_ch_t *ch = ch_get(sg, handle);
    sg_ch_vn_t *slot = NULL;
    secp256k1_musig_pubnonce pub;
    gz_sg_err_t e;
    size_t i;
    if (pubnonce) memset(pubnonce, 0, 66);
    if (!ch || !pubnonce || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (ch->own_done != GZ_SG_CH_NONE && n <= ch->own_done) return GZ_SG_E_NUMBER;
    for (i = 0; i < SG_CH_VN && !slot; i++)
        if (ch->vn[i].used && ch->vn[i].n == n) slot = &ch->vn[i];
    for (i = 0; i < SG_CH_VN && !slot; i++)
        if (!ch->vn[i].used) slot = &ch->vn[i];
    for (i = 0; i < SG_CH_VN && !slot; i++)   /* full: the lowest number goes */
        if (!slot || ch->vn[i].n < slot->n) slot = &ch->vn[i];
    if (!slot) slot = &ch->vn[0];
    gzw_wipe(slot, sizeof *slot);
    e = ch_nonce(sg, ch, n, own_side(sg), NULL, &slot->sec, &pub);
    if (e == GZ_SG_OK && !secp256k1_musig_pubnonce_serialize(sg->cfg.secp, slot->pub, &pub)) e = GZ_SG_E_INTERNAL;
    if (e != GZ_SG_OK) {
        gzw_wipe(slot, sizeof *slot);
        return e;
    }
    slot->used = 1;
    slot->n = n;
    memcpy(pubnonce, slot->pub, 66);
    return GZ_SG_OK;
}

/* The checks both signing operations share: CH-1's outpoint, CN-1b's leaf
 * form, this signer's own basepoints in the state (B2), and, whoever built
 * it, the profile's penalty rate and the member's own receive key (A5). */
static gz_sg_err_t ch_state_ok(gz_signer_t *sg, const sg_ch_t *ch, const gz_ch_state_t *st)
{
    gz_ch_basepoints_t bp;
    const gz_ch_basepoints_t *mine;
    gz_sg_err_t e;
    if (GZ_CH_RULE(GZ_CH_RULE_CH1)) {
        if (memcmp(st->funding_txid, ch->funding_txid, 32) != 0 || st->funding_vout != ch->funding_vout ||
            st->funding_amount != ch->amount)
            return GZ_SG_E_OUTPOINT;
    }
    /* CN-1b (solo-3): the member commitment's nSequence is the factory's, derived by this signer from its own
     * hold (record 54), never the caller's: a state of another leaf form, whose commitment spends the outpoint
     * at another nSequence, is refused. Not part of CH-1: it holds whatever rule is off. */
    if (gz_ch_seq_member(st->leaf_form) != ch->member_seq) return GZ_SG_E_OUTPOINT;
    e = gz_sg_ch_basepoints(sg, ch->slot.scope, ch->c, &bp);
    if (e != GZ_SG_OK) return e;
    mine = sg->cfg.role == GZ_SG_ROLE_HOST ? &st->host : &st->member;
    if (memcmp(mine->revocation, bp.revocation, 33) != 0 || memcmp(mine->delayed, bp.delayed, 33) != 0 ||
        memcmp(mine->htlc, bp.htlc, 33) != 0 || memcmp(mine->anchor, bp.anchor, 33) != 0 ||
        (sg->cfg.role == GZ_SG_ROLE_HOST && memcmp(mine->payment, bp.payment, 33) != 0))
        return GZ_SG_E_KIND;
    if (!GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) return GZ_SG_OK;
    /* 10.3a: the rate decides which payments are trimmed to the miner's fee, and no penalty is built at another.
     * RULE-SG:PENALTY_RATE */
    if (st->penalty_rate != GZ_CH_PROTECT_RATE) return GZ_SG_E_KIND;
    /* CH-16: the member's output on the host's commitment pays its own wallet. RULE-SG:CH_K */
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER) {
        uint8_t spk[34];
        if (gz_ch_bip86_script(sg->cfg.secp, st->member_K, spk) != GZ_CH_OK || memcmp(spk, ch->k_spk, 34) != 0)
            return GZ_SG_E_KIND;
    }
    return GZ_SG_OK;
}

/* The key-path signature hash of commitment `c` (SIGHASH_DEFAULT). The spent
 * output is the bound one; with CH-1 switched off, whatever the state says. */
static gz_sg_err_t ch_msg(const sg_ch_t *ch, const gz_ch_state_t *st, const gz_ch_commit_t *c, uint8_t msg[32])
{
    gz_ch_out_t spent;
    memset(&spent, 0, sizeof spent);
    spent.value = GZ_CH_RULE(GZ_CH_RULE_CH1) ? ch->amount : st->funding_amount;
    spent.len = 34;
    memcpy(spent.script, ch->spk, 34);
    return gz_ch_sighash(&c->tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK ? GZ_SG_OK : GZ_SG_E_INTERNAL;
}

gz_sg_err_t gz_sg_ch_sign_other(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n,
                                const gz_ch_paid_t *paid, uint32_t n_paid, const uint8_t their_vnonce[66],
                                gz_sg_ch_signed_t *out)
{
    GZ_AX_LABEL(HOST_COMMIT);   /* spec/safety-rule.md 3b: AX family HOST_COMMIT, signed here (the member's signature on the host's commitment) */
    GZ_AX_LABEL(HOST_HTLC);     /* 3b.1 (reviews a M1, b M-1): AX-17, the member's signature on the host's HTLC second stages */
    const secp256k1_context *ctx;
    sg_ch_t *ch = ch_get(sg, handle);
    gz_ch_commit_t *c;
    gz_ch_htlc_tx_t *ht;
    secp256k1_musig_secnonce sec;
    secp256k1_musig_pubnonce mine, theirs;
    const secp256k1_musig_pubnonce *pn[2];
    secp256k1_musig_aggnonce agg;
    secp256k1_musig_session session;
    secp256k1_musig_partial_sig psig;
    secp256k1_keypair kp, hkp;
    secp256k1_pubkey own_pk;
    secp256k1_xonly_pubkey hx;
    uint8_t msg[32], own[33], ox[32], base[32], hsk[32], hpub[33], aux[32];
    const uint8_t *pcp;
    gz_ch_side_t other;
    uint32_t nh = 0, i;
    gz_sg_err_t e;
    if (out) memset(out, 0, sizeof *out);
    if (!ch || !st || !their_vnonce || !out || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    c = &sg->ch_commit;   /* the signer's scratch, reached only once ch says sg is live */
    ht = sg->ch_htlc;
    ctx = sg->cfg.secp;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    e = ch_state_ok(sg, ch, st);
    if (e != GZ_SG_OK) return e;
    other = sg->cfg.role == GZ_SG_ROLE_HOST ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST;
    memset(&kp, 0, sizeof kp);
    memset(&hkp, 0, sizeof hkp);
    memset(&sec, 0, sizeof sec);
    memset(base, 0, sizeof base);
    memset(hsk, 0, sizeof hsk);
    /* SG-1 (CLAIM-SAFETY 1.4, 9.7): a member signs the host's HTLC-timeout of
     * a payment to it only with nSequence D, that of the host-signed terms
     * this signer holds (the bind's hold, never the caller's): a state naming another D is
     * refused before anything is built or signed ... RULE-SG:CLAIM_DELAY */
    e = GZ_SG_E_CLAIM;
    if (other == GZ_CH_SIDE_HOST && gz_ch_claim_delay(st->claim_delay) != ch->claim_delay) goto done;
    e = GZ_SG_E_ARG;
    if (gz_ch_build_commitment(ctx, st, other, c) != GZ_CH_OK ||
        gz_ch_build_htlc_txs(ctx, st, c, ht, GZ_CH_MAX_HTLC, &nh) != GZ_CH_OK)
        goto done;
    /* SG-1 (CLAIM-SAFETY 1.4, 9.7): ... and every such transaction as built
     * carries exactly that nSequence. RULE-SG:CLAIM_DELAY_TX */
    if (other == GZ_CH_SIDE_HOST) {
        e = GZ_SG_E_CLAIM;
        for (i = 0; i < nh; i++)
            if (!ht[i].is_success && ht[i].tx.in[0].sequence != ch->claim_delay) goto done;
    }
    /* safety-rule.md 3b.1: the member signs the host's HTLC second stages, which the host broadcasts (AX-17), only
     * while the register admits that family; before any nonce is used or anything signed. RULE-SG:AX_REGISTERED */
    if (other == GZ_CH_SIDE_HOST && nh > 0) {
        e = gz_sg_ax_admit(GZ_AX_HOST_HTLC);
        if (e != GZ_SG_OK) goto done;
    }
    /* CN-13: one commitment per number of the other side */
    e = GZ_SG_E_NUMBER;
    if (ch->other_n != GZ_SG_CH_NONE &&
        (n < ch->other_n || (n == ch->other_n && memcmp(c->txid, ch->other_txid, 32) != 0)))
        goto done;
    if (GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE) && n != ch->other_n &&
        n != (ch->other_n == GZ_SG_CH_NONE ? 0 : ch->other_n + 1))
        goto done;   /* RULE-SG:BALANCE_ORDER: no number is passed over */
    /* A5 (P-5, CH-14, the cap); the same commitment again was judged when it was first signed */
    if (n != ch->other_n) {
        e = sg_bal_next(sg, ch, 0, st, paid, n_paid);
        if (e != GZ_SG_OK) goto done;
    }
    e = ch_msg(ch, st, c, msg);
    if (e != GZ_SG_OK) goto done;
    /* CN-10: a fresh signing nonce, one partial signature, erased */
    e = GZ_SG_E_ARG;
    if (!secp256k1_musig_pubnonce_parse(ctx, &theirs, their_vnonce)) goto done;
    e = ch_nonce(sg, ch, n, other == GZ_CH_SIDE_HOST ? SG_CH_SIDE_HOST : SG_CH_SIDE_MEMBER, msg, &sec, &mine);
    if (e != GZ_SG_OK) goto done;
    e = sg_own_factory(sg, &ch->slot, &kp, own, ox);
    if (e != GZ_SG_OK) goto done;
    pn[0] = &mine;
    pn[1] = &theirs;
    e = GZ_SG_E_INTERNAL;
    if (!secp256k1_musig_nonce_agg(ctx, &agg, pn, 2) ||
        !secp256k1_musig_nonce_process(ctx, &session, &agg, msg, &ch->cache, NULL) ||
        !secp256k1_musig_partial_sign(ctx, &psig, &sec, &kp, &ch->cache, &session) || !parse33(ctx, &own_pk, own) ||
        !secp256k1_musig_partial_sig_verify(ctx, &psig, &mine, &own_pk, &ch->cache, &session) ||
        !secp256k1_musig_partial_sig_serialize(ctx, out->psig, &psig) ||
        !secp256k1_musig_pubnonce_serialize(ctx, out->psig + 32, &mine))
        goto done;
    /* CN-12: this signer's signature on every HTLC transaction, by its HTLC
     * basepoint's key at the other side's per-commitment point */
    pcp = other == GZ_CH_SIDE_HOST ? st->pcp_host : st->pcp_member;
    e = sg_ch_secret(sg, ch->c, 1, base);
    if (e != GZ_SG_OK) goto done;
    e = GZ_SG_E_INTERNAL;
    if (!sg_ch_derive_priv(ctx, base, pcp, hsk) || sg_ch_point_of(sg, hsk, hpub) != GZ_SG_OK ||
        memcmp(hpub, c->remote_htlc, 33) != 0 || !secp256k1_keypair_create(ctx, &hkp, hsk) ||
        !secp256k1_keypair_xonly_pub(ctx, &hx, NULL, &hkp))
        goto done;
    for (i = 0; i < nh; i++) {
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
        if (!secp256k1_schnorrsig_sign32(ctx, out->htlc_sig[i], ht[i].sighash, &hkp, aux) ||
            !secp256k1_schnorrsig_verify(ctx, out->htlc_sig[i], ht[i].sighash, 32, &hx))
            goto done;
        memcpy(out->htlc_txid[i], ht[i].txid, 32);
    }
    out->n_htlc = nh;
    memcpy(out->txid, c->txid, 32);
    if (n != ch->other_n) sg_bal_took(ch, 0, st);
    ch->other_n = n;
    memcpy(ch->other_txid, c->txid, 32);
    e = GZ_SG_OK;
done:
    gzw_wipe(&sec, sizeof sec);
    gzw_wipe(&kp, sizeof kp);
    gzw_wipe(&hkp, sizeof hkp);
    gzw_wipe(base, sizeof base);
    gzw_wipe(hsk, sizeof hsk);
    gzw_wipe(aux, sizeof aux);
    memset(c, 0, sizeof *c);
    memset(ht, 0, sizeof sg->ch_htlc);
    if (e != GZ_SG_OK) memset(out, 0, sizeof *out);
    return e;
}

gz_sg_err_t gz_sg_ch_complete(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n,
                              const gz_ch_paid_t *paid, uint32_t n_paid, const uint8_t their_psig[GZ_SG_CH_PSIG_LEN],
                              uint8_t sig[64], uint8_t txid[32])
{
    const secp256k1_context *ctx;
    sg_ch_t *ch = ch_get(sg, handle);
    gz_ch_commit_t *c;
    sg_ch_vn_t *vn = NULL;
    secp256k1_musig_secnonce keep;
    secp256k1_musig_pubnonce mine, theirs;
    const secp256k1_musig_pubnonce *pn[2];
    secp256k1_musig_aggnonce agg;
    secp256k1_musig_session session;
    secp256k1_musig_partial_sig ps_theirs, ps_mine;
    const secp256k1_musig_partial_sig *ps[2];
    secp256k1_keypair kp;
    secp256k1_pubkey other_pk;
    secp256k1_xonly_pubkey q;
    uint8_t msg[32], own[33], ox[32];
    gz_sg_err_t e;
    size_t i;
    int signed_now = 0;
    if (sig) memset(sig, 0, 64);
    if (txid) memset(txid, 0, 32);
    if (!ch || !st || !their_psig || !sig || !txid || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    c = &sg->ch_commit;   /* the signer's scratch, reached only once ch says sg is live (review b L-3) */
    ctx = sg->cfg.secp;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    e = ch_state_ok(sg, ch, st);
    if (e != GZ_SG_OK) return e;
    if (ch->own_done != GZ_SG_CH_NONE && n <= ch->own_done) return GZ_SG_E_NUMBER;
    for (i = 0; i < SG_CH_VN && !vn; i++)
        if (ch->vn[i].used && ch->vn[i].n == n) vn = &ch->vn[i];
    if (!vn) return GZ_SG_E_NONCE;
    /* rule 10 (REVEAL): the member's commitment n carries its own point for
     * n, so a secret released after it (n' < n) never revokes it, whatever
     * the program passes (rev2nd192 M-1). No nonce is used. */
    if (GZ_CH_RULE(GZ_CH_RULE_REVEAL) && sg->cfg.role == GZ_SG_ROLE_MEMBER) {
        uint8_t sec[32], pt[33];
        e = sg_ch_member_pcs(sg, ch->c, ch->funding_txid, ch->funding_vout, n, sec);
        if (e == GZ_SG_OK) e = sg_ch_point_of(sg, sec, pt);
        gzw_wipe(sec, sizeof sec);
        if (e != GZ_SG_OK) return e;
        if (memcmp(pt, st->pcp_member, 33) != 0) return GZ_SG_E_SECRET;
    }
    if (GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE) && n != (ch->own_done == GZ_SG_CH_NONE ? 0 : ch->own_done + 1))
        return GZ_SG_E_NUMBER;   /* RULE-SG:BALANCE_ORDER */
    e = sg_bal_next(sg, ch, 1, st, paid, n_paid);   /* A5: P-5, CH-14, the cap; no nonce is used */
    if (e != GZ_SG_OK) return e;
    memset(&kp, 0, sizeof kp);
    memset(&keep, 0, sizeof keep);
    e = GZ_SG_E_ARG;
    if (gz_ch_build_commitment(ctx, st, sg->cfg.role == GZ_SG_ROLE_HOST ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER, c) !=
        GZ_CH_OK)
        goto done;
    e = ch_msg(ch, st, c, msg);
    if (e != GZ_SG_OK) goto done;
    /* their partial signature, against the commitment built here (CN-8) */
    e = GZ_SG_E_PSIG;
    if (!secp256k1_musig_partial_sig_parse(ctx, &ps_theirs, their_psig) ||
        !secp256k1_musig_pubnonce_parse(ctx, &theirs, their_psig + 32) ||
        !secp256k1_musig_pubnonce_parse(ctx, &mine, vn->pub) ||
        !parse33(ctx, &other_pk, sg->cfg.role == GZ_SG_ROLE_HOST ? ch->member_f : ch->host_f))
        goto done;
    pn[0] = &theirs;
    pn[1] = &mine;
    if (!secp256k1_musig_nonce_agg(ctx, &agg, pn, 2) ||
        !secp256k1_musig_nonce_process(ctx, &session, &agg, msg, &ch->cache, NULL) ||
        !secp256k1_musig_partial_sig_verify(ctx, &ps_theirs, &theirs, &other_pk, &ch->cache, &session))
        goto done;
    /* this signer's partial: the secret nonce signs once and is gone */
    e = sg_own_factory(sg, &ch->slot, &kp, own, ox);
    if (e != GZ_SG_OK) goto done;
    if (!GZ_CH_RULE(GZ_CH_RULE_NONCE_ONCE)) keep = vn->sec;   /* rule off: kept for another completion */
    e = GZ_SG_E_INTERNAL;
    ps[0] = &ps_theirs;
    ps[1] = &ps_mine;
    signed_now = 1;
    if (!secp256k1_musig_partial_sign(ctx, &ps_mine, &vn->sec, &kp, &ch->cache, &session) ||
        !secp256k1_musig_partial_sig_agg(ctx, sig, &session, ps, 2) ||
        !secp256k1_xonly_pubkey_parse(ctx, &q, ch->spk + 2) || !secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &q))
        goto done;
    memcpy(txid, c->txid, 32);
    e = GZ_SG_OK;
done:
    gzw_wipe(&kp, sizeof kp);
    memset(c, 0, sizeof *c);
    if (e == GZ_SG_OK) {
        if (GZ_CH_RULE(GZ_CH_RULE_NONCE_ONCE)) {
            sg_bal_took(ch, 1, st);
            ch->own_done = n;
            for (i = 0; i < SG_CH_VN; i++)   /* every nonce at or below n is spent */
                if (ch->vn[i].used && ch->vn[i].n <= n) gzw_wipe(&ch->vn[i], sizeof ch->vn[i]);
        } else {
            vn->sec = keep;
        }
    } else {
        memset(sig, 0, 64);
        memset(txid, 0, 32);
        /* a failed check uses no nonce (CN-8); after signing (a library
         * fault only) the nonce is spent: never offered again */
        if (signed_now) gzw_wipe(vn, sizeof *vn);
    }
    gzw_wipe(&keep, sizeof keep);
    return e;
}

gz_sg_err_t gz_sg_ch_member_secret(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, uint8_t secret[32])
{
    sg_ch_t *ch = ch_get(sg, handle);
    if (secret) memset(secret, 0, 32);
    if (!ch || !secret || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    /* a secret revokes; never the latest completed commitment's */
    if (GZ_CH_RULE(GZ_CH_RULE_REVEAL) && (ch->own_done == GZ_SG_CH_NONE || n >= ch->own_done)) return GZ_SG_E_NUMBER;
    return sg_ch_member_pcs(sg, ch->c, ch->funding_txid, ch->funding_vout, n, secret);
}

gz_sg_err_t gz_sg_ch_point(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, uint8_t point[33])
{
    sg_ch_t *ch = ch_get(sg, handle);
    uint8_t sec[32];
    gz_sg_err_t e;
    if (point) memset(point, 0, 33);
    if (!ch || !point || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    e = sg_ch_member_pcs(sg, ch->c, ch->funding_txid, ch->funding_vout, n, sec);
    if (e == GZ_SG_OK) e = sg_ch_point_of(sg, sec, point);
    gzw_wipe(sec, sizeof sec);
    return e;
}

gz_sg_err_t gz_sg_ch_rollback(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t prev_txid[32])
{
    sg_ch_t *ch = ch_get(sg, handle);
    if (!ch || !prev_txid || n == 0 || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    /* the member's CN-13 is absolute: it never signs a second host
     * commitment for a number (SIM-CH-26) */
    if (sg->cfg.role != GZ_SG_ROLE_HOST) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (ch->other_n != n) return GZ_SG_E_NUMBER;
    /* A5: back to the n - 1 this signer kept, never one the caller describes */
    if (GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) {
        if (!ch->have_prev || memcmp(ch->prev_txid, prev_txid, 32) != 0) return GZ_SG_E_NUMBER;
        ch->other_st = ch->prev_st;
        ch->have_prev = 0;
    }
    ch->other_n = n - 1;
    memcpy(ch->other_txid, prev_txid, 32);
    return GZ_SG_OK;
}

/* BIP 341's TapTweak of x-only `x` and merkle root `root`. */
static void ch_taptweak(const uint8_t x[32], const uint8_t root[32], uint8_t t[32])
{
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "TapTweak");
    gz_sign_sha256_write(&s, x, 32);
    gz_sign_sha256_write(&s, root, 32);
    gz_sign_sha256_done(&s, t);
}

/* RULE-SG:AX_REGISTERED (spec/safety-rule.md 3b, AX-R1): signer_channel.h. */
gz_sg_err_t gz_sg_ax_admit(uint32_t label)
{
    return gz_ax_admit(label) == GZ_AX_OK ? GZ_SG_OK : GZ_SG_E_AX_FAMILY;
}

gz_sg_err_t gz_sg_ch_penalties(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, const uint8_t secret[32],
                               gz_ch_penalty_signed_t *out, uint32_t *n)
{
    const secp256k1_context *ctx;
    sg_ch_t *ch = ch_get(sg, handle);
    gz_ch_penalty_t *pen;
    gz_ch_basepoints_t bp;
    secp256k1_keypair kp, tk;
    secp256k1_xonly_pubkey xq;
    uint8_t rb_sk[32], k2[32], h1[32], h2[32], buf[66], pt[33], tw[32], aux[32], sig[64];
    uint32_t np = 0, i;
    gz_sg_err_t e;
    int ok;
    if (n) *n = 0;
    if (out) memset(out, 0, sizeof *out * GZ_CH_MAX_PENALTY);
    GZ_AX_LABEL(PENALTY);
    if (gz_sg_ax_admit(GZ_AX_PENALTY) != GZ_SG_OK) return GZ_SG_E_AX_FAMILY;   /* RULE-SG:AX_REGISTERED, first */
    if (!ch || !st || !secret || !out || !n) return GZ_SG_E_ARG;
    pen = sg->ch_pen;   /* the signer's scratch, reached only once ch says sg is live */
    ctx = sg->cfg.secp;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    e = ch_state_ok(sg, ch, st);
    if (e != GZ_SG_OK) return e;
    if (ch->payout_len == 0) return GZ_SG_E_ARG;
    memset(&kp, 0, sizeof kp);
    memset(&tk, 0, sizeof tk);
    memset(rb_sk, 0, sizeof rb_sk);
    memset(k2, 0, sizeof k2);
    /* CH-23: the secret is the revoked commitment's */
    e = GZ_SG_E_SECRET;
    ok = secp256k1_ec_seckey_verify(ctx, secret);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    if (!ok || sg_ch_point_of(sg, secret, pt) != GZ_SG_OK || memcmp(pt, st->pcp_host, 33) != 0) goto done;
    e = GZ_SG_E_ARG;
    if (gz_ch_penalties(ctx, st, ch->payout, ch->payout_len, pen, GZ_CH_MAX_PENALTY, &np, &sg->ch_pen_sc) != GZ_CH_OK ||
        np == 0)
        goto done;
    /* BOLT 3's revocation private key */
    e = gz_sg_ch_basepoints(sg, ch->slot.scope, ch->c, &bp);
    if (e != GZ_SG_OK) goto done;
    e = sg_ch_secret(sg, ch->c, SG_CH_KEY_REV, rb_sk);
    if (e != GZ_SG_OK) goto done;
    memcpy(buf, bp.revocation, 33);
    memcpy(buf + 33, st->pcp_host, 33);
    gz_ch_sha256(buf, 66, h1);
    memcpy(buf, st->pcp_host, 33);
    memcpy(buf + 33, bp.revocation, 33);
    gz_ch_sha256(buf, 66, h2);
    memcpy(k2, secret, 32);
    e = GZ_SG_E_INTERNAL;
    ok = secp256k1_ec_seckey_tweak_mul(ctx, rb_sk, h1) && secp256k1_ec_seckey_tweak_mul(ctx, k2, h2) &&
         secp256k1_ec_seckey_tweak_add(ctx, rb_sk, k2) && sg_ch_point_of(sg, rb_sk, pt) == GZ_SG_OK &&
         memcmp(pt, pen[0].revocation, 33) == 0 && secp256k1_keypair_create(ctx, &kp, rb_sk);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    if (!ok) goto done;
    for (i = 0; i < np; i++) {
        gz_ch_penalty_t *p = &pen[i];
        gz_ch_penalty_signed_t *o = &out[i];
        size_t len = 0;
        tk = kp;
        if (p->target != 0) {   /* the key path: the revocation key tweaked by the output's tree */
            ch_taptweak(pt + 1, p->root, tw);
            if (!secp256k1_keypair_xonly_tweak_add(ctx, &tk, tw)) goto done;
        }
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
        if (!secp256k1_keypair_xonly_pub(ctx, &xq, NULL, &tk) ||
            !secp256k1_schnorrsig_sign32(ctx, sig, p->sighash, &tk, aux) ||
            !secp256k1_schnorrsig_verify(ctx, sig, p->sighash, 32, &xq) ||
            gz_ch_penalty_finalize(p, sig) != GZ_CH_OK || gz_ch_penalty_verify(ctx, p) != GZ_CH_OK ||
            gz_ch_tx_serialize(&p->tx, 1, o->raw, sizeof o->raw, &len) != GZ_CH_OK)
            goto done;
        o->target = p->target;
        o->htlc = p->htlc;
        memcpy(o->txid, p->txid, 32);
        memcpy(o->prev_txid, p->tx.in[0].txid, 32);
        o->prev_vout = p->tx.in[0].vout;
        o->in_value = p->spent.value;
        o->out_value = p->tx.out[0].value;
        o->fee = p->fee;
        o->vsize = p->vsize;
        o->len = (uint16_t)len;
    }
    *n = np;
    e = GZ_SG_OK;
done:
    gzw_wipe(&kp, sizeof kp);
    gzw_wipe(&tk, sizeof tk);
    gzw_wipe(rb_sk, sizeof rb_sk);
    gzw_wipe(k2, sizeof k2);
    gzw_wipe(aux, sizeof aux);
    memset(pen, 0, sizeof sg->ch_pen);
    if (e != GZ_SG_OK) memset(out, 0, sizeof *out * GZ_CH_MAX_PENALTY);
    return e;
}

/* CE-4, SG-2 (CLAIM-SAFETY 5.1, 9.7): the member's claim ladder on the
 * host's commitment. RULE-SG:CLAIM_LADDER, a new purpose of the channel's
 * HTLC key (signer_channel.h): only spends of a payment output this member
 * can already spend alone with the secret, only to its own payout script,
 * only on the host commitment it last signed, the ladder built here. */
gz_sg_err_t gz_sg_ch_claims(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n, uint32_t htlc,
                            const uint8_t secret[32], gz_sg_ch_claim_t *out, uint32_t *count)
{
    const secp256k1_context *ctx;
    sg_ch_t *ch = ch_get(sg, handle);
    gz_ch_commit_t *c;
    gz_ch_claim_rung_t *r;
    secp256k1_keypair hkp;
    secp256k1_xonly_pubkey hx;
    uint8_t base[32], hsk[32], hpub[33], aux[32], sig[64], h[32];
    uint32_t nr = 0, i;
    gz_sg_err_t e;
    if (count) *count = 0;
    if (out) memset(out, 0, sizeof *out * GZ_CH_CLAIM_MAX_RUNGS);
    GZ_AX_LABEL(CLAIM);
    if (gz_sg_ax_admit(GZ_AX_CLAIM) != GZ_SG_OK) return GZ_SG_E_AX_FAMILY;   /* RULE-SG:AX_REGISTERED, first */
    if (!ch || !st || !secret || !out || !count) return GZ_SG_E_ARG;
    c = &sg->ch_commit;   /* the signer's scratch, reached only once ch says sg is live */
    r = sg->ch_claim;
    ctx = sg->cfg.secp;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    e = ch_state_ok(sg, ch, st);
    if (e != GZ_SG_OK) return e;
    if (ch->payout_len == 0) return GZ_SG_E_ARG;
    memset(&hkp, 0, sizeof hkp);
    memset(base, 0, sizeof base);
    memset(hsk, 0, sizeof hsk);
    memset(aux, 0, sizeof aux);
    e = GZ_SG_E_CLAIM;
    /* SG-1: the D of the terms this signer holds, never the caller's */
    if (gz_ch_claim_delay(st->claim_delay) != ch->claim_delay) goto done;
    /* a payment the host offered, and its secret (D-claim1-7: the signer
     * cannot see "journaled as released"; holding the secret is what the
     * leaf asks for, and the member gives it to the host on release anyway) */
    if (htlc >= st->n_htlcs || htlc >= GZ_CH_MAX_HTLC || !st->htlcs[htlc].offered_by_host) goto done;
    gz_ch_sha256(secret, 32, h);
    if (memcmp(h, st->htlcs[htlc].payment_hash, 32) != 0) goto done;
    /* the host commitment this signer last signed: never an older one, never
     * one it has not signed (sign_other, CN-13) */
    if (ch->other_n == GZ_SG_CH_NONE || n != ch->other_n) goto done;
    if (gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, c) != GZ_CH_OK ||
        memcmp(c->txid, ch->other_txid, 32) != 0)
        goto done;
    /* built here, then judged whole as any holder judges it */
    if (gz_ch_claim_ladder(ctx, st, c, htlc, ch->payout, ch->payout_len, r, GZ_CH_CLAIM_MAX_RUNGS, &nr) != GZ_CH_OK ||
        nr == 0 ||
        !gz_ch_claim_ladder_ok(r, nr, c->txid, r[0].vout, st->htlcs[htlc].amount, ch->claim_delay, ch->payout,
                               ch->payout_len))
        goto done;
    /* the member's HTLC key at the host's per-commitment point: Y's on the host's commitment */
    e = sg_ch_secret(sg, ch->c, 1, base);
    if (e != GZ_SG_OK) goto done;
    e = GZ_SG_E_INTERNAL;
    if (!sg_ch_derive_priv(ctx, base, st->pcp_host, hsk) || sg_ch_point_of(sg, hsk, hpub) != GZ_SG_OK ||
        memcmp(hpub, c->remote_htlc, 33) != 0 || !secp256k1_keypair_create(ctx, &hkp, hsk) ||
        !secp256k1_keypair_xonly_pub(ctx, &hx, NULL, &hkp))
        goto done;
    for (i = 0; i < nr; i++) {
        gz_sg_ch_claim_t *o = &out[i];
        size_t len = 0;
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
        if (!secp256k1_schnorrsig_sign32(ctx, sig, r[i].sighash, &hkp, aux) ||
            !secp256k1_schnorrsig_verify(ctx, sig, r[i].sighash, 32, &hx) ||
            gz_ch_claim_finalize(ctx, &r[i], sig, secret) != GZ_CH_OK ||
            gz_ch_tx_serialize(&r[i].tx, 1, o->raw, sizeof o->raw, &len) != GZ_CH_OK)
            goto done;
        o->rung = r[i].rung;
        o->n_rungs = r[i].n_rungs;
        o->lock = r[i].lock;
        o->fee = r[i].fee;
        o->vsize = r[i].vsize;
        memcpy(o->txid, r[i].txid, 32);
        o->len = (uint16_t)len;
    }
    *count = nr;
    e = GZ_SG_OK;
done:
    gzw_wipe(&hkp, sizeof hkp);
    gzw_wipe(base, sizeof base);
    gzw_wipe(hsk, sizeof hsk);
    gzw_wipe(aux, sizeof aux);
    memset(c, 0, sizeof *c);
    memset(r, 0, sizeof sg->ch_claim);
    if (e != GZ_SG_OK) memset(out, 0, sizeof *out * GZ_CH_CLAIM_MAX_RUNGS);
    return e;
}

/* BIP 86's TapTweak of x-only `x`: no script tree. */
static void ch_bip86_tweak(const uint8_t x[32], uint8_t t[32])
{
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "TapTweak");
    gz_sign_sha256_write(&s, x, 32);
    gz_sign_sha256_done(&s, t);
}

gz_sg_err_t gz_sg_ch_sign_own(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n,
                              const uint8_t (*pre)[32], uint32_t n_pre, gz_sg_ch_own_t *out)
{
    const secp256k1_context *ctx;
    sg_ch_t *ch = ch_get(sg, handle);
    gz_ch_commit_t *c;
    gz_ch_htlc_tx_t *ht;
    gz_ch_tx_t child;
    secp256k1_keypair akp, hkp;
    secp256k1_xonly_pubkey ax, hx;
    uint8_t base[32], hsk[32], hpub[33], ask[32], apub[33], tw[32], aux[32], msg[32], hh[32];
    uint64_t vsize = 0;
    uint32_t nh = 0, i, k, last;
    gz_sg_err_t e;
    int ok;
    if (out) memset(out, 0, sizeof *out);
    if (!ch || !st || !out || (n_pre && !pre) || n > GZ_SG_CH_MAX_N) return GZ_SG_E_ARG;
    c = &sg->ch_commit;   /* the signer's scratch, reached only once ch says sg is live (review b L-3) */
    ht = sg->ch_htlc;
    ctx = sg->cfg.secp;
    if (sg->cfg.role != GZ_SG_ROLE_MEMBER) return GZ_SG_E_KIND;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    e = ch_state_ok(sg, ch, st);
    if (e != GZ_SG_OK) return e;
    if (ch->own_done == GZ_SG_CH_NONE || n != ch->own_done) return GZ_SG_E_NUMBER;
    {   /* its own point for n: the commitment it completed, never another */
        uint8_t sec[32], pt[33];
        e = sg_ch_member_pcs(sg, ch->c, ch->funding_txid, ch->funding_vout, n, sec);
        if (e == GZ_SG_OK) e = sg_ch_point_of(sg, sec, pt);
        gzw_wipe(sec, sizeof sec);
        if (e != GZ_SG_OK) return e;
        if (memcmp(pt, st->pcp_member, 33) != 0) return GZ_SG_E_SECRET;
    }
    memset(&akp, 0, sizeof akp);
    memset(&hkp, 0, sizeof hkp);
    memset(base, 0, sizeof base);
    memset(hsk, 0, sizeof hsk);
    memset(ask, 0, sizeof ask);
    e = GZ_SG_E_ARG;
    if (gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_MEMBER, c) != GZ_CH_OK ||
        gz_ch_build_htlc_txs(ctx, st, c, ht, GZ_CH_MAX_HTLC, &nh) != GZ_CH_OK ||
        gz_ch_anchor_child(c, &child, &vsize) != GZ_CH_OK)
        goto done;
    last = (uint32_t)c->tx.n_out - 1;
    /* 4.4: the anchor-only child, by the anchor basepoint's key under BIP 86 */
    e = sg_ch_secret(sg, ch->c, 2, ask);
    if (e != GZ_SG_OK) goto done;
    e = GZ_SG_E_INTERNAL;
    ok = sg_ch_point_of(sg, ask, apub) == GZ_SG_OK && memcmp(apub, st->member.anchor, 33) == 0 &&
         secp256k1_keypair_create(ctx, &akp, ask);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    if (!ok) goto done;
    ch_bip86_tweak(apub + 1, tw);
    if (!secp256k1_keypair_xonly_tweak_add(ctx, &akp, tw) || !secp256k1_keypair_xonly_pub(ctx, &ax, NULL, &akp))
        goto done;
    {
        uint8_t axb[32];
        if (!secp256k1_xonly_pubkey_serialize(ctx, axb, &ax) || c->tx.out[last].len != 34 ||
            memcmp(c->tx.out[last].script + 2, axb, 32) != 0)
            goto done;
    }
    if (gz_ch_sighash(&child, &c->tx.out[last], 0, 0x00, NULL, msg) != GZ_CH_OK) goto done;
    sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
    if (!secp256k1_schnorrsig_sign32(ctx, out->child_sig, msg, &akp, aux) ||
        !secp256k1_schnorrsig_verify(ctx, out->child_sig, msg, 32, &ax))
        goto done;
    /* 5.1: the member's HTLC-success signatures, by its HTLC key at its own
     * point for n, for the payments the host offered whose preimage it has */
    out->n_htlc = nh;
    e = sg_ch_secret(sg, ch->c, 1, base);
    if (e != GZ_SG_OK) goto done;
    e = GZ_SG_E_INTERNAL;
    ok = sg_ch_derive_priv(ctx, base, st->pcp_member, hsk) && sg_ch_point_of(sg, hsk, hpub) == GZ_SG_OK &&
         memcmp(hpub, c->local_htlc, 33) == 0 && secp256k1_keypair_create(ctx, &hkp, hsk) &&
         secp256k1_keypair_xonly_pub(ctx, &hx, NULL, &hkp);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    if (!ok) goto done;
    for (i = 0; i < nh; i++) {
        const gz_ch_htlc_t *h;
        if (!ht[i].is_success || ht[i].htlc >= st->n_htlcs) continue;
        h = &st->htlcs[ht[i].htlc];
        if (!h->offered_by_host) continue;
        for (k = 0; k < n_pre; k++) {
            gz_ch_sha256(pre[k], 32, hh);
            if (memcmp(hh, h->payment_hash, 32) == 0) break;
        }
        if (k == n_pre) continue;
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
        if (!secp256k1_schnorrsig_sign32(ctx, out->htlc_sig[i], ht[i].sighash, &hkp, aux) ||
            !secp256k1_schnorrsig_verify(ctx, out->htlc_sig[i], ht[i].sighash, 32, &hx))
            goto done;
        /* 5.3: its anchor-only child, by A_m as the commitment's */
        if (gz_ch_htlc_anchor_child(&ht[i], &child, &vsize) != GZ_CH_OK ||
            gz_ch_sighash(&child, &ht[i].tx.out[1], 0, 0x00, NULL, msg) != GZ_CH_OK)
            goto done;
        sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, aux, sizeof aux);
        if (!secp256k1_schnorrsig_sign32(ctx, out->htlc_child_sig[i], msg, &akp, aux) ||
            !secp256k1_schnorrsig_verify(ctx, out->htlc_child_sig[i], msg, 32, &ax))
            goto done;
        out->has_sig[i] = 1;
    }
    e = GZ_SG_OK;
done:
    gzw_wipe(&akp, sizeof akp);
    gzw_wipe(&hkp, sizeof hkp);
    gzw_wipe(base, sizeof base);
    gzw_wipe(hsk, sizeof hsk);
    gzw_wipe(ask, sizeof ask);
    gzw_wipe(aux, sizeof aux);
    memset(c, 0, sizeof *c);
    memset(ht, 0, sizeof sg->ch_htlc);
    if (e != GZ_SG_OK) memset(out, 0, sizeof *out);
    return e;
}

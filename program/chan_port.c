/* The production channel port (gazpacho/chan_port.h; SL2-E1a) over the
 * signer (signer/: gazpacho/signer_channel.h), compiled into the release
 * program and the test builds (SL2-B9 piece B9-4, docs/notes/d2-open.md 4.2
 * P-4). Built on tentative owner decisions (2026-12-07); to be compared with
 * the owner's final answers.
 *
 * One signer per incarnation, made from the key port's seed source, network
 * and epoch at the first call and wiped with gzp_chan_wipe when the
 * incarnation ends, like the node's own memory. Channel keys, nonces and
 * per-commitment secrets stay inside it; the engine sees the signer port of
 * channel_engine.h, one binding per open channel.
 *
 * No stand-in here (docs/notes/lobby-keys-check.md 6):
 *   - P-1: every c is recorded with the signer for its lobby (p_index,
 *     gz_sg_ch_index) before the node asks any key of it; the signer derives
 *     nothing of an unrecorded c;
 *   - P-2 and P-3: this port gives no K and no payout_script. The member's K
 *     comes from the one receive allocator and its payout_script is the
 *     seat's record-64 script, both given by the node at the opening (B9-5);
 *   - a bind goes only through the signer's tree hold (TH-4), which the
 *     signer builds itself from the round's inputs the node hands it
 *     (p_hold, gz_sg_tree_hold; TH-3, SL2-B9 B9b).
 * The test builds' stand-ins (chan_signer.c: K at c + 100, BIP 86 of the
 * factory key, the stand-in hold) are installed over this port by the
 * executor, in test builds only. */
#include "chanport.h"
#include "gzp.h"

#include "gazpacho/signer_channel.h"

#include <ctype.h>
#include <openssl/crypto.h>
#include <stdlib.h>
#include <string.h>

typedef struct gzp_chan_bnd gzp_chan_bnd_t;

struct gzp_chan_bnd {
    int used;
    gzp_chan_t *owner;
    gz_sg_ch_t h;
};

typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint8_t factory[33];
    int held;                    /* the signer holds this scope's tree, built by gz_sg_tree_hold (TH-3) */
} gzp_chan_slot_t;

struct gzp_chan {
    gz_chan_port_t port;
    gzp_chan_cfg_t cfg;
    gz_signer_t *sg;             /* gz_signer_size() bytes, made at the first call */
    int ready;
    gzp_chan_slot_t slots[GZP_CHAN_MAX_SLOTS];
    gzp_chan_bnd_t b[GZP_CHAN_MAX_BINDINGS];
    gz_sg_ch_signed_t s;         /* sign_other's, copied out and wiped */
    gz_sg_ch_claim_t claims[GZ_CH_CLAIM_MAX_RUNGS];   /* claims' (J-1), copied out and wiped */
#ifdef GZP_TEST_BUILD
    const gzp_chan_standin_t *standin;   /* test builds only: CHP_CMD_OPEN's stand-ins (chan_signer.c) */
#endif
};

static int seed_fn(void *ctx, uint8_t out[64])
{
    const gzp_chan_cfg_t *c = ctx;
    return c->keys->src.seed(c->keys->src.ctx, out);
}

static int ready(gzp_chan_t *ch)
{
    gz_sg_config_t c;
    if (ch->ready) return 1;
    memset(&c, 0, sizeof c);
    c.secp = ch->cfg.secp;
    c.role = ch->cfg.host ? GZ_SG_ROLE_HOST : GZ_SG_ROLE_MEMBER;
    c.network = ch->cfg.keys->wnet;
    c.epoch = ch->cfg.keys->epoch;
    c.frozen = ch->cfg.keys->frozen;
    c.seed.seed = seed_fn;
    c.seed.ctx = &ch->cfg;
    c.random = ch->cfg.random;
    c.max_feerate = 100;   /* 0.1 sat/vB: the channel signer pays no fee of its own here */
    if (gz_signer_init(ch->sg, gz_signer_size(), &c) != GZ_SG_OK) return 0;
    ch->ready = 1;
    return 1;
}

/* The slot (scope, epoch, index), registered once; its factory key. */
static int slot_of(gzp_chan_t *ch, const uint8_t scope[32], uint32_t epoch, uint32_t index, gz_sg_slot_t *slot,
                   uint8_t factory[33])
{
    uint8_t contribution[33];
    gzp_chan_slot_t *free_one = NULL;
    size_t i;
    for (i = 0; i < GZP_CHAN_MAX_SLOTS; i++) {
        gzp_chan_slot_t *s = &ch->slots[i];
        if (!s->used) {
            if (!free_one) free_one = s;
            continue;
        }
        if (memcmp(s->slot.scope, scope, 32) != 0) continue;
        if (s->slot.epoch != epoch || s->slot.key_index != index) return 0;   /* one pair per scope */
        *slot = s->slot;
        memcpy(factory, s->factory, 33);
        return 1;
    }
    if (!free_one) return 0;
    memset(free_one, 0, sizeof *free_one);
    memcpy(free_one->slot.scope, scope, 32);
    free_one->slot.epoch = epoch;
    free_one->slot.key_index = index;
    if (gz_sg_slot_add(ch->sg, &free_one->slot, contribution, free_one->factory) != GZ_SG_OK) {
        memset(free_one, 0, sizeof *free_one);
        return 0;
    }
    free_one->used = 1;
    *slot = free_one->slot;
    memcpy(factory, free_one->factory, 33);
    return 1;
}

static int p_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                  gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    gzp_chan_t *ch = ctx;
    gz_sg_slot_t slot;
    memset(member_K, 0, 33);
    memset(payout, 0, 34);
    if (!ready(ch) || !slot_of(ch, scope, epoch, index, &slot, factory)) return -1;
    /* c was told to the signer by the node first (p_index): an unrecorded c derives nothing */
    if (gz_sg_ch_basepoints(ch->sg, scope, c, bp) != GZ_SG_OK) return -1;
    if (ch->cfg.host) return 0;
#ifdef GZP_TEST_BUILD
    if (ch->standin && ch->standin->keys) return ch->standin->keys(ch->cfg.secp, ch->sg, &slot, factory, c, member_K, payout);
#endif
    /* P-2, P-3: no K and no payout_script from this port; the node gives both at the opening (B9-5) */
    return 0;
}

/* B9-4 (docs/notes/d2-open.md 4.1): the signer's channel-index register. */
static int p_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    gzp_chan_t *ch = ctx;
    gz_sg_slot_t slot;
    uint8_t factory[33];
    if (!ready(ch) || !slot_of(ch, scope, epoch, index, &slot, factory)) return -1;
    return gz_sg_ch_index(ch->sg, &slot, c) == GZ_SG_OK ? 0 : -1;
}

/* SL2-B9 B9b, TH-3 (docs/notes/d2-open.md 7): the signer's own tree hold of
 * the round the node names, built from the round's inputs (gz_sg_tree_hold).
 * A refusal leaves no hold for the scope. */
static int p_hold(void *ctx, const gz_chan_hold_t *h)
{
    gzp_chan_t *ch = ctx;
    gz_sg_slot_t slot;
    gz_sg_hold_in_t in;
    uint8_t factory[33];
    size_t i;
    if (!ready(ch) || !slot_of(ch, h->scope, h->key_epoch, h->key_index, &slot, factory)) return -1;
    memset(&in, 0, sizeof in);
    in.propose = h->propose;
    in.propose_len = h->propose_len;
    in.outer = h->outer;
    in.outer_len = h->outer_len;
    in.outer_sig = h->outer_sig;
    in.current = h->current;
    in.current_len = h->current_len;
    in.current_sig = h->current_sig;
    in.signed_round_id = h->signed_round_id;
    in.payout_index = h->payout_index;
    for (i = 0; i < GZP_CHAN_MAX_SLOTS; i++)
        if (ch->slots[i].used && memcmp(ch->slots[i].slot.scope, h->scope, 32) == 0) {
            ch->slots[i].held = gz_sg_tree_hold(ch->sg, &slot, &in) == GZ_SG_OK;
            return ch->slots[i].held ? 0 : -1;
        }
    return -1;
}

#ifdef GZP_TEST_BUILD
/* Whether the scope's tree is held by gz_sg_tree_hold (the test builds' stand-in then stays off it). */
static int slot_held(const gzp_chan_t *ch, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < GZP_CHAN_MAX_SLOTS; i++)
        if (ch->slots[i].used && memcmp(ch->slots[i].slot.scope, scope, 32) == 0) return ch->slots[i].held;
    return 0;
}
#endif

/* ---- the engine's signer port, per binding ---- */

_Static_assert(GZ_CHE_SIGNER_LIMIT == GZ_SG_E_LIMIT, "the engine knows the signer's limit by its number");

static int s_vnonce(void *c, uint64_t n, uint8_t pub[66])
{
    gzp_chan_bnd_t *b = c;
    return (int)gz_sg_ch_vnonce(b->owner->sg, b->h, n, pub);
}

static int s_sign_other(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                        const uint8_t vn[66], gz_che_signed_t *out)
{
    gzp_chan_bnd_t *b = c;
    gz_sg_ch_signed_t *s = &b->owner->s;
    int r = (int)gz_sg_ch_sign_other(b->owner->sg, b->h, st, n, paid, n_paid, vn, s);
    memset(out, 0, sizeof *out);
    if (r == 0) {
        memcpy(out->psig, s->psig, sizeof out->psig);
        memcpy(out->txid, s->txid, 32);
        out->n_htlc = s->n_htlc;
        memcpy(out->htlc_txid, s->htlc_txid, sizeof out->htlc_txid);
        memcpy(out->htlc_sig, s->htlc_sig, sizeof out->htlc_sig);
    }
    memset(s, 0, sizeof *s);
    return r;
}

static int s_complete(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                      const uint8_t psig[98], uint8_t sig[64], uint8_t txid[32])
{
    gzp_chan_bnd_t *b = c;
    return (int)gz_sg_ch_complete(b->owner->sg, b->h, st, n, paid, n_paid, psig, sig, txid);
}

static int s_check(void *c, const uint8_t pt[33], const uint8_t sec[32])
{
    gzp_chan_bnd_t *b = c;
    GZP_SECRET("channel_secret_received", sec, 32); /* the peer's revealed per-commitment secret (8.3), test build */
    return (int)gz_sg_ch_check_secret(b->owner->sg, pt, sec);
}

static int s_point(void *c, uint64_t n, uint8_t pt[33])
{
    gzp_chan_bnd_t *b = c;
    return (int)gz_sg_ch_point(b->owner->sg, b->h, n, pt);
}

static int s_msecret(void *c, uint64_t n, uint8_t s[32])
{
    gzp_chan_bnd_t *b = c;
    int r = (int)gz_sg_ch_member_secret(b->owner->sg, b->h, n, s);
    if (r == 0) GZP_SECRET("channel_secret_member", s, 32); /* a per-commitment secret (8.3), test build */
    return r;
}

static int s_hsecret(void *c, uint8_t s[32], uint8_t pt[33])
{
    gzp_chan_bnd_t *b = c;
    int r = (int)gz_sg_ch_host_secret(b->owner->sg, s, pt);
    if (r == 0) GZP_SECRET("channel_secret_host", s, 32); /* a per-commitment secret (8.3), test build */
    return r;
}

static int s_rollback(void *c, uint64_t n, const uint8_t prev[32])
{
    gzp_chan_bnd_t *b = c;
    return (int)gz_sg_ch_rollback(b->owner->sg, b->h, n, prev);
}

static int s_penalties(void *c, const gz_ch_state_t *st, const uint8_t secret[32], gz_ch_penalty_signed_t *out,
                       uint32_t *n)
{
    gzp_chan_bnd_t *b = c;
    GZP_SECRET("channel_secret_penalty", secret, 32); /* the revealed secret a penalty is made with (8.3), test build */
    return (int)gz_sg_ch_penalties(b->owner->sg, b->h, st, secret, out, n);
}

/* J-1 (journal.md 9.2a): the claim ladder signed at a release (CE-4, SG-2), for the release batch */
static int s_claims(void *c, const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t secret[32],
                    gz_che_rung_t *out, uint32_t *count)
{
    gzp_chan_bnd_t *b = c;
    gz_sg_ch_claim_t *cl = b->owner->claims;
    uint32_t k = 0, i;
    int r = (int)gz_sg_ch_claims(b->owner->sg, b->h, st, n, htlc, secret, cl, &k);
    *count = 0;
    if (r == 0 && (k == 0 || k > GZ_CH_CLAIM_MAX_RUNGS)) r = -1;
    for (i = 0; r == 0 && i < k; i++) {
        if (cl[i].len == 0 || cl[i].len > GZ_CHE_RUNG_RAW) {
            r = -1;
            break;
        }
        out[i].len = cl[i].len;
        memcpy(out[i].raw, cl[i].raw, cl[i].len);
    }
    if (r == 0) *count = k;
    OPENSSL_cleanse(cl, sizeof b->owner->claims);
    return r;
}

static int s_drop(void *c)
{
    gzp_chan_bnd_t *b = c;
    return (int)gz_sg_ch_drop_nonces(b->owner->sg, b->h);
}

static int p_bind(void *ctx, const gz_chan_bind_t *in, gz_che_signer_t *signer, uint8_t funding_txid[32],
                  uint64_t *amount)
{
    gzp_chan_t *ch = ctx;
    gz_sg_slot_t slot;
    gz_sg_ch_bind_t b;
    gzp_chan_bnd_t *bnd = NULL;
    uint8_t factory[33];
    size_t i;
    memset(signer, 0, sizeof *signer);
    if (!ready(ch) || !slot_of(ch, in->scope, in->key_epoch, in->key_index, &slot, factory)) return -1;
    for (i = 0; i < GZP_CHAN_MAX_BINDINGS && !bnd; i++)
        if (!ch->b[i].used) bnd = &ch->b[i];
    if (!bnd) return -1;
    memset(&b, 0, sizeof b);
    b.c = in->c;
    memcpy(b.other_factory, in->other_factory, 33);
    b.kickoff = in->kickoff;
    b.kickoff_len = in->kickoff_len;
    b.leaf = in->leaf;
    b.leaf_len = in->leaf_len;
    b.incarnation = ch->cfg.incarnation;
    b.own_completed = in->own_completed;
    b.other_signed = in->other_signed;
    memcpy(b.other_txid, in->other_txid, 32);
    b.payout_script = in->payout;
    b.payout_len = in->payout_len;
    /* TH-4: the host's bind names its member's position, from the channel_index record (the node's word);
     * a member binds only its own leaf of the hold, whatever this says */
    b.member = ch->cfg.host ? in->member : 0;
    b.own_state = in->own_state;   /* A5: proved by the signer, not taken from the node */
    b.own_sig = in->own_sig;
    b.other_state = in->other_state;
    b.prev_state = in->prev_state;
    b.prev_txid = in->prev_txid;
    b.paid = in->paid;
    b.n_paid = in->n_paid;
    b.prev_paid = in->prev_paid;
    b.n_prev_paid = in->n_prev_paid;
    memset(bnd, 0, sizeof *bnd);
#ifdef GZP_TEST_BUILD
    /* the stand-in pair only on a scope whose tree the signer does not hold: a real hold is never widened */
    if (!slot_held(ch, in->scope) && ch->standin && ch->standin->bind &&
        ch->standin->bind(ch->cfg.host, ch->sg, &slot, &b) != 0)
        return -1;
#endif
    if (gz_sg_ch_bind(ch->sg, &slot, &b, &bnd->h, funding_txid, amount) != GZ_SG_OK) return -1;
    bnd->used = 1;
    bnd->owner = ch;
    signer->ctx = bnd;
    signer->vnonce = s_vnonce;
    signer->sign_other = s_sign_other;
    signer->complete = s_complete;
    signer->check_secret = s_check;
    signer->point = s_point;
    signer->member_secret = s_msecret;
    signer->host_pcs = s_hsecret;
    signer->rollback = s_rollback;
    signer->drop_nonces = s_drop;
    signer->penalties = s_penalties;
    signer->claims = s_claims;
    return 0;
}

static void p_unbind(void *ctx, gz_che_signer_t *signer)
{
    gzp_chan_t *ch = ctx;
    gzp_chan_bnd_t *bnd = signer ? signer->ctx : NULL;
    size_t i;
    if (!bnd) return;
    for (i = 0; i < GZP_CHAN_MAX_BINDINGS; i++)
        if (bnd == &ch->b[i] && bnd->used) {
            gz_sg_ch_unbind(ch->sg, bnd->h);
            memset(bnd, 0, sizeof *bnd);
        }
    memset(signer, 0, sizeof *signer);
}

/* ---- the node key (SL2-E2b; keys.md 12.1) ---- */

static int p_node_id(void *ctx, const uint8_t scope[32], uint32_t c, uint8_t id[33])
{
    gzp_chan_t *ch = ctx;
    memset(id, 0, 33);
    if (!ready(ch)) return -1;
    return gz_sg_ch_node_id(ch->sg, scope, c, id) == GZ_SG_OK ? 0 : -1;
}

static int p_onion_ecdh(void *ctx, const uint8_t scope[32], uint32_t c, const uint8_t point[33], uint8_t ss[32])
{
    gzp_chan_t *ch = ctx;
    memset(ss, 0, 32);
    if (!ready(ch)) return -1;
    if (gz_sg_ch_onion_ecdh(ch->sg, scope, c, point, ss) != GZ_SG_OK) return -1;
    GZP_SECRET("onion_shared_secret", ss, 32); /* the node key's ECDH (8.3), test build */
    return 0;
}

/* The wallet's own BOLT 11 network code (payment.md PM-2, PM-D6). */
static const char *bolt11_net(gzw_network n)
{
    switch (n) {
    case GZW_NET_SIGNET: return "tbs";
    case GZW_NET_TESTNET:
    case GZW_NET_TESTNET4: return "tb";
    case GZW_NET_REGTEST: return "bcrt";
    default: return NULL;
    }
}

/* The invoice the record describes, signed. The record keeps when it
 * expires, not when it was made: the string says made one week before it
 * expires, with a week's expiry, so that it is the same string whenever it
 * is signed again (RFC 6979) and never dated in the future. */
static int p_invoice(void *ctx, const uint8_t scope[32], uint32_t c, const gz_pay_invoice_t *inv, char *out,
                     size_t cap)
{
    gzp_chan_t *ch = ctx;
    bolt11_invoice_t *b;
    const char *net;
    int r;
    if (cap) out[0] = 0;
    if (!ready(ch) || !(net = bolt11_net(ch->cfg.keys->wnet)) || inv->expires_at < 604800u ||
        inv->expires_at - 604800u > UINT32_MAX || inv->cltv_expiry_delta > 0xFFFFu)
        return -1;
    if (!(b = calloc(1, sizeof *b))) return -1;
    memcpy(b->network, net, strlen(net) + 1);
    b->amount_msat = inv->amount_msat;
    b->has_amount = 1;
    b->timestamp = (uint32_t)(inv->expires_at - 604800u);
    b->expiry = 604800u;
    memcpy(b->payment_hash, inv->hash, 32);
    memcpy(b->payment_secret, inv->secret, 32);
    b->has_payment_secret = inv->has_secret ? 1 : 0;
    if (inv->has_secret) GZP_SECRET("payment_secret", inv->secret, 32); /* 8.3, test build */
    b->features = (uint16_t)((1u << BOLT11_FEATURE_VAR_ONION) | (1u << BOLT11_FEATURE_PAYMENT_SECRET));
    b->min_final_cltv_expiry = (int)inv->c;
    memcpy(b->payee_pubkey, inv->payee_id, 33);
    b->n_hints = 1;
    b->hints[0].n_hops = 1;
    memcpy(b->hints[0].hops[0].pubkey, inv->host_id, 33);
    b->hints[0].hops[0].short_channel_id = inv->scid;
    b->hints[0].hops[0].fee_base_msat = inv->fee_base_msat;
    b->hints[0].hops[0].fee_ppm = inv->fee_ppm;
    b->hints[0].hops[0].cltv_expiry_delta = (uint16_t)inv->cltv_expiry_delta;
    r = gz_sg_ch_invoice(ch->sg, scope, c, b, out, cap) == GZ_SG_OK ? 0 : -1;
    OPENSSL_cleanse(b, sizeof *b);
    free(b);
    return r;
}

/* 1 if the invoice, decoded already, carries payment metadata (BOLT 11 field `m`, type 27), of any length: the payee
 * asks for it back in the onion, which has no place for it (payment.md PM-4). The reader takes the feature as
 * understood and drops a field it finds too long, so the string itself is asked: past the timestamp (7 characters),
 * each field is its type, two characters of length and its data, up to the signature (104) and checksum (6). */
static int has_metadata(const char *s)
{
    static const char B32[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
    const char *sep = strrchr(s, '1');
    size_t n = strlen(s), at = sep ? (size_t)(sep - s) + 1u + 7u : n, end = n > 110u ? n - 110u : 0;
    while (at + 3u <= end) {
        unsigned v[3];
        for (int i = 0; i < 3; i++) {
            const char *q = strchr(B32, tolower((unsigned char)s[at + (size_t)i]));
            if (!q) return 1;   /* no such string decodes */
            v[i] = (unsigned)(q - B32);
        }
        if (v[0] == 27u) return 1;
        at += 3u + v[1] * 32u + v[2];
    }
    return 0;
}

/* PM-4: the string decoded and its signature checked (bolt11_decode does both), on this wallet's network. The
 * route hint counts only when it is one hop: any other leaves the host's key zero, which no channel has. */
static int p_read_invoice(void *ctx, const char *s, gz_pay_invoice_t *inv)
{
    gzp_chan_t *ch = ctx;
    const char *net = bolt11_net(ch->cfg.keys->wnet);
    bolt11_invoice_t *b = calloc(1, sizeof *b);
    int r = -1;
    memset(inv, 0, sizeof *inv);
    if (b && net && bolt11_decode((secp256k1_context *)ch->cfg.secp, s, b) == 1) r = strcmp(b->network, net) == 0 ? 0 : -2;
    if (r == 0 && has_metadata(s)) r = -1;
    if (r == 0) {
        memcpy(inv->hash, b->payment_hash, 32);
        memcpy(inv->secret, b->payment_secret, 32);
        inv->has_secret = b->has_payment_secret ? 1 : 0;
        inv->amount_msat = b->has_amount ? b->amount_msat : 0;
        inv->c = b->min_final_cltv_expiry < 0 ? UINT32_MAX : (uint32_t)b->min_final_cltv_expiry;
        inv->expires_at = (uint64_t)b->timestamp + b->expiry;
        memcpy(inv->payee_id, b->payee_pubkey, 33);
        if (b->n_hints == 1 && b->hints[0].n_hops == 1) {
            const bolt11_hop_hint_t *h = &b->hints[0].hops[0];
            memcpy(inv->host_id, h->pubkey, 33);
            inv->scid = h->short_channel_id;
            inv->fee_base_msat = h->fee_base_msat;
            inv->fee_ppm = h->fee_ppm;
            inv->cltv_expiry_delta = h->cltv_expiry_delta;
        }
    }
    if (b) OPENSSL_cleanse(b, sizeof *b);
    free(b);
    return r;
}

gzp_chan_t *gzp_chan_new(void)
{
    gzp_chan_t *ch = calloc(1, sizeof *ch);
    if (!ch) return NULL;
    ch->sg = malloc(gz_signer_size());
    if (!ch->sg) {
        free(ch);
        return NULL;
    }
    return ch;
}

const gz_chan_port_t *gzp_chan_start(gzp_chan_t *ch, const gzp_chan_cfg_t *cfg)
{
    gzp_chan_wipe(ch);
    ch->cfg = *cfg;
    ch->port.ctx = ch;
    ch->port.keys = p_keys;
    ch->port.bind = p_bind;
    ch->port.unbind = p_unbind;
    ch->port.index = p_index;
    ch->port.hold = p_hold;
    ch->port.node_id = p_node_id;
    ch->port.onion_ecdh = p_onion_ecdh;
    ch->port.invoice = p_invoice;
    ch->port.read_invoice = p_read_invoice;
    return &ch->port;
}

#ifdef GZP_TEST_BUILD
void gzp_chan_set_standin(gzp_chan_t *ch, const gzp_chan_standin_t *s) { ch->standin = s; }
#endif

void gzp_chan_wipe(gzp_chan_t *ch)
{
    gz_signer_t *sg;
    if (!ch) return;
    sg = ch->sg;
    if (ch->ready) gz_signer_wipe(sg);
    OPENSSL_cleanse(sg, gz_signer_size());
    OPENSSL_cleanse(ch, sizeof *ch);
    ch->sg = sg;
}

void gzp_chan_free(gzp_chan_t *ch)
{
    if (!ch) return;
    gzp_chan_wipe(ch);
    free(ch->sg);
    free(ch);
}

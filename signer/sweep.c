/* The host's timeout sweep: gz_sg_sweep_hold, gz_sg_sweep_pin and
 * gz_sg_host_sweep (docs/notes/signer.md 2.3; spec/exit.md 6.8, "The host's
 * transactions"). Slice 1.5, P5, INTERIM: it exists only while the tree's
 * host-only leaves do (exit.md 3.2), and goes or is re-decided at the #508
 * re-import.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Every value a check reads comes from the signer's own state: the tree it
 * rebuilt and holds for the scope (amounts, scripts, leaves, the profile),
 * the seed (the destination and the key), its own settings (the sweep
 * ceiling and the index cap). The caller names outpoints, sequences, the
 * lock time, the destination index, the fee and, under D38, the receive
 * mark it reports. */
#include "internal.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* an output's index is kept in a byte (sg_sw_out_t.vout) */
_Static_assert(GZT_MAX_OUTPUTS <= 256, "a tree output index fits in a byte");

/* As signer.c: a constant-time test declares here what is public once computed. */
#ifndef GZ_SG_DECLASSIFY
#define GZ_SG_DECLASSIFY(p, n) ((void)(p), (void)(n))
#endif

#define SW_HEIGHT_LIMIT 500000000u    /* below: a lock time is a height */
#define SW_SEQ_FINAL 0xffffffffu
#define SW_SEQ_NO_RELATIVE 0x80000000u  /* BIP 68's disable flag */
#define SW_SCRIPT_MAX 48u               /* <5-byte number> op DROP <32> CHECKSIG */
#define SW_SIGMSG_DEFAULT 174u          /* gzt_sigmsg's length for SIGHASH_DEFAULT */
#define SW_SPEND_TYPE_AT 169u           /* the spend_type byte in it */

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

static sg_held_t *held_of(gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < GZ_SG_SWEEP_MAX_TREES; i++)   /* a scope is public: memcmp is fine */
        if (sg->held[i].used && memcmp(sg->held[i].slot.scope, scope, 32) == 0) return &sg->held[i];
    return NULL;
}

/* C569 (c), [MILESTONE-ONLY] MT-54 (spec/channel.md 2): may a channel whose
 * kickoff and leaf have these txids be bound under `scope`? Yes when both are
 * transactions of the tree held for the scope; no when a tree is held and
 * either is not in it. With no tree held: yes, until the signer holds a tree
 * for both roles (C569 (b), SL2-B9), allowed only while the zero-balance gate
 * keeps every member at zero. */
int sg_held_names(const gz_signer_t *sg, const uint8_t scope[32], const uint8_t kickoff[32], const uint8_t leaf[32])
{
    size_t i;
    uint32_t j;
    int k = 0, l = 0;
    for (i = 0; i < GZ_SG_SWEEP_MAX_TREES; i++) {
        const sg_held_t *h = &sg->held[i];
        if (!h->used || memcmp(h->slot.scope, scope, 32) != 0) continue;
        for (j = 0; j < h->n_nodes && j < GZ_TREE_MAX_NODES; j++) {
            if (memcmp(h->txid[j], kickoff, 32) == 0) k = 1;
            if (memcmp(h->txid[j], leaf, 32) == 0) l = 1;
        }
        return k && l;
    }
    return 1;
}

void sg_sweep_forget(gz_signer_t *sg, const uint8_t scope[32])
{
    sg_held_t *h = held_of(sg, scope);
    if (h) gzw_wipe(h, sizeof *h);
}

/* The slot named by the call: a live host signer, the current epoch, and a
 * held slot with that scope, epoch and key_index. */
static gz_sg_err_t named_slot(gz_signer_t *sg, const gz_sg_slot_t *slot, sg_slot_t **out)
{
    sg_slot_t *s;
    if (sg->cfg.role != GZ_SG_ROLE_HOST) return GZ_SG_E_KIND;
    if (slot->epoch != sg->cfg.epoch || sg->cfg.frozen) return GZ_SG_E_EPOCH;
    s = sg_find(sg, slot->scope);
    if (!s || s->slot.epoch != slot->epoch || s->slot.key_index != slot->key_index) return GZ_SG_E_SLOT;
    *out = s;
    return GZ_SG_OK;
}

/* ---- the host's leaves, rebuilt here ---- */

/* BIP 341's minimal script number (tapscript's encode_scriptnum, as core/tree). */
static size_t scriptnum(uint8_t *out, uint32_t v)
{
    uint8_t tmp[5];
    size_t n = 0;
    if (v == 0) { out[0] = 0x00; return 1; }
    if (v <= 16) { out[0] = (uint8_t)(0x50 + v); return 1; }
    while (v) { tmp[n++] = (uint8_t)v; v >>= 8; }
    if (tmp[n - 1] & 0x80) tmp[n++] = 0;
    out[0] = (uint8_t)n;
    memcpy(out + 1, tmp, n);
    return n + 1;
}

/* <v> OP_CHECKLOCKTIMEVERIFY or OP_CHECKSEQUENCEVERIFY, OP_DROP, <the host's
 * x-only factory key>, OP_CHECKSIG; and its BIP 341 leaf hash (version 0xc0). */
static size_t leaf_of(int kind, uint32_t v, const uint8_t key33[33], uint8_t script[SW_SCRIPT_MAX], uint8_t hash[32])
{
    gz_sign_sha256_t s;
    uint8_t pre[2];
    size_t n = scriptnum(script, v);
    script[n++] = kind == SG_SW_CSV ? 0xb2 : 0xb1;
    script[n++] = 0x75;
    script[n++] = 0x20;
    memcpy(script + n, key33 + 1, 32);
    n += 32;
    script[n++] = 0xac;
    pre[0] = 0xc0;
    pre[1] = (uint8_t)n;
    gz_sign_tagged_init(&s, "TapLeaf");
    gz_sign_sha256_write(&s, pre, 2);
    gz_sign_sha256_write(&s, script, n);
    gz_sign_sha256_done(&s, hash);
    return n;
}

/* The P2TR script of `internal` tweaked with the one-leaf tree `leaf`, and
 * the output key's parity (for the control block). */
static int tweaked(const secp256k1_context *secp, const uint8_t internal[32], const uint8_t leaf[32],
                   uint8_t script[34], int *parity)
{
    secp256k1_xonly_pubkey ik, ok;
    secp256k1_pubkey q;
    uint8_t t[32];
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "TapTweak");
    gz_sign_sha256_write(&s, internal, 32);
    gz_sign_sha256_write(&s, leaf, 32);
    gz_sign_sha256_done(&s, t);
    if (!secp256k1_xonly_pubkey_parse(secp, &ik, internal) || !secp256k1_xonly_pubkey_tweak_add(secp, &q, &ik, t) ||
        !secp256k1_xonly_pubkey_from_pubkey(secp, &ok, parity, &q))
        return 0;
    script[0] = 0x51;
    script[1] = 0x20;
    return secp256k1_xonly_pubkey_serialize(secp, script + 2, &ok);
}

/* 1 if `script` is exactly the host's leaf of `kind` at `v` on `internal`. */
static int is_leaf(const gz_signer_t *sg, const uint8_t key33[33], int kind, uint32_t v, const uint8_t internal[32],
                   const uint8_t *script, size_t len)
{
    uint8_t ls[SW_SCRIPT_MAX], lh[32], spk[34];
    int parity = 0;
    if (len != 34) return 0;
    leaf_of(kind, v, key33, ls, lh);
    return tweaked(sg->cfg.secp, internal, lh, spk, &parity) && memcmp(spk, script, 34) == 0;
}

/* ---- the hold ---- */

/* core/tree's crypto provider, here on the signer's own secp256k1 context:
 * gz_tree_build aggregates every key set of the tree with it (BIP 327
 * KeyAgg in the given order, then BIP 341's TapTweak), as the import's
 * provider does (core/tree/import/tree_import.c), without allocating. */
typedef struct { const secp256k1_context *secp; } sw_crypto_t;

static int sw_point_valid(void *ctx, const uint8_t pub[33])
{
    secp256k1_pubkey pk;
    return secp256k1_ec_pubkey_parse(((sw_crypto_t *)ctx)->secp, &pk, pub, 33);
}

static int sw_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    const secp256k1_context *c = ((sw_crypto_t *)ctx)->secp;
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(c, &pk, pub, 33) && secp256k1_xonly_pubkey_from_pubkey(c, &x, NULL, &pk) &&
           secp256k1_schnorrsig_verify(c, sig, msg, 32, &x);
}

static int sw_agg_tweak(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest,
                        const uint8_t *merkle, uint8_t internal[32], uint8_t output[32])
{
    const secp256k1_context *c = ((sw_crypto_t *)ctx)->secp;
    secp256k1_pubkey pks[GZ_TREE_MAX_MEMBERS + 1], tw;
    const secp256k1_pubkey *ptrs[GZ_TREE_MAX_MEMBERS + 1];
    secp256k1_xonly_pubkey agg, outx;
    uint8_t buf[64], tweak[32];
    size_t i;
    if (n_rest > GZ_TREE_MAX_MEMBERS || (n_rest && !rest)) return 0;
    if (!secp256k1_ec_pubkey_parse(c, &pks[0], first, 33)) return 0;
    for (i = 0; i < n_rest; i++)
        if (!secp256k1_ec_pubkey_parse(c, &pks[i + 1], rest[i], 33)) return 0;
    for (i = 0; i <= n_rest; i++) ptrs[i] = &pks[i];
    if (!secp256k1_musig_pubkey_agg(c, NULL, &agg, NULL, ptrs, n_rest + 1) ||
        !secp256k1_xonly_pubkey_serialize(c, internal, &agg))
        return 0;
    memcpy(buf, internal, 32);
    if (merkle) memcpy(buf + 32, merkle, 32);
    return secp256k1_tagged_sha256(c, tweak, (const unsigned char *)"TapTweak", 8, buf, merkle ? 64u : 32u) &&
           secp256k1_xonly_pubkey_tweak_add(c, &tw, &agg, tweak) &&
           secp256k1_xonly_pubkey_from_pubkey(c, &outx, NULL, &tw) && secp256k1_xonly_pubkey_serialize(c, output, &outx);
}

/* 1 if the program's copy `t` is exactly the signer's rebuild `own`: the
 * member and node counts, and every node's unsigned transaction. */
static int same_tree(const gz_tree_t *t, const gz_tree_t *own)
{
    uint32_t i;
    if (t->n_members != own->n_members || t->n_nodes != own->n_nodes) return 0;
    for (i = 0; i < own->n_nodes; i++)
        if (t->node[i].tx_len != own->node[i].tx_len ||
            memcmp(t->node[i].tx, own->node[i].tx, own->node[i].tx_len) != 0)
            return 0;
    return 1;
}

/* The tree's outputs and profile, from its bytes, into `h` (all zero). `t`
 * is the signer's own rebuild; the checks on its shape stay, so that nothing
 * here rests on the builder alone. */
static gz_sg_err_t read_tree(const gz_signer_t *sg, const sg_slot_t *s, const gz_tree_t *t, sg_held_t *h)
{
    static const gzt_tx zero_tx;
    gzt_tx tx = zero_tx;
    uint32_t i, j, k;
    int interim = 1;
    if (t->n_nodes == 0 || t->n_nodes > GZ_TREE_MAX_NODES) return GZ_SG_E_ARG;
    for (i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        if (nd->tx_len == 0 || nd->tx_len > GZ_TREE_MAX_TX || gzt_tx_parse(nd->tx, nd->tx_len, &tx) != GZT_OK ||
            tx.n_in != 1 || tx.in[0].witness_count != 0 || gzt_tx_txid(&tx, h->txid[i]) != GZT_OK)
            return GZ_SG_E_ARG;
        /* the root spends one outpoint; every other node exactly its parent's output */
        if (i == 0) {
            if (nd->parent != -1) return GZ_SG_E_ARG;
        } else if (nd->parent < 0 || (uint32_t)nd->parent >= i ||
                   memcmp(tx.in[0].prev_txid, h->txid[nd->parent], 32) != 0 || tx.in[0].prev_vout != nd->parent_vout) {
            return GZ_SG_E_ARG;
        }
        for (k = 0; k < tx.n_out; k++) {
            const gzt_txout *o = &tx.out[k];
            sg_sw_out_t *e;
            uint32_t child = 0, n_child = 0;
            if (h->n_out == SG_SW_MAX_OUT) return GZ_SG_E_ARG;
            e = &h->out[h->n_out++];
            e->node = (uint16_t)i;
            e->vout = (uint8_t)k;
            e->amount = o->value;
            e->kind = SG_SW_OTHER;
            for (j = i + 1; j < t->n_nodes; j++)
                if (t->node[j].parent == (int)i && t->node[j].parent_vout == k) {
                    child = j;
                    n_child++;
                }
            if (n_child > 1) return GZ_SG_E_ARG;   /* two tree transactions on one output */
            if (n_child == 1) {
                /* a tree input below the root: the host-only CLTV leaf, or the tree is not INTERIM */
                const gz_tree_node_t *c = &t->node[child];
                if (c->cltv != 0 && is_leaf(sg, s->factory_pub, SG_SW_CLTV, c->cltv, c->internal, o->script, o->script_len)) {
                    e->kind = SG_SW_CLTV;
                    e->lock = c->cltv;
                    memcpy(e->internal, c->internal, 32);
                } else {
                    interim = 0;
                }
            } else if (o->script_len == sizeof P2A && memcmp(o->script, P2A, sizeof P2A) == 0) {
                /* an anchor: no payout, and not the host's to sweep */
            } else if (nd->cltv != 0 &&
                       is_leaf(sg, s->factory_pub, SG_SW_CLTV, nd->cltv, nd->internal, o->script, o->script_len)) {
                e->kind = SG_SW_CLTV;   /* a leaf's channel: the leaf's own script */
                e->lock = nd->cltv;
                memcpy(e->internal, nd->internal, 32);
            } else if (nd->lstock_csv != 0 &&
                       is_leaf(sg, s->factory_pub, SG_SW_CSV, nd->lstock_csv, nd->internal, o->script, o->script_len)) {
                e->kind = SG_SW_CSV;    /* a leaf's spare liquidity */
                e->lock = nd->lstock_csv;
                memcpy(e->internal, nd->internal, 32);
            } else {
                interim = 0;            /* a payout: design 2, or anything else */
            }
        }
    }
    h->n_nodes = t->n_nodes;
    h->interim = interim;
    return GZ_SG_OK;
}

gz_sg_err_t gz_sg_sweep_hold(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_tree_build_in_t *terms,
                             const gz_tree_t *tree, uint32_t pin)
{
    sg_slot_t *s;
    sg_held_t *h = NULL;
    sw_crypto_t cc;
    gz_tree_crypto_t cr;
    gz_sg_err_t e;
    size_t i;
    if (!sg_live(sg) || !slot || !terms || !tree || !terms->host_key || !terms->member_keys || !terms->levels)
        return GZ_SG_E_ARG;
    if ((e = named_slot(sg, slot, &s)) != GZ_SG_OK) return e;
    if (pin != GZ_SG_SWEEP_NO_PIN && pin >= sg->cfg.sweep_index_cap) return GZ_SG_E_ARG;
    /* one tree per scope (C10) */
    if (held_of(sg, slot->scope)) return GZ_SG_E_SWEEP_TREE;
    for (i = 0; i < GZ_SG_SWEEP_MAX_TREES && !h; i++)
        if (!sg->held[i].used) h = &sg->held[i];
    if (!h) return GZ_SG_E_SLOT;
    /* 4. this slot's factory: participant 0 is the slot's own factory key */
    if (memcmp(terms->host_key, s->factory_pub, 33) != 0) return GZ_SG_E_SWEEP_TREE;
    /* 5. the complete tree, built here by core/tree's rules; 6. the program's copy is exactly it */
    cc.secp = sg->cfg.secp;
    cr.ctx = &cc;
    cr.point_valid = sw_point_valid;
    cr.verify = sw_verify;
    cr.agg_tweak = sw_agg_tweak;
    e = GZ_SG_E_SWEEP_TREE;
    if (gz_tree_build(terms, &cr, &sg->work) == GZ_TREE_B_OK && same_tree(tree, &sg->work))
        e = read_tree(sg, s, &sg->work, h);   /* an unused entry is all zero */
    memset(&sg->work, 0, sizeof sg->work);
    if (e != GZ_SG_OK) {
        gzw_wipe(h, sizeof *h);               /* a refusal makes it all zero again */
        return e;
    }
    h->slot = s->slot;
    h->pin = pin;
    h->used = 1;
    return GZ_SG_OK;
}

gz_sg_err_t gz_sg_sweep_pin(gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t *index)
{
    sg_slot_t *s;
    sg_held_t *h;
    gz_sg_err_t e;
    if (index) *index = GZ_SG_SWEEP_NO_PIN;
    if (!sg_live(sg) || !slot || !index) return GZ_SG_E_ARG;
    if ((e = named_slot(sg, slot, &s)) != GZ_SG_OK) return e;
    h = held_of(sg, slot->scope);
    if (!h) return GZ_SG_E_NOT_YET;
    *index = h->pin;
    return GZ_SG_OK;
}

/* ---- the sweep ---- */

static const sg_sw_out_t *output_of(const sg_held_t *h, const gz_sg_sweep_in_t *in)
{
    uint32_t i;
    for (i = 0; i < h->n_out; i++) {
        const sg_sw_out_t *e = &h->out[i];
        if (e->vout == in->vout && memcmp(h->txid[e->node], in->txid, 32) == 0) return e;
    }
    return NULL;
}

/* BIP 341's signature hash of input `i` spending `leaf` by its script path,
 * SIGHASH_DEFAULT (hash type 0, ext_flag 1, no annex): the key path's SigMsg
 * with spend_type 2, then tapleaf_hash, key_version 0 and codesep_pos
 * 0xffffffff (BIP 342). */
static int script_sighash(const gzt_tx *tx, const gzt_spent_output *spent, uint32_t i, const uint8_t leaf[32],
                          uint8_t out[32])
{
    static const uint8_t tail[5] = {0x00, 0xff, 0xff, 0xff, 0xff};
    uint8_t msg[GZT_SIGMSG_MAX], epoch = 0;
    size_t len = 0;
    gz_sign_sha256_t s;
    if (gzt_sigmsg(tx, spent, i, GZT_SIGHASH_DEFAULT, msg, &len) != GZT_OK || len != SW_SIGMSG_DEFAULT ||
        msg[SW_SPEND_TYPE_AT] != 0x00)
        return 0;
    msg[SW_SPEND_TYPE_AT] = 0x02;
    gz_sign_tagged_init(&s, "TapSighash");
    gz_sign_sha256_write(&s, &epoch, 1);
    gz_sign_sha256_write(&s, msg, len);
    gz_sign_sha256_write(&s, leaf, 32);
    gz_sign_sha256_write(&s, tail, sizeof tail);
    gz_sign_sha256_done(&s, out);
    return 1;
}

static uint64_t sweep_fee_at(uint64_t rate, uint64_t vsize) { return (rate * vsize + 999) / 1000; }

/* Checks 1 to 10 and the build; the signatures are the caller's. `leafh`
 * gets each input's leaf hash. */
static gz_sg_err_t build(gz_signer_t *sg, const sg_slot_t *s, const sg_held_t *h, const gz_sg_sweep_in_t *in,
                         size_t n, uint32_t locktime, uint32_t wallet_index, uint32_t reported_mark, uint64_t fee,
                         gzt_tx *tx, gzt_spent_output *spent, uint8_t (*leafh)[32])
{
    const sg_sw_out_t *e[GZ_SG_SWEEP_MAX_IN];
    uint64_t total = 0, vsize = 0, weight = 0;
    uint32_t max_cltv = 0;
    size_t i;
    /* 1. every input an output of the held tree */
    for (i = 0; i < n; i++)
        if (!(e[i] = output_of(h, &in[i]))) return GZ_SG_E_SWEEP_TREE;
    /* 2. the profile derived from the held tree's bytes */
    if (!h->interim) return GZ_SG_E_SWEEP_PROFILE;
    /* 3. the host-only CLTV leaf or the spare's CSV leaf, rebuilt here */
    for (i = 0; i < n; i++) {
        gzt_txin *ti = &tx->in[i];
        uint8_t script[SW_SCRIPT_MAX];
        size_t sl;
        int parity = 0;
        if (e[i]->kind != SG_SW_CLTV && e[i]->kind != SG_SW_CSV) return GZ_SG_E_SWEEP_LEAF;
        sl = leaf_of(e[i]->kind, e[i]->lock, s->factory_pub, script, leafh[i]);
        /* the hold matched this script against the tree's bytes: a failure here is ours */
        if (!tweaked(sg->cfg.secp, e[i]->internal, leafh[i], spent[i].script, &parity)) return GZ_SG_E_INTERNAL;
        spent[i].script_len = 34;
        spent[i].amount = e[i]->amount;   /* the tree's, never the caller's */
        memcpy(ti->prev_txid, in[i].txid, 32);
        ti->prev_vout = in[i].vout;
        ti->sequence = in[i].sequence;
        ti->witness_count = 3;
        ti->witness[0].len = 64;          /* the signature, 64 bytes: SIGHASH_DEFAULT (check 9) */
        ti->witness[1].len = (uint16_t)sl;
        memcpy(ti->witness[1].data, script, sl);
        ti->witness[2].len = 33;
        ti->witness[2].data[0] = (uint8_t)(0xc0 | parity);
        memcpy(ti->witness[2].data + 1, e[i]->internal, 32);
        total += e[i]->amount;
    }
    /* 5. sequences */
    for (i = 0; i < n; i++) {
        if (e[i]->kind == SG_SW_CSV) {
            if (in[i].sequence != e[i]->lock) return GZ_SG_E_SWEEP_SEQ;
        } else if (in[i].sequence == SW_SEQ_FINAL || !(in[i].sequence & SW_SEQ_NO_RELATIVE)) {
            return GZ_SG_E_SWEEP_SEQ;
        }
    }
    /* 6. the lock time: a height, the largest cltv of the CLTV inputs */
    for (i = 0; i < n; i++)
        if (e[i]->kind == SG_SW_CLTV && e[i]->lock > max_cltv) max_cltv = e[i]->lock;
    if (locktime >= SW_HEIGHT_LIMIT || locktime != max_cltv) return GZ_SG_E_SWEEP_LOCK;
    /* 8. the destination index: below the signer's own cap, below the reported
     * mark + 20 (D38), and the scope's pin */
    if (wallet_index >= sg->cfg.sweep_index_cap || (uint64_t)wallet_index >= (uint64_t)reported_mark + GZ_SG_SWEEP_GAP)
        return GZ_SG_E_SWEEP_DEST;
    if (h->pin != GZ_SG_SWEEP_NO_PIN && wallet_index != h->pin) return GZ_SG_E_SWEEP_DEST;
    /* 10. the fee: 5% of the value swept, the dust limit */
    if (fee > total || total - fee < GZ_SG_SWEEP_DUST) return GZ_SG_E_FEE;
    if (fee * 100u > total * GZ_SG_SWEEP_MAX_FEE_PCT) return GZ_SG_E_FEE;
    /* 7, 8. version 3; exactly one output (its script, 34 bytes, is set once derived) */
    tx->version = 3;
    tx->locktime = locktime;
    tx->n_in = (uint32_t)n;
    tx->n_out = 1;
    tx->out[0].value = total - fee;
    tx->out[0].script_len = 34;
    /* 10. the rate, on the size of the bytes built here with 64-byte signatures */
    if (gzt_tx_weight(tx, &weight, &vsize) != GZT_OK || vsize == 0) return GZ_SG_E_INTERNAL;
    if (fee > sweep_fee_at(sg->cfg.sweep_ceiling, vsize)) return GZ_SG_E_FEE;
    return GZ_SG_OK;
}

/* The receive script m/86'/coin'/0'/0/index, derived here from the seed: the
 * account key m/86'/coin'/0' by private derivation, then the receive key below
 * it by public derivation. The account's extended public key is public once
 * computed (a wallet hands it to watch-only software), so it is declassified
 * before the public steps, whose time may depend on it. */
static gz_sg_err_t destination(const gz_signer_t *sg, uint32_t index, uint8_t script[34])
{
    gzw_xprv m;
    gzw_xpub acct;
    gzw_bip86_output o;
    gzw_reason why = GZW_REASON_OK;
    int ok;
    gz_sg_err_t e = sg_master(sg, &m);
    if (e != GZ_SG_OK) return e;
    ok = gzw_bip86_account_xpub(sg->cfg.secp, &m, sg->cfg.network, 0, &acct, &why);
    gzw_wipe(&m, sizeof m);
    GZ_SG_DECLASSIFY(&ok, sizeof ok);
    if (ok != 1) return GZ_SG_E_INTERNAL;
    GZ_SG_DECLASSIFY(&acct, sizeof acct);
    if (gzw_bip86_output_from_xpub(sg->cfg.secp, &acct, sg->cfg.network, 0, 0, index, &o, &why) != 1)
        e = why == GZW_REASON_INVALID_CHILD ? GZ_SG_E_SWEEP_DEST : GZ_SG_E_INTERNAL;
    else
        memcpy(script, o.script_pubkey, 34);
    return e;
}

/* The checks and the unsigned build shared by host_sweep and its preview: the
 * slot, checks 4 and 1, build (checks 1 to 10) and the destination. */
static gz_sg_err_t sweep_unsigned(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_sweep_in_t *inputs, size_t n,
                                  uint32_t locktime, uint32_t wallet_index, uint32_t reported_mark, uint64_t fee,
                                  gzt_tx *tx, gzt_spent_output *spent, uint8_t (*leafh)[32], sg_slot_t **s,
                                  sg_held_t **h)
{
    gz_sg_err_t e;
    size_t i, j;
    if (!sg_live(sg) || !slot || !inputs) return GZ_SG_E_ARG;
    if ((e = named_slot(sg, slot, s)) != GZ_SG_OK) return e;
    /* 4. one to 32 inputs, no outpoint twice */
    if (n == 0 || n > GZ_SG_SWEEP_MAX_IN) return GZ_SG_E_ARG;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (inputs[i].vout == inputs[j].vout && memcmp(inputs[i].txid, inputs[j].txid, 32) == 0)
                return GZ_SG_E_ARG;
    /* 1. a tree held for the scope, the signer's own rebuild: until one is, not yet (D3) */
    *h = held_of(sg, slot->scope);
    if (!*h) return GZ_SG_E_NOT_YET;
    memset(spent, 0, GZ_SG_SWEEP_MAX_IN * sizeof *spent);
    e = build(sg, *s, *h, inputs, n, locktime, wallet_index, reported_mark, fee, tx, spent, leafh);
    if (e == GZ_SG_OK) e = destination(sg, wallet_index, tx->out[0].script);
    return e;
}

gz_sg_err_t gz_sg_host_sweep_preview(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_sweep_in_t *inputs,
                                     size_t n, uint32_t locktime, uint32_t wallet_index, uint32_t reported_mark,
                                     uint64_t fee, uint8_t txid[32], uint64_t *vsize)
{
    static const gzt_tx zero_tx;
    gzt_tx tx = zero_tx;
    gzt_spent_output spent[GZ_SG_SWEEP_MAX_IN];
    uint8_t leafh[GZ_SG_SWEEP_MAX_IN][32];
    uint64_t weight = 0;
    sg_slot_t *s;
    sg_held_t *h;
    gz_sg_err_t e;
    if (txid) memset(txid, 0, 32);
    if (vsize) *vsize = 0;
    if (!txid || !vsize) return GZ_SG_E_ARG;
    e = sweep_unsigned(sg, slot, inputs, n, locktime, wallet_index, reported_mark, fee, &tx, spent, leafh, &s, &h);
    /* no signature: the txid does not cover the witness, and the size counts 64-byte signatures */
    if (e == GZ_SG_OK && (gzt_tx_txid(&tx, txid) != GZT_OK || gzt_tx_weight(&tx, &weight, vsize) != GZT_OK))
        e = GZ_SG_E_INTERNAL;
    if (e != GZ_SG_OK) {
        memset(txid, 0, 32);
        *vsize = 0;
    }
    (void)s;
    (void)h;
    return e;
}

gz_sg_err_t gz_sg_host_sweep(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_sweep_in_t *inputs, size_t n,
                             uint32_t locktime, uint32_t wallet_index, uint32_t reported_mark, uint64_t fee,
                             uint8_t *out, size_t cap, size_t *len)
{
    static const gzt_tx zero_tx;
    gzt_tx tx = zero_tx;
    gzt_spent_output spent[GZ_SG_SWEEP_MAX_IN];
    uint8_t leafh[GZ_SG_SWEEP_MAX_IN][32], pub[33], xonly[32], msg[32], sig[64];
    secp256k1_keypair kp;
    sg_slot_t *s;
    sg_held_t *h;
    gz_sg_err_t e;
    size_t i, written = 0;
    if (out) memset(out, 0, cap);
    if (len) *len = 0;
    if (!out || !len) return GZ_SG_E_ARG;
    e = sweep_unsigned(sg, slot, inputs, n, locktime, wallet_index, reported_mark, fee, &tx, spent, leafh, &s, &h);
    if (e != GZ_SG_OK) return e;

    /* 9. BIP 340 by the slot's own factory key over each input's script-path
     * sighash, SIGHASH_DEFAULT; each signature verified before it is kept */
    memset(&kp, 0, sizeof kp);
    e = sg_host_factory(sg, &s->slot, &kp, pub, xonly);
    if (e == GZ_SG_OK && memcmp(pub, s->factory_pub, 33) != 0) e = GZ_SG_E_INTERNAL;
    for (i = 0; i < n && e == GZ_SG_OK; i++) {
        if (!script_sighash(&tx, spent, (uint32_t)i, leafh[i], msg)) e = GZ_SG_E_INTERNAL;
        if (e == GZ_SG_OK) e = sg_sign32(sg, &kp, xonly, msg, sig);
        if (e == GZ_SG_OK) memcpy(tx.in[i].witness[0].data, sig, 64);
    }
    gzw_wipe(&kp, sizeof kp);
    if (e == GZ_SG_OK && gzt_tx_serialize(&tx, GZT_SER_WITNESS, out, cap, &written) != GZT_OK) e = GZ_SG_E_ARG;
    if (e != GZ_SG_OK) {
        memset(out, 0, cap);
        return e;
    }
    /* the first signature for the scope pins its index (check 8) */
    if (h->pin == GZ_SG_SWEEP_NO_PIN) h->pin = wallet_index;
    *len = written;
    return GZ_SG_OK;
}

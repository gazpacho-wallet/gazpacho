/* TEST ONLY (sweep_test_hook.h): never shipped. */
#include "../internal.h"
#include "sweep_test_hook.h"

#include <stdlib.h>
#include <string.h>

#ifndef GZ_SWEEP_TEST_HOOK
#error "sweep_test_hook.c is built only into the test library gazpacho_signer_sweep_test_hook"
#endif

static int seed_fn(void *c, uint8_t out[64])
{
    memcpy(out, ((const gzst_sweep_signer_t *)c)->seed, 64);
    return 1;
}

static void fill_fn(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    gzst_sweep_signer_t *t = c;
    size_t i;
    (void)purpose;
    for (i = 0; i < len; i++) {   /* xorshift64*: a test generator, never a wallet's */
        t->rnd ^= t->rnd >> 12;
        t->rnd ^= t->rnd << 25;
        t->rnd ^= t->rnd >> 27;
        out[i] = (uint8_t)((t->rnd * 2685821657736338717ull) >> 56);
    }
}

gzs_err_t gzst_sweep_signer_init_words(gzst_sweep_signer_t *sg, const secp256k1_context *ctx, const char *phrase,
                                       gzw_network net, const gzs_policy_t *pol, uint32_t index_cap)
{
    gz_sg_config_t c;
    if (!sg || !ctx || !phrase || !pol || pol->max_feerate == 0 || pol->max_fee == 0 || net == GZW_NET_MAINNET)
        return GZS_E_ARG;
    memset(sg, 0, sizeof *sg);
    if (gzw_phrase_to_seed(phrase, NULL, sg->seed) != 1) {
        gzw_wipe(sg, sizeof *sg);
        return GZS_E_KEY;
    }
    sg->rnd = 0x9e3779b97f4a7c15ull;
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = GZ_SG_ROLE_MEMBER;
    c.network = net;
    c.max_feerate = 1000;
    c.msweep_ceiling = pol->max_feerate;
    c.msweep_fee_max = pol->max_fee;
    c.sweep_index_cap = index_cap;
    c.seed.seed = seed_fn;
    c.seed.ctx = sg;
    c.random.fill = fill_fn;
    c.random.ctx = sg;
    sg->sg = malloc(gz_signer_size());
    if (!sg->sg || gz_signer_init(sg->sg, gz_signer_size(), &c) != GZ_SG_OK) {
        free(sg->sg);
        gzw_wipe(sg, sizeof *sg);
        return GZS_E_ARG;
    }
    return GZS_OK;
}

gzs_err_t gzst_words_receive(const secp256k1_context *ctx, const char *phrase, gzw_network net, uint32_t index,
                             uint8_t spk[34])
{
    gzw_bip86_output o;
    gzw_xprv master;
    gzw_reason r = GZW_REASON_OK;
    uint8_t seed[64];
    gzs_err_t e = GZS_OK;
    if (!ctx || !phrase || !spk || index >= GZW_HARDENED || net == GZW_NET_MAINNET) return GZS_E_ARG;
    if (gzw_phrase_to_seed(phrase, NULL, seed) != 1) return GZS_E_KEY;
    if (gzw_bip32_master(ctx, seed, sizeof seed, &master, &r) != 1 ||
        gzw_bip86_output_from_master(ctx, &master, net, 0, 0, index, &o, &r) != 1)
        e = GZS_E_KEY;
    else
        memcpy(spk, o.script_pubkey, 34);
    gzw_wipe(seed, sizeof seed);
    gzw_wipe(&master, sizeof master);
    return e;
}

void gzst_sweep_signer_wipe(gzst_sweep_signer_t *sg)
{
    if (!sg) return;
    if (sg->sg) {
        gz_signer_wipe(sg->sg);
        free(sg->sg);
    }
    gzw_wipe(sg, sizeof *sg);
}

gzs_err_t gzst_sweep_signer_delayed(const gzst_sweep_signer_t *sg, uint8_t delayed[33])
{
    uint8_t sk[32];
    gzs_err_t e = GZS_OK;
    if (!sg || !sg_live(sg->sg) || !delayed) return GZS_E_ARG;
    if (sg_ch_secret(sg->sg, GZST_SWEEP_C, 0, sk) != GZ_SG_OK || sg_ch_point_of(sg->sg, sk, delayed) != GZ_SG_OK)
        e = GZS_E_KEY;
    gzw_wipe(sk, sizeof sk);
    return e;
}

gzs_err_t gzst_sweep_signer_own_done(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, const gz_ch_state_t *st)
{
    uint8_t base[33];
    sg_ch_t *c;
    gzs_err_t e;
    if (!sg || !sg_live(sg->sg) || !st || handle == 0 || handle > GZ_SG_CH_MAX || n == GZ_SG_CH_NONE) return GZS_E_ARG;
    e = gzst_sweep_signer_delayed(sg, base);
    if (e != GZS_OK) return e;
    if (memcmp(base, st->member.delayed, 33) != 0) return GZS_E_KEY;
    c = &sg->sg->chans[handle - 1];
    if (c->used && c->own_done != GZ_SG_CH_NONE && n < c->own_done) return GZS_E_ARG;   /* the number never goes back */
    if (!c->used) {
        memset(c, 0, sizeof *c);
        c->used = 1;
        c->c = GZST_SWEEP_C;
        c->other_n = GZ_SG_CH_NONE;
    }
    memcpy(c->funding_txid, st->funding_txid, 32);
    c->funding_vout = st->funding_vout;
    c->amount = st->funding_amount;
    c->own_done = n;
    c->own_st = *st;
    return GZS_OK;
}

gzs_err_t gzst_sweep_signer_payout_pin(gzst_sweep_signer_t *sg, uint32_t index)
{
    gz_sg_slot_t slot;
    sg_slot_t *s;
    uint8_t cp[33], fp[33];
    if (!sg || !sg_live(sg->sg) || index >= sg->sg->cfg.sweep_index_cap) return GZS_E_ARG;
    memset(&slot, 0, sizeof slot);
    memset(slot.scope, 0x5c, sizeof slot.scope);
    slot.scope[0] = (uint8_t)index;
    slot.scope[1] = (uint8_t)(index >> 8);
    slot.epoch = sg->sg->cfg.epoch;
    slot.key_index = 2u * index;
    s = sg_find(sg->sg, slot.scope);
    if (!s && gz_sg_slot_add(sg->sg, &slot, cp, fp) != GZ_SG_OK) return GZS_E_ARG;
    s = sg_find(sg->sg, slot.scope);
    if (!s) return GZS_E_ARG;
    s->have_pin = 1;
    s->pin_index = index;
    return GZS_OK;
}

gzs_err_t gzst_sweep_signer_freeze(gzst_sweep_signer_t *sg)
{
    if (!sg || !sg_live(sg->sg)) return GZS_E_ARG;
    sg->sg->cfg.frozen = 1;
    return GZS_OK;
}

uint32_t gzst_sweep_signer_mark(const gzst_sweep_signer_t *sg)
{
    return sg ? gzst_sg_recv_mark(sg->sg) : 0;
}

gzs_err_t gzst_sweep_sign_test_only(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, gzt_tx *tx,
                                    uint32_t wallet_index, gzs_why_t *why)
{
    gz_sg_ch_sweep_t out;
    uint8_t *raw;
    size_t len = 0;
    uint32_t j;
    int w = GZS_WHY_NONE;
    gz_sg_err_t e;
    if (why) *why = GZS_WHY_NONE;
    if (!sg || !sg_live(sg->sg) || !tx) return GZS_E_ARG;
    raw = malloc(GZT_MAX_TX_BYTES);
    if (!raw) return GZS_E_ARG;
    /* the request carries the unsigned bytes: what the txid commits to */
    if (gzt_tx_serialize(tx, GZT_SER_NO_WITNESS, raw, GZT_MAX_TX_BYTES, &len) != GZT_OK) {
        /* a transaction that does not serialise is a shape the purpose refuses (no input, no output) */
        free(raw);
        if (why) *why = GZS_WHY_SHAPE;
        return GZS_E_REFUSED;
    }
    e = gzst_sg_ch_sweep(sg->sg, handle, n, raw, len, wallet_index, &out, &w);
    free(raw);
    if (why) *why = (gzs_why_t)w;
    if (e != GZ_SG_OK) {
        if (w != GZS_WHY_NONE) return GZS_E_REFUSED;
        return e == GZ_SG_E_INTERNAL ? GZS_E_KEY : GZS_E_ARG;
    }
    /* the witness the construction put there (gzs_build): signature, leaf, control block */
    for (j = 0; j < tx->n_in && j < out.n; j++)
        if (gzs_attach(tx, j, out.sig[j]) != GZS_OK) return GZS_E_ARG;
    return GZS_OK;
}

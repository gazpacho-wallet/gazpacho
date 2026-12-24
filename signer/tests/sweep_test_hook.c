/* TEST ONLY (sweep_test_hook.h): never shipped. */
#include "sweep_test_hook.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

#ifndef GZ_SWEEP_TEST_HOOK
#error "sweep_test_hook.c is built only into the test library gazpacho_signer_sweep_test_hook"
#endif

gzs_err_t gzst_sweep_signer_init(gzst_sweep_signer_t *sg, const secp256k1_context *ctx, const uint8_t *seed,
                                 size_t seed_len, gzw_network net, const gzs_policy_t *pol, uint32_t index_cap)
{
    gzw_reason r = GZW_REASON_OK;
    if (!sg || !ctx || !seed || !pol || pol->max_feerate == 0 || pol->max_fee == 0 || net == GZW_NET_MAINNET)
        return GZS_E_ARG;
    memset(sg, 0, sizeof *sg);
    if (gzw_bip32_master(ctx, seed, seed_len, &sg->master, &r) != 1) {
        gzw_wipe(sg, sizeof *sg);
        return GZS_E_KEY;
    }
    sg->ctx = ctx;
    sg->net = net;
    sg->pol = *pol;
    sg->index_cap = index_cap ? index_cap : GZST_SWEEP_INDEX_CAP;
    return GZS_OK;
}

gzs_err_t gzst_sweep_signer_init_words(gzst_sweep_signer_t *sg, const secp256k1_context *ctx, const char *phrase,
                                       gzw_network net, const gzs_policy_t *pol, uint32_t index_cap)
{
    uint8_t seed[64];
    gzs_err_t e;
    if (!phrase) return GZS_E_ARG;
    if (gzw_phrase_to_seed(phrase, NULL, seed) != 1) return GZS_E_KEY;
    e = gzst_sweep_signer_init(sg, ctx, seed, sizeof seed, net, pol, index_cap);
    gzw_wipe(seed, sizeof seed);
    return e;
}

gzs_err_t gzst_words_receive(const secp256k1_context *ctx, const char *phrase, gzw_network net, uint32_t index,
                             uint8_t spk[34])
{
    gzst_sweep_signer_t sg;
    gzs_policy_t pol;
    gzs_err_t e;
    pol.max_feerate = 1;
    pol.max_fee = 1;
    e = gzst_sweep_signer_init_words(&sg, ctx, phrase, net, &pol, 0);
    if (e == GZS_OK) e = gzst_sweep_signer_dest(&sg, index, spk);
    gzst_sweep_signer_wipe(&sg);
    return e;
}

void gzst_sweep_signer_wipe(gzst_sweep_signer_t *sg)
{
    if (sg) gzw_wipe(sg, sizeof *sg);
}

static gzst_sweep_ch_t *find(gzst_sweep_signer_t *sg, uint32_t handle)
{
    uint32_t k;
    for (k = 0; k < GZST_SWEEP_CHANNELS; k++)
        if (sg->ch[k].used && sg->ch[k].handle == handle) return &sg->ch[k];
    return NULL;
}

gzs_err_t gzst_sweep_signer_own_done(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, const gz_ch_state_t *st,
                                     const uint8_t delayed_secret[32])
{
    secp256k1_pubkey bp;
    uint8_t base[33];
    size_t blen = 33;
    gzst_sweep_ch_t *c;
    uint32_t k;
    if (!sg || !sg->ctx || !st || !delayed_secret) return GZS_E_ARG;
    if (!secp256k1_ec_pubkey_create(sg->ctx, &bp, delayed_secret) ||
        !secp256k1_ec_pubkey_serialize(sg->ctx, base, &blen, &bp, SECP256K1_EC_COMPRESSED) ||
        memcmp(base, st->member.delayed, 33) != 0)
        return GZS_E_KEY;
    c = find(sg, handle);
    for (k = 0; !c && k < GZST_SWEEP_CHANNELS; k++)
        if (!sg->ch[k].used) c = &sg->ch[k];
    if (!c) return GZS_E_ARG;
    if (c->used && n < c->n) return GZS_E_ARG;   /* the signer's own number never goes back */
    if (!c->used) memset(c, 0, sizeof *c);
    c->used = 1;
    c->handle = handle;
    c->n = n;
    c->st = *st;
    memcpy(c->delayed_secret, delayed_secret, 32);
    return GZS_OK;
}

gzs_err_t gzst_sweep_signer_dest(const gzst_sweep_signer_t *sg, uint32_t index, uint8_t spk[34])
{
    gzw_bip86_output o;
    gzw_reason r = GZW_REASON_OK;
    if (!sg || !sg->ctx || !spk || index >= GZW_HARDENED) return GZS_E_ARG;
    if (gzw_bip86_output_from_master(sg->ctx, &sg->master, sg->net, 0, 0, index, &o, &r) != 1) return GZS_E_KEY;
    memcpy(spk, o.script_pubkey, 34);
    return GZS_OK;
}

static gzs_err_t refuse(gzs_why_t *why, gzs_why_t w)
{
    if (why) *why = w;
    return GZS_E_REFUSED;
}

gzs_err_t gzst_sweep_sign_test_only(gzst_sweep_signer_t *sg, uint32_t handle, uint64_t n, gzt_tx *tx,
                                    uint32_t wallet_index, uint32_t reported_mark, gzs_why_t *why)
{
    gzs_item_t matched[GZ_XSW_MAX_ITEMS];
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey x;
    uint8_t buf[66], tweak[32], sk[32], sh[32], sig[64], delayed_x[32], dest[34];
    uint32_t j;
    gzst_sweep_ch_t *c;
    gzs_err_t e;
    if (why) *why = GZS_WHY_NONE;
    if (!sg || !sg->ctx || !tx) return GZS_E_ARG;
    /* the channel state is the signer's own record of its completed commitment n */
    c = find(sg, handle);
    if (!c || c->n != n) return refuse(why, GZS_WHY_CHANNEL);                                /* RULE:SWP_OWN_RECORD */
    /* the destination: bounded by the signer, derived by the signer */
    if (wallet_index >= sg->index_cap || (uint64_t)wallet_index >= (uint64_t)reported_mark + GZST_SWEEP_GAP ||
        (c->pinned && c->pin != wallet_index))
        return refuse(why, GZS_WHY_INDEX);                                                    /* RULE:SWP_INDEX_BOUNDED */
    e = gzst_sweep_signer_dest(sg, wallet_index, dest);
    if (e != GZS_OK) return e;
    e = gzs_check(sg->ctx, &c->st, tx, dest, &sg->pol, matched, why);
    if (e != GZS_OK) return e;
    memcpy(buf, c->st.pcp_member, 33);
    memcpy(buf + 33, c->st.member.delayed, 33);
    gz_ch_sha256(buf, 66, tweak);
    memcpy(sk, c->delayed_secret, 32);
    if (!secp256k1_ec_seckey_tweak_add(sg->ctx, sk, tweak) || !secp256k1_keypair_create(sg->ctx, &kp, sk) ||
        !secp256k1_keypair_xonly_pub(sg->ctx, &x, NULL, &kp) || !secp256k1_xonly_pubkey_serialize(sg->ctx, delayed_x, &x)) {
        memset(sk, 0, sizeof sk);
        memset(&kp, 0, sizeof kp);
        return GZS_E_KEY;
    }
    memset(sk, 0, sizeof sk);
    for (j = 0; j < tx->n_in; j++) {
        spent[j].amount = matched[j].core.value;
        spent[j].script_len = 34;
        memcpy(spent[j].script, matched[j].spk, 34);
    }
    for (j = 0; j < tx->n_in; j++) {
        /* the leaf is the delay leaf of this very key (bytes 1..32 of it) */
        if (matched[j].leaf.len < 33 || memcmp(matched[j].leaf.b + 1, delayed_x, 32) != 0 ||
            gzs_sighash(tx, spent, j, matched[j].leaf_hash, sh) != GZS_OK ||
            !secp256k1_schnorrsig_sign32(sg->ctx, sig, sh, &kp, NULL) ||
            !secp256k1_schnorrsig_verify(sg->ctx, sig, sh, 32, &x)) {
            memset(&kp, 0, sizeof kp);
            return GZS_E_KEY;
        }
        /* the witness the construction put there: signature, leaf, control block */
        tx->in[j].witness_count = 3;
        tx->in[j].witness[1].len = matched[j].leaf.len;
        memcpy(tx->in[j].witness[1].data, matched[j].leaf.b, matched[j].leaf.len);
        tx->in[j].witness[2].len = matched[j].control_len;
        memcpy(tx->in[j].witness[2].data, matched[j].control, matched[j].control_len);
        if (gzs_attach(tx, j, sig) != GZS_OK) {
            memset(&kp, 0, sizeof kp);
            return GZS_E_ARG;
        }
    }
    memset(&kp, 0, sizeof kp);
    c->pinned = 1;                                                                            /* RULE:SWP_PIN_FIRST */
    c->pin = wallet_index;
    return GZS_OK;
}

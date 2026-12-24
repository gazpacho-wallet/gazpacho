/* TEST ONLY (sweep_test_hook.h): never shipped. */
#include "sweep_test_hook.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

#ifndef GZ_SWEEP_TEST_HOOK
#error "sweep_test_hook.c is built only into the test library gazpacho_signer_sweep_test_hook"
#endif

gzs_err_t gzst_sweep_sign_test_only(const secp256k1_context *ctx, const gz_ch_state_t *st,
                                    const uint8_t delayed_secret[32], gzt_tx *tx, const uint8_t (*dest)[34],
                                    uint32_t n_dest, uint64_t max_feerate, gzs_why_t *why)
{
    gzs_item_t matched[GZ_XSW_MAX_ITEMS];
    gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    secp256k1_pubkey bp;
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey x;
    uint8_t base[33], buf[66], tweak[32], sk[32], sh[32], sig[64], delayed_x[32];
    size_t blen = 33;
    uint32_t j;
    gzs_err_t e;
    if (why) *why = GZS_WHY_NONE;
    if (!ctx || !st || !delayed_secret || !tx) return GZS_E_ARG;
    e = gzs_check(ctx, st, tx, dest, n_dest, max_feerate, matched, why);
    if (e != GZS_OK) return e;
    /* the secret is the member's delayed basepoint's */
    if (!secp256k1_ec_pubkey_create(ctx, &bp, delayed_secret) ||
        !secp256k1_ec_pubkey_serialize(ctx, base, &blen, &bp, SECP256K1_EC_COMPRESSED) ||
        memcmp(base, st->member.delayed, 33) != 0)
        return GZS_E_KEY;
    memcpy(buf, st->pcp_member, 33);
    memcpy(buf + 33, base, 33);
    gz_ch_sha256(buf, 66, tweak);
    memcpy(sk, delayed_secret, 32);
    if (!secp256k1_ec_seckey_tweak_add(ctx, sk, tweak) || !secp256k1_keypair_create(ctx, &kp, sk) ||
        !secp256k1_keypair_xonly_pub(ctx, &x, NULL, &kp) || !secp256k1_xonly_pubkey_serialize(ctx, delayed_x, &x)) {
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
            !secp256k1_schnorrsig_sign32(ctx, sig, sh, &kp, NULL) ||
            !secp256k1_schnorrsig_verify(ctx, sig, sh, 32, &x)) {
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
    return GZS_OK;
}

/* The member's own commitment the sweep tests spend (tests/exit/test_sweep_build.c,
 * tests/regtest/sweep_regtest.c): member 1 of T1-4 with the test keys of
 * terms.md 11, W_host 144, a balance b and, with payments, two in flight:
 *   A  20,000 sat the host offered member 1, whose preimage member 1 holds
 *      (0x42 x 32): on member 1's commitment, an HTLC-success;
 *   B  15,000 sat member 1 offered, expiring at X: an HTLC-timeout.
 * THE KEYS ARE TEST KEYS; never use them for coins. */
#ifndef GZ_TESTS_SWEEP_FIXTURE_H
#define GZ_TESTS_SWEEP_FIXTURE_H

#include "../tree/tree_test.h"
#include "gazpacho/channel.h"
#include "gazpacho/wallet_keys.h"

#define SWF_W 144u
#define SWF_A 20000u
#define SWF_B 15000u
#define SWF_PRE 0x42

static inline void swf_state(gz_ch_state_t *st, const uint8_t funding_txid[32], uint64_t funding_amount,
                             uint64_t payout_reserve, uint64_t balance, uint64_t rate, uint32_t expiry_b)
{
    memset(st, 0, sizeof *st);
    memcpy(st->funding_txid, funding_txid, 32);
    st->funding_vout = 0;
    st->funding_amount = funding_amount;
    st->payout_reserve = payout_reserve;
    st->W = SWF_W;
    st->W_host = SWF_W;
    test_pub("host revocation basepoint", st->host.revocation);
    test_pub("host delayed basepoint", st->host.delayed);
    test_pub("host htlc basepoint", st->host.htlc);
    test_pub("host anchor basepoint", st->host.anchor);
    test_pub("host payment basepoint", st->host.payment);
    test_pub("member 1 revocation basepoint", st->member.revocation);
    test_pub("member 1 delayed basepoint", st->member.delayed);
    test_pub("member 1 htlc basepoint", st->member.htlc);
    test_pub("member 1 anchor basepoint", st->member.anchor);
    test_pub("member 1 receive K", st->member_K);
    test_pub("host per-commitment point 0", st->pcp_host);
    test_pub("member 1 per-commitment point 0", st->pcp_member);
    st->member_balance = balance;
    st->commit_feerate = rate;
    st->penalty_rate = GZ_CH_PROTECT_RATE;
    if (expiry_b) {
        uint8_t pre[32];
        st->n_htlcs = 2;
        st->htlcs[0].amount = SWF_A;
        st->htlcs[0].cltv_expiry = expiry_b + 1000u;   /* member 1 claims it with the preimage: no expiry reached */
        st->htlcs[0].offered_by_host = 1;
        memset(pre, SWF_PRE, 32);
        gz_ch_sha256(pre, 32, st->htlcs[0].payment_hash);
        st->htlcs[1].amount = SWF_B;
        st->htlcs[1].cltv_expiry = expiry_b;
        st->htlcs[1].offered_by_host = 0;
        memset(pre, 0x43, 32);                         /* the payee's; never revealed */
        gz_ch_sha256(pre, 32, st->htlcs[1].payment_hash);
    }
}

/* The member's own wallet: the BIP 39 test phrase below (a published test vector; never for coins), on
 * regtest. Its receive chain m/86'/1'/0'/0/n is where the sweeps pay: ONE index per channel, taken from the
 * receive mark (exit.md 3.4 "One allocator"; register row 89; fix round 1 of #410, M2). */
#define SWF_PHRASE "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about"

static inline int swf_seed(uint8_t seed[64])
{
    return gzw_phrase_to_seed(SWF_PHRASE, NULL, seed) == 1;
}

/* The receive script at index n, derived from the words alone (what a restored wallet derives). */
static inline int swf_dest(uint32_t n, uint8_t spk[34])
{
    uint8_t seed[64];
    gzw_xprv m;
    gzw_bip86_output o;
    gzw_reason r = GZW_REASON_OK;
    int ok = swf_seed(seed) && gzw_bip32_master(test_ctx(), seed, 64, &m, &r) == 1 &&
             gzw_bip86_output_from_master(test_ctx(), &m, GZW_NET_REGTEST, 0, 0, n, &o, &r) == 1;
    if (ok) memcpy(spk, o.script_pubkey, 34);
    gzw_wipe(seed, sizeof seed);
    gzw_wipe(&m, sizeof m);
    return ok;
}

#endif

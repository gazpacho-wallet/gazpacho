/* Signer purpose 0x0612 is OFF in the shipped signer (signer/chan_sweep.c;
 * D-sweeps-1: the owner has not allowed it). This test links the shipped
 * library gazpacho_signer, not its sources: the entry gz_sg_ch_sweep refuses
 * the very request the operation would sign (test_signer_msweep's honest
 * sweep: the member's own to_local of its own completed commitment 0, to
 * receive index 0 of its own wallet, 14 sat of fee) with GZ_SG_E_KIND,
 * gives no signature, and refuses every other request the same way.
 * ctest signer_msweep_off_guard reads the library's symbols for the rest:
 * the operation is not in it.
 *
 * THE KEYS ARE TEST KEYS. Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/signer.h"
#include "gazpacho/signer_channel.h"
#include "gazpacho/wallet_keys.h"
#include "gazpacho/wallet_sweep.h"
#include "standin_hold.h"
#include "check.h"
#include "ch_world.h"

#include <secp256k1.h>
#include <string.h>

#define BAL 600000u

static secp256k1_context *ctx;
static chw_t W;

static int all_zero(const void *p, size_t n)
{
    const uint8_t *b = p;
    size_t i;
    for (i = 0; i < n; i++)
        if (b[i]) return 0;
    return 1;
}

int main(void)
{
    static gz_ch_commit_t own;
    static gzs_item_t it[GZ_XSW_MAX_ITEMS];
    static gzt_tx tx;
    static gzt_spent_output spent[GZ_XSW_MAX_ITEMS];
    static uint8_t sh[GZ_XSW_MAX_ITEMS][32], raw[GZT_MAX_TX_BYTES];
    gz_ch_state_t st;
    gz_sg_ch_signed_t s;
    gz_sg_ch_sweep_t out;
    gzw_xprv master;
    gzw_bip86_output o;
    gzw_reason r = GZW_REASON_OK;
    uint8_t hsec[32], vn[66], sig[64], txid[32];
    uint32_t n_it = 0;
    size_t len = 0;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!chw_init(&W, ctx)) {
        printf("world init failed\n");
        return 2;
    }
    /* the member's own commitment 0, completed by the real operations of both shipped signers */
    chw_state(&W, &st, BAL);
    CHECK(gz_sg_ch_point(W.member.sg, W.member.h, 0, st.pcp_member) == GZ_SG_OK);
    CHECK(gz_sg_ch_host_secret(W.host.sg, hsec, st.pcp_host) == GZ_SG_OK);
    CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 0, vn) == GZ_SG_OK);
    CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_sg_ch_vnonce(W.member.sg, W.member.h, 0, vn) == GZ_SG_OK);
    gz_sg_test_balance(W.host.sg, UINT64_MAX, 1);
    CHECK(gz_sg_ch_sign_other(W.host.sg, W.host.h, &st, 0, NULL, 0, vn, &s) == GZ_SG_OK);
    CHECK(gz_sg_ch_complete(W.member.sg, W.member.h, &st, 0, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
    CHECK(chw_spends(&W, &st, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING));
    /* the sweep of its to_local to its own receive index 0 */
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &own) == GZ_CH_OK);
    CHECK(gzs_items(ctx, &st, &own, NULL, 0, it, GZ_XSW_MAX_ITEMS, &n_it) == GZS_OK && n_it == 1);
    CHECK(gzw_bip32_master(ctx, W.member.seed.seed, 64, &master, &r) == 1);
    CHECK(gzw_bip86_output_from_master(ctx, &master, GZW_NET_REGTEST, 0, 0, 0, &o, &r) == 1);
    gzw_wipe(&master, sizeof master);
    CHECK(gzs_build(it, n_it, 1, o.script_pubkey, 14, &tx, spent, sh) == GZS_OK && tx.out[0].value == BAL - 14);
    CHECK(gzt_tx_serialize(&tx, GZT_SER_NO_WITNESS, raw, sizeof raw, &len) == GZT_OK);
    /* REFUSED: the purpose is not allowed. Kills sg-msweep-off, sg-msweep-off-zeroes. */
    memset(&out, 0xee, sizeof out);
    CHECK(gz_sg_ch_sweep(W.member.sg, W.member.h, 0, raw, len, 0, &out) == GZ_SG_E_KIND);
    CHECK(all_zero(&out, sizeof out));
    /* ... and so is anything else: another number, channel or index, no bytes, no signer */
    CHECK(gz_sg_ch_sweep(W.member.sg, W.member.h, 1, raw, len, 0, &out) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_sweep(W.member.sg, W.member.h + 1u, 0, raw, len, 0, &out) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_sweep(W.member.sg, W.member.h, 0, raw, len, 19, &out) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_sweep(W.member.sg, W.member.h, 0, NULL, 0, 0, &out) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_sweep(W.host.sg, W.host.h, 0, raw, len, 0, &out) == GZ_SG_E_KIND);
    CHECK(gz_sg_ch_sweep(NULL, 0, 0, raw, len, 0, NULL) == GZ_SG_E_KIND);
    CHECK(all_zero(&out, sizeof out));
    /* the channel goes on as before: the refusal changed nothing the signer holds of it */
    {
        gz_ch_state_t st1 = st;
        CHECK(gz_sg_ch_point(W.member.sg, W.member.h, 1, st1.pcp_member) == GZ_SG_OK);
        CHECK(gz_sg_ch_host_secret(W.host.sg, hsec, st1.pcp_host) == GZ_SG_OK);
        CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 1, vn) == GZ_SG_OK);
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st1, 1, NULL, 0, vn, &s) == GZ_SG_OK);
    }
    chw_free(&W);
    secp256k1_context_destroy(ctx);
    return check_done();
}

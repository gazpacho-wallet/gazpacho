/* The diagnostic trace's sealing (spec/diagnostics.md 9.2, 9.3): vectors
 * DG-V1 and DG-V2, computed independently (X25519, HKDF-SHA256, HChaCha20 and
 * ChaCha20-Poly1305 written out in Python from the RFCs, not this library),
 * and DG-T4: a segment opens with the right MSK only; another MSK, chain,
 * vault_id, a changed header or a moved frame fails; the writer's own state
 * (dpk, the header, KT) cannot open an earlier segment. */
#include "sc_test.h"

#include <sodium.h>
#include <stdlib.h>
#include <string.h>

static uint8_t MSK[32], VID[16], SEG[16], RUN[16];

static gz_sc_vault_t *vault(const uint8_t msk[32], const uint8_t vid[16], const uint8_t chain[32])
{
    gz_sc_vault_t *v = NULL;
    CHECK_ERR(gz_sc_vault_new(chain, vid, msk, SEED64, &v), GZ_SC_OK);
    return v;
}

static void vectors(void)
{
    gz_sc_vault_t *v = vault(MSK, VID, SIGNET);
    uint8_t *dsk = gz_sc_salloc(32), dpk[32];
    CHECK_ERR(gz_sc_diag_keypair(v, dsk, dpk), GZ_SC_OK);
    /* DG-V1 */
    CHECK(eq_hex("dsk", dsk, 32, "b8b534b8e29c23134be1f88ec797ace1dd9c846d78175114ba7f2ac640367171"));
    CHECK(eq_hex("dpk", dpk, 32, "fa6657850cf7728af7779381966d1eb5a97a85ad4976ddc2798ed4a3f9dc9239"));
    /* DG-V2: header (untagged) and one frame */
    r_queue("dg e", "dg hdr", "dg frame", NULL);
    uint8_t hdr[GZ_SC_DIAG_HEADER_LEN];
    gz_sc_framekey_t *kt = NULL;
    CHECK_ERR(gz_sc_diag_segment_new(SIGNET, VID, dpk, SEG, 7, RUN, 1, hdr, &kt), GZ_SC_OK);
    CHECK(eq_hex("header", hdr, sizeof hdr,
                 "475a44494147543101f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e973988108000000"
                 "f43eb363e653ec2db52cba7a5513318f9ea30a6f1d898f57deaeb9141ecbc57800000000000000"
                 "07a7515eb9baee92be70a750a28ce9fba900017644e1cfb37aae61ae4a580b60ec4d4bb32defe22a"
                 "7e5de935340f3f5ff8a43a23b945159c516d8010c275774bea85f35795c588c49b1a3aa36d2c0bc8"
                 "387ee816ba6b582c9a9934"));
    uint8_t pl[1024], fr[1024 + GZ_SC_FRAME_OVERHEAD], h[32];
    memset(pl, ' ', sizeof pl);
    memcpy(pl, "{\"v\":1}\n", 8);
    size_t fl = 0;
    CHECK_ERR(gz_sc_frame_seal(kt, 171, 2, 0, 1, pl, sizeof pl, fr, sizeof fr, &fl), GZ_SC_OK);
    CHECK(fl == 1085);
    crypto_hash_sha256(h, fr, fl);
    CHECK(eq_hex("frame sha256", h, 32, "542bd63967b049bc8ae280afb20cd4148e3749b8a2dff377311fe5022af15598"));
    CHECK(r_left() == 0);
    r_os();
    /* The reader opens it and gets the same frame back. */
    gz_sc_framekey_t *kr = NULL;
    gz_sc_diag_segment_t info;
    CHECK_ERR(gz_sc_diag_segment_open(hdr, sizeof hdr, SIGNET, VID, dsk, &info, &kr), GZ_SC_OK);
    CHECK(info.number == 7 && info.schema == 1 && memcmp(info.segment_id, SEG, 16) == 0 &&
          memcmp(info.run, RUN, 16) == 0);
    uint8_t back[1024];
    gz_sc_frame_t f;
    CHECK_ERR(gz_sc_frame_open(kr, fr, fl, 171, &f, back, sizeof back), GZ_SC_OK);
    CHECK(f.kind == 2 && f.sequence == 1 && f.payload_len == 1024 && memcmp(back, pl, 1024) == 0);
    /* A moved frame (another offset) fails. */
    CHECK_ERR(gz_sc_frame_open(kr, fr, fl, 172, &f, back, sizeof back), GZ_SC_INVALID);
    gz_sc_framekey_free(kr);
    gz_sc_framekey_free(kt);
    gz_sc_sfree(dsk);
    gz_sc_vault_free(v);
}

static void refusals(void)
{
    gz_sc_vault_t *v = vault(MSK, VID, SIGNET);
    uint8_t other_msk[32], other_chain[32], other_vid[16];
    tv("dg other msk", other_msk, 32);
    tv("dg other chain", other_chain, 32);
    tv("dg other vault", other_vid, 16);
    gz_sc_vault_t *w = vault(other_msk, VID, SIGNET);
    uint8_t *dsk = gz_sc_salloc(32), *dsk2 = gz_sc_salloc(32), dpk[32], dpk2[32];
    CHECK_ERR(gz_sc_diag_keypair(v, dsk, dpk), GZ_SC_OK);
    CHECK_ERR(gz_sc_diag_keypair(w, dsk2, dpk2), GZ_SC_OK);
    CHECK(memcmp(dpk, dpk2, 32) != 0);
    /* Another vault_id, another chain: other keys. */
    gz_sc_vault_t *x = vault(MSK, other_vid, SIGNET), *y = vault(MSK, VID, other_chain);
    uint8_t *d3 = gz_sc_salloc(32), p3[32], *d4 = gz_sc_salloc(32), p4[32];
    CHECK_ERR(gz_sc_diag_keypair(x, d3, p3), GZ_SC_OK);
    CHECK_ERR(gz_sc_diag_keypair(y, d4, p4), GZ_SC_OK);
    CHECK(memcmp(dpk, p3, 32) != 0 && memcmp(dpk, p4, 32) != 0);

    uint8_t hdr[GZ_SC_DIAG_HEADER_LEN];
    gz_sc_framekey_t *kt = NULL, *k = NULL;
    CHECK_ERR(gz_sc_diag_segment_new(SIGNET, VID, dpk, SEG, 1, RUN, 1, hdr, &kt), GZ_SC_OK);
    CHECK_ERR(gz_sc_diag_segment_open(hdr, sizeof hdr, SIGNET, VID, dsk2, NULL, &k), GZ_SC_NOT_THIS_WALLET);
    CHECK(k == NULL);
    CHECK_ERR(gz_sc_diag_segment_open(hdr, sizeof hdr, other_chain, VID, dsk, NULL, &k), GZ_SC_OTHER_NETWORK);
    CHECK_ERR(gz_sc_diag_segment_open(hdr, sizeof hdr, SIGNET, other_vid, dsk, NULL, &k), GZ_SC_NOT_THIS_WALLET);
    CHECK_ERR(gz_sc_diag_segment_open(hdr, sizeof hdr - 1, SIGNET, VID, dsk, NULL, &k), GZ_SC_NOT_THIS_FORMAT);
    /* Every byte of the header is bound: a change anywhere fails. */
    for (size_t i = 0; i < sizeof hdr; i++) {
        uint8_t c[GZ_SC_DIAG_HEADER_LEN];
        memcpy(c, hdr, sizeof c);
        c[i] ^= 0x01;
        gz_sc_err_t e = gz_sc_diag_segment_open(c, sizeof c, SIGNET, VID, dsk, NULL, &k);
        CHECK(e != GZ_SC_OK);
        if (e == GZ_SC_OK)
            gz_sc_framekey_free(k);
    }
    /* A frame sealed under one segment does not open under another. */
    uint8_t hdr2[GZ_SC_DIAG_HEADER_LEN], seg2[16];
    tv("dg segment 2", seg2, 16);
    gz_sc_framekey_t *kt2 = NULL;
    CHECK_ERR(gz_sc_diag_segment_new(SIGNET, VID, dpk, seg2, 2, RUN, 1, hdr2, &kt2), GZ_SC_OK);
    uint8_t pl[16], fr[16 + GZ_SC_FRAME_OVERHEAD];
    memcpy(pl, "0123456789abcdef", sizeof pl); /* 16 bytes, no NUL: newer compilers refuse the string form */
    size_t fl = 0;
    CHECK_ERR(gz_sc_frame_seal(kt, 171, 2, 0, 1, pl, sizeof pl, fr, sizeof fr, &fl), GZ_SC_OK);
    CHECK_ERR(gz_sc_frame_open(kt2, fr, fl, 171, NULL, NULL, 0), GZ_SC_INVALID);
    /* Two segments to the same dpk have different E (fresh e each time). */
    CHECK(memcmp(hdr + 99, hdr2 + 99, 32) != 0);
    /* The writer holds only dpk: it cannot open the first segment's header
     * with what it has (dpk is not dsk). */
    CHECK_ERR(gz_sc_diag_segment_open(hdr, sizeof hdr, SIGNET, VID, dpk, NULL, &k), GZ_SC_NOT_THIS_WALLET);
    /* A random-source failure makes no segment. */
    r_fail_after(1);
    gz_sc_framekey_t *kf = NULL;
    CHECK_ERR(gz_sc_diag_segment_new(SIGNET, VID, dpk, SEG, 3, RUN, 1, hdr2, &kf), GZ_SC_RANDOM_FAILED);
    CHECK(kf == NULL);
    r_fail_after(0);
    r_os();
    /* A low-order point as dpk is refused (shared secret all zero). */
    uint8_t zero[32] = {0};
    CHECK_ERR(gz_sc_diag_segment_new(SIGNET, VID, zero, SEG, 3, RUN, 1, hdr2, &kf), GZ_SC_ARG);
    CHECK(kf == NULL);
    gz_sc_framekey_free(kt);
    gz_sc_framekey_free(kt2);
    gz_sc_sfree(dsk); gz_sc_sfree(dsk2); gz_sc_sfree(d3); gz_sc_sfree(d4);
    gz_sc_vault_free(v); gz_sc_vault_free(w); gz_sc_vault_free(x); gz_sc_vault_free(y);
}

int main(void)
{
    sc_test_init();
    tv("dg msk", MSK, 32);
    tv("dg vault", VID, 16);
    tv("dg segment", SEG, 16);
    tv("dg run", RUN, 16);
    vectors();
    refusals();
    return sc_test_done("storage_diag");
}

/* The diagnostic trace's sealing (spec/diagnostics.md 9.2, 9.3).
 *
 * dsk = derive(MSK, "diagnostics key", chain || vault_id), dpk = X25519(dsk, 9).
 * Per segment the writer draws e from the storage random source, E =
 * X25519(e, 9), ss = X25519(e, dpk) (refused if all zero), and
 * (KT, KTN) = keys(ss || E || dpk, "diagnostics segment", chain || segment_id).
 * The reader computes ss = X25519(dsk, E). Confidentiality only: anyone who
 * knows dpk can make a segment that opens (9.2), so the reader validates
 * every entry (9.7). Frames use the journal's framing (gz_sc_frame_seal, kind
 * 2, incarnation 0) under the segment's key, file_id = segment_id. */
#include "sc_internal.h"

#include <sodium.h>
#include <string.h>

#define DG_MAGIC "GZDIAGT1"
#define DG_AD_LEN 131

gz_sc_err_t gz_sc_diag_keypair(const gz_sc_vault_t *v, uint8_t *dsk, uint8_t dpk[32])
{
    if (!v || !dsk || !dpk)
        return GZ_SC_ARG;
    uint8_t ctx[48];
    memcpy(ctx, v->chain, 32);
    memcpy(ctx + 32, v->vault_id, 16);
    sodium_mprotect_readonly(v->msk);
    gz_sc_err_t e = sc_derive(v->msk, 32, "diagnostics key", ctx, sizeof ctx, dsk);
    sodium_mprotect_noaccess(v->msk);
    if (e != GZ_SC_OK)
        return e;
    if (crypto_scalarmult_base(dpk, dsk) != 0) {
        sodium_memzero(dsk, 32);
        return GZ_SC_DAMAGED;
    }
    return GZ_SC_OK;
}

static gz_sc_err_t seg_key(const uint8_t ss[32], const uint8_t E[32], const uint8_t dpk[32],
                           const uint8_t chain[32], const uint8_t segment_id[16], gz_sc_framekey_t **kt)
{
    uint8_t *ikm = sodium_malloc(96);
    if (!ikm)
        return GZ_SC_NOMEM;
    memcpy(ikm, ss, 32);
    memcpy(ikm + 32, E, 32);
    memcpy(ikm + 64, dpk, 32);
    gz_sc_err_t e = gz_sc_framekey_derive(ikm, 96, "diagnostics segment", chain, segment_id, kt);
    sodium_free(ikm); /* wipes */
    return e;
}

gz_sc_err_t gz_sc_diag_segment_new(const uint8_t chain[32], const uint8_t vault_id[16], const uint8_t dpk[32],
                                   const uint8_t segment_id[16], uint64_t number, const uint8_t run[16],
                                   uint16_t schema, uint8_t hdr[GZ_SC_DIAG_HEADER_LEN], gz_sc_framekey_t **kt)
{
    if (!chain || !vault_id || !dpk || !segment_id || !run || !hdr || !kt)
        return GZ_SC_ARG;
    *kt = NULL;
    uint8_t *sec = sodium_malloc(64); /* e, ss */
    if (!sec)
        return GZ_SC_NOMEM;
    uint8_t *e = sec, *ss = sec + 32, E[32];
    gz_sc_err_t err = gz_sc_random(e, 32);
    if (err == GZ_SC_OK && crypto_scalarmult_base(E, e) != 0)
        err = GZ_SC_DAMAGED;
    if (err == GZ_SC_OK && crypto_scalarmult(ss, e, dpk) != 0)
        err = GZ_SC_ARG; /* a low-order dpk: the shared secret would be all zero */
    if (err == GZ_SC_OK) {
        GZ_SC_SECRET("segment_secret", e, 32);
        GZ_SC_SECRET("segment_secret", ss, 32);
    }
    uint8_t h[GZ_SC_DIAG_HEADER_LEN];
    memcpy(h, DG_MAGIC, 8);
    h[8] = 1;
    memcpy(h + 9, chain, 32);
    memcpy(h + 41, vault_id, 16);
    memcpy(h + 57, segment_id, 16);
    sc_put64(h + 73, number);
    memcpy(h + 81, run, 16);
    h[97] = (uint8_t)(schema >> 8);
    h[98] = (uint8_t)schema;
    memcpy(h + 99, E, 32);
    gz_sc_framekey_t *k = NULL;
    if (err == GZ_SC_OK)
        err = seg_key(ss, E, dpk, chain, segment_id, &k);
    sodium_free(sec); /* wipes e and ss at once (9.2) */
    if (err != GZ_SC_OK)
        return err;
    err = sc_seal(&k->kp, NULL, 0, h, DG_AD_LEN, h + DG_AD_LEN);
    if (err != GZ_SC_OK) {
        gz_sc_framekey_free(k);
        return err;
    }
    memcpy(hdr, h, sizeof h);
    *kt = k;
    return GZ_SC_OK;
}

gz_sc_err_t gz_sc_diag_segment_open(const uint8_t *hdr, size_t len, const uint8_t chain[32],
                                    const uint8_t vault_id[16], const uint8_t *dsk,
                                    gz_sc_diag_segment_t *info, gz_sc_framekey_t **kt)
{
    if (!hdr || !chain || !vault_id || !dsk || !kt)
        return GZ_SC_ARG;
    *kt = NULL;
    if (len < GZ_SC_DIAG_HEADER_LEN || memcmp(hdr, DG_MAGIC, 8) != 0 || hdr[8] != 1)
        return GZ_SC_NOT_THIS_FORMAT;
    if (memcmp(hdr + 9, chain, 32) != 0)
        return GZ_SC_OTHER_NETWORK;
    if (memcmp(hdr + 41, vault_id, 16) != 0)
        return GZ_SC_NOT_THIS_WALLET;
    uint8_t dpk[32];
    uint8_t *ss = sodium_malloc(32);
    if (!ss)
        return GZ_SC_NOMEM;
    gz_sc_err_t err = GZ_SC_OK;
    if (crypto_scalarmult_base(dpk, dsk) != 0 || crypto_scalarmult(ss, dsk, hdr + 99) != 0)
        err = GZ_SC_DAMAGED;
    else
        GZ_SC_SECRET("segment_secret", ss, 32);
    gz_sc_framekey_t *k = NULL;
    if (err == GZ_SC_OK)
        err = seg_key(ss, hdr + 99, dpk, chain, hdr + 57, &k);
    sodium_free(ss);
    if (err != GZ_SC_OK)
        return err;
    uint8_t empty[1];
    if (sc_unseal(&k->kp, hdr + DG_AD_LEN, 40, hdr, DG_AD_LEN, empty) != 0) {
        gz_sc_framekey_free(k);
        return GZ_SC_NOT_THIS_WALLET; /* sealed to another key, or changed */
    }
    if (info) {
        memcpy(info->segment_id, hdr + 57, 16);
        info->number = sc_get64(hdr + 73);
        memcpy(info->run, hdr + 81, 16);
        info->schema = (uint16_t)((hdr[97] << 8) | hdr[98]);
    }
    *kt = k;
    return GZ_SC_OK;
}

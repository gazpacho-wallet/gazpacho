/* The watch-and-exit bundle watch.gzw (storage-encryption.md 8.7; vectors
 * E12, E13): a clear 65-byte header and the contents sealed under KWB with
 * the header as associated data, so a changed counter, id or network does
 * not open. The contents are spec/exit.md's (core/exit/exit_bundle.h). */
#include "gz_storage_files.h"
#include "sc_internal.h"

#include <string.h>

#define B_MAGIC "GZWATCH1"

static void header(const uint8_t chain[32], const uint8_t bundle_id[16], uint64_t counter,
                   uint8_t h[GZ_SC_BUNDLE_HDR])
{
    memcpy(h, B_MAGIC, 8);
    h[8] = 1;
    memcpy(h + 9, chain, 32);
    memcpy(h + 41, bundle_id, 16);
    sc_put64(h + 57, counter);
}

static gz_sc_err_t kwb(const uint8_t kb[32], const uint8_t chain[32], const uint8_t bundle_id[16], sc_keypair_t *kp)
{
    uint8_t ctx[48];
    memcpy(ctx, chain, 32);
    memcpy(ctx + 32, bundle_id, 16);
    return sc_keys(kb, 32, "watch bundle", ctx, sizeof ctx, kp);
}

gz_sc_err_t gz_sc_bundle_seal(const uint8_t kb[32], const uint8_t chain[32], const uint8_t bundle_id[16],
                              uint64_t counter, const uint8_t *contents, size_t len, uint8_t *out, size_t cap,
                              size_t *out_len)
{
    sc_keypair_t kp;
    gz_sc_err_t e;
    if (!kb || !chain || !bundle_id || (!contents && len) || !out || !out_len) return GZ_SC_ARG;
    if (len > SIZE_MAX - GZ_SC_BUNDLE_OVERHEAD || cap < GZ_SC_BUNDLE_OVERHEAD + len) return GZ_SC_BUFFER;
    header(chain, bundle_id, counter, out);
    if ((e = kwb(kb, chain, bundle_id, &kp)) != GZ_SC_OK) return e;
    e = sc_seal(&kp, contents, len, out, GZ_SC_BUNDLE_HDR, out + GZ_SC_BUNDLE_HDR);
    sc_keys_free(&kp);
    if (e != GZ_SC_OK) return e;
    *out_len = GZ_SC_BUNDLE_OVERHEAD + len;
    return GZ_SC_OK;
}

gz_sc_err_t gz_sc_bundle_open(const uint8_t kb[32], const uint8_t chain[32], const uint8_t *data, size_t len,
                              uint8_t bundle_id[16], uint64_t *counter, uint8_t *contents, size_t cap,
                              size_t *contents_len)
{
    sc_keypair_t kp;
    gz_sc_err_t e;
    int r;
    if (!kb || !chain || !data || !bundle_id || !counter || !contents_len) return GZ_SC_ARG;
    if (len < GZ_SC_BUNDLE_OVERHEAD || memcmp(data, B_MAGIC, 8) != 0 || data[8] != 1) return GZ_SC_NOT_THIS_FORMAT;
    if (memcmp(data + 9, chain, 32) != 0) return GZ_SC_OTHER_NETWORK;
    if (!contents || cap < len - GZ_SC_BUNDLE_OVERHEAD) return GZ_SC_BUFFER;
    if ((e = kwb(kb, chain, data + 41, &kp)) != GZ_SC_OK) return e;
    r = sc_unseal(&kp, data + GZ_SC_BUNDLE_HDR, len - GZ_SC_BUNDLE_HDR, data, GZ_SC_BUNDLE_HDR, contents);
    sc_keys_free(&kp);
    if (r != 0) return GZ_SC_DAMAGED;
    memcpy(bundle_id, data + 41, 16);
    *counter = sc_get64(data + 57);
    *contents_len = len - GZ_SC_BUNDLE_OVERHEAD;
    return GZ_SC_OK;
}

/* SPDX-License-Identifier: MIT */
/* The round signer: see rsigner.h. */
#include <stdlib.h>
#include <string.h>
#include <openssl/crypto.h>

#include "gzp.h"
#include "rsigner.h"

#define RS_KIND_READY 22u   /* messages.md 6.4 */

static void rs_random(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx;
    (void)purpose;
    gzp_os_random(out, len);
}

static void rs_wipe(gzp_rsigner_t *r)
{
    if (r->on) gz_signer_wipe(r->sg);
    if (r->sg) OPENSSL_cleanse(r->sg, gz_signer_size());
    r->on = 0;
}

/* The signer for the key port's epoch and freeze now: made at the first use, made again when either changed
 * (a restore). 1, or 0. */
static int rs_signer(gzp_rsigner_t *r)
{
    gz_sg_config_t cfg;
    gz_sg_err_t e;
    if (!r->keys || !r->secp) return 0;
    if (r->on && r->epoch == r->keys->epoch && r->frozen == r->keys->frozen) return 1;
    rs_wipe(r);
    if (!r->sg && !(r->sg = malloc(gz_signer_size()))) abort();
    memset(&cfg, 0, sizeof cfg);
    cfg.secp = r->secp;
    cfg.role = r->host ? GZ_SG_ROLE_HOST : GZ_SG_ROLE_MEMBER;
    cfg.network = r->keys->wnet;
    cfg.epoch = r->keys->epoch;
    cfg.frozen = r->keys->frozen;
    cfg.seed.seed = r->keys->src.seed;
    cfg.seed.ctx = r->keys->src.ctx;
    cfg.random.fill = rs_random;
    cfg.max_feerate = GZ_SG_SWEEP_CEILING_DEFAULT;   /* the round signer funds nothing; the signer's own bound */
    if ((e = gz_signer_init(r->sg, gz_signer_size(), &cfg)) != GZ_SG_OK) {
        gzp_log("round-signer-refused err=%d", (int)e);
        return 0;
    }
    r->on = 1;
    r->epoch = r->keys->epoch;
    r->frozen = r->keys->frozen;
    return 1;
}

void gzp_rsigner_start(gzp_rsigner_t *r, const secp256k1_context *secp, gzp_keys_t *keys, int host)
{
    gz_signer_t *sg;
    rs_wipe(r);   /* an incarnation that ended early: its signer wiped all the same */
    sg = r->sg;
    memset(r, 0, sizeof *r);
    r->sg = sg;
    r->secp = secp;
    r->keys = keys;
    r->host = host != 0;
}

int gzp_rsigner_ready(gzp_rsigner_t *r, uint32_t epoch, uint32_t key_index, const uint8_t scope[32],
                      const uint8_t *records, size_t len, uint8_t sig[64])
{
    gz_sg_slot_t s;
    gz_sg_err_t e;
    uint8_t cpub[33];
    memset(sig, 0, 64);
    if (r->host || !rs_signer(r)) return 0;
    e = gz_sg_sign_envelope(r->sg, GZ_SG_KEY_CONTRIBUTION, scope, RS_KIND_READY, records, len, sig);
    if (e == GZ_SG_E_SLOT) {
        /* the lobby's first ready in this signer: its slot, the node's pair (key_index is i, the contribution
         * index; the factory key at i + 1) */
        memset(&s, 0, sizeof s);
        memcpy(s.scope, scope, 32);
        s.epoch = epoch;
        s.key_index = key_index;
        e = gz_sg_slot_add(r->sg, &s, cpub, NULL);
        if (e != GZ_SG_OK) {
            gzp_log("round-signer-ready-refused step=slot err=%d epoch=%08x key_index=%u", (int)e, (unsigned)epoch,
                    (unsigned)key_index);
            return 0;
        }
        e = gz_sg_sign_envelope(r->sg, GZ_SG_KEY_CONTRIBUTION, scope, RS_KIND_READY, records, len, sig);
    }
    if (e != GZ_SG_OK) {
        gzp_log("round-signer-ready-refused step=sign err=%d", (int)e);
        return 0;
    }
    gzp_log("round-signer-ready-signed scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
    return 1;
}

void gzp_rsigner_drop(gzp_rsigner_t *r, const uint8_t scope[32])
{
    if (!r->on) return;
    gz_sg_slot_drop(r->sg, scope);
    gzp_log("round-signer-drop scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
}

void gzp_rsigner_end(gzp_rsigner_t *r)
{
    rs_wipe(r);
}

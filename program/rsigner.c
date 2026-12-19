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
    memset(r->slots, 0, sizeof r->slots);   /* the signer's slots went with it */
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
    cfg.clock = r->clock;                            /* C5's tip ceiling (5.11): without it, refused on signet */
    if ((e = gz_signer_init(r->sg, gz_signer_size(), &cfg)) != GZ_SG_OK) {
        gzp_log("round-signer-refused err=%d", (int)e);
        return 0;
    }
    r->on = 1;
    r->gen++;                                        /* handles of the signer made before are refused from now */
    r->epoch = r->keys->epoch;
    r->frozen = r->keys->frozen;
    return 1;
}

/* The signer's slot of `scope`, the node's pair at (epoch, key_index) (key_index is i, the contribution
 * index; the factory key at i + 1): the one held, or registered now. NULL: no signer, the scope held under
 * another pair (never two pairs for one lobby), or the signer refused it (logged with `what`). */
static gzp_rsigner_slot_t *rs_slot(gzp_rsigner_t *r, uint32_t epoch, uint32_t key_index, const uint8_t scope[32],
                                   const char *what)
{
    gzp_rsigner_slot_t *free_slot = NULL;
    gz_sg_err_t e;
    size_t i;
    if (!rs_signer(r)) return NULL;
    for (i = 0; i < GZ_SG_MAX_SLOTS; i++) {
        gzp_rsigner_slot_t *s = &r->slots[i];
        if (!s->used) {
            if (!free_slot) free_slot = s;
            continue;
        }
        if (memcmp(s->slot.scope, scope, 32)) continue;
        if (s->slot.epoch == epoch && s->slot.key_index == key_index) return s;
        gzp_log("round-signer-refused what=%s step=slot-pair", what);
        return NULL;
    }
    if (!free_slot) {
        gzp_log("round-signer-refused what=%s step=slot-room", what);
        return NULL;
    }
    memset(free_slot, 0, sizeof *free_slot);
    memcpy(free_slot->slot.scope, scope, 32);
    free_slot->slot.epoch = epoch;
    free_slot->slot.key_index = key_index;
    e = gz_sg_slot_add(r->sg, &free_slot->slot, free_slot->contribution, free_slot->factory);
    if (e != GZ_SG_OK) {
        gzp_log("round-signer-refused what=%s step=slot err=%d epoch=%08x key_index=%u", what, (int)e, (unsigned)epoch,
                (unsigned)key_index);
        memset(free_slot, 0, sizeof *free_slot);
        return NULL;
    }
    free_slot->used = 1;
    return free_slot;
}

void gzp_rsigner_start(gzp_rsigner_t *r, const secp256k1_context *secp, gzp_keys_t *keys, int host,
                       const gz_clock_port_t *clock)
{
    gz_signer_t *sg;
    rs_wipe(r);   /* an incarnation that ended early: its signer wiped all the same */
    sg = r->sg;
    memset(r, 0, sizeof *r);
    r->sg = sg;
    r->secp = secp;
    r->keys = keys;
    r->host = host != 0;
    if (clock) r->clock = *clock;
}

int gzp_rsigner_ready(gzp_rsigner_t *r, uint32_t epoch, uint32_t key_index, const uint8_t scope[32],
                      const uint8_t *records, size_t len, uint8_t sig[64])
{
    gz_sg_err_t e;
    memset(sig, 0, 64);
    if (r->host || !rs_slot(r, epoch, key_index, scope, "ready")) return 0;
    e = gz_sg_sign_envelope(r->sg, GZ_SG_KEY_CONTRIBUTION, scope, RS_KIND_READY, records, len, sig);
    if (e != GZ_SG_OK) {
        gzp_log("round-signer-ready-refused step=sign err=%d", (int)e);
        return 0;
    }
    gzp_log("round-signer-ready-signed scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
    return 1;
}

/* ---- the node's round signer (node.h) ---- */

static int rs_pubs(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], uint8_t contribution[33],
                   uint8_t *factory)
{
    gzp_rsigner_t *r = ctx;
    gzp_rsigner_slot_t *s;
    memset(contribution, 0, 33);
    if (factory) memset(factory, 0, 33);
    if ((host != 0) != r->host || !(s = rs_slot(r, epoch, index, scope, "pubs"))) return 0;
    memcpy(contribution, s->contribution, 33);
    if (factory) memcpy(factory, s->factory, 33);
    return 1;
}

static int rs_sign_msg(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], uint16_t kind,
                       const uint8_t *records, size_t len, uint8_t sig[64])
{
    gzp_rsigner_t *r = ctx;
    gz_sg_err_t e;
    memset(sig, 0, 64);
    if ((host != 0) != r->host || !rs_slot(r, epoch, index, scope, "sign")) return 0;
    e = gz_sg_sign_envelope(r->sg, r->host ? GZ_SG_KEY_HOST : GZ_SG_KEY_CONTRIBUTION, scope, kind, records, len, sig);
    if (e != GZ_SG_OK) {
        gzp_log("round-signer-refused what=sign kind=%u err=%d", (unsigned)kind, (int)e);
        return 0;
    }
    return 1;
}

uint32_t gzp_rsigner_handle(const gzp_rsigner_t *r, gz_sg_round_t h)
{
    if (!r->on || h == 0 || h > 0xffffffu) return 0;
    return (r->gen & 0xffu) << 24 | h;
}

int gzp_rsigner_round_of(const gzp_rsigner_t *r, uint32_t handle, gz_sg_round_t *h)
{
    *h = 0;
    if (!r->on || (handle >> 24) != (r->gen & 0xffu) || !(handle & 0xffffffu)) return 0;   /* a signer made before */
    *h = handle & 0xffffffu;
    return 1;
}

static int rs_open(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32],
                   const gz_node_round_open_t *in, uint32_t *handle)
{
    gzp_rsigner_t *r = ctx;
    gzp_rsigner_slot_t *s;
    gz_sg_round_in_t ri;
    gz_sg_round_t h = 0;
    gz_sg_err_t e;
    *handle = 0;
    if ((host != 0) != r->host || !(s = rs_slot(r, epoch, index, scope, "open"))) return 0;
    memset(&ri, 0, sizeof ri);
    ri.propose = in->propose; ri.propose_len = in->propose_len;
    ri.outer = in->outer; ri.outer_len = in->outer_len; ri.outer_sig = in->outer_sig;
    ri.current = in->current; ri.current_len = in->current_len; ri.current_sig = in->current_sig;
    ri.def = (const gz_sign_def_t *)in->def;
    ri.round_id = in->round_id;
    ri.host_random = in->host_random;
    ri.tip = in->tip;
    ri.cond = (const gz_tree_conditions_t *)in->cond;
    ri.payout_index = in->payout_index;
    e = gz_sg_round_open(r->sg, &s->slot, &ri, &h);
    if (e != GZ_SG_OK || !h) {
        gzp_log("round-signer-open-refused err=%d scope=%02x%02x%02x%02x", (int)e, scope[0], scope[1], scope[2], scope[3]);
        return 0;
    }
    if (!(*handle = gzp_rsigner_handle(r, h))) {      /* past 24 bits: no handle to give, the round closed */
        gz_sg_round_close(r->sg, h);
        gzp_log("round-signer-open-refused err=handle scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
        return 0;
    }
    gzp_log("round-signer-open scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
    return 1;
}

static int rs_nonce(void *ctx, uint32_t handle, uint16_t item, uint8_t pubnonce[66], uint8_t attest[64])
{
    gzp_rsigner_t *r = ctx;
    gz_sg_round_t h;
    gz_sg_err_t e = gzp_rsigner_round_of(r, handle, &h) ? gz_sg_nonce(r->sg, h, item, pubnonce, attest) : GZ_SG_E_ROUND;
    if (e == GZ_SG_OK) return 1;
    memset(pubnonce, 0, 66);
    memset(attest, 0, 64);
    gzp_log("round-signer-refused what=nonce item=%u err=%d", (unsigned)item, (int)e);
    return 0;
}

static int rs_partial(void *ctx, uint32_t handle, uint16_t item, const uint8_t (*nonces)[66], uint8_t n, uint8_t psig[32])
{
    gzp_rsigner_t *r = ctx;
    gz_sg_round_t h;
    gz_sg_err_t e = gzp_rsigner_round_of(r, handle, &h) ? gz_sg_partial(r->sg, h, item, nonces, n, psig) : GZ_SG_E_ROUND;
    if (e == GZ_SG_OK) return 1;
    memset(psig, 0, 32);
    gzp_log("round-signer-refused what=partial item=%u err=%d", (unsigned)item, (int)e);
    return 0;
}

static int rs_final(void *ctx, uint32_t handle, uint16_t item, const uint8_t sig[64])
{
    gzp_rsigner_t *r = ctx;
    gz_sg_round_t h;
    gz_sg_err_t e = gzp_rsigner_round_of(r, handle, &h) ? gz_sg_round_final(r->sg, h, item, sig) : GZ_SG_E_ROUND;
    if (e == GZ_SG_OK) return 1;
    gzp_log("round-signer-refused what=final item=%u err=%d", (unsigned)item, (int)e);
    return 0;
}

static void rs_close(void *ctx, uint32_t handle)
{
    gzp_rsigner_t *r = ctx;
    gz_sg_round_t h;
    if (gzp_rsigner_round_of(r, handle, &h)) gz_sg_round_close(r->sg, h);   /* never a round of a newer signer */
}

void gzp_rsigner_port(gzp_rsigner_t *r, gz_node_round_signer_t *out)
{
    memset(out, 0, sizeof *out);
    out->pubs = rs_pubs;
    out->sign_msg = rs_sign_msg;
    out->open = rs_open;
    out->nonce = rs_nonce;
    out->partial = rs_partial;
    out->final = rs_final;
    out->close = rs_close;
    out->ctx = r;
}

void gzp_rsigner_drop(gzp_rsigner_t *r, const uint8_t scope[32])
{
    size_t i;
    if (!r->on) return;
    gz_sg_slot_drop(r->sg, scope);
    for (i = 0; i < GZ_SG_MAX_SLOTS; i++)
        if (r->slots[i].used && !memcmp(r->slots[i].slot.scope, scope, 32)) memset(&r->slots[i], 0, sizeof r->slots[i]);
    gzp_log("round-signer-drop scope=%02x%02x%02x%02x", scope[0], scope[1], scope[2], scope[3]);
}

void gzp_rsigner_end(gzp_rsigner_t *r)
{
    rs_wipe(r);
}

/* SPDX-License-Identifier: MIT */
/* The host's exit port over the signer and the wallet port: see exitport.h. */
#include <stdlib.h>
#include <string.h>
#include <openssl/crypto.h>

#include "gazpacho/funding.h"
#include "diag_exec.h"
#include "exitport.h"
#include "gzp.h"

#define EP_MAX_TX 8192u

/* As the executor's port_random: the operating system at the call, nothing kept; the draw counted for the
 * trace (B5, never the bytes) and each secret draw given to the secret scan (8.3, test build). */
static void ep_random(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx;
    gzp_os_random(out, len);
    if (gzpd_current) gzpd_random(gzpd_current, purpose == GZ_RANDOM_SECRET, len);
    if (purpose == GZ_RANDOM_SECRET) GZP_SECRET("exit_random_secret", out, len);
}

static void ep_slot(gz_sg_slot_t *s, const gz_node_exit_key_t *k)
{
    memset(s, 0, sizeof *s);
    memcpy(s->scope, k->scope, 32);
    s->epoch = k->epoch;
    s->key_index = k->key_index;
}

/* The signer of this incarnation, made at the first hold. 1, or 0 (never made again this incarnation). */
static int ep_signer(gzp_exitport_t *p)
{
    gz_sg_config_t cfg;
    gz_sg_err_t e;
    if (p->on) return 1;
    if (p->failed || !p->keys || !p->secp) return 0;
    if (!p->sg && !(p->sg = malloc(gz_signer_size()))) abort();
    memset(&cfg, 0, sizeof cfg);
    cfg.secp = p->secp;
    cfg.role = GZ_SG_ROLE_HOST;
    cfg.network = p->keys->wnet;
    cfg.epoch = p->keys->epoch;
    cfg.frozen = p->keys->frozen;
    cfg.seed.seed = p->keys->src.seed;
    cfg.seed.ctx = p->keys->src.ctx;
    cfg.random.fill = ep_random;
    cfg.max_feerate = GZ_SG_SWEEP_CEILING_DEFAULT;   /* the signer's own ceiling; the sweep pays the engine's rate */
    cfg.sweep_ceiling = 0;                           /* GZ_SG_SWEEP_CEILING_DEFAULT */
    cfg.sweep_index_cap = 0;                         /* GZ_SG_SWEEP_INDEX_CAP_DEFAULT */
    if ((e = gz_signer_init(p->sg, gz_signer_size(), &cfg)) != GZ_SG_OK) {
        gzp_log("exit-signer-refused err=%d: no tree is held, no sweep signed this run", (int)e);
        p->failed = 1;
        return 0;
    }
    p->on = 1;
    return 1;
}

static int ep_hold(void *ctx, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *tree,
                   uint32_t pin)
{
    gzp_exitport_t *p = ctx;
    gz_sg_slot_t s;
    uint8_t cpub[33], fpub[33];
    gz_sg_err_t e;
    if (!ep_signer(p)) return 0;
    ep_slot(&s, k);
    if ((e = gz_sg_slot_add(p->sg, &s, cpub, fpub)) != GZ_SG_OK) {
        gzp_log("exit-hold-refused step=slot err=%d epoch=%u key_index=%u", (int)e, (unsigned)k->epoch,
                (unsigned)k->key_index);
        return 0;
    }
    if ((e = gz_sg_sweep_hold(p->sg, &s, in, tree, pin == GZ_NODE_EXIT_NO_PIN ? GZ_SG_SWEEP_NO_PIN : pin)) !=
        GZ_SG_OK) {
        gz_sg_slot_drop(p->sg, k->scope);
        gzp_log("exit-hold-refused step=tree err=%d", (int)e);
        return 0;
    }
    if (pin == GZ_NODE_EXIT_NO_PIN) gzp_log("exit-hold-ok nodes=%u pin=none", (unsigned)tree->n_nodes);
    else gzp_log("exit-hold-ok nodes=%u pin=%u", (unsigned)tree->n_nodes, (unsigned)pin);
    return 1;
}

/* The tree of an ended factory, or of a slot the node reuses, given back: the signer's room is bounded and lives
 * for the whole incarnation (rev2nd181 M2). */
static void ep_release(void *ctx, const uint8_t scope[32])
{
    gzp_exitport_t *p = ctx;
    if (!p->on) return;
    gz_sg_slot_drop(p->sg, scope);
    gzp_log("exit-hold-released");
}

/* The receive floor past every saved exit_destination (rev2nd181 L1): after a rollback of receive.gzm, no
 * index a factory took is given again. */
static void ep_dest_floor(void *ctx, uint32_t next)
{
    gzp_exitport_t *p = ctx;
    if (p->wport) gzp_wport_set_payout_floor(p->wport, next);
}

static int ep_take(void *ctx, const uint8_t scope[32], uint32_t *index)
{
    gzp_exitport_t *p = ctx;
    char addr[128];
    (void)scope;
    if (!p->wport || gzp_wport_take_receive(p->wport, index, addr, sizeof addr, "exit-destination-take") != GZP_ADDR_OK)
        return 0;
    gzp_log("exit-destination-address index=%u address=%s", (unsigned)*index, addr);
    return 1;
}

/* The close's destination script: the factory's saved receive index (spec/close.md, H40). */
static int ep_dest_script(void *ctx, uint32_t index, uint8_t script[34])
{
    gzp_exitport_t *p = ctx;
    return p->wport && gzp_wport_receive_script(p->wport, index, script);
}

/* One signature pass at `fee`. 1, or 0 with err set. */
static int ep_sign(gzp_exitport_t *p, const gz_sg_slot_t *s, const gz_sg_sweep_in_t *in, size_t n, uint32_t locktime,
                   uint32_t dest, uint64_t fee, uint8_t *tx, size_t cap, size_t *len, gz_sg_err_t *err)
{
    *err = gz_sg_host_sweep(p->sg, s, in, n, locktime, dest, gzp_wport_receive_mark(p->wport), fee, tx, cap, len);
    return *err == GZ_SG_OK;
}

static int ep_sweep(void *ctx, const gz_node_exit_key_t *k, uint32_t dest, const gz_xe_sweep_in_t *in, size_t n,
                    uint32_t locktime, uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    gzp_exitport_t *p = ctx;
    gz_sg_slot_t s;
    gz_sg_sweep_in_t si[GZ_SG_SWEEP_MAX_IN];
    gz_sg_err_t e;
    uint64_t vsize = 0, fee;
    size_t base, len = 0;
    *tx_len = 0;
    if (!p->on || !p->wport || n == 0 || n > GZ_SG_SWEEP_MAX_IN) return 0;
    ep_slot(&s, k);
    for (size_t i = 0; i < n; i++) {
        memcpy(si[i].txid, in[i].outpoint.txid, 32);
        si[i].vout = in[i].outpoint.vout;
        si[i].sequence = gzp_exit_sweep_sequence(in[i].csv);
    }
    /* The size first, at no fee (the fee field's width does not change it), then the fee at the engine's rate. */
    if (!ep_sign(p, &s, si, n, locktime, dest, 0, tx, cap, &len, &e) || !gz_fund_tx_vsize(tx, len, &vsize, &base)) {
        gzp_log("exit-sweep-refused step=size err=%d inputs=%zu", (int)e, n);
        OPENSSL_cleanse(tx, cap);
        return 0;
    }
    fee = gz_fund_fee(rate, vsize);
    if (!ep_sign(p, &s, si, n, locktime, dest, fee, tx, cap, &len, &e)) {
        gzp_log("exit-sweep-refused step=fee err=%d fee=%llu vsize=%llu", (int)e, (unsigned long long)fee,
                (unsigned long long)vsize);
        return 0;
    }
    gzp_log("exit-sweep-signed inputs=%zu fee=%llu vsize=%llu dest=%u", n, (unsigned long long)fee,
            (unsigned long long)vsize, (unsigned)dest);
    *tx_len = len;
    return 1;
}

void gzp_exitport_start(gzp_exitport_t *p, const secp256k1_context *secp, gzp_keys_t *keys, gzp_wport_t *wport)
{
    gz_signer_t *sg;
    if (p->on) gzp_exitport_end(p);   /* an incarnation that ended early: its signer wiped all the same */
    sg = p->sg;
    memset(p, 0, sizeof *p);
    p->sg = sg;
    p->secp = secp;
    p->keys = keys;
    p->wport = wport;
    p->port.hold = ep_hold;
    p->port.take_dest = ep_take;
    p->port.sweep = ep_sweep;
    p->port.fee_rate = NULL;
    p->port.ctx = p;
    p->port.release = ep_release;
    p->port.dest_floor = ep_dest_floor;
    p->port.dest_script = ep_dest_script;
}

void gzp_exitport_end(gzp_exitport_t *p)
{
    if (p->on) gz_signer_wipe(p->sg);
    if (p->sg) OPENSSL_cleanse(p->sg, gz_signer_size());
    p->on = 0;
    p->failed = 0;
}

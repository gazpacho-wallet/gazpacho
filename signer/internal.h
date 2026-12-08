/* The signer's state, private to signer/ (signer.c and the vectors build's
 * vectors_aux.c). Never installed, never included from outside signer/. */
#ifndef GAZPACHO_SIGNER_INTERNAL_H
#define GAZPACHO_SIGNER_INTERNAL_H

#include "gazpacho/signer.h"

#include <secp256k1_extrakeys.h>

typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint8_t contribution_pub[33];
    uint8_t contribution_xonly[32];
    uint8_t factory_pub[33];
    secp256k1_keypair contribution_kp;   /* SECRET; a member's only (a host signs with its own key) */
} sg_slot_t;

/* host_sweep's held tree (signer.md 2.3, check 1): every output of every
 * tree transaction, read at gz_sg_sweep_hold from the tree the signer
 * rebuilt itself. */
#define SG_SW_MAX_OUT (2u * GZ_TREE_MAX_NODES + 2u * GZ_TREE_MAX_MEMBERS)   /* children, anchors, channel and spare */
enum { SG_SW_OTHER = 0, SG_SW_CLTV = 1, SG_SW_CSV = 2 };

typedef struct {
    uint16_t node;                       /* the tree transaction whose output it is */
    uint8_t vout;
    uint8_t kind;                        /* SG_SW_*: the host's leaf rebuilt here matches the script, or not */
    uint32_t lock;                       /* the leaf's cltv or csv */
    uint64_t amount;                     /* from the transaction's bytes */
    uint8_t internal[32];                /* the internal key the leaf is tweaked onto */
} sg_sw_out_t;

typedef struct {
    int used;
    int interim;                         /* the profile, derived from the bytes at the hold */
    gz_sg_slot_t slot;
    uint32_t pin;                        /* GZ_SG_SWEEP_NO_PIN until the first signature */
    uint32_t n_nodes, n_out;
    uint8_t txid[GZ_TREE_MAX_NODES][32];
    sg_sw_out_t out[SG_SW_MAX_OUT];
} sg_held_t;

struct gz_signer {
    uint32_t magic;
    gz_sg_config_t cfg;
    uint32_t net_level;
    int have_host;
    uint8_t host_pub[33];
    uint8_t host_xonly[32];
    secp256k1_keypair host_kp;           /* SECRET, held while the program runs */
    sg_slot_t slots[GZ_SG_MAX_SLOTS];
    sg_held_t held[GZ_SG_SWEEP_MAX_TREES];
    /* gz_sg_sweep_hold's own rebuild of a tree (about 1.3 MB): all zero
     * between calls, so a refused hold leaves the signer's bytes unchanged */
    gz_tree_t work;
};

/* signer.c's helpers, for sweep.c */
int sg_live(const gz_signer_t *sg);
sg_slot_t *sg_find(gz_signer_t *sg, const uint8_t scope[32]);
gz_sg_err_t sg_master(const gz_signer_t *sg, gzw_xprv *m);
gz_sg_err_t sg_host_factory(const gz_signer_t *sg, const gz_sg_slot_t *slot, secp256k1_keypair *kp, uint8_t pub[33],
                            uint8_t xonly[32]);
gz_sg_err_t sg_sign32(const gz_signer_t *sg, const secp256k1_keypair *kp, const uint8_t xonly[32],
                      const uint8_t msg[32], uint8_t sig[64]);
/* sweep.c's, for gz_sg_slot_drop: forget and wipe the scope's held tree */
void sg_sweep_forget(gz_signer_t *sg, const uint8_t scope[32]);

/* channel.c's, for its white-box test (V-CH-2, V-CH-3) and the penalties
 * that use them later: BOLT 3's per-commitment private key, revocation
 * private key and shachain. Each returns 1, or 0 with `out` wiped. */
int sg_ch_derive_priv(const secp256k1_context *ctx, const uint8_t base_secret[32], const uint8_t pcp[33],
                      uint8_t out[32]);
int sg_ch_revocation_priv(const secp256k1_context *ctx, const uint8_t rb_secret[32], const uint8_t pc_secret[32],
                          uint8_t out[32]);
void sg_ch_shachain(const uint8_t seed[32], uint64_t index, uint8_t out[32]);

#endif

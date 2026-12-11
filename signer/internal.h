/* The signer's state, private to signer/ (signer.c and the vectors build's
 * vectors_aux.c). Never installed, never included from outside signer/. */
#ifndef GAZPACHO_SIGNER_INTERNAL_H
#define GAZPACHO_SIGNER_INTERNAL_H

#include "gazpacho/signer.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>

#include "gazpacho/signer_channel.h"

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

/* A bound channel (signer_channel.h, SL2-B3). */
#define SG_CH_VN 4u                      /* verification nonces held at once */
typedef struct {
    int used;
    uint64_t n;
    uint8_t pub[66];
    secp256k1_musig_secnonce sec;        /* SECRET, memory only (CN-7) */
} sg_ch_vn_t;

typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint32_t c;
    uint64_t incarnation, counter;       /* session_id32's (signing-round.md 8) */
    uint8_t host_f[33], member_f[33];    /* the factory keys, in signer order */
    uint8_t spk[34];                     /* the funding script: BIP 86 of KeyAgg(host_f, member_f) */
    uint8_t funding_txid[32];            /* derived here from the held leaf (CN-1, CH-1) */
    uint64_t amount;
    secp256k1_musig_keyagg_cache cache;  /* with the BIP 86 tweak */
    uint64_t own_done;                   /* highest own commitment completed, or GZ_SG_CH_NONE */
    uint64_t other_n;                    /* highest other-side commitment signed, or GZ_SG_CH_NONE */
    uint8_t other_txid[32];
    uint8_t payout[34];                  /* the member's payout_script (CH-OP-1) */
    uint8_t payout_len;
    sg_ch_vn_t vn[SG_CH_VN];
} sg_ch_t;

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
    sg_ch_t chans[GZ_SG_CH_MAX];
    gzt_tx ch_tx[2];                     /* gz_sg_ch_bind's parses, zero between calls */
    gz_ch_commit_t ch_commit;            /* chan_sign.c's builds, zero between calls */
    gz_ch_htlc_tx_t ch_htlc[GZ_CH_MAX_HTLC];
    uint64_t ch_counter;                 /* session_id32's in-memory counter (signing-round.md 8) */
    gz_ch_penalty_t ch_pen[GZ_CH_MAX_PENALTY];   /* gz_sg_ch_penalties' builds, zero between calls */
    gz_ch_penalty_scratch_t ch_pen_sc;   /* gz_ch_penalties' work space, zero between calls */
};

/* signer.c's helpers, for sweep.c */
int sg_live(const gz_signer_t *sg);
sg_slot_t *sg_find(gz_signer_t *sg, const uint8_t scope[32]);
gz_sg_err_t sg_master(const gz_signer_t *sg, gzw_xprv *m);
gz_sg_err_t sg_host_factory(const gz_signer_t *sg, const gz_sg_slot_t *slot, secp256k1_keypair *kp, uint8_t pub[33],
                            uint8_t xonly[32]);
gz_sg_err_t sg_sign32(const gz_signer_t *sg, const secp256k1_keypair *kp, const uint8_t xonly[32],
                      const uint8_t msg[32], uint8_t sig[64]);
/* This signer's factory key of `slot` (its role's branch, key_index + 1). */
gz_sg_err_t sg_own_factory(const gz_signer_t *sg, const gz_sg_slot_t *slot, secp256k1_keypair *kp, uint8_t pub[33],
                           uint8_t xonly[32]);
/* sweep.c's, for gz_sg_ch_bind (C569 (c), MT-54): 1 when no tree is held for
 * the scope, or both txids are transactions of the held one; 0 otherwise */
int sg_held_names(const gz_signer_t *sg, const uint8_t scope[32], const uint8_t kickoff[32], const uint8_t leaf[32]);
/* sweep.c's, for gz_sg_slot_drop: forget and wipe the scope's held tree */
void sg_sweep_forget(gz_signer_t *sg, const uint8_t scope[32]);
/* chan_sign.c's: unbind every channel of the scope */
void sg_ch_forget(gz_signer_t *sg, const uint8_t scope[32]);

/* channel.c's, for its white-box test (V-CH-2, V-CH-3) and the penalties
 * that use them later: BOLT 3's per-commitment private key, revocation
 * private key and shachain. Each returns 1, or 0 with `out` wiped. */
int sg_ch_derive_priv(const secp256k1_context *ctx, const uint8_t base_secret[32], const uint8_t pcp[33],
                      uint8_t out[32]);
int sg_ch_revocation_priv(const secp256k1_context *ctx, const uint8_t rb_secret[32], const uint8_t pc_secret[32],
                          uint8_t out[32]);
void sg_ch_shachain(const uint8_t seed[32], uint64_t index, uint8_t out[32]);
#define SG_CH_KEY_REV 0xFFu
gz_sg_err_t sg_ch_secret(const gz_signer_t *sg, uint32_t c, uint32_t k, uint8_t key[32]);
gz_sg_err_t sg_ch_member_pcs(const gz_signer_t *sg, uint32_t c, const uint8_t txid[32], uint32_t vout, uint64_t n,
                             uint8_t secret[32]);
gz_sg_err_t sg_ch_point_of(const gz_signer_t *sg, const uint8_t key[32], uint8_t pub[33]);
gz_sg_err_t sg_host_longterm(const gz_signer_t *sg, secp256k1_keypair *kp, uint8_t pub[33]);

#endif

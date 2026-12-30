/* The channel's transactions (spec/channel.md 4 and 5): the commitments, the
 * HTLC transactions and their anchor-only children, built from public data
 * only. Built on tentative owner decisions (2026-12-07); to be compared with
 * the owner's final answers.
 *
 * This library holds no secret and makes no signature: it builds the bytes
 * both sides must agree on, computes their signature hashes and verifies the
 * other side's signatures. Keys, per-commitment secrets and signatures are the
 * signer's (signer/, gazpacho/signer_channel.h).
 *
 * Amounts are satoshis, fee rates satoshis per 1,000 virtual bytes (sat/kvB),
 * transaction ids in internal byte order. Every function returns GZ_CH_OK or
 * a refusal; on a refusal every output is zeroed.
 */
#ifndef GAZPACHO_CHANNEL_H
#define GAZPACHO_CHANNEL_H

#include <stddef.h>
#include <stdint.h>

#include <secp256k1.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZ_CH_OK = 0,
    GZ_CH_E_ARG,        /* NULL, a count or amount out of range, an unknown side */
    GZ_CH_E_KEY,        /* a malformed public key, or a derivation that fails */
    GZ_CH_E_PROFILE,    /* outside the ladder profile (10.3a): penalty_rate not htlc_protect_rate, W too short
                           for the locks, or more pending payments than GZ_CH_MAX_PENDING */
    GZ_CH_E_BALANCE,    /* the balances and payments exceed the funding amount */
    GZ_CH_E_FLOOR,      /* the host's output would fall below its floor (7.1, L10) */
    GZ_CH_E_SIG,        /* a signature that does not verify under SIGHASH_ALL (CN-12, CN-14) */
    GZ_CH_E_INTERNAL,   /* a self-check failed */
    GZ_CH_E_RATE        /* CN-15a: a commitment paying below R, or without its anchor */
} gz_ch_err_t;

/* ---- constants (channel.md 4 and 5) ---- */
#define GZ_CH_DUST 330u                 /* P2TR dust; no main output below it (4.6, D23) */
#define GZ_CH_ANCHOR_MEMBER 330u        /* the member's keyed anchor on its commitment (4.4) */
#define GZ_CH_ANCHOR_HOST 240u          /* the P2A on the host's commitment (4.4) */
#define GZ_CH_HTLC_ANCHOR 330u          /* each HTLC transaction's keyed anchor, host-funded (5.3) */
#define GZ_CH_PROTECT_RATE 10000u       /* htlc_protect_rate, 10 sat/vB (CH-25 (iii)) */
#define GZ_CH_RELAY_RATE 100u           /* 0.1 sat/vB: Bitcoin Core's default relay floor; every penalty rung pays it */
#define GZ_CH_FEERATE_MAX 100000000u    /* 100,000 sat/vB: keeps every product in range */
#define GZ_CH_SEQ_HOST 0x00000001u      /* the host's commitment's input (safety-rule.md C8) */
/* CN-1b (channel.md 2a; solo-3): the member's commitment's input nSequence
 * is the factory's, from its saved, signed proposal's record 54 (leaf_form):
 * 0xFFFFFFFE in every factory without it (spare rules 0 and 1, INTERIM:
 * departure D3, unchanged), 1 in a solo-tree factory, so that a sibling's
 * pre-signed commitment can never be the shared last tree transaction's one
 * TRUC child. Record 54's values (tree.h GZ_TREE_LEAF_FORM_*). */
#define GZ_CH_LEAF_FORM_PAIR 0u
#define GZ_CH_LEAF_FORM_SOLO 1u
#define GZ_CH_SEQ_MEMBER_PAIR 0xFFFFFFFEu
#define GZ_CH_SEQ_MEMBER_SOLO 0x00000001u
/* The member's commitment's nSequence for leaf form `leaf_form`; 0 (no
 * commitment has it) for any value but the two above. */
uint32_t gz_ch_seq_member(uint8_t leaf_form);
#define GZ_CH_SEQ_HTLC 0x00000001u      /* an HTLC transaction's input (5.1), but the one below */
/* The host goes first (CLAIM-SAFETY.md 1.4 and 9.1 item 1, piece CE-1;
 * channel.md 5.1): the host's HTLC-timeout of a payment to the member (a
 * payment the host offered, on the host's commitment) carries input
 * nSequence D, the claim delay, so BIP 68 keeps it out of every block until
 * D blocks after the host's commitment confirms, whatever the payment's
 * expiry: for those D blocks only the member's direct claim (its ladder,
 * channel_claim.h) can spend the output. A block count (BIP 68: bits 22 and
 * 31 clear), so 1 to 0xFFFF. Built on tentative owner decisions
 * (2026-12-07). */
#define GZ_CH_CLAIM_DELAY_DEFAULT 144u  /* where no signed term names D (spec/terms.md 9: a factory saved before it) */
#define GZ_CH_CLAIM_DELAY_MIN 36u       /* the builder's own least; the terms' floor for each network is higher */
#define GZ_CH_CLAIM_DELAY_MAX 0xFFFFu   /* BIP 68's 16-bit block count */
/* A state built before CE-1 (#354, restored from a journal of the layout
 * before it, spec/journal.md 9.5): its host HTLC-timeouts were built and
 * co-signed with GZ_CH_SEQ_HTLC, so it has no D. gz_ch_build_htlc_txs keeps
 * GZ_CH_SEQ_HTLC for it; gz_ch_claim_delay refuses it (below the minimum),
 * so neither the claim ladder's builder nor the signer's SG-1 and SG-2
 * treats it as claim-safe, and the member claims such a payment as before
 * CE-1 (directly, before the expiry). Never a configuration's value
 * (gz_che_init refuses it); only gz_che_restore sets it. */
#define GZ_CH_CLAIM_DELAY_LEGACY 1u
/* D for a configured `claim_delay`: 0 (the configuration names none) is
 * GZ_CH_CLAIM_DELAY_DEFAULT; GZ_CH_CLAIM_DELAY_MIN to GZ_CH_CLAIM_DELAY_MAX
 * itself; 0 (no transaction has it) for anything else,
 * GZ_CH_CLAIM_DELAY_LEGACY too. A state never holds 0: gz_che_init resolves
 * the configuration's once, so every state is built and saved with its D,
 * and gz_che_restore refuses a saved 0 (rev354d-b M1). */
uint32_t gz_ch_claim_delay(uint32_t claim_delay);
#define GZ_CH_SEQ_CHILD 0xFFFFFFFDu     /* an anchor-only child's input (4.4) */
#define GZ_CH_MAX_HTLC 24u              /* the builders' room (the vectors' 12 + 12); a channel holds 4 + 4 (7.5) */
#define GZ_CH_MAX_AMOUNT 2100000000000000ull

/* ---- a transaction, sized for the channel's own ---- */
#define GZ_CH_MAX_IN 2u
#define GZ_CH_MAX_OUT (2u + GZ_CH_MAX_HTLC + 1u)
#define GZ_CH_MAX_WIT 5u
#define GZ_CH_MAX_ITEM 128u
#define GZ_CH_MAX_SCRIPT 34u
#define GZ_CH_MAX_TX_BYTES 4096u
#define GZ_CH_MAX_LEAF 100u

typedef struct {
    uint16_t len;
    uint8_t b[GZ_CH_MAX_ITEM];
} gz_ch_item_t;

typedef struct {
    uint8_t txid[32];
    uint32_t vout, sequence;
    uint8_t n_wit;
    gz_ch_item_t wit[GZ_CH_MAX_WIT];
} gz_ch_in_t;

typedef struct {
    uint64_t value;
    uint8_t len;
    uint8_t script[GZ_CH_MAX_SCRIPT];
} gz_ch_out_t;

typedef struct {
    uint32_t version, locktime;
    uint8_t n_in, n_out;
    gz_ch_in_t in[GZ_CH_MAX_IN];
    gz_ch_out_t out[GZ_CH_MAX_OUT];
} gz_ch_tx_t;

/* Serialise, with the witness (`witness` 1, when any input has one) or
 * without (0: what the txid commits to). */
gz_ch_err_t gz_ch_tx_serialize(const gz_ch_tx_t *tx, int witness, uint8_t *out, size_t cap, size_t *len);
gz_ch_err_t gz_ch_tx_txid(const gz_ch_tx_t *tx, uint8_t txid[32]);
gz_ch_err_t gz_ch_tx_vsize(const gz_ch_tx_t *tx, uint64_t *vsize);

/* BIP 341 signature hash of input `in` (no annex): the key path when
 * `leaf_hash` is NULL, else the script path of that leaf (key version 0, no
 * code separator). `spent` holds tx->n_in outputs. Any of the seven defined
 * hash types; the channel signs and accepts 0x01 only (CN-12), and the others
 * are here so that a refusal can be tested. */
gz_ch_err_t gz_ch_sighash(const gz_ch_tx_t *tx, const gz_ch_out_t *spent, uint32_t in, uint8_t hash_type,
                          const uint8_t *leaf_hash, uint8_t out[32]);

/* ---- keys and scripts (3.1, 4.3) ---- */

/* BOLT 3: basepoint + SHA256(per_commitment_point || basepoint)·G. */
gz_ch_err_t gz_ch_derive_pubkey(const secp256k1_context *ctx, const uint8_t basepoint[33], const uint8_t pcp[33],
                                uint8_t out[33]);
/* BOLT 3: rb·SHA256(rb || pcp) + pcp·SHA256(pcp || rb). */
gz_ch_err_t gz_ch_revocation_pubkey(const secp256k1_context *ctx, const uint8_t rb[33], const uint8_t pcp[33],
                                    uint8_t out[33]);

/* BIP 341: the leaf hash (version 0xc0), a branch, and the output key of an
 * x-only internal key with a script tree root (NULL: no tree). */
void gz_ch_tapleaf(const uint8_t *script, size_t len, uint8_t out[32]);
void gz_ch_tapbranch(const uint8_t a[32], const uint8_t b[32], uint8_t out[32]);
gz_ch_err_t gz_ch_taproot(const secp256k1_context *ctx, const uint8_t internal_x[32], const uint8_t *root,
                          uint8_t out_x[32], int *parity);
/* OP_1 <Q>, Q the BIP 86 output key of `key` (a key-path-only output). */
gz_ch_err_t gz_ch_bip86_script(const secp256k1_context *ctx, const uint8_t key[33], uint8_t spk[34]);

/* CN-2, V-CH-1: OP_1 <Q>, P = KeyAgg(first, second) in the tree's signer
 * order (BIP 327, no KeySort), Q its BIP 86 tweak. */
gz_ch_err_t gz_ch_funding_script(const secp256k1_context *ctx, const uint8_t first[33], const uint8_t second[33],
                                 uint8_t spk[34]);

/* Functions, not exported arrays: a sanitized build gives an exported
 * object a writable ODR indicator, which the composite node's isolation
 * check refuses (SL2-E1a). */
const uint8_t *gz_ch_nums_x(void);       /* simple_taproot_nums, x-only (4.3): 32 bytes */
#define GZ_CH_P2A_LEN 4u
const uint8_t *gz_ch_p2a(void);          /* OP_1 <0x4e73>: GZ_CH_P2A_LEN bytes */

typedef struct {
    uint8_t len;
    uint8_t b[GZ_CH_MAX_LEAF];
} gz_ch_script_t;

/* The leaves of 4.3 and 5.1, byte for byte as the extension. */
int gz_ch_script_delay(const uint8_t delayed[33], uint32_t delay, gz_ch_script_t *s);
int gz_ch_script_revoke(const uint8_t delayed[33], const uint8_t revocation[33], gz_ch_script_t *s);
int gz_ch_script_to_remote(const uint8_t key[33], gz_ch_script_t *s);
int gz_ch_script_offered_timeout(const uint8_t local_htlc[33], const uint8_t remote_htlc[33], gz_ch_script_t *s);
int gz_ch_script_offered_success(const uint8_t remote_htlc[33], const uint8_t payment_hash[32], gz_ch_script_t *s);
int gz_ch_script_received_success(const uint8_t local_htlc[33], const uint8_t remote_htlc[33],
                                  const uint8_t payment_hash[32], gz_ch_script_t *s);
int gz_ch_script_received_timeout(const uint8_t remote_htlc[33], uint32_t cltv_expiry, gz_ch_script_t *s);

void gz_ch_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
void gz_ch_ripemd160(const uint8_t *data, size_t len, uint8_t out[20]);

/* ---- the channel's state and its commitments (4) ---- */

typedef enum { GZ_CH_SIDE_HOST = 0, GZ_CH_SIDE_MEMBER = 1 } gz_ch_side_t;

typedef struct {
    uint64_t amount;                 /* sat, at least 1 */
    uint32_t cltv_expiry;            /* a block height, below 500,000,000 */
    uint8_t payment_hash[32];
    uint8_t offered_by_host;         /* 1: the host offered it (a payment to the member) */
} gz_ch_htlc_t;

/* A payment that was fulfilled: its secret, and which payment of that hash
 * (two may carry one hash, one paid and one failed back). */
typedef struct {
    uint8_t preimage[32];
    uint64_t amount;
    uint32_t cltv_expiry;
} gz_ch_paid_t;

typedef struct {
    uint8_t revocation[33], delayed[33], htlc[33], anchor[33];
    uint8_t payment[33];             /* the host's static to_remote key (4.3); unused for the member */
} gz_ch_basepoints_t;

typedef struct {
    uint8_t funding_txid[32];        /* the leaf transaction (CN-1) */
    uint32_t funding_vout;           /* always 0 (CN-1); a field so that CH-1's refusal can be tested */
    uint64_t funding_amount;         /* channel_sat + P(r) */
    uint64_t payout_reserve;         /* P(r): the host's floor is max(P(r), 330) (7.1) */
    uint32_t W, W_host;              /* to_self_delay on the host's and on the member's commitments */
    gz_ch_basepoints_t host, member;
    uint8_t member_K[33];            /* CH-16: the member's receive-chain key, its output on the host's commitment */
    uint8_t pcp_host[33];            /* the host's per-commitment point of the host commitment built */
    uint8_t pcp_member[33];          /* the member's of the member commitment built */
    /* CN-1b (solo-3): the factory's leaf form, GZ_CH_LEAF_FORM_*: the member's
     * commitment's nSequence (gz_ch_seq_member); any other value refused
     * (GZ_CH_E_ARG). 0 in every state built as before. It sits in the padding
     * before member_balance, so the engine's saved state (gz_che_persist_t,
     * kept as bytes and checked by its size) keeps its size and offsets;
     * gz_che_restore sets it from the configuration, never from the saved
     * bytes. */
    uint8_t leaf_form;
    /* CE-1 (CLAIM-SAFETY 1.4): D, the nSequence of the host's HTLC-timeout
     * of a payment to the member, always the resolved value (never 0, "the
     * default": a change of the default must not re-time a saved state), or
     * GZ_CH_CLAIM_DELAY_LEGACY for a state built before CE-1. It fills the
     * last two bytes of padding before member_balance, so the saved state
     * keeps its size and offsets. A new state takes the configuration's,
     * resolved by gz_che_init;
     * gz_che_restore keeps each saved state's own (the D it was signed
     * under), or marks every state legacy when the saved state is of the
     * layout before CE-1 (gz_che_config_t.saved_pre_ce1). */
    uint16_t claim_delay;
    uint64_t member_balance;         /* B_m, less the payments the member offered that are pending */
    uint32_t n_htlcs;
    gz_ch_htlc_t htlcs[GZ_CH_MAX_HTLC];
    uint64_t commit_feerate;         /* sat/kvB, at least 1 (CN-16) */
    uint64_t penalty_rate;           /* sat/kvB, the Slice 2 profile's one rung (10.3a): at least GZ_CH_PROTECT_RATE */
} gz_ch_state_t;

enum { GZ_CH_OUT_TO_LOCAL = 1, GZ_CH_OUT_TO_REMOTE, GZ_CH_OUT_HTLC, GZ_CH_OUT_ANCHOR };

typedef struct {
    gz_ch_tx_t tx;                   /* unsigned: the witness is left empty */
    uint8_t txid[32];
    uint64_t vsize;                  /* of the signed form: one 64-byte signature */
    uint64_t fee_commit;             /* ceil(commit_feerate x vsize / 1000) */
    uint64_t fee;                    /* fee_commit plus the trimmed payments */
    uint64_t topup;                  /* 330 - B_m when 0 < B_m < 330 (4.5) */
    uint64_t host_main, member_main; /* the two main outputs (member_main 0: no output) */
    uint8_t kind[GZ_CH_MAX_OUT];     /* GZ_CH_OUT_* per output */
    uint8_t htlc[GZ_CH_MAX_OUT];     /* the payment's index in the state, for GZ_CH_OUT_HTLC */
    uint8_t trimmed[GZ_CH_MAX_HTLC]; /* 1 per trimmed payment */
    uint32_t n_untrimmed;
    /* this commitment's keys (X the broadcaster, Y the other side) */
    uint8_t delayed[33], revocation[33], local_htlc[33], remote_htlc[33];
    uint32_t delay;
    gz_ch_side_t side;
} gz_ch_commit_t;

/* 10.3a: htlc_min = htlc_safe = max(330 + F, 2F), F = ceil(penalty_rate x
 * V / 1000), V the virtual size of a one-input key-path penalty paying one
 * P2TR output (targets 1 and 2 are the same size). 0 outside the profile. */
uint64_t gz_ch_htlc_min(uint64_t penalty_rate);
uint64_t gz_ch_penalty_vsize(void);

/* Build `side`'s commitment (4.1 to 4.6) from the state: the outputs in 4.2's
 * order and 4.5's values, payments below htlc_min trimmed, the anchor of the
 * side, the input's nSequence. Refuses (GZ_CH_E_FLOOR) a state that would put
 * the host's output below max(P(r), 330) on this commitment. */
gz_ch_err_t gz_ch_build_commitment(const secp256k1_context *ctx, const gz_ch_state_t *st, gz_ch_side_t side,
                                   gz_ch_commit_t *out);

/* L10 and 7.1: both commitments of the state build, so the host's output on
 * each holds its whole floor. */
gz_ch_err_t gz_ch_check_floor(const secp256k1_context *ctx, const gz_ch_state_t *st);

/* CN-15a (SL2-B5): the commitment's own fee rate, its fee over its own
 * signed virtual size without any child, is at least `tree_rate` R
 * (sat/kvB), and its anchor is its last output at 4.4's value (the P2A of
 * 240 sat on the host's, the member's keyed 330 sat on the member's).
 * GZ_CH_E_RATE otherwise. */
gz_ch_err_t gz_ch_check_rate(const gz_ch_commit_t *c, uint64_t tree_rate);

/* 4.4: the member's anchor-only child (unsigned; its one 64-byte signature is
 * counted in the size): v3, the anchor, nSequence 0xFFFFFFFD, one 0-sat
 * OP_RETURN output of three zero bytes. GZ_CH_E_ARG for a host commitment. */
gz_ch_err_t gz_ch_anchor_child(const gz_ch_commit_t *c, gz_ch_tx_t *child, uint64_t *vsize);

/* ---- the HTLC transactions (5) ---- */

typedef struct {
    gz_ch_tx_t tx;                   /* unsigned */
    uint8_t txid[32];
    uint32_t vout;                   /* the payment output of the commitment it spends */
    uint8_t htlc;                    /* the payment's index in the state */
    uint8_t is_success;              /* 1: HTLC-success (X received it); 0: HTLC-timeout (X offered it) */
    gz_ch_out_t spent;               /* that output */
    gz_ch_script_t leaf;             /* the 2-of-2 leaf it spends by */
    uint8_t leaf_hash[32];
    uint8_t control[65];             /* (0xc0 | parity) || revocation x-only key || the other leaf's hash */
    uint8_t sighash[32];             /* BIP 341 script path, SIGHASH_ALL (CN-12) */
} gz_ch_htlc_tx_t;

/* 5.1: exactly one HTLC transaction per untrimmed payment output of `c`
 * (CH-24), in the commitment's output order (the order of `htlc_signatures`,
 * 9.1): v3, the payment output with nSequence 1 (D, gz_ch_claim_delay of
 * st->claim_delay, on the host's HTLC-timeout of a payment the host offered:
 * CE-1; GZ_CH_E_ARG when that D is 0), lock time 0 (success) or
 * cltv_expiry (timeout), output 0 the payment's amount to the second-stage
 * script, output 1 the broadcaster's 330-sat keyed anchor, zero fee. `c` must
 * be the commitment gz_ch_build_commitment built from `st`. */
gz_ch_err_t gz_ch_build_htlc_txs(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c,
                                 gz_ch_htlc_tx_t *out, uint32_t cap, uint32_t *n);

/* ---- the member's claim ladder on the host's commitment (CLAIM-SAFETY.md
 * 5.1, piece CE-4; channel.md 5.5) ----
 *
 * The member's direct claim on the payment output of a payment the host
 * offered it, on the host's commitment: the offered-success leaf (the
 * secret, the member's HTLC key, 1 CSV), pre-signed at release at rising
 * fees taken from the payment itself, each rung a valid replacement of the
 * one below and each held back by its own BIP 68 lock, so that whoever holds
 * the ladder (a tower, the locked watcher) can broadcast only the rungs that
 * have matured. Every rung is TRUC: version 3 (D-wayout-14, D-claim1-3,
 * TENTATIVE). Built on tentative owner decisions (2026-12-07).
 *
 * Rung j of a ladder of L:
 *   - rate r_j = GZ_CH_CLAIM_START_RATE x 1.5^j sat/kvB (110: exit.md's
 *     start rate, owner decision C542), exactly, never rounded between rungs;
 *   - fee f_j = max(ceil(r_j x V / 1000), f_{j-1} + ceil(GZ_CH_RELAY_RATE x
 *     V / 1000)), V the rung's signed virtual size, so each rung adds at
 *     least the incremental relay fee times its size (BIP 125 rule 4): 17,
 *     33, 49, 65, 85, 127, then x1.5, at V = 152;
 *   - the rungs below the top are those j with f_j at most top - ceil(0.1 x
 *     V), top = the payment's amount p less 330; the last rung pays exactly
 *     top (p - 330: the member keeps at least 330 of the payment, and the
 *     330-sat anchor funding the host put on the output: D-claim1-5);
 *   - nSequence 1 + 2j when 1 + 2(L - 1) <= floor(D / 2), else
 *     1 + floor(j x (floor(D / 2) - 1) / (L - 1)): the top rung matures by
 *     D / 2 at the latest (D-claim1-6), rung 0 one block after the host's
 *     commitment (the leaf's 1 CSV);
 *   - version 3, lock time 0, one input (the payment output), one output
 *     to the member's payout script (exit.md 3.4), of the output's value
 *     less f_j. The witness: <sig> <secret> <leaf> <control block>, the
 *     signature BIP 340 under SIGHASH_DEFAULT by the member's HTLC key at the
 *     host's per-commitment point (c->remote_htlc). */
#define GZ_CH_CLAIM_START_RATE 110u     /* sat/kvB, 0.11 sat/vB (C542) */
#define GZ_CH_CLAIM_MAX_RUNGS 80u       /* room for any amount up to GZ_CH_MAX_AMOUNT */
#define GZ_CH_CLAIM_KEEP 330u           /* the top rung's fee is the payment less this */

typedef struct {
    uint8_t rung, n_rungs;           /* its place, and the ladder's length L */
    uint8_t htlc;                    /* the payment's index in the state */
    uint32_t vout;                   /* the payment output of the host's commitment */
    uint32_t lock;                   /* its input's nSequence (BIP 68 blocks) */
    uint64_t rate;                   /* the rate its fee gives, sat/kvB, rounded down */
    uint64_t fee, vsize;             /* f_j, and the signed virtual size */
    gz_ch_tx_t tx;                   /* unsigned until gz_ch_claim_finalize */
    gz_ch_out_t spent;               /* the payment output */
    uint8_t txid[32];
    uint8_t sighash[32];             /* BIP 341 script path, SIGHASH_DEFAULT */
    gz_ch_script_t leaf;             /* the offered-success leaf */
    uint8_t leaf_hash[32];
    uint8_t control[65];             /* (0xc0 | parity) || revocation x-only key || the timeout leaf's hash */
} gz_ch_claim_rung_t;

/* The nSequence of rung j of a ladder of n_rungs under claim delay D (as
 * above); 0 for j >= n_rungs, n_rungs 0, or a D gz_ch_claim_delay refuses. */
uint32_t gz_ch_claim_lock(uint32_t j, uint32_t n_rungs, uint32_t claim_delay);

/* The ladder of payment `htlc` (its index in `st`) on the host's commitment
 * `c`, which gz_ch_build_commitment built from `st` for GZ_CH_SIDE_HOST:
 * `out` receives the rungs, lowest first, `n` their count. Refused
 * (GZ_CH_E_ARG): a member commitment, a payment the member offered, one
 * without an output on `c` (trimmed), a payout script that is not 4 to 34
 * bytes, an output too small for even the top rung to pay the relay floor
 * (p - 330 below ceil(0.1 x V)), st->claim_delay refused by
 * gz_ch_claim_delay, or `cap` below the ladder's length. `out` is zeroed on
 * a refusal. */
gz_ch_err_t gz_ch_claim_ladder(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c,
                               uint32_t htlc, const uint8_t *payout, size_t payout_len, gz_ch_claim_rung_t *out,
                               uint32_t cap, uint32_t *n);

/* J-1 (spec/journal.md 9.2a): rung `j` alone of that ladder, the same bytes
 * as gz_ch_claim_ladder's out[j], and the ladder's length in `n`; refused as
 * gz_ch_claim_ladder refuses, or for `j` at or past the length. For a holder
 * that checks a ladder rung by rung in one rung's memory. */
gz_ch_err_t gz_ch_claim_rung(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c,
                             uint32_t htlc, const uint8_t *payout, size_t payout_len, uint32_t j,
                             gz_ch_claim_rung_t *out, uint32_t *n);

/* SG-2's checks on a whole ladder, for a holder that did not build it (the
 * signer before it signs, a tower or watcher before it accepts): 1 when
 * `n` rungs are one ladder of length n (rung j at index j, n_rungs n) on
 * one outpoint and value, each version 3 with lock time 0, one input whose
 * nSequence (and `lock`) is exactly gz_ch_claim_lock(j, n, claim_delay) and
 * whose outpoint is (txid, vout), one output paying exactly `payout`, and
 * each fee (the spent value less the output, and `fee`) exactly the
 * schedule's f_j above, at the size V computed here from the transaction
 * with its signed witness (never the `vsize` a rung states, which must equal
 * it), so the ladder has the schedule's length and its top pays exactly
 * `amount` - 330 (critic round of #354, LT-03). 0 otherwise. */
int gz_ch_claim_ladder_ok(const gz_ch_claim_rung_t *r, uint32_t n, const uint8_t txid[32], uint32_t vout,
                          uint64_t amount, uint32_t claim_delay, const uint8_t *payout, size_t payout_len);

/* Put the member's signature and the payment's secret into rung `r`'s
 * witness. The secret must hash (SHA-256, then RIPEMD-160) to the leaf's
 * hash lock (GZ_CH_E_ARG otherwise); the signature must verify against the
 * key in the leaf over r->sighash (GZ_CH_E_SIG otherwise). */
gz_ch_err_t gz_ch_claim_finalize(const secp256k1_context *ctx, gz_ch_claim_rung_t *r, const uint8_t sig[64],
                                 const uint8_t secret[32]);

/* J-1 (spec/journal.md 9.2a): 1 when `raw[0..len)` is rung `r` (as
 * gz_ch_claim_ladder built it) signed: the serialised transaction with its
 * witness <sig> <secret> <leaf> <control block>, byte for byte, but for the
 * 64-byte signature, which must verify (BIP 340) by the leaf's key over
 * r->sighash, and `secret` must open the leaf's hash lock. 0 otherwise. For
 * a holder that did not sign it: the node before it journals a ladder, and
 * its reader at a start. */
int gz_ch_claim_raw_ok(const secp256k1_context *ctx, const gz_ch_claim_rung_t *r, const uint8_t secret[32],
                       const uint8_t *raw, size_t len);

/* CE-2, the rung message (COVER-1.0.md 0W.6; the release-gates spec pass
 * #376, messages.md 14.12, channel.md RG-11 step 2): `claim_rung_sigs`,
 * kind 1062, host -> member: the host's BIP 340 signature on every rung of a
 * covered payment's claim on the one host commitment n that carries it.
 * Records 2 channel_id, 4 id, 6 commitment_number, 8 commitment_txid, 10
 * rung_signatures (64 each, 1 to 40, lowest rung first). */
#define GZ_CH_RUNG_SIGS_KIND 1062u
#define GZ_CH_RUNG_SIGS_MAX 40u
typedef struct {
    uint8_t channel_id[32];
    uint64_t id;                     /* the HTLC id of the payment the host offered */
    uint64_t n;                      /* the host commitment that carries it */
    uint8_t txid[32];                /* n's txid */
    uint32_t count;                  /* 1 to GZ_CH_RUNG_SIGS_MAX */
    uint8_t sig[GZ_CH_RUNG_SIGS_MAX][64];
} gz_ch_rung_sigs_t;

/* The message's records (14.12; 14.1's rules), ascending. GZ_CH_E_ARG for a
 * count outside 1 to 40 or no room; `*len` 0 then. */
gz_ch_err_t gz_ch_rung_sigs_encode(const gz_ch_rung_sigs_t *m, uint8_t *b, size_t cap, size_t *len);
/* Their reading: GZ_CH_E_ARG (and `m` zeroed) for a record out of order or
 * twice, a wrong size, a count outside 1 to 40 or not whole signatures, an
 * unknown even record, a missing record, or a malformed bigsize; an unknown
 * odd record is skipped. */
gz_ch_err_t gz_ch_rung_sigs_decode(const uint8_t *b, size_t len, gz_ch_rung_sigs_t *m);
/* The member's check (G2 extended): 1 when `m` is for commitment `c` (the
 * host's, built from `st`: its txid), carries one signature per rung of the
 * ladder gz_ch_claim_rung builds for payment `htlc` to `payout`, and each
 * verifies (BIP 340, SIGHASH_DEFAULT) by the x-only `key` over that rung's
 * sighash. `scratch` holds one rung. 0 otherwise. */
int gz_ch_rung_sigs_ok(const secp256k1_context *ctx, const gz_ch_state_t *st, const gz_ch_commit_t *c, uint32_t htlc,
                       const uint8_t *payout, size_t payout_len, const uint8_t key[32], const gz_ch_rung_sigs_t *m,
                       gz_ch_claim_rung_t *scratch);

/* CN-12: 1 signature over `h` by `pubkey` (33 bytes) under SIGHASH_ALL only.
 * `len` 64 is the wire form (0x01 implied, as simple taproot channels do);
 * `len` 65 must end in 0x01. Any other type, a signature that does not
 * verify, or another length is GZ_CH_E_SIG. */
gz_ch_err_t gz_ch_htlc_sig_check(const secp256k1_context *ctx, const gz_ch_htlc_tx_t *h, const uint8_t pubkey[33],
                                 const uint8_t *sig, size_t len);

/* CN-14: the other side's signatures on every HTLC transaction of `c`, one
 * per transaction in output order, each by Y's per-commitment HTLC key
 * (c->remote_htlc). All or nothing: GZ_CH_E_SIG at the first that fails, and
 * GZ_CH_E_ARG for a count other than c->n_untrimmed. */
gz_ch_err_t gz_ch_check_htlc_sigs(const secp256k1_context *ctx, const gz_ch_commit_t *c, const gz_ch_htlc_tx_t *h,
                                  uint32_t n, const uint8_t (*sigs)[64], uint32_t n_sigs);

/* The signed HTLC transaction (5.1's witness): <Y's sig||01> <X's sig||01>
 * [<preimage>] <leaf> <control block>. `preimage` is required for a success
 * transaction and must hash to the payment's hash in the leaf; NULL for a
 * timeout. Both signatures are checked under SIGHASH_ALL first (Y's by
 * c->remote_htlc, X's by c->local_htlc). */
gz_ch_err_t gz_ch_htlc_finalize(const secp256k1_context *ctx, const gz_ch_commit_t *c, const gz_ch_htlc_tx_t *h,
                                const uint8_t remote_sig[64], const uint8_t local_sig[64], const uint8_t *preimage,
                                gz_ch_tx_t *signed_tx);

/* 5.3: the anchor-only child of an HTLC transaction, as 4.4's (unsigned,
 * one 64-byte signature counted in the size). */
gz_ch_err_t gz_ch_htlc_anchor_child(const gz_ch_htlc_tx_t *h, gz_ch_tx_t *child, uint64_t *vsize);

/* ---- the member's penalties against a revoked host commitment (10.3,
 * 10.3a; SL2-B6b, SL2-B6c) ---- */

/* The ladder profile (10.3a; owner 2026-12-17, the pensize study's option 7):
 * four levels on targets 0 and 2, one on target 1 (best effort, exit.md P5),
 * at most 4 pending payments each way. Built on tentative owner decisions
 * (2026-12-07). */
#define GZ_CH_LADDER_RUNGS 4u           /* R_rungs on targets 0 and 2 */
#define GZ_CH_LADDER_T1_RUNGS 1u        /* target 1: rung 0 alone */
#define GZ_CH_LADDER_RATES_INIT {GZ_CH_PROTECT_RATE, 20000u, 50000u, 200000u}   /* sat/kvB, rung 0 first */
#define GZ_CH_MAX_PENDING 8u            /* untrimmed payments on one commitment: 4 each way (7.5) */
/* exit.md 5.4: L = send_by_delta - ceil(A/2), send_by_delta = W - B - A - M,
 * at exit.md 4.3's constants (B 3, A 6, M 14; gz_exit_signet). */
#define GZ_CH_LADDER_BAM 23u            /* B + A + M */
#define GZ_CH_LADDER_RUSH 3u            /* ceil(A/2) */
#define GZ_CH_MAX_PENALTY (GZ_CH_LADDER_RUNGS + GZ_CH_MAX_PENDING * (GZ_CH_LADDER_T1_RUNGS + GZ_CH_LADDER_RUNGS))
#define GZ_CH_PENALTY_RAW 400u

/* exit.md 5.4's L for a channel whose host commitments carry delay W; 0 when
 * W is too short for the profile's locks (L below R_rungs - 1). */
uint32_t gz_ch_ladder_L(uint32_t W);

/* 11.2: state_blob_size under the profile: the header, one to_local ladder
 * of GZ_CH_LADDER_RUNGS rungs and, for each of GZ_CH_MAX_PENDING payment
 * outputs, a target-1 ladder of one rung and a target-2 ladder of
 * GZ_CH_LADDER_RUNGS, each rung at its largest signed size (a 34-byte
 * payout script), rounded up to 1,024 bytes. 9,216. */
uint32_t gz_ch_state_blob_size(void);

typedef struct {
    uint8_t target;                  /* 0 to_local, 1 a payment output, 2 its HTLC transaction's output 0 */
    uint8_t htlc;                    /* targets 1, 2: the payment's index in the state */
    uint8_t rung, n_rungs;           /* its place in its ladder, and the rungs that ladder kept (4.6) */
    uint32_t lock;                   /* BIP 68 blocks, its input's nSequence (0: none, rung 0) */
    uint64_t rate;                   /* sat/kvB it was built at (its fee may be lower: the half cap) */
    gz_ch_tx_t tx;                   /* unsigned until gz_ch_penalty_finalize */
    gz_ch_out_t spent;
    uint8_t txid[32];
    uint64_t vsize, fee;             /* of the signed form; the fee from the swept value */
    uint8_t sighash[32];             /* BIP 341, SIGHASH_DEFAULT */
    uint8_t revocation[33];          /* the revoked commitment's revocation key */
    uint8_t has_root, root[32];      /* key path (targets 1, 2): the tweak's merkle root */
    gz_ch_script_t leaf;             /* target 0: the revoke leaf ... */
    uint8_t leaf_hash[32];
    uint8_t control[65];             /* ... and its control block */
} gz_ch_penalty_t;

/* A signed penalty, as the penalty file and the record keep it. */
typedef struct {
    uint8_t target, htlc;
    uint8_t txid[32];
    uint8_t prev_txid[32];           /* the revoked commitment, or (target 2) its HTLC transaction */
    uint32_t prev_vout;
    uint64_t in_value, out_value, fee, vsize;
    uint16_t len;
    uint8_t raw[GZ_CH_PENALTY_RAW];  /* with its witness */
} gz_ch_penalty_signed_t;

/* 10.3, 10.3a (the ladder profile): every penalty of the host's revoked
 * commitment of state `st` (its pcp_host the revoked number's point), as
 * ladders: version 3, one input, one output to `payout` (CH-OP-1), lock time
 * 0, rung k at rate k of GZ_CH_LADDER_RATES_INIT with the fee
 * ceil(rate x signed size) from the swept value, and rung k > 0 carrying the
 * BIP 68 lock floor(k x L / (R' - 1)) (R' the rungs its ladder kept, L from
 * gz_ch_ladder_L(st->W); rung 0 none, nSequence 0xFFFFFFFF). No fee is ever
 * above half the swept value: a rung whose fee would be, or that would leave
 * less than 330 sat, is dropped (4.6), except the to_local's rung 0, which is
 * never dropped and pays at most half its value (and leaves 330), and never
 * less than the relay floor (GZ_CH_RELAY_RATE x its vsize, rounded up):
 * GZ_CH_E_ARG for a to_local too small for both (below 345 sat, which no
 * state that passes gz_ch_check_floor has, 10.3a). Order:
 * target 0's rungs, then per untrimmed payment, in the commitment's output
 * order, target 1's one rung and target 2's rungs (its HTLC transaction's
 * fixed txid); each ladder lowest rung first. GZ_CH_E_PROFILE when
 * st->penalty_rate is not GZ_CH_PROTECT_RATE (rule 22 on), L is 0, or the
 * commitment has more than GZ_CH_MAX_PENDING payment outputs. `cap` at least
 * GZ_CH_MAX_PENALTY. `sc` is the caller's work space (no static storage: the
 * composite node's isolation check), zero on return. */
typedef struct {
    gz_ch_commit_t c;
    gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
} gz_ch_penalty_scratch_t;
gz_ch_err_t gz_ch_penalties(const secp256k1_context *ctx, const gz_ch_state_t *st, const uint8_t *payout,
                            size_t payout_len, gz_ch_penalty_t *out, uint32_t cap, uint32_t *n,
                            gz_ch_penalty_scratch_t *sc);
/* The shape of one revoked commitment's signed penalties (10.3a), as S3,
 * the penalty file and the watch hold them: target 0's ladder first, then
 * per payment (at most GZ_CH_MAX_PENDING, each once) its target-1 ladder of
 * one rung and its target-2 ladder; every ladder 1 to GZ_CH_LADDER_RUNGS
 * rungs on one outpoint and one input value, its first rung without a lock
 * (nSequence 0xFFFFFFFF), each later one with a block lock above the rung
 * below's (at most 0xFFFF), a fee above the rung below's at a higher rate,
 * no fee above half the input value (the to_local's rung 0 aside, which
 * leaves 330), and no fee below the relay floor (GZ_CH_RELAY_RATE x its
 * vsize, rounded up); targets 0 and 1 spend one transaction. Each raw must be a
 * well-formed one-input segwit transaction (the penalty file checks that
 * first). 1 when it holds. */
int gz_ch_ladders_ok(const gz_ch_penalty_signed_t *pen, uint32_t count);
/* Put the signature (and for target 0 the leaf and control block) in. */
gz_ch_err_t gz_ch_penalty_finalize(gz_ch_penalty_t *p, const uint8_t sig[64]);
/* GZ_CH_OK when the finalized penalty spends its output (its signature
 * verifies under the key the spent output commits to). */
gz_ch_err_t gz_ch_penalty_verify(const secp256k1_context *ctx, const gz_ch_penalty_t *p);

#ifdef __cplusplus
}
#endif

#endif

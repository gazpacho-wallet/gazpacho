/* The signer: the one library that holds long-term and per-lobby secret keys
 * and makes signatures (docs/notes/signer.md, decisions D1 to D3).
 *
 * Stage 1 (signer.md 9, S1 and the skeleton of S4). This header is the whole
 * interface of section 2 of the note, typed operations only. There is no
 * operation that takes a digest, a sighash type or a free-form message, and
 * there never will be. Implemented in stage 1:
 *
 *   gz_signer_size, gz_signer_init, gz_signer_wipe   the state
 *   gz_sg_host_pub                                    the host's public key
 *   gz_sg_slot_add, gz_sg_slot_drop                   slots
 *   gz_sg_sign_envelope                               message signatures
 *   gz_sg_kind_allowed, gz_sg_purposes,
 *   gz_sg_may_sign_tag                                the tables of section 3
 *   gz_sg_spend_back_fee_cap                          the spend-back's fee cap (2.3)
 *   gz_sg_sweep_hold, gz_sg_sweep_pin,
 *   gz_sg_host_sweep                                  the host's timeout sweep (2.3; Slice 1.5,
 *                                                     P5, INTERIM)
 *
 * Every other operation is declared with its final shape and refuses with
 * GZ_SG_E_NOT_YET, outputs zeroed, until step S4 moves its code in (it
 * depends on open PRs: #52 for the gate and rounds, #53 for the derivation
 * layer, #56 for the funding wallet, #59 for the binding).
 *
 * Rules every operation keeps:
 *   - It does no I/O and keeps no global or static state: all state is in the
 *     gz_signer_t the caller allocates (gz_signer_size bytes).
 *   - It reads randomness only through the random port, and the seed only
 *     through the seed source, which gives a seed only while storage is
 *     unlocked. Seeds, master keys and intermediate BIP 32 nodes are never
 *     kept: each derivation walks the path, keeps the one key it needs and
 *     wipes the rest (gzw_wipe).
 *   - It returns GZ_SG_OK (0) or a refusal reason. On any refusal every
 *     output buffer is zeroed and the signer's state is unchanged.
 *   - Never mainnet.
 */
#ifndef GAZPACHO_SIGNER_H
#define GAZPACHO_SIGNER_H

#include <stddef.h>
#include <stdint.h>

#include <secp256k1.h>

#include "gazpacho/ports.h"        /* gz_random_port_t */
#include "gazpacho/signing.h"      /* gz_sign_def_t */
#include "gazpacho/wallet_keys.h"  /* gzw_network */
#include "gazpacho/wallet_tx.h"    /* gzt_funding_request, gzt_coin, gzt_funding_info */

#ifdef GZ_SG_VECTORS   /* the test-only build: other names, so nothing else can link it */
#ifndef GZ_SG_VECTORS_BUILD_TARGET
/* A tripwire only: set by gazpacho_signer_vectors' own compile definitions.
 * The real guard is that the production sources hold no fixed-aux path at
 * all (vectors_aux.c is compiled into the vectors build only). */
#error "GZ_SG_VECTORS outside the signer's vectors build (docs/notes/signer.md, K20)"
#endif
#include "gazpacho/signer_vectors_names.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 2.4 refusal reasons ---- */
typedef enum {
    GZ_SG_OK = 0,
    GZ_SG_E_ARG,        /* NULL, a length out of range, a malformed point or record stream */
    GZ_SG_E_NO_SEED,    /* locked: the seed source has no seed */
    GZ_SG_E_EPOCH,      /* another epoch than the current one, or frozen */
    GZ_SG_E_SLOT,       /* unknown slot, slot already held, or slot table full */
    GZ_SG_E_GATE,       /* AT_JOIN gate closed, or opened for another digest */
    GZ_SG_E_SEAT_KEY,   /* derived factory key differs from seat_key (protocol reason 12) */
    GZ_SG_E_KIND,       /* a kind, tag or key outside the key's row (section 3) */
    GZ_SG_E_ROUND,      /* a round check of 2.3 failed */
    GZ_SG_E_NONCE,      /* no secret nonce, already used, or our own nonce missing */
    GZ_SG_E_PLAN,       /* no plan under that txid, or the plan check failed */
    GZ_SG_E_FEE,        /* above the fee cap */
    GZ_SG_E_INTERNAL,   /* a self-check failed */
    /* host_sweep (Slice 1.5, P5, INTERIM); after INTERNAL so no earlier value moves */
    GZ_SG_E_SWEEP_TREE,     /* an input outside the tree this signer holds for the scope, or no tree held */
    GZ_SG_E_SWEEP_PROFILE,  /* the profile derived from the held tree is not INTERIM */
    GZ_SG_E_SWEEP_LEAF,     /* an input not spendable by the host-only timeout leaf or the spare's CSV leaf */
    GZ_SG_E_SWEEP_SEQ,      /* a sequence breaks check 5 */
    GZ_SG_E_SWEEP_LOCK,     /* the lock time breaks check 6 */
    GZ_SG_E_SWEEP_DEST,     /* the index is not below the cap (D38), or differs from the scope's pin */
    GZ_SG_E_SECRET,         /* a per-commitment secret that is not a scalar, or not of its point (channel.md 3.3);
                               a member commitment n not on the member's point for n */
    GZ_SG_E_OUTPOINT,       /* CH-1: a channel signature on any outpoint but the one derived from the held leaf */
    GZ_SG_E_NUMBER,         /* CN-8, CN-13: a commitment number at or below one completed, or a second txid for one signed */
    GZ_SG_E_PSIG,           /* the other side's partial signature does not verify (CN-8): nothing completed, no nonce used */
    GZ_SG_E_HOLD,           /* TH-1 to TH-4 (docs/notes/d2-open.md 7): no tree hold for the scope, a bind outside it,
                               or a hold whose terms, proposal or tree the signer cannot build and verify itself */
    GZ_SG_E_INDEX,          /* d2-open.md 4.1 (B9-4): a channel index c not recorded for the caller's scope, or
                               one recorded for another scope; nothing of c is derived */
    GZ_SG_E_CLAIM,          /* CLAIM-SAFETY SG-1, SG-2: a host HTLC-timeout of a payment to the member whose
                               nSequence is not the D of the terms this signer holds, a claim rung outside its
                               checks, or a round whose terms carry no D within its bounds (terms.md 9) */
    GZ_SG_E_AX_FAMILY,      /* RULE-SG:AX_REGISTERED (spec/safety-rule.md 3b, AX-R1): an automatic pre-signed
                               spend whose family is not in the register compiled in (gazpacho/autospend.h)
                               with code behind it; nothing signed */
    GZ_SG_E_NOT_YET = 100,  /* stage 1 only: the operation lands in step S4 */
    GZ_SG_E_LIMIT = 103     /* signer-process.md 5.1: a limit the signer keeps would be exceeded (A5: a channel
                               state above the member's capacity or the balance cap); nothing signed */
} gz_sg_err_t;

/* ---- 2.1 shape ---- */
typedef struct gz_signer gz_signer_t;   /* opaque; gz_signer_size() bytes of the caller's memory */

typedef enum { GZ_SG_ROLE_HOST = 1, GZ_SG_ROLE_MEMBER = 2 } gz_sg_role_t;

/* The seed source (PR #53's gzp_seed_source_t, the same shape): fills `out`
 * with the 64-byte BIP 39 seed and returns 1, or returns anything else when
 * there is none (storage locked). The signer wipes `out` itself. */
typedef struct {
    int (*seed)(void *ctx, uint8_t out[64]);
    void *ctx;
} gz_sg_seed_source_t;

typedef struct {
    /* Made with secp256k1_context_create(SECP256K1_CONTEXT_NONE) and
     * randomised by the caller; required (non-NULL) but not used at all:
     * since row 170's decision (signer-process.md 9, option (c); S1-A A1a)
     * gz_signer_init makes the signer's own context in the signer's memory,
     * randomised from the random port, with an illegal-argument callback that
     * counts and refuses the request (gz_sg_illegal_callbacks). */
    const secp256k1_context *secp;
    gz_sg_role_t role;              /* fixed per data folder */
    gzw_network network;            /* testnet3, testnet4, signet or regtest; never mainnet */
    uint32_t epoch;                 /* the restore epoch (safety rule C12, R3) */
    int frozen;                     /* 1: restore freeze, no per-lobby key is derived */
    gz_sg_seed_source_t seed;
    gz_random_port_t random;        /* aux_rand of every signature: 32 bytes, GZ_RANDOM_SECRET */
    /* The highest fee rate the signer ever pays, sat/kvB: 1 to
     * GZ_SG_FEERATE_HARD_MAX. Set by the program from its own policy, never
     * from a request (review A of #71, M3); fund_plan, fund_adopt and
     * fund_spend_back use it as the ceiling. */
    uint64_t max_feerate;
    /* host_sweep's sweep ceiling, sat/kvB (signer.md 2.3, check 10): 0 means
     * GZ_SG_SWEEP_CEILING_DEFAULT; at most GZ_SG_FEERATE_HARD_MAX. A signer
     * setting from the program's own policy, never passed by a caller. */
    uint64_t sweep_ceiling;
    /* host_sweep's absolute bound on the destination index (check 8): 0 means
     * GZ_SG_SWEEP_INDEX_CAP_DEFAULT; at most GZ_SG_INDEX_LIMIT. Fixed when the
     * signer starts, so a sweep's caller cannot raise it: it limits how far
     * past the receive mark a sweep can pay even when the program's reported
     * mark and its journalled pin are wrong (review A of #155, M1). */
    uint32_t sweep_index_cap;
    /* The wall clock (now_ms only), for round_open's tip ceiling on signet
     * and testnet (signer-process.md 5.11 C5): at most one block a minute
     * since the network's genesis. Without it a member's round_open is
     * refused there (fail closed); regtest has no ceiling. */
    gz_clock_port_t clock;
    /* Purpose 0x0612, the member's sweep of its own delayed outputs
     * (signer_channel.h, gz_sg_ch_sweep; OFF: the shipped library refuses
     * the purpose, so nothing reads these two there). The sweep ceiling,
     * sat/kvB: 0 means GZ_SG_MSWEEP_CEILING_DEFAULT; at most
     * GZ_SG_MSWEEP_CEILING_HARD_MAX. The absolute fee limit of one sweep,
     * sat: 0 means GZ_SG_MSWEEP_FEE_DEFAULT; at most
     * GZ_SG_MSWEEP_FEE_HARD_MAX. Signer settings, fixed when the signer
     * starts, never passed by a caller; the bounds are compiled in, so a
     * program that starts the signer cannot set either above them. */
    uint64_t msweep_ceiling;
    uint64_t msweep_fee_max;
} gz_sg_config_t;

/* Purpose 0x0612's limits (D-sweeps2-3, [OPTIONS]): the sweep ceiling's
 * default is the wallet's own rate ceiling on signet (50 sat/vB,
 * gz_xsw_params_signet) and its bound 1,000 sat/vB; the absolute fee limit's
 * default is the absolute fee cap's (GZ_FC_DEFAULT_SAT, 10,000 sat) and its
 * bound ten times that. The absolute limit is the one that holds whatever
 * the sweep's size. Neither setting is the worst case: the limits compiled
 * into the check itself (exit_sweep.h, THE FEE LIMITS COMPILED IN: 7,000
 * sat an input, a quarter of the swept value, 63,000 sat for all the sweeps
 * of one channel) hold whatever these are set to. */
/* The destination index of purpose 0x0612 is below GZ_SG_MSWEEP_INDEX_MAX
 * whatever sweep_index_cap was set to at the start: the setting can lower
 * the limit, never raise it (review of #410: a signer started with the cap
 * at 2^31 paid receive index 0x7ffffff0). */
#define GZ_SG_MSWEEP_INDEX_MAX 1000u
#define GZ_SG_MSWEEP_CEILING_DEFAULT 50000u
#define GZ_SG_MSWEEP_CEILING_HARD_MAX 1000000u
#define GZ_SG_MSWEEP_FEE_DEFAULT 10000u
#define GZ_SG_MSWEEP_FEE_HARD_MAX 100000u

/* The bound on max_feerate: 5 sat/vB, fifty times the owner's 0.1 sat/vB. */
#define GZ_SG_FEERATE_HARD_MAX 5000u

/* Bytes the caller allocates for one signer. The signer's own libsecp256k1
 * context lives inside these bytes and its callback points at them (row
 * 170): once gz_signer_init has run, the state must never be moved or
 * copied to another address and used there. */
size_t gz_signer_size(void);
/* Make a signer in `mem` (`size` >= gz_signer_size(), suitably aligned, as
 * malloc returns, in pages the program locks or marks MADV_DONTDUMP:
 * signer.md 7.3). Takes nothing from the seed source yet. A refused init
 * leaves `mem` as it was. */
gz_sg_err_t gz_signer_init(gz_signer_t *mem, size_t size, const gz_sg_config_t *cfg);
/* Wipe every key and every byte of the signer. It must be made again with
 * gz_signer_init before any other use. */
void gz_signer_wipe(gz_signer_t *sg);

/* ---- 2.2 common inputs ---- */
#define GZ_SG_MAX_SLOTS 32           /* GZP_KEYS_MAX_SLOTS: open and closing slots */
#define GZ_SG_INDEX_LIMIT 0x80000000u

typedef struct {                     /* a slot, as the node part names it */
    uint8_t scope[32];               /* the lobby id: TH("gazpacho/terms/outer", outer) */
    /* key_index is i, the pair's contribution index (core/node's
     * s->key_index), never the journalled i + 1: the contribution key is at i
     * and the factory key at i + 1. */
    uint32_t epoch, key_index;
} gz_sg_slot_t;

typedef enum {                       /* which of the slot's keys, or the host's */
    GZ_SG_KEY_HOST = 1,              /* the host's long-term key (host only) */
    GZ_SG_KEY_CONTRIBUTION,          /* the member's per-lobby key (member only) */
    GZ_SG_KEY_FACTORY,               /* the slot's factory key (both); signs no message */
    GZ_SG_KEY_WALLET                 /* BIP 86 wallet keys: for the tables only; no message operation takes it */
} gz_sg_key_t;

typedef uint32_t gz_sg_round_t;      /* a round handle (2.3, round_open) */

/* ---- 3 the tables ---- */

/* 3.2 (as amended by its review, M1): 1 if `key` of a party with `role` may
 * sign an envelope of `kind`, which is exactly when spec/messages.md gives
 * that kind a signature (record 240) from that sender: the host 30, 32, 34,
 * 36, 64, 72, 74 and 78; a member 22, 70, 76 and 78. 0 for every other
 * combination. */
int gz_sg_kind_allowed(gz_sg_role_t role, gz_sg_key_t key, uint16_t kind);

/* 3.1, one row per key: its derivation, the BIP 340 tags it may sign
 * directly (NULL-terminated), the sighashes it may sign, whether it does
 * ECDH. A design and audit table; it holds no key. */
#define GZ_SG_SIGHASH_NONE 0u
#define GZ_SG_SIGHASH_TREE_MUSIG 1u   /* MuSig2 partials over the signer's own TapSighash, key path, SIGHASH_DEFAULT */
#define GZ_SG_SIGHASH_BIP86_KEYPATH 2u /* BIP 341 key path, SIGHASH_DEFAULT, of a held funding plan and its spend-backs */
#define GZ_SG_SIGHASH_HOST_SWEEP 4u    /* host factory key: host_sweep's script-path SIGHASH_DEFAULT (INTERIM) */
typedef struct {
    gz_sg_key_t key;
    gz_sg_role_t role;
    const char *path;                /* as in PR #53's keys.md */
    uint32_t branch;                 /* m/254315617'/net'/branch'/..., or 86 for the wallet */
    const char *const *tags;         /* BIP 340 tags it may sign, NULL-terminated; never a TapSighash */
    unsigned sighash;                /* a set of GZ_SG_SIGHASH_* bits */
    int ecdh;                        /* 1: BOLT 8 ECDH */
    int stage1;                      /* 1: an operation of stage 1 uses it */
} gz_sg_purpose_t;
const gz_sg_purpose_t *gz_sg_purposes(size_t *n);
/* 1 if `key` of a party with `role` may sign BIP 340 over a hash with `tag`. */
int gz_sg_may_sign_tag(gz_sg_role_t role, gz_sg_key_t key, const char *tag);

/* ---- the host's key ---- */

/* The host's long-term public key, m/254315617'/net'/1'/k' with k the first
 * index BIP 32 allows (0 but in its rare invalid case). Derived on first use
 * and then held for the life of the signer: the transport needs it for every
 * handshake. Host only (GZ_SG_E_KIND on a member). */
gz_sg_err_t gz_sg_host_pub(gz_signer_t *sg, uint8_t pub[33]);

/* ---- 2.3 operations: slots and gates ---- */

/* Register a slot before any operation names it.
 *   1. The epoch is current and not frozen (C12, R3)          GZ_SG_E_EPOCH
 *   2. key_index + 1 is below 2^31: both keys are hardened     GZ_SG_E_ARG
 *      indexes. Any key_index, odd or even: the node part allocates
 *      pairs (1, 2), (3, 4), ... (review A of #71, H2)
 *   3. The slot's scope is not already held                    GZ_SG_E_SLOT
 *   4. The table has room                                      GZ_SG_E_SLOT
 * A member's contribution key is m/254315617'/net'/0'/epoch'/key_index',
 * held while the slot lives; its factory key is at key_index + 1 on the
 * same branch. A host's contribution key is its long-term key, and its own
 * factory key in the lobby is m/254315617'/net'/2'/epoch'/(key_index+1)'.
 * Returns both public keys; `factory_pub` may be NULL. The factory secret is
 * not kept (stage 1 has no gate; S4 keeps it behind gate_open). */
gz_sg_err_t gz_sg_slot_add(gz_signer_t *sg, const gz_sg_slot_t *slot, uint8_t contribution_pub[33],
                           uint8_t factory_pub[33]);
/* Forget a slot and wipe its keys. Unknown scopes are ignored. */
void gz_sg_slot_drop(gz_signer_t *sg, const uint8_t scope[32]);

/* S4 (PR #52, PR #59): the AT_JOIN gate. */
gz_sg_err_t gz_sg_gate_open(gz_signer_t *sg, const uint8_t scope[32], const uint8_t digest[32],
                            uint8_t factory_pub[33]);
void gz_sg_gate_close(gz_signer_t *sg, const uint8_t scope[32]);
void gz_sg_gate_close_all(gz_signer_t *sg);
gz_sg_err_t gz_sg_seat_key(gz_signer_t *sg, const uint8_t scope[32], const uint8_t seat_key[33]);

/* ---- 2.3 operations: messages ---- */

/* Sign an envelope. The signer computes the hash itself:
 *   msg_hash = TH("gazpacho/msg", protocol || kind || scope || records)
 * (messages.md 4.3; the same code as gz_rmsg_hash) and never takes a digest.
 *   1. `key` matches the role: HOST only on a host, CONTRIBUTION only on a
 *      member; never FACTORY (the factory key signs no message) and never
 *      WALLET                                                  GZ_SG_E_KIND
 *   2. `kind` is in the key's row of table 3.2                 GZ_SG_E_KIND
 *   3. `len` is at most one envelope's records (65,495), or for the host's
 *      signed round kinds (64, 72, 74, 78) a reassembled message's
 *      (messages.md 5)                                         GZ_SG_E_ARG
 *   4. `records` is a well-formed record stream (messages.md 4.2: minimal
 *      BigSize, increasing types, no length past the end) of types below
 *      240: no signature record, which is the signer's to append   GZ_SG_E_ARG
 *   5. `scope` is a held slot (a member's lobby, or a lobby this host has
 *      open)                                                   GZ_SG_E_SLOT
 *   6. P-2 (signer-process.md 5.10; S1-A A1a part 2), a member's kinds
 *      that commit it, decoded and checked against the signer's own state:
 *      - 22 `ready`: a ready of the slot's lobby naming the slot's own
 *        factory key (the seat key), with the seat's own binding (BD3:
 *        TH("gazpacho/bind", scope || factory || contribution) signed by
 *        the slot's contribution key);
 *      - 76 `round_ack`: the round is open in this signer with its partial
 *        signatures made, every one of its own items has a final signature
 *        the signer verified (gz_sg_round_final; C6), and held_digest is
 *        the one of those finals                               GZ_SG_E_KIND
 *      Kinds 70 and 78 are piece A1b's.
 * Every signature draws 32 bytes of aux_rand (GZ_RANDOM_SECRET) from the
 * random port: there is no deterministic mode (decision K20; review B of
 * #71, M2). The signature is verified before it is returned. */
gz_sg_err_t gz_sg_sign_envelope(gz_signer_t *sg, gz_sg_key_t key, const uint8_t scope[32], uint16_t kind,
                                const uint8_t *records, size_t len, uint8_t sig[64]);

/* S4: the terms (host) and the binding. */
gz_sg_err_t gz_sg_sign_terms(gz_signer_t *sg, const uint8_t *outer, size_t olen, const uint8_t *current,
                             size_t clen, uint8_t outer_sig[64], uint8_t current_sig[64]);
gz_sg_err_t gz_sg_sign_binding(gz_signer_t *sg, const uint8_t scope[32], gz_sg_key_t key, uint8_t sig[64]);

/* ---- 2.3 operations: rounds (docs/notes/signer-process.md 5.4, 5.10 P-1,
 * 5.11, 5.12; S1-A piece A1a, part 1) ----
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The signer makes a round's nonces and partial signatures itself, with the
 * slot's factory key, and only for a round it checked itself first. Nothing
 * a round_open takes from the caller is trusted: the scope is recomputed
 * from the terms bytes, the host key is read from those terms, every
 * signature is verified under it, and the tree, its payouts and every item
 * of `def` are rebuilt by core/tree's rules and compared byte for byte.
 * Until piece A1a part 2 wires the program to these operations, the program
 * still signs rounds itself (core/signing's key hook): nothing here protects
 * a member against a hacked program before A3b and A4 (signer-process.md
 * 1.4, 11.1). */

#define GZ_SG_ROUNDS 8u           /* rounds open at once */
#define GZ_SG_ROUND_ITEMS (2u * GZ_SIGN_MAX_ITEMS)   /* own items of every open round together */
#define GZ_SG_RECORDS 64u         /* C7/C10 records of one signer life (5.11): full refuses every new round */
#define GZ_SG_TIP_REORG 6u        /* C5: a tip at most this far below the floor is an honest reorganisation */

/* What round_open takes (0x0201 with 5.11's inputs). The terms and the
 * proposal are bytes, as the host signed them; the funding transaction is
 * the proposal's own (gz_tree_proposal_t.funding_tx), so its txid is checked against the
 * outpoint the proposal names (C1). */
typedef struct {
    const uint8_t *propose; size_t propose_len;   /* the round_propose envelope, record 240 included */
    const uint8_t *outer; size_t outer_len;       /* the scope's outer terms record */
    const uint8_t *outer_sig;                     /* 64: the host's signature on it */
    const uint8_t *current; size_t current_len;   /* the frozen current-values record */
    const uint8_t *current_sig;                   /* 64 */
    const gz_sign_def_t *def;                     /* the program's build: compared, never used */
    const uint8_t *round_id;                      /* 32 */
    const uint8_t *host_random;                   /* 32 */
    /* A member's: its counted tip (C5, C8), checked against the signer's
     * floor and ceiling; its conditions, which can only narrow the signer's
     * own (NULL: the signer's own); and the receive index of its payout
     * script (record 64), derived here and pinned to the scope at the first
     * round (P-4; allocated by slot_add from piece A2). A host ignores them. */
    uint32_t tip;
    const gz_tree_conditions_t *cond;
    uint32_t payout_index;
} gz_sg_round_in_t;

/* Open a round on `slot` and check it before anything is held (P-1, P-1a):
 *   - a live signer, every pointer; slot of the current epoch, not frozen,
 *     held                                       GZ_SG_E_ARG, GZ_SG_E_EPOCH, GZ_SG_E_SLOT
 *   - the purpose table (P-1): 1, creation, is checked below; 4, the
 *     cooperative close, is refused on both roles until piece A1b
 *     (SP-10h)                                     GZ_SG_E_KIND
 *     every other purpose                          GZ_SG_E_ROUND
 *   - TH-1: the scope is the outer digest of `outer`, the slot's; the host
 *     key is the terms'; both terms signatures and the proposal's record 240
 *     verify under it; the proposal is of that scope    GZ_SG_E_ROUND
 *   - the role (SP-10g): on a host, the terms' host key is its own  GZ_SG_E_KIND
 *   - the tree shape (5.12): the leaf pair under spare rule 1 (record 52 = 1
 *     in a new design-2 proposal) or an INTERIM tree; any other shape, the
 *     solo tree (record 54, PR #309) included, is refused until its rows
 *     are built into the signer                    GZ_SG_E_ROUND
 *   - a member: its own ready recorded (C8a, sign_envelope kind 22) for
 *     these digests; its payout pin; the tip within [floor - 6, ceiling]
 *     (C5); then core/tree's member check in the signer's mode
 *     (gz_tree_member_check, GZ_TREE_CHECK_NO_IMPORT) on the signer's own
 *     keys and its own C7 records, twice: under the signer's own conditions
 *     and under those with `cond` merged in, both passing, so `cond` can
 *     only narrow                                  GZ_SG_E_ROUND
 *   - a host: the tree and payouts rebuilt by core/tree's rules from its
 *     own terms (P-1a, the host's steps 1, 2, 4 and 6)        GZ_SG_E_ROUND
 *   - `def` is exactly the signer's own build of the round, item by item
 *     and byte by byte (step 6); the round_id is the one the signer
 *     computes (messages.md 7.1) and the proposal's        GZ_SG_E_ROUND
 *   - C10: no other round_id has had a partial signature from this signer
 *     on the same funding outpoint, in this signer life (A4 makes it
 *     durable)                                     GZ_SG_E_ROUND
 *   - room                                         GZ_SG_E_SLOT
 * On success *handle names the round (never 0). Nothing else changes
 * until the first partial, which raises a member's tip floor to `tip`
 * (the floor only rises). */
gz_sg_err_t gz_sg_round_open(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_round_in_t *in,
                             gz_sg_round_t *handle);
/* The public nonce for item `item` of the round (one per item, ever) and
 * its attestation: BIP 340 by the contribution key (a member) or the host
 * key over TH("gazpacho/nonce", round_id || tier || index || nonce)
 * (messages.md 7.3). The secret nonce stays in the signer's memory only.
 * GZ_SG_E_ROUND: no such round, or an item this party does not sign;
 * GZ_SG_E_NONCE: a nonce was already made for it. */
gz_sg_err_t gz_sg_nonce(gz_signer_t *sg, gz_sg_round_t handle, uint16_t item, uint8_t pubnonce[66],
                        uint8_t attest_sig[64]);
/* The partial signature of item `item` with every signer's public nonce, in
 * the item's signer order (n of them, this party's own among them). The
 * secret nonce is wiped whatever happens. Before the round's first partial
 * the signer records C7/C10 (the funding outpoint, the tree digest, the
 * round_id and the funding transaction's input 0); with no room for it the
 * partial is refused (GZ_SG_E_ROUND). GZ_SG_E_NONCE: no secret nonce, or
 * its own public nonce is not the one it gave. GZ_SG_E_INTERNAL: a library
 * call failed, or the illegal-argument callback fired during the request
 * (signer-process.md 9, option (c)). The partial is verified before it
 * leaves. Row 170's flag is checked by the four round operations only, in
 * part 1 (D-s1a1-14); the other operations get it in part 2. */
gz_sg_err_t gz_sg_partial(gz_signer_t *sg, gz_sg_round_t handle, uint16_t item, const uint8_t (*nonces)[66],
                          uint8_t n, uint8_t psig[32]);
/* C6 (5.11) for P-2's kind 76: the final signature of item `item`, one of
 * this party's own in the round, verified under the item's aggregate key
 * (the signer's own build, tweaked) and its own digest, and kept with the
 * round. A round_ack is signed only once every own item has one.
 * GZ_SG_E_ROUND: no such round or own item, or the signature does not
 * verify (nothing kept). A second, identical final is accepted. */
gz_sg_err_t gz_sg_round_final(gz_signer_t *sg, gz_sg_round_t handle, uint16_t item, const uint8_t final_sig[64]);
/* Forget the round and wipe its secret nonces. Its C7/C10 record stays. */
void gz_sg_round_close(gz_signer_t *sg, gz_sg_round_t handle);

/* Row 170 (signer-process.md 9, option (c)): the signer's own context counts
 * every call of libsecp256k1's illegal-argument callback, for `status`. */
uint32_t gz_sg_illegal_callbacks(const gz_signer_t *sg);

/* ---- 2.3 operations: transport (S4) ---- */
gz_sg_err_t gz_sg_ecdh(gz_signer_t *sg, gz_sg_key_t key, const gz_sg_slot_t *slot, const uint8_t point[33],
                       uint8_t shared[32]);

/* ---- 2.3 operations: the on-chain wallet, host funding (S4/S5, PR #56) ---- */

/* A spent output of a plan, as the funding engine checks it. */
typedef struct {
    uint8_t txid[32];
    uint32_t vout;
    uint64_t amount;
    uint8_t script[34];
} gz_sg_prevout_t;

gz_sg_err_t gz_sg_fund_plan(gz_signer_t *sg, const gzt_funding_request *req, const gzt_coin *coins, size_t n,
                            gzt_funding_info *info, uint8_t *unsigned_tx, size_t cap, size_t *len,
                            gz_sg_prevout_t *prev, size_t max_prev, size_t *n_prev);
gz_sg_err_t gz_sg_fund_sign(gz_signer_t *sg, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *len);
/* The spend-back: `fee` must be at most gz_sg_spend_back_fee_cap() of the
 * held plan, computed from the plan's own fee and size, never the caller's. */
gz_sg_err_t gz_sg_fund_spend_back(gz_signer_t *sg, const uint8_t txid[32], uint32_t input, uint64_t fee,
                                  uint8_t *out, size_t cap, size_t *len);
gz_sg_err_t gz_sg_fund_adopt(gz_signer_t *sg, const uint8_t *unsigned_tx, size_t len, const uint8_t txid[32],
                             const uint8_t funding_script[34], uint64_t amount);
void gz_sg_fund_release(gz_signer_t *sg, const uint8_t txid[32]);

/* The spend-back's fee cap (signer.md 2.3, fund_spend_back check 3; review
 * B of #56, M-3). The engine's ladder is: level 0, the ordinary rate when
 * the funding was never seen; level 1, the smallest fee that replaces the
 * funding with Core 29.1's increment (100 sat/kvB); level 2, the same with
 * Core 28.x and 29.0's increment (1,000 sat/kvB). A cap of "ceiling x vsize"
 * refuses level 2 (127 sat against 111 on the 111 vB spend-back of a 16 sat,
 * 154 vB funding), so the cap is the larger of
 *   - the ceiling rate on the spend-back's size: ceil(ceiling x vsize / 1000);
 *   - the top of the ladder: the plan's fee plus ceil(GZ_SG_INCREMENTAL_HIGH
 *     x vsize / 1000), raised if needed to one satoshi above the plan's own
 *     rate on the spend-back's size (Core's rule 6: plan_fee x vsize /
 *     plan_vsize + 1).
 * `plan_fee` and `plan_vsize` are the held plan's, computed by the signer
 * from the plan it built or adopted (inputs minus outputs; its own size).
 * The ceiling is the signer's own max_feerate, read from `sg`: no caller
 * chooses it (review B of #71, M1). Rates are sat/kvB, sizes vbytes.
 * Fails closed: returns 0, which refuses every fee, when `sg` is not a live
 * signer, for an out-of-range input (a size of 0 or above 4,000,000 vB, a
 * fee above 21 million BTC), and when `plan_fee` is above the ceiling on the
 * plan's own size, ceil(max_feerate x plan_vsize / 1000): such a plan was
 * never one the signer built or adopted, so the cap is bounded by the policy
 * alone. */
#define GZ_SG_INCREMENTAL_HIGH 1000u
uint64_t gz_sg_spend_back_fee_cap(const gz_signer_t *sg, uint64_t plan_fee, uint64_t plan_vsize,
                                  uint64_t spend_back_vsize);

/* ---- 2.3 operations: the host's timeout sweep (Slice 1.5, P5, INTERIM) ----
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The signer signs a sweep of the timed-out outputs of a hosted factory only
 * against the tree it holds itself for that scope (gz_sg_sweep_hold), never
 * a tree, an amount or a script the sweep's caller supplies. */

#define GZ_SG_SWEEP_MAX_IN 32u             /* inputs of one sweep (check 4) */
#define GZ_SG_SWEEP_MAX_TREES 8u           /* trees held at once; a hold beyond is refused */
#define GZ_SG_SWEEP_NO_PIN 0xffffffffu     /* no destination index pinned for the scope yet */
#define GZ_SG_SWEEP_GAP 20u                /* D38: the index is below the reported mark + 20 */
#define GZ_SG_SWEEP_CEILING_DEFAULT 1000u  /* sat/kvB */
#define GZ_SG_SWEEP_INDEX_CAP_DEFAULT 1000u /* the destination index is below this, whatever the mark */
#define GZ_SG_SWEEP_DUST 330u              /* the P2TR dust limit, sat */
#define GZ_SG_SWEEP_MAX_FEE_PCT 5u         /* the fee is at most 5% of the value swept */

/* One input of a sweep, as the program names it: an outpoint and its
 * sequence only. No amount, no script, no tree. */
typedef struct {
    uint8_t txid[32];                  /* internal byte order */
    uint32_t vout;
    uint32_t sequence;
} gz_sg_sweep_in_t;

/* Hold the tree of a hosted factory for its later sweep. Called once per
 * scope, when the host signs the tree (the creation round), and again after
 * every restart with the index the program journalled at the scope's first
 * sweep (`pin`, or GZ_SG_SWEEP_NO_PIN). Until step S4 the signer does not
 * make the tree's partial signatures itself, so it cannot record the tree
 * then; instead it REBUILDS the complete tree here, by core/tree's own rules
 * (gz_tree_build, with its own MuSig2 key aggregation), from the factory's
 * terms, and holds only what it built (review A of #155, H1; DEVIATION,
 * docs/notes/signer.md 2.3). `tree` is the program's copy, compared with the
 * rebuild and never read for anything else.
 *   1. A live host signer (GZ_SG_E_KIND on a member), the current epoch
 *      (GZ_SG_E_EPOCH) and a held slot with that scope, epoch and key_index
 *      (GZ_SG_E_SLOT); `terms` with its keys and levels, `tree`, and `pin`
 *      below the signer's sweep_index_cap or GZ_SG_SWEEP_NO_PIN  GZ_SG_E_ARG
 *   2. No tree held for the scope already: one tree per scope, C10
 *                                                              GZ_SG_E_SWEEP_TREE
 *   3. Room: at most GZ_SG_SWEEP_MAX_TREES                     GZ_SG_E_SLOT
 *   4. The factory is this slot's: participant 0 of `terms` is the slot's
 *      own factory key, derived here                          GZ_SG_E_SWEEP_TREE
 *   5. The terms build a complete tree (gz_tree_build): every transaction
 *      from the funding outpoint down to every member's leaf, the funding
 *      output being the MuSig2 key of every participant, this signer's
 *      included                                                GZ_SG_E_SWEEP_TREE
 *   6. `tree` is exactly that tree: the same member count, node count and
 *      every node's unsigned transaction byte for byte. A partial tree, a
 *      tree of other terms or changed bytes are refused       GZ_SG_E_SWEEP_TREE
 * It keeps, from ITS OWN rebuild, for every output of every tree
 * transaction, the outpoint, the amount and, where the output's script is
 * exactly the one rebuilt from the slot's own factory key and a timelock (the
 * node's cltv for a child or channel output, the leaf's spare delay for the
 * spare), the internal key and that timelock. The profile is derived from
 * the same complete tree (safety-rule.md 12, H15): INTERIM when every input
 * below the root spends a host-only CLTV leaf and every output is a child's
 * input, a leaf's channel or spare with the host's leaf, or a P2A anchor.
 * Anything else is a payout: the tree is held but refused at every sweep
 * (GZ_SG_E_SWEEP_PROFILE). gz_sg_slot_drop forgets and wipes it. */
gz_sg_err_t gz_sg_sweep_hold(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_tree_build_in_t *terms,
                             const gz_tree_t *tree, uint32_t pin);

/* The destination index pinned for the scope (GZ_SG_SWEEP_NO_PIN when none),
 * for a program restored without its journal record (exit.md 6.8, "The
 * sweep destination"). GZ_SG_E_NOT_YET when no tree is held. */
gz_sg_err_t gz_sg_sweep_pin(gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t *index);

/* Sign the host's sweep of timed-out outputs of the tree held for `slot`
 * (docs/notes/signer.md 2.3; spec/exit.md 6.8, "The host's transactions").
 * The signer builds the transaction itself and refuses, before any
 * signature, unless every check holds:
 *   - a live host signer, the current epoch, the held slot   GZ_SG_E_ARG,
 *                                                              GZ_SG_E_KIND, GZ_SG_E_EPOCH, GZ_SG_E_SLOT
 *   4. 1 to GZ_SG_SWEEP_MAX_IN inputs, no outpoint twice      GZ_SG_E_ARG
 *   1. a tree is held for the scope (GZ_SG_E_NOT_YET until one is: never
 *      a tree the caller supplies), and every input is an output of it;
 *      amounts and scripts are the held tree's                GZ_SG_E_SWEEP_TREE
 *   2. the held tree's profile is INTERIM                      GZ_SG_E_SWEEP_PROFILE
 *   3. every input is spendable by the host-only CLTV leaf or the spare's
 *      CSV leaf, rebuilt here from the slot's own factory key  GZ_SG_E_SWEEP_LEAF
 *   5. a spare input's sequence is its delay exactly; a CLTV input's is
 *      below 0xffffffff with bit 31 set                        GZ_SG_E_SWEEP_SEQ
 *   6. `locktime` is a height (below 500,000,000) equal to the largest cltv
 *      of the CLTV inputs, or 0 when there are none           GZ_SG_E_SWEEP_LOCK
 *   7. version 3, set here
 *   8. exactly one output, the BIP 86 key-path script of m/86'/coin'/0'/0/
 *      wallet_index, derived here from the seed. The index is below the
 *      signer's own sweep_index_cap, below `reported_mark` +
 *      GZ_SG_SWEEP_GAP (DEVIATION D38: this signer stage cannot read the
 *      receive mark from storage, so the program reports it), and equals
 *      the index pinned for the scope, if any; the first signature for a
 *      scope pins it                                          GZ_SG_E_SWEEP_DEST
 *   9. SIGHASH_DEFAULT only, set here; 64-byte signatures
 *  10. the fee: fee <= ceil(sweep_ceiling x vsize / 1000), vsize computed
 *      from the bytes built here with 64-byte signatures; fee x 100 <= 5 x
 *      the value swept (from the held tree); the output, value swept - fee,
 *      at least GZ_SG_SWEEP_DUST                               GZ_SG_E_FEE
 * Then each input is signed with BIP 340 (fresh aux_rand) by the slot's
 * factory key over its BIP 341 script-path sighash, verified, and the
 * signed transaction is written to `out` (witness: signature, leaf script,
 * control block). `cap` too small is GZ_SG_E_ARG. On any refusal `out` and
 * `len` are zeroed and the signer is unchanged. */
gz_sg_err_t gz_sg_host_sweep(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_sweep_in_t *inputs, size_t n,
                             uint32_t locktime, uint32_t wallet_index, uint32_t reported_mark, uint64_t fee,
                             uint8_t *out, size_t cap, size_t *len);

/* The preview of a host sweep (spec/local-api.md 15.6; P5 build step 6,
 * TENTATIVE 2026-12-08): every check of gz_sg_host_sweep and the same build,
 * then the transaction id and the virtual size (64-byte signatures counted),
 * WITHOUT any signature and without pinning the index: a preview takes
 * nothing. The txid does not cover the witness, so the sweep signed later
 * with the same arguments has this txid. On any refusal txid and vsize are
 * zeroed. */
gz_sg_err_t gz_sg_host_sweep_preview(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_sweep_in_t *inputs,
                                     size_t n, uint32_t locktime, uint32_t wallet_index, uint32_t reported_mark,
                                     uint64_t fee, uint8_t txid[32], uint64_t *vsize);

#ifdef GZ_SOLO_TEST_BUILD
/* The mark of the test builds' own copy of the signer (docs/design-2026-12/SOLO-SWITCHES.md 7, D-switch1-3 (b)):
 * the builder version that copy signs under, 3. The library of the programs people install has no such function,
 * so a test program that means the copy does not link against it. */
uint32_t gz_sg_solo_copy(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_SIGNER_H */

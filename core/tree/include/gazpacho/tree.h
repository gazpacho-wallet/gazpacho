/* The factory tree from signed lobby terms, and the creation checks.
 *
 *   spec/terms.md section 4        the split rule, D, each transaction's fee,
 *                                  the funding amount R(root)
 *   spec/signing-round.md 4.1, 13  the builder's inputs and order (advanceless:
 *                                  every interior level fixed, one member per
 *                                  pseudo-Spilman leaf, owner decision 9)
 *   spec/safety-rule.md 3, 10      checks C1 to C11 for a member, H1 for the host
 *   spec/exit.md 4.1 to 4.4        timeouts on a path, leave_by, the signing-time check
 *   spec/messages.md 7.1, 7.9, 7.12  round identifier, refusal reasons, tree digest
 *
 * Pure C11 like the rest of the core: no allocation, no input or output, no
 * global state, and the compiled library passes tools/check-core-isolation.sh.
 * Elliptic-curve work (MuSig2 key aggregation, taproot tweaks, BIP 340
 * verification) goes through gz_tree_crypto_t, supplied by the embedding;
 * core/tree/import provides one on the pinned secp256k1-zkp, together with
 * the build through the imported SuperScalar code that signing-round.md
 * section 13 requires.
 *
 * TWO BUILDS, ONE TREE. The member builds the tree twice: here, from the
 * rules written out in the specifications (gz_tree_build), and through the
 * imported builder (core/tree/import). gz_tree_member_check refuses unless
 * the two agree byte for byte on every transaction, so a defect in either is
 * a refusal, never a signature. */
#ifndef GAZPACHO_TREE_H
#define GAZPACHO_TREE_H

#include "gazpacho/terms.h"
#include "gazpacho/rules_ids.h"

#include <stddef.h>
#include <stdint.h>

/* Bounds. 256 members: signing-round.md section 12 (the import's layer
 * counter is written out of bounds from 257 members on). */
#define GZ_TREE_MAX_MEMBERS   256
#define GZ_TREE_MAX_NODES     800      /* at most 3 per member (binary interior + leaf pair) */
#define GZ_TREE_MAX_OUTPUTS   16       /* 15 children and the anchor */
#define GZ_TREE_MAX_TX        720      /* 64 + 43 x 15 = 709 bytes at most (15 children and the anchor) */
#define GZ_TREE_MAX_DEPTH     32       /* deeper than any valid tree of 256 members */
#define GZ_TREE_MAX_LEVELS    8        /* the import reads at most 8 arity entries */
#define GZ_TREE_ANCHOR_SAT    240      /* ANCHOR_OUTPUT_AMOUNT, channel.h:19 */
#define GZ_TREE_DUST_SAT      546      /* CHANNEL_DUST_LIMIT_SATS, channel.h:17 */
#define GZ_TREE_TIMEOUT_STEP  5        /* TIMEOUT_STEP_BLOCKS, factory.c:1803 */
#define GZ_TREE_LSTOCK_DEFAULT 144     /* L_STOCK_CSV_DEFAULT_BLOCKS, factory.h:59 */
#define GZ_TREE_TX_VERSION    3        /* FACTORY_TREE_TX_VERSION, factory.h:48: TRUC (BIP 431) */
#define GZ_TREE_FEE_MAX_SAT   2100000000000000ull   /* FEE_MAX_SATS, fee.h:33 */
#define GZ_TREE_FEE_INVALID   UINT64_MAX            /* FEE_INVALID, fee.h:35 */
#define GZ_TREE_SLICE1_STEP   144      /* signing-round.md 4.1: layer step, fixed in Slice 1 */
#define GZ_TREE_SLICE1_STATES 4        /* and states per layer */

/* ---------------------------------------------------------------- crypto */

/* Elliptic-curve operations the core cannot do itself. Every function returns
 * 1 on success and 0 on any failure (an invalid key, a failed check). */
typedef struct gz_tree_crypto {
    void *ctx;
    /* 1 if `pub` is a valid compressed point (prefix 2 or 3, on the curve). */
    int (*point_valid)(void *ctx, const uint8_t pub[33]);
    /* BIP 340 verification of `sig` over `msg` under the x coordinate of `pub`. */
    int (*verify)(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64]);
    /* BIP 327 KeyAgg of the keys first, rest[0], ..., rest[n_rest - 1], in that
     * order (no sorting), then the BIP 341 tweak t = TH("TapTweak", P || m)
     * (or TH("TapTweak", P) when merkle is NULL). Writes the untweaked x-only
     * aggregate P and the x-only output key Q = P + tG. */
    int (*agg_tweak)(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest,
                     const uint8_t *merkle, uint8_t internal[32], uint8_t output[32]);
} gz_tree_crypto_t;

/* ---------------------------------------------------------- shape rules */

/* The level list `interior || leaf_kind` of a shape entry (terms.md 4.1).
 * Returns its length. */
size_t gz_tree_levels(const gz_shape_entry_t *e, uint8_t levels[GZ_TREE_MAX_LEVELS]);
/* The first entry with max_members >= n, or NULL. */
const gz_shape_entry_t *gz_tree_shape_for(const gz_terms_outer_t *t, uint32_t n_members);

/* terms.md 4.2's split rule. Writes each member's leaf depth (member order)
 * and returns 1; returns 0 if a node at an interior depth would hold m <= a
 * members (a multi-member or non-pseudo-Spilman leaf). */
int gz_tree_split(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint8_t *depths);

/* Signed virtual size of a tree transaction with k P2TR outputs and the
 * anchor (BIP 141): ceil((4 (64 + 43 k) + 2 + 66) / 4). */
uint32_t gz_tree_vsize(uint32_t k);
/* The fee such a transaction pays at `feerate` satoshis per 1,000 vbytes:
 * ceil(feerate x gz_tree_vsize(k) / 1000), every transaction for its own
 * exact size (the import's factory_tree_tx_fee and fee_at_rate). 0 at rate
 * 0; GZ_TREE_FEE_INVALID when the fee would pass GZ_TREE_FEE_MAX_SAT. */
uint64_t gz_tree_fee(uint64_t feerate, uint32_t k);
/* The value of the anchor on every tree transaction: 240, or 0 at fee rate 0
 * (the import's factory_tree_anchor_sats; the terms do not allow rate 0). */
uint64_t gz_tree_anchor(uint64_t feerate);

/* Everything terms.md section 4.2 derives for n members. */
typedef struct {
    uint32_t n_members;
    uint8_t levels[GZ_TREE_MAX_LEVELS];
    size_t n_levels;
    uint8_t D;                  /* fixed_levels: the depth of the deepest leaf */
    uint32_t max_children;      /* of any tree transaction (2 at least: the leaf's state) */
    uint32_t V;                 /* largest signed vsize */
    uint32_t tree_feerate;      /* the terms' rate, satoshis per 1,000 vbytes */
    uint64_t funding_amount;    /* R(root) */
    uint8_t depth[GZ_TREE_MAX_MEMBERS];   /* each member's leaf depth */
    /* B0-3 (terms.md 4.2a): the spare rule the funding was computed under,
     * and every member's capacity input c (channel_sat, + P(R) under D2). */
    uint8_t spare_rule;
    uint64_t capacity;
    /* solo-2 (terms.md 4.2b): GZ_TREE_LEAF_FORM_SOLO when funding_amount is
     * R_S(root) of the solo tree (gz_tree_params_solo); 0 otherwise. */
    uint8_t leaf_form;
} gz_tree_params_t;

typedef enum {
    GZ_TREE_P_OK = 0,
    GZ_TREE_P_COUNT,            /* n below 3 or above GZ_TREE_MAX_MEMBERS */
    GZ_TREE_P_NO_SHAPE,         /* no entry covers n */
    GZ_TREE_P_SPLIT,            /* the entry makes a leaf with more than one member */
    GZ_TREE_P_OVERFLOW,         /* R(root) does not fit 64 bits; under spare rule 1, c or R1(root)
                                   above 2,100,000,000,000,000 (terms.md 4.2a bounds) */
    GZ_TREE_P_RULE              /* a spare rule other than 0 or 1, or rule 1 outside design 2 */
} gz_tree_p_err_t;
gz_tree_p_err_t gz_tree_params(const gz_terms_outer_t *t, uint32_t n_members, gz_tree_params_t *p);
/* The same under a tree profile (GZ_TREE_PROFILE_*, 0 = INTERIM). Under D2
 * every member's capacity passed to the builder is channel_sat + P(R)
 * (terms.md 4.2's design-2 R(leaf), 4.4), so R(root) grows by it;
 * gz_tree_params is this with INTERIM. */
gz_tree_p_err_t gz_tree_params_profile(const gz_terms_outer_t *t, uint32_t n_members, uint8_t profile,
                                       gz_tree_params_t *p);

/* ---------------------------------------- the spare rules (terms.md 4.2a) */

/* Spare rule 0: the import's half split (terms.md 4.2), for INTERIM trees and
 * design-2 factories saved before rule 1 (MT-55). Spare rule 1 (B0-3): every
 * leaf's spare exactly S_min(R), every channel exactly c, the tree sized
 * bottom-up; design 2 only. 0 in a zeroed struct is rule 0, so a caller that
 * sets nothing builds what it built before. */
#define GZ_TREE_SPARE_RULE_0    0
#define GZ_TREE_SPARE_RULE_1    1
/* The import's capacity bound (factory_set_member_capacities) and rule 1's
 * bound on c and R1(root) (terms.md 4.2a "Bounds"). */
#define GZ_TREE_CAPACITY_MAX    2100000000000000ull
/* S_min(R) = P(R) + 546 (terms.md 4.2a): 799 at 100 sat/kvB. GZ_TREE_FEE_INVALID
 * if R has no payable fee. */
uint64_t gz_tree_spare_min(uint64_t feerate);
/* gz_tree_params_profile under a spare rule. Rule 1 needs the D2 profile
 * (else GZ_TREE_P_RULE); its funding_amount is R1(root) of terms.md 4.2a,
 * refused (GZ_TREE_P_OVERFLOW) when c or R1(root) is above
 * GZ_TREE_CAPACITY_MAX. gz_tree_params_profile is this with rule 0. */
gz_tree_p_err_t gz_tree_params_rule(const gz_terms_outer_t *t, uint32_t n_members, uint8_t profile,
                                    uint8_t spare_rule, gz_tree_params_t *p);
/* R1(root) of terms.md 4.2a for given levels, member count, capacity c,
 * stock S and rate: R1(leaf) = c + S + fee(1) + 240 + fee(2) + 240,
 * R1(node) = the sum of R1(child) + fee(k) + 240. Returns 0 on an invalid
 * split, a rate with no payable fee, or a sum above GZ_TREE_CAPACITY_MAX. */
int gz_tree_requirement_r1(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint64_t capacity,
                           uint64_t stock, uint64_t feerate, uint64_t *out);
/* ------------------------------------ the solo tree (terms.md 4.2b; solo-2)
 *
 * Built on tentative owner decisions (2026-12-07). Every new design-2
 * factory, once the switch (solo-6) is in: the split rule of 4.2, where a
 * one-member position under the leaf kind is a CHANNEL OUTPUT of its parent
 * (CN-2's script, KeyAgg(host, member) BIP 86) of exactly c = channel_sat +
 * P(R); every output into a node exactly that node's R_S; the funding
 * R_S(root). No leaf kickoff, leaf transaction or spare. Until solo-6 none of
 * this is reached by a proposal: the member's check refuses record 54. */
/* R_S(root) for levels, n members, capacity c and rate: R_S(channel) = c,
 * R_S(node) = the sum of its children's + fee(k) + 240. 0 on an invalid split,
 * an unpayable rate, or a sum above GZ_TREE_CAPACITY_MAX. */
int gz_tree_requirement_solo(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint64_t capacity,
                             uint64_t feerate, uint64_t *out);
/* gz_tree_params_profile(D2) for the solo tree: the same shape, D and c; the
 * funding R_S(root); leaf_form SOLO. */
gz_tree_p_err_t gz_tree_params_solo(const gz_terms_outer_t *t, uint32_t n_members, gz_tree_params_t *p);
/* terms.md 4.2b's receipt floor for ONE member count, evaluated exactly at
 * `feerate` (never interpolated: acceptance is not monotone in the rate):
 * c = channel_sat + P(R) <= 2.1e15; c' = c - 546 - fee(1) - fee(2) - 480 >= 546
 * (each subtraction checked); R_S(root) at least the import's minimum
 * 2 (2n - 1) (fee(1) + 240) + 1,092 n and at most 2.1e15. 1 if all hold. n may
 * be 2 here (E1's illustration); the lobby check runs 3 to min(target, 230). */
int gz_tree_solo_floor_ok(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint64_t channel_sat,
                          uint64_t feerate);
/* c' of the prefix check (signing-round.md 13a): the capacity the import is
 * given so that its leaf pair under each one-member position is exactly a
 * channel of c: c - 546 - fee(1) - fee(2) - 480 (99,197 at T1). 0 if any
 * subtraction would underflow or the result is below 546. */
uint64_t gz_tree_solo_import_capacity(uint64_t capacity, uint64_t feerate);

/* The number of tree transactions the rules build for the parameters' members (gz_tree_build's n_nodes). */
uint32_t gz_tree_node_count(const gz_tree_params_t *p);
/* B0-2: the items of the creation round for those members under a tree
 * profile: T = gz_tree_node_count; under D2 2T + 2n (T transactions; the
 * distribution, T - 1 tree and kickoff payouts, n channel and n spare
 * payouts: gz_tree_payouts' count, the spare counted always); else T. 0 for
 * an empty tree. */
uint32_t gz_tree_item_count(const gz_tree_params_t *p, uint8_t profile);
/* R(root) for given levels, member count, channel and fee rate in satoshis
 * per 1,000 vbytes (anchors on). Returns 0 on overflow, a fee that cannot be
 * paid or an invalid split, else 1. */
int gz_tree_requirement(const uint8_t *levels, size_t n_levels, uint32_t n_members,
                        uint64_t channel_sat, uint64_t feerate, uint64_t *out);

/* exit.md 4.2 vector X2: the member's leaf depth and the number of P2TR
 * outputs of each tree transaction on its path, root first (d fixed
 * kickoffs, the leaf's kickoff with 1, the leaf transaction with 2).
 * Returns the number of transactions (d + 2), or 0 for an invalid split. */
size_t gz_tree_member_path(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint32_t member,
                           uint8_t *depth, uint8_t outs[GZ_TREE_MAX_DEPTH + 2]);

/* local-api.md 16.1 `tree.path`, read only: the member's place at each level of
 * the same split as gz_tree_member_path, root first. For level k (0-based)
 * `index[k]` is which child the member's branch is (0-based), `of[k]` how many
 * children that node has, and `below[k]` how many members that child holds.
 * Returns the member's leaf depth d (the entries written), or 0 for an invalid
 * split or a member out of range. */
size_t gz_tree_member_place(const uint8_t *levels, size_t n_levels, uint32_t n_members, uint32_t member,
                            uint8_t index[GZ_TREE_MAX_DEPTH], uint8_t of[GZ_TREE_MAX_DEPTH],
                            uint32_t below[GZ_TREE_MAX_DEPTH]);

/* ---------------------------------------------------- exit arithmetic */

/* exit.md 4.3: the member's constants. Heights are signed 64-bit, so an end
 * height near zero gives negative dates rather than wrapping. */
typedef struct {
    uint32_t A;         /* confirmation allowance per transaction */
    uint32_t B;         /* burial depth */
    uint32_t M;         /* M_safe + M_lag + M_spike */
    uint32_t M_host;    /* M_safe + M_lag */
} gz_exit_consts_t;
/* A 6, B 3, M 14, M_host 8. */
#define GZ_EXIT_SIGNET_INIT { 6, 3, 14, 8 }
gz_exit_consts_t gz_exit_signet(void);

/* exit.md 4.1: the timeout height on the output that the transaction at
 * position i of a member's path spends, for a leaf at depth d. Positions:
 * 0..d-1 the fixed kickoffs (0 = root, which has none: returns 0 and sets
 * *none), d the leaf's kickoff, d+1 the leaf transaction, d+2 the commitment. */
int64_t gz_exit_path_timeout(int64_t E, uint32_t d, uint32_t i, int *none);
int64_t gz_exit_h_leaf(int64_t E, uint32_t d);                     /* E - 10 d */
int64_t gz_exit_last_safe_confirm(int64_t E, uint32_t d, const gz_exit_consts_t *c);
int64_t gz_exit_leave_by(int64_t E, uint32_t d, uint32_t n_missing, const gz_exit_consts_t *c);
int64_t gz_exit_step_due(int64_t E, uint32_t d, uint32_t i, uint32_t n_missing, const gz_exit_consts_t *c);
int64_t gz_exit_host_force_by(int64_t E, uint32_t d, uint32_t n_host, const gz_exit_consts_t *c);
/* exit.md 5.6: unlock_by while no tree step is late, and once one is. */
int64_t gz_exit_unlock_by(int64_t E, uint32_t d, uint32_t n_missing, int tree_late, const gz_exit_consts_t *c);
/* exit.md 4.3 CLOSE_ANSWER_BLOCKS (Slice 3, 2026-12-12, proposed; CH-21):
 * blocks from the tip at which the host received a close_request to the
 * confirmation of a commitment of that channel the member has not revoked.
 * Its floor, checked when the host builds a proposal and when a member
 * checks one (fail closed): at least (D + 3)A + M_host for the factory's
 * deepest leaf D, so that every member's whole path and the commitment fit.
 * 1 if `blocks` meets it. With 144 and D <= 4 it cannot fail; it guards a
 * later change of A, M_host or the constant. */
#define GZ_EXIT_CLOSE_ANSWER_BLOCKS 144u
int gz_exit_close_answer_ok(uint32_t D, const gz_exit_consts_t *c, uint32_t blocks);
/* exit.md 4.4, "Signing-time check": 1 if leave_by with all d + 3 steps
 * missing is at least funding_deadline + B + 1. */
int gz_exit_signing_check(int64_t E, uint32_t d, int64_t funding_deadline, const gz_exit_consts_t *c);

/* exit.md 5.10 (S3, 2026-12-08; register row 193; DESIGN-2-BUILD.md TM-3,
 * TM-4): the member's worst-case exit cost, what it may itself pay above
 * the pre-signed fees at a planning rate r to get what it is owed. Built on
 * tentative owner decisions (2026-12-07). For a step of signed size V_t vB
 * with its pre-signed fee f_t = ceil(R V_t / 1000), confirmed by a keyed
 * child of V_c = 111 vB:
 *   c_t(r)         = max(0, ceil(r (V_t + V_c) / 1000) - f_t)
 * and with the worst pin (EXIT-FEES 1.2: a pinner's child of up to 1,000 vB,
 * evicted at the incremental relay rate of 1 sat/vB), when the step needs a
 * bump at r (f_t / V_t below r):
 *   pin_t(r)       = ceil(r (V_t + 1000) / 1000) - f_t - 1
 *   c_t pinned     = max(c_t, pin_t + ceil(1000 x V_c / 1000))
 *   C_E(r)         = c_leaf(r) + c_channel_payout(r)   (167 and 124 vB: D2-5)
 *   C_leave(r)     = the d + 2 tree steps of the path (the commitment's own
 *                    cost is channel.md's and is not included yet)
 * d is that of the deepest path the terms' shape table allows for any member
 * count from the terms' minimum to their target (terms.md 4.1); C_leave is
 * the largest over every member of every such count. Rates in sat/kvB. */
#define GZ_EXIT_COST_CHILD_VB     111      /* V_c: the keyed child (EXIT-FEES 1.2's V_h) */
#define GZ_EXIT_COST_PIN_VB       1000     /* TRUC's largest child: the pinner's */
#define GZ_EXIT_COST_INCREMENTAL  1000     /* sat/kvB: EXIT-FEES 1.2's incremental relay rate */
#define GZ_EXIT_PLANNING_DEFAULT  10000    /* r by default: 10 sat/vB (terms.md 9) */
#define GZ_EXIT_PLANNING_MAX      100000000u   /* r at most 100,000 sat/vB */
typedef struct {
    uint64_t capacity_sat;      /* channel_sat: what the member is paid at E at least */
    uint32_t exit_fee_rate;     /* R, the terms' rate (term 32) */
    uint64_t planning_feerate;  /* r */
    uint8_t depth;              /* d of the deepest path */
    uint64_t host_prepaid_sat;  /* the pre-signed tree fees on the costliest path (exit.md 5.9's last column) */
    uint64_t at_end_date_sat, at_end_date_pinned_sat;   /* C_E */
    uint64_t leave_alone_sat, leave_alone_pinned_sat;   /* C_leave, without the commitment */
} gz_exit_cost_t;
/* c_t(r) of one step of `vsize` vB at R; with `pinned`, the evicting child's. */
uint64_t gz_exit_step_cost(uint64_t R, uint64_t r, uint32_t vsize, int pinned);
/* The figures for terms `o` at r (0: GZ_EXIT_PLANNING_DEFAULT). 1, or 0 with
 * *out zeroed if no member count of the terms gives a tree, R or r is out of
 * bounds (R 0 or above 1,000,000; r above GZ_EXIT_PLANNING_MAX). */
int gz_exit_cost(const gz_terms_outer_t *o, uint64_t r, gz_exit_cost_t *out);
/* Solo tree, piece 5 (exit.md 5.10a; SOLO-TREE.md 6 solo-5): the figures
 * for a factory of leaf form `form`. GZ_TREE_LEAF_FORM_PAIR is gz_exit_cost
 * exactly. GZ_TREE_LEAF_FORM_SOLO: the counts gz_tree_params_solo builds;
 *   C_E(r)     = c_channel_payout(r) alone (124 vB), 5.10a's c_t: 0 while the
 *                anchor-only child reaches r (gz_exit_cost_bump);
 *   C_leave(r) = the d tree transactions of the path (two fewer steps than
 *                the leaf pair's d + 2: no leaf kickoff, no leaf transaction),
 *                each 5.10a's c_t; the pinned figures are 5.10's pin on the
 *                same steps (D-solo5-2). host_prepaid_sat over those d steps.
 * Any other form: 0 with *out zeroed. Display and terms.md 9's comparison
 * only; until the switch (solo-6) nothing calls it with the solo form for a
 * real factory (the order rule, D-solospec-12). */
int gz_exit_cost_form(const gz_terms_outer_t *o, uint64_t r, uint8_t form, gz_exit_cost_t *out);
/* max(C_E, C_leave) without a pin: what terms.md 9's max_exit_cost compares. */
uint64_t gz_exit_cost_worst(const gz_exit_cost_t *c);

/* ------------------------------------------------------------- the tree */

enum { GZ_NODE_FIXED = 1, GZ_NODE_LEAF_KICKOFF = 2, GZ_NODE_LEAF_STATE = 3 };
/* GZ_OUT_KINDS stays last: a new kind goes before it, and the exit engine's
 * profile check fails to build until the kind is classified (#508). */
enum { GZ_OUT_CHILD = 1, GZ_OUT_CHANNEL = 2, GZ_OUT_LSTOCK = 3, GZ_OUT_ANCHOR = 4, GZ_OUT_STATE = 5, GZ_OUT_KINDS };

/* One tree transaction, as gz_tree_build rebuilt it. Node order is the
 * import's (depth first: a fixed kickoff, then its children in order; a leaf
 * as its kickoff then its state), so node i here is f->nodes[i] there. */
typedef struct {
    uint8_t kind;               /* GZ_NODE_* */
    uint8_t depth;              /* split depth; a leaf's two transactions share it */
    int16_t parent;             /* node index, -1 for the root */
    uint8_t parent_vout;
    uint16_t first, count;      /* members [first, first + count) sign, with the host */
    uint32_t cltv;              /* timeout on the output this node spends; 0 = none */
    uint32_t nsequence;
    uint8_t internal[32];       /* untweaked aggregate of the signers */
    uint8_t has_merkle;
    uint8_t merkle[32];         /* the timeout leaf's hash, the only leaf */
    uint8_t tweak[32];          /* TH("TapTweak", internal || merkle) or TH("TapTweak", internal) */
    uint8_t spent_txid[32];     /* internal order */
    uint32_t spent_vout;
    uint64_t spent_amount;
    uint8_t spent_script[34];   /* P2TR of (internal, merkle) */
    uint8_t n_out;
    uint8_t out_kind[GZ_TREE_MAX_OUTPUTS];
    uint64_t out_amount[GZ_TREE_MAX_OUTPUTS];
    uint8_t out_script_len[GZ_TREE_MAX_OUTPUTS];
    uint8_t out_script[GZ_TREE_MAX_OUTPUTS][34];
    uint32_t lstock_csv;        /* leaf state: the spare-liquidity delay in its script */
    uint8_t lstock_merkle[32];  /* leaf state: that script's one leaf, <csv> CSV DROP <host> CHECKSIG */
    uint16_t tx_len;
    uint8_t tx[GZ_TREE_MAX_TX]; /* unsigned, no witness */
    uint8_t txid[32];           /* internal order */
    uint8_t sighash[32];        /* BIP 341 key path, default type, input 0 */
} gz_tree_node_t;

/* Large (about 1.3 MB): allocate it, do not put it on the stack. */
typedef struct {
    uint32_t n_members;
    uint16_t n_nodes;
    /* node index of member i's leaf transaction; in the solo tree, of the
     * last tree transaction that pays member i's channel (chan_vout[i]) */
    uint16_t leaf_state[GZ_TREE_MAX_MEMBERS];
    uint8_t funding_internal[32];
    /* solo-2: GZ_TREE_LEAF_FORM_SOLO for a solo tree, else 0; then per member
     * its channel's output index on node leaf_state[i] and the channel key's
     * untweaked aggregate KeyAgg(host, member) (CN-2), which its payout's
     * signers sign under. Before node[], which ends the struct (the gate's
     * bounds test). */
    uint8_t leaf_form;
    uint8_t chan_vout[GZ_TREE_MAX_MEMBERS];
    uint8_t chan_internal[GZ_TREE_MAX_MEMBERS][32];
    gz_tree_node_t node[GZ_TREE_MAX_NODES];
} gz_tree_t;

/* The tree profiles (journal.md `tree_profile`; DESIGN-2-BUILD.md 2.4 (c)).
 *   INTERIM  today's trees: the host-only timeout leaf on every tree output
 *            below the root, the import's nSequence values.
 *   D2       design 2 (members paid at the end date): the builder's end
 *            height is 0, so no output carries a timeout leaf (the spare
 *            liquidity keeps its CSV leaf); E enters only the payouts, the
 *            distribution transaction and the dates (safety-rule.md SR-8).
 * 0 in gz_tree_build_in_t.profile is read as INTERIM, so a caller that zeroes
 * the struct and sets nothing builds exactly what it built before; any other
 * value is refused. */
#define GZ_TREE_PROFILE_INTERIM 1
#define GZ_TREE_PROFILE_D2      2

/* The profile a Gazpacho member signs for a lobby's outer rules: D2 exactly
 * when the outer terms carry tree_design = 2 (terms.md 3, type 40;
 * docs/notes/d2-open.md 2 item 3, B9-2), INTERIM otherwise (NULL included).
 * It reads nothing else: no flag, slice or saved value. The node's signing check and what the program shows
 * before joining (local-api 14.1 exit_cost, null unless D2) both follow it,
 * so a person is never shown a design-2 end-date payout its node would not
 * sign for (rev2nd194 M1). */
uint8_t gz_tree_member_profile(const gz_terms_outer_t *o);
/* Design 2's nSequence on every tree transaction and payout (owner decision 3). */
#define GZ_TREE_D2_NSEQUENCE    1u

/* What gz_tree_build needs. Every field is one row of signing-round.md 4.1. */
typedef struct {
    uint8_t profile;                            /* GZ_TREE_PROFILE_*; 0 = INTERIM */
    const uint8_t *levels; size_t n_levels;   /* interior || 3 */
    uint8_t fixed_levels;                       /* must be D */
    uint32_t n_members;
    const uint8_t *host_key;                    /* participant 0's factory key, 33 bytes */
    const uint8_t (*member_keys)[33];           /* members in tree order */
    uint32_t end_height;                        /* E; the builder's cltv_timeout under INTERIM, 0 under D2 */
    uint64_t tree_feerate;                      /* tree_fee_rate: satoshis per 1,000 vbytes */
    uint32_t lstock_csv;                        /* 0 means the import's default, 144 */
    uint8_t funding_txid[32];                   /* internal order */
    uint32_t funding_vout;
    uint64_t funding_amount;
    /* For the imported builder only (factory_set_funding takes the script on
     * trust); gz_tree_build derives it and ignores this field. */
    uint8_t funding_script[34];
    /* B0-3 (terms.md 4.2a), appended so that positional users stay valid:
     * the spare rule (GZ_TREE_SPARE_RULE_*, 0 = rule 0) and, under rule 1,
     * every member's capacity c = channel_sat + P(R) (gz_tree_params_rule's
     * `capacity`). Under rule 1 both builders size the tree bottom-up (the
     * import in its capacity mode, stock S_min(R)) and refuse a funding
     * amount other than R1(root). Read from the saved, signed proposal's
     * record 52, never from a software default. */
    uint8_t spare_rule;
    uint64_t capacity;
    /* solo-2 (terms.md 4.2b), appended likewise: GZ_TREE_LEAF_FORM_SOLO builds
     * the solo tree (D2 profile and spare rule 0 required; `capacity` is c,
     * every channel output exactly it; the funding amount must be exactly
     * R_S(root)); 0 builds the leaf-pair tree as before. Read from the saved,
     * signed proposal's record 54, never from a software default. */
    uint8_t leaf_form;
} gz_tree_build_in_t;

typedef enum {
    GZ_TREE_B_OK = 0,
    GZ_TREE_B_ARGUMENT,       /* member count or levels out of bounds */
    GZ_TREE_B_SPLIT,          /* a multi-member leaf */
    GZ_TREE_B_FIXED_LEVELS,   /* fixed_levels is not D */
    GZ_TREE_B_UNDERFUNDED,    /* a node's input does not cover its fee and anchor */
    GZ_TREE_B_DUST,           /* a leaf's channel below 546 */
    GZ_TREE_B_IMPORT_MINIMUM, /* below factory_build_tree's minimum funding check, or a fee rate it cannot pay */
    GZ_TREE_B_CRYPTO,         /* a key the provider refuses */
    GZ_TREE_B_RULE1_FUNDING,  /* spare rule 1: the funding amount is not exactly R1(root) */
    GZ_TREE_B_SOLO_FUNDING    /* the solo tree: the funding amount is not exactly R_S(root), or no R_S */
} gz_tree_b_err_t;
/* Rebuild every transaction from the rules. Mirrors factory.c's
 * build_subtree for this shape exactly, including the import's own refusals
 * (dust, underfunded nodes, its minimum funding), so the two agree also on
 * what is refused. */
gz_tree_b_err_t gz_tree_build(const gz_tree_build_in_t *in, const gz_tree_crypto_t *cr, gz_tree_t *t);

/* The BIP 341 leaf hash of the host-only timeout leaf of exit.md 3.2,
 * `<cltv> OP_CHECKLOCKTIMEVERIFY OP_DROP <host x-only key> OP_CHECKSIG`
 * (leaf version 0xc0), the one leaf of every tree input below the root: the
 * Merkle root gz_tree_build gives such an output (node.merkle). Hashing only,
 * no curve code: the exit engine's host-side profile check (exit.md 6.8,
 * "The host's profile check") rebuilds it from `cltv` and the host's key. */
void gz_tree_timeout_leaf(uint32_t cltv, const uint8_t host_key[33], uint8_t leaf_hash[32]);
/* The spare liquidity's one leaf, <csv> OP_CSV OP_DROP <host> OP_CHECKSIG:
 * its BIP 341 leaf hash (node.lstock_merkle). */
void gz_tree_csv_leaf(uint32_t csv, const uint8_t host_key[33], uint8_t leaf_hash[32]);

/* Transaction helpers (exposed for the tests). */
/* 1 if `tx` is exactly one transaction without witness; fills the counts and
 * where the outputs start. */
typedef struct {
    uint32_t version, locktime;
    size_t n_in, n_out;
    size_t in_at, out_at;       /* offsets of the first input and first output */
} gz_tx_info_t;
int gz_tx_parse(const uint8_t *tx, size_t len, gz_tx_info_t *info);
/* Output i's amount and script (pointer into tx). 0 if out of range. */
int gz_tx_output(const uint8_t *tx, size_t len, const gz_tx_info_t *info, size_t i,
                 uint64_t *amount, const uint8_t **script, size_t *script_len);
/* Input i's outpoint (36 bytes, txid internal order then the index little
 * endian as in the transaction), script length and sequence. */
int gz_tx_input(const uint8_t *tx, size_t len, const gz_tx_info_t *info, size_t i,
                const uint8_t **outpoint, size_t *script_len, uint32_t *sequence);
void gz_tx_txid(const uint8_t *tx, size_t len, uint8_t txid[32]);
/* BIP 341 signature message hash, key path, SIGHASH_DEFAULT, no annex, for a
 * transaction with one input spending (amount, script). */
int gz_tx_sighash1(const uint8_t *tx, size_t len, uint64_t amount, const uint8_t *script, size_t script_len,
                   uint8_t out[32]);

/* ---------------------------------------- the round's identity (7.1, 7.12) */

typedef struct {
    uint8_t factory_key[33];
    uint8_t contribution_key[33];
    uint8_t bind_by_contribution[64];   /* the factory key signs no binding (K1) */
} gz_tree_participant_t;

/* The tree digest of messages.md 7.12, over the funding outpoint, amount,
 * participants' factory keys and every node as one key-path item. `chain` is
 * the outer terms' chain hash. */
void gz_tree_digest(const gz_tree_t *t, const uint8_t chain[32], const uint8_t funding_txid[32],
                    uint32_t funding_vout, uint64_t funding_amount,
                    const gz_tree_participant_t *participants, size_t n_participants, uint8_t out[32]);
/* The round identifier of messages.md 7.1 for a creation round with one tier
 * holding every node. */
void gz_tree_round_id(const gz_tree_t *t, const uint8_t chain[32], const uint8_t host_key[33],
                      const uint8_t outer_digest[32], const uint8_t terms_digest[32],
                      const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t funding_amount,
                      const gz_tree_participant_t *participants, size_t n_participants,
                      const uint8_t host_random[32], uint8_t out[32]);

/* --------------------------------------------------- the proposal (7.2) */

/* The parameters of round_propose (messages.md 7.2) the tree is rebuilt
 * from, decoded by the signing engine. Pointers are borrowed. */
typedef struct {
    uint8_t purpose;                    /* record 6 */
    uint32_t terms_version;             /* 8 */
    uint8_t terms_digest[32];           /* 10 */
    uint8_t funding_txid[32];           /* 12: outpoint, txid internal order */
    uint32_t funding_vout;
    uint64_t funding_amount;            /* 14 */
    uint8_t funding_script[34];         /* 16 */
    size_t funding_script_len;          /* 34 on the wire; kept for the C1 length check */
    const uint8_t *funding_tx;          /* 18 */
    size_t funding_tx_len;
    const gz_tree_participant_t *participants;   /* 20: host first */
    size_t n_participants;
    uint8_t n_tiers;                    /* 22 */
    uint32_t tier_sizes[8];
    uint32_t end_height;                /* 24 */
    uint8_t tree_anchors;               /* 28 */
    uint64_t tree_feerate;              /* 30: satoshis per 1,000 vbytes */
    uint32_t lstock_delay;              /* 32 */
    size_t n_lstock_hashes;             /* 34: Slice 1, none */
    uint8_t fixed_levels;               /* 36 */
    uint8_t k;                          /* 38 */
    uint16_t layer_step, layer_states;  /* 40, 42 */
    uint8_t has_distribution;           /* 44 present */
    const uint8_t *distribution;        /* 44: its bytes (lock time, then outputs), when present */
    size_t distribution_len;
    uint8_t placement;                  /* not on the wire: what the engine writes (0) */
    uint32_t nonces_due_ms, sigs_due_ms;  /* 48, 50: each at most the terms' step timeout */
    /* 64, design 2: one payout script per member in participant order, the
     * host excluded; NULL when absent. */
    const uint8_t (*payout_scripts)[34];
    size_t n_payout_scripts;
    /* 52, design 2 (B0-3; messages.md 7.2): the spare rule, when present. */
    uint8_t has_spare_rule;
    uint8_t spare_rule;
    /* 54 and 56 (solo-1; messages.md 7.2, terms.md 4.2b): the leaf form, and
     * one slot kind per member in participant order (the host excluded), when
     * present. The decoder judges neither value. */
    uint8_t has_leaf_form;
    uint8_t leaf_form;
    uint8_t has_slot_kinds;
    const uint8_t *slot_kinds;
    size_t n_slot_kinds;
} gz_tree_proposal_t;

/* The solo tree (terms.md 4.2b; docs/design-2026-12/SOLO-TREE.md). Record
 * 54's value: each member's channel an output of its last tree transaction,
 * with no leaf kickoff, leaf transaction or spare. PAIR is every older tree
 * (INTERIM, spare rules 0 and 1), whose proposals carry no record 54. */
#define GZ_TREE_LEAF_FORM_PAIR  0
#define GZ_TREE_LEAF_FORM_SOLO  1

/* The four trees a saved proposal can name (SOLO-TREE.md 2's table), and
 * the `tree_profile` builder version each gives (journal.md 9.4). */
enum {
    GZ_TREE_FORM_NONE = 0,      /* the records match no row: refused (D-solospec-8) */
    GZ_TREE_FORM_INTERIM = 1,   /* no record 52, 54 or 56; version 1 */
    GZ_TREE_FORM_D2_RULE0 = 2,  /* design 2 saved before rule 1 (no 52, or 52 = 0); version 1 */
    GZ_TREE_FORM_D2_RULE1 = 3,  /* design 2, record 52 = 1; version 2 */
    GZ_TREE_FORM_SOLO = 4       /* design 2, record 54 = 1, no 52, no 56; version 3 */
};
/* Which tree a SAVED proposal is, from its records and the profile alone
 * (never a flag): 1 with *form and *version set, or 0 (fail closed, *form
 * NONE, *version 0) when the records match no row: 52 beside 54, 56 present
 * (refused in this stage even all zeros, [MILESTONE-ONLY] MT-79), 54 of a value other than 1,
 * 54 or 56 under INTERIM, 52 under INTERIM or of a value other than 0 or 1. */
int gz_tree_saved_form(const gz_tree_proposal_t *p, uint8_t profile, uint8_t *form, uint32_t *version);

/* The highest `tree_profile` builder version this software loads (journal.md
 * 9.4): 2 until the solo tree's exit piece (solo-4) loads version 3.
 * The switch (SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b), the owner's answer
 * of 2027-01-01): 3 only in the test builds' own copies of the libraries that
 * hold the solo tree's locks, which alone are compiled with
 * GZ_SOLO_TEST_BUILD (gazpacho_tree_solo, gazpacho_signer_solo,
 * gazpacho_funding_solo, gazpacho_node_test_solo, gazpacho_program_test_solo).
 * No library of a program people install is: each keeps 2 and every refusal
 * (tests/exit/check_solo_unreachable.py, ctest solo_copies_linked). */
#ifdef GZ_SOLO_TEST_BUILD
/* The macro by itself, as a flag gives it to a whole build, opens nothing:
 * the copies have it with their mark, from one line of
 * core/tree/CMakeLists.txt (D-switch8-1; ctest solo_flag_refused). */
#ifndef GZ_SOLO_COPY_NOT_A_RELEASE
#error "the solo tree's switch outside the test builds' own copies: the libraries people install refuse a solo tree"
#endif
#define GZ_TREE_BUILDER_VERSION_MAX 3u
#else
#define GZ_TREE_BUILDER_VERSION_MAX 2u
#endif
typedef enum {
    GZ_TREE_V_OK = 0,
    GZ_TREE_V_NEWER,            /* either version above GZ_TREE_BUILDER_VERSION_MAX: "this factory needs newer software" */
    GZ_TREE_V_MISMATCH          /* the saved version is not the one the saved records give: refused */
} gz_tree_version_t;
/* A start's check of the saved `tree_profile` version against the version
 * the saved records give (gz_tree_saved_form). Either way nothing is
 * written and the factory is not loaded unless GZ_TREE_V_OK.
 * NOT WIRED (D-solocode-17, [CRITICAL] for solo-4): today's writer
 * (funding.c, GZ_FUND_BUILDER_VERSION) saves 1 for every design-2 factory,
 * rule 1 included, while gz_tree_saved_form gives 2 for record 52 = 1, so
 * wiring this check as it stands refuses every rule-1 factory saved before
 * the writer is fixed. solo-4 must first make the writer save the version
 * the records give (2 for rule 1, 3 for solo) and accept a saved 1 beside
 * record 52 = 1 as the pre-fix legacy row, with a load test of such a
 * factory, before it wires this at start. */
gz_tree_version_t gz_tree_builder_version_check(uint32_t saved, uint32_t from_records);

/* The spare rule a proposal's tree is built under (messages.md 7.2 record
 * 52; terms.md 4.2a "Which rule a tree uses"), for a REBUILD of a saved,
 * signed proposal: under D2, record 52's value (0 or 1) or rule 0 when
 * absent (a factory saved before rule 1); under INTERIM rule 0, and record
 * 52 present is refused. Record 54 or 56 present is refused under both
 * (solo-1): until the solo tree's exit piece (solo-4) no build loads or
 * rebuilds a solo-tree factory (SOLO-TREE.md 6, the order rule). Returns 1 and writes *rule, or 0 (fail closed) for
 * any other value. The member's check of a NEW proposal is stricter (rule 1
 * required, gz_tree_member_check). */
int gz_tree_proposal_rule(const gz_tree_proposal_t *p, uint8_t profile, uint8_t *rule);

/* -------------------------------------------- refusals (messages.md 7.9) */

enum {
    GZ_REASON_NONE = 0,
    GZ_REASON_UNSAFE = 1,          /* the safe-to-sign checks failed */
    GZ_REASON_INVALID = 5,         /* an invalid message (here: a binding signature) */
    GZ_REASON_BUSY = 6,            /* another round touches the same output (C10) */
    GZ_REASON_CONDITIONS = 9,      /* the tree does not meet the member's conditions (C8, C8a) */
    GZ_REASON_OTHER_TREE = 11,     /* C7: another tree on this outpoint */
    GZ_REASON_NOT_MY_KEY = 12,     /* C7: the list lacks this member's current key */
    GZ_REASON_PAYOUT_SCRIPT = 128, /* C2: the member's payout script is not the one it sent in ready */
    GZ_REASON_DUPLICATE_SCRIPT = 130   /* C2: two members share a payout script (the host's fault) */
};

/* Every reason a check can give, one per rule. gz_tree_reason maps each to
 * its messages.md 7.9 code. */
typedef enum {
    GZ_CHK_OK = 0,
    /* C8a, frozen terms (reason 9) */
    GZ_CHK_C8A_PURPOSE, GZ_CHK_C8A_VERSION, GZ_CHK_C8A_DIGEST, GZ_CHK_C8A_READY_OUTER,
    /* The stored terms, re-checked at signing (review B, B1); `at` is the
     * gz_terms_err_t that refused. */
    GZ_CHK_C8A_TERMS_BOUNDS,      /* terms.md 7 steps 4 and 5 on the outer struct (reason 9) */
    GZ_CHK_C8A_FROZEN_VALUES,     /* terms.md 5 on the frozen values (reason 9) */
    GZ_CHK_C8A_TERMS_RECORD,      /* the stored records fail steps 1 to 6, or name other digests (reason 1) */
    GZ_CHK_C8A_TERMS_DIFFER,      /* the structs are not what the stored records decode to (reason 1) */
    /* C1, rebuilt not received (reason 1) */
    GZ_CHK_C1_PARTICIPANTS,       /* count outside 2..GZ_TREE_MAX_MEMBERS + 1 */
    GZ_CHK_C1_DUPLICATE_KEY,      /* a key twice (factory or contribution, across both) */
    GZ_CHK_C1_BAD_KEY,            /* not a valid point */
    GZ_CHK_C1_HOST_KEY,           /* participant 0's contribution key is not the terms' host key */
    GZ_CHK_C1_FUNDING_TX,         /* funding_tx does not parse, or has a witness */
    GZ_CHK_C1_FUNDING_TXID,       /* its txid is not the outpoint's */
    GZ_CHK_C1_FUNDING_VOUT,       /* the outpoint's index is past its outputs */
    GZ_CHK_C1_FUNDING_AMOUNT,     /* proposal amount differs from that output's */
    GZ_CHK_C1_FUNDING_SCRIPT_LEN, /* the script is not exactly 34 bytes */
    GZ_CHK_C1_FUNDING_SCRIPT,     /* proposal script differs from that output's */
    GZ_CHK_C1_NOT_AGGREGATE,      /* the script is not the BIP 86 key of the aggregate */
    GZ_CHK_C1_IMPORT_DIFFERS,     /* the imported builder made other bytes */
    GZ_CHK_C1_IMPORT_FAILED,      /* the imported builder refused a tree the rules accept */
    GZ_CHK_BINDING,               /* a binding signature does not verify (reason 5) */
    /* C7 and C10 */
    GZ_CHK_C7_NOT_MY_KEY,         /* reason 12 */
    GZ_CHK_C10_BUSY,              /* reason 6 */
    GZ_CHK_C7_OTHER_TREE,         /* reason 11 */
    /* C8, the member's conditions and the fixed and derived fields (reason 9) */
    GZ_CHK_C8_PLACEMENT, GZ_CHK_C8_ANCHORS, GZ_CHK_C8_K, GZ_CHK_C8_LAYER_STEP, GZ_CHK_C8_LAYER_STATES,
    GZ_CHK_C8_HASHES, GZ_CHK_C8_DISTRIBUTION,
    GZ_CHK_C8_DEADLINES,          /* nonces_due_ms or sigs_due_ms above the step timeout (messages.md 7.2) */
    GZ_CHK_C8_MEMBERS_TERMS,      /* fewer than the terms' minimum, more than the target */
    GZ_CHK_C8_MEMBERS_OWN,        /* outside the member's own range */
    GZ_CHK_C8_NO_SHAPE,           /* no shape entry covers this many members */
    GZ_CHK_C8_SHAPE,              /* the entry makes a multi-member leaf */
    GZ_CHK_C8_FIXED_LEVELS,       /* not D */
    GZ_CHK_C8_FEE_RULE,           /* tree_feerate is not the terms' */
    GZ_CHK_C8_FEE_CEILING,        /* above the member's ceiling */
    GZ_CHK_C8_FUNDING_RULE,       /* funding_amount is not R(root) */
    GZ_CHK_C8_LSTOCK_DELAY,       /* outside the member's range, or 0, or above 65,535 */
    GZ_CHK_C8_END_ZERO,           /* end height 0: no timeouts at all */
    GZ_CHK_C8_END_WINDOW,         /* not within 6 blocks of tip + lifetime + wind-down */
    GZ_CHK_C8_END_LOCKTIME,       /* 500,000,000 or more: a lock time read as a Unix time */
    GZ_CHK_C8_EXIT_TIME,          /* leave_by is before the funding deadline + B + 1 */
    GZ_CHK_C8_UNDERFUNDED,        /* a node cannot pay its fee and anchor */
    GZ_CHK_C8_DUST,               /* a channel below 546 */
    GZ_CHK_C8_IMPORT_MINIMUM,     /* below the import's minimum funding */
    GZ_CHK_C8_LEAF_KIND,          /* a leaf that is not a one-member pseudo-Spilman leaf */
    GZ_CHK_C8_OWN_LEAF,           /* the member's key is not on exactly one leaf */
    GZ_CHK_C8_CHANNEL_TERMS,      /* some channel below the terms' channel_sat */
    GZ_CHK_C8_CHANNEL_OWN,        /* the member's channel below its own minimum */
    GZ_CHK_C6_TIERS,              /* not one tier holding every tree transaction */
    /* Design 2 (DESIGN-2-BUILD.md 4.1 C1 to C3; exit.md 3.3; terms.md 4.4) */
    GZ_CHK_C8_FEE_FLOOR,          /* R below max(100, the member's floor) (reason 9) */
    GZ_CHK_C8_PAYOUT_MEMBERS,     /* more than 230 members under one payout (reason 9) */
    GZ_CHK_C8_END_LOW,            /* E not above T + X + 6, or no counted tip (record 24; reason 9) */
    GZ_CHK_C8_END_HIGH,           /* E above record 24's upper bound (reason 9) */
    GZ_CHK_C8_CHANNEL_RESERVE,    /* a channel below max(channel_sat, the minimum) + P(R) (reason 9) */
    GZ_CHK_C8_SPARE_DUST,         /* a spare-liquidity output below 546 (reason 9) */
    GZ_CHK_C8_SCRIPT_PATH,        /* a shared output with a timeout or other script path, or a key that is
                                     not BIP 86 of its signers' aggregate (D2-13R; reason 9) */
    GZ_CHK_C8_CLOSE_ANSWER,       /* CLOSE_ANSWER_BLOCKS below (D + 3)A + M_host for the deepest leaf
                                     (exit.md 4.3; Slice 3; reason 9) */
    GZ_CHK_C2_PAYOUTS_MISSING,    /* a design-2 member got no payout scripts (record 64; reason 1) */
    GZ_CHK_C2_PAYOUT_SCRIPT,      /* record 64: not one per member, or not OP_1 0x20 <32> (reason 128) */
    GZ_CHK_C2_OWN_SCRIPT,         /* the script at the member's position is not its ready's (reason 128) */
    GZ_CHK_C2_DUPLICATE_SCRIPT,   /* two equal payout scripts (reason 130) */
    GZ_CHK_C2_PAYOUT_PATH,        /* a shared output on the member's path without its payout (reason 1) */
    GZ_CHK_C2_PAYOUT_DIFFERS,     /* a payout not the rules' rebuild: spent output, members, lock time,
                                     amounts, the import's distribution or record 44 (reason 1) */
    GZ_CHK_C2_HOST_OUTPUT,        /* a payout output that is neither a member's script nor the 240-sat P2A (reason 1) */
    GZ_CHK_C2_CAPACITY,           /* the member paid below its capacity floor (reason 1) */
    /* Spare rule 1 (B0-3; terms.md 4.2a; messages.md 7.2 record 52) */
    GZ_CHK_C8_SPARE_RULE,         /* a design-2 proposal without record 52 = 1, or an INTERIM one with
                                     record 52 (reason 9) */
    GZ_CHK_C8_RULE1_AMOUNT,       /* 4.2a step 4 or 5: an amount on the signed bytes that is not rule 1's
                                     exactly (reason 9) */
    GZ_CHK_C2_SPARE_PAYOUT,       /* 4.2a step 5: a leaf's spare payout missing (reason 1) */
    GZ_CHK_C5_UNKNOWN_PATH,       /* an output on the path with a way to spend it the module does not know (reason 1) */
    GZ_CHK_ZB_BALANCE,            /* the zero-balance gate: a credit in a tree that is not design 2 (reason 1) */
    GZ_CHK_CRYPTO,                /* the provider failed (reason 1) */
    GZ_CHK_ARGUMENT,              /* a NULL input (reason 1) */
    /* The solo tree (solo-1, solo-2; safety-rule.md 3a), appended so no earlier value moves */
    GZ_CHK_C8_TREE_FORM,          /* records 54 or 56 where this software accepts neither, or a mix that is
                                     no tree (messages.md 7.2; reason 9) */
    GZ_CHK_C8_SOLO_AMOUNT,        /* terms.md 4.2b step 4: an amount on a solo tree's bytes that is not
                                     exactly c, a node's R_S, or its outputs + fee + anchor (reason 9) */
    GZ_CHK_C2_PAYOUT_CROSS_CHECK  /* G43: the end-date payouts to sign are not the ones the member's wallet
                                     works out by itself from the signed terms (reason 1) */
} gz_chk_t;

uint16_t gz_tree_reason(gz_chk_t c);
/* The registry's rule for a check (spec/rules.md, the tree range): GZ_CHK_OK
 * gives the gate, tree.checks. gz_tree_reason(c) is gz_rule_wire_reason of it. */
uint16_t gz_rule_of_chk(gz_chk_t c);
const char *gz_chk_name(gz_chk_t c);

/* --------------------------------------------- the member's checks */

/* A member's conditions for signing (safety-rule.md C8; terms.md 9 holds the
 * lobby-level ones). */
typedef struct {
    uint64_t min_own_channel_sat;       /* its own channel at least this */
    uint64_t max_tree_feerate;          /* the fee-rate ceiling, satoshis per 1,000 vbytes; 0: none of
                                           the member's own (the terms' bound, at most 1,000,000, still
                                           applies), as gz_terms_limits_t.max_tree_feerate. Not a fee per
                                           transaction: that was its meaning before the re-import */
    uint32_t min_lstock_delay, max_lstock_delay;
    uint32_t min_members, max_members;  /* the tree's member count */
    gz_exit_consts_t exit;              /* A, B, M (exit.md 4.3) */
    uint32_t funding_deadline_blocks;   /* 36 in Slice 1 (safety-rule.md 12 value 4) */
    uint32_t end_window;                /* 6 (messages.md 7.2 record 24) */
    uint64_t min_tree_feerate;          /* the member's floor on R, satoshis per 1,000 vbytes (row 193);
                                           a design-2 member never accepts below 100 (terms.md 4.4) */
} gz_tree_conditions_t;

typedef struct { uint8_t txid[32]; uint32_t vout; } gz_tree_outpoint_t;
/* C7: an exposure record (journal.md `exposure`) still in the exposed set. */
typedef struct { gz_tree_outpoint_t funding; uint8_t tree_digest[32]; } gz_tree_exposure_t;

/* The largest payout: 64 + 43 bytes per member, 230 members. */
#define GZ_PAYOUT_TX_MAX (64 + 43 * 230)
typedef struct gz_payouts gz_payouts_t;

/* The imported builder's result, for the C1 comparison: per node, its
 * unsigned bytes and what the import says about it. Filled by
 * gz_tree_import_build (core/tree/import). */
typedef struct {
    uint16_t n_nodes;
    struct {
        uint8_t kind;              /* GZ_NODE_* as the import labels it */
        uint8_t is_ps_leaf;
        uint16_t n_signers;
        int16_t parent;
        uint8_t parent_vout;
        uint16_t tx_len;
        uint8_t tx[GZ_TREE_MAX_TX];
        /* What the import says this node spends (input_amount, spending_spk):
         * the sighash is computed over the import's bytes with these and
         * compared with the rules' (gz_tree_import_compare). */
        uint64_t spent_amount;
        uint8_t spent_script[34];
        /* Work space of gz_tree_import_compare: the import's own txid of its
         * bytes as built (before the D2 rebuild), then the txid and sighash of
         * the bytes compared. */
        uint8_t import_txid[32];
        uint8_t txid[32];
        uint8_t sighash[32];
    } node[GZ_TREE_MAX_NODES];
    /* Design 2: the import's distribution transaction (import_distribution)
     * and our rebuild of it, for the comparison, and the rebuild as record
     * 44. Work space here rather than on the stack (no scope poisoning in a
     * sanitizer build of the isolated core). */
    size_t dist_len, rules_len, rec44_len;
    uint8_t dist_tx[GZ_PAYOUT_TX_MAX];
    uint8_t dist_sighash[32];
    uint8_t rules_tx[GZ_PAYOUT_TX_MAX];
    uint8_t rules_txid[32], rules_sighash[32];
    uint8_t rec44[GZ_PAYOUT_TX_MAX];
} gz_tree_import_t;

/* C1's comparison of the import with the rules' tree `t`, built from `bi`.
 * Under the D2 profile it first rebuilds the import's transactions top-down
 * (DESIGN-2-BUILD.md 2.4 (c), fix round 1 M1), because the pinned builder
 * writes its own nSequence values and every child's outpoint covers its
 * parent's nSequence. In node order (a parent before its children), for each
 * import transaction below the root:
 *   1. its outpoint must be the txid of the import's own UNPATCHED parent
 *      and the import's parent_vout (the import's links, proven before
 *      anything is changed);
 *   2. its nSequence is set to 1 (4 bytes at offset 42 of the unsigned,
 *      non-witness serialization: version 4, input count 1, outpoint 36,
 *      empty scriptSig 1);
 *   3. its outpoint txid is rewritten to the REBUILT parent's txid;
 *   4. its txid is recomputed for its children.
 * The root gets step 2 only: its outpoint, the funding output, is compared
 * with the rules' like every other byte. Then, in both profiles, every byte
 * of every transaction, outpoints included, the parent links, kinds and
 * signer counts, and the BIP 341 sighash of each (the import's bytes with
 * the import's spent amount and script) must equal the rules'. Each
 * transaction keeps its size, so its fee is unchanged.
 * `im` is modified (its bytes become the rebuilt ones). Returns GZ_CHK_OK,
 * or GZ_CHK_C1_IMPORT_DIFFERS with *at the node (-1 for the count). */
gz_chk_t gz_tree_import_compare(const gz_tree_build_in_t *bi, const gz_tree_t *t, gz_tree_import_t *im, int32_t *at);

/* ------------------------- the solo tree's checks (solo-2; core/tree/solo.c)
 *
 * safety-rule.md 3a and terms.md 4.2b steps 1, 4 and 5; signing-round.md 13a.
 * Until the switch (solo-6) the member's check refuses record 54 before any
 * of these runs. */
/* Step 1 and the spare records: record 54 = 1, no 52, no 56
 * (C8_TREE_FORM); record 32 the default 144 (C8_LSTOCK_DELAY); record 34
 * empty (C8_HASHES). */
gz_chk_t gz_tree_solo_records(const gz_tree_proposal_t *p);
/* The prefix check's cut (signing-round.md 13a, E1): `im` is the import's
 * build in its solo capacity mode (gz_tree_import_build with leaf form SOLO:
 * every capacity c', every leaf stock 546). Every node the cut drops must be
 * a two-signer leaf kickoff under a kept node, spending the solo tree's
 * channel output at that slot (script and amount, as the import's parent's
 * bytes pay it, at the outpoint (the import parent's own txid, that index)),
 * each channel once, or a leaf state under such a kickoff; exactly n
 * kickoffs are dropped and exactly the solo tree's nodes kept. Then `im`
 * holds only the kept nodes, parents renumbered. GZ_CHK_C1_IMPORT_DIFFERS
 * with *at the import's node (-1 for the counts) on any failure. */
gz_chk_t gz_tree_solo_cut(const gz_tree_t *t, gz_tree_import_t *im, int32_t *at);
/* The prefix check: gz_tree_solo_cut, then gz_tree_import_compare (design
 * 2's nSequence and outpoint patches, every byte, link and sighash). */
gz_chk_t gz_tree_solo_prefix_check(const gz_tree_build_in_t *bi, const gz_tree_t *t, gz_tree_import_t *im,
                                   int32_t *at);
/* Step 4 on the bytes of `t`, from `bi` alone (shape, keys, c, rate, funding):
 * the split's nodes in order, each one input spending its parent's output
 * (C5_UNKNOWN_PATH), nSequence 1 and no script path on what it spends
 * (C8_SCRIPT_PATH); per node exactly its outputs then the 240-sat P2A; a
 * one-member node, an extra output or an extra transaction (a leaf kickoff
 * or leaf transaction) C8_LEAF_KIND, as is a channel carrying the spare's CSV
 * leaf; any other script C8_SCRIPT_PATH; a channel not exactly c, an output
 * into a node not exactly its R_S, a fee not exactly fee(k), or a funding not
 * R_S(root) C8_SOLO_AMOUNT. *at is the node. */
gz_chk_t gz_tree_solo_tree_check(const gz_tree_t *t, const gz_tree_build_in_t *bi, const gz_tree_crypto_t *cr,
                                 int32_t *at);
/* Step 5 (exit.md 3.1a): `ps` is exactly the distribution, one tree payout
 * on every output into a node and one channel payout on every channel, in
 * gz_tree_payouts' order (C2_PAYOUT_PATH when one is missing or out of
 * place, C2_PAYOUT_DIFFERS when one is extra); each payout bound to the
 * members under its output (C2_PAYOUT_PATH otherwise): the distribution all
 * members under the funding key, a tree payout exactly the members of the
 * node spending its output under that node's key, a channel payout the one
 * member whose channel it is under the channel's key, none with a script
 * path; each payout's bytes pay the
 * members' own `scripts` and the P2A only (C2_HOST_OUTPUT), the channel
 * payout exactly c - fee(1) - 240 and every other at least each member's c
 * (C2_CAPACITY), with exactly its fee. `rec44` (when not NULL) is the
 * host's record 44: each output a member's script at its place or the P2A
 * last (C2_HOST_OUTPUT), and the whole equal to the rebuild
 * (C2_PAYOUT_DIFFERS). `buf` is work space of at least GZ_PAYOUT_TX_MAX
 * bytes. *at is the payout. */
gz_chk_t gz_tree_solo_payout_check(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34],
                                   const uint8_t *rec44, size_t rec44_len, uint8_t *buf, size_t cap, int32_t *at);
/* channel.md CN-1a (solo-3): member m's (from 0) channel in the held solo
 * tree `t`: its funding outpoint (the txid of the member's last tree
 * transaction, internal order, and the index of its channel output there)
 * and its amount, exactly as the tree's bytes pay it (c). Both sides compute
 * it from the tree they hold; neither sends it. 1, or 0 with every output
 * zeroed for a NULL argument, a tree that is not solo, m out of range, or a
 * recorded slot that is not a channel output of a node m signs. */
int gz_tree_solo_channel(const gz_tree_t *t, uint32_t m, uint8_t txid[32], uint32_t *vout, uint64_t *amount);

typedef struct {
    /* The lobby, as the member stored it. */
    const gz_terms_outer_t *outer;
    const uint8_t *outer_digest;          /* 32 */
    const gz_terms_current_t *frozen;     /* the frozen current values */
    const uint8_t *frozen_digest;         /* 32 */
    /* The same lobby as stored bytes: the outer record and the frozen current
     * record exactly as received in terms_offer, the host's two signatures,
     * and the BOLT 8 key the member connected to the host with. The check
     * runs gz_terms_receive on them again (scope = outer_digest) and refuses
     * unless they give exactly `outer`, `frozen` and the two digests above:
     * the bindings and C8a are checked against the digests, the tree is built
     * from the structs, and this ties the two together (review B, B1). */
    const uint8_t *outer_rec; size_t outer_rec_len;
    const uint8_t *outer_sig;             /* 64 */
    const uint8_t *frozen_rec; size_t frozen_rec_len;
    const uint8_t *frozen_sig;            /* 64 */
    const uint8_t *host_pinned_key;       /* 33 */
    /* What the member accepts (terms.md 7 step 4): {1} in Slice 1. The outer
     * struct is re-checked against it and section 3's bounds whatever the
     * caller did before, so a struct that was only parsed is never signed. */
    const gz_terms_policy_t *policy;
    /* The member's own `ready` (C8a). */
    const uint8_t *ready_outer_digest;    /* 32 */
    uint32_t ready_version;
    const uint8_t *ready_current_digest;  /* 32 */
    /* The member's current-epoch keys for this lobby; NULL if it has no seat. */
    const uint8_t *own_factory_key;       /* 33 */
    const uint8_t *own_contribution_key;  /* 33 */
    const gz_tree_conditions_t *cond;
    uint32_t tip;                         /* the member's tip estimate */
    /* C7 and C10 state. */
    const gz_tree_exposure_t *exposures; size_t n_exposures;
    const gz_tree_outpoint_t *unresolved; size_t n_unresolved;
    /* The imported builder (core/tree/import: gz_tree_import_member_check
     * sets these). Called once, only after the rebuild from the rules has
     * succeeded, with exactly the inputs the rebuild used, so the imported
     * code never runs on a proposal the rules refuse: several of its hazards
     * (signing-round.md 12) are undefined behaviour on shapes the rules
     * exclude. Returns 1 and fills `out`, or 0 if the import refused, which is
     * itself a refusal (C1). */
    int (*import_build)(void *ctx, const gz_tree_build_in_t *in, gz_tree_import_t *out);
    void *import_ctx;
    gz_tree_import_t *import_out;         /* its work space (large: heap) */
    const gz_tree_crypto_t *crypto;
    /* Design 2. `profile` is what the member's own software signs (0 or
     * INTERIM: today's trees; D2: design 2), never read from the proposal.
     * Under D2 these are required: the payout script of the member's own
     * ready (34 bytes), the payouts' work space (large: heap), and the
     * import's distribution builder (gz_tree_import_member_check sets it),
     * called once, after the rules accepted the tree, with the rebuild's
     * inputs, the proposal's payout scripts and E; it writes the import's
     * unsigned bytes and its sighash, or returns 0 (a refusal). */
    uint8_t profile;
    const uint8_t *own_payout_script;
    gz_payouts_t *payouts_out;
    int (*import_distribution)(void *ctx, const gz_tree_build_in_t *in, const uint8_t (*scripts)[34], uint32_t E,
                               uint8_t *tx, size_t cap, size_t *len, uint8_t sighash[32]);
    /* What the member's wallet would credit itself in this factory at the
     * opening (the opening split; safety-rule.md 12, the zero-balance gate).
     * 0 until a channel engine exists. Anything above 0 is refused
     * (GZ_CHK_ZB_BALANCE) unless the profile derived from the tree's own
     * bytes is design 2. */
    uint64_t opening_credit_sat;
    /* GZ_TREE_CHECK_* bits; 0 in the program. GZ_TREE_CHECK_NO_IMPORT is the
     * signer's mode (docs/notes/signer-process.md 5.10 P-1a step 5, S1-A
     * piece A1a): every rule that needs no import runs as before, from the
     * rules' own rebuild; import_build and import_distribution are not
     * called and may be NULL; import_out is still required, as work space
     * only. The import's second rebuild stays the program's (D-signerspec-4):
     * C1's comparison with the import is skipped, C8's leaf kind is read from
     * the rules' tree (one leaf transaction per member, each signed by the
     * host and that member alone), and the distribution is compared with
     * record 44 only. */
    unsigned flags;
} gz_tree_member_in_t;
#define GZ_TREE_CHECK_NO_IMPORT 1u

typedef struct {
    gz_chk_t check;          /* GZ_CHK_OK or the first rule that failed */
    uint16_t reason;         /* gz_tree_reason(check) */
    int32_t at;              /* the node, participant or member it concerns; -1 if none */
    /* On success: */
    uint32_t own_member;     /* the member's position among the members (0-based) */
    uint8_t own_depth;
    int64_t leave_by;        /* all d + 3 steps missing */
    uint8_t tree_digest[32];
    uint8_t profile;         /* gz_tree_profile_t of the checked tree (set once the tree is built) */
    /* The checks run, one bit per rule of the registry's tree range (bit
     * r - GZ_RULES_TREE_FIRST for rule r; spec/rules.md), sized from the
     * registry so any number of checks fits; the profile they ran under
     * (GZ_TREE_PROFILE_*); and how many of that profile's registered checks
     * ran (on a refusal, up to it): on success the gate tree.checks's `ran`,
     * equal to its registered count for the profile when every one of them
     * ran (docs/notes/diag-explain.md 5.1). Diagnostics only: no check reads
     * them. */
    uint8_t ran_rules[GZ_RULES_TREE_BYTES];
    uint8_t ran_profile;
    uint32_t ran;
} gz_tree_verdict_t;

/* The member's checks on a creation proposal, in this order:
 *   C8a (purpose, frozen version and digest, own ready); the stored terms
 *   again (terms.md 7 steps 4 and 5 on `outer` under `policy`, section 5 on
 *   `frozen`, then steps 1 to 6 on the stored bytes and signatures, which
 *   must decode to exactly `outer`, `frozen` and the two digests); C1 participants
 *   (count, valid keys, every key distinct, the host's contribution key);
 *   bindings; C7 fresh key (reason 12); C10 (reason 6); C8 fixed fields and
 *   the member's ranges; C8 shape, fixed levels, fee rate and funding rules; C8
 *   end height and the exit-time check; C1 funding transaction and script;
 *   the rebuild (gz_tree_build) and C1's comparison with the import; C8 leaf
 *   kind, own leaf, channels; C5 every output on the path recognised; C6
 *   tiers; C7 tree digest against the exposure records (reason 11); the
 *   zero-balance gate on `opening_credit_sat` (GZ_CHK_ZB_BALANCE, reason 1).
 * A member whose own profile is D2 (design 2) also checks record 64's
 * payout scripts (C2), its floor on R, at most 230 members, E against
 * record 24's design-2 bounds in place of the INTERIM window and exit
 * time, and the funding rule with P(R); after the rebuild, the reserve on
 * every channel and 546 on every spare (gz_tree_d2_amounts), the tree with
 * no script path (gz_tree_d2_tree_check, in place of C5's path check), and
 * its payouts (gz_tree_d2_payout_check; the distribution against the
 * import's and against record 44).
 * `t` is work space and, on success, the tree the member will sign.
 * Stops at the first failure. C2 is the own-leaf row (found from the
 * member's own key, never from a position in the request); C3 and C4 are
 * degenerate at creation (owed zero; every tree transaction is harmless,
 * C4(a)); C9 has no channel to touch. */
void gz_tree_member_check(const gz_tree_member_in_t *in, const gz_tree_proposal_t *p, gz_tree_t *t,
                          gz_tree_verdict_t *v);

/* C4(d): 1 if `spent` (36 bytes, txid then little-endian index as in a
 * transaction) is an input of `funding_tx` and was spent by a transaction
 * other than the funding transaction itself. The caller says it is buried. */
int gz_tree_c4d_dead(const uint8_t *funding_tx, size_t funding_tx_len, const uint8_t spent[36],
                     const uint8_t spender_txid[32]);

/* C10 alone (also run inside gz_tree_member_check). */
int gz_tree_c10_busy(const gz_tree_outpoint_t *funding, const gz_tree_outpoint_t *unresolved, size_t n);

/* C11: is the factory live? */
typedef struct {
    uint32_t tip;
    /* The member's tip when it sent round_ack: the height journal.md records
     * in funding_status with the ack (round_completed holds the ack back
     * until it is saved). The same value gz_tree_may_ack was given; after a
     * restart the journaled value, never the new tip. */
    uint32_t ack_tip;
    const gz_tree_conditions_t *cond;  /* B, funding deadline, exit constants */
    /* What the chain view shows at the funding outpoint (seen = 0: nothing). */
    int seen;
    uint64_t seen_amount;
    const uint8_t *seen_script; size_t seen_script_len;
    uint32_t confirmations;
    uint32_t buried_at;                /* height at which it reached B confirmations */
    /* The held tree. */
    uint64_t funding_amount;
    const uint8_t *funding_script;     /* 34 */
    int holds_whole_tree;
    uint32_t end_height;               /* the proposal's end height */
    uint8_t own_depth;                 /* verdict.own_depth */
} gz_tree_c11_in_t;
typedef enum {
    GZ_C11_WAIT = 0,       /* not buried yet, deadline not passed */
    GZ_C11_LIVE,           /* the exact output is buried */
    GZ_C11_ABANDONED,      /* not buried by the deadline, or buried late and the time checks fail */
    GZ_C11_MISMATCH        /* the output at the outpoint is not the held tree's: never live */
} gz_c11_t;
/* Buried by the deadline: live only if exit.md 4.4's signing-time check
 * holds with the real deadline (ack tip + funding deadline). Buried later:
 * live only with the whole tree held and leave_by >= buried_at + 1, the
 * time check passing again at the moment of the burial (safety-rule.md C11).
 * Both branches are judged at the burial, so once the output is buried the
 * verdict depends on the chain facts and ack_tip only, never on `tip`.
 *
 * LIVE IS FINAL. signing-round.md 7's state table has no edge from Live to
 * Abandoned: the caller records LIVE in the journal, hands the factory to
 * the exit engine (exit.md), which says when to leave (also when the tip
 * is already past leave_by), and does not call C11 for it again. `tip` only
 * decides WAIT against ABANDONED while the output is not buried. */
gz_c11_t gz_tree_c11(const gz_tree_c11_in_t *in);

/* Run just before sending round_ack (review A, R1): the signing-time check
 * of exit.md 4.4 again, now that the funding deadline's start is known
 * (`ack_tip`, the member's tip as it acks). 1: ack; 0: do not ack (the
 * creation then becomes Abandoned at its unfinished deadline; the host cannot
 * fund without every ack, H1). The check at proposal time used the
 * proposal's tip, which a host that delays round_complete can make stale.
 * `ack_tip` is the height journaled with the ack in funding_status, and
 * gz_tree_c11 must be given the same value: an ack saved and resent after a
 * restart is not judged again at the new tip. `own_depth` is
 * verdict.own_depth, `end_height` the proposal's. */
int gz_tree_may_ack(uint32_t end_height, uint8_t own_depth, uint32_t ack_tip, const gz_tree_conditions_t *cond);

/* ------------------------------------- the zero-balance gate (member) */

/* safety-rule.md 12, "The zero-balance gate": a member's wallet credits
 * nothing to a factory, on any path, unless the tree and payouts it holds
 * pass every design-2 check of exit.md 3.3. The profile is derived from the
 * held bytes every time it is needed, never from a flag, a slice, the host's
 * word or a saved value, so a start or a restore derives it again from what
 * the member holds. Values 1 and 2 are journal.md's `tree_profile` field 6. */
typedef enum {
    GZ_PROFILE_UNKNOWN = 0,   /* neither: refused like INTERIM (fail closed) */
    GZ_PROFILE_INTERIM = 1,   /* exit.md 3.2: every input below the root has the host-only timeout leaf; no payout */
    GZ_PROFILE_DESIGN2 = 2,   /* exit.md 3.1 and 3.3 on the bytes, and the payouts verified */
    /* solo-2 (SOLO-TREE.md 2; terms.md 4.2b): design 2's bytes, every node of
     * two or more members, every output no node spends an anchor or a
     * channel, KeyAgg(host, member) BIP 86, in member order, no spare; and
     * the payouts verified. The bytes alone credit nothing:
     * gz_tree_zb_decide treats it as it treats UNKNOWN, and only
     * gz_tree_zb_decide_solo, told that the member's path is held fully
     * signed for the live attempt (safety-rule.md 3a), allows a credit. */
    GZ_PROFILE_SOLO = 3
} gz_tree_profile_t;

typedef struct {
    /* The held tree. Read: n_members, n_nodes and, per node, tx and tx_len
     * (the bytes), txid (checked against the bytes), first and count (the
     * signers). Every other field (parent, kind, cltv, the merkle root, the
     * output fields, nsequence) is ignored: a node's parent is the earlier
     * node whose txid its outpoint names. So a struct filled from the signing
     * engine's items gives the same answer as one gz_tree_build filled. */
    const gz_tree_t *t;
    const gz_tree_participant_t *participants;   /* host first: the factory keys */
    size_t n_participants;                       /* t->n_members + 1 */
    const uint8_t *funding_txid;                 /* 32, internal order: what the root spends */
    uint32_t funding_vout;
    uint32_t end_height;                         /* E: the INTERIM timeouts are E - 5 (2j - 1) and E - 10 (j - 1) */
    uint32_t lstock_csv;                         /* design 2: the spare-liquidity delay; 0: the import's default */
    /* Design 2's payouts (exit.md 3.1). None exist before the #508
     * re-import: with n_payouts 0 or no verifier no tree is design 2. The
     * verifier runs exit.md 3.3's reader checks on every held payout and
     * returns 1 only if all pass. It MUST also check what the bytes check
     * here leaves out: every amount other than the anchors', and the tree's
     * byte equality to the rebuild (safety-rule.md 12). A DESIGN2 answer is
     * valid only with such a verifier. */
    size_t n_payouts;
    int (*design2_payouts)(void *ctx, const gz_tree_t *t);
    void *design2_ctx;
    const gz_tree_crypto_t *crypto;
} gz_tree_profile_in_t;

/* The profile, from the bytes alone:
 *   every node one input, no scriptSig, version 3, lock time 0, its txid
 *   its bytes' hash; node 0 spends the funding outpoint; every other node
 *   spends an output of an earlier node, and no output is spent twice;
 *   INTERIM: every output a node spends is the P2TR key of host + its
 *   signers tweaked with the one leaf <h> CLTV DROP <host> CHECKSIG, h the
 *   INTERIM height at its place on the path; and no payout is held;
 *   DESIGN 2: every such output is key-path only (BIP 86, no script); every
 *   input's nSequence is 1; every output no node spends is an anchor (P2A,
 *   240 sat), a key-path-only output of the node's signers, or (one per
 *   one-member node) the spare liquidity, the signers tweaked with
 *   <csv> CSV DROP <host> CHECKSIG; and at least one payout is held and the
 *   verifier passes them all;
 *   SOLO: as DESIGN 2 up to the unspent outputs, then every node has two or
 *   more members and every output no node spends is an anchor (P2A, 240 sat)
 *   or member m's channel, KeyAgg(host, m) with no script, the node's
 *   members each exactly once, in member order, with the outputs into its
 *   child nodes; and the verifier (the solo tree's: exit.md 3.1a) passes;
 *   anything else: UNKNOWN. */
gz_tree_profile_t gz_tree_profile(const gz_tree_profile_in_t *in);
/* SOLO-TREE.md 2 (revssb M5): 1 if the profile of the held bytes is the one
 * the saved records' row (gz_tree_saved_form) names: INTERIM for INTERIM,
 * DESIGN2 for design 2 rule 0 or rule 1, SOLO for the solo tree. Anything
 * else, UNKNOWN included, is a disagreement and refuses the factory as a
 * record mismatch does. */
int gz_tree_profile_form_agree(gz_tree_profile_t profile, uint8_t form);

typedef enum {
    GZ_ZB_OK = 0,            /* the change may be credited */
    GZ_ZB_REFUSED,           /* a credit in a factory that is not design 2: refused, nothing credited */
    GZ_ZB_GATE_FAILED        /* the factory already holds a balance and fails the gate: fail closed
                                (safety-rule.md 12: credit nothing more, never lower the owed amount,
                                raise gate_failed, leave alone by the held path) */
} gz_zb_t;
/* The gate's decision. `owed_held` is what the member is owed in the
 * factory now, `owed_new` what it would be owed after the change. Design 2:
 * OK. Otherwise: GATE_FAILED if owed_held > 0; REFUSED if owed_new > 0; OK
 * only when both are 0. */
gz_zb_t gz_tree_zb_decide(gz_tree_profile_t profile, uint64_t owed_held, uint64_t owed_new);
/* Derive and decide in one call, so no caller can pass a stale profile. The
 * derived profile goes to *profile when it is not NULL. A NULL `in` is
 * UNKNOWN. */
gz_zb_t gz_tree_zb_check(const gz_tree_profile_in_t *in, uint64_t owed_held, uint64_t owed_new,
                         gz_tree_profile_t *profile);

/* ----------------------------------------------------- the host: H1 */

typedef struct {
    size_t n_members;
    const uint8_t *acked;              /* acked[i] = 1: member i's round_ack is held and valid */
    size_t n_nodes;
    const uint8_t *signed_ok;          /* signed_ok[j] = 1: node j is fully signed and verified */
    const uint8_t *proposed_tx; size_t proposed_len;   /* funding_tx as sent in round_propose */
    const uint8_t *to_sign_tx; size_t to_sign_len;     /* what the host is about to sign */
    /* The scripts of the outputs the funding transaction spends, in input order. */
    const uint8_t *const *prev_scripts; const size_t *prev_script_lens;
    size_t n_prev;                     /* how many: must equal the transaction's inputs */
} gz_tree_h1_in_t;
typedef enum {
    GZ_H1_OK = 0,
    GZ_H1_ACK_MISSING,      /* a chosen member's ack is not held */
    GZ_H1_UNSIGNED,         /* a tree transaction is not fully signed and verified */
    GZ_H1_TX_DIFFERS,       /* not exactly the transaction in the proposal */
    GZ_H1_TX_INVALID,       /* the proposed transaction does not parse */
    GZ_H1_NOT_SEGWIT,       /* an input spends a non-witness output, or has a scriptSig */
    GZ_H1_ARGUMENT,
    GZ_H1_EMPTY,            /* no member or no tree transaction: nothing to fund */
    GZ_H1_PREV_COUNT        /* not one spent script per input */
} gz_h1_t;
/* Returns GZ_H1_OK only if the host may sign the funding now; `at` (may be
 * NULL) names the member, node or input that failed. */
gz_h1_t gz_tree_h1(const gz_tree_h1_in_t *in, size_t *at);

/* ------------------------------------------- design 2: the payouts (payout.c)
 *
 * docs/design-2026-12/DESIGN-2-BUILD.md 1.2 to 1.4 and 2.5; safety-rule.md
 * SR-6, SR-7 (proposed). Built on tentative owner decisions (2026-12-07).
 * Every shared output of a D2 tree gets one payout with lock time E that pays
 * the members under it and nothing to the host, except the anchors and an
 * output whose child is not fixed (gz_tree_payout_on_child: a child with a
 * relative lock above 1, a replaceable state, gets none; the leaf kickoff's
 * output into a leaf transaction of more than one member gets none, the
 * 1.1.0 blocker of exit.md 3.1):
 *   DISTRIBUTION  the funding output: one output per member, in member order;
 *                 each its payout capacity + an equal share of what is left
 *                 after the fee and anchor, the remainder of that division
 *                 to the first member (the import's
 *                 factory_compute_distribution_outputs_balanced, the branch
 *                 that reads each capacity from the member's leaf); nSequence
 *                 0xFFFFFFFE (C8 distribution row)
 *   TREE          a fixed kickoff's output into a child kickoff: one output
 *                 per member under it, each its payout capacity + an equal
 *                 share of the rest, the remainder to the fee (#508's rule);
 *                 and the KICKOFF PAYOUT (B0-1; exit.md 3.1, KP, owner OD-1
 *                 (a), 2026-12-12): the same rule on the leaf kickoff's
 *                 output into a one-member leaf transaction, so one output to
 *                 that member: the output less the fee and anchor
 *   CHANNEL       the channel output: value - fee - anchor to the member
 *   SPARE         the spare liquidity: value - fee - anchor to the member,
 *                 only when that is at least 546; otherwise no payout
 * The PAYOUT CAPACITY of a member is its channel output (SR-6). Each payout
 * pays the tree rate for its own size, ceil(R x gz_tree_vsize(k) / 1000)
 * with k its member outputs, and a 240-sat P2A last; nSequence 1 except the
 * distribution. Amounts here (piece B3); bytes and sighashes in piece B4. */
#define GZ_PAYOUT_MAX_MEMBERS 230      /* FACTORY_MAX_DIST_CLIENTS: one TRUC transaction of at most 10,000 vB */
/* The distribution, a payout on each of at most GZ_TREE_MAX_NODES - 1 tree
 * inputs below the root (the kickoff payouts included, B0-1), and a channel
 * and a spare payout per member. */
#define GZ_PAYOUT_MAX         (GZ_TREE_MAX_NODES + 2 * GZ_TREE_MAX_MEMBERS)
#define GZ_PAYOUT_DIST_NSEQUENCE 0xfffffffeu
enum { GZ_PAYOUT_DISTRIBUTION = 1, GZ_PAYOUT_TREE = 2, GZ_PAYOUT_CHANNEL = 3, GZ_PAYOUT_SPARE = 4 };

typedef struct {
    uint8_t kind;               /* GZ_PAYOUT_* */
    int16_t node;               /* the tree transaction whose output it spends; -1: the funding output */
    uint8_t vout;               /* that output's index; meaningless for the distribution
                                 * (node -1): its funding vout is spent_vout, which may
                                 * exceed 255 */
    uint16_t first, count;      /* members paid, [first, first + count), in member order */
    uint8_t spent_txid[32];     /* internal order */
    uint32_t spent_vout;
    uint64_t spent_amount;
    uint8_t spent_script[34];
    uint64_t share;             /* TREE, DISTRIBUTION: each member's amount above its payout capacity
                                   (DISTRIBUTION: the first member also gets the remainder);
                                   CHANNEL, SPARE: the amount paid */
    uint64_t fee;               /* what the payout leaves to miners: spent - anchor - every output */
    uint64_t anchor;            /* the P2A's value */
    /* For the signers (host, then members [first, first + count)): the
     * untweaked aggregate of the spent output, its one leaf if any (the
     * spare's CSV leaf), and the BIP 341 tweak of the key path. */
    uint8_t internal[32];
    uint8_t has_merkle;
    uint8_t merkle[32];
    uint8_t tweak[32];
} gz_payout_t;

/* Large (about 100 kB): allocate it, do not put it on the stack. */
struct gz_payouts {
    uint32_t n_members;
    uint32_t end_height;        /* E: every payout's lock time */
    uint64_t tree_feerate;      /* R, satoshis per 1,000 vbytes */
    uint64_t capacity[GZ_TREE_MAX_MEMBERS];   /* each member's payout capacity: its channel output */
    uint16_t n;                 /* payouts; p[0] is the distribution transaction */
    gz_payout_t p[GZ_PAYOUT_MAX];
};

typedef enum {
    GZ_PAYOUT_OK = 0,
    GZ_PAYOUT_ARGUMENT,         /* NULL, member count, E 0 or a Unix time, a rate with no payable fee */
    GZ_PAYOUT_NOT_D2,           /* a tree transaction with a timeout leaf or an nSequence other than 1 */
    GZ_PAYOUT_TOO_MANY,         /* more than 230 members under one output (the funding included) */
    GZ_PAYOUT_SHORT,            /* an output below its members' payout capacities + fee + anchor */
    GZ_PAYOUT_DUST,             /* a channel payout below 546 */
    GZ_PAYOUT_SCRIPT,           /* a payout script that is not exactly OP_1 0x20 <32 bytes> (SR-6) */
    GZ_PAYOUT_BUFFER            /* the caller's buffer is too small */
} gz_payout_err_t;

/* P(r) of terms.md 4.4: ceil(r x 125 / 1000) + the anchor, the reserve the
 * writer adds to every channel so that the channel payout pays at least
 * channel_sat. 253 at 100 sat/kvB. GZ_TREE_FEE_INVALID if r has no payable fee. */
uint64_t gz_tree_payout_reserve(uint64_t feerate);

/* Every payout of the D2 tree `t` at end height E and rate R, in this order:
 * the distribution transaction, then by node and output index the tree,
 * channel and spare payouts. Stops at the first refusal. */
gz_payout_err_t gz_tree_payouts(const gz_tree_t *t, uint32_t E, uint64_t feerate, gz_payouts_t *out);

/* B0-1 (docs/design-2026-12/INVERSION-PLACEMENT.md 6, "classify each output
 * by its child"): 1 if the output of kind `out_kind` (GZ_OUT_CHILD or
 * GZ_OUT_STATE) spent by `child` gets a payout at E, else 0. A child is fixed
 * when its BIP 68 relative lock is at most 1 block: nSequence with bit 31 set
 * (no lock) or a block lock of 0 or 1; a time-based lock or a block lock
 * above 1 (a replaceable state) is not, and gets no payout (5.4 (a')'s floor
 * is not built, so none). GZ_OUT_STATE also needs exactly one member under
 * the child (the K = 1 rule of exit.md 3.1 and safety-rule.md C8). Any other
 * kind: 0. */
int gz_tree_payout_on_child(uint8_t out_kind, const gz_tree_node_t *child);
/* The payout invariant of exit.md 3.1 and safety-rule.md C8 (KP draft 3),
 * for one member: a payout paying it `pays` may be signed only if every
 * state that can later spend the output pays it at most that at E, here the
 * largest such amount `later_at_end`. 1 if pays >= later_at_end. */
int gz_payout_invariant_ok(uint64_t pays, uint64_t later_at_end);

/* What payout `p` pays member `m` (0 if m is not among its members). */
uint64_t gz_payout_amount(const gz_payouts_t *ps, const gz_payout_t *p, uint32_t m);

/* Piece B4: the unsigned bytes of payout `p`, its txid and its BIP 341
 * sighash (key path, SIGHASH_DEFAULT, input 0 spending p->spent_amount
 * under p->spent_script). Version 3; one input, the spent output, empty
 * scriptSig, nSequence 1 (the distribution 0xFFFFFFFE); one output per member
 * in member order, to scripts[m] (member m's payout script, exactly a 34-byte
 * P2TR, else GZ_PAYOUT_SCRIPT), with gz_payout_amount; the P2A last; lock
 * time E. gz_payout_tx_len(p) bytes, at most 64 + 43 x 230. */
size_t gz_payout_tx_len(const gz_payout_t *p);
gz_payout_err_t gz_payout_tx(const gz_payouts_t *ps, const gz_payout_t *p, const uint8_t (*scripts)[34], uint8_t *buf,
                             size_t cap, size_t *len, uint8_t txid[32], uint8_t sighash[32]);

/* ----------------------- OD-16 (b): the exit-cost display (display only) */

/* Owner decision OD-16 (b), 2026-12-13: no host reserve by default; the
 * member's exit cost is shown before joining (terms.md 4.2a "The display";
 * exit.md 5.10; docs/design-2026-12/SPARE-LIQUIDITY.md 6). These functions
 * only compute figures to show: nothing here signs, refuses or sizes
 * anything, and terms.md 9's max_exit_cost still compares gz_exit_cost_worst.
 * Rates in sat/kvB; R is the terms' tree_feerate.
 *
 * A stall state is a point at which the host can stop publishing the
 * member's path at E; the member then sends the payout (or the distribution
 * transaction) of size V that pays it `pay`:
 *   bump(V, r)  = 0 if the keyless anchor-only child (65 vB) on the 240-sat
 *                 anchor reaches r: (ceil(R V / 1000) + 240) 1000 >= r (V + 65);
 *                 else max(0, ceil(r (V + 111) / 1000) - ceil(R V / 1000))
 *   short(s, r) = max(0, bump(V_s, r) - (pay_s - channel_sat))
 *   C_leaf(r)   = max short over the states that pay this member alone
 *               = bump(124, r), the channel payout's (it pays channel_sat exactly)
 *   C_factory(r)= max short over every state, a shared one counted as if this
 *                 member bumped it alone (fail closed): shown, never reserved
 * Leaving alone now (U-1): the bumps of the d + 2 tree steps of the costliest
 * path, plus channel.md 6.4's C_commit(r, 0) + C_sweep(r) at commit_feerate R
 * (its floor, CN-15, so the largest C_commit).
 * [MILESTONE-ONLY] MT-64: C_leaf counts the one-member (K = 1) leaf's own
 * states against a fixed capacity. Real 1.0: in K > 1 leaves the member's
 * figure is coverage I1 over every frontier of its path
 * (docs/full-scope/02-liquidity-sales.md 6); C_leaf stays for K = 1 leaves. */
#define GZ_EXIT_COST_ANCHOR_ONLY_VB   65   /* the keyless child spending the anchor alone */
#define GZ_EXIT_COST_RELAY_INCR_29    100  /* sat/kvB: Core 29's incremental relay rate (the 11,680 pin) */
#define GZ_EXIT_COST_COMMIT_VB        197  /* channel.md 6.4 V_cm(0) */
#define GZ_EXIT_COST_COMMIT_AO_VB     82   /* V_ao */
#define GZ_EXIT_COST_COMMIT_WC_VB     169  /* V_wc */
#define GZ_EXIT_COST_COMMIT_ANCHOR    330  /* the member-keyed anchor */
#define GZ_EXIT_COST_SWEEP_VB         137  /* V_sw */
#define GZ_EXIT_COST_COMMIT_HTLC_VB   43   /* channel.md 6.4: V_cm(k) = 197 + 43·k */
#define GZ_EXIT_COST_COMMIT_MAX_HTLC  8    /* channel.md 7.5: at most 4 + 4 payment outputs per commitment */
#define GZ_EXIT_COST_FIXED_RATES      3    /* 1, 10 and 50 sat/vB, the decision's columns */
/* The i-th fixed rate in sat/kvB (0: 1,000, 1: 10,000, 2: 50,000), 0 past the
 * last. A function, not an exported table: the core holds no data object
 * (tools/check-core-isolation.sh; a sanitizer build gives an exported const
 * table a writable ODR indicator). */
uint64_t gz_exit_cost_fixed_rate(size_t i);

/* bump(V, r) above, for one pre-signed transaction of `vsize` vB at R. */
uint64_t gz_exit_cost_bump(uint64_t R, uint64_t r, uint32_t vsize);
/* C_leaf(r) = bump(124, r). */
uint64_t gz_exit_cost_leaf(uint64_t R, uint64_t r);
/* C_leaf's worst pin, shown beside it: the larger of a stranger's P2A pin on
 * the 124-vB payout (gz_exit_step_cost pinned, 11,337 at T1-4, 10 sat/vB)
 * and the host's leaf transaction pinned just below r with a 1,000-vB child,
 * which the kickoff payout's package must replace at Core 29's incremental
 * rate (11,680); C_leaf itself when the payout's own rate reaches r. */
uint64_t gz_exit_cost_leaf_pinned(uint64_t R, uint64_t r);
/* The solo tree's C_E worst pin (exit.md 5.10a, 6.4a step 3; D-solo5-5), shown
 * beside it: the larger of a stranger's P2A pin on the 124-vB channel payout
 * and the host's commitment competing for the channel output, at its largest
 * (V_cm(8) = 541 vB, every payment output channel.md 7.5 allows) held just
 * below r with a 1,000-vB child, which the payout's package must replace at
 * the 1 sat/vB incremental relay fee (15,631 at T1-4, 10 sat/vB). The P2A pin
 * needs the payout's own rate below r; the commitment competes whatever R is
 * (14,404 at R = r = 10 sat/vB), so the figure is never C_E alone. */
uint64_t gz_exit_cost_channel_pinned(uint64_t R, uint64_t r);
/* channel.md 6.4: C_commit(r, 0) + C_sweep(r), with f_cm at R. */
uint64_t gz_exit_cost_commitment(uint64_t R, uint64_t r);

/* The figures at one rate. */
typedef struct {
    uint64_t feerate;               /* r */
    uint64_t leaf_sat;              /* C_leaf: the host left the member's own leaf at E */
    uint64_t leaf_pinned_sat;       /* its worst pin */
    uint64_t factory_sat;           /* C_factory: the member alone pushes the shared levels at E */
    uint64_t leave_now_sat;         /* leaving alone now: tree steps, commitment and sweep */
    uint64_t leave_now_pinned_sat;  /* the same with exit.md 5.10's worst pin on every tree step
                                     * (gz_exit_step_cost pinned; the commitment's pin is not modelled) */
    uint64_t room_sat;              /* receiving room without a reserve: channel_sat */
    uint64_t room_with_reserve_sat; /* with the opt-in reserve C_leaf: channel_sat - C_leaf (0 below) */
} gz_exit_cost_rate_t;

/* The figures for terms `o` (a design-2 tree) at each of `rates[0..n)`, with
 * C_factory over every member position of the tree the builder makes at
 * `members` (0: the terms' target, or the largest count below it the shape
 * table allows), built here with placeholder keys into the caller's `tree`
 * and `ps` (amounts do not depend on keys; nothing built here is signed or
 * kept). *members_used is that count. A rate of 0 is r's default. 1, or 0
 * with every row zeroed if no tree builds, R is out of bounds or a rate is
 * above GZ_EXIT_PLANNING_MAX. */
int gz_exit_cost_rates(const gz_terms_outer_t *o, uint32_t members, const uint64_t *rates, size_t n,
                       gz_tree_t *tree, gz_payouts_t *ps, gz_exit_cost_rate_t *out, uint32_t *members_used);
/* Solo tree, piece 5 (exit.md 5.10a): as gz_exit_cost_rates for a factory
 * of leaf form `form` (PAIR: gz_exit_cost_rates exactly). SOLO: the solo
 * tree solo-2 builds (gz_tree_params_solo, spare rule 0); C_leaf = C_E, the
 * channel payout's bump, still the opt-in reserve's figure (D-solospec-6);
 * its pin a stranger's P2A pin on the channel payout, there being no leaf
 * transaction for the host to pin (D-solo5-2); C_factory over every stop of
 * every member's path (the distribution, each tree payout, the channel
 * payout), 5.10a's formula, which is 5.10's over the solo tree's payouts;
 * leaving alone now over the d tree transactions plus the commitment and its
 * sweep. Any other form: 0, rows zeroed. Not called with SOLO for a real
 * factory before solo-6. */
int gz_exit_cost_rates_form(const gz_terms_outer_t *o, uint32_t members, const uint64_t *rates, size_t n, uint8_t form,
                            gz_tree_t *tree, gz_payouts_t *ps, gz_exit_cost_rate_t *out, uint32_t *members_used);

/* ------------------------------ design 2: the member's checks (C1 to C3) */

/* Built on tentative owner decisions (2026-12-07); DESIGN-2-BUILD.md 4.1
 * pieces C1 to C3. gz_tree_member_check runs these when the member's own
 * profile is D2; each is exposed so a held tree can be checked again (C4)
 * and so the tests can reach every row. Each returns GZ_CHK_OK or the first
 * row that failed, with *at the node, member or payout it concerns (-1 if
 * none). */

/* C1 under D2, on every node of `t` (built from `bi`), not only the member's
 * path: no node has a timeout (CLTV 0) or a Merkle root; every spent output,
 * the leaf kickoff's output into the leaf transaction included (D2-13R), is
 * exactly the BIP 86 key of the MuSig2 aggregate of its signers (the host,
 * then its members), recomputed here (GZ_CHK_C8_SCRIPT_PATH, reason 9: the
 * INTERIM timeout leaf is refused here); every input's nSequence, in the
 * bytes, is 1; every output is a child or state output equal to the script
 * its spender spends, the channel equal to the leaf transaction's own
 * script, the spare exactly that aggregate with its one CSV leaf of
 * bi->lstock_csv, or the 240-sat P2A (else GZ_CHK_C5_UNKNOWN_PATH, reason 1). */
gz_chk_t gz_tree_d2_tree_check(const gz_tree_t *t, const gz_tree_build_in_t *bi, const gz_tree_crypto_t *cr,
                               int32_t *at);

/* C3's amount rows (terms.md 4.4): every channel output at least
 * channel_sat + P(R) (GZ_CHK_C8_CHANNEL_RESERVE, *at the member), the member
 * `own`'s at least max(channel_sat, own_min) + P(R) (GZ_CHK_C8_CHANNEL_OWN),
 * every spare-liquidity output at least 546 (GZ_CHK_C8_SPARE_DUST). */
gz_chk_t gz_tree_d2_amounts(const gz_tree_t *t, uint64_t channel_sat, uint64_t own_min, uint32_t own,
                            uint64_t feerate, int32_t *at);

/* terms.md 4.2a step 4, spare rule 1, on the bytes of every node of `t`,
 * independently of both builders: every leaf transaction pays exactly c to
 * output 0, S_min(R) to output 1 and 240 to its anchor; every leaf kickoff's
 * output and every fixed node's output j is exactly R1 of the subtree it
 * funds, computed here from the tree's own nodes; every input equals its
 * outputs plus its fee ceil(R x vsize / 1000); and the root's input is
 * `funding`. GZ_CHK_C8_RULE1_AMOUNT (*at the node) on any difference,
 * GZ_CHK_C5_UNKNOWN_PATH on a node of another form. */
gz_chk_t gz_tree_r1_amounts(const gz_tree_t *t, uint64_t capacity, uint64_t feerate, uint64_t funding,
                            int32_t *at);
/* terms.md 4.2a step 5: every leaf's spare payout exists
 * (GZ_CHK_C2_SPARE_PAYOUT, reason 1, *at the member) and pays exactly
 * S_min(R) - fee(1) - 240 (546 at 100 sat/kvB; else GZ_CHK_C8_RULE1_AMOUNT). */
gz_chk_t gz_tree_r1_spare_payouts(const gz_tree_t *t, const gz_payouts_t *ps, uint64_t feerate, int32_t *at);

/* C3, messages.md 7.2 record 24's design-2 bounds on E for a member with
 * counted tip T (0: none, refused), deepest leaf depth D, the proposal's
 * spare delay S and the member's constants (A, B, M; F its funding
 * deadline): E > T + X + 6 with X = (B - 1) + (D + 3) A + M, else
 * GZ_CHK_C8_END_LOW; E <= T + F + lifetime + wind-down + (B - 1) + S +
 * (D + 3) A + M + 6, else GZ_CHK_C8_END_HIGH. E 0 and Unix times are
 * refused before (GZ_CHK_C8_END_ZERO, GZ_CHK_C8_END_LOCKTIME). */
gz_chk_t gz_tree_d2_end_height(uint32_t E, uint32_t tip, uint8_t D, uint32_t lstock_delay,
                               const gz_terms_outer_t *o, const gz_tree_conditions_t *cond);

/* solo-2 (safety-rule.md 3a, the solo end-height row; messages.md 7.2 record
 * 24's solo bounds; exit.md 4.4a): as gz_tree_d2_end_height for a solo tree,
 * with no spare delay and the solo path's D + 1 allowances: E > T + X + 6
 * with X = (B - 1) + (D + 1) A + M, else GZ_CHK_C8_END_LOW; E <= T + F +
 * lifetime + wind-down + X + 6, else GZ_CHK_C8_END_HIGH; no counted tip (T
 * 0) GZ_CHK_C8_END_LOW. E 0 and Unix times are the caller's, as for the
 * design-2 bound. Not called before solo-6 (record 54 is refused first). */
gz_chk_t gz_tree_solo_end_height(uint32_t E, uint32_t tip, uint8_t D, const gz_terms_outer_t *o,
                                 const gz_tree_conditions_t *cond);

/* C2 on record 64: exactly n_members scripts (GZ_CHK_C2_PAYOUTS_MISSING
 * when none), each OP_1 0x20 <32 bytes> (GZ_CHK_C2_PAYOUT_SCRIPT, reason
 * 128), the one at `own` equal to own_script (GZ_CHK_C2_OWN_SCRIPT, reason
 * 128), pairwise distinct (GZ_CHK_C2_DUPLICATE_SCRIPT, reason 130). */
gz_chk_t gz_tree_d2_scripts(const uint8_t (*scripts)[34], size_t n_scripts, uint32_t n_members, uint32_t own,
                            const uint8_t *own_script, int32_t *at);

/* C2 on the payouts of member `own`'s payout path (exit.md 3.3), `ps` the
 * rules' rebuild of `t` (gz_tree_payouts): the distribution, the tree payout
 * of every fixed kickoff's output on the path, the kickoff payout on the
 * leaf kickoff's output exactly when gz_tree_payout_on_child says so (B0-1;
 * missing: GZ_CHK_C2_PAYOUT_PATH; present where it may not be, or a tree
 * payout on any other output of the leaf kickoff: GZ_CHK_C2_PAYOUT_DIFFERS),
 * the channel payout, and the
 * spare payout exactly when the spare pays 546 after its fee and anchor:
 * each present once (GZ_CHK_C2_PAYOUT_PATH). The kickoff payout must also
 * keep the payout invariant (gz_payout_invariant_ok): it pays the member at
 * least its channel and spare payouts together (GZ_CHK_C2_CAPACITY). For each, its bytes
 * (gz_payout_tx into `buf`): the spent output is the tree's (txid, index,
 * amount, script), its members are the members under that output, the lock
 * time is E and nSequence 1 (the distribution 0xFFFFFFFE)
 * (GZ_CHK_C2_PAYOUT_DIFFERS); its outputs are exactly the members' scripts
 * in order and a 240-sat P2A last (GZ_CHK_C2_HOST_OUTPUT); the member gets
 * at least its own channel output from the distribution and every tree
 * payout, and its channel output less P(R) from its channel payout
 * (GZ_CHK_C2_CAPACITY); every satoshi spent is paid out, the fee exactly
 * the rate's for the size, plus the division's remainder on a tree payout
 * (GZ_CHK_C2_PAYOUT_DIFFERS). */
gz_chk_t gz_tree_d2_payout_check(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34],
                                 uint32_t own, uint8_t *buf, size_t cap, int32_t *at);

/* messages.md 7.2 record 44 from a transaction's bytes: its lock time (u32),
 * then each output, amount (u64), script length (u8), script, big-endian.
 * Returns the length, or 0 if `tx` does not parse or `cap` is too small. */
size_t gz_tree_record44(const uint8_t *tx, size_t len, uint8_t *out, size_t cap);

/* G1 (signing-round.md 5, S2): the tree digest of messages.md 7.12 for a
 * design-2 creation round, whose one tier holds every node of `t` and then
 * every payout of `ps` (gz_tree_payouts' order, the distribution first) as
 * items n_nodes, n_nodes + 1, ...: each its spent output, its sighash
 * (gz_payout_tx with `scripts`, the bytes into `buf`), key path, its tweak
 * (the spare payout's with the CSV leaf) and its signers, the host then
 * participants 1 + first .. first + count. It equals the signing engine's
 * gz_sign_tree_digest of that definition, so C7 compares what the engine
 * records. 1, or 0 if a payout's bytes cannot be made (fail closed). */
int gz_tree_d2_digest(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34], const uint8_t chain[32],
                      const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t funding_amount,
                      const gz_tree_participant_t *parts, size_t np, uint8_t *buf, size_t cap, uint8_t out[32]);
/* The round identifier of spec/signing-round.md 3 (messages.md 7.1) for a
 * design-2 creation round: one tier holding the tree's nodes, then every
 * payout of `ps` with record 64's `scripts` (gz_payout_tx into `buf`), the
 * items as gz_tree_d2_digest has them. 0 on a NULL, a payout that does not
 * build, or `ps` not of `t`; 1 and `out` otherwise. */
int gz_tree_d2_round_id(const gz_tree_t *t, const gz_payouts_t *ps, const uint8_t (*scripts)[34], const uint8_t chain[32],
                        const uint8_t host_key[33], const uint8_t outer_digest[32], const uint8_t terms_digest[32],
                        const uint8_t funding_txid[32], uint32_t funding_vout, uint64_t funding_amount,
                        const gz_tree_participant_t *parts, size_t np, const uint8_t host_random[32], uint8_t *buf,
                        size_t cap, uint8_t out[32]);

/* ------------------------------------- design 2: the host's proposal (H1)
 *
 * Built on tentative owner decisions (2026-12-07); DESIGN-2-BUILD.md 4.1
 * piece H1, terms.md 4.4 and 4.5, exit.md 3.3 and 5.9. The host's side of
 * what gz_tree_member_check checks under the D2 profile: the funding with
 * P(R) on every channel (gz_tree_params_profile with GZ_TREE_PROFILE_D2
 * gives the amount to fund), the end height E placed after the wind-down,
 * the members' payout scripts (record 64), the distribution (record 44) and
 * one tier holding every tree transaction and every payout. */

/* terms.md 4.5: E = tip + F + lifetime + wind-down + (B - 1) + S + (D + 3) A
 * + M_host, so that the host can force every silent member out after the
 * wind-down and sweep each forced member's spare liquidity (S blocks after
 * its leaf transaction) before any payout is valid. With the signet
 * constants and S = 144 that is 178, 184 and 190 blocks after the end of
 * the wind-down at D = 1, 2, 3. `F` is the host's funding deadline in blocks,
 * `S` the proposal's spare delay (0: 144). Returns 0 with no tip, B = 0, or
 * an E that would be read as a Unix time (500,000,000 or more). */
uint32_t gz_tree_d2_place_end(uint32_t tip, uint32_t F, const gz_terms_outer_t *o, uint8_t D, uint32_t S,
                              const gz_exit_consts_t *c);

#ifdef GZ_SOLO_TEST_BUILD
/* exit.md 4.4a, the solo tree's placement, in the test builds' copy alone (SOLO-SWITCHES.md row 3):
 * E = tip + F + lifetime + wind-down + (B - 1) + (D + 1) A + M_host; no spare, so no S. 22, 28 and 34 blocks after
 * the end of the wind-down at D = 1, 2, 3 with the signet constants. 0 as gz_tree_d2_place_end. */
uint32_t gz_tree_solo_place_end(uint32_t tip, uint32_t F, const gz_terms_outer_t *o, uint8_t D,
                                const gz_exit_consts_t *c);
/* 3, in the test builds' copy of this library and nowhere else: what is compiled for that copy asks for it once, so
 * that it cannot be linked with the library a release links (top-level CMakeLists.txt, "The solo tree's switch"). */
uint32_t gz_tree_solo_copy(void);
#endif

typedef enum {
    GZ_D2H_OK = 0,
    GZ_D2H_ARGUMENT,        /* a NULL input, a participant count outside 4..257, no funding set */
    GZ_D2H_TERMS,           /* the terms give no tree for this many members */
    GZ_D2H_FEERATE,         /* R below 100 sat/kvB (terms.md 4.4): no Gazpacho member signs it */
    GZ_D2H_FUNDING,         /* funding_amount is not R(root) with P(R) on every channel */
    GZ_D2H_END,             /* no end height can be placed (gz_tree_d2_place_end gave 0) */
    GZ_D2H_SCRIPTS,         /* a payout script that is not OP_1 0x20 <32 bytes>, or two equal */
    GZ_D2H_TREE,            /* the rules build no tree from these inputs */
    GZ_D2H_PAYOUTS,         /* the payouts cannot be built (above 230 members, short, dust) */
    GZ_D2H_SELF_CHECK,      /* a member's own check of its path would refuse (the host's fail-closed check) */
    GZ_D2H_BUFFER           /* a work buffer too small */
} gz_d2h_err_t;

typedef struct {
    const gz_terms_outer_t *outer;      /* the lobby's frozen outer terms */
    uint32_t tip;                       /* the host's counted tip at proposal time */
    gz_exit_consts_t consts;            /* the host's: B, A, M_host (terms.md 4.5) */
    uint32_t funding_deadline_blocks;   /* F */
    uint32_t lstock_delay;              /* S; 0: GZ_TREE_LSTOCK_DEFAULT */
    const uint8_t (*payout_scripts)[34];   /* one per member, member order: each from its ready */
    const gz_tree_crypto_t *crypto;
    /* Work space and results (large: heap). */
    gz_tree_t *tree;                    /* the D2 tree the proposal builds */
    gz_payouts_t *payouts;              /* its payouts, gz_tree_payouts' order */
    uint8_t *rec44; size_t rec44_cap;   /* record 44: p->distribution points here */
    uint8_t *buf; size_t buf_cap;       /* a payout's bytes, at least GZ_PAYOUT_TX_MAX */
} gz_tree_d2_host_in_t;

/* Fill the design-2 fields of `p`, whose purpose, terms, participants (host
 * first) and funding (outpoint, amount, script, transaction) the caller has
 * set: end height (gz_tree_d2_place_end at the deepest leaf), the anchors,
 * R (the terms'), S, D, k, the layer fields, record 64 (the scripts, by
 * pointer), record 44 (the distribution's lock time and outputs, into
 * rec44), record 52 = 1 (spare rule 1, B0-3: the caller's funding_amount
 * must be R1(root), terms.md 4.2a) and one tier of every tree transaction
 * and every payout. Before it returns GZ_D2H_OK it runs, for every member,
 * the member's own checks of its payout path (gz_tree_d2_amounts,
 * gz_tree_d2_tree_check, gz_tree_d2_payout_check) and rule 1's exact
 * amounts (gz_tree_r1_amounts, gz_tree_r1_spare_payouts), so the host never
 * proposes a tree a Gazpacho member must refuse on those rows. On any refusal `p` may be partly
 * written and must not be sent. */
gz_d2h_err_t gz_tree_d2_propose(const gz_tree_d2_host_in_t *in, gz_tree_proposal_t *p);
#ifdef GZ_SOLO_TEST_BUILD
/* The same for the solo tree (terms.md 4.2b), in the test builds' copy alone (SOLO-SWITCHES.md row 3): the caller's
 * funding_amount must be R_S(root) (gz_tree_params_solo); it fills record 54 = 1 and leaves records 52 and 56
 * absent, places E by gz_tree_solo_place_end, and before GZ_D2H_OK runs steps 4 and 5 of every member's check on the
 * bytes (gz_tree_solo_tree_check, gz_tree_solo_payout_check with record 44). in->lstock_delay must be 0 or 144. */
gz_d2h_err_t gz_tree_solo_propose(const gz_tree_d2_host_in_t *in, gz_tree_proposal_t *p);
#endif

/* ---------------------- the zero-balance gate on a design-2 held set (C4) */

/* Built on tentative owner decisions (2026-12-07). safety-rule.md 12 and
 * DESIGN-2-BUILD.md 4.1 piece C4: a design-2 factory's held set passes the
 * gate only if it is exactly what the rules build again. `held_tx[i]`,
 * `held_len[i]` are the unsigned bytes the member holds and signed: the tree
 * transactions in tree order, then the payouts in gz_tree_payouts' order
 * (the distribution first), as the creation tier lists them (G1). */
typedef struct {
    const gz_tree_build_in_t *bi;      /* the rules' inputs (terms and proposal), profile D2 */
    const gz_tree_crypto_t *crypto;
    uint32_t end_height;               /* E (record 24); the builder's own end height is 0 under D2 */
    uint32_t own;                      /* the member's position, from 0 */
    const uint8_t *own_script;         /* its payout script (34), from its own ready */
    const uint8_t *const *held_tx;
    const size_t *held_len;
    size_t n_held;
    /* work space, the caller's (large): */
    gz_tree_t *t;
    gz_payouts_t *ps;
    uint8_t (*scripts)[34];            /* GZ_TREE_MAX_MEMBERS entries */
    uint8_t *buf;                      /* at least GZ_PAYOUT_TX_MAX bytes */
    size_t cap;
} gz_tree_held_d2_t;

/* The check: the tree rebuilt (gz_tree_build, profile D2) equals the held
 * tree transactions byte for byte, in number and order, and passes
 * gz_tree_d2_tree_check; the payouts rebuilt (gz_tree_payouts at E and the
 * tree's rate) are exactly as many as held; the payout scripts, read from
 * the held distribution transaction's outputs, pass gz_tree_d2_scripts with
 * the member's own; every payout rebuilt with them (gz_payout_tx) equals
 * the held bytes; and gz_tree_d2_payout_check passes on the member's path
 * (its capacity floor, every amount, lock time and nSequence). 1 if all
 * hold, else 0 (fail closed: any NULL, any length, any byte). */
int gz_tree_held_d2_check(const gz_tree_held_d2_t *h);

/* gz_tree_profile_in_t.design2_payouts for a held set: `ctx` is a
 * gz_tree_held_d2_t; 1 only if the tree the profile read from the bytes is
 * the held set's tree (same transactions, in order) and the set passes
 * gz_tree_held_d2_check. */
int gz_tree_held_d2_payouts(void *ctx, const gz_tree_t *t);

/* ------------------- the zero-balance gate on a solo tree's held set (P4)
 *
 * Built on tentative owner decisions (2026-12-07). safety-rule.md 3a, "The
 * zero-balance gate (12) for a solo-tree factory": a member is credited only
 * when it holds, fully signed and verified, every tree transaction of its
 * path, the distribution, every tree payout of its path and its channel
 * payout, and the held tree passes 3a's checks when rebuilt from the saved
 * proposal. There is no kickoff-payout condition. The gate is never lifted:
 * these functions are what it asks of a solo tree, and each refusal names
 * its reason. Nothing here makes a solo factory: every switch on proposing,
 * joining, loading and binding one stays as it is (SOLO-TREE.md 6). */

/* Why the gate credits nothing (GZ_ZBW_OK: it may credit). Appended to,
 * never renumbered: a program may print the number. */
typedef enum {
    GZ_ZBW_OK = 0,
    GZ_ZBW_NOT_HELD = 1,      /* no held attempt for this lobby and funding output, or two, or the engine cannot say */
    GZ_ZBW_NOT_LIVE = 2,      /* a solo attempt held but not live (C11): its funding is not known buried */
    GZ_ZBW_RECORDS = 3,       /* the saved proposal cannot be read, or its records name no tree, or not the tree asked */
    GZ_ZBW_REBUILD = 4,       /* the rules give no tree or no payouts for the saved proposal, or 3a's checks refuse it */
    GZ_ZBW_COUNT = 5,         /* the held items are not exactly the rules' transactions and payouts */
    GZ_ZBW_BYTES = 6,         /* a held item is not, byte for byte, what the rules build (`what`, `item`) */
    GZ_ZBW_OWN_SCRIPT = 7,    /* the payouts do not pay the member's own payout script, or two members share one */
    GZ_ZBW_PAYOUT_RULE = 8,   /* exit.md 3.1a refuses the payouts (`item`: the payout) */
    GZ_ZBW_PROFILE = 9,       /* the byte profile of the held tree is not the one the saved records name */
    GZ_ZBW_PATH = 10,         /* the member's path is not d tree transactions, the distribution, a payout on every
                               * output into a node of the path and the payout of its own channel */
    GZ_ZBW_UNSIGNED = 11,     /* an item of the path has no final signature held (`what`, `item`) */
    GZ_ZBW_SIGNATURE = 12,    /* its final signature is not valid for these bytes under the output it spends */
    GZ_ZBW_KICKOFF = 13,      /* a leaf-pair factory: the kickoff payout of the member's own leaf is not held (B0-3) */
    GZ_ZBW_NOT_DESIGN2 = 14,  /* the held tree is INTERIM, or neither */
    GZ_ZBW_TERMS = 15,        /* solo: the saved proposal's fee rate, fixed levels or funding amount is not what the
                               * lobby's frozen terms give (3a C8), however well the set agrees with itself */
    GZ_ZBW_OWN_KEY = 16,      /* solo: the key at the member's seat is not its own factory key for this lobby (C2) */
    GZ_ZBW_NO_WALK = 17       /* solo: all of the above holds, and the exit engine does not hold the plan and the payouts
                               * of this funding: nothing would send the member's payout at the end date (exit.md 6.4a) */
} gz_zb_why_t;

/* What kind of held item a reason names. */
enum {
    GZ_ZB_ITEM_NONE = 0,
    GZ_ZB_ITEM_TREE_TX = 1,
    GZ_ZB_ITEM_DISTRIBUTION = 2,
    GZ_ZB_ITEM_TREE_PAYOUT = 3,
    GZ_ZB_ITEM_CHANNEL_PAYOUT = 4
};

typedef struct {
    gz_zb_why_t why;
    uint8_t what;             /* GZ_ZB_ITEM_* */
    int32_t item;             /* its index among the held items; -1: none */
} gz_zb_reason_t;

/* gz_tree_held_d2_check for a solo tree: `h->bi` names the solo tree (profile
 * D2, leaf form SOLO, spare rule 0). The tree rebuilt (gz_tree_build) passes
 * gz_tree_solo_tree_check and equals the held tree transactions byte for
 * byte, in number and order; the payouts rebuilt at E and the tree's rate
 * are exactly as many as held; the payout scripts, read from the held
 * distribution, pass gz_tree_d2_scripts with the member's own; every payout
 * rebuilt with them equals the held bytes; gz_tree_solo_payout_check passes.
 * 1 if all hold, else 0 with the reason in *why (NULL: not wanted). */
int gz_tree_held_solo_check(const gz_tree_held_d2_t *h, gz_zb_reason_t *why);

/* gz_tree_profile_in_t.design2_payouts for a held solo set, as
 * gz_tree_held_d2_payouts is for a leaf-pair one. */
int gz_tree_held_solo_payouts(void *ctx, const gz_tree_t *t);

/* The signatures of a held set, one place per held item. */
typedef struct {
    const gz_tree_held_d2_t *held;        /* the set gz_tree_held_solo_check passed: h->t and h->ps are its rebuild */
    const uint8_t (*final_sig)[64];       /* per held item */
    const uint8_t *have_final;            /* per held item: nonzero when its final signature is held */
    /* 1 if `signed_tx` (the item's bytes with the signature as its one witness item) is a valid key-path spend
     * of an output of `amount` and `script` */
    int (*verify)(void *ctx, const uint8_t *signed_tx, size_t len, uint64_t amount, const uint8_t script[34]);
    void *verify_ctx;
    uint8_t *work;                        /* at least GZ_PAYOUT_TX_MAX + 68 bytes */
    size_t work_cap;
} gz_tree_solo_signed_t;

/* The member's path in the held solo set, fully signed and verified: every
 * tree transaction it signs (a chain from the root to the transaction that
 * pays its channel), the distribution, the tree payout on every output into
 * a node of that chain, and the payout of its own channel output, the
 * outpoint gz_tree_solo_channel gives; no other payout names the member.
 * Each one's final signature is held and `verify` accepts it for the held
 * bytes against the output the rebuild says it spends. So a signature made
 * for another attempt (another funding), another member, another lobby's
 * keys or another amount is refused: none of them signs these bytes under
 * this output. 1, or 0 with the reason. */
int gz_tree_solo_path_signed(const gz_tree_solo_signed_t *g, gz_zb_reason_t *why);

/* The decision with the solo tree's condition: a SOLO profile with
 * `solo_signed_live` = 1 (the held set passed gz_tree_held_solo_check under
 * the profile's verifier, gz_tree_solo_path_signed passed and the attempt is
 * live) may be credited as DESIGN2 may; a SOLO profile without it is refused
 * as gz_tree_zb_decide refuses it. Every other profile: gz_tree_zb_decide. */
gz_zb_t gz_tree_zb_decide_solo(gz_tree_profile_t profile, int solo_signed_live, uint64_t owed_held, uint64_t owed_new);

/* ------------------------------------------- the payout cross-check (G43; crosscheck.c)
 *
 * docs/MILESTONE-PLAN.md section 8 (M4); design-2026-12/DESIGN-2-BUILD.md 2.4a;
 * exit.md 3.1, 3.1a and 3.3. Before it signs, the member works out every payout
 * the end date owes from the signed terms and the inputs below, without the
 * builder's code (payout.c, model.c, shape.c; what the two share and what comes
 * from the proposal: crosscheck.c), and compares each payout it is asked to sign:
 * every byte (outpoint, amounts, scripts, their order, the fee left, the lock
 * time), what it spends, who signs it, and the message signed. */
typedef struct {
    const gz_terms_outer_t *terms;      /* the signed terms: shapes, channel_sat, tree_feerate */
    uint8_t leaf_form;                  /* GZ_TREE_LEAF_FORM_*: PAIR is spare rule 1's leaf pair. SOLO is the
                                           seam for solo-6: no member's check passes it yet */
    uint32_t n_members, own;            /* own: this member's place, from 0 */
    const uint8_t *host_key;            /* 33 bytes: the round's factory keys */
    const uint8_t (*member_keys)[33];
    const uint8_t (*scripts)[34];       /* record 64, in member order */
    const uint8_t *own_script;          /* this member's own copy, used for its own outputs */
    const uint8_t *funding_txid;        /* internal order */
    uint32_t funding_vout;
    uint32_t end_height;                /* E, within C8's bounds */
    uint32_t spare_delay;               /* record 32, within C8's bounds */
    const gz_tree_crypto_t *crypto;     /* agg_tweak only */
} gz_xc_in_t;
/* One payout as the member is asked to sign it. */
typedef struct {
    const uint8_t *tx;                  /* unsigned, no witness */
    size_t tx_len;
    uint64_t spent_amount;
    const uint8_t *spent_script;        /* 34 bytes */
    const uint8_t *leaf;                /* the spent output's one leaf hash, or NULL */
    const uint8_t *sighash;             /* the message to sign */
    uint32_t first, count;              /* its signers: the host and members [first, first + count) */
} gz_xc_item_t;
/* Fills *it with payout i; 0 if there is none. What it points to need last
 * only until the next call: each i is asked for once, in order. */
typedef int (*gz_xc_item_fn)(void *ctx, uint32_t i, gz_xc_item_t *it);
/* The n payouts asked for against the member's own, in exit.md 3.1's order
 * (the distribution, then by tree transaction and output). GZ_CHK_OK, or
 * GZ_CHK_C2_PAYOUT_CROSS_CHECK with *at (may be NULL) the first payout that
 * differs, is missing or is one too many; GZ_CHK_CRYPTO if a key could not
 * be aggregated; GZ_CHK_ARGUMENT. */
gz_chk_t gz_tree_payout_cross_check(const gz_xc_in_t *in, gz_xc_item_fn item, void *ctx, uint32_t n, int32_t *at);

#endif

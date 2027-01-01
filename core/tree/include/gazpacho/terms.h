/* The host terms record (spec/terms.md draft 2): decoding, encoding, digests,
 * the receipt checks of section 7, the version and freeze rule of sections 7
 * and 8, and the comparison of section 9.
 *
 * Pure C11: no allocation, no input or output, no global state. Every bound
 * of sections 2 to 5 is checked; a failure names exactly which rule broke
 * (gz_terms_err_t). Decoding is strict: the encoding is canonical (section
 * 2), so equal terms always have equal bytes and equal digests.
 *
 * Signatures and point validity need elliptic-curve arithmetic, which the
 * core does not contain: they go through the crypto provider of tree.h
 * (gz_tree_crypto_t), which the embedding supplies (core/tree/import gives
 * one built on secp256k1). */
#ifndef GAZPACHO_TERMS_H
#define GAZPACHO_TERMS_H

#include <stddef.h>
#include <stdint.h>

#define GZ_TERMS_OUTER_MAX   4096   /* section 2 rule 7 */
#define GZ_TERMS_CURRENT_MAX 1024
#define GZ_TERMS_MAX_SHAPES  250    /* 1,000 bytes of 4-byte entries at least */
#define GZ_TERMS_MAX_INTERIOR 6     /* section 4.1 */
#define GZ_TERMS_MAX_ADJ     36     /* 3 known even types and the 32 odd ones of 64..127 */
#define GZ_TERMS_LEAF_PS     3      /* the only leaf kind of 1.0.0 */

/* Known types (section 3). */
enum {
    GZ_TT_CHAIN = 2, GZ_TT_ALIAS = 3, GZ_TT_HOST_KEY = 4, GZ_TT_DESCRIPTION = 5, GZ_TT_SALT = 6,
    GZ_TT_PROFILE = 8, GZ_TT_TARGET = 10, GZ_TT_MINIMUM = 12, GZ_TT_DEADLINE = 14,
    GZ_TT_SHORTFALL = 16, GZ_TT_READY_WINDOW = 18, GZ_TT_SIGNING_BUDGET = 20, GZ_TT_STEP_TIMEOUT = 22,
    GZ_TT_SHAPES = 24, GZ_TT_LIFETIME = 26, GZ_TT_WINDDOWN = 28, GZ_TT_CHANNEL = 30,
    GZ_TT_FEERATE = 32, GZ_TT_SWITCHES = 34,
    GZ_TT_TREE_DESIGN = 40,                     /* tree_design (SL2-B9; docs/notes/d2-open.md 2) */
    GZ_TT_CLAIM_DELAY = 44,                     /* claim_delay, D (CLAIM-SAFETY 6.6); 42 is another branch's */
    GZ_TT_JOINING_FEE = 64, GZ_TT_FEE_BASE = 66, GZ_TT_FEE_PROP = 68,
    GZ_TC_OUTER_DIGEST = 2, GZ_TC_VERSION = 4     /* in the current record */
};

/* Why a record was refused. 0 is success. One code per rule, so that a test
 * can show that the refusal came from the rule it targets. */
typedef enum {
    GZ_TERMS_OK = 0,
    /* section 2: encoding */
    GZ_TERMS_E_TOO_LONG,          /* rule 7: 4,096 / 1,024 bytes */
    GZ_TERMS_E_TRUNCATED,         /* a BigSize or a value runs past the end */
    GZ_TERMS_E_NOT_MINIMAL,       /* rule 1: BigSize not minimally encoded */
    GZ_TERMS_E_ORDER,             /* rule 1: types not strictly increasing */
    GZ_TERMS_E_UNKNOWN_EVEN,      /* rule 3 (an even type of 1..127 this app does not know) */
    GZ_TERMS_E_RESERVED_TYPE,     /* rule 5: type 128 and up */
    GZ_TERMS_E_TYPE_NOT_ALLOWED,  /* rule 5: a type of 1..63 other than 2 and 4 in a current record */
    GZ_TERMS_E_LENGTH,            /* rule 2: a value of the wrong size */
    GZ_TERMS_E_MISSING,           /* a required type is absent */
    GZ_TERMS_E_UTF8,              /* display text that is not UTF-8 */
    /* section 3: bounds of the outer rules */
    GZ_TERMS_E_HOST_KEY,          /* not a valid point */
    GZ_TERMS_E_PROFILE,
    GZ_TERMS_E_TARGET,
    GZ_TERMS_E_MINIMUM,
    GZ_TERMS_E_SHORTFALL,
    GZ_TERMS_E_READY_WINDOW,
    GZ_TERMS_E_SIGNING_BUDGET,
    GZ_TERMS_E_STEP_TIMEOUT,
    GZ_TERMS_E_LIFETIME,
    GZ_TERMS_E_WINDDOWN,
    GZ_TERMS_E_CHANNEL,
    GZ_TERMS_E_FEERATE,
    GZ_TERMS_E_SWITCHES,
    GZ_TERMS_E_RANGE,             /* an adjustable range with min > max or above its ceiling */
    /* section 4: the shape table */
    GZ_TERMS_E_SHAPE_ENCODING,    /* entries do not fill the value exactly */
    GZ_TERMS_E_SHAPE_MAX_MEMBERS, /* below 3, above 1,000, or not increasing */
    GZ_TERMS_E_SHAPE_N_INTERIOR,  /* above 6 */
    GZ_TERMS_E_SHAPE_WIDTH,       /* an interior width outside 4..15 */
    GZ_TERMS_E_SHAPE_LEAF_KIND,   /* not 3 */
    GZ_TERMS_E_SHAPE_TARGET,      /* the last entry is below the target */
    GZ_TERMS_E_SHAPE_SPLIT,       /* section 4.3: some n makes a leaf with m <= a members */
    GZ_TERMS_E_UNFUNDABLE,        /* for some member count from minimum to target (at most 256),
                                     R(root) is above the money supply or 64 bits, or below the
                                     import's minimum funding 2 (2n - 1) fee + 1,092 n (review A, S3);
                                     or minimum above 256: no tree can ever be built (review B, B4) */
    /* Slice 1 profile (sections 3 and 7 step 4) */
    GZ_TERMS_E_CHAIN,             /* not signet */
    GZ_TERMS_E_SLICE1,            /* a value Slice 1 refuses: profile, shortfall, switches */
    /* section 5: the current record */
    GZ_TERMS_E_VERSION,           /* version 0 */
    GZ_TERMS_E_ADJ_SET,           /* not exactly the outer record's adjustable types */
    GZ_TERMS_E_ADJ_VALUE,         /* a value outside its range */
    /* section 7: receipt */
    GZ_TERMS_E_SCOPE,             /* step 2: digest differs from the message scope */
    GZ_TERMS_E_PINNED_KEY,        /* step 3: host_key is not the pinned BOLT 8 key */
    GZ_TERMS_E_OUTER_SIG,         /* step 3 */
    GZ_TERMS_E_CURRENT_SIG,       /* step 3 */
    GZ_TERMS_E_OUTER_DIGEST,      /* step 6: the current record names another outer digest */
    GZ_TERMS_E_ARGUMENT,          /* a NULL pointer or a buffer too small */
    GZ_TERMS_E_TREE_SIZE,         /* the target's tree has more transactions than the signer signs (gz_terms_check_tree_size; the numbers above are unchanged) */
    GZ_TERMS_E_TREE_DESIGN,       /* type 40 present with a value other than 2 (SL2-B9; the numbers above are unchanged) */
    GZ_TERMS_E_CLAIM_DELAY        /* type 44 present with 0, or without type 40 (last: the numbers above are unchanged) */
} gz_terms_err_t;

typedef struct {
    uint16_t max_members;
    uint8_t n_interior;
    uint8_t interior[GZ_TERMS_MAX_INTERIOR];
    uint8_t leaf_kind;
} gz_shape_entry_t;

typedef struct {
    uint8_t type;                 /* 64..127 */
    uint64_t min, max;            /* outer: the range */
} gz_terms_range_t;

/* The outer rules, decoded. Display texts are kept as bytes. */
typedef struct {
    uint8_t chain[32];
    uint8_t host_key[33];
    uint8_t alias_len;            /* 0: absent */
    uint8_t alias[32];
    uint16_t description_len;     /* 0: absent */
    uint8_t description[280];
    uint8_t lobby_salt[16];
    uint8_t profile;
    uint16_t target, minimum;
    uint64_t deadline;
    uint8_t on_shortfall;
    uint32_t ready_window_ms, signing_budget_ms, step_timeout_ms;
    uint16_t n_shapes;
    gz_shape_entry_t shapes[GZ_TERMS_MAX_SHAPES];
    uint32_t lifetime_blocks, winddown_blocks;
    uint64_t channel_sat;
    uint32_t tree_feerate;        /* satoshis per 1,000 vbytes */
    uint8_t switches;
    /* Type 40 (terms.md 3; docs/notes/d2-open.md 2; SL2-B9): 2, the lobby forms design-2 factories; 0,
     * absent: INTERIM, whose factories never credit a member. The decoder refuses any other value. Which
     * readers accept the term at all is the lobby's switch S-A (d2-open.md 10), not the decoder's. */
    uint8_t tree_design;
    /* Type 44 (terms.md 3, 9 "The claim delay"): D in blocks, the only nSequence of the host's HTLC-timeout of a
     * payment to a member of this lobby's factories (channel.md 5.1, CE-1); 0, absent. Only with tree_design 2.
     * The decoder takes any value but 0: the network's floor and the ceiling are gz_claim_delay_ok's, so that a
     * refusal can show both numbers. */
    uint16_t claim_delay;
    uint8_t n_adj;                /* adjustable ranges, in type order */
    gz_terms_range_t adj[GZ_TERMS_MAX_ADJ];
    /* Odd types of 1..63 this app does not know (section 2 rule 4): skipped,
     * counted. They stay inside the digest because the digest is over the
     * received bytes, never over a re-encoding. */
    uint16_t n_unknown_odd;
} gz_terms_outer_t;

typedef struct {
    uint8_t outer_digest[32];
    uint32_t version;
    uint8_t n_values;
    struct { uint8_t type; uint64_t value; } val[GZ_TERMS_MAX_ADJ];
} gz_terms_current_t;

/* What a reader accepts. `slice1` = 1 applies the Slice 1 column of section 3
 * (signet only, profile 2, cancel on shortfall, switches 0). */
typedef struct {
    int slice1;
} gz_terms_policy_t;

/* Signet's genesis hash in internal order (section 3, type 2). A function, not
 * an exported object: the core holds no global objects (an AddressSanitizer
 * build gives every exported object a writable ODR indicator). */
const uint8_t *gz_terms_signet(void);

/* Section 7 step 1 for the outer record: the encoding of section 2 only
 * (canonical TLV, sizes, required types, UTF-8). Values may still be out of
 * bounds. */
gz_terms_err_t gz_terms_parse_outer(const uint8_t *b, size_t n, gz_terms_outer_t *out);
/* Steps 4 and 5 on a parsed record: the chain (signet, under the Slice 1
 * policy), then every bound of sections 3 and 4 including section 4.3. The
 * host key's prefix is checked here; that it is on the curve needs the
 * crypto provider (gz_terms_receive). Takes any struct, also one never
 * decoded: counts past the arrays are refused, never read. */
gz_terms_err_t gz_terms_check_outer(const gz_terms_outer_t *t, const gz_terms_policy_t *pol);
/* Section 5 on decoded structs (the part of step 6 that needs no bytes):
 * version at least 1, exactly the outer record's adjustable types in type
 * order, each value in its range. gz_terms_decode_current ends with it;
 * gz_tree_member_check runs it again on the frozen values (review B, B1). */
gz_terms_err_t gz_terms_check_current(const gz_terms_outer_t *outer, const gz_terms_current_t *c);
/* 1 if the two structs hold the same terms, field by field (counts and the
 * used part of each array only; padding and unused entries do not count). */
int gz_terms_outer_equal(const gz_terms_outer_t *a, const gz_terms_outer_t *b);
int gz_terms_current_equal(const gz_terms_current_t *a, const gz_terms_current_t *b);
/* parse, then check. */
gz_terms_err_t gz_terms_decode_outer(const uint8_t *b, size_t n, const gz_terms_policy_t *pol,
                                     gz_terms_outer_t *out);
/* Decode the current record against its decoded outer rules: section 2 and
 * section 5 (exactly the outer record's adjustable types, each in range,
 * version at least 1). Does not compare the outer digest (step 6 does).
 * With `outer` NULL, section 2 and the version only. */
gz_terms_err_t gz_terms_decode_current(const uint8_t *b, size_t n, const gz_terms_outer_t *outer,
                                       gz_terms_current_t *out);

/* Encode. Return the length written, or 0 if `cap` is too small or the
 * record breaks a rule of section 2 (types out of order are impossible
 * here; a value too long is not). Unknown odd types are not re-encoded:
 * encode only what this app writes as a host. */
size_t gz_terms_encode_outer(const gz_terms_outer_t *t, uint8_t *out, size_t cap);
size_t gz_terms_encode_current(const gz_terms_current_t *c, uint8_t *out, size_t cap);

/* Section 6. */
void gz_terms_outer_digest(const uint8_t *outer, size_t n, uint8_t out[32]);
void gz_terms_current_digest(const uint8_t *current, size_t n, uint8_t out[32]);

/* The section 4.3 check alone, on a decoded table (used by the decoder). */
gz_terms_err_t gz_terms_check_shapes(const gz_shape_entry_t *e, size_t n_entries, uint16_t target);
/* GZ_TERMS_E_TREE_SIZE if the target's tree needs more than `max_items` items (B0-2: its transactions,
 * and under the design-2 profile its payouts and distribution too, gz_tree_item_count): a signer that
 * signs at most so many refuses such terms when the lobby opens and when a member receives them, never
 * at the first check (review A of PR 52, M2). Run after the terms' own checks. */
gz_terms_err_t gz_terms_check_tree_size(const gz_terms_outer_t *t, uint32_t max_items);
/* B0-2 (docs/full-scope/05-member-cap.md section 3, step 1): the same count
 * in ITEMS, the group-signature items one creation round signs, under a tree
 * profile (GZ_TREE_PROFILE_*): the tree's transactions, and under D2 also
 * every payout and the distribution (gz_tree_item_count). The check above is
 * this under the profile the member signs the terms under
 * (gz_tree_member_profile). */
gz_terms_err_t gz_terms_check_tree_items(const gz_terms_outer_t *t, uint8_t profile, uint32_t max_items);
/* solo-2: terms.md 4.2b's receipt floor (gz_tree_solo_floor_ok) for every
 * member count from 3 to min(target, 230), at exactly the terms' rate, each
 * count under its own shape entry. 1 if every count passes. Not yet called
 * on receipt: it binds a member that signs solo trees, which no member does
 * before the switch (solo-6; SOLO-TREE.md 6, the order rule). */
int gz_terms_solo_floor_ok(const gz_terms_outer_t *t);

struct gz_tree_crypto;  /* tree.h */

/* Section 7 steps 1 to 6, in that order, on one terms_offer. `scope` is the
 * message's scope, `pinned_key` the BOLT 8 key the member connected to. On
 * success both records are decoded and both digests written. */
gz_terms_err_t gz_terms_receive(const uint8_t *outer, size_t outer_len, const uint8_t outer_sig[64],
                                const uint8_t *current, size_t current_len, const uint8_t current_sig[64],
                                const uint8_t scope[32], const uint8_t pinned_key[33],
                                const gz_terms_policy_t *pol, const struct gz_tree_crypto *crypto,
                                gz_terms_outer_t *outer_out, uint8_t outer_digest[32],
                                gz_terms_current_t *current_out, uint8_t current_digest[32]);

/* Section 7 steps 7 and 8, and section 8: what a member does with a newly
 * received, valid current record. `have` = 0 if none was accepted yet. */
typedef enum {
    GZ_TERMS_V_ACCEPT = 0,      /* higher version, not frozen: the new current values */
    GZ_TERMS_V_DUPLICATE,       /* equal version, identical bytes (same digest): nothing to do */
    GZ_TERMS_V_IGNORE_OLDER,    /* lower version, not frozen: ignored */
    GZ_TERMS_V_EQUIVOCATION,    /* equal version, other bytes: keep both as evidence, leave */
    GZ_TERMS_V_FROZEN_BREACH    /* frozen, and this is not the frozen record: evidence, leave */
} gz_terms_version_t;
gz_terms_version_t gz_terms_version_rule(int have, uint32_t have_version, const uint8_t have_digest[32],
                                         int frozen, uint32_t new_version, const uint8_t new_digest[32]);

/* Section 9: a member's own limits. A field left at its "no limit" value
 * (documented per field) does not constrain. */
typedef struct {
    uint64_t min_channel_sat;          /* fixed term 30 must be at least this (0: none) */
    uint32_t max_tree_feerate;         /* fixed term 32 at most, sat per 1,000 vB (0: none, as gz_tree_conditions_t's) */
    uint32_t min_lifetime, max_lifetime; /* fixed term 26 (0: none) */
    uint16_t min_members;              /* the terms' `minimum` at least this (0: none) */
    uint8_t profiles;                  /* bit p = profile p accepted (0: any) */
    uint8_t n_max;                     /* adjustable limits: the value the member accepts at most */
    struct { uint8_t type; uint64_t max; } max[GZ_TERMS_MAX_ADJ];
    /* Design 2 (S3, 2026-12-08; register row 193; built on tentative owner
     * decisions of 2026-12-07): */
    uint32_t min_tree_feerate;         /* the floor on R, sat/kvB: term 32 below max(100, it) does not
                                          fit (0: no floor of the member's own, and none of 100) */
    uint32_t planning_feerate;         /* r for the worst-case exit cost, sat/kvB (0: 10,000) */
    uint64_t max_exit_cost;            /* sat: terms whose max(C_E, C_leave) at r without a pin is
                                          above it do not fit (exit.md 5.10; 0: none) */
} gz_terms_limits_t;

/* The floor on R a member's limits give (terms.md 9): max(100,
 * min_tree_feerate), or none (0) when no floor is set or no limits. */
static inline uint32_t gz_terms_floor(const gz_terms_limits_t *l)
{
    if (!l || !l->min_tree_feerate) return 0;
    return l->min_tree_feerate > 100 ? l->min_tree_feerate : 100u;
}

/* THE JOIN RULE'S MINIMUM R (terms.md 9 "The join rule"; MILESTONE-PLAN ruling 37): a member joins only a
 * factory whose host pre-pays exits at R (term 32) or more of its network's minimum. No setting of the member
 * changes it. A condition of joining and of signing the creation, never of a payment.
 * [CRITICAL] D-joinr-1: signet's value is the owner's low point for test networks (register rows 193, 268),
 * still to be confirmed as the minimum. The main network has none on purpose. */
#define GZ_JOIN_MIN_RATE_SIGNET 100u   /* sat/kvB: 0.1 sat/vB */
/* The minimum of the network whose genesis hash (term 2) is `chain`, sat/kvB; 0: none is decided for it, and
 * then nothing is joined there. */
uint32_t gz_join_min_rate(const uint8_t chain[32]);
/* 1 if a host that pre-pays `rate` sat/kvB may be joined on `chain`; 0 also for no rate (0), no chain, and a
 * network without a minimum. 64 bits, as record 30 carries it: never cut before it is compared. */
int gz_join_rate_ok(const uint8_t *chain, uint64_t rate);

/* Not a record type: the code under which the lobby's comparison names the join rule's minimum R. */
#define GZ_TT_FIT_JOIN_RATE 0xf1

/* THE CLAIM DELAY'S BOUNDS (terms.md 9 "The claim delay"; CLAIM-SAFETY 6.6, 9.2; D-354-9). A member joins and signs
 * only a design-2 factory whose signed term 44 is at least its network's floor and at most the ceiling. No setting
 * of the member changes either.
 * [CRITICAL] D-cdelay-1: signet's floor is ruling 1's 144, not CLAIM-SAFETY 9.5's 36. D-cdelay-2: the main network
 * has none on purpose (ruling 2, at M14). */
#define GZ_CLAIM_DELAY_FLOOR_SIGNET 144u
#define GZ_CLAIM_DELAY_CAP 1008u           /* a week: what a longer D locks of the payers' money (D-cdelay-3) */
/* The D of a design-2 factory whose signed terms have no term 44: what every build before the term signed. Never a
 * default: a fixed fact about those records, whatever a later floor says (D-cdelay-5). */
#define GZ_CLAIM_DELAY_BEFORE_TERM 144u
/* The floor of the network whose genesis hash (term 2) is `chain`, in blocks; 0: none is decided for it, and then
 * nothing is joined there. */
uint32_t gz_claim_delay_floor(const uint8_t *chain);
/* The longest D these terms can carry: the cap, and never more than the factory's own life (terms 26 and 28), so that
 * a claim opened with the channel is over before the host's last start (D-cdelay-3). */
uint32_t gz_claim_delay_ceiling(const gz_terms_outer_t *o);
/* 1 if a member may join and sign under these terms as far as D goes: an INTERIM lobby (no channel holds a payment),
 * or a design-2 one whose term 44 is from the floor to the ceiling. Absent, or no floor for the network: 0. */
int gz_claim_delay_ok(const gz_terms_outer_t *o);
/* The bound the offered D breaks, for a refusal's two numbers: the floor when it is under it, else the ceiling. */
uint32_t gz_claim_delay_bound(const gz_terms_outer_t *o);

/* Not a record type: the code under which the lobby's comparison names the claim delay. */
#define GZ_TT_FIT_CLAIM_DELAY 0xf2

/* Not a record type: the code under which the lobby's comparison names the
 * worst-case exit cost (max_exit_cost and planning_feerate), after every
 * type of the records. */
#define GZ_TT_FIT_EXIT_COST 0xf0
/* Not a terms record either: the member's opt-in host reserve (terms.md 4.2a, 9), when it does not fit. */
#define GZ_TT_FIT_HOST_RESERVE 0xf3

typedef enum {
    GZ_TERMS_FITS = 0,              /* every fixed term and every whole range fits */
    GZ_TERMS_FITS_ONLY_NOW,         /* fixed terms fit; some range does not, but its current value does */
    GZ_TERMS_DOES_NOT_FIT
} gz_terms_class_t;
/* Every adjustable term of draft 2 is a fee, so the value a member likes
 * least is the range's maximum (section 9). An adjustable type the limits do
 * not name has no limit. Term 32 below the member's floor, and with
 * max_exit_cost set a worst-case exit cost above it (or terms for which no
 * cost can be computed: fail closed), do not fit. */
gz_terms_class_t gz_terms_classify(const gz_terms_outer_t *outer, const gz_terms_current_t *current,
                                   const gz_terms_limits_t *limits);

const char *gz_terms_err_name(gz_terms_err_t e);

#endif

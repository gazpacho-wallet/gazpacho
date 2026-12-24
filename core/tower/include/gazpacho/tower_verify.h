/* The rung verifier (tower piece T-1; docs/design-2026-12/TOWER-SCHEDULING.md
 * section 14, R2 items 2, 3 and 6, section 4; spec/watchtower.md 4.4).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. The scheduling this verifier serves (admission,
 * slots, queues, sends: T-2 to T-6) is not settled and is not here.
 *
 * One call decides whether one stored rung is a valid spend of one outpoint,
 * for the class the tower files it under, and reports the facts a scheduler
 * needs, all read or computed from the rung's own bytes and the outpoint's
 * amount and scriptPubKey as the tower's own node reports them, never from
 * an uploader's claim.
 *
 * Pure: no input or output, no clock, no randomness, no allocation, no
 * global state written. Deterministic: the same input gives the same
 * verdict, facts and work counters on any core, so it can be fuzzed and run
 * on any thread. Everything it reads is public (a pre-signed transaction, an
 * outpoint, an amount, a script), so no behaviour depends on a secret and no
 * constant-time code is needed.
 *
 * Bounded: the rung is refused before it is parsed when it is longer than
 * its class allows (at most GZ_TWV_MAX_RUNG bytes); nothing is sized by an
 * attacker-chosen count; each call does at most GZ_TWV_MAX_HASH_CALLS hash
 * computations over at most GZ_TWV_MAX_HASHED bytes and at most
 * GZ_TWV_MAX_EC elliptic-curve operations (the work counters report the
 * exact figures; the tests assert the bounds on every input).
 *
 * The checks run in four stages, cheapest first, so that garbage costs the
 * least: (1) structure, with no hashing; (2) the spending path: the leaf's
 * template, the control block, the delay the leaf forces, the hash lock,
 * then the taproot commitment (no signature yet); (3) amounts; (4) only then
 * the BIP 341 signature hash and the BIP 340 signature. The first failing
 * check gives the verdict. */
#ifndef GAZPACHO_TOWER_VERIFY_H
#define GAZPACHO_TOWER_VERIFY_H

#include <stddef.h>
#include <stdint.h>
#include <secp256k1.h>

/* The classes: what a tower holds, one row of the pre-signing map
 * (docs/design-2026-12/PRESIGN-MAP.md, section 1, the inventory table) each. Classes 0 to 2
 * are the state blob's ladder targets (spec/watchtower.md 2.2), same
 * numbers. */
typedef enum gz_twv_class {
    GZ_TWV_PEN_TO_LOCAL = 0,   /* row 12, target 0: to_local of a revoked host commitment, revoke leaf */
    GZ_TWV_PEN_PAYMENT = 1,    /* row 12, target 1: a payment output of it, key path */
    GZ_TWV_PEN_SECOND = 2,     /* row 12, target 2: output 0 of the host's HTLC transaction, key path */
    GZ_TWV_CLAIM = 3,          /* row 14: the member's claim on a host-offered payment output, offered-success leaf */
    /* Reserved, refused GZ_TWV_R_CLASS_UNSUPPORTED until their rows are on main and built here: */
    GZ_TWV_PAYOUT = 4,         /* row 5: watchtower.md 2.6 payout blobs (proposed; no payout blob on main) */
    GZ_TWV_BACKED = 5,         /* row 15: backed rungs, the one class with a second (fee) input (#359) */
    GZ_TWV_LATE = 6,           /* row 20: LH-1 late ladders, nLockTime-stepped (#374) */
    GZ_TWV_N_CLASSES = 7
} gz_twv_class;

/* The spending path a valid rung takes. */
typedef enum gz_twv_path {
    GZ_TWV_PATH_NONE = 0,          /* no verdict reached it */
    GZ_TWV_PATH_KEY = 1,           /* taproot key path */
    GZ_TWV_PATH_REVOKE_LEAF = 2,   /* to_local's revoke leaf (channel.md 4.3) */
    GZ_TWV_PATH_OFFERED_SUCCESS = 3 /* a host-offered payment's success leaf (channel.md 4.3, 5.5) */
} gz_twv_path;

/* The verdict: one closed list. The order is the order of the checks. */
typedef enum gz_twv_verdict {
    GZ_TWV_VALID = 0,               /* a valid spend for its class; every signature it needs is valid */
    GZ_TWV_VALID_BELOW_FLOOR = 1,   /* the same, but its fee is below the relay floor at its size: not invalid */
    /* the call */
    GZ_TWV_R_ARG = 2,               /* a NULL pointer */
    GZ_TWV_R_CLASS_UNKNOWN = 3,     /* not a gz_twv_class */
    GZ_TWV_R_CLASS_UNSUPPORTED = 4, /* a reserved class */
    GZ_TWV_R_PREVOUT = 5,           /* the node's outpoint is not a 34-byte P2TR, or its amount is above 21e6 BTC */
    /* stage 1: structure, no hashing */
    GZ_TWV_R_SIZE = 6,              /* shorter than any rung or longer than its class allows */
    GZ_TWV_R_PARSE = 7,             /* not exactly one segwit transaction: truncated, trailing bytes, a non-minimal count */
    GZ_TWV_R_VERSION = 8,           /* not its class's version */
    GZ_TWV_R_SHAPE = 9,             /* not its class's number of inputs and outputs */
    GZ_TWV_R_OUTPOINT = 10,         /* input 0 is not the outpoint given */
    GZ_TWV_R_SCRIPTSIG = 11,        /* a scriptSig */
    GZ_TWV_R_SEQUENCE = 12,         /* an nSequence its class never carries (time-based, flags, above 16 bits) */
    GZ_TWV_R_LOCKTIME = 13,         /* not its class's lock time */
    GZ_TWV_R_OUTPUT_SCRIPT = 14,    /* an output script that is not standard P2TR, P2WPKH, P2WSH, P2PKH or P2SH */
    GZ_TWV_R_WITNESS = 15,          /* not its class's witness: item count or sizes (a 65-byte signature, an annex) */
    /* stage 2: the spending path, no signature */
    GZ_TWV_R_LEAF = 16,             /* the leaf is not its class's template */
    GZ_TWV_R_CONTROL = 17,          /* the control block: leaf version, internal key (NUMS for to_local), a bad key */
    GZ_TWV_R_DELAY = 18,            /* the input's relative lock is below what the leaf's CSV forces */
    GZ_TWV_R_HASHLOCK = 19,         /* the secret does not hash to the leaf's hash lock */
    GZ_TWV_R_COMMITMENT = 20,       /* the leaf and control block do not commit to the outpoint's key */
    /* stage 3: amounts */
    GZ_TWV_R_AMOUNT = 21,           /* an output above 21e6 BTC, or the outputs above the input amount */
    GZ_TWV_R_DUST = 22,             /* an output below its script's dust threshold (Bitcoin Core's) */
    /* stage 4: signatures */
    GZ_TWV_R_SIGNATURE = 23,        /* the BIP 340 signature over the BIP 341 SIGHASH_DEFAULT hash fails */
    GZ_TWV_N_VERDICTS = 24
} gz_twv_verdict;

/* The weight. A class's rung has one input with an empty scriptSig and one
 * standard output (at most 34 bytes of script): at most 94 non-witness bytes.
 * Its witness is exact (stage 1). So its weight, 3 x the non-witness bytes
 * plus the length, is at most gz_twv_class_max_weight once the length is at
 * most gz_twv_class_max_bytes and the shape is the class's: no separate
 * weight check is made (it could never refuse anything those have not). The
 * tests assert the bound on every valid rung, and that a 34-byte payout
 * reaches it exactly. */

#define GZ_TWV_MAX_RUNG 325u           /* bytes: no class allows more (CLAIM's largest) */
#define GZ_TWV_MIN_RUNG 65u            /* Bitcoin Core's least non-witness size of a standard transaction */
#define GZ_TWV_RELAY_FLOOR 100u        /* sat/kvB: 0.1 sat/vB, Bitcoin Core's default minrelaytxfee */
#define GZ_TWV_MAX_MONEY 2100000000000000ull
#define GZ_TWV_MAX_HASH_CALLS 20u      /* hash computations a call makes, at most */
#define GZ_TWV_MAX_HASHED 2048u        /* bytes they hash together, at most */
#define GZ_TWV_MAX_EC 4u               /* key parses, tweak checks and signature verifications, at most */

typedef struct gz_twv_input {
    const uint8_t *rung;          /* the stored rung, with its witness */
    size_t rung_len;
    uint8_t cls;                  /* gz_twv_class the tower files it under */
    uint8_t prev_txid[32];        /* the outpoint it must spend (internal order) */
    uint32_t prev_vout;
    uint64_t prev_amount;         /* that output's amount and script, from the tower's own node */
    const uint8_t *prev_spk;
    size_t prev_spk_len;
    uint32_t height;              /* the tower's tip: the absolute lock is reported against it */
    uint64_t relay_floor;         /* sat/kvB; 0 means GZ_TWV_RELAY_FLOOR */
} gz_twv_input;

typedef struct gz_twv_work {
    uint32_t hash_calls;          /* SHA-256, tagged hashes, RIPEMD-160 */
    uint32_t hashed;              /* bytes fed to them */
    uint32_t ec;                  /* x-only key parses, taproot tweak checks, BIP 340 verifications */
} gz_twv_work;

/* The facts. Filled as far as the checks got: everything from stage 1 on
 * a verdict past it, the amounts from stage 3 on, txid and wtxid only on a
 * VALID or VALID_BELOW_FLOOR verdict. */
typedef struct gz_twv_facts {
    uint8_t cls;
    uint8_t path;                 /* gz_twv_path */
    uint8_t leaf_hash[32];        /* the leaf's BIP 341 hash; zero on the key path */
    uint32_t delay;               /* d0: input 0's BIP 68 relative lock in blocks, 0 when disabled */
    uint32_t leaf_csv;            /* the least delay the leaf's OP_CHECKSEQUENCEVERIFY forces (0: none) */
    uint32_t lock_time;           /* the transaction's nLockTime */
    uint8_t abs_final;            /* 1: its absolute lock lets it into the block after `height` */
    uint32_t sequence;            /* input 0's nSequence */
    uint64_t weight, vsize;       /* consensus weight, and ceil(weight / 4) */
    uint64_t in_amount;           /* the node's amount */
    uint64_t out_total;           /* the outputs' total */
    uint64_t fee;                 /* in_amount - out_total */
    uint64_t feerate;             /* sat/kvB: floor(fee x 1000 / vsize), computed here */
    uint8_t below_floor;          /* 1: fee < ceil(floor x vsize / 1000) (stage 3; the verdict waits for the signature) */
    uint8_t txid[32], wtxid[32];  /* internal order */
} gz_twv_facts;

/* The verdict on in. facts and work may be NULL; when given they are
 * zeroed first, then filled as above. ctx: any secp256k1 context (a
 * verification needs no randomisation). */
gz_twv_verdict gz_twv_verify(const secp256k1_context *ctx, const gz_twv_input *in, gz_twv_facts *facts,
                             gz_twv_work *work);

/* The largest weight and serialized size a rung of class cls may have (its
 * template's, with a 34-byte output script); 0 for a class not implemented. */
uint32_t gz_twv_class_max_weight(uint8_t cls);
uint32_t gz_twv_class_max_bytes(uint8_t cls);

/* A short stable name of a verdict, for logs and tests ("valid",
 * "r_signature", ...); "?" outside the enum. */
const char *gz_twv_verdict_name(int v);

#endif /* GAZPACHO_TOWER_VERIFY_H */

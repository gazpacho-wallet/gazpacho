/* The cooperative close (spec/close.md draft 3): the transaction every
 * signer builds (section 3), the messages of the pause check (6.1, 6.2,
 * 6.6), the close profile of round_propose (6.3), the member's checks
 * C40 (section 5, safety-rule.md C40) and the host's own check (H40 item 10).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Pure functions over caller memory, as core/tree and core/exit: no
 * allocation, no I/O, no writable data, nothing kept. Signatures are only
 * VERIFIED here, through the caller's hook: nothing in this library signs.
 * The imported upstream builder (factory_build_cooperative_close and its
 * twins, close.md 1.1, D18) is never called: this library builds the close
 * itself, every field explicit.
 *
 * WHAT A CALLER GIVES, AND WHAT IT GETS
 *   gz_close_build       section 3: the close's unsigned bytes from the
 *                        funding outpoint and amount, each member's amount
 *                        and payout script, the host's script and the rate.
 *   gz_close_shape       CCL-6 and CCL-8 to CCL-11 over a close's bytes, read
 *                        back independently of the builder.
 *   gz_close_member_check  the member's C40, CCL-1 to CCL-14 in close.md 5's
 *                        order, the first failure giving the reason.
 *   gz_close_ready       the subset run on close_check (6.1), with the
 *                        close_answer reason (6.2) when not ready.
 *   gz_close_host_check  H40 item 10: the host refuses its own proposal
 *                        unless every amount equals its record and the
 *                        member's ready answer.
 *   the codecs           close_check (512), close_answer (514),
 *                        close_cancel (516), and records 90 to 96. */
#ifndef GAZPACHO_CLOSE_H
#define GAZPACHO_CLOSE_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/tree.h"   /* gz_tree_participant_t, gz_tree_proposal_t */

/* ---- section 3 ---- */
#define GZ_CLOSE_VERSION       3u
#define GZ_CLOSE_SEQUENCE      1u
#define GZ_CLOSE_ANCHOR_SAT    240u
#define GZ_CLOSE_DUST_SAT      330u
#define GZ_CLOSE_MAX_VSIZE     10000u          /* TRUC (BIP 431) */
#define GZ_CLOSE_MIN_FEERATE   100u            /* sat/kvB: CCL-10's floor of 100 */
#define GZ_CLOSE_MAX_MEMBERS   230u            /* safety-rule.md C8: the design-2 member limit */
/* The largest close: one input, GZ_CLOSE_MAX_MEMBERS + 1 P2TR outputs and the anchor. */
#define GZ_CLOSE_MAX_TX        (4u + 1u + 41u + 3u + 43u * (GZ_CLOSE_MAX_MEMBERS + 1u) + 13u + 4u)

/* ---- messages (close.md 6; PROTOCOL.md 10.1) ---- */
#define GZ_KIND_CLOSE_CHECK    518u
#define GZ_KIND_CLOSE_ANSWER   520u
#define GZ_KIND_CLOSE_CANCEL   522u
#define GZ_CLOSE_PURPOSE       4u

/* round_abort reasons (messages.md 7.9; close.md 6.7). */
#define GZ_CLOSE_R_ID_MISMATCH 2u      /* CCL-5: the round identifier */
#define GZ_CLOSE_R_BUSY        6u      /* CCL-12 */
#define GZ_CLOSE_R_INVALID     9u      /* CCL-1, CCL-2, a record of another purpose */
#define GZ_CLOSE_R_SHAPE       137u    /* CCL-6 to CCL-11 */
#define GZ_CLOSE_R_QUIET       138u    /* CCL-4 */
#define GZ_CLOSE_R_APPROVAL    139u    /* CCL-3's approval, CCL-13 */
#define GZ_CLOSE_R_LATE        140u    /* CCL-3's time and chain */
#define GZ_CLOSE_R_ATTEST      141u    /* CCL-14 */

/* close_answer's not-ready reasons (6.2). */
#define GZ_CLOSE_A_INFLIGHT    1u
#define GZ_CLOSE_A_LOCKED      2u
#define GZ_CLOSE_A_NOT_APPROVED 3u
#define GZ_CLOSE_A_RESTORED    4u
#define GZ_CLOSE_A_CHAIN       5u
#define GZ_CLOSE_A_LATE        6u
#define GZ_CLOSE_A_BUSY        7u
#define GZ_CLOSE_A_GATE_FAILED 8u
#define GZ_CLOSE_A_BALANCE_HELD 9u    /* the member's node records a balance and this build's close does not read it:
                                         nothing is signed (the fail-closed gate before balances; recorded_balance) */

/* close_cancel's reasons (6.6). */
#define GZ_CLOSE_C_NOT_READY   1u
#define GZ_CLOSE_C_REFUSED     2u
#define GZ_CLOSE_C_WITHDRAWN   3u
#define GZ_CLOSE_C_DEADLINE    4u

/* Which check failed (for tests and the program's line; never sent). */
typedef enum {
    GZ_CCL_NONE = 0, GZ_CCL_1, GZ_CCL_2, GZ_CCL_3, GZ_CCL_4, GZ_CCL_5, GZ_CCL_6, GZ_CCL_7, GZ_CCL_8, GZ_CCL_9,
    GZ_CCL_10, GZ_CCL_11, GZ_CCL_12, GZ_CCL_13, GZ_CCL_14,
    GZ_CCL_AX,  /* spec/safety-rule.md 3b: the register this build compiled does not admit AX-21, the held close */
    GZ_CCL_BALANCE   /* the fail-closed gate before balances: the node records a balance for this member
                        (gz_close_member_t.recorded_balance), which the close's constants do not read */
} gz_cc_t;

/* ---- the transaction (section 3) ---- */

/* What a close is built from. Amounts in satoshis, the rate in sat/kvB. */
typedef struct {
    uint8_t funding_txid[32];          /* internal order */
    uint32_t funding_vout;
    uint64_t funding_amount;
    uint32_t n_members;                /* participants - 1 */
    const uint64_t *amounts;           /* n_members, participant order (the host excluded) */
    const uint8_t (*payout_scripts)[34];   /* n_members; may be NULL when every amount is 0 */
    uint8_t host_script[34];
    uint64_t feerate;
} gz_close_in_t;

typedef struct {
    uint8_t tx[GZ_CLOSE_MAX_TX];       /* unsigned, legacy serialisation */
    size_t len;
    uint8_t txid[32];                  /* internal order */
    uint32_t k;                        /* P2TR outputs: members paid, plus the host's if present */
    uint32_t vsize;                    /* signed: 81 + 43 k (+ 2 at k >= 252) */
    uint64_t fee;                      /* the fee rule's, plus a host share below 330 when omitted */
    uint64_t host_sat;                 /* 0 when the host output is omitted */
    int host_output;
} gz_close_tx_t;

typedef enum {
    GZ_CLOSE_OK = 0,
    GZ_CLOSE_E_ARG,        /* a NULL, a member count out of range, a payout script missing for an amount */
    GZ_CLOSE_E_DUST,       /* a member amount above 0 and below 330 (CCL-9) */
    GZ_CLOSE_E_SUM,        /* the funding does not cover the members, the anchor and the fee (CCL-10) */
    GZ_CLOSE_E_SIZE        /* above 10,000 vbytes (CCL-11) */
} gz_close_err_t;

/* The signed virtual size with k P2TR outputs and the anchor: 68 + 43 k + 13
 * (close.md 3, V-CL-3), plus the two extra bytes of a three-byte output
 * count at k + 1 >= 253. */
uint32_t gz_close_vsize(uint32_t k);
/* ceil(feerate x vsize / 1000). */
uint64_t gz_close_fee(uint64_t feerate, uint32_t vsize);
/* Build the close. The host output is present when the host's share with it
 * (funding - members - 240 - the fee at k + 1) is at least 330; otherwise it
 * is omitted and the whole remainder is fee (close.md 3). */
gz_close_err_t gz_close_build(const gz_close_in_t *in, gz_close_tx_t *out);

/* CCL-6, CCL-8 to CCL-11 over a close's bytes `tx`, read back without the
 * builder: version 3, lock time 0, one input (the funding outpoint,
 * nSequence 1, empty scriptSig); outputs the members paid in participant
 * order, then at most one host output, then the anchor of 240 last; every
 * non-anchor output OP_1 0x20 <32> and at least 330; member scripts the held
 * payout scripts, pairwise distinct, the host's none of them; the amounts as
 * `in`; the outputs plus the fee equal the funding; the fee the rule's (with
 * a host share below 330 when omitted); vsize at most 10,000. `me` (1 to
 * n_members, or 0 for the host) adds CCL-8: with b > 0 exactly one output
 * pays its payout script, with value b; with b = 0 none. Returns GZ_CCL_NONE
 * or the first failing check. */
gz_cc_t gz_close_shape(const uint8_t *tx, size_t len, const gz_close_in_t *in, uint32_t me);

/* ---- the messages ---- */

/* close_check (6.1). */
typedef struct {
    uint8_t funding[36];               /* txid (internal order), vout big-endian */
    uint8_t check_id[32];
    uint32_t answer_due_ms, pause_ms;
} gz_close_check_t;
/* close_answer (6.2). `balance_sat` is present exactly when ready. */
typedef struct {
    uint8_t check_id[32];
    uint8_t ready;
    uint16_t reason;
    uint64_t balance_sat;
    uint8_t funding[36];
} gz_close_answer_t;
/* close_cancel (6.6). */
typedef struct {
    uint8_t check_id[32];
    uint16_t reason;
} gz_close_cancel_t;

/* The records before 240. Return their length, or 0 if `cap` is short or a
 * value is out of range (a ready answer with a reason, a not-ready one with
 * reason 0). The caller appends the signature as record 240. */
size_t gz_close_check_encode(const gz_close_check_t *m, uint8_t *out, size_t cap);
size_t gz_close_answer_encode(const gz_close_answer_t *m, uint8_t *out, size_t cap);
size_t gz_close_cancel_encode(const gz_close_cancel_t *m, uint8_t *out, size_t cap);
/* Decoders over hostile record bytes (messages.md 4.2's rules). Return 1 and
 * fill `m`, `*sig` (64 bytes into `records`) and `*signed_len` (the bytes the
 * signature covers), or 0. */
int gz_close_check_decode(const uint8_t *records, size_t len, gz_close_check_t *m, const uint8_t **sig, size_t *signed_len);
int gz_close_answer_decode(const uint8_t *records, size_t len, gz_close_answer_t *m, const uint8_t **sig, size_t *signed_len);
int gz_close_cancel_decode(const uint8_t *records, size_t len, gz_close_cancel_t *m, const uint8_t **sig, size_t *signed_len);

/* The funding outpoint in the messages' 36-byte form. */
void gz_close_outpoint(const uint8_t txid[32], uint32_t vout, uint8_t out[36]);

/* ---- the close profile of round_propose (6.3) ---- */

/* Records 90 to 96 as decoded (core/signing's decoder fills it). */
typedef struct {
    const uint8_t *amounts;            /* record 90: n_amounts x u64 big-endian */
    size_t n_amounts;
    const uint8_t *host_script;        /* record 92: 34 bytes */
    uint64_t feerate;                  /* record 94 */
    const uint8_t *answers;            /* record 96: (u16 length, the answer's record bytes) each */
    size_t answers_len;
} gz_close_profile_t;

/* Amount i of record 90. */
uint64_t gz_close_amount(const gz_close_profile_t *cp, size_t i);
/* Answer i of record 96 (its record bytes, 240 included): 1, or 0 if there
 * is none at that position or the list does not parse as whole entries. */
int gz_close_answer_at(const gz_close_profile_t *cp, size_t i, const uint8_t **rec, size_t *len);
/* The number of answers in record 96, or -1 if it is not whole entries. */
long gz_close_answers_count(const gz_close_profile_t *cp);
/* Write record 96's value from `n` answers (each its records, 240 included).
 * Returns its length, or 0 if `cap` is short or an answer is over 65,535. */
size_t gz_close_answers_put(const uint8_t *const *answers, const size_t *lens, size_t n, uint8_t *out, size_t cap);

/* ---- the member's checks (section 5, C40) ---- */

/* An unresolved earlier attempt holding this member's partial signature
 * (6.5, CCL-12): the output it paid this member. */
typedef struct {
    uint64_t amount;                   /* 0: no output paid it */
    uint8_t script[34];
} gz_close_prior_t;

/* BIP 340 verification over a 33-byte compressed key's x coordinate: 1 if valid. */
typedef int (*gz_close_verify_fn)(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64]);

/* Everything the member checks against: its own records and its own view of
 * the chain and of its state, never the request. */
typedef struct {
    /* CCL-1 */
    int live;                          /* the factory is Live for it (C11) */
    int epoch_current;                 /* its seat's factory key is of its current restore epoch (C12) */
    int profile_ok;                    /* it re-derived the factory's profile and found the recorded one */
    int interim;                       /* that profile is INTERIM (the Slice 1.5 form) */
    /* the factory as held */
    const uint8_t *scope;              /* 32: the lobby scope, every close message's envelope scope */
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint64_t funding_amount;
    uint8_t funding_script[34];
    uint32_t terms_version;            /* the factory's frozen terms (records 8, 10 of its creation): CCL-2 */
    uint8_t terms_digest[32];
    const gz_tree_participant_t *participants;   /* host first */
    size_t n_participants;
    const uint8_t (*payout_scripts)[34];   /* n_participants - 1, or NULL in an INTERIM factory */
    uint32_t me;                       /* its own participant index, 1 to n_participants - 1 */
    uint64_t b;                        /* its balance (channel.md 4.5), from its journal: 0 under the zero-balance gate */
    uint64_t exit_feerate;             /* R (terms 32) */
    uint64_t min_tree_feerate;         /* its conditions */
    uint64_t max_feerate;              /* its rate ceiling */
    /* CCL-3 */
    int have_tip;
    uint32_t tip;                      /* its counted tip T_dl */
    uint32_t end_height;               /* E */
    uint32_t e_life;                   /* E_life */
    int funding_buried_unspent;        /* the funding output unspent in its trusted view and buried */
    int foreign_spend_seen;            /* a spend of the funding output in a mempool, other than an earlier attempt's close */
    int tree_tx_seen;                  /* a tree transaction of the factory seen */
    int approved;                      /* the person's approval is recorded (close_approval 1) */
    int declined;                      /* the person declined (close_approval 2) */
    /* CCL-4 */
    const uint8_t *answered_check;     /* the check_id it answered ready to in this incarnation and is paused under, or NULL */
    int channel_quiet;                 /* design 2: no HTLC, revocations exchanged, nothing outstanding; INTERIM: 1 */
    /* CCL-12 */
    int other_round;                   /* another round touching the funding output is in progress (C10) */
    const gz_close_prior_t *prior;     /* the unresolved attempts holding its partial signature */
    size_t n_prior;
    /* CCL-13 */
    int gate_open;                     /* its signing gate or this factory's close gate */
    /* CCL-7, design 2: the factory failed the zero-balance gate while holding a balance (B-L1) */
    int gate_failed_with_balance;
    /* The fail-closed gate before balances (second-opinion audit of #382, M-3; of the exit engine, F-cl-1).
     * The node fills `b`, `channel_quiet`, `interim` and `profile_ok` above with constants (INTERIM, MT-26) and
     * the close is signed outside the signer, so the balance the node records for this member in this factory is
     * carried here beside them (with every payment in flight on its channels there, and UINT64_MAX when a saved
     * channel's record cannot be read), and ANY non-zero value refuses: gz_close_ready answers not ready
     * (GZ_CLOSE_A_BALANCE_HELD) and gz_close_member_check refuses first (GZ_CCL_BALANCE), also when the close
     * would pay exactly that amount. Read by the member's checks only. [MILESTONE-ONLY] MT-26: in the real 1.0 the close reads b
     * and the quiet state from the channel and is signed inside the signer (A1b) with b as guarded data; this
     * field and its two refusals go only with that change (docs/MILESTONE-PLAN.md 9, M5's close gate). */
    uint64_t recorded_balance;
    gz_close_verify_fn verify;
    void *verify_ctx;
} gz_close_member_t;

/* What the proposal says (decoded round_propose with purpose 4). */
typedef struct {
    const gz_tree_proposal_t *p;       /* purpose, funding, participants, tiers */
    const uint8_t *check_id;           /* record 4 */
    gz_close_profile_t cp;             /* records 90 to 96 */
} gz_close_proposal_t;

/* The member's C40 on a proposal, in close.md 5's order: CCL-1 to CCL-4, CCL-7,
 * CCL-9's INTERIM rule, CCL-14, the rebuild (CCL-5's build, CCL-6), CCL-8 to
 * CCL-13. Returns 0 and fills `built` (the close to sign) and `*cc` with
 * GZ_CCL_NONE, or the round_abort reason with `*cc` the failing check. CCL-5's
 * comparison of the round identifier is the signing engine's (reason 2):
 * the engine computes it from the item this rebuild gives. */
uint16_t gz_close_member_check(const gz_close_member_t *m, const gz_close_proposal_t *q, gz_close_tx_t *built,
                               gz_cc_t *cc);

/* close_check (6.1): CCL-1, CCL-3, CCL-4's channel part, CCL-12's other round,
 * CCL-13, and the zero-balance gate's B-L1. Returns 0 (ready: answer with b)
 * or the close_answer reason (6.2) of the first failure. */
uint16_t gz_close_ready(const gz_close_member_t *m);

/* H40 item 10: the host refuses its own proposal unless every amount equals
 * both its own record (`plan`) and the member's ready answer in record 96
 * (verified as CCL-14 does). Returns GZ_CCL_NONE, or GZ_CCL_14 with *member the
 * first member (1-based) whose amount differs. */
gz_cc_t gz_close_host_check(const gz_close_member_t *factory, const gz_close_proposal_t *q, const uint64_t *plan,
                            uint32_t *member);

/* CCL-14 alone (exposed for the host's check and the tests): every member's
 * answer in record 96, in participant order, ready, naming this funding and
 * this check, signed by that member's contribution key; the member `me`'s
 * own states its b (me 0: the host, no own answer); every amount equals its
 * answer's balance; in an INTERIM factory every balance 0. 1 if it holds. */
int gz_close_attested(const gz_close_member_t *m, const gz_close_proposal_t *q, uint32_t me);

#endif

/* The channel engine: BOLT 2's update protocol for the channel inside the
 * leaf (spec/channel.md 9; SL2-B4a1, SL2-B4a2). One instance per channel and
 * side. Built on tentative owner decisions (2026-12-07); to be compared with
 * the owner's final answers.
 *
 * It keeps BOLT 2's update accounting (9.1), builds every commitment it
 * signs or completes from its own update log, has the signer (a port: the
 * core holds no key and makes no signature) sign and complete them, and
 * says, in order, what to save and what to send: every save comes before
 * the sends that depend on it (9.4: S1 before `commitment_signed`, S2
 * before `revoke_and_ack`, S3 before anything that depends on a revocation,
 * S4 before `update_fulfill_htlc`, S5 before `funding_signed`).
 *
 * Messages are structures here; their TLV encodings are messages.md 14's
 * (CN-OP-1) and come with the program's wiring (SL2-E1a). The opening is
 * messages.md 14.2's, strictly in order (SL2-B9 B9-5; docs/notes/d2-open.md
 * 5): the host's `open_channel` (O1), the member's `accept_channel` (O2),
 * the host's `funding_created` (O3, its partial signature on the member's
 * commitment 0) and the member's `funding_signed` (O4, on the host's), then
 * `ready` with the verification nonce for 1. Commitment 0 is signed only in
 * O3 and O4: a `commitment_signed` that would complete it fails the channel,
 * and so does any opening message out of order or a second O1. The member
 * saves S5 (its commitment 0 complete, the host's commitment 0 signed)
 * before O4 leaves. The opening's terms (records 20 to 38) and their checks
 * are the node's (core/node/chanpart.c); the creation round around it is
 * SL2-B9's.
 *
 * update_fail_htlc, update_fee (the host's only, CN-15) and update_refused
 * with its rollback (7.4) are SL2-B4b's.
 *
 * channel_reestablish, BOLT 2's retransmission and the one-side-behind
 * cases (12.1, 12.2) are SL2-B4c's.
 *
 * The limits L1 to L10 (7.3), CN-15a's rate check on every commitment
 * co-signed or completed, and P-1's coinless cap within CH-25's one budget
 * are SL2-B5's: the member's checks refuse (7.4), fail back (L8, and L1,
 * L7 at release) or wait (L9).
 *
 * The penalty record (CH-19: one (n, secret) entry per revocation, checked
 * first, CH-23) and the guard's revoked_high in S3 are SL2-B6a's.
 *
 * The member's penalties in S3 (10.1, 10.3a: the ladder profile's rungs,
 * signed by the signer from the revoked state it signed in S1) are
 * SL2-B6b's and SL2-B6c's: the penalty-file entry of the batch.
 *
 * Not here yet: the tower blobs (SL2-B7),
 * the host's penalties against the member (10.4), and the anchor-only
 * children's signatures in S2.
 *
 * No member balance is credited unless the configuration says the factory
 * passed the zero-balance gate (safety-rule.md 12, channel.md 14); nothing
 * in the program sets it yet. With the gate closed the host offers the
 * member nothing and the member accepts nothing.
 *
 * Pure core: strict C11, no allocation, no I/O; the state is the caller's
 * gz_che_t (large: allocate it). */
#ifndef GAZPACHO_CHANNEL_ENGINE_H
#define GAZPACHO_CHANNEL_ENGINE_H

#include "gazpacho/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_CHE_NONE 0xFFFFFFFFFFFFFFFFull   /* no commitment number yet */
#define GZ_CHE_MAX_UPD 64u                  /* updates in the log at once */
#define GZ_CHE_MAX_ID 0xFFFFFFFFFFFFull      /* the highest payment id a host may offer (12.1): never wraps */
#define GZ_CHE_MAX_EACH_WAY 4u              /* payments each way (7.5; the ladder profile, 10.3a) */
/* The later versions of one member commitment n the host took back that it keeps beside the first (7.4;
 * HOST-RECOVERY.md R7, D-449-2): seven, the most two honest sides can make, so that no honest history fails the
 * channel here (7.4: a refusal never closes an honest channel; rev449c L-1). The count: a version of n is taken
 * back at a refusal that arrives, or at a reconnection for an update of the member's that the host acknowledged
 * after it signed that version (12.1).
 * - A refusal that arrives marks its payment refused for good. From the first take-back until n is revoked the host
 *   offers nothing, so the payments that can be refused are those in its log before it: with the others pending
 *   toward the member, at most GZ_CHE_MAX_EACH_WAY.
 * - An update of the member's is acknowledged once, and the version signed next holds it. Until the member completes
 *   n nothing first signed in n is committed, so a payment of the member's acknowledged since the first version keeps
 *   its place (at most GZ_CHE_MAX_EACH_WAY of them), and the only other updates the member has are its answers to
 *   the host's payments committed before n, one each. Once it completes n, no version of n is taken back again.
 * A host payment is refused or answered, never both: 4 + 4 = 8 take-backs, the first and seven more.
 * test_channel_hostpub plays that history (four payments refused, each of the member's four payments overtaking a
 * version): eight take-backs, the channel open. One more can only come from a side that breaks a rule, and fails the
 * channel with every version kept. */
#define GZ_CHE_MAX_HELD_MORE (2u * GZ_CHE_MAX_EACH_WAY - 1u)
#define GZ_CHE_PSIG_LEN 98u                 /* partial_signature_with_nonce */

typedef enum {
    GZ_CHE_OK = 0,
    GZ_CHE_E_ARG,       /* a bad argument or message field */
    GZ_CHE_E_STATE,     /* not now: the protocol's order, or a failed channel */
    GZ_CHE_E_REFUSED,   /* an update this side refuses (the gate, a limit, the release rule) */
    GZ_CHE_E_FAILED,    /* the other side broke a rule: the channel fails (13.3), nothing signed */
    GZ_CHE_E_SIGNER,    /* the signer refused */
    GZ_CHE_E_FULL,      /* the update log is full */
    GZ_CHE_E_WAIT,      /* not yet: a condition that may still come (L9) */
    GZ_CHE_E_FROZEN,    /* the member's channel is frozen (CN-18, 13.2): the gate failed with a balance held */
    GZ_CHE_E_LIMIT      /* the signer refused at a limit (GZ_CHE_SIGNER_LIMIT): nothing signed, the channel goes on (7.4) */
} gz_che_err_t;

/* ---- the signer port (signer/: gazpacho/signer_channel.h) ---- */

/* J-1 (CLAIM-SAFETY 9.7; spec/journal.md 9.2a): one rung of the member's
 * claim ladder as the signer returns it, the signed transaction with its
 * witness (<sig> <secret> <leaf> <control block>, CE-4). A rung is 326 bytes
 * at most (a 34-byte payout script); GZ_CHE_RUNG_RAW is the bound the
 * engine, the journal record and its reader hold every rung to. */
#define GZ_CHE_RUNG_RAW 384u

typedef struct {
    uint16_t len;
    uint8_t raw[GZ_CHE_RUNG_RAW];
} gz_che_rung_t;

typedef struct {
    uint8_t psig[GZ_CHE_PSIG_LEN];
    uint8_t txid[32];
    uint32_t n_htlc;
    uint8_t htlc_txid[GZ_CH_MAX_HTLC][32];
    uint8_t htlc_sig[GZ_CH_MAX_HTLC][64];
} gz_che_signed_t;

/* sign_other's and complete's answer for a state above a limit the signer keeps (gz_sg_err_t's GZ_SG_E_LIMIT: CH-14
 * or the member's balance cap): a refusal by 7.4, never a failure of the channel. */
#define GZ_CHE_SIGNER_LIMIT 103

typedef struct {
    void *ctx;
    /* each returns 0 on success, the signer's refusal otherwise */
    int (*vnonce)(void *ctx, uint64_t n, uint8_t pubnonce[66]);
    /* `paid`: the payments this commitment takes out as fulfilled, with their
     * secrets: the signer derives the member's balance itself (signer-process.md P-5) */
    int (*sign_other)(void *ctx, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                      const uint8_t their_vnonce[66], gz_che_signed_t *out);
    int (*complete)(void *ctx, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                    const uint8_t psig[GZ_CHE_PSIG_LEN], uint8_t sig[64], uint8_t txid[32]);
    int (*check_secret)(void *ctx, const uint8_t point[33], const uint8_t secret[32]);
    /* the member's */
    int (*point)(void *ctx, uint64_t n, uint8_t point[33]);
    int (*member_secret)(void *ctx, uint64_t n, uint8_t secret[32]);
    /* the host's: a random secret and its point (CH-OP-3) */
    int (*host_pcs)(void *ctx, uint8_t secret[32], uint8_t point[33]);
    /* the host's: forget its signature of the member's commitment n, which
     * the member refused (7.4); `prev_txid` is n - 1's (gz_sg_ch_rollback) */
    int (*rollback)(void *ctx, uint64_t n, const uint8_t prev_txid[32]);
    /* the member's: sign every penalty of the host's revoked commitment of
     * state `st` with its secret (gz_sg_ch_penalties); `out` holds
     * GZ_CH_MAX_PENALTY entries */
    int (*penalties)(void *ctx, const gz_ch_state_t *st, const uint8_t secret[32], gz_ch_penalty_signed_t *out,
                     uint32_t *n);
    /* CN-9: erase every secret nonce held for the channel (a reconnection) */
    int (*drop_nonces)(void *ctx);
    /* J-1, the member's: sign the claim ladder (CE-4, SG-2: gz_sg_ch_claims)
     * of payment `htlc` (its index in `st`) on the host's commitment `n` of
     * state `st`, with the payment's secret; `out` holds
     * GZ_CH_CLAIM_MAX_RUNGS entries, `count` receives the rungs. Without it
     * the engine releases no payment a ladder must cover (fail closed). */
    int (*claims)(void *ctx, const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t secret[32],
                  gz_che_rung_t *out, uint32_t *count);
} gz_che_signer_t;

/* ---- messages (9.1) ---- */

enum {
    GZ_CHE_MSG_OPEN = 1,      /* open_channel (O1), the host's: points 0 and 1, verification nonce 0 */
    GZ_CHE_MSG_READY,         /* verification nonce for 1, after commitment 0 is complete */
    GZ_CHE_MSG_ADD,           /* update_add_htlc */
    GZ_CHE_MSG_FULFILL,       /* update_fulfill_htlc */
    GZ_CHE_MSG_COMMIT,        /* commitment_signed */
    GZ_CHE_MSG_REVOKE,        /* revoke_and_ack */
    GZ_CHE_MSG_FAIL,          /* update_fail_htlc */
    GZ_CHE_MSG_FEE,           /* update_fee: the host's only (CN-15) */
    GZ_CHE_MSG_REFUSED,       /* update_refused (7.4, CN-OP-1): the member's */
    GZ_CHE_MSG_REESTABLISH,   /* channel_reestablish (12.1) */
    GZ_CHE_MSG_CLOSE,         /* close_request (CH-21): the channel stops; the host publishes */
    GZ_CHE_MSG_ACCEPT,        /* accept_channel (O2): the member's points 0 and 1, verification nonce 0 */
    GZ_CHE_MSG_CREATED,       /* funding_created (O3): the host's psig on the member's commitment 0 */
    GZ_CHE_MSG_SIGNED         /* funding_signed (O4): the member's psig on the host's commitment 0 */
};

/* update_refused's reasons (7.3's checks) */
enum {
    GZ_CHE_WHY_COUNT = 1,     /* L3: max_accepted_htlcs */
    GZ_CHE_WHY_FLOOR,         /* L10: the host's floor on either commitment */
    GZ_CHE_WHY_IN_FLIGHT,     /* L4: max_htlc_value_in_flight */
    GZ_CHE_WHY_CAP,           /* L2: balance + pending incoming above channel_sat (CH-14) */
    GZ_CHE_WHY_RESERVE,       /* L2a: above channel_sat - host_reserve (terms.md 4.2a) */
    GZ_CHE_WHY_COPY,          /* L5: above UNPROTECTED_MAX before a counting copy acknowledged, or above balance_cap */
    GZ_CHE_WHY_BUDGET,        /* L6, L7: CH-25's one budget for unprotected value */
    GZ_CHE_WHY_EXPIRY,        /* L8 (failed back, never refused) */
    GZ_CHE_WHY_ENV            /* L8, L7 (b): the wallet has not set the chain environment yet (qr197 M1) */
};

typedef struct {
    uint8_t type;
    uint64_t id;                       /* ADD, FULFILL, FAIL, REFUSED: the payment's id (the offerer's counter);
                                          REESTABLISH: next_commitment_number */
    uint64_t amount;                   /* ADD; FEE: the rate (sat/kvB); REFUSED: the reason;
                                          REESTABLISH: next_revocation_number */
    uint32_t cltv;                     /* ADD */
    uint8_t hash[32];                  /* ADD */
    uint8_t preimage[32];              /* FULFILL */
    uint8_t psig[GZ_CHE_PSIG_LEN];     /* COMMIT, CREATED, SIGNED */
    uint32_t n_htlc;                   /* COMMIT (CREATED and SIGNED: 0, commitment 0 has no payment) */
    uint8_t htlc_sig[GZ_CH_MAX_HTLC][64];
    uint8_t secret[32];                /* REVOKE: the revoked commitment's per-commitment secret;
                                          REESTABLISH: your_last_per_commitment_secret */
    uint8_t point[33];                 /* REVOKE: the point for the sender's next commitment; OPEN, ACCEPT: point 0 */
    uint8_t point1[33];                /* OPEN, ACCEPT: point 1 */
    uint8_t vnonce[66];                /* REVOKE, OPEN, ACCEPT, READY, REESTABLISH: a verification nonce for the
                                          sender's next commitment (REESTABLISH: freshly drawn, CN-9) */
} gz_che_msg_t;

/* ---- the journal records (journal.md 9.2), as flags of one batch ---- */

#define GZ_CHE_REC_COMMIT0  0x01u   /* 0x00050006 commit0, S5 (the member's with S1: the host's commitment 0 signed) */
#define GZ_CHE_REC_S1       0x02u   /* 0x00050008 signed_other */
#define GZ_CHE_REC_S2       0x04u   /* 0x0005000a own_commitment */
#define GZ_CHE_REC_S3       0x08u   /* 0x0005000c revocation_in */
#define GZ_CHE_REC_S4       0x10u   /* 0x0005000e release */
#define GZ_CHE_REC_LOCAL    0x20u   /* 0x00050010 local_secret (host) */
/* J-1 (journal.md 9.2a): with S4, the member's release of a payment a claim
 * ladder covers. The batch holds 0x00050020 release_ladder (out->j1) before
 * its channel record, whose flags carry this bit */
#define GZ_CHE_REC_J1       0x40u
/* M-1 of J-1's read (journal.md 9.2a rule 5): with S4, a CN-18 keep (the
 * fulfil kept in the member's own log, never sent): no ladder covers it, the
 * claim is from the member's own commitment (gz_chcl_package). Every other
 * release a ladder must cover loads only with that ladder */
#define GZ_CHE_REC_KEPT     0x80u

/* ---- the state that is saved ---- */

enum { GZ_CHE_ADD = 1, GZ_CHE_FULFILL = 2, GZ_CHE_FAIL = 3, GZ_CHE_FEE = 4 };

typedef struct {
    uint8_t kind;                    /* GZ_CHE_ADD, GZ_CHE_FULFILL, GZ_CHE_FAIL, GZ_CHE_FEE */
    uint8_t from;                    /* the side that sent the update (gz_ch_side_t) */
    uint64_t id;                     /* the payment's id: ADD's own, FULFILL's and FAIL's the payment it removes */
    uint64_t amount;                 /* ADD: sat; FEE: the rate, sat/kvB */
    uint32_t cltv;
    uint8_t hash[32], preimage[32];
    /* BOLT 2's accounting, from this side: in my latest commitment (m_sig)
     * and my previous one revoked (m_ack); in the other side's latest that I
     * signed (o_sig) and its previous one revoked (o_ack) */
    uint8_t m_sig, m_ack, o_sig, o_ack;
    uint64_t o_sig_n;                /* the other side's commitment that first held it (o_sig) */
    uint8_t refused;                 /* the member refused it (7.4): in no commitment, removed at the next */
    uint8_t fail_back;               /* the member fails it back once committed (7.4: L8, L1, L7) */
    uint8_t held_var;                /* the host's: in a version of the member commitment held_n it took back (7.4) */
    uint8_t released;                /* ADD from the other side: our secret for it left (S4; 13.3, final) */
} gz_che_upd_t;

typedef struct {
    uint8_t used;
    uint64_t n;
    uint8_t point[33];
    uint8_t secret[32];              /* the host's own (journaled, CH-OP-3); zero otherwise */
} gz_che_pt_t;

/* A later version of the member commitment held_n that the host took back, as the host's recovery must know
 * it (HOST-RECOVERY.md R7, R8): its txid, and the host's own output on it. Not its whole state (D-449-1): every
 * node process holds 16 copies of the saved state in its signing memory (a test build's 17th is the node's own,
 * D-449-7), and node_sizing's bound for a 127-member factory has no room for a whole state in each. It is worked
 * out from the state the host signed, when that state rebuilds to the txid it signed, before the version is taken
 * back (take_back). */
#define GZ_CHE_VER_NO_OUTPUT UINT32_MAX
typedef struct {
    uint64_t value;                  /* the host's to_remote on it, sat */
    uint32_t vout;                   /* its place, or GZ_CHE_VER_NO_OUTPUT: the host has no output on it */
    uint32_t n_payments;             /* payment outputs on it */
    uint8_t txid[32];
} gz_che_ver_t;

typedef struct {
    uint32_t magic;
    uint8_t role;                    /* gz_ch_side_t */
    uint8_t failed;                  /* 13.3 */
    uint8_t waiting_revoke;          /* commitment_signed sent, its revoke_and_ack not yet received */
    uint8_t have_vnonce;
    uint8_t open_flags;              /* 1 our open sent, 2 theirs received */
    uint64_t member_base;            /* the member's balance net of payments resolved and pruned */
    uint64_t feerate;                /* commit_feerate net of update_fee resolved and pruned */
    uint8_t crossed;                 /* member: its refusals since its last completed commitment, less the
                                        commitment_signed ignored for them (7.4) */
    uint8_t stopped;                 /* close_request sent or received (12.2, 13.3): nothing more is signed */
    uint8_t behind;                  /* proven behind (12.2): no commitment completed or broadcast */
    uint8_t reest;                   /* our channel_reestablish sent, theirs not yet handled */
    uint8_t reest_vnonce[66];        /* the verification nonce it carried (public) */
    uint8_t their_last_secret[32];   /* the secret of their latest revoked commitment */
    uint64_t seq, rev_seq, commit_seq;   /* the order of our latest revoke_and_ack and commitment_signed */
    uint64_t own_n, other_n;         /* latest completed own commitment; latest other one signed */
    uint64_t other_revoked;          /* highest other commitment revoked to us */
    uint64_t next_id;                /* our next payment id */
    uint64_t their_next_id;          /* the other side's next payment id; the member's: a floor for it, one above the
                                      * highest host id in a commitment it completed (12.1) */
    uint32_t n_upd;
    gz_che_upd_t upd[GZ_CHE_MAX_UPD];
    gz_che_pt_t their_pt[4];         /* the other side's points by number */
    gz_che_pt_t my_pt[4];            /* the host's own secrets and points by number */
    uint8_t their_vnonce[66];        /* for the other side's next commitment (other_n + 1) */
    /* S2: the latest own commitment, complete */
    gz_ch_state_t own_state;
    uint8_t own_sig[64], own_txid[32];
    uint32_t own_n_htlc;
    uint8_t own_htlc_sig[GZ_CH_MAX_HTLC][64];   /* the other side's signatures on our HTLC transactions */
    uint8_t own_revoked_txid[32];               /* the previous one, revoked: its txid only */
    /* S1: the latest other-side commitment signed */
    gz_ch_state_t other_state;
    uint8_t other_txid[32];
    uint32_t other_n_htlc;
    uint8_t other_htlc_txid[GZ_CH_MAX_HTLC][32];
    /* the one before it (other_n - 1): what a revocation revokes (10.1),
     * and what a rollback returns to (7.4) */
    gz_ch_state_t prev_state;
    uint8_t prev_txid[32];
    uint32_t prev_n_htlc;
    uint8_t prev_htlc_txid[GZ_CH_MAX_HTLC][32];
    /* the host's (7.4, qr197 H1): the member's commitment it signed and took
     * back after a refusal, still valid for the member until it revokes
     * held_n. It may take back more versions of that one number (one for
     * each payment refused, one for each update of the member's at a
     * reconnection): held_state and held_txid are the first one's, and
     * held_more the later ones' in the order they were taken back, each
     * by its txid and the host's output on it, since the member holds the
     * host's signature for every one and may publish it (HOST-RECOVERY.md
     * R7, R8; rev443g M-1). They stay,
     * known as old, after held_n is revoked, until another number is taken
     * back. The refused payments of every version stay in the log (held_var)
     * until held_n is revoked. GZ_CHE_NONE none */
    uint64_t held_n;
    gz_ch_state_t held_state;
    uint8_t held_txid[32];
    uint32_t n_held_more;
    gz_che_ver_t held_more[GZ_CHE_MAX_HELD_MORE];
} gz_che_persist_t;

/* J-1 (journal.md 9.2a): the claim ladder signed at a release, journaled in
 * the batch that releases the payment, before anything is sent. */
typedef struct {
    uint64_t id;                     /* the payment: the host's update_add_htlc id */
    uint64_t n;                      /* the host commitment the ladder spends (other_n at the release) */
    uint32_t htlc;                   /* the payment's index in n's state */
    uint8_t hash[32];                /* its payment_hash */
    uint8_t txid[32];                /* n's txid */
    uint32_t count;                  /* rungs, 1 to GZ_CH_CLAIM_MAX_RUNGS */
    gz_che_rung_t rung[GZ_CH_CLAIM_MAX_RUNGS];
    /* CE-2: a covered payment's host rung signatures (claim_rung_sigs for
     * this id and n, checked), one per rung, and the key they verify by;
     * n_host 0 for an uncovered payment */
    uint32_t n_host;
    uint8_t host_key[32];
    uint8_t host_sig[GZ_CH_RUNG_SIGS_MAX][64];
} gz_che_ladder_t;

/* ---- what to do, in order ---- */

enum { GZ_CHE_ACT_SAVE = 1, GZ_CHE_ACT_SEND = 2 };
#define GZ_CHE_MAX_ACT 40u   /* a retransmission: a batch, a revocation, the updates and a signature */

typedef struct {
    uint8_t kind;
    uint32_t records;                /* SAVE: GZ_CHE_REC_* flags of the batch */
    gz_che_msg_t msg;                /* SEND */
} gz_che_act_t;

typedef struct {
    uint32_t n;
    gz_che_act_t act[GZ_CHE_MAX_ACT];
    /* the batch a SAVE writes: the saved state after this call, and the
     * entries a record adds that the state does not keep */
    gz_che_persist_t snap;
    uint64_t s3_n;                   /* S3: the revoked number ... */
    uint8_t s3_secret[32];           /* ... and its secret (the penalty record's entry, CH-19) */
    uint64_t revoked_high;           /* S3: the guard record's revoked_high (safety-rule.md R6); GZ_CHE_NONE none */
    uint32_t n_pen;                  /* S3, the member's: the penalty-file entry, every penalty of s3_n */
    gz_ch_penalty_signed_t pen[GZ_CH_MAX_PENALTY];
    uint64_t s4_id;                  /* S4: the payment released ... */
    uint8_t s4_preimage[32];         /* ... and its preimage (CH-10) */
    /* GZ_CHE_REC_J1: its claim ladder (J-1), in the caller's storage: the
     * caller sets the pointer and every call keeps it (the ladder is 31 KB:
     * one buffer serves a payment engine's calls, not one per output). NULL:
     * no storage, so no release a ladder must cover (GZ_CHE_E_SIGNER) */
    gz_che_ladder_t *j1;
    /* CE-2: the host's claim_rung_sigs the caller kept for a covered
     * payment (gz_che_rung_sigs accepted it), in the caller's storage; every
     * call keeps the pointer. A covered release takes it only for its own
     * id, n and txid; otherwise the release waits (GZ_CHE_E_WAIT) */
    const gz_ch_rung_sigs_t *cover;
} gz_che_out_t;

/* ---- the engine ---- */

/* gz_che_persist_t.reest: 0 none; our channel_reestablish sent and theirs awaited; theirs taken and their
 * channel_ready awaited (gz_che_config_t.ready_at_reest). Any but 0: no payment offered, taken or committed. */
#define GZ_CHE_REEST_SENT 1u
#define GZ_CHE_REEST_READY 2u

typedef struct {
    gz_ch_side_t role;
    gz_ch_state_t base;              /* funding, keys, delays, rates; balances, payments and points ignored */
    uint64_t tree_rate;              /* R, sat/kvB: CN-15's floor for commit_feerate (at least 1) */
    uint64_t fee_ceiling;            /* the member's ceiling for update_fee (exit.md open point 18) */
    uint64_t max_in_flight;          /* L4: the member's max_htlc_value_in_flight; 0 the capacity */
    /* L2a: the member-imposed host reserve (7.2; terms.md 4.2a), 0 none. The member refuses a payment that would
     * leave it more than channel_sat less this; the host's gz_che_add offers none. */
    uint64_t host_reserve;
    /* The most the member's own signer lets it hold on this channel, sat (signer-process.md 5.11 C3), its pending
     * payments with it; 0: UNPROTECTED_MAX, the shipped signer's. The member refuses a payment above it (L5, 7.4)
     * whatever copy there is, and the host's gz_che_add offers none (gz_che_offer_fits). */
    uint64_t balance_cap;
    uint32_t min_expiry_delta;       /* L8: (n + 1)·A + (B - 1) + M (exit.md 4.4) */
    /* L8a (I-2, fix round 1; payment.md section 0): the acceptance floor,
     * (n + 1)·A + (B - 1) + M_host + A, so the member's last commit or
     * release is A blocks before the host's forced-exit date toward it
     * (PM-13); 0 takes min_expiry_delta (the floor before I-2), above it the
     * engine refuses the config. A payment
     * between this floor and min_expiry_delta (L8b) is taken, with no own
     * route: it waits for the host to go first (CLAIM-SAFETY 1.4) */
    uint32_t accept_delta;
    uint32_t host_stop_credit;       /* L8: the height from which no payment is committed (exit.md 4.4) */
    /* channel_ready follows channel_reestablish (channel.md 8.2, 12.1): a channel opened inside its factory's creation
     * round says ready only once that factory is Live, long after its opening's nonces are gone. 1: at every
     * re-establishment with both sides at commitment 0, each sends channel_ready, and until the other's has come
     * nothing else is taken, offered or signed (gz_che_persist_t.reest at GZ_CHE_REEST_READY). 0: ready follows
     * commitment 0 at once, and once only */
    int ready_at_reest;
    int coinless;                    /* L7 (a): the member's wallet holds no coin */
    /* the penalty record's fixed part (CH-19, 10.2) */
    uint32_t chan_index, epoch;      /* the revocation basepoint's index and restore epoch (CH-18) */
    uint8_t payout_script[34];       /* the factory's payout_script (CH-OP-1) */
    uint8_t payout_len;
    int gate_passed;                 /* the zero-balance gate (14) at the open or start: 1 only when it passed for any member balance in this channel (a design-2 factory) */
    /* CN-18 (safety-rule.md 12), the member's: the gate at the open or start
     * failed while the member held a balance here (GZ_ZB_GATE_FAILED). The
     * engine starts frozen (gz_che_frozen). The node derives it again at
     * every start, from the held set, never from a saved flag. */
    int gate_failed;
    /* gz_che_restore only: the saved state is of gz_che_persist_t's layout
     * before CE-1 (#354; the node's decoder, spec/journal.md 9.5). Every
     * saved state is then marked GZ_CH_CLAIM_DELAY_LEGACY: its HTLC-timeouts
     * were signed with nSequence 1, and what the saved bytes hold there was
     * padding. 0: each state keeps the claim_delay it was saved with. */
    int saved_pre_ce1;
    /* The zero-balance gate (14, CN-17) asked again before every credit to
     * the member, with what the member holds before (owed_held) and after
     * (owed_new): 1 lets the credit happen; GZ_CHE_GATE_FAILED (the member
     * holds a balance and the factory fails the gate, CN-18) freezes the
     * member's channel; anything else refuses it. Without a callback the
     * engine credits a member nothing (fail closed): the node
     * (core/node/chanpart.c) gives the live gate, a test its own. */
    int (*gate)(void *gate_ctx, uint64_t owed_held, uint64_t owed_new);
    void *gate_ctx;
    /* CE-2 (COVER-1.0.md 0W.6, 0W.7; #376 channel.md RG-11 step 2), the
     * member's: 1 when the seat's cover terms say the host's payment `id` of
     * `amount` sat is covered, with the host's x-only key in its covered
     * success leaf in `key`; 0 uncovered. A covered payment is released only
     * with the host's rung signatures for the commitment that carries it
     * (gz_che_rung_sigs, out->cover), checked before anything is signed and
     * journaled with the ladder. NULL: nothing is covered (no build has
     * cover terms or the covered leaf yet, D-ce2-1). */
    int (*covered)(void *cover_ctx, uint64_t id, uint64_t amount, uint8_t key[32]);
    void *cover_ctx;
    gz_che_signer_t signer;
    const secp256k1_context *ctx;
} gz_che_config_t;

/* What the wallet knows now, outside the channel (7.3): the tip; L7's fee
 * estimate for the blocks before a payment's date above the anchor-only
 * package rate, and its package check; L5's and L9's counting copies. */
typedef struct {
    uint32_t tip;
    int fee_high;                    /* L7 (a) */
    int pkg_ok;                      /* L7 (b): a counted server accepted a package within PKG_CHECK */
    int copy_any;                    /* L5: a counting copy has acknowledged a write for this channel */
    uint64_t copy_through;           /* L9: the highest revoked number whose record entries a copy holds; GZ_CHE_NONE none */
    /* The member's (exit.md 6.1, 6.4; docs/SLICE-3-PLAN.md S3-R2 step 1, S3-R6; 7.2 rule 3, 7.3 rule 3), GZ_CHE_HOLD_*:
     * what the wallet holds back now. 0: nothing. */
    uint8_t hold;
} gz_che_env_t;
/* Take in no new incoming payment: one offered is committed and failed back, as L8's (the pre-freeze of the
 * person's close request; payments already in flight still settle). */
#define GZ_CHE_HOLD_NEW     1u
/* Release no incoming payment's secret that is not released yet: the payment is failed back (the penalty watch is
 * not back for the channel, or its output is spent). A secret already released is still sent again. Never the
 * exit engine's on-chain claims. */
#define GZ_CHE_HOLD_RELEASE 2u

typedef struct {
    gz_che_config_t cfg;
    gz_che_env_t env;
    int env_set;                     /* gz_che_set_env called since init or restore (qr197 M1) */
    int frozen;                      /* CN-18, the member's: frozen as at exit_started (13.2); never saved,
                                        derived again at every start (cfg.gate_failed) */
    gz_che_persist_t p;
    /* scratch, zero between calls */
    gz_ch_state_t st;
    gz_ch_commit_t commit;
    gz_ch_htlc_tx_t htlc[GZ_CH_MAX_HTLC];
} gz_che_t;

/* The gate callback's answer for GZ_ZB_GATE_FAILED (CN-18). */
#define GZ_CHE_GATE_FAILED 2

/* CN-18 (channel.md 14; safety-rule.md 12), the member's: once the gate
 * fails while it holds a balance (cfg.gate_failed at the open or start, or
 * the gate's answer GZ_CHE_GATE_FAILED to a credit), the channel is frozen as
 * at exit_started (13.2): it signs and revokes nothing more, sends no
 * secret, fails no payment back, offers and takes no update, so nothing it is
 * owed is lowered; those calls answer GZ_CHE_E_FROZEN. gate_passed is cleared
 * with it, so no payment is offered or taken over it. What it still does
 * protects the member: gz_che_fulfill keeps an irrevocably committed payment
 * owed it (S4, nothing sent) for the claim on chain (gz_chcl_released); it
 * takes the host's revoke_and_ack, update_fulfill_htlc for its own payments,
 * and re-establishes after gz_che_reconnect, sending nothing again. The node
 * raises gate_failed and leaves alone by the held path. 1 when frozen. */
int gz_che_frozen(const gz_che_t *e);

/* cfg->base.claim_delay 0 is resolved here to GZ_CH_CLAIM_DELAY_DEFAULT
 * (e->cfg keeps the resolved D), so every state built and saved holds its
 * D, never 0 (CE-1, rev354d-b M1). */
gz_che_err_t gz_che_init(gz_che_t *e, const gz_che_config_t *cfg);
/* After a restart: the state of the last batch saved. The signer must be
 * bound again with own_n, other_n and other_txid (signer_channel.h). Each
 * saved state keeps its claim_delay (CE-1: the D its transactions were
 * signed under), every one GZ_CH_CLAIM_DELAY_LEGACY under
 * cfg->saved_pre_ce1; GZ_CHE_E_ARG for a saved claim_delay that is neither
 * legacy nor a D gz_ch_claim_delay accepts, 0 included (no state is saved
 * with 0; reading it as the default would re-time the state when the
 * default changes): fail closed. */
gz_che_err_t gz_che_restore(gz_che_t *e, const gz_che_config_t *cfg, const gz_che_persist_t *saved);

/* The opening (messages.md 14.2): the host sends open_channel (O1); the
 * member sends nothing (its accept_channel answers O1). */
gz_che_err_t gz_che_start(gz_che_t *e, gz_che_out_t *out);
/* This side refuses the opening (channel.md 8.3: the node's checks of the
 * opening's terms; messages.md 7.9 reason 131): the channel fails (13.3),
 * nothing more is signed. GZ_CHE_E_STATE once its commitment 0 is complete. */
gz_che_err_t gz_che_abort(gz_che_t *e, gz_che_out_t *out);
/* update_add_htlc. GZ_CHE_E_WAIT at the host while gz_che_offer_waits: offer it again later, nothing is refused.
 * GZ_CHE_E_REFUSED, with nothing sent, also when the host's floor would not hold on a commitment still to come
 * (7.1, rule 39): with every update in the log and, at the host, a payment with an output for each of the member's
 * slots that holds none. */
gz_che_err_t gz_che_add(gz_che_t *e, uint64_t amount, const uint8_t hash[32], uint32_t cltv, gz_che_out_t *out);
/* The host's (7.4): 1 while a member commitment it signed and took back after a refusal is not revoked. It offers
 * no payment until then; gz_che_pending is 1 meanwhile, so the caller signs the member's next commitments (at most
 * two, with nothing new in them if need be) and the wait ends within two rounds of an answering member. */
int gz_che_offer_waits(const gz_che_t *e);
gz_che_err_t gz_che_commit(gz_che_t *e, gz_che_out_t *out);
/* update_fulfill_htlc for the other side's payment `id` (CH-12): only once
 * the payment is irrevocably committed (9.1: in both latest commitments,
 * every earlier one of either side lacking it revoked) and no commitment of
 * the other side below its latest is unrevoked; then S4 before the send.
 * GZ_CHE_E_REFUSED otherwise, with nothing saved or sent. Not yet: L9's
 * wait for a counting copy's acknowledgement above UNPROTECTED_MAX
 * (SL2-B5, SL2-B7).
 * J-1 (journal.md 9.2a), the member's first release of a payment the host
 * offered: on a claim-safe state (CE-1's D) where the payment has an output
 * on the host's latest commitment, the signer signs its claim ladder first
 * (cfg.signer.claims) and the S4 batch carries it (GZ_CHE_REC_J1, out->j1).
 * The signer refusing, no claims port, no ladder storage (out->j1 NULL), or
 * an answer with no rung, too many or a rung over GZ_CHE_RUNG_RAW:
 * GZ_CHE_E_SIGNER, nothing saved or sent,
 * the payment not released (it waits; the release deadline fails it back,
 * 7.4). No ladder for a state before CE-1, a payment trimmed there, CN-18's
 * keep, or a fulfil sent again. */
/* The payments out as fulfilled in only one of a saved state's two
 * commitments, own_state and other_state (with `prev`, own_state and
 * prev_state), for the signer's bind after a restart (signer-process.md
 * P-5): the count. */
uint32_t gz_che_paid_between(const gz_che_persist_t *p, int prev, gz_ch_paid_t out[GZ_CHE_MAX_UPD]);
gz_che_err_t gz_che_fulfill(gz_che_t *e, uint64_t id, const uint8_t preimage[32], gz_che_out_t *out);
/* CE-2 (#376 messages.md 14.12, channel.md RG-11 step 2): the member's
 * reading of the host's claim_rung_sigs `m`, with nothing in the engine
 * changed; `kept` is the one the caller holds (count 0: none), replaced by
 * `m` only on GZ_CHE_OK.
 * - GZ_CHE_OK: accepted; the caller keeps it for the release (out->cover).
 * - GZ_CHE_E_WAIT: ignored, no state change: for a commitment other than
 *   the host's latest (stale), while an earlier host commitment is
 *   unrevoked (not quiet), for a payment not yet irrevocably committed or
 *   not the next to release (the lowest pending id), or the same bytes as
 *   `kept` again.
 * - GZ_CHE_E_REFUSED: refused, `kept` unchanged: on a host's engine, for an
 *   id that is no pending payment of the host's, an uncovered or trimmed
 *   payment, n's txid not the one the member co-signed, a count other than
 *   the ladder's, a signature that does not verify by the cover key over its
 *   own rung, or other bytes for the (id, n) of `kept`.
 * GZ_CHE_E_ARG for NULL arguments. */
gz_che_err_t gz_che_rung_sigs(const gz_che_t *e, const gz_ch_rung_sigs_t *m, gz_ch_rung_sigs_t *kept);
gz_che_err_t gz_che_recv(gz_che_t *e, const gz_che_msg_t *m, gz_che_out_t *out);
/* update_fail_htlc for the other side's payment `id`: once it is
 * irrevocably committed (BOLT 2); it releases nothing, and nothing is saved
 * first. */
gz_che_err_t gz_che_fail(gz_che_t *e, uint64_t id, gz_che_out_t *out);
/* update_fee (CN-15): the host's only, at least R, and only when the host's
 * output still holds its floor on both sides' next commitments and on every
 * commitment still to come (7.1, rule 39; asked only of a rate above every one
 * in force or pending): GZ_CHE_E_REFUSED otherwise, with nothing sent. */
gz_che_err_t gz_che_update_fee(gz_che_t *e, uint64_t rate, gz_che_out_t *out);

/* A new connection (12.1, BOLT 2 "Message Retransmission"): every secret
 * nonce is erased first (CN-9), the updates no commitment_signed covered
 * are forgotten on both sides, and channel_reestablish carries a freshly
 * drawn verification nonce. On the other side's channel_reestablish the
 * engine retransmits, in their original order, the revoke_and_ack and the
 * commitment_signed (re-signed under the new nonce, the same commitment,
 * CN-13) the other side lacks. A side proven behind (a valid secret for a
 * commitment it has not revoked) stops, completes nothing more and sends
 * close_request; a side that finds the other behind stops and sends
 * close_request, its penalty record ready (12.2). Any other mismatch fails
 * the channel. Not during the opening. */
gz_che_err_t gz_che_reconnect(gz_che_t *e, gz_che_out_t *out);
/* Whether this side may broadcast its latest complete commitment: not once
 * it has been proven behind (12.2: it may hold a revoked state). It knows
 * nothing of a host's restore (safety-rule.md H22): a host MUST ask
 * gz_pay_may_publish / gz_pay_may_force (gazpacho/payment.h) instead. */
int gz_che_may_close(const gz_che_t *e);
/* The member's own close request (exit.md CH-21; docs/SLICE-3-PLAN.md S3-R2,
 * 7.2 rule 3): from the moment its caller saves the request, the channel is
 * stopped as after 12.2's close_request: nothing more is added, accepted,
 * signed, released or re-established on it. The engine saves and sends
 * nothing here: the caller MUST save the engine's state (gz_che_persist_t,
 * now stopped) in the same batch as its request, before it answers or sends,
 * and sends close_request itself. A member's channel past its opening only
 * (GZ_CHE_E_STATE otherwise, nothing changed); calling it again changes
 * nothing. */
gz_che_err_t gz_che_closing(gz_che_t *e);
/* The host's (HOST-RECOVERY.md section 5, part 2; exit.md H19): the same stop on the host's side, before it publishes
 * its latest commitment, so that nothing is signed or revoked on the channel after that commitment is chosen. The
 * caller MUST save the state in the same batch or an earlier one than the first broadcast. A host's channel past its
 * opening only (GZ_CHE_E_STATE otherwise, nothing changed); calling it again changes nothing. */
gz_che_err_t gz_che_host_stop(gz_che_t *e);

/* The penalty record (CH-19, 10.2): its fixed part, from the channel's
 * terms; its entries are the S3 batches' (n, secret), appended in order. */
typedef struct {
    uint32_t chan_index, epoch;
    uint8_t host_delayed[33], host_payment[33];
    uint32_t to_self_delay;          /* W */
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint8_t payout_script[34];
    uint8_t payout_len;
    uint8_t use_revocation_leaf;     /* always 1 under this draft's to_local (10.2) */
    uint64_t revoked_high;           /* the highest number revoked, GZ_CHE_NONE none */
} gz_che_record_t;

void gz_che_record(const gz_che_t *e, gz_che_record_t *rec);
/* 10.2, safety-rule.md R6: a record is complete when its entries are every
 * number from 0 to the guard's revoked_high, appended in order. With no
 * guard (GZ_CHE_NONE) a record can only be judged against its own last
 * entry, which is the loss the guard prevents: a stale copy looks whole. */
int gz_che_record_complete(const uint64_t *entries, size_t count, uint64_t guard_high);

/* Set what the wallet knows now (7.3); kept until the next call. */
void gz_che_set_env(gz_che_t *e, const gz_che_env_t *env);
/* UNPROTECTED_MAX: 1% of channel_sat, at most 10,000 sat (exit.md 4.6). */
uint64_t gz_che_unprotected_max(const gz_che_t *e);
/* The configuration's balance_cap (UNPROTECTED_MAX where it is 0), at most channel_sat (CH-14). */
uint64_t gz_che_balance_cap(const gz_che_t *e);
/* L5 at the host, which gz_che_add asks before it offers a payment of
 * `amount` sat (GZ_CHE_E_REFUSED; payment.md PM-10 step 8): 1 when no commitment still to be signed would hold more
 * than the cap, and than channel_sat less the host reserve, for the member. A payment the member failed back counts until
 * its removal is committed on both sides, so a payment that fits here is
 * within the member's own L5 whatever is on its way (channel.md 7.3, 7.4). */
int gz_che_offer_fits(const gz_che_t *e, uint64_t amount);
/* Whether the member must fail payment `id` back (7.4: L8, L1, L7). */
int gz_che_must_fail_back(const gz_che_t *e, uint64_t id);
/* The host's: payment `id` was refused after the host signed a member
 * commitment holding it (7.4). It is in no new commitment, but the member
 * may still publish that commitment: the payment is not failed upstream
 * until it leaves the log, once the member revokes that commitment. */
int gz_che_held(const gz_che_t *e, uint64_t id);
/* Payment `id` offered by the other side: this side released its secret
 * (S4). Final (13.3): never failed back; if the channel fails or the other
 * side never takes the fulfil, it is claimed on chain by go_on_chain_by. */
int gz_che_released(const gz_che_t *e, uint64_t id);

/* Whether payment `id` offered by `from` is irrevocably committed (9.1). */
int gz_che_irrevocable(const gz_che_t *e, gz_ch_side_t from, uint64_t id);

/* What the log says of payment `id` offered by `from` (read only; for the
 * payment engine, SL2-C1 to SL2-C3b). `present` 0: not in the log, either
 * never added, forgotten at a reconnection, or removed and pruned once its
 * removal was irrevocably committed. */
typedef struct {
    uint8_t present;
    uint8_t other_signed;            /* in a commitment of the other side this side signed (o_sig) */
    uint8_t own_signed;              /* in this side's latest complete commitment (m_sig) */
    uint8_t irrevocable;             /* 9.1 */
    uint8_t removal;                 /* 0, GZ_CHE_FULFILL or GZ_CHE_FAIL: a removal in the log */
    uint8_t refused;                 /* the member refused it (7.4) */
    uint8_t held;                    /* the host's: refused, held in a commitment still valid (7.4) */
    uint8_t fail_back;               /* the member must fail it back (7.4) */
    uint64_t amount;
    uint32_t cltv;
    uint8_t hash[32];
} gz_che_htlc_t;

int gz_che_htlc(const gz_che_t *e, gz_ch_side_t from, uint64_t id, gz_che_htlc_t *info);
/* Whether to sign the other side's next commitment: it lacks updates, or a version the host took back must still be
 * revoked (gz_che_offer_waits). */
int gz_che_pending(const gz_che_t *e);
/* The payments `from` offered that still hold a slot of the 4 each way
 * (7.5; every add not yet pruned, as the engine counts it for L3). */
uint32_t gz_che_pending_way(const gz_che_t *e, gz_ch_side_t from);
/* The member's balance on its latest complete commitment (B_m, 4.5). */
uint64_t gz_che_member_balance(const gz_che_t *e);

#ifdef __cplusplus
}
#endif

#endif

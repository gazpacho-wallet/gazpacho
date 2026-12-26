/* The member's close request, design 2 (spec/exit.md CH-21, 4.4, 6.1,
 * U-4; journal.md 9.1 channel_status; docs/SLICE-3-PLAN.md S3-R2, S3-R4,
 * piece S3-3). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. The host's half (H-4) is
 * exit_force.h (S3-2).
 *
 * The member's wallet, for one channel:
 *   - offers its person a request only while the tip is at most
 *     close_ask_by(m) = host_force_by(m) - M_lag, its balance or a pending
 *     payment is above 0, and no cooperative close holds its partial
 *     signature (S3-R3); a restored wallet and a failed channel ask at any
 *     height and skip the wait;
 *   - for a person's request: stops adding and accepting payments, lets
 *     those in flight settle for at most PREFREEZE_S (60 s), then saves
 *     channel_status closing, reason request_saved, tip T_req, and only then
 *     tells the person "accepted" (a crash before that save leaves no
 *     request, and the channel works again);
 *   - before the first send on an established, authenticated connection to
 *     the host: saves channel_status closing, reason request_delivered, tip
 *     T_sent, once; neither T_req nor T_sent ever moves (a resend, a
 *     reconnection, a restart); it resends at every connection until a
 *     spend of the channel output is confirmed;
 *   - from the first save it signs nothing more on that channel and answers
 *     every close_check not ready (reason 138, CCL-4);
 *   - close_answer_due = T_sent + CLOSE_ANSWER_BLOCKS + M_lag + M_safe;
 *     past it (T_dl > close_answer_due), the balance still inside the
 *     factory (no confirmed spend of the channel output, no confirmed close
 *     or move): the trigger close_unanswered, an OFFER (as host_silent):
 *     leave now (U-1, B_m on its own commitment's to_local less the fees the
 *     person chooses) or wait for E (the payout that applies to the path's
 *     current state); waiting only once T_dl + n*A >= E, and always for a
 *     restored channel (CN-9: it never broadcasts a commitment from its
 *     journal). Nothing is automatic;
 *   - the first confirmed spend of the channel output ends the request,
 *     classified (CH-21): answered (a host commitment the member co-signed
 *     and holds no revocation secret for: its current one, or the previous
 *     one while its revocation is outstanding; its outputs re-checked
 *     against the co-signed bytes), revoked (O-1 answers it), its own
 *     commitment (U-1 goes on), a payout or the distribution (6.4), a close
 *     or move (close.md). A host transaction that is none of these is never
 *     counted as an answer: unconfirmed it changes nothing (the trigger and
 *     the member's own exit stay open); confirmed it is unexplained.
 *
 * Every date comes from the saved request and the chain view, never from a
 * host message, so it stays right with the host stopped.
 *
 * [MILESTONE-ONLY] MT-82: since S3-4 the member program routes the person's
 * request, the resend, the close_check answer and every spend of the channel
 * output through this core, with the two closing entries in the journal's
 * channel_status record (core/node/leave.c); a restored wallet's and a failed
 * channel's own requests have no caller yet. Real 1.0: every origin wired
 * (docs/SLICE-3-PLAN.md 7.2).
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. */
#ifndef GZ_EXIT_REQUEST_H
#define GZ_EXIT_REQUEST_H

#include <stddef.h>
#include <stdint.h>
#include "gazpacho/tree.h"

/* exit.md 4.3: the constants the member's request uses (copied into the
 * factory's exit_plan when it goes live, never loosened). Every value is
 * proposed. */
typedef struct {
    uint32_t A;            /* confirmation allowance per transaction, signet 6 */
    uint32_t M_lag;        /* chain-view lag, signet 2 */
    uint32_t M_safe;       /* general margin, signet 6 */
    uint32_t answer;       /* CLOSE_ANSWER_BLOCKS, 144 */
    uint32_t prefreeze_s;  /* PREFREEZE_S, 60 s */
} gz_xq_consts_t;

#define GZ_XQ_PREFREEZE_S 60u
#define GZ_XQ_CLOSE_NOT_READY 138u   /* close_check's reason once a request is saved (CCL-4; close.h GZ_CLOSE_R_QUIET) */

/* The signet values of exit.md 4.3. */
void gz_xq_consts_signet(gz_xq_consts_t *k);

typedef enum {
    GZ_XQ_OK = 0,
    GZ_XQ_ARGUMENT,        /* NULL, a zero constant, or a date that would wrap */
    GZ_XQ_NO_DATE          /* no request delivered yet: no close_answer_due */
} gz_xq_err_t;

/* close_ask_by(m) = host_force_by(m) - M_lag (exit.md 4.4); host_force_by
 * from the member's own exit_plan and chain view (design 2: gz_xf_dates, never the INTERIM gz_exit_host_force_by). */
gz_xq_err_t gz_xq_ask_by(uint32_t host_force_by, const gz_xq_consts_t *k, uint32_t *ask_by);

/* Who asked (saved with the request). */
enum {
    GZ_XQ_PERSON = 0,      /* the person, through the local API */
    GZ_XQ_RESTORED,        /* a restored wallet (6.7): every channel, at any height, no wait, waiting for E only */
    GZ_XQ_FAILED           /* a failed channel (13.3): at any height, no wait */
};

/* The member's request for one channel: the two closing entries of
 * channel_status and what this run knows besides. */
typedef struct {
    uint8_t origin;        /* GZ_XQ_PERSON, ... (saved) */
    uint8_t saved;         /* request_saved written, at t_req (saved) */
    uint8_t delivered;     /* request_delivered written, at t_sent (saved) */
    uint32_t t_req;
    uint32_t t_sent;
    /* this run only, never saved */
    uint8_t freezing;      /* a person's request is waiting for payments in flight: none added or accepted */
    uint8_t resent_late;   /* a send at a tip after t_sent + M_lag + M_safe: the host may have received it late */
    uint8_t ended;         /* a confirmed spend of the channel output (or a close or move) ended it */
    uint8_t end;           /* how (gz_xq_end_t) */
    uint32_t end_height;
} gz_xq_t;

/* close_answer_due = T_sent + CLOSE_ANSWER_BLOCKS + M_lag + M_safe (exit.md
 * 4.4). GZ_XQ_NO_DATE before request_delivered: a request saved while the
 * host was unreachable has no due date until it is first sent. */
gz_xq_err_t gz_xq_answer_due(const gz_xq_t *q, const gz_xq_consts_t *k, uint32_t *due);

/* ---- asking ---- */

typedef struct {
    uint32_t tip;
    uint32_t ask_by;       /* close_ask_by(m) (gz_xq_ask_by) */
    uint8_t origin;        /* GZ_XQ_PERSON, ... */
    uint8_t stake;         /* the member's balance or a pending payment is above 0 */
    uint8_t close_held;    /* a cooperative close of the factory holds its partial signature unresolved (close.md C13) */
    uint32_t in_flight;    /* payments in flight on the channel now */
    uint32_t waited_s;     /* seconds since this request's pre-freeze began (0 at the first call) */
} gz_xq_ask_in_t;

typedef enum {
    GZ_XQ_ASK_SAVE = 0,    /* q holds the request at T_req = tip: the caller MUST durably save request_saved before it
                            * tells the person "accepted" or sends; if the save fails it reloads q from the last
                            * saved record (no request), reports a failure, and the channel works again */
    GZ_XQ_ASK_WAIT,        /* a person's request with payments in flight: add and accept none, ask again (the wait
                            * never passes prefreeze_s) */
    GZ_XQ_ASK_HELD,        /* already saved: nothing changes, the first T_req stands */
    /* The three refusals below (and any after a WAIT): nothing saved, nothing sent, and the pre-freeze, if one
     * had begun, is over: gz_xq_may_update is 1 again without a call of gz_xq_abandon */
    GZ_XQ_ASK_LATE,        /* a person's request after close_ask_by(m): nothing saved, nothing sent */
    GZ_XQ_ASK_NO_STAKE,    /* a person's request with nothing at stake: not offered (D-s3spec-12) */
    GZ_XQ_ASK_CLOSE_HELD,  /* a cooperative close holds the member's partial signature: pushed through it first */
    GZ_XQ_ASK_ENDED,       /* the channel output is already spent */
    GZ_XQ_ASK_BAD          /* NULL, a zero constant, or an origin not above */
} gz_xq_ask_t;
gz_xq_ask_t gz_xq_ask(gz_xq_t *q, const gz_xq_consts_t *k, const gz_xq_ask_in_t *in);

/* The person's request was not saved after all (a failed save, a crash
 * before it, the call given up): the channel works again. */
void gz_xq_abandon(gz_xq_t *q);

/* May the channel add or accept a payment, or sign anything (channel.md
 * 13.3)? 0 from the pre-freeze of a person's request on, and for good once
 * a request is saved. */
int gz_xq_may_update(const gz_xq_t *q);

/* close_check's answer (CCL-4): GZ_XQ_CLOSE_NOT_READY once a request is
 * saved, so no cooperative close starts on a closing channel; else 0. */
uint32_t gz_xq_close_check(const gz_xq_t *q);

/* ---- sending ---- */

typedef enum {
    GZ_XQ_SEND_SAVE_FIRST = 0, /* the first send on a live connection: q holds T_sent = tip; the caller MUST durably
                                * save request_delivered before the bytes leave (a failed save: reload, send
                                * nothing) */
    GZ_XQ_SEND_NOW,        /* a resend: send; T_sent stands */
    GZ_XQ_SEND_NOT_LIVE,   /* the connection is not established and authenticated: send nothing, save nothing */
    GZ_XQ_SEND_NONE        /* no saved request, or it has ended: send nothing */
} gz_xq_send_t;
gz_xq_send_t gz_xq_send(gz_xq_t *q, const gz_xq_consts_t *k, uint32_t tip, int live);

/* ---- what ends it ---- */

/* What the watch engine found spending the channel output (or the
 * factory), as the member's own records name it. */
enum {
    GZ_XQ_SPEND_HOST_COMMIT = 1, /* a host commitment of this channel (by its commitment number) */
    GZ_XQ_SPEND_OWN_COMMIT,      /* the member's own commitment */
    GZ_XQ_SPEND_PAYOUT,          /* the channel payout, a tree payout or the distribution transaction */
    GZ_XQ_SPEND_CLOSE_OR_MOVE,   /* a close or move transaction of the factory */
    GZ_XQ_SPEND_OTHER            /* anything else */
};
typedef struct {
    uint8_t kind;          /* GZ_XQ_SPEND_* */
    uint32_t confs;        /* its confirmations (0: in a mempool only) */
    /* for GZ_XQ_SPEND_HOST_COMMIT */
    uint8_t secret_held;   /* the member holds the revocation secret of its commitment number */
    uint8_t cosigned;      /* its txid equals a host commitment the member co-signed and has not revoked (its current
                            * one, or the previous one while the host's revocation is outstanding) */
    uint64_t member_value; /* the member's main output on the transaction (0: none) */
    uint8_t member_script; /* that output pays the member's receive-chain script */
    uint64_t fee;          /* its fee: the channel amount less its outputs */
    uint64_t want_value;   /* from the co-signed commitment of that number: max(B_m, 330), or 0 at B_m = 0 */
    uint64_t want_fee;     /* and its fee */
} gz_xq_spend_t;

typedef enum {
    GZ_XQ_END_OPEN = 0,    /* nothing ends the request (unconfirmed, or no answer): the trigger and the member's own
                            * exit stay open */
    GZ_XQ_END_ANSWERED,    /* the host answered: ended_how 9 forced_by_host, "closed at your request" */
    GZ_XQ_END_REVOKED,     /* a revoked host commitment: O-1's penalty answers it; no trigger */
    GZ_XQ_END_OWN,         /* its own commitment: U-1 goes on */
    GZ_XQ_END_PAYOUT,      /* a payout or the distribution: 6.4 */
    GZ_XQ_END_CLOSE,       /* a close or move: close.md */
    GZ_XQ_END_UNEXPLAINED, /* confirmed, but none of the above, or a host commitment whose outputs are not the
                            * co-signed ones: never an answer; the balance has left the factory; alert */
    GZ_XQ_END_REFUSED      /* unconfirmed and claims to be the host's answer but is not one the member co-signed, or
                            * pays it other amounts, another script or another fee: refused; nothing changes */
} gz_xq_end_t;

/* Classify s (CH-21) at height. A restored request (origin GZ_XQ_RESTORED)
 * counts as answered any confirmed host commitment it holds no secret for
 * (6.7's stated risk, restored_channel_at_risk: it cannot tell a commitment
 * revoked after its backup). Once a confirmed spend has ended it, q keeps
 * the first classification until gz_xq_reopen. */
gz_xq_end_t gz_xq_spent(gz_xq_t *q, const gz_xq_spend_t *s, uint32_t height);

/* The spend that ended the request is no longer in the chain (the chain view
 * reports the channel output unspent again, the spender back to no
 * confirmation, or another spender confirmed in its place: a
 * reorganisation): the request is open again with T_req and T_sent as
 * saved, it is resent, its offer can be raised, and the next confirmed
 * spend is classified afresh. The caller MUST call it whenever its chain
 * view says so, before it reports the new spend; the saved entries are
 * untouched. */
void gz_xq_reopen(gz_xq_t *q);

/* ---- unanswered ---- */

typedef struct {
    uint32_t tip;          /* T_dl */
    uint32_t end_height;   /* E */
    uint32_t n;            /* the transactions the member must still get confirmed to leave alone (its missing tree
                            * steps and its own commitment) */
    uint8_t inside;        /* the balance is still inside the factory: no confirmed spend of the channel output, no
                            * confirmed close or move */
    uint64_t balance;      /* B_m on its own commitment's to_local */
    uint64_t wait_value;   /* the payout that applies to the path's current state (payouts_held) */
} gz_xq_view_t;

typedef struct {
    uint8_t raised;        /* close_unanswered */
    uint8_t leave_now;     /* leaving now is offered */
    uint8_t wait;          /* waiting for E is offered (always, when raised) */
    uint8_t may_answer;    /* the host may still be answering (a send after t_sent + M_lag + M_safe) */
    uint32_t due;          /* close_answer_due */
    uint64_t leave_value;  /* leaving now: B_m, less the fees the person chooses */
    uint64_t wait_value;   /* waiting: the payout that applies */
} gz_xq_offer_t;

/* The trigger close_unanswered (exit.md 6.1, U-4) at v->tip. It is an
 * offer, never an action: nothing is published until the person chooses
 * (or a payment date needs the commitment, payment_on_chain: not this
 * trigger). 1 with *o filled; 0 if not raised (o->raised 0). */
int gz_xq_unanswered(const gz_xq_t *q, const gz_xq_consts_t *k, const gz_xq_view_t *v, gz_xq_offer_t *o);

/* ---- the two closing entries ---- */

/* The member's request as the payload of its channel_status closing
 * entries (journal.md 9.1; the reasons' codes are this core's until
 * CN-OP-1 fixes the record's encoding: D-s3next-1). Fields (TLV,
 * big-endian): 2 request_saved: reason 1 (u8), origin (u8), T_req (u32); 4
 * request_delivered, only once delivered: reason 2 (u8), T_sent (u32).
 * The length, or 0 if q holds no saved request or cap is short. */
#define GZ_XQ_REASON_SAVED 1u
#define GZ_XQ_REASON_DELIVERED 2u
#define GZ_XQ_RECORD_MAX 15u
size_t gz_xq_encode(const gz_xq_t *q, uint8_t *buf, size_t cap);
/* 1 with *q set (this run's fields zero), or 0 for a corrupt record: a
 * field missing, short, unknown or even and unknown, a wrong reason, an
 * origin not above, or request_delivered without request_saved. */
int gz_xq_decode(const uint8_t *bytes, size_t len, gz_xq_t *q);

#endif

/* The in-host drain: the "drained" state and the watch duty's end and
 * return (spec/exit.md 6.1, 6.4; docs/SLICE-3-PLAN.md S3-R6, piece S3-5;
 * docs/full-scope/01-early-leave.md 7, EL-1, EL-2). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * For one channel of the member's wallet:
 *   - "pay out everything" picks the largest amt_out, in msat, with
 *     amt_out + fee <= B_m, fee = fee_base_msat +
 *     floor(amt_out * fee_proportional_millionths / 10^6), from the frozen
 *     terms; a residue of at most 1 msat can remain (at most 10^6 ppm), and
 *     the commitments count whole satoshis rounded down, so it gives no
 *     main output;
 *   - DRAINED means: the member's main output is absent on both commitments
 *     of the current pair (B_m below 1 sat on each), no payment is on
 *     either, and no update is under way in either direction (proposed,
 *     signed but unrevoked, or failing back). A restored wallet (exit.md
 *     6.7) is never drained: its records may be stale;
 *   - once drained, no revoked host commitment can pay the member less than
 *     what it is owed (0), so the penalty watch has nothing to protect: the
 *     screen drops watch_by for that channel. The watcher keeps running for
 *     the payouts at E (published whatever the balance, 6.1), and the payout
 *     at E is shown as NOT OWED, with the amount that applies to the path's
 *     current state;
 *   - the penalty data is still written while drained: every revocation
 *     updates the penalty record and the towers' blobs (CH-19), retention is
 *     extended, and nothing is deleted. Once the balance rises again, a
 *     revoked state from the drained period (paying the member 0) becomes a
 *     theft the penalty must answer;
 *   - only an incoming payment can raise the balance again, and it ends the
 *     drained state the moment it is on either commitment. The watch duty and
 *     watch_by return no later than the batch that releases the payment's
 *     secret (CH-12): the wallet releases no secret, and signs no batch that
 *     credits the member, until the penalty watch is armed for the channel
 *     and watch_by is still ahead of the tip (a tower's retention that lapsed
 *     while drained is extended first);
 *   - a spend of the channel output ends a duty only by what spent it and
 *     how deep (fix round 1 of #399; the table below): a payout at E or a
 *     current commitment, buried, ends this core's duties (the penalty watch
 *     and the payouts at E; the exit engine still sweeps the member's own
 *     outputs of a current commitment); a revoked host commitment is a
 *     breach: the duty goes on over its outputs until each is resolved; any
 *     other spend escalates and keeps every duty;
 *   - no secret is released and no crediting batch signed on a channel whose
 *     output is spent in any way (revoked, current, payout or unexplained,
 *     buried or not), and gz_xd_credit says why;
 *   - a tower WORKS for the channel (covers it) only while it counts
 *     (watchtower.md 7.2), has acknowledged EVERY state blob of the channel
 *     (one per revoked host commitment, the first to the latest) with a
 *     retention not past the tip, and the earliest of those retentions, less
 *     144, is ahead of the tip (fix round 2 of #399, rev399c 3). The proof is
 *     the tower's signed `stored` acknowledgement of each blob (watchtower.md
 *     5), kept in the journal, with the retain_until it names (an `extend`
 *     is answered by a new `stored`); that the tower STILL holds them is
 *     only sampled (6: blob_count and a random `check`, both part of
 *     "counts"). A tower re-acknowledged on the latest blob only, after a
 *     lapse, may have dropped the drained-period blobs: it does not work
 *     until every one is re-stored byte for byte (2.1's resend rule, the
 *     journaled ciphertexts of 2.4). No acknowledged blob at all: not
 *     working (the safe side). With towers set up, the return needs one
 *     working tower of two (at least one that covers); a wallet with no
 *     tower relies on its own armed watch (CH-20 (a)'s cap applies
 *     elsewhere);
 *   - the date is capped as watchtower.md 2.5 says, apart from the cover:
 *     "The member's `watch_by` date (`exit.md` 10.2) MUST NOT be later than
 *     the earliest `retain_until`, less 144 blocks, among the state blobs
 *     its counting towers hold for a channel whose output is unspent". So
 *     every counting tower that still holds any of the channel's blobs caps
 *     it, working or not: one acknowledged late, or in its last 144 blocks
 *     (rev399c 2). A tower whose every blob is past retain_until holds none
 *     and gives no cap;
 *   - on a breach (or an unexplained spend) the date is also bounded by the
 *     spend's confirmation: confirmed at depth d, at tip - d + 1, its
 *     penalty's first rung is due by that height plus watch_interval
 *     (watchtower.md 2.2's send_by_delta, W - B - A - M), so watch_by is at
 *     most tip - d + 1 + interval, before the host's delay leaf (W after
 *     that confirmation) can be spent (rev399d 2). In the mempool (d = 0)
 *     the bound is tip + interval.
 *
 * THE SPENDS OF EACH WATCHED OUTPUT (channel.md 4.2, 4.3, 5.1, 10.3), and
 * what each does to the duty. "Buried" is at depth bury (B) or more; before
 * that a spend may be undone, so the output is still owed (WATCH).
 *
 *   the channel output (gz_xd_spend_t):
 *     unspent              the duty follows the drained state
 *     payout at E          buried: ends; else as unspent, no credit
 *     current host or own  buried: ends; else as unspent, no credit
 *       commitment
 *     revoked host         a breach: the duty goes on over the commitment's
 *       commitment         outputs (below), buried or not, until each is
 *                          resolved; no credit
 *     unexplained          escalates (tell the person); every duty stays
 *                          (the member never co-signs another spend, CN-4)
 *   on the revoked host commitment (gz_xd_out_t):
 *     to_local (target 0)  unspent: WATCH; our penalty (revoke leaf): DONE
 *                          when buried; the host's delay leaf after W:
 *                          LOSING until buried (still owed: our top rung can
 *                          replace it, or win after a reorg; the copies are
 *                          kept; escalates), LOST when buried (escalates;
 *                          nothing left to watch); else UNKNOWN
 *     to_remote (ours)     key path by the member's key only: unspent or our
 *                          sweep: DONE (no penalty is owed on it); else
 *                          UNKNOWN
 *     payment output       unspent: WATCH; our penalty (target 1) or our
 *       (target 1)         direct claim (the secret, or the timeout leaf):
 *                          DONE when buried; the host's HTLC transaction (the
 *                          cheater's second stage): CHILD, the duty goes on
 *                          over that transaction's output 0 (same pay_index)
 *                          until it is DONE or LOST; else UNKNOWN
 *     second-stage output  unspent: WATCH; our penalty (target 2): DONE when
 *       (target 2)         buried; the host's delay leaf after W: LOSING,
 *                          then LOST when buried (as to_local); else UNKNOWN
 *     anchors              the host's P2A and the HTLC transactions' anchors
 *                          carry none of the member's money: not watched
 *                          (DONE whatever spends them)
 *   UNKNOWN escalates and keeps the duty (fail closed). The breach is
 *   resolved only when the to_local and every payment output of the revoked
 *   state (n_pay of them, from its penalty record) are listed, and every
 *   listed output is DONE or LOST (any LOST escalates). An output not in
 *   the chain view is MISSING, never SPENT: it holds the duty (counted in
 *   owed and in missing) and shortens nothing for the outputs that are
 *   listed (rev399c 4). Every depth is read afresh at each call, so a
 *   reorg below B brings the duty back.
 *
 * The state is derived at every call from the channel's records and the
 * tip; nothing of it is saved, so a restart derives it again (no save
 * point). The member program's wiring is docs/SLICE-3-PLAN.md 7.3 (S3-4).
 *
 * Pure core: strict C11, no allocation, no I/O, no writable data. */
#ifndef GZ_EXIT_DRAIN_H
#define GZ_EXIT_DRAIN_H

#include <stddef.h>
#include <stdint.h>

#define GZ_XD_MAX_PPM 1000000u     /* the bound under which "at most 1 msat" holds (S3-R6) */

typedef enum {
    GZ_XD_OK = 0,
    GZ_XD_ARGUMENT,                /* NULL, or a proportional fee above GZ_XD_MAX_PPM */
    GZ_XD_NOTHING                  /* B_m does not cover the base fee: nothing can be paid out */
} gz_xd_err_t;

/* "Pay out everything": the largest amt_out (msat) with amt_out + fee <=
 * balance_msat; *fee_msat its fee and *residue_msat what is left (at most 1
 * msat). GZ_XD_NOTHING with every output 0 and nothing paid when the
 * balance does not exceed the base fee. */
gz_xd_err_t gz_xd_drain_amount(uint64_t balance_msat, uint64_t fee_base_msat, uint32_t fee_ppm,
                               uint64_t *amt_out, uint64_t *fee_msat, uint64_t *residue_msat);

/* The channel as the member's own records hold it now. */
typedef struct {
    uint64_t own_msat;             /* B_m on the member's current commitment */
    uint64_t host_msat;            /* B_m on the host's current commitment (the one the member last co-signed) */
    uint32_t own_htlcs;            /* payments on the member's current commitment, either direction, trimmed or not
                                    * (a trimmed payment has no output but is still in the state) */
    uint32_t host_htlcs;           /* payments on the host's current commitment, trimmed or not */
    uint8_t pending;               /* an update under way: proposed, or signed and not yet revoked, either side */
    uint8_t restored;              /* the channel comes from a restore (exit.md 6.7) */
    uint8_t closing;               /* the member's close request is saved for it (exit_request.h: the channel signs
                                    * nothing more); only gz_xd_credit reads it */
} gz_xd_chan_t;

/* 1 when ch is drained (above), else 0 (NULL included). */
int gz_xd_drained(const gz_xd_chan_t *ch);

/* What spent the channel output (the table above). */
typedef enum {
    GZ_XD_SPEND_NONE = 0,          /* unspent */
    GZ_XD_SPEND_PAYOUT,            /* a payout at E that spends the channel output (the channel payout) */
    GZ_XD_SPEND_CURRENT,           /* the host's current commitment or the member's own latest */
    GZ_XD_SPEND_REVOKED,           /* a revoked host commitment: a breach */
    GZ_XD_SPEND_UNEXPLAINED,       /* anything else */
    GZ_XD_SPEND_CLOSED             /* the channel output can no longer exist: a close or a move of the factory, the
                                    * distribution transaction or a tree payout above the channel output is in
                                    * the chain (depth: that transaction's). As PAYOUT: every duty of this core
                                    * ends once it is buried to B, none before, and no credit at any depth. Never
                                    * reported as UNEXPLAINED nor as unspent (audit fab-s3, #399 L1) */
} gz_xd_spend_kind_t;

typedef struct {
    uint8_t kind;                  /* gz_xd_spend_kind_t */
    uint32_t depth;                /* its confirmations (0 in the mempool) */
} gz_xd_spend_t;

/* An output of the revoked host commitment, or of a host HTLC transaction
 * of it, as the member's chain view classifies it. */
typedef enum {
    GZ_XD_ROLE_TO_LOCAL = 0,       /* the host's main output (target 0) */
    GZ_XD_ROLE_TO_REMOTE,          /* the member's main output */
    GZ_XD_ROLE_PAYMENT,            /* a payment output (target 1) */
    GZ_XD_ROLE_SECOND_STAGE,       /* output 0 of a host HTLC transaction (target 2) */
    GZ_XD_ROLE_ANCHOR              /* the host's P2A or an HTLC transaction's anchor */
} gz_xd_role_t;

typedef enum {
    GZ_XD_BY_NONE = 0,             /* unspent */
    GZ_XD_BY_OUR_PENALTY,          /* one of the member's penalty rungs (10.3) */
    GZ_XD_BY_OUR_CLAIM,            /* the member's own spend: its direct payment claim, or its sweep of to_remote */
    GZ_XD_BY_HOST_HTLC,            /* the host's HTLC transaction (the second stage) */
    GZ_XD_BY_HOST_DELAY,           /* the host's delay leaf, after W */
    GZ_XD_BY_UNKNOWN               /* anything else */
} gz_xd_by_t;

typedef struct {
    uint8_t role;                  /* gz_xd_role_t */
    uint8_t by;                    /* gz_xd_by_t */
    uint32_t depth;                /* the spend's confirmations */
    uint32_t pay_index;            /* a payment output and its second-stage output share it */
} gz_xd_out_t;

/* What becomes of the duty on one output. */
typedef enum {
    GZ_XD_FATE_WATCH = 0,          /* still owed: watch it */
    GZ_XD_FATE_CHILD,              /* owed on its child: the second-stage output of the same pay_index */
    GZ_XD_FATE_DONE,               /* the member's, buried; or nothing of the member's to protect */
    GZ_XD_FATE_LOST,               /* the host took it: escalate; nothing left to watch on it */
    GZ_XD_FATE_UNKNOWN,            /* not explained: escalate and keep the duty */
    GZ_XD_FATE_LOSING              /* the host's delay-leaf spend, not yet buried: still owed (our top rung may replace
                                    * it, or win after a reorg), escalate, keep the copies */
} gz_xd_fate_t;

/* The table above, for one output; bury is B (above 0). */
gz_xd_fate_t gz_xd_fate(const gz_xd_out_t *o, uint32_t bury);

#define GZ_XD_TOWER_MARGIN 144u    /* watchtower.md 2.5: watch_by at most retain_until less 144 */
#define GZ_XD_MAX_TOWERS 8u
#define GZ_XD_MAX_OUTS 64u         /* 2 main outputs, 2 anchors, up to 30 payments and their second stages */
#define GZ_XD_MAX_PAY 30u          /* payment outputs of one revoked state */

/* One tower the member ever gave this channel's blobs to, counting or not
 * (a tower that stopped counting is listed, never left out: rev399c 6). */
typedef struct {
    uint8_t counts;                /* gz_twm_counts: live, not the host's (watchtower.md 7.2) */
    uint32_t blobs;                /* the channel's state blobs the member built for it: one per revoked host
                                    * commitment, the first to the latest */
    uint32_t acked;                /* of them, those with the tower's verified `stored` acknowledgement (5) whose
                                    * retain_until is not past the tip; at most blobs */
    uint32_t retain_until;         /* the earliest retain_until among those acknowledged blobs (0 when none) */
} gz_xd_tower_t;

/* What the watch engine and the screen need besides. */
typedef struct {
    uint32_t tip;                  /* the wallet runs now, at this tip */
    uint32_t interval;             /* watch_interval = W - B - A - M (exit.md 4.4), above 0 */
    uint32_t bury;                 /* B, the burial depth (exit.md 4.3), above 0 */
    const gz_xd_tower_t *towers;   /* every tower given this channel's blobs, counting or not (none: n_towers 0) */
    size_t n_towers;               /* at most GZ_XD_MAX_TOWERS */
    gz_xd_spend_t spend;           /* what spent the channel output */
    const gz_xd_out_t *outs;       /* on a breach: the revoked commitment's outputs and their second stages */
    size_t n_outs;                 /* at most GZ_XD_MAX_OUTS */
    uint32_t n_pay;                /* on a breach: the revoked state's payment outputs, its penalty record's target-1
                                    * ladders (watchtower.md 2.2); every pay_index listed is below it; at most
                                    * GZ_XD_MAX_PAY */
    uint64_t payout_at_e;          /* the payout that applies to the path's current state (payouts_held) */
} gz_xd_in_t;

typedef struct {
    uint8_t drained;               /* gz_xd_drained */
    uint8_t penalty_duty;          /* the penalty watch protects something: the wallet or a watcher MUST run by
                                    * watch_by */
    uint32_t watch_by;             /* min(tip + interval, the counting towers' earliest held retain_until less 144,
                                    * on a breach tip - depth + 1 + interval); never 0 with a duty (a date already
                                    * past is 1 at least); 0 when no duty ("none") */
    uint8_t payout_watch;          /* the watcher keeps running for the payouts at E (output unspent) */
    uint8_t keep_copies;           /* the penalty record, the towers' blobs and their retention are still written and
                                    * extended at every revocation, and nothing is deleted: 1 while the output is
                                    * unspent, drained or not */
    uint8_t not_owed;              /* the payout at E is shown as not owed */
    uint64_t payout_at_e;          /* its amount, the one that applies now */
    uint8_t breach;                /* a revoked host commitment spent the channel output and is not resolved */
    uint8_t escalate;              /* tell the person: an output the host took (LOST) or a spend not explained */
    uint8_t closed;                /* the channel output is spent, in any way, buried or not: no credit */
    uint32_t owed;                 /* on a breach: the outputs that still hold the duty */
    uint32_t missing;              /* of them, those not in the chain view (the to_local, a payment output, or the
                                    * second stage of one the host's HTLC transaction spent): find them */
    uint32_t towers_covering;      /* working towers: counting, every blob acknowledged and held, the earliest
                                    * retention less 144 ahead of the tip */
} gz_xd_duty_t;

/* The duty of the channel at in->tip. GZ_XD_ARGUMENT for a NULL, a zero
 * interval or bury, an unknown spend kind, role or spender, a towers or outs
 * pointer NULL with a count, a count above its bound, a tower with more
 * blobs acknowledged than built, or a payment or second-stage output whose
 * pay_index is not below n_pay (d is then zeroed,
 * which shows no drained state and no date: the caller keeps the last duty
 * it had). */
gz_xd_err_t gz_xd_duty(const gz_xd_chan_t *ch, const gz_xd_in_t *in, gz_xd_duty_t *d);

/* The return: why the wallet may or may not credit. */
typedef enum {
    GZ_XD_CREDIT_YES = 0,
    GZ_XD_CREDIT_ARGUMENT,         /* gz_xd_duty refused its input */
    GZ_XD_CREDIT_BREACH,           /* closed by a revoked host commitment: never, and the penalty path is owed */
    GZ_XD_CREDIT_UNEXPLAINED,      /* the channel output spent by something not explained: escalate */
    GZ_XD_CREDIT_CLOSED,           /* spent by a payout or a current commitment (buried or not) */
    GZ_XD_CREDIT_NO_DUTY,          /* the channel looks drained: there is no payment on it to credit */
    GZ_XD_CREDIT_UNARMED,          /* the penalty watch is not armed for this channel */
    GZ_XD_CREDIT_NO_TOWER,         /* towers are set up and none works (lapsed, a blob unacknowledged, or not counting) */
    GZ_XD_CREDIT_UNCOVERED,        /* watch_by is not ahead of the tip */
    GZ_XD_CREDIT_RESTORED,         /* the channel comes from a restore: it signs and releases nothing (CN-9, 6.7) */
    GZ_XD_CREDIT_CLOSING           /* the member's close request is saved: the channel signs nothing more */
} gz_xd_credit_t;

/* May the wallet release an incoming payment's secret, or sign a batch that
 * credits the member, on this channel? ch is the channel with that payment
 * on it (so not drained); armed is 1 only when the penalty file is durably
 * saved with this channel's latest revocation and the wallet's watcher holds
 * it and watches the channel output (an intent in memory is not armed).
 * GZ_XD_CREDIT_YES only when the channel output is unspent, the duty is back
 * (penalty_duty), armed, with towers set up at least one covers, and
 * watch_by is above the tip; else the first reason in the enum's order: arm
 * the watch or extend the towers' retention, then ask again. The payment
 * waits or fails back; nothing is lost by waiting. A closed channel is never
 * credited. */
gz_xd_credit_t gz_xd_credit(const gz_xd_chan_t *ch, const gz_xd_in_t *in, int armed);

/* 1 when gz_xd_credit gives GZ_XD_CREDIT_YES, else 0. */
int gz_xd_may_credit(const gz_xd_chan_t *ch, const gz_xd_in_t *in, int armed);

#endif

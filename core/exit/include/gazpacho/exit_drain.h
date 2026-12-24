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
 *   - a breach found (a revoked host commitment on chain) keeps the duty
 *     until the penalty is buried, drained or not; a channel output spent by
 *     a payout or a current commitment ends every duty (4.4).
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
    uint32_t own_htlcs;            /* payments on the member's current commitment, either direction */
    uint32_t host_htlcs;           /* payments on the host's current commitment */
    uint8_t pending;               /* an update under way: proposed, or signed and not yet revoked, either side */
    uint8_t restored;              /* the channel comes from a restore (exit.md 6.7) */
} gz_xd_chan_t;

/* 1 when ch is drained (above), else 0 (NULL included). */
int gz_xd_drained(const gz_xd_chan_t *ch);

/* What the watch engine and the screen need besides. */
typedef struct {
    uint32_t tip;                  /* the wallet runs now, at this tip */
    uint32_t interval;             /* watch_interval = W - B - A - M (exit.md 4.4), above 0 */
    uint32_t tower_cap;            /* watchtower.md 2.5's cap (gz_twm_watch_by of the counting towers' state blobs:
                                    * earliest retain_until less 144), 0 when no tower counts */
    uint8_t output_spent;          /* the channel output is spent by a payout or a current commitment */
    uint8_t breach;                /* a revoked host commitment found on chain, its penalty not yet buried */
    uint64_t payout_at_e;          /* the payout that applies to the path's current state (payouts_held) */
} gz_xd_in_t;

typedef struct {
    uint8_t drained;               /* gz_xd_drained */
    uint8_t penalty_duty;          /* the penalty watch protects something: the wallet or a watcher MUST run by
                                    * watch_by */
    uint32_t watch_by;             /* min(tip + interval, tower_cap when one counts); 0 when no duty ("none") */
    uint8_t payout_watch;          /* the watcher keeps running for the payouts at E (output unspent) */
    uint8_t keep_copies;           /* the penalty record, the towers' blobs and their retention are still written and
                                    * extended at every revocation, and nothing is deleted: 1 while the output is
                                    * unspent, drained or not */
    uint8_t not_owed;              /* the payout at E is shown as not owed */
    uint64_t payout_at_e;          /* its amount, the one that applies now */
} gz_xd_duty_t;

/* The duty of the channel at in->tip. GZ_XD_ARGUMENT for a NULL or a zero
 * interval (d is then zeroed, which shows no drained state and no date: the
 * caller keeps the last duty it had). */
gz_xd_err_t gz_xd_duty(const gz_xd_chan_t *ch, const gz_xd_in_t *in, gz_xd_duty_t *d);

/* The return. May the wallet release an incoming payment's secret, or sign
 * a batch that credits the member, on this channel? ch is the channel with
 * that payment on it (so not drained), armed is 1 when the wallet's penalty
 * watch holds this channel's penalty file and watches its output. 1 only
 * when the duty is back (penalty_duty), armed, and watch_by is above the
 * tip; else 0: arm the watch (extend a lapsed tower retention), then ask
 * again. The payment waits or fails back; nothing is lost by waiting. */
int gz_xd_may_credit(const gz_xd_chan_t *ch, const gz_xd_in_t *in, int armed);

#endif

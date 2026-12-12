/* SPDX-License-Identifier: MIT */
/* The absolute fee cap on automatic spends (register row 239, owner
 * 2026-12-08; plan B0-10; spec/local-api.md 19.2). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * Every spend the app makes by itself (a penalty, a payment claim, an exit
 * step, a payout, a fee bump, a host sweep) is judged here before it is saved
 * or sent, with
 *   fee            what the spend pays the miners, in sat (for a package, the
 *                  whole package);
 *   cap            the absolute cap in sat (gz_fc_cap: the person's setting,
 *                  or GZ_FC_DEFAULT_SAT);
 *   deadline_bound 1 when another party can take funds if the spend misses a
 *                  date or a race (a penalty before the revoked output's
 *                  delay, a claim before go_on_chain_by(h), a dated exit step,
 *                  a payout or its bump against a competing spend);
 *   at_risk        what that other party would take, in sat, paid out of
 *                  the spend's own input (never another wallet coin).
 *
 * The rule (FC-1 to FC-3):
 *   FC-1  fee <= cap: sent (GZ_FC_WITHIN).
 *   FC-2  fee > cap, deadline-bound, and fee < at_risk: sent all the same
 *         (GZ_FC_RESCUE), because refusing would lose more than the fee. The
 *         entry says it was over the cap and why.
 *   FC-3  otherwise: refused; nothing is saved or sent as made, and the
 *         person is asked (GZ_FC_ASK; the activity entry spend_asked).
 * A fee from another wallet coin (a claim's fee child) is never "out of the
 * spend's own input": its caller passes deadline_bound 0, so above the cap
 * it asks (local-api.md 4.10's fee-spike variant of R-B0-5).
 *
 * FC-0 (revfcb M-1). A transaction whose fee was fixed at signing (a tree
 * step, a design-2 payout, each with its pre-signed anchor-only child) is
 * never refused: refusing it saves no fee, since whoever sends it pays the
 * same, and can lose everything it secures. gz_fc_judge_fixed records it
 * WITHIN or RESCUE, never ASK; its at_risk is the input it spends.
 *
 * A fee bump (gz_fc_judge_bump) is judged by its package: the parent's fixed
 * fee plus the child's bid against the cap (FC-1); over the cap, only the bid
 * is a choice, so it goes while the bid is below the gain it races for
 * (FC-2), else it is asked (FC-3). */
#ifndef GAZPACHO_FEECAP_H
#define GAZPACHO_FEECAP_H

#include <stdint.h>

/* The default absolute cap, sat (D-feecap-1, [OPTIONS]; the owner sets the
 * figure). UNPROTECTED_MAX's ceiling (exit.md 4.6: at most 10,000 sat), and
 * far above what any spend the app makes costs at the default 0.1 sat/vB. */
#define GZ_FC_DEFAULT_SAT 10000u

#define GZ_FC_WITHIN 0   /* FC-1: at or under the cap */
#define GZ_FC_RESCUE 1   /* FC-2: over the cap, sent to save more than the fee */
#define GZ_FC_ASK    2   /* FC-3: refused, the person asked */

/* The cap in force: the setting, or the default when none is set (0). */
static inline uint64_t gz_fc_cap(uint64_t setting)
{
    return setting ? setting : GZ_FC_DEFAULT_SAT;                     /* RULE-FEECAP:DEFAULT */
}

static inline int gz_fc_judge(uint64_t fee, uint64_t cap, int deadline_bound, uint64_t at_risk)
{
    if (fee <= cap) return GZ_FC_WITHIN;                              /* RULE-FEECAP:FC1_WITHIN */
    if (deadline_bound && fee < at_risk) return GZ_FC_RESCUE;         /* RULE-FEECAP:FC2_RESCUE */
    return GZ_FC_ASK;                                                 /* RULE-FEECAP:FC3_ASK */
}

/* A penalty (channel.md 10.3): deadline-bound (the revoked output's delay), its
 * fee out of the very output it takes back; over the cap it goes while the fee
 * is below that output's value (FC-2), which a penalty paying anything is. */
static inline int gz_fc_judge_penalty(uint64_t fee, uint64_t in_value, uint64_t cap)
{
    return gz_fc_judge(fee, cap, 1, in_value);                        /* RULE-FEECAP:PENALTY */
}

/* FC-0: a fee fixed at signing, sent whatever the cap says (recorded over it). */
static inline int gz_fc_judge_fixed(uint64_t fee, uint64_t cap)
{
    return fee <= cap ? GZ_FC_WITHIN : GZ_FC_RESCUE;                  /* RULE-FEECAP:FC0_FIXED */
}

/* The whole package's fee of a bump: the parent's fixed fee plus the bid (saturating). */
static inline uint64_t gz_fc_package(uint64_t parent_fee, uint64_t bid)
{
    return bid > UINT64_MAX - parent_fee ? UINT64_MAX : parent_fee + bid;
}

/* A fee bump: the package against the cap, the bid alone against the gain. */
static inline int gz_fc_judge_bump(uint64_t parent_fee, uint64_t bid, uint64_t cap, uint64_t gain)
{
    if (gz_fc_package(parent_fee, bid) <= cap) return GZ_FC_WITHIN;   /* RULE-FEECAP:BUMP_WITHIN */
    if (bid < gain) return GZ_FC_RESCUE;                              /* RULE-FEECAP:BUMP_RESCUE */
    return GZ_FC_ASK;                                                 /* RULE-FEECAP:BUMP_ASK */
}

#endif

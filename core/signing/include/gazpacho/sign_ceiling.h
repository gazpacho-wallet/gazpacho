/* Slice 2b's one build constant (docs/design-2026-12/SIGNING-64.md 7.2):
 * N, the most members one signing round holds. Every ceiling of the signing
 * engine and of the round messages is written in N (gazpacho/signing.h,
 * gazpacho/round_msg.h), so that nothing drifts and a release build can set a
 * smaller N (SIGNING-64.md 7.9, a later piece of Slice 2b, adds that option
 * for every target at once). Until then N is fixed here: a value given to one
 * target only would give two targets two layouts of the same structures. */
#ifndef GAZPACHO_SIGN_CEILING_H
#define GAZPACHO_SIGN_CEILING_H

#define GZ_SIGN_MAX_MEMBERS 64

/* The participants of one round: the host and N members (P = N + 1). One
 * constant, also the most signers of one item. */
#define GZ_SIGN_CEIL_PARTICIPANTS (GZ_SIGN_MAX_MEMBERS + 1)

#endif

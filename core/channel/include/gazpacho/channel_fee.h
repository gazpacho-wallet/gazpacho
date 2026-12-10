/* The fee source for the member's on-chain children (spec/exit.md 5.1,
 * 7.6 P-1; register row 186; docs/SLICE-2-PLAN.md SL2-D3c, decision
 * S2-D15). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 * The member's wallet pays for the children it wants confirmed:
 *   1. first through each anchor-only child, pre-signed at every update: no
 *      coin and no key, so a locked watcher can send it;
 *   2. then from wallet coins, across all its factories, in row 186's
 *      order: penalty, then payment claim, then payout, then exit step
 *      (rule 32). One coin per concurrent child (rule 33): a coin in one
 *      unconfirmed child is never offered to another, since TRUC lets each
 *      parent have one child and a coin spent twice makes one child
 *      invalid;
 *   3. a member with no coin, or none that can fund a claim, keeps P-1's
 *      cap: the caller counts its
 *      released-but-unremoved payments toward UNPROTECTED_MAX (channel.md
 *      7.3 L6, L7 (a)); a child no coin can fund goes at the anchor-only
 *      rate.
 *
 * Within one kind, children keep the caller's order (it lists the earliest
 * deadline first). A coin goes to the first child in that order that it
 * can fund in full; the smallest coin that does is chosen, so larger coins
 * stay for larger shortfalls.
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_CHANNEL_FEE_H
#define GAZPACHO_CHANNEL_FEE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZ_CHFS_PENALTY = 0,   /* the unlocked member's own-output bump of a penalty (5.4, P1) */
    GZ_CHFS_CLAIM = 1,     /* a payment claim: HTLC-success or the direct claim */
    GZ_CHFS_PAYOUT = 2,
    GZ_CHFS_EXIT = 3,      /* an exit step: a tree transaction or the member's own commitment */
    GZ_CHFS_KINDS = 4
} gz_chfs_kind_t;

typedef struct {
    uint8_t kind;          /* gz_chfs_kind_t */
    uint64_t need;         /* the fee the child must pay at the target rate, without a coin */
    uint64_t anchor_fee;   /* what the pre-signed anchor-only child pays */
} gz_chfs_child_t;

typedef struct {
    uint64_t value;
    uint8_t in_use;        /* already in an unconfirmed child: never offered (rule 33) */
} gz_chfs_coin_t;

typedef enum {
    GZ_CHFS_SRC_ANCHOR = 0,   /* the anchor-only child pays enough */
    GZ_CHFS_SRC_COIN = 1,     /* coin[coin] is added */
    GZ_CHFS_SRC_CAPPED = 2    /* no coin can: the anchor-only rate, under P-1's cap */
} gz_chfs_src_t;

typedef struct {
    uint8_t src;           /* gz_chfs_src_t */
    uint32_t coin;         /* the coin's index when src is COIN */
} gz_chfs_pick_t;

#define GZ_CHFS_MAX 64u

/* Assigns a source to each of child[0 .. n). add_fee is what adding one
 * coin costs at the target rate (its input and the change output); a coin
 * funds a child when value >= need - anchor_fee + add_fee. Marks each coin
 * it assigns in_use. *coinless: 1 when the wallet holds no coin free at
 * the start, or when any payment claim is left CAPPED (no free coin could
 * fund it), so the caller keeps P-1's cap. Returns 0, or -1 on bad
 * arguments (n or n_coin above GZ_CHFS_MAX, a kind out of range, NULL
 * pointers with a count). */
int gz_chfs_assign(const gz_chfs_child_t *child, uint32_t n, gz_chfs_coin_t *coin, uint32_t n_coin, uint64_t add_fee,
                   gz_chfs_pick_t *pick, int *coinless);

#ifdef __cplusplus
}
#endif

#endif

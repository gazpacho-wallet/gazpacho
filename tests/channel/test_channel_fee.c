/* The fee source for the member's on-chain children
 * (gazpacho/channel_fee.h; docs/SLICE-2-PLAN.md SL2-D3c). Built on
 * tentative owner decisions (2026-12-07).
 *
 * At a target of 10 sat/vB, adding a coin (its input and the change
 * output) costs 1,100 sat.
 *
 *   FS-1  Two concurrent children, one 5,000-sat coin. A payment claim
 *         (listed first: its deadline is earlier) is 1,300 short after its
 *         240-sat anchor-only child; the unlocked member's bump of a penalty
 *         is 2,000 short. The penalty gets the coin: 3,100 in fees, 1,900
 *         back to the member as change; the claim stays at the anchor-only
 *         rate under P-1's cap.
 *   FS-2  One coin per concurrent child: a 10,000-sat coin that could pay
 *         for both claims funds only the first; a coin already in an
 *         unconfirmed child is never offered.
 *   FS-3  The anchor-only child first: a child it pays for takes no coin,
 *         and the coin stays free for the next. A wallet with no free coin
 *         reports coinless (P-1's cap kept).
 *   FS-4  The smallest coin that funds the child in full; a coin too small
 *         is never used (it would leave the child short); bad arguments.
 *
 * Built again with rule 32 (FEE_ORDER) off: the claim takes the coin and the
 * penalty bump gets nothing; and with rule 33 (ONE_COIN) off: one coin is
 * put in two children, so one of them is invalid. */
#include "gazpacho/channel_fee.h"
#include "gazpacho/channel_rules.h"
#include "../check.h"

#include <stdio.h>
#include <string.h>

#define ADD 1100u

static void fs1_order(void)
{
    gz_chfs_child_t ch[2] = {{GZ_CHFS_CLAIM, 1540, 240}, {GZ_CHFS_PENALTY, 2000, 0}};
    gz_chfs_coin_t coin[1] = {{5000, 0}};
    gz_chfs_pick_t pk[2];
    int coinless = -1;
    CHECK(gz_chfs_assign(ch, 2, coin, 1, ADD, pk, &coinless) == 0);
    /* rev2nd203 M-3: the claim left at the anchor rate keeps P-1's cap
     * (coinless 1); with either rule off every claim got the coin (0) */
    CHECK(coinless == (GZ_CH_RULE_OFF == 32 || GZ_CH_RULE_OFF == 33 ? 0 : 1));
#if GZ_CH_RULE_OFF != 32
    CHECK(pk[1].src == GZ_CHFS_SRC_COIN && pk[1].coin == 0);
#if GZ_CH_RULE_OFF == 33
    CHECK(pk[0].src == GZ_CHFS_SRC_COIN && pk[0].coin == 0);   /* the same coin twice: one child invalid */
#else
    CHECK(pk[0].src == GZ_CHFS_SRC_CAPPED);
#endif
    /* the member's sats: the coin pays 2,000 + 1,100 and 1,900 comes back */
    CHECK(coin[0].value - (ch[1].need - ch[1].anchor_fee + ADD) == 1900 && coin[0].in_use == 1);
    printf("FS-1: the penalty bump funded first: 3,100 in fees, 1,900 change; the claim at the anchor rate\n");
#else
    CHECK(pk[0].src == GZ_CHFS_SRC_COIN && pk[1].src == GZ_CHFS_SRC_CAPPED);
    printf("rule 32 off: the claim took the coin; the penalty bump, 2,000 short, gets nothing\n");
#endif
}

static void fs2_one_coin(void)
{
    gz_chfs_child_t ch[2] = {{GZ_CHFS_CLAIM, 1540, 240}, {GZ_CHFS_CLAIM, 1540, 240}};
    gz_chfs_coin_t coin[2] = {{10000, 0}, {50000, 1}};
    gz_chfs_pick_t pk[2];
    int coinless = -1;
    CHECK(gz_chfs_assign(ch, 2, coin, 2, ADD, pk, &coinless) == 0);
    /* M-3: the second claim, left capped, keeps P-1's cap */
    CHECK(coinless == (GZ_CH_RULE_OFF == 33 ? 0 : 1));
    CHECK(pk[0].src == GZ_CHFS_SRC_COIN && pk[0].coin == 0);
#if GZ_CH_RULE_OFF != 33
    CHECK(pk[1].src == GZ_CHFS_SRC_CAPPED);
    /* nothing is left free: the next call is coinless */
    CHECK(gz_chfs_assign(ch, 1, coin, 2, ADD, pk, &coinless) == 0 && coinless == 1 && pk[0].src == GZ_CHFS_SRC_CAPPED);
    printf("FS-2: one coin per child: 10,000 funds the first claim only; the coin in use is not offered\n");
#else
    CHECK(pk[1].src == GZ_CHFS_SRC_COIN && (pk[1].coin == 0 || pk[1].coin == 1));
    printf("rule 33 off: coin %u is put in a second child while already spent: one child is invalid\n",
           (unsigned)pk[1].coin);
#endif
}

#if GZ_CH_RULE_OFF == 0
static void fs3_anchor_first(void)
{
    gz_chfs_child_t ch[3] = {{GZ_CHFS_EXIT, 240, 240}, {GZ_CHFS_CLAIM, 200, 240}, {GZ_CHFS_PAYOUT, 1000, 240}};
    gz_chfs_coin_t coin[1] = {{4000, 0}};
    gz_chfs_pick_t pk[3];
    int coinless = -1;
    CHECK(gz_chfs_assign(ch, 3, coin, 1, ADD, pk, &coinless) == 0 && coinless == 0);
    CHECK(pk[0].src == GZ_CHFS_SRC_ANCHOR && pk[1].src == GZ_CHFS_SRC_ANCHOR);
    CHECK(pk[2].src == GZ_CHFS_SRC_COIN && pk[2].coin == 0);
    CHECK(coin[0].value - (1000 - 240 + ADD) == 2140);
    /* no coin at all: coinless, the shortfall stays capped */
    CHECK(gz_chfs_assign(ch, 3, NULL, 0, ADD, pk, &coinless) == 0 && coinless == 1);
    CHECK(pk[0].src == GZ_CHFS_SRC_ANCHOR && pk[2].src == GZ_CHFS_SRC_CAPPED);
    printf("FS-3: anchor-only children first; the payout pays 1,860, 2,140 back; coinless keeps the cap\n");
}

static void fs4_fit_and_args(void)
{
    gz_chfs_child_t ch[2] = {{GZ_CHFS_EXIT, 3000, 240}, {GZ_CHFS_PAYOUT, 1300, 240}};
    gz_chfs_coin_t coin[3] = {{3859, 0}, {9000, 0}, {3860, 0}};
    gz_chfs_pick_t pk[2];
    int coinless = -1;
    /* the payout (2,160 with the coin) takes 3,859, the smallest; the exit
     * step needs 3,860: exactly coin 2, the 9,000 stays */
    CHECK(gz_chfs_assign(ch, 2, coin, 3, ADD, pk, &coinless) == 0);
    CHECK(pk[1].src == GZ_CHFS_SRC_COIN && pk[1].coin == 0);
    CHECK(pk[0].src == GZ_CHFS_SRC_COIN && pk[0].coin == 2);
    CHECK(coin[1].in_use == 0);
    /* a coin 1 sat short is never used */
    {
        gz_chfs_coin_t small[1] = {{3859, 0}};
        CHECK(gz_chfs_assign(ch, 1, small, 1, ADD, pk, &coinless) == 0 && pk[0].src == GZ_CHFS_SRC_CAPPED &&
              small[0].in_use == 0);
    }
    /* an add_fee that overflows: nothing funded */
    {
        gz_chfs_coin_t big[1] = {{UINT64_MAX, 0}};
        CHECK(gz_chfs_assign(ch, 1, big, 1, UINT64_MAX, pk, &coinless) == 0 && pk[0].src == GZ_CHFS_SRC_CAPPED);
    }
    ch[0].kind = GZ_CHFS_KINDS;
    CHECK(gz_chfs_assign(ch, 2, coin, 3, ADD, pk, &coinless) == -1);
    ch[0].kind = GZ_CHFS_EXIT;
    CHECK(gz_chfs_assign(ch, GZ_CHFS_MAX + 1, coin, 3, ADD, pk, &coinless) == -1);
    CHECK(gz_chfs_assign(ch, 2, coin, 3, ADD, pk, NULL) == -1);
    CHECK(gz_chfs_assign(ch, 2, NULL, 3, ADD, pk, &coinless) == -1);
    CHECK(gz_chfs_assign(NULL, 0, NULL, 0, ADD, NULL, &coinless) == 0 && coinless == 1);
    printf("FS-4: the smallest coin that funds in full; a short coin unused; bad arguments refused\n");
}
#endif

/* rev2nd203 M-2: a wallet whose only free coin cannot fund any claim is,
 * for P-1 and CH-25 (iv) (c), a coinless member: its claim stays at the
 * anchor-only rate, so its released payments must count toward
 * UNPROTECTED_MAX. A 600-sat coin against a claim 1,300 short (plus 1,100
 * to add the coin) funds nothing, yet coinless comes back 0: the caller
 * drops P-1's cap. */
#if GZ_CH_RULE_OFF == 0
static void fs5_dust_coin_is_coinless(void)
{
    gz_chfs_child_t ch[1] = {{GZ_CHFS_CLAIM, 1540, 240}};
    gz_chfs_coin_t coin[1] = {{600, 0}};
    gz_chfs_pick_t pk[1];
    int coinless = -1;
    CHECK(gz_chfs_assign(ch, 1, coin, 1, ADD, pk, &coinless) == 0);
    CHECK(pk[0].src == GZ_CHFS_SRC_CAPPED && coin[0].in_use == 0);   /* nothing funded the claim */
    CHECK(coinless == 1);   /* was 0: P-1's cap lifted for a claim no coin can pay */
}
#endif

int main(void)
{
    fs1_order();
    fs2_one_coin();
#if GZ_CH_RULE_OFF == 0
    fs3_anchor_first();
    fs4_fit_and_args();
    fs5_dust_coin_is_coinless();
#endif
    return check_done();
}

/* The fee source for the member's on-chain children (see
 * gazpacho/channel_fee.h). */
#include "gazpacho/channel_fee.h"
#include "gazpacho/channel_rules.h"

int gz_chfs_assign(const gz_chfs_child_t *child, uint32_t n, gz_chfs_coin_t *coin, uint32_t n_coin, uint64_t add_fee,
                   gz_chfs_pick_t *pick, int *coinless)
{
    uint32_t i, j, k, free_coins = 0;
    if (n > GZ_CHFS_MAX || n_coin > GZ_CHFS_MAX || !coinless || (n && (!child || !pick)) || (n_coin && !coin))
        return -1;
    for (i = 0; i < n; i++)
        if (child[i].kind >= GZ_CHFS_KINDS) return -1;
    for (j = 0; j < n_coin; j++)
        if (!coin[j].in_use) free_coins++;
    *coinless = free_coins == 0;

    /* 1. the anchor-only child where it pays enough */
    for (i = 0; i < n; i++) {
        pick[i].coin = 0;
        pick[i].src = child[i].anchor_fee >= child[i].need ? GZ_CHFS_SRC_ANCHOR : GZ_CHFS_SRC_CAPPED;
    }
    /* 2. coins, kind by kind in row 186's order; with rule 32 off, the
     * caller's order alone */
    for (k = 0; k < GZ_CHFS_KINDS; k++) {
        for (i = 0; i < n; i++) {
            uint64_t short_by, best_v = 0;
            uint32_t best = n_coin;
            if (pick[i].src != GZ_CHFS_SRC_CAPPED) continue;
            if (GZ_CH_RULE(GZ_CH_RULE_FEE_ORDER) ? child[i].kind != k : k != 0) continue;
            short_by = child[i].need - child[i].anchor_fee;
            if (short_by > UINT64_MAX - add_fee) continue;
            short_by += add_fee;
            for (j = 0; j < n_coin; j++) {
                if (coin[j].in_use && GZ_CH_RULE(GZ_CH_RULE_ONE_COIN)) continue;
                if (coin[j].value < short_by) continue;
                if (best == n_coin || coin[j].value < best_v) {
                    best = j;
                    best_v = coin[j].value;
                }
            }
            if (best == n_coin) continue;
            coin[best].in_use = 1;
            pick[i].src = GZ_CHFS_SRC_COIN;
            pick[i].coin = best;
        }
    }
    /* 3. P-1 (exit.md 5.1 item 3, CH-25 (iv) (c)): a claim that no coin
     * could fund goes at the anchor-only rate, exactly as for a wallet with
     * no coin at all, so its member counts as coinless (rev2nd203 M-3; a
     * free coin too small for any claim never lifts the cap) */
    for (i = 0; i < n; i++)
        if (child[i].kind == GZ_CHFS_CLAIM && pick[i].src == GZ_CHFS_SRC_CAPPED) *coinless = 1;
    return 0;
}

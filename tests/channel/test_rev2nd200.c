/* rev2nd200 M-2: the penalty file's room ends a channel's life after a few
 * hundred revocations (fewer with payments in flight). Each revocation adds
 * one entry; chanpart.c's room() refuses every message but a revocation once
 * gz_chw_room(f, 2) fails. Asserted: a channel takes at least 1,000
 * revocations at zero payments, and at least 1,000 with two payments in
 * flight at each (five penalties each). */
#include "gazpacho/channel_watch.h"
#include "../check.h"

#include <stdio.h>
#include <string.h>

static gz_chw_file_t F;

static uint32_t revocations_until_frozen(uint32_t per_entry)
{
    static gz_ch_penalty_signed_t p[GZ_CH_MAX_PENALTY];
    uint8_t funding[32];
    uint32_t i, k;
    memset(funding, 0xf0, 32);
    gz_chw_init(&F, funding, 0);
    for (i = 0; gz_chw_room(&F, 2); i++) {
        memset(p, 0, sizeof p);
        for (k = 0; k < per_entry; k++) {
            p[k].target = k == 0 ? 0 : (k % 2 ? 1 : 2);
            p[k].htlc = (uint8_t)(k / 2);
            p[k].len = 100;
            p[k].prev_txid[0] = (uint8_t)i;
            p[k].prev_txid[1] = (uint8_t)(i >> 8);
            if (p[k].target == 2) p[k].prev_txid[2] = (uint8_t)(k + 1);
            p[k].raw[0] = (uint8_t)k;
        }
        if (gz_chw_add(&F, i, p, per_entry) != GZ_CHW_OK) break;
    }
    return i;
}

int main(void)
{
    uint32_t zero = revocations_until_frozen(1), two = revocations_until_frozen(5);
    printf("revocations before the channel freezes: %u at zero payments, %u with two payments in flight\n", zero, two);
    CHECK(zero >= 1000);
    CHECK(two >= 1000);
    return check_done();
}

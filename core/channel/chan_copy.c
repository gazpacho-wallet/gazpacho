/* The counting copy: when a copy acknowledges (gazpacho/channel_copy.h;
 * SL2-D2). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers. */
#include "gazpacho/channel_copy.h"
#include "gazpacho/channel_rules.h"

#include <string.h>

#define NONE UINT64_MAX

/* The highest n such that 0 .. n are all there, in order; NONE if 0 is not. */
static uint64_t through(const uint64_t *n, uint32_t count)
{
    uint64_t want = 0;
    uint32_t i;
    for (i = 0; i < count; i++) {
        if (n[i] != want) break;
        want++;
    }
    return want == 0 ? NONE : want - 1;
}

gz_chc_why_t gz_chc_ack(const gz_chc_need_t *need, const gz_chc_copy_t *copy, int *copy_any,
                        uint64_t *copy_through)
{
    uint64_t a, b;
    if (copy_any) *copy_any = 0;
    if (copy_through) *copy_through = NONE;
    if (!need || !copy || !copy_any || !copy_through || (copy->n_record && !copy->record_n) ||
        (copy->n_penalty && !copy->penalty_n))
        return GZ_CHC_ARG;
    if (copy->failed) return GZ_CHC_FAILED;
    if (!copy->synced) return GZ_CHC_NOT_SYNCED;
    if (!copy->off_device) return GZ_CHC_ON_DEVICE;
    /* rule 30 off: a design-2 copy counts without what a restore needs */
    if (need->design2 && GZ_CH_RULE(GZ_CH_RULE_COPY_FULL)) {
        if (!copy->has_payouts || memcmp(copy->payouts_hash, need->payouts_hash, 32) != 0) return GZ_CHC_NO_PAYOUTS;
        if (!copy->has_leaf || memcmp(copy->leaf_txid, need->leaf_txid, 32) != 0) return GZ_CHC_NO_LEAF;
    }
    *copy_any = 1;
    a = through(copy->record_n, copy->n_record);
    b = through(copy->penalty_n, copy->n_penalty);
    *copy_through = a == NONE || b == NONE ? NONE : a < b ? a : b;
    return GZ_CHC_COUNTS;
}

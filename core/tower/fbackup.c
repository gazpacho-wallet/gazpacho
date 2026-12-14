/* The member's factory backup blob sequence (spec/watchtower.md 2.4.1; the
 * build plan's E3, TB-M4, WTB-21, WTB-28, WTB-29): the seed-only scan, the
 * repair plan for one tower, and the counting rule. Pure decisions; the
 * client that sends and journals them is TB-M4's other half. */
#include "gazpacho/tower.h"

size_t gz_tw_fb_scan(int (*present)(void *ctx, uint64_t j), void *ctx, uint64_t *found, size_t cap,
                     uint64_t *next_j)
{
    uint64_t j = 0, missing = 0;
    size_t n = 0;
    int any = 0;
    uint64_t top = 0;
    /* from j = 0 until 8 consecutive locators are missing */
    while (missing < GZ_TW_FB_GAP) {
        if (present(ctx, j)) {
            if (n < cap) found[n] = j;
            n++;
            any = 1;
            top = j;
            missing = 0;
        } else {
            missing++;
        }
        j++;
    }
    *next_j = any ? top + 1 : 0;
    return n;
}

void gz_tw_fb_plan(uint64_t top, const uint8_t *have, const uint8_t *kept, uint8_t *actions)
{
    uint64_t j;
    for (j = 0; j <= top; j++) {
        if (have[j] == GZ_TW_FB_ACKED)
            actions[j] = GZ_TW_FB_EXTEND;      /* one shared retain_until for the whole sequence */
        else if (kept[j])
            actions[j] = GZ_TW_FB_RESTORE;     /* the same ciphertext, byte for byte, under a current session */
        else
            actions[j] = GZ_TW_FB_TOMBSTONE;   /* nothing left anywhere: a tombstone keeps the sequence gap-free */
    }
}

int gz_tw_fb_counts(uint64_t j, const uint8_t *have)
{
    uint64_t k;
    for (k = 0; k <= j; k++)
        if (have[k] != GZ_TW_FB_ACKED) return 0;
    return 1;
}

/* Stuck fundings, host only (owner decision 17c; spec/safety-rule.md H16;
 * Slice 1.5 plan, P9; docs/notes/stuck-funding.md): the speed-up setting,
 * the preview's warning and the waiting status. Pure. */
#include "gazpacho/funding.h"

int gz_fund_handle_wanted(gz_fund_speedup_t s, uint64_t feerate)
{
    switch (s) {
    case GZ_FUND_SPEEDUP_NEVER:
        return 0;
    case GZ_FUND_SPEEDUP_AUTO:
        return feerate <= GZ_FUND_SPEEDUP_AUTO_MAX;
    case GZ_FUND_SPEEDUP_ALWAYS:
    default:                   /* unknown: fail closed */
        return 1;
    }
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

gz_fund_speedup_t gz_fund_speedup_parse(const char *name)
{
    if (!name) return (gz_fund_speedup_t)-1;
    if (same(name, "auto")) return GZ_FUND_SPEEDUP_AUTO;
    if (same(name, "always")) return GZ_FUND_SPEEDUP_ALWAYS;
    if (same(name, "never")) return GZ_FUND_SPEEDUP_NEVER;
    return (gz_fund_speedup_t)-1;
}

const char *gz_fund_speedup_name(gz_fund_speedup_t s)
{
    switch (s) {
    case GZ_FUND_SPEEDUP_AUTO: return "auto";
    case GZ_FUND_SPEEDUP_ALWAYS: return "always";
    case GZ_FUND_SPEEDUP_NEVER: return "never";
    default: return "unknown";
    }
}

int gz_fund_stuck_warning(int wanted, int has_handle, uint64_t feerate, uint64_t floor, uint64_t mempool_min)
{
    uint64_t ref = floor > mempool_min ? floor : mempool_min;
    if (has_handle) return 0;
    if (wanted) return 1;   /* wanted and none could be left: warned, never refused (17c) */
    /* feerate <= margin x ref, without the product's overflow */
    return feerate / GZ_FUND_WARN_MARGIN < ref || (feerate / GZ_FUND_WARN_MARGIN == ref && feerate % GZ_FUND_WARN_MARGIN == 0);
}

gz_fund_wait_t gz_fund_wait_level(uint32_t tip, uint32_t ack_tip, uint32_t deadline, uint32_t *waited,
                                  uint32_t *left)
{
    uint32_t n = tip > ack_tip ? tip - ack_tip : 0;
    uint32_t m = deadline > tip ? deadline - tip : 0;
    if (waited) *waited = n;
    if (left) *left = m;
    if (m <= GZ_FUND_WAIT_RED_LEFT) return GZ_FUND_WAIT_RED;
    if (n > GZ_FUND_WAIT_NORMAL) return GZ_FUND_WAIT_AMBER;
    return GZ_FUND_WAIT_OK;
}

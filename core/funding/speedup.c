/* Stuck fundings, host only (owner decision 17c; spec/safety-rule.md H16;
 * Slice 1.5 plan, P9; docs/notes/stuck-funding.md): the speed-up setting,
 * the preview's warning and the waiting status. Pure. */
#include <string.h>

#include "gazpacho/funding.h"
#include "gazpacho/tree.h"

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

/* The speed-up gate (H16; local-api.md 15.7, D-speedup-1): every transaction
 * offered as a speed-up of a funding passes here before it is kept or sent.
 * Only a child of the handle passes; anything that spends an input of the
 * funding is a replacement, and a replacement changes the txid every
 * member's signed tree spends: refused, always. */
#define SU_CHILD_MAX 1024u

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

gz_fund_su_t gz_fund_speedup_check(const uint8_t *funding, size_t funding_len, uint32_t factory_vout,
                                   uint32_t handle_vout, const uint8_t *cand, size_t cand_len)
{
    uint8_t fb[GZ_FUND_MAX_TX], cb[SU_CHILD_MAX], ftxid[32];
    size_t fl = 0, cl = 0;
    gz_tx_info_t fi, ci;
    const uint8_t *op;
    size_t sl;
    uint32_t seq;
    if (!funding || !cand || cand_len > SU_CHILD_MAX + 2u * 1024u ||
        !gz_fund_tx_strip(funding, funding_len, fb, sizeof fb, &fl) || !gz_tx_parse(fb, fl, &fi) ||
        !gz_fund_tx_strip(cand, cand_len, cb, sizeof cb, &cl) || !gz_tx_parse(cb, cl, &ci) || ci.n_in == 0 ||
        factory_vout >= fi.n_out)
        return GZ_FUND_SU_SHAPE;
    gz_tx_txid(fb, fl, ftxid);
    /* 1. A replacement: any input the funding spends, spent again. */
    for (size_t i = 0; i < ci.n_in; i++) {
        const uint8_t *cop;
        if (!gz_tx_input(cb, cl, &ci, i, &cop, &sl, &seq)) return GZ_FUND_SU_SHAPE;
        for (size_t j = 0; j < fi.n_in; j++) {
            if (!gz_tx_input(fb, fl, &fi, j, &op, &sl, &seq)) return GZ_FUND_SU_SHAPE;
            if (memcmp(cop, op, 36) == 0) return GZ_FUND_SU_REPLACES;
        }
    }
    /* 2. The factory's output: what every member's tree spends. */
    for (size_t i = 0; i < ci.n_in; i++) {
        if (!gz_tx_input(cb, cl, &ci, i, &op, &sl, &seq)) return GZ_FUND_SU_SHAPE;
        if (memcmp(op, ftxid, 32) == 0 && le32(op + 32) == factory_vout) return GZ_FUND_SU_FACTORY_OUTPUT;
    }
    /* 3. Exactly the handle, whole, to one output. */
    if (handle_vout == factory_vout || handle_vout >= fi.n_out || ci.n_in != 1 || ci.n_out != 1 ||
        !gz_tx_input(cb, cl, &ci, 0, &op, &sl, &seq) || memcmp(op, ftxid, 32) != 0 ||
        le32(op + 32) != handle_vout || sl != 0)
        return GZ_FUND_SU_NOT_HANDLE;
    return GZ_FUND_SU_CHILD;
}

const char *gz_fund_su_name(gz_fund_su_t r)
{
    switch (r) {
    case GZ_FUND_SU_CHILD: return "child";
    case GZ_FUND_SU_REPLACES: return "replaces_funding";
    case GZ_FUND_SU_FACTORY_OUTPUT: return "spends_factory_output";
    case GZ_FUND_SU_NOT_HANDLE: return "not_the_handle";
    default: return "bad_transaction";
    }
}

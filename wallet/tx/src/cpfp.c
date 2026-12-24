/* The speed-up child of a stuck funding (spec/safety-rule.md H16;
 * spec/local-api.md 15.7, D-speedup-2): what it pays, from the funding's own
 * numbers. Pure arithmetic: it builds, signs and sends nothing. */
#include "gazpacho/wallet_tx.h"

#define P2TR_DUST UINT64_C(330)
/* The relay floor the child must pay on its own size (0.1 sat/vB). */
#define CHILD_FLOOR_SAT_PER_KVB UINT64_C(100)

gzt_cpfp_err gzt_cpfp_plan_child(const gzt_cpfp_request *r, gzt_cpfp_plan *out)
{
    uint64_t vc, vp, pkg_v, pkg_fee, cf, floor_fee, bump;
    if (out) {
        out->child_vsize = out->child_fee = out->child_out = 0;
        out->package_fee = out->package_vsize = 0;
        out->package_rate.sat_per_kvb = 0;
    }
    if (!r || !out) return GZT_CPFP_ARG;
    vp = r->parent_vsize;
    if (vp == 0 || vp > 1000000 || r->parent_fee > GZT_MAX_MONEY || r->change_sat > GZT_MAX_MONEY ||
        r->replaces_fee > GZT_MAX_MONEY || r->target.sat_per_kvb == 0 ||
        r->target.sat_per_kvb > GZT_FEERATE_MAX_SAT_PER_KVB || r->ceiling.sat_per_kvb == 0 ||
        r->ceiling.sat_per_kvb > GZT_FEERATE_MAX_SAT_PER_KVB ||
        r->incremental.sat_per_kvb > GZT_FEERATE_MAX_SAT_PER_KVB)
        return GZT_CPFP_ARG;
    /* The hard ceiling first: an absurd rate is refused whatever the coins. */
    if (r->target.sat_per_kvb > r->ceiling.sat_per_kvb) return GZT_CPFP_ABOVE_CEILING;
    /* Nothing to lift: the funding alone already pays the rate asked. */
    if (r->parent_fee * 1000 >= r->target.sat_per_kvb * vp) return GZT_CPFP_NOT_HIGHER;
    vc = gzt_funding_child_vsize();
    pkg_v = vp + vc;
    pkg_fee = gzt_fee_for_vsize(r->target, pkg_v);
    if (pkg_fee == UINT64_MAX) return GZT_CPFP_ARG;
    cf = pkg_fee > r->parent_fee ? pkg_fee - r->parent_fee : 0;
    floor_fee = gzt_fee_for_vsize((gzt_feerate){CHILD_FLOOR_SAT_PER_KVB}, vc);
    if (cf < floor_fee) cf = floor_fee;
    /* A child already sent on this handle is replaced, never the funding:
     * the new child pays more than the old one by the incremental rate on
     * its own size (BIP 125 rules 3 and 4, as Bitcoin Core applies them). */
    if (r->replaces_fee) {
        bump = gzt_fee_for_vsize(r->incremental, vc);
        if (bump == UINT64_MAX) return GZT_CPFP_ARG;
        if (cf < r->replaces_fee + bump) cf = r->replaces_fee + bump;
        if (cf <= r->replaces_fee) cf = r->replaces_fee + 1;
    }
    /* The child spends the change whole and keeps a P2TR output above dust:
     * a change that cannot is no handle at this rate. */
    if (r->change_sat < P2TR_DUST || cf > r->change_sat - P2TR_DUST) return GZT_CPFP_SHORT;
    out->child_vsize = vc;
    out->child_fee = cf;
    out->child_out = r->change_sat - cf;
    out->package_fee = r->parent_fee + cf;
    out->package_vsize = pkg_v;
    out->package_rate.sat_per_kvb = out->package_fee * 1000 / pkg_v;
    return GZT_CPFP_OK;
}

const char *gzt_cpfp_err_name(gzt_cpfp_err e)
{
    switch (e) {
    case GZT_CPFP_OK: return "ok";
    case GZT_CPFP_ARG: return "bad_value";
    case GZT_CPFP_ABOVE_CEILING: return "fee_above_ceiling";
    case GZT_CPFP_NOT_HIGHER: return "rate_not_higher";
    case GZT_CPFP_SHORT: return "change_too_small";
    default: return "bad_value";
    }
}

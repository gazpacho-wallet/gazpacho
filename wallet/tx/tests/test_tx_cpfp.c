/* The speed-up child of a stuck funding (H16; local-api.md 15.7,
 * D-speedup-2): gzt_cpfp_plan_child's fee, its hard ceiling, its refusal
 * when the change cannot pay, and the replacement of a child already sent. */
#include <stdio.h>
#include <string.h>
#include "gazpacho/wallet_tx.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* A one-input funding with change at the test rule's 0.1 sat/vB: 154 vB, 16 sat. */
static gzt_cpfp_request req(uint64_t target, uint64_t change)
{
    gzt_cpfp_request r;
    memset(&r, 0, sizeof r);
    r.parent_fee = 16;
    r.parent_vsize = 154;
    r.change_sat = change;
    r.target.sat_per_kvb = target;
    r.ceiling.sat_per_kvb = 1000;          /* ten times the funding's 100 sat/kvB */
    r.incremental.sat_per_kvb = 100;
    return r;
}

static void test_fee(void)
{
    gzt_cpfp_plan p;
    gzt_cpfp_request r = req(1000, 17173);
    CHECK(gzt_funding_child_vsize() == 111);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK);
    /* Kills package-parent-only, child-fee-whole-package, child-out-wrong. */
    CHECK(p.child_vsize == 111 && p.child_fee == 265 - 16 && p.child_out == 17173 - 249);
    /* Kills package-fee-wrong, package-rate-wrong. */
    CHECK(p.package_fee == 265 && p.package_vsize == 265 && p.package_rate.sat_per_kvb == 1000);
    r = req(200, 17173);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 53 - 16 && p.package_fee == 53);
    CHECK(p.package_rate.sat_per_kvb == 53000 / 265);
    /* just above the funding's own rate: the child still pays the relay floor on its own size */
    r = req(105, 17173);
    r.parent_fee = 27;
    r.parent_vsize = 260;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 12);
    /* a funding below the floor, lifted to a rate still below it: the package alone would ask
     * 16 - 8 = 8 sat of the child, but the child pays 0.1 sat/vB of its own 111 vB (12 sat) */
    r = req(60, 17173);
    r.parent_fee = 8;
    /* Kills no-child-floor. */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 12 && p.package_fee == 20);
}

static void test_refusals(void)
{
    gzt_cpfp_plan p;
    gzt_cpfp_request r = req(1001, 17173);
    /* the hard ceiling: refused whatever the coins, and nothing planned */
    /* Kills no-ceiling, ceiling-off-by-one. */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ABOVE_CEILING && p.child_fee == 0 && p.child_out == 0);
    r = req(GZT_FEERATE_MAX_SAT_PER_KVB, UINT64_C(2000000000000000));
    r.ceiling.sat_per_kvb = 1000;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ABOVE_CEILING);
    /* the funding alone already pays the rate: nothing to lift */
    /* Kills not-higher-dropped. */
    r = req(100, 17173);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_NOT_HIGHER);
    r = req(103, 17173);   /* 16 * 1000 = 16,000 >= 103 * 154 = 15,862 */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_NOT_HIGHER);
    /* Kills not-higher-strict. */
    r = req(100, 17173);   /* exactly the funding's own rate: 16 * 1000 = 100 * 160 */
    r.parent_vsize = 160;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_NOT_HIGHER);
    r = req(104, 17173);   /* 16,016 > 16,000: something to lift */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK);
    /* the change cannot pay the child and keep 330 sat */
    r = req(1000, 579);
    /* Kills dust-value. */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_out == 330);
    r = req(1000, 578);
    /* Kills dust-not-kept, short-dropped. */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_SHORT && p.child_fee == 0);
    r = req(200, 329);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_SHORT);
    r = req(200, 0);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_SHORT);
    /* bad values */
    /* Kills target-zero-allowed. */
    r = req(0, 17173);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ARG);
    r = req(200, 17173);
    /* Kills parent-vsize-zero. */
    r.parent_vsize = 0;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ARG);
    r.parent_vsize = 1000001;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ARG);
    r = req(200, 17173);
    /* Kills ceiling-zero-allowed. */
    r.ceiling.sat_per_kvb = 0;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ARG);
    r = req(200, GZT_MAX_MONEY + 1);
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ARG);
    CHECK(gzt_cpfp_plan_child(NULL, &p) == GZT_CPFP_ARG && gzt_cpfp_plan_child(&r, NULL) == GZT_CPFP_ARG);
    /* Kills name-ceiling. */
    CHECK(!strcmp(gzt_cpfp_err_name(GZT_CPFP_ABOVE_CEILING), "fee_above_ceiling"));
    CHECK(!strcmp(gzt_cpfp_err_name(GZT_CPFP_SHORT), "change_too_small"));
}

/* One formula with the wallet's selection: the least handle at the ceiling
 * (gzt_funding_handle_min) is exactly the least change the child plans at it. */
static void test_handle_agrees(void)
{
    for (uint64_t pf = 16; pf < 300; pf += 37)
        for (uint64_t vp = 111; vp < 600; vp += 61) {
            gzt_cpfp_plan p;
            gzt_cpfp_request r = req(1000, 0);
            uint64_t least = gzt_funding_handle_min((gzt_feerate){1000}, vp, pf);
            r.parent_fee = pf;
            r.parent_vsize = vp;
            if (pf * 1000 >= 1000 * vp) continue;   /* already at the ceiling: not a stuck funding */
            r.change_sat = least;
            CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK);
            r.change_sat = least - 1;
            CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_SHORT);
        }
}

/* A second speed-up replaces the child: it pays more than the old child by
 * the incremental rate on its own size, even at the same or a lower target. */
static void test_replace_child(void)
{
    gzt_cpfp_plan p;
    gzt_cpfp_request r = req(200, 17173);
    r.replaces_fee = 37;
    /* Kills no-replace-bump, replace-bump-equal, no-replace-path. */
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 37 + 12);
    r.incremental.sat_per_kvb = 1000;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 37 + 111);
    r = req(1000, 17173);
    r.replaces_fee = 37;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 249);   /* the target is the larger */
    r.incremental.sat_per_kvb = 0;
    r = req(200, 17173);
    r.replaces_fee = 37;
    r.incremental.sat_per_kvb = 0;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_OK && p.child_fee == 38);    /* always strictly more */
    /* a replacement the change cannot pay is refused, the old child stands */
    r = req(1000, 17173);
    r.replaces_fee = 17173 - 330 - 5;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_SHORT);
    /* still capped by the ceiling */
    r = req(1500, 17173);
    r.replaces_fee = 37;
    CHECK(gzt_cpfp_plan_child(&r, &p) == GZT_CPFP_ABOVE_CEILING);
}

int main(void)
{
    test_fee();
    test_refusals();
    test_handle_agrees();
    test_replace_child();
    if (fails) {
        fprintf(stderr, "test_tx_cpfp: %d failure(s)\n", fails);
        return 1;
    }
    printf("test_tx_cpfp: ok\n");
    return 0;
}

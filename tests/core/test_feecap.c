/* SPDX-License-Identifier: MIT */
/* The absolute fee cap on automatic spends (gazpacho/feecap.h; register row
 * 239, plan B0-10): both sides of each rule, at its edges. Built on tentative
 * owner decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/feecap.h"
#include "../check.h"

/* The cap in force: the person's setting, else the default. */
static void test_cap(void)
{
    CHECK(gz_fc_cap(0) == GZ_FC_DEFAULT_SAT && GZ_FC_DEFAULT_SAT == 10000u);
    CHECK(gz_fc_cap(1) == 1);
    CHECK(gz_fc_cap(25000) == 25000);
}

/* FC-1: at or under the cap, sent, whatever else holds. */
static void test_within(void)
{
    CHECK(gz_fc_judge(0, 500, 0, 0) == GZ_FC_WITHIN);
    CHECK(gz_fc_judge(500, 500, 0, 0) == GZ_FC_WITHIN);           /* the cap itself */
    CHECK(gz_fc_judge(500, 500, 1, 10) == GZ_FC_WITHIN);          /* even a fee above what it saves */
    CHECK(gz_fc_judge(501, 500, 0, 0) == GZ_FC_ASK);              /* one sat over, nothing raced: asked */
}

/* FC-2: over the cap, deadline-bound, the fee below what refusing would lose: sent all the same. */
static void test_rescue(void)
{
    CHECK(gz_fc_judge(501, 500, 1, 502) == GZ_FC_RESCUE);
    CHECK(gz_fc_judge(501, 500, 1, 1000000) == GZ_FC_RESCUE);
    CHECK(gz_fc_judge(UINT64_MAX - 1, 0, 1, UINT64_MAX) == GZ_FC_RESCUE);
}

/* FC-3: over the cap and not saving more than it costs, or not deadline-bound: refused, the person asked. */
static void test_ask(void)
{
    CHECK(gz_fc_judge(501, 500, 1, 501) == GZ_FC_ASK);            /* the fee equal to what it saves */
    CHECK(gz_fc_judge(501, 500, 1, 400) == GZ_FC_ASK);            /* the fee above it */
    CHECK(gz_fc_judge(501, 500, 0, 1000000) == GZ_FC_ASK);        /* a lot at stake, but no race and no date */
    CHECK(gz_fc_judge(UINT64_MAX, 500, 1, UINT64_MAX) == GZ_FC_ASK);   /* a fee that could not be read */
}

int main(void)
{
    test_cap();
    test_within();
    test_rescue();
    test_ask();
    return check_done();
}

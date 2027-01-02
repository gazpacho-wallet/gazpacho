/* The amount a hosted lobby sets aside (spec/local-api.md 15.2): opening is
 * the host's consent to spend up to it when the start rule is met, and an
 * early start echoes it (`confirm_funding_max_sat`). It is the factory
 * output a start can need: the funding amount R(root) of terms.md 4.2, the
 * largest over every member count a start may have (the minimum to the
 * target). The host's own funding transaction fee is the wallet's, outside
 * it. Pure: the terms alone decide it. */
#include "gazpacho/funding.h"

uint64_t gz_fund_set_aside_sat(const gz_terms_outer_t *t)
{
    gz_tree_params_t p;
    uint64_t most = 0;
    if (!t || t->minimum > t->target) return 0;
    for (uint32_t n = t->minimum; n <= t->target; n++) {
#ifdef GZ_SOLO_TEST_BUILD
        /* The test builds' own copy alone (docs/design-2026-12/SOLO-SWITCHES.md row 44): a design-2 lobby of the
         * test builds' node starts a solo tree, funded at R_S(root) (terms.md 4.2b), so that is what its host
         * agrees to; an INTERIM lobby's amount is unchanged. RULE:SOLO_SET_ASIDE */
        if (gz_tree_member_profile(t) == GZ_TREE_PROFILE_D2) {
            if (gz_tree_params_solo(t, n, &p) != GZ_TREE_P_OK) return 0;
        } else
#endif
        if (gz_tree_params(t, n, &p) != GZ_TREE_P_OK) return 0;
        if (p.funding_amount > most) most = p.funding_amount;
    }
    return most;
}

#ifdef GZ_SOLO_TEST_BUILD
/* The mark of this copy (top-level CMakeLists.txt, "The solo tree's switch"): the tree copy's own. */
uint32_t gz_fund_solo_copy(void) { return gz_tree_solo_copy(); }
#endif

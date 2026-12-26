/* The register of automatic pre-signed spends: gazpacho/autospend.h
 * (spec/safety-rule.md 3b; owner ruling 9). Pure data and lookups. */
#include "gazpacho/autospend.h"

/* GZ_AX_TEST_DROP: a test build only (ctest ax_drop_*), never a product build:
 * the register compiled without the family of that label, so a test shows
 * each entry point refusing a family the register lacks. */
#ifdef GZ_AX_TEST_DROP
#define GZ_AX_ROW_(n, NAME, st, rows) {(n) == (GZ_AX_TEST_DROP) ? 0u : (uint16_t)(n), #NAME, (st), (rows)},
#else
#define GZ_AX_ROW_(n, NAME, st, rows) {(uint16_t)(n), #NAME, (st), (rows)},
#endif
static const gz_ax_family_t FAMILIES[] = {GZ_AX_FAMILIES(GZ_AX_ROW_)};
#undef GZ_AX_ROW_

const gz_ax_family_t *gz_ax_families(size_t *n)
{
    if (n) *n = sizeof FAMILIES / sizeof FAMILIES[0];
    return FAMILIES;
}

const gz_ax_family_t *gz_ax_family(uint32_t label)
{
    size_t i;
    if (label == GZ_AX_NONE) return NULL;
    for (i = 0; i < sizeof FAMILIES / sizeof FAMILIES[0]; i++)
        if (FAMILIES[i].label == label) return &FAMILIES[i];
    return NULL;
}

gz_ax_err_t gz_ax_admit(uint32_t label)
{
    const gz_ax_family_t *f = gz_ax_family(label);
    if (!f) return GZ_AX_E_UNREGISTERED;
    if (f->state != GZ_AX_ST_IN_CODE) return GZ_AX_E_PLANNED;
    return GZ_AX_OK;
}

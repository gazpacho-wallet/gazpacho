/* DG-2: the exit engine's error rows (exit_rules.h). */
#include "gazpacho/exit_rules.h"
#include "gazpacho/rules.h"

uint16_t gz_xe_rule_of_plan(gz_xe_plan_err_t e)
{
    switch (e) {
    case GZ_XE_PLAN_OK: break;
    GZ_RULES_MAP_PLAN(GZ_RULES_CASE)
    }
    return 0;
}

uint16_t gz_xe_rule_of_pv(gz_xe_pv_err_t e)
{
    switch (e) {
    case GZ_XE_PV_OK: break;
    GZ_RULES_MAP_PV(GZ_RULES_CASE)
    }
    return 0;
}

void gz_xe_explain_plan(gz_action_list_t *out, gz_xe_plan_err_t e, const uint8_t scope[32])
{
    uint16_t rule = gz_xe_rule_of_plan(e);
    if (rule) (void)gz_x_refused_by(out, rule, scope, 0);
}

void gz_xe_explain_pv(gz_action_list_t *out, gz_xe_pv_err_t e, const uint8_t scope[32])
{
    uint16_t rule = e == GZ_XE_PV_IN_DOUBT ? 0 : gz_xe_rule_of_pv(e);
    if (rule) {
        (void)gz_x_refused_by(out, rule, scope, 0);
        return;
    }
    if (e != GZ_XE_PV_IN_DOUBT) return;
    (void)gz_x_exit_pv_in_doubt(out, scope, 0);
}

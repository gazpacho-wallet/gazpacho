#ifndef GAZPACHO_EXIT_RULES_H
#define GAZPACHO_EXIT_RULES_H

/* DG-2 (docs/notes/diag-explain.md 5.6, 6.2): the registry rows
 * (spec/rules.md, section "exit") of the exit engine's plan and preview
 * errors. Diagnostics only: nothing here changes a plan, a preview or a
 * return code. */

#include "gazpacho/action.h"
#include "gazpacho/exit_engine.h"
#include <stdint.h>

/* The row of an error, 0 for the OK value (or a value no enumerator names).
 * Exhaustive switches over the generated maps: a new error value without a
 * row fails the build. */
uint16_t gz_xe_rule_of_plan(gz_xe_plan_err_t e);
uint16_t gz_xe_rule_of_pv(gz_xe_pv_err_t e);

/* Record the error's row for `scope` (a factory) on `out`'s side list: the
 * row's own verdict (`exit.pv_in_doubt` waits, the others refuse). Nothing
 * for OK; nothing with `out` or its side list NULL. Changes no action. */
void gz_xe_explain_plan(gz_action_list_t *out, gz_xe_plan_err_t e, const uint8_t scope[32]);
void gz_xe_explain_pv(gz_action_list_t *out, gz_xe_pv_err_t e, const uint8_t scope[32]);

#endif

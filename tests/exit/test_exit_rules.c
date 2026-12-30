/* DG-2 (docs/notes/diag-explain.md 5.6, 6.4): the exit engine's error rows.
 * Run twice (ctest exit_rules and exit_rules_explained): with the side list
 * set, each real error the engine returns is recorded under its row with the
 * row's verdict; without it, nothing is recorded. Either way the action list
 * is the same, byte for byte, and the engine's return codes do not change. */
#include "../check.h"
#include "gazpacho/exit_rules.h"
#include "gazpacho/rules.h"
#include <stdlib.h>
#include <string.h>

static gz_explain_t XR[64];
static gz_x_visit_t XV[16];
static gz_explain_list_t XL;
static gz_action_t SLOTS[8];
static uint8_t BYTES[256];
static gz_action_list_t L;
static int explain_on;
static const uint8_t SCOPE[32] = {0xe1, 0x7e, 0x5c, 1};
static const uint8_t NOTE[3] = {7, 8, 9};

/* A list holding one action already, so that a change to it shows. */
static void list_fresh(void)
{
    gz_action_t a;
    gz_action_list_init(&L, SLOTS, 8, BYTES, sizeof BYTES);
    if (explain_on) {
        gz_explain_list_init(&XL, XR, 64, XV, 16);
        L.explain = &XL;
    }
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_NOTIFY;
    a.u.notify.code = 0x7e57u;
    a.u.notify.bytes.data = NOTE;
    a.u.notify.bytes.len = sizeof NOTE;
    CHECK(gz_action_list_add_r(&L, &a, GZ_RULE_NODE_UNEXPLAINED_LEGACY) == GZ_OK);
}

/* The list is as list_fresh left it, and the side list holds the acted
 * record of that action and, explained, one record of `rule` with `verdict`. */
static void expect(uint16_t rule, uint8_t verdict)
{
    CHECK(L.count == 1 && L.slots[0].kind == GZ_ACTION_NOTIFY && L.slots[0].u.notify.code == 0x7e57u);
    CHECK(L.slots[0].u.notify.bytes.len == sizeof NOTE && memcmp(L.slots[0].u.notify.bytes.data, NOTE, sizeof NOTE) == 0);
    if (!explain_on) {
        CHECK(L.explain == NULL);
        return;
    }
    CHECK(XL.count == (rule ? 2u : 1u) && XL.dropped == 0);
    if (!rule || XL.count != 2) return;
    CHECK(XL.recs[1].rule == rule && XL.recs[1].verdict == verdict && XL.recs[1].area == 0x0007u);
    CHECK(XL.recs[1].scope_kind == GZ_X_SCOPE_FACTORY && memcmp(XL.recs[1].scope, SCOPE, 32) == 0);
    CHECK(XL.recs[1].action == 0 && XL.recs[1].n_args == 0);
}

/* Every value has its own row of the exit range, with no wire reason. */
static void test_rows(void)
{
    static const uint16_t plan_want[] = {0, GZ_RULE_EXIT_PLAN_ARGUMENT, GZ_RULE_EXIT_PLAN_NOT_OURS,
                                         GZ_RULE_EXIT_PLAN_BAD_TREE, GZ_RULE_EXIT_PLAN_BAD_SIGNATURE,
                                         GZ_RULE_EXIT_PLAN_NOT_TREE_HALF, GZ_RULE_EXIT_PLAN_PAYOUT_TREE};
    static const uint16_t pv_want[] = {0, GZ_RULE_EXIT_PV_ARGUMENT, GZ_RULE_EXIT_PV_NO_PLAN, GZ_RULE_EXIT_PV_PAYOUT,
                                       GZ_RULE_EXIT_PV_IN_DOUBT, GZ_RULE_EXIT_PV_ENDED};
    unsigned i;
    CHECK(GZ_XE_PLAN_PAYOUT_TREE == 6 && GZ_XE_PV_ENDED == 5);
    for (i = 0; i <= 6; i++) {
        uint16_t r = gz_xe_rule_of_plan((gz_xe_plan_err_t)i);
        CHECK(r == plan_want[i]);
        CHECK(!r || (r >= 1100 && r <= 1399 && gz_rule_area(r) == 0x0007u && gz_rule_wire_reason(r) == 0 &&
                     gz_rule_verdicts(r) == 1u << GZ_V_REFUSED));
    }
    for (i = 0; i <= 5; i++) {
        uint16_t r = gz_xe_rule_of_pv((gz_xe_pv_err_t)i);
        CHECK(r == pv_want[i]);
        CHECK(!r || (r >= 1100 && r <= 1399 && gz_rule_area(r) == 0x0007u && gz_rule_wire_reason(r) == 0));
        CHECK(!r || gz_rule_verdicts(r) == 1u << (i == GZ_XE_PV_IN_DOUBT ? GZ_V_WAITED : GZ_V_REFUSED));
    }
    CHECK(gz_xe_rule_of_plan((gz_xe_plan_err_t)7) == 0 && gz_xe_rule_of_pv((gz_xe_pv_err_t)6) == 0);
}

/* Each value recorded under its row with the row's verdict (on), nothing (off);
 * the action list unchanged either way. */
static void test_record(void)
{
    unsigned i;
    for (i = 0; i <= 6; i++) {
        list_fresh();
        gz_xe_explain_plan(&L, (gz_xe_plan_err_t)i, SCOPE);
        expect(gz_xe_rule_of_plan((gz_xe_plan_err_t)i), GZ_V_REFUSED);
    }
    for (i = 0; i <= 5; i++) {
        list_fresh();
        gz_xe_explain_pv(&L, (gz_xe_pv_err_t)i, SCOPE);
        expect(gz_xe_rule_of_pv((gz_xe_pv_err_t)i), i == GZ_XE_PV_IN_DOUBT ? GZ_V_WAITED : GZ_V_REFUSED);
    }
    gz_xe_explain_plan(NULL, GZ_XE_PLAN_ARGUMENT, SCOPE);   /* no list: nothing, no crash */
    gz_xe_explain_pv(NULL, GZ_XE_PV_IN_DOUBT, SCOPE);
}

/* The engine's own errors, as it returns them, recorded under their rows. */
static void test_engine_errors(void)
{
    static gz_xe_plan_t plan;
    static gz_xe_schedule_t sched;
    static uint8_t key[33];
    gz_xe_plan_err_t pe;
    gz_xe_pv_err_t ve;
    pe = gz_xe_plan_member(NULL, 0, key, &plan);
    CHECK(pe == GZ_XE_PLAN_ARGUMENT);
    list_fresh();
    gz_xe_explain_plan(&L, pe, SCOPE);
    expect(GZ_RULE_EXIT_PLAN_ARGUMENT, GZ_V_REFUSED);
    pe = gz_xe_plan_host(NULL, NULL, &plan);
    CHECK(pe == GZ_XE_PLAN_ARGUMENT);
    ve = gz_xe_preview_host(NULL, 100, 0, &sched);
    CHECK(ve == GZ_XE_PV_ARGUMENT);
    list_fresh();
    gz_xe_explain_pv(&L, ve, SCOPE);
    expect(GZ_RULE_EXIT_PV_ARGUMENT, GZ_V_REFUSED);
}

int main(void)
{
    explain_on = getenv("GZ_TEST_EXPLAIN") != NULL;
    test_rows();
    test_record();
    test_engine_errors();
    printf("exit rules (explanations %s)\n", explain_on ? "on" : "off");
    return check_done();
}

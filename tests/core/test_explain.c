/* The step explanation's side list, helpers and test-build invariants
 * (core/gazpacho/explain.c; docs/notes/diag-explain.md 4, 6.1, 6.3; DG-T24 at
 * the level of the list). Every case runs with explanations on and off: the
 * actions, their bytes and every wire reason are the same both ways. */
#include "gazpacho/rules.h"
#include "../check.h"

#include <string.h>

static gz_action_t slots[8];
static uint8_t bytes[512];
static gz_explain_t recs[8];
static gz_x_visit_t visits[8];
static gz_explain_list_t xl;
static gz_action_list_t list;
static const uint16_t areas[] = GZ_RULES_EXPLAINED_AREAS;
static const uint8_t scope_a[32] = {0xa1, 2, 3};
static const uint8_t scope_b[32] = {0xb2, 7};

static void setup(int on, int test_build)
{
    gz_action_list_init(&list, slots, 8, bytes, sizeof bytes);
    memset(recs, 0x5a, sizeof recs);
    gz_explain_list_init(&xl, recs, 8, test_build ? visits : NULL, test_build ? 8 : 0);
    list.explain = on ? &xl : NULL;
}

static gz_action_t send(uint8_t b)
{
    static uint8_t msg[2];
    gz_action_t a = {.kind = GZ_ACTION_SEND};
    msg[0] = b;
    msg[1] = (uint8_t)~b;
    a.u.send.kind = 40;
    a.u.send.records = (gz_bytes_t){msg, 2};
    return a;
}

/* One "step" of a toy engine: two scopes visited, one refused with its
 * reason sent back, one passed its gate and released. Returns the reasons
 * it put on the wire, summed, to compare across modes. */
static unsigned toy_step(int drop_refusal_record, int skip_gate)
{
    unsigned wire = 0;
    gz_action_t a;
    gz_outpoint_t op = {{9, 9}, 3};
    /* scope a: refused, the reason travels in the SEND */
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_a, 0);
    uint16_t reason = drop_refusal_record ? 9 : gz_x_test_refused_limit(&list, NULL, 0, 250, 100);
    wire += reason;
    /* the answer carrying it is its own decision point */
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_a, 1);
    a = send((uint8_t)reason);
    CHECK(gz_action_list_add_r(&list, &a, GZ_RULE_TEST_ACTED) == GZ_OK);
    /* scope b: the gate passed with both its checks, then the release */
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_b, 0);
    if (!skip_gate) gz_x_test_gate(&list, NULL, 0, 2);
    a = send(0x77);
    CHECK(gz_action_list_add_r(&list, &a, GZ_RULE_TEST_RELEASE) == GZ_OK);
    /* scope b, item 4: an outpoint refused, reason 4 */
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_b, 4);
    wire += gz_x_test_refused_other(&list, NULL, 0, &op);
    (void)op;
    return wire;
}

static void test_helpers_same_reason_on_and_off(void)
{
    gz_outpoint_t op = {{1}, 2};
    for (int on = 0; on < 2; on++) {
        setup(on, 1);
        CHECK(gz_x_test_refused_limit(&list, scope_a, 3, 10, 5) == 9);
        CHECK(gz_x_test_refused_other(&list, scope_a, 3, &op) == 4);
        CHECK(gz_x_test_gate(&list, scope_a, 0, 2) == 0);
        CHECK(gz_x_test_wait_waited(&list, scope_a, 0, 800000) == 0);
        CHECK(gz_x_test_wait_ignored(&list, scope_a, 0, 800001) == 0);
        CHECK(gz_x_test_state(&list, scope_a, 0, 1, 2) == 0);
        /* The registry's own answer is the same constant. */
        CHECK(gz_rule_wire_reason(GZ_RULE_TEST_REFUSED_LIMIT) == 9);
        CHECK(gz_rule_wire_reason(GZ_RULE_TEST_REFUSED_OTHER) == 4);
        CHECK(gz_rule_wire_reason(GZ_RULE_TEST_GATE) == 0);
        CHECK(xl.count == (on ? 6u : 0u));
        /* Off: the side list is untouched, byte for byte. */
        if (!on) CHECK(recs[0].rule == 0x5a5a && recs[0].verdict == 0x5a);
        /* A NULL list never crashes a helper and still gives the reason. */
        CHECK(gz_x_test_refused_limit(NULL, NULL, 0, 1, 2) == 9);
    }
    /* What the records hold. */
    setup(1, 1);
    gz_x_test_refused_other(&list, scope_a, 3, &op);
    gz_x_test_state(&list, scope_b, 7, 1, 5);
    CHECK(xl.count == 2);
    CHECK(recs[0].rule == GZ_RULE_TEST_REFUSED_OTHER && recs[0].verdict == GZ_V_REFUSED && recs[0].area == 0x7e5cu);
    CHECK(recs[0].scope_kind == GZ_X_SCOPE_FACTORY && !memcmp(recs[0].scope, scope_a, 32) && recs[0].item == 3);
    CHECK(recs[0].subject_kind == GZ_X_SUBJECT_OUTPOINT && recs[0].subject.txid[0] == 1 && recs[0].subject.vout == 2);
    CHECK(recs[0].n_args == 0 && recs[0].action == 0);
    CHECK(recs[1].verdict == GZ_V_STATE && recs[1].n_args == 2 && recs[1].args[0] == 1 && recs[1].args[1] == 5 &&
          recs[1].item == 7 && !memcmp(recs[1].scope, scope_b, 32));
}

static void test_list_identical_on_and_off(void)
{
    gz_action_t saved[8];
    size_t n_saved = 0;
    unsigned wire_on = 0, wire_off = 0;
    uint8_t sent[8][2];
    for (int on = 1; on >= 0; on--) {
        setup(on, 1);
        unsigned w = toy_step(0, 0);
        if (on) {
            wire_on = w;
            n_saved = list.count;
            memcpy(saved, slots, sizeof saved);
            for (size_t i = 0; i < list.count; i++) memcpy(sent[i], slots[i].u.send.records.data, 2);
            CHECK(xl.count == 5); /* refused, acted, passed, acted, refused */
        } else {
            wire_off = w;
            CHECK(list.count == n_saved);
            for (size_t i = 0; i < list.count && i < n_saved; i++) {
                CHECK(slots[i].kind == saved[i].kind && slots[i].u.send.kind == saved[i].u.send.kind);
                CHECK(!memcmp(slots[i].u.send.records.data, sent[i], 2));
            }
        }
    }
    CHECK(wire_on == wire_off && wire_on == 13);
    /* The refusal's reason reached the SEND in both modes. */
    CHECK(sent[0][0] == 9);
}

static void test_acted_takes_the_visit(void)
{
    gz_action_t a = send(1);
    setup(1, 1);
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_b, 12);
    CHECK(gz_action_list_add_r(&list, &a, GZ_RULE_TEST_ACTED) == GZ_OK);
    CHECK(gz_action_list_add(&list, &a) == GZ_OK);
    CHECK(xl.count == 2);
    CHECK(recs[0].verdict == GZ_V_ACTED && recs[0].action == 1 && recs[0].rule == GZ_RULE_TEST_ACTED);
    /* R2-L1: an acted record carries the visit's scope and item, exactly. */
    CHECK(!memcmp(recs[0].scope, scope_b, 32) && recs[0].item == 12 && recs[0].area == 0x7e5cu);
    CHECK(recs[1].rule == GZ_RULE_NODE_UNEXPLAINED_LEGACY && recs[1].action == 2 && recs[1].area == 0x0004u);
    /* A refused add (a bad action) makes no record; NONE is accepted (6.1). */
    a.u.send.kind = 0;
    CHECK(gz_action_list_add_r(&list, &a, GZ_RULE_TEST_ACTED) == GZ_ERR_ARGUMENT && xl.count == 2);
    a = send(2);
    CHECK(gz_action_list_add_r(&list, &a, GZ_RULE_NONE) == GZ_OK && list.count == 3);
    CHECK(xl.count == 3 && recs[2].rule == GZ_RULE_NONE);
    /* reset empties both */
    gz_action_list_reset(&list);
    CHECK(list.count == 0 && xl.count == 0 && xl.n_visits == 0);
}

static void test_full_side_list_never_fails(void)
{
    gz_action_t a = send(3);
    gz_explain_t two[2];
    setup(1, 0);
    gz_explain_list_init(&xl, two, 2, NULL, 0);
    for (int i = 0; i < 5; i++) CHECK(gz_action_list_add_r(&list, &a, GZ_RULE_TEST_ACTED) == GZ_OK);
    CHECK(list.count == 5 && xl.count == 2 && xl.dropped == 3);
    CHECK(gz_x_test_refused_limit(&list, NULL, 0, 1, 1) == 9 && xl.dropped == 4);
    /* invariant 5 */
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 5);
}

static void test_moves_keep_indexes(void)
{
    gz_record_t r1 = {0x7e5c0002u, {(const uint8_t *)"a", 1}}, r2 = {0x7e5c0004u, {(const uint8_t *)"b", 1}};
    gz_action_t s1 = {.kind = GZ_ACTION_SAVE}, s2 = {.kind = GZ_ACTION_SAVE}, t = {.kind = GZ_ACTION_SET_TIMER};
    s1.u.save.records = &r1;
    s1.u.save.n_records = 1;
    s2.u.save.records = &r2;
    s2.u.save.n_records = 1;
    t.u.set_timer.timer_id = 5;
    setup(1, 1);
    gz_action_list_add_r(&list, &s1, GZ_RULE_TEST_ACTED);  /* 0 */
    gz_action_list_add_r(&list, &t, GZ_RULE_TEST_RELEASE); /* 1 */
    gz_action_list_add_r(&list, &s2, GZ_RULE_TEST_ACTED);  /* 2: merged into 0 */
    gz_action_list_add_r(&list, &t, GZ_RULE_TEST_ACTED);   /* 3 -> 2 */
    CHECK(gz_action_list_merge_saves(&list, 0, 3) == GZ_OK && list.count == 3);
    CHECK(recs[0].action == 1 && recs[1].action == 2 && recs[2].action == 1 && recs[3].action == 3);
    /* The composite drops action 1 (a timer of a closed slot). */
    gz_x_removed(&list, 1, GZ_RULE_TEST_ACTED);
    CHECK(recs[1].action == 0 && recs[1].verdict == GZ_V_DROPPED && recs[1].rule == GZ_RULE_TEST_ACTED);
    CHECK(recs[3].action == 2 && recs[0].action == 1);
}

static void test_invariants(void)
{
    /* A whole step: every invariant holds. */
    setup(1, 1);
    toy_step(0, 0);
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 0);
    /* Off: nothing to check, and nothing fails. */
    setup(0, 1);
    toy_step(1, 1);
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 0);
    /* 1: a refusal with no record (DG-T28's removed helper call). */
    setup(1, 1);
    toy_step(1, 0);
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 1);
    /* 1: one of two scopes passed over silently (M4: the decision point, not the step). */
    setup(1, 1);
    toy_step(0, 0);
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_b, 9); /* item 9: decided nothing */
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 1);
    /* ... and its waited record makes it whole. */
    gz_x_test_wait_waited(&list, NULL, 0, 100);
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 0);
    /* 6: a release without its gate. */
    setup(1, 1);
    toy_step(0, 1);
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 6);
    /* 4: a gate that ran fewer checks than registered. */
    setup(1, 1);
    gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_a, 0);
    gz_x_test_gate(&list, NULL, 0, 1);
    CHECK(gz_rule_gate_registered(GZ_RULE_TEST_GATE, 0) == 2 && gz_rule_gate_n_profiles(GZ_RULE_TEST_GATE) == 0);
    CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 4);
    /* 4, a gate with profiles (row 474): `ran` is compared with the count of
     * the profile the record names; another profile's count, or a profile the
     * gate does not have, never passes. The tree's area checked as explained. */
    {
        static const uint16_t tree_area[1] = {0x0002u};
        static const struct { uint64_t ran, profile; int want; } G[] = {
            {59, GZ_RULE_PROFILE_TREE_CHECKS_INTERIM, 0}, {73, GZ_RULE_PROFILE_TREE_CHECKS_D2, 0},
            {58, GZ_RULE_PROFILE_TREE_CHECKS_INTERIM, 4}, {72, GZ_RULE_PROFILE_TREE_CHECKS_D2, 4},
            {73, GZ_RULE_PROFILE_TREE_CHECKS_INTERIM, 4}, {59, GZ_RULE_PROFILE_TREE_CHECKS_D2, 4},
            {0, 0, 4}, {59, 0, 4}, {59, 3, 4}, {59, 0x101, 4},
        };
        CHECK(gz_rule_gate_n_profiles(GZ_RULE_TREE_CHECKS) == 2 && gz_rule_n_args(GZ_RULE_TREE_CHECKS) == 2);
        CHECK(gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_INTERIM) == 59);
        CHECK(gz_rule_gate_registered(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_D2) == 73);
        for (size_t g = 0; g < sizeof G / sizeof G[0]; g++) {
            setup(1, 1);
            gz_x_tree_checks(&list, scope_a, 0, G[g].ran, G[g].profile);
            CHECK(gz_x_check(&list, 0, tree_area, 1) == G[g].want);
        }
        /* And a gate's set is per rule: a check of one profile only. */
        CHECK(gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_INTERIM, GZ_RULE_TREE_C8_END_WINDOW));
        CHECK(!gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_D2, GZ_RULE_TREE_C8_END_WINDOW));
        CHECK(gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_D2, GZ_RULE_TREE_C2_PAYOUT_PATH));
        CHECK(!gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_INTERIM, GZ_RULE_TREE_C2_PAYOUT_PATH));
        CHECK(!gz_rule_gate_has(GZ_RULE_TREE_CHECKS, GZ_RULE_PROFILE_TREE_CHECKS_D2, GZ_RULE_TREE_CRYPTO));
    }
    /* 2: an action of an explained area on the legacy label, or NONE, or two labels. */
    {
        gz_action_t a = send(4);
        setup(1, 1);
        gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_a, 0);
        gz_action_list_add(&list, &a);
        CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 2);
        setup(1, 1);
        gz_x_visit(&list, 0x7e5cu, GZ_X_SCOPE_FACTORY, scope_a, 0);
        gz_action_list_add_r(&list, &a, GZ_RULE_NONE);
        CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 2);
        /* The same action at no decision point of an explained area passes (X0: legacy). */
        setup(1, 1);
        gz_action_list_add(&list, &a);
        CHECK(gz_x_check(&list, 0, areas, GZ_RULES_N_EXPLAINED) == 0);
    }
}

int main(void)
{
    test_helpers_same_reason_on_and_off();
    test_list_identical_on_and_off();
    test_acted_takes_the_visit();
    test_full_side_list_never_fails();
    test_moves_keep_indexes();
    test_invariants();
    return check_done();
}

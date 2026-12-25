/* DG-2 (docs/notes/diag-explain.md 6.3, 6.4) for the lobby tests: with
 * GZ_TEST_EXPLAIN set, each action list a test hands the engine carries a
 * side list (x_attach), checked before the list is dropped (x_scan_list):
 * the invariants of 6.3, and every `unready` and `leave` labelled with the
 * row of the reason it carries (spec/rules.md, section "lobby"). Without it
 * nothing is attached and the tests run as before. */
#ifndef GAZPACHO_TEST_X_LOBBY_H
#define GAZPACHO_TEST_X_LOBBY_H

#include "lobby_test.h"
#include <stdio.h>
#include <stdlib.h>

static int x_mode = -1;
static unsigned long x_steps, x_bad, x_unready[5], x_leave[4];

/* One side list per list kept at a time: a test's own list and the world's. */
static gz_explain_list_t *x_list_for(int which)
{
    static gz_explain_t r[2][4096];
    static gz_x_visit_t v[2][1024];
    static gz_explain_list_t x[2];
    gz_explain_list_init(&x[which], r[which], 4096, v[which], 1024);
    return &x[which];
}

static int x_on(void)
{
    if (x_mode < 0) x_mode = getenv("GZ_TEST_EXPLAIN") != NULL;
    return x_mode;
}

static void x_attach_n(gz_action_list_t *l, int which)
{
    if (x_on()) l->explain = x_list_for(which);
}

static void x_scan_list(const gz_action_list_t *l)
{
    size_t i, k;
    const gz_explain_list_t *x = l->explain;
    if (!x) return;
    x_steps++;
    if (gz_x_check(l, 0, NULL, 0) != 0) x_bad++;
    for (i = 0; i < l->count; i++) {
        gz_lobby_msg_t msg;
        uint16_t rule = 0, want;
        uint8_t sk = 0;
        if (l->slots[i].kind != GZ_ACTION_SEND || lt_send_decode(&l->slots[i], &msg) != GZ_DEC_OK) continue;
        if (msg.kind != GZ_KIND_UNREADY && msg.kind != GZ_KIND_LEAVE) continue;
        if (!msg.has_reason) { x_bad++; continue; }
        for (k = 0; k < x->count; k++)
            if (x->recs[k].action == i + 1 && x->recs[k].verdict == GZ_V_ACTED) {
                rule = x->recs[k].rule;
                sk = x->recs[k].scope_kind;
            }
        want = gz_lobby_rule_of_reason(msg.kind, msg.reason);
        if (!want || rule != want || gz_rule_wire_reason(rule) != msg.reason || gz_rule_area(rule) != 0x0001u ||
            sk != GZ_X_SCOPE_LOBBY) { x_bad++; continue; }
        if (msg.kind == GZ_KIND_UNREADY) x_unready[msg.reason]++;
        else x_leave[msg.reason]++;
    }
}

/* At the end of an explained run: no failure, and each reason in the masks
 * (bit r: reason r) seen at least once. */
static void x_report(unsigned unready_mask, unsigned leave_mask)
{
    unsigned r;
    if (!x_mode) return;
    printf("explained: %lu steps, %lu bad; unready", x_steps, x_bad);
    for (r = 1; r <= 4; r++) printf(" %u:%lu", r, x_unready[r]);
    printf("; leave");
    for (r = 1; r <= 3; r++) printf(" %u:%lu", r, x_leave[r]);
    printf("\n");
    CHECK(x_steps > 0 && x_bad == 0);
    for (r = 1; r <= 4; r++) CHECK(!(unready_mask >> r & 1) || x_unready[r] > 0);
    for (r = 1; r <= 3; r++) CHECK(!(leave_mask >> r & 1) || x_leave[r] > 0);
}

#endif

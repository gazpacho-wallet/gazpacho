/* SPDX-License-Identifier: MIT */
/* The lobby's exit_cost object (local-api.md 14.1; exit.md 5.10) with owner
 * decision OD-16 (b)'s display (terms.md 4.2a "The display", test 37): the
 * member's own figures at its planning rate and at 1, 10 and 50 sat/vB, the
 * receiving room with and without a reserve, and the plain sentences. Display
 * only. T1-4 (4 members, channel_sat 100,000, R = 0.1 sat/vB), whose figures
 * are the specs': C_leaf 0 / 2,337 / 11,737, its worst pin 11,680, leaving
 * alone with the commitment 137 / 15,306 / 78,186, room 100,000 and 97,663. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/api_json.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/terms.h"
#include "gazpacho/tree.h"
#include "api_lobby.h"

/* The solo worst pin sizes the host's commitment with GZ_EXIT_COST_COMMIT_MAX_HTLC payment outputs
 * (the pure tree core cannot see the channel's limit): never fewer than a channel can hold, so the
 * figure is never below the real one for any payment count (channel.md 7.5, L3). */
_Static_assert(GZ_EXIT_COST_COMMIT_MAX_HTLC >= 2u * GZ_CHE_MAX_EACH_WAY,
               "the exit-cost commitment must hold every payment output a channel allows");

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void t1_4(gz_terms_outer_t *t)
{
    memset(t, 0, sizeof *t);
    t->profile = 2;
    t->minimum = 4;
    t->target = 4;
    t->n_shapes = 1;
    t->shapes[0].max_members = 4; t->shapes[0].n_interior = 0; t->shapes[0].leaf_kind = 3;
    t->channel_sat = 100000;
    t->tree_feerate = 100;
}

/* What gzp_api_exit_cost_json is told of the opt-in host reserve; main's last part sets it. */
static int64_t RESERVE = GZP_RESERVE_NONE;

static int64_t num(const gz_json *o, const char *k)
{
    const gz_json *v = gz_json_get(o, k);
    return v && v->type == GZ_JSON_INT ? v->i : -1;
}

/* exit_cost as the lobby object writes it, parsed; NULL when it is null. */
static const gz_json *write_cost_form(gz_json_doc *doc, gz_jw *w, const gz_terms_outer_t *t, uint32_t r, uint32_t members,
                                     uint8_t form, int full)
{
    const gz_json *e;
    gz_jw_reset(w);
    gz_jw_obj(w);
    gzp_api_exit_cost_json(w, t, r, members, form, full, RESERVE);
    gz_jw_end_obj(w);
    CHECK(!w->err);
    gz_json_free(doc);
    memset(doc, 0, sizeof *doc);
    if (gz_json_parse((const uint8_t *)w->buf, w->len, doc) != 0) { CHECK(0); return NULL; }
    e = gz_json_get(doc->root, "exit_cost");
    CHECK(e != NULL);
    return e && e->type == GZ_JSON_OBJ ? e : NULL;
}

/* The leaf pair's object, as the lobby writes it until the switch (solo-6). */
static const gz_json *write_cost(gz_json_doc *doc, gz_jw *w, const gz_terms_outer_t *t, uint32_t r, uint32_t members, int full)
{
    return write_cost_form(doc, w, t, r, members, GZ_TREE_LEAF_FORM_PAIR, full);
}

int main(void)
{
    gz_terms_outer_t t;
    gz_json_doc doc;
    gz_jw w;
    const gz_json *e, *br, *row, *pl, *s;
    static const int64_t want_leaf[3] = {0, 2337, 11737}, want_leave[3] = {137, 15306, 78186};
    static const int64_t want_pinned[3] = {5138, 51306, 256426};
    static const int64_t want_rate[3] = {1000, 10000, 50000};
    size_t i;
    memset(&doc, 0, sizeof doc);
    gz_jw_init(&w);
    t1_4(&t);

    /* The lobby's own object at the member's planning rate, 10 sat/vB. */
    e = write_cost(&doc, &w, &t, 10000, 0, 1);
    CHECK(e != NULL);
    if (e) {
        /* the figures that were there before are unchanged (exit.md 5.10, max_exit_cost's) */
        CHECK(num(e, "at_end_date_sat") == 5100 && num(e, "leave_alone_sat") == 10626 && num(e, "worst_sat") == 10626);
        CHECK(num(e, "end_date_own_leaf_sat") == 2337 && num(e, "end_date_own_leaf_pinned_sat") == 11680);
        CHECK(num(e, "end_date_shared_sat") == 2337 && num(e, "shared_members") == 4);
        CHECK(num(e, "leave_now_sat") == 15306 && num(e, "leave_now_pinned_sat") == 51306);
        CHECK(num(e, "receiving_room_sat") == 100000 && num(e, "receiving_room_with_reserve_sat") == 97663);
        CHECK(num(e, "host_reserve_sat") == 0);                    /* OD-16 (b): none by default */
        CHECK(gz_json_get(e, "fees_paid_from") == NULL);          /* one name: 16.1's fee_paid_from */
        s = gz_json_get(e, "fee_paid_from");
        CHECK(s && s->type == GZ_JSON_STR && strcmp(s->s, "member") == 0);
        s = gz_json_get(e, "fees_can_change");
        CHECK(s && s->type == GZ_JSON_BOOL && s->i == 1);
        /* no fee estimate in the program yet: "now" is null, and says why */
        s = gz_json_get(e, "now");
        CHECK(s && s->type == GZ_JSON_NULL);
        s = gz_json_get(e, "now_missing");
        CHECK(s && s->type == GZ_JSON_STR && strcmp(s->s, "no_fee_estimate") == 0);
        /* 1, 10 and 50 sat/vB, the decision's columns */
        br = gz_json_get(e, "by_rate");
        CHECK(br && br->type == GZ_JSON_ARR && br->len == 3);
        for (i = 0, row = br ? br->child : NULL; row && i < 3; i++, row = row->next) {
            CHECK(num(row, "feerate") == want_rate[i]);
            CHECK(num(row, "end_date_own_leaf_sat") == want_leaf[i]);
            CHECK(num(row, "end_date_shared_sat") == want_leaf[i]);   /* T1-4's shared levels pay their own bump */
            CHECK(num(row, "leave_now_sat") == want_leave[i]);
            CHECK(num(row, "leave_now_pinned_sat") == want_pinned[i]);
        }
        CHECK(i == 3);
        /* the plain sentences carry the figures, who pays and that fees change, and the duty sentence */
        pl = gz_json_get(e, "plain");
        CHECK(pl && pl->type == GZ_JSON_ARR && pl->len == 5);
        if (pl && pl->len == 5) {
            CHECK(strstr(pl->child->s, "about 2,337 sats in fees at 10 sat/vB, taken from your payout") != NULL);
            CHECK(strstr(pl->child->s, "up to 11,680") != NULL);
            CHECK(strstr(pl->child->next->s, "up to 2,337 sats") != NULL);
            CHECK(strstr(pl->child->next->next->s, "about 15,306 sats at 10 sat/vB, up to 51,306 if someone deliberately delays it") != NULL);
            CHECK(strstr(pl->child->next->next->s, "Above about 1.1 sat/vB this needs coins of yours on chain; below that only the "
                                                   "final sweep is paid, from the swept amount itself.") != NULL);
            s = pl->child->next->next->next;
            CHECK(strstr(s->s, "they come from your own funds, and they change with the fee market") != NULL);
            CHECK(strstr(s->s, "up to 100,000 sats") != NULL && strstr(s->s, "it would be 97,663") != NULL);
            CHECK(strcmp(s->next->s, "If the host does its duty (moves you, or closes your channel itself before the end date), "
                                     "this costs you nothing.") == 0);
        }
    }

    /* At 1 sat/vB: nothing above the anchor-only rate at the end date; the room is whole both ways. */
    e = write_cost(&doc, &w, &t, 1000, 0, 1);
    CHECK(e && num(e, "end_date_own_leaf_sat") == 0 && num(e, "leave_now_sat") == 137);
    CHECK(e && num(e, "receiving_room_with_reserve_sat") == 100000 && num(e, "planning_feerate") == 1000);

    /* A rate that is not a whole sat/vB is said as one: 2.5 sat/vB. */
    e = write_cost(&doc, &w, &t, 2500, 0, 1);
    pl = e ? gz_json_get(e, "plain") : NULL;
    CHECK(pl && pl->child && strstr(pl->child->s, "at 2.5 sat/vB") != NULL);

    /* A list row: the old object only, no tree built. */
    e = write_cost(&doc, &w, &t, 10000, 0, 0);
    CHECK(e && num(e, "at_end_date_sat") == 5100 && !gz_json_get(e, "by_rate") && !gz_json_get(e, "plain"));

    /* Solo tree, piece 5 (exit.md 5.10a; SOLO-C of tools/spec-vectors.py): the same terms as a solo
     * factory. C_E is the channel payout's bump alone (2,337 at 10 sat/vB), the tree path two steps
     * (5,526; with the commitment and sweep 10,206), C_factory 3,235; the reserve's figure stays C_leaf. */
    e = write_cost_form(&doc, &w, &t, 10000, 0, GZ_TREE_LEAF_FORM_SOLO, 1);
    CHECK(e != NULL);
    if (e) {
        static const int64_t solo_shared[3] = {0, 3235, 17795}, solo_leave[3] = {137, 10206, 52566};
        CHECK(num(e, "at_end_date_sat") == 2337 && num(e, "leave_alone_sat") == 5526 && num(e, "worst_sat") == 5526);
        CHECK(num(e, "depth") == 2 && num(e, "host_prepaid_sat") == 34);
        /* the worst pin at the end date is the host's commitment competing for the channel output
         * (exit.md 6.4a step 3; D-solo5-5): 15,631 at 10 sat/vB, never the P2A pin's 11,337 */
        CHECK(num(e, "at_end_date_pinned_sat") == 15631 && num(e, "leave_alone_pinned_sat") == 23526);
        CHECK(num(e, "end_date_own_leaf_sat") == 2337 && num(e, "end_date_own_leaf_pinned_sat") == 15631);
        CHECK(num(e, "end_date_shared_sat") == 3235 && num(e, "shared_members") == 4);
        CHECK(num(e, "leave_now_sat") == 10206 && num(e, "leave_now_pinned_sat") == 28206);
        CHECK(num(e, "receiving_room_sat") == 100000 && num(e, "receiving_room_with_reserve_sat") == 97663);
        br = gz_json_get(e, "by_rate");
        CHECK(br && br->type == GZ_JSON_ARR && br->len == 3);
        for (i = 0, row = br ? br->child : NULL; row && i < 3; i++, row = row->next) {
            CHECK(num(row, "feerate") == want_rate[i] && num(row, "end_date_own_leaf_sat") == want_leaf[i]);
            CHECK(num(row, "end_date_shared_sat") == solo_shared[i] && num(row, "leave_now_sat") == solo_leave[i]);
        }
        CHECK(i == 3);
        pl = gz_json_get(e, "plain");
        CHECK(pl && pl->type == GZ_JSON_ARR && pl->len == 5);
        if (pl && pl->len == 5) {
            CHECK(strstr(pl->child->s, "about 2,337 sats in fees at 10 sat/vB, taken from your payout") != NULL);
            /* rule (iv) (exit.md 6.4a): a delay is waited out at no cost to the balance, or ended by the
             * person's choice, for at most a quarter of the payout (25,000 here) */
            CHECK(strstr(pl->child->s, "11,337") == NULL);
            CHECK(strstr(pl->child->s, "If someone deliberately delays it, you can wait at no cost to your balance, "
                                       "or choose to end the delay for up to 15,631 sats") != NULL);
            CHECK(strstr(pl->child->s, "you may pay at most 25,000 sats (a quarter of your payout)") != NULL);
            CHECK(strstr(pl->child->next->s, "up to 3,235 sats") != NULL);
            CHECK(strstr(pl->child->next->next->s, "about 10,206 sats at 10 sat/vB, up to 28,206") != NULL);
        }
    }
    /* At 50 sat/vB the commitment's pin (77,271) is above a quarter of the payout: the person cannot
     * end the delay, and the sentence says the payout waits instead of offering it. */
    e = write_cost_form(&doc, &w, &t, 50000, 0, GZ_TREE_LEAF_FORM_SOLO, 1);
    CHECK(e && num(e, "at_end_date_pinned_sat") == 77271 && num(e, "end_date_own_leaf_pinned_sat") == 77271);
    pl = e ? gz_json_get(e, "plain") : NULL;
    CHECK(pl && pl->type == GZ_JSON_ARR && pl->len == 5);
    if (pl && pl->len == 5) {
        CHECK(strstr(pl->child->s, "about 11,737 sats in fees at 50 sat/vB") != NULL);
        CHECK(strstr(pl->child->s, "If someone deliberately delays it, ending the delay could cost up to 77,271 sats, "
                                   "more than the 25,000 sats (a quarter of your payout) you may pay, so your payout "
                                   "waits for fees to fall, at no cost to your balance.") != NULL);
    }
    /* Beyond T1-4 (rev341a re-check 1, RM1): 23 members ([4, 3]) whose tree rate R is the member's r,
     * 10 sat/vB. The channel payout's own rate reaches r, yet the host's commitment still competes for
     * the channel output: 15,409 + 235 - 1,240 = 14,404, never C_E's 1,110. */
    t.minimum = 23; t.target = 23;
    t.shapes[0].max_members = 23; t.shapes[0].n_interior = 1; t.shapes[0].interior[0] = 4;
    t.tree_feerate = 10000;
    e = write_cost_form(&doc, &w, &t, 10000, 0, GZ_TREE_LEAF_FORM_SOLO, 1);
    CHECK(e && num(e, "shared_members") == 23);
    CHECK(e && num(e, "at_end_date_sat") == 1110 && num(e, "at_end_date_pinned_sat") == 14404);
    CHECK(e && num(e, "end_date_own_leaf_sat") == 1110 && num(e, "end_date_own_leaf_pinned_sat") == 14404);
    pl = e ? gz_json_get(e, "plain") : NULL;
    CHECK(pl && pl->type == GZ_JSON_ARR && pl->len == 5);
    if (pl && pl->len == 5)
        CHECK(strstr(pl->child->s, "or choose to end the delay for up to 14,404 sats") != NULL);
    /* and at R = r = 1 sat/vB: 1,651, where C_E is 0 */
    t.tree_feerate = 1000;
    e = write_cost_form(&doc, &w, &t, 1000, 0, GZ_TREE_LEAF_FORM_SOLO, 1);
    CHECK(e && num(e, "at_end_date_sat") == 0 && num(e, "at_end_date_pinned_sat") == 1651);
    pl = e ? gz_json_get(e, "plain") : NULL;
    CHECK(pl && pl->child && strstr(pl->child->s, "or choose to end the delay for up to 1,651 sats") != NULL);
    t1_4(&t);

    /* A list row for a solo factory: the old object only, with 5.10a's figures. */
    e = write_cost_form(&doc, &w, &t, 10000, 0, GZ_TREE_LEAF_FORM_SOLO, 0);
    CHECK(e && num(e, "at_end_date_sat") == 2337 && num(e, "leave_alone_sat") == 5526 && !gz_json_get(e, "by_rate"));
    /* An unknown form: null, nothing guessed. */
    gz_jw_reset(&w);
    gz_jw_obj(&w);
    gzp_api_exit_cost_json(&w, &t, 10000, 0, 2, 1, GZP_RESERVE_NONE);
    gz_jw_end_obj(&w);
    CHECK(!w.err && strstr(w.buf, "\"exit_cost\":null") != NULL);

    /* The opt-in host reserve (terms.md 4.2a, "The display"): what this seat's join declared, whatever the planning
     * rate is now, and the room it leaves; the host is told, and the person is told that. */
    t1_4(&t);
    {
        static const struct { int64_t reserve; uint32_t r; int64_t with; const char *says; } at[] = {
            {2337, 10000, 97663, "You require a host reserve of 2,337 sats, fixed when you join: you can receive up to 97,663 "
                                 "sats instead of 100,000"},
            {2337, 50000, 97663, "You require a host reserve of 2,337 sats"},      /* joined at 10 sat/vB, 50 now */
            /* D-hostres-3, a reserve of 0: said plainly, the host keeps nothing extra and the room is whole (rev450b) */
            {0, 1000, 100000, "You require a host reserve, fixed when you join. At the rate you planned for, collecting your "
                              "money costs nothing extra, so the reserve is 0 sats: the host keeps nothing extra, and you can "
                              "receive up to 100,000 sats, as without it. The host is told that you require it."},
            {50000, 10000, 50000, "You require a host reserve of 50,000 sats"},
        };
        for (i = 0; i < sizeof at / sizeof at[0]; i++) {
            RESERVE = at[i].reserve;
            e = write_cost(&doc, &w, &t, at[i].r, 0, 1);
            CHECK(e && num(e, "host_reserve_sat") == at[i].reserve && num(e, "receiving_room_sat") == 100000);
            CHECK(e && num(e, "receiving_room_with_reserve_sat") == at[i].with);
            s = e ? gz_json_get(e, "host_reserve_required") : NULL;
            CHECK(s && s->type == GZ_JSON_BOOL && s->i == 1);
            CHECK(strstr(w.buf, at[i].says) != NULL && strstr(w.buf, "The host is told that you require it") != NULL);
            CHECK(strstr(w.buf, "The host keeps no reserve") == NULL);
            /* at 0 nothing is "kept" or "lost", and no smaller room is claimed */
            if (!at[i].reserve) CHECK(strstr(w.buf, "sats instead of") == NULL && strstr(w.buf, "on its side of your channel") == NULL);
            else CHECK(strstr(w.buf, "so the host always has that much on its side of your channel") != NULL);
        }
        RESERVE = GZP_RESERVE_NONE;
        e = write_cost(&doc, &w, &t, 10000, 0, 1);
        s = e ? gz_json_get(e, "host_reserve_required") : NULL;
        CHECK(s && s->type == GZ_JSON_BOOL && s->i == 0 && num(e, "host_reserve_sat") == 0);
        CHECK(strstr(w.buf, "The host keeps no reserve") != NULL && strstr(w.buf, "The host is told") == NULL);
        s = e ? gz_json_get(e, "host_reserve_after_join") : NULL;
        CHECK(s && s->type == GZ_JSON_BOOL && s->i == 0);
        /* turned on after this seat's join: none is kept, and it says why and what would declare one (rev450d L2) */
        RESERVE = GZP_RESERVE_AFTER_JOIN;
        e = write_cost(&doc, &w, &t, 10000, 0, 1);
        s = e ? gz_json_get(e, "host_reserve_after_join") : NULL;
        CHECK(s && s->type == GZ_JSON_BOOL && s->i == 1);
        s = e ? gz_json_get(e, "host_reserve_required") : NULL;
        CHECK(s && s->type == GZ_JSON_BOOL && s->i == 0 && num(e, "host_reserve_sat") == 0);
        CHECK(strstr(w.buf, "You joined here before you required a host reserve, so the host keeps none in this channel") != NULL);
        CHECK(strstr(w.buf, "You can receive up to 100,000 sats. Only a new join declares a reserve") != NULL &&
              strstr(w.buf, "and join it again, it would be 97,663.") != NULL);
        CHECK(strstr(w.buf, "Require a host reserve") == NULL && strstr(w.buf, "The host keeps no reserve") == NULL);
        RESERVE = GZP_RESERVE_AFTER_JOIN_SHUT;                                    /* its lobby not open any more: no way back (rev450f N1) */
        e = write_cost(&doc, &w, &t, 10000, 0, 1);
        s = e ? gz_json_get(e, "host_reserve_after_join") : NULL;
        CHECK(s && s->type == GZ_JSON_BOOL && s->i == 1 && num(e, "host_reserve_sat") == 0);
        CHECK(strstr(w.buf, "You can receive up to 100,000 sats. Only a new join declares a reserve.\"") != NULL &&
              strstr(w.buf, "leave this lobby") == NULL);
        RESERVE = GZP_RESERVE_UNKNOWN;                                            /* no guess either way */
        e = write_cost(&doc, &w, &t, 10000, 0, 1);
        s = e ? gz_json_get(e, "host_reserve_sat") : NULL;
        CHECK(s && s->type == GZ_JSON_NULL);
        CHECK(strstr(w.buf, "The host keeps no reserve") == NULL && strstr(w.buf, "You require") == NULL);
        RESERVE = GZP_RESERVE_NONE;
    }

    /* No figure at all: null, as before. */
    t.n_shapes = 0;
    gz_jw_reset(&w);
    gz_jw_obj(&w);
    gzp_api_exit_cost_json(&w, &t, 10000, 0, GZ_TREE_LEAF_FORM_PAIR, 1, GZP_RESERVE_NONE);
    gzp_api_exit_cost_json(&w, NULL, 10000, 0, GZ_TREE_LEAF_FORM_PAIR, 1, GZP_RESERVE_NONE);
    gzp_api_exit_cost_json(&w, &t, 10000, 0, GZ_TREE_LEAF_FORM_SOLO, 1, GZP_RESERVE_NONE);
    gz_jw_end_obj(&w);
    CHECK(!w.err && strstr(w.buf, "\"exit_cost\":null") != NULL);

    gz_json_free(&doc);
    gz_jw_free(&w);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("program_exit_cost_json: ok\n");
    return 0;
}

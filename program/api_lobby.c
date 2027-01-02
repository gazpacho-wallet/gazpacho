/* SPDX-License-Identifier: MIT */
/* The local API's lobby, hosting, discovery, conditions, pause and signing
 * calls (W12): each acting call becomes the core's command (api_backend.h,
 * "acting calls"; docs/notes/view-objects.md section 6), and each read is
 * answered from the core's view objects (kinds 1, 2, 3, 7 and 10). The core
 * owns request ids and replays; this file never answers one from memory. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/sha.h>

#include "gazpacho/api_exit.h"
#include "gazpacho/api_json.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/lobby.h"
#include "gazpacho/node.h"
#include "gazpacho/terms.h"
#include "gazpacho/view.h"
#include "activity.h"
#include "api.h"
#include "api_lobby.h"
#include "disc.h"
#include "gazpacho/tree.h"

/* ---- reading a view object -------------------------------------------------- */

static int field(const gzp_view_obj_t *o, uint64_t type, gz_bytes_t *v)
{
    gz_bytes_t all;
    if (!o) return 0;
    all.data = o->bytes;
    all.len = o->len;
    return gz_rec_find(all, type, v) == 1;
}

static int f8(const gzp_view_obj_t *o, uint64_t type, int dflt)
{
    gz_bytes_t v;
    return field(o, type, &v) && v.len >= 1 ? v.data[0] : dflt;
}

static uint64_t f64(const gzp_view_obj_t *o, uint64_t type)
{
    gz_bytes_t v;
    return field(o, type, &v) && v.len == 8 ? gz_get_u64(v.data) : 0;
}

static void hex(const uint8_t *b, size_t n, char *out)
{
    static const char x[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = x[b[i] >> 4];
        out[2 * i + 1] = x[b[i] & 15];
    }
    out[2 * n] = 0;
}

static int unhex(const char *s, uint8_t *out, size_t n)
{
    if (!s || strlen(s) != 2 * n) return 0;
    for (size_t i = 0; i < n; i++) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            char c = s[2 * i + k];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else return 0;
        }
        out[i] = (uint8_t)v;
    }
    return 1;
}

static const gz_terms_policy_t *policy(void) { return gz_lobby_policy(); }

/* The outer rules and current values an object carries (kinds 2 and 3). */
typedef struct {
    gz_terms_outer_t o;
    gz_terms_current_t c;
    uint8_t od[32], cd[32];
    int ok;
} terms_t;

static void terms_of(const gzp_view_obj_t *obj, uint64_t f_outer, uint64_t f_current, terms_t *t)
{
    gz_bytes_t a, b;
    memset(t, 0, sizeof *t);
    if (!field(obj, f_outer, &a) || !field(obj, f_current, &b)) return;
    if (gz_terms_decode_outer(a.data, a.len, policy(), &t->o) != GZ_TERMS_OK) return;
    gz_terms_outer_digest(a.data, a.len, t->od);
    if (gz_terms_decode_current(b.data, b.len, &t->o, &t->c) != GZ_TERMS_OK) return;
    gz_terms_current_digest(b.data, b.len, t->cd);
    t->ok = 1;
}

static const char *adj_name(uint8_t type)
{
    switch (type) {
    case GZ_TT_JOINING_FEE: return "joining_fee_sat";
    case GZ_TT_FEE_BASE: return "fee_base_msat";
    case GZ_TT_FEE_PROP: return "fee_ppm";
    default: return NULL;
    }
}

static uint64_t current_value(const terms_t *t, uint8_t type)
{
    for (uint8_t i = 0; i < t->c.n_values; i++)
        if (t->c.val[i].type == type) return t->c.val[i].value;
    return 0;
}

/* terms (14.1): fingerprint, host, outer, ranges, current, derived. A
 * draft (15.1) is not signed yet: no fingerprint, signatures not checked. */
static void terms_any(gz_jw *w, const terms_t *t, int draft)
{
    char fp[65], dg[65], hk[67], shortfp[20];
    hex(t->od, 32, fp);
    hex(t->cd, 32, dg);
    hex(t->o.host_key, 33, hk);
    snprintf(shortfp, sizeof shortfp, "%.4s\xe2\x80\xa6%.4s", fp, fp + 60);
    gz_jw_obj(w);
    if (draft) {
        gz_jw_knull(w, "fingerprint");
        gz_jw_knull(w, "fingerprint_short");
    } else {
        gz_jw_kstr(w, "fingerprint", fp);
        gz_jw_kstr(w, "fingerprint_short", shortfp);
    }
    gz_jw_key(w, "host");
    gz_jw_obj(w);
    gz_jw_kstr(w, "key", hk);
    if (t->o.alias_len) {
        char al[40];
        memcpy(al, t->o.alias, t->o.alias_len);
        al[t->o.alias_len] = 0;
        gz_jw_text(w, "alias", al, "host", 64);
    } else {
        gz_jw_knull(w, "alias");
    }
    gz_jw_end_obj(w);
    gz_jw_kbool(w, "signatures_checked", !draft);
    gz_jw_key(w, "outer");
    gz_jw_obj(w);
    gz_jw_kstr(w, "chain", "signet");
    gz_jw_kstr(w, "profile", "standard");
    gz_jw_kint(w, "target", t->o.target);
    gz_jw_kint(w, "minimum", t->o.minimum);
    gz_jw_kint(w, "deadline_at", (int64_t)t->o.deadline);
    gz_jw_kstr(w, "on_shortfall", "cancel");
    gz_jw_kint(w, "ready_window_ms", t->o.ready_window_ms);
    gz_jw_kint(w, "signing_budget_ms", t->o.signing_budget_ms);
    gz_jw_kint(w, "step_timeout_ms", t->o.step_timeout_ms);
    gz_jw_kint(w, "lifetime_blocks", t->o.lifetime_blocks);
    gz_jw_kint(w, "winddown_blocks", t->o.winddown_blocks);
    gz_jw_kint(w, "channel_sat", (int64_t)t->o.channel_sat);
    gz_jw_kint(w, "tree_feerate_sat_per_kvb", t->o.tree_feerate);
    if (t->o.claim_delay)
        gz_jw_kint(w, "claim_delay_blocks", t->o.claim_delay);
    else
        gz_jw_knull(w, "claim_delay_blocks");
    gz_jw_kraw(w, "switches", "{\"names\":false,\"chat\":false,\"rule_requests\":false}");
    if (t->o.description_len) {
        char d[300];
        memcpy(d, t->o.description, t->o.description_len);
        d[t->o.description_len] = 0;
        gz_jw_text(w, "description", d, "host", 1000);
    } else {
        gz_jw_knull(w, "description");
    }
    gz_jw_end_obj(w);
    gz_jw_key(w, "ranges");
    gz_jw_obj(w);
    for (uint8_t i = 0; i < t->o.n_adj; i++) {
        const char *n = adj_name(t->o.adj[i].type);
        if (!n) continue;
        gz_jw_key(w, n);
        gz_jw_obj(w);
        gz_jw_kint(w, "min", (int64_t)t->o.adj[i].min);
        gz_jw_kint(w, "max", (int64_t)t->o.adj[i].max);
        gz_jw_end_obj(w);
    }
    gz_jw_end_obj(w);
    gz_jw_key(w, "current");
    gz_jw_obj(w);
    gz_jw_kint(w, "version", t->c.version);
    gz_jw_kstr(w, "digest", dg);
    gz_jw_key(w, "values");
    gz_jw_obj(w);
    for (uint8_t i = 0; i < t->c.n_values; i++) {
        const char *n = adj_name(t->c.val[i].type);
        if (n) gz_jw_kint(w, n, (int64_t)t->c.val[i].value);
    }
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    gz_jw_knull(w, "frozen");
    gz_jw_kraw(w, "reserved", "{\"receiving_room_fee_ppm\":null,\"joining_fee_chain_share\":null,"
                              "\"newcomer_seats_pct\":null,\"invitation_only\":null}");
    gz_jw_end_obj(w);
}

static void terms_json(gz_jw *w, const terms_t *t)
{
    terms_any(w, t, 0);
}

void gzp_api_draft_json(gz_jw *w, const gz_terms_outer_t *o, const gz_terms_current_t *c)
{
    terms_t t;
    uint8_t b[GZ_TERMS_CURRENT_MAX];
    size_t n;
    memset(&t, 0, sizeof t);
    t.o = *o;
    t.c = *c;
    t.ok = 1;
    n = gz_terms_encode_current(c, b, sizeof b);
    if (n) gz_terms_current_digest(b, n, t.cd);
    terms_any(w, &t, 1);
}

static const char *stage_name(int s)
{
    switch (s) {
    case GZ_LOBBY_OPEN: return "open";
    case GZ_LOBBY_READY_CHECK: return "ready_check";
    case GZ_LOBBY_SIGNING: return "signing";
    case GZ_LOBBY_FUNDING: return "funding";
    case GZ_LOBBY_ACTIVE: return "active";
    case GZ_LOBBY_CANCELLED: return "cancelled";
    case GZ_LOBBY_FAILED: return "failed";
    default: return "unknown";
    }
}

static const char *seat_name(int s)
{
    switch (s) {
    case GZ_VSEAT_JOINED: return "joined_not_ready";
    case GZ_VSEAT_READY: return "ready";
    case GZ_VSEAT_CHOSEN: return "chosen";
    case GZ_VSEAT_NOT_CHOSEN: return "not_chosen";
    case GZ_VSEAT_LEFT: return "left";
    case GZ_VSEAT_REMOVED: return "removed";
    case GZ_VSEAT_REFUSED_BY_HOST: return "refused_by_host";
    case GZ_VSEAT_JOINING: return "joining";
    case GZ_VSEAT_LOCKED: return "locked";
    case GZ_VSEAT_REFUSED: return "refused";
    default: return "none";
    }
}

/* you.outcome (local-api.md 14.1) by its name, from the core's code (view.h GZ_OUTCOME_*); a
 * leave's reason (messages.md 6.6: 1 conditions, 2 user, 3 host fault seen) as the interface
 * names it. A code this release does not name is "ended", as before. */
void gzp_api_outcome_json(gz_jw *w, const uint8_t *o)
{
    static const char *const names[] = {NULL, "refused_at_check", "aborted_before_signatures", "refused_by_host",
                                        "removed", "left", "cancelled", "not_unlocked_in_time", "not_chosen",
                                        "signing_unfinished", "abandoned", "dead", "started"};
    uint16_t reason = (uint16_t)((unsigned)o[1] << 8 | o[2]);
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", o[0] < sizeof names / sizeof names[0] && names[o[0]] ? names[o[0]] : "ended");
    if (o[0] == GZ_OUTCOME_LEFT && reason >= 1 && reason <= 3)
        gz_jw_kstr(w, "reason", reason == 1 ? "conditions_tightened" : reason == 2 ? "user" : "host_fault_seen");
    /* cancel reasons (messages.md 6.10) as 14.1 names them; 4 has no name there */
    if (o[0] == GZ_OUTCOME_CANCELLED && (reason == 1 || reason == 2 || reason == 3 || reason == 5))
        gz_jw_kstr(w, "reason", reason == 1 ? "deadline_below_minimum" : reason == 2 ? "host_choice"
                                : reason == 3 ? "signing_budget_spent" : "host_could_not_fund");
    /* an abandoned creation is still watched (safety-rule.md C11): never said to be over */
    if (o[0] == GZ_OUTCOME_ABANDONED) gz_jw_kbool(w, "still_watched", 1);
    gz_jw_end_obj(w);
}

static const char *fit_name(int c)
{
    return c == GZ_VFIT_FITS ? "fits" : c == GZ_VFIT_FITS_NOW_ONLY ? "fits_only_now" : "does_not_fit";
}

/* 1234567 as "1,234,567" (the plain sentences below). */
static void sats_text(uint64_t v, char out[32])
{
    char d[24];
    int n = snprintf(d, sizeof d, "%llu", (unsigned long long)v), i, j = 0;
    for (i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0) out[j++] = ',';
        out[j++] = d[i];
    }
    out[j] = 0;
}

/* A rate in sat/kvB as sat/vB: 100 is "0.1", 10000 is "10". */
static void rate_text(uint64_t kvb, char out[32])
{
    if (kvb % 1000 == 0) snprintf(out, 32, "%llu", (unsigned long long)(kvb / 1000));
    else {
        int n = snprintf(out, 32, "%llu.%03llu", (unsigned long long)(kvb / 1000), (unsigned long long)(kvb % 1000));
        while (n > 0 && out[n - 1] == '0') out[--n] = 0;
    }
}

/* One rate's figures (OD-16 (b); terms.md 4.2a "The display"). */
static void cost_rate_json(gz_jw *w, const gz_exit_cost_rate_t *x)
{
    gz_jw_obj(w);
    gz_jw_kint(w, "feerate", (int64_t)x->feerate);
    gz_jw_kint(w, "end_date_own_leaf_sat", (int64_t)x->leaf_sat);
    gz_jw_kint(w, "end_date_own_leaf_pinned_sat", (int64_t)x->leaf_pinned_sat);
    gz_jw_kint(w, "end_date_shared_sat", (int64_t)x->factory_sat);
    gz_jw_kint(w, "leave_now_sat", (int64_t)x->leave_now_sat);
    gz_jw_kint(w, "leave_now_pinned_sat", (int64_t)x->leave_now_pinned_sat);
    gz_jw_end_obj(w);
}

void gzp_api_exit_cost_json(gz_jw *w, const gz_terms_outer_t *o, uint32_t r, uint32_t members, uint8_t form, int full,
                            int64_t reserve)
{
    gz_exit_cost_t e;
    gz_tree_t *tree = NULL;
    gz_payouts_t *ps = NULL;
    gz_exit_cost_rate_t x[1 + GZ_EXIT_COST_FIXED_RATES];
    uint64_t rates[1 + GZ_EXIT_COST_FIXED_RATES];
    uint32_t used = 0;
    int have = 0;
    size_t i;
    if (!o || !gz_exit_cost_form(o, r, form, &e)) {
        gz_jw_knull(w, "exit_cost");
        return;
    }
    if (full) {
        /* OD-16 (b), 2026-12-13: display only; the tree is built with placeholder keys and dropped */
        rates[0] = e.planning_feerate;
        for (i = 0; i < GZ_EXIT_COST_FIXED_RATES; i++) rates[1 + i] = gz_exit_cost_fixed_rate(i);
        tree = malloc(sizeof *tree);
        ps = malloc(sizeof *ps);
        have = tree && ps && gz_exit_cost_rates_form(o, members, rates, 1 + GZ_EXIT_COST_FIXED_RATES, form, tree, ps, x, &used);
        free(tree);
        free(ps);
    }
    gz_jw_key(w, "exit_cost");
    gz_jw_obj(w);
    gz_jw_kint(w, "capacity_sat", (int64_t)e.capacity_sat);
    gz_jw_kint(w, "exit_fee_rate", e.exit_fee_rate);
    gz_jw_kint(w, "host_prepaid_sat", (int64_t)e.host_prepaid_sat);
    gz_jw_kint(w, "planning_feerate", (int64_t)e.planning_feerate);
    gz_jw_kint(w, "depth", e.depth);
    gz_jw_kint(w, "at_end_date_sat", (int64_t)e.at_end_date_sat);
    gz_jw_kint(w, "at_end_date_pinned_sat", (int64_t)e.at_end_date_pinned_sat);
    gz_jw_kint(w, "leave_alone_sat", (int64_t)e.leave_alone_sat);
    gz_jw_kint(w, "leave_alone_pinned_sat", (int64_t)e.leave_alone_pinned_sat);
    gz_jw_kint(w, "worst_sat", (int64_t)gz_exit_cost_worst(&e));
    gz_jw_kbool(w, "commitment_included", 0);
    if (have) {
        char a[32], b[32], c[32], rt[32], text[512];
        uint64_t with;
        /* OD-16 (b): the member's own figures at its planning rate, and at 1, 10 and 50 sat/vB */
        gz_jw_kint(w, "end_date_own_leaf_sat", (int64_t)x[0].leaf_sat);
        gz_jw_kint(w, "end_date_own_leaf_pinned_sat", (int64_t)x[0].leaf_pinned_sat);
        gz_jw_kint(w, "end_date_shared_sat", (int64_t)x[0].factory_sat);
        gz_jw_kint(w, "shared_members", used);
        gz_jw_kint(w, "leave_now_sat", (int64_t)x[0].leave_now_sat);
        gz_jw_kint(w, "leave_now_pinned_sat", (int64_t)x[0].leave_now_pinned_sat);
        gz_jw_kint(w, "receiving_room_sat", (int64_t)x[0].room_sat);
        /* with the declared reserve where there is one: fixed at the join, whatever the planning rate is now */
        with = reserve > 0 ? ((uint64_t)reserve < x[0].room_sat ? x[0].room_sat - (uint64_t)reserve : 0)
             : reserve == 0 ? x[0].room_sat : x[0].room_with_reserve_sat;
        gz_jw_kint(w, "receiving_room_with_reserve_sat", (int64_t)with);
        if (reserve == GZP_RESERVE_UNKNOWN) gz_jw_knull(w, "host_reserve_sat");
        else gz_jw_kint(w, "host_reserve_sat", reserve > 0 ? reserve : 0);   /* none by default (OD-16 (b)) */
        if (reserve == GZP_RESERVE_UNKNOWN) gz_jw_knull(w, "host_reserve_required");
        else gz_jw_kbool(w, "host_reserve_required", reserve >= 0);
        gz_jw_kbool(w, "host_reserve_after_join",
                    reserve == GZP_RESERVE_AFTER_JOIN || reserve == GZP_RESERVE_AFTER_JOIN_SHUT);   /* rev450d L2 */
        gz_jw_kstr(w, "fee_paid_from", "member");   /* 16.1's key (exit.fee_paid_from), one name */
        gz_jw_kbool(w, "fees_can_change", 1);
        gz_jw_key(w, "by_rate");
        gz_jw_arr(w);
        for (i = 1; i <= GZ_EXIT_COST_FIXED_RATES; i++) cost_rate_json(w, &x[i]);
        gz_jw_end_arr(w);
        gz_jw_knull(w, "now");                          /* no fee estimate in this program yet */
        gz_jw_kstr(w, "now_missing", "no_fee_estimate");
        gz_jw_key(w, "plain");
        gz_jw_arr(w);
        rate_text(x[0].feerate, rt);
        sats_text(x[0].leaf_sat, a);
        sats_text(x[0].leaf_pinned_sat, b);
        if (form == GZ_TREE_LEAF_FORM_SOLO) {
            /* exit.md 6.4a rule (iv): by itself the wallet never pays more than o(r) and a quarter of the
             * payout; a delay is waited out at no cost to the balance, or ended by the person's choice for
             * at most that quarter (the channel payout pays the member the channel output, channel_sat) */
            sats_text(x[0].room_sat / 4, c);
            if (x[0].leaf_pinned_sat <= x[0].room_sat / 4)
                snprintf(text, sizeof text, "If the host leaves your part of the factory alone until the end date, "
                         "collecting your money could cost you about %s sats in fees at %s sat/vB, taken from your payout. "
                         "If someone deliberately delays it, you can wait at no cost to your balance, or choose to end the "
                         "delay for up to %s sats; you may pay at most %s sats (a quarter of your payout).", a, rt, b, c);
            else
                snprintf(text, sizeof text, "If the host leaves your part of the factory alone until the end date, "
                         "collecting your money could cost you about %s sats in fees at %s sat/vB, taken from your payout. "
                         "If someone deliberately delays it, ending the delay could cost up to %s sats, more than the %s "
                         "sats (a quarter of your payout) you may pay, so your payout waits for fees to fall, at no cost "
                         "to your balance.", a, rt, b, c);
        } else
            snprintf(text, sizeof text, "If the host leaves your part of the factory alone until the end date, collecting "
                     "your money could cost you about %s sats in fees at %s sat/vB, taken from your payout (up to %s if "
                     "someone deliberately delays it).", a, rt, b);
        gz_jw_str(w, text);
        sats_text(x[0].factory_sat, a);
        snprintf(text, sizeof text, "If you alone have to push the shared levels above you, up to %s sats.", a);
        gz_jw_str(w, text);
        sats_text(x[0].leave_now_sat, a);
        sats_text(x[0].leave_now_pinned_sat, b);
        snprintf(text, sizeof text, "If you leave alone before the end date: about %s sats at %s sat/vB, up to %s if "
                 "someone deliberately delays it. Above about 1.1 sat/vB this needs coins of yours on chain; below "
                 "that only the final sweep is paid, from the swept amount itself.", a, rt, b);
        gz_jw_str(w, text);
        sats_text(with, a);
        sats_text(x[0].room_sat, c);
        if (reserve == 0)
            /* D-hostres-3: required, and nothing at the rate it was fixed at. Said plainly: the host keeps nothing
             * extra and the room is whole (rev450b) */
            snprintf(text, sizeof text, "You require a host reserve, fixed when you join. At the rate you planned for, "
                     "collecting your money costs nothing extra, so the reserve is 0 sats: the host keeps nothing "
                     "extra, and you can receive up to %s sats, as without it. The host is told that you require "
                     "it. Fees come from your own funds, and they change with the fee market.", c);
        else if (reserve > 0) {
            sats_text((uint64_t)reserve, b);
            snprintf(text, sizeof text, "You require a host reserve of %s sats, fixed when you join: you can receive up to "
                     "%s sats instead of %s, so the host always has that much on its side of your channel. The "
                     "host is told that you require it. Fees above it come from your own funds, and they change with the fee market.", b, a, c);
        } else if (reserve == GZP_RESERVE_AFTER_JOIN || reserve == GZP_RESERVE_AFTER_JOIN_SHUT) {
            /* the setting is on, and this seat's join was sent without it (4.2a: a seat keeps its join's value). The way
             * back is named only while there is one, the lobby open (rev450f N1) */
            int k = snprintf(text, sizeof text, "You joined here before you required a host reserve, so the host keeps none in "
                             "this channel: these fees come from your own funds, and they change with the fee market. You can "
                             "receive up to %s sats. Only a new join declares a reserve", c);
            if (k > 0 && (size_t)k < sizeof text) {
                if (reserve == GZP_RESERVE_AFTER_JOIN)
                    snprintf(text + k, sizeof text - (size_t)k, ": if you leave this lobby before its factory is signed and "
                             "join it again, it would be %s.", a);
                else
                    snprintf(text + k, sizeof text - (size_t)k, ".");
            }
        }
        else if (reserve == GZP_RESERVE_UNKNOWN)
            snprintf(text, sizeof text, "These fees come from your own funds, and they change with the fee market.");
        else
            snprintf(text, sizeof text, "The host keeps no reserve for these fees: they come from your own funds, and they "
                     "change with the fee market. You can receive up to %s sats; with a host reserve (Conditions, "
                     "\"Require a host reserve\") it would be %s.", c, a);
        gz_jw_str(w, text);
        gz_jw_str(w, "If the host does its duty (moves you, or closes your channel itself before the end date), this "
                     "costs you nothing.");
        gz_jw_end_arr(w);
    }
    gz_jw_end_obj(w);
}

static const char *term_name(uint8_t t)
{
    switch (t) {
    case GZ_TT_FIT_EXIT_COST: return "max_exit_cost_sat";
    case GZ_TT_FIT_HOST_RESERVE: return "host_reserve_sat";
    case GZ_TT_FIT_JOIN_RATE: return "min_host_rate_sat_per_kvb";
    case GZ_TT_FIT_CLAIM_DELAY: return "claim_delay_blocks";
    case GZ_TT_PROFILE: return "profile";
    case GZ_TT_MINIMUM: return "members";
    case GZ_TT_LIFETIME: return "lifetime_blocks";
    case GZ_TT_CHANNEL: return "channel_sat";
    case GZ_TT_FEERATE: return "tree_feerate_sat_per_kvb";
    default: return adj_name(t);
    }
}

static void fit_rows(gz_jw *w, int cls, uint8_t term, uint64_t yours, uint64_t offered, const terms_t *t);

/* fit (13.4), from GZ_VLB_FIT: the class, and the deciding term with both values. */
static void fit_json(gz_jw *w, const gzp_view_obj_t *o, const terms_t *t)
{
    gz_bytes_t v;
    int cls = GZ_VFIT_FITS;
    uint8_t term = 0;
    uint64_t yours = 0, offered = 0;
    if (field(o, GZ_VLB_FIT, &v) && v.len == 18) {
        cls = v.data[0];
        term = v.data[1];
        yours = gz_get_u64(v.data + 2);
        offered = gz_get_u64(v.data + 10);
    }
    fit_rows(w, cls, term, yours, offered, t);
}

static void fit_rows(gz_jw *w, int cls, uint8_t term, uint64_t yours, uint64_t offered, const terms_t *t)
{
    gz_jw_obj(w);
    gz_jw_kstr(w, "class", fit_name(cls));
    gz_jw_kstr(w, "compared_with", "whole_range");
    gz_jw_key(w, "rows");
    gz_jw_arr(w);
    if (term && term_name(term)) {
        gz_jw_obj(w);
        gz_jw_kstr(w, "term", term_name(term));
        gz_jw_kint(w, "offered", (int64_t)offered);
        gz_jw_kint(w, "yours", (int64_t)yours);
        gz_jw_kstr(w, "result", cls == GZ_VFIT_FITS_NOW_ONLY ? "fits_now_only" : "fails");
        /* terms.md 4.2a's words; offered 0: factories the setting does not apply to */
        if (term == GZ_TT_FIT_HOST_RESERVE)
            gz_jw_kstr(w, "plain", offered ? "the host reserve you require would take more than half your receiving room at "
                                             "your planning rate"
                                           : "the host reserve you require cannot be kept in this lobby's factories");
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_kint(w, "counted_from", t->ok ? t->o.minimum : 0);
    gz_jw_end_obj(w);
}

/* The saved copy's terms (activity.c): from the outer and current records as the entry holds them; the
 * current record alone (values moved) is shown against no outer rules, as its raw values. */
void gzp_api_terms_bytes_json(gz_jw *w, const uint8_t *outer, size_t outer_len, const uint8_t *current,
                              size_t current_len)
{
    terms_t t;
    memset(&t, 0, sizeof t);
    if (outer_len && gz_terms_decode_outer(outer, outer_len, policy(), &t.o) == GZ_TERMS_OK) {
        gz_terms_outer_digest(outer, outer_len, t.od);
        if (current_len && gz_terms_decode_current(current, current_len, &t.o, &t.c) == GZ_TERMS_OK) {
            gz_terms_current_digest(current, current_len, t.cd);
            t.ok = 1;
        }
    }
    if (t.ok) {
        terms_json(w, &t);
        return;
    }
    gz_jw_obj(w);                     /* not readable as terms now: the bytes, kept as they were */
    char *hx = malloc(2 * (outer_len + current_len) + 1);
    if (hx && outer_len) {
        hex(outer, outer_len, hx);
        gz_jw_kstr(w, "outer_hex", hx);
    }
    if (hx && current_len) {
        hex(current, current_len, hx);
        gz_jw_kstr(w, "current_hex", hx);
    }
    free(hx);
    gz_jw_end_obj(w);
}

void gzp_api_fit18_json(gz_jw *w, const uint8_t f[18], const uint8_t *outer, size_t outer_len)
{
    terms_t t;
    memset(&t, 0, sizeof t);
    if (outer_len && gz_terms_decode_outer(outer, outer_len, policy(), &t.o) == GZ_TERMS_OK) t.ok = 1;
    fit_rows(w, f[0], f[1], gz_get_u64(f + 2), gz_get_u64(f + 10), &t);
}

static void lobby_name(gz_jw *w, const terms_t *t)
{
    char d[300];
    size_t n = t->ok ? t->o.description_len : 0;
    /* The host's name for the lobby is the first line of its description. */
    if (n) memcpy(d, t->o.description, n);
    d[n] = 0;
    for (size_t i = 0; i < n; i++)
        if (d[i] == '\n') { d[i] = 0; break; }
    gz_jw_text(w, "name", n ? d : "A lobby", "host", 120);
}

/* factory_id (14.1, 15.3): the factory this lobby became, once it was signed (factories.h), else null. */
static void factory_id_json(gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, uint64_t f_fp)
{
    gz_bytes_t v;
    const gzp_fac_t *f;
    gzp_fac_ctx_t x;
    char id[GZ_LOCAL_ID_MAX + 8];
    if (!field(o, f_fp, &v) || v.len != 32 || !(f = gzp_facs_find(&a->facs, v.data))) {
        gz_jw_knull(w, "factory_id");
        return;
    }
    gzp_api_fac_ctx(a, &x);
    gzp_fac_id(&x, f, id, sizeof id);
    gz_jw_kstr(w, "factory_id", id);
}

/* A seat's declared reserve; none with the setting on now: it was turned on after the join. */
static int64_t seat_reserve(gzp_api_t *a, const gzp_view_obj_t *o)
{
    gz_bytes_t v;
    if (field(o, GZ_VLB_HOST_RESERVE, &v) && v.len == 8) return (int64_t)gz_get_u64(v.data);
    if (f8(o, GZ_VLB_SEAT, GZ_VSEAT_NONE) == GZ_VSEAT_NONE || !gzp_api_require_host_reserve(a)) return GZP_RESERVE_NONE;
    return f8(o, GZ_VLB_STAGE, GZ_LOBBY_ACTIVE) == GZ_LOBBY_OPEN ? GZP_RESERVE_AFTER_JOIN : GZP_RESERVE_AFTER_JOIN_SHUT;
}

int64_t gzp_api_lobby_reserve(gzp_api_t *a, const uint8_t scope[32])
{
    gz_bytes_t v;
    for (size_t i = 0; i < a->view.n; i++) {
        const gzp_view_obj_t *o = &a->view.obj[i];
        if (o->kind != GZ_VIEW_LOBBY || !field(o, GZ_VLB_FINGERPRINT, &v) || v.len != 32 || memcmp(v.data, scope, 32) != 0)
            continue;
        if (field(o, GZ_VLB_SEEN, &v)) return GZP_RESERVE_UNKNOWN;
        return seat_reserve(a, o);
    }
    return GZP_RESERVE_UNKNOWN;
}

/* The host reserve in a lobby's own object: its seat's, or the one a join of a lobby only seen would declare. */
static int64_t lobby_reserve(gzp_api_t *a, const gzp_view_obj_t *o, const terms_t *t)
{
    gz_bytes_t v;
    uint64_t sat, cap;
    if (!field(o, GZ_VLB_SEEN, &v)) return seat_reserve(a, o);
    if (field(o, GZ_VLB_HOST_RESERVE, &v) && v.len == 8) return (int64_t)gz_get_u64(v.data);
    if (!t->ok || !gzp_api_require_host_reserve(a)) return GZP_RESERVE_NONE;
    return gz_lobby_host_reserve(&t->o, gzp_api_planning_feerate(a), &sat, &cap) ? (int64_t)sat : GZP_RESERVE_NONE;
}

/* A member's lobby (14.1), kind 2: a joined one, or one a query saw. `row`:
 * the shorter form of a list. */
void gzp_api_lobby_json(gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, int row)
{
    terms_t t;
    gz_bytes_t v;
    char hk[67], fp[65];
    int seat = f8(o, GZ_VLB_SEAT, GZ_VSEAT_NONE), stage = f8(o, GZ_VLB_STAGE, 0);
    terms_of(o, GZ_VLB_OUTER, GZ_VLB_CURRENT, &t);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", o->id);
    if (field(o, GZ_VLB_FINGERPRINT, &v) && v.len == 32) {
        hex(v.data, 32, fp);
        gz_jw_kstr(w, "fingerprint", fp);
    }
    lobby_name(w, &t);
    gz_jw_key(w, "host");
    gz_jw_obj(w);
    if (field(o, GZ_VLB_HOST_KEY, &v) && v.len == 33) {
        hex(v.data, 33, hk);
        gz_jw_kstr(w, "key", hk);
    }
    gz_jw_knull(w, "alias");
    if (field(o, GZ_VLB_HOST_ADDRESS, &v) && v.len < 80) {
        char ad[80];
        memcpy(ad, v.data, v.len);
        ad[v.len] = 0;
        gz_jw_kstr(w, "address", ad);
    }
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "source", "direct_query");
    gz_jw_kstr(w, "stage", stage_name(stage));
    if (t.ok && !row) {
        gz_jw_key(w, "terms");
        terms_json(w, &t);
    }
    gz_jw_key(w, "fit");
    fit_json(w, o, &t);
    gz_jw_key(w, "start_rule");
    gz_jw_obj(w);
    gz_jw_kint(w, "target", t.ok ? t.o.target : 0);
    gz_jw_kint(w, "minimum", t.ok ? t.o.minimum : 0);
    gz_jw_kstr(w, "on_shortfall", "cancel");
    gz_jw_end_obj(w);
    /* A member learns the counts from lobby_status (not in P6a's view): none. */
    gz_jw_kraw(w, "counts", "{\"joined\":null,\"ready\":null}");
    gz_jw_key(w, "you");
    gz_jw_obj(w);
    gz_jw_kstr(w, "seat", seat_name(seat));
    gz_jw_kbool(w, "counted", seat == GZ_VSEAT_READY && !field(o, GZ_VLB_LOCKED_SINCE, &v));
    /* you.gate (14.1; 14.3 MUST 4): the gate as the core holds it; null with no seat. */
    if (seat != GZ_VSEAT_NONE && field(o, GZ_VLB_GATE, &v) && (v.len == 10 || v.len == 42)) {
        char dg[65];
        gz_jw_key(w, "gate");
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", v.data[0] == GZ_GATE_NONE ? "none" : v.data[0] == GZ_GATE_NODE ? "node" : "per_lobby");
        gz_jw_kstr(w, "state", v.data[1] ? "open" : "closed");
        if (v.len == 42) {
            hex(v.data + 10, 32, dg);
            gz_jw_kstr(w, "opened_for_digest", dg);
        } else {
            gz_jw_knull(w, "opened_for_digest");
        }
        gz_jw_kint(w, "since_at", (int64_t)(gz_get_u64(v.data + 2) / 1000));
        gz_jw_end_obj(w);
    } else {
        gz_jw_knull(w, "gate");
    }
    if (field(o, GZ_VLB_OUTCOME, &v) && v.len == 3) {
        gz_jw_key(w, "outcome");
        gzp_api_outcome_json(w, v.data);
    }
    else gz_jw_knull(w, "outcome");
    gz_jw_end_obj(w);
    if (row) {
        gz_jw_kint(w, "channel_sat", t.ok ? (int64_t)t.o.channel_sat : 0);
        gz_jw_kint(w, "joining_fee_sat", t.ok ? (int64_t)current_value(&t, GZ_TT_JOINING_FEE) : 0);
        gz_jw_kint(w, "exit_blocks", t.ok ? (int64_t)t.o.winddown_blocks * 2 : 0);
    } else {
        gz_jw_knull(w, "round");
        gz_jw_knull(w, "funding");
        factory_id_json(a, w, o, GZ_VLB_FINGERPRINT);
        gz_jw_knull(w, "terms_change");
    }
    /* exit.md 5.10 (S3): shown before joining, at the member's own planning rate; null unless
     * this node signs these terms as design 2, so no end-date payout is shown for a tree that
     * pays nobody at the end date (INTERIM, rev2nd194 M1). The leaf pair's figures until the
     * switch: solo-6 passes GZ_TREE_LEAF_FORM_SOLO here when new proposals become solo trees
     * (exit.md 5.10a; the order rule, D-solospec-12). */
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 32, gazpacho-test-solo alone: this program's new proposals are solo trees, so the cost
     * shown before joining is the solo tree's (exit.md 5.10a) */
    gzp_api_exit_cost_json(w, t.ok && gz_tree_member_profile(&t.o) == GZ_TREE_PROFILE_D2 ? &t.o : NULL,
                           gzp_api_planning_feerate(a), 0, GZ_TREE_LEAF_FORM_SOLO, !row, lobby_reserve(a, o, &t));
#else
    gzp_api_exit_cost_json(w, t.ok && gz_tree_member_profile(&t.o) == GZ_TREE_PROFILE_D2 ? &t.o : NULL,
                           gzp_api_planning_feerate(a), 0, GZ_TREE_LEAF_FORM_PAIR, !row, lobby_reserve(a, o, &t));
#endif
    if (a->answer_replayed) gz_jw_kbool(w, "replayed", 1);
    gz_jw_end_obj(w);
}

/* A seat id, local to the host's program: 16 hex of the key's SHA-256. */
static void seat_id(const uint8_t key[33], char out[17])
{
    uint8_t d[32];
    SHA256(key, 33, d);
    hex(d, 8, out);
}

/* A hosted lobby (15.3), kind 3. */
void gzp_api_host_lobby_json(gzp_api_t *a, gz_jw *w, const gzp_view_obj_t *o, int row)
{
    terms_t t;
    gz_bytes_t v, s;
    char fp[65];
    int stage = f8(o, GZ_VHL_STAGE, 0), joined = 0, ready = 0, locked = 0, refused = 0;
    uint64_t aside = f64(o, GZ_VHL_SET_ASIDE);
    (void)a;
    terms_of(o, GZ_VHL_OUTER, GZ_VHL_CURRENT, &t);
    if (field(o, GZ_VHL_COUNTS, &v) && v.len == 8) {
        joined = gz_get_u16(v.data);
        ready = gz_get_u16(v.data + 2);
        locked = gz_get_u16(v.data + 4);
        refused = gz_get_u16(v.data + 6);
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", o->id);
    if (field(o, GZ_VHL_FINGERPRINT, &v) && v.len == 32) {
        hex(v.data, 32, fp);
        gz_jw_kstr(w, "fingerprint", fp);
    }
    lobby_name(w, &t);
    gz_jw_kstr(w, "stage", stage_name(stage));
    /* discovery (disc.h; local-api.md 21): its listing's state, or null */
    if (field(o, GZ_VHL_FINGERPRINT, &v) && v.len == 32) gz_jw_kstr(w, "listing", gzp_disc_listed_state(a->disc, v.data));
    if (t.ok) {
        gz_jw_key(w, "terms");
        terms_json(w, &t);
    }
    gz_jw_key(w, "counts");
    gz_jw_obj(w);
    gz_jw_kint(w, "joined", joined);
    gz_jw_kint(w, "ready", ready);
    gz_jw_kint(w, "locked", locked);
    gz_jw_kint(w, "refused", refused);
    gz_jw_end_obj(w);
    {
        int paused = f8(o, GZ_VHL_PAUSED, 0) == 1;
        int can = stage == GZ_LOBBY_OPEN && t.ok && ready >= t.o.minimum && !paused;
        gz_jw_kbool(w, "can_start_now", can);
        gz_jw_key(w, "start_blocked_by");
        gz_jw_arr(w);
        if (stage != GZ_LOBBY_OPEN) gz_jw_str(w, "not_open");
        else if (paused) gz_jw_str(w, "paused");
        else if (!t.ok || ready < t.o.minimum) gz_jw_str(w, "below_minimum");
        gz_jw_end_arr(w);
    }
    gz_jw_key(w, "funding");
    gz_jw_obj(w);
    gz_jw_kint(w, "needed_at_minimum_sat", (int64_t)aside);
    gz_jw_kint(w, "needed_at_target_sat", (int64_t)aside);
    gz_jw_kint(w, "set_aside_sat", (int64_t)aside);
    gz_jw_kint(w, "wallet_free_sat", 0);
    gz_jw_end_obj(w);
    if (!row) {
        gz_jw_key(w, "seats");
        gz_jw_arr(w);
        if (field(o, GZ_VHL_SEATS, &s))
            for (size_t k = 0; k + GZ_VHL_SEAT_LEN <= s.len; k += GZ_VHL_SEAT_LEN) {
                const uint8_t *e = s.data + k;
                char sid[17], nm[32];
                seat_id(e, sid);
                snprintf(nm, sizeof nm, "Seat %.4s", sid);
                gz_jw_obj(w);
                gz_jw_kstr(w, "seat", sid);
                gz_jw_text(w, "name", nm, "you", 64);
                gz_jw_kstr(w, "state", seat_name(e[33]));
                gz_jw_kbool(w, "can_remove", stage == GZ_LOBBY_OPEN && (e[33] == GZ_VSEAT_JOINED || e[33] == GZ_VSEAT_READY ||
                                                                        e[33] == GZ_VSEAT_LOCKED));
                gz_jw_end_obj(w);
            }
        gz_jw_end_arr(w);
        gz_jw_knull(w, "standby");
        gz_jw_knull(w, "round");
        gz_jw_knull(w, "funding_tx");
        factory_id_json(a, w, o, GZ_VHL_FINGERPRINT);
    }
    if (a->answer_replayed) gz_jw_kbool(w, "replayed", 1);
    gz_jw_end_obj(w);
}

/* ---- finding objects -------------------------------------------------------- */

const gzp_view_obj_t *gzp_api_find(gzp_api_t *a, uint32_t kind, const char *id)
{
    return id ? gzp_view_find(&a->view, kind, id) : NULL;
}

/* The scope (fingerprint) a lobby's local id names, from its view object. */
int gzp_api_scope_of(gzp_api_t *a, const char *id, int host, uint8_t scope[32], const gzp_view_obj_t **obj)
{
    const gzp_view_obj_t *o = gzp_api_find(a, host ? GZ_VIEW_HOST_LOBBY : GZ_VIEW_LOBBY, id);
    gz_bytes_t v;
    if (obj) *obj = o;
    if (!o || !field(o, host ? GZ_VHL_FINGERPRINT : GZ_VLB_FINGERPRINT, &v) || v.len != 32) return 0;
    memcpy(scope, v.data, 32);
    return 1;
}

/* The factory object of a factory id, or of its lobby's. The node names the object by the lobby's local id (exitslot.c);
 * GET /factories lists that factory as "fac_" and the rest of it (factories.c), the id a person's Leave alone carries. */
static const gzp_view_obj_t *factory_of(gzp_api_t *a, const char *id)
{
    const gzp_view_obj_t *o = gzp_api_find(a, GZ_VIEW_FACTORY, id);
    char lob[GZ_LOCAL_ID_MAX + 1];
    if (o || !id || strncmp(id, "fac_", 4) != 0 || strlen(id) > GZ_LOCAL_ID_MAX) return o;
    snprintf(lob, sizeof lob, "lob_%s", id + 4);
    return gzp_api_find(a, GZ_VIEW_FACTORY, lob);
}

int gzp_api_factory_scope(gzp_api_t *a, const char *id, uint8_t scope[32])
{
    const gzp_view_obj_t *o = factory_of(a, id);
    gz_bytes_t v;
    if (!o || !field(o, GZ_VFA_FINGERPRINT, &v) || v.len != 32) return 0;
    memcpy(scope, v.data, 32);
    return 1;
}

/* The names come from the API's list (api_exit.h), indexed by the engine's
 * numbers; these say the numbers still agree, so neither list can drift. */
_Static_assert(GZ_VFA_KIND_TREE == GZ_API_XK_TREE && GZ_VFA_KIND_LEAF_KICKOFF == GZ_API_XK_LEAF_KICKOFF &&
               GZ_VFA_KIND_LEAF == GZ_API_XK_LEAF && GZ_VFA_KIND_CHANNEL == GZ_API_XK_CHANNEL &&
               GZ_VFA_KIND_SWEEP == GZ_API_XK_SWEEP, "step kinds: view.h and api_exit.h differ");
_Static_assert(GZ_XE_ST_PENDING == GZ_API_XS_PENDING && GZ_XE_ST_WAITING == GZ_API_XS_WAITING &&
               GZ_XE_ST_DUE == GZ_API_XS_DUE && GZ_XE_ST_SENT == GZ_API_XS_SENT &&
               GZ_XE_ST_CONFIRMED == GZ_API_XS_CONFIRMED && GZ_XE_ST_BURIED == GZ_API_XS_BURIED,
               "step states: exit_engine.h and api_exit.h differ");
_Static_assert(GZ_XE_END_TREE_PATH_DONE == GZ_API_XE_TREE_PATH_DONE && GZ_XE_END_HOST_TIMEOUT == GZ_API_XE_HOST_TIMEOUT &&
               GZ_XE_END_UNEXPLAINED == GZ_API_XE_UNEXPLAINED && GZ_XE_END_HOST_RECOVERED == GZ_API_XE_HOST_RECOVERED &&
               GZ_XE_END_FUNDING_SPENT == GZ_API_XE_FUNDING_SPENT, "ended_how: exit_engine.h and api_exit.h differ");
_Static_assert(GZ_XE_END_ALL_SIGNED_CLOSE == GZ_API_XE_ALL_SIGNED_CLOSE && GZ_XE_END_MOVED == GZ_API_XE_MOVED &&
               GZ_XE_END_LEFT_ALONE == GZ_API_XE_LEFT_ALONE && GZ_XE_END_FORCED_BY_HOST == GZ_API_XE_FORCED_BY_HOST &&
               GZ_XE_END_PAID_AT_END_DATE == GZ_API_XE_PAID_AT_END_DATE && GZ_XE_END_DISTRIBUTION == GZ_API_XE_DISTRIBUTION &&
               GZ_XE_END_HOST_AFTER_END == GZ_API_XE_HOST_AFTER_END && GZ_XE_END_PENALTY_TAKEN == GZ_API_XE_PENALTY_TAKEN &&
               GZ_XE_END_VOID_FUNDING == GZ_API_XE_VOID_FUNDING && GZ_XE_END_MIXED == GZ_API_XE_MIXED,
               "ended_how (design 2): exit_engine.h and api_exit.h differ");
/* ... and a value added to the engine is added to the list too (second review of #198, R2-M1); a value
 * added without moving its *_LAST (GZ_XE_END_MAX) is caught by tests/web/check_static.py, which reads every define. */
_Static_assert(GZ_VFA_KIND_LAST + 1 == GZ_API_XK_N, "a step kind was added to view.h but not to api_exit.h");
_Static_assert(GZ_XE_ST_LAST + 1 == GZ_API_XS_N, "a step state was added to exit_engine.h but not to api_exit.h");
_Static_assert(GZ_XE_END_MAX + 1 == GZ_API_XE_N, "an ended_how was added to exit_engine.h but not to api_exit.h");

int gzp_api_exit_progress_json(gzp_api_t *a, gz_jw *w, const char *id)
{
    const gzp_view_obj_t *o = factory_of(a, id);
    gz_bytes_t v, st;
    int state;
    if (!o || !field(o, GZ_VFA_EXIT, &v) || v.len != 1) return 404;
    state = v.data[0];
    gz_jw_obj(w);
    if (state == GZ_VFA_EXIT_READY) {
        gz_jw_knull(w, "exit_progress");
        gz_jw_end_obj(w);
        return 200;
    }
    gz_jw_key(w, "exit_progress");
    gz_jw_obj(w);
    if (field(o, GZ_VFA_EXIT_STARTED, &v) && v.len == 4) gz_jw_kint(w, "started_height", gz_get_u32(v.data));
    else gz_jw_knull(w, "started_height");
    gz_jw_knull(w, "amount_sat");             /* the tree half: nothing of the member's to take out (Slice 1.5) */
    if (field(o, GZ_VFA_EXIT_FEE_SO_FAR, &v) && v.len == 8) gz_jw_kint(w, "fee_sat_so_far", (int64_t)gz_get_u64(v.data));
    if (field(o, GZ_VFA_EXIT_BLOCKS_LEFT, &v) && v.len == 4) gz_jw_kint(w, "blocks_left", gz_get_u32(v.data));
    else gz_jw_kint(w, "blocks_left", 0);
    gz_jw_key(w, "steps");
    gz_jw_arr(w);
    if (field(o, GZ_VFA_EXIT_STEPS, &st) && st.len % 34 == 0) {
        for (size_t i = 0; i < st.len / 34; i++) {
            const uint8_t *s = st.data + i * 34;
            uint8_t disp[32];
            char tx[65];
            for (int k = 0; k < 32; k++) disp[k] = s[2 + 31 - k];   /* txids are shown reversed (display order) */
            hex(disp, 32, tx);
            gz_jw_obj(w);
            gz_jw_kstr(w, "kind", gz_api_exit_name(gz_api_exit_kind, GZ_API_XK_N, s[0], "tree"));
            gz_jw_kstr(w, "state", gz_api_exit_name(gz_api_exit_state, GZ_API_XS_N, s[1], "pending"));
            gz_jw_kstr(w, "txid", tx);
            gz_jw_end_obj(w);
        }
    }
    gz_jw_end_arr(w);
    gz_jw_kbool(w, "done", state == GZ_VFA_EXIT_ENDED);
    if (field(o, GZ_VFA_EXIT_ENDED_HOW, &v) && v.len == 1) gz_jw_kstr(w, "ended_how", gz_api_exit_name(gz_api_exit_ended, GZ_API_XE_N, v.data[0], "unknown"));
    gz_jw_kbool(w, "at_risk", field(o, GZ_VFA_EXIT_AT_RISK, &v) && v.len == 1 && v.data[0]);
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
    return 200;
}

int gzp_api_parse_host(const char *s, uint8_t key[33], char *addr, size_t cap)
{
    const char *at = s ? strchr(s, '@') : NULL;
    char k[67];
    if (!at || at - s != 66 || strlen(at + 1) >= cap || !at[1]) return 0;
    memcpy(k, s, 66);
    k[66] = 0;
    if (!unhex(k, key, 33)) return 0;
    strcpy(addr, at + 1);
    return 1;
}

int gzp_api_unhex32(const char *s, uint8_t out[32]) { return unhex(s, out, 32); }

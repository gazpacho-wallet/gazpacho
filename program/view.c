/* SPDX-License-Identifier: MIT */
/* The program's view: see view.h. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/view.h"
#include "view.h"

static int printable_id(const uint8_t *p, size_t n)
{
    size_t i;
    if (n < 1 || n > GZP_VIEW_ID_MAX) return 0;
    for (i = 0; i < n; i++)
        if (p[i] < 33 || p[i] > 126) return 0;
    return 1;
}

static gzp_view_obj_t *find(gzp_view_t *v, uint32_t kind, const char *id)
{
    size_t i;
    for (i = 0; i < v->n; i++)
        if (v->obj[i].kind == kind && strcmp(v->obj[i].id, id) == 0) return &v->obj[i];
    return NULL;
}

int gzp_view_apply(gzp_view_t *v, uint32_t kind, const uint8_t *bytes, size_t len, char id_out[GZP_VIEW_ID_MAX + 1])
{
    gz_bytes_t all = {bytes, len}, f;
    char id[GZP_VIEW_ID_MAX + 1];
    uint64_t version = 0;
    int gone;
    gzp_view_obj_t *o;
    uint8_t *copy;
    if (gz_rec_find(all, GZ_VIEW_REC_ID, &f) != 1 || !printable_id(f.data, f.len)) {
        v->dropped++;
        return 0;
    }
    memcpy(id, f.data, f.len);
    id[f.len] = 0;
    if (gz_rec_find(all, GZ_VIEW_REC_VERSION, &f) == 1) {
        if (f.len != 8) {
            v->dropped++;
            return 0;
        }
        version = gz_get_u64(f.data);
    }
    gone = gz_rec_find(all, GZ_VIEW_REC_GONE, &f) == 1;
    o = find(v, kind, id);
    if (o && version && o->version && version <= o->version) return 0;   /* never older (node rule 8) */
    if (gone) {
        if (!o) return 0;
        free(o->bytes);
        *o = v->obj[--v->n];
        memset(&v->obj[v->n], 0, sizeof v->obj[v->n]);
        snprintf(id_out, GZP_VIEW_ID_MAX + 1, "%s", id);
        return 1;
    }
    if (!o) {
        if (v->n == GZP_VIEW_MAX) {
            v->dropped++;
            return 0;
        }
        o = &v->obj[v->n++];
        memset(o, 0, sizeof *o);
        o->kind = kind;
        memcpy(o->id, id, strlen(id) + 1);
    }
    copy = malloc(len ? len : 1);
    if (!copy) abort();
    memcpy(copy, bytes, len);
    free(o->bytes);
    o->bytes = copy;
    o->len = len;
    o->version = version;
    snprintf(id_out, GZP_VIEW_ID_MAX + 1, "%s", id);
    return 1;
}

const gzp_view_obj_t *gzp_view_find(const gzp_view_t *v, uint32_t kind, const char *id)
{
    return find((gzp_view_t *)v, kind, id);
}

void gzp_view_clear(gzp_view_t *v)
{
    size_t i;
    for (i = 0; i < v->n; i++) free(v->obj[i].bytes);
    memset(v->obj, 0, sizeof v->obj);
    v->n = 0;
}

const char *gzp_view_topic(uint32_t kind)
{
    switch (kind) {
    case GZ_VIEW_LOBBY: return "lobby";
    case GZ_VIEW_HOST_LOBBY: return "host_lobby";
    case GZ_VIEW_FACTORY: return "factory";
    case GZ_VIEW_WALLET: return "wallet";
    case GZ_VIEW_ACTIVITY: return "activity";
    default: return "status";      /* status, attention, doing, connection */
    }
}

int gzp_view_lobby_class(uint32_t kind)
{
    return kind == GZ_VIEW_LOBBY ? 1 : kind == GZ_VIEW_HOST_LOBBY ? 2 : 0;
}

/* ---- attention (local-api.md 11.4) ---------------------------------------- */

static const char *att_code(uint8_t code)
{
    switch (code) {
    case GZ_ATT_UNLOCK_TO_TAKE_PART: return "unlock_to_take_part";
    case GZ_ATT_LOBBY_LEFT_OUT: return "lobby_left_out";
    case GZ_ATT_MEMBER_REFUSED: return "member_refused";
    case GZ_ATT_HOST_FUNDS_SHORT: return "host_funds_short";
    case GZ_ATT_FUNDING_UNWATCHED: return "funding_unwatched";
    case GZ_ATT_WATCH_DROPPED: return "watch_dropped";
    case GZ_ATT_WATCH_BUDGET_FULL: return "watch_budget_full";
    case GZ_ATT_FUNDED_NOT_LIVE: return "funded_not_live";
    case GZ_ATT_GATE_FAILED: return "gate_failed";
    case GZ_ATT_EXIT_NOT_STARTED: return "exit_not_started";
    case GZ_ATT_RESTORED_CHANNEL_AT_RISK: return "restored_channel_at_risk";
    case GZ_ATT_CHANNEL_NOT_USABLE: return "channel_not_usable";
    case GZ_ATT_FORCING_ANNOUNCED: return "forcing_announced";

    case GZ_ATT_FUNDING_REORGANISED: return "funding_reorganised";
    case GZ_ATT_FUNDING_DOUBLE_SPENT: return "funding_double_spent";
    case GZ_ATT_FUNDING_UNGUARDED: return "funding_unguarded";
    case GZ_ATT_HOST_RECOVERY_UNSWEPT: return "host_recovery_unswept";
    default: return NULL;
    }
}

/* Codes whose item may name no lobby (round 4, ruling 3): an acked round whose lobby has ended, a dropped
 * lobby's slot gone. Every other code's item names its lobby, else it is left out (no_lobby). */
static int att_lobby_optional(uint8_t code)
{
    return code == GZ_ATT_FUNDING_UNWATCHED || code == GZ_ATT_WATCH_DROPPED || code == GZ_ATT_FUNDED_NOT_LIVE ||
           code == GZ_ATT_FUNDING_REORGANISED || code == GZ_ATT_FUNDING_DOUBLE_SPENT || code == GZ_ATT_FUNDING_UNGUARDED ||
           code == GZ_ATT_GATE_FAILED || code == GZ_ATT_EXIT_NOT_STARTED || code == GZ_ATT_HOST_RECOVERY_UNSWEPT ||
           code == GZ_ATT_RESTORED_CHANNEL_AT_RISK || code == GZ_ATT_CHANNEL_NOT_USABLE || code == GZ_ATT_FORCING_ANNOUNCED;
}

/* The lobby's role: its own view says it (kind 2 joined, kind 3 hosted);
 * without one, the codes that only one role raises. */
static const char *att_role(const gzp_view_t *v, gz_bytes_t all, const char *lobby, uint8_t code)
{
    gz_bytes_t f;
    if (gz_rec_find(all, GZ_VAT_ROLE, &f) == 1 && f.len == 1 && (f.data[0] == GZ_ROLE_JOINED || f.data[0] == GZ_ROLE_HOSTED))
        return f.data[0] == GZ_ROLE_HOSTED ? "hosted" : "joined";   /* the core's own word */
    if (gzp_view_find(v, GZ_VIEW_HOST_LOBBY, lobby)) return "hosted";
    if (gzp_view_find(v, GZ_VIEW_LOBBY, lobby)) return "joined";
    if (code == GZ_ATT_MEMBER_REFUSED || code == GZ_ATT_HOST_FUNDS_SHORT || code == GZ_ATT_HOST_RECOVERY_UNSWEPT) return "hosted";
    if (code == GZ_ATT_UNLOCK_TO_TAKE_PART) return "joined";
    return NULL;
}

typedef struct {
    const gzp_view_obj_t *o;
    uint64_t since;
    int rank;                                   /* its code's tier, ports/api/status.c's order; 6 for none */
} att_ref_t;

const char *gz_attention_tier(const char *code, int at_risk_override);   /* ports/api/status.c */
int gz_tier_rank(const char *tier);

/* An item left out of the list: counted, and named for the log. */
static void att_drop(gzp_attention_t *out, const char *id, const char *why)
{
    if (out->skipped < GZP_ATT_DROPPED_MAX)
        snprintf(out->dropped[out->skipped], sizeof out->dropped[out->skipped], "%s %s", id, why);
    out->skipped++;
}

/* Appends to the params being written, never past the buffer. */
#if defined(__GNUC__)
__attribute__((format(printf, 4, 5)))
#endif
static void ap(char *b, size_t cap, size_t *w, const char *fmt, ...)
{
    va_list a;
    int n;
    if (*w >= cap) return;
    va_start(a, fmt);
    n = vsnprintf(b + *w, cap - *w, fmt, a);
    va_end(a);
    if (n > 0) *w = *w + (size_t)n < cap ? *w + (size_t)n : cap;
}

static void hex33(const uint8_t *p, char out[67])
{
    static const char HX[] = "0123456789abcdef";
    for (int b = 0; b < 33; b++) { out[2 * b] = HX[p[b] >> 4]; out[2 * b + 1] = HX[p[b] & 15]; }
    out[66] = 0;
}

/* One item from its object: 1, and written at index k of `out` (out NULL: only checked), or 0 with *why. */
static int att_build(const gzp_view_t *v, const gzp_view_obj_t *o, gzp_attention_t *out, int k, const char **why)
{
    static char params[GZP_ATT_PARAMS_MAX];
    gz_bytes_t all = {o->bytes, o->len}, f;
    uint8_t code = gz_rec_find(all, GZ_VAT_CODE, &f) == 1 && f.len == 1 ? f.data[0] : 0;
    const char *name = att_code(code), *role = NULL;
    char lob[GZP_VIEW_ID_MAX + 1], hk[67];
    size_t w = 0, cap = sizeof params;
    int has_lobby = gz_rec_find(all, GZ_VAT_LOBBY, &f) == 1 && printable_id(f.data, f.len);
    if (!name) { *why = "unknown_code"; return 0; }
    if (!has_lobby && !att_lobby_optional(code)) { *why = "no_lobby"; return 0; }
    if (has_lobby) {
        memcpy(lob, f.data, f.len);                   /* a local copy: never read out while writing it */
        lob[f.len] = 0;
        role = att_role(v, all, lob, code);
        if (!role) { *why = "no_role"; return 0; }
        ap(params, cap, &w, "{\"lobby_id\":\"%s\",\"lobby_role\":\"%s\"", lob, role);
    } else
        ap(params, cap, &w, "{");
    if (code == GZ_ATT_HOST_FUNDS_SHORT) {
        gz_bytes_t nd, hv;
        if (gz_rec_find(all, GZ_VAT_NEED, &nd) != 1 || nd.len != 8 || gz_rec_find(all, GZ_VAT_HAVE, &hv) != 1 || hv.len != 8) {
            *why = "no_amounts";
            return 0;
        }
        ap(params, cap, &w, ",\"need_sat\":%llu,\"have_sat\":%llu", (unsigned long long)gz_get_u64(nd.data),
           (unsigned long long)gz_get_u64(hv.data));
    }
    if (code == GZ_ATT_MEMBER_REFUSED) {                 /* always with its count (review A of #107, L4) */
        if (gz_rec_find(all, GZ_VAT_COUNT, &f) != 1 || f.len != 2) { *why = "no_count"; return 0; }
        ap(params, cap, &w, ",\"count\":%u", (unsigned)gz_get_u16(f.data));
    }
    /* the watch budget's and the funding engine's items: the host key, and why a proposal was refused (11.4) */
    if (gz_rec_find(all, GZ_VAT_HOST_KEY, &f) == 1 && f.len == 33) {
        hex33(f.data, hk);
        ap(params, cap, &w, "%s\"host_key\":\"%s\"", w > 1 ? "," : "", hk);
    }
    if (code == GZ_ATT_WATCH_BUDGET_FULL && gz_rec_find(all, GZ_VAT_WHICH, &f) == 1 && f.len == 1 &&
        (f.data[0] == GZ_WHICH_ALL || f.data[0] == GZ_WHICH_ABANDONED))
        ap(params, cap, &w, "%s\"which\":\"%s\"", w > 1 ? "," : "", f.data[0] == GZ_WHICH_ALL ? "all" : "abandoned");
    /* funded_not_live (11.4): the funding txid (display order) and why; an item without both is left out */
    if (code == GZ_ATT_FUNDED_NOT_LIVE) {
        static const char *const whys[] = {NULL, "not_held", "left", "late"};
        static const char HX[] = "0123456789abcdef";
        char txid[65];
        gz_bytes_t y;
        if (gz_rec_find(all, GZ_VAT_FUNDING_TXID, &f) != 1 || f.len != 32 || gz_rec_find(all, GZ_VAT_WHY, &y) != 1 ||
            y.len != 1 || y.data[0] < 1 || y.data[0] > 3) {
            *why = "no_funding";
            return 0;
        }
        for (int b = 0; b < 32; b++) { txid[2 * b] = HX[f.data[31 - b] >> 4]; txid[2 * b + 1] = HX[f.data[31 - b] & 15]; }
        txid[64] = 0;
        ap(params, cap, &w, "%s\"funding_txid\":\"%s\",\"why\":\"%s\"", w > 1 ? "," : "", txid, whys[y.data[0]]);
    }
    /* gate_failed (11.4): the factory's id when the core kept one */
    if ((code == GZ_ATT_GATE_FAILED || code == GZ_ATT_EXIT_NOT_STARTED || code == GZ_ATT_RESTORED_CHANNEL_AT_RISK ||
         code == GZ_ATT_CHANNEL_NOT_USABLE || code == GZ_ATT_FORCING_ANNOUNCED) &&
        gz_rec_find(all, GZ_VAT_FACTORY_ID, &f) == 1 && printable_id(f.data, f.len))
        ap(params, cap, &w, "%s\"factory_id\":\"%.*s\"", w > 1 ? "," : "", (int)f.len, (const char *)f.data);
    /* channel_not_usable (11.4): and why; an item without its reason is left out */
    if (code == GZ_ATT_CHANNEL_NOT_USABLE) {
        static const char *const whys[] = {NULL, "restored", "other_side", "unguarded", "no_address", "not_bound"};
        if (gz_rec_find(all, GZ_VAT_WHY, &f) != 1 || f.len != 1 || f.data[0] < 1 || f.data[0] >= sizeof whys / sizeof whys[0]) {
            *why = "no_reason";
            return 0;
        }
        ap(params, cap, &w, "%s\"why\":\"%s\"", w > 1 ? "," : "", whys[f.data[0]]);
    }
    /* forcing_announced (11.4): the two blocks the host named and why; an item without them is left out */
    if (code == GZ_ATT_FORCING_ANNOUNCED) {
        gz_bytes_t x, y;
        if (gz_rec_find(all, GZ_VAT_WHY, &f) != 1 || f.len != 1 || f.data[0] > 1 || gz_rec_find(all, GZ_VAT_FORCE_FROM, &x) != 1 ||
            x.len != 4 || gz_rec_find(all, GZ_VAT_FORCE_BY, &y) != 1 || y.len != 4) {
            *why = "no_heights";
            return 0;
        }
        ap(params, cap, &w, "%s\"why\":\"%s\",\"host_says_from_height\":%lu,\"host_says_by_height\":%lu", w > 1 ? "," : "",
           f.data[0] ? "channel_failed" : "end_of_life", (unsigned long)gz_get_u32(x.data), (unsigned long)gz_get_u32(y.data));
    }

    /* funding_reorganised, funding_double_spent and host_recovery_unswept (11.4): the funding txid (display order), and
     * for the last two the amount; an item without them is left out */
    if (code == GZ_ATT_FUNDING_REORGANISED || code == GZ_ATT_FUNDING_DOUBLE_SPENT || code == GZ_ATT_FUNDING_UNGUARDED ||
        code == GZ_ATT_HOST_RECOVERY_UNSWEPT) {
        static const char HX[] = "0123456789abcdef";
        char txid[65];
        gz_bytes_t y;
        if (gz_rec_find(all, GZ_VAT_FUNDING_TXID, &f) != 1 || f.len != 32 ||
            (code == GZ_ATT_FUNDING_DOUBLE_SPENT && (gz_rec_find(all, GZ_VAT_AMOUNT_LOST, &y) != 1 || y.len != 8)) ||
            (code == GZ_ATT_HOST_RECOVERY_UNSWEPT && (gz_rec_find(all, GZ_VAT_AMOUNT, &y) != 1 || y.len != 8))) {
            *why = "no_funding";
            return 0;
        }
        for (int b = 0; b < 32; b++) { txid[2 * b] = HX[f.data[31 - b] >> 4]; txid[2 * b + 1] = HX[f.data[31 - b] & 15]; }
        txid[64] = 0;
        ap(params, cap, &w, "%s\"funding_txid\":\"%s\"", w > 1 ? "," : "", txid);
        if (code == GZ_ATT_FUNDING_DOUBLE_SPENT)
            ap(params, cap, &w, ",\"amount_lost_sat\":%llu", (unsigned long long)gz_get_u64(y.data));
        if (code == GZ_ATT_HOST_RECOVERY_UNSWEPT) ap(params, cap, &w, ",\"amount_sat\":%llu", (unsigned long long)gz_get_u64(y.data));
    }
    /* watch_dropped, one item for every lobby dropped (round 6, ruling 50): how many, and the newest */
    if (code == GZ_ATT_WATCH_DROPPED && gz_rec_find(all, GZ_VAT_DROPS, &f) == 1 && f.len == 4)
        ap(params, cap, &w, "%s\"count\":%lu", w > 1 ? "," : "", (unsigned long)gz_get_u32(f.data));
    if (code == GZ_ATT_WATCH_DROPPED && gz_rec_find(all, GZ_VAT_RECENT, &f) == 1) {
        size_t at = 0, shown = 0;
        ap(params, cap, &w, "%s\"recent\":[", w > 1 ? "," : "");
        while (at < f.len && shown < 3) {
            size_t n = f.data[at++];
            if (at + n + 1 > f.len || (n && !printable_id(f.data + at, n))) break;
            ap(params, cap, &w, "%s{", shown ? "," : "");
            if (n) ap(params, cap, &w, "\"lobby_id\":\"%.*s\"", (int)n, (const char *)f.data + at);
            at += n;
            if (f.data[at++]) {
                if (at + 33 > f.len) { ap(params, cap, &w, "}"); break; }
                hex33(f.data + at, hk);
                ap(params, cap, &w, "%s\"host_key\":\"%s\"", n ? "," : "", hk);
                at += 33;
            }
            ap(params, cap, &w, "}");
            shown++;
        }
        ap(params, cap, &w, "]");
    }
    ap(params, cap, &w, "}");
    if (w >= cap) { *why = "too_long"; return 0; }
    if (!out) return 1;
    snprintf(out->id[k], sizeof out->id[k], "%s", o->id);
    if (has_lobby) memcpy(out->lobby[k], lob, strlen(lob) + 1);
    memcpy(out->params[k], params, w + 1);
    out->item[k].id = out->id[k];
    out->item[k].code = name;
    out->item[k].lobby_id = has_lobby ? out->lobby[k] : NULL;
    out->item[k].lobby_role = role;
    out->item[k].params_json = out->params[k];
    return 1;
}

void gzp_view_attention(const gzp_view_t *v, gzp_attention_t *out)
{
    static att_ref_t ref[GZP_VIEW_MAX];
    size_t n = 0, i, j, valid = 0;
    const char *why;
    memset(out, 0, sizeof *out);
    for (i = 0; i < v->n; i++) {
        gz_bytes_t all = {v->obj[i].bytes, v->obj[i].len}, f;
        const char *name, *tier;
        if (v->obj[i].kind != GZ_VIEW_ATTENTION) continue;
        ref[n].o = &v->obj[i];
        ref[n].since = gz_rec_find(all, GZ_VAT_SINCE, &f) == 1 && f.len == 8 ? gz_get_u64(f.data) : 0;
        name = att_code(gz_rec_find(all, GZ_VAT_CODE, &f) == 1 && f.len == 1 ? f.data[0] : 0);
        tier = name ? gz_attention_tier(name, 0) : NULL;
        ref[n].rank = tier ? gz_tier_rank(tier) : 6;
        n++;
    }
    for (i = 1; i < n; i++)                           /* oldest first, then by id: stable across calls */
        for (j = i; j > 0 && (ref[j - 1].since > ref[j].since ||
                              (ref[j - 1].since == ref[j].since && strcmp(ref[j - 1].o->id, ref[j].o->id) > 0)); j--) {
            att_ref_t t = ref[j];
            ref[j] = ref[j - 1];
            ref[j - 1] = t;
        }
    for (i = 0; i < n; i++) {                         /* the items that cannot be shown, named */
        if (att_build(v, ref[i].o, NULL, 0, &why)) { valid++; continue; }
        att_drop(out, ref[i].o->id, why);
        ref[i].o = NULL;
    }
    /* More than the list holds: the oldest item of the lowest tier left out, one at a time, never a newer item of a
     * higher or the same tier for an older one (re-reviews of #137, round 6, ruling 50) */
    while (valid > GZ_API_MAX_ATTENTION) {
        size_t worst = n;
        for (i = 0; i < n; i++)
            if (ref[i].o && (worst == n || ref[i].rank > ref[worst].rank)) worst = i;   /* the first is the oldest */
        att_drop(out, ref[worst].o->id, "list_full");
        ref[worst].o = NULL;
        valid--;
    }
    for (i = 1; i < n; i++)                           /* by tier, then as before: oldest first */
        for (j = i; j > 0 && ref[j - 1].rank > ref[j].rank; j--) {
            att_ref_t t = ref[j];
            ref[j] = ref[j - 1];
            ref[j - 1] = t;
        }
    for (i = 0; i < n; i++)
        if (ref[i].o && att_build(v, ref[i].o, out, out->n, &why)) out->n++;
}

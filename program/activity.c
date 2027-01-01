/* SPDX-License-Identifier: MIT */
/* The activity ledger as the program serves it: see activity.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/api_json.h"
#include "gazpacho/envelope.h"
#include "gazpacho/feecap.h"
#include "gazpacho/node.h"
#include "gazpacho/terms.h"
#include "gazpacho/view.h"
#include "activity.h"

/* ---- names (local-api.md 19) -------------------------------------------- */

static const char *kind_name(unsigned k)
{
    static const char *const N[GZ_ACT_MAX + 1] = {
        [GZ_ACT_JOINED] = "joined", [GZ_ACT_READIED] = "readied", [GZ_ACT_UNREADIED] = "unreadied",
        [GZ_ACT_LEFT] = "left", [GZ_ACT_REMOVED_BY_HOST] = "removed_by_host", [GZ_ACT_REFUSED] = "refused",
        [GZ_ACT_LOBBY_CANCELLED] = "lobby_cancelled", [GZ_ACT_SIGNED] = "signed",
        [GZ_ACT_CREATION_ABANDONED] = "creation_abandoned", [GZ_ACT_CREATION_DEAD] = "creation_dead",
        [GZ_ACT_FACTORY_LIVE] = "factory_live", [GZ_ACT_HOST_FAULT_EVIDENCE] = "host_fault_evidence",
        [GZ_ACT_PAUSED] = "paused", [GZ_ACT_RESUMED] = "resumed", [GZ_ACT_LOBBY_OPENED] = "lobby_opened",
        [GZ_ACT_VALUES_MOVED] = "values_moved", [GZ_ACT_READY_CHECK_RUN] = "ready_check_run",
        [GZ_ACT_FUNDED] = "funded", [GZ_ACT_FUNDING_SPENT_BACK] = "funding_spent_back",
        [GZ_ACT_DROPPED_FOR_ROOM] = "lobby_dropped_for_room", [GZ_ACT_WALLET_LOCKED] = "wallet_locked",
        /* B0-10 (local-api.md 19.2) */
        [GZ_ACT_OLD_STATE_ANSWERED] = "old_state_answered", [GZ_ACT_EXIT_STEP_SENT] = "exit_step_sent",
        [GZ_ACT_PAYOUT_SENT] = "payout_sent", [GZ_ACT_FEE_BUMPED] = "fee_bumped",
        [GZ_ACT_HOST_RECOVERY_SWEPT] = "host_recovery_swept",
        [GZ_ACT_SPEND_ASKED] = "spend_asked"};
    return k <= GZ_ACT_MAX ? N[k] : NULL;
}

static const char *who_name(unsigned w)
{
    static const char *const N[] = {NULL, "you", "the_app", "the_host", "the_chain"};
    return w < sizeof N / sizeof N[0] ? N[w] : NULL;
}

static const char *rule_name(unsigned r)
{
    static const char *const N[GZ_RULE_MAX + 1] = {
        NULL, "my_conditions", "joining_was_consent", "fixed_safety_check", "confirmations_required", "start_rule",
        "pause", "host_funding_auto", "funding_deadline", "watch_budget", "idle_lock",
        [GZ_RULE_BREACH_PENALTY] = "breach_penalty", [GZ_RULE_EXIT_PROCEDURE] = "exit_procedure",
        [GZ_RULE_FEE_CAP] = "fee_cap"};
    return r <= GZ_RULE_MAX ? N[r] : NULL;
}

static const char *signing_name(unsigned m)
{
    return m == GZ_MEMBER_SIGNING_AUTO ? "auto" : m == GZ_MEMBER_SIGNING_WHEN_UNLOCKED ? "when_unlocked" : "at_join";
}

/* A fit's deciding term as the conditions name it (13.1; the refusal's `failures`). */
static const char *condition_name(uint8_t term, uint64_t yours, uint64_t offered)
{
    switch (term) {
    case GZ_TT_PROFILE: return "profiles";
    case GZ_TT_MINIMUM: return "min_members";
    case GZ_TT_LIFETIME: return offered < yours ? "min_life_blocks" : "max_life_blocks";
    case GZ_TT_CHANNEL: return "min_channel_sat";
    case GZ_TT_FEERATE: return "max_tree_feerate_sat_per_kvb";
    case GZ_TT_FIT_JOIN_RATE: return "min_host_rate_sat_per_kvb";
    case GZ_TT_FIT_CLAIM_DELAY: return "claim_delay_blocks";
    case GZ_TT_JOINING_FEE: return "max_joining_fee_sat";
    case GZ_TT_FEE_BASE: return "max_fee_base_msat";
    case GZ_TT_FEE_PROP: return "max_fee_ppm";
    case GZ_TT_FIT_HOST_RESERVE: return "require_host_reserve";
    default: return NULL;
    }
}

/* ---- one entry ---------------------------------------------------------- */

typedef struct {
    uint64_t number, at_ms;
    uint8_t kind, who, rule;
    gz_bytes_t lobby, facts, outer, current, cond;
} ent_t;

static int f1(gz_bytes_t b, uint64_t t, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(b, t, v) == 1 && (!len || v->len == len);
}

static int ent_read(const uint8_t *p, size_t n, ent_t *e)
{
    gz_bytes_t b = {p, n}, v;
    memset(e, 0, sizeof *e);
    if (!gz_rec_valid(b) || !f1(b, GZ_ACTF_NUMBER, 8, &v)) return 0;
    e->number = gz_get_u64(v.data);
    if (!f1(b, GZ_ACTF_AT, 8, &v)) return 0;
    e->at_ms = gz_get_u64(v.data);
    if (!f1(b, GZ_ACTF_KIND, 1, &v) || !kind_name(v.data[0])) return 0;
    e->kind = v.data[0];
    if (!f1(b, GZ_ACTF_WHO, 1, &v) || !who_name(v.data[0])) return 0;
    e->who = v.data[0];
    if (f1(b, GZ_ACTF_RULE, 1, &v)) {
        if (!rule_name(v.data[0])) return 0;
        e->rule = v.data[0];
    }
    if (f1(b, GZ_ACTF_LOBBY, 0, &v)) {
        if (!v.len || v.len > GZ_LOCAL_ID_MAX) return 0;
        for (size_t i = 0; i < v.len; i++)
            if (v.data[i] < 0x21 || v.data[i] > 0x7e || v.data[i] == '"' || v.data[i] == '\\') return 0;
        e->lobby = v;
    }
    if (f1(b, GZ_ACTF_FACTS, 0, &v)) {
        if (!gz_rec_valid(v)) return 0;
        e->facts = v;
    }
    (void)f1(b, GZ_ACTF_OUTER, 0, &e->outer);
    (void)f1(b, GZ_ACTF_CURRENT, 0, &e->current);
    (void)f1(b, GZ_ACTF_CONDITIONS, 0, &e->cond);
    return e->number != 0;
}

/* A txid as people read it: reversed hex. */
static void txid_json(gz_jw *w, const char *k, const uint8_t *t)
{
    static const char H[] = "0123456789abcdef";
    char s[65];
    for (int i = 0; i < 32; i++) {
        s[2 * i] = H[t[31 - i] >> 4];
        s[2 * i + 1] = H[t[31 - i] & 15];
    }
    s[64] = 0;
    gz_jw_kstr(w, k, s);
}

/* B0-10: the automatic spends judged by the fee cap (local-api.md 19.2). */
static int is_auto_spend(unsigned k) { return k >= GZ_ACT_OLD_STATE_ANSWERED && k <= GZ_ACT_SPEND_ASKED; }
static int is_spend(const ent_t *e)
{
    return e->kind == GZ_ACT_FUNDED || e->kind == GZ_ACT_FUNDING_SPENT_BACK || is_auto_spend(e->kind);
}

static const char *verdict_name(unsigned v)
{
    return v == GZ_FC_WITHIN ? "within_cap" : v == GZ_FC_RESCUE ? "over_cap_saves_more" : v == GZ_FC_ASK ? "asked" : NULL;
}

/* Where a spend's money goes, as the saved copy says it. */
static const char *destination_name(unsigned k)
{
    switch (k) {
    case GZ_ACT_FUNDED: return "factory";
    case GZ_ACT_EXIT_STEP_SENT: return "exit_tree";
    case GZ_ACT_SPEND_ASKED: return "not_sent";
    default: return "own_wallet";
    }
}
/* One test for the API's has_saved_copy and the log's copy= (second review of #186, N1). */
static int has_copy(const ent_t *e) { return e->outer.len || e->current.len || e->cond.len || is_spend(e); }

/* A 32-byte fact as reversed hex, or "-" when absent. */
static void hex_rev(gz_bytes_t facts, uint64_t type, char s[65])
{
    static const char H[] = "0123456789abcdef";
    gz_bytes_t v;
    if (gz_rec_find(facts, type, &v) != 1 || v.len != 32) {
        strcpy(s, "-");
        return;
    }
    for (int i = 0; i < 32; i++) {
        s[2 * i] = H[v.data[31 - i] >> 4];
        s[2 * i + 1] = H[v.data[31 - i] & 15];
    }
    s[64] = 0;
}

/* params: the entry's facts, in the API's words. */
static void params_json(gz_jw *w, const ent_t *e)
{
    gz_bytes_t v;
    gz_jw_obj(w);
    if (f1(e->facts, GZ_ACTX_FIT, 18, &v) && e->kind == GZ_ACT_REFUSED) {
        const char *c = condition_name(v.data[1], gz_get_u64(v.data + 2), gz_get_u64(v.data + 10));
        gz_jw_key(w, "failures");
        gz_jw_arr(w);
        if (c && v.data[0] != GZ_VFIT_FITS) {
            gz_jw_obj(w);
            gz_jw_kstr(w, "condition", c);
            gz_jw_kint(w, "yours", (int64_t)gz_get_u64(v.data + 2));
            gz_jw_kint(w, "offered", (int64_t)gz_get_u64(v.data + 10));
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
    }
    /* 14.1: computed by the core at the refusal, from the member's own rounds (GZ_ACTX_SIGNED_ANY); not known
     * (the fact absent): null, never a "nothing signed" the records do not show (second review of #186, L1). */
    if (e->kind == GZ_ACT_REFUSED) {
        if (f1(e->facts, GZ_ACTX_SIGNED_ANY, 1, &v) && v.data[0] <= 1) gz_jw_kbool(w, "nothing_signed", v.data[0] == 0);
        else gz_jw_knull(w, "nothing_signed");
    }
    if (f1(e->facts, GZ_ACTX_TXID, 32, &v)) txid_json(w, "txid", v.data);
    if (f1(e->facts, GZ_ACTX_AMOUNT, 8, &v)) gz_jw_kint(w, "amount_sat", (int64_t)gz_get_u64(v.data));
    if (f1(e->facts, GZ_ACTX_FEE, 8, &v)) gz_jw_kint(w, "fee_sat", (int64_t)gz_get_u64(v.data));
    if (f1(e->facts, GZ_ACTX_FEERATE, 8, &v)) gz_jw_kint(w, "feerate_sat_per_kvb", (int64_t)gz_get_u64(v.data));
    if (f1(e->facts, GZ_ACTX_REPLACES, 32, &v)) txid_json(w, "replaces_txid", v.data);
    if (f1(e->facts, GZ_ACTX_LEVEL, 1, &v)) gz_jw_kint(w, "level", v.data[0]);
    if (f1(e->facts, GZ_ACTX_REASON, 2, &v)) gz_jw_kint(w, "reason", gz_get_u16(v.data));
    if (f1(e->facts, GZ_ACTX_HOW, 1, &v)) gz_jw_kint(w, "how", v.data[0]);
    if (f1(e->facts, GZ_ACTX_SIGNING, 1, &v)) gz_jw_kstr(w, "member_signing", signing_name(v.data[0]));
    if (f1(e->facts, GZ_ACTX_HEIGHT, 4, &v)) gz_jw_kint(w, "height", gz_get_u32(v.data));
    if (f1(e->facts, GZ_ACTX_FAULT, 1, &v)) gz_jw_kint(w, "fault", v.data[0]);
    if (f1(e->facts, GZ_ACTX_SPENDS, 36, &v)) {
        char op[80];
        static const char H[] = "0123456789abcdef";
        for (int i = 0; i < 32; i++) {
            op[2 * i] = H[v.data[31 - i] >> 4];
            op[2 * i + 1] = H[v.data[31 - i] & 15];
        }
        snprintf(op + 64, sizeof op - 64, ":%u", (unsigned)gz_get_u32(v.data + 32));
        gz_jw_kstr(w, "spends", op);
    }
    if (f1(e->facts, GZ_ACTX_FEE_CAP, 8, &v)) gz_jw_kint(w, "fee_cap_sat", (int64_t)gz_get_u64(v.data));
    if (f1(e->facts, GZ_ACTX_VERDICT, 1, &v) && verdict_name(v.data[0])) gz_jw_kstr(w, "fee_cap_verdict", verdict_name(v.data[0]));
    if (f1(e->facts, GZ_ACTX_AT_RISK, 8, &v)) gz_jw_kint(w, "at_risk_sat", (int64_t)gz_get_u64(v.data));
    if (f1(e->facts, GZ_ACTX_CARRIES, 32, &v)) txid_json(w, "carries_txid", v.data);
    if (f1(e->facts, GZ_ACTX_SPEND_KIND, 1, &v) && is_auto_spend(v.data[0]) && kind_name(v.data[0]))
        gz_jw_kstr(w, "spend_kind", kind_name(v.data[0]));
    gz_jw_end_obj(w);
}

static void rule_json(gz_jw *w, const ent_t *e)
{
    gz_bytes_t v;
    if (!e->rule) {
        gz_jw_knull(w, "rule");
        return;
    }
    gz_jw_key(w, "rule");
    gz_jw_obj(w);
    gz_jw_kstr(w, "code", rule_name(e->rule));
    gz_jw_key(w, "params");
    gz_jw_obj(w);
    if (e->rule == GZ_RULE_MY_CONDITIONS && f1(e->facts, GZ_ACTX_COND_VERSION, 4, &v))
        gz_jw_kint(w, "conditions_version", gz_get_u32(v.data));
    if (e->rule == GZ_RULE_JOINING_WAS_CONSENT && f1(e->facts, GZ_ACTX_SIGNING, 1, &v))
        gz_jw_kstr(w, "member_signing", signing_name(v.data[0]));
    if (e->rule == GZ_RULE_FEE_CAP && f1(e->facts, GZ_ACTX_FEE_CAP, 8, &v))
        gz_jw_kint(w, "fee_cap_sat", (int64_t)gz_get_u64(v.data));
    gz_jw_end_obj(w);
    gz_jw_end_obj(w);
}

static void saved_copy_json(gz_jw *w, const ent_t *e)
{
    gz_bytes_t v;
    int spend = is_spend(e) && f1(e->facts, GZ_ACTX_TXID, 32, &v);
    if (!e->outer.len && !e->current.len && !e->cond.len && !spend) {
        gz_jw_knull(w, "saved_copy");
        return;
    }
    gz_jw_key(w, "saved_copy");
    gz_jw_obj(w);
    gz_jw_kint(w, "saved_at", (int64_t)(e->at_ms / 1000));
    if (e->outer.len) {
        gz_jw_key(w, "terms");
        gzp_api_terms_bytes_json(w, e->outer.data, e->outer.len, e->current.data, e->current.len);
    } else if (e->current.len) {
        gz_jw_key(w, "values");       /* values moved: the new current record alone */
        gzp_api_terms_bytes_json(w, NULL, 0, e->current.data, e->current.len);
    }
    if (f1(e->facts, GZ_ACTX_FIT, 18, &v) && e->outer.len) {
        gz_jw_key(w, "fit");
        gzp_api_fit18_json(w, v.data, e->outer.data, e->outer.len);
    }
    if (e->cond.len || e->kind == GZ_ACT_JOINED || e->kind == GZ_ACT_REFUSED) {
        gz_jw_key(w, "conditions");
        gzp_api_conditions_bytes_json(w, e->cond.data, e->cond.len);
    }
    if (spend) {                      /* what was decided: the transaction, its amounts and fee */
        gz_jw_key(w, "spend");
        gz_jw_obj(w);
        txid_json(w, "txid", v.data);
        if (f1(e->facts, GZ_ACTX_AMOUNT, 8, &v)) gz_jw_kint(w, "amount_sat", (int64_t)gz_get_u64(v.data));
        else gz_jw_knull(w, "amount_sat");
        if (f1(e->facts, GZ_ACTX_FEE, 8, &v)) gz_jw_kint(w, "fee_sat", (int64_t)gz_get_u64(v.data));
        else gz_jw_knull(w, "fee_sat");
        if (f1(e->facts, GZ_ACTX_FEERATE, 8, &v)) gz_jw_kint(w, "feerate_sat_per_kvb", (int64_t)gz_get_u64(v.data));
        if (f1(e->facts, GZ_ACTX_REPLACES, 32, &v)) txid_json(w, "replaces_txid", v.data);
        gz_jw_kstr(w, "destination", destination_name(e->kind));
        gz_jw_end_obj(w);
    }
    gz_jw_end_obj(w);
}

int gzp_activity_json(gz_jw *w, const uint8_t *b, size_t len, int full)
{
    ent_t e;
    char id[32];
    if (!ent_read(b, len, &e)) return 0;
    snprintf(id, sizeof id, "act_%llu", (unsigned long long)e.number);
    gz_jw_obj(w);
    gz_jw_kstr(w, "id", id);
    gz_jw_kint(w, "at", (int64_t)(e.at_ms / 1000));
    gz_jw_kstr(w, "kind", kind_name(e.kind));
    if (e.lobby.len) {
        gz_jw_key(w, "lobby_id");
        gz_jw_strn(w, (const char *)e.lobby.data, e.lobby.len);
    } else gz_jw_knull(w, "lobby_id");
    gz_jw_knull(w, "factory_id");     /* factories are not in the view yet (G3) */
    gz_jw_kstr(w, "who_decided", who_name(e.who));
    rule_json(w, &e);
    gz_jw_key(w, "params");
    params_json(w, &e);
    if (full) saved_copy_json(w, &e);
    else gz_jw_kbool(w, "has_saved_copy", has_copy(&e));
    gz_jw_end_obj(w);
    return 1;
}

void gzp_activity_line(const uint8_t *b, size_t len, char *out, size_t cap)
{
    ent_t e;
    char lob[GZ_LOCAL_ID_MAX + 1] = "-";
    if (!cap) return;
    if (!ent_read(b, len, &e)) {
        snprintf(out, cap, "unreadable");
        return;
    }
    if (e.lobby.len) {
        memcpy(lob, e.lobby.data, e.lobby.len);
        lob[e.lobby.len] = 0;
    }
    int n = snprintf(out, cap, "id=act_%llu kind=%s who=%s rule=%s lobby=%s copy=%d", (unsigned long long)e.number,
                     kind_name(e.kind), who_name(e.who), e.rule ? rule_name(e.rule) : "-", lob,
                     has_copy(&e));
    if (n < 0 || (size_t)n >= cap || !is_spend(&e)) return;
    /* A spend's own values, as people read them (a txid is public; never a key or a secret). */
    {
        gz_bytes_t v;
        char t[65], r[65];
        uint64_t amount = 0, fee = 0;
        hex_rev(e.facts, GZ_ACTX_TXID, t);
        hex_rev(e.facts, GZ_ACTX_REPLACES, r);
        if (gz_rec_find(e.facts, GZ_ACTX_AMOUNT, &v) == 1 && v.len == 8) amount = gz_get_u64(v.data);
        if (gz_rec_find(e.facts, GZ_ACTX_FEE, &v) == 1 && v.len == 8) fee = gz_get_u64(v.data);
        int m = snprintf(out + n, cap - (size_t)n, " txid=%s amount=%llu fee=%llu replaces=%s", t,
                         (unsigned long long)amount, (unsigned long long)fee, r);
        /* B0-10: the cap and its verdict, appended (the fields before are the tests' API) */
        if (m > 0 && (size_t)m < cap - (size_t)n && gz_rec_find(e.facts, GZ_ACTX_FEE_CAP, &v) == 1 && v.len == 8) {
            uint64_t fc = gz_get_u64(v.data);
            unsigned vd = gz_rec_find(e.facts, GZ_ACTX_VERDICT, &v) == 1 && v.len == 1 ? v.data[0] : 255u;
            snprintf(out + n + m, cap - (size_t)n - (size_t)m, " cap=%llu verdict=%s", (unsigned long long)fc,
                     verdict_name(vd) ? verdict_name(vd) : "-");
        }
    }
}

/* ---- the list ----------------------------------------------------------- */

void gzp_activity_clear(gzp_activity_t *l)
{
    for (size_t i = 0; i < l->n; i++) free(l->e[i].bytes);
    free(l->e);
    memset(l, 0, sizeof *l);
}

int gzp_activity_note(gzp_activity_t *l, const gz_record_t *r)
{
    ent_t e;
    size_t at;
    if (r->type != GZ_RECORD_ACTIVITY) return 0;
    if (!r->bytes.len || !ent_read(r->bytes.data, r->bytes.len, &e)) {
        l->dropped++;
        return -1;
    }
    /* Oldest first by number: the journal gives them in order, so this is nearly always the end. */
    for (at = l->n; at > 0 && l->e[at - 1].number > e.number; at--) {}
    if (at > 0 && l->e[at - 1].number == e.number) return 0;
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 64;
        gzp_act_entry_t *ne = realloc(l->e, cap * sizeof *ne);
        if (!ne) {
            l->dropped++;
            return -1;
        }
        l->e = ne;
        l->cap = cap;
    }
    uint8_t *copy = malloc(r->bytes.len);
    if (!copy) {
        l->dropped++;
        return -1;
    }
    memcpy(copy, r->bytes.data, r->bytes.len);
    memmove(&l->e[at + 1], &l->e[at], (l->n - at) * sizeof l->e[0]);
    l->e[at].number = e.number;
    l->e[at].bytes = copy;
    l->e[at].len = r->bytes.len;
    l->n++;
    if (l->n > GZP_ACT_KEEP) {        /* the oldest goes: it stays in the journal */
        free(l->e[0].bytes);
        memmove(&l->e[0], &l->e[1], (l->n - 1) * sizeof l->e[0]);
        l->n--;
        l->dropped++;
    }
    return 1;
}

static int shown(const gzp_act_entry_t *x, int show)
{
    ent_t e;
    if (!ent_read(x->bytes, x->len, &e)) return 0;
    switch (show) {
    case 1: return 0;                                   /* payments: none before 1.0.0 */
    case 2: return e.who == GZ_WHO_THE_APP;             /* by_app */
    case 3: return e.kind == GZ_ACT_REFUSED;            /* refusals */
    default: return 1;
    }
}

static int parse_id(const char *s, uint64_t *n)
{
    uint64_t v = 0;
    if (!s || strncmp(s, "act_", 4) != 0 || !s[4] || s[4] == '0') return 0;
    for (const char *p = s + 4; *p; p++) {
        if (*p < '0' || *p > '9' || v > (UINT64_MAX - 9) / 10) return 0;
        v = v * 10 + (uint64_t)(*p - '0');
    }
    *n = v;
    return 1;
}

int gzp_activity_page(const gzp_activity_t *l, gz_jw *w, const char *show, const char *cursor, int64_t limit,
                      const char **bad)
{
    int s = 0, k = 0;
    uint64_t after = UINT64_MAX, last = 0;
    size_t i;
    if (show && strcmp(show, "all") != 0) {
        if (strcmp(show, "payments") == 0) s = 1;
        else if (strcmp(show, "by_app") == 0) s = 2;
        else if (strcmp(show, "refusals") == 0) s = 3;
        else {
            *bad = "show";
            return 400;
        }
    }
    if (cursor && !parse_id(cursor, &after)) {
        *bad = "cursor";
        return 400;
    }
    if (limit < 0 || limit > GZP_ACT_PAGE_MAX) {
        *bad = "limit";
        return 400;
    }
    if (!limit) limit = GZP_ACT_PAGE;
    gz_jw_obj(w);
    gz_jw_key(w, "items");
    gz_jw_arr(w);
    /* Newest first; a cursor is the last id of the page before: the page goes on below it. */
    for (i = l->n; i > 0; i--) {
        const gzp_act_entry_t *x = &l->e[i - 1];
        if (x->number >= after || !shown(x, s)) continue;
        if (k == limit) break;
        if (gzp_activity_json(w, x->bytes, x->len, 0)) {
            k++;
            last = x->number;
        }
    }
    gz_jw_end_arr(w);
    if (i > 0 && k == limit) {
        char id[32];
        snprintf(id, sizeof id, "act_%llu", (unsigned long long)last);
        gz_jw_kstr(w, "next_cursor", id);
    } else gz_jw_knull(w, "next_cursor");
    gz_jw_end_obj(w);
    return 200;
}

int gzp_activity_one(const gzp_activity_t *l, gz_jw *w, const char *id)
{
    uint64_t n;
    if (!parse_id(id, &n)) return 0;
    for (size_t i = l->n; i > 0; i--)
        if (l->e[i - 1].number == n) return gzp_activity_json(w, l->e[i - 1].bytes, l->e[i - 1].len, 1);
    return 0;
}

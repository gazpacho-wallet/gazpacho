/* SPDX-License-Identifier: MIT */
/* The cooperative close through the local API: see api_close.h. */
#include <stdio.h>
#include <string.h>

#include <openssl/rand.h>

#include "gazpacho/api_json.h"
#include "gazpacho/close_member.h"
#include "gazpacho/command.h"
#include "gazpacho/node_exit.h"
#include "gazpacho/envelope.h"
#include "gzp.h"
#include "api.h"
#include "api_close.h"
#include "api_lobby.h"

static const char *jstr(const gz_json *b, const char *k)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

static int fail(gz_api_error *err, int status, const char *code, const char *at)
{
    gz_api_err_set(err, code, at, NULL);
    return status;
}

static void hex_rev(const uint8_t t[32], char out[65])
{
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", t[31 - i]);
}

static void hex_fwd(const uint8_t t[32], char out[65])
{
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", t[i]);
}

/* The factory of {id}: a member's lobby or factory id, or the host's "fac_" and its hosted lobby's id. */
static int scope_of(gzp_api_t *a, const char *id, uint8_t scope[32])
{
    char lob[GZ_LOCAL_ID_MAX + 1];
    if (!id) return 0;
    if (gzp_api_scope_of(a, id, 0, scope, NULL) || gzp_api_factory_scope(a, id, scope)) return 1;
    if (strncmp(id, "fac_", 4) != 0 || strlen(id) > GZ_LOCAL_ID_MAX) return 0;
    snprintf(lob, sizeof lob, "lob_%s", id + 4);
    return gzp_api_scope_of(a, lob, 1, scope, NULL);
}

/* The node's close view of {id}: 0, or the HTTP status with err set. */
static int view_of(gzp_api_t *a, const gz_api_call *c, uint8_t scope[32], gz_node_close_view_t *v, gz_api_error *err)
{
    if (!scope_of(a, c->path_id, scope)) return fail(err, 404, "not_found", NULL);
    if (!a->node_running || !a->node || !*a->node) {
        gz_api_err_set(err, "node_stopped", NULL, "{\"reason\":\"rebuilding\"}");
        return 503;
    }
    if (!gz_node_close_view(*a->node, scope, v)) return fail(err, 409, "not_live", NULL);
    return 0;
}

/* 16.1's `close`, or null. */
static void close_json(gz_jw *w, const gz_node_close_view_t *v)
{
    char hex[65];
    if (!v->state) {
        gz_jw_null(w);
        return;
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "state", v->state);
    gz_jw_kint(w, "amount_sat", (int64_t)v->amount_sat);
    if (v->has_txid) {
        hex_rev(v->txid, hex);
        gz_jw_kstr(w, "txid", hex);
    } else {
        gz_jw_knull(w, "txid");
    }
    if (v->has_check) {
        hex_fwd(v->check_id, hex);
        gz_jw_kstr(w, "check_id", hex);
    } else {
        gz_jw_knull(w, "check_id");
    }
    gz_jw_knull(w, "proposed_at");   /* not kept in Slice 1.5 */
    if (v->host) {
        gz_jw_kstr(w, "approval", "not_needed");
        gz_jw_kbool(w, "payments_paused", 0);
        gz_jw_kint(w, "host_sat", (int64_t)v->amount_sat);
        gz_jw_kint(w, "fee_sat", (int64_t)v->fee_sat);
        gz_jw_key(w, "members_ready");
        gz_jw_arr(w);
        for (uint32_t j = 1; j <= v->n_members && j < GZ_PSET_BITS; j++)
            if (gz_pset_has(&v->ready, j)) gz_jw_int(w, j);
        gz_jw_end_arr(w);
        gz_jw_key(w, "members_not_ready");
        gz_jw_arr(w);
        for (uint32_t j = 1; j <= v->n_members && j < GZ_PSET_BITS; j++)
            if (gz_pset_has(&v->answered, j) && !gz_pset_has(&v->ready, j)) {
                gz_jw_obj(w);
                gz_jw_kint(w, "member", j);
                gz_jw_knull(w, "reason");   /* the reason is in the host's output lines, not kept */
                gz_jw_end_obj(w);
            }
        gz_jw_end_arr(w);
    } else {
        gz_jw_kstr(w, "approval", v->approval ? v->approval : "needed");
        gz_jw_kbool(w, "payments_paused", v->payments_paused);
    }
    gz_jw_end_obj(w);
}

static void note_sent(gzp_close_t *k, const gz_api_call *c, const uint8_t scope[32])
{
    unsigned i = k->sent_next++ % GZP_CLOSE_PREVIEWS;
    k->sent[i].used = 1;
    snprintf(k->sent[i].rid, sizeof k->sent[i].rid, "%s", c->request_id ? c->request_id : "");
    memcpy(k->sent[i].scope, scope, 32);
}

static int send_close(gzp_api_t *a, const gz_api_call *c, uint16_t code, const uint8_t scope[32], const uint8_t *v,
                      size_t vn, gz_api_error *err)
{
    uint8_t args[64];
    size_t at = 0;
    if (gz_rec_put(args, sizeof args, &at, GZ_CMD_REC_ARGS + 2, scope, 32) != GZ_OK ||
        gz_rec_put(args, sizeof args, &at, GZ_CMD_REC_ARGS + 4, v, vn) != GZ_OK)
        return fail(err, 400, "bad_value", NULL);
    note_sent(a->close, c, scope);
    return gzp_api_send_command(a, c, code, args, at, err);
}

/* The person's word (member): approve (kind A) or decline. */
static int word(gzp_api_t *a, const gz_api_call *c, gz_api_error *err)
{
    gz_node_close_view_t v;
    uint8_t scope[32], val;
    int st;
    if ((st = view_of(a, c, scope, &v, err)) != 0) return st;
    if (v.host) return fail(err, 409, "host_factory", NULL);
    if (c->id == GZ_API_C_CLOSE_APPROVE) {
        const char *cf = jstr(c->body, "confirm");
        if (!cf || strcmp(cf, "close") != 0) return fail(err, 409, "confirm_mismatch", "/confirm");
        if (!v.tip || v.tip >= v.end_height) return fail(err, 409, "too_late", NULL);   /* tip at or after E */
        if (c->phase == GZ_API_PHASE_CHECK) return 0;
        val = GZ_CA_APPROVED;
    } else {
        val = GZ_CA_DECLINED;
    }
    return send_close(a, c, GZ_CMD_CLOSE_APPROVE, scope, &val, 1, err);
}

static int preview(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    gzp_close_t *k = a->close;
    gz_node_close_view_t v;
    gz_node_close_preview_t pv;
    gzp_close_preview_t *slot = NULL;
    const gz_json *fr = c->body ? gz_json_get(c->body, "feerate_sat_kvb") : NULL;
    uint64_t rate = 100, now = gzp_mono_ms();
    uint8_t scope[32], rnd[16];
    const char *why;
    int st;
    if ((st = view_of(a, c, scope, &v, err)) != 0) return st;
    if (fr) {
        if (fr->type != GZ_JSON_INT || fr->i < 100 || fr->i > 1000000) return fail(err, 400, "bad_value", "/feerate_sat_kvb");
        rate = (uint64_t)fr->i;
    }
    if ((why = gz_node_close_preview(*a->node, scope, rate, &pv)) != NULL) {
        if (!strcmp(why, "chain_in_doubt")) return fail(err, 503, why, NULL);
        if (!strcmp(why, "bad_value")) return fail(err, 400, why, "/feerate_sat_kvb");
        return fail(err, 409, why, NULL);
    }
    for (int i = 0; i < GZP_CLOSE_PREVIEWS && !slot; i++)
        if (!k->pv[i].used || k->pv[i].spent || now - k->pv[i].made_ms > GZP_CLOSE_PREVIEW_MS) slot = &k->pv[i];
    if (!slot) {
        slot = &k->pv[0];
        for (int i = 1; i < GZP_CLOSE_PREVIEWS; i++)
            if (k->pv[i].made_ms < slot->made_ms) slot = &k->pv[i];
    }
    RAND_bytes(rnd, sizeof rnd);
    memset(slot, 0, sizeof *slot);
    slot->used = 1;
    slot->made_ms = now;
    memcpy(slot->id, "pv_", 3);
    for (int i = 0; i < 16; i++) snprintf(slot->id + 3 + 2 * i, 3, "%02x", rnd[i]);
    memcpy(slot->scope, scope, 32);
    slot->rate = rate;
    slot->host_sat = pv.host_sat;
    slot->fee_sat = pv.fee_sat;
    gz_jw_obj(w);
    gz_jw_kstr(w, "preview_id", slot->id);
    gz_jw_key(w, "members");
    gz_jw_arr(w);
    for (uint32_t j = 1; j <= pv.n_members && j <= 32; j++) {
        gz_jw_obj(w);
        gz_jw_kint(w, "member", j);
        gz_jw_kint(w, "amount_sat", (int64_t)pv.member_sat[j - 1]);
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    gz_jw_kint(w, "host_sat", (int64_t)pv.host_sat);
    gz_jw_kint(w, "fee_sat", (int64_t)pv.fee_sat);
    gz_jw_kint(w, "anchor_sat", (int64_t)pv.anchor_sat);
    gz_jw_kint(w, "vsize", pv.vsize);
    gz_jw_kint(w, "feerate_sat_kvb", (int64_t)rate);
    gz_jw_kraw(w, "blocked_by", "[]");   /* INTERIM: no member is owed anything, so none blocks */
    gz_jw_end_obj(w);
    gzp_log("close-preview id=%s host_sat=%llu fee_sat=%llu rate=%llu", slot->id, (unsigned long long)pv.host_sat,
            (unsigned long long)pv.fee_sat, (unsigned long long)rate);
    return 200;
}

static int start(gzp_api_t *a, const gz_api_call *c, gz_api_error *err)
{
    gzp_close_t *k = a->close;
    gz_node_close_view_t v;
    gz_node_close_preview_t pv;
    gzp_close_preview_t *p = NULL;
    const char *pid = jstr(c->body, "preview_id"), *cf = jstr(c->body, "confirm"), *why;
    uint8_t scope[32], r4[4];
    int st;
    if ((st = view_of(a, c, scope, &v, err)) != 0) return st;
    if (!v.host) return fail(err, 409, "member_factory", NULL);
    for (int i = 0; pid && i < GZP_CLOSE_PREVIEWS; i++)
        if (k->pv[i].used && strcmp(k->pv[i].id, pid) == 0) p = &k->pv[i];
    if (!p || p->spent || gzp_mono_ms() - p->made_ms > GZP_CLOSE_PREVIEW_MS || memcmp(p->scope, scope, 32) != 0)
        return fail(err, 409, "preview_expired", "/preview_id");
    if (!cf || strcmp(cf, "close") != 0) return fail(err, 409, "confirm_mismatch", "/confirm");
    if ((why = gz_node_close_preview(*a->node, scope, p->rate, &pv)) != NULL) {
        if (!strcmp(why, "already_closing")) return fail(err, 409, why, NULL);
        if (!strcmp(why, "chain_in_doubt")) return fail(err, 503, why, NULL);
        return fail(err, 409, why, NULL);
    }
    if (pv.host_sat != p->host_sat || pv.fee_sat != p->fee_sat) return fail(err, 409, "preview_stale", NULL);
    if (c->phase == GZ_API_PHASE_CHECK) return 0;
    p->spent = 1;
    gz_put_u32(r4, (uint32_t)p->rate);
    gzp_log("close-confirm id=%s host_sat=%llu", p->id, (unsigned long long)p->host_sat);
    return send_close(a, c, GZ_CMD_CLOSE, scope, r4, 4, err);
}

int gzp_close_call(struct gzp_api *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    gz_node_close_view_t v;
    uint8_t scope[32];
    int st;
    if (!a->close) return fail(err, 503, "close_unavailable", NULL);
    switch (c->id) {
    case GZ_API_C_CLOSE_GET:
        if ((st = view_of(a, c, scope, &v, err)) != 0) return st;
        close_json(w, &v);
        return 200;
    case GZ_API_C_CLOSE_APPROVE:
    case GZ_API_C_CLOSE_DECLINE: return word(a, c, err);
    case GZ_API_C_CLOSE_PREVIEW: return preview(a, c, w, err);
    case GZ_API_C_CLOSE: return start(a, c, err);
    default: return -1;
    }
}

void gzp_close_answer(struct gzp_api *a, const char *request_id, gz_jw *w)
{
    gzp_close_t *k = a->close;
    gz_node_close_view_t v;
    for (int i = 0; k && request_id && i < GZP_CLOSE_PREVIEWS; i++) {
        if (!k->sent[i].used || strcmp(k->sent[i].rid, request_id) != 0) continue;
        if (a->node && *a->node && gz_node_close_view(*a->node, k->sent[i].scope, &v)) {
            close_json(w, &v);
            return;
        }
    }
    gz_jw_raw(w, "{}");
}

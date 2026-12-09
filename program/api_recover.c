/* SPDX-License-Identifier: MIT */
/* The host's recovery through the local API: see api_recover.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include "gazpacho/api_json.h"
#include "gazpacho/command.h"
#include "gazpacho/funding.h"
#include "gazpacho/node_exit.h"
#include "gazpacho/signer.h"
#include "gazpacho/wallet_tx.h"
#include "api.h"
#include "api_lobby.h"
#include "api_recover.h"

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

static const char *jstr(const gz_json *b, const char *k)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

static int err409(gz_api_error *err, const char *code, const char *params)
{
    gz_api_err_set(err, code, NULL, params ? "%s" : NULL, params);
    return 409;
}

/* A txid in display order (reversed). */
static void txid_hex(const uint8_t t[32], char out[65])
{
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", t[31 - i]);
}

static void kout(gz_jw *w, const char *k, const gz_outpoint_t *o)
{
    char h[65], s[80];
    txid_hex(o->txid, h);
    snprintf(s, sizeof s, "%s:%u", h, (unsigned)o->vout);
    if (k) gz_jw_kstr(w, k, s);
    else gz_jw_str(w, s);
}

static const char *held_why(uint8_t why)
{
    switch (why) {
    case GZ_XE_HELD_OWED: return "member_owed";
    case GZ_XE_HELD_WATCH: return "watch_failed";
    case GZ_XE_HELD_ELSEWHERE: return "spent_elsewhere";
    case GZ_XE_HELD_FLOOR: return "below_floor";
    case GZ_XE_HELD_NO_LEAF: return "no_host_leaf";
    default: return "held";
    }
}

/* The engine of {id}: 0, or the HTTP status with err set. */
static int engine_of(gzp_api_t *a, const gz_api_call *c, uint8_t scope[32], const gz_xe_t **x, gz_node_exit_key_t *key,
                     uint32_t *dest, int *held, gz_api_error *err)
{
    gzp_recover_t *r = a->recover;
    if (!r || !r->node || !*r->node || !r->ep || !r->wport) {
        gz_api_err_set(err, "not_host_factory", NULL, NULL);
        return 404;
    }
    /* fac_X is the factory of the hosted lobby lob_X (factories have no id of their own before 1.0.0) */
    char lob[GZ_LOCAL_ID_MAX + 1];
    if (!c->path_id || strncmp(c->path_id, "fac_", 4) != 0 || strlen(c->path_id) > GZ_LOCAL_ID_MAX) {
        gz_api_err_set(err, "not_host_factory", NULL, NULL);
        return 404;
    }
    snprintf(lob, sizeof lob, "lob_%s", c->path_id + 4);
    if (!gzp_api_scope_of(a, lob, 1, scope, NULL)) {
        gz_api_err_set(err, "not_host_factory", NULL, NULL);
        return 404;
    }
    if (!a->node_running) {
        gz_api_err_set(err, "node_stopped", NULL, "{\"reason\":\"rebuilding\"}");
        return 503;
    }
    *x = gz_node_exit_engine(*r->node, scope, key, dest, held);
    if (!*x) return err409(err, "no_recovery_plan", NULL);
    return 0;
}

/* The preview, computed now into r->sched and written to `w` when not NULL; `pv` gets its binding. 0, or the
 * HTTP status with err set. */
static int compute(gzp_api_t *a, const gz_api_call *c, gz_jw *w, const char *id, gzp_recover_preview_t *pv,
                   gz_api_error *err)
{
    gzp_recover_t *r = a->recover;
    gz_xe_schedule_t *s;
    const gz_xe_t *x;
    gz_node_exit_key_t key;
    gz_sg_slot_t slot;
    uint32_t dest, mark = 0;
    int held, st, start_now, reserved;
    gz_xe_pv_err_t pe;
    char addr[128], hex[65];
    uint64_t back = 0, fees = 0, left = 0, held_sat = 0;
    uint8_t first[32];
    memset(pv, 0, sizeof *pv);
    if ((st = engine_of(a, c, pv->scope, &x, &key, &dest, &held, err)) != 0) return st;
    if (!r->sched && !(r->sched = malloc(sizeof *r->sched))) abort();
    s = r->sched;
    start_now = !x->started;
    pe = gz_xe_preview_host(x, x->tip, start_now, s);
    switch (pe) {
    case GZ_XE_PV_OK: break;
    case GZ_XE_PV_NO_PLAN: return err409(err, "no_recovery_plan", NULL);
    case GZ_XE_PV_PAYOUT: return err409(err, "payout_tree", NULL);
    case GZ_XE_PV_IN_DOUBT: return err409(err, "chain_in_doubt", "{\"reason\":\"engine\"}");
    case GZ_XE_PV_ENDED: return err409(err, "nothing_to_recover", NULL);
    default: return err409(err, "chain_in_doubt", "{\"reason\":\"preview\"}");
    }
    /* After a start the call would add nothing: the release path is not built (TENTATIVE) */
    if (x->started) {
        char p[64];
        snprintf(p, sizeof p, "{\"first_valid_height\":%u}", (unsigned)s->first_valid);
        return err409(err, "not_yet", p);
    }
    if (s->n_tx == 0) return err409(err, "nothing_to_recover", NULL);
    {
        int sweeps = 0, owed = 0;
        for (size_t i = 0; i < s->n_tx; i++) sweeps += s->tx[i].kind == GZ_XE_PV_SWEEP;
        for (size_t i = 0; i < s->n_held; i++) owed += s->held[i].why == GZ_XE_HELD_OWED;
        if (!sweeps && owed) return err409(err, "member_owed", NULL);
    }
    /* No sweep without the signer's own tree: fail closed (TENTATIVE) */
    if (!held || !r->ep->on) return err409(err, "no_recovery_plan", "{\"reason\":\"recovery_unheld\"}");
    /* The destination: the saved one, else the index the take would use now, not taken */
    reserved = dest != GZ_NODE_EXIT_NO_PIN;
    if (reserved) {
        if (!gzp_wport_receive_address(r->wport, dest, addr, sizeof addr)) return err409(err, "coins_unknown", NULL);
        mark = gzp_wport_receive_mark(r->wport);
    } else if (gzp_wport_peek_receive(r->wport, &dest, &mark, addr, sizeof addr) != GZP_ADDR_OK) {
        gz_api_err_set(err, "coins_unknown", NULL, NULL);
        return 409;
    }
    memset(&slot, 0, sizeof slot);
    memcpy(slot.scope, key.scope, 32);
    slot.epoch = key.epoch;
    slot.key_index = key.key_index;
    if (w) {
        gz_jw_obj(w);
        if (id) gz_jw_kstr(w, "preview_id", id);
        gz_jw_kint(w, "expires_in_s", GZP_RECOVER_PREVIEW_MS / 1000);
        gz_jw_kint(w, "tip", s->tip);
        gz_jw_kbool(w, "ends_factory_for_members", 1);
        gz_jw_key(w, "destination");
        gz_jw_obj(w);
        gz_jw_kstr(w, "address", addr);
        gz_jw_kint(w, "wallet_index", dest);
        gz_jw_kbool(w, "reserved", reserved);
        gz_jw_end_obj(w);
        gz_jw_key(w, "transactions");
        gz_jw_arr(w);
    }
    memset(first, 0, 32);
    for (size_t i = 0; i < s->n_tx; i++) {
        const gz_xe_pv_tx_t *t = &s->tx[i];
        uint8_t txid[32];
        uint64_t vsize = 0, fee = 0, anchor = 0, out_sat = 0;
        if (t->kind == GZ_XE_PV_TREE) {
            static gzt_tx tx;
            const gz_xe_step_t *k = &x->plan.step[0];
            uint64_t sum = 0;
            size_t base;
            memcpy(txid, x->plan.node[0].txid, 32);
            if (gzt_tx_parse(k->tx, k->len, &tx) != GZT_OK || !gz_fund_tx_vsize(k->tx, k->len, &vsize, &base))
                return err409(err, "chain_in_doubt", "{\"reason\":\"kickoff\"}");
            for (uint32_t o = 0; o < tx.n_out; o++) {
                sum += tx.out[o].value;
                if (tx.out[o].script_len == 4 && memcmp(tx.out[o].script, P2A, 4) == 0) anchor += tx.out[o].value;
            }
            fee = x->plan.node[0].in_amount - sum;
            fees += fee;
            left += anchor;
            if (w) {
                gz_jw_obj(w);
                gz_jw_kstr(w, "kind", "tree");
                txid_hex(txid, hex);
                gz_jw_kstr(w, "txid", hex);
                gz_jw_key(w, "spends");
                gz_jw_arr(w);
                kout(w, NULL, &x->plan.funding);
                gz_jw_end_arr(w);
                gz_jw_kint(w, "valid_from_tip", t->tip);
                gz_jw_kint(w, "vsize", (int64_t)vsize);
                gz_jw_kint(w, "fee_sat", (int64_t)fee);
                gz_jw_kstr(w, "fee_paid", "prepaid_in_tree");
                gz_jw_kint(w, "anchor_sat", (int64_t)anchor);
                gz_jw_kstr(w, "anchor", "left_on_chain");
                gz_jw_end_obj(w);
            }
        } else {
            gz_sg_sweep_in_t in[GZ_SG_SWEEP_MAX_IN];
            gz_sg_err_t e;
            if (t->n_in == 0 || t->n_in > GZ_SG_SWEEP_MAX_IN) return err409(err, "chain_in_doubt", "{\"reason\":\"inputs\"}");
            for (uint32_t j = 0; j < t->n_in; j++) {
                const gz_xe_sweep_in_t *q = &s->in[t->first_in + j];
                memcpy(in[j].txid, q->outpoint.txid, 32);
                in[j].vout = q->outpoint.vout;
                in[j].sequence = gzp_exit_sweep_sequence(q->csv);   /* as the exit port signs it (exitport.h) */
            }
            /* the size at no fee, then the txid at the fee the engine's rate gives (exitport.c, the same two steps) */
            e = gz_sg_host_sweep_preview(r->ep->sg, &slot, in, t->n_in, t->locktime, dest, mark, 0, txid, &vsize);
            if (e == GZ_SG_OK) {
                fee = gz_fund_fee(t->rate, vsize);
                e = gz_sg_host_sweep_preview(r->ep->sg, &slot, in, t->n_in, t->locktime, dest, mark, fee, txid, &vsize);
            }
            if (e != GZ_SG_OK) {
                char p[48];
                snprintf(p, sizeof p, "{\"signer\":%d}", (int)e);
                return err409(err, "chain_in_doubt", p);
            }
            out_sat = t->amount_in - fee;
            back += out_sat;
            fees += fee;
            if (w) {
                gz_jw_obj(w);
                gz_jw_kstr(w, "kind", "sweep");
                txid_hex(txid, hex);
                gz_jw_kstr(w, "txid", hex);
                gz_jw_key(w, "spends");
                gz_jw_arr(w);
                for (uint32_t j = 0; j < t->n_in; j++) kout(w, NULL, &s->in[t->first_in + j].outpoint);
                gz_jw_end_arr(w);
                gz_jw_kint(w, "amount_in_sat", (int64_t)t->amount_in);
                gz_jw_kint(w, "valid_from_tip", t->tip);
                gz_jw_kint(w, "mined_from_block", (int64_t)t->tip + 1);
                gz_jw_kint(w, "locktime", t->locktime);
                gz_jw_kint(w, "vsize", (int64_t)vsize);
                gz_jw_kint(w, "fee_sat", (int64_t)fee);
                gz_jw_kint(w, "out_sat", (int64_t)out_sat);
                gz_jw_end_obj(w);
            }
        }
        if (i == 0) memcpy(first, txid, 32);
    }
    for (size_t i = 0; i < s->n_held; i++) {
        /* the amount held: the plan's, by its node and output kind */
        const gz_xe_node_t *nd = &x->plan.node[s->held[i].node];
        held_sat += s->held[i].what == GZ_XE_OUT_CHANNEL ? nd->chan_amount
                  : s->held[i].what == GZ_XE_OUT_SPARE ? nd->spare_amount : nd->in_amount;
    }
    if (w) {
        gz_jw_end_arr(w);
        gz_jw_key(w, "held");
        gz_jw_arr(w);
        for (size_t i = 0; i < s->n_held; i++) {
            const gz_xe_node_t *nd = &x->plan.node[s->held[i].node];
            gz_jw_obj(w);
            kout(w, "outpoint", &s->held[i].outpoint);
            gz_jw_kstr(w, "why", held_why(s->held[i].why));
            if (s->held[i].why == GZ_XE_HELD_OWED) {
                gz_jw_key(w, "members");
                gz_jw_arr(w);
                for (uint16_t m = nd->first; m < nd->first + nd->count; m++)
                    if (x->plan.owed[m / 8] & (1u << (m % 8))) gz_jw_int(w, m);
                gz_jw_end_arr(w);
            }
            gz_jw_end_obj(w);
        }
        gz_jw_end_arr(w);
        gz_jw_kraw(w, "releases", "[]");
        gz_jw_kint(w, "factory_amount_sat", (int64_t)x->plan.node[0].in_amount);
        gz_jw_kint(w, "back_sat", (int64_t)back);
        gz_jw_kint(w, "fees_sat", (int64_t)fees);
        gz_jw_kint(w, "left_on_chain_sat", (int64_t)left);
        gz_jw_kint(w, "held_sat", (int64_t)held_sat);
        gz_jw_kint(w, "fee_rate_sat_per_kvb", s->n_tx > 1 ? s->tx[1].rate : GZ_XE_RATE_DEFAULT);
        gz_jw_kstr(w, "assumes",
                   "no member publishes a path before these heights, and the program runs unlocked at each height");
        gz_jw_end_obj(w);
    }
    pv->tip = s->tip;
    pv->rate = s->n_tx > 1 ? s->tx[1].rate : GZ_XE_RATE_DEFAULT;
    pv->dest = dest;
    pv->mark = mark;
    pv->reserved = reserved;
    pv->start_now = start_now;
    memcpy(pv->first_txid, first, 32);
    pv->back_sat = back;
    return 0;
}

static gzp_recover_preview_t *find_preview(gzp_recover_t *r, const char *id)
{
    for (int i = 0; id && i < GZP_RECOVER_PREVIEWS; i++)
        if (r->pv[i].used && strcmp(r->pv[i].id, id) == 0) return &r->pv[i];
    return NULL;
}

static int preview(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    gzp_recover_t *r = a->recover;
    gzp_recover_preview_t pv, *slot = NULL;
    uint8_t rnd[16];
    uint64_t now = gzp_mono_ms();
    int st;
    if (c->body && gz_json_get(c->body, "fee_rate_sat_per_kvb")) {
        /* a rate is for a release after a start; not built (TENTATIVE) */
        gz_api_err_set(err, "bad_value", "/fee_rate_sat_per_kvb", NULL);
        return 400;
    }
    if ((st = compute(a, c, NULL, NULL, &pv, err)) != 0) return st;
    /* a slot: a free one, else the oldest */
    for (int i = 0; i < GZP_RECOVER_PREVIEWS; i++)
        if (!r->pv[i].used || now - r->pv[i].made_ms > GZP_RECOVER_PREVIEW_MS || r->pv[i].spent) {
            slot = &r->pv[i];
            break;
        }
    if (!slot) {
        slot = &r->pv[0];
        for (int i = 1; i < GZP_RECOVER_PREVIEWS; i++)
            if (r->pv[i].made_ms < slot->made_ms) slot = &r->pv[i];
    }
    RAND_bytes(rnd, sizeof rnd);
    pv.used = 1;
    pv.made_ms = now;
    memcpy(pv.id, "pv_", 3);
    for (int i = 0; i < 16; i++) snprintf(pv.id + 3 + 2 * i, 3, "%02x", rnd[i]);
    *slot = pv;
    /* the body, with the id: the same computation again, on the same state (one thread) */
    {
        gzp_recover_preview_t again;
        if ((st = compute(a, c, w, slot->id, &again, err)) != 0) {
            slot->used = 0;
            return st;
        }
    }
    gzp_log("recover-preview scope=%02x%02x%02x%02x id=%s back_sat=%llu dest=%u", slot->scope[0], slot->scope[1],
            slot->scope[2], slot->scope[3], slot->id, (unsigned long long)slot->back_sat, (unsigned)slot->dest);
    return 200;
}

static int confirm(gzp_api_t *a, const gz_api_call *c, gz_api_error *err)
{
    gzp_recover_t *r = a->recover;
    gzp_recover_preview_t *pv, now;
    const gz_json *bs = c->body ? gz_json_get(c->body, "confirm_back_sat") : NULL;
    const char *cf = jstr(c->body, "confirm");
    uint8_t args[128], d[32];
    size_t at = 0;
    int st;
    uint8_t u[4];
    if (!r) {
        gz_api_err_set(err, "not_host_factory", NULL, NULL);
        return 404;
    }
    pv = find_preview(r, jstr(c->body, "preview_id"));
    /* 7.4: older than 10 minutes, spent, of another factory, or the state it was bound to has moved */
    if (!pv || pv->spent || gzp_mono_ms() - pv->made_ms > GZP_RECOVER_PREVIEW_MS) return err409(err, "preview_expired", NULL);
    if ((st = compute(a, c, NULL, NULL, &now, err)) != 0) return st;
    if (memcmp(now.scope, pv->scope, 32) != 0 || now.tip != pv->tip || memcmp(now.first_txid, pv->first_txid, 32) != 0 ||
        now.dest != pv->dest || now.mark != pv->mark || now.rate != pv->rate || now.back_sat != pv->back_sat ||
        now.start_now != pv->start_now)
        return err409(err, "preview_expired", NULL);
    if (!cf || strcmp(cf, "recover") != 0) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm", NULL);
        return 409;
    }
    if (!bs || bs->type != GZ_JSON_INT || (uint64_t)bs->i != pv->back_sat) {
        gz_api_err_set(err, "confirm_mismatch", "/confirm_back_sat", NULL);
        return 409;
    }
    if (c->phase == GZ_API_PHASE_CHECK) return 0;
    /* the passphrase was checked (kind A); the preview is spent before the command, single-use */
    pv->spent = 1;
    gz_put_u32(u, pv->rate);
    if (gz_rec_put(args, sizeof args, &at, 12, pv->scope, 32) != GZ_OK || gz_rec_put(args, sizeof args, &at, 14, u, 4) != GZ_OK)
        return err409(err, "bad_value", NULL);
    for (int i = 0; i < GZP_RECOVER_PREVIEWS; i++)
        if (!r->sent[i].used || i == GZP_RECOVER_PREVIEWS - 1) {
            r->sent[i].used = 1;
            snprintf(r->sent[i].rid, sizeof r->sent[i].rid, "%s", c->request_id ? c->request_id : "");
            memcpy(r->sent[i].scope, pv->scope, 32);
            break;
        }
    (void)d;
    gzp_log("recover-confirm id=%s back_sat=%llu dest=%u", pv->id, (unsigned long long)pv->back_sat, (unsigned)pv->dest);
    return gzp_api_send_command(a, c, GZ_CMD_EXIT_RECOVER, args, at, err);
}

/* recover_progress of the engine (15.6). */
static void progress(gzp_api_t *a, const gz_xe_t *x, gz_jw *w)
{
    gzp_recover_t *r = a->recover;
    char hex[65];
    gz_jw_obj(w);
    gz_jw_kstr(w, "started_by", x->reason == GZ_XE_WHY_HOST_RECOVER ? "host" : "automatic");
    gz_jw_key(w, "steps");
    gz_jw_arr(w);
    if (x->plan.n_steps > 0) {
        uint8_t stt = x->st[0].state;
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", "tree");
        txid_hex(x->plan.node[x->plan.step[0].node].txid, hex);
        gz_jw_kstr(w, "txid", hex);
        gz_jw_kstr(w, "state", stt == GZ_XE_ST_BURIED ? "buried" : stt == GZ_XE_ST_CONFIRMED ? "confirmed"
                                : stt == GZ_XE_ST_SENT ? "sent" : "pending");
        gz_jw_end_obj(w);
    }
    for (size_t i = 0; i < GZ_XE_MAX_SWEEPS; i++) {
        if (!x->sweep[i].used) continue;
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", "sweep");
        txid_hex(x->sweep[i].txid, hex);
        gz_jw_kstr(w, "txid", hex);
        gz_jw_kstr(w, "state", "sent");
        gz_jw_knull(w, "sweep_done");
        gz_jw_end_obj(w);
    }
    for (size_t i = 0; i < x->n_old && i < GZ_XE_OLD_SWEEPS; i++) {
        gz_jw_obj(w);
        gz_jw_kstr(w, "kind", "sweep");
        txid_hex(x->old_sweep[i], hex);
        gz_jw_kstr(w, "txid", hex);
        gz_jw_kstr(w, "state", "done");
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    if (!x->ended && r->sched && gz_xe_preview_host(x, x->tip, 0, r->sched) == GZ_XE_PV_OK && r->sched->first_valid)
        gz_jw_kint(w, "first_valid_height", r->sched->first_valid);
    else
        gz_jw_knull(w, "first_valid_height");
    gz_jw_kbool(w, "done", x->ended);
    if (!x->ended) gz_jw_knull(w, "ended_how");
    else gz_jw_kstr(w, "ended_how", x->ended_how == GZ_XE_END_HOST_RECOVERED ? "host_timeout_recovered"
                                    : x->ended_how == GZ_XE_END_FUNDING_SPENT ? "funding_spent_elsewhere" : "other");
    gz_jw_end_obj(w);
}

static int get_progress(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    const gz_xe_t *x;
    gz_node_exit_key_t key;
    uint32_t dest;
    int held, st;
    uint8_t scope[32];
    if ((st = engine_of(a, c, scope, &x, &key, &dest, &held, err)) != 0) return st;
    if (!x->started) {
        gz_api_err_set(err, "not_recovering", NULL, NULL);
        return 409;
    }
    if (!a->recover->sched && !(a->recover->sched = malloc(sizeof *a->recover->sched))) abort();
    progress(a, x, w);
    return 200;
}

int gzp_recover_call(struct gzp_api *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    switch (c->id) {
    case GZ_API_C_RECOVER_PREVIEW: return preview(a, c, w, err);
    case GZ_API_C_RECOVER: return confirm(a, c, err);
    case GZ_API_C_RECOVER_GET: return get_progress(a, c, w, err);
    default: return -1;
    }
}

void gzp_recover_answer(struct gzp_api *a, const char *request_id, gz_jw *w)
{
    gzp_recover_t *r = a->recover;
    for (int i = 0; r && request_id && i < GZP_RECOVER_PREVIEWS; i++) {
        const gz_xe_t *x;
        if (!r->sent[i].used || strcmp(r->sent[i].rid, request_id) != 0) continue;
        x = r->node && *r->node ? gz_node_exit_engine(*r->node, r->sent[i].scope, NULL, NULL, NULL) : NULL;
        if (x && x->started) {
            if (!r->sched && !(r->sched = malloc(sizeof *r->sched))) abort();
            progress(a, x, w);
            return;
        }
    }
    gz_jw_raw(w, "{}");
}

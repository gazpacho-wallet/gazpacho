/* The exit engines in the composite (P4, core half; docs/notes/p4-exit-wiring.md).
 *
 * One node-wide engine, ENG_EXIT, over up to GZ_NODE_EXIT_PLANS factory exits
 * (as many as the exit memory holds), at most GZ_NODE_MAX_EXITS of them started,
 * each a gz_xe_t (core/exit) in the caller's exit memory, keyed by scope. It
 * owns area 0x0007 (Exit) and reads 0x0008 (Watch: spend_seen). Member exits
 * only: a host's factory is noted as such and its leave-alone refused (the
 * host's recovery is P5, with its own watch design).
 *
 * The Live hand-off (gz_c_exit_live) makes and saves the member's plan, with
 * the M5 gate filled from the composite's channel state (gz_c_channel_state),
 * never from the caller. Leave-alone (0x0701, 0x0702) starts the exit. Chain
 * events reach every exit; each ignores what is not its own. */
#include "internal.h"
#ifdef GZ_TEST_KINDS
#include "gazpacho/test_engine.h"
#endif
#include "gazpacho/exit_engine.h"
#include "gazpacho/view.h"
#include "gazpacho/tree.h"
#include <stdint.h>
#include <string.h>

static gz_status_t xs_note(gz_node_t *c, const uint8_t scope[32], const char *what, uint64_t why, gz_action_list_t *out);
static void xs_pend_add(gz_node_t *c, const uint8_t scope[32]);
static void xs_pend_drop(gz_node_t *c, const uint8_t scope[32]);
static gz_status_t xs_plan_lines(gz_node_t *c, const gz_xe_t *x, gz_action_list_t *out);
static int xs_retire_ended(gz_node_t *c);
static int xs_is_ended(const gz_node_t *c, const uint8_t scope[32]);
static gz_status_t xs_retry(gz_node_t *c, gz_action_list_t *out);
static gz_status_t xs_save_mark(gz_node_t *c, const uint8_t scope[32], int why, gz_action_list_t *out);
static int xs_live_add(gz_node_t *c, const uint8_t scope[32]);

/* Why a factory has no exit to start (the answer to leave-alone). */
enum { XS_NONE = 0, XS_HOST = 1, XS_NOT_TREE_HALF = 2 };

size_t gz_node_exit_size(void)
{
    return (size_t)GZ_NODE_EXIT_PLANS * sizeof(gz_xe_t);
}

/* ---- the table ------------------------------------------------------------ */

/* By the stride held in the node, never a constant (internal.h, xs_stride). */
static gz_xe_t *xs_at(gz_node_t *c, size_t i)
{
    return (gz_xe_t *)(void *)((uint8_t *)c->xs_mem + i * c->xs_stride);
}

static int xs_find(gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++)
        if (c->xs_used[i] && memcmp(xs_at(c, i)->scope, scope, 32) == 0) return (int)i;
    return -1;
}

/* A slot for `scope`: the one it has, or a free one made for it. -1: full. */
static int xs_slot(gz_node_t *c, const uint8_t scope[32])
{
    int i = xs_find(c, scope);
    if (i >= 0) return i;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1 && !xs_retire_ended(c)) break;   /* full: an ended exit gives its place */
        for (size_t k = 0; k < c->xs_cap; k++) {
            if (c->xs_used[k]) continue;
            if (gz_xe_init(xs_at(c, k), scope, NULL) != GZ_OK) return -1;
            c->xs_used[k] = 1;
            c->xs_id[k][0] = 0;
            c->xs_view_hash[k] = 0;
            c->xs_last_id[k][0] = 0;
            return (int)k;
        }
    }
    return -1;
}

static int xs_mark_of(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++)
        if (c->xs_mark[i].why && memcmp(c->xs_mark[i].scope, scope, 32) == 0) return c->xs_mark[i].why;
    return XS_NONE;
}

static void xs_set_mark(gz_node_t *c, const uint8_t scope[32], int why)
{
    size_t free_at = GZ_NODE_EXIT_PLANS;
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
        if (c->xs_mark[i].why && memcmp(c->xs_mark[i].scope, scope, 32) == 0) {
            c->xs_mark[i].why = (uint8_t)why;
            return;
        }
        if (!c->xs_mark[i].why && free_at == GZ_NODE_EXIT_PLANS) free_at = i;
    }
    if (free_at == GZ_NODE_EXIT_PLANS) free_at = c->xs_mark_next++ % GZ_NODE_EXIT_PLANS;   /* the oldest gives way */
    memcpy(c->xs_mark[free_at].scope, scope, 32);
    c->xs_mark[free_at].why = (uint8_t)why;
}

int gz_xs_on(const gz_node_t *c)
{
    return c->xs_mem != NULL;
}

void gz_xs_init(gz_node_t *c)
{
    /* At least one gz_xe_t, aligned for one (a caller's malloc is). */
    if (c->cfg.exit_mem && c->cfg.exit_mem_size >= sizeof(gz_xe_t) &&
        (uintptr_t)c->cfg.exit_mem % _Alignof(gz_xe_t) == 0) {
        size_t n = c->cfg.exit_mem_size / sizeof(gz_xe_t);
        c->xs_mem = c->cfg.exit_mem;
        c->xs_stride = sizeof(gz_xe_t);
        c->xs_cap = n < GZ_NODE_EXIT_PLANS ? n : GZ_NODE_EXIT_PLANS;
    }
}

/* ---- the channel state behind the M5 gate ----------------------------------- */

void gz_c_channel_state(const gz_node_t *c, const uint8_t scope[32], int *has_channel, uint64_t *balance_sat)
{
    *has_channel = 0;
    *balance_sat = 0;
#ifdef GZ_TEST_KINDS
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++)
        if (c->xs_chan[i].used && memcmp(c->xs_chan[i].scope, scope, 32) == 0) {
            *has_channel = c->xs_chan[i].has;
            *balance_sat = c->xs_chan[i].bal;
        }
#else
    (void)c;
    (void)scope;   /* Slice 1.5: no channel engine, so no channel and no balance */
#endif
}

#ifdef GZ_TEST_KINDS
void gz_c_test_channel(gz_node_t *c, const uint8_t scope[32], int has_channel, uint64_t balance_sat)
{
    size_t k = GZ_NODE_EXIT_PLANS;
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
        if (c->xs_chan[i].used && memcmp(c->xs_chan[i].scope, scope, 32) == 0) { k = i; break; }
        if (!c->xs_chan[i].used && k == GZ_NODE_EXIT_PLANS) k = i;
    }
    if (k == GZ_NODE_EXIT_PLANS) k = 0;
    c->xs_chan[k].used = 1;
    memcpy(c->xs_chan[k].scope, scope, 32);
    c->xs_chan[k].has = has_channel;
    c->xs_chan[k].bal = balance_sat;
}

void gz_c_test_exit_arm_scope(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    memcpy(c->xs_arm_scope, scope, 32);
    c->xs_arm_has_funding = funding != NULL;
    if (funding) c->xs_arm_funding = *funding;
    c->xs_arm_by_scope = 1;
}

void gz_c_test_exit_verify(gz_node_t *c, int (*verify)(void *ctx, const uint8_t *tx, size_t len, uint64_t amount,
                                                     const uint8_t script[34]))
{
    c->xs_test_verify = verify;
}

void gz_c_test_exit_arm(gz_node_t *c, const void *tree_in, uint32_t member, const uint8_t own_key[33])
{
    c->xs_arm_in = tree_in;
    c->xs_arm_member = member;
    memcpy(c->xs_arm_key, own_key, 33);
}
#endif

/* ---- the Live hand-off -------------------------------------------------------- */

gz_status_t gz_c_exit_live(gz_node_t *c, const void *tree_in, uint32_t member, const uint8_t own_key[33],
                           gz_action_list_t *out)
{
    gz_xe_tree_in_t in;
    gz_xe_plan_err_t e;
    int refused = 0, i;
    if (!tree_in || !own_key) return GZ_ERR_ARGUMENT;
    in = *(const gz_xe_tree_in_t *)tree_in;
    if (!gz_xs_on(c)) return GZ_OK;               /* no exit memory: nothing to keep */
    if (c->cfg.host) {                            /* the host's recovery is P5 */
        xs_set_mark(c, in.scope, XS_HOST);
        return GZ_OK;
    }
    /* M5: from the composite's state, never the caller's. */
    gz_c_channel_state(c, in.scope, &in.has_channel, &in.balance_sat);
    e = gz_xe_plan_member(&in, member, own_key, &c->xs_plan);
    if (e == GZ_XE_PLAN_NOT_TREE_HALF) {
        xs_set_mark(c, in.scope, XS_NOT_TREE_HALF);
        return xs_save_mark(c, in.scope, XS_NOT_TREE_HALF, out);   /* kept across a start (L5) */
    }
    if (e != GZ_XE_PLAN_OK) {                    /* loud: the tree was C1's, so this is a fault (H3) */
        c->xs_failed++;
        return xs_note(c, in.scope, "exit-no-plan: the plan refused the tree", (uint64_t)e, out);
    }
    if ((i = xs_slot(c, in.scope)) < 0) {         /* loud, and tried again (H2, H3) */
        c->xs_failed++;
        return xs_note(c, in.scope, "exit-table-full: no place for the plan", (uint64_t)c->xs_cap, out);
    }
    gz_status_t st = gz_xe_set_plan(xs_at(c, (size_t)i), &c->xs_plan, out, &refused);
    if (st == GZ_OK && refused) c->xs_used[i] = xs_at(c, (size_t)i)->have_plan;
    if (st == GZ_OK && !refused) {
        xs_pend_drop(c, in.scope);
        st = xs_plan_lines(c, xs_at(c, (size_t)i), out);
    }
    return st;
}

#define XS_LIVE (2u * GZ_NODE_EXIT_PLANS)   /* Live factories remembered: the funding engine's, with room */

/* ---- Live, kept (the crypto re-check of #135: no Live factory without a plan) ---- */

static int xs_live_find(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t k = 0; k < XS_LIVE; k++)
        if (c->xs_live[k].used && memcmp(c->xs_live[k].scope, scope, 32) == 0) return (int)k;
    return -1;
}

/* Remember `scope` Live (the oldest gives way when the table is full: its
 * plan, if any, still answers). */
static int xs_live_add(gz_node_t *c, const uint8_t scope[32])
{
    int k = xs_live_find(c, scope);
    if (k >= 0) return k;
    for (size_t i = 0; i < XS_LIVE; i++)
        if (!c->xs_live[i].used) { k = (int)i; break; }
    if (k < 0) k = (int)(c->xs_live_next++ % XS_LIVE);
    c->xs_live[k].used = 1;
    c->xs_live[k].id[0] = 0;
    memcpy(c->xs_live[k].scope, scope, 32);
    return k;
}

/* Live: saved once per funding outpoint (GZ_XS_REC_LIVE: 0 scope, 2 the
 * funding outpoint, txid and u32 vout), so that a start knows it, and which
 * attempt went Live, whatever the plan's fate. */
static gz_status_t xs_mark_live(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding,
                                gz_action_list_t *out)
{
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    int k = xs_live_find(c, scope);
    if (k >= 0 && (!funding || (c->xs_live[k].has_funding && memcmp(&c->xs_live[k].funding.txid, funding->txid, 32) == 0 &&
                                c->xs_live[k].funding.vout == funding->vout)))
        return GZ_OK;
    k = xs_live_add(c, scope);
    if (funding) {
        c->xs_live[k].has_funding = 1;
        c->xs_live[k].funding = *funding;
    }
    c->xs_rec_at = 0;
    if (gz_rec_put(c->xs_rec, sizeof c->xs_rec, &c->xs_rec_at, 0, scope, 32) != GZ_OK) return gz_c_bug(c, ENG_EXIT);
    if (funding) {
        uint8_t o[36];
        memcpy(o, funding->txid, 32);
        gz_put_u32(o + 32, funding->vout);
        if (gz_rec_put(c->xs_rec, sizeof c->xs_rec, &c->xs_rec_at, 2, o, 36) != GZ_OK) return gz_c_bug(c, ENG_EXIT);
    }
    c->xs_rec_r.type = GZ_XS_REC_LIVE;
    c->xs_rec_r.bytes.data = c->xs_rec;
    c->xs_rec_r.bytes.len = c->xs_rec_at;
    a.u.save.records = &c->xs_rec_r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

/* The reason a Live factory has no exit offered, saved (GZ_XS_REC_LIVE field 4). */
static gz_status_t xs_save_mark(gz_node_t *c, const uint8_t scope[32], int why, gz_action_list_t *out)
{
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    uint8_t w = (uint8_t)why;
    xs_live_add(c, scope);
    c->xs_rec_at = 0;
    if (gz_rec_put(c->xs_rec, sizeof c->xs_rec, &c->xs_rec_at, 0, scope, 32) != GZ_OK ||
        gz_rec_put(c->xs_rec, sizeof c->xs_rec, &c->xs_rec_at, 4, &w, 1) != GZ_OK)
        return gz_c_bug(c, ENG_EXIT);
    c->xs_rec_r.type = GZ_XS_REC_LIVE;
    c->xs_rec_r.bytes.data = c->xs_rec;
    c->xs_rec_r.bytes.len = c->xs_rec_at;
    a.u.save.records = &c->xs_rec_r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

/* Plan i is the one to publish (reviews of P4, H1): held, and either begun
 * (its own path, whatever comes), or made for the funding output that went
 * Live, or Live's funding not known yet. A plan of another attempt's funding
 * is never offered: leave-alone answers 409 no_exit_plan, the view says the
 * plan is missing, and it is made again at every tip until it can be. */
static int xs_plan_current(const gz_node_t *c, int i)
{
    const gz_xe_t *x;
    int lv;
    if (i < 0 || !c->xs_used[i]) return 0;
    x = xs_at((gz_node_t *)c, (size_t)i);
    if (!x->have_plan) return 0;
    if (x->started || x->ended) return 1;
    if ((lv = xs_live_find(c, x->scope)) < 0 || !c->xs_live[lv].has_funding) return 1;
    return memcmp(x->plan.funding.txid, c->xs_live[lv].funding.txid, 32) == 0 &&
           x->plan.funding.vout == c->xs_live[lv].funding.vout;
}

void gz_xs_want_plan(gz_node_t *c, const uint8_t scope[32])
{
    if (!gz_xs_on(c) || c->cfg.host) return;
    if (xs_plan_current(c, xs_find(c, scope))) return;
    xs_pend_add(c, scope);
}

/* The plan from the signing engine's records and the lobby's terms. */
static gz_status_t xs_plan_scope(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out)
{
    int lv = xs_live_find(c, scope), i = xs_find(c, scope);
    const gz_outpoint_t *funding = lv >= 0 && c->xs_live[lv].has_funding ? &c->xs_live[lv].funding : NULL;
    /* A plan of another attempt's tree (made at an older ack), not started:
     * made again from the round whose funding went Live (review of #137, H2). */
    if (xs_plan_current(c, i)) return xs_pend_drop(c, scope), GZ_OK;
    xs_pend_add(c, scope);                        /* until a plan is saved, tried at every tip (H3) */
    int why = gz_sg_exit_input(c, scope, funding, &c->xs_tin, &c->xs_member, c->xs_key);
    if (why == 0) return gz_c_exit_live(c, &c->xs_tin, c->xs_member, c->xs_key, out);
    c->xs_failed++;
    return xs_note(c, scope, "exit-no-tree: no completed round with the path's finals, lobby or rebuilt tree", (uint64_t)why,
                   out);
}

gz_status_t gz_c_exit_live_scope(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding,
                                 gz_action_list_t *out)
{
    gz_status_t st;
    if (!gz_xs_on(c)) return GZ_OK;
    if (c->cfg.host) {
        xs_set_mark(c, scope, XS_HOST);
        return GZ_OK;
    }
    if ((st = xs_mark_live(c, scope, funding, out)) != GZ_OK) return st;
    return xs_plan_scope(c, scope, out);
}

/* The plan saved, said: its steps and their txids (display order), one line
 * each, so that a log shows what the member would publish. */
static gz_status_t xs_plan_lines(gz_node_t *c, const gz_xe_t *x, gz_action_list_t *out)
{
    static const char hex[] = "0123456789abcdef";
    char line[160];
    gz_status_t st;
    const gz_xe_plan_t *p = &x->plan;
    size_t n = 0;
    memcpy(line, "exit-plan scope=", 16);
    n = 16;
    for (int k = 0; k < 4; k++) {
        line[n++] = hex[x->scope[k] >> 4];
        line[n++] = hex[x->scope[k] & 15];
    }
    memcpy(line + n, " steps=", 7);
    n += 7;
    line[n++] = (char)('0' + p->n_steps / 10);
    line[n++] = (char)('0' + p->n_steps % 10);
    line[n] = 0;
    if (line[n - 2] == '0') { line[n - 2] = line[n - 1]; line[--n] = 0; }
    if ((st = np_log(c, out, line)) != GZ_OK) return st;
    for (size_t i = 0; i < p->n_steps; i++) {
        const uint8_t *t = p->node[p->step[i].node].txid;
        memcpy(line, "exit-plan-step scope=", 21);
        n = 21;
        for (int k = 0; k < 4; k++) {
            line[n++] = hex[x->scope[k] >> 4];
            line[n++] = hex[x->scope[k] & 15];
        }
        memcpy(line + n, " i=", 3);
        n += 3;
        if (i >= 10) line[n++] = (char)('0' + i / 10);
        line[n++] = (char)('0' + i % 10);
        memcpy(line + n, " txid=", 6);
        n += 6;
        for (int k = 31; k >= 0; k--) {
            line[n++] = hex[t[k] >> 4];
            line[n++] = hex[t[k] & 15];
        }
        line[n] = 0;
        if ((st = np_log(c, out, line)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* ---- loud failures, retried (review of #135, H3) --------------------------- */

/* A log line naming the factory, once per scope and reason this run. */
static gz_status_t xs_note(gz_node_t *c, const uint8_t scope[32], const char *what, uint64_t why, gz_action_list_t *out)
{
    static const char hex[] = "0123456789abcdef";
    char line[160];
    size_t n = 0;
    for (size_t k = 0; k < GZ_NODE_EXIT_PLANS; k++)
        if (c->xs_pend[k].used && memcmp(c->xs_pend[k].scope, scope, 32) == 0) {
            if (c->xs_pend[k].why == why + 1) return GZ_OK;   /* said already */
            c->xs_pend[k].why = why + 1;
        }
    for (const char *p = what; *p && n < 100; p++) line[n++] = *p;
    memcpy(line + n, " scope=", 7);
    n += 7;
    for (int k = 0; k < 4; k++) {
        line[n++] = hex[scope[k] >> 4];
        line[n++] = hex[scope[k] & 15];
    }
    memcpy(line + n, " why=", 5);
    n += 5;
    {
        char d[24];
        int m = 0;
        do d[m++] = (char)('0' + why % 10); while ((why /= 10) && m < 20);
        while (m) line[n++] = d[--m];
    }
    line[n] = 0;
    return np_log(c, out, line);
}

static void xs_pend_add(gz_node_t *c, const uint8_t scope[32])
{
    size_t free_at = GZ_NODE_EXIT_PLANS;
    for (size_t k = 0; k < GZ_NODE_EXIT_PLANS; k++) {
        if (c->xs_pend[k].used && memcmp(c->xs_pend[k].scope, scope, 32) == 0) return;
        if (!c->xs_pend[k].used && free_at == GZ_NODE_EXIT_PLANS) free_at = k;
    }
    if (free_at == GZ_NODE_EXIT_PLANS) return;    /* counted in xs_failed; said in its line */
    c->xs_pend[free_at].used = 1;
    c->xs_pend[free_at].why = 0;
    memcpy(c->xs_pend[free_at].scope, scope, 32);
}

static void xs_pend_drop(gz_node_t *c, const uint8_t scope[32])
{
    for (size_t k = 0; k < GZ_NODE_EXIT_PLANS; k++)
        if (c->xs_pend[k].used && memcmp(c->xs_pend[k].scope, scope, 32) == 0) c->xs_pend[k].used = 0;
}

/* At a tip: every hand-off still without a plan, again. */
static gz_status_t xs_retry(gz_node_t *c, gz_action_list_t *out)
{
    /* One a tip, in turn: a tip's list holds one hand-off's actions (M2). */
    for (size_t n = 0; n < GZ_NODE_EXIT_PLANS; n++) {
        size_t k = (c->xs_pend_rr + n) % GZ_NODE_EXIT_PLANS;
        uint8_t scope[32];
        if (!c->xs_pend[k].used) continue;
        c->xs_pend_rr = (k + 1) % GZ_NODE_EXIT_PLANS;
        memcpy(scope, c->xs_pend[k].scope, 32);
        return xs_plan_scope(c, scope, out);
    }
    return GZ_OK;
}

/* An exit that ended keeps its place (its view, its 409) until a new plan
 * needs one (H2; M5): then the first ended exit gives it back, and its scope
 * stays known as ended for leave-alone (409) and for its own records at the
 * next start. The ring holds the last GZ_NODE_EXIT_PLANS scopes given back:
 * an older one's records at a start take a place again, ended, which gives
 * the same answers. 1 if a place was given back. */
static int xs_retire_ended(gz_node_t *c)
{
    for (size_t i = 0; i < c->xs_cap; i++) {
        uint8_t how = 0;
        if (!c->xs_used[i] || !gz_xe_has_ended(xs_at(c, i), &how)) continue;
        memcpy(c->xs_ended[c->xs_ended_next % GZ_NODE_EXIT_PLANS], xs_at(c, i)->scope, 32);
        c->xs_ended_next++;
        c->xs_used[i] = 0;
        return 1;
    }
    return 0;
}

static int xs_is_ended(const gz_node_t *c, const uint8_t scope[32])
{
    size_t n = c->xs_ended_next < GZ_NODE_EXIT_PLANS ? c->xs_ended_next : GZ_NODE_EXIT_PLANS;
    for (size_t k = 0; k < n; k++)
        if (memcmp(c->xs_ended[k], scope, 32) == 0) return 1;
    return 0;
}

/* ---- load, resume, handle ------------------------------------------------------- */

gz_status_t gz_xs_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_bytes_t v;
    int i;
    if (!gz_xs_on(c)) return GZ_ERR_CORRUPT;      /* records no engine of this node reads */
    if (rec->type == GZ_XS_REC_LIVE) {
        gz_bytes_t o;
        int k;
        if (gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
        if (gz_rec_find(rec->bytes, 4, &o) == 1) {               /* a mark: no exit offered */
            if (o.len != 1 || (o.data[0] != XS_NOT_TREE_HALF && o.data[0] != XS_HOST)) return GZ_ERR_CORRUPT;
            xs_set_mark(c, v.data, o.data[0]);
        }
        k = xs_live_add(c, v.data);
        if (gz_rec_find(rec->bytes, 2, &o) == 1) {
            if (o.len != 36) return GZ_ERR_CORRUPT;
            c->xs_live[k].has_funding = 1;
            memcpy(c->xs_live[k].funding.txid, o.data, 32);
            c->xs_live[k].funding.vout = gz_get_u32(o.data + 32);
        }
        return GZ_OK;
    }
    switch (rec->type) {                          /* M3: an unknown even type is not ours to pass over */
    case GZ_XE_REC_PLAN: case GZ_XE_REC_STARTED: case GZ_XE_REC_STEP: case GZ_XE_REC_SWEEP:
    case GZ_XE_REC_SWEEP_DONE: case GZ_XE_REC_ENDED: case GZ_XE_REC_SEEN:
    case GZ_XE_REC_PAYOUTS_HELD:                  /* W1: the member's payouts, the engine's to check */
        break;
    default:
        return (rec->type & 1u) ? GZ_OK : GZ_ERR_CORRUPT;
    }
    if (gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
    if (xs_is_ended(c, v.data)) return GZ_OK;     /* an ended exit's later records: nothing to hold */
    if ((i = xs_slot(c, v.data)) < 0) return GZ_ERR_CORRUPT;   /* more live plans than the memory holds: loud */
    return gz_xe_load(xs_at(c, (size_t)i), rec, at);
}

static gz_status_t xs_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    gz_status_t st;
    int m = 0;
    *more = 0;
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
        if (!c->xs_used[i]) continue;
        if ((st = gz_xe_resume(xs_at(c, i), out, &m)) != GZ_OK) return st;
    }
    /* Every factory Live without a plan: tried again at the tips (crypto re-check, 1). */
    for (size_t k = 0; k < XS_LIVE; k++)
        if (c->xs_live[k].used) gz_xs_want_plan(c, c->xs_live[k].scope);
    return GZ_OK;
}

/* The preview's id (local-api.md 16.3; reviews of P4, M2): the first 16
 * bytes of a tagged hash of what the confirm would publish, the plan's
 * funding outpoint and each step's txid in order. Any other plan (another
 * attempt's, a remade one) gives another id, so a confirm of what the
 * person was not shown answers 410 preview_expired. */
static void xs_preview_id(const gz_xe_t *x, uint8_t id[16])
{
    gz_sign_sha256_t h;
    uint8_t d[32], v[4];
    gz_sign_tagged_init(&h, "gazpacho/leave-alone-preview");
    gz_sign_sha256_write(&h, x->plan.funding.txid, 32);
    gz_put_u32(v, x->plan.funding.vout);
    gz_sign_sha256_write(&h, v, 4);
    for (size_t k = 0; k < x->plan.n_steps; k++) gz_sign_sha256_write(&h, x->plan.node[x->plan.step[k].node].txid, 32);
    gz_sign_sha256_done(&h, d);
    memcpy(id, d, 16);
}

/* The preview's answer (16.3) as the result's params: its id, and in the
 * tree half nothing of the member's to take out and no fee of its own
 * (the anchors are pre-paid), over at least one block a step. */
static gz_status_t xs_preview_answer(gz_node_t *c, const gz_xe_t *x, gz_bytes_t cmd, gz_action_list_t *out)
{
    static const char hx[] = "0123456789abcdef";
    static const char a[] = "{\"preview_id\":\"", b[] = "\",\"amount_sat_estimate\":0,\"fee_sat_estimate\":0,\"blocks\":";
    char p[160];
    uint8_t id[16];
    size_t n = 0, k;
    unsigned blocks = x->plan.n_steps;
    char num[8];
    size_t nn = 0;
    (void)c;
    xs_preview_id(x, id);
    for (k = 0; a[k]; k++) p[n++] = a[k];
    for (k = 0; k < 16; k++) {
        p[n++] = hx[id[k] >> 4];
        p[n++] = hx[id[k] & 15];
    }
    for (k = 0; b[k]; k++) p[n++] = b[k];
    do num[nn++] = (char)('0' + blocks % 10); while ((blocks /= 10) != 0 && nn < sizeof num);
    while (nn) p[n++] = num[--nn];
    p[n++] = '}';
    p[n] = 0;
    return np_command_result_p(out, cmd, 200, NULL, p);
}

static gz_status_t leave(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t scope;
    int i, refused = 0, why;
    gz_xe_t *x;
    gz_status_t st;
    if (gz_rec_find(cmd, GZ_CMD_REC_ARGS + 2, &scope) != 1 || scope.len != 32)
        return np_command_result(out, cmd, 400, "bad_request");
    why = xs_mark_of(c, scope.data);
    if (c->cfg.host || why == XS_HOST) return np_command_result(out, cmd, 409, "host_factory");
    if (why == XS_NOT_TREE_HALF) return np_command_result(out, cmd, 409, "not_tree_half");
    if (xs_is_ended(c, scope.data)) return np_command_result(out, cmd, 409, "already_exiting");
    if (!xs_plan_current(c, (i = xs_find(c, scope.data))))   /* none, or another attempt's (H1) */
        return xs_live_find(c, scope.data) >= 0 ? np_command_result(out, cmd, 409, "no_exit_plan")
                                                : np_command_result(out, cmd, 404, "no_such_factory");
    x = xs_at(c, (size_t)i);
    if (x->started || x->ended) return np_command_result(out, cmd, 409, "already_exiting");
    {
        /* M5 again at the person's confirm, from the state now (review of #135, M4). */
        int has = 0;
        uint64_t bal = 0;
        gz_c_channel_state(c, scope.data, &has, &bal);
        if (has || bal) return np_command_result(out, cmd, 409, "not_tree_half");
    }
    {
        /* At most GZ_NODE_MAX_EXITS exits started at once: their watches are the budget (H2). */
        size_t n = 0;
        for (size_t k = 0; k < c->xs_cap; k++)
            if (c->xs_used[k] && xs_at(c, k)->started && !xs_at(c, k)->ended) n++;
        if (n >= GZ_NODE_MAX_EXITS) return np_command_result(out, cmd, 409, "too_many_exits");
    }
    if (xs_live_find(c, scope.data) < 0) return np_command_result(out, cmd, 409, "not_live");   /* planned at the ack */
    if (code == GZ_CMD_LEAVE_ALONE_PREVIEW) return xs_preview_answer(c, x, cmd, out);
    {
        /* The confirm echoes the preview (16.3; reviews of P4, M2): its id,
         * which must name the plan held now (410 preview_expired), and the
         * amount it showed (422 confirm_mismatch). Both are required. */
        gz_bytes_t pid, amt;
        uint8_t id[16];
        xs_preview_id(x, id);
        if (gz_rec_find(cmd, GZ_CMD_REC_ARGS + 4, &pid) != 1 || pid.len != 16 || memcmp(pid.data, id, 16) != 0)
            return np_command_result(out, cmd, 410, "preview_expired");
        if (gz_rec_find(cmd, GZ_CMD_REC_ARGS + 6, &amt) != 1 || amt.len != 8 || gz_get_u64(amt.data) != 0)
            return np_command_result(out, cmd, 422, "confirm_mismatch");
    }
    if ((st = gz_xe_begin(x, NULL, GZ_XE_WHY_USER, 0, out, &refused)) != GZ_OK) return st;
    switch (refused) {
    case 0: return np_command_result(out, cmd, 202, NULL);
    case GZ_XE_REFUSED_STARTED: return np_command_result(out, cmd, 409, "already_exiting");
    case GZ_XE_REFUSED_NO_TIP: return np_command_result(out, cmd, 409, "chain_in_doubt");   /* local-api 16.3 (L1) */
    default: return np_command_result(out, cmd, 404, "no_such_factory");
    }
}

gz_status_t gz_xs_command_inline(gz_node_t *c, int eng, gz_action_list_t *out)
{
    gz_bytes_t v;
    uint16_t code = 0;
    (void)eng;
    if (gz_rec_find(c->xs_cmd, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
    if (code == GZ_CMD_LEAVE_ALONE_PREVIEW || code == GZ_CMD_LEAVE_ALONE) return leave(c, code, c->xs_cmd, out);
    return np_command_result(out, c->xs_cmd, 404, "unknown_command");
}

static gz_status_t xs_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    gz_status_t st;
    gz_bytes_t v;
    uint16_t code = 0;
    if (ev->kind == GZ_EVENT_CHAIN) {
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP && (st = xs_retry(c, out)) != GZ_OK) return st;
        for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
            if (!c->xs_used[i]) continue;
            if ((st = gz_xe_handle(xs_at(c, i), ev, out)) != GZ_OK) return st;
        }
        return GZ_OK;
    }
    if (ev->kind != GZ_EVENT_USER_COMMAND) return GZ_OK;   /* confirmations: nothing to do */
    if (gz_rec_find(ev->u.user.bytes, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
#ifdef GZ_TEST_KINDS
    if (code == GZ_TE_CMD_EXIT_LIVE && c->xs_arm_by_scope) {
        c->xs_arm_by_scope = 0;
        if ((st = gz_c_exit_live_scope(c, c->xs_arm_scope, c->xs_arm_has_funding ? &c->xs_arm_funding : NULL, out)) !=
            GZ_OK)
            return st;
        return np_command_result(out, ev->u.user.bytes, 200, NULL);
    }
    if (code == GZ_TE_CMD_EXIT_LIVE) {
        if (!c->xs_arm_in) return np_command_result(out, ev->u.user.bytes, 409, "not_armed");
        st = xs_mark_live(c, ((const gz_xe_tree_in_t *)c->xs_arm_in)->scope, NULL, out);
        if (st == GZ_OK) st = gz_c_exit_live(c, c->xs_arm_in, c->xs_arm_member, c->xs_arm_key, out);
        c->xs_arm_in = NULL;
        if (st != GZ_OK) return st;
        return np_command_result(out, ev->u.user.bytes, 200, NULL);
    }
#endif
    if (code == GZ_CMD_LEAVE_ALONE_PREVIEW || code == GZ_CMD_LEAVE_ALONE) return leave(c, code, ev->u.user.bytes, out);
    return np_command_result(out, ev->u.user.bytes, 404, "unknown_command");
}

/* ---- the factory object (view.h kind 4; local-api.md 16.3) ---------------- */

static uint8_t api_kind(uint8_t node_kind)
{
    switch (node_kind) {
    case GZ_NODE_LEAF_KICKOFF: return GZ_VFA_KIND_LEAF_KICKOFF;
    case GZ_NODE_LEAF_STATE: return GZ_VFA_KIND_LEAF;
    default: return GZ_VFA_KIND_TREE;
    }
}

static size_t xs_body(gz_node_t *c, gz_xe_t *x)
{
    uint8_t *b = c->view.body, v[8];
    size_t cap = sizeof c->view.body, at = 0, left = 0;
    uint8_t how = 0;
    int ended = gz_xe_has_ended(x, &how), risk = 0;
    const gz_xe_plan_t *p = &x->plan;
    if (gz_rec_put(b, cap, &at, GZ_VFA_FINGERPRINT, x->scope, 32) != GZ_OK) return 0;
    v[0] = ended ? GZ_VFA_EXIT_ENDED : x->started ? GZ_VFA_EXIT_EXITING : GZ_VFA_EXIT_READY;
    if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT, v, 1) != GZ_OK) return 0;
    if (x->started) {
        gz_put_u32(v, x->started_tip);
        if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT_STARTED, v, 4) != GZ_OK) return 0;
    }
    if ((size_t)p->n_steps * 34u > sizeof c->xs_steps) return 0;
    for (size_t i = 0; i < p->n_steps; i++) {
        uint8_t *s = c->xs_steps + i * 34u;
        int st = gz_xe_step_state(x, i);
        s[0] = api_kind(p->node[p->step[i].node].kind);
        s[1] = (uint8_t)st;
        memcpy(s + 2, p->node[p->step[i].node].txid, 32);
        if (st != GZ_XE_ST_CONFIRMED && st != GZ_XE_ST_BURIED) left++;
        if (x->st[i].at_risk) risk = 1;
    }
    if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT_STEPS, c->xs_steps, (size_t)p->n_steps * 34u) != GZ_OK) return 0;
    if (!ended) {
        gz_put_u32(v, (uint32_t)left);
        if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT_BLOCKS_LEFT, v, 4) != GZ_OK) return 0;
    }
    gz_put_u64(v, 0);                              /* Slice 1.5: anchor-only children pay no fee */
    if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT_FEE_SO_FAR, v, 8) != GZ_OK) return 0;
    if (ended) {
        v[0] = how;
        if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT_ENDED_HOW, v, 1) != GZ_OK) return 0;
    }
    if (risk) {
        v[0] = 1;
        if (gz_rec_put(b, cap, &at, GZ_VFA_EXIT_AT_RISK, v, 1) != GZ_OK) return 0;
    }
    return at;
}

/* An id for the run, for a factory whose lobby's local id is no longer kept
 * (view.h kind 4): "fac_" and 16 hex digits, drawn once per run and slot. */
static const char *run_id(gz_node_t *c, size_t i)
{
    static const char hex[] = "0123456789abcdef";
    char *id = c->xs_id[i];
    if (!id[0]) {
        uint8_t r[8];
        c->ports.random.fill(c->ports.random.ctx, GZ_RANDOM_ORDINARY, r, sizeof r);
        r[7] ^= (uint8_t)i;                        /* two slots differ even where the port repeats */
        memcpy(id, "fac_", 4);
        for (int k = 0; k < 8; k++) {
            id[4 + 2 * k] = hex[r[k] >> 4];
            id[5 + 2 * k] = hex[r[k] & 15];
        }
        id[20] = 0;
    }
    return id;
}

/* Two ids the same (no libc string calls: the isolation check allows none). */
static int xs_same_id(const char *a, const char *b)
{
    size_t k = 0;
    while (a[k] && a[k] == b[k]) k++;
    return a[k] == b[k];
}

/* The factory object of a Live factory with no plan (GZ_VFA_EXIT_MISSING). */
static gz_status_t xs_missing_view(gz_node_t *c, size_t k, int force, gz_action_list_t *out)
{
    static const char hex[] = "0123456789abcdef";
    uint8_t *b = c->view.body, v = GZ_VFA_EXIT_MISSING;
    size_t at = 0;
    const char *id = gz_api_local_id(c, c->xs_live[k].scope);
    if (!id) {
        if (!c->xs_live[k].id[0]) {
            uint8_t r[8];
            c->ports.random.fill(c->ports.random.ctx, GZ_RANDOM_ORDINARY, r, sizeof r);
            r[7] ^= (uint8_t)(0x80u | k);
            memcpy(c->xs_live[k].id, "fac_", 4);
            for (int j = 0; j < 8; j++) {
                c->xs_live[k].id[4 + 2 * j] = hex[r[j] >> 4];
                c->xs_live[k].id[5 + 2 * j] = hex[r[j] & 15];
            }
            c->xs_live[k].id[20] = 0;
        }
        id = c->xs_live[k].id;
    }
    if (gz_rec_put(b, sizeof c->view.body, &at, GZ_VFA_FINGERPRINT, c->xs_live[k].scope, 32) != GZ_OK ||
        gz_rec_put(b, sizeof c->view.body, &at, GZ_VFA_EXIT, &v, 1) != GZ_OK)
        return gz_c_bug(c, ENG_EXIT);
    return gz_view_object(c, GZ_VIEW_FACTORY, id, b, at, &c->xs_live_hash[k], force, out);
}

/* Every held exit's factory object that changed (or all, `force`): after
 * the exit engine's saves in its bracket (rule 8), and at a start (rule 7). */
gz_status_t gz_xs_views(gz_node_t *c, int force, gz_action_list_t *out)
{
    gz_status_t st;
    if (!gz_xs_on(c)) return GZ_OK;
    for (size_t k = 0; k < XS_LIVE; k++) {
        int j;
        if (!c->xs_live[k].used || xs_mark_of(c, c->xs_live[k].scope) != XS_NONE) continue;   /* no exit offered */
        if (xs_plan_current(c, (j = xs_find(c, c->xs_live[k].scope)))) {
            /* its plan's object goes under the same id */
            if (c->xs_live[k].id[0] && !c->xs_id[j][0]) memcpy(c->xs_id[j], c->xs_live[k].id, sizeof c->xs_id[j]);
            continue;
        }
        if ((st = xs_missing_view(c, k, force, out)) != GZ_OK) return st;
    }
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
        gz_xe_t *x = xs_at(c, i);
        const char *id;
        size_t n;
        if (!xs_plan_current(c, (int)i)) continue;   /* another attempt's plan: shown missing above (H1) */
        if (!(id = gz_api_local_id(c, x->scope))) id = run_id(c, i);
        if (c->xs_last_id[i][0] && !xs_same_id(c->xs_last_id[i], id)) {
            /* The object's id changed (its lobby's id no longer kept): the old one gone. */
            uint64_t last = 0;
            if ((st = gz_view_gone(c, GZ_VIEW_FACTORY, c->xs_last_id[i], &last, out)) != GZ_OK) return st;
            c->xs_view_hash[i] = 0;
        }
        {
            size_t n = 0;
            while (id[n] && n < sizeof c->xs_last_id[i] - 1) n++;   /* no libc string calls (isolation) */
            if (n >= sizeof c->xs_last_id[i]) n = sizeof c->xs_last_id[i] - 1;
            memcpy(c->xs_last_id[i], id, n);
            c->xs_last_id[i][n] = 0;
        }
        if (!(n = xs_body(c, x))) return gz_c_bug(c, ENG_EXIT);
        if ((st = gz_view_object(c, GZ_VIEW_FACTORY, id, c->view.body, n, &c->xs_view_hash[i], force, out)) != GZ_OK)
            return st;
    }
    return GZ_OK;
}

static gz_status_t xs_load_op(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    return gz_xs_load((gz_node_t *)e, rec, at);
}

const gz_engine_ops_t *gz_xs_ops(void)
{
    /* Member exits only: a start, a plan's save with the started record and
     * its watches, a step's package, a result. */
    static const gz_engine_ops_t ops = {
        GZ_AREA_EXIT, xs_load_op, xs_resume, xs_handle,
        XS_MAX_STEP_ACTIONS, XS_MAX_STEP_BYTES, 0
    };
    return &ops;
}

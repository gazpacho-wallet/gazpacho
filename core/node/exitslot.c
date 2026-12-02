/* The exit engines in the composite (P4, core half; docs/notes/p4-exit-wiring.md).
 *
 * One node-wide engine, ENG_EXIT, over up to GZ_NODE_MAX_EXITS factory exits,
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
#include <string.h>

/* Why a factory has no exit to start (the answer to leave-alone). */
enum { XS_NONE = 0, XS_HOST = 1, XS_NOT_TREE_HALF = 2 };

size_t gz_node_exit_size(void)
{
    return (size_t)GZ_NODE_MAX_EXITS * sizeof(gz_xe_t);
}

/* ---- the table ------------------------------------------------------------ */

static gz_xe_t *xs_at(gz_node_t *c, size_t i)
{
    return &((gz_xe_t *)c->xs_mem)[i];
}

static int xs_find(gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++)
        if (c->xs_used[i] && memcmp(xs_at(c, i)->scope, scope, 32) == 0) return (int)i;
    return -1;
}

/* A slot for `scope`: the one it has, or a free one made for it. -1: full. */
static int xs_slot(gz_node_t *c, const uint8_t scope[32])
{
    int i = xs_find(c, scope);
    if (i >= 0) return i;
    for (size_t k = 0; k < GZ_NODE_MAX_EXITS; k++)
        if (!c->xs_used[k]) {
            if (gz_xe_init(xs_at(c, k), scope, NULL) != GZ_OK) return -1;
            c->xs_used[k] = 1;
            return (int)k;
        }
    return -1;
}

static int xs_mark_of(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++)
        if (c->xs_mark[i].why && memcmp(c->xs_mark[i].scope, scope, 32) == 0) return c->xs_mark[i].why;
    return XS_NONE;
}

static void xs_set_mark(gz_node_t *c, const uint8_t scope[32], int why)
{
    size_t free_at = GZ_NODE_MAX_EXITS;
    for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++) {
        if (c->xs_mark[i].why && memcmp(c->xs_mark[i].scope, scope, 32) == 0) {
            c->xs_mark[i].why = (uint8_t)why;
            return;
        }
        if (!c->xs_mark[i].why && free_at == GZ_NODE_MAX_EXITS) free_at = i;
    }
    if (free_at == GZ_NODE_MAX_EXITS) free_at = c->xs_mark_next++ % GZ_NODE_MAX_EXITS;   /* the oldest gives way */
    memcpy(c->xs_mark[free_at].scope, scope, 32);
    c->xs_mark[free_at].why = (uint8_t)why;
}

int gz_xs_on(const gz_node_t *c)
{
    return c->xs_mem != NULL;
}

void gz_xs_init(gz_node_t *c)
{
    if (c->cfg.exit_mem && c->cfg.exit_mem_size >= gz_node_exit_size()) c->xs_mem = c->cfg.exit_mem;
}

/* ---- the channel state behind the M5 gate ----------------------------------- */

void gz_c_channel_state(const gz_node_t *c, const uint8_t scope[32], int *has_channel, uint64_t *balance_sat)
{
    *has_channel = 0;
    *balance_sat = 0;
#ifdef GZ_TEST_KINDS
    for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++)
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
    size_t k = GZ_NODE_MAX_EXITS;
    for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++) {
        if (c->xs_chan[i].used && memcmp(c->xs_chan[i].scope, scope, 32) == 0) { k = i; break; }
        if (!c->xs_chan[i].used && k == GZ_NODE_MAX_EXITS) k = i;
    }
    if (k == GZ_NODE_MAX_EXITS) k = 0;
    c->xs_chan[k].used = 1;
    memcpy(c->xs_chan[k].scope, scope, 32);
    c->xs_chan[k].has = has_channel;
    c->xs_chan[k].bal = balance_sat;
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
        return GZ_OK;
    }
    if (e != GZ_XE_PLAN_OK) return GZ_OK;          /* counted by the caller's checks: the tree was C1's */
    if ((i = xs_slot(c, in.scope)) < 0) return GZ_OK;   /* the table is full: no exit kept */
    gz_status_t st = gz_xe_set_plan(xs_at(c, (size_t)i), &c->xs_plan, out, &refused);
    if (st == GZ_OK && refused) c->xs_used[i] = xs_at(c, (size_t)i)->have_plan;
    return st;
}

/* ---- load, resume, handle ------------------------------------------------------- */

gz_status_t gz_xs_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_bytes_t v;
    int i;
    if (!gz_xs_on(c)) return GZ_ERR_CORRUPT;      /* records no engine of this node reads */
    if (gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
    if ((i = xs_slot(c, v.data)) < 0) return GZ_ERR_CORRUPT;
    return gz_xe_load(xs_at(c, (size_t)i), rec, at);
}

static gz_status_t xs_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    gz_status_t st;
    int m = 0;
    *more = 0;
    for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++) {
        if (!c->xs_used[i]) continue;
        if ((st = gz_xe_resume(xs_at(c, i), out, &m)) != GZ_OK) return st;
    }
    return GZ_OK;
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
    if ((i = xs_find(c, scope.data)) < 0 || !xs_at(c, (size_t)i)->have_plan)
        return np_command_result(out, cmd, 404, "no_such_factory");
    x = xs_at(c, (size_t)i);
    if (x->started || x->ended) return np_command_result(out, cmd, 409, "already_exiting");
    if (code == GZ_CMD_LEAVE_ALONE_PREVIEW) return np_command_result(out, cmd, 200, NULL);
    if ((st = gz_xe_begin(x, NULL, GZ_XE_WHY_USER, out, &refused)) != GZ_OK) return st;
    switch (refused) {
    case 0: return np_command_result(out, cmd, 202, NULL);
    case GZ_XE_REFUSED_STARTED: return np_command_result(out, cmd, 409, "already_exiting");
    case GZ_XE_REFUSED_NO_TIP: return np_command_result(out, cmd, 503, "chain_in_doubt");
    default: return np_command_result(out, cmd, 404, "no_such_factory");
    }
}

static gz_status_t xs_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    gz_status_t st;
    gz_bytes_t v;
    uint16_t code = 0;
    if (ev->kind == GZ_EVENT_CHAIN) {
        for (size_t i = 0; i < GZ_NODE_MAX_EXITS; i++) {
            if (!c->xs_used[i]) continue;
            if ((st = gz_xe_handle(xs_at(c, i), ev, out)) != GZ_OK) return st;
        }
        return GZ_OK;
    }
    if (ev->kind != GZ_EVENT_USER_COMMAND) return GZ_OK;   /* confirmations: nothing to do */
    if (gz_rec_find(ev->u.user.bytes, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
#ifdef GZ_TEST_KINDS
    if (code == GZ_TE_CMD_EXIT_LIVE) {
        if (!c->xs_arm_in) return np_command_result(out, ev->u.user.bytes, 409, "not_armed");
        st = gz_c_exit_live(c, c->xs_arm_in, c->xs_arm_member, c->xs_arm_key, out);
        c->xs_arm_in = NULL;
        if (st != GZ_OK) return st;
        return np_command_result(out, ev->u.user.bytes, 200, NULL);
    }
#endif
    if (code == GZ_CMD_LEAVE_ALONE_PREVIEW || code == GZ_CMD_LEAVE_ALONE) return leave(c, code, ev->u.user.bytes, out);
    return np_command_result(out, ev->u.user.bytes, 404, "unknown_command");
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
        256, 256u * 1024u, 0
    };
    return &ops;
}

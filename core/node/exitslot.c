/* The exit engines in the composite: ONE table of core/exit engines (gz_xe_t),
 * keyed by factory scope, in the caller's exit memory (node.h exit_mem), behind
 * one node-wide engine, ENG_EXIT. It owns area 0x0007 (Exit) and reads 0x0008
 * (Watch: spend_seen). The table runs the plans of the node's role:
 *
 * THE MEMBER'S EXITS (P4, core half; docs/notes/p4-exit-wiring.md). Up to
 * GZ_NODE_EXIT_PLANS factory exits (as many as the exit memory holds), at most
 * GZ_NODE_MAX_EXITS of them started. The Live hand-off (gz_c_exit_live) makes
 * and saves the member's plan, with the M5 gate filled from the composite's
 * channel state (gz_c_channel_state), never from the caller. Leave-alone
 * (0x0701, 0x0702) starts the exit.
 *
 * THE HOST'S RECOVERY (P5; spec/exit.md 6.8, "The host's recovery in the
 * program"; INTERIM). The same table, at most exit_slots entries (D22), each
 * with its host part (xs_host_t, after the table in the exit memory: the
 * tree's build inputs, the signer's hold, the destination):
 *
 *   THE SLOT INVARIANT (D33). Open hosted lobbies, funded factories that can
 *   still go live, and recoveries not yet ended, each counted once by scope,
 *   never pass the slot count: checked when the host opens a lobby
 *   (lobbyslot.c, 409 exit_slots_full) and again before a funding is signed.
 *
 *   THE PLAN BEFORE FUNDING (D33). Before the host's Funding outcome reaches
 *   its lobby (signslot.c, before H1, which signs in AUTO mode), the plan is
 *   made from the round's signed tree: the tree rebuilt from the lobby's
 *   terms and the saved proposal, compared with the round's items byte for
 *   byte, each final signature verified, the host-side profile derived
 *   (D32). A refusal fails the lobby and drops the funding's plan (released,
 *   Failed): the funding is never signed (rev162 H1). The tree's build
 *   inputs wait in their entry, journaled as exit_hold ahead of the funding's
 *   signature (rev2nd181 M1), so that a lobby closed since does not leave the
 *   factory unplanned at live (rev162 M1).
 *
 *   THE PLAN AT LIVE (exit.md 6.8). The funding engine's Live report
 *   (fundslot.c) saves the plan right after the live record, before any
 *   other action, so the two saves are one batch; from then on the planned
 *   engine watches the funding outpoint and starts by itself (D1). A plan
 *   refused there (it should never be) is counted and logged
 *   `host_recovery_unplanned`; the live record stands.
 *
 *   THE RECOVER COMMAND (GZ_CMD_EXIT_RECOVER, 0x0703): gz_xe_begin with
 *   reason host_recover, in the node's bracket as leave-alone is. The
 *   preview's binding is the program's (api_recover.c).
 *
 * ROUTING. Chain events reach every engine of the table; each ignores what is
 * not its own. The engines may BROADCAST (handoff.c).
 *
 * THE ENGINE RULE. Nothing a peer, the chain or the person can cause is an
 * error here: a refusal is a refusal, a line, a count. */
#include "internal.h"
#ifdef GZ_TEST_KINDS
#include "gazpacho/test_engine.h"
#endif
#include "gazpacho/exit_engine.h"
#include "gazpacho/view.h"
#include "gazpacho/tree.h"
#include <stdint.h>
#include <string.h>
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

static gz_status_t xs_note(gz_node_t *c, const uint8_t scope[32], const char *what, uint64_t why, gz_action_list_t *out);
static void xs_pend_add(gz_node_t *c, const uint8_t scope[32]);
static void xs_pend_drop(gz_node_t *c, const uint8_t scope[32]);
static gz_status_t xs_plan_lines(gz_node_t *c, const gz_xe_t *x, gz_action_list_t *out);
static int xs_retire_ended(gz_node_t *c);
static gz_status_t xs_take_plan(gz_node_t *c, int i, const gz_xe_plan_t *plan, gz_action_list_t *out);
static gz_status_t xs_line(gz_node_t *c, gz_action_list_t *out, const char *what, const uint8_t *scope, const char *k,
                           uint64_t v);
static int xs_is_ended(const gz_node_t *c, const uint8_t scope[32]);
static gz_status_t xs_retry(gz_node_t *c, gz_action_list_t *out);
static gz_status_t xs_save_mark(gz_node_t *c, const uint8_t scope[32], int why, gz_action_list_t *out);
static int xs_live_add(gz_node_t *c, const uint8_t scope[32]);
static int xs_live_find(const gz_node_t *c, const uint8_t scope[32]);
static gz_status_t xs_host_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at);
static gz_status_t xs_host_resume(gz_node_t *c, gz_action_list_t *out, int *more);
static gz_status_t xs_host_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);
static gz_status_t xs_recover(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out);

/* Why a factory has no exit to start (the answer to leave-alone). */
enum { XS_NONE = 0, XS_HOST = 1, XS_NOT_TREE_HALF = 2 };

/* The host's part of the exit memory: after the table, aligned for it. */
#define XS_HOST_AT                                                                                                  \
    (((size_t)GZ_NODE_EXIT_PLANS * sizeof(gz_xe_t) + _Alignof(struct xs_hmem) - 1u) / _Alignof(struct xs_hmem) * \
     _Alignof(struct xs_hmem))

/* A member's acked attempts lie where a host's part does: one node has one of them. */
#define XS_ATT_AT XS_HOST_AT
#define XS_PART_SIZE                                                                                       \
    (sizeof(struct xs_hmem) > XS_ATTEMPTS * sizeof(xs_att_t) ? sizeof(struct xs_hmem)                      \
                                                             : XS_ATTEMPTS * sizeof(xs_att_t))
typedef char xs_att_aligned[_Alignof(xs_att_t) <= _Alignof(struct xs_hmem) ? 1 : -1];

/* A member's end-date walk of a solo-tree factory (exit.md 6.4a), in a build that loads one (chanterms.h GZ_CT_SOLO):
 * its state for each place of the table, last in the exit memory. */
#if GZ_CT_SOLO
#define XS_SOLO_AT \
    ((XS_HOST_AT + XS_PART_SIZE + _Alignof(gz_xe_solo_t) - 1u) / _Alignof(gz_xe_solo_t) * _Alignof(gz_xe_solo_t))
#endif

size_t gz_node_exit_size(void)
{
#if GZ_CT_SOLO
    return XS_SOLO_AT + GZ_NODE_EXIT_PLANS * sizeof(gz_xe_solo_t);
#else
    return XS_HOST_AT + XS_PART_SIZE;
#endif
}

/* ---- the table ------------------------------------------------------------ */

/* By the stride held in the node, never a constant (internal.h, xs_stride). */
static gz_xe_t *xs_at(const gz_node_t *c, size_t i)
{
    return (gz_xe_t *)(void *)((uint8_t *)c->xs_mem + i * c->xs_stride);
}

static xs_att_t *xs_att(const gz_node_t *c, size_t i)
{
    return (xs_att_t *)(void *)((uint8_t *)c->xs_mem + XS_ATT_AT + i * c->xs_att_stride);
}

static int xs_find(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++)
        if (c->xs_used[i] && memcmp(xs_at(c, i)->scope, scope, 32) == 0) return (int)i;
    return -1;
}

/* A member's engine of place k, new. In a build that loads a solo tree its end-date walk is switched on, before any plan
 * or record: with the wallet's port and its servers when the program gave them, else every payout goes with its
 * anchor-only child. The person's start and the gate's are refused for such a plan (leave, xs_gate_failed_leave). */
static gz_status_t xs_new(gz_node_t *c, size_t k, const uint8_t scope[32])
{
#if GZ_CT_SOLO
    const gz_node_exit_solo_t *s = (const gz_node_exit_solo_t *)c->cfg.exit_solo;
    gz_status_t st = gz_xe_init(xs_at(c, k), scope, s ? &s->wallet : NULL);
    if (st != GZ_OK || c->cfg.exit_mem_size < gz_node_exit_size()) return st;   /* no room: a solo plan is refused */
    return gz_xe_solo_on(xs_at(c, k), (gz_xe_solo_t *)(void *)((uint8_t *)c->xs_mem + XS_SOLO_AT) + k, NULL,
                         s ? s->setting : NULL, s ? &s->servers : NULL);
#else
    return gz_xe_init(xs_at(c, k), scope, NULL);
#endif
}

/* The walk is told b before every event it may act on (exit.md 6.4a, D-solo4b-17): the first tip after a start finds it
 * known, and a change is known at the next block. Its own channel's, by the output it spends; never more than that
 * output holds, so a record that cannot be read counts as all of it and nothing is bid. No channel: not told, and the
 * last b told stays, as too high a b only bids less. */
static void xs_tell_owed(const gz_node_t *c, gz_xe_t *x)
{
    const gz_xe_plan_t *p = &x->plan;
    gz_outpoint_t op;
    uint64_t b;
    if (!x->have_plan || !p->solo) return;
    memcpy(op.txid, p->node[p->n_nodes - 1u].txid, 32);
    op.vout = p->chan_vout;
    if (gz_chp_owed(c, x->scope, &op, &b) == 0) return;
    if (b > p->node[p->n_nodes - 1u].chan_amount) b = p->node[p->n_nodes - 1u].chan_amount;   /* RULE-NODE:OWED_CAPPED */
    gz_xe_set_owed(x, b);
}

/* A member's entry for `scope`: the one it has, or a free one made for it. -1: full. */
static int xs_slot(gz_node_t *c, const uint8_t scope[32])
{
    int i = xs_find(c, scope);
    if (i >= 0) return i;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1 && !xs_retire_ended(c)) break;   /* full: an ended exit gives its place */
        for (size_t k = 0; k < c->xs_cap; k++) {
            if (c->xs_used[k]) continue;
            if (xs_new(c, k, scope) != GZ_OK) return -1;
            gz_xe_set_fee_cap(xs_at(c, k), c->cfg.auto_fee_cap_sat);   /* B0-10, row 239 */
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

/* H3 (b) (local-api.md 4.10): an exit in progress whose next step may need
 * the key. This engine does not tell which step needs it or its date, so
 * every member exit started and not ended holds, with no date (fail
 * closed, IL-D12; revlbb M1, D-235-2). The amount is what the channel owes
 * the member, when known. A host's exit is its duty (H2), not this. */
void gz_xs_il_holds(const gz_node_t *c, gz_il_holds_t *h)
{
    if (!c || !gz_xs_on(c) || gz_xs_host_on(c)) return;
    for (size_t i = 0; i < c->xs_cap && i < GZ_NODE_EXIT_PLANS; i++) {
        const gz_xe_t *x;
        gz_il_item_t *it;
        if (!c->xs_used[i]) continue;
        x = xs_at(c, i);
        if (!x->started || x->ended) continue;   /* RULE-IL:NODE_H3B */
        if (!(it = gz_il_add(h, GZ_IL_K_EXIT_STEP))) return;
        it->ch = (uint32_t)i;
        it->amount_sat = x->owed_known ? x->owed_sat : 0;
        memcpy(it->hash, x->scope, 32);   /* names the factory */
    }
}

int gz_xs_on(const gz_node_t *c)
{
    return c->xs_mem != NULL;
}

int gz_xs_host_on(const gz_node_t *c)
{
    return c->xh != NULL;
}

static const gz_node_exit_port_t *xs_port(const gz_node_t *c)
{
    return (const gz_node_exit_port_t *)c->cfg.exit_port;
}

gz_status_t gz_xs_init(gz_node_t *c)
{
    void *mem = c->cfg.exit_mem;
    c->xs_mem = NULL;
    c->xh = NULL;
    c->n_exit = 0;
    c->xs_cap = 0;
    c->xs_att_cap = 0;
    c->xs_att_seq = 0;
    if (!mem) return GZ_OK;                       /* no exit memory: no engine */
    if (c->cfg.host && c->cfg.exit_slots) {
        /* The host's role (P5): a signing engine (its tree and its secp256k1 context), the whole memory, the
         * program's port; anything less is the caller's error. */
        const gz_node_exit_port_t *port = xs_port(c);
        if (!c->sign_on || !c->cfg.secp || !c->cfg.tree_crypto) return GZ_ERR_ARGUMENT;
        if (c->cfg.exit_slots > GZ_NODE_EXIT_SLOTS) return GZ_ERR_ARGUMENT;
        if (c->cfg.exit_mem_size < gz_node_exit_size() || (uintptr_t)mem % _Alignof(struct xs_hmem) != 0 ||
            (uintptr_t)mem % _Alignof(gz_xe_t) != 0)
            return GZ_ERR_ARGUMENT;
        if (!port || !port->sweep || !port->hold || !port->take_dest) return GZ_ERR_ARGUMENT;
        c->xs_mem = mem;
        c->xs_stride = sizeof(gz_xe_t);
        c->xs_cap = c->cfg.exit_slots;            /* D33: the host's entries are its slots */
        c->xh = (struct xs_hmem *)(void *)((uint8_t *)mem + XS_HOST_AT);
        memset(c->xh, 0, sizeof *c->xh);
        c->n_exit = c->cfg.exit_slots;
        return GZ_OK;
    }
    /* A member's (P4), or a host with no exit slots (its factories noted as such; no recovery engine, so D33
     * opens no hosted lobby). At least one gz_xe_t, aligned for one (a caller's malloc is). */
    if (c->cfg.exit_mem_size >= sizeof(gz_xe_t) && (uintptr_t)mem % _Alignof(gz_xe_t) == 0) {
        size_t n = c->cfg.exit_mem_size / sizeof(gz_xe_t);
        c->xs_mem = mem;
        c->xs_stride = sizeof(gz_xe_t);
        c->xs_cap = n < GZ_NODE_EXIT_PLANS ? n : GZ_NODE_EXIT_PLANS;
        c->xs_att_stride = sizeof(xs_att_t);
        if (c->cfg.exit_mem_size >= gz_node_exit_size() && (uintptr_t)mem % _Alignof(struct xs_hmem) == 0) {
            c->xs_att_cap = XS_ATTEMPTS;
            for (size_t k = 0; k < c->xs_att_cap; k++) xs_att(c, k)->used = 0;
        }
    }
    return GZ_OK;
}

/* ---- a member's acked attempts (design 2; docs/notes/d2-open.md 6.4) ----------------- */

static int xs_same_op(const gz_outpoint_t *a, const gz_outpoint_t *b)
{
    return memcmp(a->txid, b->txid, 32) == 0 && a->vout == b->vout;
}

/* An attempt nothing can need again: its channel's leaf can never exist (its funding is Dead), or its lobby's exit
 * has ended. */
static int xs_att_over(const gz_node_t *c, const xs_att_t *a)
{
    uint8_t how = 0;
    int i = xs_find(c, a->held.scope);
    if (xs_is_ended(c, a->held.scope) || (i >= 0 && gz_xe_has_ended(xs_at(c, (size_t)i), &how))) return 1;
    for (size_t j = 0; j < a->held.n && j < GZ_XE_MAX_HELD; j++)
        if (a->held.p[j].kind == GZ_PAYOUT_CHANNEL)
            return gz_chp_leaf_over(c, a->held.p[j].spent.txid, a->held.p[j].spent.vout);   /* RULE-NODE:ATTEMPT_OVER_OUTPUT */
    return 0;
}

/* The attempt of this scope and funding, or, with no funding, the newest that is not over. NULL: none. */
static xs_att_t *xs_att_find(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    xs_att_t *best = NULL;
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        xs_att_t *a = xs_att(c, k);
        if (!a->used || memcmp(a->held.scope, scope, 32) != 0) continue;
        if (funding ? !xs_same_op(&a->held.funding, funding) : xs_att_over(c, a)) continue;   /* RULE-NODE:ATTEMPT_BY_FUNDING */
        if (!best || a->seq > best->seq) best = a;
    }
    return best;
}

/* The attempt whose exit is the lobby's (docs/notes/d2-open.md 6.5, its table), *sure 1 when that is certain: the one
 * Live, the one buried, or the only one not Dead. A burial the chain view proved counts before one it only said is
 * deeper than it follows (a failed watch, conf UINT32_MAX): that word counts while no burial is proved. Not sure: the
 * newest. NULL: none held that is not Dead, or, sure, the Live one's payouts are not held. */
static xs_att_t *xs_att_pick(const gz_node_t *c, const uint8_t scope[32], int *sure)
{
    xs_att_t *b = NULL, *d = NULL;
    size_t n = 0, proved = 0, deep = 0;
    int lv = xs_live_find(c, scope);
    *sure = 1;
    if (lv >= 0 && c->xs_live[lv].has_funding) return xs_att_find(c, scope, &c->xs_live[lv].funding);   /* RULE-NODE:EA_LIVE_FIRST */
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        xs_att_t *a = xs_att(c, k);
        if (!a->used || memcmp(a->held.scope, scope, 32) != 0 || xs_att_over(c, a)) continue;
        n++;
        if (!a->watched || a->conf < a->depth) continue;                                /* RULE-NODE:EA_BURIED */
        if (a->conf == UINT32_MAX) deep++, d = a;
        else proved++, b = a;
    }
    if (n > 1 && proved == 1) return b;                                                 /* RULE-NODE:EA_PROVED_FIRST */
    if (n > 1 && !proved && deep == 1) return d;
    *sure = n < 2;
    return xs_att_find(c, scope, NULL);
}

/* A place for one more: a free one, or one whose attempt is over (once its watch is dropped, at a tip). NULL: none, and nothing is forgotten for it. */
static xs_att_t *xs_att_place(gz_node_t *c)
{
    for (size_t k = 0; k < c->xs_att_cap; k++)
        if (!xs_att(c, k)->used) return xs_att(c, k);
    for (size_t k = 0; k < c->xs_att_cap; k++)
        if (!xs_att(c, k)->watched && xs_att_over(c, xs_att(c, k))) {                                             /* RULE-NODE:ATTEMPT_KEPT */
            xs_att(c, k)->used = 0;
            return xs_att(c, k);
        }
    return NULL;
}

/* The engine holds the payouts of the attempt `funding`, or none if they are not held. */
static void xs_att_use(gz_node_t *c, gz_xe_t *x, const gz_outpoint_t *funding)
{
    const xs_att_t *a = xs_att_find(c, x->scope, funding);
    if (c->xs_att_cap) (void)gz_xe_use_payouts(x, a ? &a->held : NULL);
}

int gz_xs_hold_attempt(gz_node_t *c, const gz_xe_held_t *h)
{
    xs_att_t *a;
    const gz_xe_t *x;
    int i;
    /* A solo tree's payouts (no leaf transaction beside them) are read back only by an engine whose walk is on, which
     * takes the whole exit memory (xs_new): with less, no ack, never a record the next start calls corrupt. */
    if (gz_xs_on(c) && !c->xs_att_cap && h->leaf_len == 0) return 0;                    /* RULE-NODE:SOLO_NEEDS_WALK */
    if (!gz_xs_on(c) || !c->xs_att_cap) return 1;   /* no exit engine: the record alone, as the plan */
    a = xs_att_find(c, h->scope, &h->funding);
    /* Its exit runs already, for a funding Live with no payouts held: too late for the engine, and a record of them after
     * that start is damage at the next one (AT-1). Not taken, so nothing is saved and nothing acked. */
    x = (i = xs_find(c, h->scope)) >= 0 ? xs_at(c, (size_t)i) : NULL;
    if (!a && x && x->started && !x->ended && xs_same_op(&x->plan.funding, &h->funding)) return 0;   /* RULE-NODE:HOLD_BEFORE_START */
    if (!a && !(a = xs_att_place(c))) return 0;
    if (!a->used) a->watched = a->said = 0;
    a->used = 1;
    a->have_plan = 0;
    a->seq = ++c->xs_att_seq;
    a->held = *h;
    return 1;
}

int gz_xs_solo_walk_held(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    int i = gz_xs_on(c) && !c->cfg.host ? xs_find(c, scope) : -1;                       /* RULE-NODE:WALK_ENGINE_ON */
    const gz_xe_t *x = i >= 0 ? xs_at(c, (size_t)i) : NULL;
    if (!x || !x->have_plan || !x->plan.solo || x->ended) return 0;                     /* RULE-NODE:WALK_PLANNED */
    if (xs_is_ended(c, scope)) return 0;            /* it ended, and its place was given away */  /* RULE-NODE:WALK_OVER */
    if (!xs_same_op(&x->plan.funding, funding)) return 0;                               /* RULE-NODE:WALK_THIS_FUNDING */
    return x->have_held && gz_xe_payouts_fit(x, &x->plan, &x->held);                    /* RULE-NODE:WALK_PAYOUTS_IN_USE */
}

/* A payouts_held record read back: one an attempt, by its own funding. A second of the same funding is damage, and so
 * is one that is not its plan's, or that comes after its own exit started. */
static gz_status_t xs_att_load(gz_node_t *c, gz_xe_t *x, const gz_record_t *rec)
{
    xs_att_t *a;
    if (!gz_xe_held_admitted()) return GZ_ERR_VERSION;           /* another build's: nothing of it acted on */
    if (!(a = xs_att_place(c))) return GZ_ERR_NO_SPACE;
    if (!gz_xe_held_read(x, rec->bytes.data, rec->bytes.len, &a->held)) return GZ_ERR_CORRUPT;
    if (xs_att_find(c, x->scope, &a->held.funding)) return GZ_ERR_CORRUPT;              /* RULE-NODE:ATTEMPT_ONCE */
    a->used = 1;
    a->have_plan = a->watched = a->said = 0;
    a->seq = ++c->xs_att_seq;
    if (!x->have_plan || !xs_same_op(&x->plan.funding, &a->held.funding)) return GZ_OK;
    if (!gz_xe_payouts_fit(x, &x->plan, &a->held)) return GZ_ERR_CORRUPT;               /* RULE-NODE:ATTEMPT_FITS_PLAN */
    if (!gz_xe_use_payouts(x, &a->held)) return GZ_ERR_CORRUPT;                         /* RULE-NODE:ATTEMPT_BEFORE_START */
    a->plan = x->plan;
    a->have_plan = 1;
    return GZ_OK;
}

/* Whether `op` is the funding on record as Live for the lobby. */
static int xs_live_is(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op)
{
    int lv = xs_live_find(c, scope);
    return lv >= 0 && c->xs_live[lv].has_funding && xs_same_op(op, &c->xs_live[lv].funding);
}

/* A member's exit_plan read back: the engine's, with the payouts of its own attempt. After a start only another held
 * attempt's is taken, or that of the funding on record as Live (always saved before such a plan; xs_att_at_end,
 * EA_LIVE_UNHELD), and the exit starts anew from it (6.5, EA-2). Any other is damage. */
static gz_status_t xs_plan_load(gz_node_t *c, gz_xe_t *x, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_status_t st;
    xs_att_t *a;
    gz_outpoint_t o;
    gz_bytes_t v;
    if (x->started && gz_rec_find(rec->bytes, 4, &v) == 1 && v.len == 36) {
        memcpy(o.txid, v.data, 32);
        o.vout = gz_get_u32(v.data + 32);
        if (!xs_same_op(&o, &x->plan.funding) && (xs_att_find(c, x->scope, &o) || xs_live_is(c, x->scope, &o)))   /* RULE-NODE:EA_LOAD_LIVE */
            (void)gz_xe_set_aside(x, NULL, &st);                                        /* RULE-NODE:EA_LOAD_CHANGED */
    }
    (void)gz_xe_use_payouts(x, NULL);                            /* the last plan's; refused once started, as the plan is */
    if ((st = gz_xe_load(x, rec, at)) != GZ_OK || !(a = xs_att_find(c, x->scope, &x->plan.funding))) return st;
    if (!gz_xe_payouts_fit(x, &x->plan, &a->held) || !gz_xe_use_payouts(x, &a->held)) return GZ_ERR_CORRUPT;   /* RULE-NODE:PLAN_FITS_ATTEMPT */
    a->plan = x->plan;
    a->have_plan = 1;
    return GZ_OK;
}

/* At a start, each attempt said, and the newest wanted if the engine has another's plan (a wallet that saved an
 * attempt's payouts and not its plan). */
static gz_status_t xs_att_resume(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st;
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        const xs_att_t *a = xs_att(c, k);
        if (!a->used || xs_att_over(c, a)) continue;
        if ((st = xs_line(c, out, "exit-attempt", a->held.scope, " plan=", (uint64_t)a->have_plan)) != GZ_OK) return st;
        gz_xs_want_plan(c, a->held.scope);
    }
    return GZ_OK;
}

/* ---- the channel state behind the M5 gate ----------------------------------- */

void gz_c_channel_state(const gz_node_t *c, const uint8_t scope[32], int *has_channel, uint64_t *balance_sat)
{
    *has_channel = gz_chp_owed(c, scope, NULL, balance_sat) > 0;                        /* RULE-NODE:CHANNEL_STATE_REAL */
#ifdef GZ_TEST_KINDS
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++)
        if (c->xs_chan[i].used && memcmp(c->xs_chan[i].scope, scope, 32) == 0) {
            *has_channel = c->xs_chan[i].has;
            *balance_sat = c->xs_chan[i].bal;
        }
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
    int i;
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
    return xs_take_plan(c, i, &c->xs_plan, out);
}

/* The engine of slot i takes a member's plan and saves it, with the payouts of the plan's own attempt. */
static gz_status_t xs_take_plan(gz_node_t *c, int i, const gz_xe_plan_t *plan, gz_action_list_t *out)
{
    gz_xe_t *x = xs_at(c, (size_t)i);
    int refused = 0;
    gz_status_t st;
    xs_att_t *a = xs_att_find(c, plan->scope, &plan->funding);
    xs_att_use(c, x, &plan->funding);                                                   /* RULE-NODE:PLAN_ITS_PAYOUTS */
    st = gz_xe_set_plan(x, plan, out, &refused);
    if (st == GZ_OK && refused) {
        c->xs_used[i] = x->have_plan;
        if (x->have_plan) xs_att_use(c, x, &x->plan.funding);    /* the plan held keeps its own */
    }
    if (st == GZ_OK && !refused) {
        if (a) { a->plan = x->plan; a->have_plan = 1; }
        xs_pend_drop(c, x->scope);
        st = xs_plan_lines(c, x, out);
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
    if ((lv = xs_live_find(c, x->scope)) < 0 || !c->xs_live[lv].has_funding) {
        int sure;
        const xs_att_t *a = xs_att_pick(c, x->scope, &sure);     /* not live yet: the one certain, else the newest acked attempt's */
        return !a || xs_same_op(&x->plan.funding, &a->held.funding);                    /* RULE-NODE:PLAN_OF_NEWEST */
    }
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
    if (gz_vs_dropped(c, scope)) return xs_pend_drop(c, scope), GZ_OK;   /* what it did before is not known: none anew */   /* RULE-NODE:VS_NOT_PLANNED_AGAIN */
    const gz_outpoint_t *funding = lv >= 0 && c->xs_live[lv].has_funding ? &c->xs_live[lv].funding : NULL;
    const xs_att_t *a;
    int sure;
    /* A plan of another attempt's tree (made at an older ack), not started:
     * made again from the round whose funding went Live (review of #137, H2). */
    if (xs_plan_current(c, i)) return xs_pend_drop(c, scope), GZ_OK;
    if (xs_is_ended(c, scope)) return xs_pend_drop(c, scope), GZ_OK;   /* over, its place given away */  /* RULE-NODE:ENDED_NOT_PLANNED */
    xs_pend_add(c, scope);                        /* until a plan is saved, tried at every tip (H3) */
    a = xs_att_pick(c, scope, &sure);
    if (!funding && a) funding = &a->held.funding;
    if (a && a->have_plan && i >= 0) return xs_take_plan(c, i, &a->plan, out);          /* RULE-NODE:ATTEMPT_PLAN_KEPT */
    int why = gz_sg_exit_input(c, scope, funding, &c->xs_tin, &c->xs_member, c->xs_key);
    if (why == 0) return gz_c_exit_live(c, &c->xs_tin, c->xs_member, c->xs_key, out);
    c->xs_failed++;
    if (why == GZ_SG_EXIT_TERMS)
        return xs_note(c, scope, "exit-refused-terms: the saved tree's rate, levels or funding are not the lobby's terms'",
                       (uint64_t)why, out);
    return xs_note(c, scope, "exit-no-tree: no completed round with the path's finals, lobby or rebuilt tree", (uint64_t)why, out);
}

gz_status_t gz_xs_plan_at_ack(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out)
{
    if (!gz_xs_on(c) || c->cfg.host) return GZ_OK;
    return xs_plan_scope(c, scope, out);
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
    if (gz_cl_on(c)) {
        /* the close's basis, beside the live record, while the lobby and the round are held (closeslot.c) */
        int host = 0;
        uint32_t e = 0, k = 0;
        if (!gz_cl_scope_keys(c, scope, &host, &e, &k) && gz_sg_close_basis_member(c, scope, funding, gz_cl_work(c)) &&
            (st = gz_cl_basis_save(c, gz_cl_work(c), out)) != GZ_OK)                          /* RULE-NODE:CLOSE_BASIS_AT_LIVE */
            return st;
    }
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

/* ---- CN-18: leaving alone a factory that failed the gate with a balance held ---- */

/* 1: queued (or queued already, or nothing to queue: no exit engine, a host); 0: every entry holds a leave not yet
 * started, none is dropped for it (revcna L-2), and the caller asks again later. A free entry first, then one whose
 * leave is done. */
int gz_xs_gate_failed(gz_node_t *c, const uint8_t scope[32])
{
    size_t free_at = GZ_NODE_EXIT_PLANS, done_at = GZ_NODE_EXIT_PLANS;
    if (!gz_xs_on(c) || c->cfg.host) return 1;
    for (size_t k = 0; k < GZ_NODE_EXIT_PLANS; k++) {
        if (c->xs_gf[k].used && memcmp(c->xs_gf[k].scope, scope, 32) == 0) return 1;
        if (!c->xs_gf[k].used && free_at == GZ_NODE_EXIT_PLANS) free_at = k;
        if (c->xs_gf[k].used && c->xs_gf[k].done && done_at == GZ_NODE_EXIT_PLANS) done_at = k;
    }
    if (free_at == GZ_NODE_EXIT_PLANS) free_at = done_at;   /* RULE-NODE:CN18_REUSE_DONE */
    if (free_at == GZ_NODE_EXIT_PLANS) return 0;
    c->xs_gf[free_at].used = 1;
    c->xs_gf[free_at].done = 0;
    c->xs_gf[free_at].said = 0;
    memcpy(c->xs_gf[free_at].scope, scope, 32);
    return 1;
}

/* A line for why entry k's leave waits, once per reason this run. */
static gz_status_t xs_gf_note(gz_node_t *c, size_t k, const char *what, uint64_t why, gz_action_list_t *out)
{
    uint64_t said = ((uint64_t)(unsigned char)what[0] << 32) | (why & 0xffffffffu);
    if (c->xs_gf[k].said == said + 1) return GZ_OK;
    c->xs_gf[k].said = said + 1;
    return xs_note(c, c->xs_gf[k].scope, what, why, out);
}

/* The failed gate's leave of `scope` is due again: the exit it began was set aside and may not begin again yet. */
static void xs_gf_due(gz_node_t *c, const uint8_t scope[32])
{
    for (size_t k = 0; k < GZ_NODE_EXIT_PLANS; k++)
        if (c->xs_gf[k].used && memcmp(c->xs_gf[k].scope, scope, 32) == 0) c->xs_gf[k].done = 0;
}

/* At a tip: each factory that failed the gate with a balance held, left alone at once by its held path
 * (safety-rule.md 12; exit.md 6.3): exit_started with reason gate_failed. Unlike the person's leave-alone, no
 * preview, no confirm and no close_held pause. No M5 recheck either: the held set no longer reads as design 2,
 * but the held plan is the member's only path out, and what it signs is unchanged from the plan made with the
 * channel; nothing new is signed for it (revcnb N-1). While frozen the member signs no
 * close (CCL-7, D-cn18-4); a close signed before the freeze and buried first still ends the exit, as any
 * confirmed spend of the path does. Not now (no current plan, no tip, the exit budget full): a line, and again at
 * the next tip. */
static gz_status_t xs_gate_failed_leave(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    for (size_t k = 0; k < GZ_NODE_EXIT_PLANS && st == GZ_OK; k++) {
        int i, refused = 0;
        size_t n = 0;
        gz_xe_t *x;
        if (!c->xs_gf[k].used || c->xs_gf[k].done) continue;
        if (xs_is_ended(c, c->xs_gf[k].scope)) { c->xs_gf[k].done = 1; continue; }
        if (!xs_plan_current(c, (i = xs_find(c, c->xs_gf[k].scope)))) {
            st = xs_gf_note(c, k, "no-exit-plan: gate failed, leave alone waits for a plan", 0, out);
            continue;
        }
        x = xs_at(c, (size_t)i);
        if (x->plan.solo) {
            /* D-solo4c-1: leaving a solo tree early brings the member nothing before E and voids the distribution for
             * every member, so nothing starts it here: its payouts go at E */
            st = xs_gf_note(c, k, "gate-failed-waits-end-date: the payouts go at E", 0, out);   /* RULE-NODE:SOLO_GATE_WAITS */
            c->xs_gf[k].done = 1;
            continue;
        }
        /* An exit begun by itself at E, or by the person there, is the payouts', not this leave: with the chain far below
         * E again (a tip that lied) the gate's own is still due, by the engine's rule (D-exitreorg-6). One the gate or a
         * deadline began goes on by itself. */
        if (!gz_xe_may_begin(x, GZ_XE_WHY_GATE_FAILED)) {                               /* RULE-NODE:GATE_AFTER_FALSE_TIP */
            if (!x->started && !x->ended) {        /* E is near: the payouts go there; due still, should the tip have lied */
                st = xs_gf_note(c, k, "gate-failed-near-end-date: the payouts go at E", 0, out);   /* RULE-NODE:GATE_NEAR_WAITS */
                continue;
            }
            if (!gz_xe_at_end(x) || (x->reason != GZ_XE_WHY_PAYOUT && x->reason != GZ_XE_WHY_USER))   /* RULE-NODE:GATE_NOT_LOST */
                c->xs_gf[k].done = 1;
            continue;
        }
        for (size_t j = 0; j < c->xs_cap; j++)
            if (c->xs_used[j] && (int)j != i && xs_at(c, j)->started && !xs_at(c, j)->ended) n++;
        if (n >= GZ_NODE_MAX_EXITS) {
            st = xs_gf_note(c, k, "exit-budget-full: gate failed, leave alone waits", (uint64_t)n, out);
            continue;
        }
        if ((st = gz_xe_begin(x, NULL, GZ_XE_WHY_GATE_FAILED, 0, out, &refused)) != GZ_OK) break;   /* RULE-NODE:CN18_BEGIN */
        if (refused == 0 || refused == GZ_XE_REFUSED_STARTED) c->xs_gf[k].done = 1;
        else st = xs_gf_note(c, k, "refused-begin: gate failed, leave alone tried again", (uint64_t)refused, out);
    }
    return st;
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

/* ---- the host's recovery (P5): its entries' host part ------------------------ */

static gz_status_t xs_line(gz_node_t *c, gz_action_list_t *out, const char *what, const uint8_t *scope, const char *k,
                           uint64_t v)
{
    char line[160];
    size_t at = 0;
    static const char H[] = "0123456789abcdef";
    for (const char *p = what; *p && at < 80; p++) line[at++] = *p;
    if (scope) {
        for (const char *p = " scope="; *p; p++) line[at++] = *p;
        for (int i = 0; i < 4; i++) { line[at++] = H[scope[i] >> 4]; line[at++] = H[scope[i] & 15]; }
    }
    if (k) {
        char num[24];
        int n = 0;
        for (const char *p = k; *p && at < 120; p++) line[at++] = *p;
        do num[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 20);
        while (n) line[at++] = num[--n];
    }
    line[at] = 0;
    return np_log(c, out, line);
}

/* ---- the host's entries ------------------------------------------------------- */

static int same32(const uint8_t *a, const uint8_t *b)
{
    return memcmp(a, b, 32) == 0;
}

static xs_host_t *xs_h(const gz_node_t *c, size_t i)
{
    return &c->xh->h[i];
}

static void xs_key(const gz_node_t *c, size_t i, gz_node_exit_key_t *k);

const gz_xe_t *gz_node_exit_engine(const struct gz_node *c, const uint8_t scope[32], gz_node_exit_key_t *key,
                                uint32_t *dest, int *held)
{
    int i;
    const xs_host_t *s;
    if (key) memset(key, 0, sizeof *key);
    if (dest) *dest = GZ_NODE_EXIT_NO_PIN;
    if (held) *held = 0;
    if (!c || !scope || !gz_xs_host_on(c) || (i = xs_find(c, scope)) < 0) return NULL;
    s = xs_h(c, (size_t)i);
    if (!xs_at(c, (size_t)i)->have_plan) return NULL;
    if (key) xs_key(c, (size_t)i, key);
    if (dest && s->have_dest) *dest = s->dest;
    if (held) *held = s->held;
    return xs_at(c, (size_t)i);
}

gz_xe_t *gz_xs_find(gz_node_t *c, const uint8_t scope[32])
{
    int i = c && gz_xs_on(c) ? xs_find(c, scope) : -1;
    return i < 0 ? NULL : xs_at(c, (size_t)i);
}

/* A host entry that holds an engine still to follow its factory: planned or started, not ended. */
static int xs_running(const gz_node_t *c, size_t i)
{
    return c->xs_used[i] && xs_at(c, i)->have_plan && !xs_at(c, i)->ended;
}

/* The scopes D33 counts, each once, into `set` (at most `cap`); their number. */
static size_t xs_scopes(const gz_node_t *c, const uint8_t (**set)[32], size_t cap)
{
    size_t n = 0;
#define XS_ADD(sc)                                                     \
    do {                                                               \
        const uint8_t *s_ = (sc);                                      \
        size_t k_ = 0;                                                 \
        while (k_ < n && !same32(*set[k_], s_)) k_++;                  \
        if (k_ == n && n < cap) set[n++] = (const uint8_t (*)[32])s_;  \
    } while (0)
    for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++) {
        const slot_t *s = &c->slots[i];
        if (s->state == SLOT_OPEN && s->kind == SLOT_KIND_LOBBY && s->host) XS_ADD(s->scope);   /* RULE-NODE:EXIT_COUNT_LOBBY */
    }
    if (c->fund_on)
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
            const gz_fund_factory_t *f = &c->fund->fac[k];
            /* A funding that can still go live: planned, awaiting, broadcast, or abandoned with its
             * spend-back not yet the end of it (only Dead, Failed or Live end its count here). */
            if (!f->used || f->state == GZ_FUND_ST_LIVE || f->state == GZ_FUND_ST_LIVE_LATE ||
                f->state == GZ_FUND_ST_DEAD || f->state == GZ_FUND_ST_FAILED)
                continue;
            XS_ADD(f->scope);                                                                     /* RULE-NODE:EXIT_COUNT_FUNDED */
        }
    if (gz_xs_host_on(c))
        for (size_t i = 0; i < c->xs_cap; i++)
            if (xs_running(c, i)) XS_ADD(xs_at(c, i)->scope);                                   /* RULE-NODE:EXIT_COUNT_RUNNING */
#undef XS_ADD
    return n;
}

#define XS_MAX_SCOPES (GZ_NODE_MAX_SLOTS + GZ_FUND_MAX_FACTORIES + GZ_NODE_EXIT_SLOTS + 1)

int gz_xs_room(const gz_node_t *c, const uint8_t *scope)
{
    const uint8_t (*set[XS_MAX_SCOPES])[32];
    size_t n;
    if (!gz_xs_host_on(c)) return 0;                             /* no recovery engine: no room (fail closed) */
    n = xs_scopes(c, set, XS_MAX_SCOPES);
    if (scope) {
        for (size_t k = 0; k < n; k++)
            if (same32(*set[k], scope)) return n <= c->n_exit;  /* already counted */
    }
    return n + 1 <= c->n_exit;                                   /* RULE-NODE:EXIT_ROOM */
}

/* A host entry for `scope`: its own, else a free one, an ended engine's, or a waiting plan's whose
 * factory can no longer go live (its scope no longer counted). -1 if none. */
static int xs_take(gz_node_t *c, const uint8_t scope[32])
{
    const uint8_t (*set[XS_MAX_SCOPES])[32];
    size_t n;
    int i = xs_find(c, scope);
    if (i >= 0) return i;
    for (size_t k = 0; k < c->xs_cap; k++)
        if (!c->xs_used[k]) return (int)k;
    for (size_t k = 0; k < c->xs_cap; k++)
        if (xs_at(c, k)->have_plan && xs_at(c, k)->ended) return (int)k;
    n = xs_scopes(c, set, XS_MAX_SCOPES);
    for (size_t k = 0; k < c->xs_cap; k++) {
        size_t j = 0;
        if (xs_at(c, k)->have_plan) continue;
        while (j < n && !same32(*set[j], xs_at(c, k)->scope)) j++;
        if (j == n) return (int)k;
    }
    return -1;
}

/* Entry i given back: its host part cleared, its place free. */
static void xs_clear(gz_node_t *c, int i)
{
    memset(xs_h(c, (size_t)i), 0, sizeof(xs_host_t));
    c->xs_used[i] = 0;
}

/* ---- the port the engines see: the composite's, over the program's (node_exit.h) ------------------- */

static void xs_key(const gz_node_t *c, size_t i, gz_node_exit_key_t *k)
{
    memcpy(k->scope, xs_at(c, i)->scope, 32);
    k->epoch = xs_h(c, i)->hold.epoch;
    k->key_index = xs_h(c, i)->hold.key_index;
}

static gz_status_t xs_save1(gz_action_list_t *out, uint32_t type, const uint8_t *bytes, size_t len)
{
    gz_record_t r;
    gz_action_t a;
    memset(&a, 0, sizeof a);
    r.type = type;
    r.bytes.data = bytes;
    r.bytes.len = len;
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

/* exit_destination (exit.md 3.4): 0 scope, 2 the receive index. */
static gz_status_t xs_save_dest(gz_action_list_t *out, const uint8_t scope[32], uint32_t index)
{
    uint8_t buf[64], u[4];
    size_t at = 0;
    gz_put_u32(u, index);
    if (gz_rec_put(buf, sizeof buf, &at, 0, scope, 32) != GZ_OK || gz_rec_put(buf, sizeof buf, &at, 2, u, 4) != GZ_OK)
        return GZ_ERR_NO_SPACE;
    return xs_save1(out, GZ_XS_REC_DEST, buf, at);
}

/* The engine's sweep port: only for a tree the signer holds (fail closed), paying the factory's destination,
 * taken here before its first sweep is signed (exit.md 6.8) and saved ahead of the sweep in the same call. */
static int xs_sweep(void *ctx, const uint8_t scope[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t locktime,
                    uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    xs_host_t *s = ctx;
    gz_node_t *c = s->c;
    const gz_node_exit_port_t *port = xs_port(c);
    const uint8_t *sc = xs_at(c, s->i)->scope;
    gz_node_exit_key_t k;
    (void)scope;
    *tx_len = 0;
    if (!s->held) return 0;                                                   /* RULE-NODE:EXIT_SWEEP_HELD */
    if (!s->have_dest) {
        uint32_t index = 0;
        gz_status_t st;
        if (!c->xs_out || !port->take_dest(port->ctx, sc, &index)) return 0;
        if ((st = xs_save_dest(c->xs_out, sc, index)) != GZ_OK) {             /* RULE-NODE:EXIT_DEST_SAVED */
            if (c->xs_out_st == GZ_OK) c->xs_out_st = st;
            return 0;
        }
        s->have_dest = 1;
        s->dest = index;
        s->dest_new = 1;
    }
    xs_key(c, s->i, &k);
    return port->sweep(port->ctx, &k, s->dest, in, n, locktime, rate, tx, cap, tx_len);
}

static uint32_t xs_fee(void *ctx)
{
    xs_host_t *s = ctx;
    const gz_node_exit_port_t *port = xs_port(s->c);
    return port->fee_rate ? port->fee_rate(port->ctx) : 0;
}

/* Entry i's tree given back to the signer, if it holds it (rev2nd181 M2): the signer holds a bounded number of
 * trees for the whole run, so an ended engine, or an entry reused, must not keep one. */
static void xs_release(gz_node_t *c, int i)
{
    xs_host_t *s = xs_h(c, (size_t)i);
    const gz_node_exit_port_t *port = xs_port(c);
    if (!s->held) return;
    if (port && port->release) port->release(port->ctx, xs_at(c, (size_t)i)->scope);   /* RULE-NODE:EXIT_RELEASE */
    s->held = 0;
}

/* Host entry i, cleared, for `scope`, its engine made with the composite's port. */
static gz_status_t xs_open(gz_node_t *c, int i, const uint8_t scope[32])
{
    xs_host_t *s = xs_h(c, (size_t)i);
    gz_xe_port_t p;
    gz_status_t st;
    memset(&p, 0, sizeof p);                     /* no bump, no verify: a host's (revkp4a L4) */
    xs_release(c, i);
    xs_clear(c, i);
    s->c = c;
    s->i = (uint32_t)i;
    p.sweep = xs_sweep;
    p.fee_rate = xs_fee;
    p.ctx = s;
    if ((st = gz_xe_init(xs_at(c, (size_t)i), scope, &p)) != GZ_OK) return st;
    gz_xe_set_fee_cap(xs_at(c, (size_t)i), c->cfg.auto_fee_cap_sat);   /* B0-10, row 239 */
    c->xs_used[i] = 1;
    c->xs_id[i][0] = 0;
    c->xs_view_hash[i] = 0;
    c->xs_last_id[i][0] = 0;
    return GZ_OK;
}

/* ---- the plan ------------------------------------------------------------------ */

/* The engine's verifier (exit_engine.h): a signed one-input tree transaction, its one witness item a
 * 64-byte BIP 340 signature (SIGHASH_DEFAULT, key path), over the BIP 341 message for (amount, script). */
static int xs_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    gz_node_t *c = ctx;
    secp256k1_xonly_pubkey pk;
    uint8_t msg[32];
    size_t ul = 0;
    int had = 0;
    const uint8_t *w;
    if (script[0] != 0x51 || script[1] != 0x20 || len < 4u + 66u) return 0;
    /* The witness read from the end: right for a one-input transaction whose witness is one 64-byte item (a
     * tree node, key path), the only kind the plan verifies; gz_xe_strip_witness below fails anything else
     * that does not parse (rev162 L5). */
    w = tx + len - 4u - 66u;
    if (w[0] != 0x01 || w[1] != 0x40) return 0;                  /* one item, 64 bytes, before the lock time */
    if (!gz_xe_strip_witness(tx, len, c->xh->work, sizeof c->xh->work, &ul, &had) || !had) return 0;
    if (!gz_tx_sighash1(c->xh->work, ul, amount, script, 34, msg)) return 0;
    if (!secp256k1_xonly_pubkey_parse((const secp256k1_context *)c->cfg.secp, &pk, script + 2)) return 0;
    return secp256k1_schnorrsig_verify((const secp256k1_context *)c->cfg.secp, w + 2, msg, 32, &pk);   /* RULE-NODE:EXIT_VERIFY */
}

/* The host's Complete round of `scope` whose funding is `funding` (NULL: any). */
static const gz_sign_round_t *xs_round_of(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    if (!c->sign_on) return NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state == GZ_SIGN_ROUND_FREE || !same32(r->def.outer_digest, scope)) continue;
        if (funding && (!same32(r->def.funding_txid, funding->txid) || r->def.funding_vout != funding->vout)) continue;
        if (r->state == GZ_SIGN_ROUND_COMPLETE || r->state == GZ_SIGN_ROUND_DONE) return r;   /* the host's signed rounds */
    }
    return NULL;
}

/* The build inputs of the tree of proposal p in the host lobby of slot i, as sg_tree builds it (signslot.c).
 * prm is the caller's work space, declared at its function scope: inlined into a block of the caller, a local
 * of this size gets gcc's scope-poisoning calls in a checker build, which the isolation check refuses. */
static int xs_hold_from(const gz_terms_outer_t *terms, uint32_t epoch, uint32_t key_index, const gz_tree_proposal_t *p,
                        gz_tree_params_t *prm, xs_hold_t *h)
{
    uint32_t n = (uint32_t)p->n_participants - 1u;
    memset(h, 0, sizeof *h);
    if (gz_tree_params(terms, n, prm) != GZ_TREE_P_OK || prm->n_levels > GZ_TREE_MAX_LEVELS) return 0;
    h->epoch = epoch;
    h->key_index = key_index;
    memcpy(h->levels, prm->levels, prm->n_levels);
    h->n_levels = (uint8_t)prm->n_levels;
    h->fixed_levels = p->fixed_levels;
    h->n_members = n;
    memcpy(h->host_key, p->participants[0].factory_key, 33);
    for (uint32_t k = 0; k < n; k++) memcpy(h->member_keys[k], p->participants[k + 1].factory_key, 33);
    h->end_height = p->end_height;
    h->tree_feerate = p->tree_feerate;
    h->lstock_csv = p->lstock_delay;
    memcpy(h->funding.txid, p->funding_txid, 32);
    h->funding.vout = p->funding_vout;
    h->funding_amount = p->funding_amount;
    memcpy(h->funding_script, p->funding_script, 34);
    return 1;
}

/* The tree builder's inputs from a hold (pointers into it). */
static void xs_hold_in(const xs_hold_t *h, gz_tree_build_in_t *in)
{
    memset(in, 0, sizeof *in);
    in->levels = h->levels;
    in->n_levels = h->n_levels;
    in->fixed_levels = h->fixed_levels;
    in->n_members = h->n_members;
    in->host_key = h->host_key;
    in->member_keys = (const uint8_t(*)[33])h->member_keys;
    in->end_height = h->end_height;
    in->tree_feerate = h->tree_feerate;
    in->lstock_csv = h->lstock_csv;
    memcpy(in->funding_txid, h->funding.txid, 32);
    in->funding_vout = h->funding.vout;
    in->funding_amount = h->funding_amount;
    memcpy(in->funding_script, h->funding_script, 34);
}

/* exit_hold's bytes (exit.md 3.4). */
static size_t xs_hold_enc(const uint8_t scope[32], const xs_hold_t *h, uint8_t *buf, size_t cap)
{
    uint8_t e[4], ki[4], fx[1], end[4], fr[8], ls[4], op[36], amt[8];
    size_t at = 0;
    int ok;
    gz_put_u32(e, h->epoch);
    gz_put_u32(ki, h->key_index);
    fx[0] = h->fixed_levels;
    gz_put_u32(end, h->end_height);
    gz_put_u64(fr, h->tree_feerate);
    gz_put_u32(ls, h->lstock_csv);
    memcpy(op, h->funding.txid, 32);
    gz_put_u32(op + 32, h->funding.vout);
    gz_put_u64(amt, h->funding_amount);
    ok = gz_rec_put(buf, cap, &at, 0, scope, 32) == GZ_OK && gz_rec_put(buf, cap, &at, 2, e, 4) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 4, ki, 4) == GZ_OK && gz_rec_put(buf, cap, &at, 6, h->levels, h->n_levels) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 8, fx, 1) == GZ_OK && gz_rec_put(buf, cap, &at, 10, h->host_key, 33) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 12, &h->member_keys[0][0], 33u * h->n_members) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 14, end, 4) == GZ_OK && gz_rec_put(buf, cap, &at, 16, fr, 8) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 18, ls, 4) == GZ_OK && gz_rec_put(buf, cap, &at, 20, op, 36) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 22, amt, 8) == GZ_OK && gz_rec_put(buf, cap, &at, 24, h->funding_script, 34) == GZ_OK;
    return ok ? at : 0;
}

static int xs_field(gz_bytes_t r, uint64_t type, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(r, type, v) == 1 && (len == 0 || v->len == len);
}

static int xs_hold_dec(gz_bytes_t r, xs_hold_t *h)
{
    gz_bytes_t v;
    memset(h, 0, sizeof *h);
    if (!xs_field(r, 2, 4, &v)) return 0;
    h->epoch = gz_get_u32(v.data);
    if (!xs_field(r, 4, 4, &v)) return 0;
    h->key_index = gz_get_u32(v.data);
    if (!xs_field(r, 6, 0, &v) || v.len < 1 || v.len > GZ_TREE_MAX_LEVELS) return 0;
    memcpy(h->levels, v.data, v.len);
    h->n_levels = (uint8_t)v.len;
    if (!xs_field(r, 8, 1, &v)) return 0;
    h->fixed_levels = v.data[0];
    if (!xs_field(r, 10, 33, &v)) return 0;
    memcpy(h->host_key, v.data, 33);
    if (!xs_field(r, 12, 0, &v) || v.len == 0 || v.len % 33 || v.len / 33 > GZ_NODE_MAX_PARTICIPANTS - 1) return 0;
    h->n_members = (uint32_t)(v.len / 33);
    memcpy(&h->member_keys[0][0], v.data, v.len);
    if (!xs_field(r, 14, 4, &v)) return 0;
    h->end_height = gz_get_u32(v.data);
    if (!xs_field(r, 16, 8, &v)) return 0;
    h->tree_feerate = gz_get_u64(v.data);
    if (!xs_field(r, 18, 4, &v)) return 0;
    h->lstock_csv = gz_get_u32(v.data);
    if (!xs_field(r, 20, 36, &v)) return 0;
    memcpy(h->funding.txid, v.data, 32);
    h->funding.vout = gz_get_u32(v.data + 32);
    if (!xs_field(r, 22, 8, &v)) return 0;
    h->funding_amount = gz_get_u64(v.data);
    if (!xs_field(r, 24, 34, &v)) return 0;
    memcpy(h->funding_script, v.data, 34);
    return 1;
}

/* Hand slot i's tree to the signer: rebuilt from its hold by the tree rules, and exactly the plan's transactions
 * (count and every txid), else not held (exit.md 6.8, "The signer's tree after a start"). */
static void xs_hold_now(gz_node_t *c, int i)
{
    xs_host_t *s = xs_h(c, (size_t)i);
    const gz_xe_t *x = xs_at(c, (size_t)i);
    const gz_node_exit_port_t *port = xs_port(c);
    gz_tree_build_in_t in;
    gz_node_exit_key_t k;
    s->held = 0;
    s->hold_tried = 1;
    if (!s->have_hold || !x->have_plan) return;
    xs_hold_in(&s->hold, &in);
    if (gz_tree_build(&in, (const gz_tree_crypto_t *)c->cfg.tree_crypto, &c->xh->tree) != GZ_TREE_B_OK) return;
    if (c->xh->tree.n_nodes != x->plan.n_nodes) return;                       /* RULE-NODE:EXIT_HOLD_SAME_TREE */
    for (uint16_t j = 0; j < c->xh->tree.n_nodes; j++)
        if (memcmp(c->xh->tree.node[j].txid, x->plan.node[j].txid, 32) != 0) return;
    xs_key(c, (size_t)i, &k);
    s->held = port->hold(port->ctx, &k, &in, &c->xh->tree, s->have_dest ? s->dest : GZ_NODE_EXIT_NO_PIN) == 1;
}

/* After an engine call: the lines of what the port did (outward, so after the engine's saves). */
static gz_status_t xs_after(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = c->xs_out_st;
    c->xs_out = NULL;
    c->xs_out_st = GZ_OK;
    if (st != GZ_OK) return st;
    for (size_t i = 0; i < c->xs_cap; i++) {
        xs_host_t *s = xs_h(c, i);
        const gz_xe_t *x = xs_at(c, i);
        int used = c->xs_used[i];
        if (s->dest_new) {
            s->dest_new = 0;
            if ((st = xs_line(c, out, "exit-destination", x->scope, " index=", s->dest)) != GZ_OK) return st;
        }
        if (used && x->have_plan && x->ended && s->held) xs_release(c, (int)i);   /* RULE-NODE:EXIT_RELEASE_ENDED */
        if (used && x->have_plan && !x->ended && s->hold_tried && !s->held && !s->unheld_said) {
            s->unheld_said = 1;
            if ((st = xs_line(c, out, "host_recovery_unheld", x->scope, NULL, 0)) != GZ_OK) return st;
        }
    }
    return GZ_OK;
}

static void xs_before(gz_node_t *c, gz_action_list_t *out)
{
    c->xs_out = out;
    c->xs_out_st = GZ_OK;
}

/* The open hosted lobby slot of `scope`, or -1. */
static int xs_lobby_of(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    if (i < 0 || !c->slots[i].host || c->slots[i].kind != SLOT_KIND_LOBBY) return -1;
    return i;
}

/* The plan of round r, into c->xs_plan, and the tree's build inputs into c->xh->hold: NULL, or a log word for
 * why not. ONE source of the build inputs (exit_hold's contents): `kept`, the inputs the check before funding
 * kept in the waiting slot (rev162 M1), else the open lobby's terms, key slot and the round's proposal. The tree
 * is rebuilt from those inputs and must be the round's, byte for byte. */
static const char *xs_build(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const xs_hold_t *kept)
{
    struct xs_hmem *m = c->xh;
    gz_xe_tree_in_t in;
    gz_tree_build_in_t bi;
    gz_tree_params_t prm;   /* function scope: no scope-poisoning calls in a checker build (xs_hold_from) */
    gz_xe_plan_err_t e;
    uint32_t n;
    if (!r) return "exit-plan-refused-no-round";
    if (kept) {
        m->hold = *kept;
    } else {
        const gz_tree_proposal_t *p = NULL;
        int i = xs_lobby_of(c, scope);
        if (i < 0) return "exit-plan-refused-no-lobby";
        if (!gz_fd_proposal(c, r, &p) || p->n_participants < 2 || p->n_participants > GZ_NODE_MAX_PARTICIPANTS)
            return "exit-plan-refused-proposal";
        if (!xs_hold_from(&c->slots[i].lobby.h.terms, c->slots[i].key_epoch, c->slots[i].key_index, p, &prm, &m->hold))
            return "exit-plan-refused-tree";
    }
    if (m->hold.n_members < 1 || m->hold.n_members > GZ_NODE_MAX_PARTICIPANTS - 1) return "exit-plan-refused-proposal";
    xs_hold_in(&m->hold, &bi);
    if (gz_tree_build(&bi, (const gz_tree_crypto_t *)c->cfg.tree_crypto, &m->tree) != GZ_TREE_B_OK)
        return "exit-plan-refused-tree";
    /* The tree the round signed, byte for byte, every transaction with its final signature. */
    if (m->tree.n_nodes != r->def.n_items || m->tree.n_nodes > GZ_NODE_MAX_TREE) return "exit-plan-refused-tree";   /* RULE-NODE:EXIT_SAME_TREE */
    for (uint16_t k = 0; k < m->tree.n_nodes; k++) {
        if (!r->have_final[k]) return "exit-plan-refused-unsigned";                   /* RULE-NODE:EXIT_ALL_SIGNED */
        if (m->tree.node[k].tx_len != r->def.items[k].tx_len ||
            memcmp(m->tree.node[k].tx, gz_sign_item_tx(&r->def, k), r->def.items[k].tx_len) != 0)
            return "exit-plan-refused-tree";
        memcpy(m->sigs[k], r->final_sig[k], 64);
    }
    n = m->hold.n_members;
    for (uint32_t k = 0; k < n; k++) memcpy(m->keys[k], m->hold.member_keys[k], 33);
    memset(&in, 0, sizeof in);
    memcpy(in.scope, scope, 32);
    in.tree = &m->tree;
    in.sigs = (const uint8_t(*)[64])m->sigs;
    in.member_keys = (const uint8_t(*)[33])m->keys;
    in.host_key = m->hold.host_key;
    in.n_members = n;
    in.end_height = m->hold.end_height;
    in.c = gz_exit_signet();
    in.verify = xs_verify;
    in.verify_ctx = c;
    /* The owed snapshot, failing closed (D2): the configured hook, else "no channels". */
    gz_xe_owed_snapshot(c->cfg.exit_owed ? c->cfg.exit_owed : gz_xe_owed_no_channels, c->cfg.exit_owed_ctx, n, m->owed);
    e = gz_xe_plan_host(&in, m->owed, &c->xs_plan);
    switch (e) {
    case GZ_XE_PLAN_OK: return NULL;
    case GZ_XE_PLAN_PAYOUT_TREE: return "exit-plan-refused-payout-tree";
    case GZ_XE_PLAN_BAD_SIGNATURE: return "exit-plan-refused-signature";
    case GZ_XE_PLAN_BAD_TREE: return "exit-plan-refused-bad-tree";
    default: return "exit-plan-refused";
    }
}

/* exit_hold of entry i, appended to out (one save). */
static gz_status_t xs_save_hold(gz_node_t *c, int i, gz_action_list_t *out)
{
    uint8_t buf[1536];
    size_t n;
    if ((n = xs_hold_enc(xs_at(c, (size_t)i)->scope, &xs_h(c, (size_t)i)->hold, buf, sizeof buf)) == 0)
        return gz_c_bug(c, ENG_EXIT);
    return xs_save1(out, GZ_XS_REC_HOLD, buf, n);
}

/* By the proposal the round was begun with and its records alone (54), as every rebuild asks; never by the terms. */
int gz_xs_solo_round(gz_node_t *c, const gz_sign_round_t *r, const gz_tree_proposal_t **p)
{
    const gz_tree_proposal_t *q = NULL;
    uint8_t form = GZ_TREE_FORM_NONE;
    uint32_t version = 0;
    if (!r || !gz_fd_proposal(c, r, &q) || !q->has_distribution) return 0;
    if (p) *p = q;
    return gz_tree_saved_form(q, GZ_TREE_PROFILE_D2, &form, &version) && form == GZ_TREE_FORM_SOLO;
}

/* The close's basis, in the check's own list (closeslot.c): beside exit_hold, or beside the recovery's plan. */
static const char *xs_basis(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, gz_action_list_t *out,
                            gz_status_t *st)
{
    if (gz_cl_on(c) && gz_sg_close_basis_host(c, scope, r, gz_cl_work(c)) &&
        (*st = gz_cl_basis_save(c, gz_cl_work(c), out)) != GZ_OK)                              /* RULE-NODE:CLOSE_BASIS_AT_CHECK */
        return "exit-plan-refused";
    return NULL;
}

const char *gz_xs_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, gz_action_list_t *out,
                        gz_status_t *st)
{
    const gz_tree_proposal_t *p = NULL;
    const char *why;
    int i;
    *st = GZ_OK;
    if (!gz_xs_host_on(c)) return "exit-plan-refused-no-engine";                                 /* RULE-NODE:EXIT_NEEDED */
    /* a solo tree: the host's recovery has the plan, in places of its own (recslot.c); a release refuses it there */
    if (gz_xs_solo_round(c, r, &p)) {                                                     /* RULE-NODE:EXIT_SOLO_ASKS_RECOVERY */
        why = gz_rec_check(c, scope, r, p, out, st);
        return why || *st != GZ_OK ? why : xs_basis(c, scope, r, out, st);
    }
    if (!gz_xs_room(c, scope)) return "exit-plan-refused-slots";                            /* RULE-NODE:EXIT_ROOM_AT_FUNDING */
    if ((i = xs_find(c, scope)) >= 0 && xs_at(c, (size_t)i)->have_plan) return "exit-plan-refused-planned";
    if ((why = xs_build(c, scope, r, NULL)) != NULL) return why;
    if ((i = xs_take(c, scope)) < 0) return "exit-plan-refused-slots";
    /* The plan waits in its slot with the tree's build inputs it was checked with, and those inputs are journaled
     * now, as exit_hold, ahead of everything the funding's signature and broadcast save or send (rev2nd181 M1):
     * the plan at live is rebuilt from them, the lobby open or not and across any restart (rev162 M1). The
     * engine holds no plan yet. */
    if (xs_open(c, i, scope) != GZ_OK) {
        xs_clear(c, i);
        return "exit-plan-refused";
    }
    c->xh->h[i].hold = c->xh->hold;
    c->xh->h[i].hold_kept = 1;
    if ((*st = xs_save_hold(c, i, out)) != GZ_OK) {                         /* RULE-NODE:EXIT_HOLD_AT_CHECK */
        xs_clear(c, i);
        return "exit-plan-refused";
    }
    c->xh->h[i].have_hold = 1;
    return xs_basis(c, scope, r, out, st);
}

static gz_status_t xs_unplanned(gz_node_t *c, const uint8_t scope[32], const char *why, gz_action_list_t *out)
{
    gz_status_t st;
    c->xs_unplanned++;
    if ((st = xs_line(c, out, "host_recovery_unplanned", scope, NULL, 0)) != GZ_OK) return st;
    return why ? xs_line(c, out, why, scope, NULL, 0) : GZ_OK;
}

gz_status_t gz_xs_live(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out)
{
    const char *why;
    int i, refused = 0, saved = 0;
    size_t from;
    gz_status_t st;
    if (!gz_xs_host_on(c)) return xs_unplanned(c, scope, "exit-plan-refused-no-engine", out);
    if (gz_rec_planned(c, scope, funding)) return GZ_OK;      /* a solo tree: its plan was saved before its funding was signed */
    if ((i = xs_find(c, scope)) >= 0 && xs_at(c, (size_t)i)->have_plan) return GZ_OK;   /* already planned (a replay) */
    /* The plan again, on the same bytes: the round that funded this outpoint, from the build inputs its check
     * kept (so a lobby closed since does not leave the factory unplanned; rev162 M1), else the open lobby's
     * (after a restart). They are what exit_hold saves below: one mechanism. */
    if ((why = xs_build(c, scope, xs_round_of(c, scope, funding),
                        i >= 0 && c->xh->h[i].hold_kept ? &c->xh->h[i].hold : NULL)) != NULL)   /* RULE-NODE:EXIT_TERMS_KEPT */
        return xs_unplanned(c, scope, why, out);
    if (memcmp(c->xs_plan.funding.txid, funding->txid, 32) != 0 || c->xs_plan.funding.vout != funding->vout)
        return xs_unplanned(c, scope, "exit-plan-refused-funding", out);
    saved = i >= 0 && c->xh->h[i].have_hold;   /* its exit_hold journaled by the check (rev2nd181 M1) */
    if ((i = xs_take(c, scope)) < 0) return xs_unplanned(c, scope, "exit-plan-refused-slots", out);
    if ((st = xs_open(c, i, scope)) != GZ_OK) return st;
    /* The saves first: they join the funding engine's live record (fundslot.c): the plan, then the tree's build
     * inputs (exit_hold), so that the signer can hold the tree again at every start. */
    from = out->count;
    xs_before(c, out);
    st = gz_xe_set_plan(xs_at(c, (size_t)i), &c->xs_plan, out, &refused);   /* RULE-NODE:EXIT_SET_PLAN */
    c->xs_out = NULL;
    if (st != GZ_OK) return st;
    if (refused) {
        xs_clear(c, i);
        return xs_unplanned(c, scope, "exit-plan-refused-set", out);
    }
    {
        xs_host_t *s = &c->xh->h[i];
        s->hold = c->xh->hold;
        /* A factory checked by an older build has no exit_hold yet: saved here, in the plan's batch. */
        if (!saved && (st = xs_save_hold(c, i, out)) != GZ_OK) return st;   /* RULE-NODE:EXIT_HOLD_SAVED */
        /* The plan's save is followed by its watch: exit_hold joins it, in order, so that the plan, exit_hold and
         * the funding engine's live record are one batch (journal.md 9.1). */
        if ((st = gz_action_list_merge_saves(out, from, out->count)) != GZ_OK)   /* RULE-NODE:EXIT_HOLD_ONE_BATCH */
            return st == GZ_ERR_NO_SPACE ? gz_c_bug(c, ENG_EXIT) : st;
        s->have_hold = 1;
        xs_hold_now(c, i);
    }
    if ((st = xs_line(c, out, "exit-planned", scope, " auto_from=", gz_xe_auto_begin(&xs_at(c, (size_t)i)->plan))) != GZ_OK)
        return st;
    /* where the build inputs came from: 1 those the check journaled (exit_hold), 0 the open lobby's */
    if ((st = xs_line(c, out, "exit-inputs", scope, " journaled=", (uint64_t)saved)) != GZ_OK) return st;
    if (c->xh->h[i].held) return xs_line(c, out, "exit-held", scope, NULL, 0);
    xs_before(c, out);
    return xs_after(c, out);
}

static gz_status_t xs_host_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_bytes_t v;
    int i;
    if (!gz_xs_host_on(c)) return GZ_ERR_CORRUPT;
    if (!gz_rec_valid(rec->bytes) || gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
    i = xs_find(c, v.data);
    if (i < 0) {
        /* A factory's first record is its exit_hold (saved at the check before funding) or, checked by an older
         * build, its plan; a later one of a factory with no slot is damage. */
        if (rec->type != GZ_XE_REC_PLAN && rec->type != GZ_XS_REC_HOLD) return GZ_ERR_CORRUPT;
        if ((i = xs_take(c, v.data)) < 0) {
            /* No room for a waiting factory's inputs: every slot runs an engine or waits for a funding that can
             * still go live, so this one's funding cannot (D33 counted it at its check). Not damage. */
            if (rec->type == GZ_XS_REC_HOLD) return GZ_OK;
            return GZ_ERR_CORRUPT;   /* more unended plans than slots: D33 broken */
        }
        if (xs_open(c, i, v.data) != GZ_OK) return GZ_ERR_CORRUPT;
    }
    if (rec->type == GZ_XS_REC_HOLD) {
        xs_host_t *s = xs_h(c, (size_t)i);
        const gz_xe_t *x = xs_at(c, (size_t)i);
        /* At most one once planned; before the plan a later check of the same lobby (another attempt) replaces
         * the inputs, as it does in memory. */
        if ((s->have_hold && x->have_plan) || !xs_hold_dec(rec->bytes, &s->hold)) return GZ_ERR_CORRUPT;
        s->have_hold = 1;
        s->hold_kept = !x->have_plan;   /* before the plan: the inputs the plan at live is built from */
        return GZ_OK;
    }
    if (rec->type == GZ_XS_REC_DEST) {
        xs_host_t *s = xs_h(c, (size_t)i);
        if (s->have_dest || !xs_field(rec->bytes, 2, 4, &v)) return GZ_ERR_CORRUPT;   /* at most one per factory */
        s->have_dest = 1;
        s->dest = gz_get_u32(v.data);
        if (s->dest != UINT32_MAX && s->dest + 1 > c->xs_dest_next) c->xs_dest_next = s->dest + 1;
        return GZ_OK;
    }
    return gz_xe_load(xs_at(c, (size_t)i), rec, at);
}

/* The host's resume, one entry a call: each engine sends again what it had sent and sets its watches (exit.md 6.8). */
static gz_status_t xs_host_resume(gz_node_t *c, gz_action_list_t *out, int *more)
{
    const gz_node_exit_port_t *port = xs_port(c);
    *more = 0;
    /* Before any sweep of this start: the receive floor past every saved destination (rev2nd181 L1). */
    if (!c->xs_floor_told) {
        c->xs_floor_told = 1;
        if (c->xs_dest_next && port && port->dest_floor) port->dest_floor(port->ctx, c->xs_dest_next);   /* RULE-NODE:EXIT_DEST_FLOOR */
    }
    while ((size_t)c->xs_resume_at < c->xs_cap) {
        xs_host_t *s = xs_h(c, (size_t)c->xs_resume_at);
        size_t before = out->count;
        int m = 0;
        gz_status_t st;
        if (!xs_running(c, (size_t)c->xs_resume_at)) {
            c->xs_resume_at++;
            continue;
        }
        if (!s->hold_tried) xs_hold_now(c, c->xs_resume_at);   /* once per start, before any sweep */
        xs_before(c, out);
        st = gz_xe_resume(xs_at(c, (size_t)c->xs_resume_at), out, &m);
        if (st == GZ_OK) st = xs_after(c, out);
        c->xs_out = NULL;
        if (st != GZ_OK) return st;
        if (!m) c->xs_resume_at++;
        if (m || out->count > before) {
            *more = (size_t)c->xs_resume_at < c->xs_cap;
            return GZ_OK;
        }
    }
    return GZ_OK;
}

static gz_status_t xs_recover(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t sc, rv;
    const gz_node_exit_port_t *port = xs_port(c);
    uint32_t rate = 0;
    int i, refused = 0, fr;
    gz_xe_t *x;
    gz_status_t st;
    const char *err = NULL;
    if (!gz_xs_host_on(c)) return np_command_result(out, cmd, 503, "exit_unavailable");   /* RULE-NODE:RECOVER_HOST_ONLY */
    if (gz_rec_find(cmd, 12, &sc) != 1 || sc.len != 32) return np_command_result(out, cmd, 400, "bad_request");
    if ((fr = gz_rec_find(cmd, 14, &rv)) < 0 || (fr == 1 && rv.len != 4)) return np_command_result(out, cmd, 400, "bad_request");
    if (fr == 1) rate = gz_get_u32(rv.data);
    i = xs_find(c, sc.data);
    if (i < 0 || !xs_at(c, (size_t)i)->have_plan) return np_command_result(out, cmd, 404, "no_recovery_plan");
    x = xs_at(c, (size_t)i);
    if (x->ended) return np_command_result(out, cmd, 409, "nothing_to_recover");          /* RULE-NODE:RECOVER_ENDED */
    if (x->started) return np_command_result(out, cmd, 409, "not_yet");                    /* RULE-NODE:RECOVER_STARTED */
    if (!rate && port->fee_rate) rate = port->fee_rate(port->ctx);
    if (!rate) rate = GZ_XE_RATE_DEFAULT;
    xs_before(c, out);
    st = gz_xe_begin(x, NULL, GZ_XE_WHY_HOST_RECOVER, rate, out, &refused);
    if (st == GZ_OK) st = xs_after(c, out);
    c->xs_out = NULL;
    if (st != GZ_OK) return st;
    switch (refused) {
    case 0: break;
    case GZ_XE_REFUSED_NO_TIP: err = "chain_in_doubt"; break;
    case GZ_XE_REFUSED_PROFILE: err = "payout_tree"; break;
    case GZ_XE_REFUSED_STARTED: err = "not_yet"; break;
    default: err = "no_recovery_plan"; break;
    }
    if (err) return np_command_result(out, cmd, refused == GZ_XE_REFUSED_NO_PLAN ? 404 : 409, err);
    if ((st = xs_line(c, out, "host_recovery_started", sc.data, " rate=", rate)) != GZ_OK) return st;
    return np_command_result(out, cmd, 202, NULL);
}

/* A chain event at the host's engines: every one with a plan, not ended, takes its own reports and drops the
 * rest (exit_engine.c), its port's lines after it. */
static gz_status_t xs_host_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_status_t st;
    for (size_t i = 0; i < c->xs_cap; i++) {
        gz_xe_t *x = xs_at(c, i);
        int was_ended = x->ended;
        if (!xs_running(c, i)) continue;
        xs_before(c, out);
        st = gz_xe_handle(x, ev, out);
        if (st == GZ_OK) st = xs_after(c, out);
        c->xs_out = NULL;
        if (st != GZ_OK) return st;
        if (!was_ended && x->ended && (st = xs_line(c, out, "host_recovery_done", x->scope, " how=", x->ended_how)) != GZ_OK)
            return st;
    }
    return GZ_OK;
}

/* ---- for the cooperative close (closeslot.c) -------------------------------------- */

gz_status_t gz_xs_end_closed(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out, size_t save_at)
{
    int i = xs_find(c, scope), refused = 0;
    gz_status_t st;
    if (i < 0) return xs_line(c, out, "close-no-exit-engine", scope, NULL, 0);
    xs_before(c, out);
    st = gz_xe_end_closed(xs_at(c, (size_t)i), out, save_at, &refused);
    if (st == GZ_OK && gz_xs_host_on(c)) st = xs_after(c, out);
    c->xs_out = NULL;
    if (st != GZ_OK) return st;
    xs_pend_drop(c, scope);
    return xs_line(c, out, refused ? "close-exit-already-ended" : "close-exit-ended", scope, NULL, 0);
}

/* ---- for the live-funding guard (fundslot.c; spec/exit.md C-9 step 2) ------------------------------------- */

gz_status_t gz_xs_end_void(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out)
{
    int i = gz_xs_on(c) ? xs_find(c, scope) : -1, refused = 0;
    gz_status_t st;
    if (i < 0) return xs_line(c, out, "void-no-exit-engine", scope, NULL, 0);
    xs_before(c, out);
    st = gz_xe_end_void(xs_at(c, (size_t)i), out, &refused);                         /* RULE-NODE:VOID_ENDS_EXIT */
    if (st == GZ_OK && gz_xs_host_on(c)) st = xs_after(c, out);
    c->xs_out = NULL;
    if (st != GZ_OK) return st;
    xs_pend_drop(c, scope);
    return xs_line(c, out, refused ? "void-exit-already-ended" : "void-exit-ended", scope, NULL, 0);
}

int gz_xs_void_pending(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_xs_on(c) ? xs_find(c, scope) : -1;
    return i >= 0 && !xs_at(c, (size_t)i)->ended;
}

int gz_xs_host_dest(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out, uint32_t *index, gz_status_t *st)
{
    const gz_node_exit_port_t *port = xs_port(c);
    int i = gz_xs_host_on(c) ? xs_find(c, scope) : -1;
    xs_host_t *s;
    if (!gz_xs_host_on(c)) return 0;
    *st = GZ_OK;
    if (!port || !port->take_dest) return 0;
    if (i < 0) {
        /* a factory without a recovery slot (none can be made now): a fresh receive index, which close_plan keeps */
        return port->take_dest(port->ctx, scope, index);
    }
    s = xs_h(c, (size_t)i);
    if (!s->have_dest || s->dest == UINT32_MAX) {
        uint32_t k = 0;
        if (!port->take_dest(port->ctx, scope, &k)) return 0;
        if ((*st = xs_save_dest(out, scope, k)) != GZ_OK) return 0;   /* the same destination as a recovery's */
        s->have_dest = 1;
        s->dest = k;
        if (k + 1 > c->xs_dest_next) c->xs_dest_next = k + 1;
    }
    *index = s->dest;
    return 1;
}

int gz_xs_recovering(gz_node_t *c, const uint8_t scope[32])
{
    int i = xs_find(c, scope);
    return i >= 0 && (xs_at(c, (size_t)i)->started || xs_at(c, (size_t)i)->ended);
}

/* ---- load, resume, handle ------------------------------------------------------- */

void gz_xs_forget(gz_node_t *c, const uint8_t scope[32])
{
    const int i = gz_xs_on(c) ? xs_find(c, scope) : -1;
    if (i >= 0) c->xs_used[i] = 0;
    for (size_t k = 0; c->xs_mem && k < c->xs_att_cap; k++)
        if (xs_att(c, k)->used && memcmp(xs_att(c, k)->held.scope, scope, 32) == 0) xs_att(c, k)->used = 0;
}

void gz_xs_live_damaged(gz_node_t *c, const uint8_t scope[32])
{
    uint8_t txid[32];
    const gz_outpoint_t *op = NULL;
    const int i = xs_find(c, scope), k = xs_live_add(c, scope);
    if (c->cfg.host) {
        xs_set_mark(c, scope, XS_HOST);
        return;
    }
    c->xs_live[k].has_funding = 0;                /* an earlier one's may be another attempt's */
    if (!gz_vs_live_funding(c, scope, txid)) return;
    if (i >= 0 && xs_at(c, (size_t)i)->have_plan) op = &xs_at(c, (size_t)i)->plan.funding;
    if (op && memcmp(op->txid, txid, 32) != 0) op = NULL;
    for (size_t j = 0; !op && j < c->xs_att_cap; j++)
        if (xs_att(c, j)->used && memcmp(xs_att(c, j)->held.scope, scope, 32) == 0 && memcmp(xs_att(c, j)->held.funding.txid, txid, 32) == 0)
            op = &xs_att(c, j)->held.funding;                                           /* RULE-NODE:LIVE_FROM_ATTEMPT */
    if (!op) return;                              /* not known: as before it went live, the chain view tells (EA-1) */
    c->xs_live[k].has_funding = 1;
    c->xs_live[k].funding = *op;
}

gz_status_t gz_xs_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_bytes_t v;
    int i;
    if (gz_cl_owns(rec->type)) return gz_cl_load(c, rec);   /* the cooperative close's (closeslot.c) */
    if (gz_rec_owns(rec->type)) return gz_rec_load(c, rec);   /* the host's design-2 recovery's (recslot.c) */
    if (!gz_xs_on(c)) return GZ_ERR_CORRUPT;      /* records no engine of this node reads */
    /* an exit of newer software's: its factory is locked down and the person told; the journal keeps it (verstart.c) */
    if (rec->type != GZ_XS_REC_LIVE && gz_vs_pass_exit(c, rec)) return GZ_OK;           /* RULE-NODE:EXIT_UNREAD_PASSED */
    /* B0-10: an automatic spend as the fee cap judged it. Its engine reads a refusal back, so it is not saved
     * again after a restart (revfcb L-1); an ended exit's, retired from the table, has nothing to hold. */
    if (rec->type == GZ_XE_REC_SPEND) {
        if (!gz_rec_valid(rec->bytes) || gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
        i = xs_find(c, v.data);
        return i < 0 ? GZ_OK : gz_xe_load(xs_at(c, (size_t)i), rec, at);
    }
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
    case GZ_XE_REC_SWEEP_DONE: case GZ_XE_REC_ENDED: case GZ_XE_REC_SEEN: case GZ_XE_REC_RELEASE:
    case GZ_XS_REC_HOLD: case GZ_XS_REC_DEST:
    case GZ_XE_REC_PAYOUTS_HELD:                  /* W1: the member's payouts, the engine's to check */
        break;
#if GZ_CT_SOLO
    case GZ_XSO_REC_HOLD:                         /* payout_hold: the solo walk's, a member's */   /* RULE-NODE:PAYOUT_HOLD_LOADED */
        if (gz_xs_host_on(c)) return GZ_ERR_CORRUPT;
        break;
#endif
    default:
        return (rec->type & 1u) ? GZ_OK : GZ_ERR_CORRUPT;
    }
    /* The host's recovery (P5): its own records, to its entries. */
    if (gz_xs_host_on(c)) return xs_host_load(c, rec, at);   /* RULE-NODE:EXIT_HOST_RECORDS */
    /* A host's records (exit_hold, exit_destination, exit_release) at a node with no host role: damage. */
    if (rec->type == GZ_XS_REC_HOLD || rec->type == GZ_XS_REC_DEST || rec->type == GZ_XE_REC_RELEASE)
        return GZ_ERR_CORRUPT;
    if (gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
    if (xs_is_ended(c, v.data)) return GZ_OK;     /* an ended exit's later records: nothing to hold */
    if ((i = xs_slot(c, v.data)) < 0) return GZ_ERR_NO_SPACE;   /* more live plans than the memory holds: loud, and no damage of this one */
    if (c->xs_att_cap && rec->type == GZ_XE_REC_PAYOUTS_HELD) return xs_att_load(c, xs_at(c, (size_t)i), rec);
    if (c->xs_att_cap && rec->type == GZ_XE_REC_PLAN) return xs_plan_load(c, xs_at(c, (size_t)i), rec, at);
    return gz_xe_load(xs_at(c, (size_t)i), rec, at);
}

/* After the exit engines' own start: the cooperative close (held closes sent again, links again) and, in test builds,
 * the host's design-2 recovery. */
static gz_status_t riders_start(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = gz_cl_start(c, out);
#ifdef GZ_TEST_KINDS
    if (st == GZ_OK) st = gz_rec_start(c, out);
#endif
    return st;
}

static gz_status_t xs_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    gz_status_t st;
    int m = 0;
    *more = 0;
    if (gz_xs_host_on(c)) {   /* the host's: stepped, one entry a call; the close's start after the last */
        if ((st = xs_host_resume(c, out, more)) != GZ_OK || *more) return st;
        return riders_start(c, out);
    }
    for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
        if (!c->xs_used[i]) continue;
        if ((st = gz_xe_resume(xs_at(c, i), out, &m)) != GZ_OK) return st;
    }
    if ((st = xs_att_resume(c, out)) != GZ_OK) return st;
    /* Every factory Live without a plan: tried again at the tips (crypto re-check, 1). */
    for (size_t k = 0; k < XS_LIVE; k++)
        if (c->xs_live[k].used) gz_xs_want_plan(c, c->xs_live[k].scope);
    return riders_start(c, out);
}

/* ---- whose exit starts at E (docs/notes/d2-open.md 6.5) ------------------------------- */

size_t gz_xs_attempt_watches(const gz_node_t *c)
{
    size_t n = 0;
    for (size_t k = 0; c->xs_mem && k < c->xs_att_cap; k++) n += xs_att(c, k)->used && xs_att(c, k)->watched;
    return n;
}

/* EA-3: the funding of each attempt of the scope watched (`on`), the Dead ones too, and no other. A watch that failed is set
 * again, so that the chain view asks once more and a proved word, or none, can replace the unproved one. */
static gz_status_t xs_att_watch(gz_node_t *c, const uint8_t scope[32], int on, uint32_t depth, gz_action_list_t *out)
{
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        xs_att_t *a = xs_att(c, k);
        gz_action_t w;
        gz_status_t st;
        int want, again;
        if (!a->used || memcmp(a->held.scope, scope, 32) != 0) continue;
        want = on;                                                  /* a Dead one too: a false Dead can then be said */
        again = want && a->watched && a->again == 1;                                    /* RULE-NODE:EA_ASKED_AGAIN */
        if (want == a->watched && !again) continue;
        memset(&w, 0, sizeof w);
        w.kind = want ? GZ_ACTION_WATCH_TX : GZ_ACTION_UNWATCH;
        if (want) {
            memcpy(w.u.watch_tx.txid, a->held.funding.txid, 32);
            w.u.watch_tx.depth = a->depth = depth;
        } else {
            w.u.unwatch.is_tx = 1;
            w.u.unwatch.what = a->held.funding;
            w.u.unwatch.what.vout = 0;
        }
        if (!again) a->conf = 0;                                    /* asked again: the failed word stands until its answer */
        a->again = again ? 2 : 0;
        a->watched = want;
        if ((st = gz_action_list_add(out, &w)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* The chain view's word on an attempt's funding; EA-4: as it is now. A confirmation is proved (a block on the checked
 * headers, the transaction in it). A failed watch is not: only a depth fails a watch (action.h), and the view says
 * "deeper than I follow" from the height its sources claim. It is not asked again until set again (xs_att_watch, at
 * the next answered tip); the first answer after that with no confirmation withdraws it. */
static gz_status_t xs_att_told(gz_node_t *c, const gz_chain_event_t *t, gz_action_list_t *out)
{
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        xs_att_t *a = xs_att(c, k);
        uint32_t was = a->conf;
        size_t proved = 0, deep = 0;
        if (!a->used || !a->watched || memcmp(a->held.funding.txid, t->txid, 32) != 0) continue;
        if (t->kind == GZ_CHAIN_TX_CONFIRMED) a->conf = t->confirmations == UINT32_MAX ? UINT32_MAX - 1u : t->confirmations;
        else if (t->kind == GZ_CHAIN_TX_UNCONFIRMED) a->conf = 0;                       /* RULE-NODE:EA_NOT_LATCHED */
        else if (t->kind == GZ_CHAIN_WATCH_FAILED && t->is_tx) a->conf = UINT32_MAX;
        else if (t->kind == GZ_CHAIN_WATCH_SYNCED && t->is_tx && a->again == 2 && a->conf == UINT32_MAX) a->conf = 0;   /* RULE-NODE:EA_DEEP_WITHDRAWN */
        else return GZ_OK;
        a->again = a->conf == UINT32_MAX;
        if (was >= a->depth || a->conf < a->depth || xs_att_over(c, a)) return GZ_OK;   /* a Dead one: said at the tip */
        for (size_t j = 0; j < c->xs_att_cap; j++) {
            const xs_att_t *b = xs_att(c, j);
            if (!b->used || !b->watched || b->conf < b->depth || memcmp(b->held.scope, a->held.scope, 32) != 0 ||
                xs_att_over(c, b))
                continue;
            if (b->conf == UINT32_MAX) deep++;
            else proved++;
        }
        if (a->conf == UINT32_MAX && proved)
            return xs_line(c, out, "exit-attempt-unproved", a->held.scope, " proved=", proved);
        return (proved ? proved : deep) > 1 ? xs_line(c, out, "exit-attempts-conflict", a->held.scope, " buried=", proved ? proved : deep)
                                            : xs_line(c, out, "exit-attempt-funded", a->held.scope, " plan=", (uint64_t)a->have_plan);
    }
    return GZ_OK;
}

/* The person told that place i's exit is due and has not started (rev451a L-1): a line when the wait begins or its
 * reason changes (1 the funded attempt is not known, 2 no plan of it), and the item exit_not_started while it lasts,
 * named after `txid`. why 0: over, the item withdrawn. */
static gz_status_t xs_waits(gz_node_t *c, size_t i, int why, const uint8_t *txid, uint64_t n, gz_action_list_t *out)
{
    gz_status_t st;
    int was = c->xs_wait[i].why;
    if (was == why) return GZ_OK;
    c->xs_wait[i].why = (uint8_t)why;
    if (why && (st = xs_line(c, out, why == 1 ? "exit-waits-attempt" : "exit-attempt-no-plan", xs_at(c, i)->scope,
                             " not_dead=", n)) != GZ_OK)
        return st;
    if (!was == !why) return GZ_OK;
    if (why) memcpy(c->xs_wait[i].id, txid, 8);
    return gz_view_attention_exit_waits(c, xs_at(c, i)->scope, c->xs_wait[i].id, !why, out);   /* RULE-NODE:EA_WAIT_TOLD */
}

/* The plan of attempt `a`, which has none saved (an AT-5 wallet, a stop between its payouts and its plan), made from
 * the signing engine's records without touching the engine. 1: made, a->plan, and it is its payouts' path. */
static int xs_att_plan(gz_node_t *c, const gz_xe_t *x, xs_att_t *a)
{
    gz_xe_tree_in_t in;
    if (gz_sg_exit_input(c, a->held.scope, &a->held.funding, &c->xs_tin, &c->xs_member, c->xs_key) != 0) return 0;
    in = c->xs_tin;
    gz_c_channel_state(c, a->held.scope, &in.has_channel, &in.balance_sat);   /* M5, as gz_c_exit_live */
    if (gz_xe_plan_member(&in, c->xs_member, c->xs_key, &c->xs_plan) != GZ_XE_PLAN_OK ||
        !xs_same_op(&c->xs_plan.funding, &a->held.funding) || !gz_xe_payouts_fit(x, &c->xs_plan, &a->held))
        return 0;
    a->plan = c->xs_plan;
    a->have_plan = 1;
    return 1;
}

/* L-5: an attempt's watch whose lobby has no exit place any more (an ended exit gave it back before the tip that
 * would have dropped it) is dropped, so its place can be used again. */
static gz_status_t xs_att_orphans(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st;
    for (size_t k = 0; k < c->xs_att_cap; k++)
        if (xs_att(c, k)->used && xs_att(c, k)->watched && xs_find(c, xs_att(c, k)->held.scope) < 0 &&
            (st = xs_att_watch(c, xs_att(c, k)->held.scope, 0, 0, out)) != GZ_OK)       /* RULE-NODE:EA_ORPHAN_WATCH */
            return st;
    return GZ_OK;
}

/* A tip answered whole, engine i: *wait 1 when it must not take it, since its exit would start and is not, or not
 * surely, the lobby's. An exit started on another than the certain attempt is set aside here (EA-2). */
static gz_status_t xs_att_at_end(gz_node_t *c, size_t i, uint32_t height, gz_action_list_t *out, int *wait)
{
    gz_xe_t *x = xs_at(c, i);
    int lv = xs_live_find(c, x->scope), live = lv >= 0 && c->xs_live[lv].has_funding, sure, due;
    size_t held = 0, n = 0;
    uint32_t B = x->have_plan ? x->plan.c.B : 0;
    const uint8_t *name = NULL;
    xs_att_t *a;
    gz_status_t st;
    *wait = 0;
    due = x->started || (x->have_plan && height >= x->plan.end_height);
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        a = xs_att(c, k);
        if (!a->used || memcmp(a->held.scope, x->scope, 32) != 0) continue;
        held++;
        n += !xs_att_over(c, a);
        due |= a->have_plan && height >= a->plan.end_height;       /* each attempt has its own E */
        if (a->have_plan && !B) B = a->plan.c.B;
        if (!name) name = a->held.funding.txid;
    }
    if (!held) return GZ_OK;
    if ((st = xs_att_watch(c, x->scope, due && B && !live && !x->ended && n && held > 1, B, out)) != GZ_OK) return st;   /* RULE-NODE:EA_WATCHES */
    /* A Dead attempt whose funding the chain view says is buried: Dead is final (C4(d)), so nothing changes, but it
     * is the one sign of a false Dead the person can get. Once an attempt. */
    for (size_t k = 0; k < c->xs_att_cap; k++) {
        a = xs_att(c, k);
        if (!a->used || !a->watched || a->said || a->conf < a->depth || memcmp(a->held.scope, x->scope, 32) != 0 ||
            !xs_att_over(c, a))
            continue;
        a->said = 1;
        if ((st = xs_line(c, out, "exit-dead-attempt-buried", x->scope, " proved=", a->conf != UINT32_MAX)) != GZ_OK)   /* RULE-NODE:EA_DEAD_BURIED_SAID */
            return st;
    }
    if (x->ended || !due) return xs_waits(c, i, 0, name, n, out);
    a = xs_att_pick(c, x->scope, &sure);
    if (x->started) {
        uint8_t why = x->reason;
        uint32_t begun = x->started_tip;
        int refused = 0, at_end = gz_xe_at_end(x);
        if ((st = xs_waits(c, i, 0, name, n, out)) != GZ_OK) return st;
        if (!sure) return GZ_OK;                                   /* nothing certain: it goes on as it is */
        if (!a) {
            /* None not Dead: it goes on. Live, its payouts not held here (L-2): only an exit of that funding stays. */
            if (!live || xs_same_op(&x->plan.funding, &c->xs_live[lv].funding)) return GZ_OK;   /* RULE-NODE:EA_LIVE_UNHELD */
        } else {
            if (xs_same_op(&a->held.funding, &x->plan.funding)) return GZ_OK;
            if (!a->have_plan && !xs_att_plan(c, x, a)) {          /* L-3: tried first; none: the exit begun stays */
                if (c->xs_wait[i].no_plan) return GZ_OK;
                c->xs_wait[i].no_plan = 1;
                return xs_line(c, out, "exit-attempt-no-plan", x->scope, " started=", 1);   /* RULE-NODE:EA_NO_PLAN_SAID */
            }
        }
        c->xs_wait[i].no_plan = 0;
        if (!gz_xe_set_aside(x, out, &st)) return st;                                   /* RULE-NODE:EA_CHANGED */
        if ((st = xs_line(c, out, "exit-attempt-changed", x->scope, NULL, 0)) != GZ_OK) return st;
        if (!xs_plan_current(c, (int)i) && (st = xs_plan_scope(c, x->scope, out)) != GZ_OK) return st;
        *wait = !xs_plan_current(c, (int)i);
        /* L-4: an exit begun before E for a reason of its own (the person's, a gate failure) begins again with it;
         * at E the engine starts by itself. The person's confirm stands when it was given below E, the old plan's and
         * this one's. Given at or above either, it chose the payouts and waits for E however far below it the tip is now
         * (exit.md 6.4); the person may ask again. With no payouts held nothing starts at E, so it begins.
         * The gate's begin is refused near E (gz_xe_begin), and is then due again. */
        if (*wait || (why != GZ_XE_WHY_USER && why != GZ_XE_WHY_GATE_FAILED)) return GZ_OK;
        if (why == GZ_XE_WHY_USER && !at_end && begun < x->plan.end_height) why |= GZ_XE_WHY_CONFIRMED;   /* RULE-NODE:EA_CONFIRM_STANDS */
        if (why == GZ_XE_WHY_USER && x->have_held) return xs_line(c, out, "exit-attempt-waits-end-date", x->scope, " begun=", begun);   /* RULE-NODE:EA_LEFT_TO_E */
        if ((st = gz_xe_begin(x, NULL, why, 0, out, &refused)) != GZ_OK) return st;     /* RULE-NODE:EA_REASON_KEPT */
        if (refused == GZ_XE_REFUSED_NEAR_END && why == GZ_XE_WHY_GATE_FAILED) xs_gf_due(c, x->scope);   /* RULE-NODE:EA_GATE_DUE_AGAIN */
        return refused ? xs_line(c, out, "exit-attempt-begin-refused", x->scope, " why=", (uint64_t)refused) : GZ_OK;
    }
    if (!sure || (!a && !live)) {
        *wait = 1;                                                                      /* RULE-NODE:EA_NONE_YET */
        return xs_waits(c, i, sure ? 0 : 1, name, n, out);          /* none not Dead: nothing to wait for */
    }
    if (!xs_plan_current(c, (int)i) && (st = xs_plan_scope(c, x->scope, out)) != GZ_OK) return st;
    *wait = !xs_plan_current(c, (int)i);                                                /* RULE-NODE:EA_ITS_OWN_PLAN */
    return xs_waits(c, i, *wait ? 2 : 0, name, n, out);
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
static gz_status_t xs_preview_answer(gz_node_t *c, const gz_xe_t *x, const uint8_t scope[32], gz_bytes_t cmd,
                                     gz_action_list_t *out)
{
    static const char hx[] = "0123456789abcdef";
    static const char a[] = "{\"preview_id\":\"", b[] = "\",\"amount_sat_estimate\":0,\"fee_sat_estimate\":0,\"blocks\":";
    char p[160];
    uint8_t id[16];
    size_t n = 0, k;
    unsigned blocks = x->plan.n_steps;
    char num[8];
    size_t nn = 0;
    static const char held[] = ",\"close_held\":true";
    xs_preview_id(x, id);
    for (k = 0; a[k]; k++) p[n++] = a[k];
    for (k = 0; k < 16; k++) {
        p[n++] = hx[id[k] >> 4];
        p[n++] = hx[id[k] & 15];
    }
    for (k = 0; b[k]; k++) p[n++] = b[k];
    do num[nn++] = (char)('0' + blocks % 10); while ((blocks /= 10) != 0 && nn < sizeof num);
    while (nn) p[n++] = num[--nn];
    /* close.md 8 (A-L5): a signed close held, not yet buried, is shown before the person leaves alone */
    if (gz_cl_holds_open(c, scope))
        for (k = 0; held[k]; k++) p[n++] = held[k];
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
    if (gz_fd_funding_void(c, scope.data)) return np_command_result(out, cmd, 409, "already_exiting");   /* RULE-NODE:VOID_NO_LEAVE */
    if (!xs_plan_current(c, (i = xs_find(c, scope.data))))   /* none, or another attempt's (H1) */
        return xs_live_find(c, scope.data) >= 0 ? np_command_result(out, cmd, 409, "no_exit_plan")
                                                : np_command_result(out, cmd, 404, "no_such_factory");
    x = xs_at(c, (size_t)i);
    if (x->plan.solo) return np_command_result(out, cmd, 409, "not_tree_half");         /* RULE-NODE:SOLO_NO_LEAVE */
    if (!gz_xe_may_begin(x, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED)) return np_command_result(out, cmd, 409, "already_exiting");   /* RULE-NODE:LEAVE_AFTER_FALSE_TIP */
    {
        /* M5 again at the person's confirm, from the state now (review of #135, M4). A design-2 member's payouts are
         * held, and pay it at E wherever the path stops (W1): no refusal. */
        int has = 0;
        uint64_t bal = 0;
        gz_c_channel_state(c, scope.data, &has, &bal);
        if ((has || bal) && !x->have_held) return np_command_result(out, cmd, 409, "not_tree_half");
    }
    {
        /* At most GZ_NODE_MAX_EXITS exits started at once: their watches are the budget (H2). */
        size_t n = 0;
        for (size_t k = 0; k < c->xs_cap; k++)
            if (c->xs_used[k] && (int)k != i && xs_at(c, k)->started && !xs_at(c, k)->ended) n++;
        if (n >= GZ_NODE_MAX_EXITS) return np_command_result(out, cmd, 409, "too_many_exits");
    }
    if (xs_live_find(c, scope.data) < 0) return np_command_result(out, cmd, 409, "not_live");   /* planned at the ack */
    if (code == GZ_CMD_LEAVE_ALONE_PREVIEW) return xs_preview_answer(c, x, scope.data, cmd, out);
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
    {
        /* close.md 8 (A-L5): while a signed close is held and not buried, leaving alone kills it for nothing
         * (the close pays the same, for no fee); only when the person insists (record 8: 1) */
        gz_bytes_t ins;
        int insist = gz_rec_find(cmd, GZ_CMD_REC_ARGS + 8, &ins) == 1 && ins.len == 1 && ins.data[0] == 1;
        if (gz_cl_holds_open(c, scope.data) && !insist)                                /* RULE-NODE:CLOSE_HELD_LEAVE */
            return np_command_result(out, cmd, 409, "close_held");
    }
    if ((st = gz_xe_begin(x, NULL, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED, 0, out, &refused)) != GZ_OK) return st;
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
    if (code == GZ_CMD_EXIT_RECOVER) return xs_recover(c, c->xs_cmd, out);   /* the host's (P5) */
    if (code == GZ_CMD_CLOSE_APPROVE || code == GZ_CMD_CLOSE) return gz_cl_command(c, code, c->xs_cmd, out);
    return np_command_result(out, c->xs_cmd, 404, "unknown_command");
}

static gz_status_t xs_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    gz_status_t st;
    gz_bytes_t v;
    uint16_t code = 0;
#ifdef GZ_TEST_KINDS
    /* The host's design-2 recovery (recslot.c): its notice, its timer, a member's new connection, the chain (beside
     * the other engines, each taking its own outpoints), and the plan before funding. */
    if (ev->kind == GZ_EVENT_MESSAGE_RECEIVED && ev->u.message.kind == GZ_XF_NOTICE_KIND) return gz_rec_message(c, ev, out);
    if (ev->kind == GZ_EVENT_TIMER_FIRED && ev->u.timer.timer_id == GZ_REC_TIMER) return gz_rec_timer(c, out);
    if (ev->kind == GZ_EVENT_PEER_CONNECTED || ev->kind == GZ_EVENT_PEER_DISCONNECTED) return gz_rec_peer(c, ev, out);
    if (ev->kind == GZ_EVENT_CHAIN && (st = gz_rec_chain(c, ev, out)) != GZ_OK) return st;
#endif
    /* The cooperative close's messages and timer (closeslot.c) */
    if (ev->kind == GZ_EVENT_MESSAGE_RECEIVED) return gz_cl_message(c, ev, out);
    if (ev->kind == GZ_EVENT_TIMER_FIRED) return gz_cl_timer(c, out);
    if (ev->kind == GZ_EVENT_CHAIN) {
        /* The close first: its burial ends the factory's exit engine with ended_how 6 before that engine could
         * judge the spend; a spend of the funding output by a held close is the close's alone. */
        if ((st = gz_cl_chain(c, ev, out)) != GZ_OK) return st;
        if (gz_cl_spend_is_close(c, ev)) return GZ_OK;                                  /* RULE-NODE:CLOSE_SPEND_NOT_EXIT */
        if (gz_xs_host_on(c)) return xs_host_chain(c, ev, out);   /* the host's engines (P5) */
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP && (st = xs_retry(c, out)) != GZ_OK) return st;
        if ((st = xs_att_told(c, &ev->u.chain, out)) != GZ_OK) return st;
        if (ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED && (st = xs_att_orphans(c, out)) != GZ_OK) return st;
        for (size_t i = 0; i < GZ_NODE_EXIT_PLANS; i++) {
            int wait = 0;
            if (!c->xs_used[i]) {
                /* its place given back: nothing waits there any more */
                if (ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED && i < c->xs_cap &&
                    (st = xs_waits(c, i, 0, NULL, 0, out)) != GZ_OK)
                    return st;
                c->xs_wait[i].no_plan = 0;
                continue;
            }
            if (ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED &&
                (st = xs_att_at_end(c, i, ev->u.chain.height, out, &wait)) != GZ_OK)
                return st;
            if (wait) continue;
            xs_tell_owed(c, xs_at(c, i));                                               /* RULE-NODE:OWED_BEFORE_ACTING */
            if ((st = gz_xe_handle(xs_at(c, i), ev, out)) != GZ_OK) return st;
        }
        /* CN-18: after the engines took the tip, so a begin is judged from it */
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP || ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED)
            return xs_gate_failed_leave(c, out);
        return GZ_OK;
    }
    if (ev->kind != GZ_EVENT_USER_COMMAND) return GZ_OK;   /* confirmations: nothing to do */
    if (gz_rec_find(ev->u.user.bytes, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
#ifdef GZ_TEST_KINDS
    if (code == GZ_TE_CMD_REC_ARM) return gz_rec_command(c, ev->u.user.bytes, out);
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
    if (code == GZ_CMD_EXIT_RECOVER) return xs_recover(c, ev->u.user.bytes, out);
    if (code == GZ_CMD_CLOSE_APPROVE || code == GZ_CMD_CLOSE) return gz_cl_command(c, code, ev->u.user.bytes, out);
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
    /* Member exits only: a host's recovery has no factory object of kind 4 (its reads are the program's,
     * gz_node_exit_engine). */
    if (!gz_xs_on(c) || c->cfg.host) return GZ_OK;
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
        if (c->xs_used[i] && x->have_plan && x->ended && (st = gz_vs_over(c, x->scope, &x->plan.funding, out)) != GZ_OK)
            return st;                                                                  /* RULE-NODE:VS_ENDED_TOLD */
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
    /* The larger role's worst step: GZ_NODE_MAX_EXITS member exits (a start, a plan's save with the started
     * record and its watches, a step's package, a result), or every host slot's engine (internal.h). */
    static const gz_engine_ops_t ops = {
        GZ_AREA_EXIT, xs_load_op, xs_resume, xs_handle,
        XS_ENGINE_STEP_ACTIONS, XS_ENGINE_STEP_BYTES, 0
    };
    return &ops;
}

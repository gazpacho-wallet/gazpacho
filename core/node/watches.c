/* The watch registry (composite-node.md section 7.2).
 *
 * For each (WATCH_TX, txid) or (WATCH_OUTPOINT, outpoint): the engines that
 * asked and the largest depth asked. Every request issues the action, at the
 * largest depth asked so far (never lower: setting a watch again replaces its
 * depth, action.h). A repeat is a real re-ask (review of #104, N1 and L-4): the
 * chain view answers it again, with its WATCH_SYNCED, so an engine that sets
 * a watch again, or asks for one another engine holds, gets an answer of its
 * own. Reports go to every engine in the set, and each ignores what it no
 * longer needs (an engine that did not ask again sees one more SYNCED, which
 * every engine accepts). Memory only: every engine sets its watches
 * again at start (node.h rule 4).
 *
 * BUDGETS. An engine cannot see how full the registry is, so it is never
 * full: each engine has a budget of distinct watches (internal.h), their sum
 * fits the registry, and an engine keeps its own cap below its budget and
 * answers a request past it with a refusal. One that asks for more anyway
 * broke that cap (GZ_ERR_BUG, as for timers). There is no "unwatch" action
 * (action.h), but the registry forgets: when a slot closes, its engine's bit
 * leaves every entry, and an entry nobody asks for any more is free. The
 * program goes on reporting it; the report then reaches nobody. */
#include "internal.h"
#include <string.h>

static void set_depth(gz_action_t *a, uint32_t depth)
{
    if (a->kind == GZ_ACTION_WATCH_TX) a->u.watch_tx.depth = depth;
    else a->u.watch_outpoint.depth = depth;
}

/* A new generation on the request, noted as the engine's latest (L9). */
static void stamp(gz_node_t *c, gz_action_t *a, watch_t *w, int eng)
{
    /* A wrap past 2^32 - 1 (not reachable in one incarnation's life: the
     * counter is memory only and starts again at each start) fails safe:
     * after it, a newer request has a smaller number, so an answer to it is
     * withheld from engines that asked before the wrap until they ask again;
     * nothing is given to an engine that did not ask for it. */
    if (++c->watch_gen == 0) c->watch_gen = 1;   /* 0 means "not given" */
    if (a->kind == GZ_ACTION_WATCH_TX) a->u.watch_tx.gen = c->watch_gen;
    else a->u.watch_outpoint.gen = c->watch_gen;
    w->need[eng] = c->watch_gen;
}

static void key_of_action(const gz_action_t *a, int *is_tx, uint8_t key[36], uint32_t *depth)
{
    memset(key, 0, 36);
    if (a->kind == GZ_ACTION_WATCH_TX) {
        *is_tx = 1;
        memcpy(key, a->u.watch_tx.txid, 32);
        *depth = a->u.watch_tx.depth;
    } else {
        *is_tx = 0;
        memcpy(key, a->u.watch_outpoint.outpoint.txid, 32);
        gz_put_u32(key + 32, a->u.watch_outpoint.outpoint.vout);
        *depth = a->u.watch_outpoint.depth;
    }
}

static int find(const gz_node_t *c, int is_tx, const uint8_t key[36])
{
    for (int i = 0; i < MAX_WATCHES; i++)
        if (c->watches[i].used && c->watches[i].is_tx == is_tx && memcmp(c->watches[i].key, key, 36) == 0)
            return i;
    return -1;
}

static size_t budget(const gz_node_t *c, int eng)
{
    if (eng == ENG_TEST0 || eng == ENG_TEST1) return TE_MAX_WATCHES;
    if (eng == ENG_FUNDING) return GZ_FUND_MAX_WATCHES;
    /* The channel part: a member's penalties and funding outputs; a host's watches nothing (0: one asked for is
     * refused, GZ_ERR_BUG), so a host's registry share is its exit engines' alone (node.h, GZ_NODE_ROLE_WATCHES).
     * In a test build a host watches the output of each solo-tree channel (chanpart.c, host_watches). No factory of
     * that form is funded without the host's recovery plan (SOLO-SWITCHES.md row 14), which counts that very outpoint
     * among its own: the two share one entry, so the sum of the shares stands. */
#ifdef GZ_TEST_KINDS
    if (eng == ENG_CHAN && c->cfg.host) return GZ_NODE_MAX_CHANNELS;
#endif
    if (eng == ENG_CHAN) return c->cfg.host ? 0 : CHP_MAX_WATCHES;
    /* The exit engines: a host's, GZ_NODE_EXIT_HOST_WATCHES a slot (P5); a member's, GZ_NODE_EXIT_WATCHES (P4). */
    if (eng == ENG_EXIT)   /* the exit engines', and the cooperative close's own (closeslot.c) */
        return (gz_xs_host_on(c) ? (size_t)c->n_exit * GZ_NODE_EXIT_HOST_WATCHES : GZ_NODE_EXIT_WATCHES) +
               gz_xs_attempt_watches(c) +   /* a member's completed attempts (docs/notes/d2-open.md 6.5) */
               (gz_cl_on(c) ? GZ_NODE_CLOSE_WATCHES : 0) +
               /* the host's recovery: a slot's share a factory, of the slots it takes (gz_rec_init). A host with
                * exit slots holds no attempt (gz_xs_init), so the two shares never add up in one node. */
               (gz_rec_on(c) && gz_xs_host_on(c) ? (size_t)(GZ_NODE_EXIT_SLOTS - c->n_exit) * GZ_NODE_EXIT_HOST_WATCHES : 0);
    if (eng >= ENG_SLOT0 && eng < ENG_N) return TS_MAX_WATCHES;
    return 0;
}

static size_t held_by(const gz_node_t *c, int eng)
{
    size_t n = 0;
    for (int i = 0; i < MAX_WATCHES; i++)
        if (c->watches[i].used && (c->watches[i].mask & (1u << eng))) n++;
    return n;
}

int gz_watch_note(gz_node_t *c, gz_action_t *a, int eng)
{
    int is_tx, i;
    uint8_t key[36];
    uint32_t depth;
    key_of_action(a, &is_tx, key, &depth);
    i = find(c, is_tx, key);
    /* One more watch for this engine: within its budget. */
    if ((i < 0 || !(c->watches[i].mask & (1u << eng))) && held_by(c, eng) >= budget(c, eng)) return -1;
    if (i >= 0) {
        c->watches[i].mask |= (uint16_t)(1u << eng);
        if (depth > c->watches[i].depth) c->watches[i].depth = depth;
        set_depth(a, c->watches[i].depth);   /* never lower than another engine asked */
        stamp(c, a, &c->watches[i], eng);
        return 1;
    }
    for (i = 0; i < MAX_WATCHES; i++) {
        if (c->watches[i].used) continue;
        c->watches[i].used = 1;
        c->watches[i].is_tx = is_tx;
        memcpy(c->watches[i].key, key, 36);
        c->watches[i].depth = depth;
        c->watches[i].mask = (uint16_t)(1u << eng);
        memset(c->watches[i].need, 0, sizeof c->watches[i].need);
        stamp(c, a, &c->watches[i], eng);
        return 1;
    }
    return -1;
}

uint16_t gz_watch_mask(const gz_node_t *c, const gz_chain_event_t *ev)
{
    uint8_t key[36];
    int i;
    memset(key, 0, sizeof key);
    if (ev->kind == GZ_CHAIN_TX_CONFIRMED || ev->kind == GZ_CHAIN_TX_UNCONFIRMED) {
        memcpy(key, ev->txid, 32);
        i = find(c, 1, key);
    } else if (ev->kind == GZ_CHAIN_OUTPOINT_SPENT || ev->kind == GZ_CHAIN_OUTPOINT_UNSPENT ||
               ev->kind == GZ_CHAIN_SPEND_ONE_SOURCE) {
        memcpy(key, ev->outpoint.txid, 32);
        gz_put_u32(key + 32, ev->outpoint.vout);
        i = find(c, 0, key);
    } else if (ev->kind == GZ_CHAIN_WATCH_SYNCED || ev->kind == GZ_CHAIN_WATCH_FAILED ||
               ev->kind == GZ_CHAIN_WATCH_PENDING) {
        memcpy(key, ev->is_tx ? ev->txid : ev->outpoint.txid, 32);
        if (!ev->is_tx) gz_put_u32(key + 32, ev->outpoint.vout);
        i = find(c, ev->is_tx ? 1 : 0, key);
        if (i >= 0 && ev->gen) {   /* only to engines whose latest request it answers (L9) */
            uint16_t m = 0;
            for (int e = 0; e < ENG_N; e++)
                if ((c->watches[i].mask & (1u << e)) && c->watches[i].need[e] <= ev->gen) m |= (uint16_t)(1u << e);
            return m;
        }
    } else {
        return 0;
    }
    return i < 0 ? 0 : c->watches[i].mask;
}

int gz_watch_unnote(gz_node_t *c, const gz_action_t *a, int eng)
{
    uint8_t key[36];
    int i;
    memset(key, 0, sizeof key);
    memcpy(key, a->u.unwatch.what.txid, 32);
    if (!a->u.unwatch.is_tx) gz_put_u32(key + 32, a->u.unwatch.what.vout);
    i = find(c, a->u.unwatch.is_tx, key);
    if (i < 0 || !(c->watches[i].mask & (1u << eng))) return 0;
    c->watches[i].mask &= (uint16_t)~(1u << eng);
    if (c->watches[i].mask) return 0;
    c->watches[i].used = 0;
    return 1;
}

/* An engine has ended (its slot closed): nothing is reported to it again,
 * and what only it watched is forgotten. */
void gz_watch_forget(gz_node_t *c, int eng)
{
    for (int i = 0; i < MAX_WATCHES; i++) {
        if (!c->watches[i].used) continue;
        c->watches[i].mask &= (uint16_t)~(1u << eng);
        if (!c->watches[i].mask) c->watches[i].used = 0;
    }
}

/* lwatch_probe.h: program/lwatch.c itself, over stand-ins for the chain adapter. */
#define _POSIX_C_SOURCE 200809L
#include "lwatch_probe.h"
#include "../../program/pchain.h"

#include <string.h>

static probe_act_t ACT;

static int t_broadcast(gzp_chain_t *c, const uint8_t *tx, size_t len, uint64_t *id)
{
    gz_action_t a = { .kind = GZ_ACTION_BROADCAST };
    (void)c; (void)id;
    a.u.broadcast.tx.data = tx; a.u.broadcast.tx.len = len;
    ACT(&a);
    return 0;
}

static int t_package(gzp_chain_t *c, const uint8_t *txs, size_t len, size_t parent_len)
{
    gz_action_t a = { .kind = GZ_ACTION_BROADCAST_PACKAGE };
    (void)c;
    a.u.broadcast_package.txs.data = txs; a.u.broadcast_package.txs.len = len;
    a.u.broadcast_package.parent_len = parent_len;
    ACT(&a);
    return 0;
}

static int t_watch_outpoint(gzp_chain_t *c, const uint8_t txid[32], uint32_t vout, uint32_t depth, uint32_t gen)
{
    gz_action_t a = { .kind = GZ_ACTION_WATCH_OUTPOINT };
    (void)c;
    memcpy(a.u.watch_outpoint.outpoint.txid, txid, 32);
    a.u.watch_outpoint.outpoint.vout = vout; a.u.watch_outpoint.depth = depth; a.u.watch_outpoint.gen = gen;
    ACT(&a);
    return 0;
}

static int t_watch_tx(gzp_chain_t *c, const uint8_t txid[32], uint32_t depth, uint32_t gen)
{
    gz_action_t a = { .kind = GZ_ACTION_WATCH_TX };
    (void)c;
    memcpy(a.u.watch_tx.txid, txid, 32);
    a.u.watch_tx.depth = depth; a.u.watch_tx.gen = gen;
    ACT(&a);
    return 0;
}

static int t_unwatch(gzp_chain_t *c, int is_tx, const uint8_t txid[32], uint32_t vout)
{
    gz_action_t a = { .kind = GZ_ACTION_UNWATCH };
    (void)c;
    a.u.unwatch.is_tx = is_tx != 0;
    memcpy(a.u.unwatch.what.txid, txid, 32);
    a.u.unwatch.what.vout = vout;
    ACT(&a);
    return 0;
}

#define gzp_chain_broadcast t_broadcast
#define gzp_chain_broadcast_package t_package
#define gzp_chain_watch_outpoint t_watch_outpoint
#define gzp_chain_watch_tx t_watch_tx
#define gzp_chain_unwatch t_unwatch
/* lwatch.c itself (its mutants are applied to that file). */
#include "../../program/lwatch.c"

int probe_start(gzp_lwatch_t *w, gzp_pfile_t *pf, probe_act_t act)
{
    static gzp_chain_t chain;
    chain.active = 1;
    ACT = act;
    return gzp_lwatch_start(w, pf, &chain, 0);
}

void probe_event(gzp_lwatch_t *w, const gz_event_t *ev) { on_event(w, ev); }

void probe_hand(gzp_lwatch_t *w, uint32_t k, const uint8_t *txs, size_t len, size_t parent_len)
{
    gz_action_t a = { .kind = GZ_ACTION_BROADCAST_PACKAGE };
    a.u.broadcast_package.txs.data = txs; a.u.broadcast_package.txs.len = len;
    a.u.broadcast_package.parent_len = parent_len;
    XW = w;
    XNOW = k < N_XS ? XS[k] : NULL;
    x_exec(NULL, &a);
    a.kind = GZ_ACTION_BROADCAST;
    a.u.broadcast.tx.data = txs; a.u.broadcast.tx.len = parent_len;
    x_exec(NULL, &a);
    XNOW = NULL;
}

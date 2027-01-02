/* The funding engine. See gazpacho/funding.h and docs/notes/composite-node.md
 * sections 9, 12.1, 14 and the P4.5 notes in docs/notes/funding.md. */
#include "gazpacho/funding.h"
#include <string.h>

int gz_fund_tx_all_witness(const uint8_t *tx, size_t len);   /* txsize.c */

#define CLEAR(p) memset((p), 0, sizeof *(p))

static size_t cstrlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

/* Record fields (journal.md 9, Funding area; every type even). */
enum {
    P_SCOPE = 2, P_CHECK = 4, P_ATTEMPT = 6, P_MODE = 8, P_FEERATE = 10, P_TX = 12, P_PREV = 14, P_VOUT = 16,
    P_TIP = 18, P_RELEASED = 20
};
enum { S1_SCOPE = 2, S1_TXID = 4, S1_TX = 6 };
enum {
    T_SCOPE = 2, T_TXID = 4, T_STATE = 6, T_HEIGHT = 8, T_DEADLINE = 10,
    T_FTX = 12, T_VOUT = 14, T_AMOUNT = 16, T_SCRIPT = 18, T_ACK_TIP = 20, T_END = 22, T_DEPTH = 24,
    T_WHOLE = 26, T_EXIT = 28, T_DBLOCKS = 30, T_SB = 32, T_SB_FEE = 34, T_SB_ESC = 36, T_SB_INDEX = 38,
    T_TREE = 40, T_WHY = 42, T_PROFILE = 44
};

void gz_fund_config_default(gz_fund_config_t *cfg, int host)
{
    if (!cfg) return;
    CLEAR(cfg);
    cfg->host = host ? 1 : 0;
    cfg->mode = GZ_HOST_FUNDING_AUTO;
    cfg->feerate = 100;
    cfg->incremental = 100;
    cfg->incremental_high = 1000;
    cfg->burial = 3;
    cfg->funding_deadline_blocks = 36;
    cfg->tick_ms = 0;
}

gz_status_t gz_fund_init(gz_fund_t *f, const gz_fund_config_t *cfg, const gz_ports_t *ports)
{
    if (!f || !cfg || !ports || !cfg->hooks.report) return GZ_ERR_ARGUMENT;
    if (cfg->host && (!cfg->wallet.plan || !cfg->wallet.sign_plan || !cfg->wallet.adopt || !cfg->wallet.release ||
                      !cfg->wallet.spend_back))
        return GZ_ERR_ARGUMENT;
    if (cfg->burial == 0 || cfg->burial > 1000 || cfg->funding_deadline_blocks > 100000 || cfg->feerate == 0 ||
        cfg->feerate > 100000000u || cfg->incremental > cfg->incremental_high || cfg->incremental_high > 100000000u ||
        (cfg->mode != GZ_HOST_FUNDING_AUTO && cfg->mode != GZ_HOST_FUNDING_CONFIRM))
        return GZ_ERR_ARGUMENT;
    memset(f, 0, sizeof *f);
    f->cfg = *cfg;
    f->ports = *ports;
    return GZ_OK;
}

/* ---- small helpers ------------------------------------------------------ */

static int is_terminal(int st)
{
    return st == GZ_FUND_ST_LIVE || st == GZ_FUND_ST_DEAD || st == GZ_FUND_ST_FAILED || st == GZ_FUND_ST_LIVE_LATE ||
           st == GZ_FUND_ST_DROPPED || st == GZ_FUND_ST_NOT_LIVE;
}

static gz_fund_factory_t *find_txid(gz_fund_t *f, const uint8_t scope[32], const uint8_t txid[32])
{
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (f->fac[i].used && memcmp(f->fac[i].scope, scope, 32) == 0 && memcmp(f->fac[i].funding.txid, txid, 32) == 0)
            return &f->fac[i];
    return NULL;
}

/* The newest factory of a scope. */
static gz_fund_factory_t *find_scope(gz_fund_t *f, const uint8_t scope[32])
{
    gz_fund_factory_t *best = NULL;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (f->fac[i].used && memcmp(f->fac[i].scope, scope, 32) == 0 && (!best || f->fac[i].seq > best->seq))
            best = &f->fac[i];
    return best;
}

static gz_fund_factory_t *alloc(gz_fund_t *f)
{
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (!f->fac[i].used) {
            gz_fund_factory_t *x = &f->fac[i];
            memset(x, 0, sizeof *x);
            x->used = 1;
            x->seq = ++f->seq;
            return x;
        }
    return NULL;
}

/* A lobby one of whose ends went out never looks unsent again: a later end of it says so too, so that the list, which
 * lets its oldest go, cannot lose the word while it still holds an end of that lobby. */
static void remember_end(gz_fund_t *f, const uint8_t scope[32], int state, int sent, uint32_t height)
{
    gz_fund_ended_t *e = &f->ended[f->ended_next];
    for (size_t i = 0; i < f->n_ended; i++)
        if (f->ended[i].sent && memcmp(f->ended[i].scope, scope, 32) == 0) sent = 1;   /* RULE:END_SENT_STAYS */
    memcpy(e->scope, scope, 32);
    e->state = (uint8_t)state;
    e->sent = (uint8_t)sent;
    e->height = height;
    f->ended_next = (f->ended_next + 1) % GZ_FUND_MAX_ENDED;
    if (f->n_ended < GZ_FUND_MAX_ENDED) f->n_ended++;
}

/* A "dropped" status, saved or read back (re-reviews of #137, round 6, ruling 49): counted once a lobby (a lobby's
 * factories are dropped together, one after the other), and its lobby put in the drops cache as the newest. A full
 * cache lets go of its oldest entry the node no longer needs, else of its oldest (counted): never a drop refused. */
static void note_drop(gz_fund_t *f, const uint8_t scope[32])
{
    size_t k, pick = GZ_FUND_MAX_DROPS;
    if (f->drop_count == 0 || memcmp(f->drop_last, scope, 32) != 0) f->drop_count++;      /* RULE:DROP_COUNTED */
    memcpy(f->drop_last, scope, 32);
    for (k = 0; k < f->n_drops; k++)
        if (memcmp(f->drops[k].scope, scope, 32) == 0) {
            f->drops[k].seq = ++f->drop_seq;
            return;
        }
    if (f->n_drops < GZ_FUND_MAX_DROPS) {
        k = f->n_drops++;
    } else {
        for (k = 0; k < GZ_FUND_MAX_DROPS; k++)
            if ((!f->drop_needed || !f->drop_needed(f->drop_needed_ctx, f->drops[k].scope)) &&   /* RULE:DROP_CACHE_UNNEEDED_FIRST */
                (pick == GZ_FUND_MAX_DROPS || f->drops[k].seq < f->drops[pick].seq))
                pick = k;
        if (pick == GZ_FUND_MAX_DROPS) {   /* every one still needed: the oldest, counted */
            pick = 0;
            for (k = 1; k < GZ_FUND_MAX_DROPS; k++)
                if (f->drops[k].seq < f->drops[pick].seq) pick = k;
            f->drops_lost++;                                                              /* RULE:DROP_CACHE_LOST_COUNTED */
        }
        k = pick;
    }
    memcpy(f->drops[k].scope, scope, 32);
    f->drops[k].seq = ++f->drop_seq;
}

static size_t n_watch(const gz_fund_t *f, const gz_fund_factory_t *x)
{
    size_t n = x->n_in < GZ_FUND_WATCH_INPUTS ? x->n_in : GZ_FUND_WATCH_INPUTS;
    return f->cfg.host ? 2 : 1 + n;
}

static void outpoint_of(const uint8_t op36[36], gz_outpoint_t *o)
{
    memcpy(o->txid, op36, 32);
    o->vout = (uint32_t)op36[32] | (uint32_t)op36[33] << 8 | (uint32_t)op36[34] << 16 | (uint32_t)op36[35] << 24;
}

/* Is outpoint `key` watched by a followed exposure other than `skip`? */
static int exposed_holds(const gz_fund_t *f, const gz_fund_exposed_t *skip, const uint8_t key[36])
{
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) {
        const gz_fund_exposed_t *y = &f->exposed[i];
        if (!y->used || y == skip || !y->watching) continue;
        for (size_t k = 0; k < y->n_in; k++)
            if (memcmp(y->ins[k], key, 36) == 0) return 1;
    }
    return 0;
}

static int guard_holds(const gz_fund_t *f, const gz_fund_guard_t *skip, int is_tx, const uint8_t key[36]);
static gz_status_t load_guard(gz_fund_t *f, gz_bytes_t s);
static gz_status_t guard_watch(gz_fund_t *f, gz_fund_guard_t *g, gz_action_list_t *out);

/* Is this watch also held by another factory that watches now, an exposure, or the live-funding guard? */
static int held_elsewhere(const gz_fund_t *f, const gz_fund_factory_t *x, int is_tx, const uint8_t key[36])
{
    if (guard_holds(f, NULL, is_tx, key)) return 1;   /* RULE:GUARD_KEEPS_WATCH */
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *y = &f->fac[i];
        if (!y->used || y == x || !y->watching) continue;
        if (is_tx && memcmp(y->funding.txid, key, 32) == 0) return 1;
        if (!is_tx)
            for (size_t k = 0; k < n_watch(f, y) - 1; k++)
                if (memcmp(y->ins[k], key, 36) == 0) return 1;
    }
    return !is_tx && exposed_holds(f, NULL, key);   /* a followed exposure's input (C4(d)) */
}

static uint32_t depth_of(const gz_fund_t *f, const gz_fund_factory_t *x)
{
    /* The host's burial depth; a member's own B (its conditions, C11), never below the engine's, so
     * that a watch its exposures share is asked at one depth (follow-up to #128). */
    uint32_t b = x->exit.B ? x->exit.B : f->cfg.burial;
    return f->cfg.host ? f->cfg.burial : b > f->cfg.burial ? b : f->cfg.burial;   /* RULE:MEMBER_DEPTH */
}

static gz_status_t add(gz_action_list_t *out, const gz_action_t *a)
{
    return gz_action_list_add(out, a);
}

static gz_status_t set_watches(gz_fund_t *f, gz_fund_factory_t *x, gz_action_list_t *out)
{
    gz_action_t a;
    gz_status_t st;
    size_t n = n_watch(f, x);
    if (x->watching) return GZ_OK;
    /* Count only what no other factory already holds (the registry keeps one
     * per key). By the limits this always fits: 16 factories, 3 each. */
    size_t extra = 0;
    uint8_t key[36];
    memset(key, 0, 36);
    memcpy(key, x->funding.txid, 32);
    if (!held_elsewhere(f, x, 1, key)) extra++;
    for (size_t k = 0; k < n - 1; k++)
        if (!held_elsewhere(f, x, 0, x->ins[k])) extra++;
    if (f->n_watches + extra > GZ_FUND_MAX_WATCHES) return GZ_ERR_BUG;
    CLEAR(&a);
    a.kind = GZ_ACTION_WATCH_TX;
    memcpy(a.u.watch_tx.txid, x->funding.txid, 32);
    a.u.watch_tx.depth = depth_of(f, x);
    if ((st = add(out, &a)) != GZ_OK) return st;
    for (size_t k = 0; k < n - 1; k++) {
        CLEAR(&a);
        a.kind = GZ_ACTION_WATCH_OUTPOINT;
        outpoint_of(x->ins[k], &a.u.watch_outpoint.outpoint);
        a.u.watch_outpoint.depth = depth_of(f, x);
        if ((st = add(out, &a)) != GZ_OK) return st;
    }
    f->n_watches += extra;
    x->watching = 1;
    return GZ_OK;
}

/* The engine no longer needs a watch: an UNWATCH into the list of the call
 * under way (the composite drops it if another engine still asks). */
static void unwatch_out(gz_fund_t *f, int is_tx, const gz_outpoint_t *o)
{
    gz_action_t a;
    gz_status_t st;
    CLEAR(&a);
    a.kind = GZ_ACTION_UNWATCH;
    a.u.unwatch.is_tx = is_tx;
    a.u.unwatch.what = *o;
    if (!f->cur_out) {
        f->cur_st = GZ_ERR_ARGUMENT;   /* only a call with a list watches */
        return;
    }
    if ((st = add(f->cur_out, &a)) != GZ_OK && f->cur_st == GZ_OK) f->cur_st = st;
}

static void drop_watches(gz_fund_t *f, gz_fund_factory_t *x)
{
    uint8_t key[36];
    gz_outpoint_t o;
    if (!x->watching) return;
    x->watching = 0;
    memset(key, 0, 36);
    memcpy(key, x->funding.txid, 32);
    if (!held_elsewhere(f, x, 1, key)) {
        memcpy(o.txid, x->funding.txid, 32);
        o.vout = 0;
        unwatch_out(f, 1, &o);
        f->n_watches--;
    }
    for (size_t k = 0; k < n_watch(f, x) - 1; k++)
        if (!held_elsewhere(f, x, 0, x->ins[k])) {
            outpoint_of(x->ins[k], &o);
            unwatch_out(f, 0, &o);
            f->n_watches--;
        }
}

/* A factory ends: remembered for the slot end conditions, then freed. */
static void finish(gz_fund_t *f, gz_fund_factory_t *x, int state)
{
    int sent;
    /* the factory has ended: the wallet frees its plan and coins (M-1, review
     * B of PR 101); a plan it does not hold (released before) is ignored */
    if (f->cfg.host && x->tx_len && f->cfg.wallet.forget) {
        uint8_t spent[GZ_FUND_MAX_INPUTS];
        size_t n = x->n_in < GZ_FUND_MAX_INPUTS ? x->n_in : GZ_FUND_MAX_INPUTS;
        /* which of its inputs are spent on chain (F-1, review B of PR 101,
         * round 2): a live funding's, all; a dead one's, those spent
         * elsewhere (an input past the watched ones counts as spent: its coin
         * is left out until the next start's scan, never offered spent);
         * a failed plan's, none */
        for (size_t k = 0; k < n; k++)
            spent[k] = state == GZ_FUND_ST_LIVE || state == GZ_FUND_ST_LIVE_LATE ? 1
                       : state == GZ_FUND_ST_DEAD ? (uint8_t)(k >= GZ_FUND_WATCH_INPUTS || x->spender_known[k])
                                                  : 0;
        f->cfg.wallet.forget(f->cfg.wallet.ctx, x->tx, x->tx_len, spent, n);
    }
    drop_watches(f, x);
    /* A host's Failed one may be signed in memory (gz_fund_host_h1); those bytes were neither saved nor sent. One that
     * was buried went out, also when no signature of it is held here: its keys signed it elsewhere. */
    sent = !f->cfg.host || state == GZ_FUND_ST_LIVE || state == GZ_FUND_ST_LIVE_LATE ||   /* RULE:END_SENT_LIVE */
           (state != GZ_FUND_ST_FAILED && x->signed_len != 0);                            /* RULE:END_SENT */
    remember_end(f, x->scope, state, sent, f->tip);
    memset(x, 0, sizeof *x);
}

/* ---- exposures followed for C4(d) without an ack (#123's S9) ------------- */

/* Is outpoint `key` watched by anything else: a watching factory or another exposure? */
static int exposed_key_elsewhere(const gz_fund_t *f, const gz_fund_exposed_t *x, const uint8_t key[36])
{
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *y = &f->fac[i];
        if (!y->used || !y->watching) continue;
        for (size_t k = 0; k < n_watch(f, y) - 1; k++)
            if (memcmp(y->ins[k], key, 36) == 0) return 1;
    }
    if (guard_holds(f, NULL, 0, key)) return 1;
    return exposed_holds(f, x, key);
}

/* An exposure no longer followed: its watches go (those nothing else holds). */
static void exposed_drop(gz_fund_t *f, gz_fund_exposed_t *x)
{
    gz_outpoint_t o;
    if (x->watching) {
        x->watching = 0;
        for (size_t k = 0; k < x->n_in; k++) {
            int dup = 0;
            for (size_t j = 0; j < k; j++) dup |= memcmp(x->ins[j], x->ins[k], 36) == 0;
            if (!dup && !exposed_key_elsewhere(f, x, x->ins[k])) {
                outpoint_of(x->ins[k], &o);
                unwatch_out(f, 0, &o);
                f->n_watches--;
            }
        }
    }
    memset(x, 0, sizeof *x);
}

/* The exposure of this funding outpoint, or NULL. */
static gz_fund_exposed_t *exposed_of(gz_fund_t *f, const gz_outpoint_t *o)
{
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++)
        if (f->exposed[i].used && memcmp(f->exposed[i].funding.txid, o->txid, 32) == 0 &&
            f->exposed[i].funding.vout == o->vout)
            return &f->exposed[i];
    return NULL;
}

/* Settled exposures (review of #128, M1): a ring of the newest GZ_FUND_MAX_SETTLED. */
static int exposed_settled(const gz_fund_t *f, const gz_outpoint_t *o)
{
    for (size_t i = 0; i < f->n_settled; i++)
        if (memcmp(f->settled[i].txid, o->txid, 32) == 0 && f->settled[i].vout == o->vout) return 1;
    return 0;
}

static void exposed_settle(gz_fund_t *f, const gz_outpoint_t *o)
{
    if (exposed_settled(f, o)) return;
    f->settled[f->settled_next] = *o;
    f->settled_next = (f->settled_next + 1) % GZ_FUND_MAX_SETTLED;
    if (f->n_settled < GZ_FUND_MAX_SETTLED) f->n_settled++;
}

/* What the engine already knows of input `key` (an acked factory's report, or another exposure's):
 * a repeated WATCH asks the chain view nothing, so a new holder hears of it only from here. */
static int exposed_seed(const gz_fund_t *f, gz_fund_exposed_t *x, size_t k)
{
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *y = &f->fac[i];
        if (!y->used) continue;
        for (size_t j = 0; j < GZ_FUND_WATCH_INPUTS && j < y->n_in; j++)
            if (y->spender_known[j] && memcmp(y->ins[j], x->ins[k], 36) == 0) {
                memcpy(x->spender[k], y->spender[j], 32);
                x->spender_conf[k] = y->spender_conf[j];
                return 1;
            }
    }
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) {
        const gz_fund_exposed_t *y = &f->exposed[i];
        if (!y->used || y == x) continue;
        for (size_t j = 0; j < y->n_in; j++)
            if (y->spender_known[j] && memcmp(y->ins[j], x->ins[k], 36) == 0) {
                memcpy(x->spender[k], y->spender[j], 32);
                x->spender_conf[k] = y->spender_conf[j];
                return 1;
            }
    }
    return 0;
}

static gz_status_t arm_tick(gz_fund_t *f, gz_action_list_t *out, uint64_t delay);

static gz_status_t gz_fund_member_exposed_in(gz_fund_t *f, const gz_fund_exposed_in_t *in, gz_action_list_t *out,
                                             int *added)
{
    gz_fund_exposed_t *x = NULL;
    gz_action_t a;
    gz_status_t st;
    size_t extra = 0;
    if (added) *added = 0;
    if (!in || !out || f->cfg.host || !in->ins || in->n_in == 0) return GZ_ERR_ARGUMENT;
    /* followed already: as an exposure, or by an acked factory of this funding (C11 and C4(d)) */
    if (exposed_of(f, &in->funding)) return GZ_OK;
    if (exposed_settled(f, &in->funding)) return GZ_OK;   /* settled by a buried spend: never again (M1) */
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (f->fac[i].used && memcmp(f->fac[i].funding.txid, in->funding.txid, 32) == 0 &&
            f->fac[i].funding.vout == in->funding.vout)
            return GZ_OK;
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED && !x; i++)
        if (!f->exposed[i].used) x = &f->exposed[i];
    if (!x) {   /* full: not followed now; the node gives it again when there is room (fd_exposed_waiting), and an
                 * acked round not followed by a watched factory has already been brought to the person's
                 * attention (fundslot.c) */
        f->exposed_full++;
        return GZ_OK;
    }
    memset(x, 0, sizeof *x);
    memcpy(x->scope, in->scope, 32);
    x->funding = in->funding;
    x->depth = in->depth > f->cfg.burial ? in->depth : f->cfg.burial;   /* the member's B, as its acked factory */
    x->n_in = in->n_in < GZ_FUND_WATCH_INPUTS ? in->n_in : GZ_FUND_WATCH_INPUTS;
    for (size_t k = 0; k < x->n_in; k++) memcpy(x->ins[k], in->ins[k], 36);
    for (size_t k = 0; k < x->n_in; k++) {
        int dup = 0;
        for (size_t j = 0; j < k; j++) dup |= memcmp(x->ins[j], x->ins[k], 36) == 0;
        if (!dup && !exposed_key_elsewhere(f, x, x->ins[k])) extra++;
    }
    if (f->n_watches + extra > GZ_FUND_MAX_WATCHES) {   /* by the limits this always fits */
        memset(x, 0, sizeof *x);
        return GZ_ERR_BUG;
    }
    for (size_t k = 0; k < x->n_in; k++) {
        CLEAR(&a);
        a.kind = GZ_ACTION_WATCH_OUTPOINT;
        outpoint_of(x->ins[k], &a.u.watch_outpoint.outpoint);
        a.u.watch_outpoint.depth = x->depth;
        if ((st = add(out, &a)) != GZ_OK) {
            memset(x, 0, sizeof *x);
            return st;
        }
    }
    for (size_t k = 0; k < x->n_in; k++)
        if (exposed_seed(f, x, k)) {
            x->spender_known[k] = 1;
            x->due = 1;
        }
    x->used = 1;
    x->watching = 1;
    f->n_watches += extra;
    if (added) *added = 1;
    return x->due && !f->tick_armed ? arm_tick(f, out, f->cfg.tick_ms) : GZ_OK;
}

/* A followed exposure's step: an input spent by another transaction, buried, makes it Dead
 * (C4(d)); spent by its own funding, buried, it can never be Dead. Either way it goes. */
static gz_status_t step_exposed(gz_fund_t *f, gz_fund_exposed_t *x, gz_action_list_t *out, int *did)
{
    gz_fund_report_t r;   /* function scope, not per block: no ASan use-after-scope calls (isolation) */
    *did = 0;
    for (size_t k = 0; k < x->n_in; k++) {
        if (!x->spender_known[k] || x->spender_conf[k] < x->depth) continue;
        *did = 1;
        if (memcmp(x->spender[k], x->funding.txid, 32) != 0) {
            gz_status_t st;
            CLEAR(&r);
            r.kind = GZ_FUND_R_DEAD;
            r.host = 0;
            memcpy(r.scope, x->scope, 32);
            r.funding = x->funding;
            r.cancel_reason = GZ_FUND_CANCEL_FUNDING;
            r.height = f->tip;
            if ((st = f->cfg.hooks.report(f->cfg.hooks.ctx, &r, out)) != GZ_OK) return st;
        }
        exposed_settle(f, &x->funding);   /* whatever the report resolved: not given again (M1) */
        exposed_drop(f, x);
        return GZ_OK;
    }
    return GZ_OK;
}

static gz_status_t arm_tick(gz_fund_t *f, gz_action_list_t *out, uint64_t delay)
{
    gz_action_t a;
    CLEAR(&a);
    a.kind = GZ_ACTION_SET_TIMER;
    a.u.set_timer.timer_id = GZ_FUND_TIMER_TICK;
    a.u.set_timer.delay_ms = delay;
    f->tick_armed = 1;
    return add(out, &a);
}

static void hex8(const uint8_t *p, char *s)
{
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) {
        s[2 * i] = h[p[i] >> 4];
        s[2 * i + 1] = h[p[i] & 15];
    }
}

/* A log notice: "<what> scope=<16 hex>". */
static gz_status_t log_note(gz_fund_t *f, gz_action_list_t *out, const char *what, const uint8_t scope[32])
{
    char text[96];
    size_t n = 0, at = 0;
    uint8_t *buf = f->scratch;
    gz_action_t a;
    gz_status_t st;
    while (what[n] && n < 60) n++;
    memcpy(text, what, n);
    memcpy(text + n, " scope=", 7);
    hex8(scope, text + n + 7);
    if ((st = gz_rec_put(buf, 128, &at, 0, (const uint8_t *)text, n + 7 + 16)) != GZ_OK) return st;
    CLEAR(&a);
    a.kind = GZ_ACTION_NOTIFY;
    a.u.notify.code = GZ_NOTIFY_LOG;
    a.u.notify.bytes.data = buf;
    a.u.notify.bytes.len = at;
    return add(out, &a);
}

/* The attention item "confirm funding" (12.1): version 1 shown, 2 gone. */
static gz_status_t attention(gz_fund_t *f, gz_action_list_t *out, const uint8_t scope[32], int gone)
{
    char id[40] = "confirm-funding-";
    uint8_t *buf = f->scratch, ver[8];
    size_t at = 0;
    gz_action_t a;
    gz_status_t st;
    hex8(scope, id + 16);
    if ((st = gz_rec_put(buf, 256, &at, GZ_VIEW_REC_ID, (const uint8_t *)id, 32)) != GZ_OK) return st;
    if (gone && (st = gz_rec_put(buf, 256, &at, GZ_VIEW_REC_GONE, NULL, 0)) != GZ_OK) return st;
    gz_put_u64(ver, gone ? 2 : 1);
    if ((st = gz_rec_put(buf, 256, &at, GZ_VIEW_REC_VERSION, ver, 8)) != GZ_OK) return st;
    if ((st = gz_rec_put(buf, 256, &at, 6, scope, 32)) != GZ_OK) return st;
    CLEAR(&a);
    a.kind = GZ_ACTION_NOTIFY;
    a.u.notify.code = GZ_NOTIFY_VIEW(GZ_VIEW_ATTENTION);
    a.u.notify.bytes.data = buf;
    a.u.notify.bytes.len = at;
    return add(out, &a);
}

static gz_status_t broadcast(gz_action_list_t *out, const uint8_t *tx, size_t len)
{
    gz_action_t a;
    CLEAR(&a);
    a.kind = GZ_ACTION_BROADCAST;
    a.u.broadcast.tx.data = tx;
    a.u.broadcast.tx.len = len;
    return add(out, &a);
}

/* ---- records ------------------------------------------------------------ */

/* 1 if the stream is valid and every even type is in `allowed`. */
static int fields_ok(gz_bytes_t s, const uint8_t *allowed, size_t n_allowed)
{
    size_t at = 0, k;
    uint64_t type, len;
    if (!gz_rec_valid(s)) return 0;
    while (at < s.len) {
        if (!(k = gz_bigsize_get(s.data + at, s.len - at, &type))) return 0;
        at += k;
        if (!(k = gz_bigsize_get(s.data + at, s.len - at, &len))) return 0;
        at += k;
        if (len > s.len - at) return 0;
        at += (size_t)len;
        if (!(type & 1)) {
            size_t i;
            for (i = 0; i < n_allowed; i++)
                if (allowed[i] == type) break;
            if (i == n_allowed) return 0;
        }
    }
    return 1;
}

/* A required field of exactly `len` bytes (len 0: any length up to max). */
static int field(gz_bytes_t s, uint64_t type, size_t len, size_t max, gz_bytes_t *v)
{
    if (gz_rec_find(s, type, v) != 1) return 0;
    if (len) return v->len == len;
    return v->len <= max;
}

static int opt_field(gz_bytes_t s, uint64_t type, size_t len, gz_bytes_t *v, int *present)
{
    int r = gz_rec_find(s, type, v);
    *present = r == 1;
    if (r < 0) return 0;
    return !*present || v->len == len;
}

typedef struct {
    uint8_t *buf;
    size_t cap, at;
    gz_status_t st;
} enc_t;

static void put(enc_t *e, uint64_t type, const void *data, size_t len)
{
    if (e->st == GZ_OK) e->st = gz_rec_put(e->buf, e->cap, &e->at, type, (const uint8_t *)data, len);
}
static void put_u8(enc_t *e, uint64_t type, uint8_t v) { put(e, type, &v, 1); }
static void put_u16(enc_t *e, uint64_t type, uint16_t v) { uint8_t b[2]; gz_put_u16(b, v); put(e, type, b, 2); }
static void put_u32(enc_t *e, uint64_t type, uint32_t v) { uint8_t b[4]; gz_put_u32(b, v); put(e, type, b, 4); }
static void put_u64(enc_t *e, uint64_t type, uint64_t v) { uint8_t b[8]; gz_put_u64(b, v); put(e, type, b, 8); }

static size_t enc_plan(gz_fund_t *f, const gz_fund_factory_t *x, uint8_t *buf, size_t cap, gz_status_t *st)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    uint8_t *p = f->work;
    size_t at = 0;
    for (size_t i = 0; i < x->n_in; i++) {
        gz_put_u64(p + at, x->prev[i].amount);
        p[at + 8] = x->prev[i].script_len;
        memcpy(p + at + 9, x->prev[i].script, x->prev[i].script_len);
        at += 9u + x->prev[i].script_len;
    }
    put(&e, P_SCOPE, x->scope, 32);
    put(&e, P_CHECK, x->check, 32);
    put_u16(&e, P_ATTEMPT, x->attempt);
    put_u8(&e, P_MODE, (uint8_t)x->mode);
    put_u64(&e, P_FEERATE, x->feerate);
    put(&e, P_TX, x->tx, x->tx_len);
    put(&e, P_PREV, p, at);
    put_u32(&e, P_VOUT, x->funding.vout);
    if (x->plan_tip_known) put_u32(&e, P_TIP, x->plan_tip);
    if (x->released) put_u8(&e, P_RELEASED, 1);
    *st = e.st;
    return e.at;
}

static size_t enc_status(const gz_fund_factory_t *x, int state, uint32_t height, int first, uint8_t *buf, size_t cap,
                         gz_status_t *st)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    put(&e, T_SCOPE, x->scope, 32);
    put(&e, T_TXID, x->funding.txid, 32);
    put_u8(&e, T_STATE, (uint8_t)state);
    put_u32(&e, T_HEIGHT, height);
    put_u32(&e, T_DEADLINE, x->deadline);
    if (first) {
        uint8_t ex[16];
        put(&e, T_FTX, x->tx, x->tx_len);
        put_u32(&e, T_VOUT, x->funding.vout);
        put_u64(&e, T_AMOUNT, x->amount);
        put(&e, T_SCRIPT, x->script, 34);
        put_u32(&e, T_ACK_TIP, x->ack_tip);
        put_u32(&e, T_END, x->end_height);
        put_u8(&e, T_DEPTH, x->own_depth);
        put_u8(&e, T_WHOLE, x->whole_tree);
        gz_put_u32(ex, x->exit.A);
        gz_put_u32(ex + 4, x->exit.B);
        gz_put_u32(ex + 8, x->exit.M);
        gz_put_u32(ex + 12, x->exit.M_host);
        put(&e, T_EXIT, ex, 16);
        put_u32(&e, T_DBLOCKS, x->deadline_blocks);
        if (x->has_tree) put(&e, T_TREE, x->tree_digest, 32);
        if (x->profile) put_u8(&e, T_PROFILE, x->profile);
    }
    if (state == GZ_FUND_ST_NOT_LIVE) put_u8(&e, T_WHY, x->nl_why);   /* funded, not live: why (C11) */
    if (x->sb_len && state == GZ_FUND_ST_ABANDONED) {
        put(&e, T_SB, x->sb, x->sb_len);
        put_u64(&e, T_SB_FEE, x->sb_fee);
        put_u8(&e, T_SB_ESC, (uint8_t)x->sb_escalated);
        put_u32(&e, T_SB_INDEX, x->sb_index);
    }
    *st = e.st;
    return e.at;
}

/* SAVE of one or two records from scratch. */
static gz_status_t save(gz_action_list_t *out, const gz_record_t *recs, size_t n)
{
    gz_action_t a;
    CLEAR(&a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = recs;
    a.u.save.n_records = n;
    return add(out, &a);
}

/* The builder pin tree_profile names: the import's commit (core/superscalar/IMPORT.md). */
static const uint8_t BUILDER_PIN[20] = { 0x50, 0xf7, 0xfa, 0x13, 0x8b, 0x43, 0x7a, 0xf9, 0xb7, 0xa1,
                                         0x0a, 0xca, 0xe8, 0xcd, 0x65, 0x98, 0x63, 0x56, 0x81, 0x0f };

static gz_status_t guard_enc(const gz_fund_t *f, const gz_fund_guard_t *g, uint8_t state, uint8_t *buf, size_t cap,
                             gz_record_t *r);

const uint8_t *gz_fund_builder_pin(void) { return BUILDER_PIN; }

/* The status record; at Live with the factory's tree_profile (C4) and its live-funding guard entry (`g`, spec/exit.md
 * C-9): one save, one batch (journal.md 9.1). */
static gz_status_t save_status_g(gz_fund_t *f, gz_fund_factory_t *x, int state, int first, const gz_fund_guard_t *g,
                                 uint8_t gstate, gz_action_list_t *out)
{
    gz_record_t r[3];
    gz_status_t st;
    uint32_t version = 0;
    size_t nr = 1, n = enc_status(x, state, f->tip, first, f->scratch, sizeof f->scratch, &st);
    if (st != GZ_OK) return st;
    r[0].type = GZ_FUND_REC_STATUS;
    r[0].bytes.data = f->scratch;
    r[0].bytes.len = n;
    /* C4: a member's factory going live carries its tree_profile in the same batch (journal.md 9). */
    if (!f->cfg.host && x->profile && (state == GZ_FUND_ST_LIVE || state == GZ_FUND_ST_LIVE_LATE))
        version = f->cfg.hooks.builder_version
                      ? f->cfg.hooks.builder_version(f->cfg.hooks.ctx, x->scope, &x->funding, x->profile)
                      : GZ_FUND_BUILDER_VERSION;                                         /* RULE:BUILDER_VERSION_ASKED */
    if (version) {                                                                       /* RULE:BUILDER_UNKNOWN_NOT_SAVED */
        enc_t e = { f->scratch + n, sizeof f->scratch - n, 0, GZ_OK };
        uint8_t op[36];
        memcpy(op, x->funding.txid, 32);
        gz_put_u32(op + 32, x->funding.vout);
        put(&e, 2, x->scope, 32);
        put(&e, 4, op, 36);
        put_u8(&e, 6, x->profile);
        put(&e, 8, BUILDER_PIN, 20);
        put_u32(&e, 10, version);
        put_u32(&e, 12, f->tip);
        if (e.st != GZ_OK) return e.st;
        r[1].type = GZ_FUND_REC_PROFILE;
        r[1].bytes.data = f->scratch + n;
        r[1].bytes.len = e.at;
        n += e.at;
        nr = 2;
    }
    if (g) {                                                              /* RULE:GUARD_ONE_BATCH */
        if ((st = guard_enc(f, g, gstate, f->scratch + n, sizeof f->scratch - n, &r[nr])) != GZ_OK) return st;
        nr++;
    }
    return save(out, r, nr);
}

static gz_status_t save_status(gz_fund_t *f, gz_fund_factory_t *x, int state, int first, gz_action_list_t *out)
{
    return save_status_g(f, x, state, first, NULL, 0, out);
}

/* ---- the funding transaction ------------------------------------------- */

/* Checks a plan the wallet returned: within the limits, no witness, the
 * output at `vout` pays exactly amount to script, one spent output per input,
 * every one a witness program (H1's last check, early), `must` spent. Fills
 * the outpoints of the first inputs. */
static int plan_ok(gz_fund_factory_t *x, const gz_outpoint_t *must)
{
    gz_tx_info_t info;
    uint64_t amt;
    const uint8_t *scr;
    size_t slen;
    int found = 0, have_must = !must;
    if (x->tx_len > GZ_FUND_MAX_TX || !gz_tx_parse(x->tx, x->tx_len, &info)) return 0;
    if (info.n_in == 0 || info.n_in > GZ_FUND_MAX_INPUTS || info.n_in != x->n_in) return 0;
    for (size_t i = 0; i < info.n_out; i++) {
        if (!gz_tx_output(x->tx, x->tx_len, &info, i, &amt, &scr, &slen)) return 0;
        if (amt == x->amount && slen == 34 && memcmp(scr, x->script, 34) == 0) {
            if (found) return 0; /* the factory's output twice: which one would the tree spend? */
            found = 1;
            x->funding.vout = (uint32_t)i;
            if (i != 0) return 0;   /* output 0, as the signer's adopt checks (review B, M-3) */
        }
    }
    /* The factory's output alone, or with the wallet's change, the host's
     * speed-up handle that H16's child spends (owner decision 17c: a funding
     * with no change is a host's choice); nothing unknown (review A of PR 56,
     * M2). */
    if (!found || info.n_out > 2) return 0;
    /* the change, output 1, is the wallet's P2TR (review of PR 80, L-1) */
    if (info.n_out == 2 && (!gz_tx_output(x->tx, x->tx_len, &info, 1, &amt, &scr, &slen) || slen != 34 ||
                            scr[0] != 0x51 || scr[1] != 0x20))
        return 0;
    for (size_t i = 0; i < info.n_in; i++) {
        const uint8_t *op;
        size_t sl;
        uint32_t seq;
        const gz_fund_prevout_t *p = &x->prev[i];
        if (!gz_tx_input(x->tx, x->tx_len, &info, i, &op, &sl, &seq) || sl != 0) return 0;
        /* key-path P2TR only, OP_1 <32>: what the fee bound counts (review of
         * PR 80, L-1) and what the wallet spends */
        if (p->script_len != 34 || p->script[0] != 0x51 || p->script[1] != 0x20)
            return 0;
        if (p->amount == 0 || p->amount > UINT64_C(2100000000000000)) return 0;
        if (i < GZ_FUND_WATCH_INPUTS) memcpy(x->ins[i], op, 36);
        if (i == 0) memcpy(x->in0, op, 36);
        if (must && i == 0) {   /* input 0: members watch it, the next plan takes it */
            gz_outpoint_t o;
            outpoint_of(op, &o);
            if (memcmp(o.txid, must->txid, 32) == 0 && o.vout == must->vout) have_must = 1;
        }
    }
    gz_tx_txid(x->tx, x->tx_len, x->funding.txid);
    return have_must;
}

/* The funding's fee: what its inputs bring less what it pays. */
static uint64_t funding_fee(const gz_fund_factory_t *x)
{
    gz_tx_info_t info;
    uint64_t in = 0, outs = 0, a;
    const uint8_t *s;
    size_t l;
    if (!gz_tx_parse(x->tx, x->tx_len, &info)) return 0;
    for (size_t i = 0; i < x->n_in; i++) in += x->prev[i].amount;
    for (size_t i = 0; i < info.n_out; i++)
        if (gz_tx_output(x->tx, x->tx_len, &info, i, &a, &s, &l)) outs += a;
    return in > outs ? in - outs : 0;
}

/* The signed bytes are the plan, with a witness on every input. */
static int signed_ok(gz_fund_t *f, const gz_fund_factory_t *x, const uint8_t *tx, size_t len)
{
    size_t n;
    if (len > GZ_FUND_MAX_SIGNED || !gz_fund_tx_all_witness(tx, len)) return 0;
    if (!gz_fund_tx_strip(tx, len, f->work, sizeof f->work, &n)) return 0;
    return n == x->tx_len && memcmp(f->work, x->tx, n) == 0;
}

/* ---- hand-offs ---------------------------------------------------------- */

static gz_status_t plan_failed(gz_fund_t *f, const uint8_t scope[32], const char *why, gz_action_list_t *out,
                               gz_fund_plan_out_t *res)
{
    f->refused++;
    res->ok = 0;
    return log_note(f, out, why, scope);
}

/* H11 (review A of PR 56, M1): the attempt of `old` released a partial
 * signature and no plan spending its input 0 was accepted. It is marked and
 * saved again, so neither a later attempt nor a restart reuses its outpoint
 * or forgets the input that must be spent. */
static gz_status_t keep_released(gz_fund_t *f, gz_fund_factory_t *old, gz_action_list_t *out)
{
    gz_record_t r;
    gz_status_t st;
    size_t n;
    if (old->released) return GZ_OK;
    old->released = 1;
    n = enc_plan(f, old, f->scratch, sizeof f->scratch, &st);
    if (st != GZ_OK) return st;
    r.type = GZ_FUND_REC_PLAN;
    r.bytes.data = f->scratch;
    r.bytes.len = n;
    return save(out, &r, 1);
}

static gz_status_t plan_refused(gz_fund_t *f, gz_fund_factory_t *old, int released, const uint8_t scope[32],
                                const char *why, gz_action_list_t *out, gz_fund_plan_out_t *res)
{
    gz_status_t st;
    if (old && released && (st = keep_released(f, old, out)) != GZ_OK) return st;
    return plan_failed(f, scope, why, out, res);
}

gz_status_t gz_fund_host_plan(gz_fund_t *f, const gz_fund_plan_in_t *in, gz_action_list_t *out,
                              gz_fund_plan_out_t *res)
{
    gz_fund_factory_t *old, *x;
    gz_outpoint_t must;
    int use_must = 0;
    gz_record_t r;
    gz_status_t st;
    size_t n;
    if (!f || !in || !out || !res || !f->cfg.host) return GZ_ERR_ARGUMENT;
    CLEAR(res);
    old = find_scope(f, in->scope);
    if (old && old->state != 0) return plan_failed(f, in->scope, "funding-plan-refused already-funded", out, res);
    if (old && !in->released && !old->released && old->amount == in->amount && memcmp(old->script, in->script, 34) == 0) {
        /* Nothing was released: the same funding outpoint may serve the next
         * attempt (safety-rule.md C7: no record yet). Its deadline's basis is
         * the tip at this attempt, saved again (review B, M-1); no pass of an
         * earlier attempt's H1 counts for this one (L-3). */
        old->h1_ok = 0;
        old->signed_len = 0;
        if (f->tip_known && (!old->plan_tip_known || old->plan_tip != f->tip)) {
            old->plan_tip = f->tip;
            old->plan_tip_known = 1;
            n = enc_plan(f, old, f->scratch, sizeof f->scratch, &st);
            if (st != GZ_OK) return st;
            r.type = GZ_FUND_REC_PLAN;
            r.bytes.data = f->scratch;
            r.bytes.len = n;
            if ((st = save(out, &r, 1)) != GZ_OK) return st;
        }
        res->ok = 1;
        res->tx = old->tx;
        res->tx_len = old->tx_len;
        res->funding = old->funding;
        return GZ_OK;
    }
    if (old && (in->released || old->released)) {
        /* H11: the new plan spends input 0 of the released one, which is
         * kept until a plan that does is accepted. */
        outpoint_of(old->in0, &must);
        use_must = 1;
    }
    x = alloc(f);
    if (!x) return plan_refused(f, old, in->released, in->scope, "funding-plan-failed table-full", out, res);
    memcpy(x->scope, in->scope, 32);
    memcpy(x->check, in->check, 32);
    x->attempt = in->attempt;
    x->mode = f->cfg.mode;
    x->feerate = f->cfg.feerate;
    x->amount = in->amount;
    memcpy(x->script, in->script, 34);
    if (in->script[0] != 0x51 || in->script[1] != 0x20 || in->amount == 0) {
        memset(x, 0, sizeof *x);
        return plan_refused(f, old, in->released, in->scope, "funding-plan-failed bad-output", out, res);
    }
    /* The previous plan's coins (H11's among them) are offered again; if no
     * new plan is accepted, the wallet adopts the previous one again. */
    if (old) f->cfg.wallet.release(f->cfg.wallet.ctx, old->tx, old->tx_len);
    n = 0;
    if (!f->cfg.wallet.plan(f->cfg.wallet.ctx, x->amount, x->script, x->feerate, use_must ? &must : NULL, x->tx,
                            sizeof x->tx, &x->tx_len, x->prev, GZ_FUND_MAX_INPUTS, &n) ||
        x->tx_len > sizeof x->tx || n > GZ_FUND_MAX_INPUTS) {
        memset(x, 0, sizeof *x);
        if (old) (void)f->cfg.wallet.adopt(f->cfg.wallet.ctx, old->tx, old->tx_len, old->script, old->amount);
        return plan_refused(f, old, in->released, in->scope, "funding-plan-failed wallet", out, res);
    }
    x->n_in = n;
    if (!plan_ok(x, use_must ? &must : NULL)) {
        f->cfg.wallet.release(f->cfg.wallet.ctx, x->tx, x->tx_len);
        memset(x, 0, sizeof *x);
        if (old) (void)f->cfg.wallet.adopt(f->cfg.wallet.ctx, old->tx, old->tx_len, old->script, old->amount);
        return plan_refused(f, old, in->released, in->scope, "funding-plan-failed refused-plan", out, res);
    }
    x->plan_tip = f->tip;
    x->plan_tip_known = f->tip_known;
    if (old) memset(old, 0, sizeof *old);
    n = enc_plan(f, x, f->scratch, sizeof f->scratch, &st);
    if (st != GZ_OK) return st;
    r.type = GZ_FUND_REC_PLAN;
    r.bytes.data = f->scratch;
    r.bytes.len = n;
    if ((st = save(out, &r, 1)) != GZ_OK) return st;
    res->ok = 1;
    res->tx = x->tx;
    res->tx_len = x->tx_len;
    res->funding = x->funding;
    return GZ_OK;
}

int gz_fund_host_h1(gz_fund_t *f, const gz_fund_h1_in_t *in)
{
    gz_fund_factory_t *x;
    gz_tree_h1_in_t h;
    const uint8_t *scripts[GZ_FUND_MAX_INPUTS];
    size_t lens[GZ_FUND_MAX_INPUTS], at, n;
    int r;
    if (!f || !in || !f->cfg.host) return GZ_H1_ARGUMENT;
    x = find_scope(f, in->scope);
    if (!x || x->state != 0) return GZ_FUND_H1_NO_PLAN;
    x->h1_ok = 0;
    x->signed_len = 0;
    for (size_t i = 0; i < x->n_in; i++) {
        scripts[i] = x->prev[i].script;
        lens[i] = x->prev[i].script_len;
    }
    CLEAR(&h);
    h.n_members = in->n_members;
    h.acked = in->acked;
    h.n_nodes = in->n_nodes;
    h.signed_ok = in->signed_ok;
    h.proposed_tx = in->proposed_tx;
    h.proposed_len = in->proposed_len;
    h.to_sign_tx = x->tx;       /* the plan: equal to the proposal, or H1 fails (A11) */
    h.to_sign_len = x->tx_len;
    h.prev_scripts = scripts;
    h.prev_script_lens = lens;
    h.n_prev = x->n_in;
    r = (int)gz_tree_h1(&h, &at);
    if (r != GZ_H1_OK) return r;
    {
        /* Too late for a burial by the deadline this outcome would set: the
         * lobby is told now, before it saves Funding (review B, N-1). */
        int known = x->plan_tip_known || f->tip_known;
        uint32_t dl = (x->plan_tip_known ? x->plan_tip : f->tip) + f->cfg.funding_deadline_blocks;
        if (known && f->tip_known && f->tip + f->cfg.burial - 1 > dl) return GZ_FUND_H1_TOO_LATE;
    }
    if (x->mode == GZ_HOST_FUNDING_AUTO) {
        n = 0;
        if (!f->cfg.wallet.sign_plan(f->cfg.wallet.ctx, x->funding.txid, x->signed_tx, sizeof x->signed_tx, &n) ||
            n > sizeof x->signed_tx)
            return GZ_FUND_H1_SIGN;
        if (!signed_ok(f, x, x->signed_tx, n)) return GZ_FUND_H1_SIGNED;
        x->signed_len = n;
    }
    x->h1_ok = 1;
    return GZ_H1_OK;
}

static void set_deadline(gz_fund_t *f, gz_fund_factory_t *x)
{
    /* A member's deadline is its ack tip + 36, and its ack comes after the
     * plan: from the host's tip at the plan, with no burial added, the
     * host's deadline is not later than a member's whose chain view is not
     * behind the host's (review A of PR 56, M3; funding.md 5, decision 3,
     * pending the owner). Without a tip at the plan, the first one known. */
    if (x->plan_tip_known || f->tip_known) {
        x->deadline = (x->plan_tip_known ? x->plan_tip : f->tip) + f->cfg.funding_deadline_blocks;
        x->deadline_pending = 0;
    } else {
        x->deadline = 0;
        x->deadline_pending = 1;
    }
}

/* Signed: funding_signed and its status in one save, then the broadcast and
 * the watches. */
static gz_status_t commit_signed(gz_fund_t *f, gz_fund_factory_t *x, gz_action_list_t *out)
{
    gz_record_t r[2];
    gz_status_t st;
    enc_t e = { f->scratch, sizeof f->scratch, 0, GZ_OK };
    size_t n2;
    put(&e, S1_SCOPE, x->scope, 32);
    put(&e, S1_TXID, x->funding.txid, 32);
    put(&e, S1_TX, x->signed_tx, x->signed_len);
    if (e.st != GZ_OK) return e.st;
    r[0].type = GZ_FUND_REC_SIGNED;
    r[0].bytes.data = f->scratch;
    r[0].bytes.len = e.at;
    n2 = enc_status(x, GZ_FUND_ST_BROADCAST, f->tip, 0, f->scratch + e.at, sizeof f->scratch - e.at, &st);
    if (st != GZ_OK) return st;
    r[1].type = GZ_FUND_REC_STATUS;
    r[1].bytes.data = f->scratch + e.at;
    r[1].bytes.len = n2;
    if ((st = save(out, r, 2)) != GZ_OK) return st;
    x->state = GZ_FUND_ST_BROADCAST;
    if ((st = broadcast(out, x->signed_tx, x->signed_len)) != GZ_OK) return st;
    return set_watches(f, x, out);
}

static gz_status_t gz_fund_host_apply_in(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out)
{
    gz_fund_factory_t *x;
    gz_status_t st;
    if (!f || !scope || !out || !f->cfg.host) return GZ_ERR_ARGUMENT;
    x = find_scope(f, scope);
    if (!x || x->state != 0) return GZ_ERR_ARGUMENT;   /* apply without a plan: the composite's bug */
    if (!x->h1_ok) {
        /* H1 failed: nothing is broadcast; the coins go back (14.2). */
        f->cfg.wallet.release(f->cfg.wallet.ctx, x->tx, x->tx_len);
        if ((st = save_status(f, x, GZ_FUND_ST_FAILED, 0, out)) != GZ_OK) return st;
        if ((st = log_note(f, out, "funding-h1-failed", x->scope)) != GZ_OK) return st;
        finish(f, x, GZ_FUND_ST_FAILED);
        return GZ_OK;
    }
    x->h1_ok = 0;
    set_deadline(f, x);
    if (x->mode == GZ_HOST_FUNDING_CONFIRM) {
        if ((st = save_status(f, x, GZ_FUND_ST_AWAITING, 0, out)) != GZ_OK) return st;
        x->state = GZ_FUND_ST_AWAITING;
        return attention(f, out, x->scope, 0);
    }
    return commit_signed(f, x, out);
}

static gz_status_t gz_fund_host_drop_in(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out)
{
    gz_fund_factory_t *x;
    gz_status_t st;
    if (!f || !scope || !out || !f->cfg.host) return GZ_ERR_ARGUMENT;
    x = find_scope(f, scope);
    if (!x || x->state != 0) return GZ_OK;
    f->cfg.wallet.release(f->cfg.wallet.ctx, x->tx, x->tx_len);
    if ((st = save_status(f, x, GZ_FUND_ST_FAILED, 0, out)) != GZ_OK) return st;
    finish(f, x, GZ_FUND_ST_FAILED);
    return GZ_OK;
}

/* Inputs and their outpoints of an unsigned funding the member holds. */
static int member_tx_ok(gz_fund_factory_t *x)
{
    gz_tx_info_t info;
    uint64_t amt;
    const uint8_t *scr, *op;
    size_t slen;
    uint32_t seq;
    if (x->tx_len > GZ_FUND_MAX_TX || !gz_tx_parse(x->tx, x->tx_len, &info)) return 0;
    if (info.n_in == 0 || info.n_in > GZ_FUND_MAX_INPUTS) return 0;
    if (!gz_tx_output(x->tx, x->tx_len, &info, x->funding.vout, &amt, &scr, &slen)) return 0;
    if (amt != x->amount || slen != 34 || memcmp(scr, x->script, 34) != 0) return 0;
    {
        uint8_t txid[32];
        gz_tx_txid(x->tx, x->tx_len, txid);
        if (memcmp(txid, x->funding.txid, 32) != 0) return 0;
    }
    x->n_in = info.n_in;
    for (size_t i = 0; i < info.n_in && i < GZ_FUND_WATCH_INPUTS; i++) {
        if (!gz_tx_input(x->tx, x->tx_len, &info, i, &op, &slen, &seq)) return 0;
        memcpy(x->ins[i], op, 36);
        if (i == 0) memcpy(x->in0, op, 36);
    }
    return 1;
}

/* A place for a member's acked factory, or NULL. Never an Abandoned one's taken silently (re-reviews of #137,
 * round 3): its funding can still be buried late, and C11 then revives it. Under the watch budget the node
 * drops one first, in the ack's batch, leaving its lobby and telling the person (gz_fund_member_drop;
 * safety-rule.md C7; round 4). Full all the same, the new one is followed past the table (pending) and the
 * node brings it to the person's attention (fundslot.c). */
static gz_fund_factory_t *member_room(gz_fund_t *f)
{
    return alloc(f);                                                    /* RULE:ABANDONED_KEPT */
}

/* Member: 0 only if no creation on this funding output ended funded, not live (hooks.output_closed; fail closed);
 * GZ_FUND_OUTPUT_UNKNOWN if the records that would say were lost. */
static int output_closed(const gz_fund_t *f, const gz_outpoint_t *o)
{
    return f->cfg.hooks.output_closed ? f->cfg.hooks.output_closed(f->cfg.hooks.ctx, o) : 1;   /* RULE:CLOSED_UNKNOWN */
}

static gz_status_t gz_fund_member_acked_in(gz_fund_t *f, const gz_fund_acked_in_t *in, gz_action_list_t *out)
{
    gz_fund_factory_t *x, *const tmpp = &f->tmp;
    gz_status_t st;
    if (!f || !in || !out || f->cfg.host || !in->funding_tx) return GZ_ERR_ARGUMENT;
    if (in->funding_tx_len > GZ_FUND_MAX_TX) return GZ_ERR_ARGUMENT;  /* the signing engine holds at most this */
    if ((x = find_txid(f, in->scope, in->funding.txid)) != NULL) {
        /* Given twice (rule 3), or another output of the same funding transaction: never a silent
         * match of a different outpoint (review B of #137, H1) but counted, and not followed, since a
         * factory's later records name its funding by txid alone. The member's signing engine refuses a
         * proposal on another output of the funding transaction of any round of the lobby not settled for
         * good, Abandoned included (H11_SAME_TX, H11_SAME_TX_EXPOSED; re-review B of #137, H1), so only a
         * damaged journal, or a round taken before that check, could ask for it. Whoever gave it (the ack's
         * own step, or the node's pass after a start) sees it is not followed (fundslot.c, fd_acked_check):
         * the round's exposure entry stays followed and the person's attention is raised. */
        if (x->funding.vout != in->funding.vout) f->same_tx++;                      /* RULE:SAME_TX_COUNTED */
        /* The same outpoint acked again with another tree, or the same tree at another ack tip (a later attempt
         * of the lobby on the outpoint of one acked before): never a silent match, which would judge the new
         * ack by the old one's deadline and C11 verdict (re-review B of #137, round 4, Blocker). Refused: the
         * node tells the person and does not count the round followed. */
        else if (x->has_tree != (in->has_tree != 0) || (x->has_tree && memcmp(x->tree_digest, in->tree_digest, 32) != 0) ||
                 x->ack_tip != in->ack_tip) {
            f->other_ack++;
            return GZ_ERR_ARGUMENT;                                                     /* RULE:OTHER_ACK_REFUSED */
        }
        return GZ_OK;
    }
    /* Past the table already (given again by the node's pass): not added twice, nothing saved again, while the table
     * has no place for it. With one (the node dropped a factory for it, or one ended), it takes that place now, its
     * first status saved again so that a start does the same: a place freed for it is never left empty (re-reviews
     * of #137, round 5, ruling 47). */
    size_t promote = 0;
    for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
        if (f->pending[i].used && memcmp(f->pending[i].funding.txid, in->funding.txid, 32) == 0 &&
            f->pending[i].funding.vout == in->funding.vout) {
            if (!gz_fund_member_room(f)) return GZ_OK;                               /* RULE:PENDING_ONCE */
            promote = i + 1;
            break;
        }
    /* The tree acked, which the first status saves (field 40, required there): one factory per outpoint and tree. */
    if (!in->has_tree) return GZ_ERR_ARGUMENT;                                       /* RULE:TREE_REQUIRED */
    /* An output on which a creation ended funded, not live takes no other, ever (safety-rule.md C7): the node tells
     * the person. */
    if (output_closed(f, &in->funding)) {
        f->closed_ack++;
        return GZ_ERR_ARGUMENT;                                                      /* RULE:CLOSED_ACK_REFUSED */
    }
    memset(tmpp, 0, sizeof *tmpp);
    x = tmpp;
    memcpy(x->scope, in->scope, 32);
    memcpy(x->tx, in->funding_tx, in->funding_tx_len);
    x->tx_len = in->funding_tx_len;
    x->funding = in->funding;
    x->amount = in->amount;
    memcpy(x->script, in->script, 34);
    x->ack_tip = in->ack_tip;
    x->end_height = in->end_height;
    x->own_depth = in->own_depth;
    x->whole_tree = in->whole_tree ? 1 : 0;
    x->exit = in->exit;
    x->deadline_blocks = in->deadline_blocks;
    x->deadline = in->ack_tip + in->deadline_blocks;
    x->has_tree = in->has_tree ? 1 : 0;
    if (x->has_tree) memcpy(x->tree_digest, in->tree_digest, 32);
    if (in->profile > 2) return GZ_ERR_ARGUMENT;
    x->profile = in->profile;
    if (!member_tx_ok(x)) return GZ_ERR_ARGUMENT;   /* the signing engine checked all this (C1) */
    if (promote) f->pending[promote - 1].used = 0;                                    /* RULE:PENDING_TAKES_PLACE */
    if ((st = save_status(f, x, GZ_FUND_ST_ACKED, 1, out)) != GZ_OK) return st;
    gz_fund_factory_t *slot = member_room(f);
    if (!slot) {
        /* Past the table: followed to its deadline only (never live). The node does not count it as followed
         * and raises the person's attention (fundslot.c; re-reviews of #137, round 3, High 2). */
        size_t i;
        f->untracked++;
        for (i = 0; i < GZ_FUND_MAX_ENDED; i++)
            if (!f->pending[i].used) break;
        if (i == GZ_FUND_MAX_ENDED) {
            /* Oldest pending: give it up now, as abandoned, on the next tick. */
            uint32_t lo = UINT32_MAX;
            size_t j = 0;
            for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++)
                if (f->pending[k].deadline < lo) { lo = f->pending[k].deadline; j = k; }
            f->pending[j].deadline = 0;
            f->dropped++;
            i = GZ_FUND_MAX_ENDED;
        }
        if (i < GZ_FUND_MAX_ENDED) {
            f->pending[i].used = 1;
            memcpy(f->pending[i].scope, x->scope, 32);
            f->pending[i].funding = x->funding;
            f->pending[i].deadline = x->deadline;
        }
        return arm_tick(f, out, f->cfg.tick_ms);
    }
    uint64_t seq = slot->seq;
    *slot = *tmpp;
    slot->used = 1;
    slot->seq = seq;
    slot->state = GZ_FUND_ST_ACKED;
    if ((st = set_watches(f, slot, out)) != GZ_OK) return st;
    gz_fund_exposed_t *ex = exposed_of(f, &slot->funding);   /* the factory follows it now (C11 and C4(d)) */
    if (ex) exposed_drop(f, ex);
    return GZ_OK;
}

/* ---- the slot end conditions ------------------------------------------- */

gz_fund_scope_t gz_fund_scope_state(const gz_fund_t *f, const uint8_t scope[32], uint32_t *until)
{
    const gz_fund_factory_t *best = NULL;
    if (until) *until = 0;
    if (!f || !scope) return GZ_FUND_SCOPE_NONE;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (f->fac[i].used && memcmp(f->fac[i].scope, scope, 32) == 0 && (!best || f->fac[i].seq > best->seq))
            best = &f->fac[i];
    if (best) {
        if (until) *until = best->deadline + f->cfg.burial;   /* the deadline, and a burial after it */
        return best->state == GZ_FUND_ST_ABANDONED ? GZ_FUND_SCOPE_ABANDONED : GZ_FUND_SCOPE_OPEN;
    }
    for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
        if (f->pending[i].used && memcmp(f->pending[i].scope, scope, 32) == 0) {
            if (until) *until = f->pending[i].deadline + f->cfg.burial;
            return GZ_FUND_SCOPE_OPEN;
        }
    /* The newest ended entry for the scope. */
    for (size_t k = 0; k < f->n_ended; k++) {
        size_t i = (f->ended_next + GZ_FUND_MAX_ENDED - 1 - k) % GZ_FUND_MAX_ENDED;
        if (memcmp(f->ended[i].scope, scope, 32) != 0) continue;
        switch (f->ended[i].state) {
        case GZ_FUND_ST_LIVE:
        case GZ_FUND_ST_LIVE_LATE: return GZ_FUND_SCOPE_LIVE;
        case GZ_FUND_ST_DEAD:
        case GZ_FUND_ST_NOT_LIVE: return GZ_FUND_SCOPE_DEAD;   /* over for the slot, as Dead; its output stays closed (C7) */
        case GZ_FUND_ST_ABANDONED:
        case GZ_FUND_ST_DROPPED: return GZ_FUND_SCOPE_ABANDONED;
        default: return GZ_FUND_SCOPE_FAILED;
        }
    }
    return GZ_FUND_SCOPE_NONE;
}

/* ---- load --------------------------------------------------------------- */

static const uint8_t plan_fields[] = { P_SCOPE, P_CHECK, P_ATTEMPT, P_MODE, P_FEERATE, P_TX, P_PREV, P_VOUT, P_TIP,
                                       P_RELEASED };
static const uint8_t signed_fields[] = { S1_SCOPE, S1_TXID, S1_TX };
static const uint8_t status_fields[] = { T_SCOPE, T_TXID, T_STATE, T_HEIGHT, T_DEADLINE, T_FTX, T_VOUT,
                                         T_AMOUNT, T_SCRIPT, T_ACK_TIP, T_END, T_DEPTH, T_WHOLE, T_EXIT,
                                         T_DBLOCKS, T_SB, T_SB_FEE, T_SB_ESC, T_SB_INDEX, T_TREE, T_WHY, T_PROFILE };

static gz_status_t load_plan(gz_fund_t *f, gz_bytes_t s)
{
    gz_bytes_t v[8], tipv, relv;
    gz_fund_factory_t *x, *old;
    size_t at = 0, n = 0;
    int has_tip, has_rel;
    if (!f->cfg.host || !fields_ok(s, plan_fields, sizeof plan_fields)) return GZ_ERR_CORRUPT;
    if (!field(s, P_SCOPE, 32, 0, &v[0]) || !field(s, P_CHECK, 32, 0, &v[1]) || !field(s, P_ATTEMPT, 2, 0, &v[2]) ||
        !field(s, P_MODE, 1, 0, &v[3]) || !field(s, P_FEERATE, 8, 0, &v[4]) ||
        !field(s, P_TX, 0, GZ_FUND_MAX_TX, &v[5]) || !field(s, P_PREV, 0, 9u * GZ_FUND_MAX_INPUTS * 6u, &v[6]) ||
        !field(s, P_VOUT, 4, 0, &v[7]))
        return GZ_ERR_CORRUPT;
    if (v[3].data[0] > 1) return GZ_ERR_CORRUPT;
    if (!opt_field(s, P_TIP, 4, &tipv, &has_tip) || !opt_field(s, P_RELEASED, 1, &relv, &has_rel) ||
        (has_rel && relv.data[0] != 1))
        return GZ_ERR_CORRUPT;
    old = find_scope(f, v[0].data);
    if (old && old->state != 0) return GZ_ERR_CORRUPT;   /* a plan after the scope's funding: not ours */
    if (old) memset(old, 0, sizeof *old);                /* superseded (H11), its coins released */
    x = alloc(f);
    if (!x) return GZ_ERR_CORRUPT;                       /* more open plans than this engine ever makes */
    memcpy(x->scope, v[0].data, 32);
    memcpy(x->check, v[1].data, 32);
    x->attempt = gz_get_u16(v[2].data);
    x->mode = v[3].data[0];
    x->feerate = gz_get_u64(v[4].data);
    /* within the engine's own bounds (gz_fund_init), or the record is not ours
     * (the boundary re-review of PR 101) */
    if (x->feerate == 0 || x->feerate > 100000000u) {
        memset(x, 0, sizeof *x);
        return GZ_ERR_CORRUPT;
    }
    if (has_tip) {
        x->plan_tip = gz_get_u32(tipv.data);
        x->plan_tip_known = 1;
    }
    x->released = has_rel;
    memcpy(x->tx, v[5].data, v[5].len);
    x->tx_len = v[5].len;
    while (at < v[6].len) {
        gz_fund_prevout_t *p;
        if (n == GZ_FUND_MAX_INPUTS || v[6].len - at < 9) return GZ_ERR_CORRUPT;
        p = &x->prev[n];
        p->amount = gz_get_u64(v[6].data + at);
        p->script_len = v[6].data[at + 8];
        if (p->script_len > GZ_FUND_MAX_SCRIPT || v[6].len - at - 9 < p->script_len) return GZ_ERR_CORRUPT;
        memcpy(p->script, v[6].data + at + 9, p->script_len);
        at += 9u + p->script_len;
        n++;
    }
    x->n_in = n;
    {
        /* The output: amount and script from the transaction at vout. */
        gz_tx_info_t info;
        const uint8_t *scr;
        size_t sl;
        x->funding.vout = gz_get_u32(v[7].data);
        if (!gz_tx_parse(x->tx, x->tx_len, &info) ||
            !gz_tx_output(x->tx, x->tx_len, &info, x->funding.vout, &x->amount, &scr, &sl) || sl != 34)
            return GZ_ERR_CORRUPT;
        memcpy(x->script, scr, 34);
    }
    if (!plan_ok(x, NULL)) return GZ_ERR_CORRUPT;
    return GZ_OK;
}

static gz_status_t load_signed(gz_fund_t *f, gz_bytes_t s)
{
    gz_bytes_t sc, id, tx;
    gz_fund_factory_t *x;
    if (!f->cfg.host || !fields_ok(s, signed_fields, sizeof signed_fields)) return GZ_ERR_CORRUPT;
    if (!field(s, S1_SCOPE, 32, 0, &sc) || !field(s, S1_TXID, 32, 0, &id) || !field(s, S1_TX, 0, GZ_FUND_MAX_SIGNED, &tx))
        return GZ_ERR_CORRUPT;
    x = find_txid(f, sc.data, id.data);
    if (!x || (x->state != 0 && x->state != GZ_FUND_ST_AWAITING)) return GZ_ERR_CORRUPT;
    if (!signed_ok(f, x, tx.data, tx.len)) return GZ_ERR_CORRUPT;
    memcpy(x->signed_tx, tx.data, tx.len);
    x->signed_len = tx.len;
    return GZ_OK;
}

static int legal_step(int host, int from, int to)
{
    if (host) {
        switch (from) {
        case 0: return to == GZ_FUND_ST_AWAITING || to == GZ_FUND_ST_BROADCAST || to == GZ_FUND_ST_FAILED;
        case GZ_FUND_ST_AWAITING:
            return to == GZ_FUND_ST_AWAITING || to == GZ_FUND_ST_BROADCAST || to == GZ_FUND_ST_ABANDONED;
        case GZ_FUND_ST_BROADCAST:
            return to == GZ_FUND_ST_BROADCAST || to == GZ_FUND_ST_LIVE || to == GZ_FUND_ST_DEAD || to == GZ_FUND_ST_ABANDONED;
        case GZ_FUND_ST_ABANDONED:
            return to == GZ_FUND_ST_ABANDONED || to == GZ_FUND_ST_DEAD || to == GZ_FUND_ST_LIVE_LATE;
        default: return 0;
        }
    }
    switch (from) {
    case GZ_FUND_ST_ACKED:
        return to == GZ_FUND_ST_LIVE || to == GZ_FUND_ST_DEAD || to == GZ_FUND_ST_ABANDONED || to == GZ_FUND_ST_LIVE_LATE ||
               to == GZ_FUND_ST_NOT_LIVE;
    case GZ_FUND_ST_ABANDONED:
        /* LIVE: a late burial judged before "live late" was saved for it (older journals) */
        return to == GZ_FUND_ST_LIVE || to == GZ_FUND_ST_LIVE_LATE || to == GZ_FUND_ST_NOT_LIVE || to == GZ_FUND_ST_DEAD ||
               to == GZ_FUND_ST_DROPPED;
    default: return 0;
    }
}

static gz_status_t load_status(gz_fund_t *f, gz_bytes_t s)
{
    gz_bytes_t sc, id, stv, h, dl, v;
    gz_fund_factory_t *x;
    int state, present;
    if (!fields_ok(s, status_fields, sizeof status_fields)) return GZ_ERR_CORRUPT;
    if (!field(s, T_SCOPE, 32, 0, &sc) || !field(s, T_TXID, 32, 0, &id) || !field(s, T_STATE, 1, 0, &stv) ||
        !field(s, T_HEIGHT, 4, 0, &h) || !field(s, T_DEADLINE, 4, 0, &dl))
        return GZ_ERR_CORRUPT;
    state = stv.data[0];
    if (state < GZ_FUND_ST_ACKED || state > GZ_FUND_ST_NOT_LIVE) return GZ_ERR_CORRUPT;
    /* Funded, not live: a member's, always with its why (one of the three), and the why on no other state. */
    if (gz_rec_find(s, T_WHY, &v) != 0) {
        if (state != GZ_FUND_ST_NOT_LIVE || f->cfg.host || !field(s, T_WHY, 1, 0, &v) || v.data[0] < GZ_FUND_NL_NOT_HELD ||
            v.data[0] > GZ_FUND_NL_LATE)
            return GZ_ERR_CORRUPT;                                                      /* RULE:NOT_LIVE_WHY */
    } else if (state == GZ_FUND_ST_NOT_LIVE) return GZ_ERR_CORRUPT;                    /* RULE:NOT_LIVE_WHY */
    if (gz_rec_find(s, T_FTX, &v) == 1) {
        /* A member's first status: everything C11 and C4(d) need. */
        gz_bytes_t vo, am, scr, at, en, dp, wh, ex, db, tr;
        gz_fund_factory_t *const tmpp = &f->tmp;
        if (f->cfg.host || state != GZ_FUND_ST_ACKED || v.len > GZ_FUND_MAX_TX) return GZ_ERR_CORRUPT;
        if (!field(s, T_VOUT, 4, 0, &vo) || !field(s, T_AMOUNT, 8, 0, &am) || !field(s, T_SCRIPT, 34, 0, &scr) ||
            !field(s, T_ACK_TIP, 4, 0, &at) || !field(s, T_END, 4, 0, &en) || !field(s, T_DEPTH, 1, 0, &dp) ||
            !field(s, T_WHOLE, 1, 0, &wh) || !field(s, T_EXIT, 16, 0, &ex) || !field(s, T_DBLOCKS, 4, 0, &db) ||
            !field(s, T_TREE, 32, 0, &tr))                                             /* RULE:TREE_REQUIRED_LOAD */
            return GZ_ERR_CORRUPT;
        if ((x = find_txid(f, sc.data, id.data)) != NULL) {
            /* Saved again when it took a place freed for it (gz_fund_member_acked): a no-op if it is the factory held,
             * with the same output, tree and ack tip; anything else is damage (re-reviews of #137, round 6, ruling 51). */
            if (x->funding.vout == gz_get_u32(vo.data) && x->has_tree && memcmp(x->tree_digest, tr.data, 32) == 0 &&
                x->ack_tip == gz_get_u32(at.data))
                return GZ_OK;                                                            /* RULE:REPEATED_FIRST_SAME */
            return GZ_ERR_CORRUPT;                                                       /* RULE:REPEATED_FIRST_OTHER */
        }
        memset(tmpp, 0, sizeof *tmpp);
        memcpy(tmpp->scope, sc.data, 32);
        memcpy(tmpp->funding.txid, id.data, 32);
        memcpy(tmpp->tx, v.data, v.len);
        tmpp->tx_len = v.len;
        tmpp->funding.vout = gz_get_u32(vo.data);
        tmpp->amount = gz_get_u64(am.data);
        memcpy(tmpp->script, scr.data, 34);
        tmpp->ack_tip = gz_get_u32(at.data);
        tmpp->end_height = gz_get_u32(en.data);
        tmpp->own_depth = dp.data[0];
        tmpp->whole_tree = wh.data[0] ? 1 : 0;
        tmpp->exit.A = gz_get_u32(ex.data);
        tmpp->exit.B = gz_get_u32(ex.data + 4);
        tmpp->exit.M = gz_get_u32(ex.data + 8);
        tmpp->exit.M_host = gz_get_u32(ex.data + 12);
        tmpp->deadline_blocks = gz_get_u32(db.data);
        tmpp->deadline = gz_get_u32(dl.data);
        tmpp->has_tree = 1;
        memcpy(tmpp->tree_digest, tr.data, 32);
        {   /* C4: the profile derived at the ack, 1 or 2 when given */
            gz_bytes_t pf;
            int rp = gz_rec_find(s, T_PROFILE, &pf);
            if (rp < 0 || (rp == 1 && (pf.len != 1 || pf.data[0] < 1 || pf.data[0] > 2))) return GZ_ERR_CORRUPT;
            tmpp->profile = rp == 1 ? pf.data[0] : 0;
        }
        if (wh.data[0] > 1 || tmpp->deadline != tmpp->ack_tip + tmpp->deadline_blocks || !member_tx_ok(tmpp))
            return GZ_ERR_CORRUPT;
        /* Saved again once a place was freed for it while it waited past the table (gz_fund_member_acked): it takes
         * the place now, as it did then (round 5, ruling 47). */
        for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
            if (f->pending[i].used && memcmp(f->pending[i].scope, tmpp->scope, 32) == 0 &&
                memcmp(f->pending[i].funding.txid, tmpp->funding.txid, 32) == 0 && f->pending[i].funding.vout == tmpp->funding.vout)
                f->pending[i].used = 0;                                                  /* RULE:LOAD_PENDING_TAKES_PLACE */
        x = member_room(f);
        if (!x) {
            /* Only possible after a long attack (more than 16 creations
             * waiting): followed to its deadline, as at the time. */
            for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
                if (!f->pending[i].used) {
                    f->pending[i].used = 1;
                    memcpy(f->pending[i].scope, tmpp->scope, 32);
                    f->pending[i].funding = tmpp->funding;
                    f->pending[i].deadline = tmpp->deadline;
                    return GZ_OK;
                }
            f->dropped++;
            return GZ_OK;
        }
        uint64_t seq = x->seq;
        *x = *tmpp;
        x->used = 1;
        x->seq = seq;
        x->state = GZ_FUND_ST_ACKED;
        return GZ_OK;
    }
    /* Field 40 (the tree digest acked) belongs to a member's first status only (save_status). */
    if (gz_rec_find(s, T_TREE, &v) != 0) return GZ_ERR_CORRUPT;                        /* RULE:TREE_FIRST_ONLY */
    if (gz_rec_find(s, T_PROFILE, &v) != 0) return GZ_ERR_CORRUPT;                     /* and the profile with it */
    /* A drop, whatever the table holds of it now: remembered for good (round 5, rulings 46 and 48). */
    if (!f->cfg.host && state == GZ_FUND_ST_DROPPED) note_drop(f, sc.data);              /* RULE:DROP_REMEMBERED_LOAD */
    x = find_txid(f, sc.data, id.data);
    if (!x) {
        /* A creation no longer followed (past the table, or given up): a
         * later status of it changes nothing here. */
        for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
            if (f->pending[i].used && memcmp(f->pending[i].scope, sc.data, 32) == 0 &&
                memcmp(f->pending[i].funding.txid, id.data, 32) == 0) {
                f->pending[i].used = 0;
                remember_end(f, sc.data, state, 1, gz_get_u32(h.data));
                return GZ_OK;
            }
        if (!f->cfg.host) {
            remember_end(f, sc.data, state, 1, gz_get_u32(h.data));
            return GZ_OK;
        }
        return GZ_ERR_CORRUPT;
    }
    if (!legal_step(f->cfg.host, x->state, state)) return GZ_ERR_CORRUPT;
    if (f->cfg.host && state == GZ_FUND_ST_BROADCAST && !x->signed_len) return GZ_ERR_CORRUPT;
    x->deadline = gz_get_u32(dl.data);
    if (gz_rec_find(s, T_SB, &v) == 1) {
        gz_bytes_t fe, es, ix;
        if (!f->cfg.host || state != GZ_FUND_ST_ABANDONED || v.len > GZ_FUND_MAX_SPEND_BACK || !field(s, T_SB_FEE, 8, 0, &fe) ||
            !opt_field(s, T_SB_ESC, 1, &es, &present) || !present || !field(s, T_SB_INDEX, 4, 0, &ix))
            return GZ_ERR_CORRUPT;
        memcpy(x->sb, v.data, v.len);
        x->sb_len = v.len;
        x->sb_fee = gz_get_u64(fe.data);
        if (es.data[0] > 2) return GZ_ERR_CORRUPT;
        x->sb_escalated = es.data[0];
        x->sb_index = gz_get_u32(ix.data);
        if (x->sb_index >= x->n_in || !gz_fund_tx_vsize(x->sb, x->sb_len, NULL, NULL)) return GZ_ERR_CORRUPT;
        {
            size_t bl;
            if (!gz_fund_tx_strip(x->sb, x->sb_len, f->work, sizeof f->work, &bl)) return GZ_ERR_CORRUPT;
            gz_tx_txid(f->work, bl, x->sb_txid);
        }
    }
    if (is_terminal(state)) {
        finish(f, x, state);
        f->ended[(f->ended_next + GZ_FUND_MAX_ENDED - 1) % GZ_FUND_MAX_ENDED].height = gz_get_u32(h.data);
        return GZ_OK;
    }
    x->state = state;
    return GZ_OK;
}

/* tree_profile (C4): a member's, every field in the size save_status writes. What the fields say is not judged here: a
 * profile, a pin or a version that is not this software's is a factory that does not fit its proposal, which the node
 * has found before this load and locked down to its exit, that factory alone (journal.md 9.4; core/node/verstart.c).
 * Memory keeps nothing of it: the gate derives the profile again from the held set at every call (safety-rule.md 12). */
static gz_status_t load_profile(gz_fund_t *f, gz_bytes_t s)
{
    static const uint8_t allowed[] = { 2, 4, 6, 8, 10, 12 };
    gz_bytes_t sc, op, pr, pin, ver, tip;
    if (f->cfg.host || !fields_ok(s, allowed, sizeof allowed) || !field(s, 2, 32, 0, &sc) || !field(s, 4, 36, 0, &op)
        || !field(s, 6, 1, 0, &pr) || !field(s, 8, 20, 0, &pin) || !field(s, 10, 4, 0, &ver) || !field(s, 12, 4, 0, &tip))
        return GZ_ERR_CORRUPT;
    /* RULE:PROFILE_NOT_JUDGED */
    return GZ_OK;
}

gz_status_t gz_fund_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_fund_t *f = (gz_fund_t *)e;
    (void)at;
    if (!f || !rec || (rec->bytes.len && !rec->bytes.data)) return GZ_ERR_ARGUMENT;
    switch (rec->type) {
    case GZ_FUND_REC_PLAN: return load_plan(f, rec->bytes);
    case GZ_FUND_REC_SIGNED: return load_signed(f, rec->bytes);
    case GZ_FUND_REC_STATUS: return load_status(f, rec->bytes);
    case GZ_FUND_REC_PROFILE: return load_profile(f, rec->bytes);
    case GZ_FUND_REC_GUARD: return load_guard(f, rec->bytes);
    default: return GZ_ERR_CORRUPT;   /* every type of the area is even: must be understood */
    }
}

/* ---- resume ------------------------------------------------------------- */

gz_status_t gz_fund_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_fund_t *f = (gz_fund_t *)e;
    gz_status_t st;
    if (!f || !out || !more) return GZ_ERR_ARGUMENT;
    *more = 0;
    while (f->resume_at < GZ_FUND_MAX_FACTORIES) {
        gz_fund_factory_t *x = &f->fac[f->resume_at++];
        size_t before = out->count;
        if (!x->used) continue;
        if (f->cfg.host) {
            /* The wallet's hold is in its memory only (A11). */
            /* with the outputs its inputs spend, when the wallet takes them, so it can
             * hold the plan again and sign it or spend back from it (P97-3) */
            if (!(f->cfg.wallet.adopt_plan ? f->cfg.wallet.adopt_plan(f->cfg.wallet.ctx, x->tx, x->tx_len, x->prev,
                                                                     x->n_in, x->script, x->amount,
                                                                     f->cfg.feerate)   /* never the journal's */
                                           : f->cfg.wallet.adopt(f->cfg.wallet.ctx, x->tx, x->tx_len, x->script,
                                                                 x->amount)) &&
                (st = log_note(f, out, "funding-adopt-refused", x->scope)) != GZ_OK)
                return st;
            if (x->state == GZ_FUND_ST_AWAITING && (st = attention(f, out, x->scope, 0)) != GZ_OK) return st;
            if (x->state == GZ_FUND_ST_BROADCAST && (st = broadcast(out, x->signed_tx, x->signed_len)) != GZ_OK)
                return st;
            if (x->state == GZ_FUND_ST_ABANDONED && x->sb_len && f->cfg.wallet.note_tx) {
                /* the spend-back's change raises the wallet's mark before it is
                 * sent again (B2-3, review B of PR 93) */
                size_t sn;
                if (gz_fund_tx_strip(x->sb, x->sb_len, f->work, sizeof f->work, &sn))
                    f->cfg.wallet.note_tx(f->cfg.wallet.ctx, f->work, sn);
                else if ((st = log_note(f, out, "funding-spend-back-not-noted", x->scope)) != GZ_OK)
                    return st;   /* L2 of review A of PR 97: the wallet's mark is not raised by it */
            }
            if (x->state == GZ_FUND_ST_ABANDONED && x->sb_len && (st = broadcast(out, x->sb, x->sb_len)) != GZ_OK)
                return st;
            if ((x->state == GZ_FUND_ST_AWAITING || x->state == GZ_FUND_ST_BROADCAST) && !x->deadline) x->deadline_pending = 1;
        }
        if (x->state != 0 && x->state != GZ_FUND_ST_AWAITING) {
            /* The chain facts come back through these watches (H-1). */
            x->resyncing = 1;
            x->reported = 0;
            if ((st = set_watches(f, x, out)) != GZ_OK) return st;
        }
        x->due = 1;
        if (out->count != before) {
            *more = 1;
            return GZ_OK;
        }
    }
    /* The live-funding guard: every entry not VOID watched again; nothing decided before its facts are back. */
    while (f->resume_at < GZ_FUND_MAX_FACTORIES + GZ_FUND_MAX_GUARDED) {
        gz_fund_guard_t *g = &f->guard[f->resume_at++ - GZ_FUND_MAX_FACTORIES];
        size_t before = out->count;
        if (!g->used || g->state == GZ_FUND_G_VOID) continue;
        g->watching = 0;
        g->conf_known = 0;
        g->synced = 0;
        if ((st = guard_watch(f, g, out)) != GZ_OK) return st;   /* RULE:GUARD_RESUMED */
        if (out->count != before) {
            *more = 1;
            return GZ_OK;
        }
    }
    /* Deadlines need the tip, which the chain gives next; the tick then runs. */
    for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
        if (f->pending[i].used) return arm_tick(f, out, f->cfg.tick_ms);
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (f->fac[i].used) return arm_tick(f, out, f->cfg.tick_ms);
    return GZ_OK;
}

/* ---- the spend-back (14.3) ---------------------------------------------- */

/* Index of the input to spend back: input 0 if it pays the fee and dust,
 * else the largest. */
static uint32_t sb_input(const gz_fund_factory_t *x)
{
    uint32_t best = 0;
    if (x->prev[0].amount > 1000) return 0;
    for (uint32_t i = 1; i < x->n_in; i++)
        if (x->prev[i].amount > x->prev[best].amount) best = i;
    return best;
}

/* Builds the spend-back at `level`: 0 the ordinary rate (nothing to
 * replace), 1 the smallest fee that replaces the funding with the
 * increment of Core 29.1, 2 the same with the increment of 28.x and 29.0.
 * 1 on success, 0 if the wallet failed or returned something else. */
static int make_spend_back(gz_fund_t *f, gz_fund_factory_t *x, int level)
{
    /* the ordinary rate is the engine's own, never the journal's (F1, the
     * boundary review of PR 101) */
    int replace = level > 0 && x->signed_len;
    uint64_t inc = level == 2 ? f->cfg.incremental_high : f->cfg.incremental;
    uint8_t tx[GZ_FUND_MAX_SPEND_BACK];   /* x->sb is kept until the new one is whole */
    size_t len = 0, base;
    uint64_t vsize, fee, need, pf = 0, pv = 0;
    uint32_t idx = sb_input(x);
    if (replace && x->signed_len) {
        pf = funding_fee(x);
        if (!gz_fund_tx_vsize(x->signed_tx, x->signed_len, &pv, NULL)) return 0;
    }
    /* A first guess at the size of a one-in, one-out key-path spend. */
    fee = replace ? gz_fund_replace_fee(pf, pv, 111, inc) : gz_fund_fee(f->cfg.feerate, 111);
    for (int round = 0; round < 3; round++) {
        if (fee == UINT64_MAX || fee >= x->prev[idx].amount) return 0;
        if (!f->cfg.wallet.spend_back(f->cfg.wallet.ctx, x->funding.txid, idx, fee, tx, GZ_FUND_MAX_SPEND_BACK, &len) ||
            len > GZ_FUND_MAX_SPEND_BACK || !gz_fund_tx_vsize(tx, len, &vsize, &base))
            return 0;
        need = replace ? gz_fund_replace_fee(pf, pv, vsize, inc) : gz_fund_fee(f->cfg.feerate, vsize);
        if (need == fee) break;
        fee = need;
        if (round == 2) return 0;
    }
    /* The ceiling: never above the top of the ladder, level 2 on this size
     * (signer.md's "ceiling x vsize" would refuse level 2; review B, M-3). */
    if (fee > (replace ? gz_fund_replace_fee(pf, pv, vsize, f->cfg.incremental_high) : gz_fund_fee(f->cfg.feerate, vsize)))
        return 0;
    /* What the wallet made: one input, the chosen outpoint, one output that
     * does not pay the factory, and exactly the fee asked. */
    {
        gz_tx_info_t info;
        const uint8_t *op, *scr;
        size_t sl, n;
        uint32_t seq;
        uint64_t amt;
        gz_tx_info_t finfo;
        const uint8_t *fop;
        if (!gz_fund_tx_strip(tx, len, f->work, sizeof f->work, &n) || !gz_tx_parse(f->work, n, &info)) return 0;
        if (info.n_in != 1 || info.n_out != 1) return 0;
        if (!gz_tx_input(f->work, n, &info, 0, &op, &sl, &seq) || sl != 0) return 0;
        if (!gz_tx_parse(x->tx, x->tx_len, &finfo) || !gz_tx_input(x->tx, x->tx_len, &finfo, idx, &fop, &sl, &seq) ||
            memcmp(op, fop, 36) != 0)
            return 0;
        if (!gz_tx_output(f->work, n, &info, 0, &amt, &scr, &sl)) return 0;
        if (sl == 34 && memcmp(scr, x->script, 34) == 0) return 0;
        if (amt + fee != x->prev[idx].amount) return 0;
        gz_tx_txid(f->work, n, x->sb_txid);
    }
    memcpy(x->sb, tx, len);
    x->sb_len = len;
    x->sb_fee = fee;
    x->sb_index = idx;
    x->sb_escalated = replace ? level : 0;
    return 1;
}

/* ---- the tick ----------------------------------------------------------- */

static gz_status_t report(gz_fund_t *f, gz_fund_factory_t *x, gz_fund_report_kind_t kind, gz_action_list_t *out)
{
    gz_fund_report_t r;
    CLEAR(&r);
    r.kind = kind;
    r.host = f->cfg.host;
    memcpy(r.scope, x->scope, 32);
    r.funding = x->funding;
    r.cancel_reason = (kind == GZ_FUND_R_DEAD || kind == GZ_FUND_R_ABANDONED) ? GZ_FUND_CANCEL_FUNDING : 0;
    r.why = kind == GZ_FUND_R_NOT_LIVE ? x->nl_why : 0;
    r.height = f->tip;
    return f->cfg.hooks.report(f->cfg.hooks.ctx, &r, out);
}

/* The funding txid is buried. */
static int buried(const gz_fund_t *f, const gz_fund_factory_t *x)
{
    return x->conf >= depth_of(f, x);
}

/* Host: buried by its deadline (a burial after it is funded late, M3). */
static int buried_in_time(const gz_fund_t *f, const gz_fund_factory_t *x)
{
    if (!buried(f, x)) return 0;
    return x->deadline_pending || x->conf_height + depth_of(f, x) - 1 <= x->deadline;
}

/* After a start, have the chain facts come back (review B of PR 56, H-1)?
 * Only when the chain view has answered every watch of the factory set at
 * this start (GZ_CHAIN_WATCH_SYNCED): what it found came just before. No
 * count of tips stands in for it: a block can come before the answers. */
static int facts_back(const gz_fund_t *f, gz_fund_factory_t *x)
{
    unsigned all;
    if (!f->tip_synced) return 0;   /* the answers for this tip are not all in (integration B12) */
    if (x->pending) {
        /* A watch of this factory has its answer put off: it alone waits,
         * up to GZ_FUND_PENDING_GRACE blocks past its deadline or past the
         * tip at which the watch went pending, whichever is later (a node
         * back after a long absence gets the whole grace: review of PR 72,
         * P-1), then fails closed as for a failed watch. */
        uint32_t from = x->pending_tip > x->deadline ? x->pending_tip : x->deadline;   /* P-1 */
        if (!(f->tip_known && !x->deadline_pending && f->tip > from + GZ_FUND_PENDING_GRACE)) return 0;
        x->failed |= x->pending;
        x->reported |= x->pending;
        x->pending = 0;
    }
    if (!x->resyncing) return 1;
    all = (2u << (n_watch(f, x) - 1)) - 1u;
    if ((x->reported & all) == all) x->resyncing = 0;
    return !x->resyncing;
}

/* The funding or a spend of a watched input has a confirmation: no new fee
 * level, nothing sent again (review A of PR 56, L10). */
static int sb_settled(const gz_fund_factory_t *x)
{
    if (x->conf > 0) return 1;
    for (size_t k = 0; k < GZ_FUND_WATCH_INPUTS && k < x->n_in; k++)
        if (x->spender_known[k] && x->spender_conf[k] > 0) return 1;
    return 0;
}

/* Watched input k spent by another transaction, buried. */
static int input_dead(const gz_fund_t *f, const gz_fund_factory_t *x, size_t *which)
{
    for (size_t k = 0; k < GZ_FUND_WATCH_INPUTS && k < x->n_in; k++) {
        if (!x->spender_known[k] || x->spender_conf[k] < depth_of(f, x)) continue;
        if (gz_tree_c4d_dead(x->tx, x->tx_len, x->ins[k], x->spender[k])) {
            if (which) *which = k;
            return 1;
        }
    }
    return 0;
}

/* ---- the live-funding guard (spec/exit.md C-8, C-9; register row 232) -------- */

enum { G_SCOPE = 2, G_FUNDING = 4, G_STATE = 6, G_INS = 8, G_DEPTH = 10, G_TIP = 12, G_LOST = 14 };
static const uint8_t guard_fields[] = { G_SCOPE, G_FUNDING, G_STATE, G_INS, G_DEPTH, G_TIP, G_LOST };

/* Is this watch held by a guard entry other than `skip`? */
static int guard_holds(const gz_fund_t *f, const gz_fund_guard_t *skip, int is_tx, const uint8_t key[36])
{
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        const gz_fund_guard_t *g = &f->guard[i];
        if (!g->used || g == skip || !g->watching) continue;
        if (is_tx && memcmp(g->funding.txid, key, 32) == 0) return 1;
        for (size_t k = 0; !is_tx && k < g->n_in; k++)
            if (memcmp(g->ins[k], key, 36) == 0) return 1;
    }
    return 0;
}

static gz_fund_guard_t *guard_find(gz_fund_t *f, const uint8_t scope[32], const gz_outpoint_t *o)
{
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        gz_fund_guard_t *g = &f->guard[i];
        if (g->used && memcmp(g->scope, scope, 32) == 0 && memcmp(g->funding.txid, o->txid, 32) == 0 &&
            g->funding.vout == o->vout)
            return g;
    }
    return NULL;
}

static gz_fund_stopped_t *stopped_find(gz_fund_t *f, const uint8_t scope[32], const gz_outpoint_t *o)
{
    for (size_t i = 0; i < GZ_FUND_MAX_STOPPED; i++) {
        gz_fund_stopped_t *z = &f->stopped[i];
        if (z->used && memcmp(z->scope, scope, 32) == 0 && memcmp(z->funding.txid, o->txid, 32) == 0 &&
            z->funding.vout == o->vout)
            return z;
    }
    return NULL;
}

/* A factory stopped for good, out of the guard's table (no watches): NULL when the list is full. */
static gz_fund_stopped_t *stopped_add(gz_fund_t *f, uint8_t state, const uint8_t scope[32], const gz_outpoint_t *o,
                                      uint64_t lost)
{
    for (size_t i = 0; i < GZ_FUND_MAX_STOPPED; i++) {
        gz_fund_stopped_t *z = &f->stopped[i];
        if (z->used) continue;
        z->used = 1;
        z->state = state;
        memcpy(z->scope, scope, 32);
        z->funding = *o;
        z->lost = lost;
        return z;
    }
    return NULL;
}

/* How bad a word is: of several for one scope (an older attempt, then another) the worst stands. */
static int guard_rank(int state)
{
    switch (state) {
    case GZ_FUND_G_VOID: return 4;
    case GZ_FUND_G_UNGUARDED: return 3;
    case GZ_FUND_G_REORGED: return 2;
    case GZ_FUND_G_LIVE: return 1;
    default: return 0;
    }
}

int gz_fund_guard_state(const gz_fund_t *f, const uint8_t scope[32], gz_outpoint_t *funding)
{
    int best = 0;
    if (!f || !scope) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        const gz_fund_guard_t *g = &f->guard[i];
        if (!g->used || memcmp(g->scope, scope, 32) != 0) continue;
        if (guard_rank(g->state) > guard_rank(best)) {                    /* RULE:GUARD_WORST_WORD */
            best = g->state;
            if (funding) *funding = g->funding;
        }
    }
    for (size_t i = 0; i < GZ_FUND_MAX_STOPPED; i++) {
        const gz_fund_stopped_t *z = &f->stopped[i];
        if (!z->used || memcmp(z->scope, scope, 32) != 0) continue;
        if (guard_rank(z->state) > guard_rank(best)) {
            best = z->state;
            if (funding) *funding = z->funding;
        }
    }
    return best;
}

int gz_fund_guard_answered(const gz_fund_t *f, const uint8_t scope[32])
{
    if (!f || !scope) return 1;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        const gz_fund_guard_t *g = &f->guard[i];
        if (g->used && g->state == GZ_FUND_G_LIVE && !g->conf_known && memcmp(g->scope, scope, 32) == 0)
            return 0;                                                     /* RULE:GUARD_UNANSWERED_WAITS */
    }
    return 1;
}

int gz_fund_guard_void_at(const gz_fund_t *f, size_t i, uint8_t scope[32])
{
    size_t n = 0;
    if (!f || !scope) return 0;
    for (size_t k = 0; k < GZ_FUND_MAX_STOPPED; k++)
        if (f->stopped[k].used && f->stopped[k].state == GZ_FUND_G_VOID && n++ == i) {
            memcpy(scope, f->stopped[k].scope, 32);
            return 1;
        }
    for (size_t k = 0; k < GZ_FUND_MAX_GUARDED; k++)   /* a VOID kept in the table (the list was full) */
        if (f->guard[k].used && f->guard[k].state == GZ_FUND_G_VOID && n++ == i) {
            memcpy(scope, f->guard[k].scope, 32);
            return 1;
        }
    return 0;
}

/* The guard's watches, each at the factory's burial depth; counted only where nothing else holds the key. */
static gz_status_t guard_watch(gz_fund_t *f, gz_fund_guard_t *g, gz_action_list_t *out)
{
    gz_action_t a;
    gz_status_t st;
    uint8_t key[36];
    size_t extra = 0;
    if (g->watching) return GZ_OK;
    memset(key, 0, 36);
    memcpy(key, g->funding.txid, 32);
    int tx_held = held_elsewhere(f, NULL, 1, key);
    int in_held[GZ_FUND_WATCH_INPUTS] = {0};
    if (!tx_held) extra++;
    for (size_t k = 0; k < g->n_in; k++) {
        in_held[k] = held_elsewhere(f, NULL, 0, g->ins[k]);
        for (size_t j = 0; j < k; j++) in_held[k] |= memcmp(g->ins[j], g->ins[k], 36) == 0;
        if (!in_held[k]) extra++;
    }
    if (f->n_watches + extra > GZ_FUND_MAX_WATCHES) return GZ_ERR_BUG;
    if (!tx_held) {
        CLEAR(&a);
        a.kind = GZ_ACTION_WATCH_TX;
        memcpy(a.u.watch_tx.txid, g->funding.txid, 32);
        a.u.watch_tx.depth = g->depth;
        if ((st = add(out, &a)) != GZ_OK) return st;
    }
    for (size_t k = 0; k < g->n_in; k++) {
        if (in_held[k]) continue;
        CLEAR(&a);
        a.kind = GZ_ACTION_WATCH_OUTPOINT;
        outpoint_of(g->ins[k], &a.u.watch_outpoint.outpoint);
        a.u.watch_outpoint.depth = g->depth;
        if ((st = add(out, &a)) != GZ_OK) return st;
    }
    f->n_watches += extra;
    g->watching = 1;
    return GZ_OK;
}

/* The guard lets go of its watches (VOID or FINAL): those nothing else holds are given back. */
static void guard_unwatch(gz_fund_t *f, gz_fund_guard_t *g)
{
    uint8_t key[36];
    gz_outpoint_t o;
    if (!g->watching) return;
    g->watching = 0;
    memset(key, 0, 36);
    memcpy(key, g->funding.txid, 32);
    if (!held_elsewhere(f, NULL, 1, key)) {
        memcpy(o.txid, g->funding.txid, 32);
        o.vout = 0;
        unwatch_out(f, 1, &o);
        f->n_watches--;
    }
    for (size_t k = 0; k < g->n_in; k++) {
        int dup = 0;
        for (size_t j = 0; j < k; j++) dup |= memcmp(g->ins[j], g->ins[k], 36) == 0;
        if (dup || held_elsewhere(f, NULL, 0, g->ins[k])) continue;
        outpoint_of(g->ins[k], &o);
        unwatch_out(f, 0, &o);
        f->n_watches--;
    }
}

static gz_status_t guard_enc(const gz_fund_t *f, const gz_fund_guard_t *g, uint8_t state, uint8_t *buf, size_t cap,
                             gz_record_t *r)
{
    enc_t e = { buf, cap, 0, GZ_OK };
    uint8_t op[36], ins[36 * GZ_FUND_WATCH_INPUTS];
    memcpy(op, g->funding.txid, 32);
    gz_put_u32(op + 32, g->funding.vout);
    for (size_t k = 0; k < g->n_in; k++) memcpy(ins + 36 * k, g->ins[k], 36);
    put(&e, G_SCOPE, g->scope, 32);
    put(&e, G_FUNDING, op, 36);
    put_u8(&e, G_STATE, state);
    put(&e, G_INS, ins, 36 * g->n_in);
    put_u32(&e, G_DEPTH, g->depth);
    put_u32(&e, G_TIP, f->tip);
    if (state == GZ_FUND_G_VOID) put_u64(&e, G_LOST, g->lost);
    if (e.st != GZ_OK) return e.st;
    r->type = GZ_FUND_REC_GUARD;
    r->bytes.data = buf;
    r->bytes.len = e.at;
    return GZ_OK;
}

static gz_status_t guard_save(gz_fund_t *f, const gz_fund_guard_t *g, uint8_t state, gz_action_list_t *out)
{
    gz_record_t r;
    gz_status_t st;
    if ((st = guard_enc(f, g, state, f->scratch, sizeof f->scratch, &r)) != GZ_OK) return st;
    return save(out, &r, 1);
}

static gz_status_t guard_report(gz_fund_t *f, const gz_fund_guard_t *g, gz_fund_report_kind_t kind, gz_action_list_t *out)
{
    gz_fund_report_t r;
    CLEAR(&r);
    r.kind = kind;
    r.host = f->cfg.host;
    memcpy(r.scope, g->scope, 32);
    r.funding = g->funding;
    r.height = f->tip;
    r.lost = kind == GZ_FUND_R_VOID ? g->lost : 0;
    return f->cfg.hooks.report(f->cfg.hooks.ctx, &r, out);
}

/* A guard entry's place: a free one, else the LIVE entry buried longest ago, made FINAL now (a REORGANISED or VOID
 * entry is never let go: its payments stay stopped). NULL when every entry is REORGANISED or VOID. The same choice
 * at a load, which reads the FINAL record saved here first. */
static gz_fund_guard_t *guard_room(gz_fund_t *f, gz_fund_guard_t **evict)
{
    gz_fund_guard_t *pick = NULL;
    *evict = NULL;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++)
        if (!f->guard[i].used) return &f->guard[i];
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        gz_fund_guard_t *g = &f->guard[i];
        if (g->state != GZ_FUND_G_LIVE) continue;
        if (!pick || g->seq < pick->seq) pick = g;
    }
    *evict = pick;
    return pick;
}

static gz_status_t guard_final(gz_fund_t *f, gz_fund_guard_t *g, gz_action_list_t *out)
{
    gz_status_t st;
    if ((st = guard_save(f, g, GZ_FUND_G_FINAL, out)) != GZ_OK) return st;
    guard_unwatch(f, g);
    CLEAR(g);
    return GZ_OK;
}

/* At Live (on time or late; both roles): the factory's entry (*armed), which the live status's save carries
 * (save_status_g: one batch); an entry let go for room has its FINAL saved first. Its watches are taken after the
 * report (end_with), so that nothing comes between the live status and the saves the report makes (the exit plan's:
 * one batch, journal.md 9.1), and before the factory lets go of its own (finish). */
static gz_status_t guard_arm(gz_fund_t *f, gz_fund_factory_t *x, gz_action_list_t *out, gz_fund_guard_t **armed,
                             uint8_t *gstate)
{
    gz_fund_guard_t *g, *evict;
    gz_status_t st;
    *armed = NULL;
    *gstate = GZ_FUND_G_LIVE;
    if (guard_find(f, x->scope, &x->funding) || stopped_find(f, x->scope, &x->funding)) return GZ_OK;
    if (!(g = guard_room(f, &evict))) {
        /* every entry stopped: this factory's payments stop for good (fail closed), saved UNGUARDED in the live
         * status's batch; only with that list full too is it let go, counted and said */
        if (!stopped_add(f, GZ_FUND_G_UNGUARDED, x->scope, &x->funding, 0)) {   /* RULE:GUARD_FULL_STOPS */
            f->guard_lost++;
            return log_note(f, out, "funding-guard-full", x->scope);
        }
        g = &f->guard_tmp;
        CLEAR(g);
        memcpy(g->scope, x->scope, 32);
        g->funding = x->funding;
        g->n_in = n_watch(f, x) - 1;
        for (size_t k = 0; k < g->n_in; k++) memcpy(g->ins[k], x->ins[k], 36);
        g->depth = depth_of(f, x);
        *armed = g;
        *gstate = GZ_FUND_G_UNGUARDED;
        return log_note(f, out, "funding-guard-full payments=stopped", x->scope);
    }
    if (evict && (st = guard_final(f, evict, out)) != GZ_OK) return st;
    CLEAR(g);
    g->used = 1;
    g->state = GZ_FUND_G_LIVE;
    g->seq = ++f->guard_seq;
    memcpy(g->scope, x->scope, 32);
    g->funding = x->funding;
    g->n_in = n_watch(f, x) - 1;
    for (size_t k = 0; k < g->n_in; k++) {
        memcpy(g->ins[k], x->ins[k], 36);
        if (x->spender_known[k]) {
            memcpy(g->spender[k], x->spender[k], 32);
            g->spender_conf[k] = x->spender_conf[k];
            g->spender_known[k] = 1;
        }
    }
    g->depth = depth_of(f, x);
    g->conf = x->conf;
    g->conf_height = x->conf_height;
    g->conf_known = 1;
    g->synced = 1u | ((2u << g->n_in) - 2u);
    *armed = g;
    return GZ_OK;
}

/* What the guard's facts say, once known. */
static int guard_void(const gz_fund_guard_t *g)
{
    if (!g->conf_known || g->conf != 0) return 0;                        /* RULE:VOID_FUNDING_UNCONFIRMED */
    for (size_t k = 0; k < g->n_in; k++)
        if (g->spender_known[k] && memcmp(g->spender[k], g->funding.txid, 32) != 0 &&
            g->spender_conf[k] >= g->depth)                              /* RULE:VOID_SPEND_BURIED */
            return 1;
    return 0;
}

/* One guard entry's change, if one is due: *did 1 when something was done. */
static gz_status_t guard_step(gz_fund_t *f, gz_fund_guard_t *g, gz_action_list_t *out, int *did)
{
    gz_status_t st;
    *did = 1;
    if (g->state == GZ_FUND_G_VOID || !g->watching) { *did = 0; return GZ_OK; }
    if (guard_void(g)) {
        g->lost = f->cfg.hooks.lost ? f->cfg.hooks.lost(f->cfg.hooks.ctx, g->scope) : 0;
        if ((st = guard_save(f, g, GZ_FUND_G_VOID, out)) != GZ_OK) return st;
        g->state = GZ_FUND_G_VOID;
        guard_unwatch(f, g);
        if ((st = guard_report(f, g, GZ_FUND_R_VOID, out)) != GZ_OK) return st;   /* RULE:VOID_FUNDING */
        /* no watches left: kept in the stopped list, its place in the table freed (the same at a load) */
        if (stopped_add(f, GZ_FUND_G_VOID, g->scope, &g->funding, g->lost)) CLEAR(g);   /* RULE:VOID_FREES_ENTRY */
        return GZ_OK;
    }
    if (!g->conf_known) { *did = 0; return GZ_OK; }                      /* after a start: the facts first */
    if (g->state == GZ_FUND_G_LIVE && g->conf < g->depth) {             /* RULE:REORG_STOPS */
        if ((st = guard_save(f, g, GZ_FUND_G_REORGED, out)) != GZ_OK) return st;
        g->state = GZ_FUND_G_REORGED;
        return guard_report(f, g, GZ_FUND_R_REORGED, out);
    }
    if (g->state == GZ_FUND_G_REORGED && g->conf >= g->depth) {         /* RULE:REBURIED_RESUMES */
        if ((st = guard_save(f, g, GZ_FUND_G_LIVE, out)) != GZ_OK) return st;
        g->state = GZ_FUND_G_LIVE;
        return guard_report(f, g, GZ_FUND_R_REBURIED, out);
    }
    if (g->state == GZ_FUND_G_LIVE && g->conf_height && f->tip_known &&
        f->tip + 1u >= g->conf_height + GZ_FUND_GUARD_FINAL)              /* RULE:GUARD_FINAL */
        return guard_final(f, g, out);
    *did = 0;
    return GZ_OK;
}

static void guard_event(gz_fund_t *f, const gz_chain_event_t *c)
{
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        gz_fund_guard_t *g = &f->guard[i];
        unsigned which = 0;
        if (!g->used || !g->watching) continue;
        if (c->kind == GZ_CHAIN_NEW_TIP || c->kind == GZ_CHAIN_TIP_SYNCED) g->due = 1;
        if ((c->kind == GZ_CHAIN_TX_CONFIRMED || c->kind == GZ_CHAIN_TX_UNCONFIRMED ||
             ((c->kind == GZ_CHAIN_WATCH_SYNCED || c->kind == GZ_CHAIN_WATCH_FAILED) && c->is_tx)) &&
            memcmp(c->txid, g->funding.txid, 32) == 0)
            which |= 1u;
        for (size_t k = 0; k < g->n_in; k++) {
            gz_outpoint_t o;
            outpoint_of(g->ins[k], &o);
            if ((c->kind == GZ_CHAIN_OUTPOINT_SPENT || c->kind == GZ_CHAIN_OUTPOINT_UNSPENT ||
                 ((c->kind == GZ_CHAIN_WATCH_SYNCED || c->kind == GZ_CHAIN_WATCH_FAILED) && !c->is_tx)) &&
                memcmp(o.txid, c->outpoint.txid, 32) == 0 && o.vout == c->outpoint.vout)
                which |= 2u << k;
        }
        if (!which) continue;
        g->due = 1;
        if (c->kind == GZ_CHAIN_TX_CONFIRMED && c->confirmations > 0) {
            g->conf = c->confirmations;
            g->conf_height = c->height;
            g->conf_known = 1;
        } else if (c->kind == GZ_CHAIN_TX_CONFIRMED || c->kind == GZ_CHAIN_TX_UNCONFIRMED) {
            g->conf = 0;                                                  /* reorganised away */
            g->conf_height = 0;
            g->conf_known = 1;
        } else if (c->kind == GZ_CHAIN_OUTPOINT_SPENT) {
            for (size_t k = 0; k < g->n_in; k++)
                if (which & (2u << k)) {
                    memcpy(g->spender[k], c->txid, 32);
                    g->spender_conf[k] = c->confirmations;
                    g->spender_known[k] = 1;
                }
        } else if (c->kind == GZ_CHAIN_OUTPOINT_UNSPENT) {
            for (size_t k = 0; k < g->n_in; k++)
                if ((which & (2u << k)) && g->spender_known[k] && memcmp(g->spender[k], c->txid, 32) == 0) {
                    g->spender_known[k] = 0;
                    g->spender_conf[k] = 0;
                }
        } else if (c->kind == GZ_CHAIN_WATCH_FAILED && (which & 1u)) {
            /* the funding's watch can never be answered: payments stop (fail closed), never VOID */
            g->conf = 0;                                                  /* RULE:GUARD_FAILED_STOPS */
            g->conf_height = 0;
            g->conf_known = 1;
            g->synced |= which;
        } else if (c->kind == GZ_CHAIN_WATCH_SYNCED || c->kind == GZ_CHAIN_WATCH_FAILED) {
            /* answered: a txid not reported before its answer is not confirmed (after a start) */
            if ((which & 1u) && !(g->synced & 1u) && !g->conf_known) {
                g->conf = 0;
                g->conf_height = 0;
                g->conf_known = 1;
            }
            g->synced |= which;
        }
    }
}

static gz_status_t guard_tick(gz_fund_t *f, gz_action_list_t *out, int *did)
{
    gz_status_t st;
    *did = 0;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        gz_fund_guard_t *g = &f->guard[i];
        if (!g->used || !g->due) continue;
        g->due = 0;
        if ((st = guard_step(f, g, out, did)) != GZ_OK) return st;
        if (*did) {
            if (g->used) g->due = 1;   /* one change per tick (8.3): it may have more due */
            return GZ_OK;
        }
    }
    return GZ_OK;
}

/* funding_guard read back: the same entries, by the same choice of place. */
static gz_status_t load_guard(gz_fund_t *f, gz_bytes_t s)
{
    gz_bytes_t sc, fo, stv, ins, dp, tp, lo;
    gz_outpoint_t o;
    gz_fund_guard_t *g, *evict;
    int present;
    if (!fields_ok(s, guard_fields, sizeof guard_fields)) return GZ_ERR_CORRUPT;
    if (!field(s, G_SCOPE, 32, 0, &sc) || !field(s, G_FUNDING, 36, 0, &fo) || !field(s, G_STATE, 1, 0, &stv) ||
        !field(s, G_INS, 0, 36 * GZ_FUND_WATCH_INPUTS, &ins) || !field(s, G_DEPTH, 4, 0, &dp) ||
        !field(s, G_TIP, 4, 0, &tp) || !opt_field(s, G_LOST, 8, &lo, &present))
        return GZ_ERR_CORRUPT;
    if (ins.len == 0 || ins.len % 36 != 0 || gz_get_u32(dp.data) == 0) return GZ_ERR_CORRUPT;
    if (present != (stv.data[0] == GZ_FUND_G_VOID)) return GZ_ERR_CORRUPT;   /* the loss with VOID alone */
    outpoint_of(fo.data, &o);
    g = guard_find(f, sc.data, &o);
    switch (stv.data[0]) {
    case GZ_FUND_G_LIVE:
        if (stopped_find(f, sc.data, &o)) return GZ_ERR_CORRUPT;      /* stopped for good: never LIVE again */
        if (g) {
            if (g->state != GZ_FUND_G_REORGED) return GZ_ERR_CORRUPT;   /* buried again: only from REORGANISED */
            g->state = GZ_FUND_G_LIVE;
            return GZ_OK;
        }
        if (!(g = guard_room(f, &evict))) {   /* fail closed, as at Live (RULE:GUARD_FULL_STOPS) */
            if (!stopped_add(f, GZ_FUND_G_UNGUARDED, sc.data, &o, 0)) f->guard_lost++;
            return GZ_OK;
        }
        if (evict) return GZ_ERR_CORRUPT;   /* live saved the FINAL of the entry it let go first */
        CLEAR(g);
        g->used = 1;
        g->state = GZ_FUND_G_LIVE;
        g->seq = ++f->guard_seq;
        memcpy(g->scope, sc.data, 32);
        g->funding = o;
        g->n_in = ins.len / 36;
        for (size_t k = 0; k < g->n_in; k++) memcpy(g->ins[k], ins.data + 36 * k, 36);
        g->depth = gz_get_u32(dp.data);
        return GZ_OK;
    case GZ_FUND_G_REORGED:
        if (!g || g->state != GZ_FUND_G_LIVE) return GZ_ERR_CORRUPT;
        g->state = GZ_FUND_G_REORGED;
        return GZ_OK;
    case GZ_FUND_G_VOID:
        if (!g || g->state == GZ_FUND_G_VOID) return GZ_ERR_CORRUPT;
        g->state = GZ_FUND_G_VOID;
        g->lost = gz_get_u64(lo.data);
        if (stopped_add(f, GZ_FUND_G_VOID, g->scope, &g->funding, g->lost)) CLEAR(g);
        return GZ_OK;
    case GZ_FUND_G_UNGUARDED:
        if (g || stopped_find(f, sc.data, &o)) return GZ_ERR_CORRUPT;  /* saved only for a factory with no entry */
        if (!stopped_add(f, GZ_FUND_G_UNGUARDED, sc.data, &o, 0)) f->guard_lost++;
        return GZ_OK;
    case GZ_FUND_G_FINAL:
        if (!g || g->state != GZ_FUND_G_LIVE) return GZ_ERR_CORRUPT;
        CLEAR(g);
        return GZ_OK;
    default:
        return GZ_ERR_CORRUPT;
    }
}

static gz_status_t end_with(gz_fund_t *f, gz_fund_factory_t *x, int state, int kind, gz_action_list_t *out)
{
    gz_status_t st;
    gz_fund_guard_t *armed = NULL;
    uint8_t gstate = GZ_FUND_G_LIVE;
    /* Live: guarded from now on (spec/exit.md C-9), before the factory lets go of its watches; the guard's entry in
     * the save of the live status (journal.md 9.1) */
    if ((state == GZ_FUND_ST_LIVE || state == GZ_FUND_ST_LIVE_LATE) && (st = guard_arm(f, x, out, &armed, &gstate)) != GZ_OK)
        return st;                                                       /* RULE:GUARD_AT_LIVE */
    if ((st = save_status_g(f, x, state, 0, armed, gstate, out)) != GZ_OK) return st;
    if (gstate != GZ_FUND_G_LIVE) armed = NULL;                          /* UNGUARDED: nothing to watch */
    if (kind && (st = report(f, x, (gz_fund_report_kind_t)kind, out)) != GZ_OK) return st;
    if (armed && (st = guard_watch(f, armed, out)) != GZ_OK) return st;   /* RULE:GUARD_WATCH_AFTER_REPORT */
    finish(f, x, state);
    return GZ_OK;
}

/* Abandon (host): the status with the spend-back, the report, then the
 * spend-back's broadcast. */
static gz_status_t host_abandon(gz_fund_t *f, gz_fund_factory_t *x, gz_action_list_t *out)
{
    gz_status_t st;
    int was_signed = x->state == GZ_FUND_ST_BROADCAST;
    int late = buried(f, x);   /* buried after the deadline: funded late, nothing to spend back */
    int no_sb = x->failed != 0;   /* a watch never answered: no spend-back of what it watched (G-1) */
    int ok = late || no_sb ? 0 : make_spend_back(f, x, was_signed && x->seen ? 1 : 0);
    if (!ok) x->sb_len = 0;
    if ((st = save_status(f, x, GZ_FUND_ST_ABANDONED, 0, out)) != GZ_OK) return st;
    x->state = GZ_FUND_ST_ABANDONED;
    if ((st = report(f, x, GZ_FUND_R_ABANDONED, out)) != GZ_OK) return st;
    if (!was_signed && (st = attention(f, out, x->scope, 1)) != GZ_OK) return st;
    if (late) return GZ_OK;   /* the next tick: funded late */
    if (no_sb) return log_note(f, out, "funding-watch-failed", x->scope);
    if (!ok) return log_note(f, out, "funding-spend-back-failed", x->scope);
    if ((st = broadcast(out, x->sb, x->sb_len)) != GZ_OK) return st;
    return set_watches(f, x, out);
}

/* One factory's change, if one is due: 1 if something was done. */
static gz_status_t step_host(gz_fund_t *f, gz_fund_factory_t *x, gz_action_list_t *out, int *did)
{
    size_t k;
    *did = 1;
    if (x->deadline_pending && f->tip_known && (x->state == GZ_FUND_ST_AWAITING || x->state == GZ_FUND_ST_BROADCAST)) {
        /* No tip was known at the outcome: the deadline from the first one, saved. */
        set_deadline(f, x);
        return save_status(f, x, x->state, 0, out);
    }
    switch (x->state) {
    case GZ_FUND_ST_BROADCAST:
        if (buried_in_time(f, x)) return end_with(f, x, GZ_FUND_ST_LIVE, GZ_FUND_R_LIVE, out);
        if (input_dead(f, x, &k)) return end_with(f, x, GZ_FUND_ST_DEAD, GZ_FUND_R_DEAD, out);
        if (!x->deadline_pending && f->tip_known && f->tip > x->deadline && facts_back(f, x)) return host_abandon(f, x, out);
        if (x->failed && f->tip_known && facts_back(f, x)) return host_abandon(f, x, out);   /* fails closed (G-1) */
        if (x->rebroadcast) {
            x->rebroadcast = 0;
            return broadcast(out, x->signed_tx, x->signed_len);
        }
        break;
    case GZ_FUND_ST_AWAITING:
        if (!x->deadline_pending && f->tip_known && f->tip > x->deadline && facts_back(f, x)) return host_abandon(f, x, out);
        if (x->failed && f->tip_known && facts_back(f, x)) return host_abandon(f, x, out);   /* fails closed (G-1) */
        break;
    case GZ_FUND_ST_ABANDONED:
        if (buried(f, x)) return end_with(f, x, GZ_FUND_ST_LIVE_LATE, GZ_FUND_R_FUNDED_LATE, out);
        if (input_dead(f, x, &k)) return end_with(f, x, GZ_FUND_ST_DEAD, 0, out);
        if (sb_settled(x)) break;   /* mined: no new level, no re-broadcast */
        if (x->failed) break;       /* a watch never answered: no spend-back, ever (G-1) */
        if (!facts_back(f, x)) {   /* after a start: the facts first (H-1); what is pending waits */
            *did = 0;
            return GZ_OK;
        }
        if (x->escalate || (x->rebroadcast && !x->sb_len)) {
            /* Refused, or not made at the deadline: one level up, at most
             * the higher increment. A funding never signed has nothing to
             * replace. */
            int level = x->sb_len ? x->sb_escalated + 1 : (x->seen ? 1 : 0);
            gz_status_t st;
            x->escalate = 0;
            x->rebroadcast = 0;
            if ((x->sb_len && !x->signed_len) || level > 2) break;
            if (!make_spend_back(f, x, level)) break;
            if ((st = save_status(f, x, GZ_FUND_ST_ABANDONED, 0, out)) != GZ_OK) return st;
            if ((st = broadcast(out, x->sb, x->sb_len)) != GZ_OK) return st;
            return set_watches(f, x, out);
        }
        if (x->rebroadcast && x->sb_len) {
            x->rebroadcast = 0;
            return broadcast(out, x->sb, x->sb_len);
        }
        break;
    default:
        break;
    }
    x->rebroadcast = 0;
    x->escalate = 0;
    *did = 0;
    return GZ_OK;
}

static gz_status_t step_member(gz_fund_t *f, gz_fund_factory_t *x, gz_action_list_t *out, int *did)
{
    gz_tree_c11_in_t c;
    gz_tree_conditions_t cond;
    gz_c11_t v;
    int closed;
    *did = 1;
    if (input_dead(f, x, NULL)) return end_with(f, x, GZ_FUND_ST_DEAD, GZ_FUND_R_DEAD, out);
    if (!f->tip_known) {
        *did = 0;
        return GZ_OK;
    }
    CLEAR(&cond);
    cond.exit = x->exit;
    cond.funding_deadline_blocks = x->deadline_blocks;
    CLEAR(&c);
    c.tip = f->tip;
    c.ack_tip = x->ack_tip;
    c.cond = &cond;
    c.seen = x->conf > 0;
    c.seen_amount = x->amount;   /* the txid commits to its outputs: the held transaction's */
    c.seen_script = x->script;
    c.seen_script_len = 34;
    c.confirmations = x->conf;
    c.buried_at = x->conf_height + depth_of(f, x) - 1;
    c.funding_amount = x->amount;
    c.funding_script = x->script;
    c.holds_whole_tree = x->whole_tree;
    c.end_height = x->end_height;
    c.own_depth = x->own_depth;
    v = gz_tree_c11(&c);
    /* One funding output, one tree, ever (safety-rule.md C7): an output on which a creation ended funded, not live
     * makes no factory Live, whichever tree this one has and whenever it is buried (one an earlier version signed and
     * acked included). Told as `late`: the output's burial already ended a creation. Asked also at C11's LIVE, which
     * counts to the member's B, below the engine's depth when that is higher (RULE:MEMBER_DEPTH). */
    closed = buried(f, x) || v == GZ_C11_LIVE ? output_closed(f, &x->funding) : 0;
    /* The records were lost: not Live, and not ended either, since funded, not live is final and this creation may be
     * the output's only one. It stays as it is, followed and never credited, and is judged after a start that has
     * the records whole. */
    if (closed == GZ_FUND_OUTPUT_UNKNOWN) {                                            /* RULE:CLOSED_LOST_WAITS */
        *did = 0;
        return GZ_OK;
    }
    if (closed) {
        x->nl_why = GZ_FUND_NL_LATE;
        return end_with(f, x, GZ_FUND_ST_NOT_LIVE, GZ_FUND_R_NOT_LIVE, out);           /* RULE:CLOSED_NEVER_LIVE */
    }
    if (x->state == GZ_FUND_ST_ABANDONED || (buried(f, x) && c.buried_at > x->deadline)) {
        /* C11's late branch (safety-rule.md C11, section 2; the hostile suite's fund_late): its own funding
         * buried after the deadline is live late only with its seat still open, the whole signed tree held and
         * the time checks passing again at the burial (gz_tree_c11's late branch); otherwise it is funded, not
         * live: terminal, nothing ever credited, the person told. The seat first: a closed seat's creation is
         * never live, whatever else holds. Not buried yet: it stays Abandoned and followed. Also a creation
         * still Acked whose burial came after its deadline (its abandonment not yet decided): late all the same. */
        if (!buried(f, x)) {
            *did = 0;
            return GZ_OK;
        }
        if (!f->cfg.hooks.seat_open || f->cfg.hooks.seat_open(f->cfg.hooks.ctx, x->scope) != 1)
            x->nl_why = GZ_FUND_NL_LEFT;                                                /* RULE:LATE_SEAT_FIRST */
        else if (!x->whole_tree)
            x->nl_why = GZ_FUND_NL_NOT_HELD;                                            /* RULE:LATE_NOT_HELD */
        else if (v != GZ_C11_LIVE)
            x->nl_why = GZ_FUND_NL_LATE;                                                /* RULE:LATE_TIME_CHECK */
        else
            return end_with(f, x, GZ_FUND_ST_LIVE_LATE, GZ_FUND_R_FUNDED_LATE, out);   /* RULE:LATE_LIVE */
        return end_with(f, x, GZ_FUND_ST_NOT_LIVE, GZ_FUND_R_NOT_LIVE, out);           /* RULE:LATE_NOT_LIVE */
    }
    /* A burial after the deadline, seen at the member's B but not yet at the engine's depth (above B,
     * RULE:MEMBER_DEPTH): C11's LIVE here is its late branch's, judged without the seat. A late burial is
     * the late branch's above, the seat first, once buried at the engine's depth; nothing before. */
    if (v == GZ_C11_LIVE && c.buried_at > x->deadline) {                               /* RULE:LATE_AT_DEPTH */
        *did = 0;
        return GZ_OK;
    }
    if (v == GZ_C11_LIVE) return end_with(f, x, GZ_FUND_ST_LIVE, GZ_FUND_R_LIVE, out);
    if ((v == GZ_C11_ABANDONED || x->failed) && x->state == GZ_FUND_ST_ACKED && facts_back(f, x)) {   /* G-1 */
        gz_status_t st;
        if ((st = save_status(f, x, GZ_FUND_ST_ABANDONED, 0, out)) != GZ_OK) return st;
        x->state = GZ_FUND_ST_ABANDONED;
        return report(f, x, GZ_FUND_R_ABANDONED, out);
    }
    *did = 0;
    return GZ_OK;
}

static gz_status_t tick(gz_fund_t *f, gz_action_list_t *out)
{
    gz_status_t st;
    f->tick_armed = 0;
    /* Creations past the table: their deadline only. */
    for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++) {
        if (!f->pending[i].used || !f->tip_known || f->tip <= f->pending[i].deadline) continue;
        gz_fund_factory_t *const tmpp = &f->tmp;
        memset(tmpp, 0, sizeof *tmpp);
        memcpy(tmpp->scope, f->pending[i].scope, 32);
        tmpp->funding = f->pending[i].funding;
        tmpp->deadline = f->pending[i].deadline;
        f->pending[i].used = 0;
        if ((st = save_status(f, tmpp, GZ_FUND_ST_ABANDONED, 0, out)) != GZ_OK) return st;
        if ((st = report(f, tmpp, GZ_FUND_R_ABANDONED, out)) != GZ_OK) return st;
        remember_end(f, tmpp->scope, GZ_FUND_ST_ABANDONED, 1, f->tip);
        return arm_tick(f, out, f->cfg.tick_ms);
    }
    for (size_t n = 0; n < GZ_FUND_MAX_FACTORIES; n++) {
        gz_fund_factory_t *x = &f->fac[f->cursor];
        int did = 0;
        f->cursor = (f->cursor + 1) % GZ_FUND_MAX_FACTORIES;
        if (!x->used || !x->due) continue;
        x->due = 0;
        st = f->cfg.host ? step_host(f, x, out, &did) : step_member(f, x, out, &did);
        if (st != GZ_OK) return st;
        if (did) {
            /* One change per tick (8.3): the factory may have more due. */
            if (x->used) x->due = 1;
            return arm_tick(f, out, f->cfg.tick_ms);
        }
    }
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) {   /* member: exposures followed for C4(d) */
        gz_fund_exposed_t *x = &f->exposed[i];
        int did = 0;
        if (!x->used || !x->due) continue;
        x->due = 0;
        if ((st = step_exposed(f, x, out, &did)) != GZ_OK) return st;
        if (did) return arm_tick(f, out, f->cfg.tick_ms);   /* one change per tick (8.3) */
    }
    {   /* the live-funding guard (spec/exit.md C-9) */
        int did = 0;
        if ((st = guard_tick(f, out, &did)) != GZ_OK) return st;
        if (did) return arm_tick(f, out, f->cfg.tick_ms);
    }
    return GZ_OK;
}

/* ---- events ------------------------------------------------------------- */

static void chain_event(gz_fund_t *f, const gz_chain_event_t *c)
{
    gz_outpoint_t eo;   /* function scope: no ASan use-after-scope calls (isolation) */
    guard_event(f, c);
    for (size_t i = 0; c->kind == GZ_CHAIN_OUTPOINT_SPENT && i < GZ_FUND_MAX_EXPOSED; i++) {   /* C4(d) */
        gz_fund_exposed_t *x = &f->exposed[i];
        if (!x->used || !x->watching) continue;
        for (size_t k = 0; k < x->n_in; k++) {
            outpoint_of(x->ins[k], &eo);
            if (memcmp(eo.txid, c->outpoint.txid, 32) != 0 || eo.vout != c->outpoint.vout) continue;
            memcpy(x->spender[k], c->txid, 32);
            x->spender_conf[k] = c->confirmations;
            x->spender_known[k] = 1;
            x->due = 1;
        }
    }
    if (c->kind == GZ_CHAIN_TIP_SYNCED && f->tip_known && c->height == f->tip &&
        memcmp(c->block_hash, f->tip_hash, 32) == 0)   /* not a block replaced at that height (G-2) */
        f->tip_synced = 1;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        gz_fund_factory_t *x = &f->fac[i];
        if (x->used && c->kind == GZ_CHAIN_TIP_SYNCED) x->due = 1;
        if (!x->used || !x->watching) continue;
        if ((c->kind == GZ_CHAIN_TX_CONFIRMED || c->kind == GZ_CHAIN_TX_UNCONFIRMED) &&
            memcmp(c->txid, x->funding.txid, 32) == 0) {
            if (c->kind == GZ_CHAIN_TX_CONFIRMED && c->confirmations > 0) {
                x->conf = c->confirmations;
                x->conf_height = c->height;
                x->seen = 1;
            } else {
                x->conf = 0;   /* reorganised away: counting starts again */
                x->conf_height = 0;
            }
            x->due = 1;
        }
        if (c->kind == GZ_CHAIN_WATCH_SYNCED && x->resyncing) {
            if (c->is_tx && memcmp(c->txid, x->funding.txid, 32) == 0) x->reported |= 1u;
            for (size_t k = 0; !c->is_tx && k < GZ_FUND_WATCH_INPUTS && k < x->n_in; k++) {
                gz_outpoint_t o;
                outpoint_of(x->ins[k], &o);
                if (memcmp(o.txid, c->outpoint.txid, 32) == 0 && o.vout == c->outpoint.vout) x->reported |= 2u << k;
            }
            x->due = 1;
        }
        if (c->kind == GZ_CHAIN_WATCH_FAILED) {
            /* G-1: a watch the chain view can never answer. Its answer, for
             * this factory only; what it would have told is unknowable. */
            unsigned bad = 0;
            if (c->is_tx && memcmp(c->txid, x->funding.txid, 32) == 0) bad |= 1u;
            for (size_t j = 0; !c->is_tx && j < GZ_FUND_WATCH_INPUTS && j < x->n_in; j++) {
                gz_outpoint_t q;
                outpoint_of(x->ins[j], &q);
                if (memcmp(q.txid, c->outpoint.txid, 32) == 0 && q.vout == c->outpoint.vout) bad |= 2u << j;
            }
            if (bad) {
                x->failed |= bad;
                x->reported |= bad;
                x->due = 1;
            }
        }
        if (c->kind == GZ_CHAIN_WATCH_PENDING || c->kind == GZ_CHAIN_WATCH_SYNCED || c->kind == GZ_CHAIN_WATCH_FAILED) {
            /* a watch's answer put off, or come at last (review B, third confirmation) */
            unsigned which = 0;
            if (c->is_tx && memcmp(c->txid, x->funding.txid, 32) == 0) which |= 1u;
            for (size_t j = 0; !c->is_tx && j < GZ_FUND_WATCH_INPUTS && j < x->n_in; j++) {
                gz_outpoint_t q;
                outpoint_of(x->ins[j], &q);
                if (memcmp(q.txid, c->outpoint.txid, 32) == 0 && q.vout == c->outpoint.vout) which |= 2u << j;
            }
            if (c->kind == GZ_CHAIN_WATCH_PENDING) {
                if (!x->pending && which) x->pending_tip = f->tip_known ? f->tip : 0;   /* the grace counts from here (P-1); 0: from the first tip (C-1) */
                x->pending |= which;
            }
            else x->pending &= ~which;
            if (which) x->due = 1;
        }
        if (c->kind == GZ_CHAIN_OUTPOINT_SPENT) {
            for (size_t k = 0; k < GZ_FUND_WATCH_INPUTS && k < x->n_in; k++) {
                gz_outpoint_t o;
                outpoint_of(x->ins[k], &o);
                if (memcmp(o.txid, c->outpoint.txid, 32) != 0 || o.vout != c->outpoint.vout) continue;
                memcpy(x->spender[k], c->txid, 32);
                x->spender_conf[k] = c->confirmations;
                x->spender_known[k] = 1;
                if (memcmp(c->txid, x->funding.txid, 32) == 0) x->seen = 1;
                x->due = 1;
            }
        }
        if (c->kind == GZ_CHAIN_BROADCAST_RESULT && f->cfg.host && c->outcome == GZ_BROADCAST_REFUSED &&
            x->state == GZ_FUND_ST_ABANDONED && x->sb_len && memcmp(c->txid, x->sb_txid, 32) == 0) {
            x->escalate = 1;
            x->due = 1;
        }
    }
}

static gz_status_t command(gz_fund_t *f, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t rid, code, scope;
    uint16_t status = 200;
    const char *err = NULL;
    gz_fund_factory_t *x = NULL;
    gz_status_t st;
    uint8_t *buf;
    size_t at = 0, n = 0;
    gz_action_t a;
    uint8_t s2[2];
    if (gz_rec_find(cmd, GZ_CMD_REC_REQUEST_ID, &rid) != 1 || rid.len == 0 || rid.len > GZ_CMD_MAX_REQUEST_ID) {
        f->dropped++;   /* no request id: nobody to answer */
        return GZ_OK;
    }
    for (size_t i = 0; i < rid.len; i++)
        if (rid.data[i] < 0x20 || rid.data[i] > 0x7e) {
            f->dropped++;
            return GZ_OK;
        }
    if (gz_rec_find(cmd, GZ_CMD_REC_COMMAND, &code) != 1 || code.len != 2 ||
        gz_get_u16(code.data) != GZ_CMD_FUNDING_CONFIRM) {
        status = 404;
        err = "unknown_command";
    } else if (gz_rec_find(cmd, 12, &scope) != 1 || scope.len != 32) {
        status = 400;
        err = "bad_request";
    } else if (!f->cfg.host || !(x = find_scope(f, scope.data))) {
        status = 404;
        err = "no_such_funding";
    } else if (x->state != GZ_FUND_ST_AWAITING) {
        status = 409;
        err = "refused_now";
    } else if (!x->deadline_pending && f->tip_known && f->tip + f->cfg.burial - 1 > x->deadline) {
        status = 409;   /* a burial by the deadline is no longer possible (review B, M-1) */
        err = "too_late";
    } else if (!f->cfg.wallet.sign_plan(f->cfg.wallet.ctx, x->funding.txid, x->signed_tx, sizeof x->signed_tx, &n) ||
               n > sizeof x->signed_tx || !signed_ok(f, x, x->signed_tx, n)) {
        status = 503;
        err = "wallet_failed";
    }
    if (status == 200) {
        x->signed_len = n;
        if ((st = commit_signed(f, x, out)) != GZ_OK) return st;
        if ((st = attention(f, out, x->scope, 1)) != GZ_OK) return st;
    }
    buf = f->scratch + sizeof f->scratch - 256;
    if ((st = gz_rec_put(buf, 256, &at, GZ_RESULT_REC_REQUEST_ID, rid.data, rid.len)) != GZ_OK) return st;
    gz_put_u16(s2, status);
    if ((st = gz_rec_put(buf, 256, &at, GZ_RESULT_REC_STATUS, s2, 2)) != GZ_OK) return st;
    if (err && (st = gz_rec_put(buf, 256, &at, GZ_RESULT_REC_ERROR, (const uint8_t *)err, cstrlen(err))) != GZ_OK)
        return st;
    CLEAR(&a);
    a.kind = GZ_ACTION_NOTIFY;
    a.u.notify.code = GZ_NOTIFY_COMMAND_RESULT;
    a.u.notify.bytes.data = buf;
    a.u.notify.bytes.len = at;
    return add(out, &a);
}

static gz_status_t gz_fund_handle_in(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_fund_t *f = (gz_fund_t *)e;
    if (!f || !ev || !out) return GZ_ERR_ARGUMENT;
    switch (ev->kind) {
    case GZ_EVENT_TIMER_FIRED:
        if (ev->u.timer.timer_id != GZ_FUND_TIMER_TICK) {
            f->dropped++;
            return GZ_OK;
        }
        return tick(f, out);
    case GZ_EVENT_CHAIN:
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP) {
            int any = 0;
            f->tip = ev->u.chain.height;
            f->tip_known = 1;
            f->tip_synced = 0;   /* its reports may still be coming */
            memcpy(f->tip_hash, ev->u.chain.block_hash, 32);   /* G-2 */
            for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)   /* told pending before any tip (C-1) */
                if (f->fac[i].used && f->fac[i].pending && f->fac[i].pending_tip == 0) f->fac[i].pending_tip = f->tip;
            for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
                if (f->fac[i].used) {
                    gz_fund_factory_t *y = &f->fac[i];
                    y->due = 1;
                    y->rebroadcast = 1;
                    any = 1;
                }
            for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
                if (f->pending[i].used) any = 1;
            guard_event(f, &ev->u.chain);
            for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++)
                if (f->guard[i].used && f->guard[i].due) any = 1;
            return any ? arm_tick(f, out, f->cfg.tick_ms) : GZ_OK;
        }
        if (ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED) {
            int any = 0;
            chain_event(f, &ev->u.chain);
            for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
                if (f->fac[i].used) any = 1;
            for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++)
                if (f->guard[i].used && f->guard[i].due) any = 1;
            return any && !f->tick_armed ? arm_tick(f, out, f->cfg.tick_ms) : GZ_OK;
        }
        chain_event(f, &ev->u.chain);
        return f->tick_armed ? GZ_OK : arm_tick(f, out, f->cfg.tick_ms);
    case GZ_EVENT_USER_COMMAND:
        return command(f, ev->u.user.bytes, out);
    case GZ_EVENT_MESSAGE_RECEIVED:
        /* factory_funded (81): a hint, never relied on (messages.md 7.11). */
        f->dropped++;
        return GZ_OK;
    default:
        return GZ_OK;
    }
}

/* ---- the public calls: the list of the call under way, for UNWATCH ------ */

static gz_status_t done(gz_fund_t *f, gz_status_t st)
{
    gz_status_t u = f->cur_st;
    f->cur_out = NULL;
    f->cur_st = GZ_OK;
    return st != GZ_OK ? st : u;
}

gz_status_t gz_fund_host_apply(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out)
{
    if (!f) return GZ_ERR_ARGUMENT;
    f->cur_out = out;
    return done(f, gz_fund_host_apply_in(f, scope, out));
}

gz_status_t gz_fund_host_drop(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out)
{
    if (!f) return GZ_ERR_ARGUMENT;
    f->cur_out = out;
    return done(f, gz_fund_host_drop_in(f, scope, out));
}

gz_status_t gz_fund_member_acked(gz_fund_t *f, const gz_fund_acked_in_t *in, gz_action_list_t *out)
{
    if (!f) return GZ_ERR_ARGUMENT;
    f->cur_out = out;
    return done(f, gz_fund_member_acked_in(f, in, out));
}

int gz_fund_member_room(const gz_fund_t *f)
{
    if (!f || f->cfg.host) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (!f->fac[i].used) return 1;
    return 0;
}

/* ---- the watch budget (safety-rule.md C7; re-reviews of #137, round 4) ---------------------------- */

/* 1 if the table holds a factory of this lobby and every one it holds is Abandoned, none waits past the table, and the
 * node (`busy`) knows of no creation of it in progress (re-reviews of #137, round 5, ruling 1), with the age of its
 * oldest in *oldest. */
static int scope_settled(const gz_fund_t *f, const uint8_t scope[32], uint64_t *oldest, gz_fund_busy_fn busy, void *ctx)
{
    int any = 0;
    uint64_t lo = UINT64_MAX;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &f->fac[i];
        if (!x->used || memcmp(x->scope, scope, 32) != 0) continue;
        if (x->state != GZ_FUND_ST_ABANDONED) return 0;                             /* RULE:DROP_LOBBY_SETTLED */
        any = 1;
        if (x->seq < lo) lo = x->seq;
    }
    if (!any) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++)
        if (f->pending[i].used && memcmp(f->pending[i].scope, scope, 32) == 0) return 0;   /* RULE:DROP_NOT_PENDING */
    if (busy && busy(ctx, scope)) return 0;                                            /* RULE:DROP_NOT_IN_PROGRESS */
    if (oldest) *oldest = lo;
    return 1;
}

/* The oldest Abandoned factory of the oldest settled lobby but `keep` (the lobby to drop), or NULL. */
static const gz_fund_factory_t *victim(const gz_fund_t *f, const uint8_t keep[32], gz_fund_busy_fn busy, void *ctx)
{
    const gz_fund_factory_t *best = NULL;
    uint64_t best_age = UINT64_MAX, age = 0;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &f->fac[i];
        if (!x->used || x->state != GZ_FUND_ST_ABANDONED || memcmp(x->scope, keep, 32) == 0) continue;   /* RULE:DROP_OTHER_LOBBY */
        if (!scope_settled(f, x->scope, &age, busy, ctx)) continue;
        if (!best || age < best_age || (age == best_age && x->seq < best->seq)) {                       /* RULE:DROP_OLDEST */
            best = x;
            best_age = age;
        }
    }
    return best;
}

size_t gz_fund_member_places_if(const gz_fund_t *f, const uint8_t scope[32], gz_fund_busy_fn busy, void *ctx)
{
    size_t n = 0;
    if (!f || !scope || f->cfg.host) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &f->fac[i];
        if (!x->used) n++;
        else if (x->state == GZ_FUND_ST_ABANDONED && memcmp(x->scope, scope, 32) != 0 &&
                 scope_settled(f, x->scope, NULL, busy, ctx))
            n++;                                                                    /* RULE:PLACES_DROPPABLE */
    }
    return n;
}

size_t gz_fund_member_places(const gz_fund_t *f, const uint8_t scope[32])
{
    return gz_fund_member_places_if(f, scope, NULL, NULL);
}

int gz_fund_member_victim_if(const gz_fund_t *f, const uint8_t keep[32], gz_fund_busy_fn busy, void *ctx, uint8_t scope[32],
                             gz_outpoint_t *funding)
{
    const gz_fund_factory_t *x;
    if (!f || !keep || f->cfg.host || !(x = victim(f, keep, busy, ctx))) return 0;
    if (scope) memcpy(scope, x->scope, 32);
    if (funding) *funding = x->funding;
    return 1;
}

int gz_fund_member_victim(const gz_fund_t *f, const uint8_t keep[32], uint8_t scope[32], gz_outpoint_t *funding)
{
    return gz_fund_member_victim_if(f, keep, NULL, NULL, scope, funding);
}

int gz_fund_member_would_take(gz_fund_t *f, const gz_fund_acked_in_t *in)
{
    gz_fund_factory_t *tmpp;
    if (!f || !in || f->cfg.host || !in->funding_tx || in->funding_tx_len > GZ_FUND_MAX_TX || !in->has_tree) return 0;
    if (output_closed(f, &in->funding)) return 0;   /* its output ended funded, not live RULE:WOULD_TAKE_CLOSED */
    if (find_txid(f, in->scope, in->funding.txid)) return 0;   /* followed, or never (another output, another ack) RULE:WOULD_TAKE_HELD */
    tmpp = &f->tmp;
    memset(tmpp, 0, sizeof *tmpp);
    memcpy(tmpp->tx, in->funding_tx, in->funding_tx_len);
    tmpp->tx_len = in->funding_tx_len;
    tmpp->funding = in->funding;
    tmpp->amount = in->amount;
    memcpy(tmpp->script, in->script, 34);
    return member_tx_ok(tmpp);                                                         /* RULE:WOULD_TAKE_CHECKED */
}

gz_status_t gz_fund_member_drop(gz_fund_t *f, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out)
{
    gz_fund_factory_t *x;
    gz_status_t st;
    if (!f || !scope || !funding || !out || f->cfg.host) return GZ_ERR_ARGUMENT;
    x = find_txid(f, scope, funding->txid);
    if (!x || x->funding.vout != funding->vout || x->state != GZ_FUND_ST_ABANDONED) return GZ_ERR_ARGUMENT;   /* RULE:DROP_ABANDONED_ONLY */
    f->cur_out = out;
    st = save_status(f, x, GZ_FUND_ST_DROPPED, 0, out);                             /* RULE:DROP_SAVED */
    if (st == GZ_OK) {
        note_drop(f, scope);                                                        /* RULE:DROP_REMEMBERED */
        finish(f, x, GZ_FUND_ST_DROPPED);
    }
    return done(f, st);
}

gz_status_t gz_fund_member_drop_lobby(gz_fund_t *f, const uint8_t scope[32], gz_action_list_t *out, size_t *n)
{
    gz_status_t st = GZ_OK;
    uint8_t sc[32];
    size_t k = 0;
    if (n) *n = 0;
    if (!f || !scope || !out || f->cfg.host || !scope_settled(f, scope, NULL, NULL, NULL)) return GZ_ERR_ARGUMENT;   /* RULE:DROP_LOBBY_SETTLED_ONLY */
    memcpy(sc, scope, 32);   /* a copy: a factory's own scope is wiped when it ends */
    f->cur_out = out;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES && st == GZ_OK; i++) {
        gz_fund_factory_t *x = &f->fac[i];
        if (!x->used || memcmp(x->scope, sc, 32) != 0) continue;
        if ((st = save_status(f, x, GZ_FUND_ST_DROPPED, 0, out)) != GZ_OK) break;    /* RULE:DROP_LOBBY_SAVED */
        finish(f, x, GZ_FUND_ST_DROPPED);                                            /* RULE:DROP_LOBBY_WHOLE */
        k++;
    }
    if (st == GZ_OK) note_drop(f, sc);                                               /* RULE:DROP_LOBBY_REMEMBERED */
    if (n) *n = k;
    return done(f, st);
}

void gz_fund_member_set_drop_needed(gz_fund_t *f, gz_fund_busy_fn fn, void *ctx)
{
    if (!f) return;
    f->drop_needed = fn;
    f->drop_needed_ctx = ctx;
}

int gz_fund_scope_dropped(const gz_fund_t *f, const uint8_t scope[32])
{
    if (!f || !scope) return 0;
    for (size_t i = 0; i < f->n_drops; i++)
        if (memcmp(f->drops[i].scope, scope, 32) == 0) return 1;                       /* RULE:SCOPE_DROPPED_KEPT */
    return 0;
}

size_t gz_fund_exposed_room(const gz_fund_t *f)
{
    size_t n = 0;
    if (!f || f->cfg.host) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) n += !f->exposed[i].used;
    return n;
}

int gz_fund_exposed_known(const gz_fund_t *f, const gz_outpoint_t *o)
{
    if (!f || !o) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++)
        if (f->exposed[i].used && memcmp(f->exposed[i].funding.txid, o->txid, 32) == 0 && f->exposed[i].funding.vout == o->vout)
            return 1;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (f->fac[i].used && memcmp(f->fac[i].funding.txid, o->txid, 32) == 0 && f->fac[i].funding.vout == o->vout)
            return 1;
    return exposed_settled(f, o);
}

gz_status_t gz_fund_member_unexpose(gz_fund_t *f, const gz_outpoint_t *o, gz_action_list_t *out)
{
    gz_fund_exposed_t *x;
    if (!f || !o || !out || f->cfg.host) return GZ_ERR_ARGUMENT;
    if (!(x = exposed_of(f, o))) return GZ_OK;
    f->cur_out = out;
    exposed_drop(f, x);
    return done(f, GZ_OK);
}

gz_status_t gz_fund_member_exposed(gz_fund_t *f, const gz_fund_exposed_in_t *in, gz_action_list_t *out, int *added)
{
    if (added) *added = 0;
    if (!f) return GZ_ERR_ARGUMENT;
    f->cur_out = out;
    return done(f, gz_fund_member_exposed_in(f, in, out, added));
}

gz_status_t gz_fund_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_fund_t *f = (gz_fund_t *)e;
    if (!f) return GZ_ERR_ARGUMENT;
    f->cur_out = out;
    return done(f, gz_fund_handle_in(e, ev, out));
}

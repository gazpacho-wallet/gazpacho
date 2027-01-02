/* The composite node (docs/notes/composite-node.md): gz_node_init,
 * gz_node_start and gz_node_handle in front of the engines.
 *
 * ERRORS (8.2). The engines share one runner, one guard and one key table,
 * so an error in any engine is fatal for the whole node. The composite rolls
 * the list back to its length before the call, so nothing of that step is
 * submitted, and poisons itself: every later call returns GZ_ERR_FAILED. By
 * the engine rule (node.h) only a bug can get here.
 *
 * SIZING (8.3). Before a call the composite checks that the list has room
 * for GZ_NODE_LIST_ACTIONS actions and GZ_NODE_LIST_BYTES bytes; that is the
 * sum of the worst steps of the engines one event can reach, plus the
 * composite's own actions and a merge's record array (static assertions
 * below), so a list is never too small in the middle of a step. */
#include "gazpacho/rules.h"
#include "internal.h"
#ifdef GZ_TEST_KINDS
#include "gazpacho/test_engine.h"
#endif
#include <string.h>

gz_status_t gz_c_resume(gz_node_t *c, int eng, gz_action_list_t *out, int *more);
gz_status_t gz_c_release_held(gz_node_t *c, int eng, gz_action_list_t *out);

/* The worst list one event fills: LIST_ACTIONS_NEEDED and LIST_BYTES_NEEDED (internal.h). */
_Static_assert(NP_MAX_LISTED <= GZ_NODE_MAX_SLOTS, "a listing reaches no more engines than there are slots");
_Static_assert(LIST_ACTIONS_NEEDED <= GZ_NODE_LIST_ACTIONS, "GZ_NODE_LIST_ACTIONS below the engines' worst steps");
_Static_assert(LIST_BYTES_NEEDED <= GZ_NODE_LIST_BYTES, "GZ_NODE_LIST_BYTES below the engines' worst steps");
_Static_assert(ENG_N <= 16, "a confirmation mask has one bit per engine");
_Static_assert(GZ_NODE_LIST_ACTIONS <= 127 * 1024, "owner indices");

size_t gz_node_size(void)
{
    return sizeof(gz_node_t);
}

size_t gz_node_sign_size(void)
{
    return sizeof(sg_mem_t);
}

gz_status_t gz_node_init(gz_node_t *c, const gz_ports_t *ports, const gz_node_config_t *cfg, uint64_t incarnation)
{
    if (!c || !ports || !cfg || !ports->random.fill || !ports->clock.now_ms || !ports->clock.mono_ms)
        return GZ_ERR_ARGUMENT;
    if (cfg->test_engines > GZ_NODE_N_TEST) return GZ_ERR_ARGUMENT;
    memset(c, 0, sizeof *c);
    c->ports = *ports;
    c->cfg = *cfg;
    c->incarnation = incarnation;
    c->n_test = (int)cfg->test_engines;
    c->err_status = GZ_OK;
    c->tip = cfg->tip;
    for (int i = 0; i < NP_MAX_CONNS; i++) c->np.conns[i].slot = -1;
    gz_status_t sst = gz_sg_init(c);   /* the signing engine, with a secp256k1 context */
    if (sst != GZ_OK) return sst;
    if ((sst = gz_fd_init(c)) != GZ_OK) return sst;   /* the funding engine, beside it (P4.6) */
    if ((sst = gz_xs_init(c)) != GZ_OK) return sst;   /* the exit table (P4), and its host role (P5) */
    if ((sst = gz_cl_init(c)) != GZ_OK) return sst;   /* the cooperative close, beside it (closeslot.c) */
    if ((sst = gz_rec_init(c)) != GZ_OK) return sst;  /* the host's design-2 recovery (recslot.c): test builds */
    if ((sst = gz_chp_init(c)) != GZ_OK) return sst;  /* the channel part (SL2-E1a) */
#ifdef GZ_TEST_KINDS
    te_hooks_t hooks = {c, gz_c_handoff, gz_c_handoff_now};
    for (int i = 0; i < c->n_test; i++) {
        gz_status_t st = te_init(&c->test[i], (uint16_t)(GZ_AREA_TEST + (unsigned)i), cfg->host, ports, &cfg->keys,
                                 &hooks, incarnation);
        if (st != GZ_OK) return st;
    }
#endif
    return GZ_OK;
}

uint16_t gz_node_error_area(const gz_node_t *c)
{
    return c ? c->err_area : 0;
}

gz_status_t gz_node_error_status(const gz_node_t *c)
{
    return c ? c->err_status : GZ_ERR_ARGUMENT;
}

static int room(const gz_action_list_t *out)
{
    return out->n_slots >= out->count && out->n_slots - out->count >= GZ_NODE_LIST_ACTIONS &&
           out->n_bytes >= out->used && out->n_bytes - out->used >= GZ_NODE_LIST_BYTES;
}

/* Begin a call: what rollback needs. */
typedef struct {
    size_t count, used, cq_head, cq_n;
} mark_t;

static mark_t begin(gz_node_t *c, gz_action_list_t *out)
{
    mark_t m = {out->count, out->used, c->cq_head, c->cq_n};
    c->base = out->count;
    memset(c->owner, -1, sizeof c->owner);
    c->bracket_on = 0;
    c->n_deferred = 0;
    c->nested_bytes = 0;
    memset(c->busy, 0, sizeof c->busy);
    c->n_sq = 0;
    c->sg_touched = c->sg_cancel_due = 0;
    c->sg_defer = 0;
    c->op_due = 0;
    c->n_op = 0;
    return m;
}

/* An error: roll the list back and poison the node (8.2). */
static gz_status_t fail(gz_node_t *c, gz_action_list_t *out, const mark_t *m, gz_status_t st)
{
    out->count = m->count;
    out->used = m->used;
    c->cq_head = m->cq_head;
    c->cq_n = m->cq_n;
    c->poisoned = 1;
    c->err_status = st;
    if (!c->err_area) c->err_area = (uint16_t)GZ_AREA_NODE;
    return st;
}

/* ---- the start ---------------------------------------------------------- */

static int id_after(gz_batch_id_t a, gz_batch_id_t b)
{
    return b.incarnation > a.incarnation || (b.incarnation == a.incarnation && b.sequence > a.sequence);
}

/* One exit's damaged record keeps that factory from its exit, never the start from the others (journal.md 9.4). */
static gz_status_t load_exit(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    const gz_status_t st = gz_xs_load(c, rec, at);
    return st == GZ_ERR_CORRUPT && gz_vs_drop_exit(c, rec) ? GZ_OK : st;                    /* RULE-NODE:VS_EXIT_DROPPED */
}

/* The same of a funding_guard. Every other funding record says which coins are committed, and is read or the start stops. */
static gz_status_t load_funding(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    const gz_status_t st = gz_fund_load(c->fund, rec, at);
    return st == GZ_ERR_CORRUPT && gz_vs_guard_damaged(c, rec) ? GZ_OK : st;                /* RULE-NODE:VS_GUARD_DROPPED */
}

/* Give a record to the engines that read its area (7.3: one writer per
 * type; each engine reads its own area). An area no engine reads stops the
 * start: every Slice 1 type is even. */
static gz_status_t load_record(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    uint16_t area = (uint16_t)(rec->type >> 16);
    if (area == GZ_AREA_NODE) return np_load(c, rec, at);
    if (area == GZ_AREA_API) return gz_api_load(c, rec);
    /* A Lobby record goes to the slot its scope names (7.3). */
    if (area == GZ_AREA_LOBBY) return gz_ls_load_record(c, rec);
    /* A Round record to the signing engine, which finds its lobby by scope. */
    if (area == GZ_AREA_ROUND && c->sign_on) return gz_sign_load(c->sign, rec, at);
    if (area == GZ_AREA_FUNDING && c->fund_on) return load_funding(c, rec, at);
    /* Exit and Watch records to the exit engines (P4); a node without them stops. */
    if (area == GZ_AREA_EXIT || area == GZ_AREA_WATCH) return load_exit(c, rec, at);
    if (area == GZ_AREA_CHANNEL && c->chp_on) return gz_chp_ops()->load(c, rec, at);
    /* The payment records: the channel part's payment engine (SL2-E2b). */
    if (area == GZ_AREA_PAYMENT && c->chp_on) return gz_chp_ops()->load(c, rec, at);
#ifdef GZ_TEST_KINDS
    if (area == 0x7e5au) return gz_ss_load(c, rec); /* the signing stand-in's */
#endif
#ifdef GZ_TEST_KINDS
    for (int i = 0; i < c->n_test; i++)
        if (c->test[i].area == area) return gz_te_ops()->load(&c->test[i], rec, at);
    /* The slot stand-in's records: its slots are not kept across a start. */
    if (area == GZ_AREA_TEST_SLOT) return GZ_OK;
#endif
    return GZ_ERR_CORRUPT;
}

/* Phase 1 (10): the fence, then one walk of storage. */
static gz_status_t load(gz_node_t *c, const gz_storage_reader_t *storage)
{
    gz_stored_batch_t batch;
    gz_batch_id_t previous = {0, 0};
    if (!c->fenced) {
        /* Storage now holds all an earlier program will ever have (ports.h). */
        storage->rewind(storage->ctx);
        while (storage->next(storage->ctx, &batch)) {
            if (batch.id.incarnation < storage->incarnation) c->fence = batch.id;
            /* The journal's final epoch, known before the walk (review A of #115, H1): the walk replays a
             * slot and its round before a later restore batch's key_epoch, so while it loads the node's epoch
             * is not yet the one the journal ends at. A malformed record is the walk's to refuse. */
            for (size_t i = 0; i < batch.n_records; i++) {
                gz_bytes_t v;
                if (batch.records[i].type == GZ_RECORD_KEY_EPOCH && gz_rec_find(batch.records[i].bytes, 2, &v) == 1 &&
                    v.len == 4)
                    c->load_epoch = gz_get_u32(v.data);
            }
        }
        c->fenced = 1;
    }
    /* Which tree each factory is, by its two saved records, before one of them is acted on (journal.md 9.4) */
    gz_vs_scan(c, storage);                                                             /* RULE-NODE:VS_BEFORE_LOAD */
    storage->rewind(storage->ctx);
    /* Known before the walk: a restored journal's keys are of an epoch the restore batch replaces, so no
     * member key is given while it loads; otherwise only the journal's final epoch's (signslot.c,
     * gz_sg_keys; lobbyslot.c, gz_ls_load_opened). */
    c->restored = storage->restored;
    if (c->sign_on) gz_sign_load_begin(c->sign);
    while (storage->next(storage->ctx, &batch)) {
        if (!id_after(previous, batch.id) || batch.id.sequence == 0 || batch.id.incarnation > storage->incarnation)
            return GZ_ERR_CORRUPT;
        if (batch.id.incarnation < storage->incarnation && id_after(c->fence, batch.id)) return GZ_ERR_CORRUPT;
        previous = batch.id;
        /* The newest batch storage holds, whatever areas its records are of
         * (the `restored` record names its incarnation). */
        c->np.newest_incarnation = batch.id.incarnation;
        for (size_t i = 0; i < batch.n_records; i++) {
            gz_status_t st = load_record(c, &batch.records[i], batch.id);
            if (st != GZ_OK) return st;
        }
        /* J-1 (journal.md 9.2a): a release_ladder and its channel record are one batch */
        {
            gz_status_t st = gz_chp_batch_end(c);
            if (st != GZ_OK) return st;
        }
    }
    {
        gz_status_t st = gz_api_loaded(c);
        if (st != GZ_OK) return st;
    }
    c->loaded = 1;
    if (c->restored) np_guard_file(c, storage->guard);
    return GZ_OK;
}

/* Phase 2's order (10): the restore batch, the node part, the test engines,
 * then the view (each engine emits its own view objects in its resume). */
enum { R_RESTORE = 0, R_NODE, R_SIGN, R_SLOT0, R_SLOT_LAST = R_SLOT0 + GZ_NODE_MAX_SLOTS - 1, R_FUND, R_EXIT, R_CHAN, R_TEST0,
       R_TEST1, R_VERSION, R_VIEW, R_DONE };

static gz_status_t resume_step(gz_node_t *c, gz_action_list_t *out, int *finished)
{
    gz_status_t st;
    int more = 0;
    *finished = 0;
    /* The lobbies, one slot a call (10, step 6): SET_SEATED for every seat,
     * CONNECT, the timers, the hand-off again for a check still in Signing.
     * A slot loaded at this start takes its confirmations from here on, the
     * ones held for it first (7.5, T-P42-4). */
    if (c->resume_at >= R_SLOT0 && c->resume_at <= R_SLOT_LAST) {
        int i = c->resume_at - R_SLOT0, e = ENG_SLOT0 + i;
        c->resume_at++;
        if (c->slots[i].state == SLOT_LEFT_OUT) return gz_ls_left_out_note(c, i, out);
        if (c->slots[i].state != SLOT_OPEN || c->slots[i].kind != SLOT_KIND_LOBBY) return GZ_OK;
        /* From its resume on, a saved pause acts on it (lobbyslot.c, pause_apply):
         * after its CONNECT, before it can join, ready or sign anything. */
        c->slots[i].awake = 1;
        if ((st = gz_c_resume(c, e, out, &more)) != GZ_OK) return st;
        if (c->slots[i].state != SLOT_OPEN) return GZ_OK; /* its lobby was over: closed in that step */
        c->resumed[e] = 1;
        return gz_c_release_held(c, e, out);
    }
    switch (c->resume_at) {
    case R_RESTORE:
        if (c->restored && !c->resume_restore_done) {
            if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
            if ((st = np_restore_batch(c, out)) != GZ_OK) return st;
            if ((st = gz_c_node_bracket_end(c, out)) != GZ_OK) return st;
            c->resume_restore_done = 1;
        }
        c->resume_at = R_NODE;
        return GZ_OK;
    case R_NODE:
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = np_resume(c, out)) != GZ_OK) return st;
        if ((st = gz_api_resume(c, out)) != GZ_OK) return st; /* local ids for slots without one; held lobbies gone */
        if ((st = gz_c_node_bracket_end(c, out)) != GZ_OK) return st;
        c->resumed[ENG_NODE] = 1;
        c->resume_at = R_SIGN;
        return GZ_OK;
    case R_SIGN:
        /* BD2 (review A of #98, M1; review A of #115, H1): the seats of an older epoch were left out at load
         * (gz_ls_load_opened); their rounds are dropped from the signing engine before it resumes, so that
         * none of them derives, makes or sends anything under the old epoch, and their unresolved exposures
         * become Abandoned (saved by the engine's resume, below). Once, before the first round. */
        if (!c->stale_marked) {
            c->stale_marked = 1;
            for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++)
                if (gz_ls_stale(c, i) && c->sign_on && c->sign) gz_sign_drop_scope(c->sign, c->slots[i].scope);
        }
        /* Signing before the lobbies (10): an attempt found unfinished is
         * failed first, so its lobby hands nothing over again; a member
         * answers per item (S2). One round a call. In test builds the
         * stand-in's rounds too. */
#ifdef GZ_TEST_KINDS
        if ((st = gz_ss_resume(c, out, &more)) != GZ_OK) return st;
        if (more) return GZ_OK;
#endif
        if (c->sign_on && !c->resumed[ENG_SIGN]) {
            if ((st = gz_c_resume(c, ENG_SIGN, out, &more)) != GZ_OK) return st;
            if (more) return GZ_OK;
            c->resumed[ENG_SIGN] = 1;
            gz_sg_started(c);
            if ((st = gz_c_release_held(c, ENG_SIGN, out)) != GZ_OK) return st;
        }
        /* A member's exit engines (P4): every step journaled sent, again, first. */
        if (gz_xs_on(c) && !c->cfg.host && !c->resumed[ENG_EXIT]) {
            if ((st = gz_c_resume(c, ENG_EXIT, out, &more)) != GZ_OK) return st;
            if (more) return GZ_OK;
            c->resumed[ENG_EXIT] = 1;
            if ((st = gz_c_release_held(c, ENG_EXIT, out)) != GZ_OK) return st;
        }
        c->resume_at = R_SLOT0;
        return GZ_OK;
    case R_FUND:
        /* Funding after the lobbies (funding.md 7: the start's step 7). */
        if (c->fund_on && !c->resumed[ENG_FUNDING]) {
            if ((st = gz_c_resume(c, ENG_FUNDING, out, &more)) != GZ_OK) return st;
            if (more) return GZ_OK;
            c->resumed[ENG_FUNDING] = 1;
            if ((st = gz_c_release_held(c, ENG_FUNDING, out)) != GZ_OK) return st;
        }
        c->resume_at = R_EXIT;
        return GZ_OK;
    case R_EXIT:
        /* A host's exit engines after funding: each rebroadcasts and watches again (exit.md 6.8). */
        if (gz_xs_on(c) && !c->resumed[ENG_EXIT]) {
            if ((st = gz_c_resume(c, ENG_EXIT, out, &more)) != GZ_OK) return st;
            if (more) return GZ_OK;
            c->resumed[ENG_EXIT] = 1;
            if ((st = gz_c_release_held(c, ENG_EXIT, out)) != GZ_OK) return st;
        }
        c->resume_at = R_CHAN;
        return GZ_OK;
    case R_CHAN:
        /* The channels after funding: each bound again, the member's watches set again (rule 4). */
        if (c->chp_on && !c->resumed[ENG_CHAN]) {
            if ((st = gz_c_resume(c, ENG_CHAN, out, &more)) != GZ_OK) return st;
            if (more) return GZ_OK;
            c->resumed[ENG_CHAN] = 1;
            if ((st = gz_c_release_held(c, ENG_CHAN, out)) != GZ_OK) return st;
        }
        c->resume_at = R_TEST0;
        return GZ_OK;
    case R_TEST0:
    case R_TEST1: {
        int e = ENG_TEST0 + (c->resume_at - R_TEST0);
        if (e - ENG_TEST0 >= c->n_test) {
            c->resume_at++;
            return GZ_OK;
        }
        st = gz_c_resume(c, e, out, &more);
        if (st != GZ_OK) return st;
        if (!more) {
            c->resumed[e] = 1;
            if ((st = gz_c_release_held(c, e, out)) != GZ_OK) return st;
            c->resume_at++;
        }
        return GZ_OK;
    }
    case R_VERSION: {
        /* What the comparison of the builder versions found (verstart.c): said, one factory a call. */
        int done = 0;
        if ((st = gz_vs_resume(c, out, &done)) != GZ_OK) return st;
        if (done) c->resume_at++;
        return GZ_OK;
    }
    case R_VIEW: {
        /* 9. View (node rule 7): every object, over several calls. */
        int done = 0;
        if ((st = gz_view_start(c, out, &done)) != GZ_OK) return st;
        if (done) c->resume_at++;
        return GZ_OK;
    }
    default:
        *finished = 1;
        return GZ_OK;
    }
}

gz_status_t gz_node_version_scan(gz_node_t *c, const gz_storage_reader_t *storage)
{
    gz_stored_batch_t batch;
    gz_status_t st = GZ_OK;
    if (!c || !storage || !storage->next || !storage->rewind) return GZ_ERR_ARGUMENT;
    if (!c->chp_on) return GZ_OK;
    storage->rewind(storage->ctx);
    gz_chp_version_scan_begin(c);
    while (st == GZ_OK && storage->next(storage->ctx, &batch))
        for (size_t i = 0; i < batch.n_records && st == GZ_OK; i++)
            st = gz_chp_version_scan(c, &batch.records[i]);
    gz_chp_version_scan_end(c);
    storage->rewind(storage->ctx);
    return st;
}

gz_status_t gz_node_start(gz_node_t *c, const gz_storage_reader_t *storage, gz_action_list_t *out, int *more)
{
    gz_status_t st = GZ_OK;
    int finished = 0;
    if (!c || !storage || !storage->next || !storage->rewind || !out || !more) return GZ_ERR_ARGUMENT;
    if (c->poisoned) return GZ_ERR_FAILED;
    if (!room(out)) return GZ_ERR_NO_SPACE;
    mark_t m = begin(c, out);
    if (c->started) {
        *more = 0;
        return GZ_OK;
    }
    if (!c->loaded) {
        st = load(c, storage);
    } else if (c->fenced) {
        /* A later step: storage may only have gained this incarnation's
         * batches (the fence). */
        gz_stored_batch_t batch;
        storage->rewind(storage->ctx);
        while (st == GZ_OK && storage->next(storage->ctx, &batch))
            if (batch.id.incarnation < storage->incarnation && id_after(c->fence, batch.id)) st = GZ_ERR_CORRUPT;
    }
    /* One engine's resume per call: on until one appends something. */
    while (st == GZ_OK && out->count == m.count && !finished) {
        st = resume_step(c, out, &finished);
        /* The restore batch is alone in its list (node.h rule 5). */
        if (st == GZ_OK && c->resume_at == R_NODE && out->count > m.count) break;
    }
    /* Outcomes the signing engine reported to a lobby that was calling it (U1). */
    if (st == GZ_OK && c->n_sq) st = gz_sg_drain(c, out);
    if (st == GZ_WAITING && out->count == m.count) return GZ_WAITING;
    /* "Wait" after appending something is no answer a caller can act on: an
     * engine's bug, and the node says so. */
    if (st == GZ_WAITING) st = gz_c_bug(c, ENG_NODE);
    if (st != GZ_OK) return fail(c, out, &m, st);
    if (finished) c->started = 1;
    *more = !finished;
    return GZ_OK;
}

/* ---- events ------------------------------------------------------------- */

static gz_status_t on_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    uint16_t mask;
    switch (ev->u.chain.kind) {
    case GZ_CHAIN_NEW_TIP:
    case GZ_CHAIN_TIP_SYNCED:   /* to whoever takes tips */
        /* The tip the signing engine's builder and may_ack judge from (the
         * signing engine itself takes no tips); funding (P4.5) and test.
         * Lobbies take no tips. */
        c->tip = ev->u.chain.height;
        /* First: a restore dated by this tip is on record before any engine acts on it (payment.md PM-4a). It fails
         * only on a bug (a full list, a bracket open): its one small record is in the node part's counted worst step. */
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP) st = np_restore_tip(c, ev->u.chain.block_time, gz_chp_opened_since(c), out);
        for (int e = ENG_TEST0; e < ENG_TEST0 + c->n_test && st == GZ_OK; e++) st = gz_c_bracket(c, e, ev, out);
        if (st == GZ_OK && c->fund_on) st = gz_c_bracket(c, ENG_FUNDING, ev, out);
        /* A member's signing engine: C11's funding deadline of its Complete rounds (review B of PR 81, B-1). */
        if (st == GZ_OK && c->sign_on && !c->cfg.host) st = gz_c_bracket(c, ENG_SIGN, ev, out);   /* RULE-NODE:TIP_TO_SIGNING */
        /* The channel part: its penalties again at every new tip (exit.md 5.4; rev2nd200 H-1) and the payment
         * engine's own steps at a new or synced tip (SL2-E2b), in one bracket. */
        if (st == GZ_OK && c->chp_on) st = gz_c_bracket(c, ENG_CHAN, ev, out);
        /* The exit engines judge their dates and decide at a synced tip (P4); a host's, planned or started: the
         * automatic start and the sweeps (exit.md 6.8). */
        if (st == GZ_OK && gz_xs_on(c)) st = gz_c_bracket(c, ENG_EXIT, ev, out);   /* RULE-NODE:TIP_TO_EXIT */
        /* A host lobby whose automatic start waits for funds is asked again (review B of #55, M-1). */
        if (st == GZ_OK && c->cfg.host) st = gz_ls_funds_recheck(c, out);
        return st;
    case GZ_CHAIN_TX_CONFIRMED:
    case GZ_CHAIN_TX_UNCONFIRMED:
    case GZ_CHAIN_OUTPOINT_SPENT:
    case GZ_CHAIN_OUTPOINT_UNSPENT:
    case GZ_CHAIN_WATCH_SYNCED:   /* routed by its watch, like a report */
    case GZ_CHAIN_WATCH_FAILED:
    case GZ_CHAIN_WATCH_PENDING:
        mask = gz_watch_mask(c, &ev->u.chain);
        for (int e = ENG_TEST0; e < ENG_N && st == GZ_OK; e++) {
            /* A slot's engine only while its slot is Open (its bit left the
             * registry when it closed: the second guard). */
            if (e >= ENG_SLOT0 && c->slots[e - ENG_SLOT0].state != SLOT_OPEN) continue;
            if (mask & (1u << e)) st = gz_c_bracket(c, e, ev, out);
        }
        return st;
    case GZ_CHAIN_BROADCAST_RESULT:
        /* To every engine that broadcasts, each taking only its own txids: the
         * funding engine's (P4.5) and the exit engines' (P4); no early return,
         * so no engine starves another (review of #135, L2). With neither,
         * it is dropped and counted, as on main. */
        if (!c->fund_on && !gz_xs_on(c)) break;
        if (c->fund_on) st = gz_c_bracket(c, ENG_FUNDING, ev, out);
        if (st == GZ_OK && gz_xs_on(c)) st = gz_c_bracket(c, ENG_EXIT, ev, out);
        return st;
    case GZ_CHAIN_SPEND_ONE_SOURCE:
        /* One chain source's verified spend (event.h; fix round 3): to the channel part only, and only when
         * it watches that outpoint, for its breach answer. No other engine sees it: a close, an exit, the
         * funding engine and the slots act on agreed reports only. */
        mask = gz_watch_mask(c, &ev->u.chain);
        if (!c->chp_on || !(mask & (1u << ENG_CHAN))) break;
        return gz_c_bracket(c, ENG_CHAN, ev, out);
    case GZ_CHAIN_SCRIPT_SPENT:     /* retired */
        break;
    }
    if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
    if ((st = np_drop(c, DROP_NO_ENGINE, 0, out)) != GZ_OK) return st;
    return gz_c_node_bracket_end(c, out);
}

static gz_status_t on_timer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    int eng = -1;
    uint32_t id;
    gz_status_t st;
    if (!gz_timer_route(c, ev->u.timer.timer_id, &eng, &id)) {
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = np_drop(c, DROP_TIMER, 0, out)) != GZ_OK) return st;
        return gz_c_node_bracket_end(c, out);
    }
    gz_timer_note(c, eng, ev->u.timer.timer_id, 0); /* fired: no longer set */
    if (eng == ENG_NODE) return np_timer(c, id, out);
    gz_event_t own = *ev;
    own.u.timer.timer_id = id; /* the engine gets its own id back */
    return gz_c_bracket(c, eng, &own, out);
}

static gz_status_t on_command_in(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out);

/* The person's command: the activity ledger says `you` for what it does (activity.c). */
static gz_status_t on_command(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_bytes_t v;
    c->act.cmd = gz_rec_find(ev->u.user.bytes, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2 ? gz_get_u16(v.data) : 0;
    gz_status_t st = on_command_in(c, ev, out);
    c->act.cmd = 0;
    return st;
}

static gz_status_t on_command_in(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_bytes_t v, cmd = ev->u.user.bytes;
    uint16_t code = 0;
    if (gz_rec_find(cmd, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
    /* An API request's id, and the pause, first (api.c); then the API's own. */
    if (code && (GZ_CMD_RANGE(code) == GZ_CMD_RANGE_LOBBY || GZ_CMD_RANGE(code) == GZ_CMD_RANGE_NODE ||
                 GZ_CMD_RANGE(code) == GZ_CMD_RANGE_PAYMENT ||
                 GZ_CMD_RANGE(code) == GZ_CMD_RANGE_API || GZ_CMD_RANGE(code) == GZ_CMD_RANGE_EXIT)) {   /* M4 */
        int done = 0;
        gz_status_t st = gz_api_precheck(c, code, cmd, out, &done);
        if (st != GZ_OK || done) return st;
    }
    if (code && GZ_CMD_RANGE(code) == GZ_CMD_RANGE_API) return gz_api_command(c, code, cmd, out);
    /* The payment calls (the channel part's, SL2-E2b); with no channel part, unknown. */
    if (code && GZ_CMD_RANGE(code) == GZ_CMD_RANGE_PAYMENT && c->chp_on) return gz_c_bracket(c, ENG_CHAN, ev, out);
    /* Leaving alone (P4) and the host's recover (P5): the exit engines', or 503 without their memory. */
    if (code && GZ_CMD_RANGE(code) == GZ_CMD_RANGE_EXIT) {
        /* In the node's bracket, the exit engines' step inline, so that the
         * request id is kept after the result (api.c, as a lobby's command;
         * M4): a retry is answered again, never acted twice. */
        gz_status_t st = gz_c_node_bracket_begin(c, out);
        size_t from = out->count;
        if (st == GZ_OK && gz_xs_on(c)) {
            c->xs_cmd = cmd;
            st = gz_c_slot_inline(c, ENG_EXIT, gz_xs_command_inline, out);
            if (st == GZ_OK) st = gz_xs_views(c, 0, out);
        } else if (st == GZ_OK) {
            st = np_command_result(out, cmd, 503, "exit_unavailable");
        }
        if (st == GZ_OK) st = gz_api_after(c, cmd, from, out);
        if (st != GZ_OK) {
            c->bracket_on = 0;
            return st;
        }
        return gz_c_node_bracket_end(c, out);
    }
#ifdef GZ_TEST_KINDS
    if ((code == GZ_TE_CMD_EXIT_LIVE || code == GZ_TE_CMD_REC_ARM) && gz_xs_on(c)) return gz_c_bracket(c, ENG_EXIT, ev, out);
    if (code == GZ_TE_CMD_FUND_ACKED && c->fund_on) return gz_c_bracket(c, ENG_FUNDING, ev, out);
#endif
    /* The funding engine's (0x03xx: the person's confirm). */
    if (code && (code >> 8) == 0x03u && c->fund_on) return gz_c_bracket(c, ENG_FUNDING, ev, out);
    /* The channel part's (0x05xx): the program's, at an unlocked start (rev2nd203 M-6). */
    if (code && GZ_CMD_RANGE(code) == GZ_CMD_RANGE_CHANNEL && c->chp_on) return gz_c_bracket(c, ENG_CHAN, ev, out);
    /* The lobby's commands and the signing gate's (lobbyslot.c). */
    if (code && (GZ_CMD_RANGE(code) == GZ_CMD_RANGE_LOBBY || GZ_CMD_RANGE(code) == GZ_CMD_RANGE_NODE))
        return np_command(c, code, cmd, out);
#ifdef GZ_TEST_KINDS
    /* The channel part's test commands (chanpart.c): 0x7e90 to 0x7e9f. */
    if (code >= 0x7e90 && code <= 0x7e9f && c->chp_on) return gz_c_bracket(c, ENG_CHAN, ev, out);
    if (code && GZ_CMD_RANGE(code) == GZ_CMD_RANGE_TEST) {
        if (code >= 0x7e80) return np_command(c, code, cmd, out);
        uint16_t area = (uint16_t)GZ_AREA_TEST;
        if (gz_rec_find(cmd, GZ_CMD_REC_ARGS, &v) == 1 && v.len == 2) area = gz_get_u16(v.data);
        for (int i = 0; i < c->n_test; i++)
            if (c->test[i].area == area) return gz_c_bracket(c, ENG_TEST0 + i, ev, out);
    }
#endif
    /* No engine takes it: unknown_command, never an error. */
    return np_command(c, 0, cmd, out);
}

static gz_status_t dispatch(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_status_t st;
    switch (ev->kind) {
    case GZ_EVENT_MESSAGE_RECEIVED: return np_message(c, ev, out);
    case GZ_EVENT_PEER_CONNECTED:
    case GZ_EVENT_PEER_DISCONNECTED: return np_peer(c, ev, out);
    case GZ_EVENT_TIMER_FIRED: return on_timer(c, ev, out);
    case GZ_EVENT_CHAIN: return on_chain(c, ev, out);
    case GZ_EVENT_USER_COMMAND: return on_command(c, ev, out);
    case GZ_EVENT_STORAGE_CONFIRMED:
        gz_c_confirmed(c, out, &st);
        return st;
    }
    return GZ_OK;
}

gz_status_t gz_node_handle(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    if (!c || !ev || !out) return GZ_ERR_ARGUMENT;
    if (c->poisoned) return GZ_ERR_FAILED;
    if (!room(out)) return GZ_ERR_NO_SPACE;
    /* While it starts, a node takes only its storage confirmations (node.h). */
    if (!c->started && ev->kind != GZ_EVENT_STORAGE_CONFIRMED) return GZ_ERR_ARGUMENT;
    mark_t m = begin(c, out);
    gz_status_t st = dispatch(c, ev, out);
    /* Outcomes the signing engine reported to a lobby that was calling it (U1). */
    if (st == GZ_OK && c->n_sq) st = gz_sg_drain(c, out);
    /* The first channels opened inside their creation round (B9b), and what they came to. */
    if (st == GZ_OK) st = gz_op_drain(c, out);
    /* The host's recovery: an attempt waiting for the chain view, and the watches of a plan just saved (test builds). */
    if (st == GZ_OK) st = gz_rec_after(c, out);
#if GZ_NODE_CHECKS
    /* DG-2's test-build invariants over the step's explanations, when the
     * side list is set (docs/notes/diag-explain.md 6.3). */
    if (st == GZ_OK && out->explain) {
        static const uint16_t explained[] = GZ_RULES_EXPLAINED_AREAS;
        if (gz_x_check(out, m.count, explained, GZ_RULES_N_EXPLAINED) != 0) st = gz_c_bug(c, ENG_NODE);
    }
#endif
    if (st != GZ_OK) return fail(c, out, &m, st);
    return GZ_OK;
}

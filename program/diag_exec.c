/* SPDX-License-Identifier: MIT */
/* The diagnostic trace at the runner/executor boundary (diag_exec.h). The
 * switches over the core's enumerations list every value and have no
 * default; this file is built with -Wswitch-enum, so a new event, action,
 * chain kind or status fails the build until it is mapped (DG-R13, 6.4). */
#include "diag_exec.h"
#include "diag_file.h"

#include "net.h"

#include <string.h>
#include <time.h>

gzpd_exec_t *gzpd_current;

uint64_t gzpd_us(void)
{
    GZD_HOOK_SCOPE(); /* the same compiled out: the journal append's time is read in both */
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

/* A peer's id, the SHA-256 of its key cut to 8 bytes. A step's peer is
 * nearly always the last one's: the last key and its id are kept (per
 * thread), so the hash is not taken on every step (DG-T6). */
static void peer8(const uint8_t key[33], uint8_t out[8])
{
    static _Thread_local uint8_t last_key[33];
    static _Thread_local uint64_t last_id;
    static _Thread_local int have_last;
    if (!have_last || memcmp(last_key, key, 33) != 0) {
        last_id = gzp_peer_id(key);
        memcpy(last_key, key, 33);
        have_last = 1;
    }
    for (int i = 0; i < 8; i++)
        out[i] = (uint8_t)(last_id >> (56 - 8 * i));
}

/* ---- the core's enumerations, by value ------------------------------------------ */
static unsigned event_index(gz_event_kind_t k)
{
    switch (k) {
    case GZ_EVENT_MESSAGE_RECEIVED: return 1;
    case GZ_EVENT_TIMER_FIRED: return 2;
    case GZ_EVENT_CHAIN: return 3;
    case GZ_EVENT_USER_COMMAND: return 4;
    case GZ_EVENT_STORAGE_CONFIRMED: return 5;
    case GZ_EVENT_PEER_CONNECTED: return 6;
    case GZ_EVENT_PEER_DISCONNECTED: return 7;
    }
    return 0;
}

static unsigned action_index(gz_action_kind_t k)
{
    switch (k) {
    case GZ_ACTION_SAVE: return 1;
    case GZ_ACTION_SEND: return 2;
    case GZ_ACTION_BROADCAST: return 3;
    case GZ_ACTION_WATCH_SCRIPT: return 4;
    case GZ_ACTION_SET_TIMER: return 5;
    case GZ_ACTION_CANCEL_TIMER: return 6;
    case GZ_ACTION_NOTIFY: return 7;
    case GZ_ACTION_WATCH_TX: return 8;
    case GZ_ACTION_WATCH_OUTPOINT: return 9;
    case GZ_ACTION_CONNECT: return 10;
    case GZ_ACTION_DISCONNECT: return 11;
    case GZ_ACTION_SET_SEATED: return 12;
    case GZ_ACTION_UNWATCH: return 13;
    case GZ_ACTION_BROADCAST_PACKAGE: return 14;
    }
    return 0;
}
/* The held-action FIFO keeps the kind as given, in a byte (diag_exec.h). */
_Static_assert(GZ_ACTION_BROADCAST_PACKAGE <= 255, "an action kind fits fifo_kind's byte");

static unsigned status_index(gz_status_t s)
{
    switch (s) {
    case GZ_OK: return 0;
    case GZ_ERR_ARGUMENT: return 1;
    case GZ_ERR_NO_SPACE: return 2;
    case GZ_ERR_REFUSED: return 3;
    case GZ_ERR_FAILED: return 4;
    case GZ_ERR_REENTRANT: return 5;
    case GZ_ERR_STALE_BATCH: return 6;
    case GZ_ERR_UNKNOWN_BATCH: return 7;
    case GZ_ERR_OUT_OF_ORDER: return 8;
    case GZ_ERR_CORRUPT: return 9;
    case GZ_WAITING: return 10;
    case GZ_ERR_BUG: return 11;
    case GZ_ERR_VERSION: return 12;
    }
    return 1;
}

static unsigned chain_index(gz_chain_kind_t k)
{
    switch (k) {
    case GZ_CHAIN_SCRIPT_SPENT: return 1;
    case GZ_CHAIN_TX_CONFIRMED: return 2;
    case GZ_CHAIN_NEW_TIP: return 3;
    case GZ_CHAIN_TX_UNCONFIRMED: return 4;
    case GZ_CHAIN_OUTPOINT_SPENT: return 5;
    case GZ_CHAIN_BROADCAST_RESULT: return 6;
    case GZ_CHAIN_WATCH_SYNCED: return 7;
    case GZ_CHAIN_TIP_SYNCED: return 8;
    case GZ_CHAIN_WATCH_FAILED: return 9;
    case GZ_CHAIN_WATCH_PENDING: return 10;
    case GZ_CHAIN_OUTPOINT_UNSPENT: return 11;
    case GZ_CHAIN_SPEND_ONE_SOURCE: return 12;
    }
    return 0;
}

void gzpd_reset(gzpd_exec_t *d)
{
    GZD_HOOK_SCOPE();
    memset(d, 0, sizeof *d);
    gzpd_current = d;
}

/* ---- B9: the tree crypto provider ------------------------------------------------------ */
typedef struct {
    gzpd_exec_t *d;
    gz_tree_crypto_t inner;
} tree_wrap_t;
static tree_wrap_t tree_w;

static int t_point_valid(void *ctx, const uint8_t pub[33])
{
    GZD_HOOK_SCOPE();
    tree_wrap_t *w = ctx;
    int ok;
    w->d->tree_point++;
    GZD_INNER(ok = w->inner.point_valid(w->inner.ctx, pub));
    return ok;
}

static int t_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    GZD_HOOK_SCOPE();
    tree_wrap_t *w = ctx;
    int ok;
    GZD_INNER(ok = w->inner.verify(w->inner.ctx, msg, pub, sig));
    if (ok) w->d->tree_verify_ok++;
    else w->d->tree_verify_failed++;
    return ok;
}

static int t_agg_tweak(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest,
                       const uint8_t *merkle, uint8_t internal[32], uint8_t output[32])
{
    GZD_HOOK_SCOPE();
    tree_wrap_t *w = ctx;
    int ok;
    GZD_INNER(ok = w->inner.agg_tweak(w->inner.ctx, first, rest, n_rest, merkle, internal, output));
    w->d->tree_agg++;
    if (!ok) w->d->tree_agg_failed++;
    return ok;
}

void gzpd_tree_wrap(gzpd_exec_t *d, const gz_tree_crypto_t *inner, gz_tree_crypto_t *out)
{
    GZD_HOOK_SCOPE();
#ifdef GZP_DIAG_OUT
    (void)d;
    *out = *inner; /* compiled out: the core gets the provider itself */
    return;
#endif
    tree_w.d = d;
    tree_w.inner = *inner;
    out->ctx = &tree_w;
    out->point_valid = inner->point_valid ? t_point_valid : NULL;
    out->verify = inner->verify ? t_verify : NULL;
    out->agg_tweak = inner->agg_tweak ? t_agg_tweak : NULL;
}

/* ---- the step ----------------------------------------------------------------------- */
void gzpd_step_begin_on(gzpd_exec_t *d, const gz_event_t *ev)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    d->step = (gzd_ref_t){0, 0};
    gzd_ref_t root = d->root;
    d->root = (gzd_ref_t){0, 0}; /* a root causes the one step it brought */
    if (!gzd_begin(&e, GZD_T_ENGINE_STEP_BEGIN, root))
        return;
    /* The counters are read only for a step with an entry (step_end). */
    d->now_calls = d->mono_calls = d->verify_ok = d->verify_failed = d->point_ok = d->point_bad = 0;
    d->tree_point = d->tree_verify_ok = d->tree_verify_failed = d->tree_agg = d->tree_agg_failed = 0;
    /* Read only for an entry: the mode OFF reads no clock here (DG-T6a).
     * step_end reads it back only for a step with an entry (d->step). */
    d->t0_us = gzpd_us();
    uint8_t p[8];
    if (!ev) {
        gzd_u64(&e, 0);
        gzd_skip(&e);
        gzd_skip(&e);
        gzd_skip(&e);
    } else {
        gzd_u64(&e, event_index(ev->kind));
        switch (ev->kind) {
        case GZ_EVENT_MESSAGE_RECEIVED:
            gzd_u64(&e, ev->u.message.kind);
            gzd_skip(&e);
            peer8(ev->u.message.link.remote.key, p);
            gzd_id8(&e, p);
            break;
        case GZ_EVENT_TIMER_FIRED:
            gzd_u64(&e, ev->u.timer.timer_id);
            gzd_skip(&e);
            gzd_skip(&e);
            break;
        case GZ_EVENT_CHAIN:
            gzd_skip(&e);
            gzd_u64(&e, chain_index(ev->u.chain.kind));
            gzd_skip(&e);
            break;
        case GZ_EVENT_USER_COMMAND:
        case GZ_EVENT_STORAGE_CONFIRMED:
            gzd_skip(&e);
            gzd_skip(&e);
            gzd_skip(&e);
            break;
        case GZ_EVENT_PEER_CONNECTED:
        case GZ_EVENT_PEER_DISCONNECTED:
            gzd_skip(&e);
            gzd_skip(&e);
            peer8(ev->u.peer.link.remote.key, p);
            gzd_id8(&e, p);
            break;
        }
    }
    d->step = gzd_end(&e);
}

static void put_records(gzd_entry_t *e, const gz_record_t *r, size_t n)
{
    uint32_t t[GZD_LIST_MAX];
    size_t k = n < GZD_LIST_MAX ? n : GZD_LIST_MAX;
    for (size_t i = 0; i < k; i++)
        t[i] = r[i].type;
    gzd_list_u32(e, t, k);
}

/* engine.action's optional fields, in the table's order:
 * batch_incarnation, batch_sequence, records, record_types, peer, kind, size,
 * txid, parent_size, timer, delay_ms, outpoint, depth, gen, is_tx, code,
 * key_epoch, key_index, seated. */
enum { A_BI, A_BS, A_REC, A_RT, A_PEER, A_KIND, A_SIZE, A_TXID, A_PSIZE, A_TIMER, A_DELAY, A_OUTPOINT, A_DEPTH,
       A_GEN, A_IS_TX, A_CODE, A_KEPOCH, A_KINDEX, A_SEATED, A__N };

static gzd_ref_t action_entry(gzd_ref_t cause, size_t index, const gz_action_t *a)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_ENGINE_ACTION, cause))
        return (gzd_ref_t){0, 0};
    gzd_u64(&e, index);
    gzd_u64(&e, action_index(a->kind));
    /* Which optional fields this kind fills. */
    uint32_t has = 0;
    uint8_t p[8];
    switch (a->kind) {
    case GZ_ACTION_SAVE: has = 1u << A_REC | 1u << A_RT; break;
    case GZ_ACTION_SEND: has = 1u << A_PEER | 1u << A_KIND | 1u << A_SIZE; break;
    case GZ_ACTION_BROADCAST: has = 1u << A_SIZE; break;
    case GZ_ACTION_BROADCAST_PACKAGE: has = 1u << A_SIZE | 1u << A_PSIZE; break;
    case GZ_ACTION_WATCH_SCRIPT: break;
    case GZ_ACTION_SET_TIMER: has = 1u << A_TIMER | 1u << A_DELAY; break;
    case GZ_ACTION_CANCEL_TIMER: has = 1u << A_TIMER; break;
    case GZ_ACTION_NOTIFY: has = 1u << A_CODE; break;
    case GZ_ACTION_WATCH_TX: has = 1u << A_TXID | 1u << A_DEPTH | 1u << A_GEN; break;
    case GZ_ACTION_WATCH_OUTPOINT: has = 1u << A_OUTPOINT | 1u << A_DEPTH | 1u << A_GEN; break;
    case GZ_ACTION_UNWATCH: has = 1u << A_IS_TX | (a->u.unwatch.is_tx ? 1u << A_TXID : 1u << A_OUTPOINT); break;
    case GZ_ACTION_CONNECT: has = 1u << A_PEER | 1u << A_KEPOCH | 1u << A_KINDEX; break;
    case GZ_ACTION_DISCONNECT: has = 1u << A_PEER; break;
    case GZ_ACTION_SET_SEATED: has = 1u << A_PEER | 1u << A_SEATED; break;
    }
    /* The fields this kind leaves out are skipped a run at a time: a
     * dispatch per field given, not per field declared (DG-T6). */
    for (unsigned f = 0; f < A__N; f++) {
        uint32_t rest = has >> f;
        unsigned gap = rest ? (unsigned)__builtin_ctz(rest) : A__N - f;
        if (gap) {
            gzd_skip_n(&e, gap);
            f += gap;
            if (f >= A__N)
                break;
        }
        switch (f) {
        case A_REC: gzd_u64(&e, a->u.save.n_records); break;
        case A_RT: put_records(&e, a->u.save.records, a->u.save.n_records); break;
        case A_PEER:
            peer8(a->kind == GZ_ACTION_SEND         ? a->u.send.link.remote.key
                  : a->kind == GZ_ACTION_CONNECT    ? a->u.connect.host.key
                  : a->kind == GZ_ACTION_DISCONNECT ? a->u.disconnect.link.remote.key
                                                    : a->u.set_seated.member.key,
                  p);
            gzd_id8(&e, p);
            break;
        case A_KIND: gzd_u64(&e, a->u.send.kind); break;
        case A_SIZE:
            gzd_u64(&e, a->kind == GZ_ACTION_SEND        ? a->u.send.records.len
                        : a->kind == GZ_ACTION_BROADCAST ? a->u.broadcast.tx.len
                                                         : a->u.broadcast_package.txs.len);
            break;
        case A_PSIZE: gzd_u64(&e, a->u.broadcast_package.parent_len); break;
        case A_TXID: gzd_hash(&e, a->kind == GZ_ACTION_WATCH_TX ? a->u.watch_tx.txid : a->u.unwatch.what.txid); break;
        case A_TIMER:
            gzd_u64(&e, a->kind == GZ_ACTION_SET_TIMER ? a->u.set_timer.timer_id : a->u.cancel_timer.timer_id);
            break;
        case A_DELAY: gzd_u64(&e, a->u.set_timer.delay_ms); break;
        case A_OUTPOINT:
            if (a->kind == GZ_ACTION_WATCH_OUTPOINT)
                gzd_outpoint(&e, a->u.watch_outpoint.outpoint.txid, a->u.watch_outpoint.outpoint.vout);
            else
                gzd_outpoint(&e, a->u.unwatch.what.txid, a->u.unwatch.what.vout);
            break;
        case A_DEPTH:
            gzd_u64(&e, a->kind == GZ_ACTION_WATCH_TX ? a->u.watch_tx.depth : a->u.watch_outpoint.depth);
            break;
        case A_GEN: gzd_u64(&e, a->kind == GZ_ACTION_WATCH_TX ? a->u.watch_tx.gen : a->u.watch_outpoint.gen); break;
        case A_IS_TX: gzd_bool(&e, a->u.unwatch.is_tx); break;
        case A_CODE: gzd_u64(&e, a->u.notify.code); break; /* never its bytes */
        case A_KEPOCH: gzd_u64(&e, a->u.connect.key_epoch); break;
        case A_KINDEX: gzd_u64(&e, a->u.connect.key_index); break;
        case A_SEATED: gzd_bool(&e, a->u.set_seated.seated); break;
        default: gzd_skip(&e); break; /* batch ids: filled at the save (journal.batch) */
        }
    }
    return gzd_end(&e);
}

void gzpd_step_end_on(gzpd_exec_t *d, gz_status_t st, const gz_action_list_t *list, int gate, unsigned area)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    size_t n = st == GZ_OK && list ? list->count : 0;
    d->step_end = (gzd_ref_t){0, 0};
    /* act[] is all zero here, as if cleared whole: only the slots the last
     * step set (act_n) are cleared. The whole array is 48 KiB, and clearing
     * it on every step cost more than the step itself (DG-T6). */
    memset(d->act, 0, d->act_n * sizeof d->act[0]);
    d->act_n = 0;
    if (!d->step.seq)
        return;
    /* The per-step summaries first, caused by the step (5.5). */
    if ((d->now_calls || d->mono_calls) && gzd_begin(&e, GZD_T_PORT_CLOCK, d->step)) {
        gzd_u64(&e, d->now_calls);
        gzd_u64(&e, d->mono_calls);
        if (d->now_calls) {
            gzd_u64(&e, d->now_first);
            gzd_u64(&e, d->now_last);
        } else {
            gzd_skip(&e);
            gzd_skip(&e);
        }
        if (d->mono_calls) {
            gzd_u64(&e, d->mono_first);
            gzd_u64(&e, d->mono_last);
        } else {
            gzd_skip(&e);
            gzd_skip(&e);
        }
        gzd_end(&e);
    }
    if ((d->verify_ok || d->verify_failed || d->point_ok || d->point_bad) &&
        gzd_begin(&e, GZD_T_SIGNER_VERIFY, d->step)) {
        gzd_u64(&e, d->verify_ok);
        gzd_u64(&e, d->verify_failed);
        gzd_u64(&e, d->point_ok);
        gzd_u64(&e, d->point_bad);
        gzd_end(&e);
    }
    if ((d->tree_point || d->tree_verify_ok || d->tree_verify_failed || d->tree_agg) &&
        gzd_begin(&e, GZD_T_SIGNER_TREE, d->step)) {
        gzd_u64(&e, d->tree_point);
        gzd_u64(&e, d->tree_verify_ok);
        gzd_u64(&e, d->tree_verify_failed);
        gzd_u64(&e, d->tree_agg);
        gzd_u64(&e, d->tree_agg_failed);
        gzd_end(&e);
    }
    if (st != GZ_OK && gzd_begin(&e, GZD_T_ENGINE_ERROR, d->step)) {
        gzd_u64(&e, area);
        gzd_u64(&e, status_index(st));
        gzd_bool(&e, 1);
        gzd_end(&e);
    }
    if (gzd_begin(&e, GZD_T_ENGINE_STEP_END, d->step)) {
        gzd_u64(&e, d->step.seq);
        gzd_u64(&e, status_index(st));
        gzd_u64(&e, n);
        gzd_u64(&e, gzpd_us() - d->t0_us);
        gzd_u64(&e, (uint64_t)(gate >= 0 && gate <= 2 ? gate : 0));
        d->step_end = gzd_end(&e);
    }
    for (size_t i = 0; i < n && i < GZPD_LIST_MAX; i++) {
        d->act[i] = action_entry(d->step_end, i, &list->slots[i]);
        d->act_n = i + 1;
    }
}

/* ---- submission and carrying out ------------------------------------------------------ */
/* The entries of the hooks around a step are made out of line: a hook's own frame stays small (no entry
 * buffer, no stack guard), so its OFF path is its bookkeeping and one test of the mode (D-offm1-1). */
__attribute__((noinline)) static void submit_entry(gzpd_exec_t *d, gz_status_t st, int storage_broken,
                                                   unsigned held)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_RUNNER_SUBMIT, d->step))
        return;
    gzd_u64(&e, d->step.seq);
    gzd_u64(&e, storage_broken          ? GZD_SUBMIT_STORAGE_BROKEN
                : st == GZ_OK           ? GZD_SUBMIT_OK
                : st == GZ_ERR_REFUSED  ? GZD_SUBMIT_REFUSED
                                        : GZD_SUBMIT_FAILED);
    gzd_u64(&e, d->n_passed);
    gzd_u64(&e, held);
    gzd_end(&e);
}

__attribute__((noinline)) static void carry_entry(gzpd_exec_t *d, const gz_action_t *a, gzd_ref_t act,
                                                  uint64_t after, int mismatch)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_RUNNER_CARRY, act.seq ? act : d->confirm))
        return;
    gzd_u64(&e, act.seq);
    gzd_u64(&e, action_index(a->kind));
    if (after)
        gzd_u64(&e, after);
    else
        gzd_skip(&e);
    gzd_u64(&e, mismatch ? GZD_CARRY_FIFO_MISMATCH : GZD_CARRY_OK);
    d->carry = gzd_end(&e);
}

void gzpd_submit_begin(gzpd_exec_t *d)
{
    GZD_HOOK_OUT();
#ifdef GZPD_TEST_SUBMIT_BEGIN_WORK
    GZPD_TEST_SUBMIT_BEGIN_WORK; /* DG-T6a's instruction-count control only (diag_off_icount.py --control=submit) */
#endif
    /* The held-action FIFO's bookkeeping, kept whatever the mode, so that a
     * mode turned on later in the run attributes the actions still held
     * (D-offcost-10): three stores. passed[] is all zero here, never cleared
     * whole: gzpd_submit_end clears each slot it reads (D-offm1-1). */
    d->in_submit = 1;
    d->last_idx = (size_t)-1;
    d->n_passed = 0;
}

void gzpd_submit_end(gzpd_exec_t *d, const gz_action_list_t *list, gz_status_t st, int storage_broken)
{
    GZD_HOOK_OUT();
    d->in_submit = 0;
    unsigned held = 0;
    size_t fn0 = d->fn;
    /* Every action not handed over at once is held: into the FIFO in list
     * order, as the runner releases them (runner.h), whatever the mode
     * (D-offcost-10). Each slot of passed[] read is cleared here, so it is
     * all zero at the next gzpd_submit_begin: gzpd_carry sets only slots
     * below list->count, and the list is the same until this call. */
    for (size_t i = 0; i < list->count && i < GZPD_LIST_MAX; i++) {
        if (d->passed[i]) {
            d->passed[i] = 0;
            continue;
        }
        held++;
        if (d->fn < GZPD_FIFO_MAX) {
            size_t at = d->fh + d->fn; /* fh < GZPD_FIFO_MAX and fn < GZPD_FIFO_MAX: one wrap at most */
            if (at >= GZPD_FIFO_MAX)
                at -= GZPD_FIFO_MAX;
            d->fifo[at] = d->act[i];
            d->fifo_kind[at] = (uint8_t)list->slots[i].kind; /* the kind as given, not action_index(): no switch here */
            d->fn++;
        }
    }
    /* A refused list, or storage broken, holds nothing: the slots written
     * above lie past the FIFO's end again (never read), and none is
     * counted. After the loop, not a test in it (one loop latch, what
     * program_diag_offpath reads, on every compiler). */
    if (st != GZ_OK || storage_broken) {
        d->fn = fn0;
        held = 0;
    }
    if (d->step.seq && gzd_on())
        submit_entry(d, st, storage_broken, held);
}

void gzpd_carry(gzpd_exec_t *d, const gz_action_list_t *list, const gz_action_t *a)
{
    GZD_HOOK_OUT();
    /* With the mode off only the held-action FIFO's bookkeeping runs (D-offcost-10): which slot was handed
     * over at once, or the FIFO's head taken; what an entry would say is read only with the mode on
     * (D-offm1-1). */
    int on = gzd_on();
    gzd_ref_t act = {0, 0};
    uint64_t after = 0;
    int mismatch = 0;
    d->carry = (gzd_ref_t){0, 0};
    if (d->in_submit) {
        /* Handed over at once: a pointer into the list, or a SAVE's copy
         * (the runner stamps its batch id), the next SAVE in list order. */
        size_t i;
        if (a >= list->slots && a < list->slots + list->count) {
            i = (size_t)(a - list->slots);
        } else {
            for (i = d->last_idx + 1; i < list->count && list->slots[i].kind != a->kind; i++) {
            }
        }
        if (i < list->count && i < GZPD_LIST_MAX) {
            d->passed[i] = 1;
            d->last_idx = i;
            d->n_passed++;
            if (on)
                act = d->act[i];
        }
    } else if (d->fn) {
        /* Released later from gz_runner_confirm: the FIFO's head (4.3). */
        if (on) {
            act = d->fifo[d->fh];
            mismatch = d->fifo_kind[d->fh] != (uint8_t)a->kind;
            after = d->confirm.seq;
        }
        if (++d->fh == GZPD_FIFO_MAX)
            d->fh = 0;
        d->fn--;
    } else {
        mismatch = 1;
    }
    if (on)
        carry_entry(d, a, act, after, mismatch);
}

__attribute__((noinline)) static void drop_entry(gzpd_exec_t *d, const gz_action_t *a, int why)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_RUNNER_DROP, d->carry))
        return;
    gzd_u64(&e, d->carry.seq);
    gzd_u64(&e, action_index(a->kind));
    gzd_u64(&e, (uint64_t)why);
    gzd_end(&e);
}

void gzpd_drop(gzpd_exec_t *d, const gz_action_t *a, int why)
{
    GZD_HOOK_OUT();
    if (gzd_on())
        drop_entry(d, a, why);
}

__attribute__((noinline)) static gzd_ref_t batch_entry(gzpd_exec_t *d, const gz_action_t *save, int stored,
                                                      uint64_t append_us)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_JOURNAL_BATCH, d->carry))
        return (gzd_ref_t){0, 0};
    size_t bytes = 0;
    for (size_t i = 0; i < save->u.save.n_records; i++)
        bytes += save->u.save.records[i].bytes.len;
    gzd_u64(&e, save->u.save.batch.incarnation);
    gzd_u64(&e, save->u.save.batch.sequence);
    gzd_u64(&e, save->u.save.n_records);
    put_records(&e, save->u.save.records, save->u.save.n_records);
    gzd_u64(&e, bytes);
    gzd_u64(&e, stored ? 0 : 1);
    gzd_u64(&e, append_us);
    return gzd_end(&e);
}

gzd_ref_t gzpd_batch(gzpd_exec_t *d, const gz_action_t *save, int stored, uint64_t append_us)
{
    GZD_HOOK_OUT((gzd_ref_t){0, 0});
    if (!gzd_on())
        return (gzd_ref_t){0, 0}; /* one test of the mode per append (D-offm1-1) */
    return batch_entry(d, save, stored, append_us);
}

__attribute__((noinline)) static void confirm_entry(gzpd_exec_t *d, gz_batch_id_t id, size_t held_before)
{
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_JOURNAL_CONFIRM, (gzd_ref_t){0, 0}))
        return;
    gzd_u64(&e, id.incarnation);
    gzd_u64(&e, id.sequence);
    gzd_u64(&e, held_before);
    d->confirm = gzd_end(&e);
    d->root = d->confirm; /* the STORAGE_CONFIRMED step it delivers */
}

void gzpd_confirm(gzpd_exec_t *d, gz_batch_id_t id, size_t held_before)
{
    GZD_HOOK_OUT();
    d->confirm = (gzd_ref_t){0, 0}; /* whatever the mode: never a stale cause after the mode is turned on */
    if (gzd_on())
        confirm_entry(d, id, held_before);
}

__attribute__((noinline)) static void timer_entry(gzpd_exec_t *d, int what, uint64_t id, uint64_t delay_ms,
                                                  uint64_t due_mono, uint64_t late_ms, int replaced)
{
    gzd_entry_t e;
    gzd_type_t t = what == 0 ? GZD_T_TIMER_SET : what == 1 ? GZD_T_TIMER_CANCEL : GZD_T_TIMER_FIRE;
    if (!gzd_begin(&e, t, what == 2 ? (gzd_ref_t){0, 0} : d->carry))
        return;
    gzd_u64(&e, id);
    if (what == 0) {
        gzd_u64(&e, delay_ms);
        gzd_u64(&e, due_mono);
        gzd_skip(&e);
        gzd_bool(&e, replaced);
    } else if (what == 2) {
        gzd_skip(&e);
        gzd_u64(&e, due_mono);
        gzd_u64(&e, late_ms);
        gzd_skip(&e);
    } else {
        gzd_skip(&e);
        gzd_skip(&e);
        gzd_skip(&e);
        gzd_skip(&e);
    }
    gzd_ref_t r = gzd_end(&e);
    if (what == 2)
        d->root = r; /* the TIMER_FIRED step it delivers */
}

void gzpd_timer(gzpd_exec_t *d, int what, uint64_t id, uint64_t delay_ms, uint64_t due_mono, uint64_t late_ms,
                int replaced)
{
    GZD_HOOK_OUT();
    if (gzd_on())
        timer_entry(d, what, id, delay_ms, due_mono, late_ms, replaced);
}

void gzpd_journal_start(gzpd_exec_t *d, uint64_t incarnation, uint64_t cut_bytes, int restored, int rule)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    gzd_ref_t r = {0, 0};
    (void)d;
    if (gzd_begin(&e, GZD_T_JOURNAL_START, (gzd_ref_t){0, 0})) {
        gzd_u64(&e, incarnation);
        gzd_u64(&e, cut_bytes);
        gzd_bool(&e, restored);
        gzd_u64(&e, (uint64_t)rule);
        r = gzd_end(&e);
    }
    gzpf_summary_release(r);
}

void gzpd_replay(gzpd_exec_t *d, int event, uint64_t pass, const gz_stored_batch_t *b, uint64_t batches)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_JOURNAL_REPLAY, d->step))
        return;
    gzd_u64(&e, pass);
    gzd_u64(&e, (uint64_t)event);
    if (event == 1 && b) {
        gzd_u64(&e, b->id.incarnation);
        gzd_u64(&e, b->id.sequence);
        gzd_u64(&e, b->n_records);
        put_records(&e, b->records, b->n_records);
    } else {
        gzd_skip(&e);
        gzd_skip(&e);
        gzd_skip(&e);
        gzd_skip(&e);
    }
    if (event == 2)
        gzd_u64(&e, batches);
    else
        gzd_skip(&e);
    gzd_end(&e);
}

/* ---- the synchronous ports (B5 to B10) ----------------------------------------------------- */
void gzpd_random_on(gzpd_exec_t *d, int secret, size_t len)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_PORT_RANDOM, d->step))
        return;
    gzd_u64(&e, secret ? 1 : 0);
    gzd_u64(&e, len); /* never the bytes */
    gzd_end(&e);
}

void gzpd_key_on(gzpd_exec_t *d, int op, int has_epoch, uint32_t epoch, uint32_t index, int given)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_SIGNER_KEY, d->step))
        return;
    gzd_u64(&e, (uint64_t)op);
    if (has_epoch) {
        gzd_u64(&e, epoch);
        gzd_u64(&e, index);
    } else {
        gzd_skip(&e);
        gzd_skip(&e);
    }
    gzd_u64(&e, given ? 0 : 1); /* never the key */
    gzd_end(&e);
}

void gzpd_crypto_on(gzpd_exec_t *d, int op, int key_role, uint32_t epoch, uint32_t index, int ok)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_SIGNER_CRYPTO, d->step))
        return;
    gzd_u64(&e, (uint64_t)op);
    if (key_role >= 0) {
        gzd_u64(&e, (uint64_t)key_role);
        gzd_u64(&e, epoch);
        gzd_u64(&e, index);
    } else {
        gzd_skip(&e);
        gzd_skip(&e);
        gzd_skip(&e);
    }
    gzd_u64(&e, ok ? 0 : 1);
    gzd_end(&e);
}

void gzpd_tree_import(gzpd_exec_t *d, int ok)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_SIGNER_TREE_IMPORT, d->step))
        return;
    gzd_u64(&e, ok ? 0 : 2);
    gzd_end(&e);
}

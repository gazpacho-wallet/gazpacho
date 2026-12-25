/* SPDX-License-Identifier: MIT */
/* The diagnostic trace at the runner/executor boundary (spec/diagnostics.md
 * 4.3, 5.3, 5.4; B1 to B4, B13, B14) and the synchronous ports' summaries
 * per step (5.5). Used by executor.c only. Every function is a no-op with the
 * mode off (gzd_begin answers 0). */
#ifndef GZP_DIAG_EXEC_H
#define GZP_DIAG_EXEC_H

#include "gazpacho/action.h"
#include "gazpacho/event.h"
#include "gazpacho/node.h"
#include "gazpacho/tree.h"

#include "diag.h"

#define GZPD_LIST_MAX GZ_NODE_LIST_ACTIONS
#define GZPD_FIFO_MAX (2 * GZ_NODE_LIST_ACTIONS)

/* What every step touches, the mode OFF included, comes first, in a few
 * lines; the large arrays, read only for entries, last (DG-T6a). */
typedef struct gzpd_exec {
    gzd_ref_t root;        /* the root that brought the next event (set by its source) */
    gzd_ref_t step;        /* the open engine.step_begin: the ports' cause; {0,0}: no entry this step */
    gzd_ref_t step_end;
    gzd_ref_t carry;       /* the runner.carry being carried out: the adapters' cause */
    gzd_ref_t confirm;     /* the journal.confirm releasing held actions */
    size_t act_n;                 /* act[0 .. act_n) may be set; the rest is zero */
    int in_submit;
    size_t last_idx;
    unsigned n_passed;
    size_t fh, fn;
    /* per-step port counters (5.5): reset and read only for a step with an
     * entry (step.seq set) */
    uint64_t now_calls, mono_calls, now_first, now_last, mono_first, mono_last;
    uint64_t verify_ok, verify_failed, point_ok, point_bad;
    uint64_t tree_point, tree_verify_ok, tree_verify_failed, tree_agg, tree_agg_failed; /* B9 */
    uint64_t t0_us;
    uint64_t replay_pass, replay_batches;
    gzd_ref_t act[GZPD_LIST_MAX]; /* engine.action per list index */
    uint8_t passed[GZPD_LIST_MAX];
    /* The held-action FIFO (4.3): engine.action refs in submission order. */
    gzd_ref_t fifo[GZPD_FIFO_MAX];
    /* Each held action's kind (gz_action_kind_t, 1 to 14), as the list gave
     * it, for gzpd_carry's mismatch test. Not action_index(): its switch,
     * compiled with no jump tables (program_diag_offpath's objects), is a
     * tree of compares on gzpd_submit_end's OFF path on clang. */
    uint8_t fifo_kind[GZPD_FIFO_MAX];
} gzpd_exec_t;

/* The current executor's trace state, for the port callbacks whose ctx is
 * not the executor (tree import). One executor per process. */
extern gzpd_exec_t *gzpd_current;

void gzpd_reset(gzpd_exec_t *d);
/* B9: `out` becomes the tree crypto provider the core is given; each call
 * goes to `inner` (copied) and is counted in d for the step's signer.tree. */
void gzpd_tree_wrap(gzpd_exec_t *d, const gz_tree_crypto_t *inner, gz_tree_crypto_t *out);
/* The per-step hooks and the synchronous ports' hooks are inline: with the
 * mode OFF each is one branch and no call (DG-T6a); the _on functions
 * (diag_exec.c) make the entries. Each opens with GZD_HOOK_OUT (diag.h):
 * compiled out it returns there; in test builds it is the guard's scope. */
void gzpd_step_begin_on(gzpd_exec_t *d, const gz_event_t *ev);
void gzpd_step_end_on(gzpd_exec_t *d, gz_status_t st, const gz_action_list_t *list, int gate, unsigned area);
void gzpd_random_on(gzpd_exec_t *d, int secret, size_t len);
void gzpd_key_on(gzpd_exec_t *d, int op, int has_epoch, uint32_t epoch, uint32_t index, int given);
void gzpd_crypto_on(gzpd_exec_t *d, int op, int key_role, uint32_t epoch, uint32_t index, int ok);
/* B1, B2: before gz_node_handle (ev) or gz_node_start (ev NULL). */
static inline void gzpd_step_begin(gzpd_exec_t *d, const gz_event_t *ev)
{
    GZD_HOOK_OUT();
#ifdef GZPD_TEST_STEP_BEGIN_WORK
    GZPD_TEST_STEP_BEGIN_WORK; /* DG-T6a's instruction-count controls only (test_off_icount.c): before the test */
#endif
    if (gzd_on()) {
        gzpd_step_begin_on(d, ev);
        return;
    }
    d->step = (gzd_ref_t){0, 0};
    d->root = (gzd_ref_t){0, 0}; /* a root causes the one step it brought */
}
/* After the node returns: engine.step_end, and engine.action per action on GZ_OK. */
static inline void gzpd_step_end(gzpd_exec_t *d, gz_status_t st, const gz_action_list_t *list, int gate,
                                 unsigned area)
{
    GZD_HOOK_OUT();
#ifdef GZPD_TEST_STEP_END_WORK
    GZPD_TEST_STEP_END_WORK; /* DG-T6a's negative test only (test_off_work.c): work placed in this hook */
#endif
#ifdef GZP_TEST_INJECT
    gzp_test_inject(); /* DG-T6a's catch table only (GZ_DIAG_OFF_COST_INJECT): a deliberate OFF cost */
#endif
    if (!d->step.seq && !d->act_n) { /* no entry this step, and act[] all zero */
        d->step_end = (gzd_ref_t){0, 0};
        return;
    }
    gzpd_step_end_on(d, st, list, gate, area);
}
/* B3: around gz_runner_submit. */
void gzpd_submit_begin(gzpd_exec_t *d);
void gzpd_submit_end(gzpd_exec_t *d, const gz_action_list_t *list, gz_status_t st, int storage_broken);
/* B13: at the top of execute(): runner.carry for the action handed over;
 * its ref is d->carry, the cause of the adapter's own entries. */
void gzpd_carry(gzpd_exec_t *d, const gz_action_list_t *list, const gz_action_t *a);
/* An action handed over and not carried out (GZD_DROP_*). The adapters'
 * own outcomes are their own entries (net.send, chain.*), caused by d->carry. */
void gzpd_drop(gzpd_exec_t *d, const gz_action_t *a, int why);
/* B14: one journal append. */
gzd_ref_t gzpd_batch(gzpd_exec_t *d, const gz_action_t *save, int stored, uint64_t append_us);
/* B4: a confirmation taken, before gz_runner_confirm releases held actions. */
void gzpd_confirm(gzpd_exec_t *d, gz_batch_id_t id, size_t held_before);
/* Timers (B20). */
void gzpd_timer(gzpd_exec_t *d, int what, uint64_t id, uint64_t delay_ms, uint64_t due_mono, uint64_t late_ms,
                int replaced);
/* B12: the storage reader. */
/* B14: the start decided (executor.c), and the held scan's file.summary
 * written as caused by it. */
void gzpd_journal_start(gzpd_exec_t *d, uint64_t incarnation, uint64_t cut_bytes, int restored, int rule);
void gzpd_replay(gzpd_exec_t *d, int event, uint64_t pass, const gz_stored_batch_t *b, uint64_t batches);
/* B5 to B10. */
static inline void gzpd_random(gzpd_exec_t *d, int secret, size_t len)
{
    GZD_HOOK_OUT();
    if (gzd_on()) gzpd_random_on(d, secret, len);
}
static inline void gzpd_key(gzpd_exec_t *d, int op, int has_epoch, uint32_t epoch, uint32_t index, int given)
{
    GZD_HOOK_OUT();
    if (gzd_on()) gzpd_key_on(d, op, has_epoch, epoch, index, given);
}
static inline void gzpd_crypto(gzpd_exec_t *d, int op, int key_role, uint32_t epoch, uint32_t index, int ok)
{
    GZD_HOOK_OUT();
    if (gzd_on()) gzpd_crypto_on(d, op, key_role, epoch, index, ok);
}
void gzpd_tree_import(gzpd_exec_t *d, int ok);
uint64_t gzpd_us(void);

#endif

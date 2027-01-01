/* The locked watcher (lwatch.h; SL2-D1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#define _POSIX_C_SOURCE 200809L
#include "lwatch.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gazpacho/autospend.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_bundle.h"
#include "gazpacho/node.h"
#include "gazpacho/runner.h"
#include "gazpacho/tree.h"
#include "api.h"
#include "bunset.h"
#include "gzp.h"
#include "pchain.h"
#ifdef GZP_TEST_BUILD
#include "runclock.h"
#endif

#define S3_TYPE 0x0005000cu

/* Large: one set per process, the locked watcher's (19 MB under the ladder profile). FILES_HI and PENDING_HI
 * count the entries written since the last stop (or gzp_lwatch_journal_begin) cleared them: those clear these
 * counts, not the whole arrays, so a process that never held a channel never makes them resident (every node
 * stops its watcher once at the unlock; program_big_factory's per-process bound, rev306a L3). An entry is
 * filled in full when taken (gz_chw_init; pend), so nothing past the counts is ever read. */
static gz_chw_file_t FILES[GZP_LW_MAX_CH];
static uint32_t FILES_HI, PENDING_HI;

/* The penalties sent and not yet seen buried (M-2, rev2nd203 M-R2-1): each
 * is sent again at every new tip until the outpoint it spends is spent by a
 * transaction LW_BURIAL blocks deep. A spend seen in a mempool, or in fewer
 * blocks, is not the end: a mempool may drop it and a reorganisation may undo
 * it, and the chain port does not tell the watcher when a spend goes away. */
#define LW_BURIAL 3u   /* B's default (gz_node_config_t.funding_burial); no option sets B today. Below the
                          * channel part's CHP_BURY (6), which releases the node's watches (C486 (3)) */
#define LW_MAX_PENDING (GZP_LW_MAX_CH * 2u * GZ_CH_MAX_PENALTY)
/* rev207b L-2: every watch the locked watcher can hold at once fits the chain worker's: the exit engines
 * (the node's own bound per engine, GZ_NODE_EXIT_WATCHES; an entry deeper than the node plans is refused at
 * load), each channel's funding output, each pending penalty's outpoint, and a breach's payment outputs. */
#define LW_EXIT_STEPS (GZ_NODE_EXIT_MAX_DEPTH + 2u)
#define LW_WATCHES (GZ_XB_MAX_FACTORIES * 3u * LW_EXIT_STEPS + GZP_LW_MAX_CH + LW_MAX_PENDING + GZP_LW_MAX_CH * GZ_CH_MAX_HTLC)
_Static_assert(GZP_LW_MAX_CH <= GZ_CHAINW_GUARDED_MAX, "a channel's funding output without the chain guards' look");
_Static_assert(LW_WATCHES <= GZP_MAX_WATCHES, "the locked watcher may ask for more watches than the chain worker holds");
static struct {
    uint32_t ch, pen;
    uint8_t txid[32], prev_txid[32];
    uint32_t prev_vout;
    int done;
} PENDING[LW_MAX_PENDING];

static int is_pending(const gzp_lwatch_t *w, const uint8_t txid[32])
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++)
        if (!memcmp(PENDING[i].txid, txid, 32)) return 1;
    return 0;
}

static uint32_t still_pending(const gzp_lwatch_t *w)
{
    uint32_t i, n = 0;
    for (i = 0; i < w->n_pending; i++) n += !PENDING[i].done;
    return n;
}

static void hex_rev(const uint8_t txid[32], char out[65])
{
    uint8_t r[32];
    for (int i = 0; i < 32; i++) r[i] = txid[31 - i];
    gzp_hex(r, 32, out);
}

/* ---- design 2: the payout procedure from the bundle (W3) -------------------- */

/* One member exit engine per bundle entry (large: allocated at the start). */
static gz_xe_t *XS[GZ_XB_MAX_FACTORIES];
static gz_xe_solo_t *XWALK[GZ_XB_MAX_FACTORIES];   /* a solo tree's walk (test builds: gzp_bun_load), beside its engine */
static uint32_t N_XS;
static const gz_xe_t *XNOW;   /* the engine whose actions the runner is running */
static gz_runner_t XRUN;
static gz_runner_slot_t XSLOTS[2048];
static uint8_t XRBYTES[1u << 20];
static gz_action_t XACT[GZ_XE_MAX_STEP_ACTIONS];
static uint8_t XABYTES[GZ_XE_MAX_STEP_BYTES + 65536u];
static gz_action_list_t XL;
static gz_batch_id_t XPEND[GZ_XE_MAX_STEP_ACTIONS];   /* one save per action at most (XACT): none left unconfirmed (L-4) */
static size_t N_XPEND;
static uint64_t X_INC;
static gzp_lwatch_t *XW;   /* the watcher the runner's actions go through */

static void x_log_tx(const char *what, const uint8_t *tx, size_t len)
{
    static uint8_t bare[GZ_XE_MAX_SWEEP];
    uint8_t txid[32];
    char a[65];
    size_t bl = 0;
    int wit = 0;
    if (gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit)) gz_tx_txid(bare, bl, txid);
    else gz_tx_txid(tx, len, txid);
    hex_rev(txid, a);
    gzp_log("lwatch-exit-%s txid=%s len=%zu", what, a, len);
#ifdef GZP_TEST_BUILD
    {
        char *hex = malloc(2 * len + 1);
        if (!hex) abort();
        gzp_hex(tx, len, hex);
        gzp_log("test-broadcast-raw len=%zu hex=%s", len, hex);
        free(hex);
    }
#endif
}

/* A solo tree's factory: a payout it holds with that payout's own bare child, at or above E, and nothing else, whatever
 * the engine asks (exit.md 6.6). Never expected to refuse; said when it does. */
static int x_may_send(gz_bytes_t txs, size_t parent_len)
{
    if (XNOW && gz_xb_may_send(XNOW, txs.data, txs.len, parent_len)) return 1;
    gzp_log("lwatch-exit-send-refused len=%zu parent=%zu", txs.len, parent_len);
    return 0;
}

/* The runner's hand: what the watcher may do. Saves are its own (the log);
 * it cannot write the journal. */
static void x_exec(void *ctx, const gz_action_t *a)
{
    gzp_lwatch_t *w = XW;
    char hex[65];
    (void)ctx;
    switch (a->kind) {
    case GZ_ACTION_SAVE:
        for (size_t i = 0; i < a->u.save.n_records; i++) {
            const gz_record_t *r = &a->u.save.records[i];
            gz_bytes_t v;
            if (r->type == GZ_XE_REC_STEP && gz_rec_find(r->bytes, 4, &v) == 1 && v.len == 32) {
                gz_bytes_t st;
                hex_rev(v.data, hex);
                gzp_log("lwatch-exit-step txid=%s state=%u written_while_locked=1", hex,
                        gz_rec_find(r->bytes, 6, &st) == 1 && st.len == 1 ? (unsigned)st.data[0] : 0u);
            } else if (r->type == GZ_XE_REC_ENDED && gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 1) {
                gzp_log("lwatch-exit-ended how=%u written_while_locked=1", (unsigned)v.data[0]);
            } else {
                gzp_log("lwatch-exit-save type=%08x", (unsigned)r->type);
            }
        }
        if (N_XPEND < sizeof XPEND / sizeof XPEND[0]) XPEND[N_XPEND++] = a->u.save.batch;
        else gzp_log("lwatch-exit-save-unconfirmed batch=%llu", (unsigned long long)a->u.save.batch.sequence);   /* never: sized */
        break;
    case GZ_ACTION_BROADCAST:
        if (!x_may_send(a->u.broadcast.tx, 0)) break;
        x_log_tx("broadcast", a->u.broadcast.tx.data, a->u.broadcast.tx.len);
        if (gzp_chain_broadcast(w->chain, a->u.broadcast.tx.data, a->u.broadcast.tx.len, NULL) != 0)
            gzp_log("lwatch-exit-broadcast-refused");
        break;
    case GZ_ACTION_BROADCAST_PACKAGE:
        if (!x_may_send(a->u.broadcast_package.txs, a->u.broadcast_package.parent_len)) break;
        x_log_tx("package-parent", a->u.broadcast_package.txs.data, a->u.broadcast_package.parent_len);
        x_log_tx("package-child", a->u.broadcast_package.txs.data + a->u.broadcast_package.parent_len,
                 a->u.broadcast_package.txs.len - a->u.broadcast_package.parent_len);
        if (gzp_chain_broadcast_package(w->chain, a->u.broadcast_package.txs.data, a->u.broadcast_package.txs.len,
                                        a->u.broadcast_package.parent_len) != 0)
            gzp_log("lwatch-exit-broadcast-refused");
        break;
    case GZ_ACTION_WATCH_TX:
        gzp_hex(a->u.watch_tx.txid, 32, hex);
        gzp_log("lwatch-exit-watch-tx txid=%s", hex);
        if (gzp_chain_watch_tx(w->chain, a->u.watch_tx.txid, a->u.watch_tx.depth, a->u.watch_tx.gen) != 0) {
            gzp_log("lwatch-watch-refused txid=%s", hex);
            w->watch_refused++;   /* loud: what waits on it never comes (L-2) */
        }
        break;
    case GZ_ACTION_WATCH_OUTPOINT:
        gzp_hex(a->u.watch_outpoint.outpoint.txid, 32, hex);
        gzp_log("lwatch-exit-watch-outpoint txid=%s vout=%u", hex, (unsigned)a->u.watch_outpoint.outpoint.vout);
        if (gzp_chain_watch_outpoint(w->chain, a->u.watch_outpoint.outpoint.txid, a->u.watch_outpoint.outpoint.vout,
                                     a->u.watch_outpoint.depth, a->u.watch_outpoint.gen) != 0) {
            gzp_log("lwatch-watch-refused txid=%s", hex);
            w->watch_refused++;   /* loud: what waits on it never comes (L-2) */
        }
        break;
    case GZ_ACTION_UNWATCH:
        (void)gzp_chain_unwatch(w->chain, a->u.unwatch.is_tx, a->u.unwatch.what.txid, a->u.unwatch.what.vout);
        break;
    case GZ_ACTION_NOTIFY: {
        gz_bytes_t v;
        if (a->u.notify.code == GZ_NOTIFY_LOG && gz_rec_find(a->u.notify.bytes, 0, &v) == 1)
            gzp_log("lwatch-exit-log %.*s", (int)v.len, (const char *)v.data);
        else
            gzp_log("lwatch-exit-notify code=%08x", (unsigned)a->u.notify.code);
        break;
    }
    default:
        break;   /* the exit engines set no timer and talk to no peer */
    }
}

/* Hand one call's actions to the runner; its saves are taken at once (the
 * log is written synchronously), so what waits on them goes out after. */
static void x_submit(const gz_xe_t *x)
{
    XNOW = x;
    if (gz_runner_submit(&XRUN, &XL) != GZ_OK) gzp_log("lwatch-exit-runner-refused");
    for (size_t i = 0; i < N_XPEND; i++) (void)gz_runner_confirm(&XRUN, XPEND[i]);
    N_XPEND = 0;
    XNOW = NULL;
}

static void x_ended_note(uint32_t k)
{
    uint8_t how = 0;
    if (gz_xe_has_ended(XS[k], &how)) gzp_log("lwatch-exit-done factory=%u how=%u", (unsigned)k, (unsigned)how);
}

static void x_start(gzp_lwatch_t *w)
{
    static const gz_xe_port_t locked = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };   /* signs nothing */
    const char *why = NULL;
    size_t len = 0;
    uint8_t *c = gzp_bundle_read(w->pf, &len, &why);
    gz_bytes_t contents, e;
    XW = w;
    w->bundle_reason = why;
    /* a bundle was written once (the store record's counter) and is gone now: what it held pays nobody */
    if (!c && why && strcmp(why, "no_bundle") == 0 && w->pf->rec_bundle_seen > 0) w->bundle_reason = "bundle_missing";
    if (!c) {
        w->bundle_bad = w->bundle_reason && strcmp(w->bundle_reason, "no_bundle") != 0;
        gzp_log("lwatch-bundle state=none reason=%s counter=%llu seen=%llu", w->bundle_reason ? w->bundle_reason : "no_bundle",
                (unsigned long long)w->pf->bundle_refused_counter, (unsigned long long)w->pf->rec_bundle_seen);
        return;
    }
    contents.data = c;
    contents.len = len;
    {   /* B10 (IL-8): the deadlines the watcher cannot derive alone; a list that does not read fails closed */
        gz_xb_deadline_t dl[GZ_XB_MAX_DEADLINES];
        size_t ndl = 0;
        if (gz_xb_deadlines_get(contents, dl, GZ_XB_MAX_DEADLINES, &ndl) == 1) {
            w->n_deadlines = (uint32_t)ndl;
            w->n_payment_deadlines = 0;
            for (size_t k = 0; k < ndl; k++)
                if (dl[k].kind == GZ_XB_DL_PAYMENT) w->n_payment_deadlines++;
                else w->n_step_deadlines++;
            w->unlock_by = gz_xb_unlock_by(dl, ndl);
            if (ndl) gzp_log("lwatch-deadlines n=%zu unlock_by=%u", ndl, (unsigned)w->unlock_by);
        } else {
            w->bundle_reason = "bundle_damaged";
            w->bundle_bad = 1;
            gzp_log("lwatch-deadlines refused");
        }
    }
    gz_action_list_init(&XL, XACT, sizeof XACT / sizeof XACT[0], XABYTES, sizeof XABYTES);
    (void)gz_runner_init(&XRUN, XSLOTS, sizeof XSLOTS / sizeof XSLOTS[0], XRBYTES, sizeof XRBYTES, ++X_INC, x_exec,
                         NULL);
    for (size_t i = 0; i < GZ_XB_MAX_FACTORIES; i++) {
        int g = gz_xb_contents_get(contents, i, &e);
        gz_xb_err_t r;
        int more = 1;
        if (g == 0) break;
        if (g < 0) {
            w->bundle_reason = "bundle_damaged";
            w->bundle_bad = 1;
            break;
        }
        if (!XS[N_XS]) {
            XS[N_XS] = malloc(sizeof(gz_xe_t));
            if (!XS[N_XS]) abort();
        }
        r = gzp_bun_load(XS[N_XS], &XWALK[N_XS], &locked, e);
        if (r != GZ_XB_OK) {
            /* a refused entry is said; the others still run */
            gzp_log("lwatch-bundle-entry refused=%u index=%zu", (unsigned)r, i);
            w->bundle_reason = "bundle_refused";
            w->bundle_bad = 1;
            continue;
        }
        /* deeper than the node plans: past the watch budget (L-2). A solo tree's walk over n steps has at most 3n + 2:
         * each path output and the channel's, the payouts' txids, and the steps' */
        if (XS[N_XS]->plan.n_steps + (XS[N_XS]->plan.solo ? 1u : 0u) > LW_EXIT_STEPS) {
            gzp_log("lwatch-bundle-entry refused=depth index=%zu steps=%u", i, (unsigned)XS[N_XS]->plan.n_steps);
            w->bundle_reason = "bundle_refused";
            w->bundle_bad = 1;
            continue;
        }
        gzp_log("lwatch-bundle-entry index=%zu member=%u end_height=%u payouts=%u%s", i, (unsigned)XS[N_XS]->plan.member,
                (unsigned)XS[N_XS]->plan.end_height, (unsigned)XS[N_XS]->held.n,
                XS[N_XS]->plan.solo ? " solo=1" : "");
        gz_action_list_reset(&XL);
        if (gz_xe_resume(XS[N_XS], &XL, &more) != GZ_OK) {
            gzp_log("lwatch-bundle-entry refused=resume index=%zu", i);
            w->bundle_reason = "bundle_refused";
            w->bundle_bad = 1;
            continue;
        }
        x_submit(XS[N_XS]);
        N_XS++;
    }
    w->n_exits = N_XS;
    gzp_log("lwatch-bundle state=%s factories=%u counter=%llu", N_XS ? "running" : "none", (unsigned)N_XS,
            (unsigned long long)w->pf->bundle_counter);
    memset(c, 0, len);
    free(c);
}

static void x_event(const gz_event_t *ev)
{
    for (uint32_t k = 0; k < N_XS; k++) {
        uint8_t was = 0;
        int ended_before = gz_xe_has_ended(XS[k], &was);
        gz_action_list_reset(&XL);
        if (gz_xe_handle(XS[k], ev, &XL) != GZ_OK) {
            gzp_log("lwatch-exit-engine-failed factory=%u", (unsigned)k);
            continue;
        }
        x_submit(XS[k]);
        if (!ended_before) x_ended_note(k);
    }
}

/* ---- loading the file ------------------------------------------------------ */

/* One entry into FILES; 0, or -1 when it is not held (some answers missing). */
static int add_entry(uint32_t *n_ch, uint64_t *entries, const gz_chpf_entry_t *e)
{
    uint32_t i;
    gz_chw_file_t *f = NULL;
    for (i = 0; i < *n_ch; i++)
        if (memcmp(FILES[i].funding_txid, e->funding_txid, 32) == 0 && FILES[i].funding_vout == e->funding_vout)
            f = &FILES[i];
    if (!f) {
        if (*n_ch >= GZP_LW_MAX_CH) return -1;   /* more channels than it can hold */
        f = &FILES[(*n_ch)++];
        if (*n_ch > FILES_HI) FILES_HI = *n_ch;
        gz_chw_init(f, e->funding_txid, e->funding_vout);
    }
    if (gz_chw_add(f, e->n, e->pen, e->n_pen) != GZ_CHW_OK) return -1;
    (*entries)++;
    return 0;
}

static void load_one(void *ctx, const gz_chpf_entry_t *e)
{
    gzp_lwatch_t *w = ctx;
    if (add_entry(&w->n_ch, &w->entries, e) != 0) w->reason = "penalty_file_short";
}

/* The penalties read from the journal for a version_mismatch stop with no penalty file (lwatch.h): held in FILES
 * from gzp_lwatch_journal_begin until gzp_lwatch_start_journal takes them. */
static struct {
    int on;
    uint32_t n_ch;
    uint64_t entries;
    uint64_t missed;   /* S3 penalty fields that did not read, and entries FILES could not hold */
} J;

void gzp_lwatch_journal_begin(void)
{
    memset(FILES, 0, (size_t)FILES_HI * sizeof FILES[0]);   /* only what was written: the rest never made resident */
    FILES_HI = 0;
    memset(&J, 0, sizeof J);
    J.on = 1;
}

/* One record of the journal (lwatch.h). An S3 this build must not read field by field (an even field it does
 * not know: the very field another version may have changed field 10's meaning with), one whose penalty fields
 * do not read, and one whose penalties are not each the transaction their bytes are (the penalty file's own
 * checks, gz_chpf_entry_check), is refused, counted missed and logged; never held (reviews A and B of #319,
 * M1). */
static gz_chpf_entry_t J_ENTRY;   /* scratch: an entry is too large for the stack */

void gzp_lwatch_journal_record(const gz_record_t *r)
{
    uint64_t unknown = 0;
    int got;
    const char *why = NULL;
    if (!J.on || r->type != S3_TYPE) return;
    if (!gz_node_chan_fields_known(r, &unknown)) {
        why = "even_field";
    } else if ((got = gzp_lwatch_entry_of(r, &J_ENTRY)) == 0) {
        return;   /* no penalty field (the host's S3) */
    } else if (got == -2) {
        why = "family";   /* safety-rule.md 3b: a family the register does not admit as the penalties' */
        unknown = 11;
    } else if (got < 0) {
        why = "unreadable";
    } else if (gz_chpf_entry_check(&J_ENTRY) != GZ_CHPF_OK) {
        why = "penalty_check";
    } else if (add_entry(&J.n_ch, &J.entries, &J_ENTRY) != 0) {
        why = "no_room";
    }
    if (!why) return;
    J.missed++;
    gzp_log("version-penalties-refused reason=%s field=%llu", why, (unsigned long long)unknown);
}

int gzp_lwatch_journal_held(uint32_t *channels, uint64_t *entries, uint64_t *missed)
{
    *channels = J.n_ch;
    *entries = J.entries;
    *missed = J.missed;
    return J.on;
}

/* What the local API says (local-api.md 4.7; rev207b M-4). A bundle that
 * does not run as written: nobody_locked, bundle_refused, something to take
 * out (the headline nobody_watching_at_risk: nothing will pay at E); the
 * penalties still run. */
static void lw_status(gzp_lwatch_t *w)
{
    w->status_runs = w->running;
    w->status_reason = w->reason;
    w->status_take_out = 0;
    if (w->running && w->bundle_bad) {
        w->status_runs = 0;
        w->status_reason = "bundle_refused";
        w->status_take_out = 1;
    }
}

static int lw_start(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands, int journal);

int gzp_lwatch_start(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands)
{
    int r = lw_start(w, pf, chain, test_commands, 0);
    lw_status(w);
    return r;
}

int gzp_lwatch_start_journal(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands)
{
    int r;
    if (!J.on) return gzp_lwatch_start(w, pf, chain, test_commands);   /* nothing begun: a key store, or a host */
    r = lw_start(w, pf, chain, test_commands, 1);
    lw_status(w);
    return r;
}

static int lw_start(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands, int journal)
{
    uint32_t i;
    memset(w, 0, sizeof *w);
    w->pf = pf;
    w->chain = chain;
    w->test_commands = test_commands;
    if (journal) {   /* no penalty file: the journal's penalties, held since gzp_lwatch_journal_begin */
        w->n_ch = J.n_ch;
        w->entries = J.entries;
        /* some answers missing; else penalties only: no bundle, so no exit and no unlock_by (D-jwatch-4) */
        w->reason = J.missed ? "penalty_file_short" : "penalties_only";
    } else if (!pf || pf->state == GZP_PF_OFF) {
        w->reason = "no_key_store";
        gzp_log("lwatch state=nobody_locked reason=no_key_store");
        return 0;
    }
    if (pf->state == GZP_PF_KEY_UNAVAILABLE) {
        w->reason = "bundle_key_unavailable";
        gzp_log("lwatch state=nobody_locked reason=bundle_key_unavailable");
        return 0;
    }
    /* rev2nd203 M-1: no chain port, nobody watches. A test build with test
     * commands still reads the file and takes injected reports (the penalty
     * bytes are checked), and reports every broadcast not sent. */
    if (!chain || !chain->active) {
        w->no_chain = 1;
        w->reason = "no_chain";
        if (!test_commands) {
            gzp_log("lwatch state=nobody_locked reason=no_chain");
            return 0;
        }
    }
    /* rule 7: a short file is used for what it holds, and said */
    if (w->no_chain) {
    } else if (pf->state == GZP_PF_SHORT) w->reason = "penalty_file_short";
    /* rule 4 (rev2nd203 H-1): a file was found newer than the journal; it
     * was kept and merged, and the journal is behind until the person acts */
    else if (pf->newer_kept) w->reason = "bundle_kept_as_newer";
    (void)gzp_pfile_each(pf, load_one, w);   /* journal: no file (no key store), nothing more */
    w->running = 1;
    x_start(w);   /* journal: no key store, so no bundle (no_bundle): penalties only */
    for (i = 0; i < w->n_ch && !w->no_chain; i++) {
        char hex[65];
        gzp_hex(FILES[i].funding_txid, 32, hex);
        gzp_log("lwatch-watch-outpoint txid=%s vout=%u", hex, (unsigned)FILES[i].funding_vout); /* internal order, as watch-outpoint */
        if (gzp_chain_watch_channel(chain, FILES[i].funding_txid, FILES[i].funding_vout, 1, 0) != 0) {
            w->running = 0;
            w->reason = NULL;
            gzp_log("lwatch state=nobody_locked reason=chain_refused");
            return -1;
        }
    }
    lw_status(w);
    gzp_log("lwatch state=%s reason=%s channels=%u entries=%llu file_count=%llu record_count=%llu file=%s newer=%d "
            "exits=%u bundle=%s take_out=%d source=%s",
            w->no_chain || !w->status_runs ? "nobody_locked" : "watcher_locked",
            w->status_reason ? w->status_reason : "null", (unsigned)w->n_ch,
            (unsigned long long)w->entries, (unsigned long long)pf->count, (unsigned long long)pf->rec_count,
            gzp_pfile_state_name(pf->state), pf->newer_kept, (unsigned)w->n_exits,
            w->bundle_reason ? w->bundle_reason : "ok", w->status_take_out, journal ? "journal" : "penalty_file");
    return 0;
}

void gzp_lwatch_stop(gzp_lwatch_t *w)
{
    if (w->running)
        gzp_log("lwatch stopped channels=%u pending=%u rebroadcasts=%llu exits=%u watch_refused=%u", (unsigned)w->n_ch,
                (unsigned)still_pending(w), (unsigned long long)w->rebroadcasts, (unsigned)N_XS, (unsigned)w->watch_refused);
    memset(FILES, 0, (size_t)FILES_HI * sizeof FILES[0]);
    memset(PENDING, 0, (size_t)PENDING_HI * sizeof PENDING[0]);
    FILES_HI = PENDING_HI = 0;
    memset(&J, 0, sizeof J);   /* the journal's entries were FILES': none is kept for a later start */
    for (uint32_t k = 0; k < GZ_XB_MAX_FACTORIES; k++) {
        free(XS[k]);
        free(XWALK[k]);
        XS[k] = NULL;
        XWALK[k] = NULL;
    }
    N_XS = 0;
    w->n_exits = 0;
    w->running = 0;
    w->n_ch = 0;
    w->n_pending = 0;
}

/* ---- sending, and sending again (exit.md 5.4) ------------------------------ */

/* 1 when the bytes went to a chain port that takes them (not "no chain"). */
static int send_pen(gzp_lwatch_t *w, const gz_chw_file_t *f, uint32_t i)
{
    const gz_chw_pen_t *p = &f->pen[i];
    const uint8_t *raw = gz_chw_raw(f, i); /* the file's bytes for penalty i */
    if (!raw) {
        gzp_log("lwatch-penalty-no-bytes pen=%u", (unsigned)i);
        return 0;
    }
#ifdef GZP_TEST_BUILD
    {
        char *hex = malloc(2u * p->len + 1);
        if (!hex) abort();
        gzp_hex(raw, p->len, hex);
        gzp_log("test-broadcast-raw len=%u hex=%s", (unsigned)p->len, hex);
        free(hex);
    }
#endif
    if (w->no_chain) return 0;
    return gzp_chain_broadcast(w->chain, raw, p->len, NULL) == 0;
}

/* 1 when penalty i opens its ladder: the one before it in the file (if
 * any) spends another output. A ladder's rungs are contiguous, lowest first
 * (gz_ch_ladders_ok). */
static int first_rung(const gz_chw_file_t *f, uint32_t i)
{
    const gz_chw_pen_t *p = &f->pen[i], *q;
    if (i == 0) return 1;
    q = &f->pen[i - 1];
    return q->target != p->target || q->htlc != p->htlc || q->prev_vout != p->prev_vout ||
           memcmp(q->prev_txid, p->prev_txid, 32) != 0;
}

/* 1 when a pending penalty already spends this outpoint (another rung of
 * its ladder): the outpoint is watched once. */
static int outpoint_pending(const gzp_lwatch_t *w, const uint8_t txid[32], uint32_t vout)
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++)
        if (!memcmp(PENDING[i].prev_txid, txid, 32) && PENDING[i].prev_vout == vout) return 1;
    return 0;
}

static void pend(gzp_lwatch_t *w, uint32_t ch, uint32_t pen, const gz_chw_pen_t *p)
{
    char a[65];
    int watched;
    if (is_pending(w, p->txid)) return;
    if (w->n_pending == LW_MAX_PENDING) {
        gzp_log("lwatch-pending-full");
        return;
    }
    watched = outpoint_pending(w, p->prev_txid, p->prev_vout);
    PENDING[w->n_pending].ch = ch;
    PENDING[w->n_pending].pen = pen;
    memcpy(PENDING[w->n_pending].txid, p->txid, 32);
    memcpy(PENDING[w->n_pending].prev_txid, p->prev_txid, 32);
    PENDING[w->n_pending].prev_vout = p->prev_vout;
    PENDING[w->n_pending].done = 0;
    w->n_pending++;
    if (w->n_pending > PENDING_HI) PENDING_HI = w->n_pending;
    if (w->no_chain || watched) return;   /* 10.3a: one watch per ladder's outpoint */
    gzp_hex(p->prev_txid, 32, a);
    gzp_log("lwatch-watch-outpoint txid=%s vout=%u", a, (unsigned)p->prev_vout);
    /* watched to LW_BURIAL: its spend is reported at each depth up to buried */
    if (gzp_chain_watch_outpoint(w->chain, p->prev_txid, p->prev_vout, LW_BURIAL, 0) != 0) {
        gzp_log("lwatch-watch-refused txid=%s vout=%u", a, (unsigned)p->prev_vout);
        w->watch_refused++;   /* loud: what waits on it never comes (L-2) */
    }
}

/* A new tip: every pending penalty again. */
static void resend_all(gzp_lwatch_t *w)
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++) {
        const gz_chw_pen_t *p;
        char a[65];
        int sent;
        if (PENDING[i].done) continue;
        p = &FILES[PENDING[i].ch].pen[PENDING[i].pen];
        sent = send_pen(w, &FILES[PENDING[i].ch], PENDING[i].pen);
        w->rebroadcasts++;
        hex_rev(p->txid, a);
        gzp_log("lwatch-penalty-rebroadcast txid=%s tip=%u sent=%d", a, (unsigned)w->tip, sent);
    }
}

/* The outpoint a pending penalty spends is spent. Buried (LW_BURIAL deep):
 * by the penalty, confirmed; by anything else, nothing left to send. Not
 * yet buried (in a mempool, or fewer blocks): only reported, and the
 * penalty stays pending, sent again at every new tip (rev2nd203 M-R2-1). */
static void pending_spent(gzp_lwatch_t *w, const gz_chain_event_t *ce)
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++) {
        char a[65], b[65];
        int own;
        if (PENDING[i].done || memcmp(PENDING[i].prev_txid, ce->outpoint.txid, 32) != 0 ||
            PENDING[i].prev_vout != ce->outpoint.vout)
            continue;
        /* its own, or another rung of its ladder (10.3a): the member's penalty either way */
        own = memcmp(PENDING[i].txid, ce->txid, 32) == 0 || is_pending(w, ce->txid);
        hex_rev(PENDING[i].txid, a);
        hex_rev(ce->txid, b);
        if (ce->confirmations < LW_BURIAL) {
            gzp_log("lwatch-penalty-spend txid=%s spender=%s own=%d confirmations=%u buried=0", a, b, own,
                    (unsigned)ce->confirmations);
            continue;
        }
        PENDING[i].done = 1;
        gzp_log("lwatch-penalty-%s txid=%s spender=%s confirmations=%u", own ? "confirmed" : "outpoint-taken", a, b,
                (unsigned)ce->confirmations);
    }
}

/* ---- a spend --------------------------------------------------------------- */

static void act_on(gzp_lwatch_t *w, uint32_t fi, const gz_chain_event_t *ce)
{
    gz_chw_file_t *f = &FILES[fi];
    static gz_chw_out_t o;
    uint32_t j;
    char a[65], b[65];
    /* No live commitment: the locked watcher holds none (8.7.2), so a
     * close by a commitment that is not revoked is only reported. */
    gz_chw_on_spend(f, NULL, 0, ce->outpoint.txid, ce->outpoint.vout, ce->txid, &o);
    if (o.what == GZ_CHW_NONE) return;
    hex_rev(ce->outpoint.txid, a);
    hex_rev(ce->txid, b);
    gzp_log("lwatch-spent what=%u n=%llu outpoint=%s:%u spender=%s", (unsigned)o.what, (unsigned long long)o.n, a,
            (unsigned)ce->outpoint.vout, b);
    for (j = 0; j < o.n_act; j++) {
        const gz_chw_act_t *x = &o.act[j];
        if (x->kind == GZ_CHW_ACT_BROADCAST) {
            const gz_chw_pen_t *p = &f->pen[x->pen];
            gz_chpf_claim_t c;
            int sent;
            /* the same spend reported again (a mempool, then each block): already answered;
             * sending again is resend_all's (rev2nd203 M-R2-1) */
            if (is_pending(w, p->txid)) continue;
            sent = send_pen(w, f, x->pen);
            hex_rev(p->txid, a);
            hex_rev(p->prev_txid, b);
            gzp_log("lwatch-penalty target=%u txid=%s spends=%s:%u in=%llu out=%llu fee=%llu sent=%d", p->target, a, b,
                    (unsigned)p->prev_vout, (unsigned long long)p->in_value, (unsigned long long)p->out_value,
                    (unsigned long long)p->fee, sent);
            pend(w, fi, x->pen, p);
            /* one claim per ladder, naming its rung 0: any rung of it confirmed proves it
             * (gz_chpf_claim_fact), and the node holds CHP_LWC_MAX claims */
            if (!first_rung(f, x->pen)) continue;
            memset(&c, 0, sizeof c);
            c.kind = o.what == GZ_CHW_SECOND_STAGE ? GZ_CHPF_CLAIM_SECOND : GZ_CHPF_CLAIM_BREACH;
            memcpy(c.funding_txid, f->funding_txid, 32);
            c.funding_vout = f->funding_vout;
            c.n = o.n;
            memcpy(c.spender, ce->txid, 32);
            memcpy(c.penalty_txid, p->txid, 32);
            c.height = w->tip;
            c.written_while_locked = 1;
            gzp_log("lwatch-claim written=%d txid=%s sent=%d", gzp_pfile_log_append(w->pf, &c) == 0, a, sent);
        } else if (x->kind == GZ_CHW_ACT_WATCH) {
            gzp_hex(x->txid, 32, a);
            gzp_log("lwatch-watch-outpoint txid=%s vout=%u", a, (unsigned)x->vout);
            if (gzp_chain_watch_outpoint(w->chain, x->txid, x->vout, 1, 0) != 0) {
                gzp_log("lwatch-watch-refused txid=%s vout=%u", a, (unsigned)x->vout);
                w->watch_refused++;   /* loud: what waits on it never comes (L-2) */
            }
        }
    }
}

/* GZ_CHAIN_SPEND_ONE_SOURCE (event.h; fix round 3, D-chainwire-17): one chain source's spend, its key-path
 * signature verified, the others not agreeing. A revoked commitment's penalties are sent (the network refuses
 * them unless the commitment is really out); nothing is written, pended or watched: no claim, no pending penalty,
 * no new watch. The agreed report, when it comes, is an OUTPOINT_SPENT and act_on does all of it. */
static void act_one_source(gzp_lwatch_t *w, uint32_t fi, const gz_chain_event_t *ce)
{
    gz_chw_file_t *f = &FILES[fi];
    static gz_chw_out_t o;
    char a[65], b[65];
    gz_chw_on_spend(f, NULL, 0, ce->outpoint.txid, ce->outpoint.vout, ce->txid, &o);
    if (o.what == GZ_CHW_NONE) return;
    hex_rev(ce->outpoint.txid, a);
    hex_rev(ce->txid, b);
    gzp_log("lwatch-spent-one-source what=%u outpoint=%s:%u spender=%s", (unsigned)o.what, a,
            (unsigned)ce->outpoint.vout, b);
    if (o.what != GZ_CHW_BREACH) return;
    for (uint32_t j = 0; j < o.n_act; j++) {
        if (o.act[j].kind != GZ_CHW_ACT_BROADCAST) continue;
        hex_rev(f->pen[o.act[j].pen].txid, a);
        gzp_log("lwatch-penalty-one-source txid=%s sent=%d", a, send_pen(w, f, o.act[j].pen));
    }
}

static void on_event(gzp_lwatch_t *w, const gz_event_t *ev)
{
    uint32_t i;
    if (ev->kind != GZ_EVENT_CHAIN) return;
    if (ev->u.chain.kind == GZ_CHAIN_SPEND_ONE_SOURCE) {
        /* one source's verified spend (fix round 3): a breach's penalties sent, nothing else; the payout
         * engines and the pending penalties see agreed reports only */
        for (i = 0; i < w->n_ch; i++) act_one_source(w, i, &ev->u.chain);
        return;
    }
    x_event(ev);   /* design 2: the payout engines see every chain report */
    if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP) {
        int newer = ev->u.chain.height > w->tip;
        w->tip = ev->u.chain.height;
        if (newer) resend_all(w);   /* exit.md 5.4: every block until it confirms */
        /* IL-8: until Q11 a diagnostic line, never called a reminder: at unlock_by - WAKE_LEAD and every 6 blocks
         * [MILESTONE-ONLY] (Q11's notification replaces it) */
        if (newer && w->unlock_by && w->tip + GZP_LW_WAKE_LEAD >= w->unlock_by &&
            (!w->unlock_said_at || w->tip >= w->unlock_said_at + 6u)) {
            w->unlock_said_at = w->tip;
            gzp_log("unlock-needed unlock_by=%u tip=%u", (unsigned)w->unlock_by, (unsigned)w->tip);
        }
        return;
    }
    if (ev->u.chain.kind != GZ_CHAIN_OUTPOINT_SPENT) return;
    pending_spent(w, &ev->u.chain);
    for (i = 0; i < w->n_ch; i++) act_on(w, i, &ev->u.chain);
}

size_t gzp_lwatch_pollfds(gzp_lwatch_t *w, struct pollfd *fds, size_t cap, int *timeout)
{
    size_t n = 0;
    if (w->running && cap > n && gzp_chain_fd(w->chain) >= 0) {
        fds[n].fd = gzp_chain_fd(w->chain);
        fds[n].events = POLLIN;
        fds[n].revents = 0;
        n++;
    }
#ifdef GZP_TEST_BUILD
    if (w->test_commands && !w->in_eof && cap > n) {   /* also while nobody watches: the run's clock moves (test_line) */
        fds[n].fd = 0;
        fds[n].events = POLLIN;
        fds[n].revents = 0;
        n++;
    }
#endif
    if (w->running) {
        int t = gzp_chain_timeout(w->chain, 0);
        if (t >= 0 && (*timeout < 0 || t < *timeout)) *timeout = t;
    }
    return n;
}

#ifdef GZP_TEST_BUILD
/* A txid or block hash in display order, to internal. */
static int txid_disp(const char *s, uint8_t out[32])
{
    uint8_t r[32];
    if (strlen(s) != 64 || !gzp_unhex(s, 64, r, 32)) return 0;
    for (int i = 0; i < 32; i++) out[i] = r[31 - i];
    return 1;
}

/* Test build: "chain-spend OUTPOINT_TXID VOUT SPENDER_TXID [CONFIRMATIONS]"
 * and "tip H", as the executor's test commands give them (display order);
 * and for the design-2 engines "tip H HASH", "synced H HASH", "wsynced TXID
 * V", "txconf TXID HEIGHT CONF", "spent TXID V SPENDER HEIGHT CONF", "result
 * TXID ok". "clock-ahead S", the run's clock (runclock.h), is answered as the
 * executor answers it, by every locked program: a host, or a member nobody
 * watches for, has no running watcher and takes no other command. */
static void test_line(gzp_lwatch_t *w, char *line)
{
    gz_event_t ev;
    char *sv = NULL, *word = strtok_r(line, " ", &sv), *a1 = strtok_r(NULL, " ", &sv), *a2 = strtok_r(NULL, " ", &sv),
         *a3 = strtok_r(NULL, " ", &sv), *a4 = strtok_r(NULL, " ", &sv);
    if (word && !strcmp(word, "clock-ahead") && a1) {
        gzp_log("test-clock ahead=%s ok=%d", a1, gzp_run_clock_word(a1));
        return;
    }
    if (!w->running) {
        if (word) gzp_log("lwatch-test-command refused why=nobody_watches command=%s", word);
        return;
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    if (word && !strcmp(word, "chain-spend") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
        gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        ev.u.chain.confirmations = a4 ? (uint32_t)strtoul(a4, NULL, 10) : 1;
        gzp_log("lwatch-test-chain-spend vout=%u confirmations=%u", ev.u.chain.outpoint.vout,
                ev.u.chain.confirmations);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "chain-spend-one") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
               gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        /* "chain-spend-one OUTPOINT_TXID VOUT SPENDER_TXID": one chain source's verified spend (fix round 3) */
        ev.u.chain.kind = GZ_CHAIN_SPEND_ONE_SOURCE;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        gzp_log("lwatch-test-chain-spend-one vout=%u", ev.u.chain.outpoint.vout);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "tip") && a1) {
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = (uint32_t)strtoul(a1, NULL, 10);
        if (a2 && strlen(a2) == 64 && !txid_disp(a2, ev.u.chain.block_hash)) return;
        gzp_log("lwatch-test-tip height=%u", ev.u.chain.height);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "synced") && a1 && a2 && txid_disp(a2, ev.u.chain.block_hash)) {
        /* "synced H HASH": the view has caught up with tip H */
        ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
        ev.u.chain.height = (uint32_t)strtoul(a1, NULL, 10);
        gzp_log("lwatch-test-synced height=%u", ev.u.chain.height);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "wsynced") && a1 && a2 && txid_disp(a1, ev.u.chain.outpoint.txid)) {
        /* "wsynced TXID V": the watch on that outpoint is answered (unspent) */
        ev.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        gzp_log("lwatch-test-wsynced vout=%u", ev.u.chain.outpoint.vout);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "txconf") && a1 && a2 && a3 && txid_disp(a1, ev.u.chain.txid)) {
        /* "txconf TXID HEIGHT CONF" */
        ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
        ev.u.chain.height = (uint32_t)strtoul(a2, NULL, 10);
        ev.u.chain.confirmations = (uint32_t)strtoul(a3, NULL, 10);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "spent") && a1 && a2 && a3 && txid_disp(a1, ev.u.chain.outpoint.txid) &&
               txid_disp(a3, ev.u.chain.txid)) {
        /* "spent OUTPOINT_TXID V SPENDER HEIGHT CONF", all display order */
        char *a5 = strtok_r(NULL, " ", &sv);
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        ev.u.chain.height = a4 ? (uint32_t)strtoul(a4, NULL, 10) : 0;
        ev.u.chain.confirmations = a5 ? (uint32_t)strtoul(a5, NULL, 10) : 1;
        on_event(w, &ev);
    } else if (word && !strcmp(word, "result") && a1 && a2 && txid_disp(a1, ev.u.chain.txid)) {
        /* "result TXID ok|fee|nonfinal|missing|other" */
        ev.u.chain.kind = GZ_CHAIN_BROADCAST_RESULT;
        ev.u.chain.outcome = !strcmp(a2, "ok") ? GZ_BROADCAST_ACCEPTED : GZ_BROADCAST_REFUSED;
        if (ev.u.chain.outcome == GZ_BROADCAST_REFUSED) {
            ev.u.chain.reason.data = (const uint8_t *)a2;
            ev.u.chain.reason.len = strlen(a2);
            ev.u.chain.refusal = gzp_refusal_class(a2);   /* "fee", "nonfinal", "missing", else other */
        }
        on_event(w, &ev);
    }
}

static void read_lines(gzp_lwatch_t *w)
{
    /* One read per readiness (standard input may be blocking), then every
     * whole line that is in. */
    char *nl;
    if (w->in_len < sizeof w->in - 1) {
        ssize_t r = read(0, w->in + w->in_len, sizeof w->in - 1 - w->in_len);
        if (r > 0) w->in_len += (size_t)r;
        else if (r == 0) w->in_eof = 1;
    }
    while ((nl = memchr(w->in, '\n', w->in_len)) != NULL) {
        size_t n = (size_t)(nl - w->in) + 1;
        *nl = 0;
        test_line(w, w->in);
        memmove(w->in, w->in + n, w->in_len - n);
        w->in_len -= n;
    }
    if (w->in_len == sizeof w->in - 1) w->in_len = 0;   /* a line too long for the buffer: dropped */
}
#endif

void gzp_lwatch_dispatch(gzp_lwatch_t *w, const struct pollfd *fds, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (!fds[i].revents) continue;
#ifdef GZP_TEST_BUILD
        if (fds[i].fd == 0 && w->test_commands) {
            read_lines(w);
            continue;
        }
#endif
    }
    if (!w->running) return;
    (void)gzp_chain_retry(w->chain);
    for (;;) {
        gz_event_t ev;
        if (!gzp_chain_take(w->chain, &ev)) break;
        on_event(w, &ev);
    }
}

/* ---- the unlocked node's side ---------------------------------------------- */

int gzp_lwatch_entry_of(const gz_record_t *r, gz_chpf_entry_t *e)
{
    gz_bytes_t v;
    uint32_t flags;
    size_t cnt;
    if (r->type != S3_TYPE) return 0;
    if (gz_rec_find(r->bytes, 4, &v) != 1 || v.len != 4) return -1;
    flags = gz_get_u32(v.data);
    if (!(flags & GZ_CHE_REC_S3)) return -1;
    if (gz_rec_find(r->bytes, 10, &v) != 1) return 0;   /* the host's S3: no penalties */
    {   /* field 11, the family of field 10's spends (spec/safety-rule.md 3b, AX-R1): absent (a record written before
         * the register: penalties), or AX-1 admitted by the register; any other label is never acted on */
        gz_bytes_t ax = {NULL, 0};
        int has_ax = gz_rec_find(r->bytes, 11, &ax);
        GZ_AX_LABEL(PENALTY);
        if (has_ax < 0 || (has_ax && ax.len != 2)) return -1;
        if (has_ax && (((uint32_t)ax.data[0] << 8) | ax.data[1]) != GZ_AX_PENALTY) return -2;
        if (gz_ax_admit(GZ_AX_PENALTY) != GZ_AX_OK) return -2;
    }
    if (v.len == 0 || v.len % sizeof e->pen[0] != 0 || (cnt = v.len / sizeof e->pen[0]) > GZ_CH_MAX_PENALTY) return -1;
    memset(e, 0, sizeof *e);
    memcpy(e->pen, v.data, v.len);
    e->n_pen = (uint32_t)cnt;
    if (gz_rec_find(r->bytes, 8, &v) != 1 || v.len != 8) return -1;
    e->n = gz_get_u64(v.data);
    if (gz_rec_find(r->bytes, 2, &v) != 1 || v.len != 32) return -1;
    /* The channel's output (channel.md CN-1a). Field 28 absent: a leaf pair's channel, output 0 of the leaf
     * transaction, whose txid is the channel id. Present: a solo tree's, that index of the member's last tree
     * transaction; the id is BOLT 2's, the txid with its last two bytes XORed with the index, so the txid is the
     * id with the index taken out again (core/node/chanterms.c gz_ct_channel_id). Its neighbour's channel is
     * another output of the same transaction: watching output 0 would watch the wrong coin (D-solo4b-26). */
    {
        gz_bytes_t op = {NULL, 0};
        uint32_t vout = 0;
        int has = gz_rec_find(r->bytes, 28, &op);
        if (has < 0 || (has && op.len != 4)) return -1;
        if (has) vout = gz_get_u32(op.data);
        if (vout >= GZ_TREE_MAX_OUTPUTS - 1u) return -1;   /* as the node's terms: an index a tree transaction has */
        memcpy(e->funding_txid, v.data, 32);
        e->funding_txid[30] ^= (uint8_t)(vout >> 8);
        e->funding_txid[31] ^= (uint8_t)vout;
        e->funding_vout = vout;
    }
    memcpy(e->trigger, e->pen[0].prev_txid, 32);
    return 1;
}

int gzp_lwatch_entry_same(const uint8_t txid[32], uint32_t vout, uint64_t n, const gz_chpf_entry_t *e)
{
    return n == e->n && vout == e->funding_vout && memcmp(txid, e->funding_txid, 32) == 0;
}

/* The claims of the last locked run, read at unlock and given to the node
 * (rev2nd203 M-6), which records and checks them. */
#define MAX_CLAIMS 64u
static gz_chpf_claim_t CLAIMS[MAX_CLAIMS];
static uint32_t N_CLAIMS;

static void claim_one(void *ctx, const gz_chpf_claim_t *c)
{
    char a[65];
    (void)ctx;
    hex_rev(c->penalty_txid, a);
    gzp_log("lwatch-claim-loaded kind=%u n=%llu penalty=%s written_while_locked=%u chain_checked=0 "
            "shown=reported_while_locked_not_checked",
            c->kind, (unsigned long long)c->n, a, (unsigned)c->written_while_locked);
    if (N_CLAIMS < MAX_CLAIMS) CLAIMS[N_CLAIMS++] = *c;
    else gzp_log("lwatch-claims-full");
}

uint64_t gzp_lwatch_claims_load(gzp_pfile_t *pf)
{
    N_CLAIMS = 0;
    if (!pf || !pf->kb) return 0;
    return gzp_pfile_log_each(pf, claim_one, NULL);
}

uint32_t gzp_lwatch_claims_n(void)
{
    return N_CLAIMS;
}

const gz_chpf_claim_t *gzp_lwatch_claim(uint32_t i)
{
    return i < N_CLAIMS ? &CLAIMS[i] : NULL;
}

void gzp_lwatch_to_api(const gzp_lwatch_t *w, struct gzp_api *api)
{
    api->lw_runs = w->status_runs;
    api->lw_reason = w->status_reason;
    api->lw_watching = w->n_ch > 0;
    api->lw_take_out = w->status_take_out;
    api->lw_unlock_by = w->unlock_by;
    api->lw_payment_secret = w->n_payment_deadlines > 0;
    api->lw_left_out = w->n_step_deadlines > 0;
}

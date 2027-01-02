/* The exit engines in the composite (P4, core half; docs/notes/p4-exit-wiring.md):
 * their memory and budget, the Live hand-off, leaving alone through the
 * node's commands, the M5 gate from the composite's channel state, the
 * BROADCAST_PACKAGE the composite lets through from the Exit area, and a
 * restart in the middle of a path. Over a T1 tree at depth 2 built with the
 * test keys; the signatures are fixed bytes the stand-in verifier accepts.
 * THE KEYS ARE TEST KEYS. */
#include "../tree/tree_test.h"
#include "node_test.h"
#include "internal.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/feecap.h"
#include "gazpacho/tree_import.h"
#include "gazpacho/view.h"
#include "gazpacho/node_lock.h"
#include "gazpacho/node_read.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/signing.h"

#define END (290000u + 180u)

static gz_tree_t TREE;
static gz_tree_params_t P;
static uint8_t SIGS[GZ_TREE_MAX_NODES][64];
static gz_tree_crypto_t CR;
static uint8_t HOSTK[33], MEM[16][33];
static uint32_t NMEM;
static uint8_t SCOPE[32];
static const char *FUND_LABEL = "gazpacho test funding";
static int INJ_ROUND;
static uint8_t FSCRIPT[34];

static int ok_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)ctx; (void)tx; (void)len; (void)amount; (void)script;
    return 1;
}

static void build(uint32_t n)
{
    gz_terms_outer_t t;
    gz_tree_build_in_t in;
    uint8_t internal[32], okey[32];
    char label[64];
    t1_terms(&t);
    t.target = 16;
    gz_tree_secp_crypto(test_ctx(), &CR);
    test_pub("host", HOSTK);
    for (uint32_t i = 0; i < n; i++) {
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, MEM[i]);
    }
    if (gz_tree_params(&t, n, &P) != GZ_TREE_P_OK) abort();
    memset(&in, 0, sizeof in);
    in.levels = P.levels;
    in.n_levels = P.n_levels;
    in.fixed_levels = P.D;
    in.n_members = n;
    in.host_key = HOSTK;
    in.member_keys = (const uint8_t(*)[33])MEM;
    in.end_height = END;
    in.tree_feerate = P.tree_feerate;
    in.lstock_csv = 144;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), in.funding_txid);
    in.funding_amount = P.funding_amount;
    if (!CR.agg_tweak(CR.ctx, HOSTK, (const uint8_t(*)[33])MEM, n, NULL, internal, okey)) abort();
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, okey, 32);
    memcpy(FSCRIPT, in.funding_script, 34);
    if (gz_tree_build(&in, &CR, &TREE) != GZ_TREE_B_OK) abort();
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        for (int j = 0; j < 64; j++) SIGS[i][j] = (uint8_t)(i * 7 + j + 1);
    NMEM = n;
    memset(SCOPE, 0x5c, sizeof SCOPE);
}

static gz_xe_tree_in_t tin(void)
{
    gz_xe_tree_in_t r;
    memset(&r, 0, sizeof r);
    memcpy(r.scope, SCOPE, 32);
    r.tree = &TREE;
    r.sigs = (const uint8_t(*)[64])SIGS;
    r.member_keys = (const uint8_t(*)[33])MEM;
    r.n_members = NMEM;
    r.end_height = END;
    r.c = gz_exit_signet();
    r.verify = ok_verify;
    return r;
}

static void *EXIT_MEM;

static uint64_t EXIT_FEE_CAP;   /* B0-10: node_with_exits's cfg.auto_fee_cap_sat (0: the default) */

static void node_with_exits(h_t *h, int host, int with_mem)
{
    h_init(h, host, 0);
    h->cfg.auto_fee_cap_sat = EXIT_FEE_CAP;
    if (with_mem) {
        if (!EXIT_MEM) EXIT_MEM = calloc(1, gz_node_exit_size());
        memset(EXIT_MEM, 0, gz_node_exit_size());
        h->cfg.exit_mem = EXIT_MEM;
        h->cfg.exit_mem_size = gz_node_exit_size();
    }
    h->cfg.tip = 290000;
    h_new_node(h);                  /* again, with the exit memory and the tip in its config */
    CHECK(h_start(h) == GZ_OK);
}

/* The Live hand-off, in the exit engine's own bracket, as the funding
 * engine's report will run it (armed, then a test command). */
static gz_xe_tree_in_t LIVE_IN;
static void go_live(h_t *h, uint32_t member)
{
    LIVE_IN = tin();
    gz_c_test_exit_arm((gz_node_t *)h->n, &LIVE_IN, member, MEM[member]);
    h_cmd(h, GZ_TE_CMD_EXIT_LIVE, NULL, 0);
}

/* The preview's id from its answer (16.3): the last "preview_id" the log
 * holds since `from`, as 16 bytes; 0 if none. */
static int said_preview_id(const h_t *h, size_t from, uint8_t id[16])
{
    int got = 0;
    for (size_t i = from; i < h->n_log; i++) {
        const char *p;
        if (h->log[i].a.kind != GZ_ACTION_NOTIFY || (p = strstr(h->log[i].text, "\"preview_id\":\"")) == NULL) continue;
        p += 14;
        got = 1;
        for (int k = 0; k < 32 && got; k++) {
            int v = (p[k] >= '0' && p[k] <= '9') ? p[k] - '0' : (p[k] >= 'a' && p[k] <= 'f') ? p[k] - 'a' + 10 : -1;
            if (v < 0) got = 0;
            else if (k & 1) id[k / 2] |= (uint8_t)v;
            else id[k / 2] = (uint8_t)(v << 4);
        }
        if (got && p[32] != '"') got = 0;
    }
    return got;
}

/* A confirm with the given preview id (NULL: none) and amount (< 0: none). */
static gz_status_t leave_with(h_t *h, const uint8_t *id, int64_t amount)
{
    uint8_t a8[8];
    h_arg_t a[3] = {{12, SCOPE, 32}};
    size_t n = 1;
    if (id) a[n++] = (h_arg_t){14, id, 16};
    if (amount >= 0) {
        gz_put_u64(a8, (uint64_t)amount);
        a[n++] = (h_arg_t){16, a8, 8};
    }
    return h_cmd(h, GZ_CMD_LEAVE_ALONE, a, n);
}

/* Leave-alone as the program sends it: the confirm echoes the preview's id
 * and its amount (0 in the tree half), when the preview gave one. */
static gz_status_t leave(h_t *h, uint16_t code)
{
    h_arg_t a[1] = {{12, SCOPE, 32}};
    uint8_t id[16];
    size_t m;
    if (code != GZ_CMD_LEAVE_ALONE) return h_cmd(h, code, a, 1);
    m = h_mark(h);
    h_cmd(h, GZ_CMD_LEAVE_ALONE_PREVIEW, a, 1);
    return leave_with(h, said_preview_id(h, m, id) ? id : NULL, 0);
}

/* ---- 1. sizes and budgets ------------------------------------------------ */

static void test_sizes(void)
{
    CHECK(GZ_NODE_MAX_EXITS == 4);
    CHECK(GZ_NODE_EXIT_PLANS == 16);
    /* The one table (GZ_NODE_EXIT_PLANS engines), then the host's part of it (P5) or a member's acked attempts
     * in the same place, aligned for it: no more. */
    const size_t part = sizeof(struct xs_hmem) > XS_ATTEMPTS * sizeof(xs_att_t) ? sizeof(struct xs_hmem) : XS_ATTEMPTS * sizeof(xs_att_t);
    CHECK(gz_node_exit_size() >= GZ_NODE_EXIT_PLANS * sizeof(gz_xe_t) + part);
    CHECK(gz_node_exit_size() < GZ_NODE_EXIT_PLANS * sizeof(gz_xe_t) + part + _Alignof(struct xs_hmem));
    CHECK(GZ_NODE_EXIT_WATCHES == 4u * 3u * (8u + 2u));
    CHECK(GZ_NODE_MAX_WATCHES >= 2 * TE_MAX_WATCHES + GZ_NODE_MAX_SLOTS * TS_MAX_WATCHES +
                                    GZ_NODE_FUNDING_WATCHES + GZ_NODE_EXIT_WATCHES + CHP_MAX_WATCHES);
    /* The host's recovery's budget (P5) is the larger: GZ_NODE_EXIT_SLOTS of GZ_NODE_EXIT_HOST_WATCHES; the
     * cooperative close's own (closeslot.c) on top, used only with its memory. */
    CHECK(GZ_NODE_MAX_WATCHES == 2 * TE_MAX_WATCHES + GZ_NODE_MAX_SLOTS * TS_MAX_WATCHES + GZ_NODE_FUNDING_WATCHES +
                                     GZ_NODE_EXIT_SLOTS * GZ_NODE_EXIT_HOST_WATCHES + GZ_NODE_CLOSE_WATCHES);
    /* A member's exit engines and channel part fit the same share (a host's channel part watches nothing). */
    CHECK(GZ_NODE_EXIT_WATCHES + CHP_MAX_WATCHES <= GZ_NODE_EXIT_SLOTS * GZ_NODE_EXIT_HOST_WATCHES);
    /* qrstack M-1: a channel's slots hold its funding output and every penalty input of a breach with the most
     * payments, with the locked watcher's claims counted apart: claims never take a live penalty's slot. Under the
     * ladder profile (10.3a) a ladder's rungs share their input's slot (watch_outpoint keys on the outpoint): the
     * to_local, and each payment's output and its HTLC transaction's.
     * Since channel.md 10.3b rule 8: those inputs for each of the CHP_BREACHES breaches recorded and for one
     * commitment more, the confirmed one over the table, so that none of them ever gives way to another. */
    CHECK(CHP_CH_WATCHES == 1u + (CHP_BREACHES + 1u) * (1u + 2u * GZ_CH_MAX_PENDING) + CHP_LWC_MAX);
    CHECK(CHP_MAX_WATCHES == GZ_NODE_MAX_CHANNELS * (1u + (CHP_BREACHES + 1u) * (1u + 2u * GZ_CH_MAX_PENDING) + CHP_LWC_MAX));
    CHECK(CHP_RESENDS == (CHP_BREACHES + 1u) * GZ_CH_MAX_PENALTY);
    CHECK(GZ_NODE_MAX_WATCHES <= 1024);        /* the program's chain worker holds 1024 (GZP_MAX_WATCHES, P5) */
}

/* ---- 2. no exit memory: leave-alone answers 503 -------------------------- */

static void test_no_memory(void)
{
    h_t h;
    node_with_exits(&h, 0, 0);
    build(4);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 503 exit_unavailable"));
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 503 exit_unavailable"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 3. a factory the node does not hold: 404 ---------------------------- */

static void test_unknown(void)
{
    h_t h;
    node_with_exits(&h, 0, 1);
    build(4);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 404 no_such_factory"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 4. Live, preview, leave, again; a restart mid-path ------------------ */

static void test_leave_alone(void)
{
    h_t h;
    int m0 = -1;
    node_with_exits(&h, 0, 1);
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    go_live(&h, (uint32_t)m0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);           /* the plan, saved at Live */
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 200"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);        /* a preview starts nothing */
    /* The chain view's tip and its sync, so the engine may decide. */
    {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = 290000;
        h_event(&h, &ev);
    }
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 202"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    CHECK(h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) >= 2);    /* the path's watches, through the registry */
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 already_exiting"));
    /* A restart: the plan and the start load (areas 0x0007 and 0x0008 are
     * read, not corrupt), and the watches are set again. */
    m = h_mark(&h);
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) >= 2);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- spec/exit.md C-9 (register row 232): the funding void ends the member's planned exit ---- */

/* exit_ended records the journal holds, and how many say ended_how `how`. */
static size_t ended_with(const h_t *h, uint8_t how)
{
    size_t n = 0;
    for (size_t b = 0; b < h->n_batches; b++)
        for (size_t k = 0; k < h->batches[b].n; k++) {
            gz_bytes_t v;
            if (h->batches[b].recs[k].type != GZ_XE_REC_ENDED) continue;
            if (gz_rec_find(h->batches[b].recs[k].bytes, 2, &v) == 1 && v.len == 1 && v.data[0] == how) n++;
        }
    return n;
}

static void node_with_signing(h_t *h);

static void test_void_ends_exit(void)
{
    h_t h;
    int m0 = -1;
    uint8_t ftx[32], in0[36], dbl[32];
    node_with_signing(&h);
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    go_live(&h, (uint32_t)m0);
    gz_node_t *c = (gz_node_t *)h.n;
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1 && h_records_of(&h, GZ_XE_REC_ENDED) == 0 && c->fund_on);
    if (!c->fund_on) { h_free(&h); return; }
    /* the factory's live-funding guard, LIVE and watching (as the funding engine arms it at Live) */
    memset(ftx, 0xc9, 32);
    memset(in0, 0x4c, 36);
    in0[32] = 1; in0[33] = 0; in0[34] = 0; in0[35] = 0;   /* vout 1, as watches.c keys it */
    memset(dbl, 0xdb, 32);
    gz_fund_guard_t *g = &c->fund->guard[0];
    memset(g, 0, sizeof *g);
    g->used = 1; g->state = GZ_FUND_G_LIVE; g->seq = ++c->fund->guard_seq;
    memcpy(g->scope, SCOPE, 32);
    memcpy(g->funding.txid, ftx, 32);
    g->n_in = 1; memcpy(g->ins[0], in0, 36);
    g->depth = 3; g->conf = 3; g->conf_height = 289998; g->conf_known = 1; g->watching = 1; g->synced = 3;
    {   /* its watches, held by the funding engine in the node's registry (watches.c) */
        gz_action_t wa;
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_TX;
        memcpy(wa.u.watch_tx.txid, ftx, 32);
        wa.u.watch_tx.depth = 3;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_OUTPOINT;
        memcpy(wa.u.watch_outpoint.outpoint.txid, in0, 32);
        wa.u.watch_outpoint.outpoint.vout = 1;
        wa.u.watch_outpoint.depth = 3;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        c->fund->n_watches += 2;
    }
    {   /* and its LIVE record in the journal, as the Live batch saves it, so that a restart loads the VOID onto it */
        uint8_t rb[256], st1 = GZ_FUND_G_LIVE, fo[36], d4[4], t4[4];
        size_t at = 0;
        memcpy(fo, ftx, 32);
        memset(fo + 32, 0, 4);
        gz_put_u32(d4, 3);
        gz_put_u32(t4, 289998);
        gz_rec_put(rb, sizeof rb, &at, 2, SCOPE, 32);
        gz_rec_put(rb, sizeof rb, &at, 4, fo, 36);
        gz_rec_put(rb, sizeof rb, &at, 6, &st1, 1);
        gz_rec_put(rb, sizeof rb, &at, 8, in0, 36);
        gz_rec_put(rb, sizeof rb, &at, 10, d4, 4);
        gz_rec_put(rb, sizeof rb, &at, 12, t4, 4);
        h_add_batch(&h, h.incarnation, ++h.seq, GZ_FUND_REC_GUARD, rb, at);
    }
    /* reorganised out, then input 0 spent by another transaction buried at the depth */
    size_t m = h_mark(&h);
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    CHECK(h_event(&h, &ev) == GZ_OK);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, in0, 32);
    ev.u.chain.outpoint.vout = 1;
    memcpy(ev.u.chain.txid, dbl, 32);
    ev.u.chain.confirmations = 3;
    ev.u.chain.height = 290000;
    CHECK(h_event(&h, &ev) == GZ_OK);
    for (int i = 0; i < 8 && !h_said(&h, m, "void-exit-ended"); i++) {
        uint64_t t = h_last_timer(&h, m);
        if (t) CHECK(h_timer(&h, t) == GZ_OK);
    }
    CHECK(h_said(&h, m, "void_funding funding_double_spent") && h_said(&h, m, "lost=0"));
    CHECK(h_said(&h, m, "void-exit-ended scope=5c5c5c5c"));                               /* RULE-NODE:VOID_ENDS_EXIT */
    CHECK(!h_said(&h, m, "void-no-exit-engine") && !h_said(&h, m, "void-exit-already-ended"));
    CHECK(ended_with(&h, GZ_XE_END_VOID_FUNDING) == 1 && h_records_of(&h, GZ_XE_REC_ENDED) == 1 &&
          h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    CHECK(gz_fund_guard_state(c->fund, SCOPE, NULL) == GZ_FUND_G_VOID && gz_fd_payments_stopped(c, SCOPE) == 1);
    /* leaving alone is refused now: the exit has ended */
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(!h_said(&h, m, "result 202") && h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    /* A crash between the guard's VOID record and the exit engine's exit_ended (separate batches; revcrb M-1): the
     * journal cut after the VOID batch. At the restart the exit engine is armed again, until the first tip ends it
     * void_funding; leaving alone is refused before and after. */
    size_t vb = SIZE_MAX, eb = SIZE_MAX;
    for (size_t b = 0; b < h.n_batches; b++)
        for (size_t k = 0; k < h.batches[b].n; k++) {
            gz_bytes_t v;
            if (h.batches[b].recs[k].type == GZ_FUND_REC_GUARD && gz_rec_find(h.batches[b].recs[k].bytes, 6, &v) == 1 &&
                v.len == 1 && v.data[0] == GZ_FUND_G_VOID)
                vb = b;
            if (h.batches[b].recs[k].type == GZ_XE_REC_ENDED) eb = b;
        }
    CHECK(vb != SIZE_MAX && eb != SIZE_MAX && vb < eb);   /* the window exists: two batches */
    if (vb == SIZE_MAX || eb == SIZE_MAX || vb >= eb) { h_free(&h); return; }
    for (size_t b = eb; b < h.n_batches; b++) {   /* the crash: nothing from the exit_ended batch on */
        for (size_t k = 0; k < h.batches[b].n; k++) free((void *)h.batches[b].recs[k].bytes.data);
        free(h.batches[b].recs);
    }
    h.n_batches = eb;
    h.n_pending = 0;
    CHECK(h_restart(&h) == GZ_OK);
    c = (gz_node_t *)h.n;
    CHECK(ended_with(&h, GZ_XE_END_VOID_FUNDING) == 0 && gz_xs_void_pending(c, SCOPE) == 1);   /* armed again */
    CHECK(gz_fund_guard_state(c->fund, SCOPE, NULL) == GZ_FUND_G_VOID && gz_fd_payments_stopped(c, SCOPE) == 1);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 already_exiting") && h_records_of(&h, GZ_XE_REC_STARTED) == 0);           /* RULE-NODE:VOID_NO_LEAVE */
    m = h_mark(&h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 290001;
    CHECK(h_event(&h, &ev) == GZ_OK);
    CHECK(h_said(&h, m, "void-exit-ended scope=5c5c5c5c"));                         /* RULE-NODE:VOID_REENDED_AT_START */
    CHECK(ended_with(&h, GZ_XE_END_VOID_FUNDING) == 1 && h_records_of(&h, GZ_XE_REC_ENDED) == 1 &&
          gz_xs_void_pending(c, SCOPE) == 0);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 already_exiting") && h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    /* once: a later start and tip write nothing more */
    CHECK(h_restart(&h) == GZ_OK);
    c = (gz_node_t *)h.n;
    m = h_mark(&h);
    ev.u.chain.height = 290002;
    CHECK(h_event(&h, &ev) == GZ_OK);
    CHECK(!h_said(&h, m, "void-exit-") && h_records_of(&h, GZ_XE_REC_ENDED) == 1 && c->fd_void_scan == 0);
    CHECK(gz_fund_guard_state(c->fund, SCOPE, NULL) == GZ_FUND_G_VOID);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* H3 (b) of the idle lock (local-api.md 4.10; revlbb M1, D-235-2): the
 * member's exit items: their number, with chain_in_doubt after them. */
static uint32_t il_exit_items(h_t *h, uint32_t *doubt)
{
    gz_il_holds_t il;
    uint32_t n = 0;
    gz_node_il_holds(h->n, &il);
    *doubt = 0;
    for (uint32_t i = 0; i < il.n_items && i < GZ_IL_MAX_ITEMS; i++) {
        if (il.items[i].kind == GZ_IL_K_EXIT_STEP) n++;
        if (il.items[i].kind == GZ_IL_K_CHAIN_IN_DOUBT) *doubt += 1;
    }
    {   /* node_read.h: an exit under way is a watch duty of its factory, named by its scope; none when none is */
        gz_node_duty_t d[GZ_NODE_DUTIES_MAX];
        int unknown = 0;
        uint32_t nd = gz_node_duties(h->n, d, GZ_NODE_DUTIES_MAX, &unknown);
        /* Kills duty-exit-unnamed, duty-exit-as-claim */
        CHECK(!unknown && nd == (n ? 1u : 0u));
        if (nd) CHECK(d[0].why == GZ_NODE_DUTY_EXIT && memcmp(d[0].scope, SCOPE, 32) == 0);
    }
    return n;
}

/* ---- 5. the root sent: a BROADCAST_PACKAGE from the Exit area passes ----- */

static void test_package_passes(void)
{
    h_t h;
    gz_event_t ev;
    node_with_exits(&h, 0, 1);
    build(4);
    go_live(&h, 0);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 290000;
    h_event(&h, &ev);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    /* Answer every watch, then the tip: the root kickoff goes, with its child. */
    for (size_t i = 0; i < h.n_log; i++) {
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        gz_event_t s;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    size_t m = h_mark(&h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    ev.u.chain.height = 290000;
    h_event(&h, &ev);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 1);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 6. a host's factory: 409 host_factory ------------------------------- */

static void test_host(void)
{
    h_t h;
    node_with_exits(&h, 1, 1);
    build(4);
    go_live(&h, 0);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 host_factory"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 7. the M5 gate from the composite's channel state ------------------- */

static void test_m5_gate(void)
{
    h_t h;
    int has = -1;
    uint64_t bal = 1;
    node_with_exits(&h, 0, 1);
    build(4);
    gz_c_channel_state((gz_node_t *)h.n, SCOPE, &has, &bal);
    CHECK(has == 0 && bal == 0);                             /* Slice 1.5: no channel engine */
    gz_c_test_channel((gz_node_t *)h.n, SCOPE, 1, 5000);
    gz_c_channel_state((gz_node_t *)h.n, SCOPE, &has, &bal);
    CHECK(has == 1 && bal == 5000);
    go_live(&h, 0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);           /* refused: no plan */
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 not_tree_half"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 8. the factory view: exit_progress (local-api.md 16.3) -------------- */

/* The newest kind-4 object, its log index, and how many came. */
static uint8_t VF[2048];
static size_t VF_LEN, VF_AT, VF_N;
static void tap(void *hp, uint32_t kind, gz_bytes_t b, size_t at)
{
    (void)hp;
    if (kind != GZ_VIEW_FACTORY || b.len > sizeof VF) return;
    memcpy(VF, b.data, b.len);
    VF_LEN = b.len;
    VF_AT = at;
    VF_N++;
}

static int vf_field(uint64_t type, gz_bytes_t *v)
{
    gz_bytes_t all = {VF, VF_LEN};
    return gz_rec_find(all, type, v) == 1;
}

static int vf_u8(uint64_t type) { gz_bytes_t v; return vf_field(type, &v) && v.len == 1 ? v.data[0] : -1; }

static int64_t vf_u32(uint64_t type)
{
    gz_bytes_t v;
    return vf_field(type, &v) && v.len == 4 ? (int64_t)gz_get_u32(v.data) : -1;
}

/* Step i's state in the newest object, -1 if absent. */
static int vf_step(size_t i, uint8_t *kind)
{
    gz_bytes_t v;
    if (!vf_field(GZ_VFA_EXIT_STEPS, &v) || v.len % 34 != 0 || i >= v.len / 34) return -1;
    if (kind) *kind = v.data[i * 34];
    return v.data[i * 34 + 1];
}

static size_t vf_steps(void)
{
    gz_bytes_t v;
    return vf_field(GZ_VFA_EXIT_STEPS, &v) && v.len % 34 == 0 ? v.len / 34 : 0;
}

/* The log index of the newest SAVE holding a record of `type`. */
static size_t last_save_with(const h_t *h, uint32_t type)
{
    size_t at = (size_t)-1;
    for (size_t i = 0; i < h->n_log; i++) {
        if (h->log[i].a.kind != GZ_ACTION_SAVE) continue;
        for (size_t k = 0; k < h->log[i].n_records && k < 8; k++)
            if (h->log[i].types[k] == type) at = i;
    }
    return at;
}

static void chain_ev(h_t *h, gz_chain_kind_t kind, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    ev.u.chain.height = height;
    h_event(h, &ev);
}

/* The value a transaction pays, its P2A anchor left out (the anchor-only child gives it to the miners). */
static uint64_t paid_no_anchor(const uint8_t *tx, size_t len)
{
    static uint8_t bare[1u << 16];
    size_t bl;
    int wit;
    gz_tx_info_t info;
    uint64_t sum = 0;
    if (!gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !gz_tx_parse(bare, bl, &info)) return 0;
    for (size_t o = 0; o < info.n_out; o++) {
        const uint8_t *sc;
        size_t sl;
        uint64_t v = 0;
        if (!gz_tx_output(bare, bl, &info, o, &v, &sc, &sl)) return 0;
        if (!(sl == 4 && sc[0] == 0x51 && sc[1] == 0x02 && sc[2] == 0x4e && sc[3] == 0x73)) sum += v;
    }
    return sum;
}

/* B0-10 (rows 234, 239; T-B0-7): the root step's broadcast has ONE activity entry, by the app under the
 * exit's procedure, in the very batch that marks the step sent and holds its exit_spend: its txid, what it
 * pays, its fee (the funding amount less that: the tree's own fee and the anchor), the cap and the verdict. */
static void act_root_sent(h_t *h)
{
    size_t b = 0;
    const gz_xe_t *x = gz_xs_find((gz_node_t *)h->n, SCOPE);
    const gz_record_t *a = h_activity(h, GZ_ACT_EXIT_STEP_SENT, 0, &b);
    uint64_t in, paid;
    CHECK(x != NULL && a != NULL && !h_activity(h, GZ_ACT_EXIT_STEP_SENT, 1, NULL));
    if (!x || !a) return;
    in = x->plan.node[x->plan.step[0].node].in_amount;
    paid = paid_no_anchor(x->plan.step[0].tx, x->plan.step[0].len);
    CHECK(in == P.funding_amount && paid > 0 && in - paid > 240u);
    CHECK(h_act_u(a, GZ_ACTF_WHO, 0) == GZ_WHO_THE_APP && h_act_u(a, GZ_ACTF_RULE, 0) == GZ_RULE_EXIT_PROCEDURE);
    CHECK(h_act_is32(a, GZ_ACTX_TXID, x->plan.node[x->plan.step[0].node].txid));
    CHECK(h_act_u(a, 0, GZ_ACTX_AMOUNT) == paid && h_act_u(a, 0, GZ_ACTX_FEE) == in - paid);
    CHECK(h_act_u(a, 0, GZ_ACTX_FEE_CAP) == GZ_FC_DEFAULT_SAT && h_act_u(a, 0, GZ_ACTX_VERDICT) == GZ_FC_WITHIN);
    CHECK(h_act_u(a, 0, GZ_ACTX_AT_RISK) == in && h_act_u(a, 0, GZ_ACTX_HEIGHT) == 290000);
    CHECK(h_batch_has(h, b, GZ_XE_REC_STEP) && h_batch_has(h, b, GZ_XE_REC_SPEND));
}

/* B0-10 (row 239): the member's cap set to 1 sat: the root step still goes (a dated step, its fee from its
 * own input, far below what it saves: FC-2), and its entry names the fee-cap rule, the cap and the verdict. */
static void test_step_over_cap(void)
{
    h_t h;
    int m0 = -1;
    size_t b = 0;
    const gz_record_t *a;
    const gz_xe_t *x;
    EXIT_FEE_CAP = 1;
    node_with_exits(&h, 0, 1);
    EXIT_FEE_CAP = 0;
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    go_live(&h, (uint32_t)m0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    for (size_t i = 0; i < h.n_log; i++) {
        gz_event_t s;
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    size_t mk = h_mark(&h);
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);
    x = gz_xs_find((gz_node_t *)h.n, SCOPE);
    a = h_activity(&h, GZ_ACT_EXIT_STEP_SENT, 0, &b);
    CHECK(x != NULL && a != NULL && x->fee_cap == 1);
    CHECK(h_count(&h, mk, GZ_ACTION_BROADCAST_PACKAGE) == 1 && !h_activity(&h, GZ_ACT_SPEND_ASKED, 0, NULL));
    if (x && a) {
        uint64_t in = x->plan.node[x->plan.step[0].node].in_amount;
        uint64_t paid = paid_no_anchor(x->plan.step[0].tx, x->plan.step[0].len);
        CHECK(h_act_u(a, GZ_ACTF_RULE, 0) == GZ_RULE_FEE_CAP && h_act_u(a, 0, GZ_ACTX_VERDICT) == GZ_FC_RESCUE);
        CHECK(h_act_u(a, 0, GZ_ACTX_FEE_CAP) == 1 && h_act_u(a, 0, GZ_ACTX_FEE) == in - paid && in - paid > 1);
        CHECK(h_act_u(a, 0, GZ_ACTX_AT_RISK) == in && h_batch_has(&h, b, GZ_XE_REC_SPEND));
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

static void test_view(void)
{
    h_t h;
    gz_bytes_t v;
    uint8_t k = 0;
    int m0 = -1;
    node_with_exits(&h, 0, 1);
    h.on_view = tap;
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    VF_N = 0;
    go_live(&h, (uint32_t)m0);
    /* Live: the factory object, ready, its path all pending. */
    CHECK(VF_N >= 1);
    {
        gz_bytes_t all = {VF, VF_LEN};
        CHECK(gz_rec_find(all, GZ_VIEW_REC_ID, &v) == 1 && v.len >= 1);
    }
    CHECK(vf_field(GZ_VFA_FINGERPRINT, &v) && v.len == 32 && memcmp(v.data, SCOPE, 32) == 0);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_READY);
    CHECK(vf_u32(GZ_VFA_EXIT_STARTED) < 0);
    size_t n = vf_steps();
    CHECK(n == 2u + 2u);                                      /* d = 2 fixed kickoffs, the leaf kickoff, the leaf */
    for (size_t i = 0; i < n; i++) CHECK(vf_step(i, NULL) == GZ_XE_ST_PENDING);
    CHECK(vf_step(0, &k) >= 0 && k == GZ_VFA_KIND_TREE);
    CHECK(vf_step(n - 2, &k) >= 0 && k == GZ_VFA_KIND_LEAF_KICKOFF);
    CHECK(vf_step(n - 1, &k) >= 0 && k == GZ_VFA_KIND_LEAF);
    CHECK(vf_u8(GZ_VFA_EXIT_ENDED_HOW) < 0 && vf_u8(GZ_VFA_EXIT_AT_RISK) < 0);
    CHECK(VF_AT > last_save_with(&h, GZ_XE_REC_PLAN));        /* after the plan's save (rule 8) */

    /* Started: exiting, from this tip; the root due, every step left. */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_EXITING);
    CHECK(vf_u32(GZ_VFA_EXIT_STARTED) == 290000);
    CHECK(vf_step(0, NULL) == GZ_XE_ST_DUE && vf_step(1, NULL) == GZ_XE_ST_WAITING);
    CHECK(vf_u32(GZ_VFA_EXIT_BLOCKS_LEFT) == (int64_t)n);
    CHECK(vf_field(GZ_VFA_EXIT_FEE_SO_FAR, &v) && v.len == 8 && gz_get_u64(v.data) == 0);
    CHECK(VF_AT > last_save_with(&h, GZ_XE_REC_STARTED));

    /* Every watch answered, then the tip: the root goes, saved sent, and the
     * object shows it after that save. */
    for (size_t i = 0; i < h.n_log; i++) {
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        gz_event_t s;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    size_t before = VF_N;
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);
    CHECK(VF_N == before + 1);
    CHECK(vf_step(0, NULL) == GZ_XE_ST_SENT);
    CHECK(VF_AT > last_save_with(&h, GZ_XE_REC_STEP));
    act_root_sent(&h);

    /* Nothing changed: no new object. */
    before = VF_N;
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);
    CHECK(VF_N == before);

    /* A restart: the object again (rule 7), as it was, and the journaled
     * sent step rebroadcast exactly once (engineering review of #135, M6). */
    before = VF_N;
    size_t mk = h_mark(&h);
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(h_count(&h, mk, GZ_ACTION_BROADCAST_PACKAGE) == 1);
    CHECK(VF_N > before);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_EXITING && vf_u32(GZ_VFA_EXIT_STARTED) == 290000);
    CHECK(vf_step(0, NULL) == GZ_XE_ST_SENT);
    CHECK(h_activity(&h, GZ_ACT_EXIT_STEP_SENT, 0, NULL) && !h_activity(&h, GZ_ACT_EXIT_STEP_SENT, 1, NULL));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* No exit memory, or no exit held: no factory object. */
static void test_view_none(void)
{
    h_t h;
    node_with_exits(&h, 0, 0);
    h.on_view = tap;
    VF_N = 0;
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(VF_N == 0);
    h_free(&h);
    node_with_exits(&h, 0, 1);
    h.on_view = tap;
    build(4);
    gz_c_test_channel((gz_node_t *)h.n, SCOPE, 1, 5000);
    go_live(&h, 0);                                           /* refused at the M5 gate */
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(VF_N == 0);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 10. the Live hand-off from the signing engine's records -------------- */

/* A member node with the signing engine, holding the lobby (open, its terms)
 * and the completed round of factory SCOPE, injected as the engine and the
 * lobby leave them: the proposal the host signed, every final signature, the
 * member's place. The hand-off rebuilds the tree from them (the same rebuild
 * as C1) and makes the plan. */
static void *SIGN_MEM;
static gz_terms_outer_t TERMS;
static gz_tree_participant_t PARTS[17];
static uint8_t FTX[120], PROP[1 << 16];

static int yes_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)ctx; (void)tx; (void)len; (void)amount; (void)script;
    return 1;
}

static void node_with_signing(h_t *h)
{
    h_init(h, 0, 0);
    if (!EXIT_MEM) EXIT_MEM = calloc(1, gz_node_exit_size());
    memset(EXIT_MEM, 0, gz_node_exit_size());
    if (!SIGN_MEM) SIGN_MEM = calloc(1, gz_node_sign_size());
    memset(SIGN_MEM, 0, gz_node_sign_size());
    h->cfg.exit_mem = EXIT_MEM;
    h->cfg.exit_mem_size = gz_node_exit_size();
    h->cfg.secp = test_ctx();
    h->cfg.sign_mem = SIGN_MEM;
    h->cfg.sign_mem_size = gz_node_sign_size();
    h->cfg.tree_crypto = &CR;
    h->cfg.tip = 290000;
    h_new_node(h);
    CHECK(h_start(h) == GZ_OK);
}

/* The proposal's records and a stand-in signature, as an envelope. */
static size_t make_proposal(void)
{
    gz_tree_proposal_t p;
    gz_rmsg_propose_in_t in;
    uint8_t id[32], check[32], rnd[32], sig[64];
    size_t n = gz_rmsg_header(PROP, sizeof PROP, GZ_KIND_ROUND_PROPOSE, SCOPE), k;
    gz_rmsg_wr_t w;
    memset(&p, 0, sizeof p);
    memset(PARTS, 0, sizeof PARTS);
    memcpy(PARTS[0].factory_key, HOSTK, 33);
    for (uint32_t i = 0; i < NMEM; i++) memcpy(PARTS[i + 1].factory_key, MEM[i], 33);
    for (size_t i = 0; i < sizeof FTX; i++) FTX[i] = (uint8_t)i;
    p.purpose = 1;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), p.funding_txid);
    p.funding_vout = 0;
    p.funding_amount = P.funding_amount;
    memcpy(p.funding_script, FSCRIPT, 34);
    p.funding_script_len = 34;
    p.funding_tx = FTX;
    p.funding_tx_len = sizeof FTX;
    p.participants = PARTS;
    p.n_participants = NMEM + 1;
    p.n_tiers = 1;
    p.tier_sizes[0] = TREE.n_nodes;
    p.end_height = END;
    p.tree_anchors = 1;
    p.tree_feerate = P.tree_feerate;
    p.lstock_delay = 144;
    p.fixed_levels = (uint8_t)P.D;
    p.k = 1;
    p.nonces_due_ms = 60000;
    p.sigs_due_ms = 60000;
    memset(id, 0x11, 32); memset(check, 0x12, 32); memset(rnd, 0x13, 32); memset(sig, 0x14, 64);
    memset(&in, 0, sizeof in);
    in.round_id = id; in.check_id = check; in.host_random = rnd; in.p = &p;
    if (!n || !(k = gz_rmsg_propose_encode(&in, PROP + n, sizeof PROP - n))) return 0;
    gz_rmsg_wr_init(&w, PROP + n + k, sizeof PROP - n - k);
    gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
    return gz_rmsg_wr_ok(&w) ? n + k + w.n : 0;
}

/* The lobby slot and the round, as they are at Live. */
static void inject(h_t *h, uint32_t member, uint8_t state, int all_finals, int open)
{
    gz_node_t *c = (gz_node_t *)h->n;
    slot_t *s = &c->slots[0];
    gz_sign_round_t *r = &c->sign->rounds[INJ_ROUND];
    size_t n = make_proposal();
    CHECK(n > 0);
    s->kind = SLOT_KIND_LOBBY;
    s->state = open ? SLOT_OPEN : 0;
    s->host = 0;
    memcpy(s->scope, SCOPE, 32);
    s->lobby.m.terms = TERMS;
    s->lobby.m.have_terms = 1;
    memcpy(s->lobby.m.factory_key, MEM[member], 33);   /* the seat's own key (M2) */
    s->lobby.m.seat_key_saved = 1;
    memset(r, 0, sizeof *r);
    r->state = state;
    r->me = (uint8_t)(member + 1);
    memcpy(r->def.outer_digest, SCOPE, 32);
    r->def.n_items = (uint16_t)TREE.n_nodes;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), r->def.funding_txid);   /* as the engine fills it */
    r->def.funding_vout = 0;
    r->proposal_len = (uint32_t)n;
    memcpy(r->proposal, PROP, n);
    /* A member holds the finals of the items it signs, and only those (review
     * of #135, H1): its path's. Without all_finals, its leaf's is missing. */
    for (uint32_t i = 0; i < TREE.n_nodes; i++) {
        const gz_tree_node_t *nd = &TREE.node[i];
        int signs = member >= nd->first && member < (uint32_t)nd->first + nd->count;
        if (!signs) continue;
        memcpy(r->final_sig[i], SIGS[i], 64);
        r->have_final[i] = (uint8_t)(all_finals || nd->kind != GZ_NODE_LEAF_STATE);
    }
}

/* The funding outpoint of the tree built last (FUND_LABEL, output 0). */
static gz_outpoint_t fund_op(void)
{
    gz_outpoint_t o;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), o.txid);
    o.vout = 0;
    return o;
}

static void live_from_signing(h_t *h)
{
    gz_outpoint_t o = fund_op();
    gz_c_test_exit_arm_scope((gz_node_t *)h->n, SCOPE, &o);
    h_cmd(h, GZ_TE_CMD_EXIT_LIVE, NULL, 0);
}

/* The txid of the leaf transaction of `member` in the test's tree. */
static const uint8_t *leaf_txid(uint32_t member)
{
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        if (TREE.node[i].kind == GZ_NODE_LEAF_STATE && TREE.node[i].first == member) return TREE.node[i].txid;
    return NULL;
}

/* The newest factory object's last step is that leaf. */
static int path_ends_at(uint32_t member)
{
    gz_bytes_t v;
    const uint8_t *t = leaf_txid(member);
    size_t ns = vf_steps();
    return t && ns >= 2 && vf_field(GZ_VFA_EXIT_STEPS, &v) && memcmp(v.data + (ns - 1) * 34 + 2, t, 32) == 0;
}

static void test_live_rebuild(void)
{
    h_t h;
    int m0 = -1;
    build(4);
    t1_terms(&TERMS);
    TERMS.target = 16;
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }

    /* The round Live, every final held: the plan, from the rebuilt tree.
     * The signatures are fixed bytes, so the verifier is the test's. */
    node_with_signing(&h);
    h.on_view = tap;
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    VF_N = 0;
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    CHECK(VF_N >= 1 && vf_steps() == 4);
    CHECK(path_ends_at((uint32_t)m0));             /* the member's own path, in the same tree */
    CHECK(h_said(&h, 0, "exit-plan scope=5c5c5c5c steps=4"));
    {
        char want[120], hx[65];
        const uint8_t *lt = leaf_txid((uint32_t)m0);
        for (int k = 0; k < 32; k++) snprintf(hx + 2 * k, 3, "%02x", lt[31 - k]);
        snprintf(want, sizeof want, "exit-plan-step scope=5c5c5c5c i=3 txid=%s", hx);
        CHECK(h_said(&h, 0, want));                    /* said in display order */
    }
    size_t m = h_mark(&h);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 202"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);

    /* The node's own verifier (BIP 340 over the signed transaction): the
     * fixed bytes are not signatures, so no plan. */
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);

    /* The round Complete (acked; Live not yet resolved): a plan too. */
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_COMPLETE, 1, 1);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    h_free(&h);

    /* No plan: a round still signing; a final missing; no open lobby. */
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_ACTIVE, 1, 1);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    h_free(&h);
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 0, 1);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    h_free(&h);
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 0);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    h_free(&h);

    /* Another member's place in the round: its own path. */
    uint32_t m1 = m0 == 0 ? 1u : 0u;
    node_with_signing(&h);
    h.on_view = tap;
    inject(&h, m1, GZ_SIGN_ROUND_LIVE, 1, 1);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    VF_N = 0;
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    CHECK(path_ends_at(m1) && !path_ends_at((uint32_t)m0));
    h_free(&h);

    /* M2: the member's own key is its seat's; a round naming another place
     * for it gives no plan, and says why (4: not ours). */
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);
    ((gz_node_t *)h.n)->sign->rounds[0].me = (uint8_t)(m1 + 1);
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    m = h_mark(&h);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    CHECK(h_said(&h, m, "exit-no-tree") && h_said(&h, m, "why=4"));
    h_free(&h);
    free(SIGN_MEM);
    SIGN_MEM = NULL;
}

/* ---- 11. review of #135: real signatures, exact bytes, the plans table ---- */

/* Every tree transaction of the test tree (build(4), FUND_LABEL as built
 * first) signed for real, as a full round signs it: MuSig2 over the host and
 * the members below it, in tree order, with the taproot tweak of its output
 * (BIP 327 and 341, as core/signing does), from the test keys of terms.md 11.
 * Made once with libsecp256k1-zkp's MuSig2 calls and kept here as vectors, so
 * that this test makes no signer call (tools/check-signer-boundary.sh); the
 * node's own BIP 340 check verifies them (test_real_signatures). THE KEYS ARE
 * TEST KEYS. */
static const char *const REAL_SIGS[] = {
    "d5f17e6f9b4ff0a6270132bf4114b4d252e25fa126f5e985c2f2885d2fbd40630ba8443c6287728be6ffdb42be3fa85af1c6d1ca3cb2067869bc21986b10e132",
    "af9c52cbec65c5cd320265b662e42f01e441ffc63e6deb2d0ddb9421d68cc78d43f78ebb897bf3a701216b246f6bb64c59d85368b2e65bff42f36b27a92ceef6",
    "b36e6308815a2f6a84156034dd07d575f24547ade72b5c6e1cd87da6ccfc7a86ba7b6fa693273512bcbd09db9f3cae135b193a6ba8850314bb7d9090fb2754ee",
    "0504f79e786af75b7385e83c5140ca27a3b6a6b566e3f4b3701b9c289cc6cbf370f53b668b756c2b5d87fe0abc6dfc4e888e552bb1a77b7564c2586c3e79e403",
    "0bc581bebe9e068f938fce81e75b78eee66d1afcd5ebfcc4ff9177e5f617d9f0869d953e9c843516486d3253bd87b53db2c9b1043eb427e0e0297a9f90396918",
    "4b6514bcbb7ddb44931ccc8bad76d9a446e19f28f340130d3bb27c06c36684d3a577d9630e28b3bde2865d08c722a3725592634f385fce222ed4587a57429a60",
    "0776c4e2a8151bfea64fbf119282a0bf6b33e67a148f7b8cf420bda7be2ddc5c0d194a83c47cdc9287bf2f01cf5ff03ecbf6b53a67cd937403663e67a5578c90",
    "e76b117938ea398a92f8df578d7e65b1f11f5cba65ad564abc5ff893acbe8ab0fc613b2a2b0469fa3b8ec27e20c2462d59c8db91ee7a2c370afc4fe9f123e834",
    "37d992d791ed748c4c35f91e0fccae44a355c4d8704bcb0c3125a0a2a4b8e3350ffc8b15cd0efd3314b8ecc5866570018dd09bfbaadf80223c1014b8463169f1",
    "a758bb088305a4cb26e1053a5260f15853766b7f4d9184b5b06a416bb8eb4ea55c253ad41aab80c8f1e7ee8145264c62b6e7f4442f44a06b2a0995a9b1a3e45a",
    "67cab23e415d8b7130abdbbb0422f486f49e66f6d95eae244e77a4a0e032d785ec4d2492fd08a1a1200b24643ce11e9316c9f815eb7f7100391faf70623257d5"
};

static void real_sign_tree(void)
{
    CHECK(TREE.n_nodes == sizeof REAL_SIGS / sizeof REAL_SIGS[0]);
    for (uint32_t k = 0; k < TREE.n_nodes && k < sizeof REAL_SIGS / sizeof REAL_SIGS[0]; k++)
        for (int j = 0; j < 64; j++) {
            unsigned v = 0;
            sscanf(REAL_SIGS[k] + 2 * j, "%2x", &v);
            SIGS[k][j] = (uint8_t)v;
        }
}

/* The actions a node carried out, as bytes the test keeps. */
static uint8_t PKG[2][4096];
static size_t PKG_LEN[2], N_PKG;
static gz_outpoint_t WATCHED[64];
static size_t N_WATCHED;
static void keep_actions(void *hp, const gz_action_t *a)
{
    (void)hp;
    if (a->kind == GZ_ACTION_BROADCAST_PACKAGE && N_PKG == 0 && a->u.broadcast_package.txs.len < sizeof PKG[0]) {
        size_t pl = a->u.broadcast_package.parent_len;
        memcpy(PKG[0], a->u.broadcast_package.txs.data, pl);
        PKG_LEN[0] = pl;
        memcpy(PKG[1], a->u.broadcast_package.txs.data + pl, a->u.broadcast_package.txs.len - pl);
        PKG_LEN[1] = a->u.broadcast_package.txs.len - pl;
        N_PKG++;
    }
    if (a->kind == GZ_ACTION_WATCH_OUTPOINT && N_WATCHED < 64) WATCHED[N_WATCHED++] = a->u.watch_outpoint.outpoint;
}

static int watched(const uint8_t txid[32], uint32_t vout)
{
    for (size_t i = 0; i < N_WATCHED; i++)
        if (memcmp(WATCHED[i].txid, txid, 32) == 0 && WATCHED[i].vout == vout) return 1;
    return 0;
}

/* The P2A anchor's output index in a transaction (OP_1 <0x4e73>). */
static int anchor_vout(const uint8_t *tx, size_t len)
{
    for (uint32_t v = 0; v < 8; v++) {
        uint64_t amt;
        const uint8_t *sc;
        size_t sl;
        if (!gz_sign_tx_find_output(tx, len, v, &amt, &sc, &sl)) return -1;
        if (sl == 4 && sc[0] == 0x51 && sc[1] == 0x02 && sc[2] == 0x4e && sc[3] == 0x73) return (int)v;
    }
    return -1;
}

/* The path of `member`, root first: tree node indices. */
static size_t path_of(uint32_t member, int out[16])
{
    int k = -1, rev[16];
    size_t n = 0;
    for (uint32_t i = 0; i < TREE.n_nodes; i++)
        if (TREE.node[i].kind == GZ_NODE_LEAF_STATE && TREE.node[i].first == member) k = (int)i;
    for (; k >= 0 && n < 16; k = TREE.node[k].parent) rev[n++] = k;
    for (size_t i = 0; i < n; i++) out[i] = rev[n - 1 - i];
    return n;
}

/* M1, M3: real finals from a round, the node's own BIP 340 check, and the
 * exact bytes: the root's package (the signed parent, then its anchor-only
 * child) and every watched outpoint of the path. */
static void test_real_signatures(void)
{
    h_t h;
    int path[16], m0 = -1;
    build(4);
    t1_terms(&TERMS);
    TERMS.target = 16;
    real_sign_tree();
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    size_t np = path_of((uint32_t)m0, path);
    CHECK(np == 4);
    node_with_signing(&h);
    h.on_view = tap;
    h.on_action = keep_actions;
    N_PKG = 0;
    N_WATCHED = 0;
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);
    VF_N = 0;
    live_from_signing(&h);                                  /* no stand-in verifier */
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    {
        gz_bytes_t v;
        CHECK(vf_field(GZ_VFA_EXIT_STEPS, &v) && v.len == np * 34);
        for (size_t i = 0; i < np && v.len == np * 34; i++)
            CHECK(memcmp(v.data + i * 34 + 2, TREE.node[path[i]].txid, 32) == 0);
    }
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 202"));
    /* Exactly the path's watches: each step's input and anchor. */
    CHECK(N_WATCHED == 2 * np);
    for (size_t i = 0; i < np; i++) {
        const gz_tree_node_t *nd = &TREE.node[path[i]];
        int av = anchor_vout(nd->tx, nd->tx_len);
        if (i == 0) {
            uint8_t ftxid[32];
            tr_sha256((const uint8_t *)"gazpacho test funding", 21, ftxid);
            CHECK(watched(ftxid, 0));
        } else {
            CHECK(watched(TREE.node[path[i - 1]].txid, nd->parent_vout));
        }
        CHECK(av >= 0 && watched(nd->txid, (uint32_t)av));
    }
    for (size_t i = 0; i < h.n_log; i++) {
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        gz_event_t s;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);
    CHECK(N_PKG == 1);
    {
        const gz_tree_node_t *root = &TREE.node[path[0]];
        uint8_t want[4096], child[GZ_XE_CHILD_LEN];
        size_t wl = gz_sign_tx_attach(root->tx, root->tx_len, SIGS[path[0]], want, sizeof want);
        int av = anchor_vout(root->tx, root->tx_len);
        CHECK(wl > 0 && PKG_LEN[0] == wl && memcmp(PKG[0], want, wl) == 0);   /* the signed root */
        CHECK(av >= 0);
        if (av >= 0) gz_xe_anchor_child(root->txid, (uint32_t)av, child);
        CHECK(PKG_LEN[1] == GZ_XE_CHILD_LEN && memcmp(PKG[1], child, GZ_XE_CHILD_LEN) == 0);   /* its child */
        CHECK(gz_sign_tx_verify(test_ctx(), PKG[0], PKG_LEN[0], root->spent_amount, root->spent_script) == 1);
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* H2: a plan for every factory gone Live, up to GZ_NODE_EXIT_PLANS; at most
 * GZ_NODE_MAX_EXITS started; a full table said aloud; an ended exit gives its
 * place back. M4: the M5 gate again at the confirm. */
static void test_plans_table(void)
{
    h_t h;
    uint8_t keep[32];
    size_t m;
    build(4);
    memcpy(keep, SCOPE, 32);
    node_with_exits(&h, 0, 1);
    for (int f = 0; f < GZ_NODE_EXIT_PLANS; f++) {
        SCOPE[0] = (uint8_t)(0x10 + f);
        go_live(&h, 0);
    }
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == GZ_NODE_EXIT_PLANS);
    SCOPE[0] = 0x10 + GZ_NODE_EXIT_PLANS;                    /* one more: no place, said */
    m = h_mark(&h);
    go_live(&h, 0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == GZ_NODE_EXIT_PLANS);
    CHECK(h_said(&h, m, "exit-table-full"));
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    for (int f = 0; f < GZ_NODE_MAX_EXITS; f++) {
        SCOPE[0] = (uint8_t)(0x10 + f);
        m = h_mark(&h);
        leave(&h, GZ_CMD_LEAVE_ALONE);
        CHECK(h_said(&h, m, "result 202"));
    }
    SCOPE[0] = 0x10 + GZ_NODE_MAX_EXITS;                     /* the fifth started at once: refused */
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 too_many_exits"));
    /* M4: a channel appears after Live: the confirm refuses. */
    SCOPE[0] = 0x10 + GZ_NODE_MAX_EXITS + 1;
    gz_c_test_channel((gz_node_t *)h.n, SCOPE, 1, 5000);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 409 not_tree_half"));
    /* A restart holds all sixteen again. */
    CHECK(h_restart(&h) == GZ_OK);
    SCOPE[0] = 0x10 + GZ_NODE_EXIT_PLANS - 1;
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 409 too_many_exits"));      /* known, and four still started */
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
    memcpy(SCOPE, keep, 32);
}

/* H3: a hand-off with no plan is said once and tried again at each tip. */
static void test_live_retry(void)
{
    h_t h;
    int m0 = -1;
    build(4);
    t1_terms(&TERMS);
    TERMS.target = 16;
    real_sign_tree();
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 0, 1);      /* the leaf's final not there yet */
    size_t m = h_mark(&h);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    CHECK(h_said(&h, m, "exit-no-tree"));
    m = h_mark(&h);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290001);                  /* tried again, said no more */
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 0 && !h_said(&h, m, "exit-no-tree"));
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);      /* the final arrives */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290002);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290003);                  /* and no second plan */
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 12. the engineering review of #135 ------------------------------------ */

/* M3: an unknown record type in the exit areas: an even one refused (the
 * start fails, as np_load refuses), an odd one passed over. */
static void add_exit_record(h_t *h, uint32_t type)
{
    uint8_t rec[64];
    size_t at = 0;
    if (gz_rec_put(rec, sizeof rec, &at, 0, SCOPE, 32) != GZ_OK) abort();
    h->incarnation++;
    h_add_batch(h, h->incarnation, 1, type, rec, at);
}

static void test_unknown_records(void)
{
    h_t h;
    build(4);
    node_with_exits(&h, 0, 1);
    go_live(&h, 0);
    add_exit_record(&h, 0x000700ffu);                         /* odd: not understood, passed over */
    CHECK(h_restart(&h) == GZ_OK);
    add_exit_record(&h, 0x000800feu);                         /* even: must be understood */
    CHECK(h_restart(&h) != GZ_OK);
    h_free(&h);
}

/* The one exit table (C420): a member's node runs no host role. The host's
 * recover command (P5) at a member with a plan answers 503 exit_unavailable
 * and starts nothing (the member's plan stays its own, still offered); the
 * host's own records (exit_hold, exit_destination, exit_release) in a
 * member's journal are damage: the start is refused. */
static void test_member_no_host_role(void)
{
    static const uint32_t host_recs[] = {GZ_XS_REC_HOLD, GZ_XS_REC_DEST, GZ_XE_REC_RELEASE};
    h_t h;
    h_arg_t a[1] = {{12, SCOPE, 32}};
    size_t m;
    build(4);
    node_with_exits(&h, 0, 1);
    CHECK(gz_xs_on((gz_node_t *)h.n) && !gz_xs_host_on((gz_node_t *)h.n));
    go_live(&h, 0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    m = h_mark(&h);
    CHECK(h_cmd(&h, GZ_CMD_EXIT_RECOVER, a, 1) == GZ_OK);
    CHECK(h_said(&h, m, "result 503 exit_unavailable"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 0 && h_count(&h, m, GZ_ACTION_BROADCAST) == 0);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 200"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
    for (size_t k = 0; k < sizeof host_recs / sizeof host_recs[0]; k++) {
        node_with_exits(&h, 0, 1);
        go_live(&h, 0);
        CHECK(h_restart(&h) == GZ_OK);
        add_exit_record(&h, host_recs[k]);
        CHECK(h_restart(&h) == GZ_ERR_CORRUPT);
        h_free(&h);
    }
}

/* The watch budget: the exit engines take GZ_NODE_EXIT_WATCHES watches (the
 * deepest path, 3 (D + 2) each, for GZ_NODE_MAX_EXITS exits), and one more
 * is refused. */
static void test_watch_budget(void)
{
    h_t h;
    gz_action_t a;
    int ok = 1;
    node_with_exits(&h, 0, 1);
    for (uint32_t i = 0; i <= GZ_NODE_EXIT_WATCHES; i++) {
        memset(&a, 0, sizeof a);
        a.kind = GZ_ACTION_WATCH_OUTPOINT;
        memset(a.u.watch_outpoint.outpoint.txid, 0x77, 32);
        a.u.watch_outpoint.outpoint.vout = i;
        a.u.watch_outpoint.depth = 6;
        int r = gz_watch_note((gz_node_t *)h.n, &a, ENG_EXIT);
        if (i < GZ_NODE_EXIT_WATCHES) ok &= r == 1;
        else CHECK(r == -1);                                   /* one over: refused */
    }
    CHECK(ok);
    h_free(&h);
}

static void spent(h_t *h, const uint8_t txid[32], uint32_t vout, const uint8_t by[32], uint32_t conf, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, txid, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, by, 32);
    ev.u.chain.confirmations = conf;
    ev.u.chain.height = height;
    h_event(h, &ev);
}

/* S2 end to end in the composite: the root published and buried (S1, a
 * spend_seen record in area 0x0008), then the host's lawful sweep of the
 * next step's input above its timeout, buried: the exit ends host_timeout.
 * A restart reads both areas and shows the journaled states (M5): the root
 * buried, the exit ended host_timeout. */
static void test_s2_end_to_end(void)
{
    h_t h;
    int path[16], m0 = -1;
    uint8_t ftxid[32], sweep[32];
    const gz_exit_consts_t k = gz_exit_signet();
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    size_t np = path_of((uint32_t)m0, path);
    CHECK(np == 4);
    tr_sha256((const uint8_t *)"gazpacho test funding", 21, ftxid);
    memset(sweep, 0xee, 32);
    node_with_exits(&h, 0, 1);
    h.on_view = tap;
    go_live(&h, (uint32_t)m0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    {   /* H3 (b): a live factory with no exit holds nothing */
        uint32_t d;
        CHECK(il_exit_items(&h, &d) == 0 && d == 0);
    }
    leave(&h, GZ_CMD_LEAVE_ALONE);
    {   /* started: one exit_step hold, fail closed, then chain_in_doubt (D-235-2, D-235-4) */
        uint32_t d;
        CHECK(il_exit_items(&h, &d) == 1 && d == 1);
    }
    for (size_t i = 0; i < h.n_log; i++) {
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        gz_event_t s;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);                /* the root sent */
    const gz_tree_node_t *n1 = &TREE.node[path[1]];
    uint32_t tip = (n1->cltv > 290000 ? n1->cltv : 290000) + k.B + 1;
    chain_ev(&h, GZ_CHAIN_NEW_TIP, tip);
    spent(&h, ftxid, 0, TREE.node[path[0]].txid, tip - 290001 + 1, 290001);     /* S1: the root, buried */
    spent(&h, TREE.node[path[0]].txid, n1->parent_vout, sweep, k.B, n1->cltv + 1);   /* S2: the host's sweep */
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, tip);
    CHECK(h_records_of(&h, GZ_XE_REC_SEEN) >= 2);               /* area 0x0008 written */
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_ENDED && vf_u8(GZ_VFA_EXIT_ENDED_HOW) == GZ_XE_END_HOST_TIMEOUT);
    CHECK(!h_said(&h, 0, "unexplained_spend"));
    {   /* ended, its outputs buried: the hold ends */
        uint32_t d;
        CHECK(il_exit_items(&h, &d) == 0 && d == 0);
    }
    /* A restart: both areas read; the journaled states shown. */
    VF_N = 0;
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(VF_N >= 1);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_ENDED && vf_u8(GZ_VFA_EXIT_ENDED_HOW) == GZ_XE_END_HOST_TIMEOUT);
    CHECK(vf_step(0, NULL) == GZ_XE_ST_BURIED);
    {   /* and after the restart */
        uint32_t d;
        CHECK(il_exit_items(&h, &d) == 0 && d == 0);
    }
    {
        size_t m = h_mark(&h);
        leave(&h, GZ_CMD_LEAVE_ALONE);
        CHECK(h_said(&h, m, "result 409 already_exiting"));
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- 13. the crypto re-check of #135: a Live factory never left without a plan ---- */

/* The plan made at the member's ack, before Live (the lobby and the round
 * still held): leave-alone waits for Live (409 not_live), then works. */
static void test_plan_before_live(void)
{
    h_t h;
    int m0 = -1;
    build(4);
    t1_terms(&TERMS);
    TERMS.target = 16;
    real_sign_tree();
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    node_with_signing(&h);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_COMPLETE, 1, 1);
    gz_xs_want_plan((gz_node_t *)h.n, SCOPE);                 /* as the ack asks it */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 not_live"));
    live_from_signing(&h);                                    /* Live: said and saved */
    CHECK(h_records_of(&h, GZ_XS_REC_LIVE) == 1);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);             /* the plan it had */
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 202"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* Live with no plan (no round held): said in the factory object, 409
 * no_exit_plan, kept across a restart, and made once the inputs come. */
static void test_live_without_plan(void)
{
    h_t h;
    int m0 = -1;
    build(4);
    t1_terms(&TERMS);
    TERMS.target = 16;
    real_sign_tree();
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); return; }
    node_with_signing(&h);
    h.on_view = tap;
    VF_N = 0;
    live_from_signing(&h);                                    /* nothing held: no plan */
    CHECK(h_records_of(&h, GZ_XS_REC_LIVE) == 1 && h_records_of(&h, GZ_XE_REC_PLAN) == 0);
    CHECK(VF_N >= 1 && vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_MISSING);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 no_exit_plan"));
    VF_N = 0;
    CHECK(h_restart(&h) == GZ_OK);                            /* known Live after a start */
    CHECK(VF_N >= 1 && vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_MISSING);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 no_exit_plan"));
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);       /* the inputs come back */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);                   /* tried again at the tip */
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_READY);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290001);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 202"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* Review of #137, H2: two Complete attempts of one lobby, the older (K1)
 * planned first at its ack; the newer (K2) goes Live: the plan is made
 * again from K2's round, the one whose funding went Live. */
static void test_live_picks_its_round(void)
{
    h_t h;
    int m0 = -1;
    uint8_t k2_leaf[32];
    gz_bytes_t v;
    t1_terms(&TERMS);
    TERMS.target = 16;
    FUND_LABEL = "gazpacho test funding K2";
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); FUND_LABEL = "gazpacho test funding"; return; }
    memcpy(k2_leaf, leaf_txid((uint32_t)m0), 32);
    node_with_signing(&h);
    h.on_view = tap;
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    INJ_ROUND = 1;
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_COMPLETE, 1, 1);   /* K2 */
    gz_outpoint_t k2 = fund_op();
    FUND_LABEL = "gazpacho test funding K1";
    build(4);
    INJ_ROUND = 0;
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_COMPLETE, 1, 1);   /* K1, first in memory */
    gz_xs_want_plan((gz_node_t *)h.n, SCOPE);                 /* K1's ack */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    CHECK(vf_field(GZ_VFA_EXIT_STEPS, &v) && v.len == 4 * 34 && memcmp(v.data + 3 * 34 + 2, k2_leaf, 32) != 0);
    gz_c_test_exit_arm_scope((gz_node_t *)h.n, SCOPE, &k2);   /* K2 goes Live */
    h_cmd(&h, GZ_TE_CMD_EXIT_LIVE, NULL, 0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 2);             /* made again, from K2 */
    CHECK(vf_field(GZ_VFA_EXIT_STEPS, &v) && v.len == 4 * 34 && memcmp(v.data + 3 * 34 + 2, k2_leaf, 32) == 0);
    /* And the same after a restart: K2's plan, kept. */
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(vf_field(GZ_VFA_EXIT_STEPS, &v) && v.len == 4 * 34 && memcmp(v.data + 3 * 34 + 2, k2_leaf, 32) == 0);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
    FUND_LABEL = "gazpacho test funding";
}

/* Reviews of P4 (revp4a H1, revp4b L1): K1 planned at its ack; K2 goes Live
 * while only K1's round is held, so no plan of K2 can be made. K1's plan
 * spends a funding output that never went Live: leave-alone refuses it
 * (409 no_exit_plan), nothing is broadcast, the view says the plan is
 * missing, and so after a restart; once K2's round is held, the plan is made
 * from K2 at the next tip and leave-alone publishes K2's path. */
static void test_live_stale_plan_refused(void)
{
    h_t h;
    int m0 = -1;
    uint8_t k2_leaf[32];
    gz_bytes_t v;
    t1_terms(&TERMS);
    TERMS.target = 16;
    FUND_LABEL = "gazpacho test funding K2";
    build(4);
    for (uint32_t i = 0; i < NMEM && m0 < 0; i++)
        if (P.depth[i] == 2) m0 = (int)i;
    if (m0 < 0) { CHECK(0); FUND_LABEL = "gazpacho test funding"; return; }
    memcpy(k2_leaf, leaf_txid((uint32_t)m0), 32);
    gz_outpoint_t k2 = fund_op();
    FUND_LABEL = "gazpacho test funding K1";
    build(4);
    node_with_signing(&h);
    h.on_view = tap;
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    INJ_ROUND = 0;
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_COMPLETE, 1, 1);   /* K1 alone */
    gz_xs_want_plan((gz_node_t *)h.n, SCOPE);                 /* K1's ack */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    gz_c_test_exit_arm_scope((gz_node_t *)h.n, SCOPE, &k2);   /* K2 goes Live, its round not held */
    h_cmd(&h, GZ_TE_CMD_EXIT_LIVE, NULL, 0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);             /* no plan of K2 */
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_MISSING);
    size_t m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 no_exit_plan"));
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == 0 && h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 0);
    CHECK(h_restart(&h) == GZ_OK);                            /* the same after a start */
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);      /* the new node's stand-in verifier */
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_MISSING);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 409 no_exit_plan"));
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == 0 && h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 0);
    FUND_LABEL = "gazpacho test funding K2";                  /* K2's round comes */
    build(4);
    INJ_ROUND = 1;
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_COMPLETE, 1, 1);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290001);                   /* tried again at the tip */
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 2);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_READY);
    CHECK(vf_field(GZ_VFA_EXIT_STEPS, &v) && v.len == 4 * 34 && memcmp(v.data + 3 * 34 + 2, k2_leaf, 32) == 0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290002);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_said(&h, m, "result 202"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
    INJ_ROUND = 0;
    FUND_LABEL = "gazpacho test funding";
}

/* M4 (engineering review of #135): leave-alone goes through the API's
 * request check: a request id sent again with the same request answers the
 * first answer again (replayed, nothing done twice); with another request,
 * 409 request_id_reused. */
static gz_status_t leave_rid(h_t *h, const char *rid, uint8_t digest_fill)
{
    static uint8_t buf[512];
    uint8_t c2[2], dg[32];
    size_t at = 0;
    gz_event_t ev;
    gz_put_u16(c2, GZ_CMD_LEAVE_ALONE);
    memset(dg, digest_fill, 32);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)rid, strlen(rid));
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_METHOD, (const uint8_t *)"POST", 4);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_PATH, (const uint8_t *)"/api/v1/factories/x/leave-alone", 31);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_DIGEST, dg, 32);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_COMMAND, c2, 2);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_ARGS + 2, SCOPE, 32);
    {
        /* The preview, once (a preview after the start answers
         * already_exiting, which the replay check must not see). */
        static uint8_t id[16];
        static int have;
        uint8_t a8[8];
        if (!have) {
            size_t m = h_mark(h);
            h_arg_t a[1] = {{12, SCOPE, 32}};
            h_cmd(h, GZ_CMD_LEAVE_ALONE_PREVIEW, a, 1);
            have = said_preview_id(h, m, id);
        }
        if (have) gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_ARGS + 4, id, 16);
        gz_put_u64(a8, 0);
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_ARGS + 6, a8, 8);
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes.data = buf;
    ev.u.user.bytes.len = at;
    return h_event(h, &ev);
}

static void test_leave_request_ids(void)
{
    h_t h;
    build(4);
    node_with_exits(&h, 0, 1);
    go_live(&h, 0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    size_t m = h_mark(&h);
    leave_rid(&h, "rid-leave-0000001", 0x11);
    if (!h_said(&h, m, "result 202"))                         /* say what came instead */
        for (size_t i = m; i < h.n_log; i++)
            if (h.log[i].a.kind == GZ_ACTION_NOTIFY && h.log[i].text[0]) fprintf(stderr, "leave_rid: %s\n", h.log[i].text);
    CHECK(h_said(&h, m, "result 202"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    m = h_mark(&h);
    leave_rid(&h, "rid-leave-0000001", 0x11);                       /* the same request again */
    CHECK(h_said(&h, m, "result 202") && !h_said(&h, m, "already_exiting"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);          /* nothing done twice */
    m = h_mark(&h);
    leave_rid(&h, "rid-leave-0000001", 0x22);                       /* the id, another request */
    CHECK(h_said(&h, m, "result 409 request_id_reused"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* M2 (reviews of P4): the preview answers its id, the amount (0), the fee
 * (0) and the blocks; the confirm must echo the id of the plan held now
 * (410 preview_expired) and the amount (422 confirm_mismatch); neither
 * refusal starts anything or publishes anything. */
static void test_leave_preview_id(void)
{
    h_t h;
    uint8_t id[16], id2[16], bad[16];
    size_t m, m0;
    build(4);
    node_with_exits(&h, 0, 1);
    go_live(&h, 0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    m0 = h_mark(&h);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 200"));
    CHECK(said_preview_id(&h, m, id));
    CHECK(h_said(&h, m, "\"amount_sat_estimate\":0,\"fee_sat_estimate\":0,\"blocks\":"));
    CHECK(!h_said(&h, m, "\"blocks\":0}"));
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);                    /* the same plan: the same id */
    CHECK(said_preview_id(&h, m, id2) && memcmp(id, id2, 16) == 0);
    m = h_mark(&h);
    leave_with(&h, NULL, 0);                                  /* no id */
    CHECK(h_said(&h, m, "result 410 preview_expired"));
    memcpy(bad, id, 16);
    bad[15] ^= 1;
    m = h_mark(&h);
    leave_with(&h, bad, 0);                                   /* another plan's id */
    CHECK(h_said(&h, m, "result 410 preview_expired"));
    m = h_mark(&h);
    leave_with(&h, id, -1);                                   /* no amount */
    CHECK(h_said(&h, m, "result 422 confirm_mismatch"));
    m = h_mark(&h);
    leave_with(&h, id, 1);                                    /* not the preview's amount */
    CHECK(h_said(&h, m, "result 422 confirm_mismatch"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);          /* nothing started */
    CHECK(h_count(&h, m0, GZ_ACTION_BROADCAST) == 0);
    CHECK(h_count(&h, m0, GZ_ACTION_BROADCAST_PACKAGE) == 0);
    m = h_mark(&h);
    leave_with(&h, id, 0);                                    /* the preview, echoed */
    CHECK(h_said(&h, m, "result 202"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    CHECK(h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) >= 2);    /* the path is watched: the exit runs */
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- the cooperative close beside the member's exit engine (closeslot.c; qr214 H2) ---------------- */

#include "gazpacho/close.h"
#include "gazpacho/close_member.h"

#define CL_REC_BASIS 0x0007002au
#define CL_KEY_INDEX 5u
static void *CL_MEM, *CL_SIGN_MEM;
static uint8_t CL_HOST[33], CL_ME[33];

/* The member's close_basis of the factory of build(), as journal.md 9.1 holds it (closeslot.c basis_dec). */
static size_t cl_basis(uint32_t member, uint8_t *o, size_t cap)
{
    static uint8_t parts[130 * 17];
    uint8_t v[40], ftxid[32], role = 0;
    size_t at = 0;
    test_pub("close host", CL_HOST);
    h_key('K', CL_KEY_INDEX, CL_ME);
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), ftxid);
    memset(parts, 0, sizeof parts);
    memcpy(parts, HOSTK, 33);
    memcpy(parts + 33, CL_HOST, 33);
    for (uint32_t i = 0; i < NMEM; i++) {
        memcpy(parts + 130 * (i + 1), MEM[i], 33);
        if (i == member) memcpy(parts + 130 * (i + 1) + 33, CL_ME, 33);
        else test_pub(i & 1 ? "close other b" : "close other a", parts + 130 * (i + 1) + 33);
    }
    CHECK(gz_rec_put(o, cap, &at, 0, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 2, &role, 1) == GZ_OK);
    memcpy(v, ftxid, 32);
    gz_put_u32(v + 32, 0);
    CHECK(gz_rec_put(o, cap, &at, 4, v, 36) == GZ_OK);
    gz_put_u64(v, P.funding_amount);
    CHECK(gz_rec_put(o, cap, &at, 6, v, 8) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 8, FSCRIPT, 34) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 10, parts, 130 * (NMEM + 1)) == GZ_OK);
    gz_put_u32(v, member + 1);
    CHECK(gz_rec_put(o, cap, &at, 12, v, 4) == GZ_OK);
    gz_put_u32(v, END);
    CHECK(gz_rec_put(o, cap, &at, 14, v, 4) == GZ_OK);
    gz_put_u32(v, 1);
    CHECK(gz_rec_put(o, cap, &at, 16, v, 4) == GZ_OK);
    memset(v, 0x7d, 32);
    CHECK(gz_rec_put(o, cap, &at, 18, v, 32) == GZ_OK);
    memset(v, 0xc4, 32);
    CHECK(gz_rec_put(o, cap, &at, 20, v, 32) == GZ_OK);
    gz_put_u64(v, 100);
    gz_put_u64(v + 8, 5000);
    CHECK(gz_rec_put(o, cap, &at, 22, v, 16) == GZ_OK);
    memcpy(v, CL_HOST, 33);
    gz_put_u32(v + 33, 0);
    CHECK(gz_rec_put(o, cap, &at, 24, v, 37) == GZ_OK);
    CHECK(gz_rec_put(o, cap, &at, 26, (const uint8_t *)"192.0.2.1:9735", 14) == GZ_OK);
    gz_put_u32(v, CL_KEY_INDEX);
    CHECK(gz_rec_put(o, cap, &at, 28, v, 4) == GZ_OK);
    return at;
}

/* A member with exit and close memory whose journal holds the factory's close basis (and `extra`). */
static void cl_member(h_t *h, uint32_t member, uint32_t extra_type, const uint8_t *extra, size_t extra_len)
{
    static uint8_t rec[4096];
    size_t n;
    h_init(h, 0, 0);
    if (!EXIT_MEM) EXIT_MEM = calloc(1, gz_node_exit_size());
    if (!CL_MEM) CL_MEM = calloc(1, gz_node_close_size());
    memset(EXIT_MEM, 0, gz_node_exit_size());
    memset(CL_MEM, 0, gz_node_close_size());
    h->cfg.exit_mem = EXIT_MEM;
    h->cfg.exit_mem_size = gz_node_exit_size();
    h->cfg.close_mem = CL_MEM;
    h->cfg.close_mem_size = gz_node_close_size();
    if (!CL_SIGN_MEM) CL_SIGN_MEM = calloc(1, gz_node_sign_size());
    memset(CL_SIGN_MEM, 0, gz_node_sign_size());
    h->cfg.sign_mem = CL_SIGN_MEM;
    h->cfg.sign_mem_size = gz_node_sign_size();
    h->cfg.secp = test_ctx();
    h->cfg.member_signing = GZ_MEMBER_SIGNING_AUTO;
    h->cfg.tip = 290000;
    n = cl_basis(member, rec, sizeof rec);
    h_add_batch(h, 1, 1, CL_REC_BASIS, rec, n);
    if (extra) h_add_batch(h, 1, 2, extra_type, extra, extra_len);
    h_new_node(h);
    CHECK(h_start(h) == GZ_OK);
    CHECK_NO_NODE_ERROR(h);
}

/* The host's signed close_check for the factory, delivered on the member's link to its host. */
static void cl_check(h_t *h, uint8_t id_fill)
{
    gz_close_check_t m;
    uint8_t rec[512], d[32], sig[64], ftxid[32];
    size_t n;
    memset(&m, 0, sizeof m);
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), ftxid);
    gz_close_outpoint(ftxid, 0, m.funding);
    memset(m.check_id, id_fill, 32);
    m.answer_due_ms = 20000;
    m.pause_ms = 120000;
    CHECK((n = gz_close_check_encode(&m, rec, sizeof rec)) > 0);
    gz_rmsg_hash(GZ_KIND_CLOSE_CHECK, SCOPE, rec, n, d);
    test_sign("close host", d, sig);
    CHECK(gz_rec_put(rec, sizeof rec, &n, 240, sig, 64) == GZ_OK);
    gz_link_t l = h_link(CL_ME, CL_HOST);
    CHECK(h_msg(h, &l, GZ_KIND_CLOSE_CHECK, SCOPE, rec, n) == GZ_OK);
    CHECK_NO_NODE_ERROR(h);
}

static int member_at_depth2(void)
{
    for (uint32_t i = 0; i < NMEM; i++)
        if (P.depth[i] == 2) return (int)i;
    return -1;
}

/* CLOSE_NOT_AFTER_EXIT: once the member's own exit has started (its root kickoff on its way), it answers a
 * close_check not ready, reason 5, and is not paused: a close would race its own tree. Before, the same
 * member (no approval yet) answers reason 3: the refusal is the exit's. */
static void test_close_after_own_exit(void)
{
    h_t h;
    build(4);
    int m0 = member_at_depth2();
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    cl_member(&h, (uint32_t)m0, 0, NULL, 0);
    go_live(&h, (uint32_t)m0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
    size_t m = h_mark(&h);
    cl_check(&h, 0x31);
    CHECK(h_said(&h, m, "close-answer not-ready scope=5c5c5c5c reason=3"));
    if (getenv("CL_DUMP"))
        for (size_t i = 0; i < h.n_log; i++)
            if (h.log[i].text[0]) printf("  %s\n", h.log[i].text);
    leave(&h, GZ_CMD_LEAVE_ALONE);
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    m = h_mark(&h);
    cl_check(&h, 0x32);
    CHECK(h_said(&h, m, "close-answer not-ready scope=5c5c5c5c reason=5"));
    CHECK(!h_said(&h, m, "close-answer ready"));
    {
        gz_node_close_view_t v;
        CHECK(gz_node_close_view(h.n, SCOPE, &v) == 1 && !v.payments_paused);
    }
    h_free(&h);
}

/* The notice of a factory kept to its exit, as a view tap counts it: put up, and withdrawn. */
static int XO_UP, XO_GONE;
static void xo_tap(void *hv, uint32_t kind, gz_bytes_t b, size_t at)
{
    gz_bytes_t v;
    (void)hv; (void)at;
    if (kind != GZ_VIEW_ATTENTION || gz_rec_find(b, GZ_VIEW_REC_ID, &v) != 1 || v.len < 7 || memcmp(v.data, "att_xo_", 7) != 0) return;
    if (gz_rec_find(b, GZ_VIEW_REC_GONE, &v) == 1) XO_GONE++;
    else XO_UP++;
}
static void vc_save(h_t *h, uint64_t seq, int form, uint8_t profile, uint32_t version);

/* CLOSE_SPEND_NOT_EXIT: the member holds a signed close (close_status sent, from its journal). Its spend of
 * the funding output is the close's alone: the exit engine is not told an unexplained spend, starts no
 * exit, publishes nothing; at depth B the close is buried and the factory's exit ends all_signed_close. */
static int CL_LOCKED;              /* 1: and the factory is locked down to its exit, whose notice is withdrawn when it ends */
static void test_close_spend_not_exit(void)
{
    h_t h;
    static uint8_t st[2048];
    uint8_t ftxid[32], ctx_id[32], round[32], fund[36], v[8], one = GZ_CS_SENT, tx[200];
    size_t at = 0;
    const gz_exit_consts_t k = gz_exit_signet();
    build(4);
    int m0 = member_at_depth2();
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), ftxid);
    memset(ctx_id, 0xc1, 32);
    memset(round, 0xd2, 32);
    memset(tx, 0x03, sizeof tx);
    gz_close_outpoint(ftxid, 0, fund);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_SCOPE, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_FUNDING, fund, 36) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_TXID, ctx_id, 32) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_ROUND, round, 32) == GZ_OK);
    gz_put_u64(v, 0);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_AMOUNT, v, 8) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_STATE, &one, 1) == GZ_OK);
    gz_put_u32(v, 0);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_HEIGHT, v, 4) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_TX, tx, sizeof tx) == GZ_OK);
    cl_member(&h, (uint32_t)m0, GZ_CLOSE_REC_STATUS, st, at);
    go_live(&h, (uint32_t)m0);
    h.on_view = xo_tap;
    XO_UP = XO_GONE = 0;
    if (CL_LOCKED) {
        vc_save(&h, h.batches[h.n_batches - 1].id.sequence + 1, 1, 1, 2);
        CHECK(h_restart(&h) == GZ_OK);
    }
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290001);
    for (size_t i = 0; i < h.n_log; i++) {                 /* every watch answered: the engine decides */
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        gz_event_t s;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290001);
    size_t m = h_mark(&h);
    spent(&h, ftxid, 0, ctx_id, 1, 290001);              /* the close, mined */
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290001);
    CHECK_NO_NODE_ERROR(&h);
    CHECK(!h_said(&h, m, "unexplained_spend"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0 && h_records_of(&h, GZ_XE_REC_SEEN) == 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == 0 && h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 0);
    /* buried: the close ends the factory. The funding's spend at depth B is seen before the close's own
     * confirmation (the chain's events come in any order): nothing for the member's exit to judge (the host's
     * case, whose recovery watches the funding, is test_node_exit_host's test_close_spend_host) */
    CHECK(XO_UP == CL_LOCKED && XO_GONE == 0);
    m = h_mark(&h);
    spent(&h, ftxid, 0, ctx_id, k.B, 290001);
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290001);
    CHECK(!h_said(&h, m, "unexplained_spend") && h_records_of(&h, GZ_XE_REC_ENDED) == 0);
    {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
        memcpy(ev.u.chain.txid, ctx_id, 32);
        ev.u.chain.confirmations = k.B;
        ev.u.chain.height = 290001;
        CHECK(h_event(&h, &ev) == GZ_OK);
    }
    spent(&h, ftxid, 0, ctx_id, k.B, 290001);
    CHECK_NO_NODE_ERROR(&h);
    CHECK(h_said(&h, m, "close-buried"));
    CHECK(!h_said(&h, 0, "unexplained_spend") && h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    CHECK(h_records_of(&h, GZ_XE_REC_ENDED) == 1);           /* CLOSE_ENDS_EXIT: the factory's exit ends, once */
    {
        size_t b = last_save_with(&h, GZ_XE_REC_ENDED);
        int with_status = 0;
        CHECK(b != SIZE_MAX);
        for (size_t k = 0; b != SIZE_MAX && k < h.log[b].n_records && k < 8; k++)
            with_status |= h.log[b].types[k] == GZ_CLOSE_REC_STATUS;
        CHECK(with_status);                                  /* in the batch of close_status buried */
    }
    /* the notice of a factory kept to its exit was there until now, and goes with the exit, once; no later start puts it up
     * again. kills vs-notice-stays, vs-ended-untold, vs-over-compared */
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290002);
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290002);
    CHECK(XO_UP == CL_LOCKED && XO_GONE == CL_LOCKED);
    if (CL_LOCKED) {
        CHECK(h_restart(&h) == GZ_OK);
        chain_ev(&h, GZ_CHAIN_NEW_TIP, 290003);
        chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290003);
        CHECK(XO_UP == 1 && XO_GONE == 1);
        CHECK_NO_NODE_ERROR(&h);
    }
    h_free(&h);
}

/* CLOSE_BASIS_AT_LIVE and CLOSE_BASIS_JOINS: at Live, from the open lobby and the round, the member saves the
 * close's basis in exit_live's own batch (journal.md; qr214 L1): no restart sees the factory Live without it. */
static void test_close_basis_at_live(void)
{
    h_t h;
    build(4);
    t1_terms(&TERMS);
    TERMS.target = 16;
    int m0 = member_at_depth2();
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    if (!CL_MEM) CL_MEM = calloc(1, gz_node_close_size());
    memset(CL_MEM, 0, gz_node_close_size());
    h_init(&h, 0, 0);
    if (!EXIT_MEM) EXIT_MEM = calloc(1, gz_node_exit_size());
    memset(EXIT_MEM, 0, gz_node_exit_size());
    if (!SIGN_MEM) SIGN_MEM = calloc(1, gz_node_sign_size());
    memset(SIGN_MEM, 0, gz_node_sign_size());
    h.cfg.exit_mem = EXIT_MEM;
    h.cfg.exit_mem_size = gz_node_exit_size();
    h.cfg.secp = test_ctx();
    h.cfg.sign_mem = SIGN_MEM;
    h.cfg.sign_mem_size = gz_node_sign_size();
    h.cfg.close_mem = CL_MEM;
    h.cfg.close_mem_size = gz_node_close_size();
    h.cfg.tree_crypto = &CR;
    h.cfg.tip = 290000;
    h_new_node(&h);
    CHECK(h_start(&h) == GZ_OK);
    inject(&h, (uint32_t)m0, GZ_SIGN_ROUND_LIVE, 1, 1);
    {
        gz_sign_round_t *r = &((gz_node_t *)h.n)->sign->rounds[INJ_ROUND];
        r->def.purpose = 1;
        r->def.n_participants = NMEM + 1;
        memcpy(r->def.participants, PARTS, sizeof PARTS[0] * (NMEM + 1));
    }
    gz_c_test_exit_verify((gz_node_t *)h.n, yes_verify);
    live_from_signing(&h);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1);
    CHECK(h_records_of(&h, CL_REC_BASIS) == 1);
    {
        int together = 0;
        for (size_t b = 0; b < h.n_batches; b++) {
            int live = 0, basis = 0;
            for (size_t k = 0; k < h.batches[b].n; k++) {
                live |= h.batches[b].recs[k].type == GZ_XS_REC_LIVE;
                basis |= h.batches[b].recs[k].type == CL_REC_BASIS;
            }
            together |= live && basis;
        }
        CHECK(together);
    }
    /* the basis is the factory's: a restart holds it (the close's screen state for the scope) */
    CHECK(h_restart(&h) == GZ_OK);
    {
        gz_node_close_view_t v;
        CHECK(gz_node_close_view(h.n, SCOPE, &v) == 1 && !v.host && v.n_members == NMEM);
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* revcl2a L4: a member holding a signed close, not yet buried, is shown it in the preview, and its confirm is
 * refused (409 close_held) unless it insists; with insist the exit starts. With no close held, no mention. */
static int held_preview(h_t *h, uint8_t id[16])
{
    h_arg_t a[1] = {{12, SCOPE, 32}};
    size_t m = h_mark(h);
    h_cmd(h, GZ_CMD_LEAVE_ALONE_PREVIEW, a, 1);
    CHECK(said_preview_id(h, m, id));
    return h_said(h, m, "\"blocks\":4,\"close_");        /* the log keeps 128 bytes of "close_held":true */
}

static void test_close_held_leave(void)
{
    h_t h;
    static uint8_t st[2048];
    uint8_t ftxid[32], ctx_id[32], round[32], fund[36], v[8], one = GZ_CS_SENT, tx[200], id[16], yes = 1;
    size_t at = 0, m;
    build(4);
    int m0 = member_at_depth2();
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    /* no close held: the preview says nothing of one, and the confirm needs no insist */
    cl_member(&h, (uint32_t)m0, 0, NULL, 0);
    go_live(&h, (uint32_t)m0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290001);
    CHECK(!held_preview(&h, id));
    m = h_mark(&h);
    leave_with(&h, id, 0);
    CHECK(h_said(&h, m, "result 202"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    h_free(&h);

    tr_sha256((const uint8_t *)FUND_LABEL, strlen(FUND_LABEL), ftxid);
    memset(ctx_id, 0xc1, 32);
    memset(round, 0xd2, 32);
    memset(tx, 0x03, sizeof tx);
    gz_close_outpoint(ftxid, 0, fund);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_SCOPE, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_FUNDING, fund, 36) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_TXID, ctx_id, 32) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_ROUND, round, 32) == GZ_OK);
    gz_put_u64(v, 0);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_AMOUNT, v, 8) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_STATE, &one, 1) == GZ_OK);
    gz_put_u32(v, 0);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_HEIGHT, v, 4) == GZ_OK);
    CHECK(gz_rec_put(st, sizeof st, &at, GZ_CS_F_TX, tx, sizeof tx) == GZ_OK);
    cl_member(&h, (uint32_t)m0, GZ_CLOSE_REC_STATUS, st, at);
    go_live(&h, (uint32_t)m0);
    chain_ev(&h, GZ_CHAIN_NEW_TIP, 290001);
    CHECK(held_preview(&h, id));                              /* the held close, shown */
    m = h_mark(&h);
    leave_with(&h, id, 0);                                    /* no insist: refused, nothing started */
    CHECK(h_said(&h, m, "result 409 close_held"));
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == 0 && h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 0);
    {
        h_arg_t a[3] = {{12, SCOPE, 32}, {14, id, 16}, {18, &yes, 1}};
        uint8_t z[8];
        h_arg_t b[4];
        gz_put_u64(z, 0);
        b[0] = a[0];
        b[1] = a[1];
        b[2] = (h_arg_t){16, z, 8};
        b[3] = a[2];
        yes = 2;                                              /* only the value 1 insists */
        m = h_mark(&h);
        h_cmd(&h, GZ_CMD_LEAVE_ALONE, b, 4);
        CHECK(h_said(&h, m, "result 409 close_held") && h_records_of(&h, GZ_XE_REC_STARTED) == 0);
        yes = 1;
        m = h_mark(&h);
        h_cmd(&h, GZ_CMD_LEAVE_ALONE, b, 4);                  /* insisted: the exit starts */
        CHECK(h_said(&h, m, "result 202"));
        CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    }
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- CN-18: a factory holding a balance that failed the gate is left alone ----------
 * The channel part (chanpart.c gate_failed_check) asks with gz_xs_gate_failed; the exit engine starts the exit by
 * the held path at the next tip, in its own bracket: one exit_started, reason 6 (gate_failed), without the person's
 * preview or confirm; the path's watches; the root kickoff broadcast once the watches answer; nothing again at the
 * next tips or after a restart. A factory with no plan held waits, said once, and starts nothing. */
static int started_reason(const h_t *h)
{
    int why = -1;
    for (size_t i = 0; i < h->n_batches; i++)
        for (size_t k = 0; k < h->batches[i].n; k++) {
            gz_bytes_t v;
            if (h->batches[i].recs[k].type != GZ_XE_REC_STARTED) continue;
            if (gz_rec_find(h->batches[i].recs[k].bytes, 2, &v) == 1 && v.len == 1) why = v.data[0];
        }
    return why;
}

static void test_gate_failed_leave(void)
{
    h_t h;
    gz_event_t ev;
    uint8_t other[32];
    size_t m;
    node_with_exits(&h, 0, 1);
    build(4);
    go_live(&h, 0);
    CHECK(h_records_of(&h, GZ_XE_REC_PLAN) == 1 && h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    gz_xs_gate_failed((gz_node_t *)h.n, SCOPE);
    gz_xs_gate_failed((gz_node_t *)h.n, SCOPE);                /* asked twice: one entry */
    memset(other, 0x6d, sizeof other);
    gz_xs_gate_failed((gz_node_t *)h.n, other);                /* a factory with no plan held */
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);           /* nothing before a tip */
    m = h_mark(&h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 290000;
    h_event(&h, &ev);
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    CHECK(started_reason(&h) == GZ_XE_WHY_GATE_FAILED && GZ_XE_WHY_GATE_FAILED == 6);
    CHECK(h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) >= 2);      /* the path's watches */
    CHECK(h_said(&h, m, "no-exit-plan: gate failed"));         /* the other factory: said, nothing started */
    {
        const gz_xe_t *x = gz_xs_find((gz_node_t *)h.n, SCOPE);
        CHECK(x && x->started && x->reason == GZ_XE_WHY_GATE_FAILED);
    }
    /* the watches answer, then the synced tip: the root kickoff goes, with its child */
    for (size_t i = 0; i < h.n_log; i++) {
        gz_event_t s;
        if (h.log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
        memset(&s, 0, sizeof s);
        s.kind = GZ_EVENT_CHAIN;
        s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
        s.u.chain.outpoint = h.log[i].a.u.watch_outpoint.outpoint;
        h_event(&h, &s);
    }
    m = h_mark(&h);
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    h_event(&h, &ev);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST_PACKAGE) == 1);
    CHECK(!h_said(&h, m, "no-exit-plan: gate failed"));        /* said once per reason */
    /* the next tip and a restart: still one start, the person's leave-alone answers already_exiting */
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 290001;
    h_event(&h, &ev);
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1);
    CHECK(h_restart(&h) == GZ_OK);
    h_event(&h, &ev);
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1 && started_reason(&h) == GZ_XE_WHY_GATE_FAILED);
    m = h_mark(&h);
    leave(&h, GZ_CMD_LEAVE_ALONE_PREVIEW);
    CHECK(h_said(&h, m, "result 409 already_exiting"));
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- CN-18 (revcna L-2): a full table of leaves not yet started drops none of them for a new one; a done entry
 * is taken first ---- */
static void test_gate_failed_full(void)
{
    h_t h;
    gz_node_t *n;
    uint8_t sc[32];
    node_with_exits(&h, 0, 1);
    n = (gz_node_t *)h.n;
    for (int k = 0; k < GZ_NODE_EXIT_PLANS; k++) {
        memset(sc, 0x40 + k, sizeof sc);
        CHECK(gz_xs_gate_failed(n, sc) == 1);
    }
    memset(sc, 0x20, sizeof sc);
    CHECK(gz_xs_gate_failed(n, sc) == 0);                      /* full of pending leaves: refused, asked again */
    for (int k = 0; k < GZ_NODE_EXIT_PLANS; k++)
        CHECK(n->xs_gf[k].used && !n->xs_gf[k].done && n->xs_gf[k].scope[0] == 0x40 + k);   /* none dropped */
    n->xs_gf[5].done = 1;                                      /* that factory's exit started */
    CHECK(gz_xs_gate_failed(n, sc) == 1);
    CHECK(n->xs_gf[5].used && !n->xs_gf[5].done && n->xs_gf[5].scope[0] == 0x20);
    for (int k = 0; k < GZ_NODE_EXIT_PLANS; k++)
        if (k != 5) CHECK(n->xs_gf[k].scope[0] == 0x40 + k && !n->xs_gf[k].done);
    memset(sc, 0x40, sizeof sc);
    CHECK(gz_xs_gate_failed(n, sc) == 1);                      /* queued already */
    h_free(&h);
}

/* ---- CN-18: a host's node never leaves by it (the rule is the member's) ---- */
static void test_gate_failed_host(void)
{
    h_t h;
    gz_event_t ev;
    node_with_exits(&h, 1, 1);
    build(4);
    gz_xs_gate_failed((gz_node_t *)h.n, SCOPE);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 290000;
    h_event(&h, &ev);
    CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0);
    CHECK(((gz_node_t *)h.n)->xs_gf[0].used == 0);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* ---- an INTERIM factory whose tree_profile and proposal do not agree (journal.md 9.4; SOLO-SWITCHES.md 9 rows a to c
 * and o): kept to its exit at a start. It signs no close with its host, which is answered not ready for reason 8; no exit
 * begins by itself; the person's leave-alone publishes the same transactions, byte for byte, as the sound factory's. ---- */
static uint8_t VC_PIN;                                         /* what the next record's pin is off by */
static void vc_save(h_t *h, uint64_t seq, int form, uint8_t profile, uint32_t version)
{
    static uint8_t b1[sizeof PROP + 64];
    static const uint8_t own[20] = {0x50, 0xf7, 0xfa, 0x13, 0x8b, 0x43, 0x7a, 0xf9, 0xb7, 0xa1,
                                    0x0a, 0xca, 0xe8, 0xcd, 0x65, 0x98, 0x63, 0x56, 0x81, 0x0f};
    uint8_t b2[256], id[32], op[36] = {0}, one = 1, none = 0, att[2] = {0, 1}, item[4] = {0}, key[33], v[4], pin[20];
    gz_rmsg_wr_t w;
    if (form) {                                                /* the proposal and its round_started, in one batch */
        gz_record_t *r;
        h_batch_t *b;
        size_t n = make_proposal();
        if (form == 2) {                                       /* newer software's: a record of no kind here, before the signature */
            static const uint8_t more[5] = {238, 3, 1, 2, 3};
            CHECK(n > 66 && PROP[n - 66] == GZ_RMSG_SIG_TYPE);
            memmove(PROP + n - 66 + sizeof more, PROP + n - 66, 66);
            memcpy(PROP + n - 66, more, sizeof more);
            n += sizeof more;
        }
        memset(id, 0x11, 32);
        memset(key, 0x3c, 33);
        key[0] = 2;
        memcpy(op, fund_op().txid, 32);
        gz_rmsg_wr_init(&w, b1, sizeof b1);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, PROP, n);
        CHECK(n > 0 && gz_rmsg_wr_ok(&w));
        h_add_batch(h, h->incarnation, seq, GZ_SIGN_REC_ROUND_PROPOSAL, b1, w.n);
        b = &h->batches[h->n_batches - 1];
        gz_rmsg_wr_init(&w, b2, sizeof b2);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, op, 36); gz_rmsg_put(&w, 6, &one, 1); gz_rmsg_put(&w, 8, att, 2);
        gz_rmsg_put(&w, 10, &none, 1); gz_rmsg_put(&w, 12, item, 4); gz_rmsg_put(&w, 14, key, 33);
        h_add_batch(h, h->incarnation, seq + 1, GZ_SIGN_REC_ROUND_STARTED, b2, w.n);
        r = realloc(b->recs, 2 * sizeof *r);
        if (!r) abort();
        b->recs = r;
        b->recs[b->n++] = b[1].recs[0];
        free(b[1].recs);
        h->n_batches--;
    }
    if (!profile) return;
    memcpy(pin, own, 20);
    pin[0] ^= VC_PIN;
    memcpy(op, fund_op().txid, 32);
    gz_rmsg_wr_init(&w, b2, sizeof b2);
    gz_rmsg_put(&w, 2, SCOPE, 32); gz_rmsg_put(&w, 4, op, 36); gz_rmsg_put(&w, 6, &profile, 1); gz_rmsg_put(&w, 8, pin, 20);
    gz_put_u32(v, version);
    gz_rmsg_put(&w, 10, v, 4);
    gz_put_u32(v, 290000);
    gz_rmsg_put(&w, 12, v, 4);
    h_add_batch(h, h->incarnation, seq + 2, GZ_FUND_REC_PROFILE, b2, w.n);
}

static uint64_t VC_SENT;                                       /* the packages sent, as one number */
static size_t VC_N;
static void vc_on_action(void *hv, const gz_action_t *a)
{
    (void)hv;
    if (a->kind != GZ_ACTION_BROADCAST_PACKAGE) return;
    VC_N++;
    for (size_t i = 0; i < a->u.broadcast_package.txs.len; i++) VC_SENT = (VC_SENT ^ a->u.broadcast_package.txs.data[i]) * 1099511628211u;
}

static void test_version_locked(void)
{
    static const struct { int form; uint8_t profile; uint32_t version; int locked; uint8_t pin; } row[] = {
        {1, 1, 1, 0, 0}, {1, 0, 0, 0, 0},                            /* b and a: loads */
        {1, 1, 2, 1, 0}, {1, 2, 1, 1, 0}, {1, 2, 2, 1, 0},            /* c */
        {0, 1, 1, 1, 0},                                       /* o: no proposal, and a plan */
        {1, 1, 3, 1, 0}, {1, 1, 0xffffffffu, 1, 0},            /* a version above this software's, beside a proposal it reads */
        {1, 1, 0, 1, 0}, {1, 3, 1, 1, 0}, {1, 1, 1, 1, 1},     /* version 0, a profile of no kind, another import's pin */
        {2, 1, 1, 1, 0}, {2, 0, 0, 1, 0}};                     /* h: newer software's proposal */
    uint64_t sent[sizeof row / sizeof row[0]];
    build(4);
    int m0 = member_at_depth2();
    CHECK(m0 >= 0);
    if (m0 < 0) return;
    for (size_t i = 0; i < sizeof row / sizeof row[0]; i++) {
        h_t h;
        size_t m;
        h_batch_t last;
        int fails = check_failures;
        cl_member(&h, (uint32_t)m0, 0, NULL, 0);
        go_live(&h, (uint32_t)m0);
        last = h.batches[h.n_batches - 1];
        VC_PIN = row[i].pin;
        vc_save(&h, last.id.sequence + 1, row[i].form, row[i].profile, row[i].version);
        VC_PIN = 0;
        m = h_mark(&h);
        CHECK(h_restart(&h) == GZ_OK);
        CHECK(h_said(&h, m, "kept=exit_only") == row[i].locked);
        chain_ev(&h, GZ_CHAIN_NEW_TIP, 290000);
        m = h_mark(&h);
        cl_check(&h, 0x41);
        /* kills vs-closed-together */
        CHECK(h_said(&h, m, row[i].locked ? "close-answer not-ready scope=5c5c5c5c reason=8" : "close-answer not-ready scope=5c5c5c5c reason=3"));
        CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 0 && h_count(&h, 0, GZ_ACTION_BROADCAST_PACKAGE) == 0);
        leave(&h, GZ_CMD_LEAVE_ALONE);
        CHECK(h_records_of(&h, GZ_XE_REC_STARTED) == 1 && started_reason(&h) != GZ_XE_WHY_GATE_FAILED);
        for (size_t k = 0; k < h.n_log; k++) {
            gz_event_t s;
            if (h.log[k].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
            memset(&s, 0, sizeof s);
            s.kind = GZ_EVENT_CHAIN;
            s.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
            s.u.chain.outpoint = h.log[k].a.u.watch_outpoint.outpoint;
            h_event(&h, &s);
        }
        VC_SENT = 14695981039346656037u;
        VC_N = 0;
        h.on_action = vc_on_action;
        chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);
        h.on_action = NULL;
        CHECK(VC_N == 1);
        sent[i] = VC_SENT;
        CHECK(sent[i] == sent[0]);
        CHECK_NO_NODE_ERROR(&h);
        if (check_failures > fails) printf("  version locked: row %u\n", (unsigned)i);
        h_free(&h);
    }
}

int main(void)
{
    test_sizes();
    test_no_memory();
    test_unknown();
    test_leave_alone();
    test_void_ends_exit();
    test_package_passes();
    test_host();
    test_m5_gate();
    test_view();
    test_step_over_cap();
    test_view_none();
    test_live_rebuild();
    test_real_signatures();
    test_plans_table();
    test_live_retry();
    test_unknown_records();
    test_member_no_host_role();
    test_watch_budget();
    test_s2_end_to_end();
    test_plan_before_live();
    test_live_without_plan();
    test_live_picks_its_round();
    test_live_stale_plan_refused();
    test_leave_request_ids();
    test_leave_preview_id();
    test_close_after_own_exit();
    test_close_spend_not_exit();
    test_close_held_leave();
    test_close_basis_at_live();
    test_gate_failed_leave();
    test_gate_failed_full();
    test_gate_failed_host();
    test_version_locked();
    CL_LOCKED = 1;
    test_close_spend_not_exit();
    CL_LOCKED = 0;
    free(EXIT_MEM);
    free(CL_MEM);
    free(CL_SIGN_MEM);
    return check_done();
}

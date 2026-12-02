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
#include "gazpacho/tree_import.h"
#include "gazpacho/view.h"
#include "gazpacho/round_msg.h"

#define END (290000u + 180u)

static gz_tree_t TREE;
static gz_tree_params_t P;
static uint8_t SIGS[GZ_TREE_MAX_NODES][64];
static gz_tree_crypto_t CR;
static uint8_t HOSTK[33], MEM[16][33];
static uint32_t NMEM;
static uint8_t SCOPE[32];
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
    tr_sha256((const uint8_t *)"gazpacho test funding", 21, in.funding_txid);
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

static void node_with_exits(h_t *h, int host, int with_mem)
{
    h_init(h, host, 0);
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

static gz_status_t leave(h_t *h, uint16_t code)
{
    h_arg_t a[1] = {{12, SCOPE, 32}};
    return h_cmd(h, code, a, 1);
}

/* ---- 1. sizes and budgets ------------------------------------------------ */

static void test_sizes(void)
{
    CHECK(GZ_NODE_MAX_EXITS == 4);
    CHECK(gz_node_exit_size() == GZ_NODE_MAX_EXITS * sizeof(gz_xe_t));
    CHECK(GZ_NODE_EXIT_WATCHES == 4u * 3u * (8u + 2u));
    CHECK(GZ_NODE_MAX_WATCHES >= 2 * TE_MAX_WATCHES + GZ_NODE_MAX_SLOTS * TS_MAX_WATCHES +
                                    GZ_NODE_FUNDING_WATCHES + GZ_NODE_EXIT_WATCHES);
    CHECK(GZ_NODE_MAX_WATCHES <= 256);          /* the program's chain worker holds 256 */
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

    /* Nothing changed: no new object. */
    before = VF_N;
    chain_ev(&h, GZ_CHAIN_TIP_SYNCED, 290000);
    CHECK(VF_N == before);

    /* A restart: the object again (rule 7), as it was. */
    before = VF_N;
    CHECK(h_restart(&h) == GZ_OK);
    CHECK(VF_N > before);
    CHECK(vf_u8(GZ_VFA_EXIT) == GZ_VFA_EXIT_EXITING && vf_u32(GZ_VFA_EXIT_STARTED) == 290000);
    CHECK(vf_step(0, NULL) == GZ_XE_ST_SENT);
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
    tr_sha256((const uint8_t *)"gazpacho test funding", 21, p.funding_txid);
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
    gz_sign_round_t *r = &c->sign->rounds[0];
    size_t n = make_proposal();
    CHECK(n > 0);
    s->kind = SLOT_KIND_LOBBY;
    s->state = open ? SLOT_OPEN : 0;
    s->host = 0;
    memcpy(s->scope, SCOPE, 32);
    s->lobby.m.terms = TERMS;
    s->lobby.m.have_terms = 1;
    memset(r, 0, sizeof *r);
    r->state = state;
    r->me = (uint8_t)(member + 1);
    memcpy(r->def.outer_digest, SCOPE, 32);
    r->def.n_items = (uint16_t)TREE.n_nodes;
    r->proposal_len = (uint32_t)n;
    memcpy(r->proposal, PROP, n);
    for (uint32_t i = 0; i < TREE.n_nodes; i++) {
        memcpy(r->final_sig[i], SIGS[i], 64);
        r->have_final[i] = (uint8_t)(all_finals || i + 1 < TREE.n_nodes);
    }
}

static void live_from_signing(h_t *h)
{
    gz_c_test_exit_arm_scope((gz_node_t *)h->n, SCOPE);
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
    free(SIGN_MEM);
    SIGN_MEM = NULL;
}

int main(void)
{
    test_sizes();
    test_no_memory();
    test_unknown();
    test_leave_alone();
    test_package_passes();
    test_host();
    test_m5_gate();
    test_view();
    test_view_none();
    test_live_rebuild();
    free(EXIT_MEM);
    return check_done();
}

/* No funding is signed without a saved plan to get the host's money back (docs/design-2026-12/SOLO-SWITCHES.md rows 13
 * and 14; spec/exit.md 6.8; core/node/signslot.c sg_outcome, exitslot.c gz_xs_check, recslot.c gz_rec_check). HH-48.
 *
 * WHAT IS REAL HERE: a whole host node over its own journal: its funding engine (the attempt's plan, H1, the signed
 * funding, the sending), its recovery, its exit and close parts, and its lobby's end. The round's tree and payouts are the
 * tree library's, and every final signature is its signers' own MuSig2 signature, so the node's checks run on real bytes.
 * WHAT IS PUT IN BY HAND: the lobby in Signing with its four members connected, and the round every member has acked:
 * no host proposes a solo tree before the switch (row 3). After a start both are put back as the journal says they stood.
 * The node is then given the one thing under test, the signing engine's outcome Funding, through the hook the signing
 * engine calls. The plan is made by the node alone: no test hands it a definition, and gz_node_rec_arm is never called.
 * Two builds run it: node_planfirst over the test library, and node_planfirst_release over the one a release links, which
 * has no recovery: every solo tree's funding is refused there, and every other form goes where it went (test_release).
 * test_node_solo, over the library that loads a solo tree, builds it a third time (PLAN_AND_WALK) for one test alone: the
 * host's question above and the member's, whether its end-date walk is there, on the two sides of one round (D-landc-1).
 * A KILL is a jump out of the node's list: what was not done yet never happens.
 * Each mutant of tests/node/mutants.d/planfirst.txt is named beside the assertion that kills it. */
#include <setjmp.h>
#include "../tree/tree_test.h"
#include "../lobby/lobby_test.h"
#include "node_test.h"
#include "internal.h"
#include "gazpacho/node_rec.h"
#include "gazpacho/tree_import.h"
#include "gazpacho/round_msg.h"
#include "../../signer/tests/d2_sign.h"

#define NM 4u
#define TIP0 3000u
static uint32_t END = 5000u;             /* E */
#define WAIT_S 3600u                     /* how long an acked attempt waits for the chain view */

static h_t N;
static gz_tree_crypto_t CR;
static void *MEM_SIGN, *MEM_EXIT, *MEM_REC, *MEM_CLOSE;
#ifdef GZ_TEST_KINDS
static int WITH_REC = 1;
#else
static int WITH_REC;                     /* a release has no recovery to give */
#endif
static int WITH_EXIT = 1, MODE = GZ_HOST_FUNDING_AUTO;
#ifdef GZ_TEST_KINDS
static int KEPT;                         /* the lobby's state at the last start */
#endif
#define LOBBY_KEPT ((uint32_t)GZ_AREA_TEST_SLOT << 16 | 2u)    /* a type the test build's start passes over */
static jmp_buf DEAD;
static int KILL_IN;                      /* killed at its KILL_IN-th action from now; 0: not */
static uint32_t SENT;                    /* transactions handed to a broadcast */
static uint8_t SENT_ID[32];
static uint32_t TIP;
static uint8_t HASH;                     /* the tip's block */

/* ---- one lobby and its attempts ---- */

static uint8_t SCOPE[32];
static gz_terms_outer_t TERMS;
static gz_tree_params_t PRM;
static gz_tree_participant_t PARTS[NM + 1];
static uint8_t KEYS[NM][33], SCRIPTS[NM][34];
static lt_signer_t HOST_KEYS;
static gz_link_t LINKS[NM];

typedef struct {                         /* one attempt, as its round holds it */
    gz_outpoint_t funding;
    gz_tree_t t;
    gz_payouts_t ps;
    gz_sign_round_t r;
    uint8_t check[32];
} att_t;
static att_t A[5];
static uint8_t TXB[GZ_PAYOUT_TX_MAX];

static gz_node_t *node(void) { return N.n; }

/* ---- the host's wallet: one coin and its change (the funding engine's port) ---- */

static struct { uint8_t tx[8][200]; size_t len[8]; uint32_t n, made, signs, released; int locked; } WAL;
static int wal_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must, uint8_t *tx,
                    size_t cap, size_t *len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    uint8_t *p = tx;
    (void)ctx; (void)feerate;
    if (cap < 200 || max_prev < 1) return 0;
    memset(tx, 0, 200);
    p[0] = 2; p[4] = 1; p += 5;
    if (must) { memcpy(p, must->txid, 32); p[32] = (uint8_t)must->vout; }
    else memset(p, 0x31, 32);
    p += 36; *p++ = 0; memset(p, 0xff, 4); p[0] = 0xfe; p += 4;
    *p++ = 2;
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(amount >> (8 * i));
    p[8] = 34; memcpy(p + 9, script, 34); p += 43;
    p[0] = 0x10; p[1] = (uint8_t)++WAL.made; p[2] = 1;             /* another change, so another transaction */
    p[8] = 34; p[9] = 0x51; p[10] = 0x20; memset(p + 11, 0xcc, 32); p += 43 + 4;
    *len = (size_t)(p - tx);
    memset(&prev[0], 0, sizeof prev[0]);
    prev[0].amount = amount + 0x10000u + 256u * WAL.made + 0x10u + 200u;
    prev[0].script_len = 34; prev[0].script[0] = 0x51; prev[0].script[1] = 0x20; memset(prev[0].script + 2, 0xaa, 32);
    *n_prev = 1;
    memcpy(WAL.tx[WAL.n % 8], tx, *len);
    WAL.len[WAL.n++ % 8] = *len;
    return 1;
}
static int wal_sign(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *len)
{
    (void)ctx;
    for (uint32_t i = 0; i < 8 && !WAL.locked; i++) {
        uint8_t id[32];
        size_t n = WAL.len[i];
        if (!n) continue;
        gz_tx_txid(WAL.tx[i], n, id);
        if (memcmp(id, txid, 32) != 0 || cap < n + 68u) continue;
        memcpy(out, WAL.tx[i], 4);
        out[4] = 0; out[5] = 1;
        memcpy(out + 6, WAL.tx[i] + 4, n - 8u);
        out[n - 2u] = 1; out[n - 1u] = 64; memset(out + n, 0xa5, 64);
        memset(out + n + 64u, 0, 4);
        *len = n + 68u;
        WAL.signs++;
        return 1;
    }
    return 0;
}
static int wal_adopt(void *ctx, const uint8_t *tx, size_t len, const uint8_t script[34], uint64_t amount)
{ (void)ctx; (void)tx; (void)len; (void)script; (void)amount; return 1; }
static void wal_release(void *ctx, const uint8_t *tx, size_t len) { (void)ctx; (void)tx; (void)len; WAL.released++; }
static int wal_back(void *ctx, const uint8_t txid[32], uint32_t index, uint64_t fee, uint8_t *out, size_t cap, size_t *len)
{ (void)ctx; (void)txid; (void)index; (void)fee; (void)out; (void)cap; (void)len; return 0; }
static int wal_can(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have, size_t *n)
{ (void)ctx; (void)amount; (void)feerate; *have = UINT64_C(1) << 40; *n = 1; return 1; }

/* ---- the machine ---- */

static void on_act(void *h, const gz_action_t *a)
{
    (void)h;
    if (KILL_IN && --KILL_IN == 0) longjmp(DEAD, 1);
    if (a->kind == GZ_ACTION_BROADCAST) {
        uint8_t bare[1024];
        size_t bl;
        int wit;
        CHECK(gz_xe_strip_witness(a->u.broadcast.tx.data, a->u.broadcast.tx.len, bare, sizeof bare, &bl, &wit) && wit);
        gz_tx_txid(bare, bl, SENT_ID);
        SENT++;
    }
    if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) SENT++;
}

static size_t records(uint32_t type) { return h_records_of(&N, type); }

#ifdef GZ_TEST_KINDS
static gz_bytes_t last_of(uint32_t type)
{
    gz_bytes_t v = { NULL, 0 };
    for (size_t b = 0; b < N.n_batches; b++)
        for (size_t k = 0; k < N.batches[b].n; k++) if (N.batches[b].recs[k].type == type) v = N.batches[b].recs[k].bytes;
    return v;
}
#endif

/* The program's exit port: the recovery's transactions are test_node_hostrec's and the regtests' matter, so no step here
 * asks it to hold a tree, and none to sweep. */
static int port_hold(void *ctx, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *tree, uint32_t pin)
{
    (void)ctx; (void)k; (void)in; (void)tree; (void)pin;
    return 1;
}
static int port_take(void *ctx, const uint8_t scope[32], uint32_t *index) { (void)ctx; (void)scope; *index = 9; return 1; }
static int port_sweep(void *ctx, const gz_node_exit_key_t *k, uint32_t dest, const gz_xe_sweep_in_t *in, size_t n,
                      uint32_t locktime, uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    (void)ctx; (void)k; (void)dest; (void)in; (void)n; (void)locktime; (void)rate; (void)tx; (void)cap;
    *tx_len = 0;
    return 0;
}
static const gz_node_exit_port_t PORT = { port_hold, port_take, port_sweep, NULL, NULL, NULL, NULL, NULL };

/* A start over what the journal holds. The lobby was put in by hand, so its own records are kept from the load. */
static gz_status_t boot(void)
{
    for (size_t b = 0; b < N.n_batches; b++)
        for (size_t k = 0; k < N.batches[b].n; k++)
            if (N.batches[b].recs[k].type >> 16 == GZ_AREA_LOBBY) N.batches[b].recs[k].type = LOBBY_KEPT;
    N.cfg.exit_mem = WITH_EXIT ? MEM_EXIT : NULL;
    N.cfg.exit_mem_size = WITH_EXIT ? gz_node_exit_size() : 0;
    N.cfg.exit_slots = WITH_EXIT ? 1u : 0u;
    N.cfg.exit_port = WITH_EXIT ? &PORT : NULL;
    N.cfg.rec_mem = WITH_REC ? MEM_REC : NULL;
    N.cfg.rec_mem_size = WITH_REC ? gz_node_rec_size() : 0;
    memset(MEM_CLOSE, 0, gz_node_close_size());
    N.cfg.close_mem = MEM_CLOSE;
    N.cfg.close_mem_size = gz_node_close_size();
    h_new_node(&N);
    N.on_action = on_act;
    N.n_log = 0;
    return h_start(&N);
}

static void machine(void)
{
    static gz_wallet_port_t w;
    if (N.batches) h_free(&N);
    KILL_IN = 0; SENT = 0;
    memset(&WAL, 0, sizeof WAL);
    h_init(&N, 1, 0);
    w.plan = wal_plan; w.sign_plan = wal_sign; w.adopt = wal_adopt; w.release = wal_release; w.spend_back = wal_back; w.can_plan = wal_can;
    N.cfg.secp = test_ctx();
    N.cfg.tree_crypto = &CR;
    N.cfg.sign_mem_size = gz_node_sign_size();
    N.cfg.sign_mem = MEM_SIGN ? MEM_SIGN : (MEM_SIGN = malloc(gz_node_sign_size()));
    if (!MEM_EXIT) MEM_EXIT = malloc(gz_node_exit_size());
    if (!MEM_REC) MEM_REC = malloc(gz_node_rec_size());
    if (!MEM_CLOSE) MEM_CLOSE = malloc(gz_node_close_size());
    if (!MEM_SIGN || !MEM_EXIT || !MEM_REC || !MEM_CLOSE) abort();
    N.cfg.wallet = &w;
    N.cfg.tip = TIP0;
    CHECK(boot() == GZ_OK);
    CHECK(node()->fund_on == 1 && node()->sign_on);
}

/* ---- the chain view ---- */

static void chain(gz_chain_event_t c)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = c;
    CHECK(h_event(&N, &ev) == GZ_OK);
}
static void new_tip(uint32_t height, uint8_t hash)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_NEW_TIP;
    c.height = height;
    c.block_time = (uint32_t)(N.clock / 1000u);
    memset(c.block_hash, hash, 32);
    TIP = height; HASH = hash;
    chain(c);
}
/* Every watch of the exit area answered: nothing on chain, or `seen` confirmed at `at`. */
static void answers(const uint8_t *seen, uint32_t at)
{
    for (int i = 0; i < MAX_WATCHES; i++) {
        const watch_t *w = &node()->watches[i];
        gz_chain_event_t c;
        if (!w->used || !(w->mask & (1u << ENG_EXIT))) continue;
        memset(&c, 0, sizeof c);
        c.is_tx = w->is_tx;
        memcpy(w->is_tx ? c.txid : c.outpoint.txid, w->key, 32);
        if (!w->is_tx) c.outpoint.vout = gz_get_u32(w->key + 32);
        if (seen && w->is_tx && memcmp(w->key, seen, 32) == 0) {
            c.kind = GZ_CHAIN_TX_CONFIRMED; c.height = at; c.confirmations = TIP - at + 1u;
            chain(c);
            c.height = c.confirmations = 0;
        }
        c.kind = GZ_CHAIN_WATCH_SYNCED;
        chain(c);
    }
}
static void synced(uint32_t height, uint8_t hash)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_TIP_SYNCED;
    c.height = height;
    memset(c.block_hash, hash, 32);
    chain(c);
}
static void look(uint32_t height, uint8_t hash) { new_tip(height, hash); answers(NULL, 0); synced(height, hash); }
#ifdef GZ_TEST_KINDS
static void tick(void) { CHECK(h_timer(&N, gz_timer_pack(GZ_AREA_EXIT, 0, GZ_REC_TIMER)) == GZ_OK); }
#endif

/* ---- the lobby and its round, by hand ---- */

static void make_lobby(uint8_t tag)
{
    t1_terms(&TERMS);
    TERMS.deadline += tag;
    memset(SCOPE, 0, 32);
    SCOPE[0] = 0x9f; SCOPE[1] = tag;
    CHECK(gz_tree_params_solo(&TERMS, NM, &PRM) == GZ_TREE_P_OK);
    memset(PARTS, 0, sizeof PARTS);
    for (uint32_t k = 0; k <= NM; k++) {
        CHECK(d2s_pub(test_ctx(), k, PARTS[k].factory_key) && d2s_pub(test_ctx(), 100u + k, PARTS[k].contribution_key));
        if (!k) continue;
        memcpy(KEYS[k - 1], PARTS[k].factory_key, 33);
        SCRIPTS[k - 1][0] = 0x51; SCRIPTS[k - 1][1] = 0x20;
        memcpy(SCRIPTS[k - 1] + 2, PARTS[k].contribution_key + 1, 32);
    }
    lt_key(&HOST_KEYS.key[1], "planfirst host");
    lt_key(&HOST_KEYS.key[2], "planfirst host contribution");
    lt_key(&HOST_KEYS.key[3], "planfirst host factory");
}

/* Slot `i`: the lobby in `state`, its four members chosen and connected. */
static void put_lobby(int i, int state)
{
    slot_t *s = &node()->slots[i];
    gz_lobby_host_t *h = &s->lobby.h;
    s->state = SLOT_OPEN; s->kind = SLOT_KIND_LOBBY; s->host = 1; s->node = node();
    memcpy(s->scope, SCOPE, 32);
    s->key_epoch = 3; s->key_index = 5;
    h->terms = TERMS;
    h->state = state;
    h->budget_ms = 1;
    h->crypto = lt_crypto(&HOST_KEYS);
    h->ports = node()->ports;
    memcpy(h->scope, SCOPE, 32);
    memcpy(h->me.factory_key, PARTS[0].factory_key, 33);
    gz_sg_signing(s, &h->signing);
    h->n_seats = NM;
    for (uint32_t k = 0; k < NM; k++) {
        memcpy(h->seats[k].ckey, PARTS[k + 1].contribution_key, 33);
        memcpy(h->seats[k].fkey, PARTS[k + 1].factory_key, 33);
        memcpy(h->seats[k].pscript, SCRIPTS[k], 34);
        h->seats[k].state = GZ_SEAT_READY;
        h->seats[k].chosen = 1;
        h->conns[k].used = 1;
        memcpy(h->conns[k].key, PARTS[k + 1].contribution_key, 33);
        h_host_pub(&N, LINKS[k].local.key);
        memcpy(LINKS[k].remote.key, PARTS[k + 1].contribution_key, 33);
        h->conns[k].link = LINKS[k];
    }
}
/* A lobby that ended has given its slot back: its state is then the one its last record holds. */
static int lobby_state(void)
{
    int i = gz_route_slot_by_scope(node(), SCOPE), state = -1;
    if (i >= 0) return node()->slots[i].lobby.h.state;
    for (size_t b = 0; b < N.n_batches; b++)
        for (size_t k = 0; k < N.batches[b].n; k++) {
            const gz_record_t *rec = &N.batches[b].recs[k];
            uint8_t scope[32], s8;
            uint16_t reason;
            const uint8_t *cancel;
            size_t len;
            if (rec->type == GZ_REC_LOBBY_ENDED && gz_lobby_rec_ended(rec, scope, &s8, &reason, &cancel, &len) && !memcmp(scope, SCOPE, 32))
                state = s8;
        }
    return state;
}

/* A step of the node's own, in an event of its own: what the node's events end with comes after it. */
static void step_begin(void)
{
    gz_node_t *c = node();
    gz_action_list_reset(&N.list);
    c->base = 0;
    memset(c->owner, -1, sizeof c->owner);
    memset(c->busy, 0, sizeof c->busy);
    c->bracket_on = 0; c->n_deferred = 0; c->nested_bytes = 0; c->n_sq = 0; c->sg_defer = 0;
    c->sg_touched = c->sg_cancel_due = 0;
}
static void step_done(gz_status_t st)
{
    CHECK(st == GZ_OK);
    h_execute(&N, &N.list);
    h_confirm_all(&N);
}

/* Attempt `a` of the lobby: its funding planned by the node's own engine, its tree on that, and its round signed by all. */
static int attempt_as(att_t *t, uint16_t no, int released, uint8_t tag, const gz_terms_outer_t *o)
{
    gz_fund_plan_in_t in;
    gz_fund_plan_out_t res;
    gz_tree_proposal_t p;
    gz_tree_build_in_t bi;
    gz_rmsg_propose_in_t pi;
    gz_rmsg_wr_t wr;
    gz_tree_params_t prm;
    static uint8_t rec44[4 + 255 * 43];
    uint8_t internal[32], q[32], txid[32], sh[32], hr[32], sig[64];
    size_t len, h, k, n = 0;
    gz_status_t st;
    memset(t, 0, sizeof *t);
    CHECK(gz_tree_params_solo(o, NM, &prm) == GZ_TREE_P_OK);
    memset(t->check, (int)(0x40u + tag), 32);
    CHECK(CR.agg_tweak(CR.ctx, PARTS[0].factory_key, (const uint8_t(*)[33])KEYS, NM, NULL, internal, q));
    memset(&p, 0, sizeof p);
    p.funding_script[0] = 0x51; p.funding_script[1] = 0x20; memcpy(p.funding_script + 2, q, 32);
    p.funding_script_len = 34;
    memset(&in, 0, sizeof in);
    memcpy(in.scope, SCOPE, 32);
    memcpy(in.check, t->check, 32);
    in.attempt = no;
    in.amount = prm.funding_amount;
    memcpy(in.script, p.funding_script, 34);
    in.released = released;
    step_begin();
    st = gz_fd_plan(node(), &in, &N.list, &res);
    if (!res.ok) { step_done(st); return 0; }
    {
        static uint8_t ftx[GZ_FUND_MAX_TX];
        memcpy(ftx, res.tx, res.tx_len);
        p.funding_tx = ftx; p.funding_tx_len = res.tx_len;
        t->funding = res.funding;
    }
    step_done(st);
    p.purpose = 1; p.terms_version = 1;
    memcpy(p.funding_txid, t->funding.txid, 32);
    p.funding_vout = t->funding.vout;
    p.funding_amount = prm.funding_amount;
    p.participants = PARTS; p.n_participants = NM + 1;
    p.lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    p.end_height = END; p.tree_anchors = 1; p.tree_feerate = o->tree_feerate; p.fixed_levels = prm.D;
    p.k = 1; p.layer_step = GZ_TREE_SLICE1_STEP; p.layer_states = GZ_TREE_SLICE1_STATES;
    p.nonces_due_ms = p.sigs_due_ms = o->step_timeout_ms;
    p.payout_scripts = (const uint8_t(*)[34])SCRIPTS; p.n_payout_scripts = NM;
    p.has_leaf_form = 1; p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2; bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO; bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.levels = prm.levels; bi.n_levels = prm.n_levels; bi.fixed_levels = p.fixed_levels; bi.n_members = NM;
    bi.host_key = PARTS[0].factory_key; bi.member_keys = (const uint8_t(*)[33])KEYS;
    bi.tree_feerate = p.tree_feerate; bi.lstock_csv = p.lstock_delay; bi.capacity = prm.capacity;
    memcpy(bi.funding_txid, p.funding_txid, 32); bi.funding_vout = p.funding_vout; bi.funding_amount = p.funding_amount;
    memcpy(bi.funding_script, p.funding_script, 34);
    CHECK(gz_tree_build(&bi, &CR, &t->t) == GZ_TREE_B_OK);
    CHECK(gz_tree_payouts(&t->t, END, p.tree_feerate, &t->ps) == GZ_PAYOUT_OK);
    CHECK(gz_payout_tx(&t->ps, &t->ps.p[0], (const uint8_t(*)[34])SCRIPTS, TXB, sizeof TXB, &len, txid, sh) == GZ_PAYOUT_OK);
    p.distribution_len = gz_tree_record44(TXB, len, rec44, sizeof rec44);
    p.distribution = rec44; p.has_distribution = 1;
    p.n_tiers = 1; p.tier_sizes[0] = (uint32_t)t->t.n_nodes + t->ps.n;
    /* the round */
    t->r.state = GZ_SIGN_ROUND_DONE;
    memset(t->r.id, (int)(0x80u + tag), 32);
    memcpy(t->r.check_id, t->check, 32);
    t->r.attempt = no;
    t->r.seq = tag;
    t->r.def.purpose = 1;
    t->r.def.design2 = 1;
    memcpy(t->r.def.outer_digest, SCOPE, 32);
    memcpy(t->r.def.funding_txid, p.funding_txid, 32);
    t->r.def.funding_vout = p.funding_vout; t->r.def.funding_amount = p.funding_amount;
    memcpy(t->r.def.funding_script, p.funding_script, 34);
    t->r.def.end_height = END;
    t->r.def.n_participants = NM + 1;
    memcpy(t->r.def.chain, N.cfg.chain, 32);
    for (uint32_t m = 0; m <= NM; m++) {
        memcpy(t->r.def.participants[m].contribution_key, PARTS[m].contribution_key, 33);
        memcpy(t->r.def.participants[m].factory_key, PARTS[m].factory_key, 33);
    }
    for (uint32_t m = 1; m <= NM; m++) gz_pset_add(&t->r.acked, m);
    for (uint32_t i = 0; i < (uint32_t)t->t.n_nodes + t->ps.n; i++, n++) {
        uint32_t idx[NM + 1] = { 0 };
        uint8_t out[32];
        const uint8_t *tx, *msg, *spent, *merkle;
        uint32_t first, count;
        if (i < t->t.n_nodes) {
            const gz_tree_node_t *nd = &t->t.node[i];
            tx = nd->tx; len = nd->tx_len; msg = nd->sighash; spent = nd->spent_script;
            merkle = nd->has_merkle ? nd->merkle : NULL; first = nd->first; count = nd->count;
        } else {
            const gz_payout_t *po = &t->ps.p[i - t->t.n_nodes];
            CHECK(gz_payout_tx(&t->ps, po, (const uint8_t(*)[34])SCRIPTS, TXB, sizeof TXB, &len, txid, sh) == GZ_PAYOUT_OK);
            tx = TXB; msg = sh; spent = po->spent_script;
            merkle = po->has_merkle ? po->merkle : NULL; first = po->first; count = po->count;
        }
        for (uint32_t m = 0; m < count; m++) idx[1 + m] = 1u + first + m;
        CHECK(gz_sign_item_set_tx(&t->r.def, (uint16_t)n, tx, len));
        t->r.def.items[n].n_signers = (uint8_t)(1u + count);
        for (uint32_t m = 0; m <= count; m++) t->r.def.items[n].signers[m] = (uint8_t)idx[m];
        CHECK(d2s_sign(test_ctx(), idx, 1u + count, merkle, msg, t->r.final_sig[n], out) && memcmp(out, spent + 2, 32) == 0);
        t->r.have_final[n] = 1;
    }
    t->r.def.n_items = (uint16_t)n;
    memset(hr, 0xa3, 32); memset(sig, 0x14, 64);
    memset(&pi, 0, sizeof pi);
    pi.round_id = t->r.id; pi.check_id = t->check; pi.host_random = hr;
    pi.has_attempt = 1; pi.attempt = no;
    pi.p = &p;
    pi.distribution = p.distribution; pi.distribution_len = p.distribution_len;
    h = gz_rmsg_header(t->r.proposal, sizeof t->r.proposal, GZ_KIND_ROUND_PROPOSE, SCOPE);
    k = gz_rmsg_propose_encode(&pi, t->r.proposal + h, sizeof t->r.proposal - h);
    CHECK(h > 0 && k > 0);
    gz_rmsg_wr_init(&wr, t->r.proposal + h + k, sizeof t->r.proposal - h - k);
    gz_rmsg_put(&wr, GZ_RMSG_SIG_TYPE, sig, 64);
    CHECK(gz_rmsg_wr_ok(&wr));
    t->r.proposal_len = (uint32_t)(h + k + wr.n);
    return 1;
}
static int attempt(att_t *t, uint16_t no, int released, uint8_t tag) { return attempt_as(t, no, released, tag, &TERMS); }

static void put_round(int place, const att_t *t) { node()->sign->rounds[place] = t->r; }

static gz_sign_outcome_t OUT;
static gz_status_t outcome_step(gz_node_t *c, int eng, gz_action_list_t *out)
{
    (void)eng;
    return c->sign->cfg.outcome(c->sign->cfg.hook_ctx, &OUT, out);
}

/* The last ack is in: the signing engine's outcome, as it is given, and the end of that event. */
static size_t M0;                        /* the log's mark before it */
static void outcome_of(const uint8_t *scope, const att_t *t)
{
    memset(&OUT, 0, sizeof OUT);
    OUT.kind = GZ_SIGN_OUTCOME_FUNDING;
    OUT.scope = scope; OUT.check_id = t->check; OUT.round_id = t->r.id; OUT.attempt = t->r.attempt; OUT.released = 1;
}
static void complete(const att_t *t)
{
    gz_status_t st;
    outcome_of(SCOPE, t);
    M0 = h_mark(&N);
    step_begin();
    st = gz_c_own_bracket(node(), ENG_SIGN, outcome_step, &N.list);
    if (st == GZ_OK) st = gz_rec_after(node(), &N.list);
    step_done(st);
}

/* A host with one lobby in Signing, its first attempt acked by all. */
static void world(uint8_t tag)
{
#ifdef GZ_TEST_KINDS
    KEPT = GZ_LOBBY_SIGNING;
#endif
    machine();
    make_lobby(tag);
    look(TIP0, 1);
    put_lobby(0, GZ_LOBBY_SIGNING);
    CHECK(attempt(&A[0], 1, 0, 1));
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) if (node()->fund->fac[i].used) node()->fund->fac[i].mode = MODE;
    put_round(0, &A[0]);
}

#ifdef GZ_TEST_KINDS
/* What a start finds: the lobby as its last saved state says, the rounds still held. */
static void back(const att_t *t)
{
    int state = KEPT;
    for (size_t b = 0; b < N.n_batches; b++)
        for (size_t k = 0; k < N.batches[b].n; k++) {
            gz_bytes_t v;
            if (N.batches[b].recs[k].type != GZ_REC_LOBBY_STATE && N.batches[b].recs[k].type != GZ_REC_LOBBY_ENDED) continue;
            CHECK(gz_rec_find(N.batches[b].recs[k].bytes, 4, &v) == 1 && v.len == 1);
            if (v.len == 1) state = v.data[0];
        }
    KEPT = state;
    CHECK(boot() == GZ_OK);
    put_lobby(0, state);
    put_round(0, t);
}
#endif

/* ---- what is looked at ---- */

#ifdef GZ_TEST_KINDS
static int saves_in_list(uint32_t type)  /* the action of the last list that saves a record of `type`, or -1 */
{
    for (size_t i = M0, at = 0; i < N.n_log; i++, at++)
        for (size_t k = 0; N.log[i].a.kind == GZ_ACTION_SAVE && k < N.log[i].n_records && k < 8; k++)
            if (N.log[i].types[k] == type) return (int)at;
    return -1;
}
static int sent_in_list(void)
{
    for (size_t i = M0, at = 0; i < N.n_log; i++, at++) if (N.log[i].a.kind == GZ_ACTION_BROADCAST) return (int)at;
    return -1;
}
#endif

/* The members told that the lobby ended, since the last outcome. */
static uint32_t told(void)
{
    uint32_t n = 0;
    for (uint32_t m = 0; m < NM; m++) {
        int got = 0;
        for (size_t i = M0; i < N.n_log; i++)
            got |= N.log[i].a.kind == GZ_ACTION_SEND && N.log[i].kind == GZ_KIND_CANCEL && !memcmp(N.log[i].key, LINKS[m].remote.key, 33);
        n += (uint32_t)got;
    }
    return n;
}

#ifdef GZ_TEST_KINDS
/* The plan the recovery holds is attempt t's, and the journal's newest one is: made from the round alone. */
static int planned(const att_t *t)
{
    gz_bytes_t r = last_of(GZ_REC_INPUTS), v;
    gz_rec_status_t st;
    const uint32_t wd = END - (2u + (PRM.D + 1u) * 6u + 8u);       /* exit.md 4.4a at the signet constants, by hand */
    uint8_t vout[4];
    if (!r.data || !gz_node_rec_status(node(), SCOPE, 0, &st) || !gz_rec_planned(node(), SCOPE, &t->funding)) return 0;
    gz_put_u32(vout, t->funding.vout);
    return gz_rec_find(r, 0, &v) == 1 && v.len == 32 && !memcmp(v.data, SCOPE, 32) &&
           gz_rec_find(r, 4, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == END &&
           gz_rec_find(r, 6, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == wd &&             /* kills planfirst-e-wd */
           gz_rec_find(r, 10, &v) == 1 && v.len == 36 && !memcmp(v.data, t->funding.txid, 32) && !memcmp(v.data + 32, vout, 4) &&
           gz_rec_find(r, 28, &v) == 1 && v.len == sizeof SCRIPTS && !memcmp(v.data, SCRIPTS, sizeof SCRIPTS) &&
           gz_rec_find(r, 30, &v) == 1 && v.len == 64u * t->t.n_nodes && !memcmp(v.data, t->r.final_sig, v.len);
}

/* The exit area watches the funding of t and the output its root spends. */
static int watched(const att_t *t)
{
    int tx = 0, op = 0;
    for (int i = 0; i < MAX_WATCHES; i++) {
        const watch_t *w = &node()->watches[i];
        if (!w->used || !(w->mask & (1u << ENG_EXIT)) || memcmp(w->key, t->funding.txid, 32) != 0) continue;
        if (w->is_tx) tx = 1;
        else op = 1;
    }
    return tx && op;
}

#define FUNDED(t, sent) do { \
    CHECK(SENT == (sent) && !memcmp(SENT_ID, (t)->funding.txid, 32)); \
    CHECK(records(GZ_FUND_REC_SIGNED) == (sent)); \
    CHECK(lobby_state() == GZ_LOBBY_FUNDING && told() == 0); \
    CHECK(planned(t)); \
} while (0)

#endif

/* Nothing signed, nothing sent, no plan left, the coins free again, the lobby ended by name and every member told. */
static void nothing_funded(const char *why, size_t plans)
{
    if (!h_said(&N, M0, why)) {
        printf("  wanted %s; said:\n", why);
        for (size_t i = M0; i < N.n_log; i++) if (N.log[i].text[0]) printf("    %s\n", N.log[i].text);
    }
    CHECK(h_said(&N, M0, why));
    CHECK(WAL.signs == 0 && SENT == 0 && records(GZ_FUND_REC_SIGNED) == 0);
    CHECK(WAL.released == 1);
    CHECK(records(GZ_REC_INPUTS) == plans);
    CHECK(lobby_state() == GZ_LOBBY_FAILED);
    CHECK(told() == NM);
    CHECK_NO_NODE_ERROR(&N);
}

/* ---- the tests ---- */

static void cut_form(gz_sign_round_t *r)  /* the round's proposal without its record 54 (type 54, one byte) */
{
    uint8_t *b = r->proposal;
    uint32_t at = 0;
    for (uint32_t i = 0; i + 3u < r->proposal_len; i++) if (b[i] == 54 && b[i + 1] == 1 && b[i + 2] == GZ_TREE_LEAF_FORM_SOLO && b[i + 3] > 54) at = i;
    CHECK(at != 0);
    memmove(b + at, b + at + 3, r->proposal_len - at - 3u);
    r->proposal_len -= 3u;
}

#ifdef GZ_TEST_KINDS
/* The plan stands before the funding's signature, in one list with it; then a start finds both. */
static void test_planned_then_funded(void)
{
    int plan, sig, sent;
    world(1);
    CHECK(records(GZ_REC_INPUTS) == 0);
    complete(&A[0]);
    FUNDED(&A[0], 1);                                         /* kills planfirst-never-asked */
    plan = saves_in_list(GZ_REC_INPUTS); sig = saves_in_list(GZ_FUND_REC_SIGNED); sent = sent_in_list();
    CHECK(plan >= 0 && sig > plan && sent > sig);             /* one list: the plan, the signature, the sending */
    CHECK(saves_in_list(GZ_REC_LOBBY_STATE) == plan);         /* and the lobby's Funding in the plan's own batch */
    CHECK(records(GZ_REC_INPUTS) == 1);
    CHECK(records(GZ_CL_REC_BASIS) == 1);   /* the close's basis beside it: kills planfirst-no-basis */
    CHECK(watched(&A[0]));                                    /* in the same event: kills planfirst-unwatched */
    CHECK_NO_NODE_ERROR(&N);
    /* Live: the plan is there, nobody is told that there is none */
    {
        size_t m = h_mark(&N);
        step_begin();
        step_done(gz_xs_live(node(), SCOPE, &A[0].funding, &N.list));
        CHECK(!h_said(&N, m, "host_recovery_unplanned"));     /* kills planfirst-live-unplanned */
        gz_outpoint_t other = A[0].funding;                   /* the same transaction's other output is not the planned one */
        other.vout++;
        CHECK(gz_rec_planned(node(), SCOPE, &A[0].funding) && !gz_rec_planned(node(), SCOPE, &other));  /* kills planfirst-live-any-funding */
    }
    back(&A[0]);
    look(TIP0 + 1u, 2);
    CHECK(planned(&A[0]) && watched(&A[0]));
    CHECK(SENT >= 1 && WAL.signs == 1);
    CHECK_NO_NODE_ERROR(&N);
}

/* A round the plan cannot be made from: no signature of the funding, whatever H1 would say. */
static void test_hostile_rounds(void)
{
    const uint32_t items = 64;
    for (uint32_t i = 0, n = items; i < n; i++) {
        world(2);
        n = node()->sign->rounds[0].def.n_items;
        CHECK(n > A[0].t.n_nodes && n < items);
        node()->sign->rounds[0].have_final[i] = 0;            /* one signature missing: a payout's as well as the tree's */
        complete(&A[0]);
        nothing_funded("exit-plan-refused-unsigned", 0);      /* kills planfirst-signed */
        world(2);
        node()->sign->rounds[0].final_sig[i][9] ^= 1;         /* one that does not verify: H1 cannot see it */
        complete(&A[0]);
        nothing_funded("exit-plan-refused-signature", 0);     /* kills planfirst-payout-sig */
        world(2);
        gz_sign_item_txw(&node()->sign->rounds[0].def, (uint16_t)i)[10] ^= 1;     /* one of another transaction */
        complete(&A[0]);
        nothing_funded(i < A[0].t.n_nodes ? "exit-plan-refused-tree" : "exit-plan-refused-payouts", 0);   /* kills planfirst-tree, planfirst-payouts */
        world(2);                                             /* its neighbour's */
        memcpy(node()->sign->rounds[0].final_sig[i], A[0].r.final_sig[(i + 1u) % n], 64);
        complete(&A[0]);
        nothing_funded("exit-plan-refused-signature", 0);
    }
    world(2);
    node()->sign->rounds[0].def.n_items--;
    complete(&A[0]);
    nothing_funded("exit-plan-refused-tree", 0);              /* kills planfirst-count */
    /* the round of another attempt: its tree, whole and signed, spends another funding than the one signed next */
    world(2);
    node()->sign->rounds[0].def.funding_txid[4] ^= 1;
    complete(&A[0]);
    nothing_funded("exit-plan-refused-funding", 0);           /* kills planfirst-funding */
    world(2);                                                 /* the same transaction's other output */
    node()->sign->rounds[0].def.funding_vout ^= 1;
    complete(&A[0]);
    nothing_funded("exit-plan-refused-funding", 0);           /* kills planfirst-funding-vout */
    world(2);                                                 /* the proposal's funding transaction is not the one it names */
    {
        gz_sign_round_t *r = &node()->sign->rounds[0];
        const gz_tree_proposal_t *p = NULL;
        uint32_t at = 0;
        CHECK(gz_fd_proposal(node(), r, &p) && p->funding_tx_len > 60u);
        for (uint32_t i = 0; i + p->funding_tx_len <= r->proposal_len; i++)
            if (memcmp(r->proposal + i, WAL.tx[0], p->funding_tx_len) == 0) at = i;
        CHECK(at != 0);
        r->proposal[at + p->funding_tx_len - 1u] ^= 1;        /* its lock time */
        complete(&A[0]);
        nothing_funded("exit-plan-refused-funding", 0);       /* kills planfirst-funding-bytes */
    }
    world(2);                                                 /* a round of another lobby */
    node()->sign->rounds[0].def.outer_digest[3] ^= 1;
    complete(&A[0]);
    nothing_funded("exit-plan-refused-proposal", 0);          /* kills planfirst-scope */
    world(2);                                                 /* the round ends at another height than its proposal */
    node()->sign->rounds[0].def.end_height++;
    complete(&A[0]);
    nothing_funded("exit-plan-refused-proposal", 0);          /* kills planfirst-proposal */
    world(2);
    CHECK(attempt(&A[1], 2, 1, 2));                           /* the funding planned now is attempt 2's */
    WAL.released = 0;
    complete(&A[0]);                                          /* attempt 1's round has its plan; H1 sees the other funding */
    nothing_funded("fund-h1-refused", 1);
    /* a tree that agrees with itself and not with the lobby's frozen terms */
    world(2);
    {
        gz_terms_outer_t o = TERMS;
        o.tree_feerate *= 5u;
        step_begin();
        step_done(gz_fd_host_drop(node(), SCOPE, &N.list));
        WAL.released = 0;
        CHECK(attempt_as(&A[1], 2, 0, 2, &o));
        put_round(0, &A[1]);
        complete(&A[1]);
        nothing_funded("exit-plan-refused-terms", 0);         /* kills planfirst-terms */
    }
}

/* An end too near for the host's dates: refused by name one block before the last height that leaves no
 * wind-down at all, at it, and at the next, whose wind-down the plan itself refuses. */
static void test_dates(void)
{
    const uint32_t far = END;
    world(13);
    END = 2u + (PRM.D + 1u) * 6u + 8u - 1u;
    for (int i = 0; i < 3; i++, END++) {
        world(13);
        complete(&A[0]);
        nothing_funded("exit-plan-refused-dates", 0);         /* kills planfirst-dates-name */
    }
    END = far;
}

/* What the node's own path answers before it comes here, asked of the recovery's check alone: no lobby of this scope, and
 * a lobby larger than a plan. */
static void test_second_line(void)
{
    static gz_sign_round_t r;
    static uint8_t scripts[GZ_REC_MAX_MEMBERS + 1u][34];
    gz_tree_proposal_t p;
    const gz_tree_proposal_t *q = NULL;
    uint8_t other[32];
    gz_status_t st;
    world(14);
    r = node()->sign->rounds[0];
    CHECK(gz_fd_proposal(node(), &r, &q));
    p = *q;
    memcpy(other, SCOPE, 32);
    other[7] ^= 1;
    step_begin();
    CHECK(strcmp(gz_rec_check(node(), other, &r, &p, &N.list, &st), "exit-plan-refused-no-lobby") == 0);    /* kills planfirst-no-lobby */
    node()->slots[0].host = 0;                                /* and one this node is a member of */
    CHECK(strcmp(gz_rec_check(node(), SCOPE, &r, &p, &N.list, &st), "exit-plan-refused-no-lobby") == 0);
    node()->slots[0].host = 1;
    p.n_participants = r.def.n_participants = GZ_REC_MAX_MEMBERS + 2u;
    p.payout_scripts = (const uint8_t(*)[34])scripts;
    p.n_payout_scripts = GZ_REC_MAX_MEMBERS + 1u;
    CHECK(strcmp(gz_rec_check(node(), SCOPE, &r, &p, &N.list, &st), "exit-plan-refused-too-large") == 0);   /* kills planfirst-too-large */
    CHECK(st == GZ_OK && N.list.count == 0);
}

/* The proposal's own figures against the round's, each wrong alone, in a round that is whole in everything else. */
static void test_proposal_alone(void)
{
    for (int k = 0; k < 6; k++) {
        static gz_sign_round_t r;
        gz_tree_proposal_t p;
        const gz_tree_proposal_t *q = NULL;
        const char *why;
        gz_status_t st;
        world(14);
        r = node()->sign->rounds[0];
        CHECK(gz_fd_proposal(node(), &r, &q));
        p = *q;
        if (k == 1) {                                         /* the host alone: kills planfirst-proposal-alone */
            p.n_participants = r.def.n_participants = 1;
            p.n_payout_scripts = 0;
        }
        if (k == 2) r.def.n_participants++;                   /* kills planfirst-proposal-members */
        if (k == 3) p.payout_scripts = NULL;                  /* kills planfirst-proposal-no-scripts */
        if (k == 4) p.n_payout_scripts++;                     /* kills planfirst-proposal-scripts */
        if (k == 5) p.n_lstock_hashes = 1;                    /* not a solo tree's records: kills planfirst-proposal-records */
        step_begin();
        why = gz_rec_check(node(), SCOPE, &r, &p, &N.list, &st);
        CHECK(st == GZ_OK);
        if (k == 0) CHECK(why == NULL);                       /* the same call with nothing wrong has its plan */
        else CHECK(why != NULL && strcmp(why, "exit-plan-refused-proposal") == 0 && N.list.count == 0);
    }
}

/* The recovery not running, and no exit engine at all: refused by name. */
static void test_no_engine(void)
{
    WITH_REC = 0;
    world(3);
    complete(&A[0]);
    nothing_funded("exit-plan-refused-no-recovery", 0);       /* kills planfirst-engine-unasked */
    WITH_EXIT = 0;
    world(3);
    complete(&A[0]);
    nothing_funded("exit-plan-refused-no-engine", 0);
    WITH_REC = WITH_EXIT = 1;
}

/* Two lobbies hold the host's two places: a third is refused, and the two keep their plans. */
static void test_full_table(void)
{
    gz_rec_status_t st;
    uint8_t one[32];
    world(4);
    memcpy(one, SCOPE, 32);
    complete(&A[0]);
    FUNDED(&A[0], 1);
    make_lobby(5);
    put_lobby(1, GZ_LOBBY_SIGNING);
    CHECK(attempt(&A[1], 1, 0, 2));
    put_round(1, &A[1]);
    complete(&A[1]);
    FUNDED(&A[1], 2);
    make_lobby(6);
    put_lobby(2, GZ_LOBBY_SIGNING);
    CHECK(attempt(&A[2], 1, 0, 3));
    put_round(2, &A[2]);
    complete(&A[2]);
    CHECK(h_said(&N, M0, "exit-plan-refused-recovery-full"));
    CHECK(SENT == 2 && WAL.signs == 2 && records(GZ_FUND_REC_SIGNED) == 2 && records(GZ_REC_INPUTS) == 2);
    CHECK(lobby_state() == GZ_LOBBY_FAILED && told() == NM);
    CHECK(gz_node_rec_status(node(), one, 0, &st));
    CHECK_NO_NODE_ERROR(&N);
}

static void unsaved_state(void)          /* the lobby's own records, out of the journal */
{
    for (size_t b = 0; b < N.n_batches; b++)
        for (size_t k = 0; k < N.batches[b].n; k++)
            if (N.batches[b].recs[k].type >> 16 == GZ_AREA_LOBBY) N.batches[b].recs[k].type = LOBBY_KEPT;
}

/* The program ended after the first attempt's plan was saved and before its funding was signed; then the lobby's next
 * attempt, on another coin's transaction. The plan and the lobby's Funding are one batch (test_planned_then_funded), so
 * a lobby still in Signing beside an earlier plan is put here by hand: this node does not come to it by itself today. The chain view has answered for the tip of the start, or not. */
static void second(int asked)
{
    world(7);
    KILL_IN = 2;                                              /* after the plan's save, before anything else */
    if (setjmp(DEAD) == 0) { complete(&A[0]); CHECK(0); }
    KILL_IN = 0;
    CHECK(records(GZ_REC_INPUTS) == 1 && records(GZ_FUND_REC_SIGNED) == 0 && SENT == 0);
    KEPT = GZ_LOBBY_SIGNING;
    unsaved_state();
    back(&A[0]);
    memset(&node()->sign->rounds[0], 0, sizeof node()->sign->rounds[0]);
    CHECK(attempt(&A[1], 2, 1, 2));
    CHECK(memcmp(A[0].funding.txid, A[1].funding.txid, 32) != 0);
    WAL.signs = WAL.released = 0;
    put_round(1, &A[1]);
    if (asked) look(TIP0 + 1u, 2);
}

static int waiting(void)                 /* nothing signed, nobody told, the attempt alive, the first plan kept */
{
    return WAL.signs == 0 && SENT == 0 && WAL.released == 0 && records(GZ_FUND_REC_SIGNED) == 0 && lobby_state() == GZ_LOBBY_SIGNING &&
           told() == 0 && records(GZ_REC_INPUTS) == 1 && gz_node_error_status(node()) == GZ_OK;
}

static void test_second_attempt(void)
{
    second(1);
    complete(&A[1]);
    FUNDED(&A[1], 1);
    CHECK(records(GZ_REC_INPUTS) == 2 && watched(&A[1]) && !watched(&A[0]));
    back(&A[1]);
    look(TIP0 + 2u, 3);
    CHECK(planned(&A[1]));
    /* the first one's funding stands on chain after all: never replaced, and never funded beside it */
    second(0);
    new_tip(TIP0 + 1u, 2);
    answers(A[0].funding.txid, TIP0);
    synced(TIP0 + 1u, 2);
    complete(&A[1]);
    nothing_funded("exit-plan-refused-planned", 1);
}

/* The view is silent in the round. The attempt is asked again at the next answered tip, and at no other word. */
static void test_silent(void)
{
    second(1);
    new_tip(TIP0 + 2u, 3);                                    /* a block comes in the round, and no answer for it */
    complete(&A[1]);
    CHECK(waiting());                                         /* kills planfirst-wait-fails */
    CHECK(h_said(&N, M0, "exit-plan-waits"));
    tick();
    CHECK(waiting());
    answers(NULL, 0);
    CHECK(waiting());
    synced(TIP0 + 2u, 9);                                     /* the word for another block of that height */
    CHECK(waiting());
    synced(TIP0 + 1u, 2);                                     /* for the block before */
    CHECK(waiting());
    N.clock += (WAIT_S - 1u) * 1000u;
    tick();
    CHECK(waiting());                                         /* kills planfirst-wait-short */
    synced(TIP0 + 2u, 3);
    FUNDED(&A[1], 1);                                         /* in that very event: kills planfirst-never-again */
    CHECK(records(GZ_REC_INPUTS) == 2 && watched(&A[1]));
    CHECK_NO_NODE_ERROR(&N);

    second(1);                                                /* and not for ever */
    new_tip(TIP0 + 2u, 3);
    complete(&A[1]);
    CHECK(waiting());
    N.clock += WAIT_S * 1000u;
    tick();
    nothing_funded("exit-plan-refused-chain-silent", 1);      /* kills planfirst-wait-ever */
    answers(NULL, 0);
    synced(TIP0 + 2u, 3);
    nothing_funded("exit-plan-refused-chain-silent", 1);      /* the answer comes too late: nothing is funded by it */

    second(1);                                                /* the person ends the lobby while it waits */
    new_tip(TIP0 + 2u, 3);
    complete(&A[1]);
    node()->slots[0].lobby.h.state = GZ_LOBBY_CANCELLED;
    answers(NULL, 0);
    synced(TIP0 + 2u, 3);
    CHECK(WAL.signs == 0 && SENT == 0 && records(GZ_REC_INPUTS) == 1);      /* kills planfirst-wait-lobby */
    CHECK(WAL.released == 1);                                 /* its coins are free: kills planfirst-wait-keeps-coins */
    CHECK_NO_NODE_ERROR(&N);

    second(1);                                                /* its slot is another kind's now: over at once, not in an hour */
    new_tip(TIP0 + 2u, 3);
    complete(&A[1]);
    CHECK(waiting());
    node()->slots[0].kind = SLOT_KIND_LOBBY + 1;
    answers(NULL, 0);
    CHECK(WAL.released == 1 && WAL.signs == 0 && SENT == 0);  /* kills planfirst-wait-kind */
    node()->slots[0].kind = SLOT_KIND_LOBBY;
}

/* The program ends while the attempt waits. The start hands the lobby's saved start over again: it waits on. */
static gz_lobby_handoff_t HO;
static gz_status_t handoff_step(gz_node_t *c, int eng, gz_action_list_t *out)
{
    (void)eng;
    return c->slots[0].lobby.h.signing.begin(c->slots[0].lobby.h.signing.ctx, &HO, out);
}
static void resume(const att_t *t)
{
    static gz_lobby_participant_t ps[NM + 1];
    for (uint32_t k = 0; k <= NM; k++) {
        memcpy(ps[k].factory_key, PARTS[k].factory_key, 33);
        memcpy(ps[k].contribution_key, PARTS[k].contribution_key, 33);
        if (k) memcpy(ps[k].payout_script, SCRIPTS[k - 1], 34);
    }
    memset(&HO, 0, sizeof HO);
    HO.role = 1; HO.resume = 1; HO.scope = SCOPE; HO.check_id = t->check; HO.terms = &TERMS; HO.attempt = t->r.attempt;
    HO.participants = ps; HO.n_participants = NM + 1; HO.signers = NM + 1;
    HO.current_digest = SCOPE;
    M0 = h_mark(&N);
    step_begin();
    step_done(gz_c_own_bracket(node(), ENG_NODE, handoff_step, &N.list));
}

static void test_silent_restart(void)
{
    second(1);
    new_tip(TIP0 + 2u, 3);
    complete(&A[1]);
    CHECK(waiting());
    back(&A[1]);
    resume(&A[1]);
    CHECK(waiting() && !h_said(&N, M0, "sign-begin"));        /* no second round of it: kills planfirst-resume */
    look(TIP0 + 3u, 4);
    FUNDED(&A[1], 1);
    CHECK(records(GZ_REC_INPUTS) == 2);
    /* a restored host resumes no round (safety-rule.md H13): the attempt is not taken up, and nothing of it is funded */
    second(1);
    N.restored = 1;
    back(&A[1]);
    resume(&A[1]);
    look(TIP0 + 3u, 4);
    CHECK(!h_said(&N, M0, "exit-plan-waits") && !h_said(&N, M0, "exit-plan-refused-planned"));   /* kills planfirst-resume-restored */
    CHECK(SENT == 0 && WAL.signs == 0 && records(GZ_REC_INPUTS) == 1);
    N.restored = 0;
    /* the twin: one member had not acked, so this attempt never waited, and its start is the signing engine's again */
    second(1);
    gz_pset_del(&A[1].r.acked, 3);
    back(&A[1]);
    resume(&A[1]);
    look(TIP0 + 3u, 4);
    CHECK(SENT == 0 && WAL.signs == 0 && records(GZ_REC_INPUTS) == 1);      /* kills planfirst-resume-unacked */
}

/* A start takes up the attempt it was handed and no other: with an earlier attempt's acked round beside it, the one
 * funded is the one resumed; and a round that differs from it in one thing alone is not it. */
static void test_resume_identity(void)
{
    const uint8_t *s = SCOPE, *chk = A[1].check;
    gz_sign_round_t *r;
    uint8_t other[32];
    second(1);
    new_tip(TIP0 + 2u, 3);
    complete(&A[1]);
    back(&A[1]);
    put_round(0, &A[0]);
    put_round(1, &A[1]);
    resume(&A[1]);
    CHECK(waiting() && !h_said(&N, M0, "sign-begin"));
    look(TIP0 + 3u, 4);
    FUNDED(&A[1], 1);

    second(1);
    back(&A[1]);
    r = &node()->sign->rounds[0];
    memcpy(other, chk, 32);
    other[5] ^= 1;
    CHECK(!gz_rec_wait_resume(node(), s, other, 2));          /* kills planfirst-resume-check */
    CHECK(!gz_rec_wait_resume(node(), s, chk, 1));            /* kills planfirst-resume-attempt */
    memcpy(other, s, 32);
    other[5] ^= 1;
    CHECK(!gz_rec_wait_resume(node(), other, chk, 2));        /* kills planfirst-resume-scope */
    r->state = GZ_SIGN_ROUND_ABANDONED;
    CHECK(!gz_rec_wait_resume(node(), s, chk, 2));            /* kills planfirst-resume-state */
    *r = A[1].r;
    cut_form(r);
    CHECK(!gz_rec_wait_resume(node(), s, chk, 2));            /* kills planfirst-resume-form */
    *r = A[1].r;
    r->state = GZ_SIGN_ROUND_COMPLETE;
    CHECK(gz_rec_wait_resume(node(), s, chk, 2));
}

/* ---- a dead lobby's place (row 47) ---- */

/* Another lobby in Signing at slot `i`, its first attempt acked by all. */
static void lobby_at(int i, uint8_t tag, att_t *t, uint8_t no)
{
    make_lobby(tag);
    put_lobby(i, GZ_LOBBY_SIGNING);
    CHECK(attempt(t, 1, 0, no));
    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
        if (node()->fund->fac[k].used && !memcmp(node()->fund->fac[k].scope, SCOPE, 32)) node()->fund->fac[k].mode = MODE;
    put_round(i, t);
}

/* Two lobbies planned, and then dead: the wallet signs neither funding. Each leaves its plan in one of the two places. */
static void two_dead(void)
{
    world(20);
    WAL.locked = 1;
    complete(&A[0]);
    nothing_funded("fund-h1-refused", 1);
    WAL.released = 0;
    lobby_at(1, 21, &A[1], 2);
    complete(&A[1]);
    nothing_funded("fund-h1-refused", 2);
    WAL.locked = 0;
    WAL.released = 0;
    CHECK(watched(&A[0]) && watched(&A[1]));
}

static int takes(const att_t *t)         /* the newest plan names t's as the one whose place it took */
{
    gz_bytes_t v;
    uint8_t vout[4];
    gz_put_u32(vout, t->funding.vout);
    return gz_rec_find(last_of(GZ_REC_INPUTS), 34, &v) == 1 && v.len == 36 && !memcmp(v.data, t->funding.txid, 32) && !memcmp(v.data + 32, vout, 4);
}

static void refused_full(const att_t *t, size_t plans)
{
    const uint32_t signs = WAL.signs, sent = SENT;
    complete(t);
    CHECK(h_said(&N, M0, "exit-plan-refused-recovery-full"));
    CHECK(WAL.signs == signs && SENT == sent && records(GZ_REC_INPUTS) == plans && lobby_state() == GZ_LOBBY_FAILED);
}

static void fund_word(const gz_outpoint_t *op, int kind) /* the view's word on the watch of one funding */
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = kind;
    c.is_tx = 1;
    memcpy(c.txid, op->txid, 32);
    chain(c);
}

static void test_dead_places(void)
{
    uint8_t dead[32];
    gz_rec_status_t st;
    size_t m;
    /* a third lobby is funded, and a fourth; a fifth finds two funded ones */
    two_dead();
    look(TIP0 + 1u, 2);
    lobby_at(2, 22, &A[2], 3);
    complete(&A[2]);
    FUNDED(&A[2], 1);                                         /* kills planfirst-dead-place */
    CHECK(records(GZ_REC_INPUTS) == 3 && takes(&A[0]));
    CHECK(watched(&A[2]) && !watched(&A[0]) && watched(&A[1]));
    unsaved_state();
    KEPT = GZ_LOBBY_FUNDING;
    back(&A[2]);                                              /* a start finds the new plan and the other dead one: kills planfirst-load-dead-place */
    look(TIP0 + 2u, 3);
    CHECK(planned(&A[2]) && watched(&A[2]) && !watched(&A[0]) && watched(&A[1]));
    SENT = 0;
    lobby_at(3, 23, &A[3], 4);
    complete(&A[3]);
    CHECK(SENT == 1 && !memcmp(SENT_ID, A[3].funding.txid, 32) && planned(&A[3]) && takes(&A[1]));
    look(TIP0 + 3u, 4);
    lobby_at(4, 24, &A[4], 5);
    refused_full(&A[4], 4);                                   /* kills planfirst-dead-over-open */
    /* both given up at the deadline, signed: still not over */
    for (uint32_t i = 0; i < 3; i++) {
        look(TIP0 + 60u + i, (uint8_t)(10u + i));
        for (int k = 0; k < 6; k++) CHECK(h_timer(&N, gz_timer_pack(GZ_AREA_FUNDING, 0, GZ_FUND_TIMER_TICK)) == GZ_OK);
    }
    CHECK(node()->fund->fac[0].used + node()->fund->fac[1].used + node()->fund->fac[2].used >= 2);
    lobby_at(5, 25, &A[4], 6);
    refused_full(&A[4], 4);                                   /* kills planfirst-dead-over-signed */
    CHECK_NO_NODE_ERROR(&N);

    /* the full list of ends: the dead lobby's own is in it, or is not known any more */
    for (int known = 1; known >= 0; known--) {
        two_dead();
        look(TIP0 + 1u, 2);
        for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++)
            if (!known || k >= node()->fund->n_ended) memset(node()->fund->ended[k].scope, 0xee, 32);
        node()->fund->n_ended = GZ_FUND_MAX_ENDED;
        lobby_at(2, 22, &A[2], 3);
        if (known) { complete(&A[2]); FUNDED(&A[2], 1); }
        else refused_full(&A[2], 2);                          /* kills planfirst-dead-over-unshown */
    }
    /* an end whose funding went out */
    two_dead();
    look(TIP0 + 1u, 2);
    for (size_t k = 0; k < 2; k++) { CHECK(node()->fund->ended[k].sent == 0); node()->fund->ended[k].sent = 1; }
    lobby_at(2, 22, &A[2], 3);
    refused_full(&A[2], 2);                                   /* kills planfirst-dead-over-sent */

    /* the view: the one it has answered about is taken first; then none is, and the attempt waits for it, said once */
    two_dead();
    look(TIP0 + 1u, 2);
    fund_word(&A[0].funding, GZ_CHAIN_WATCH_FAILED);
    lobby_at(2, 22, &A[2], 3);
    complete(&A[2]);
    FUNDED(&A[2], 1);
    CHECK(takes(&A[1]));                                      /* kills planfirst-dead-answered-first */
    two_dead();
    memcpy(dead, SCOPE, 32);
    look(TIP0 + 1u, 2);
    lobby_at(2, 22, &A[2], 3);
    new_tip(TIP0 + 2u, 3);
    complete(&A[2]);
    CHECK(h_said(&N, M0, "exit-plan-waits") && SENT == 0 && lobby_state() == GZ_LOBBY_SIGNING && records(GZ_REC_INPUTS) == 2);
    m = h_mark(&N);
    answers(NULL, 0);
    tick();
    CHECK(!h_said(&N, m, "exit-plan-waits") && SENT == 0);    /* kills planfirst-dead-wait */
    synced(TIP0 + 2u, 3);
    FUNDED(&A[2], 1);
    CHECK(gz_node_rec_status(node(), dead, 0, &st) == !takes(&A[1]));

    /* two lobbies' last acks in one event, each to take a dead one's place: the second is asked again once the first has
     * given back the watches of the plan it replaced, so none of a dead plan's stays */
    two_dead();
    look(TIP0 + 1u, 2);
    lobby_at(2, 22, &A[2], 3);
    memcpy(dead, SCOPE, 32);
    lobby_at(3, 23, &A[3], 4);
    M0 = h_mark(&N);
    step_begin();
    outcome_of(dead, &A[2]);
    CHECK(gz_c_own_bracket(node(), ENG_SIGN, outcome_step, &N.list) == GZ_OK);
    outcome_of(SCOPE, &A[3]);
    CHECK(gz_c_own_bracket(node(), ENG_SIGN, outcome_step, &N.list) == GZ_OK);
    step_done(gz_rec_after(node(), &N.list));
    tick();
    CHECK(SENT == 2 && records(GZ_REC_INPUTS) == 4 && planned(&A[3]));
    CHECK(watched(&A[2]) && watched(&A[3]) && !watched(&A[0]) && !watched(&A[1]));   /* kills planfirst-one-gives-way */
    CHECK_NO_NODE_ERROR(&N);

    /* one of the two fundings is on chain after all: that plan is kept */
    two_dead();
    new_tip(TIP0 + 1u, 2);
    answers(A[0].funding.txid, TIP0);
    synced(TIP0 + 1u, 2);
    lobby_at(2, 22, &A[2], 3);
    complete(&A[2]);
    FUNDED(&A[2], 1);
    CHECK(takes(&A[1]) && watched(&A[0]));                    /* kills planfirst-dead-seen */

    /* after a restore nothing is given away */
    two_dead();
    N.restored = 1;
    unsaved_state();
    KEPT = GZ_LOBBY_FAILED;
    back(&A[1]);
    look(TIP0 + 1u, 2);
    lobby_at(2, 22, &A[2], 3);
    refused_full(&A[2], 2);
    N.restored = 0;
}

/* The fundings wait for the person, who never answers: not over before the deadline; then they are, unsigned for good. */
static void test_dead_unanswered(void)
{
    MODE = GZ_HOST_FUNDING_CONFIRM;
    world(26);
    complete(&A[0]);
    lobby_at(1, 27, &A[1], 2);
    complete(&A[1]);
    CHECK(records(GZ_REC_INPUTS) == 2 && WAL.signs == 0 && lobby_state() == GZ_LOBBY_FUNDING);
    look(TIP0 + 1u, 2);
    lobby_at(2, 28, &A[2], 3);
    refused_full(&A[2], 2);                                   /* kills planfirst-dead-open */
    look(TIP0 + 60u, 3);
    for (int k = 0; k < 6; k++) CHECK(h_timer(&N, gz_timer_pack(GZ_AREA_FUNDING, 0, GZ_FUND_TIMER_TICK)) == GZ_OK);
    MODE = GZ_HOST_FUNDING_AUTO;
    lobby_at(3, 29, &A[3], 4);
    complete(&A[3]);
    FUNDED(&A[3], 1);                                         /* kills planfirst-dead-over-unconfirmed */
    CHECK(records(GZ_REC_INPUTS) == 3);
    CHECK_NO_NODE_ERROR(&N);
}

/* A stop at every action of the list, and at every action of the start and the answers after it. */
static void test_kills(void)
{
    for (volatile int which = 0; which < 3; which++)
        for (volatile int k = 1, more = 1; more && k < 80; k++) {
            const att_t *volatile t = &A[which];
            const size_t plans = (size_t)which + 1u;          /* with this attempt's */
            if (which == 2) {                                 /* in a dead lobby's place */
                two_dead();
                look(TIP0 + 1u, 2);
                lobby_at(2, 22, &A[2], 3);
                unsaved_state();
                KEPT = GZ_LOBBY_SIGNING;
            } else if (which) second(1);
            else world(8);
            KILL_IN = k;
            if (setjmp(DEAD) == 0) {
                complete(t);
                more = 0;
            }
            KILL_IN = 0;
            if (!more) CHECK(k > 4);
            /* no signature on record, and nothing sent, without a plan that loads */
            if (records(GZ_FUND_REC_SIGNED) || SENT) CHECK(records(GZ_REC_INPUTS) == plans);
            back(t);
            if (records(GZ_FUND_REC_SIGNED) || SENT) CHECK(planned(t));
            if (!records(GZ_FUND_REC_SIGNED) && lobby_state() == GZ_LOBBY_SIGNING) {
                resume(t);                                    /* every member acked: the same attempt is funded, once */
                look(TIP0 + 5u, 6);
                CHECK(planned(t));
                CHECK(records(GZ_FUND_REC_SIGNED) == 1 && !memcmp(SENT_ID, t->funding.txid, 32));
            }
            CHECK_NO_NODE_ERROR(&N);
        }
}

/* After a restore the journal may be older than a sending: the old plan is never given away, by any name of a wait. A new
 * lobby is planned and funded as ever. */
static void test_restored(void)
{
    second(1);
    N.restored = 1;
    back(&A[1]);
    look(TIP0 + 3u, 4);
    WAL.signs = WAL.released = 0;
    complete(&A[1]);
    CHECK(h_said(&N, M0, "exit-plan-refused-planned"));
    CHECK(WAL.signs == 0 && SENT == 0 && records(GZ_FUND_REC_SIGNED) == 0 && records(GZ_REC_INPUTS) == 1);
    make_lobby(9);
    put_lobby(1, GZ_LOBBY_SIGNING);
    CHECK(attempt(&A[2], 1, 0, 3));
    put_round(1, &A[2]);
    complete(&A[2]);
    FUNDED(&A[2], 1);
    N.restored = 0;
}

/* The person's yes stands between the plan and the signature, and the chain is reorganised in between. */
static void test_reorg(void)
{
    MODE = GZ_HOST_FUNDING_CONFIRM;
    world(10);
    complete(&A[0]);
    CHECK(planned(&A[0]) && SENT == 0 && records(GZ_FUND_REC_SIGNED) == 0 && lobby_state() == GZ_LOBBY_FUNDING);
    look(TIP0 - 1u, 7);
    look(TIP0, 8);
    CHECK(planned(&A[0]) && SENT == 0);
    {
        h_arg_t a[1] = { { 12, SCOPE, 32 } };
        M0 = h_mark(&N);
        CHECK(h_cmd(&N, GZ_CMD_FUNDING_CONFIRM, a, 1) == GZ_OK);
    }
    FUNDED(&A[0], 1);
    CHECK(records(GZ_REC_INPUTS) == 1 && watched(&A[0]));
    MODE = GZ_HOST_FUNDING_AUTO;
    /* a block replaced at its height in the round: the answer for the one before counts for nothing */
    second(1);
    new_tip(TIP0 + 1u, 5);
    complete(&A[1]);
    CHECK(waiting());
    answers(NULL, 0);
    synced(TIP0 + 1u, 2);
    CHECK(waiting());
    synced(TIP0 + 1u, 5);
    FUNDED(&A[1], 1);
}

#endif

/* The trees no recovery is for go where they went: a design-2 tree of another form is refused as today, by the same name. */
static void test_other_forms(void)
{
    gz_status_t st = GZ_ERR_CORRUPT;
    const gz_tree_proposal_t *p = NULL;
    world(11);
    CHECK(gz_xs_solo_round(node(), &node()->sign->rounds[0], &p) == 1 && p != NULL);
    CHECK(gz_xs_solo_round(node(), NULL, NULL) == 0);
    {   /* the same round without its record 54: design 2, spare rule 0 */
        gz_sign_round_t *r = &node()->sign->rounds[0];
        cut_form(r);
        CHECK(gz_fd_proposal(node(), r, &p) && !p->has_leaf_form && p->has_distribution);
        CHECK(gz_xs_solo_round(node(), r, NULL) == 0);        /* kills planfirst-form-any-d2 */
        step_begin();
        CHECK(strcmp(gz_xs_check(node(), SCOPE, r, &N.list, &st), "exit-plan-refused-tree") == 0 && st == GZ_OK && N.list.count == 0);
        complete(&A[0]);
        nothing_funded("exit-plan-refused-tree", 0);
    }
}

#ifndef GZ_TEST_KINDS
/* What a release does with a solo tree's round, whole and rightly signed by all: nothing is funded, with its exit engine
 * and without one, and no record of a recovery is written, which a release would refuse to start over. */
static void test_release(void)
{
    CHECK(gz_node_rec_size() == 0);
    world(12);
    complete(&A[0]);
    nothing_funded("exit-plan-refused-no-recovery", 0);       /* kills planfirst-released */
    WITH_EXIT = 0;
    world(12);
    complete(&A[0]);
    nothing_funded("exit-plan-refused-no-engine", 0);
    WITH_EXIT = 1;
}
#endif

#ifdef PLAN_AND_WALK
/* ---- both questions on one round (SOLO-SWITCHES.md rows 13, 14 and 37; D-landc-1) ----
 *
 * A solo factory pays nobody back by itself, so each side is asked once whether its own way out is saved, and each where
 * a no still costs nothing: the host before its funding is signed (its recovery's plan, exit.md 6.8), the member before it
 * is credited (its end-date walk, safety-rule.md 3a). The host's comes first by the round itself: without its plan there is
 * no funding, so nothing is ever Live, and the member's gate does not come as far as the walk. */
static h_t W;                            /* member 1's whole node, over its own journal */
static void *W_SIGN, *W_EXIT;

static size_t w_records(uint32_t type) { return h_records_of(&W, type); }

/* The member's node with the lobby it readied in, and the round as it holds it once complete: the signatures of its own
 * path. Nothing of its exit engine is saved yet. */
static gz_sign_round_t *member_of(const att_t *t)
{
    slot_t *s;
    gz_sign_round_t *r;
    if (W.batches) h_free(&W);
    h_init(&W, 0, 0);
    W.cfg.secp = test_ctx();
    W.cfg.tree_crypto = &CR;
    W.cfg.sign_mem_size = gz_node_sign_size();
    W.cfg.sign_mem = W_SIGN ? W_SIGN : (W_SIGN = malloc(gz_node_sign_size()));
    W.cfg.exit_mem_size = gz_node_exit_size();
    W.cfg.exit_mem = W_EXIT ? W_EXIT : (W_EXIT = malloc(gz_node_exit_size()));
    if (!W_SIGN || !W_EXIT) abort();
    W.cfg.tip = TIP0;
    h_new_node(&W);
    CHECK(h_start(&W) == GZ_OK);
    s = &W.n->slots[0];
    s->state = SLOT_OPEN; s->kind = SLOT_KIND_LOBBY; s->host = 0; s->node = W.n;
    memcpy(s->scope, SCOPE, 32);
    s->key_epoch = 1; s->key_index = 2;
    s->lobby.m.terms = TERMS;
    s->lobby.m.have_terms = 1;
    s->lobby.m.payout_records = 1;
    s->lobby.m.seat_key_saved = 1;
    memcpy(s->lobby.m.scope, SCOPE, 32);
    memcpy(s->lobby.m.payout_script, SCRIPTS[0], 34);
    memcpy(s->lobby.m.factory_key, PARTS[1].factory_key, 33);
    memcpy(s->lobby.m.ckey, PARTS[1].contribution_key, 33);
    r = &W.n->sign->rounds[0];
    *r = t->r;
    r->me = 1;
    r->state = GZ_SIGN_ROUND_COMPLETE;
    for (uint16_t i = 0; i < r->def.n_items; i++) {
        r->have_final[i] = 0;
        for (uint8_t k = 1; k < r->def.items[i].n_signers; k++) if (r->def.items[i].signers[k] == 1) r->have_final[i] = 1;
    }
    return r;
}
/* Its ack, by the node's own hooks: the payouts, then the end-date walk's plan, both saved. */
static void member_acks(const gz_sign_round_t *r)
{
    gz_record_t recs[4];
    gz_action_t a;
    memset(recs, 0, sizeof recs);
    gz_action_list_reset(&W.list);
    CHECK(W.n->sign->cfg.held(W.n->sign->cfg.hook_ctx, r, recs, 4) == 1);
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = recs;
    a.u.save.n_records = 1;
    CHECK(gz_action_list_add(&W.list, &a) == GZ_OK && gz_xs_plan_at_ack(W.n, SCOPE, &W.list) == GZ_OK);
    h_execute(&W, &W.list);
}

static int host_says(const att_t *t, int live, gz_zb_t zb, gz_zb_why_t why)      /* 1 sat for member 1, asked of the host */
{
    gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
    gz_zb_reason_t w = {GZ_ZBW_OK, 99, 99};
    gz_zb_t got = gz_c_zb_credit_host(node(), SCOPE, &t->funding, 1, live, 0, 1, &p, &w);
    if (got != zb || w.why != why) printf("  the host says %d, why %d\n", (int)got, (int)w.why);
    return got == zb && w.why == why;
}
static int member_says(const att_t *t, gz_zb_t zb, gz_zb_why_t why)              /* the same, asked of the member */
{
    gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
    gz_zb_reason_t w = {GZ_ZBW_OK, 99, 99};
    gz_zb_t got = gz_c_zb_credit_why(W.n, SCOPE, &t->funding, 0, 1, &p, &w);
    if (got != zb || w.why != why) printf("  the member says %d, why %d\n", (int)got, (int)w.why);
    return got == zb && w.why == why;
}

static void test_plan_and_walk(void)
{
    gz_sign_round_t *r;
    size_t saved;
    int plan, sig;
    /* the host has no way to get its money back: its question ends the round, whatever the member holds. Nothing is funded,
     * so nothing goes Live, and the member with its whole walk is credited nothing */
    WITH_REC = 0;
    world(41);
    r = member_of(&A[0]);
    member_acks(r);
    CHECK(gz_xs_solo_walk_held(W.n, SCOPE, &A[0].funding));
    complete(&A[0]);
    nothing_funded("exit-plan-refused-no-recovery", 0);       /* kills planfirst-engine-unasked */
    CHECK(member_says(&A[0], GZ_ZB_REFUSED, GZ_ZBW_NOT_LIVE));
    CHECK(host_says(&A[0], 0, GZ_ZB_REFUSED, GZ_ZBW_NOT_HELD));   /* its lobby is over */
    WITH_REC = 1;

    /* the host's question, once: at the check, ahead of the funding's signature in one list */
    world(42);
    r = member_of(&A[0]);
    CHECK(host_says(&A[0], 0, GZ_ZB_REFUSED, GZ_ZBW_NOT_LIVE));
    CHECK(host_says(&A[0], 1, GZ_ZB_OK, GZ_ZBW_OK));          /* the gate does not ask it a second time: kills both-plan-at-gate */
    CHECK(records(GZ_REC_INPUTS) == 0 && !gz_rec_planned(node(), SCOPE, &A[0].funding));
    complete(&A[0]);
    FUNDED(&A[0], 1);                                         /* kills planfirst-never-asked */
    plan = saves_in_list(GZ_REC_INPUTS); sig = saves_in_list(GZ_FUND_REC_SIGNED);
    CHECK(plan >= 0 && sig > plan);
    CHECK(!gz_xs_solo_walk_held(W.n, SCOPE, &A[0].funding));  /* and the host's plan is not the member's walk */

    /* the member's question, the last of its gate: Live is asked before it */
    CHECK(member_says(&A[0], GZ_ZB_REFUSED, GZ_ZBW_NOT_LIVE));   /* kills both-walk-before-live */
    r->state = GZ_SIGN_ROUND_LIVE;
    CHECK(member_says(&A[0], GZ_ZB_REFUSED, GZ_ZBW_NO_WALK)); /* planned and funded by its host: kills zb-solo-walk-unasked */
    CHECK(host_says(&A[0], 1, GZ_ZB_OK, GZ_ZBW_OK));          /* the host is not asked for it: kills payon-host-walk */
    r->state = GZ_SIGN_ROUND_COMPLETE;
    member_acks(r);
    CHECK(w_records(GZ_XE_REC_PAYOUTS_HELD) == 1 && w_records(GZ_REC_INPUTS) == 0);
    CHECK(member_says(&A[0], GZ_ZB_REFUSED, GZ_ZBW_NOT_LIVE));
    r->state = GZ_SIGN_ROUND_LIVE;
    CHECK(member_says(&A[0], GZ_ZB_OK, GZ_ZBW_OK));
    CHECK(host_says(&A[0], 1, GZ_ZB_OK, GZ_ZBW_OK));

    /* each once: no answer of either gate saves a thing or asks for a plan, and a start brings the host's back as it was */
    CHECK(records(GZ_REC_INPUTS) == 1);
    saved = W.n_batches;
    for (int i = 0; i < 3; i++) CHECK(member_says(&A[0], GZ_ZB_OK, GZ_ZBW_OK) && host_says(&A[0], 1, GZ_ZB_OK, GZ_ZBW_OK));
    CHECK(W.n_batches == saved && records(GZ_REC_INPUTS) == 1);
    back(&A[0]);
    CHECK(planned(&A[0]) && records(GZ_REC_INPUTS) == 1);
    CHECK(host_says(&A[0], 1, GZ_ZB_OK, GZ_ZBW_OK));
    CHECK_NO_NODE_ERROR(&N);
    CHECK_NO_NODE_ERROR(&W);
    h_free(&W);
    free(W_SIGN); free(W_EXIT);
}
#endif

#ifdef PLAN_AND_WALK
int plan_and_walk_main(int argc, char **argv);   /* test_node_lobby.c, mode plan-and-walk */
int plan_and_walk_main(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    (void)argv;
    gz_tree_secp_crypto(test_ctx(), &CR);
#ifdef PLAN_AND_WALK
    if (argc < 2) {                      /* with any argument this build runs the others instead, over its own library */
        test_plan_and_walk();
        h_free(&N);
        free(MEM_SIGN); free(MEM_EXIT); free(MEM_REC); free(MEM_CLOSE);
        return check_done();
    }
#else
    (void)argc;
#endif
#ifdef GZ_TEST_KINDS
    test_planned_then_funded();
    test_hostile_rounds();
    test_dates();
    test_second_line();
    test_proposal_alone();
    test_no_engine();
    test_full_table();
    test_second_attempt();
    test_silent();
    test_silent_restart();
    test_resume_identity();
    test_dead_places();
    test_dead_unanswered();
    test_kills();
    test_restored();
    test_reorg();
#else
    test_release();
#endif
    test_other_forms();
    h_free(&N);
    free(MEM_SIGN); free(MEM_EXIT); free(MEM_REC); free(MEM_CLOSE);
    return check_done();
}

/* The host's design-2 recovery run by the composite node (core/node/recslot.c; docs/design-2026-12/HOST-RECOVERY.md
 * section 5, part 2), over the model world of the engine's own test (tests/exit/hostrec_world.h: T1-4's solo tree, every
 * commitment either side may publish, a pretend chain, a ledger that never asks the program).
 *   (no argument)        the rules one by one, then 40 random worlds of each kind
 *   worlds N             the rules, then N of each kind (valgrind)
 *   hostile [N]          HH-40: the random worlds alone, N of each kind (default 60)
 * WHAT IS REAL HERE: the node, its journal (every batch it saved, read again by every new start), its timers, its
 * watches, its clock, its connections. WHAT STANDS IN: the chain view (this file, which may be late, silent or lying),
 * and the host's channels (four solo channels, two to a tree transaction, do not fit the node's channel table yet:
 * D-hostrec2-3); the node's own channel part is tested in hostrec_chan.h (node_lobby).
 * A KILL is a jump out of the node in the middle of carrying out its list: what was not yet done never happens.
 * Each mutant of tests/node/mutants.d/recslot.txt is named beside the assertion that kills it. */
#include <setjmp.h>
#include "../exit/hostrec_world.h"
#include "node_test.h"
#include "gazpacho/node_rec.h"
#include "gazpacho/test_engine.h"
#include "internal.h"
#include "gazpacho/view.h"
#include "rec_lobby.h"

#define FORCE_BY (E0 - 28u)              /* exit.md 4.4a at depth 2 */

/* ---- the machine: true time, the clock's error, the program ---- */

static h_t N;
static gz_tree_crypto_t CR;
static void *REC, *EXITM;
static size_t REC_LEN;
static uint64_t TRUE_S;                  /* true time, seconds */
static int64_t SKEW;                     /* what this machine's clock adds to it */
static uint32_t BT[E0 + 1000u - (E0 - 8000u)];   /* each block's header time */
#define BTIME(h) BT[(h) - (E0 - 8000u)]
static uint64_t TIMER_AT;                /* the recovery's timer, true seconds; 0 none */
static jmp_buf DEAD;
static int KILL_IN;                      /* the program is killed at its KILL_IN-th action from now; 0: not */
static uint32_t KILLS;
static uint32_t LOSE;                    /* percent of broadcasts that reach nobody */
static const uint8_t *ALSO;              /* a second factory over the same tree (test_wide), or NULL */
static size_t MOST_USED;                 /* the most bytes one call of the node left in its list */
static int PORT_SAYS_YES;                /* the channel port vouches for a restored journal: the node must not */

static uint32_t BK[NM];                  /* the backup's commitment numbers */

static struct { int used, is_tx, fresh, told; uint8_t txid[32]; uint32_t vout, gen, depth; } W[64];
static struct {
    uint32_t notes[NM], from[NM], by[NM], why[NM], sends, saves, saves_also, losses[NM], voids[NM], coins[NM], coins_sweep, unswept, alerts[NM];
    int lost[NM];
    char alert[NM][40], place[NM][24];
} S;

static void clock_now(void)
{
    uint64_t ms = (uint64_t)((int64_t)TRUE_S + SKEW) * 1000u;
    if (ms < N.clock) h_clock_back(&N, N.clock - ms);
    else N.clock = ms;
}

/* ---- the channels: the stand-in the node reads and stops ---- */

static int port_read(void *ctx, const uint8_t scope[32], uint32_t m, const uint8_t script[34], gz_xhr_chan_t *out, uint8_t *tx,
                     size_t cap)
{
    const gz_tree_node_t *d = &TREE.node[TREE.leaf_state[m]];
    (void)ctx;
    if (memcmp(scope, SCOPE, 32) != 0 && !(ALSO && memcmp(scope, ALSO, 32) == 0)) return 0;
    CHECK(m < NM);
    CHECK(memcmp(script, d->out_script[TREE.chan_vout[m]], 34) == 0);
    read_chan(m);
    *out = H.ch[m];
    if (PORT_SAYS_YES) out->may_publish = 1;
    out->now = 0;                        /* the node's own judgement */
    if (out->len > cap) abort();
    memcpy(tx, out->tx, out->len);
    out->tx = tx;
    return 1;
}

static void port_stop(void *ctx, const uint8_t scope[32], uint32_t m)
{
    static gz_xhr_t disk;
    (void)ctx; (void)scope;
    CHECK_EQ(gz_xhr_restore(&disk, &PLAN, H.rec, H.rec_len), GZ_XHR_OK);
    H.stops++;
    H.stopped[m] = 1;
}

/* ---- what the node does ---- */

static void on_sent(const uint8_t *tx, size_t len, const uint8_t *child, size_t child_len)
{
    static gz_xhr_act_t a;
    uint8_t bare[4096];
    size_t bl;
    int wit;
    uint32_t e;
    memset(&a, 0, sizeof a);
    a.tx = tx;
    a.len = len;
    CHECK(gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) && wit);
    gz_tx_txid(bare, bl, a.txid);
    CHECK(child_len == 0 || child_len == GZ_XE_CHILD_LEN);
    if (child_len) memcpy(a.child, child, GZ_XE_CHILD_LEN);
    a.child_len = (uint8_t)child_len;
    for (e = 0; e < NENT; e++) if (memcmp(ENT[e].txid, a.txid, 32) == 0) a.fee = ENT[e].fee + (child_len ? 240u : 0u);
    e = check_send(&a);                  /* known, saved first, the true latest, stopped, never after a restore */
    S.sends++;
    if (!pct(LOSE)) (void)offer(e);
}

static int member_in(const char *t)
{
    const char *p = strstr(t, " member=");
    return p ? atoi(p + 8) : -1;
}

static void on_line(const char *t)
{
    int m = member_in(t);
    const char *p;
    if (strncmp(t, "rec-alert ", 10) == 0 && m >= 0 && (p = strstr(t, " why="))) { S.alerts[m]++; snprintf(S.alert[m], sizeof S.alert[m], "%s", p + 5); }
    if (strncmp(t, "rec-coins ", 10) == 0 && m >= 0 && (p = strstr(t, " at="))) {
        S.coins[m]++;
        sscanf(p + 4, "%23s", S.place[m]);
        if (strstr(t, " sweep=not_built_yet")) S.coins_sweep++;
    }
}

static int REAL;                         /* the node's own funding engine funds (test_attempts_real) */
static struct { uint32_t n; uint8_t txid[32]; } SENT;      /* what it handed to a broadcast: how often, and the last one's id */
static void real_sent(const uint8_t *tx, size_t len)
{
    uint8_t bare[4096];
    size_t bl;
    int wit;
    CHECK(gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) && wit);
    gz_tx_txid(bare, bl, SENT.txid);
    SENT.n++;
}

static void on_act(void *h, const gz_action_t *a)
{
    char text[160];
    (void)h;
    if (KILL_IN && --KILL_IN == 0) { KILLS++; longjmp(DEAD, 1); }
    switch (a->kind) {
    case GZ_ACTION_SAVE:
        for (size_t i = 0; i < a->u.save.n_records; i++) {
            const gz_record_t *r = &a->u.save.records[i];
            gz_bytes_t v;
            if (r->type == GZ_REC_STATE && ALSO) {         /* the second factory's: not the one the world's host shadows */
                static gz_xhr_t other;
                if (gz_xhr_restore(&other, &PLAN, r->bytes.data, r->bytes.len) != GZ_XHR_OK) { S.saves_also++; continue; }
            }
            if (r->type == GZ_REC_STATE) {
                CHECK(r->bytes.len <= sizeof H.rec);
                memcpy(H.rec, r->bytes.data, r->bytes.len);
                H.rec_len = r->bytes.len;
                S.saves++;
            }
            if (r->type == GZ_REC_LOSS) {
                uint8_t scope[32];
                uint32_t m, at;
                uint64_t cap, bal, spare;
                CHECK(gz_xf_end_loss_decode(r->bytes.data, r->bytes.len, scope, &m, &cap, &bal, &spare, &at) && m < NM);
                CHECK_EQ(cap, CAP); CHECK_EQ(spare, 0);
                CHECK_EQ(bal, BAL[H.v[m]][H.jk[m]]);
                S.losses[m]++; S.lost[m] = 1;
            }
            if (r->type == GZ_REC_LOSS_VOID) {
                CHECK(gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 4 && gz_get_u32(v.data) < NM);
                S.voids[gz_get_u32(v.data)]++; S.lost[gz_get_u32(v.data)] = 0;
            }
        }
        break;
    case GZ_ACTION_WATCH_TX:
    case GZ_ACTION_WATCH_OUTPOINT: {
        int tx = a->kind == GZ_ACTION_WATCH_TX, at = -1;
        const uint8_t *id = tx ? a->u.watch_tx.txid : a->u.watch_outpoint.outpoint.txid;
        uint32_t vout = tx ? 0 : a->u.watch_outpoint.outpoint.vout;
        for (int i = 0; i < 64; i++)
            if (W[i].used && W[i].is_tx == tx && W[i].vout == vout && memcmp(W[i].txid, id, 32) == 0) at = i;
        for (int i = 0; at < 0 && i < 64; i++) if (!W[i].used) at = i;
        if (at < 0) abort();
        W[at].used = W[at].fresh = 1;
        W[at].is_tx = tx;
        W[at].vout = vout;
        memcpy(W[at].txid, id, 32);
        W[at].gen = tx ? a->u.watch_tx.gen : a->u.watch_outpoint.gen;
        W[at].depth = tx ? a->u.watch_tx.depth : a->u.watch_outpoint.depth;
        break;
    }
    case GZ_ACTION_UNWATCH:
        for (int i = 0; i < 64; i++)
            if (W[i].used && W[i].is_tx == a->u.unwatch.is_tx && memcmp(W[i].txid, a->u.unwatch.what.txid, 32) == 0 &&
                (W[i].is_tx || W[i].vout == a->u.unwatch.what.vout))
                memset(&W[i], 0, sizeof W[i]);
        break;
    case GZ_ACTION_SET_TIMER:
        if (a->u.set_timer.timer_id == gz_timer_pack(GZ_AREA_EXIT, 0, GZ_REC_TIMER)) TIMER_AT = TRUE_S + a->u.set_timer.delay_ms / 1000u;
        break;
    case GZ_ACTION_BROADCAST:
        if (REAL) { real_sent(a->u.broadcast.tx.data, a->u.broadcast.tx.len); break; }
        on_sent(a->u.broadcast.tx.data, a->u.broadcast.tx.len, NULL, 0); break;
    case GZ_ACTION_BROADCAST_PACKAGE:
        on_sent(a->u.broadcast_package.txs.data, a->u.broadcast_package.parent_len,
                a->u.broadcast_package.txs.data + a->u.broadcast_package.parent_len,
                a->u.broadcast_package.txs.len - a->u.broadcast_package.parent_len);
        break;
    case GZ_ACTION_SEND: {
        uint32_t m = 0, f, b;
        uint8_t w;
        CHECK_EQ(a->u.send.kind, GZ_XF_NOTICE_KIND);
        CHECK(memcmp(a->u.send.scope, SCOPE, 32) == 0 || (ALSO && memcmp(a->u.send.scope, ALSO, 32) == 0));
        while (m < NM && memcmp(MEM[m], a->u.send.link.remote.key, 33) != 0) m++;
        CHECK(m < NM);
        CHECK(gz_xf_notice_msg_decode(a->u.send.records.data, a->u.send.records.len, &f, &b, &w));
        if (m < NM) { S.notes[m]++; S.from[m] = f; S.by[m] = b; S.why[m] = w; }
        break;
    }
    case GZ_ACTION_NOTIFY:
        if (a->u.notify.code == GZ_NOTIFY_LOG) { h_text(a->u.notify.bytes, 0, text, sizeof text); on_line(text); }
        if (a->u.notify.code == GZ_NOTIFY_VIEW(GZ_VIEW_ATTENTION)) {   /* the item on the host's screen */
            gz_bytes_t v, sat;
            CHECK(gz_rec_find(a->u.notify.bytes, GZ_VIEW_REC_ID, &v) == 1 && v.len == 23 && memcmp(v.data, "att_hr_", 7) == 0);
            S.unswept = 0;
            if (gz_rec_find(a->u.notify.bytes, GZ_VIEW_REC_GONE, &v) == 1) break;
            CHECK(gz_rec_find(a->u.notify.bytes, GZ_VAT_CODE, &v) == 1 && v.len == 1 && v.data[0] == GZ_ATT_HOST_RECOVERY_UNSWEPT);
            CHECK(gz_rec_find(a->u.notify.bytes, GZ_VAT_AMOUNT, &sat) == 1 && sat.len == 8);
            S.unswept = (uint32_t)gz_get_u64(sat.data);
        }
        break;
    default: break;
    }
}

/* A later attempt of the lobby spends another funding, so the world's test signatures do not fit its tree: taken as they are. */
static int ANY_SIG;
static int any_verify(void *c, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)c; (void)tx; (void)len; (void)amount; (void)script;
    return 1;
}

/* A start of the program over whatever its journal holds. */
static gz_status_t boot(void)
{
    gz_rec_channels_t port = { NULL, port_read, port_stop };
    memset(W, 0, sizeof W);
    TIMER_AT = 0;
    clock_now();
    h_new_node(&N);
    N.on_action = on_act;
    gz_c_test_exit_verify(N.n, ANY_SIG ? any_verify : fake_verify);
    gz_node_rec_channels(N.n, &port);
    N.n_log = 0;
    return h_start(&N);
}

/* Run one step of the program; a kill in it is a new start (itself perhaps killed). */
static void give(const gz_event_t *ev)
{
    if (setjmp(DEAD)) {
        KILL_IN = pct(30) ? 1 + (int)rnd(4) : 0;
        CHECK_EQ(boot(), GZ_OK);
        KILL_IN = 0;
        return;
    }
    N.n_log = 0;
    CHECK_EQ(h_event(&N, ev), GZ_OK);
    if (N.list.used > MOST_USED) MOST_USED = N.list.used;
}

static void restart(void) { KILL_IN = 0; CHECK_EQ(boot(), GZ_OK); }

/* ---- the chain view ---- */

typedef struct { uint32_t late; int synced, lies; } src_t;
static const src_t HONEST = { 0, 1, 0 };

static int32_t op_of(const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t i = 0; i < NOP; i++) {
        const gz_tree_node_t *n = &TREE.node[i];
        if (i < NN ? memcmp(n->spent_txid, txid, 32) == 0 && n->spent_vout == vout
                   : memcmp(TREE.node[TREE.leaf_state[i - NN]].txid, txid, 32) == 0 && TREE.chan_vout[i - NN] == vout)
            return (int32_t)i;
    }
    return -1;
}

/* The count a view tells for something confirmed at `height`: cut at the watch's depth (chain_watch.h). */
static uint32_t count_of(int i, uint32_t tip, uint32_t height)
{
    uint32_t n = tip - height + 1u;
    return n > W[i].depth ? W[i].depth : n;
}

static const uint8_t *SEEN;              /* with ANY_SIG: the one funding on chain, or NULL (none is) */

/* What the view says of watch i at height `tip`. */
static void answer(int i, uint32_t tip, src_t s)
{
    gz_event_t ev;
    uint8_t key[32];
    uint32_t vout = W[i].vout, gen = W[i].gen;
    int tx = W[i].is_tx, fresh = W[i].fresh, inc = (int)N.incarnation;
    memcpy(key, W[i].txid, 32);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    W[i].fresh = 0;
    if (ANY_SIG && !(tx && SEEN && memcmp(key, SEEN, 32) == 0)) {
        ;                                /* a later attempt's own tree and funding: nothing of it is on chain */
    } else if (tx) {
        ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
        memcpy(ev.u.chain.txid, key, 32);
        ev.u.chain.height = E0 - 5000u;
        ev.u.chain.confirmations = count_of(i, tip, E0 - 5000u);
        give(&ev);
    } else {
        int32_t op = op_of(key, vout), e;
        CHECK(op >= 0);                  /* nothing else is watched */
        if (op < 0) return;
        e = CH.conf[op] >= 0 && CH.at[op] <= tip ? CH.conf[op] : -1;
        ev.u.chain.outpoint.vout = vout;
        memcpy(ev.u.chain.outpoint.txid, key, 32);
        if (s.lies && pct(50)) e = pct(50) ? -1 : (int32_t)rnd(NENT);
        if (e >= 0) {
            ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
            memcpy(ev.u.chain.txid, ENT[e].txid, 32);
            ev.u.chain.height = CH.at[op] && CH.at[op] <= tip ? CH.at[op] : tip;
            ev.u.chain.confirmations = count_of(i, tip, ev.u.chain.height);
            W[i].told = 1;
            give(&ev);
        } else if (W[i].told) {
            ev.u.chain.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
            W[i].told = 0;
            give(&ev);
        }
    }
    if (!fresh || inc != (int)N.incarnation) return;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
    ev.u.chain.is_tx = tx;
    ev.u.chain.gen = gen;
    if (tx) memcpy(ev.u.chain.txid, key, 32);
    else { memcpy(ev.u.chain.outpoint.txid, key, 32); ev.u.chain.outpoint.vout = vout; }
    give(&ev);
}

/* A pass of the chain view: the tip, every watch, the tip's end. `say`: the height it names (0: the one it knows). */
static void look(src_t s, uint32_t say)
{
    gz_event_t ev;
    uint32_t tip = CH.tip - s.late;
    uint64_t inc;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = say ? say : tip;
    ev.u.chain.block_time = say ? (uint32_t)TRUE_S : BTIME(tip);
    clock_now();
    give(&ev);
    for (int pass = 0; pass < 6; pass++) {   /* a watch set by an answer is answered too; a new start asks again */
        inc = N.incarnation;
        for (int i = 0; i < 64; i++)
            if (W[i].used && (pass == 0 || W[i].fresh)) answer(i, tip, s);
        if (inc == N.incarnation && pass > 1) break;
        if (inc != N.incarnation) { ev.u.chain.kind = GZ_CHAIN_NEW_TIP; give(&ev); }
    }
    if (!s.synced) return;
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    give(&ev);
    for (int i = 0; i < 64; i++) if (W[i].used && W[i].fresh) answer(i, tip, s);
}

/* `sec` seconds go by: the timers that fall due fire. */
static void wait_s(uint32_t sec, int on)
{
    uint64_t end = TRUE_S + sec;
    while (on && TIMER_AT && TIMER_AT <= end) {
        gz_event_t ev;
        if (TIMER_AT > TRUE_S) TRUE_S = TIMER_AT;
        TIMER_AT = 0;
        clock_now();
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_TIMER_FIRED;
        ev.u.timer.timer_id = gz_timer_pack(GZ_AREA_EXIT, 0, GZ_REC_TIMER);
        give(&ev);
    }
    TRUE_S = end;
    clock_now();
}

/* A block, ten minutes after the last. */
static void block(uint32_t p, uint32_t most, int on)
{
    wait_s(600, on);
    mine(p, most);
    BTIME(CH.tip) = (uint32_t)TRUE_S;
}

static void chain_at(uint32_t tip)
{
    chain_new(tip);
    TRUE_S = 1800000000u;
    SKEW = 0;
    for (uint32_t h = E0 - 8000u; h <= tip; h++) BTIME(h) = (uint32_t)(TRUE_S - 600u * (tip - h));
}

/* n blocks, a fair miner, an honest view, the program running. */
static void fair(uint32_t n) { while (n--) { block(100, 1, 1); look(HONEST, 0); wait_s(5, 1); } }
/* n blocks with the program off. */
static void off(uint32_t n) { TIMER_AT = 0; while (n--) block(100, 1, 0); }

/* ---- the program and its plan ---- */

static gz_tree_build_in_t IN;
static uint8_t LV[GZ_TREE_MAX_DEPTH];
static gz_rec_def_t DEF;

static gz_terms_outer_t TERMS;           /* the frozen terms of the factory's lobby (make_def) */

/* The build inputs of the world's tree, read off the tree (hostrec_world.h, build_tree). */
static void make_def(uint32_t wd)
{
    static gz_tree_params_t prm;
    gz_terms_outer_t t;
    t1_terms(&t);
    t.tree_feerate = 100;
    if (gz_tree_params_solo(&t, NM, &prm) != GZ_TREE_P_OK) abort();
    TERMS = t;
    memset(&IN, 0, sizeof IN);
    memcpy(LV, prm.levels, prm.n_levels);
    IN.profile = GZ_TREE_PROFILE_D2;
    IN.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    IN.capacity = prm.capacity;
    IN.levels = LV; IN.n_levels = prm.n_levels; IN.fixed_levels = prm.D; IN.n_members = NM;
    IN.host_key = HOSTK; IN.member_keys = (const uint8_t(*)[33])MEM;
    IN.end_height = E0; IN.tree_feerate = 100; IN.lstock_csv = 144;
    memcpy(IN.funding_txid, TREE.node[0].spent_txid, 32);
    IN.funding_vout = TREE.node[0].spent_vout;
    IN.funding_amount = TREE.node[0].spent_amount;
    memset(&DEF, 0, sizeof DEF);
    DEF.scope = SCOPE; DEF.in = &IN;
    DEF.sigs = (const uint8_t(*)[64])SIGS; DEF.n_nodes = NN;
    DEF.scripts = (const uint8_t(*)[34])SCR;
    DEF.payout_rate = 100;
    DEF.end_height = E0; DEF.wind_down = wd;
    DEF.k = KK;
}

/* ---- the host's wallet under the real funding engine: one coin, its change, any number of plans ---- */

static struct { uint8_t tx[4][200]; size_t len[4]; uint32_t n, made, signs; } WAL;
static int wal_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must, uint8_t *tx,
                    size_t cap, size_t *len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    uint8_t *p = tx;
    (void)ctx; (void)feerate;
    if (cap < 200 || max_prev < 1) return 0;
    memset(tx, 0, 200);
    p[0] = 2; p[4] = 1; p += 5;                                    /* version 2; one input */
    if (must) { memcpy(p, must->txid, 32); p[32] = (uint8_t)must->vout; }
    else memset(p, 0x31, 32);
    p += 36; *p++ = 0; memset(p, 0xff, 4); p[0] = 0xfe; p += 4;
    *p++ = 2;                                                      /* the factory's output and the change */
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(amount >> (8 * i));
    p[8] = 34; memcpy(p + 9, script, 34); p += 43;
    p[0] = 0x10; p[1] = (uint8_t)++WAL.made;                       /* another change each time, so another transaction */
    p[2] = 1;
    p[8] = 34; p[9] = 0x51; p[10] = 0x20; memset(p + 11, 0xcc, 32); p += 43 + 4;
    *len = (size_t)(p - tx);
    memset(&prev[0], 0, sizeof prev[0]);
    prev[0].amount = amount + 0x10000u + 256u * WAL.made + 0x10u + 200u;
    prev[0].script_len = 34; prev[0].script[0] = 0x51; prev[0].script[1] = 0x20; memset(prev[0].script + 2, 0xaa, 32);
    *n_prev = 1;
    memcpy(WAL.tx[WAL.n % 4], tx, *len);
    WAL.len[WAL.n++ % 4] = *len;
    return 1;
}
static int wal_sign(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *len)
{
    (void)ctx;
    for (uint32_t i = 0; i < 4; i++) {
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
static void wal_release(void *ctx, const uint8_t *tx, size_t len) { (void)ctx; (void)tx; (void)len; }
static int wal_back(void *ctx, const uint8_t txid[32], uint32_t index, uint64_t fee, uint8_t *out, size_t cap, size_t *len)
{ (void)ctx; (void)txid; (void)index; (void)fee; (void)out; (void)cap; (void)len; return 0; }
static int wal_can(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have, size_t *n)
{ (void)ctx; (void)amount; (void)feerate; *have = UINT64_C(1) << 40; *n = 1; return 1; }

static void real_config(void)
{
    static gz_wallet_port_t w;
    static void *mem;
    if (!mem && !(mem = calloc(1, gz_node_sign_size()))) abort();
    w.plan = wal_plan; w.sign_plan = wal_sign; w.adopt = wal_adopt; w.release = wal_release; w.spend_back = wal_back; w.can_plan = wal_can;
    N.cfg.sign_mem = mem;
    N.cfg.sign_mem_size = gz_node_sign_size();
    N.cfg.wallet = &w;
}

/* A host's node with an empty journal. */
static void machine(void)
{
    if (N.batches) h_free(&N);
    KILL_IN = 0; LOSE = 0; PORT_SAYS_YES = 0; ALSO = NULL;
    h_init(&N, 1, 0);
    REC_LEN = gz_node_rec_size();
    if (!REC && !(REC = malloc(REC_LEN))) abort();
    if (!EXITM && !(EXITM = malloc(gz_node_exit_size()))) abort();
    N.cfg.secp = test_ctx();
    N.cfg.tree_crypto = &CR;
    N.cfg.exit_mem = EXITM;
    N.cfg.exit_mem_size = gz_node_exit_size();
    N.cfg.rec_mem = REC;
    N.cfg.rec_mem_size = REC_LEN;
    if (REAL) real_config();
    memset(&S, 0, sizeof S);
    CHECK_EQ(boot(), GZ_OK);
}

/* The answer to the plan before funding, the host's lobby of its scope open under `terms` (NULL: no such lobby). */
static const char *arm_under(const gz_terms_outer_t *terms)
{
    static char ans[80];
    gz_node_rec_arm(N.n, &DEF);
    N.n_log = 0;
    rec_lobby(N.n, DEF.scope, terms);
    CHECK_EQ(h_cmd(&N, GZ_TE_CMD_REC_ARM, NULL, 0), GZ_OK);
    rec_lobby(N.n, DEF.scope, NULL);
    snprintf(ans, sizeof ans, "none");
    for (size_t i = 0; i < N.n_log; i++)
        if (N.log[i].a.kind == GZ_ACTION_NOTIFY && strncmp(N.log[i].text, "result ", 7) == 0) snprintf(ans, sizeof ans, "%s", N.log[i].text + 7);
    return ans;
}

static const char *arm(void) { return arm_under(&TERMS); }

static size_t records(uint32_t type) { return h_records_of(&N, type); }

/* A funded factory with wind-down `wd` at the true height `tip`, its host running and at the tip. */
static void world_new(uint32_t tip, uint32_t wd)
{
    chain_at(tip);
    host_new(wd);                        /* PLAN and H: the test's own, never the node's */
    make_def(wd);
    machine();
    look(HONEST, 0);
    CHECK(strncmp(arm(), "200", 3) == 0);
    look(HONEST, 0);
}

static void connect_member(uint32_t m, int up)
{
    gz_link_t l;
    memset(&l, 0, sizeof l);
    h_key('H', 0, l.local.key);
    memcpy(l.remote.key, MEM[m], 33);
    N.n_log = 0;
    CHECK_EQ(h_peer(&N, &l, up, 0), GZ_OK);
}

static gz_rec_status_t status(uint32_t m)
{
    static gz_rec_status_t s;
    CHECK(gz_node_rec_status(N.n, SCOPE, m, &s));
    return s;
}

/* ---- the rules, one by one ---- */

/* Member m's own latest commitment on the chain, at the tip. */
static void put_member(uint32_t m)
{
    for (uint32_t e = 0; e < NENT; e++)
        if (ENT[e].op == NN + m && ENT[e].kind == K_MEMBC && ENT[e].v == H.v[m] && ENT[e].k == H.k[m]) {
            CH.conf[NN + m] = (int32_t)e;
            CH.at[NN + m] = CH.tip;
        }
}

static gz_status_t start_with(uint32_t type, const uint8_t *bytes, size_t len);

/* The funding engine's table, put into the node by hand while a plan is handed over: the one entry of the lobby is the
 * funding planned now, unsigned, and no other of the lobby ever ended. */
static gz_fund_t FU;
static void funding_planned(void)
{
    memset(&FU, 0, sizeof FU);
    FU.fac[2].used = 1;
    memcpy(FU.fac[2].scope, SCOPE, 32);
    memcpy(FU.fac[2].funding.txid, IN.funding_txid, 32);
    FU.fac[2].funding.vout = IN.funding_vout;
}
static void funding_ended(size_t i, const uint8_t scope[32], int state)
{
    memcpy(FU.ended[i].scope, scope, 32);
    FU.ended[i].state = (uint8_t)state;
    if (FU.n_ended <= i) FU.n_ended = i + 1u;
}
static const char *arm_funded(void)
{
    gz_fund_t *was = N.n->fund;
    const int on = N.n->fund_on;
    const char *a;
    N.n->fund = &FU;
    N.n->fund_on = 1;
    a = arm();
    N.n->fund = was;
    N.n->fund_on = on;
    return a;
}
#define HELD_BACK() do { CHECK(strcmp(arm_funded(), "409 already_planned") == 0); CHECK_EQ(records(GZ_REC_INPUTS), n0); } while (0)

/* The funding transactions watched: the held plans'. */
static uint32_t fundings_watched(uint8_t txid[32])
{
    uint32_t n = 0;
    for (int i = 0; i < 64; i++) if (W[i].used && W[i].is_tx) { n++; memcpy(txid, W[i].txid, 32); }
    return n;
}

/* The outputs watched: how many, and how many of them are outputs of transaction `txid`. */
static uint32_t outputs_watched(const uint8_t txid[32], uint32_t *of)
{
    uint32_t n = 0;
    *of = 0;
    for (int i = 0; i < 64; i++)
        if (W[i].used && !W[i].is_tx) { n++; *of += memcmp(W[i].txid, txid, 32) == 0; }
    return n;
}

/* An attempt planned, and then given up before its funding was signed; the lobby's next one, whose funding is the world's. */
static void first_attempt(void)
{
    chain_at(E0 - 2000u);
    host_new(FORCE_BY);
    make_def(FORCE_BY);
    ANY_SIG = 1;
    machine();
    IN.funding_txid[5] ^= 1;
    CHECK(strcmp(arm(), "200 ") == 0);
    IN.funding_txid[5] ^= 1;
    funding_planned();
    CHECK(strcmp(arm_funded(), "409 already_planned") == 0);   /* nobody has asked the chain for the first one's funding yet */
    look(HONEST, 0);                                           /* asked, and not there */
}

/* SOLO-SWITCHES.md row 15: a planned attempt that died before its funding was signed gives its place to the lobby's next;
 * the twin: one whose funding may have been sent never does, however that is known, or not known. */
static void test_next_attempt(void)
{
    static const uint8_t other[32] = { 7 };
    static const int LEFT[] = { GZ_FUND_ST_AWAITING, GZ_FUND_ST_BROADCAST, GZ_FUND_ST_LIVE, GZ_FUND_ST_ABANDONED,
                                GZ_FUND_ST_DEAD, GZ_FUND_ST_LIVE_LATE };
    uint8_t id[32], first[32];
    const uint8_t *second = NULL;
    size_t n0, second_len = 0;
    uint32_t outs, of;
    gz_event_t ev;
    first_attempt();
    n0 = records(GZ_REC_INPUTS);
    CHECK_EQ(n0, 1);
    CHECK(fundings_watched(first) == 1 && memcmp(first, IN.funding_txid, 32) != 0);
    /* no funding engine to say so */
    CHECK(strcmp(arm(), "409 already_planned") == 0);
    /* the lobby's funding signed, waiting for a person, sent, or ended any way but Failed */
    for (size_t i = 0; i < sizeof LEFT / sizeof *LEFT; i++) {
        funding_planned();
        FU.fac[2].state = LEFT[i];
        HELD_BACK();                                       /* Kills unsent-state. */
        funding_planned();
        funding_ended(3, SCOPE, LEFT[i]);
        HELD_BACK();                                       /* Kills unsent-ended. */
    }
    funding_planned();
    FU.fac[2].signed_len = 200;
    HELD_BACK();                                           /* Kills unsent-signed. */
    /* a second entry of the lobby, sent */
    funding_planned();
    FU.fac[9] = FU.fac[2];
    FU.fac[9].state = GZ_FUND_ST_BROADCAST;
    HELD_BACK();
    /* the funding planned now is not this plan's: that one would be signed with no plan */
    funding_planned();
    FU.fac[2].funding.txid[9] ^= 1;
    HELD_BACK();                                           /* Kills unsent-any-txid. */
    funding_planned();
    FU.fac[2].funding.vout ^= 1u;
    HELD_BACK();                                           /* Kills unsent-any-vout. */
    /* no entry of the lobby, or another lobby's only */
    funding_planned();
    FU.fac[2].used = 0;
    HELD_BACK();                                           /* Kills unsent-unshown. */
    funding_planned();
    memcpy(FU.fac[2].scope, other, 32);
    HELD_BACK();
    /* the list of ends is full: one may have been dropped from it */
    funding_planned();
    for (size_t i = 0; i < GZ_FUND_MAX_ENDED; i++) funding_ended(i, other, GZ_FUND_ST_FAILED);
    HELD_BACK();                                           /* Kills unsent-list-full. */
    funding_planned();
    /* the journal came back from a backup: a sending after it is not in it */
    N.n->restored = 1;
    HELD_BACK();                                           /* Kills rec-replace-restored, rec-own-restored-flag. */
    N.n->restored = 0;
    /* a real restore, and then a start that no longer says so: the key epoch alone knows it from there on, for ever */
    N.restored = 1;
    restart();
    N.restored = 0;
    look(HONEST, 0);
    HELD_BACK();
    for (int i = 0; i < 2; i++) {
        restart();
        look(HONEST, 0);
        CHECK(!N.n->restored);
        HELD_BACK();                                       /* Kills rec-own-epoch. */
    }
    first_attempt();
    funding_planned();
    /* the first attempt's funding on chain, whatever the engine says */
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, first, 32);
    ev.u.chain.height = CH.tip;
    ev.u.chain.confirmations = 1;
    give(&ev);
    HELD_BACK();                                           /* Kills rec-replace-seen. */
    ev.u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
    ev.u.chain.confirmations = 0;
    give(&ev);
    /* a view that does not know yet: the watch looks again; a new tip nobody has answered for */
    ev.u.chain.kind = GZ_CHAIN_WATCH_PENDING;
    ev.u.chain.is_tx = 1;
    for (int i = 0; i < 64; i++) if (W[i].used && W[i].is_tx) ev.u.chain.gen = W[i].gen;
    give(&ev);
    HELD_BACK();                                           /* Kills rec-replace-unanswered. */
    ev.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
    give(&ev);
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.block_time = BTIME(CH.tip);
    give(&ev);
    HELD_BACK();                                           /* Kills rec-replace-unsynced. */
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    give(&ev);
    /* another block at the same height: the word for the one it took the place of is none for it */
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.block_hash[0] = 0xb2;
    give(&ev);
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    ev.u.chain.block_hash[0] = 0;
    give(&ev);
    HELD_BACK();                                           /* Kills rec-synced-by-height. */
    ev.u.chain.block_hash[0] = 0xb2;
    give(&ev);
    ev.u.chain.block_hash[0] = 0;
    /* a tree transaction of the first plan on chain, its funding not told */
    {
        gz_event_t sp;
        memset(&sp, 0, sizeof sp);
        sp.kind = GZ_EVENT_CHAIN;
        sp.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        memcpy(sp.u.chain.outpoint.txid, first, 32);
        sp.u.chain.outpoint.vout = IN.funding_vout;
        memset(sp.u.chain.txid, 0x5e, 32);
        sp.u.chain.height = CH.tip;
        sp.u.chain.confirmations = 1;
        give(&sp);
        HELD_BACK();                                       /* Kills rec-own-seen-node. */
        sp.u.chain.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
        give(&sp);
    }
    ev.u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
    /* the new plan is refused: the first one stands, in memory too */
    DEF.n_nodes = NN - 1u;
    CHECK(strcmp(arm_funded(), "409 signatures") == 0);
    DEF.n_nodes = NN;
    CHECK_EQ(records(GZ_REC_INPUTS), n0);
    CHECK_EQ(status(3).force_by, FORCE_BY);                /* Kills rec-replace-lost. */
    CHECK(fundings_watched(id) == 1 && memcmp(id, first, 32) == 0);
    /* never signed, and the lobby's earlier ends all Failed; another lobby's sent funding is nothing to it */
    funding_ended(0, SCOPE, GZ_FUND_ST_FAILED);
    funding_ended(1, other, GZ_FUND_ST_DEAD);
    outs = outputs_watched(first, &of);
    CHECK(outs >= 1 && of == 1);                           /* the first transaction's input: its funding's output */
    CHECK(strcmp(arm_funded(), "200 ") == 0);
    CHECK_EQ(records(GZ_REC_INPUTS), n0 + 1u);
    CHECK(fundings_watched(id) == 1 && memcmp(id, IN.funding_txid, 32) == 0);    /* Kills rec-replace-watched. */
    CHECK(outputs_watched(first, &of) == outs && of == 0);                       /* Kills rec-own-unwatch-tx-only. */
    (void)outputs_watched(IN.funding_txid, &of);
    CHECK_EQ(of, 1);
    CHECK_EQ(status(3).force_by, FORCE_BY);
    /* that one is sent now: its plan stays, for good */
    FU.fac[2].state = GZ_FUND_ST_BROADCAST;
    n0++;
    IN.funding_txid[5] ^= 1;
    HELD_BACK();
    IN.funding_txid[5] ^= 1;
    /* a start holds the second plan alone; the record that says so is good only after the plan it names */
    restart();
    CHECK(fundings_watched(id) == 1 && memcmp(id, IN.funding_txid, 32) == 0);
    for (size_t i = 0; i < N.n_batches; i++)
        for (size_t k = 0; k < N.batches[i].n; k++)
            if (N.batches[i].recs[k].type == GZ_REC_INPUTS) {
                second = N.batches[i].recs[k].bytes.data;
                second_len = N.batches[i].recs[k].bytes.len;
            }
    CHECK(second != NULL);
    if (second) CHECK_EQ(start_with(GZ_REC_INPUTS, second, second_len), GZ_ERR_CORRUPT);   /* Kills rec-load-replaces-any. */
    if (second) {
        uint8_t *copy = malloc(second_len);
        if (!copy) abort();
        memcpy(copy, second, second_len);
        machine();
        DEF.scope = other;                                 /* a journal with another lobby's plan only */
        CHECK(strcmp(arm(), "200 ") == 0);
        DEF.scope = SCOPE;
        CHECK_EQ(start_with(GZ_REC_INPUTS, copy, second_len), GZ_ERR_CORRUPT);             /* Kills rec-load-replaces-none. */
        free(copy);
    }
    ANY_SIG = 0;
    /* a recovery begun (the member was told of the forced close), its funding gone from the chain again */
    world_new(FORCE_BY - 1000u, FORCE_BY);
    fair(2);
    CHECK(status(0).noticed_at != 0 && status(0).started_at == 0);
    memcpy(ev.u.chain.txid, IN.funding_txid, 32);          /* ev: unconfirmed, as above */
    give(&ev);
    IN.funding_txid[5] ^= 1;
    funding_planned();
    n0 = records(GZ_REC_INPUTS);
    HELD_BACK();                                           /* Kills rec-replace-begun. */
    IN.funding_txid[5] ^= 1;
    /* a loss on record and nothing else: its funding and the tip answered, the other watches not yet */
    {
        static gz_xhr_t x;
        uint8_t rec[GZ_XHR_RECORD_MAX];
        size_t len;
        gz_batch_id_t last;
        first_attempt();
        CHECK_EQ(gz_xhr_init(&x, &PLAN), GZ_XHR_OK);
        x.m[1].loss_at = CH.tip;
        len = gz_xhr_encode(&x, rec, sizeof rec);
        last = N.batches[N.n_batches - 1u].id;
        h_add_batch(&N, last.incarnation, last.sequence + 1u, GZ_REC_STATE, rec, len);
        restart();
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = CH.tip;
        ev.u.chain.block_time = BTIME(CH.tip);
        give(&ev);
        for (int i = 0; i < 64; i++) if (W[i].used && W[i].is_tx) answer(i, CH.tip, HONEST);
        ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
        give(&ev);
        CHECK(status(1).loss_at != 0 && status(1).noticed_at == 0);
        funding_planned();
        n0 = records(GZ_REC_INPUTS);
        HELD_BACK();                                       /* Kills rec-own-loss. */
        look(HONEST, 0);                                   /* nor once every watch has: it stays on record with no funding to judge by */
        CHECK(status(1).loss_at != 0);
        HELD_BACK();
        ANY_SIG = 0;
    }
}

/* Killed at each action of the step that replaces: the next start holds one plan, the first until the second is saved. */
static void test_next_attempt_killed(void)
{
    uint8_t id[32];
    volatile int k, whole = 0;
    for (k = 1; !whole && k < 100; k++) {                      /* until one that is not killed does every action */
        first_attempt();
        KILL_IN = k;
        if (setjmp(DEAD)) {
            N.n->fund = NULL;
            N.n->fund_on = 0;
            KILL_IN = 0;
            CHECK_EQ(boot(), GZ_OK);
        } else {
            CHECK(strcmp(arm_funded(), "200 ") == 0);
            whole = KILL_IN != 0;                                /* the count was not used up */
            KILL_IN = 0;
            restart();
        }
        CHECK(fundings_watched(id) == 1);
        CHECK((records(GZ_REC_INPUTS) == 2) == (memcmp(id, IN.funding_txid, 32) == 0));
        CHECK_EQ(status(3).force_by, FORCE_BY);
    }
    CHECK(whole && k > 4);
    ANY_SIG = 0;
}

/* ---- the same over the node's own funding engine: what it plans, signs, saves and sends, nothing by hand ---- */

/* A step of the node's own, as its lobby and signing engine take them (signslot.c, lobbyslot.c): the actions done, one
 * after the other, and their saves confirmed. */
static void step_begin(void) { gz_action_list_reset(&N.list); N.n->base = 0; }
static void step_done(gz_status_t st) { CHECK_EQ(st, GZ_OK); h_execute(&N, &N.list); h_confirm_all(&N); }

/* The lobby's next attempt planned: 1, and the world's tree is then on its funding. `released`: a partial signature of the
 * attempt before went out, so this one spends the same coin (H11). */
static int real_plan(uint16_t attempt, int released)
{
    gz_fund_plan_in_t in;
    gz_fund_plan_out_t res;
    memset(&in, 0, sizeof in);
    memcpy(in.scope, SCOPE, 32);
    in.attempt = attempt;
    in.amount = IN.funding_amount;
    in.script[0] = 0x51; in.script[1] = 0x20; memset(in.script + 2, 0x77, 32);
    in.released = released;
    step_begin();
    gz_status_t st = gz_fd_plan(N.n, &in, &N.list, &res);
    if (res.ok) { memcpy(IN.funding_txid, res.funding.txid, 32); IN.funding_vout = res.funding.vout; }
    step_done(st);
    return res.ok;
}

/* The round's outcome Complete, every member's ack in but `missing` (-1: all): H1's answer. It appends nothing. */
static int real_h1(int missing)
{
    uint8_t acked[NM], ok[1] = { 1 };
    const gz_fund_factory_t *x = NULL;
    gz_fund_h1_in_t in;
    memset(acked, 1, sizeof acked);
    if (missing >= 0) acked[missing] = 0;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) if (N.n->fund->fac[i].used) x = &N.n->fund->fac[i];
    memset(&in, 0, sizeof in);
    memcpy(in.scope, SCOPE, 32);
    in.n_members = NM; in.acked = acked;
    in.n_nodes = 1; in.signed_ok = ok;
    in.proposed_tx = x ? x->tx : NULL;
    in.proposed_len = x ? x->tx_len : 0;
    return gz_fund_host_h1(N.n->fund, &in);
}
static void real_apply(void) { step_begin(); step_done(gz_fd_apply(N.n, SCOPE, &N.list)); }
static void real_drop(void) { step_begin(); step_done(gz_fd_host_drop(N.n, SCOPE, &N.list)); }

static void real_new(void)
{
    chain_at(E0 - 2000u);
    host_new(FORCE_BY);
    make_def(FORCE_BY);
    ANY_SIG = REAL = 1;
    SEEN = NULL;
    memset(&WAL, 0, sizeof WAL);
    memset(&SENT, 0, sizeof SENT);
    machine();
    CHECK(N.n->fund_on == 1);
    look(HONEST, 0);
}
static void real_over(void)
{
    ANY_SIG = REAL = 0;
    SEEN = NULL;
    machine();                                             /* no funding engine again */
}

/* Whether the host's one plan is that of the funding `txid`: the newest one in the journal names it, and the recovery
 * running watches it and its output. */
static int planned_for(const uint8_t txid[32])
{
    int tx = 0, spend = 0, saved = 0;
    CHECK(status(0).force_by != 0);
    for (size_t i = 0; i < N.n_batches; i++)
        for (size_t k = 0; k < N.batches[i].n; k++) {
            gz_bytes_t v;
            if (N.batches[i].recs[k].type != GZ_REC_INPUTS) continue;
            CHECK(gz_rec_find(N.batches[i].recs[k].bytes, 10, &v) == 1 && v.len == 36);
            saved = memcmp(v.data, txid, 32) == 0;
        }
    for (int i = 0; i < 64; i++) {
        if (!W[i].used || memcmp(W[i].txid, txid, 32) != 0) continue;
        if (W[i].is_tx) tx = 1;
        else spend = 1;
    }
    return saved && tx && spend;
}

/* The funding of the attempt planned now, signed, saved, sent and buried: the host has its plan, for good. */
static void real_funded(void)
{
    static uint8_t mine[32];
    const uint32_t sent = SENT.n;
    const size_t inputs = records(GZ_REC_INPUTS);
    memcpy(mine, IN.funding_txid, 32);
    CHECK(planned_for(mine));
    CHECK_EQ(real_h1(-1), GZ_H1_OK);
    CHECK_EQ(SENT.n, sent);
    real_apply();
    CHECK(SENT.n == sent + 1u && memcmp(SENT.txid, mine, 32) == 0);
    CHECK_EQ(records(GZ_FUND_REC_SIGNED), 1);
    look(HONEST, 0);
    /* the twin of every case: a funding that WAS sent. No end by the lobby, no next plan, no other tree's plan; not
     * before the chain shows it, not after a start. Kills rec-fund-drop-sent, rec-fund-plan-sent. */
    for (int again = 0; again < 2; again++) {
        real_drop();
        CHECK(!real_plan(9, 0) && !real_plan(9, 1));
        CHECK(memcmp(IN.funding_txid, mine, 32) == 0);
        look(HONEST, 0);
        IN.funding_txid[3] ^= 1;
        CHECK(strcmp(arm(), "409 already_planned") == 0);
        IN.funding_txid[3] ^= 1;
        CHECK(strcmp(arm(), "409 already_planned") == 0);
        CHECK_EQ(records(GZ_REC_INPUTS), inputs);
        CHECK(planned_for(mine));
        restart();
        look(HONEST, 0);
    }
    SEEN = mine;                                           /* seen late, and buried */
    fair(6);
    CHECK(planned_for(mine));
    CHECK(strcmp(arm(), "409 already_planned") == 0);
    CHECK_EQ(records(GZ_REC_INPUTS), inputs);
    SEEN = NULL;                                           /* and gone again with a reorganisation */
    restart();
    look(HONEST, 0);
    CHECK(planned_for(mine) && strcmp(arm(), "409 already_planned") == 0);
}

/* How the first attempt dies before its funding is sent. */
enum { DIES_H1, DIES_DROPPED, DIES_SIGNED, DIES_RELEASED, DIES_UNRELEASED, DIES_N };

static void real_first(int how, uint8_t first[32])
{
    real_new();
    CHECK(real_plan(1, 0));
    memcpy(first, IN.funding_txid, 32);
    CHECK(strcmp(arm(), "200 ") == 0);                     /* the plan before the funding's signature */
    CHECK(planned_for(first));
    look(HONEST, 0);
    if (how == DIES_H1) { CHECK(real_h1(1) != GZ_H1_OK); real_apply(); }   /* a member never acked */
    if (how == DIES_DROPPED) real_drop();                                 /* the exit plan refused before H1 */
    if (how == DIES_SIGNED) {                                             /* and after it: signed, in memory alone */
        CHECK_EQ(real_h1(-1), GZ_H1_OK);
        CHECK_EQ(WAL.signs, 1);
        real_drop();
    }
    CHECK_EQ(SENT.n, 0);
    CHECK_EQ(records(GZ_FUND_REC_SIGNED), 0);              /* never saved as signed, never handed to a broadcast */
}

static void test_attempts_real(void)
{
    uint8_t first[32], held[32];
    for (int how = 0; how < DIES_N; how++) {
        real_first(how, first);
        if (how < DIES_RELEASED) CHECK(strcmp(arm(), "409 already_planned") == 0);     /* ended, and no next one planned yet */
        else CHECK(real_h1(1) != GZ_H1_OK);                                            /* the attempt ended before its outcome */
        CHECK(real_plan(2, how == DIES_RELEASED));
        CHECK((memcmp(IN.funding_txid, first, 32) == 0) == (how == DIES_UNRELEASED));   /* nothing went out: the same coin and bytes */
        CHECK(fundings_watched(held) >= 1 && planned_for(first));      /* the first one's plan until the second is saved */
        CHECK(strcmp(arm(), "200 ") == 0);
        CHECK(planned_for(IN.funding_txid));
        CHECK(how == DIES_UNRELEASED || !planned_for(first));
        real_funded();
    }
    /* killed at each action of the second attempt, from its funding's plan to its sending, the two saves among them: at no
     * start is there a signed funding without its plan, and the attempt can always be planned and funded again */
    for (volatile int how = 0; how < DIES_N; how++)
        for (volatile int k = 1, more = 1; more; k++) {
            real_first(how, first);
            if (how >= DIES_RELEASED) CHECK(real_h1(1) != GZ_H1_OK);
            KILL_IN = k;
            if (setjmp(DEAD)) {
                KILL_IN = 0;
                CHECK_EQ(boot(), GZ_OK);
            } else {
                CHECK(real_plan(2, how == DIES_RELEASED));
                CHECK(strcmp(arm(), "200 ") == 0);
                CHECK_EQ(real_h1(-1), GZ_H1_OK);
                real_apply();
                more = 0;                                  /* the steps ended before the k-th action */
                KILL_IN = 0;
            }
            look(HONEST, 0);
            if (records(GZ_FUND_REC_SIGNED)) {
                CHECK(planned_for(IN.funding_txid));
                CHECK(!real_plan(3, 0) && strcmp(arm(), "409 already_planned") == 0);
            } else {
                CHECK_EQ(SENT.n, 0);
                CHECK(real_plan(3, how == DIES_RELEASED));
                CHECK(strcmp(arm(), "200 ") == 0);
                real_funded();
            }
            CHECK(k < 60);
            if (k >= 60) break;
        }
    real_over();
}

static void test_before_funding(void)
{
    chain_at(E0 - 2000u);
    host_new(FORCE_BY);
    make_def(FORCE_BY);
    machine();
    look(HONEST, 0);
    N.n_log = 0;
    CHECK_EQ(h_cmd(&N, GZ_TE_CMD_REC_ARM, NULL, 0), GZ_OK);
    CHECK(h_said(&N, 0, "409 not_armed"));
    for (uint32_t i = 0; i < NN; i++) {                    /* one signature that does not verify: not to be funded */
        SIGS[i][7] ^= 1;
        CHECK(strcmp(arm(), "409 signature") == 0);
        SIGS[i][7] ^= 1;
    }
    gz_c_test_exit_verify(N.n, NULL);                      /* the node's own check: these are no BIP 340 signatures */
    CHECK(strcmp(arm(), "409 signature") == 0);            /* Kills rec-sig. */
    gz_c_test_exit_verify(N.n, fake_verify);
    DEF.n_nodes = NN - 1u;
    CHECK(strcmp(arm(), "409 signatures") == 0);           /* Kills rec-count. */
    DEF.n_nodes = NN;
    DEF.wind_down = FORCE_BY + 1u;
    CHECK(strcmp(arm(), "409 dates") == 0);
    DEF.wind_down = FORCE_BY;
    IN.capacity++;
    CHECK(strcmp(arm(), "409 tree") == 0);
    IN.capacity--;
    /* the lobby's frozen terms say another fee rate or another channel size than the tree was built
     * and signed by: the tree agrees with itself, and not with them. And no lobby of the scope to compare with. */
    {
        gz_terms_outer_t other = TERMS;
        other.tree_feerate *= 20u;
        CHECK(strcmp(arm_under(&other), "409 terms") == 0);     /* Kills rec-terms-unasked. */
        other = TERMS;
        other.channel_sat += 1000u;
        CHECK(strcmp(arm_under(&other), "409 terms") == 0);
        IN.fixed_levels++;                                      /* four members split in one way: no tree of other levels */
        CHECK(strcmp(arm(), "409 tree") == 0);
        IN.fixed_levels--;
        CHECK(strcmp(arm_under(NULL), "409 lobby") == 0);       /* Kills rec-terms-no-lobby. */
    }
    CHECK_EQ(records(GZ_REC_INPUTS) + records(GZ_REC_STATE), 0);   /* a refusal leaves nothing */
    CHECK(strcmp(arm(), "200 ") == 0);
    {   /* a start with that lobby still held compares again; without it (every other start here) the plan stands */
        gz_terms_outer_t other = TERMS;
        other.tree_feerate *= 20u;
        gz_action_list_reset(&N.list);
        rec_lobby(N.n, SCOPE, &other);
        CHECK_EQ(gz_rec_start(N.n, &N.list), GZ_ERR_CORRUPT);   /* Kills rec-terms-at-start. */
        rec_lobby(N.n, SCOPE, &TERMS);
        gz_action_list_reset(&N.list);
        CHECK_EQ(gz_rec_start(N.n, &N.list), GZ_OK);
        rec_lobby(N.n, SCOPE, NULL);
        gz_action_list_reset(&N.list);
        restart();
    }
    CHECK_EQ(records(GZ_REC_INPUTS), 1);                   /* Kills rec-inputs-unsaved. */
    CHECK(strcmp(arm(), "409 already_planned") == 0);      /* Kills rec-planned-twice. */
    /* A later attempt of the same lobby (docs/notes/d2-open.md 6.4: the same scope, another funding outpoint) is
     * not planned in place of the first when nothing shows that the first's funding was never signed (this node runs no
     * funding engine; test_next_attempt has one): refused, so not to be funded (exit.md 6.8), nothing saved, and the
     * plan stays the first attempt's (D-449-8, D-switch2-6). */
    IN.funding_txid[5] ^= 1;
    CHECK(strcmp(arm(), "409 already_planned") == 0);
    IN.funding_txid[5] ^= 1;
    CHECK_EQ(records(GZ_REC_INPUTS), 1);
    restart();
    CHECK_EQ(status(3).force_by, FORCE_BY);
    /* a second factory has a place, a third does not */
    {
        static const uint8_t two[32] = { 2 }, three[32] = { 3 };
        DEF.scope = two;
        CHECK(strcmp(arm(), "200 ") == 0);
        DEF.scope = three;
        CHECK(strcmp(arm(), "409 recovery_full") == 0);
        DEF.scope = SCOPE;
        restart();
        CHECK(gz_node_rec_status(N.n, two, 0, &(gz_rec_status_t){ 0 }));
    }
}

static void test_life(void)
{
    ledger_t l;
    uint32_t due = FORCE_BY - 144u - 1008u, n;
    world_new(due - 20u, FORCE_BY);
    connect_member(0, 1);
    connect_member(1, 1);
    fair(17);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(status(m).noticed_at, 0);
    fair(4);
    for (uint32_t m = 0; m < NM; m++) {
        gz_rec_status_t s = status(m);
        CHECK_EQ(s.noticed_at, due);
        CHECK_EQ(s.notice_from, FORCE_BY);
        CHECK_EQ(s.notice_by, FORCE_BY);
        CHECK_EQ(S.notes[m], m < 2 ? 1 : 0);               /* handed to who is there. Kills rec-notice-unsent. */
        CHECK_EQ(s.notice_sent, m < 2);
    }
    CHECK_EQ(S.from[0], FORCE_BY); CHECK_EQ(S.by[0], FORCE_BY); CHECK_EQ(S.why[0], GZ_XF_WHY_END_OF_LIFE);
    connect_member(2, 1);
    CHECK_EQ(S.notes[2], 1);                               /* who comes later hears it then */
    CHECK_EQ(S.notes[0], 1); CHECK_EQ(S.notes[1], 1);      /* and nobody else again. Kills rec-notice-any-link. */
    connect_member(0, 0);
    connect_member(0, 1);
    CHECK_EQ(S.notes[0], 2);                               /* and at every new connection. Kills rec-notice-once. */
    restart();
    connect_member(2, 1);
    fair(1);
    CHECK_EQ(S.notes[2], 2);                               /* a new start knows no connection */
    CHECK_EQ(status(0).noticed_at, due);   /* Kills rec-state-unsaved. */
    fair(FORCE_BY - 3u - CH.tip);
    CHECK_EQ(S.sends, 0);
    CHECK_EQ(H.stops, 0);
    fair(3);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(status(m).started_at, FORCE_BY);
    CHECK_EQ(H.stops, NM);
    fair(4);
    l = ledger();
    CHECK_EQ(l.total, 401783);
    CHECK_EQ(l.host[0] + l.host[1] + l.host[2] + l.host[3], 400000);
    CHECK_EQ(l.tree + l.close, 0);
    for (uint32_t m = 0; m < NM; m++) {
        gz_rec_status_t s = status(m);
        CHECK_EQ(s.where.place, GZ_XHR_AT_LOCAL);
        CHECK_EQ(s.where.value, 100000);
        CHECK_EQ(s.where.spend_from, s.where.height + 144u);
        CHECK(!s.where.final);
        CHECK_EQ(S.coins[m], 1);
        CHECK(strcmp(S.place[m], "own_commitment") == 0);
        CHECK_EQ(S.losses[m], 0);
        CHECK_EQ(S.alerts[m], 0);
    }
    CHECK_EQ(S.coins_sweep, NM);                           /* and that nothing sweeps them yet is said. Kills rec-no-sweep-said. */
    CHECK_EQ(S.unswept, 400000);                           /* on the host's screen too, with the sum. Kills rec-unswept-untold. */
    while (CH.tip < E0 + 130u) { push_payouts(); fair(1); }
    n = S.sends;
    fair(10);
    CHECK_EQ(S.sends, n);                                  /* 144 deep: done */
    S.unswept = 0;
    restart();
    fair(1);
    CHECK_EQ(S.unswept, 400000);                           /* and after a start */
    CHECK(S.sends <= n + NN + NM);                         /* a new start may send each once, before the chain has answered */
    n = S.sends;
    fair(3);
    CHECK_EQ(S.sends, n);                                  /* Kills rec-deep. */
    CHECK_EQ(ledger().host[0], 100000);
}

/* One batch more: a factory's round_proposal that cannot be read, and the round_started that came with it. */
static void damaged_round(int how, const uint8_t funding[32])
{
    static const size_t len[4] = { 0, 1, 40, 300 };
    const gz_batch_id_t last = N.batches[N.n_batches - 1u].id;
    uint8_t p[300] = { 2, 32 }, s[200], id[32], op[36] = { 0 }, key[33] = { 2 }, z[4] = { 0, 1 };
    h_batch_t *b;
    size_t n = 0;
    memset(id, 0x5d, 32);
    memcpy(op, funding, 32);
    h_add_batch(&N, last.incarnation, last.sequence + 1u, GZ_SIGN_REC_ROUND_PROPOSAL, p, len[how]);
    CHECK(gz_rec_put(s, sizeof s, &n, 2, id, 32) == GZ_OK && gz_rec_put(s, sizeof s, &n, 4, op, 36) == GZ_OK &&
          gz_rec_put(s, sizeof s, &n, 6, z + 1, 1) == GZ_OK && gz_rec_put(s, sizeof s, &n, 8, z, 2) == GZ_OK &&
          gz_rec_put(s, sizeof s, &n, 10, z, 1) == GZ_OK && gz_rec_put(s, sizeof s, &n, 12, z, 4) == GZ_OK &&
          gz_rec_put(s, sizeof s, &n, 14, key, 33) == GZ_OK);
    h_add_batch(&N, last.incarnation, last.sequence + 2u, GZ_SIGN_REC_ROUND_STARTED, s, n);
    b = &N.batches[N.n_batches - 2u];
    b->recs = realloc(b->recs, 2u * sizeof *b->recs);
    if (!b->recs) abort();
    b->recs[1] = b[1].recs[0];
    b->n = 2;
    free(b[1].recs);
    memset(&b[1], 0, sizeof b[1]);
    N.n_batches--;
}

/* rev474d H-2: a damaged proposal in the host's journal, of another factory or of this one, while a recovery runs, under the
 * node's own signing and funding engines. The start goes on, and the recovery sends and ends as without it. */
static void test_damaged_proposal(void)
{
    static const uint8_t other[32] = { 0x5c };
    ledger_t as = ledger(), l;
    uint32_t sends = 0;
    for (int k = 0; k < 9; k++) {                          /* 0: none; 1 to 4 another factory's, 5 to 8 this one's */
        world_new(FORCE_BY - 144u - 1008u - 20u, FORCE_BY);
        for (uint32_t m = 0; m < NM; m++) connect_member(m, 1);
        fair(FORCE_BY + 1u - CH.tip);
        real_config();
        restart();
        CHECK(N.n->fund_on == 1 && N.n->sign_on);
        look(HONEST, 0);
        fair(1);
        CHECK(status(0).started_at != 0 && S.sends > 0);
        if (k) damaged_round((k - 1) % 4, k < 5 ? other : IN.funding_txid);
        restart();                                         /* kills vs-damaged-hook, vs-damaged-host */
        look(HONEST, 0);
        while (CH.tip < E0 + 130u) { push_payouts(); fair(1); }
        l = ledger();
        if (!k) { as = l; sends = S.sends; CHECK(sends > NM); }
        CHECK(memcmp(&l, &as, sizeof l) == 0 && S.sends == sends);
        restart();
        CHECK(status(0).started_at != 0);
    }
    real_over();
}

/* rev443g L-1 (and rev449a L-4): the depth that settles a channel, and ends the resending, is the count the source
 * tells for that spend, never the tip less a height told once. */
static void test_depth(void)
{
    gz_event_t ev;
    uint32_t n = 0, used = 0, h;
    int at = -1;
    world_new(FORCE_BY - 144u - 1008u - 20u, FORCE_BY);
    fair(FORCE_BY + 4u - CH.tip);
    for (uint32_t m = 0; m < NM; m++) CHECK(status(m).where.place == GZ_XHR_AT_LOCAL && !status(m).where.final);
    /* every watch runs to the depth that settles, so the view can count that far */
    for (int i = 0; i < 64; i++)
        if (W[i].used) {
            used++;
            CHECK_EQ(W[i].depth, GZ_XHR_FINAL_DEPTH);      /* Kills rec-watch-depth-tx, rec-watch-depth-output. */
            if (!W[i].is_tx && op_of(W[i].txid, W[i].vout) == (int32_t)NN) at = i;
        }
    CHECK(used == 1u + NN + NM && at >= 0);
    h = CH.at[NN];
    /* A source late with a reorganisation: 200 blocks go by, the tip is told and nothing else. The source's last
     * word of each spend stands, a count of a few blocks: nothing is settled and everything is sent again. */
    for (uint32_t b = 0; b < 200u; b++) {
        if (b == 180u) n = S.sends;
        block(100, 1, 1);
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = CH.tip;
        ev.u.chain.block_time = BTIME(CH.tip);
        clock_now();
        give(&ev);
        ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
        give(&ev);
        wait_s(5, 1);
    }
    CHECK(CH.tip - h + 1u > GZ_XHR_FINAL_DEPTH + 40u);
    for (uint32_t m = 0; m < NM; m++) CHECK(!status(m).where.final);
    CHECK(S.sends > n);                                    /* sent still, past 144 blocks of tips. Kills rec-deep-by-tip. */
    /* its word again of member 0's commitment: the height it was first in, and one confirmation */
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, W[at].txid, 32);
    ev.u.chain.outpoint.vout = W[at].vout;
    memcpy(ev.u.chain.txid, ENT[CH.conf[NN]].txid, 32);
    ev.u.chain.height = h;
    ev.u.chain.confirmations = 1;
    give(&ev);
    CHECK(status(0).where.place == GZ_XHR_AT_LOCAL && status(0).where.height == h);
    CHECK(!status(0).where.final);                         /* Kills rec-depth-from-tip. */
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(S.losses[m], 0);
    /* one short of the depth, then the depth: told by the source */
    ev.u.chain.confirmations = GZ_XHR_FINAL_DEPTH - 1u;
    give(&ev);
    CHECK(!status(0).where.final);
    ev.u.chain.confirmations = GZ_XHR_FINAL_DEPTH;
    give(&ev);
    CHECK(status(0).where.final && !status(1).where.final);   /* Kills rec-depth-untold. */
    /* an honest view again: every count at the watch's depth, all settled, nothing sent again */
    look(HONEST, 0);
    for (uint32_t m = 0; m < NM; m++) CHECK(status(m).where.final);
    wait_s(5, 1);
    n = S.sends;
    fair(3);
    CHECK_EQ(S.sends, n);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(S.losses[m], 0);
}

static void test_away(void)
{
    ledger_t l;
    /* back after the last start: the clock alone says no such thing; the chain does, once */
    world_new(FORCE_BY - 1100u, FORCE_BY);
    fair(3);
    off(1130u - (E0 - FORCE_BY) + 3u + 1u - 3u - 3u);
    CHECK(CH.tip > FORCE_BY && CH.tip < E0);
    restart();
    wait_s(3u * 3600u, 1);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(S.losses[m], 0);
    fair(1);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(S.losses[m], 1); CHECK_EQ(status(m).started_at, 0); }   /* Kills rec-loss-unsaved. */
    while (CH.tip < E0 + 150u) { push_payouts(); fair(1); }
    CHECK_EQ(S.sends, 0);
    l = ledger();
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(l.host[m], 0); CHECK(l.member[m] >= 100379); CHECK_EQ(S.losses[m], 1); CHECK(S.lost[m]); }

    /* every source silent from three days before the last start: the clock starts it, not late, and no loss is claimed */
    world_new(FORCE_BY - 500u, FORCE_BY);
    fair(68);
    while (CH.tip < FORCE_BY) block(100, 1, 1);
    for (uint32_t m = 0; m < NM; m++) { CHECK(status(m).started_at != 0); CHECK(status(m).started_at <= FORCE_BY); CHECK_EQ(S.losses[m], 0); }   /* Kills rec-cap. */
    CHECK(S.sends != 0);                                   /* Kills rec-clock-round. */
    fair(6);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(ledger().host[m], 100000);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(S.losses[m], 0);

    /* silent from the start on: what was sent and lost goes out again by the clock */
    world_new(FORCE_BY - 200u, 1000);
    fair(143);
    LOSE = 100;
    for (int i = 0; i < 3; i++) fair(1);
    CHECK(status(0).started_at != 0);
    CHECK_EQ(CH.conf[0], -1);
    LOSE = 0;
    wait_s(1300, 1);
    CHECK(CH.pool[0]);                                     /* Kills rec-no-resend. */
}

static size_t watched(void)
{
    size_t n = 0;
    for (int i = 0; i < 64; i++) n += W[i].used != 0;
    return n;
}

/* A spend that is in no block is none: nothing below it is looked for. */
static void test_unconfirmed(void)
{
    gz_event_t ev;
    size_t n;
    world_new(FORCE_BY - 1000u, FORCE_BY);
    n = watched();
    CHECK_EQ(n, 2);                                        /* the funding, and what the root spends */
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, TREE.node[0].spent_txid, 32);
    ev.u.chain.outpoint.vout = TREE.node[0].spent_vout;
    memcpy(ev.u.chain.txid, TREE.node[0].txid, 32);
    give(&ev);
    CHECK_EQ(watched(), n);                                /* Kills rec-unconfirmed. */
    ev.u.chain.height = CH.tip;
    ev.u.chain.confirmations = 1;
    give(&ev);
    CHECK_EQ(watched(), n + 2);                            /* the two steps below it, at once. Kills rec-watch-late. */
}

/* A watch the view gave up on is asked again at the next tip. */
static void test_watch_failed(void)
{
    gz_event_t ev;
    int at = -1;
    world_new(FORCE_BY - 1000u, FORCE_BY);
    for (int i = 0; i < 64; i++) if (W[i].used && !W[i].is_tx) at = i;
    CHECK(at >= 0 && !W[at].fresh);
    if (at < 0) return;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_WATCH_FAILED;
    ev.u.chain.gen = W[at].gen;
    memcpy(ev.u.chain.outpoint.txid, W[at].txid, 32);
    ev.u.chain.outpoint.vout = W[at].vout;
    give(&ev);
    CHECK(!W[at].fresh);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = CH.tip;
    ev.u.chain.block_time = BTIME(CH.tip);
    give(&ev);
    CHECK(W[at].fresh);                                    /* Kills rec-watch-never-again. */
}

/* Part of the tree is on the chain already, so the last starts differ. One has passed; the clock, with every source silent
 * and 24 blocks fast, still takes the other two to their own last start and no further. The notice is only 144 old there. */
static void test_a_later_last_start(void)
{
    const uint32_t up = TREE.leaf_state[0];
    world_new(E0 - 160u, FORCE_BY);
    CH.conf[0] = 0; CH.at[0] = CH.tip;
    CH.conf[up] = (int32_t)up; CH.at[up] = CH.tip;
    fair(140);
    CHECK_EQ(status(0).force_by, E0 - 16u);
    CHECK_EQ(status(NM - 1u).force_by, E0 - 22u);
    CHECK_EQ(status(0).started_at, 0);
    SKEW = 7200;
    wait_s(2400, 1);
    CHECK_EQ(status(0).started_at, E0 - 16u);              /* Kills rec-cap-passed. */
    CHECK_EQ(status(NM - 1u).started_at, 0);
}

static void test_two_at_once(void)
{
    ledger_t l;
    world_new(FORCE_BY - 3000u, FORCE_BY);
    connect_member(2, 1);
    H.stopped[0] = H.stopped[2] = 1;                       /* two channels failed, half a tree apart */
    H.v[2] = 1; H.k[2] = H.jk[2] = 1;
    fair(1);
    CHECK(status(0).started_at != 0 && status(2).started_at != 0);   /* Kills rec-now. */
    CHECK(status(1).started_at == 0 && status(3).started_at == 0);
    CHECK_EQ(S.why[2], GZ_XF_WHY_CHANNEL_FAILED);
    fair(4);
    l = ledger();
    CHECK_EQ(l.host[0], 100000);
    CHECK_EQ(l.host[2], due_host(1, 40000, 0));
    CHECK_EQ(l.member[2], 40000);
    CHECK(CH.conf[NN + 1] < 0 && CH.conf[NN + 3] < 0);     /* the others' channels live on */
    CHECK_EQ(H.stopped[1] + H.stopped[3], 0);
    CHECK_EQ(l.total, 401783);
    /* and are recovered at their own dates, which the confirmed tree has moved: two blocks fewer to wait for */
    CHECK_EQ(status(1).force_by, FORCE_BY + 12u);
    while (CH.tip < FORCE_BY + 5u) { CH.tip += CH.tip + 1300u < FORCE_BY ? 100u : 0u; BTIME(CH.tip) = (uint32_t)TRUE_S; fair(1); }
    l = ledger();
    for (uint32_t m = 1; m < NM; m += 2) CHECK_EQ(l.host[m], 100000);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(S.losses[m], 0);
}

/* rev449a L-2: the limits of D-hostrec2-8 run once. Two factories of NM members at the node's own limit (the build
 * gives NM 8: node_hostrec_wide), every channel live until the last start, so every stop and every send of both falls
 * in one block; then the same with every channel failed in one block. A step that has no room ends and the next goes
 * on: no call fails, nothing is left out, and the chain pays what one factory alone is paid. */
static void wide(int failed)
{
    static const uint8_t two[32] = { 2 };
    gz_rec_status_t st;
    ledger_t l;
    uint32_t sends;
    world_new(failed ? FORCE_BY - 3000u : FORCE_BY - 144u - 1008u - 20u, FORCE_BY);
    DEF.scope = two;
    CHECK(strncmp(arm(), "200", 3) == 0);
    DEF.scope = SCOPE;
    ALSO = two;
    look(HONEST, 0);
    for (uint32_t m = 1; m < NM; m += 2) { H.v[m] = 1; H.k[m] = H.jk[m] = 1; }
    if (failed) fair(4);
    else fair(FORCE_BY - 1u - CH.tip);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(status(m).started_at, 0);
    CHECK_EQ(H.stops, 0);
    MOST_USED = 0;
    sends = S.sends;
    if (failed) {
        for (uint32_t m = 0; m < NM; m++) H.stopped[m] = 1;
        fair(1);
    } else {
        fair(3);
        CHECK_EQ(H.stops, NM);                             /* each channel stopped, by the factory that came to it first */
    }
    CHECK(S.saves_also > 0);
    for (uint32_t m = 0; m < NM; m++) {                    /* both factories, every member, in that one block */
        CHECK(status(m).started_at != 0);
        memset(&st, 0, sizeof st);
        CHECK(gz_node_rec_status(N.n, two, m, &st) && st.started_at == status(m).started_at);
    }
    CHECK(S.sends > sends);
    fair(8);
    l = ledger();
    for (uint32_t m = 0; m < NM; m++) {
        CHECK(CH.conf[NN + m] >= 0);
        CHECK_EQ(l.host[m], m % 2 ? due_host(1, 40000, 0) : 100000);
        CHECK_EQ(l.member[m], m % 2 ? 40000 : 0);
        CHECK_EQ(S.losses[m], 0);
    }
    restart();                                             /* and both are there after a start */
    memset(&st, 0, sizeof st);
    CHECK(gz_node_rec_status(N.n, two, NM - 1u, &st) && st.started_at != 0);
    CHECK(status(NM - 1u).started_at != 0);
    printf("wide (%s): %u members a factory, %u tree transactions, %u sends, most bytes in one call %zu\n",
           failed ? "failed" : "the date", (unsigned)NM, (unsigned)NN, (unsigned)(S.sends - sends), MOST_USED);
    /* no call of the limits' world leaves more than one factory's step in the list (rev449d L-3). Not the proof of
     * a stop's room: these channels are the test's port, which saves nothing (D-449-6) */
    CHECK(MOST_USED != 0 && MOST_USED <= XS_STEP_BYTES);
}

static void test_restored(void)
{
    size_t kept;
    world_new(FORCE_BY - 400u, FORCE_BY - 100u);
    for (uint32_t m = 0; m < NM; m++) H.v[m] = 1;
    fair(5);
    kept = N.n_batches;                                    /* the backup */
    fair(20);
    for (uint32_t m = 0; m < NM; m++) H.k[m] = 1;          /* a payment each: number 0 is revoked, and the backup has it */
    fair(5);
    while (N.n_batches > kept) {
        h_batch_t *b = &N.batches[--N.n_batches];
        for (size_t k = 0; k < b->n; k++) free((void *)b->recs[k].bytes.data);
        free(b->recs);
    }
    for (uint32_t m = 0; m < NM; m++) H.lost_mem[m] = 1;
    PORT_SAYS_YES = 1;                                     /* even if the channel part vouched for it */
    N.restored = 1;
    restart();
    N.restored = 0;
    fair(100);
    restart();                                             /* and at the next start, which no longer says "restored" */
    while (CH.tip < E0 + 160u) { push_payouts(); fair(1); }
    for (uint32_t m = 0; m < NM; m++) {                    /* no commitment of the host's went out: check_send. Kills rec-epoch. */
        CHECK(CH.conf[NN + m] < 0 || ENT[CH.conf[NN + m]].kind == K_PAYOUT);
        CHECK(ledger().member[m] >= 100000u);
        CHECK(strcmp(S.alert[m], "restored_or_behind") == 0);
        CHECK(S.lost[m]);
        CHECK_EQ(status(m).where.place, GZ_XHR_AT_PAYOUT);
    }
}

/* A factory planned after a restore, under the key epoch the restore drew: its record says that epoch, so at every later
 * start the host may publish, and gets its capital back. */
static void test_planned_after_restore(void)
{
    chain_at(FORCE_BY - 400u);
    host_new(FORCE_BY - 100u);
    make_def(FORCE_BY - 100u);
    machine();
    look(HONEST, 0);
    N.restored = 1;
    restart();
    N.restored = 0;
    look(HONEST, 0);
    restart();                                             /* the restore's own run plans nothing */
    look(HONEST, 0);
    CHECK(!N.n->restored && N.n->np.have_epoch && N.n->np.epoch != 0);
    CHECK(strcmp(arm(), "200 ") == 0);
    look(HONEST, 0);
    fair(10);
    restart();
    while (CH.tip < FORCE_BY + 6u) fair(1);
    for (uint32_t m = 0; m < NM; m++) {
        CHECK_EQ(ledger().host[m], 100000);                /* Kills rec-plan-epoch-zero. */
        CHECK(!S.lost[m]);
    }
}

static void test_wrong_clock(void)
{
    static const int64_t BY[] = { 40 * 86400, -40 * 86400, 7200, -7200 };
    for (size_t i = 0; i < 4; i++)
        for (int late = 0; late < 2; late++) {
            world_new(FORCE_BY - 400u, FORCE_BY - 100u);
            fair(10);
            if (late) fair(270);
            SKEW = BY[i];
            restart();
            fair(1);
            CHECK(late || status(0).started_at == 0);
            while (CH.tip < FORCE_BY + 6u) fair(1);
            for (uint32_t m = 0; m < NM; m++) {
                CHECK_EQ(ledger().host[m], 100000);   /* Kills rec-tip-unsaved. */
                CHECK(!S.lost[m]);
            }
        }
}

/* What the view does not know yet is no "unspent": a synced tip whose watches have not all answered decides no loss. */
static void test_unanswered(void)
{
    gz_event_t ev;
    world_new(FORCE_BY - 200u, FORCE_BY - 10u);
    fair(3);
    for (uint32_t i = 0; i < NN; i++) { CH.conf[i] = (int32_t)i; CH.at[i] = CH.tip; }
    for (uint32_t m = 0; m < NM; m++) put_member(m);
    off(250);
    restart();
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = CH.tip;
    ev.u.chain.block_time = BTIME(CH.tip);
    give(&ev);
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    give(&ev);
    for (int i = 0; i < 64; i++) if (W[i].used && W[i].is_tx) answer(i, CH.tip, HONEST);   /* only the funding's */
    wait_s(1900, 1);                                       /* the tip has stood: T_dl is past every last start */
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    give(&ev);
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    give(&ev);
    CHECK(gz_node_rec_t_dl(N.n) > FORCE_BY + 18u);
    for (uint32_t m = 0; m < NM; m++) CHECK_EQ(S.losses[m], 0);   /* Kills rec-answered. */
    fair(2);
    for (uint32_t m = 0; m < NM; m++) { CHECK_EQ(S.losses[m], 0); CHECK_EQ(status(m).where.place, GZ_XHR_AT_REMOTE); }
}

/* A withdrawal of a loss as the node writes it: its scope, and of member (1) and height (2) those in `fields`. */
static size_t void_rec(uint8_t *out, const uint8_t scope[32], uint32_t member, uint32_t height, int fields)
{
    uint8_t v[4];
    size_t n = 0;
    if (gz_rec_put(out, 512, &n, 0, scope, 32) != GZ_OK) abort();
    gz_put_u32(v, member);
    if ((fields & 1) && gz_rec_put(out, 512, &n, 2, v, 4) != GZ_OK) abort();
    gz_put_u32(v, height);
    if ((fields & 2) && gz_rec_put(out, 512, &n, 4, v, 4) != GZ_OK) abort();
    return n;
}

/* What a start says over the journal with one more batch, of this one record, after its last; the batch is then
 * taken out again. */
static gz_status_t start_with(uint32_t type, const uint8_t *bytes, size_t len)
{
    gz_batch_id_t last = N.batches[N.n_batches - 1u].id;
    gz_status_t st;
    h_add_batch(&N, last.incarnation, last.sequence + 1u, type, bytes, len);
    KILL_IN = 0;
    st = boot();                         /* as every start here: the tree's test signatures verify, so the plan itself loads */
    N.n_batches--;
    free((void *)N.batches[N.n_batches].recs[0].bytes.data);
    free(N.batches[N.n_batches].recs);
    restart();
    return st;
}

static void test_old_programs(void)
{
    world_new(FORCE_BY - 1000u, FORCE_BY);
    fair(2);
    CHECK(records(GZ_REC_INPUTS) == 1 && records(GZ_REC_STATE) >= 1 && records(GZ_REC_TIP) >= 1);
    /* a program without the engine does not start over them */
    N.cfg.rec_mem = NULL;
    h_new_node(&N);
    CHECK_EQ(h_start(&N), GZ_ERR_VERSION);
    N.cfg.rec_mem = REC;
    /* half the memory, or no slots left beside it: refused */
    {
        gz_ports_t p;
        gz_node_config_t cf = N.cfg;
        memset(&p, 0, sizeof p);
        p.random.fill = h_fill; p.random.ctx = &N; p.clock.now_ms = h_now; p.clock.mono_ms = h_mono; p.clock.ctx = &N;
        cf.rec_mem_size--;
        CHECK_EQ(gz_node_init(N.n, &p, &cf, N.incarnation + 1), GZ_ERR_ARGUMENT);
        cf = N.cfg; cf.host = 0;
        CHECK_EQ(gz_node_init(N.n, &p, &cf, N.incarnation + 1), GZ_ERR_ARGUMENT);
    }
    restart();
    /* rev449b M-2: a record that is not what the engine wrote stops the start. Each is put in as the journal's next
     * batch, which the start takes: the control first, well-formed records of the same kinds, and the start goes. */
    {
        static const uint8_t none[32] = { 9 };
        uint8_t tip[GZ_TDL_LEN], rec[512], v[4];
        size_t n, inputs_len = 0;
        const uint8_t *inputs = NULL;
        for (size_t i = 0; i < N.n_batches; i++)
            for (size_t k = 0; k < N.batches[i].n; k++)
                if (N.batches[i].recs[k].type == GZ_REC_INPUTS) { inputs = N.batches[i].recs[k].bytes.data; inputs_len = N.batches[i].recs[k].bytes.len; }
        CHECK(inputs != NULL);
        memset(tip, 0, sizeof tip);
        gz_put_u32(tip, FORCE_BY - 998u);
        gz_put_u64(tip + 4, TRUE_S);
        CHECK_EQ(start_with(GZ_REC_TIP, tip, sizeof tip), GZ_OK);
        n = gz_xf_end_loss_encode(SCOPE, 1, CAP, 0, 0, FORCE_BY, rec, sizeof rec);
        CHECK(n != 0);
        CHECK_EQ(start_with(GZ_REC_LOSS, rec, n), GZ_OK);
        n = void_rec(rec, SCOPE, 1, FORCE_BY, 3);
        CHECK_EQ(start_with(GZ_REC_LOSS_VOID, rec, n), GZ_OK);
        CHECK_EQ(start_with(GZ_REC_STATE, H.rec, H.rec_len), GZ_OK);
        /* the tip: a wrong length, no height */
        CHECK_EQ(start_with(GZ_REC_TIP, tip, sizeof tip - 1u), GZ_ERR_CORRUPT);         /* Kills rec-load-tip. */
        memset(tip, 0, 4);
        CHECK_EQ(start_with(GZ_REC_TIP, tip, sizeof tip), GZ_ERR_CORRUPT);
        /* the plan a second time */
        CHECK_EQ(start_with(GZ_REC_INPUTS, inputs, inputs_len), GZ_ERR_CORRUPT);        /* Kills rec-load-plan-twice. */
        /* a state the engine does not take: cut short; and a whole record of another end date */
        CHECK_EQ(start_with(GZ_REC_STATE, H.rec, H.rec_len - 1u), GZ_ERR_CORRUPT);
        CHECK(H.rec_len > 40u && H.rec_len <= sizeof rec);
        if (H.rec_len > 40u && H.rec_len <= sizeof rec) {
            memcpy(rec, H.rec, H.rec_len);
            rec[36] ^= 1;                /* field 2, E: after the scope's 34 bytes and its own two */
            CHECK_EQ(start_with(GZ_REC_STATE, rec, H.rec_len), GZ_ERR_CORRUPT);         /* Kills rec-load-state. */
        }
        /* a factory with no plan: its state, its loss, its withdrawal */
        n = void_rec(rec, none, 1, FORCE_BY, 3);
        CHECK_EQ(start_with(GZ_REC_LOSS_VOID, rec, n), GZ_ERR_CORRUPT);                 /* Kills rec-load-no-plan. */
        n = gz_xf_end_loss_encode(none, 1, CAP, 0, 0, FORCE_BY, rec, sizeof rec);
        CHECK_EQ(start_with(GZ_REC_LOSS, rec, n), GZ_ERR_CORRUPT);
        /* a loss that does not decode, or of a member the factory has not */
        n = void_rec(rec, SCOPE, 1, FORCE_BY, 0);
        CHECK_EQ(start_with(GZ_REC_LOSS, rec, n), GZ_ERR_CORRUPT);                      /* Kills rec-load-loss. */
        n = gz_xf_end_loss_encode(SCOPE, NM, CAP, 0, 0, FORCE_BY, rec, sizeof rec);
        CHECK(n != 0);
        CHECK_EQ(start_with(GZ_REC_LOSS, rec, n), GZ_ERR_CORRUPT);                      /* Kills rec-load-loss-member. */
        /* a withdrawal with neither member nor height, a height and no member (rev449d L-1), a member the factory
         * has not, no height */
        n = void_rec(rec, SCOPE, 1, FORCE_BY, 0);
        CHECK_EQ(start_with(GZ_REC_LOSS_VOID, rec, n), GZ_ERR_CORRUPT);                 /* Kills rec-load-void. */
        n = void_rec(rec, SCOPE, 1, FORCE_BY, 2);
        CHECK_EQ(start_with(GZ_REC_LOSS_VOID, rec, n), GZ_ERR_CORRUPT);                 /* Kills rec-load-void-no-member. */
        n = void_rec(rec, SCOPE, NM, FORCE_BY, 3);
        CHECK_EQ(start_with(GZ_REC_LOSS_VOID, rec, n), GZ_ERR_CORRUPT);                 /* Kills rec-load-void-member. */
        n = void_rec(rec, SCOPE, 1, FORCE_BY, 1);
        CHECK_EQ(start_with(GZ_REC_LOSS_VOID, rec, n), GZ_ERR_CORRUPT);                 /* Kills rec-load-void-height. */
        /* and bytes that are no record at all, under every number */
        for (int i = 0; i < 4; i++) {
            static const uint32_t T[4] = { GZ_REC_INPUTS, GZ_REC_STATE, GZ_REC_LOSS, GZ_REC_LOSS_VOID };
            memset(v, 0xff, sizeof v);
            CHECK_EQ(start_with(T[i], v, sizeof v), GZ_ERR_CORRUPT);
        }
    }
    restart();
    CHECK_EQ(status(0).force_by, FORCE_BY);
}

static void rules(void)
{
    test_before_funding();
    test_next_attempt();
    test_next_attempt_killed();
    test_attempts_real();
    test_life();
    test_damaged_proposal();
    test_depth();
    test_away();
    test_unconfirmed();
    test_watch_failed();
    test_a_later_last_start();
    test_two_at_once();
    test_restored();
    test_planned_after_restore();
    test_wrong_clock();
    test_unanswered();
    test_old_programs();
}

/* ---- random worlds (HH-40) ---- */

static struct { uint64_t worlds, blocks, sends, local, remote, old, payout, restored; } SUM;

/* One world. `kept`: every trouble stays inside what the dates allow for (exit.md 4.3): then every satoshi that is the
 * host's comes back. Else anything: kills at any action, a host long away, sources that lie, a clock that jumps, an older
 * journal restored, members who publish what they like: then no revoked commitment of the host's is ever sent, every
 * member has at least its balance, and what the host lost is the penalty only, and on record. */
static void world(int kept)
{
    uint32_t margin = kept ? 40u + rnd(100) : rnd(150), wd = FORCE_BY - margin, hostile = pct(60) ? rnd(6) : 0;
    uint32_t kill = pct(70) ? 1u + rnd(kept ? 8 : 25) : 0, trouble = kept ? 6 : 1000000, reorgs = kept ? 1 : 1000000, away = 0;
    int restored = 0, may_restore = !kept && pct(30);
    size_t backup = 0;
    ledger_t g;
    world_new(wd - 200u - rnd(1100), wd);
    LOSE = kept ? 0 : rnd(40);
    for (uint32_t m = 0; m < NM; m++) H.v[m] = rnd(NV);
    for (uint32_t m = 0; m < NM; m++) connect_member(m, 1);
    while (CH.tip < E0 + 300u) {
        int near = CH.tip + 8u > wd;
        for (uint32_t m = 0; m < NM; m++) {
            if (!H.stopped[m] && CH.conf[NN + m] < 0 && H.k[m] + 1u < NK && pct(near ? 5 : 2)) { H.k[m]++; if (!H.lost_mem[m]) H.jk[m] = H.k[m]; }
            if (!kept && !H.stopped[m] && rnd(12000) == 0) H.stopped[m] = 1;      /* the channel fails */
        }
        if (may_restore && !backup && pct(2)) { backup = N.n_batches; for (uint32_t m = 0; m < NM; m++) BK[m] = H.jk[m]; }
        if (backup && !restored && near && pct(5)) {
            while (N.n_batches > backup) {
                h_batch_t *b = &N.batches[--N.n_batches];
                for (size_t k = 0; k < b->n; k++) free((void *)b->recs[k].bytes.data);
                free(b->recs);
            }
            for (uint32_t m = 0; m < NM; m++) { H.lost_mem[m] = 1; H.jk[m] = BK[m]; S.lost[m] = 0; }
            PORT_SAYS_YES = pct(50);
            restored = N.restored = 1;
            restart();
            N.restored = 0;
            SUM.restored++;
        }
        if (hostile) members_act(hostile);
        push_payouts();
        if (near && trouble && !away && pct(kept ? 10 : 3) && CH.tip < E0 + 100u) { trouble--; away = 1u + rnd(kept ? 3 : 150); if (pct(50)) KILL_IN = 0; }
        if (near && reorgs && !away && pct(kept ? 10 : 3) && CH.tip < E0 + 100u) {
            uint32_t d = 1u + rnd(kept ? 2 : 6);
            reorgs--;
            undo(d);
            while (d--) { mine(kept ? 60 : 30, kept ? 4 : 30); BTIME(CH.tip) = (uint32_t)TRUE_S; }
        }
        block(kept ? 60 : 5 + rnd(60), kept ? 4 : 30, away == 0);
        if (!kept && rnd(400) == 0 && CH.tip < E0 + 100u) SKEW = (int64_t)rnd(20u * 86400u) - 10 * 86400;
        SUM.blocks++;
        if (away) {
            if (--away == 0 && pct(60)) restart();
            continue;
        }
        KILL_IN = pct(kill) ? 1 + (int)rnd(6) : 0;
        if (CH.tip < E0 + 100u && near && trouble && pct(kept ? 10 : 15)) {
            src_t s = HONEST;
            trouble--;
            switch (rnd(kept ? 2 : 4)) {
            case 0: s.late = 1u + rnd(kept ? 2 : 30); break;
            case 1: s.synced = 0; break;
            case 2: s.lies = 1; break;
            default: look(s, CH.tip + rnd(4000)); KILL_IN = 0; continue;
            }
            look(s, 0);
        } else look(HONEST, 0);
        KILL_IN = 0;
        if (pct(kill)) restart();
    }
    look(HONEST, 0);
    fair(1);
    SUM.worlds++;
    SUM.sends += S.sends;
    g = ledger();
    CHECK_EQ(g.total, TREE.node[0].spent_amount);          /* every satoshi has an owner */
    CHECK_EQ(g.tree, 0);
    for (uint32_t m = 0; m < NM; m++) {
        const ent_t *e = CH.conf[NN + m] >= 0 ? &ENT[CH.conf[NN + m]] : NULL;
        uint64_t b = BAL[H.v[m]][H.k[m]], pend = PEND[H.v[m]][H.k[m]];
        gz_rec_status_t s = status(m);
        int latest = e && (e->kind == K_HOSTC ? e->k == H.k[m] :
                           e->kind == K_MEMBC && memcmp(e->txid, THEIRS[m][H.v[m]][H.k[m]].txid, 32) == 0);
        CHECK(!e || e->kind != K_HOSTC || latest);         /* never a revoked one of the host's */
        CHECK(!restored || !e || e->kind != K_HOSTC || CH.at[NN + m] < E0);
        if (!e || e->kind != K_MEMBC || latest) CHECK(g.member[m] >= b);       /* the member is whole, whatever the host's program does */
        if (latest) {
            CHECK_EQ(g.host[m], due_host(e->kind == K_HOSTC, b, pend));
            if (!H.lost_mem[m]) {
                CHECK_EQ(s.where.place, e->kind == K_HOSTC ? GZ_XHR_AT_LOCAL : GZ_XHR_AT_REMOTE);
                CHECK_EQ(s.where.value, g.host[m]);
                CHECK(s.where.final);
                CHECK(!S.lost[m]);   /* Kills rec-loss-void-unsaved. */
            }
            if (e->kind == K_HOSTC) SUM.local++; else SUM.remote++;
        } else if (e && e->kind == K_MEMBC) {                   /* an old state of the member's: the penalty is part 6 */
            CHECK_EQ(g.host[m], due_host(0, BAL[e->v][e->k], PEND[e->v][e->k]));
            CHECK(S.alerts[m] != 0);
            SUM.old++;
        } else {
            CHECK(!e || e->kind == K_PAYOUT);              /* its own, or one higher up the tree */
            CHECK(!kept);                                  /* never, inside the allowances */
            CHECK_EQ(s.where.place, GZ_XHR_AT_PAYOUT);
            CHECK_EQ(g.host[m], 0);
            CHECK(S.lost[m]);                              /* on record */
            SUM.payout++;
        }
    }
}

static void worlds(uint32_t n)
{
    memset(&SUM, 0, sizeof SUM);
    KILLS = 0;
    for (uint32_t i = 0; i < 2u * n; i++) {
        int before = check_failures;
        world(i < n);
        if (check_failures != before) { printf("  world %u failed\n", i); if (check_failures > 30) break; }
    }
    printf("%llu worlds, %llu blocks, %llu sends, %u kills, %llu restores: channels ended host's %llu, member's %llu, old %llu, payout %llu\n",
           (unsigned long long)SUM.worlds, (unsigned long long)SUM.blocks, (unsigned long long)SUM.sends, KILLS,
           (unsigned long long)SUM.restored, (unsigned long long)SUM.local, (unsigned long long)SUM.remote, (unsigned long long)SUM.old,
           (unsigned long long)SUM.payout);
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0;
    RNG = 0x9e3779b97f4a7c15ull;
    gz_tree_secp_crypto(test_ctx(), &CR);
    world_setup();
    if (NM > 4u) {                       /* the wide build: the limits alone, run once */
        wide(0);
        wide(1);
        if (N.batches) h_free(&N);
        free(REC); free(EXITM);
        (void)rules; (void)worlds; (void)host_restart; (void)read_view;
        return check_done();
    }
    if (!hostile) rules();
    worlds(argc > 2 ? (uint32_t)atoi(argv[2]) : hostile ? 60u : 40u);
    if (N.batches) h_free(&N);
    free(REC); free(EXITM);
    (void)host_restart;                  /* the engine test's own */
    (void)read_view;
    return check_done();
}

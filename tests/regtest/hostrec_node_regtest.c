/* The host's recovery run by the composite node on regtest: the second driver of tests/regtest/hostrec_regtest.py, with
 * the calls and the lines of the first (hostrec_regtest.c, included: its keys, its tree, its commitments). `round` is one
 * start of a host's whole node (core/node, test build) from its journal in STATE: every save written and synced before
 * what stands after it, the node's own watches answered from the view given, its own rounds and timers, every broadcast
 * printed. The signatures are real and the node checks them. The channels are this driver's (the recovery's port).
 *
 * More lines than the first's: "synced" (the view has answered everything; sends before it are a new start's, which may
 * send what it started once more), "told M" (the notice handed to member M's connection), "unswept V" (the item on the
 * host's screen), "t_dl H" (the height the host judges its dates by; 0: it does not know one). The view's two more:
 * "time T", the tip's header time; "clock S", the run's clock (program/runclock.h): the host's own rules for a tip, none
 * put aside, on the computer's clock S seconds ahead. Without it the clock is the tip's and any pace is believed. */
#define main hostrec_engine_main
#include "hostrec_regtest.c"
#undef main
#include "../node/node_test.h"
#include "gazpacho/node_rec.h"
#include "gazpacho/test_engine.h"
#include "gazpacho/view.h"
#include "internal.h"
#include "../node/rec_lobby.h"
#include "../../program/runclock.h"
#include <time.h>

static h_t NODE;
static const char *JOURNAL;
static int KILL;
static uint8_t STOPPED[N];
static unsigned TIP, TIP_TIME, TIMER_ON, CLOCKED;
static struct { unsigned h; uint8_t txid[32]; } VIN[GZ_TREE_MAX_NODES], VOUT[N];
static struct { int used, is_tx, fresh; uint8_t txid[32]; uint32_t vout, gen; } WATCH[64];

static void killed(void) { printf("killed\n"); fflush(stdout); _Exit(0); }

/* The journal: one batch after another, each its number of records, then type, length and bytes of each. */
static void append(const gz_action_t *a)
{
    FILE *f = fopen(JOURNAL, "ab");
    uint8_t b[8];
    if (!f) die("the journal");
    gz_put_u32(b, (uint32_t)a->u.save.n_records);
    if (fwrite(b, 1, 4, f) != 4) die("the journal");
    for (size_t i = 0; i < a->u.save.n_records; i++) {
        const gz_record_t *r = &a->u.save.records[i];
        gz_put_u32(b, r->type);
        gz_put_u32(b + 4, (uint32_t)r->bytes.len);
        if (fwrite(b, 1, 8, f) != 8 || (r->bytes.len && fwrite(r->bytes.data, 1, r->bytes.len, f) != r->bytes.len)) die("the journal");
    }
    if (fflush(f) || fsync(fileno(f)) || fclose(f)) die("the journal");
}

/* What a journal holds, as the node's storage would give it: every batch of an earlier incarnation. */
static int load(void)
{
    static uint8_t rec[1u << 20];
    uint8_t b[8];
    uint64_t seq = 0;
    FILE *f = fopen(JOURNAL, "rb");
    if (!f) return 0;
    while (fread(b, 1, 4, f) == 4)
        for (uint32_t n = gz_get_u32(b); n; n--) {
            uint32_t type, len;
            if (fread(b, 1, 8, f) != 8) die("a journal cut short");
            type = gz_get_u32(b);
            len = gz_get_u32(b + 4);
            if (len > sizeof rec || fread(rec, 1, len, f) != len) die("a journal cut short");
            h_add_batch(&NODE, 1, ++seq, type, rec, len);
        }
    fclose(f);
    return seq != 0;
}

static int chan_read(void *ctx, const uint8_t scope[32], uint32_t m, const uint8_t script[34], gz_xhr_chan_t *c, uint8_t *tx, size_t cap)
{
    (void)ctx;
    if (scope[0] != 0x77 || m >= N || RAWLEN[m] > cap ||
        memcmp(script, TREE.node[TREE.leaf_state[m]].out_script[TREE.chan_vout[m]], 34) != 0) return 0;
    memset(c, 0, sizeof *c);
    c->present = c->may_publish = 1;
    memcpy(c->own_txid, CM[m].txid, 32);
    memcpy(tx, RAW[m], RAWLEN[m]);
    c->tx = tx; c->len = RAWLEN[m];
    c->local_delay = CM[m].delay; c->local_value = CM[m].host_main;
    c->balance = ST[m].member_balance;
    c->stopped = STOPPED[m];
    return 1;
}
static void chan_stop(void *ctx, const uint8_t scope[32], uint32_t m)
{
    (void)ctx; (void)scope;
    STOPPED[m] = 1;
    printf("stop %u\n", m);
}

static void sent(const uint8_t *tx, size_t len, const uint8_t *child, size_t child_len)
{
    static uint8_t bare[GZ_CH_MAX_TX_BYTES > GZ_TREE_MAX_TX ? GZ_CH_MAX_TX_BYTES : GZ_TREE_MAX_TX];
    uint8_t txid[32];
    size_t bl;
    int wit, node = -1;
    unsigned m = N;
    if (!gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !wit) die("a broadcast");
    gz_tx_txid(bare, bl, txid);
    for (uint32_t i = 0; i < TREE.n_nodes; i++) if (memcmp(TREE.node[i].txid, txid, 32) == 0) node = (int)i;
    for (uint32_t i = 0; i < N; i++) if (memcmp(CM[i].txid, txid, 32) == 0) m = i;
    if (node < 0 && m == N) die("a broadcast of something else");
    printf("send %d member %u fee 0 vsize 0 txid ", node, m == N ? 0 : m);
    hex_txid(txid);
    printf(" tx ");
    hex(tx, len);
    printf(" child ");
    if (child_len) hex(child, child_len); else printf("-");
    printf("\n");
    if (KILL == 3) killed();
}

static void watch(int is_tx, const uint8_t *txid, uint32_t vout, uint32_t gen)
{
    int at = -1;
    for (int i = 0; i < 64; i++)
        if (WATCH[i].used && WATCH[i].is_tx == is_tx && WATCH[i].vout == vout && memcmp(WATCH[i].txid, txid, 32) == 0) at = i;
    for (int i = 0; at < 0 && i < 64; i++) if (!WATCH[i].used) at = i;
    if (at < 0) die("too many watches");
    WATCH[at].used = WATCH[at].fresh = 1;
    WATCH[at].is_tx = is_tx;
    WATCH[at].vout = vout;
    WATCH[at].gen = gen;
    memcpy(WATCH[at].txid, txid, 32);
}

static unsigned member_of(const char *t)
{
    const char *p = strstr(t, " member=");
    return p ? (unsigned)atoi(p + 8) : N;
}

static void on_line(const char *t)
{
    const char *p;
    unsigned a = 0, b = 0;
    if (strncmp(t, "rec-notice-due ", 15) == 0 && (p = strstr(t, " from=")) && sscanf(p, " from=%u by=%u", &a, &b) == 2)
        printf("notice %u from %u by %u\n", member_of(t), a, b);
    else if (strncmp(t, "rec-end-loss-withdrawn ", 23) == 0) printf("void %u\n", member_of(t));
    else if (strncmp(t, "rec-end-loss ", 13) == 0) printf("loss %u height %u\n", member_of(t), TIP);
    else if (strncmp(t, "rec-alert ", 10) == 0) printf("alert %u%s\n", member_of(t), strstr(t, " why="));
}

/* The node's actions in their order. */
static void act(void *h, const gz_action_t *a)
{
    char text[200];
    gz_bytes_t v;
    (void)h;
    switch (a->kind) {
    case GZ_ACTION_SAVE: {
        int state = 0;
        for (size_t i = 0; i < a->u.save.n_records; i++) state |= a->u.save.records[i].type == GZ_REC_STATE;
        if (state && KILL == 1) killed();
        append(a);
        if (state && KILL == 2) killed();
        if (state) printf("saved\n");
        break;
    }
    case GZ_ACTION_BROADCAST: sent(a->u.broadcast.tx.data, a->u.broadcast.tx.len, NULL, 0); break;
    case GZ_ACTION_BROADCAST_PACKAGE: {
        const gz_bytes_t *t = &a->u.broadcast_package.txs;
        size_t p = a->u.broadcast_package.parent_len;
        sent(t->data, p, t->data + p, t->len - p);
        break;
    }
    case GZ_ACTION_WATCH_TX: watch(1, a->u.watch_tx.txid, 0, a->u.watch_tx.gen); break;
    case GZ_ACTION_WATCH_OUTPOINT:
        watch(0, a->u.watch_outpoint.outpoint.txid, a->u.watch_outpoint.outpoint.vout, a->u.watch_outpoint.gen);
        break;
    case GZ_ACTION_SET_TIMER:                              /* "more to do" is a second; the slow tick is the next round's */
        if (a->u.set_timer.timer_id == gz_timer_pack(GZ_AREA_EXIT, 0, GZ_REC_TIMER)) TIMER_ON = a->u.set_timer.delay_ms <= 1000u;
        break;
    case GZ_ACTION_SEND:
        for (unsigned m = 0; m < N; m++) if (memcmp(MEMBERS[m], a->u.send.link.remote.key, 33) == 0) printf("told %u\n", m);
        break;
    case GZ_ACTION_NOTIFY:
        if (a->u.notify.code == GZ_NOTIFY_LOG) { h_text(a->u.notify.bytes, 0, text, sizeof text); on_line(text); }
        if (a->u.notify.code == GZ_NOTIFY_VIEW(GZ_VIEW_ATTENTION)) {
            if (gz_rec_find(a->u.notify.bytes, GZ_VAT_AMOUNT, &v) == 1 && v.len == 8) printf("unswept %llu\n", (unsigned long long)gz_get_u64(v.data));
            else printf("unswept 0\n");
        }
        break;
    default: break;
    }
}

static void give(const gz_event_t *ev)
{
    NODE.n_log = 0;
    if (h_event(&NODE, ev) != GZ_OK) die("the node stopped");
}

/* What the view says of a watch: its transaction or its output's spend, and that this is all. */
static void answer(int i, int all)
{
    gz_event_t ev;
    uint8_t key[32];
    const uint32_t vout = WATCH[i].vout, gen = WATCH[i].gen;
    const int is_tx = WATCH[i].is_tx, fresh = WATCH[i].fresh;
    unsigned h = 0;
    const uint8_t *by = NULL;
    if (!all && !fresh) return;
    WATCH[i].fresh = 0;
    memcpy(key, WATCH[i].txid, 32);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    if (is_tx) {
        ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
        memcpy(ev.u.chain.txid, key, 32);
        h = 1;
    } else {
        for (uint32_t k = 0; k < TREE.n_nodes; k++)
            if (memcmp(TREE.node[k].spent_txid, key, 32) == 0 && TREE.node[k].spent_vout == vout) { h = VIN[k].h; by = VIN[k].txid; }
        for (uint32_t m = 0; m < N; m++)
            if (memcmp(TREE.node[TREE.leaf_state[m]].txid, key, 32) == 0 && TREE.chan_vout[m] == vout) { h = VOUT[m].h; by = VOUT[m].txid; }
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        memcpy(ev.u.chain.outpoint.txid, key, 32);
        ev.u.chain.outpoint.vout = vout;
        if (h) memcpy(ev.u.chain.txid, by, 32);
    }
    ev.u.chain.height = h;
    ev.u.chain.confirmations = h ? TIP - h + 1u : 0;
    if (h) give(&ev);
    if (!fresh) return;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_WATCH_SYNCED;
    ev.u.chain.is_tx = is_tx;
    ev.u.chain.gen = gen;
    if (is_tx) memcpy(ev.u.chain.txid, key, 32);
    else { memcpy(ev.u.chain.outpoint.txid, key, 32); ev.u.chain.outpoint.vout = vout; }
    give(&ev);
}

static void tip(gz_chain_kind_t kind)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    ev.u.chain.height = TIP;
    ev.u.chain.block_time = TIP_TIME;
    give(&ev);
}

static void look(void)
{
    tip(GZ_CHAIN_NEW_TIP);
    for (int pass = 0; pass < 6; pass++)
        for (int i = 0; i < 64; i++) if (WATCH[i].used) answer(i, pass == 0);
    printf("synced\n");
    tip(GZ_CHAIN_TIP_SYNCED);
    for (int i = 0; i < 64; i++) if (WATCH[i].used) answer(i, 0);
    for (int n = 0; TIMER_ON && n < 64; n++) {
        gz_event_t ev;
        TIMER_ON = 0;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_TIMER_FIRED;
        ev.u.timer.timer_id = gz_timer_pack(GZ_AREA_EXIT, 0, GZ_REC_TIMER);
        NODE.mono += 1000u;
        give(&ev);
    }
}

static int node_round(char **a)                            /* STATE TXID VOUT E E_WD BALANCE [KILL] */
{
    static gz_tree_crypto_t cr;
    static uint8_t scope[32] = { 0x77 };
    static gz_tree_build_in_t in;
    static gz_rec_def_t def;
    gz_tdl_rules_t rules;
    gz_rec_channels_t port = { NULL, chan_read, chan_stop };
    char line[256], t[80];
    unsigned i, h;
    int planned;
    JOURNAL = a[0];
    while (fgets(line, sizeof line, stdin)) {
        if (sscanf(line, "tip %u", &h) == 1) TIP = h;
        else if (sscanf(line, "time %u", &h) == 1) TIP_TIME = h;
        else if (sscanf(line, "clock %u", &h) == 1) { gzp_run_clock_open(h); CLOCKED = 1; }
        else if (sscanf(line, "in %u %u %79s", &i, &h, t) == 3 && i < TREE.n_nodes) { VIN[i].h = h; read_txid(t, VIN[i].txid); }
        else if (sscanf(line, "out %u %u %79s", &i, &h, t) == 3 && i < N) { VOUT[i].h = h; read_txid(t, VOUT[i].txid); }
        else if (sscanf(line, "stopped %u", &i) == 1 && i < N) STOPPED[i] = 1;
        else if (strncmp(line, "estimate ", 9) != 0) die("the view");   /* the node has none yet */
    }
    gz_tree_secp_crypto(test_ctx(), &cr);
    h_init(&NODE, 1, 0);
    NODE.cfg.secp = test_ctx();
    NODE.cfg.tree_crypto = &cr;
    NODE.cfg.exit_mem_size = gz_node_exit_size();
    NODE.cfg.exit_mem = calloc(1, NODE.cfg.exit_mem_size);
    NODE.cfg.rec_mem_size = gz_node_rec_size();
    NODE.cfg.rec_mem = calloc(1, NODE.cfg.rec_mem_size);
    NODE.clock = CLOCKED ? gzp_run_clock_ms((uint64_t)time(NULL) * 1000u) : (uint64_t)TIP_TIME * 1000u + 1000u;
    planned = load();
    NODE.incarnation = 2;                                  /* the batches read back are an earlier one's */
    h_new_node(&NODE);
    NODE.on_action = act;
    gz_node_rec_channels(NODE.n, &port);
    gz_tdl_rules(&rules);
    if (!CLOCKED) rules.leap_s = 0;                        /* regtest's blocks keep no pace */
    gz_node_rec_rules(NODE.n, &rules);
    if (h_start(&NODE) != GZ_OK) die("the start");
    for (unsigned m = 0; m < N; m++) {
        gz_link_t l;
        memset(&l, 0, sizeof l);
        h_key('H', 0, l.local.key);
        memcpy(l.remote.key, MEMBERS[m], 33);
        if (h_peer(&NODE, &l, 1, 0) != GZ_OK) die("a connection");
    }
    if (!planned) {
        memset(&in, 0, sizeof in);
        read_txid(a[1], in.funding_txid);
        in.funding_vout = (uint32_t)strtoul(a[2], NULL, 10);
        in.profile = GZ_TREE_PROFILE_D2;
        in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
        in.capacity = PRM.capacity;
        in.funding_amount = PRM.funding_amount;
        in.end_height = (uint32_t)strtoul(a[3], NULL, 10);
        in.levels = PRM.levels; in.n_levels = PRM.n_levels; in.fixed_levels = PRM.D; in.n_members = N;
        in.host_key = HOST; in.member_keys = (const uint8_t(*)[33])MEMBERS;
        in.tree_feerate = 100; in.lstock_csv = 144;
        def.scope = scope; def.in = &in;
        def.sigs = (const uint8_t(*)[64])SIGS; def.n_nodes = TREE.n_nodes;
        def.scripts = (const uint8_t(*)[34])SCR;
        def.payout_rate = 100;
        def.end_height = in.end_height;
        def.wind_down = (uint32_t)strtoul(a[4], NULL, 10);
        gz_xf_consts_signet(&def.k, 0);
        gz_node_rec_arm(NODE.n, &def);
        {   /* its lobby's frozen terms, as keys() took them */
            gz_terms_outer_t t;
            t1_terms(&t);
            t.tree_feerate = 100;
            rec_lobby(NODE.n, scope, &t);
        }
        if (h_cmd(&NODE, GZ_TE_CMD_REC_ARM, NULL, 0) != GZ_OK) die("the plan");
        rec_lobby(NODE.n, scope, NULL);
        for (size_t k = 0; k < NODE.n_log; k++)
            if (strncmp(NODE.log[k].text, "result ", 7) == 0 && strncmp(NODE.log[k].text, "result 200", 10) != 0) die(NODE.log[k].text);
    }
    look();
    printf("t_dl %u\n", gz_node_rec_t_dl(NODE.n));
    for (uint32_t m = 0; m < N; m++) {
        gz_rec_status_t s;
        if (!gz_node_rec_status(NODE.n, scope, m, &s)) die("a place");
        printf("where %u place %d final %d vout %u value %llu from %u txid ", m, (int)s.where.place, s.where.final, s.where.vout,
               (unsigned long long)s.where.value, s.where.spend_from);
        hex_txid(s.where.txid);
        printf("\n");
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 8 && strcmp(argv[1], "round") == 0) {
        build(argv + 3);
        commitments(strtoull(argv[7], NULL, 10));
        KILL = argc > 8 ? atoi(argv[8]) : 0;
        return node_round(argv + 2);
    }
    return hostrec_engine_main(argc, argv);
}

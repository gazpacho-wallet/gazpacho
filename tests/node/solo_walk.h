/* A solo-tree member's end date in a whole node (spec/exit.md 6.4a; D-enddatewalk-1 to -7; THREAT-MODEL-2 HH-45): the
 * member's node on a real solo tree, its channel opened, its payouts and its plan saved as at the ack, then started
 * from its journal over a pretend chain. Included by test_node_lobby.c, over chan_solo.h's world, at each seat.
 *
 * The chain: the funding, the tree's transactions the host publishes, the packages the node sends (each parsed, its
 * input and its amounts checked, its locks kept), one spender per output, blocks and reorganisations. The wallet's port
 * signs a child with a hash its own check knows; the payouts carry the real signatures of the round's keys. What a
 * scenario ends with is counted on the chain: the member's coins, and that everything the funding held is somewhere.
 *
 * The member's balance is written into the channel's state (sw_owe): the locks that forbid one (S-B, S-C) stay on. */

#include "gazpacho/exit_force.h"

#define SW_E ZD_SOLO_E
#define SW_SAT 100000u   /* channel_sat of the world's terms */

static struct { uint8_t txid[32], in[36]; uint32_t lock, seq, height; uint16_t n_out; uint64_t outv[GZ_TREE_MAX_OUTPUTS], fee; uint8_t own[GZ_TREE_MAX_OUTPUTS]; int live; } SWT[256];
static struct { gz_outpoint_t op; int is_tx, used, fresh, known; uint32_t conf; uint8_t last[32]; } SWW[64];
static size_t SWT_N, SWW_N;
typedef struct { uint8_t par[32], child[32]; uint32_t tip; uint64_t fee; int own; } sw_push_t;
static struct {
    uint32_t tip, fork, rate, said;   /* said: the height the source tells, when it lies (0: the truth) */
    uint8_t fund[32];                 /* the attempt that was funded */
    uint64_t fund_sat, least;         /* least: a package whose child pays less is not mined */
    int locked, liar, cut, dead, full, no_port;
    size_t cut_at, n_push;
    sw_push_t push[256];
    uint64_t owed;                    /* b, written into the channel at every start (UINT64_MAX: left alone) */
    uint8_t fake[32];                 /* the source says this one spends the funding output */
    uint32_t fake_conf;
    int faked, mute;                  /* mute: the source has no word of any funding */
    int unbound;                      /* the signer did not bind the channel at the start: its snapshot alone is right */
    uint64_t turn;                    /* not 0: b before the next event, one satoshi more before each one after it */
    int asked, late;                  /* questions about fees; those asked while the walk held another b than SW.owed */
} SW;
static const ct_world_t *SWC;
static size_t SW_UPTO[3];             /* the journal with one attempt, and with two */
static uint8_t SW_CHAN[2][32];        /* each attempt's channel transaction */
static uint8_t SW_ID[32];             /* the id of the channel opened, the first attempt's */
static const uint8_t SW_TAG[2] = {0x3d, 0x71};
static gz_tree_t SW_TREE[2];
static gz_xe_held_t SW_HELD[2];       /* each attempt's payouts as the running node held them at the round's end */

static void sw_op36(const uint8_t txid[32], uint32_t vout, uint8_t b[36])
{
    memcpy(b, txid, 32);
    for (int i = 0; i < 4; i++) b[32 + i] = (uint8_t)(vout >> (8 * i));
}
static int sw_by(const uint8_t txid[32])
{
    for (size_t i = 0; i < SWT_N; i++) if (SWT[i].live && !memcmp(SWT[i].txid, txid, 32)) return (int)i;
    return -1;
}
static int sw_spender(const uint8_t op[36])
{
    for (size_t i = 0; i < SWT_N; i++) if (SWT[i].live && !memcmp(SWT[i].in, op, 36)) return (int)i;
    return -1;
}
static void sw_evict(int i)
{
    SWT[i].live = 0;
    for (size_t k = 0; k < SWT_N; k++) if (SWT[k].live && !memcmp(SWT[k].in, SWT[i].txid, 32)) sw_evict((int)k);
}
/* The output `op`: its height (0: in the mempool), or -1 when there is none. */
static int64_t sw_out(const uint8_t op[36], uint64_t *sat)
{
    int t = sw_by(op);
    if (!memcmp(op, SW.fund, 32) && op[32] == 0) { *sat = SW.fund_sat; return 900; }
    if (t < 0 || op[32] >= SWT[t].n_out) return -1;
    *sat = SWT[t].outv[op[32]];
    return SWT[t].height;
}

/* `raw` into the next place, not live yet; its place, or -1. */
static int sw_parse(const uint8_t *raw, size_t len)
{
    static uint8_t bare[GZ_XE_HELD_MAX_TX + 4096];
    size_t bl = 0, sl;
    int wit = 0;
    gz_tx_info_t f;
    const uint8_t *op, *sc;
    if (SWT_N == sizeof SWT / sizeof SWT[0]) abort();
    memset(&SWT[SWT_N], 0, sizeof SWT[0]);
    if (!gz_xe_strip_witness(raw, len, bare, sizeof bare, &bl, &wit)) memcpy(bare, raw, bl = len);   /* none to strip */
    if (!gz_tx_parse(bare, bl, &f) || f.n_in != 1 || f.n_out > GZ_TREE_MAX_OUTPUTS || !gz_tx_input(bare, bl, &f, 0, &op, &sl, &SWT[SWT_N].seq))
        return -1;
    memcpy(SWT[SWT_N].in, op, 36);
    SWT[SWT_N].lock = f.locktime;
    SWT[SWT_N].n_out = (uint16_t)f.n_out;
    for (size_t k = 0; k < f.n_out; k++) {
        if (!gz_tx_output(bare, bl, &f, k, &SWT[SWT_N].outv[k], &sc, &sl)) return -1;
        SWT[SWT_N].own[k] = sl == 34 && !memcmp(sc, SWC->scripts[SWC->seat - 1], 34);
    }
    gz_tx_txid(bare, bl, SWT[SWT_N].txid);
    return (int)SWT_N++;
}
static uint64_t sw_sum(int i)
{
    uint64_t s = 0;
    for (uint16_t k = 0; k < SWT[i].n_out; k++) s += SWT[i].outv[k];
    return s;
}

/* A transaction of the host's, as it is: a tree transaction of its path, or its commitment on the channel output. */
static int sw_host_tx(const uint8_t txid[32], const uint8_t in[36], const uint64_t *v, uint16_t n)
{
    uint64_t sat = 0;
    int s = sw_spender(in);
    if (s >= 0) { if (SWT[s].height) return -1; sw_evict(s); }
    CHECK(sw_out(in, &sat) >= 0);
    memset(&SWT[SWT_N], 0, sizeof SWT[0]);
    memcpy(SWT[SWT_N].txid, txid, 32);
    memcpy(SWT[SWT_N].in, in, 36);
    SWT[SWT_N].seq = 1;
    SWT[SWT_N].n_out = n;
    memcpy(SWT[SWT_N].outv, v, n * sizeof *v);
    SWT[SWT_N].live = 1;
    CHECK(sw_sum((int)SWT_N) <= sat);
    SWT[SWT_N].fee = sat - sw_sum((int)SWT_N);
    return (int)SWT_N++;
}

/* A package the node sent: 1 taken, or 0 with the refusal's class. */
static int sw_offer(const uint8_t *p, size_t pl, const uint8_t *c, size_t cl, uint8_t *cls)
{
    int a = sw_parse(p, pl), b = sw_parse(c, cl), old, had;
    uint64_t in = 0;
    int64_t at;
    sw_push_t *u = &SW.push[SW.n_push++];
    CHECK(a >= 0 && b >= 0 && SW.n_push < sizeof SW.push / sizeof SW.push[0]);
    if (a < 0 || b < 0) abort();
    CHECK(!memcmp(SWT[b].in, SWT[a].txid, 32) && SWT[b].in[32] < SWT[a].n_out);   /* the child is the payout's */
    {   /* byte for byte a payout of the round, its signature included: a node takes no other */
        int same = 0;
        for (int t = 0; t < 2; t++)
            for (uint16_t j = 0; j < SW_HELD[t].n; j++)
                same |= SW_HELD[t].p[j].len == pl && !memcmp(SW_HELD[t].p[j].tx, p, pl);
        CHECK(same);                                      /* kills node-payout-sig-flip */
    }
    memcpy(u->par, SWT[a].txid, 32);
    memcpy(u->child, SWT[b].txid, 32);
    u->tip = SW.tip;
    u->own = SWT[a].own[SWT[b].in[32]];
    CHECK(sw_sum(b) <= SWT[a].outv[SWT[b].in[32]]);
    SWT[b].fee = SWT[a].outv[SWT[b].in[32]] - sw_sum(b);
    u->fee = u->own ? SWT[b].fee : 0;
    for (uint16_t k = 0; k < SW_TREE[0].n_nodes; k++)     /* D-solo4c-1: no transaction of the path is ever sent */
        CHECK(memcmp(SW_TREE[0].node[k].txid, SWT[a].txid, 32) && memcmp(SW_TREE[1].node[k].txid, SWT[a].txid, 32));
    *cls = GZ_REFUSAL_MISSING_INPUTS;
    if ((had = sw_by(SWT[a].txid)) >= 0) {
        if (SWT[had].height) return 1;
        for (size_t k = 0; k < SWT_N; k++)
            if (SWT[k].live && !memcmp(SWT[k].in, SWT[a].txid, 32)) {
                if (!memcmp(SWT[k].txid, SWT[b].txid, 32)) return 1;
                *cls = GZ_REFUSAL_FEE;
                if (SWT[b].fee <= SWT[k].fee) return 0;
                SWT[k].live = 0;
            }
        SWT[b].live = 1;
        return 1;
    }
    if ((at = sw_out(SWT[a].in, &in)) <= 0) return 0;
    CHECK(sw_sum(a) <= in);
    SWT[a].fee = in - sw_sum(a);
    *cls = GZ_REFUSAL_NON_FINAL;
    if (SWT[a].lock > SW.tip || (SWT[a].seq != 1 && SWT[a].seq != GZ_PAYOUT_DIST_NSEQUENCE)) return 0;
    if ((old = sw_spender(SWT[a].in)) >= 0) {
        *cls = SWT[old].height ? GZ_REFUSAL_MISSING_INPUTS : GZ_REFUSAL_FEE;
        if (SWT[old].height || SWT[a].fee + SWT[b].fee <= SWT[old].fee) return 0;
        sw_evict(old);
    }
    SWT[a].live = SWT[b].live = 1;
    return 1;
}

static void sw_mine(void)
{
    SW.tip++;
    SW.fork++;
    for (size_t i = 0; i < SWT_N; i++) {
        uint64_t v;
        int64_t at = SWT[i].live && !SWT[i].height ? sw_out(SWT[i].in, &v) : 0;
        uint64_t cf = 0;
        if (at <= 0 || at >= (int64_t)SW.tip || SWT[i].lock >= SW.tip) continue;
        for (size_t k = 0; k < SWT_N; k++) if (SWT[k].live && !memcmp(SWT[k].in, SWT[i].txid, 32)) cf = SWT[k].fee;
        if (SWT[i].lock && cf < SW.least) continue;
        SWT[i].height = SW.tip;
        for (size_t k = 0; k < SWT_N; k++)
            if (SWT[k].live && SWT[i].lock && !memcmp(SWT[k].in, SWT[i].txid, 32)) SWT[k].height = SW.tip;
    }
}
static void sw_reorg(uint32_t to, int keep)
{
    for (size_t i = 0; i < SWT_N; i++) {
        if (!SWT[i].live || SWT[i].height <= to) continue;
        SWT[i].height = 0;
        if (!keep) SWT[i].live = 0;
    }
    SW.tip = to;
    SW.fork++;
}

/* ---- the wallet: its child on a payout's own output, and its fee servers ------------------------------------------ */

static size_t sw_child(const uint8_t txid[32], uint32_t vout, uint64_t out, uint8_t *tx)
{
    static const uint8_t head[5] = {3, 0, 0, 0, 1};
    uint8_t b[160], h[32];
    size_t n = 5;
    memcpy(b, head, 5);
    sw_op36(txid, vout, b + n); n += 36;
    b[n++] = 0; b[n++] = 0xfd; b[n++] = 0xff; b[n++] = 0xff; b[n++] = 0xff;
    b[n++] = 1;
    for (int i = 0; i < 8; i++) b[n++] = (uint8_t)(out >> (8 * i));
    b[n++] = 34;
    memcpy(b + n, SWC->scripts[SWC->seat - 1], 34); n += 34;
    memset(b + n, 0, 4); n += 4;
    gz_ch_sha256(b, n, h);
    memcpy(tx, b, 4);
    tx[4] = 0; tx[5] = 1;
    memcpy(tx + 6, b + 4, n - 8);
    n = 6 + n - 8;
    tx[n++] = 1; tx[n++] = 64;
    memcpy(tx + n, h, 32); memcpy(tx + n + 32, h, 32); n += 64;
    memset(tx + n, 0, 4);
    return n + 4;
}
static int sw_bump(void *c, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t amount, uint64_t fee,
                   uint8_t *tx, size_t cap, size_t *len)
{
    (void)c; (void)scope;
    if (SW.locked || cap < 256) return 0;
    *len = sw_child(txid, vout, amount - fee, tx);
    return 1;
}
static int sw_verify(void *c, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    uint8_t bare[512], h[32];
    size_t bl;
    int wit;
    (void)c; (void)amount;
    if (memcmp(script, SWC->scripts[SWC->seat - 1], 34) || !gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !wit) return 0;
    gz_ch_sha256(bare, bl, h);
    return !memcmp(tx + len - 68, h, 32) && !memcmp(tx + len - 36, h, 32);
}
static int sw_observe(void *c, const uint8_t scope[32], const gz_outpoint_t *spent, const uint8_t payout[32], uint32_t tip,
                      gz_xso_server_t srv[GZ_XSO_MAX_SERVERS])
{
    uint8_t op[36];
    int s;
    (void)c; (void)scope; (void)tip;
    SW.asked++;
    if (SW.turn && gz_xs_find(N[SCRATCH].n, SWC->scope)->owed_sat != SW.owed) SW.late++;
    sw_op36(spent->txid, spent->vout, op);
    s = sw_spender(op);
    for (int i = 0; i < 3; i++) {
        srv[i].answered = 1;
        srv[i].estimate = SW.rate;
        if (s >= 0 && !SWT[s].height && memcmp(SWT[s].txid, payout, 32)) {
            srv[i].conflict = GZ_XSO_CONTEST_COMPETITOR;
            memcpy(srv[i].txid, SWT[s].txid, 32);
            srv[i].pkg_fee = SWT[s].fee;
            srv[i].pkg_vsize = 200;
            srv[i].host_commitment = 1;
        }
        if (SW.liar && i == 2) {                       /* one server makes a conflict up, and a fee 50 times too high */
            srv[i].conflict = GZ_XSO_CONTEST_COMPETITOR;
            memset(srv[i].txid, 0xee, 32);
            srv[i].pkg_fee = 50000;
            srv[i].pkg_vsize = 200;
            srv[i].estimate = SW.rate * 50;
        }
    }
    return 3;
}
static const gz_node_exit_solo_t SW_PORT = {.wallet = {.bump = sw_bump, .verify = sw_verify}, .servers = {sw_observe, NULL}};

/* ---- the node over that chain ------------------------------------------------------------------------------------- */

static struct { uint8_t txid[32]; int ok; uint8_t cls; } SWR[64];
static size_t SWR_N;

static void sw_action(void *vh, const gz_action_t *a)
{
    h_t *h = vh;
    if (SW.dead) return;
    if (a->kind == GZ_ACTION_SAVE) {
        int exits = 0;
        for (size_t k = 0; k < a->u.save.n_records; k++) exits |= (a->u.save.records[k].type >> 16) == 7u;
        if (!exits || (!SW.full && (SW.cut == 0 || --SW.cut))) return;
        SW.dead = 1;
        SW.cut_at = h->n_batches + !SW.full;           /* the save itself is kept, unless the journal is full */
    } else if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) {
        const uint8_t *p = a->u.broadcast_package.txs.data;
        size_t pl = a->u.broadcast_package.parent_len;
        uint8_t cls = 0;
        int ok = sw_offer(p, pl, p + pl, a->u.broadcast_package.txs.len - pl, &cls);
        for (int i = 0; i < 2 && SWR_N < 64; i++, SWR_N++) {
            memcpy(SWR[SWR_N].txid, i ? SW.push[SW.n_push - 1].child : SW.push[SW.n_push - 1].par, 32);
            SWR[SWR_N].ok = ok;
            SWR[SWR_N].cls = cls;
        }
    } else if (a->kind == GZ_ACTION_WATCH_OUTPOINT || a->kind == GZ_ACTION_WATCH_TX || a->kind == GZ_ACTION_UNWATCH) {
        int un = a->kind == GZ_ACTION_UNWATCH, is_tx = un ? a->u.unwatch.is_tx : a->kind == GZ_ACTION_WATCH_TX;
        gz_outpoint_t o;
        size_t k;
        memset(&o, 0, sizeof o);
        if (un) o = a->u.unwatch.what;
        else if (is_tx) memcpy(o.txid, a->u.watch_tx.txid, 32);
        else o = a->u.watch_outpoint.outpoint;
        for (k = 0; k < SWW_N; k++)
            if (SWW[k].used && SWW[k].is_tx == is_tx && SWW[k].op.vout == o.vout && !memcmp(SWW[k].op.txid, o.txid, 32)) break;
        if (un) { if (k < SWW_N) SWW[k].used = 0; return; }
        if (k == SWW_N && ++SWW_N > sizeof SWW / sizeof SWW[0]) abort();
        memset(&SWW[k], 0, sizeof SWW[k]);
        SWW[k].op = o;
        SWW[k].is_tx = is_tx;
        SWW[k].used = SWW[k].fresh = 1;
    }
}

static gz_xe_t *sw_x(void) { return gz_xs_find(N[SCRATCH].n, SWC->scope); }

/* b in the channel's state, as a payment would have left it on both commitments: in the record that counts, the engine's
 * of an active channel, else the snapshot; the other one says 0 (rev460a M-1). */
static void sw_owe(void)
{
    for (int i = 0; SW.owed != UINT64_MAX && i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &N[SCRATCH].n->chp->ch[i];
        if (!k->used) continue;
        if (SW.unbound) k->active = 0;
        k->e.p.own_state.member_balance = k->e.p.other_state.member_balance = k->active ? SW.owed : 0;
        k->snap.own_state.member_balance = k->snap.other_state.member_balance = k->active ? 0 : SW.owed;
    }
}

static void sw_feed(gz_chain_event_t c)
{
    gz_event_t ev;
    if (SW.dead) return;
    if (SW.turn) { SW.owed = SW.turn++; sw_owe(); }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = c;
    CHECK(w_event(SCRATCH, &ev) == GZ_OK);
}

static void sw_report(size_t i)
{
    gz_chain_event_t c;
    uint8_t op[36];
    const uint8_t *who = NULL;
    uint32_t h = 0, conf;
    int s;
    sw_op36(SWW[i].op.txid, SWW[i].op.vout, op);
    s = SWW[i].is_tx ? sw_by(SWW[i].op.txid) : sw_spender(op);
    if (s >= 0) { who = SWT[s].txid; h = SWT[s].height; }
    if (SWW[i].is_tx && !SW.mute && !memcmp(SWW[i].op.txid, SW.fund, 32)) h = 900;
    if (SW.faked && !SWW[i].is_tx && !memcmp(op, SW.fund, 32)) { who = SW.fake; h = SW.fake_conf ? SW.tip + 1u - SW.fake_conf : 0; }
    conf = h ? SW.tip - h + 1 : 0;
    memset(&c, 0, sizeof c);
    c.is_tx = SWW[i].is_tx;
    c.outpoint = SWW[i].op;
    c.confirmations = conf;
    c.height = h;
    if (SWW[i].is_tx) {
        memcpy(c.txid, SWW[i].op.txid, 32);
        if (conf == SWW[i].conf) return;
        c.kind = conf ? GZ_CHAIN_TX_CONFIRMED : GZ_CHAIN_TX_UNCONFIRMED;
    } else if (!who) {
        if (!SWW[i].known) return;
        c.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
        memcpy(c.txid, SWW[i].last, 32);
        SWW[i].known = 0;
    } else {
        if (SWW[i].known && !memcmp(SWW[i].last, who, 32) && SWW[i].conf == conf) return;
        c.kind = GZ_CHAIN_OUTPOINT_SPENT;
        memcpy(c.txid, who, 32);
        memcpy(SWW[i].last, who, 32);
        SWW[i].known = 1;
    }
    SWW[i].conf = conf;
    sw_feed(c);
}

static void sw_restart(void);

/* The node hears of the block: the tip, what changed on its watches, "synced", then what it asks. */
static void sw_hear(void)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_NEW_TIP;
    c.height = SW.said ? SW.said : SW.tip;
    for (int i = 0; i < 4; i++) c.block_hash[i] = (uint8_t)(SW.fork >> (8 * i));
    c.block_hash[31] = SW.said ? 2 : 1;
    sw_feed(c);
    for (size_t i = 0; i < SWW_N; i++) if (SWW[i].used && !SWW[i].fresh && !SW.dead) sw_report(i);
    c.kind = GZ_CHAIN_TIP_SYNCED;
    sw_feed(c);
    for (int again = 1; again && !SW.dead;) {
        again = 0;
        for (size_t i = 0; i < SWW_N && !SW.dead; i++) {
            gz_chain_event_t s;
            if (!SWW[i].used || !SWW[i].fresh) continue;
            SWW[i].fresh = 0;
            again = 1;
            sw_report(i);
            memset(&s, 0, sizeof s);
            s.kind = GZ_CHAIN_WATCH_SYNCED;
            s.is_tx = SWW[i].is_tx;
            s.outpoint = SWW[i].op;
            if (SWW[i].is_tx) memcpy(s.txid, SWW[i].op.txid, 32);
            s.height = c.height;
            sw_feed(s);
        }
    }
    for (size_t i = 0; i < SWR_N && !SW.dead; i++) {
        gz_chain_event_t r;
        memset(&r, 0, sizeof r);
        r.kind = GZ_CHAIN_BROADCAST_RESULT;
        memcpy(r.txid, SWR[i].txid, 32);
        r.outcome = SWR[i].ok ? GZ_BROADCAST_ACCEPTED : GZ_BROADCAST_REFUSED;
        r.refusal = SWR[i].cls;
        sw_feed(r);
    }
    SWR_N = 0;
    if (gz_node_error_status(N[SCRATCH].n) != GZ_OK) CHECK(!"the node failed");
}
static void sw_next(void) { sw_mine(); sw_hear(); }
static void sw_until(uint32_t h) { while (SW.tip < h) sw_next(); }

/* The activity ledger's oracle reads this node's journal again from its first batch. */
static void sw_ledger(void)
{
    LG_NUM[SCRATCH] = 0;
    LG_NLID[SCRATCH] = LG_NIDS[SCRATCH] = 0;
}

/* The program ends where it is, and starts again from what it saved. */
static void sw_restart(void)
{
    h_t *h = &N[SCRATCH];
    if (SW.dead)
        while (h->n_batches > SW.cut_at) {
            h_batch_t *b = &h->batches[--h->n_batches];
            for (size_t k = 0; k < b->n; k++) free((void *)(uintptr_t)b->recs[k].bytes.data);
            free(b->recs);
        }
    SW.dead = 0;
    SWW_N = SWR_N = 0;
    sw_ledger();
    ea_restart();
    sw_owe();
}

/* The node from its journal with `n` attempts, at height `tip`, the chain holding attempt `funded`'s funding. */
static void sw_begin(int n, int funded, uint32_t tip)
{
    chp_chan_t *k;
    memset(&SW, 0, sizeof SW);
    SWT_N = SWW_N = SWR_N = 0;
    SW.tip = tip;
    SW.fork = 1;
    SW.rate = 10000;
    SW.owed = UINT64_MAX;
    memset(SW.fund, SW_TAG[funded], 32);
    SW.fund_sat = SW_TREE[funded].node[0].spent_amount;
    sw_ledger();
    CHECK(op_replay(1, SW_UPTO[n], &k) == GZ_OK);
    N[SCRATCH].on_action = sw_action;
    sw_restart();                                       /* once more, with the chain listening from the start on */
    CHECK(sw_x() && sw_x()->have_plan && sw_x()->have_held && sw_x()->plan.solo && !sw_x()->started);   /* kills node-exit-d2-unplanned, node-exit-solo-unsaid */
}
static void sw_end(void)
{
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    op_replay_end();
}

/* The tree's transactions down to the member's channel output, published by the host and confirmed. */
static void sw_path(int a)
{
    const gz_tree_t *t = &SW_TREE[a];
    int way[GZ_TREE_MAX_DEPTH + 1], n = 0;
    for (int k = t->leaf_state[SWC->seat - 1]; k >= 0; k = t->node[k].parent) way[n++] = k;
    while (n-- > 0) {
        const gz_tree_node_t *d = &t->node[way[n]];
        uint8_t in[36];
        if (d->parent < 0) sw_op36(SW.fund, 0, in);
        else sw_op36(t->node[d->parent].txid, d->parent_vout, in);
        CHECK(sw_host_tx(d->txid, in, d->out_amount, d->n_out) >= 0);
        sw_mine();
    }
}
/* `fee`: the commitment's own, with its child's. */
static int sw_commitment(int a, uint64_t b, uint64_t fee)   /* the host's on the channel output: b to the member */
{
    const gz_tree_t *t = &SW_TREE[a];
    const uint32_t m = SWC->seat - 1;
    const uint64_t cap = t->node[t->leaf_state[m]].out_amount[t->chan_vout[m]];
    uint8_t in[36], id[32];
    uint64_t v[2] = {b, cap - b - fee};
    sw_op36(SW_CHAN[a], t->chan_vout[m], in);
    memset(id, 0xc0, 32);
    return sw_host_tx(id, in, v, 2);
}

/* What the member has on the chain in its own script: confirmed, unspent; how many coins in *n. Every satoshi the
 * funding held is in an unspent output or was a fee, in the chain's own count. */
static uint64_t sw_coins(int *n)
{
    uint64_t mine = 0, all = 0, sat;
    uint8_t op[36];
    int s;
    *n = 0;
    sw_op36(SW.fund, 0, op);
    if ((s = sw_spender(op)) < 0 || !SWT[s].height) all = SW.fund_sat;
    for (size_t i = 0; i < SWT_N; i++) {
        if (!SWT[i].live || !SWT[i].height) continue;
        all += SWT[i].fee;
        for (uint16_t k = 0; k < SWT[i].n_out; k++) {
            sw_op36(SWT[i].txid, k, op);
            if ((s = sw_spender(op)) >= 0 && SWT[s].height) continue;
            CHECK(sw_out(op, &sat) > 0);
            all += SWT[i].outv[k];
            if (SWT[i].own[k]) { mine += SWT[i].outv[k]; ++*n; }
        }
    }
    CHECK(all == SW.fund_sat);
    return mine;
}

/* The latest saved record of `type` with field f1's first byte v1 (f1 0: any), or NULL. */
static const gz_record_t *sw_rec(uint32_t type, uint64_t f1, uint8_t v1)
{
    const h_t *h = &N[SCRATCH];
    gz_bytes_t v;
    for (size_t b = h->n_batches; b-- > 0;)
        for (size_t k = h->batches[b].n; k-- > 0;) {
            const gz_record_t *r = &h->batches[b].recs[k];
            if (r->type == type && (!f1 || (gz_rec_find(r->bytes, f1, &v) == 1 && v.data[0] == v1))) return r;
        }
    return NULL;
}
static uint64_t sw_u64(const gz_record_t *r, uint64_t f)
{
    gz_bytes_t v = {NULL, 0};
    return r && gz_rec_find(r->bytes, f, &v) == 1 && v.len == 8 ? gz_get_u64(v.data) : UINT64_MAX;
}

static const gz_xe_held_payout_t *sw_pay(uint8_t kind)
{
    const gz_xe_t *x = sw_x();
    for (uint16_t j = 0; x && j < x->held.n; j++) if (x->held.p[j].kind == kind) return &x->held.p[j];
    CHECK(!"no such payout");
    abort();
}

/* The exit has ended as `how`, the member paid once by payout `kind`: its own output less the child's fee, the same
 * amount and the same fee as the journal's exit_spend, from which the activity ledger is written. */
static uint64_t sw_paid(uint8_t kind, uint8_t how)
{
    const gz_xe_held_payout_t *p = sw_pay(kind);
    const gz_record_t *r;
    uint8_t h = 0;
    int n = 0, t = sw_by(p->txid), c = -1;
    uint64_t got = sw_coins(&n);
    CHECK(gz_xe_has_ended(sw_x(), &h) && h == how);
    CHECK(t >= 0 && SWT[t].height > SW_E);
    CHECK(n == 1 && got <= p->own_amount);
    if (t < 0) return 0;
    CHECK(SWT[t].outv[p->own_index] == p->own_amount && SWT[t].own[p->own_index]);
    for (size_t i = 0; i < SWT_N; i++) if (SWT[i].live && SWT[i].height && !memcmp(SWT[i].in, SWT[t].txid, 32)) c = (int)i;
    CHECK(c >= 0);
    CHECK((r = sw_rec(GZ_XE_REC_SPEND, 2, GZ_XE_SPEND_PAYOUT)) != NULL && sw_u64(r, 6) == p->own_amount);
    if (got < p->own_amount) {                          /* its own child: the latest the journal holds */
        CHECK((r = sw_rec(GZ_XE_REC_SPEND, 2, GZ_XE_SPEND_BUMP)) != NULL && sw_u64(r, 6) == got);
        CHECK(c >= 0 && sw_u64(r, 8) == SWT[t].fee + SWT[c].fee && got + SWT[c].fee == p->own_amount);
    }
    return got;
}
static size_t sw_pushed(uint32_t from) { size_t n = 0; for (size_t i = 0; i < SW.n_push; i++) n += SW.push[i].tip >= from; return n; }

/* ---- the scenarios ------------------------------------------------------------------------------------------------ */

/* The quiet end date: nothing below E, one package at E, the member's whole share less its child's fee, once. */
static void sw_quiet(int port)
{
    uint64_t got;
    const gz_xe_held_payout_t *p;
    size_t n;
    sw_begin(1, 0, SW_E - 3);
    if (!port) {                                        /* a program that gives no wallet or servers yet */
        N[SCRATCH].cfg.exit_solo = NULL;
        sw_restart();
    }
    p = sw_pay(GZ_PAYOUT_DISTRIBUTION);
    CHECK(p->own_amount >= SW_SAT && !memcmp(p->spent.txid, SW.fund, 32));
    sw_hear();
    sw_until(SW_E - 1);
    CHECK(SW.n_push == 0 && !sw_x()->started);
    sw_next();
    CHECK(SW.tip == SW_E && SW.n_push == 1 && sw_x()->started && sw_x()->reason == GZ_XE_WHY_PAYOUT);
    CHECK(SW.push[0].own == port && (SW.push[0].fee > 0) == port);
    sw_until(SW_E + 1 + sw_x()->plan.c.B);
    got = sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    CHECK(got == p->own_amount - SW.push[0].fee && SW.push[0].fee <= p->own_amount / 10);
    n = SW.n_push;
    sw_restart();                                       /* ended: a start sends nothing again */
    sw_hear();
    sw_next();
    CHECK(SW.n_push == n);
    sw_end();
}

/* The host published the path before E and no commitment: the channel's own payout, channel_sat whole. */
static void sw_channel(void)
{
    uint64_t got;
    sw_begin(1, 0, SW_E - 6);
    SW.owed = 41000;
    sw_owe();
    sw_hear();
    sw_path(0);
    sw_hear();
    CHECK(sw_x()->owed_known && sw_x()->owed_sat == 41000);
    sw_until(SW_E - 1);
    CHECK(SW.n_push == 0);
    CHECK(sw_pay(GZ_PAYOUT_CHANNEL)->own_amount == SW_SAT);
    sw_until(SW_E + 1 + sw_x()->plan.c.B);
    got = sw_paid(GZ_PAYOUT_CHANNEL, GZ_XE_END_PAID_AT_END_DATE);
    CHECK(got + SW.push[SW.n_push - 1].fee == SW_SAT);
    sw_end();
}

/* Killed after each save of the exit in turn, before what follows it is sent: paid once, with one child. */
static void sw_kill(void)
{
    int cuts = 0;
    for (int at = 1; at < 40; at++) {
        int died = 0;
        size_t before;
        sw_begin(1, 0, SW_E - 1);
        SW.owed = 41000;
        sw_owe();
        sw_hear();
        SW.cut = at;
        for (int i = 0; i < 12 && SW.tip < SW_E + 8; i++) {
            sw_next();
            if (!SW.dead) continue;
            died = 1;
            before = SW.n_push;
            sw_restart();
            CHECK(sw_x()->started || !before);         /* it loads: payout_hold is this node's own; kills node-hold-refused */
            sw_hear();                                  /* the same block again */
        }
        (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
        for (size_t i = 0; i < SW.n_push; i++)          /* what went before the kill goes again: the same two */
            CHECK(!memcmp(SW.push[i].par, SW.push[0].par, 32) && !memcmp(SW.push[i].child, SW.push[0].child, 32));
        sw_end();
        if (!died) break;
        cuts++;
    }
    CHECK(cuts >= 4);                                   /* exit_started; the payout's; its confirmation; its burial */
}

/* A source that says a height far above the chain's, E passed: the exit begins, and nothing of it can be mined. At the
 * true E the payout goes, and a raise waits for the preset's blocks, not for the height that was said. */
static void sw_false_tip(int restarts)
{
    uint64_t first;
    size_t n;
    sw_begin(1, 0, SW_E - 5);
    sw_hear();
    SW.said = SW_E + 600;
    sw_hear();
    CHECK(sw_x()->started && SW.n_push > 0 && sw_by(SW.push[0].par) < 0);
    SW.said = 0;
    n = SW.n_push;
    if (restarts) sw_restart();
    sw_hear();
    sw_until(SW_E - 1);
    CHECK(SW.n_push == n);                              /* below E nothing goes */
    SW.least = UINT64_MAX;
    sw_next();
    CHECK(sw_by(SW.push[SW.n_push - 1].par) >= 0);
    first = SW.push[SW.n_push - 1].fee;
    SW.rate = 30000;
    sw_until(SW_E + 5);
    CHECK(SW.push[SW.n_push - 1].fee > first);          /* kills node-sign-tip-kept */
    SW.least = 0;
    sw_until(SW_E + 7 + sw_x()->plan.c.B);
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
}

/* A source that says a made-up transaction spends the funding output, one block deep, then not; and a fee server that
 * makes a conflict up at every block. The payout is sent all the same, at the ordinary fee. */
static void sw_false_tx(void)
{
    uint64_t got;
    sw_begin(1, 0, SW_E - 2);
    SW.liar = 1;
    sw_hear();
    memset(SW.fake, 0xfa, 32);
    SW.faked = 1;
    SW.fake_conf = 0;
    sw_next();
    sw_next();                                          /* at E: named in a mempool */
    SW.fake_conf = 1;
    SW.fork++;
    sw_hear();
    SW.least = UINT64_MAX;
    SW.fake_conf = 2;
    sw_next();
    CHECK(!sw_x()->ended);                              /* less than B deep */
    SW.faked = 0;
    SW.least = 0;
    sw_until(SW_E + 5 + sw_x()->plan.c.B);
    got = sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    CHECK(sw_pay(GZ_PAYOUT_DISTRIBUTION)->own_amount - got <= 5000);
    sw_end();
}

/* The payout is confirmed at E + 1, then the chain goes back below E: sent again at the new E, paid once. */
static void sw_across_e(int keep, int restarts)
{
    sw_begin(1, 0, SW_E - 1);
    sw_hear();
    sw_until(SW_E + 2);
    CHECK(SWT[sw_by(sw_pay(GZ_PAYOUT_DISTRIBUTION)->txid)].height == SW_E + 1 && !sw_x()->ended);
    sw_reorg(SW_E - 3, keep);
    if (restarts) sw_restart();
    sw_hear();
    sw_until(SW_E + 2 + sw_x()->plan.c.B);
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
}

/* The journal takes no save: nothing goes that is not on record, start after start; with room again, paid once. */
static void sw_full(void)
{
    sw_begin(1, 0, SW_E - 1);
    sw_hear();
    SW.full = 1;
    for (int i = 0; i < 3; i++) {
        sw_next();
        CHECK(SW.dead && SW.n_push == 0);
        sw_restart();
        CHECK(!sw_x()->started);
    }
    SW.full = 0;
    sw_until(SW_E + 4 + sw_x()->plan.c.B);
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
    /* full only once the payout and its child are on record: they go again at every block, and need no save */
    sw_begin(1, 0, SW_E - 1);
    sw_hear();
    SW.least = UINT64_MAX;
    sw_next();
    CHECK(SW.n_push == 1);
    SW.full = 1;
    sw_restart();
    sw_next();
    CHECK(!SW.dead && SW.n_push >= 2 && SW.n_push <= 3);   /* in the block after a start the payout can go twice (6.4a) */
    for (size_t i = 1; i < SW.n_push; i++) CHECK(!memcmp(SW.push[0].par, SW.push[i].par, 32) && !memcmp(SW.push[0].child, SW.push[i].child, 32));
    SW.full = 0;
    SW.least = 0;
    sw_until(SW_E + 4 + sw_x()->plan.c.B);
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
}

/* Locked at E: the payout goes with its anchor-only child; unlocked later, its own child raises it. */
static void sw_locked(int unlock)
{
    uint64_t got;
    sw_begin(1, 0, SW_E - 1);
    SW.locked = 1;
    sw_hear();
    SW.least = unlock ? 1000 : 0;
    sw_next();
    CHECK(SW.n_push == 1 && !SW.push[0].own);
    if (unlock) {
        sw_until(SW_E + 2);
        SW.locked = 0;
        sw_until(SW_E + 6);
    }
    sw_until(SW_E + 8 + sw_x()->plan.c.B);
    got = sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    CHECK((got == sw_pay(GZ_PAYOUT_DISTRIBUTION)->own_amount) == !unlock);
    sw_end();
}

/* Two attempts of the lobby completed; the chain holds one's funding. Its exit runs, with its own payouts, and b of its
 * own channel only. `turned`: the source first says the other one's funding is buried, and that exit has begun. */
static void sw_attempts(int funded, int turned, int restarts)
{
    uint8_t other[32];
    sw_begin(2, funded, SW_E - 2);
    SW.owed = 41000;
    sw_owe();
    memcpy(other, SW.fund, 32);
    if (turned) memset(SW.fund, SW_TAG[!funded], 32);
    sw_hear();
    if (turned) {
        SW.least = UINT64_MAX;
        sw_until(SW_E + 1);
        CHECK(sw_x()->started && !memcmp(sw_x()->plan.funding.txid, SW.fund, 32) && SW.n_push > 0);
        CHECK(sw_x()->owed_known == (funded == 1));     /* attempt 0's channel is the one opened */
        SW.least = 0;
        memcpy(SW.fund, other, 32);
        SWT_N = 0;                                      /* that funding was never there */
        SW.fork++;
        if (restarts) sw_restart();
        sw_hear();
        sw_next();
    }
    sw_until(SW_E + 6 + sw_x()->plan.c.B);
    CHECK(!memcmp(sw_x()->plan.funding.txid, SW.fund, 32) && !memcmp(sw_x()->held.funding.txid, SW.fund, 32));
    CHECK(sw_x()->owed_known == (funded == 0) && (funded || sw_x()->owed_sat == 41000));   /* kills node-owed-vout-only */
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
}

/* No word of either funding, and the first attempt Dead, its channel over: at E the other's exit starts, no question
 * whose. The channel is named by its own output, which for the third seat is not output 0. */
static void sw_dead_attempt(void)
{
    sw_begin(2, 1, SW_E - 2);
    SW.mute = 1;
    sw_hear();
    ea_report(SWC, GZ_FUND_R_DEAD, 0);
    /* this channel was opened by command, not inside its round (P5's), so the report does not find it: its place is
     * marked over by hand, as gz_op_gone leaves one */
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (N[SCRATCH].n->chp->idx[i].used && !memcmp(N[SCRATCH].n->chp->idx[i].channel_id, SW_ID, 32)) N[SCRATCH].n->chp->idx[i].state = 3;
    sw_until(SW_E);
    CHECK(sw_x()->started && sw_x()->plan.funding.txid[0] == SW_TAG[1] && SW.n_push > 0);   /* kills solo-over-output-zero too */
    sw_until(SW_E + 1 + sw_x()->plan.c.B);
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
}

/* The host's latest state on chain by E: the walk ends as forced by the host, at exactly b, and sends nothing. */
static void sw_forced(uint64_t b)
{
    uint8_t how = 0;
    int n, c;
    sw_begin(1, 0, SW_E - 8);
    SW.owed = b;
    sw_owe();
    sw_hear();
    sw_path(0);
    CHECK((c = sw_commitment(0, b, 700)) >= 0);
    sw_next();
    CHECK(SWT[c].height && SWT[c].height <= SW_E);
    sw_until(SW_E + 1);
    CHECK(gz_xe_has_ended(sw_x(), &how) && how == GZ_XE_END_FORCED_BY_HOST && SW.n_push == 0);
    CHECK(sw_x()->owed_known && sw_x()->owed_sat == b && SWT[c].outv[0] == b);
    (void)sw_coins(&n);
    sw_end();
}

/* D-solo4b-17: a child signed while b was small; the node starts again with b close to the whole output and the host's
 * commitment, which pays it, in the mempool. The first block after the start already knows b: nothing goes that would
 * leave the member less than the commitment does. */
static void sw_told_first(void)
{
    const uint64_t b = SW_SAT - 1000;
    uint64_t high = 0;
    size_t from;
    int c;
    sw_begin(1, 0, SW_E - 6);
    SW.owed = 100;
    sw_owe();
    sw_hear();
    sw_path(0);
    SW.rate = 80000;
    SW.least = UINT64_MAX;
    sw_hear();
    sw_until(SW_E);
    for (size_t i = 0; i < SW.n_push; i++) if (SW.push[i].fee > high) high = SW.push[i].fee;
    CHECK(high > 1000);                                 /* the child held: more than the host's commitment leaves */
    sw_reorg(SW.tip, 0);
    for (size_t i = 0; i < SWT_N; i++) if (SWT[i].live && !SWT[i].height) SWT[i].live = 0;
    SW.owed = b;
    CHECK((c = sw_commitment(0, b, 700)) >= 0);
    sw_restart();
    CHECK(!sw_x()->owed_known);
    from = SW.n_push;
    sw_hear();
    CHECK(sw_x()->owed_known && sw_x()->owed_sat == b);     /* kills node-owed-not-told: with b untold nothing is bid either */
    for (int i = 0; i < 4; i++) sw_next();
    for (size_t i = from; i < SW.n_push; i++) CHECK(SW_SAT - SW.push[i].fee >= b);
    CHECK(sw_pushed(SW_E) > 0);
    sw_end();
}

/* The same race with a channel the signer did not bind at the start (or parked for a later attempt): b stands in its
 * snapshot alone, and the wallet bids no more than the output less b against the commitment that pays b (rev460a M-1,
 * rev460b L2). */
static void sw_race_unbound(void)
{
    const uint64_t b = SW_SAT - 1000;
    int c;
    sw_begin(1, 0, SW_E - 6);
    SW.unbound = 1;
    SW.owed = b;
    sw_owe();
    sw_hear();
    sw_path(0);
    SW.rate = 80000;
    sw_until(SW_E - 1);
    CHECK((c = sw_commitment(0, b, 700)) >= 0);
    SW.least = UINT64_MAX;
    sw_hear();
    for (int i = 0; i < 5; i++) {
        sw_next();
        if (c >= 0 && SWT[c].live && SWT[c].height) break;
    }
    CHECK(sw_x()->owed_known && sw_x()->owed_sat == b);                /* kills node-owed-inactive-reads-engine */
    for (size_t i = 0; i < SW.n_push; i++) CHECK(SW_SAT - SW.push[i].fee >= b);
    CHECK(c >= 0 && SWT[c].live && SWT[c].height);                     /* never bid away: it pays the member all it has; kills node-owed-inactive-reads-engine */
    sw_end();
}

/* The host's old commitment, a payment of the host's to the member (payment.md 15a) still on the latest states, and the
 * walk, all on one channel output. The payout went at E with the wallet's own child, not mined; the old commitment is in
 * the next block, is reorganised out across E and, with `keep`, waits in a mempool again. The penalties go out at every
 * tip all along (channel.md 10.3b rule 8), none of them on the channel output; the walk leaves that output alone while it
 * is spent, and sends the payout again once it is not. Against the old commitment the child it holds goes only while it
 * leaves the member its balance and the payment on its way to it. Where the old commitment wins, a penalty is mined and
 * buried, and the member holds all of the channel but the fees.
 * By hand here: the payment stands in both states in memory, no payment engine or journal knows it, so there is no
 * restart; the penalties are bk_rung's, their bytes not judged by the chain. With payments (P6) the same case is to run
 * with a payment the engine made, and a restart between the reorganisation and E. */
static struct { size_t pen, other; uint8_t revoked[32], chan[36]; } SWB;
static void sw_breach_action(void *vh, const gz_action_t *a)
{
    if (a->kind == GZ_ACTION_BROADCAST) {
        const uint8_t *b = a->u.broadcast.tx.data;
        CHECK(a->u.broadcast.tx.len > 48);
        if (a->u.broadcast.tx.len > 48 && !memcmp(b + 7, SWB.revoked, 32)) SWB.pen++;
        else SWB.other++;
    }
    sw_action(vh, a);
}
static void sw_breach(uint64_t b, int keep)
{
    static gz_ch_penalty_signed_t pen[GZ_CH_LADDER_RUNGS];
    const uint64_t flight = 600;
    const int small = b < SW_SAT / 2;
    const gz_tree_t *t = &SW_TREE[0];
    const uint32_t m = SWC->seat - 1;
    uint64_t v[2] = {SW_SAT - 100 - 700, 100};                         /* the host's side, and the member's old balance */
    uint8_t in[36];
    int coins = 0;
    chp_chan_t *k = NULL;
    uint64_t held;
    size_t was, n;
    int c;
    sw_begin(1, 0, SW_E - 6);
    N[SCRATCH].on_action = sw_breach_action;
    SW.owed = b;
    sw_owe();
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) if (N[SCRATCH].n->chp->ch[i].used) k = &N[SCRATCH].n->chp->ch[i];
    CHECK(k != NULL && k->active);
    if (!k) { sw_end(); return; }
    for (int i = 0; i < 2; i++) {
        gz_ch_state_t *s = i ? &k->e.p.other_state : &k->e.p.own_state;
        s->n_htlcs = 1;
        s->htlcs[0].amount = flight;
        s->htlcs[0].cltv_expiry = SW_E + 2000;
        s->htlcs[0].offered_by_host = 1;
    }
    memset(&SWB, 0, sizeof SWB);
    memset(SWB.revoked, 0xb7, 32);
    sw_op36(SW_CHAN[0], t->chan_vout[m], SWB.chan);
    for (uint32_t r = 0; r < GZ_CH_LADDER_RUNGS; r++) bk_rung(&pen[r], 0, 0, SWB.revoked, 0, r, 297);
    CHECK(gz_chw_add(k->file, 0, pen, GZ_CH_LADDER_RUNGS) == GZ_CHW_OK);
    sw_hear();
    sw_path(0);
    SW.rate = 80000;
    SW.least = UINT64_MAX;
    sw_until(SW_E);
    CHECK(sw_x()->owed_known && sw_x()->owed_sat == b + flight && SWB.pen == 0);
    CHECK(SW.n_push == 1 && SW.push[0].own);
    held = SW.push[0].fee;
    /* the first bid, before any race, is bounded by the wallet's own fee limit (10,000 sat), not by b: so at b = 90,000 the
     * payment on its way decides. With another limit this fails, and the scene needs another b */
    CHECK(held <= SW_SAT - 90000 && held > SW_SAT - 90000 - flight);
    CHECK((c = sw_host_tx(SWB.revoked, SWB.chan, v, 2)) >= 0);
    sw_next();                                                         /* the old commitment is in this block */
    CHECK(c >= 0 && SWT[c].height == SW_E + 1 && k->n_breach == 1 && SWB.pen >= GZ_CH_LADDER_RUNGS && SW.n_push == 1);
    for (int i = 0; i < 6; i++) {                                      /* E - 1, reorganised; then E and four more, empty */
        was = SWB.pen;
        n = SW.n_push;
        if (!i) sw_reorg(SW_E - 1, keep);
        else SW.tip++, SW.fork++;
        sw_hear();
        CHECK(SWB.pen >= was + GZ_CH_LADDER_RUNGS);                    /* sent again at this tip */
        CHECK((SW.n_push > n) == (i > 0));                             /* the payout from E on, and not before */
    }
    CHECK(sw_x()->started && !sw_x()->ended);
    for (n = 0; n < SW.n_push; n++) {
        CHECK(!memcmp(SW.push[n].par, sw_pay(GZ_PAYOUT_CHANNEL)->txid, 32));
        CHECK(SW.push[n].fee == (n && keep && !small ? 0 : held));     /* kills node-owed-no-flight-both */
    }
    SW.least = 0;
    for (uint32_t i = 0; i < 2u + sw_x()->plan.c.B; i++) {
        was = SWB.pen;
        sw_next();
        CHECK(SWB.pen >= was + GZ_CH_LADDER_RUNGS);                    /* the walk's end is not the channel's */
    }
    CHECK(k->n_breach == 1 && SWB.other == 0);
    if (small || !keep) {                                              /* the payout won: paid once, by it alone */
        (void)sw_paid(GZ_PAYOUT_CHANNEL, GZ_XE_END_PAID_AT_END_DATE);
        CHECK(!SWT[c].live);
    } else {                                                           /* not bid away: the penalties answer it */
        uint8_t how = 0;
        CHECK(SWT[c].live && SWT[c].height && gz_xe_has_ended(sw_x(), &how) && how == GZ_XE_END_HOST_AFTER_END);
        SWT[c].own[1] = 1;                                             /* its old balance, 100 */
        v[0] = SWT[c].outv[0] - pen[0].fee;
        sw_op36(SWB.revoked, 0, in);
        CHECK((c = sw_host_tx(pen[0].txid, in, v, 1)) >= 0);           /* a penalty takes the host's side */
        if (c >= 0) SWT[c].own[0] = 1;
        for (uint32_t i = 0; i < 2u + sw_x()->plan.c.B; i++) sw_next();
        CHECK(c >= 0 && SWT[c].live && SWT[c].height);
        CHECK(sw_coins(&coins) == SW_SAT - 700 - pen[0].fee && coins == 2 && SW_SAT - 700 - pen[0].fee > b + flight);
    }
    sw_end();
}

/* The person's fee help setting reaches the walk: in a dear market Low stays under its own limits (5,000 sat, 20 sat/vB)
 * where the default bids more (rev460b L3). */
static void sw_setting(void)
{
    static const gz_xso_setting_t low = {.preset = GZ_XSO_LOW};
    static gz_node_exit_solo_t port;
    uint64_t fee[2];
    for (int i = 0; i < 2; i++) {
        port = SW_PORT;
        port.setting = i ? &low : NULL;
        CT_XSOLO = &port;
        sw_begin(1, 0, SW_E - 1);
        SW.rate = 45000;
        sw_hear();
        sw_next();
        CHECK(SW.n_push == 1 && SW.push[0].own);
        fee[i] = SW.push[0].fee;
        sw_until(SW_E + 2 + sw_x()->plan.c.B);
        (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
        sw_end();
        CT_XSOLO = &SW_PORT;
    }
    CHECK(fee[1] > 0 && fee[1] <= 5000 && fee[1] < fee[0]);            /* kills node-setting-dropped */
}

/* b as it is when the walk decides, not as it was at the event before: it changes before every event. */
static void sw_told_before(void)
{
    sw_begin(1, 0, SW_E - 6);
    SW.owed = 41000;
    sw_owe();
    sw_hear();
    sw_path(0);
    sw_until(SW_E - 1);
    SW.turn = 52000;
    SW.asked = 0;
    sw_next();
    CHECK(SW.n_push > 0 && SW.asked > 0 && SW.owed > 52000);
    CHECK(SW.late == 0);                                               /* kills node-owed-told-after */
    sw_end();
}

/* A channel that came with a backup counts as all its output holds (row 46, D-fix464-1). At E nothing else spends the channel
 * output: the payout goes with the wallet's own child, restored or not. `race` 0: and is mined. `race` 1: it is not, and a
 * commitment of the host's takes its place in the mempools. Not restored, the child signed before the race goes into it, and
 * the person may choose a higher fee; restored, the payout is pushed with its anchor-only child and the person is refused,
 * whatever the saved balance says: the cost D-fix464-1 names. */
static void sw_restored(int race, int restored)
{
    gz_xso_preview_t pv;
    uint64_t got;
    size_t n;
    int c;
    sw_begin(1, 0, SW_E - 6);
    SW.owed = 41000;
    N[SCRATCH].restored = restored;
    sw_restart();
    N[SCRATCH].restored = 0;
    sw_hear();
    sw_path(0);
    sw_until(SW_E - 1);
    CHECK(SW.n_push == 0 && sw_x()->owed_known);
    CHECK(sw_x()->owed_sat == (restored ? sw_x()->plan.node[sw_x()->plan.n_nodes - 1].chan_amount : 41000u));
    if (race) SW.least = UINT64_MAX;
    sw_next();
    CHECK(SW.n_push == 1 && SW.push[0].own && !memcmp(SW.push[0].par, sw_pay(GZ_PAYOUT_CHANNEL)->txid, 32));
    if (race) {
        for (size_t i = 0; i < SWT_N; i++) if (SWT[i].live && !SWT[i].height) SWT[i].live = 0;
        CHECK((c = sw_commitment(0, 41000, 20000)) >= 0);
        SWT[c].lock = SW.tip;                           /* as the payout: no miner takes it, and the race goes on */
        for (int i = 0; i < 4; i++) {
            n = SW.n_push;
            sw_next();
            CHECK(SWT[c].live && !SWT[c].height && SW.n_push > n);
            for (; n < SW.n_push; n++) CHECK(SW.push[n].own == !restored);                       /* kills node-owed-restored */
            CHECK(gz_xe_solo_preview(sw_x(), &pv) == GZ_XSO_OK && pv.has_y && pv.y <= pv.limit);
            CHECK(pv.possible == !restored);                                                     /* kills node-owed-restored */
        }
    } else {
        sw_until(SW_E + 1 + sw_x()->plan.c.B);
        got = sw_paid(GZ_PAYOUT_CHANNEL, GZ_XE_END_PAID_AT_END_DATE);
        CHECK(got + SW.push[SW.n_push - 1].fee == SW_SAT);
    }
    sw_end();
}

/* A channel whose record cannot be read counts as the whole output, never as unknown or more; both sides' states and
 * what is in flight count, the higher. */
static void sw_owed_number(void)
{
    gz_outpoint_t op;
    uint64_t sat = 7;
    int has = 0;
    chp_chan_t *k = NULL;
    gz_che_persist_t *s;
    const uint8_t *scope = SWC->scope;
    const gz_node_t *n;
    sw_begin(1, 0, SW_E - 3);
    n = N[SCRATCH].n;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) if (n->chp->ch[i].used) k = &N[SCRATCH].n->chp->ch[i];
    CHECK(k != NULL);
    if (!k) { sw_end(); return; }
    s = k->active ? &k->e.p : &k->snap;
    memcpy(op.txid, k->chan_txid, 32);
    op.vout = k->chan_vout;
    CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 0);
    gz_c_channel_state(n, scope, &has, &sat);
    CHECK(has == 1 && sat == 0);
    s->own_state.member_balance = 300;
    s->other_state.member_balance = 500;
    CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 500);        /* kills node-owed-own-only */
    s->own_state.member_balance = 900;
    CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 900);        /* kills node-owed-other-only */
    gz_c_channel_state(n, scope, &has, &sat);
    CHECK(has == 1 && sat == 900);                                     /* kills node-state-constant */
    s->own_state.n_htlcs = 2;
    s->own_state.htlcs[0].amount = 40;
    s->own_state.htlcs[1].amount = 2;
    CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 942);        /* kills node-owed-no-flight-own */
    s->own_state.n_htlcs = 0;
    s->other_state.n_htlcs = 1;
    s->other_state.htlcs[0].amount = 600;
    CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 1100);       /* kills node-owed-no-flight-other */
    s->other_state.n_htlcs = 0;
    s->other_state.member_balance = 500;
    s->own_state.member_balance = 300;
    s->prev_state.member_balance = 1500;                               /* the host's commitment before its latest */
    s->prev_state.n_htlcs = 1;
    s->prev_state.htlcs[0].amount = 60;
    {
        const uint64_t was_n = s->other_n, was_r = s->other_revoked;
        static const struct { uint64_t n, revoked, want; } t[] = {
            {1, GZ_CHE_NONE, 1560}, {2, 0, 1560}, {9, 7, 1560},        /* not revoked: the host can still send it; kills node-owed-no-prev, node-owed-no-flight-prev */
            {2, 1, 500}, {9, 8, 500}, {1, 0, 500},                     /* revoked: it costs the host everything; kills node-owed-prev-revoked */
            {0, GZ_CHE_NONE, 500}, {GZ_CHE_NONE, GZ_CHE_NONE, 500},    /* there is none before the first; kills node-owed-prev-none */
        };
        for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
            s->other_n = t[i].n;
            s->other_revoked = t[i].revoked;
            CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == t[i].want);
        }
        s->other_n = was_n;
        s->other_revoked = was_r;
    }
    s->prev_state.member_balance = 0;
    s->prev_state.n_htlcs = 0;
    {   /* not active: the snapshot, whatever the engine's memory holds */
        const uint8_t was = (uint8_t)k->active, had = (uint8_t)k->have_snap;
        const uint64_t a = k->snap.own_state.member_balance, b = k->snap.other_state.member_balance;
        const uint64_t ea = k->e.p.own_state.member_balance, eb = k->e.p.other_state.member_balance;
        k->snap.own_state.member_balance = 600;
        k->snap.other_state.member_balance = 700;
        k->e.p.own_state.member_balance = k->e.p.other_state.member_balance = 0;
        k->active = 0;
        k->have_snap = 1;
        CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 700);    /* kills node-owed-inactive-reads-engine */
        k->active = was;
        k->have_snap = had;
        k->snap.own_state.member_balance = a;
        k->snap.other_state.member_balance = b;
        k->e.p.own_state.member_balance = ea;
        k->e.p.other_state.member_balance = eb;
    }
    {   /* two channels of the member in this factory: with no output named, what both pay it (rev460d N1) */
        chp_chan_t *f = NULL, *was = malloc(sizeof *was);
        for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !f; i++)
            if (!N[SCRATCH].n->chp->ch[i].used) f = &N[SCRATCH].n->chp->ch[i];
        CHECK(f != NULL && was != NULL);
        if (f && was) {
            *was = *f;
            memset(f, 0, sizeof *f);
            f->used = f->have_snap = 1;
            f->role = GZ_CH_SIDE_MEMBER;
            memcpy(f->scope, scope, 32);
            memcpy(f->chan_txid, k->chan_txid, 32);
            f->chan_vout = k->chan_vout ^ 1u;
            f->snap.other_n = GZ_CHE_NONE;
            f->snap.own_state.member_balance = 250;
            CHECK(gz_chp_owed(n, scope, NULL, &sat) == 2 && sat == 750);   /* kills node-owed-not-summed */
            CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == 500);
            f->snap.own_state.member_balance = UINT64_MAX;
            CHECK(gz_chp_owed(n, scope, NULL, &sat) == 2 && sat == UINT64_MAX);
            *f = *was;
        }
        free(was);
    }
    op.vout ^= 1;                                                      /* the neighbour's output */
    CHECK(gz_chp_owed(n, scope, &op, &sat) == 0 && sat == 0);          /* kills node-owed-any-output */
    op.vout ^= 1;
    s->own_state.member_balance = UINT64_MAX;
    sw_hear();
    CHECK(sw_x()->owed_known && sw_x()->owed_sat == sw_x()->plan.node[sw_x()->plan.n_nodes - 1].chan_amount);   /* kills node-owed-uncapped */
    s->own_state.member_balance = 0;
    {   /* exit memory too small for the walk: a solo set is not acked, a leaf pair's is the record alone, as before */
        gz_xe_held_t *h = malloc(sizeof *h);
        size_t was = N[SCRATCH].n->xs_att_cap;
        CHECK(h != NULL);
        if (h) {
            *h = sw_x()->held;
            N[SCRATCH].n->xs_att_cap = 0;
            CHECK(h->leaf_len == 0 && gz_xs_hold_attempt(N[SCRATCH].n, h) == 0);   /* kills node-solo-no-walk */
            h->leaf_len = 1;
            CHECK(gz_xs_hold_attempt(N[SCRATCH].n, h) == 1);
            N[SCRATCH].n->xs_att_cap = was;
        }
        free(h);
    }
    {   /* payout_hold is a member's record: at a host, whose engine has no walk and would pass it over, it is damage */
        uint8_t buf[64];
        size_t len = 0;
        gz_record_t r = {GZ_XSO_REC_HOLD, {buf, 0}};
        gz_batch_id_t at = {1, 1};
        void *was = N[SCRATCH].n->xh;
        gz_xe_t *x = sw_x();
        gz_xe_solo_t *walk = x->solo;
        CHECK(gz_rec_put(buf, sizeof buf, &len, 0, scope, 32) == GZ_OK);
        r.bytes.len = len;
        x->solo = NULL;
        CHECK(gz_xe_load(x, &r, at) == GZ_OK);
        N[SCRATCH].n->xh = (void *)N[SCRATCH].n->xs_mem;
        CHECK(gz_xs_load(N[SCRATCH].n, &r, at) == GZ_ERR_CORRUPT);     /* kills node-hold-at-host */
        N[SCRATCH].n->xh = was;
        x->solo = walk;
    }
    {
        uint8_t was = (uint8_t)k->active;
        int had = (int)k->have_snap;
        k->active = 0;
        k->have_snap = 0;
        CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == UINT64_MAX);   /* kills node-owed-unread-zero */
        k->active = was;
        k->have_snap = had;
    }
    /* the same journal come back from a backup, and a later start that no longer says so: what the record says may be old, so
     * the walk counts all its output holds and bids nothing. Kills node-owed-restored. */
    for (int i = 0; i < 2; i++) {
        N[SCRATCH].restored = i == 0;
        sw_restart();
        sw_hear();
        n = N[SCRATCH].n;
        CHECK(sw_x()->owed_known && sw_x()->owed_sat == sw_x()->plan.node[sw_x()->plan.n_nodes - 1].chan_amount);
        CHECK(gz_chp_owed(n, scope, &op, &sat) == 1 && sat == UINT64_MAX);
        gz_c_channel_state(n, scope, &has, &sat);
        CHECK(has == 1 && sat == 0);                                   /* the other readers: as the record has it */
    }
    N[SCRATCH].restored = 0;
    sw_end();
}

/* The end date's window, one for the exit, the channel and the host (D-enddatewalk-1): the exit plan's own number of
 * steps and E, the channel's saved date, the payment engine's, and the arithmetic of exit.md 4.4a by hand. */
static void sw_window(void)
{
    const uint32_t m = SWC->seat - 1u;
    gz_xf_consts_t c;
    uint32_t notice, spare, force = 0, stop = 0;
    const gz_xe_t *x;
    const chp_chan_t *k = NULL;
    sw_begin(1, 0, SW_E - 50);
    x = sw_x();
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) if (N[SCRATCH].n->chp->ch[i].used) k = &N[SCRATCH].n->chp->ch[i];
    CHECK(k && x->plan.end_height == SW_E && x->plan.n_steps == SWC->prm->depth[m]);
    gz_xf_consts_signet(&c, GZ_TREE_LSTOCK_DEFAULT);
    /* n = d + 1: the path's missing steps and the commitment itself (the function adds the commitment's) */
    CHECK(gz_xf_dates(x->plan.end_height, (uint8_t)x->plan.n_steps, &c, &notice, &spare, &force, &stop) == GZ_XF_OK);
    CHECK(k && force == k->ct.force_by && force == SW_E - 2u - (SWC->prm->depth[m] + 1u) * 6u - 8u);
    CHECK(k && stop == k->ct.stop_credit && N[SCRATCH].n->chp->pay.cfg.ch[k - N[SCRATCH].n->chp->ch].host_force_by == force);
    sw_end();
}

/* Leaving early is not offered for a solo tree, by the person's command or the failed gate: said, and nothing begins. */
static void sw_no_leave(void)
{
    size_t mark;
    sw_begin(1, 0, SW_E - 9);
    sw_hear();
    mark = h_mark(&N[SCRATCH]);
    CHECK(ea_leave_cmd(SWC) == -1 && h_said(&N[SCRATCH], mark, "result 409 not_tree_half"));   /* kills node-solo-leaves */
    CHECK(gz_xs_gate_failed(N[SCRATCH].n, SWC->scope) == 1);
    mark = h_mark(&N[SCRATCH]);
    sw_next();
    CHECK(h_said(&N[SCRATCH], mark, "gate-failed-waits-end-date") && !sw_x()->started);         /* kills node-solo-gate-leaves */
    mark = h_mark(&N[SCRATCH]);
    sw_next();
    CHECK(!h_said(&N[SCRATCH], mark, "gate-failed") && !sw_x()->started && SW.n_push == 0);
    sw_until(SW_E + 1 + sw_x()->plan.c.B);
    (void)sw_paid(GZ_PAYOUT_DISTRIBUTION, GZ_XE_END_DISTRIBUTION);
    sw_end();
}

/* ---- the world ---------------------------------------------------------------------------------------------------- */

static void sw_body(const ct_world_t *w)
{
    gz_outpoint_t fo;
    uint32_t vout = 0;
    uint64_t amount = 0;
    SWC = w;
    if (!sc_setup(w)) return;
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
    N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
    CT_XMEM = calloc(1, gz_node_exit_size());
    CT_XSOLO = &SW_PORT;
    CHECK(gz_xs_init(N[1].n) == GZ_OK);
    N[1].n->xs_att_cap = GZ_NODE_MAX_CHANNELS;
    CHECK(gz_tree_solo_channel(&ZD_T, w->seat - 1u, SW_CHAN[0], &vout, &amount) == 1);
    sc_id(SW_CHAN[0], vout, CT_ID);
    memcpy(SW_ID, CT_ID, 32);
    memcpy(fo.txid, w->r->def.funding_txid, 32);
    fo.vout = w->r->def.funding_vout;
    CHECK(ct_reserve(0, w, 0, &CT_C[0]) == 200 && ct_reserve(1, w, w->prm->depth[w->seat - 1u], &CT_C[1]) == 200);
    CHECK(ct_open(1, w, &fo) == 200 && ct_open(0, w, &fo) == 200);
    for (int i = 0; i < 12; i++) w_turn();
    CHECK(ct_chan(1) && ct_chan(1)->active && ct_chan(1)->e.p.own_n == 0 && ct_chan(0)->e.p.own_n == 0);
    OP_HR = *op_round(0);
    OP_MR = *op_round(1);
    for (int a = 0; a < 2; a++) {
        if (a) op_next(w, SW_TAG[a]);
        SW_TREE[a] = ZD_T;
        CHECK(gz_tree_solo_channel(&ZD_T, w->seat - 1u, SW_CHAN[a], &vout, &amount) == 1);
        CHECK(op_complete(w, 1) == 1);
        SW_UPTO[a + 1] = N[1].n_batches;
        CHECK(op_att(1, SW_TAG[a]) != NULL);
        if (op_att(1, SW_TAG[a])) SW_HELD[a] = op_att(1, SW_TAG[a])->held;
    }
    sw_quiet(1);
    sw_quiet(0);
    sw_channel();
    sw_window();
    sw_owed_number();
    sw_forced(41000);
    sw_told_first();
    sw_race_unbound();
    sw_told_before();
    for (int i = 1; i < 4; i++) sw_restored(i >> 1, i & 1);
    for (int i = 0; i < 4; i++) sw_breach(i & 1 ? 90000 : 41000, i >> 1);
    sw_no_leave();
    sw_dead_attempt();
    if (w->seat == 2) {                                 /* the rest does not depend on the seat: once */
        sw_forced(0);
        sw_kill();
        for (int i = 0; i < 2; i++) sw_false_tip(i);
        sw_false_tx();
        for (int i = 0; i < 4; i++) sw_across_e(i & 1, i >> 1);
        sw_full();
        for (int i = 0; i < 2; i++) sw_locked(i);
        sw_setting();
        for (int i = 0; i < 2; i++) sw_attempts(i, 0, 0);
        for (int i = 0; i < 4; i++) sw_attempts(i & 1, 1, i >> 1);
    }
    CT_XSOLO = NULL;
    free(CT_XMEM);
    CT_XMEM = NULL;
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = N[1].n->xs_mem = NULL;
    N[1].n->xs_cap = N[1].n->xs_att_cap = 0;
    memset(N[1].n->xs_used, 0, sizeof N[1].n->xs_used);
}

/* ---- a whole factory that agrees with itself and not with the frozen terms (SOLO-SWITCHES.md row 33) ------------- */

/* The member's round again, whole: the tree, payouts and signatures of a proposal built by the terms `o`; then `field`
 * of the saved proposal alone moved (1 the fee rate, 2 the fixed levels, 3 the funding amount; 0 none). */
static void sw_terms_round(const ct_world_t *w, const gz_terms_outer_t *o, int field)
{
    gz_sign_round_t *r = op_round(1);
    gz_tree_params_t prm;
    gz_tree_proposal_t pr = *w->pr;
    gz_rmsg_propose_in_t in = *w->in;
    gz_rmsg_wr_t wr;
    uint8_t sig[64];
    size_t h, k;
    CHECK(gz_tree_params_solo(o, 3, &prm) == GZ_TREE_P_OK);
    zd_solo_propose(&pr, &prm, w->di->crypto, pr.participants, w->scripts, o);
    memset(r->have_final, 0, sizeof r->have_final);
    r->def.funding_amount = pr.funding_amount;
    r->def.n_items = (uint16_t)zd_items(r, w->scripts);
    CHECK(r->def.n_items == ZD_T.n_nodes + ZD_PS.n);
    op_finals(w);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    if (field == 1) pr.tree_feerate++;
    if (field == 2) pr.fixed_levels++;
    if (field == 3) pr.funding_amount++;
    in.p = &pr;
    in.distribution = pr.distribution;
    in.distribution_len = pr.distribution_len;
    h = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, w->scope);
    k = gz_rmsg_propose_encode(&in, r->proposal + h, sizeof r->proposal - h);
    CHECK(h > 0 && k > 0);
    memset(sig, 0x14, 64);
    gz_rmsg_wr_init(&wr, r->proposal + h + k, sizeof r->proposal - h - k);
    gz_rmsg_put(&wr, GZ_RMSG_SIG_TYPE, sig, 64);
    r->proposal_len = (uint32_t)(h + k + wr.n);
}

static int sw_al_said(const gz_action_list_t *al, const char *what)
{
    for (size_t i = 0; i < al->count; i++) {
        char t[200];
        if (al->slots[i].kind != GZ_ACTION_NOTIFY || al->slots[i].u.notify.code != GZ_NOTIFY_LOG) continue;
        h_text(al->slots[i].u.notify.bytes, 0, t, sizeof t);
        if (strstr(t, what)) return 1;
    }
    return 0;
}

/* What the member's node makes of the round it holds: `good`, everything; else nothing, each by its name. */
static void sw_terms_ask(const ct_world_t *w, const chp_idx_t *x, int good)
{
    gz_node_t *c = N[1].n;
    gz_record_t recs[4];
    gz_action_list_t al;
    gz_ct_t ct;
    gz_ct_leaf_t lf;
    const char *why = NULL;
    int saves = 0;
    const gz_xe_t *e;
    memset(recs, 0, sizeof recs);
    memset(c->xs_pend, 0, sizeof c->xs_pend);                 /* so that a name said before is said again */
    /* the payouts, and so the ack */
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    c->sg_out = &al;
    c->sg_line_st = GZ_OK;
    CHECK(zd_held(c, op_round(1), recs) == (good ? 1u : 0u));   /* kills zb-solo-terms-rate, solo-terms-rate-any (an ack) */
    c->sg_out = NULL;
    CHECK(sw_al_said(&al, "payouts-refused-terms") == !good);   /* kills zb-solo-terms-levels, zb-solo-terms-funding, solo-terms-held-unnamed */
    /* the exit plan */
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    op_own_key(w, 1);
    CHECK(gz_xs_plan_at_ack(c, w->scope, &al) == GZ_OK);
    op_own_key(w, 1);
    for (size_t i = 0; i < al.count; i++) saves += al.slots[i].kind == GZ_ACTION_SAVE;
    e = gz_xs_find(c, w->scope);
    CHECK((saves > 0) == good && (e && e->have_plan) == good);
    CHECK(sw_al_said(&al, "exit-refused-terms") == !good && !sw_al_said(&al, "exit-no-tree"));   /* kills solo-terms-exit-unnamed */
    /* the channel's terms */
    memset(&ct, 0, sizeof ct);
    gz_ct_constants(&ct);
    if (good) {
        CHECK(gz_ct_from_round(c, x, &ct, &lf, &why) == GZ_CT_OK);
    } else {
        CHECK(gz_ct_from_round(c, x, &ct, &lf, &why) == GZ_CT_WRONG && why && !strcmp(why, "terms"));   /* kills solo-terms-chan-unnamed */
    }
}

static void sw_terms(const ct_world_t *w)
{
    static gz_terms_outer_t o, other;
    gz_tree_params_t is, was;
    chp_idx_t *x = NULL;
    uint8_t txid[32];
    uint32_t vout;
    uint64_t amount;
    if (!sc_setup(w)) return;
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
    N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
    CHECK(gz_xs_init(N[1].n) == GZ_OK);
    CHECK(gz_tree_solo_channel(&ZD_T, w->seat - 1u, txid, &vout, &amount) == 1);
    sc_id(txid, vout, CT_ID);
    CHECK(ct_reserve(1, w, w->prm->depth[w->seat - 1u], &CT_C[1]) == 200);
    CHECK((x = op_idx(1)) != NULL);
    if (!x) return;
    o = *w->di->outer;
    CHECK(gz_tree_params_solo(&o, 3, &was) == GZ_TREE_P_OK);
    /* 20 times the fee rate, the channel output's amount c the same: the member's channel payout would pay it less */
    other = o;
    other.tree_feerate *= 20u;
    CHECK(gz_tree_params_solo(&other, 3, &is) == GZ_TREE_P_OK && is.capacity > was.capacity);
    other.channel_sat -= is.capacity - was.capacity;
    CHECK(gz_tree_params_solo(&other, 3, &is) == GZ_TREE_P_OK && is.capacity == was.capacity &&
          is.funding_amount != was.funding_amount);           /* its own R_S(root) */
    sw_terms_round(w, &other, 0);
    sw_terms_ask(w, x, 0);
    /* another channel size, so another funding amount at the same rate and levels */
    other = o;
    other.channel_sat += 1000u;
    CHECK(gz_tree_params_solo(&other, 3, &is) == GZ_TREE_P_OK && is.D == was.D && is.funding_amount != was.funding_amount);
    sw_terms_round(w, &other, 0);
    sw_terms_ask(w, x, 0);
    /* and each figure of the saved proposal alone (the fixed levels only so: three members split in one way under any
     * terms, and a tree is built only with all its levels fixed, so no whole tree of other levels exists) */
    for (int f = 1; f <= 3; f++) {
        sw_terms_round(w, &o, f);
        sw_terms_ask(w, x, 0);
    }
    CHECK(h_records_of(&N[1], GZ_XE_REC_PAYOUTS_HELD) == 0 && h_records_of(&N[1], GZ_XE_REC_PLAN) == 0);
    /* the factory of the terms: held, planned, its channel has terms. Nothing else was wrong. */
    sw_terms_round(w, &o, 0);
    sw_terms_ask(w, x, 1);
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = N[1].n->xs_mem = NULL;
    N[1].n->xs_cap = N[1].n->xs_att_cap = 0;
    memset(N[1].n->xs_used, 0, sizeof N[1].n->xs_used);
}

/* The library every program links: a solo-tree round gives the member no payouts to hold and no plan. */
static void sw_shut(const ct_world_t *w)
{
    gz_record_t recs[4];
    gz_action_list_t al;
    if (!sc_setup(w)) return;
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
    N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
    CHECK(gz_xs_init(N[1].n) == GZ_OK);
    memset(recs, 0, sizeof recs);
    CHECK(zd_held(N[1].n, op_round(1), recs) == 0);                    /* kills node-solo-switch-open */
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    op_own_key(w, 1);
    CHECK(gz_xs_plan_at_ack(N[1].n, w->scope, &al) == GZ_OK);
    op_own_key(w, 1);
    for (size_t i = 0; i < al.count; i++) CHECK(al.slots[i].kind != GZ_ACTION_SAVE);
    CHECK(!gz_xs_find(N[1].n, w->scope) || !gz_xs_find(N[1].n, w->scope)->have_plan);
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = N[1].n->xs_mem = NULL;
    N[1].n->xs_cap = N[1].n->xs_att_cap = 0;
    memset(N[1].n->xs_used, 0, sizeof N[1].n->xs_used);
}

static void test_solo_walk(void)
{
    ZD_SOLO = 1;
    CT_BODY = SC_ON ? sw_body : sw_shut;
    for (uint32_t seat = 1; seat <= 3; seat++) zd_gate_at(seat);
    if (SC_ON) {
        CT_BODY = sw_terms;
        for (uint32_t seat = 1; seat <= 3; seat++) zd_gate_at(seat);
    }
    CT_BODY = NULL;
    ZD_SOLO = 0;
}

/* The world of the solo walk's tests: T1-4's solo tree (4 members, two under each lower transaction; terms.md 4.2b) and
 * its payouts from the product builder, a pretend chain and mempool, the wallet's three fee servers, and the engine
 * driven through its action lists with a journal that can be cut after any save.
 *
 * The mempool: one spender per output. A package (a payout and its one child) takes the place of what spends the same
 * output, or of the payout's other child, when it pays the old package's whole fee plus 1 sat/vB on its own size at a
 * higher rate (BIP 125 rules 3 and 4, sibling eviction). A block takes a package at or above MARKET whose input
 * confirmed in an earlier block; locks are BIP 65's and BIP 68's.
 *
 * THE KEYS ARE TEST KEYS. A signature here is the hash of the bytes it signs, which the verify port checks. */
#ifndef SOLO_WALK_WORLD_H
#define SOLO_WALK_WORLD_H
#include "../tree/tree_test.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/feecap.h"
#include "gazpacho/tree_import.h"
#include <stdlib.h>

#define CHECK_EQ(a, b) do { \
        unsigned long long a_ = (unsigned long long)(a), b_ = (unsigned long long)(b); \
        if (a_ != b_) printf("  %s:%d: %s is %llu, not %llu\n", __FILE__, __LINE__, #a, a_, b_); \
        CHECK(a_ == b_); \
    } while (0)

#define E0 300000u
#define NM 4u
#define NSRV 3

typedef struct { int is_tx, used, fresh, failed; gz_outpoint_t op; int known; uint8_t last[32]; uint32_t conf; } watch_t;

/* One factory of the wallet: its tree, the member's plan and payouts, its engine and that engine's watches. The names
 * below are those of factory CI; one chain, one mempool and one journal for them all. With SPLIT they are the members of
 * one factory instead, each with its own wallet: engine, keys and journal. */
#define NCX 4
static struct {
    uint8_t scope[32];
    gz_tree_t tree;
    gz_payouts_t ps;
    int built;
    uint32_t me;                                        /* the member whose engine runs */
    gz_xe_plan_t plan;
    gz_xe_held_t held;
    gz_xe_t x;
    gz_xe_solo_t solo;
    watch_t w[96];
    size_t nw;
} CX[NCX];
static int CI;
static int SPLIT;
#define SCOPE (CX[CI].scope)
#define TREE (CX[CI].tree)
#define PS (CX[CI].ps)
#define ME (CX[CI].me)
#define PLAN (CX[CI].plan)
#define HELD (CX[CI].held)
#define X (CX[CI].x)
#define SOLO (CX[CI].solo)
#define W (CX[CI].w)
#define NW (CX[CI].nw)
static uint8_t HOSTK[33], MEM[NM][33], SCR[NM][34];
static uint8_t SIGS[GZ_TREE_MAX_NODES][64], PSIGS[GZ_PAYOUT_MAX][64];

static uint32_t E_MORE;                                 /* the next factory built ends this much after E0 */
static int PAIR;                                        /* and is one of leaf pairs: its records only, no walk */

static int verify_any(void *c, const uint8_t *tx, size_t n, uint64_t a, const uint8_t s[34])
{
    (void)c; (void)tx; (void)n; (void)a;
    return s[0] == 0x51 && s[1] == 0x20;
}

static gz_xe_tree_in_t tree_in(void)
{
    gz_xe_tree_in_t r;
    memset(&r, 0, sizeof r);
    memcpy(r.scope, SCOPE, 32);
    r.tree = &TREE;
    r.sigs = (const uint8_t(*)[64])SIGS;
    r.member_keys = (const uint8_t(*)[33])MEM;
    r.host_key = HOSTK;
    r.n_members = NM;
    r.end_height = E0 + E_MORE;
    r.c = gz_exit_signet();
    r.verify = verify_any;
    r.has_channel = 1;
    r.d2 = 1;
    r.solo = !PAIR;
    return r;
}

static uint8_t FUND_TAG;

static void build_tree(void)
{
    static gz_tree_params_t prm;
    gz_tree_crypto_t cr;
    gz_terms_outer_t t;
    gz_tree_build_in_t in;
    uint8_t internal[32], key[32];
    char label[64];
    t1_terms(&t);
    t.tree_feerate = 100;
    gz_tree_secp_crypto(test_ctx(), &cr);
    test_pub("host", HOSTK);
    for (uint32_t i = 0; i < NM; i++) {
        snprintf(label, sizeof label, "solo member %u factory", i + 1);
        test_pub(label, MEM[i]);
        SCR[i][0] = 0x51; SCR[i][1] = 0x20;
        for (int k = 0; k < 32; k++) SCR[i][2 + k] = (uint8_t)(i * 13 + (uint32_t)k + 3);
    }
    if ((PAIR ? gz_tree_params_profile(&t, NM, GZ_TREE_PROFILE_D2, &prm) : gz_tree_params_solo(&t, NM, &prm)) != GZ_TREE_P_OK)
        abort();
    memset(&in, 0, sizeof in);
    in.profile = GZ_TREE_PROFILE_D2;
    if (!PAIR) {
        in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
        in.spare_rule = GZ_TREE_SPARE_RULE_0;
    }
    in.capacity = prm.capacity;
    in.levels = prm.levels; in.n_levels = prm.n_levels; in.fixed_levels = prm.D; in.n_members = NM;
    in.host_key = HOSTK; in.member_keys = (const uint8_t(*)[33])MEM;
    in.end_height = E0 + E_MORE; in.tree_feerate = 100; in.lstock_csv = 144;
    tr_sha256((const uint8_t *)"gazpacho test solo funding", 26, in.funding_txid);
    in.funding_txid[7] ^= (uint8_t)CI;                  /* another factory, another funding */
    in.funding_txid[8] ^= FUND_TAG;                     /* and another attempt */
    in.funding_amount = prm.funding_amount;
    if (!cr.agg_tweak(cr.ctx, HOSTK, (const uint8_t(*)[33])MEM, NM, NULL, internal, key)) abort();
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, key, 32);
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK) abort();
    if (gz_tree_payouts(&TREE, E0 + E_MORE, 100, &PS) != GZ_PAYOUT_OK) abort();
    memset(SIGS, 7, sizeof SIGS);
    memset(PSIGS, 9, sizeof PSIGS);
}

static void make_member(uint32_t m)
{
    gz_xe_tree_in_t in = tree_in();
    ME = m;
    if (gz_xe_plan_member(&in, m, MEM[m], &PLAN) != GZ_XE_PLAN_OK) abort();
    if (gz_xe_held_make(SCOPE, &TREE, &PS, (const uint8_t(*)[34])SCR, m, (const uint8_t(*)[64])PSIGS, PAIR ? SIGS[0] : NULL, verify_any,
                        NULL, &HELD) != GZ_XE_HELD_OK)
        abort();
}

/* ---- the chain ------------------------------------------------------------- */

typedef struct {
    uint8_t txid[32], in[36];
    uint32_t seq, lock, n_out;
    uint64_t outv[8], fee, vs;
    int live;
    uint32_t height;                                    /* 0: in the mempool */
} tx_t;
static tx_t T[4000];
static size_t NT;
static uint32_t TIP, FORK;                              /* FORK: tells one block from another at a height */
static uint64_t MARKET;                                 /* sat/kvB */

static void op36(const uint8_t txid[32], uint32_t vout, uint8_t b[36])
{
    memcpy(b, txid, 32);
    for (int i = 0; i < 4; i++) b[32 + i] = (uint8_t)(vout >> (8 * i));
}

static tx_t *tx_by(const uint8_t txid[32])
{
    for (size_t i = 0; i < NT; i++)
        if (T[i].live && memcmp(T[i].txid, txid, 32) == 0) return &T[i];
    return NULL;
}

static tx_t *spender(const uint8_t op[36])
{
    for (size_t i = 0; i < NT; i++)
        if (T[i].live && memcmp(T[i].in, op, 36) == 0) return &T[i];
    return NULL;
}

/* The one child a transaction has, on any of its outputs, or NULL. */
static tx_t *child_of(const tx_t *t)
{
    for (size_t i = 0; i < NT; i++)
        if (T[i].live && memcmp(T[i].in, t->txid, 32) == 0) return &T[i];
    return NULL;
}

static void evict(tx_t *t)
{
    tx_t *c;
    t->live = 0;
    while ((c = child_of(t)) != NULL) evict(c);
}

static int UNFUNDED[NCX];                               /* that factory's funding never confirmed */

/* An output's height: the funding's is old; 0 in the mempool, -1 none. */
static int64_t out_at(const uint8_t op[36], uint64_t *value)
{
    uint32_t v = (uint32_t)op[32] | (uint32_t)op[33] << 8;
    tx_t *t;
    for (int k = 0; k < NCX; k++)
        if (CX[k].built && memcmp(op, CX[k].plan.funding.txid, 32) == 0) {
            *value = CX[k].plan.node[0].in_amount;
            return UNFUNDED[k] ? -1 : (int64_t)E0 - 5000;
        }
    if (!(t = tx_by(op)) || v >= t->n_out) return -1;
    *value = t->outv[v];
    return t->height;
}

#define COIN_SAT 60000u                                  /* a wallet coin beside an anchor, a child's second input */

/* `raw` parsed: 1, or 0. `par`: the parent it may spend, not on chain yet. */
static int parse(const uint8_t *raw, size_t len, const tx_t *par, tx_t *t)
{
    static uint8_t bare[8192];
    size_t bl, sl;
    int wit;
    gz_tx_info_t info;
    const uint8_t *op, *sc;
    uint64_t in = 0, sum = 0;
    memset(t, 0, sizeof *t);
    if (!gz_xe_strip_witness(raw, len, bare, sizeof bare, &bl, &wit) || !gz_tx_parse(bare, bl, &info) || info.n_in < 1
        || info.n_in > 2 || info.n_out > 8 || !gz_tx_input(bare, bl, &info, 0, &op, &sl, &t->seq))
        return 0;
    memcpy(t->in, op, 36);
    t->lock = info.locktime;
    t->n_out = (uint32_t)info.n_out;
    for (uint32_t k = 0; k < t->n_out; k++) {
        if (!gz_tx_output(bare, bl, &info, k, &t->outv[k], &sc, &sl)) return 0;
        sum += t->outv[k];
    }
    gz_tx_txid(bare, bl, t->txid);
    if (par && memcmp(op, par->txid, 32) == 0) in = par->outv[op[32]];
    else if (out_at(op, &in) < 0) in = sum;
    if (info.n_in == 2) in += COIN_SAT;
    t->fee = in - sum;
    t->vs = (3 * bl + len + 3) / 4;
    return 1;
}

static int final_at(const tx_t *t, uint32_t h)
{
    uint64_t v;
    int64_t at = out_at(t->in, &v);
    if (t->lock >= h && t->seq != 0xffffffffu) return 0;
    if (!(t->seq & 0x80000000u) && (at <= 0 || (int64_t)h < at + (int64_t)(t->seq & 0xffffu))) return 0;
    return 1;
}

static uint64_t pkg_fee(const tx_t *t) { const tx_t *c = child_of(t); return t->fee + (c ? c->fee : 0); }
static uint64_t pkg_vs(const tx_t *t) { const tx_t *c = child_of(t); return t->vs + (c ? c->vs : 0); }

static tx_t *add_tx(const tx_t *t)
{
    if (NT == sizeof T / sizeof T[0]) abort();
    T[NT] = *t;
    T[NT].live = 1;
    return &T[NT++];
}

/* A package offered to the mempool: 1 it (or its same bytes) is there, 0 refused; *cls the refusal's class. */
static int offer(const uint8_t *p, size_t pl, const uint8_t *c, size_t cl, uint8_t *cls)
{
    tx_t a, b, *old, *have;
    uint64_t v;
    *cls = GZ_REFUSAL_OTHER;
    if (!parse(p, pl, NULL, &a) || !parse(c, cl, &a, &b)) abort();
    if ((have = tx_by(a.txid)) != NULL) {
        if (have->height || (old = child_of(have)) == NULL) {
            if (!have->height) add_tx(&b);
            return 1;
        }
        if (memcmp(old->txid, b.txid, 32) == 0) return 1;
        if (b.fee < old->fee + b.vs || b.fee * old->vs <= old->fee * b.vs) { *cls = GZ_REFUSAL_FEE; return 0; }
        evict(old);
        add_tx(&b);
        return 1;
    }
    if (out_at(a.in, &v) <= 0) { *cls = GZ_REFUSAL_MISSING_INPUTS; return 0; }
    if (!final_at(&a, TIP + 1)) { *cls = GZ_REFUSAL_NON_FINAL; return 0; }
    if ((old = spender(a.in)) != NULL) {
        uint64_t f = a.fee + b.fee, s = a.vs + b.vs;
        if (old->height) { *cls = GZ_REFUSAL_MISSING_INPUTS; return 0; }
        if (f < pkg_fee(old) + s || f * pkg_vs(old) <= pkg_fee(old) * s) { *cls = GZ_REFUSAL_FEE; return 0; }
        evict(old);
    }
    add_tx(&a);
    add_tx(&b);
    return 1;
}

/* Someone else's transaction spending `op`: `n` outputs worth `v0` first, fee and size as given. */
static inline tx_t *other_tx(const uint8_t op[36], uint64_t v0, uint64_t fee, uint64_t vs)
{
    static uint32_t seq;
    tx_t t, *s = spender(op);
    uint8_t lab[40];
    memset(&t, 0, sizeof t);
    memcpy(lab, op, 36);
    lab[36] = (uint8_t)++seq; lab[37] = (uint8_t)(seq >> 8); lab[38] = 1; lab[39] = 2;
    tr_sha256(lab, sizeof lab, t.txid);
    memcpy(t.in, op, 36);
    t.seq = 0xffffffffu;
    t.n_out = 1; t.outv[0] = v0; t.fee = fee; t.vs = vs;
    if (s && !s->height) evict(s);
    return add_tx(&t);
}

/* A tree transaction of the path (the host's), with a child of `cfee` in 65 vB, into the mempool. */
static tx_t *host_node(size_t node, uint64_t cfee)
{
    tx_t t, c, *s, *r;
    if (!parse(PLAN.step[node].tx, PLAN.step[node].len, NULL, &t)) abort();
    if ((r = tx_by(t.txid)) != NULL) return r;
    if ((s = spender(t.in)) != NULL) { if (s->height) return NULL; evict(s); }
    r = add_tx(&t);
    memset(&c, 0, sizeof c);
    memcpy(c.txid, t.txid, 32);
    c.txid[31] ^= 0x5a;
    op36(t.txid, t.n_out - 1, c.in);
    c.seq = 0xffffffffu; c.fee = cfee; c.vs = 65;
    add_tx(&c);
    return r;
}

static void mine(void)
{
    TIP++;
    FORK++;
    for (size_t i = 0; i < NT; i++) {
        uint64_t v;
        int64_t at;
        tx_t *t = &T[i], *c;
        if (!t->live || t->height) continue;
        at = out_at(t->in, &v);
        if (at <= 0 || at >= (int64_t)TIP || !final_at(t, TIP)) continue;
        if (pkg_fee(t) * 1000 < MARKET * pkg_vs(t)) continue;
        c = child_of(t);
        t->height = TIP;
        if (c) c->height = TIP;
    }
}

/* The chain goes back to height `h`: what later blocks held is in the mempool again (kept) or gone. */
static inline void reorg_to(uint32_t h, int keep)
{
    for (size_t i = 0; i < NT; i++)
        if (T[i].live && T[i].height > h) T[i].height = 0;
    for (size_t i = 0; i < NT && !keep; i++)
        if (T[i].live && !T[i].height) T[i].live = 0;
    TIP = h;
    FORK++;
}

/* ---- the wallet's ports ------------------------------------------------------- */

static uint32_t RATE;                                   /* the estimate of an honest server; 0: no answer */
static int LOCKED;
static int LIAR;                                        /* 1: server 2 makes a conflict up and a fee 50 times too high; 2: servers 1 and 2
                                                         * name a host commitment that does not exist; 0 none */
static int MUTE;                                        /* so many of the servers do not answer, the last first */
static unsigned N_BUMP;
static uint8_t CHILD_SEQ = 0xfd;                        /* another value: another child at the same fee */

/* A step's wallet child: its anchor and a wallet coin in, the change to member `m`. */
static inline size_t make_step_child(uint32_t m, const uint8_t txid[32], uint32_t vout, uint64_t out, uint32_t lock, uint8_t *tx)
{
    size_t n = 0;
    tx[n++] = 3; memset(tx + n, 0, 3); n += 3;
    tx[n++] = 0; tx[n++] = 1; tx[n++] = 2;
    op36(txid, vout, tx + n); n += 36;
    tx[n++] = 0; memset(tx + n, 0xfd, 1); memset(tx + n + 1, 0xff, 3); n += 4;
    memset(tx + n, 0xc0, 32); tx[n] = (uint8_t)m; memset(tx + n + 32, 0, 4); n += 36;
    tx[n++] = 0; memset(tx + n, 0xfd, 1); memset(tx + n + 1, 0xff, 3); n += 4;
    tx[n++] = 1;
    for (int i = 0; i < 8; i++) tx[n++] = (uint8_t)(out >> (8 * i));
    tx[n++] = 34; memcpy(tx + n, SCR[m], 34); n += 34;
    tx[n++] = 0;                                        /* the anchor's witness is empty */
    tx[n++] = 1; tx[n++] = 64; memset(tx + n, 0x44, 64); n += 64;
    for (int i = 0; i < 4; i++) tx[n++] = (uint8_t)(lock >> (8 * i));
    return n;
}

static int COINS;                                       /* the wallet has coins for a step's child */
static uint32_t p_step_estimate(void *c, uint32_t blocks) { (void)c; (void)blocks; return RATE; }
static int p_step_child(void *c, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t anchor, uint64_t fee,
                   uint32_t lock, uint8_t *tx, size_t cap, size_t *len, uint64_t *coin)
{
    (void)c; (void)scope;
    if (LOCKED || cap < 512 || fee > anchor + COIN_SAT - 330u) return 0;
    *coin = COIN_SAT;
    *len = make_step_child(ME, txid, vout, anchor + COIN_SAT - fee, lock, tx);
    return 1;
}

static size_t make_child(uint32_t m, const uint8_t txid[32], uint32_t vout, uint64_t amount, uint64_t fee, uint8_t *tx)
{
    uint8_t bare[128], h[32];
    size_t n = 0, bl;
    static const uint8_t head[5] = { 3, 0, 0, 0, 1 };
    memcpy(bare, head, 5); n = 5;
    op36(txid, vout, bare + n); n += 36;
    bare[n++] = 0;
    bare[n++] = CHILD_SEQ; bare[n++] = 0xff; bare[n++] = 0xff; bare[n++] = 0xff;
    bare[n++] = 1;
    for (int i = 0; i < 8; i++) bare[n++] = (uint8_t)((amount - fee) >> (8 * i));
    bare[n++] = 34;
    memcpy(bare + n, SCR[m], 34); n += 34;
    memset(bare + n, 0, 4); n += 4;
    bl = n;
    tr_sha256(bare, bl, h);
    memcpy(tx, bare, 4);
    tx[4] = 0; tx[5] = 1;
    memcpy(tx + 6, bare + 4, bl - 8);
    n = 6 + bl - 8;
    tx[n++] = 1; tx[n++] = 64;
    memcpy(tx + n, h, 32); memcpy(tx + n + 32, h, 32); n += 64;
    memset(tx + n, 0, 4);
    return n + 4;
}

static int p_bump(void *c, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t amount, uint64_t fee,
                  uint8_t *tx, size_t cap, size_t *len)
{
    (void)c; (void)scope;
    N_BUMP++;
    if (LOCKED || cap < 256) return 0;
    *len = make_child(ME, txid, vout, amount, fee, tx);
    return 1;
}

static int p_verify(void *c, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    uint8_t bare[512], h[32];
    size_t bl;
    int wit;
    (void)c; (void)amount;
    if (memcmp(script, SCR[ME], 34) != 0 || !gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !wit) return 0;
    tr_sha256(bare, bl, h);
    return memcmp(tx + len - 68, h, 32) == 0 && memcmp(tx + len - 36, h, 32) == 0;
}

static int p_observe(void *c, const uint8_t scope[32], const gz_outpoint_t *spent, const uint8_t payout[32], uint32_t tip,
                     gz_xso_server_t srv[GZ_XSO_MAX_SERVERS])
{
    uint8_t op[36];
    tx_t *s, *p = tx_by(payout), *k = p && !p->height ? child_of(p) : NULL;
    (void)c; (void)scope;
    if (tip != TIP) abort();
    op36(spent->txid, spent->vout, op);
    s = spender(op);
    for (int i = 0; i < NSRV; i++) {
        gz_xso_server_t *r = &srv[i];
        if (RATE == 0 || i >= NSRV - MUTE) continue;
        r->answered = 1;
        r->estimate = RATE;
        if (s && !s->height && s != p) {
            r->conflict = GZ_XSO_CONTEST_COMPETITOR;
            memcpy(r->txid, s->txid, 32);
            r->pkg_fee = pkg_fee(s);
            r->pkg_vsize = (uint32_t)pkg_vs(s);
            r->host_commitment = memcmp(spent->txid, PLAN.node[PLAN.n_nodes - 1].txid, 32) == 0 && spent->vout == PLAN.chan_vout;
        } else if (k) {
            r->conflict = GZ_XSO_CONTEST_OCCUPANT;      /* whatever child is there, the wallet's own too: the engine knows them */
            memcpy(r->txid, k->txid, 32);
            r->pkg_fee = pkg_fee(p);
            r->pkg_vsize = (uint32_t)pkg_vs(p);
        }
        if ((LIAR == 1 && i == 2) || (LIAR == 2 && i >= 1)) {
            r->conflict = GZ_XSO_CONTEST_COMPETITOR;
            memset(r->txid, 0xee, 32);
            r->pkg_fee = 50000; r->pkg_vsize = 200;
            r->host_commitment = LIAR == 2;
            if (LIAR == 1) r->estimate = RATE * 50;
        }
    }
    return NSRV;
}

/* ---- the engine, its journal and its view of the chain ------------------------------ */

static gz_xso_setting_t SETTING = { GZ_XSO_NORMAL, { 0, 0, 0, 0, 0 } };
static gz_action_t LSLOTS[GZ_XE_MAX_STEP_ACTIONS];
static uint8_t LBYTES[1u << 20];
static gz_action_list_t L;

typedef struct { uint32_t type; size_t off, len; uint64_t batch; int who; } rec_t;
static uint8_t JB[16u << 20];
static size_t JU, NJ;
static rec_t J[20000];
static uint64_t BATCH;

static int DROP;                                        /* broadcasts lost on the way */
static int LATE;                                        /* watches not answered */
static gz_outpoint_t MUM_OP;                            /* the source never answers the watch on it */
static int MUM_ON;
static int CUT;                                         /* > 0: the program dies right after its CUT-th save */
static int DEAD;
static int AWAY;                                        /* the wallet is locked: saves go to the watcher's log, not the journal */
static gz_outpoint_t FAKE_OP;                           /* the source says a made-up transaction spends it, B deep */
static int FAKE_ON;
static gz_outpoint_t DEEP_OP[2];                        /* spent deeper than the view follows */
static int N_DEEP;

typedef struct { uint8_t par[32], child[32]; uint32_t tip, fork; uint64_t child_fee; int own, who, tree; } push_t;
static push_t PU[6000];
static size_t NPU;
static char LOGS[600][320];
static size_t NLOG;
static int (*ASK)(const uint8_t *txs, size_t len, size_t parent_len);   /* the locked watcher's hand, asked before each send */
static int BAD_ASK;                                     /* must stay 0: something was sent that it refuses */
static int BAD_ORDER, BAD_PATH, BAD_EARLY;              /* must stay 0: a child sent before its save; a path transaction sent
                                                         * by a wallet that may not, or at or above E, or before its save;
                                                         * a payout sent below E */
static unsigned LEAVERS;                                /* bit CI: that wallet's exit was begun before E */

static inline size_t jcount(uint32_t type) { size_t n = 0; for (size_t i = 0; i < NJ; i++) n += J[i].type == type; return n; }
static inline size_t logs(const char *what) { size_t n = 0; for (size_t i = 0; i < NLOG; i++) n += strstr(LOGS[i], what) != NULL; return n; }

/* The n-th last record of `type` with field f1 (1 byte) == v1, or any when f1 is 0. */
static inline int jlast(uint32_t type, uint64_t f1, uint8_t v1, gz_bytes_t *s)
{
    for (size_t i = NJ; i-- > 0;) {
        gz_bytes_t v;
        s->data = JB + J[i].off; s->len = J[i].len;
        if (J[i].type == type && (f1 == 0 || (gz_rec_find(*s, f1, &v) == 1 && v.data[0] == v1))) return (int)i + 1;
    }
    return 0;
}

static inline uint64_t ju64(gz_bytes_t s, uint64_t f)
{
    gz_bytes_t v;
    return gz_rec_find(s, f, &v) == 1 && v.len == 8 ? gz_get_u64(v.data) : UINT64_MAX;
}

/* 1: `txid` is in an exit_spend and in a payout_hold saved so far. */
static int child_saved(const uint8_t txid[32])
{
    int a = 0, b = 0;
    for (size_t i = 0; i < NJ; i++) {
        gz_bytes_t s = { JB + J[i].off, J[i].len }, v;
        if (J[i].type == GZ_XE_REC_SPEND && gz_rec_find(s, 4, &v) == 1 && memcmp(v.data, txid, 32) == 0) a = 1;
        if (J[i].type == GZ_XSO_REC_HOLD && gz_rec_find(s, 16, &v) == 1)
            for (size_t k = 0; k < v.len / 32; k++) b |= memcmp(v.data + 32 * k, txid, 32) == 0;
    }
    return a && b;
}

/* 1: `node` is on the path of this wallet's plan, its exit_step and exit_spend are saved, and it may leave. */
static int step_allowed(const uint8_t txid[32])
{
    int on = 0, a = 0, b = 0;
    for (size_t k = 0; k < PLAN.n_nodes; k++) on |= memcmp(PLAN.node[k].txid, txid, 32) == 0;
    for (size_t i = 0; i < NJ; i++) {
        gz_bytes_t s = { JB + J[i].off, J[i].len }, v;
        if (SPLIT && J[i].who != CI) continue;
        if (J[i].type == GZ_XE_REC_SPEND && gz_rec_find(s, 4, &v) == 1 && memcmp(v.data, txid, 32) == 0) a = 1;
        if (J[i].type == GZ_XE_REC_STEP && gz_rec_find(s, 4, &v) == 1 && memcmp(v.data, txid, 32) == 0) b = 1;
    }
    return on && a && b && (LEAVERS >> CI & 1u) && TIP < E0;
}

static struct { uint8_t txid[32]; uint8_t cls; int ok; } RES[64];
static size_t NRES;

static void run_action(const gz_action_t *a)
{
    switch (a->kind) {
    case GZ_ACTION_SAVE:
        BATCH++;
        for (size_t k = 0; k < a->u.save.n_records && !AWAY; k++) {
            const gz_record_t *r = &a->u.save.records[k];
            if (NJ == sizeof J / sizeof J[0] || JU + r->bytes.len > sizeof JB) abort();
            memcpy(JB + JU, r->bytes.data, r->bytes.len);
            J[NJ].type = r->type; J[NJ].off = JU; J[NJ].len = r->bytes.len; J[NJ].batch = BATCH; J[NJ].who = CI;
            JU += r->bytes.len;
            NJ++;
        }
        if (CUT > 0 && --CUT == 0) DEAD = 1;
        break;
    case GZ_ACTION_BROADCAST: abort();
    case GZ_ACTION_BROADCAST_PACKAGE: {
        const uint8_t *p = a->u.broadcast_package.txs.data;
        size_t pl = a->u.broadcast_package.parent_len, cl = a->u.broadcast_package.txs.len - pl;
        tx_t t, c;
        push_t *u = &PU[NPU++];
        uint8_t cls = 0;
        int ok;
        if (NPU == sizeof PU / sizeof PU[0] || !parse(p, pl, NULL, &t) || !parse(p + pl, cl, &t, &c)) abort();
        memcpy(u->par, t.txid, 32); memcpy(u->child, c.txid, 32);
        u->tip = TIP; u->fork = FORK; u->own = cl != GZ_XE_CHILD_LEN; u->child_fee = u->own ? c.fee : 0;
        u->who = CI; u->tree = 0;
        for (uint32_t k = 0; k < TREE.n_nodes; k++) u->tree |= memcmp(TREE.node[k].txid, t.txid, 32) == 0;
        if (u->tree) BAD_PATH |= !step_allowed(t.txid);
        else BAD_EARLY |= TIP < E0;
        BAD_ASK |= ASK && !ASK(p, pl + cl, pl);
        if (u->own && !u->tree) BAD_ORDER |= !child_saved(c.txid);
        if (DROP || NRES + 2 > 64) break;
        ok = offer(p, pl, p + pl, cl, &cls);
        memcpy(RES[NRES].txid, t.txid, 32); RES[NRES].ok = ok; RES[NRES++].cls = cls;
        memcpy(RES[NRES].txid, c.txid, 32); RES[NRES].ok = ok; RES[NRES++].cls = cls;
        break;
    }
    case GZ_ACTION_WATCH_OUTPOINT: case GZ_ACTION_WATCH_TX: case GZ_ACTION_UNWATCH: {
        int un = a->kind == GZ_ACTION_UNWATCH, is_tx = un ? a->u.unwatch.is_tx : a->kind == GZ_ACTION_WATCH_TX;
        gz_outpoint_t o;
        size_t k;
        memset(&o, 0, sizeof o);
        if (un) o = a->u.unwatch.what;
        else if (is_tx) memcpy(o.txid, a->u.watch_tx.txid, 32);
        else o = a->u.watch_outpoint.outpoint;
        for (k = 0; k < NW; k++)
            if (W[k].used && W[k].is_tx == is_tx && W[k].op.vout == o.vout && memcmp(W[k].op.txid, o.txid, 32) == 0) break;
        if (un) { if (k < NW) W[k].used = 0; break; }
        if (k == NW && ++NW > sizeof W / sizeof W[0]) abort();
        memset(&W[k], 0, sizeof W[k]);
        W[k].is_tx = is_tx; W[k].op = o; W[k].used = W[k].fresh = 1;
        break;
    }
    case GZ_ACTION_NOTIFY: {
        gz_bytes_t v;
        if (a->u.notify.code == GZ_NOTIFY_LOG && gz_rec_find(a->u.notify.bytes, 0, &v) == 1 && NLOG < 600) {
            size_t n = v.len < 319 ? v.len : 319;
            memcpy(LOGS[NLOG], v.data, n);
            LOGS[NLOG++][n] = 0;
        }
        break;
    }
    default: break;
    }
}

static void run_list(void)
{
    for (size_t i = 0; i < L.count && !DEAD; i++) run_action(&L.slots[i]);
}

static void (*FEED)(const gz_event_t *ev);              /* who hears the chain in place of the engine X, or NULL */

static void feed(const gz_chain_event_t *c)
{
    gz_event_t ev;
    if (DEAD) return;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = *c;
    if (FEED) { FEED(&ev); return; }
    gz_action_list_reset(&L);
    CHECK(gz_xe_handle(&X, &ev, &L) == GZ_OK);
    run_list();
}

static void results(void)
{
    for (size_t i = 0; i < NRES && !DEAD; i++) {
        gz_chain_event_t c;
        memset(&c, 0, sizeof c);
        c.kind = GZ_CHAIN_BROADCAST_RESULT;
        memcpy(c.txid, RES[i].txid, 32);
        c.outcome = RES[i].ok ? GZ_BROADCAST_ACCEPTED : GZ_BROADCAST_REFUSED;
        c.refusal = RES[i].cls;
        feed(&c);
    }
    NRES = 0;
}

static void block_id(gz_chain_event_t *c)
{
    for (int i = 0; i < 4; i++) c->block_hash[i] = (uint8_t)(FORK >> (8 * i));
    c->block_hash[31] = 1;
}

static void report(watch_t *w)
{
    gz_chain_event_t c;
    uint8_t op[36], fake[32];
    const uint8_t *who = NULL;
    uint32_t h = 0, conf;
    tx_t *s;
    if (w->failed) return;
    op36(w->op.txid, w->op.vout, op);
    s = w->is_tx ? tx_by(w->op.txid) : spender(op);
    if (s) { who = s->txid; h = s->height; }
    if (FAKE_ON && !w->is_tx && w->op.vout == FAKE_OP.vout && memcmp(w->op.txid, FAKE_OP.txid, 32) == 0) {
        memset(fake, 0xfa, 32); who = fake; h = TIP - 5;
    }
    conf = h ? TIP - h + 1 : 0;
    memset(&c, 0, sizeof c);
    c.is_tx = w->is_tx;
    c.outpoint = w->op;
    if (w->is_tx) {
        memcpy(c.txid, w->op.txid, 32);
        if (conf == w->conf) return;
        c.kind = conf ? GZ_CHAIN_TX_CONFIRMED : GZ_CHAIN_TX_UNCONFIRMED;
    } else if (!who) {
        if (!w->known) return;
        c.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
        memcpy(c.txid, w->last, 32);
        w->known = 0; w->conf = 0;
        feed(&c);
        return;
    } else {
        if (w->known && memcmp(w->last, who, 32) == 0 && w->conf == conf) return;
        c.kind = GZ_CHAIN_OUTPOINT_SPENT;
        memcpy(c.txid, who, 32);
        memcpy(w->last, who, 32);
        w->known = 1;
    }
    c.confirmations = conf;
    c.height = h;
    w->conf = conf;
    feed(&c);
}

/* Every new watch answered: its state, then SYNCED, or FAILED. */
static void answer(void)
{
    for (int again = 1; again && !LATE && !DEAD;) {
        again = 0;
        for (size_t i = 0; i < NW && !DEAD; i++) {
            gz_chain_event_t c;
            if (!W[i].used || !W[i].fresh) continue;
            if (MUM_ON && !W[i].is_tx && W[i].op.vout == MUM_OP.vout && memcmp(W[i].op.txid, MUM_OP.txid, 32) == 0) continue;
            W[i].fresh = 0;
            again = 1;
            for (int k = 0; k < N_DEEP; k++)
                W[i].failed |= !W[i].is_tx && W[i].op.vout == DEEP_OP[k].vout && memcmp(W[i].op.txid, DEEP_OP[k].txid, 32) == 0;
            report(&W[i]);
            memset(&c, 0, sizeof c);
            c.kind = W[i].failed ? GZ_CHAIN_WATCH_FAILED : GZ_CHAIN_WATCH_SYNCED;
            c.is_tx = W[i].is_tx;
            c.outpoint = W[i].op;
            if (W[i].is_tx) memcpy(c.txid, W[i].op.txid, 32);
            feed(&c);
        }
    }
}

/* The wallet hears of the tip: the block, what changed on its watches, SYNCED, the answers to what it then asks. */
static void hear(void)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_NEW_TIP; c.height = TIP;
    block_id(&c);
    feed(&c);
    for (size_t i = 0; i < NW && !LATE; i++)
        if (W[i].used && !W[i].fresh) report(&W[i]);
    c.kind = GZ_CHAIN_TIP_SYNCED;
    feed(&c);
    answer();
    results();
}

/* "Synced" said once more for the same block: nothing new. */
static inline void synced_again(void)
{
    gz_chain_event_t c;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_TIP_SYNCED; c.height = TIP;
    block_id(&c);
    feed(&c);
    results();
}

/* The source names a transaction in its mempool on `o`, which no fee server reports. */
static inline void named_only(gz_outpoint_t o)
{
    gz_chain_event_t e;
    memset(&e, 0, sizeof e);
    e.kind = GZ_CHAIN_OUTPOINT_SPENT; e.outpoint = o;
    memset(e.txid, 0xcc, 32);
    feed(&e);
}

static inline size_t watches(void) { size_t n = 0; for (size_t i = 0; i < NW; i++) n += W[i].used != 0; return n; }

static gz_status_t engine_on(int solo)
{
    static const gz_xe_solo_port_t sp = { p_observe, NULL };
    gz_xe_port_t port;
    memset(&port, 0, sizeof port);
    port.bump = p_bump;
    port.verify = p_verify;
    if (COINS) { port.child = p_step_child; port.estimate = p_step_estimate; }
    memset(W, 0, sizeof W);
    NW = 0; NRES = 0; DEAD = 0;
    CHECK(gz_xe_init(&X, SCOPE, &port) == GZ_OK);
    return solo ? gz_xe_solo_on(&X, &SOLO, NULL, &SETTING, &sp) : GZ_OK;
}

static gz_status_t load_all(void)
{
    for (size_t i = 0; i < NJ; i++) {
        gz_record_t r;
        gz_batch_id_t b;
        gz_status_t st;
        if (SPLIT && J[i].who != CI) continue;
        memset(&b, 0, sizeof b);
        b.incarnation = 1; b.sequence = J[i].batch;
        r.type = J[i].type; r.bytes.data = JB + J[i].off; r.bytes.len = J[i].len;
        if ((st = gz_xe_load(&X, &r, b)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* The program starts again from the journal alone. */
static inline void restart(void)
{
    int more = 0;
    int o = X.owed_known;
    uint64_t b = X.owed_sat;
    CHECK(engine_on(1) == GZ_OK);
    CHECK(load_all() == GZ_OK);
    if (o) gz_xe_set_owed(&X, b);
    gz_action_list_reset(&L);
    CHECK(gz_xe_resume(&X, &L, &more) == GZ_OK && !more);
    run_list();
}

static inline void step(void)
{
    hear();
    while (DEAD) { restart(); hear(); }
}

static inline void next(void) { mine(); step(); }

/* A fresh world at tip `tip` with the member's plan and payouts held. */
static void world(uint32_t m, uint32_t tip)
{
    int ref = 0;
    static const uint8_t scope[32] = { 0x50, 0x10, 0x04 };
    CI = 0;
    memcpy(SCOPE, scope, 32);
    if (!CX[0].built) { build_tree(); CX[0].built = 1; }
    make_member(m);
    memset(T, 0, sizeof T);
    NT = JU = NJ = NPU = NLOG = 0;
    BATCH = 0;
    AWAY = DROP = LATE = MUM_ON = CUT = FAKE_ON = N_DEEP = LOCKED = LIAR = MUTE = COINS = BAD_ORDER = BAD_PATH = BAD_EARLY = BAD_ASK = 0;
    N_BUMP = 0;
    SPLIT = 0; LEAVERS = 0;
    SETTING.preset = GZ_XSO_NORMAL;
    TIP = tip; FORK = 1; MARKET = 0; RATE = 10000;
    gz_action_list_init(&L, LSLOTS, sizeof LSLOTS / sizeof LSLOTS[0], LBYTES, sizeof LBYTES);
    CHECK(engine_on(1) == GZ_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &HELD, &L, &ref) == GZ_OK && ref == 0);
    run_list();
}

/* The held payout of output i of the walk. */
static inline size_t pay_on(size_t i)
{
    for (size_t j = 0; j < HELD.n; j++) {
        const gz_xe_held_payout_t *h = &HELD.p[j];
        if (i == PLAN.n_nodes ? h->kind == GZ_PAYOUT_CHANNEL
            : i == 0 ? h->kind == GZ_PAYOUT_DISTRIBUTION
                     : h->kind == GZ_PAYOUT_TREE && memcmp(h->spent.txid, PLAN.node[i - 1].txid, 32) == 0
                       && h->spent.vout == PLAN.node[i].parent_vout)
            return j;
    }
    abort();
}

/* What confirmed payouts left the member: its output less its own child. */
static inline uint64_t got(void)
{
    for (size_t j = 0; j < HELD.n; j++) {
        tx_t *t = tx_by(HELD.p[j].txid), *c;
        uint8_t op[36];
        if (!t || !t->height) continue;
        op36(t->txid, HELD.p[j].own_index, op);
        c = spender(op);
        return c ? c->outv[0] : HELD.p[j].own_amount;
    }
    return 0;
}

/* The pushes of payout j at the present block. */
static inline size_t pushes_now(size_t j)
{
    size_t n = 0;
    for (size_t i = 0; i < NPU; i++) n += PU[i].fork == FORK && memcmp(PU[i].par, HELD.p[j].txid, 32) == 0;
    return n;
}

/* 1: the chain view shows another transaction than the channel payout on the channel output, in a mempool. */
static inline int race_seen(void)
{
    const gz_xe_fact_t *f = &X.chan[PLAN.n_nodes - 1];
    return f->known && f->conf == 0 && memcmp(f->spender, HELD.p[pay_on(PLAN.n_nodes)].txid, 32) != 0;
}

/* The most a child of the channel payout pushed at this block takes. */
static inline uint64_t chan_most(void)
{
    uint64_t m = 0;
    for (size_t i = 0; i < NPU; i++)
        if (PU[i].fork == FORK && memcmp(PU[i].par, HELD.p[pay_on(PLAN.n_nodes)].txid, 32) == 0 && PU[i].child_fee > m)
            m = PU[i].child_fee;
    return m;
}

static inline void journal_add(uint32_t type, const uint8_t *b, size_t n)
{
    if (NJ == sizeof J / sizeof J[0] || JU + n > sizeof JB) abort();
    memcpy(JB + JU, b, n);
    J[NJ].type = type; J[NJ].off = JU; J[NJ].len = n; J[NJ].batch = ++BATCH; J[NJ].who = CI;
    JU += n; NJ++;
}

static void sound(void)
{
    CHECK(!BAD_ORDER);
    CHECK(!BAD_PATH);
    CHECK(!BAD_EARLY);
    CHECK(!BAD_ASK);
}
#endif
